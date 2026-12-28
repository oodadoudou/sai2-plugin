// Clay laid anew on a grid, the shapes to begin with, and files.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <unordered_map>
#include "clay.h"
#include "face.h"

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
    float s[4] = {}, sum = 0;
    for (int i = 0; i < n; ++i) { for (int k = 0; k < 4; ++k) s[k] += w[i] * float(c[i] >> (8 * k) & 255); sum += w[i]; }
    uint32_t out = 0;
    for (int k = 0; k < 4; ++k) out |= uint32_t(std::min(255.0f, s[k] / sum + 0.5f)) << (8 * k);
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
struct Field {
    const Mesh* in = nullptr;
    const Grid* g = nullptr;
    std::vector<V> p;
    std::vector<std::vector<uint32_t>> of;
    void take(const Mesh& mesh, const Grid& grid) {
        in = &mesh; g = &grid;
        p.resize(in->p.size());
        for (size_t i = 0; i < p.size(); ++i) p[i] = (in->p[i] - g->lo) * (1 / g->cell);
        const int parts = (g->nz - 2 + THICK - 1) / THICK;
        of.assign(static_cast<size_t>(std::max(0, parts)), {});
        for (size_t t = 0; t < in->tri.size() / 3; ++t) {
            const V a = p[in->tri[t * 3]], q = p[in->tri[t * 3 + 1]], c = p[in->tri[t * 3 + 2]];
            const float lo = std::min({a.z, q.z, c.z}) - BAND, hi = std::max({a.z, q.z, c.z}) + BAND;
            for (int k = std::max(0, (int(lo) - 2) / THICK - 1); k < parts; ++k) {
                const int z0 = k * THICK, z1 = z0 + THICK + 1;
                if (float(z0) > hi) break;
                if (float(z1) >= lo) of[size_t(k)].push_back(uint32_t(t));
            }
        }
    }
    void fill(Slab& s) const {
        const size_t row = size_t(g->nx), layer = row * size_t(g->ny);
        const auto& list = of[size_t((s.z0) / THICK)];
        std::vector<int16_t> wind(s.d.size() , 0);          // the change of the winding number at each node, along x
        const float zs = float(s.z0), ze = float(s.z0 + s.layers - 1);
        struct Bit { V a, b, c; uint32_t ca, cb, cc; int deep; };
        std::vector<Bit> stack;
        for (uint32_t t : list) {
            const uint32_t* q = &in->tri[size_t(t) * 3];
            const V v[3] = {p[q[0]], p[q[1]], p[q[2]]};
            // Rows of nodes, a hair beside the whole numbers, that go through it.
            {
                const double oy = 1.7e-4, oz = 2.9e-4;
                const int y0 = std::max(0, int(ceil(double(std::min({v[0].y, v[1].y, v[2].y})) - oy))), y1 = std::min(g->ny - 1, int(floor(double(std::max({v[0].y, v[1].y, v[2].y})) - oy)));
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
                    const int at = std::min(g->nx - 1, std::max(0, int(ceil(x))));
                    wind[size_t(z - s.z0) * layer + size_t(y) * row + size_t(at)] = int16_t(wind[size_t(z - s.z0) * layer + size_t(y) * row + size_t(at)] + (out_ ? -1 : 1));
                }
            }
            // How far the nodes around it are. Large ones in pieces, so that no time goes into empty space.
            stack.push_back({v[0], v[1], v[2], in->color[q[0]], in->color[q[1]], in->color[q[2]], 0});
            while (!stack.empty()) {
                const Bit f = stack.back();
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
                const int x0 = std::max(0, int(ceilf(std::min({f.a.x, f.b.x, f.c.x}) - BAND))), x1 = std::min(g->nx - 1, int(std::max({f.a.x, f.b.x, f.c.x}) + BAND));
                const int y0 = std::max(0, int(ceilf(std::min({f.a.y, f.b.y, f.c.y}) - BAND))), y1 = std::min(g->ny - 1, int(std::max({f.a.y, f.b.y, f.c.y}) + BAND));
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
        for (int z = 0; z < s.layers; ++z) for (int y = 0; y < g->ny; ++y) {
            const size_t a = size_t(z) * layer + size_t(y) * row;
            int w = 0;
            for (size_t x = 0; x < row; ++x) { w += wind[a + x]; if (w > 0) s.d[a + x] = -std::max(s.d[a + x], 1e-4f); else if (s.d[a + x] < 1e-4f) s.d[a + x] = 1e-4f; }
            if (w == 0) continue;
            // A gap in the surface: this row does as the one below it.
            for (size_t x = 0; x < row; ++x) s.d[a + x] = y && s.d[a + x - row] < 0 && x + 1 < row ? -fabsf(s.d[a + x]) : fabsf(s.d[a + x]);
        }
    }
};

Why grid_for(const Mesh& in, float cell, int detail, Grid* g) {
    if (in.tri.empty()) return EMPTY;
    Box b;
    for (uint32_t i : in.tri) b.add(in.p[i]);
    const V size = b.hi - b.lo;
    const float longest = std::max({size.x, size.y, size.z});
    if (!(longest > 1e-9f) || !(longest < 1e9f)) return EMPTY;
    g->cell = cell > 0 ? std::max(cell, longest / 700) : longest / float(std::max(8, detail));
    const float edge = 2.37f;
    g->lo = b.lo - V{edge, edge, edge} * g->cell;
    g->nx = int(size.x / g->cell + 2 * edge) + 2; g->ny = int(size.y / g->cell + 2 * edge) + 2; g->nz = int(size.z / g->cell + 2 * edge) + 2;
    return double(g->nx) * g->ny * g->nz > 4e8 ? TOO_FINE : FINE;
}
}  // namespace

float cell_of(const Mesh& m) {
    double sum = 0;
    size_t n = 0;
    for (size_t t = 0, by = 1 + m.tri.size() / 60000; t < m.tri.size() / 3; t += by) { const uint32_t* q = &m.tri[t * 3]; for (int i = 0; i < 3; ++i) { sum += double(length(m.p[q[i]] - m.p[q[(i + 1) % 3]])); ++n; } }
    return n ? float(sum / double(n)) * 1.1f : 0;
}

