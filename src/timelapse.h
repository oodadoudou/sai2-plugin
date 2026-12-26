#pragma once
// Records how the picture comes about: after each step for undo a frame, taken while the pen rests.
#include <windows.h>
#include <string>
#include <vector>

namespace timelapse {
void start(bool on, int seconds);               // on the plugin's thread
void stop();                                    // SAI2's UI thread, before patch::undo_all
void set(bool on, int seconds);                 // at most one frame in that time
struct State { bool on = false; std::wstring file, trouble; int frames = 0; };     // file: the one that is being written
State state();
std::wstring folder();
struct Item { std::wstring path, name, art; int frames; int64_t first, last, bytes; };     // times: Unix ms
std::vector<Item> list();                       // reads every file: not on SAI2's thread. Newest first
void let_go(const std::wstring& path);          // stop writing there, so that it can be deleted; waits
}  // namespace timelapse
