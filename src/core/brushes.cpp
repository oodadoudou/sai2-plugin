#include "brushes.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "pack.h"
#include "toolbox.h"

namespace brushes {
namespace {
double clamp(double v, double a, double b) { return v >= a ? v <= b ? v : b : a; }      // also for "not a number"

std::wstring wide(const std::string& s) { const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0); std::wstring w(size_t(n), 0); if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n); return w; }
std::string utf8(const std::wstring& s) { const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr); std::string w(size_t(n), 0); if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n, nullptr, nullptr); return w; }
std::wstring from_be(const char* p, size_t chars) {
    std::wstring w;
    for (size_t i = 0; i < chars; ++i) { const wchar_t c = wchar_t(uint8_t(p[i * 2]) << 8 | uint8_t(p[i * 2 + 1])); if (c) w += c; }
    return w;
}

struct Broken {};       // thrown and caught in here only
struct In {             // big-endian
    const std::string& s;
    size_t at, end;
    In(const std::string& t, size_t a, size_t e) : s(t), at(a), end(std::min(e, t.size())) {}
    const uint8_t* take(size_t n) { if (at > end || n > end - at) throw Broken(); const auto* p = reinterpret_cast<const uint8_t*>(s.data()) + at; at += n; return p; }
    uint32_t u8() { return *take(1); }
    uint32_t u16() { const uint8_t* p = take(2); return uint32_t(p[0]) << 8 | p[1]; }
    uint32_t u32() { const uint32_t a = u16(); return a << 16 | u16(); }
    uint64_t u64() { const uint64_t a = u32(); return a << 32 | u32(); }
    double f64() { const uint64_t v = u64(); double d; memcpy(&d, &v, 8); return d; }
    std::string text(size_t n) { const auto* p = take(n); return std::string(reinterpret_cast<const char*>(p), n); }
};

// ---- Photoshop
struct Value {          // of an Action Descriptor
    double number = 0;
    bool has = false;
    std::wstring text;
    std::map<std::string, Value> in;
    std::vector<Value> list;
    const Value& operator[](const char* k) const { static const Value none; auto i = in.find(k); return i == in.end() ? none : i->second; }
    double get(double other) const { return has ? number : other; }
};
struct Descriptor {
    In& i;
    int depth = 0;
    std::string id() { const uint32_t n = i.u32(); if (n > 1000) throw Broken(); return i.text(n ? n : 4); }
    std::wstring unicode() { const uint32_t n = i.u32(); if (n > 1000000) throw Broken(); const std::string s = i.text(size_t(n) * 2); return from_be(s.data(), n); }
    Value object() {
        Value v;
        if (++depth > 40) throw Broken();
        unicode(); id();
        for (uint32_t n = i.u32(); n; --n) { const std::string k = id(); v.in[k] = value(i.text(4)); }
        --depth;
        return v;
    }
    Value value(const std::string& t) {
        Value v;
        v.has = true;
        if (t == "Objc" || t == "GlbO") { v = object(); v.has = true; }
        else if (t == "VlLs") { if (++depth > 40) throw Broken(); for (uint32_t n = i.u32(); n; --n) v.list.push_back(value(i.text(4))); --depth; }
        else if (t == "doub") v.number = i.f64();
        else if (t == "UntF") { i.text(4); v.number = i.f64(); }
        else if (t == "TEXT") v.text = unicode();
        else if (t == "enum") { id(); v.text = wide(id()); }
        else if (t == "long") v.number = int32_t(i.u32());
        else if (t == "comp") v.number = double(int64_t(i.u64()));
        else if (t == "bool") v.number = i.u8();
        else if (t == "type" || t == "GlbC" || t == "Clss") { unicode(); id(); }
        else if (t == "alis" || t == "tdta" || t == "Pth ") i.take(i.u32());
        else throw Broken();
        return v;
    }
};
bool unpack_rows(In i, int w, int h, int bytes, std::vector<uint8_t>* px) {
    std::vector<uint32_t> size;
    for (int y = 0; y < h; ++y) size.push_back(i.u16());
    std::vector<uint8_t> row(size_t(w) * size_t(bytes));
    for (int y = 0; y < h; ++y) {
        const size_t end = i.at + size[size_t(y)];
        size_t x = 0;
        while (i.at < end) {
            const int c = int8_t(i.u8());
            if (c == -128) continue;
            const size_t n = size_t(c < 0 ? 1 - c : c + 1);
            if (x + n > row.size()) throw Broken();
            if (c < 0) memset(&row[x], int(i.u8()), n); else memcpy(&row[x], i.take(n), n);
            x += n;
        }
        for (int k = 0; k < w; ++k) px->push_back(row[size_t(k * bytes)]);
    }
    return true;
}
Gray abr_picture(In& i) {
    const int top = int(i.u32()), left = int(i.u32()), bottom = int(i.u32()), right = int(i.u32()), depth = int(i.u16()), how = int(i.u8());
    Gray g;
    const int64_t w = int64_t(right) - left, h = int64_t(bottom) - top;
    if (w < 1 || h < 1 || w > 16384 || h > 16384 || w * h > (1 << 26) || (depth != 8 && depth != 16) || how > 1) throw Broken();
    g.w = int(w); g.h = int(h);
    g.px.reserve(size_t(w * h));
    if (how) unpack_rows(i, g.w, g.h, depth / 8, &g.px);
    else { const uint8_t* p = i.take(size_t(w * h) * size_t(depth / 8)); for (int64_t k = 0; k < w * h; ++k) g.px.push_back(p[k * (depth / 8)]); }
    return g;
}
// One of the patterns in a file, as light and dark: colours are in planes, the first three are red, green and blue (or the first is grey).
Gray abr_pattern(In i) {
    i.u32();
    const uint32_t mode = i.u32();
    i.u16(); i.u16();
    i.take(size_t(i.u32()) * 2);
    i.take(i.u8());
    if (mode != 1 && mode != 3) throw Broken();        // grey or RGB
    i.u32(); i.u32(); i.take(16);
    const uint32_t planes = i.u32();
    Gray g;
    std::vector<int> sum;
    int n = 0;
    for (uint32_t k = 0; k < planes && k < 64 && n < (mode == 3 ? 3 : 1); ++k) {
        if (!i.u32()) continue;
        const uint32_t size = i.u32();
        if (!size) continue;
        const size_t next = i.at + size;
        i.u32();
        const Gray c = abr_picture(i);
        static const int part[] = {77, 150, 29};
        if (sum.empty()) { g.w = c.w; g.h = c.h; sum.resize(c.px.size()); }
        if (c.w != g.w || c.h != g.h) throw Broken();
        for (size_t x = 0; x < sum.size(); ++x) sum[x] += c.px[x] * (mode == 3 ? part[n] : 256);
        ++n;
        i.at = next;
    }
    if (sum.empty()) throw Broken();
    for (int v : sum) g.px.push_back(uint8_t(v >> 8));
    return g;
}
Gray resize(const Gray& g, int w, int h) {
    Gray t{w, h, {}};
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const int x0 = int(int64_t(x) * g.w / w), x1 = std::max(x0 + 1, int(int64_t(x + 1) * g.w / w)), y0 = int(int64_t(y) * g.h / h), y1 = std::max(y0 + 1, int(int64_t(y + 1) * g.h / h));
        int64_t sum = 0;
        for (int b = y0; b < y1; ++b) for (int a = x0; a < x1; ++a) sum += g.px[size_t(b) * size_t(g.w) + size_t(a)];
        t.px.push_back(uint8_t(sum / ((x1 - x0) * int64_t(y1 - y0))));
    }
    return t;
}
// SAI2 scales its textures, but not as far as others do, and takes no large ones: what is smaller is made smaller here.
void settle(Brush* b) {
    if (b->paper.empty()) return;
    const double k = std::min(clamp(b->paper_scale, 1, 1000) / 100, double(MOST_SIDE) / std::max(b->paper.w, b->paper.h));
    if (k >= 1) return;
    b->paper = resize(b->paper, std::max(4, int(b->paper.w * k + .5)), std::max(4, int(b->paper.h * k + .5)));
    b->paper_scale = std::max(10.0, b->paper_scale / k);
}
// A brush setting that something controls: 0 nothing, 2 pressure, 3 tilt, ...
int control(const Value& v) { return int(v["bVTy"].get(0)); }

