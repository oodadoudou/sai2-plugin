#include "brushes_ui.h"
#include <map>
#include <memory>
#include <set>
#include <thread>
#include "board.h"
#include "brushbox.h"
#include "form.h"
#include "store.h"
#include "tip.h"
#include "tools_ui.h"
#include <shellapi.h>

namespace brushes_ui {
namespace {
using namespace tools;
using toolbox::Change;
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginBrushes", TITLE[] = L"笔刷";
constexpr UINT ARRIVED = WM_APP, PROGRESS = WM_APP + 1;
constexpr int ALL = -1;
HWND self, search;
HFONT font;
bool there, reading;
int read_done, read_all, group = ALL, scroll, group_scroll, last_clicked = -1, drop_on = -2;
bool pressed, dragging;
POINT press_at;
std::vector<int> shown;             // tools in the list
std::set<int> picked;
std::wstring said;
std::map<std::string, brushes::Gray> tips;      // small ones, by the brush's text

enum { RENAME, MOVE, COPY, REMOVE, IMPORT, EXPORT, BACK, MORE, HELP, NEW_GROUP, NAME_GROUP, NO_GROUP, BUTTONS };
int hot = -1;
std::wstring name_of(int i) {
    static const wchar_t* const NAMES[BUTTONS] = {L"改名", L"移到分组", L"复制到", L"删除", L"导入", L"导出", L"撤销", L"更多", L"Ctrl 或 Shift 多选，拖到左边移动分组。\n改动在重开 SAI2 时生效，会先自动备份。", L"新分组", L"改组名", L"解散"};
    return NAMES[i];
}
int px(int v) { return MulDiv(v, window_dpi(self), 96); }
RECT client() { RECT r; GetClientRect(self, &r); return r; }
RECT groups_area() { const RECT c = client(); return {px(8), px(8), px(178), c.bottom - px(88)}; }
RECT tools_area() { const RECT c = client(); return {px(186), px(42), c.right - px(8), c.bottom - px(88)}; }
RECT search_area() { const RECT c = client(); return {px(214), px(8), c.right - px(8), px(34)}; }
RECT button(int i) {
    const RECT c = client();
    constexpr int WIDE = 54, GAP = 4;
    const int x = i < NEW_GROUP ? px(186) + i * px(WIDE + GAP) : px(8) + (i - NEW_GROUP) * px(WIDE + GAP);
    return {x, c.bottom - px(80), x + px(i == HELP ? 26 : WIDE), c.bottom - px(38)};
}
int row_high() { return px(40); }
int group_high() { return px(26); }
void again() { if (self) InvalidateRect(self, nullptr, FALSE); }

std::vector<int> group_rows() { std::vector<int> r{ALL}; r.insert(r.end(), brushbox::box().order.begin(), brushbox::box().order.end()); if (brushbox::box().groups.count(0) && !brushbox::box().groups.at(0).places.empty()) r.push_back(0); return r; }
std::wstring group_name(int g) {
    if (g == ALL) return L"全部笔刷";
    if (!g) return L"未整理";
    const auto i = brushbox::box().groups.find(g);
    return i == brushbox::box().groups.end() ? L"" : i->second.name.empty() ? L"（没名字）" : i->second.name;
}
bool has(std::wstring where, const std::wstring& what) { CharLowerBuffW(&where[0], DWORD(where.size())); return where.find(what) != std::wstring::npos; }
void list() {
    shown.clear();
    wchar_t w[100] = L"";
    if (search) GetWindowTextW(search, w, 100);
    std::wstring what = w;
    CharLowerBuffW(&what[0], DWORD(what.size()));
    const auto& b = brushbox::box();
    if (group > 0 && !b.groups.count(group)) group = ALL;
    std::set<int> been;
    for (int g : group_rows()) if (g != ALL && (group == ALL || group == g)) {
        auto places = b.groups.at(g).places;
        std::sort(places.begin(), places.end());
        for (auto& p : places) {
            const auto t = b.tools.find(p.second);
            if (t != b.tools.end() && been.insert(p.second).second && (what.empty() || has(t->second.name + L" " + t->second.line2 + L" " + t->second.kind, what))) shown.push_back(p.second);
        }
    }
    if (group == ALL) for (auto& t : b.tools) if (!been.count(t.first) && (what.empty() || has(t.second.name + L" " + t.second.line2 + L" " + t.second.kind, what))) shown.push_back(t.first);      // in no group at all
    for (auto i = picked.begin(); i != picked.end();) if (std::find(shown.begin(), shown.end(), *i) == shown.end()) i = picked.erase(i); else ++i;
    again();
}
std::vector<int> chosen() { std::vector<int> r; for (int t : shown) if (picked.count(t)) r.push_back(t); return r; }       // as listed

const brushes::Gray& small(const std::string& tool) {
    std::string key;
    for (auto& p : toolbox::pictures(tool)) if (!strcmp(p.key, "fomnam")) key = toolbox::utf8(p.folder) + "/" + toolbox::utf8(p.name);
    const auto i = tips.find(key);
    if (i != tips.end()) return i->second;
    const int n = px(32);
    brushes::Gray to{n, n, std::vector<uint8_t>(size_t(n * n))};
    const brushes::Gray g = key.empty() ? brushes::Gray() : brushbox::tip(tool);
    if (!g.empty()) {
        const double k = std::max(g.w, g.h) / double(n);
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            const int x0 = int(floor((x - n / 2.0) * k + g.w / 2.0)), y0 = int(floor((y - n / 2.0) * k + g.h / 2.0)), s = std::max(1, int(ceil(k)));
            int sum = 0;
            for (int b = y0; b < y0 + s; ++b) for (int a = x0; a < x0 + s; ++a) if (a >= 0 && b >= 0 && a < g.w && b < g.h) sum += g.px[size_t(b) * size_t(g.w) + size_t(a)];
            to.px[size_t(y * n + x)] = uint8_t(sum / (s * s));
        }
    } else for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) to.px[size_t(y * n + x)] = uint8_t(255 * std::max(0.0, std::min(1.0, n * 0.3 - hypot(x - n / 2.0 + .5, y - n / 2.0 + .5) + .5)));
    if (tips.size() > 4000) tips.clear();
    return tips[key] = to;
}

