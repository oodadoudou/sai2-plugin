#include "clay.h"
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

void Mesh::settle() {
    // Along a curve that visits near places one after another.
    Box b;
    for (V v : p) b.add(v);
    const float side = std::max({b.hi.x - b.lo.x, b.hi.y - b.lo.y, b.hi.z - b.lo.z, 1e-9f}), k = 1023 / side;
    auto spread = [](uint32_t v) { v = (v | v << 16) & 0x030000ff; v = (v | v << 8) & 0x0300f00f; v = (v | v << 4) & 0x030c30c3; return (v | v << 2) & 0x09249249; };
    const size_t N = p.size();
    std::vector<uint64_t> order(N);
    std::vector<uint8_t> used(N, 0);
    for (uint32_t i : tri) used[i] = 1;
    for (size_t i = 0; i < N; ++i) {        // points no triangle needs go to the end, and away
        const V q = (p[i] - b.lo) * k;
        order[i] = (used[i] ? uint64_t(spread(uint32_t(q.x)) | spread(uint32_t(q.y)) << 1 | spread(uint32_t(q.z)) << 2) : uint64_t(0xffffffff)) << 32 | i;
    }
    std::sort(order.begin(), order.end());
    while (!order.empty() && order.back() >> 32 == 0xffffffff && !used[uint32_t(order.back())]) order.pop_back();
    std::vector<uint32_t> to(N, 0);
    std::vector<V> np(order.size());
    std::vector<uint32_t> nc(order.size());
    for (size_t i = 0; i < order.size(); ++i) { const uint32_t o = uint32_t(order[i]); to[o] = uint32_t(i); np[i] = p[o]; nc[i] = o < color.size() ? color[o] : BARE; }
    p.swap(np); color.swap(nc);
    const size_t T = tri.size() / 3;
    std::vector<uint64_t> faces(T);
    for (size_t t = 0; t < T; ++t) { uint32_t* q = &tri[t * 3]; for (int i = 0; i < 3; ++i) q[i] = to[q[i]]; faces[t] = uint64_t(std::min({q[0], q[1], q[2]})) << 32 | t; }
    std::sort(faces.begin(), faces.end());
    std::vector<uint32_t> nt(tri.size());
    for (size_t t = 0; t < T; ++t) memcpy(&nt[t * 3], &tri[size_t(uint32_t(faces[t])) * 3], 12);
    tri.swap(nt);
    index();
}

bool Mesh::hit(V from, V way, Hit* out) const {
    float best = 1e30f;
    size_t which = 0;
    const V inv{1 / (fabsf(way.x) < 1e-12f ? 1e-12f : way.x), 1 / (fabsf(way.y) < 1e-12f ? 1e-12f : way.y), 1 / (fabsf(way.z) < 1e-12f ? 1e-12f : way.z)};
    float bu = 0, bv = 0;
    for (size_t g = 0; g < face.size(); ++g) {
        const Box& b = face[g];
        const float x0 = (b.lo.x - from.x) * inv.x, x1 = (b.hi.x - from.x) * inv.x, y0 = (b.lo.y - from.y) * inv.y, y1 = (b.hi.y - from.y) * inv.y, z0 = (b.lo.z - from.z) * inv.z, z1 = (b.hi.z - from.z) * inv.z;
        const float in = std::max({std::min(x0, x1), std::min(y0, y1), std::min(z0, z1)}), exit = std::min({std::max(x0, x1), std::max(y0, y1), std::max(z0, z1)});
        if (exit < std::max(in, 0.0f) || in > best) continue;
        for (size_t t = g * GROUP, z = std::min(tri.size() / 3, t + GROUP); t < z; ++t) {
            const V a = p[tri[t * 3]], e = p[tri[t * 3 + 1]] - a, f = p[tri[t * 3 + 2]] - a, q = cross(way, f);
            const float det = dot(e, q);
            if (det <= 1e-20f) continue;            // edge-on, or its back
            const V s = from - a, r = cross(s, e);
            const float u = dot(s, q), v = dot(way, r);
            if (u < 0 || v < 0 || u + v > det) continue;
            const float d = dot(f, r) / det;
            if (d > 0 && d < best) { best = d; which = t; bu = u / det; bv = v / det; }
        }
    }
    if (best > 1e29f) return false;
    const uint32_t* t = &tri[which * 3];
    out->t = best;
    out->at = from + way * best;
    out->normal = unit(n[t[0]] * (1 - bu - bv) + n[t[1]] * bu + n[t[2]] * bv);
    out->color = color[bu + bv < 0.5f ? t[0] : bu > bv ? t[1] : t[2]];
    return true;
}

