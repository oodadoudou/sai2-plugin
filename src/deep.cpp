#include "deep.h"
#include <windows.h>
#include <atomic>
#include "bridge.h"
#include "sai.h"
#include "view.h"

namespace deep {
namespace {
const ToolSettings* on;
const sai::Deep& at() { return sai::host->deep; }
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

// ---- putting ours in front of SAI2's ----
char* island;           // jumps to our functions, near enough to SAI2 for its own short calls
int jumps;
struct Site { char* at; int32_t was; } sites[24];
int used;
void** slot;
uint8_t* shift_turns[2];
void* slot_was;

bool write(void* to, const void* from, size_t n) {
    DWORD old;
    if (!VirtualProtect(to, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    if (n == 4) InterlockedExchange(static_cast<volatile LONG*>(to), *static_cast<const LONG*>(from)); else memcpy(to, from, n);
    VirtualProtect(to, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), to, n);
    return true;
}

char* jump_to(void* ours) {
    if (!island) {
        for (uintptr_t a = (sai::base + 0x1000000) & ~uintptr_t(0xffff); !island && a < sai::base + 0x70000000; a += 0x10000)
            island = static_cast<char*>(VirtualAlloc(reinterpret_cast<void*>(a), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!island) return nullptr;
    }
    char* j = island + 16 * jumps++;
    const unsigned char code[6] = {0xff, 0x25, 0, 0, 0, 0};         // jmp [next 8 bytes]
    memcpy(j, code, 6);
    memcpy(j + 6, &ours, 8);
    return j;
}

// Every one of these places must still call what it is known to call, or nothing is changed.
bool redirect(const uintptr_t* places, int n, uintptr_t known, void* ours) {
    for (int i = 0; i < n; ++i)
        if (places[i] + 4 + uintptr_t(intptr_t(*reinterpret_cast<const int32_t*>(sai::base + places[i]))) != known) return false;
    char* j = jump_to(ours);
    if (!j) return false;
    for (int i = 0; i < n; ++i) {
        char* p = reinterpret_cast<char*>(sai::base + places[i]);
        const int32_t was = *reinterpret_cast<int32_t*>(p), now = int32_t(j - (p + 4));
        if (write(p, &now, 4)) sites[used++] = {p, was};
    }
    return true;
}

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
    lock_again();
}
void keep(void* job) {
    call<void(void*)>(at().stroke_keep)(job);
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

void start(const ToolSettings* settings) {
    on = settings;
    timer = SetTimer(nullptr, 0, 250, watch);
    bridge::run([] {
        const sai::Deep& d = at();
        slot = reinterpret_cast<void**>(sai::base + d.turn_slot);
        if (*slot == reinterpret_cast<void*>(sai::base + d.turn)) { void* ours = reinterpret_cast<void*>(&turn); slot_was = *slot; write(slot, &ours, 8); } else slot = nullptr;
        // With Shift already down SAI2 would do nothing at all.
        const uint8_t five = 5;
        for (int i = 0; i < 2 && slot; ++i) {
            auto* keys = reinterpret_cast<uint8_t*>(sai::base + d.turn_keys[i]);
            if (keys[0] == 5 && !keys[1] && write(keys + 1, &five, 1)) shift_turns[i] = keys + 1;
        }
        redirect(&d.pick_site, 1, d.pick, reinterpret_cast<void*>(&pick));
        if (redirect(d.end_sites, 6, d.stroke_end, reinterpret_cast<void*>(&end)) && redirect(d.keep_sites, 2, d.stroke_keep, reinterpret_cast<void*>(&keep))) redirect(d.begin_sites, 2, d.stroke_begin, reinterpret_cast<void*>(&begin));
    });
}

void stop() {
    KillTimer(nullptr, timer);
    bridge::run([] {
        const uint8_t none = 0;
        if (slot) write(slot, &slot_was, 8);
        for (uint8_t* p : shift_turns) if (p) write(p, &none, 1);
        for (int i = 0; i < used; ++i) write(sites[i].at, &sites[i].was, 4);
        lock_again();       // the few jumps stay: something could still be on its way through them
    });
}
}  // namespace deep
