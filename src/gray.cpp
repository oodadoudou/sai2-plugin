// Grey previews: a picture of what SAI2 shows of the canvas, turned grey. The drawing is never touched.
#include "tools_ui.h"
#include <string.h>
#include "core/color.h"
#include "store.h"

namespace tools {
namespace {
namespace G = Gdiplus;
const wchar_t SMALL[] = L"Sai2GrayWindow", COVER[] = L"Sai2GrayCover";
constexpr int EVERY_MS = 40;
HWND small_, cover;
Buffer now, before, shown;      // the canvas; the canvas last time; the small picture
bool stale = true;              // redraw even if the canvas did not change

int strip(HWND h) { return MulDiv(30, window_dpi(h), 96); }
RECT tab_rect(HWND h, int i) {
    const int d = window_dpi(h);
    auto p = [d](int v) { return MulDiv(v, d, 96); };
    return {p(6 + i * 104), p(4), p(6 + i * 104 + 100), p(26)};
}

RECT dirty;                     // the part of the canvas that changed

// True: `now` holds the canvas and the part in `dirty` is worth drawing again.
bool grab() {
    HWND c = host.canvas ? host.canvas() : nullptr;
    RECT r;
    if (!c || !IsWindowVisible(c) || (host.owner && IsIconic(host.owner)) || !GetClientRect(c, &r) || r.right < 2 || r.bottom < 2) return false;
    if (now.w != r.right || now.h != r.bottom) stale = true;
    if (!now.size(r.right, r.bottom) || !before.size(r.right, r.bottom)) return false;
    HDC dc = GetDC(c);
    if (!dc) return false;
    const BOOL ok = BitBlt(now.dc, 0, 0, now.w, now.h, dc, 0, 0, SRCCOPY);
    ReleaseDC(c, dc);
    GdiFlush();
    if (!ok) return false;
    dirty = {0, 0, now.w, now.h};
    if (!stale) {
        dirty = {now.w, now.h, 0, 0};
        for (int y = 0; y < now.h; ++y) {
            const uint32_t *a = now.px + size_t(y) * now.w, *b = before.px + size_t(y) * now.w;
            if (!memcmp(a, b, size_t(now.w) * 4)) continue;
            dirty.top = min(dirty.top, LONG(y));
            dirty.bottom = y + 1;
            LONG x = 0;
            while (x < dirty.left && a[x] == b[x]) ++x;
            dirty.left = x;
            for (x = now.w; x > dirty.right && a[x - 1] == b[x - 1];) --x;
            dirty.right = max(dirty.right, x);
        }
        if (dirty.top >= dirty.bottom) return false;
    }
    for (LONG y = dirty.top; y < dirty.bottom; ++y) memcpy(before.px + size_t(y) * now.w + dirty.left, now.px + size_t(y) * now.w + dirty.left, size_t(dirty.right - dirty.left) * 4);
    stale = false;
    return true;
}

RECT picture() {                // where the small picture lies in its window
    RECT r;
    GetClientRect(small_, &r);
    const int top = strip(small_), x = (r.right - shown.w) / 2, y = top + (r.bottom - top - shown.h) / 2;
    return {x, y, x + shown.w, y + shown.h};
}

void draw_small() {
    RECT r;
    GetClientRect(small_, &r);
    const int room = r.bottom - strip(small_);
    if (r.right < 8 || room < 8 || !before.px) return;
    const double k = min(double(r.right) / before.w, double(room) / before.h);
    const int w = max(1, int(before.w * k)), h = max(1, int(before.h * k));
    RECT part = dirty;
    const bool resized = !shown.px || shown.w != w || shown.h != h;
    if (!shown.size(w, h)) return;
    if (resized) part = {0, 0, before.w, before.h};
    // The mean of the canvas pixels behind each small one, only where something changed.
    const int x0 = int(int64_t(part.left) * w / before.w), y0 = int(int64_t(part.top) * h / before.h);
    const int x1 = min(w, int(int64_t(part.right) * w / before.w) + 1), y1 = min(h, int(int64_t(part.bottom) * h / before.h) + 1);
    for (int y = y0; y < y1; ++y) {
        const int top = int(int64_t(y) * before.h / h), bottom = max(top + 1, int(int64_t(y + 1) * before.h / h));
        for (int x = x0; x < x1; ++x) {
            const int left = int(int64_t(x) * before.w / w), right = max(left + 1, int(int64_t(x + 1) * before.w / w));
            uint32_t red = 0, green = 0, blue = 0;
            for (int j = top; j < bottom; ++j) {
                const uint32_t* line = before.px + size_t(j) * before.w;
                for (int i = left; i < right; ++i) { red += line[i] >> 16 & 255; green += line[i] >> 8 & 255; blue += line[i] & 255; }
            }
            const uint32_t n = uint32_t((bottom - top) * (right - left)), half = n / 2;
            shown.px[size_t(y) * w + x] = (red + half) / n << 16 | (green + half) / n << 8 | (blue + half) / n;
        }
        color::gray_pixels(shown.px + size_t(y) * w + x0, size_t(x1 - x0), color::Gray(settings->gray_how));
    }
    if (resized) { InvalidateRect(small_, nullptr, FALSE); return; }
    const RECT at = picture();
    HDC dc = GetDC(small_);
    BitBlt(dc, at.left + x0, at.top + y0, x1 - x0, y1 - y0, shown.dc, x0, y0, SRCCOPY);
    ReleaseDC(small_, dc);
}

void draw_cover() {
    const int w = dirty.right - dirty.left;
    for (LONG y = dirty.top; y < dirty.bottom; ++y) color::gray_pixels(now.px + size_t(y) * now.w + dirty.left, size_t(w), color::Gray(settings->gray_how));
    HDC dc = GetDC(cover);
    BitBlt(dc, dirty.left, dirty.top, w, dirty.bottom - dirty.top, now.dc, dirty.left, dirty.top, SRCCOPY);
    ReleaseDC(cover, dc);
}

void follow() {     // the cover lies exactly on the canvas, and nowhere when there is none
    HWND c = host.canvas ? host.canvas() : nullptr;
    RECT r{}, o{};
    const bool show = c && IsWindowVisible(c) && (!host.owner || (!IsIconic(host.owner) && IsWindowEnabled(host.owner))) && GetWindowRect(c, &r) && !IsRectEmpty(&r);
    if (!show) { if (IsWindowVisible(cover)) ShowWindow(cover, SW_HIDE); return; }
    GetWindowRect(cover, &o);
    if (!IsWindowVisible(cover) || !EqualRect(&r, &o)) {
        SetWindowPos(cover, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        stale = true;
    }
}

void CALLBACK tick(HWND, UINT, UINT_PTR, DWORD) {
    if (cover) follow();
    if (!grab()) return;
    if (small_) draw_small();
    if (cover && IsWindowVisible(cover)) draw_cover();
}

UINT_PTR timer;
void clock() {
    const bool need = small_ || cover;
    if (need && !timer) timer = SetTimer(nullptr, 0, EVERY_MS, tick);
    if (!need && timer) { KillTimer(nullptr, timer); timer = 0; now.free(); before.free(); shown.free(); }
    stale = true;
    if (host.changed) host.changed();
}

LRESULT CALLBACK small_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE: return LOWORD(l) == HTCLIENT ? MA_NOACTIVATE : MA_ACTIVATE;
    case WM_EXITSIZEMOVE: remember(h, &settings->gray); store::save_tools(*settings); back_to_sai(); return 0;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {MulDiv(236, window_dpi(h), 96), MulDiv(150, window_dpi(h), 96)}; return 0;
    case WM_SIZE: stale = true; InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_DPICHANGED: { const RECT* r = reinterpret_cast<RECT*>(l); SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDOWN: {
        const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        for (int i = 0; i < 2; ++i) { const RECT r = tab_rect(h, i); if (PtInRect(&r, p)) set_gray(i); }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        Buffer b;
        if (b.size(r.right, r.bottom)) {
            G::Graphics g(b.dc);
            g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
            g.Clear(argb(host.look(theme::PANEL)));
            const double size = 12.0 * window_dpi(h) / 96;
            tab(g, L"明度（推荐）", tab_rect(h, 0), size, settings->gray_how == 0);
            tab(g, L"亮度 Y", tab_rect(h, 1), size, settings->gray_how == 1);
            const RECT body{0, strip(h), r.right, r.bottom};
            const RECT at = picture();
            if (shown.px) BitBlt(b.dc, at.left, at.top, shown.w, shown.h, shown.dc, 0, 0, SRCCOPY);
            else text(g, L"打开一张画布就会显示", body, size, host.look(theme::TEXT_DISABLED));
            BitBlt(dc, 0, 0, r.right, r.bottom, b.dc, 0, 0, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE: remember(h, &settings->gray); store::save_tools(*settings); DestroyWindow(h); back_to_sai(); return 0;
    case WM_DESTROY: small_ = nullptr; clock(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK cover_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); stale = true; return 0; }
    case WM_DESTROY: cover = nullptr; clock(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

void toggle_gray() {
    if (small_) { SendMessageW(small_, WM_CLOSE, 0, 0); return; }
    small_ = make_window(SMALL, L"灰度小窗", small_proc, settings->gray, 420, 320);
    clock();
}

void toggle_overlay() {
    if (cover) { DestroyWindow(cover); return; }
    WNDCLASSW c{};
    c.lpfnWndProc = cover_proc;
    c.hInstance = module_;
    c.lpszClassName = COVER;
    RegisterClassW(&c);
    // Clicks and the pen go straight through to SAI2.
    cover = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, COVER, L"", WS_POPUP, 0, 0, 1, 1, host.owner, nullptr, module_, nullptr);
    if (cover) SetLayeredWindowAttributes(cover, 0, 255, LWA_ALPHA);
    clock();
}

bool gray_open() { return small_ != nullptr; }
bool overlay_open() { return cover != nullptr; }

void set_gray(int how) {
    settings->gray_how = how;
    store::save_tools(*settings);
    stale = true;
    if (small_) InvalidateRect(small_, nullptr, FALSE);
}

void gray_look() { if (small_) { dress(small_); InvalidateRect(small_, nullptr, FALSE); } stale = true; }
void gray_close() { if (small_) DestroyWindow(small_); if (cover) DestroyWindow(cover); }

}  // namespace tools
