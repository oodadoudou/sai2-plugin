#include "gif.h"
#include <string.h>
#include <algorithm>

namespace gif {
namespace {
void put(std::string& o, int v) { o += char(v & 255); o += char(v >> 8 & 255); }
struct Box { size_t from, to; int axis, wide; };
// Up to 255 colours that stand for all of them: the box with the widest spread is cut in two again and again.
std::vector<uint32_t> choose(std::vector<uint32_t> c) {
    std::vector<uint32_t> pal;
    if (c.empty()) return pal;
    auto look = [&](Box& b) {
        int lo[3] = {255, 255, 255}, hi[3] = {};
        for (size_t i = b.from; i < b.to; ++i) for (int k = 0; k < 3; ++k) { const int v = int(c[i] >> (8 * k) & 255); lo[k] = std::min(lo[k], v); hi[k] = std::max(hi[k], v); }
        b.axis = 0; b.wide = 0;
        static const int EYE[3] = {2, 4, 3};
        for (int k = 0; k < 3; ++k) if ((hi[k] - lo[k]) * EYE[k] > b.wide) { b.wide = (hi[k] - lo[k]) * EYE[k]; b.axis = k; }
    };
    std::vector<Box> box{{0, c.size(), 0, 0}};
    look(box[0]);
    while (box.size() < 255) {
        size_t w = 0;
        for (size_t i = 1; i < box.size(); ++i) if (box[i].wide > box[w].wide) w = i;
        Box b = box[w];
        if (!b.wide) break;
        const int s = 8 * b.axis;
        const auto by = [s](uint32_t p, uint32_t q) { return (p >> s & 255) < (q >> s & 255); };
        size_t mid = b.from + (b.to - b.from) / 2;
        std::sort(c.begin() + ptrdiff_t(b.from), c.begin() + ptrdiff_t(b.to), by);
        // Never between two equal ones.
        size_t up = mid, down = mid;
        while (up < b.to && (c[up] >> s & 255) == (c[up - 1] >> s & 255)) ++up;
        while (down > b.from + 1 && (c[down] >> s & 255) == (c[down - 1] >> s & 255)) --down;
        mid = up < b.to && (up - mid <= mid - down || down <= b.from + 1) ? up : down;
        if (mid <= b.from || mid >= b.to || !by(c[mid - 1], c[mid])) { box[w].wide = 0; continue; }
        Box q{mid, b.to, 0, 0};
        box[w].to = mid;
        look(box[w]);
        look(q);
        box.push_back(q);
    }
    for (const Box& b : box) {
        uint64_t s[3] = {};
        for (size_t i = b.from; i < b.to; ++i) for (int k = 0; k < 3; ++k) s[k] += c[i] >> (8 * k) & 255;
        const uint64_t n = b.to - b.from;
        pal.push_back(uint32_t((s[2] + n / 2) / n) << 16 | uint32_t((s[1] + n / 2) / n) << 8 | uint32_t((s[0] + n / 2) / n));
    }
    return pal;
}
void pack(std::string& o, const std::vector<uint8_t>& px) {     // LZW, codes of 9 to 12 bits
    std::vector<int16_t> next(4096 * 256, -1);
    std::string block;
    uint32_t bits = 0;
    int have = 0, size = 9, last = 257;
    auto flush = [&](bool all) { while (block.size() >= 255 || (all && !block.empty())) { const size_t n = std::min<size_t>(255, block.size()); o += char(n); o.append(block, 0, n); block.erase(0, n); } };
    auto code = [&](int c) { bits |= uint32_t(c) << have; have += size; while (have >= 8) { block += char(bits & 255); bits >>= 8; have -= 8; } if (block.size() > 4000) flush(false); };
    o += char(8);
    code(256);
    int now = -1;
    for (uint8_t p : px) {
        if (now < 0) { now = p; continue; }
        int16_t& n = next[size_t(now) * 256 + p];
        if (n >= 0) { now = n; continue; }
        code(now);
        if (last < 4095) { n = int16_t(++last); if (last == (1 << size) && size < 12) ++size; }
        else { code(256); std::fill(next.begin(), next.end(), int16_t(-1)); last = 257; size = 9; }
        now = p;
    }
    if (now >= 0) code(now);
    // The reader has made one more entry by now.
    if (last < 4095 && last + 1 == (1 << size) && size < 12) ++size;
    code(257);
    if (have) block += char(bits & 255);
    flush(true);
    o += char(0);
}
}  // namespace

Writer::Writer(int w, int h, int rounds) : w_(w), h_(h) {
    out_ = "GIF89a";
    put(out_, w); put(out_, h);
    out_ += char(0x70); out_ += char(0); out_ += char(0);
    if (rounds == 1) return;
    out_ += "\x21\xff\x0bNETSCAPE2.0";
    out_ += char(3); out_ += char(1); put(out_, rounds > 1 ? rounds - 1 : 0); out_ += char(0);
}

void Writer::add(const uint32_t* px, int hundredths) {
    const size_t n = size_t(w_) * size_t(h_), step = std::max<size_t>(1, n / 60000);
    std::vector<uint32_t> seen;
    bool holes = false;
    for (size_t i = 0; i < n; ++i) if (px[i] >> 24 < 128) holes = true; else if (i % step == 0) seen.push_back(px[i] & 0xffffff);
    std::vector<uint32_t> pal = choose(std::move(seen));
    if (pal.empty()) pal.push_back(0);
    // The nearest of them, remembered per small cube of colours.
    std::vector<int16_t> found(32768, -1);
    auto nearest = [&](int r, int g, int b) {
        int16_t& f = found[size_t(r >> 3) << 10 | size_t(g >> 3) << 5 | size_t(b >> 3)];
        if (f < 0) {
            int best = 1 << 30;
            for (size_t i = 0; i < pal.size(); ++i) { const int dr = int(pal[i] >> 16 & 255) - r, dg = int(pal[i] >> 8 & 255) - g, db = int(pal[i] & 255) - b, d = 3 * dr * dr + 4 * dg * dg + 2 * db * db; if (d < best) { best = d; f = int16_t(i); } }
        }
        return int(f);
    };
    std::vector<uint8_t> index(n, 255);
    std::vector<int> error(size_t(w_ + 2) * 3 * 2, 0);
    // Few colours, like flat paint: as they are. Many: what was rounded goes on to the neighbours.
    const bool spread = pal.size() > 200;
    for (int y = 0; y < h_; ++y) {
        int *here = &error[size_t(y & 1) * size_t(w_ + 2) * 3], *below = &error[size_t(~y & 1) * size_t(w_ + 2) * 3];
        std::fill(below, below + (w_ + 2) * 3, 0);
        for (int x = 0; x < w_; ++x) {
            const uint32_t c = px[size_t(y) * size_t(w_) + size_t(x)];
            if (c >> 24 < 128) continue;
            int v[3];
            for (int k = 0; k < 3; ++k) v[k] = std::min(255, std::max(0, int(c >> (16 - 8 * k) & 255) + (spread ? here[(x + 1) * 3 + k] / 16 : 0)));
            const int i = nearest(v[0], v[1], v[2]);
            index[size_t(y) * size_t(w_) + size_t(x)] = uint8_t(i);
            for (int k = 0; k < 3; ++k) {
                const int e = v[k] - int(pal[size_t(i)] >> (16 - 8 * k) & 255);
                here[(x + 2) * 3 + k] += e * 7; below[x * 3 + k] += e * 3; below[(x + 1) * 3 + k] += e * 5; below[(x + 2) * 3 + k] += e;
            }
        }
    }
    out_ += "\x21\xf9\x04";
    if (holes && last_) out_[last_] = char((out_[last_] & 1) | 2 << 2);       // nothing of the frame before may shine through
    last_ = out_.size();
    out_ += char(holes ? 2 << 2 | 1 : 1 << 2);          // with holes the frame is wiped before the next one
    put(out_, hundredths);
    out_ += char(255); out_ += char(0);
    out_ += ',';
    put(out_, 0); put(out_, 0); put(out_, w_); put(out_, h_);
    out_ += char(0x87);
    pal.resize(256, 0);
    for (uint32_t c : pal) { out_ += char(c >> 16 & 255); out_ += char(c >> 8 & 255); out_ += char(c & 255); }
    pack(out_, index);
}
std::string Writer::done() { return out_ + ';'; }
}  // namespace gif
