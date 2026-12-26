#include "live.h"
#include "solo.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "bridge.h"
#include "core/area.h"
#include "core/tag.h"
#include "edits.h"
#include "filters.h"
#include "patch.h"
#include "sai.h"

namespace live {
namespace {
using namespace filters;
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
const sai::Live& at() { return sai::host->live; }
void* doc_now() { return sai::at<void*>(sai::host->filters.doc); }
typedef void Mix(void* pile, void* layer, void* where);

struct Slot { void *layer, *doc; const Filter* filter; Work work; Mix* own; uint64_t name; };
constexpr int MOST = 128;
std::atomic<const Slot*> slots[MOST];           // SAI2's threads read them while they put the picture together
struct Old { const Slot* slot; ULONGLONG when; };
std::vector<Old> old;
std::atomic<int> margin{0};                     // how far a stroke reaches: that much more must be drawn again
bool ready_;                                    // everything is in place
void* shown;                                    // the layer whose dialog is open
bool changing;                                  // its settings are those of the dialog, not of its name

const Slot* find_slot(void* layer) {
    for (auto& s : slots) { const Slot* q = s.load(std::memory_order_acquire); if (q && q->layer == layer) return q; }
    return nullptr;
}
void put(int i, const Slot* s) {
    const Slot* before = slots[i].exchange(s, std::memory_order_acq_rel);
    const ULONGLONG t = GetTickCount64();
    if (before) old.push_back({before, t});
    while (!old.empty() && t - old.front().when > 20000) { delete old.front().slot; old.erase(old.begin()); }
}

// ---- how strongly, for each pixel: the layer's opacity and its mask
struct Strength { uint32_t all; const uint16_t* each; uint32_t of(int i) const { return each ? all * std::min<uint32_t>(each[i], 0x4000) >> 14 : all; } };
bool strength_of(void* layer, void* where, Strength* s) {
    *s = {std::min<uint32_t>(in<uint16_t>(layer, 0x40), 0x4000), nullptr};
    void* mask = in<void*>(layer, 0x28);
    if (mask && in<int>(mask, 0x23c)) {
        uint64_t got = 0;
        const int kind = in<int (*)(void*, void*, void*, uint64_t*)>(mask, 0xd0)(in<void*>(where, 0x40), mask, where, &got);
        if (!kind) return false;
        if (kind & 1) s->each = reinterpret_cast<const uint16_t*>(got); else s->all = s->all * std::min<uint32_t>(uint32_t(got), 0x4000) >> 14;
    }
    return s->all != 0;
}

void adjust(const Slot& s, void* pile, void* layer, void* where) {
    Strength k;
    if (s.work.same || !strength_of(layer, where, &k)) return;
    if (!in<uint8_t>(pile, 0x11)) {         // only paper so far
        if (!(in<uint8_t>(pile, 0x10) & 1) && !in<uint16_t>(pile, 6)) return;
        call<void(void*, void*)>(at().open_pile)(layer, pile);
    }
    auto* px = in<uint16_t*>(pile, 8);
    alignas(16) uint16_t to[4096];
    run(*s.filter, s.work, 1024, to, px);
    for (int i = 0; i < 1024; ++i) { const int q = int(k.of(i)); for (int c = 0; c < 3; ++c) { uint16_t& v = px[i * 4 + c]; v = uint16_t(v + ((int(to[i * 4 + c]) - v) * q >> 14)); } }
}

// ---- a line around the layer (or the group) right below this one
void* below(void* layer) {      // looked up anew each time: layers come and go
    const int depth = in<uint8_t>(layer, 0x209);
    for (void* l = in<void*>(layer, 0); l; l = in<void*>(l, 0)) {
        if (in<uint8_t>(l, 0x209) < depth) return nullptr;
        const int kind = in<int>(l, 0x204);
        if (in<uint8_t>(l, 0x209) == depth && (kind == 3 || kind == 4) && !find_slot(l)) return in<int>(l, 0x224) == 0 ? l : nullptr;
    }
    return nullptr;
}
// The tiles around one, only how solid they are. Shares tiles that are wholly one thing.
bool gather(void* layer, int level, int tx, int ty, int reach, Level& v) {
    v.x0 = tx - reach; v.x1 = tx + reach + 1; v.y0 = ty - reach; v.y1 = ty + reach + 1;
    v.flat.assign(size_t((v.x1 - v.x0) * (v.y1 - v.y0)), 0);
    v.tile.assign(v.flat.size(), nullptr);
    v.own.resize(v.flat.size());
    bool any = false;
    auto add = [&](void* l) {
        void* image = in<int>(l, 0x204) == 4 && in<uint8_t>(l, 0x208) <= 1 ? in<void*>(l, 0xf0 + 8 * level) : nullptr;
        if (!image) return;
        const auto unpack = in<uint8_t>(l, 0x208) == 1 ? reinterpret_cast<void (*)(void*, const void*, int)>(in<uintptr_t>(in<void*>(l, 0x18), 0x338)) : nullptr;
        auto** states = in<const uint8_t**>(image, 0);
        auto** cells = in<const uint64_t**>(image, 8);
        const int x0 = std::max(v.x0, in<int>(image, 0x20)), y0 = std::max(v.y0, in<int>(image, 0x24)), x1 = std::min(v.x1, in<int>(image, 0x28)), y1 = std::min(v.y1, in<int>(image, 0x2c));
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            const int state = states[y][x] & 3;
            if (!state) continue;
            const size_t me = size_t((y - v.y0) * (v.x1 - v.x0) + x - v.x0);
            alignas(16) uint16_t t[4096];
            alignas(16) uint64_t flat[2] = {cells[y][x], 0}, one[2] = {};
            const uint16_t* from = nullptr;
            if (state & 1) { from = reinterpret_cast<const uint16_t*>(cells[y][x]); if (!from) continue; if (unpack) { unpack(t, from, 1024); from = t; } }
            else { if (unpack) unpack(one, flat, 1); else one[0] = flat[0]; if (!(one[0] >> 48)) continue; }
            if (!v.own[me]) { v.own[me].reset(new uint16_t[4096]()); v.tile[me] = v.own[me].get(); }
            uint16_t* to = v.own[me].get();
            for (int i = 0; i < 1024; ++i) { const uint32_t a = std::min<uint32_t>(from ? from[i * 4 + 3] : uint32_t(one[0] >> 48), 0x4000), b = to[i * 4 + 3]; to[i * 4 + 3] = uint16_t(a + b - (a * b >> 14)); }
            any = true;
        }
    };
    if (in<int>(layer, 0x204) == 4) add(layer);
    else {
        const int depth = in<uint8_t>(layer, 0x209);
        for (void* l = in<void*>(layer, 0); l && in<uint8_t>(l, 0x209) > depth; l = in<void*>(l, 0)) if (in<uint8_t>(l, 0x210) && !in<int>(l, 0x224)) add(l);
    }
    return any;
}
void line_around(const Slot& s, void* pile, void* layer, void* where) {
    void* target = below(layer);
    Strength k;
    const int level = in<int>(where, 4), tx = in<int>(where, 8), ty = in<int>(where, 0xc);
    if (!target || !in<uint8_t>(target, 0x210) || level > 5 || !strength_of(layer, where, &k)) return;
    Source around;
    Level& v = around.level[level];
    const int side = 1 << level;
    if (!gather(target, level, tx, ty, (s.work.v[0] / side + 2 + TILE - 1) / TILE, v)) return;
    void* doc = s.doc;
    v.left = in<int>(doc, 0x20) >> level; v.top = in<int>(doc, 0x24) >> level; v.right = (in<int>(doc, 0x28) + side - 1) >> level; v.bottom = (in<int>(doc, 0x2c) + side - 1) >> level;
    around.width = in<int>(doc, 0x28) - in<int>(doc, 0x20); around.height = in<int>(doc, 0x2c) - in<int>(doc, 0x24);
    // White on nothing: what comes out is how much of the line covers each pixel.
    alignas(16) uint16_t r[4096], own[4096];
    static thread_local Work white;
    memcpy(white.v, s.work.v, sizeof white.v);
    white.v[SLIDERS] = 0xffffff;
    white.same = false;
    run_area(*s.filter, white, around, level, tx * TILE, ty * TILE, r);
    if (!in<uint8_t>(pile, 0x11)) call<void(void*, void*)>(at().open_pile)(layer, pile);      // nothing here yet: begin with what lies underneath
    auto* px = in<uint16_t*>(pile, 8);
    // Where the layer's own colour is known, soft edges come out exactly.
    const uint16_t* L = nullptr;
    void* image = in<void*>(layer, 0) == target && in<int>(target, 0x204) == 4 && in<uint8_t>(target, 0x208) == 0 && in<uintptr_t>(target, 0x70) == in<uintptr_t>(layer, 0x70) && in<uint16_t>(target, 0x40) == 0x4000 && !in<void*>(target, 0x28) ? in<void*>(target, 0xf0 + 8 * level) : nullptr;
    if (image && tx >= in<int>(image, 0x20) && tx < in<int>(image, 0x28) && ty >= in<int>(image, 0x24) && ty < in<int>(image, 0x2c) && (in<const uint8_t**>(image, 0)[ty][tx] & 1)) { memcpy(own, reinterpret_cast<const void*>(in<const uint64_t**>(image, 8)[ty][tx]), 8192); L = own; }
    const uint32_t c = uint32_t(s.work.v[SLIDERS]);
    const float color[4] = {float(c & 255) / 255 * 16384, float(c >> 8 & 255) / 255 * 16384, float(c >> 16 & 255) / 255 * 16384, 16384};
    const uint16_t* a = v.own[v.own.size() / 2].get();
    for (int i = 0; i < 1024; ++i) {
        if (r[i * 4] < 8) continue;         // rounding
        const float solid = a ? float(a[i * 4 + 3]) / 16384 : 0, all = float(r[i * 4]) / 16384, out = std::min(all, std::max(0.f, float(r[i * 4 + 3]) / 16384 - solid)), inside = std::max(0.f, all - out), q = float(k.of(i)) / 16384;
        for (int n = 0; n < 4; ++n) {
            const float was = px[i * 4 + n];
            float to;
            if (L) {
                const float mine = L[i * 4 + n];
                to = was + (color[n] * solid - mine) * (solid > 0 ? inside / solid : 0);
                to += -std::max(0.f, was - mine) * (solid < 1 ? out / (1 - solid) : 0) + color[n] * out;
            } else to = was + (color[n] - was) * all;
            px[i * 4 + n] = uint16_t(std::min(16384.f, std::max(0.f, was + (to - was) * q)) + 0.5f);
        }
    }
}

void mix(void* pile, void* layer, void* where) {
    const Slot* s = find_slot(layer);
    if (!s) return;
    if (s->filter->color) adjust(*s, pile, layer, where); else line_around(*s, pile, layer, where);
    s->own(pile, layer, where);         // what was painted on this layer by mistake still shows
}

// ---- SAI2 decides how each layer is mixed in: keep our place
void set_mix(void* layer, Mix* plain, Mix* masked) {
    call<void(void*, Mix*, Mix*)>(at().set_mix)(layer, plain, masked);
    for (int i = 0; i < MOST; ++i) {
        const Slot* s = slots[i];
        if (!s || s->layer != layer) continue;
        if (in<Mix*>(layer, 0x78) != s->own) { auto* n = new Slot(*s); n->own = in<Mix*>(layer, 0x78); put(i, n); }
        in<Mix*>(layer, 0x78) = &mix;
        return;
    }
}
struct Touch { void* doc; RECT part; };
std::vector<Touch> touched;     // per open canvas, since changed_part was last called for it
std::mutex touched_lock;        // SAI2's worker thread marks too
void note(void* doc, const RECT* r) {
    RECT all = in<RECT>(doc, 0x20), part = r ? *r : all;
    if (!IntersectRect(&part, &part, &all)) return;
    std::lock_guard<std::mutex> hold(touched_lock);
    for (Touch& t : touched) if (t.doc == doc) { UnionRect(&t.part, &t.part, &part); return; }
    touched.push_back({doc, part});
}

void stale(void* doc, const RECT* r, int level, int bits) {
    RECT more;
    if (const int m = margin) if (r) { more = {r->left - m, r->top - m, r->right + m, r->bottom + m}; r = &more; }
    call<void(void*, const RECT*, int, int)>(sai::host->filters.stale)(doc, r, level, bits);
    if (!level) note(doc, r);
}
// The brush marks its own tiles, then hands over the part that changed: a line reaches further.
void spread(void* doc, RECT* r) {
    const auto place = reinterpret_cast<char*>(r) - static_cast<char*>(doc);
    const int m = margin;
    if (m && (place < 0 || place > 0x2000 || place == 0x3e8)) {        // never the canvas's own size
        const RECT all = in<RECT>(doc, 0x20);
        const RECT more = {std::max(all.left, r->left - m), std::max(all.top, r->top - m), std::min(all.right, r->right + m), std::min(all.bottom, r->bottom + m)};
        if (more.left < more.right && more.top < more.bottom && r->left < r->right && r->top < r->bottom) {
            *r = more;
            call<void(void*, const RECT*, int, int)>(sai::host->filters.stale)(doc, r, 0, 0xe0);
        }
    }
    if (place < 0 || place > 0x2000 || place == 0x3e8) note(doc, r);
    call<void(void*, RECT*)>(at().spread)(doc, r);
}
void draw_all(void* doc) {
    const RECT all = {in<int>(doc, 0x20), in<int>(doc, 0x24), in<int>(doc, 0x28), in<int>(doc, 0x2c)};
    call<void(void*, const RECT*, int, int)>(sai::host->filters.stale)(doc, &all, 0, 0xe0);
}

void draw_now(void* doc) {       // marking is not enough while SAI2 is at rest: go through its own round
    call<int(void (*)(void*), void*, void*)>(sai::host->edits.run)([](void* task) { for (int i : {2, 4}) call<void(void*)>(sai::host->edits.finish[i])(in<void*>(task, 0x60)); }, doc, nullptr);
}

uint64_t hash(const wchar_t* s) { uint64_t h = 1469598103934665603ull; for (; *s; ++s) h = (h ^ uint16_t(*s)) * 1099511628211ull; return h; }
void measure() { int m = 0; for (auto& a : slots) if (const Slot* s = a) if (!s->filter->color) m = std::max(m, s->work.v[0] + 2); margin = m; }
bool set(void* doc, void* layer, const Filter* f, const int* v, uint64_t name) {     // false: no room
    int at_ = -1;
    for (int i = MOST; i--;) { const Slot* s = slots[i]; if (s && s->layer == layer) { at_ = i; break; } if (!s) at_ = i; }
    if (at_ < 0) return false;
    const Slot* before = slots[at_];
    auto* n = new Slot;
    n->layer = layer; n->doc = doc; n->filter = f; n->name = name;
    n->own = before && in<Mix*>(layer, 0x78) == &mix ? before->own : in<Mix*>(layer, 0x78);
    memcpy(n->work.v, v, sizeof n->work.v);
    prepare(*f, n->work);
    put(at_, n);
    in<Mix*>(layer, 0x78) = &mix;
    return true;
}

// ---- which layers of the open canvas are live; names change by hand, by undo and by opening files
bool inside;            // SAI2 answers timers while it works
bool is_open(void* doc) { for (void* d = sai::at<void*>(sai::host->live.canvases); d; d = in<void*>(d, 0)) if (d == doc) return true; return false; }
void forget_closed() {          // their memory may become another canvas
    for (int i = 0; i < MOST; ++i) if (const Slot* s = slots[i]) if (!is_open(s->doc)) put(i, nullptr);
    std::lock_guard<std::mutex> hold(touched_lock);
    touched.erase(std::remove_if(touched.begin(), touched.end(), [](const Touch& t) { return !is_open(t.doc); }), touched.end());
}
void look() {
    void* doc = doc_now();
    if (inside || solo::now() || !edits::ready()) return;
    struct Hold { Hold() { inside = true; } ~Hold() { inside = false; } } hold;
    forget_closed();
    bool again = false;
    if (shown) { shown = nullptr; changing = false; again = true; }      // its dialog is gone
    bool changed = again, seen[MOST] = {};
    for (void* l = in<void*>(doc, 0x1d0); l; l = in<void*>(l, 0)) {
        const wchar_t* name = in<const wchar_t*>(l, 0x278);
        int i = 0;
        for (; i < MOST; ++i) if (const Slot* s = slots[i]) if (s->layer == l) break;
        if (i < MOST && changing && l == shown) { seen[i] = true; continue; }
        if (!name || in<int>(l, 0x204) != 4 || !wcschr(name, L'\x27e8')) continue;
        const uint64_t h = hash(name);
        if (i < MOST && slots[i].load()->name == h && in<Mix*>(l, 0x78) == &mix) { seen[i] = true; continue; }
        const Filter* f;
        int v[ALL];
        if (!tag::read(name, &f, v) || !set(doc, l, f, v, h)) continue;
        for (i = 0; i < MOST; ++i) if (const Slot* s = slots[i]) if (s->layer == l) seen[i] = true;
        changed = true;
    }
    for (int i = 0; i < MOST; ++i) if (const Slot* s = slots[i]) if (s->doc == doc && !seen[i]) {
        for (void* l = in<void*>(doc, 0x1d0); l; l = in<void*>(l, 0)) if (l == s->layer && in<Mix*>(l, 0x78) == &mix) in<Mix*>(l, 0x78) = s->own;
        put(i, nullptr);
        changed = true;
    }
    // Its opacity, mode and place matter too, and SAI2 draws only where a layer has paint of its own.
    static uint64_t before;
    uint64_t now = uint64_t(reinterpret_cast<uintptr_t>(doc));
    for (void* l = in<void*>(doc, 0x1d0); l; l = in<void*>(l, 0)) if (find_slot(l)) {
        void *mask = in<void*>(l, 0x28), *next = in<void*>(l, 0);
        for (uint64_t v : {uint64_t(in<uint32_t>(l, 0x200)), uint64_t(in<uint16_t>(l, 0x40)), uint64_t(in<uint8_t>(l, 0x210)), uint64_t(in<uint32_t>(l, 0x224)), uint64_t(mask ? in<uint32_t>(mask, 0x23c) + 1 : 0), uint64_t(next ? in<uint32_t>(next, 0x200) : 0)}) now = (now ^ v) * 1099511628211ull;
    }
    changed |= now != before;
    before = now;
    if (changed) { measure(); draw_now(doc); }
}
UINT_PTR timer;
void CALLBACK tick(HWND, UINT, UINT_PTR, DWORD) { look(); }

struct Rename { int id, a = 0, what = 1; char none[0x5e] = {}; wchar_t name[256] = {}; };
static_assert(offsetof(Rename, name) == 0x6a, "layout");

std::wstring fresh;
bool joins;
void* made;
void make(void* task) {         // SAI2's worker thread
    const sai::Edits& e = sai::host->edits;
    void* doc = in<void*>(task, 0x60);
    call<void(void*)>(e.settle)(doc);
    call<void(void*, int, bool)>(e.step)(doc, 0x1a, true);
    call<void(void*, const wchar_t*)>(e.step_name)(doc, L"新建可再编辑图层");
    RECT area = in<RECT>(doc, 0x20);
    void* now = in<void*>(doc, 0x230);
    // Right above the chosen layer; a colour change joins its clipping group, a line does not.
    if (void* layer = now ? call<void*(void*, void*, void*, RECT*, int, int)>(at().add_above)(doc, now, now, &area, 4, joins ? 1 : 0) : nullptr) {
        call<void(void*, void*, int, int)>(at().note_name)(doc, layer, 1, 0x18);        // for undo: before and after
        call<int(void*, const wchar_t*, int)>(at().set_name)(layer, fresh.c_str(), 0);
        call<void(void*, void*, int, int)>(at().note_name)(doc, layer, 1, 0x19);
        call<void(void*, void*)>(e.make_current)(doc, layer);
        made = layer;
    }
    for (uintptr_t f : e.finish) call<void(void*)>(f)(doc);
}
void* chosen(const Filter** f, int* v) {
    void* doc = doc_now();
    void* l = doc ? in<void*>(doc, 0x230) : nullptr;
    return l && in<int>(l, 0x204) == 4 && tag::read(in<const wchar_t*>(l, 0x278), f, v) ? l : nullptr;
}
void rename(void* layer, const Filter& f, const int* v) {
    Rename r;
    r.id = in<int>(layer, 0x200);
    const std::wstring n = tag::write(tag::title(in<const wchar_t*>(layer, 0x278)), f, v);
    if (n == in<const wchar_t*>(layer, 0x278)) return;
    wcsncpy(r.name, n.c_str(), 255);
    call<int(void (*)(void*), void*, void*)>(sai::host->edits.run)(call<void(void*)>(at().rename), doc_now(), &r);
}
}  // namespace

