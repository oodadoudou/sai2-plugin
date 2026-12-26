#include "area.h"
#include <emmintrin.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include "color_math.h"
#include "flow.h"
#include "liquify.h"

namespace filters {
namespace {
const F4 ZERO = {0, 0, 0, 0};
F4 all(float v) { return F4{v, v, v, v}; }
float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
F4 load(const uint16_t* p, float k) { return _mm_mul_ps(_mm_cvtepi32_ps(_mm_unpacklo_epi16(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(p)), _mm_setzero_si128())), _mm_set1_ps(k)); }
int half(int v) { return v >> 1; }
int half_up(int v) { return (v + 1) >> 1; }
constexpr float PI = 3.14159265f;
}  // namespace

F4 Source::at(int l, int x, int y) const {
    const Level& v = level[l];
    x = std::min(std::max(x, v.left), v.right - 1);
    y = std::min(std::max(y, v.top), v.bottom - 1);
    const int tx = x >> 5, ty = y >> 5;
    if (tx < v.x0 || tx >= v.x1 || ty < v.y0 || ty >= v.y1) return ZERO;
    const size_t i = size_t(ty - v.y0) * size_t(v.x1 - v.x0) + size_t(tx - v.x0);
    if (v.tile[i]) return load(v.tile[i] + ((y & 31) * 32 + (x & 31)) * 4, 1 / full);
    uint16_t p[4];
    memcpy(p, &v.flat[i], 8);
    return load(p, 1 / full);
}

F4 Source::smooth(int l, float x, float y) const {
    x -= 0.5f; y -= 0.5f;
    const float fx = floorf(x), fy = floorf(y), u = x - fx, v = y - fy;
    const int ix = int(fx), iy = int(fy);
    const F4 a = at(l, ix, iy), b = at(l, ix + 1, iy), c = at(l, ix, iy + 1), d = at(l, ix + 1, iy + 1);
    const F4 t = a + (b - a) * all(u), m = c + (d - c) * all(u);
    return t + (m - t) * all(v);
}

F4 Source::sharp(float x, float y) const {
    x -= 0.5f; y -= 0.5f;
    const float fx = floorf(x), fy = floorf(y), u = x - fx, v = y - fy;
    const int ix = int(fx), iy = int(fy);
    if (u == 0 && v == 0) return at(0, ix, iy);
    // Catmull-Rom: crisper than the straight mean, exact on the pixels.
    auto weights = [](float t, float* k) { k[0] = t * (t * (2 - t) - 1) / 2; k[1] = (t * t * (3 * t - 5) + 2) / 2; k[2] = t * (t * (4 - 3 * t) + 1) / 2; k[3] = t * t * (t - 1) / 2; };
    float a[4], b[4];
    weights(u, a); weights(v, b);
    F4 sum = ZERO;
    for (int j = 0; j < 4; ++j) { F4 row = ZERO; for (int i = 0; i < 4; ++i) row += at(0, ix - 1 + i, iy - 1 + j) * all(a[i]); sum += row * all(b[j]); }
    // It can swing a little too far; colours stay within their alpha.
    const float alpha = clamp01(sum[3]);
    for (int c = 0; c < 3; ++c) sum[c] = sum[c] < 0 ? 0 : sum[c] > alpha ? alpha : sum[c];
    sum[3] = alpha;
    return sum;
}

void Source::smaller(int l) {
    const Level& big = level[l - 1];
    Level& v = level[l];
    v.x0 = half(big.x0); v.y0 = half(big.y0); v.x1 = half_up(big.x1); v.y1 = half_up(big.y1);
    v.left = half(big.left); v.top = half(big.top); v.right = std::max(half_up(big.right), v.left + 1); v.bottom = std::max(half_up(big.bottom), v.top + 1);
    const int w = v.x1 - v.x0, bw = big.x1 - big.x0;
    v.tile.assign(size_t(w) * size_t(v.y1 - v.y0), nullptr);
    v.flat.assign(v.tile.size(), 0);
    for (int ty = v.y0; ty < v.y1; ++ty) for (int tx = v.x0; tx < v.x1; ++tx) {
        const uint16_t* from[4];
        uint64_t flat[4];
        bool even = true;
        for (int q = 0; q < 4; ++q) {
            const int bx = tx * 2 + (q & 1), by = ty * 2 + (q >> 1);
            const bool in = bx >= big.x0 && bx < big.x1 && by >= big.y0 && by < big.y1;
            const size_t i = in ? size_t(by - big.y0) * size_t(bw) + size_t(bx - big.x0) : 0;
            from[q] = in ? big.tile[i] : nullptr;
            flat[q] = in ? big.flat[i] : 0;
            even &= !from[q] && flat[q] == flat[0];
        }
        const size_t me = size_t(ty - v.y0) * size_t(w) + size_t(tx - v.x0);
        if (even) { v.flat[me] = flat[0]; continue; }
        std::unique_ptr<uint16_t[]> out(new uint16_t[32 * 32 * 4]);
        for (int q = 0; q < 4; ++q) for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
            uint16_t* o = out.get() + (((q >> 1) * 16 + y) * 32 + (q & 1) * 16 + x) * 4;
            if (!from[q]) { memcpy(o, &flat[q], 8); continue; }
            const uint16_t *a = from[q] + (y * 2 * 32 + x * 2) * 4, *b = a + 32 * 4;
            for (int c = 0; c < 4; ++c) o[c] = uint16_t((a[c] + a[c + 4] + b[c] + b[c + 4] + 2) >> 2);
        }
        // The last row or column may have only half its pixels on the canvas: the empty ones beyond do not count.
        auto mend = [&](int px, int py) {
            const F4 mean = (at(l - 1, px * 2, py * 2) + at(l - 1, px * 2 + 1, py * 2) + at(l - 1, px * 2, py * 2 + 1) + at(l - 1, px * 2 + 1, py * 2 + 1)) * all(0.25f * full);
            for (int c = 0; c < 4; ++c) out[size_t(((py & 31) * 32 + (px & 31)) * 4 + c)] = uint16_t(mean[c] + 0.5f);
        };
        if ((big.right & 1) && (v.right - 1) >> 5 == tx) for (int y = 0; y < 32; ++y) mend(v.right - 1, ty * 32 + y);
        if ((big.bottom & 1) && (v.bottom - 1) >> 5 == ty) for (int x = 0; x < 32; ++x) mend(tx * 32 + x, v.bottom - 1);
        v.tile[me] = out.get();
        v.own.push_back(std::move(out));
    }
}

namespace {

// Everything below works in full-size canvas pixels where a slider speaks of pixels.
float scale_of(int l) { return float(1 << l); }
int level_for(float width, int least) {         // the coarsest copy whose pixels are no wider than this
    int l = least;
    while (l + 1 < Source::LEVELS && float(2 << l) <= width) ++l;
    return l;
}
F4 pick(const Source& s, int l, float x, float y) { const float k = 1 / scale_of(l); return s.smooth(l, x * k, y * k); }

F4 tidy(F4 p) {                                 // a colour may never be stronger than its alpha
    p[3] = clamp01(p[3]);
    for (int c = 0; c < 3; ++c) p[c] = p[c] < 0 ? 0 : p[c] > p[3] ? p[3] : p[c];
    return p;
}
float light(const F4& p) { return p[3] > 0 ? (p[2] * 0.299f + p[1] * 0.587f + p[0] * 0.114f) / p[3] : 0; }
F4 paint(int rgb) { return F4{(rgb & 255) / 255.0f, (rgb >> 8 & 255) / 255.0f, (rgb >> 16 & 255) / 255.0f, 1}; }
F4 with_color(const F4& p, float r, float g, float b) { return F4{b * p[3], g * p[3], r * p[3], p[3]}; }

template <class F> void each(int l, int x, int y, F4* out, F f) {      // f gets the pixel's middle on the full-size canvas
    const float k = scale_of(l);
    for (int j = 0; j < TILE; ++j) for (int i = 0; i < TILE; ++i) out[j * TILE + i] = tidy(f((float(x + i) + 0.5f) * k, (float(y + j) + 0.5f) * k, i, j));
}
// Pixels of one level laid out in one piece, for filters that read hundreds of them for each one they write.
struct Patch {
    int l = -1, x0, y0, w, h;
    std::vector<F4> px;
    void take(const Source& s, int level, int left, int top, int right, int bottom) {
        l = level; x0 = left; y0 = top; w = right - left; h = bottom - top;
        px.resize(size_t(w) * size_t(h));
        const Level& v = s.level[l];
        const float k = 1 / s.full;
        for (int y = 0; y < h; ++y) {
            const int sy = std::min(std::max(y0 + y, v.top), v.bottom - 1), ty = sy >> 5;
            F4* o = &px[size_t(y) * size_t(w)];
            if (sy != y0 + y && y) { memcpy(o, o - w, size_t(w) * sizeof(F4)); if (sy != v.top || y0 + y <= v.top) continue; }
            for (int x = 0; x < w;) {
                const int sx = x0 + x, tx = sx >> 5;
                if (sx < v.left || sx >= v.right || tx < v.x0 || tx >= v.x1 || ty < v.y0 || ty >= v.y1) { o[x++] = s.at(l, sx, sy); continue; }
                const int n = std::min(std::min(w - x, (tx + 1) * 32 - sx), v.right - sx);
                const size_t i = size_t(ty - v.y0) * size_t(v.x1 - v.x0) + size_t(tx - v.x0);
                if (const uint16_t* t = v.tile[i]) { t += ((sy & 31) * 32 + (sx & 31)) * 4; for (int q = 0; q < n; ++q) o[x + q] = load(t + q * 4, k); }
                else { const F4 one = s.at(l, sx, sy); for (int q = 0; q < n; ++q) o[x + q] = one; }
                x += n;
            }
        }
    }
    const F4& at(int x, int y) const { return px[size_t(y - y0) * size_t(w) + size_t(x - x0)]; }
    F4 smooth(float x, float y) const {         // x, y in pixels of this level, inside by at least one
        x -= float(x0) + 0.5f; y -= float(y0) + 0.5f;
        const int ix = int(x), iy = int(y);
        const F4 u = all(x - float(ix)), v = all(y - float(iy)), *p = &px[size_t(iy) * size_t(w) + size_t(ix)];
        const F4 t = p[0] + (p[1] - p[0]) * u, m = p[w] + (p[w + 1] - p[w]) * u;
        return t + (m - t) * v;
    }
};
// True when everything in this part of a level has one colour: then blurring it changes nothing.
bool one_colour(const Source& s, int l, int left, int top, int right, int bottom) {
    const Level& v = s.level[l];
    auto in = [](int a, int lo, int hi) { return std::min(std::max(a, lo), hi - 1) >> 5; };
    const int x0 = in(left, v.left, v.right), x1 = in(right - 1, v.left, v.right), y0 = in(top, v.top, v.bottom), y1 = in(bottom - 1, v.top, v.bottom);
    uint64_t colour = 0;
    for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
        uint64_t c = 0;
        if (x >= v.x0 && x < v.x1 && y >= v.y0 && y < v.y1) {
            const size_t i = size_t(y - v.y0) * size_t(v.x1 - v.x0) + size_t(x - v.x0);
            if (v.tile[i]) return false;
            c = v.flat[i];
        }
        if (y == y0 && x == x0) colour = c; else if (c != colour) return false;
    }
    return true;
}
void as_it_was(const Source& s, int l, int x, int y, F4* out) { for (int j = 0; j < TILE; ++j) for (int i = 0; i < TILE; ++i) out[j * TILE + i] = s.at(l, x + i, y + j); }

