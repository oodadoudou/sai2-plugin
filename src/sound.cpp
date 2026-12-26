#include "sound.h"
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#include <math.h>
#include <thread>
#include "core/pen_noise.h"
#include "deep.h"

namespace sound {
namespace {
std::atomic<bool> on{false};
std::atomic<int> kind{0}, volume{40};
std::thread& player = *new std::thread;     // never destroyed: a running one would abort SAI2 as it closes

void play() {
    // Loaded only when it is wanted.
    HMODULE m = LoadLibraryExW(L"winmm.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return;
#define GET(name) const auto name##_ = reinterpret_cast<decltype(&name)>(reinterpret_cast<void*>(GetProcAddress(m, #name)))
    GET(waveOutOpen); GET(waveOutPrepareHeader); GET(waveOutUnprepareHeader); GET(waveOutWrite); GET(waveOutReset); GET(waveOutClose);
#undef GET
    constexpr int N = PenNoise::RATE / 100, BUFFERS = 4;
    static int16_t data[BUFFERS][N];
    WAVEHDR head[BUFFERS] = {};
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, PenNoise::RATE, PenNoise::RATE * 2, 2, 16, 0};
    HWAVEOUT out = nullptr;
    PenNoise pen;
    POINT last{};
    GetCursorPos(&last);
    float speed = 0;
    ULONGLONG quiet = GetTickCount64(), t0 = quiet;
    bool before = false;
    while (on) {
        const bool drawing = deep::drawing(), down = drawing && !before;
        before = drawing;
        if (!out) {         // nothing is held open while nothing is drawn
            if (!drawing) { Sleep(15); GetCursorPos(&last); t0 = GetTickCount64(); continue; }
            if (waveOutOpen_(&out, WAVE_MAPPER, &f, DWORD_PTR(done), 0, CALLBACK_EVENT)) { out = nullptr; Sleep(2000); continue; }
            for (int i = 0; i < BUFFERS; ++i) { head[i] = {}; head[i].lpData = reinterpret_cast<LPSTR>(data[i]); head[i].dwBufferLength = sizeof data[i]; waveOutPrepareHeader_(out, &head[i], sizeof head[i]); head[i].dwFlags |= WHDR_DONE; }
            quiet = GetTickCount64();
        }
        POINT p;
        GetCursorPos(&p);
        const ULONGLONG t = GetTickCount64();
        if (down) { speed = 0; last = p; t0 = t; }        // moving above the paper makes no sound
        if (t - t0 >= 15) { const float v = hypotf(float(p.x - last.x), float(p.y - last.y)) * 1000 / float(t - t0); speed += (v - speed) * 0.5f; last = p; t0 = t; }
        if (drawing) quiet = t;
        bool wrote = false;
        for (WAVEHDR& h : head) if (h.dwFlags & WHDR_DONE) { h.dwFlags &= ~DWORD(WHDR_DONE); pen.fill(reinterpret_cast<int16_t*>(h.lpData), N, drawing ? speed : 0, kind, float(volume) / 100); waveOutWrite_(out, &h, sizeof h); wrote = true; }
        if (!wrote) WaitForSingleObject(done, 20);
        if (t - quiet > 3000) { waveOutReset_(out); for (WAVEHDR& h : head) waveOutUnprepareHeader_(out, &h, sizeof h); waveOutClose_(out); out = nullptr; }
    }
    if (out) { waveOutReset_(out); for (WAVEHDR& h : head) waveOutUnprepareHeader_(out, &h, sizeof h); waveOutClose_(out); }
    CloseHandle(done);
    FreeLibrary(m);
}
}  // namespace

void set(bool want, int k, int v) {
    kind = k; volume = v;
    if (want == on) return;
    if (!want) { stop(); return; }
    on = true;
    player = std::thread(play);
}
void stop() { on = false; if (player.joinable()) player.join(); }
}  // namespace sound
