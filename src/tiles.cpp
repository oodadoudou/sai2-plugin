#include "tiles.h"
#include <string.h>

namespace tiles {
namespace {
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
}  // namespace

bool of(void* layer, Image* t) {
    void* image = in<void*>(layer, 0xf0);
    if (!image || in<int>(layer, 0x204) != 4) return false;
    t->state = in<const uint8_t**>(image, 0);
    t->cell = in<const uint64_t**>(image, 8);
    t->kept = in<const uint64_t**>(image, 0x60);
    t->x0 = in<int>(image, 0x20); t->y0 = in<int>(image, 0x24); t->x1 = in<int>(image, 0x28); t->y1 = in<int>(image, 0x2c);
    t->unpack = in<uint8_t>(layer, 0x208) == 1 ? reinterpret_cast<void (*)(void*, const void*, int)>(in<uintptr_t>(in<void*>(layer, 0x18), 0x338)) : nullptr;
    return in<uint8_t>(layer, 0x208) <= 1;
}

bool read(const Image& t, int x, int y, uint16_t* out, bool kept) {
    if (kept && !t.kept) return false;
    const int s = t.state[y][x] >> (kept ? 2 : 0);
    const uint64_t c = (kept ? t.kept : t.cell)[y][x];
    if (s & 1) { if (t.unpack) t.unpack(out, reinterpret_cast<const void*>(c), 1024); else memcpy(out, reinterpret_cast<const void*>(c), 8192); return true; }
    if (!(s & 2) || !c) return false;
    alignas(16) uint64_t flat[2] = {c, 0}, px[2] = {};
    if (t.unpack) t.unpack(px, flat, 1); else px[0] = flat[0];
    for (int i = 0; i < 1024; ++i) memcpy(out + i * 4, px, 8);
    return px[0] != 0;
}
}  // namespace tiles
