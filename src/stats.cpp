#include "stats.h"
#include <stdio.h>
#include <atomic>
#include <mutex>
#include "bridge.h"
#include "core/diary.h"
#include "engine.h"
#include "sai.h"
#include "view.h"
#include "store.h"
#include "tools_ui.h"

namespace stats {
namespace {
using namespace tools;
namespace G = Gdiplus;
constexpr int LOOK_MS = 100, SAVE_MS = 10000, REST_MS = 60000;
const wchar_t STRIP[] = L"Sai2PluginStrip", CLASS[] = L"Sai2PluginDiary";
diary::Book book;
std::mutex lock;                // the book: SAI2's thread adds, ours reads
HWND strip, self;
UINT_PTR look_timer, save_timer;
std::atomic<bool> waiting{false};
bool safe_to_save = true;
int span;                       // 0 today, 1 seven days, 2 thirty, 3 everything
int scroll;
std::wstring shown;

template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
std::wstring file() { return store::folder() + L"\\diary.txt"; }
int today() { SYSTEMTIME t; GetLocalTime(&t); return t.wYear * 10000 + t.wMonth * 100 + t.wDay; }

void look() {                   // on SAI2's thread
    diary::Sample s;
    void* doc = sai::at<void*>(sai::host->filters.doc);
    void* list = doc ? in<void*>(doc, 0x2c0) : nullptr;
    if (list && in<void*>(list, 0xa0)) return;      // an entry is being written: next time
    s.ms = int64_t(GetTickCount64());
    s.date = today();
    if (list) {
        s.canvas = list;
        s.last = in<uint32_t>(list, 0x60);
        s.place = in<uint32_t>(list, 0x70);
        std::lock_guard<std::mutex> hold(lock);
        const uint32_t seen = book.seen(list);
        int left = 1000;
        if (seen) for (void* e = in<void*>(list, 0x18); e && in<uint32_t>(e, 0x20) > seen && left--; e = in<void*>(e, 8)) s.strokes += in<int>(e, 0x44) == 1;
    }
    if (s.strokes) if (void* tool = sai::at<void*>(sai::host->tool)) {
        const wchar_t* name = &in<wchar_t>(tool, 0xc8);
        s.brush = theme::utf8(std::wstring(name, wcsnlen(name, 32)));
    }
    DWORD pid = 0;
    LASTINPUTINFO input{sizeof input, 0};
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    s.working = pid == GetCurrentProcessId() && GetLastInputInfo(&input) && GetTickCount() - input.dwTime < DWORD(REST_MS);
    std::lock_guard<std::mutex> hold(lock);
    book.sample(s);
}

std::wstring wide(const std::string& s) { return theme::wide(s); }
std::wstring line() {
    std::lock_guard<std::mutex> hold(lock);
    const diary::Day d = book.day(today());
    wchar_t b[120];
    swprintf(b, 120, L"今天 %ls　%d 笔　撤回 %d", wide(diary::clock(d.active)).c_str(), d.strokes, d.undos);
    return b;
}
void save() {
    std::string text;
    { std::lock_guard<std::mutex> hold(lock); if (!book.changed || !safe_to_save) return; text = book.text(); book.changed = false; }
    if (!store::folder().empty()) store::write_file(file(), text);
}

void CALLBACK on_time(HWND, UINT, UINT_PTR id, DWORD) {
    if (id == save_timer) { save(); return; }
    static int back;                // nothing is drawn behind another program: once a second is enough
    if ((view::front() || ++back % 10 == 0) && !waiting.exchange(true)) bridge::post([] { look(); waiting = false; });
    const std::wstring now = line();
    if (now == shown) return;
    shown = now;
    if (strip) InvalidateRect(strip, nullptr, FALSE);
    if (self) InvalidateRect(self, nullptr, FALSE);
}

void paint_strip(HDC dc, const RECT& r) {
    static Buffer b;
    if (!b.size(r.right, r.bottom)) return;
    { G::Graphics g(b.dc); g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit); g.Clear(argb(host.look(theme::PANEL))); text(g, shown, r, r.bottom * 0.62, host.look(theme::TEXT), 2); }
    BitBlt(dc, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY);
}
LRESULT CALLBACK strip_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONUP: toggle(); return 0;
    case WM_NCDESTROY: save(); strip = nullptr; break;      // SAI2 ends
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); paint_strip(dc, r); EndPaint(h, &ps); return 0; }
    }
    return DefWindowProcW(h, m, w, l);
}

