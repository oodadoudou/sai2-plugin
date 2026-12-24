#pragma once
// Runs work on SAI2's own UI thread.
#include <windows.h>
#include <functional>

namespace bridge {
bool open(HWND main_window);                 // from any other thread
void post(std::function<void()> work);       // runs later on the UI thread
bool run(std::function<void()> work, DWORD timeout_ms = 10000);  // waits; false: not done in time
void close();
HWND find_main_window();                     // SAI2's main window in this process, or null
}  // namespace bridge