// ---- images of paint
Gray paint_of(const Picture& p, bool light_is_paint) {
    Gray g{p.w, p.h, {}};
    g.px.resize(p.argb.size());
    bool clear = false;
    for (uint32_t c : p.argb) clear |= c >> 24 < 250;
    int most = 0;
    const auto light = [](uint32_t c) { return int(((c >> 16 & 255) * 77 + (c >> 8 & 255) * 150 + (c & 255) * 29) >> 8); };
    for (size_t i = 0; i < g.px.size(); ++i) {
        const int a = int(p.argb[i] >> 24), l = light(p.argb[i]);
        g.px[i] = uint8_t(a * (light_is_paint ? l : 255 - l) / 255);
        most = std::max(most, int(g.px[i]));
    }
    // White on nothing: then how solid it is counts.
    if (most < 40) for (size_t i = 0; i < g.px.size(); ++i) g.px[i] = uint8_t(clear ? p.argb[i] >> 24 : light_is_paint ? 255 - light(p.argb[i]) : light(p.argb[i]));
    else if (most < 230) for (uint8_t& v : g.px) v = uint8_t(v * 255 / most);        // colours count as paint, not as thin paint
    return g;
}
Gray trim(const Gray& g) {     // without the empty edges, so that sizes are those of the paint
    int x0 = g.w, y0 = g.h, x1 = 0, y1 = 0;
    for (int y = 0; y < g.h; ++y) for (int x = 0; x < g.w; ++x) if (g.px[size_t(y) * size_t(g.w) + size_t(x)] > 2) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
    if (x0 >= x1) return {};
    Gray t{x1 - x0, y1 - y0, {}};
    for (int y = y0; y < y1; ++y) t.px.insert(t.px.end(), g.px.begin() + ptrdiff_t(y) * g.w + x0, g.px.begin() + ptrdiff_t(y) * g.w + x1);
    return t;
}
}  // namespace

