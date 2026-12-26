#pragma once
// The window with the recorded actions. On the plugin's own thread.
namespace actions_ui {
void toggle();
bool open();
void refresh();             // any thread: something in actions:: changed
void look_changed();        // SAI2 got other colours
void close();
}  // namespace actions_ui
