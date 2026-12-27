#pragma once
// Writes moving GIF files. No Windows calls, testable alone.
#include <stdint.h>
#include <string>
#include <vector>

namespace gif {
struct Frame { const uint32_t* px; int hundredths; };       // 0xAARRGGBB; less than half opaque: see-through
std::string make(int w, int h, const std::vector<Frame>& frames, int rounds = 0);      // rounds 0: for ever
}  // namespace gif
