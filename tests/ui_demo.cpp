#include "../src/main.cpp"
#include <shlobj.h>
#include <functional>
#include "tables.inc"

namespace filter_host {
bool ready() { return true; }
Result open(int) { return OPENED; }
Result open_live(int, const int*) { return OPENED; }
void stop() {}
}

namespace bridge {
HWND find_main_window() { return nullptr; }
bool open(HWND) { return false; }
void post(std::function<void()>) {}
bool run(std::function<void()>, DWORD) { return false; }
void close() {}
}

namespace win {
bool canvas(int longest, Picture* out, std::wstring* name, int* full_w, int* full_h) {
    wchar_t art[1024];
    Picture whole;
    if (!GetEnvironmentVariableW(L"ART", art, 1024) || !load(art, 1 << 14, &whole)) return false;
    if (full_w) *full_w = whole.w;
    if (full_h) *full_h = whole.h;
    if (name) *name = L"art";
    return load(art, longest, out);
}
}

namespace {
constexpr wchar_t DESK[] = L"Sai2PluginUiDemo";
constexpr int OWNER_W = 1500, OWNER_H = 900, SETTLE = 500;
std::wstring folder;
int dark = 1;
uint32_t drawing = 0x4a78c8, second = 0xf7d117;

void picture(HWND h, const std::wstring& name) {
    RECT r;
    GetWindowRect(h, &r);
    tools::Buffer b;
    if (!b.size(r.right - r.left, r.bottom - r.top)) return;
    PrintWindow(h, b.dc, 0);
    GdiFlush();
    win::save_png(folder + L"\\" + name + L".png", b.px, b.w, b.h, false);
}
HWND of_class(const wchar_t* cls) {
    struct Find { const wchar_t* cls; HWND h; } f{cls, nullptr};
    EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM p) -> BOOL {
        auto* f = reinterpret_cast<Find*>(p);
        wchar_t c[64];
        GetClassNameW(h, c, 64);
        if (wcscmp(c, f->cls) || !IsWindowVisible(h)) return TRUE;
        f->h = h;
        return FALSE;
    }, LPARAM(&f));
    return f.h;
}
std::function<void()> later;
void CALLBACK fire(HWND h, UINT, UINT_PTR id, DWORD) { KillTimer(h, id); auto f = std::move(later); later = nullptr; if (f) f(); }
void after(std::function<void()> f) { later = std::move(f); SetTimer(main_window, 77, SETTLE, fire); }
void pump(DWORD ms) {
    const DWORD end = GetTickCount() + ms;
    MSG m;
    while (GetTickCount() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); }
}
void board_shot(const std::wstring& name, void (*show)(HWND), std::vector<POINT> clicks = {}) {
    after([=] {
        HWND h = of_class(L"Sai2PluginBoard");
        if (!h) return;
        for (const POINT& p : clicks) { SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(p.x, p.y)); UpdateWindow(h); }
        picture(h, name);
        SendMessageW(h, WM_KEYDOWN, VK_ESCAPE, 0);
    });
    show(main_window);
    pump(300);
}
void window_shot(const std::wstring& name, const wchar_t* cls, const std::function<void()>& toggle) {
    toggle();
    pump(SETTLE);
    if (HWND h = of_class(cls)) picture(h, name);
    toggle();
    pump(50);
}
void art_shots(const std::wstring& tag) {
    wchar_t art[1024];
    GetEnvironmentVariableW(L"ART", art, 1024);
    struct { win::Window& (*w)(); const wchar_t *cls, *name; bool give; int w_, h_; } const LIST[] = {{extras::refs, L"Sai2PluginRefs", L"参考图", true, 560, 620}, {extras::palette, L"Sai2PluginPalette", L"色卡", true, 0, 0}, {extras::slice, L"Sai2PluginSlice", L"切图", false, 0, 0}, {extras::cards, L"Sai2PluginCards", L"展示图", false, 0, 0}, {extras::wall, L"Sai2PluginWall", L"一览", false, 1500, 1010}, {extras::goods, L"Sai2PluginGoods", L"周边", false, 0, 0}};
    for (const auto& i : LIST) {
        i.w().toggle();
        pump(SETTLE);
        HWND h = of_class(i.cls);
        if (!h) continue;
        if (i.w_) SetWindowPos(h, nullptr, 0, 0, i.w_, i.h_, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (i.give) {
            const size_t size = sizeof(DROPFILES) + (wcslen(art) + 2) * sizeof(wchar_t);
            HGLOBAL g = GlobalAlloc(GHND, size);
            auto* d = static_cast<DROPFILES*>(GlobalLock(g));
            d->pFiles = sizeof(DROPFILES); d->fWide = TRUE;
            memcpy(d + 1, art, wcslen(art) * sizeof(wchar_t));
            GlobalUnlock(g);
            SendMessageW(h, WM_DROPFILES, WPARAM(g), 0);
        }
        pump(3000);
        RECT r;
        GetClientRect(h, &r);
        tools::Buffer b;
        if (b.size(r.right, r.bottom)) { PrintWindow(h, b.dc, PW_CLIENTONLY); GdiFlush(); win::save_png(folder + L"\\" + tag + i.name + L".png", b.px, b.w, b.h, false); }
        i.w().toggle();
        pump(50);
    }
}
int picked(std::vector<std::pair<UINT, WPARAM>> sent, POINT click = {-1, -1}) {
    const board::Parts parts{{board::Part::LIST, L"", {{11, icon::PLUS, L"一", false, false}, {12, icon::MINUS, L"二"}, {13, icon::CHECK, L"三"}}}};
    after([=] {
        HWND h = of_class(L"Sai2PluginBoard");
        if (click.x >= 0) SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(click.x, click.y));
        for (const auto& s : sent) SendMessageW(h, s.first, s.second, 0);
        pump(100);
    });
    const int answer = board::pick(main_window, {50, 50, 90, 70}, parts);
    pump(300);
    return answer;
}
bool mixes() {
    tools::toggle_picker();
    pump(200);
    HWND h = of_class(L"Sai2ColorWindow");
    if (!h) return false;
    const auto shown = [&](tools::Buffer& b) { RECT r; GetClientRect(h, &r); if (b.size(r.right, r.bottom)) PrintWindow(h, b.dc, PW_CLIENTONLY); GdiFlush(); };
    const int edge = MulDiv(8, tools::window_dpi(h), 96) + 3;
    tools::Buffer b;
    shown(b);
    const uint32_t first = drawing, other = second;
    int row = -1;
    for (int y = b.h / 3; y < b.h; ++y) if ((b.px[y * b.w + edge] & 0xffffff) == first && (b.px[y * b.w + b.w - edge] & 0xffffff) == other) { row = y + 4; break; }
    bool good = row > 0;
    const auto click = [&](int x) { SendMessageW(h, WM_LBUTTONDOWN, 0, MAKELPARAM(x, row)); SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, row)); pump(200); };
    if (good) {
        const int x = b.w / 2;
        const uint32_t there = b.px[row * b.w + x] & 0xffffff;
        click(x);
        good &= drawing == there && drawing != first;
        click(b.w - edge);
        good &= drawing == other;
        click(edge);
        good &= drawing == first;
        click(x);
        drawing = 0x2e8b57;
        pump(1000);
        shown(b);
        good &= (b.px[row * b.w + edge] & 0xffffff) == 0x2e8b57;
        second = 0x101010;
        pump(1000);
        shown(b);
        good &= (b.px[row * b.w + b.w - edge] & 0xffffff) == 0x101010;
    }
    drawing = first;
    second = other;
    tools::toggle_picker();
    return good;
}
int failures() {
    const std::pair<UINT, WPARAM> down{WM_KEYDOWN, VK_DOWN}, enter{WM_KEYDOWN, VK_RETURN}, escape{WM_KEYDOWN, VK_ESCAPE}, away{WM_ACTIVATE, WA_INACTIVE};
    const int unit = tools::window_dpi(main_window);
    const POINT first{MulDiv(30, unit, 96), MulDiv(20, unit, 96)}, last{MulDiv(30, unit, 96), MulDiv(78, unit, 96)};
    int bad = 0;
    bad |= (picked({down, enter}) != 12) << 0;
    bad |= (picked({down, down, enter}) != 13) << 1;
    bad |= (picked({escape}) != 0) << 2;
    bad |= (picked({away}) != 0) << 3;
    bad |= (picked({escape}, first) != 0) << 4;
    bad |= (picked({}, last) != 13) << 5;
    after([] { PostMessageW(of_class(L"Sai2PluginBoard"), WM_KEYDOWN, VK_ESCAPE, 0); });
    board::pick(main_window, {1, 1, 2, 2}, {{board::Part::LIST, L"", {{1, icon::PLUS, L"一"}}}});
    const DWORD start = GetTickCount();
    bad |= (board::pick(main_window, {1, 1, 2, 2}, {{board::Part::LIST, L"", {{1, icon::PLUS, L"一"}}}}) != 0 || GetTickCount() - start > 100) << 6;
    bad |= !mixes() << 7;
    return bad;
}
LRESULT CALLBACK owner_proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

