#include "liquify.h"
#include <math.h>
#include <string.h>
#include <algorithm>

namespace liquify {
using std::max;
using std::min;

void Box::add(const Box& b) {
    if (b.empty()) return;
    if (empty()) { *this = b; return; }
    left = min(left, b.left); top = min(top, b.top); right = max(right, b.right); bottom = max(bottom, b.bottom);
}

void Field::start(int width, int height) {
    w = width; h = height;
    step = 2;
    while (double(w / step) * (h / step) > 6e6) ++step;         // at most 50 MB
    nx = w / step + 2;
    ny = h / step + 2;
    bx = (nx + BLOCK - 1) / BLOCK;
    dirty.assign(size_t(bx) * size_t((ny + BLOCK - 1) / BLOCK), 0);
    node.assign(size_t(nx) * size_t(ny), {0, 0});
    steps.clear();
    fresh = false;
    touched = {};
}

void Field::stroke() { fresh = true; }

void Field::save(int block) {
    auto& kept = steps.back().was[block];
    if (kept) return;
    kept.reset(new Vec[BLOCK * BLOCK]());
    const int x = block % bx * BLOCK, y = block / bx * BLOCK, n = min<int>(BLOCK, nx - x);
    for (int j = 0; j < BLOCK && y + j < ny; ++j) memcpy(&kept[size_t(j * BLOCK)], &node[size_t(y + j) * size_t(nx) + size_t(x)], size_t(n) * sizeof(Vec));
}

Vec Field::at(float x, float y) const {
    x = min(max(x / float(step), 0.0f), float(nx - 1) - 0.001f);
    y = min(max(y / float(step), 0.0f), float(ny - 1) - 0.001f);
    const int i = int(x), j = int(y);
    const float u = x - float(i), v = y - float(j);
    const Vec *a = &node[size_t(j) * size_t(nx) + size_t(i)], *b = a + nx;
    const float k0 = (1 - u) * (1 - v), k1 = u * (1 - v), k2 = (1 - u) * v, k3 = u * v;
    return {a[0].x * k0 + a[1].x * k1 + b[0].x * k2 + b[1].x * k3, a[0].y * k0 + a[1].y * k1 + b[0].y * k2 + b[1].y * k3};
}

bool Field::still(int left, int top, int right, int bottom) const {
    const int x0 = max(0, left / step / BLOCK), y0 = max(0, top / step / BLOCK), x1 = min(nx - 1, right / step + 1) / BLOCK, y1 = min(ny - 1, bottom / step + 1) / BLOCK;
    for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) if (dirty[size_t(y) * size_t(bx) + size_t(x)]) return false;
    return true;
}

