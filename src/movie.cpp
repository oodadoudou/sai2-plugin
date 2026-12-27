#include "movie.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
using std::max;
using std::min;
#include <objidl.h>
#include <gdiplus.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

namespace movie {
namespace {
namespace G = Gdiplus;
template <class T> struct Ptr {         // releases itself
    T* p = nullptr;
    ~Ptr() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
};
// Not linked: the plugin must start on a Windows without them (the N editions).
struct Mf {
    HRESULT(WINAPI* start)(ULONG, DWORD);
    HRESULT(WINAPI* stop)();
    HRESULT(WINAPI* type)(IMFMediaType**);
    HRESULT(WINAPI* sample)(IMFSample**);
    HRESULT(WINAPI* buffer)(DWORD, IMFMediaBuffer**);
    HRESULT(WINAPI* sink)(LPCWSTR, IMFByteStream*, IMFAttributes*, IMFSinkWriter**);
    bool load() {
        HMODULE a = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), b = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!a || !b) return false;
        start = reinterpret_cast<decltype(start)>(reinterpret_cast<void*>(GetProcAddress(a, "MFStartup")));
        stop = reinterpret_cast<decltype(stop)>(reinterpret_cast<void*>(GetProcAddress(a, "MFShutdown")));
        type = reinterpret_cast<decltype(type)>(reinterpret_cast<void*>(GetProcAddress(a, "MFCreateMediaType")));
        sample = reinterpret_cast<decltype(sample)>(reinterpret_cast<void*>(GetProcAddress(a, "MFCreateSample")));
        buffer = reinterpret_cast<decltype(buffer)>(reinterpret_cast<void*>(GetProcAddress(a, "MFCreateMemoryBuffer")));
        sink = reinterpret_cast<decltype(sink)>(reinterpret_cast<void*>(GetProcAddress(b, "MFCreateSinkWriterFromURL")));
        return start && stop && type && sample && buffer && sink;
    }
};
void pair(IMFMediaType* t, const GUID& key, UINT32 a, UINT32 b) { t->SetUINT64(key, UINT64(a) << 32 | b); }

// BT.709, 16 to 235. Done here: Windows's own step takes the older standard whatever the file says.
void to_nv12(const uint32_t* px, int w, int h, uint8_t* to) {
    uint8_t* uv = to + size_t(w) * size_t(h);
    for (int i = 0; i < w * h; ++i) { const int r = px[i] >> 16 & 255, g = px[i] >> 8 & 255, b = px[i] & 255; to[i] = uint8_t((11966 * r + 40254 * g + 4064 * b + (16 << 16) + 32768) >> 16); }
    for (int y = 0; y < h; y += 2) for (int x = 0; x < w; x += 2) {
        int r = 0, g = 0, b = 0;
        for (int k : {y * w + x, y * w + x + 1, (y + 1) * w + x, (y + 1) * w + x + 1}) { r += px[k] >> 16 & 255; g += px[k] >> 8 & 255; b += px[k] & 255; }
        *uv++ = uint8_t((-6596 * r - 22189 * g + 28785 * b + (128 << 18) + 131072) >> 18);
        *uv++ = uint8_t((28785 * r - 26145 * g - 2640 * b + (128 << 18) + 131072) >> 18);
    }
}

