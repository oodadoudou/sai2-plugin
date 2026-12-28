#include "face.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <mutex>

namespace clay {
const Trait TRAITS[FEATURES] = {
    {L"眼宽", 0.10f, 0.45f, 0.25f, 100}, {L"眼高", 0.10f, 1.60f, 0.62f, 100}, {L"眼距", 0.15f, 0.75f, 0.40f, 100}, {L"眼位", 0.10f, 0.85f, 0.42f, 100}, {L"眼角", -20, 25, 3, 1}, {L"眼皮弧度", 0, 1, 0.35f, 100},
    {L"眼皮遮挡", 0, 0.70f, 0.20f, 100}, {L"虹膜", 0.30f, 1.10f, 0.68f, 100}, {L"高光", 0, 0.40f, 0.12f, 100}, {L"眼线", 0, 0.25f, 0.08f, 100}, {L"睫毛", 0, 4, 2, 0},
    {L"眉角度", -30, 30, 4, 1}, {L"眉高", 0, 0.80f, 0.22f, 100}, {L"嘴宽", 0.02f, 0.40f, 0.07f, 100}, {L"嘴弯", -1, 1, 0, 100}, {L"嘴位", 0.02f, 0.70f, 0.17f, 100}, {L"腮红", 0, 1, 0.25f, 100},
    {L"过渡", 0, 1, 0.50f, 100}, {L"下眼线", 0, 0.60f, 0.13f, 100}, {L"眉粗", 0.004f, 0.070f, 0.020f, 1000}};
const Dye DYES[TINTS] = {{L"眼线色", 0x38272b}, {L"外圈色", 0x553439}, {L"虹膜暗色", 0x713d45}, {L"虹膜色", 0xa65f65}, {L"虹膜亮色", 0xce8582}, {L"瞳孔色", 0x39252c}, {L"高光色", 0xfff5ea}, {L"眼白色", 0xfff9f3}, {L"眉色", 0x8a6350}, {L"嘴色", 0x8a5548}, {L"腮红色", 0xf2a79a}};

namespace {
struct P { float x, y; };
struct Dot { P at; float r; };
constexpr int BOWS = 1024;
constexpr float LIP_THICK = 0.0048f, BROW_LONG = 0.36f;
float step_(float a, float b, float x) { const float t = std::min(1.0f, std::max(0.0f, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
P spun(P p, float a) { const float c = cosf(a), s = sinf(a); return {p.x * c - p.y * s, p.x * s + p.y * c}; }
constexpr float DEGREE = 3.14159265f / 180;

float far_(const std::vector<Dot>& line, P p) {
    float best = 1e9f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const Dot &a = line[i], &b = line[i + 1];
        const float dx = b.at.x - a.at.x, dy = b.at.y - a.at.y, l = dx * dx + dy * dy, t = l > 0 ? std::min(1.0f, std::max(0.0f, ((p.x - a.at.x) * dx + (p.y - a.at.y) * dy) / l)) : 0;
        best = std::min(best, hypotf(p.x - a.at.x - dx * t, p.y - a.at.y - dy * t) - a.r - (b.r - a.r) * t);
    }
    return best;
}
float block(const std::vector<P>& line, P p) {
    float best = 1e9f;
    bool in = false;
    for (size_t i = 0, k = line.size() - 1; i < line.size(); k = i++) {
        const P a = line[k], b = line[i];
        const float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy, t = l > 0 ? std::min(1.0f, std::max(0.0f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / l)) : 0, x = p.x - a.x - dx * t, y = p.y - a.y - dy * t;
        best = std::min(best, x * x + y * y);
        if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + dx * (p.y - a.y) / dy) in = !in;
    }
    return in ? -sqrtf(best) : sqrtf(best);
}
P arc(P a, P b, P c, float t) { const float s = 1 - t; return {a.x * s * s + 2 * b.x * s * t + c.x * t * t, a.y * s * s + 2 * b.y * s * t + c.y * t * t}; }
float melt(float a, float b, float k) { const float h = std::max(0.0f, k - fabsf(a - b)) / std::max(k, 1e-6f); return std::min(a, b) - h * h * k * 0.25f; }
float oval(P p, float a, float b) {
    const float x = p.x / a, y = p.y / b, f = sqrtf(x * x + y * y), g = sqrtf(x * x / (a * a) + y * y / (b * b));
    return g > 1e-6f ? (f - 1) * f / g : -std::min(a, b);
}
struct Box2 {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    void add(P p, float r) { x0 = std::min(x0, p.x - r); x1 = std::max(x1, p.x + r); y0 = std::min(y0, p.y - r); y1 = std::max(y1, p.y + r); }
};

struct Eye {
    float high, top, bow, corner, iris_w, iris_h, iris_y, wide;
    std::vector<float> up, low;
    std::vector<P> lid;
    std::vector<std::vector<Dot>> hair;
    std::vector<Dot> beneath;
    float join;
    std::vector<Dot> brow;
    P glint;
    float glint_r;
    explicit Eye(const Face& f) {
        wide = f.v[EYE_WIDE]; high = f.v[EYE_HIGH]; top = high / 2; bow = f.v[LID_BOW] * std::min(0.5f, high * 0.6f); corner = top - bow;
        iris_w = f.v[IRIS] / 2; iris_h = iris_w * 1.16f; iris_y = top + f.v[LID_OVER] * iris_h * 2 - iris_h;
        for (int i = 0; i <= BOWS; ++i) { const float x = float(i) / BOWS - 0.5f; up.push_back(over(x)); low.push_back(under(x)); }
        const float t = f.v[LASH];
        join = t * 0.9f;
        if (t > 0.002f) {
            const int n = int(f.v[LASHES] + 0.5f);
            const float turn = 0.40f, far = 0.04f + t * (n ? 1.15f : 0.8f) + (n ? 0.05f : 0);
            const P top_{turn, over(turn) + t}, tip{0.5f + far, over(turn) + t * 0.95f + far * 0.42f}, foot{0.5f + t * 0.06f, corner - t * 0.10f};
            for (int i = 0; i <= 40; ++i) { const float q = float(i) / 40, s = q * q, x = -0.5f + (turn + 0.5f) * s; lid.push_back({x, over(x) + t * (0.10f + 0.90f * powf(s, 0.8f))}); }
            for (int i = 1; i <= 8; ++i) lid.push_back(arc(top_, {0.5f + far * 0.15f, top_.y - t * 0.10f}, tip, float(i) / 8));
            for (int i = 1; i <= 10; ++i) lid.push_back(arc(tip, {0.5f + t * 0.42f, corner + (tip.y - corner) * 0.42f}, foot, float(i) / 10));
            for (int i = 0; i <= 40; ++i) { const float a = float(i) / 40 * 3.14159265f, x = 0.5f * cosf(a); lid.push_back({x, over(x) - t * 0.10f * (x + 0.5f)}); }
            for (int i = 1; i < n; ++i) {
                const float x = 0.49f - 0.105f * float(i), a = (30 + 14 * float(i)) * DEGREE, long_ = (0.10f + t * 1.1f) * (1 - 0.12f * float(i));
                const P from{x, over(x) + t * 0.45f}, to{from.x + cosf(a) * long_, from.y + sinf(a) * long_ + t * 0.25f}, mid{from.x + cosf(a) * long_ * 0.62f, from.y + sinf(a) * long_ * 0.36f};
                std::vector<Dot> l;
                for (int k = 0; k <= 8; ++k) { const float s = float(k) / 8; l.push_back({arc(from, mid, to, s), t * 0.30f * powf(1 - s, 0.9f)}); }
                hair.push_back(l);
            }
            if (f.v[LASH_LOW] > 0) for (int i = 0; i <= 30; ++i) { const float s = float(i) / 30, x = 0.17f + 0.27f * s; beneath.push_back({{x, under(x)}, t * f.v[LASH_LOW] * 0.5f * sinf(s * 3.14159265f)}); }
        }
        const float a = f.v[BROW_TILT] * DEGREE;
        for (int i = 0; i <= 14; ++i) {
            const float s = float(i) / 7 - 1;
            P p = spun({s * BROW_LONG, 0.045f * (1 - s * s)}, a);
            brow.push_back({{p.x + 0.02f, p.y + top + std::max(0.0f, t) * 0.6f + f.v[BROW_UP] + f.v[BROW_THICK]}, f.v[BROW_THICK] * (s < 0 ? 1 - 0.18f * s * s : 1 - 0.55f * s * s)});
        }
        glint_r = f.v[GLINT] * iris_w;
        glint = {-iris_w * 0.40f, std::min(iris_y + iris_h * 0.36f, over(iris_w * 0.40f) - glint_r * 1.5f - iris_h * 0.10f)};
    }
    float over(float x) const { const float k = std::min(1.0f, std::max(0.0f, 1 - 4 * x * x)); return corner + bow * sqrtf(k); }
    float under(float x) const { const float k = std::min(1.0f, std::max(0.0f, 1 - powf(fabsf(2 * x), 2.5f))); return corner - (high - bow) * powf(k, 0.4f); }
    float inside(P p, float unit) const {
        int n = 0;
        const float q = unit / 4;
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) {
            const float x = p.x + (float(i) - 1.5f) * q, y = p.y + (float(j) - 1.5f) * q;
            const int k = int((x + 0.5f) * BOWS + 0.5f);
            if (k >= 0 && k <= BOWS && y < up[size_t(k)] && y > low[size_t(k)]) ++n;
        }
        return float(n) / 16;
    }
};
struct Ink { float r = 0, g = 0, b = 0, a = 0; };
void lay(Ink* o, uint32_t c, float a) {
    if (a <= 0) return;
    a = std::min(1.0f, a);
    o->r = o->r * (1 - a) + float(c >> 16 & 255) * a; o->g = o->g * (1 - a) + float(c >> 8 & 255) * a; o->b = o->b * (1 - a) + float(c & 255) * a; o->a = o->a * (1 - a) + a;
}
uint32_t gray(uint32_t c) { uint32_t o = 0; for (int h = 0; h < 24; h += 8) o |= uint32_t(float(c >> h & 255) * (h == 0 ? 0.86f : h == 8 ? 0.83f : 0.84f)) << h; return o; }
P eye_at(const Face& f, int side) { return {float(side) * f.v[EYE_APART] / 2, (f.v[EYE_AT] - 0.5f) * f.tall}; }
std::vector<Dot> lips(const Face& f) {
    std::vector<Dot> l;
    const float w = f.v[LIPS_WIDE] / 2, y = (f.v[LIPS_AT] - 0.5f) * f.tall;
    for (int i = 0; i <= 16; ++i) { const float s = float(i) / 8 - 1; l.push_back({{s * std::max(0.0001f, w - LIP_THICK), y + f.v[LIPS_BOW] * w * 0.7f * (s * s - 0.4f)}, LIP_THICK}); }
    return l;
}
}

Face::Face() { for (int i = 0; i < FEATURES; ++i) v[i] = TRAITS[i].usual; for (int i = 0; i < TINTS; ++i) c[i] = DYES[i].usual; }
void Face::settle() {
    for (int i = 0; i < FEATURES; ++i) v[i] = v[i] >= TRAITS[i].low ? std::min(v[i], TRAITS[i].high) : TRAITS[i].low;
    v[LASHES] = floorf(v[LASHES] + 0.5f);
    for (uint32_t& o : c) o &= 0xffffff;
    tall = tall >= 0.6f ? std::min(tall, 1.5f) : 0.6f;
}
bool Face::operator==(const Face& o) const { return tall == o.tall && !memcmp(c, o.c, sizeof c) && std::equal(v, v + FEATURES, o.v); }
bool Face::set(const std::wstring& name, const std::wstring& value) {
    for (int i = 0; i < FEATURES; ++i) if (name == TRAITS[i].name) {
        wchar_t* end = nullptr;
        const float f = wcstof(value.c_str(), &end);
        if (end == value.c_str() || !std::isfinite(f)) return false;
        v[i] = f;
        settle();
        return true;
    }
    for (int i = 0; i < TINTS; ++i) if (name == DYES[i].name) {
        const wchar_t* s = value.c_str();
        if (*s == L'#') ++s;
        wchar_t* end = nullptr;
        const unsigned long k = wcstoul(s, &end, 16);
        if (end != s + 6) return false;
        c[i] = uint32_t(k) & 0xffffff;
        return true;
    }
    return false;
}
std::wstring words(const Face& f) {
    std::wstring o;
    wchar_t b[64];
    for (int i = 0; i < FEATURES; ++i) { swprintf(b, 64, L"=%.4g\n", double(f.v[i])); o += TRAITS[i].name; o += b; }
    for (int i = 0; i < TINTS; ++i) { swprintf(b, 64, L"=#%06X\n", unsigned(f.c[i])); o += DYES[i].name; o += b; }
    return o;
}
bool read(const std::wstring& text, Face* f) {
    Face o = *f;
    bool any = false;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find_first_of(L"\r\n;", at);
        if (end == std::wstring::npos) end = text.size();
        const std::wstring line = text.substr(at, end - at);
        const size_t e = line.find(L'=');
        if (e != std::wstring::npos) { if (!o.set(line.substr(0, e), line.substr(e + 1))) return false; any = true; }
        at = end + 1;
    }
    if (any) *f = o;
    return any;
}

