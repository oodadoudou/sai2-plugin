// Clay laid anew on a grid, the shapes to begin with, and files.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <unordered_map>
#include "clay.h"

namespace clay {
namespace {
constexpr float BAND = 1.8f;            // how far from the surface distances are right, in cells
constexpr int THICK = 12;               // layers one thread does at a time

struct Grid {
    int nx = 0, ny = 0, nz = 0;         // nodes; the outermost ones are always outside
    V lo;
    float cell = 1;
    V at(int x, int y, int z) const { return {lo.x + cell * float(x), lo.y + cell * float(y), lo.z + cell * float(z)}; }
};
struct Slab {                           // nodes of layers z0 .. z0 + layers - 1
    int z0 = 0, layers = 0;
    std::vector<float> d;               // signed distance in cells, negative inside
    std::vector<uint32_t> c;
};

inline uint32_t blend(const uint32_t* c, const float* w, int n) {
    float s[3] = {}, sum = 0;
    for (int i = 0; i < n; ++i) { for (int k = 0; k < 3; ++k) s[k] += w[i] * float(c[i] >> (8 * k) & 255); sum += w[i]; }
    uint32_t out = 0;
    for (int k = 0; k < 3; ++k) out |= uint32_t(std::min(255.0f, s[k] / sum + 0.5f)) << (8 * k);
    return out;
}

// The grid leaves points crowded in some places and far apart in others: they slide along the surface until they lie evenly.
void even(Mesh* m) {
    std::vector<V> to(m->p.size());
    const int part = 8192, n = int((m->p.size() + part - 1) / part);
    for (int turn = 0; turn < 5; ++turn) {
        each(n, [&](int k) {
            for (size_t i = size_t(k) * part, z = std::min(m->p.size(), i + part); i < z; ++i) {
                V a;
                float c = 0;
                for (uint32_t r = m->first[i]; r < m->first[i + 1]; ++r) { const uint32_t* t = &m->tri[size_t(m->ring[r]) * 3]; for (int q = 0; q < 3; ++q) if (t[q] != i) { a = a + m->p[t[q]]; ++c; } }
                V d = c > 0 ? a * (1 / c) - m->p[i] : V{};
                bool flat = true;               // not across an edge
                for (uint32_t r = m->first[i]; flat && r < m->first[i + 1]; ++r) flat = dot(m->n[m->tri[size_t(m->ring[r]) * 3]], m->n[i]) > 0.9f;
                d = d - m->n[i] * dot(d, m->n[i]);
                to[i] = m->p[i] + d * (flat ? 0.6f : 0.0f);
            }
        });
        m->p.swap(to);
    }
    m->settle();
}

// Surface nets: one point in every cell the surface goes through, one square across every edge it cuts.
// fill(slab) says how far each node is; it is asked for overlapping slabs and must answer the same each time.
template <class F> Why nets(const Grid& g, F fill, Mesh* out) {
    struct Part { std::vector<V> p; std::vector<uint32_t> c, tri; uint32_t before = 0, last = 0; };
    const int parts = (g.nz - 2 + THICK - 1) / THICK;           // owned layers 1 .. nz - 2
    std::vector<Part> part(size_t(std::max(parts, 0)));
    const size_t row = size_t(g.nx), layer = row * size_t(g.ny);
    each(parts, [&](int k) {
        Part& t = part[size_t(k)];
        Slab s;
        const int z0 = 1 + k * THICK, z1 = std::min(g.nz - 1, z0 + THICK);
        s.z0 = z0 - 1;
        s.layers = z1 - z0 + 2;
        s.d.assign(layer * size_t(s.layers), BAND);
        s.c.assign(layer * size_t(s.layers), BARE);
        fill(s);
        std::vector<uint32_t> id(layer * size_t(s.layers - 1), 0xffffffffu);
        for (int z = 0; z + 1 < s.layers; ++z) {
            const uint32_t begin = uint32_t(t.p.size());
            for (int y = 0; y + 1 < g.ny; ++y) for (int x = 0; x + 1 < g.nx; ++x) {
                const size_t a = size_t(z) * layer + size_t(y) * row + size_t(x);
                const size_t n[8] = {a, a + 1, a + row, a + row + 1, a + layer, a + layer + 1, a + layer + row, a + layer + row + 1};
                float d[8];
                int in = 0;
                for (int i = 0; i < 8; ++i) { d[i] = s.d[n[i]]; in += d[i] < 0; }
                if (in == 0 || in == 8) continue;
                V m;
                float cuts = 0;
                static const int E[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
                for (const auto& e : E) if ((d[e[0]] < 0) != (d[e[1]] < 0)) {
                    const float q = d[e[0]] / (d[e[0]] - d[e[1]]);
                    const int b = e[0], w = e[1] - e[0];
                    m = m + V{float(b & 1) + (w == 1 ? q : 0), float(b >> 1 & 1) + (w == 2 ? q : 0), float(b >> 2) + (w == 4 ? q : 0)};
                    ++cuts;
                }
                m = m * (1 / cuts);
                float w[8];
                for (int turn = 0; turn < 2; ++turn) {      // the middle lies a little too deep on round shapes: out to where the distance is 0
                    const float fx = m.x, fy = m.y, fz = m.z;
                    for (int i = 0; i < 8; ++i) w[i] = (i & 1 ? fx : 1 - fx) * (i & 2 ? fy : 1 - fy) * (i & 4 ? fz : 1 - fz);
                    float v = 0;
                    for (int i = 0; i < 8; ++i) v += w[i] * d[i];
                    auto mix2 = [](float p, float q, float r, float u, float a_, float b_) { return (p * (1 - a_) + q * a_) * (1 - b_) + (r * (1 - a_) + u * a_) * b_; };
                    const V slope{mix2(d[1] - d[0], d[3] - d[2], d[5] - d[4], d[7] - d[6], fy, fz), mix2(d[2] - d[0], d[3] - d[1], d[6] - d[4], d[7] - d[5], fx, fz), mix2(d[4] - d[0], d[5] - d[1], d[6] - d[2], d[7] - d[3], fx, fy)};
                    const float l = dot(slope, slope);
                    if (l < 0.09f) break;
                    m = m - slope * (v / l);
                    m = {std::min(1.0f, std::max(0.0f, m.x)), std::min(1.0f, std::max(0.0f, m.y)), std::min(1.0f, std::max(0.0f, m.z))};
                }
                uint32_t c[8];
                int near_ = 0;
                for (int i = 0; i < 8; ++i) if (fabsf(d[i]) < BAND) { w[near_] = w[i] + 1e-3f; c[near_++] = s.c[n[i]]; }
                id[a] = uint32_t(t.p.size());
                t.p.push_back(g.at(x, y, s.z0 + z) + m * g.cell);
                t.c.push_back(near_ ? blend(c, w, near_) : BARE);
            }
            if (!z) t.before = uint32_t(t.p.size());        // this layer belongs to the part before
            t.last = uint32_t(t.p.size()) - begin;
        }
        // An edge between node a and node b with a square around it, seen from outside counter-clockwise.
        auto square = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool flip) {
            if (flip) std::swap(b, d);
            const V p = t.p[a] - t.p[c], q = t.p[b] - t.p[d];
            if (dot(p, p) <= dot(q, q)) { const uint32_t f[6] = {a, b, c, a, c, d}; t.tri.insert(t.tri.end(), f, f + 6); }
            else { const uint32_t f[6] = {a, b, d, b, c, d}; t.tri.insert(t.tri.end(), f, f + 6); }
        };
        for (int z = 1; z + 1 < s.layers; ++z) for (int y = 1; y + 1 < g.ny; ++y) for (int x = 1; x + 1 < g.nx; ++x) {
            const size_t a = size_t(z) * layer + size_t(y) * row + size_t(x);
            const bool in = s.d[a] < 0;
            if (in != (s.d[a + 1] < 0)) square(id[a - layer - row], id[a - layer], id[a], id[a - row], !in);
            if (in != (s.d[a + row] < 0)) square(id[a - layer - 1], id[a - 1], id[a], id[a - layer], !in);
            if (in != (s.d[a + layer] < 0)) square(id[a - row - 1], id[a - row], id[a], id[a - 1], !in);
        }
    });
    Mesh r;
    size_t points = 0, corners = 0;
    for (const Part& t : part) { points += t.p.size() - t.before; corners += t.tri.size(); }
    if (!corners) return EMPTY;
    if (corners / 3 > MOST) return TOO_FINE;
    r.p.reserve(points); r.color.reserve(points); r.tri.reserve(corners);
    uint32_t base = 0;                  // where this part's own points begin
    for (const Part& t : part) {
        for (uint32_t i : t.tri) r.tri.push_back(base - t.before + i);          // the shared layer is the end of the part before
        r.p.insert(r.p.end(), t.p.begin() + t.before, t.p.end());
        r.color.insert(r.color.end(), t.c.begin() + t.before, t.c.end());
        base += uint32_t(t.p.size()) - t.before;
    }
    r.settle();
    even(&r);
    *out = std::move(r);
    return FINE;
}

// The point of a triangle nearest to p: how much of each corner.
V nearest(V p, V a, V b, V c) {
    const V ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return {1, 0, 0};
    const V bp = p - b;
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return {0, 1, 0};
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { const float v = d1 - d3 > 0 ? d1 / (d1 - d3) : 0; return {1 - v, v, 0}; }
    const V cp = p - c;
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return {0, 0, 1};
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { const float w = d2 - d6 > 0 ? d2 / (d2 - d6) : 0; return {1 - w, 0, w}; }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const float s = (d4 - d3) + (d5 - d6), w = s > 0 ? (d4 - d3) / s : 0; return {0, 1 - w, w}; }
    const float s = 1 / (va + vb + vc);
    return {1 - (vb + vc) * s, vb * s, vc * s};
}
}  // namespace

