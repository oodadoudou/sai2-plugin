#pragma once
// A lump of clay: triangles that are pushed, smoothed, painted and laid anew. No Windows calls, testable alone.
// About 2 units large, y up, z towards whoever looks at it from the front.
#include <cmath>
#include <stdint.h>
#include <deque>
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

struct Hit { float t = 0; V at, normal; uint32_t color = 0; };

struct Mesh {
    std::vector<V> p, n;                        // places and normals
    std::vector<uint32_t> color;                // 0x00RRGGBB
    std::vector<uint32_t> tri;                  // three corners each, counter-clockwise from outside
    std::vector<uint32_t> first, ring;          // triangles around point i: ring[first[i]] up to first[i + 1]
    enum { GROUP = 256 };
    std::vector<Box> near_, face;               // around each GROUP points, and each GROUP triangles
    void settle();                              // after p, color, tri were filled: neighbours lie side by side, the rest is worked out
    void index();                               // the same without moving anything
    void normal(uint32_t i);
    void group_points(size_t g);
    void group_faces(size_t g);
    bool hit(V from, V way, Hit* out) const;    // the first triangle that shows its outside
    Box all() const;
    size_t bytes() const { return p.size() * 32 + tri.size() * 8; }
};

enum Tool { HEAP, SWELL, PINCH, GRAB, SMOOTH, FLAT, CREASE, PAINT, TOOLS };
constexpr float GAP = 0.08f;                    // drops of a stroke lie so many radii apart
struct Brush {
    int tool = HEAP;
    float radius = 0.2f, strength = 0.5f;       // strength 0..1, pen pressure already in it
    bool invert = false, mirror = true;         // mirror: the other side of x = 0 as well
    uint32_t color = 0;
};

// The clay with everything that can be done to it and taken back.
class Work {
public:
    Mesh m;
    void begin();                               // what follows until end() is one step for undo
    void dab(const Brush& b, V at);             // not for GRAB
    void hold(const Brush& b, V at);            // GRAB: these points ...
    void drag(V by);                            // ... go there, counted from the start
    void end();
    void fill(uint32_t color);                  // all of it one colour, one step
    void replace(Mesh&& other);                 // one step too
    void start(Mesh&& other);                   // nothing to take back
    bool undo();
    bool redo();
    bool can_undo() const { return !done.empty(); }
    bool can_redo() const { return !undone.empty(); }
    // For whoever shows it: groups of points that changed; all: everything, triangles too.
    std::vector<uint8_t> stale;
    bool all_stale = true;
    unsigned count = 0;                         // goes up with every step and undo

private:
    struct Step { bool whole = false; Mesh mesh; std::vector<uint32_t> id; std::vector<V> p; std::vector<uint32_t> color; size_t bytes() const { return whole ? mesh.bytes() : id.size() * 20; } };
    std::deque<Step> done, undone;
    Step now;
    bool open = false;
    std::vector<uint32_t> saved, seen;          // the stroke, the round a point was last met in
    uint32_t stroke = 0, round = 0;
    struct Held { uint32_t id; float w; V from; bool other; };
    std::vector<Held> held;
    struct Move { uint32_t id; V by; };
    std::vector<Move> moves;
    std::vector<V> push;
    std::vector<uint32_t> touched;
    void save(uint32_t i);
    void moved();                               // touched: normals and boxes again
    void swap(Step& s);
    void side(const Brush& b, V at);
    template <class F> void around(V at, float r, F f) const;
    void trim();
};

// ---- laying the triangles anew, evenly, on a grid of `detail` steps along the longest side. Parts that overlap become one.
enum Why { FINE, EMPTY, TOO_FINE };
Why remesh(const Mesh& in, int detail, Mesh* out);
int close_holes(Mesh* m);                       // how many were closed; before settle()

enum Shape { BALL, CUBE, ROLLER, HEAD, SHAPES };
void make(int shape, int detail, Mesh* out);

// ---- files
bool read_obj(const std::string& text, Mesh* out, int* holes);          // moved to the middle, 2 units large
std::string write_obj(const Mesh& m);
struct Look { float turn[4] = {0, 0, 0, 1}; float zoom = 1, x = 0, y = 0, lens = 35; float light[3] = {-0.45f, 0.6f, 0.66f}; };    // how it was looked at
std::string save(const Mesh& m, const Look& l);
bool load(const std::string& data, Mesh* out, Look* l);

// f(i) for 0 <= i < n on several threads
void each(int n, void (*f)(void*, int), void* with);
template <class F> void each(int n, F f) { each(n, [](void* w, int i) { (*static_cast<F*>(w))(i); }, &f); }
}  // namespace clay
