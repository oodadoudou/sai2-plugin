#pragma once
// The window for brushes and their groups: rename many, sort, bring in from other programs, hand out. On the plugin's own thread.
namespace brushes_ui {
void toggle();
bool open();
void look_changed();
void close();
}  // namespace brushes_ui
