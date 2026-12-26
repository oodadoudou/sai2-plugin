#include "brushbox.h"
#include <windows.h>
#include <objidl.h>
#include <shlobj.h>
#include <algorithm>
#include <map>
#include <set>
using std::max;
using std::min;
#include <gdiplus.h>
#include "store.h"

namespace brushbox {
namespace {
using namespace toolbox;
Box now;
std::vector<Change> list;
std::vector<size_t> steps;          // how long the list was before each
std::wstring settings;

std::wstring base() { static const std::wstring f = [] { const std::wstring s = store::folder(); if (s.empty()) return s; CreateDirectoryW((s + L"\\brushes").c_str(), nullptr); return s + L"\\brushes"; }(); return f; }
std::wstring incoming() { return base() + L"\\incoming"; }
bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
void empty_incoming(const std::set<std::wstring>& keep) {       // only what this put there: "n1.saitdat", "brshape\x.bmp"
    for (const auto& f : files(incoming() + L"\\n*.saitdat")) if (!keep.count(f)) DeleteFileW((incoming() + L"\\" + f).c_str());
    for (const wchar_t* k : PICTURE_FOLDERS) for (const auto& f : files(incoming() + L"\\" + last_part(k) + L"\\*")) if (!keep.count(std::wstring(last_part(k)) + L"\\" + f.substr(0, f.rfind(L'.')))) DeleteFileW((incoming() + L"\\" + last_part(k) + L"\\" + f).c_str());
}
void tidy() {
    std::set<std::wstring> keep;
    for (const Change& c : list) if (c.kind == Change::ADD) {
        std::string t;
        keep.insert(c.text);
        if (read_file(incoming() + L"\\" + c.text, &t)) for (const Picture& p : pictures(t)) keep.insert(std::wstring(last_part(p.folder)) + L"\\" + p.name);
    }
    empty_incoming(keep);
}
void keep_list() {
    const std::wstring f = base() + L"\\pending.txt";
    if (list.empty()) DeleteFileW(f.c_str()); else { write_file(f, changes_text(list, settings)); DeleteFileW((base() + L"\\restore.txt").c_str()); }
}
std::wstring time_name() { SYSTEMTIME t; GetLocalTime(&t); wchar_t b[60]; swprintf(b, 60, L"%04d-%02d-%02d %02d.%02d.%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); return b; }
std::wstring file_name(const std::wstring& s) {
    std::wstring r;
    for (wchar_t c : s) r += c < 32 || wcschr(L"\\/:*?\"<>|", c) ? L' ' : c;
    r = r.substr(0, 40);
    while (!r.empty() && (r.back() == L' ' || r.back() == L'.')) r.pop_back();
    while (!r.empty() && r[0] == L' ') r.erase(0, 1);
    return r.empty() ? L"笔刷" : r;
}
// Puts a picture into the incoming folder under a name nothing else has. The same picture twice is kept once.
std::wstring place(const wchar_t* where, const std::wstring& name, const std::string& bmp, const std::string& ini) {
    CreateDirectoryW(incoming().c_str(), nullptr);
    const std::wstring to = incoming() + L"\\" + last_part(where), there = settings + L"\\" + where;
    CreateDirectoryW(to.c_str(), nullptr);
    std::string old;
    for (int k = 1;; ++k) {
        const std::wstring n = k == 1 ? name : name + L" " + std::to_wstring(k);
        const std::wstring a = there + L"\\" + n + L".bmp", b = to + L"\\" + n + L".bmp";
        if (exists(a)) { if (read_file(a, &old) && old == bmp) return n; continue; }
        if (exists(b)) { if (read_file(b, &old) && old == bmp) return n; continue; }
        if (!write_file(b, bmp)) return L"";
        if (!ini.empty()) write_file(to + L"\\" + n + L".ini", ini);
        return n;
    }
}
bool png(const std::string& s, brushes::Picture* p) {
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, s.size());
    if (!g) return false;
    memcpy(GlobalLock(g), s.data(), s.size());
    GlobalUnlock(g);
    IStream* st = nullptr;
    if (FAILED(CreateStreamOnHGlobal(g, TRUE, &st))) { GlobalFree(g); return false; }
    bool ok = false;
    {
        Gdiplus::Bitmap b(st);
        const int w = int(b.GetWidth()), h = int(b.GetHeight());
        if (b.GetLastStatus() == Gdiplus::Ok && w > 0 && h > 0 && w <= 8192 && h <= 8192) {
            p->w = w; p->h = h;
            p->argb.assign(size_t(w) * size_t(h), 0);
            Gdiplus::BitmapData d;
            d.Width = UINT(w); d.Height = UINT(h); d.Stride = w * 4; d.PixelFormat = PixelFormat32bppARGB; d.Scan0 = p->argb.data();
            Gdiplus::Rect r(0, 0, w, h);
            if (b.LockBits(&r, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeUserInputBuf, PixelFormat32bppARGB, &d) == Gdiplus::Ok) { b.UnlockBits(&d); ok = true; }
        }
    }
    st->Release();
    return ok;
}
std::wstring stem(const std::wstring& path) { const size_t a = path.find_last_of(L"\\/") + 1; return path.substr(a, path.rfind(L'.') - a); }
int group_named(const std::wstring& name, std::vector<Change>* c) {      // there already, or a new one
    for (const Change& i : *c) if (i.kind == Change::GROUP && i.text == name) return i.group;
    for (auto& g : now.groups) if (g.first && g.second.name == name) return g.first;
    const int g = fresh() + int(c->size());
    c->push_back({Change::GROUP, 0, g, 0, name});
    return g;
}
}  // namespace

void at_start(bool only_mark) {
    // A second SAI2 only hands its file to the first one and ends: nothing may be written under the first one's feet.
    static const HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\Sai2PluginBrushes");
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS || base().empty() || only_mark) return;
    const std::wstring going = base() + L"\\going.txt", back = base() + L"\\restore.txt", pending = base() + L"\\pending.txt", result = base() + L"\\result.txt", backup = base() + L"\\backup";
    std::string t;
    const bool has_back = exists(back), has_changes = exists(pending), cut_off = exists(going);
    if (!has_back && !has_changes && !cut_off) return;
    CreateDirectoryW(backup.c_str(), nullptr);
    std::wstring to;
    std::vector<Change> c;
    if (cut_off && read_file(going, &t)) {
        read_file(pending, &t) && parse(t, &c, &to);
        std::string from;
        read_file(going, &from);
        const bool ok = !to.empty() && toolbox::restore(wide(from), to);
        store::log(L"笔刷：上次没写完，恢复到写之前%ls", ok ? L"" : L"，没成功");
        if (!ok) return;
        DeleteFileW(going.c_str());
    }
    if (has_back && read_file(back, &t)) {                      // two lines: the copy, SAI2's folder
        const size_t line = t.find('\n');
        const std::wstring from = wide(t.substr(0, line)), where = line == std::string::npos ? L"" : wide(t.substr(line + 1));
        const bool ok = !where.empty() && copy_folder(where + L"\\custool\\nrm", backup + L"\\" + time_name(), false) && toolbox::restore(from, where);
        write_file(result, utf8(ok ? L"笔刷已经恢复到备份的样子。" : L"恢复备份没有成功。"));
        store::log(L"笔刷：恢复备份%ls", ok ? L"" : L"没成功");
        DeleteFileW(back.c_str());
        return;
    }
    if (has_changes && read_file(pending, &t) && parse(t, &c, &to)) {
        const int n = carry_out(c, to, incoming(), backup + L"\\" + time_name(), going);
        store::log(L"笔刷：%d 项改动，做好 %d 项", int(c.size()), n);
        if (n < 0) { write_file(result, utf8(L"上次的改动没写成功，笔刷还是原来的样子。下次打开 SAI2 会再试。")); return; }
        write_file(result, utf8(L"上次攒的 " + std::to_wstring(c.size()) + L" 项改动已经生效" + (n < int(c.size()) ? L"，其中 " + std::to_wstring(int(c.size()) - n) + L" 项因为笔刷已经不在了，没有做。" : L"。")));
        DeleteFileW(pending.c_str());
        empty_incoming({});
    } else if (has_changes) MoveFileExW(pending.c_str(), (pending + L".broken").c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::unique_ptr<Read> read(const std::vector<std::wstring>& paths, std::function<void(int)> done) {
    std::unique_ptr<Read> r(new Read);
    int n = 0;
    for (const auto& p : paths) {
        Read::One o;
        o.title = stem(p);
        const size_t dot = p.rfind(L'.');
        const std::wstring kind = dot == std::wstring::npos ? L"" : p.substr(dot);
        const auto is = [&](const wchar_t* k) { return !_wcsicmp(kind.c_str(), k); };
        std::string f;
        const wchar_t* wrong = nullptr;
        if (is(L".sut") || is(L".sutg")) wrong = brushes::from_csp(p, png, &o.brushes);
        else if (!read_file(p, &f)) wrong = L"文件打不开";
        else if (is(L".abr")) wrong = brushes::from_abr(f, &o.brushes);
        else if (is(L".brush") || is(L".brushset")) wrong = brushes::from_procreate(f, o.title, png, &o.brushes);
        else if (is(L".saibrush")) { if (!pack::read(f, &o.own) || o.own.empty() || o.own[0].name != "list.txt" || o.own[0].data.compare(0, 15, "SAI2-BRUSHES 1\n")) { o.own.clear(); wrong = L"文件不完整"; } }
        else wrong = L"不认识这种文件";
        if (wrong) o.wrong = wrong;
        r->files.push_back(std::move(o));
        if (done) done(++n);
    }
    return r;
}

bool open() {
    settings.clear(); list.clear(); steps.clear();
    wchar_t* p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p))) settings = std::wstring(p) + L"\\SYSTEMAX Software Development\\SAIv2\\settings";
    CoTaskMemFree(p);
    if (settings.empty() || base().empty() || !now.load(settings + L"\\custool\\nrm")) { settings.clear(); return false; }
    std::string t;
    std::wstring to;
    if (toolbox::read_file(base() + L"\\pending.txt", &t) && parse(t, &list, &to)) for (const Change& c : list) now.run(c, incoming());
    else list.clear();
    const auto old = backups();         // the last ten stay
    for (size_t i = 10; i < old.size(); ++i) {
        const std::wstring d = base() + L"\\backup\\" + old[i];
        for (const auto& f : files(d + L"\\*")) DeleteFileW((d + L"\\" + f).c_str());
        RemoveDirectoryW(d.c_str());
    }
    return true;
}
const Box& box() { return now; }
size_t waiting() { return list.size(); }
bool can_step_back() { return !steps.empty(); }
static void again() {
    now.load(settings + L"\\custool\\nrm");
    for (const Change& c : list) now.run(c, incoming());
    keep_list();
    tidy();
}
void step_back() { if (steps.empty()) return; list.resize(steps.back()); steps.pop_back(); again(); }
void drop_all() { list.clear(); steps.clear(); DeleteFileW((base() + L"\\restore.txt").c_str()); again(); }
int fresh() { int n = NEW; for (const Change& c : list) n = max(n, max(c.fresh, c.kind == Change::GROUP ? c.group : 0) + 1); return n; }
int add(const std::vector<Change>& c) {
    const size_t before = list.size();
    for (const Change& i : c) if (now.run(i, incoming())) list.push_back(i);
    if (list.size() == before) return 0;
    steps.push_back(before);
    keep_list();
    return int(list.size() - before);
}

