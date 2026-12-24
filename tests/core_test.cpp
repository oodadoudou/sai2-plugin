#include <stdio.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <set>
#include "../src/core/theme.h"
#include "../src/sai.h"
#include "tables.inc"
using namespace theme;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main() {
    uint32_t out[COLORS];
    std::wstring err;
    for (const uint32_t* official : {LIGHT_TABLE, DARK_TABLE}) {      // untouched theme = official, bit for bit
        Theme t; build_table(t, official, out);
        CHECK(!memcmp(out, official, sizeof out));
    }
    std::set<int> seen;                                              // no entry belongs to two roles
    std::set<std::string> keys;
    for (int r = 0; r < ROLE_COUNT; ++r) {
        CHECK(role(r).key && role(r).label && keys.insert(role(r).key).second);
        CHECK(role(r).parent < 0 || role(role(r).parent).parent < 0);
        CHECK(seen.insert(role(r).base).second);
        for (int i : role(r).members) { CHECK(i >= 2 && i < COLORS); CHECK(seen.insert(i).second); }
    }
    for (int i : {53, 54, 63, 64, 121, 122}) CHECK(!seen.count(i));   // change one and SAI2's icons vanish
    for (int s = 0; s < 2; ++s) for (int r = 0; r < ROLE_COUNT; ++r) {   // setting the official colour changes nothing
        const uint32_t* official = s ? DARK_TABLE : LIGHT_TABLE;
        Theme t; t.set[r] = true; t.color[r] = official[role(r).base] & 0xffffff;
        build_table(t, official, out);
        for (int i = 0; i < COLORS; ++i) {
            const uint32_t a = out[i], b = official[i];
            CHECK((a >> 24) == (b >> 24));
            for (int k = 0; k < 24; k += 8) CHECK(abs(int(a >> k & 255) - int(b >> k & 255)) <= 1);
        }
        t.color[r] = 0x336699; build_table(t, official, out);        // and only its own entries ever change
        CHECK((out[role(r).base] & 0xffffff) == 0x336699);
        std::set<int> own;
        for (int q = 0; q < ROLE_COUNT; ++q) if (q == r || role(q).parent == r) { own.insert(role(q).base); own.insert(role(q).members.begin(), role(q).members.end()); }
        if (r == TITLE) own.insert({273, 274, 275, 276});
        if (r == TITLE_TEXT) own.insert(288);
        for (int i = 0; i < COLORS; ++i) if (!own.count(i)) CHECK(out[i] == official[i]);
        for (uint32_t c : {0u, 0xffffffu}) { t.color[r] = c; build_table(t, official, out); CHECK((out[role(r).base] & 0xffffff) == safe_color(c)); CHECK(out[0] == COLORS); }
    }
    for (const Theme& t : builtin()) if (t.mono) {                   // single tint: no strong colour left, markers untouched
        build_table(t, LIGHT_TABLE, out);
        for (int i = 2; i < COLORS; ++i) {
            const int r_ = out[i] >> 16 & 255, g_ = out[i] >> 8 & 255, b_ = out[i] & 255;
            if (i == 53 || i == 54 || i == 63 || i == 64 || i == 121 || i == 122) CHECK(out[i] == LIGHT_TABLE[i]);
            else CHECK(std::max({r_, g_, b_}) - std::min({r_, g_, b_}) <= 14);
        }
    }
    for (int i = 0; i < 4096; ++i) {                                 // colour conversions round trip
        const uint32_t c = (i * 2654435761u) >> 8 & 0xffffff; double h, s, v; uint32_t back;
        rgb_to_hsv(c, &h, &s, &v); CHECK(h >= 0 && h < 360); CHECK(hsv_to_rgb(h, s, v) == c);
        CHECK(parse_hex(to_hex(c), &back) && back == c);
    }
    uint32_t c;
    CHECK(parse_hex(L"#C0C0C0", &c) && c == 0xc0c0c0); CHECK(parse_hex(L" abc ", &c) && c == 0xaabbcc); CHECK(parse_hex(L"＃Ａ０b1C2", &c) && c == 0xa0b1c2);
    for (const wchar_t* bad : {L"", L"#", L"#12345", L"#1234567", L"xyzxyz", L"12#456", L"-12345"}) CHECK(!parse_hex(bad, &c));
    CHECK(fabs(contrast(0, 0xffffff) - 21) < 0.01);
    for (const Theme& t : builtin()) {                               // presets survive a file, and are readable
        Theme back; CHECK(parse(serialize(t), &back, &err) && back == t);
        const uint32_t* o = t.base ? DARK_TABLE : LIGHT_TABLE;
        CHECK(contrast(color_of(t, TEXT, o), color_of(t, PANEL, o)) >= 7);
        CHECK(contrast(color_of(t, TEXT, o), color_of(t, WINDOW, o)) >= 7);
        CHECK(contrast(color_of(t, TEXT, o), color_of(t, FIELD, o)) >= 7);
        for (auto p : {std::pair<int, int>{TEXT, SELECTED}, {TEXT, HOVER}, {BUTTON_TEXT, BUTTON}, {TITLE_TEXT, TITLE}, {TEXT, SLIDER}}) {
            const double c = contrast(color_of(t, p.first, o), color_of(t, p.second, o));
            CHECK(contrast(color_of(t, BUTTON, o), 0xffffff) >= 2.4);           // SAI2's button icons are always white
            const double least = p.first == BUTTON_TEXT ? 2.6 : 3.9;       // SAI2's own: 2.96 and 3.91
            CHECK(c >= least);
            if (c < least) printf("  %s %s on %s %.2f\n", utf8(t.name).c_str(), role(p.first).key, role(p.second).key, c);
        }
    }
    Theme odd; odd.name = L"我的配色 = ; 🎨"; odd.base = 1; odd.font = L"宋体"; odd.pixel = true; odd.mono = true; odd.set[TEXT] = true; odd.color[TEXT] = 0x123456;
    Theme back; CHECK(parse(serialize(odd), &back, &err) && back == odd);
    Theme keep = odd;                                                // broken files are refused and change nothing
    for (std::string bad : {std::string(), std::string("hello"), std::string("SAI2 theme 2\nname=x"), std::string("SAI2 theme 1\nbase=blue"), std::string("SAI2 theme 1\ntext=#12"), std::string(70000, 'a'), std::string("\0\1\2\xff", 4)}) {
        err.clear(); CHECK(!parse(bad, &back, &err)); CHECK(!err.empty()); CHECK(back == keep);
    }
    CHECK(parse("\xef\xbb\xbfSAI2 theme 1\r\nname=a\r\nfuture=1\r\ntext=#010203\r\n", &back, &err) && back.name == L"a" && back.color[TEXT] == 0x010203);
    CHECK(wide("\xff\xe4\xb8") .size() >= 1);
    CHECK(sai::host_for_text(0xf8c9aaab4c6ecae7ull)); CHECK(!sai::host_for_text(0)); CHECK(!sai::host_for_text(0xcd14c8c56837c042ull));
    CHECK(!sai::detect());                                           // this program is not SAI2
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
