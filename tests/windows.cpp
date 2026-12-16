#include "windows/client.hpp"
#include "windows/capture.hpp"
#include "net/socket.hpp"
#include <wtsapi32.h>
#include <thread>
#include <iostream>

using namespace asc;
using namespace asc::win;
using namespace std::chrono_literals;

namespace {
void test_pipe(bool truncated) {
    HANDLE input = nullptr, output = nullptr;
    auto original = GetStdHandle(STD_INPUT_HANDLE);
    require(CreatePipe(&input, &output, nullptr, 4096));
    require(SetStdHandle(STD_INPUT_HANDLE, input));
    Secret material(65536);
    randomize(material.edit());
    std::jthread writer([&]() {
        DWORD n = 0;
        WriteFile(output, material.data(), truncated ? 512 : DWORD(material.size()), &n, nullptr);
        CloseHandle(output);
    });
    bool rejected = false;
    try {
        auto pad = read_pad(material.size());
        require(std::ranges::equal(material.view(), pad.view()));
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(SetStdHandle(STD_INPUT_HANDLE, original));
    require(rejected == truncated);
}

void test_window() {
    Client a, b;
    HINSTANCE app = GetModuleHandleW(nullptr);
    a.create(app, L"ASC test A");
    b.create(app, L"ASC test B");
    DWORD affinity = 0;
    require(GetWindowDisplayAffinity(a.hwnd, &affinity) && affinity == 0x11,
            "Missing capture exclusion");
    SendMessageW(a.hwnd, WM_SETFOCUS, 0, 0);
    SendMessageW(b.hwnd, WM_SETFOCUS, 0, 0);
    b.config.host = false;
    {
        net::Socket temp(socket(AF_INET, SOCK_STREAM, 0), {});
        sockaddr_in sa = net::address("127.0.0.1", 1);
        sa.sin_port = 0;
        temp.bind_to(sa);
        net::Len len = sizeof sa;
        require(getsockname(temp.fd, reinterpret_cast<sockaddr*>(&sa), &len) == 0);
        a.settings[1] = b.settings[1] = std::to_string(ntohs(sa.sin_port));
    }
    auto wait = [&](auto f) {
        auto end = now() + 5000;
        while (!f()) {
            require(now() < end, "UI state timeout");
            a.tick();
            b.tick();
            std::this_thread::sleep_for(10ms);
        }
    };
    a.click(600, 552);
    std::this_thread::sleep_for(80ms);
    b.click(600, 552);
    wait([&] { return a.live->size() && b.live->size(); });
    require(a.live->fingerprint() == b.live->fingerprint());
    a.click(450, 500);
    b.click(450, 500);
    wait([&] { return a.live->active() && b.live->active(); });
    auto type = [&]() {
        SendMessageW(a.hwnd, WM_CHAR, 'a', 0);
        require(!a.keyboard.size(), "System IME input accepted");
        for (Byte key : Bytes{'a', 'b', 'd'}) {
            auto layout = a.keyboard.layout();
            auto pos = keybox(int(std::ranges::find(layout, key) - layout.begin()));
            a.click(pos.x + 4, pos.y + 4);
        }
        require(a.keyboard.size() == 3, "Keyboard did not compose");
    };
    type();
    SendMessageW(a.hwnd, WM_KILLFOCUS, 0, 0);
    require(!a.keyboard.size(), "Draft survived focus loss");
    SendMessageW(a.hwnd, WM_SETFOCUS, 0, 0);
    for (int i = 0; i < 3; ++i) {
        type();
        a.click(580, 490);
        require(!a.keyboard.size() && !a.mask.empty());
        wait([&] { return b.live->pending(); });
        b.click(70, 565);
        require(b.showing && std::ranges::equal(b.exposed.contents(now()), Bytes{'a', 'b', 'd'}));
        if (i == 0) {
            SendMessageW(b.hwnd, WM_LBUTTONUP, 0, 0);
        }
        if (i == 1) {
            SendMessageW(b.hwnd, WM_KILLFOCUS, 0, 0);
        }
        if (i == 2) {
            SendMessageW(b.hwnd, WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0);
        }
        require(!b.showing && b.exposed.contents(now()).empty(), "Read window not cleared");
        if (i < 2) {
            require(!b.live->pending());
            SendMessageW(b.hwnd, WM_SETFOCUS, 0, 0);
            b.click(70, 565);
            require(!b.showing);
        }
    }
    require(!b.live, "Session survived a simulated lock");
    a.interrupt(true);
    DestroyWindow(b.hwnd);
    DestroyWindow(a.hwnd);
}
} // namespace

int main() try {
    init_crypto();
    net::start();
    Bytes pixels(4 * 3 * 4, 0);
    pixels[0] = 9;
    pixels[32] = 83;
    require(frame_bgr(pixels, 4, 3, 16).data()[0] == 9);
    require(frame_bgr(pixels, 4, 3, -16).data()[0] == 83);
    bool caught = false;
    try {
        frame_bgr(pixels, 4, 3, 8);
    } catch (...) {
        caught = true;
    }
    require(caught);
    test_pipe(false);
    test_pipe(true);
    test_window();
    std::cout << "Hidden Win32 window pair passed\n";
} catch (const std::exception& ex) {

    std::cerr << ex.what() << '\n';
    return 1;
}
