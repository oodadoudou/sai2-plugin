#pragma once
// Brushes with a picture for a tip: a faint preview of it under the mouse, and a small cross in the middle.
#include <windows.h>

namespace cursor {
void start();               // on the plugin's thread
void enable(bool on);
bool show(POINT client);    // on SAI2's thread; false: this brush has no picture
void stop();
}  // namespace cursor
