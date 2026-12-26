// Time-lapse files: every frame comes back as it was, in any order, and a damaged file is no danger.
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "../src/core/reel.h"

static int good, bad;
#define CHECK(x) do { if (x) ++good; else { ++bad; if (bad < 20) printf("line %d: %s\n", __LINE__, #x); } } while (0)
static unsigned seed = 5;
static int rnd(int n) { seed = seed * 1103515245 + 12345; return int((seed >> 16) % unsigned(n)); }
struct Pic { int w, h; std::vector<uint32_t> px; };
static std::vector<reel::Tile> cut(const Pic& p, bool all) {
    std::vector<reel::Tile> t;
    for (int y = 0; y * 32 < p.h; ++y) for (int x = 0; x * 32 < p.w; ++x) {
        reel::Tile q{x, y, {}};
        for (int i = 0; i < 1024; ++i) { const int a = x * 32 + i % 32, b = y * 32 + i / 32; q.px[i] = a < p.w && b < p.h ? p.px[size_t(b * p.w + a)] : uint32_t(rnd(99)); }
        t.push_back(q);
    }
    (void)all;
    return t;
}
static bool shows(reel::Reader& r, int i, const Pic& p) { return r.show(i) && r.w == p.w && r.h == p.h && r.px == p.px; }
static std::string bytes(const std::wstring& f) { std::string s; FILE* q = _wfopen(f.c_str(), L"rb"); char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, q)) > 0) s.append(b, n); fclose(q); return s; }
static void write(const std::wstring& f, const std::string& s) { FILE* q = _wfopen(f.c_str(), L"wb"); fwrite(s.data(), 1, s.size(), q); fclose(q); }

int main() {
    wchar_t dir[300];
    GetTempPathW(300, dir);
    const std::wstring f = std::wstring(dir) + L"sai2_reel_test.reel", g = std::wstring(dir) + L"sai2_reel_test2.reel";
    _wremove(f.c_str());
    std::vector<Pic> all;
    Pic p{333, 170, {}};
    p.px.assign(size_t(p.w * p.h), 0xffffff);
    CHECK(reel::available());
    {
        reel::Writer w;
        CHECK(w.open(f, {L"", L"新画布 1"}));
        for (int i = 0; i < 150; ++i) {
            if (i == 70) { p = {200, 260, {}}; p.px.assign(size_t(p.w * p.h), 0xffffff); }
            for (int k = 0; k < 300; ++k) p.px[size_t(rnd(40) + 3 * i % 150) + size_t((rnd(20) + i) * p.w)] = uint32_t(rnd(256) * 65536 + rnd(256) * 257);
            CHECK(w.wants_all(p.w, p.h) == (i == 0 || i == 70));
            CHECK(w.add(1000 * i, p.w, p.h, cut(p, false)) == 1);
            CHECK(w.add(1000 * i + 1, p.w, p.h, cut(p, false)) == 0);
            all.push_back(p);
            if (i == 100) CHECK(w.rename({L"D:\\画\\一.sai2", L"一.sai2"}));
        }
    }
    {
        reel::Reader r;
        CHECK(r.open(f) && r.frames() == 150 && r.info().art == L"D:\\画\\一.sai2" && r.info().name == L"一.sai2");
        for (int i = 0; i < 150; ++i) CHECK(shows(r, i, all[size_t(i)]) && r.when(i) == 1000 * i);
        for (int k = 0; k < 60; ++k) { const int i = rnd(150); CHECK(shows(r, i, all[size_t(i)])); }
        CHECK(!r.show(150) && !r.show(-1));
        int w, h;
        r.largest(&w, &h);
        CHECK(w == 333 && h == 260);
    }
    {   // going on later, while someone looks at it
        reel::Reader r;
        CHECK(r.open(f));
        reel::Writer w;
        CHECK(w.open(f, {L"D:\\画\\一.sai2", L"一.sai2"}) && w.wants_all(p.w, p.h));
        p.px[5] = 0x123456;
        CHECK(w.add(999999, p.w, p.h, cut(p, true)) == 1);
        all.push_back(p);
        w.close();
        CHECK(r.open(f) && r.frames() == 151 && shows(r, 150, p) && shows(r, 3, all[3]));
    }
    const std::string whole = bytes(f);
    printf("%d frames in %d KB\n", 151, int(whole.size() / 1024));
    for (size_t n = 0; n < whole.size(); n += 1 + whole.size() / 60) {      // cut off anywhere
        write(g, whole.substr(0, n));
        reel::Reader r;
        const bool ok = r.open(g);
        CHECK(ok == (n >= 8));
        const int have = r.frames();
        if (have) CHECK(shows(r, have - 1, all[size_t(have - 1)]));
        r.close();
        if (!ok) continue;
        reel::Writer w;
        CHECK(w.open(g, {L"", L"x"}) && w.add(5, p.w, p.h, cut(p, true)) == 1);
        w.close();
        CHECK(r.open(g) && r.frames() == have + 1 && shows(r, have, p) && r.info().name == L"x");
    }
    for (int k = 0; k < 150; ++k) {             // a byte changed anywhere: wrong pictures at worst
        std::string s = whole;
        for (int q = 0; q < 3; ++q) s[size_t(rnd(32768)) * 7919 % s.size()] ^= char(1 + rnd(255));
        write(g, s);
        reel::Reader r;
        if (r.open(g)) for (int i = 0; i < r.frames(); i += 9) r.show(i);
        ++good;
    }
    write(g, "something else");
    reel::Writer w;
    CHECK(!w.open(g, {L"", L"x"}) && bytes(g) == "something else");
    _wremove(f.c_str());
    _wremove(g.c_str());
    printf("reel: %d good, %d bad\n", good, bad);
    return bad != 0;
}