Why remesh(const Mesh& in, int detail, Mesh* out) {
    if (in.tri.empty()) return EMPTY;
    Box b;
    for (uint32_t i : in.tri) b.add(in.p[i]);
    const V size = b.hi - b.lo;
    const float longest = std::max({size.x, size.y, size.z});
    if (!(longest > 1e-9f) || !(longest < 1e9f)) return EMPTY;
    Grid g;
    g.cell = longest / float(std::max(8, detail));
    const float edge = 2.37f;           // not a whole number: flat sides do not lie exactly on the nodes
    g.lo = b.lo - V{edge, edge, edge} * g.cell;
    g.nx = int(size.x / g.cell + 2 * edge) + 2; g.ny = int(size.y / g.cell + 2 * edge) + 2; g.nz = int(size.z / g.cell + 2 * edge) + 2;
    if (double(g.nx) * g.ny * g.nz > 4e8) return TOO_FINE;

    // Everything in cells from here on. Which triangles reach which part.
    std::vector<V> p(in.p.size());
    for (size_t i = 0; i < p.size(); ++i) p[i] = (in.p[i] - g.lo) * (1 / g.cell);
    const int parts = (g.nz - 2 + THICK - 1) / THICK;
    std::vector<std::vector<uint32_t>> of(static_cast<size_t>(std::max(0, parts)));
    for (size_t t = 0; t < in.tri.size() / 3; ++t) {
        const V a = p[in.tri[t * 3]], q = p[in.tri[t * 3 + 1]], c = p[in.tri[t * 3 + 2]];
        const float lo = std::min({a.z, q.z, c.z}) - BAND, hi = std::max({a.z, q.z, c.z}) + BAND;
        for (int k = std::max(0, (int(lo) - 2) / THICK - 1); k < parts; ++k) {
            const int z0 = k * THICK, z1 = z0 + THICK + 1;
            if (z0 > hi) break;
            if (float(z1) >= lo) of[size_t(k)].push_back(uint32_t(t));
        }
    }
    const size_t row = size_t(g.nx), layer = row * size_t(g.ny);
    return nets(g, [&](Slab& s) {
        const auto& list = of[size_t((s.z0) / THICK)];
        std::vector<int16_t> wind(s.d.size() , 0);          // the change of the winding number at each node, along x
        const float zs = float(s.z0), ze = float(s.z0 + s.layers - 1);
        struct Piece { V a, b, c; uint32_t ca, cb, cc; int deep; };
        std::vector<Piece> stack;
        for (uint32_t t : list) {
            const uint32_t* q = &in.tri[size_t(t) * 3];
            const V v[3] = {p[q[0]], p[q[1]], p[q[2]]};
            // Rows of nodes, a hair beside the whole numbers, that go through it.
            {
                const double oy = 1.7e-4, oz = 2.9e-4;
                const int y0 = std::max(0, int(ceil(double(std::min({v[0].y, v[1].y, v[2].y})) - oy))), y1 = std::min(g.ny - 1, int(floor(double(std::max({v[0].y, v[1].y, v[2].y})) - oy)));
                const int l0 = std::max(s.z0, int(ceil(double(std::min({v[0].z, v[1].z, v[2].z})) - oz))), l1 = std::min(s.z0 + s.layers - 1, int(floor(double(std::max({v[0].z, v[1].z, v[2].z})) - oz)));
                auto side = [&](int i, int j, double y, double z) {     // the same number, turned round, from both triangles at an edge
                    double sign = 1;
                    if (q[i] > q[j]) { std::swap(i, j); sign = -1; }
                    const double e = (double(v[j].y) - v[i].y) * (z - v[i].z) - (double(v[j].z) - v[i].z) * (y - v[i].y);
                    return sign * (e == 0 ? 1e-300 : e);
                };
                for (int z = l0; z <= l1; ++z) for (int y = y0; y <= y1; ++y) {
                    const double e0 = side(1, 2, y + oy, z + oz), e1 = side(2, 0, y + oy, z + oz), e2 = side(0, 1, y + oy, z + oz);
                    const bool out_ = e0 > 0 && e1 > 0 && e2 > 0, in_ = e0 < 0 && e1 < 0 && e2 < 0;
                    if (!out_ && !in_) continue;
                    const double x = (e0 * v[0].x + e1 * v[1].x + e2 * v[2].x) / (e0 + e1 + e2);
                    const int at = std::min(g.nx - 1, std::max(0, int(ceil(x))));
                    wind[size_t(z - s.z0) * layer + size_t(y) * row + size_t(at)] = int16_t(wind[size_t(z - s.z0) * layer + size_t(y) * row + size_t(at)] + (out_ ? -1 : 1));
                }
            }
            // How far the nodes around it are. Large ones in pieces, so that no time goes into empty space.
            stack.push_back({v[0], v[1], v[2], in.color[q[0]], in.color[q[1]], in.color[q[2]], 0});
            while (!stack.empty()) {
                const Piece f = stack.back();
                stack.pop_back();
                const float hz = std::max({f.a.z, f.b.z, f.c.z}), lz = std::min({f.a.z, f.b.z, f.c.z});
                if (lz - BAND > ze || hz + BAND < zs) continue;
                const V ab = f.b - f.a, bc = f.c - f.b, ca = f.a - f.c;
                const float lab = dot(ab, ab), lbc = dot(bc, bc), lca = dot(ca, ca), l = std::max({lab, lbc, lca});
                if (l > 36 && f.deep < 40) {
                    static const float half[2] = {1, 1};
                    if (l == lab) { const V m = (f.a + f.b) * 0.5f; const uint32_t c[2] = {f.ca, f.cb}, n = blend(c, half, 2); stack.push_back({f.a, m, f.c, f.ca, n, f.cc, f.deep + 1}); stack.push_back({m, f.b, f.c, n, f.cb, f.cc, f.deep + 1}); }
                    else if (l == lbc) { const V m = (f.b + f.c) * 0.5f; const uint32_t c[2] = {f.cb, f.cc}, n = blend(c, half, 2); stack.push_back({f.a, f.b, m, f.ca, f.cb, n, f.deep + 1}); stack.push_back({f.a, m, f.c, f.ca, n, f.cc, f.deep + 1}); }
                    else { const V m = (f.c + f.a) * 0.5f; const uint32_t c[2] = {f.cc, f.ca}, n = blend(c, half, 2); stack.push_back({f.a, f.b, m, f.ca, f.cb, n, f.deep + 1}); stack.push_back({m, f.b, f.c, n, f.cb, f.cc, f.deep + 1}); }
                    continue;
                }
                const V nn = cross(ab, f.c - f.a);
                const float area = length(nn);
                const V n = area > 1e-12f ? nn * (1 / area) : V{0, 0, 0};
                const int x0 = std::max(0, int(ceilf(std::min({f.a.x, f.b.x, f.c.x}) - BAND))), x1 = std::min(g.nx - 1, int(std::max({f.a.x, f.b.x, f.c.x}) + BAND));
                const int y0 = std::max(0, int(ceilf(std::min({f.a.y, f.b.y, f.c.y}) - BAND))), y1 = std::min(g.ny - 1, int(std::max({f.a.y, f.b.y, f.c.y}) + BAND));
                const int l0 = std::max(s.z0, int(ceilf(lz - BAND))), l1 = std::min(s.z0 + s.layers - 1, int(hz + BAND));
                for (int z = l0; z <= l1; ++z) for (int y = y0; y <= y1; ++y) {
                    float* d = &s.d[size_t(z - s.z0) * layer + size_t(y) * row];
                    uint32_t* c = &s.c[size_t(z - s.z0) * layer + size_t(y) * row];
                    for (int x = x0; x <= x1; ++x) {
                        const V o{float(x), float(y), float(z)};
                        if (fabsf(dot(o - f.a, n)) >= d[x]) continue;
                        const V w = nearest(o, f.a, f.b, f.c), e = o - (f.a * w.x + f.b * w.y + f.c * w.z);
                        const float q2 = dot(e, e);
                        if (q2 >= d[x] * d[x]) continue;
                        d[x] = sqrtf(q2);
                        if (f.ca == f.cb && f.cb == f.cc) c[x] = f.ca;
                        else { const uint32_t cs[3] = {f.ca, f.cb, f.cc}; const float ws[3] = {w.x, w.y, w.z}; c[x] = blend(cs, ws, 3); }
                    }
                }
            }
        }
        for (int z = 0; z < s.layers; ++z) for (int y = 0; y < g.ny; ++y) {
            const size_t a = size_t(z) * layer + size_t(y) * row;
            int w = 0;
            for (size_t x = 0; x < row; ++x) { w += wind[a + x]; if (w > 0) s.d[a + x] = -std::max(s.d[a + x], 1e-4f); else if (s.d[a + x] < 1e-4f) s.d[a + x] = 1e-4f; }
            if (w == 0) continue;
            // A gap in the surface: this row does as the one below it.
            for (size_t x = 0; x < row; ++x) s.d[a + x] = y && s.d[a + x - row] < 0 && x + 1 < row ? -fabsf(s.d[a + x]) : fabsf(s.d[a + x]);
        }
    }, out);
}