template <class F> void swept(const Work&, const Source& s, int l, int x, int y, F4* out, F path) {
    // The average along a line or arc. path.length: how long it is here; path.start: its first point and the way to the next.
    const float k = scale_of(l), x0 = float(x) * k, y0 = float(y) * k, x1 = float(x + TILE) * k, y1 = float(y + TILE) * k;
    float far_x, far_y;
    path.reach(x0, y0, x1, y1, &far_x, &far_y);
    auto down = [](float v, int level) { return int(floorf(v / scale_of(level))) - 2; };
    if (one_colour(s, l, down(x0 - far_x, l), down(y0 - far_y, l), down(x1 + far_x, l) + 5, down(y1 + far_y, l) + 5)) return as_it_was(s, l, x, y, out);
    static thread_local Patch patch[Source::LEVELS];
    for (Patch& p : patch) p.l = -1;
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const float length = path.length(px, py);
        if (length < 0.5f) return s.at(l, x + i, y + j);
        const int from = level_for(length / 128, l), n = std::max(2, int(length / scale_of(from) + 1.5f));
        Patch& p = patch[from];
        if (p.l < 0) p.take(s, from, down(x0 - far_x, from), down(y0 - far_y, from), down(x1 + far_x, from) + 5, down(y1 + far_y, from) + 5);
        F4 sum = ZERO;
        const float to = 1 / scale_of(from);
        path.walk(px, py, n, [&](float qx, float qy) { sum += p.smooth(qx * to, qy * to); });
        return sum * all(1 / float(n));
    });
}

// Twice as large, smoothly: small starts at x0, y0 of the smaller level and is w2 wide.
F4 mix(const F4& v, float k) { return v * all(k); }
float mix(float v, float k) { return v * k; }
template <class T> void enlarge(const T* small, int x0, int y0, int w2, int x, int y, int w, int h, T* out) {
    // The middle of a pixel lies a quarter to one side or the other: only two sets of weights.
    static const float K[2][4] = {{0.0703125f, 0.6119792f, 0.3151042f, 0.0026042f}, {0.0026042f, 0.3151042f, 0.6119792f, 0.0703125f}};      // B-spline at 1/4 and 3/4
    std::vector<T> rows(size_t(w) * size_t(((y + h - 1) >> 1) + 3 - y0));
    const int h2 = ((y + h - 1) >> 1) + 3 - y0;
    for (int j = 0; j < h2; ++j) for (int i = 0; i < w; ++i) {
        const int odd = (x + i) & 1, at = ((x + i) >> 1) - 1 + odd - 1 - x0;       // odd: to the right of its middle
        const float* k = K[odd ? 0 : 1];
        const T* p = small + j * w2 + at;
        rows[size_t(j * w + i)] = mix(p[0], k[0]) + mix(p[1], k[1]) + mix(p[2], k[2]) + mix(p[3], k[3]);
    }
    for (int j = 0; j < h; ++j) {
        const int odd = (y + j) & 1, at = ((y + j) >> 1) - 1 + odd - 1 - y0;
        const float* k = K[odd ? 0 : 1];
        const T* p = &rows[size_t(at * w)];
        for (int i = 0; i < w; ++i) out[j * w + i] = mix(p[i], k[0]) + mix(p[i + w], k[1]) + mix(p[i + 2 * w], k[2]) + mix(p[i + 3 * w], k[3]);
    }
}

// Gaussian blur of w x h pixels from (x, y) of level l; look is applied to each pixel first.
template <class F> void soften(const Source& s, int l, int x, int y, int w, int h, float sigma, F4* out, F look) {
    if (sigma > 4 && l + 1 < Source::LEVELS) {
        // Blur a smaller copy and smooth it up again; B-splines and the halving blur a little themselves.
        const int x0 = (x >> 1) - 2, y0 = (y >> 1) - 2, w2 = ((x + w - 1) >> 1) + 3 - x0, h2 = ((y + h - 1) >> 1) + 3 - y0;
        std::vector<F4> small(size_t(w2 * h2));
        soften(s, l + 1, x0, y0, w2, h2, sqrtf(sigma * sigma / 4 - 1.0f / 3 - 1.0f / 16), small.data(), look);
        enlarge(small.data(), x0, y0, w2, x, y, w, h, out);
        return;
    }
    const int r = int(ceilf(sigma * 3));
    float k[16] = {}, total = 0;
    for (int i = 0; i <= r; ++i) { k[i] = sigma > 0.01f ? expf(-float(i * i) / (2 * sigma * sigma)) : i == 0; total += i ? 2 * k[i] : k[i]; }
    std::vector<F4> rows(size_t(w * (h + 2 * r))), line(size_t(w + 2 * r));
    for (int j = 0; j < h + 2 * r; ++j) {
        for (int i = 0; i < w + 2 * r; ++i) line[size_t(i)] = look(s.at(l, x + i - r, y + j - r));
        for (int i = 0; i < w; ++i) {
            F4 sum = line[size_t(i + r)] * all(k[0]);
            for (int q = 1; q <= r; ++q) sum += (line[size_t(i + r - q)] + line[size_t(i + r + q)]) * all(k[q]);
            rows[size_t(j * w + i)] = sum;
        }
    }
    for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
        F4 sum = rows[size_t((j + r) * w + i)] * all(k[0]);
        for (int q = 1; q <= r; ++q) sum += (rows[size_t((j + r - q) * w + i)] + rows[size_t((j + r + q) * w + i)]) * all(k[q]);
        out[j * w + i] = sum * all(1 / (total * total));
    }
}

void same_if_zero(Work& w) { w.same = !w.v[0]; }
void never_same(Work& w) { w.same = false; }

// ---- blurs
struct Line {
    float dx, dy, size;
    float length(float, float) const { return size; }
    void reach(float, float, float, float, float* x, float* y) const { *x = fabsf(dx) / 2; *y = fabsf(dy) / 2; }
    template <class F> void walk(float x, float y, int n, F f) const { const float k = 1 / float(n), a = dx * k, b = dy * k; x += (a - dx) / 2; y += (b - dy) / 2; for (int i = 0; i < n; ++i) f(x + a * float(i), y + b * float(i)); }
};
void motion_prepare(Work& w) { w.same = !w.v[0]; const float a = float(w.v[1]) * PI / 180; w.f[0] = cosf(a) * float(w.v[0]); w.f[1] = -sinf(a) * float(w.v[0]); }
void motion(const Work& w, const Source& s, int l, int x, int y, F4* out) { swept(w, s, l, x, y, out, Line{w.f[0], w.f[1], float(w.v[0])}); }

