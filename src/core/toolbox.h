#pragma once
// SAI2's brushes and their groups, as it keeps them in settings\custool\nrm: one text file for each brush and group.
// Changes are collected as a list and carried out while SAI2 is not using the files: before it starts.
#include <stdint.h>
#include <map>
#include <string>
#include <vector>

namespace toolbox {
constexpr size_t NAME_MOST = 15;        // letters; SAI2 shows a longer name as nothing at all
constexpr int NEW = 1 << 24;            // numbers from here on are still to be given out
struct Tool { std::string text; bool link = false; std::wstring name, line2, kind; };      // text: the file; a link stands for a built-in tool
struct Group { std::string text; std::wstring name; std::vector<std::pair<int, int>> places; };         // place, tool
struct Change {
    enum Kind { NAME, MOVE, COPY, DROP, ADD, GROUP, UNGROUP } kind;
    int tool = 0, group = 0, fresh = 0;         // fresh: the number of what comes into being
    std::wstring text;                          // a name; for ADD the file in the incoming folder
};
// A long name on the two lines a brush has, cut at a good place if there is one.
void two_lines(const std::wstring& name, std::wstring* first, std::wstring* second);
// "{name}" the old name, "{n}" a running number with at least so many digits. Too long: the old name is cut.
std::wstring renamed(const std::wstring& pattern, const std::wstring& old, int number, int digits);
std::string changes_text(const std::vector<Change>& c, const std::wstring& target);
bool parse(const std::string& text, std::vector<Change>* c, std::wstring* target);

std::string value(const std::string& text, const char* key);            // "U:..." without the letter; empty: none
void set_value(std::string* text, const char* key, char type, const std::string& v);

struct Box {
    std::map<int, Tool> tools;
    std::map<int, Group> groups;        // 0: the ones in no group
    std::vector<int> order;             // of the groups on screen, without 0
    std::string set;                    // _0.saitset
    bool load(const std::wstring& dir);                                         // custool\nrm
    bool run(const Change& c, const std::wstring& incoming);                    // false: what it was about is gone
    // Gives out the numbers and writes what differs from the folder. False: something could not be written.
    bool save(const std::wstring& dir);
    int group_of(int tool) const;       // -1: none
private:
    std::map<std::wstring, std::string> was_;       // the files as read
};
bool read_file(const std::wstring& path, std::string* text);
bool write_file(const std::wstring& path, const std::string& text);             // never half: another name first
bool copy_folder(const std::wstring& from, const std::wstring& to, bool replace);
std::wstring wide(const std::string& s);
std::string utf8(const std::wstring& s);

// The whole of it: a copy of the folder first, then the changes; back to the copy if anything goes wrong.
// settings: SAI2's settings folder. Returns how many changes were made, -1 for failed. Deletes nothing in incoming.
// going: a file that is there while the brushes are being written and names the copy; finding it at the start
// means that the last time was cut off.
int carry_out(const std::vector<Change>& c, const std::wstring& settings, const std::wstring& incoming, const std::wstring& backup, const std::wstring& going);
bool restore(const std::wstring& backup, const std::wstring& settings);
std::vector<std::wstring> files(const std::wstring& pattern);           // names only
// The pictures a brush uses: folder below the settings folder, name without ending, and the key it is under.
struct Picture { const wchar_t* folder; std::wstring name; const char* key; };
std::vector<Picture> pictures(const std::string& tool);
const wchar_t* last_part(const wchar_t* folder);                        // brushfom/brshape: brshape
extern const wchar_t* const PICTURE_FOLDERS[6];
}  // namespace toolbox
