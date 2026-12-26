#pragma once
// Changes to the picture built from SAI2's own steps, so that each is one step for undo.
#include <windows.h>

namespace edits {
bool ready();                       // SAI's UI thread: a canvas is open and nothing else is going on
bool stamp_visible();               // a new layer with everything that shows
}  // namespace edits
