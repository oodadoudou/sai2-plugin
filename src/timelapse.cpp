#include "timelapse.h"
#include <atomic>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include "bridge.h"
#include "core/reel.h"
#include "edits.h"
#include "live.h"
#include "merged.h"
#include "sai.h"
#include "store.h"

namespace timelapse {
namespace {
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
constexpr int LONGEST = 2560, TICK = 40, SLICE_MS = 7;
constexpr int PATH = 0xb00, NAME = 0xb86;       // of the picture's file, in the canvas

std::atomic<bool> on{false};
std::atomic<int> every{2};
UINT_PTR timer;
int64_t unix_ms() { FILETIME f; GetSystemTimeAsFileTime(&f); return (int64_t(uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - 116444736000000000ll) / 10000; }

// ---- the thread that packs and writes
std::mutex lock;                // jobs, now_
std::condition_variable wake;
std::deque<std::function<void()>> jobs;
bool leaving;
std::thread& worker = *new std::thread;     // never destroyed: a running one would abort SAI2 as it closes
State now_;
void later(std::function<void()> f) { { std::lock_guard<std::mutex> h(lock); jobs.push_back(std::move(f)); } wake.notify_one(); }
void work() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        std::function<void()> f;
        {
            std::unique_lock<std::mutex> h(lock);
            wake.wait(h, [] { return leaving || !jobs.empty(); });
            if (jobs.empty()) return;
            f = std::move(jobs.front());
            jobs.pop_front();
        }
        f();
    }
}

// One canvas, one file. The canvas is known by its undo list, which is never moved.
struct Frame { int64_t ms = 0; int w = 0, h = 0; std::vector<reel::Tile> tiles; };
// The worker's. The first frame waits for a second one: a picture that is only looked at leaves no recording.
struct Reel { std::wstring path; reel::Info info; reel::Writer file; Frame held; int frames = 0; bool begun = false, dead = false; std::atomic<bool> all_next{false}; };
struct Canvas { void* doc; void* list; std::shared_ptr<Reel> reel; reel::Info info; uint32_t last, place; int w = 0, h = 0; bool all = true; ULONGLONG since = GetTickCount64(); };
std::vector<Canvas> open_;

std::wstring clean(std::wstring s) {
    const size_t dot = s.rfind(L'.');
    if (dot != std::wstring::npos && dot) s.resize(dot);
    for (wchar_t& c : s) if (wcschr(L"<>:\"/\\|?*", c) || c < 32) c = L'_';
    return s.empty() ? L"画布" : s.substr(0, 60);
}
std::wstring new_path(const std::wstring& name) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t b[40];
    swprintf(b, 40, L" %04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring p = folder() + L"\\" + clean(name) + b, q = p + L".sai2reel";
    for (int i = 2; GetFileAttributesW(q.c_str()) != INVALID_FILE_ATTRIBUTES; ++i) q = p + L"-" + std::to_wstring(i) + L".sai2reel";
    return q;
}
reel::Info info_of(void* doc) {
    const auto text = [&](int at, size_t most) { const wchar_t* p = &in<wchar_t>(doc, at); return std::wstring(p, wcsnlen(p, most)); };
    reel::Info i{text(PATH, 0x20000), text(NAME, 260)};
    if (i.art.size() > 2000) i.art.clear();
    if (i.name.empty()) i.name = i.art.empty() ? L"新画布" : i.art.substr(i.art.rfind(L'\\') + 1);
    return i;
}
void begin_file(Reel* r) {          // on the worker
    r->begun = true;
    // The recording this picture already has goes on.
    if (!r->info.art.empty()) for (const Item& i : list()) if (!_wcsicmp(i.art.c_str(), r->info.art.c_str())) {
        bool used = false;
        { std::lock_guard<std::mutex> h(lock); used = now_.file == i.path; }
        if (!used) { r->path = i.path; r->frames = i.frames; break; }
    }
    if (r->path.empty()) r->path = new_path(r->info.name);
    if (!r->file.open(r->path, r->info)) { r->dead = true; std::lock_guard<std::mutex> h(lock); now_.trouble = L"录像文件建不了，可能磁盘满了"; }
}

// ---- taking a frame, a little at a time
struct Job { Canvas* c = nullptr; merged::Size size; RECT tiles; int at = 0; std::vector<reel::Tile> got; uint32_t last, place; int64_t ms; } job;
ULONGLONG taken;

bool idle(void* doc) { void* list = doc ? in<void*>(doc, 0x2c0) : nullptr; return list && edits::ready() && merged::calm() && !in<void*>(list, 0xa0) && GetAsyncKeyState(VK_LBUTTON) >= 0; }

void send() {
    std::shared_ptr<Reel> r = job.c->reel;
    auto tiles = std::make_shared<std::vector<reel::Tile>>(std::move(job.got));
    const merged::Size s = job.size;
    const int64_t ms = job.ms;
    job.c->w = s.w; job.c->h = s.h;
    job.c->all = false;
    job.c->last = job.last; job.c->place = job.place;
    job.c = nullptr;
    later([=] {
        if (r->dead) return;
        if (!r->begun) {
            if (r->held.tiles.empty()) { r->held = {ms, s.w, s.h, std::move(*tiles)}; return; }
            begin_file(r.get());
            if (r->dead) return;
            Frame& f = r->held;
            if (r->frames && f.w == s.w && f.h == s.h) {        // it ends with the held one already
                std::vector<reel::Tile> all = std::move(f.tiles);
                const size_t cols = size_t((s.w + 31) / 32);
                for (reel::Tile& t : *tiles) { const size_t i = size_t(t.y) * cols + size_t(t.x); if (i < all.size()) all[i] = t; }
                *tiles = std::move(all);
            } else if (r->file.add(f.ms, f.w, f.h, f.tiles) > 0) ++r->frames;
            f = Frame();
        }
        // After a failed write the file needs everything again.
        const bool part = r->file.wants_all(s.w, s.h) && int(tiles->size()) < ((s.w + 31) / 32) * ((s.h + 31) / 32);
        const int k = part ? -1 : r->file.add(ms, s.w, s.h, *tiles);
        if (k > 0) ++r->frames;
        if (k < 0) r->all_next = true;
        std::lock_guard<std::mutex> h(lock);
        now_.file = r->path;
        now_.frames = r->frames;
        now_.trouble = k < 0 ? L"录像写不进去，可能磁盘满了" : L"";
    });
}
void go_on() {
    void* doc = job.c->doc;
    const ULONGLONG t0 = GetTickCount64();
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    alignas(16) uint16_t t[4096];
    const int cols = job.tiles.right - job.tiles.left, n = cols * int(job.tiles.bottom - job.tiles.top);
    for (; job.at < n; ++job.at) {
        QueryPerformanceCounter(&b);
        if ((b.QuadPart - a.QuadPart) * 1000 / f.QuadPart >= SLICE_MS) return;
        job.got.emplace_back();
        reel::Tile& q = job.got.back();
        q.x = job.tiles.left + job.at % cols; q.y = job.tiles.top + job.at / cols;
        merged::tile(doc, job.size.level, q.x, q.y, t);
        merged::to_screen(t, q.px, 1024);
    }
    taken = t0;
    send();
}
Canvas* canvas_of(void* doc) {
    void* list = in<void*>(doc, 0x2c0);
    for (Canvas& c : open_) if (c.doc == doc && c.list == list) return &c;
    job.c = nullptr;
    auto r = std::make_shared<Reel>();
    r->info = info_of(doc);
    open_.push_back({doc, list, r, r->info, 0xffffffff, 0xffffffff});
    return &open_.back();
}
void CALLBACK tick(HWND, UINT, UINT_PTR, DWORD) {
    // Closed canvases are forgotten at once: SAI2 may use their memory for another one.
    for (size_t i = 0; i < open_.size(); ++i) {
        void* d = sai::at<void*>(sai::host->live.canvases);
        while (d && d != open_[i].doc) d = in<void*>(d, 0);
        if (!d) { job.c = nullptr; open_.erase(open_.begin() + ptrdiff_t(i--)); }
    }
    void* doc = sai::at<void*>(sai::host->filters.doc);
    if (!on && open_.empty()) { KillTimer(nullptr, timer); timer = 0; return; }      // SAI2 is not woken for nothing
    if (!on || !idle(doc)) return;
    if (job.c) { if (job.c->doc == doc) go_on(); else { job.c->all = true; job.c = nullptr; } return; }
    void* list = in<void*>(doc, 0x2c0);
    const uint32_t last = in<uint32_t>(list, 0x60), place = in<uint32_t>(list, 0x70);
    Canvas* c = canvas_of(doc);
    if (c->reel->all_next.exchange(false)) c->all = true;
    if (c->last == last && c->place == place) return;
    if (GetTickCount64() - c->since < 800) return;      // editable layers need a moment to come to life
    if (GetTickCount64() - taken < ULONGLONG(every) * 1000 && !c->all) return;
    const reel::Info i = info_of(doc);
    if (i.art != c->info.art || i.name != c->info.name) {       // saved under a name, or another one
        c->info = i;
        std::shared_ptr<Reel> r = c->reel;
        later([r, i] { r->info = i; if (r->begun && !r->dead) r->file.rename(i); });
    }
    job = Job();
    job.size = merged::fit(doc, LONGEST);
    job.last = last; job.place = place;
    job.ms = unix_ms();
    RECT part;
    const bool known = live::changed_part(doc, &part);
    const int side = 32 << job.size.level, cols = (job.size.w + 31) / 32, rows = (job.size.h + 31) / 32;
    if (c->all || c->w != job.size.w || c->h != job.size.h || !known) job.tiles = {0, 0, cols, rows};
    else job.tiles = {std::max(0L, part.left / side), std::max(0L, part.top / side), std::min(LONG(cols), (part.right + side - 1) / side), std::min(LONG(rows), (part.bottom + side - 1) / side)};
    if (job.tiles.left >= job.tiles.right || job.tiles.top >= job.tiles.bottom) { c->last = last; c->place = place; return; }
    job.c = c;
    go_on();
}
}  // namespace

