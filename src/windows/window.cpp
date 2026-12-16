#include "windows/window.hpp"
#include <windowsx.h>
#include <imm.h>
#include <wtsapi32.h>
#include <commdlg.h>
#include <shellapi.h>
#include <algorithm>
#include <array>
#include <memory>

namespace asc::win {
Str wide(std::string_view ascii) {
    return Str(ascii.begin(), ascii.end());
}

Canvas::Canvas(HDC handle, int w, int h) : dc(handle) {
    SetMapMode(dc, MM_ANISOTROPIC);
    SetWindowExtEx(dc, width, height, nullptr);
    SetViewportExtEx(dc, w, h, nullptr);
    SetBkMode(dc, TRANSPARENT);
    fill({0, 0, width, height}, bg);
}

void Canvas::fill(Box b, COLORREF color, int radius) {
    auto brush = CreateSolidBrush(color);
    auto prev = SelectObject(dc, brush);
    auto old = SelectObject(dc, GetStockObject(NULL_PEN));
    if (radius) {
        RoundRect(dc, b.x, b.y, b.x + b.w, b.y + b.h, radius, radius);
    } else {
        Rectangle(dc, b.x, b.y, b.x + b.w + 1, b.y + b.h + 1);
    }
    SelectObject(dc, old);
    SelectObject(dc, prev);
    DeleteObject(brush);
}

static HFONT font(int size, int weight, bool mono) {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                       mono ? L"Consolas" : L"Microsoft YaHei UI");
}

void Canvas::label(Box b, Text s, int size, COLORREF color, int weight, bool center, bool mono) {
    auto f = font(size, weight, mono);
    auto old = SelectObject(dc, f);
    SetTextColor(dc, color);
    RECT r{b.x, b.y, b.x + b.w, b.y + b.h};
    DrawTextW(dc, s.data(), int(s.size()), &r,
              DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER | DT_END_ELLIPSIS |
                  (center ? DT_CENTER : DT_LEFT));
    SelectObject(dc, old);
    DeleteObject(f);
}

void Canvas::button(Box b, Text caption, bool primary, bool enabled) {
    fill(b, !enabled ? panel : primary ? accent : raised, 14);
    label(b, caption, 17, !enabled ? muted : primary ? bg : ink, FW_SEMIBOLD, true);
}

void Canvas::header(Text status) {
    fill({32, 24, 36, 36}, dim, 12);
    fill({43, 31, 14, 15}, accent, 10);
    fill({46, 34, 8, 11}, dim, 6);
    fill({40, 39, 20, 14}, accent, 5);
    fill({49, 43, 3, 6}, dim, 2);
    label({80, 20, 365, 42}, L"AbsoluteSecureChat", 23, ink, FW_BOLD);
    label({449, 24, 335, 36}, status, 16, accent, FW_SEMIBOLD);
    fill({32, 79, 752, 1}, edge);
}

void Canvas::code(std::string_view id) {
    require(id.size() == 64);
    fill({64, 222, 688, 150}, panel, 18);
    for (int row = 0; row < 2; ++row) {
        Str part;
        for (int j = 0; j < 8; ++j) {
            if (j) {
                part += L' ';
            }
            part += wide(id.substr(row * 32 + j * 4, 4));
        }
        label({68, 241 + row * 55, 680, 51}, part, 27, accent, FW_BOLD, true, true);
    }
}

void Canvas::plaintext(View data, int y, COLORREF color) {
    // No edit control, clipboard, window title or formatted copy of message text.
    auto f = font(23, FW_SEMIBOLD, true);
    auto old = SelectObject(dc, f);
    SetTextColor(dc, color);
    for (size_t p = 0; p < data.size(); p += 48) {
        auto n = std::min(size_t(48), data.size() - p);
        TextOutA(dc, 64, y + int(p / 48) * 28, reinterpret_cast<const char*>(data.data() + p), int(n));
    }
    GdiFlush();
    SelectObject(dc, old);
    DeleteObject(f);
}

void Canvas::image(View data, int x, int y, int w, int h) {
    require(data.size() == photo_size);
    BITMAPINFO bi{};
    auto& info = bi.bmiHeader;
    info.biSize = sizeof info;
    info.biWidth = photo_width;
    info.biHeight = -LONG(photo_height);
    info.biPlanes = 1;
    info.biBitCount = 24;
    info.biCompression = BI_RGB;
    StretchDIBits(dc, x, y, w, h, 0, 0, photo_width, photo_height, data.data(), &bi, DIB_RGB_COLORS,
                  SRCCOPY);
    GdiFlush();
}

bool pad_option() {
    int n = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &n);
    require(args != nullptr);
    bool pad = n == 2 && Text(args[1]) == L"--otp";
    LocalFree(args);
    require(n == 1 || pad, "Only --otp is accepted");
    return pad;
}

Secret read_pad(size_t size) {
    auto pipe = GetStdHandle(STD_INPUT_HANDLE);
    require(pipe && GetFileType(pipe) == FILE_TYPE_PIPE, "OTP requires a fresh binary input pipe");
    std::unique_ptr<void, decltype(&CloseHandle)> owner(pipe, CloseHandle);
    Secret pad(size);
    auto deadline = now() + 5000;
    for (size_t used = 0; used < size;) {
        DWORD n = 0, available = 0;
        require(now() < deadline && PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr),
                "OTP pipe missing or timed out");
        if (!available) {
            Sleep(5);
            continue;
        }
        auto chunk = std::min(available, DWORD(size - used));
        require(ReadFile(pipe, pad.data() + used, chunk, &n, nullptr) && n, "OTP pipe incomplete");
        used += n;
    }
    return pad;
}

