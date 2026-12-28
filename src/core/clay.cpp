#include "clay.h"
#include "face.h"
#include <string.h>
#include <algorithm>
#include <atomic>
#include <thread>

namespace clay {

void Box::add(V p) {
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
}
void each(int n, void (*f)(void*, int), void* with) {
    const int crew = std::min(n, std::max(1, std::min(8, int(std::thread::hardware_concurrency()) / 2)));
    std::atomic<int> next{0};
    auto work = [&] { for (int i; (i = next++) < n;) f(with, i); };
    std::vector<std::thread> t;
    for (int i = 1; i < crew; ++i) t.emplace_back(work);
    work();
    for (auto& i : t) i.join();
}

Box Mesh::all() const { Box b; for (const Box& g : near_) { b.add(g.lo); b.add(g.hi); } return b; }

void Mesh::normal(uint32_t i) {
    V s;
    for (uint32_t k = first[i]; k < first[i + 1]; ++k) { const uint32_t* t = &tri[size_t(ring[k]) * 3]; s = s + cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]]); }
    n[i] = unit(s);
}
void Mesh::group_points(size_t g) {
    Box b;
    for (size_t i = g * GROUP, z = std::min(p.size(), i + GROUP); i < z; ++i) b.add(p[i]);
    near_[g] = b;
}
void Mesh::group_faces(size_t g) {
    Box b;
    for (size_t i = g * GROUP * 3, z = std::min(tri.size(), i + GROUP * 3); i < z; ++i) b.add(p[tri[i]]);
    face[g] = b;
}

void Mesh::index() {
    const size_t N = p.size(), T = tri.size() / 3;
    first.assign(N + 1, 0);
    for (uint32_t i : tri) ++first[i + 1];
    for (size_t i = 0; i < N; ++i) first[i + 1] += first[i];
    ring.resize(tri.size());
    std::vector<uint32_t> at(first.begin(), first.end() - 1);
    for (size_t i = 0; i < tri.size(); ++i) ring[at[tri[i]]++] = uint32_t(i / 3);
    n.resize(N);
    near_.resize((N + GROUP - 1) / GROUP);
    face.resize((T + GROUP - 1) / GROUP);
    each(int(near_.size()), [&](int g) { group_points(size_t(g)); for (size_t i = size_t(g) * GROUP, z = std::min(N, i + GROUP); i < z; ++i) normal(uint32_t(i)); });
    each(int(face.size()), [&](int g) { group_faces(size_t(g)); });
}

void Piece::settle() {
    Box b;
    for (V v : p) b.add(v);
    const float side = std::max({b.hi.x - b.lo.x, b.hi.y - b.lo.y, b.hi.z - b.lo.z, 1e-9f}), k = 1023 / side;
    auto spread = [](uint32_t v) { v = (v | v << 16) & 0x030000ff; v = (v | v << 8) & 0x0300f00f; v = (v | v << 4) & 0x030c30c3; return (v | v << 2) & 0x09249249; };
    const size_t N = p.size();
    std::vector<uint64_t> order(N);
    std::vector<uint8_t> used(N, 0);
    for (uint32_t i : tri) used[i] = 1;
    for (size_t i = 0; i < N; ++i) {
        const V q = (p[i] - b.lo) * k;
        order[i] = (used[i] ? uint64_t(spread(uint32_t(q.x)) | spread(uint32_t(q.y)) << 1 | spread(uint32_t(q.z)) << 2) : uint64_t(0xffffffff)) << 32 | i;
    }
    std::sort(order.begin(), order.end());
    while (!order.empty() && order.back() >> 32 == 0xffffffff && !used[uint32_t(order.back())]) order.pop_back();
    std::vector<uint32_t> to(N, 0);
    std::vector<V> np(order.size());
    std::vector<uint32_t> nc(order.size());
    for (size_t i = 0; i < order.size(); ++i) { const uint32_t o = uint32_t(order[i]); to[o] = uint32_t(i); np[i] = p[o]; nc[i] = o < color.size() ? color[o] : BARE; }
    for (Pose& o : poses) if (o.p.size() == N) { std::vector<V> q(order.size()); for (size_t i = 0; i < order.size(); ++i) q[i] = o.p[uint32_t(order[i])]; o.p.swap(q); }
    p.swap(np); color.swap(nc);
    const size_t T = tri.size() / 3;
    std::vector<uint64_t> faces(T);
    for (size_t t = 0; t < T; ++t) { uint32_t* q = &tri[t * 3]; for (int i = 0; i < 3; ++i) q[i] = to[q[i]]; faces[t] = uint64_t(std::min({q[0], q[1], q[2]})) << 32 | t; }
    std::sort(faces.begin(), faces.end());
    std::vector<uint32_t> nt(tri.size());
    for (size_t t = 0; t < T; ++t) memcpy(&nt[t * 3], &tri[size_t(uint32_t(faces[t])) * 3], 12);
    tri.swap(nt);
    part.points = uint32_t(p.size());
    part.corners = uint32_t(tri.size());
}
void Mesh::settle() {
    Piece one;
    if (parts.size() == 1) one.part = parts[0];
    one.p.swap(p); one.color.swap(color); one.tri.swap(tri);
    one.settle();
    p.swap(one.p); color.swap(one.color); tri.swap(one.tri);
    parts.assign(1, one.part);
    index();
}

