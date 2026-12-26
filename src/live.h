#pragma once
// Live layers: an empty layer that changes how everything below it (or the layer below it) looks.
#include <windows.h>
#include "core/filters.h"

namespace live {
void start();
void stop();                                        // SAI2's UI thread, before patch::undo_all
bool add(int filter, const int* values = nullptr);  // UI thread: makes the layer; without values it opens its dialog
bool edit();                                        // UI thread: the dialog of the layer that is chosen
void redraw();                                      // UI thread: all of the canvas
bool set(int filter, const int* values);            // UI thread: other settings for the layer that is chosen, if it is of that kind
bool now(int* filter, int* values);                 // UI thread: those it has
bool is_live();                                     // any thread: that layer is one of ours
void recolor();                                     // UI thread: the layer takes the drawing colours of now
// What of the picture changed since this was last asked, in canvas pixels; false: nothing that is known of. UI thread.
bool changed_part(void* doc, RECT* r);
// For its dialog:
void preview(const filters::Filter& f, const int* values);      // null: without it
void keep(const filters::Filter& f, const int* values);
}  // namespace live
