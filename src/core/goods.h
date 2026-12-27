#pragma once
#include <stdint.h>
#include <vector>
#include "clay.h"

namespace goods {
using clay::V;
enum Stuff { PRINT, BODY, PAGES, STEEL, CLEAR, CLOTH, BRASS, PAPER, GLAZE, INKED, DARK, WOOD, STUFFS };
enum Kind { BADGE, BOOK, SOFT_BOOK, STAND, CHARM, ENVELOPE, TICKET, BOARD, POSTCARD, INSTANT, SCROLL, MUG, CUSHION, PHONE, FOLD, KINDS };
enum Crop { FILL, WHOLE, AROUND };
constexpr int SIZES = 4;
struct Size { float w, h; };
extern const Size SIZE[KINDS][SIZES];
int poses(int kind);

struct Point { V p, n; float u = 0, v = 0, stuff = 0; };
struct Fit { float w = 1, h = 1; bool whole = false; };
struct Thing {
    std::vector<Point> p;
    std::vector<uint32_t> tri, clear;
    Fit fit;
    bool hung = false, flat = false, round = false;
    float yaw = 0.4f, pitch = 0.16f;
};
struct Order { int kind = BADGE, size = 0, pose = 0, crop = FILL; };
Thing make(const Order& o, const uint32_t* px, int w, int h);

std::vector<uint8_t> lines(const uint32_t* px, int w, int h);
std::vector<uint8_t> like(const uint32_t* px, int w, int h, uint32_t color);

struct P2 { float x, y; };
struct Area { float x0, y0, x1, y1; };
std::vector<P2> outline(const uint32_t* px, int w, int h, float longest, float border, Area* art);
std::vector<uint32_t> fill(const std::vector<P2>& poly);
}  // namespace goods