int px(int v) { return MulDiv(v, window_dpi(self), 96); }
RECT span_tab(int i) { RECT r; GetClientRect(self, &r); const int gap = px(6), w = (r.right - px(24) - 3 * gap) / 4; return {px(12) + i * (w + gap), px(10), px(12) + i * (w + gap) + w, px(36)}; }

std::wstring spell(int64_t ms) {
    wchar_t b[60];
    const int h = int(ms / 3600000), m = int(ms / 60000 % 60);
    if (h) swprintf(b, 60, L"%d 小时 %d 分", h, m); else swprintf(b, 60, L"%d 分", m);
    return b;
}

void paint(Buffer& b) {
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    const uint32_t panel = host.look(theme::PANEL), ink = host.look(theme::TEXT), soft = mix(panel, ink, 0.65), bar = host.look(theme::ACCENT);
    g.Clear(argb(panel));
    const wchar_t* const SPANS[] = {L"今天", L"7 天", L"30 天", L"全部"};
    for (int i = 0; i < 4; ++i) tab(g, SPANS[i], span_tab(i), px(13), i == span);
    diary::Day d;
    std::vector<int64_t> week;
    {
        std::lock_guard<std::mutex> hold(lock);
        const int t = today();
        d = span == 0 ? book.day(t) : span == 1 ? book.last(t, 7) : span == 2 ? book.last(t, 30) : book.total();
        for (int i = 6; i >= 0; --i) week.push_back(book.day(diary::back(t, i)).active);
    }
    int y = px(48);
    auto row = [&](const wchar_t* a, const std::wstring& v) { text(g, a, {px(14), y, b.w / 2, y + px(24)}, px(13), soft, 0); text(g, v, {b.w / 3, y, b.w - px(14), y + px(24)}, px(14), ink, 2); y += px(24); };
    row(L"在画", spell(d.active));
    row(L"开着没动", spell(d.idle));
    row(L"笔数", std::to_wstring(d.strokes));
    row(L"撤回", std::to_wstring(d.undos));
    // The last seven days, a column each.
    y += px(8);
    const int high = px(46), w = (b.w - px(28)) / 7;
    int64_t most = 60000;
    for (int64_t v : week) most = max(most, v);
    G::SolidBrush fill(argb(bar)), base(argb(mix(panel, ink, 0.15)));
    for (int i = 0; i < 7; ++i) {
        const int x = px(14) + i * w, hh = int(double(high) * double(week[size_t(i)]) / double(most) + 0.5);
        g.FillRectangle(&base, x + w / 6, y + high - 1, w * 2 / 3, 1);
        g.FillRectangle(&fill, x + w / 6, y + high - hh, w * 2 / 3, hh);
        const int date = diary::back(today(), 6 - i);
        text(g, std::to_wstring(date % 100), {x, y + high, x + w, y + high + px(18)}, px(11), soft);
    }
    y += high + px(26);
    text(g, L"每支笔刷", {px(14), y, b.w, y + px(22)}, px(13), soft, 0);
    y += px(24);
    std::vector<std::pair<int, std::string>> order;
    for (auto& k : d.brush) order.push_back({k.second, k.first});
    std::sort(order.begin(), order.end(), [](auto& a, auto& c) { return a.first != c.first ? a.first > c.first : a.second < c.second; });
    const int lines = max(0, (b.h - y - px(6)) / px(22));
    scroll = max(0, min(scroll, int(order.size()) - lines));
    if (order.empty()) text(g, L"还没有记录", {px(14), y, b.w, y + px(22)}, px(13), soft, 0);
    for (int i = scroll; i < int(order.size()) && i < scroll + lines; ++i, y += px(22)) {
        const RECT r = {px(14), y + px(1), b.w - px(14), y + px(21)};
        G::SolidBrush back(argb(mix(panel, bar, 0.22)));
        g.FillRectangle(&back, INT(r.left), INT(r.top), INT(max<LONG>(1, LONG(double(r.right - r.left) * order[size_t(i)].first / order[0].first))), INT(r.bottom - r.top));
        text(g, wide(order[size_t(i)].second), {r.left + px(6), r.top, r.right - px(60), r.bottom}, px(13), ink, 0);
        text(g, std::to_wstring(order[size_t(i)].first), {r.left, r.top, r.right - px(6), r.bottom}, px(13), ink, 2);
    }
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: self = h; scroll = 0; return 0;
    case WM_MOUSEACTIVATE: return LOWORD(l) == HTCLIENT ? MA_NOACTIVATE : MA_ACTIVATE;
    case WM_EXITSIZEMOVE: remember(h, &settings->diary); store::save_tools(*settings); back_to_sai(); return 0;
    case WM_GETMINMAXINFO: if (self) reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {px(240), px(330)}; return 0;
    case WM_SIZE: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_MOUSEWHEEL: scroll -= GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA; InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); static Buffer b; if (b.size(r.right, r.bottom)) { paint(b); BitBlt(dc, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY); } EndPaint(h, &ps); return 0; }
    case WM_LBUTTONDOWN: for (int i = 0; i < 4; ++i) { const RECT r = span_tab(i); if (PtInRect(&r, POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)})) { span = i; scroll = 0; InvalidateRect(h, nullptr, FALSE); } } return 0;
    case WM_CLOSE: remember(h, &settings->diary); store::save_tools(*settings); DestroyWindow(h); back_to_sai(); return 0;
    case WM_DESTROY: self = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}  // namespace

