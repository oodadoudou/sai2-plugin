#include "model_in.h"
#include <string.h>
#include <algorithm>
#include <map>
#include <memory>

namespace clay {
bool inflate(const char* data, size_t size, size_t expected, std::string* out) {
    const uint8_t* const d = reinterpret_cast<const uint8_t*>(data);
    size_t at = 2, bit = 0;
    out->clear();
    if (size < 6 || (d[0] & 15) != 8 || expected > (size_t(1) << 30)) return false;
    out->reserve(expected);
    bool bad = false;
    const auto bits = [&](int n) { int v = 0; for (int i = 0; i < n; ++i) { if (at >= size) { bad = true; return 0; } v |= (d[at] >> bit & 1) << i; if (++bit == 8) { bit = 0; ++at; } } return v; };
    struct Codes { uint16_t count[16] = {}, symbol[320] = {}; };
    const auto lay = [](Codes* c, const uint8_t* length, int n) {
        memset(c, 0, sizeof *c);
        for (int i = 0; i < n; ++i) ++c->count[length[i]];
        c->count[0] = 0;
        uint16_t from[16] = {};
        for (int i = 1; i < 15; ++i) from[i + 1] = uint16_t(from[i] + c->count[i]);
        for (int i = 0; i < n; ++i) if (length[i]) c->symbol[from[length[i]]++] = uint16_t(i);
    };
    const auto next = [&](const Codes& c) {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l) {
            code |= bits(1);
            const int n = c.count[l];
            if (bad) return -1;
            if (code - n < first) return int(c.symbol[index + code - first]);
            index += n; first = (first + n) << 1; code <<= 1;
        }
        bad = true;
        return -1;
    };
    static const uint16_t LONG[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}, FAR_[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t MORE[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0}, FURTHER[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (bool last = false; !last && !bad;) {
        last = bits(1) != 0;
        const int kind = bits(2);
        if (kind == 0) {
            if (bit) { bit = 0; ++at; }
            if (at + 4 > size) return false;
            const size_t n = d[at] | size_t(d[at + 1]) << 8;
            at += 4;
            if (at + n > size || out->size() + n > expected) return false;
            out->append(data + at, n);
            at += n;
            continue;
        }
        if (kind == 3) return false;
        Codes letters, ways;
        uint8_t length[320] = {};
        if (kind == 1) {
            for (int i = 0; i < 288; ++i) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            lay(&letters, length, 288);
            for (int i = 0; i < 30; ++i) length[i] = 5;
            lay(&ways, length, 30);
        } else {
            static const uint8_t ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            const int a = bits(5) + 257, b = bits(5) + 1, c = bits(4) + 4;
            for (int i = 0; i < c; ++i) length[ORDER[i]] = uint8_t(bits(3));
            Codes small;
            lay(&small, length, 19);
            memset(length, 0, sizeof length);
            for (int i = 0; i < a + b && !bad;) {
                const int s = next(small);
                if (s < 0) return false;
                if (s < 16) { length[i++] = uint8_t(s); continue; }
                if (s == 16 && !i) return false;
                const uint8_t what = s == 16 ? length[i - 1] : 0;
                int n = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
                if (i + n > a + b) return false;
                while (n--) length[i++] = what;
            }
            uint8_t second[32] = {};
            memcpy(second, length + a, size_t(b));
            memset(length + a, 0, sizeof length - size_t(a));
            lay(&letters, length, a);
            lay(&ways, second, b);
        }
        for (;;) {
            const int s = next(letters);
            if (bad || s < 0) return false;
            if (s == 256) break;
            if (s < 256) { if (out->size() >= expected) return false; *out += char(s); continue; }
            if (s > 285) return false;
            const size_t n = LONG[s - 257] + size_t(bits(MORE[s - 257]));
            const int w = next(ways);
            if (w < 0 || w > 29) return false;
            const size_t far_ = FAR_[w] + size_t(bits(FURTHER[w]));
            if (bad || far_ > out->size() || out->size() + n > expected) return false;
            for (size_t i = 0; i < n; ++i) *out += (*out)[out->size() - far_];
        }
    }
    return !bad && out->size() == expected;
}

namespace {
struct Lump { std::vector<V> p; std::vector<uint32_t> color, tri; };
template <class T> bool pick(const std::string& d, size_t at, T* v) { if (at + sizeof(T) > d.size()) return false; memcpy(v, d.data() + at, sizeof(T)); return true; }
uint32_t rgb(float r, float g, float b) { const auto c = [](float v) { return uint32_t(std::min(1.0f, std::max(0.0f, v)) * 255 + 0.5f); }; return c(r) << 16 | c(g) << 8 | c(b); }
float bright(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f; }

Came gather(std::vector<Lump>&& in, Mesh* out, int* holes) {
    size_t all = 0;
    Box b;
    for (Lump& l : in) {
        for (uint32_t i : l.tri) { if (i >= l.p.size()) return STRANGE; const V v = l.p[i]; if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return STRANGE; b.add(v); }
        all += l.tri.size() / 3;
    }
    if (!all) return STRANGE;
    if (all > MOST) return HUGE_;
    const float longest = std::max({b.hi.x - b.lo.x, b.hi.y - b.lo.y, b.hi.z - b.lo.z});
    if (!(longest > 0) || !std::isfinite(longest)) return STRANGE;
    const V mid = (b.lo + b.hi) * 0.5f;
    in.erase(std::remove_if(in.begin(), in.end(), [](const Lump& l) { return l.tri.empty(); }), in.end());
    if (in.size() > 60) {
        for (size_t k = 1; k < in.size(); ++k) {
            const uint32_t base = uint32_t(in[0].p.size());
            in[0].p.insert(in[0].p.end(), in[k].p.begin(), in[k].p.end());
            in[0].color.insert(in[0].color.end(), in[k].color.begin(), in[k].color.end());
            for (uint32_t i : in[k].tri) in[0].tri.push_back(i + base);
        }
        in.resize(1);
    }
    std::vector<Piece> pieces;
    int closed = 0;
    for (Lump& l : in) {
        Mesh m;
        std::vector<uint32_t> order(l.p.size()), to(l.p.size());
        for (size_t i = 0; i < l.p.size(); ++i) { l.p[i] = (l.p[i] - mid) * (2 / longest); order[i] = uint32_t(i); }
        const auto less = [&](uint32_t i, uint32_t j) { const V &a = l.p[i], &c = l.p[j]; return a.x != c.x ? a.x < c.x : a.y != c.y ? a.y < c.y : a.z != c.z ? a.z < c.z : i < j; };
        std::sort(order.begin(), order.end(), less);
        for (size_t i = 0; i < order.size(); ++i) {
            to[order[i]] = order[i];
            for (size_t j = i; j-- > 0 && l.p[order[i]].x - l.p[order[j]].x < 3e-6f && i - j < 400;) if (to[order[j]] == order[j] && length(l.p[order[j]] - l.p[order[i]]) < 3e-6f) { to[order[i]] = order[j]; break; }
        }
        double volume = 0;
        for (size_t t = 0; t + 2 < l.tri.size(); t += 3) {
            const uint32_t q[3] = {to[l.tri[t]], to[l.tri[t + 1]], to[l.tri[t + 2]]};
            if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2]) continue;
            volume += double(dot(l.p[q[0]], cross(l.p[q[1]], l.p[q[2]])));
            m.tri.insert(m.tri.end(), q, q + 3);
        }
        if (m.tri.empty()) continue;
        m.p = std::move(l.p);
        m.color = std::move(l.color);
        m.color.resize(m.p.size(), BARE);
        closed += close_holes(&m);
        if (volume < 0) for (size_t t = 0; t < m.tri.size(); t += 3) std::swap(m.tri[t + 1], m.tri[t + 2]);
        m.settle();
        m.parts[0].kind = MODEL;
        pieces.push_back(m.piece(0));
    }
    if (pieces.empty()) return STRANGE;
    Mesh m;
    m.splice(0, 0, pieces);
    if (holes) *holes = closed;
    *out = std::move(m);
    return READ;
}

Came stl(const std::string& d, std::vector<Lump>* out) {
    Lump l;
    const auto up = [](V v) { return V{v.x, v.z, -v.y}; };
    uint32_t n = 0;
    if (d.size() >= 84 && pick(d, 80, &n) && d.size() >= 84 + size_t(n) * 50 && n && (d.size() < 84 + size_t(n) * 50 + 1024 || d.compare(0, 5, "solid"))) {
        if (n > MOST) return HUGE_;
        const bool inked = d.substr(0, 80).find("COLOR=") != std::string::npos;
        for (uint32_t t = 0; t < n; ++t) for (int k = 0; k < 3; ++k) {
            V v;
            pick(d, 84 + size_t(t) * 50 + 12 + size_t(k) * 12, &v);
            uint16_t c = 0;
            pick(d, 84 + size_t(t) * 50 + 48, &c);
            l.tri.push_back(uint32_t(l.p.size()));
            l.p.push_back(up(v));
            l.color.push_back(inked && !(c & 0x8000) ? rgb(float(c & 31) / 31, float(c >> 5 & 31) / 31, float(c >> 10 & 31) / 31) : BARE);
        }
    } else {
        for (size_t at = d.find("vertex"); at != std::string::npos; at = d.find("vertex", at + 6)) {
            V v;
            char* e;
            const char* c = d.c_str() + at + 6;
            v.x = strtof(c, &e); v.y = strtof(e, &e); v.z = strtof(e, &e);
            l.tri.push_back(uint32_t(l.p.size()));
            l.p.push_back(up(v));
            l.color.push_back(BARE);
        }
        if (l.tri.size() % 3) return STRANGE;
        if (l.tri.size() / 3 > MOST) return HUGE_;
    }
    out->push_back(std::move(l));
    return READ;
}

int size_of(const std::string& t) {
    static const std::map<std::string, int> S = {{"char", -1}, {"int8", -1}, {"uchar", 1}, {"uint8", 1}, {"short", -2}, {"int16", -2}, {"ushort", 2}, {"uint16", 2}, {"int", -4}, {"int32", -4}, {"uint", 4}, {"uint32", 4}, {"float", 14}, {"float32", 14}, {"double", 18}, {"float64", 18}};
    const auto i = S.find(t);
    return i == S.end() ? 0 : i->second;
}
Came ply(const std::string& d, std::vector<Lump>* out) {
    struct Field { int kind = 0, count = 0; std::string name; };
    struct Element { std::string name; size_t n = 0; std::vector<Field> f; };
    std::vector<Element> e;
    size_t at = 0;
    int form = -1;
    for (int row = 0; row < 500; ++row) {
        const size_t end = d.find('\n', at);
        if (end == std::string::npos) return STRANGE;
        std::vector<std::string> w;
        for (size_t i = at; i < end;) { while (i < end && isspace(uint8_t(d[i]))) ++i; const size_t s = i; while (i < end && !isspace(uint8_t(d[i]))) ++i; if (i > s) w.push_back(d.substr(s, i - s)); }
        at = end + 1;
        if (w.empty()) continue;
        if (w[0] == "end_header") break;
        if (w[0] == "format" && w.size() > 1) form = w[1] == "ascii" ? 0 : w[1] == "binary_little_endian" ? 1 : 2;
        if (w[0] == "element" && w.size() > 2) e.push_back({w[1], size_t(strtoull(w[2].c_str(), nullptr, 10)), {}});
        if (w[0] == "property" && !e.empty()) {
            if (w.size() > 4 && w[1] == "list") e.back().f.push_back({size_of(w[3]), size_of(w[2]), w[4]});
            else if (w.size() > 2) e.back().f.push_back({size_of(w[1]), 0, w[2]});
        }
    }
    if (form < 0) return STRANGE;
    bool bad = false;
    const auto value = [&](int kind) -> double {
        if (!form) { char* end; const double v = strtod(d.c_str() + at, &end); if (end == d.c_str() + at) bad = true; at = size_t(end - d.c_str()); return v; }
        const size_t n = kind > 9 ? size_t(kind - 10) : size_t(abs(kind));
        if (!n || at + n > d.size()) { bad = true; return 0; }
        char b[8] = {};
        for (size_t i = 0; i < n; ++i) b[form == 2 ? n - 1 - i : i] = d[at + i];
        at += n;
        const auto as = [&](auto v) { memcpy(&v, b, sizeof v); return double(v); };
        switch (kind) { case -1: return as(int8_t()); case 1: return as(uint8_t()); case -2: return as(int16_t()); case 2: return as(uint16_t()); case -4: return as(int32_t()); case 4: return as(uint32_t()); case 14: return as(float()); default: return as(double()); }
    };
    Lump l;
    for (const Element& k : e) {
        if (k.n > MOST * 3) return HUGE_;
        const bool points = k.name == "vertex", faces = k.name == "face";
        for (size_t i = 0; i < k.n && !bad; ++i) {
            V v;
            double c[3] = {-1, -1, -1};
            for (const Field& f : k.f) {
                if (f.count) {
                    const double many = value(f.count);
                    if (bad || many < 0 || many > 100000) return STRANGE;
                    std::vector<uint32_t> q;
                    for (int j = 0; j < int(many) && !bad; ++j) { const double x = value(f.kind); if (faces) q.push_back(x < 0 ? ~0u : uint32_t(x)); }
                    if (faces && (f.name == "vertex_indices" || f.name == "vertex_index")) for (size_t j = 2; j < q.size(); ++j) l.tri.insert(l.tri.end(), {q[0], q[j - 1], q[j]});
                    continue;
                }
                const double x = value(f.kind);
                if (!points) continue;
                const double share = f.kind > 9 ? 1 : abs(f.kind) == 2 ? 65535 : 255;
                if (f.name == "x") v.x = float(x); else if (f.name == "y") v.y = float(x); else if (f.name == "z") v.z = float(x);
                else if (f.name == "red" || f.name == "r") c[0] = x / share; else if (f.name == "green" || f.name == "g") c[1] = x / share; else if (f.name == "blue" || f.name == "b") c[2] = x / share;
            }
            if (points) { l.p.push_back(v); l.color.push_back(c[0] < 0 || c[1] < 0 || c[2] < 0 ? BARE : rgb(float(c[0]), float(c[1]), float(c[2]))); }
        }
    }
    if (bad) return STRANGE;
    out->push_back(std::move(l));
    return READ;
}

struct Json {
    enum { NONE, NUMBER, TEXT, LIST, THING } kind = NONE;
    double number = 0;
    std::string text;
    std::vector<Json> list;
    std::vector<std::pair<std::string, Json>> thing;
    const Json& operator[](const char* k) const { static const Json none; for (const auto& i : thing) if (i.first == k) return i.second; return none; }
    const Json& operator[](size_t i) const { static const Json none; return i < list.size() ? list[i] : none; }
    int whole(int other = -1) const { return kind == NUMBER ? int(number) : other; }
    float real(float other) const { return kind == NUMBER ? float(number) : other; }
    explicit operator bool() const { return kind != NONE; }
};
const char* parse(const char* c, const char* end, Json* o, int deep = 0) {
    const auto space = [&] { while (c < end && isspace(uint8_t(*c))) ++c; };
    const auto string = [&](std::string* s) { ++c; while (c < end && *c != '"') { if (*c == '\\' && c + 1 < end) ++c; *s += *c++; } if (c < end) ++c; };
    space();
    if (c >= end || deep > 60) return nullptr;
    if (*c == '{' || *c == '[') {
        const bool map = *c == '{';
        const char close = map ? '}' : ']';
        o->kind = map ? Json::THING : Json::LIST;
        ++c;
        for (;;) {
            space();
            if (c >= end) return nullptr;
            if (*c == close) return c + 1;
            if (*c == ',') { ++c; continue; }
            Json v;
            std::string k;
            if (map) { if (*c != '"') return nullptr; string(&k); space(); if (c >= end || *c != ':') return nullptr; ++c; }
            c = parse(c, end, &v, deep + 1);
            if (!c) return nullptr;
            if (map) o->thing.push_back({std::move(k), std::move(v)}); else o->list.push_back(std::move(v));
        }
    }
    if (*c == '"') { o->kind = Json::TEXT; string(&o->text); return c; }
    if (*c == 't' || *c == 'f' || *c == 'n') { o->kind = *c == 'n' ? Json::NONE : Json::NUMBER; o->number = *c == 't'; while (c < end && isalpha(uint8_t(*c))) ++c; return c; }
    char* e;
    o->kind = Json::NUMBER;
    o->number = strtod(c, &e);
    return e == c ? nullptr : e;
}

struct Frame {
    double m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    V operator()(V v) const { const auto r = [&](int k) { return float(m[k] * double(v.x) + m[k + 1] * double(v.y) + m[k + 2] * double(v.z) + m[k + 3]); }; return {r(0), r(4), r(8)}; }
    Frame operator*(const Frame& o) const {
        Frame f;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) { double s = j == 3 ? m[i * 4 + 3] : 0; for (int k = 0; k < 3; ++k) s += m[i * 4 + k] * o.m[k * 4 + j]; f.m[i * 4 + j] = s; }
        return f;
    }
};
Frame shift(const double* v, double k = 1) { Frame f; for (int i = 0; i < 3; ++i) f.m[i * 4 + 3] = v[i] * k; return f; }
Frame stretch(const double* v) { Frame f; for (int i = 0; i < 3; ++i) f.m[i * 5] = v[i]; return f; }
Frame turned(int axis, double degrees) {
    const double a = degrees * 3.14159265358979 / 180, c = cos(a), s = sin(a);
    const int i = (axis + 1) % 3, j = (axis + 2) % 3;
    Frame f;
    f.m[i * 5] = c; f.m[i * 4 + j] = -s; f.m[j * 4 + i] = s; f.m[j * 5] = c;
    return f;
}
Frame turned(const double* v) { return turned(2, v[2]) * turned(1, v[1]) * turned(0, v[0]); }
Frame back(const Frame& r) { Frame f; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) f.m[i * 4 + j] = r.m[j * 4 + i]; return f; }

