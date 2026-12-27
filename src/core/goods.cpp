#include "goods.h"
#include <algorithm>

namespace goods {
const Size SIZE[KINDS][SIZES] = {
    {{75, 87}, {58, 68}, {44, 56}, {32, 43}},
    {{148, 210}, {182, 257}, {210, 297}, {210, 210}},
    {{148, 210}, {182, 257}, {210, 297}, {}},
    {{100, 50}, {150, 65}, {60, 30}, {}},
    {{60, 3}, {80, 3}, {50, 3}, {}},
    {{162, 114}, {229, 162}, {220, 110}, {}},
    {{210, 80}, {125, 70}, {}, {}},
    {{242, 272}, {121, 136}, {}, {}},
    {{148, 100}, {165, 115}, {}, {}},
    {{54, 86}, {72, 86}, {}, {}},
    {{515, 728}, {297, 420}, {}, {}},
    {{82, 95}, {}, {}, {}},
    {{450, 450}, {}, {}, {}},
    {{72, 148}, {}, {}, {}},
    {{210, 210}, {148, 148}, {297, 297}, {}},
};
int poses(int kind) { static const int N[KINDS] = {2, 3, 3, 1, 2, 2, 2, 1, 2, 2, 1, 1, 1, 2, 3}; return N[kind]; }

namespace {
constexpr float PI = 3.14159265f;
float cross2(P2 a, P2 b, P2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
float area(const std::vector<P2>& p) { float s = 0; for (size_t i = 0; i < p.size(); ++i) { const P2 a = p[i], b = p[(i + 1) % p.size()]; s += a.x * b.y - b.x * a.y; } return s / 2; }

struct Prof { float x, z, u; int stuff; bool sharp; };

struct Make {
    Thing t;
    uint32_t put(V p, V n, float u, float v, int stuff) { t.p.push_back({p, clay::unit(n), u, v, float(stuff)}); return uint32_t(t.p.size() - 1); }
    void face(uint32_t a, uint32_t b, uint32_t c, bool clear) { auto& o = clear ? t.clear : t.tri; o.insert(o.end(), {a, b, c}); }
    void quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool clear = false) { face(a, b, c, clear); face(a, c, d, clear); }

    void plate(const std::vector<P2>& poly, float z0, float z1, float bevel, int front, int side, int back, Area a) {
        const size_t n = poly.size();
        if (n < 3) return;
        const bool clear = side == CLEAR;
        std::vector<P2> way(n), in(n);
        for (size_t i = 0; i < n; ++i) {
            const P2 p = poly[(i + n - 1) % n], q = poly[i], r = poly[(i + 1) % n];
            const float l = std::max(1e-6f, hypotf(q.x - p.x, q.y - p.y)), k = std::max(1e-6f, hypotf(r.x - q.x, r.y - q.y));
            const P2 e{(q.y - p.y) / l, -(q.x - p.x) / l}, f{(r.y - q.y) / k, -(r.x - q.x) / k};
            const float d = std::max(0.35f, (1 + e.x * f.x + e.y * f.y) / 2);
            way[i] = {(e.x + f.x) / 2 / d, (e.y + f.y) / 2 / d};
            in[i] = {q.x - way[i].x * bevel, q.y - way[i].y * bevel};
        }
        const auto u = [&](P2 p) { return (p.x - a.x0) / (a.x1 - a.x0); };
        const auto v = [&](P2 p) { return 1 - (p.y - a.y0) / (a.y1 - a.y0); };
        const std::vector<uint32_t> cap = fill(in);
        for (int k = 0; k < 2; ++k) {
            const int stuff = k ? back : front;
            if (stuff < 0) continue;
            const uint32_t base = uint32_t(t.p.size());
            for (const P2& p : in) put({p.x, p.y, k ? z0 : z1}, {0, 0, k ? -1.0f : 1.0f}, stuff == CLEAR ? 1 : u(p), stuff == CLEAR ? 0 : v(p), stuff);
            for (size_t i = 0; i + 2 < cap.size(); i += 3) if (k) face(base + cap[i], base + cap[i + 2], base + cap[i + 1], clear); else face(base + cap[i], base + cap[i + 1], base + cap[i + 2], clear);
        }
        const int rings = bevel > 0 ? 4 : 1;
        float run = 0;
        for (size_t i = 0; i < n; ++i) {
            const size_t j = (i + 1) % n;
            const P2 p = poly[i], q = poly[j];
            const float l = std::max(1e-6f, hypotf(q.x - p.x, q.y - p.y));
            const V flat_{(q.y - p.y) / l, -(q.x - p.x) / l, 0};
            const auto normal = [&](size_t k) { const V w = clay::unit({way[k].x, way[k].y, 0}); return clay::dot(w, flat_) > 0.93f ? w : flat_; };
            const V na = normal(i), nb = normal(j);
            uint32_t last[2] = {};
            for (int r = 0; r < rings * 2; ++r) {
                float out = 0, z, tilt = 0;
                if (bevel > 0) {
                    const bool low = r < rings;
                    const float s = float(low ? r : r - rings) / float(rings - 1) * PI / 2, c = low ? cosf(s) : sinf(s), e = low ? sinf(s) : cosf(s);
                    out = -(1 - e) * bevel; z = low ? z0 + (1 - c) * bevel : z1 - (1 - c) * bevel; tilt = low ? -c : c;
                    const V ta = na * e + V{0, 0, tilt}, tb = nb * e + V{0, 0, tilt};
                    const P2 pa{p.x + way[i].x * out, p.y + way[i].y * out}, pb{q.x + way[j].x * out, q.y + way[j].y * out};
                    const int stuff = side == CLEAR ? CLEAR : side == PRINT && r < rings ? BODY : side;
                    const uint32_t x = put({pa.x, pa.y, z}, ta, side == CLEAR ? 0 : side == PAGES ? (z - z0) / (z1 - z0) : u(pa), side == PAGES ? run / 40 : v(pa), stuff), y = put({pb.x, pb.y, z}, tb, side == CLEAR ? 0 : side == PAGES ? (z - z0) / (z1 - z0) : u(pb), side == PAGES ? (run + l) / 40 : v(pb), stuff);
                    if (r) quad(last[0], last[1], y, x, clear);
                    last[0] = x; last[1] = y;
                } else {
                    z = r ? z1 : z0;
                    const float k = float(r);
                    const uint32_t x = put({p.x, p.y, z}, na, side == CLEAR ? 0 : side == PAGES ? k : u(p), side == PAGES ? run / 40 : v(p), side), y = put({q.x, q.y, z}, nb, side == CLEAR ? 0 : side == PAGES ? k : u(q), side == PAGES ? (run + l) / 40 : v(q), side);
                    if (r) quad(last[0], last[1], y, x, clear);
                    last[0] = x; last[1] = y;
                }
            }
            run += l;
        }
    }
    static std::vector<P2> rect(float x0, float y0, float x1, float y1, float r, int steps = 6) {
        if (r <= 0) return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        std::vector<P2> o;
        const P2 c[4] = {{x1 - r, y0 + r}, {x1 - r, y1 - r}, {x0 + r, y1 - r}, {x0 + r, y0 + r}};
        for (int k = 0; k < 4; ++k) for (int i = 0; i <= steps; ++i) { const float a = (float(k) - 1 + float(i) / float(steps)) * PI / 2; o.push_back({c[k].x + cosf(a) * r, c[k].y + sinf(a) * r}); }
        return o;
    }
    static std::vector<P2> disc(float x, float y, float r, int steps) { std::vector<P2> o; for (int i = 0; i < steps; ++i) { const float a = float(i) / float(steps) * 2 * PI; o.push_back({x + cosf(a) * r, y + sinf(a) * r}); } return o; }

    void ribbon(const std::vector<Prof>& p, float y0, float y1, float thick, int inner, int edge) {
        const size_t n = p.size();
        std::vector<V> seg(n), way(n);
        for (size_t i = 0; i + 1 < n; ++i) seg[i] = clay::unit({p[i + 1].z - p[i].z, 0, -(p[i + 1].x - p[i].x)});
        seg[n - 1] = seg[n - 2];
        for (size_t i = 0; i < n; ++i) way[i] = i ? clay::unit(seg[i - 1] + seg[i]) : seg[0];
        const auto at = [&](size_t i, bool in, float y) { const float k = in ? thick / std::max(0.4f, clay::dot(way[i], seg[i])) : 0; return V{p[i].x - way[i].x * k, y, p[i].z - way[i].z * k}; };
        for (size_t i = 0; i + 1 < n; ++i) {
            const V a = p[i].sharp ? seg[i] : way[i], b = p[i + 1].sharp ? seg[i] : way[i + 1];
            const int s = p[i].stuff;
            quad(put(at(i, false, y0), a, p[i].u, 1, s), put(at(i, false, y1), a, p[i].u, 0, s), put(at(i + 1, false, y1), b, p[i + 1].u, 0, s), put(at(i + 1, false, y0), b, p[i + 1].u, 1, s));
            if (thick <= 0) continue;
            quad(put(at(i, true, y0), a * -1, 9, 9, inner), put(at(i + 1, true, y0), b * -1, 9, 9, inner), put(at(i + 1, true, y1), b * -1, 9, 9, inner), put(at(i, true, y1), a * -1, 9, 9, inner));
            for (float y : {y0, y1}) {
                const V up{0, y > y0 ? 1.0f : -1.0f, 0};
                const uint32_t q[4] = {put(at(i, false, y), up, 9, 9, edge), put(at(i, true, y), up, 9, 9, edge), put(at(i + 1, true, y), up, 9, 9, edge), put(at(i + 1, false, y), up, 9, 9, edge)};
                if (y > y0) quad(q[0], q[1], q[2], q[3]); else quad(q[3], q[2], q[1], q[0]);
            }
        }
        if (thick > 0) for (size_t i : {size_t(0), n - 1}) {
            const V d = clay::cross({0, 1, 0}, seg[i]) * (i ? -1.0f : 1.0f);
            const uint32_t q[4] = {put(at(i, false, y0), d, 9, 9, edge), put(at(i, true, y0), d, 9, 9, edge), put(at(i, true, y1), d, 9, 9, edge), put(at(i, false, y1), d, 9, 9, edge)};
            if (i) quad(q[3], q[2], q[1], q[0]); else quad(q[0], q[1], q[2], q[3]);
        }
    }
    template <class F> void sheet(int nx, int ny, F f, int stuff, float shift = 0, bool turned = false) {
        const uint32_t base = uint32_t(t.p.size());
        const float e = 1e-3f;
        for (int y = 0; y <= ny; ++y) for (int x = 0; x <= nx; ++x) {
            const float u = float(x) / float(nx), v = float(y) / float(ny), u0 = std::max(0.0f, u - e), u1 = std::min(1.0f, u + e), v0 = std::max(0.0f, v - e), v1 = std::min(1.0f, v + e);
            V n = clay::unit(clay::cross(f(u1, v) - f(u0, v), f(u, v0) - f(u, v1)));
            put(f(u, v), turned ? n * -1 : n, u + shift, v + shift, stuff);
        }
        for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x) {
            const uint32_t a = base + uint32_t(y * (nx + 1) + x), b = a + 1, c = a + uint32_t(nx) + 1, d = c + 1;
            if (turned) quad(a, b, d, c); else quad(a, c, d, b);
        }
    }
    void tube(const std::vector<V>& path, float r, int stuff, bool closed, int round = 12) {
        const size_t n = path.size();
        const uint32_t base = uint32_t(t.p.size());
        V side = {0, 0, 0};
        for (size_t i = 0; i < n; ++i) {
            const V a = path[closed ? (i + n - 1) % n : i ? i - 1 : 0], b = path[closed ? (i + 1) % n : std::min(n - 1, i + 1)], d = clay::unit(b - a);
            if (!i) side = clay::unit(clay::cross(d, fabsf(d.y) < 0.9f ? V{0, 1, 0} : V{1, 0, 0}));
            side = clay::unit(side - d * clay::dot(side, d));
            const V up = clay::cross(d, side);
            for (int k = 0; k < round; ++k) { const float w = float(k) / float(round) * 2 * PI; const V o = side * cosf(w) + up * sinf(w); put(path[i] + o * r, o, 9, 9, stuff); }
        }
        for (size_t i = 0; i + (closed ? 0 : 1) < n; ++i) for (int k = 0; k < round; ++k) {
            const uint32_t a = base + uint32_t(i) * uint32_t(round) + uint32_t(k), b = base + uint32_t(i) * uint32_t(round) + uint32_t((k + 1) % round), c = base + uint32_t((i + 1) % n) * uint32_t(round) + uint32_t(k), d = base + uint32_t((i + 1) % n) * uint32_t(round) + uint32_t((k + 1) % round);
            quad(a, b, d, c);
        }
        if (!closed) for (size_t i : {size_t(0), n - 1}) {
            const V d = clay::unit(i ? path[n - 1] - path[n - 2] : path[0] - path[1]);
            const uint32_t m = put(path[i], d, 9, 9, stuff), first = uint32_t(t.p.size());
            for (int k = 0; k < round; ++k) put(t.p[base + i * size_t(round) + size_t(k)].p, d, 9, 9, stuff);
            for (int k = 0; k < round; ++k) { const uint32_t a = first + uint32_t(k), b = first + uint32_t((k + 1) % round); if (i) face(m, a, b, false); else face(m, b, a, false); }
        }
    }
    struct Turn { float r, h, u; int stuff; bool sharp; };
    template <class F> void lathe(const std::vector<Turn>& p, int round, bool upright, F uv) {
        const size_t n = p.size();
        for (size_t i = 0; i + 1 < n; ++i) {
            const auto normal = [&](size_t a, size_t b) { const float dr = p[b].r - p[a].r, dh = p[b].h - p[a].h, l = std::max(1e-6f, hypotf(dr, dh)); return P2{dh / l, -dr / l}; };
            const auto mean = [&](size_t k) { const P2 s = normal(i, i + 1); if (p[k].sharp || !k || k + 1 >= n) return s; const P2 q = normal(k - 1, k), r = normal(k, k + 1); return P2{q.x + r.x, q.y + r.y}; };
            const P2 na = mean(i), nb = mean(i + 1);
            uint32_t last[2] = {};
            for (int k = 0; k <= round; ++k) {
                const float a = float(k) / float(round) * 2 * PI - PI, c = cosf(a), s = sinf(a);
                const auto at = [&](float r, float h) { return upright ? V{r * s, h, r * c} : V{r * c, r * s, h}; };
                const P2 ta = uv(p[i], a), tb = uv(p[i + 1], a);
                const uint32_t x = put(at(p[i].r, p[i].h), at(na.x, na.y), ta.x, ta.y, p[i].stuff), y = put(at(p[i + 1].r, p[i + 1].h), at(nb.x, nb.y), tb.x, tb.y, p[i].stuff);
                if (k) { if (upright) quad(last[0], x, y, last[1]); else quad(last[0], x, y, last[1]); }
                last[0] = x; last[1] = y;
            }
        }
    }
    struct Mark { size_t p; };
    Mark mark() const { return {t.p.size()}; }
    void move(Mark m, float about_x, float about_z, V by, float about_y = 0) {
        const float cx = cosf(about_x), sx = sinf(about_x), cz = cosf(about_z), sz = sinf(about_z), cy = cosf(about_y), sy = sinf(about_y);
        const auto turn = [&](V v) { v = {v.x * cz - v.y * sz, v.x * sz + v.y * cz, v.z}; v = {v.x, v.y * cx - v.z * sx, v.y * sx + v.z * cx}; return V{v.x * cy + v.z * sy, v.y, v.z * cy - v.x * sy}; };
        for (size_t i = m.p; i < t.p.size(); ++i) { t.p[i].p = turn(t.p[i].p) + by; t.p[i].n = turn(t.p[i].n); }
    }
    void ground() { float low = 1e30f; for (const Point& p : t.p) low = std::min(low, p.p.y); for (Point& p : t.p) p.p.y -= low; }
    void lay(Mark m) { move(m, -PI / 2, 0, {}); }