struct Zoom {
    float cx, cy, size;
    float length(float x, float y) const { return hypotf(x - cx, y - cy) * size; }
    void reach(float x0, float y0, float x1, float y1, float* x, float* y) const { *x = std::max(fabsf(x0 - cx), fabsf(x1 - cx)) * size / 2; *y = std::max(fabsf(y0 - cy), fabsf(y1 - cy)) * size / 2; }
    template <class F> void walk(float x, float y, int n, F f) const { Line{(x - cx) * size, (y - cy) * size, 0}.walk(x, y, n, f); }
};
void zoom(const Work& w, const Source& s, int l, int x, int y, F4* out) { swept(w, s, l, x, y, out, Zoom{float(s.width) * float(w.v[1]) / 100, float(s.height) * float(w.v[2]) / 100, float(w.v[0]) / 100}); }
struct Spin {
    float cx, cy, size;
    float length(float x, float y) const { return hypotf(x - cx, y - cy) * size; }
    void reach(float x0, float y0, float x1, float y1, float* x, float* y) const { *x = *y = hypotf(std::max(fabsf(x0 - cx), fabsf(x1 - cx)), std::max(fabsf(y0 - cy), fabsf(y1 - cy))) * size / 2; }
    template <class F> void walk(float x, float y, int n, F f) const {
        const float step = size / float(n), first = (step - size) / 2, c = cosf(step), d = sinf(step), c0 = cosf(first), d0 = sinf(first);
        float a = (x - cx) * c0 - (y - cy) * d0, b = (x - cx) * d0 + (y - cy) * c0;
        for (int i = 0; i < n; ++i) { f(cx + a, cy + b); const float t = a * c - b * d; b = a * d + b * c; a = t; }
    }
};
void spin(const Work& w, const Source& s, int l, int x, int y, F4* out) { swept(w, s, l, x, y, out, Spin{float(s.width) * float(w.v[1]) / 100, float(s.height) * float(w.v[2]) / 100, float(w.v[0]) * PI / 180}); }

// Along lines drawn on the canvas: follows the way they give, step by step to both sides.
struct Along {
    const flow::Flow* flow;
    float size, range;          // range 0: the same everywhere
    float length(float x, float y) const {
        float d;
        const flow::Vec v = flow->at(x, y, &d);
        const float k = std::min(1.0f, hypotf(v.x, v.y));
        return size * k * (range > 0 ? expf(-(d * d) / (range * range)) : 1);
    }
    void reach(float, float, float, float, float* x, float* y) const { *x = *y = size / 2; }
    template <class F> void walk(float x, float y, int n, F f) const {
        const float len = length(x, y), step = len / float(n);
        // An even number of places has none in the middle.
        if (n & 1) f(x, y);
        for (int side = -1; side < 2; side += 2) {
            float a = x, b = y, last_x = 0, last_y = 0;
            for (int i = 0; i < n / 2; ++i) {
                flow::Vec v = flow->at(a, b, nullptr);
                const float l = hypotf(v.x, v.y);
                if (l > 1e-3f) { v.x /= l; v.y /= l; } else v = {last_x, last_y};
                last_x = v.x; last_y = v.y;
                const float go = i || n & 1 ? step : step / 2;
                a += v.x * go * float(side); b += v.y * go * float(side);
                f(a, b);
            }
        }
    }
};
void along(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    if (!w.flow || !w.flow->any()) return as_it_was(s, l, x, y, out);
    const float side = float(std::max(s.width, s.height));
    swept(w, w.v[2] && s.cut ? *s.cut : s, l, x, y, out, Along{w.flow, float(w.v[0]), w.v[1] >= 100 ? 0 : std::max(1.0f, side * float(w.v[1] * w.v[1]) / 10000)});
}

// An even disc of radius r, in pixels of level l; bright spots weigh more. out holds colour, then the weights.
void disc(const Source& s, int l, int x, int y, int w, int h, float r, float boost, F4* out, float* weight) {
    if (r > 16 && l + 1 < Source::LEVELS) {
        const int x0 = (x >> 1) - 2, y0 = (y >> 1) - 2, w2 = ((x + w - 1) >> 1) + 3 - x0, h2 = ((y + h - 1) >> 1) + 3 - y0;
        std::vector<F4> small(size_t(w2 * h2));
        std::vector<float> part(size_t(w2 * h2));
        disc(s, l + 1, x0, y0, w2, h2, r / 2, boost, small.data(), part.data());
        enlarge(small.data(), x0, y0, w2, x, y, w, h, out);
        enlarge(part.data(), x0, y0, w2, x, y, w, h, weight);
        return;
    }
    const int n = int(ceilf(r)), wide = w + 2 * n + 2;
    static thread_local Patch p;
    p.take(s, l, x - n - 1, y - n, x + w + n + 1, y + h + n);
    // Sums along each row, so a run of pixels costs two look-ups.
    std::vector<F4> run(size_t(wide + 1) * size_t(h + 2 * n));
    std::vector<float> load_of(run.size());
    for (int j = 0; j < h + 2 * n; ++j) {
        F4 sum = ZERO;
        float total = 0;
        for (int i = 0; i < wide; ++i) {
            const F4& q = p.px[size_t(j * wide + i)];
            const float v = light(q), k = 1 + boost * v * v * v * v * q[3];
            const size_t o = size_t(j * (wide + 1) + i);
            run[o] = sum; load_of[o] = total;
            sum += q * all(k); total += k;
        }
        run[size_t(j * (wide + 1) + wide)] = sum; load_of[size_t(j * (wide + 1) + wide)] = total;
    }
    for (int i = 0; i < w * h; ++i) { out[i] = ZERO; weight[i] = 0; }
    for (int v = -n; v <= n; ++v) {
        const float d = r * r - float(v * v), half_width = d > 0 ? sqrtf(d) + 0.5f : 0;
        if (half_width <= 0) continue;
        const float lo = float(n) + 1.5f - half_width, hi = float(n) + 1.5f + half_width;
        const int a = int(lo), b = std::min(int(hi), 2 * n + 2);
        const float u = lo - float(a), t = hi - float(b);
        for (int j = 0; j < h; ++j) {
            const F4* q = &run[size_t((j + v + n) * (wide + 1))];
            const float* e = &load_of[size_t((j + v + n) * (wide + 1))];
            for (int i = 0; i < w; ++i) {
                out[j * w + i] += q[i + b] + (q[i + b + 1] - q[i + b]) * all(t) - q[i + a] - (q[i + a + 1] - q[i + a]) * all(u);
                weight[j * w + i] += e[i + b] + (e[i + b + 1] - e[i + b]) * t - e[i + a] - (e[i + a + 1] - e[i + a]) * u;
            }
        }
    }
}
void lens(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float r = float(w.v[0]) / scale_of(l);
    const int n = int(r) + 2;
    if (one_colour(s, l, x - n, y - n, x + TILE + n, y + TILE + n)) return as_it_was(s, l, x, y, out);
    float weight[TILE * TILE];
    disc(s, l, x, y, TILE, TILE, r, float(w.v[1]) / 100 * 12, out, weight);
    for (int i = 0; i < TILE * TILE; ++i) out[i] = tidy(out[i] * all(1 / weight[i]));
}

void surface(const Work& w, const Source& s, int l, int x, int y, F4* out) {   // flat places smooth out, edges stay
    const float r = float(w.v[0]) / scale_of(l), limit = float(w.v[1]) / 255;
    const int n = std::min(6, int(ceilf(r)));
    const float step = n ? r / float(n) : 0;
    const int far_out = int(r) + 1;
    if (one_colour(s, l, x - far_out, y - far_out, x + TILE + far_out, y + TILE + far_out)) return as_it_was(s, l, x, y, out);
    static thread_local Patch p;
    p.take(s, l, x - far_out, y - far_out, x + TILE + far_out, y + TILE + far_out);
    int near_by[13];
    for (int u = -n; u <= n; ++u) near_by[u + n] = int(lrintf(float(u) * step));
    const __m128 plain = _mm_castsi128_ps(_mm_set1_epi32(0x7fffffff)), slope = _mm_set1_ps(-1 / (2.5f * limit)), one = _mm_set1_ps(1);
    each(l, x, y, out, [&](float, float, int i, int j) {
        const F4 mid = p.at(x + i, y + j);
        F4 sum = ZERO;
        __m128 total = _mm_setzero_ps();
        for (int v = 0; v <= 2 * n; ++v) {
            const F4* row = &p.at(x + i, y + j + near_by[v]);
            for (int u = 0; u <= 2 * n; ++u) {
                const __m128 q = row[near_by[u]];
                __m128 d = _mm_and_ps(_mm_sub_ps(q, mid), plain);           // how different: the largest of the four
                d = _mm_max_ps(d, _mm_movehl_ps(d, d));
                d = _mm_max_ss(d, _mm_shuffle_ps(d, d, 1));
                d = _mm_shuffle_ps(d, d, 0);
                const __m128 k = _mm_max_ps(_mm_setzero_ps(), _mm_add_ps(one, _mm_mul_ps(d, slope)));
                sum = _mm_add_ps(sum, _mm_mul_ps(q, k));
                total = _mm_add_ps(total, k);
            }
        }
        return F4(_mm_div_ps(sum, total));
    });
}

