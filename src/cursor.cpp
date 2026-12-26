#include "cursor.h"
#include <math.h>
#include <shlobj.h>
#include <atomic>
#include <string>
#include <vector>
#include "bridge.h"
#include "engine.h"
#include "sai.h"
#include "tools_ui.h"
#include "view.h"

extern HMODULE g_module;

namespace cursor {
namespace {
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginCursor";
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

struct Tip { std::wstring path; std::vector<std::vector<uint8_t>> level; std::vector<int> w, h; };      // each level half as large
Tip tip;
HWND ghost;
struct Key { std::wstring path; int size; double m[4]; uint32_t color; bool operator==(const Key& k) const { return path == k.path && size == k.size && !memcmp(m, k.m, sizeof m) && color == k.color; } } drawn;
int side;
UINT_PTR timer;
std::atomic<bool> waiting{false}, on{true};

const std::wstring& folder() {
    static const std::wstring f = [] {
        wchar_t* p = nullptr;
        std::wstring r;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p))) r = std::wstring(p) + L"\\SYSTEMAX Software Development\\SAIv2\\settings\\";
        CoTaskMemFree(p);
        return r;
    }();
    return f;
}

// The picture of the brush in use: white is where it paints.
bool brush(std::wstring* path, int* size) {
    void* tool = sai::at<void*>(sai::host->tool);
    void* s = tool ? in<void*>(tool, 0x68) : nullptr;
    if (!s) return false;
    const int kind = in<int>(s, 0x2c);
    if (kind != 3 && kind != 4) return false;
    const wchar_t* name = &in<wchar_t>(s, 0xf4);
    const std::wstring n(name, wcsnlen(name, 64));
    if (n.empty() || n.size() >= 64 || n.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) return false;
    *path = folder() + (kind == 3 ? L"brushfom\\brshape\\" : L"scatter\\") + n + L".bmp";
    *size = in<int>(s, 0xc);
    return *size > 0 && *size <= 200000;
}

bool load(const std::wstring& path) {
    if (tip.path == path) return !tip.level.empty();
    tip = Tip();
    tip.path = path;        // a file that cannot be read is not tried again and again
    G::Bitmap b(path.c_str());
    const int w = int(b.GetWidth()), h = int(b.GetHeight());
    if (b.GetLastStatus() != G::Ok || w < 1 || h < 1 || w > 4096 || h > 4096) return false;
    G::BitmapData d;
    G::Rect all(0, 0, w, h);
    if (b.LockBits(&all, G::ImageLockModeRead, PixelFormat32bppRGB, &d) != G::Ok) return false;
    std::vector<uint8_t> px(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) px[size_t(y * w + x)] = static_cast<BYTE*>(d.Scan0)[y * d.Stride + x * 4 + 1];
    b.UnlockBits(&d);
    tip.level.push_back(std::move(px)); tip.w.push_back(w); tip.h.push_back(h);
    while (tip.w.back() > 8 && tip.h.back() > 8) {
        const std::vector<uint8_t>& a = tip.level.back();
        const int aw = tip.w.back(), nw = aw / 2, nh = tip.h.back() / 2;
        std::vector<uint8_t> n(size_t(nw) * size_t(nh));
        for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) { const uint8_t* p = &a[size_t(2 * y * aw + 2 * x)]; n[size_t(y * nw + x)] = uint8_t((p[0] + p[1] + p[aw] + p[aw + 1] + 2) / 4); }
        tip.level.push_back(std::move(n)); tip.w.push_back(nw); tip.h.push_back(nh);
    }
    return true;
}

