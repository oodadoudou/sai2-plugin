#pragma once
// The filters worked on the canvas: liquify with its brush, the eraser for several layers, the path blur with its lines, the speech bubble.
// Their buttons sit in SAI2's filter dialog.
#include <windows.h>
#include <functional>
#include "core/flow.h"
#include "core/liquify.h"

namespace warp {
struct Host {
    const int* size;                // brush diameter in canvas pixels
    const int* power;               // 1..100
    int* inside;                    // 1: colours from outside the selection stay out. The eraser: how hard, 0..100
    enum Kind { BRUSH, LINES, BUBBLE, RUB } kind;       // only the brush and the eraser have a size and power
    int* box;                       // the bubble: filters::VALUES and what follows
    const int* shape;               // the bubble: its number
    std::function<void(int)> style;
    std::function<void(int)> set_size;
    std::function<void(int)> changed;       // like a slider: 0 pressed, 1 moved, 2 let go
};
liquify::Field& field();
flow::Flow& lines();
liquify::Box take_pending();        // what has to be drawn again since the last call; SAI2's preview thread asks
HWND open(HWND dialog, const RECT& rect, const Host& host);
void close();
}  // namespace warp
