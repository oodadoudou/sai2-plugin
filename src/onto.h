#pragma once
#include <windows.h>
#include <stdint.h>
#include <functional>
#include <vector>

namespace onto {
enum How { TURN, SLIDE, LIGHT };
struct Place { HWND over = nullptr; POINT origin{}, right{}, down{}; };
struct Act {
    std::function<bool(int w, int h, bool quick, std::vector<uint32_t>* px)> paint;
    std::function<void(int how, float dx, float dy)> move;
    std::function<void(float by)> grow;
    std::function<void()> reset;
    std::function<void(bool keep)> done;
};
bool start(HWND owner, const Place& at, int w, int h, Act act);
bool open();
void stop(bool keep);
void unload();
}  // namespace onto