void redraw() { if (void* doc = doc_now()) { draw_all(doc); draw_now(doc); } }
bool is_live() { const Filter* f; int v[ALL]; return ready_ && chosen(&f, v); }

bool add(int filter_, const int* values) {
    if (!ready_ || !edits::ready() || !tag::can(filter(filter_))) return false;
    const Filter& f = filter(filter_);
    int v[ALL] = {};
    for (int i = 0; i < f.count; ++i) v[i] = f.slider[i].start;
    for (int i = 0; i < 2; ++i) v[SLIDERS + i] = int(sai::at<uint32_t>(sai::host->draw_color + 4 * i) & 0xffffff);
    for (int c = 0; c < CHANNELS; ++c) curve_reset(v + VALUES + c * (1 + KNOTS));
    if (values) memcpy(v, values, sizeof v);
    std::wstring name = f.menu;
    fresh = tag::write(name.substr(0, name.find_first_of(L"（ ")), f, v);
    made = nullptr;
    joins = f.color != nullptr;
    call<int(void (*)(void*), void*, void*)>(sai::host->edits.run)(make, doc_now(), nullptr);
    look();
    return made && (values || edit());
}

bool now(int* filter_, int* v) {
    const Filter* f;
    if (!ready_ || !chosen(&f, v)) return false;
    *filter_ = find(f->id);
    return true;
}
bool set(int filter_, const int* v) {
    int had, old_[ALL];
    if (!edits::ready() || !now(&had, old_) || had != filter_) return false;
    rename(in<void*>(doc_now(), 0x230), filter(filter_), v);
    look();
    return true;
}

