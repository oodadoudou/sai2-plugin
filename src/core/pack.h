#pragma once
// ZIP files, without anything from Windows: reading what others pack, writing plain ones.
#include <stdint.h>
#include <string>
#include <vector>

namespace pack {
struct Entry { std::string name, data; };          // name: UTF-8, with /
// Unpacks at most `most` bytes. raw: no header; or a zlib stream. False: broken or too large.
bool inflate(const uint8_t* in, size_t size, size_t most, std::string* out);
bool unzlib(const uint8_t* in, size_t size, size_t most, std::string* out);
bool read(const std::string& zip, std::vector<Entry>* out);     // everything; at most 512 MB
std::string write(const std::vector<Entry>& all);
}  // namespace pack
