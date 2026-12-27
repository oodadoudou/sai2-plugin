#include "filters.h"
#include <stddef.h>
#include <string.h>
#include <algorithm>
#include <memory>
#include <vector>
#include "core/area.h"
#include "curve.h"
#include "live.h"
#include "sai.h"
#include "warp.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace filter_host {
namespace {

using namespace filters;

struct Answer;
// What SAI2 wants to know about a filter; it copies this to the start of its own object.
struct Desc {
    void (*destroy)(void*);
    void (*settings)(void*, void* out);                             // the sliders as `size` bytes
    void (*build)(void*, HWND dialog, void* box, void*);            // fills the dialog
    bool (*begin)(void*, void* doc, void* layers, const void* settings);
    void (*end)(void*);
    bool (*preview)(void*, bool on, const void* settings, RECT* area);
    bool (*commit)(void*, const void* settings, RECT* area);
    bool (*tiles)(void*, void*, int, int, uint16_t*, void*, Answer*);    // kind 2: one tile after another
    void* unused[2];
    void (*pixels)(void*, int count, uint16_t* dst, const uint16_t* src);
    void *mask[2], *saved;
    int progress, title;                                            // text ids
    int kind;                                                       // 3: pixel by pixel, any number of layers
    uint32_t layers, formats;                                       // bits: layer kinds, pixel formats
    int size;
    uint8_t flags[3];
    char name[33];
};
static_assert(offsetof(Desc, pixels) == 0x50 && offsetof(Desc, title) == 0x74 && offsetof(Desc, size) == 0x84 && offsetof(Desc, name) == 0x8b && sizeof(Desc) == 0xb0, "layout");

struct Taken { char* layer; Source source, cut; };      // a layer as it was when the filter opened; cut: only the selection
struct Params {
    Work work;
    int value[ALL];
    HWND slider[SLIDERS];
    const Filter* filter;
    void* object;
    std::vector<std::unique_ptr<Taken>> taken;
};
constexpr int ONE_LAYER = 1, MANY_LAYERS = 3;
constexpr int FILTERS = 48, MOST = 2 * FILTERS, STEP = 32;       // the second half: the same filters for live layers
// Empty rows of SAI2's dialog, below the sliders, make room for the curve graph and the liquify buttons.
bool brushed(const Filter& f) { return f.panel == Filter::LIQUIFY || f.panel == Filter::RUB; }       // worked with a brush: warp::field()
int rows_of(const Filter& f) { return f.count + (f.panel == Filter::CURVE ? 10 : f.panel == Filter::LIQUIFY ? 6 : f.panel == Filter::LINES || f.panel == Filter::BUBBLE || f.panel == Filter::RUB ? 5 : 0); }
Params params[MOST];
const int* starts;               // settings the next dialog begins with, or null

// SAI2's own structures, as far as they are needed.
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

// Text ids 0x1xxxx are free in SAI2: a table of our own, its own texts stay as they are.
struct Text { uint64_t none; const wchar_t* text; uint64_t rest[4]; };
Text texts[1 + MOST * STEP];
int id_of(int filter, int n) { return 0x10001 + filter * STEP + n; }    // 0 title, 1 + 2i label, 2 + 2i slider

template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
const sai::Filters& at() { return sai::host->filters; }

void put_texts(void* skin, void* table) {
    if (!skin) return;
    void*& slot = *reinterpret_cast<void**>(static_cast<char*>(skin) + 0x98);
    if (!slot || slot == texts) slot = table;
}
void* skin_of(HWND h) {
    auto* info = static_cast<char*>(GetPropW(h, L"SYSTEMAX-WININFO"));
    return info ? *reinterpret_cast<void**>(info + 0x30) : nullptr;
}
BOOL CALLBACK put_window(HWND h, LPARAM table) { put_texts(skin_of(h), reinterpret_cast<void*>(table)); return TRUE; }
void put_all(void* table) {
    void*& global = sai::at<void*>(at().texts);
    if (!global || global == texts) global = table;
    put_texts(sai::at<void*>(at().skin), table);
    EnumThreadWindows(GetCurrentThreadId(), put_window, LPARAM(table));
}

LRESULT slid(void*, int id, unsigned what, void*, void* control, void*, void* dialog) {
    auto* p = static_cast<Params*>(call<void*(void*)>(at().owner)(dialog));
    if (!p || !control || what < 0x544 || what > 0x546) return 0;
    const int n = (id - 0x10001) % STEP / 2 - 1;
    if (n < 0 || n >= p->filter->count) return 0;     // the rows under the curve graph too
    p->value[n] = *reinterpret_cast<int*>(static_cast<char*>(control) + 0xc8);
    if (!brushed(*p->filter)) call<void()>(at().changed[what - 0x544])();      // there the sliders are the next stroke's
    return 0;
}

void build(void* self, HWND dialog, void* box, void*) {
    auto* p = static_cast<Params*>(self);
    const int me = int(p - params);
    put_texts(skin_of(dialog), texts);
    // The same steps as SAI2's own hue and saturation dialog.
    void* rows = call<void*(void*, int, int, int)>(at().rows)(box, 0, 0, 0);
    void* grid = call<void*(void*, int, int)>(at().grid)(rows, 2, 3);
    call<void(void*, int, int)>(at().column)(grid, 1, 0x200);
    call<void(void*, int, int)>(at().column)(grid, 2, 0);
    static const Slider empty = {L"", 0, 0, 1};
    for (int i = 0; i < rows_of(*p->filter); ++i) {
        const Slider& s = i < p->filter->count ? p->filter->slider[i] : empty;
        if (i) call<void(void*, int, int)>(at().gap)(rows, 0, 1);
        void* row = call<void*(void*, void*, int, int)>(at().row)(rows, grid, 0, 0);
        call<void*(void*, int, int, int)>(at().label)(row, 1, 0, id_of(me, 1 + 2 * i));
        call<void*(void*, int, int, int, decltype(&slid), int, int, int, int, void*, int, int, int)>(at().slider)(row, 2, 0, id_of(me, 2 + 2 * i), slid, 0, 0, 0x169, 0, nullptr, s.min, s.min < 0 ? 0 : s.min, s.max);     // counted from 0, or from the left end
    }
    if (starts) memcpy(p->value, starts, sizeof p->value);
    else if (p->filter->panel == Filter::CURVE) for (int c = 0; c < CHANNELS; ++c) curve_reset(p->value + VALUES + c * (1 + KNOTS));
    for (int i = 0; i < p->filter->count; ++i) {
        p->slider[i] = GetDlgItem(dialog, id_of(me, 2 + 2 * i));
        if (!starts) p->value[i] = p->filter->slider[i].start;
        call<void(HWND, int, bool)>(at().set_slider)(p->slider[i], p->value[i], false);
    }
}

void take(void* self, const void* settings) {
    auto* p = static_cast<Params*>(self);
    memcpy(p->work.v, settings, sizeof p->work.v);
    prepare(*p->filter, p->work);
}
void settings(void* self, void* out) { memcpy(out, static_cast<Params*>(self)->value, sizeof Params::value); }
void pixels(void* self, int count, uint16_t* dst, const uint16_t* src) {
    const auto* p = static_cast<const Params*>(self);
    run(*p->filter, p->work, count, dst, src);
}

// ---- filters that look around: SAI2 asks for one tile after another, the answer comes from a copy of the layer
struct Answer {
    const uint16_t* before;
    uint16_t* pixels;           // what the tile becomes
    uint64_t strength;          // 0x4000: all of it
    uint8_t was, kind, even;    // kind 1: 1024 pixels; even 2: one strength for all of them
};
bool no_tile(void*, void*, int, int, uint16_t* room, void*, Answer* a) {     // live layers stay empty themselves
    memset(room, 0, 8192);
    a->pixels = room; a->strength = 0x4000; a->kind = 1; a->even = 2;
    return false;
}
bool tile(void* self, void* layer, int tx, int ty, uint16_t* room, void* view, Answer* a) {
    auto* p = static_cast<Params*>(self);
    const int level = in<int>(view, 4);
    a->pixels = room;
    a->strength = 0x4000;
    a->kind = 1;
    a->even = 2;
    const Taken* from = nullptr;
    for (const auto& t : p->taken) if (t->layer == layer) from = t.get();
    static const Work& still = *[] { auto* w = new Work(); w->same = true; return w; }();
    if (from && p->filter->panel == Filter::RUB && in<uint32_t>(layer, 0x2a8) & 0x11) run_area(*p->filter, still, from->source, level, tx * TILE, ty * TILE, room);      // nothing can be taken away here
    else if (from) run_area(*p->filter, p->work, from->source, level, tx * TILE, ty * TILE, room);
    else memset(room, 0, 8192);
    if (in<uint8_t>(layer, 0x208) == 1) {       // this layer keeps its pixels in the other format
        alignas(16) uint16_t t[4096];
        memcpy(t, room, sizeof t);
        reinterpret_cast<void (*)(void*, const void*, int)>(in<uintptr_t>(in<void*>(layer, 0x18), 0x340))(room, t, 1024);
    }
    return (in<uint32_t>(layer, 0x2a8) & 0x11) != 0;        // alpha is locked
}

template <class F> void each_layer(void* list, F f) {
    const int n = in<int>(list, 0x30);
    for (int i = 0; i < n; ++i) {
        void** page = i >> 9 == in<int>(list, 0x34) ? in<void**>(list, 0x38) : call<void**(void*, int)>(at().page)(list, i >> 9);
        if (!page) return;
        if (void* layer = page[i & 511]) f(static_cast<char*>(layer));
    }
}

RECT canvas_of(void* doc) { return {in<int>(doc, 0x20), in<int>(doc, 0x24), in<int>(doc, 0x28), in<int>(doc, 0x2c)}; }

bool copy_layer(char* layer, const RECT& canvas, Source& s) {
    void* image = in<void*>(layer, 0xf0);
    if (!image) return false;
    const auto unpack = in<uint8_t>(layer, 0x208) == 1 ? reinterpret_cast<void (*)(void*, const void*, int)>(in<uintptr_t>(in<void*>(layer, 0x18), 0x338)) : nullptr;
    auto** states = in<const uint8_t**>(image, 0);
    auto** cells = in<const uint64_t**>(image, 8);
    s.width = canvas.right - canvas.left;
    s.height = canvas.bottom - canvas.top;
    Level& v = s.level[0];
    v.x0 = in<int>(image, 0x20); v.y0 = in<int>(image, 0x24); v.x1 = in<int>(image, 0x28); v.y1 = in<int>(image, 0x2c);
    v.left = canvas.left; v.top = canvas.top; v.right = canvas.right; v.bottom = canvas.bottom;
    for (int y = v.y0; y < v.y1; ++y) for (int x = v.x0; x < v.x1; ++x) {
        const uint8_t state = states[y][x];
        alignas(16) uint64_t flat[2] = {};
        const uint16_t* px = nullptr;
        if (state & 1) {
            std::unique_ptr<uint16_t[]> t(new uint16_t[4096]);
            const void* from = reinterpret_cast<const void*>(cells[y][x]);
            if (unpack) { alignas(16) uint16_t room[4096]; unpack(room, from, 1024); memcpy(t.get(), room, sizeof room); } else memcpy(t.get(), from, 8192);
            px = t.get();
            v.own.push_back(std::move(t));
        } else if (state & 2) {
            flat[0] = cells[y][x];
            if (unpack) { alignas(16) uint64_t room[2] = {}; unpack(room, flat, 1); flat[0] = room[0]; }
        }
        v.tile.push_back(px);
        v.flat.push_back(flat[0]);
    }
    for (int l = 1; l < Source::LEVELS; ++l) s.smaller(l);
    return true;
}

bool on_empty_layer() {
    void* doc = sai::at<void*>(at().doc);
    void* layer = in<void*>(doc, 0x230);
    if (!layer || in<int>(doc, 0x288) > 1 || in<int>(layer, 0x204) != 4) return false;
    void* image = in<void*>(layer, 0xf0);
    if (!image) return false;
    auto** states = in<const uint8_t**>(image, 0);
    for (int y = in<int>(image, 0x24); y < in<int>(image, 0x2c); ++y) for (int x = in<int>(image, 0x20); x < in<int>(image, 0x28); ++x) if (states[y][x] & 3) return false;
    return true;
}

void put_in(Params* p) { for (auto& t : p->taken) if (in<int>(t->layer, 0x49c)) in<int>(t->layer, 0x49c) = 1; }    // 1: empty tiles are asked for too

// The layer without what lies outside the selection.
void cut_out(void* doc, Taken& t) {
    void* image = in<void*>(in<void*>(doc, 0x2e0), 0xf0);
    if (!image) return;
    const RECT m = {in<int>(image, 0x20), in<int>(image, 0x24), in<int>(image, 0x28), in<int>(image, 0x2c)};
    auto** states = in<const uint8_t**>(image, 0);
    auto** cells = in<const uint64_t**>(image, 8);
    const Level& from = t.source.level[0];
    Source& s = t.cut;
    s.width = t.source.width; s.height = t.source.height;
    Level& v = s.level[0];
    v.x0 = from.x0; v.y0 = from.y0; v.x1 = from.x1; v.y1 = from.y1; v.left = from.left; v.top = from.top; v.right = from.right; v.bottom = from.bottom;
    size_t i = 0;
    for (int y = v.y0; y < v.y1; ++y) for (int x = v.x0; x < v.x1; ++x, ++i) {
        const bool there = PtInRect(&m, POINT{x, y});
        const uint8_t state = there ? states[y][x] : 0;
        const uint16_t even = state & 2 ? uint16_t(cells[y][x]) : 0;
        if (!(state & 1) && even >= 0x4000) { v.tile.push_back(from.tile[i]); v.flat.push_back(from.flat[i]); continue; }
        if (!(state & 1) && !even) { v.tile.push_back(nullptr); v.flat.push_back(0); continue; }
        const auto* mask = reinterpret_cast<const uint16_t*>(cells[y][x]);
        std::unique_ptr<uint16_t[]> px(new uint16_t[4096]);
        for (int k = 0; k < 4096; ++k) px[size_t(k)] = uint16_t((from.tile[i] ? from.tile[i][k] : reinterpret_cast<const uint16_t*>(&from.flat[i])[k & 3]) * uint32_t(state & 1 ? std::min<uint16_t>(mask[k / 4], 0x4000) : even) >> 14);
        v.tile.push_back(px.get());
        v.flat.push_back(0);
        v.own.push_back(std::move(px));
    }
    for (int l = 1; l < Source::LEVELS; ++l) s.smaller(l);
    t.source.cut = &s;
}

bool area_begin(void* self, void* doc, void* layers, const void* settings) {
    auto* p = static_cast<Params*>(self);
    p->taken.clear();
    bool good = true;
    try {
        each_layer(layers, [&](char* layer) {
            if (in<int>(layer, 0x204) != 4) return;
            std::unique_ptr<Taken> t(new Taken);
            t->layer = layer;
            if (!copy_layer(layer, canvas_of(doc), t->source)) return;
            in<void*>(layer, 0x3e0) = reinterpret_cast<void*>(&tile);
            if (p->filter->cut && in<uint8_t>(doc, 0x294)) cut_out(doc, *t);
            p->taken.push_back(std::move(t));
        });
        if (brushed(*p->filter)) { const RECT c = canvas_of(doc); warp::field().start(c.right - c.left, c.bottom - c.top); p->work.field = &warp::field(); }
        if (p->filter->panel == Filter::LINES) { const RECT c = canvas_of(doc); warp::lines().start(c.right - c.left, c.bottom - c.top); p->work.flow = &warp::lines(); }
    } catch (const std::bad_alloc&) { good = false; }
    call<void(void*, int, void*)>(at().fill_in)(doc, 1, layers);
    take(self, settings);
    if (!good) p->taken.clear();
    return good;
}
void area_end(void* self) { static_cast<Params*>(self)->taken.clear(); }

// SAI2 hands over the painted part; colours may move out of it, up to the canvas and the selection.
void widen(Params* p, RECT* area, bool keep) {
    void* doc = sai::at<void*>(at().doc);
    if (!doc || !area) return;
    RECT most = canvas_of(doc);
    if (brushed(*p->filter)) { const liquify::Box b = keep ? warp::field().all() : warp::take_pending(); if (b.empty()) return; most = {b.left, b.top, b.right, b.bottom}; }
    if (in<uint8_t>(doc, 0x294) && in<uint8_t>(p->object, 0x180)) { RECT r; if (IntersectRect(&r, &most, &in<RECT>(p->object, 0x160))) most = r; else return; }
    RECT both;
    if (brushed(*p->filter)) *area = most;      // just the part that moved
    else if (UnionRect(&both, &most, area)) *area = both;
}
bool redo(void* self, const void* s, RECT* area, bool keep) {
    auto* p = static_cast<Params*>(self);
    take(self, s);
    put_in(p);
    widen(p, area, keep);
    // On its own SAI2 only redraws the tiles that already had paint.
    if (void* doc = sai::at<void*>(at().doc)) if (area) call<void(void*, const RECT*, int, int)>(at().stale)(doc, area, 0, 0xe0);
    return true;
}
bool area_preview(void* self, bool, const void* s, RECT* area) { return redo(self, s, area, false); }
bool area_commit(void* self, const void* s, RECT* area) { return redo(self, s, area, true); }

// ---- the curve graph
bool count_colours(void*, void*, void* layers, const void*) {      // how often each value occurs, from a sample
    static unsigned n[3][256];
    memset(n, 0, sizeof n);
    each_layer(layers, [&](char* layer) {
        void* image = in<int>(layer, 0x204) == 4 && in<uint8_t>(layer, 0x208) == 0 ? in<void*>(layer, 0xf0) : nullptr;
        if (!image) return;
        auto** states = in<const uint8_t**>(image, 0);
        auto** cells = in<const uint64_t**>(image, 8);
        for (int y = in<int>(image, 0x24); y < in<int>(image, 0x2c); ++y) for (int x = in<int>(image, 0x20); x < in<int>(image, 0x28); ++x) {
            auto add = [&](const uint16_t* p, unsigned times) { if (p[3] > 1000) for (int c = 0; c < 3; ++c) n[c][std::min(255, p[2 - c] * 255 / p[3])] += times; };
            const auto* px = reinterpret_cast<const uint16_t*>(cells[y][x]);
            if (states[y][x] & 1) for (int i = 5; i < 1024; i += 13) add(px + i * 4, 1);
            else if (states[y][x] & 2) { uint16_t p[4]; memcpy(p, &cells[y][x], 8); add(p, 79); }
        }
    });
    curve::histogram(n);
    return true;
}

void put_panel(Params& p, int index) {
    struct Find { int id; HWND found; };
    RECT all{};
    HWND dialog = nullptr;
    for (int i = p.filter->count; i < rows_of(*p.filter); ++i) for (int part = 1; part <= 2; ++part) {
        Find f{id_of(index, part + 2 * i), nullptr};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM l) -> BOOL { auto* f = reinterpret_cast<Find*>(l); f->found = GetDlgItem(w, f->id); return !f->found; }, LPARAM(&f));
        if (!f.found) continue;
        RECT r;
        GetWindowRect(f.found, &r);
        UnionRect(&all, &all, &r);
        dialog = GetParent(f.found);
        ShowWindow(f.found, SW_HIDE);
    }
    if (!dialog) return;
    MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&all), 2);
    if (p.filter->panel != Filter::CURVE) {
        const auto to = [&p](int i, int v) { const Slider& s = p.filter->slider[i]; p.value[i] = std::min(std::max(v, s.min), s.max); call<void(HWND, int, bool)>(at().set_slider)(p.slider[i], p.value[i], false); };
        if (p.filter->panel == Filter::BUBBLE) {        // begins in the upper middle
            const RECT c = canvas_of(sai::at<void*>(at().doc));
            const int w = c.right - c.left, h = c.bottom - c.top, side = std::min(w, h) / 4;
            const int start[7] = {1, w / 2 - side * 5 / 4, h / 3 - side * 3 / 4, w / 2 + side * 5 / 4, h / 3 + side * 3 / 4, w / 2 - side / 2, h / 3 + side * 5 / 4};
            memcpy(p.value + VALUES, start, sizeof start);
        }
        warp::open(dialog, all, {p.value, p.value + 1, p.value + 2,
            p.filter->panel == Filter::RUB ? warp::Host::RUB : p.filter->panel == Filter::LIQUIFY ? warp::Host::BRUSH : p.filter->panel == Filter::LINES ? warp::Host::LINES : warp::Host::BUBBLE, p.value + VALUES, p.value, [to](int n) { to(0, n); for (int i = 0; i < 3; ++i) call<void()>(at().changed[i])(); },
            [to](int size) { to(0, size); },
            [](int what) { call<void()>(at().changed[what])(); }});
        if (p.filter->panel == Filter::BUBBLE) for (int i = 0; i < 3; ++i) call<void()>(at().changed[i])();
        return;
    }
    curve::open(dialog, all, reinterpret_cast<HINSTANCE>(&__ImageBase), {p.value + VALUES, [](int what) { call<void()>(at().changed[what])(); }});
}

}  // namespace

