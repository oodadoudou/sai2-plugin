// The colour window: a large wheel, HSV / RGB / OKLCH sliders, and picking from anywhere on screen.
#include "tools_ui.h"
#include <math.h>
#include <stdio.h>
#include <vector>
#include "core/color.h"
#include "core/pigment.h"
#include "store.h"

namespace tools {
namespace {
namespace G = Gdiplus;
using color::Lch;
const wchar_t CLASS[] = L"Sai2ColorWindow", SCREEN[] = L"Sai2ScreenPicker";
constexpr double PI = 3.14159265358979323846, C_MAX = 0.32;     // chroma at the right edge of the slice
constexpr int TICK = 1;
constexpr DWORD SETTLE_MS = 600;

HWND self, edit;
WNDPROC edit_proc;
int edit_row = -1;
uint32_t rgb, before;           // the colour now, and the one before the last change
double hue, sat, val;           // kept apart from rgb: grey has no hue, black no saturation
Lch lch;                        // as asked for; what is shown is color::fit(lch)
DWORD sent_at;                  // SAI2 has not answered yet
bool sent;
uint32_t ends[2];
double mixed_at = -1;
enum Drag { NONE, RING, INNER, SLIDER, MIX } drag;
int drag_row;

struct Row { int group; const wchar_t* name; double top; };     // top: the value at the right end
const Row ROWS[] = {{0, L"H", 360}, {0, L"S", 100}, {0, L"V", 100}, {1, L"R", 255}, {1, L"G", 255}, {1, L"B", 255}, {2, L"L", 100}, {2, L"C", 40}, {2, L"H", 360}};
constexpr int ROW_COUNT = 9, MIXING = 3, TABS = 4;

int dpi() { return window_dpi(self); }
int px(double v) { return int(floor(v * dpi() / 96 + 0.5)); }
bool mixing() { return settings->mixing; }
bool row_on(int i) { return settings->groups >> ROWS[i].group & 1; }

// ---- where things are
struct Layout {
    RECT wheel_tab[3], group_tab[TABS], way_tab[pigment::WAYS], end[2], ramp, swatch, hex, info, screen, row[ROW_COUNT], bar[ROW_COUNT], number[ROW_COUNT];
    double cx, cy, out, in, half;       // wheel; half: of the square, or of the slice
};
int fixed_height() {
    int rows = 0, groups = 0;
    for (int i = 0; i < ROW_COUNT; ++i) rows += row_on(i);
    for (int i = 0; i < 3; ++i) groups += settings->groups >> i & 1;
    return px(36) + px(40) + px(30) + rows * px(22) + groups * px(5) + px(6) + (mixing() ? px(56) : 0);
}
Layout layout() {
    Layout a{};
    RECT c;
    GetClientRect(self, &c);
    const int pad = px(8), w = c.right - 2 * pad;
    for (int i = 0; i < 3; ++i) a.wheel_tab[i] = {pad + w * i / 3 + (i ? px(2) : 0), px(6), pad + w * (i + 1) / 3, px(30)};
    int y = max(int(c.bottom) - fixed_height() + px(36), px(36) + px(90));
    const double room = min(w, y - px(36));
    a.cx = c.right / 2.0;
    a.cy = px(36) + (y - px(36)) / 2.0;
    a.out = room / 2 - 1;
    a.in = a.out * 0.83;
    a.half = (a.in - px(5)) / sqrt(2.0);
    a.swatch = {pad, y + px(6), pad + px(52), y + px(36)};
    a.hex = {pad + px(58), y + px(6), pad + px(128), y + px(36)};
    a.screen = {c.right - pad - px(76), y + px(8), c.right - pad, y + px(34)};
    a.info = {pad + px(130), y + px(6), a.screen.left, y + px(36)};
    y += px(40);
    for (int i = 0; i < TABS; ++i) a.group_tab[i] = {pad + i * px(52), y + px(3), pad + i * px(52) + px(48), y + px(24)};
    y += px(30);
    if (mixing()) {
        for (int i = 0; i < pigment::WAYS; ++i) a.way_tab[i] = {pad + w * i / pigment::WAYS + (i ? px(2) : 0), y, pad + w * (i + 1) / pigment::WAYS, y + px(21)};
        const int side = px(22), top = y + px(26);
        a.end[0] = {pad, top, pad + side, top + side};
        a.end[1] = {c.right - pad - side, top, c.right - pad, top + side};
        a.ramp = {a.end[0].right + px(5), top, a.end[1].left - px(5), top + side};
        y += px(56);
    }
    int group = -1;
    for (int i = 0; i < ROW_COUNT; ++i) {
        if (!row_on(i)) continue;
        if (group >= 0 && ROWS[i].group != group) y += px(5);
        group = ROWS[i].group;
        a.row[i] = {pad, y, c.right - pad, y + px(22)};
        a.bar[i] = {pad + px(18), y + px(4), c.right - pad - px(46), y + px(18)};
        a.number[i] = {c.right - pad - px(42), y + px(1), c.right - pad, y + px(21)};
        y += px(22);
    }
    return a;
}

// ---- the colour
void hsv_from_rgb() {
    if (theme::hsv_to_rgb(hue, sat, val) == rgb) return;
    double h, s, v;
    theme::rgb_to_hsv(rgb, &h, &s, &v);
    if (s > 0 && v > 0) hue = h;
    if (v > 0) sat = s;
    val = v;
}
void lch_from_rgb() {
    if (color::from_lch(color::fit(lch)) == rgb) return;
    const Lch v = color::to_lch(rgb);
    lch.l = v.l;
    lch.c = v.c;
    if (v.c > 0.002) lch.h = v.h;
}
void repaint() { InvalidateRect(self, nullptr, FALSE); }
void send() {
    sent = true;
    sent_at = GetTickCount();
    host.set_color(rgb);
    repaint();
}
void unmixed() { ends[0] = rgb; mixed_at = -1; }
void set_rgb(uint32_t c) { rgb = c & 0xffffff; hsv_from_rgb(); lch_from_rgb(); unmixed(); send(); }
void set_hsv() { rgb = theme::hsv_to_rgb(hue, sat, val); lch_from_rgb(); unmixed(); send(); }
void set_lch() { rgb = color::from_lch(color::fit(lch)); hsv_from_rgb(); unmixed(); send(); }
void set_mix(double t) {
    mixed_at = min(1.0, max(0.0, t));
    rgb = pigment::mix(ends[0], ends[1], mixed_at, settings->mix_way);
    hsv_from_rgb();
    lch_from_rgb();
    send();
}

double value(int i) {
    const Lch f = color::fit(lch);
    switch (i) {
    case 0: return hue;
    case 1: return sat * 100;
    case 2: return val * 100;
    case 3: return rgb >> 16 & 255;
    case 4: return rgb >> 8 & 255;
    case 5: return rgb & 255;
    case 6: return f.l * 100;
    case 7: return f.c * 100;
    default: return lch.h;
    }
}

// The colour a slider would give at v. False: no screen can show it.
bool at_value(int i, double v, uint32_t* out) {
    const Lch f = color::fit(lch);
    switch (i) {
    case 0: *out = theme::hsv_to_rgb(v, sat, val); return true;
    case 1: *out = theme::hsv_to_rgb(hue, v / 100, val); return true;
    case 2: *out = theme::hsv_to_rgb(hue, sat, v / 100); return true;
    case 3: case 4: case 5: {
        const int shift = 16 - 8 * (i - 3);
        *out = (rgb & ~(255u << shift)) | uint32_t(v + 0.5) << shift;
        return true;
    }
    default: {
        const Lch t = i == 6 ? Lch{v / 100, f.c, lch.h} : i == 7 ? Lch{f.l, v / 100, lch.h} : Lch{f.l, f.c, v};
        *out = color::from_lch(t);
        return color::in_gamut(t);
    }
    }
}

void set_value(int i, double v) {
    v = min(ROWS[i].top, max(0.0, v));
    switch (i) {
    case 0: hue = v >= 360 ? 0 : v; set_hsv(); break;
    case 1: sat = v / 100; set_hsv(); break;
    case 2: val = v / 100; set_hsv(); break;
    case 3: case 4: case 5: { uint32_t c; at_value(i, v, &c); set_rgb(c); break; }
    case 6: lch.l = v / 100; set_lch(); break;
    case 7: lch.c = min(v / 100, color::max_chroma(lch.l, lch.h)); set_lch(); break;
    default: lch.h = v >= 360 ? 0 : v; set_lch(); break;
    }
}

// ---- drawing
uint32_t checker(int x, int y) { return ((x / px(5) + y / px(5)) & 1) ? 0xb4b4b4 : 0x9a9a9a; }

void triangle_corners(const Layout& a, double* x, double* y) {     // pure, white, black
    const double r = a.in - px(4);
    const double deg[3] = {0, -120, 120};
    for (int i = 0; i < 3; ++i) { x[i] = a.cx + r * cos(deg[i] * PI / 180); y[i] = a.cy + r * sin(deg[i] * PI / 180); }
}
void triangle_weights(const Layout& a, double x, double y, double* w) {
    double tx[3], ty[3];
    triangle_corners(a, tx, ty);
    const double d = (ty[1] - ty[2]) * (tx[0] - tx[2]) + (tx[2] - tx[1]) * (ty[0] - ty[2]);
    w[0] = ((ty[1] - ty[2]) * (x - tx[2]) + (tx[2] - tx[1]) * (y - ty[2])) / d;
    w[1] = ((ty[2] - ty[0]) * (x - tx[2]) + (tx[0] - tx[2]) * (y - ty[2])) / d;
    w[2] = 1 - w[0] - w[1];
}

void draw_wheel(Buffer& b, const Layout& a) {
    const uint32_t back = host.look(theme::PANEL);
    const int mode = settings->wheel;
    const Lch f = color::fit(lch);
    uint32_t ring[720];
    for (int i = 0; i < 720; ++i)       // constant lightness: every hue as strong as it can be here
        ring[i] = mode == 2 ? color::from_lch(color::fit({f.l, max(f.c, 0.06), i / 2.0})) : theme::hsv_to_rgb(i / 2.0, 1, 1);
    const double ca = cos(lch.h * PI / 180), sa = sin(lch.h * PI / 180), ro = a.out + 0.5, ri = a.in - 0.5;
    const uint32_t pure = theme::hsv_to_rgb(hue, 1, 1);
    const int x0 = max(0, int(a.cx - a.out) - 1), x1 = min(b.w, int(a.cx + a.out) + 2), y0 = max(0, int(a.cy - a.out) - 1), y1 = min(b.h, int(a.cy + a.out) + 2);
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
        const double dx = x + 0.5 - a.cx, dy = y + 0.5 - a.cy, r = sqrt(dx * dx + dy * dy);
        uint32_t& out = b.px[y * b.w + x];
        if (r > ro) continue;
        if (r >= ri) {
            double deg = atan2(dy, dx) * 180 / PI;
            if (deg < 0) deg += 360;
            out = mix(back, ring[int(deg * 2) % 720], min(1.0, min(ro - r, r - ri)));
        } else if (mode == 1) {
            double w[3];
            triangle_weights(a, x + 0.5, y + 0.5, w);
            const double edge = min(w[0], min(w[1], w[2])) * 1.5 * (a.in - px(4)) + 0.5;     // distance to the nearest side
            if (edge <= 0) continue;
            for (double& k : w) k = max(0.0, k);
            uint32_t c = 0;
            for (int k = 16; k >= 0; k -= 8) c |= uint32_t(min(255.0, w[0] * (pure >> k & 255) + w[1] * 255) + 0.5) << k;
            out = mix(back, c, min(1.0, edge));
        } else if (fabs(dx) <= a.half && fabs(dy) <= a.half) {
            const double u = (dx + a.half) / (2 * a.half), v = 1 - (dy + a.half) / (2 * a.half);
            if (mode == 0) {
                uint32_t c = 0;
                for (int k = 16; k >= 0; k -= 8) c |= uint32_t(v * (255 + ((pure >> k & 255) - 255.0) * u) + 0.5) << k;
                out = c;
            } else {
                uint32_t c;
                out = color::lch_pixel(v, u * C_MAX * ca, u * C_MAX * sa, &c) ? c : checker(x, y);
            }
        }
    }
}

void inner_point(const Layout& a, double* x, double* y) {
    if (settings->wheel == 1) {
        double w[3], tx[3], ty[3];
        color::sv_to_weights(sat, val, &w[0], &w[1]);
        w[2] = 1 - w[0] - w[1];
        triangle_corners(a, tx, ty);
        *x = *y = 0;
        for (int i = 0; i < 3; ++i) { *x += w[i] * tx[i]; *y += w[i] * ty[i]; }
        return;
    }
    const Lch f = color::fit(lch);
    const double u = settings->wheel == 0 ? sat : min(1.0, f.c / C_MAX), v = settings->wheel == 0 ? val : f.l;
    *x = a.cx - a.half + u * 2 * a.half;
    *y = a.cy + a.half - v * 2 * a.half;
}

std::wstring number(int i) {
    wchar_t b[16];
    _snwprintf(b, 16, L"%d", int(value(i) + 0.5));
    return b;
}

void paint(Buffer& b) {
    const Layout a = layout();
    const uint32_t ink = host.look(theme::TEXT), line = host.look(theme::BORDER);
    const double size = px(12);
    {
        G::Graphics g(b.dc);
        g.Clear(argb(host.look(theme::PANEL)));
        g.Flush(G::FlushIntentionSync);
    }
    GdiFlush();
    draw_wheel(b, a);
    for (int i = 0; i < ROW_COUNT; ++i) {
        if (!row_on(i)) continue;
        const RECT r = a.bar[i];
        const int w = r.right - r.left;
        for (int x = 0; x < w; ++x) {
            uint32_t c;
            const bool ok = at_value(i, ROWS[i].top * x / max(1, w - 1), &c);
            for (int y = r.top; y < r.bottom && y < b.h; ++y) b.px[y * b.w + r.left + x] = ok ? c : checker(x, y - r.top);
        }
    }
    if (mixing()) {
        const int w = int(a.ramp.right - a.ramp.left);
        for (int x = 0; x < w; ++x) {
            const uint32_t c = pigment::mix(ends[0], ends[1], double(x) / max(1, w - 1), settings->mix_way);
            for (int y = a.ramp.top; y < a.ramp.bottom && y < b.h; ++y) b.px[y * b.w + a.ramp.left + x] = c;
        }
    }
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    static const wchar_t* const WHEELS[] = {L"方形", L"三角", L"等明度"};
    static const wchar_t* const GROUPS[] = {L"HSV", L"RGB", L"LCH", L"混色"};
    static const wchar_t* const WAYS[] = {L"油彩", L"水彩", L"墨水", L"光", L"均匀"};
    for (int i = 0; i < 3; ++i) tab(g, WHEELS[i], a.wheel_tab[i], size, settings->wheel == i);
    for (int i = 0; i < TABS; ++i) tab(g, GROUPS[i], a.group_tab[i], size, i == MIXING ? mixing() : settings->groups >> i & 1);
    if (mixing()) for (int i = 0; i < pigment::WAYS; ++i) tab(g, WAYS[i], a.way_tab[i], size, settings->mix_way == i);
    tab(g, L"屏幕取色", a.screen, size, false);
    G::SolidBrush now(argb(rgb)), was(argb(before)), field(argb(host.look(theme::FIELD)));
    G::Pen edge(argb(line));
    const int half = (a.swatch.right - a.swatch.left) / 2, h = a.swatch.bottom - a.swatch.top;
    g.FillRectangle(&now, INT(a.swatch.left), INT(a.swatch.top), half, h);
    g.FillRectangle(&was, INT(a.swatch.left) + half, INT(a.swatch.top), half, h);
    g.DrawRectangle(&edge, INT(a.swatch.left), INT(a.swatch.top), half * 2, h);
    if (mixing()) {
        for (int i = 0; i < 2; ++i) {
            G::SolidBrush fill(argb(ends[i]));
            g.FillRectangle(&fill, INT(a.end[i].left), INT(a.end[i].top), INT(a.end[i].right - a.end[i].left), INT(a.end[i].bottom - a.end[i].top));
            g.DrawRectangle(&edge, INT(a.end[i].left), INT(a.end[i].top), INT(a.end[i].right - a.end[i].left - 1), INT(a.end[i].bottom - a.end[i].top - 1));
        }
        g.DrawRectangle(&edge, INT(a.ramp.left) - 1, INT(a.ramp.top) - 1, INT(a.ramp.right - a.ramp.left) + 1, INT(a.ramp.bottom - a.ramp.top) + 1);
    }
    text(g, theme::to_hex(rgb), a.hex, size, ink, 0);
    if (a.info.right - a.info.left > px(50)) text(g, L"灰度 " + std::to_wstring(int(color::gray(rgb, color::Gray(settings->gray_how)) / 2.55 + 0.5)), a.info, size, ink, 0);
    for (int i = 0; i < ROW_COUNT; ++i) {
        if (!row_on(i)) continue;
        RECT n = a.row[i];
        n.right = a.bar[i].left;
        text(g, ROWS[i].name, n, size, ink, 0);
        g.FillRectangle(&field, INT(a.number[i].left), INT(a.number[i].top), INT(a.number[i].right - a.number[i].left), INT(a.number[i].bottom - a.number[i].top));
        g.DrawRectangle(&edge, INT(a.number[i].left), INT(a.number[i].top), INT(a.number[i].right - a.number[i].left - 1), INT(a.number[i].bottom - a.number[i].top - 1));
        text(g, number(i), a.number[i], size, ink);
        g.DrawRectangle(&edge, INT(a.bar[i].left) - 1, INT(a.bar[i].top) - 1, INT(a.bar[i].right - a.bar[i].left) + 1, INT(a.bar[i].bottom - a.bar[i].top) + 1);
    }
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    auto dot = [&](double x, double y) {
        const G::REAL r = G::REAL(px(5));
        G::Pen black(argb(0x202020), G::REAL(px(4))), white(argb(0xffffff), G::REAL(px(2)));
        g.DrawEllipse(&black, G::REAL(x) - r, G::REAL(y) - r, r * 2, r * 2);
        g.DrawEllipse(&white, G::REAL(x) - r, G::REAL(y) - r, r * 2, r * 2);
    };
    const double deg = (settings->wheel == 2 ? lch.h : hue) * PI / 180, mid = (a.out + a.in) / 2;
    dot(a.cx + mid * cos(deg), a.cy + mid * sin(deg));
    double x, y;
    inner_point(a, &x, &y);
    dot(x, y);
    const auto handle = [&](const RECT& r, double t) {
        const G::REAL at = G::REAL(r.left + t * (r.right - r.left - 1));
        G::Pen black(argb(0x202020), G::REAL(px(4))), white(argb(0xffffff), G::REAL(px(2)));
        g.DrawLine(&black, at, G::REAL(r.top - px(2)), at, G::REAL(r.bottom + px(1)));
        g.DrawLine(&white, at, G::REAL(r.top - px(1)), at, G::REAL(r.bottom));
    };
    for (int i = 0; i < ROW_COUNT; ++i) if (row_on(i)) handle(a.bar[i], min(1.0, value(i) / ROWS[i].top));
    if (mixing() && mixed_at >= 0) handle(a.ramp, mixed_at);
}

// ---- mouse
void drag_to(int x, int y) {
    const Layout a = layout();
    if (drag == RING) {
        double deg = atan2(y - a.cy, x - a.cx) * 180 / PI;
        if (deg < 0) deg += 360;
        if (settings->wheel == 2) { lch.h = deg; set_lch(); } else { hue = deg; set_hsv(); }
    } else if (drag == INNER && settings->wheel == 1) {
        double w[3];
        triangle_weights(a, x, y, w);
        color::weights_to_sv(w[0], w[1], &sat, &val);
        set_hsv();
    } else if (drag == INNER) {
        const double u = min(1.0, max(0.0, (x - a.cx + a.half) / (2 * a.half))), v = min(1.0, max(0.0, (a.cy + a.half - y) / (2 * a.half)));
        if (settings->wheel == 0) { sat = u; val = v; set_hsv(); }
        else { lch.l = v; lch.c = min(u * C_MAX, color::max_chroma(v, lch.h)); set_lch(); }
    } else if (drag == SLIDER) {
        const RECT r = a.bar[drag_row];
        set_value(drag_row, ROWS[drag_row].top * (x - r.left) / max(1L, r.right - r.left - 1));
    } else if (drag == MIX) set_mix(double(x - a.ramp.left) / max(1L, a.ramp.right - a.ramp.left - 1));
}

void end_edit(bool take) {
    if (!edit) return;
    HWND e = edit;
    const int row = edit_row;
    wchar_t b[32] = {};
    GetWindowTextW(e, b, 32);
    edit = nullptr;             // destroying it sends a focus message that comes back here
    DestroyWindow(e);
    if (take && row < 0) { uint32_t c; if (theme::parse_hex(b, &c) && c != rgb) { before = rgb; set_rgb(c); } }
    if (take && row >= 0) {
        double v;
        int used = 0;
        if (swscanf(b, L"%lf%n", &v, &used) == 1 && used == int(wcslen(b)) && v == v && int(v + 0.5) != int(value(row) + 0.5)) { before = rgb; set_value(row, v); }
    }
    back_to_sai();
}

LRESULT CALLBACK typing(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_GETDLGCODE) return DLGC_WANTALLKEYS;
    if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) { end_edit(w == VK_RETURN); return 0; }
    if (m == WM_CHAR && (w == '\r' || w == 27)) return 0;
    if (m == WM_KILLFOCUS) { const LRESULT r = CallWindowProcW(edit_proc, h, m, w, l); if (edit) PostMessageW(self, WM_APP, 0, 0); return r; }
    return CallWindowProcW(edit_proc, h, m, w, l);
}

