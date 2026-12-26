// The way from SAI2's code to ours: every register must come back as it was.
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "../src/patch.h"

namespace sai { extern uintptr_t base; uintptr_t base; }

static int good, bad;
static void check(bool ok, const char* what) { if (ok) ++good; else { ++bad; printf("FAILED: %s\n", what); } }

extern "C" {
uint64_t regs[7], reals[12];           // rax rcx rdx r8 r9 r10 r11, xmm0-5
uint64_t known();
void place_v(); void place_i(); void place_d(); void site_v(); void site_i(); void site_d();
}
asm(R"(
.globl known
known: ret
.macro CALLER name site
.globl \name
.globl \site
\name:
    push %rbx
    .seh_proc \name
    .seh_pushreg %rbx
    sub $0x40, %rsp
    .seh_stackalloc 0x40
    .seh_endprologue
    movq $55, 0x20(%rsp)
    movq $66, 0x28(%rsp)
    mov $100, %rax
    mov $11, %rcx
    mov $22, %rdx
    mov $33, %r8
    mov $44, %r9
    mov $1010, %r10
    mov $1111, %r11
    movq %rax, %xmm0
    movq %rcx, %xmm1
    movq %rdx, %xmm2
    movq %r8, %xmm3
    movq %r10, %xmm4
    movq %r11, %xmm5
    punpcklqdq %xmm4, %xmm4
    call known
\site:
    lea regs(%rip), %rbx
    mov %rax, (%rbx)
    mov %rcx, 8(%rbx)
    mov %rdx, 16(%rbx)
    mov %r8, 24(%rbx)
    mov %r9, 32(%rbx)
    mov %r10, 40(%rbx)
    mov %r11, 48(%rbx)
    lea reals(%rip), %rbx
    movups %xmm0, (%rbx)
    movups %xmm1, 16(%rbx)
    movups %xmm2, 32(%rbx)
    movups %xmm3, 48(%rbx)
    movups %xmm4, 64(%rbx)
    movups %xmm5, 80(%rbx)
    add $0x40, %rsp
    pop %rbx
    ret
    .seh_endproc
.endm
.text
CALLER place_v site_v
CALLER place_i site_i
CALLER place_d site_d
)");

static uint64_t seen[6];
static bool fall;
static void spoil() { asm volatile("xor %%eax,%%eax; mov $7,%%rcx; mov $7,%%rdx; mov $7,%%r8; mov $7,%%r9; mov $7,%%r10; mov $7,%%r11; pxor %%xmm0,%%xmm0; pxor %%xmm1,%%xmm1; pxor %%xmm2,%%xmm2; pxor %%xmm3,%%xmm3; pxor %%xmm4,%%xmm4; pxor %%xmm5,%%xmm5" ::: "rax", "rcx", "rdx", "r8", "r9", "r10", "r11", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5"); }
static void ours_v(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    const uint64_t v[6] = {a, b, c, d, e, f};
    memcpy(seen, v, sizeof v);
    if (fall) throw 5;
    spoil();
}
static uint64_t ours_i(uint64_t a) { seen[0] = a; spoil(); return 777; }
static double ours_d(uint64_t a) { seen[0] = a; spoil(); return 2.5; }

static void same(bool whole, bool real) {
    const uint64_t r[7] = {whole ? 777u : 100u, 11, 22, 33, 44, 1010, 1111}, x[6] = {100, 11, 22, 33, 1010, 1111};
    for (int i = real ? 1 : 0; i < 7; ++i) check(regs[i] == r[i], "register");
    for (int i = real ? 1 : 0; i < 6; ++i) check(reals[2 * i] == x[i] && reals[2 * i + 1] == (i == 4 ? 1010u : 0u), "xmm register");
}

int main() {
    sai::base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto off = [](void* p) { return reinterpret_cast<uintptr_t>(p) - sai::base; };
    const uintptr_t target = off(reinterpret_cast<void*>(&known));
    const uintptr_t v = off(reinterpret_cast<void*>(&site_v)) - 4, i = off(reinterpret_cast<void*>(&site_i)) - 4, d = off(reinterpret_cast<void*>(&site_d)) - 4;
    place_v(); same(false, false);
    check(!patch::redirect(&v, 1, target + 1, &ours_v), "wrong target refused");
    check(patch::redirect(&v, 1, target, &ours_v) && patch::redirect(&i, 1, target, &ours_i) && patch::redirect(&d, 1, target, &ours_d), "redirected");
    for (int n = 0; n < 1000; ++n) {
        memset(seen, 0, sizeof seen);
        place_v(); same(false, false);
        const uint64_t w[6] = {11, 22, 33, 44, 55, 66};
        check(!memcmp(seen, w, sizeof w), "six arguments");
        place_i(); same(true, false);
        place_d(); same(false, true);
        double back; memcpy(&back, reals, 8);
        check(back == 2.5, "a real number comes back");
    }
    fall = true;
    int caught = 0;
    try { place_v(); } catch (int n) { caught = n; }
    check(caught == 5, "an exception gets through");
    fall = false;
    patch::undo_all();
    memset(seen, 0, sizeof seen);
    place_v();
    check(!seen[0], "undone");
    printf("%d passed, %d failed\n", good, bad);
    return bad != 0;
}