void tip_shot(const std::wstring& name, const wchar_t* cls, POINT at) {
    HWND h = of_class(cls);
    if (!h) return;
    SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y));
    MSG m;
    for (const DWORD end = GetTickCount() + SETTLE; GetTickCount() < end; Sleep(5)) while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) if (m.message != WM_MOUSELEAVE) { TranslateMessage(&m); DispatchMessageW(&m); }
    if (HWND t = of_class(L"Sai2PluginTip")) picture(t, name);
    SendMessageW(h, WM_MOUSELEAVE, 0, 0);
}
void row_shot(const std::wstring& name) {
    for (int i = 0; i < BUTTONS; ++i) if (buttons[i].h) picture(buttons[i].h, name + std::to_wstring(i));
}
void size_buttons(bool names) {
    named = names;
    const int dpi = tools::window_dpi(main_window);
    for (Button& b : buttons) SetWindowPos(b.h, nullptr, 0, 0, MulDiv(names ? 52 : 26, dpi, 96), MulDiv(19, dpi, 96), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    redraw_buttons();
    pump(50);
}
void all(const std::wstring& tag) {
    paused = false;
    size_buttons(true);
    row_shot(tag + L"按钮");
    paused = true;
    picture(buttons[THEME].h, tag + L"按钮停");
    paused = false;
    size_buttons(false);
    row_shot(tag + L"窄按钮");
    board_shot(tag + L"滤镜可改", filter_board, {{60, 485}});
    board_shot(tag + L"画画点过", paint_board, {{60, 170}, {60, 360}, {60, 460}});
    panel::Host h;
    h.apply = [](const Settings&) {};
    h.scheme = [] { return dark; };
    h.official = [](int b) { return b ? DARK_TABLE : LIGHT_TABLE; };
    h.tools = &tool_settings;
    h.tools_changed = [] {};
    window_shot(tag + L"配色面板", L"Sai2ThemePanel", [&] { if (panel::window()) DestroyWindow(panel::window()); else panel::open(main_window, g_module, h, &settings); });
    window_shot(tag + L"取色窗", L"Sai2ColorWindow", tools::toggle_picker);
    window_shot(tag + L"灰度窗", L"Sai2GrayWindow", tools::toggle_gray);
    board_shot(tag + L"渐变", [](HWND h) { choose(h, library::gradients(1)); });
    after([=] { tip_shot(tag + L"提示1", L"Sai2PluginBoard", {60, 170}); if (HWND b = of_class(L"Sai2PluginBoard")) SendMessageW(b, WM_KEYDOWN, VK_ESCAPE, 0); });
    paint_board(main_window);
    pump(300);
    brushes_ui::toggle();
    pump(200);
    if (HWND b = of_class(L"Sai2PluginBrushes")) { RECT r; GetClientRect(b, &r); tip_shot(tag + L"提示2", L"Sai2PluginBrushes", {MulDiv(186 + 8 * 40 + 17, tools::window_dpi(b), 96), r.bottom - MulDiv(52, tools::window_dpi(b), 96)}); }
    brushes_ui::toggle();
    board_shot(tag + L"滤镜", filter_board);
    board_shot(tag + L"画画", paint_board);
    board_shot(tag + L"颜色", color_board);
    board_shot(tag + L"成品", output_board);
    pump(100);
    struct { win::Window& (*w)(); const wchar_t *cls, *name; } const LIST[] = {{extras::refs, L"Sai2PluginRefs", L"参考图"}, {extras::palette, L"Sai2PluginPalette", L"色卡"}, {extras::wall, L"Sai2PluginWall", L"一览"}, {extras::slice, L"Sai2PluginSlice", L"切图"}, {extras::goods, L"Sai2PluginGoods", L"周边"}, {extras::cards, L"Sai2PluginCards", L"展示图"}, {extras::flipbook, L"Sai2PluginFlip", L"动画"}, {extras::sculpt, L"Sai2PluginSculpt", L"3D"}};
    for (const auto& i : LIST) window_shot(tag + i.name, i.cls, [&] { i.w().toggle(); });
    window_shot(tag + L"动作", L"Sai2PluginActions", actions_ui::toggle);
    window_shot(tag + L"缩时", L"Sai2PluginReels", timelapse_ui::toggle);
    window_shot(tag + L"笔刷", L"Sai2PluginBrushes", brushes_ui::toggle);
}
}