void start_edit(int row, const RECT& r) {
    end_edit(true);
    edit_row = row;
    edit = CreateWindowExW(0, L"EDIT", row < 0 ? theme::to_hex(rgb).c_str() : number(row).c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | ES_CENTER, r.left, r.top, r.right - r.left, r.bottom - r.top, self, nullptr, module_, nullptr);
    if (!edit) return;
    static HFONT font;
    static int font_size;
    if (font_size != px(12)) { if (font) DeleteObject(font); font_size = px(12); font = CreateFontW(-font_size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI"); }
    SendMessageW(edit, WM_SETFONT, WPARAM(font), TRUE);
    SendMessageW(edit, EM_LIMITTEXT, 10, 0);
    edit_proc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&typing)));
    SetForegroundWindow(self);
    SetFocus(edit);
    SendMessageW(edit, EM_SETSEL, 0, -1);
}

// ---- picking from the screen: a still picture of all screens is laid over them
HWND screen;
Buffer still;
POINT corner;                   // of the picture, in screen coordinates
POINT aim;
RECT loupe_rect(POINT p) {
    const int s = px(132), gap = px(18);
    RECT r{p.x + gap, p.y + gap, p.x + gap + s, p.y + gap + s + px(24)};
    MONITORINFO mi{sizeof mi, {}, {}, 0};
    GetMonitorInfoW(MonitorFromPoint({p.x + corner.x, p.y + corner.y}, MONITOR_DEFAULTTONEAREST), &mi);
    if (r.right + corner.x > mi.rcMonitor.right) OffsetRect(&r, -(s + 2 * gap), 0);
    if (r.bottom + corner.y > mi.rcMonitor.bottom) OffsetRect(&r, 0, -(s + px(24) + 2 * gap));
    return r;
}
uint32_t pixel(int x, int y) { return x < 0 || y < 0 || x >= still.w || y >= still.h ? 0 : still.px[y * still.w + x] & 0xffffff; }