const wchar_t* from_abr(const std::string& f, std::vector<Brush>* out) {
    try {
        In head(f, 0, f.size());
        const uint32_t version = head.u16(), sub = head.u16();
        if (version == 1 || version == 2) {             // old ones: sub is how many
            for (uint32_t n = sub; n; --n) {
                const uint32_t kind = head.u16(), size = head.u32();
                In i(f, head.at, head.at + size);
                head.take(size);
                if (kind != 2) continue;                // a computed round one
                try {
                    Brush b;
                    i.u32(); b.spacing = i.u16();
                    if (version == 2) { const uint32_t k = i.u32(); if (k > 1000) throw Broken(); const std::string s = i.text(size_t(k) * 2); b.name = from_be(s.data(), k); }
                    i.u8(); i.take(8);
                    b.tip = abr_picture(i);
                    b.size = std::max(b.tip.w, b.tip.h);
                    out->push_back(b);
                } catch (Broken) {}
            }
            return out->empty() ? L"里面没有图案笔刷" : nullptr;
        }
        if (version != 6 && version != 7 && version != 10) return L"这不是认识的 .abr 版本";
        std::map<std::string, Gray> tips, papers;
        std::map<std::string, std::pair<size_t, size_t>> patterns;
        std::vector<std::string> order;
        Value all;
        bool described = false;
        while (head.at + 12 <= f.size()) {
            if (head.text(4) != "8BIM") break;
            const std::string tag = head.text(4);
            const uint32_t size = head.u32();
            const size_t at = head.at;
            if (tag == "samp") {
                In s(f, at, at + size);
                while (s.at + 4 <= s.end) {
                    const uint32_t n = s.u32();
                    if (!n || s.at + n > s.end) break;
                    In one(f, s.at, s.at + n);
                    try {
                        std::string id = one.text(37);
                        id = id.substr(id[0] == '$' ? 1 : 0);
                        id = id.c_str();
                        one.take(sub == 1 ? 10 : 264);
                        tips[id] = abr_picture(one);
                        order.push_back(id);
                    } catch (Broken) {}
                    s.at += (size_t(n) + 3) & ~size_t(3);
                }
            } else if (tag == "patt") {
                In s(f, at, at + size);
                while (s.at + 4 <= s.end) {
                    const uint32_t n = s.u32();
                    if (!n || s.at + n > s.end) break;
                    In one(f, s.at, s.at + n);
                    try { one.take(12); one.take(size_t(one.u32()) * 2); patterns[one.text(one.u8())] = {s.at, s.at + n}; } catch (Broken) {}
                    s.at += (size_t(n) + 3) & ~size_t(3);
                }
            } else if (tag == "desc") {
                In d(f, at, at + size);
                try { if (d.u32() == 16) { Descriptor r{d}; all = r.object(); described = true; } } catch (Broken) {}
            }
            head.at = at + size;
            if (head.at < f.size() && f.compare(head.at, 4, "8BIM")) head.at = at + ((size_t(size) + 3) & ~size_t(3));
        }
        if (described) for (const Value& p : all["Brsh"].list) {
            const Value& t = p["Brsh"];
            Brush b;
            b.name = p["Nm  "].text;
            const std::string id = utf8(t["sampledData"].text);
            auto tip = tips.find(id);
            if (!id.empty() && tip == tips.end()) continue;
            if (tip != tips.end()) b.tip = tip->second;
            else if (t["Dmtr"].has) b.hardness = clamp(t["Hrdn"].get(100), 0, 100);
            else continue;
            b.size = clamp(t["Dmtr"].get(b.tip.empty() ? 30 : std::max(b.tip.w, b.tip.h)), .5, 5000);
            b.spacing = t["Intr"].has && !t["Intr"].number ? 5 : clamp(t["Spcn"].get(25), 1, 1000);
            b.angle = t["Angl"].get(0);
            const double round = clamp(t["Rndn"].get(100), 5, 100);
            if (round < 99 && b.tip.empty()) {         // SAI2's own round tip is only round
                const double edge = std::max(1.0, 100 * (1 - b.hardness / 100));
                b.tip = {200, 200, {}};
                for (int y = 0; y < 200; ++y) for (int x = 0; x < 200; ++x) b.tip.px.push_back(uint8_t(255 * clamp((100 - hypot(x - 99.5, y - 99.5)) / edge, 0, 1)));
            }
            if (round < 99) b.tip = resize(b.tip, b.tip.w, std::max(1, int(b.tip.h * round / 100)));
            if (p["useTexture"].number) try {
                const std::string t2 = utf8(p["Txtr"]["Idnt"].text);
                if (!papers.count(t2)) { const auto at = patterns.find(t2); papers[t2] = at == patterns.end() ? Gray() : abr_pattern(In(f, at->second.first, at->second.second)); }
                b.paper = papers[t2];
                b.paper_strength = clamp(p["textureDepth"].get(100), 0, 100);
                b.paper_scale = clamp(p["textureScale"].get(100), 1, 1000);
                const double light = clamp(p["textureBrightness"].get(0), -150, 150), hard = clamp(p["textureContrast"].get(0), -50, 100);
                const bool turned = p["InvT"].number;
                for (uint8_t& c : b.paper.px) { const double v = clamp((c - 127.5) * (100 + hard) / 100 + 127.5 + light, 0, 255); c = uint8_t(turned ? 255 - v : v); }
                settle(&b);
            } catch (Broken) {}
            if (p["useTipDynamics"].number) {
                const Value &sz = p["szVr"], &an = p["angleDynamics"];
                b.size_jitter = clamp(sz["jitter"].get(0), 0, 100);
                if (control(sz) == 2) b.min_size = clamp(p["minimumDiameter"].get(0), 0, 100);
                b.angle_jitter = clamp(an["jitter"].get(0), 0, 100);
                const int c = control(an);
                b.follow = c == 6 || c == 7 ? 1 : c == 3 || c == 5 ? 2 : 0;
            }
            if (p["useScatter"].number) b.scatter = clamp(p["scatterDynamics"]["jitter"].get(0), 0, 1000);
            if (p["usePaintDynamics"].number && (control(p["opVr"]) == 2 || control(p["prVr"]) == 2)) b.min_density = clamp(std::max(control(p["opVr"]) == 2 ? p["opVr"]["Mnm "].get(0) : 0, control(p["prVr"]) == 2 ? p["prVr"]["Mnm "].get(0) : 0), 0, 100);
            out->push_back(b);
        }
        if (out->empty()) for (const std::string& id : order) { Brush b; b.tip = tips[id]; b.size = std::max(b.tip.w, b.tip.h); out->push_back(b); }
    } catch (Broken) { return L"文件不完整或者不是 .abr"; }
    return out->empty() ? L"里面没有能用的笔刷" : nullptr;
}