std::wstring folder() {
    static const std::wstring f = [] { std::wstring p = store::folder(); if (!p.empty()) { p += L"\\timelapse"; CreateDirectoryW(p.c_str(), nullptr); } return p; }();
    return f;
}

void set(bool yes, int seconds) {
    every = std::max(1, std::min(60, seconds));
    if (yes && !reel::available()) yes = false;
    bridge::post([yes] {
        if (on == yes) return;
        job.c = nullptr;
        for (Canvas& c : open_) c.all = true;           // whatever happened in between is one step
        for (Canvas& c : open_) c.last = 0xffffffff;
        on = yes;
        if (on && !timer) timer = SetTimer(nullptr, 0, TICK, tick);
    });
    std::lock_guard<std::mutex> h(lock);
    now_.on = yes;
    if (!yes) now_.trouble.clear();
}
State state() { std::lock_guard<std::mutex> h(lock); return now_; }

void start(bool yes, int seconds) {
    worker = std::thread(work);
    set(yes, seconds);
}
void stop() {
    if (timer) KillTimer(nullptr, timer);
    timer = 0;
    on = false;
    job.c = nullptr;
    open_.clear();
    { std::lock_guard<std::mutex> h(lock); leaving = true; }
    wake.notify_one();
    if (worker.joinable()) worker.join();
}