int take(const Read& r, std::wstring* said) {
    std::vector<Change> c;
    int came = 0;
    const int first = fresh();
    const auto put = [&](const std::string& tool, int group) {
        const int n = first + int(c.size());
        CreateDirectoryW(incoming().c_str(), nullptr);
        std::wstring f;
        for (int k = n - NEW;; ++k) { f = L"n" + std::to_wstring(k) + L".saitdat"; if (!exists(incoming() + L"\\" + f)) break; }
        if (!write_file(incoming() + L"\\" + f, tool)) return;
        c.push_back({Change::ADD, 0, group, n, f});
        ++came;
    };
    for (const Read::One& o : r.files) {
        if (!o.wrong.empty()) { *said += o.title + L"：" + o.wrong + L"\n"; continue; }
        for (const brushes::Brush& b : o.brushes) {
            const std::wstring name = file_name(b.name.empty() ? o.title : b.name);
            std::wstring tip, paper;
            if (!b.tip.empty()) tip = place(L"brushfom\\brshape", name, brushes::bmp(brushes::fit(b.tip, true)), "");
            if (!b.paper.empty()) paper = place(L"brushtex", name, brushes::bmp(brushes::fit(b.paper, false)), "");
            brushes::Brush n = b;
            if (n.name.empty()) n.name = o.title;
            put(brushes::tool(n, utf8(tip), utf8(paper)), group_named((b.group.empty() ? o.title : b.group).substr(0, NAME_MOST), &c));
        }
        if (o.own.empty()) continue;
        std::map<std::string, const std::string*> by;
        for (const auto& e : o.own) by[e.name] = &e.data;
        const std::string& l = o.own[0].data;
        for (size_t at = 15, end; (end = l.find('\n', at)) != std::string::npos; at = end + 1) {
            const std::string line = l.substr(at, end - at);
            const size_t tab = line.find('\t');
            const auto t = by.find(line.substr(0, tab));
            if (tab == std::string::npos || t == by.end() || value(*t->second, "tidstr").empty()) continue;
            std::string tool = *t->second;
            set_value(&tool, "vkc", 'I', "0");          // its shortcut may be somebody else's here
            for (const Picture& p : pictures(tool)) {
                const std::string where = utf8(last_part(p.folder)) + "/" + utf8(p.name);
                const auto bmp = by.find(where + ".bmp"), ini = by.find(where + ".ini");
                if (bmp != by.end() && p.name == file_name(p.name)) set_value(&tool, p.key, 'U', utf8(place(p.folder, p.name, *bmp->second, ini == by.end() ? "" : *ini->second)));
            }
            const std::wstring g = wide(line.substr(tab + 1));
            put(tool, g.empty() ? 0 : group_named(g.substr(0, NAME_MOST), &c));
        }
    }
    if (!came) return 0;
    add(c);
    return came;
}

