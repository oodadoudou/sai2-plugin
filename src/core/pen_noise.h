#pragma once
// The sound of a pen on paper, made from noise. No Windows calls, testable alone.
#include <math.h>
#include <stdint.h>
#include <algorithm>

class PenNoise {
public:
    static constexpr int RATE = 44100;
    enum Kind { PENCIL, NIB, MARKER, HAIR, KINDS };
    // speed: screen pixels a second, 0: the pen is up or rests; volume 0..1
    void fill(int16_t* out, int n, float speed, int kind, float volume) {
        struct Way { float low, high, sharp, grain, loud; };
        static const Way WAY[KINDS] = {{1500, 4200, 0.9f, 0.75f, 1}, {3500, 7500, 0.55f, 0.9f, 0.7f}, {600, 1500, 0.8f, 0.35f, 1.5f}, {350, 900, 1.1f, 0.25f, 1.6f}};
        const Way& w = WAY[kind < 0 || kind >= KINDS ? 0 : kind];
        const float fast = std::min(1.0f, speed / 2600), aim = speed > 8 ? powf(fast, 0.55f) * w.loud * volume * 0.5f : 0;
        for (int i = 0; i < n; ++i) {
            now_ += (aim - now_) * (aim > now_ ? 0.0016f : 0.0009f);        // never a click
            fast_ += (fast - fast_) * 0.001f;
            // The tooth of the paper: bumps that come quicker the quicker the pen goes.
            tooth_ += (90 + 900 * fast_) / RATE;
            if (tooth_ >= 1) { tooth_ -= 1; from_ = to_; to_ = 0.5f + 0.5f * noise(); }
            const float rough = 1 - w.grain + w.grain * (from_ + (to_ - from_) * tooth_) * 1.4f;
            const float f = 2 * sinf(3.14159265f * std::min(0.22f, (w.low + (w.high - w.low) * fast_) / RATE));
            low_ += f * band_;
            const float high = noise() - low_ - w.sharp * band_;
            band_ += f * high;
            const float v = band_ * rough * now_;
            out[i] = int16_t(std::min(1.0f, std::max(-1.0f, v / (1 + fabsf(v)))) * 32000);
        }
    }
private:
    float now_ = 0, fast_ = 0, tooth_ = 0, from_ = 0.5f, to_ = 0.5f, low_ = 0, band_ = 0;
    uint32_t seed_ = 2463534242u;
    float noise() { seed_ ^= seed_ << 13; seed_ ^= seed_ >> 17; seed_ ^= seed_ << 5; return float(int32_t(seed_)) / 2147483648.0f; }
};
