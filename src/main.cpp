// Loads beside sai2.exe as mscms.dll. Everything the plugin shows runs on one thread of its own;
// only the short work that changes SAI2's colours runs on SAI2's thread (bridge).
#include <windows.h>
#include <string.h>
#include <atomic>
#include "actions.h"
#include "actions_ui.h"
#include "bridge.h"
#include "core/area.h"
#include "core/tag.h"
#include "cursor.h"
#include "deep.h"
#include "edits.h"
#include "engine.h"
#include "extras.h"
#include "filters.h"
#include "form.h"
#include "frame.h"
#include "library.h"
#include "live.h"
#include "panel.h"
#include "sai.h"
#include "solo.h"
#include "sound.h"
#include "stats.h"
#include "thumb.h"
#include "timelapse.h"
#include "timelapse_ui.h"
#include "brushbox.h"
#include "brushes_ui.h"
#include "store.h"
#include "tools.h"
#include "view.h"

HMODULE g_module;
extern "C" __declspec(dllexport) void sai2_theme_plugin() {}

namespace {

Settings settings;
bool beside;                    // development build next to an installed plugin: commands only
ToolSettings tool_settings;
bool paused;                    // SAI2 did not close normally last time: colours wait for the user
std::atomic<HWND> main_window{nullptr};
struct Button { const wchar_t* text; int width; HWND h; } buttons[] = {{L"主题配色", 64, nullptr}, {L"取色", 40, nullptr}, {L"灰度", 40, nullptr}, {L"滤镜", 40, nullptr}, {L"工具", 40, nullptr}};     // from the right
enum { THEME, PICKER, GRAY, FILTER, MORE, BUTTONS };
HWND hovered;
bool offered(int i) { return i == THEME || (i == PICKER ? tool_settings.picker_button : i == GRAY ? tool_settings.gray_button : i == FILTER ? tool_settings.filter_button : tool_settings.more_button); }
bool pressed(int i) { return i == PICKER ? tools::picker_open() : i == GRAY && (tools::gray_open() || tools::overlay_open()); }
void redraw_buttons() { for (Button& b : buttons) if (b.h) InvalidateRect(b.h, nullptr, TRUE); }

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
    redraw_buttons();
    tools::look_changed();
    stats::look_changed();
    actions_ui::look_changed();
    timelapse_ui::look_changed();
    brushes_ui::look_changed();
    win::Window::look_changed();
}

void place_button();

void open_panel() {
    if (!IsWindowEnabled(main_window)) { MessageBeep(MB_ICONWARNING); return; }   // SAI2 waits for a dialog
    panel::Host h;
    h.apply = apply;
    h.scheme = engine::scheme;
    h.official = engine::official;
    h.tools = &tool_settings;
    h.tools_changed = [] { store::save_tools(tool_settings); if (!tool_settings.picker_button && tools::picker_open()) tools::toggle_picker(); if (!tool_settings.gray_button) { if (tools::gray_open()) tools::toggle_gray(); if (tools::overlay_open()) tools::toggle_overlay(); } place_button(); stats::place(); cursor::enable(tool_settings.tip_cursor); thumb::enable(tool_settings.big_thumb); };
    panel::open(main_window, g_module, h, &settings);
}

uint32_t look(int role) {       // a colour of the theme that is on, for the plugin's own windows
    const theme::Theme& t = settings.slot[settings.lock ? 0 : engine::scheme()];
    const bool on = settings.theme_on && !paused;
    static const theme::Theme plain;
    return theme::color_of(on ? t : plain, role, engine::official(on ? t.base : engine::scheme()));
}

void set_draw_color(uint32_t c) {
    static std::atomic<uint32_t> latest;
    static std::atomic<bool> waiting{false};
    latest = c;
    if (waiting.exchange(true)) return;     // the one on its way takes the newest colour along
    bridge::post([] { waiting = false; engine::set_draw_color(latest); });
}

void gray_menu(HWND from) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (tools::gray_open() ? MF_CHECKED : 0), 1, L"灰度小窗");
    AppendMenuW(m, MF_STRING | (tools::overlay_open() ? MF_CHECKED : 0), 2, L"整个画布显示成灰度");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (tool_settings.gray_how == 0 ? MF_CHECKED : 0), 3, L"按明度（推荐）");
    AppendMenuW(m, MF_STRING | (tool_settings.gray_how == 1 ? MF_CHECKED : 0), 4, L"按亮度 Y");
    RECT r;
    GetWindowRect(from, &r);
    SetForegroundWindow(from);      // or the menu would not close on a click elsewhere
    const int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, r.right, r.bottom, 0, from, nullptr);
    DestroyMenu(m);
    if (c == 1) tools::toggle_gray();
    if (c == 2) tools::toggle_overlay();
    if (c == 3 || c == 4) tools::set_gray(c - 3);
    SetForegroundWindow(main_window);
}