// ---- working on it
template <class F> void Work::around(V at, float r, F f) const {
    for (size_t g = 0; g < m.near_.size(); ++g) {
        const Box& b = m.near_[g];
        const float x = std::max({b.lo.x - at.x, 0.0f, at.x - b.hi.x}), y = std::max({b.lo.y - at.y, 0.0f, at.y - b.hi.y}), z = std::max({b.lo.z - at.z, 0.0f, at.z - b.hi.z});
        if (x * x + y * y + z * z >= r * r) continue;
        for (size_t i = g * Mesh::GROUP, e = std::min(m.p.size(), i + Mesh::GROUP); i < e; ++i) {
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
    if (saved.size() != m.p.size()) { saved.assign(m.p.size(), 0); seen.assign(m.p.size(), 0); stroke = round = 0; }
    ++stroke;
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

void Work::side(const Brush& b, V at) {
    // Which way the surface looks here, and where its middle is: from the points that face the same way.
    V way, middle, rough;
    float sum = 0;
    float best = 1e30f;
    around(at, b.radius, [&](uint32_t i, float q) { if (q < best) { best = q; rough = m.n[i]; } });
    if (best > 1e29f) return;
    around(at, b.radius * 0.8f, [&](uint32_t i, float q) { if (dot(m.n[i], rough) < 0.2f) return; const float w = fall(q); way = way + m.n[i] * w; middle = middle + m.p[i] * w; sum += w; });
    if (sum <= 0) { way = rough; middle = at; } else { way = unit(way); middle = middle * (1 / sum); }
    const float r = b.radius, s = b.strength, sign = b.invert ? -1.0f : 1.0f;
    float patch = 0;                            // the area that belongs to one point here
    if (b.tool == SMOOTH) {
        size_t n = 0;
        around(at, r, [&](uint32_t i, float) { for (uint32_t k = m.first[i]; k < m.first[i + 1]; ++k) { const uint32_t* t = &m.tri[size_t(m.ring[k]) * 3]; patch += length(cross(m.p[t[1]] - m.p[t[0]], m.p[t[2]] - m.p[t[0]])) / 6; } ++n; });
        patch /= float(std::max<size_t>(n, 1));
    }
    const V top = middle + way * (sign * r * 0.22f * (0.35f + s));
    const size_t before = moves.size();
    around(at, r, [&](uint32_t i, float q) {
        const float w = fall(q);
        const V p = m.p[i];
        if (b.tool != SMOOTH && b.tool != PAINT && dot(m.n[i], way) < -0.2f) return;        // the far side of something thin
        V by;
        switch (b.tool) {
        case HEAP: { const float d = dot(top - p, way) * sign; if (d <= 0) return; by = way * (sign * std::min(d, r * 0.3f) * w * s * 0.30f); break; }
        case SWELL: by = m.n[i] * (sign * w * s * r * 0.045f); break;
        case PINCH: { const V d = at - p; by = (d - way * dot(d, way)) * (sign * w * s * 0.18f); break; }
        case FLAT: { const float d = dot(middle - p, way); by = way * (d * w * s * 0.40f); break; }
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
        moves.push_back({i, by});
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
        moves[k].by = a * (1 / n);
    }
    for (size_t k = before; k < moves.size(); ++k) push[moves[k].id] = V{};
}

void Work::dab(const Brush& b, V at) {
    if (!open || m.p.empty()) return;
    if (b.tool == PAINT) {
        stale.resize(m.near_.size(), 0);
        for (int o = 0; o <= int(b.mirror); ++o) {
            if (o) at.x = -at.x;
            around(at, b.radius, [&](uint32_t i, float q) {
                const float k = std::min(1.0f, (1 - q) * 2.2f) * b.strength;
                save(i);
                const uint32_t c = m.color[i];
                uint32_t to = 0;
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
    int times = 1;                              // only neighbours are evened out: on a fine model that takes more rounds
    if (b.tool == SMOOTH) {
        size_t n = 0;
        around(at, b.radius, [&](uint32_t, float) { ++n; });
        times = std::max(1, std::min(1 + int(b.strength * 9.9f), int(40000 / std::max<size_t>(n, 1))));
    }
    for (int t = 0; t < times; ++t) {
        moves.clear();
        side(b, at);
        if (b.mirror) side(b, {-at.x, at.y, at.z});
        for (const Move& o : moves) save(o.id);
        for (const Move& o : moves) { m.p[o.id] = m.p[o.id] + o.by; touched.push_back(o.id); }
        moved();
    }
}
void Work::fill(uint32_t color) {
    begin();
    stale.assign(m.near_.size(), 1);
    for (uint32_t i = 0; i < m.p.size(); ++i) if (m.color[i] != color) { save(i); m.color[i] = color; }
    end();
}
void Work::hold(const Brush& b, V at) {
    held.clear();
    if (!open) return;
    for (int o = 0; o <= int(b.mirror); ++o) {
        if (o) at.x = -at.x;
        around(at, b.radius, [&](uint32_t i, float q) { held.push_back({i, fall(q), m.p[i], o == 1}); save(i); });
    }
}
void Work::drag(V by) {
    if (!open) return;
    for (const Held& h : held) m.p[h.id] = h.from;
    for (const Held& h : held) { m.p[h.id] = m.p[h.id] + V{h.other ? -by.x : by.x, by.y, by.z} * h.w; touched.push_back(h.id); }
    moved();
}
void Work::end() {
    if (!open) return;
    open = false;
    held.clear();
    if (now.id.empty()) return;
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
    end();
    Step s;
    s.whole = true;
    s.mesh = std::move(m);
    m = std::move(other);
    done.push_back(std::move(s));
    undone.clear();
    saved.clear();
    all_stale = true;
    ++count;
    trim();
}
void Work::start(Mesh&& other) {
    open = false;
    done.clear(); undone.clear(); held.clear(); saved.clear();
    m = std::move(other);
    all_stale = true;
    ++count;
}
void Work::swap(Step& s) {
    if (s.whole) { std::swap(m, s.mesh); saved.clear(); all_stale = true; return; }
    if (seen.size() != m.p.size()) { seen.assign(m.p.size(), 0); saved.assign(m.p.size(), 0); stroke = round = 0; }
    for (size_t k = 0; k < s.id.size(); ++k) { std::swap(m.p[s.id[k]], s.p[k]); std::swap(m.color[s.id[k]], s.color[k]); touched.push_back(s.id[k]); }
    moved();
}
bool Work::undo() {
    end();
    if (done.empty()) return false;
    swap(done.back());
    undone.push_back(std::move(done.back()));
    done.pop_back();
    ++count;
    return true;
}
bool Work::redo() {
    end();
    if (undone.empty()) return false;
    swap(undone.back());
    done.push_back(std::move(undone.back()));
    undone.pop_back();
    ++count;
    return true;
}
}  // namespace clay