void start() {
    std::string text;
    const std::wstring path = file();
    if (store::read_file(path, &text)) { if (!book.read(text)) CopyFileW(path.c_str(), (path + L".damaged").c_str(), FALSE); }     // what could be read goes on, the rest is kept beside it
    else safe_to_save = GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;      // there but unreadable now: do not write over it
    book.changed = false;
    WNDCLASSW c{};
    c.lpfnWndProc = strip_proc;
    c.hInstance = module_;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_HAND));
    c.lpszClassName = STRIP;
    RegisterClassW(&c);
    strip = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, STRIP, L"", WS_POPUP, 0, 0, 10, 10, host.owner, nullptr, module_, nullptr);
    shown = line();
    look_timer = SetTimer(nullptr, 0, LOOK_MS, on_time);
    save_timer = SetTimer(nullptr, 0, SAVE_MS, on_time);
    place();
}

void place() {
    if (!strip) return;
    HWND bar = nullptr;
    struct Find { HWND found; } f{nullptr};
    EnumChildWindows(host.owner, [](HWND h, LPARAM p) -> BOOL { if (GetDlgCtrlID(h) != sai::host->status_id) return TRUE; reinterpret_cast<Find*>(p)->found = h; return FALSE; }, LPARAM(&f));
    bar = f.found;
    RECT r;
    if (!settings->diary_strip || !bar || !IsWindowVisible(bar) || IsIconic(host.owner) || !GetWindowRect(bar, &r)) { ShowWindow(strip, SW_HIDE); return; }
    const int w = min(int(r.right - r.left), MulDiv(230, int(engine::ui_dpi(host.owner)), 96));
    SetWindowPos(strip, nullptr, r.right - w, r.top, w, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void toggle() { if (self) SendMessageW(self, WM_CLOSE, 0, 0); else make_window(CLASS, L"绘画记录", proc, settings->diary, 270, 480); }
void look_changed() { if (strip) InvalidateRect(strip, nullptr, FALSE); if (self) { dress(self); InvalidateRect(self, nullptr, FALSE); } }

void stop(bool closing) {
    save();
    if (closing) return;
    KillTimer(nullptr, look_timer);
    KillTimer(nullptr, save_timer);
    if (self) DestroyWindow(self);
    if (strip) DestroyWindow(strip);
    strip = nullptr;
    UnregisterClassW(STRIP, module_);
    UnregisterClassW(CLASS, module_);
}
}  // namespace stats
