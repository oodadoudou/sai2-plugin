#pragma once
// A layer that is being moved stops where its middle or its edges meet those of the canvas.
#include "tools.h"

namespace center {
void start(const ToolSettings* settings);   // SAI2's UI thread, both
void stop();
}  // namespace center
