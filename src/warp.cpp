#include "warp.h"
#include <commctrl.h>
#include <math.h>
#include <mutex>
#include "tools_ui.h"
#include "view.h"

extern HMODULE g_module;

namespace warp {
namespace {
namespace G = Gdiplus;
using liquify::Mode;
liquify::Field map;
liquify::Box pending;
std::mutex lock;
Host host;
HWND panel, canvas;
HHOOK keys;
Mode mode = liquify::PUSH;
bool down;
float last_x, last_y;
LONGLONG last_time;
POINT mouse;
constexpr UINT_PTR BRUSH = 0x5a12, TICK = 0x5a13;
const wchar_t* const NAMES[] = {L"推动", L"膨胀", L"缩小", L"顺时针", L"逆时针", L"重建", L"平滑"};
enum { INSIDE = liquify::MODES, UNDO, CLEAR, BUTTONS };

LONGLONG now_us() { LARGE_INTEGER q, t; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&t); return t.QuadPart / q.QuadPart * 1000000 + t.QuadPart % q.QuadPart * 1000000 / q.QuadPart; }
bool selection() { void* d = view::doc(); return d && *(static_cast<uint8_t*>(d) + 0x294); }

RECT button(int i) {
    RECT r;
    GetClientRect(panel, &r);
    const int gap = max(4, int(r.bottom) / 40), h = (r.bottom - 5 * gap) / 5;
    int row, first, n, across;
    if (i < 4) { row = 0; first = i; n = 1; across = 4; }
    else if (i < liquify::MODES) { row = 1; first = i - 4; n = 1; across = 4; }
    else if (i == INSIDE) { row = 2; first = 0; n = 2; across = 4; }
    else { row = 2; first = i - UNDO + 2; n = 1; across = 4; }
    const int w = (r.right - (across - 1) * gap) / across, x = first * (w + gap), y = row * (h + gap) + (row > 1 ? gap : 0);
    return {x, y, x + n * w + (n - 1) * gap, y + h};
}

void paint(HDC to) {
    static tools::Buffer b;
    RECT all;
    GetClientRect(panel, &all);
    if (!b.size(all.right, all.bottom)) return;
    {
        G::Graphics g(b.dc);
        g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
        const uint32_t back = tools::host.look(theme::PANEL), ink = tools::host.look(theme::TEXT);
        g.Clear(tools::argb(back));
        const double size = (button(0).bottom - button(0).top) * 0.42;
        for (int i = 0; i < liquify::MODES; ++i) tools::tab(g, NAMES[i], button(i), size, i == mode);
        if (selection()) tools::tab(g, *host.inside ? L"只用选区里的 ✓" : L"只用选区里的", button(INSIDE), size, *host.inside != 0);
        tools::tab(g, L"撤回一笔", button(UNDO), size, false);
        tools::tab(g, L"全部还原", button(CLEAR), size, false);
        const int top = button(UNDO).bottom + int(size / 2);
        const LONG half = (all.bottom - top) / 2;
        tools::text(g, L"在画布上按住拖动；按住不动会一直变形（推动除外）。", {0, top, all.right, top + half}, size * 0.86, tools::mix(back, ink, 0.75), 0);
        tools::text(g, L"Ctrl+Z 撤回一笔，[ 和 ] 改大小，空格和滚轮照常。", {0, top + half, all.right, all.bottom}, size * 0.86, tools::mix(back, ink, 0.75), 0);
    }
    BitBlt(to, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY);
}

void add(const liquify::Box& b) { std::lock_guard<std::mutex> hold(lock); pending.add(b); }
void whole(const liquify::Box& b) { if (b.empty()) return; add(b); for (int i = 0; i < 3; ++i) host.changed(i); }
void undo() { if (!down) whole(map.undo()); }

// The brush went to (or stayed at) this place of the canvas window.
void go_on() {
    float x, y;
    if (!view::to_canvas(mouse, &x, &y)) return;
    const LONGLONG t = now_us();
    const float radius = max(1.0f, float(*host.size) / 2), power = float(*host.power) / 100;
    const float dt = min(0.05f, float(t - last_time) / 1e6f), dx = x - last_x, dy = y - last_y, far_ = sqrtf(dx * dx + dy * dy);
    if (mode == liquify::PUSH && far_ < 0.25f) return;
    const int n = min(200, int(far_ / max(1.0f, radius * (mode == liquify::PUSH ? 0.12f : 0.25f))) + 1);
    float amount = power;
    switch (mode) {
    case liquify::BLOAT: case liquify::PINCH: amount = power * 1.5f * dt / float(n); break;
    case liquify::CLOCKWISE: case liquify::COUNTER: amount = power * 4 * dt / float(n); break;
    case liquify::RESTORE: amount = 1 - expf(-power * 8 * dt / float(n)); break;
    case liquify::SMOOTH: amount = min(1.0f, power * 25 * dt / float(n)); break;
    default: break;
    }
    liquify::Box all;
    for (int i = 1; i <= n; ++i) {
        const float k = float(i) / float(n);
        all.add(map.dab(mode, last_x + dx * k, last_y + dy * k, radius, amount, {dx / float(n), dy / float(n)}));
    }
    last_x = x; last_y = y; last_time = t;
    if (all.empty()) return;
    add(all);
    host.changed(1);
}
void circle() { view::ring(canvas, mouse, float(*host.size) / 2 * view::zoom()); }
void let_go() {
    if (!down) return;
    down = false;
    KillTimer(canvas, TICK);
    host.changed(2);
    if (GetCapture() == canvas) ReleaseCapture();
}

LRESULT CALLBACK brush(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    switch (m) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (view::modifiers() & 8) break;           // space: SAI2 moves the canvas
        mouse = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (!view::to_canvas(mouse, &last_x, &last_y)) return 0;
        SetCapture(h);
        last_time = now_us();
        down = true;
        map.stroke();
        host.changed(0);
        SetTimer(h, TICK, 15, nullptr);
        circle();
        return 0;
    case WM_MOUSEMOVE: {
        mouse = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
        TrackMouseEvent(&t);
        circle();
        if (!down) break;
        go_on();
        return 0;
    }
    case WM_LBUTTONUP:
        if (!down) break;
        let_go();
        return 0;
    case WM_TIMER: if (w == TICK) { if (down) go_on(); return 0; } break;
    case WM_CAPTURECHANGED: if (down && HWND(l) != h) let_go(); break;
    case WM_MOUSELEAVE: view::ring_off(); break;
    case WM_SETCURSOR:
        if (LOWORD(l) != HTCLIENT || view::modifiers() & 8) break;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_CROSS)));
        return TRUE;
    case WM_NCDESTROY: RemoveWindowSubclass(h, brush, BRUSH); canvas = nullptr; down = false; break;
    }
    return DefSubclassProc(h, m, w, l);
}

