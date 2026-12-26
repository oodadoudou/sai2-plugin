#pragma once
// Reading a layer's own pixels. SAI2's UI thread only.
#include <stdint.h>

namespace tiles {
struct Image {
    const uint8_t** state;
    const uint64_t **cell, **kept;      // kept: how it was before the free transform now open
    int x0, y0, x1, y1;                 // in tiles of 32 x 32
    void (*unpack)(void*, const void*, int);
};
bool of(void* layer, Image* t);         // false: not a plain picture of a known kind
bool read(const Image& t, int x, int y, uint16_t* out, bool kept = false);   // b, g, r, alpha up to 16384; false: empty
}  // namespace tiles
