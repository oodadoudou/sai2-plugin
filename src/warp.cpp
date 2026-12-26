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
flow::Flow way;
liquify::Box pending;
std::mutex lock;
Host host;
HWND panel, canvas, sheet;       // sheet: shows the lines over the canvas
HHOOK keys;
Mode mode = liquify::PUSH;
bool down;
float last_x, last_y;
LONGLONG last_time;
POINT mouse;
constexpr UINT_PTR BRUSH = 0x5a12, TICK = 0x5a13, FOLLOW = 0x5a14;
const wchar_t* const NAMES[] = {L"推动", L"膨胀", L"缩小", L"顺时针", L"逆时针", L"重建", L"平滑"};
const wchar_t* const SHAPES[] = {L"圆", L"圆角", L"方", L"云", L"爆炸", L"心声", L"小声"};
enum { INSIDE = liquify::MODES, UNDO, CLEAR, BUTTONS };
enum { NEW_BOX = 4, WHOLE, TIP };      // 0 to 3: a corner
int held = NEW_BOX;
float grab_x, grab_y;

LONGLONG now_us() { LARGE_INTEGER q, t; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&t); return t.QuadPart / q.QuadPart * 1000000 + t.QuadPart % q.QuadPart * 1000000 / q.QuadPart; }
bool selection() { void* d = view::doc(); return d && *(static_cast<uint8_t*>(d) + 0x294); }

// The lines, with an arrow at the end of each, as they lie in the view now.
void show_lines() {
    static POINT seen[2];
    static RECT seen_at;
    static size_t seen_n;
    if (!canvas || !IsWindowVisible(canvas)) { if (sheet) ShowWindow(sheet, SW_HIDE); return; }
    RECT r;
    GetWindowRect(canvas, &r);
    POINT a{}, b{};
    view::to_client(0, 0, &a);
    view::to_client(1000, 1000, &b);
    size_t n = way.lines.size() * 100000;
    if (host.kind == Host::BUBBLE) { n = 0; for (int i = 0; i < 7; ++i) n = n * 1000003 + size_t(host.box[i]); }
    for (const auto& l : way.lines) n += l.size();
    if (sheet && !memcmp(&a, &seen[0], sizeof a) && !memcmp(&b, &seen[1], sizeof b) && EqualRect(&r, &seen_at) && n == seen_n) return;
    if (!sheet) {
        WNDCLASSW c{};
        c.lpfnWndProc = DefWindowProcW;
        c.hInstance = g_module;
        c.lpszClassName = L"Sai2PluginLines";
        RegisterClassW(&c);
        sheet = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, GetAncestor(canvas, GA_ROOT), nullptr, g_module, nullptr);
        if (!sheet) return;
    }
    seen[0] = a; seen[1] = b; seen_at = r; seen_n = n;
    static tools::Buffer s;
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (!s.size(w, h)) return;
    memset(s.px, 0, size_t(w) * size_t(h) * 4);
    {
        G::Bitmap m(w, h, w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(s.px));
        G::Graphics g(&m);
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        const G::REAL k = G::REAL(tools::window_dpi(canvas)) / 96;
        G::Pen dark(G::Color(150, 0, 0, 0), 5 * k), light(G::Color(255, 0x5f, 0xb4, 0xff), 2 * k);
        G::AdjustableArrowCap big(4, 4, TRUE), small(6, 6, TRUE);
        dark.SetLineJoin(G::LineJoinRound); light.SetLineJoin(G::LineJoinRound);
        dark.SetStartCap(G::LineCapRound); light.SetStartCap(G::LineCapRound);
        dark.SetCustomEndCap(&big); light.SetCustomEndCap(&small);
        if (host.kind == Host::BUBBLE && host.box[0]) {
            const int* v = host.box + 1;
            const int at[5][2] = {{v[0], v[1]}, {v[2], v[1]}, {v[2], v[3]}, {v[0], v[3]}, {v[4], v[5]}};
            G::PointF p[5];
            for (int i = 0; i < 5; ++i) { POINT q{}; view::to_client(float(at[i][0]), float(at[i][1]), &q); p[i] = {G::REAL(q.x), G::REAL(q.y)}; }
            G::Pen under(G::Color(110, 0, 0, 0), 3 * k), over(G::Color(230, 0x5f, 0xb4, 0xff), 1 * k), edge(G::Color(200, 0, 0, 0), 1);
            over.SetDashStyle(G::DashStyleDash);
            g.DrawPolygon(&under, p, 4);
            g.DrawPolygon(&over, p, 4);
            G::SolidBrush white(G::Color(255, 255, 255, 255)), blue(G::Color(255, 0x3f, 0x8f, 0xe8));
            for (int i = 0; i < 5; ++i) { const G::REAL r = (i == 4 ? 7 : 5) * k; const G::RectF c(p[i].X - r, p[i].Y - r, 2 * r, 2 * r); g.FillEllipse(i == 4 ? &blue : &white, c); g.DrawEllipse(&edge, c); }
        } else for (const auto& l : way.lines) {
            std::vector<G::PointF> p;
            for (const flow::Vec& v : l) { POINT q; if (view::to_client(v.x, v.y, &q)) p.push_back({G::REAL(q.x), G::REAL(q.y)}); }
            if (p.size() < 2) continue;
            g.DrawLines(&dark, p.data(), INT(p.size()));
            g.DrawLines(&light, p.data(), INT(p.size()));
        }
    }
    SIZE size = {w, h};
    POINT zero = {}, at = {r.left, r.top};
    BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(sheet, nullptr, &at, &size, s.dc, &zero, 0, &how, ULW_ALPHA);
    ShowWindow(sheet, SW_SHOWNOACTIVATE);
}

