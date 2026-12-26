#pragma once
// Turning the free transform's frame while the picture stays where it is.
// Corners go top left, top right, bottom right, bottom left.
#include <math.h>
#include <algorithm>
#include <vector>

namespace box {
struct P { double x, y; };
inline P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
inline P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
inline P operator*(P a, double k) { return {a.x * k, a.y * k}; }
inline double dot(P a, P b) { return a.x * b.x + a.y * b.y; }
inline double cross(P a, P b) { return a.x * b.y - a.y * b.x; }
inline P turned(P a, double t) { const double c = cos(t), s = sin(t); return {a.x * c - a.y * s, a.x * s + a.y * c}; }

inline bool parallelogram(const P* q) {
    const P e = q[0] + q[2] - q[1] - q[3], a = q[1] - q[0], b = q[3] - q[0];
    const double size = sqrt(dot(a, a)) + sqrt(dot(b, b));
    return fabs(e.x) + fabs(e.y) < size * 1e-4 + 1e-3 && fabs(cross(a, b)) > 1e-6;
}
// Where p of parallelogram a lies in parallelogram b.
inline P carry(const P* a, const P* b, P p) {
    const P u = a[1] - a[0], v = a[3] - a[0], d = p - a[0];
    const double k = cross(u, v), s = cross(d, v) / k, t = cross(u, d) / k;
    return b[0] + (b[1] - b[0]) * s + (b[3] - b[0]) * t;
}
// from: the piece of the picture inside the frame; to: where the frame is now. Both are replaced by
// a frame turned by `by` that just holds all the points of `hull` (picture pixels), nothing moves.
inline bool turn(P* from, P* to, const std::vector<P>& hull, double by) {
    if (!parallelogram(from) || !parallelogram(to) || hull.size() < 3) return false;
    const P top = to[1] - to[0];
    const double length = sqrt(dot(top, top));
    if (length < 1e-6) return false;
    const P u = turned(top * (1 / length), by);
    P v = {-u.y, u.x};
    if (cross(top, to[3] - to[0]) < 0) v = v * -1;
    double a0 = 1e300, a1 = -1e300, b0 = 1e300, b1 = -1e300;
    for (P h : hull) {
        const P p = carry(from, to, h);
        a0 = fmin(a0, dot(p, u)); a1 = fmax(a1, dot(p, u));
        b0 = fmin(b0, dot(p, v)); b1 = fmax(b1, dot(p, v));
    }
    if (a1 - a0 < 1 || b1 - b0 < 1) return false;
    const P now[4] = {u * a0 + v * b0, u * a1 + v * b0, u * a1 + v * b1, u * a0 + v * b1};
    P back[4];
    for (int i = 0; i < 4; ++i) back[i] = carry(to, from, now[i]);
    for (int i = 0; i < 4; ++i) { from[i] = back[i]; to[i] = now[i]; }
    return true;
}
// The outline of all points, without the ones inside.
inline std::vector<P> hull(std::vector<P> p) {
    if (p.size() < 3) return p;
    std::vector<P> h(p.size() * 2);
    size_t k = 0;
    auto less = [](const P& a, const P& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); };
    std::sort(p.begin(), p.end(), less);
    for (size_t i = 0; i < p.size(); ++i) { while (k >= 2 && cross(h[k - 1] - h[k - 2], p[i] - h[k - 2]) <= 0) --k; h[k++] = p[i]; }
    for (size_t i = p.size() - 1, low = k + 1; i-- > 0;) { while (k >= low && cross(h[k - 1] - h[k - 2], p[i] - h[k - 2]) <= 0) --k; h[k++] = p[i]; }
    h.resize(k > 1 ? k - 1 : k);
    return h;
}
}  // namespace box
