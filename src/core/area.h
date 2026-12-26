#pragma once
// Filters that look at a pixel's surroundings: blurs and effects. No Windows calls, testable alone.
// They answer one 32 x 32 tile at a time, at the size the view shows; SAI2 asks from many threads.
#include <stdint.h>
#include <memory>
#include <vector>
#include "filters.h"

namespace filters {

// F4: b, g, r, alpha; colour multiplied by alpha; 1 = full
constexpr int TILE = 32;

// A layer as it was when the filter opened, and smaller copies, each half the size of the last.
struct Level {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;                 // in tiles
    std::vector<const uint16_t*> tile;                  // null: one colour, in flat
    std::vector<uint64_t> flat;
    std::vector<std::unique_ptr<uint16_t[]>> own;
    int left, top, right, bottom;                       // of the canvas, in this level's pixels
};
struct Source {
    enum { LEVELS = 9 };
    Level level[LEVELS];
    float full = 16384;                                 // the 16-bit value of an opaque alpha
    int width = 0, height = 0;                          // of the canvas
    const Source* cut = nullptr;                        // the same without what lies outside the selection
    F4 at(int l, int x, int y) const;                   // beyond the canvas edge: the edge
    F4 smooth(int l, float x, float y) const;           // between pixels; x, y in level l
    F4 sharp(float x, float y) const;                   // the same for level 0, crisper
    void smaller(int l);                                // makes level l from l - 1
};

// Fills 32 x 32 pixels from (x, y) in pixels of level l.
void run_area(const Filter& f, const Work& w, const Source& s, int l, int x, int y, uint16_t* out);

void blur(const Source& s, int l, int x, int y, int w, int h, float sigma, F4* out);     // sigma in pixels of level l

extern const Filter AREA[];
extern const int AREAS;
inline int total() { return COUNT + AREAS; }
int find(const char* id);                   // its number, or -1
inline const Filter& filter(int i) { return i < COUNT ? LIST[i] : AREA[i - COUNT]; }

}  // namespace filters