static void calm(Mesh* m, const std::function<bool(V)>& here = nullptr) {
    std::vector<V> s(m->p.size());
    std::vector<float> n(m->p.size());
    std::vector<char> on(m->p.size(), 1);
    if (here) each(int(on.size()), [&](int i) { on[size_t(i)] = here(m->p[size_t(i)]); });
    for (int turn = 0; turn < 8; ++turn) {
        std::fill(s.begin(), s.end(), V{}); std::fill(n.begin(), n.end(), 0.0f);
        for (size_t t = 0; t < m->tri.size(); t += 3) for (int i = 0; i < 3; ++i) { const uint32_t a = m->tri[t + size_t(i)]; s[a] = s[a] + m->p[m->tri[t + size_t((i + 1) % 3)]] + m->p[m->tri[t + size_t((i + 2) % 3)]]; n[a] += 2; }
        const float k = turn % 2 ? -0.53f : 0.5f;
        for (size_t i = 0; i < s.size(); ++i) if (n[i] > 0 && on[i]) m->p[i] = m->p[i] + (s[i] * (1 / n[i]) - m->p[i]) * k;
    }
}
Why remesh(const Mesh& in, int detail, Mesh* out) {
    Grid g;
    const Why w = grid_for(in, 0, detail, &g);
    if (w != FINE) return w;
    Field f;
    f.take(in, g);
    const Why done = nets(g, [&](Slab& s) { f.fill(s); }, out);
    if (done == FINE) { calm(out); out->settle(); }
    return done;
}

Why combine(const Mesh& a, const Mesh& b, int how, float cell, Mesh* out) {
    Mesh both;
    if (how == TOGETHER) { std::vector<Piece> in; for (const Mesh* m : {&a, &b}) for (int k = 0; k < int(m->parts.size()); ++k) in.push_back(m->piece(k)); both.splice(0, 0, in); }
    Grid g;
    const Why w = grid_for(how == TOGETHER ? both : a, cell, 0, &g);
    if (w != FINE) return w;
    Field f, h;
    f.take(how == TOGETHER ? both : a, g);
    if (how == TOGETHER) return nets(g, [&](Slab& s) { f.fill(s); }, out);
    h.take(b, g);
    return nets(g, [&](Slab& s) {
        Slab o;
        o.z0 = s.z0; o.layers = s.layers;
        o.d.assign(s.d.size(), BAND); o.c.assign(s.c.size(), BARE);
        f.fill(s);
        h.fill(o);
        for (size_t i = 0; i < s.d.size(); ++i) { const float d = how == MINUS ? -o.d[i] : o.d[i]; if (d > s.d[i]) { s.d[i] = d; s.c[i] = o.c[i]; } }
    }, out);
}

Why cut(const Mesh& a, float cell, const std::function<float(V)>& away, Mesh* out) {
    Grid g;
    const Why w = grid_for(a, cell, 0, &g);
    if (w != FINE) return w;
    Field f;
    f.take(a, g);
    const Why done = nets(g, [&](Slab& s) {
        f.fill(s);
        for (int z = 0; z < s.layers; ++z) for (int y = 0; y < g.ny; ++y) for (int x = 0; x < g.nx; ++x) {
            const size_t i = (size_t(z) * size_t(g.ny) + size_t(y)) * size_t(g.nx) + size_t(x);
            if (s.d[i] >= BAND) continue;
            const float d = std::min(BAND, away(g.at(x, y, s.z0 + z)) / g.cell), h = std::max(0.0f, 1 - fabsf(d - s.d[i]) / 2);
            s.d[i] = std::min(BAND, std::max(d, s.d[i]) + h * h * 0.5f);
        }
    }, out);
    if (done == FINE) { calm(out, [&](V p) { return fabsf(away(p)) < g.cell * 4; }); out->settle(); }
    return done;
}

void fuse(Mesh* m, const Mesh& from, float reach) {
    if (from.parts.size() < 2 || m->p.empty() || !(reach > 0)) return;
    const float cell = std::max(cell_of(*m), 1e-6f), box_ = cell * 2;
    const auto key = [&](V p, int x, int y, int z) { return (uint64_t(uint32_t(int(floorf(p.x / box_)) + x) & 0x1fffff) << 42) | (uint64_t(uint32_t(int(floorf(p.y / box_)) + y) & 0x1fffff) << 21) | uint64_t(uint32_t(int(floorf(p.z / box_)) + z) & 0x1fffff); };
    std::unordered_map<uint64_t, std::vector<std::pair<V, int>>> at;
    size_t corner = 0;
    for (size_t k = 0; k < from.parts.size(); ++k) for (size_t e = corner + from.parts[k].corners; corner < e; corner += 3) {
        const V a = from.p[from.tri[corner]], b = from.p[from.tri[corner + 1]], c = from.p[from.tri[corner + 2]];
        const int n = std::max(1, std::min(200, int(std::max({length(b - a), length(c - a), length(c - b)}) / cell) + 1));
        for (int i = 0; i <= n; ++i) for (int j = 0; i + j <= n; ++j) { const V p = a + (b - a) * (float(i) / float(n)) + (c - a) * (float(j) / float(n)); at[key(p, 0, 0, 0)].push_back({p, int(k)}); }
    }
    const size_t count = m->p.size();
    std::vector<int> of(count, -1);
    each(int((count + 4095) / 4096), [&](int g) {
        for (size_t i = size_t(g) * 4096, e = std::min(count, i + 4096); i < e; ++i) {
            float least = 1e30f;
            for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) { const auto q = at.find(key(m->p[i], x, y, z)); if (q != at.end()) for (const auto& o : q->second) { const V d = o.first - m->p[i]; const float l = dot(d, d); if (l < least) { least = l; of[i] = o.second; } } }
        }
    });
    std::vector<float> far_(count, 1e30f);
    std::vector<std::pair<float, uint32_t>> heap;
    const auto later = [](const std::pair<float, uint32_t>& a, const std::pair<float, uint32_t>& b) { return a.first > b.first; };
    for (size_t t = 0; t < m->tri.size(); ++t) { const uint32_t a = m->tri[t], b = m->tri[t % 3 == 2 ? t - 2 : t + 1]; if (of[a] != of[b] && of[a] >= 0 && of[b] >= 0) for (uint32_t i : {a, b}) if (far_[i] > 0) { far_[i] = 0; heap.push_back({0, i}); } }
    const float wide = reach * 2.5f;
    std::make_heap(heap.begin(), heap.end(), later);
    while (!heap.empty()) {
        std::pop_heap(heap.begin(), heap.end(), later);
        const auto o = heap.back();
        heap.pop_back();
        if (o.first > far_[o.second]) continue;
        for (uint32_t r = m->first[o.second]; r < m->first[o.second + 1]; ++r) for (int k = 0; k < 3; ++k) {
            const uint32_t j = m->tri[size_t(m->ring[r]) * 3 + size_t(k)];
            const float d = o.first + length(m->p[j] - m->p[o.second]);
            if (d < far_[j] && d < wide) { far_[j] = d; heap.push_back({d, j}); std::push_heap(heap.begin(), heap.end(), later); }
        }
    }
    std::vector<uint32_t> here;
    for (size_t i = 0; i < count; ++i) if (far_[i] < wide) here.push_back(uint32_t(i));
    if (here.empty()) return;
    std::vector<V> by(here.size());
    const int turns = std::min(900, std::max(4, int(reach * reach / (cell * cell) * 1.6f))), groups = int((here.size() + 2047) / 2048);
    for (int turn = 0; turn < turns; ++turn) {
        const bool last = turn >= turns - 6;
        each(groups, [&](int g) {
            for (size_t q = size_t(g) * 2048, e = std::min(here.size(), q + 2048); q < e; ++q) {
                const uint32_t i = here[q];
                V a, n;
                float c = 0;
                for (uint32_t r = m->first[i]; r < m->first[i + 1]; ++r) { const uint32_t* t = &m->tri[size_t(m->ring[r]) * 3]; n = n + cross(m->p[t[1]] - m->p[t[0]], m->p[t[2]] - m->p[t[0]]); for (int k = 0; k < 3; ++k) if (t[k] != i) { a = a + m->p[t[k]]; ++c; } }
                if (c <= 0) { by[q] = {}; continue; }
                n = unit(n);
                const V d = a * (1 / c) - m->p[i];
                const float h = dot(d, n), w = std::min(1.0f, std::max(0.0f, (1 - far_[i] / wide) * 1.6f));
                by[q] = last ? d * (0.5f * w) : (n * (std::max(0.0f, h) * 0.8f) + (d - n * h) * 0.3f) * w;
            }
        });
        for (size_t q = 0; q < here.size(); ++q) m->p[here[q]] = m->p[here[q]] + by[q];
    }
    m->settle();
}

