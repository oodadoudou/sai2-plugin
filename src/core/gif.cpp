#include "gif.h"
#include <string.h>
#include <algorithm>
#include <unordered_map>

namespace gif {
namespace {
void put(std::string& o, int v) { o += char(v & 255); o += char(v >> 8 & 255); }
struct Box { size_t from, to; int axis, wide; };
// Up to 255 colours that stand for all of them: the box with the widest spread is cut in two again and again.
std::vector<uint32_t> choose(std::vector<uint32_t> c, size_t most) {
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
    while (box.size() < most) {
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
constexpr int MOST = 255, HOLE = 255, CLOSE = 40;
int apart(uint32_t a, const int* v) { const int r = int(a >> 16 & 255) - v[0], g = int(a >> 8 & 255) - v[1], b = int(a & 255) - v[2]; return 3 * r * r + 4 * g * g + 2 * b * b; }
struct Palette {
    std::vector<uint32_t> c;
    std::unordered_map<uint32_t, int> exact;
    std::vector<int16_t> found = std::vector<int16_t>(1 << 18, -1);
    explicit Palette(const std::vector<Frame>& frames, size_t n) {
        std::unordered_map<uint32_t, uint32_t> count;
        std::vector<const uint32_t*> seen;
        for (const Frame& f : frames) if (!std::count(seen.begin(), seen.end(), f.px)) seen.push_back(f.px);
        const size_t step = std::max<size_t>(1, n * seen.size() / 1500000);
        size_t all = 0;
        for (size_t k = 0; k < seen.size(); ++k) for (size_t i = k % step; i < n; i += step) if (seen[k][i] >> 24 > 127) { ++count[seen[k][i] & 0xffffff]; ++all; }
        std::vector<std::pair<uint32_t, uint32_t>> by;
        for (const auto& i : count) by.push_back({i.second, i.first});
        std::sort(by.rbegin(), by.rend());
        size_t kept = 0;
        if (by.size() <= MOST) kept = by.size();
        else while (kept < 96 && size_t(by[kept].first) * 400 > all) ++kept;
        for (size_t i = 0; i < kept; ++i) c.push_back(by[i].second);
        if (kept < by.size()) {
            std::vector<uint32_t> rest;
            const size_t share = std::max<size_t>(1, all / 200000);
            for (size_t i = kept; i < by.size(); ++i) rest.insert(rest.end(), size_t(by[i].first) / share + 1, by[i].second);
            for (uint32_t r : choose(std::move(rest), MOST - kept)) c.push_back(r);
        }
        if (c.empty()) c.push_back(0);
        for (size_t i = 0; i < c.size(); ++i) exact.emplace(c[i], int(i));
    }
    int nearest(const int* v) {
        const auto same = exact.find(uint32_t(v[0] << 16 | v[1] << 8 | v[2]));
        if (same != exact.end()) return same->second;
        int16_t& f = found[size_t(v[0] >> 2) << 12 | size_t(v[1] >> 2) << 6 | size_t(v[2] >> 2)];
        if (f < 0) { int best = 1 << 30; for (size_t i = 0; i < c.size(); ++i) { const int d = apart(c[i], v); if (d < best) { best = d; f = int16_t(i); } } }
        return f;
    }
};
void index(const uint32_t* px, const uint32_t* before, int w, int h, Palette& pal, std::vector<uint8_t>* out) {
    std::vector<int> error(size_t(w + 2) * 3 * 2, 0);
    for (int y = 0; y < h; ++y) {
        int *here = &error[size_t(y & 1) * size_t(w + 2) * 3], *below = &error[size_t(~y & 1) * size_t(w + 2) * 3];
        std::fill(below, below + (w + 2) * 3, 0);
        for (int x = 0; x < w; ++x) {
            const size_t at = size_t(y) * size_t(w) + size_t(x);
            const uint32_t c = px[at];
            if (before && before[at] == c) continue;
            if (c >> 24 < 128) { (*out)[at] = HOLE; continue; }
            int v[3] = {int(c >> 16 & 255), int(c >> 8 & 255), int(c & 255)};
            int i = pal.nearest(v);
            if (apart(pal.c[size_t(i)], v) > CLOSE) {
                for (int k = 0; k < 3; ++k) v[k] = std::min(255, std::max(0, v[k] + here[(x + 1) * 3 + k] / 16));
                i = pal.nearest(v);
                for (int k = 0; k < 3; ++k) {
                    const int e = v[k] - int(pal.c[size_t(i)] >> (16 - 8 * k) & 255);
                    here[(x + 2) * 3 + k] += e * 7; below[x * 3 + k] += e * 3; below[(x + 1) * 3 + k] += e * 5; below[(x + 2) * 3 + k] += e;
                }
            }
            (*out)[at] = uint8_t(i);
        }
    }
}
}  // namespace

std::string make(int w, int h, const std::vector<Frame>& frames, int rounds) {
    const size_t n = size_t(w) * size_t(h);
    Palette pal(frames, n);
    bool holes = false;
    for (size_t k = 0; k < frames.size() && !holes; ++k) for (size_t i = 0; i < n; ++i) if (frames[k].px[i] >> 24 < 128) { holes = true; break; }
    std::string o = "GIF89a";
    put(o, w); put(o, h);
    o += char(0xf7); o += char(0); o += char(0);
    for (size_t i = 0; i < 256; ++i) { const uint32_t c = i < pal.c.size() ? pal.c[i] : 0; o += char(c >> 16 & 255); o += char(c >> 8 & 255); o += char(c & 255); }
    if (rounds != 1) { o += "\x21\xff\x0bNETSCAPE2.0"; o += char(3); o += char(1); put(o, rounds > 1 ? rounds - 1 : 0); o += char(0); }
    std::vector<uint8_t> now(n, HOLE), was, part;
    for (size_t k = 0; k < frames.size(); ++k) {
        was = now;
        index(frames[k].px, k ? frames[k - 1].px : nullptr, w, h, pal, &now);
        int x0 = w, y0 = h, x1 = 0, y1 = 0;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            if (holes ? now[i] != HOLE : !k || now[i] != was[i]) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = y + 1; }
        }
        if (x1 <= x0) { x0 = y0 = 0; x1 = y1 = 1; }
        part.clear();
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { const size_t i = size_t(y) * size_t(w) + size_t(x); part.push_back(!holes && k && now[i] == was[i] ? uint8_t(HOLE) : now[i]); }
        o += "\x21\xf9\x04";
        o += char((holes ? 2 : 1) << 2 | 1);
        put(o, frames[k].hundredths);
        o += char(HOLE); o += char(0);
        o += ',';
        put(o, x0); put(o, y0); put(o, x1 - x0); put(o, y1 - y0);
        o += char(0);
        pack(o, part);
    }
    return o + ';';
}
}  // namespace gif