void paint_loupe(HDC dc) {
    const RECT r = loupe_rect(aim);
    const int s = r.right - r.left, h = r.bottom - r.top;
    Buffer b;
    if (!b.size(s, h)) return;
    BitBlt(b.dc, 0, 0, s, h, still.dc, r.left, r.top, SRCCOPY);
    GdiFlush();
    const double mid = s / 2.0, zoom = s / 13.0;
    const uint32_t c = pixel(aim.x, aim.y);
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    for (int y = 0; y < s; ++y) for (int x = 0; x < s; ++x) {
        const double d = hypot(x + 0.5 - mid, y + 0.5 - mid);
        uint32_t& out = b.px[y * s + x];
        if (d > mid - 1) continue;
        if (d > mid * 0.94 || (d > mid * 0.76 && d < mid * 0.79)) out = d > mid * 0.94 ? 0xf0f0f0 : 0x404040;
        else if (d > mid * 0.78) out = y < mid ? c : rgb;       // new above, the colour in use below
        else out = pixel(aim.x - 6 + int(x / zoom), aim.y - 6 + int(y / zoom));
    }
    G::Pen dark(argb(0x202020), G::REAL(px(2))), light(argb(0xffffff), 1);
    const G::REAL at = G::REAL(6 * zoom), side = G::REAL(zoom);
    g.DrawRectangle(&dark, at - 1, at - 1, side + 2, side + 2);
    g.DrawRectangle(&light, at, at, side, side);
    G::SolidBrush plate(argb(0x202020));
    const RECT label{px(24), s + px(3), s - px(24), h};
    g.FillRectangle(&plate, INT(label.left), INT(label.top), INT(label.right - label.left), INT(label.bottom - label.top));
    text(g, theme::to_hex(c), label, px(12), 0xffffff);
    BitBlt(dc, r.left, r.top, s, h, b.dc, 0, 0, SRCCOPY);
}