// ---- shapes to begin with
namespace {
float ball(V p, V c, V r) {             // an ellipsoid, near enough
    const V q{(p.x - c.x) / r.x, (p.y - c.y) / r.y, (p.z - c.z) / r.z}, s{q.x / r.x, q.y / r.y, q.z / r.z};
    const float a = length(q), b = length(s);
    return b > 1e-9f ? a * (a - 1) / b : -std::min({r.x, r.y, r.z});
}
float bone(V p, V a, V b, float ra, float rb) {
    const V d = b - a, q = p - a;
    const float t = std::min(1.0f, std::max(0.0f, dot(q, d) / dot(d, d)));
    return length(q - d * t) - (ra + (rb - ra) * t);
}
float join(float a, float b, float k) { const float h = std::max(k - fabsf(a - b), 0.0f) / k; return std::min(a, b) - h * h * k * 0.25f; }
float carve(float a, float b, float k) { return -join(-a, b, k); }
float box(V p, V half, float r) {
    const V q{fabsf(p.x) - half.x + r, fabsf(p.y) - half.y + r, fabsf(p.z) - half.z + r};
    return length({std::max(q.x, 0.0f), std::max(q.y, 0.0f), std::max(q.z, 0.0f)}) + std::min(std::max({q.x, q.y, q.z}), 0.0f) - r;
}
float head(V p) {
    p.x = fabsf(p.x);
    float d = ball(p, {0, 0.34f, -0.12f}, {0.585f, 0.60f, 0.70f});                      // skull
    d = join(d, ball(p, {0, -0.10f, 0.14f}, {0.49f, 0.60f, 0.48f}), 0.20f);             // face
    d = join(d, bone(p, {0.32f, -0.34f, 0.02f}, {0.08f, -0.61f, 0.38f}, 0.135f, 0.13f), 0.20f);      // jaw
    d = join(d, ball(p, {0, -0.62f, 0.45f}, {0.15f, 0.11f, 0.12f}), 0.14f);             // chin
    d = join(d, ball(p, {0.30f, -0.12f, 0.38f}, {0.15f, 0.11f, 0.14f}), 0.18f);         // cheek bone
    d = carve(d, ball(p, {0.20f, 0.075f, 0.68f}, {0.135f, 0.070f, 0.12f}), 0.14f);      // eye socket
    d = join(d, bone(p, {0.06f, 0.19f, 0.58f}, {0.30f, 0.20f, 0.46f}, 0.035f, 0.030f), 0.14f);      // brow
    d = join(d, ball(p, {0.200f, 0.055f, 0.490f}, {0.095f, 0.086f, 0.095f}), 0.03f);    // eye
    d = join(d, bone(p, {0, 0.12f, 0.59f}, {0, -0.16f, 0.735f}, 0.030f, 0.058f), 0.10f);            // nose
    d = join(d, ball(p, {0.062f, -0.185f, 0.665f}, {0.046f, 0.038f, 0.060f}), 0.045f);
    d = join(d, ball(p, {0, -0.35f, 0.50f}, {0.21f, 0.14f, 0.11f}), 0.12f);             // mouth
    d = join(d, ball(p, {0.040f, -0.325f, 0.598f}, {0.100f, 0.026f, 0.040f}), 0.03f);
    d = join(d, ball(p, {0.020f, -0.388f, 0.590f}, {0.090f, 0.032f, 0.042f}), 0.03f);
    d = carve(d, bone(p, {0, -0.355f, 0.655f}, {0.15f, -0.360f, 0.575f}, 0.008f, 0.005f), 0.02f);
    float ear = ball(p, {0.565f, 0.03f + (p.z + 0.10f) * 0.25f, -0.10f}, {0.050f, 0.175f, 0.105f});
    ear = carve(ear, ball(p, {0.640f, 0.05f, -0.075f}, {0.060f, 0.105f, 0.060f}), 0.05f);
    d = join(d, ear, 0.07f);
    d = join(d, bone(p, {0, -0.25f, -0.18f}, {0, -1.05f, -0.28f}, 0.29f, 0.33f), 0.20f);            // neck
    return std::max(d, -1.0f - p.y);
}
}  // namespace

