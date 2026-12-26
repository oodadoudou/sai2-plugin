#pragma once
// ` held while dragging in a free transform: only the frame turns, the picture stays.
#include "tools.h"
namespace box {
void start(const ToolSettings* settings);   // SAI2's UI thread; patch::undo_all() takes it away again
}
