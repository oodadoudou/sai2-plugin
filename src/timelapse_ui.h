#pragma once
// The window for time-lapse recordings: on and off, looking at them, making films. On the plugin's own thread.
namespace timelapse_ui {
void toggle();
bool open();
void look_changed();
void close();
}  // namespace timelapse_ui