RECT button(int i) {
    RECT r;
    GetClientRect(panel, &r);
    const int gap = max(4, int(r.bottom) / 40), h = (r.bottom - 5 * gap) / 5;
    int row, first, n, across;
    if (host.kind == Host::BUBBLE) {
        if (i >= liquify::MODES) return {};
        const int w = (r.right - 6 * gap) / 7, x = i * (w + gap);
        return {x, gap, x + w, gap + h};
    }
    if (host.kind == Host::LINES || host.kind == Host::RUB) {
        if (i < INSIDE) return {};
        const int w = (r.right - 3 * gap) / 4, x = i == INSIDE ? 0 : (i - UNDO + 2) * (w + gap);
        return {x, gap, x + (i == INSIDE ? 2 * w + gap : w), gap + h};
    }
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
        const double size = (button(host.kind == Host::BUBBLE ? 0 : UNDO).bottom - button(host.kind == Host::BUBBLE ? 0 : UNDO).top) * 0.42;
        if (host.kind == Host::BRUSH || host.kind == Host::BUBBLE) for (int i = 0; i < liquify::MODES; ++i) tools::tab(g, host.kind == Host::BRUSH ? NAMES[i] : SHAPES[i], button(i), size, i == (host.kind == Host::BRUSH ? int(mode) : *host.shape));
        if ((host.kind == Host::BRUSH || host.kind == Host::LINES) && selection()) tools::tab(g, *host.inside ? L"只用选区里的 ✓" : L"只用选区里的", button(INSIDE), size, *host.inside != 0);
        if (host.kind != Host::BUBBLE) tools::tab(g, host.kind == Host::LINES ? L"撤回一条" : L"撤回一笔", button(UNDO), size, false);
        if (host.kind != Host::BUBBLE) tools::tab(g, host.kind == Host::LINES ? L"全部擦掉" : L"全部还原", button(CLEAR), size, false);
        const int top = button(host.kind == Host::BUBBLE ? 0 : UNDO).bottom + int(size / 2);
        const LONG half = host.kind != Host::BRUSH ? LONG(size * 1.7) : (all.bottom - top) / 2;
        if (host.kind != Host::BRUSH) {
            static const wchar_t* const bubbles[] = {L"在画布上拖出一个框，气泡就在里面。", L"拖蓝点改尾巴，拖白点改大小，拖框里面整个移动。", L"想把尾巴和画分开改，先新建一个图层再用。"};
            static const wchar_t* const paths[] = {L"在画布上按住画线，画面顺着线的方向糊开。", L"可以画好几条，中间的地方自动过渡；Shift 画直线。", L"范围调小，就只有线旁边会糊。Ctrl+Z 撤回一条。"};
            static const wchar_t* const rubs[] = {L"先在图层列表里选好几个图层，或者选一个组，再打开它。", L"在画布上按住擦，选中的图层会一起擦掉。", L"锁定的图层不会动。Ctrl+Z 撤回一笔，[ 和 ] 改大小。"};
            for (int i = 0; i < 3; ++i) tools::text(g, (host.kind == Host::LINES ? paths : host.kind == Host::RUB ? rubs : bubbles)[i], {0, top + half * i, all.right, top + half * (i + 1)}, size * 0.86, tools::mix(back, ink, 0.75), 0);
            goto done;
        }
        tools::text(g, L"在画布上按住拖动；按住不动会一直变形（推动除外）。", {0, top, all.right, top + half}, size * 0.86, tools::mix(back, ink, 0.75), 0);
        tools::text(g, L"Ctrl+Z 撤回一笔，[ 和 ] 改大小，空格和滚轮照常。", {0, top + half, all.right, all.bottom}, size * 0.86, tools::mix(back, ink, 0.75), 0);
    done:;
    }
    BitBlt(to, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY);
}