using Draw = std::function<bool(int, std::vector<uint32_t>*)>;       // false: as before
HRESULT encode(const Mf& mf, const std::wstring& path, int w, int h, int fps, int total, const Draw& draw, const std::function<bool(double)>& step, bool* stopped) {
    Ptr<IMFSinkWriter> out;
    HRESULT e = mf.sink(path.c_str(), nullptr, nullptr, &out);
    if (FAILED(e)) return e;
    DWORD stream = 0;
    {
        Ptr<IMFMediaType> to, from;
        if (FAILED(e = mf.type(&to)) || FAILED(e = mf.type(&from))) return e;
        for (IMFMediaType* t : {to.p, from.p}) {
            t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            pair(t, MF_MT_FRAME_SIZE, UINT32(w), UINT32(h));
            pair(t, MF_MT_FRAME_RATE, UINT32(fps), 1);
            pair(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);        // said in the file, or each player guesses its own
            t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
            t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
            t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        }
        to->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        to->SetUINT32(MF_MT_AVG_BITRATE, UINT32(min(40e6, max(2e6, double(w) * h * max(fps, 12) * 0.14))));
        from->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        from->SetUINT32(MF_MT_DEFAULT_STRIDE, UINT32(w));
        if (FAILED(e = out->AddStream(to.p, &stream)) || FAILED(e = out->SetInputMediaType(stream, from.p, nullptr)) || FAILED(e = out->BeginWriting())) return e;
    }
    std::vector<uint32_t> film(size_t(w) * size_t(h), 0xffffffff);
    std::vector<uint8_t> yuv(film.size() * 3 / 2);
    for (int i = 0; i < total; ++i) {
        if (step && !step(double(i) / total)) { *stopped = true; return E_ABORT; }
        if (draw(i, &film)) to_nv12(film.data(), w, h, yuv.data());
        Ptr<IMFMediaBuffer> b;
        Ptr<IMFSample> one;
        BYTE* to;
        const DWORD bytes = DWORD(yuv.size());
        if (FAILED(e = mf.buffer(bytes, &b)) || FAILED(e = b->Lock(&to, nullptr, nullptr))) return e;
        memcpy(to, yuv.data(), bytes);
        b->Unlock();
        b->SetCurrentLength(bytes);
        const LONGLONG t0 = LONGLONG(i) * 10000000 / fps, t1 = LONGLONG(i + 1) * 10000000 / fps;
        if (FAILED(e = mf.sample(&one)) || FAILED(e = one->AddBuffer(b.p)) || FAILED(e = one->SetSampleTime(t0)) || FAILED(e = one->SetSampleDuration(t1 - t0)) || FAILED(e = out->WriteSample(stream, one.p))) return e;
    }
    return out->Finalize();
}
void paint(reel::Reader& r, const Way& way, int w, int h, std::vector<uint32_t>& film) {
    G::Bitmap to(w, h, w * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(film.data())), from(r.w, r.h, r.w * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(r.px.data()));
    G::Graphics g(&to);
    g.Clear(G::Color(255, 255, 255));
    g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(G::PixelOffsetModeHighQuality);
    const double k = min(double(w) / r.w, double(h) / r.h);
    const G::RectF at(G::REAL((w - r.w * k) / 2), G::REAL((h - r.h * k) / 2), G::REAL(r.w * k), G::REAL(r.h * k));
    G::ImageAttributes edge;
    edge.SetWrapMode(G::WrapModeTileFlipXY);        // or the border turns grey
    g.DrawImage(&from, at, 0, 0, G::REAL(r.w), G::REAL(r.h), G::UnitPixel, &edge);
    if (!way.mark.empty()) {
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        const G::REAL size = G::REAL(max(12, min(w, h) / 32));
        G::FontFamily fam(L"Microsoft YaHei UI");
        G::StringFormat f;
        f.SetAlignment(G::StringAlignmentFar);
        f.SetLineAlignment(G::StringAlignmentFar);
        G::GraphicsPath p;
        p.AddString(way.mark.c_str(), -1, &fam, G::FontStyleRegular, size, G::RectF(size / 2, size / 2, G::REAL(w) - size, G::REAL(h) - size), &f);
        G::Pen dark(G::Color(110, 0, 0, 0), size / 7);
        dark.SetLineJoin(G::LineJoinRound);
        G::SolidBrush light(G::Color(235, 255, 255, 255));
        g.DrawPath(&dark, &p);
        g.FillPath(&light, &p);
    }
    g.Flush(G::FlushIntentionSync);
}
const wchar_t* finish(const std::wstring& path, const std::function<HRESULT(const Mf&, bool*)>& go) {
    Mf mf;
    if (!mf.load()) return L"这台电脑的 Windows 没有视频组件（N 版要先装「媒体功能包」）";
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT e = mf.start(MF_VERSION, MFSTARTUP_LITE);
    bool stopped = false;
    if (SUCCEEDED(e)) { e = go(mf, &stopped); mf.stop(); }
    if (SUCCEEDED(com)) CoUninitialize();
    if (SUCCEEDED(e)) return nullptr;
    DeleteFileW(path.c_str());
    if (stopped) return L"停下了";
    return e == HRESULT_FROM_WIN32(ERROR_DISK_FULL) ? L"磁盘满了" : e == E_ACCESSDENIED || e == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) ? L"文件写不进去，可能正被别的程序打开" : L"视频没能写成";
}
}  // namespace

void size_of(const reel::Reader& r, const Way& way, int* w, int* h) {
    int a, b;
    r.largest(&a, &b);
    double x = max(1, a), y = max(1, b);
    const double shapes[] = {x / y, 1, 16.0 / 9, 9.0 / 16}, s = shapes[way.shape < 0 || way.shape > 3 ? 0 : way.shape];
    if (way.shape) { if (x / y > s) y = x / s; else x = y * s; }
    const double k = way.longest / max(x, y);
    *w = max(16, int(x * k / 2 + 0.5) * 2);
    *h = max(16, int(y * k / 2 + 0.5) * 2);
}
int length_of(int frames, const Way& way) { return max(1, way.seconds > 0 ? int(way.seconds * FPS + 0.5) : frames) + int(way.hold * FPS + 0.5); }
int source_of(int i, int frames, const Way& way) {
    const int run = length_of(frames, way) - int(way.hold * FPS + 0.5);
    return i >= run - 1 ? frames - 1 : int(int64_t(i) * frames / run);
}

const wchar_t* write(const std::wstring& path, reel::Reader& r, const Way& way, std::function<bool(double)> step) {
    if (!r.frames()) return L"这段录像里还没有画面";
    int w, h, shown = -1;
    size_of(r, way, &w, &h);
    const wchar_t* wrong = finish(path, [&](const Mf& mf, bool* stopped) {
        return encode(mf, path, w, h, FPS, length_of(r.frames(), way), [&](int i, std::vector<uint32_t>* film) {
            const int s = source_of(i, r.frames(), way);
            if (s == shown || !r.show(s)) return false;
            shown = s;
            paint(r, way, w, h, *film);
            return true;
        }, step, stopped);
    });
    if (!wrong && step) step(1);
    return wrong;
}
const wchar_t* write(const std::wstring& path, const Strip& s) {
    return finish(path, [&](const Mf& mf, bool* stopped) {
        return encode(mf, path, s.w, s.h, s.fps, s.count, [&](int i, std::vector<uint32_t>* film) {
            const uint32_t* px = s.frame(i);
            if (px) film->assign(px, px + film->size());
            return px != nullptr;
        }, nullptr, stopped);
    });
}
}  // namespace movie
