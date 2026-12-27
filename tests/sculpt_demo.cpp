// The 3D window without SAI2: for looking at it and for trying every hand movement. What would go to the canvas goes to a file.
#include <windows.h>
#include "../src/bridge.h"
#include "../src/cels.h"
#include "../src/edits.h"
#include "../src/extras.h"
#include "../src/store.h"
#include "../src/view.h"
#include "tables.inc"
static uint32_t current = 0x4a78c8;
static int canvas_w = 1200, canvas_h = 900;
namespace bridge { void post(std::function<void()> w) { w(); } bool run(std::function<void()> w, DWORD) { w(); return true; } }
namespace edits {
Renew renewable() { return WHOLE_LAYER; }
bool on_model() { return false; }
static int newest = 0;
int model_number() { return newest; }
std::vector<uint32_t> model_layers() { return {}; }
bool ready() { return true; }
bool renew(const wchar_t* step, const std::vector<Fresh>& all, int w, int h) { return new_layers(step, all, w, h); }
bool canvas_size(int* w, int* h) { *w = canvas_w; *h = canvas_h; return canvas_w > 0; }
bool new_layer(const wchar_t* name, const std::vector<uint16_t>& px, int w, int h) {
    std::vector<uint32_t> p(size_t(w) * size_t(h));
    for (size_t i = 0; i < p.size(); ++i) { const uint32_t a = px[i * 4 + 3]; p[i] = (a * 255 / 16384) << 24; if (a) for (int k = 0; k < 3; ++k) p[i] |= std::min(255u, px[i * 4 + size_t(k)] * 255u / a) << (8 * k); }
    return win::save_png(store::folder() + L"\\" + name + L".png", p.data(), w, h, true);
}
bool new_layers(const wchar_t*, const std::vector<Fresh>& all, int w, int h) { for (const Fresh& f : all) if (newest = _wtoi(f.name.c_str() + f.name.rfind(L' ') + 1), !new_layer(f.name.c_str(), f.px, w, h)) return false; return true; }
}
static HWND paper;
namespace view {
HWND window() { return paper; }
bool to_client(float x, float y, POINT* p) { *p = {LONG(60 + x * 0.6f), LONG(40 + y * 0.6f)}; return true; }
}
namespace cels {
std::vector<uint32_t> hide(const std::vector<uint32_t>& i) { return i; }
void unhide(const std::vector<uint32_t>&) {}
void veil(const std::vector<uint32_t>&) {}
void lift() {}
bool read(std::function<bool()> f, DWORD) { return f(); }
bool drawn(win::Picture* o) { return win::load(store::folder() + L"\\layer.png", 1 << 14, o); }
bool spread(const wchar_t*, const std::wstring&, int n, const std::function<bool(int, std::vector<uint16_t>*)>& make) {
    std::vector<uint16_t> px;
    for (int i = 0; i < n; ++i) if (!make(i, &px) || !edits::new_layer((L"turn_" + std::to_wstring(i)).c_str(), px, canvas_w, canvas_h)) return false;
    return true;
}
}
win::Window& extras::flipbook() { return sculpt(); }
namespace win { bool canvas(int, Picture* out, std::wstring*, int*, int*) { out->w = 400; out->h = 300; out->px.resize(120000); for (int i = 0; i < 120000; ++i) out->px[size_t(i)] = 0xff000000 | ((i / 400 / 20 + i % 400 / 20) % 2 ? 0xffe8c0 : 0xc0e0ff); return true; } }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_DESTROY) PostQuitMessage(0);
    if (m == WM_APP + 1) return LRESULT(current);
    if (m == WM_APP + 2) { current = uint32_t(w); return 0; }
    if (m == WM_APP + 3) { extras::sculpt().toggle(); return 0; }
    if (m == WM_APP + 4) { canvas_w = int(w); canvas_h = int(l); return 0; }
    if (m == WM_COPYDATA) { const auto* c = reinterpret_cast<const COPYDATASTRUCT*>(l); return extras::sculpt().click(std::wstring(static_cast<const wchar_t*>(c->lpData), c->cbData / 2)); }
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE i, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = i; c.lpszClassName = L"SculptDemo"; RegisterClassW(&c);
    static HWND top = CreateWindowExW(WS_EX_NOACTIVATE, L"SculptDemo", L"sculpt demo", WS_OVERLAPPEDWINDOW, 60, 60, 300, 200, nullptr, nullptr, i, nullptr);
    ShowWindow(top, SW_SHOWNOACTIVATE);
    paper = CreateWindowExW(WS_EX_NOACTIVATE, L"Static", L"canvas", WS_POPUP | WS_VISIBLE, 700, 300, 860, 640, top, nullptr, i, nullptr);
    static ToolSettings s;
    tools::Host h;
    h.owner = top; h.color = [] { return current; }; h.set_color = [](uint32_t v) { current = v; }; h.second = [] { return 0x3060d0u; };
    h.look = [](int role) { theme::Theme t; return theme::color_of(t, role, DARK_TABLE); };
    tools::init(i, h, &s);
    extras::sculpt().show();
    const bool driven = GetEnvironmentVariableW(L"DRIVEN", nullptr, 0) > 0;
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { if (driven && ((m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST) || m.message == WM_MOUSELEAVE)) continue; TranslateMessage(&m); DispatchMessageW(&m); }
}