    void badge(float d, float cut) {
        const float r = d / 2, dome = d * 0.045f, thick = 3.5f + d * 0.055f, edge = 2.4f;
        std::vector<Turn> p;
        for (int i = 0; i <= 14; ++i) { const float s = float(i) / 14; p.push_back({s * (r - edge * 0.8f), thick - dome * s * s, 0, PRINT, false}); }
        for (int i = 1; i <= 8; ++i) { const float a = float(i) / 8 * PI / 2; p.push_back({r - edge * 0.8f + sinf(a) * edge * 0.8f, thick - dome - edge * (1 - cosf(a)), 0, PRINT, false}); }
        p.push_back({r, 1.1f, 0, PRINT, false}); p.push_back({r - 0.5f, 0.2f, 0, STEEL, false}); p.push_back({r - 1.4f, 0, 0, STEEL, false}); p.push_back({r - 2.4f, 0.3f, 0, STEEL, true}); p.push_back({r - 2.8f, 1.2f, 0, STEEL, true}); p.push_back({0, 1.2f, 0, STEEL, true});
        for (size_t i = 1; i < p.size(); ++i) p[i].u = p[i - 1].u + hypotf(p[i].r - p[i - 1].r, p[i].h - p[i - 1].h);
        std::reverse(p.begin(), p.end());
        for (size_t i = 0; i + 1 < p.size(); ++i) p[i].stuff = p[i + 1].stuff == PRINT && p[i].stuff != PRINT ? STEEL : p[i].stuff;
        lathe(p, 96, false, [&](const Turn& q, float a) { return P2{0.5f + cosf(a) * q.u / cut, 0.5f - sinf(a) * q.u / cut}; });
        const float y = d * 0.14f, x = d * 0.27f;
        tube({{-x, y, 0.4f}, {-x * 0.9f, y, -0.9f}, {x * 0.8f, y, -0.9f}, {x, y, 0.2f}}, 0.45f, STEEL, false, 8);
        plate(rect(x - 1.5f, y - 1.8f, x + 2, y + 1.8f, 0.6f, 2), -1.6f, 1.2f, 0, STEEL, STEEL, STEEL, {0, 0, 1, 1});
    }
    void pages(float x0, float x1, float y0, float y1, float z0, float z1) { plate(rect(x0, y0, x1, y1, 0), z0, z1, 0, PAPER, PAGES, PAPER, {x0, y0, x1, y1}); }