bool ready() { return sai::at<void*>(at().app) && sai::at<void*>(at().doc) && !sai::at<int>(at().busy) && !sai::at<void*>(at().current); }

namespace {
Result show(int index, bool on_live) {
    if (index < 0 || index >= total() || total() > FILTERS) return FAILED;
    if (!sai::at<void*>(at().app) || !sai::at<void*>(at().doc)) return NO_CANVAS;
    if (sai::at<int>(at().busy) || sai::at<void*>(at().current)) return BUSY;
    *reinterpret_cast<uint32_t*>(&texts[0].text) = sizeof texts / sizeof *texts;
    for (int f = 0; f < total(); ++f) for (int half = 0; half < MOST; half += FILTERS) {
        texts[id_of(f + half, 0) & 0xffff].text = filter(f).title;
        for (int i = 0; i < rows_of(filter(f)); ++i) texts[id_of(f + half, 1 + 2 * i) & 0xffff].text = i < filter(f).count ? filter(f).slider[i].label : L"";
    }
    put_all(texts);
    const Filter& which = filter(index);
    if (on_live) index += FILTERS;
    Params& p = params[index];
    if (!p.object) {
        p.filter = &which;
        Desc d{};
        d.destroy = [](void*) {};
        d.settings = settings;
        d.build = build;
        d.begin = p.filter->panel == Filter::CURVE ? count_colours : [](void*, void*, void*, const void*) { return true; };
        d.end = [](void*) {};
        d.preview = [](void* self, bool, const void* s, RECT*) { take(self, s); return true; };
        d.commit = [](void* self, const void* s, RECT*) { take(self, s); return true; };
        d.pixels = pixels;
        if (p.filter->area) { d.begin = area_begin; d.end = area_end; d.preview = area_preview; d.commit = area_commit; }
        if (on_live) {
            d.begin = [](void*, void*, void*, const void*) { return true; };
            d.preview = [](void* self, bool shown, const void* s, RECT*) { live::preview(*static_cast<Params*>(self)->filter, shown ? static_cast<const int*>(s) : nullptr); return true; };
            d.commit = [](void* self, const void* s, RECT*) { live::keep(*static_cast<Params*>(self)->filter, static_cast<const int*>(s)); return false; };
            d.tiles = no_tile;
        }
        d.title = id_of(index, 0);
        d.kind = on_live ? 2 : MANY_LAYERS;   // 2: the layer may be empty
        d.layers = 0x40000010;      // pixel layers and folders, like SAI2's colour adjustments
        d.formats = 3;
        d.size = sizeof p.value;
        strncpy(d.name, p.filter->id, sizeof d.name - 3);
        if (on_live) strcat(d.name, ".l");
        p.object = call<void*(const Desc*, void*)>(at().create)(&d, &p);
        if (!p.object) return FAILED;
    }
    if (!starts) for (int i = 0; i < 2; ++i) p.value[SLIDERS + i] = int(sai::at<uint32_t>(sai::host->draw_color + 4 * i) & 0xffffff);     // the background colour lies right behind
    if (which.draws && !on_live) in<int>(p.object, offsetof(Desc, kind)) = on_empty_layer() ? ONE_LAYER : MANY_LAYERS;
    if (p.filter->panel == Filter::CURVE) curve::histogram(nullptr);
    if (call<int(void*)>(at().show)(p.object)) return FAILED;
    if (p.filter->panel) put_panel(p, index);
    return OPENED;
}
}  // namespace

Result open(int index) { return show(index, false); }
Result open_live(int index, const int* values) { starts = values; const Result r = show(index, true); starts = nullptr; return r; }

void stop() {
    void* now = sai::at<void*>(at().current);
    bool ours = !now && sai::at<int>(at().busy) == 5;       // its window went away on its own
    for (Params& p : params) ours |= now && p.object == now;
    if (ours) call<void(int)>(at().leave)(2);
    curve::close();
    warp::close();
    put_all(nullptr);
}

}  // namespace filter_host
