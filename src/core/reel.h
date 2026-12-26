#pragma once
// The file of a time-lapse recording: only what changed from one frame to the next, packed, always added at the end.
// A file that ends in the middle of a frame (power cut) is good up to the frame before.
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>

namespace reel {
constexpr int TILE = 32;
struct Tile { int x, y; uint32_t px[TILE * TILE]; };        // in tiles; 0x00RRGGBB, outside the picture: anything
struct Info { std::wstring art, name; };                    // the picture's file (empty: never saved), what to call it

bool available();                                           // Windows can pack (8 and later)

class Writer {
public:
    ~Writer() { close(); }
    bool open(const std::wstring& path, const Info& info);  // goes on with a file that is there
    void close();
    bool rename(const Info& info);
    // The tiles that may have changed. The first frame, and one of another size, needs all of them.
    // 1: kept, 0: it looks just like the one before, -1: the disk is full or the like
    int add(int64_t ms, int w, int h, const std::vector<Tile>& tiles);
    bool wants_all(int w, int h) const { return w != w_ || h != h_; }
private:
    bool chunk(uint32_t kind, const std::string& data);
    FILE* f_ = nullptr;
    int w_ = 0, h_ = 0, since_whole_ = 0;
    std::vector<uint32_t> px_;
};

class Reader {
public:
    ~Reader() { close(); }
    bool open(const std::wstring& path);
    void close();
    int frames() const { return int(index_.size()); }
    int64_t when(int i) const { return index_[size_t(i)].ms; }
    void largest(int* w, int* h) const;
    const Info& info() const { return info_; }
    int64_t good() const { return good_; }                  // bytes of whole chunks
    bool show(int i);                                       // then w, h, px are that frame
    int w = 0, h = 0;
    std::vector<uint32_t> px;
private:
    struct Entry { int64_t at, ms; uint32_t size; int w, h; bool whole; };
    bool apply(const Entry& e);
    FILE* f_ = nullptr;
    std::vector<Entry> index_;
    Info info_;
    int64_t good_ = 0;
    int now_ = -1;
};
}  // namespace reel