bool edit() {
    const Filter* f;
    int v[ALL];
    void* l = ready_ && edits::ready() ? chosen(&f, v) : nullptr;
    if (!l) return false;
    shown = l;
    changing = true;
    inside = true;
    const bool good = filter_host::open_live(int(find(f->id)), v) == filter_host::OPENED;
    inside = false;
    if (!good) { shown = nullptr; changing = false; }
    return good;
}
void preview(const Filter& f, const int* v) {
    void* doc = doc_now();
    const Slot* s = shown ? find_slot(shown) : nullptr;
    if (!doc || !s) return;
    changing = true;
    if (v) set(doc, shown, &f, v, 0);
    else { auto* n = new Slot(*s); n->work.same = true; n->work.v[0] = 0; n->name = 0; for (int i = 0; i < MOST; ++i) if (slots[i] == s) { put(i, n); break; } }
    measure();
    draw_all(doc);
}
void keep(const Filter& f, const int* v) {
    std::vector<int> values(v, v + ALL);
    void* layer = shown;
    const Filter* which = &f;
    bridge::post([=] { if (edits::ready()) for (void* l = in<void*>(doc_now(), 0x1d0); l; l = in<void*>(l, 0)) if (l == layer) { rename(l, *which, values.data()); break; } look(); });
}

