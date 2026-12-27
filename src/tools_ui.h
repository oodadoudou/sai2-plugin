#pragma once
// Small things both tool windows need.
#include "tools.h"
#include <objidl.h>
#include <windowsx.h>
#include <algorithm>
#include <string>
using std::max;
using std::min;
#include <gdiplus.h>
#include "core/theme.h"

namespace tools {
extern Host host;
extern ToolSettings* settings;
extern HINSTANCE module_;

struct Buffer {                 // a 32-bit picture GDI can draw on and code can write to
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old = nullptr;
    uint32_t* px = nullptr;     // top row first
    int w = 0, h = 0;
    bool size(int width, int height);   // false: no memory
    void free();
    ~Buffer() { free(); }
};

inline Gdiplus::Color argb(uint32_t c, int a = 255) { return Gdiplus::Color(BYTE(a), BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); }
uint32_t mix(uint32_t a, uint32_t b, double t);
int window_dpi(HWND h);
// Creates a resizable tool window over SAI2, at its last place if that is still on a screen.
HWND make_window(const wchar_t* cls, const wchar_t* title, WNDPROC proc, const RECT& last, int width, int height);
void dress(HWND h);             // title bar in SAI2's colours
void remember(HWND h, RECT* where);
void back_to_sai();             // keyboard focus returns to the drawing
void text(Gdiplus::Graphics& g, const std::wstring& s, const RECT& r, double size, uint32_t color, int align = 1);   // 0 left 1 centre 2 right
void rounded(Gdiplus::Graphics& g, const RECT& r, int radius, uint32_t fill, uint32_t edge);
void tab(Gdiplus::Graphics& g, const wchar_t* s, const RECT& r, double size, bool on);
void gray_look();
void gray_close();
}  // namespace tools
