#pragma once
// What a live layer does, written into its name: "曲线      ⟨curves:...⟩". No Windows calls, testable alone.
#include <string>
#include "area.h"

namespace tag {
std::wstring write(const std::wstring& title, const filters::Filter& f, const int* v);   // v: ALL values
bool read(const wchar_t* name, const filters::Filter** f, int* v);      // false: an ordinary layer
std::wstring title(const std::wstring& name);       // without what we added
bool can(const filters::Filter& f);                 // may be used on a live layer
constexpr int LONGEST = 250;                        // letters SAI2 keeps
}  // namespace tag
