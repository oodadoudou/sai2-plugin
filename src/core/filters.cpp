#include "filters.h"
#include "lut.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include "color_math.h"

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

}  // namespace
Lab to_lab(const float* rgb) {
    float c[3];
    for (int i = 0; i < 3; ++i) c[i] = look_up(curves.linear, Curves::N, rgb[i]);
    const float x = cbrtf(0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2]), y = cbrtf(0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2]), z = cbrtf(0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2]);
    Lab v{0.2104542553f * x + 0.7936177850f * y - 0.0040720468f * z, 1.9779984951f * x - 2.4285922050f * y + 0.4505937099f * z, 0.0259040371f * x + 0.7827717662f * y - 0.8086757660f * z};
    if (v.a * v.a + v.b * v.b < 1e-7f) v.a = v.b = 0;       // greys have no hue; rounding must not invent one
    return v;
}
void from_lab(const Lab& v, float* rgb) {
    if (v.l <= 0 || v.l >= 1) { for (int i = 0; i < 3; ++i) rgb[i] = v.l > 0; return; }
    float c[3];
    lab_to_linear(v.l, v.a, v.b, c);
    if (!shows(c)) {                                // a screen cannot show it: less colour, same lightness
        float low = 0, high = 1;
        for (int i = 0; i < 12; ++i) {
            const float mid = (low + high) / 2;
            lab_to_linear(v.l, v.a * mid, v.b * mid, c);
            (shows(c) ? low : high) = mid;
        }
        lab_to_linear(v.l, v.a * low, v.b * low, c);
    }
    for (int i = 0; i < 3; ++i) rgb[i] = look_up(curves.srgb, Curves::N, c[i]);
}
namespace {
Lab lab_of(int rgb) {
    const float c[3] = {(rgb >> 16 & 255) / 255.0f, (rgb >> 8 & 255) / 255.0f, (rgb & 255) / 255.0f};
    return to_lab(c);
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
    const Lab v = to_lab(rgb);
    from_lab({clamp01(w.f[3] > 0 ? v.l + (1 - v.l) * w.f[3] : v.l * (1 + w.f[3])), (v.a * w.f[0] - v.b * w.f[1]) * w.f[2], (v.a * w.f[1] + v.b * w.f[0]) * w.f[2]}, rgb);
}

// Pale colours move most, strong ones hardly.
void vibrance_prepare(Work& w) { w.same = !w.v[0]; w.f[0] = w.v[0] / 100.0f; }
void vibrance(const Work& w, float* rgb) {
    const Lab v = to_lab(rgb);
    const float k = 1 + w.f[0] * (1 - std::min(1.0f, sqrtf(v.a * v.a + v.b * v.b) / 0.26f));
    from_lab({v.l, v.a * k, v.b * k}, rgb);
}

// Towards red, green, blue or away from them, most in the middle tones; the lightness is put back.
void balance_prepare(Work& w) { w.same = !w.v[0] && !w.v[1] && !w.v[2]; for (int i = 0; i < 3; ++i) w.f[i] = w.v[i] / 100.0f * 0.4f; }
void balance(const Work& w, float* rgb) {
    const float l = to_lab(rgb).l;
    for (int i = 0; i < 3; ++i) rgb[i] = clamp01(rgb[i] + w.f[i] * 4 * rgb[i] * (1 - rgb[i]));
    const Lab v = to_lab(rgb);
    from_lab({l, v.a, v.b}, rgb);
}

// Dark places get the drawing colour, light ones the background colour.
void gradient_prepare(Work& w) {
    const Lab a = lab_of(w.v[SLIDERS]), b = lab_of(w.v[SLIDERS + 1]);
    w.same = !w.v[0];
    w.f[0] = w.v[0] / 100.0f;
    w.f[1] = a.l; w.f[2] = a.a; w.f[3] = a.b; w.f[4] = b.l; w.f[5] = b.a; w.f[6] = b.b;
    w.f[7] = powf(4, -w.v[1] / 100.0f);
}
void gradient(const Work& w, float* rgb) {
    const float t = powf(clamp01(to_lab(rgb).l), w.f[7]);
    float to[3];
    from_lab({w.f[1] + (w.f[4] - w.f[1]) * t, w.f[2] + (w.f[5] - w.f[2]) * t, w.f[3] + (w.f[6] - w.f[3]) * t}, to);
    for (int i = 0; i < 3; ++i) rgb[i] += (to[i] - rgb[i]) * w.f[0];
}

void look_up_prepare(Work& w) { w.same = !w.v[0] || (!lut_now.n1 && !lut_now.n3); w.f[0] = float(w.v[0]) / 100; }
void look_up(const Work& w, float* rgb) { float to[3] = {rgb[0], rgb[1], rgb[2]}; lut_now.apply(to); for (int i = 0; i < 3; ++i) rgb[i] += (to[i] - rgb[i]) * w.f[0]; }

void preset_prepare(Work& w) {
    w.same = !w.v[0];
    w.f[0] = float(w.v[0]) / 100;
    const float power = powf(4, -float(w.v[1]) / 100);
    for (int c = 0; c < 3; ++c) for (int i = 0; i <= 1024; ++i) {
        const float t = powf(float(i) / 1024, power) * 1024, x = w.v[2] ? 1024 - t : t;
        const int k = std::min(int(x), 1023);
        w.tone[c][i] = gradient_now[c][k] + (gradient_now[c][k + 1] - gradient_now[c][k]) * (x - float(k));
    }
}
void preset(const Work& w, float* rgb) {
    const float x = clamp01(to_lab(rgb).l) * 1024;
    const int k = std::min(int(x), 1023);
    for (int i = 0; i < 3; ++i) rgb[i] += (w.tone[i][k] + (w.tone[i][k + 1] - w.tone[i][k]) * (x - float(k)) - rgb[i]) * w.f[0];
}

void steps_prepare(Work& w) { w.same = false; w.f[0] = float(w.v[0]); }
void steps(const Work& w, float* rgb) { for (int i = 0; i < 3; ++i) rgb[i] = std::min(floorf(rgb[i] * w.f[0]), w.f[0] - 1) / (w.f[0] - 1); }

void threshold_prepare(Work& w) { w.same = false; w.f[0] = w.v[0] / 255.0f; }
void threshold(const Work& w, float* rgb) { const float to = to_lab(rgb).l >= w.f[0]; for (int i = 0; i < 3; ++i) rgb[i] = to; }

void invert_prepare(Work& w) { w.same = !w.v[0]; w.f[0] = w.v[0] / 100.0f; }
void invert(const Work& w, float* rgb) { for (int i = 0; i < 3; ++i) rgb[i] += (1 - 2 * rgb[i]) * w.f[0]; }

// Black point, middle, white point.
void levels_prepare(Work& w) {
    w.same = w.v[0] == 0 && w.v[1] == 0 && w.v[2] == 255;
    const double black = w.v[0], white = std::max(w.v[2], w.v[0] + 1), bend = pow(10, -w.v[1] / 100.0);
    for (int i = 0; i <= 4096; ++i) w.curve[i] = float(pow(std::min(1.0, std::max(0.0, (i / 4096.0 * 255 - black) / (white - black))), bend));
}
void levels(const Work& w, float* rgb) { for (int i = 0; i < 3; ++i) rgb[i] = look_up(w.curve, 4096, rgb[i]); }

void curves_prepare(Work& w) {
    w.same = true;
    for (int c = 0; c < CHANNELS; ++c) w.same &= curve_is_straight(w.v + VALUES + c * (1 + KNOTS));
    float whole[4097];
    curve_table(w.v + VALUES, whole, 4096);
    for (int c = 0; c < 3; ++c) {
        curve_table(w.v + VALUES + (c + 1) * (1 + KNOTS), w.tone[c], 1024);
        for (float& v : w.tone[c]) v = look_up(whole, 4096, v);
    }
}
void curves_color(const Work& w, float* rgb) { for (int i = 0; i < 3; ++i) rgb[i] = look_up(w.tone[i], 1024, rgb[i]); }

}  // namespace

