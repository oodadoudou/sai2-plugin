// Loads beside sai2.exe as mscms.dll. Everything the plugin shows runs on one thread of its own;
// only the short work that changes SAI2's colours runs on SAI2's thread (bridge).
#include <windows.h>
#include <string.h>
#include <atomic>
#include "bridge.h"
#include "engine.h"
#include "panel.h"
#include "sai.h"
#include "store.h"

HMODULE g_module;
extern "C" __declspec(dllexport) void sai2_theme_plugin() {}

namespace {

Settings settings;
bool paused;                    // SAI2 did not close normally last time: colours wait for the user
std::atomic<HWND> main_window{nullptr};
HWND button;
bool hovered;

void tables_for(const Settings& s, uint32_t out[2][sai::COLORS]) {
    for (int i = 0; i < 2; ++i) {
        const theme::Theme& t = s.slot[s.lock ? 0 : i];
        if (s.theme_on) theme::build_table(t, engine::official(t.base), out[i]);
        else memcpy(out[i], engine::official(i), sizeof out[i]);
    }
}

bool write(const Settings& s) {
    uint32_t t[2][sai::COLORS];
    tables_for(s, t);
    // The user's own choice of font first, then the one that belongs to the theme.
    const theme::Theme& now = s.slot[s.lock ? 0 : engine::scheme()];
    const bool own = !s.font.empty();
    engine::set_font(!s.font_on ? L"" : own ? s.font : s.theme_on ? now.font : L"", !own && now.pixel);
    return engine::write_table(0, t[0]) && engine::write_table(1, t[1]);
}

void apply(const Settings& s) {
    static std::atomic<int> latest{0};
    const int mine = ++latest;
    bridge::post([s, mine] {
        if (mine != latest) return;     // a newer one is already waiting
        if (write(s)) engine::refresh();
    });
    paused = false;
    if (button) InvalidateRect(button, nullptr, TRUE);
}

void open_panel() {
    if (!IsWindowEnabled(main_window)) { MessageBeep(MB_ICONWARNING); return; }   // SAI2 waits for a dialog
    panel::Host h;
    h.apply = apply;
    h.scheme = engine::scheme;
    h.official = engine::official;
    panel::open(main_window, g_module, h, &settings);
}

// The way in: a small button on the empty part of SAI2's menu row.
void place_button() {
    RECT r;
    if (!button || !GetWindowRect(main_window, &r) || IsIconic(main_window)) return;
    const int dpi = int(engine::ui_dpi(main_window));
    const int w = MulDiv(64, dpi, 96), h = MulDiv(19, dpi, 96);
    POINT origin{0, 0};
    ClientToScreen(main_window, &origin);
    RECT c;
    GetClientRect(main_window, &c);
    SetWindowPos(button, nullptr, origin.x + c.right - MulDiv(64, dpi, 96) - w - MulDiv(8, dpi, 96), origin.y - h - 1, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CALLBACK moved(HWINEVENTHOOK, DWORD, HWND h, LONG object, LONG, DWORD, DWORD) {
    if (object == OBJID_WINDOW && h == main_window) place_button();
}

LRESULT CALLBACK button_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_LBUTTONUP: open_panel(); return 0;
    case WM_MOUSEMOVE:
        if (!hovered) {
            hovered = true;
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            InvalidateRect(h, nullptr, TRUE);
        }
        return 0;
    case WM_MOUSELEAVE: hovered = false; InvalidateRect(h, nullptr, TRUE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_ENDSESSION: if (w) store::mark_stopped(); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        const theme::Theme& t = settings.slot[settings.lock ? 0 : engine::scheme()];
        const bool on = settings.theme_on && !paused;
        const uint32_t* o = engine::official(on ? t.base : engine::scheme());
        const theme::Theme plain;
        auto color = [&](int role) { const uint32_t c = theme::color_of(on ? t : plain, role, o); return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); };
        HBRUSH back = CreateSolidBrush(color(hovered ? theme::HOVER : theme::PANEL)), edge = CreateSolidBrush(color(theme::BORDER));
        FillRect(dc, &r, back);
        FrameRect(dc, &r, edge);
        DeleteObject(back);
        DeleteObject(edge);
        HFONT f = CreateFontW(-(r.bottom * 12 / 19), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        HGDIOBJ old = SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color(theme::TEXT));
        DrawTextW(dc, paused ? L"配色已停" : L"主题配色", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(f);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

#ifdef PLUGIN_DEV
LRESULT CALLBACK dev_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m != WM_COPYDATA) return DefWindowProcW(h, m, w, l);
    const auto* c = reinterpret_cast<const COPYDATASTRUCT*>(l);
    if (c->dwData == 1 && c->cbData == sizeof(engine::Table)) {     // raw colours into the table in use
        engine::Table t;
        memcpy(t, c->lpData, sizeof t);
        return bridge::run([&] { engine::write_table(engine::scheme(), t); engine::refresh(); });
    }
    if (c->dwData == 3 && c->cbData == 4) {       // try a built-in theme, nothing is saved
        Settings s;
        s.lock = true;
        s.slot[0] = theme::builtin()[*static_cast<const int*>(c->lpData)];
        apply(s);
        return bridge::run([] {});
    }
    if (c->dwData == 2) { apply(settings); return bridge::run([] {}); }
    if (c->dwData == 5 && c->cbData == 12) {
        int v[3];
        memcpy(v, c->lpData, 12);
        return bridge::run([&] { engine::fake_mouse(HWND(INT_PTR(v[0])), v[1], v[2]); });
    }
    if (c->dwData == 4) { open_panel(); return LRESULT(panel::window()); }
    if (c->dwData == 9) { PostQuitMessage(0); return 1; }
    return 0;
}
#endif

DWORD WINAPI worker(void*) {
    HWND h = nullptr;
    while (!(h = bridge::find_main_window())) Sleep(200);
    main_window = h;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!bridge::open(h)) { store::log(L"could not reach SAI2's window"); return 0; }
    WNDCLASSW c{};
    c.lpfnWndProc = button_proc;
    c.hInstance = g_module;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_HAND));
    c.lpszClassName = L"Sai2ThemeButton";
    RegisterClassW(&c);
    button = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, h, nullptr, g_module, nullptr);
    place_button();
    HWINEVENTHOOK follow = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, moved, GetCurrentProcessId(), GetWindowThreadProcessId(h, nullptr), WINEVENT_OUTOFCONTEXT);
