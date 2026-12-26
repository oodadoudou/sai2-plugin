#include "thumb.h"
#include <stdio.h>
#include <atomic>
#include <memory>
#include <vector>
#include "bridge.h"
#include "sai.h"
#include "tools_ui.h"
#include "view.h"

extern HMODULE g_module;

namespace thumb {
namespace {
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginThumb";
constexpr DWORD REST_MS = 350;
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
HWND popup;
tools::Buffer shot;
UINT_PTR timer;
std::atomic<bool> waiting{false}, on{true};
int resting = -1, shown = -1;   // layer ids
DWORD since;

void hide() { if (popup && IsWindowVisible(popup)) ShowWindow(popup, SW_HIDE); shown = -1; }

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); if (shot.dc) BitBlt(dc, 0, 0, shot.w, shot.h, shot.dc, 0, 0, SRCCOPY); EndPaint(h, &ps); return 0; }
    }
    return DefWindowProcW(h, m, w, l);
}

struct Tiles {
    void* image;
    const uint8_t** state;
    const uint64_t** cell;
    int x0, y0, x1, y1;
    void (*unpack)(void*, const void*, int);
};
bool tiles_of(void* layer, Tiles* t) {
    t->image = in<void*>(layer, 0xf0);
    if (!t->image || in<int>(layer, 0x204) != 4) return false;
    t->state = in<const uint8_t**>(t->image, 0);
    t->cell = in<const uint64_t**>(t->image, 8);
    t->x0 = in<int>(t->image, 0x20); t->y0 = in<int>(t->image, 0x24); t->x1 = in<int>(t->image, 0x28); t->y1 = in<int>(t->image, 0x2c);
    t->unpack = in<uint8_t>(layer, 0x208) == 1 ? reinterpret_cast<void (*)(void*, const void*, int)>(in<uintptr_t>(in<void*>(layer, 0x18), 0x338)) : nullptr;
    return in<uint8_t>(layer, 0x208) <= 1;
}
// One tile as b, g, r, alpha; false: empty.
bool tile(const Tiles& t, int x, int y, uint16_t* out) {
    const uint8_t s = t.state[y][x];
    if (s & 1) { if (t.unpack) t.unpack(out, reinterpret_cast<const void*>(t.cell[y][x]), 1024); else memcpy(out, reinterpret_cast<const void*>(t.cell[y][x]), 8192); return true; }
    if (!(s & 2) || !t.cell[y][x]) return false;
    alignas(16) uint64_t flat[2] = {t.cell[y][x], 0}, px[2] = {};
    if (t.unpack) t.unpack(px, flat, 1); else px[0] = flat[0];
    for (int i = 0; i < 1024; ++i) memcpy(out + i * 4, px, 8);
    return px[0] != 0;
}

// The painted part of the layer, shrunk to fit; false: nothing painted.
bool make(void* layer, int most) {
    Tiles t;
    void* doc = view::doc();
    if (!doc || !tiles_of(layer, &t)) return false;
    const RECT canvas = in<RECT>(doc, 0x20);
    alignas(16) uint16_t px[4096];
    RECT r = {LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
    for (int y = t.y0; y < t.y1; ++y) for (int x = t.x0; x < t.x1; ++x) {
        const RECT whole = {x * 32, y * 32, x * 32 + 32, y * 32 + 32};
        if (whole.left >= r.left && whole.top >= r.top && whole.right <= r.right && whole.bottom <= r.bottom) continue;     // cannot make it larger
        if (!tile(t, x, y, px)) continue;
        for (int i = 0; i < 1024; ++i) if (px[i * 4 + 3] > 100) {
            const LONG a = whole.left + i % 32, b = whole.top + i / 32;
            r.left = min(r.left, a); r.top = min(r.top, b); r.right = max(r.right, a + 1); r.bottom = max(r.bottom, b + 1);
        }
    }
    if (r.left > r.right || !IntersectRect(&r, &r, &canvas)) return false;
    const int w0 = r.right - r.left, h0 = r.bottom - r.top, margin = max(6, most / 40), foot = max(18, most / 16);
    const double k = min(1.0, double(most) / max(w0, h0));
    const int w = max(1, int(w0 * k)), h = max(1, int(h0 * k)), wide = max(w, most / 2);
    if (!shot.size(wide + 2 * margin, h + 2 * margin + foot)) return false;
    // Every canvas pixel is added to the small one it falls in.
    std::vector<uint64_t> sum(size_t(w) * size_t(h) * 4);
    std::vector<uint32_t> count(size_t(w) * size_t(h));
    std::vector<int> col(static_cast<size_t>(w0)), row(static_cast<size_t>(h0));
    for (int i = 0; i < w0; ++i) col[size_t(i)] = min(w - 1, int((i + 0.5) * k));
    for (int i = 0; i < h0; ++i) row[size_t(i)] = min(h - 1, int((i + 0.5) * k));
    for (int y = r.top >> 5; y <= (r.bottom - 1) >> 5; ++y) for (int x = r.left >> 5; x <= (r.right - 1) >> 5; ++x) {
        if (x < t.x0 || y < t.y0 || x >= t.x1 || y >= t.y1 || !tile(t, x, y, px)) memset(px, 0, sizeof px);
        for (int i = 0; i < 1024; ++i) {
            const int a = x * 32 + i % 32 - r.left, b = y * 32 + i / 32 - r.top;
            if (a < 0 || b < 0 || a >= w0 || b >= h0) continue;
            const size_t at = size_t(row[size_t(b)]) * size_t(w) + size_t(col[size_t(a)]);
            for (int c = 0; c < 4; ++c) sum[at * 4 + size_t(c)] += px[i * 4 + c];
            ++count[at];
        }
    }
    {
        G::Graphics g(shot.dc);
        g.Clear(tools::argb(tools::host.look(theme::PANEL)));
        g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
        wchar_t s[80];
        swprintf(s, 80, L"%d × %d 像素", w0, h0);
        tools::text(g, s, {0, h + 2 * margin - margin / 2, shot.w, shot.h - margin / 2}, foot * 0.66, tools::host.look(theme::TEXT));
        G::Pen edge(tools::argb(tools::host.look(theme::BORDER)));
        g.DrawRectangle(&edge, 0, 0, shot.w - 1, shot.h - 1);
        g.DrawRectangle(&edge, (shot.w - w) / 2 - 1, margin - 1, w + 1, h + 1);
    }
    GdiFlush();
    const int left = (shot.w - w) / 2;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const size_t i = size_t(y) * size_t(w) + size_t(x);
        const double n = max(1u, count[i]) * 16384.0, bare = max(0.0, 1 - double(sum[i * 4 + 3]) / n);
        uint32_t c = 0;
        for (int q = 0; q < 3; ++q) c |= uint32_t(min(255.0, (double(sum[i * 4 + size_t(q)]) / n + bare) * 255 + 0.5)) << (8 * q);
        shot.px[size_t(y + margin) * size_t(shot.w) + size_t(x + left)] = c;
    }
    return true;
}

