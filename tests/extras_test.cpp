// The small windows' own work: palettes, moving pictures, the thing a picture is printed on, the sound of a pen.
// With a file name: also a moving picture to look at with another program.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "../src/core/gif.h"
#include "../src/core/mock.h"
#include "../src/core/palette.h"
#include "../src/core/pen_noise.h"
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 30) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static int far_(uint32_t a, uint32_t b) { int d = 0; for (int i = 0; i < 24; i += 8) d = std::max(d, abs(int(a >> i & 255) - int(b >> i & 255))); return d; }

// Reads a GIF back the way a viewer does: every frame as it is seen, 0 where nothing is.
static bool read_gif(const std::string& f, int* w, int* h, std::vector<std::vector<uint32_t>>* frames, std::vector<int>* wait) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(f.data()); const size_t n = f.size(); size_t at = 13;
    if (n < 14 || memcmp(p, "GIF89a", 6)) return false;
    *w = p[6] | p[7] << 8; *h = p[8] | p[9] << 8;
    std::vector<uint32_t> common, screen(size_t(*w) * size_t(*h), 0);
    auto colours = [&](int bits) { std::vector<uint32_t> c; for (int i = 0; i < 1 << bits && at + 3 <= n; ++i, at += 3) c.push_back(0xff000000u | uint32_t(p[at]) << 16 | uint32_t(p[at + 1]) << 8 | p[at + 2]); return c; };
    if (p[10] & 128) common = colours((p[10] & 7) + 1);
    int clear = -1, how = 0, time = 0;
    while (at < n) {
        const int kind = p[at++];
        if (kind == 0x3b) return at == n;
        if (kind == 0x21) {
            if (at + 1 >= n) return false;
            if (p[at] == 0xf9) { how = p[at + 2] >> 2 & 7; time = p[at + 3] | p[at + 4] << 8; clear = p[at + 2] & 1 ? p[at + 5] : -1; }
            for (++at; at < n && p[at]; at += size_t(p[at]) + 1) {}
            ++at;
            continue;
        }
        if (kind != 0x2c || at + 9 > n) return false;
        const int x0 = p[at] | p[at + 1] << 8, y0 = p[at + 2] | p[at + 3] << 8, fw = p[at + 4] | p[at + 5] << 8, fh = p[at + 6] | p[at + 7] << 8, flags = p[at + 8];
        at += 9;
        if (x0 + fw > *w || y0 + fh > *h || flags & 64) return false;
        const std::vector<uint32_t> own = flags & 128 ? colours((flags & 7) + 1) : common;
        const int least = p[at++];
        std::string data;
        while (at < n && p[at]) { data.append(f, at + 1, p[at]); at += size_t(p[at]) + 1; }
        ++at;
        const int CLEAR = 1 << least, END = CLEAR + 1;
        std::vector<std::pair<int, uint8_t>> table(4096); std::vector<int> length(4096, 1);
        int next = END + 1, bits = least + 1, before = -1; size_t bit = 0; std::vector<uint8_t> out; bool ended = false;
        while (bit + size_t(bits) <= data.size() * 8) {
            int code = 0; for (int i = 0; i < bits; ++i, ++bit) code |= (uint8_t(data[bit / 8]) >> (bit % 8) & 1) << i;
            if (code == CLEAR) { next = END + 1; bits = least + 1; before = -1; continue; }
            if (code == END) { ended = true; break; }
            std::vector<uint8_t> s;
            auto spell = [&](int c) { s.clear(); while (c > END) { s.push_back(table[size_t(c)].second); c = table[size_t(c)].first; } s.push_back(uint8_t(c)); std::reverse(s.begin(), s.end()); };
            if (code > next || (code == next && before < 0)) return false;
            if (code == next) { spell(before); s.push_back(s[0]); } else spell(code);
            if (before >= 0 && next < 4096) { table[size_t(next++)] = {before, s[0]}; if (next == 1 << bits && bits < 12) ++bits; }
            out.insert(out.end(), s.begin(), s.end());
            before = code;
        }
        if (!ended || out.size() != size_t(fw) * size_t(fh)) return false;
        for (int y = 0; y < fh; ++y) for (int x = 0; x < fw; ++x) { const int c = out[size_t(y * fw + x)]; if (c != clear) { if (size_t(c) >= own.size()) return false; screen[size_t((y0 + y) * *w + x0 + x)] = own[size_t(c)]; } }
        frames->push_back(screen); wait->push_back(time);
        if (how == 2) for (int y = 0; y < fh; ++y) for (int x = 0; x < fw; ++x) screen[size_t((y0 + y) * *w + x0 + x)] = 0;
        clear = -1; how = 0;
    }
    return false;
}

