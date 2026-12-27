#include "../src/core/film.h"
#include <math.h>
#include <stdio.h>
#include <algorithm>
using namespace film;
static int checks, failed;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static Track track(std::vector<int> holds) { Track t; for (int h : holds) { Cel c; c.hold = h; t.cels.push_back(c); } return t; }

int main() {
    std::wstring p;
    CHECK(hold_of(L"眨眼 ×3", &p) == 3 && p == L"眨眼");
    CHECK(hold_of(L"眨眼", &p) == 1 && p == L"眨眼");
    CHECK(hold_of(L"12", &p) == 1 && p == L"12");
    CHECK(hold_of(L"×2", &p) == 2 && p.empty());
    CHECK(hold_of(L"a ×0", &p) == 1 && p == L"a ×0");
    CHECK(hold_of(L"a ×121", &p) == 1);
    CHECK(hold_of(L"a ×99999", &p) == 1);
    for (int i = 1; i <= MOST_HOLD; ++i) for (const wchar_t* n : {L"", L"图层", L"3", L"a b"}) { const int h = hold_of(with_hold(n, i), &p); CHECK(h == i && p == n); }
    CHECK(is_track(L"头发 动画") && !is_track(L"头发") && as_track(L"头发") == L"头发 动画" && as_track(L"动画 2") == L"动画 2" && as_track(L"") == L"动画");
    CHECK(next_name({}) == L"1" && next_name({L"1", L"2"}) == L"3" && next_name({L"图层"}) == L"2" && next_name({L"7"}) == L"8");

    const Track a = track({1, 3, 2});
    CHECK(a.length() == 6 && a.at(0) == 0 && a.at(1) == 1 && a.at(3) == 1 && a.at(4) == 2 && a.at(6) == 0 && a.start(2) == 4);
    CHECK(track({}).at(3) == -1 && total({}) == 0 && total({track({})}) == 0);
    CHECK(total({a}) == 6 && total({a, track({4})}) == 12 && total({track({100, 99}), track({50, 48})}) == 199);
    std::vector<Shot> s = shots({a});
    CHECK(s.size() == 3 && s[1].start == 1 && s[1].ticks == 3 && s[2].cel[0] == 2);
    s = shots({a, track({2, 2}), track({})});
    int sum = 0;
    for (size_t i = 0; i < s.size(); ++i) { CHECK(s[i].start == sum && s[i].cel[2] == -1 && (!i || s[i].cel != s[i - 1].cel)); sum += s[i].ticks; }
    CHECK(sum == 12);
    CHECK((order(4, BACK_AND_FORTH) == std::vector<int>{0, 1, 2, 3, 2, 1}) && (order(2, BACK_AND_FORTH) == std::vector<int>{0, 1}) && order(1, BACK_AND_FORTH).size() == 1 && order(0, LOOP).empty() && order(5, ONCE).size() == 5);
    for (int fps = 1; fps <= 50; ++fps) { int all = 0; for (int i = 0; i < fps * 3; ++i) { const int d = delay(i, i + 1, fps); CHECK(d >= 2); all += d; } CHECK(all == 300); }

    const Box b{20, 30, 120, 190};
    for (int way = 0; way < WAYS; ++way) for (int side = 0; side < SIDES; ++side) {
        if (way == SLIDE || way == BLINK) continue;
        Move m; m.way = way; m.side = side; m.much = 1;
        float most = 0, jump = 0;
        for (float t : {0.0f, 1.0f}) for (float y = 30; y <= 190; y += 20) for (float x = 20; x <= 120; x += 20) { const Spot q = source(m, b, t, {x, y}); CHECK(fabsf(q.x - x) < 0.02f && fabsf(q.y - y) < 0.02f); }
        for (int i = 0; i < 24; ++i) for (float y = 30; y <= 190; y += 20) for (float x = 20; x <= 120; x += 20) {
            const Spot q = source(m, b, float(i) / 24, {x, y}), n = source(m, b, float(i + 1) / 24, {x, y});
            CHECK(std::isfinite(q.x) && std::isfinite(q.y));
            most = std::max(most, hypotf(q.x - x, q.y - y)); jump = std::max(jump, hypotf(q.x - n.x, q.y - n.y));
        }
        CHECK(way == FADE ? most == 0 : most > 3 && most < (way == TURNING ? 200 : 140) && jump < (way == BOUNCE ? 90 : 48));
        m.much = 0;
        const Spot q = source(m, b, 0.3f, {40, 50});
        CHECK(way == TURNING || fabsf(q.x - 40) < 1e-3f && fabsf(q.y - 50) < 1e-3f);
        if (way == FLOW || way == SWING || way == BREATHE || way == BOUNCE) {
            m.much = 1;
            const bool up = side == BELOW || side == ABOVE;
            const Spot root{up ? 70.0f : side == LEFT ? 20.0f : 120.0f, up ? (side == BELOW ? 190.0f : 30.0f) : 110.0f};
            for (int i = 0; i < 12; ++i) { if (way == BOUNCE && i > 2 && i < 10) continue; const Spot r = source(m, b, float(i) / 12, root); CHECK(fabsf(r.x - root.x) < 0.01f && fabsf(r.y - root.y) < 0.01f); }
        }
    }

    for (int how = 0; how < EASES; ++how) { CHECK(ease(how, 0) == 0 && fabsf(ease(how, 1) - 1) < 1e-6f); for (float t = 0; t <= 1; t += 0.05f) CHECK(ease(how, t) > -0.01f && ease(how, t) < 1.12f); }
    {
        Move m; m.way = BLINK; m.much = 1; m.pace = 2;
        const std::vector<Still> s = stills(m, 10);
        CHECK(s.size() == 4 && s[0].t == 0 && s[0].hold == 60 && s[2].t == 1 && s[2].hold == 2 && stills(m, 40)[0].hold == MOST_HOLD);
        const Spot low = source(m, b, 1, {70, 190}), up = source(m, b, 1, {70, 182}), out_ = source(m, b, 1, {70, 175});
        CHECK(low.y == 190 && up.y > 29 && up.y < 40 && out_.y < 0);
        m.way = SLIDE; m.dx = 1.5f; m.dy = -0.5f; m.grow = 0.4f; m.angle = 1; 
        for (bool enter : {false, true}) for (int how = 0; how < EASES; ++how) {
            m.enter = enter; m.ease = how;
            const std::vector<Still> v = stills(m, 9);
            CHECK(v.size() == 9 && (enter ? v.back() : v.front()).t == 0 && fabsf((enter ? v.front() : v.back()).t - 1) < 1e-5f);
        }
        for (float t : {0.0f, 0.3f, 1.0f}) { const Spot f = target(m, b, t, {33, 77}), r = source(m, b, t, f); CHECK(hypotf(r.x - 33, r.y - 77) < 1e-3f); }
        const Spot c = target(m, b, 1, {70, 110});
        CHECK(fabsf(c.x - 220) < 1e-3f && fabsf(c.y - 30) < 1e-3f);
        m.fade = true;
        CHECK(strength(m, 0) == 1 && strength(m, 1) == 0 && strength(m, 1.1f) == 0 && strength(m, -0.1f) == 1);
    }

    const int W = 97, H = 131;
    std::vector<uint16_t> px(size_t(W * H * 4)), out(px.size());
    CHECK(bounds(px.data(), W, H).empty());
    warp(px.data(), W, H, bounds(px.data(), W, H), Move(), 0.2f, out.data());
    for (int y = 40; y < 110; ++y) for (int x = 25; x < 70; ++x) { uint16_t* q = &px[size_t(y * W + x) * 4]; q[3] = uint16_t((x * 131 + y * 71) % 16385); for (int k = 0; k < 3; ++k) q[k] = uint16_t(q[3] * (k + 1) / 4); }
    px[size_t(40 * W + 25) * 4 + 3] = px[size_t(109 * W + 69) * 4 + 3] = 16384;
    const Box c = bounds(px.data(), W, H);
    CHECK(c.x0 == 25 && c.y0 == 40 && c.x1 == 70 && c.y1 == 110);
    for (int way = 0; way < WAYS; ++way) {
        Move m; m.way = way; m.much = 0.7f;
        warp(px.data(), W, H, c, m, 0, out.data());
        int worst = 0;
        for (size_t i = 0; i < px.size(); ++i) worst = std::max(worst, abs(int(px[i]) - int(out[i])));
        CHECK(worst <= 2);
        for (float t : {0.1f, 0.25f, 0.6f, 0.9f}) {
            warp(px.data(), W, H, c, m, t, out.data());
            bool good = true;
            double before = 0, after = 0;
            for (size_t i = 0; i < px.size(); i += 4) { good &= out[i + 3] <= 16384; for (int k = 0; k < 3; ++k) good &= out[i + size_t(k)] <= out[i + 3]; before += px[i + 3]; after += out[i + 3]; }
            CHECK(good);
            CHECK(way == SLIDE || way == BLINK || (way == FADE ? fabs(after / before - double(strength(m, t))) < 0.01 : after > before * 0.8 && after < before * 1.3));
        }
    }

    {
        Move m; m.way = SLIDE; m.dx = m.dy = 0; m.grow = 0.25f;
        double before = 0, after = 0;
        warp(px.data(), W, H, c, m, 1, out.data());
        for (size_t i = 3; i < px.size(); i += 4) { before += px[i]; after += out[i]; }
        CHECK(fabs(after / before * 16 - 1) < 0.05);
        m.way = BLINK; m.much = 1;
        warp(px.data(), W, H, c, m, 1, out.data());
        const Box shut = bounds(out.data(), W, H);
        CHECK(shut.y1 >= 109 && shut.y1 <= 111 && shut.y0 > 103 && shut.x0 == 25 && shut.x1 == 70);
    }

    const auto png = [](char w, const char* data) { std::string s("\x89PNG\r\n\x1a\n", 8); s += std::string("\0\0\0\x0dIHDR\0\0\0", 11) + w + std::string("\0\0\0\x02\x08\x06\0\0\0crc!", 13); s += std::string("\0\0\0\x03IDAT", 8) + data + "crc!" + std::string("\0\0\0\0IENDcrc!", 12); return s; };
    const std::string film = apng({png(2, "abc"), png(2, "def"), png(2, "ghi")}, {1, 2, 3}, 12, 0);
    const auto count = [&](const char* k) { int n = 0; for (size_t i = film.find(k); i != std::string::npos; i = film.find(k, i + 1)) ++n; return n; };
    CHECK(count("fcTL") == 3 && count("IDAT") == 1 && count("fdAT") == 2 && count("acTL") == 1 && count("IEND") == 1);
    CHECK(film.compare(film.size() - 4, 4, "\xae\x42\x60\x82") == 0);
    CHECK(apng({png(2, "abc"), png(3, "def")}, {1, 1}, 12, 0).empty() && apng({}, {}, 12, 0).empty() && apng({"junk"}, {1}, 12, 0).empty());
    printf("%d checks, %d failed\n", checks, failed);
    return failed;
}
