#include "patch.h"
#include <windows.h>
#include <string.h>
#include <vector>
#include "sai.h"

namespace patch {
namespace {
char* island;           // jumps to our functions, near enough to SAI2 for its own short calls
int jumps;
struct Site { void* at; uint64_t was; size_t n; };
std::vector<Site> sites;

char* jump_to(void* ours) {
    if (!island) {
        for (uintptr_t a = (sai::base + 0x1000000) & ~uintptr_t(0xffff); !island && a < sai::base + 0x70000000; a += 0x10000)
            island = static_cast<char*>(VirtualAlloc(reinterpret_cast<void*>(a), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!island) return nullptr;
    }
    if (jumps == 256) return nullptr;
    char* j = island + 16 * jumps++;
    const unsigned char code[6] = {0xff, 0x25, 0, 0, 0, 0};         // jmp [next 8 bytes]
    memcpy(j, code, 6);
    memcpy(j + 6, &ours, 8);
    return j;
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

bool redirect_to(const uintptr_t* places, int n, uintptr_t known, void* ours) {
    for (int i = 0; i < n; ++i)
        if (places[i] + 4 + uintptr_t(intptr_t(*reinterpret_cast<const int32_t*>(sai::base + places[i]))) != known) return false;
    char* j = jump_to(ours);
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

// The few jumps stay: something could still be on its way through them.
void undo_all() {
    for (const Site& s : sites) write(s.at, &s.was, s.n);
    sites.clear();
}
}  // namespace patch
