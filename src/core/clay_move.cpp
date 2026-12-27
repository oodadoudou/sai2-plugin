#include "clay.h"
#include <string.h>
#include <algorithm>
#include <numeric>

namespace clay {
namespace {
void largest(double a[4][4], double* out) {
    double v[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int turn = 0; turn < 40; ++turn) {
        double off = 0, on = 0;
        for (int i = 0; i < 4; ++i) { on += a[i][i] * a[i][i]; for (int j = i + 1; j < 4; ++j) off += a[i][j] * a[i][j]; }
        if (off <= on * 1e-26) break;
        for (int p = 0; p < 3; ++p) for (int q = p + 1; q < 4; ++q) {
            if (a[p][q] == 0) continue;
            const double k = (a[q][q] - a[p][p]) / (2 * a[p][q]), t = (k >= 0 ? 1 : -1) / (fabs(k) + sqrt(k * k + 1)), c = 1 / sqrt(t * t + 1), s = t * c;
            for (int i = 0; i < 4; ++i) { const double x = a[i][p], y = a[i][q]; a[i][p] = c * x - s * y; a[i][q] = s * x + c * y; }
            for (int i = 0; i < 4; ++i) { const double x = a[p][i], y = a[q][i]; a[p][i] = c * x - s * y; a[q][i] = s * x + c * y; }
            for (int i = 0; i < 4; ++i) { const double x = v[i][p], y = v[i][q]; v[i][p] = c * x - s * y; v[i][q] = s * x + c * y; }
        }
    }
    int best = 0;
    for (int i = 1; i < 4; ++i) if (a[i][i] > a[best][best]) best = i;
    for (int i = 0; i < 4; ++i) out[i] = v[i][best];
}
Matrix inverse_of(const Matrix& m) {
    const float* q = m.r;
    const float c0 = q[4] * q[8] - q[5] * q[7], c1 = q[5] * q[6] - q[3] * q[8], c2 = q[3] * q[7] - q[4] * q[6], k = 1 / (q[0] * c0 + q[1] * c1 + q[2] * c2);
    Matrix o;
    const float r[9] = {c0 * k, (q[2] * q[7] - q[1] * q[8]) * k, (q[1] * q[5] - q[2] * q[4]) * k, c1 * k, (q[0] * q[8] - q[2] * q[6]) * k, (q[2] * q[3] - q[0] * q[5]) * k, c2 * k, (q[1] * q[6] - q[0] * q[7]) * k, (q[0] * q[4] - q[1] * q[3]) * k};
    std::copy(r, r + 9, o.r);
    o.by = V{} - (o(m.by) - o.by);
    return o;
}
}

Matrix Swing::at(float t) const {
    Matrix m;
    const float a = angle * t, s = powf(grow, t), c = cosf(a), k = sinf(a);
    const V e[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int i = 0; i < 3; ++i) { const V q = (e[i] * c + cross(axis, e[i]) * k + axis * (dot(axis, e[i]) * (1 - c))) * s; m.r[i] = q.x; m.r[3 + i] = q.y; m.r[6 + i] = q.z; }
    const float along = dot(by, axis);
    const V flat = by - axis * along, side = cross(axis, flat);
    const float g = grow - 1, up = fabsf(g) < 1e-4f ? t : (s - 1) / g;
    const float wx = grow * cosf(angle) - 1, wy = grow * sinf(angle), zx = s * c - 1, zy = s * k, l = wx * wx + wy * wy;
    const float fx = l < 1e-7f ? t : (zx * wx + zy * wy) / l, fy = l < 1e-7f ? 0 : (zy * wx - zx * wy) / l;
    m.by = axis * (along * up) + flat * fx + side * fy;
    return m;
}
Swing swing(const V* a, const V* b, const std::vector<uint32_t>& of, const std::vector<float>* weight) {
    Swing o;
    if (of.empty()) return o;
    const size_t step = 1 + of.size() / 30000;
    V ca, cb;
    double n = 0;
    double sax = 0, say = 0, saz = 0, sbx = 0, sby = 0, sbz = 0;
    for (size_t k = 0; k < of.size(); k += step) { const double w = weight ? double((*weight)[k]) : 1; const V p = a[of[k]], q = b[of[k]]; sax += p.x * w; say += p.y * w; saz += p.z * w; sbx += q.x * w; sby += q.y * w; sbz += q.z * w; n += w; }
    if (!(n > 0)) return o;
    ca = {float(sax / n), float(say / n), float(saz / n)}; cb = {float(sbx / n), float(sby / n), float(sbz / n)};
    double s[3][3] = {}, la = 0, lb = 0;
    for (size_t k = 0; k < of.size(); k += step) {
        const double w = weight ? double((*weight)[k]) : 1;
        const V p = a[of[k]] - ca, q = b[of[k]] - cb;
        const double x[3] = {p.x, p.y, p.z}, y[3] = {q.x, q.y, q.z};
        for (int i = 0; i < 3; ++i) { la += w * x[i] * x[i]; lb += w * y[i] * y[i]; for (int j = 0; j < 3; ++j) s[i][j] += w * x[i] * y[j]; }
    }
    o.by = cb - ca;
    if (la < 1e-14 * n || lb < 1e-14 * n) return o;
    double m[4][4] = {
        {s[0][0] + s[1][1] + s[2][2], s[1][2] - s[2][1], s[2][0] - s[0][2], s[0][1] - s[1][0]},
        {0, s[0][0] - s[1][1] - s[2][2], s[0][1] + s[1][0], s[2][0] + s[0][2]},
        {0, 0, s[1][1] - s[0][0] - s[2][2], s[1][2] + s[2][1]},
        {0, 0, 0, s[2][2] - s[0][0] - s[1][1]}};
    for (int i = 0; i < 4; ++i) for (int j = 0; j < i; ++j) m[i][j] = m[j][i];
    double q[4];
    largest(m, q);
    if (q[0] < 0) for (double& v : q) v = -v;
    const double l = sqrt(q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    o.angle = float(2 * atan2(l, q[0]));
    if (l > 1e-9) o.axis = {float(q[1] / l), float(q[2] / l), float(q[3] / l)};
    if (o.angle < 2e-5f) o.angle = 0;
    o.grow = float(sqrt(lb / la));
    if (fabsf(o.grow - 1) < 1e-4f) o.grow = 1;
    const V to = Swing{o.axis, o.angle, o.grow, {}}.at(1)(ca);
    o.by = cb - to;
    return o;
}

Between::Between(const Mesh& m, const Key& a, const Key& b) : from(a.shape), to(b.shape) {
    const size_t N = m.p.size();
    if (!from || !to || from->p.size() != N || to->p.size() != N) { from = to = nullptr; return; }
    const V *p = from->p.data(), *q = to->p.data();
    of.assign(N, -1);
    if (from == to) return;
    const Box box = [&] { Box o; for (size_t i = 0; i < N; i += 1 + N / 5000) o.add(p[i]); return o; }();
    const float least = length(box.hi - box.lo) * 2e-5f;
    std::vector<uint8_t> on(N);
    for (size_t i = 0; i < N; ++i) { const V d = q[i] - p[i]; on[i] = dot(d, d) > least * least; }
    std::vector<uint32_t> up(N);
    std::iota(up.begin(), up.end(), 0u);
    auto top = [&](uint32_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; };
    for (size_t t = 0; t < m.tri.size(); t += 3) for (int k = 0; k < 3; ++k) { const uint32_t x = m.tri[t + size_t(k)], y = m.tri[t + size_t((k + 1) % 3)]; if (on[x] && on[y]) { const uint32_t c = top(x), d = top(y); if (c != d) up[std::max(c, d)] = std::min(c, d); } }
    uint32_t p0 = 0;
    std::vector<uint32_t> many(N, 0), root(N);
    for (size_t i = 0; i < N; ++i) if (on[i]) ++many[root[i] = top(uint32_t(i))];
    std::vector<std::vector<uint32_t>> all;
    for (size_t k = 0; k < m.parts.size(); ++k) {
        const uint32_t p1 = p0 + m.parts[k].points;
        std::vector<int> name;
        const int before = int(all.size());
        size_t moved = 0;
        for (uint32_t i = p0; i < p1; ++i) moved += on[i];
        const bool whole = moved * 50 > size_t(p1 - p0) * 49;
        for (uint32_t i = p0; i < p1; ++i) {
            if (!on[i] && !whole) continue;
            if (whole) { if (int(all.size()) == before) all.emplace_back(); of[i] = before; all.back().push_back(i); continue; }
            if (many[root[i]] < 40) continue;
            if (root[i] == i) { of[i] = int(all.size()); all.emplace_back(); }
            of[i] = of[root[i]];
            all[size_t(of[i])].push_back(i);
        }
        groups.push_back({before, int(all.size())});
        p0 = p1;
    }
    share.assign(N, 0);
    back.assign(N, V{});
    move.resize(all.size());
    each(int(all.size()), [&](int g) {
        const std::vector<uint32_t>& ids = all[size_t(g)];
        std::vector<float> w(ids.size(), 1);
        Swing s;
        for (int turn = 0; turn < 4; ++turn) {
            s = swing(p, q, ids, turn ? &w : nullptr);
            const Matrix x = s.at(1);
            double sum = 0;
            for (size_t i = 0; i < ids.size(); ++i) {
                const V miss = x(p[ids[i]]) - q[ids[i]], went = q[ids[i]] - p[ids[i]], stay = x(p[ids[i]]) - p[ids[i]];
                const float d = std::max(least, std::max(length(went), length(stay)));
                w[i] = std::max(0.0f, 1 - length(miss) / d);
                sum += w[i];
            }
            if (sum < 1) { s = Swing(); break; }
        }
        move[size_t(g)] = s;
        const Matrix home = inverse_of(s.at(1));
        for (size_t i = 0; i < ids.size(); ++i) { share[ids[i]] = s.angle == 0 && s.grow == 1 ? 0 : w[i]; back[ids[i]] = home(q[ids[i]]); }
    });
}
void Between::at(float t, Mesh* out) const {
    if (!from) return;
    const size_t N = from->p.size();
    out->p.resize(N);
    const V *p = from->p.data(), *q = to->p.data();
    if (t <= 0 || from == to) out->p = from->p;
    else if (t == 1) out->p = to->p;
    else {
        std::vector<Matrix> x;
        for (const Swing& s : move) x.push_back(s.at(t));
        const int part = 8192;
        each(int((N + part - 1) / part), [&](int g) {
            for (size_t i = size_t(g) * part, z = std::min(N, i + part); i < z; ++i) {
                const V line = p[i] + (q[i] - p[i]) * t;
                const float k = of[i] < 0 ? 0 : share[i];
                out->p[i] = k <= 0 ? line : line * (1 - k) + x[size_t(of[i])](p[i] + (back[i] - p[i]) * t) * k;
            }
        });
    }
    for (size_t k = 0; k < out->parts.size() && k < from->prints.size(); ++k) {
        std::vector<Print>& o = out->parts[k].prints;
        o = t == 1 ? to->prints[k] : from->prints[k];
        if (t <= 0 || t == 1 || from == to || to->prints[k].size() != o.size()) continue;
        for (size_t i = 0; i < o.size(); ++i) {
            const Print was = o[i];
            const auto off = [&](const Print& a) { float s = 0; for (int n = 0; n < 12; ++n) s += fabsf(a.m[n] - to->prints[k][i].m[n]); return s; };
            float best = off(was);
            for (int g = groups[k].first; g < groups[k].second; ++g) { const float d = off(was.through(move[size_t(g)].at(1))); if (d < best * 0.9f) { best = d; o[i] = was.through(move[size_t(g)].at(t)); } }
        }
    }
}

void Mesh::normals() {
    n.resize(p.size());
    each(int((p.size() + GROUP * 8 - 1) / (GROUP * 8)), [&](int g) { for (size_t i = size_t(g) * GROUP * 8, z = std::min(p.size(), i + GROUP * 8); i < z; ++i) normal(uint32_t(i)); });
}
std::shared_ptr<Shape_> Mesh::shape() const {
    auto s = std::make_shared<Shape_>();
    s->p = p;
    for (const Part& o : parts) { s->nodes.push_back(o.nodes); s->prints.push_back(o.prints); }
    return s;
}
bool Mesh::same(const Shape_& s) const {
    if (s.p.size() != p.size() || s.nodes.size() != parts.size() || memcmp(s.p.data(), p.data(), p.size() * sizeof(V))) return false;
    for (size_t k = 0; k < parts.size(); ++k) {
        const std::vector<Node>&a = s.nodes[k], &b = parts[k].nodes;
        const std::vector<Print>&c = s.prints[k], &d = parts[k].prints;
        if (a.size() != b.size() || c.size() != d.size() || (!a.empty() && memcmp(a.data(), b.data(), a.size() * sizeof(Node)))) return false;
        for (size_t i = 0; i < c.size(); ++i) if (c[i].of != d[i].of || c[i].pair != d[i].pair || memcmp(c[i].m, d[i].m, sizeof c[i].m) || memcmp(c[i].crop, d[i].crop, sizeof c[i].crop)) return false;
    }
    return true;
}
Follow::Follow(const Mesh& m, uint32_t p0, uint32_t p1, const std::vector<V>& at) {
    if (p1 <= p0 || at.empty()) return;
    Box b;
    for (uint32_t i = p0; i < p1; ++i) b.add(m.p[i]);
    const V d = b.hi - b.lo;
    const float wide = std::max({d.x, d.y, d.z, 1e-6f});
    const int most = std::max(4, std::min(200, int(sqrtf(float(p1 - p0) / 2))));
    const float cell = wide / float(most);
    const int nx = int(d.x / cell) + 1, ny = int(d.y / cell) + 1, nz = int(d.z / cell) + 1;
    const auto place = [&](V v, int* c) { c[0] = std::max(0, std::min(nx - 1, int((v.x - b.lo.x) / cell))); c[1] = std::max(0, std::min(ny - 1, int((v.y - b.lo.y) / cell))); c[2] = std::max(0, std::min(nz - 1, int((v.z - b.lo.z) / cell))); };
    const auto name = [&](const int* c) { return (size_t(c[2]) * size_t(ny) + size_t(c[1])) * size_t(nx) + size_t(c[0]); };
    std::vector<uint32_t> first(size_t(nx) * size_t(ny) * size_t(nz) + 1, 0), ids(p1 - p0);
    int c[3];
    for (uint32_t i = p0; i < p1; ++i) { place(m.p[i], c); ++first[name(c) + 1]; }
    for (size_t i = 1; i < first.size(); ++i) first[i] += first[i - 1];
    std::vector<uint32_t> next(first.begin(), first.end() - 1);
    for (uint32_t i = p0; i < p1; ++i) { place(m.p[i], c); ids[next[name(c)]++] = i; }
    corner.resize(at.size() * 3);
    weight.resize(at.size());
    const int part = 2048;
    each(int((at.size() + part - 1) / part), [&](int g) {
        for (size_t k = size_t(g) * part, z = std::min(at.size(), k + part); k < z; ++k) {
            const V v = at[k];
            int e[3];
            place(v, e);
            const V in{std::min(b.hi.x, std::max(b.lo.x, v.x)), std::min(b.hi.y, std::max(b.lo.y, v.y)), std::min(b.hi.z, std::max(b.lo.z, v.z))};
            const float out = length(v - in);
            float best = 1e30f;
            uint32_t near_ = p0;
            for (int r = 0; r <= std::max({nx, ny, nz}); ++r) {
                if (r > 1 && float(r - 1) * cell > sqrtf(best) + out) break;
                for (int zz = std::max(0, e[2] - r); zz <= std::min(nz - 1, e[2] + r); ++zz) for (int yy = std::max(0, e[1] - r); yy <= std::min(ny - 1, e[1] + r); ++yy) {
                    const bool shell_ = abs(zz - e[2]) == r || abs(yy - e[1]) == r;
                    for (int xx = e[0] - r; xx <= e[0] + r; xx += shell_ || !r ? 1 : 2 * r) {
                        if (xx < 0 || xx >= nx) continue;
                        const int q[3] = {xx, yy, zz};
                        for (uint32_t i = first[name(q)]; i < first[name(q) + 1]; ++i) { const V o = m.p[ids[i]] - v; const float l = dot(o, o); if (l < best) { best = l; near_ = ids[i]; } }
                    }
                }
            }
            uint32_t* o = &corner[k * 3];
            o[0] = o[1] = o[2] = near_;
            weight[k] = {1, 0, 0};
            best = 1e30f;
            for (uint32_t r = m.first[near_]; r < m.first[near_ + 1]; ++r) {
                const uint32_t* t = &m.tri[size_t(m.ring[r]) * 3];
                const V w = shares(v, m.p[t[0]], m.p[t[1]], m.p[t[2]]), f = m.p[t[0]] * w.x + m.p[t[1]] * w.y + m.p[t[2]] * w.z - v;
                const float l = dot(f, f);
                if (l < best) { best = l; std::copy(t, t + 3, o); weight[k] = w; }
            }
        }
    });
}
V Follow::by(size_t i, const std::vector<V>& was, const std::vector<V>& now) const {
    if (weight.empty()) return {};
    const uint32_t* o = &corner[i * 3];
    const V w = weight[i];
    return (now[o[0]] - was[o[0]]) * w.x + (now[o[1]] - was[o[1]]) * w.y + (now[o[2]] - was[o[2]]) * w.z;
}

void even(std::vector<V>* v, const std::vector<uint32_t>& tri) {
    std::vector<V> sum(v->size());
    std::vector<float> n(v->size());
    for (int turn = 0; turn < 8; ++turn) {
        std::fill(sum.begin(), sum.end(), V{});
        std::fill(n.begin(), n.end(), 0.0f);
        for (size_t t = 0; t < tri.size(); t += 3) for (size_t i = 0; i < 3; ++i) { sum[tri[t + i]] = sum[tri[t + i]] + (*v)[tri[t + (i + 1) % 3]] + (*v)[tri[t + (i + 2) % 3]]; n[tri[t + i]] += 2; }
        for (size_t i = 0; i < v->size(); ++i) if (n[i] > 0) (*v)[i] = (*v)[i] * 0.4f + sum[i] * (0.6f / n[i]);
    }
}

void Work::rekey(std::vector<Key> keys, int key, bool with) {
    end();
    Step s;
    s.keyed = true; s.with = with; s.active = active;
    s.keys.swap(m.keys); s.key = m.key;
    m.keys = std::move(keys); m.key = key;
    done.push_back(std::move(s));
    undone.clear();
    ++count;
    trim();
}
void Work::write_key(const Look& look, bool camera) {
    end();
    if (m.key < 0 || m.key >= int(m.keys.size())) return;
    if (camera) m.keys[size_t(m.key)].look = look;
    if (m.same(*m.keys[size_t(m.key)].shape)) return;
    std::vector<Key> k = m.keys;
    k[size_t(m.key)].shape = m.shape();
    rekey(std::move(k), m.key, !done.empty());
}
void Work::add_key(const Look& look, bool camera) {
    write_key(look, camera);
    std::vector<Key> k = m.keys;
    int at = m.key;
    if (k.empty()) { k.push_back({m.shape(), look}); at = 0; }
    at = std::max(0, std::min(at, int(k.size()) - 1));
    k.insert(k.begin() + at + 1, Key{m.shape(), look});
    rekey(std::move(k), at + 1);
}
void Work::to_key(int k, bool with) {
    end();
    if (k < 0 || k >= int(m.keys.size())) return;
    const std::shared_ptr<const Shape_> s = m.keys[size_t(k)].shape;
    if (s->p.size() != m.p.size() || s->nodes.size() != m.parts.size()) return;
    begin();
    now.keyed = true; now.with = with; now.keys = m.keys; now.key = m.key;
    m.key = k;
    for (size_t i = 0; i < m.p.size(); ++i) if (memcmp(&m.p[i], &s->p[i], sizeof(V))) { save(uint32_t(i)); m.p[i] = s->p[i]; touched.push_back(uint32_t(i)); }
    for (int o = 0; o < int(m.parts.size()); ++o) {
        Part& q = m.parts[size_t(o)];
        if (!q.nodes.empty() || !s->nodes[size_t(o)].empty()) { now.nodes.push_back({o, q.nodes}); q.nodes = s->nodes[size_t(o)]; }
        if (!q.prints.empty() || !s->prints[size_t(o)].empty()) { now.prints.push_back({o, q.prints}); q.prints = s->prints[size_t(o)]; }
    }
    moved();
    end();
}
void Work::drop_key(int k) {
    if (k < 0 || k >= int(m.keys.size())) return;
    const bool here = k == m.key;
    if (m.keys.size() < 3) { if (here) to_key(1 - k); rekey({}, -1, here); return; }
    const int then = here ? (k + 1 < int(m.keys.size()) ? k + 1 : k - 1) : m.key;
    if (here) to_key(then);
    std::vector<Key> n = m.keys;
    n.erase(n.begin() + k);
    rekey(std::move(n), then > k ? then - 1 : then, here);
}
void Work::shift_key(int from, int to) {
    const int n = int(m.keys.size());
    if (from < 0 || to < 0 || from >= n || to >= n || from == to) return;
    std::vector<Key> k = m.keys;
    const Key o = k[size_t(from)];
    k.erase(k.begin() + from);
    k.insert(k.begin() + to, o);
    int at = m.key;
    if (at == from) at = to; else { if (at > from) --at; if (at >= to) ++at; }
    rekey(std::move(k), at);
}
}