    void book(float w, float h, bool hard, bool around) {
        const float body = hard ? 14.0f : 8.0f, thick = hard ? 2.0f : 0.35f, over_ = hard ? 3.0f : 0, T = body + 2 * thick, W = w + over_, y0 = -h / 2 - over_, y1 = h / 2 + over_;
        std::vector<Prof> p;
        const float z = T / 2;
        const auto add = [&](float x, float zz, bool sharp = false) { p.push_back({x, zz, 0, PRINT, sharp}); };
        const auto half = [&](float s) {
            std::vector<P2> o;
            if (hard) { o = {{W, z}, {10.5f, z}}; for (int i = 1; i <= 8; ++i) { const float k = float(i) / 9; o.push_back({10.5f - 8.5f * k, z - 1.25f * sinf(k * PI)}); } o.push_back({2.0f, z}); for (int i = 1; i <= 4; ++i) { const float a = float(i) / 4 * PI / 2 * 0.86f; o.push_back({2 - 2.6f * sinf(a), z - 2.2f * (1 - cosf(a))}); } }
            else { o = {{W, z}, {5.4f, z}, {4.8f, z - 0.12f}, {4.2f, z}, {0.7f, z}}; for (int i = 1; i <= 4; ++i) { const float a = float(i) / 4 * PI / 2; o.push_back({0.7f - 0.7f * sinf(a), z - 0.7f * (1 - cosf(a))}); } }
            if (s < 0) { std::reverse(o.begin(), o.end()); for (P2& q : o) q.y = -q.y; }
            for (const P2& q : o) add(q.x, q.y);
        };
        half(1);
        if (hard) add(-1.6f, 0);
        half(-1);
        float l = 0;
        std::vector<float> at(p.size());
        for (size_t i = 1; i < p.size(); ++i) at[i] = l += hypotf(p[i].x - p[i - 1].x, p[i].z - p[i - 1].z);
        for (size_t i = 0; i < p.size(); ++i) {
            if (around) p[i].u = 1 - at[i] / l;
            else { p[i].u = p[i].x / W; if (i + 1 < p.size() && (p[i].z <= 0 || p[i + 1].x < 0.02f)) p[i].stuff = BODY; if (p[i].z <= 0) p[i].u = 9; }
        }
        ribbon(p, y0, y1, thick, PAPER, BODY);
        pages(hard ? 1.2f : 0.4f, w - 0.1f, -h / 2 + (hard ? 0 : 0.05f), h / 2 - (hard ? 0 : 0.05f), -body / 2, body / 2);
        t.fit = around ? Fit{l, y1 - y0} : Fit{W, y1 - y0};
    }
    void spread(float w, float h, bool hard) {
        const float body = hard ? 7.0f : 4.0f, over_ = hard ? 3.0f : 0, thick = hard ? 2.0f : 0.35f;
        const auto rise = [&](float x) { const float q = fabsf(x) / w; return body * (0.15f + 0.85f * powf(sinf(std::min(1.0f, q * 4.2f) * PI / 2), 0.8f)) + 4.0f * sinf(PI * powf(q, 0.55f)) * (1 - q * 0.55f); };
        const auto page = [&](float u, float v) { const float x = (u * 2 - 1) * w; return V{x, (0.5f - v) * h, rise(x)}; };
        sheet(160, 4, page, PRINT);
        for (int s : {-1, 1}) for (int i = 0; i < 80; ++i) {
            const float a = (float(i) / 80 * 2 - 1) * w, b = (float(i + 1) / 80 * 2 - 1) * w, y = h / 2 * float(s);
            const V n{0, float(s), 0};
            const uint32_t q[4] = {put({a, y, 0}, n, 0, a / 40, PAGES), put({b, y, 0}, n, 0, b / 40, PAGES), put({b, y, rise(b)}, n, rise(b) / 24, b / 40, PAGES), put({a, y, rise(a)}, n, rise(a) / 24, a / 40, PAGES)};
            if (s < 0) quad(q[0], q[1], q[2], q[3]); else quad(q[3], q[2], q[1], q[0]);
        }
        for (int s : {-1, 1}) { const float x = w * float(s), z = rise(x); const V n{float(s), 0, 0}; const uint32_t q[4] = {put({x, -h / 2, 0}, n, 0, 0, PAGES), put({x, h / 2, 0}, n, 0, h / 40, PAGES), put({x, h / 2, z}, n, z / 24, h / 40, PAGES), put({x, -h / 2, z}, n, z / 24, 0, PAGES)}; if (s > 0) quad(q[0], q[1], q[2], q[3]); else quad(q[3], q[2], q[1], q[0]); }
        plate(rect(-w - over_, -h / 2 - over_, w + over_, h / 2 + over_, hard ? 1 : 0), -thick, 0, 0, BODY, BODY, BODY, {0, 0, 1, 1});
        t.fit = {w * 2, h};
    }
    template <class F> void leaf(int nx, float back, int front, int behind, float shift, F f) {
        sheet(nx, 1, f, front, shift);
        sheet(nx, 1, [&](float u, float v) { V p = f(u, v); const float e = 1e-3f; const V n = clay::unit(clay::cross(f(std::min(1.0f, u + e), v) - f(std::max(0.0f, u - e), v), f(u, 0) - f(u, 1))); return p - n * back; }, behind, 20, true);
    }
    void folded(float w, float h, float open, int left, int right, int outside) {
        const float a = (PI - open) / 2, r = 0.8f;
        const auto bend = [=](float s) { const float q = sqrtf(s * s + r * r) - r; return V{s * cosf(a) + 0, 0, q * sinf(a)}; };
        const auto half = [&](float x0, float x1, int stuff, float u0, float u1) {
            const uint32_t from = uint32_t(t.p.size());
            leaf(40, 0.45f, stuff, outside, 0, [&](float u, float v) { const float k = x0 < 0 ? 1 - (1 - u) * (1 - u) : u * u; V p = bend(x0 + (x1 - x0) * k); p.y = (0.5f - v) * h; return p; });
            for (uint32_t i = from; i < t.p.size(); ++i) if (t.p[i].stuff == float(stuff) && t.p[i].u < 10) { const float u = t.p[i].u, k = x0 < 0 ? 1 - (1 - u) * (1 - u) : u * u; t.p[i].u = u0 + (u1 - u0) * k; }
        };
        const bool wide = left == PRINT && right == PRINT;
        half(-w, 0, left, 0, wide ? 0.5f : 1);
        half(0, w, right, wide ? 0.5f : 0, 1);
        for (float y : {-h / 2, h / 2}) for (int s : {-1, 1}) for (int i = 0; i < 40; ++i) {
            const V p = bend(float(s) * w * float(i) / 40), q = bend(float(s) * w * float(i + 1) / 40), up{0, y > 0 ? 1.0f : -1.0f, 0};
            const V o = V{0, 0, -0.45f};
            const uint32_t c[4] = {put(p + V{0, y, 0}, up, 9, 9, PAPER), put(q + V{0, y, 0}, up, 9, 9, PAPER), put(q + V{0, y, 0} + o, up, 9, 9, PAPER), put(p + V{0, y, 0} + o, up, 9, 9, PAPER)};
            if ((y > 0) == (s > 0)) quad(c[0], c[1], c[2], c[3]); else quad(c[3], c[2], c[1], c[0]);
        }
        t.fit = {wide ? w * 2 : w, h};
    }
    void card(float w, float h, float thick, float round, int side = PAPER, int back = PAPER) { plate(rect(-w / 2, 0, w / 2, h, round), 0, thick, 0, PRINT, side, back, {-w / 2, 0, w / 2, h}); }
};

struct Grid { int w, h; std::vector<float> d; };
void reach_(Grid* g) {
    const auto line = [](float* f, int n, int step) {
        static thread_local std::vector<float> in, z; static thread_local std::vector<int> v;
        in.resize(size_t(n)); z.resize(size_t(n) + 1); v.resize(size_t(n));
        for (int i = 0; i < n; ++i) in[size_t(i)] = f[i * step];
        int k = 0;
        v[0] = 0; z[0] = -1e20f; z[1] = 1e20f;
        for (int q = 1; q < n; ++q) {
            float s;
            for (;;) { const int r = v[size_t(k)]; s = ((in[size_t(q)] + float(q * q)) - (in[size_t(r)] + float(r * r))) / float(2 * q - 2 * r); if (s > z[size_t(k)] || !k) break; --k; }
            if (s <= z[size_t(k)]) { v[size_t(k)] = q; z[size_t(k) + 1] = 1e20f; continue; }
            ++k; v[size_t(k)] = q; z[size_t(k)] = s; z[size_t(k) + 1] = 1e20f;
        }
        k = 0;
        for (int q = 0; q < n; ++q) { while (z[size_t(k) + 1] < float(q)) ++k; const int r = v[size_t(k)]; f[q * step] = float((q - r) * (q - r)) + in[size_t(r)]; }
    };
    for (int x = 0; x < g->w; ++x) line(&g->d[size_t(x)], g->h, g->w);
    for (int y = 0; y < g->h; ++y) line(&g->d[size_t(y) * size_t(g->w)], g->w, 1);
    for (float& f : g->d) f = sqrtf(f);
}
std::vector<std::vector<P2>> rings(const Grid& g, float level) {
    std::vector<std::vector<P2>> all;
    std::vector<int> next(size_t(g.w) * size_t(g.h) * 2, -1);
    std::vector<P2> at(next.size());
    const auto f = [&](int x, int y) { return level - g.d[size_t(y) * size_t(g.w) + size_t(x)]; };
    const auto cut = [&](int x, int y, bool down) { const int i = (y * g.w + x) * 2 + down; const float a = f(x, y), b = down ? f(x, y + 1) : f(x + 1, y), t = a / (a - b); at[size_t(i)] = down ? P2{float(x), float(y) + t} : P2{float(x) + t, float(y)}; return i; };
    for (int y = 0; y + 1 < g.h; ++y) for (int x = 0; x + 1 < g.w; ++x) {
        const int m = (f(x, y) > 0) | (f(x + 1, y) > 0) << 1 | (f(x + 1, y + 1) > 0) << 2 | (f(x, y + 1) > 0) << 3;
        if (!m || m == 15) continue;
        const auto e = [&](int k) { return k == 0 ? cut(x, y, false) : k == 1 ? cut(x + 1, y, true) : k == 2 ? cut(x, y + 1, false) : cut(x, y, true); };
        const auto go = [&](int a, int b) { next[size_t(e(a))] = e(b); };
        switch (m) {
        case 1: go(0, 3); break; case 2: go(1, 0); break; case 3: go(1, 3); break; case 4: go(2, 1); break;
        case 5: go(0, 3); go(2, 1); break; case 6: go(2, 0); break; case 7: go(2, 3); break; case 8: go(3, 2); break;
        case 9: go(0, 2); break; case 10: go(1, 0); go(3, 2); break; case 11: go(1, 2); break; case 12: go(3, 1); break;
        case 13: go(0, 1); break; default: go(3, 0);
        }
    }
    std::vector<bool> seen(next.size());
    for (size_t i = 0; i < next.size(); ++i) {
        if (next[i] < 0 || seen[i]) continue;
        std::vector<P2> r;
        int k = int(i);
        while (k >= 0 && !seen[size_t(k)]) { seen[size_t(k)] = true; r.push_back(at[size_t(k)]); k = next[size_t(k)]; }
        if (r.size() > 8) all.push_back(std::move(r));
    }
    return all;
}
}  // namespace