// The plugin's own commands, on SAI2's thread; an action that is being recorded takes them in.
bool stamp() { action::Step s; s.kind = action::Step::STAMP; return actions::run(s); }
bool add_live(int f) { action::Step s; s.kind = action::Step::LIVE; s.filter = filters::filter(f).id; return actions::run(s); }
void recolor() {
    action::Step s;
    int f;
    s.kind = action::Step::RELIVE;
    s.value.resize(size_t(filters::ALL));
    if (!live::now(&f, s.value.data())) return;
    s.filter = filters::filter(f).id;
    for (int i = 0; i < 2; ++i) s.value[size_t(filters::SLIDERS + i)] = int(sai::at<uint32_t>(sai::host->draw_color + 4 * uintptr_t(i)) & 0xffffff);
    actions::run(s);
}

constexpr int STAMP = 1000, FRAME = 1001, LUT = 1002, EDIT = 1003, RECOLOR = 1004, WALL = 1005, LIVE = 2000, GRADIENTS = 3000;
void filter_menu(HWND from) {
    HMENU m = CreatePopupMenu();
    const bool ready = filter_host::ready() && IsWindowEnabled(main_window);
    static const wchar_t* const GROUPS[] = {L"调色", L"模糊", L"特效", L"风格", nullptr, L"漫画"};
    for (int g = 0; g < 6; ++g) {
        if (!GROUPS[g]) continue;
        HMENU part = CreatePopupMenu();
        for (int i = 0; i < filters::total(); ++i) if (filters::filter(i).group == g) AppendMenuW(part, MF_STRING | (ready ? 0 : MF_GRAYED), UINT_PTR(i + 1), filters::filter(i).menu);
        if (g == 0) {
            AppendMenuW(part, MF_STRING | (ready ? 0 : MF_GRAYED), LUT, filters::filter(filters::find("plugin.lut")).menu);
            AppendMenuW(part, MF_POPUP | (ready ? 0 : MF_GRAYED), UINT_PTR(library::gradient_menu(GRADIENTS)), filters::filter(filters::find("plugin.preset")).menu);
        }
        AppendMenuW(m, MF_POPUP, UINT_PTR(part), GROUPS[g]);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU layer = CreatePopupMenu();
    AppendMenuW(layer, MF_STRING | (ready ? 0 : MF_GRAYED), UINT_PTR(LIVE + filters::find("plugin.outline")), L"描边（描下面那一层或那一组） ...");
    AppendMenuW(layer, MF_SEPARATOR, 0, nullptr);
    for (int i = 0; i < filters::total(); ++i) if (filters::filter(i).color && tag::can(filters::filter(i))) AppendMenuW(layer, MF_STRING | (ready ? 0 : MF_GRAYED), UINT_PTR(LIVE + i), filters::filter(i).menu);
    AppendMenuW(layer, MF_SEPARATOR, 0, nullptr);
    const bool mine = ready && live::is_live();
    AppendMenuW(layer, MF_STRING | (mine ? 0 : MF_GRAYED), EDIT, L"修改选中的这一层 ...");
    AppendMenuW(layer, MF_STRING | (mine ? 0 : MF_GRAYED), RECOLOR, L"这一层改用现在的前景色和背景色");
    AppendMenuW(m, MF_POPUP, UINT_PTR(layer), L"可再编辑的图层");
    for (int i = 0; i < filters::total(); ++i) if (filters::filter(i).group == 4) AppendMenuW(m, MF_STRING | (ready ? 0 : MF_GRAYED), UINT_PTR(i + 1), filters::filter(i).menu);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, WALL, L"滤镜一览（看着效果选）");
    AppendMenuW(m, MF_STRING | (ready ? 0 : MF_GRAYED), STAMP, L"盖印可见图层");
    AppendMenuW(m, MF_STRING | (ready ? 0 : MF_GRAYED), FRAME, L"拖动改画布大小 ...");
    RECT r;
    GetWindowRect(from, &r);
    SetForegroundWindow(from);
    const int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, r.right, r.bottom, 0, from, nullptr);
    DestroyMenu(m);
    SetForegroundWindow(main_window);
    if (c == STAMP) bridge::post([] { stamp(); });
    else if (c == FRAME) bridge::post([] { frame::start(); });
    else if (c == WALL) extras::wall().toggle();
    else if (c == LUT) library::open_lut(main_window);
    else if (c == EDIT) bridge::post([] { live::edit(); });
    else if (c == RECOLOR) bridge::post(recolor);
    else if (c >= LIVE && c < GRADIENTS) bridge::post([c] { add_live(c - LIVE); });
    else if (c >= GRADIENTS) library::gradient_chosen(main_window, c - GRADIENTS);
    else if (c) bridge::post([c] { filter_host::open(c - 1); });     // SAI2 itself says why when a layer is locked
}

