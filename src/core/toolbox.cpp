#include "toolbox.h"
#include <windows.h>
#include <stdio.h>
#include <wctype.h>
#include <algorithm>
#include <set>

namespace toolbox {
std::wstring wide(const std::string& s) { const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0); std::wstring w(size_t(n), 0); if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n); return w; }
std::string utf8(const std::wstring& s) { const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr); std::string w(size_t(n), 0); if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n, nullptr, nullptr); return w; }

bool read_file(const std::wstring& path, std::string* text) {
    text->clear();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n;
    bool ok = GetFileSizeEx(f, &n) && n.QuadPart <= (1 << 29);
    if (ok) { text->resize(size_t(n.QuadPart)); DWORD got = 0; ok = !n.QuadPart || (ReadFile(f, &(*text)[0], DWORD(n.QuadPart), &got, nullptr) && got == n.QuadPart); }
    CloseHandle(f);
    return ok;
}
bool write_file(const std::wstring& path, const std::string& text) {
    const std::wstring part = path + L".part";
    HANDLE f = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD got = 0;
    const bool ok = WriteFile(f, text.data(), DWORD(text.size()), &got, nullptr) && got == text.size();
    CloseHandle(f);
    if (ok && MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(part.c_str());
    return false;
}
std::vector<std::wstring> files(const std::wstring& pattern) {
    std::vector<std::wstring> r;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pattern.c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return r;
    do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) r.push_back(d.cFileName); while (FindNextFileW(h, &d));
    FindClose(h);
    return r;
}
namespace {
bool number(const std::wstring& name, const wchar_t* before, const wchar_t* after, int* n) {        // "_12.saitgrp"
    const size_t b = wcslen(before), a = wcslen(after);
    if (name.size() <= a + b || name.size() > a + b + 8 || name.compare(0, b, before) || _wcsicmp(name.c_str() + name.size() - a, after)) return false;
    *n = 0;
    for (size_t i = b; i < name.size() - a; ++i) { if (name[i] < L'0' || name[i] > L'9') return false; *n = *n * 10 + name[i] - L'0'; }
    return true;
}
// The part between the first and the second line that is only a dot: "0=16".
std::vector<std::pair<int, int>> places(const std::string& t) {
    std::vector<std::pair<int, int>> r;
    size_t at = t.compare(0, 2, ".\n") ? t.find("\n.\n") : 0;
    if (at == std::string::npos) return r;
    at += at ? 3 : 2;
    while (at < t.size() && t[at] != '.') {
        int a, b;
        if (sscanf(t.c_str() + at, "%d=%d", &a, &b) == 2) r.push_back({a, b});
        at = t.find('\n', at);
        if (at == std::string::npos) break;
        ++at;
    }
    return r;
}
std::string with_places(const std::string& t, const std::vector<std::pair<int, int>>& p) {
    size_t at = t.compare(0, 2, ".\n") ? t.find("\n.\n") : 0;
    std::string r = at == std::string::npos ? t : t.substr(0, at + (at ? 1 : 0));
    r += ".\n";
    for (auto& i : p) r += std::to_string(i.first) + "=" + std::to_string(i.second) + "\n";
    return r + ".\n--EOF--\n";
}
void describe(Tool* t) {
    static const struct { const char* id; const wchar_t* name; } KINDS[] = {{"brush", L"画笔"}, {"scatter", L"散布"}, {"water", L"水彩笔"}, {"pencil", L"铅笔"}, {"eraser", L"橡皮擦"}, {"airbrush", L"喷枪"}, {"marker", L"马克笔"}, {"effpen", L"特效笔"}, {"dotpen", L"像素画钢笔"}, {"blur", L"模糊"}, {"smudge", L"涂抹"}, {"gradation", L"渐变"}, {"bucket", L"油漆桶"}, {"selpen", L"选区笔"}, {"selers", L"选区擦"}, {"binpen", L"二值笔"}, {"biners", L"二值橡皮擦"}, {"bselpen", L"二值选区笔"}, {"bselers", L"二值选区擦"}};
    t->name = wide(value(t->text, "name"));
    t->line2 = wide(value(t->text, "addt"));
    const std::string k = value(t->text, "tidstr");
    t->kind = wide(k);
    for (auto& i : KINDS) if (k == i.id) t->kind = i.name;
    if (t->link) { t->kind = L"自带工具"; t->name = L"（自带工具）"; }
}
// SAI2 brings back from bak what is missing in the folder itself, so both go.
bool gone(const std::wstring& dir, const std::wstring& f) {
    bool ok = true;
    for (const std::wstring& p : {dir + L"\\" + f, dir + L"\\bak\\" + f}) ok &= DeleteFileW(p.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    return ok;
}
const char NEW_GROUP[] = "vsbpos=I:0\nname=U:\nvkc=I:0\ncsrbid0=I:0\ncsrbid1=I:0\ncsrbid2=I:0\nprvbid0=I:0\nprvbid1=I:0\nprvbid2=I:0\n.\n.\n--EOF--\n";
}  // namespace

std::string value(const std::string& t, const char* key) {
    const std::string k = std::string(key) + "=";
    for (size_t at = 0; at < t.size();) {
        const size_t end = std::min(t.find('\n', at), t.size());
        if (!t.compare(at, k.size(), k) && at + k.size() + 2 <= end) return t.substr(at + k.size() + 2, end - at - k.size() - 2);
        at = end + 1;
    }
    return "";
}
void set_value(std::string* t, const char* key, char type, const std::string& v) {
    const std::string k = std::string(key) + "=", line = k + type + ":" + v;
    for (size_t at = 0; at < t->size();) {
        const size_t end = std::min(t->find('\n', at), t->size());
        if (!t->compare(at, k.size(), k)) { t->replace(at, end - at, line); return; }
        at = end + 1;
    }
    t->insert(0, line + "\n");
}
void two_lines(const std::wstring& name, std::wstring* first, std::wstring* second) {
    second->clear();
    *first = name;
    if (name.size() <= NAME_MOST) return;
    size_t cut = NAME_MOST, from = NAME_MOST;
    for (size_t i = NAME_MOST; i >= 4; --i) if (wcschr(L" ·|｜-_—[(（【", name[i])) { cut = from = i; break; }
    if (cut < name.size() && wcschr(L" ·|｜-_—", name[from])) ++from;
    if (cut == NAME_MOST && from == NAME_MOST && name[cut] >= 0xdc00 && name[cut] < 0xe000) from = --cut;     // not between two halves of one sign
    *first = name.substr(0, cut);
    *second = name.substr(from, NAME_MOST);
    while (!first->empty() && first->back() == L' ') first->pop_back();
}
std::wstring renamed(const std::wstring& pattern, const std::wstring& old, int number, int digits) {
    const auto make = [&](const std::wstring& name) {
        std::wstring r;
        for (size_t i = 0; i < pattern.size();) {
            if (!pattern.compare(i, 6, L"{name}")) { r += name; i += 6; }
            else if (!pattern.compare(i, 3, L"{n}")) { wchar_t b[20]; swprintf(b, 20, L"%0*d", std::max(1, std::min(9, digits)), number); r += b; i += 3; }
            else { if (pattern[i] >= 32) r += pattern[i]; ++i; }
        }
        return r;
    };
    std::wstring name = old, r = make(name);
    while (r.size() > NAME_MOST && !name.empty()) { name.pop_back(); r = make(name); }         // the number stays
    return r.substr(0, NAME_MOST);
}

static const char* const KIND[] = {"NAME", "MOVE", "COPY", "DROP", "ADD", "GROUP", "UNGROUP"};
std::string changes_text(const std::vector<Change>& c, const std::wstring& target) {
    std::string s = "SAI2-BRUSH-CHANGES 1\n" + utf8(target) + "\n";
    for (const Change& i : c) s += std::string(KIND[i.kind]) + "\t" + std::to_string(i.tool) + "\t" + std::to_string(i.group) + "\t" + std::to_string(i.fresh) + "\t" + utf8(i.text) + "\n";
    return s + "END\n";
}
bool parse(const std::string& t, std::vector<Change>* c, std::wstring* target) {
    c->clear();
    size_t at = t.find('\n');
    if (at == std::string::npos || t.compare(0, at, "SAI2-BRUSH-CHANGES 1")) return false;
    size_t end = t.find('\n', ++at);
    if (end == std::string::npos) return false;
    *target = wide(t.substr(at, end - at));
    for (at = end + 1; (end = t.find('\n', at)) != std::string::npos; at = end + 1) {
        const std::string l = t.substr(at, end - at);
        if (l == "END") return true;
        std::vector<std::string> p;
        for (size_t a = 0; p.size() < 4;) { const size_t b = l.find('\t', a); if (b == std::string::npos) return false; p.push_back(l.substr(a, b - a)); a = b + 1; if (p.size() == 4) p.push_back(l.substr(a)); }
        Change x{};
        int k = 0;
        while (k < 7 && p[0] != KIND[k]) ++k;
        if (k == 7) return false;
        x.kind = Change::Kind(k); x.tool = atoi(p[1].c_str()); x.group = atoi(p[2].c_str()); x.fresh = atoi(p[3].c_str()); x.text = wide(p[4]);
        c->push_back(x);
    }
    return false;           // cut off
}

bool Box::load(const std::wstring& dir) {
    *this = Box();
    int n;
    if (!read_file(dir + L"\\_0.saitset", &set)) return false;
    was_[L"_0.saitset"] = set;
    const auto get = [&](const std::wstring& f) { std::string t; if (!read_file(dir + L"\\" + f, &t)) return t; was_[f] = t; return t; };
    for (const auto& f : files(dir + L"\\*.saitdat")) if (number(f, L"", L".saitdat", &n)) { Tool t; t.text = get(f); describe(&t); tools[n] = t; }
    for (const auto& f : files(dir + L"\\*.saitlnk")) if (number(f, L"", L".saitlnk", &n)) { Tool t; t.text = get(f); t.link = true; describe(&t); tools[n] = t; }
    for (const auto& f : files(dir + L"\\_*.saitgrp")) if (number(f, L"_", L".saitgrp", &n)) { Group g; g.text = get(f); g.name = wide(value(g.text, "name")); g.places = places(g.text); groups[n] = g; }
    if (!groups.count(0)) { groups[0].text = NEW_GROUP; }
    for (auto& p : places(set)) if (groups.count(p.second) && p.second) order.push_back(p.second);
    for (auto& g : groups) if (g.first && std::find(order.begin(), order.end(), g.first) == order.end()) order.push_back(g.first);
    return true;
}
int Box::group_of(int tool) const { for (auto& g : groups) for (auto& p : g.second.places) if (p.second == tool) return g.first; return -1; }

bool Box::run(const Change& c, const std::wstring& incoming) {
    const auto put = [&](int tool, int group) {
        auto g = groups.find(group);
        if (g == groups.end()) g = groups.find(0);
        int last = -1;
        for (auto& p : g->second.places) last = std::max(last, p.first);
        g->second.places.push_back({last + 1, tool});
    };
    const auto out = [&](int tool) { for (auto& g : groups) { auto& p = g.second.places; p.erase(std::remove_if(p.begin(), p.end(), [&](const std::pair<int, int>& i) { return i.second == tool; }), p.end()); } };
    const auto t = tools.find(c.tool);
    switch (c.kind) {
    case Change::NAME: if (t == tools.end() || t->second.link) return false; set_value(&t->second.text, "name", 'U', utf8(c.text)); describe(&t->second); return true;
    case Change::MOVE: if (t == tools.end()) return false; if (group_of(c.tool) == c.group) return true; out(c.tool); put(c.tool, c.group); return true;
    case Change::COPY: if (t == tools.end()) return false; tools[c.fresh] = Tool(t->second); set_value(&tools[c.fresh].text, "vkc", 'I', "0"); put(c.fresh, c.group); return true;       // a key belongs to one
    case Change::DROP: if (t == tools.end()) return false; out(c.tool); tools.erase(t); return true;
    case Change::ADD: { Tool n; if (!read_file(incoming + L"\\" + c.text, &n.text) || value(n.text, "tidstr").empty()) return false; describe(&n); tools[c.fresh] = n; put(c.fresh, c.group); return true; }
    case Change::GROUP: {
        auto g = groups.find(c.group);
        if (g == groups.end()) { if (c.group < NEW) return false; groups[c.group].text = NEW_GROUP; g = groups.find(c.group); order.push_back(c.group); }
        set_value(&g->second.text, "name", 'U', utf8(c.text));
        g->second.name = c.text;
        return true;
    }
    case Change::UNGROUP: {
        const auto g = groups.find(c.group);
        if (g == groups.end() || !c.group || order.size() < 2) return false;        // SAI2 always shows one
        const auto had = g->second.places;
        groups.erase(g);
        order.erase(std::remove(order.begin(), order.end(), c.group), order.end());
        for (auto& p : had) put(p.second, 0);
        return true;
    }
    }
    return false;
}

bool Box::save(const std::wstring& dir) {
    // Numbers for what is new: above all there are, also above those of files this does not know.
    int tool = 0, group = 0, n;
    std::vector<std::wstring> all = files(dir + L"\\*.*"), kept = files(dir + L"\\bak\\*.*");
    all.insert(all.end(), kept.begin(), kept.end());
    for (const auto& f : all) { if (number(f, L"", L".saitdat", &n) || number(f, L"", L".saitlnk", &n)) tool = std::max(tool, n); if (number(f, L"_", L".saitgrp", &n)) group = std::max(group, n); }
    std::map<int, int> tn, gn;
    for (auto& t : tools) if (t.first >= NEW) tn[t.first] = ++tool;
    for (auto& g : groups) if (g.first >= NEW) gn[g.first] = ++group;
    for (auto& i : tn) { tools[i.second] = tools[i.first]; tools.erase(i.first); }
    for (auto& i : gn) { groups[i.second] = groups[i.first]; groups.erase(i.first); for (int& o : order) if (o == i.first) o = i.second; }
    for (auto& g : groups) for (auto& p : g.second.places) { const auto i = tn.find(p.second); if (i != tn.end()) p.second = i->second; }

    std::map<std::wstring, std::string> now;
    for (auto& t : tools) now[std::to_wstring(t.first) + (t.second.link ? L".saitlnk" : L".saitdat")] = t.second.text;
    for (auto& g : groups) {
        std::string& f = now[L"_" + std::to_wstring(g.first) + L".saitgrp"];
        f = g.second.places == places(g.second.text) ? g.second.text : with_places(g.second.text, g.second.places);
        // The brush in hand of a group must be one of it, or the first is.
        for (const char* k : {"csrbid0", "prvbid0"}) {
            const uint32_t id = uint32_t(atoi(value(f, k).c_str()));
            if (id >> 28 != 9) continue;
            bool there = false;
            for (auto& p : g.second.places) there |= uint32_t(p.second) == (id & 0xfffffff);
            if (!there) set_value(&f, k, 'I', "0");
        }
    }
    std::vector<std::pair<int, int>> o;
    for (size_t i = 0; i < order.size(); ++i) o.push_back({int(i), order[i]});
    std::string s = set;
    std::vector<std::pair<int, int>> had = places(set);
    if (o != had) s = with_places(set, o);
    for (const char* k : {"curgid", "prvgid", "newgid"}) if (const int g = atoi(value(s, k).c_str())) if (!groups.count(g)) set_value(&s, k, 'I', std::to_string(order.empty() ? 0 : order[0]));
    now[L"_0.saitset"] = s;
    // First what is new, then the groups, last what goes: a crash in between leaves nothing pointing nowhere.
    for (int pass = 0; pass < 2; ++pass) for (auto& f : now) {
        const bool is_tool = f.first[0] != L'_';
        const auto w = was_.find(f.first);
        if (is_tool == !pass && (w == was_.end() || w->second != f.second) && !write_file(dir + L"\\" + f.first, f.second)) return false;
    }
    for (auto& f : was_) if (!now.count(f.first)) if (!gone(dir, f.first)) return false;
    was_ = now;
    return true;
}

bool copy_folder(const std::wstring& from, const std::wstring& to, bool replace) {
    if (!CreateDirectoryW(to.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    for (const auto& f : files(from + L"\\*")) if (!CopyFileW((from + L"\\" + f).c_str(), (to + L"\\" + f).c_str(), !replace) && (replace || GetLastError() != ERROR_FILE_EXISTS)) return false;
    return true;
}
const wchar_t* const PICTURE_FOLDERS[6] = {L"brushfom\\blotmap", L"brushfom\\bristle", L"brushfom\\brshape", L"scatter", L"papertex", L"brushtex"};
const wchar_t* last_part(const wchar_t* f) { const wchar_t* p = wcsrchr(f, L'\\'); return p ? p + 1 : f; }
std::vector<Picture> pictures(const std::string& t) {
    std::vector<Picture> r;
    const int tip = atoi(value(t, "fomcat").c_str()), paper = atoi(value(t, "texcat").c_str());
    const std::wstring a = wide(value(t, "fomnam")), b = wide(value(t, "texnam"));
    if (tip >= 1 && tip <= 4 && !a.empty()) r.push_back({PICTURE_FOLDERS[tip - 1], a, "fomnam"});
    if (paper >= 1 && paper <= 2 && !b.empty()) r.push_back({PICTURE_FOLDERS[3 + paper], b, "texnam"});
    return r;
}
bool restore(const std::wstring& backup, const std::wstring& settings) {
    const std::wstring dir = settings + L"\\custool\\nrm";
    std::set<std::wstring> had;
    for (const auto& f : files(backup + L"\\*")) had.insert(f);
    if (!had.count(L"_0.saitset")) return false;        // not a copy of the brushes
    bool ok = true;
    std::string now, then;
    for (const auto& f : had) {         // only what differs, so that a file somebody holds open does no harm
        if (!read_file(backup + L"\\" + f, &then)) ok = false;
        else if (!read_file(dir + L"\\" + f, &now) || now != then) ok &= write_file(dir + L"\\" + f, then);
    }
    for (const auto& f : files(dir + L"\\*.sait*")) if (!had.count(f)) ok &= gone(dir, f);
    return ok;
}
int carry_out(const std::vector<Change>& c, const std::wstring& settings, const std::wstring& incoming, const std::wstring& backup, const std::wstring& going) {
    const std::wstring dir = settings + L"\\custool\\nrm";
    Box b;
    if (!b.load(dir) || !copy_folder(dir, backup, false) || !write_file(going, utf8(backup))) return -1;
    // The pictures first; they only add to what is there.
    bool ok = true;
    for (const wchar_t* k : PICTURE_FOLDERS) {
        const std::wstring from = incoming + L"\\" + last_part(k);
        if (GetFileAttributesW(from.c_str()) != INVALID_FILE_ATTRIBUTES) ok &= copy_folder(from, settings + L"\\" + k, false);
    }
    int done = 0;
    for (const Change& i : c) done += b.run(i, incoming);
    ok = ok && b.save(dir);
    if (!ok && !restore(backup, settings)) return -1;           // going stays: tried again next time
    DeleteFileW(going.c_str());
    return ok ? done : -1;
}
}  // namespace toolbox
