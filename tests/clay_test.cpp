// The sculpting core: shapes are closed, brushes do what they say, undo is exact, the grid keeps shape and colour, files come back.
#include <tuple>
#include <stdio.h>
#include <string.h>
#include <chrono>
#include <map>
#include "../src/core/face.h"
#include "../src/core/clay.h"
#include "../src/core/model_in.h"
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

static void raw(std::string* s, const void* p, size_t n) { s->append(static_cast<const char*>(p), n); }
template <class T> static void one(std::string* s, T v) { raw(s, &v, sizeof v); }
static std::string glb_of(const std::string& json, const std::string& bin) {
    std::string j = json, s = "glTF";
    while (j.size() % 4) j += ' ';
    one(&s, 2u); one(&s, uint32_t(28 + j.size() + bin.size())); one(&s, uint32_t(j.size())); s += "JSON"; s += j; one(&s, uint32_t(bin.size())); s.append("BIN\0", 4);
    return s + bin;
}
struct Fbx {
    std::string props, name; int count = 0; std::vector<Fbx> in;
    Fbx(const char* n) : name(n) {}
    Fbx& text(const std::string& t) { props += 'S'; one(&props, uint32_t(t.size())); props += t; ++count; return *this; }
    Fbx& number(double v) { props += 'D'; one(&props, v); ++count; return *this; }
    Fbx& id(int64_t v) { props += 'L'; one(&props, v); ++count; return *this; }
    template <class T> Fbx& list(char kind, const std::vector<T>& v, bool stored) {
        std::string d; for (T x : v) one(&d, x);
        if (stored) { std::string z("\x78\x01\x01", 3); one(&z, uint16_t(d.size())); one(&z, uint16_t(~d.size())); d = z + d + "abcd"; }
        props += kind; one(&props, uint32_t(v.size())); one(&props, uint32_t(stored)); one(&props, uint32_t(d.size())); props += d; ++count; return *this;
    }
    Fbx& add(const Fbx& c) { in.push_back(c); return *this; }
    std::string write(size_t at, bool wide) const {
        const size_t head = (wide ? 25 : 13) + name.size();
        std::string body = props;
        if (!in.empty()) { for (const Fbx& c : in) body += c.write(at + head + body.size(), wide); body += std::string(wide ? 25 : 13, '\0'); }
        std::string s;
        const uint64_t v[3] = {at + head + body.size(), uint64_t(count), props.size()};
        for (uint64_t x : v) if (wide) one(&s, x); else one(&s, uint32_t(x));
        one(&s, uint8_t(name.size()));
        return s + name + body;
    }
};
static Fbx prop(const char* n, std::vector<double> v) { Fbx p("P"); p.text(n).text("").text("").text(""); for (double x : v) p.number(x); return p; }
static bool near_v(V a, V b) { return length(a - b) < 2e-3f; }