void make(int shape, int detail, Mesh* out) {
    Grid g;
    const float half = 1.12f;
    g.cell = 2 / float(detail);
    g.nx = g.ny = g.nz = int(2 * half / g.cell) + 2;
    g.lo = {-g.cell * float(g.nx - 1) / 2, -g.cell * float(g.ny - 1) / 2 + g.cell * 0.31f, -g.cell * float(g.nz - 1) / 2 + g.cell * 0.17f};
    const size_t row = size_t(g.nx), layer = row * size_t(g.ny);
    nets(g, [&](Slab& s) {
        for (int z = 0; z < s.layers; ++z) for (int y = 0; y < g.ny; ++y) for (int x = 0; x < g.nx; ++x) {
            const V p = g.at(x, y, s.z0 + z);
            float d;
            switch (shape) {
            case CUBE: d = box(p, {0.78f, 0.78f, 0.78f}, 0.06f); break;
            case ROLLER: { const float a = sqrtf(p.x * p.x + p.z * p.z) - 0.55f + 0.06f, b = fabsf(p.y) - 0.95f + 0.06f; d = sqrtf(std::max(a, 0.0f) * std::max(a, 0.0f) + std::max(b, 0.0f) * std::max(b, 0.0f)) + std::min(std::max(a, b), 0.0f) - 0.06f; break; }
            case HEAD: d = head(p); break;
            default: d = length(p) - 0.9f;
            }
            const bool rim = !x || !y || !(z + s.z0) || x == g.nx - 1 || y == g.ny - 1 || z + s.z0 == g.nz - 1;
            s.d[size_t(z) * layer + size_t(y) * row + size_t(x)] = rim ? BAND : std::min(BAND, std::max(-BAND, d / g.cell));
        }
    }, out);
}

