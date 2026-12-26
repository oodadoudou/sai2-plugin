#pragma once
// Changes to how SAI2's own tools behave. Only its running copy is touched, never a file.
#include "tools.h"

namespace deep {
void start(const ToolSettings* settings);    // on the plugin's thread
void stop();
bool drawing();                              // a brush stroke is under way; any thread
}  // namespace deep