#ifdef PLUGIN_DEV
    WNDCLASSW d{};
    d.lpfnWndProc = dev_proc;
    d.hInstance = g_module;
    d.lpszClassName = L"Sai2ThemePluginDev";
    RegisterClassW(&d);
    HWND dev = CreateWindowExW(0, d.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_module, nullptr);
#endif
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
        if (!panel::window() || !IsDialogMessageW(panel::window(), &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    UnhookWinEvent(follow);
#ifdef PLUGIN_DEV
    // Only development builds ever leave a running SAI2: put everything back first.
    if (panel::window()) DestroyWindow(panel::window());
    DestroyWindow(button);
    DestroyWindow(dev);
    UnregisterClassW(c.lpszClassName, g_module);
    UnregisterClassW(d.lpszClassName, g_module);
    UnregisterClassW(L"Sai2ThemePanel", g_module);
    UnregisterClassW(L"Sai2ThemePrompt", g_module);
    bridge::run([] { engine::set_font(L"", false); for (int s = 0; s < 2; ++s) engine::write_table(s, engine::official(s)); engine::refresh(); engine::stop(); });
    bridge::close();
    Sleep(500);     // let SAI2's thread leave our code
    FreeLibraryAndExitThread(g_module, 0);
#endif
    return 0;
}

}  // namespace

#ifdef PLUGIN_DEV
extern "C" __declspec(dllexport) LRESULT CALLBACK sai2_dev_hook(int c, WPARAM w, LPARAM l) { return CallNextHookEx(nullptr, c, w, l); }
#endif

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID exiting) {
    static bool active;
    if (reason == DLL_PROCESS_DETACH && active && exiting) {
        // After a crash the window is still there when the process ends.
        if (!main_window || !IsWindow(main_window)) store::mark_stopped();
    }
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    g_module = instance;
    if (!sai::detect()) {
        wchar_t path[1024], *name;
        // A SAI2 this plugin does not know: say so once in the log, change nothing.
        if (GetModuleFileNameW(nullptr, path, 1024) && (name = wcsrchr(path, L'\\')) && !_wcsicmp(name + 1, L"sai2.exe")) store::log(L"这个 SAI2 版本还没适配，插件没有动作");
        return TRUE;
    }
    if (GetAsyncKeyState(VK_SHIFT) < 0) { store::log(L"按着 Shift 启动：安全模式，插件没有动作"); return TRUE; }
#ifdef PLUGIN_DEV
    // The development loader's reference goes away when it removes its hook: hold one of our own.
    HMODULE self;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&sai2_theme_plugin), &self)) return TRUE;
#endif
    active = true;
    engine::start();
    settings = store::load();
    paused = store::mark_running();
    store::log(L"启动，SAI2 %hs%ls", sai::host->name, paused ? L"；上次没有正常退出，这次先不加载配色" : L"");
#ifndef PLUGIN_DEV
    if (!paused) write(settings);       // before SAI2 builds its interface, so nothing is drawn twice
#endif
    if (HANDLE t = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
