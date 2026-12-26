#pragma once
// Settings and presets on disk. Every file is written beside its target and then swapped in.
#include <windows.h>
#include <string>
#include <vector>
#include "core/theme.h"
#include "tools.h"

struct Settings {
    bool theme_on = true, font_on = true;
    bool lock = true;               // true: slot[0] is used whatever SAI2's own light/dark choice is
    theme::Theme slot[2];           // what SAI2 shows; with lock off, one for light and one for dark
    std::wstring font;              // empty: SAI2's own
};

namespace store {
std::wstring folder();                                   // created on first use; empty: not possible
bool read_file(const std::wstring& path, std::string* out, long long most = 1 << 20);        // bytes; larger ones are refused
bool write_file(const std::wstring& path, const std::string& data);
Settings load();
bool save(const Settings& s);
ToolSettings load_tools();                               // a file of its own
bool save_tools(const ToolSettings& s);
std::vector<theme::Theme> presets();                     // the user's own, sorted by name
bool save_preset(const theme::Theme& t);                 // replaces the one with the same name
bool delete_preset(const std::wstring& name);
void log(const wchar_t* format, ...);
// Start-up marker: true if SAI2 did not close normally last time.
bool mark_running();
void mark_stopped();
}  // namespace store
