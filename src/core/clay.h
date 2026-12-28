#pragma once
// A lump of clay: triangles that are pushed, smoothed, painted and laid anew. No Windows calls, testable alone.
// About 2 units large, y up, z towards whoever looks at it from the front.
#include <cmath>
#include <stdint.h>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace clay {
struct V { float x = 0, y = 0, z = 0; };
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V a) { return sqrtf(dot(a, a)); }
inline V unit(V a) { const float l = length(a); return l > 1e-20f ? a * (1 / l) : V{0, 0, 1}; }
struct Box { V lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f}; void add(V p); };

constexpr uint32_t BARE = 0xd6d0c8;             // clay nobody has painted
constexpr size_t MOST = 4000000;                // triangles
constexpr size_t TOTAL = 8000000, PARTS = 4096;

struct Look { float turn[4] = {0, 0, 0, 1}; float zoom = 1, x = 0, y = 0, lens = 35; float light[3] = {-0.45f, 0.6f, 0.66f}; };    // how it was looked at
struct Hit { float t = 0; V at, normal; uint32_t color = 0; int part = 0; };

struct Node { V at; float r = 0.05f; V up; float flat = 1; };
struct Matrix;
struct Picture { int w = 0, h = 0; std::vector<uint32_t> px; };
struct Face;
constexpr size_t PRINTS = 16;
struct Print {
    float m[12] = {};
    V eye;
    float near_ = 0, far_ = 1e9f;
    float crop[4] = {};
    int pair = 0;
    std::shared_ptr<const Picture> of;
    std::shared_ptr<const Face> face;
    static Print project(V eye, V right, V up, V ahead, float cx, float cy, float hx, float hy, float angle);
    bool put(V p, float* u, float* v, float* w) const;
    V way(float u, float v) const;
    bool flipped() const;
    void slide(float du, float dv);
    void grow(float k);
    void turn(float angle);
    void frame(float x, float y, float w, float h);
    Print through(const Matrix& x) const;
    uint32_t over(V p, V n, uint32_t color) const;
};
struct Part {
    uint32_t points = 0, corners = 0;
    bool shown = true;
    int kind = 0;
    std::vector<Node> nodes;
    std::string name;
    std::vector<Print> prints;
    float shadow = 1, gloss = 0.5f;
    void like(const Part& o) { shown = o.shown; kind = o.kind; name = o.name; prints = o.prints; shadow = o.shadow; gloss = o.gloss; }
};
struct Pose { std::vector<V> p; std::vector<Node> nodes; std::vector<Print> prints; };
struct Shape_ { std::vector<V> p; std::vector<std::vector<Node>> nodes; std::vector<std::vector<Print>> prints; size_t bytes() const { return p.size() * sizeof(V); } };
struct Key { std::shared_ptr<const Shape_> shape; Look look; };
struct Piece {
    Part part;
    std::vector<Pose> poses;
    std::vector<V> p;
    std::vector<uint32_t> color, tri;
    void settle();
    size_t bytes() const { return p.size() * (16 + 12 * poses.size()) + tri.size() * 4 + 64; }
};
struct Matrix {
    float r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    V by;
    V operator()(V v) const { return {r[0] * v.x + r[1] * v.y + r[2] * v.z + by.x, r[3] * v.x + r[4] * v.y + r[5] * v.z + by.y, r[6] * v.x + r[7] * v.y + r[8] * v.z + by.z}; }
};
struct Motion {
    V middle, axis{0, 1, 0};
    float angle = 0;
    V grow{1, 1, 1}, by;
    V operator()(V v, float share) const;
    Motion flipped() const;
    Matrix all() const;
};
inline float free_of(uint32_t c) { return 1 - float(c >> 24) / 255; }

