// Filters that look at a pixel's surroundings. With a file name: also a sheet of what they look like.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <algorithm>
#include <thread>
#include <vector>
#include "../src/core/area.h"
#include "../src/core/flow.h"
#include "../src/core/liquify.h"
using namespace filters;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 30) printf("FAIL line %d (%s): %s\n", __LINE__, now, #x); } } while (0)
static const char* now = "";
constexpr int W = 480, H = 320;
static void put(Source& s, int w, int h, const std::vector<uint16_t>& px) {     // px: w * h * 4
    s.width = w; s.height = h; s.full = 32768;
    Level& v = s.level[0];
    v.own.clear(); v.tile.clear(); v.flat.clear();
    v.x0 = v.y0 = 0; v.x1 = (w + 31) / 32; v.y1 = (h + 31) / 32; v.left = v.top = 0; v.right = w; v.bottom = h;
    for (int ty = 0; ty < v.y1; ++ty) for (int tx = 0; tx < v.x1; ++tx) {
        std::unique_ptr<uint16_t[]> t(new uint16_t[4096]());
        bool even = true;
        for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) if (ty * 32 + y < h && tx * 32 + x < w) memcpy(&t[size_t(y * 32 + x) * 4], &px[size_t((ty * 32 + y) * w + tx * 32 + x) * 4], 8);
        for (int i = 1; i < 1024; ++i) even &= !memcmp(&t[size_t(i) * 4], &t[0], 8);
        uint64_t f; memcpy(&f, &t[0], 8);
        v.flat.push_back(f); v.tile.push_back(even ? nullptr : t.get());
        if (!even) v.own.push_back(std::move(t));
    }
    for (int l = 1; l < Source::LEVELS; ++l) s.smaller(l);
}
static std::vector<uint16_t> picture() {        // sky, ball, stripes, thin lines and an empty corner
    std::vector<uint16_t> px;
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        float r = 0.35f + 0.3f * float(y) / H, g = 0.5f + 0.3f * float(y) / H, b = 0.85f, a = 1;
        const float d = hypotf(float(x - 150), float(y - 150));
        if (d < 80) { const float k = 1 - 0.6f * hypotf(float(x - 120), float(y - 115)) / 110; r = 0.95f * k; g = 0.45f * k; b = 0.2f * k; }
        if (hypotf(float(x - 118), float(y - 112)) < 9) r = g = b = 1;
        if (y > 250) { r = g = b = (x / 12 + y / 12) % 2 ? 0.9f : 0.15f; }
        if (x > 300 && x < 460 && (abs((x - 300) - (y - 40)) < 2 || abs(y - 120) < 1)) r = g = b = 0.05f;
        if (x > 340 && y > 150 && y < 240) { a = hypotf(float(x - 400), float(y - 195)) < 32 ? 1 : 0; r = 0.2f; g = 0.7f; b = 0.4f; }
        for (float c : {b, g, r}) px.push_back(uint16_t(c * a * 32768));
        px.push_back(uint16_t(a * 32768));
    }
    return px;
}
static Work work(const Filter& f) { Work w{}; for (int i = 0; i < f.count; ++i) w.v[i] = f.slider[i].start; w.v[SLIDERS] = 0x203050; w.v[SLIDERS + 1] = 0xfff4e0; return w; }
static void render(const Filter& f, Work& w, const Source& s, int l, std::vector<uint16_t>& out, int ww, int hh) {
    prepare(f, w); out.assign(size_t(ww * hh * 4), 0); uint16_t t[4096];
    for (int y = 0; y < hh; y += 32) for (int x = 0; x < ww; x += 32) { run_area(f, w, s, l, x, y, t); for (int j = 0; j < 32 && y + j < hh; ++j) memcpy(&out[size_t((y + j) * ww + x) * 4], t + j * 128, size_t(std::min(32, ww - x)) * 8); }
}
int main(int argc, char** argv) {
    static Source s, plain; const auto px = picture(); put(s, W, H, px);
    {   // The path blur: a straight line does what the motion blur does; lines decide the way near them; undo and clear.
        now = "along"; const Filter &f = AREA[find("plugin.along") - COUNT], &m = AREA[find("plugin.motion") - COUNT]; CHECK(f.panel == Filter::LINES);
        static flow::Flow way; way.start(W, H); Work w = work(f), v = work(m); w.flow = &way; w.v[0] = v.v[0] = 40; v.v[1] = 0;
        std::vector<uint16_t> a, b; render(f, w, s, 0, a, W, H); CHECK(a == px);
        way.begin(20, 100); for (int i = 1; i < 20; ++i) way.add(20 + float(i) * 20, 100); render(f, w, s, 0, a, W, H); render(m, v, s, 0, b, W, H);
        double off = 0; int worst = 0; for (size_t i = 0; i < a.size(); ++i) { const int d = abs(a[i] - b[i]); off += d; worst = std::max(worst, d); } CHECK(off / double(a.size()) < 30 && worst < 1200); printf("path blur against motion blur: %.1f and at most %d of 32768\n", off / double(a.size()), worst);
        way.end(); render(f, w, s, 0, b, W, H); CHECK(a == b);
        way.begin(100, 300); for (int i = 1; i < 12; ++i) way.add(100, 300 - float(i) * 9); way.end(); float d; flow::Vec p = way.at(100, 250, &d); CHECK(fabsf(p.y) > 0.9f && d < 9); p = way.at(300, 100, &d); CHECK(p.x > 0.9f && d < 9);
        w.v[1] = 10; render(f, w, s, 0, b, W, H); size_t far_ = size_t((H - 5) * W + W - 40) * 4; CHECK(abs(b[far_] - px[far_]) < 300); w.v[1] = 100;
        CHECK(way.undo() && way.lines.size() == 1); render(f, w, s, 0, b, W, H); CHECK(a == b);
        way.begin(5, 5); way.end(); CHECK(way.lines.size() == 1); way.clear(); render(f, w, s, 0, b, W, H); CHECK(b == px && !way.undo());
        way.begin(50, 50); way.add(200, 50); way.again(); way.add(50, 200); way.end(); p = way.at(60, 100, nullptr); CHECK(p.y > 0.9f);
    }
    {   // The eraser through layers: colour and cover go down together; the rest stays; the small pictures agree with the large one.
        now = "rub"; const Filter& f = AREA[find("plugin.rub") - COUNT]; CHECK(f.panel == Filter::RUB); static liquify::Field gone; gone.start(W, H); Work w = work(f); w.field = &gone;
        std::vector<uint16_t> r; render(f, w, s, 0, r, W, H); CHECK(r == px); gone.stroke(); gone.dab(liquify::RUB, 200, 120, 50, 1, {1, 0}); gone.stroke(); gone.dab(liquify::RUB, 60, 60, 30, 0.5f, {1, 0}); render(f, w, s, 0, r, W, H);
        const size_t mid = size_t(120 * W + 200) * 4, half = size_t(60 * W + 60) * 4, off = size_t(200 * W + 60) * 4; for (size_t c = 0; c < 4; ++c) { CHECK(r[mid + c] < 40); CHECK(abs(int(r[half + c]) * 2 - int(px[half + c])) < 80); CHECK(r[off + c] == px[off + c]); }
        bool less = true; for (size_t i = 0; i < r.size(); ++i) less &= r[i] <= px[i]; CHECK(less); gone.clear(); render(f, w, s, 0, r, W, H); CHECK(r == px);
    }
    {   // Bubbles: nothing before it is placed; then paper in the middle, ink at the edge, the tail reaches its point, far away nothing changes.
        now = "bubble"; const Filter& f = AREA[find("plugin.bubble") - COUNT]; CHECK(f.panel == Filter::BUBBLE); std::vector<uint16_t> r; Work w = work(f); render(f, w, s, 0, r, W, H); CHECK(r == px);
        auto at = [&](int x, int y) { return &r[size_t(y * W + x) * 4]; }; auto is = [&](const uint16_t* p, int rgb) { return abs(p[2] - (rgb >> 16 & 255) * 32768 / 255) < 200 && abs(p[1] - (rgb >> 8 & 255) * 32768 / 255) < 200 && p[3] == 32768; };
        for (int kind = 0; kind <= 6; ++kind) { w = work(f); w.v[0] = kind; const int box[7] = {1, 120, 60, 320, 180, 140, 260}; memcpy(w.v + VALUES, box, sizeof box); render(f, w, s, 0, r, W, H); CHECK(is(at(220, 120), 0xfff4e0)); CHECK(!memcmp(at(20, 20), &px[size_t(20 * W + 20) * 4], 8) && !memcmp(at(W - 20, H - 20), &px[size_t((H - 20) * W + W - 20) * 4], 8)); if (kind != 5 && kind != 4) { bool ink = false; for (int y = 45; y < 80; ++y) ink |= is(at(220, y), 0x203050); CHECK(ink || kind == 6); bool tip = false; for (int y = 235; y < 262; ++y) for (int x = 130; x < 165; ++x) tip |= is(at(x, y), 0x203050); CHECK(tip); } }
    }
    {
        static Source none; const std::vector<uint16_t> bare(px.size()); put(none, W, H, bare);
        for (int i = 0; i < AREAS; ++i) {
            const Filter& f = AREA[i]; now = f.id;
            if (f.panel == Filter::LIQUIFY || f.panel == Filter::RUB || f.panel == Filter::LINES) continue;
            Work w = work(f); if (f.panel == Filter::BUBBLE) { const int box[7] = {1, 120, 60, 320, 180, 140, 260}; memcpy(w.v + VALUES, box, sizeof box); }
            std::vector<uint16_t> r; render(f, w, none, 0, r, W, H);
            CHECK((r != bare) == f.draws);
        }
    }
    {   // Frames: every kind leaves the middle alone; the ones that cut leave nothing in the corner.
        now = "border"; const Filter& f = AREA[find("plugin.border") - COUNT]; std::vector<uint16_t> r;
        for (int kind = 0; kind <= 8; ++kind) { Work w = work(f); w.v[0] = kind; render(f, w, s, 0, r, W, H); const size_t m = size_t(H / 2 * W + W / 2) * 4; CHECK(!memcmp(&r[m], &px[m], 8)); CHECK((r[3] == 0) == (kind == 5 || kind == 6 || kind == 8)); CHECK(r != px); }
    }
    std::vector<uint16_t> one; for (int i = 0; i < 200 * 130; ++i) { one.push_back(8000); one.push_back(16000); one.push_back(24000); one.push_back(32768); } put(plain, 200, 130, one);
    {   // Liquify: exact between pixels where the picture is smooth, untouched outside the brush, the small view agrees, nothing from outside the selection.
        now = "liquify"; const Filter& f = AREA[AREAS - 1]; CHECK(f.panel == Filter::LIQUIFY); std::vector<uint16_t> ramp, half; for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) { for (int c : {x * 100, y * 100, 9000, 32768}) { ramp.push_back(uint16_t(c)); half.push_back(uint16_t(x < 128 ? c : 0)); } }
        static Source r, cut; put(r, 256, 256, ramp); put(cut, 256, 256, half); static liquify::Field field; field.start(256, 256); Work w = work(f); w.field = &field; std::vector<uint16_t> out, small; render(f, w, r, 0, out, 256, 256); CHECK(out == ramp);
        for (int i = 0; i < 10; ++i) field.dab(liquify::PUSH, 100 + float(i), 128, 60, 1, {-1.3f, 0.7f}); render(f, w, r, 0, out, 256, 256); float worst = 0; bool still = true;
        for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) { const liquify::Vec d = field.at(float(x) + 0.5f, float(y) + 0.5f); const uint16_t* p = &out[size_t(y * 256 + x) * 4]; worst = std::max(worst, std::max(fabsf(p[0] - 100 * (float(x) + d.x)), fabsf(p[1] - 100 * (float(y) + d.y)))); if (hypotf(float(x - 105), float(y - 128)) > 75) still &= !memcmp(p, &ramp[size_t(y * 256 + x) * 4], 8); }
        CHECK(worst < 6 && still); printf("liquify: off by at most %.1f of 25600\n", worst); render(f, w, r, 1, small, 128, 128); worst = 0; for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) for (int c = 0; c < 4; ++c) { const size_t i = size_t(2 * y * 256 + 2 * x) * 4 + size_t(c); worst = std::max(worst, fabsf(small[size_t(y * 128 + x) * 4 + size_t(c)] - float(out[i] + out[i + 4] + out[i + 1024] + out[i + 1028]) / 4)); } CHECK(worst < 60);
        field.clear(); field.dab(liquify::PUSH, 125, 128, 60, 1, {-20, 0}); r.cut = &cut; render(f, w, r, 0, out, 256, 256); CHECK(out[(128 * 256 + 120) * 4 + 3] > 30000); w.v[2] = 1; render(f, w, r, 0, out, 256, 256); CHECK(out[(128 * 256 + 120) * 4 + 3] == 0 && out[(128 * 256 + 90) * 4 + 3] > 30000);
    }
    // The blur against the plain sum, small and large.
    for (float sigma : {1.0f, 3.0f, 7.0f, 20.0f}) {
        now = "blur"; std::vector<F4> got(32 * 32); blur(s, 0, 190, 90, 32, 32, sigma, got.data()); float worst = 0;
        const int r = int(sigma * 4) + 1;
        for (int j = 0; j < 32; j += 5) for (int i = 0; i < 32; i += 5) { double sum[4] = {}, t = 0; for (int v = -r; v <= r; ++v) for (int u = -r; u <= r; ++u) { const double k = exp(-(u * u + v * v) / (2.0 * sigma * sigma)); const F4 p = s.at(0, 190 + i + u, 90 + j + v); for (int c = 0; c < 4; ++c) sum[c] += p[c] * k; t += k; } for (int c = 0; c < 4; ++c) worst = std::max(worst, fabsf(float(sum[c] / t) - got[size_t(j * 32 + i)][c])); }
        printf("blur %.0f: off by at most %.2f of 255\n", sigma, worst * 255); CHECK(worst * 255 < 2.5f);
    }
    std::vector<std::vector<uint16_t>> shown(static_cast<size_t>(AREAS)); std::vector<std::thread> pool; std::vector<double> ms(size_t(AREAS), 0.0);
    for (int f = 0; f < AREAS; ++f) {
        const Filter& a = AREA[f]; now = a.id; Work w = work(a);
        for (int i = 0; i < a.count; ++i) CHECK(a.slider[i].min <= a.slider[i].start && a.slider[i].start <= a.slider[i].max);
        LARGE_INTEGER t0, t1, hz; QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&t0); render(a, w, s, 0, shown[size_t(f)], W, H); QueryPerformanceCounter(&t1);
        printf("%-16s %6.2f us a pixel\n", a.id, double(t1.QuadPart - t0.QuadPart) * 1e6 / double(hz.QuadPart) / (W * H));
        // Colour never exceeds alpha.
        bool ok = true; for (size_t i = 0; i < shown[size_t(f)].size(); i += 4) for (size_t c = 0; c < 3; ++c) ok &= shown[size_t(f)][i + c] <= shown[size_t(f)][i + 3] + 1 && shown[size_t(f)][i + 3] <= 32768; CHECK(ok);
        // No seams: a tile that starts elsewhere shows the same pixels.
        uint16_t t[4096]; int worst = 0; for (int at : {64, 131, 227}) { run_area(a, w, s, 0, at + 45, at - 13, t); for (int j = 0; j < 32; ++j) for (int i = 0; i < 128; ++i) { const int y = at - 13 + j, x = at + 45 + i / 4; worst = std::max(worst, abs(int(t[j * 128 + i]) - int(shown[size_t(f)][size_t(y * W + x) * 4 + size_t(i % 4)]))); } }
        if (worst > 40) printf("  seam %d\n", worst); CHECK(worst <= 40);
        // Slider at nothing: not one bit changes.
        if (a.group != 5 && strcmp(a.id, "plugin.border") && a.slider[0].min <= 0 && a.slider[0].max >= 0) { Work z = work(a); z.v[0] = 0; std::vector<uint16_t> r; render(a, z, s, 0, r, W, H); CHECK(z.same && r == px); }
        // An even colour stays, except where the filter is meant to draw.
        if (a.group == 1 || !strcmp(a.id, "plugin.sharpen") || !strcmp(a.id, "plugin.mosaic") || !strcmp(a.id, "plugin.fringe") || !strcmp(a.id, "plugin.oil") || !strcmp(a.id, "plugin.fisheye") || !strcmp(a.id, "plugin.waves")) { Work z = work(a); std::vector<uint16_t> r; render(a, z, plain, 0, r, 200, 130); int off = 0; for (size_t i = 0; i < r.size(); ++i) off = std::max(off, abs(int(r[i]) - int(one[i]))); if (off > 20) printf("  even colour off %d\n", off); CHECK(off <= 20); }
        // Seen from far away it looks like the full-size result, made smaller.
        if (strcmp(a.id, "plugin.noise") && strcmp(a.id, "plugin.dots") && strcmp(a.id, "plugin.edges") && a.group != 5) { std::vector<uint16_t> r; Work z = work(a); render(a, z, s, 1, r, W / 2, H / 2); double off = 0; for (int y = 0; y < H / 2; ++y) for (int x = 0; x < W / 2; ++x) for (int c = 0; c < 4; ++c) { int m = 0; for (int q = 0; q < 4; ++q) m += shown[size_t(f)][size_t(((y * 2 + (q >> 1)) * W + x * 2 + (q & 1)) * 4 + c)]; off += abs(m / 4 - int(r[size_t((y * W / 2 + x) * 4 + c)])); } off /= W * H; if (off / 128.5 > 3) printf("  half size off by %.1f of 255\n", off / 128.5); CHECK(off / 128.5 < 6); }
        // The ends of every slider: finite, no crash.
        for (int i = 0; i < a.count; ++i) for (int v : {a.slider[i].min, a.slider[i].max}) for (int l : {0, 2, 6}) { Work z = work(a); z.v[i] = v; prepare(a, z); run_area(a, z, s, l, 96 >> l, 96 >> l, t); run_area(a, z, s, l, -32, (H >> l), t); ++checks; }
    }
    if (argc > 1) {
        const int cols = 4, rows = (AREAS + 1 + cols - 1) / cols; std::vector<uint8_t> o(size_t(cols * W * rows * H * 3), 255);
        for (int f = 0; f <= AREAS; ++f) { const auto& r = f ? shown[size_t(f - 1)] : px; for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) for (int c = 0; c < 3; ++c) { const uint16_t* p = &r[size_t(y * W + x) * 4]; o[size_t(((rows * H - 1 - (f / cols * H + y)) * cols * W + f % cols * W + x) * 3 + c)] = uint8_t(std::min(255, (p[c] + 32768 - p[3]) * 255 / 32768)); } }
        BITMAPFILEHEADER h{0x4d42, DWORD(54 + o.size()), 0, 0, 54}; BITMAPINFOHEADER b{40, cols * W, rows * H, 1, 24, 0, 0, 0, 0, 0, 0}; FILE* q = fopen(argv[1], "wb"); fwrite(&h, 14, 1, q); fwrite(&b, 40, 1, q); fwrite(o.data(), 1, o.size(), q); fclose(q);
    }
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
