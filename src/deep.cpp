#include "deep.h"
#include <windows.h>
#include <atomic>
#include "box.h"
#include "center.h"
#include "live.h"
#include "bridge.h"
#include "patch.h"
#include "sai.h"
#include "view.h"

namespace deep {
namespace {
const ToolSettings* on;
const sai::Deep& at() { return sai::host->deep; }
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

uint8_t* shift_turns[2];

// ---- Shift while turning the view: steps of 22.5 degrees ----
void turn(void* v) {
    call<void(void*)>(at().turn)(v);
    if (!on->snap_turn || !(view::modifiers() & 1)) return;
    const int a = in<int>(v, at().angle) & 0xffff, s = ((a + 0x800) & ~0xfff) & 0xffff;
    if (s != a) call<void(void*, int)>(at().set_angle)(v, s);
}

// ---- picking the merged colour: as if locked layers were not there ----
std::atomic<DWORD> picking{0};
using Mix = void(void*, void*, void*);
Mix* mix_of[16];        // by kind of layer
void mix(void* a, void* layer, void* b) {
    if (GetCurrentThreadId() == picking) return;        // others may be drawing the same layer right now
    mix_of[in<int>(layer, 0x204) & 15](a, layer, b);
}
bool pick(void* doc, unsigned x, unsigned y, void* out) {
    auto* real = call<bool(void*, unsigned, unsigned, void*)>(at().pick);
    if (!on->pick_unlocked) return real(doc, x, y, out);
    picking = GetCurrentThreadId();
    for (void* l = in<void*>(doc, 0x1d0); l; l = in<void*>(l, 0)) {
        const int kind = in<int>(l, 0x204);
        Mix*& f = in<Mix*>(l, 0x78);
        if (kind < 0 || kind > 15 || !f || f == mix || !(in<int>(l, 0x2a8) & 10) || (mix_of[kind] && mix_of[kind] != f)) continue;
        mix_of[kind] = f;
        f = mix;
    }
    const bool ok = real(doc, x, y, out);
    for (void* l = in<void*>(doc, 0x1d0); l; l = in<void*>(l, 0)) if (in<Mix*>(l, 0x78) == mix) in<Mix*>(l, 0x78) = mix_of[in<int>(l, 0x204)];
    picking = 0;
    return ok;
}

// ---- rubbing out on a layer whose transparency is locked ----
std::atomic<void*> opened{nullptr}, opened_in{nullptr};
std::atomic<bool> stroking{false};
int lock_bits;              // 1: its own, 16: from the group it is in
void lock_again() {
    void *l = opened.exchange(nullptr), *doc = opened_in.exchange(nullptr);
    if (!l) return;
    for (void* d = sai::at<void*>(sai::host->filters.doc); d == doc && d; d = nullptr)
        for (void* i = in<void*>(d, 0x1d0); i; i = in<void*>(i, 0)) if (i == l) { in<int>(l, 0x2a8) |= lock_bits; return; }
}
int begin(void* job) {
    lock_again();
    const int r = call<int(void*)>(at().stroke_begin)(job);
    stroking = r >= 0;
    if (r < 0 || !on->erase_locked) return r;
    void *s = in<void*>(job, 0x68), *layer = in<void*>(s, 0xb20);
    const bool rubs = in<int>(s, 0x378) == 15 || !sai::at<uint8_t>(sai::host->draw_color + 3);
    if (rubs && layer && in<int>(layer, 0x204) == 4 && (in<int>(layer, 0x2a8) & 17)) {
        lock_bits = in<int>(layer, 0x2a8) & 17;
        opened_in = in<void*>(s, 0xb18);
        opened = layer;
        in<int>(layer, 0x2a8) &= ~17;
    }
    return r;
}
void end(void* stroke) {
    call<void(void*)>(at().stroke_end)(stroke);
    stroking = false;
    lock_again();
}
void keep(void* job) {
    call<void(void*)>(at().stroke_keep)(job);
    stroking = false;
    lock_again();
}
UINT_PTR timer;
void CALLBACK watch(HWND, UINT, UINT_PTR, DWORD) {      // a stroke that never came to its end
    static int idle;
    if (!opened) { idle = 0; return; }
    bridge::post([] {
        void* doc = sai::at<void*>(sai::host->filters.doc);
        void* list = doc ? in<void*>(doc, 0x2c0) : nullptr;
        idle = list && !in<void*>(list, 0xa0) ? idle + 1 : 0;
        if (idle > 3) lock_again();
    });
}
}  // namespace

bool drawing() { return stroking && GetAsyncKeyState(VK_LBUTTON) < 0; }

void start(const ToolSettings* settings) {
    on = settings;
    timer = SetTimer(nullptr, 0, 250, watch);
    bridge::run([] {
        const sai::Deep& d = at();
        // With Shift already down SAI2 would do nothing at all.
        const uint8_t five = 5;
        if (patch::slot(d.turn_slot, d.turn, &turn)) for (int i = 0; i < 2; ++i) {
            auto* keys = reinterpret_cast<uint8_t*>(sai::base + d.turn_keys[i]);
            if (keys[0] == 5 && !keys[1] && patch::write(keys + 1, &five, 1)) shift_turns[i] = keys + 1;
        }
        patch::redirect(&d.pick_site, 1, d.pick, &pick);
        if (patch::redirect(d.end_sites, 6, d.stroke_end, &end) && patch::redirect(d.keep_sites, 2, d.stroke_keep, &keep)) patch::redirect(d.begin_sites, 2, d.stroke_begin, &begin);
        box::start(on);
        center::start(on);
    });
    live::start();
}

void stop() {
    KillTimer(nullptr, timer);
    bridge::run([] {
        const uint8_t none = 0;
        for (uint8_t* p : shift_turns) if (p) patch::write(p, &none, 1);
        live::stop();
        center::stop();
        patch::undo_all();
        lock_again();
    });
}
}  // namespace deep
