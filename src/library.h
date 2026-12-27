#pragma once
// Colour tables and gradients the user keeps: which one a filter works with.
#include <windows.h>
#include "board.h"
#include "core/lut.h"

namespace library {
void open_lut(HWND owner);                      // asks for a .cube file, then opens the filter
board::Parts gradients(int first_id);           // built-in, the user's own, and bringing in more
void use(const filters::Gradient& g);            // opens the filter with this one
void gradient_chosen(HWND owner, int which);    // which: id minus first_id
}  // namespace library
