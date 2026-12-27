#include "merged.h"
#include <string.h>
#include <algorithm>
#include "sai.h"

namespace merged {
namespace {
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
}  // namespace

Size fit(void* doc, int longest) {
    const RECT r = in<RECT>(doc, 0x20);
    Size s{0, int(r.right - r.left), int(r.bottom - r.top)};
    while (s.level < 5 && std::max(s.w, s.h) > longest) { ++s.level; const int side = 1 << s.level; s.w = (int(r.right - r.left) + side - 1) >> s.level; s.h = (int(r.bottom - r.top) + side - 1) >> s.level; }
    return s;
}

bool calm() {
    const sai::Live& l = sai::host->live;
    if (sai::at<void*>(l.to_draw[0]) || sai::at<uint32_t>(l.to_draw[1])) return false;
    return !sai::at<uint64_t>(l.sessions) && reinterpret_cast<bool (*)()>(sai::base + l.no_tasks)();
}

// The same steps as SAI2's own eyedropper for the merged colour, which works out a whole tile too.
void tile(void* doc, int level, int tx, int ty, uint16_t* out, bool bare) {
    void* desk = sai::at<void*>(sai::host->live.desk);
    in<int>(desk, 0x320) = 0xff;
    in<int>(desk, 0) = 0;
    in<int>(desk, 4) = level;
    in<int>(desk, 8) = tx;
    in<int>(desk, 0xc) = ty;
    void* const before = in<void*>(desk, 0x3d0);
    in<void*>(desk, 0x3d0) = doc;
    struct { uint64_t paper; uint16_t* px; uint8_t kind, mixed; } pile = {bare ? 0 : in<uint64_t>(doc, 0x40), in<uint16_t*>(desk, 0x3a8), 2, 0};
    for (void* l = in<void*>(doc, 0x268); l; l = in<void*>(l, 0x58)) in<void (*)(void*, void*, void*)>(l, 0x78)(&pile, l, desk);
    in<void*>(desk, 0x3d0) = before;
    if (pile.mixed) memcpy(out, pile.px, 8192);
    else for (int i = 0; i < 1024; ++i) memcpy(out + i * 4, &pile.paper, 8);
}

void to_screen(const uint16_t* p, uint32_t* to, int count) {
    for (int i = 0; i < count; ++i, p += 4) {
        const int bare = 16384 - std::min<int>(p[3], 16384);
        uint32_t c = 0;
        for (int k = 0; k < 3; ++k) c |= uint32_t(std::min(255, ((int(p[k]) + bare) * 255 + 8192) >> 14)) << (8 * k);
        to[i] = c;
    }
}

bool whole(void* doc, const Size& s, std::vector<uint32_t>* px) {
    px->assign(size_t(s.w) * size_t(s.h), 0xffffff);
    alignas(16) uint16_t t[4096];
    uint32_t c[1024];
    for (int y = 0; y < s.h; y += 32) for (int x = 0; x < s.w; x += 32) {
        tile(doc, s.level, x / 32, y / 32, t);
        to_screen(t, c, 1024);
        const int w = std::min(32, s.w - x), h = std::min(32, s.h - y);
        for (int r = 0; r < h; ++r) memcpy(&(*px)[size_t(y + r) * size_t(s.w) + size_t(x)], c + r * 32, size_t(w) * 4);
    }
    return true;
}
}  // namespace merged
