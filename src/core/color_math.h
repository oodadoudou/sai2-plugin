#pragma once
// Shared by the filters: OKLab from and to sRGB, r g b in 0..1.
namespace filters {
struct Lab { float l, a, b; };
Lab to_lab(const float* rgb);
void from_lab(const Lab& v, float* rgb);
}  // namespace filters
