#include "patch.h"
#include <windows.h>
#include <string.h>
#include <initializer_list>
#include <vector>
#include "sai.h"

namespace patch {
namespace {
char* island;           // ways to our functions, near enough to SAI2 for its own short calls
int jumps;
struct Site { void* at; uint64_t was; size_t n; };
std::vector<Site> sites;

constexpr int ROOM = 0x10000, EACH = 512;

// SAI2's compiler knew which registers each of its own functions leaves alone, and its callers count on
// more than the usual ones (0x55200 must keep r10). So everything is put back after a function of ours.
char* jump_to(void* ours, int args, Gives gives) {
    if (!island) {
        for (uintptr_t a = (sai::base + 0x1000000) & ~uintptr_t(0xffff); !island && a < sai::base + 0x70000000; a += 0x10000)
            island = static_cast<char*>(VirtualAlloc(reinterpret_cast<void*>(a), ROOM, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!island) return nullptr;
    }
    const int more = args > 4 ? args - 4 : 0;
    if (jumps == ROOM / EACH || more > 8) return nullptr;
    char *start = island + EACH * jumps++, *p = start;
    const int kept = (0x20 + 8 * more + 15) & ~15, whole = kept + 6 * 16 + 7 * 8;          // leaves the stack at a multiple of 16
    auto put = [&](std::initializer_list<int> bytes, int number) { for (int b : bytes) *p++ = char(b); memcpy(p, &number, 4); p += 4; };
    static const unsigned char REG[7][2] = {{0x48, 0x84}, {0x48, 0x8c}, {0x48, 0x94}, {0x4c, 0x84}, {0x4c, 0x8c}, {0x4c, 0x94}, {0x4c, 0x9c}};      // rax rcx rdx r8 r9 r10 r11
    put({0x48, 0x81, 0xec}, whole);                                 // sub rsp
    const int prolog = int(p - start);
    for (int i = 0; i < 7; ++i) put({REG[i][0], 0x89, REG[i][1], 0x24}, kept + 96 + 8 * i);
    for (int i = 0; i < 6; ++i) put({0x0f, 0x11, 0x84 | i << 3, 0x24}, kept + 16 * i);
    for (int i = 0; i < more; ++i) { put({0x48, 0x8b, 0x84, 0x24}, whole + 0x28 + 8 * i); put({0x48, 0x89, 0x84, 0x24}, 0x20 + 8 * i); }
    char* call = p;
    put({0xff, 0x15}, 0);
    for (int i = gives == Gives::nothing ? 0 : 1; i < 7; ++i) put({REG[i][0], 0x8b, REG[i][1], 0x24}, kept + 96 + 8 * i);
    for (int i = gives == Gives::real ? 1 : 0; i < 6; ++i) put({0x0f, 0x10, 0x84 | i << 3, 0x24}, kept + 16 * i);
    put({0x48, 0x81, 0xc4}, whole);
    *p++ = char(0xc3);
    char* end = p;
    p = start + ((end - start + 7) & ~7);
    memcpy(p, &ours, 8);
    const int32_t far_ = int32_t(p - (call + 6));
    memcpy(call + 2, &far_, 4);
    // So that Windows can still walk the stack through it.
    p += 8;
    const unsigned char unwind[8] = {1, (unsigned char)prolog, 2, 0, (unsigned char)prolog, 0x01, (unsigned char)(whole / 8), (unsigned char)(whole / 8 >> 8)};
    memcpy(p, unwind, 8);
    auto* f = reinterpret_cast<RUNTIME_FUNCTION*>(p + 8);
    f->BeginAddress = DWORD(start - island);
    f->EndAddress = DWORD(end - island);
    f->UnwindData = DWORD(p - island);
    RtlAddFunctionTable(f, 1, DWORD64(island));
    FlushInstructionCache(GetCurrentProcess(), start, EACH);
    return start;
}
}  // namespace

bool write(void* to, const void* from, size_t n) {
    DWORD old;
    if (!VirtualProtect(to, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    if (n == 4) InterlockedExchange(static_cast<volatile LONG*>(to), *static_cast<const LONG*>(from)); else memcpy(to, from, n);
    VirtualProtect(to, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), to, n);
    return true;
}

bool redirect_to(const uintptr_t* places, int n, uintptr_t known, void* ours, int args, Gives gives) {
    for (int i = 0; i < n; ++i)
        if (places[i] + 4 + uintptr_t(intptr_t(*reinterpret_cast<const int32_t*>(sai::base + places[i]))) != known) return false;
    char* j = jump_to(ours, args, gives);
    if (!j) return false;
    for (int i = 0; i < n; ++i) {
        char* p = reinterpret_cast<char*>(sai::base + places[i]);
        const uint32_t was = *reinterpret_cast<uint32_t*>(p);
        const int32_t now = int32_t(j - (p + 4));
        if (write(p, &now, 4)) sites.push_back({p, was, 4});
    }
    return true;
}

bool slot_to(uintptr_t place, uintptr_t known, void* ours) {
    void** p = reinterpret_cast<void**>(sai::base + place);
    if (*p != reinterpret_cast<void*>(sai::base + known)) return false;
    const uint64_t was = reinterpret_cast<uint64_t>(*p);
    if (!write(p, &ours, 8)) return false;
    sites.push_back({p, was, 8});
    return true;
}

// The few ways stay: something could still be on its way through them.
void undo_all() {
    for (const Site& s : sites) write(s.at, &s.was, s.n);
    sites.clear();
}
}  // namespace patch
