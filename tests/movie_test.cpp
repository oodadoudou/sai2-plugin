// Writes a small film and reads it back with Windows's own decoder.
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::max; using std::min;
#include <gdiplus.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <stdio.h>
#include "../src/movie.h"
static int good, bad;
#define CHECK(x) do { if (x) ++good; else { ++bad; printf("line %d: %s\n", __LINE__, #x); } } while (0)
int main() {
    ULONG_PTR t; Gdiplus::GdiplusStartupInput in; Gdiplus::GdiplusStartup(&t, &in, nullptr);
    wchar_t dir[300]; GetTempPathW(300, dir);
    const std::wstring f = std::wstring(dir) + L"sai2_movie_test.reel", m = std::wstring(dir) + L"sai2_movie_test.mp4";
    _wremove(f.c_str());
    {   // from white to red, column by column
        reel::Writer w; CHECK(w.open(f, {L"", L"t"}));
        for (int i = 0; i < 90; ++i) {
            std::vector<reel::Tile> all;
            for (int y = 0; y < 10; ++y) for (int x = 0; x < 13; ++x) { reel::Tile q{x, y, {}}; for (int k = 0; k < 1024; ++k) q.px[k] = x * 32 + k % 32 < (i + 1) * 400 / 90 ? 0xd02020 : 0xffffff; all.push_back(q); }
            CHECK(w.add(i, 400, 300, all) == 1);
        }
    }
    reel::Reader r; CHECK(r.open(f) && r.frames() == 90);
    movie::Way way; way.seconds = 2; way.hold = 1; way.longest = 640; way.shape = 2; way.mark = L"水印 ©";
    int w, h; movie::size_of(r, way, &w, &h); CHECK(w == 640 && h == 360);
    CHECK(movie::length_of(90, way) == 90 && movie::source_of(0, 90, way) == 0 && movie::source_of(59, 90, way) == 89 && movie::source_of(89, 90, way) == 89 && movie::source_of(30, 90, way) == 45);
    movie::Way plain; plain.hold = 0; plain.longest = 1920; CHECK(movie::length_of(90, plain) == 90); for (int i = 0; i < 90; ++i) CHECK(movie::source_of(i, 90, plain) == i);
    movie::size_of(r, plain, &w, &h); CHECK(w == 1920 && h == 1440);
    int calls = 0; double last = 0;
    const wchar_t* e = movie::write(m, r, way, [&](double d) { ++calls; CHECK(d >= last); last = d; return true; });
    if (e) printf("%ls\n", e);
    CHECK(!e && last == 1 && calls == 91);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); MFStartup(MF_VERSION, MFSTARTUP_LITE);
    IMFSourceReader* s = nullptr; IMFMediaType* want; IMFAttributes* a;
    MFCreateAttributes(&a, 1); a->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    CHECK(SUCCEEDED(MFCreateSourceReaderFromURL(m.c_str(), a, &s)));
    if (s) {
        MFCreateMediaType(&want); want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        CHECK(SUCCEEDED(s->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, want)));
        int n = 0; double reds = 0; LONGLONG when = 0, end = 0;
        for (;;) {
            DWORD flags = 0; IMFSample* one = nullptr;
            if (FAILED(s->ReadSample(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, &when, &one)) || flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
            if (!one) continue;
            IMFMediaBuffer* b; BYTE* p; DWORD len; one->ConvertToContiguousBuffer(&b); b->Lock(&p, nullptr, &len);
            const auto* px = reinterpret_cast<uint32_t*>(p); int red = 0; const int row = 180;
            for (int x = 80; x < 560; ++x) { const uint32_t c = px[row * 640 + x]; red += (c >> 16 & 255) > 170 && (c >> 8 & 255) < 90; }
            if (len < 640 * 360 * 4) CHECK(false);
            if (n == 0) { CHECK(red < 20); const uint32_t c = px[row * 640 + 20]; CHECK((c & 255) > 245); }      // white beside it
            if (n == 60) { const uint32_t c = px[row * 640 + 200]; if (abs(int(c >> 16 & 255) - 0xd0) > 6 || abs(int(c >> 8 & 255) - 0x20) > 6 || abs(int(c & 255) - 0x20) > 6) { printf("%06x\n", c & 0xffffff); CHECK(false); } else CHECK(true); }
            if (n == 29) CHECK(red > 215 && red < 265);
            if (n == 89) { CHECK(red > 470); int dark = 0; for (int y = 325; y < 355; ++y) for (int x = 540; x < 640; ++x) { const uint32_t c = px[y * 640 + x]; dark += (c >> 8 & 255) < 190 && (c >> 8 & 255) > 60; } CHECK(dark > 60); }
            CHECK(red >= reds - 2); reds = red; end = when; ++n; b->Unlock(); b->Release(); one->Release();
        }
        printf("%d frames, last at %.3f s\n", n, double(end) / 1e7);
        CHECK(n == 90 && end > 29000000 && end < 30000000);
        s->Release();
    }
    CHECK(movie::write(m, r, way, [](double d) { return d < 0.3; }) && GetFileAttributesW(m.c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(movie::write(L"Z:\\none\\x.mp4", r, way, nullptr));
    r.close(); _wremove(f.c_str());
    printf("movie: %d good, %d bad\n", good, bad);
    fflush(stdout); ExitProcess(bad != 0);
}
