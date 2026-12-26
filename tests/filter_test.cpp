#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <algorithm>
#include <vector>
#include "../src/core/color.h"
#include "../src/core/filters.h"
using namespace filters;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static void go(const Filter& f, std::vector<int> v, std::vector<uint16_t>& px) {
    static Work w; w.v[SLIDERS] = 0x402060; w.v[SLIDERS + 1] = 0xffe0a0; if (f.panel == Filter::CURVE && v.empty()) for (int c = 0; c < CHANNELS; ++c) curve_reset(w.v + VALUES + c * (1 + KNOTS)); for (size_t i = 0; i < v.size(); ++i) w.v[i] = v[i];
    prepare(f, w); run(f, w, int(px.size() / 4), px.data(), px.data());
}
int main() {
    const Filter &tone = LIST[0], &levels = LIST[1];
    // A layer of every kind of pixel: premultiplied, alpha from nothing to full.
    std::vector<uint16_t> all; uint32_t seed = 1;
    for (int i = 0; i < 200000; ++i) {
        auto r = [&] { seed = seed * 1664525 + 1013904223; return seed >> 8; };
        const uint32_t a = i % 5 == 0 ? 0 : i % 5 == 1 ? 32768 : r() % 32769;
        for (int c = 0; c < 3; ++c) all.push_back(uint16_t(a ? r() % (a + 1) : 0));
        all.push_back(uint16_t(a));
    }
    for (int f = 0; f < COUNT; ++f) {
        std::vector<int> start, low, high;
        for (int i = 0; i < LIST[f].count; ++i) { const Slider& s = LIST[f].slider[i]; CHECK(s.min <= s.start && s.start <= s.max); start.push_back(s.start); low.push_back(s.min); high.push_back(s.max); }
        static Work n; for (size_t i = 0; i < start.size(); ++i) n.v[i] = start[i];
        if (LIST[f].panel == Filter::CURVE) for (int c = 0; c < CHANNELS; ++c) curve_reset(n.v + VALUES + c * (1 + KNOTS));
        prepare(LIST[f], n); auto px = all;
        if (f < 5) CHECK(n.same);
        if (n.same) { go(LIST[f], start, px); CHECK(px == all); }               // sliders in the middle: not one bit changes
        std::vector<std::vector<int>> sets{low, high};
        for (int i = 0; i < LIST[f].count; ++i) { auto v = start; v[i] = low[i]; sets.push_back(v); v[i] = high[i]; sets.push_back(v); v[i] = (start[i] + high[i]) / 2; sets.push_back(v); }
        for (auto& v : sets) {
            px = all; go(LIST[f], v, px); bool ok = true;
            for (size_t i = 0; i < px.size(); i += 4) { ok &= px[i + 3] == all[i + 3]; for (int c = 0; c < 3; ++c) ok &= px[i + c] <= px[i + 3]; }
            CHECK(ok);                                                          // alpha is kept, colour never exceeds it
        }
    }
    const int A = 32768;
    auto put = [&](uint32_t c, int a) { std::vector<uint16_t> p{uint16_t((c & 255) * a / 255.0 + .5), uint16_t((c >> 8 & 255) * a / 255.0 + .5), uint16_t((c >> 16 & 255) * a / 255.0 + .5), uint16_t(a)}; return p; };
    auto get = [&](const std::vector<uint16_t>& p) { uint32_t c = 0; for (int i = 2; i >= 0; --i) c = c << 8 | uint32_t(p[i] * 255.0 / p[3] + .5); return c; };
    double worst = 0; int off = 0;
    for (uint32_t c = 0; c < 0x1000000; c += 40009) for (int turn : {-150, -40, 30, 90, 180}) {
        auto p = put(c, A); go(tone, {turn, 0, 0}, p);
        const color::Lch was = color::to_lch(c), now = color::to_lch(get(p));
        worst = fmax(worst, fabs(was.l - now.l));
        const color::Lch want = color::fit({was.l, was.c, fmod(was.h + turn + 360, 360)}); const uint32_t w = color::from_lch(want), g = get(p);
        for (int s = 0; s < 24; s += 8) off = std::max(off, abs(int(w >> s & 255) - int(g >> s & 255)));
        // half transparent paint gets the same colour as solid paint
        auto h = put(c, A / 2); go(tone, {turn, 0, 0}, h); const uint32_t q = get(h);
        for (int s = 0; s < 24; s += 8) CHECK(abs(int(q >> s & 255) - int(g >> s & 255)) <= 1);
    }
    printf("hue turn: lightness moves at most %.4f; differs from the exact colour by at most %d of 255\n", worst, off);
    CHECK(worst < 0.005); CHECK(off <= 3);
    for (uint32_t c : {0x000000u, 0x808080u, 0xffffffu, 0x202020u}) { auto p = put(c, A); go(tone, {120, 100, 0}, p); CHECK(get(p) == c); }     // greys stay grey
    { auto p = put(0x3366cc, A); go(tone, {0, -100, 0}, p); const uint32_t g = get(p); CHECK((g >> 16) == (g & 255) && (g >> 8 & 255) == (g & 255)); }
    { auto p = put(0x3366cc, A); go(tone, {0, 0, 100}, p); CHECK(get(p) == 0xffffff); p = put(0x3366cc, A); go(tone, {0, 0, -100}, p); CHECK(get(p) == 0); }
    {   // Curves: through every point, smooth, clamped, straight when nothing was moved, damaged settings do no harm.
        int c[1 + KNOTS]; float t[4097]; curve_reset(c); CHECK(curve_is_straight(c)); curve_table(c, t, 4096); for (int i = 0; i <= 4096; ++i) CHECK(fabsf(t[i] - float(i) / 4096) < 1e-5f);
        const int pts[5] = {0, 60 << 8 | 30, 128 << 8 | 150, 200 << 8 | 230, 255 << 8 | 255}; c[0] = 5; memcpy(c + 1, pts, sizeof pts); curve_table(c, t, 255); for (int p : pts) CHECK(fabsf(t[p >> 8] - float(p & 255) / 255) < 1e-4f);
        curve_table(c, t, 4096); for (int i = 1; i < 4096; ++i) CHECK(fabsf(t[i + 1] - 2 * t[i] + t[i - 1]) < 1e-5f && t[i] >= 0 && t[i] <= 1);
        c[0] = 2; c[1] = 50 << 8 | 10; c[2] = 200 << 8 | 240; curve_table(c, t, 255); CHECK(t[0] == t[50] && fabsf(t[255] - 240 / 255.0f) < 1e-5f);
        for (int n : {0, 1, -5, 99}) { for (int i = 1; i <= KNOTS; ++i) c[i] = i * 7919 % 65536; c[0] = n; curve_table(c, t, 4096); for (int i = 0; i <= 4096; ++i) CHECK(t[i] >= 0 && t[i] <= 1); }
        static Work w; const Filter& f = LIST[2]; CHECK(f.panel == Filter::CURVE); for (int k = 0; k < CHANNELS; ++k) curve_reset(w.v + VALUES + k * (1 + KNOTS));
        w.v[VALUES + 1 + KNOTS + 1] = 255; w.v[VALUES + 1 + KNOTS + 2] = 255 << 8; prepare(f, w); auto p = put(0x402060, A); run(f, w, 1, p.data(), p.data()); CHECK(get(p) == 0xbf2060);       // red turned over, the others as they were
    }
    for (int v = 0; v < 256; ++v) {
        auto p = put(uint32_t(v * 0x010101), A); go(levels, {50, 0, 200}, p);
        const int want = int(fmin(1, fmax(0, (v - 50) / 150.0)) * 255 + .5); CHECK(abs(int(get(p) & 255) - want) <= 1);
        p = put(uint32_t(v * 0x010101), A); go(levels, {0, 50, 255}, p); CHECK(abs(int(get(p) & 255) - int(pow(v / 255.0, pow(10, -.5)) * 255 + .5)) <= (v < 3 ? 6 : 1));
    }
    // The other filters, by what they promise.
    const Filter &bal = LIST[3], &vib = LIST[4], &grad = LIST[5], &step = LIST[6], &thr = LIST[7], &inv = LIST[8];
    for (uint32_t c = 0; c < 0x1000000; c += 100003) {
        const color::Lch was = color::to_lch(c);
        auto p = put(c, A); go(bal, {70, -30, 20}, p); CHECK(fabs(color::to_lch(get(p)).l - was.l) < 0.006);
        p = put(c, A); go(vib, {80}, p); const color::Lch v = color::to_lch(get(p)); CHECK(fabs(v.l - was.l) < 0.006 && v.c >= was.c - 0.004);
        p = put(c, A); go(vib, {-100}, p); CHECK(color::to_lch(get(p)).c <= was.c + 0.004);
        p = put(c, A); go(inv, {100}, p); CHECK(get(p) == 0xffffff - c); go(inv, {100}, p); CHECK(get(p) == c);
        p = put(c, A); go(thr, {128}, p); if (fabs(was.l * 255 - 128) > 1) CHECK(get(p) == (was.l * 255 > 128 ? 0xffffffu : 0u));
        p = put(c, A); go(step, {2}, p); uint32_t want = 0; for (int s = 0; s < 24; s += 8) want |= ((c >> s & 255) >= 128 ? 255u : 0u) << s; CHECK(get(p) == want);
        p = put(c, A); go(grad, {0, 0}, p); CHECK(get(p) == c);
    }
    { auto p = put(0, A); go(grad, {100, 0}, p); CHECK(get(p) == 0x402060); p = put(0xffffff, A); go(grad, {100, 0}, p); const uint32_t g = get(p); for (int s = 0; s < 24; s += 8) CHECK(abs(int(g >> s & 255) - int(0xffe0a0 >> s & 255)) <= 1); }
    { auto p = put(0xa06060, A); go(bal, {100, 0, 0}, p); CHECK((get(p) >> 16) > 0xa0); p = put(0x808080, A); go(bal, {0, 0, 100}, p); CHECK((get(p) & 255) > (get(p) >> 16)); }
    { auto p = put(0x808080, A); go(levels, {254, 0, 1}, p); CHECK(get(p) == 0); }       // points the wrong way round
    for (int f = 0; f < COUNT; ++f) {
        std::vector<uint16_t> px; for (int i = 0; i < 6; ++i) px.insert(px.end(), all.begin(), all.end());
        LARGE_INTEGER q, a, z; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&a); { std::vector<int> v{33, 20, f == 1 ? 220 : 10}; v.resize(size_t(LIST[f].count)); go(LIST[f], v, px); }; QueryPerformanceCounter(&z);
        printf("%s: %.0f ns a pixel\n", LIST[f].id, (z.QuadPart - a.QuadPart) * 1e9 / q.QuadPart / (px.size() / 4));
    }
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