std::vector<Item> list() {
    std::vector<Item> out;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((folder() + L"\\*.sai2reel").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        const std::wstring p = folder() + L"\\" + d.cFileName;
        reel::Reader r;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !r.open(p)) continue;
        out.push_back({p, r.info().name, r.info().art, r.frames(), r.frames() ? r.when(0) : 0, r.frames() ? r.when(r.frames() - 1) : 0, int64_t(uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow)});
    } while (FindNextFileW(h, &d));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const Item& a, const Item& b) { return a.last > b.last; });
    return out;
}

void let_go(const std::wstring& path) {
    bridge::run([&] {
        job.c = nullptr;
        for (Canvas& c : open_) { std::shared_ptr<Reel> r = c.reel; later([r, path] { if (r->path == path) { r->file.close(); r->dead = true; } }); }
    });
    auto done = std::make_shared<HANDLE>(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    later([done] { SetEvent(*done); });
    WaitForSingleObject(*done, 5000);
    CloseHandle(*done);
    // Its canvas gets a new one with the next step.
    bridge::run([&] { open_.erase(std::remove_if(open_.begin(), open_.end(), [&](const Canvas& c) { return c.reel->path == path; }), open_.end()); });
    std::lock_guard<std::mutex> h(lock);
    if (now_.file == path) { now_.file.clear(); now_.frames = 0; }
}
}  // namespace timelapse