int WINAPI wWinMain(HINSTANCE i, HINSTANCE, LPWSTR line, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    folder = line;
    if (folder.rfind(L"go ", 0)) {
        const DWORD MOST = 60000;
        HDESK desk = CreateDesktopW(DESK, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        if (!desk) return 2;
        wchar_t me[1024];
        GetModuleFileNameW(nullptr, me, 1024);
        std::wstring call = L"\"" + std::wstring(me) + L"\" go " + folder, desk_name = DESK;
        STARTUPINFOW s{};
        s.cb = sizeof s;
        s.lpDesktop = &desk_name[0];
        PROCESS_INFORMATION p{};
        if (!CreateProcessW(nullptr, &call[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p)) return 3;
        DWORD code = 4;
        if (WaitForSingleObject(p.hProcess, MOST) == WAIT_OBJECT_0) GetExitCodeProcess(p.hProcess, &code); else TerminateProcess(p.hProcess, 5);
        return int(code);
    }
    folder = folder.substr(3);
    g_module = i;
    WNDCLASSW c{};
    c.lpfnWndProc = owner_proc;
    c.hInstance = i;
    c.lpszClassName = L"UiDemo";
    RegisterClassW(&c);
    main_window = CreateWindowExW(0, c.lpszClassName, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, OWNER_W, OWNER_H, nullptr, nullptr, i, nullptr);
    tools::Host t;
    t.owner = main_window;
    t.color = [] { return drawing; };
    t.second = [] { return second; };
    t.set_color = [](uint32_t c) { drawing = c; };
    t.look = [](int role) { theme::Theme plain; return theme::color_of(plain, role, dark ? DARK_TABLE : LIGHT_TABLE); };
    t.canvas = [] { return HWND(nullptr); };
    tools::init(i, t, &tool_settings);
    WNDCLASSW k{};
    k.lpfnWndProc = button_proc;
    k.hInstance = i;
    k.lpszClassName = L"Sai2ThemeButton";
    RegisterClassW(&k);
    for (Button& b : buttons) b.h = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, k.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, main_window, nullptr, i, nullptr);
    static char blank[64];
    static sai::Host none{};
    sai::host = &none;
    sai::base = uintptr_t(blank);
    dark = folder[0] == L'd';
    folder = folder.substr(1);
    if (GetEnvironmentVariableW(L"ART", nullptr, 0)) { art_shots(L"art-"); return 0; }
    all(dark ? L"深-" : L"浅-");
    const int bad = failures();
    return bad ? 100 + bad : 0;
}
