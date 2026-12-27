#pragma once
// The picture as the canvas shows it, all layers together. SAI2's UI thread only, while nothing else is going on.
#include <windows.h>
#include <stdint.h>
#include <vector>

namespace merged {
struct Size { int level, w, h; };               // level: halved so many times
Size fit(void* doc, int longest);               // the largest one whose longer side is no longer than that; level 0 to 5
bool calm();
// One tile of 32 x 32: b, g, r, alpha up to 16384, colour multiplied by alpha, as SAI2 keeps it.
void tile(void* doc, int level, int tx, int ty, uint16_t* out, bool bare = false);     // bare: without the paper
void to_screen(const uint16_t* from, uint32_t* to, int count);      // over white, 0x00RRGGBB
bool whole(void* doc, const Size& s, std::vector<uint32_t>* px);    // all of it at once
}  // namespace merged
