#include "frame.h"
#include <math.h>
#include <stdio.h>
#include "bridge.h"
#include "core/frame_math.h"
#include "edits.h"
#include "tools_ui.h"
#include "view.h"

extern HMODULE g_module;

namespace frame {
namespace {
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginFrame";
HWND self, over, owner;
Rect now, was, canvas;          // canvas pixels: the frame, the frame when the drag began, the canvas
int held = -1;                  // the part being dragged
float from_x, from_y;
POINT mouse, seen[2];           // where two canvas points were at the last drawing
tools::Buffer shot;
enum { OK, CANCEL, RESET, BUTTONS };

int dpi(int v) { return MulDiv(v, tools::window_dpi(self), 96); }
RECT button(int i) {
    RECT r;
    GetClientRect(self, &r);
    const int w = dpi(92), h = dpi(32), gap = dpi(8), x = (r.right - BUTTONS * w - (BUTTONS - 1) * gap) / 2 + i * (w + gap), y = r.bottom - h - dpi(18);
    return {x, y, x + w, y + h};
}
G::PointF spot(double x, double y) { POINT p{}; view::to_client(float(x), float(y), &p); return {G::REAL(p.x), G::REAL(p.y)}; }

void draw() {
    RECT r, on;
    GetClientRect(over, &r);
    GetWindowRect(over, &on);
    if (!shot.size(r.right, r.bottom)) return;
    memset(shot.px, 0, size_t(r.right) * size_t(r.bottom) * 4);
    {
        G::Bitmap b(r.right, r.bottom, r.right * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(shot.px));
        G::Graphics g(&b);
        g.Clear(G::Color(110, 0, 0, 0));
        g.SetTextRenderingHint(G::TextRenderingHintAntiAlias);
        G::PointF q[4] = {spot(now.left, now.top), spot(now.right, now.top), spot(now.right, now.bottom), spot(now.left, now.bottom)};
        G::PointF c[4] = {spot(canvas.left, canvas.top), spot(canvas.right, canvas.top), spot(canvas.right, canvas.bottom), spot(canvas.left, canvas.bottom)};
        G::GraphicsPath frame, old;
        frame.AddPolygon(q, 4);
        old.AddPolygon(c, 4);
        g.SetCompositingMode(G::CompositingModeSourceCopy);
        G::SolidBrush fresh(G::Color(120, 255, 255, 255)), clear(G::Color(1, 0, 0, 0));        // not quite clear: the mouse stays ours
        g.FillPath(&fresh, &frame);
        G::Region both(&frame);
        both.Intersect(&old);
        g.FillRegion(&clear, &both);
        g.SetCompositingMode(G::CompositingModeSourceOver);
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        G::Pen dark(G::Color(150, 0, 0, 0), G::REAL(dpi(1)) + 2), light(G::Color(235, 255, 255, 255), G::REAL(dpi(1))), thin(G::Color(120, 0, 0, 0), 2), white(G::Color(190, 255, 255, 255), 1);
        const double w = now.right - now.left, h = now.bottom - now.top;
        for (int i = 1; i < 3; ++i) for (G::Pen* p : {&thin, &white}) {
            g.DrawLine(p, spot(now.left + w * i / 3, now.top), spot(now.left + w * i / 3, now.bottom));
            g.DrawLine(p, spot(now.left, now.top + h * i / 3), spot(now.right, now.top + h * i / 3));
        }
        g.DrawPolygon(&dark, q, 4);
        g.DrawPolygon(&light, q, 4);
        const G::REAL half = G::REAL(dpi(5));
        G::SolidBrush dot(G::Color(255, 255, 255, 255)), hot(G::Color(255, 0x3f, 0x8f, 0xe8));
        for (int i = 0; i < 8; ++i) {
            const Spot s = handle(now, i);
            const G::PointF p = spot(s.x, s.y);
            const G::RectF box(p.X - half, p.Y - half, half * 2, half * 2);
            g.FillEllipse(i == held ? &hot : &dot, box);
            g.DrawEllipse(&thin, box);
        }
        wchar_t s[120];
        const int nw = int(w), nh = int(h), cw = int(canvas.right - canvas.left), ch = int(canvas.bottom - canvas.top);
        if (nw == cw && nh == ch) swprintf(s, 120, L"%d × %d 像素", nw, nh);
        else swprintf(s, 120, L"%d × %d 像素　（原来 %d × %d）", nw, nh, cw, ch);
        G::SolidBrush plate(G::Color(210, 30, 30, 30));
        const RECT top = {r.right / 2 - dpi(300), dpi(14), r.right / 2 + dpi(300), dpi(66)};
        g.FillRectangle(&plate, INT(top.left), INT(top.top), INT(top.right - top.left), INT(top.bottom - top.top));
        tools::text(g, s, {top.left, top.top + dpi(4), top.right, top.top + dpi(28)}, dpi(15), 0xffffff);
        tools::text(g, L"拖边、角或框里面。Shift 锁比例，Alt 从中心。回车确定，Esc 取消，滚轮缩放。", {top.left, top.top + dpi(28), top.right, top.bottom - dpi(3)}, dpi(12), 0xd0d0d0);
        const wchar_t* const NAMES[] = {L"确定", L"取消", L"还原"};
        for (int i = 0; i < BUTTONS; ++i) tools::tab(g, NAMES[i], button(i), dpi(14), i == OK);
    }
    seen[0] = seen[1] = {};
    view::to_client(0, 0, &seen[0]);
    view::to_client(1000, 1000, &seen[1]);
    SIZE size = {r.right, r.bottom};
    POINT zero = {}, at = {on.left, on.top};
    BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(self, nullptr, &at, &size, shot.dc, &zero, 0, &how, ULW_ALPHA);
}

int keys() { return (GetKeyState(VK_SHIFT) < 0 || view::modifiers() & 1 ? SAME_SHAPE : 0) | (GetKeyState(VK_MENU) < 0 || view::modifiers() & 4 ? FROM_MIDDLE : 0); }
int part_at(POINT p) {
    float x, y;
    return view::to_canvas(p, &x, &y) ? hit(now, x, y, float(dpi(11)) / max(view::zoom(), 1e-6f)) : -1;
}
void pull() {
    float x, y;
    if (held < 0 || !view::to_canvas(mouse, &x, &y)) return;
    const Rect to = drag(was, held, x - from_x, y - from_y, keys(), canvas, float(dpi(7)) / max(view::zoom(), 1e-6f));
    if (!memcmp(&to, &now, sizeof to)) return;
    now = to;
    draw();
}
void finish(bool keep) {
    if (!self) return;
    const Rect to = now;
    const bool other = memcmp(&to, &canvas, sizeof to) != 0;
    EnableWindow(owner, TRUE);      // before the window goes, or another program comes to the front
    DestroyWindow(self);
    if (keep && other) edits::resize_canvas(int(to.left), int(to.top), int(to.right - to.left), int(to.bottom - to.top));
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (view::modifiers() & 8 && ((m >= WM_MOUSEFIRST && m <= WM_MBUTTONDBLCLK) || m == WM_SETCURSOR) && held < 0) return SendMessageW(over, m, m == WM_SETCURSOR ? WPARAM(over) : w, l);      // space: SAI2 moves the canvas
    switch (m) {
    case WM_LBUTTONDOWN:
        mouse = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        for (int i = 0; i < BUTTONS; ++i) {
            const RECT b = button(i);
            if (!PtInRect(&b, mouse)) continue;
            if (i == RESET) { now = canvas; draw(); } else finish(i == OK);
            return 0;
        }
        held = part_at(mouse);
        if (held < 0) return 0;
        view::to_canvas(mouse, &from_x, &from_y);
        was = now;
        SetCapture(h);
        draw();
        return 0;
    case WM_MOUSEMOVE: mouse = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; pull(); return 0;
    case WM_LBUTTONUP: if (held >= 0) { held = -1; ReleaseCapture(); draw(); } return 0;
    case WM_CAPTURECHANGED: if (held >= 0 && HWND(l) != h) { held = -1; draw(); } return 0;
    case WM_LBUTTONDBLCLK: { const POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; if (part_at(p) == INSIDE) finish(true); return 0; }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP:
        if (m == WM_KEYDOWN && w == VK_RETURN) { finish(true); return 0; }
        if (m == WM_KEYDOWN && w == VK_ESCAPE) { finish(false); return 0; }
        if (w == VK_SHIFT || w == VK_MENU) pull();
        return 0;       // Alt must not open the menu
    case WM_MOUSEWHEEL: return SendMessageW(over, m, w, l);
    case WM_TIMER: {            // the canvas was moved or zoomed below
        POINT a{}, b{};
        RECT r, mine;
        if (!IsWindowVisible(over) || !view::doc() || !view::to_client(0, 0, &a) || !view::to_client(1000, 1000, &b)) { finish(false); return 0; }
        GetWindowRect(over, &r);
        GetWindowRect(h, &mine);
        if (a.x != seen[0].x || a.y != seen[0].y || b.x != seen[1].x || b.y != seen[1].y || !EqualRect(&r, &mine)) draw();
        return 0;
    }
    case WM_SETCURSOR: {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        const int part = held >= 0 ? held : part_at(p);
        LPCWSTR c = reinterpret_cast<LPCWSTR>(IDC_ARROW);
        for (int i = 0; i < BUTTONS; ++i) { const RECT b = button(i); if (PtInRect(&b, p) && held < 0) { SetCursor(LoadCursorW(nullptr, c)); return TRUE; } }
        if (part == INSIDE) c = reinterpret_cast<LPCWSTR>(IDC_SIZEALL);
        else if (part >= 0) {           // the arrow that lies closest to the way out, also in a turned view
            const Spot s = handle(now, part), mid = {(now.left + now.right) / 2, (now.top + now.bottom) / 2};
            const G::PointF a = spot(s.x, s.y), b = part & 1 ? spot(part == 1 || part == 5 ? s.x : mid.x, part == 1 || part == 5 ? mid.y : s.y) : spot(part == 0 || part == 6 ? s.x + 100 : s.x - 100, part < 3 ? s.y + 100 : s.y - 100);
            const int turn = int(floor(atan2(double(a.Y - b.Y), double(a.X - b.X)) / 0.785398 + 0.5)) & 3;
            const LPWSTR arrows[] = {LPWSTR(IDC_SIZEWE), LPWSTR(IDC_SIZENWSE), LPWSTR(IDC_SIZENS), LPWSTR(IDC_SIZENESW)};
            c = arrows[turn];
        }
        SetCursor(LoadCursorW(nullptr, c));
        return TRUE;
    }
    case WM_CLOSE: finish(false); return 0;
    case WM_NCDESTROY: self = nullptr; held = -1; shot.free(); if (!IsWindowEnabled(owner)) EnableWindow(owner, TRUE); break;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

bool start() {
    int w, h;
    if (self || !edits::ready() || !(over = view::window()) || !edits::canvas_size(&w, &h)) return false;
    owner = GetAncestor(over, GA_ROOT);
    canvas = {0, 0, double(w), double(h)};
    now = canvas;
    held = -1;
    WNDCLASSW c{};
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = proc;
    c.hInstance = g_module;
    c.lpszClassName = CLASS;
    RegisterClassW(&c);
    RECT r;
    GetWindowRect(over, &r);
    self = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, CLASS, L"拖动改画布大小", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top, owner, nullptr, g_module, nullptr);
    if (!self) return false;
    draw();
    EnableWindow(owner, FALSE);
    ShowWindow(self, GetForegroundWindow() == owner ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (GetForegroundWindow() == self || GetForegroundWindow() == owner) SetFocus(self);
    SetTimer(self, 1, 30, nullptr);
    return true;
}

void close() { finish(false); UnregisterClassW(CLASS, g_module); }
}  // namespace frame
