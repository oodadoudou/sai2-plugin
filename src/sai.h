#pragma once
// Everything that depends on one exact SAI2 build. Build detection and the .text hash follow
// SAI2-RefBoard (MIT, (c) 2026 lebepoho-design; docs/LICENSE-SAI2-RefBoard.txt).
#include <windows.h>
#include <stdint.h>

namespace sai {

constexpr int COLORS = 306;             // entries of one colour table, [0] is the count
constexpr int FIRST_COLOR = 2;          // [0] count, [1] a constant
enum Scheme { LIGHT = 0, DARK = 1 };

struct Host {
    const char* name;
    uint64_t text_fnv;                  // FNV-1a 64 of .text in the sai2.exe file
    uintptr_t table[2];                 // colour tables, light and dark: uint32 0x00RRGGBB
    uintptr_t table_ptrs;               // the two pointers to them
    uintptr_t scheme;                   // int: the official light/dark choice
    uintptr_t ui_scale;                 // int: dpi of the interface, 0 = automatic
    uintptr_t skins_head, skins_tail;   // list of built skins, one per scheme
    uintptr_t restyle;                  // void(int ui_scale): every window looks its style up again
    uintptr_t skin_free;                // void(Skin*): fonts, tinted icons and the skin itself
    uintptr_t skin_fonts[2];            // the function that makes a skin's fonts, start and end
    uintptr_t draw_color;               // uint32 0xAARRGGBB: the foreground colour
    uintptr_t set_draw_color;           // void(uint64 of four 16-bit b, g, r, 0): what a palette click calls
    int canvas_id;                      // control id of the area the canvas views lie in
};
extern const Host* host;                // null: unknown build, the plugin does nothing
extern uintptr_t base;

bool text_hash(const wchar_t* path, uint64_t* out);
const Host* host_for_text(uint64_t fnv);
bool detect();                          // sets base and host; also checks the tables in memory

template <class T> T& at(uintptr_t rva) { return *reinterpret_cast<T*>(base + rva); }

}  // namespace sai
