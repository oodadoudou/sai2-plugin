// Loads beside sai2.exe as mscms.dll. Everything the plugin shows runs on one thread of its own;
// only the short work that changes SAI2's colours runs on SAI2's thread (bridge).
#include <windows.h>
#include <string.h>
#include <atomic>
#include "actions.h"
#include "actions_ui.h"
#include "bridge.h"
#include "cels.h"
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
#include "tip.h"
#include "board.h"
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
struct Button { icon::Id icon; const wchar_t* text; HWND h; } buttons[] = {{icon::THEME, L"配色", nullptr}, {icon::OUTPUT, L"成品", nullptr}, {icon::PAINT, L"画画", nullptr}, {icon::FILTERS, L"滤镜", nullptr}, {icon::COLORS, L"颜色", nullptr}, {icon::PICKER, L"取色", nullptr}};     // from the right
enum { THEME, OUTPUT, PAINT, FILTER, COLORS, PICKER, BUTTONS };
bool named = true;
HWND hovered;
bool offered(int i) { return i == THEME || (i == PICKER ? tool_settings.picker_button : i == COLORS ? tool_settings.gray_button : i == FILTER ? tool_settings.filter_button : i == PAINT ? tool_settings.more_button : tool_settings.output_button); }
bool pressed(int i) { return i == PICKER ? tools::picker_open() : i == COLORS && (tools::gray_open() || tools::overlay_open()); }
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
void tools_changed() {
    store::save_tools(tool_settings);
    if (!tool_settings.picker_button && tools::picker_open()) tools::toggle_picker();
    if (!tool_settings.gray_button) { if (tools::gray_open()) tools::toggle_gray(); if (tools::overlay_open()) tools::toggle_overlay(); }
    place_button();
    stats::place();
    cursor::enable(tool_settings.tip_cursor);
    thumb::enable(tool_settings.big_thumb);
}

