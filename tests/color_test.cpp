#include <stdio.h>
#include <math.h>
#include <windows.h>
#include <algorithm>
#include <vector>
#include "../src/core/color.h"
#include "../src/core/pigment.h"
#include "../src/core/theme.h"
using namespace color;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static double lin(int v) { double c = v / 255.0; return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
static bool near_(double a, double b, double e) { return fabs(a - b) <= e; }
int main() {
    // Published OKLab values: white, red, green, blue.
    Lch w = to_lch(0xffffff), r = to_lch(0xff0000), g = to_lch(0x00ff00), b = to_lch(0x0000ff);
    CHECK(near_(w.l, 1, 1e-4) && w.c == 0);
    CHECK(near_(r.l, 0.62796, 1e-4) && near_(r.c, 0.25768, 1e-4) && near_(r.h, 29.23, 0.02));
    CHECK(near_(g.l, 0.86644, 1e-4) && near_(g.c, 0.29483, 1e-4) && near_(g.h, 142.50, 0.02));
    CHECK(near_(b.l, 0.45201, 1e-4) && near_(b.c, 0.31321, 1e-4) && near_(b.h, 264.05, 0.02));
    for (uint32_t c = 0; c < 0x1000000; c += 977) {             // there and back is exact, and inside sRGB
        const Lch v = to_lch(c);
        CHECK(from_lch(v) == c); CHECK(in_gamut(v));
        const int R = c >> 16, G = c >> 8 & 255, B = c & 255;
        CHECK(abs(gray(c, OKLAB_L) - int(v.l * 255 + 0.5)) <= 1);
        const double y = 0.2126 * lin(R) + 0.7152 * lin(G) + 0.0722 * lin(B), s = y <= 0.0031308 ? y * 12.92 : 1.055 * pow(y, 1 / 2.4) - 0.055;
        CHECK(abs(gray(c, LINEAR_Y) - int(s * 255 + 0.5)) <= 1);
    }
    for (int v = 0; v < 256; ++v) CHECK(abs(gray(uint32_t(v * 0x010101), LINEAR_Y) - v) <= 1);    // greys stay as they are
    CHECK(gray(0, OKLAB_L) == 0 && gray(0xffffff, OKLAB_L) == 255 && gray(0xffffff, LINEAR_Y) == 255);
    // Turning the hue must not move the lightness: the reason for the whole wheel.
    double worst = 0; int worst_gray = 0;
    for (uint32_t c : {0x878ac2u, 0xff0000u, 0x204060u, 0xf0e0a0u, 0x101010u, 0x30ff80u}) {
        const Lch v = to_lch(c); const int gr = gray(c, OKLAB_L);
        for (int h = 0; h < 360; ++h) {
            const Lch f = fit({v.l, v.c, double(h)}); const uint32_t out = from_lch(f);
            CHECK(in_gamut(f)); CHECK(f.l == v.l);
            worst = fmax(worst, fabs(to_lch(out).l - v.l)); worst_gray = std::max(worst_gray, abs(gray(out, OKLAB_L) - gr));
        }
    }
    printf("hue turn: lightness moves at most %.5f, grey at most %d of 255\n", worst, worst_gray);
    CHECK(worst < 0.005); CHECK(worst_gray <= 1);
    for (int l = 1; l < 20; ++l) for (int h = 0; h < 360; h += 7) { const double m = max_chroma(l / 20.0, h); CHECK(in_gamut({l / 20.0, m, double(h)})); CHECK(!in_gamut({l / 20.0, m + 0.004, double(h)})); }
    CHECK(max_chroma(0, 10) == 0 && max_chroma(1, 10) == 0);
    for (int i = 0; i <= 20; ++i) for (int j = 1; j <= 20; ++j) {     // triangle
        double p, wh, s = 0, v = 0; sv_to_weights(i / 20.0, j / 20.0, &p, &wh); weights_to_sv(p, wh, &s, &v);
        CHECK(p >= 0 && wh >= 0 && p + wh <= 1.0000001); CHECK(near_(s, i / 20.0, 1e-9) && near_(v, j / 20.0, 1e-9));
    }
    { double s = 0.5, v = 0.5; weights_to_sv(-1, -1, &s, &v); CHECK(v == 0 && s == 0.5); weights_to_sv(2, 2, &s, &v); CHECK(v == 1 && s == 0.5); }
    // Speed on a noisy 1952 x 1242 view, the size on the user's screen.
    std::vector<uint32_t> px(1952 * 1242); uint32_t seed = 1; 
    for (Gray how : {OKLAB_L, LINEAR_Y}) {
        for (auto& x : px) x = seed = seed * 1664525 + 1013904223;
        LARGE_INTEGER f, a, z; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); gray_pixels(px.data(), px.size(), how); QueryPerformanceCounter(&z);
        printf("grey %d: %.1f ms\n", how, (z.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart); CHECK(px[5] >> 24 == 255);
    }
    {
        const auto apart = [](uint32_t a, uint32_t b) { int most = 0; for (int k = 0; k < 24; k += 8) most = std::max(most, abs(int(a >> k & 255) - int(b >> k & 255))); return most; };
        const uint32_t some[] = {0, 0xffffff, 0x808080, 0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0x0a3f9e, 0xf7d117, 0xe8873a, 0x4a78c8, 0x101010, 0xf0a08c};
        for (int way = 0; way < pigment::WAYS; ++way) for (uint32_t p : some) {
            for (uint32_t q : some) {
                CHECK(pigment::mix(p, q, 0, way) == p && pigment::mix(p, q, 1, way) == q && pigment::mix(p, q, -3, way) == p && pigment::mix(p, q, 9, way) == q);
                for (int i = 0; i <= 1000; ++i) {
                    const uint32_t c = pigment::mix(p, q, i / 1000.0, way);
                    CHECK(c <= 0xffffff);
                    for (double step : {-1e-9, 1e-9}) CHECK(apart(c, pigment::mix(p, q, i / 1000.0 + step, way)) <= 1);
                }
                if (way != pigment::OIL) CHECK(apart(pigment::mix(p, q, 0.3, way), pigment::mix(q, p, 0.7, way)) <= 1);
            }
            CHECK(pigment::mix(p, p, 0.5, way) == p);
        }
        const auto hue_of = [](int way, double t) { return to_lch(pigment::mix(0x0a3f9e, 0xf7d117, t, way)).h; };
        CHECK(hue_of(pigment::OIL, 0.5) > 110 && hue_of(pigment::OIL, 0.5) < 160);
        CHECK(hue_of(pigment::WATER, 0.5) > 110 && hue_of(pigment::WATER, 0.5) < 175);
        const auto l = [](uint32_t a, uint32_t b, int way) { return to_lch(pigment::mix(a, b, 0.5, way)).l; };
        CHECK(l(0xd8232a, 0x1c49a8, pigment::WATER) < l(0xd8232a, 0x1c49a8, pigment::INK));
        CHECK(l(0xd8232a, 0x1c49a8, pigment::INK) < l(0xd8232a, 0x1c49a8, pigment::LIGHT));
        CHECK(pigment::mix(0x000000, 0xffffff, 0.5, pigment::LIGHT) == 0xbcbcbc);
        LARGE_INTEGER f, a, z; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); uint32_t sum = 0;
        for (int i = 0; i < 1000; ++i) sum += pigment::mix(0x0a3f9e, 0xf7d117, i / 999.0, pigment::OIL);
        QueryPerformanceCounter(&z); printf("1000 mixed colours: %.2f ms (%u)\n", (z.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart, sum);
    }
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
