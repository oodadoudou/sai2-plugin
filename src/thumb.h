#pragma once
// A large picture of the layer the mouse rests on in SAI2's layer list: what is painted, cut to size, on white.
namespace thumb {
void start();           // on the plugin's thread
void enable(bool on);
void stop();
#ifdef PLUGIN_DEV
bool test(int layer);
#endif
}  // namespace thumb
