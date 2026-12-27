// How long each filter takes on a large canvas. Not part of the test run: build and start it by hand.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>
#include "../src/core/area.h"
#include "../src/core/flow.h"
#include "../src/core/liquify.h"
using namespace filters;

static double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static int W = 4096, H = 4096;
constexpr int VIEW_W = 2560, VIEW_H = 1376, VIEW_LEVELS = 3;

template <class F> static double all_tiles(int threads, F work, int w = W, int h = H) {
    std::atomic<int> next{0};
    std::vector<std::thread> crew;
    const double t = now();
    for (int i = 0; i < threads; ++i) crew.emplace_back([&] { alignas(16) uint16_t out[4096]; for (int k; (k = next++) < (w / 32) * (h / 32);) work(k % (w / 32) * 32, k / (w / 32) * 32, out); });
    for (auto& c : crew) c.join();
    return now() - t;
}

int main(int argc, char** argv) {
    if (argc > 3) { W = atoi(argv[2]) & ~31; H = atoi(argv[3]) & ~31; }
    static Source s;
    s.width = W; s.height = H; s.full = 32768;
    Level& v = s.level[0];
    v.x0 = v.y0 = 0; v.x1 = W / 32; v.y1 = H / 32; v.left = v.top = 0; v.right = W; v.bottom = H;
    for (int ty = 0; ty < v.y1; ++ty) for (int tx = 0; tx < v.x1; ++tx) {
        std::unique_ptr<uint16_t[]> t(new uint16_t[4096]);
        for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
            const float X = float(tx * 32 + x), Y = float(ty * 32 + y), a = 0.6f + 0.4f * sinf(X * 0.003f);
            const float c[4] = {(0.5f + 0.5f * sinf(X * 0.05f)) * a, (0.5f + 0.5f * cosf(Y * 0.03f)) * a, (0.5f + 0.5f * sinf((X + Y) * 0.01f)) * a, a};
            for (int i = 0; i < 4; ++i) t[size_t(y * 32 + x) * 4 + size_t(i)] = uint16_t(c[i] * 32768);
        }
        v.flat.push_back(0); v.tile.push_back(t.get()); v.own.push_back(std::move(t));
    }
    const double t0 = now();
    for (int l = 1; l < Source::LEVELS; ++l) s.smaller(l);
    printf("%d x %d, copies in smaller sizes %.0f ms\n%-22s %8s %8s\n", W, H, now() - t0, "filter", "view", "all");
    static liquify::Field field; field.start(W, H); field.stroke();
    double d = now();
    for (int i = 0; i < 200; ++i) field.dab(liquify::PUSH, 500.f + float(i) * 15, 2000, 300, 0.6f, {15, 0});
    printf("%-22s %8.2f ms each\n", "liquify dab r300", (now() - d) / 200);
    const int cores = int(std::thread::hardware_concurrency());
    for (int i = 0; i < total(); ++i) {
        const Filter& f = filter(i);
        if (f.panel >= Filter::LIQUIFY) { if (f.panel != Filter::LIQUIFY) continue; }
        if (argc > 1 && !strstr(f.id, argv[1])) continue;
        static Work w; w = Work{};
        for (int k = 0; k < f.count; ++k) w.v[k] = f.slider[k].start;
        w.v[SLIDERS] = 0x204060; w.v[SLIDERS + 1] = 0xffe0c0;
        for (int c = 0; c < CHANNELS; ++c) curve_reset(w.v + VALUES + c * (1 + KNOTS));
        w.field = &field;
        if (i < COUNT && f.count) w.v[0] = f.slider[0].min + (f.slider[0].max - f.slider[0].min) / 3;     // some start where they change nothing
        prepare(f, w);
        auto one = [&](int x, int y, uint16_t* out) { if (i < COUNT) run(f, w, 1024, out, v.tile[size_t(y / 32 * v.x1 + x / 32)]); else run_area(f, w, s, 0, x, y, out); };
        const double b = all_tiles(cores, one);
        double view = 0;
        for (int l = 0; l < VIEW_LEVELS; ++l) {
            auto part = [&](int x, int y, uint16_t* out) { if (i < COUNT) run(f, w, 1024, out, v.tile[0]); else run_area(f, w, s, l, x, y, out); };
            view = std::max(view, all_tiles(cores, part, std::min(VIEW_W, W >> l), std::min(VIEW_H, H >> l)));
        }
        printf("%-22s %8.0f %8.0f%s\n", f.id, view, b, w.same ? "  (changes nothing)" : "");
        fflush(stdout);
    }
}