// ---- Procreate
namespace {
struct Plist {          // the binary kind; objects by number
    const std::string& s;
    std::vector<size_t> at;
    int ref = 1, top = 0;
    struct Node { int kind = 0; double number = 0; std::string text; std::vector<int> keys, items; };        // 1 number 2 text 3 UID 4 list 5 table 6 data
    explicit Plist(const std::string& t) : s(t) {
        if (s.size() < 40 || s.compare(0, 8, "bplist00")) throw Broken();
        In i(s, s.size() - 26, s.size());
        const int wide_ = int(i.u8());
        ref = int(i.u8());
        const uint64_t n = i.u64(), root = i.u64(), table = i.u64();
        if (wide_ < 1 || wide_ > 8 || ref < 1 || ref > 4 || !n || n > 200000 || root >= n || table > s.size()) throw Broken();
        top = int(root);
        In o(s, size_t(table), s.size());
        for (uint64_t k = 0; k < n; ++k) at.push_back(size_t(number(o, wide_)));
    }
    static uint64_t number(In& i, int bytes) { uint64_t v = 0; while (bytes--) v = v << 8 | i.u8(); return v; }
    Node get(int k) const {
        if (k < 0 || size_t(k) >= at.size()) throw Broken();
        In i(s, at[size_t(k)], s.size());
        Node n;
        const int m = int(i.u8()), kind = m >> 4;
        uint64_t len = m & 15;
        if (kind == 0) { n.kind = m == 8 || m == 9 ? 1 : 0; n.number = m == 9; return n; }
        if (kind == 1) { n.kind = 1; n.number = double(int64_t(number(i, 1 << (len & 3)))); return n; }
        if (kind == 2) { n.kind = 1; if (len == 2) { const uint32_t v = i.u32(); float f; memcpy(&f, &v, 4); n.number = f; } else n.number = i.f64(); return n; }
        if (kind == 3) { n.kind = 1; n.number = i.f64(); return n; }
        if (kind == 8) { n.kind = 3; n.number = double(number(i, int(len) + 1)); return n; }
        if (len == 15) { const int w = int(i.u8()); if (w >> 4 != 1) throw Broken(); len = number(i, 1 << (w & 3)); }
        if (len > s.size()) throw Broken();
        if (kind == 4) { n.kind = 6; n.text = i.text(size_t(len)); }
        else if (kind == 5) { n.kind = 2; n.text = i.text(size_t(len)); }
        else if (kind == 6) { n.kind = 2; const std::string t = i.text(size_t(len) * 2); n.text = utf8(from_be(t.data(), size_t(len))); }
        else if (kind == 10 || kind == 12) { n.kind = 4; while (len--) n.items.push_back(int(number(i, ref))); }
        else if (kind == 13) { n.kind = 5; for (uint64_t k2 = 0; k2 < len; ++k2) n.keys.push_back(int(number(i, ref))); while (len--) n.items.push_back(int(number(i, ref))); }
        return n;
    }
    std::map<std::string, Node> table(int k) const { std::map<std::string, Node> r; const Node n = get(k); if (n.kind != 5) throw Broken(); for (size_t i = 0; i < n.keys.size(); ++i) r[get(n.keys[i]).text] = get(n.items[i]); return r; }
};
struct Settings {       // a keyed archive's main object, one level deep
    std::map<std::string, Plist::Node> v;
    explicit Settings(const std::string& file) {
        const Plist p(file);
        const auto root = p.table(p.top);
        const auto objects = root.find("$objects");
        if (objects == root.end() || objects->second.kind != 4) throw Broken();
        const auto& all = objects->second.items;
        const auto object = [&](double uid) { if (uid < 0 || uid >= double(all.size())) throw Broken(); return all[size_t(uid)]; };
        const auto it = root.find("$top");
        if (it == root.end() || it->second.kind != 5 || it->second.items.empty()) throw Broken();
        v = p.table(object(p.get(it->second.items[0]).number));
        for (auto& e : v) if (e.second.kind == 3) { Plist::Node n = p.get(object(e.second.number)); if (n.kind == 5) for (size_t i = 0; i < n.keys.size(); ++i) if (p.get(n.keys[i]).text == "NS.string") { n = p.get(n.items[i]); break; } if (n.text == "$null") n = {}; e.second = n; }
    }
    double get(const char* k, double other = 0) const { auto i = v.find(k); return i == v.end() || i->second.kind != 1 ? other : i->second.number; }
    std::string text(const char* k) const { auto i = v.find(k); return i == v.end() || i->second.kind != 2 ? "" : i->second.text; }
};
bool ends(const std::string& s, const char* e) { const size_t n = strlen(e); return s.size() >= n && !s.compare(s.size() - n, n, e); }
}  // namespace

const wchar_t* from_procreate(const std::string& file, const std::wstring& title, const Decode& png, std::vector<Brush>* out) {
    std::vector<pack::Entry> all;
    if (!pack::read(file, &all)) return L"文件不完整或者不是 Procreate 笔刷";
    std::map<std::string, const std::string*> by;
    std::vector<std::string> dirs;
    for (const auto& e : all) {
        by[e.name] = &e.data;
        if (ends(e.name, "Brush.archive")) { const std::string d = e.name.substr(0, e.name.size() - 13); if (d.empty() || d.find('/') == d.size() - 1) dirs.push_back(d); }     // not the second one of a dual brush
    }
    // A set says in which order.
    if (by.count("brushset.plist")) try {
        const Plist p(*by["brushset.plist"]);
        const auto t = p.table(p.top);
        std::map<std::string, int> place;
        const auto l = t.find("brushes");
        if (l != t.end()) for (int k : l->second.items) place.emplace(p.get(k).text + "/", int(place.size()));
        std::stable_sort(dirs.begin(), dirs.end(), [&](const std::string& a, const std::string& b) { const auto i = place.find(a), j = place.find(b); return (i == place.end() ? 1 << 30 : i->second) < (j == place.end() ? 1 << 30 : j->second); });
    } catch (Broken) {}
    int without = 0;
    for (const std::string& d : dirs) try {
        const Settings s(*by[d + "Brush.archive"]);
        Brush b;
        b.name = wide(s.text("name"));
        if (b.name.empty()) b.name = title;
        Picture p;
        const auto image = [&](const char* name) { const auto i = by.find(d + name); return i != by.end() && png(*i->second, &p); };
        if (image("Shape.png")) b.tip = trim(paint_of(p, s.get("shapeInverted") == 0));
        else if (!s.text("bundledShapePath").empty()) { ++without; continue; }         // a picture that only the app has
        if (image("Grain.png")) { b.paper = paint_of(p, s.get("textureInverted") == 0); b.paper_strength = clamp(s.get("grainDepth", 1) * 100, 0, 100); b.paper_scale = clamp(s.get("textureScale", 1) * 100, 1, 1000); settle(&b); }
        const double most = clamp(s.get("maxSize", .32), .01, 10);
        b.size = clamp(most * clamp(s.get("paintSize", .25), .05, 1) * 200, 1, 2000);
        const double ps = s.get("dynamicsPressureSize"), po = s.get("dynamicsPressureOpacity");
        if (ps > 0) b.min_size = clamp((1 - ps) * 100, 0, 100);
        if (po > 0) b.min_density = clamp((1 - po) * 100, 0, 100);
        b.spacing = clamp(s.get("plotSpacing") * 100, 2, 1000);
        b.scatter = clamp(fabs(s.get("plotJitter")) * 100, 0, 1000);
        b.size_jitter = clamp(s.get("dynamicsJitterSize") * 100, 0, 100);
        b.angle_jitter = clamp(fabs(s.get("shapeScatter")) / 3.14159265 * 100, 0, 100);
        const double turn = s.get("shapeRotation");
        b.follow = s.get("shapeAzimuth") ? 2 : fabs(turn) > .01 ? 1 : 0;
        b.density = clamp(s.get("paintOpacity", 1) * s.get("maxOpacity", 1) * s.get("dynamicsGlazedFlow", 1) * 100, 5, 100);
        b.mix = clamp(s.get("dynamicsLoad") > 0 ? s.get("dynamicsMix") * 100 : 0, 0, 100);
        out->push_back(b);
    } catch (Broken) {}
    return !out->empty() ? nullptr : without ? L"这些笔刷用的是 Procreate 自带的图案，文件里没有图片，导不进来" : L"里面没有能用的笔刷";
}