V shares(V p, V a, V b, V c) { return nearest(p, a, b, c); }
Piece moved(const Piece& piece, const Matrix& x) {
    Piece o = piece;
    for (V& v : o.p) v = x(v);
    for (Node& n : o.part.nodes) { if (length(n.up) > 0.5f) n.up = unit(x(n.up) - x.by); n.at = x(n.at); }
    for (Print& p : o.part.prints) p = p.through(x);
    for (Pose& q : o.poses) {
        for (V& v : q.p) v = x(v);
        for (Node& n : q.nodes) { if (length(n.up) > 0.5f) n.up = unit(x(n.up) - x.by); n.at = x(n.at); }
        for (Print& p : q.prints) p = p.through(x);
    }
    const float* q = x.r;
    if (q[0] * (q[4] * q[8] - q[5] * q[7]) - q[1] * (q[3] * q[8] - q[5] * q[6]) + q[2] * (q[3] * q[7] - q[4] * q[6]) < 0) for (size_t t = 0; t < o.tri.size(); t += 3) std::swap(o.tri[t + 1], o.tri[t + 2]);
    return o;
}

std::vector<Piece> loose(const Piece& piece) {
    std::vector<uint32_t> up(piece.p.size());
    for (size_t i = 0; i < up.size(); ++i) up[i] = uint32_t(i);
    auto top = [&](uint32_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; };
    for (size_t i = 0; i < piece.tri.size(); ++i) up[top(piece.tri[i])] = top(piece.tri[i - i % 3]);
    std::vector<int> of(piece.p.size(), -1);
    std::vector<uint32_t> to(piece.p.size());
    std::vector<Piece> out;
    for (size_t i = 0; i < piece.p.size(); ++i) {
        const uint32_t k = top(uint32_t(i));
        if (of[k] < 0) { of[k] = int(out.size()); out.emplace_back(); out.back().part.like(piece.part); }
        Piece& o = out[size_t(of[k])];
        to[i] = uint32_t(o.p.size());
        o.p.push_back(piece.p[i]);
        o.color.push_back(piece.color[i]);
    }
    for (size_t i = 0; i < piece.tri.size(); ++i) out[size_t(of[top(piece.tri[i])])].tri.push_back(to[piece.tri[i]]);
    for (Piece& o : out) o.settle();
    std::stable_sort(out.begin(), out.end(), [](const Piece& a, const Piece& b) { return a.p.size() > b.p.size(); });
    return out;
}