LRESULT CALLBACK screen_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        const RECT& r = ps.rcPaint, spot = loupe_rect(aim);
        const int saved = SaveDC(dc);
        ExcludeClipRect(dc, spot.left, spot.top, spot.right, spot.bottom);
        BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, still.dc, r.left, r.top, SRCCOPY);
        RestoreDC(dc, saved);
        paint_loupe(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        const RECT old = loupe_rect(aim);
        aim = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        const RECT now = loupe_rect(aim);
        InvalidateRect(h, &old, FALSE);
        InvalidateRect(h, &now, FALSE);
        return 0;
    }
    case WM_LBUTTONUP: {
        const uint32_t c = pixel(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        DestroyWindow(h);
        if (self) { before = rgb; set_rgb(c); }
        back_to_sai();
        return 0;
    }
    case WM_KEYDOWN: if (w != VK_ESCAPE) return 0; DestroyWindow(h); back_to_sai(); return 0;
    case WM_RBUTTONUP: DestroyWindow(h); back_to_sai(); return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && screen) PostMessageW(h, WM_CLOSE, 0, 0); return 0;     // switched to another program
    case WM_DESTROY: screen = nullptr; still.free(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

void pick_screen() {
    if (screen) return;
    corner = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN)};
    const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (!still.size(w, h)) return;
    HDC dc = GetDC(nullptr);
    BitBlt(still.dc, 0, 0, w, h, dc, corner.x, corner.y, SRCCOPY);
    ReleaseDC(nullptr, dc);
    GdiFlush();
    GetCursorPos(&aim);
    aim = {aim.x - corner.x, aim.y - corner.y};
    WNDCLASSW c{};
    c.lpfnWndProc = screen_proc;
    c.hInstance = module_;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_CROSS));
    c.lpszClassName = SCREEN;
    RegisterClassW(&c);
    screen = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, SCREEN, L"", WS_POPUP, corner.x, corner.y, w, h, self, nullptr, module_, nullptr);
    if (!screen) { still.free(); return; }
    ShowWindow(screen, SW_SHOW);
    SetForegroundWindow(screen);
    SetFocus(screen);
}

