#pragma once
#include <string>
#include "clay.h"

namespace clay {
enum Came { READ, STRANGE, SQUEEZED, HUGE_ };
Came read_model(const std::string& data, Mesh* out, int* holes);
bool inflate(const char* data, size_t size, size_t expected, std::string* out);
}  // namespace clay