void Mesh::range(int k, uint32_t* p0, uint32_t* p1, uint32_t* t0, uint32_t* t1) const {
    uint32_t a = 0, c = 0;
    for (int i = 0; i < k; ++i) { a += parts[size_t(i)].points; c += parts[size_t(i)].corners; }
    *p0 = a; *p1 = a + parts[size_t(k)].points;
    if (t0) { *t0 = c / 3; *t1 = (c + parts[size_t(k)].corners) / 3; }
}
Piece Mesh::piece(int k) const {
    uint32_t p0, p1, t0, t1;
    range(k, &p0, &p1, &t0, &t1);
    Piece o;
    o.part = parts[size_t(k)];
    o.p.assign(p.begin() + p0, p.begin() + p1);
    o.color.assign(color.begin() + p0, color.begin() + p1);
    o.tri.assign(tri.begin() + size_t(t0) * 3, tri.begin() + size_t(t1) * 3);
    for (uint32_t& i : o.tri) i -= p0;
    for (const Key& q : keys) o.poses.push_back({{q.shape->p.begin() + p0, q.shape->p.begin() + p1}, q.shape->nodes[size_t(k)], q.shape->prints[size_t(k)]});
    return o;
}
void Mesh::splice(int at, int count, const std::vector<Piece>& in) {
    uint32_t p0 = 0, c0 = 0, pn = 0, cn = 0, np = 0;
    for (int i = 0; i < at; ++i) { p0 += parts[size_t(i)].points; c0 += parts[size_t(i)].corners; }
    for (int i = at; i < at + count; ++i) { pn += parts[size_t(i)].points; cn += parts[size_t(i)].corners; }
    std::vector<V> v;
    std::vector<uint32_t> c, t;
    std::vector<Part> h;
    for (const Piece& o : in) {
        v.insert(v.end(), o.p.begin(), o.p.end());
        c.insert(c.end(), o.color.begin(), o.color.end());
        for (uint32_t i : o.tri) t.push_back(i + p0 + np);
        np += uint32_t(o.p.size());
        h.push_back(o.part);
        h.back().points = uint32_t(o.p.size());
        h.back().corners = uint32_t(o.tri.size());
    }
    if (!keys.empty()) {
        const auto fits = [&](const Piece& o) { if (o.poses.size() != keys.size()) return false; for (const Pose& q : o.poses) if (q.p.size() != o.p.size()) return false; return true; };
        std::vector<std::shared_ptr<Shape_>> next;
        for (const Key& k : keys) {
            auto s = std::make_shared<Shape_>();
            s->p.reserve(p.size() - pn + np);
            s->p.assign(k.shape->p.begin(), k.shape->p.begin() + p0);
            s->nodes.assign(k.shape->nodes.begin(), k.shape->nodes.begin() + at);
            s->prints.assign(k.shape->prints.begin(), k.shape->prints.begin() + at);
            next.push_back(s);
        }
        for (const Piece& o : in) {
            const bool own = fits(o);
            const Follow f(*this, p0, own ? p0 : p0 + pn, own ? std::vector<V>() : o.p);
            std::vector<uint32_t> ids(o.p.size());
            for (size_t i = 0; i < ids.size(); ++i) ids[i] = uint32_t(i);
            for (size_t k = 0; k < keys.size(); ++k) {
                Shape_& s = *next[k];
                if (int(k) == key || (!own && !pn)) { s.p.insert(s.p.end(), o.p.begin(), o.p.end()); s.nodes.push_back(o.part.nodes); s.prints.push_back(o.part.prints); continue; }
                if (own) { s.p.insert(s.p.end(), o.poses[k].p.begin(), o.poses[k].p.end()); s.nodes.push_back(o.poses[k].nodes); s.prints.push_back(o.poses[k].prints); continue; }
                std::vector<V> q(o.p.size());
                for (size_t i = 0; i < q.size(); ++i) q[i] = f.by(i, p, keys[k].shape->p);
                even(&q, o.tri);
                for (size_t i = 0; i < q.size(); ++i) q[i] = o.p[i] + q[i];
                s.p.insert(s.p.end(), q.begin(), q.end());
                s.nodes.push_back(o.part.nodes); s.prints.push_back(o.part.prints);
                if (s.nodes.back().empty() && s.prints.back().empty()) continue;
                Piece bare;
                bare.part.nodes.swap(s.nodes.back()); bare.part.prints.swap(s.prints.back());
                bare = moved(bare, swing(o.p.data(), q.data(), ids).at(1));
                s.nodes.back().swap(bare.part.nodes); s.prints.back().swap(bare.part.prints);
            }
        }
        for (size_t k = 0; k < keys.size(); ++k) {
            const Shape_& old = *keys[k].shape;
            next[k]->p.insert(next[k]->p.end(), old.p.begin() + p0 + pn, old.p.end());
            next[k]->nodes.insert(next[k]->nodes.end(), old.nodes.begin() + at + count, old.nodes.end());
            next[k]->prints.insert(next[k]->prints.end(), old.prints.begin() + at + count, old.prints.end());
            keys[k].shape = next[k];
        }
    }
    for (size_t i = c0 + cn; i < tri.size(); ++i) tri[i] = tri[i] - pn + np;
    p.erase(p.begin() + p0, p.begin() + p0 + pn); p.insert(p.begin() + p0, v.begin(), v.end());
    color.erase(color.begin() + p0, color.begin() + p0 + pn); color.insert(color.begin() + p0, c.begin(), c.end());
    tri.erase(tri.begin() + c0, tri.begin() + c0 + cn); tri.insert(tri.begin() + c0, t.begin(), t.end());
    parts.erase(parts.begin() + at, parts.begin() + at + count); parts.insert(parts.begin() + at, h.begin(), h.end());
    index();
}
Mesh Mesh::only(const std::vector<int>& which) const {
    Mesh o;
    std::vector<Piece> in;
    for (int k : which) in.push_back(piece(k));
    o.splice(0, 0, in);
    return o;
}
Box Mesh::box(int k) const {
    uint32_t p0, p1;
    range(k, &p0, &p1);
    Box b;
    for (uint32_t i = p0; i < p1; ++i) b.add(p[i]);
    return b;
}
float Mesh::edge(int k) const {
    uint32_t p0, p1, t0, t1;
    range(k, &p0, &p1, &t0, &t1);
    double sum = 0;
    size_t n = 0;
    for (uint32_t t = t0; t < t1; t += 1 + (t1 - t0) / 20000) { const uint32_t* q = &tri[size_t(t) * 3]; for (int i = 0; i < 3; ++i) { sum += double(length(p[q[i]] - p[q[(i + 1) % 3]])); ++n; } }
    return n ? float(sum / double(n)) : 0;
}

V Motion::operator()(V v, float share) const {
    V q = v - middle;
    q = {q.x * (1 + (grow.x - 1) * share), q.y * (1 + (grow.y - 1) * share), q.z * (1 + (grow.z - 1) * share)};
    if (angle != 0) { const float c = cosf(angle * share), s = sinf(angle * share); q = q * c + cross(axis, q) * s + axis * (dot(axis, q) * (1 - c)); }
    return middle + q + by * share;
}
Motion Motion::flipped() const {
    Motion m = *this;
    m.middle.x = -m.middle.x;
    m.axis = {axis.x, -axis.y, -axis.z};
    m.by.x = -m.by.x;
    return m;
}
Matrix Motion::all() const {
    Matrix m;
    m.by = (*this)({0, 0, 0}, 1);
    for (int i = 0; i < 3; ++i) { const V e = (*this)({float(i == 0), float(i == 1), float(i == 2)}, 1) - m.by; m.r[i] = e.x; m.r[3 + i] = e.y; m.r[6 + i] = e.z; }
    return m;
}

