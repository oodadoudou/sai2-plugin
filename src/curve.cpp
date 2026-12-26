#include "curve.h"
#include <math.h>
#include <string.h>
#include "core/filters.h"
#include "tools_ui.h"

namespace curve {
namespace {
namespace G = Gdiplus;
using filters::KNOTS;
HWND window;
Host host;
int channel, held = -1;
unsigned bars[3][256];
bool have_bars;
const uint32_t INK[4] = {0, 0xd8453c, 0x2f9a48, 0x3f6fd8};

int* mine() { return host.points + channel * (1 + KNOTS); }
int px(int v) { return v >> 8; }
int py(int v) { return v & 255; }

RECT graph() {          // square, on the right
    RECT r;
    GetClientRect(window, &r);
    const int rim = max(4, int(r.bottom) / 50), side = min(r.bottom, r.right * 3 / 4) - 2 * rim;
    return {r.right - side - rim, rim, r.right - rim, rim + side};
}
RECT button(int i) {    // four channels, a gap, two resets
    RECT r;
    GetClientRect(window, &r);
    const int h = r.bottom / 9, w = graph().left - h / 2, y = i * (h + h / 4) + (i > 3 ? h / 2 : 0);
    return {0, graph().top + y, w, graph().top + y + h};
}
POINT place(int v) { const RECT g = graph(); return {g.left + MulDiv(px(v), g.right - g.left - 1, 255), g.bottom - 1 - MulDiv(py(v), g.bottom - g.top - 1, 255)}; }

void paint(HDC to) {
    static tools::Buffer b;
    RECT all;
    GetClientRect(window, &all);
    if (!b.size(all.right, all.bottom)) return;
    {
        G::Graphics g(b.dc);
        g.SetSmoothingMode(G::SmoothingModeNone);
        g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
        const uint32_t panel = tools::host.look(theme::PANEL), text = tools::host.look(theme::TEXT), line = tools::host.look(theme::BORDER);
        const uint32_t paper = tools::mix(panel, text, 0.06), ink = channel ? INK[channel] : text;
        g.Clear(tools::argb(panel));
        const wchar_t* const NAMES[] = {L"全部", L"红", L"绿", L"蓝", L"这条还原", L"全部还原"};
        for (int i = 0; i < 6; ++i) tools::tab(g, NAMES[i], button(i), (button(i).bottom - button(i).top) * 0.4, i == channel);
        const RECT r = graph();
        const int w = r.right - r.left, h = r.bottom - r.top;
        G::SolidBrush back(tools::argb(paper));
        g.FillRectangle(&back, INT(r.left), INT(r.top), w, h);
        if (have_bars) {
            unsigned most = 1;
            for (auto& c : bars) for (int i = 1; i < 255; ++i) most = max(most, c[i]);
            for (int c = 0; c < 3; ++c) {
                if (channel && channel != c + 1) continue;
                G::SolidBrush bar(tools::argb(INK[c + 1], channel ? 90 : 60));
                for (int x = 0; x < w; ++x) {
                    const int n = int(min(1.0, sqrt(double(bars[c][x * 256 / w]) / most)) * (h - 2));
                    if (n > 0) g.FillRectangle(&bar, INT(r.left) + x, INT(r.bottom) - n, 1, n);
                }
            }
        }
        G::Pen grid(tools::argb(line, 130));
        for (int i = 1; i < 4; ++i) { g.DrawLine(&grid, INT(r.left) + w * i / 4, INT(r.top), INT(r.left) + w * i / 4, INT(r.bottom)); g.DrawLine(&grid, INT(r.left), INT(r.top) + h * i / 4, INT(r.right), INT(r.top) + h * i / 4); }
        G::Pen edge(tools::argb(line));
        g.DrawRectangle(&edge, INT(r.left), INT(r.top), w - 1, h - 1);
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.DrawLine(&grid, INT(r.left), INT(r.bottom), INT(r.right), INT(r.top));
        g.SetClip(G::Rect(r.left, r.top, w, h));
        const G::REAL thick = G::REAL(max(1, h / 200));
        for (int c = 3; c >= 0; --c) {          // the others faintly, the one being edited on top
            const int k = c == 0 ? channel : c == channel ? 0 : c;
            if (k != channel && (channel == 0 ? filters::curve_is_straight(host.points + k * (1 + KNOTS)) : true)) continue;
            float t[257];
            filters::curve_table(host.points + k * (1 + KNOTS), t, 256);
            std::vector<G::PointF> line_of;
            for (int i = 0; i <= 256; ++i) line_of.push_back({G::REAL(r.left) + G::REAL(i) * G::REAL(w - 1) / 256, G::REAL(r.bottom - 1) - t[i] * G::REAL(h - 1)});
            G::Pen p(tools::argb(k ? INK[k] : text, k == channel ? 255 : 110), k == channel ? thick * 1.5f : thick);
            g.DrawLines(&p, line_of.data(), INT(line_of.size()));
        }
        g.ResetClip();
        const int d = max(5, h / 34);
        const int* c = mine();
        G::SolidBrush fill(tools::argb(paper)), full(tools::argb(ink));
        G::Pen ring(tools::argb(ink), thick * 1.5f);
        for (int i = 0; i < c[0]; ++i) {
            const POINT p = place(c[1 + i]);
            const G::Rect dot(p.x - d / 2, p.y - d / 2, d, d);
            g.FillEllipse(i == held ? &full : &fill, dot);
            g.DrawEllipse(&ring, dot);
        }
        if (held >= 0) {
            wchar_t s[40];
            swprintf(s, 40, L"%d → %d", px(c[1 + held]), py(c[1 + held]));
            const RECT where = {r.left + d, r.top + d / 2, r.right - d, r.top + d * 3};
            tools::text(g, s, where, h * 0.05, text, px(c[1 + held]) < 128 ? 2 : 0);
        }
    }
    BitBlt(to, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY);
}

void tell(int what) { InvalidateRect(window, nullptr, FALSE); host.changed(what); }
int value_at(int x, int y, bool* outside) {
    const RECT g = graph();
    const int w = g.right - g.left - 1, h = g.bottom - g.top - 1, vx = int(floor((x - g.left) * 255.0 / w + 0.5)), vy = int(floor((g.bottom - 1 - y) * 255.0 / h + 0.5));
    *outside = vx < -20 || vx > 275 || vy < -20 || vy > 275;
    return min(255, max(0, vx)) << 8 | min(255, max(0, vy));
}
void drop(int i) {          // the ends stay
    int* c = mine();
    if (c[0] <= 2) return;
    memmove(c + 1 + i, c + 2 + i, size_t(c[0] - i - 1) * sizeof *c);
    --c[0];
}
int find(int x, int y) {
    const int* c = mine();
    const RECT g = graph();
    int best = -1, near_by = max(8, int(g.bottom - g.top) / 24);
    for (int i = 0; i < c[0]; ++i) { const POINT p = place(c[1 + i]); const int d = max(abs(p.x - x), abs(p.y - y)); if (d < near_by) { near_by = d; best = i; } }
    return best;
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0; }
    case WM_LBUTTONDOWN: {
        for (int i = 0; i < 6; ++i) {
            const RECT b = button(i);
            if (!PtInRect(&b, POINT{x, y})) continue;
            if (i < 4) { channel = i; InvalidateRect(h, nullptr, FALSE); return 0; }
            if (i == 4) filters::curve_reset(mine()); else for (int c = 0; c < filters::CHANNELS; ++c) filters::curve_reset(host.points + c * (1 + KNOTS));
            tell(0); tell(1); tell(2);
            return 0;
        }
        const RECT g = graph();
        const int reach = (g.bottom - g.top) / 24;
        if (x < g.left - reach) return 0;
        held = find(x, y);
        if (held < 0) {             // a new point, where the mouse is
            int* c = mine();
            if (c[0] >= KNOTS) return 0;
            bool out;
            const int v = value_at(x, y, &out);
            int i = 0;
            while (i < c[0] && px(c[1 + i]) < px(v)) ++i;
            if (i < c[0] && px(c[1 + i]) == px(v)) { held = i; c[1 + i] = v; }
            else { memmove(c + 2 + i, c + 1 + i, size_t(c[0] - i) * sizeof *c); c[1 + i] = v; ++c[0]; held = i; }
        }
        SetCapture(h);
        tell(0);
        tell(1);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (held < 0) return 0;
        int* c = mine();
        bool out;
        int v = value_at(x, y, &out);
        const bool end = held == 0 || held == c[0] - 1;
        if (out && !end) { drop(held); held = -1; ReleaseCapture(); tell(1); tell(2); return 0; }     // pulled off the graph
        const int low = held ? px(c[held]) + 1 : 0, high = held < c[0] - 1 ? px(c[2 + held]) - 1 : 255;
        v = min(high, max(low, px(v))) << 8 | py(v);
        if (v != c[1 + held]) { c[1 + held] = v; tell(1); }
        return 0;
    }
    case WM_LBUTTONUP: if (held >= 0) { held = -1; ReleaseCapture(); tell(2); } return 0;
    case WM_CAPTURECHANGED: if (held >= 0 && HWND(l) != h) { held = -1; tell(2); } return 0;
    case WM_RBUTTONDOWN: { const int i = find(x, y); if (held < 0 && i > 0 && i < mine()[0] - 1) { drop(i); tell(0); tell(1); tell(2); } return 0; }
    case WM_APP: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_NCDESTROY: if (window == h) window = nullptr; held = -1; break;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

HWND open(HWND dialog, const RECT& r, HINSTANCE module, const Host& h) {
    static HINSTANCE registered;
    if (registered != module) {
        WNDCLASSW c{};
        c.lpfnWndProc = proc;
        c.hInstance = module;
        c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_CROSS));
        c.lpszClassName = L"Sai2PluginCurve";
        RegisterClassW(&c);
        registered = module;
    }
    host = h;
    channel = 0;
    held = -1;
    window = CreateWindowExW(0, L"Sai2PluginCurve", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, r.left, r.top, r.right - r.left, r.bottom - r.top, dialog, nullptr, module, nullptr);
    if (window) SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return window;
}

void histogram(const unsigned (*counts)[256]) {
    have_bars = counts != nullptr;
    if (counts) memcpy(bars, counts, sizeof bars);
    if (HWND h = window) PostMessageW(h, WM_APP, 0, 0);
}

void close() { if (window) DestroyWindow(window); }
}  // namespace curve
