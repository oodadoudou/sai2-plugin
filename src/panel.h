#pragma once
#include <windows.h>
#include <functional>
#include "store.h"

namespace panel {
struct Host {
    std::function<void(const Settings&)> apply;      // show these in SAI2; returns at once
    std::function<int()> scheme;                     // SAI2's own light/dark choice
    std::function<const uint32_t*(int)> official;    // its two colour tables
    ToolSettings* tools = nullptr;                   // which other features are offered
    std::function<void()> tools_changed;
};
void open(HWND owner, HINSTANCE module, const Host& host, Settings* settings);  // on the caller's thread
HWND window();
}  // namespace panel