void open_panel() {
    if (!IsWindowEnabled(main_window)) { MessageBeep(MB_ICONWARNING); return; }   // SAI2 waits for a dialog
    panel::Host h;
    h.apply = apply;
    h.scheme = engine::scheme;
    h.official = engine::official;
    h.tools = &tool_settings;
    h.tools_changed = tools_changed;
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

RECT anchor_of(HWND from) {
    RECT r;
    GetWindowRect(from, &r);
    if (from == main_window) r = {r.right - 120, r.top + 40, r.right - 80, r.top + 60};
    return r;
}
int choose(HWND from, board::Parts parts, const board::Stay& stay = nullptr) {
    const int c = board::pick(main_window, anchor_of(from), std::move(parts), stay, true);
    SetForegroundWindow(main_window);
    return c;
}

void color_board(HWND from) {
    enum { CARDS = 1, GRAY, CANVAS, HOW };
    const auto parts = [] {
        return board::Parts{
            {board::Part::TILES, L"", {{CARDS, icon::CARDS, L"色卡", extras::palette().is_open()}, {GRAY, icon::CONTRAST, L"灰度小窗", tools::gray_open()}, {CANVAS, icon::GRAY_CANVAS, L"灰度画布", tools::overlay_open()}}},
            {board::Part::TILES, L"", {{HOW, icon::EYE, L"人眼明暗", tool_settings.gray_how == 0}, {HOW + 1, icon::IMAGE, L"黑白照片", tool_settings.gray_how == 1}}}};
    };
    const int c = choose(from, parts(), [&](int id, board::Parts* p) {
        if (id < HOW) return false;
        tools::set_gray(id - HOW);
        *p = parts();
        return true;
    });
    if (c == CARDS) extras::palette().toggle();
    if (c == GRAY) tools::toggle_gray();
    if (c == CANVAS) tools::toggle_overlay();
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

void filter_board(HWND from) {
    enum { STAMP = 1000, FRAME, EDIT, RECOLOR, WALL, LAYER, GRADIENTS = 3000 };
    static const int LUT = filters::find("plugin.lut"), PRESET = filters::find("plugin.preset");
    static const struct { int group; const wchar_t* name; } GROUPS[] = {{0, L"调色"}, {1, L"模糊"}, {2, L"特效"}, {3, L"风格"}, {5, L"漫画"}};
    constexpr int OWN_TOOLS = 4;
    const bool ready = filter_host::ready() && IsWindowEnabled(main_window), mine = ready && live::is_live();
    bool layer = false;
    const auto item = [&](int i) { const filters::Filter& f = filters::filter(i); return board::Item{i + 1, icon::of_filter(f.id), f.menu, false, ready && (!layer || tag::can(f))}; };
    const auto parts = [&] {
        board::Parts all;
        for (const auto& g : GROUPS) {
            board::Part part{board::Part::COLUMN, g.name};
            for (int i = 0; i < filters::total(); ++i) if (filters::filter(i).group == g.group) part.items.push_back(item(i));
            if (g.group == 0) for (int i : {LUT, PRESET}) part.items.push_back(item(i));
            all.push_back(part);
        }
        board::Part low;
        low.items.push_back({LAYER, icon::LAYER_EDIT, L"可改图层", layer, ready, L"", {}, L"做成一层，以后随时能改"});
        if (mine) { low.items.push_back({EDIT, icon::LAYER_PEN, L"修改", false, true}); low.items.push_back({RECOLOR, icon::RECOLOR, L"换色", false, true, L"", {}, L"换成现在的前景色和背景色"}); }
        for (int i = 0; i < filters::total(); ++i) if (filters::filter(i).group == OWN_TOOLS) low.items.push_back(item(i));
        low.items.push_back({WALL, icon::WALL, L"一览", extras::wall().is_open()});
        low.items.push_back({STAMP, icon::STAMP, L"盖印", false, ready});
        low.items.push_back({FRAME, icon::CANVAS_SIZE, L"画布大小", false, ready});
        all.push_back(low);
        return all;
    };
    const int c = choose(from, parts(), [&](int id, board::Parts* p) {
        if (id != LAYER) return false;
        layer = !layer;
        *p = parts();
        return true;
    });
    if (c == STAMP) bridge::post([] { stamp(); });
    else if (c == FRAME) bridge::post([] { frame::start(); });
    else if (c == WALL) extras::wall().toggle();
    else if (c == EDIT) bridge::post([] { live::edit(); });
    else if (c == RECOLOR) bridge::post(recolor);
    else if (c == LUT + 1) library::open_lut(main_window);
    else if (c == PRESET + 1) { if (const int g = choose(from, library::gradients(GRADIENTS))) library::gradient_chosen(main_window, g - GRADIENTS); }
    else if (c && layer) bridge::post([c] { add_live(c - 1); });
    else if (c) bridge::post([c] { filter_host::open(c - 1); });     // SAI2 itself says why when a layer is locked
}

void paint_board(HWND from) {
    enum { REFS = 1, BRUSHES, ACTIONS, CLAY, HABIT = 10, PEN = 30, VOLUME = 40 };
    static const struct { icon::Id icon; const wchar_t *name, *help; bool ToolSettings::*on; } HABITS[] = {
        {icon::MAGNET, L"吸附移动", L"移动图层时吸住画布中线和边，按 Alt 不吸", &ToolSettings::snap_move},
        {icon::TURN, L"定角旋转", L"转画布时按 Shift，每 22.5° 停一下", &ToolSettings::snap_turn},
        {icon::SOLO, L"长按单看", L"在图层上按住，只看这一层", &ToolSettings::solo},
        {icon::FRAME_TURN, L"只转选框", L"自由变换时按 ~ 拖动", &ToolSettings::turn_frame},
        {icon::UNLOCKED, L"避开锁定", L"取色时不取锁定的图层", &ToolSettings::pick_unlocked},
        {icon::ERASER, L"锁定可擦", L"锁定透明度时，橡皮也能擦", &ToolSettings::erase_locked},
        {icon::TIP, L"笔尖光标", L"鼠标处显示笔刷形状", &ToolSettings::tip_cursor},
        {icon::THUMB, L"图层大图", L"鼠标停在图层上时显示", &ToolSettings::big_thumb}};
    static const struct { icon::Id icon; const wchar_t* name; } PENS[] = {{icon::PENCIL, L"铅笔"}, {icon::NIB, L"蘸水笔"}, {icon::MARKER, L"马克笔"}, {icon::BRUSHES, L"毛笔"}};
    static const struct { icon::Id icon; const wchar_t* name; int loud; } VOLUMES[] = {{icon::SOUND_LOW, L"小声", 15}, {icon::SOUND_MID, L"中等", 40}, {icon::SOUND, L"大声", 80}};
    const auto parts = [&] {
        board::Part windows, habits{board::Part::TILES, L"习惯"}, pens{board::Part::TILES, L"落笔声"}, volumes;
        windows.items = {{REFS, icon::IMAGE, L"参考图", extras::refs().is_open()}, {BRUSHES, icon::BRUSHES, L"笔刷", brushes_ui::open()}, {ACTIONS, icon::REPEAT, L"动作", actions_ui::open(), actions::ready()}, {CLAY, icon::BOX, L"3D", extras::sculpt().is_open()}};
        int n = 0;
        for (const auto& h : HABITS) habits.items.push_back({HABIT + n++, h.icon, h.name, tool_settings.*h.on, true, L"", {}, h.help});
        n = 0;
        for (const auto& p : PENS) { pens.items.push_back({PEN + n, p.icon, p.name, tool_settings.pen_sound && tool_settings.pen_kind == n}); ++n; }
        n = 0;
        for (const auto& v : VOLUMES) volumes.items.push_back({VOLUME + n++, v.icon, v.name, tool_settings.pen_sound && tool_settings.pen_volume == v.loud, tool_settings.pen_sound});
        return board::Parts{windows, habits, pens, volumes};
    };
    const int c = choose(from, parts(), [&](int id, board::Parts* p) {
        if (id < HABIT) return false;
        if (id < PEN) { bool& on = tool_settings.*HABITS[id - HABIT].on; on = !on; tools_changed(); }
        else {
            const int pen = id - PEN;
            if (id >= VOLUME) tool_settings.pen_volume = VOLUMES[id - VOLUME].loud;
            else if (tool_settings.pen_sound && tool_settings.pen_kind == pen) tool_settings.pen_sound = false;
            else { tool_settings.pen_sound = true; tool_settings.pen_kind = pen; }
            store::save_tools(tool_settings);
            sound::set(tool_settings.pen_sound, tool_settings.pen_kind, tool_settings.pen_volume);
        }
        *p = parts();
        return true;
    });
    if (c == REFS) extras::refs().toggle();
    if (c == BRUSHES) brushes_ui::toggle();
    if (c == ACTIONS) actions_ui::toggle();
    if (c == CLAY) extras::sculpt().toggle();
}

void output_board(HWND from) {
    enum { REEL = 1, DIARY, WINDOWS = 10 };
    static const struct { win::Window& (*window)(); icon::Id icon; const wchar_t* name; } LIST[] = {{extras::flipbook, icon::FILM, L"动画"}, {extras::slice, icon::SLICE, L"切图"}, {extras::cards, icon::TICKET, L"展示图"}, {extras::goods, icon::CUP, L"周边"}};
    board::Part all;
    int n = 0;
    all.items.push_back({REEL, tool_settings.reel_on ? icon::RECORD : icon::VIDEO, L"缩时", timelapse_ui::open()});
    for (const auto& w : LIST) all.items.push_back({WINDOWS + n++, w.icon, w.name, w.window().is_open()});
    all.items.push_back({DIARY, icon::STATS, L"绘画记录"});
    const int c = choose(from, {all});
    if (c == REEL) timelapse_ui::toggle();
    if (c == DIARY) stats::toggle();
    if (c >= WINDOWS) LIST[c - WINDOWS].window().toggle();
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
    int right = origin.x + c.right - MulDiv(72, dpi, 96), count = 0;
    constexpr int OWN_MENUS = 560, WIDE = 52, NARROW = 26, GAP = 4;
    for (int i = 0; i < BUTTONS; ++i) count += offered(i);
    named = c.right - MulDiv(72 + OWN_MENUS + count * (WIDE + GAP), dpi, 96) >= 0;
    for (int i = 0; i < BUTTONS; ++i) {
        Button& b = buttons[i];
        if (!b.h) continue;
        if (!offered(i)) { ShowWindow(b.h, SW_HIDE); continue; }
        const int w = MulDiv(named ? WIDE : NARROW, dpi, 96);
        SetWindowPos(b.h, nullptr, right - w, origin.y - h - 1, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        right -= w + MulDiv(GAP, dpi, 96);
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
        tip::off();
        if (me == PICKER) tools::toggle_picker();
        else if (me == COLORS) color_board(h);
        else if (me == FILTER) filter_board(h);
        else if (me == PAINT) paint_board(h);
        else if (me == OUTPUT) output_board(h);
        else open_panel();
        redraw_buttons();
        return 0;
    case WM_MOUSEMOVE:
        if (hovered != h) {
            hovered = h;
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            InvalidateRect(h, nullptr, TRUE);
            RECT r;
            GetClientRect(h, &r);
            if (me == THEME && paused) tip::at(h, r, L"配色已停，点开再确定一次就恢复");
            else if (!named) tip::at(h, r, buttons[me].text);
        }
        return 0;
    case WM_MOUSELEAVE: tip::off(); if (hovered == h) hovered = nullptr; InvalidateRect(h, nullptr, TRUE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_ENDSESSION: if (w) { store::mark_stopped(); stats::stop(true); } return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        tools::Buffer b;
        if (b.size(r.right, r.bottom)) {
            namespace G = Gdiplus;
            G::Graphics g(b.dc);
            g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
            g.Clear(tools::argb(tools::host.look(theme::PANEL)));
            const int high = r.bottom, size = high * 14 / 19;
            tools::rounded(g, r, high * 5 / 19, tools::host.look(pressed(me) ? theme::SELECTED : hovered == h ? theme::HOVER : theme::PANEL), tools::host.look(theme::BORDER));
            const int left = named ? high * 5 / 19 : (r.right - size) / 2;
            icon::draw(g, me == THEME && paused ? icon::ALERT : buttons[me].icon, {left, 0, left + size, high}, size, tools::host.look(theme::TEXT));
            if (named) tools::text(g, buttons[me].text, {left + size, 0, r.right, high}, high * 12.0 / 19, tools::host.look(theme::TEXT));
            if (me == OUTPUT && tool_settings.reel_on) { const int d = high / 3; G::SolidBrush red(G::Color(224, 60, 60)); g.SetSmoothingMode(G::SmoothingModeAntiAlias); g.FillEllipse(&red, int(r.right) - d - 2, 1, d, d); }
            g.Flush(G::FlushIntentionSync);
            BitBlt(dc, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

#ifdef PLUGIN_DEV
LRESULT CALLBACK dev_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_APP + 77) { void (*const show[])(HWND) = {filter_board, paint_board, color_board, output_board}; show[w](main_window); return 0; }
    if (m == WM_CLOSE) return 0;                  // only number 9 unloads: closing this window alone would leave the plugin running
    if (m != WM_COPYDATA) return DefWindowProcW(h, m, w, l);
    const auto* c = reinterpret_cast<const COPYDATASTRUCT*>(l);
    if (c->dwData == 8 && c->cbData == 4) {       // open a filter: result + 1
        const int what = *static_cast<const int*>(c->lpData);
        int result = -1;
        return bridge::run([&] { result = filter_host::open(what); }) ? result + 1 : 0;
    }
    if (beside && !(c->dwData == 6 && (*static_cast<const int*>(c->lpData) == 4 || *static_cast<const int*>(c->lpData) == 1)) && c->dwData != 3 && c->dwData != 5 && c->dwData != 7 && c->dwData != 9 && c->dwData < 10) return 0;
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
        if (what >= 41000 && what < 41008) { win::Window* const w[] = {&extras::refs(), &extras::palette(), &extras::wall(), &extras::slice(), &extras::goods(), &extras::flipbook(), &extras::cards(), &extras::sculpt()}; w[what - 41000]->toggle(); return 1; }
        if (what >= 41020 && what < 41030) { sound::set(what > 41020, what - 41021, 25); return 1; }
        if (what >= 41030 && what < 41034) { PostMessageW(h, WM_APP + 77, WPARAM(what - 41030), 0); return 1; }
        if (what == 49) { timelapse_ui::toggle(); return 1; }       // windows belong to this thread
        bool ok = false;
        return bridge::run([&] { if (what == 0) ok = stamp(); if (what == 1) ok = frame::start(); if (what == 3) ok = cursor::show(POINT{700, 400}); if (what == 4) cursor::enable(false); if (what >= 20 && what < 28) { tool_settings.snap_turn = (what - 20) & 1; tool_settings.pick_unlocked = (what - 20) & 2; tool_settings.erase_locked = (what - 20) & 4; } if (what >= 1000 && what < 2000) ok = thumb::test(what - 1000); if (what == 40000) solo::test(-1); if (what > 40000 && what < 41000) ok = solo::test(what - 40000); if (what >= 41010 && what < 41012) tool_settings.snap_move = what - 41010; if (what == 51) actions::undo_last(); if (what == 52) actions::halt(); if (what >= 59 && what < 80) actions::record(what - 60); if (what >= 80 && what < 100) actions::play(what - 80); if (what == 40) ok = live::edit(); if (what == 41) recolor(); if (what >= 2000 && what < 40000) ok = add_live(what - 2000); }) && ok;
    }
    if (c->dwData == 13) {
        const std::wstring name(static_cast<const wchar_t*>(c->lpData), c->cbData / 2);
        return (name[0] == L'F' ? extras::flipbook() : name[0] == L'G' ? extras::goods() : extras::sculpt()).click(name.substr(1)) ? 1 : 0;
    }
    if (c->dwData == 14) {
        const std::wstring all(static_cast<const wchar_t*>(c->lpData), c->cbData / 2);
        const size_t cut = all.find(L'|');
        return extras::flip_write(all.substr(0, cut), all.substr(cut + 1), 0, false, 0).rfind(L"存好了", 0) == 0;
    }
    if (c->dwData == 12 && c->cbData == 16) {
        int v[4];
        memcpy(v, c->lpData, 16);
        bool ok = false;
        const std::vector<uint32_t> one{uint32_t(v[1])};
        cels::Sheet s;
        win::Picture p;
        cels::Parts parts;
        LARGE_INTEGER t0, t1, f;
        if (v[0] == 10 || v[0] == 11 || v[0] == 12 || v[0] == 15) cels::read([] { return true; });
        const bool ran = bridge::run([&] {
            QueryPerformanceCounter(&t0);
            switch (v[0]) {
            case 0: cels::look(0, &s); ok = s.open; break;
            case 1: ok = cels::show(one, v[1] == 0); break;
            case 2: ok = cels::go(uint32_t(v[1]), L""); break;
            case 3: ok = cels::start(); break;
            case 4: ok = cels::add(uint32_t(v[1])); break;
            case 5: ok = cels::copy(uint32_t(v[1])); break;
            case 6: ok = cels::remove(uint32_t(v[1])); break;
            case 7: ok = cels::move(uint32_t(v[1]), uint32_t(v[2]), v[3] != 0); break;
            case 8: ok = cels::rename(uint32_t(v[1]), film::with_hold(std::to_wstring(v[1]), v[2])); break;
            case 9: { film::Move m; m.way = v[2]; m.much = 1; ok = cels::animate(uint32_t(v[1]), m, v[3]); break; }
            case 13: {
                void* doc = sai::at<void*>(sai::host->filters.doc);
                for (char* l = *reinterpret_cast<char**>(static_cast<char*>(doc) + 0x1d0); l; l = *reinterpret_cast<char**>(l)) { const int id = *reinterpret_cast<int*>(l + 0x200); l[0x20a] = id == v[1] || id == v[2] || id == v[3]; }
                static_cast<char*>(doc)[0x292] = 1;
                ok = cels::start();
                break;
            }
            case 14: {
                win::Picture q;
                if (!win::load(store::folder() + L"\\layer.png", 1 << 14, &q)) break;
                std::vector<uint16_t> px(q.px.size() * 4);
                for (size_t i = 0; i < q.px.size(); ++i) { const uint32_t a = (q.px[i] >> 24) * 16384 / 255; px[i * 4 + 3] = uint16_t(a); for (int k = 0; k < 3; ++k) px[i * 4 + size_t(k)] = uint16_t((q.px[i] >> (8 * k) & 255) * a / 255); }
                ok = edits::new_layer(L"\u773c\u775b", px, q.w, q.h);
                break;
            }
            case 15: ok = cels::drawn(&p); break;
            case 16: case 17: {
                cels::look(0, &s);
                if (s.track < 0) break;
                std::vector<uint32_t> ids;
                for (const auto& i : s.tracks[size_t(s.track)].cels) ids.push_back(i.id);
                ok = v[0] == 16 ? cels::holds(ids, v[1]) : cels::reverse(ids);
                break;
            }
            case 10: ok = cels::picture(one, v[2], &p); break;
            case 11: ok = cels::alone(uint32_t(v[1]), v[2], &p); break;
            case 12: ok = cels::parts(uint32_t(v[1]), one, v[2], &parts); if (ok) { p.w = parts.w; p.h = parts.h; p.px = v[3] ? parts.above : parts.below; } break;
            }
            QueryPerformanceCounter(&t1);
        }, 30000);
        QueryPerformanceFrequency(&f);
        std::string out = "ok=" + std::to_string(int(ran && ok)) + " ms=" + std::to_string(double(t1.QuadPart - t0.QuadPart) * 1000 / double(f.QuadPart)) + "\n";
        if (!v[0]) {
            out += "track=" + std::to_string(s.track) + " cel=" + std::to_string(s.cel) + " chosen=" + std::to_string(s.chosen) + " mark=" + std::to_string(s.mark) + " rest=" + std::to_string(s.rest) + "\n";
            for (const auto& t : s.tracks) { out += "T " + std::to_string(t.id) + "\n"; for (const auto& i : t.cels) out += "C " + std::to_string(i.id) + " " + std::to_string(i.hold) + " " + std::to_string(i.print) + "\n"; }
        }
        store::write_file(store::folder() + L"\\cels.txt", out);
        if (!p.px.empty()) win::save_png(store::folder() + L"\\cels.png", p.px.data(), p.w, p.h, true);
        return ran && ok;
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
    t.second = engine::second_color;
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
    tip::close();
    board::close();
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
