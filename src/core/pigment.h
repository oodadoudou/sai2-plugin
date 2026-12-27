#pragma once
#include <stdint.h>

namespace pigment {

enum Way { OIL, WATER, INK, LIGHT, EVEN, WAYS };
uint32_t mix(uint32_t from, uint32_t to, double t, int way);

}  // namespace pigment
