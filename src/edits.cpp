#include "edits.h"
#include <string.h>
#include <algorithm>
#include "sai.h"

namespace edits {
namespace {
const sai::Edits& at() { return sai::host->edits; }
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

struct NewLayer { int a = 0, kind = 4; uint8_t b = 0, c = 1, d[2] = {}; RECT area{}; int e = 0; void *f = nullptr, *g = nullptr; };
static_assert(sizeof(NewLayer) == 0x30, "layout of SAI2's new layer request");

// On SAI2's worker thread. The same steps as its "merge visible layers", without deleting the layers that went in.
void stamp(void* task) {
    void* doc = in<void*>(task, 0x60);
    call<void(void*)>(at().settle)(doc);
    call<void(void*, int, bool)>(at().step)(doc, 0x1a, true);
    call<void(void*, const wchar_t*)>(at().step_name)(doc, L"盖印可见图层");
    NewLayer n;
    n.area = in<RECT>(doc, 0x20);
    RECT area = n.area;
    if (void* layer = call<void*(void*, NewLayer*)>(at().add_layer)(doc, &n)) {
        call<void(void*, void*)>(at().make_current)(doc, layer);
        void* change = call<void*(void*, void*, int)>(at().change)(doc, layer, 2);
        call<void(void*, void*, void*, RECT*)>(at().flatten)(doc, layer, change, &area);
        call<void(void*, void*, void*)>(at().changed)(change, doc, layer);
    }
    for (uintptr_t f : at().finish) call<void(void*)>(f)(doc);
}

const wchar_t* job_name;
const std::function<void(void*)>* job;
void carry_out(void* task) {
    void* doc = in<void*>(task, 0x60);
    call<void(void*)>(at().settle)(doc);
    call<void(void*, int, bool)>(at().step)(doc, 0x1a, true);
    call<void(void*, const wchar_t*)>(at().step_name)(doc, job_name);
    (*job)(doc);
    for (uintptr_t f : at().finish) call<void(void*)>(f)(doc);
}
}  // namespace

bool ready() {
    const sai::Filters& f = sai::host->filters;
    return sai::at<void*>(f.app) && sai::at<void*>(f.doc) && !sai::at<int>(f.busy) && !sai::at<void*>(f.current);
}

bool stamp_visible() {
    if (!ready()) return false;
    call<int(void (*)(void*), void*, void*)>(at().run)(stamp, sai::at<void*>(sai::host->filters.doc), nullptr);
    return true;
}

bool work(const wchar_t* step, const std::function<void(void*)>& f) {
    if (!ready()) return false;
    job_name = step; job = &f;
    call<int(void (*)(void*), void*, void*)>(at().run)(carry_out, sai::at<void*>(sai::host->filters.doc), nullptr);
    job = nullptr;
    return true;
}
void name_layer(void* doc, void* layer, const wchar_t* name) {
    const sai::Live& l = sai::host->live;
    call<void(void*, void*, int, int)>(l.note_name)(doc, layer, 1, 0x18);
    call<int(void*, const wchar_t*, int)>(l.set_name)(layer, name, 0);
    call<void(void*, void*, int, int)>(l.note_name)(doc, layer, 1, 0x19);
}
// Tile by tile, as SAI2's own merging writes them.
void write_pixels(void* doc, void* layer, const uint16_t* px, int width, int height) {
    void* change = call<void*(void*, void*, int)>(at().change)(doc, layer, 2);
    void* image = in<void*>(layer, 0xf0);
    void* pool = in<void*>(image, 0x80);
    RECT area = in<RECT>(doc, 0x20);
    const int x0 = in<int>(image, 0x20), y0 = in<int>(image, 0x24), x1 = std::min(in<int>(image, 0x28), (width + 31) / 32), y1 = std::min(in<int>(image, 0x2c), (height + 31) / 32);
    for (int ty = std::max(0, y0); ty < y1; ++ty) for (int tx = std::max(0, x0); tx < x1; ++tx) {
        const int w = std::min(32, width - tx * 32), h = std::min(32, height - ty * 32);
        const uint16_t* from = px + (size_t(ty) * 32 * size_t(width) + size_t(tx) * 32) * 4;
        bool any = false;
        for (int y = 0; y < h && !any; ++y) for (int x = 0; x < w; ++x) if (from[(size_t(y) * size_t(width) + size_t(x)) * 4 + 3]) { any = true; break; }
        uint8_t* state = in<uint8_t**>(image, 0)[ty] + tx;
        if (!any && !(*state & 3)) continue;
        void** tile = in<void***>(image, 8)[ty] + tx;
        *state = call<uint8_t(void**, uint64_t*, uint8_t, bool, uint64_t, void*, int)>(at().open_tile)(tile, in<uint64_t**>(image, 0x60)[ty] + tx, *state, true, 0, pool, 0);
        auto* to = static_cast<uint16_t*>(*tile);
        if (!to || !(*state & 1)) continue;
        memset(to, 0, 8192);
        for (int y = 0; y < h; ++y) memcpy(to + y * 128, from + size_t(y) * size_t(width) * 4, size_t(w) * 8);
        *state = call<uint8_t(int, void*, uint8_t, void**)>(at().close_tile)(0, pool, *state, tile);
    }
    call<void(void*, void*, void*, RECT*)>(at().mark)(change, doc, layer, &area);
    call<void(void*)>(at().finish[2])(doc);
    call<void(void*, void*, void*)>(at().changed)(change, doc, layer);
}

namespace {
bool fits(const std::vector<uint16_t>& px, int w, int h) { int cw, ch; return ready() && canvas_size(&cw, &ch) && cw == w && ch == h && px.size() == size_t(w) * size_t(h) * 4; }
}  // namespace
bool new_layer(const wchar_t* name, const std::vector<uint16_t>& px, int w, int h) { return new_layers(name, {{name, px}}, w, h); }
bool new_layers(const wchar_t* step, const std::vector<Fresh>& layers, int w, int h) {
    if (layers.empty()) return false;
    for (const Fresh& f : layers) if (!fits(f.px, w, h)) return false;
    size_t written = 0;
    return work(step, [&](void* doc) {
        for (const Fresh& f : layers) {
            NewLayer n;
            n.area = in<RECT>(doc, 0x20);
            void* layer = call<void*(void*, NewLayer*)>(at().add_layer)(doc, &n);
            if (!layer) return;
            name_layer(doc, layer, f.name.c_str());
            call<void(void*, void*)>(at().make_current)(doc, layer);
            write_pixels(doc, layer, f.px.data(), w, h);
            ++written;
        }
    }) && written == layers.size();
}

namespace {
std::vector<void*> models(void* doc) {
    std::vector<void*> found;
    void* cur = doc ? in<void*>(doc, 0x230) : nullptr;
    const auto is = [](void* l, const wchar_t* name) { const wchar_t* n = in<const wchar_t*>(l, 0x278); return in<int>(l, 0x204) == 4 && in<uint8_t>(l, 0x208) == 0 && n && !wcsncmp(n, name, wcslen(name)); };
    if (!cur || !is(cur, L"3D ")) return found;
    for (void* a = in<void*>(doc, 0x1d0); a; a = in<void*>(a, 0)) {
        void* b = in<void*>(a, 0);
        void* c = b ? in<void*>(b, 0) : nullptr;
        if (c && (a == cur || b == cur || c == cur) && is(a, L"3D 线条") && is(b, L"3D 影子") && is(c, L"3D 底色") && in<void*>(a, 0x2c0) == in<void*>(c, 0x2c0)) return {c, b, a};
    }
    return {cur};
}
}  // namespace
bool on_model() { return ready() && !models(sai::at<void*>(sai::host->filters.doc)).empty(); }
int model_number() {
    if (!ready()) return 0;
    const auto to = models(sai::at<void*>(sai::host->filters.doc));
    if (to.empty()) return 0;
    const wchar_t* n = in<const wchar_t*>(to[0], 0x278);
    const wchar_t* space = wcsrchr(n, L' ');
    const int v = space && space > n + 3 ? _wtoi(space + 1) : 0;
    return v > 0 && v < 10000000 ? v : 0;
}
std::vector<uint32_t> model_layers() {
    std::vector<uint32_t> id;
    if (ready()) for (void* l : models(sai::at<void*>(sai::host->filters.doc))) id.push_back(in<uint32_t>(l, 0x200));
    return id;
}
Renew renewable() {
    if (!ready()) return NO_LAYER;
    const auto to = models(sai::at<void*>(sai::host->filters.doc));
    if (to.empty()) return NO_LAYER;
    for (void* l : to) if (in<int>(l, 0x2a8)) return LOCKED_LAYER;
    return to.size() == 3 ? SPLIT_LAYERS : WHOLE_LAYER;
}
bool renew(const wchar_t* step, const std::vector<Fresh>& layers, int w, int h) {
    for (const Fresh& f : layers) if (!fits(f.px, w, h)) return false;
    if (renewable() < WHOLE_LAYER) return false;
    const auto to = models(sai::at<void*>(sai::host->filters.doc));
    if (to.size() != layers.size()) return false;
    return work(step, [&](void* doc) {
        for (size_t i = 0; i < to.size(); ++i) {
            const wchar_t* old = in<const wchar_t*>(to[i], 0x278);
            if (!old || layers[i].name != old) name_layer(doc, to[i], layers[i].name.c_str());
            write_pixels(doc, to[i], layers[i].px.data(), w, h);
        }
    });
}

// SAI2's own "canvas size" with the numbers already filled in.
struct Change { int head[4] = {}, a[2] = {}, kind = 8, x = 0, y = 0, b[3] = {}; };
static_assert(sizeof(Change) == 0x30, "layout");

bool canvas_size(int* w, int* h) {
    void* doc = sai::at<void*>(sai::host->filters.doc);
    if (!doc) return false;
    *w = in<int>(doc, 0xd94);
    *h = in<int>(doc, 0xd98);
    return *w > 0 && *h > 0;
}

bool resize_canvas(int x, int y, int w, int h) {
    int old_w, old_h;
    if (!ready() || w < 1 || h < 1 || !canvas_size(&old_w, &old_h)) return false;
    void* doc = sai::at<void*>(sai::host->filters.doc);
    Change c;
    c.head[0] = in<int>(doc, 0x8c0);
    c.head[1] = w;
    c.head[2] = h;
    c.head[3] = in<int>(doc, 0x8cc);
    c.x = -x;
    c.y = -y;
    call<void(void*, Change*)>(at().reshape)(doc, &c);
    return true;
}

}  // namespace edits
