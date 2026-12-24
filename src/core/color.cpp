#include "color.h"
#include <math.h>
#include <algorithm>

namespace color {
namespace {

constexpr double PI = 3.14159265358979323846;

double to_linear(double v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
double to_srgb(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - 0.055; }

struct Tables {
    double linear[256];
    uint8_t srgb[4097];         // linear 0..4096 to an 8-bit channel
    // Grey preview, fixed point. Cone responses 0..65535 per channel and their cube roots.
    uint32_t lms[3][3][256];    // [cone][channel r g b][value]
    uint16_t root[4097];        // cube root of cone response (0..4096), 0..65535
    uint32_t y[3][256];         // luminance 0..65536 in total
    uint8_t y_out[4097];
    Tables() {
        for (int i = 0; i < 256; ++i) linear[i] = to_linear(i / 255.0);
        for (int i = 0; i <= 4096; ++i) {
            srgb[i] = uint8_t(to_srgb(i / 4096.0) * 255 + 0.5);
            root[i] = uint16_t(cbrt(i / 4096.0) * 65535 + 0.5);
            y_out[i] = srgb[i];
        }
        static const double M[3][3] = {{0.4122214708, 0.5363325363, 0.0514459929}, {0.2119034982, 0.6806995451, 0.1073969566}, {0.0883024619, 0.2817188376, 0.6299787005}};
        static const double Y[3] = {0.2126, 0.7152, 0.0722};
        for (int c = 0; c < 3; ++c) for (int i = 0; i < 256; ++i) {
            for (int k = 0; k < 3; ++k) lms[k][c][i] = uint32_t(M[k][c] * linear[i] * (4096 << 12) + 0.5);
            y[c][i] = uint32_t(Y[c] * linear[i] * (4096 << 12) + 0.5);
        }
    }
};
const Tables& tables() { static const Tables t; return t; }

void lab_to_linear(double l, double a, double b, double* out) {
    const double x = l + 0.3963377774 * a + 0.2158037573 * b, y = l - 0.1055613458 * a - 0.0638541728 * b, z = l - 0.0894841775 * a - 1.2914855480 * b;
    const double p = x * x * x, q = y * y * y, r = z * z * z;
    out[0] = 4.0767416621 * p - 3.3077115913 * q + 0.2309699292 * r;
    out[1] = -1.2684380046 * p + 2.6097574011 * q - 0.3413193965 * r;
    out[2] = -0.0041960863 * p - 0.7034186147 * q + 1.7076147010 * r;
}

bool shows(const double* c) {
    // Half an 8-bit step of tolerance at the dark end, so that pure sRGB colours count as inside.
    for (int i = 0; i < 3; ++i) if (c[i] < -0.0002 || c[i] > 1.0005) return false;
    return true;
}

uint32_t pack(const double* c) {
    uint32_t out = 0;
    for (int i = 0; i < 3; ++i) out = out << 8 | uint32_t(to_srgb(std::min(1.0, std::max(0.0, c[i]))) * 255 + 0.5);
    return out;
}

inline uint32_t gray_l(const Tables& t, uint32_t r, uint32_t g, uint32_t b) {
    uint32_t v[3];
    for (int k = 0; k < 3; ++k) v[k] = t.root[std::min<uint32_t>(4096, (t.lms[k][0][r] + t.lms[k][1][g] + t.lms[k][2][b] + 2048) >> 12)];
    // Lightness row of OKLab, in 1/65536: 0.2104542553, 0.7936177850, -0.0040720468
    const int64_t l = int64_t(13792) * v[0] + int64_t(52011) * v[1] - int64_t(267) * v[2];
    return uint32_t(std::min<int64_t>(255, std::max<int64_t>(0, (l * 255 / 65535 + 32768) >> 16)));
}

inline uint32_t gray_y(const Tables& t, uint32_t r, uint32_t g, uint32_t b) {
    return t.y_out[std::min<uint32_t>(4096, (t.y[0][r] + t.y[1][g] + t.y[2][b] + 2048) >> 12)];
}

}  // namespace

Lch to_lch(uint32_t rgb) {
    const Tables& t = tables();
    const double r = t.linear[rgb >> 16 & 255], g = t.linear[rgb >> 8 & 255], b = t.linear[rgb & 255];
    const double x = cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b), y = cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b), z = cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double l = 0.2104542553 * x + 0.7936177850 * y - 0.0040720468 * z;
    const double a = 1.9779984951 * x - 2.4285922050 * y + 0.4505937099 * z, bb = 0.0259040371 * x + 0.7827717662 * y - 0.8086757660 * z;
    Lch v{l, hypot(a, bb), atan2(bb, a) * 180 / PI};
    if (v.h < 0) v.h += 360;
    if (v.c < 1e-4) v.c = 0;        // greys have no hue; rounding must not invent one
    return v;
}

bool lch_pixel(double l, double a, double b, uint32_t* rgb) {
    double c[3];
    lab_to_linear(l, a, b, c);
    if (!shows(c)) return false;
    *rgb = pack(c);
    return true;
}

bool in_gamut(const Lch& v) {
    double c[3];
    lab_to_linear(v.l, v.c * cos(v.h * PI / 180), v.c * sin(v.h * PI / 180), c);
    return v.l >= 0 && v.l <= 1.0001 && shows(c);
}

uint32_t from_lch(const Lch& v) {
    double c[3];
    lab_to_linear(v.l, v.c * cos(v.h * PI / 180), v.c * sin(v.h * PI / 180), c);
    return pack(c);
}

double max_chroma(double l, double h) {
    if (l <= 0 || l >= 1) return 0;
    double low = 0, high = 0.4;
    for (int i = 0; i < 24; ++i) {
        const double mid = (low + high) / 2;
        (in_gamut({l, mid, h}) ? low : high) = mid;
    }
    return low;
}

Lch fit(Lch v) {
    v.l = std::min(1.0, std::max(0.0, v.l));
    if (!in_gamut(v)) v.c = std::min(v.c, max_chroma(v.l, v.h));
    return v;
}

uint8_t gray(uint32_t rgb, Gray how) {
    const Tables& t = tables();
    const uint32_t r = rgb >> 16 & 255, g = rgb >> 8 & 255, b = rgb & 255;
    return uint8_t(how == OKLAB_L ? gray_l(t, r, g, b) : gray_y(t, r, g, b));
}

void gray_pixels(uint32_t* p, size_t count, Gray how) {
    const Tables& t = tables();
    uint32_t last = 0xffffffff, out = 0;        // neighbours are often equal: paper, flat areas
    for (size_t i = 0; i < count; ++i) {
        const uint32_t c = p[i] & 0xffffff;
        if (c != last) {
            last = c;
            const uint32_t r = c >> 16, g = c >> 8 & 255, b = c & 255;
            out = 0xff000000 | (how == OKLAB_L ? gray_l(t, r, g, b) : gray_y(t, r, g, b)) * 0x010101;
        }
        p[i] = out;
    }
}

void sv_to_weights(double s, double v, double* pure, double* white) { *pure = s * v; *white = v * (1 - s); }

void weights_to_sv(double pure, double white, double* s, double* v) {
    pure = std::max(0.0, pure);
    white = std::max(0.0, white);
    const double sum = pure + white;
    if (sum > 1) { pure /= sum; white /= sum; }
    *v = std::min(1.0, sum);
    if (sum > 1e-9) *s = pure / (pure + white);     // at black the saturation stays what it was
}

}  // namespace color