std::vector<uint8_t> lines(const uint32_t* px, int w, int h) {
    const size_t W = size_t(w) + 1;
    std::vector<uint8_t> o(size_t(w) * size_t(h));
    std::vector<uint32_t> sum(W * (size_t(h) + 1));
    const auto grey = [](uint32_t p) { const uint32_t a = p >> 24; return ((p >> 16 & 255) * 77 + (p >> 8 & 255) * 150 + (p & 255) * 29) / 256 * a / 255 + 255 - a; };
    for (int y = 0; y < h; ++y) { uint32_t run = 0; for (int x = 0; x < w; ++x) { run += grey(px[size_t(y) * size_t(w) + size_t(x)]); sum[size_t(y + 1) * W + size_t(x) + 1] = sum[size_t(y) * W + size_t(x) + 1] + run; } }
    const int r = std::max(3, std::max(w, h) / 200);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const int x0 = std::max(0, x - r), x1 = std::min(w, x + r + 1), y0 = std::max(0, y - r), y1 = std::min(h, y + r + 1);
        const uint32_t all = sum[size_t(y1) * W + size_t(x1)] - sum[size_t(y0) * W + size_t(x1)] - sum[size_t(y1) * W + size_t(x0)] + sum[size_t(y0) * W + size_t(x0)];
        const uint32_t p = px[size_t(y) * size_t(w) + size_t(x)];
        const float g = float(grey(p)), below = float(all) / float((x1 - x0) * (y1 - y0)) - g;
        o[size_t(y) * size_t(w) + size_t(x)] = uint8_t(std::max(0.0f, std::min(1.0f, (below - 26) / 26)) * std::max(0.0f, std::min(1.0f, (170 - g) / 40)) * float(p >> 24) + 0.5f);
    }
    return o;
}

