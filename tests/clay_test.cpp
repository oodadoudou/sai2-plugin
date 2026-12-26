// The sculpting core: shapes are closed, brushes do what they say, undo is exact, the grid keeps shape and colour, files come back.
#include <stdio.h>
#include <string.h>
#include <chrono>
#include <map>
#include "../src/core/clay.h"
using namespace clay;
static int checks, failed;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
static double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static double volume(const Mesh& m) { double v = 0; for (size_t t = 0; t < m.tri.size(); t += 3) v += double(dot(m.p[m.tri[t]], cross(m.p[m.tri[t + 1]], m.p[m.tri[t + 2]]))) / 6; return v; }
static bool closed(const Mesh& m) {
    std::map<std::pair<uint32_t, uint32_t>, int> e;
    for (size_t i = 0; i < m.tri.size(); ++i) { const uint32_t a = m.tri[i], b = m.tri[i % 3 == 2 ? i - 2 : i + 1]; if (a < b) ++e[{a, b}]; else --e[{b, a}]; }
    for (auto& i : e) if (i.second) return false;
    return true;
}
static bool sound(const Mesh& m) {      // what index() worked out still holds
    Mesh c = m;
    c.index();
    if (c.first != m.first || c.ring != m.ring) return false;
    for (size_t i = 0; i < c.n.size(); ++i) if (length(c.n[i] - m.n[i]) > 1e-4f) return false;
    for (size_t i = 0; i < c.near_.size(); ++i) if (memcmp(&c.near_[i], &m.near_[i], sizeof(Box))) return false;
    for (size_t i = 0; i < c.face.size(); ++i) if (memcmp(&c.face[i], &m.face[i], sizeof(Box))) return false;
    return true;
}
static float reach(const Mesh& m, V from, V way) { Hit h; return m.hit(from, way, &h) ? h.t : -1; }

