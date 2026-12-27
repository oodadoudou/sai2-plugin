#pragma once
// The arithmetic of the plugin's filters. No Windows calls, testable alone.
// Pixels are SAI2's: four 16-bit channels b, g, r, alpha, colour multiplied by alpha, sRGB curve.
#include <stdint.h>

namespace filters {

constexpr int SLIDERS = 6, VALUES = SLIDERS + 2;     // the last two: drawing and background colour, 0x00RRGGBB
constexpr int CHANNELS = 4, KNOTS = 10, CURVES = CHANNELS * (1 + KNOTS), ALL = VALUES + CURVES;    // curves: how many points, then x << 8 | y; all, red, green, blue
struct Slider { const wchar_t* label; int min, start, max; };

struct Source;
}
namespace liquify { class Field; }
namespace flow { class Flow; }
namespace filters {
typedef float F4 __attribute__((vector_size(16)));
struct Work {                       // what one setting of the sliders works out to
    int v[ALL];
    bool same;                      // these settings change nothing: pixels are copied
    float f[12];
    float curve[4097];
    float tone[3][1025];
    const liquify::Field* field;        // for the one filter that is worked with the brush
    const flow::Flow* flow;             // for the one with lines drawn on the canvas
};

struct Filter {
    const wchar_t *menu, *title;
    const char* id;
    int count;
    Slider slider[SLIDERS];
    void (*prepare)(Work& w);       // v is set, fill in the rest
    void (*color)(const Work& w, float* rgb);       // one colour, 0..1 in and out, alpha is left alone
    void (*area)(const Work& w, const Source& s, int level, int x, int y, F4* out) = nullptr;     // or: a tile from its surroundings
    int group = 0;                  // which part of the menu
    enum Panel { NONE, CURVE, LIQUIFY, LINES, BUBBLE, RUB } panel = NONE;       // a window of our own above the sliders
    bool cut = false;               // also wants the layer without what lies outside the selection
    bool draws = false;
};
extern const Filter LIST[];     // the pixel by pixel ones; area.h has the others
extern const int COUNT;

void prepare(const Filter& f, Work& w);
// A smooth line through the points of one channel: out[0..n] for 0..1.
void curve_table(const int* channel, float* out, int n);
void curve_reset(int* channel);
bool curve_is_straight(const int* channel);
// Any number of threads at once. dst may be src.
void run(const Filter& f, const Work& w, int count, uint16_t* dst, const uint16_t* src);

}  // namespace filters