void recolor() {
    const Filter* f;
    int v[ALL];
    void* l = ready_ && edits::ready() ? chosen(&f, v) : nullptr;
    if (!l) return;
    for (int i = 0; i < 2; ++i) v[SLIDERS + i] = int(sai::at<uint32_t>(sai::host->draw_color + 4 * i) & 0xffffff);
    rename(l, *f, v);
    look();
}

bool changed_part(void* doc, RECT* r) {
    if (!ready_) { *r = in<RECT>(doc, 0x20); return true; }
    std::lock_guard<std::mutex> hold(touched_lock);
    for (Touch& t : touched) if (t.doc == doc) { *r = t.part; t.part = {}; return !IsRectEmpty(r); }
    return false;
}

void start() {
    bridge::run([] {
        ready_ = patch::redirect(at().mix_sites, 9, at().set_mix, &set_mix) && patch::redirect(at().stale_sites, 9, sai::host->filters.stale, &stale) && patch::redirect(at().spread_sites, 10, at().spread, &spread);
        if (ready_) timer = SetTimer(nullptr, 0, 120, tick);
    });
}
void stop() {
    if (timer) KillTimer(nullptr, timer);
    timer = 0;
    for (int i = 0; i < MOST; ++i) if (const Slot* s = slots[i]) { if (is_open(s->doc)) for (void* l = in<void*>(s->doc, 0x1d0); l; l = in<void*>(l, 0)) if (l == s->layer && in<Mix*>(l, 0x78) == &mix) in<Mix*>(l, 0x78) = s->own; put(i, nullptr); }
    if (ready_ && edits::ready()) draw_now(doc_now());
    ready_ = false;
}
}  // namespace live
