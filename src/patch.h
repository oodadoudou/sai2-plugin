#pragma once
// Puts functions of ours in front of SAI2's, in the running program only. SAI2's UI thread only.
#include <stddef.h>
#include <stdint.h>

namespace patch {
bool write(void* to, const void* from, size_t n);
// Each place must still call what it is known to call, or nothing is changed.
bool redirect_to(const uintptr_t* places, int n, uintptr_t known, void* ours);
bool slot_to(uintptr_t place, uintptr_t known, void* ours);
template <class F> bool redirect(const uintptr_t* places, int n, uintptr_t known, F* ours) { return redirect_to(places, n, known, reinterpret_cast<void*>(ours)); }
template <class F> bool slot(uintptr_t place, uintptr_t known, F* ours) { return slot_to(place, known, reinterpret_cast<void*>(ours)); }
void undo_all();
}  // namespace patch