std::vector<uint8_t> like(const uint32_t* px, int w, int h, uint32_t color) {
    struct Hue { float a, s, v; };
    const auto split = [](uint32_t c) { const float r = float(c >> 16 & 255) / 255, g = float(c >> 8 & 255) / 255, b = float(c & 255) / 255, hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b)), d = hi - lo; Hue o{0, hi > 0 ? d / hi : 0, hi}; if (d > 1e-4f) o.a = hi == r ? (g - b) / d : hi == g ? 2 + (b - r) / d : 4 + (r - g) / d; return o; };
    const auto ramp = [](float x, float a, float b) { return std::max(0.0f, std::min(1.0f, (x - a) / (b - a))); };
    const Hue to = split(color);
    std::vector<uint8_t> o(size_t(w) * size_t(h));
    for (size_t i = 0; i < o.size(); ++i) {
        const Hue q = split(px[i]);
        float k;
        if (to.s < 0.15f) k = ramp(0.16f - std::max(fabsf(q.v - to.v), fabsf(q.s - to.s)), 0, 0.06f);
        else { float d = fabsf(q.a - to.a); d = std::min(d, 6 - d); k = ramp(0.44f - d, 0, 0.16f) * ramp(q.s, to.s * 0.30f, to.s * 0.52f) * ramp(q.v, to.v * 0.25f, to.v * 0.45f); }
        o[i] = uint8_t(k * float(px[i] >> 24) + 0.5f);
    }
    return o;
}

std::vector<uint32_t> fill(const std::vector<P2>& p) {
    std::vector<uint32_t> left(p.size()), o;
    for (size_t i = 0; i < p.size(); ++i) left[i] = uint32_t(i);
    size_t i = 0, idle = 0;
    while (left.size() > 3 && idle <= left.size()) {
        const size_t n = left.size();
        i %= n;
        const uint32_t a = left[(i + n - 1) % n], b = left[i], c = left[(i + 1) % n];
        const float s = cross2(p[a], p[b], p[c]);
        bool ear = s > 0;
        if (ear) for (uint32_t k : left) if (k != a && k != b && k != c && cross2(p[a], p[b], p[k]) >= 0 && cross2(p[b], p[c], p[k]) >= 0 && cross2(p[c], p[a], p[k]) >= 0) { ear = false; break; }
        if (ear || fabsf(s) < 1e-9f) { if (ear) o.insert(o.end(), {a, b, c}); left.erase(left.begin() + long(i)); idle = 0; i += 1; } else { ++i; ++idle; }
    }
    if (left.size() == 3) o.insert(o.end(), {left[0], left[1], left[2]});
    return o;
}

