#pragma once
// The liquify tool: its buttons in SAI2's filter dialog and the brush on the canvas.
#include <windows.h>
#include <functional>
#include "core/liquify.h"

namespace warp {
struct Host {
    const int* size;                // brush diameter in canvas pixels
    const int* power;               // 1..100
    int* inside;                    // 1: colours from outside the selection stay out
    std::function<void(int)> set_size;
    std::function<void(int)> changed;       // like a slider: 0 pressed, 1 moved, 2 let go
};
liquify::Field& field();
liquify::Box take_pending();        // what has to be drawn again since the last call; SAI2's preview thread asks
HWND open(HWND dialog, const RECT& rect, const Host& host);
void close();
}  // namespace warp
