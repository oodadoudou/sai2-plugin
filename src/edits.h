#pragma once
// Changes to the picture built from SAI2's own steps, so that each is one step for undo.
#include <windows.h>

namespace edits {
bool ready();                       // SAI's UI thread: a canvas is open and nothing else is going on
bool stamp_visible();               // a new layer with everything that shows
bool canvas_size(int* w, int* h);
bool resize_canvas(int x, int y, int w, int h);     // x, y: the new top left corner, in the old canvas; one undo step
}  // namespace edits