// The mean of a square, in two passes; large ones come from a smaller copy.
void box(const Source& s, int l, int x, int y, int w, int h, float r, F4* out) {
    if (r > 24 && l + 1 < Source::LEVELS) {
        const int x0 = (x >> 1) - 2, y0 = (y >> 1) - 2, w2 = ((x + w - 1) >> 1) + 3 - x0, h2 = ((y + h - 1) >> 1) + 3 - y0;
        std::vector<F4> small(size_t(w2 * h2));
        box(s, l + 1, x0, y0, w2, h2, r / 2, small.data());
        enlarge(small.data(), x0, y0, w2, x, y, w, h, out);
        return;
    }
    const int n = int(ceilf(r));
    const float rim = r - float(n) + 1, k = 1 / (2 * r + 1);        // the outermost pixels count in part
    static thread_local Patch p;
    p.take(s, l, x - n, y - n, x + w + n, y + h + n);
    std::vector<F4> rows(size_t(w * (h + 2 * n)));
    auto line = [&](const F4* from, int step, int count, F4* to, int to_step) {
        F4 sum = ZERO;
        for (int i = 1; i < 2 * n; ++i) sum += from[i * step];
        for (int i = 0; i < count; ++i) {
            to[i * to_step] = (sum + (from[i * step] + from[(i + 2 * n) * step]) * all(rim)) * all(k);
            sum += from[(i + 2 * n) * step] - from[(i + 1) * step];
        }
    };
    for (int j = 0; j < h + 2 * n; ++j) line(&p.px[size_t(j * p.w)], 1, w, &rows[size_t(j * w)], 1);
    for (int i = 0; i < w; ++i) line(&rows[size_t(i)], w, h, out + i, w);
}
void square(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float r = float(w.v[0]) / scale_of(l);
    const int n = int(r) + 2;
    if (r < 0.01f || one_colour(s, l, x - n, y - n, x + TILE + n, y + TILE + n)) return as_it_was(s, l, x, y, out);
    box(s, l, x, y, TILE, TILE, r, out);
    for (int i = 0; i < TILE * TILE; ++i) out[i] = tidy(out[i]);
}
void average(const Work& w, const Source& s, int l, int x, int y, F4* out) {   // the one colour everything has together
    const Source& from = s.cut ? *s.cut : s;
    const int top = Source::LEVELS - 1;
    const Level& v = from.level[top];
    F4 sum = ZERO;
    for (int j = v.top; j < v.bottom; ++j) for (int i = v.left; i < v.right; ++i) sum += from.at(top, i, j);
    const float k = float(w.v[0]) / 100;
    if (sum[3] <= 0) return as_it_was(s, l, x, y, out);
    sum *= all(1 / sum[3]);
    each(l, x, y, out, [&](float, float, int i, int j) { const F4 p = s.at(l, x + i, y + j); return p + (sum * all(p[3]) - p) * all(k); });
}
void special(const Work& w, const Source& s, int l, int x, int y, F4* out) {   // only colours close to this one are mixed in
    const float r = float(w.v[0]) / scale_of(l), limit = float(w.v[1]) / 255;
    const int far_out = int(r) + 1;
    if (one_colour(s, l, x - far_out, y - far_out, x + TILE + far_out, y + TILE + far_out)) return as_it_was(s, l, x, y, out);
    static thread_local Patch p;
    p.take(s, l, x - far_out, y - far_out, x + TILE + far_out, y + TILE + far_out);
    // A round set of points, denser in the middle.
    const int n = std::min(96, std::max(8, int(PI * r * r)));
    int px[96], py[96];
    float weight[96];
    for (int i = 0; i < n; ++i) { const float d = sqrtf((float(i) + 0.5f) / float(n)), a = float(i) * 2.39996323f; px[i] = int(lrintf(cosf(a) * d * r)); py[i] = int(lrintf(sinf(a) * d * r)); weight[i] = 1 - 0.6f * d * d; }
    each(l, x, y, out, [&](float, float, int i, int j) {
        const F4 mid = p.at(x + i, y + j);
        F4 sum = mid;
        float total = 1;
        for (int q = 0; q < n; ++q) {
            const F4 c = p.at(x + i + px[q], y + j + py[q]), d = c - mid;
            const float far = std::max(std::max(fabsf(d[0]), fabsf(d[1])), std::max(fabsf(d[2]), fabsf(d[3]))), k = clamp01((limit * 1.15f - far) / (limit * 0.3f)) * weight[q];
            sum += c * all(k); total += k;
        }
        return sum * all(1 / total);
    });
}
// Sharp along one line across the picture, softer the further away: distance, or a toy landscape.
void tilt(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float a = float(w.v[3]) * PI / 180, nx = sinf(a), ny = cosf(a), high = float(s.height), most = float(w.v[0]);
    const float at = float(s.width) / 2 * nx + high * float(w.v[1]) / 100 * ny, clear = high * float(w.v[2]) / 200, reach = high / 2;
    auto sigma = [&](float px, float py) { const float t = clamp01((fabsf(px * nx + py * ny - at) - clear) / reach); return most * t * t * (3 - 2 * t); };
    const float k = scale_of(l), x0 = float(x) * k, y0 = float(y) * k, x1 = x0 + 32 * k, y1 = y0 + 32 * k;
    float lo = 1e9f, hi = 0;
    for (float px : {x0, x1}) for (float py : {y0, y1}) { const float v = sigma(px, py); lo = std::min(lo, v); hi = std::max(hi, v); }
    const float side = (x0 * nx + y0 * ny - at) * (x1 * nx + y1 * ny - at);
    if (side <= 0 || (x0 * nx + y1 * ny - at) * (x1 * nx + y0 * ny - at) <= 0) lo = 0;
    // Each strength between two fixed steps is a mix of the pictures softened by those two.
    auto step_of = [&](float v) { v /= k; return v < 0.35f ? v / 0.35f : 1 + log2f(v / 0.35f) * 2; };
    auto of_step = [](int n) { return n ? 0.35f * powf(2, float(n - 1) / 2) : 0; };
    const int first = int(step_of(lo)), last = int(step_of(hi)) + 1;
    std::vector<F4> soft(size_t(last - first + 1) * TILE * TILE);
    for (int n = first; n <= last; ++n) {
        F4* to = &soft[size_t(n - first) * TILE * TILE];
        if (n) soften(s, l, x, y, TILE, TILE, of_step(n), to, [](const F4& p) { return p; }); else as_it_was(s, l, x, y, to);
    }
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const float v = std::min(std::max(step_of(sigma(px, py)), float(first)), float(last) - 0.001f);
        const int n = int(v);
        const F4* p = &soft[size_t(n - first) * TILE * TILE + size_t(j * TILE + i)];
        return p[0] + (p[TILE * TILE] - p[0]) * all(v - float(n));
    });
}

// ---- effects
void sharpen(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    F4 soft[TILE * TILE];
    soften(s, l, x, y, TILE, TILE, float(w.v[1]) / 10 / scale_of(l), soft, [](const F4& p) { return p; });
    const float k = float(w.v[0]) / 100;
    each(l, x, y, out, [&](float, float, int i, int j) {
        const F4 p = s.at(l, x + i, y + j), b = soft[j * TILE + i];
        if (p[3] <= 0 || b[3] <= 0) return p;
        F4 q = p + (p - b * all(p[3] / b[3])) * all(k);
        q[3] = p[3];
        return q;
    });
}

void mosaic(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float cell = float(w.v[0]);
    int from = level_for(cell / 8, 0);
    while (from + 1 < Source::LEVELS && s.level[from].tile.empty()) ++from;      // a small copy has no finer ones
    const int n = std::min(16, std::max(1, int(ceilf(cell / scale_of(from)))));
    float lx = -1e9f, ly = 0;
    F4 last = ZERO;
    each(l, x, y, out, [&](float px, float py, int, int) {
        const float cx = floorf(px / cell), cy = floorf(py / cell);
        if (cx != lx || cy != ly) {
            lx = cx; ly = cy;
            last = ZERO;
            for (int v = 0; v < n; ++v) for (int u = 0; u < n; ++u) last += pick(s, from, (cx + (float(u) + 0.5f) / float(n)) * cell, (cy + (float(v) + 0.5f) / float(n)) * cell);
            last *= all(1 / float(n * n));
        }
        return last;
    });
}

uint32_t mixed(uint32_t v) { v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; return v ^ v >> 16; }
float chance(int x, int y, uint32_t seed) {     // -1 .. 1, near the middle more often
    const uint32_t a = mixed(uint32_t(x) * 0x9e3779b1u ^ mixed(uint32_t(y) * 0x85ebca77u ^ seed)), b = mixed(a + 0x6d2b79f5u);
    return float(a >> 16) / 65536 + float(a & 65535) / 65536 + float(b >> 16) / 65536 - 1.5f;
}
void noise(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float grain = float(w.v[1]), k = float(w.v[0]) / 100 * std::min(1.0f, grain / scale_of(l)), tint = float(w.v[2]) / 100;
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        F4 p = s.at(l, x + i, y + j);
        const int gx = int(floorf(px / grain)), gy = int(floorf(py / grain));
        const float gray = chance(gx, gy, 1);
        for (int c = 0; c < 3; ++c) p[c] += (gray + (chance(gx, gy, uint32_t(c + 2)) - gray) * tint) * k * p[3];
        return p;
    });
}

void fringe(const Work& w, const Source& s, int l, int x, int y, F4* out) {    // red and blue slip to opposite sides
    const float a = float(w.v[1]) * PI / 180, d = float(w.v[0]), spread = float(w.v[2]) / 100, cx = float(s.width) / 2, cy = float(s.height) / 2, far = hypotf(cx, cy);
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const float dx = d * (cosf(a) * (1 - spread) + (px - cx) / far * spread), dy = d * (-sinf(a) * (1 - spread) + (py - cy) / far * spread);
        const F4 r = pick(s, l, px + dx, py + dy), g = s.at(l, x + i, y + j), b = pick(s, l, px - dx, py - dy);
        const float m = std::max(g[3], std::max(r[3], b[3]));
        return F4{b[0] + m - b[3], g[1] + m - g[3], r[2] + m - r[3], m};       // lines on nothing get fringes as if on white paper
    });
}

