#pragma once
// Between the canvas window and the picture, and a round outline that follows the mouse there.
#include <windows.h>

namespace view {
void* doc();                                            // the canvas being worked on, or null
HWND window();                                          // the window it is shown in, or null
bool to_canvas(POINT client, float* x, float* y);       // in canvas pixels, whatever the zoom, turn and flip
bool to_client(float x, float y, POINT* client);
bool matrix(double* m);                                 // canvas steps of one screen pixel to the right, and of one down
float zoom();                                           // screen pixels per canvas pixel; 0: no canvas
int modifiers();                                        // as SAI2 sees them: 1 shift, 2 ctrl, 4 alt, 8 space

bool front();                                           // SAI2 or a window of ours is in front
// For timers on any thread: is it worth waking SAI2? Yes when the mouse moved or a button changed, every nth time
// otherwise, once more after SAI2 went to the back, and not at all while it stays there.
struct Pulse { POINT was; int quiet; bool down; bool due(int nth); };
bool resting(HWND target, POINT* screen);                // the mouse is over it, no button down, SAI2 in front and no filter or window of its own open
void ring(HWND over, POINT client, float radius);       // screen pixels; clipped to that window
void ring_off();
void close();
}  // namespace view