void more_menu(HWND from) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (actions_ui::open() ? MF_CHECKED : 0) | (actions::ready() ? 0 : MF_GRAYED), 1, L"动作（录下操作，一键重做）");
    AppendMenuW(m, MF_STRING | (timelapse_ui::open() ? MF_CHECKED : 0), 2, tool_settings.reel_on ? L"缩时录像（正在录）" : L"缩时录像");
    AppendMenuW(m, MF_STRING | (brushes_ui::open() ? MF_CHECKED : 0), 3, L"笔刷管理（改名、分组、导入导出）");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    win::Window* const windows[] = {&extras::refs(), &extras::palette(), &extras::flipbook(), &extras::slice(), &extras::mock(), &extras::cards(), &extras::sculpt()};
    static const wchar_t* const NAMES[] = {L"参考图", L"色卡（从图里取一套颜色）", L"动画和洋葱皮", L"切图导出", L"周边打样", L"展示图模板（胶片、唱片、车票）", L"3D（捏个大形，放进画布）"};
    for (int i = 0; i < 7; ++i) AppendMenuW(m, MF_STRING | (windows[i]->is_open() ? MF_CHECKED : 0), UINT_PTR(10 + i), NAMES[i]);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU pen = CreatePopupMenu();
    AppendMenuW(pen, MF_STRING | (tool_settings.pen_sound ? 0 : MF_CHECKED), 20, L"关");
    static const wchar_t* const PENS[] = {L"铅笔", L"蘸水笔", L"马克笔", L"毛笔"};
    for (int i = 0; i < 4; ++i) AppendMenuW(pen, MF_STRING | (tool_settings.pen_sound && tool_settings.pen_kind == i ? MF_CHECKED : 0), UINT_PTR(21 + i), PENS[i]);
    AppendMenuW(pen, MF_SEPARATOR, 0, nullptr);
    const int loud[] = {15, 40, 80};
    static const wchar_t* const LOUD[] = {L"小声", L"中等", L"大声"};
    for (int i = 0; i < 3; ++i) AppendMenuW(pen, MF_STRING | (tool_settings.pen_volume == loud[i] ? MF_CHECKED : 0), UINT_PTR(30 + i), LOUD[i]);
    AppendMenuW(m, MF_POPUP, UINT_PTR(pen), L"画画的声音");
    RECT r;
    GetWindowRect(from, &r);
    SetForegroundWindow(from);
    const int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, r.right, r.bottom, 0, from, nullptr);
    DestroyMenu(m);
    SetForegroundWindow(main_window);
    if (c == 1) actions_ui::toggle();
    if (c == 2) timelapse_ui::toggle();
    if (c == 3) brushes_ui::toggle();
    if (c >= 10 && c < 17) windows[c - 10]->toggle();
    if (c >= 20 && c < 33) {
        if (c == 20) tool_settings.pen_sound = false; else if (c < 30) { tool_settings.pen_sound = true; tool_settings.pen_kind = c - 21; } else tool_settings.pen_volume = loud[c - 30];
        store::save_tools(tool_settings);
        sound::set(tool_settings.pen_sound, tool_settings.pen_kind, tool_settings.pen_volume);
    }
}

