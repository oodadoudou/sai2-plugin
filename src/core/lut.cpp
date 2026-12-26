#include "lut.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>

namespace filters {
Lut lut_now;
float gradient_now[3][1025];

namespace {
float inside(float v) { return v > 0 ? v < 1 ? v : 1 : 0; }     // also for not-a-number
}

const wchar_t* parse_cube(const std::string& text, Lut* out) {
    Lut t;
    std::vector<float> v;
    size_t i = 0;
    while (i < text.size()) {
        size_t end = text.find_first_of("\r\n", i);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(i, end - i);
        i = end + 1;
        const size_t a = line.find_first_not_of(" \t\xef\xbb\xbf");
        if (a == std::string::npos || line[a] == '#') continue;
        line.erase(0, a);
        float f[3];
        if (line[0] == '-' || line[0] == '+' || line[0] == '.' || (line[0] >= '0' && line[0] <= '9')) {
            const char* p = line.c_str();
            for (float& x : f) { char* e; x = strtof(p, &e); if (e == p || !(fabsf(x) < 1e6f)) return L"有一行颜色读不出来"; p = e; }
            if (v.size() > 3u * 257 * 257 * 257) return L"表太大";
            v.insert(v.end(), f, f + 3);
        } else if (!line.compare(0, 11, "LUT_1D_SIZE")) t.n1 = atoi(line.c_str() + 11);
        else if (!line.compare(0, 11, "LUT_3D_SIZE")) t.n3 = atoi(line.c_str() + 11);
        else if (!line.compare(0, 10, "DOMAIN_MIN") && sscanf(line.c_str() + 10, "%f %f %f", f, f + 1, f + 2) == 3) memcpy(t.lo, f, sizeof f);
        else if (!line.compare(0, 10, "DOMAIN_MAX") && sscanf(line.c_str() + 10, "%f %f %f", f, f + 1, f + 2) == 3) memcpy(t.hi, f, sizeof f);
        else if (!line.compare(0, 18, "LUT_3D_INPUT_RANGE") && sscanf(line.c_str() + 18, "%f %f", f, f + 1) == 2) for (int c = 0; c < 3; ++c) { t.lo[c] = f[0]; t.hi[c] = f[1]; }
    }
    if (t.n1 < 0 || t.n1 > 65536 || t.n1 == 1 || t.n3 < 0 || t.n3 > 256 || t.n3 == 1 || (!t.n1 && !t.n3)) return L"里面没有写明表的大小，不是 .cube 颜色表";
    for (int c = 0; c < 3; ++c) if (!(t.hi[c] > t.lo[c])) return L"颜色范围不对";
    const size_t a = size_t(t.n1) * 3, b = size_t(t.n3) * size_t(t.n3) * size_t(t.n3) * 3;
    if (v.size() < a + b) return L"颜色不全，文件可能没下载完整";
    t.one.assign(v.begin(), v.begin() + ptrdiff_t(a));
    t.cube.assign(v.begin() + ptrdiff_t(a), v.begin() + ptrdiff_t(a + b));
    *out = std::move(t);
    return nullptr;
}

void Lut::apply(float* rgb) const {
    float v[3];
    for (int c = 0; c < 3; ++c) v[c] = inside((rgb[c] - lo[c]) / (hi[c] - lo[c]));
    if (n1) for (int c = 0; c < 3; ++c) {
        const float x = v[c] * float(n1 - 1);
        const int i = std::min(int(x), n1 - 2);
        const float a = one[size_t(i * 3 + c)], b = one[size_t(i * 3 + 3 + c)];
        v[c] = inside(a + (b - a) * (x - float(i)));
    }
    if (n3) {
        // Six pyramids share the way from black to white of each little cube: greys stay even.
        int i[3], order[3] = {0, 1, 2};
        float f[3];
        for (int c = 0; c < 3; ++c) { const float x = v[c] * float(n3 - 1); i[c] = std::min(int(x), n3 - 2); f[c] = x - float(i[c]); }
        std::sort(order, order + 3, [&](int a, int b) { return f[a] > f[b]; });
        const int step[3] = {3, 3 * n3, 3 * n3 * n3};
        const float* p = &cube[size_t(i[0] * step[0] + i[1] * step[1] + i[2] * step[2])];
        float o[3] = {p[0] * (1 - f[order[0]]), p[1] * (1 - f[order[0]]), p[2] * (1 - f[order[0]])};
        for (int k = 0; k < 3; ++k) {
            p += step[order[k]];
            const float w = f[order[k]] - (k < 2 ? f[order[k + 1]] : 0);
            for (int c = 0; c < 3; ++c) o[c] += p[c] * w;
        }
        for (int c = 0; c < 3; ++c) v[c] = inside(o[c]);
    }
    memcpy(rgb, v, sizeof v);
}

void gradient_table(const Gradient& g, float (*out)[1025]) {
    std::vector<Stop> s = g.stops;
    std::stable_sort(s.begin(), s.end(), [](const Stop& a, const Stop& b) { return a.at < b.at; });
    for (int i = 0; i <= 1024; ++i) {
        const float x = float(i) / 1024;
        size_t k = 0;
        while (k + 1 < s.size() && s[k + 1].at <= x) ++k;
        for (int c = 0; c < 3; ++c) {
            if (s.empty()) { out[c][i] = x; continue; }
            if (k + 1 == s.size() || x <= s[k].at) { out[c][i] = s[k].rgb[c]; continue; }
            float t = (x - s[k].at) / (s[k + 1].at - s[k].at);
            const float m = std::min(0.95f, std::max(0.05f, s[k].middle));
            t = t < m ? t / m / 2 : 0.5f + (t - m) / (1 - m) / 2;
            out[c][i] = s[k].rgb[c] + (s[k + 1].rgb[c] - s[k].rgb[c]) * t;
        }
    }
}

// ---- text
std::string to_utf8(const std::wstring& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        uint32_t c = uint16_t(s[i]);
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xd800) << 10) + (uint16_t(s[++i]) - 0xdc00u);
        if (c < 0x80) o += char(c);
        else if (c < 0x800) { o += char(0xc0 | c >> 6); o += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += char(0xe0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
        else { o += char(0xf0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    }
    return o;
}
std::wstring from_utf8(const std::string& s) {
    std::wstring o;
    for (size_t i = 0; i < s.size();) {
        const uint8_t a = uint8_t(s[i]);
        const int n = a < 0x80 ? 1 : a >= 0xf0 ? 4 : a >= 0xe0 ? 3 : a >= 0xc0 ? 2 : 0;
        if (!n || i + size_t(n) > s.size()) { ++i; continue; }
        uint32_t c = n == 1 ? a : a & (0xff >> (n + 1));
        for (int k = 1; k < n; ++k) c = c << 6 | (uint8_t(s[i + size_t(k)]) & 63);
        if (c >= 0x10000) { c -= 0x10000; o += wchar_t(0xd800 + (c >> 10)); o += wchar_t(0xdc00 + (c & 1023)); } else o += wchar_t(c);
        i += size_t(n);
    }
    return o;
}

std::string gradient_lines(const std::vector<Gradient>& all) {      // name <tab> position,rrggbb,middle ...
    std::string o;
    for (const Gradient& g : all) {
        std::wstring name = g.name;
        for (wchar_t& c : name) if (c < 32) c = L' ';
        o += to_utf8(name);
        for (const Stop& s : g.stops) {
            char b[60];
            auto part = [](float v) { return int(inside(v) * 255 + 0.5f); };
            snprintf(b, sizeof b, "\t%.4f,%02x%02x%02x,%.3f", double(s.at), part(s.rgb[0]), part(s.rgb[1]), part(s.rgb[2]), double(s.middle));
            o += b;
        }
        o += "\n";
    }
    return o;
}
std::vector<Gradient> parse_gradient_lines(const std::string& text) {
    std::vector<Gradient> all;
    for (size_t i = 0; i < text.size();) {
        size_t end = text.find_first_of("\r\n", i);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(i, end - i);
        i = end + 1;
        size_t t = line.find('\t');
        if (t == std::string::npos) continue;
        Gradient g;
        g.name = from_utf8(line.substr(0, t));
        while (t != std::string::npos) {
            float at, mid;
            unsigned rgb;
            if (sscanf(line.c_str() + t + 1, "%f,%6x,%f", &at, &rgb, &mid) == 3) g.stops.push_back({inside(at), {float(rgb >> 16 & 255) / 255, float(rgb >> 8 & 255) / 255, float(rgb & 255) / 255}, inside(mid)});
            t = line.find('\t', t + 1);
        }
        if (g.stops.size() >= 2 && all.size() < 2000) all.push_back(g);
    }
    return all;
}
const std::vector<Gradient>& own_gradients() {
    static const std::vector<Gradient> all = [] {
        const struct { const wchar_t* name; std::vector<uint32_t> colors; } list[] = {
            {L"黑白", {0x000000, 0xffffff}}, {L"暮色", {0x1b1440, 0x7a2f6b, 0xe8735a, 0xffe3a8}}, {L"深海", {0x04121f, 0x0d4a66, 0x35a2a3, 0xe6f7e8}},
            {L"抹茶", {0x16231a, 0x4b6b3c, 0xa7bf74, 0xf6f2d8}}, {L"旧相片", {0x231611, 0x6e4a33, 0xc49a6c, 0xf8ecd0}}, {L"青橙", {0x06262e, 0x2b6c74, 0xd98a4e, 0xffefd6}},
            {L"霓虹", {0x0a0626, 0x4b1a9e, 0xe0389a, 0x7ff5ee}}, {L"樱花", {0x3a1d33, 0xa45a7d, 0xf2a9b8, 0xfff6f1}}, {L"炉火", {0x120404, 0x7d1a0c, 0xef7b1a, 0xfff3b0}}, {L"月光", {0x0b0f1e, 0x38486f, 0x93a9cf, 0xf4f8ff}}};
        std::vector<Gradient> v;
        for (const auto& l : list) {
            Gradient g{l.name, {}};
            for (size_t i = 0; i < l.colors.size(); ++i) { const uint32_t c = l.colors[i]; g.stops.push_back({float(i) / float(l.colors.size() - 1), {float(c >> 16 & 255) / 255, float(c >> 8 & 255) / 255, float(c & 255) / 255}, 0.5f}); }
            v.push_back(g);
        }
        return v;
    }();
    return all;
}

// ---- .grd: big-endian numbers, a tree of named values
namespace {
struct Reader {
    const uint8_t* p;
    size_t n, i = 0;
    bool bad = false;
    int depth = 0;
    uint32_t get(int bytes) { uint32_t v = 0; if (i + size_t(bytes) > n) { bad = true; return 0; } while (bytes--) v = v << 8 | p[i++]; return v; }
    void skip(size_t k) { if (k > n - i) bad = true; else i += k; }
    double real() { const uint64_t v = uint64_t(get(4)) << 32 | get(4); double d; memcpy(&d, &v, 8); return bad || !(fabs(d) < 1e9) ? 0 : d; }
    std::string key() { uint32_t k = get(4); if (!k) k = 4; if (bad || k > n - i) { bad = true; return ""; } std::string s(reinterpret_cast<const char*>(p + i), k); i += k; return s; }
    std::wstring text() { const uint32_t k = get(4); if (bad || k > (n - i) / 2) { bad = true; return L""; } std::wstring s; for (uint32_t q = 0; q < k; ++q) if (const uint32_t c = get(2)) s += wchar_t(c); return s; }
};
struct Node {
    std::string kind, name;             // name: of an object's class or an enum's value
    double number = 0;
    std::wstring text;
    std::vector<std::pair<std::string, Node>> part;
    const Node* find(const char* key) const { for (const auto& q : part) if (q.first == key) return &q.second; return nullptr; }
    double value(const char* key, double none = 0) const { const Node* q = find(key); return q ? q->number : none; }
};
void object(Reader& r, Node* n);
void value(Reader& r, Node* n) {
    if (++r.depth > 40) r.bad = true;
    n->kind.clear();
    for (int q = 0; q < 4; ++q) n->kind += char(r.get(1));
    const std::string& k = n->kind;
    if (r.bad) {}
    else if (k == "Objc" || k == "GlbO") object(r, n);
    else if (k == "VlLs") { const uint32_t c = r.get(4); for (uint32_t q = 0; q < c && !r.bad; ++q) { n->part.emplace_back("", Node()); value(r, &n->part.back().second); } }
    else if (k == "doub") n->number = r.real();
    else if (k == "UntF") { r.get(4); n->number = r.real(); }
    else if (k == "long") n->number = int32_t(r.get(4));
    else if (k == "bool") n->number = r.get(1);
    else if (k == "TEXT") n->text = r.text();
    else if (k == "enum") { r.key(); n->name = r.key(); }
    else if (k == "tdta" || k == "alis") r.skip(r.get(4));
    else r.bad = true;
    --r.depth;
}
void object(Reader& r, Node* n) {
    r.text();
    n->name = r.key();
    const uint32_t c = r.get(4);
    for (uint32_t q = 0; q < c && !r.bad; ++q) { const std::string key = r.key(); n->part.emplace_back(key, Node()); value(r, &n->part.back().second); }
}
void hsb(double h, double s, double v, float* rgb) {
    h = fmod(fmod(h, 360) + 360, 360) / 60;
    for (int c = 0; c < 3; ++c) { const double k = fmod((c == 0 ? 5 : c == 1 ? 3 : 1) + h, 6); rgb[c] = float(v - v * s * std::max(0.0, std::min(std::min(k, 4 - k), 1.0))); }
}
bool color_of(const Node* c, float* rgb) {
    if (!c) return false;
    if (c->name == "RGBC") { rgb[0] = float(c->value("Rd  ") / 255); rgb[1] = float(c->value("Grn ") / 255); rgb[2] = float(c->value("Bl  ") / 255); }
    else if (c->name == "HSBC") hsb(c->value("H   "), c->value("Strt") / 100, c->value("Brgh") / 100, rgb);
    else if (c->name == "Grsc") rgb[0] = rgb[1] = rgb[2] = float(1 - c->value("Gry ") / 100);
    else if (c->name == "CMYC") { const double k = 1 - c->value("Blck") / 100; rgb[0] = float((1 - c->value("Cyn ") / 100) * k); rgb[1] = float((1 - c->value("Mgnt") / 100) * k); rgb[2] = float((1 - c->value("Ylw ") / 100) * k); }
    else return false;
    for (int q = 0; q < 3; ++q) rgb[q] = inside(rgb[q]);
    return true;
}
void collect(const Node& n, std::vector<Gradient>* all) {
    if (const Node* colors = n.find("Clrs")) {
        Gradient g;
        if (const Node* t = n.find("Nm  ")) g.name = t->text;
        // "$$$/a/b=Name": what comes after = is the name in English.
        if (!g.name.compare(0, 3, L"$$$")) { const size_t e = g.name.find(L'='); if (e != std::wstring::npos) g.name.erase(0, e + 1); }
        const double full = 4096;
        for (const auto& c : colors->part) {
            Stop s{inside(float(c.second.value("Lctn") / full)), {0, 0, 0}, inside(float(c.second.value("Mdpn", 50) / 100))};
            const Node* type = c.second.find("Type");
            if (type && type->name == "BckC") s.rgb[0] = s.rgb[1] = s.rgb[2] = 1;
            else if (!(type && type->name == "FrgC") && !color_of(c.second.find("Clr "), s.rgb)) continue;
            g.stops.push_back(s);
        }
        if (g.name.empty()) g.name = L"未命名";
        if (g.stops.size() == 1) g.stops.push_back(g.stops[0]);
        if (g.stops.size() >= 2) all->push_back(g);
        return;
    }
    for (const auto& q : n.part) collect(q.second, all);
}
}  // namespace

std::vector<Gradient> parse_grd(const std::string& b) {
    std::vector<Gradient> all;
    if (b.size() < 10 || b.compare(0, 4, "8BGR")) return all;
    Reader r{reinterpret_cast<const uint8_t*>(b.data()), b.size()};
    r.i = 4;
    if (r.get(2) != 5) return all;      // the older kinds are from before 2000
    r.get(4);
    Node top;
    object(r, &top);
    collect(top, &all);
    return all;
}
}  // namespace filters
