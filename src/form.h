#pragma once
// Small questions with a few fields, and the usual file questions. On the plugin's own thread.
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

namespace form {
struct Field {
    std::wstring label, value;
    bool number = false;
    int min = 0, max = 0;                       // for a number
    bool may_be_empty = false;
    std::vector<std::wstring> choice = {};      // instead of typing: value is one of these
    int get() const { return _wtoi(value.c_str()); }
};
// hint: shown under the fields, asked for again whenever something is typed. False: cancelled.
bool ask(HWND owner, const std::wstring& title, std::vector<Field>* fields, std::function<std::wstring(const std::vector<Field>&)> hint = nullptr);
bool ask_key(HWND owner, const std::wstring& title, int* key);      // action::Action::key; Backspace: none
bool file(HWND owner, bool save, const wchar_t* title, const wchar_t* kinds, const wchar_t* ending, std::wstring* path);
bool files(HWND owner, const wchar_t* title, const wchar_t* kinds, std::vector<std::wstring>* paths);
bool folder(HWND owner, const wchar_t* title, std::wstring* path);
int say(HWND owner, const std::wstring& title, const std::wstring& text, UINT flags = MB_ICONINFORMATION);
void close();                                   // development builds: the window class goes away
}  // namespace form