void paint(Buffer& b) {
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    const uint32_t panel = host.look(theme::PANEL), ink = host.look(theme::TEXT), soft = mix(panel, ink, 0.6), sel = host.look(theme::SELECTED), bar = host.look(theme::ACCENT);
    g.Clear(argb(panel));
    G::Pen edge(argb(host.look(theme::BORDER))), strong(argb(bar), G::REAL(px(2)));
    const auto& box = brushbox::box();
    const RECT gr = groups_area(), tr = tools_area();
    const auto frame = [&](const RECT& r) { g.ResetClip(); g.DrawRectangle(&edge, INT(r.left), INT(r.top), INT(r.right - r.left - 1), INT(r.bottom - r.top - 1)); g.SetClip(G::Rect(r.left + 1, r.top + 1, r.right - r.left - 2, r.bottom - r.top - 2)); };
    frame(gr);
    const std::vector<int> rows = group_rows();
    group_scroll = max(0, min(group_scroll, int(rows.size()) - int(gr.bottom - gr.top) / group_high()));
    for (int i = group_scroll; i < int(rows.size()); ++i) {
        const int y = gr.top + 1 + (i - group_scroll) * group_high();
        if (y > gr.bottom) break;
        if (rows[size_t(i)] == group) { G::SolidBrush s(argb(sel)); g.FillRectangle(&s, INT(gr.left + 1), y, INT(gr.right - gr.left - 2), group_high()); }
        if (dragging && rows[size_t(i)] == drop_on) g.DrawRectangle(&strong, INT(gr.left + px(2)), y + px(1), INT(gr.right - gr.left - px(4)), group_high() - px(2));
        const size_t n = rows[size_t(i)] == ALL ? box.tools.size() : box.groups.at(rows[size_t(i)]).places.size();
        text(g, group_name(rows[size_t(i)]), {gr.left + px(8), y, gr.right - px(40), y + group_high()}, px(13), ink, 0);
        text(g, std::to_wstring(n), {gr.right - px(44), y, gr.right - px(8), y + group_high()}, px(11), soft, 2);
    }
    frame(tr);
    const int lines = int(tr.bottom - tr.top) / row_high();
    scroll = max(0, min(scroll, int(shown.size()) - lines));
    const int n = px(32);
    std::vector<uint32_t> pic(size_t(n * n));
    for (int i = scroll; i < int(shown.size()) && i <= scroll + lines; ++i) {
        const auto& t = box.tools.at(shown[size_t(i)]);
        const int y = tr.top + 1 + (i - scroll) * row_high();
        const bool on = picked.count(shown[size_t(i)]);
        const uint32_t back = on ? sel : panel;
        if (on) { G::SolidBrush s(argb(sel)); g.FillRectangle(&s, INT(tr.left + 1), y, INT(tr.right - tr.left - 2), row_high()); }
        const auto& tip = small(t.text);
        if (tip.w == n) {
            for (size_t k = 0; k < pic.size(); ++k) pic[k] = 0xff000000 | mix(back, ink, tip.px[k] / 255.0);
            G::Bitmap m(n, n, n * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(pic.data()));
            g.DrawImage(&m, INT(tr.left + px(6)), y + px(4), n, n);
        }
        wchar_t s[60];
        const int size = atoi(toolbox::value(t.text, "cursize").c_str());
        if (size) swprintf(s, 60, L"　%.4g px", size / 10.0); else *s = 0;
        text(g, t.name.empty() ? L"（没名字）" : t.name, {tr.left + px(48), y + px(2), tr.right - px(8), y + px(22)}, px(13), ink, 0);
        text(g, (t.line2.empty() ? L"" : t.line2 + L"　") + t.kind + (t.link ? L"" : s) + (group == ALL ? L"　" + group_name(max(0, box.group_of(shown[size_t(i)]))) : L""), {tr.left + px(48), y + px(20), tr.right - px(8), y + px(38)}, px(11), soft, 0);
    }
    if (!there) text(g, L"没找到 SAI2 的笔刷文件夹", {tr.left, tr.top + px(20), tr.right, tr.top + px(44)}, px(13), soft);
    else if (shown.empty()) text(g, L"这里没有笔刷", {tr.left, tr.top + px(20), tr.right, tr.top + px(44)}, px(13), soft);
    if (int(shown.size()) > lines && lines > 0) {
        const int h = tr.bottom - tr.top - 2, k = max(px(20), h * lines / int(shown.size())), at = (h - k) * scroll / (int(shown.size()) - lines);
        G::SolidBrush s(argb(mix(panel, ink, 0.35)));
        g.FillRectangle(&s, INT(tr.right - px(5)), INT(tr.top + 1 + at), px(4), k);
    }
    g.ResetClip();
    icon::draw(g, icon::SEARCH, {px(186), px(8), px(208), px(34)}, px(16), soft);
    const RECT se = search_area();
    g.DrawRectangle(&edge, INT(se.left - 1), INT(se.top - 1), INT(se.right - se.left + 1), INT(se.bottom - se.top + 1));

    static const icon::Id ICONS[BUTTONS] = {icon::RENAME, icon::MOVE_TO, icon::COPY_TO, icon::TRASH, icon::IMPORT, icon::EXPORT, icon::UNDO, icon::MORE, icon::HELP, icon::PLUS, icon::RENAME, icon::UNGROUP};
    const bool some = !picked.empty(), gg = group > 0, ok = there && !reading;
    const bool can[BUTTONS] = {ok && some, ok && some, ok && some, ok && some, ok, ok && !shown.empty(), ok && brushbox::can_step_back(), ok, true, ok, ok && gg, ok && gg};
    for (int i = 0; i < BUTTONS; ++i) {
        if (i == HELP) icon::draw(g, ICONS[i], button(i), px(16), hot == i ? ink : soft);
        else icon::tile(g, ICONS[i], name_of(i).c_str(), button(i), window_dpi(self), false, can[i], hot == i);
    }
    const RECT c = client();
    const std::wstring back = there ? brushbox::restoring() : L"";
    const std::wstring wait = !back.empty() ? L"重开 SAI2 后恢复到 " + back : brushbox::waiting() ? std::to_wstring(brushbox::waiting()) + L" 项改动，重开 SAI2 后生效" : L"";
    const std::wstring line = reading ? L"正在读 " + std::to_wstring(read_done) + L" / " + std::to_wstring(read_all) : !said.empty() ? said : some ? L"选中 " + std::to_wstring(picked.size()) + L" 支" : L"共 " + std::to_wstring(shown.size()) + L" 支";
    text(g, line, {px(8), c.bottom - px(32), c.right - px(8), c.bottom - px(8)}, px(12), soft, 0);
    if (said.empty() || !wait.empty()) text(g, wait, {c.right / 2, c.bottom - px(32), c.right - px(8), c.bottom - px(8)}, px(12), ink, 2);
}

