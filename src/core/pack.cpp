#include "pack.h"
#include <string.h>
#include <algorithm>

namespace pack {
namespace {
struct Bits {
    const uint8_t *p, *end;
    uint32_t hold = 0;
    int n = 0;
    bool bad = false;
    int get(int k) {
        while (n < k) { if (p >= end) { bad = true; return 0; } hold |= uint32_t(*p++) << n; n += 8; }
        const int v = int(hold & ((1u << k) - 1));
        hold >>= k; n -= k;
        return v;
    }
};
struct Codes {      // canonical Huffman
    uint16_t count[16], symbol[288];
    bool set(const uint8_t* len, int n) {
        memset(count, 0, sizeof count);
        for (int i = 0; i < n; ++i) ++count[len[i]];
        count[0] = 0;
        int left = 1;
        for (int i = 1; i < 16; ++i) { left = left * 2 - count[i]; if (left < 0) return false; }
        uint16_t at[16] = {};
        for (int i = 1; i < 15; ++i) at[i + 1] = uint16_t(at[i] + count[i]);
        for (int i = 0; i < n; ++i) if (len[i]) symbol[at[len[i]]++] = uint16_t(i);
        return true;
    }
    int next(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int i = 1; i < 16; ++i) {
            code |= b.get(1);
            if (b.bad) return -1;
            if (code - count[i] < first) return symbol[index + code - first];
            index += count[i]; first = (first + count[i]) << 1; code <<= 1;
        }
        return -1;
    }
};
const uint16_t LEN[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t LEN_MORE[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t FAR[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t FAR_MORE[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

uint32_t u16(const std::string& s, size_t at) { return at + 2 <= s.size() ? uint8_t(s[at]) | uint32_t(uint8_t(s[at + 1])) << 8 : 0; }
uint32_t u32(const std::string& s, size_t at) { return u16(s, at) | u16(s, at + 2) << 16; }
uint32_t crc(const std::string& s) {
    uint32_t c = ~0u;
    for (unsigned char b : s) { c ^= b; for (int i = 0; i < 8; ++i) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0); }
    return ~c;
}
}  // namespace

bool inflate(const uint8_t* in, size_t size, size_t most, std::string* out) {
    Bits b{in, in + size};
    out->clear();
    for (bool last = false; !last;) {
        last = b.get(1);
        const int kind = b.get(2);
        if (b.bad || kind == 3) return false;
        if (!kind) {
            b.hold = 0; b.n = 0;
            if (b.end - b.p < 4) return false;
            const size_t n = b.p[0] | size_t(b.p[1]) << 8;
            if ((n ^ 0xffff) != (b.p[2] | size_t(b.p[3]) << 8) || size_t(b.end - b.p) < 4 + n || out->size() + n > most) return false;
            out->append(reinterpret_cast<const char*>(b.p + 4), n);
            b.p += 4 + n;
            continue;
        }
        uint8_t len[320] = {};
        int nl = 288, nd = 30;
        if (kind == 1) { for (int i = 0; i < 288; ++i) len[i] = uint8_t(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8); for (int i = 0; i < 30; ++i) len[288 + i] = 5; }
        else {
            static const uint8_t order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            nl = b.get(5) + 257; nd = b.get(5) + 1;
            const int nc = b.get(4) + 4;
            if (nl > 286 || nd > 30) return false;
            uint8_t small[19] = {};
            for (int i = 0; i < nc; ++i) small[order[i]] = uint8_t(b.get(3));
            Codes c;
            if (b.bad || !c.set(small, 19)) return false;
            for (int i = 0; i < nl + nd;) {
                const int s = c.next(b);
                if (s < 0) return false;
                if (s < 16) { len[i++] = uint8_t(s); continue; }
                if (s == 16 && !i) return false;
                const uint8_t v = s == 16 ? len[i - 1] : 0;
                int n = s == 16 ? 3 + b.get(2) : s == 17 ? 3 + b.get(3) : 11 + b.get(7);
                if (i + n > nl + nd) return false;
                while (n--) len[i++] = v;
            }
        }
        Codes l, d;
        if (b.bad || !l.set(len, nl) || !d.set(len + nl, nd)) return false;
        for (;;) {
            const int s = l.next(b);
            if (s < 0 || s > 285) return false;
            if (s == 256) break;
            if (s < 256) { if (out->size() >= most) return false; *out += char(s); continue; }
            const size_t n = size_t(LEN[s - 257] + b.get(LEN_MORE[s - 257]));
            const int t = d.next(b);
            if (t < 0 || t > 29) return false;
            const size_t far = size_t(FAR[t] + b.get(FAR_MORE[t]));
            if (b.bad || far > out->size() || out->size() + n > most) return false;
            for (size_t i = 0; i < n; ++i) *out += (*out)[out->size() - far];
        }
    }
    return true;
}
bool unzlib(const uint8_t* in, size_t size, size_t most, std::string* out) { return size > 2 && (in[0] & 15) == 8 && !(in[1] & 32) && inflate(in + 2, size - 2, most, out); }

bool read(const std::string& z, std::vector<Entry>* out) {
    out->clear();
    if (z.size() < 22) return false;
    size_t end = z.size() - 22;
    while (u32(z, end) != 0x06054b50) { if (!end || z.size() - end > 66000) return false; --end; }
    const uint32_t count = u16(z, end + 10);
    size_t at = u32(z, end + 16), total = 0;
    constexpr size_t MOST = size_t(512) << 20;
    for (uint32_t i = 0; i < count; ++i) {
        if (at + 46 > z.size() || u32(z, at) != 0x02014b50) return false;
        const uint32_t how = u16(z, at + 10), packed = u32(z, at + 20), full = u32(z, at + 24), nn = u16(z, at + 28), from = u32(z, at + 42);
        if (u16(z, at + 8) & 1) return false;       // with a password
        Entry e;
        e.name = z.substr(at + 46, nn);
        for (char& c : e.name) if (c == '\\') c = '/';
        at += 46 + nn + u16(z, at + 30) + u16(z, at + 32);
        if (e.name.empty() || e.name.back() == '/') continue;
        const size_t data = size_t(from) + 30 + u16(z, size_t(from) + 26) + u16(z, size_t(from) + 28);
        if (u32(z, from) != 0x04034b50 || data > z.size() || packed > z.size() - data || (total += full) > MOST) return false;
        if (!how) e.data = z.substr(data, packed);
        else if (how != 8 || !inflate(reinterpret_cast<const uint8_t*>(z.data()) + data, packed, full, &e.data)) return false;
        if (e.data.size() != full) return false;
        out->push_back(std::move(e));
    }
    return true;
}

std::string write(const std::vector<Entry>& all) {
    std::string z, dir;
    const auto n16 = [](std::string& s, uint32_t v) { s += char(v); s += char(v >> 8); };
    const auto n32 = [&](std::string& s, uint32_t v) { n16(s, v & 0xffff); n16(s, v >> 16); };
    for (const Entry& e : all) {
        std::string h;
        n16(h, 20); n16(h, 0x800); n16(h, 0); n16(h, 0); n16(h, 0x21); n32(h, crc(e.data)); n32(h, uint32_t(e.data.size())); n32(h, uint32_t(e.data.size())); n16(h, uint32_t(e.name.size())); n16(h, 0);
        n32(dir, 0x02014b50); n16(dir, 20); dir += h; n16(dir, 0); n16(dir, 0); n16(dir, 0); n32(dir, 0); n32(dir, uint32_t(z.size())); dir += e.name;
        n32(z, 0x04034b50); z += h; z += e.name; z += e.data;
    }
    const uint32_t start = uint32_t(z.size());
    z += dir;
    n32(z, 0x06054b50); n16(z, 0); n16(z, 0); n16(z, uint32_t(all.size())); n16(z, uint32_t(all.size())); n32(z, uint32_t(dir.size())); n32(z, start); n16(z, 0);
    return z;
}
}  // namespace pack
