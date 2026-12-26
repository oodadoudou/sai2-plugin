#include "palette.h"
#include <math.h>
#include <stdlib.h>
#include <algorithm>

namespace palette {
namespace {
struct Lab { float l, a, b; };
float linear(int v) { static const std::vector<float> t = [] { std::vector<float> o; for (int i = 0; i < 256; ++i) { const double x = i / 255.0; o.push_back(float(x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4))); } return o; }(); return t[size_t(v)]; }
Lab lab(uint32_t c) {
    const float r = linear(c >> 16 & 255), g = linear(c >> 8 & 255), b = linear(c & 255);
    const float x = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b), y = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b), z = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return {0.2104542553f * x + 0.7936177850f * y - 0.0040720468f * z, 1.9779984951f * x - 2.4285922050f * y + 0.4505937099f * z, 0.0259040371f * x + 0.7827717662f * y - 0.8086757660f * z};
}
uint32_t rgb(const Lab& c) {
    const float x = c.l + 0.3963377774f * c.a + 0.2158037573f * c.b, y = c.l - 0.1055613458f * c.a - 0.0638541728f * c.b, z = c.l - 0.0894841775f * c.a - 1.2914855480f * c.b, X = x * x * x, Y = y * y * y, Z = z * z * z;
    const float v[3] = {4.0767416621f * X - 3.3077115913f * Y + 0.2309699292f * Z, -1.2684380046f * X + 2.6097574011f * Y - 0.3413193965f * Z, -0.0041960863f * X - 0.7034186147f * Y + 1.7076147010f * Z};
    uint32_t o = 0;
    for (float f : v) { f = std::min(std::max(f, 0.0f), 1.0f); o = o << 8 | uint32_t((f <= 0.0031308f ? f * 12.92f : 1.055f * powf(f, 1 / 2.4f) - 0.055f) * 255 + 0.5f); }
    return o;
}
float away(const Lab& p, const Lab& q) { return (p.l - q.l) * (p.l - q.l) + 2 * ((p.a - q.a) * (p.a - q.a) + (p.b - q.b) * (p.b - q.b)); }
}  // namespace

double lightness(uint32_t c) { return lab(c).l; }

std::vector<Swatch> extract(const uint32_t* px, size_t n, int want) {
    // Count in a coarse cube first: its cells stand for the picture, however large it is.
    struct Cell { double l = 0, a = 0, b = 0, n = 0; };
    std::vector<Cell> cube(32 * 32 * 32);
    const size_t step = std::max<size_t>(1, n / 200000);
    for (size_t i = step / 2; i < n; i += step) if (px[i] >> 24 > 127) { const uint32_t c = px[i]; const Lab v = lab(c); Cell& q = cube[(c >> 19 & 31) << 10 | (c >> 11 & 31) << 5 | (c >> 3 & 31)]; q.l += v.l; q.a += v.a; q.b += v.b; ++q.n; }
    std::vector<Lab> at;
    std::vector<float> weight;
    double all = 0;
    for (const Cell& c : cube) if (c.n > 0) { at.push_back({float(c.l / c.n), float(c.a / c.n), float(c.b / c.n)}); weight.push_back(float(c.n)); all += c.n; }
    std::vector<Swatch> out;
    if (at.empty()) return out;
    // Begin with the most common one, then always the one furthest from what is there, common ones first.
    std::vector<Lab> mid{at[size_t(std::max_element(weight.begin(), weight.end()) - weight.begin())]};
    std::vector<float> far_(at.size(), 1e9f);
    while (int(mid.size()) < want) {
        size_t best = 0;
        float most = 0;
        for (size_t i = 0; i < at.size(); ++i) { far_[i] = std::min(far_[i], away(at[i], mid.back())); const float s = far_[i] * powf(weight[i] / float(all), 0.35f); if (s > most) { most = s; best = i; } }
        if (far_[best] < 0.0004f) break;        // nothing really different is left
        mid.push_back(at[best]);
    }
    std::vector<size_t> whose(at.size(), 0);
    std::vector<Cell> sum;
    for (int turn = 0; turn < 24; ++turn) {
        bool moved = !turn;
        sum.assign(mid.size(), Cell());
        for (size_t i = 0; i < at.size(); ++i) {
            size_t k = 0;
            for (size_t m = 1; m < mid.size(); ++m) if (away(at[i], mid[m]) < away(at[i], mid[k])) k = m;
            moved |= whose[i] != k;
            whose[i] = k;
            sum[k].l += at[i].l * weight[i]; sum[k].a += at[i].a * weight[i]; sum[k].b += at[i].b * weight[i]; sum[k].n += weight[i];
        }
        for (size_t m = 0; m < mid.size(); ++m) if (sum[m].n > 0) mid[m] = {float(sum[m].l / sum[m].n), float(sum[m].a / sum[m].n), float(sum[m].b / sum[m].n)};
        if (!moved) break;
    }
    for (size_t m = 0; m < mid.size(); ++m) if (sum[m].n > 0) out.push_back({rgb(mid[m]), float(sum[m].n / all)});
    std::sort(out.begin(), out.end(), [](const Swatch& a, const Swatch& b) { return lightness(a.rgb) < lightness(b.rgb); });
    return out;
}

std::string text(const std::vector<Kept>& all) {
    std::string o;
    char b[16];
    for (const Kept& k : all) {
        for (char c : k.name) o += c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
        for (uint32_t c : k.rgb) { snprintf(b, sizeof b, "\t%06x", c & 0xffffff); o += b; }
        o += '\n';
    }
    return o;
}
std::vector<Kept> read(const std::string& t) {
    std::vector<Kept> out;
    for (size_t i = 0; i < t.size();) {
        size_t e = std::min(t.find('\n', i), t.size());
        std::string line = t.substr(i, e - i);
        i = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t p = line.find('\t');
        Kept k{line.substr(0, p), {}};
        bool good = p != std::string::npos;
        while (good && p != std::string::npos) {
            const size_t q = line.find('\t', p + 1);
            const std::string h = line.substr(p + 1, q == std::string::npos ? q : q - p - 1);
            good = h.size() == 6 && h.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
            if (good) k.rgb.push_back(uint32_t(strtoul(h.c_str(), nullptr, 16)));
            p = q;
        }
        if (good && k.rgb.size() <= 64) out.push_back(k);
    }
    return out;
}
}  // namespace palette