void add(const liquify::Box& b) { std::lock_guard<std::mutex> hold(lock); pending.add(b); }
void whole(const liquify::Box& b) { if (b.empty()) return; add(b); for (int i = 0; i < 3; ++i) host.changed(i); }
void lines_changed(bool all) { InvalidateRect(panel, nullptr, FALSE); show_lines(); if (all) for (int i = 0; i < 3; ++i) host.changed(i); }
void bubble_down() {
    int* v = host.box + 1;
    const float near_ = 14 * float(tools::window_dpi(canvas)) / 96 / max(view::zoom(), 1e-6f);
    held = NEW_BOX;
    if (host.box[0]) {
        const int at[5][2] = {{v[0], v[1]}, {v[2], v[1]}, {v[2], v[3]}, {v[0], v[3]}, {v[4], v[5]}};
        for (int i = 0; i < 4; ++i) if (hypotf(last_x - float(at[i][0]), last_y - float(at[i][1])) < near_) held = i;
        if (held == NEW_BOX && last_x > float(v[0]) && last_x < float(v[2]) && last_y > float(v[1]) && last_y < float(v[3])) held = WHOLE;
        if (hypotf(last_x - float(v[4]), last_y - float(v[5])) < near_) held = TIP;
    }
    grab_x = last_x; grab_y = last_y;
}
void bubble_on() {
    float x, y;
    if (!view::to_canvas(mouse, &x, &y)) return;
    int* v = host.box + 1;
    const int dx = int(floorf(x - last_x + 0.5f)), dy = int(floorf(y - last_y + 0.5f));
    if (held == NEW_BOX) {
        if (fabsf(x - grab_x) < 4 || fabsf(y - grab_y) < 4) return;
        v[0] = int(min(x, grab_x)); v[2] = int(max(x, grab_x)); v[1] = int(min(y, grab_y)); v[3] = int(max(y, grab_y));
        v[4] = v[0] + (v[2] - v[0]) * 3 / 10; v[5] = v[3] + (v[3] - v[1]) * 35 / 100;
        host.box[0] = 1;
    } else if (held == TIP) { v[4] = int(x); v[5] = int(y); }
    else if (held == WHOLE) { if (!dx && !dy) return; for (int i = 0; i < 6; i += 2) { v[i] += dx; v[i + 1] += dy; } last_x += float(dx); last_y += float(dy); }
    else {
        int &cx = v[held == 1 || held == 2 ? 2 : 0], &cy = v[held > 1 ? 3 : 1];
        cx = held == 1 || held == 2 ? max(int(x), v[0] + 6) : min(int(x), v[2] - 6);
        cy = held > 1 ? max(int(y), v[1] + 6) : min(int(y), v[3] - 6);
    }
    show_lines();
    host.changed(1);
}
void undo() { if (down || host.kind == Host::BUBBLE) return; if (host.kind == Host::LINES) { if (way.undo()) lines_changed(true); } else whole(map.undo()); }
void wipe() { if (down) return; if (host.kind == Host::LINES) { if (way.any()) { way.clear(); lines_changed(true); } } else whole(map.clear()); }
void line_on() {
    float x, y;
    if (!view::to_canvas(mouse, &x, &y)) return;
    if (GetKeyState(VK_SHIFT) < 0 || view::modifiers() & 1) {          // straight: only its two ends
        way.again();
    }
    if (way.add(x, y)) { show_lines(); host.changed(1); }
}