struct Mesh {
    std::vector<V> p, n;                        // places and normals
    std::vector<uint32_t> color;                // 0xMMRRGGBB, MM: how much it is protected
    std::vector<uint32_t> tri;                  // three corners each, counter-clockwise from outside
    std::vector<uint32_t> first, ring;          // triangles around point i: ring[first[i]] up to first[i + 1]
    std::vector<Part> parts;
    std::vector<Key> keys;
    int key = -1;
    void normals();
    std::shared_ptr<Shape_> shape() const;
    bool same(const Shape_& s) const;
    enum { GROUP = 256 };
    std::vector<Box> near_, face;               // around each GROUP points, and each GROUP triangles
    void settle();                              // after p, color, tri were filled: neighbours lie side by side, the rest is worked out
    void index();                               // the same without moving anything
    void normal(uint32_t i);
    void group_points(size_t g);
    void group_faces(size_t g);
    bool hit(V from, V way, Hit* out, int only = -1, int but = -1) const;    // the first triangle that shows its outside
    Box all() const;
    Box box(int part) const;
    void range(int part, uint32_t* p0, uint32_t* p1, uint32_t* t0 = nullptr, uint32_t* t1 = nullptr) const;
    Piece piece(int part) const;
    void splice(int at, int count, const std::vector<Piece>& in);
    Mesh only(const std::vector<int>& which) const;
    float edge(int part) const;
    void fit(int part, Print* p, int n = 24) const;
    size_t bytes() const { return p.size() * 32 + tri.size() * 8; }
};

struct Swing {
    V axis{0, 1, 0};
    float angle = 0, grow = 1;
    V by;
    Matrix at(float t) const;
};
Swing swing(const V* a, const V* b, const std::vector<uint32_t>& of, const std::vector<float>* weight = nullptr);
class Between {
public:
    Between(const Mesh& m, const Key& a, const Key& b);
    void at(float t, Mesh* out) const;
    size_t bytes() const { return of.size() * 20; }
private:
    std::shared_ptr<const Shape_> from, to;
    std::vector<int> of;
    std::vector<float> share;
    std::vector<V> back;
    std::vector<Swing> move;
    std::vector<std::pair<int, int>> groups;
};
struct Follow {
    std::vector<uint32_t> corner;
    std::vector<V> weight;
    Follow(const Mesh& m, uint32_t p0, uint32_t p1, const std::vector<V>& at);
    V by(size_t i, const std::vector<V>& was, const std::vector<V>& now) const;
};
V shares(V p, V a, V b, V c);
void even(std::vector<V>* v, const std::vector<uint32_t>& tri);

enum Tool { HEAP, SWELL, PINCH, GRAB, SMOOTH, FLAT, CREASE, PAINT, PULL, MASK, TOOLS };
constexpr float GAP = 0.08f;                    // drops of a stroke lie so many radii apart
struct Brush {
    int tool = HEAP;
    float radius = 0.2f, strength = 0.5f;       // strength 0..1, pen pressure already in it
    bool invert = false, mirror = true;         // mirror: the other side of x = 0 as well
    bool alone = false;
    uint32_t color = 0;
    V by;
};
enum Cover { INVERT, CLEAR, SOFTEN, HARDEN };