Came glb(const std::string& d, std::vector<Lump>* out) {
    std::string head, bin;
    if (d.size() >= 20 && !d.compare(0, 4, "glTF")) {
        for (size_t at = 12; at + 8 <= d.size();) {
            uint32_t n = 0, kind = 0;
            pick(d, at, &n); pick(d, at + 4, &kind);
            if (at + 8 + n > d.size()) return STRANGE;
            if (kind == 0x4e4f534a) head = d.substr(at + 8, n);
            if (kind == 0x004e4942 && bin.empty()) bin = d.substr(at + 8, n);
            at += 8 + size_t(n);
        }
    } else head = d;
    Json j;
    if (!parse(head.data(), head.data() + head.size(), &j) || !j["meshes"]) return STRANGE;
    for (const Json& x : j["extensionsRequired"].list) if (x.text.find("draco") != std::string::npos || x.text.find("meshopt") != std::string::npos) return SQUEEZED;
    std::vector<std::string> buffer;
    for (const Json& b : j["buffers"].list) {
        const std::string& u = b["uri"].text;
        if (u.empty()) { buffer.push_back(bin); continue; }
        const size_t from = u.find(";base64,");
        if (u.compare(0, 5, "data:") || from == std::string::npos) return SQUEEZED;
        std::string raw;
        uint32_t v = 0;
        int have = 0;
        for (size_t i = from + 8; i < u.size(); ++i) {
            const char c = u[i];
            const int q = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
            if (q < 0) continue;
            v = v << 6 | uint32_t(q);
            if ((have += 6) >= 8) { have -= 8; raw += char(v >> have & 255); }
        }
        buffer.push_back(std::move(raw));
    }
    const auto numbers = [&](int which, int wide, std::vector<float>* f, std::vector<uint32_t>* u) {
        const Json& a = j["accessors"][size_t(which)];
        if (which < 0 || !a || a["sparse"]) return 0;
        const Json& view = j["bufferViews"][size_t(a["bufferView"].whole())];
        const int type = a["componentType"].whole(), own = a["type"].text == "SCALAR" ? 1 : a["type"].text == "VEC2" ? 2 : a["type"].text == "VEC3" ? 3 : a["type"].text == "VEC4" ? 4 : 0;
        const size_t n = size_t(std::max(0, a["count"].whole(0))), one = type == 5126 || type == 5125 ? 4 : type == 5122 || type == 5123 ? 2 : type == 5120 || type == 5121 ? 1 : 0, b = size_t(view["buffer"].whole());
        if (!view || !one || own < wide || b >= buffer.size()) return 0;
        const size_t base = size_t(view["byteOffset"].whole(0)) + size_t(a["byteOffset"].whole(0)), step = size_t(view["byteStride"].whole(0)) ? size_t(view["byteStride"].whole(0)) : one * size_t(own);
        if (!n || n > MOST * 3 || base + step * (n - 1) + one * size_t(own) > buffer[b].size()) return 0;
        const char* p = buffer[b].data() + base;
        for (size_t i = 0; i < n; ++i, p += step) for (int k = 0; k < wide; ++k) {
            const char* c = p + one * size_t(k);
            if (type == 5126) { float v; memcpy(&v, c, 4); if (f) f->push_back(v); else return 0; continue; }
            uint32_t v = 0;
            memcpy(&v, c, one);
            if (u) u->push_back(v);
            else if (type == 5121 || type == 5123) f->push_back(float(v) / (type == 5121 ? 255 : 65535));
            else f->push_back(type == 5122 ? std::max(-1.0f, float(int16_t(v)) / 32767) : type == 5120 ? std::max(-1.0f, float(int8_t(v)) / 127) : float(v));
        }
        return own;
    };
    bool failed = false;
    size_t all = 0;
    const auto mesh = [&](const Json& m, const Frame& at) {
        Lump l;
        for (const Json& q : m["primitives"].list) {
            if (q["extensions"]["KHR_draco_mesh_compression"]) { failed = true; return; }
            const int mode = q["mode"].whole(4);
            if (mode < 4 || mode > 6) continue;
            std::vector<float> p, c;
            std::vector<uint32_t> i;
            if (!numbers(q["attributes"]["POSITION"].whole(), 3, &p, nullptr)) continue;
            const bool color = q["attributes"]["COLOR_0"] && numbers(q["attributes"]["COLOR_0"].whole(), 3, &c, nullptr) && c.size() == p.size();
            if (q["indices"]) { if (!numbers(q["indices"].whole(), 1, nullptr, &i)) continue; } else for (uint32_t k = 0; k < p.size() / 3; ++k) i.push_back(k);
            const Json& paint = j["materials"][size_t(q["material"].whole())]["pbrMetallicRoughness"];
            const Json& f = paint["baseColorFactor"];
            const float r = f[size_t(0)].real(1), g = f[size_t(1)].real(1), b = f[size_t(2)].real(1);
            const bool tinted = f && r * g * b < 0.98f;
            const uint32_t base = uint32_t(l.p.size());
            for (size_t k = 0; k < p.size(); k += 3) {
                l.p.push_back(at({p[k], p[k + 1], p[k + 2]}));
                l.color.push_back(color ? rgb(bright(c[k] * r), bright(c[k + 1] * g), bright(c[k + 2] * b)) : tinted ? rgb(bright(r), bright(g), bright(b)) : BARE);
            }
            const auto add = [&](uint32_t x, uint32_t y, uint32_t z) { l.tri.insert(l.tri.end(), {base + x, base + y, base + z}); };
            if (mode == 4) for (size_t k = 0; k + 2 < i.size(); k += 3) add(i[k], i[k + 1], i[k + 2]);
            if (mode == 5) for (size_t k = 0; k + 2 < i.size(); ++k) add(i[k + (k & 1)], i[k + 1 - (k & 1)], i[k + 2]);
            if (mode == 6) for (size_t k = 1; k + 1 < i.size(); ++k) add(i[0], i[k], i[k + 1]);
        }
        const double* t = at.m;
        if (t[0] * (t[5] * t[10] - t[6] * t[9]) - t[1] * (t[4] * t[10] - t[6] * t[8]) + t[2] * (t[4] * t[9] - t[5] * t[8]) < 0) for (size_t k = 0; k < l.tri.size(); k += 3) std::swap(l.tri[k + 1], l.tri[k + 2]);
        all += l.tri.size() / 3;
        out->push_back(std::move(l));
    };
    const auto place = [](const Json& n) {
        Frame f;
        if (n["matrix"].list.size() == 16) { for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) f.m[r * 4 + c] = n["matrix"][size_t(c * 4 + r)].number; return f; }
        double t[3] = {}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
        for (size_t k = 0; k < 3; ++k) { if (n["translation"]) t[k] = n["translation"][k].number; if (n["scale"]) s[k] = n["scale"][k].number; }
        if (n["rotation"]) for (size_t k = 0; k < 4; ++k) q[k] = n["rotation"][k].number;
        const double x = q[0], y = q[1], z = q[2], w = q[3], R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
        for (int r = 0; r < 3; ++r) { for (int c = 0; c < 3; ++c) f.m[r * 4 + c] = R[r * 3 + c] * s[c]; f.m[r * 4 + 3] = t[r]; }
        return f;
    };
    const Json& nodes = j["nodes"];
    int visits = 0;
    const std::function<void(int, const Frame&, int)> walk = [&](int i, const Frame& up, int deep) {
        const Json& n = nodes[size_t(i)];
        if (i < 0 || !n || deep > 100 || ++visits > 100000 || all > MOST || failed) return;
        const Frame f = up * place(n);
        if (n["mesh"]) mesh(j["meshes"][size_t(n["mesh"].whole())], n["skin"] ? Frame() : f);
        for (const Json& c : n["children"].list) walk(c.whole(), f, deep + 1);
    };
    const Json& scene = j["scenes"][size_t(j["scene"].whole(0))];
    if (scene) for (const Json& n : scene["nodes"].list) walk(n.whole(), Frame(), 0);
    else for (const Json& m : j["meshes"].list) mesh(m, Frame());
    return failed ? SQUEEZED : all > MOST ? HUGE_ : READ;
}