int spot(const Face& f, float u, float v, bool* right) {
    const P p{u - 0.5f, (0.5f - v) * f.tall};
    if (right) *right = p.x > 0;
    const Eye e(f);
    const P c = eye_at(f, p.x > 0 ? 1 : -1);
    const float x = (p.x > 0 ? 1.0f : -1.0f) * (p.x - c.x) / e.wide, y = (p.y - c.y) / e.wide;
    if (hypotf(p.x, p.y - (f.v[LIPS_AT] - 0.5f) * f.tall) < std::max(0.035f, f.v[LIPS_WIDE] / 2 + 0.015f)) return ON_LIPS;
    if (far_(e.brow, {x, y}) < 0.07f) return ON_BROW;
    return fabsf(x) < 0.56f && fabsf(y) < e.top + 0.10f ? ON_EYE : NOWHERE;
}

Picture draw(const Face& in, int wide) {
    Face f = in;
    f.settle();
    Picture o;
    o.w = wide; o.h = std::max(1, int(float(wide) * f.tall + 0.5f));
    o.px.assign(size_t(o.w) * size_t(o.h), 0);
    const Eye e(f);
    const std::vector<Dot> mouth = lips(f);
    const float unit = 1 / float(wide), fine = unit / e.wide, fade = 0.010f + f.v[FADE] * e.iris_h * 0.35f, blur = 0.010f + f.v[FADE] * 0.012f, tilt = f.v[EYE_TILT] * DEGREE;
    Box2 lash, brow, lip;
    lash.add({-0.5f, -e.top}, fine * 2); lash.add({0.5f, e.top}, fine * 2);
    Box2 lid, low;
    std::vector<Box2> strokes(e.hair.size());
    for (const P& p : e.lid) lid.add(p, fine * 2 + e.join);
    for (const Dot& d : e.beneath) low.add(d.at, d.r + fine * 2);
    for (size_t n = 0; n < strokes.size(); ++n) for (const Dot& d : e.hair[n]) strokes[n].add(d.at, d.r + fine * 2 + e.join);
    for (const Box2* b : {&lid, &low}) if (b->x1 > b->x0) { lash.add({b->x0, b->y0}, 0); lash.add({b->x1, b->y1}, 0); }
    for (const Box2& b : strokes) { lash.add({b.x0, b.y0}, 0); lash.add({b.x1, b.y1}, 0); }
    for (const Dot& d : e.brow) brow.add(d.at, d.r + fine * 2);
    for (const Dot& d : mouth) lip.add(d.at, d.r + unit * 2);
    const auto cover = [](float d, float one) { return std::min(1.0f, std::max(0.0f, 0.5f - d / one)); };
    const auto soft = [](float d, float by) { return 1 - step_(-by, by, d); };
    const float red_x = e.wide * 0.40f, red_y = e.wide * 0.22f;
    each(o.h, [&](int row) {
        const float y = (0.5f - (float(row) + 0.5f) / float(o.h)) * f.tall;
        for (int side = -1; side <= 1; side += 2) {
            const P c = eye_at(f, side);
            const P red{c.x + float(side) * e.wide * 0.22f, c.y - e.wide * (e.top + 0.20f)};
            const float reach = std::max({hypotf(std::max(fabsf(lash.x0), lash.x1), std::max(fabsf(lash.y0), lash.y1)) * e.wide, std::max(fabsf(brow.x0), brow.x1) * e.wide, e.wide * 0.22f + red_x});
            const int x0 = std::max(side < 0 ? 0 : o.w / 2, int((c.x + 0.5f - reach) * float(wide))), x1 = std::min(side < 0 ? o.w / 2 : o.w, int((c.x + 0.5f + reach) * float(wide)) + 1);
            for (int i = x0; i < x1; ++i) {
                const float x = (float(i) + 0.5f) * unit - 0.5f;
                Ink k;
                const float rx = (x - red.x) / red_x, ry = (y - red.y) / red_y, rr = rx * rx + ry * ry;
                if (rr < 1) lay(&k, f.c[T_BLUSH], f.v[BLUSH] * (1 - rr) * (1 - rr) * 1.1f);
                const P flat{float(side) * (x - c.x) / e.wide, (y - c.y) / e.wide}, p = spun(flat, -tilt);
                if (flat.x > brow.x0 && flat.x < brow.x1 && flat.y > brow.y0 && flat.y < brow.y1) lay(&k, f.c[T_BROW], cover(far_(e.brow, flat), fine));
                if (p.x > lash.x0 && p.x < lash.x1 && p.y > lash.y0 && p.y < lash.y1) {
                    const float in_ = e.inside(p, fine);
                    if (in_ > 0) {
                        const float lid = e.over(p.x);
                        Ink w;
                        lay(&w, f.c[T_WHITE], 1);
                        lay(&w, gray(f.c[T_WHITE]), soft(lid - f.v[LASH] * 0.25f - e.high * 0.085f - p.y, 0.010f));
                        const P q{p.x, p.y - e.iris_y};
                        const float all = oval(q, e.iris_w, e.iris_h), ring = oval(q, e.iris_w * 0.87f, e.iris_h * 0.89f), bent = q.x * q.x / e.iris_w;
                        if (all < fine) {
                            Ink iris;
                            lay(&iris, f.c[T_RIM], 1);
                            Ink inner;
                            lay(&inner, f.c[T_IRIS], 1);
                            lay(&inner, f.c[T_LIGHT], soft(q.y + e.iris_h * 0.34f - bent * 0.75f, fade));
                            lay(&inner, f.c[T_DARK], soft(e.iris_h * 0.16f - bent * 0.25f - q.y, fade));
                            const float a = soft(ring, blur);
                            iris = {iris.r + (inner.r - iris.r) * a, iris.g + (inner.g - iris.g) * a, iris.b + (inner.b - iris.b) * a, 1};
                            lay(&iris, f.c[T_PUPIL], soft(oval({q.x, q.y - e.iris_h * 0.04f}, e.iris_w * 0.36f, e.iris_h * 0.42f), blur));
                            const float b = cover(all, fine);
                            w = {w.r + (iris.r - w.r) * b, w.g + (iris.g - w.g) * b, w.b + (iris.b - w.b) * b, 1};
                        }
                        if (e.glint_r > 0.001f) lay(&w, f.c[T_GLINT], cover(hypotf(float(side) * p.x - e.glint.x, p.y - e.glint.y) - e.glint_r, fine));
                        k = {k.r + (w.r - k.r) * in_, k.g + (w.g - k.g) * in_, k.b + (w.b - k.b) * in_, k.a + (1 - k.a) * in_};
                    }
                    const auto in_box = [&](const Box2& b) { return p.x > b.x0 && p.x < b.x1 && p.y > b.y0 && p.y < b.y1; };
                    float d = in_box(lid) ? block(e.lid, p) : 1e9f;
                    for (size_t n = 0; n < e.hair.size(); ++n) if (in_box(strokes[n])) d = melt(d, far_(e.hair[n], p), e.join * step_(0.3f, 1.1f, (p.y - e.over(p.x)) / std::max(e.join, 1e-4f)));
                    if (in_box(low)) d = std::min(d, far_(e.beneath, p));
                    lay(&k, f.c[T_LASH], cover(d, fine));
                }
                if (k.a > 0.002f) o.px[size_t(row) * size_t(o.w) + size_t(i)] = uint32_t(k.a * 255 + 0.5f) << 24 | uint32_t(std::min(255.0f, k.r / k.a + 0.5f)) << 16 | uint32_t(std::min(255.0f, k.g / k.a + 0.5f)) << 8 | uint32_t(std::min(255.0f, k.b / k.a + 0.5f));
            }
        }
        if (y > lip.y0 && y < lip.y1) for (int i = std::max(0, int((lip.x0 + 0.5f) * float(wide))), z = std::min(o.w, int((lip.x1 + 0.5f) * float(wide)) + 1); i < z; ++i) {
            const float a = cover(far_(mouth, {(float(i) + 0.5f) * unit - 0.5f, y}), unit);
            if (a <= 0.002f) continue;
            uint32_t& t = o.px[size_t(row) * size_t(o.w) + size_t(i)];
            const float b = float(t >> 24) / 255;
            Ink k{float(t >> 16 & 255) * b, float(t >> 8 & 255) * b, float(t & 255) * b, b};
            lay(&k, f.c[T_LIPS], a);
            t = uint32_t(k.a * 255 + 0.5f) << 24 | uint32_t(std::min(255.0f, k.r / k.a + 0.5f)) << 16 | uint32_t(std::min(255.0f, k.g / k.a + 0.5f)) << 8 | uint32_t(std::min(255.0f, k.b / k.a + 0.5f));
        }
    });
    return o;
}
std::shared_ptr<const Picture> drawn(const Face& f) {
    static std::mutex lock;
    static std::vector<std::pair<Face, std::weak_ptr<const Picture>>> had;
    std::lock_guard<std::mutex> hold(lock);
    for (size_t i = had.size(); i--;) {
        const std::shared_ptr<const Picture> p = had[i].second.lock();
        if (!p) had.erase(had.begin() + ptrdiff_t(i)); else if (had[i].first == f) return p;
    }
    const auto p = std::make_shared<const Picture>(draw(f));
    had.push_back({f, p});
    return p;
}
bool give_face(const Mesh& m, int part, const Face& like, Print* out) {
    if (part < 0 || part >= int(m.parts.size()) || !m.parts[size_t(part)].points) return false;
    const Box b = m.box(part);
    const float w = b.hi.x - b.lo.x, h = b.hi.y - b.lo.y;
    if (!(w > 1e-4f)) return false;
    auto f = std::make_shared<Face>(like);
    f->tall = h / w;
    f->settle();
    const float far = w * 24, x = (b.lo.x + b.hi.x) / 2, y = (b.lo.y + b.hi.y) / 2, half = w / 2 / far;
    Print q = Print::project({x, y, (b.lo.z + b.hi.z) / 2 + far}, {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, 0, 0, half, half * f->tall, 0);
    m.fit(part, &q, 48);
    q.of = drawn(*f);
    q.face = f;
    *out = q;
    return true;
}
}