LRESULT CALLBACK on_key(int code, WPARAM remove, LPARAM l) {
    MSG& m = *reinterpret_cast<MSG*>(l);
    if (code == HC_ACTION && panel && (m.message == WM_KEYDOWN || m.message == WM_KEYUP)) {
        const bool pressed = m.message == WM_KEYDOWN && remove == PM_REMOVE, ctrl = view::modifiers() & 2 || GetKeyState(VK_CONTROL) < 0;
        const WPARAM key = m.wParam;
        if (key == 'Z' && ctrl) { m.message = WM_NULL; if (pressed) undo(); }
        else if (!ctrl && (key == VK_OEM_4 || key == VK_OEM_6)) {
            m.message = WM_NULL;
            if (pressed) {
                const int s = *host.size, by = max(1, s / 10);
                host.set_size(key == VK_OEM_4 ? s - by : s + by);
                POINT p;
                GetCursorPos(&p);
                if (canvas && WindowFromPoint(p) == canvas) circle();
            }
        }
    }
    return CallNextHookEx(nullptr, code, remove, l);
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        for (int i = 0; i < BUTTONS; ++i) {
            const RECT b = button(i);
            if (!PtInRect(&b, POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)})) continue;
            if (i < liquify::MODES) mode = Mode(i);
            else if (i == INSIDE) { if (selection()) { *host.inside = !*host.inside; whole(map.all()); } }
            else if (i == UNDO) undo();
            else if (!down) whole(map.clear());
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_NCDESTROY:
        let_go();
        view::ring_off();
        if (canvas) RemoveWindowSubclass(canvas, brush, BRUSH);
        if (keys) UnhookWindowsHookEx(keys);
        canvas = nullptr; keys = nullptr; panel = nullptr;
        break;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

liquify::Field& field() { return map; }
liquify::Box take_pending() { std::lock_guard<std::mutex> hold(lock); const liquify::Box b = pending; pending = {}; return b; }

HWND open(HWND dialog, const RECT& r, const Host& h) {
    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.hInstance = g_module;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.lpszClassName = L"Sai2PluginWarp";
    RegisterClassW(&c);         // fails when it is there already
    host = h;
    down = false;
    panel = CreateWindowExW(0, L"Sai2PluginWarp", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, r.left, r.top, r.right - r.left, r.bottom - r.top, dialog, nullptr, g_module, nullptr);
    if (!panel) return nullptr;
    SetWindowPos(panel, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    canvas = view::window();
    if (canvas) SetWindowSubclass(canvas, brush, BRUSH, 0);
    keys = SetWindowsHookExW(WH_GETMESSAGE, on_key, nullptr, GetCurrentThreadId());
    return panel;
}

void close() {
    if (panel) DestroyWindow(panel);
    UnregisterClassW(L"Sai2PluginWarp", g_module);
}
}  // namespace warp