// ---- Clip Studio: a database. The reader is the one that comes with Windows.
namespace {
struct Sql {
    int (*open)(const char*, void**, int, const char*);
    int (*close)(void*);
    int (*prepare)(void*, const char*, int, void**, const char**);
    int (*step)(void*);
    int (*finish)(void*);
    int (*count)(void*);
    const char* (*name)(void*, int);
    int (*type)(void*, int);
    double (*real)(void*, int);
    int64_t (*whole)(void*, int);
    const void* (*blob)(void*, int);
    int (*bytes)(void*, int);
    int (*bind)(void*, int, int64_t);
    static const Sql* get() {
        static Sql s;
        static const bool ok = [] {
            HMODULE m = LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!m) return false;
            bool all = true;
            const auto f = [&](const char* n, auto* to) { void* p = reinterpret_cast<void*>(GetProcAddress(m, n)); all &= p != nullptr; memcpy(to, &p, sizeof p); };
            f("sqlite3_open_v2", &s.open); f("sqlite3_close", &s.close); f("sqlite3_prepare_v2", &s.prepare); f("sqlite3_step", &s.step); f("sqlite3_finalize", &s.finish);
            f("sqlite3_column_count", &s.count); f("sqlite3_column_name", &s.name); f("sqlite3_column_type", &s.type); f("sqlite3_column_double", &s.real); f("sqlite3_column_int64", &s.whole);
            f("sqlite3_column_blob", &s.blob); f("sqlite3_column_bytes", &s.bytes); f("sqlite3_bind_int64", &s.bind);
            return all;
        }();
        return ok ? &s : nullptr;
    }
};
struct Cell { double number = 0; std::string data; bool has = false; };
using Row = std::map<std::string, Cell>;
struct Base {
    const Sql* q = Sql::get();
    void* db = nullptr;
    ~Base() { if (db) q->close(db); }
    std::vector<Row> rows(const std::string& what, int64_t arg = -1) const {
        std::vector<Row> out;
        void* st = nullptr;
        if (q->prepare(db, what.c_str(), -1, &st, nullptr)) return out;
        if (arg >= 0) q->bind(st, 1, arg);
        while (q->step(st) == 100) {
            Row r;
            for (int i = 0; i < q->count(st); ++i) {
                const int t = q->type(st, i);
                Cell c;
                c.has = t != 5;
                if (t == 1 || t == 2) c.number = q->real(st, i);
                else if (c.has) { const int n = q->bytes(st, i); const void* p = q->blob(st, i); if (p && n > 0) c.data.assign(static_cast<const char*>(p), size_t(n)); }
                r[q->name(st, i)] = std::move(c);
            }
            out.push_back(std::move(r));
        }
        q->finish(st);
        return out;
    }
};
std::string from_tar(const std::string& t, const char* ending) {
    for (size_t at = 0; at + 512 <= t.size() && t[at];) {
        const std::string name = std::string(t.data() + at, 100).c_str();
        const size_t n = strtoul(std::string(t.data() + at + 124, 12).c_str(), nullptr, 8);
        if (n > t.size() || at + 512 + n > t.size()) break;
        if (ends(name, ending)) return t.substr(at + 512, n);
        at += 512 + ((n + 511) & ~size_t(511));
    }
    return "";
}
// A material's full picture (data/material_0.layer): a database again, whose first page is scrambled. The pages
// after it are plain, so they are searched for rows with six columns that hold a picture's description and its blocks.
struct Layer {
    const std::string& f;
    std::string body;
    static constexpr int SCRAMBLED = 5120, BLOCK = 256, NAME = 19;         // NAME: letters of "BlockDataBeginChunk"
    size_t page = 0;
    explicit Layer(const std::string& s) : f(s) {}
    uint32_t be(const std::string& s, size_t at, int n = 4) const { In i(s, at, s.size()); return n == 4 ? i.u32() : i.u16(); }
    uint64_t number(const std::string& s, size_t* at) const {
        uint64_t v = 0;
        for (int i = 0; i < 9; ++i) { if (*at >= s.size()) throw Broken(); const uint8_t b = uint8_t(s[(*at)++]); if (i == 8) return v << 8 | b; v = v << 7 | (b & 127); if (!(b & 128)) break; }
        return v;
    }
    std::string row(size_t start, size_t cell) const {
        size_t at = start + cell;
        const uint64_t total = number(body, &at);
        number(body, &at);
        if (!total || total > body.size()) throw Broken();
        const uint64_t most = page - 35;
        if (total <= most) return body.substr(at, size_t(total));
        const uint64_t least = (page - 12) * 32 / 255 - 23, fits = least + (total - least) % (page - 4), local = fits <= most ? fits : least;
        std::string r = body.substr(at, size_t(local));
        uint32_t next = be(body, at + size_t(local));
        while (r.size() < total) {
            const int64_t p = (int64_t(next) - 1) * int64_t(page) - SCRAMBLED;
            if (!next || p < 0 || size_t(p) + 4 > body.size()) throw Broken();
            const size_t n = std::min(page - 4, size_t(total) - r.size());
            if (size_t(p) + 4 + n > body.size()) throw Broken();
            r.append(body, size_t(p) + 4, n);
            next = be(body, size_t(p));
        }
        return r;
    }
    bool picture(const std::string& r, Picture* to) const {
        size_t at = 0;
        const uint64_t head = number(r, &at);
        size_t value = size_t(head);
        std::vector<std::pair<size_t, size_t>> part;
        std::vector<bool> is_blob;
        while (at < head) {
            const uint64_t t = number(r, &at);
            const size_t n = t >= 12 ? size_t((t - 12) / 2) : t == 6 || t == 7 ? 8 : t == 5 ? 6 : t <= 4 ? size_t(t) : 0;
            part.push_back({value, n});
            is_blob.push_back(t >= 12 && t % 2 == 0);
            value += n;
        }
        if (part.size() != 6 || value != r.size() || !is_blob[4] || !is_blob[5]) return false;
        const std::string about = r.substr(part[4].first, part[4].second), blocks = r.substr(part[5].first, part[5].second);
        if (about.size() < 16 || be(about, 0) != 16) return false;
        size_t section = 16, parameter = 0, colour = 0;
        for (int i = 0; i < 3; ++i) {
            const uint32_t n = be(about, section);
            if (n < 1 || n > 32) return false;
            const std::string raw = In(about, section + 4, about.size()).text(size_t(n) * 2);
            const std::wstring name = from_be(raw.data(), n);
            if (name == L"Parameter") parameter = section + 4 + n * 2;
            if (name == L"InitColor") colour = section + 4 + n * 2;
            section += be(about, size_t(4 + i * 4));
        }
        if (!parameter) return false;
        const int w = int(be(about, parameter)), h = int(be(about, parameter + 4)), cols = int(be(about, parameter + 8)), mode = int(be(about, parameter + 16));
        if (w < 1 || h < 1 || w > 8192 || h > 8192 || int64_t(w) * h > (1 << 26) || cols != (w + BLOCK - 1) / BLOCK) return false;
        uint32_t fill = 0;
        if (colour && colour + 12 <= about.size() && be(about, colour + 4)) { fill = be(about, colour + 8); fill = fill >> 8 | fill << 24; }
        to->w = w; to->h = h;
        to->argb.assign(size_t(w) * size_t(h), fill >> 24 ? fill : 0);
        bool any = false;
        constexpr size_t A = size_t(BLOCK) * BLOCK;
        for (size_t o = 0; o + 8 <= blocks.size();) {
            const size_t n = be(blocks, o), s = o + 8 + NAME * 2;
            if (be(blocks, o + 4) != NAME || n < 8 + NAME * 2 + 20 || n > blocks.size() - o) break;
            o += n;
            const uint32_t index = be(blocks, s), size = be(blocks, s + 4);
            if (!be(blocks, s + 16) || index >= uint32_t(cols * ((h + BLOCK - 1) / BLOCK))) continue;
            In l(blocks, s + 24, o);
            const uint8_t* p = l.take(4);
            const size_t len = p[0] | size_t(p[1]) << 8 | size_t(p[2]) << 16 | size_t(p[3]) << 24;
            std::string raw;
            if (!pack::unzlib(l.take(len), len, 1 << 20, &raw) || raw.size() != size) continue;
            const auto v = [&](size_t i) { return uint32_t(uint8_t(raw[i])); };
            const auto bit = [&](size_t from, size_t i) { return uint8_t(raw[from + i / 8]) >> (7 - i % 8) & 1 ? 255u : 0u; };
            // colours and how solid; grey; two bits; only how solid; one bit
            const int kind = size == 327680 && mode == 0x21 ? 0 : size == 131072 && mode == 0x11 ? 1 : size == 16384 && mode == 0x11 ? 2 : size == 65536 && mode == 1 ? 3 : size == 8192 && mode == 1 ? 4 : -1;
            if (kind < 0) return false;
            any = true;
            const int x0 = int(index % uint32_t(cols)) * BLOCK, y0 = int(index / uint32_t(cols)) * BLOCK;
            for (int y = 0; y < BLOCK && y0 + y < h; ++y) for (int x = 0; x < BLOCK && x0 + x < w; ++x) {
                const size_t i = size_t(y) * BLOCK + size_t(x);
                uint32_t c = 0;
                if (kind == 0) c = v(i) << 24 | v(A + i * 4 + 2) << 16 | v(A + i * 4 + 1) << 8 | v(A + i * 4);
                if (kind == 1) c = v(i) << 24 | v(A + i) * 0x010101;
                if (kind == 2) c = bit(0, i) << 24 | bit(A / 8, i) * 0x010101;
                if (kind == 3) c = v(i) << 24;
                if (kind == 4) c = bit(0, i) << 24;
                to->argb[size_t(y0 + y) * size_t(w) + size_t(x0 + x)] = c;
            }
        }
        return any || fill >> 24;
    }
    bool read(Picture* best) {
        if (f.size() < 24 || f.compare(0, 4, "\x89" "C2F")) return false;
        int chunk = 0;
        for (size_t o = 8; o + 12 <= f.size();) {
            const auto* p = reinterpret_cast<const uint8_t*>(f.data()) + o;
            const size_t n = p[0] | size_t(p[1]) << 8 | size_t(p[2]) << 16 | size_t(p[3]) << 24;
            if (n > f.size() - o - 12) return false;
            if (!f.compare(o + 4, 4, "dATA") && chunk++ == 1) { if (n < 2) return false; body = f.substr(o + 10, n - 2); break; }
            o += 12 + n;
        }
        for (size_t size : {4096, 1024, 2048, 8192, 16384, 512}) {
            page = size;
            for (size_t k = 1; k <= (body.size() + SCRAMBLED) / page; ++k) {
                const int64_t start = (int64_t(k) - 1) * int64_t(page) - SCRAMBLED;
                if (start < 0 || size_t(start) + page > body.size() || body[size_t(start)] != 0x0d) continue;
                const uint32_t cells = be(body, size_t(start) + 3, 2);
                if (8 + size_t(cells) * 2 > page) continue;
                for (uint32_t c = 0; c < cells; ++c) try {
                    Picture p;
                    if (picture(row(size_t(start), be(body, size_t(start) + 8 + c * 2, 2)), &p) && p.argb.size() > best->argb.size()) *best = std::move(p);
                } catch (Broken) {}
            }
            if (!best->argb.empty()) return true;
        }
        return false;
    }
};
struct Effect { bool pressure = false; double least = 100; };       // what the pen does to a value
Effect effect(const Cell& c) {
    Effect e;
    if (c.data.size() < 40) return e;
    try { In i(c.data, 0, c.data.size()); i.u32(); i.u32(); e.pressure = i.u32() & 0x10; e.least = clamp(i.u32(), 0, 100); } catch (Broken) {}
    return e;
}
}  // namespace

