#include "view.h"
#include <math.h>
#include "engine.h"
#include "bridge.h"
#include "sai.h"
#include "tools_ui.h"

extern HMODULE g_module;

namespace view {
namespace {
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
struct Map { double m[4], cx, cy, ox, oy; };        // canvas = (client + o) * m + c
bool map(Map* t) {
    void* d = doc();
    void* v = d ? in<void*>(d, 0x220) : nullptr;
    if (!v) return false;
    v = static_cast<char*>(v) + 0xa0;
    for (int i = 0; i < 4; ++i) t->m[i] = in<double>(v, 0x78 + 8 * i);
    t->cx = in<double>(v, 0x38); t->cy = in<double>(v, 0x40);
    t->ox = in<int>(v, 0x14) - in<int>(v, 0x48) + 0.5; t->oy = in<int>(v, 0x18) - in<int>(v, 0x4c) + 0.5;
    const double det = t->m[0] * t->m[3] - t->m[1] * t->m[2];
    return isfinite(det) && fabs(det) > 1e-9;
}
HWND circle;
int drawn;              // its radius
}  // namespace

void* doc() { return sai::at<void*>(sai::host->filters.doc); }
HWND window() { static HWND main; if (!IsWindow(main)) main = bridge::find_main_window(); return main ? engine::canvas(main) : nullptr; }
int modifiers() { return sai::at<int>(sai::host->modifiers); }

bool to_canvas(POINT p, float* x, float* y) {
    Map t;
    if (!map(&t)) return false;
    const double a = p.x + t.ox, b = p.y + t.oy;
    *x = float(a * t.m[0] + b * t.m[2] + t.cx);
    *y = float(a * t.m[1] + b * t.m[3] + t.cy);
    return true;
}
bool to_client(float x, float y, POINT* p) {
    Map t;
    if (!map(&t)) return false;
    const double det = t.m[0] * t.m[3] - t.m[1] * t.m[2], a = x - t.cx, b = y - t.cy;
    p->x = LONG(floor((a * t.m[3] - b * t.m[2]) / det - t.ox + 0.5));
    p->y = LONG(floor((b * t.m[0] - a * t.m[1]) / det - t.oy + 0.5));
    return true;
}
bool matrix(double* m) { Map t; if (!map(&t)) return false; memcpy(m, t.m, sizeof t.m); return true; }
bool resting(HWND target, POINT* p) {
    const sai::Filters& f = sai::host->filters;
    if (!target || sai::at<int>(f.busy) || sai::at<void*>(f.current)) return false;
#ifdef PLUGIN_DEV
    if (HWND h = engine::fake_at(p)) return h == target;
#endif
    return GetForegroundWindow() == GetAncestor(target, GA_ROOT) && GetCursorPos(p) && WindowFromPoint(*p) == target && GetAsyncKeyState(VK_LBUTTON) >= 0;
}
bool front() {
#ifdef PLUGIN_DEV
    POINT p;
    if (engine::fake_at(&p)) return true;
#endif
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}
bool Pulse::due(int nth) {
    if (!front()) { const bool last = quiet >= 0; quiet = -1; return last; }
    POINT p;
    GetCursorPos(&p);
    const bool now = GetAsyncKeyState(VK_LBUTTON) < 0;
#ifdef PLUGIN_DEV
    POINT q;
    if (engine::fake_at(&q)) p = q;
#endif
    if (quiet >= 0 && p.x == was.x && p.y == was.y && now == down && ++quiet < nth) return false;
    was = p; down = now; quiet = 0;
    return true;
}
float zoom() { Map t; return map(&t) ? float(1 / sqrt(fabs(t.m[0] * t.m[3] - t.m[1] * t.m[2]))) : 0; }

void ring(HWND over, POINT client, float radius) {
    const int r = int(min(max(radius, 2.0f), 1500.0f) + 0.5f), side = 2 * r + 5;
    static bool registered;
    if (!registered) {
        WNDCLASSW c{};
        c.lpfnWndProc = DefWindowProcW;
        c.hInstance = g_module;
        c.lpszClassName = L"Sai2PluginRing";
        registered = RegisterClassW(&c) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }
    if (!circle) {
        circle = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"Sai2PluginRing", L"", WS_POPUP, 0, 0, 1, 1, GetAncestor(over, GA_ROOT), nullptr, g_module, nullptr);
        drawn = 0;
    }
    if (!circle) return;
    POINT at = client;
    ClientToScreen(over, &at);
    at.x -= r + 2; at.y -= r + 2;
    if (drawn != r) {
        tools::Buffer b;
        if (!b.size(side, side)) return;
        memset(b.px, 0, size_t(side) * size_t(side) * 4);
        // Black beside white: seen on any colour.
        const float mid = float(r) + 2;
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
            const float dy = float(y) - mid, dx = float(x) - mid;
            if (fabsf(dx) + fabsf(dy) < float(r) - 4) { if (dx < 0) x = int(mid + float(r) - 4 - fabsf(dy)); continue; }
            const float d = sqrtf(dx * dx + dy * dy) - float(r);
            const float black = min(max(1.0f - fabsf(d), 0.0f), 1.0f) * 0.85f, white = min(max(1.0f - fabsf(d + 1), 0.0f), 1.0f) * 0.85f;
            const int a = int(min(black + white, 1.0f) * 255), w = min(a, int(white * 255));
            b.px[size_t(y) * size_t(side) + size_t(x)] = uint32_t(a) << 24 | uint32_t(w) * 0x10101u;
        }
        SIZE size = {side, side};
        POINT zero = {};
        BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(circle, nullptr, &at, &size, b.dc, &zero, 0, &how, ULW_ALPHA);
        drawn = r;
    }
    RECT clip;
    GetClientRect(over, &clip);
    MapWindowPoints(over, nullptr, reinterpret_cast<POINT*>(&clip), 2);
    OffsetRect(&clip, -at.x, -at.y);
    SetWindowRgn(circle, CreateRectRgnIndirect(&clip), FALSE);
    SetWindowPos(circle, nullptr, at.x, at.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
void ring_off() { if (circle) ShowWindow(circle, SW_HIDE); }
void close() {
    if (circle) DestroyWindow(circle);
    circle = nullptr;
    UnregisterClassW(L"Sai2PluginRing", g_module);
}

}  // namespace view
