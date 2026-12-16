#include "windows/capture.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>

namespace asc::win {
using Microsoft::WRL::ComPtr;

bool offline() {
    PMIB_IF_TABLE2 table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR) {
        return false;
    }
    bool isolated = true;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& nic = table->Table[i];
        if (nic.Type != IF_TYPE_SOFTWARE_LOOPBACK && nic.OperStatus == IfOperStatusUp) {
            isolated = false;
            break;
        }
    }
    FreeMibTable(table);
    return isolated;
}

// Convert only the centre crop. Neither an image container nor EXIF enters the payload.
Secret frame_bgr(View pixels, unsigned w, unsigned h, int stride) {
    require(w && h && w <= 8192 && h <= 8192);
    size_t pitch = size_t(stride < 0 ? -int64_t(stride) : stride);
    require(pitch >= 4 * w && pitch <= 65536 && pixels.size() >= pitch * h);
    unsigned cropW = std::min(w, h * 4 / 3);
    unsigned cropH = std::min(h, w * 3 / 4);
    require(cropW && cropH);
    Secret frame(photo_size);
    for (unsigned y = 0; y < photo_height; ++y) {
        unsigned sy = (h - cropH) / 2 + (y * cropH) / photo_height;
        if (stride < 0) {
            sy = h - 1 - sy;
        }
        auto row = pixels.data() + sy * pitch;
        for (unsigned x = 0; x < photo_width; ++x) {
            auto sx = (w - cropW) / 2 + (x * cropW) / photo_width;
            std::copy_n(row + 4 * sx, 3, frame.data() + 3 * (y * photo_width + x));
        }
    }
    return frame;
}

namespace {
void ok(HRESULT hr) {
    require(SUCCEEDED(hr), "Windows camera unavailable");
}

struct Devices {
    IMFActivate** items = nullptr;
    UINT32 count = 0;

    ~Devices() {
        for (UINT32 i = 0; i < count; ++i) {
            items[i]->Release();
        }
        CoTaskMemFree(items);
    }
};

struct Platform {
    Platform() {
        ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
        if (FAILED(hr)) {
            CoUninitialize();
            ok(hr);
        }
    }

    ~Platform() {
        MFShutdown();
        CoUninitialize();
    }
};

struct Buffer {
    IMFMediaBuffer* data;
    BYTE* bytes = nullptr;
    DWORD size = 0;

    explicit Buffer(IMFMediaBuffer* b) : data(b) { ok(data->Lock(&bytes, nullptr, &size)); }

    ~Buffer() { data->Unlock(); }
};

struct Source {
    ComPtr<IMFMediaSource> device;

    ~Source() {
        if (device) {
            device->Shutdown();
        }
    }
};
} // namespace

Capture::Capture()
    : worker_([this](std::stop_token t) {
          try {
              run(t);
          } catch (...) {
              failed_ = true;
          }
      }) {
}

Secret Capture::next() {
    require(!failed_, "Camera unavailable or device is online");
    std::lock_guard lock(mutex_);
    return std::move(latest_);
}

void Capture::run(std::stop_token token) {
    require(offline());
    Platform platform;
    ComPtr<IMFAttributes> properties;
    ok(MFCreateAttributes(&properties, 1));
    ok(properties->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                           MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID));
    Devices devices;
    ok(MFEnumDeviceSources(properties.Get(), &devices.items, &devices.count));
    require(devices.count > 0);
    Source source;
    ok(devices.items[0]->ActivateObject(IID_PPV_ARGS(&source.device)));
    std::stop_callback stop(token, [device = source.device] { device->Shutdown(); });
    ComPtr<IMFAttributes> options;
    ok(MFCreateAttributes(&options, 1));
    ok(options->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE));
    ComPtr<IMFSourceReader> reader;
    ok(MFCreateSourceReaderFromMediaSource(source.device.Get(), options.Get(), &reader));
    constexpr DWORD stream = MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    ComPtr<IMFMediaType> rgb;
    ok(MFCreateMediaType(&rgb));
    ok(rgb->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    ok(rgb->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32));
    ok(reader->SetCurrentMediaType(stream, nullptr, rgb.Get()));
    ComPtr<IMFMediaType> type;
    ok(reader->GetCurrentMediaType(stream, &type));
    UINT32 w = 0, h = 0;
    ok(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h));
    require(w && h && w <= 8192 && h <= 8192);
    UINT32 raw = 0;
    LONG stride;
    if (SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &raw))) {
        stride = LONG(raw);
    } else {
        ok(MFGetStrideForBitmapInfoHeader(MFVideoFormat_RGB32.Data1, w, &stride));
    }
    ULONGLONG last = 0;
    while (!token.stop_requested()) {
        ComPtr<IMFSample> sample;
        DWORD flags = 0;
        ok(reader->ReadSample(stream, 0, nullptr, &flags, nullptr, &sample));
        require(!(flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM |
                           MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)));
        if (!sample || token.stop_requested() || GetTickCount64() - last < 83) {
            continue;
        }
        last = GetTickCount64();
        require(offline());
        ComPtr<IMFMediaBuffer> b;
        ok(sample->ConvertToContiguousBuffer(&b));
        Buffer data(b.Get());
        auto frame = frame_bgr(View(data.bytes, data.size), w, h, stride);
        if (token.stop_requested()) {
            break;
        }
        std::lock_guard lock(mutex_);
        latest_ = std::move(frame);
    }
}
} // namespace asc::win
