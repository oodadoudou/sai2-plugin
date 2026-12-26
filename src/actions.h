#pragma once
// Recording and playing actions inside SAI2. The window for them is in actions_ui.cpp.
#include <windows.h>
#include <functional>
#include <string>
#include <vector>
#include "core/action.h"

namespace actions {
void start(std::function<void()> changed);      // on the plugin's thread; changed: called on SAI2's thread, returns at once
void stop();                                    // SAI2's UI thread, before patch::undo_all
bool ready();                                   // recording works with this SAI2

// Any thread. The list belongs to this module; what the window shows is a copy.
std::vector<action::Action> all();
void set(const std::vector<action::Action>& list);      // also saves it
std::wstring describe(const action::Step& s);
std::wstring plain(std::wstring label);     // without the colon and what stands in brackets

struct State { bool recording, playing, can_undo; int which, step; std::wstring note; };
State state();
void record(int which);                         // new steps go to the end of this action; -1: stop
void play(int which, int from = 0);
bool run(const action::Step& s);                // SAI2's UI thread: a step of the plugin's own menu, recorded if that is on; LIVE without values asks
void halt();
void undo_last();                               // everything the last play did

// The keys of the actions; off while a new one is being chosen.
void keys(bool on);
}  // namespace actions