Box Field::dab(Mode mode, float cx, float cy, float r, float amount, Vec move) {
    if (!ready() || r < 0.5f || amount <= 0) return {};
    const float far_away = r + float(step);
    const int i0 = max(0, int(ceilf((cx - far_away) / float(step)))), i1 = min(nx - 1, int(floorf((cx + far_away) / float(step))));
    const int j0 = max(0, int(ceilf((cy - far_away) / float(step)))), j1 = min(ny - 1, int(floorf((cy + far_away) / float(step))));
    if (i0 > i1 || j0 > j1) return {};
    if (fresh || steps.empty()) {
        steps.emplace_back();
        if (steps.size() > KEEP) steps.pop_front();
        fresh = false;
    }
    for (int y = j0 / BLOCK; y <= j1 / BLOCK; ++y) for (int x = i0 / BLOCK; x <= i1 / BLOCK; ++x) {
        const bool first = mode == RUB && !steps.back().was[y * bx + x];
        save(y * bx + x);
        dirty[size_t(y) * size_t(bx) + size_t(x)] = 1;
        if (first) for (int j = y * BLOCK; j < min(ny, (y + 1) * BLOCK); ++j) for (int i = x * BLOCK; i < min(nx, (x + 1) * BLOCK); ++i) node[size_t(j) * size_t(nx) + size_t(i)].y = 0;       // y: what this stroke did
    }

    // Each node looks up the old map a little way off. The new values go to the side until all have looked.
    const int n = i1 - i0 + 1;
    scratch.resize(size_t(n) * size_t(j1 - j0 + 1));
    const float turn = mode == CLOCKWISE ? -amount : amount;        // the colour comes from where it turned away from
    int block = -1;             // the one before belongs to
    const Vec* before = nullptr;
    for (int j = j0; j <= j1; ++j) for (int i = i0; i <= i1; ++i) {
        const float x = float(i * step), y = float(j * step), dx = x - cx, dy = y - cy, t = (dx * dx + dy * dy) / (r * r);
        const Vec old = node[size_t(j) * size_t(nx) + size_t(i)];
        Vec& out = scratch[size_t(j - j0) * size_t(n) + size_t(i - i0)];
        out = old;
        if (t >= 1) continue;
        if (mode == RUB) {          // going over it again in one stroke takes no more away
            const float hard = min(max(move.x, 0.0f), 0.98f), d = sqrtf(t), e = min(max((1 - d) / (1 - hard), 0.0f), 1.0f), now = max(old.y, amount * e * e * (3 - 2 * e));
            if (const int b = j / BLOCK * bx + i / BLOCK; b != block) { block = b; before = steps.back().was[b].get(); }
            const float was = before[size_t(j % BLOCK * BLOCK + i % BLOCK)].x;
            out = {1 - (1 - was) * (1 - now), now};
            continue;
        }
        const float k = (1 - t) * (1 - t);
        float ox = 0, oy = 0;
        switch (mode) {
        case PUSH: ox = -move.x * k * amount; oy = -move.y * k * amount; break;
        case BLOAT: ox = -dx * k * amount; oy = -dy * k * amount; break;
        case PINCH: ox = dx * k * amount; oy = dy * k * amount; break;
        case CLOCKWISE: case COUNTER: { const float c = cosf(turn * k), s = sinf(turn * k); ox = dx * c - dy * s - dx; oy = dx * s + dy * c - dy; break; }
        case RESTORE: out = {old.x * (1 - k * amount), old.y * (1 - k * amount)}; continue;
        case SMOOTH: {
            const float d = max(float(step), r * 0.12f);
            const Vec a = at(x - d, y), b = at(x + d, y), c = at(x, y - d), e = at(x, y + d);
            const float q = k * min(1.0f, amount);
            out = {old.x + ((a.x + b.x + c.x + e.x) / 4 - old.x) * q, old.y + ((a.y + b.y + c.y + e.y) / 4 - old.y) * q};
            continue;
        }
        default: continue;
        }
        const Vec there = at(x + ox, y + oy);
        out = {there.x + ox, there.y + oy};
    }
    for (int j = j0; j <= j1; ++j) memcpy(&node[size_t(j) * size_t(nx) + size_t(i0)], &scratch[size_t(j - j0) * size_t(n)], size_t(n) * sizeof(Vec));
    Box area{max(0, (i0 - 1) * step), max(0, (j0 - 1) * step), min(w, (i1 + 1) * step + 1), min(h, (j1 + 1) * step + 1)};
    steps.back().area.add(area);
    touched.add(area);
    return area;
}

Box Field::undo() {
    if (steps.empty()) return {};
    for (auto& s : steps.back().was) {
        const int x = s.first % bx * BLOCK, y = s.first / bx * BLOCK, n = min<int>(BLOCK, nx - x);
        for (int j = 0; j < BLOCK && y + j < ny; ++j) memcpy(&node[size_t(y + j) * size_t(nx) + size_t(x)], &s.second[size_t(j * BLOCK)], size_t(n) * sizeof(Vec));
        bool any = false;
        for (int j = 0; j < BLOCK * BLOCK && !any; ++j) any = s.second[size_t(j)].x != 0 || s.second[size_t(j)].y != 0;
        dirty[size_t(s.first)] = any;
    }
    const Box area = steps.back().area;
    steps.pop_back();
    fresh = true;
    return area;
}

Box Field::clear() {
    const Box area = touched;
    start(w, h);
    return area;
}

size_t Field::memory() const {
    size_t n = node.size() * sizeof(Vec);
    for (auto& s : steps) n += s.was.size() * BLOCK * BLOCK * sizeof(Vec);
    return n;
}

}  // namespace liquify
