#include "tip.h"
#include "tools_ui.h"

namespace tip {
using namespace tools;
namespace G = Gdiplus;
namespace {
constexpr wchar_t CLASS[] = L"Sai2PluginTip";
constexpr UINT WAIT = 350;
constexpr int TEXT_SIZE = 12, PAD = 8, WIDEST = 320;
HWND self, host_of;
RECT spot;
std::wstring words;

int px(int v) { return MulDiv(v, window_dpi(host_of), 96); }

void paint(HDC dc, int w, int h) {
    Buffer b;
    if (!b.size(w, h)) return;
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    g.Clear(argb(host.look(theme::PANEL)));
    G::FontFamily family(L"Microsoft YaHei UI");
    G::Font font(&family, G::REAL(px(TEXT_SIZE)), G::FontStyleRegular, G::UnitPixel);
    G::SolidBrush ink(argb(host.look(theme::TEXT)));
    const G::RectF box(G::REAL(px(PAD)), G::REAL(px(PAD) * 3 / 4), G::REAL(w - 2 * px(PAD) + 2), G::REAL(h));
    g.DrawString(words.c_str(), -1, &font, box, nullptr, &ink);
    G::Pen edge(argb(host.look(theme::BORDER)));
    g.DrawRectangle(&edge, 0, 0, w - 1, h - 1);
    g.Flush(G::FlushIntentionSync);
    BitBlt(dc, 0, 0, w, h, b.dc, 0, 0, SRCCOPY);
}

void show() {
    SIZE size{};
    {
        HDC dc = GetDC(self);
        G::Graphics g(dc);
        g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
        G::FontFamily family(L"Microsoft YaHei UI");
        G::Font font(&family, G::REAL(px(TEXT_SIZE)), G::FontStyleRegular, G::UnitPixel);
        G::RectF got;
        g.MeasureString(words.c_str(), -1, &font, G::RectF(0, 0, G::REAL(px(WIDEST)), 10000), nullptr, &got);
        size = {LONG(got.Width) + 2 * px(PAD) + 2, LONG(got.Height) + px(PAD) * 3 / 2};
        ReleaseDC(self, dc);
    }
    RECT r = spot;
    MapWindowPoints(host_of, nullptr, reinterpret_cast<POINT*>(&r), 2);
    MONITORINFO screen{sizeof screen, {}, {}, 0};
    GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &screen);
    const RECT& work = screen.rcWork;
    const int x = max(int(work.left), min(int(r.left + r.right - size.cx) / 2, int(work.right - size.cx)));
    const int below = r.bottom + px(6), y = below + size.cy <= work.bottom ? below : r.top - px(6) - size.cy;
    SetWindowPos(self, HWND_TOPMOST, x, y, size.cx, size.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(self, nullptr, FALSE);
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_ERASEBKGND: return 1;
    case WM_TIMER: KillTimer(h, 1); if (IsWindowVisible(host_of)) show(); return 0;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); paint(dc, r.right, r.bottom); EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY: self = nullptr; break;
    }
    return DefWindowProcW(h, m, w, l);
}
}

void at(HWND from, const RECT& client, const std::wstring& text) {
    if (text.empty()) { off(); return; }
    if (host_of == from && EqualRect(&spot, &client) && words == text) return;
    if (!self) {
        WNDCLASSW c{};
        c.lpfnWndProc = proc;
        c.hInstance = module_;
        c.lpszClassName = CLASS;
        RegisterClassW(&c);
        self = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_TOPMOST, CLASS, L"", WS_POPUP, 0, 0, 1, 1, host.owner, nullptr, module_, nullptr);
        if (!self) return;
    }
    const bool shown = IsWindowVisible(self);
    host_of = from;
    spot = client;
    words = text;
    TRACKMOUSEEVENT leave{sizeof leave, TME_LEAVE, from, 0};
    TrackMouseEvent(&leave);
    if (shown) show(); else SetTimer(self, 1, WAIT, nullptr);
}
int over(HWND from, POINT mouse, int count, const std::function<RECT(int)>& rect, const std::function<std::wstring(int)>& name) {
    for (int i = 0; i < count; ++i) { const RECT r = rect(i); if (PtInRect(&r, mouse)) { at(from, r, name(i)); return i; } }
    off();
    return -1;
}
void off() {
    host_of = nullptr;
    words.clear();
    if (self) { KillTimer(self, 1); ShowWindow(self, SW_HIDE); }
}
void close() { if (self) DestroyWindow(self); UnregisterClassW(CLASS, module_); }
}
