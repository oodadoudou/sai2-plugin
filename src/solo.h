#pragma once
// While the mouse is held still on a layer in the list, only that layer (or group) is shown.
// Nothing in the picture is changed: the others are just not drawn.
#include "tools.h"

namespace solo {
void start(const ToolSettings* settings);   // the plugin's thread, both
void stop();
bool now();                                 // some layers are being left out; any thread
#ifdef PLUGIN_DEV
bool test(int id);                          // UI thread: this layer alone; -1: all again
#endif
}  // namespace solo
