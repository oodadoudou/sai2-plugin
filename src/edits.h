#pragma once
// Changes to the picture built from SAI2's own steps, so that each is one step for undo.
#include <windows.h>
#include <stdint.h>
#include <vector>

namespace edits {
bool ready();                       // SAI's UI thread: a canvas is open and nothing else is going on
bool stamp_visible();               // a new layer with everything that shows
// A new layer with this picture on it: b, g, r, alpha up to 16384, colour multiplied by alpha, w x h must be the canvas.
bool new_layer(const wchar_t* name, const std::vector<uint16_t>& px, int w, int h);
struct Fresh { const wchar_t* name; std::vector<uint16_t> px; };
bool new_layers(const wchar_t* step, const std::vector<Fresh>& layers, int w, int h);
bool canvas_size(int* w, int* h);
bool resize_canvas(int x, int y, int w, int h);     // x, y: the new top left corner, in the old canvas; one undo step
}  // namespace edits
