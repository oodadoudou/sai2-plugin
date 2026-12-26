#include "action.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <algorithm>
#include "area.h"

namespace action {
namespace {
const char HEAD[] = "SAI2-ACTIONS 1";
const char* const KINDS_TEXT[Step::KINDS] = {"command", "sai", "filter", "layer", "stamp", "live", "relive", "go"};
constexpr size_t MOST_ACTIONS = 500, MOST_STEPS = 1000, MOST_BYTES = 4096;

bool number(const std::string& s, long* v) {
    if (s.empty() || s.size() > 11) return false;
    char* end;
    *v = strtol(s.c_str(), &end, 10);
    return !*end;
}
std::vector<std::string> words(const std::string& line) {
    std::vector<std::string> w;
    size_t i = 0;
    while (i < line.size()) {
        const size_t e = std::min(line.find(' ', i), line.size());
        if (e > i) w.push_back(line.substr(i, e - i));
        i = e + 1;
    }
    return w;
}
// The sliders, the two colours, and each curve up to its last point.
void put_values(std::string& s, const filters::Filter& f, const std::vector<int>& v) {
    for (int i = 0; i < f.count; ++i) s += ' ' + std::to_string(v[size_t(i)]);
    for (int i = 0; i < 2; ++i) s += ' ' + std::to_string(v[size_t(filters::SLIDERS + i)]);
    if (f.panel == filters::Filter::CURVE) for (int c = 0; c < filters::CHANNELS; ++c) {
        const int* k = &v[size_t(filters::VALUES + c * (1 + filters::KNOTS))];
        for (int i = 0; i <= k[0]; ++i) s += ' ' + std::to_string(k[i]);
    }
}
bool get_values(const std::vector<std::string>& w, size_t at, const filters::Filter& f, std::vector<int>* out) {
    std::vector<int> v(filters::ALL, 0);
    long x;
    auto next = [&](long low, long high) { return at < w.size() && number(w[at++], &x) && x >= low && x <= high; };
    for (int i = 0; i < f.count; ++i) { if (!next(f.slider[i].min, f.slider[i].max)) return false; v[size_t(i)] = int(x); }
    for (int i = 0; i < 2; ++i) { if (!next(0, 0xffffff)) return false; v[size_t(filters::SLIDERS + i)] = int(x); }
    for (int c = 0; c < filters::CHANNELS; ++c) {
        int* k = &v[size_t(filters::VALUES + c * (1 + filters::KNOTS))];
        if (f.panel != filters::Filter::CURVE) { filters::curve_reset(k); continue; }
        if (!next(2, filters::KNOTS)) return false;
        k[0] = int(x);
        for (int i = 1; i <= k[0]; ++i) { if (!next(0, 0xffff) || (i > 1 && x >> 8 <= k[i - 1] >> 8)) return false; k[i] = int(x); }
    }
    *out = std::move(v);
    return at == w.size();
}
}  // namespace
bool usable(const filters::Filter& f) { return f.panel != filters::Filter::LIQUIFY && f.panel != filters::Filter::LINES && f.panel != filters::Filter::BUBBLE && f.panel != filters::Filter::RUB && strcmp(f.id, "plugin.lut") && strcmp(f.id, "plugin.preset"); }     // drawn by hand, or with a table from a file

std::string utf8(const std::wstring& s) {
    std::string o(size_t(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), &o[0], int(o.size()), nullptr, nullptr);
    return o;
}
std::wstring wide(const std::string& s) {
    std::wstring o(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &o[0], int(o.size()));
    return o;
}

bool known_property(int id, int v) {
    if (id == MODE) return v >= 0 && v <= 34;
    if (id == OPACITY) return v >= 0 && v <= 100;
    return id >= CLIP && id <= LOCK_ALL && (v == 0 || v == 1);
}

bool own_filter(int c) { return (c >= 0x20170 && c <= 0x20179) || c == 0x20111 || c == 0x2014e || c == 0x2014f; }
bool asks(int c) { return c == 0x200e2 || c == 0x200e3; }
bool may_do_nothing(int c) { return c == 0x200dc || (c >= 0x2014b && c <= 0x20159) || (c >= 0x20123 && c <= 0x2012a) || (c >= 0x20138 && c <= 0x2013b); }
bool quiet(int c) { return c == 0x200d8 || c == 0x200da || (c >= 0x20134 && c <= 0x20137) || (c >= 0x2013c && c <= 0x20140) || c == 0x201e7 || c == 0x201e8; }
bool recordable(int c) {
    if (own_filter(c)) return true;
    if (c >= 0x200d7 && c <= 0x200dc) return true;                      // cut, copy, paste, select all
    if (c >= 0x200e2 && c <= 0x200e8) return true;                      // size, crop, turn and mirror the canvas
    if (c >= 0x20104 && c <= 0x20119) return c != 0x20115;              // layers; not the free transform, that is done by hand
    if (c >= 0x2011c && c <= 0x2012a) return true;                      // rulers, moving by one pixel
    if (c == 0x20130 || (c >= 0x20134 && c <= 0x20140)) return true;    // which layer, its order, what shows
    if (c == 0x20146 || c == 0x20148) return true;                      // masks
    if (c == 0x2014b || c == 0x2014c || (c >= 0x2014e && c <= 0x20151) || (c >= 0x20156 && c <= 0x20159)) return true;     // the selection
    return c == 0x201e7 || c == 0x201e8;                                // the two drawing colours
}

std::string text(const std::vector<Action>& all) {
    std::string o = std::string(HEAD) + "\n";
    for (const Action& a : all) {
        std::string name = utf8(a.name);
        for (char& c : name) if (c == '\n' || c == '\r') c = ' ';
        o += "\naction " + std::to_string(a.key) + " " + name + "\n";
        for (const Step& s : a.steps) {
            o += s.on ? "+ " : "- ";
            o += KINDS_TEXT[s.kind];
            switch (s.kind) {
            case Step::COMMAND: case Step::OWN: o += ' ' + std::to_string(s.id); break;
            case Step::SELECT: o += ' ' + std::to_string(s.value[0]); break;
            case Step::PROPERTY: o += ' ' + std::to_string(s.id) + ' ' + std::to_string(s.value[0]); break;
            case Step::FILTER: case Step::LIVE: case Step::RELIVE: o += ' ' + s.filter; put_values(o, filters::filter(filters::find(s.filter.c_str())), s.value); break;
            default: break;
            }
            if (s.kind == Step::OWN) { o += ' '; for (unsigned char c : s.bytes) { char b[3]; snprintf(b, 3, "%02x", c); o += b; } }
            o += '\n';
        }
    }
    return o;
}

const wchar_t* parse(const std::string& t, std::vector<Action>* all) {
    size_t i = t.compare(0, 3, "\xef\xbb\xbf") ? 0 : 3;
    std::vector<Action> out;
    bool first = true;
    while (i < t.size()) {
        const size_t e = std::min(t.find('\n', i), t.size());
        std::string line = t.substr(i, e - i);
        i = e + 1;
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (first) { if (line != HEAD) return L"这不是动作文件，或者是更新的版本存的"; first = false; continue; }
        if (line.empty()) continue;
        if (!line.compare(0, 7, "action ")) {
            const size_t gap = line.find(' ', 7);
            long key;
            if (gap == std::string::npos || !number(line.substr(7, gap - 7), &key) || key < 0 || key > 0x7ff) return L"动作的名字那一行读不懂";
            if (out.size() == MOST_ACTIONS) return L"动作太多了";
            Action a;
            a.key = int(key);
            a.name = wide(line.substr(gap + 1)).substr(0, 60);
            if (a.name.empty()) a.name = L"没有名字";
            out.push_back(a);
            continue;
        }
        const std::vector<std::string> w = words(line);
        if (out.empty() || w.size() < 2 || (w[0] != "+" && w[0] != "-")) return L"有一行读不懂";
        if (out.back().steps.size() == MOST_STEPS) return L"一个动作的步骤太多了";
        Step s;
        s.on = w[0] == "+";
        int kind = 0;
        while (kind < Step::KINDS && w[1] != KINDS_TEXT[kind]) ++kind;
        s.kind = Step::Kind(kind);
        long v;
        bool good = false;
        switch (kind) {
        case Step::COMMAND: good = w.size() == 3 && number(w[2], &v) && recordable(int(v)) && !own_filter(int(v)); if (good) s.id = int(v); break;
        case Step::OWN:
            good = w.size() == 4 && number(w[2], &v) && own_filter(int(v)) && w[3].size() % 2 == 0 && w[3].size() <= 2 * MOST_BYTES && w[3].find_first_not_of("0123456789abcdef") == std::string::npos;
            if (good) { s.id = int(v); for (size_t k = 0; k < w[3].size(); k += 2) s.bytes += char(strtol(w[3].substr(k, 2).c_str(), nullptr, 16)); }
            break;
        case Step::PROPERTY: {
            long p;
            good = w.size() == 4 && number(w[2], &p) && number(w[3], &v) && known_property(int(p), int(v));
            if (good) { s.id = int(p); s.value = {int(v)}; }
            break;
        }
        case Step::SELECT: good = w.size() == 3 && number(w[2], &v) && v && v > -10000 && v < 10000; if (good) s.value = {int(v)}; break;
        case Step::STAMP: good = w.size() == 2; break;
        case Step::FILTER: case Step::LIVE: case Step::RELIVE: {
            const int f = w.size() > 2 ? filters::find(w[2].c_str()) : -1;
            good = f >= 0 && usable(filters::filter(f)) && get_values(w, 3, filters::filter(f), &s.value);
            if (good) s.filter = w[2];
            break;
        }
        }
        if (!good) return L"有一步读不懂，可能是更新的版本存的";
        out.back().steps.push_back(std::move(s));
    }
    if (first) return L"文件是空的";
    *all = std::move(out);
    return nullptr;
}

std::wstring key_name(int key) {
    if (!key) return L"";
    std::wstring s;
    if (key & 0x200) s += L"Ctrl+";
    if (key & 0x400) s += L"Alt+";
    if (key & 0x100) s += L"Shift+";
    const int k = key & 0xff;
    if (k >= VK_F1 && k <= VK_F24) return s + L"F" + std::to_wstring(k - VK_F1 + 1);
    if (k >= VK_NUMPAD0 && k <= VK_NUMPAD9) return s + L"小键盘" + std::to_wstring(k - VK_NUMPAD0);
    if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z')) return s + wchar_t(k);
    wchar_t b[32] = L"";
    UINT scan = MapVirtualKeyW(UINT(k), MAPVK_VK_TO_VSC) << 16;
    if (k == VK_INSERT || k == VK_DELETE || k == VK_HOME || k == VK_END || k == VK_PRIOR || k == VK_NEXT || (k >= VK_LEFT && k <= VK_DOWN)) scan |= 1 << 24;
    GetKeyNameTextW(LONG(scan), b, 32);
    return s + (*b ? b : (L"#" + std::to_wstring(k)).c_str());
}
}  // namespace action