static size_t p_last(const Mesh& m) { return m.p.size() - 3; }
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
        b.tool = tool; b.radius = 0.25f; b.strength = 0.6f; b.invert = turn; b.color = 0x3060c0; b.by = V{0.4f, 0, sqrtf(0.65f)} * (tool == PULL ? 0.01f : 0);
        const V at{0.4f, 0, sqrtf(0.81f - 0.16f)};
        w.begin();
        for (int i = 0; i < 12; ++i) w.dab(b, at);
        w.end();
        CHECK(sound(w.m));
        CHECK(w.can_undo() || (tool == MASK && turn));
        const V way = unit(at) * -1, from = at * 4;
        const float d = length(from) - 0.9f - reach(w.m, from, way);           // how much further out it is now
        const float o = length(from) - 0.9f - reach(w.m, {-from.x, from.y, from.z}, {-way.x, way.y, way.z});
        CHECK(fabsf(d - o) < 0.003f);                                           // both sides alike
        if (tool == HEAP || tool == SWELL) CHECK(turn ? d < -0.01f : d > 0.01f);
        if (tool == CREASE) CHECK(turn ? d > 0.01f : d < -0.01f);
        if (tool == FLAT || tool == SMOOTH) CHECK(d < 0.001f && d > -0.05f);
        if (tool == PULL) CHECK(d > 0.05f);
        if (tool == MASK) { CHECK(fabsf(d) < 1e-3f); CHECK(w.covered() != bool(turn)); if (turn) { CHECK(!w.can_undo()); continue; } }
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
    auto same = [](const Mesh& a, const Mesh& b) { return a.p.size() == b.p.size() && a.tri == b.tri && a.color == b.color && !memcmp(a.p.data(), b.p.data(), a.p.size() * 12) && a.parts.size() == b.parts.size(); };
    auto piece_of = [](int shape, int detail, V at, float size) { Mesh m; make(shape, detail, &m); Matrix x; x.r[0] = x.r[4] = x.r[8] = size; x.by = at; return moved(m.piece(0), x); };
    auto part_volume = [](const Mesh& m, int k) { return volume(m.only({k})); };
    {
        Mesh start = ball; w.start(std::move(start));
        w.splice(1, 0, {piece_of(CUBE, 60, {1.4f, 0, 0}, 0.3f)}, 1);
        w.splice(2, 0, {piece_of(CUBE, 60, {-1.4f, 0, 0}, 0.3f)}, 2, true);
        CHECK(w.m.parts.size() == 3 && w.active == 2 && sound(w.m) && closed(w.m));
        CHECK(fabs(part_volume(w.m, 0) - volume(ball)) < 1e-5 && fabs(part_volume(w.m, 1) - part_volume(w.m, 2)) < 1e-4);
        const Mesh three = w.m;
        CHECK(w.undo() && w.m.parts.size() == 1 && same(w.m, ball) && w.active == 0 && !w.can_undo());
        CHECK(w.redo() && same(w.m, three) && w.active == 2 && !w.can_redo());
        Hit h;
        CHECK(w.m.hit({5, 0, 0}, {-1, 0, 0}, &h) && h.part == 1);
        CHECK(w.m.hit({5, 0, 0}, {-1, 0, 0}, &h, 0) && h.part == 0 && fabsf(h.at.x - 0.9f) < 0.01f);
        w.show(1, false);
        CHECK(w.m.hit({5, 0, 0}, {-1, 0, 0}, &h) && h.part == 0);
        w.show(1, true);
        w.active = 1;
        Brush b; b.tool = SWELL; b.radius = 0.2f; b.strength = 1;
        const V at{1.4f + 0.234f, 0, 0};
        w.begin(at, b); for (int i = 0; i < 10; ++i) w.dab(b, at); w.end();
        CHECK(sound(w.m) && part_volume(w.m, 1) > part_volume(three, 1) + 1e-4 && fabs(part_volume(w.m, 1) - part_volume(w.m, 2)) < 2e-4 && fabs(part_volume(w.m, 0) - volume(ball)) < 1e-6);
        CHECK(w.undo() && same(w.m, three));
        w.splice(0, 1, {}, 0);
        CHECK(w.m.parts.size() == 2 && sound(w.m) && closed(w.m));
        CHECK(w.undo() && same(w.m, three));
        std::string f = save(three, Look()); Mesh back; Look l;
        CHECK(load(f, &back, &l) && same(back, three) && sound(back));
        for (size_t cut_ : {size_t(9), size_t(70), size_t(90), f.size() / 3, f.size() - 1}) CHECK(!load(f.substr(0, cut_), &back, &l));
        Mesh again; int holes;
        CHECK(read_obj(write_obj(three), &again, &holes) && again.tri.size() == three.tri.size());
        CHECK(write_stl(three).size() == 84 + three.tri.size() / 3 * 50);
        std::vector<Piece> apart = loose(again.piece(0));
        CHECK(apart.size() == 3 && apart[0].tri.size() == ball.tri.size());
        const Matrix flip{{-1, 0, 0, 0, 1, 0, 0, 0, 1}, {}};
        w.splice(2, 1, {moved(w.m.piece(1), flip)}, 1);
        CHECK(closed(w.m) && part_volume(w.m, 2) > 0 && w.twin(1) == 2 && w.twin(2) == 1 && w.twin(0) == -1);
    }
    {
        Mesh start = ball; w.start(std::move(start));
        Brush b; b.tool = MASK; b.radius = 0.5f; b.strength = 1; b.mirror = false;
        w.begin(); for (int i = 0; i < 3; ++i) w.dab(b, {0, 0.9f, 0}); w.end();
        CHECK(w.covered());
        const Mesh masked = w.m;
        b = Brush(); b.tool = SWELL; b.radius = 0.3f; b.strength = 1;
        w.begin(); for (int i = 0; i < 10; ++i) w.dab(b, {0, 0.9f, 0}); w.end();
        CHECK(fabsf(reach(w.m, {0.01f, 5, 0}, {0, -1, 0}) - reach(masked, {0.01f, 5, 0}, {0, -1, 0})) < 1e-4f);
        b.tool = PAINT; b.color = 0xff0000;
        w.begin(); w.dab(b, {0, 0.9f, 0}); w.end();
        Hit h; CHECK(w.m.hit({0.01f, 5, 0}, {0, -1, 0}, &h) && h.color == BARE);
        while (w.m.p.size() && !same(w.m, masked)) if (!w.undo()) break;
        CHECK(same(w.m, masked));
        w.cover(INVERT);
        CHECK(w.m.color[0] >> 24 == 255 - (masked.color[0] >> 24) && w.undo() && same(w.m, masked));
        auto between = [](const Mesh& m) { size_t n = 0; for (uint32_t c : m.color) n += (c >> 24) > 5 && (c >> 24) < 250; return n; };
        const size_t rim = between(w.m);
        w.cover(SOFTEN); CHECK(between(w.m) > rim); w.cover(HARDEN); w.cover(HARDEN); w.cover(HARDEN); w.cover(HARDEN); CHECK(between(w.m) < rim);
        w.cover(CLEAR); CHECK(!w.covered());
        while (!same(w.m, masked)) if (!w.undo()) break;
        Piece coat; CHECK(shell(w.m.piece(0), 0.08f, &coat));
        Mesh c; c.splice(0, 0, {coat}); CHECK(closed(c) && volume(c) > 0.02 && volume(c) < 0.09 && c.all().hi.y > 0.97f && c.all().hi.y < 1.0f);
        V mid; Motion x; CHECK(w.pose(&mid));
        CHECK(fabsf(mid.x) < 0.02f && fabsf(mid.z) < 0.02f && mid.y > 0.6f && mid.y < 0.9f);
        x.middle = mid; x.axis = {0, 0, 1}; x.angle = 0.6f; w.pose(x); w.pose(x); w.end();
        CHECK(sound(w.m) && w.undo() && same(w.m, masked));
        w.cover(CLEAR); CHECK(w.pose(&mid) && length(mid) < 0.01f);
        x = Motion(); x.by = {0.5f, 0, 0}; x.grow = {2, 2, 2}; w.pose(x); w.end();
        CHECK(fabs(volume(w.m) / volume(ball) - 8) < 0.01 && fabsf(w.m.all().hi.x - 2.3f) < 0.01f);
        x.axis = unit(V{1, 2, 3}); x.angle = 0.7f; x.middle = {0.1f, 0.2f, 0.3f}; x.grow = {1.2f, 0.8f, 1};
        const V p{0.3f, -0.4f, 0.7f}, q{-0.3f, -0.4f, 0.7f};
        const V u = x(p, 1), v = x.flipped()(q, 1), m = x.all()(p);
        CHECK(length(V{-v.x, v.y, v.z} - u) < 1e-5f && length(m - u) < 1e-5f && length(x(p, 0) - p) < 1e-6f);
    }
    {
        const Mesh block = [&] { Mesh m; m.splice(0, 0, {piece_of(CUBE, 100, {0.8f, 0, 0}, 0.5f)}); return m; }();
        const double a = volume(ball), b = volume(block);
        Mesh n; const float cell = cell_of(ball);
        CHECK(combine(ball, block, TOGETHER, cell, &n) == FINE && closed(n)); const double all = volume(n);
        CHECK(combine(ball, block, MINUS, cell, &n) == FINE && closed(n)); const double less = volume(n);
        CHECK(combine(ball, block, COMMON, cell, &n) == FINE && closed(n)); const double both = volume(n);
        printf("ball %.4f block %.4f: together %.4f minus %.4f common %.4f\n", a, b, all, less, both);
        CHECK(fabs(all + both - a - b) < 0.02 && fabs(less + both - a) < 0.02 && both > 0.05);
        const double t = now();
        CHECK(cut(ball, cell, [](V p) { return p.x - 0.2f; }, &n) == FINE && closed(n));
        printf("cut %.0f ms, %zu of %zu triangles\n", now() - t, n.tri.size() / 3, ball.tri.size() / 3);
        CHECK(fabsf(n.all().hi.x - 0.2f) < 0.01f && fabs(volume(n) - 3.14159 * (0.729 * 2 / 3 + 0.81 * 0.2 - 0.008 / 3)) < 0.02);
        CHECK(cut(ball, cell, [](V) { return 1.0f; }, &n) == EMPTY);
    }
    {
        Piece t = tube({{{0, -1, 0}, 0.1f}, {{0, 0, 0}, 0.1f}, {{0, 1, 0}, 0.1f}});
        Mesh m; m.splice(0, 0, {t});
        CHECK(closed(m) && sound(m) && fabs(volume(m) - 3.14159 * (0.01 * 2 + 0.001 * 4 / 3)) < 0.004);
        t = tube({{{0, 0, 0}, 0.2f}, {{0.5f, 0.5f, 0.2f}, 0.1f}, {{0.2f, 1, 0.5f}, 0.05f}, {{-0.5f, 0.6f, 0.9f}, 0.01f}});
        m = Mesh(); m.splice(0, 0, {t}); CHECK(closed(m) && volume(m) > 0.02 && t.part.nodes.size() == 4);
        for (V p : m.p) CHECK(std::isfinite(p.x + p.y + p.z) && length(p) < 3);
        const Piece same_ = tube(t.part.nodes); CHECK(same_.tri == t.tri && !memcmp(same_.p.data(), t.p.data(), t.p.size() * 12));
        {
            Mesh start = ball; w.start(std::move(start));
            const Matrix flip{{-1, 0, 0, 0, 1, 0, 0, 0, 1}, {}};
            const Piece one = tube({{{1, 0, 0}, 0.1f}, {{1.2f, 0.5f, 0}, 0.1f}, {{1.1f, 1, 0.2f}, 0.05f}});
            w.splice(1, 0, {one, moved(one, flip)}, 1);
            const Mesh was = w.m; V mid;
            CHECK(w.twin(1) == 2 && w.pose(&mid, true));
            Motion x; x.middle = mid; x.axis = {0, 0, 1}; x.angle = 0.5f; x.grow = {2, 2, 2}; x.by = {0.3f, 0, 0}; w.pose(x); w.end();
            CHECK(w.twin(1) == 2 && w.m.parts[1].nodes.size() == 3 && length(w.m.parts[1].nodes[1].at - x(was.parts[1].nodes[1].at, 1)) < 1e-6f && fabsf(w.m.parts[2].nodes[2].at.x + w.m.parts[1].nodes[2].at.x) < 1e-5f && fabsf(w.m.parts[1].nodes[0].r - 0.2f) < 1e-5f);
            Mesh fresh_; fresh_.splice(0, 0, {tube(w.m.parts[2].nodes)});
            CHECK(fabs(volume(fresh_) / volume(w.m.only({2})) - 1) < 0.02);
            CHECK(w.undo() && same(w.m, was) && w.m.parts[1].nodes[0].r == 0.1f && w.redo() && w.m.parts[1].nodes[0].r > 0.19f && w.undo());
            Brush b; b.tool = SWELL; b.radius = 0.2f; b.mirror = false; w.active = 1; w.begin({1.3f, 0.5f, 0}, b); w.dab(b, {1.3f, 0.5f, 0}); w.end();
            CHECK(w.m.parts[1].nodes.empty() && w.m.parts[2].nodes.size() == 3 && !w.last(1).empty() && w.last(2).empty() && w.undo() && w.m.parts[1].nodes.size() == 3);
        }
        CHECK(!tube({{{0, 0, 0}, 0.2f}}).p.empty() && tube({}).p.empty());
        t = lathe({{{0, -0.5f, 0}, 0.4f}, {{0, 0.5f, 0}, 0.4f}}); m = Mesh(); m.splice(0, 0, {t});
        CHECK(closed(m) && fabs(volume(m) - 3.14159 * 0.16) < 0.003);
        t = lathe({{{0, 0.5f, 0}, 0.1f}, {{0, -0.5f, 0}, 0.4f}}); m = Mesh(); m.splice(0, 0, {t}); CHECK(closed(m) && volume(m) > 0.1);
    }
    {
        Mesh start = ball; w.start(std::move(start));
        Brush b; b.tool = GRAB; b.radius = 0.35f; b.mirror = false;
        w.begin(); w.hold(b, {0.9f, 0, 0}); w.drag({0.9f, 0, 0}); w.end();
        Piece o = w.m.piece(0); const size_t was = o.tri.size(); const double v = volume(w.m), t = now();
        const float edge = cell_of(ball) * 2;
        CHECK(refine(&o, edge) && o.tri.size() > was);
        Mesh m; m.splice(0, 0, {o}); float most = 0;
        for (size_t i = 0; i < m.tri.size(); ++i) most = std::max(most, length(m.p[m.tri[i]] - m.p[m.tri[i % 3 == 2 ? i - 2 : i + 1]]));
        printf("refine %.0f ms, %zu to %zu triangles, longest %.4f of %.4f\n", now() - t, was / 3, o.tri.size() / 3, double(most), double(edge));
        CHECK(closed(m) && fabs(volume(m) / v - 1) < 0.01 && most < edge * 1.4f && !refine(&o, 10));
    }
    // Speed: what one drop of the brush costs on a fine model.
    for (int detail : {200, 400}) {
        Mesh m; double t = now(); make(BALL, detail, &m); const double made = now() - t;
        const size_t n = m.tri.size() / 3;
        w.start(std::move(m));
        printf("%zu triangles: made %.0f ms", n, made);
        const char* const N[] = {"heap", "swell", "pinch", "grab", "smooth", "flat", "crease", "paint", "pull", "mask"};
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
    {
        const char packed[] =
        "\x78\xda\x35\x96\x8b\x6d\x04\x21\x0c\x44\x5b\xa1\x04\xbc\x06\x03\xa2\xff\xbe\x32\x6f\xb8\x48\x91\x92\xcb\xed\x32\xfe\xcc\xb3\xe9\xad\xb7\x7e\x57\x8b\x16\x37\x46\x1b\xed\xbb\x5f\xb4\xd3\xf2\x7e\xbb\x45\xb5\x71\x73\xb6\x6f\xb6\x79\xc7\xd7\xb2"
        "\x5a\xdd\x71\x9a\x7e\xd6\x9d\xfa\x30\xda\xbe\x95\x6d\xeb\x8d\xbb\x7a\xcb\x16\x3a\x6b\xb5\x6f\xb4\x88\xbb\x75\x9c\x0e\xfe\xee\x89\xb6\x3e\xa9\x9c\xdd\x3e\x64\xfa\x6c\x19\x12\x8a\xf8\x5a\xe9\xd4\x5b\xed\x4c\x29\x45\xb6\x4c\x29\x7d\xbd\xe9\xb0"
        "\xba\x1f\x6f\x4b\x29\x47\x9b\x12\xb9\x43\x32\x7a\xf4\x8e\xdd\xc6\x40\x6a\xce\xa6\xb3\x25\xa5\x53\x46\x22\x55\xa7\x9d\x41\x42\xd5\x66\x97\xd6\xd6\x7b\x52\x3a\x3a\x4e\xa2\xf7\x28\xb6\x85\x52\x57\xe4\x5b\x52\x11\xd1\xe6\x90\x96\x92\x44\x4a\x7a"
        "\xfb\x48\x2a\x4e\x2b\x92\xfa\xaa\x29\x7f\x49\x29\xb0\xb0\xd4\xe8\x6d\x17\x52\xca\xad\x4a\x52\x7a\x5d\x01\x29\x86\x68\xf9\x49\xab\xf4\x61\x4b\x6b\xcd\x46\xf9\xf6\xd7\x0e\x49\x71\xac\xfe\x73\x95\xc1\xa2\x7c\xd1\xb3\xe9\x11\x49\x85\xd2\x4d\xd2"
        "\xe2\x97\xa4\xa4\xa3\x2f\x24\xa5\x63\xf4\xa8\xa4\x54\x7f\xbd\xab\x20\x7c\x56\xdc\x54\x74\x52\x1a\xf5\x94\x54\x1c\x7d\x33\x6e\x75\x22\x99\xb7\x1c\x59\xdd\x35\x08\x75\xdd\x4d\xe0\x52\x52\xc6\x4a\xe6\x5c\x15\x5b\xc1\xa2\xd4\x9d\x2e\x52\xfd\x50"
        "\x00\x69\x25\xf5\xe0\x2b\x0a\xa4\x2f\x5c\x31\x85\x30\x5e\x05\xd5\xb8\x8d\x29\x36\xf5\x95\x29\x26\xf5\x56\xf9\xdc\x00\x99\xe2\xd0\x11\x99\xa2\x68\x91\x4c\x91\xb4\x4c\x52\xbb\xd3\x43\x5c\xe1\xa6\xe2\x8a\x41\x97\x51\x0a\xda\x4e\x0c\x1b\x1f\x48"
        "\xeb\xb9\xe2\xe0\x12\xf5\x4a\xa9\x62\x8a\xc4\x44\x75\xb3\xe3\x2a\x99\xc2\x36\x93\x29\x46\xa3\x78\x33\x70\x21\x9e\xd8\xd8\x12\x4f\x4c\x7c\x2a\xa1\x65\xe3\xca\x13\x07\x23\x2b\x82\xc2\xd8\x0a\x20\xed\xf3\xe8\x3a\xd1\x9e\x80\x02\x59\xa2\xe1\x3d"
        "\xe5\x4e\x93\x74\x86\x34\x54\x99\x83\x19\x0e\x2f\x62\x86\xf2\x49\x32\x43\x72\xb4\x34\x54\x0c\x89\x49\x7d\x59\xfd\x42\x06\x16\x5f\xca\x0d\x2f\x6c\x82\x95\x19\x26\xc1\xcf\x7b\xbe\x97\xcc\x51\x48\xf6\x42\x91\xeb\xbe\x9d\xcc\x55\x35\xea\x40\x7f"
        "\x86\x2b\x13\x20\xa9\x5a\xe1\x84\x4d\xf5\x3a\x50\x52\x4e\xa0\x3c\xb6\xc2\xa1\xde\x09\x94\x87\xa2\x09\xca\x81\xeb\xf4\x96\xfb\x23\x28\x15\xe2\x82\xc9\x2d\x1d\x3d\x53\x76\xc2\xa6\xbb\x76\xc2\x74\xbf\xc3\x50\xca\x01\xb0\x84\x23\x3a\x54\xe2\x11"
        "\xa8\x2c\x52\xd2\x0b\x69\x27\x50\x65\x49\x89\x4a\x55\x74\x42\xa5\x5d\x27\x28\xf5\xe7\x82\x49\xb9\x72\x83\xa4\x5c\x7a\x40\xf2\x39\x21\x6d\xe2\x00\x4a\xd5\x03\x27\x2c\x7c\xde\x4d\x25\xce\x37\x95\x72\x8e\xca\xca\xaf\x84\xca\xe5\x01\x71\x78\x70"
        "\x42\xa5\x59\x4a\x1f\xb5\x60\xb2\xb0\xc2\x7a\x4a\x0a\x5f\xca\x92\x52\xbc\xc3\x49\x95\x63\xc3\x0b\x93\x60\x3b\x54\x82\x33\x54\x32\xdf\xa0\x12\x7e\x4d\xa5\xfe\x37\x4c\xe5\x87\xef\xc6\x9b\x0f\x00\x44\x56\xe1\x8a\x6d\x90\x74\x05\x49\xd1\x96\x38"
        "\x1e\x38\x01\x94\xc7\xe5\x9b\x6e\x41\x87\x4a\x86\x14\x54\x0e\xc6\xab\xa8\x94\x5a\x42\x25\x8f\x40\x25\x25\x87\x4a\x4f\x3d\xa0\xcc\xb4\x2b\x0e\x3e\xd8\x42\xd2\xae\x50\x44\xf9\xb0\x5d\xcc\xd1\x80\xc9\xf5\x98\x0d\x6c\xd5\xa1\x92\xd1\x0b\x95\xae"
        "\xde\x87\x09\x13\x28\x0b\xf7\x01\x25\xe5\x5b\xf9\x26\xb9\x98\x54\x1a\xcb\x48\x52\x3f\xc5\x7d\xac\xa3\xe3\x9e\x29\xa0\x00\xa1\x66\xf3\xa9\x91\x74\xa9\xf8\x16\x1e\x65\x5e\x70\x0c\xb2\x01\x47\x5a\x84\x0b\x71\x83\x78\x94\x56\xfd\x70\x5c\xd0\xb8"
        "\x71\x38\x30\x62\x86\xe3\x48\x3b\x30\xd2\xb6\x80\xc6\x97\x0c\x3c\xda\x77\xe2\x31\xbd\x96\x48\xff\xbb\x1e\x0e\x09\x92\x49\xd9\x18\xd7\x4c\x20\xa0\xf4\x5c\x28\xca\xb9\x40\xf2\x90\x0c\x44\x32\x81\x44\xe4\x71\xd5\x28\x81\x7d\x27\x26\x5f\x87\x96"
        "\x87\x58\x87\x4a\x46\x9d\xa0\x2c\x7b\xe1\xd0\xe2\x34\x95\x9b\x61\xd7\xb1\x80\xca\x86\x21\x0a\x28\x37\x03\x5c\x4c\x16\x19\x7d\xbf\xa9\xca\x9e\xb0\x90\x98\x64\xc4\x04\x50\x3e\xd7\x89\x4a\xf9\xb0\x43\x25\xc6\x84\x4a\x7c\x04\x95\x76\xc2\xc0\xc6"
        "\x03\x2a\x37\x9b\xf6\x78\xee\x97\xa1\x5c\x34\x08\x26\x17\x1b\xb0\xde\xa6\x08\xaf\x0e\x49\xb1\x29\x3d\xbf\xf1\xa4\x59\x4a\x9f\xd5\xa1\xb2\x70\xc2\x7e\x4a\x82\x32\xbd\x69\x3f\x22\x19\x40\x59\xb4\x49\x50\x6e\x5b\xc1\xeb\x6d\xc1\x64\x62\x39\x21"
        "\xe9\xfd\xe7\x45\x79\xde\x56\x0a\x6f\x88\x10\x94\x6f\x3e\xb0\x2b\xc9\x2a\x5c\xaf\x80\x4a\xd7\x2f\xd9\xb9\x09\x94\xf4\x00\x2a\x0f\xe5\x9b\xae\x7f\x01\x25\x17\x02\x98\x1c\x0c\x57\x65\xe2\xad\x2e\x24\xa7\xf7\xdf\x76\x47\xb1\x44\xfd\xa6\x1e\x54"
        "\x26\x59\x41\x25\xa3\x51\x54\xda\x13\x8a\x29\x8d\x2d\x37\x8b\x01\x94\x0b\x94\xd8\x86\x0b\x4f\xd8\x65\x0b\x26\xa9\xde\xfc\xdd\x54\x44\x64\xd9\x7c\x20\xe9\xf2\xad\xf1\x9b\xe3\x0c\x6d\x36\xed\xf6\xe5\x27\x80\x12\x97\xc3\xe4\xb0\x25\x60\x40\xeb"
        "\xaf\x61\x3d\x05\x13\xb4\x49\xa7\xe0\x07\xe8\xd9\xb0\x18\xa4\x03\x8b\xee\x11\x30\xda\x0e\xec\x48\x2f\xa4\xc7\x63\x87\x47\x76\x96\x79\xc4\xe0\x9d\x68\x13\x1c\x07\x97\x94\x33\x5e\x36\xf0\x68\xe3\x09\xc7\xa4\x72\xde\x8f\xea\x11\xa5\x38\xf0\x98"
        "\xae\x1b\x1b\xd2\x23\x08\x26\xdf\x5c\x58\x94\xb4\x03\x25\x5b\xd8\x50\x32\x82\x04\xe5\xa1\x6c\xac\x48\x8c\x27\x19\xb7\x68\x79\x88\x15\x50\x32\xeb\x64\xa4\xf2\x0d\x05\x22\x97\xdd\xb0\xbc\x25\xd4\x08\x7b\x40\xf3\xf3\x77\x6b\x10\x95\x9b\x11\x0e"
        "\x21\xa4\xf4\xfd\xe6\xaa\x33\xc7\x0c\x89\xcf\x06\x54\xda\x77\xa2\x92\x7d\x01\x94\xc9\x06\x14\x93\xc1\x62\x12\x92\xf6\xc2\xf4\x8e\xe8\x30\xb9\xbd\x69\xcf\xf9\xdd\x85\xa0\x72\xd1\x22\xdf\x9a\x54\xbc\xb7\x29\xc2\xab\x23\xbd\x29\x99\xdf\xa2\xd2"
        "\x2c\xa5\x4f\x2a\xa0\xe4\x2a\x34\xce\xd3\x11\x91\x5c\xa6\xbc\x27\x9d\xd0\x72\x60\x58\x61\xfd\xee\x77\xdb\xfb\xad\x43\x25\x68\x43\xa5\xf7\x9f\x57\xa5\x2f\x0e\x2a\xf2\xe7\x7b\xd7\x9b\x0f\x2c\x4a\x72\xfa\x5c\xad\x05\x93\x2e\x5f\xb2\x73\x0f\x44"
        "\xb2\x21\x3a\x4c\x1e\x17\x6f\xce\xff\x5b\xeb\x47\x3f\x3a\x54\x72\xb1\x85\x4a\x6f\x75\x51\xc9\xdd\x0e\x2a\x03\x21\x16\xe5\x33\x9e\x2f\x06\x65\x28\xd9\x1b\x62\xd2\x96\xd0\x53\x69\x6c\xb9\x57\x60\x89\xf2\x50\x0d\x98\x7c\x77\xf1\x61\x93\x75\xa8"
        "\xa4\x7a\xf3\x77\x4f\x51\x66\xb4\xc2\x50\x52\xbe\x35\xdf\x18\x17\x94\x6c\x3a\x33\x49\xfd\x20\xd5\x8e\xd0\x79\xe8\x18\x01\x72\x6a\xfd\x5d\x1e\xf8\xf8\xc1\x23\x22\x1f\xf4\x04\x38\xfa\xc2\x95\xbe\x80\xa5\x71\xb4\x19\xf2\xed\xa3\xc7\x63\x81\xe3"
        "\xc6\xdf\xd0\xc8\x75\x35\x08\xf5\xdc\x3f\x92\xfd\x5e\xbe";
        std::string want, got;
        for (int i = 0; i < 400; ++i) want += std::to_string(i * 7 % 113) + " " + std::to_string(i * i % 97) + " " + std::to_string(i % 13) + ";";
        CHECK(inflate(packed, sizeof packed - 1, want.size(), &got) && got == want);
        CHECK(!inflate(packed, sizeof packed - 1, want.size() - 1, &got) && !inflate(packed, 200, want.size(), &got));
        for (size_t i = 2; i < sizeof packed - 5; i += 3) { std::string b(packed, sizeof packed - 1); b[i] = char(b[i] ^ 0x55); inflate(b.data(), b.size(), want.size(), &got); }

        Mesh m, box_; int holes = -1;
        const float P[8][3] = {{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 1, 0}, {0, 0, .5f}, {2, 0, .5f}, {2, 1, .5f}, {0, 1, .5f}};
        const int Q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {1, 2, 6, 5}, {0, 4, 7, 3}};
        std::vector<uint16_t> tri;
        for (const auto& q : Q) for (int k : {0, 1, 2, 0, 2, 3}) tri.push_back(uint16_t(q[k]));
        std::string bin;
        for (const auto& p : P) raw(&bin, p, 12);
        for (uint16_t i : tri) one(&bin, i);
        const std::string rest = "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]}],\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0.0,0.0,1]}}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":8,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":36,\"type\":\"SCALAR\"}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":96},{\"buffer\":0,\"byteOffset\":96,\"byteLength\":72}],\"buffers\":[{\"byteLength\":168}]}";
        CHECK(read_model(glb_of("{\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}]," + rest, bin), &m, &holes) == READ && holes == 0 && closed(m) && m.tri.size() == 36 && m.color[0] == 0xff0000);
        Box b = m.all();
        CHECK(near_v(b.hi, {1, 0.5f, 0.25f}) && fabs(volume(m) - 1) < 1e-3);
        CHECK(read_model(glb_of("{\"scenes\":[{\"nodes\":[1]}],\"nodes\":[{\"mesh\":0,\"scale\":[1,2,1]},{\"rotation\":[0,0,0.70710678,0.70710678],\"translation\":[5,6,7],\"children\":[0,2]},{\"mesh\":0,\"translation\":[10,0,0]}]," + rest, bin), &m, &holes) == READ && m.parts.size() == 2 && closed(m));
        b = m.all();
        CHECK(near_v(b.hi, {2.0f / 12, 1, 0.5f / 12}));
        CHECK(near_v(m.box(1).lo, {0, 1 - 4.0f / 12, -0.5f / 12}));
        CHECK(read_model(glb_of("{\"extensionsRequired\":[\"KHR_draco_mesh_compression\"]," + rest, bin), &m, &holes) == SQUEEZED);
        CHECK(read_model(glb_of("{" + rest, bin.substr(0, 100)), &m, &holes) == STRANGE);
        { const std::string g = glb_of("{" + rest, bin); for (size_t i = 0; i < g.size(); i += 7) { read_model(g.substr(0, i), &m, nullptr); std::string h = g; h[i] = char(h[i] ^ 0x21); read_model(h, &m, nullptr); } }

        for (bool wide : {false, true}) for (bool stored : {false, true}) {
            std::vector<double> v; std::vector<int32_t> poly;
            for (const auto& p : P) for (float x : p) v.push_back(double(x) * 100);
            for (const auto& q : Q) for (int k = 0; k < 4; ++k) poly.push_back(k == 3 ? -q[k] - 1 : q[k]);
            const auto geometry = [&](int64_t id) { Fbx g("Geometry"); g.id(id).text("g").text("Mesh"); g.add(Fbx("Vertices").list('d', v, stored)); g.add(Fbx("PolygonVertexIndex").list('i', poly, stored)); return g; };
            const auto model = [&](int64_t id, std::vector<Fbx> p) { Fbx g("Model"); g.id(id).text("m").text("Mesh"); Fbx q("Properties70"); for (const Fbx& i : p) q.add(i); return g.add(q); };
            const auto link = [](int64_t a, int64_t c) { Fbx l("C"); return l.text("OO").id(a).id(c); };
            Fbx objects("Objects"), links("Connections"), settings("GlobalSettings"), axis("Properties70");
            settings.add(axis.add(prop("UpAxis", {2})));
            Fbx shape("Geometry"); shape.id(7).text("s").text("Shape"); shape.add(Fbx("Vertices").list('d', v, false));
            Fbx skin("Material"); skin.id(9).text("a").text(""); skin.add(Fbx("Properties70").add(prop("DiffuseColor", {0, 1, 0})));
            objects.add(geometry(1)).add(shape).add(model(2, {prop("Lcl Rotation", {0, 0, 90}), prop("Lcl Scaling", {2, 1, 1})})).add(model(3, {prop("Lcl Translation", {0, 0, 300})})).add(skin);
            links.add(link(1, 2)).add(link(2, 3)).add(link(9, 2)).add(link(3, 0));
            std::string f("Kaydara FBX Binary  \0\x1a\0", 23);
            one(&f, uint32_t(wide ? 7700 : 7400));
            for (const Fbx* n : {&settings, &objects, &links}) f += n->write(f.size(), wide);
            f += std::string(wide ? 25 : 13, '\0');
            CHECK(read_model(f, &m, &holes) == READ && closed(m) && holes == 0 && m.tri.size() == 36 && m.color[0] == 0x00ff00);
            b = m.all();
            CHECK(near_v(b.hi, {0.25f, 0.125f, 1}));
            for (size_t i = 27; i < f.size(); i += 5) { read_model(f.substr(0, i), &m, nullptr); std::string h = f; h[i] = char(h[i] ^ 0x11); read_model(h, &m, nullptr); }
        }

        make(HEAD, 60, &box_);
        CHECK(read_model(write_stl(box_), &m, &holes) == READ && holes == 0 && closed(m) && m.tri.size() == box_.tri.size() && m.p.size() == box_.p.size());
        { const Box x = box_.all(), y = m.all(); const V s = x.hi - x.lo, r = y.hi - y.lo; CHECK(fabsf(s.y / s.x - r.y / r.x) < 1e-3f && fabsf(s.z / s.x - r.z / r.x) < 1e-3f); }
        std::string words = "solid a\n";
        for (const auto& q : Q) for (int half = 0; half < 2; ++half) { words += "facet normal 0 0 0\nouter loop\n"; for (int k : {0, half + 1, half + 2}) words += "vertex " + std::to_string(P[q[k]][0]) + " " + std::to_string(P[q[k]][1]) + " " + std::to_string(P[q[k]][2]) + "\n"; words += "endloop\nendfacet\n"; }
        CHECK(read_model(words + "endsolid a\n", &m, &holes) == READ && m.p.size() == 8 && closed(m) && near_v(m.all().hi, {1, 0.25f, 0.5f}));
        std::string head = "ply\nformat ascii 1.0\ncomment x\nelement vertex 8\nproperty float x\nproperty float y\nproperty float z\nproperty uchar red\nproperty uchar green\nproperty uchar blue\nelement face 6\nproperty list uchar int vertex_indices\nend_header\n", bytes = head;
        bytes.replace(bytes.find("ascii"), 5, "binary_little_endian");
        for (const auto& p : P) { head += std::to_string(p[0]) + " " + std::to_string(p[1]) + " " + std::to_string(p[2]) + " 10 20 30\n"; raw(&bytes, p, 12); bytes += "\x0a\x14\x1e"; }
        for (const auto& q : Q) { head += "4"; bytes += "\x04"; for (int k : q) { head += " " + std::to_string(k); one(&bytes, int32_t(k)); } head += "\n"; }
        for (const std::string& s : {head, bytes}) CHECK(read_model(s, &m, &holes) == READ && closed(m) && m.tri.size() == 36 && m.color[0] == 0x0a141e && near_v(m.all().hi, {1, 0.5f, 0.25f}));
        for (size_t i = 0; i < bytes.size(); i += 3) { read_model(bytes.substr(0, i), &m, nullptr); std::string h = bytes; h[i] = char(h[i] ^ 0x41); read_model(h, &m, nullptr); }
        CHECK(read_model("hello", &m, nullptr) == STRANGE && read_model("", &m, nullptr) == STRANGE && read_model(write_obj(box_), &m, nullptr) == READ);
    }
    {
        Mesh ball; make(BALL, 60, &ball);
        Work w; { Mesh c = ball; w.start(std::move(c)); }
        std::vector<V> at, by;
        for (int i = -20; i <= 20; ++i) { const float a = float(i) * 0.04f; at.push_back({0.9f * cosf(a), 0.9f * sinf(a), 0}); by.push_back({0.2f, 0, 0}); }
        w.begin(); w.bend(at, by, 0.5f, true); w.end();
        CHECK(sound(w.m) && closed(w.m) && fabsf(w.m.all().hi.x - 1.1f) < 0.03f && fabsf(w.m.all().lo.x + 1.1f) < 0.03f && fabsf(w.m.all().hi.y - ball.all().hi.y) < 0.02f);
        CHECK(w.undo() && !w.can_undo() && !memcmp(w.m.p.data(), ball.p.data(), ball.p.size() * 12));
        w.begin(); w.bend(at, by, 0.5f, false); w.end();
        CHECK(fabsf(w.m.all().hi.x - 1.1f) < 0.03f && fabsf(w.m.all().lo.x - ball.all().lo.x) < 1e-4f);
        w.undo();
        w.bend(at, by, 0.5f, true); CHECK(!w.can_undo() && !memcmp(w.m.p.data(), ball.p.data(), ball.p.size() * 12));
        w.begin(); w.bend({}, {}, 0.5f, true); w.end(); CHECK(!w.can_undo());

        const std::vector<uint8_t> on = w.near_to({{1, 0, 0}}, 0.3f, 0);
        size_t in = 0; bool right = on.size() == w.m.p.size();
        for (size_t i = 0; right && i < on.size(); ++i) { const float d = length(w.m.p[i] - V{1, 0, 0}); in += on[i]; if (on[i] ? d > 0.301f : d < 0.299f) right = false; }
        CHECK(right && in > 5 && w.near_to({{1, 0, 0}}, 0.3f, 5).empty());

        w.splice(1, 0, {tube({{{2, 0, 0}, 0.1f}, {{2, 1, 0}, 0.1f}})}, 0);
        w.fill(0x112233); w.join();
        CHECK(w.undo() && w.m.parts.size() == 1 && !w.can_undo() && w.redo() && w.m.parts.size() == 2 && w.m.color[0] == 0x112233 && !w.can_redo());

        std::vector<Node> n{{{0, 1, 0}, 0.2f, {0, 0, 1}, 0.4f}, {{0, 0, 0}, 0.2f, {0, 0, 1}, 0.4f}, {{0, -1, 0}, 0.02f, {0, 0, 1}, 0.4f}};
        const Piece lock = tube(n);
        Mesh one_; one_.splice(0, 0, {lock});
        const Box b = one_.all();
        CHECK(closed(one_) && volume(one_) > 0 && b.hi.x - b.lo.x > 0.35f && b.hi.z - b.lo.z < 0.25f);
        for (int e = 1; e < 5; ++e) { float r = 0; for (const V& v : one_.p) if (fabsf(v.y + float(e) * 0.2f) < 0.06f) r = std::max(r, fabsf(v.x)); CHECK(r < 0.215f); }
        const Matrix turn{{0, 0, 1, 0, 1, 0, -1, 0, 0}, {0, 0, 0}};
        const Piece t = moved(lock, turn), again = tube(t.part.nodes);
        CHECK(fabsf(t.part.nodes[0].up.x) > 0.99f && again.p.size() == t.p.size());
        { float worst = 0; for (size_t i = 0; i < t.p.size(); ++i) { float best = 9; for (const V& v : again.p) best = std::min(best, length(t.p[i] - v)); worst = std::max(worst, best); } if (worst >= 1e-3f) printf("turned lock: %.4f\n", worst); CHECK(worst < 1e-3f); }

        const std::string d = save(one_, Look());
        Mesh back; CHECK(load(d, &back, nullptr) && back.parts[0].nodes.size() == 3 && back.parts[0].nodes[1].flat == 0.4f && back.parts[0].nodes[1].up.z == 1 && back.tri == one_.tri);
        for (size_t i = 0; i < d.size(); i += 101) CHECK(!load(d.substr(0, i), &back, nullptr));
        std::string o = d.substr(0, 8 + sizeof(Look) + 12 + 20); o[6] = '2';
        for (const Node& k : n) { raw(&o, &k.at, 12); raw(&o, &k.r, 4); }
        o += d.substr(8 + sizeof(Look) + 12 + 20 + n.size() * sizeof(Node));
        CHECK(load(o, &back, nullptr) && back.parts[0].nodes[1].flat == 1 && back.parts[0].nodes[1].r == 0.2f && back.parts[0].nodes[2].at.y == -1 && back.tri == one_.tri);

        Mesh two = ball; { Piece p = lock; p.part.kind = LOCK; for (V& v : p.p) v = v + V{0, 0, 2}; two.splice(1, 0, {p}); } two.index();
        Hit h;
        CHECK(two.hit({0, 0, 9}, {0, 0, -1}, &h) && h.part == 1);
        CHECK(two.hit({0, 0, 9}, {0, 0, -1}, &h, -1, LOCK) && h.part == 0 && fabsf(h.at.z - 0.9f) < 0.02f);

        Mesh fine_; CHECK(remesh(ball, 90, &fine_) == FINE && closed(fine_) && fabs(volume(fine_) / volume(ball) - 1) < 0.01);
        { float worst = 0; for (const V& v : fine_.p) worst = std::max(worst, fabsf(length(v) - 0.9f)); CHECK(worst < 0.012f); }
        Mesh half; CHECK(cut(ball, 0.03f, [](V p) { return p.x; }, &half) == FINE && closed(half) && fabs(volume(half) / volume(ball) - 0.5) < 0.02);
        { float worst = 0; int seen_ = 0; for (const V& v : half.p) if (v.y * v.y + v.z * v.z < 0.6f && v.x > -0.1f) { worst = std::max(worst, fabsf(v.x)); ++seen_; } CHECK(seen_ > 100 && worst < 0.02f); }

        Work c; { Mesh m = ball; c.start(std::move(m)); }
        c.splice(1, 0, {ball.piece(0)}, 1);
        CHECK(c.twin(0) == -1 && c.twin(1) == -1);
        { Piece l = lock, r = lock; for (V& v : l.p) v = v + V{-2, 0, 0}; for (V& v : r.p) v = v + V{2, 0, 0}; c.splice(2, 0, {l, r}, 2); CHECK(c.twin(2) == 3 && c.twin(3) == 2); }
    }
    {
        Mesh ball; make(BALL, 80, &ball);
        const V eye{0, 0, 4};
        auto art = std::make_shared<Picture>();
        art->w = 8; art->h = 4; art->px.assign(32, 0xffff0000);
        for (int i = 0; i < 4; ++i) for (int k = 4; k < 8; ++k) art->px[size_t(i * 8 + k)] = 0xff0000ff;
        Print q = Print::project(eye, {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, 0.05f, 0, 0.05f, 0.025f, 0);
        q.of = art;
        float u, v, d;
        CHECK(q.put({0.2f, 0, 0}, &u, &v, &d) && fabsf(u - 0.5f) < 1e-5f && fabsf(v - 0.5f) < 1e-5f && fabsf(d - 4) < 1e-5f);
        CHECK(q.put({0.2f, 0.05f, 0}, &u, &v, &d) && fabsf(v - 0.25f) < 1e-4f && !q.put({0, 0, 5}, &u, &v, &d));
        { const V w = eye + q.way(0.3f, 0.8f) * 3; CHECK(q.put(w, &u, &v, &d) && fabsf(u - 0.3f) < 1e-4f && fabsf(v - 0.8f) < 1e-4f && fabsf(d - 3) < 1e-4f); }
        ball.fit(0, &q);
        CHECK(q.near_ > 2.8f && q.near_ < 3.1f && q.far_ > 3.1f && q.far_ < 3.5f);
        CHECK(q.over({0.1f, 0, 0.89f}, {0.1f, 0, 1}, 0x7f112233) == 0x7fff0000 && q.over({0.2f, 0, 0.88f}, {0.1f, 0, 1}, 0x112233) == 0x0000ff);
        CHECK(q.over({0.1f, 0, -0.89f}, {0, 0, -1}, 0x112233) == 0x112233 && q.over({0.1f, 0, -0.89f}, {0, 0, 1}, 0x112233) == 0x112233 && q.over({0.6f, 0, 0.7f}, {0, 0, 1}, 0x112233) == 0x112233);
        { Print t = q; t.slide(0.25f, -0.5f); CHECK(t.put({0.2f, 0, 0}, &u, &v, &d) && fabsf(u - 0.75f) < 1e-4f && fabsf(v) < 1e-4f); }
        { Print t = q; t.grow(2); CHECK(t.put({0.2f, 0.05f, 0}, &u, &v, &d) && fabsf(v - 0.375f) < 1e-4f && fabsf(u - 0.5f) < 1e-4f); }
        { Print t = q; t.turn(1.5707963f); CHECK(t.put({0.3f, 0, 0}, &u, &v, &d) && fabsf(u - 0.5f) < 1e-3f && fabsf(fabsf(v - 0.5f) - 0.5f) < 1e-3f); t.turn(-1.5707963f); float worst = 0; for (int i = 0; i < 12; ++i) worst = std::max(worst, fabsf(t.m[i] - q.m[i])); CHECK(worst < 1e-3f); }
        { Print t = q; t.frame(0.5f, 0, 0.5f, 1); CHECK(t.put({0.2f, 0, 0}, &u, &v, &d) && fabsf(u) < 1e-4f && fabsf(v - 0.5f) < 1e-4f); }
        const Matrix flip{{-1, 0, 0, 0, 1, 0, 0, 0, 1}, {}}, odd{{0, 0, 2, 0, 1.5f, 0, -1, 0, 0}, {0.3f, -1, 2}};
        CHECK(!q.flipped() == q.through(flip).flipped());
        for (const Matrix& x : {flip, odd}) { const Print t = q.through(x); const V p{0.13f, 0.02f, 0.5f}; float a, b, c; q.put(p, &a, &b, &c); CHECK(t.put(x(p), &u, &v, &d) && fabsf(u - a) < 1e-3f && fabsf(v - b) < 1e-3f && fabsf(d - c) < 1e-3f); }

        Work w; { Mesh c = ball; w.start(std::move(c)); }
        w.begin_prints(); w.end(); CHECK(!w.can_undo());
        w.begin_prints(); w.m.parts[0].prints.push_back(q); w.end();
        CHECK(w.can_undo() && w.undo() && w.m.parts[0].prints.empty() && !w.can_undo() && w.redo() && w.m.parts[0].prints.size() == 1);
        w.name(0, "face"); CHECK(w.m.parts[0].name == "face" && w.undo() && w.m.parts[0].name.empty() && w.redo() && w.m.parts[0].name == "face");
        w.name(0, "face"); CHECK(w.undo() && w.m.parts[0].name.empty()); w.redo();
        CHECK(w.pose(nullptr)); { Motion x; x.by = {1, 0, 0}; x.axis = {0, 1, 0}; x.angle = 0.5f; w.pose(x); x.by.x = 2; w.pose(x); w.end();
            const Matrix k = x.all(); CHECK(w.m.parts[0].prints[0].put(k({0.2f, 0, 0}), &u, &v, &d) && fabsf(u - 0.5f) < 1e-3f && fabsf(v - 0.5f) < 1e-3f); }
        CHECK(w.undo() && !memcmp(w.m.parts[0].prints[0].m, q.m, sizeof q.m) && w.redo());
        const std::string file = save(w.m, Look());
        Mesh back; CHECK(load(file, &back, nullptr) && back.parts[0].name == "face" && back.parts[0].prints.size() == 1 && back.parts[0].prints[0].of->px == art->px && !memcmp(back.parts[0].prints[0].m, w.m.parts[0].prints[0].m, 48) && back.tri == w.m.tri && back.color == w.m.color);
        for (size_t i = 0; i < file.size(); i += 97) CHECK(!load(file.substr(0, i), &back, nullptr));
        for (size_t i = 8; i < 800 && i < file.size(); ++i) { std::string o = file; o[i] = char(o[i] ^ 0x81); Mesh x; load(o, &x, nullptr); }
        CHECK(save(ball, Look())[6] == '3' && file[6] == '4');
        w.undo();
        CHECK(write_obj(w.m).find("o face") != std::string::npos && write_obj(w.m).find("1.0000 0.0000 0.0000") != std::string::npos);

        { Mesh c = ball; w.start(std::move(c)); }
        w.grade({0, 0.9f, 0}, {0, -0.9f, 0}, 0xff0000, 0x0000ff, false, true);
        auto top = [&](float y) { uint32_t c = 0; float best = 9; for (size_t i = 0; i < w.m.p.size(); ++i) if (fabsf(w.m.p[i].y - y) < best) { best = fabsf(w.m.p[i].y - y); c = w.m.color[i]; } return c; };
        CHECK((top(0.9f) & 0xffffff) == 0xff0000 && (top(-0.9f) & 0xffffff) == 0x0000ff && abs(int(top(0) >> 16 & 255) - 128) < 8);
        CHECK(w.undo() && w.m.color == ball.color && !w.can_undo());
        for (size_t i = 0; i < w.m.p.size(); ++i) if (w.m.p[i].x > 0) w.m.color[i] |= 0xff000000;
        const std::vector<uint32_t> was = w.m.color;
        w.grade({0, 0.9f, 0}, {0, 0, 0}, 0xff0000, 0, true, false);
        { bool kept = true, faded = true; for (size_t i = 0; i < w.m.p.size(); ++i) { if (w.m.p[i].x > 0) kept &= w.m.color[i] == was[i]; else if (w.m.p[i].y < 0) faded &= w.m.color[i] == was[i]; } CHECK(kept && faded && (top(0.9f) & 0xffffff) != 0); }
        w.undo(); CHECK(w.m.color == was); w.grade({1, 1, 1}, {1, 1, 1}, 0, 0, false, true); CHECK(!w.can_undo());
        { Mesh c = ball; w.start(std::move(c)); } w.grade({0.3f, 0, 0}, {0.9f, 0, 0}, 0xff0000, 0x00ff00, false, true);
        { bool even = true; for (size_t i = 0; i < w.m.p.size(); ++i) { const float t = std::min(1.0f, std::max(0.0f, (fabsf(w.m.p[i].x) - 0.3f) / 0.6f)); even &= fabsf(float(w.m.color[i] >> 8 & 255) - 255 * t * t * (3 - 2 * t)) < 2; } CHECK(even); }

        { Mesh c = ball; w.start(std::move(c)); }
        { Piece p = ball.piece(0); for (V& o : p.p) o = o * 1.02f; w.splice(1, 0, {p}, 1); }
        for (int tool : {HEAP, SMOOTH, GRAB}) for (int part : {0, 1}) {
            w.active = part;
            const Mesh before = w.m;
            Brush b; b.tool = tool; b.radius = 0.4f; b.strength = 0.8f; b.mirror = true; b.alone = true;
            const V at{0.5f, 0, part ? 0.77f : 0.74f};
            w.begin(at, b);
            if (tool == GRAB) { w.hold(b, at); w.drag({0.2f, 0, 0.3f}); } else for (int i = 0; i < 6; ++i) w.dab(b, at);
            w.end();
            uint32_t p0, p1; w.m.range(1 - part, &p0, &p1);
            CHECK(!memcmp(&w.m.p[p0], &before.p[p0], (p1 - p0) * 12) && memcmp(w.m.p.data(), before.p.data(), before.p.size() * 12));
            w.undo();
        }
    }
    {
        Mesh a; make(BALL, 80, &a);
        Piece p = a.piece(0);
        for (V& o : p.p) o.x += 1.3f;
        a.splice(1, 0, {p});
        Mesh sharp, soft;
        CHECK(combine(a, Mesh(), TOGETHER, cell_of(a), &sharp) == FINE);
        soft = sharp;
        fuse(&soft, a, 0.2f);
        const auto far_from = [](const Mesh& m) { std::vector<std::tuple<float, float, float>> o; for (const V& v : m.p) if (fabsf(v.x - 0.65f) > 0.75f) o.push_back(std::make_tuple(v.x, v.y, v.z)); std::sort(o.begin(), o.end()); return o; };
        float waist = 9, was = 9; for (const V& o : soft.p) if (fabsf(o.x - 0.65f) < 0.02f) waist = std::min(waist, hypotf(o.y, o.z)); for (const V& o : sharp.p) if (fabsf(o.x - 0.65f) < 0.02f) was = std::min(was, hypotf(o.y, o.z));
        printf("fuse: waist %.3f to %.3f, volume %.3f to %.3f\n", was, waist, volume(sharp), volume(soft));
        CHECK(closed(soft) && sound(soft) && soft.tri.size() == sharp.tri.size() && far_from(soft) == far_from(sharp) && far_from(soft).size() > 1000 && waist > was + 0.02f && volume(soft) > volume(sharp) && volume(soft) < volume(sharp) * 1.1);
        Mesh same_ = sharp; fuse(&same_, a, 0); CHECK(!memcmp(same_.p.data(), sharp.p.data(), sharp.p.size() * 12));

        Work w; { Mesh c; make(BALL, 80, &c); w.start(std::move(c)); }
        Piece q = w.m.piece(0);
        const std::vector<uint8_t> on = w.near_to({{0, 0, 1}}, 0.3f, 0);
        const size_t before = q.tri.size();
        CHECK(refine(&q, 0.012f, &on) && q.tri.size() > before);
        w.splice(0, 1, {q}, 0);
        float near_ = 0; size_t n = 0, far_n = 0; Mesh c; make(BALL, 80, &c);
        for (size_t t = 0; t < w.m.tri.size(); t += 3) { const V m_ = w.m.p[w.m.tri[t]]; if (length(m_ - V{0, 0, 1}) < 0.2f) { near_ += length(w.m.p[w.m.tri[t + 1]] - m_); ++n; } far_n += m_.z < 0; }
        size_t old_n = 0; for (size_t t = 0; t < c.tri.size(); t += 3) old_n += c.p[c.tri[t]].z < 0;
        CHECK(closed(w.m) && sound(w.m) && near_ / float(n) < 0.0125f && far_n == old_n && w.undo() && w.m.tri == c.tri);
    }
    {
        Mesh big;
        make(BALL, 330, &big);
        const Piece one = big.piece(0);
        CHECK(one.tri.size() / 3 < MOST);
        Matrix x;
        while (big.tri.size() / 3 <= MOST + MOST / 5) { x.by.x += 2; Piece p = moved(one, x); p.color[7] = uint32_t(big.parts.size()); p.part.kind = COMIC; big.splice(int(big.parts.size()), 0, {p}); }
        printf("over the old limit: %zu triangles in %zu parts\n", big.tri.size() / 3, big.parts.size());
        for (int named = 0; named < 2; ++named) {
            if (named) big.parts[1].name = "skirt";
            const std::string file = save(big, Look());
            CHECK(file[6] == (named ? '4' : '3') && load(file, nullptr, nullptr) && !load(file.substr(0, file.size() - 4), nullptr, nullptr));
            Mesh back;
            CHECK(load(file, &back, nullptr) && back.parts.size() == big.parts.size() && back.parts[1].name == big.parts[1].name && back.p.size() == big.p.size() && !memcmp(back.p.data(), big.p.data(), big.p.size() * sizeof(V)) && back.color == big.color && back.tri == big.tri && back.parts.back().kind == COMIC);
        }
    }
    {
        const auto gap = [](V a, V b) { return length(a - b); };
        Swing s;
        s.axis = unit({1, 2, -0.5f}); s.angle = 2.2f; s.grow = 1.4f; s.by = {0.3f, -0.8f, 0.5f};
        Mesh ball;
        make(BALL, 40, &ball);
        std::vector<V> to;
        std::vector<uint32_t> ids;
        for (V v : ball.p) { ids.push_back(uint32_t(ids.size())); to.push_back(s.at(1)(v)); }
        const Swing f = swing(ball.p.data(), to.data(), ids);
        CHECK(fabsf(f.angle - 2.2f) < 1e-3f && gap(f.axis, s.axis) < 1e-3f && fabsf(f.grow - 1.4f) < 1e-3f && gap(f.by, s.by) < 2e-3f);
        for (float grow : {1.0f, 0.6f}) for (float angle : {0.0f, 0.4f, 3.0f}) {
            Swing q = s; q.grow = grow; q.angle = angle;
            const V p{0.2f, 0.5f, -0.7f};
            V twice = q.at(0.5f)(q.at(0.5f)(p)), once = q.at(1)(p);
            CHECK(gap(twice, once) < 1e-5f && gap(q.at(0)(p), p) < 1e-6f && gap(q.at(0.3f)(q.at(0.7f)(p)), once) < 1e-5f);
        }

        Work w;
        Mesh m;
        make(BALL, 60, &m);
        w.start(std::move(m));
        Mesh arm;
        make(PILL, 40, &arm);
        Matrix x; for (float& r : x.r) r *= 0.3f; x.by = {1.2f, 0, 0};
        w.splice(1, 0, {moved(arm.piece(0), x)}, 1);
        const std::vector<V> rest = w.m.p;
        w.add_key(Look(), false);
        CHECK(w.m.keys.size() == 2 && w.m.key == 1 && w.m.keys[0].shape->p.size() == w.m.p.size());
        const V joint{0.9f, 0, 0};
        V middle;
        w.pose(&middle);
        Motion turn_; turn_.middle = joint; turn_.axis = {0, 0, 1}; turn_.angle = 1.5f;
        w.pose(turn_);
        w.end();
        const std::vector<V> up = w.m.p;
        w.write_key(Look(), false);
        CHECK(w.m.same(*w.m.keys[1].shape) && w.m.keys[0].shape->p[5].x == rest[5].x);
        {
            const Between b(w.m, w.m.keys[0], w.m.keys[1]);
            Mesh o = w.m;
            float worst = 0, still = 0;
            b.at(0.5f, &o);
            uint32_t p0, p1;
            w.m.range(1, &p0, &p1);
            Motion half = turn_; half.angle = 0.75f;
            for (uint32_t i = 0; i < p1; ++i) if (i < p0) still = std::max(still, gap(o.p[i], rest[i])); else worst = std::max(worst, gap(o.p[i], half(rest[i], 1)));
            CHECK(worst < 1e-3f && still == 0);
            b.at(0, &o); CHECK(!memcmp(o.p.data(), rest.data(), rest.size() * sizeof(V)));
            b.at(1, &o); CHECK(!memcmp(o.p.data(), up.data(), up.size() * sizeof(V)));
        }
        CHECK(w.undo() && w.m.key == 1 && !memcmp(w.m.p.data(), rest.data(), rest.size() * sizeof(V)) && w.m.same(*w.m.keys[1].shape));
        CHECK(w.redo() && !memcmp(w.m.p.data(), up.data(), up.size() * sizeof(V)) && w.m.same(*w.m.keys[1].shape));
        w.to_key(0);
        CHECK(w.m.key == 0 && !memcmp(w.m.p.data(), rest.data(), rest.size() * sizeof(V)));
        CHECK(w.undo() && w.m.key == 1 && w.m.same(*w.m.keys[1].shape) && w.redo() && w.m.key == 0);
        w.add_key(Look(), false);
        CHECK(w.m.keys.size() == 3 && w.m.key == 1 && w.m.keys[2].shape->p[p_last(w.m)].x == up[p_last(w.m)].x);
        w.shift_key(2, 0);
        CHECK(w.m.key == 2 && w.m.keys[0].shape->p[p_last(w.m)].x == up[p_last(w.m)].x);
        w.drop_key(2);
        CHECK(w.m.keys.size() == 2 && w.m.key == 1);
        CHECK(w.undo() && w.m.keys.size() == 3 && w.redo() && w.m.keys.size() == 2);

        const auto near_to = [&](const Work& k, int key, int part, float most) {
            uint32_t p0, p1;
            k.m.range(part, &p0, &p1);
            float far_ = 0;
            const std::vector<V>&a = k.m.keys[size_t(key)].shape->p, &b = k.m.p;
            for (uint32_t i = p0; i < p1; ++i) far_ = std::max(far_, gap(a[i], turn_(b[i], 1)));
            if (far_ >= most) printf("off by %g\n", double(far_));
            return far_ < most;
        };
        CHECK(near_to(w, 0, 1, 1e-4f));
        Mesh fine;
        CHECK(remesh(w.m.only({1}), 90, &fine) == FINE);
        w.splice(1, 1, {fine.piece(0)}, 1);
        CHECK(w.m.keys[0].shape->p.size() == w.m.p.size() && near_to(w, 0, 1, 0.012f));
        CHECK(w.undo() && near_to(w, 0, 1, 1e-4f) && w.redo());
        Piece thin = w.m.piece(1);
        CHECK(thin.poses.size() == 2 && refine(&thin, 0.004f) && thin.poses[0].p.size() == thin.p.size());
        w.splice(1, 1, {thin}, 1);
        CHECK(near_to(w, 0, 1, 0.012f));
        w.splice(2, 0, {moved(w.m.piece(1), {{-1, 0, 0, 0, 1, 0, 0, 0, 1}, {}})}, 1);
        CHECK(w.m.keys[0].shape->nodes.size() == 3 && w.m.keys[0].shape->p.size() == w.m.p.size());
        { uint32_t a, b, c, d; w.m.range(1, &a, &b); w.m.range(2, &c, &d); const auto& p = w.m.keys[0].shape->p; CHECK(d - c == b - a && gap(p[c + 9], {-p[a + 9].x, p[a + 9].y, p[a + 9].z}) < 1e-6f); }
        w.splice(0, 1, {}, 0);
        CHECK(w.m.keys[0].shape->p.size() == w.m.p.size() && w.m.keys[1].shape->prints.size() == 2);

        w.m.keys[0].look.zoom = 2.5f;
        auto pic = std::make_shared<Picture>(); pic->w = 2; pic->h = 1; pic->px = {0xff112233, 0x80445566};
        Print stamp = Print::project({0, 0, 5}, {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, 0, 0, 0.1f, 0.1f, 0); stamp.of = pic; stamp.far_ = 9;
        w.begin_prints(); w.m.parts[0].prints.push_back(stamp); w.end();
        w.write_key(Look(), false);
        const std::string file = save(w.m, Look());
        Mesh back;
        CHECK(file[6] == '5' && load(file, nullptr, nullptr) && load(file, &back, nullptr) && back.keys.size() == 2 && back.key == w.m.key && back.keys[0].look.zoom == 2.5f);
        for (size_t k = 0; k < 2; ++k) CHECK(back.keys[k].shape->p.size() == w.m.p.size() && !memcmp(back.keys[k].shape->p.data(), w.m.keys[k].shape->p.data(), w.m.p.size() * sizeof(V)) && back.keys[k].shape->prints[0].size() == w.m.keys[k].shape->prints[0].size());
        CHECK(back.keys[size_t(back.key)].shape->prints[0][0].of->px == pic->px);
        for (size_t cut : {size_t(1), size_t(12), file.size() / 3, file.size() / 2}) CHECK(!load(file.substr(0, file.size() - cut), nullptr, nullptr));
        Mesh plain;
        make(CUBE, 30, &plain);
        w.replace(std::move(plain));
        CHECK(w.m.keys.empty() && w.m.key == -1 && w.undo() && w.m.keys.size() == 2 && w.m.keys[0].shape->p.size() == w.m.p.size());
        w.replace(std::move(back));
        CHECK(w.m.keys.size() == 2 && w.m.same(*w.m.keys[size_t(w.m.key)].shape));

        {
            Work u;
            make(BALL, 60, &m);
            u.start(std::move(m));
            make(PILL, 40, &arm);
            u.splice(1, 0, {moved(arm.piece(0), x)}, 1);
            u.add_key(Look(), false);
            u.pose(&middle);
            u.pose(turn_);
            u.end();
            Mesh all;
            CHECK(combine(u.m.only({0, 1}), Mesh(), TOGETHER, cell_of(u.m), &all) == FINE);
            u.splice(0, 2, {all.piece(0)}, 0);
            Motion home = turn_; home.angle = -1.5f;
            float body = 0, hand = 0;
            for (size_t i = 0; i < u.m.p.size(); ++i) {
                const V v = u.m.p[i], k = u.m.keys[0].shape->p[i], h = home(v, 1);
                if (length(v) > 1.05f && h.x > 1.1f) hand = std::max(hand, gap(k, h)); else if (length(v) < 1.001f && v.y < 0) body = std::max(body, gap(k, v));
            }
            CHECK(body < 0.01f && hand > 0 && hand < 0.03f);
            if (!(body < 0.01f && hand < 0.03f)) printf("joined: body %g, hand %g\n", double(body), double(hand));
        }

        Work one;
        make(PILL, 70, &m);
        one.start(std::move(m));
        for (uint32_t& c : one.m.color) c &= 0xffffff;
        for (size_t i = 0; i < one.m.p.size(); ++i) { const float k = std::min(1.0f, std::max(0.0f, (0.25f - one.m.p[i].y) / 0.2f)); one.m.color[i] |= uint32_t(k * 255) << 24; }
        const std::vector<V> was = one.m.p;
        one.add_key(Look(), false);
        one.pose(&middle);
        Motion bow; bow.middle = middle; bow.axis = {0, 0, 1}; bow.angle = 1.4f;
        one.pose(bow);
        one.end();
        one.write_key(Look(), false);
        const Between b(one.m, one.m.keys[0], one.m.keys[1]);
        Mesh o = one.m;
        b.at(0.5f, &o);
        Motion half = bow; half.angle = 0.7f;
        float tip = 0, foot = 0;
        for (size_t i = 0; i < was.size(); ++i) { const float k = free_of(one.m.color[i]); if (k >= 1) tip = std::max(tip, gap(o.p[i], half(was[i], 1))); if (k <= 0) foot = std::max(foot, gap(o.p[i], was[i])); }
        printf("bent part way: tip off by %g, foot by %g\n", double(tip), double(foot));
        CHECK(tip < 0.03f && foot == 0);
    }
    {
        Work w;
        Mesh m;
        make(BALL, 80, &m);
        w.start(std::move(m));
        CHECK(save(w.m, Look())[6] == '3');
        w.begin_skin(0); w.end(); CHECK(!w.can_undo());
        w.begin_skin(0); w.m.parts[0].shadow = 0.3f; w.m.parts[0].gloss = 0.12f; w.end();
        CHECK(w.undo() && w.m.parts[0].shadow == 1 && w.m.parts[0].gloss == 0.5f && w.redo() && w.m.parts[0].shadow == 0.3f && w.m.parts[0].gloss == 0.12f);
        Mesh back;
        std::string file = save(w.m, Look());
        CHECK(file[6] == '6' && load(file, &back, nullptr) && back.parts[0].shadow == 0.3f && back.parts[0].gloss == 0.12f && back.keys.empty());

        const double t = now();
        const Picture big = draw(Face());
        printf("a face %.0f ms, %d x %d\n", now() - t, big.w, big.h);
        CHECK(big.w == 2048 && big.h == 2048);
        const auto px = [&](const Picture& p, float x, float y) { return p.px[size_t(y * float(p.h)) * size_t(p.w) + size_t(x * float(p.w))]; };
        CHECK(!px(big, 0.5f, 0.5f) && !px(big, 0.02f, 0.02f) && px(big, 0.5f, 1 - 0.17f) >> 24 > 200);
        size_t odd = 0, on = 0;
        for (int y = 0; y < big.h; ++y) for (int x = 0; x < big.w / 2; ++x) { const uint32_t a = big.px[size_t(y) * 2048 + size_t(x)], b = big.px[size_t(y) * 2048 + 2047 - size_t(x)]; on += a >> 24 > 0; odd += abs(int(a >> 24) - int(b >> 24)) > 2 || abs(int(a >> 8 & 255) - int(b >> 8 & 255)) > 6; }
        CHECK(on > 50000 && odd > 200 && odd < on / 20);
        Face none; none.v[GLINT] = 0;
        const Picture same_ = draw(none);
        odd = 0;
        for (int y = 0; y < big.h; ++y) for (int x = 0; x < big.w / 2; ++x) { const uint32_t a = same_.px[size_t(y) * 2048 + size_t(x)], b = same_.px[size_t(y) * 2048 + 2047 - size_t(x)]; odd += abs(int(a >> 24) - int(b >> 24)) > 2 || abs(int(a >> 8 & 255) - int(b >> 8 & 255)) > 6; }
        CHECK(odd == 0);
        for (int side = 0; side < 2; ++side) for (int i = 0; i < FEATURES; ++i) { Face f; f.v[i] = side ? TRAITS[i].high : TRAITS[i].low; const Picture p = draw(f, 512); CHECK(p.px != draw(Face(), 512).px); }
        for (int i = 0; i < TINTS; ++i) { Face f; f.c[i] = 0x00ff00; CHECK(draw(f, 512).px != draw(Face(), 512).px); }
        Face odd_; for (float& f : odd_.v) f = NAN; CHECK(draw(odd_, 64).w == 64);
        for (float& f : odd_.v) f = 1e9f; CHECK(draw(odd_, 64).w == 64);

        Face f;
        bool right = false;
        CHECK(spot(f, 0.7f, 1 - f.v[EYE_AT], &right) == ON_EYE && right && spot(f, 0.3f, 1 - f.v[EYE_AT], &right) == ON_EYE && !right && spot(f, 0.5f, 1 - f.v[LIPS_AT]) == ON_LIPS && !spot(f, 0.5f, 0.1f) && spot(f, 0.7f, 1 - f.v[EYE_AT] - 0.25f * (0.31f + 0.048f + 0.22f + 0.03f + 0.04f)) == ON_BROW);
        CHECK(f.set(TRAITS[EYE_HIGH].name, L"0.8") && f.v[EYE_HIGH] == 0.8f && f.set(DYES[T_IRIS].name, L"#112233") && f.c[T_IRIS] == 0x112233 && !f.set(L"x", L"1") && !f.set(TRAITS[0].name, L"a") && !f.set(DYES[0].name, L"#12"));
        Face g;
        CHECK(read(words(f), &g) && g == f && !read(L"", &g) && !read(L"what=1", &g) && g == f);

        Print q;
        CHECK(give_face(w.m, 0, f, &q) && !give_face(w.m, 3, f, &q) && q.of && fabsf(q.face->tall - 1) < 0.05f);
        float u, v, d;
        CHECK(q.put({0, 0, 1}, &u, &v, &d) && fabsf(u - 0.5f) < 0.01f && fabsf(v - 0.5f) < 0.01f && q.put({0.5f, 0.5f, 0.7f}, &u, &v, &d) && fabsf(u - 0.778f) < 0.01f && fabsf(v - 0.222f) < 0.01f);
        const V eye_{0.36f, (f.v[EYE_AT] - 0.5f) * 1.8f, 0}, front{eye_.x, eye_.y, sqrtf(0.81f - eye_.x * eye_.x - eye_.y * eye_.y)}, rear{eye_.x, eye_.y, -front.z};
        CHECK(q.over(front, unit(front), BARE) != BARE && q.over(rear, unit(rear), BARE) == BARE);
        w.begin_prints(); w.m.parts[0].prints.push_back(q); w.end();
        w.begin_prints();
        auto next = std::make_shared<Face>(f); next->v[LIPS_BOW] = 0.5f;
        w.m.parts[0].prints[0].face = next; w.m.parts[0].prints[0].of = drawn(*next);
        w.end();
        const std::vector<uint32_t> smile = w.m.parts[0].prints[0].of->px;
        CHECK(w.undo() && *w.m.parts[0].prints[0].face == *q.face && w.m.parts[0].prints[0].of && w.m.parts[0].prints[0].of->px == q.of->px);
        CHECK(w.redo() && w.m.parts[0].prints[0].face->v[LIPS_BOW] == 0.5f && w.m.parts[0].prints[0].of->px == smile);
        w.begin_prints(); w.m.parts[0].prints[0].of = drawn(*next); w.end();
        CHECK(w.undo() && w.redo());
        file = save(w.m, Look());
        CHECK(file[6] == '6' && file.size() < 3000000 && load(file, nullptr, nullptr) && load(file, &back, nullptr) && back.parts[0].prints.size() == 1 && *back.parts[0].prints[0].face == *next && back.parts[0].prints[0].of->px == smile);
        {
            const uint32_t was[2] = {FEATURES, TINTS}, now[2] = {FADE, TINTS};
            const size_t at = file.find(std::string(reinterpret_cast<const char*>(was), 8));
            CHECK(at != std::string::npos);
            std::string old = file;
            old.erase(at + 8 + FADE * 4, (FEATURES - FADE) * 4).replace(at, 8, reinterpret_cast<const char*>(now), 8);
            CHECK(load(old, &back, nullptr) && *back.parts[0].prints[0].face == *next);
        }
        for (size_t cut : {size_t(1), size_t(9), file.size() / 3, file.size() - 300}) CHECK(!load(file.substr(0, file.size() - cut), nullptr, nullptr));
        w.add_key(Look(), false);
        w.begin_prints(); w.m.parts[0].prints[0].face = q.face; w.m.parts[0].prints[0].of = q.of; w.end();
        w.write_key(Look(), false);
        file = save(w.m, Look());
        CHECK(load(file, &back, nullptr) && back.keys.size() == 2 && back.keys[0].shape->prints[0][0].face->v[LIPS_BOW] == 0.5f && back.keys[1].shape->prints[0][0].face->v[LIPS_BOW] == 0 && back.keys[1].shape->prints[0][0].of->px == q.of->px);
        w.to_key(0); CHECK(w.m.parts[0].prints[0].of->px == smile && w.undo() && w.m.parts[0].prints[0].of->px == q.of->px);
    }
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
