#include "mock.h"
#include <math.h>
#include <algorithm>

namespace mock {
namespace {
struct V { float x, y, z; };
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V unit(V a) { return a * (1 / std::max(1e-9f, sqrtf(dot(a, a)))); }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float box(V p, V b, float r) {
    const V q = {fabsf(p.x) - b.x + r, fabsf(p.y) - b.y + r, fabsf(p.z) - b.z + r}, o = {std::max(q.x, 0.0f), std::max(q.y, 0.0f), std::max(q.z, 0.0f)};
    return sqrtf(dot(o, o)) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f) - r;
}
float can(V p, float radius, float half, float r) { const float a = hypotf(p.x, p.z) - radius + r, b = fabsf(p.y) - half + r; return hypotf(std::max(a, 0.0f), std::max(b, 0.0f)) + std::min(std::max(a, b), 0.0f) - r; }

struct Scene {
    const Shot& s;
    const uint32_t* px;
    int pw, ph;
    float wide, high;           // half the size of the printed part
    float floor_;
    Scene(const Shot& s_, const uint32_t* p, int w, int h) : s(s_), px(p), pw(w), ph(h) {
        const float a = float(w) / float(h);
        auto fit = [&](float side, float least, float most) { const float q = std::min(std::max(a, least), most); wide = side * std::min(1.0f, q); high = side * std::min(1.0f, 1 / q); };
        switch (s.kind) {
        case CUSHION: fit(1.3f, 0.7f, 1.45f); break;
        case PHONE: wide = 0.64f; high = 1.32f; break;
        case STAND: fit(1.25f, 0.4f, 1.3f); break;
        case FRAMED: fit(1.3f, 0.35f, 2.2f); break;
        default: wide = high = 1.2f;
        }
        floor_ = s.kind == MUG ? -1.15f : s.kind == CUSHION ? -high * 0.93f : s.kind == BADGE ? -1.2f : s.kind == PHONE ? -high : -high - 0.12f;
    }
    float map(V p) const {
        switch (s.kind) {
        case MUG: {
            const float wall = std::max(can(p, 1, 1.15f, 0.04f), -can(p - V{0, 0.12f, 0}, 0.9f, 1.15f, 0.05f));
            const float ring = hypotf(p.x - 1.0f, p.y * 0.86f) - 0.55f, handle = std::max(hypotf(ring, p.z * 0.8f) - 0.11f, -(hypotf(p.x, p.z) - 0.95f));
            const float k = 0.08f, h = std::max(k - fabsf(wall - handle), 0.0f) / k;
            return std::min(wall, handle) - h * h * k * 0.25f;
        }
        case CUSHION: {
            const float u = p.x / wide, v = p.y / high, m = std::max(fabsf(u), fabsf(v));
            // The seams are drawn in between the corners.
            const float pull = 1 + 0.07f * (1 - u * u) * (fabsf(v) > fabsf(u) ? 1.0f : 0.0f) + 0.07f * (1 - v * v) * (fabsf(u) >= fabsf(v) ? 1.0f : 0.0f), e = m * pull;
            if (e > 1.1f) return std::max((e - 1) * std::min(wide, high) * 0.7f, fabsf(p.z) - 0.5f);
            const float a = clamp01(1 - u * u * pull * pull), b = clamp01(1 - v * v * pull * pull), t = 0.46f * powf(a * b, 0.42f) + 0.012f;
            return std::max((fabsf(p.z) - t) * 0.45f, (e - 1) * std::min(wide, high) * 0.7f);
        }
        case BADGE: {
            const float r = hypotf(p.x, p.y), dome = sqrtf(r * r + (p.z + 3.1f) * (p.z + 3.1f)) - 3.38f;     // a cap of a large ball
            const float a = dome + 0.03f, b = r - 1.17f, front = hypotf(std::max(a, 0.0f), std::max(b, 0.0f)) + std::min(std::max(a, b), 0.0f) - 0.03f;
            return std::max(front, -p.z - 0.1f);
        }
        case PHONE: {
            float d = box(p, {wide, high, 0.075f}, 0.07f);
            d = std::max(d, in_round(p.x, p.y, wide, high, 0.17f));
            const V q = p - V{-wide + 0.27f, high - 0.3f, 0.09f};
            return std::min(d, std::max(box(q, {0.21f, 0.23f, 0.03f}, 0.03f), in_round(q.x, q.y, 0.21f, 0.23f, 0.08f)));
        }
        case STAND: return std::min(box(p, {wide, high, 0.03f}, 0.01f), can(p - V{0, -high - 0.06f, 0}, std::max(0.45f, wide * 0.8f), 0.045f, 0.02f));
        default: {
            const float outer = box(p, {wide + 0.2f, high + 0.2f, 0.09f}, 0.015f), inner = box(p - V{0, 0, 0.09f}, {wide + 0.1f, high + 0.1f, 0.06f}, 0);
            return std::max(outer, -inner);
        }
        }
    }
    static float in_round(float x, float y, float a, float b, float r) { const float dx = fabsf(x) - a + r, dy = fabsf(y) - b + r; return hypotf(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - r; }

    // The picture between pixels; u, v 0..1 from the top left. Beyond the edge: nothing.
    void picture(float u, float v, float* c) const {        // c: r, g, b, alpha
        c[3] = 0;
        if (u < 0 || v < 0 || u > 1 || v > 1) return;
        const float x = std::min(std::max(u * float(pw) - 0.5f, 0.0f), float(pw) - 1.001f), y = std::min(std::max(v * float(ph) - 0.5f, 0.0f), float(ph) - 1.001f);
        const int ix = std::max(0, int(x)), iy = std::max(0, int(y)), dx = pw > 1, dy = ph > 1 ? pw : 0;
        const float fx = x - float(ix), fy = y - float(iy), k[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
        const uint32_t* p = px + size_t(iy) * size_t(pw) + size_t(ix);
        const uint32_t q[4] = {p[0], p[dx], p[dy], p[dy + dx]};
        float o[4] = {};
        for (int i = 0; i < 4; ++i) { const float a = float(q[i] >> 24) / 255 * k[i]; o[0] += float(q[i] >> 16 & 255) * a; o[1] += float(q[i] >> 8 & 255) * a; o[2] += float(q[i] & 255) * a; o[3] += a; }
        if (o[3] > 0) for (int i = 0; i < 3; ++i) c[i] = o[i] / o[3] / 255;
        c[3] = o[3];
    }
    // Fills a place of a x b, cutting off what is too much; or fits into it.
    void placed(float x, float y, float a, float b, bool cut, float* c) const {
        const float shape = float(pw) / float(ph), k = cut == (shape > a / b) ? b : a / shape;       // half the picture's height there
        picture(x / (k * shape) / 2 + 0.5f, 0.5f - y / k / 2, c);
    }
    void look(V p, V n, float* c, float* gloss) const {
        const float base[3] = {float(s.color >> 16 & 255) / 255, float(s.color >> 8 & 255) / 255, float(s.color & 255) / 255};
        float t[4] = {0, 0, 0, 0};
        for (int i = 0; i < 3; ++i) c[i] = base[i];
        *gloss = 0.35f;
        switch (s.kind) {
        case MUG: {
            const float r = hypotf(p.x, p.z);
            if (r > 0.985f && r < 1.02f && fabsf(n.y) < 0.5f && fabsf(p.y) < 1.1f) {
                float a = atan2f(p.z, -p.x) - 1.5707963f;        // 0 across from... the front; the handle is at a quarter turn
                if (a < -3.14159265f) a += 6.2831853f;
                placed(a, p.y, 2.6f, 1.05f, false, t);
            }
            break;
        }
        case CUSHION: if (p.z > 0) { placed(p.x, p.y, wide * 0.99f, high * 0.99f, true, t); } *gloss = 0; break;
        case BADGE: if (p.z > -0.02f && n.z > 0.2f) placed(p.x, p.y, 1.2f, 1.2f, true, t); *gloss = 0.45f; break;
        case PHONE: {
            const V q = p - V{-wide + 0.27f, high - 0.3f, 0};
            if (p.z > 0.082f && fabsf(q.x) < 0.22f && fabsf(q.y) < 0.24f) {
                const float lens = std::min(hypotf(q.x + 0.09f, q.y - 0.1f), std::min(hypotf(q.x + 0.09f, q.y + 0.1f), hypotf(q.x - 0.09f, q.y)));
                const float k = lens < 0.035f ? 0.02f : lens < 0.07f ? 0.09f : 0.2f;
                c[0] = c[1] = c[2] = k; *gloss = 0.8f;
                return;
            }
            if (p.z > 0 && n.z > 0.1f) placed(p.x, p.y, wide, high, true, t);
            break;
        }
        case STAND: if (fabsf(n.z) > 0.7f && p.y > -high) { placed(n.z > 0 ? p.x : -p.x, p.y, wide * 0.97f, high * 0.97f, false, t); if (n.z < 0) { t[0] = t[1] = t[2] = 0.95f; } } *gloss = 0.8f; break;
        default:
            if (n.z > 0.7f && fabsf(p.x) < wide + 0.1f && fabsf(p.y) < high + 0.1f) { c[0] = c[1] = c[2] = 0.97f; placed(p.x, p.y, wide, high, true, t); if (fabsf(p.x) > wide || fabsf(p.y) > high) t[3] = 0; *gloss = 0.12f; }
        }
        for (int i = 0; i < 3; ++i) c[i] += (t[i] - c[i]) * t[3];
    }
    // The clear plate of the stand is only there where the picture is, a little further out.
    bool plate(V p, float* solid) const {
        *solid = 0;
        float c[4];
        for (int i = 0; i < 12; ++i) {
            const float a = float(i) * 0.5235988f, r = i & 1 ? 0.035f : 0.06f;
            placed(p.x + cosf(a) * r, p.y + sinf(a) * r, wide * 0.97f, high * 0.97f, false, c);
            if (c[3] > 0.3f) { placed(p.x, p.y, wide * 0.97f, high * 0.97f, false, c); *solid = c[3]; return true; }
        }
        return false;
    }
    void ray(V o, V d, float* c) const {
        const float bg[3] = {float(s.back >> 16 & 255) / 255, float(s.back >> 8 & 255) / 255, float(s.back & 255) / 255}, up = 1.06f - 0.16f * clamp01(0.5f - d.y * 1.4f);
        for (int i = 0; i < 3; ++i) c[i] = std::min(1.0f, bg[i] * up);
        const V light = unit({-0.45f, 0.75f, 0.7f});
        // Where it stands, or the wall it hangs on: only a soft shadow shows.
        const bool wall = s.kind == FRAMED;
        const float at = wall ? (-0.1f - o.z) / d.z : (floor_ - o.y) / d.y;
        if (at > 0) {
            const V p = o + d * at;
            float shade = 0;
            for (int i = 1; i <= 5; ++i) { const float t = 0.09f * float(i * i); shade += clamp01(1 - map(p + light * t) / (0.12f + 0.35f * t)) * 0.2f; }
            const float k = 1 - 0.42f * shade;
            for (int i = 0; i < 3; ++i) c[i] *= k;
        }
        const float b = dot(o, d), inside = b * b - dot(o, o) + 5.5f;       // a ball around everything
        if (inside < 0) return;
        float t = std::max(0.0f, -b - sqrtf(inside));
        const float end = -b + sqrtf(inside);
        float through = 1;
        for (int i = 0; i < 160 && t < end; ++i) {
            const V p = o + d * t;
            const float m = map(p);
            if (m > 0.0015f) { t += std::max(m * 0.9f, 0.001f); continue; }
            const float e = 0.004f;
            const V n = unit(V{map(p + V{e, 0, 0}) - map(p - V{e, 0, 0}), map(p + V{0, e, 0}) - map(p - V{0, e, 0}), map(p + V{0, 0, e}) - map(p - V{0, 0, e})});
            float col[3], gloss;
            look(p, n, col, &gloss);
            float cover = 1;
            if (s.kind == STAND) {
                float solid = 0;
                if (p.y > -high + 0.001f && fabsf(p.x) < wide + 0.02f && fabsf(p.z) < 0.04f) { if (!plate(p, &solid)) { t += 0.07f / std::max(0.2f, fabsf(d.z)); continue; } cover = std::max(solid, 0.18f); }
                else cover = 0.35f;
            }
            const float open = clamp01(map(p + n * 0.12f) / 0.12f) * 0.35f + 0.65f, lit = clamp01(dot(n, light)), sky = 0.5f + 0.5f * n.y;
            const float shade = open * (0.52f + 0.13f * sky) + 0.42f * lit;
            const V half = unit(light - d);
            const float shine = powf(clamp01(dot(n, half)), 70) * gloss + powf(1 - clamp01(-dot(n, d)), 5) * gloss * 0.35f;
            for (int k = 0; k < 3; ++k) c[k] += (std::min(1.0f, col[k] * shade + shine) - c[k]) * cover * through;
            through *= 1 - cover;
            if (through < 0.02f) return;
            t += 0.08f / std::max(0.2f, fabsf(d.z));        // on through the clear plate
        }
    }
};
}  // namespace

void render(const Shot& s, const uint32_t* px, int pw, int ph, int w, int h, int from, int to, bool fine, uint32_t* out) {
    const Scene scene(s, px, pw, ph);
    const float cy = cosf(s.yaw), sy = sinf(s.yaw), cp = cosf(s.pitch), sp = sinf(s.pitch), away = 7.0f;
    const V eye = {sy * cp * away, sp * away, cy * cp * away}, ahead = unit(eye * -1), right = unit(cross(ahead, {0, 1, 0})), up = cross(right, ahead);
    const float size = 0.53f / std::max(0.2f, s.zoom) / float(std::min(w, h));
    for (int y = from; y < to; ++y) for (int x = 0; x < w; ++x) {
        float sum[3] = {};
        const int n = fine ? 4 : 1;
        for (int i = 0; i < n; ++i) {
            static const float AT[4][2] = {{0.125f, 0.375f}, {0.625f, 0.125f}, {0.875f, 0.625f}, {0.375f, 0.875f}};
            const float u = (float(x) + (fine ? AT[i][0] : 0.5f) - float(w) / 2) * size, v = (float(h) / 2 - float(y) - (fine ? AT[i][1] : 0.5f)) * size;
            float c[3];
            scene.ray(eye, unit(ahead + right * u + up * v), c);
            for (int k = 0; k < 3; ++k) sum[k] += c[k];
        }
        uint32_t c = 0;
        for (float f : sum) c = c << 8 | uint32_t(clamp01(f / float(n)) * 255 + 0.5f);
        out[size_t(y) * size_t(w) + size_t(x)] = c;
    }
}
}  // namespace mock
