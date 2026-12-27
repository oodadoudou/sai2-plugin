#pragma once
// Everything that depends on one exact SAI2 build. Build detection and the .text hash follow
// SAI2-RefBoard (MIT, (c) 2026 lebepoho-design; licenses/SAI2-RefBoard.txt).
#include <windows.h>
#include <stdint.h>

namespace sai {

constexpr int COLORS = 306;             // entries of one colour table, [0] is the count
constexpr int FIRST_COLOR = 2;          // [0] count, [1] a constant
enum Scheme { LIGHT = 0, DARK = 1 };

struct Filters {                        // SAI2's own filter machinery, and the pieces of its dialogs
    uintptr_t create, show, close, leave;   // Object*(Desc*, void* params), int(Object*), void(Object*, bool keep), void(int how): 1 is OK, 2 is Cancel; also ends the mode
    uintptr_t app, doc, busy, current;  // the program, the open canvas, something modal is going on, the filter that is open
    uintptr_t texts, skin;              // table of texts for ids 0x1xxxx (null), the default skin
    uintptr_t rows, grid, column, row, gap, label, slider, set_slider;
    uintptr_t owner;                    // the params a dialog belongs to
    uintptr_t changed[3];               // a slider was pressed, moved, let go
    uintptr_t page;                     // void**(list, page): 512 entries of a long list
    uintptr_t fill_in;                  // void(doc, int how, list): 1 = these layers may show paint where they had none
    uintptr_t stale;                    // void(doc, const RECT*, int level, int bits): 0xe0 = draw these tiles again
};

struct Edits {                          // the steps SAI2's layer commands are made of; all but run are for its worker thread
    uintptr_t run;                      // int(void (*work)(Task*), doc, void* arg): UI thread, waits until it is done
    uintptr_t settle;                   // void(doc)
    uintptr_t step, step_name;          // void(doc, int what, bool), void(doc, const wchar_t*): one entry of the undo list
    uintptr_t add_layer, make_current;  // Layer*(doc, NewLayer*), void(doc, Layer*)
    uintptr_t change;                   // Change*(doc, Layer*, int kind): 2 = its pixels
    uintptr_t flatten;                  // void(doc, Layer*, Change*, RECT*): writes what the canvas shows into the layer
    uintptr_t changed;                  // void(Change*, doc, Layer*)
    uintptr_t finish[5];                // void(doc), in this order: rebuild lists and redraw
    uintptr_t open_tile, close_tile;    // uint8(void** tile, uint64_t* flat, uint8 state, bool write, uint64, pool, int level): room of its own for one tile; uint8(int level, pool, uint8 state, void** tile): done with it
    uintptr_t mark;                     // void(Change*, doc, Layer*, const RECT*): this part of the layer was written
    uintptr_t reshape;                  // void(doc, Change*): UI thread; canvas size, image size, crop, turn
};

struct Deep {                           // places inside SAI2's own tools
    uintptr_t turn_slot, turn, set_angle; int angle;    // void(view): the mouse moved while turning; void(view, 1/65536 turns)
    uintptr_t turn_keys[2];                 // in SAI2's tables of what a click does: turning (5), and beside it the same with Shift (0: nothing)
    // Sites are the 4 bytes that say where SAI2 calls to, or takes the address of.
    uintptr_t pick_site, pick;              // bool(doc, x, y, uint16_t out[4]): the merged colour
    uintptr_t begin_sites[2], stroke_begin; // int(job)
    uintptr_t end_sites[6], stroke_end;     // void(stroke): it was given up
    uintptr_t keep_sites[2], stroke_keep;   // void(job): it is finished
    uintptr_t grab_site, grab;              // int(void* job, view, uint64 two int32 where): a layer begins to be moved
    uintptr_t carry_sites[2], carry;        // int(void* job, uint64 two int32 where): on to there
};

// Free transform: the frame, and what SAI2 does with it.
struct Box {
    uintptr_t tool;                     // Tool*: the one that holds the transform; the brush in use while it is open
    uintptr_t begin_slot, begin;        // void(view): a drag on the canvas begins
    uintptr_t move_slot, move;          // void(view)
    uintptr_t settle[3];                // void(shape) twice, void(copy, shape): after its corners changed
    uintptr_t queue, redraw;            // void*; int(queue, view, tool, 0): paints it if something changed
    uintptr_t push_site, push;          // void(list, step): one more step for undo inside the transform
    uintptr_t restore_site, restore;    // int(step, frame): back to such a step
};

struct Live {                           // how the picture is put together from the layers
    uintptr_t mix_sites[9], set_mix;        // void(layer, plain, masked): picks the function that mixes a layer in
    uintptr_t stale_sites[9];               // calls of filters.stale
    uintptr_t spread_sites[10], spread;     // void(doc, RECT*): the part that changed, on to the smaller pictures
    uintptr_t open_pile;                    // void(layer, pile): the tile that is being put together gets its memory
    uintptr_t add_above;                    // Layer*(doc, layer below it, layer to copy the name from, const RECT*, int kind, int how): 1 = also its clipping
    uintptr_t set_name, note_name, rename;  // int(layer, const wchar_t*, int number); void(doc, layer, 1, 0x18 before or 0x19 after); work for edits.run: with an undo step
    uintptr_t desk;                         // where the UI thread puts a picture together: a pointer to its work space
    uintptr_t canvases;                     // the first open canvas; +0 of one leads to the next
    uintptr_t to_draw[2], sessions, no_tasks;
};

struct Film {                           // showing, moving and wrapping whole layers
    uintptr_t gather, gather_all;           // int(list doc+0x2c8, layer, 0); int(list, doc, 0x1ff8): the layers that are chosen
    uintptr_t move;                         // void(doc, layer beside, int how): those gathered go above 0, below 1, into 2
    uintptr_t add_beside;                   // Layer*(doc, layer below it, NewLayer*)
    uintptr_t saved_mark, panel;            // void(doc): after what shows was changed
};

struct Act {                            // recorded actions
    uintptr_t dispatch_sites[27], dispatch; // int64(int command, void* from): what menus and keys do
    uintptr_t close_site;                   // OK and Cancel of a filter dialog jump to filters.close here
    uintptr_t set_property;                 // work for edits.run, arg {0, 0, which, value}: opacity, mode, locks of the chosen layers
    uintptr_t quiet_run, go_to;             // like edits.run without an undo step; its work, arg {layer id, 0}: chooses that layer
    uintptr_t text;                         // const wchar_t*(int id)
    uintptr_t mode_names;                   // text id of each blend mode
};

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
    int status_id;                      // control id of the hint line in the status bar
    int layer_list;                     // control id of the layer list
    uintptr_t tool;                     // Tool*: the brush in use; +0xc8 its name
    uintptr_t modifiers;                // int: 1 shift, 2 ctrl, 4 alt, 8 space
    Filters filters;
    Edits edits;
    Deep deep;
    Box box;
    Live live;
    Act act;
    Film film;
};
extern const Host* host;                // null: unknown build, the plugin does nothing
extern uintptr_t base;

bool text_hash(const wchar_t* path, uint64_t* out);
const Host* host_for_text(uint64_t fnv);
bool detect();                          // sets base and host; also checks the tables in memory

template <class T> T& at(uintptr_t rva) { return *reinterpret_cast<T*>(base + rva); }

}  // namespace sai
