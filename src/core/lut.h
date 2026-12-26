#pragma once
// Colour tables from .cube files and gradients from .grd files. No Windows calls, testable alone.
#include <stdint.h>
#include <string>
#include <vector>

namespace filters {
struct Lut {
    int n1 = 0, n3 = 0;             // size of the one- and the three-dimensional table, 0: none
    float lo[3] = {0, 0, 0}, hi[3] = {1, 1, 1};
    std::vector<float> one, cube;   // r, g, b; red changes fastest
    void apply(float* rgb) const;
};
const wchar_t* parse_cube(const std::string& text, Lut* out);       // null: fine, else what is wrong with the file

struct Stop { float at, rgb[3], middle; };                          // 0..1; middle: where halfway to the next stop lies
struct Gradient { std::wstring name; std::vector<Stop> stops; };
void gradient_table(const Gradient& g, float (*out)[1025]);         // r, g, b
std::vector<Gradient> parse_grd(const std::string& bytes);          // empty: not readable; colours only, no transparency
std::string gradient_lines(const std::vector<Gradient>& all);       // the plugin's own text format
std::vector<Gradient> parse_gradient_lines(const std::string& text);
const std::vector<Gradient>& own_gradients();

// What the next opened filter works with. Set on SAI2's UI thread before it opens, stays while it is open.
extern Lut lut_now;
extern float gradient_now[3][1025];
std::string to_utf8(const std::wstring& s);
std::wstring from_utf8(const std::string& s);
}  // namespace filters
