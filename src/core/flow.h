#pragma once
// Lines drawn on the picture, and the direction they give to every place of it: for the path blur.
// One thread draws while others may read; a half-made change is drawn again right after.
#include <math.h>
#include <stddef.h>
#include <algorithm>
#include <atomic>
#include <vector>

namespace flow {
struct Vec { float x, y; };
class Flow {
public:
    std::vector<std::vector<Vec>> lines;            // only the drawing thread looks at these

    void start(int width, int height) {
        w = float(width); h = float(height);
        step = std::max(8.0f, std::max(w, h) / 256);
        nx = int(w / step) + 2; ny = int(h / step) + 2;
        const size_t n = size_t(nx) * size_t(ny);
        way.assign(n, {0, 0}); near_.assign(n, 1e30f); sum.assign(n, {0, 0, 0, 1e30f});
        lines.clear();
        given = false;
    }
    bool any() const { return given; }              // from any thread
    void begin(float x, float y) { lines.push_back({{x, y}}); before = sum; }
    void again() { lines.back().resize(1); sum = before; }      // the last line begins again from its first point
    // One more point of the last line; false: too close to the one before.
    bool add(float x, float y) {
        if (!put({x, y})) return false;
        blend();
        return true;
    }
    void end() { if (lines.back().size() < 2) lines.pop_back(); }       // the last line is done
    bool undo() {
        if (lines.empty()) return false;
        std::vector<std::vector<Vec>> keep(lines.begin(), lines.end() - 1);
        start(int(w), int(h));
        for (const auto& l : keep) { lines.push_back({l[0]}); for (size_t i = 1; i < l.size(); ++i) put(l[i]); }
        blend();
        return true;
    }
    void clear() { start(int(w), int(h)); }
    // The direction at a place, as long as 1 where the lines agree; d: how far away the nearest line is.
    Vec at(float x, float y, float* d) const {
        const float fx = std::min(std::max(x / step, 0.0f), float(nx) - 1.001f), fy = std::min(std::max(y / step, 0.0f), float(ny) - 1.001f);
        const int ix = int(fx), iy = int(fy);
        const float u = fx - float(ix), v = fy - float(iy), k[4] = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
        const size_t i = size_t(iy) * size_t(nx) + size_t(ix), n[4] = {i, i + 1, i + size_t(nx), i + size_t(nx) + 1};
        Vec r = {0, 0};
        if (d) *d = 0;
        for (int c = 0; c < 4; ++c) { r.x += way[n[c]].x * k[c]; r.y += way[n[c]].y * k[c]; if (d) *d += near_[n[c]] * k[c]; }
        return r;
    }
private:
    struct Sum { float x, y, k, d2; };      // d2: to the nearest line, squared
    float w = 0, h = 0, step = 8;
    int nx = 0, ny = 0;
    std::atomic<bool> given{false};
    std::vector<Vec> way;
    std::vector<float> near_;
    std::vector<Sum> sum, before;           // before: without the last line
    // Every piece of every line counts, near ones much more: no seams between them.
    bool put(Vec to) {
        std::vector<Vec>& l = lines.back();
        const Vec a = l.back();
        const float len = hypotf(to.x - a.x, to.y - a.y);
        if (len < step / 2) return false;
        l.push_back(to);
        const float dx = (to.x - a.x) / len, dy = (to.y - a.y) / len, soft = 4 * step * step;
        for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x) {
            const float px = float(x) * step - a.x, py = float(y) * step - a.y, t = px * dx + py * dy, side = px * dy - py * dx, q = side * side + soft;
            const float in = std::min(std::max(t, 0.0f), len) - t, d2 = side * side + in * in;
            // The sum of 1 / distance cubed along the piece, exactly: long and short pieces count alike.
            const float k = ((len - t) / sqrtf(q + (len - t) * (len - t)) + t / sqrtf(q + t * t)) / q;
            Sum& s = sum[size_t(y) * size_t(nx) + size_t(x)];
            s.x += dx * k; s.y += dy * k; s.k += k; s.d2 = std::min(s.d2, d2);
        }
        return true;
    }
    void blend() {
        given = !lines.empty();
        for (size_t i = 0; i < way.size(); ++i) {
            const Sum& s = sum[i];
            const float n = s.k > 0 ? hypotf(s.x, s.y) : 0, m = std::max(n, 0.3f * s.k);     // against each other: weaker, down to nothing
            way[i] = n > 0 ? Vec{s.x / m, s.y / m} : Vec{0, 0};
            near_[i] = sqrtf(s.d2);
        }
    }
};
}  // namespace flow
