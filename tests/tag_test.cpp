#include <stdio.h>
#include <string.h>
#include "../src/core/tag.h"
using namespace filters;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
int main() {
    unsigned seed = 7;
    auto rnd = [&](int n) { seed = seed * 1103515245 + 12345; return int((seed >> 16) % unsigned(n)); };
    int kinds = 0;
    for (int i = 0; i < total(); ++i) if (tag::can(filter(i))) {
        const Filter& f = filter(i); ++kinds;
        for (int t = 0; t < 200; ++t) {
            int v[ALL] = {}, back[ALL];
            for (int k = 0; k < f.count; ++k) v[k] = f.slider[k].min + rnd(f.slider[k].max - f.slider[k].min + 1);
            v[SLIDERS] = rnd(32768) << 9 & 0xffffff; v[SLIDERS + 1] = 0xffffff;
            if (f.panel == Filter::CURVE) for (int c = 0; c < CHANNELS; ++c) { int* k = v + VALUES + c * (1 + KNOTS); k[0] = 2 + rnd(KNOTS - 1); for (int q = 0; q < k[0]; ++q) k[1 + q] = (q * 255 / (k[0] - 1)) << 8 | rnd(256); }
            const std::wstring n = tag::write(t & 1 ? std::wstring(300, L'长') : L"我的曲线 2", f, v);
            const Filter* g = nullptr;
            CHECK(int(n.size()) <= tag::LONGEST); CHECK(tag::read(n.c_str(), &g, back) && g == &f && !memcmp(v, back, sizeof v)); if (!(t & 1)) CHECK(tag::title(n) == L"我的曲线 2");
            for (size_t cut = 0; cut < n.size(); cut += 3) CHECK(!tag::read(n.substr(0, cut).c_str(), &g, back));      // half a name is no live layer
            std::wstring bad = n; bad[n.size() - 1 - size_t(rnd(20))] = wchar_t(33 + rnd(90)); tag::read(bad.c_str(), &g, back);
        }
    }
    const Filter* g; int v[ALL];
    CHECK(kinds == 10); for (const wchar_t* n : {L"", L"图层 1", L"⟨", L"⟨⟩", L"⟨lut:⟩", L"⟨curves:⟩", L"⟨motion:000000⟩"}) CHECK(!tag::read(n, &g, v)); CHECK(!tag::read(nullptr, &g, v));
    printf("%d kinds, %d checks, %d failed\n", kinds, checks, failed); return failed != 0;
}
