#pragma once
// The brush manager without its window. SAI2 keeps its brushes in memory and writes them when it likes, so
// changes wait in the plugin's folder and are carried out the next time SAI2 starts, before it reads them.
#include <functional>
#include <memory>
#include "core/brushes.h"
#include "core/pack.h"
#include "core/toolbox.h"

namespace brushbox {
void at_start(bool only_mark);                 // from DllMain: kernel functions only. Never while another SAI2 runs.

struct Read {                       // what came out of files, before it is put anywhere
    struct One { std::wstring title; std::vector<brushes::Brush> brushes; std::vector<pack::Entry> own; std::wstring wrong; };
    std::vector<One> files;
};
std::unique_ptr<Read> read(const std::vector<std::wstring>& paths, std::function<void(int)> done);      // on any thread

bool open();                        // SAI2's brushes from disk, with the waiting changes made; false: not found
const toolbox::Box& box();
size_t waiting();                   // how many changes
bool can_step_back();
void step_back();                   // the last thing done since the window was opened
void drop_all();                    // all waiting changes, and a waiting restore
int add(const std::vector<toolbox::Change>& c);         // one step; how many of them worked
int fresh();                        // a number for something new
int take(const Read& r, std::wstring* said);            // brushes read from files; how many came in
bool write(const std::wstring& path, const std::vector<int>& tools);        // the plugin's own kind
brushes::Gray tip(const std::string& tool);             // the picture it paints with; empty: none

std::vector<std::wstring> backups();                    // newest first: "2026-12-26 21.30.05"
void restore(const std::wstring& backup);               // at the next start, instead of the changes
std::wstring restoring();
std::wstring folder();
std::wstring last_result();                             // of the last start with changes; empty: nothing to say
}  // namespace brushbox