bool refine(Piece* o, float longest, const std::vector<uint8_t>* where) {
    std::vector<uint8_t> on;
    if (where) on = *where; else on.assign(o->p.size(), 1);
    bool any = false;
    for (int turn = 0; turn < 8 && o->tri.size() / 3 < MOST / 2; ++turn) {
        std::unordered_map<uint64_t, uint32_t> mid;
        auto name = [](uint32_t a, uint32_t b) { return uint64_t(std::min(a, b)) << 32 | std::max(a, b); };
        const size_t T = o->tri.size() / 3;
        for (size_t t = 0; t < T; ++t) {
            const uint32_t* q = &o->tri[t * 3];
            if (!on[q[0]] && !on[q[1]] && !on[q[2]]) continue;
            int best = -1;
            float far_ = longest * longest;
            for (int i = 0; i < 3; ++i) { const V d = o->p[q[i]] - o->p[q[(i + 1) % 3]]; const float l = dot(d, d); if (l > far_) { far_ = l; best = i; } }
            if (best >= 0) mid.emplace(name(q[best], q[(best + 1) % 3]), 0);
        }
        if (mid.empty()) break;
        any = true;
        for (auto& e : mid) {
            const uint32_t a = uint32_t(e.first >> 32), b = uint32_t(e.first);
            static const float half[2] = {1, 1};
            const uint32_t c[2] = {o->color[a], o->color[b]};
            e.second = uint32_t(o->p.size());
            o->p.push_back((o->p[a] + o->p[b]) * 0.5f);
            o->color.push_back(blend(c, half, 2));
            for (Pose& q : o->poses) q.p.push_back((q.p[a] + q.p[b]) * 0.5f);
            on.push_back(1);
        }
        std::vector<uint32_t> tri;
        tri.reserve(o->tri.size() * 2);
        for (size_t t = 0; t < T; ++t) {
            const uint32_t* q = &o->tri[t * 3];
            uint32_t m[3];
            int n = 0;
            for (int i = 0; i < 3; ++i) { const auto e = mid.find(name(q[i], q[(i + 1) % 3])); m[i] = e == mid.end() ? 0xffffffffu : e->second; n += e != mid.end(); }
            auto put = [&](uint32_t a, uint32_t b, uint32_t c) { tri.push_back(a); tri.push_back(b); tri.push_back(c); };
            if (n == 0) { put(q[0], q[1], q[2]); continue; }
            if (n == 3) { put(q[0], m[0], m[2]); put(m[0], q[1], m[1]); put(m[2], m[1], q[2]); put(m[0], m[1], m[2]); continue; }
            int k = 0;
            while (n == 1 ? m[k] == 0xffffffffu : m[k] != 0xffffffffu) ++k;
            const uint32_t a = q[k], b = q[(k + 1) % 3], c = q[(k + 2) % 3];
            if (n == 1) { put(a, m[k], c); put(m[k], b, c); continue; }
            const uint32_t u = m[(k + 1) % 3], v = m[(k + 2) % 3];
            put(v, u, c);
            if (length(o->p[a] - o->p[u]) < length(o->p[b] - o->p[v])) { put(a, b, u); put(a, u, v); } else { put(a, b, v); put(b, u, v); }
        }
        o->tri.swap(tri);
    }
    if (!any) return false;
    std::vector<V> sum(o->p.size()), normal(o->p.size());
    std::vector<float> n(o->p.size());
    std::vector<std::vector<V>*> shapes{&o->p};
    for (Pose& q : o->poses) shapes.push_back(&q.p);
    for (std::vector<V>* shape : shapes) for (int turn = 0; turn < 3; ++turn) {
        std::vector<V>& p = *shape;
        std::fill(sum.begin(), sum.end(), V{}); std::fill(normal.begin(), normal.end(), V{}); std::fill(n.begin(), n.end(), 0.0f);
        for (size_t t = 0; t < o->tri.size(); t += 3) {
            const uint32_t* q = &o->tri[t];
            if (!on[q[0]] && !on[q[1]] && !on[q[2]]) continue;
            const V f = cross(p[q[1]] - p[q[0]], p[q[2]] - p[q[0]]);
            for (int i = 0; i < 3; ++i) { normal[q[i]] = normal[q[i]] + f; sum[q[i]] = sum[q[i]] + p[q[(i + 1) % 3]] + p[q[(i + 2) % 3]]; n[q[i]] += 2; }
        }
        for (size_t i = 0; i < o->p.size(); ++i) if (on[i] && n[i] > 0) { const V d = sum[i] * (1 / n[i]) - p[i], w = unit(normal[i]); p[i] = p[i] + (d - w * dot(d, w)) * (0.4f * free_of(o->color[i])); }
    }
    o->settle();
    return true;
}

bool shell(const Piece& piece, float thick, Piece* out) {
    Mesh m;
    m.splice(0, 0, {piece});
    std::vector<uint32_t> pick;
    for (size_t t = 0; t < m.tri.size(); t += 3) { int n = 0; for (int i = 0; i < 3; ++i) n += m.color[m.tri[t + size_t(i)]] >> 24 > 127; if (n >= 2) pick.push_back(uint32_t(t)); }
    if (pick.empty()) return false;
    std::vector<int> to(m.p.size(), -1);
    Piece o;
    o.part.kind = SHELL;
    std::vector<uint32_t> from;
    for (uint32_t t : pick) for (size_t i = 0; i < 3; ++i) { const uint32_t q = m.tri[t + i]; if (to[q] < 0) { to[q] = int(from.size()); from.push_back(q); } }
    const uint32_t n = uint32_t(from.size());
    std::vector<V> way(n);
    for (uint32_t i = 0; i < n; ++i) way[i] = m.n[from[i]];
    for (int turn = 0; turn < 4; ++turn) {
        std::vector<V> s = way;
        for (uint32_t t : pick) for (size_t i = 0; i < 3; ++i) s[size_t(to[m.tri[t + i]])] = s[size_t(to[m.tri[t + i]])] + way[size_t(to[m.tri[t + (i + 1) % 3]])] + way[size_t(to[m.tri[t + (i + 2) % 3]])];
        for (uint32_t i = 0; i < n; ++i) way[i] = unit(s[i]);
    }
    std::unordered_map<uint64_t, int> rim;
    for (uint32_t t : pick) for (size_t i = 0; i < 3; ++i) {
        const uint32_t a = uint32_t(to[m.tri[t + i]]), b = uint32_t(to[m.tri[t + (i + 1) % 3]]);
        const auto e = rim.find(uint64_t(b) << 32 | a);
        if (e != rim.end()) rim.erase(e); else rim[uint64_t(a) << 32 | b] = 1;
    }
    std::vector<V> at(n);
    for (uint32_t i = 0; i < n; ++i) at[i] = m.p[from[i]];
    std::vector<V> s(n);
    std::vector<float> c(n);
    for (int turn = 0; turn < 24; ++turn) {
        std::fill(s.begin(), s.end(), V{}); std::fill(c.begin(), c.end(), 0.0f);
        for (const auto& e : rim) { const uint32_t a = uint32_t(e.first >> 32), b = uint32_t(e.first); s[a] = s[a] + at[b]; s[b] = s[b] + at[a]; ++c[a]; ++c[b]; }
        for (uint32_t i = 0; i < n; ++i) if (c[i] > 0) at[i] = at[i] * 0.5f + s[i] * (0.5f / c[i]);
    }
    for (int side = 0; side < 2; ++side) for (uint32_t i = 0; i < n; ++i) { o.p.push_back(at[i] + way[i] * (thick * (side ? 0.08f : 1.0f))); o.color.push_back(m.color[from[i]] & 0xffffff); }
    for (uint32_t t : pick) { const uint32_t a = uint32_t(to[m.tri[t]]), b = uint32_t(to[m.tri[t + 1]]), d = uint32_t(to[m.tri[t + 2]]); const uint32_t f[6] = {a, b, d, a + n, d + n, b + n}; o.tri.insert(o.tri.end(), f, f + 6); }
    std::vector<uint64_t> edge;
    for (const auto& e : rim) edge.push_back(e.first);
    std::sort(edge.begin(), edge.end());
    for (uint64_t e : edge) { const uint32_t a = uint32_t(e >> 32), b = uint32_t(e); const uint32_t f[6] = {a, a + n, b, b, a + n, b + n}; o.tri.insert(o.tri.end(), f, f + 6); }
    o.settle();
    *out = std::move(o);
    return true;
}

