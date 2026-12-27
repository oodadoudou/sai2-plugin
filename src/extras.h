#pragma once
// The windows behind 「工具」 that stand on win.h, and the pen sound.
#include "win.h"

namespace extras {
win::Window& refs();            // reference pictures beside the canvas
win::Window& palette();         // the colours a picture is made of
win::Window& wall();            // what every filter would do, side by side
win::Window& slice();           // the picture cut into pieces
win::Window& goods();
win::Window& cards();           // in a ready-made setting: film, record, ticket ...
win::Window& flipbook();        // layers as frames, with onion skin
win::Window& sculpt();          // clay in three dimensions
void sculpt_unload();
#ifdef PLUGIN_DEV
std::wstring flip_write(const std::wstring& kind, const std::wstring& path, int longest, bool white, int rounds, int how = 0);
POINT flip_spot(int i);
std::wstring goods_write(const std::wstring& path, int w, int h, bool clear, bool round);
#endif
void before_unload();           // development builds: threads and helpers end
}  // namespace extras