std::optional<Str> choose(HWND owner, bool save, bool request) {
    wchar_t path[4096]{};
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = owner;
    o.lpstrFile = path;
    o.nMaxFile = 4096;
    o.lpstrFilter =
        request ? L"ASC request (*.asq)\0*.asq\0\0" : L"ASC encrypted photo (*.asc)\0*.asc\0\0";
    o.lpstrDefExt = request ? L"asq" : L"asc";
    o.Flags = OFN_DONTADDTORECENT | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_NODEREFERENCELINKS |
              (save ? OFN_NOTESTFILECREATE : OFN_FILEMUSTEXIST);
    if (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) {
        return Str(path);
    }
    return {};
}

namespace {
struct File {
    HANDLE handle;

    ~File() {
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
        }
    }
};
} // namespace

Bytes read_packet(const Str& path, size_t exact) {
    File f{CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    LARGE_INTEGER size{};
    require(f.handle != INVALID_HANDLE_VALUE && GetFileType(f.handle) == FILE_TYPE_DISK &&
                GetFileSizeEx(f.handle, &size) && size.QuadPart == LONGLONG(exact),
            "Invalid packet file");
    Bytes buf(exact);
    DWORD n = 0;
    require(ReadFile(f.handle, buf.data(), DWORD(exact), &n, nullptr) && n == exact, "Read failed");
    return buf;
}

void write_new(const Str& path, View data) {
    File f{CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                       FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, nullptr)};
    require(f.handle != INVALID_HANDLE_VALUE && GetFileType(f.handle) == FILE_TYPE_DISK,
            "Choose a new file name");
    DWORD written = 0;
    require(WriteFile(f.handle, data.data(), DWORD(data.size()), &written, nullptr) &&
                written == data.size() && FlushFileBuffers(f.handle),
            "Export failed");
}

void Window::redraw(bool immediate) {
    InvalidateRect(hwnd, nullptr, FALSE);
    if (immediate) {
        UpdateWindow(hwnd);
    }
}

LRESULT CALLBACK Window::route(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto* self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        self->hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto self = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(h, m, w, l);
    }
    auto lose = [&](bool end) {
        self->focused = false;
        self->interrupt(end);
        self->redraw(true);
    };
    try {
        switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINT:
        case WM_PRINTCLIENT:
        case WM_CHAR:
        case WM_IME_CHAR:
        case WM_PASTE:
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT r{};
            GetClientRect(h, &r);
            try {
                if (r.right > 0 && r.bottom > 0) {
                    Canvas canvas(dc, r.right, r.bottom);
                    if (self->ready) {
                        self->paint(canvas);
                    }
                }
            } catch (...) {
                EndPaint(h, &ps);
                throw;
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_SETFOCUS:
            self->focused = true;
            self->redraw();
            return 0;
        case WM_KILLFOCUS:
            lose(false);
            return 0;
        case WM_ACTIVATEAPP:
            if (!w) {
                lose(false);
            }
            break;
        case WM_SIZE:
            if (w == SIZE_MINIMIZED) {
                lose(false);
            }
            break;
        case WM_CANCELMODE:
        case WM_ENTERSIZEMOVE:
            self->interrupt(false);
            self->redraw(true);
            break;
        case WM_DISPLAYCHANGE:
        case WM_WTSSESSION_CHANGE:
            self->interrupt(true);
            self->redraw(true);
            return 0;
        case WM_POWERBROADCAST:
            self->interrupt(true);
            self->redraw(true);
            return TRUE;
        case WM_QUERYENDSESSION:
            lose(true);
            return TRUE;
        case WM_TIMER:
            if (self->ready) {
                self->tick();
            }
            return 0;
        case WM_KEYDOWN:
            if (self->ready && self->focused && !(l & (1LL << 30))) {
                self->key(unsigned(w));
            }
            self->redraw();
            return 0;
        case WM_LBUTTONDOWN:
            if (self->ready && self->focused) {
                RECT r{};
                GetClientRect(h, &r);
                if (r.right && r.bottom) {
                    self->click(GET_X_LPARAM(l) * width / r.right, GET_Y_LPARAM(l) * height / r.bottom);
                }
                self->redraw();
            }
            return 0;
        case WM_CAPTURECHANGED:
        case WM_LBUTTONUP:
            self->release();
            if (GetCapture() == h) {
                ReleaseCapture();
            }
            self->redraw(true);
            return 0;
        case WM_CLOSE:
            lose(true);
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            KillTimer(h, 1);
            WTSUnRegisterSessionNotification(h);
            PostQuitMessage(0);
            return 0;
        }
    } catch (const std::exception& ex) {
        self->failed(wide(ex.what()));
        self->redraw();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

void Window::create(HINSTANCE instance, const wchar_t* title) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = L"ASC.Private.1";
    cls.lpfnWndProc = route;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    require(RegisterClassW(&cls) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
    constexpr DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    UINT dpi = GetDpiForSystem();
    RECT space{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &space, 0);
    double scale = std::min({dpi / 96.0, (space.right - 40.0) / width, (space.bottom - 92.0) / height});
    RECT r{0, 0, LONG(width * scale), LONG(height * scale)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    require(CreateWindowExW(0, cls.lpszClassName, title, style, CW_USEDEFAULT, CW_USEDEFAULT,
                            r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance,
                            this) != nullptr);
    ImmAssociateContext(hwnd, nullptr);
    require(SetWindowDisplayAffinity(hwnd, 0x11) != 0, "Windows capture protection unavailable");
    require(WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION) != 0,
            "Session notifications unavailable");
    require(SetTimer(hwnd, 1, 50, nullptr) != 0);
    ready = true;
}

int Window::run(HINSTANCE instance, const wchar_t* title) {
    create(instance, title);
    ShowWindow(hwnd, SW_SHOW);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        DispatchMessageW(&msg);
    }
    return 0;
}
} // namespace asc::win
