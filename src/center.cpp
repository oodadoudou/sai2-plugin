#include "center.h"
#include <limits.h>
#include <math.h>
#include <algorithm>
#include "patch.h"
#include "sai.h"
#include "tiles.h"
#include "tools_ui.h"
#include "view.h"

extern HMODULE g_module;

namespace center {
namespace {
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginGuides";
const ToolSettings* on;
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

struct Where { int x, y; };
Where from;
RECT box;               // what is painted on the layers being moved, before
bool has_box;
void* view_now;
HWND sheet;
UINT_PTR timer;

// The painted part of one layer; with a selection only what lies in it.
void add(void* layer, void* selection) {
    tiles::Image t;
    if (!tiles::of(layer, &t)) return;
    void* mask = selection ? in<void*>(selection, 0xf0) : nullptr;
    alignas(16) uint16_t px[4096];
    for (int y = t.y0; y < t.y1; ++y) for (int x = t.x0; x < t.x1; ++x) {
        const RECT all = {x * 32, y * 32, x * 32 + 32, y * 32 + 32};
        RECT both;
        if (has_box && UnionRect(&both, &box, &all) && EqualRect(&both, &box)) continue;       // tells nothing new
        const uint16_t* m = nullptr;
        if (selection) {
            if (!mask || x < in<int>(mask, 0x20) || y < in<int>(mask, 0x24) || x >= in<int>(mask, 0x28) || y >= in<int>(mask, 0x2c)) continue;
            const uint8_t s = in<const uint8_t**>(mask, 0)[y][x];
            const uint64_t c = in<const uint64_t**>(mask, 8)[y][x];
            if (s & 1) m = reinterpret_cast<const uint16_t*>(c); else if (!(s & 2) || !uint16_t(c)) continue;
        }
        if (!tiles::read(t, x, y, px)) continue;
        RECT r = {32, 32, 0, 0};
        for (int i = 0; i < 1024; ++i) if (px[i * 4 + 3] > 64 && (!m || m[i] > 64)) { r.left = std::min<LONG>(r.left, i & 31); r.right = std::max<LONG>(r.right, (i & 31) + 1); r.top = std::min<LONG>(r.top, i >> 5); r.bottom = std::max<LONG>(r.bottom, (i >> 5) + 1); }
        if (r.left >= r.right) continue;
        OffsetRect(&r, x * 32, y * 32);
        if (has_box) UnionRect(&box, &box, &r); else box = r;
        has_box = true;
    }
}

void hide() { if (sheet) ShowWindow(sheet, SW_HIDE); }
void CALLBACK watch(HWND, UINT, UINT_PTR id, DWORD) {
    if (view_now && view_now == sai::at<void*>(sai::host->filters.app) && in<int>(view_now, 0x70c) == 5) return;
    KillTimer(nullptr, id);
    timer = 0;
    view_now = nullptr;
    hide();
}
// v, h: where the lines run, canvas pixels; INT_MIN: none
void show(int v, int h) {
    HWND canvas = view::window();
    void* doc = view::doc();
    if (!canvas || !doc || (v == INT_MIN && h == INT_MIN)) { hide(); return; }
    if (!sheet) {
        WNDCLASSW c{};
        c.lpfnWndProc = DefWindowProcW;
        c.hInstance = g_module;
        c.lpszClassName = CLASS;
        RegisterClassW(&c);
        sheet = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, CLASS, L"", WS_POPUP, 0, 0, 1, 1, GetAncestor(canvas, GA_ROOT), nullptr, g_module, nullptr);
        if (!sheet) return;
    }
    static tools::Buffer b;
    static int was_v = INT_MIN, was_h = INT_MIN;
    RECT r;
    GetWindowRect(canvas, &r);
    const int w = r.right - r.left, high = r.bottom - r.top;
    if (v == was_v && h == was_h && IsWindowVisible(sheet)) return;
    was_v = v; was_h = h;
    if (!b.size(w, high)) return;
    memset(b.px, 0, size_t(w) * size_t(high) * 4);
    {
        G::Bitmap m(w, high, w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(b.px));
        G::Graphics g(&m);
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        const G::REAL k = G::REAL(tools::window_dpi(canvas)) / 96;
        G::Pen under(G::Color(120, 0, 0, 0), 3 * k), line(G::Color(255, 0, 214, 230), 1.5f * k);
        const RECT c = in<RECT>(doc, 0x20);
        for (int i = 0; i < 2; ++i) {
            if ((i ? h : v) == INT_MIN) continue;
            POINT p, q;
            if (!view::to_client(float(i ? c.left : v), float(i ? h : c.top), &p) || !view::to_client(float(i ? c.right : v), float(i ? h : c.bottom), &q)) continue;
            g.DrawLine(&under, INT(p.x), INT(p.y), INT(q.x), INT(q.y));
            g.DrawLine(&line, INT(p.x), INT(p.y), INT(q.x), INT(q.y));
        }
    }
    SIZE size = {w, high};
    POINT zero = {}, at = {r.left, r.top};
    BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(sheet, nullptr, &at, &size, b.dc, &zero, 0, &how, ULW_ALPHA);
    ShowWindow(sheet, SW_SHOWNOACTIVATE);
}

int grab(void* job, void* view, uint64_t where) {
    has_box = false;
    view_now = nullptr;
    void* doc = view::doc();
    if (on->snap_move && doc) {
        from = {int(uint32_t(where)), int(where >> 32)};
        void* selection = in<uint8_t>(doc, 0x294) ? in<void*>(doc, 0x2e0) : nullptr;
        int inside = -1;            // depth of the group whose content goes along
        for (void* l = in<void*>(doc, 0x1d0); l; l = in<void*>(l, 0)) {
            const int depth = in<uint8_t>(l, 0x209);
            if (inside >= 0 && depth <= inside) inside = -1;
            const bool chosen = l == in<void*>(doc, 0x230) || in<uint8_t>(l, 0x20a);
            if (in<int>(l, 0x204) == 3) { if (chosen && inside < 0) inside = depth; } else if (chosen || inside >= 0) add(l, selection);
        }
        if (has_box) view_now = view;
    }
    return call<int(void*, void*, uint64_t)>(sai::host->deep.grab)(job, view, where);
}

// The nearest of three places along one side; false: none near enough.
bool pull(int low, int high, int size, double reach, int* move, int* line) {
    const double d[3] = {size / 2.0 - ((low + high) / 2.0 + *move), double(-(low + *move)), double(size - (high + *move))};
    int best = -1;
    for (int i = 0; i < 3; ++i) if (fabs(d[i]) <= reach && (best < 0 || fabs(d[i]) < fabs(d[best]) - 0.6)) best = i;
    if (best < 0) return false;
    *move += int(floor(d[best]));
    *line = best == 0 ? size / 2 : best == 1 ? 0 : size;
    return true;
}
int carry(void* job, uint64_t where) {
    if (view_now && on->snap_move) {
        void* doc = view::doc();
        const float zoom = view::zoom();
        int v = INT_MIN, h = INT_MIN;
        if (doc && zoom > 0 && !(view::modifiers() & 4)) {
            const RECT c = in<RECT>(doc, 0x20);
            const double reach = 8.0 * tools::window_dpi(view::window()) / 96 / zoom;
            int dx = int(uint32_t(where)) - from.x, dy = int(where >> 32) - from.y;
            const bool one = view::modifiers() & 1;         // Shift: SAI2 keeps to the longer way
            if (!one || abs(dx) >= abs(dy)) pull(box.left - c.left, box.right - c.left, c.right - c.left, reach, &dx, &v);
            if (!one || abs(dy) > abs(dx)) pull(box.top - c.top, box.bottom - c.top, c.bottom - c.top, reach, &dy, &h);
            where = uint64_t(uint32_t(from.y + dy)) << 32 | uint32_t(from.x + dx);
        }
        show(v, h);
        if (!timer) timer = SetTimer(nullptr, 0, 60, watch);
    }
    return call<int(void*, uint64_t)>(sai::host->deep.carry)(job, where);
}
}  // namespace

void start(const ToolSettings* settings) {
    on = settings;
    const sai::Deep& d = sai::host->deep;
    if (patch::redirect(d.carry_sites, 2, d.carry, &carry)) patch::redirect(&d.grab_site, 1, d.grab, &grab);
}
void stop() {
    if (timer) KillTimer(nullptr, timer);
    timer = 0;
    view_now = nullptr;
    if (sheet) DestroyWindow(sheet);
    sheet = nullptr;
    UnregisterClassW(CLASS, g_module);
}
}  // namespace center