bool write(const std::wstring& path, const std::vector<int>& tools) {
    std::vector<pack::Entry> all{{"list.txt", "SAI2-BRUSHES 1\n"}};
    std::set<std::string> in;
    int n = 0;
    for (int id : tools) {
        const auto t = now.tools.find(id);
        if (t == now.tools.end() || t->second.link) continue;
        const std::string name = "tools/" + std::to_string(++n) + ".saitdat";
        const auto g = now.groups.find(now.group_of(id));
        std::string group = g == now.groups.end() ? "" : utf8(g->second.name);
        for (char& c : group) if (c == '\t' || c == '\n') c = ' ';
        all[0].data += name + "\t" + group + "\n";
        all.push_back({name, t->second.text});
        for (const Picture& p : pictures(t->second.text)) for (const wchar_t* e : {L".bmp", L".ini"}) {
            const std::string to = utf8(last_part(p.folder)) + "/" + utf8(p.name) + utf8(e);
            std::string f;
            if (in.insert(to).second && (read_file(settings + L"\\" + p.folder + L"\\" + p.name + e, &f) || read_file(incoming() + L"\\" + last_part(p.folder) + L"\\" + p.name + e, &f))) all.push_back({to, f});
        }
    }
    return n && write_file(path, pack::write(all));
}
brushes::Gray tip(const std::string& tool) {
    brushes::Gray g;
    std::string f;
    for (const Picture& p : pictures(tool)) if (!strcmp(p.key, "fomnam") && (read_file(settings + L"\\" + p.folder + L"\\" + p.name + L".bmp", &f) || read_file(incoming() + L"\\" + last_part(p.folder) + L"\\" + p.name + L".bmp", &f)) && !brushes::read_bmp(f, &g)) g = {};
    return g;
}

std::vector<std::wstring> backups() {
    std::vector<std::wstring> r;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((base() + L"\\backup\\2*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return r;
    do if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) r.push_back(d.cFileName); while (FindNextFileW(h, &d));
    FindClose(h);
    std::sort(r.rbegin(), r.rend());
    return r;
}
void restore(const std::wstring& b) { drop_all(); write_file(base() + L"\\restore.txt", utf8(base() + L"\\backup\\" + b + L"\n" + settings)); }
std::wstring restoring() { std::string t; if (!read_file(base() + L"\\restore.txt", &t)) return L""; const std::wstring w = wide(t.substr(0, t.find('\n'))); return w.substr(w.rfind(L'\\') + 1); }
std::wstring folder() { return base(); }
std::wstring last_result() { std::string t; const std::wstring f = base() + L"\\result.txt"; if (!read_file(f, &t)) return L""; DeleteFileW(f.c_str()); return wide(t); }
}  // namespace brushbox
