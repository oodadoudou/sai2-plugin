#include "sai.h"
#include <stddef.h>
#include <string.h>

namespace sai {

const Host* host;
uintptr_t base;

static const Host HOSTS[] = {
    {"2026.10.19", 0xf8c9aaab4c6ecae7ull, {0x469470, 0x468fa0}, 0x4329f0, 0x4a11a0, 0x483d28, 0x483db8, 0x483dc0, 0x2447d0, 0x239fd0, {0x23a080, 0x23a27d}, 0x47a818, 0x197140, 0x20260, 0x20264, 0x2029e, 0x498ef0, 0x47a334,
        {0x96740, 0x98490, 0x97bc0, 0x8e80, 0x47a1d0, 0x47a1d8, 0x47a180, 0x47a1e0, 0x4a2348, 0x483d58, 0x287550, 0x2848e0, 0x2849f0, 0x287590, 0x286e90, 0x287b40, 0x2890b0, 0x2ad620, 0x2866a0, {0x97c60, 0x97c70, 0x97c80}, 0x29d720, 0x10f9d0, 0x57ba0},
        {0xd7c0, 0x54450, 0xf0340, 0xf0600, 0x11220, 0x5ca80, 0xefcc0, 0x1688e0, 0xf0770, {0x55c30, 0x54530, 0x57eb0, 0xf6e30, 0x5cac0}, 0x166140, 0x10c870, 0xf06b0, 0xe020},
        {0x3cf0f0, 0x1feb20, 0x1fa330, 0x35c, {0x432a68, 0x4331fc}, 0x1fdbc7, 0x111f80, {0x51bb1, 0x51f69}, 0x4b6c0, {0x4bd15, 0x4c248, 0x4cd15, 0x51bbd, 0x51f79, 0x52013}, 0x4b910, {0x51ee2, 0x4c265}, 0x4bd30, 0x1fda31, 0x118740, {0x1fda9a, 0x1fdaee}, 0x1187c0},
        {0x49d420, 0x3cfcb8, 0x1f61e0, 0x3cfcc0, 0x1f6160, {0x1a6af0, 0x1a6860, 0x1ab820}, 0x47a2e8, 0x15d860, 0x1321cc, 0x7f440, 0x13228c, 0x1319f0},
        {{0x55420, 0x55711, 0x55729, 0x55800, 0x55816, 0x5583c, 0x55859, 0x55e7a, 0x55e96}, 0x55200, {0x52ce6, 0x57ecb, 0x57f0a, 0x59be2, 0x5bd92, 0x5c9b8, 0x5cc27, 0xf5c6a, 0x11828b}, {0x3ac1a, 0x3ac66, 0x5bd9e, 0x5bf88, 0x5cb15, 0x5cc32, 0x10ff29, 0x1130ed, 0x156faa, 0x200b56}, 0x57a00, 0x546a0, 0xe6b80, 0x10b340, 0x70210, 0x704f0, 0x4998c0, 0x47a398, {0x47a3a8, 0x47a3d0}, 0x47a2f4, 0xbe20},
        {{0x1a003, 0x1850f5, 0x185109, 0x18513a, 0x18516b, 0x1852a5, 0x18549a, 0x1884cb, 0x1884fc, 0x18852c, 0x188584, 0x1885c1, 0x1885ec, 0x188617, 0x18863c, 0x188684, 0x1886dc, 0x188723, 0x18876a, 0x188875, 0x18888e, 0x1888d7, 0x1888f0, 0x188909, 0x1efd94, 0x1f0dcc, 0x1fb286}, 0x16d30, 0x9848b, 0x17bd0, 0xd7a0, 0xe8e0, 0x252800, 0x3c4440},
        {0x16dd0, 0xe3c0, 0xe7db0, 0xe8f80, 0xf08a0, 0x28340}},
};

const Host* host_for_text(uint64_t fnv) {
    for (const Host& h : HOSTS)
        if (h.text_fnv == fnv) return &h;
    return nullptr;
}

bool text_hash(const wchar_t* path, uint64_t* out) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    const bool sized = GetFileSizeEx(f, &size);
    HANDLE map = CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr);
    CloseHandle(f);
    if (!map || !sized) { if (map) CloseHandle(map); return false; }
    auto* file = static_cast<const unsigned char*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
    CloseHandle(map);
    if (!file) return false;
    bool ok = false;
    const uint64_t bytes = uint64_t(size.QuadPart);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file);
    if (bytes >= sizeof *dos && dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0 && uint64_t(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) <= bytes) {
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(file + dos->e_lfanew);
        const uint64_t table = uint64_t(dos->e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt->FileHeader.SizeOfOptionalHeader;
        if (nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt->FileHeader.NumberOfSections >= 1 &&
            table + uint64_t(nt->FileHeader.NumberOfSections) * sizeof(IMAGE_SECTION_HEADER) <= bytes) {
            const auto* sec = reinterpret_cast<const IMAGE_SECTION_HEADER*>(file + table);
            if (!memcmp(sec->Name, ".text\0\0\0", 8) && sec->VirtualAddress == 0x1000 && uint64_t(sec->PointerToRawData) + sec->SizeOfRawData <= bytes) {
                uint64_t h = 0xcbf29ce484222325ull;
                for (DWORD j = 0; j < sec->SizeOfRawData; ++j) h = (h ^ file[sec->PointerToRawData + j]) * 0x100000001b3ull;
                *out = h;
                ok = true;
            }
        }
    }
    UnmapViewOfFile(file);
    return ok;
}

bool detect() {
    base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    wchar_t path[1024];
    uint64_t hash;
    const DWORD n = GetModuleFileNameW(nullptr, path, 1024);
    if (!n || n >= 1024 || !text_hash(path, &hash)) return false;
    const Host* h = host_for_text(hash);
    if (!h) return false;
    // The file is the right one; the memory must look right too before anything is written.
    for (int s = 0; s < 2; ++s)
        if (at<uint64_t>(h->table_ptrs + 8 * s) != base + h->table[s] || at<uint32_t>(h->table[s]) != uint32_t(COLORS)) return false;
    host = h;
    return true;
}

}  // namespace sai