namespace {
void close_ring(Piece* o, uint32_t first, int n, V at, bool front) {
    const uint32_t mid = uint32_t(o->p.size());
    o->p.push_back(at);
    for (int i = 0; i < n; ++i) { const uint32_t a = first + uint32_t(i), b = first + uint32_t((i + 1) % n); const uint32_t f[3] = {front ? b : a, front ? a : b, mid}; o->tri.insert(o->tri.end(), f, f + 3); }
}
void join_rings(Piece* o, uint32_t a, uint32_t b, int n) {
    for (int i = 0; i < n; ++i) { const uint32_t j = uint32_t((i + 1) % n), k = uint32_t(i); const uint32_t f[6] = {a + k, a + j, b + k, a + j, b + j, b + k}; o->tri.insert(o->tri.end(), f, f + 6); }
}
}  // namespace

Piece tube(const std::vector<Node>& in) {
    Piece o;
    o.part.kind = TUBE;
    o.part.nodes = in;
    std::vector<Node> q;
    for (const Node& n : in) if (q.empty() || length(n.at - q.back().at) > 1e-5f) q.push_back(n);
    if (q.empty()) return o;
    if (q.size() == 1) q.push_back({q[0].at + V{0, 1e-3f, 0}, q[0].r});
    std::vector<Node> s;
    const bool strip = length(q[0].up) > 0.5f;
    for (size_t i = 0; i + 1 < q.size(); ++i) {
        const Node a = i ? q[i - 1] : Node{q[0].at * 2 - q[1].at, q[0].r}, b = q[i], c = q[i + 1], d = i + 2 < q.size() ? q[i + 2] : Node{c.at * 2 - b.at, c.r};
        const float t1 = sqrtf(length(b.at - a.at)) + 1e-6f, t2 = sqrtf(length(c.at - b.at)) + 1e-6f, t3 = sqrtf(length(d.at - c.at)) + 1e-6f;
        const V m1 = ((b.at - a.at) * (1 / t1) - (c.at - a.at) * (1 / (t1 + t2)) + (c.at - b.at) * (1 / t2)) * t2, m2 = ((c.at - b.at) * (1 / t2) - (d.at - b.at) * (1 / (t2 + t3)) + (d.at - c.at) * (1 / t3)) * t2;
        const float thin = std::max(0.004f, std::min(b.r, c.r));
        const int n = std::max(2, std::min(40, int(length(c.at - b.at) / (strip ? std::max(0.012f, std::max(b.r, c.r) * 0.1f) : thin * 0.2f)) + 1));
        for (int k = 0; k < n; ++k) {
            const float t = float(k) / float(n), t2_ = t * t, t3_ = t2_ * t, e = t2_ * (3 - 2 * t);
            s.push_back({b.at * (2 * t3_ - 3 * t2_ + 1) + m1 * (t3_ - 2 * t2_ + t) + c.at * (3 * t2_ - 2 * t3_) + m2 * (t3_ - t2_), strip ? std::max(0.002f, 0.5f * (2 * b.r + (c.r - a.r) * t + (2 * a.r - 5 * b.r + 4 * c.r - d.r) * t2_ + (3 * b.r - a.r - 3 * c.r + d.r) * t3_)) : b.r + (c.r - b.r) * e, b.up + (c.up - b.up) * e, b.flat + (c.flat - b.flat) * e});
        }
    }
    s.push_back(q.back());
    if (strip) o.part.kind = LOCK;
    const int N = strip ? 56 : 36, CAP = 8;
    float thin_ = 1;
    V way = unit(s[1].at - s[0].at), u = unit(cross(fabsf(way.y) < 0.9f ? V{0, 1, 0} : V{1, 0, 0}, way));
    uint32_t before = 0;
    bool had = false;
    auto ring = [&](V at, float r) {
        const V v = cross(way, u);
        const uint32_t first = uint32_t(o.p.size());
        for (int i = 0; i < N; ++i) { const float a = 6.2831853f * float(i) / N; o.p.push_back(at + (u * cosf(a) + v * ((strip ? copysignf(powf(fabsf(sinf(a)), 1.35f), sinf(a)) : sinf(a)) * thin_)) * r); }
        if (had) join_rings(&o, before, first, N);
        before = first;
        had = true;
    };
    for (size_t i = 0; i < s.size(); ++i) {
        const V next = i + 1 < s.size() ? s[i + 1].at - s[i].at : s[i].at - s[i - 1].at, last = i ? s[i].at - s[i - 1].at : next;
        const V to = unit(unit(next) + unit(last));
        if (i) {
            const V d = s[i].at - s[i - 1].at;
            const float l = std::max(1e-12f, dot(d, d));
            const V ul = u - d * (2 / l * dot(d, u)), wl = way - d * (2 / l * dot(d, way)), e = to - wl;
            const float h = dot(e, e);
            u = h > 1e-12f ? ul - e * (2 / h * dot(e, ul)) : ul;
        }
        way = to;
        u = unit(u - way * dot(u, way));
        if (strip) { const V side = cross(s[i].up, way); if (length(side) > 0.05f) u = unit(side); thin_ = s[i].flat; }
        const float r = std::max(0.002f, s[i].r);
        if (i == 0) for (int k = 1; k < CAP; ++k) { const float a = 1.5707963f * float(k) / CAP; if (k == 1) { ring(s[0].at - way * (r * cosf(a)), r * sinf(a)); close_ring(&o, before, N, s[0].at - way * r, true); } else ring(s[0].at - way * (r * cosf(a)), r * sinf(a)); }
        ring(s[i].at, r);
        if (i + 1 == s.size()) { for (int k = CAP - 1; k > 0; --k) { const float a = 1.5707963f * float(k) / CAP; ring(s[i].at + way * (r * cosf(a)), r * sinf(a)); } close_ring(&o, before, N, s[i].at + way * r, false); }
    }
    o.color.assign(o.p.size(), BARE);
    o.settle();
    return o;
}

