#include "reel.h"
#include <io.h>
#include <share.h>
#include <string.h>
#include <windows.h>
#include <algorithm>

namespace reel {
namespace {
const char MAGIC[8] = {'S', 'A', 'I', '2', 'R', 'E', 'L', '1'};
constexpr uint32_t INFO = 0x4f464e49, FRAME = 0x4d415246;
constexpr int WHOLE_EVERY = 60, MOST_SIDE = 20000;
constexpr uint32_t MOST_BYTES = 1u << 30;
struct Head { int64_t ms; uint16_t w, h; uint32_t tiles, raw, whole; };

// Windows's own packer, found at run time.
struct Packer {
    typedef BOOL(WINAPI* Create)(DWORD, void*, void**);
    typedef BOOL(WINAPI* Work)(void*, const void*, SIZE_T, void*, SIZE_T, SIZE_T*);
    typedef BOOL(WINAPI* Close)(void*);
    Create c, d;
    Work pack_, open_;
    Close cc, dc;
    Packer() {
        HMODULE m = LoadLibraryExW(L"cabinet.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto get = [&](const char* n) { return m ? reinterpret_cast<void*>(GetProcAddress(m, n)) : nullptr; };
        c = reinterpret_cast<Create>(get("CreateCompressor")); d = reinterpret_cast<Create>(get("CreateDecompressor"));
        pack_ = reinterpret_cast<Work>(get("Compress")); open_ = reinterpret_cast<Work>(get("Decompress"));
        cc = reinterpret_cast<Close>(get("CloseCompressor")); dc = reinterpret_cast<Close>(get("CloseDecompressor"));
    }
    bool ok() const { return c && d && pack_ && open_ && cc && dc; }
    static const Packer& get() { static const Packer p; return p; }
};
constexpr DWORD XPRESS_HUFF = 4;
bool pack(const std::string& in, std::string* out) {
    const Packer& p = Packer::get();
    void* h;
    if (!p.ok() || !p.c(XPRESS_HUFF, nullptr, &h)) return false;
    out->resize(in.size() + in.size() / 8 + 4096);
    SIZE_T n = 0;
    const bool ok = p.pack_(h, in.data(), in.size(), &(*out)[0], out->size(), &n);
    p.cc(h);
    out->resize(ok ? n : 0);
    return ok;
}
bool unpack(const char* in, size_t size, std::string* out) {        // out has the size it must come to
    const Packer& p = Packer::get();
    void* h;
    if (!p.ok() || !p.d(XPRESS_HUFF, nullptr, &h)) return false;
    SIZE_T n = 0;
    const bool ok = p.open_(h, in, size, &(*out)[0], out->size(), &n) && n == out->size();
    p.dc(h);
    return ok;
}

// Each colour on its own, as the difference to the pixel before: flat paint becomes zeros.
void put(std::string& s, const uint32_t* px) {
    for (int c = 0; c < 24; c += 8) for (int y = 0; y < TILE; ++y) {
        int last = y ? int(px[(y - 1) * TILE] >> c & 255) : 0;
        for (int x = 0; x < TILE; ++x) { const int v = int(px[y * TILE + x] >> c & 255); s += char(v - last); last = v; }
    }
}
void take(const char* s, uint32_t* px) {
    memset(px, 0, sizeof(uint32_t) * TILE * TILE);
    for (int c = 0; c < 24; c += 8) for (int y = 0; y < TILE; ++y) {
        int last = y ? int(px[(y - 1) * TILE] >> c & 255) : 0;
        for (int x = 0; x < TILE; ++x) { last = (last + *s++) & 255; px[y * TILE + x] |= uint32_t(last) << c; }
    }
}
constexpr size_t PER_TILE = 4 + 3 * TILE * TILE;

std::string narrow(const std::wstring& s) { return std::string(reinterpret_cast<const char*>(s.data()), s.size() * 2); }
std::string info_data(const Info& i) { std::string d; const uint32_t n = uint32_t(i.art.size()); d.append(reinterpret_cast<const char*>(&n), 4); return d + narrow(i.art) + narrow(i.name); }
}  // namespace

bool available() { return Packer::get().ok(); }

bool Writer::chunk(uint32_t kind, const std::string& data) {
    const uint32_t head[2] = {kind, uint32_t(data.size())};
    if (!f_ || _fseeki64(f_, 0, SEEK_END)) return false;
    const int64_t at = _ftelli64(f_);
    if (fwrite(head, 8, 1, f_) == 1 && fwrite(data.data(), 1, data.size(), f_) == data.size() && !fflush(f_)) return true;
    clearerr(f_);
    _chsize_s(_fileno(f_), at);         // no half frame in the middle
    return false;
}

bool Writer::open(const std::wstring& path, const Info& info) {
    close();
    if (!available()) return false;
    Reader r;
    const bool old = r.open(path);
    if (!old && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;      // something else has that name
    const int64_t good = r.good();
    const Info before = r.info();
    r.close();
    f_ = _wfopen(path.c_str(), old ? L"r+b" : L"w+b");
    if (!f_) return false;
    if (old) { if (_chsize_s(_fileno(f_), good)) { close(); return false; } return before.art == info.art && before.name == info.name ? true : rename(info); }
    if (fwrite(MAGIC, 8, 1, f_) != 1 || !rename(info)) { close(); _wremove(path.c_str()); return false; }
    return true;
}
void Writer::close() { if (f_) fclose(f_); f_ = nullptr; w_ = h_ = since_whole_ = 0; px_.clear(); }
bool Writer::rename(const Info& i) { return chunk(INFO, info_data(i)); }

int Writer::add(int64_t ms, int w, int h, const std::vector<Tile>& tiles) {
    if (!f_ || w <= 0 || h <= 0 || w > MOST_SIDE || h > MOST_SIDE) return -1;
    const int cols = (w + TILE - 1) / TILE, rows = (h + TILE - 1) / TILE;
    const bool fresh = wants_all(w, h);
    if (fresh) px_.assign(size_t(cols * TILE) * size_t(rows * TILE), 0);
    std::vector<uint16_t> which;
    const auto line = [&](int x, int y, int r) { return &px_[size_t(y * TILE + r) * size_t(cols * TILE) + size_t(x * TILE)]; };
    for (const Tile& t : tiles) {
        if (t.x < 0 || t.y < 0 || t.x >= cols || t.y >= rows) continue;
        const int tw = std::min(TILE, w - t.x * TILE), th = std::min(TILE, h - t.y * TILE);
        bool same = !fresh;
        for (int r = 0; same && r < th; ++r) same = !memcmp(line(t.x, t.y, r), t.px + r * TILE, size_t(tw) * 4);
        if (same) continue;
        for (int r = 0; r < th; ++r) memcpy(line(t.x, t.y, r), t.px + r * TILE, size_t(tw) * 4);
        which.push_back(uint16_t(t.x)); which.push_back(uint16_t(t.y));
    }
    if (which.empty()) return 0;
    const bool whole = fresh || since_whole_ >= WHOLE_EVERY;        // to look at any place without going through all before it
    if (whole) { which.clear(); for (int y = 0; y < rows; ++y) for (int x = 0; x < cols; ++x) { which.push_back(uint16_t(x)); which.push_back(uint16_t(y)); } }
    std::string raw, small;
    raw.reserve(which.size() / 2 * PER_TILE);
    raw.append(reinterpret_cast<const char*>(which.data()), which.size() * 2);
    uint32_t p[TILE * TILE];
    for (size_t i = 0; i < which.size(); i += 2) { for (int r = 0; r < TILE; ++r) memcpy(p + r * TILE, line(which[i], which[i + 1], r), TILE * 4); put(raw, p); }
    const Head head = {ms, uint16_t(w), uint16_t(h), uint32_t(which.size() / 2), uint32_t(raw.size()), whole};
    if (!pack(raw, &small)) return -1;
    if (!chunk(FRAME, std::string(reinterpret_cast<const char*>(&head), sizeof head) + small)) { w_ = h_ = 0; return -1; }        // the next one brings everything again
    w_ = w; h_ = h;
    since_whole_ = whole ? 1 : since_whole_ + 1;
    return 1;
}

bool Reader::open(const std::wstring& path) {
    close();
    f_ = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
    char m[8];
    if (!f_ || fread(m, 8, 1, f_) != 1 || memcmp(m, MAGIC, 8)) { close(); return false; }
    _fseeki64(f_, 0, SEEK_END);
    const int64_t end = _ftelli64(f_);
    int64_t at = 8;
    uint32_t c[2];
    good_ = 8;
    while (at + 8 <= end && !_fseeki64(f_, at, SEEK_SET) && fread(c, 8, 1, f_) == 1) {
        if (c[1] > MOST_BYTES || at + 8 + int64_t(c[1]) > end) break;
        if (c[0] == INFO) {
            std::string d(c[1], 0);
            uint32_t n;
            if (c[1] < 4 || c[1] > 70000 || c[1] % 2 || fread(&d[0], 1, d.size(), f_) != d.size()) break;
            memcpy(&n, d.data(), 4);
            if (n > (c[1] - 4) / 2) break;
            const auto wide = [&](size_t from, size_t count) { std::wstring s(count, 0); if (count) memcpy(&s[0], d.data() + 4 + from * 2, count * 2); return s; };
            info_ = {wide(0, n), wide(n, (c[1] - 4) / 2 - n)};
        } else if (c[0] == FRAME) {
            Head h;
            if (c[1] < sizeof h || fread(&h, sizeof h, 1, f_) != 1 || !h.w || !h.h || h.w > MOST_SIDE || h.h > MOST_SIDE) break;
            const uint32_t most = uint32_t((h.w + TILE - 1) / TILE) * uint32_t((h.h + TILE - 1) / TILE);
            if (!h.tiles || h.tiles > most || h.raw != h.tiles * PER_TILE || (h.whole && h.tiles != most) || (!h.whole && (index_.empty() || index_.back().w != h.w || index_.back().h != h.h))) break;
            index_.push_back({at + 8, h.ms, c[1], h.w, h.h, h.whole != 0});
        } else break;
        at += 8 + int64_t(c[1]);
        good_ = at;
    }
    return true;
}
void Reader::close() { if (f_) fclose(f_); f_ = nullptr; index_.clear(); info_ = {}; good_ = 0; now_ = -1; w = h = 0; px.clear(); }
void Reader::largest(int* bw, int* bh) const { *bw = *bh = 0; for (const Entry& e : index_) { *bw = std::max(*bw, e.w); *bh = std::max(*bh, e.h); } }

bool Reader::apply(const Entry& e) {
    std::string d(e.size, 0);
    Head head;
    if (_fseeki64(f_, e.at, SEEK_SET) || fread(&d[0], 1, d.size(), f_) != d.size()) return false;
    memcpy(&head, d.data(), sizeof head);
    std::string raw(head.raw, 0);
    if (!unpack(d.data() + sizeof head, d.size() - sizeof head, &raw)) return false;
    if (e.whole) { w = e.w; h = e.h; px.assign(size_t(w) * size_t(h), 0); }
    const auto* which = reinterpret_cast<const uint16_t*>(raw.data());
    uint32_t p[TILE * TILE];
    for (uint32_t i = 0; i < head.tiles; ++i) {
        const int x = which[i * 2] * TILE, y = which[i * 2 + 1] * TILE;
        if (x >= w || y >= h) return false;
        take(raw.data() + head.tiles * 4 + size_t(i) * 3 * TILE * TILE, p);
        for (int r = 0; r < std::min(TILE, h - y); ++r) memcpy(&px[size_t(y + r) * size_t(w) + size_t(x)], p + r * TILE, size_t(std::min(TILE, w - x)) * 4);
    }
    return true;
}
bool Reader::show(int i) {
    if (i < 0 || i >= frames()) return false;
    if (i == now_) return true;
    int from = i;
    while (from > 0 && !index_[size_t(from)].whole) --from;
    if (now_ >= from && now_ < i) from = now_ + 1;
    for (; from <= i; ++from) if (!apply(index_[size_t(from)])) { now_ = -1; return false; }
    now_ = i;
    return true;
}
}  // namespace reel