void done(int n, const wchar_t* what) { said = n ? what + std::wstring(L" ") + std::to_wstring(n) + L" 项。" : L"没有可以改的。"; list(); }
int ask_group(int b) {       // -2: none chosen
    const auto rows = brushbox::box().order;
    board::Part groups{board::Part::LIST}, more{board::Part::LIST};
    more.items = {{1, icon::PLUS, L"新分组"}};
    for (size_t i = 0; i < rows.size(); ++i) groups.items.push_back({int(10 + i), icon::FOLDER, group_name(rows[i])});
    const int c = board::pick_under(self, button(b), {more, groups});
    return c == 1 ? ALL : c >= 10 ? rows[size_t(c - 10)] : -2;
}
bool ask_name(const wchar_t* title, std::wstring* name) {
    std::vector<form::Field> f{{L"分组名字（最多 15 个字）", *name}};
    if (!form::ask(self, title, &f)) return false;
    *name = f[0].value.substr(0, toolbox::NAME_MOST);
    return !name->empty();
}
void send(bool copy, int to) {
    std::vector<Change> c;
    int n = brushbox::fresh();
    if (to == ALL) { std::wstring name; if (!ask_name(L"新分组", &name)) return; to = n++; c.push_back({Change::GROUP, 0, to, 0, name}); }
    const std::vector<int> t = chosen();
    for (int i : t) c.push_back(copy ? Change{Change::COPY, i, to, n++, L""} : Change{Change::MOVE, i, to, 0, L""});
    brushbox::add(c);
    done(int(t.size()), copy ? L"复制了" : L"移动了");
}
void rename() {
    const std::vector<int> t = chosen();
    std::vector<int> own;
    for (int i : t) if (!brushbox::box().tools.at(i).link) own.push_back(i);
    if (own.empty()) { said = L"SAI2 自带的工具不能改名。"; again(); return; }
    std::vector<form::Field> f{{L"新名字", own.size() == 1 ? brushbox::box().tools.at(own[0]).name : L"{name}"}};
    if (own.size() > 1) { f.push_back({L"编号从几开始", L"1", true, 0, 99999}); f.push_back({L"编号几位数", L"2", true, 1, 5}); f.push_back({L"把这几个字", L"", false, 0, 0, true}); f.push_back({L"换成", L"", false, 0, 0, true}); }
    const auto name = [&](const std::vector<form::Field>& v, size_t i) {
        std::wstring old = brushbox::box().tools.at(own[i]).name;
        if (v.size() > 1 && !v[3].value.empty()) for (size_t at = 0; (at = old.find(v[3].value, at)) != std::wstring::npos; at += v[4].value.size()) old.replace(at, v[3].value.size(), v[4].value);
        return toolbox::renamed(v[0].value, old, v.size() > 1 ? v[1].get() + int(i) : 1, v.size() > 1 ? v[2].get() : 1);
    };
    const bool ok = form::ask(self, own.size() == 1 ? L"笔刷改名" : (L"给 " + std::to_wstring(own.size()) + L" 支笔刷改名").c_str(), &f, [&](const std::vector<form::Field>& v) -> std::wstring {
        if (own.size() == 1) return v[0].value.size() > toolbox::NAME_MOST ? L"SAI2 的名字最多 15 个字，会改成：" + name(v, 0) : std::wstring();
        std::wstring s = L"{name} 是原来的名字，{n} 是编号，最多 15 个字。改完是这样：";
        for (size_t i = 0; i < own.size() && i < 3; ++i) s += L"\n" + brushbox::box().tools.at(own[i]).name + L"  →  " + name(v, i);
        return s;
    });
    if (!ok) return;
    std::vector<Change> c;
    for (size_t i = 0; i < own.size(); ++i) { const std::wstring n = name(f, i); if (!n.empty() && n != brushbox::box().tools.at(own[i]).name) c.push_back({Change::NAME, own[i], 0, 0, n}); }
    done(brushbox::add(c), L"改名");
}
void bring_in(const std::vector<std::wstring>& paths) {
    if (reading || paths.empty() || !there) return;
    reading = true; read_done = 0; read_all = int(paths.size()); said.clear();
    again();
    HWND h = self;
    std::thread([h, paths] {
        auto r = brushbox::read(paths, [h](int n) { PostMessageW(h, PROGRESS, WPARAM(n), 0); });
        if (PostMessageW(h, ARRIVED, 0, LPARAM(r.get()))) r.release();
    }).detach();
}
void arrived(const brushbox::Read& r) {
    reading = false;
    std::wstring wrong;
    HCURSOR old = SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
    const int had = int(brushbox::box().order.size()), n = brushbox::take(r, &wrong);
    SetCursor(old);
    if (n && int(brushbox::box().order.size()) > had) { group = brushbox::box().order[size_t(had)]; SetWindowTextW(search, L""); group_scroll = 1 << 20; }
    picked.clear();
    list();
    said = n ? L"导入了 " + std::to_wstring(n) + L" 支。双重笔刷、颜色抖动这类 SAI2 没有的效果没带过来。" : L"没有导入笔刷。";
    if (!wrong.empty()) form::say(self, TITLE, L"有些文件没导进来：\n\n" + wrong.substr(0, 1500));
}
void press(int i) {
    if (!there || reading) return;
    const bool some = !picked.empty();
    said.clear();
    switch (i) {
    case RENAME: if (some) rename(); break;
    case MOVE: case COPY: if (some) { const int g = ask_group(i); if (g != -2) send(i == COPY, g); } break;
    case REMOVE: {
        if (!some) break;
        std::vector<Change> c;
        for (int t : chosen()) c.push_back({Change::DROP, t, 0, 0, L""});
        if (form::say(self, TITLE, L"删掉选中的 " + std::to_wstring(c.size()) + L" 支笔刷？下次打开 SAI2 时才真的删，那之前可以撤销，之后也能从备份恢复。", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) break;
        done(brushbox::add(c), L"删除了");
        break;
    }
    case IMPORT: {
        std::vector<std::wstring> p;
        if (form::files(self, L"导入笔刷", L"笔刷文件\0*.abr;*.sut;*.sutg;*.brush;*.brushset;*.saibrush\0Photoshop (*.abr)\0*.abr\0Clip Studio (*.sut; *.sutg)\0*.sut;*.sutg\0Procreate (*.brush; *.brushset)\0*.brush;*.brushset\0从这里导出的 (*.saibrush)\0*.saibrush\0\0", &p)) bring_in(p);
        break;
    }
    case EXPORT: {
        const std::vector<int> t = some ? chosen() : shown;
        std::wstring path = some && t.size() == 1 ? brushbox::box().tools.at(t[0]).name : group_name(group);
        for (wchar_t& c : path) if (wcschr(L"\\/:*?\"<>|", c)) c = L' ';
        if (t.empty() || !form::file(self, true, some ? L"导出选中的笔刷" : L"导出这里列出的笔刷", L"SAI2 笔刷包 (*.saibrush)\0*.saibrush\0\0", L"saibrush", &path)) break;
        said = brushbox::write(path, t) ? L"导出好了，笔尖和纹理图片都在里面。" : L"没有导出：文件写不了，或者选中的只有 SAI2 自带的工具。";
        break;
    }
    case BACK: if (brushbox::can_step_back()) { brushbox::step_back(); said = L"撤销了一步。"; list(); } break;
    case NEW_GROUP: { std::wstring n; if (ask_name(L"新分组", &n)) { const int g = brushbox::fresh(); brushbox::add({{Change::GROUP, 0, g, 0, n}}); group = g; group_scroll = 1 << 20; list(); } break; }
    case NAME_GROUP: if (group > 0) { std::wstring n = brushbox::box().groups.at(group).name; if (ask_name(L"分组改名", &n)) { brushbox::add({{Change::GROUP, 0, group, 0, n}}); list(); } } break;
    case NO_GROUP: if (group > 0) {
        if (form::say(self, TITLE, L"解散「" + group_name(group) + L"」？里面的笔刷不会删，会放到「未整理」。", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) break;
        if (!brushbox::add({{Change::UNGROUP, 0, group, 0, L""}})) said = L"至少要留一个分组。";
        list();
    } break;
    case MORE: {
        const auto b = brushbox::backups();
        int c = board::pick_under(self, button(MORE), {{board::Part::LIST, L"", {{1, icon::UNDO, L"撤掉未生效的改动", false, brushbox::waiting() || !brushbox::restoring().empty()}, {3, icon::HISTORY, L"恢复备份", false, !b.empty()}, {2, icon::OPEN, L"备份文件夹"}}}});
        if (c == 3) {
            board::Part old{board::Part::LIST};
            for (size_t k = 0; k < b.size(); ++k) old.items.push_back({int(100 + k), icon::HISTORY, b[k]});
            c = board::pick_under(self, button(MORE), {old});
        }
        if (c == 1) { brushbox::drop_all(); said = L"还没生效的改动都撤掉了。"; picked.clear(); list(); }
        if (c == 2) ShellExecuteW(self, L"open", brushbox::folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (c >= 100 && form::say(self, TITLE, L"下次打开 SAI2 时，所有笔刷和分组都恢复到 " + b[size_t(c - 100)] + L" 的样子？那之后做的改动会没有，现在的样子也会先备份一份。", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) { brushbox::restore(b[size_t(c - 100)]); list(); }
        break;
    }
    }
    again();
}
int row_at(POINT p) { const RECT r = tools_area(); if (!PtInRect(&r, p)) return -1; const int i = scroll + (p.y - r.top - 1) / row_high(); return i < int(shown.size()) ? i : -1; }
int group_at(POINT p) { const RECT r = groups_area(); const auto rows = group_rows(); if (!PtInRect(&r, p)) return -2; const int i = group_scroll + (p.y - r.top - 1) / group_high(); return i < int(rows.size()) ? rows[size_t(i)] : -2; }
void click(int i, bool ctrl, bool shift) {
    const int t = shown[size_t(i)];
    if (shift && last_clicked >= 0 && last_clicked < int(shown.size())) { if (!ctrl) picked.clear(); for (int k = min(i, last_clicked); k <= max(i, last_clicked); ++k) picked.insert(shown[size_t(k)]); }
    else if (ctrl) { if (!picked.erase(t)) picked.insert(t); last_clicked = i; }
    else { picked = {t}; last_clicked = i; }
}
void place_search() { const RECT r = search_area(); SetWindowPos(search, nullptr, r.left + px(4), r.top + px(4), r.right - r.left - px(8), r.bottom - r.top - px(6), SWP_NOZORDER | SWP_NOACTIVATE); }

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const POINT at{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    static HBRUSH back;
    switch (m) {
    case WM_CREATE:
        self = h;
        font = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        search = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, h, HMENU(1), module_, nullptr);
        SendMessageW(search, WM_SETFONT, WPARAM(font), 0);
        reading = pressed = dragging = false; picked.clear(); scroll = group_scroll = 0; last_clicked = -1; tips.clear();
        there = brushbox::open();
        said = brushbox::last_result();
        DragAcceptFiles(h, TRUE);
        place_search();
        list();
        return 0;
    case WM_COMMAND: if (HIWORD(w) == EN_CHANGE) { scroll = 0; said.clear(); list(); } return 0;
    case WM_CTLCOLOREDIT: SetTextColor(HDC(w), RGB(host.look(theme::TEXT) >> 16 & 255, host.look(theme::TEXT) >> 8 & 255, host.look(theme::TEXT) & 255)); { const uint32_t c = host.look(theme::PANEL); const COLORREF r = RGB(c >> 16 & 255, c >> 8 & 255, c & 255); SetBkColor(HDC(w), r); if (back) DeleteObject(back); back = CreateSolidBrush(r); } return LRESULT(back);
    case WM_EXITSIZEMOVE: remember(h, &settings->brushes); store::save_tools(*settings); return 0;
    case WM_GETMINMAXINFO: if (self) reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {px(780), px(420)}; return 0;
    case WM_SIZE: if (search) place_search(); again(); return 0;
    case WM_MOUSEWHEEL: { POINT p = at; ScreenToClient(h, &p); const RECT r = groups_area(); (PtInRect(&r, p) ? group_scroll : scroll) -= GET_WHEEL_DELTA_WPARAM(w) * 3 / WHEEL_DELTA; again(); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); static Buffer b; if (b.size(r.right, r.bottom)) { paint(b); BitBlt(dc, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY); } EndPaint(h, &ps); return 0; }
    case PROGRESS: read_done = int(w); again(); return 0;
    case ARRIVED: { std::unique_ptr<brushbox::Read> r(reinterpret_cast<brushbox::Read*>(l)); arrived(*r); return 0; }
    case WM_DROPFILES: {
        std::vector<std::wstring> p;
        wchar_t f[1024];
        for (UINT i = 0; DragQueryFileW(HDROP(w), i, f, 1024); ++i) p.push_back(f);
        DragFinish(HDROP(w));
        bring_in(p);
        return 0;
    }
    case WM_KEYDOWN:
        if (w == 'A' && GetKeyState(VK_CONTROL) < 0) { picked.insert(shown.begin(), shown.end()); said.clear(); again(); }
        if (w == 'Z' && GetKeyState(VK_CONTROL) < 0) press(BACK);
        if (w == VK_DELETE) press(REMOVE);
        if (w == VK_F2) press(RENAME);
        return 0;
    case WM_LBUTTONDOWN: {
        tip::off();
        SetFocus(h);
        for (int i = 0; i < BUTTONS; ++i) { const RECT r = button(i); if (PtInRect(&r, at)) { press(i); return 0; } }
        if (!there || reading) return 0;
        const int g = group_at(at), i = row_at(at);
        if (g != -2) { group = g; scroll = 0; picked.clear(); last_clicked = -1; said.clear(); list(); }
        if (i >= 0) {
            said.clear();
            // One of several that are chosen: wait, it may be a drag of them all.
            if (!picked.count(shown[size_t(i)]) || w & (MK_CONTROL | MK_SHIFT)) click(i, w & MK_CONTROL, w & MK_SHIFT);
            pressed = true; press_at = at;
            SetCapture(h);
        } else { const RECT r = tools_area(); if (PtInRect(&r, at)) picked.clear(); }
        again();
        return 0;
    }
    case WM_LBUTTONDBLCLK: return 0;
    case WM_MOUSELEAVE: tip::off(); if (hot >= 0) { hot = -1; again(); } return 0;
    case WM_MOUSEMOVE:
        if (!pressed) { const int i = tip::over(h, at, BUTTONS, button, name_of); if (i != hot) { hot = i; again(); } }
        if (pressed && !dragging && !picked.empty() && (abs(at.x - press_at.x) > px(5) || abs(at.y - press_at.y) > px(5))) { dragging = true; SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_SIZEALL))); }
        if (dragging) { const int g = group_at(at); if (g != drop_on) { drop_on = g; again(); } }
        return 0;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED: {
        if (!pressed) return 0;
        const bool was = dragging, up = m == WM_LBUTTONUP;
        const int to = drop_on, i = row_at(at);
        pressed = dragging = false; drop_on = -2;
        if (up) ReleaseCapture();
        if (up && was && to >= 0) send(false, to);
        else if (up && !was && i >= 0 && !(w & (MK_CONTROL | MK_SHIFT))) click(i, false, false);
        again();
        return 0;
    }
    case WM_CLOSE: if (!IsWindowEnabled(h)) return 0; remember(h, &settings->brushes); store::save_tools(*settings); DestroyWindow(h); back_to_sai(); return 0;
    case WM_DESTROY: DeleteObject(font); if (back) DeleteObject(back); back = nullptr; tips.clear(); self = search = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

void toggle() { if (self) SendMessageW(self, WM_CLOSE, 0, 0); else make_window(CLASS, TITLE, proc, settings->brushes, 860, 620); }
bool open() { return self != nullptr; }
void look_changed() { if (self) { dress(self); InvalidateRect(search, nullptr, TRUE); again(); } }
void close() { if (self) DestroyWindow(self); UnregisterClassW(CLASS, module_); }
}  // namespace brushes_ui