void keep_height() {        // the wheel keeps its size when sliders come and go
    RECT r;
    GetWindowRect(self, &r);
    MINMAXINFO m{};
    SendMessageW(self, WM_GETMINMAXINFO, 0, LPARAM(&m));
    if (r.bottom - r.top < m.ptMinTrackSize.y) SetWindowPos(self, nullptr, 0, 0, r.right - r.left, m.ptMinTrackSize.y, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void press(int x, int y) {
    const POINT p{x, y};
    const Layout a = layout();
    for (int i = 0; i < 3; ++i) if (PtInRect(&a.wheel_tab[i], p)) { settings->wheel = i; store::save_tools(*settings); repaint(); return; }
    if (mixing()) {
        for (int i = 0; i < pigment::WAYS; ++i) if (PtInRect(&a.way_tab[i], p)) { settings->mix_way = i; store::save_tools(*settings); if (mixed_at >= 0) set_mix(mixed_at); else repaint(); return; }
        for (int i = 0; i < 2; ++i) if (PtInRect(&a.end[i], p)) { if (ends[i] != rgb) before = rgb; set_mix(i); return; }
        if (PtInRect(&a.ramp, p)) drag = MIX;
    }
    for (int i = 0; i < TABS; ++i) {
        if (PtInRect(&a.group_tab[i], p)) { if (i == MIXING) settings->mixing = !mixing(); else settings->groups ^= 1 << i; store::save_tools(*settings); keep_height(); repaint(); return; }
    }
    if (PtInRect(&a.screen, p)) { pick_screen(); return; }
    if (PtInRect(&a.hex, p)) { start_edit(-1, a.hex); return; }
    if (PtInRect(&a.swatch, p)) {       // the right half brings the earlier colour back
        if (x > (a.swatch.left + a.swatch.right) / 2 && before != rgb) { const uint32_t c = before; before = rgb; set_rgb(c); }
        return;
    }
    const double d = hypot(x - a.cx, y - a.cy);
    if (d <= a.out + 1 && d >= a.in - 1) drag = RING;
    else if (d < a.in - 1 && (settings->wheel == 1 || (fabs(x - a.cx) <= a.half + px(4) && fabs(y - a.cy) <= a.half + px(4)))) drag = INNER;
    for (int i = 0; i < ROW_COUNT; ++i) {
        if (!row_on(i)) continue;
        if (PtInRect(&a.number[i], p)) { start_edit(i, a.number[i]); return; }
        RECT r = a.row[i];
        r.left = a.bar[i].left - px(4);
        r.right = a.bar[i].right + px(3);
        if (PtInRect(&r, p)) { drag = SLIDER; drag_row = i; }
    }
    if (drag == NONE) return;
    before = rgb;
    SetCapture(self);
    drag_to(x, y);
}

void look_at_sai() {        // follow what the user picks in SAI2 itself
    const uint32_t c = host.color() & 0xffffff, other = host.second() & 0xffffff;
    if (other != ends[1] && drag != MIX) { ends[1] = other; if (c == rgb) unmixed(); repaint(); }
    if (sent) {
        if (c == rgb || GetTickCount() - sent_at > SETTLE_MS) sent = false;
        else return;
    }
    if (drag != NONE || c == rgb) return;
    before = rgb;
    rgb = c;
    hsv_from_rgb();
    lch_from_rgb();
    unmixed();
    repaint();
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE:
        self = h;
        drag = NONE;
        sent = false;
        rgb = before = host.color() & 0xffffff;
        ends[1] = host.second() & 0xffffff;
        unmixed();
        hsv_from_rgb();
        lch_from_rgb();
        SetTimer(h, TICK, 80, nullptr);
        return 0;
    case WM_MOUSEACTIVATE: return LOWORD(l) == HTCLIENT ? MA_NOACTIVATE : MA_ACTIVATE;    // SAI2 keeps its shortcuts
    case WM_EXITSIZEMOVE: remember(h, &settings->picker); store::save_tools(*settings); back_to_sai(); return 0;
    case WM_GETMINMAXINFO: {
        if (!self) break;
        RECT r{0, 0, px(236), fixed_height() + px(150)};
        AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongW(h, GWL_STYLE)), FALSE, DWORD(GetWindowLongW(h, GWL_EXSTYLE)), UINT(dpi()));
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {r.right - r.left, r.bottom - r.top};
        return 0;
    }
    case WM_SIZE: end_edit(false); repaint(); return 0;
    case WM_DPICHANGED: { const RECT* r = reinterpret_cast<RECT*>(l); SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_TIMER: look_at_sai(); return 0;
    case WM_APP: end_edit(true); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        static Buffer b;
        if (b.size(r.right, r.bottom)) { paint(b); BitBlt(dc, 0, 0, r.right, r.bottom, b.dc, 0, 0, SRCCOPY); }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: end_edit(true); press(GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_MOUSEMOVE: if (drag != NONE) drag_to(GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_LBUTTONUP: if (drag != NONE) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: drag = NONE; return 0;
    case WM_CLOSE: end_edit(false); remember(h, &settings->picker); store::save_tools(*settings); DestroyWindow(h); back_to_sai(); return 0;
    case WM_DESTROY: if (screen) DestroyWindow(screen); self = nullptr; if (host.changed) host.changed(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

void toggle_picker() {
    if (self) SendMessageW(self, WM_CLOSE, 0, 0);
    else {
        make_window(CLASS, L"取色", proc, settings->picker, 280, 590);
        if (self) keep_height();
    }
    if (host.changed) host.changed();
}
bool picker_open() { return self != nullptr; }

void look_changed() { if (self) { dress(self); repaint(); } gray_look(); }
void close_all() { if (self) DestroyWindow(self); gray_close(); }

}  // namespace tools
