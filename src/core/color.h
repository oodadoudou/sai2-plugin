#pragma once
// Colour arithmetic for the colour window and the grey previews. No Windows calls, testable alone.
// OKLab: Bjoern Ottosson, https://bottosson.github.io/posts/oklab/ (public domain matrices).
#include <stddef.h>
#include <stdint.h>

namespace color {

struct Lch { double l, c, h; };              // OKLCH: l 0..1, c 0..about 0.33, h 0..360

Lch to_lch(uint32_t rgb);                    // 0x00RRGGBB, sRGB
bool in_gamut(const Lch& v);                 // can an sRGB screen show it
uint32_t from_lch(const Lch& v);             // channels are cut off when it cannot
double max_chroma(double l, double h);       // the strongest colour of this lightness and hue
Lch fit(Lch v);                              // lightness and hue kept, chroma lowered until it can be shown

// Every hue at one lightness and chroma, for drawing: cheaper than from_lch per pixel.
bool lch_pixel(double l, double a, double b, uint32_t* rgb);   // false: outside sRGB

enum Gray { OKLAB_L = 0, LINEAR_Y = 1 };
uint8_t gray(uint32_t rgb, Gray how);
// Turns 32-bit BGRX pixels grey in place, alpha becomes 255.
void gray_pixels(uint32_t* p, size_t count, Gray how);

// HSV triangle: corners pure colour, white, black. Weights (pure, white, black) sum to 1.
void sv_to_weights(double s, double v, double* pure, double* white);
void weights_to_sv(double pure, double white, double* s, double* v);

}  // namespace color
