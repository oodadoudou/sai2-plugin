#pragma once
// Recorded actions: what a step is, and the text file they are kept in.
#include <stdint.h>
#include <string>
#include <vector>
#include "filters.h"

namespace action {

struct Step {
    enum Kind { COMMAND, OWN, FILTER, PROPERTY, STAMP, LIVE, RELIVE, SELECT, KINDS } kind = COMMAND;
    bool on = true;
    int id = 0;                     // COMMAND, OWN: SAI2's command number; PROPERTY: which one
    std::string filter;             // FILTER, LIVE, RELIVE: the plugin filter's id
    std::vector<int> value;         // FILTER, LIVE, RELIVE: filters::ALL ints; PROPERTY: one; SELECT: so many layers down the list, or up
    std::string bytes;              // OWN: the settings of SAI2's own filter, as it keeps them
};
struct Action {
    std::wstring name;
    int key = 0;                    // virtual key | 0x100 shift | 0x200 ctrl | 0x400 alt; 0: none
    std::vector<Step> steps;
};

enum { MODE = 1, OPACITY = 2, CLIP = 4, LOCK_ALPHA = 5, LOCK_PAINT = 6, LOCK_MOVE = 7, LOCK_ALL = 8 };    // SAI2's numbers for what a layer is set to
bool known_property(int id, int value);

// Commands worth recording: they change the picture, the selection or the layer that is chosen, and need no pointer.
bool recordable(int command);
bool own_filter(int command);       // it opens one of SAI2's filter dialogs
bool quiet(int command);            // it leaves nothing on the undo list
bool may_do_nothing(int command);     // it often changes nothing, and that is fine
bool usable(const filters::Filter& f);
bool asks(int command);             // it asks something every time

std::string text(const std::vector<Action>& all);
// null, or what is wrong. Only good steps get in: nothing in a file can make the plugin run any other command.
const wchar_t* parse(const std::string& text, std::vector<Action>* all);
std::wstring key_name(int key);
std::string utf8(const std::wstring& s);
std::wstring wide(const std::string& s);
}  // namespace action
