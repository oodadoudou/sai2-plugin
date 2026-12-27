#include <stdio.h>
#include <string.h>
#include <map>
#include "../src/core/goods.h"
using namespace goods;
static int checks, failed;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

int main() {
    std::vector<uint32_t> px(300 * 400);
    for (int shape = 0; shape < 5; ++shape) {
        for (int y = 0; y < 400; ++y) for (int x = 0; x < 300; ++x) {
            bool on = shape == 0;
            if (shape == 1) on = hypotf(float(x) - 150, float(y) - 120) < 90 || (abs(x - 150) < 40 && y > 120 && y < 380);
            if (shape == 2) on = hypotf(float(x) - 80, float(y) - 100) < 50 || hypotf(float(x) - 230, float(y) - 300) < 40;
            if (shape == 3) on = hypotf(float(x) - 150, float(y) - 200) < 130 && hypotf(float(x) - 150, float(y) - 200) > 90;
            px[size_t(y * 300 + x)] = on ? 0xff4080c0 : 0;
        }
        Area a;
        const auto p = outline(px.data(), 300, 400, 95, 2.5f, &a);
        CHECK(p.size() > 20 && p.size() < 900);
        float s = 0, low = 1e9f, high = -1e9f;
        for (size_t i = 0; i < p.size(); ++i) { const P2 q = p[i], r = p[(i + 1) % p.size()]; s += q.x * r.y - r.x * q.y; low = std::min(low, q.y); high = std::max(high, q.y); }
        CHECK(s > 0 && fabsf(high - low - 100) < 3.0f);
        if (fabsf(high - low - 100) >= 3) printf("  shape %d: %g high, %zu points\n", shape, double(high - low), p.size());
        const auto f = fill(p);
        float sum = 0;
        for (size_t i = 0; i < f.size(); i += 3) { const P2 b = p[f[i]], c = p[f[i + 1]], d = p[f[i + 2]]; const float k = (c.x - b.x) * (d.y - b.y) - (c.y - b.y) * (d.x - b.x); CHECK(k >= 0); sum += k; }
        CHECK(fabsf(sum / s - 1) < 0.002f);
        for (int kind = 0; kind < KINDS; ++kind) for (int size = 0; size < SIZES; ++size) for (int pose = 0; pose < poses(kind); ++pose) for (int crop = 0; crop < 3; ++crop) {
            if (size && SIZE[kind][size].w <= 0) continue;
            Order o; o.kind = kind; o.size = size; o.pose = pose; o.crop = crop;
            const Thing t = make(o, px.data(), 300, 400);
            CHECK(!t.tri.empty() && t.tri.size() % 3 == 0 && t.clear.size() % 3 == 0 && t.fit.w > 0 && t.fit.h > 0);
            bool good = true, facing = true;
            for (const Point& q : t.p) good &= std::isfinite(q.p.x) && std::isfinite(q.p.y) && std::isfinite(q.p.z) && fabsf(clay::length(q.n) - 1) < 1e-3f && std::isfinite(q.u) && std::isfinite(q.v);
            size_t wrong = 0, faces = 0;
            for (const auto* list : {&t.tri, &t.clear}) for (size_t i = 0; i + 2 < list->size(); i += 3) {
                const uint32_t x = (*list)[i], y = (*list)[i + 1], z = (*list)[i + 2];
                if (x >= t.p.size() || y >= t.p.size() || z >= t.p.size()) { good = false; continue; }
                const V n = clay::cross(t.p[y].p - t.p[x].p, t.p[z].p - t.p[x].p);
                if (clay::length(n) < 1e-5f) continue;
                ++faces;
                if (clay::dot(n, t.p[x].n + t.p[y].n + t.p[z].n) < 0) ++wrong;
            }
            facing = wrong * 25 < faces;
            CHECK(good); CHECK(facing); if (!good) { printf("  bad: kind %d pose %d shape %d\n", kind, pose, shape); for (size_t i = 0; i < t.p.size(); ++i) { const Point& q = t.p[i]; if (!(fabsf(clay::length(q.n) - 1) < 1e-3f && std::isfinite(q.p.x + q.p.y + q.p.z + q.u + q.v))) { printf("   at %zu of %zu: %g %g %g  n %g %g %g uv %g %g s %g\n", i, t.p.size(), double(q.p.x), double(q.p.y), double(q.p.z), double(q.n.x), double(q.n.y), double(q.n.z), double(q.u), double(q.v), double(q.stuff)); break; } } }
            if (!facing) printf("  kind %d pose %d: %zu of %zu faces look the wrong way\n", kind, pose, wrong, faces);
        }
    }
    {
        const uint32_t c[] = {0xffe0a030, 0xff8a6420, 0xfff6d060, 0xff3050c0, 0xffffffff, 0xff101010, 0x00e0a030, 0xffc04040};
        const auto m = like(c, 8, 1, 0xe0a030);
        CHECK(m[0] == 255 && m[1] > 200 && m[2] > 150 && m[3] == 0 && m[4] == 0 && m[5] == 0 && m[6] == 0 && m[7] == 0);
        const auto g = like(c, 8, 1, 0xffffff);
        CHECK(g[4] == 255 && g[0] == 0 && g[5] == 0);
    }
    {
        const int w = 200, h = 160;
        std::vector<uint32_t> c(size_t(w * h), 0xfff4efe6);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { if (x >= 40 && x < 42) c[size_t(y * w + x)] = 0xff202020; if (x >= 100 && x < 160 && y >= 40 && y < 120) c[size_t(y * w + x)] = 0xff202020; }
        const auto m = lines(c.data(), w, h);
        CHECK(m[size_t(80 * w + 40)] > 240 && m[size_t(80 * w + 41)] > 240);
        CHECK(m[size_t(80 * w + 20)] == 0 && m[size_t(80 * w + 130)] == 0 && m[size_t(80 * w + 180)] == 0);
        for (uint32_t& p : c) p &= 0xffffff;
        const auto none = lines(c.data(), w, h);
        CHECK(std::all_of(none.begin(), none.end(), [](uint8_t v) { return v == 0; }));
    }
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