// The brush went to (or stayed at) this place of the canvas window.
void go_on() {
    float x, y;
    if (!view::to_canvas(mouse, &x, &y)) return;
    const LONGLONG t = now_us();
    const bool rub = host.kind == Host::RUB;
    const Mode mode = rub ? liquify::RUB : warp::mode;
    const float radius = max(1.0f, float(*host.size) / 2), power = float(*host.power) / 100;
    const float dt = min(0.05f, float(t - last_time) / 1e6f), dx = x - last_x, dy = y - last_y, far_ = sqrtf(dx * dx + dy * dy);
    if (mode == liquify::PUSH && far_ < 0.25f) return;
    const int n = min(200, int(far_ / max(1.0f, radius * (mode == liquify::PUSH ? 0.12f : rub ? 0.1f : 0.25f))) + 1);
    float amount = power;
    switch (mode) {
    case liquify::BLOAT: case liquify::PINCH: amount = power * 1.5f * dt / float(n); break;
    case liquify::CLOCKWISE: case liquify::COUNTER: amount = power * 4 * dt / float(n); break;
    case liquify::RESTORE: amount = 1 - expf(-power * 8 * dt / float(n)); break;
    case liquify::SMOOTH: amount = min(1.0f, power * 25 * dt / float(n)); break;
    default: break;
    }
    const liquify::Vec how = rub ? liquify::Vec{float(*host.inside) / 100, 0} : liquify::Vec{dx / float(n), dy / float(n)};
    liquify::Box all;
    for (int i = 1; i <= n; ++i) {
        const float k = float(i) / float(n);
        all.add(map.dab(mode, last_x + dx * k, last_y + dy * k, radius, amount, how));
    }
    last_x = x; last_y = y; last_time = t;
    if (all.empty()) return;
    add(all);
    host.changed(1);
}
bool brushed() { return host.kind == Host::BRUSH || host.kind == Host::RUB; }
void circle() { if (brushed()) view::ring(canvas, mouse, float(*host.size) / 2 * view::zoom()); }
void let_go() {
    if (!down) return;
    down = false;
    KillTimer(canvas, TICK);
    if (host.kind == Host::LINES) { way.end(); show_lines(); }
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
        if (host.kind == Host::LINES) { way.begin(last_x, last_y); host.changed(0); return 0; }
        if (host.kind == Host::BUBBLE) { bubble_down(); host.changed(0); return 0; }
        map.stroke();
        host.changed(0);
        SetTimer(h, TICK, 15, nullptr);
        circle();
        if (host.kind == Host::RUB) go_on();        // a click alone rubs too
        return 0;
    case WM_MOUSEMOVE: {
        mouse = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
        TrackMouseEvent(&t);
        circle();
        if (!down) break;
        if (host.kind == Host::LINES) line_on(); else if (host.kind == Host::BUBBLE) bubble_on(); else go_on();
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
        else if (!ctrl && brushed() && (key == VK_OEM_4 || key == VK_OEM_6)) {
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
            if (i < liquify::MODES) { if (host.kind == Host::BUBBLE) host.style(i); else mode = Mode(i); }
            else if (i == INSIDE) { if (host.kind != Host::RUB && selection()) { *host.inside = !*host.inside; if (host.kind == Host::LINES) lines_changed(true); else whole(map.all()); } }
            else if (i == UNDO) undo();
            else wipe();
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_TIMER: if (w == FOLLOW) show_lines(); return 0;
    case WM_NCDESTROY:
        let_go();
        if (sheet) DestroyWindow(sheet);
        sheet = nullptr;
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
flow::Flow& lines() { return way; }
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
    if (host.kind != Host::BRUSH) SetTimer(panel, FOLLOW, 30, nullptr);
    keys = SetWindowsHookExW(WH_GETMESSAGE, on_key, nullptr, GetCurrentThreadId());
    return panel;
}

void close() {
    if (panel) DestroyWindow(panel);
    UnregisterClassW(L"Sai2PluginWarp", g_module);
    UnregisterClassW(L"Sai2PluginLines", g_module);
}
}  // namespace warp
