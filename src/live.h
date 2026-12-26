#pragma once
// Live layers: an empty layer that changes how everything below it (or the layer below it) looks.
#include <windows.h>
#include "core/filters.h"

namespace live {
void start();
void stop();                                        // SAI2's UI thread, before patch::undo_all
bool add(int filter);                               // UI thread: makes the layer and opens its dialog
bool edit();                                        // UI thread: the dialog of the layer that is chosen
bool is_live();                                     // any thread: that layer is one of ours
void recolor();                                     // UI thread: the layer takes the drawing colours of now
// For its dialog:
void preview(const filters::Filter& f, const int* values);      // null: without it
void keep(const filters::Filter& f, const int* values);
}  // namespace live