void glow(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    F4 soft[TILE * TILE];
    const float from = float(w.v[2]) / 100, k = float(w.v[0]) / 100;
    soften(s, l, x, y, TILE, TILE, float(w.v[1]) / scale_of(l), soft, [&](const F4& p) { return p * all(clamp01((light(p) - from) / std::max(0.05f, 1 - from))); });
    each(l, x, y, out, [&](float, float, int i, int j) {
        const F4 p = s.at(l, x + i, y + j), g = soft[j * TILE + i] * all(k);
        F4 q;
        for (int c = 0; c < 4; ++c) q[c] = p[c] + clamp01(g[c]) * (1 - p[c]);  // screen
        return q;
    });
}

// The calmest of the four squares around each pixel: patches of colour with clean edges.
void patches(const Source& s, int l, int x, int y, int r, F4* out) {
    const int n = TILE + 2 * r;
    std::vector<F4> sum(size_t((n + 1) * (n + 1)), ZERO);
    std::vector<double> sq(size_t((n + 1) * (n + 1)), 0), li(sq);
    for (int j = 0; j < n; ++j) {
        F4 row = ZERO;
        double a = 0, b = 0;
        for (int i = 0; i < n; ++i) {
            const F4 p = s.at(l, x + i - r, y + j - r);
            const double v = p[2] * 0.299f + p[1] * 0.587f + p[0] * 0.114f + p[3];
            row += p; a += v; b += v * v;
            const size_t me = size_t((j + 1) * (n + 1) + i + 1), up = me - size_t(n + 1);
            sum[me] = sum[up] + row; li[me] = li[up] + a; sq[me] = sq[up] + b;
        }
    }
    const float k = 1 / float((r + 1) * (r + 1));
    for (int j = 0; j < TILE; ++j) for (int i = 0; i < TILE; ++i) {
        F4 mean = ZERO;
        float total = 0;
        for (int q = 0; q < 4; ++q) {
            const int ax = i + (q & 1 ? r : 0), ay = j + (q & 2 ? r : 0), bx = ax + r + 1, by = ay + r + 1;
            auto box = [&](const auto& t) { return t[size_t(by * (n + 1) + bx)] - t[size_t(ay * (n + 1) + bx)] - t[size_t(by * (n + 1) + ax)] + t[size_t(ay * (n + 1) + ax)]; };
            const double m = box(li) * double(k), var = std::max(0.0, box(sq) * double(k) - m * m) + 2e-4;
            const float weight = float(1e-12 / (var * var * var * var));    // mostly the calmest, without a jump from one to the next
            mean += box(sum) * all(k * weight); total += weight;
        }
        out[j * TILE + i] = mean * all(1 / total);
    }
}
int brush(int v, int l) { return std::max(1, (v + (1 << l >> 1)) >> l); }
void oil(const Work& w, const Source& s, int l, int x, int y, F4* out) { patches(s, l, x, y, brush(w.v[0], l), out); for (int i = 0; i < TILE * TILE; ++i) out[i] = tidy(out[i]); }
void woodcut(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    patches(s, l, x, y, brush(w.v[1], l), out);
    const float n = float(w.v[0]);
    for (int i = 0; i < TILE * TILE; ++i) {
        const F4 p = tidy(out[i]);
        if (p[3] <= 0) { out[i] = ZERO; continue; }
        float rgb[3] = {p[2] / p[3], p[1] / p[3], p[0] / p[3]};
        Lab v = to_lab(rgb);
        auto step = [](float t, float size) { const float a = t / size, f = floorf(a), u = clamp01((a - f - 0.5f) * 8 + 0.5f); return (f + u) * size; };     // steps with a soft edge
        v.l = clamp01(step(v.l, 1 / n)); v.a = step(v.a, 0.35f / n); v.b = step(v.b, 0.35f / n);
        from_lab(v, rgb);
        out[i] = tidy(with_color(p, rgb[0], rgb[1], rgb[2]));
    }
}

// ---- outline: how far each pixel is from the edge of what is painted
void outline(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float width = float(w.v[0]) / scale_of(l), in = w.v[1] == 0 ? width : w.v[1] == 1 ? width / 2 : 0, outside = width - in;
    const int r = int(ceilf(std::max(in, outside))) + 1, n = TILE + 2 * r;
    std::vector<float> a(size_t(n * n));
    for (int j = 0; j < n; ++j) for (int i = 0; i < n; ++i) a[size_t(j * n + i)] = s.at(l, x + i - r, y + j - r)[3];
    const F4 color = paint(w.v[SLIDERS]);
    auto distance = [&](bool to_paint) {        // to the nearest painted (or empty) pixel, first along rows, then columns
        std::vector<float> row(size_t(n * TILE)), d(size_t(TILE * TILE));
        for (int j = 0; j < n; ++j) for (int i = 0; i < TILE; ++i) {
            float best = 1e9f;
            for (int q = -r; q <= r; ++q) {
                const float v = to_paint ? a[size_t(j * n + i + r + q)] : 1 - a[size_t(j * n + i + r + q)];
                if (v > 0.02f) best = std::min(best, float(q * q) + (1 - v) * (1 - v) * 0.999f);
            }
            row[size_t(j * TILE + i)] = best;
        }
        for (int j = 0; j < TILE; ++j) for (int i = 0; i < TILE; ++i) {
            float best = 1e9f;
            for (int q = -r; q <= r; ++q) best = std::min(best, row[size_t((j + r + q) * TILE + i)] + float(q * q));
            d[size_t(j * TILE + i)] = sqrtf(best);
        }
        return d;
    };
    std::vector<float> to_paint, to_empty;
    if (outside > 0) to_paint = distance(true);
    if (in > 0) to_empty = distance(false);
    each(l, x, y, out, [&](float, float, int i, int j) {
        F4 p = s.at(l, x + i, y + j);
        const size_t me = size_t(j * TILE + i);
        if (in > 0) p += (color * all(p[3]) - p) * all(clamp01(in + 0.5f - to_empty[me] + 0.5f));
        if (outside > 0) p += color * all((1 - p[3]) * clamp01(outside + 0.5f - to_paint[me] + 0.5f));
        return p;
    });
}

// ---- looks
void emboss(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float a = float(w.v[1]) * PI / 180, d = std::max(float(w.v[2]), scale_of(l)) / 2, dx = cosf(a) * d, dy = -sinf(a) * d, k = float(w.v[0]) / 100;
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        const float v = clamp01(0.5f + k * (light(pick(s, l, px - dx, py - dy)) - light(pick(s, l, px + dx, py + dy))));
        return with_color(p, v, v, v);
    });
}
float slope(const Source& s, int l, int x, int y) {
    float v[3][3];
    for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) { const F4 p = s.at(l, x + i - 1, y + j - 1); v[j][i] = p[2] * 0.299f + p[1] * 0.587f + p[0] * 0.114f + 1 - p[3]; }
    const float gx = v[0][2] + 2 * v[1][2] + v[2][2] - v[0][0] - 2 * v[1][0] - v[2][0], gy = v[2][0] + 2 * v[2][1] + v[2][2] - v[0][0] - 2 * v[0][1] - v[0][2];
    return hypotf(gx, gy) / 4;
}
void edges(const Work& w, const Source& s, int l, int x, int y, F4* out) {     // dark lines on white
    const float k = float(w.v[0]) / 20;
    each(l, x, y, out, [&](float, float, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        const float v = 1 - clamp01(slope(s, l, x + i, y + j) * k);
        return with_color(p, v, v, v);
    });
}
void pencil(const Work& w, const Source& s, int l, int x, int y, F4* out) {    // what is darker than its surroundings
    F4 soft[TILE * TILE];
    soften(s, l, x, y, TILE, TILE, float(w.v[1]) / scale_of(l), soft, [](const F4& p) { return p; });
    auto on_paper = [](const F4& p) { return p[3] > 0 ? light(p) * p[3] + 1 - p[3] : 1; };      // empty places count as white
    const float k = float(w.v[0]) / 50, keep = float(w.v[2]) / 100;
    each(l, x, y, out, [&](float, float, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        if (p[3] <= 0) return p;
        const float v = powf(clamp01((on_paper(p) + 0.02f) / (on_paper(soft[j * TILE + i]) + 0.02f)), k * 2);
        F4 q = with_color(p, v, v, v);
        return q + (p * all(v) - q) * all(keep);
    });
}
void dots(const Work& w, const Source& s, int l, int x, int y, F4* out) {      // printed dots in the drawing colour
    const float cell = float(w.v[0]), a = float(w.v[1]) * PI / 180, c = cosf(a), n = sinf(a);
    const int from = level_for(cell, l);
    const F4 ink = paint(w.v[SLIDERS]), paper = paint(w.v[SLIDERS + 1]);
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const float u = (px * c + py * n) / cell, v = (py * c - px * n) / cell, mu = floorf(u) + 0.5f, mv = floorf(v) + 0.5f;
        const float dark = 1 - light(pick(s, from, (mu * c - mv * n) * cell, (mu * n + mv * c) * cell));
        const float r = sqrtf(dark / PI) * 1.25f, d = hypotf(u - mu, v - mv), k = clamp01((r - d) * cell / scale_of(l) + 0.5f);
        return (paper + (ink - paper) * all(dark > 0.01f ? k : 0)) * all(s.at(l, x + i, y + j)[3]);
    });
}
void vignette(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float cx = float(s.width) / 2, cy = float(s.height) / 2, k = float(w.v[0]) / 100, from = float(w.v[1]) / 100;
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        float t = clamp01((hypotf((px - cx) / cx, (py - cy) / cy) / 1.41421f - from) / (1.0001f - from));
        t = t * t * (3 - 2 * t) * k;
        F4 q = k < 0 ? p - (all(p[3]) - p) * all(t) : p * all(1 - t);
        q[3] = p[3];
        return q;
    });
}
void fisheye(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float cx = float(s.width) / 2, cy = float(s.height) / 2, size = std::min(cx, cy) * float(w.v[1]) / 100, k = float(w.v[0]) / 100;
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const float dx = px - cx, dy = py - cy, d = hypotf(dx, dy) / size;
        if (d >= 1 || d <= 0) return s.at(l, x + i, y + j);
        const float to = powf(d, 1 + k * (k > 0 ? 1.0f : 0.6f)) / d;
        return pick(s, l, cx + dx * to, cy + dy * to);
    });
}
void waves(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float a = float(w.v[2]) * PI / 180, c = cosf(a), n = sinf(a), high = float(w.v[0]), k = 2 * PI / float(w.v[1]);
    each(l, x, y, out, [&](float px, float py, int, int) { const float d = sinf((px * c + py * n) * k) * high; return pick(s, l, px - n * d, py + c * d); });
}