void curve_reset(int* c) { memset(c, 0, (1 + KNOTS) * sizeof *c); c[0] = 2; c[2] = 255 << 8 | 255; }
bool curve_is_straight(const int* c) { return c[0] == 2 && c[1] == 0 && c[2] == (255 << 8 | 255); }

void curve_table(const int* c, float* out, int n) {
    // A natural cubic spline, level before the first point and after the last.
    double x[KNOTS], y[KNOTS], bend[KNOTS] = {}, u[KNOTS] = {};
    int count = 0;
    for (int i = 0; i < std::min(std::max(c[0], 0), KNOTS); ++i) {
        const double at = (c[1 + i] >> 8 & 255) / 255.0;
        if (count && at <= x[count - 1]) continue;
        x[count] = at;
        y[count++] = (c[1 + i] & 255) / 255.0;
    }
    if (!count) { for (int i = 0; i <= n; ++i) out[i] = float(i) / float(n); return; }
    for (int i = 1; i < count - 1; ++i) {
        const double s = (x[i] - x[i - 1]) / (x[i + 1] - x[i - 1]), p = s * bend[i - 1] + 2;
        bend[i] = (s - 1) / p;
        u[i] = (6 * ((y[i + 1] - y[i]) / (x[i + 1] - x[i]) - (y[i] - y[i - 1]) / (x[i] - x[i - 1])) / (x[i + 1] - x[i - 1]) - s * u[i - 1]) / p;
    }
    if (count) bend[count - 1] = 0;
    for (int i = count - 2; i >= 0; --i) bend[i] = bend[i] * bend[i + 1] + u[i];
    for (int i = 0, k = 0; i <= n; ++i) {
        const double t = double(i) / n;
        if (t <= x[0]) { out[i] = float(y[0]); continue; }
        if (t >= x[count - 1]) { out[i] = float(y[count - 1]); continue; }
        while (t > x[k + 1]) ++k;
        const double h = x[k + 1] - x[k], a = (x[k + 1] - t) / h, b = (t - x[k]) / h;
        out[i] = clamp01(float(a * y[k] + b * y[k + 1] + ((a * a * a - a) * bend[k] + (b * b * b - b) * bend[k + 1]) * h * h / 6));
    }
}