static bool inverse(const float* q, float* o) {
    const float c0 = q[4] * q[8] - q[5] * q[7], c1 = q[5] * q[6] - q[3] * q[8], c2 = q[3] * q[7] - q[4] * q[6], d = q[0] * c0 + q[1] * c1 + q[2] * c2;
    if (!(fabsf(d) > 1e-30f)) return false;
    const float k = 1 / d;
    o[0] = c0 * k; o[1] = (q[2] * q[7] - q[1] * q[8]) * k; o[2] = (q[1] * q[5] - q[2] * q[4]) * k;
    o[3] = c1 * k; o[4] = (q[0] * q[8] - q[2] * q[6]) * k; o[5] = (q[2] * q[3] - q[0] * q[5]) * k;
    o[6] = c2 * k; o[7] = (q[1] * q[6] - q[0] * q[7]) * k; o[8] = (q[0] * q[4] - q[1] * q[3]) * k;
    return true;
}
Print Print::project(V eye, V right, V up, V ahead, float cx, float cy, float hx, float hy, float angle) {
    Print p;
    p.eye = eye;
    const float c = cosf(angle), s = sinf(angle);
    const V x = (right * c + up * s - ahead * (cx * c + cy * s)) * (0.5f / hx) + ahead * 0.5f, y = (right * s - up * c - ahead * (cx * s - cy * c)) * (0.5f / hy) + ahead * 0.5f;
    const V row[3] = {x, y, ahead};
    for (int i = 0; i < 3; ++i) { p.m[i * 4] = row[i].x; p.m[i * 4 + 1] = row[i].y; p.m[i * 4 + 2] = row[i].z; p.m[i * 4 + 3] = -dot(row[i], eye); }
    return p;
}
bool Print::put(V p, float* u, float* v, float* w) const {
    *w = m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11];
    if (!(*w > 1e-6f)) return false;
    *u = (m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3]) / *w;
    *v = (m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7]) / *w;
    return true;
}
V Print::way(float u, float v) const {
    const float q[9] = {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]};
    float o[9];
    if (!inverse(q, o)) return {0, 0, 1};
    return {o[0] * u + o[1] * v + o[2], o[3] * u + o[4] * v + o[5], o[6] * u + o[7] * v + o[8]};
}
bool Print::flipped() const { return dot({m[0], m[1], m[2]}, cross({m[4], m[5], m[6]}, {m[8], m[9], m[10]})) < 0; }
void Print::slide(float du, float dv) { for (int i = 0; i < 4; ++i) { m[i] += du * m[8 + i]; m[4 + i] += dv * m[8 + i]; } }
void Print::grow(float k) { for (int i = 0; i < 4; ++i) for (int r : {0, 4}) m[r + i] = (m[r + i] - 0.5f * m[8 + i]) / k + 0.5f * m[8 + i]; }
void Print::turn(float angle) {
    const V a = way(0, 0.5f), b = way(1, 0.5f), c = way(0.5f, 0), d = way(0.5f, 1);
    const float k = length(b - a) / std::max(1e-12f, length(d - c)), co = cosf(angle), s = sinf(angle);
    for (int i = 0; i < 4; ++i) { const float x = m[i] - 0.5f * m[8 + i], y = m[4 + i] - 0.5f * m[8 + i]; m[i] = x * co + y * s / k + 0.5f * m[8 + i]; m[4 + i] = y * co - x * s * k + 0.5f * m[8 + i]; }
}
void Print::frame(float x, float y, float w, float h) { for (int i = 0; i < 4; ++i) { m[i] = (m[i] - x * m[8 + i]) / w; m[4 + i] = (m[4 + i] - y * m[8 + i]) / h; } }
Print Print::through(const Matrix& x) const {
    float o[9];
    if (!inverse(x.r, o)) return *this;
    Print p = *this;
    for (int r = 0; r < 12; r += 4) {
        const V a{m[r] * o[0] + m[r + 1] * o[3] + m[r + 2] * o[6], m[r] * o[1] + m[r + 1] * o[4] + m[r + 2] * o[7], m[r] * o[2] + m[r + 1] * o[5] + m[r + 2] * o[8]};
        p.m[r] = a.x; p.m[r + 1] = a.y; p.m[r + 2] = a.z; p.m[r + 3] = m[r + 3] - dot(a, x.by);
    }
    p.eye = x(eye);
    return p;
}
uint32_t Print::over(V p, V n, uint32_t color) const {
    float u, v, w;
    if (!of || !put(p, &u, &v, &w) || w < near_ || w > far_ || u <= 0 || v <= 0 || u >= 1 || v >= 1 || dot(n, unit(eye - p)) < 0.16f) return color;
    const float x = std::min(float(of->w - 1), std::max(0.0f, u * float(of->w) - 0.5f)), y = std::min(float(of->h - 1), std::max(0.0f, v * float(of->h) - 0.5f));
    const int ix = std::min(of->w - 1, int(x)), iy = std::min(of->h - 1, int(y)), jx = std::min(of->w - 1, ix + 1), jy = std::min(of->h - 1, iy + 1);
    const float fx = x - float(ix), fy = y - float(iy), k[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
    const uint32_t c[4] = {of->px[size_t(iy) * size_t(of->w) + size_t(ix)], of->px[size_t(iy) * size_t(of->w) + size_t(jx)], of->px[size_t(jy) * size_t(of->w) + size_t(ix)], of->px[size_t(jy) * size_t(of->w) + size_t(jx)]};
    float s[4] = {};
    for (int i = 0; i < 4; ++i) { const float a = float(c[i] >> 24) / 255 * k[i]; s[3] += a; for (int q = 0; q < 3; ++q) s[q] += float(c[i] >> (8 * q) & 255) * a; }
    uint32_t to = color & 0xff000000;
    for (int q = 0; q < 3; ++q) to |= uint32_t(std::min(255.0f, s[q] + float(color >> (8 * q) & 255) * (1 - s[3]) + 0.5f)) << (8 * q);
    return to;
}
void Mesh::fit(int part, Print* p, int n) const {
    std::vector<float> low(size_t(n), 1e30f), high(size_t(n), -1e30f);
    each(n, [&](int y) {
        for (int x = 0; x < n; ++x) {
            const float u = (float(x) + 0.5f) / float(n), v = (float(y) + 0.5f) / float(n);
            const V d = p->way(u, v);
            const float l = length(d);
            Hit h;
            if (!(l > 0) || !hit(p->eye, d * (1 / l), &h, part)) continue;
            low[size_t(y)] = std::min(low[size_t(y)], h.t / l); high[size_t(y)] = std::max(high[size_t(y)], h.t / l);
        }
    });
    const float a = *std::min_element(low.begin(), low.end()), b = *std::max_element(high.begin(), high.end());
    if (a > b) return;
    const float wide = std::max(length(p->way(1, 0.5f) - p->way(0, 0.5f)), length(p->way(0.5f, 1) - p->way(0.5f, 0))) * a / std::max(1e-6f, length(p->way(0.5f, 0.5f)));
    p->near_ = a - wide * 0.35f; p->far_ = b + wide * 0.35f;
}

bool Mesh::hit(V from, V way, Hit* out, int only, int but) const {
    float best = 1e30f;
    size_t which = 0;
    const V inv{1 / (fabsf(way.x) < 1e-12f ? 1e-12f : way.x), 1 / (fabsf(way.y) < 1e-12f ? 1e-12f : way.y), 1 / (fabsf(way.z) < 1e-12f ? 1e-12f : way.z)};
    float bu = 0, bv = 0;
    uint32_t c0 = 0;
    for (int k = 0; k < int(parts.size()); ++k) {
        const size_t t0 = c0 / 3, t1 = (c0 + parts[size_t(k)].corners) / 3;
        c0 += parts[size_t(k)].corners;
        if (!parts[size_t(k)].shown || (only >= 0 && only != k) || (but >= 0 && parts[size_t(k)].kind == but) || t0 == t1) continue;
        for (size_t g = t0 / GROUP; g <= (t1 - 1) / GROUP; ++g) {
        const Box& b = face[g];
        const float x0 = (b.lo.x - from.x) * inv.x, x1 = (b.hi.x - from.x) * inv.x, y0 = (b.lo.y - from.y) * inv.y, y1 = (b.hi.y - from.y) * inv.y, z0 = (b.lo.z - from.z) * inv.z, z1 = (b.hi.z - from.z) * inv.z;
        const float in = std::max({std::min(x0, x1), std::min(y0, y1), std::min(z0, z1)}), exit = std::min({std::max(x0, x1), std::max(y0, y1), std::max(z0, z1)});
        if (exit < std::max(in, 0.0f) || in > best) continue;
        for (size_t t = std::max(t0, g * GROUP), z = std::min(t1, g * GROUP + GROUP); t < z; ++t) {
            const V a = p[tri[t * 3]], e = p[tri[t * 3 + 1]] - a, f = p[tri[t * 3 + 2]] - a, q = cross(way, f);
            const float det = dot(e, q);
            if (det <= 1e-20f) continue;            // edge-on, or its back
            const V s = from - a, r = cross(s, e);
            const float u = dot(s, q), v = dot(way, r);
            if (u < 0 || v < 0 || u + v > det) continue;
            const float d = dot(f, r) / det;
            if (d > 0 && d < best) { best = d; which = t; bu = u / det; bv = v / det; out->part = k; }
        }
        }
    }
    if (best > 1e29f) return false;
    const uint32_t* t = &tri[which * 3];
    out->t = best;
    out->at = from + way * best;
    out->normal = unit(n[t[0]] * (1 - bu - bv) + n[t[1]] * bu + n[t[2]] * bv);
    out->color = color[bu + bv < 0.5f ? t[0] : bu > bv ? t[1] : t[2]] & 0xffffff;
    return true;
}

// ---- working on it
template <class F> void Work::around(V at, float r, int part, F f) const {
    if (part < 0 || part >= int(m.parts.size())) return;
    uint32_t p0, p1;
    m.range(part, &p0, &p1);
    if (p0 == p1) return;
    for (size_t g = p0 / Mesh::GROUP; g <= (p1 - 1) / Mesh::GROUP; ++g) {
        const Box& b = m.near_[g];
        const float x = std::max({b.lo.x - at.x, 0.0f, at.x - b.hi.x}), y = std::max({b.lo.y - at.y, 0.0f, at.y - b.hi.y}), z = std::max({b.lo.z - at.z, 0.0f, at.z - b.hi.z});
        if (x * x + y * y + z * z >= r * r) continue;
        for (size_t i = std::max<size_t>(p0, g * Mesh::GROUP), e = std::min<size_t>(p1, g * Mesh::GROUP + Mesh::GROUP); i < e; ++i) {
            const V d = m.p[i] - at;
            const float q = dot(d, d) / (r * r);
            if (q < 1) f(uint32_t(i), q);
        }
    }
}
void Work::begin() {
    if (open) end();
    open = true;
    now = Step();
    active = std::max(0, std::min(active, int(m.parts.size()) - 1));
    other_ = active;
    bent = rigid = false;
    last_ = Motion();
    if (saved.size() != m.p.size()) { saved.assign(m.p.size(), 0); seen.assign(m.p.size(), 0); stroke = round = 0; }
    ++stroke;
}
void Work::begin(V at, const Brush& b) {
    begin();
    if (!b.mirror || m.parts.size() < 2) return;
    if (b.alone) { const int k = twin(active); if (k >= 0) other_ = k; return; }
    at.x = -at.x;
    float best = b.radius * b.radius * 0.5f;
    around(at, b.radius, active, [&](uint32_t, float q) { best = std::min(best, q * b.radius * b.radius * 0.5f); });
    for (int k = 0; k < int(m.parts.size()); ++k) if (k != active && m.parts[size_t(k)].shown) around(at, b.radius, k, [&](uint32_t, float q) { const float d = q * b.radius * b.radius; if (d < best) { best = d; other_ = k; } });
}
int Work::twin(int k) const {
    if (k < 0 || k >= int(m.parts.size())) return -1;
    const Box a = m.box(k);
    const float near_ = length(a.hi - a.lo) * 0.002f;
    if (fabsf(a.lo.x + a.hi.x) < near_) return -1;
    for (int o = 0; o < int(m.parts.size()); ++o) {
        if (o == k || m.parts[size_t(o)].points != m.parts[size_t(k)].points || m.parts[size_t(o)].corners != m.parts[size_t(k)].corners) continue;
        const Box b = m.box(o);
        if (length(V{-a.hi.x, a.lo.y, a.lo.z} - b.lo) < near_ && length(V{-a.lo.x, a.hi.y, a.hi.z} - b.hi) < near_) return o;
    }
    return -1;
}
void Work::save(uint32_t i) {
    if (saved[i] == stroke) return;
    saved[i] = stroke;
    now.id.push_back(i); now.p.push_back(m.p[i]); now.color.push_back(m.color[i]);
}
void Work::moved() {
    stale.resize(m.near_.size(), 0);
    ++round;
    std::vector<uint32_t> again;                // every point whose triangles changed
    std::vector<uint32_t> groups, faces;
    for (uint32_t i : touched) {
        groups.push_back(i / Mesh::GROUP);
        for (uint32_t k = m.first[i]; k < m.first[i + 1]; ++k) {
            const uint32_t t = m.ring[k];
            faces.push_back(t / Mesh::GROUP);
            for (int c = 0; c < 3; ++c) { const uint32_t q = m.tri[size_t(t) * 3 + size_t(c)]; if (seen[q] != round) { seen[q] = round; again.push_back(q); } }
        }
    }
    auto once = [](std::vector<uint32_t>& v) { std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end()); };
    once(groups); once(faces);
    for (uint32_t g : groups) m.group_points(g);
    for (uint32_t g : faces) m.group_faces(g);
    const int part = 2048, n = int((again.size() + part - 1) / part);
    auto some = [&](int k) { for (size_t i = size_t(k) * part, z = std::min(again.size(), i + part); i < z; ++i) m.normal(again[i]); };
    if (n > 8) each(n, some); else for (int k = 0; k < n; ++k) some(k);
    for (uint32_t i : again) stale[i / Mesh::GROUP] = 1;
    touched.clear();
}