int main() {
    Work w;
    const double t0 = now();
    for (int s = 0; s < SHAPES; ++s) {
        Mesh m;
        make(s, 96, &m);
        CHECK(m.tri.size() / 3 > 5000);
        CHECK(closed(m));
        CHECK(volume(m) > 0.5);
        CHECK(sound(m));
        if (s == BALL) { CHECK(fabs(volume(m) - 4.18879 * 0.729) < 0.01); float worst = 0; for (V p : m.p) worst = std::max(worst, fabsf(length(p) - 0.9f)); CHECK(worst < 0.001f); }
        Mesh again;
        CHECK(remesh(m, 96, &again) == FINE);
        CHECK(closed(again));
        CHECK(sound(again));
        CHECK(fabs(volume(again) / volume(m) - 1) < 0.005);
        printf("shape %d: %zu triangles, volume %.4f, again %.4f\n", s, m.tri.size() / 3, volume(m), volume(again));
    }
    printf("shapes %.0f ms\n", now() - t0);

    // Brushes.
    Mesh ball;
    make(BALL, 160, &ball);
    const V front{0, 0, 5}, in{0, 0, -1};
    for (int tool = HEAP; tool < TOOLS; ++tool) for (int turn = 0; turn < 2; ++turn) {
        if (tool == GRAB) continue;
        Mesh start = ball;
        w.start(std::move(start));
        Brush b;
        b.tool = tool; b.radius = 0.25f; b.strength = 0.6f; b.invert = turn; b.color = 0x3060c0;
        const V at{0.4f, 0, sqrtf(0.81f - 0.16f)};
        w.begin();
        for (int i = 0; i < 12; ++i) w.dab(b, at);
        w.end();
        CHECK(sound(w.m));
        CHECK(w.can_undo());
        const V way = unit(at) * -1, from = at * 4;
        const float d = length(from) - 0.9f - reach(w.m, from, way);           // how much further out it is now
        const float o = length(from) - 0.9f - reach(w.m, {-from.x, from.y, from.z}, {-way.x, way.y, way.z});
        CHECK(fabsf(d - o) < 0.003f);                                           // both sides alike
        if (tool == HEAP || tool == SWELL) CHECK(turn ? d < -0.01f : d > 0.01f);
        if (tool == CREASE) CHECK(turn ? d > 0.01f : d < -0.01f);
        if (tool == FLAT || tool == SMOOTH) CHECK(d < 0.001f && d > -0.05f);
        if (tool == PAINT) { Hit h; CHECK(fabsf(d) < 1e-3f); CHECK(w.m.hit(from, way, &h) && h.color != BARE); }
        CHECK(fabsf(reach(w.m, {0, -5, 0}, {0, 1, 0}) - 4.1f) < 0.002f);        // elsewhere nothing
        const Mesh after = w.m;
        CHECK(w.undo() && !w.can_undo());
        CHECK(!memcmp(w.m.p.data(), ball.p.data(), ball.p.size() * 12) && w.m.color == ball.color);
        CHECK(sound(w.m));
        CHECK(w.redo());
        CHECK(!memcmp(w.m.p.data(), after.p.data(), after.p.size() * 12) && w.m.color == after.color);
        w.undo();
    }
    {   // all of one colour
        Mesh start = ball; w.start(std::move(start)); w.fill(0x112233);
        bool all = true; for (uint32_t c : w.m.color) all = all && c == 0x112233;
        CHECK(all && w.undo() && w.m.color == ball.color && !w.can_undo());
    }
    {   // one side only
        Mesh start = ball; w.start(std::move(start));
        Brush b; b.mirror = false; b.radius = 0.25f;
        w.begin(); for (int i = 0; i < 10; ++i) w.dab(b, {0.9f, 0, 0}); w.end();
        CHECK(reach(w.m, {5, 0, 0}, {-1, 0, 0}) < 4.09f && fabsf(reach(w.m, {-5, 0, 0}, {1, 0, 0}) - 4.1f) < 0.002f);
        w.begin(); w.end();                                                    // nothing done, nothing to take back
        w.undo(); CHECK(!w.can_undo());
    }
    {   // grab and pull, then lay anew: the long triangles are gone, the shape is not
        Brush b; b.tool = GRAB; b.radius = 0.4f; b.mirror = true;
        w.begin(); w.hold(b, {0.9f, 0, 0}); for (int i = 1; i <= 10; ++i) w.drag({0.06f * float(i), 0, 0}); w.end();
        CHECK(sound(w.m));
        CHECK(fabsf(reach(w.m, {5, 0, 0}, {-1, 0, 0}) - 3.5f) < 0.02f && fabsf(reach(w.m, {-5, 0, 0}, {1, 0, 0}) - 3.5f) < 0.02f);
        const double v = volume(w.m);
        auto longest = [](const Mesh& m) { float l = 0; for (size_t i = 0; i < m.tri.size(); ++i) l = std::max(l, length(m.p[m.tri[i]] - m.p[m.tri[i % 3 == 2 ? i - 2 : i + 1]])); return l; };
        const float before = longest(w.m);
        Mesh n; const double t = now();
        CHECK(remesh(w.m, 200, &n) == FINE);
        printf("anew: %zu to %zu triangles, %.0f ms, longest edge %.4f to %.4f\n", w.m.tri.size() / 3, n.tri.size() / 3, now() - t, double(before), double(longest(n)));
        CHECK(longest(n) < before);
        CHECK(closed(n) && fabs(volume(n) / v - 1) < 0.004);
        const Mesh old = w.m;
        w.replace(std::move(n));
        CHECK(w.undo() && w.m.tri == old.tri && !memcmp(w.m.p.data(), old.p.data(), old.p.size() * 12));
        CHECK(w.redo() && w.undo() && w.undo() && !w.can_undo());
        CHECK(!memcmp(w.m.p.data(), ball.p.data(), ball.p.size() * 12));
    }
    {   // colour comes through a new grid; two parts become one
        Mesh m = ball;
        for (size_t i = 0; i < m.p.size(); ++i) m.color[i] = m.p[i].x > 0 ? 0xc02040 : 0x2040c0;
        const uint32_t off = uint32_t(m.p.size());
        for (size_t i = 0; i < off; ++i) { m.p.push_back(m.p[i] * 0.5f + V{0, 1.0f, 0}); m.color.push_back(0x40c020); }
        for (size_t i = 0, z = m.tri.size(); i < z; ++i) m.tri.push_back(m.tri[i] + off);
        m.settle();
        Mesh n;
        CHECK(remesh(m, 180, &n) == FINE && closed(n));
        Hit h;
        CHECK(n.hit({5, 0, 0}, {-1, 0, 0}, &h) && h.color == 0xc02040);
        CHECK(n.hit({-5, 0, 0}, {1, 0, 0}, &h) && h.color == 0x2040c0);
        CHECK(n.hit({0, 5, 0}, {0, -1, 0}, &h) && h.color == 0x40c020 && fabsf(h.at.y - 1.45f) < 0.003f);
        // Nothing left inside: from the middle outwards there is only one wall, seen from behind.
        bool hidden = false;
        for (size_t i = 0; i < n.p.size(); ++i) if (length(n.p[i]) < 0.85f && length(n.p[i] - V{0, 1, 0}) < 0.42f) hidden = true;
        CHECK(!hidden);
    }
    {   // files
        std::string s = write_obj(ball);
        Mesh m; int holes = -1;
        CHECK(read_obj(s, &m, &holes) && holes == 0 && m.tri.size() == ball.tri.size() && closed(m) && fabs(volume(m) - 4.18879) < 0.02);
        const char cube[] = "# c\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv 0 0 1\nv 1 0 1\nv 1 1 1\nv 0 1 1\nvn 0 0 1\nf 1/1/1 4/2/1 3//1 2\nf 5 6 7 8\r\nf -8 -7 -3 -4\nf 2 3 7 6\nf 3 4 8 7\n";
        CHECK(read_obj(cube, &m, &holes) && holes == 1 && closed(m) && fabs(volume(m) - 8) < 1e-3);        // one side missing
        std::string inside_out = "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 2 3\nf 1 4 2\nf 1 3 4\nf 2 4 3\n";
        CHECK(read_obj(inside_out, &m, &holes) && volume(m) > 0);
        Mesh n;
        CHECK(remesh(m, 100, &n) == FINE && closed(n) && fabs(volume(n) / volume(m) - 1) < 0.01);
        CHECK(!read_obj("hello", &m, nullptr) && !read_obj("v 0 0 0\nf 1 2 9\n", &m, nullptr) && !read_obj("", &m, nullptr) && !read_obj("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 -9", &m, nullptr) && !read_obj("v nan 0 0\nf 1 1 1", &m, nullptr));
        // every face with its own points
        std::string loose; char b[200];
        Mesh small; make(BALL, 64, &small);
        for (size_t t = 0; t < small.tri.size() / 3; ++t) for (int k = 0; k < 3; ++k) { const V p = small.p[small.tri[t * 3 + size_t(k)]]; snprintf(b, sizeof b, "v %.6f %.6f %.6f\n", double(p.x), double(p.y), double(p.z)); loose += b; }
        for (size_t t = 0; t < small.tri.size() / 3; ++t) { snprintf(b, sizeof b, "f %zu %zu %zu\n", t * 3 + 1, t * 3 + 2, t * 3 + 3); loose += b; }
        CHECK(read_obj(loose, &m, &holes) && holes == 0 && m.p.size() == small.p.size());
        Look l; l.zoom = 2; l.turn[1] = 0.5f;
        s = save(ball, l);
        Look k;
        CHECK(load(s, &m, &k) && k.zoom == 2 && k.turn[1] == 0.5f && m.tri == ball.tri && m.color == ball.color);
        for (size_t cut : {size_t(0), size_t(5), size_t(40), s.size() / 2, s.size() - 1}) CHECK(!load(s.substr(0, cut), &m, &k));
        std::string bad = s; const uint32_t big = 0xfffffff0; memcpy(&bad[bad.size() - 4], &big, 4);
        CHECK(!load(bad, &m, &k));
    }
    // Speed: what one drop of the brush costs on a fine model.
    for (int detail : {200, 400}) {
        Mesh m; double t = now(); make(BALL, detail, &m); const double made = now() - t;
        const size_t n = m.tri.size() / 3;
        w.start(std::move(m));
        printf("%zu triangles: made %.0f ms", n, made);
        const char* const N[] = {"heap", "swell", "pinch", "grab", "smooth", "flat", "crease", "paint"};
        for (int tool = 0; tool < TOOLS; ++tool) {
            Brush b; b.tool = tool; b.radius = 0.25f;
            w.begin(); if (tool == GRAB) w.hold(b, {0.4f, 0, 0.8f});
            t = now(); for (int i = 0; i < 10; ++i) if (tool == GRAB) w.drag({0.01f * float(i), 0, 0}); else w.dab(b, {0.4f, 0.02f * float(i), 0.8f});
            printf(", %s %.1f", N[tool], (now() - t) / 10); w.end();
        }
        Hit h; t = now(); for (int i = 0; i < 100; ++i) w.m.hit(front, unit(in + V{0.001f * float(i), 0, 0}), &h);
        printf(", look %.2f", (now() - t) / 100);
        Mesh r; t = now(); remesh(w.m, detail, &r); printf(", anew %.0f ms\n", now() - t);
    }
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
