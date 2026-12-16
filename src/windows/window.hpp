#pragma once
#include "core/input.hpp"
#include "core/photo.hpp"
#include <windows.h>
#include <string>
#include <string_view>
#include <vector>
#include <optional>

namespace asc::win {
using Str = std::wstring;
using Text = std::wstring_view;
constexpr int width = 816, height = 636;
constexpr COLORREF bg = RGB(14, 20, 29), panel = RGB(23, 32, 45), raised = RGB(35, 47, 64),
                   muted = RGB(167, 184, 202), ink = RGB(239, 245, 253), accent = RGB(112, 232, 193),
                   dim = RGB(31, 65, 68), edge = RGB(51, 68, 89), warn = RGB(255, 177, 125);

struct Box {
    int x, y, w, h;

    bool hit(int a, int b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};

struct Canvas {
    HDC dc;
    explicit Canvas(HDC handle, int w = width, int h = height);
    void fill(Box b, COLORREF color, int radius = 0);
    void label(Box b, Text s, int size = 18, COLORREF color = ink, int weight = FW_NORMAL,
               bool center = false, bool mono = false);
    void button(Box b, Text caption, bool primary = false, bool enabled = true);
    void header(Text status);
    void code(std::string_view fingerprint);
    void plaintext(View data, int y, COLORREF color = ink);
    void image(View data, int x, int y, int w = 640, int h = 480);
};

inline uint64_t now() {
    return GetTickCount64();
}

Str wide(std::string_view ascii);
Secret read_pad(size_t n);
bool pad_option();
std::optional<Str> choose(HWND owner, bool save, bool request);
Bytes read_packet(const Str& path, size_t exact);
void write_new(const Str& path, View data);

struct Window {
    HWND hwnd = nullptr;
    bool focused = false;
    bool ready = false;
    virtual ~Window() = default;
    virtual void paint(Canvas&) = 0;
    virtual void click(int x, int y) = 0;

    virtual void key(unsigned) {}

    virtual void release() {}

    virtual void interrupt(bool end) = 0;
    virtual void tick() = 0;
    virtual void failed(Text reason) = 0;
    void redraw(bool immediate = false);
    void create(HINSTANCE instance, const wchar_t* title);
    int run(HINSTANCE instance, const wchar_t* title);
    static LRESULT CALLBACK route(HWND, UINT, WPARAM, LPARAM);
};
} // namespace asc::win
