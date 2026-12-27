#pragma once
// The colour window and the grey previews. They only look at SAI2; the one thing they change is
// the drawing colour, the same way a click on SAI2's own palette does.
#include <windows.h>
#include <stdint.h>
#include <functional>

struct ToolSettings {
    bool picker_button = true, gray_button = true, filter_button = true, more_button = true, output_button = true;  // what the menu row offers
    int wheel = 2;              // 0 square, 1 triangle, 2 constant lightness
    int groups = 1 | 4;         // sliders shown: 1 HSV, 2 RGB, 4 LCH
    bool mixing = true;
    int mix_way = 0;            // pigment::Way
    int clay_style = 0, clay_edge = 50, clay_soft = 0, clay_dark = 45, clay_weight = 50, clay_inner = 30, clay_mild = 0, clay_shade = 0x3a3264;
    bool clay_ink = false, clay_cast = true;
    int clay_between = 5;
    bool clay_ease = true, clay_loop = true, clay_camera = false;
    int film_fps = 12, film_mode = 0, film_before = 1, film_after = 1;
    bool film_onion = true, film_alone = true;
    int gray_how = 0;           // color::Gray
    bool diary_strip = true;    // the drawing diary in the status bar
    bool tip_cursor = true;     // the brush picture under the mouse
    bool big_thumb = true;      // a large picture of the layer the mouse rests on
    bool snap_turn = true;      // Shift while turning the view
    bool pick_unlocked = false; // merged colour without locked layers
    bool erase_locked = false;  // rub out although transparency is locked
    bool snap_move = false;     // a layer being moved stops at the middle and the edges of the canvas
    bool solo = true;           // only the layer the mouse is held on
    bool turn_frame = true;     // ` while dragging in a free transform
    RECT picker{}, gray{}, diary{}, actions{}, reels{}, brushes{};      // last place and size, empty: not opened yet
    enum { REFS, PALETTE, WALL, SLICE, MOCK, FRAMES_, CARDS, SCULPT, SLOTS };
    RECT place[SLOTS]{};        // of the windows built on win.h
    bool pen_sound = false;     // a pencil on paper
    int pen_volume = 40, pen_kind = 0;
    bool reel_on = false;       // time-lapse recording
    int reel_every = 2;         // seconds between two frames at least
};

namespace tools {
struct Host {
    HWND owner = nullptr;
    std::function<uint32_t()> color;            // SAI2's drawing colour, 0x00RRGGBB
    std::function<uint32_t()> second;           // the background colour
    std::function<void(uint32_t)> set_color;    // returns at once
    std::function<uint32_t(int)> look;          // colour of a theme::Role, to match SAI2
    std::function<HWND()> canvas;               // the window the drawing is shown in, or null
    std::function<void()> changed;              // a window opened or closed
};
void init(HINSTANCE module, const Host& host, ToolSettings* settings);   // on the thread that runs them
void toggle_picker();
void toggle_gray();             // the small window
void toggle_overlay();          // the whole canvas
bool picker_open();
bool gray_open();
bool overlay_open();
void set_gray(int how);
void look_changed();            // SAI2 got other colours
void close_all();
}  // namespace tools