struct Node_ {
    std::string name;
    struct Value { char kind = 0; double number = 0; std::string text; std::vector<double> many; };
    std::vector<Value> v;
    std::vector<Node_> in;
    const Node_* child(const char* n) const { for (const Node_& c : in) if (c.name == n) return &c; return nullptr; }
    int64_t id() const { return v.empty() ? 0 : int64_t(v[0].number); }
    std::string said(size_t i) const { return i < v.size() ? v[i].text : std::string(); }
};
bool fbx_nodes(const std::string& d, size_t at, size_t end, bool wide, std::vector<Node_>* out, int deep) {
    while (at < end) {
        uint64_t stop = 0, count = 0;
        if (wide) { uint64_t t[3]; if (!pick(d, at, &t)) return false; stop = t[0]; count = t[1]; at += 24; }
        else { uint32_t t[3]; if (!pick(d, at, &t)) return false; stop = t[0]; count = t[1]; at += 12; }
        uint8_t n = 0;
        if (!pick(d, at, &n)) return false;
        ++at;
        if (!stop) return true;
        if (stop > d.size() || stop < at + n || deep > 30 || count > 100000) return false;
        Node_ o;
        o.name = d.substr(at, n);
        at += n;
        const bool wanted = o.name != "Video" && o.name != "Deformer" && o.name != "AnimationCurve" && o.name != "LayerElementNormal" && o.name != "LayerElementUV" && o.name != "LayerElementTangent" && o.name != "LayerElementBinormal" && o.name != "Takes";
        if (wanted) {
            for (uint64_t k = 0; k < count; ++k) {
                Node_::Value v;
                if (at >= stop) return false;
                v.kind = d[at++];
                const auto one = [&](auto t) { if (!pick(d, at, &t)) return false; v.number = double(t); at += sizeof t; return true; };
                bool ok = true;
                switch (v.kind) {
                case 'Y': ok = one(int16_t()); break;
                case 'C': ok = one(int8_t()); break;
                case 'I': ok = one(int32_t()); break;
                case 'F': ok = one(float()); break;
                case 'D': ok = one(double()); break;
                case 'L': ok = one(int64_t()); break;
                case 'S': case 'R': { uint32_t l = 0; if (!pick(d, at, &l) || at + 4 + l > stop) return false; if (v.kind == 'S') v.text = d.substr(at + 4, l); at += 4 + size_t(l); break; }
                case 'f': case 'd': case 'l': case 'i': case 'b': {
                    uint32_t t[3];
                    if (!pick(d, at, &t)) return false;
                    at += 12;
                    const size_t each_ = v.kind == 'd' || v.kind == 'l' ? 8 : v.kind == 'b' ? 1 : 4;
                    if (at + t[2] > stop || t[0] > MOST * 12) return false;
                    std::string raw;
                    if (t[1] == 1) { if (!inflate(d.data() + at, t[2], size_t(t[0]) * each_, &raw)) return false; } else raw = d.substr(at, t[2]);
                    at += t[2];
                    if (raw.size() < size_t(t[0]) * each_) return false;
                    const auto list = [&](auto x) { for (uint32_t i = 0; i < t[0]; ++i) { memcpy(&x, &raw[i * sizeof x], sizeof x); v.many.push_back(double(x)); } };
                    if (v.kind == 'f') list(float()); else if (v.kind == 'd') list(double()); else if (v.kind == 'l') list(int64_t()); else if (v.kind == 'i') list(int32_t()); else list(int8_t());
                    break;
                }
                default: return false;
                }
                if (!ok) return false;
                o.v.push_back(std::move(v));
            }
            if (at < stop && !fbx_nodes(d, at, stop, wide, &o.in, deep + 1)) return false;
            out->push_back(std::move(o));
        }
        at = stop;
    }
    return true;
}
Came fbx(const std::string& d, std::vector<Lump>* out) {
    uint32_t version = 0;
    if (!pick(d, 23, &version)) return STRANGE;
    std::vector<Node_> top;
    if (!fbx_nodes(d, 27, d.size(), version >= 7500, &top, 0)) return STRANGE;
    const auto find = [&](const char* n) -> const Node_* { for (const Node_& t : top) if (t.name == n) return &t; return nullptr; };
    const Node_ *objects = find("Objects"), *links = find("Connections"), *settings = find("GlobalSettings");
    if (!objects) return STRANGE;
    const auto property = [](const Node_* n, const char* what, double* to, int count) {
        const Node_* p = n ? n->child("Properties70") : nullptr;
        if (p) for (const Node_& q : p->in) if (q.said(0) == what && q.v.size() >= size_t(4 + count)) { for (int i = 0; i < count; ++i) to[i] = q.v[size_t(4 + i)].number; return true; }
        return false;
    };
    std::map<int64_t, const Node_*> thing;
    for (const Node_& n : objects->in) thing[n.id()] = &n;
    std::map<int64_t, std::vector<int64_t>> up, down;
    if (links) for (const Node_& c : links->in) if (c.said(0) == "OO" && c.v.size() > 2) { up[int64_t(c.v[1].number)].push_back(int64_t(c.v[2].number)); down[int64_t(c.v[2].number)].push_back(int64_t(c.v[1].number)); }
    const auto local = [&](const Node_* n) {
        double t[3] = {}, r[3] = {}, s[3] = {1, 1, 1}, pre[3] = {}, post[3] = {}, ro[3] = {}, rp[3] = {}, so[3] = {}, sp[3] = {};
        property(n, "Lcl Translation", t, 3); property(n, "Lcl Rotation", r, 3); property(n, "Lcl Scaling", s, 3); property(n, "PreRotation", pre, 3); property(n, "PostRotation", post, 3);
        property(n, "RotationOffset", ro, 3); property(n, "RotationPivot", rp, 3); property(n, "ScalingOffset", so, 3); property(n, "ScalingPivot", sp, 3);
        return shift(t) * shift(ro) * shift(rp) * turned(pre) * turned(r) * back(turned(post)) * shift(rp, -1) * shift(so) * shift(sp) * stretch(s) * shift(sp, -1);
    };
    const std::function<Frame(int64_t, int)> world = [&](int64_t id, int deep) {
        const auto t = thing.find(id);
        if (t == thing.end() || t->second->name != "Model" || deep > 100) return Frame();
        Frame f = local(t->second);
        for (int64_t p : up[id]) { const auto q = thing.find(p); if (q != thing.end() && q->second->name == "Model") { f = world(p, deep + 1) * f; break; } }
        return f;
    };
    Frame stand;
    double axis = 1, sign = 1;
    property(settings, "UpAxis", &axis, 1); property(settings, "UpAxisSign", &sign, 1);
    if (axis == 2) stand = turned(0, sign < 0 ? 90 : -90);
    if (axis == 0) stand = turned(2, sign < 0 ? -90 : 90);
    size_t all = 0;
    for (const Node_& g : objects->in) {
        if (g.name != "Geometry" || g.said(2) != "Mesh") continue;
        const Node_ *points = g.child("Vertices"), *corners = g.child("PolygonVertexIndex");
        if (!points || !corners || points->v.empty() || corners->v.empty()) continue;
        std::vector<int64_t> owners;
        for (int64_t o : up[g.id()]) if (thing.count(o) && thing[o]->name == "Model") owners.push_back(o);
        if (owners.empty()) owners.push_back(0);
        for (int64_t owner : owners) {
            Frame at = world(owner, 0);
            std::vector<uint32_t> paint;
            if (owner) {
                double t[3] = {}, r[3] = {}, s[3] = {1, 1, 1};
                const Node_* n = thing[owner];
                property(n, "GeometricTranslation", t, 3); property(n, "GeometricRotation", r, 3); property(n, "GeometricScaling", s, 3);
                at = at * shift(t) * turned(r) * stretch(s);
                for (int64_t m : down[owner]) if (thing.count(m) && thing[m]->name == "Material") { double c[3] = {1, 1, 1}; property(thing[m], "DiffuseColor", c, 3); const bool plain = fabs(c[0] - c[1]) + fabs(c[1] - c[2]) < 0.02 && c[0] > 0.5; paint.push_back(plain ? BARE : rgb(bright(float(c[0])), bright(float(c[1])), bright(float(c[2])))); }
            }
            at = stand * at;
            const Node_* which = g.child("LayerElementMaterial");
            const Node_* slots = which ? which->child("Materials") : nullptr;
            const bool each_ = which && which->child("MappingInformationType") && which->child("MappingInformationType")->said(0) == "ByPolygon" && slots && !slots->v.empty();
            Lump l;
            const std::vector<double>& p = points->v[0].many;
            for (size_t i = 0; i + 2 < p.size(); i += 3) l.p.push_back(at({float(p[i]), float(p[i + 1]), float(p[i + 2])}));
            l.color.assign(l.p.size(), paint.empty() ? BARE : paint[0]);
            std::vector<uint32_t> q;
            size_t face = 0;
            for (double c : corners->v[0].many) {
                const int64_t i = int64_t(c);
                q.push_back(uint32_t(i < 0 ? -i - 1 : i));
                if (i >= 0) continue;
                for (size_t k = 2; k < q.size(); ++k) l.tri.insert(l.tri.end(), {q[0], q[k - 1], q[k]});
                if (each_ && face < slots->v[0].many.size()) { const size_t m = size_t(slots->v[0].many[face]); if (m < paint.size()) for (uint32_t k : q) if (k < l.color.size()) l.color[k] = paint[m]; }
                ++face;
                q.clear();
            }
            all += l.tri.size() / 3;
            if (all > MOST) return HUGE_;
            out->push_back(std::move(l));
        }
    }
    return all ? READ : STRANGE;
}
}  // namespace

Came read_model(const std::string& d, Mesh* out, int* holes) {
    std::vector<Lump> in;
    Came how;
    const size_t text = d.find_first_not_of(" \t\r\n\xef\xbb\xbf");
    uint32_t n = 0;
    const bool solid = !d.compare(0, 5, "solid") && d.find("facet") != std::string::npos;
    if (!d.compare(0, 4, "glTF") || (text != std::string::npos && d[text] == '{')) how = glb(d, &in);
    else if (!d.compare(0, 3, "ply")) how = ply(d, &in);
    else if (!d.compare(0, 18, "Kaydara FBX Binary")) how = fbx(d, &in);
    else if (solid || (d.size() >= 134 && pick(d, 80, &n) && d.size() == 84 + size_t(n) * 50)) how = stl(d, &in);
    else return read_obj(d, out, holes) ? READ : STRANGE;
    return how == READ ? gather(std::move(in), out, holes) : how;
}
}  // namespace clay
