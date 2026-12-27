#pragma once
// Puts colours and the interface font into the running SAI2.
#include <stdint.h>
#include <string>
#include "sai.h"

namespace engine {

using Table = uint32_t[sai::COLORS];

void start();                                   // remembers the official tables
const uint32_t* official(int scheme);
int scheme();                                   // the official light/dark choice right now
bool write_table(int scheme, const uint32_t* colors);  // before SAI's window exists: enough
void set_font(const std::wstring& face, bool pixel);        // empty: SAI's own
void refresh();                                 // SAI's UI thread only: rebuild and repaint
void stop();                                    // undo the font hook
#ifdef PLUGIN_DEV
void fake_mouse(HWND window, int x, int y);      // null: the real one again
HWND fake_at(POINT* screen);
void fake_keys(const int* four);                // virtual keys SAI2 is to believe are down, 0 for none
#endif
bool key_down(int vk);                           // right now, wherever the keyboard focus is
uint32_t second_color();
uint32_t draw_color();                          // SAI2's foreground colour, 0x00RRGGBB, any thread
void set_draw_color(uint32_t rgb);              // SAI's UI thread only
HWND canvas(HWND main_window);                  // the view the drawing is shown in, or null
int ui_dpi(HWND window);                        // the scale SAI2 draws this window at

}  // namespace engine