// ---- comics: ink in the drawing colour over what is there
uint32_t scramble(uint32_t v) { return mixed(v * 0x9e3779b1u + 0x51ed270bu); }
float share(uint32_t v) { return float(scramble(v) >> 8) / 16777216; }
F4 inked(const F4& p, const F4& ink, float k) { return p + (ink - p) * all(clamp01(k)); }
void focus(const Work& w, const Source& s, int l, int x, int y, F4* out) {      // wedges that all point to one place
    const float cx = float(s.width) * float(w.v[4]) / 100, cy = float(s.height) * float(w.v[5]) / 100, half_size = std::min(float(s.width), float(s.height)) / 2;
    const float hole = half_size * float(w.v[2]) / 100, rough = float(w.v[3]) / 100, wide = float(w.v[1]) / 100, k = scale_of(l);
    const int n = w.v[0];
    const F4 ink = paint(w.v[SLIDERS]);
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        const float dx = px - cx, dy = py - cy, d = hypotf(dx, dy), turn = (atan2f(dy, dx) / (2 * PI) + 0.5f) * float(n);
        float most = 0;
        for (int q = -1; q <= 1; ++q) {
            const int me = (int(floorf(turn)) + q + n) % n;
            const float mid = floorf(turn) + float(q) + 0.5f + (share(uint32_t(me) * 4) - 0.5f) * 0.9f * rough;
            const float start = hole * (1 + rough * (share(uint32_t(me) * 4 + 1) - 0.35f) * 1.6f), size = wide * (1 - rough * 0.8f * share(uint32_t(me) * 4 + 2));
            if (d <= start) continue;
            const float grown = clamp01((d - start) / (half_size * 1.6f)), half_width = size * grown * 2 * PI * d / float(n) / 2, off = fabsf(turn - mid) * 2 * PI * d / float(n);
            most = std::max(most, clamp01((half_width - off) / k + 0.5f) * clamp01(half_width * 2 / k));
        }
        return inked(p, ink, most);
    });
}
void speed(const Work& w, const Source& s, int l, int x, int y, F4* out) {      // long strokes side by side
    const float a = float(w.v[0]) * PI / 180, c = cosf(a), n = -sinf(a), k = scale_of(l), gap = float(w.v[1]), wide = float(w.v[2]) / 100, rough = float(w.v[4]) / 100;
    const float longest = hypotf(float(s.width), float(s.height)), part = longest * float(w.v[3]) / 100, cx = float(s.width) / 2, cy = float(s.height) / 2;
    const F4 ink = paint(w.v[SLIDERS]);
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        const float along = (px - cx) * c + (py - cy) * n + longest / 2, across = ((px - cx) * -n + (py - cy) * c) / gap;
        float most = 0;
        for (int q = -1; q <= 1; ++q) {
            const int me = int(floorf(across)) + q;
            const uint32_t id = uint32_t(me + 100000) * 4;
            const float mid = float(me) + 0.5f + (share(id) - 0.5f) * 0.9f * rough, size = gap * wide * (1 - rough * 0.8f * share(id + 1));
            const float length = part * (1 - rough * 0.6f * share(id + 2)), start = (longest - length) * rough * share(id + 3);
            const float t = (along - start) / length;
            if (t <= 0 || t >= 1) continue;
            const float half_width = size * std::min(1.0f, (1 - t) * 1.6f) * std::min(1.0f, t * 12) / 2;
            most = std::max(most, clamp01((half_width - fabsf(across - mid) * gap) / k + 0.5f) * clamp01(half_width * 2 / k));
        }
        return inked(p, ink, most);
    });
}
void panels(const Work& w, const Source& s, int l, int x, int y, F4* out) {     // a page of frames: paper outside, a line around each
    const float wide = float(s.width), high = float(s.height), edge = float(w.v[5]) / 100 * std::min(wide, high), gx = float(w.v[2]), gy = float(w.v[3]), line = float(w.v[4]), k = scale_of(l);
    const float cols = float(w.v[1]), rows = float(w.v[0]), cw = std::max(1.0f, (wide - 2 * edge - gx * (cols - 1)) / cols), ch = std::max(1.0f, (high - 2 * edge - gy * (rows - 1)) / rows);
    const F4 ink = paint(w.v[SLIDERS]), paper = paint(w.v[SLIDERS + 1]);
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        auto inside = [](float v, float size, float space, float n) { const float m = std::min(std::max(floorf((v + space / 2) / (size + space)), 0.0f), n - 1) * (size + space); return std::min(v - m, m + size - v); };
        const float d = std::min(inside(px - edge, cw, gx, cols), inside(py - edge, ch, gy, rows));    // above 0: in a frame
        return inked(inked(p, ink, (line - d) / k + 0.5f), paper, 0.5f - d / k);
    });
}

// ---- frames and speech bubbles: a distance to the edge, above 0 inside, then paper and ink
float in_box(float x, float y, float a, float b, float r) {     // a, b: half its size; r: round corners
    r = std::min(r, std::min(a, b));
    const float dx = fabsf(x) - a + r, dy = fabsf(y) - b + r;
    return r - hypotf(std::max(dx, 0.0f), std::max(dy, 0.0f)) - std::min(std::max(dx, dy), 0.0f);
}
float in_ellipse(float x, float y, float a, float b) {
    const float u = x / a, v = y / b, r = hypotf(u, v), g = hypotf(u / a, v / b);
    return g > 1e-9f ? (1 - r) * r / g : std::min(a, b);
}
F4 erased(const F4& p, float k) { return p * all(1 - clamp01(k)); }
void border(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const float wide = float(s.width), high = float(s.height), side = std::min(wide, high), size = std::max(1.0f, side * float(w.v[1]) / 1000), line = float(w.v[2]), corner = side * float(w.v[3]) / 200, k = scale_of(l);
    const int kind = w.v[0];
    const F4 ink = paint(w.v[SLIDERS]), paper = paint(w.v[SLIDERS + 1]);
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        F4 p = s.at(l, x + i, y + j);
        const float cx = px - wide / 2, cy = py - high / 2;
        auto box = [&](float in, float round) { return in_box(cx, cy, wide / 2 - in, high / 2 - in, round); };
        auto cover = [&](float d) { return d / k + 0.5f; };                                    // 1 inside
        auto stroke = [&](float d, float width) { return std::min(cover(d), 1 - cover(d - width)); };      // from the edge inwards
        switch (kind) {
        case 0: return inked(p, ink, stroke(box(size, corner), line));
        case 1: return inked(inked(p, ink, stroke(box(size, corner), line * 2)), ink, stroke(box(size + line * 4, std::max(0.0f, corner - line * 4)), std::max(line / 2, k * 0.8f)));
        case 2: return inked(inked(p, paper, 1 - cover(box(size, corner))), ink, stroke(box(size, corner), line));    // paper all around
        case 3: {       // an instant photo: more room below
            const float d = in_box(cx, py - (size + high - size * 3.5f) / 2, wide / 2 - size, (high - size * 4.5f) / 2, corner);
            return inked(inked(p, paper, 1 - cover(d)), ink, stroke(d, line));
        }
        case 4: {       // film: holes along the longer sides
            const bool lying = wide >= high;
            const float across = lying ? py : px, along = lying ? px : py, whole = lying ? high : wide, length = lying ? wide : high, band = size * 1.6f;
            const float d = std::min(across, whole - across), n = std::max(1.0f, floorf(length / (band * 0.75f))), step = length / n, u = along - (floorf(along / step) + 0.5f) * step;
            p = inked(p, ink, 1 - cover(d - band));
            return inked(p, paper, cover(in_box(u, d - band / 2, step * 0.28f, band * 0.24f, band * 0.08f)));
        }
        case 5: {       // a stamp: bites out of the edge
            const float r = size * 0.32f;
            auto bite = [&](float along, float length) { const float n = std::max(1.0f, floorf(length / (r * 3))), step = length / n; return along - floorf(along / step + 0.5f) * step; };
            const float dx = std::min(px, wide - px), dy = std::min(py, high - py), d = std::min(hypotf(bite(px, wide), dy), hypotf(bite(py, high), dx)) - r;
            p = inked(p, paper, 1 - cover(box(size, 0)));
            return erased(inked(p, ink, stroke(box(size, 0), line)), 1 - cover(d));
        }
        case 6: {       // torn paper
            auto noise = [](float v, uint32_t seed) { const float f = floorf(v), t = v - f, q = t * t * (3 - 2 * t); return share(uint32_t(int(f)) * 31 + seed) * (1 - q) + share(uint32_t(int(f) + 1) * 31 + seed) * q; };
            const float dx = std::min(px, wide - px), dy = std::min(py, high - py), at = dy < dx ? px : py + 7000;
            const uint32_t seed = dy < dx ? (py < high / 2 ? 1u : 2u) : px < wide / 2 ? 3u : 4u;
            const float d = std::min(dx, dy), rough = size * (0.35f + 0.4f * noise(at / size * 0.7f, seed) + 0.2f * noise(at / size * 3, seed + 10) + 0.08f * noise(at / size * 11, seed + 20));
            return erased(inked(p, paper, 1 - cover(d - rough - size * 0.12f * (0.5f + noise(at / size * 2, seed + 30)))), 1 - cover(d - rough));
        }
        case 7: {       // only the corners
            const float dx = std::min(px, wide - px) - size, dy = std::min(py, high - py) - size, arm = side * 0.14f;
            const float a = std::min(in_box(dx - arm / 2, dy - line / 2, arm / 2, line / 2, 0), 1e9f), b = in_box(dx - line / 2, dy - arm / 2, line / 2, arm / 2, 0);
            return inked(p, ink, cover(std::max(a, b)));
        }
        default: return erased(p, 1 - cover(box(0, std::max(corner, size))));      // round corners, nothing outside
        }
    });
}

