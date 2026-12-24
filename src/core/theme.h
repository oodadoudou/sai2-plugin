#pragma once
// Themes: a colour per role, turned into SAI2's full colour table. No Windows calls, testable alone.
#include <stdint.h>
#include <string>
#include <vector>

namespace theme {

constexpr int COLORS = 306;

enum Role {
    CANVAS, PANEL, WINDOW, FIELD, TEXT, TEXT_DISABLED, BUTTON, BUTTON_TEXT, SELECTED, HOVER,
    SLIDER, BORDER, TITLE, TITLE_TEXT, ACCENT, ROLE_COUNT
};
struct RoleInfo {
    const char* key;          // in preset files, never change
    const wchar_t* label;     // in the panel
    int base;                 // table entry that shows this role's colour exactly
    int parent;               // while this role is not set it follows that one; -1: stays official
    std::vector<int> members; // entries that follow it, keeping their difference to the base
};
const RoleInfo& role(int r);

struct Theme {
    std::wstring name;
    int base = 0;                       // 0: built on the official light table, 1: on the dark one
    uint32_t color[ROLE_COUNT] = {};    // 0x00RRGGBB
    bool set[ROLE_COUNT] = {};          // false: the official colour
    std::wstring font;                  // the interface font it is made for; empty: SAI2's own
    bool mono = false;                  // no colour anywhere in the interface but what the roles set
    bool pixel = false;                 // draw that font without smoothing
    bool operator==(const Theme& o) const;
};

// The colour a role has: its own, one that follows its parent, or the official one.
uint32_t color_of(const Theme& t, int role, const uint32_t* official_base);
void build_table(const Theme& t, const uint32_t* official_base, uint32_t* out);
// Pure black and white have broken colour tools for SAI before: keep one step away.
uint32_t safe_color(uint32_t rgb);
double contrast(uint32_t a, uint32_t b);  // WCAG, 1..21

void rgb_to_hsv(uint32_t rgb, double* h, double* s, double* v);  // h 0..360, s and v 0..1
uint32_t hsv_to_rgb(double h, double s, double v);
bool parse_hex(const std::wstring& text, uint32_t* rgb);         // #RRGGBB, RRGGBB, #RGB
std::wstring to_hex(uint32_t rgb);

std::string serialize(const Theme& t);                           // UTF-8 text
bool parse(const std::string& text, Theme* out, std::wstring* error);
const std::vector<Theme>& builtin();

std::string utf8(const std::wstring& s);
std::wstring wide(const std::string& s);

}  // namespace theme
