#include "filters.h"
#include <stddef.h>
#include <string.h>
#include "core/filters.h"
#include "sai.h"

namespace filter_host {
namespace {

using namespace filters;

// What SAI2 wants to know about a filter; it copies this to the start of its own object.
struct Desc {
    void (*destroy)(void*);
    void (*settings)(void*, void* out);                             // the sliders as `size` bytes
    void (*build)(void*, HWND dialog, void* box, void*);            // fills the dialog
    bool (*begin)(void*, void* doc, void* layers, const void* settings);
    void (*end)(void*);
    bool (*preview)(void*, bool on, const void* settings, RECT* area);
    bool (*commit)(void*, const void* settings, RECT* area);
    void* unused[3];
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

struct Params { Work work; int value[VALUES]; HWND slider[SLIDERS]; const Filter* filter; void* object; };
constexpr int MOST = 16, STEP = 16;
Params params[MOST];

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
    if (n < 0 || n >= p->filter->count) return 0;
    p->value[n] = *reinterpret_cast<int*>(static_cast<char*>(control) + 0xc8);
    call<void()>(at().changed[what - 0x544])();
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
    for (int i = 0; i < p->filter->count; ++i) {
        const Slider& s = p->filter->slider[i];
        if (i) call<void(void*, int, int)>(at().gap)(rows, 0, 1);
        void* row = call<void*(void*, void*, int, int)>(at().row)(rows, grid, 0, 0);
        call<void*(void*, int, int, int)>(at().label)(row, 1, 0, id_of(me, 1 + 2 * i));
        call<void*(void*, int, int, int, decltype(&slid), int, int, int, int, void*, int, int, int)>(at().slider)(row, 2, 0, id_of(me, 2 + 2 * i), slid, 0, 0, 0x169, 0, nullptr, s.min, s.min < 0 ? 0 : s.min, s.max);     // counted from 0, or from the left end
    }
    for (int i = 0; i < p->filter->count; ++i) {
        p->slider[i] = GetDlgItem(dialog, id_of(me, 2 + 2 * i));
        p->value[i] = p->filter->slider[i].start;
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

}  // namespace

bool ready() { return sai::at<void*>(at().app) && sai::at<void*>(at().doc) && !sai::at<int>(at().busy) && !sai::at<void*>(at().current); }

Result open(int index) {
    if (index < 0 || index >= COUNT || COUNT > MOST) return FAILED;
    if (!sai::at<void*>(at().app) || !sai::at<void*>(at().doc)) return NO_CANVAS;
    if (sai::at<int>(at().busy) || sai::at<void*>(at().current)) return BUSY;
    *reinterpret_cast<uint32_t*>(&texts[0].text) = sizeof texts / sizeof *texts;
    for (int f = 0; f < COUNT; ++f) {
        texts[id_of(f, 0) & 0xffff].text = LIST[f].title;
        for (int i = 0; i < LIST[f].count; ++i) texts[id_of(f, 1 + 2 * i) & 0xffff].text = LIST[f].slider[i].label;
    }
    put_all(texts);
    Params& p = params[index];
    if (!p.object) {
        p.filter = &LIST[index];
        Desc d{};
        d.destroy = [](void*) {};
        d.settings = settings;
        d.build = build;
        d.begin = [](void*, void*, void*, const void*) { return true; };
        d.end = [](void*) {};
        d.preview = [](void* self, bool, const void* s, RECT*) { take(self, s); return true; };
        d.commit = [](void* self, const void* s, RECT*) { take(self, s); return true; };
        d.pixels = pixels;
        d.title = id_of(index, 0);
        d.kind = 3;
        d.layers = 0x40000010;      // pixel layers and folders, like SAI2's colour adjustments
        d.formats = 3;
        d.size = sizeof p.value;
        strncpy(d.name, LIST[index].id, sizeof d.name - 1);
        p.object = call<void*(const Desc*, void*)>(at().create)(&d, &p);
        if (!p.object) return FAILED;
    }
    for (int i = 0; i < 2; ++i) p.value[SLIDERS + i] = int(sai::at<uint32_t>(sai::host->draw_color + 4 * i) & 0xffffff);     // the background colour lies right behind
    return call<int(void*)>(at().show)(p.object) ? FAILED : OPENED;
}

void stop() {
    void* now = sai::at<void*>(at().current);
    for (Params& p : params) if (now && p.object == now) call<void(void*, int)>(at().close)(now, 0);    // cancel
    put_all(nullptr);
}

}  // namespace filter_host
