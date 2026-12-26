#pragma once
// Brushes of other programs: what SAI2 can use of them. Photoshop .abr, Clip Studio .sut / .sutg, Procreate .brush / .brushset.
#include <stdint.h>
#include <functional>
#include <string>
#include <vector>

namespace brushes {
struct Gray { int w = 0, h = 0; std::vector<uint8_t> px; bool empty() const { return px.empty(); } };      // 255: full paint
struct Picture { int w = 0, h = 0; std::vector<uint32_t> argb; };      // straight alpha
using Decode = std::function<bool(const std::string& png, Picture* to)>;
struct Brush {
    std::wstring name, group;
    Gray tip, paper;
    double size = 50, min_size = 100;                   // pixels; % at no pressure
    double density = 100, min_density = 100;            // %
    double spacing = 25, angle = 0, angle_jitter = 0, size_jitter = 0, scatter = 0;     // %, degrees
    int follow = 0;                                     // the tip turns: 0 not, 1 with the stroke, 2 with the pen
    double hardness = 100;                              // for a round tip
    double mix = 0;                                     // % of the colour below
    double paper_strength = 0, paper_scale = 100;
    bool eraser = false;
};
// Null: read; or why not. What cannot be read of a single brush is left out.
const wchar_t* from_abr(const std::string& file, std::vector<Brush>* out);
const wchar_t* from_procreate(const std::string& file, const std::wstring& title, const Decode& png, std::vector<Brush>* out);
const wchar_t* from_csp(const std::wstring& path, const Decode& png, std::vector<Brush>* out);

constexpr int MOST_SIDE = 1024;                         // SAI2's limit
Gray fit(const Gray& g, bool square);                   // not larger than that; square: with empty edges, as tips need
std::string bmp(const Gray& g);
bool read_bmp(const std::string& file, Gray* g);        // the kinds SAI2 uses: 8 and 24 bits, not packed
std::string tool(const Brush& b, const std::string& tip_file, const std::string& paper_file);      // as SAI2 stores one; names in UTF-8
}  // namespace brushes