const Filter LIST[] = {
    {L"保明度调色 ...", L"保明度调色", "plugin.tone", 3, {{L"色相 :", -180, 0, 180}, {L"鲜艳度 :", -100, 0, 100}, {L"明度 :", -100, 0, 100}}, tone_prepare, tone},
    {L"色阶 ...", L"色阶", "plugin.levels", 3, {{L"暗部 :", 0, 0, 254}, {L"中间调 :", -100, 0, 100}, {L"亮部 :", 1, 255, 255}}, levels_prepare, levels},
    {L"曲线 ...", L"曲线", "plugin.curves", 0, {}, curves_prepare, curves_color, nullptr, 0, Filter::CURVE},
    {L"色彩平衡 ...", L"色彩平衡", "plugin.balance", 3, {{L"青 - 红 :", -100, 0, 100}, {L"洋红 - 绿 :", -100, 0, 100}, {L"黄 - 蓝 :", -100, 0, 100}}, balance_prepare, balance},
    {L"自然饱和度 ...", L"自然饱和度", "plugin.vibrance", 1, {{L"自然饱和度 :", -100, 0, 100}}, vibrance_prepare, vibrance},
    {L"渐变映射（前景色到背景色） ...", L"渐变映射：暗处用前景色，亮处用背景色", "plugin.gradient", 2, {{L"强度 :", 0, 100, 100}, {L"偏向 :", -100, 0, 100}}, gradient_prepare, gradient},
    {L"色调分离 ...", L"色调分离", "plugin.steps", 1, {{L"层数 :", 2, 6, 32}}, steps_prepare, steps},
    {L"二值化 ...", L"二值化", "plugin.threshold", 1, {{L"分界 :", 0, 128, 255}}, threshold_prepare, threshold},
    {L"反相 ...", L"反相", "plugin.invert", 1, {{L"强度 :", 0, 100, 100}}, invert_prepare, invert},
    {L"颜色查找（.cube 文件） ...", L"颜色查找", "plugin.lut", 1, {{L"强度 :", 0, 100, 100}}, look_up_prepare, look_up, nullptr, 6},
    {L"渐变映射预设", L"渐变映射预设", "plugin.preset", 3, {{L"强度 :", 0, 100, 100}, {L"偏向 :", -100, 0, 100}, {L"颠倒 :", 0, 0, 1}}, preset_prepare, preset, nullptr, 6},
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