// ---- files
int close_holes(Mesh* m) {
    std::unordered_map<uint64_t, int> open;
    open.reserve(m->tri.size());
    for (size_t i = 0; i < m->tri.size(); ++i) {
        const uint32_t a = m->tri[i], b = m->tri[i % 3 == 2 ? i - 2 : i + 1];
        const auto back = open.find(uint64_t(b) << 32 | a);
        if (back != open.end() && back->second > 0) { if (!--back->second) open.erase(back); } else ++open[uint64_t(a) << 32 | b];
    }
    std::unordered_map<uint32_t, std::vector<uint32_t>> next;       // against the way of the triangles: that is how the lid goes
    std::vector<uint32_t> starts;
    for (const auto& e : open) for (int k = 0; k < e.second; ++k) { next[uint32_t(e.first)].push_back(uint32_t(e.first >> 32)); starts.push_back(uint32_t(e.first)); }
    std::sort(starts.begin(), starts.end());
    int closed = 0;
    for (uint32_t s : starts) {
        std::vector<uint32_t> way;
        for (uint32_t at = s;;) {
            const auto n = next.find(at);
            if (n == next.end() || n->second.empty()) { way.clear(); break; }
            way.push_back(at);
            at = n->second.back();
            n->second.pop_back();
            if (at == s) break;
        }
        if (way.size() < 3) continue;
        ++closed;
        if (way.size() == 3) { m->tri.insert(m->tri.end(), way.begin(), way.end()); continue; }
        V c;
        for (uint32_t i : way) c = c + m->p[i];
        const uint32_t mid = uint32_t(m->p.size());
        m->p.push_back(c * (1 / float(way.size())));
        m->color.push_back(m->color[way[0]]);
        for (size_t i = 0; i < way.size(); ++i) { const uint32_t f[3] = {way[i], way[(i + 1) % way.size()], mid}; m->tri.insert(m->tri.end(), f, f + 3); }
    }
    return closed;
}