std::vector<P2> outline(const uint32_t* px, int w, int h, float longest, float border, Area* art) {
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (px[size_t(y) * size_t(w) + size_t(x)] >> 24 > 90) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
    if (x1 <= x0) { x0 = y0 = 0; x1 = w; y1 = h; }
    const float mm = longest / float(std::max(x1 - x0, y1 - y0));
    *art = {-float(x1 + x0) / 2 * mm, -float(h - y1) * mm, (float(w) - float(x1 + x0) / 2) * mm, float(y1) * mm};
    const float cell = float(std::max(x1 - x0, y1 - y0)) / 200, step = cell * mm;
    const int pad = int((border + 33) / step) + 3, gw = int(float(x1 - x0) / cell) + 1 + 2 * pad, gh = int(float(y1 - y0) / cell) + 1 + 2 * pad;
    Grid g{gw, gh, std::vector<float>(size_t(gw) * size_t(gh), 1e12f)};
    const Grid empty = g;
    bool any = false;
    for (int y = pad; y < gh - pad; ++y) for (int x = pad; x < gw - pad; ++x) {
        const int a = x0 + int(float(x - pad) * cell), b = y0 + int(float(y - pad) * cell), c = std::min(x1, std::max(a + 1, x0 + int(float(x - pad + 1) * cell))), d = std::min(y1, std::max(b + 1, y0 + int(float(y - pad + 1) * cell)));
        bool on = false;
        for (int j = b; j < d && !on; ++j) for (int i = a; i < c && !on; ++i) on = px[size_t(j) * size_t(w) + size_t(i)] >> 24 > 90;
        if (on) { g.d[size_t(y) * size_t(gw) + size_t(x)] = 0; any = true; }
    }
    if (!any) for (int y = pad; y < gh - pad; ++y) for (int x = pad; x < gw - pad; ++x) g.d[size_t(y) * size_t(gw) + size_t(x)] = 0;
    reach_(&g);
    std::vector<P2> best;
    for (float more : {0.8f, 2.0f, 4.0f, 7.0f, 11.0f, 18.0f, 30.0f}) {
        Grid back = empty;
        for (size_t i = 0; i < g.d.size(); ++i) if (g.d[i] >= (border + more) / step) back.d[i] = 0;
        reach_(&back);
        const float most = 1e6f;
        for (float& f : back.d) f = std::min(most, f);
        Grid turned = back;
        for (float& f : turned.d) f = more / step - f;
        const auto all = rings(turned, 0);
        int outer = 0;
        float large = 0;
        for (const auto& r : all) { const float s = area(r); if (fabsf(s) > fabsf(large)) large = s; }
        for (const auto& r : all) { const float s = area(r); if (s * large > 0) ++outer; if (s == large) best = r; }
        if (outer <= 1) break;
        if (more < 30) continue;
        std::vector<P2> p;
        for (const auto& r : rings(g, border / step)) p.insert(p.end(), r.begin(), r.end());
        std::sort(p.begin(), p.end(), [](P2 a, P2 b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
        std::vector<P2> hull(p.size() * 2 + 2);
        size_t k = 0;
        for (size_t i = 0; i < p.size(); ++i) { while (k > 1 && cross2(hull[k - 2], hull[k - 1], p[i]) <= 0) --k; hull[k++] = p[i]; }
        for (size_t i = p.size() - 1, low = k + 1; i-- > 0;) { while (k >= low && cross2(hull[k - 2], hull[k - 1], p[i]) <= 0) --k; hull[k++] = p[i]; }
        best.clear();
        for (size_t i = 0; i + 1 < k; ++i) { const P2 a = hull[i], b = hull[i + 1]; const int cuts = std::max(1, int(hypotf(b.x - a.x, b.y - a.y) / 2)); for (int q = 0; q < cuts; ++q) { const float t = float(q) / float(cuts); best.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}); } }
    }
    if (area(best) > 0) std::reverse(best.begin(), best.end());
    for (P2& p : best) p = {(float(x0) + (p.x + 0.5f - float(pad)) * cell - float(x1 + x0) / 2) * mm, (float(y1 - y0) - (p.y + 0.5f - float(pad)) * cell) * mm};
    for (int k = 0; k < 3; ++k) { std::vector<P2> s = best; const size_t n = s.size(); for (size_t i = 0; i < n; ++i) { const P2 a = s[(i + n - 1) % n], b = s[(i + 1) % n]; best[i] = {(a.x + b.x + 2 * s[i].x) / 4, (a.y + b.y + 2 * s[i].y) / 4}; } }
    std::vector<P2> slim;
    float run = 0;
    for (size_t i = 0; i < best.size(); ++i) {
        const size_t n = best.size();
        const P2 a = best[(i + n - 1) % n], b = best[i], c = best[(i + 1) % n];
        run += hypotf(b.x - a.x, b.y - a.y);
        const float bend = fabsf(cross2(a, b, c)) / std::max(1e-9f, hypotf(b.x - a.x, b.y - a.y) * hypotf(c.x - b.x, c.y - b.y));
        if (run * (bend * 6 + 0.12f) > step * 1.1f || slim.empty()) { slim.push_back(b); run = 0; }
    }
    if (area(slim) < 0) std::reverse(slim.begin(), slim.end());
    return slim;
}

