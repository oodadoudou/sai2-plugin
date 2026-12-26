#pragma once
// A quiet pen sound while a brush stroke is being drawn.
namespace sound {
void set(bool on, int kind, int volume);        // volume 0..100; on the plugin's thread
void stop();
}  // namespace sound