bool read_obj(const std::string& text, Mesh* out, int* holes) {
    Mesh m;
    std::vector<long> f;
    const char* c = text.c_str();
    const char* const end = c + text.size();
    auto space = [&] { while (c < end && (*c == ' ' || *c == '\t' || (*c == '\\' && c + 1 < end && (c[1] == '\n' || c[1] == '\r')))) { if (*c == '\\') { ++c; if (*c == '\r') ++c; if (c < end && *c == '\n') ++c; } else ++c; } };
    while (c < end) {
        space();
        if (*c == 'v' && (c[1] == ' ' || c[1] == '\t')) {
            ++c;
            float v[7] = {};
            int n = 0;
            for (; n < 7; ++n) { space(); if (c >= end || *c == '\n' || *c == '\r' || *c == '#') break; char* e; v[n] = strtof(c, &e); if (e == c) break; c = e; }
            if (n < 3 || !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) return false;
            m.p.push_back({v[0], v[1], v[2]});
            uint32_t col = BARE;
            if (n >= 6) { col = 0; const int o = n - 3; for (int k = 0; k < 3; ++k) col = col << 8 | uint32_t(std::min(1.0f, std::max(0.0f, v[o + k])) * 255 + 0.5f); }
            m.color.push_back(col);
        } else if (*c == 'f' && (c[1] == ' ' || c[1] == '\t')) {
            ++c;
            f.clear();
            for (;;) {
                space();
                char* e;
                if (c >= end || *c == '\n' || *c == '\r' || *c == '#') break;
                const long i = strtol(c, &e, 10);
                if (e == c) break;
                c = e;
                while (c < end && (*c == '/' || *c == '-' || (*c >= '0' && *c <= '9'))) ++c;
                const long at = i > 0 ? i - 1 : long(m.p.size()) + i;
                if (at < 0) return false;
                f.push_back(at);
            }
            for (size_t i = 2; i < f.size(); ++i) { m.tri.push_back(uint32_t(f[0])); m.tri.push_back(uint32_t(f[i - 1])); m.tri.push_back(uint32_t(f[i])); }
            if (m.tri.size() / 3 > MOST) return false;
        }
        while (c < end && *c != '\n') ++c;
        ++c;
    }
    if (m.tri.empty()) return false;
    for (uint32_t i : m.tri) if (i >= m.p.size()) return false;
    // Points at the same place are one point: many programs write every face with its own.
    Box b;
    for (uint32_t i : m.tri) b.add(m.p[i]);
    const float longest = std::max({b.hi.x - b.lo.x, b.hi.y - b.lo.y, b.hi.z - b.lo.z});
    if (!(longest > 0) || !std::isfinite(longest)) return false;
    const V mid = (b.lo + b.hi) * 0.5f;
    std::unordered_map<uint64_t, std::vector<uint32_t>> cell;
    cell.reserve(m.p.size());
    std::vector<uint32_t> to(m.p.size());
    for (size_t i = 0; i < m.p.size(); ++i) {
        V& v = m.p[i];
        v = (v - mid) * (2 / longest);
        auto k = [](float a) { return uint64_t(int64_t(a * 2e5f) & 0x1fffff); };
        auto& in = cell[k(v.x) << 42 | k(v.y) << 21 | k(v.z)];
        to[i] = uint32_t(i);
        for (uint32_t o : in) if (length(m.p[o] - v) < 3e-6f) { to[i] = o; break; }
        if (to[i] == i) in.push_back(uint32_t(i));
    }
    size_t n = 0;
    double volume = 0;
    for (size_t t = 0; t < m.tri.size(); t += 3) {
        const uint32_t q[3] = {to[m.tri[t]], to[m.tri[t + 1]], to[m.tri[t + 2]]};
        if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2]) continue;
        volume += double(dot(m.p[q[0]], cross(m.p[q[1]], m.p[q[2]])));
        for (int k = 0; k < 3; ++k) m.tri[n++] = q[k];
    }
    m.tri.resize(n);
    if (!n) return false;
    const int closed = close_holes(&m);
    if (volume < 0) for (size_t t = 0; t < m.tri.size(); t += 3) std::swap(m.tri[t + 1], m.tri[t + 2]);      // inside out
    if (holes) *holes = closed;
    m.settle();
    *out = std::move(m);
    return true;
}

