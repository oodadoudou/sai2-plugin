#pragma once
#include "tools_ui.h"

namespace icon {
#define ICON(name, line) name,
enum Id : int {
#include "core/icons.inc"
    COUNT, NONE = -1
};
#undef ICON
void draw(Gdiplus::Graphics& g, Id id, const RECT& r, int size, uint32_t color);
void button(Gdiplus::Graphics& g, Id id, const RECT& r, int dpi, bool on = false, bool can = true, bool hover = false);
void tile(Gdiplus::Graphics& g, Id id, const wchar_t* name, const RECT& r, int dpi, bool on = false, bool can = true, bool hover = false);
Id of_filter(const char* id);
}