HWND list_of(HWND main) {
    static HWND known;
    if (known && IsWindow(known) && GetDlgCtrlID(known) == sai::host->layer_list) return known;
    struct Find { HWND found; } f{nullptr};
    EnumChildWindows(main, [](HWND h, LPARAM p) -> BOOL { if (GetDlgCtrlID(h) != sai::host->layer_list) return TRUE; reinterpret_cast<Find*>(p)->found = h; return FALSE; }, LPARAM(&f));
    return known = f.found;
}

void look() {           // on SAI2's thread
    POINT p;
    HWND main = tools::host.owner, list = main ? list_of(main) : nullptr;
    void* doc = view::doc();
    int id = -1;
    if (on && list && doc && view::resting(list, &p)) {
        auto* info = static_cast<char*>(GetPropW(list, L"SYSTEMAX-WININFO"));
        void* item = info ? in<void*>(info, 0x548) : nullptr;       // the row under the mouse
        if (item && in<int>(item, 0x54) == 4) id = in<int>(item, 0x50);
    }
    if (id != resting) { resting = id; since = GetTickCount(); if (id != shown) hide(); return; }
    if (id < 0 || id == shown || GetTickCount() - since < REST_MS) return;
    shown = id;
    void* layer = nullptr;
    int limit = 100000;
    for (void* l = in<void*>(doc, 0x1d0); l && limit--; l = in<void*>(l, 0)) if (in<int>(l, 0x200) == id) { layer = l; break; }
    if (!layer || !make(layer, MulDiv(300, tools::window_dpi(main), 96))) return;
    if (!popup) {
        WNDCLASSW c{};
        c.lpfnWndProc = proc;
        c.hInstance = g_module;
        c.lpszClassName = CLASS;
        RegisterClassW(&c);
        popup = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT, CLASS, L"", WS_POPUP, 0, 0, 1, 1, main, nullptr, g_module, nullptr);
        if (!popup) return;
    }
    // Beside the list, on whichever side there is room.
    RECT l;
    GetWindowRect(list, &l);
    MONITORINFO mi{sizeof mi, {}, {}, 0};
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    const int gap = 8, x = l.left - gap - shot.w >= mi.rcWork.left ? l.left - gap - shot.w : l.right + gap;
    const int y = max(int(mi.rcWork.top), min(int(p.y) - shot.h / 2, int(mi.rcWork.bottom) - shot.h));
    SetWindowPos(popup, HWND_TOP, x, y, shot.w, shot.h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(popup, nullptr, FALSE);
}
void CALLBACK tick(HWND, UINT, UINT_PTR, DWORD) { if (on && !waiting.exchange(true)) bridge::post([] { look(); waiting = false; }); }
}  // namespace

void start() { timer = SetTimer(nullptr, 0, 60, tick); }
void enable(bool yes) { on = yes; if (!yes) bridge::post(hide); }
void stop() {
    KillTimer(nullptr, timer);
    bridge::run([] { if (popup) DestroyWindow(popup); popup = nullptr; UnregisterClassW(CLASS, g_module); });
}
#ifdef PLUGIN_DEV
bool test(int id) {
    void* doc = view::doc();
    for (void* l = doc ? in<void*>(doc, 0x1d0) : nullptr; l; l = in<void*>(l, 0)) if (in<int>(l, 0x200) == id && make(l, 450)) {
        HDC dc = shot.dc;       // a file for the eye
        G::Bitmap b(shot.w, shot.h, shot.w * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(shot.px));
        const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
        wchar_t p[600];
        GetEnvironmentVariableW(L"TEMP", p, 500);
        (void)dc;
        return b.Save((std::wstring(p) + L"\\SAI2-Theme-Plugin\\thumb.png").c_str(), &png, nullptr) == G::Ok;
    }
    return false;
}
#endif
}  // namespace thumb
