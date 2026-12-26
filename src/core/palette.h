#pragma once
// The few colours a picture is made of. No Windows calls, testable alone.
#include <stdint.h>
#include <string>
#include <vector>

namespace palette {
struct Swatch { uint32_t rgb; float part; };        // part: share of the picture, all together 1
// px: 0xAARRGGBB, what is mostly transparent does not count. Dark to light.
std::vector<Swatch> extract(const uint32_t* px, size_t n, int colours);

struct Kept { std::string name; std::vector<uint32_t> rgb; };       // UTF-8
std::string text(const std::vector<Kept>& all);
std::vector<Kept> read(const std::string& text);    // what is damaged is left out
double lightness(uint32_t rgb);                     // OKLab, 0..1
}  // namespace palette