static float fall(float q) { const float k = 1 - q; return k * k; }             // q: distance squared, 0..1

void Work::side(const Brush& b, V at, int part) {
    // Which way the surface looks here, and where its middle is: from the points that face the same way.
    V way, middle, rough;
    float sum = 0;
    float best = 1e30f;
    around(at, b.radius, part, [&](uint32_t i, float q) { if (q < best) { best = q; rough = m.n[i]; } });
    if (best > 1e29f) return;
    around(at, b.radius * 0.8f, part, [&](uint32_t i, float q) { if (dot(m.n[i], rough) < 0.2f) return; const float w = fall(q); way = way + m.n[i] * w; middle = middle + m.p[i] * w; sum += w; });
    if (sum <= 0) { way = rough; middle = at; } else { way = unit(way); middle = middle * (1 / sum); }
    const float r = b.radius, s = b.strength, sign = b.invert ? -1.0f : 1.0f;
    float patch = 0;                            // the area that belongs to one point here
    if (b.tool == SMOOTH) {
        size_t n = 0;
        around(at, r, part, [&](uint32_t i, float) { for (uint32_t k = m.first[i]; k < m.first[i + 1]; ++k) { const uint32_t* t = &m.tri[size_t(m.ring[k]) * 3]; patch += length(cross(m.p[t[1]] - m.p[t[0]], m.p[t[2]] - m.p[t[0]])) / 6; } ++n; });
        patch /= float(std::max<size_t>(n, 1));
    }
    const V top = middle + way * (sign * r * 0.22f * (0.35f + s));
    const size_t before = moves.size();
    around(at, r, part, [&](uint32_t i, float q) {
        const float loose_ = free_of(m.color[i]);
        if (loose_ <= 0) return;
        const float w = fall(q);
        const V p = m.p[i];
        if (b.tool != SMOOTH && b.tool != PULL && dot(m.n[i], way) < -0.2f) return;        // the far side of something thin
        V by;
        switch (b.tool) {
        case HEAP: { const float d = dot(top - p, way) * sign; if (d <= 0) return; by = way * (sign * std::min(d, r * 0.3f) * w * s * 0.30f); break; }
        case SWELL: by = m.n[i] * (sign * w * s * r * 0.045f); break;
        case PINCH: { const V d = at - p; by = (d - way * dot(d, way)) * (sign * w * s * 0.18f); break; }
        case FLAT: { const float d = dot(middle - p, way); by = way * (d * w * s * 0.40f); break; }
        case PULL: { const float k = 1 - q * q * q; by = b.by * (k * k); break; }
        case CREASE: { const V d = at - p; const float narrow = w * w * w; by = way * (-sign * narrow * s * r * 0.075f) + (d - way * dot(d, way)) * (w * s * 0.10f); break; }
        case SMOOTH: {
            // As a soap film would: by how much the surface bends here, whatever the triangles are like. A plain mean of the
            // neighbours leaves rings where the grid's triangles change size.
            V a;
            float weigh = 0, area = 0;
            for (uint32_t k = m.first[i]; k < m.first[i + 1]; ++k) {
                const uint32_t* t = &m.tri[size_t(m.ring[k]) * 3];
                const int c = t[0] == i ? 0 : t[1] == i ? 1 : 2;
                const V j = m.p[t[(c + 1) % 3]], l = m.p[t[(c + 2) % 3]], u = j - p, v = l - p, o = l - j;
                const float two = length(cross(u, v)) + 1e-12f;
                const float cj = std::min(8.0f, std::max(0.0f, -dot(u, o) / two)), cl = std::min(8.0f, std::max(0.0f, dot(v, o) / two));
                a = a + u * cl + v * cj;
                weigh += cl + cj;
                area += two;
            }
            if (weigh <= 0) return;
            const float step = std::min(1.6f / weigh, 0.085f * patch / (area / 6 + 1e-12f));
            by = a * (step * std::min(1.0f, w * 1.6f) * std::min(1.0f, 0.4f + s));
            break;
        }
        default: return;
        }
        moves.push_back({i, by * loose_});
    });
    if (b.tool != SMOOTH) return;
    // Neighbours agree on how far they go: what is left of the triangles' unevenness goes too.
    if (push.size() != m.p.size()) push.assign(m.p.size(), V{});
    for (size_t k = before; k < moves.size(); ++k) push[moves[k].id] = moves[k].by;
        for (size_t k = before; k < moves.size(); ++k) {
        V a;
        float n = 0;
        const uint32_t i = moves[k].id;
        for (uint32_t q = m.first[i]; q < m.first[i + 1]; ++q) { const uint32_t* t = &m.tri[size_t(m.ring[q]) * 3]; a = a + push[t[0]] + push[t[1]] + push[t[2]]; n += 3; }
        moves[k].by = a * (free_of(m.color[i]) / n);
    }
    for (size_t k = before; k < moves.size(); ++k) push[moves[k].id] = V{};
}

