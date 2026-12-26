#pragma once
// The arithmetic of the plugin's filters. No Windows calls, testable alone.
// Pixels are SAI2's: four 16-bit channels b, g, r, alpha, colour multiplied by alpha, sRGB curve.
#include <stdint.h>

namespace filters {

constexpr int SLIDERS = 6, VALUES = SLIDERS + 2;     // the last two: drawing and background colour, 0x00RRGGBB
struct Slider { const wchar_t* label; int min, start, max; };

struct Source;
typedef float F4 __attribute__((vector_size(16)));
struct Work {                       // what one setting of the sliders works out to
    int v[VALUES];
    bool same;                      // these settings change nothing: pixels are copied
    float f[12];
    float curve[4097];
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
};
extern const Filter LIST[];     // the pixel by pixel ones; area.h has the others
extern const int COUNT;

void prepare(const Filter& f, Work& w);
// Any number of threads at once. dst may be src.
void run(const Filter& f, const Work& w, int count, uint16_t* dst, const uint16_t* src);

}  // namespace filters
