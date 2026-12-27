#include "onto.h"
#include <math.h>
#include <thread>
#include "tools_ui.h"

namespace onto {
namespace {
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginOnto";
constexpr int SHARP = 1600, QUICK = 640;
enum { OK, CANCEL, RESET, BUTTONS };
HWND self, owner_;
Place at_;
Act act_;
int wide, high;
float ex[2], ey[2], long_x, long_y;
tools::Buffer sheet;
POINT last;
int doing = -1;
bool pen, rough;

int dpi(int v) { return MulDiv(v, tools::window_dpi(self), 96); }
RECT button(int i) {
    RECT r;
    GetClientRect(self, &r);
    const int w = dpi(92), h = dpi(32), gap = dpi(8), x = (r.right - BUTTONS * w - (BUTTONS - 1) * gap) / 2 + i * (w + gap), y = r.bottom - h - dpi(18);
    return {x, y, x + w, y + h};
}
void lay(const uint32_t* from, int w, int h) {
    const int W = sheet.w, H = sheet.h;
    const float ox = float(at_.origin.x), oy = float(at_.origin.y), ax = float(at_.right.x) - ox, ay = float(at_.right.y) - oy, bx = float(at_.down.x) - ox, by = float(at_.down.y) - oy, det = ax * by - ay * bx;
    if (fabsf(det) < 1) return;
    const float ux = by / det * float(w), uy = -bx / det * float(w), vx = -ay / det * float(h), vy = ax / det * float(h);
    const int top = max(0, int(floorf(oy + min(0.0f, ay) + min(0.0f, by)))), end = min(H, int(ceilf(oy + max(0.0f, ay) + max(0.0f, by))));
    const int left = max(0, int(floorf(ox + min(0.0f, ax) + min(0.0f, bx)))), right = min(W, int(ceilf(ox + max(0.0f, ax) + max(0.0f, bx))));
    const auto rows = [=](int y0, int y1) {
        for (int y = y0; y < y1; ++y) for (int x = left; x < right; ++x) {
            const float dx = float(x) + 0.5f - ox, dy = float(y) + 0.5f - oy, u = dx * ux + dy * uy, v = dx * vx + dy * vy;
            if (u < 0 || v < 0 || u >= float(w) || v >= float(h)) continue;
            const int U = int((u + 0.5f) * 256) - 256, V = int((v + 0.5f) * 256) - 256;
            const int i = U >> 8, j = V >> 8;
            const uint32_t fx = uint32_t(U & 255), fy = uint32_t(V & 255);
            const int i0 = max(0, i), i1 = min(w - 1, i + 1);
            const uint32_t *p = from + size_t(max(0, j)) * size_t(w), *q = from + size_t(min(h - 1, j + 1)) * size_t(w);
            const uint32_t a = p[i0], b = p[i1], c = q[i0], d = q[i1];
            if (!(a | b | c | d)) continue;
            const auto two = [](uint32_t m, uint32_t n, uint32_t f) { return (((m & 0xff00ff) * (256 - f) + (n & 0xff00ff) * f) >> 8 & 0xff00ff) | (((m >> 8 & 0xff00ff) * (256 - f) + (n >> 8 & 0xff00ff) * f) & 0xff00ff00); };
            const uint32_t o = two(two(a, b, fx), two(c, d, fx), fy);
            if (o >> 24) sheet.px[size_t(y) * size_t(W) + size_t(x)] = o;
        }
    };
    const int n = min(6, max(1, int(std::thread::hardware_concurrency()) - 1)), all = max(0, end - top);
    std::vector<std::thread> crew;
    for (int i = 1; i < n; ++i) crew.emplace_back(rows, top + all * i / n, top + all * (i + 1) / n);
    rows(top, top + all / n);
    for (auto& t : crew) t.join();
}
void draw() {
    RECT r, on;
    GetClientRect(self, &r);
    GetWindowRect(self, &on);
    if (!sheet.size(r.right, r.bottom)) return;
    {
        G::Bitmap b(r.right, r.bottom, r.right * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(sheet.px));
        G::Graphics g(&b);
        g.Clear(G::Color(1, 0, 0, 0));
        const bool quick = doing >= 0 || rough;
        const float k = min(1.0f, min(float(quick ? QUICK : SHARP) / max(long_x, long_y), min(float(wide) / long_x, float(high) / long_y)));
        const int w = max(1, int(long_x * k + 0.5f)), h = max(1, int(long_y * k + 0.5f));
        std::vector<uint32_t> px;
        if (act_.paint(w, h, quick, &px) && px.size() == size_t(w) * size_t(h)) {
            g.Flush(G::FlushIntentionSync);
            lay(px.data(), w, h);
        }
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(G::TextRenderingHintAntiAlias);
        G::SolidBrush plate(G::Color(210, 30, 30, 30));
        const RECT top = {r.right / 2 - dpi(210), dpi(14), r.right / 2 + dpi(210), dpi(44)};
        g.FillRectangle(&plate, INT(top.left), INT(top.top), INT(top.right - top.left), INT(top.bottom - top.top));
        tools::text(g, L"拖：转　右键拖：移　滚轮：大小　Ctrl 拖：灯光", top, dpi(13), 0xffffff);
        const wchar_t* const NAMES[] = {L"确定", L"取消", L"还原"};
        for (int i = 0; i < BUTTONS; ++i) tools::tab(g, NAMES[i], button(i), dpi(14), i == OK);
    }
    SIZE size = {r.right, r.bottom};
    POINT zero = {}, where = {on.left, on.top};
    BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(self, nullptr, &where, &size, sheet.dc, &zero, 0, &how, ULW_ALPHA);
}
bool press(POINT p, int how) {
    for (int i = 0; i < BUTTONS; ++i) {
        const RECT b = button(i);
        if (!PtInRect(&b, p)) continue;
        if (i == RESET) { act_.reset(); draw(); } else stop(i == OK);
        return false;
    }
    doing = how; last = p;
    return true;
}
void pull(POINT p) {
    if (doing < 0 || (p.x == last.x && p.y == last.y)) return;
    const float dx = float(p.x - last.x), dy = float(p.y - last.y);
    last = p;
    act_.move(doing, (dx * ex[0] + dy * ex[1]) / long_x, (dx * ey[0] + dy * ey[1]) / long_y);
    draw();
}
LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_MBUTTONDOWN:
        if (press(p, m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK ? w & MK_CONTROL ? LIGHT : w & MK_SHIFT ? SLIDE : TURN : SLIDE)) SetCapture(h);
        return 0;
    case WM_MOUSEMOVE: if (!pen) pull(p); return 0;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: if (doing >= 0) { doing = -1; ReleaseCapture(); draw(); } return 0;
    case WM_CAPTURECHANGED: if (!pen && doing >= 0) { doing = -1; draw(); } return 0;
    case WM_POINTERDOWN: case WM_POINTERUPDATE: case WM_POINTERUP: case WM_POINTERCAPTURECHANGED: {
        POINTER_INPUT_TYPE kind = PT_POINTER;
        POINTER_PEN_INFO i{};
        if (!GetPointerType(GET_POINTERID_WPARAM(w), &kind) || kind != PT_PEN) break;
        if (m == WM_POINTERCAPTURECHANGED || m == WM_POINTERUP) { if (doing >= 0) { doing = -1; draw(); } pen = false; return 0; }
        if (!GetPointerPenInfo(GET_POINTERID_WPARAM(w), &i)) break;
        ScreenToClient(h, &p);
        if (m == WM_POINTERDOWN) pen = press(p, i.penFlags & PEN_FLAG_BARREL || GetKeyState(VK_SHIFT) < 0 ? SLIDE : GetKeyState(VK_CONTROL) < 0 ? LIGHT : TURN);
        else if (pen) pull(p);
        return 0;
    }
    case 0x02cc: return 0x1 | 0x10000 | 0x100;
    case WM_MOUSEWHEEL: act_.grow(powf(1.12f, float(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA)); rough = true; draw(); SetTimer(h, 2, 160, nullptr); return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP:
        if (m == WM_KEYDOWN && w == VK_RETURN) stop(true);
        else if (m == WM_KEYDOWN && w == VK_ESCAPE) stop(false);
        return 0;
    case WM_TIMER: {
        if (w == 2) { KillTimer(h, 2); rough = false; draw(); return 0; }
        RECT r, mine;
        if (!IsWindowVisible(at_.over) || !GetWindowRect(at_.over, &r) || !GetWindowRect(h, &mine) || !EqualRect(&r, &mine)) stop(false);
        return 0;
    }
    case WM_SETCURSOR: {
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        bool on = false;
        for (int i = 0; i < BUTTONS; ++i) { const RECT b = button(i); on |= PtInRect(&b, p) != 0; }
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(on ? IDC_ARROW : IDC_SIZEALL)));
        return TRUE;
    }
    case WM_CLOSE: stop(false); return 0;
    case WM_NCDESTROY: self = nullptr; doing = -1; pen = rough = false; sheet.free(); if (!IsWindowEnabled(owner_)) EnableWindow(owner_, TRUE); break;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

bool open() { return self != nullptr; }
bool start(HWND owner, const Place& at, int w, int h, Act act) {
    if (self || !at.over || w < 1 || h < 1) return false;
    const float ax = float(at.right.x - at.origin.x), ay = float(at.right.y - at.origin.y), bx = float(at.down.x - at.origin.x), by = float(at.down.y - at.origin.y);
    long_x = hypotf(ax, ay); long_y = hypotf(bx, by);
    if (long_x < 8 || long_y < 8) return false;
    ex[0] = ax / long_x; ex[1] = ay / long_x; ey[0] = bx / long_y; ey[1] = by / long_y;
    owner_ = owner; at_ = at; act_ = std::move(act); wide = w; high = h;
    WNDCLASSW c{};
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = proc;
    c.hInstance = tools::module_;
    c.lpszClassName = CLASS;
    RegisterClassW(&c);
    RECT r;
    GetWindowRect(at.over, &r);
    self = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, CLASS, L"在画布上转", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top, owner, nullptr, tools::module_, nullptr);
    if (!self) return false;
    draw();
    EnableWindow(owner, FALSE);
    ShowWindow(self, SW_SHOW);
    SetForegroundWindow(self);
    SetTimer(self, 1, 100, nullptr);
    return true;
}
void stop(bool keep) {
    if (!self) return;
    const auto done = act_.done;
    EnableWindow(owner_, TRUE);
    DestroyWindow(self);
    act_ = {};
    done(keep);
}
void unload() { if (self) { EnableWindow(owner_, TRUE); DestroyWindow(self); } UnregisterClassW(CLASS, tools::module_); }
}  // namespace onto