void Work::dab(const Brush& b, V at) {
    if (!open || m.p.empty()) return;
    if (b.tool == PAINT || b.tool == MASK) {
        stale.resize(m.near_.size(), 0);
        for (int o = 0; o <= int(b.mirror); ++o) {
            if (o) at.x = -at.x;
            around(at, b.radius, o ? other_ : active, [&](uint32_t i, float q) {
                const uint32_t c = m.color[i];
                if (b.tool == MASK) {
                    const float k = std::min(1.0f, (1 - q) * 3) * std::min(1.0f, b.strength * 1.5f), a = float(c >> 24), d = ((b.invert ? 0.0f : 255.0f) - a) * k;
                    if (d == 0) return;
                    save(i);
                    m.color[i] = (c & 0xffffff) | uint32_t(std::min(255.0f, std::max(0.0f, a + (d > 0 ? ceilf(d) : floorf(d))))) << 24;
                    stale[i / Mesh::GROUP] = 1;
                    return;
                }
                const float k = std::min(1.0f, (1 - q) * 2.2f) * b.strength * free_of(c);
                if (k <= 0) return;
                save(i);
                uint32_t to = c & 0xff000000;
                for (int h = 0; h < 24; h += 8) {       // the smallest step still goes the right way
                    const float a = float(c >> h & 255), d = (float(b.color >> h & 255) - a) * k;
                    to |= uint32_t(std::min(255.0f, std::max(0.0f, a + (d > 0 ? ceilf(d - 0.02f) : floorf(d + 0.02f))))) << h;
                }
                m.color[i] = to;
                stale[i / Mesh::GROUP] = 1;
            });
        }
        return;
    }
    moves.clear();
    bent = true;
    int times = 1;                              // only neighbours are evened out: on a fine model that takes more rounds
    if (b.tool == SMOOTH) {
        size_t n = 0;
        around(at, b.radius, active, [&](uint32_t, float) { ++n; });
        times = std::max(1, std::min(1 + int(b.strength * 9.9f), int(40000 / std::max<size_t>(n, 1))));
    }
    for (int t = 0; t < times; ++t) {
        moves.clear();
        side(b, at, active);
        if (b.mirror) { Brush o = b; o.by.x = -o.by.x; side(o, {-at.x, at.y, at.z}, other_); }
        for (const Move& o : moves) save(o.id);
        for (const Move& o : moves) { m.p[o.id] = m.p[o.id] + o.by; touched.push_back(o.id); }
        moved();
    }
}
std::vector<uint8_t> Work::near_to(const std::vector<V>& at, float reach, int part) const {
    std::vector<uint8_t> on;
    if (part < 0 || part >= int(m.parts.size())) return on;
    uint32_t p0, p1;
    m.range(part, &p0, &p1);
    on.assign(p1 - p0, 0);
    for (const V& v : at) around(v, reach, part, [&](uint32_t i, float) { on[i - p0] = 1; });
    return on;
}
void Work::join() { if (!done.empty()) done.back().with = true; }
void Work::bend(const std::vector<V>& at, const std::vector<V>& by, float reach, bool mirror) {
    if (!open || at.empty() || active >= int(m.parts.size())) return;
    bent = true;
    uint32_t p0, p1;
    m.range(active, &p0, &p1);
    float gap = 0;
    for (size_t i = 1; i < at.size(); ++i) gap += length(at[i] - at[i - 1]);
    gap = std::max(1e-4f, gap / float(std::max<size_t>(1, at.size() - 1)));
    const float soft = std::max(gap * gap * 2.25f, reach * reach * 0.05f);
    std::vector<V> go(p1 - p0);
    const int part = 1024, n = int((p1 - p0 + part - 1) / part);
    each(n, [&](int k) {
        for (uint32_t i = p0 + uint32_t(k) * part, z = std::min(p1, i + part); i < z; ++i) {
            const float loose = free_of(m.color[i]);
            if (loose <= 0) continue;
            V to[2];
            float part_[2] = {};
            for (int side = 0; side <= int(mirror); ++side) {
                const V v{side ? -m.p[i].x : m.p[i].x, m.p[i].y, m.p[i].z};
                float best = 0, sum = 0;
                V s;
                for (size_t j = 0; j < at.size(); ++j) {
                    const V d = v - at[j];
                    const float q = dot(d, d), w = 1 / ((q + soft) * (q + soft));
                    best += q * w;
                    s = s + by[j] * w;
                    sum += w;
                }
                const float f = 1 - best / (sum * reach * reach);
                if (f <= 0) continue;
                part_[side] = f * f;
                to[side] = s * (1 / sum);
                if (side) to[side].x = -to[side].x;
            }
            const float all = part_[0] + part_[1];
            if (all <= 0) continue;
            go[i - p0] = (to[0] * part_[0] + to[1] * part_[1]) * ((part_[0] * part_[0] + part_[1] * part_[1]) / (all * all) * loose);
        }
    });
    for (uint32_t i = p0; i < p1; ++i) { const V d = go[i - p0]; if (d.x == 0 && d.y == 0 && d.z == 0) continue; save(i); m.p[i] = m.p[i] + d; touched.push_back(i); }
    moved();
}
void Work::fill(uint32_t color) {
    begin();
    uint32_t p0, p1;
    if (m.parts.empty()) { end(); return; }
    m.range(active, &p0, &p1);
    stale.assign(m.near_.size(), 1);
    for (uint32_t i = p0; i < p1; ++i) {
        const uint32_t c = m.color[i];
        const float k = free_of(c);
        uint32_t to = c & 0xff000000;
        for (int h = 0; h < 24; h += 8) to |= uint32_t(float(c >> h & 255) + (float(color >> h & 255) - float(c >> h & 255)) * k + 0.5f) << h;
        if (to != c) { save(i); m.color[i] = to; }
    }
    end();
}
void Work::grade(V a, V b, uint32_t from, uint32_t to, bool clear, bool mirror) {
    const V d = b - a;
    const float l = dot(d, d);
    if (m.parts.empty() || !(l > 1e-12f)) return;
    begin();
    const int pair = mirror ? twin(active) : -1;
    if (pair >= 0) other_ = pair;
    const Box box = m.box(active);
    const bool both = mirror && pair < 0 && box.lo.x < 0 && box.hi.x > 0;
    stale.resize(m.near_.size(), 0);
    for (int side = 0; side < (pair >= 0 ? 2 : 1); ++side) {
        uint32_t p0, p1;
        m.range(side ? other_ : active, &p0, &p1);
        for (uint32_t i = p0; i < p1; ++i) {
            V p = m.p[i];
            if (side || (both && p.x * (a.x + b.x) < 0)) p.x = -p.x;
            float t = std::min(1.0f, std::max(0.0f, dot(p - a, d) / l));
            t = t * t * (3 - 2 * t);
            const uint32_t c = m.color[i];
            const float k = free_of(c) * (clear ? 1 - t : 1);
            uint32_t o = c & 0xff000000;
            for (int h = 0; h < 24; h += 8) { const float was = float(c >> h & 255), f = float(from >> h & 255), want = clear ? f : f + (float(to >> h & 255) - f) * t; o |= uint32_t(was + (want - was) * k + 0.5f) << h; }
            if (o == c) continue;
            save(i);
            m.color[i] = o;
            stale[i / Mesh::GROUP] = 1;
        }
    }
    end();
}
void Work::begin_prints() {
    begin();
    for (int k = 0; k < int(m.parts.size()); ++k) now.prints.push_back({k, m.parts[size_t(k)].prints});
}
void Work::begin_skin(int k) {
    begin();
    if (k >= 0 && k < int(m.parts.size())) now.skins.push_back({k, {m.parts[size_t(k)].shadow, m.parts[size_t(k)].gloss}});
}
void Work::name(int k, const std::string& to) {
    if (k < 0 || k >= int(m.parts.size()) || m.parts[size_t(k)].name == to) return;
    begin();
    now.names.push_back({k, m.parts[size_t(k)].name});
    m.parts[size_t(k)].name = to;
    end();
}
void Work::carry(const Motion& x) {
    size_t i = 0;
    for (const auto& o : now.prints) {
        const Matrix q = (o.first == active ? x : x.flipped()).all();
        for (size_t k = 0; k < o.second.size(); ++k, ++i) m.parts[size_t(o.first)].prints[k] = along[i] ? o.second[k].through(q) : o.second[k];
    }
}
void Work::hold(const Brush& b, V at) {
    held.clear();
    if (!open) return;
    for (int o = 0; o <= int(b.mirror); ++o) {
        if (o) at.x = -at.x;
        around(at, b.radius, o ? other_ : active, [&](uint32_t i, float q) { const float k = free_of(m.color[i]); if (k > 0) { held.push_back({i, fall(q) * k, m.p[i], o == 1}); save(i); } });
    }
}
void Work::drag(V by) {
    if (!open) return;
    bent = true;
    for (const Held& h : held) m.p[h.id] = h.from;
    for (const Held& h : held) { m.p[h.id] = m.p[h.id] + V{h.other ? -by.x : by.x, by.y, by.z} * h.w; touched.push_back(h.id); }
    moved();
}
bool Work::covered() const {
    if (active >= int(m.parts.size())) return false;
    uint32_t p0, p1;
    m.range(active, &p0, &p1);
    for (uint32_t i = p0; i < p1; ++i) if (m.color[i] >> 24) return true;
    return false;
}
bool Work::middle(V* at) const {
    if (active < 0 || active >= int(m.parts.size())) return false;
    uint32_t p0, p1;
    m.range(active, &p0, &p1);
    V joint;
    float seam = 0;
    Box b;
    for (uint32_t i = p0; i < p1; ++i) {
        const float k = free_of(m.color[i]);
        if (k <= 0) continue;
        b.add(m.p[i]);
        float low = k, high = k;
        for (uint32_t r = m.first[i]; r < m.first[i + 1]; ++r) for (int c = 0; c < 3; ++c) { const float o = free_of(m.color[m.tri[size_t(m.ring[r]) * 3 + size_t(c)]]); low = std::min(low, o); high = std::max(high, o); }
        joint = joint + m.p[i] * (high - low);
        seam += high - low;
    }
    if (b.hi.x < b.lo.x) return false;
    *at = seam > 0.5f ? joint * (1 / seam) : (b.lo + b.hi) * 0.5f;
    return true;
}
bool Work::pose(V* at, bool mirror) {
    V o;
    const bool any = middle(&o);
    if (at) *at = o;
    const int pair = mirror && any ? twin(active) : -1;
    begin();
    held.clear();
    if (!any) return false;
    if (pair >= 0) other_ = pair;
    rigid = true;
    for (int side = 0; side < 2; ++side) {
        if (side && other_ == active) break;
        uint32_t p0, p1;
        m.range(side ? other_ : active, &p0, &p1);
        for (uint32_t i = p0; i < p1; ++i) {
            const float k = free_of(m.color[i]);
            if (k < 1) rigid = false;
            if (k <= 0) continue;
            held.push_back({i, k, m.p[i], side == 1});
            save(i);
        }
    }
    along.clear();
    for (int side = 0; side < (other_ == active ? 1 : 2); ++side) {
        const int k = side ? other_ : active;
        const std::vector<Print>& all = m.parts[size_t(k)].prints;
        if (all.empty()) continue;
        now.prints.push_back({k, all});
        for (const Print& p : all) {
            Hit h;
            float loose_ = 1;
            if (!rigid && m.hit(p.eye, unit(p.way(0.5f, 0.5f)), &h, k)) { float best = 1e30f; const float r = m.edge(k) * 3; around(h.at, r, k, [&](uint32_t i, float q) { if (q < best) { best = q; loose_ = free_of(m.color[i]); } }); }
            along.push_back(loose_ > 0.5f);
        }
    }
    return true;
}
std::vector<uint8_t> Work::last(int part) const {
    std::vector<uint8_t> on;
    if (done.empty() || done.back().whole || part < 0 || part >= int(m.parts.size())) return on;
    uint32_t p0, p1;
    m.range(part, &p0, &p1);
    for (uint32_t i : done.back().id) if (i >= p0 && i < p1) { if (on.empty()) on.assign(p1 - p0, 0); on[i - p0] = 1; }
    return on;
}
void Work::pose(const Motion& x) {
    if (!open) return;
    const Motion o = x.flipped();
    last_ = x;
    bent = true;
    for (const Held& h : held) { m.p[h.id] = (h.other ? o : x)(h.from, h.w); touched.push_back(h.id); }
    carry(x);
    moved();
}
void Work::cover(int how) {
    begin();
    if (m.parts.empty()) { end(); return; }
    uint32_t p0, p1;
    m.range(active, &p0, &p1);
    stale.assign(m.near_.size(), 1);
    auto put = [&](uint32_t i, float a) { const uint32_t c = (m.color[i] & 0xffffff) | uint32_t(std::min(255.0f, std::max(0.0f, a + 0.5f))) << 24; if (c != m.color[i]) { save(i); m.color[i] = c; } };
    if (how == SOFTEN) {
        std::vector<float> a(p1 - p0), b(p1 - p0);
        for (uint32_t i = p0; i < p1; ++i) a[i - p0] = float(m.color[i] >> 24);
        for (int turn = 0; turn < 6; ++turn) {
            for (uint32_t i = p0; i < p1; ++i) { float s = 0, n = 0; for (uint32_t r = m.first[i]; r < m.first[i + 1]; ++r) for (int c = 0; c < 3; ++c) { s += a[m.tri[size_t(m.ring[r]) * 3 + size_t(c)] - p0]; ++n; } b[i - p0] = n > 0 ? s / n : a[i - p0]; }
            a.swap(b);
        }
        for (uint32_t i = p0; i < p1; ++i) put(i, a[i - p0]);
    } else for (uint32_t i = p0; i < p1; ++i) {
        const float a = float(m.color[i] >> 24);
        put(i, how == INVERT ? 255 - a : how == CLEAR ? 0 : (a - 127.5f) * 1.8f + 127.5f);
    }
    end();
}
void Work::show(int k, bool on) { if (k >= 0 && k < int(m.parts.size())) { m.parts[size_t(k)].shown = on; ++count; } }
void Work::splice(int at, int put, std::vector<Piece>&& in, int then, bool with) {
    end();
    Step s;
    s.whole = true;
    s.with = with;
    s.at = at;
    s.put = int(in.size());
    s.active = active;
    s.keys = m.keys; s.key = m.key;
    for (int k = at; k < at + put; ++k) { s.old.push_back(m.piece(k)); s.old.back().poses.clear(); }
    m.splice(at, put, in);
    ++laid;
    active = std::max(0, std::min(then, int(m.parts.size()) - 1));
    done.push_back(std::move(s));
    undone.clear();
    saved.clear();
    all_stale = true;
    ++count;
    trim();
}

