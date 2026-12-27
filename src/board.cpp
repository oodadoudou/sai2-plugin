#include "board.h"
#include <dwmapi.h>
#include "tip.h"

namespace board {
using namespace tools;
namespace G = Gdiplus;
namespace {
constexpr wchar_t CLASS[] = L"Sai2PluginBoard";
constexpr int EDGE = 8, TILE_W = 78, TILE_H = 62, PER_ROW = 4, LINE_H = 28, TITLE_H = 24, RULE = 13, NAME = 12;
int per_row(size_t items) { return items == 5 || items == 6 ? 3 : min(PER_ROW, int(items)); }
constexpr DWORD REOPEN = 250;
constexpr UINT_PTR WATCH = 1;

struct Cell { RECT r; size_t part, item; };
struct Title { RECT r; std::wstring words; };
struct Board {
    HWND self = nullptr;
    Parts parts;
    Stay stay;
    int dpi = 96, wide = 0, high = 0, full = 0, scroll = 0, over = -1, answer = 0;
    bool done = false;
    std::vector<Cell> cells;
    std::vector<Title> titles;
    std::vector<int> rules;
    int px(int v) const { return MulDiv(v, dpi, 96); }
};
DWORD closed_at;
RECT closed_for, open_for;
Board* open_now;

int measure(const std::wstring& s, int size) {
    int units = 0;
    for (wchar_t c : s) units += c < 0x2e80 ? size * 6 / 10 : size;
    return units;
}
void arrange(Board& b) {
    b.cells.clear(); b.titles.clear(); b.rules.clear();
    const int edge = b.px(EDGE), line = b.px(LINE_H);
    int width = 0;
    for (size_t p = 0; p < b.parts.size();) {
        const Part& part = b.parts[p];
        int need = 0;
        if (part.shape == Part::COLUMN) {
            int w = 0, n = 0;
            for (; p < b.parts.size() && b.parts[p].shape == Part::COLUMN; ++p, ++n) for (const Item& i : b.parts[p].items) w = max(w, measure(i.name, NAME));
            need = n * b.px(max(92, w + 52));
        }
        else {
            if (part.shape == Part::TILES) need = per_row(part.items.size()) * b.px(TILE_W);
            else for (const Item& i : part.items) need = max(need, b.px(measure(i.name, NAME) + (i.keys.empty() ? 0 : measure(i.keys, NAME) + 20) + (i.strip.empty() ? 52 : 100)));
            ++p;
        }
        width = max(width, need);
    }
    int y = edge;
    for (size_t p = 0; p < b.parts.size();) {
        if (p) { b.rules.push_back(y + b.px(RULE) / 2); y += b.px(RULE); }
        if (b.parts[p].shape == Part::COLUMN) {
            size_t end = p;
            while (end < b.parts.size() && b.parts[end].shape == Part::COLUMN) ++end;
            const int each = width / int(end - p);
            int low = y;
            for (int x = edge; p < end; ++p, x += each) {
                b.titles.push_back({{x + b.px(8), y, x + each, y + b.px(TITLE_H)}, b.parts[p].title});
                for (size_t i = 0; i < b.parts[p].items.size(); ++i) { const int top = y + b.px(TITLE_H) + int(i) * line; b.cells.push_back({{x, top, x + each - b.px(4), top + line}, p, i}); low = max(low, top + line); }
            }
            y = low;
            continue;
        }
        const Part& part = b.parts[p];
        if (!part.title.empty()) { b.titles.push_back({{edge + b.px(8), y, edge + width, y + b.px(TITLE_H)}, part.title}); y += b.px(TITLE_H); }
        if (part.shape == Part::TILES) {
            const int across = max(1, min(int(part.items.size()), width / b.px(TILE_W))), each = width / across, tall = b.px(TILE_H);
            for (size_t i = 0; i < part.items.size(); ++i) { const int x = edge + int(i) % across * each, top = y + int(i) / across * tall; b.cells.push_back({{x + b.px(2), top + b.px(2), x + each - b.px(2), top + tall - b.px(2)}, p, i}); }
            y += (int(part.items.size()) + across - 1) / across * tall;
        } else for (size_t i = 0; i < part.items.size(); ++i, y += line) b.cells.push_back({{edge, y, edge + width, y + line}, p, i});
        ++p;
    }
    b.wide = width + 2 * edge;
    b.full = y + edge;
}
void paint(Board& b, HDC dc) {
    Buffer to;
    if (!to.size(b.wide, b.high)) return;
    G::Graphics g(to.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    const uint32_t panel = host.look(theme::PANEL), ink = host.look(theme::TEXT), faint = mix(panel, ink, 0.35), soft = mix(panel, ink, 0.6);
    g.Clear(argb(panel));
    const auto moved = [&](RECT r) { OffsetRect(&r, 0, -b.scroll); return r; };
    G::Pen rule(argb(mix(panel, ink, 0.14)));
    for (int y : b.rules) g.DrawLine(&rule, b.px(EDGE), y - b.scroll, b.wide - b.px(EDGE), y - b.scroll);
    for (const Title& t : b.titles) text(g, t.words, moved(t.r), b.px(NAME), soft, 0);
    for (size_t n = 0; n < b.cells.size(); ++n) {
        const Item& i = b.parts[b.cells[n].part].items[b.cells[n].item];
        const RECT r = moved(b.cells[n].r);
        if (r.bottom < 0 || r.top > b.high) continue;
        const uint32_t color = i.can ? ink : faint;
        if (i.on || (int(n) == b.over && i.can)) { const uint32_t fill = host.look(i.on ? theme::SELECTED : theme::HOVER); rounded(g, r, b.px(8), fill, int(n) == b.over ? host.look(theme::BORDER) : fill); }
        if (b.parts[b.cells[n].part].shape == Part::TILES) {
            icon::draw(g, i.icon, {r.left, r.top + b.px(7), r.right, r.top + b.px(31)}, b.px(22), color);
            text(g, i.name, {r.left, r.bottom - b.px(23), r.right, r.bottom - b.px(3)}, b.px(NAME), color);
            continue;
        }
        int x = r.left + b.px(7);
        if (i.strip.empty()) { icon::draw(g, i.icon, {x, r.top, x + b.px(18), r.bottom}, b.px(16), color); x += b.px(26); }
        else {
            const int w = b.px(64), top = r.top + b.px(8), h = r.bottom - r.top - 2 * b.px(8), n_ = int(i.strip.size());
            g.SetSmoothingMode(G::SmoothingModeNone);
            for (int k = 0; k < n_; ++k) { G::SolidBrush s(argb(i.strip[size_t(k)])); g.FillRectangle(&s, x + w * k / n_, top, w * (k + 1) / n_ - w * k / n_, h); }
            g.SetSmoothingMode(G::SmoothingModeAntiAlias);
            x += w + b.px(10);
        }
        text(g, i.name, {x, r.top, r.right - b.px(4), r.bottom}, b.px(NAME), color, 0);
        text(g, i.keys, {x, r.top, r.right - b.px(8), r.bottom}, b.px(11), soft, 2);
    }
    if (b.full > b.high) { const int h = max(b.px(24), b.high * b.high / b.full), y = (b.high - h) * b.scroll / (b.full - b.high); rounded(g, {b.wide - b.px(6), y, b.wide - b.px(2), y + h}, b.px(2), faint, faint); }
    g.Flush(G::FlushIntentionSync);
    BitBlt(dc, 0, 0, b.wide, b.high, to.dc, 0, 0, SRCCOPY);
}
int cell_at(const Board& b, POINT p) { p.y += b.scroll; for (size_t i = 0; i < b.cells.size(); ++i) if (PtInRect(&b.cells[i].r, p)) return int(i); return -1; }
void hover(Board& b, int i) {
    if (i == b.over) return;
    b.over = i;
    InvalidateRect(b.self, nullptr, FALSE);
    if (i < 0) { tip::off(); return; }
    RECT r = b.cells[size_t(i)].r;
    OffsetRect(&r, 0, -b.scroll);
    tip::at(b.self, r, b.parts[b.cells[size_t(i)].part].items[b.cells[size_t(i)].item].help);
}
void scroll_to(Board& b, int y) { b.scroll = max(0, min(y, b.full - b.high)); InvalidateRect(b.self, nullptr, FALSE); }
void choose(Board& b, int n) {
    if (n < 0) return;
    const Item& i = b.parts[b.cells[size_t(n)].part].items[b.cells[size_t(n)].item];
    if (!i.can) return;
    if (b.stay && b.stay(i.id, &b.parts)) { arrange(b); InvalidateRect(b.self, nullptr, FALSE); return; }
    b.answer = i.id;
    b.done = true;
}
void step(Board& b, int dx, int dy) {
    int best = -1;
    double least = 1e9;
    const auto middle = [](const RECT& r) { return POINT{(r.left + r.right) / 2, (r.top + r.bottom) / 2}; };
    const POINT from = b.over < 0 ? POINT{dx < 0 ? b.wide : 0, dy < 0 ? b.full : 0} : middle(b.cells[size_t(b.over)].r);
    for (size_t i = 0; i < b.cells.size(); ++i) {
        if (int(i) == b.over || !b.parts[b.cells[i].part].items[b.cells[i].item].can) continue;
        const POINT to = middle(b.cells[i].r);
        const double along = (to.x - from.x) * dx + (to.y - from.y) * dy, aside = abs((to.x - from.x) * dy) + abs((to.y - from.y) * dx);
        if (along > 2 && along + aside * 3 < least) { least = along + aside * 3; best = int(i); }
    }
    if (best < 0) return;
    hover(b, best);
    const RECT& r = b.cells[size_t(best)].r;
    if (r.top < b.scroll) scroll_to(b, r.top - b.px(EDGE));
    if (r.bottom > b.scroll + b.high) scroll_to(b, r.bottom - b.high + b.px(EDGE));
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* b = reinterpret_cast<Board*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!b) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(*b, dc); EndPaint(h, &ps); return 0; }
    case WM_MOUSEMOVE: { hover(*b, cell_at(*b, {GET_X_LPARAM(l), GET_Y_LPARAM(l)})); TRACKMOUSEEVENT leave{sizeof leave, TME_LEAVE, h, 0}; TrackMouseEvent(&leave); return 0; }
    case WM_MOUSELEAVE: hover(*b, -1); return 0;
    case WM_LBUTTONUP: choose(*b, cell_at(*b, {GET_X_LPARAM(l), GET_Y_LPARAM(l)})); return 0;
    case WM_MOUSEWHEEL: scroll_to(*b, b->scroll - GET_WHEEL_DELTA_WPARAM(w) * b->px(LINE_H) * 3 / WHEEL_DELTA); return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) b->done = true;
        if (w == VK_LEFT) step(*b, -1, 0);
        if (w == VK_RIGHT) step(*b, 1, 0);
        if (w == VK_UP) step(*b, 0, -1);
        if (w == VK_DOWN) step(*b, 0, 1);
        if (w == VK_RETURN || w == VK_SPACE) choose(*b, b->over);
        return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) b->done = true; return 0;
    case WM_TIMER: {
        const bool down = (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000;
        POINT p;
        RECT r;
        if (down && GetCursorPos(&p) && GetWindowRect(h, &r) && !PtInRect(&r, p)) b->done = true;
        return 0;
    }
    case WM_NCDESTROY: b->done = true; b->self = nullptr; SetWindowLongPtrW(h, GWLP_USERDATA, 0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}

int pick(HWND owner, const RECT& anchor, Parts parts, const Stay& stay, bool right) {
    if (GetTickCount() - closed_at < REOPEN && EqualRect(&closed_for, &anchor)) return 0;
    if (open_now) {
        open_now->done = true;
        ShowWindow(open_now->self, SW_HIDE);
        if (EqualRect(&open_for, &anchor)) return 0;
    }
    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.hInstance = module_;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.lpszClassName = CLASS;
    RegisterClassW(&c);
    Board b;
    for (Part& p : parts) if (!p.items.empty()) b.parts.push_back(std::move(p));
    if (b.parts.empty()) return 0;
    b.stay = stay;
    b.dpi = window_dpi(owner);
    arrange(b);
    MONITORINFO screen{sizeof screen, {}, {}, 0};
    GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &screen);
    const RECT& work = screen.rcWork;
    const int gap = b.px(4), below = work.bottom - anchor.bottom - gap, above = anchor.top - work.top - gap;
    const bool up = b.full > below && above > below;
    b.high = min(b.full, max(b.px(80), up ? above : below));
    const int x = max(int(work.left), min(int(right ? anchor.right - b.wide : anchor.left), int(work.right) - b.wide)), y = up ? anchor.top - gap - b.high : anchor.bottom + gap;
    b.self = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, CLASS, L"", WS_POPUP, x, y, b.wide, b.high, owner, nullptr, module_, nullptr);
    if (!b.self) return 0;
    SetWindowLongPtrW(b.self, GWLP_USERDATA, LONG_PTR(&b));
    const DWORD round = 2;
    const uint32_t e = host.look(theme::BORDER);
    const COLORREF edge = RGB(e >> 16 & 255, e >> 8 & 255, e & 255);
    DwmSetWindowAttribute(b.self, 33, &round, sizeof round);
    DwmSetWindowAttribute(b.self, 34, &edge, sizeof edge);
    ShowWindow(b.self, SW_SHOW);
    SetForegroundWindow(b.self);
    SetTimer(b.self, WATCH, 30, nullptr);
    Board* const before = open_now;
    open_now = &b;
    open_for = anchor;
    MSG m;
    while (!b.done) {
        const BOOL got = GetMessageW(&m, nullptr, 0, 0);
        if (got <= 0) { PostQuitMessage(int(m.wParam)); break; }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    open_now = before;
    tip::off();
    closed_at = GetTickCount();
    closed_for = anchor;
    if (b.answer) closed_at -= REOPEN;
    if (b.self) DestroyWindow(b.self);
    return b.answer;
}
int pick_at(HWND owner, POINT p, Parts parts, const Stay& stay) { ClientToScreen(owner, &p); return pick(owner, {p.x, p.y, p.x, p.y}, std::move(parts), stay); }
int pick_under(HWND owner, const RECT& client, Parts parts, const Stay& stay) { RECT r = client; MapWindowPoints(owner, nullptr, reinterpret_cast<POINT*>(&r), 2); return pick(owner, r, std::move(parts), stay); }
void close() { UnregisterClassW(CLASS, module_); }
}
