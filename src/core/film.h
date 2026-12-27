#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace film {
constexpr int MOST_HOLD = 120;

struct Cel { uint32_t id = 0; std::wstring name; int hold = 1; bool folder = false; uint64_t print = 0; };
struct Track {
    uint32_t id = 0;
    std::wstring name;
    std::vector<Cel> cels;
    int length() const;
    int at(int tick) const;
    int start(int cel) const;
};
int hold_of(const std::wstring& name, std::wstring* plain);
std::wstring with_hold(const std::wstring& plain, int hold);
bool is_track(const std::wstring& name);
std::wstring as_track(const std::wstring& name);
std::wstring next_name(const std::vector<std::wstring>& names);

int total(const std::vector<Track>& tracks);
struct Shot { std::vector<int> cel; int start = 0, ticks = 0; };
std::vector<Shot> shots(const std::vector<Track>& tracks);
enum Mode { LOOP, BACK_AND_FORTH, ONCE, MODES };
std::vector<int> order(int shots, int mode);
int delay(int from, int to, int fps);

enum Way { FLOW, SWING, BREATHE, FLOAT, SHAKE, BOUNCE, TURNING, FADE, BLINK, SLIDE, WAYS };
inline bool rooted(int way) { return way != SHAKE && way != TURNING && way != FADE && way != SLIDE; }
enum Ease { GENTLE, STEADY, SPRINGY, EASES };
float ease(int how, float t);
enum Side { BELOW, ABOVE, LEFT, RIGHT, SIDES };
struct Move { int way = FLOW; float much = 0.5f; int side = BELOW; float dx = -1.2f, dy = 0, grow = 1, angle = 0; bool fade = false, enter = true; int ease = GENTLE, pace = 1; };
struct Still { float t = 0; int hold = 1; };
std::vector<Still> stills(const Move& m, int count);
struct Box { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; bool empty() const { return x1 <= x0 || y1 <= y0; } };
struct Spot { float x, y; };
Spot source(const Move& m, const Box& b, float t, Spot to);
Spot target(const Move& m, const Box& b, float t, Spot from);
float strength(const Move& m, float t);
Box bounds(const uint16_t* px, int w, int h);
void warp(const uint16_t* px, int w, int h, const Box& b, const Move& m, float t, uint16_t* out);
void warp_rows(const uint16_t* px, int w, int h, const Box& b, const Move& m, float t, uint16_t* out, int from, int to);

std::string apng(const std::vector<std::string>& pngs, const std::vector<int>& ticks, int fps, int plays);
}  // namespace film