// v[VALUES]: 1 when it was placed on the canvas, then left, top, right, bottom and where the tail points.
void bubble_prepare(Work& w) {
    w.same = false;
    const int kind = w.v[0], n = w.v[4], *at = w.v + VALUES;
    if (!at[0]) return;
    const float a = std::max(2.0f, fabsf(float(at[3] - at[1])) / 2), b = std::max(2.0f, fabsf(float(at[4] - at[2])) / 2), deep = float(w.v[3]) / 100;
    // Corner points of the burst, or the middles of a cloud's puffs, around the middle.
    for (int i = 0; i < 2 * n; ++i) {
        const float wild = kind == 4 ? (share(uint32_t(i) * 7 + 5) - 0.5f) * 0.55f : (share(uint32_t(i) * 7 + 5) - 0.5f) * 0.25f, t = (float(i) + wild) * PI / float(n);
        const float r = kind == 4 ? (i & 1 ? 1 - deep * 0.55f : 1 - 0.12f * share(uint32_t(i) * 13 + 3)) : 1 - deep * 0.3f;
        w.tone[0][i] = cosf(t) * a * r; w.tone[1][i] = sinf(t) * b * r;
    }
}
void bubble(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const int* at = w.v + VALUES;
    if (!at[0]) return as_it_was(s, l, x, y, out);
    const float cx = float(at[1] + at[3]) / 2, cy = float(at[2] + at[4]) / 2, a = std::max(2.0f, fabsf(float(at[3] - at[1])) / 2), b = std::max(2.0f, fabsf(float(at[4] - at[2])) / 2), tx = float(at[5]) - cx, ty = float(at[6]) - cy;
    const float line = float(w.v[1]), k = scale_of(l), deep = float(w.v[3]) / 100, far_ = std::max(a + fabsf(tx), b + fabsf(ty)) + 4 * k;
    const int kind = w.v[0], n = w.v[4];
    if (float(x) * k > cx + far_ || float(x + TILE) * k < cx - far_ || float(y) * k > cy + far_ || float(y + TILE) * k < cy - far_) return as_it_was(s, l, x, y, out);
    const F4 ink = paint(w.v[SLIDERS]), paper = paint(w.v[SLIDERS + 1]);
    const float *qx = w.tone[0], *qy = w.tone[1], reach = hypotf(tx, ty), edge = reach > 0 ? 1 / hypotf(tx / reach / a, ty / reach / b) : 0;
    const bool thought = kind == 5, tail = w.v[2] > 0 && reach > edge * 1.03f;
    const float ux = tail ? tx / reach : 0, uy = tail ? ty / reach : 0, root = std::min(a, b) * float(w.v[2]) / 100;
    const float puff = PI * (a + b) / float(2 * n) * (0.62f + deep * 0.3f);
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const F4 p = s.at(l, x + i, y + j);
        const float dx = px - cx, dy = py - cy;
        float d;
        bool on_tail = false;
        switch (kind) {
        case 1: d = in_box(dx, dy, a, b, std::min(a, b) * 0.45f); break;
        case 2: d = in_box(dx, dy, a, b, 0); break;
        case 3: case 5:         // a cloud
            d = in_ellipse(dx, dy, a * (1 - deep * 0.3f), b * (1 - deep * 0.3f));
            for (int q = 0; q < 2 * n; q += 2) d = std::max(d, puff * (0.85f + 0.3f * share(uint32_t(q) + 90)) - hypotf(dx - qx[q], dy - qy[q]));
            break;
        case 4: {               // a burst: the side of the star straight ahead, and the two beside it
            float near_ = 1e9f;
            bool in = false;
            for (int q = 0, o = 2 * n - 1; q < 2 * n; o = q++) {
                const float ex = qx[o] - qx[q], ey = qy[o] - qy[q], wx = dx - qx[q], wy = dy - qy[q], t = clamp01((wx * ex + wy * ey) / (ex * ex + ey * ey));
                near_ = std::min(near_, hypotf(wx - ex * t, wy - ey * t));
                if ((qy[q] > dy) != (qy[o] > dy) && dx < ex * (dy - qy[q]) / ey + qx[q]) in = !in;
            }
            d = in ? near_ : -near_;
            break;
        }
        default: d = in_ellipse(dx, dy, a, b);
        }
        if (tail && thought) {
            const float free_ = reach - edge;
            for (int q = 0; q < 3; ++q) { const float r = root * (0.55f - 0.15f * float(q)), m = edge + puff * 0.6f + (free_ - puff * 0.6f) * (0.22f + 0.36f * float(q)); d = std::max(d, in_ellipse(dx - ux * m, dy - uy * m, r * 1.15f, r)); }
        } else if (tail) {      // from the middle, slightly bent
            const float t = (dx * ux + dy * uy) / reach, bend = sinf(clamp01(t) * PI) * reach * 0.05f, off = dx * uy - dy * ux + bend;
            if (t > 0 && t < 1.2f) { const float half = root * 0.5f * (1 - t) / std::max(0.2f, 1 - edge / reach), slope_ = root * 0.5f / std::max(0.2f, 1 - edge / reach) / reach; const float in = std::min((half - fabsf(off)) / sqrtf(1 + slope_ * slope_), t * reach); on_tail = in > d; d = std::max(d, in); }
        }
        const float body = d / k + 0.5f;
        if (body <= 0) return p;
        float rim = 1 - ((d - line) / k + 0.5f);
        if (kind == 6 && !on_tail) { const float turn = atan2f(dy / b, dx / a) / (2 * PI) * float(2 * n); if (turn - floorf(turn) > 0.62f) rim = 0; }     // whispered
        return inked(inked(p, paper, body), ink, std::min(clamp01(body), clamp01(rim)));
    });
}

void moved(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const int size = TILE << l;
    if (!w.field || !w.field->ready() || w.field->still(x * (1 << l), y * (1 << l), x * (1 << l) + size, y * (1 << l) + size)) return as_it_was(s, l, x, y, out);
    const float k = scale_of(l);
    const Source& from = w.v[2] && s.cut ? *s.cut : s;
    each(l, x, y, out, [&](float px, float py, int i, int j) {
        const liquify::Vec d = w.field->at(px, py);
        if (d.x == 0 && d.y == 0) return s.at(l, x + i, y + j);
        return l ? from.smooth(l, (px + d.x) / k, (py + d.y) / k) : from.sharp(px + d.x, py + d.y);
    });
}

void rubbed(const Work& w, const Source& s, int l, int x, int y, F4* out) {
    const int size = TILE << l;
    if (!w.field || !w.field->ready() || w.field->still(x * (1 << l), y * (1 << l), x * (1 << l) + size, y * (1 << l) + size)) return as_it_was(s, l, x, y, out);
    each(l, x, y, out, [&](float px, float py, int i, int j) { return s.at(l, x + i, y + j) * all(1 - clamp01(w.field->at(px, py).x)); });
}

}  // namespace

