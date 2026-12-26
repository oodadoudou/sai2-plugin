#pragma once
// The drawing diary: a line in SAI2's status bar, and a window with the details when it is clicked.
#include <windows.h>

namespace stats {
void start();                   // on the plugin's thread
void place();                   // SAI2's window moved, or the setting changed
void toggle();                  // the window with the details
void look_changed();
void stop(bool closing);        // closing: SAI2 ends, only save
}  // namespace stats