int main(int argc, char** argv) {
    // ---- palettes
    {
        const uint32_t c[5] = {0x202040, 0xc03030, 0x30a040, 0x4080e0, 0xf0e8d0};
        std::vector<uint32_t> px;
        for (int i = 0; i < 5; ++i) for (int k = 0; k < 1000 * (i + 1); ++k) px.push_back(0xff000000u | c[i]);
        auto s = palette::extract(px.data(), px.size(), 5);
        CHECK(s.size() == 5);
        float sum = 0; for (auto& q : s) sum += q.part; CHECK(fabsf(sum - 1) < 0.001f);
        for (int i = 0; i < 5; ++i) { bool found = false; for (auto& q : s) found |= far_(q.rgb, c[i]) <= 3 && fabsf(q.part - float(i + 1) / 15) < 0.01f; CHECK(found); }
        for (size_t i = 1; i < s.size(); ++i) CHECK(palette::lightness(s[i - 1].rgb) <= palette::lightness(s[i].rgb));
        CHECK(palette::extract(px.data(), px.size(), 12).size() == 5);          // not more than there are
        std::vector<uint32_t> none(500, 0x10ffffff); CHECK(palette::extract(none.data(), none.size(), 5).empty()); CHECK(palette::extract(nullptr, 0, 5).empty());
        for (int n : {1, 2, 3, 8, 20}) { std::vector<uint32_t> g; for (int i = 0; i < 60000; ++i) g.push_back(0xff000000u | uint32_t(i * 2654435761u) >> 8); auto q = palette::extract(g.data(), g.size(), n); CHECK(int(q.size()) <= n && !q.empty()); }
        std::vector<palette::Kept> k{{"\xE5\xA4\xA9=\xE7\xA9\xBA", {0x123456, 0xffffff, 0}}, {"b", {0xabcdef}}};
        auto back = palette::read(palette::text(k));
        CHECK(back.size() == 2 && back[0].name == k[0].name && back[0].rgb == k[0].rgb && back[1].rgb == k[1].rgb);
        palette::read(""); palette::read("\n\n=\n#=\nx=zz,12,\n"); palette::read(std::string("a\0b", 3));
        CHECK(palette::lightness(0) < 0.01 && palette::lightness(0xffffff) > 0.99);
    }
    // ---- moving pictures
    {
        const int w = 131, h = 77;
        gif::Writer g(w, h);
        std::vector<std::vector<uint32_t>> in;
        for (int f = 0; f < 5; ++f) {
            std::vector<uint32_t> px(size_t(w * h));
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                uint32_t c = 0xffffffffu;
                if (f == 3) c = hypotf(float(x - 60), float(y - 38)) < 30 ? 0xffc04020u : 0;            // see-through
                else if (f == 4) c = 0xff000000u | uint32_t(x * 255 / w) << 16 | uint32_t(y * 255 / h) << 8 | uint32_t((x + y) & 255);      // many colours
                else if (hypotf(float(x - 20 - f * 30), float(y - 38)) < 14) c = 0xff2060c0u;
                px[size_t(y * w + x)] = c;
            }
            in.push_back(px); g.add(px.data(), 7 + f);
        }
        const std::string file = g.done();
        int rw = 0, rh = 0; std::vector<std::vector<uint32_t>> out; std::vector<int> wait;
        CHECK(read_gif(file, &rw, &rh, &out, &wait)); CHECK(rw == w && rh == h && out.size() == 5);
        for (size_t f = 0; f < out.size() && f < in.size(); ++f) {
            CHECK(wait[f] == 7 + int(f));
            int worst = 0, holes = 0; double sum = 0;
            for (size_t i = 0; i < in[f].size(); ++i) { if ((in[f][i] >> 24 > 127) != (out[f][i] != 0)) ++holes; else if (out[f][i]) { const int d = far_(in[f][i], out[f][i]); worst = std::max(worst, d); sum += d; } }
            CHECK(holes == 0); CHECK(f == 4 ? sum / double(in[f].size()) < 9 : worst <= 2);
            if (f == 4) printf("gradient: mean %.1f, worst %d\n", sum / double(in[f].size()), worst);
        }
        CHECK(file.find("NETSCAPE2.0") != std::string::npos);
        if (argc > 1) if (FILE* o = fopen(argv[1], "wb")) { fwrite(file.data(), 1, file.size(), o); fclose(o); }
        gif::Writer one(1, 1); const uint32_t dot = 0xff010203; one.add(&dot, 5); out.clear(); wait.clear(); CHECK(read_gif(one.done(), &rw, &rh, &out, &wait) && out.size() == 1 && far_(out[0][0], dot) <= 2);
    }
    // ---- printed on things
    {
        const int w = 64, h = 48;
        std::vector<uint32_t> px(size_t(w * h), 0xffff0000u);
        for (int kind = 0; kind < mock::KINDS; ++kind) for (int turn = 0; turn < 4; ++turn) {
            mock::Shot s; s.kind = kind; s.yaw = float(turn) * 1.4f; s.pitch = float(turn) * 0.3f - 0.1f;
            std::vector<uint32_t> a(160 * 160, 1), b(160 * 160, 2);
            mock::render(s, px.data(), w, h, 160, 160, 0, 160, false, a.data());
            for (int y = 0; y < 160; y += 7) mock::render(s, px.data(), w, h, 160, 160, y, std::min(160, y + 7), false, b.data());
            CHECK(a == b);                          // in pieces it is the same
            int red = 0; for (uint32_t c : a) { red += int(c >> 16 & 255) > 90 && int(c >> 8 & 255) < 70 && int(c & 255) < 70; CHECK(c >> 24 == 0); }
            if (turn == 0) CHECK(red > 1500);       // seen from the front the picture is there
        }
        mock::Shot s; std::vector<uint32_t> o(40 * 40);
        for (int kind = 0; kind < mock::KINDS; ++kind) { s.kind = kind; for (int q = 0; q < 3; ++q) { const int a = q == 1 ? 3000 : 1, b = q == 2 ? 3000 : 1; std::vector<uint32_t> thin(3000, 0x80ffffffu); mock::render(s, thin.data(), a, b, 40, 40, 0, 40, true, o.data()); } }     // silly shapes: no crash
    }
    // ---- the pen
    for (int kind = 0; kind < PenNoise::KINDS; ++kind) {
        PenNoise p;
        std::vector<int16_t> a(PenNoise::RATE);
        auto loud = [&](size_t from) { double s = 0; for (size_t i = from; i < a.size(); ++i) s += double(a[i]) * a[i]; return sqrt(s / double(a.size() - from)); };
        p.fill(a.data(), int(a.size()), 0, kind, 1); CHECK(loud(0) == 0);                   // at rest: silence
        p.fill(a.data(), int(a.size()), 300, kind, 0.4f); const double slow = loud(20000); int jump = 0; for (int i = 1; i < 40; ++i) jump = std::max(jump, abs(a[size_t(i)] - a[size_t(i - 1)])); CHECK(jump < 400);
        p.fill(a.data(), int(a.size()), 2500, kind, 0.4f); const double fast = loud(20000);
        p.fill(a.data(), int(a.size()), 2500, kind, 1); const double full = loud(20000); int most = 0; for (int16_t v : a) most = std::max(most, abs(int(v)));
        p.fill(a.data(), int(a.size()), 0, kind, 1); p.fill(a.data(), int(a.size()), 0, kind, 1);
        printf("pen %d: slow %.0f fast %.0f full %.0f most %d\n", kind, slow, fast, full, most);
        CHECK(slow > 60); CHECK(fast > slow * 1.3); CHECK(full > fast * 1.5); CHECK(most < 32000); CHECK(loud(20000) < 1);
        p.fill(a.data(), int(a.size()), 1e9f, kind, 1); p.fill(a.data(), int(a.size()), 2500, 99, 1);
    }
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
