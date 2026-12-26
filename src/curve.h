#pragma once
// The curve graph inside SAI2's own filter dialog.
#include <windows.h>
#include <functional>

namespace curve {
struct Host {
    int* points;                            // filters::CURVES ints
    std::function<void(int)> changed;       // 0 pressed, 1 moved, 2 let go
};
// A child window over rect of the dialog, on the dialog's thread; it goes away with the dialog.
HWND open(HWND dialog, const RECT& rect, HINSTANCE module, const Host& host);
void histogram(const unsigned (*counts)[256]);     // any thread: red, green, blue
void close();
}  // namespace curve