Piece lathe(const std::vector<Node>& in) {
    Piece o;
    o.part.kind = LATHE;
    std::vector<Node> q;
    for (const Node& n : in) { const float r = std::max(0.004f, n.r); if (q.empty() || length(n.at - q.back().at) + fabsf(r - q.back().r) > 0.012f) q.push_back({n.at, r}); }
    if (q.size() < 2) return o;
    if (q.front().at.y > q.back().at.y) std::reverse(q.begin(), q.end());
    const int N = 72;
    uint32_t before = 0;
    for (size_t i = 0; i < q.size(); ++i) {
        const uint32_t first = uint32_t(o.p.size());
        for (int k = 0; k < N; ++k) { const float a = 6.2831853f * float(k) / N; o.p.push_back({q[i].at.x + cosf(a) * q[i].r, q[i].at.y, q[i].at.z - sinf(a) * q[i].r}); }
        if (i) join_rings(&o, before, first, N);
        before = first;
    }
    close_ring(&o, 0, N, q.front().at, true);
    close_ring(&o, before, N, q.back().at, false);
    o.color.assign(o.p.size(), BARE);
    o.settle();
    return o;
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
float comic(V p) {
    p.x = fabsf(p.x);
    float d = ball(p, {0, 0.30f, -0.08f}, {0.64f, 0.63f, 0.70f});
    d = join(d, ball(p, {0, -0.02f, 0.16f}, {0.55f, 0.50f, 0.47f}), 0.22f);
    { const V o{-p.x, p.y, p.z}, a{0.33f, -0.18f, 0.10f}, b{0.02f, -0.50f, 0.40f}; d = join(d, join(bone(p, a, b, 0.17f, 0.075f), bone(o, a, b, 0.17f, 0.075f), 0.12f), 0.20f); }
    d = join(d, ball(p, {0.27f, -0.20f, 0.34f}, {0.17f, 0.15f, 0.17f}), 0.16f);
    d = carve(d, ball(p, {0.265f, 0.02f, 0.80f}, {0.185f, 0.150f, 0.23f}), 0.12f);
    d = join(d, bone(p, {0, 0.02f, 0.565f}, {0, -0.17f, 0.640f}, 0.018f, 0.020f), 0.09f);
    d = join(d, ball(p, {0, -0.335f, 0.505f}, {0.12f, 0.075f, 0.075f}), 0.10f);
    float ear = ball(p, {0.60f, -0.02f + (p.z + 0.06f) * 0.3f, -0.06f}, {0.045f, 0.155f, 0.095f});
    ear = carve(ear, ball(p, {0.665f, 0.0f, -0.035f}, {0.055f, 0.095f, 0.055f}), 0.05f);
    d = join(d, ear, 0.06f);
    d = join(d, bone(p, {0, -0.30f, -0.12f}, {0, -1.05f, -0.20f}, 0.19f, 0.215f), 0.16f);
    return std::max(d, -1.0f - p.y);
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
            case COMIC: d = comic(p); break;
            case CONE: { const float a = sqrtf(p.x * p.x + p.z * p.z), h = (p.y + 0.85f) / 1.7f; d = std::max((a - 0.75f * (1 - h)) * 0.915f, -0.85f - p.y) - 0.03f; break; }
            case RING: { const float a = sqrtf(p.x * p.x + p.z * p.z) - 0.66f; d = sqrtf(a * a + p.y * p.y) - 0.24f; break; }
            case PILL: d = bone(p, {0, -0.55f, 0}, {0, 0.55f, 0}, 0.38f, 0.38f); break;
            case PLATE: d = box(p, {0.92f, 0.10f, 0.92f}, 0.04f); break;
            default: d = length(p) - 0.9f;
            }
            const bool rim = !x || !y || !(z + s.z0) || x == g.nx - 1 || y == g.ny - 1 || z + s.z0 == g.nz - 1;
            s.d[size_t(z) * layer + size_t(y) * row + size_t(x)] = rim ? BAND : std::min(BAND, std::max(-BAND, d / g.cell));
        }
    }, out);
    if (!out->parts.empty()) out->parts[0].kind = shape;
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
    m.parts[0].kind = MODEL;
    *out = std::move(m);
    return true;
}

namespace {
template <class T> void put(std::string* s, const T* v, size_t n) { s->append(reinterpret_cast<const char*>(v), n * sizeof(T)); }
template <class T> bool get(const std::string& d, size_t* at, T* v, size_t n) {
    if (n > (d.size() - *at) / sizeof(T)) return false;
    memcpy(v, d.data() + *at, n * sizeof(T));
    *at += n * sizeof(T);
    return true;
}
bool sane(const float* f, size_t n) { for (size_t i = 0; i < n; ++i) if (!(fabsf(f[i]) < 1e6f)) return false; return true; }
}  // namespace