const Filter AREA[] = {
    {L"运动模糊 ...", L"运动模糊", "plugin.motion", 2, {{L"距离 :", 0, 40, 600}, {L"角度 :", -90, 0, 90}}, motion_prepare, nullptr, motion, 1},
    {L"径向模糊（缩放） ...", L"径向模糊（缩放）", "plugin.zoom", 3, {{L"强度 :", 0, 20, 100}, {L"中心横向 :", 0, 50, 100}, {L"中心纵向 :", 0, 50, 100}}, same_if_zero, nullptr, zoom, 1},
    {L"径向模糊（旋转） ...", L"径向模糊（旋转）", "plugin.spin", 3, {{L"角度 :", 0, 10, 90}, {L"中心横向 :", 0, 50, 100}, {L"中心纵向 :", 0, 50, 100}}, same_if_zero, nullptr, spin, 1},
    {L"路径模糊（画线） ...", L"路径模糊：在画布上画线，沿着线糊开", "plugin.along", 2, {{L"距离 :", 0, 60, 600}, {L"范围 :", 5, 100, 100}}, same_if_zero, nullptr, along, 1, Filter::LINES, true},
    {L"镜头模糊 ...", L"镜头模糊", "plugin.lens", 2, {{L"半径 :", 0, 12, 100}, {L"亮点 :", 0, 0, 100}}, same_if_zero, nullptr, lens, 1},
    {L"表面模糊 ...", L"表面模糊", "plugin.surface", 2, {{L"半径 :", 0, 6, 30}, {L"阈值 :", 2, 20, 100}}, same_if_zero, nullptr, surface, 1},
    {L"特殊模糊 ...", L"特殊模糊：颜色相近的才混在一起", "plugin.special", 2, {{L"半径 :", 0, 8, 60}, {L"阈值 :", 2, 25, 120}}, same_if_zero, nullptr, special, 1},
    {L"方框模糊 ...", L"方框模糊", "plugin.box", 1, {{L"半径 :", 0, 10, 300}}, same_if_zero, nullptr, square, 1},
    {L"移轴模糊（远近虚化） ...", L"移轴模糊：离清晰带越远越糊", "plugin.tilt", 4, {{L"强度 :", 0, 15, 100}, {L"清晰位置 :", 0, 60, 100}, {L"清晰宽度 :", 0, 20, 100}, {L"角度 :", -90, 0, 90}}, same_if_zero, nullptr, tilt, 1},
    {L"平均 ...", L"平均：变成选区里的平均颜色", "plugin.average", 1, {{L"强度 :", 0, 100, 100}}, same_if_zero, nullptr, average, 1, Filter::NONE, true},
    {L"锐化 ...", L"锐化", "plugin.sharpen", 2, {{L"强度 :", 0, 80, 400}, {L"半径 ×0.1 :", 5, 15, 200}}, same_if_zero, nullptr, sharpen, 2},
    {L"泛光 ...", L"泛光", "plugin.glow", 3, {{L"强度 :", 0, 60, 200}, {L"半径 :", 1, 25, 300}, {L"亮度门槛 :", 0, 50, 95}}, same_if_zero, nullptr, glow, 2},
    {L"马赛克 ...", L"马赛克", "plugin.mosaic", 1, {{L"格子大小 :", 2, 16, 300}}, never_same, nullptr, mosaic, 2},
    {L"杂色 ...", L"杂色", "plugin.noise", 3, {{L"强度 :", 0, 12, 100}, {L"颗粒大小 :", 1, 1, 20}, {L"彩色 :", 0, 0, 100}}, same_if_zero, nullptr, noise, 2},
    {L"色像差 ...", L"色像差", "plugin.fringe", 3, {{L"距离 :", 0, 4, 100}, {L"角度 :", -90, 0, 90}, {L"向四周散开 :", 0, 0, 100}}, same_if_zero, nullptr, fringe, 2},
    {L"描边（前景色） ...", L"描边：0 内侧，1 居中，2 外侧", "plugin.outline", 2, {{L"宽度 :", 1, 4, 60}, {L"位置 :", 0, 2, 2}}, never_same, nullptr, outline, 2},
    {L"木刻 ...", L"木刻", "plugin.woodcut", 2, {{L"色块层数 :", 2, 6, 16}, {L"简化 :", 1, 6, 24}}, never_same, nullptr, woodcut, 3},
    {L"油画 ...", L"油画", "plugin.oil", 1, {{L"笔触 :", 1, 5, 24}}, never_same, nullptr, oil, 3},
    {L"铅笔素描 ...", L"铅笔素描", "plugin.pencil", 3, {{L"浓淡 :", 5, 50, 200}, {L"粗细 :", 1, 8, 60}, {L"保留颜色 :", 0, 0, 100}}, never_same, nullptr, pencil, 3},
    {L"查找边缘 ...", L"查找边缘", "plugin.edges", 1, {{L"强度 :", 5, 60, 200}}, never_same, nullptr, edges, 3},
    {L"浮雕 ...", L"浮雕", "plugin.emboss", 3, {{L"强度 :", 10, 100, 400}, {L"角度 :", -180, 135, 180}, {L"高度 :", 1, 3, 30}}, never_same, nullptr, emboss, 3},
    {L"网点（前景色和背景色） ...", L"网点：前景色是墨，背景色是纸", "plugin.dots", 2, {{L"网点大小 :", 3, 10, 100}, {L"角度 :", 0, 45, 90}}, never_same, nullptr, dots, 3},
    {L"暗角 ...", L"暗角", "plugin.vignette", 2, {{L"强度 :", -100, 50, 100}, {L"范围 :", 0, 35, 95}}, same_if_zero, nullptr, vignette, 3},
    {L"鱼眼 ...", L"鱼眼", "plugin.fisheye", 2, {{L"强度 :", -100, 50, 100}, {L"大小 :", 10, 100, 140}}, same_if_zero, nullptr, fisheye, 3},
    {L"波浪 ...", L"波浪", "plugin.waves", 3, {{L"高度 :", 0, 10, 200}, {L"波长 :", 4, 100, 1000}, {L"角度 :", 0, 0, 180}}, same_if_zero, nullptr, waves, 3},
    {L"集中线（前景色） ...", L"集中线", "plugin.focus", 6, {{L"数量 :", 12, 140, 600}, {L"粗细 :", 5, 55, 100}, {L"中间留空 :", 0, 45, 150}, {L"参差 :", 0, 60, 100}, {L"中心横向 :", -50, 50, 150}, {L"中心纵向 :", -50, 50, 150}}, never_same, nullptr, focus, 5},
    {L"速度线（前景色） ...", L"速度线", "plugin.speed", 5, {{L"角度 :", -180, 0, 180}, {L"间隔 :", 4, 18, 300}, {L"粗细 :", 5, 45, 100}, {L"长度 :", 5, 70, 100}, {L"参差 :", 0, 70, 100}}, never_same, nullptr, speed, 5},
    {L"分格（前景色画线，背景色填缝） ...", L"分格", "plugin.panels", 6, {{L"行 :", 1, 3, 12}, {L"列 :", 1, 2, 12}, {L"横向间距 :", 0, 16, 400}, {L"纵向间距 :", 0, 32, 400}, {L"边框粗细 :", 0, 4, 60}, {L"页边 :", 0, 5, 30}}, never_same, nullptr, panels, 5},
    {L"画框（前景色画线，背景色填边） ...", L"画框：0 单线 1 双线 2 留白 3 拍立得 4 胶片 5 邮票 6 撕纸 7 四角 8 圆角", "plugin.border", 4, {{L"样式 :", 0, 0, 8}, {L"宽度 :", 0, 60, 300}, {L"线粗 :", 0, 4, 60}, {L"圆角 :", 0, 0, 100}}, never_same, nullptr, border, 3},
    {L"对话气泡（前景色画线，背景色填里面） ...", L"对话气泡：0 圆 1 圆角 2 方 3 云 4 爆炸 5 心声 6 小声", "plugin.bubble", 5, {{L"样式 :", 0, 0, 6}, {L"线粗 :", 0, 5, 60}, {L"尾巴 :", 0, 35, 100}, {L"起伏 :", 0, 50, 100}, {L"数量 :", 5, 14, 60}}, bubble_prepare, nullptr, bubble, 5, Filter::BUBBLE},
    {L"穿透橡皮（选中的图层一起擦） ...", L"穿透橡皮：选中的图层和组一起擦", "plugin.rub", 3, {{L"画笔大小 :", 2, 80, 2000}, {L"力度 :", 1, 100, 100}, {L"硬度 :", 0, 80, 100}}, never_same, nullptr, rubbed, 4, Filter::RUB},
    {L"液化 ...", L"液化", "plugin.liquify", 2, {{L"画笔大小 :", 2, 150, 2000}, {L"力度 :", 1, 60, 100}}, never_same, nullptr, moved, 4, Filter::LIQUIFY, true},
};
const int AREAS = sizeof AREA / sizeof *AREA;

int find(const char* id) { for (int i = 0; i < total(); ++i) if (!strcmp(filter(i).id, id)) return i; return -1; }

void blur(const Source& s, int l, int x, int y, int w, int h, float sigma, F4* out) { soften(s, l, x, y, w, h, sigma, out, [](const F4& p) { return p; }); }

void run_area(const Filter& f, const Work& w, const Source& s, int l, int x, int y, uint16_t* out) {
    F4 px[TILE * TILE];
    if (w.same || l < 0 || l >= Source::LEVELS) for (int i = 0; i < TILE * TILE; ++i) px[i] = s.at(std::max(0, std::min(l, Source::LEVELS - 1)), x + i % TILE, y + i / TILE);
    else f.area(w, s, l, x, y, px);
    for (int i = 0; i < TILE * TILE; ++i) for (int c = 0; c < 4; ++c) out[i * 4 + c] = uint16_t(px[i][c] * s.full + 0.5f);
}

}  // namespace filters