// The way in: small buttons on the empty part of SAI2's menu row.
void place_button() {
    RECT r;
    if (!GetWindowRect(main_window, &r) || IsIconic(main_window)) return;
    const int dpi = int(engine::ui_dpi(main_window));
    const int h = MulDiv(19, dpi, 96);
    POINT origin{0, 0};
    ClientToScreen(main_window, &origin);
    RECT c;
    GetClientRect(main_window, &c);
    int right = origin.x + c.right - MulDiv(72, dpi, 96);
    for (int i = 0; i < BUTTONS; ++i) {
        Button& b = buttons[i];
        if (!b.h) continue;
        if (!offered(i)) { ShowWindow(b.h, SW_HIDE); continue; }
        const int w = MulDiv(b.width, dpi, 96);
        SetWindowPos(b.h, nullptr, right - w, origin.y - h - 1, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        right -= w + MulDiv(4, dpi, 96);
    }
}

void CALLBACK moved(HWINEVENTHOOK, DWORD, HWND h, LONG object, LONG, DWORD, DWORD) {
    if (object == OBJID_WINDOW && h == main_window) { place_button(); stats::place(); }
}

LRESULT CALLBACK button_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    int me = 0;
    for (int i = 0; i < BUTTONS; ++i) if (buttons[i].h == h) me = i;
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_LBUTTONUP:
        if (me == PICKER) tools::toggle_picker();
        else if (me == GRAY) gray_menu(h);
        else if (me == FILTER) filter_menu(h);
        else if (me == MORE) more_menu(h);
        else open_panel();
        redraw_buttons();
        return 0;
    case WM_MOUSEMOVE:
        if (hovered != h) {
            hovered = h;
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            InvalidateRect(h, nullptr, TRUE);
        }
        return 0;
    case WM_MOUSELEAVE: if (hovered == h) hovered = nullptr; InvalidateRect(h, nullptr, TRUE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_ENDSESSION: if (w) { store::mark_stopped(); stats::stop(true); } return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        auto color = [&](int role) { const uint32_t c = look(role); return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); };
        HBRUSH back = CreateSolidBrush(color(pressed(me) ? theme::SELECTED : hovered == h ? theme::HOVER : theme::PANEL)), edge = CreateSolidBrush(color(theme::BORDER));
        FillRect(dc, &r, back);
        FrameRect(dc, &r, edge);
        DeleteObject(back);
        DeleteObject(edge);
        HFONT f = CreateFontW(-(r.bottom * 12 / 19), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        HGDIOBJ old = SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color(theme::TEXT));
        DrawTextW(dc, me == THEME && paused ? L"配色已停" : buttons[me].text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(f);
        if (me == MORE && tool_settings.reel_on) {      // a red dot while a time-lapse is recorded
            HGDIOBJ b0 = SelectObject(dc, CreateSolidBrush(RGB(224, 60, 60))), p0 = SelectObject(dc, GetStockObject(NULL_PEN));
            const int d = int(r.bottom) / 3;
            Ellipse(dc, r.right - d - 2, 2, r.right - 1, d + 3);
            DeleteObject(SelectObject(dc, b0));
            SelectObject(dc, p0);
        }
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

#ifdef PLUGIN_DEV
LRESULT CALLBACK dev_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_APP + 77) { w ? more_menu(h) : filter_menu(h); return 0; }
    if (m == WM_CLOSE) return 0;                  // only number 9 unloads: closing this window alone would leave the plugin running
    if (m != WM_COPYDATA) return DefWindowProcW(h, m, w, l);
    const auto* c = reinterpret_cast<const COPYDATASTRUCT*>(l);
    if (c->dwData == 8 && c->cbData == 4) {       // open a filter: result + 1
        const int what = *static_cast<const int*>(c->lpData);
        int result = -1;
        return bridge::run([&] { result = filter_host::open(what); }) ? result + 1 : 0;
    }
    if (beside && !(c->dwData == 6 && *static_cast<const int*>(c->lpData) == 4) && c->dwData != 3 && c->dwData != 5 && c->dwData != 7 && c->dwData != 9 && c->dwData < 10) return 0;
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
    if (c->dwData == 11 && c->cbData == 4) {      // edits by number
        const int what = *static_cast<const int*>(c->lpData);
        if (what == 50) { actions_ui::toggle(); return 1; }
        if (what == 48) { brushes_ui::toggle(); return 1; }
        if (what >= 41000 && what < 41008) { win::Window* const w[] = {&extras::refs(), &extras::palette(), &extras::wall(), &extras::slice(), &extras::mock(), &extras::flipbook(), &extras::cards(), &extras::sculpt()}; w[what - 41000]->toggle(); return 1; }
        if (what >= 41020 && what < 41030) { sound::set(what > 41020, what - 41021, 25); return 1; }
        if (what == 41030 || what == 41031) { PostMessageW(h, WM_APP + 77, WPARAM(what - 41030), 0); return 1; }
        if (what == 49) { timelapse_ui::toggle(); return 1; }       // windows belong to this thread
        bool ok = false;
        return bridge::run([&] { if (what == 0) ok = stamp(); if (what == 1) ok = frame::start(); if (what == 3) ok = cursor::show(POINT{700, 400}); if (what == 4) cursor::enable(false); if (what >= 20 && what < 28) { tool_settings.snap_turn = (what - 20) & 1; tool_settings.pick_unlocked = (what - 20) & 2; tool_settings.erase_locked = (what - 20) & 4; } if (what >= 1000 && what < 2000) ok = thumb::test(what - 1000); if (what == 40000) solo::test(-1); if (what > 40000 && what < 41000) ok = solo::test(what - 40000); if (what >= 41010 && what < 41012) tool_settings.snap_move = what - 41010; if (what == 51) actions::undo_last(); if (what == 52) actions::halt(); if (what >= 59 && what < 80) actions::record(what - 60); if (what >= 80 && what < 100) actions::play(what - 80); if (what == 40) ok = live::edit(); if (what == 41) recolor(); if (what >= 2000 && what < 40000) ok = add_live(what - 2000); }) && ok;
    }
    if (c->dwData == 10 && c->cbData == 16) return bridge::run([&] { engine::fake_keys(static_cast<const int*>(c->lpData)); });
    if (c->dwData == 6 && c->cbData == 4) {       // 1 colour window, 2 grey window, 3 grey canvas
        const int what = *static_cast<const int*>(c->lpData);
        what == 1 ? tools::toggle_picker() : what == 2 ? tools::toggle_gray() : what == 3 ? tools::toggle_overlay() : stats::toggle();
        redraw_buttons();
        return 1;
    }
    if (c->dwData == 7) return LRESULT(engine::draw_color()) + 1;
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
    tools::Host t;
    t.owner = h;
    t.color = engine::draw_color;
    t.set_color = set_draw_color;
    t.look = look;
    t.canvas = [] { return engine::canvas(main_window); };
    t.changed = redraw_buttons;
    tools::init(g_module, t, &tool_settings);
#ifdef PLUGIN_DEV
    EnumWindows([](HWND w, LPARAM) -> BOOL { DWORD pid; wchar_t name[32]; GetWindowThreadProcessId(w, &pid); if (pid == GetCurrentProcessId() && GetClassNameW(w, name, 32) && !wcscmp(name, L"Sai2ThemeButton")) beside = true; return TRUE; }, 0);
#endif
    if (!beside) for (Button& b : buttons) b.h = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, h, nullptr, g_module, nullptr);
    place_button();
    stats::start();
    cursor::enable(tool_settings.tip_cursor);
    cursor::start();
    thumb::enable(tool_settings.big_thumb);
    thumb::start();
    deep::start(&tool_settings);
    solo::start(&tool_settings);
    actions::start(actions_ui::refresh);
    timelapse::start(tool_settings.reel_on, tool_settings.reel_every);
    sound::set(tool_settings.pen_sound, tool_settings.pen_kind, tool_settings.pen_volume);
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
    tools::close_all();
    stats::stop(false);
    cursor::stop();
    thumb::stop();
    actions_ui::close();
    timelapse_ui::close();
    brushes_ui::close();
    win::Window::close_all();
    extras::before_unload();
    extras::sculpt_unload();
    sound::stop();
    bridge::run(timelapse::stop);
    form::close();
    bridge::run(actions::stop);
    solo::stop();
    deep::stop();
    for (Button& b : buttons) if (b.h) DestroyWindow(b.h);
    bridge::run([] { filter_host::stop(); view::close(); frame::close(); });
    DestroyWindow(dev);
    UnregisterClassW(c.lpszClassName, g_module);
    UnregisterClassW(d.lpszClassName, g_module);
    UnregisterClassW(L"Sai2ThemePanel", g_module);
    UnregisterClassW(L"Sai2ThemePrompt", g_module);
    for (auto* name : {L"Sai2ColorWindow", L"Sai2ScreenPicker", L"Sai2GrayWindow", L"Sai2GrayCover", L"Sai2PluginCurve"}) UnregisterClassW(name, g_module);
    if (!beside) bridge::run([] { engine::set_font(L"", false); for (int s = 0; s < 2; ++s) engine::write_table(s, engine::official(s)); engine::refresh(); engine::stop(); });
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
#ifndef PLUGIN_DEV
    const bool safe = GetAsyncKeyState(VK_SHIFT) < 0;
    brushbox::at_start(safe);           // before SAI2 reads its brushes
#endif
    if (GetAsyncKeyState(VK_SHIFT) < 0) { store::log(L"按着 Shift 启动：安全模式，插件没有动作"); return TRUE; }
#ifdef PLUGIN_DEV
    // The development loader's reference goes away when it removes its hook: hold one of our own.
    HMODULE self;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&sai2_theme_plugin), &self)) return TRUE;
#endif
    active = true;
    engine::start();
    settings = store::load();
    tool_settings = store::load_tools();
    paused = store::mark_running();
    store::log(L"启动，SAI2 %hs%ls", sai::host->name, paused ? L"；上次没有正常退出，这次先不加载配色" : L"");
#ifndef PLUGIN_DEV
    if (!paused) write(settings);       // before SAI2 builds its interface, so nothing is drawn twice
#endif
    if (HANDLE t = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