void Work::end() {
    if (!open) return;
    open = false;
    held.clear();
    auto same = [&](const std::pair<int, std::vector<Print>>& o) {
        const std::vector<Print>& n = m.parts[size_t(o.first)].prints;
        if (n.size() != o.second.size()) return false;
        for (size_t i = 0; i < n.size(); ++i) if (n[i].of != o.second[i].of || n[i].pair != o.second[i].pair || memcmp(n[i].m, o.second[i].m, sizeof n[i].m)) return false;
        return true;
    };
    now.prints.erase(std::remove_if(now.prints.begin(), now.prints.end(), same), now.prints.end());
    now.skins.erase(std::remove_if(now.skins.begin(), now.skins.end(), [&](const auto& o) { const Part& p = m.parts[size_t(o.first)]; return o.second.first == p.shadow && o.second.second == p.gloss; }), now.skins.end());
    if (now.id.empty() && now.prints.empty() && now.names.empty() && now.skins.empty() && !now.keyed) return;
    if (bent) for (int side = 0; side < 2; ++side) {
        const int k = side ? other_ : active;
        if ((side && other_ == active) || k >= int(m.parts.size()) || m.parts[size_t(k)].nodes.empty()) continue;
        std::vector<Node>& n = m.parts[size_t(k)].nodes;
        now.nodes.push_back({k, n});
        if (!rigid) { n.clear(); continue; }
        const Motion x = side ? last_.flipped() : last_;
        const float grow = cbrtf(fabsf(x.grow.x * x.grow.y * x.grow.z));
        for (Node& o : n) { const V to = x(o.at, 1); if (length(o.up) > 0.5f) o.up = unit(x(o.at + o.up * 0.01f, 1) - to); o.at = to; o.r *= grow; }
    }
    for (auto& o : now.prints) for (Print& q : o.second) if (q.face) q.of.reset();
    done.push_back(std::move(now));
    now = Step();
    undone.clear();
    ++count;
    trim();
}
void Work::trim() {
    size_t sum = 0;
    for (size_t i = done.size(); i--;) { sum += done[i].bytes(); if (sum > size_t(400) << 20 || done.size() - i > 120) { done.erase(done.begin(), done.begin() + ptrdiff_t(i) + (i + 1 < done.size() ? 1 : 0)); break; } }
}
void Work::replace(Mesh&& other) {
    std::vector<Piece> in;
    for (int k = 0; k < int(other.parts.size()); ++k) in.push_back(other.piece(k));
    end();
    std::vector<Key> was;
    was.swap(m.keys);
    const int old = m.key;
    m.key = -1;
    splice(0, int(m.parts.size()), std::move(in), 0);
    done.back().keys.swap(was);
    done.back().key = old;
    m.keys = std::move(other.keys);
    m.key = other.key;
}
void Work::start(Mesh&& other) {
    open = false;
    done.clear(); undone.clear(); held.clear(); saved.clear();
    m = std::move(other);
    active = 0;
    all_stale = true;
    ++count;
    ++laid;
}
void Work::swap(Step& s) {
    if (s.whole) {
        std::vector<Piece> was;
        std::vector<Key> keys;
        keys.swap(m.keys);
        std::swap(s.key, m.key);
        for (int k = s.at; k < s.at + s.put; ++k) was.push_back(m.piece(k));
        m.splice(s.at, s.put, s.old);
        s.put = int(s.old.size());
        s.old.swap(was);
        m.keys.swap(s.keys);
        s.keys.swap(keys);
        ++laid;
        std::swap(s.active, active);
        saved.clear();
        all_stale = true;
        return;
    }
    if (s.keyed) { m.keys.swap(s.keys); std::swap(m.key, s.key); }
    if (seen.size() != m.p.size()) { seen.assign(m.p.size(), 0); saved.assign(m.p.size(), 0); stroke = round = 0; }
    for (size_t k = 0; k < s.id.size(); ++k) { std::swap(m.p[s.id[k]], s.p[k]); std::swap(m.color[s.id[k]], s.color[k]); touched.push_back(s.id[k]); }
    for (auto& n : s.nodes) if (n.first < int(m.parts.size())) m.parts[size_t(n.first)].nodes.swap(n.second);
    for (auto& n : s.prints) if (n.first < int(m.parts.size())) {
        m.parts[size_t(n.first)].prints.swap(n.second);
        for (Print& q : m.parts[size_t(n.first)].prints) if (q.face && !q.of) q.of = drawn(*q.face);
        for (Print& q : n.second) if (q.face) q.of.reset();
    }
    for (auto& n : s.skins) if (n.first < int(m.parts.size())) { std::swap(m.parts[size_t(n.first)].shadow, n.second.first); std::swap(m.parts[size_t(n.first)].gloss, n.second.second); }
    for (auto& n : s.names) if (n.first < int(m.parts.size())) m.parts[size_t(n.first)].name.swap(n.second);
    moved();
}
bool Work::undo() {
    end();
    if (done.empty()) return false;
    for (bool more = true; more && !done.empty();) {
        more = done.back().with;
        swap(done.back());
        undone.push_back(std::move(done.back()));
        done.pop_back();
    }
    ++count;
    return true;
}
bool Work::redo() {
    end();
    if (undone.empty()) return false;
    do {
        swap(undone.back());
        done.push_back(std::move(undone.back()));
        undone.pop_back();
    } while (!undone.empty() && undone.back().with);
    ++count;
    return true;
}
}  // namespace clay