const wchar_t* from_csp(const std::wstring& path, const Decode& png, std::vector<Brush>* out) {
    Base b;
    if (!b.q) return L"这台电脑的 Windows 太旧，读不了 Clip Studio 的笔刷";
    if (b.q->open(utf8(path).c_str(), &b.db, 1, nullptr)) return L"文件打不开，或者不是 Clip Studio 的笔刷";
    // The order of a group: first child, then the next one, and so on. What the links miss follows.
    const std::vector<Row> nodes = b.rows("SELECT NodeName, NodeUuid, NodeNextUuid, NodeFirstChildUuid, NodeVariantID FROM Node ORDER BY _PW_ID");
    std::map<std::string, size_t> by;
    std::set<std::string> linked;
    for (size_t i = 0; i < nodes.size(); ++i) { const Row& n = nodes[i]; if (n.at("NodeUuid").data.size() > 1) by[n.at("NodeUuid").data] = i; linked.insert(n.at("NodeNextUuid").data); linked.insert(n.at("NodeFirstChildUuid").data); }
    std::vector<std::pair<size_t, std::wstring>> tools;
    std::set<size_t> been;
    std::function<void(size_t, std::wstring)> walk = [&](size_t i, std::wstring in) {
        for (;;) {
            if (!been.insert(i).second) return;
            const Row& n = nodes[i];
            const auto child = by.find(n.at("NodeFirstChildUuid").data);
            if (child != by.end()) { const std::wstring name = wide(n.at("NodeName").data); walk(child->second, name.empty() ? in : name); }
            else if (n.at("NodeVariantID").number > 0) tools.push_back({i, in});
            const auto next = by.find(n.at("NodeNextUuid").data);
            if (next == by.end()) return;
            i = next->second;
        }
    };
    for (size_t i = 0; i < nodes.size(); ++i) if (!linked.count(nodes[i].at("NodeUuid").data)) walk(i, L"");
    for (size_t i = 0; i < nodes.size(); ++i) walk(i, L"");
    const std::vector<Row> files = b.rows("SELECT _PW_ID AS id, OriginalPath FROM MaterialFile WHERE FileData IS NOT NULL ORDER BY _PW_ID");
    std::map<int64_t, Picture> pictures;
    const auto picture = [&](const Cell& ref) -> const Picture* {      // the first one that is named in there
        size_t best = std::string::npos;
        int64_t id = 0;
        for (const Row& f : files) {
            const std::string p = f.at("OriginalPath").data;
            if (p.empty()) continue;
            std::string be, le;
            for (wchar_t c : wide(p)) { be += char(c >> 8); be += char(c); le += char(c); le += char(c >> 8); }
            for (const std::string& t : {p, be, le}) { const size_t at = ref.data.find(t); if (at < best) { best = at; id = int64_t(f.at("id").number); } }
        }
        if (best == std::string::npos) return nullptr;
        if (!pictures.count(id)) {
            Picture& p = pictures[id];
            const auto data = b.rows("SELECT FileData FROM MaterialFile WHERE _PW_ID=?", id);
            if (!data.empty()) {
                const std::string& tar = data[0].at("FileData").data;
                const std::string layer = from_tar(tar, ".layer");
                try { if (!Layer(layer).read(&p)) p = {}; } catch (Broken) { p = {}; }
                if (p.argb.empty()) { const std::string small = from_tar(tar, "thumbnail/thumbnail.png"); if (small.empty() || !png(small, &p)) p = {}; }
            }
        }
        const Picture& p = pictures[id];
        return p.argb.empty() ? nullptr : &p;
    };
    for (const auto& t : tools) {
        const Row& n = nodes[t.first];
        const std::vector<Row> v = b.rows("SELECT * FROM Variant WHERE VariantID=? LIMIT 1", int64_t(n.at("NodeVariantID").number));
        if (v.empty()) continue;
        const auto cell = [&](const char* k) -> const Cell& { static const Cell none; auto i = v[0].find(k); return i == v[0].end() ? none : i->second; };
        const auto num = [&](const char* k, double other) { const Cell& c = cell(k); return c.has && c.data.empty() ? c.number : other; };
        if (!cell("BrushSize").has) continue;           // not a brush: a ruler, a fill tool ...
        Brush r;
        r.name = wide(n.at("NodeName").data);
        r.group = t.second;
        const auto pixels = [](double x, double unit) { return unit == 2 ? x * 13.78 : x; };        // millimetres, on a canvas of 350 dpi
        r.size = clamp(pixels(num("BrushSize", 30), num("BrushSizeUnit", 0)), .5, 5000);
        if (num("BrushUsePatternImage", 0)) if (const Picture* p = picture(cell("BrushPatternImageArray"))) r.tip = trim(paint_of(*p, false));
        const Effect es = effect(cell("BrushSizeEffector")), eo = effect(cell("BrushOpacityEffector")), ef = effect(cell("BrushFlowEffector"));
        if (es.pressure) r.min_size = es.least;
        if (eo.pressure || ef.pressure) r.min_density = std::min(eo.pressure ? eo.least : 100, ef.pressure ? ef.least : 100);
        r.density = clamp(num("Opacity", 100) * num("BrushFlow", 100) / 100, 1, 100);
        r.hardness = clamp(num("BrushHardness", 100), 0, 100);
        const int gap = int(num("BrushAutoIntervalType", 0));
        r.spacing = gap == 1 ? 25 : gap == 2 ? 10 : gap == 3 ? 5 : clamp(num("BrushInterval", 12), 1, 1000);
        const bool spray = num("BrushUseSpray", 0) != 0;
        const int turn = int(num(spray ? "BrushRotationEffectorInSpray" : "BrushRotationEffector", 0));
        r.angle = num(spray ? "BrushRotationInSpray" : "BrushRotation", 0);
        r.angle_jitter = turn & 0x80 ? clamp(num(spray ? "BrushRotationRandomInSpray" : "BrushRotationRandomScale", 0), 0, 100) : 0;
        r.follow = turn & 0x01 ? 1 : turn & 0x30 ? 2 : 0;
        if (spray) {
            // A cloud of particles: SAI2 scatters each one across the brush instead.
            const double grain = clamp(pixels(num("BrushSpraySize", 10), num("BrushSpraySizeUnit", 0)), .5, 5000);
            r.scatter = clamp(r.size / grain * 50, 0, 1000);
            r.spacing = clamp(r.size / grain * 50 / clamp(num("BrushSprayDensity", 1), 1, 100), 1, 1000);
            r.size = grain;
        }
        if (const Picture* p = cell("TextureImage").data.size() > 8 ? picture(cell("TextureImage")) : nullptr) {
            r.paper = paint_of(*p, false);
            r.paper_strength = clamp(num("TextureDensity", 50), 0, 100);
            r.paper_scale = clamp(num("TextureScale2", 100), 1, 1000);
            if (num("TextureReverseDensity", 0)) for (uint8_t& c : r.paper.px) c = uint8_t(255 - c);
            settle(&r);
        }
        if (num("BrushUseWaterColor", 0) || num("BrushUseWaterColor2", 0) || num("BrushWaterColor", 0)) r.mix = clamp(100 - num("BrushMixColor", 50), 0, 100);
        r.eraser = int(num("CompositeMode", 0)) == 36;
        out->push_back(r);
    }
    return out->empty() ? L"里面没有画笔（油漆桶、选区这类工具导不进来）" : nullptr;
}

