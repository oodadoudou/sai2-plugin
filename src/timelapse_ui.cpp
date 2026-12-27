#include "timelapse_ui.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include "board.h"
#include "core/reel.h"
#include "form.h"
#include "movie.h"
#include "store.h"
#include "tip.h"
#include "timelapse.h"
#include "tools_ui.h"
#include <shellapi.h>

namespace timelapse_ui {
namespace {
using namespace tools;
namespace G = Gdiplus;
const wchar_t CLASS[] = L"Sai2PluginReels";
constexpr UINT_PTR PLAY = 1, WATCH = 2;
constexpr UINT LISTED = WM_APP;
HWND self;
std::vector<timelapse::Item> items;
std::wstring chosen;                // its path
reel::Reader reader;
int frame, speed = 1, scroll;
bool playing, dragging;
timelapse::State seen;

// A film in the making.
struct Film { std::atomic<double> done{0}; std::atomic<bool> stop{false}, over{false}; std::mutex lock; std::wstring now, said; std::thread thread; };
std::unique_ptr<Film> film;

enum { RECORD, EXPORT, EXPORT_ALL, REMOVE, MORE, BUTTONS };
int hot = -1;
std::wstring name_of(int i) { return i == RECORD ? seen.on ? L"停止录制" : L"开始录制" : i == EXPORT ? film ? L"停止导出" : L"导出 MP4" : i == EXPORT_ALL ? L"全部导出" : i == REMOVE ? L"删除" : L"更多"; }
int px(int v) { return MulDiv(v, window_dpi(self), 96); }
RECT client() { RECT r; GetClientRect(self, &r); return r; }
RECT list_area() { const RECT c = client(); return {px(8), px(8), px(218), c.bottom - px(60)}; }
RECT picture() { const RECT c = client(); return {px(228), px(8), c.right - px(8), c.bottom - px(108)}; }
RECT slider() { const RECT c = client(); return {px(272), c.bottom - px(100), c.right - px(68), c.bottom - px(76)}; }
RECT play_button() { const RECT c = client(); return {px(228), c.bottom - px(100), px(262), c.bottom - px(74)}; }
RECT speed_button() { const RECT c = client(); return {c.right - px(58), c.bottom - px(100), c.right - px(8), c.bottom - px(76)}; }
RECT button(int i) {
    const RECT c = client();
    constexpr int WIDE = 56, GAP = 5;
    const int x = px(8) + i * px(WIDE + GAP);
    return {x, c.bottom - px(52), x + px(WIDE), c.bottom - px(10)};
}
int row_high() { return px(46); }
void again() { if (self) InvalidateRect(self, nullptr, FALSE); }

std::wstring when(int64_t ms, bool time = true) {
    const uint64_t v = uint64_t(ms) * 10000 + 116444736000000000ull;
    FILETIME f{DWORD(v), DWORD(v >> 32)};
    SYSTEMTIME u, t;
    FileTimeToSystemTime(&f, &u);
    SystemTimeToTzSpecificLocalTime(nullptr, &u, &t);
    wchar_t b[60];
    swprintf(b, 60, time ? L"%d 月 %d 日 %02d:%02d" : L"%d 月 %d 日", t.wMonth, t.wDay, t.wHour, t.wMinute);
    return b;
}
std::wstring megabytes(int64_t b) { wchar_t s[40]; swprintf(s, 40, b < 10 << 20 ? L"%.1f MB" : L"%.0f MB", double(b) / 1048576); return s; }

void choose(const std::wstring& path, bool keep_place) {
    const int before = frame;
    const bool end = frame >= reader.frames() - 1;
    chosen = path;
    reader.close();
    if (!path.empty()) reader.open(path);
    frame = keep_place && !end ? min(before, reader.frames() - 1) : reader.frames() - 1;
    if (!keep_place) playing = false;
    if (frame >= 0) reader.show(frame);
}
void refresh() {        // reading them all may take a while
    HWND h = self;
    std::thread([h] { auto* l = new std::vector<timelapse::Item>(timelapse::list()); if (!PostMessageW(h, LISTED, 0, LPARAM(l))) delete l; }).detach();
}

void paint(Buffer& b) {
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    const uint32_t panel = host.look(theme::PANEL), ink = host.look(theme::TEXT), soft = mix(panel, ink, 0.6), sel = host.look(theme::SELECTED), bar = host.look(theme::ACCENT);
    g.Clear(argb(panel));
    G::Pen edge(argb(host.look(theme::BORDER)));
    // the recordings
    const RECT l = list_area();
    g.DrawRectangle(&edge, INT(l.left), INT(l.top), INT(l.right - l.left - 1), INT(l.bottom - l.top - 1));
    g.SetClip(G::Rect(l.left + 1, l.top + 1, l.right - l.left - 2, l.bottom - l.top - 2));
    const int lines = int(l.bottom - l.top) / row_high();
    scroll = max(0, min(scroll, int(items.size()) - lines));
    for (int i = scroll; i < int(items.size()) && i <= scroll + lines; ++i) {
        const auto& t = items[size_t(i)];
        const int y = l.top + 1 + (i - scroll) * row_high();
        if (t.path == chosen) { G::SolidBrush s(argb(sel)); g.FillRectangle(&s, INT(l.left + 1), y, INT(l.right - l.left - 2), row_high()); }
        const bool live = seen.on && t.path == seen.file;
        if (live) { g.SetSmoothingMode(G::SmoothingModeAntiAlias); G::SolidBrush red(G::Color(224, 60, 60)); g.FillEllipse(&red, INT(l.right - px(18)), y + px(9), px(8), px(8)); g.SetSmoothingMode(G::SmoothingModeDefault); }
        text(g, t.name, {l.left + px(8), y + px(3), l.right - px(22), y + px(25)}, px(13), ink, 0);
        text(g, when(t.last) + L" · " + std::to_wstring(live ? max(t.frames, seen.frames) : t.frames) + L" 帧 · " + megabytes(t.bytes), {l.left + px(8), y + px(23), l.right - px(4), y + px(42)}, px(11), soft, 0);
    }
    g.ResetClip();
    if (items.empty()) text(g, L"还没有录像", {l.left, l.top + px(20), l.right, l.top + px(44)}, px(13), soft);
    // the picture
    const RECT p = picture();
    G::SolidBrush dim(argb(mix(panel, ink, 0.12)));
    g.FillRectangle(&dim, INT(p.left), INT(p.top), INT(p.right - p.left), INT(p.bottom - p.top));
    const int n = reader.frames();
    if (frame >= 0 && reader.w && !reader.px.empty()) {
        const double k = min(double(p.right - p.left - px(12)) / reader.w, double(p.bottom - p.top - px(12)) / reader.h);
        const int w = max(1, int(reader.w * k)), h = max(1, int(reader.h * k));
        g.Flush(G::FlushIntentionSync);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), reader.w, -reader.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        SetStretchBltMode(b.dc, playing || dragging ? COLORONCOLOR : HALFTONE);
        SetBrushOrgEx(b.dc, 0, 0, nullptr);
        StretchDIBits(b.dc, (p.left + p.right - w) / 2, (p.top + p.bottom - h) / 2, w, h, 0, 0, reader.w, reader.h, reader.px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    } else text(g, seen.on ? L"正在录" : L"还没有录像", p, px(13), soft);
    // place, and how fast
    icon::button(g, playing ? icon::PAUSE : icon::PLAY, play_button(), window_dpi(self), playing, n > 1);
    wchar_t s[80];
    swprintf(s, 80, L"%d×", speed);
    tab(g, s, speed_button(), px(13), false);
    const RECT q = slider();
    const int mid = (q.top + q.bottom) / 2, at = q.left + (n > 1 ? int(double(q.right - q.left) * max(0, frame) / (n - 1)) : 0);
    G::SolidBrush track(argb(mix(panel, ink, 0.25))), full(argb(bar)), knob(argb(ink));
    g.FillRectangle(&track, INT(q.left), mid - px(2), INT(q.right - q.left), px(4));
    g.FillRectangle(&full, INT(q.left), mid - px(2), at - INT(q.left), px(4));
    g.FillRectangle(&knob, at - px(3), mid - px(8), px(6), px(16));
    std::wstring line;
    if (film) { std::lock_guard<std::mutex> hold(film->lock); swprintf(s, 80, L"正在导出 %d%%：", int(film->done * 100)); line = s + film->now; }
    else if (!seen.trouble.empty()) line = seen.trouble;
    else if (n) { swprintf(s, 80, L"第 %d / %d 帧　", frame + 1, n); line = s + when(reader.when(frame)); }
    text(g, line, {px(228), q.bottom + px(4), b.w - px(8), q.bottom + px(26)}, px(12), soft, 0);
    const icon::Id icons[BUTTONS] = {seen.on ? icon::STOP : icon::RECORD, film ? icon::CLOSE : icon::EXPORT, icon::EXPORT_ALL, icon::TRASH, icon::MORE};
    const bool can[BUTTONS] = {true, film || n > 0, !film && !items.empty(), !film && !chosen.empty(), true};
    for (int i = 0; i < BUTTONS; ++i) icon::tile(g, icons[i], name_of(i).c_str(), button(i), window_dpi(self), i == RECORD && seen.on, can[i], hot == i);
}

bool ask_way(movie::Way* way, int frames) {
    static std::wstring seconds = L"0", hold = L"2", longest = L"1920", shape = L"和画布一样", mark;
    const std::vector<std::wstring> shapes{L"和画布一样", L"1 : 1", L"16 : 9", L"9 : 16"};
    std::vector<form::Field> f{{L"视频多少秒（0：每帧都放）", seconds, true, 0, 3600}, {L"最后停留几秒", hold, true, 0, 60}, {L"长边像素", longest, true, 240, 3840}, {L"画面比例", shape, false, 0, 0, false, shapes}, {L"右下角的字（可以不填）", mark, false, 0, 0, true}};
    const auto read = [&](const std::vector<form::Field>& v) {
        movie::Way w;
        w.seconds = max(0, v[0].get()); w.hold = max(0, v[1].get()); w.longest = v[2].get();
        w.shape = int(std::find(shapes.begin(), shapes.end(), v[3].value) - shapes.begin());
        w.mark = v[4].value;
        return w;
    };
    const bool ok = form::ask(self, L"导出 MP4", &f, [&](const std::vector<form::Field>& v) {
        const movie::Way w = read(v);
        wchar_t b[200];
        const double t = double(movie::length_of(frames, w)) / movie::FPS;
        swprintf(b, 200, frames ? L"%d 帧，%.1f 秒" : L"", frames, t);
        return std::wstring(b);
    });
    if (!ok) return false;
    seconds = f[0].value; hold = f[1].value; longest = f[2].value; shape = f[3].value; mark = f[4].value;
    *way = read(f);
    return true;
}
void make(const std::vector<std::pair<std::wstring, std::wstring>>& what, const movie::Way& way) {     // from, to
    film.reset(new Film);
    Film* m = film.get();
    m->thread = std::thread([m, what, way] {
        int good = 0;
        for (size_t i = 0; i < what.size() && !m->stop; ++i) {
            { std::lock_guard<std::mutex> hold(m->lock); m->now = what[i].second.substr(what[i].second.rfind(L'\\') + 1); }
            reel::Reader r;
            const wchar_t* wrong = r.open(what[i].first) ? movie::write(what[i].second, r, way, [&](double d) { m->done = (double(i) + d) / double(what.size()); return !m->stop; }) : L"录像打不开";
            if (wrong && !m->stop) { std::lock_guard<std::mutex> hold(m->lock); m->said += m->now + L"：" + wrong + L"。\n"; } else if (!wrong) ++good;
        }
        { std::lock_guard<std::mutex> hold(m->lock); if (good && !m->stop) m->said = L"导出好了 " + std::to_wstring(good) + L" 个视频。\n" + m->said; }
        m->over = true;
    });
}
std::wstring stem(const std::wstring& path) { const size_t a = path.rfind(L'\\') + 1; return path.substr(a, path.rfind(L'.') - a); }

void press(int i) {
    switch (i) {
    case RECORD:
        settings->reel_on = !seen.on;
        timelapse::set(settings->reel_on, settings->reel_every);
        store::save_tools(*settings);
        if (host.changed) host.changed();
        seen = timelapse::state();
        if (!settings->reel_on) refresh();
        if (settings->reel_on && !seen.on) form::say(self, L"缩时", L"这台电脑的 Windows 太旧，录不了。");
        break;
    case EXPORT: {
        if (film) { film->stop = true; break; }
        movie::Way way;
        std::wstring path = stem(chosen);
        if (!reader.frames() || !ask_way(&way, reader.frames()) || !form::file(self, true, L"导出 MP4", L"视频 (*.mp4)\0*.mp4\0\0", L"mp4", &path)) break;
        make({{chosen, path}}, way);
        break;
    }
    case EXPORT_ALL: {
        movie::Way way;
        std::wstring dir;
        if (film || items.empty() || !ask_way(&way, 0) || !form::folder(self, L"视频放到哪个文件夹", &dir)) break;
        std::vector<std::pair<std::wstring, std::wstring>> what;
        for (auto& t : items) if (t.frames) {
            std::wstring to = dir + L"\\" + stem(t.path) + L".mp4";
            for (int k = 2; GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES; ++k) to = dir + L"\\" + stem(t.path) + L" (" + std::to_wstring(k) + L").mp4";
            what.push_back({t.path, to});
        }
        if (!what.empty()) make(what, way);
        break;
    }
    case REMOVE: {
        if (chosen.empty() || film) break;
        std::wstring name;
        for (auto& t : items) if (t.path == chosen) name = t.name;
        if (form::say(self, L"缩时", L"把「" + name + L"」的录像放进回收站？画本身不受影响。", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) break;
        const std::wstring path = chosen;
        choose(L"", false);
        timelapse::let_go(path);
        std::wstring from = path + L'\0';
        SHFILEOPSTRUCTW o{};
        o.hwnd = self;
        o.wFunc = FO_DELETE;
        o.pFrom = from.c_str();
        o.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
        SHFileOperationW(&o);
        refresh();
        break;
    }
    case MORE: {
        board::Part every{board::Part::TILES, L"几秒一帧"}, folder{board::Part::LIST};
        for (int s : {1, 2, 5, 10}) every.items.push_back({100 + s, icon::CLOCK, std::to_wstring(s) + L" 秒", settings->reel_every == s});
        folder.items = {{1, icon::OPEN, L"录像文件夹"}};
        const int c = board::pick_under(self, button(MORE), {every, folder});
        if (c > 100) { settings->reel_every = c - 100; timelapse::set(seen.on, settings->reel_every); store::save_tools(*settings); }
        if (c == 1) ShellExecuteW(self, L"open", timelapse::folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    }
    }
    again();
}
void go(int i) { frame = max(0, min(i, reader.frames() - 1)); if (reader.frames()) reader.show(frame); again(); }
void slide(int x) { const RECT q = slider(); if (reader.frames() > 1) go(int(double(x - q.left) / (q.right - q.left) * (reader.frames() - 1) + 0.5)); }
void watch() {
    const timelapse::State s = timelapse::state();
    if (s.on != seen.on || s.file != seen.file || s.trouble != seen.trouble) { seen = s; refresh(); again(); }
    if (s.frames != seen.frames) {      // the one on show grows
        seen = s;
        if (chosen == s.file && !playing && !dragging) choose(chosen, true);
        again();
    }
    if (film) {
        again();
        if (film->over) {
            film->thread.join();
            const std::wstring said = film->said;
            film.reset();
            again();
            if (!said.empty()) form::say(self, L"缩时", said);
        }
    }
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const POINT at{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_CREATE: self = h; seen = timelapse::state(); scroll = 0; playing = dragging = false; SetTimer(h, WATCH, 250, nullptr); refresh(); return 0;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_EXITSIZEMOVE: remember(h, &settings->reels); store::save_tools(*settings); back_to_sai(); return 0;
    case WM_GETMINMAXINFO: if (self) reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {px(560), px(360)}; return 0;
    case WM_SIZE: again(); return 0;
    case WM_MOUSEWHEEL: scroll -= GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA; again(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); static Buffer b; if (b.size(r.right, r.bottom)) { paint(b); BitBlt(dc, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY); } EndPaint(h, &ps); return 0; }
    case WM_TIMER:
        if (w == WATCH) watch();
        if (w == PLAY && playing) { if (frame >= reader.frames() - 1) { playing = false; KillTimer(h, PLAY); again(); } else go(frame + speed); }
        return 0;
    case LISTED: {
        std::unique_ptr<std::vector<timelapse::Item>> got(reinterpret_cast<std::vector<timelapse::Item>*>(l));
        items = *got;
        bool there = false;
        for (auto& t : items) there |= t.path == chosen;
        if (!there) choose(items.empty() ? L"" : items[0].path, false);
        again();
        return 0;
    }
    case WM_LBUTTONDOWN: {
        tip::off();
        for (int i = 0; i < BUTTONS; ++i) { const RECT r = button(i); if (PtInRect(&r, at)) { press(i); return 0; } }
        const RECT li = list_area(), pl = play_button(), sp = speed_button(), sl = slider();
        if (PtInRect(&li, at)) { const int i = scroll + (at.y - li.top - 1) / row_high(); if (i >= 0 && i < int(items.size())) choose(items[size_t(i)].path, false); }
        else if (PtInRect(&pl, at) && reader.frames() > 1) { playing = !playing; if (playing) { if (frame >= reader.frames() - 1) go(0); SetTimer(h, PLAY, 33, nullptr); } else KillTimer(h, PLAY); }
        else if (PtInRect(&sp, at)) speed = speed >= 16 ? 1 : speed * 2;
        else if (at.y >= sl.top && at.y < sl.bottom && at.x >= sl.left - px(6) && at.x < sl.right + px(6)) { playing = false; dragging = true; SetCapture(h); slide(at.x); }
        again();
        return 0;
    }
    case WM_MOUSELEAVE: tip::off(); if (hot >= 0) { hot = -1; again(); } return 0;
    case WM_MOUSEMOVE:
        if (dragging) slide(at.x);
        else { const int i = tip::over(h, at, BUTTONS, button, name_of); if (i != hot) { hot = i; again(); } }
        return 0;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED: if (dragging) { dragging = false; if (m == WM_LBUTTONUP) ReleaseCapture(); again(); } return 0;
    case WM_CLOSE: if (!IsWindowEnabled(h)) return 0;
        if (film && form::say(h, L"缩时", L"视频还在导出，关掉窗口就不导了。关掉吗？", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return 0;
        remember(h, &settings->reels); store::save_tools(*settings); DestroyWindow(h); back_to_sai(); return 0;
    case WM_DESTROY: if (film) { film->stop = true; film->thread.join(); film.reset(); } reader.close(); chosen.clear(); items.clear(); self = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

void toggle() { if (self) SendMessageW(self, WM_CLOSE, 0, 0); else make_window(CLASS, L"缩时", proc, settings->reels, 760, 520); }
bool open() { return self != nullptr; }
void look_changed() { if (self) { dress(self); again(); } }
void close() { if (self) DestroyWindow(self); UnregisterClassW(CLASS, module_); }
}  // namespace timelapse_ui
