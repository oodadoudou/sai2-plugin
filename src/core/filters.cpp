#include "filters.h"
#include <math.h>
#include <string.h>
#include <algorithm>

namespace filters {
namespace {

float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// sRGB curve both ways, by table: a layer has millions of pixels.
struct Curves {
    enum { N = 16384 };
    float linear[N + 2], srgb[N + 2];
    Curves() {
        for (int i = 0; i <= N + 1; ++i) {
            const double v = double(std::min<int>(i, N)) / N;
            linear[i] = float(v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4));
            srgb[i] = float(v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - 0.055);
        }
    }
};
const Curves curves;

float look_up(const float* t, int n, float v) {
    const float x = clamp01(v) * float(n);
    const int i = std::min(int(x), n - 1);
    return t[i] + (t[i + 1] - t[i]) * (x - float(i));
}

void lab_to_linear(float l, float a, float b, float* out) {
    const float x = l + 0.3963377774f * a + 0.2158037573f * b, y = l - 0.1055613458f * a - 0.0638541728f * b, z = l - 0.0894841775f * a - 1.2914855480f * b;
    const float p = x * x * x, q = y * y * y, r = z * z * z;
    out[0] = 4.0767416621f * p - 3.3077115913f * q + 0.2309699292f * r;
    out[1] = -1.2684380046f * p + 2.6097574011f * q - 0.3413193965f * r;
    out[2] = -0.0041960863f * p - 0.7034186147f * q + 1.7076147010f * r;
}
bool shows(const float* c) {
    for (int i = 0; i < 3; ++i) if (c[i] < -0.0002f || c[i] > 1.0005f) return false;
    return true;
}

// Hue, strength and lightness in OKLCH: turning the hue leaves the lightness where it was.
void tone_prepare(Work& w) {
    const double turn = w.v[0] * 3.14159265358979323846 / 180;
    w.same = !w.v[0] && !w.v[1] && !w.v[2];
    w.f[0] = float(cos(turn));
    w.f[1] = float(sin(turn));
    w.f[2] = 1 + w.v[1] / 100.0f;
    w.f[3] = w.v[2] / 100.0f;
}
void tone(const Work& w, float* rgb) {
    float c[3];
    for (int i = 0; i < 3; ++i) c[i] = look_up(curves.linear, Curves::N, rgb[i]);
    const float x = cbrtf(0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2]), y = cbrtf(0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2]), z = cbrtf(0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2]);
    float l = 0.2104542553f * x + 0.7936177850f * y - 0.0040720468f * z;
    float a = 1.9779984951f * x - 2.4285922050f * y + 0.4505937099f * z, b = 0.0259040371f * x + 0.7827717662f * y - 0.8086757660f * z;
    if (a * a + b * b < 1e-7f) a = b = 0;           // greys have no hue; rounding must not invent one
    const float ta = (a * w.f[0] - b * w.f[1]) * w.f[2], tb = (a * w.f[1] + b * w.f[0]) * w.f[2];
    l = clamp01(w.f[3] > 0 ? l + (1 - l) * w.f[3] : l * (1 + w.f[3]));
    if (l <= 0 || l >= 1) { for (int i = 0; i < 3; ++i) rgb[i] = l > 0; return; }
    lab_to_linear(l, ta, tb, c);
    if (!shows(c)) {                                // a screen cannot show it: less colour, same lightness
        float low = 0, high = 1;
        for (int i = 0; i < 12; ++i) {
            const float mid = (low + high) / 2;
            lab_to_linear(l, ta * mid, tb * mid, c);
            (shows(c) ? low : high) = mid;
        }
        lab_to_linear(l, ta * low, tb * low, c);
    }
    for (int i = 0; i < 3; ++i) rgb[i] = look_up(curves.srgb, Curves::N, c[i]);
}

// Black point, middle, white point.
void levels_prepare(Work& w) {
    w.same = w.v[0] == 0 && w.v[1] == 0 && w.v[2] == 255;
    const double black = w.v[0], white = std::max(w.v[2], w.v[0] + 1), bend = pow(10, -w.v[1] / 100.0);
    for (int i = 0; i <= 4096; ++i) w.curve[i] = float(pow(std::min(1.0, std::max(0.0, (i / 4096.0 * 255 - black) / (white - black))), bend));
}
void levels(const Work& w, float* rgb) { for (int i = 0; i < 3; ++i) rgb[i] = look_up(w.curve, 4096, rgb[i]); }

}  // namespace

const Filter LIST[] = {
    {L"保明度调色 ...", L"保明度调色", "plugin.tone", 3, {{L"色相 :", -180, 0, 180}, {L"鲜艳度 :", -100, 0, 100}, {L"明度 :", -100, 0, 100}}, tone_prepare, tone},
    {L"色阶 ...", L"色阶", "plugin.levels", 3, {{L"暗部 :", 0, 0, 254}, {L"中间调 :", -100, 0, 100}, {L"亮部 :", 1, 255, 255}}, levels_prepare, levels},
};
const int COUNT = sizeof LIST / sizeof *LIST;

void prepare(const Filter& f, Work& w) {
    for (int i = 0; i < f.count; ++i) w.v[i] = std::min(f.slider[i].max, std::max(f.slider[i].min, w.v[i]));
    f.prepare(w);
}

void run(const Filter& f, const Work& w, int count, uint16_t* dst, const uint16_t* src) {
    if (w.same) { if (dst != src) memmove(dst, src, size_t(count) * 8); return; }
    uint64_t last = 0, out = 0;                     // neighbours are often equal: flat areas
    for (int i = 0; i < count; ++i, src += 4, dst += 4) {
        uint64_t now;
        memcpy(&now, src, 8);
        if (now != last) {
            last = now;
            uint16_t p[4];
            memcpy(p, &now, 8);
            const float a = p[3];
            if (!p[3]) out = 0;
            else {
                float rgb[3] = {clamp01(p[2] / a), clamp01(p[1] / a), clamp01(p[0] / a)};
                f.color(w, rgb);
                for (int c = 0; c < 3; ++c) p[2 - c] = uint16_t(clamp01(rgb[c]) * a + 0.5f);
                memcpy(&out, p, 8);
            }
        }
        memcpy(dst, &out, 8);
    }
}

}  // namespace filters
