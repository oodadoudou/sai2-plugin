// The picture on the canvas for the plugin's own windows.
#include <memory>
#include "bridge.h"
#include "edits.h"
#include "merged.h"
#include "sai.h"
#include "win.h"

namespace win {
namespace {
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
struct Job { void* doc = nullptr; merged::Size s{}; int at = 0, w = 0, h = 0; bool bad = false; Picture p; std::wstring name; };
}  // namespace

bool canvas(int longest, Picture* out, std::wstring* name, int* full_w, int* full_h) {
    auto j = std::make_shared<Job>();       // SAI2's thread may still hold it when we stopped waiting
    const bool begun = bridge::run([j, longest] {
        if (!edits::ready()) return;
        void* doc = sai::at<void*>(sai::host->filters.doc);
        const RECT r = in<RECT>(doc, 0x20);
        j->s = merged::fit(doc, longest);
        j->w = r.right - r.left; j->h = r.bottom - r.top;
        const wchar_t* n = &in<wchar_t>(doc, 0xb86);
        j->name = std::wstring(n, wcsnlen(n, 260));
        j->p.w = j->s.w; j->p.h = j->s.h;
        j->p.px.assign(size_t(j->s.w) * size_t(j->s.h), 0);
        j->doc = doc;
    });
    if (!begun || !j->doc) return false;
    const int cols = (j->s.w + 31) / 32, n = cols * ((j->s.h + 31) / 32);
    ULONGLONG moved = GetTickCount64();
    while (j->at < n && !j->bad) {
        const int was = j->at;
        const bool ok = bridge::run([j, cols, n] {
            if (!edits::ready() || sai::at<void*>(sai::host->filters.doc) != j->doc) { j->bad = true; return; }
            if (!merged::calm()) return;
            const ULONGLONG t0 = GetTickCount64();
            alignas(16) uint16_t t[4096];
            for (; j->at < n && GetTickCount64() - t0 < 25; ++j->at) {
                const int tx = j->at % cols, ty = j->at / cols;
                merged::tile(j->doc, j->s.level, tx, ty, t);
                for (int y = 0; y < 32 && ty * 32 + y < j->s.h; ++y) for (int x = 0; x < 32 && tx * 32 + x < j->s.w; ++x) {
                    const uint16_t* p = t + (y * 32 + x) * 4;
                    const int a = std::min<int>(p[3], 16384);
                    uint32_t c = uint32_t((a * 255 + 8192) >> 14) << 24;
                    if (a) for (int k = 0; k < 3; ++k) c |= uint32_t(std::min(255, (p[k] * 255 + a / 2) / a)) << (8 * k);
                    j->p.px[size_t(ty * 32 + y) * size_t(j->s.w) + size_t(tx * 32 + x)] = c;
                }
            }
        });
        if (!ok) return false;
        if (j->at != was) moved = GetTickCount64(); else if (GetTickCount64() - moved > 10000) return false; else Sleep(4);
    }
    if (j->bad) return false;
    if (name) *name = j->name;
    if (full_w) *full_w = j->w;
    if (full_h) *full_h = j->h;
    *out = std::move(j->p);
    return true;
}
}  // namespace win
