#pragma once
// The arithmetic of dragging a frame: which part is under the mouse and where the sides go.
#include <math.h>
#include <algorithm>

namespace frame {
struct Rect { double left, top, right, bottom; };
struct Spot { double x, y; };
enum { INSIDE = 8 };                            // 0..7: corners and sides, clockwise from the top left
enum { SAME_SHAPE = 1, FROM_MIDDLE = 2 };
constexpr double LARGEST = 20000;

inline int side_x(int part) { return part == 0 || part == 6 || part == 7 ? -1 : part >= 2 && part <= 4 ? 1 : 0; }
inline int side_y(int part) { return part <= 2 ? -1 : part >= 4 && part <= 6 ? 1 : 0; }
inline Spot handle(const Rect& r, int part) {
    const int x = side_x(part), y = side_y(part);
    return {x < 0 ? r.left : x > 0 ? r.right : (r.left + r.right) / 2, y < 0 ? r.top : y > 0 ? r.bottom : (r.top + r.bottom) / 2};
}
inline int hit(const Rect& r, double x, double y, double reach) {
    int best = -1;
    double d = reach;
    for (int i = 0; i < 8; ++i) { const Spot s = handle(r, i); const double e = std::max(fabs(s.x - x), fabs(s.y - y)); if (e < d) { d = e; best = i; } }
    if (best >= 0) return best;
    const bool in_x = x > r.left && x < r.right, in_y = y > r.top && y < r.bottom;
    if (in_x && fabs(y - r.top) < reach) return 1;
    if (in_x && fabs(y - r.bottom) < reach) return 5;
    if (in_y && fabs(x - r.right) < reach) return 3;
    if (in_y && fabs(x - r.left) < reach) return 7;
    return in_x && in_y ? int(INSIDE) : -1;
}

// The frame `was` after pulling `part` by dx, dy. Sides close to those of `snap` go there. Whole pixels, at least one.
inline Rect drag(const Rect& was, int part, double dx, double dy, int how, const Rect& snap, double reach) {
    const double w0 = was.right - was.left, h0 = was.bottom - was.top;
    auto near_to = [reach](double v, double a, double b) { return fabs(v - a) < reach ? a : fabs(v - b) < reach ? b : v; };
    if (part == INSIDE) {
        double x = round(was.left + dx), y = round(was.top + dy);
        if (fabs(x - snap.left) < reach) x = snap.left; else if (fabs(x + w0 - snap.right) < reach) x = snap.right - w0;
        if (fabs(y - snap.top) < reach) y = snap.top; else if (fabs(y + h0 - snap.bottom) < reach) y = snap.bottom - h0;
        return {x, y, x + w0, y + h0};
    }
    const int sx = side_x(part), sy = side_y(part);
    const bool middle = how & FROM_MIDDLE, shape = how & SAME_SHAPE;
    double w = w0, h = h0;
    if (sx) { const double edge = near_to((sx < 0 ? was.left : was.right) + dx, snap.left, snap.right); w = w0 + sx * (edge - (sx < 0 ? was.left : was.right)) * (middle ? 2 : 1); }
    if (sy) { const double edge = near_to((sy < 0 ? was.top : was.bottom) + dy, snap.top, snap.bottom); h = h0 + sy * (edge - (sy < 0 ? was.top : was.bottom)) * (middle ? 2 : 1); }
    if (shape) {
        double k = !sx ? h / h0 : !sy ? w / w0 : std::max(w / w0, h / h0);
        k = std::min(std::max(k, std::max(1 / w0, 1 / h0)), std::max(1.0, std::min(LARGEST / w0, LARGEST / h0)));
        w = w0 * k;
        h = h0 * k;
    }
    w = std::min(std::max(round(w), 1.0), std::max(LARGEST, w0));
    h = std::min(std::max(round(h), 1.0), std::max(LARGEST, h0));
    // What stays: the opposite side, or the middle.
    Rect r;
    r.left = middle || !sx ? round((was.left + was.right - w) / 2) : sx < 0 ? was.right - w : was.left;
    r.top = middle || !sy ? round((was.top + was.bottom - h) / 2) : sy < 0 ? was.bottom - h : was.top;
    r.right = r.left + w;
    r.bottom = r.top + h;
    return r;
}
}  // namespace frame