// ---- for SAI2
Gray fit(const Gray& g, bool square) {
    if (g.empty()) return g;
    const double k = std::min(1.0, double(MOST_SIDE) / std::max(g.w, g.h));
    const int w = std::max(1, int(g.w * k + .5)), h = std::max(1, int(g.h * k + .5)), side = std::max(w, h), W = square ? side : w, H = square ? side : h, dx = (W - w) / 2, dy = (H - h) / 2;
    Gray t{W, H, std::vector<uint8_t>(size_t(W) * size_t(H))};
    const Gray in = resize(g, w, h);
    for (int y = 0; y < h; ++y) memcpy(&t.px[size_t(y + dy) * size_t(W) + size_t(dx)], &in.px[size_t(y) * size_t(w)], size_t(w));
    return t;
}
std::string bmp(const Gray& g) {
    const int row = (g.w + 3) / 4 * 4;
    std::string f(1078 + size_t(row) * size_t(g.h), 0);
    const auto n = [&](size_t at, uint32_t v, int bytes = 4) { for (int i = 0; i < bytes; ++i) f[at + size_t(i)] = char(v >> (8 * i)); };
    f[0] = 'B'; f[1] = 'M';
    n(2, uint32_t(f.size())); n(10, 1078); n(14, 40); n(18, uint32_t(g.w)); n(22, uint32_t(g.h)); n(26, 1, 2); n(28, 8, 2); n(34, uint32_t(row * g.h)); n(38, 2834); n(42, 2834);
    for (uint32_t i = 0; i < 256; ++i) n(54 + i * 4, i * 0x010101);
    for (int y = 0; y < g.h; ++y) memcpy(&f[1078 + size_t(g.h - 1 - y) * size_t(row)], &g.px[size_t(y) * size_t(g.w)], size_t(g.w));
    return f;
}
bool read_bmp(const std::string& f, Gray* g) {
    const auto n = [&](size_t at, int bytes = 4) { uint32_t v = 0; for (int i = 0; i < bytes; ++i) v |= uint32_t(uint8_t(f[at + size_t(i)])) << (8 * i); return v; };
    if (f.size() < 54 || f[0] != 'B' || f[1] != 'M' || n(30)) return false;
    const int w = int(n(18)), hh = int(n(22)), h = hh < 0 ? -hh : hh, bits = int(n(28, 2));
    const size_t from = n(10), row = (size_t(w) * size_t(bits) + 31) / 32 * 4, table = 14 + size_t(n(14));
    if (w < 1 || h < 1 || w > 8192 || h > 8192 || (bits != 8 && bits != 24) || from > f.size() || row * size_t(h) > f.size() - from || (bits == 8 && table + 1024 > from)) return false;
    *g = {w, h, std::vector<uint8_t>(size_t(w) * size_t(h))};
    const auto light = [&](size_t at) { return uint8_t((uint8_t(f[at]) * 29 + uint8_t(f[at + 1]) * 150 + uint8_t(f[at + 2]) * 77) >> 8); };
    uint8_t shade[256];
    if (bits == 8) for (size_t i = 0; i < 256; ++i) shade[i] = light(table + i * 4);
    for (int y = 0; y < h; ++y) {
        const size_t at = from + size_t(hh < 0 ? y : h - 1 - y) * row;
        for (int x = 0; x < w; ++x) g->px[size_t(y) * size_t(w) + size_t(x)] = bits == 8 ? shade[uint8_t(f[at + size_t(x)])] : light(at + size_t(x) * 3);
    }
    return true;
}
std::string tool(const Brush& b, const std::string& tip, const std::string& paper) {
    std::string s;
    const auto line = [&](const char* k, double v) { s += std::string(k) + "=I:" + std::to_string(int(floor(v + .5))) + "\n"; };
    std::wstring name;
    for (wchar_t c : b.name) if (c >= 32) name += c;
    std::wstring first, second;
    toolbox::two_lines(name, &first, &second);
    s += std::string("tidstr=S:") + (b.eraser ? "eraser" : b.mix > 0 ? "brush" : "pencil") + "\nxidstr=S:\nvkc=I:0\ntabflt=I:0\ntfmode=I:0\nbzintf=I:1\nname=U:" + utf8(first) + "\naddt=U:" + utf8(second) + "\n.\nmodstr=I:1836216174\nwavno=I:4\n";
    const double size = clamp(b.size, .5, 5000);
    const int scale = size <= 500 ? 1 : size <= 2500 ? 5 : 10;         // which of SAI2's ranges the slider shows
    line("curszscl", scale); line("cursize", size * 10); line("minsize", b.min_size < 99.5 ? b.min_size : 0); line("curdens", b.density); line("mindens", b.min_density < 99.5 ? b.min_density : 0);
    line("fomgid", 0); line("fomcat", tip.empty() ? 0 : 3); s += "fomnam=U:" + tip + "\n";
    line("scatden", 100); line("scatanc", tip.empty() ? 1 : b.follow);
    double a = fmod(b.angle, 360);
    if (a > 180) a -= 360;
    if (a < -180) a += 360;
    line("scatang", a); line("scatanj", b.angle_jitter); line("scatscl", 100); line("scatszj", b.size_jitter); line("scatspc", clamp(b.spacing, paper.empty() ? 1 : 5, 1000)); line("scatsct", b.scatter); line("scathqsf", 1);
    line("texgid", 0); line("texcat", paper.empty() ? 0 : 2); s += "texnam=U:" + paper + "\n";
    // In SAI2 the dabs of a stroke fill up a weak texture: below 70 % or so nothing of it is left.
    line("texval", b.paper_strength > 0 ? 100 * pow(clamp(b.paper_strength, 1, 100) / 100, .15) : 0); line("texscl", clamp(b.paper_scale, 10, 1000)); line("texscr", 0); line("texinvf", 0); line("texivtf", 1);
    if (b.mix > 0 && !b.eraser) { line("blend", b.mix); line("dilution", 0); line("persist", 0); line("keepaf", 0); line("blurthres", 50); line("blprsf", 0); line("dlprsf", 0); line("blsens", 100); }
    line("hardness", b.hardness); line("densamp", 0); line("v1dnprsf", 0); line("flattenf", 1);
    line("szprsf", b.min_size < 99.5); line("dnprsf", b.min_density < 99.5); line("szsens", 100); line("dnsens", 100);
    line("sbpos_patlist", 0); line("previewbg", 0); line("showf_fom", tip.empty() ? 0 : 1); line("showf_tex", paper.empty() ? 0 : 1);
    return s + ".\n.\n.\n--EOF--\n";
}
}  // namespace brushes