bool draw(const Key& k) {
    // Screen pixels to canvas pixels is k.m; the picture's longer side is as long as the brush is large.
    const double size = k.size / 10.0, zoom = 1 / sqrt(fabs(k.m[0] * k.m[3] - k.m[1] * k.m[2]));
    const double turned = (fabs(k.m[0]) + fabs(k.m[1])) * zoom;
    side = int(min(1600.0, size * zoom * turned + 4)) | 1;
    side = max(side, 17);
    tools::Buffer b;
    if (!b.size(side, side)) return false;
    memset(b.px, 0, size_t(side) * size_t(side) * 4);
    size_t l = 0;
    const int longer = max(tip.w[0], tip.h[0]);
    while (l + 1 < tip.level.size() && double(longer >> (l + 1)) >= size * zoom) ++l;
    const std::vector<uint8_t>& px = tip.level[l];
    const int w = tip.w[l], h = tip.h[l], mid = side / 2;
    const double to = double(max(w, h)) / size;
    for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
        const double dx = x - mid, dy = y - mid, u = (dx * k.m[0] + dy * k.m[2]) * to + w / 2.0 - 0.5, v = (dx * k.m[1] + dy * k.m[3]) * to + h / 2.0 - 0.5;
        if (u <= -1 || v <= -1 || u >= w || v >= h) continue;
        const int i = int(floor(u)), j = int(floor(v));
        const double fu = u - i, fv = v - j;
        auto at = [&](int a, int c) { return a < 0 || c < 0 || a >= w || c >= h ? 0.0 : double(px[size_t(c * w + a)]); };
        const double m = (at(i, j) * (1 - fu) + at(i + 1, j) * fu) * (1 - fv) + (at(i, j + 1) * (1 - fu) + at(i + 1, j + 1) * fu) * fv, a = m * 0.55;
        auto part = [&](int shift) { return uint32_t((k.color >> shift & 255) * a / 255 + 0.5) << shift; };
        b.px[size_t(y) * size_t(side) + size_t(x)] = uint32_t(a + 0.5) << 24 | part(16) | part(8) | part(0);
    }
    for (int i = -7; i <= 7; ++i) for (int e = -1; e <= 1; ++e) {        // the cross: white with a dark edge
        const uint32_t c = e == 0 && abs(i) < 7 ? 0xffffffff : 0xa0000000;
        if (e && abs(i) < 2) continue;
        b.px[size_t(mid + e) * size_t(side) + size_t(mid + i)] = c;
        b.px[size_t(mid + i) * size_t(side) + size_t(mid + e)] = c;
    }
    SIZE s = {side, side};
    POINT zero = {};
    BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    return UpdateLayeredWindow(ghost, nullptr, nullptr, &s, b.dc, &zero, 0, &how, ULW_ALPHA);
}

void hide() { if (ghost && IsWindowVisible(ghost)) ShowWindow(ghost, SW_HIDE); }

void look() {           // on SAI2's thread
    POINT p;
    const sai::Filters& f = sai::host->filters;
    HWND v = view::window();
    if (!on || !v || GetForegroundWindow() != GetAncestor(v, GA_ROOT) || !GetCursorPos(&p) || WindowFromPoint(p) != v || GetAsyncKeyState(VK_LBUTTON) < 0 || view::modifiers() || sai::at<int>(f.busy) || sai::at<void*>(f.current)) { hide(); return; }
    ScreenToClient(v, &p);
    if (!show(p)) hide();
}

void CALLBACK tick(HWND, UINT, UINT_PTR, DWORD) { if (on && !waiting.exchange(true)) bridge::post([] { look(); waiting = false; }); }
}  // namespace

bool show(POINT client) {
    Key k;
    HWND v = view::window();
    if (!v || !view::doc() || !brush(&k.path, &k.size) || !load(k.path) || !view::matrix(k.m)) return false;
    k.color = engine::draw_color();
    if (!ghost) {
        WNDCLASSW c{};
        c.lpfnWndProc = DefWindowProcW;
        c.hInstance = g_module;
        c.lpszClassName = CLASS;
        RegisterClassW(&c);
        ghost = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, CLASS, L"", WS_POPUP, 0, 0, 1, 1, GetAncestor(v, GA_ROOT), nullptr, g_module, nullptr);
        drawn = Key();
        if (!ghost) return false;
    }
    if (!(k == drawn)) { if (!draw(k)) return false; drawn = k; }
    ClientToScreen(v, &client);
    RECT clip;
    GetClientRect(v, &clip);
    MapWindowPoints(v, nullptr, reinterpret_cast<POINT*>(&clip), 2);
    const int x = client.x - side / 2, y = client.y - side / 2;
    OffsetRect(&clip, -x, -y);
    SetWindowRgn(ghost, CreateRectRgnIndirect(&clip), FALSE);
    SetWindowPos(ghost, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return true;
}

void start() { timer = SetTimer(nullptr, 0, 15, tick); }
void enable(bool yes) { on = yes; if (!yes) bridge::post(hide); }
void stop() {
    KillTimer(nullptr, timer);
    bridge::run([] { if (ghost) DestroyWindow(ghost); ghost = nullptr; UnregisterClassW(CLASS, g_module); });
}
}  // namespace cursor