Thing make(const Order& o, const uint32_t* px, int w, int h) {
    Make m;
    Thing& t = m.t;
    Size s = SIZE[o.kind][std::max(0, std::min(SIZES - 1, o.size))];
    if (s.w <= 0) s = SIZE[o.kind][0];
    const float aspect = float(w) / float(std::max(1, h));
    const auto lie = [&](size_t from = 0) { m.lay({from}); t.flat = true; t.yaw = 0.35f; t.pitch = 0.95f; };
    const auto turned = [&] { if ((aspect > 1) != (s.w > s.h)) std::swap(s.w, s.h); };
    switch (o.kind) {
    case BADGE:
        t.fit = {s.h, s.h};
        t.round = true;
        if (o.pose == 0) { m.badge(s.w, s.h); m.move({0}, -0.16f, 0, {}); t.yaw = 0.5f; t.pitch = 0.12f; }
        else for (int i = 0; i < 3; ++i) { const auto k = m.mark(); m.badge(s.w, s.h); const float a = float(i) * 2.0944f + 0.5236f, r = s.w * 0.62f; m.move(k, -PI / 2 + (i == 1 ? 0.0f : 0.05f), float(i - 1) * 0.35f, {cosf(a) * r, 0, sinf(a) * r}); if (i == 2) { t.flat = true; t.pitch = 0.92f; t.yaw = 0.2f; } }
        break;
    case BOOK: case SOFT_BOOK:
        if (o.pose == 2) { const float a = std::min(s.w, s.h), b = std::max(s.w, s.h); m.spread(a, b, o.kind == BOOK); lie(); t.yaw = 0.25f; }
        else { m.book(s.w, s.h, o.kind == BOOK, o.crop == AROUND); if (o.pose == 1) { lie(); t.yaw = 0.5f; t.pitch = 0.75f; } else { m.move({0}, 0, 0, {}); t.yaw = -0.5f; t.pitch = 0.13f; } }
        break;
    case STAND: {
        Area a;
        std::vector<P2> p = outline(px, w, h, s.w - 5, 2.5f, &a);
        float low = 1e9f, at = 0, many = 0;
        for (const P2& q : p) low = std::min(low, q.y);
        for (const P2& q : p) if (q.y < low + 4) { at += q.x; ++many; }
        at /= std::max(1.0f, many);
        for (P2& q : p) { q.y -= low; q.x -= at; }
        a = {a.x0 - at, a.y0 - low, a.x1 - at, a.y1 - low};
        const float foot = s.h / 2, tab = std::min(10.0f, foot * 0.4f);
        m.plate(p, -0.02f, 0.02f, 0, INKED, -1, INKED, a);
        m.t.tri.resize(m.t.tri.size());
        m.plate(p, -1.5f, 1.5f, 0.35f, CLEAR, CLEAR, CLEAR, a);
        m.plate(Make::rect(-tab, -2.9f, tab, 1.2f, 0.6f, 2), -1.45f, 1.45f, 0, CLEAR, CLEAR, CLEAR, a);
        const auto k = m.mark();
        m.plate(Make::disc(0, 0, foot, 72), -3, 0, 0.35f, CLEAR, CLEAR, CLEAR, a);
        m.move(k, -PI / 2, 0, {});
        t.fit = {a.x1 - a.x0, a.y1 - a.y0};
        t.yaw = 0.45f; t.pitch = 0.17f;
        break;
    }
    case CHARM: {
        Area a;
        const std::vector<P2> p = outline(px, w, h, s.w - 5, 2.5f, &a);
        float high = -1e9f, at = 0;
        for (const P2& q : p) high = std::max(high, q.y);
        { float n = 0; for (const P2& q : p) if (q.y > high - 1.5f) { at += q.x; ++n; } at /= std::max(1.0f, n); }
        m.plate(p, -0.02f, 0.02f, 0, INKED, -1, INKED, a);
        m.plate(p, -1.5f, 1.5f, 0.35f, CLEAR, CLEAR, CLEAR, a);
        const float y = high + 2.4f;
        for (int i = 0; i < 48; ++i) {
            const float q0 = float(i) / 48 * 2 * PI, q1 = float(i + 1) / 48 * 2 * PI;
            const auto at_ = [&](float r, float q, float z) { return V{at + cosf(q) * r, y + sinf(q) * r, z}; };
            for (int z : {-1, 1}) { const V n{0, 0, float(z)}; const float zz = 1.5f * float(z); const uint32_t c[4] = {m.put(at_(1.6f, q0, zz), n, 1, 0, CLEAR), m.put(at_(3.8f, q0, zz), n, 1, 0, CLEAR), m.put(at_(3.8f, q1, zz), n, 1, 0, CLEAR), m.put(at_(1.6f, q1, zz), n, 1, 0, CLEAR)}; if (z > 0) m.quad(c[0], c[1], c[2], c[3], true); else m.quad(c[3], c[2], c[1], c[0], true); }
            for (int in : {0, 1}) { const float r = in ? 1.6f : 3.8f, f = in ? -1.0f : 1.0f; const V n0{cosf(q0) * f, sinf(q0) * f, 0}, n1{cosf(q1) * f, sinf(q1) * f, 0}; const uint32_t c[4] = {m.put(at_(r, q0, -1.5f), n0, 0, 0, CLEAR), m.put(at_(r, q1, -1.5f), n1, 0, 0, CLEAR), m.put(at_(r, q1, 1.5f), n1, 0, 0, CLEAR), m.put(at_(r, q0, 1.5f), n0, 0, 0, CLEAR)}; if (in) m.quad(c[3], c[2], c[1], c[0], true); else m.quad(c[0], c[1], c[2], c[3], true); }
        }
        const auto loop = [&](float cx, float cy, float rx, float ry, float r, bool side) { std::vector<V> q; for (int i = 0; i < 40; ++i) { const float k = float(i) / 40 * 2 * PI; q.push_back(side ? V{cx, cy + sinf(k) * ry, cosf(k) * rx} : V{cx + cosf(k) * rx, cy + sinf(k) * ry, 0}); } m.tube(q, r, STEEL, true, 10); };
        float up = y + 2.6f;
        loop(at, up, 3.4f, 3.4f, 0.55f, true); up += 3.4f;
        for (int i = 0; i < 4; ++i) { loop(at, up + 1.9f, 1.5f, 2.5f, 0.5f, i & 1); up += 3.9f; }
        loop(at, up + 11.6f, 12, 12, 0.95f, false);
        t.fit = {a.x1 - a.x0, a.y1 - a.y0};
        if (o.pose == 0) { t.hung = true; for (Point& q : t.p) q.p.z += 5; t.p.push_back({{at, 0, 0}, {0, 0, 1}, 9, 9, float(STEEL)}); t.yaw = 0.35f; t.pitch = 0.1f; } else { lie(); t.pitch = 1.05f; }
        break;
    }
    case ENVELOPE: {
        turned();
        const float W = s.w / 2, H = s.h, dip = H * 0.52f;
        if (o.pose == 0) {
            m.plate(Make::rect(-W, 0, W, H, 1.2f, 3), 0, 1.1f, 0.4f, PRINT, BODY, BODY, {-W, 0, W, H});
            const auto k = m.mark();
            m.plate({{-W + 0.4f, 0.4f}, {W - 0.4f, 0.4f}, {2, H * 0.55f}, {-2, H * 0.55f}}, 0, 0.35f, 0.1f, BODY, BODY, BODY, {0, 0, 1, 1});
            m.plate({{W - 0.4f, H - 0.4f}, {-W + 0.4f, H - 0.4f}, {-3, dip * 0.82f}, {3, dip * 0.82f}}, 0.35f, 0.75f, 0.1f, BODY, BODY, BODY, {0, 0, 1, 1});
            m.move(k, 0, 0, {}, PI);
            m.move({0}, -0.14f, 0, {});
            t.fit = {s.w, s.h}; t.yaw = 0.45f; t.pitch = 0.14f;
        } else {
            m.plate(Make::rect(-W, 0, W, H, 1.2f, 3), 0, 0.3f, 0, PAPER, BODY, BODY, {0, 0, 1, 1});
            const auto k = m.mark();
            m.plate({{-W + 0.6f, 0}, {W - 0.6f, 0}, {4, dip * 1.05f}, {-4, dip * 1.05f}}, 0, 0.3f, 0, PAPER, BODY, BODY, {0, 0, 1, 1});
            m.move(k, -0.22f, 0, {0, H, 0});
            const float cw = s.w - 7, ch = s.h - 6;
            const auto c = m.mark();
            m.plate(Make::rect(-cw / 2, 0, cw / 2, ch, 0.8f, 3), 0, 0.4f, 0, PRINT, PAPER, PAPER, {-cw / 2, 0, cw / 2, ch});
            m.move(c, 0, 0, {0, H * 0.38f, 0.6f});
            m.plate({{-W, 0.6f}, {-W + 0.6f, 0}, {W - 0.6f, 0}, {W, 0.6f}, {W, H - 1}, {7, H * 0.50f + 3.6f}, {4, H * 0.50f + 1.3f}, {0, H * 0.50f}, {-4, H * 0.50f + 1.3f}, {-7, H * 0.50f + 3.6f}, {-W, H - 1}}, 1.4f, 1.75f, 0.1f, BODY, BODY, BODY, {0, 0, 1, 1});
            const auto low = m.mark();
            m.plate({{-W + 1, 0}, {W - 1, 0}, {5, H * 0.45f - 2}, {2, H * 0.45f}, {-2, H * 0.45f}, {-5, H * 0.45f - 2}}, 0, 0.4f, 0.1f, BODY, BODY, BODY, {0, 0, 1, 1});
            m.move(low, 0.035f, 0, {0, 0.3f, 1.75f});
            m.move({0}, -0.1f, 0, {});
            t.fit = {cw, ch}; t.yaw = 0.3f; t.pitch = 0.14f;
        }
        break;
    }
    case TICKET: case POSTCARD: case BOARD: {
        turned();
        const float thick = o.kind == BOARD ? 2.0f : o.kind == TICKET ? 0.45f : 0.38f, round = o.kind == TICKET ? 3.0f : 0;
        const int n = o.kind == BOARD || o.pose == 0 ? 1 : 3;
        for (int i = 0; i < n; ++i) {
            const auto k = m.mark();
            if (o.kind == BOARD) { m.plate(Make::rect(-s.w / 2 + 1.2f, 1.2f, s.w / 2 - 1.2f, s.h - 1.2f, 0), thick, thick + 0.12f, 0, PRINT, PAPER, -1, {-s.w / 2, 0, s.w / 2, s.h}); m.plate(Make::rect(-s.w / 2, 0, s.w / 2, s.h, 0.8f, 2), 0, thick, 0, BRASS, BRASS, PAPER, {0, 0, 1, 1}); }
            else m.card(s.w, s.h, thick, round);
            if (n > 1) m.move(k, 0, float(i - 1) * -0.24f, {float(i - 1) * s.w * 0.16f, float(i) * -s.h * 0.05f, float(i) * 1.1f});
        }
        if (n > 1) { lie(); t.yaw = 0.15f; } else { m.move({0}, -0.15f, 0, {}); t.yaw = 0.45f; t.pitch = 0.13f; }
        t.fit = {s.w, s.h};
        break;
    }
    case INSTANT: {
        const float in_w = s.w > 60 ? 62.0f : 46.0f, in_h = 62;
        const int n = o.pose == 0 ? 1 : 3;
        for (int i = 0; i < n; ++i) {
            const auto k = m.mark();
            m.plate(Make::rect(-s.w / 2, 0, s.w / 2, s.h, 1.6f, 4), 0, 0.5f, 0.1f, PAPER, PAPER, DARK, {0, 0, 1, 1});
            m.plate(Make::rect(-in_w / 2, s.h - in_h - 6.5f, in_w / 2, s.h - 6.5f, 0), 0.44f, 0.56f, 0, PRINT, PAPER, -1, {-in_w / 2, s.h - in_h - 6.5f, in_w / 2, s.h - 6.5f});
            if (n > 1) m.move(k, 0, float(i - 1) * -0.3f, {float(i - 1) * s.w * 0.62f, i == 1 ? 8.0f : 0.0f, float(i) * 1.0f});
        }
        if (n > 1) { lie(); t.yaw = 0.15f; } else { m.move({0}, -0.15f, 0, {}); t.yaw = 0.4f; t.pitch = 0.13f; }
        t.fit = {in_w, in_h};
        break;
    }
    case SCROLL: {
        turned();
        const float W = s.w / 2, H = s.h / 2;
        const auto cloth = [&](float u, float v) { return V{(u * 2 - 1) * W, (1 - v * 2) * H, 14 + 3.0f * sinf(u * 9 + v * 2) * v + 2.0f * sinf(u * 4 + 1) * v}; };
        m.sheet(60, 60, cloth, CLOTH);
        m.sheet(60, 60, [&](float u, float v) { V p = cloth(u, v); p.z -= 0.4f; return p; }, PAPER, 0, true);
        for (float y : {H, -H}) m.tube({{-W - 9, y, 14}, {W + 9, y, 14}}, 7, DARK, false, 20);
        m.tube({{-W * 0.8f, H + 5, 14}, {0, H + W * 0.28f, 4}, {W * 0.8f, H + 5, 14}}, 1.1f, PAPER, false, 8);
        t.p.push_back({{0, 0, 0}, {0, 0, 1}, 9, 9, float(PAPER)});
        t.hung = true; t.fit = {s.w, s.h}; t.yaw = 0.35f; t.pitch = 0.06f;
        break;
    }
    case MUG: {
        const float R = s.w / 2, H = s.h, in_ = R - 4;
        std::vector<Make::Turn> p = {{0, 1.5f, 0, GLAZE, true}, {R - 9, 1.5f, 0, GLAZE, true}, {R - 8, 0, 0, GLAZE, true}, {R - 5.5f, 0, 0, GLAZE, false}};
        for (int i = 1; i <= 6; ++i) { const float a = float(i) / 6 * PI / 2; p.push_back({R - 5.5f + 5.5f * sinf(a), 5.5f * (1 - cosf(a)), 0, GLAZE, false}); }
        p.push_back({R, H - 2, 0, GLAZE, false});
        for (int i = 1; i <= 8; ++i) { const float a = float(i) / 8 * PI; p.push_back({R - 2 + 2 * cosf(a), H - 2 + 2 * sinf(a), 0, BODY, false}); }
        p.push_back({in_, 9, 0, BODY, false}); p.push_back({in_ - 5, 5, 0, BODY, false}); p.push_back({0, 4.5f, 0, BODY, true});
        for (auto& q : p) q.stuff = GLAZE;
        const size_t rim = p.size() - 11;
        m.lathe(p, 96, true, [&](const Make::Turn& q, float a) { const bool out = &q >= &p[0] && size_t(&q - &p[0]) <= rim; return out ? P2{0.5f + a * R / 200, 1 - (q.h - 5) / 85} : P2{9, 9}; });
        std::vector<V> h_;
        for (int i = 0; i <= 28; ++i) { const float a = -PI / 2 + float(i) / 28 * PI; h_.push_back({R - 3 + 27 * powf(std::max(0.0f, cosf(a)), 0.72f), H * 0.5f + 28 * sinf(a), 0}); }
        m.tube(h_, 5, GLAZE, false, 20);
        t.fit = {200, 85}; t.yaw = -0.35f; t.pitch = 0.24f;
        break;
    }
    case CUSHION: {
        const float q = std::min(1.45f, std::max(0.7f, aspect)), W = s.w / 2 * std::min(1.0f, q), H = s.w / 2 * std::min(1.0f, 1 / q);
        const auto side = [&](float f) { return [=](float u, float v) { const float a = u * 2 - 1, b = v * 2 - 1, x = 1 - 0.07f * (1 - b * b) * fabsf(a), y = 1 - 0.07f * (1 - a * a) * fabsf(b); return V{a * x * W, -b * y * H, f * (72 * powf(std::max(0.0f, (1 - a * a) * (1 - b * b)), 0.42f) + 0.5f)}; }; };
        m.sheet(90, 90, side(1), CLOTH);
        m.sheet(90, 90, side(-1), CLOTH, 20, true);
        m.move({0}, -0.2f, 0, {});
        t.fit = {W * 2, H * 2}; t.yaw = 0.4f; t.pitch = 0.16f;
        break;
    }
    case FOLD: {
        const bool wide = o.pose == 0;
        const float shape = std::max(0.4f, std::min(2.6f, wide ? aspect / 2 : aspect)), h_ = s.w / std::max(1.0f, shape), w_ = h_ * shape;
        if (o.pose == 2) {
            m.folded(w_, h_, 0.85f, PAPER, PAPER, PRINT);
            for (Point& p : t.p) if (p.stuff == float(PRINT)) { if (p.p.x > 0) p.stuff = BODY; p.u = 1 - (p.u - 20); p.v -= 20; }
            m.move({0}, 0, 0, {}, PI - 0.46f);
            t.fit = {w_, h_}; t.yaw = -0.35f; t.pitch = 0.1f;
        } else {
            m.folded(w_, h_, 2.62f, wide ? PRINT : PAPER, PRINT, BODY);
            t.yaw = 0.16f; t.pitch = 0.1f;
        }
        break;
    }
    default: {
        const float W = s.w / 2;
        m.plate(Make::rect(-W, 0, W, s.h, 11, 12), 0, 10, 3, PRINT, PRINT, DARK, {-W, 0, W, s.h});
        const auto k = m.mark();
        m.plate(Make::rect(0, 0, 27, 29, 8, 8), 9.5f, 11.6f, 0.8f, BODY, BODY, -1, {0, 0, 1, 1});
        for (const P2 c : {P2{8, 21}, P2{8, 8}, P2{19, 14.5f}}) { m.plate(Make::disc(c.x, c.y, 5.2f, 40), 11, 12.8f, 0.5f, DARK, STEEL, -1, {0, 0, 1, 1}); }
        m.move(k, 0, 0, {-W + 5, s.h - 34, 0});
        if (o.pose == 1) lie(); else m.move({0}, -0.12f, 0, {});
        t.fit = {s.w, s.h}; 
    }
    }
    t.fit.whole = o.crop == WHOLE;
    if (!t.hung) m.ground();
    return std::move(m.t);
}
}  // namespace goods
