#include "tools_ui.h"
#include <dwmapi.h>
#include "store.h"

namespace tools {
namespace G = Gdiplus;
Host host;
ToolSettings* settings;
HINSTANCE module_;

bool Buffer::size(int width, int height) {
    width = max(1, width);
    height = max(1, height);
    if (px && w == width && h == height) return true;
    free();
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof bi.bmiHeader, width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    dc = CreateCompatibleDC(nullptr);
    bmp = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!bmp) { free(); return false; }
    old = SelectObject(dc, bmp);
    px = static_cast<uint32_t*>(bits);
    w = width;
    h = height;
    return true;
}

void Buffer::free() {
    if (dc && old) SelectObject(dc, old);
    if (bmp) DeleteObject(bmp);
    if (dc) DeleteDC(dc);
    dc = nullptr; bmp = nullptr; old = nullptr; px = nullptr; w = h = 0;
}

uint32_t mix(uint32_t a, uint32_t b, double t) {
    uint32_t out = 0;
    for (int k = 16; k >= 0; k -= 8) out |= uint32_t((a >> k & 255) + (double(b >> k & 255) - (a >> k & 255)) * t + 0.5) << k;
    return out;
}

int window_dpi(HWND h) {
    const int d = h ? int(GetDpiForWindow(h)) : 0;
    return d >= 96 && d <= 480 ? d : 96;
}

void dress(HWND h) {
    auto ref = [](uint32_t c) { return COLORREF(RGB(c >> 16 & 255, c >> 8 & 255, c & 255)); };
    const COLORREF back = ref(host.look(theme::PANEL)), ink = ref(host.look(theme::TEXT));
    DwmSetWindowAttribute(h, 35, &back, sizeof back);   // caption and its text; older Windows ignores them
    DwmSetWindowAttribute(h, 36, &ink, sizeof ink);
}

HWND make_window(const wchar_t* cls, const wchar_t* title, WNDPROC proc, const RECT& last, int width, int height) {
    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.hInstance = module_;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.lpszClassName = cls;
    RegisterClassW(&c);         // a second time fails and changes nothing
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN, ex = WS_EX_TOOLWINDOW;
    RECT r = last;
    if (IsRectEmpty(&r) || !MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) {
        const int dpi = window_dpi(host.owner);
        r = {0, 0, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96)};
        AdjustWindowRectExForDpi(&r, style, FALSE, ex, UINT(dpi));
        MONITORINFO mi{sizeof mi, {}, {}, 0};
        GetMonitorInfoW(MonitorFromWindow(host.owner, MONITOR_DEFAULTTOPRIMARY), &mi);
        const int w = r.right - r.left, hh = int(min(r.bottom - r.top, mi.rcWork.bottom - mi.rcWork.top));
        const int x = mi.rcWork.right - w - MulDiv(300, dpi, 96), y = mi.rcWork.top + min(MulDiv(110, dpi, 96), int(mi.rcWork.bottom - mi.rcWork.top) - hh);
        r = {max(x, int(mi.rcWork.left)), y, max(x, int(mi.rcWork.left)) + w, y + hh};
    }
    HWND h = CreateWindowExW(ex, cls, title, style, r.left, r.top, r.right - r.left, r.bottom - r.top, host.owner, nullptr, module_, nullptr);
    if (!h) return nullptr;
    dress(h);
    ShowWindow(h, SW_SHOWNOACTIVATE);
    return h;
}

void remember(HWND h, RECT* where) { if (!IsIconic(h)) GetWindowRect(h, where); }

void back_to_sai() { if (host.owner && IsWindowEnabled(host.owner)) SetForegroundWindow(host.owner); }

void text(G::Graphics& g, const std::wstring& s, const RECT& r, double size, uint32_t color, int align) {
    G::FontFamily fam(L"Microsoft YaHei UI");
    G::Font f(&fam, G::REAL(size), G::FontStyleRegular, G::UnitPixel);
    G::StringFormat way(G::StringFormatFlagsNoWrap);
    way.SetAlignment(align == 0 ? G::StringAlignmentNear : align == 1 ? G::StringAlignmentCenter : G::StringAlignmentFar);
    way.SetLineAlignment(G::StringAlignmentCenter);
    G::SolidBrush b(argb(color));
    g.DrawString(s.c_str(), -1, &f, G::RectF(G::REAL(r.left), G::REAL(r.top), G::REAL(r.right - r.left), G::REAL(r.bottom - r.top)), &way, &b);
}

void rounded(G::Graphics& g, const RECT& r, int radius, uint32_t fill, uint32_t edge) {
    const G::SmoothingMode before = g.GetSmoothingMode();
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    const int d = 2 * radius, right = r.right - 1, bottom = r.bottom - 1;
    G::GraphicsPath path;
    path.AddArc(int(r.left), int(r.top), d, d, 180, 90);
    path.AddArc(right - d, int(r.top), d, d, 270, 90);
    path.AddArc(right - d, bottom - d, d, d, 0, 90);
    path.AddArc(int(r.left), bottom - d, d, d, 90, 90);
    path.CloseFigure();
    G::SolidBrush inside(argb(fill));
    G::Pen line(argb(edge));
    g.FillPath(&inside, &path);
    g.DrawPath(&line, &path);
    g.SetSmoothingMode(before);
}

void tab(G::Graphics& g, const wchar_t* s, const RECT& r, double size, bool on) {
    rounded(g, r, max(3, int(size * 6 / 13)), host.look(on ? theme::SELECTED : theme::PANEL), host.look(theme::BORDER));
    text(g, s, r, size, host.look(theme::TEXT));
}

void init(HINSTANCE module, const Host& h, ToolSettings* s) {
    module_ = module;
    host = h;
    settings = s;
    static ULONG_PTR gdip;
    if (!gdip) { G::GdiplusStartupInput in; G::GdiplusStartup(&gdip, &in, nullptr); }
}

}  // namespace tools