std::string write_obj(const Mesh& m) {
    std::string s = "# SAI2-Plugins\n";
    s.reserve(m.p.size() * 60 + m.tri.size() * 8);
    char b[160];
    uint32_t p0 = 0, c0 = 0, gone = 0;
    for (size_t k = 0; k < m.parts.size(); ++k) {
        const Part& q = m.parts[k];
        if (q.shown) {
            s += q.name.empty() ? "o part" + std::to_string(k + 1) + "\n" : "o " + q.name + "\n";
            for (uint32_t i = p0; i < p0 + q.points; ++i) {
                uint32_t c = m.color[i];
                for (const Print& p : q.prints) c = p.over(m.p[i], m.n[i], c);
                s.append(b, size_t(snprintf(b, sizeof b, "v %.6f %.6f %.6f %.4f %.4f %.4f\n", double(m.p[i].x), double(m.p[i].y), double(m.p[i].z), (c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0)));
            }
            for (uint32_t t = c0; t < c0 + q.corners; t += 3) s.append(b, size_t(snprintf(b, sizeof b, "f %u %u %u\n", m.tri[t] + 1 - gone, m.tri[t + 1] + 1 - gone, m.tri[t + 2] + 1 - gone)));
        } else gone += q.points;
        p0 += q.points; c0 += q.corners;
    }
    return s;
}
std::string write_stl(const Mesh& m) {
    std::string s(80, '\0');
    uint32_t n = 0, c0 = 0;
    put(&s, &n, 1);
    for (const Part& q : m.parts) {
        if (q.shown) for (uint32_t t = c0; t < c0 + q.corners; t += 3, ++n) {
            const V a = m.p[m.tri[t]], b = m.p[m.tri[t + 1]], c = m.p[m.tri[t + 2]];
            auto up = [](V v) { return V{v.x, -v.z, v.y}; };
            const V f[4] = {up(unit(cross(b - a, c - a))), up(a), up(b), up(c)};
            put(&s, f, 4);
            const uint16_t none = 0;
            put(&s, &none, 1);
        }
        c0 += q.corners;
    }
    memcpy(&s[80], &n, 4);
    return s;
}

static const char MARK6[8] = {'S', '2', 'C', 'L', 'A', 'Y', '6', '\n'}, MARK5[8] = {'S', '2', 'C', 'L', 'A', 'Y', '5', '\n'}, MARK[8] = {'S', '2', 'C', 'L', 'A', 'Y', '1', '\n'}, MARK2[8] = {'S', '2', 'C', 'L', 'A', 'Y', '2', '\n'}, MARK3[8] = {'S', '2', 'C', 'L', 'A', 'Y', '3', '\n'}, MARK4[8] = {'S', '2', 'C', 'L', 'A', 'Y', '4', '\n'};
std::string save(const Mesh& m, const Look& l) {
    bool more = !m.keys.empty();
    std::vector<const Picture*> pictures;
    std::vector<const Face*> faces;
    bool skin = false;
    const auto note = [&](const std::vector<Print>& v) { for (const Print& q : v) if (q.face) { if (std::find(faces.begin(), faces.end(), q.face.get()) == faces.end()) faces.push_back(q.face.get()); } else if (std::find(pictures.begin(), pictures.end(), q.of.get()) == pictures.end()) pictures.push_back(q.of.get()); };
    for (const Part& p : m.parts) { more |= !p.name.empty() || !p.prints.empty(); skin |= p.shadow != 1 || p.gloss != 0.5f; note(p.prints); }
    for (const Key& k : m.keys) for (const auto& v : k.shape->prints) note(v);
    const bool sixth = skin || !faces.empty();
    more |= sixth;
    std::string s(sixth ? MARK6 : !m.keys.empty() ? MARK5 : more ? MARK4 : MARK3, 8);
    s.reserve(64 + sizeof l + m.p.size() * (16 + 12 * m.keys.size()) + m.tri.size() * 4);
    const auto put_print = [&](const Print& q) {
        const uint32_t v2[2] = {uint32_t(q.pair), uint32_t(std::find(pictures.begin(), pictures.end(), q.of.get()) - pictures.begin())};
        put(&s, q.m, 12); put(&s, &q.eye, 1); put(&s, &q.near_, 1); put(&s, &q.far_, 1); put(&s, q.crop, 4); put(&s, v2, 2);
        const uint32_t f = q.face ? uint32_t(std::find(faces.begin(), faces.end(), q.face.get()) - faces.begin()) + 1 : 0;
        if (sixth) put(&s, &f, 1);
    };
    put(&s, &l, 1);
    const uint32_t n[3] = {uint32_t(m.parts.size()), uint32_t(m.p.size()), uint32_t(m.tri.size())};
    put(&s, n, 3);
    for (const Part& p : m.parts) {
        const uint32_t v[5] = {p.points, p.corners, uint32_t(p.shown), uint32_t(p.kind), uint32_t(p.nodes.size())};
        put(&s, v, 5);
        put(&s, p.nodes.data(), p.nodes.size());
        if (!more) continue;
        const uint32_t w[2] = {uint32_t(p.name.size()), uint32_t(p.prints.size())};
        put(&s, w, 2);
        if (sixth) { put(&s, &p.shadow, 1); put(&s, &p.gloss, 1); }
        s += p.name;
        for (const Print& q : p.prints) put_print(q);
    }
    if (more) {
        const uint32_t c = uint32_t(pictures.size());
        put(&s, &c, 1);
        for (const Picture* p : pictures) { const uint32_t v[2] = {uint32_t(p->w), uint32_t(p->h)}; put(&s, v, 2); put(&s, p->px.data(), p->px.size()); }
    }
    if (sixth) {
        const uint32_t c[3] = {uint32_t(faces.size()), FEATURES, TINTS};
        put(&s, c, 3);
        for (const Face* f : faces) { put(&s, f->v, FEATURES); put(&s, f->c, TINTS); put(&s, &f->tall, 1); }
    }
    put(&s, m.p.data(), m.p.size());
    put(&s, m.color.data(), m.color.size());
    put(&s, m.tri.data(), m.tri.size());
    if (m.keys.empty() && !sixth) return s;
    const uint32_t k[2] = {uint32_t(m.keys.size()), uint32_t(m.key + 1)};
    put(&s, k, 2);
    for (const Key& o : m.keys) {
        put(&s, &o.look, 1);
        for (size_t i = 0; i < m.parts.size(); ++i) {
            const uint32_t v[2] = {uint32_t(o.shape->nodes[i].size()), uint32_t(o.shape->prints[i].size())};
            put(&s, v, 2);
            put(&s, o.shape->nodes[i].data(), v[0]);
            for (const Print& q : o.shape->prints[i]) put_print(q);
        }
        put(&s, o.shape->p.data(), o.shape->p.size());
    }
    return s;
}
static bool unpack(const std::string& d, Mesh* out, Look* l) {
    if (d.size() < 8) return false;
    const bool old = !memcmp(d.data(), MARK, 8), second = !memcmp(d.data(), MARK2, 8);
    const bool sixth = !memcmp(d.data(), MARK6, 8), keyed = sixth || !memcmp(d.data(), MARK5, 8), more = keyed || !memcmp(d.data(), MARK4, 8);
    if (!old && !second && !more && memcmp(d.data(), MARK3, 8)) return false;
    size_t at = 8;
    Look look;
    Mesh m;
    uint32_t n[3] = {1, 0, 0};
    if (!get(d, &at, &look, 1) || !(old ? get(d, &at, n + 1, 2) : get(d, &at, n, 3))) return false;
    if (!sane(reinterpret_cast<const float*>(&look), sizeof look / 4)) return false;
    if (!n[0] || n[0] > PARTS || !n[1] || !n[2] || n[2] % 3 || n[1] > n[2]) return false;
    m.parts.resize(n[0]);
    std::vector<std::vector<uint32_t>> which(n[0]), whose(n[0]);
    std::vector<std::shared_ptr<const Face>> faces;
    std::vector<std::shared_ptr<const Picture>> all;
    const auto get_print = [&](Print* q, uint32_t* of, uint32_t* face) {
        uint32_t v2[2];
        if (!get(d, &at, q->m, 12) || !get(d, &at, &q->eye, 1) || !get(d, &at, &q->near_, 1) || !get(d, &at, &q->far_, 1) || !get(d, &at, q->crop, 4) || !get(d, &at, v2, 2)) return false;
        if (!sane(q->m, 12) || !sane(&q->eye.x, 3) || !sane(&q->near_, 1) || !(q->far_ > q->near_) || !sane(q->crop, 4)) return false;
        q->pair = int(v2[0] & 0x7fffffff);
        *of = v2[1];
        *face = 0;
        return !sixth || get(d, &at, face, 1);
    };
    const auto finish = [&](Print* q, uint32_t of, uint32_t face) {
        if (face) { if (face > faces.size()) return false; q->face = faces[face - 1]; if (out) q->of = drawn(*q->face); return true; }
        if (of >= all.size()) return false;
        q->of = all[of];
        return true;
    };
    if (old) { m.parts[0].points = n[1]; m.parts[0].corners = n[2]; m.parts[0].kind = MODEL; }
    else {
        uint64_t points = 0, corners = 0;
        for (Part& p : m.parts) {
            uint32_t v[5];
            if (!get(d, &at, v, 5) || v[1] % 3 || v[3] > 64 || v[4] > 4096) return false;
            p.points = v[0]; p.corners = v[1]; p.shown = v[2] != 0; p.kind = int(v[3]);
            p.nodes.resize(v[4]);
            if (second) { std::vector<float> f(p.nodes.size() * 4); if (!get(d, &at, f.data(), f.size())) return false; for (size_t i = 0; i < p.nodes.size(); ++i) p.nodes[i] = {{f[i * 4], f[i * 4 + 1], f[i * 4 + 2]}, f[i * 4 + 3]}; }
            else if (!get(d, &at, p.nodes.data(), p.nodes.size())) return false;
            if (!sane(reinterpret_cast<const float*>(p.nodes.data()), p.nodes.size() * 8)) return false;
            points += p.points; corners += p.corners;
            if (!more) continue;
            uint32_t w[2];
            if (!get(d, &at, w, 2) || w[0] > 400 || w[1] > PRINTS || d.size() - at < w[0]) return false;
            if (sixth && (!get(d, &at, &p.shadow, 1) || !get(d, &at, &p.gloss, 1) || !(p.shadow >= 0 && p.shadow <= 1) || !(p.gloss >= 0 && p.gloss <= 1) || d.size() - at < w[0])) return false;
            p.name = d.substr(at, w[0]);
            at += w[0];
            p.prints.resize(w[1]);
            for (Print& q : p.prints) { uint32_t i, f; if (!get_print(&q, &i, &f)) return false; which[size_t(&p - m.parts.data())].push_back(i); whose[size_t(&p - m.parts.data())].push_back(f); }
        }
        if (points != n[1] || corners != n[2]) return false;
    }
    if (more) {
        uint32_t c;
        if (!get(d, &at, &c, 1) || c > 65536) return false;
        for (uint32_t i = 0; i < c; ++i) {
            uint32_t v[2];
            if (!get(d, &at, v, 2) || !v[0] || !v[1] || v[0] > 4096 || v[1] > 4096 || (d.size() - at) / 4 < size_t(v[0]) * v[1]) return false;
            auto p = std::make_shared<Picture>();
            p->w = int(v[0]); p->h = int(v[1]);
            p->px.resize(size_t(v[0]) * v[1]);
            get(d, &at, p->px.data(), p->px.size());
            all.push_back(p);
        }
        if (sixth) {
            uint32_t v[3];
            if (!get(d, &at, v, 3) || v[0] > 65536 || v[1] > 256 || v[2] > 256) return false;
            for (uint32_t i = 0; i < v[0]; ++i) {
                std::vector<float> a(v[1]);
                std::vector<uint32_t> b(v[2]);
                auto f = std::make_shared<Face>();
                if (!get(d, &at, a.data(), a.size()) || !get(d, &at, b.data(), b.size()) || !get(d, &at, &f->tall, 1) || !sane(a.data(), a.size()) || !sane(&f->tall, 1)) return false;
                std::copy(a.begin(), a.begin() + std::min<ptrdiff_t>(FEATURES, ptrdiff_t(a.size())), f->v);
                std::copy(b.begin(), b.begin() + std::min<ptrdiff_t>(TINTS, ptrdiff_t(b.size())), f->c);
                f->settle();
                faces.push_back(f);
            }
        }
        for (size_t k = 0; k < which.size(); ++k) for (size_t i = 0; i < which[k].size(); ++i) if (!finish(&m.parts[k].prints[i], which[k][i], whose[k][i])) return false;
    }
    if (keyed ? d.size() - at < size_t(n[1]) * 16 + size_t(n[2]) * 4 : d.size() - at != size_t(n[1]) * 16 + size_t(n[2]) * 4) return false;
    m.p.resize(n[1]); m.color.resize(n[1]); m.tri.resize(n[2]);
    get(d, &at, m.p.data(), m.p.size());
    get(d, &at, m.color.data(), m.color.size());
    get(d, &at, m.tri.data(), m.tri.size());
    if (!sane(&m.p[0].x, m.p.size() * 3)) return false;
    uint32_t p0 = 0, c0 = 0;
    for (const Part& p : m.parts) {
        for (uint32_t i = c0; i < c0 + p.corners; ++i) if (m.tri[i] < p0 || m.tri[i] >= p0 + p.points) return false;
        p0 += p.points; c0 += p.corners;
    }
    if (keyed) {
        uint32_t k[2];
        if (!get(d, &at, k, 2) || k[0] > 1000 || k[1] > k[0]) return false;
        m.key = int(k[1]) - 1;
        for (uint32_t i = 0; i < k[0]; ++i) {
            Key o;
            auto s = std::make_shared<Shape_>();
            if (!get(d, &at, &o.look, 1) || !sane(reinterpret_cast<const float*>(&o.look), sizeof o.look / 4)) return false;
            for (size_t p = 0; p < m.parts.size(); ++p) {
                uint32_t v[2];
                if (!get(d, &at, v, 2) || v[0] > 4096 || v[1] > PRINTS) return false;
                s->nodes.emplace_back(v[0]);
                if (!get(d, &at, s->nodes.back().data(), v[0]) || !sane(reinterpret_cast<const float*>(s->nodes.back().data()), size_t(v[0]) * 8)) return false;
                s->prints.emplace_back(v[1]);
                for (Print& q : s->prints.back()) { uint32_t of, f; if (!get_print(&q, &of, &f) || !finish(&q, of, f)) return false; }
            }
            if ((d.size() - at) / sizeof(V) < n[1]) return false;
            s->p.resize(n[1]);
            get(d, &at, s->p.data(), s->p.size());
            if (!sane(&s->p[0].x, s->p.size() * 3)) return false;
            o.shape = s;
            m.keys.push_back(o);
        }
        if (at != d.size()) return false;
    }
    if (l) *l = look;
    if (!out) return true;
    if (old) m.settle(); else m.index();
    *out = std::move(m);
    return true;
}
bool load(const std::string& d, Mesh* out, Look* l) { try { return unpack(d, out, l); } catch (const std::bad_alloc&) { return false; } }
}  // namespace clay
