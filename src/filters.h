#pragma once
// Puts the plugin's filters into SAI2's own filter machinery: SAI2 shows the dialog and the
// preview, keeps to selection, locks and layer kinds, and makes one undo step. SAI's UI thread only.
#include <windows.h>

namespace filter_host {

enum Result { OPENED, NO_CANVAS, BUSY, FAILED };
bool ready();                   // a canvas is open and nothing modal is going on; any thread
Result open(int index);         // index for filters::filter()
Result open_live(int index, const int* values);     // the dialog of a live layer (live.h), with these settings
void stop();                    // development builds: leave nothing of ours behind

}  // namespace filter_host