std::string write_obj(const Mesh& m) {
    std::string s = "# SAI2-Plugins\no clay\n";
    s.reserve(m.p.size() * 60 + m.tri.size() * 8);
    char b[160];
    for (size_t i = 0; i < m.p.size(); ++i) {
        const uint32_t c = m.color[i];
        s.append(b, size_t(snprintf(b, sizeof b, "v %.6f %.6f %.6f %.4f %.4f %.4f\n", double(m.p[i].x), double(m.p[i].y), double(m.p[i].z), (c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0)));
    }
    for (size_t t = 0; t < m.tri.size(); t += 3) s.append(b, size_t(snprintf(b, sizeof b, "f %u %u %u\n", m.tri[t] + 1, m.tri[t + 1] + 1, m.tri[t + 2] + 1)));
    return s;
}

static const char MARK[8] = {'S', '2', 'C', 'L', 'A', 'Y', '1', '\n'};
std::string save(const Mesh& m, const Look& l) {
    const uint32_t n[2] = {uint32_t(m.p.size()), uint32_t(m.tri.size())};
    std::string s(MARK, 8);
    s.reserve(8 + sizeof l + 8 + m.p.size() * 16 + m.tri.size() * 4);
    s.append(reinterpret_cast<const char*>(&l), sizeof l);
    s.append(reinterpret_cast<const char*>(n), 8);
    s.append(reinterpret_cast<const char*>(m.p.data()), m.p.size() * 12);
    s.append(reinterpret_cast<const char*>(m.color.data()), m.color.size() * 4);
    s.append(reinterpret_cast<const char*>(m.tri.data()), m.tri.size() * 4);
    return s;
}
bool load(const std::string& d, Mesh* out, Look* l) {
    const size_t head_ = 16 + sizeof(Look);
    uint32_t n[2];
    Look look;
    if (d.size() < head_ || memcmp(d.data(), MARK, 8)) return false;
    memcpy(&look, d.data() + 8, sizeof look);
    memcpy(n, d.data() + 8 + sizeof look, 8);
    if (!n[0] || !n[1] || n[1] % 3 || n[1] / 3 > MOST || n[0] > n[1] || d.size() != head_ + size_t(n[0]) * 16 + size_t(n[1]) * 4) return false;
    const float* f = reinterpret_cast<const float*>(&look);
    for (size_t i = 0; i < sizeof look / 4; ++i) if (!std::isfinite(f[i])) return false;
    Mesh m;
    m.p.resize(n[0]); m.color.resize(n[0]); m.tri.resize(n[1]);
    const char* c = d.data() + head_;
    memcpy(m.p.data(), c, size_t(n[0]) * 12); c += size_t(n[0]) * 12;
    memcpy(m.color.data(), c, size_t(n[0]) * 4); c += size_t(n[0]) * 4;
    memcpy(m.tri.data(), c, size_t(n[1]) * 4);
    for (const V& v : m.p) if (!(fabsf(v.x) < 1e6f) || !(fabsf(v.y) < 1e6f) || !(fabsf(v.z) < 1e6f)) return false;
    for (uint32_t i : m.tri) if (i >= n[0]) return false;
    m.settle();
    *out = std::move(m);
    if (l) *l = look;
    return true;
}
}  // namespace clay
