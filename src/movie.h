#pragma once
// A recording as an MP4 file, with the H.264 encoder that is part of Windows. Any thread of its own.
#include <functional>
#include <string>
#include "core/reel.h"

namespace movie {
struct Way {
    double seconds = 0;             // how long it shall take; 0: every frame once
    double hold = 2;                // the finished picture stays that long
    int longest = 1920;             // the longer side, in pixels
    int shape = 0;                  // 0 as the picture, 1 1:1, 2 16:9, 3 9:16: the rest is white
    std::wstring mark;              // small text in the corner
};
constexpr int FPS = 30;
struct Strip { int w = 0, h = 0, fps = 12, count = 0; std::function<const uint32_t*(int)> frame; };      // even sizes; frame: null when it is the same as before
const wchar_t* write(const std::wstring& path, const Strip& strip);
void size_of(const reel::Reader& r, const Way& way, int* w, int* h);        // even numbers
int length_of(int frames, const Way& way);                                  // in frames of the film
int source_of(int i, int frames, const Way& way);                           // which recorded one is shown then
// step: how far it is, 0 to 1; false stops it. Null: done; or what went wrong. A stopped or failed file is removed.
const wchar_t* write(const std::wstring& path, reel::Reader& r, const Way& way, std::function<bool(double)> step);
}  // namespace movie