// The clay with everything that can be done to it and taken back.
class Work {
public:
    Mesh m;
    int active = 0;
    int twin(int part) const;
    void begin();                               // what follows until end() is one step for undo
    void begin(V at, const Brush& b);
    void dab(const Brush& b, V at);             // not for GRAB
    void hold(const Brush& b, V at);            // GRAB: these points ...
    void drag(V by);                            // ... go there, counted from the start
    void end();
    bool middle(V* at) const;
    bool pose(V* middle, bool mirror = false);
    std::vector<uint8_t> last(int part) const;
    int other() const { return other_; }
    void pose(const Motion& x);
    void cover(int how);
    bool covered() const;
    void splice(int at, int count, std::vector<Piece>&& in, int then, bool with = false);
    void show(int part, bool on);
    std::vector<uint8_t> near_to(const std::vector<V>& at, float reach, int part) const;
    void bend(const std::vector<V>& at, const std::vector<V>& by, float reach, bool mirror);
    void join();
    void fill(uint32_t color);                  // all of it one colour, one step
    void grade(V a, V b, uint32_t from, uint32_t to, bool clear, bool mirror);
    void begin_prints();
    void begin_skin(int part);
    void name(int part, const std::string& name);
    void replace(Mesh&& other);                 // one step too
    void start(Mesh&& other);                   // nothing to take back
    void write_key(const Look& look, bool camera);
    void add_key(const Look& look, bool camera);
    void to_key(int k, bool with = false);
    void drop_key(int k);
    void shift_key(int from, int to);
    unsigned laid = 0;
    bool undo();
    bool redo();
    bool can_undo() const { return !done.empty(); }
    bool can_redo() const { return !undone.empty(); }
    // For whoever shows it: groups of points that changed; all: everything, triangles too.
    std::vector<uint8_t> stale;
    bool all_stale = true;
    unsigned count = 0;                         // goes up with every step and undo

private:
    struct Step {
        bool whole = false, with = false, keyed = false;
        std::vector<Key> keys;
        int key = -1;
        int at = 0, put = 0, active = 0;
        std::vector<Piece> old;
        std::vector<uint32_t> id;
        std::vector<V> p;
        std::vector<uint32_t> color;
        std::vector<std::pair<int, std::vector<Node>>> nodes;
        std::vector<std::pair<int, std::vector<Print>>> prints;
        std::vector<std::pair<int, std::string>> names;
        std::vector<std::pair<int, std::pair<float, float>>> skins;
        size_t bytes() const { size_t n = id.size() * 20; for (const Piece& o : old) n += o.bytes(); if (whole || (keyed && id.empty())) for (const Key& k : keys) n += k.shape->bytes() / (whole ? 1 : keys.size()); return n; }
    };
    std::deque<Step> done, undone;
    Step now;
    bool open = false;
    std::vector<uint32_t> saved, seen;          // the stroke, the round a point was last met in
    uint32_t stroke = 0, round = 0;
    struct Held { uint32_t id; float w; V from; bool other; };
    int other_ = 0;
    bool bent = false, rigid = false;
    Motion last_;
    std::vector<uint8_t> along;
    void carry(const Motion& x);
    std::vector<Held> held;
    struct Move { uint32_t id; V by; };
    std::vector<Move> moves;
    std::vector<V> push;
    std::vector<uint32_t> touched;
    void save(uint32_t i);
    void moved();                               // touched: normals and boxes again
    void swap(Step& s);
    void rekey(std::vector<Key> keys, int key, bool with = false);
    void side(const Brush& b, V at, int part);
    template <class F> void around(V at, float r, int part, F f) const;
    void trim();
};

// ---- laying the triangles anew, evenly, on a grid of `detail` steps along the longest side. Parts that overlap become one.
enum Why { FINE, EMPTY, TOO_FINE };
Why remesh(const Mesh& in, int detail, Mesh* out);
enum Join { TOGETHER, MINUS, COMMON };
Why combine(const Mesh& a, const Mesh& b, int how, float cell, Mesh* out);
Why cut(const Mesh& a, float cell, const std::function<float(V)>& away, Mesh* out);
float cell_of(const Mesh& m);
void fuse(Mesh* m, const Mesh& from, float reach);
bool refine(Piece* piece, float longest, const std::vector<uint8_t>* where = nullptr);
std::vector<Piece> loose(const Piece& piece);
bool shell(const Piece& piece, float thick, Piece* out);
Piece tube(const std::vector<Node>& nodes);
Piece lathe(const std::vector<Node>& profile);
Piece moved(const Piece& piece, const Matrix& x);
int close_holes(Mesh* m);                       // how many were closed; before settle()

enum Shape { BALL, CUBE, ROLLER, HEAD, COMIC, CONE, RING, PILL, PLATE, SHAPES, TUBE = 16, LATHE, SHELL, MODEL, LOCK = 23 };
void make(int shape, int detail, Mesh* out);

// ---- files
bool read_obj(const std::string& text, Mesh* out, int* holes);          // moved to the middle, 2 units large
std::string write_obj(const Mesh& m);
std::string write_stl(const Mesh& m);
std::string save(const Mesh& m, const Look& l);
bool load(const std::string& data, Mesh* out, Look* l);

// f(i) for 0 <= i < n on several threads
void each(int n, void (*f)(void*, int), void* with);
template <class F> void each(int n, F f) { each(n, [](void* w, int i) { (*static_cast<F*>(w))(i); }, &f); }
}  // namespace clay
