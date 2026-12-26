#include "box.h"
#include <windows.h>
#include "core/box_math.h"
#include "engine.h"
#include "patch.h"
#include "sai.h"
#include "tiles.h"
#include "view.h"

// SAI2 paints the transformed picture by carrying the piece inside one quadrangle of the layer (its
// source) to another one on the canvas (the frame). Changing both together turns the frame only.
namespace box {
namespace {
constexpr int LEVELS = 6, LEVEL = 0x260;        // the same quadrangle again for each smaller copy
const ToolSettings* on;
const sai::Box& at() { return sai::host->box; }
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

struct Now { char *tool, *edit, *frame, *shape, *source; };     // SAI2's: brush, transform, its two halves
bool open(Now* n) {
    n->tool = sai::at<char*>(sai::host->tool);
    n->edit = n->tool ? in<char*>(n->tool, 0xa0) : nullptr;
    n->frame = n->edit ? in<char*>(n->edit, 0xa80) : nullptr;
    n->shape = n->frame ? in<char*>(n->frame, 0x40) : nullptr;
    n->source = n->edit ? in<char*>(n->edit, 0x4f8) : nullptr;
    return n->tool == sai::at<char*>(at().tool) && n->shape && n->source;
}
// Left alone: more than one piece (a net), and everything SAI2 ties to one of its rulers.
bool plain(const Now& n) { return !in<void*>(n.frame, 0x50) && !in<void*>(n.edit, 8) && !in<void*>(n.edit, 0x500); }

const int CORNER[4] = {0x48, 0x58, 0x60, 0x50};
void get_source(const Now& n, P* q) { for (int i = 0; i < 4; ++i) q[i] = {in<float>(n.source, CORNER[i]), in<float>(n.source, CORNER[i] + 4)}; }
void set_source(const Now& n, const P* q) {
    for (int l = 0; l < LEVELS; ++l) {
        char* s = n.source + l * LEVEL;
        const double k = 1.0 / (1 << l);
        auto put = [&](int o, P p) { in<float>(s, o) = float(p.x * k); in<float>(s, o + 4) = float(p.y * k); };
        for (int i = 0; i < 4; ++i) put(CORNER[i], q[i]);
        put(0x68, q[3] - q[0]);
        put(0x70, q[2] - q[1]);
    }
    for (int i = 0; i < 4; ++i) in<P>(n.frame, i * 16) = q[i];
}

// ---- which source each step of SAI2's own undo inside the transform belongs to ----
struct Step { void* step; P source[4]; } steps[64];
int next_step;
void pushed(void* list, void* step) {
    Now n;
    if (open(&n)) {
        Step* s = nullptr;
        for (Step& i : steps) if (i.step == step) s = &i;
        if (!s) s = &steps[next_step++ % 64];
        s->step = step;
        get_source(n, s->source);
    }
    call<void(void*, void*)>(at().push)(list, step);
}
int restored(void* step, void* frame) {
    Now n;
    if (open(&n) && n.frame == frame) for (Step& i : steps) if (i.step == step) set_source(n, i.source);
    return call<int(void*, void*)>(at().restore)(step, frame);
}

// ---- the drag ----
bool turning;
P source0[4], frame0[4], pivot0;
double angle0;
bool centred;
std::vector<P> outline;

std::vector<P> painted(const Now& n) {          // the corners of what is painted, in layer pixels
    const RECT r = in<RECT>(n.edit, 0x40);
    std::vector<P> all;
    RECT seen = {LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
    void* doc = view::doc();
    bool ok = doc != nullptr;
    for (void* row = doc ? in<void*>(doc, 0x1d0) : nullptr; row && ok; row = in<void*>(row, 0)) {
        // With a selection the piece cut out hangs on its layer as a layer of its own.
        void* piece = in<void*>(row, 0x20);
        void* l = in<void*>(row, 0x430) == n.edit ? row : piece && in<void*>(piece, 0x430) == n.edit ? piece : nullptr;
        if (!l || in<int>(l, 0x204) == 3) continue;
        tiles::Image t;
        if (!tiles::of(l, &t)) { ok = false; break; }
        alignas(16) uint16_t px[4096];
        for (int y = std::max(t.y0, int(r.top) >> 5); y < std::min(t.y1, (int(r.bottom) + 31) >> 5); ++y) {
            int first[32], last[32];
            for (int i = 0; i < 32; ++i) { first[i] = INT_MAX; last[i] = INT_MIN; }
            for (int x = std::max(t.x0, int(r.left) >> 5); x < std::min(t.x1, (int(r.right) + 31) >> 5); ++x) {
                if (!tiles::read(t, x, y, px, true)) continue;
                for (int i = 0; i < 1024; ++i) if (px[i * 4 + 3]) { first[i >> 5] = std::min(first[i >> 5], x * 32 + (i & 31)); last[i >> 5] = std::max(last[i >> 5], x * 32 + (i & 31) + 1); }
            }
            for (int i = 0; i < 32; ++i) {
                const int b = y * 32 + i, a0 = std::max(first[i], int(r.left)), a1 = std::min(last[i], int(r.right));
                if (b < r.top || b >= r.bottom || a0 >= a1) continue;
                for (int e = 0; e < 2; ++e) { all.push_back({double(a0), double(b + e)}); all.push_back({double(a1), double(b + e)}); }
                seen.left = std::min(seen.left, LONG(a0)); seen.right = std::max(seen.right, LONG(a1)); seen.top = std::min(seen.top, LONG(b)); seen.bottom = std::max(seen.bottom, LONG(b + 1));
            }
        }
    }
    if (ok && EqualRect(&seen, &r)) return hull(all);
    return {{double(r.left), double(r.top)}, {double(r.right), double(r.top)}, {double(r.right), double(r.bottom)}, {double(r.left), double(r.bottom)}};
}

P corner(const Now& n, int i) { return in<P>(n.shape, 0) + turned(in<P>(n.shape, 0x130 + i * 16), in<double>(n.shape, 0x10)); }

void begin(void* v) {
    Now n;
    turning = on->turn_frame && (engine::key_down(VK_OEM_3)) && open(&n) && plain(n);
    if (turning) in<int>(v, 0x698) = 2;         // as if the drag began outside the frame, wherever it did
    call<void(void*)>(at().begin)(v);
    if (!turning) return;
    get_source(n, source0);
    for (int i = 0; i < 4; ++i) frame0[i] = corner(n, i);
    pivot0 = in<P>(n.shape, 0);
    angle0 = in<double>(n.shape, 0x10);
    const P off = (frame0[0] + frame0[2]) * 0.5 - pivot0;
    centred = dot(off, off) < 0.01;
    outline = painted(n);
}
void move(void* v) {
    Now n;
    if (!turning || !open(&n)) return call<void(void*)>(at().move)(v);
    const P a = in<P>(v, 0x6b8) - pivot0, b = in<P>(v, 0x108) - pivot0;
    if (dot(a, a) < 1 || dot(b, b) < 1) return;
    double by = atan2(cross(a, b), dot(a, b));
    if (view::modifiers() & 1) { const double step = 3.14159265358979323846 / 12; by = round((angle0 + by) / step) * step - angle0; }
    P source[4], frame[4];
    for (int i = 0; i < 4; ++i) { source[i] = source0[i]; frame[i] = frame0[i]; }
    if (!turn(source, frame, outline, by)) return;
    const P pivot = centred ? (frame[0] + frame[2]) * 0.5 : pivot0;
    const double angle = angle0 + by;
    set_source(n, source);
    in<P>(n.shape, 0) = pivot;
    in<double>(n.shape, 0x10) = angle;
    for (int i = 0; i < 4; ++i) in<P>(n.shape, 0x130 + i * 16) = turned(frame[i] - pivot, -angle);
    call<void(void*)>(at().settle[0])(n.shape);
    call<void(void*)>(at().settle[1])(n.shape);
    call<void(void*, void*)>(at().settle[2])(n.shape + 0x320, n.shape);
    in<int>(n.frame, 0x5c) = -1;                // SAI2 takes it for a changed setting and draws again
    call<int(void*, void*, void*, char)>(at().redraw)(sai::at<void*>(at().queue), v, n.tool, 0);
}
}  // namespace

void start(const ToolSettings* settings) {
    on = settings;
    const sai::Box& b = at();
    if (patch::redirect(&b.push_site, 1, b.push, &pushed) && patch::redirect(&b.restore_site, 1, b.restore, &restored) && patch::slot(b.begin_slot, b.begin, &begin)) patch::slot(b.move_slot, b.move, &move);
}
}  // namespace box
