#include "actions_ui.h"
#include "actions.h"
#include "board.h"
#include "core/area.h"
#include "filters.h"
#include "form.h"
#include "store.h"
#include "tip.h"
#include "tools_ui.h"

namespace actions_ui {
namespace {
using namespace tools;
using action::Action;
using action::Step;
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginActions";
HWND self;
std::vector<Action> list;
actions::State now;
int chosen = -1, step = -1, opened = -1;        // step: in the chosen action, -1: the action itself; opened: whose steps show
int scroll;
struct Row { int action, step; };
std::vector<Row> rows;
struct { bool down, moved; int row, y; } hold;
enum { NEW, RECORD, PLAY, UNDO, MORE, BUTTONS };
int hot = -1;
std::wstring name_of(int i) { return i == NEW ? L"新建" : i == RECORD ? now.recording ? L"停止" : L"录制" : i == PLAY ? now.playing ? L"停止" : L"播放" : i == UNDO ? L"撤销" : L"更多"; }

int px(int v) { return MulDiv(v, window_dpi(self), 96); }
int row_high() { return px(24); }
int foot() { return px(86); }
RECT area() { RECT r; GetClientRect(self, &r); r.top = px(6); r.bottom -= foot(); return r; }
RECT button(int i) {
    RECT r;
    GetClientRect(self, &r);
    const int gap = px(5), w = (r.right - px(16) - (BUTTONS - 1) * gap) / BUTTONS, x = px(8) + i * (w + gap);
    return {x, r.bottom - px(50), x + w, r.bottom - px(8)};
}
void fetch() {
    list = actions::all();
    now = actions::state();
    if (now.recording || now.playing) { chosen = opened = now.which; step = now.playing ? now.step : int(list[size_t(chosen)].steps.size()) - 1; }
    chosen = min(chosen, int(list.size()) - 1);
    if (chosen < 0 && !list.empty()) chosen = 0;
    if (opened >= int(list.size())) opened = -1;
    if (chosen < 0 || step >= int(list[size_t(chosen)].steps.size())) step = -1;
    rows.clear();
    for (int i = 0; i < int(list.size()); ++i) {
        rows.push_back({i, -1});
        if (i == opened) for (int k = 0; k < int(list[size_t(i)].steps.size()); ++k) rows.push_back({i, k});
    }
}
int lines() { const RECT a = area(); return max(1, int(a.bottom - a.top) / row_high()); }
void show_chosen() {
    for (int i = 0; i < int(rows.size()); ++i) if (rows[size_t(i)].action == chosen && rows[size_t(i)].step == step) { if (i < scroll) scroll = i; if (i >= scroll + lines()) scroll = i - lines() + 1; }
}
void again() { fetch(); if (now.recording || now.playing) show_chosen(); InvalidateRect(self, nullptr, FALSE); }
void put() { actions::set(list); fetch(); show_chosen(); InvalidateRect(self, nullptr, FALSE); }

void paint(Buffer& b) {
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    const uint32_t panel = host.look(theme::PANEL), ink = host.look(theme::TEXT), soft = mix(panel, ink, 0.6), sel = host.look(theme::SELECTED);
    g.Clear(argb(panel));
    const RECT a = area();
    const int h = row_high();
    scroll = max(0, min(scroll, int(rows.size()) - lines()));
    if (rows.empty()) {
        text(g, L"还没有动作。", {a.left, a.top + px(30), a.right, a.top + px(54)}, px(14), ink);
        text(g, L"新建 → 录制 → 画 → 停止", {a.left, a.top + px(60), a.right, a.top + px(82)}, px(12), soft);
    }
    g.SetClip(G::Rect(a.left, a.top, a.right - a.left, a.bottom - a.top));
    for (int i = scroll; i < int(rows.size()) && i <= scroll + lines(); ++i) {
        const Row& w = rows[size_t(i)];
        const Action& act = list[size_t(w.action)];
        const RECT r{px(6), a.top + (i - scroll) * h, a.right - px(6), a.top + (i - scroll + 1) * h};
        if (w.action == chosen && w.step == step) { G::SolidBrush s(argb(sel)); g.FillRectangle(&s, INT(r.left), INT(r.top), INT(r.right - r.left), INT(r.bottom - r.top)); }
        if (w.step < 0) {
            // ▸ or ▾
            const G::REAL x = G::REAL(r.left + px(10)), y = G::REAL((r.top + r.bottom) / 2), q = G::REAL(px(4));
            const G::PointF right[] = {{x - q / 2, y - q}, {x + q / 2 + 1, y}, {x - q / 2, y + q}}, down[] = {{x - q, y - q / 2}, {x + q, y - q / 2}, {x, y + q / 2 + 1}};
            G::SolidBrush s(argb(soft));
            g.FillPolygon(&s, w.action == opened ? down : right, 3);
            const std::wstring key = action::key_name(act.key);
            const int kw = key.empty() ? px(6) : px(96);
            text(g, act.name, {r.left + px(20), r.top, r.right - kw, r.bottom}, px(13), ink, 0);
            text(g, key, {r.right - kw, r.top, r.right - px(6), r.bottom}, px(12), soft, 2);
        } else {
            const Step& s = act.steps[size_t(w.step)];
            const RECT box{r.left + px(22), r.top + px(6), r.left + px(34), r.top + px(18)};
            G::Pen p(argb(s.on ? ink : soft), 1.0f);
            g.DrawRectangle(&p, INT(box.left), INT(box.top), INT(box.right - box.left), INT(box.bottom - box.top));
            if (s.on) { G::Pen t(argb(ink), G::REAL(px(2))); const G::PointF v[] = {{G::REAL(box.left + px(3)), G::REAL(box.top + px(6))}, {G::REAL(box.left + px(5)), G::REAL(box.top + px(9))}, {G::REAL(box.left + px(10)), G::REAL(box.top + px(3))}}; g.DrawLines(&t, v, 3); }
            text(g, actions::describe(s), {r.left + px(42), r.top, r.right - px(4), r.bottom}, px(12), s.on ? ink : soft, 0);
        }
    }
    g.ResetClip();
    G::Pen line(argb(host.look(theme::BORDER)));
    g.DrawLine(&line, px(8), a.bottom, b.w - px(8), a.bottom);
    if (now.recording) { G::SolidBrush red(G::Color(224, 60, 60)); g.FillEllipse(&red, px(10), a.bottom + px(13), px(9), px(9)); }
    text(g, now.note, {now.recording ? px(24) : px(10), a.bottom + px(6), b.w - px(8), a.bottom + px(30)}, px(12), soft, 0);
    const bool can = chosen >= 0 && !list[size_t(chosen)].steps.empty() && !now.recording && !now.playing;
    const icon::Id icons[BUTTONS] = {icon::PLUS, now.recording ? icon::STOP : icon::RECORD, now.playing ? icon::STOP : icon::PLAY, icon::UNDO, icon::MORE};
    const bool live[BUTTONS] = {!now.recording && !now.playing, now.recording || (chosen >= 0 && !now.playing), now.playing || can, now.can_undo && !now.recording && !now.playing, !now.recording && !now.playing};
    for (int i = 0; i < BUTTONS; ++i) icon::tile(g, icons[i], name_of(i).c_str(), button(i), window_dpi(self), (i == RECORD && now.recording) || (i == PLAY && now.playing), live[i], hot == i);
}

// ---- what the menus do
void rename() {
    std::vector<form::Field> f{{L"名字", list[size_t(chosen)].name}};
    if (form::ask(self, L"改名字", &f)) { list[size_t(chosen)].name = f[0].value.substr(0, 60); put(); }
}
void add_new() {
    std::vector<form::Field> f{{L"名字", L"动作 " + std::to_wstring(list.size() + 1)}};
    if (!form::ask(self, L"新建动作", &f)) return;
    Action a;
    a.name = f[0].value.substr(0, 60);
    list.push_back(a);
    chosen = opened = int(list.size()) - 1;
    step = -1;
    put();
}
void edit_step() {
    if (chosen < 0 || step < 0) return;
    Step s = list[size_t(chosen)].steps[size_t(step)];
    std::vector<form::Field> f;
    if (s.kind == Step::FILTER || s.kind == Step::LIVE || s.kind == Step::RELIVE) {
        const filters::Filter& w = filters::filter(filters::find(s.filter.c_str()));
        for (int i = 0; i < w.count; ++i) f.push_back({actions::plain(w.slider[i].label), std::to_wstring(s.value[size_t(i)]), true, w.slider[i].min, w.slider[i].max});
    } else if (s.kind == Step::PROPERTY && s.id == action::OPACITY) f.push_back({L"不透明度", std::to_wstring(s.value[0]), true, 0, 100});
    else if (s.kind == Step::PROPERTY && s.id == action::MODE) {
        form::Field c{L"混合模式", L""};
        for (int i = 0; i <= 34; ++i) { Step t = s; t.value[0] = i; std::wstring n = actions::describe(t); n = n.substr(n.find(L'：') + 1); c.choice.push_back(n); if (i == s.value[0]) c.value = n; }
        f.push_back(c);
    } else if (s.kind == Step::PROPERTY) { s.value[0] = !s.value[0]; list[size_t(chosen)].steps[size_t(step)] = s; put(); return; }
    else if (s.kind == Step::SELECT) f.push_back({L"往下几个（负数往上）", std::to_wstring(s.value[0]), true, -9999, 9999});
    if (f.empty()) { form::say(self, L"动作", s.kind == Step::OWN ? L"SAI2 自带的滤镜，参数只能重新录：把这一步删掉，再录一次，然后把新的一步拖到这里。" : L"这一步没有可以改的数字。"); return; }
    if (!form::ask(self, actions::describe(s).substr(0, 20), &f)) return;
    if (!f[0].choice.empty()) s.value[0] = int(std::find(f[0].choice.begin(), f[0].choice.end(), f[0].value) - f[0].choice.begin());
    else for (size_t i = 0; i < f.size(); ++i) s.value[i] = f[i].get();
    if (s.kind == Step::SELECT && !s.value[0]) return;
    list[size_t(chosen)].steps[size_t(step)] = s;
    put();
}
void remove() {
    if (chosen < 0) return;
    if (step >= 0) { auto& s = list[size_t(chosen)].steps; s.erase(s.begin() + step); step = min(step, int(s.size()) - 1); put(); return; }
    if (form::say(self, L"动作", L"把动作「" + list[size_t(chosen)].name + L"」删掉？", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    list.erase(list.begin() + chosen);
    if (opened == chosen) opened = -1; else if (opened > chosen) --opened;
    step = -1;
    put();
}
void bring(const std::vector<Action>& more) {
    for (Action a : more) { for (const Action& b : list) if (b.key == a.key) a.key = 0; list.push_back(a); }
    chosen = int(list.size()) - 1;
    step = -1;
    put();
}
const wchar_t KIND[] = L"SAI2 动作 (*.saiaction)\0*.saiaction\0\0";
void import() {
    std::vector<std::wstring> paths;
    if (!form::files(self, L"导入动作", KIND, &paths)) return;
    for (auto& p : paths) {
        std::string t;
        std::vector<Action> more;
        const wchar_t* wrong = store::read_file(p, &t) ? action::parse(t, &more) : L"文件打不开";
        if (wrong) form::say(self, L"导入动作", p.substr(p.rfind(L'\\') + 1) + L"\n" + wrong + L"。"); else bring(more);
    }
}
void save(bool every) {
    std::wstring path = every ? L"我的动作" : list[size_t(chosen)].name;
    if (!form::file(self, true, L"导出动作", KIND, L"saiaction", &path)) return;
    if (!store::write_file(path, action::text(every ? list : std::vector<Action>{list[size_t(chosen)]}))) form::say(self, L"导出动作", L"没有保存成功。可能是磁盘满了，或者没有写入权限。", MB_ICONERROR);
}
void examples() {
    // Written like a file, so that they go through the same check.
    const char text_[] =
        "SAI2-ACTIONS 1\n"
        "action 0 提取线稿（从选中的图层）\n+ command 131337\n+ command 131337\n+ filter plugin.box 6 0 0\n+ layer 1 28\n+ command 131340\n"
        "action 0 磨皮一层\n+ command 131337\n+ filter plugin.surface 10 20 0 0\n+ layer 2 70\n"
        "action 0 发光一层\n+ command 131337\n+ filter plugin.box 20 0 0\n+ layer 1 3\n+ layer 2 60\n";
    std::vector<Action> more;
    const wchar_t* wrong = action::parse(text_, &more);
    if (wrong) form::say(self, L"动作", wrong); else bring(more);
}
void key() {
    int k = list[size_t(chosen)].key;
    actions::keys(false);
    const bool ok = form::ask_key(self, L"快捷键：" + list[size_t(chosen)].name, &k);
    actions::keys(true);
    if (!ok) return;
    if (k) for (int i = 0; i < int(list.size()); ++i) if (i != chosen && list[size_t(i)].key == k) {
        if (form::say(self, L"动作", action::key_name(k) + L" 已经给了「" + list[size_t(i)].name + L"」。换给这一个？", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        list[size_t(i)].key = 0;
    }
    list[size_t(chosen)].key = k;
    put();
}
void menu(const RECT& at) {
    if (now.recording || now.playing) return;
    const bool one = chosen >= 0;
    board::Part steps{board::Part::LIST}, action{board::Part::LIST}, files{board::Part::LIST};
    if (one && step >= 0) steps.items = {{1, icon::SLIDERS, L"改数字"}, {2, icon::PLAY, L"从这步播放"}, {3, icon::COPY, L"复制这步"}, {4, icon::TRASH, L"删除这步"}};
    action.items = {{10, icon::RENAME, L"改名", false, one}, {11, icon::KEYBOARD, L"快捷键", false, one}, {12, icon::COPY, L"复制动作", false, one}, {13, icon::TRASH, L"删除动作", false, one}};
    files.items = {{20, icon::IMPORT, L"导入"}, {21, icon::EXPORT, L"导出", false, one}, {22, icon::EXPORT_ALL, L"全部导出", false, one}, {30, icon::SAMPLES, L"添加示例"}};
    const int c = board::pick_under(self, at, {steps, action, files});
    switch (c) {
    case 1: edit_step(); break;
    case 2: actions::play(chosen, step); break;
    case 3: { auto& v = list[size_t(chosen)].steps; const Step copy = v[size_t(step)]; v.insert(v.begin() + ++step, copy); put(); break; }
    case 4: remove(); break;
    case 10: rename(); break;
    case 11: key(); break;
    case 12: { Action a = list[size_t(chosen)]; a.key = 0; a.name = (a.name + L" 副本").substr(0, 60); list.insert(list.begin() + ++chosen, a); opened = -1; step = -1; put(); break; }
    case 13: step = -1; remove(); break;
    case 20: import(); break;
    case 21: case 22: save(c == 22); break;
    case 30: examples(); break;
    default: if (c == 0) back_to_sai();
    }
}
void press(int i) {
    if (i == NEW && !now.recording && !now.playing) add_new();
    if (i == RECORD && !now.playing && chosen >= 0) { actions::record(now.recording ? -1 : chosen); back_to_sai(); }
    if (i == PLAY) { if (now.playing) actions::halt(); else if (!now.recording && chosen >= 0) { actions::play(chosen); back_to_sai(); } }
    if (i == UNDO && now.can_undo) { actions::undo_last(); back_to_sai(); }
    if (i == MORE) menu(button(MORE));
}
int row_at(int y) { const RECT a = area(); if (y < a.top || y >= a.bottom) return -1; const int i = scroll + (y - a.top) / row_high(); return i < int(rows.size()) ? i : -1; }
void drag(int y) {
    if (!hold.down || now.recording || now.playing || chosen < 0) return;
    const int i = row_at(y);
    if (i < 0 || abs(y - hold.y) < px(6)) return;
    const Row to = rows[size_t(i)];
    if (step >= 0 && to.action == chosen && to.step >= 0 && to.step != step) { auto& v = list[size_t(chosen)].steps; const Step s = v[size_t(step)]; v.erase(v.begin() + step); v.insert(v.begin() + to.step, s); step = to.step; hold.moved = true; }
    else if (step < 0 && to.step < 0 && to.action != chosen) { const Action a = list[size_t(chosen)]; opened = -1; list.erase(list.begin() + chosen); list.insert(list.begin() + to.action, a); chosen = to.action; hold.moved = true; }
    else return;
    actions::set(list);
    fetch();
    InvalidateRect(self, nullptr, FALSE);
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const POINT at{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_CREATE: self = h; scroll = 0; fetch(); return 0;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_EXITSIZEMOVE: remember(h, &settings->actions); store::save_tools(*settings); back_to_sai(); return 0;
    case WM_GETMINMAXINFO: if (self) reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {px(280), px(260)}; return 0;
    case WM_SIZE: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_MOUSEWHEEL: scroll -= GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * 2; InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); static Buffer b; if (b.size(r.right, r.bottom)) { paint(b); BitBlt(dc, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY); } EndPaint(h, &ps); return 0; }
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: {
        tip::off();
        for (int i = 0; i < BUTTONS; ++i) { const RECT r = button(i); if (PtInRect(&r, at)) { if (m == WM_LBUTTONDOWN) press(i); return 0; } }
        const int i = row_at(at.y);
        if (i < 0 || now.recording || now.playing) return 0;
        const Row r = rows[size_t(i)];
        chosen = r.action;
        step = r.step;
        if (m == WM_LBUTTONDOWN) {
            if (step < 0 && at.x < px(26)) { opened = opened == chosen ? -1 : chosen; fetch(); }
            else if (step >= 0 && at.x >= px(24) && at.x < px(46)) { bool& on = list[size_t(chosen)].steps[size_t(step)].on; on = !on; put(); }
            else { hold = {true, false, i, int(at.y)}; SetCapture(h); }
        }
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSELEAVE: tip::off(); if (hot >= 0) { hot = -1; InvalidateRect(h, nullptr, FALSE); } return 0;
    case WM_MOUSEMOVE: {
        drag(at.y);
        const int i = tip::over(h, at, BUTTONS, button, name_of);
        if (i != hot) { hot = i; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONUP: hold.down = false; ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: hold.down = false; return 0;
    case WM_LBUTTONDBLCLK: if (row_at(at.y) >= 0 && !now.recording && !now.playing) { if (step >= 0) edit_step(); else if (at.x >= px(26)) { opened = opened == chosen ? -1 : chosen; fetch(); InvalidateRect(h, nullptr, FALSE); } } return 0;
    case WM_RBUTTONUP: if (row_at(at.y) >= 0) menu({at.x, at.y, at.x, at.y}); return 0;
    case WM_APP: again(); return 0;
    case WM_CLOSE: if (!IsWindowEnabled(h)) return 0; if (now.recording) actions::record(-1); remember(h, &settings->actions); store::save_tools(*settings); DestroyWindow(h); back_to_sai(); return 0;
    case WM_DESTROY: self = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

void toggle() {
    if (self) { SendMessageW(self, WM_CLOSE, 0, 0); return; }
    WNDCLASSW c{};
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = proc;
    c.hInstance = module_;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.lpszClassName = CLASS;
    RegisterClassW(&c);
    make_window(CLASS, L"动作", proc, settings->actions, 320, 440);
}
bool open() { return self != nullptr; }
void refresh() { if (HWND h = self) PostMessageW(h, WM_APP, 0, 0); }
void look_changed() { if (self) { dress(self); InvalidateRect(self, nullptr, FALSE); } }
void close() { if (self) DestroyWindow(self); UnregisterClassW(CLASS, module_); }
}  // namespace actions_ui
