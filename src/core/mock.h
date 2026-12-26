#pragma once
// Shows a picture printed on a thing: cup, cushion, badge, phone case, acrylic stand, framed print.
// No Windows calls, testable alone.
#include <stdint.h>

namespace mock {
enum Kind { MUG, CUSHION, BADGE, PHONE, STAND, FRAMED, KINDS };
struct Shot {
    int kind = MUG;
    float yaw = 0.5f, pitch = 0.25f, zoom = 1;      // radians
    uint32_t color = 0xf4f4f2;                      // of the thing itself
    uint32_t back = 0xd9dde2;
};
// Rows [from, to) of a w x h picture, 0x00RRGGBB; any number of threads at once. px: 0xAARRGGBB. fine: 4 rays a pixel.
void render(const Shot& s, const uint32_t* px, int pw, int ph, int w, int h, int from, int to, bool fine, uint32_t* out);
}  // namespace mock
