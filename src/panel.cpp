// The window where colours are chosen. It keeps fixed neutral colours of its own, so it stays
// readable whatever the user picks for SAI2.
#include "panel.h"
#include <commdlg.h>
#include <math.h>
#include <objidl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>

namespace panel {
namespace {
using namespace theme;
namespace G = Gdiplus;

const wchar_t CLASS[] = L"Sai2ThemePanel", PROMPT[] = L"Sai2ThemePrompt";
enum { ID_THEME = 100, ID_SAVE, ID_RENAME, ID_DELETE, ID_IMPORT, ID_EXPORT, ID_HEX, ID_ROLE_RESET, ID_FONT, ID_FONT_RESET, ID_LOCK, ID_RESET, ID_CANCEL_ALL, ID_OK_ALL, ID_MORE };
constexpr double PI = 3.14159265358979323846;
constexpr int W = 860, H = 652, TIMER = 1;
constexpr uint32_t BG = 0xf5f6f8, INK = 0x24272e, SOFT = 0x6b7280, LINE = 0xd5d9e0, BLUE = 0x2f6fdb;

HWND self;
HINSTANCE module_;
Host host;
Settings* live;             // the saved state, shared with the plugin
Settings draft;             // what is being edited and shown
HFONT font_ui;
int dpi = 96, picked = CANVAS, drag;     // drag: 1 hue ring, 2 square, 3 nothing else
double hue, sat, val;
bool filling;               // controls are being set by the program
std::vector<Theme> choices;

int px(double v) { return int(floor(v * dpi / 96 + 0.5)); }
int slot() { return draft.lock ? 0 : host.scheme(); }
Theme& cur() { return draft.slot[slot()]; }
const uint32_t* base_table() { return host.official(cur().base); }
uint32_t shown(int r) { return color_of(cur(), r, base_table()); }
G::Color argb(uint32_t c, int a = 255) { return G::Color(BYTE(a), BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); }
HWND item(int id) { return GetDlgItem(self, id); }

// ---- the drawing of a small SAI2, with every role somewhere in it. 440 x 296.
struct Spot { int role; RECT r; };
std::vector<Spot> spots;
constexpr int SX = 16, SY = 62, SW = 440, SH = 296;

struct Pen2 {
    G::Graphics& g;
    void box(int role, double x, double y, double w, double h, bool click = true, int border = -1) {
        G::SolidBrush b(argb(shown(role)));
        const G::RectF r(G::REAL(px(SX + x)), G::REAL(px(SY + y)), G::REAL(px(w)), G::REAL(px(h)));
        g.FillRectangle(&b, r);
        if (border >= 0) { G::Pen p(argb(shown(border)), G::REAL(max(1, px(1)))); g.DrawRectangle(&p, r); }
        if (click) hit(role, x, y, w, h);
    }
    void hit(int role, double x, double y, double w, double h) { spots.push_back({role, {px(SX + x), px(SY + y), px(SX + x + w), px(SY + y + h)}}); }
    void text(int role, const wchar_t* s, double x, double y, double size = 12, bool click = true) {
        G::FontFamily fam(L"Microsoft YaHei UI");
        G::Font f(&fam, G::REAL(px(size)), G::FontStyleRegular, G::UnitPixel);
        G::SolidBrush b(argb(shown(role)));
        const G::PointF at(G::REAL(px(SX + x)), G::REAL(px(SY + y)));
        g.DrawString(s, -1, &f, at, &b);
        G::RectF m;
        g.MeasureString(s, -1, &f, at, &m);
        if (click) spots.push_back({role, {LONG(m.X), LONG(m.Y), LONG(m.GetRight()), LONG(m.GetBottom())}});
    }
};

void draw_sample(G::Graphics& g) {
    spots.clear();
    Pen2 p{g};
    p.box(WINDOW, 0, 0, SW, SH);
    p.box(TITLE, 0, 0, SW, 24);
    p.text(TITLE_TEXT, L"PaintTool SAI Ver.2", 8, 3);
    p.box(PANEL, 0, 24, SW, 24);
    p.text(TEXT, L"文件(F)   编辑(E)   图层(L)", 8, 27);
    // left: tools
    p.box(PANEL, 6, 54, 146, 236, true, BORDER);
    p.text(TEXT, L"普通文字", 14, 60);
    p.box(FIELD, 14, 82, 128, 20, true, BORDER);
    p.box(SLIDER, 15, 83, 76, 18);
    p.text(TEXT, L"60%", 110, 83, 12, false);
    p.box(SELECTED, 14, 112, 118, 24);
    p.text(TEXT, L"已选中", 20, 115, 12, false);
    p.box(HOVER, 14, 140, 118, 24);
    p.text(TEXT, L"鼠标悬停", 20, 143, 12, false);
    p.text(TEXT, L"未选中", 20, 171, 12, true);
    p.text(TEXT_DISABLED, L"禁用的文字", 20, 199);
    p.box(BORDER, 14, 224, 118, 1, false);
    p.hit(BORDER, 14, 220, 118, 9);
    p.box(BUTTON, 14, 236, 56, 24, true, BORDER);
    p.text(BUTTON_TEXT, L"确定", 28, 239);
    p.box(BUTTON, 76, 236, 56, 24, true, BORDER);
    p.text(BUTTON_TEXT, L"取消", 90, 239);
    p.box(WINDOW, 139, 108, 12, 178);
    p.box(BUTTON, 141, 118, 9, 66);
    // right: canvas
    p.box(CANVAS, 158, 54, 276, 214, true, BORDER);
    G::SolidBrush paper(G::Color(255, 255, 255, 255));
    g.FillRectangle(&paper, px(SX + 206), px(SY + 82), px(180), px(150));
    G::Pen stroke(G::Color(255, 70, 90, 140), G::REAL(px(3)));
    g.DrawBezier(&stroke, px(SX + 226), px(SY + 200), px(SX + 270), px(SY + 90), px(SX + 310), px(SY + 240), px(SX + 366), px(SY + 112));
    p.text(TEXT, L"画布外背景", 164, 58, 11, false);
    p.box(WINDOW, 158, 270, 176, 11);
    p.box(BUTTON, 200, 271, 130, 9);
    p.text(ACCENT, L"特殊效果", 340, 270, 11);
    // the chosen one, outlined so that it shows on any colour
    for (const Spot& s : spots) {
        if (s.role != picked) continue;
        const G::Rect r(s.r.left, s.r.top, s.r.right - s.r.left, s.r.bottom - s.r.top);
        G::Pen out(argb(0xffffff), G::REAL(px(4))), in(argb(BLUE), G::REAL(px(2)));
        g.DrawRectangle(&out, r);
        g.DrawRectangle(&in, r);
    }
}

// ---- the list of roles, under the drawing
RECT role_rect(int r) {
    const int col = r % 3, row = r / 3;
    return {px(16 + col * 148), px(384 + row * 30), px(16 + col * 148 + 142), px(384 + row * 30 + 26)};
}

// ---- hue ring with a square
constexpr double CX = 660, CY = 246, R_OUT = 124, R_IN = 101, HALF = 66;
void ring_point(double deg, double r, G::REAL* x, G::REAL* y) {
    *x = G::REAL(px(CX) + cos(deg * PI / 180) * px(r));
    *y = G::REAL(px(CY) + sin(deg * PI / 180) * px(r));
}

void draw_wheel(G::Graphics& g) {
    const int n = px(R_OUT) * 2 + 2, half = px(HALF);
    static G::Bitmap* ring; static int ring_size;
    if (ring_size != n) {
        delete ring;
        ring = new G::Bitmap(n, n, PixelFormat32bppARGB);
        G::BitmapData d;
        G::Rect all(0, 0, n, n);
        ring->LockBits(&all, G::ImageLockModeWrite, PixelFormat32bppARGB, &d);
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            const double dx = x + 0.5 - n / 2.0, dy = y + 0.5 - n / 2.0, r = sqrt(dx * dx + dy * dy);
            const double a = min(1.0, max(0.0, min(px(R_OUT) - r + 0.5, r - px(R_IN) + 0.5)));
            reinterpret_cast<uint32_t*>(static_cast<BYTE*>(d.Scan0) + y * d.Stride)[x] = uint32_t(a * 255 + 0.5) << 24 | hsv_to_rgb(atan2(dy, dx) * 180 / PI, 1, 1);
        }
        ring->UnlockBits(&d);
        ring_size = n;
    }
    g.DrawImage(ring, px(CX) - n / 2, px(CY) - n / 2, n, n);
    G::Bitmap square(half * 2, half * 2, PixelFormat32bppRGB);
    G::BitmapData d;
    G::Rect all(0, 0, half * 2, half * 2);
    square.LockBits(&all, G::ImageLockModeWrite, PixelFormat32bppRGB, &d);
    const uint32_t pure = hsv_to_rgb(hue, 1, 1);
    for (int y = 0; y < half * 2; ++y) {
        const double v = 1 - y / (half * 2 - 1.0);
        for (int x = 0; x < half * 2; ++x) {
            const double s = x / (half * 2 - 1.0);
            auto mix = [&](int k) { return uint32_t(v * (255 + ((pure >> k & 255) - 255.0) * s) + 0.5) << k; };
            reinterpret_cast<uint32_t*>(static_cast<BYTE*>(d.Scan0) + y * d.Stride)[x] = mix(16) | mix(8) | mix(0);
        }
    }
    square.UnlockBits(&d);
    g.DrawImage(&square, px(CX) - half, px(CY) - half, half * 2, half * 2);
    auto dot = [&](G::REAL x, G::REAL y) {
        const G::REAL r = G::REAL(px(6));
        G::Pen black(argb(0x202020), G::REAL(px(4))), white(argb(0xffffff), G::REAL(px(2)));
        g.DrawEllipse(&black, x - r, y - r, r * 2, r * 2);
        g.DrawEllipse(&white, x - r, y - r, r * 2, r * 2);
    };
    G::REAL x, y;
    ring_point(hue, (R_OUT + R_IN) / 2, &x, &y);
    dot(x, y);
    dot(G::REAL(px(CX) - half + sat * half * 2), G::REAL(px(CY) - half + (1 - val) * half * 2));
}

void label(G::Graphics& g, const std::wstring& s, double x, double y, double size, uint32_t color, bool bold = false, double width = 0) {
    G::FontFamily fam(L"Microsoft YaHei UI");
    G::Font f(&fam, G::REAL(px(size)), bold ? G::FontStyleBold : G::FontStyleRegular, G::UnitPixel);
    G::SolidBrush b(argb(color));
    if (width > 0) g.DrawString(s.c_str(), -1, &f, G::RectF(G::REAL(px(x)), G::REAL(px(y)), G::REAL(px(width)), G::REAL(px(60))), nullptr, &b);
    else g.DrawString(s.c_str(), -1, &f, G::PointF(G::REAL(px(x)), G::REAL(px(y))), &b);
}

// What text sits on what: a warning when it gets hard to read.
std::wstring readability() {
    const struct { int text, back; const wchar_t* what; } pairs[] = {
        {TEXT, PANEL, L"文字在面板上"}, {TEXT, FIELD, L"文字在输入框里"}, {TEXT, SELECTED, L"文字在选中背景上"}, {TEXT, HOVER, L"文字在悬停背景上"},
        {BUTTON_TEXT, BUTTON, L"按钮上的字"}, {TITLE_TEXT, TITLE, L"标题栏文字"}};
    for (auto& p : pairs)
        if ((picked == p.text || picked == p.back) && contrast(shown(p.text), shown(p.back)) < 3) return std::wstring(p.what) + L"和底色太接近，会看不清";
    if (picked == BUTTON && contrast(shown(BUTTON), 0xffffff) < 2.4) return L"按钮太浅：上面的白色图标是固定的，会看不清";
    return L"";
}

void paint(HDC dc) {
    G::Graphics g(dc);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    g.Clear(argb(BG));
    label(g, L"配色", 16, 17, 13, INK, true);
    g.SetSmoothingMode(G::SmoothingModeNone);
    draw_sample(g);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    label(g, L"点示意图或下面的名字，选要改的地方", 16, 362, 12, SOFT);
    for (int r = 0; r < ROLE_COUNT; ++r) {
        const RECT c = role_rect(r);
        const G::Rect box(c.left, c.top, c.right - c.left, c.bottom - c.top);
        if (r == picked) { G::SolidBrush b(argb(0xdfe9fb)); g.FillRectangle(&b, box); G::Pen p(argb(BLUE)); g.DrawRectangle(&p, box); }
        G::SolidBrush b(argb(shown(r)));
        G::Pen p(argb(0x8a909c));
        const G::Rect sw(c.left + px(5), c.top + px(5), px(16), px(16));
        g.FillRectangle(&b, sw);
        g.DrawRectangle(&p, sw);
        label(g, role(r).label, (c.left + 0.0) * 96 / dpi + 25, (c.top + 0.0) * 96 / dpi + 4, 12, INK, cur().set[r]);
    }
    label(g, std::wstring(L"正在改：") + role(picked).label, 480, 62, 15, INK, true);
    label(g, readability(), 480, 86, 12, 0xb42318);
    draw_wheel(g);
    // new over old
    const uint32_t now = shown(picked), before = color_of(live->slot[slot()], picked, host.official(live->slot[slot()].base));
    G::SolidBrush a(argb(now)), b(argb(before));
    G::Pen p(argb(0x8a909c));
    g.FillRectangle(&a, px(480), px(392), px(60), px(28));
    g.FillRectangle(&b, px(480), px(420), px(60), px(28));
    g.DrawRectangle(&p, px(480), px(392), px(60), px(56));
    label(g, L"上：新颜色", 546, 397, 12, SOFT);
    label(g, L"下：原来的", 546, 425, 12, SOFT);
    label(g, L"色值", 640, 397, 12, INK);
    G::Pen line(argb(LINE));
    g.DrawLine(&line, px(480), px(466), px(844), px(466));
    label(g, L"界面字体", 480, 482, 12, INK);
    g.DrawLine(&line, px(16), px(600), px(844), px(600));
}

// ---- state to controls and back
void pull_color() {
    const uint32_t c = shown(picked);
    if (hsv_to_rgb(hue, sat, val) == c) return;   // keeps the hue while passing through grey
    double h, s, v;
    rgb_to_hsv(c, &h, &s, &v);
    if (s > 0 && v > 0) hue = h;
    if (v > 0) sat = s;
    val = v;
}

void fill_choices() {
    choices = builtin();
    const size_t own = choices.size();
    for (auto& t : store::presets()) choices.push_back(t);
    HWND c = item(ID_THEME);
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    int at = -1;
    for (size_t i = 0; i < choices.size(); ++i) {
        SendMessageW(c, CB_ADDSTRING, 0, LPARAM((i < own ? choices[i].name : L"★ " + choices[i].name).c_str()));
        if (choices[i] == cur()) at = int(i);
    }
    if (at < 0) {   // edited: shown as itself, not as the preset it came from
        SendMessageW(c, CB_ADDSTRING, 0, LPARAM((cur().name + L"（已修改，未保存）").c_str()));
        at = int(choices.size());
    }
    SendMessageW(c, CB_SETCURSEL, at, 0);
    const bool mine = at >= int(own) && at < int(choices.size());
    EnableWindow(item(ID_RENAME), mine);
    EnableWindow(item(ID_DELETE), mine);
}

void sync(bool list = true) {
    filling = true;
    pull_color();
    if (GetFocus() != item(ID_HEX)) SetWindowTextW(item(ID_HEX), to_hex(shown(picked)).c_str());
    EnableWindow(item(ID_ROLE_RESET), cur().set[picked]);
    if (list) fill_choices();
    HWND f = item(ID_FONT);
    const LRESULT at = draft.font.empty() ? 0 : SendMessageW(f, CB_FINDSTRINGEXACT, 0, LPARAM(draft.font.c_str()));
    SendMessageW(f, CB_SETCURSEL, at < 0 ? 0 : at, 0);
    EnableWindow(item(ID_FONT_RESET), !draft.font.empty());
    InvalidateRect(item(ID_LOCK), nullptr, TRUE);
    InvalidateRect(self, nullptr, FALSE);
    filling = false;
}

void changed(bool list = true) {
    sync(list);
    SetTimer(self, TIMER, 90, nullptr);   // SAI2 repaints everything: not on every mouse move
}

void set_color(uint32_t c) {
    cur().set[picked] = true;
    cur().color[picked] = safe_color(c);
}

void pick(int r) {
    picked = r;
    sync(false);
    SetWindowTextW(item(ID_HEX), to_hex(shown(picked)).c_str());
}

void wheel_to(int x, int y) {
    if (drag == 1) {
        hue = atan2(double(y - px(CY)), double(x - px(CX))) * 180 / PI;
        if (hue < 0) hue += 360;
    } else {
        const double half = px(HALF);
        sat = min(1.0, max(0.0, (x - px(CX) + half) / (half * 2)));
        val = 1 - min(1.0, max(0.0, (y - px(CY) + half) / (half * 2)));
    }
    set_color(hsv_to_rgb(hue, sat, val));
    changed(false);
}

// ---- asking for a name
std::wstring prompt_text;
bool prompt_ok;
LRESULT CALLBACK prompt_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL)) {
        if (LOWORD(w) == IDOK) {
            wchar_t b[61];
            GetDlgItemTextW(h, 10, b, 61);
            prompt_text = b;
            while (!prompt_text.empty() && iswspace(prompt_text.back())) prompt_text.pop_back();
            while (!prompt_text.empty() && iswspace(prompt_text.front())) prompt_text.erase(0, 1);
            if (prompt_text.empty()) { MessageBeep(MB_ICONWARNING); return 0; }
            prompt_ok = true;
        }
        DestroyWindow(h);
        return 0;
    }
    if (m == WM_CLOSE) { DestroyWindow(h); return 0; }
    if (m == WM_CTLCOLORSTATIC) { SetBkMode(HDC(w), TRANSPARENT); return LRESULT(GetSysColorBrush(COLOR_BTNFACE)); }
    return DefWindowProcW(h, m, w, l);
}

bool ask_name(const wchar_t* title, std::wstring* name) {
    RECT o;
    GetWindowRect(self, &o);
    RECT r{0, 0, px(360), px(112)};
    AdjustWindowRectEx(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    const int w = r.right - r.left, hh = r.bottom - r.top;
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, PROMPT, title, WS_POPUP | WS_CAPTION | WS_SYSMENU, (o.left + o.right - w) / 2, (o.top + o.bottom - hh) / 2, w, hh, self, nullptr, module_, nullptr);
    auto add = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int cw, int ch) {
        HWND c = CreateWindowExW(wcscmp(cls, L"EDIT") ? 0 : WS_EX_CLIENTEDGE, cls, text, WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(cw), px(ch), h, HMENU(INT_PTR(id)), module_, nullptr);
        SendMessageW(c, WM_SETFONT, WPARAM(font_ui), TRUE);
        return c;
    };
    HWND e = add(L"EDIT", name->c_str(), WS_TABSTOP | ES_AUTOHSCROLL, 10, 16, 20, 328, 28);
    SendMessageW(e, EM_LIMITTEXT, 60, 0);
    add(L"BUTTON", L"确定", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, 172, 66, 82, 30);
    add(L"BUTTON", L"取消", WS_TABSTOP, IDCANCEL, 262, 66, 82, 30);
    SendMessageW(e, EM_SETSEL, 0, -1);
    prompt_ok = false;
    EnableWindow(self, FALSE);
    ShowWindow(h, SW_SHOW);
    SetFocus(e);
    MSG m;
    while (IsWindow(h) && GetMessageW(&m, nullptr, 0, 0) > 0)
        if (!IsDialogMessageW(h, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    EnableWindow(self, TRUE);
    SetForegroundWindow(self);
    if (prompt_ok) *name = prompt_text;
    return prompt_ok;
}

int say(const std::wstring& text, UINT flags) { return MessageBoxW(self, text.c_str(), L"SAI2 主题配色", flags); }
bool is_builtin(const std::wstring& name) {
    for (auto& t : builtin()) if (t.name == name) return true;
    return false;
}
bool exists(const std::wstring& name) {
    for (auto& t : store::presets()) if (t.name == name) return true;
    return false;
}

bool save_as(const wchar_t* title, std::wstring name) {
    for (;;) {
        if (!ask_name(title, &name)) return false;
        if (is_builtin(name)) { say(L"这个名字是内置配色在用的，请换一个。", MB_OK | MB_ICONINFORMATION); continue; }
        if (name != cur().name && exists(name) && say(L"已经有一套叫「" + name + L"」的配色，要替换它吗？", MB_YESNO | MB_ICONQUESTION) != IDYES) continue;
        break;
    }
    Theme t = cur();
    t.name = name;
    if (!store::save_preset(t)) { say(L"没有保存成功。可能是磁盘满了，或者没有写入权限。", MB_OK | MB_ICONERROR); return false; }
    cur().name = name;
    return true;
}

bool file_dialog(bool save, std::wstring* path) {
    wchar_t b[1024] = {};
    if (save) wcsncpy(b, path->c_str(), 200);
    for (wchar_t* c = b; *c; ++c) if (wcschr(L"<>:\"/\\|?*", *c)) *c = L'_';
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = self;
    o.lpstrFilter = L"SAI2 配色文件 (*.saitheme)\0*.saitheme\0所有文件\0*.*\0";
    o.lpstrFile = b;
    o.nMaxFile = 1024;
    o.lpstrDefExt = L"saitheme";
    o.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST);
    if (!(save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o))) return false;
    *path = b;
    return true;
}

void command(int id, int code) {
    switch (id) {
    case ID_THEME:
        if (code == CBN_SELCHANGE && !filling) {
            const LRESULT i = SendMessageW(item(ID_THEME), CB_GETCURSEL, 0, 0);
            if (i >= 0 && i < LRESULT(choices.size())) { cur() = choices[size_t(i)]; changed(); }
        }
        break;
    case ID_SAVE: {
        std::wstring name = cur().name;
        if (is_builtin(name)) name = L"我的配色";
        if (save_as(L"保存这套配色", name)) sync();
        break;
    }
    case ID_RENAME: {
        const std::wstring old = cur().name;
        if (save_as(L"给配色改名", old) && cur().name != old) store::delete_preset(old);
        sync();
        break;
    }
    case ID_DELETE:
        if (say(L"要删除「" + cur().name + L"」吗？删除后不能找回。\n正在显示的颜色不会变。", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) { store::delete_preset(cur().name); sync(); }
        break;
    case ID_IMPORT: {
        std::wstring path, error;
        std::string text;
        Theme t;
        if (!file_dialog(false, &path)) break;
        if (!store::read_file(path, &text)) error = L"打不开这个文件";
        if (!error.empty() || !parse(text, &t, &error)) { say(L"没有导入：" + error + L"。", MB_OK | MB_ICONWARNING); break; }
        if (is_builtin(t.name)) t.name += L"（导入）";
        const std::wstring stem = t.name;
        for (int i = 2; exists(t.name); ++i) t.name = stem + L" " + std::to_wstring(i);
        if (!store::save_preset(t)) { say(L"没有保存成功。", MB_OK | MB_ICONERROR); break; }
        cur() = t;
        changed();
        break;
    }
    case ID_EXPORT: {
        std::wstring path = cur().name;
        if (file_dialog(true, &path) && !store::write_file(path, serialize(cur()))) say(L"没有导出成功，请换一个位置。", MB_OK | MB_ICONERROR);
        break;
    }
    case ID_HEX:
        if (code == EN_CHANGE && !filling && GetFocus() == item(ID_HEX)) {
            wchar_t b[32];
            uint32_t c;
            GetWindowTextW(item(ID_HEX), b, 32);
            if (parse_hex(b, &c)) { set_color(c); changed(false); }
        }
        if (code == EN_KILLFOCUS) { filling = true; SetWindowTextW(item(ID_HEX), to_hex(shown(picked)).c_str()); filling = false; fill_choices(); }
        break;
    case ID_ROLE_RESET: cur().set[picked] = false; changed(); break;
    case ID_FONT:
        if (code == CBN_SELCHANGE && !filling) {
            wchar_t b[LF_FACESIZE] = {};
            const LRESULT i = SendMessageW(item(ID_FONT), CB_GETCURSEL, 0, 0);
            if (i > 0 && SendMessageW(item(ID_FONT), CB_GETLBTEXTLEN, i, 0) < LF_FACESIZE) SendMessageW(item(ID_FONT), CB_GETLBTEXT, i, LPARAM(b));
            draft.font = b;
            changed(false);
        }
        break;
    case ID_FONT_RESET: draft.font.clear(); changed(false); break;
    case ID_LOCK: {
        const Theme now = cur();
        draft.lock = !draft.lock;
        cur() = now;
        changed();
        break;
    }
    case ID_RESET:
        if (say(L"把所有颜色和字体都恢复成官方的样子？\n你保存过的配色不会被删除。", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            for (int s = 0; s < 2; ++s) draft.slot[s] = builtin()[size_t(s)];
            draft.lock = false;
            draft.font.clear();
            changed();
        }
        break;
    case ID_MORE: {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (draft.theme_on ? MF_CHECKED : 0), 1, L"启用主题配色");
        AppendMenuW(m, MF_STRING | (draft.font_on ? MF_CHECKED : 0), 2, L"启用更改字体");
        if (host.tools) {
            AppendMenuW(m, MF_STRING | (host.tools->picker_button ? MF_CHECKED : 0), 4, L"启用取色窗口");
            AppendMenuW(m, MF_STRING | (host.tools->gray_button ? MF_CHECKED : 0), 5, L"启用灰度预览");
            AppendMenuW(m, MF_STRING | (host.tools->filter_button ? MF_CHECKED : 0), 6, L"启用滤镜");
            AppendMenuW(m, MF_STRING | (host.tools->more_button ? MF_CHECKED : 0), 14, L"启用工具菜单");
            AppendMenuW(m, MF_STRING | (host.tools->diary_strip ? MF_CHECKED : 0), 7, L"底部显示绘画记录");
            AppendMenuW(m, MF_STRING | (host.tools->tip_cursor ? MF_CHECKED : 0), 8, L"光标处显示笔刷形状");
            AppendMenuW(m, MF_STRING | (host.tools->big_thumb ? MF_CHECKED : 0), 9, L"停在图层上时显示大图");
            HMENU habits = CreatePopupMenu();
            AppendMenuW(habits, MF_STRING | (host.tools->snap_turn ? MF_CHECKED : 0), 10, L"旋转画布时按 Shift，每 22.5° 停一下");
            AppendMenuW(habits, MF_STRING | (host.tools->pick_unlocked ? MF_CHECKED : 0), 11, L"取色时跳过锁定的图层");
            AppendMenuW(habits, MF_STRING | (host.tools->erase_locked ? MF_CHECKED : 0), 12, L"锁定透明度时，橡皮和透明色也能擦掉");
            AppendMenuW(habits, MF_STRING | (host.tools->turn_frame ? MF_CHECKED : 0), 13, L"自由变换时按住 ~ 拖动，只转选框");
            AppendMenuW(habits, MF_STRING | (host.tools->snap_move ? MF_CHECKED : 0), 15, L"移动图层时，靠近画布中线和边就吸住（按住 Alt 不吸）");
            AppendMenuW(habits, MF_STRING | (host.tools->solo ? MF_CHECKED : 0), 16, L"在图层上按住不动，只看这一层");
            AppendMenuW(m, MF_POPUP, UINT_PTR(habits), L"画画习惯");
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 3, L"打开配色和日志所在的文件夹");
        RECT r;
        GetWindowRect(item(ID_MORE), &r);
        const int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_BOTTOMALIGN, r.left, r.top, 0, self, nullptr);
        DestroyMenu(m);
        if (c == 1) { draft.theme_on = !draft.theme_on; changed(); }
        if (c == 2) { draft.font_on = !draft.font_on; changed(); }
        if (c == 4) host.tools->picker_button = !host.tools->picker_button;
        if (c == 5) host.tools->gray_button = !host.tools->gray_button;
        if (c == 6) host.tools->filter_button = !host.tools->filter_button;
        if (c == 14) host.tools->more_button = !host.tools->more_button;
        if (c == 7) host.tools->diary_strip = !host.tools->diary_strip;
        if (c == 8) host.tools->tip_cursor = !host.tools->tip_cursor;
        if (c == 9) host.tools->big_thumb = !host.tools->big_thumb;
        if (c == 10) host.tools->snap_turn = !host.tools->snap_turn;
        if (c == 11) host.tools->pick_unlocked = !host.tools->pick_unlocked;
        if (c == 12) host.tools->erase_locked = !host.tools->erase_locked;
        if (c == 15) host.tools->snap_move = !host.tools->snap_move;
        if (c == 16) host.tools->solo = !host.tools->solo;
        if (c == 13) host.tools->turn_frame = !host.tools->turn_frame;
        if (c >= 4) host.tools_changed();     // at once, not with 确定: no colours involved
        if (c == 3) ShellExecuteW(self, L"open", store::folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    }
    case ID_OK_ALL:
        *live = draft;
        KillTimer(self, TIMER);
        host.apply(draft);
        if (!store::save(draft)) say(L"颜色已经换好，但没能存到磁盘，下次打开会变回来。", MB_OK | MB_ICONWARNING);
        DestroyWindow(self);
        break;
    case IDCANCEL:
    case ID_CANCEL_ALL:
        KillTimer(self, TIMER);
        host.apply(*live);
        DestroyWindow(self);
        break;
    }
}

void draw_button(const DRAWITEMSTRUCT* d) {
    wchar_t text[64];
    GetWindowTextW(d->hwndItem, text, 64);
    const bool off = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED, main = d->CtlID == ID_OK_ALL;
    G::Graphics g(d->hDC);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    g.Clear(argb(BG));
    const G::Rect r(0, 0, d->rcItem.right - 1, d->rcItem.bottom - 1);
    G::FontFamily fam(L"Microsoft YaHei UI");
    G::Font f(&fam, G::REAL(px(12)), G::FontStyleRegular, G::UnitPixel);
    G::StringFormat center;
    center.SetLineAlignment(G::StringAlignmentCenter);
    G::RectF where(0, 0, G::REAL(d->rcItem.right), G::REAL(d->rcItem.bottom));
    if (d->CtlID == ID_LOCK) {
        const G::Rect box(px(1), (d->rcItem.bottom - px(16)) / 2, px(16), px(16));
        G::SolidBrush b(argb(draft.lock ? BLUE : 0xffffff));
        G::Pen p(argb(draft.lock ? BLUE : 0x8a909c));
        g.FillRectangle(&b, box);
        g.DrawRectangle(&p, box);
        if (draft.lock) { G::Pen w(argb(0xffffff), G::REAL(px(2))); const G::Point t[3] = {{box.X + px(3), box.Y + px(8)}, {box.X + px(7), box.Y + px(12)}, {box.X + px(13), box.Y + px(4)}}; g.DrawLines(&w, t, 3); }
        where.X = G::REAL(px(22));
        where.Width -= where.X;
    } else {
        G::SolidBrush b(argb(main ? (down ? 0x2458b3 : BLUE) : down ? 0xdfe4ec : 0xffffff));
        G::Pen p(argb(main ? BLUE : off ? 0xe1e4ea : 0xb6bcc7));
        g.FillRectangle(&b, r);
        g.DrawRectangle(&p, r);
        center.SetAlignment(G::StringAlignmentCenter);
    }
    G::SolidBrush ink(argb(main ? 0xffffff : off ? 0xa3a9b4 : INK));
    g.DrawString(text, -1, &f, where, &center, &ink);
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) { RECT c = d->rcItem; InflateRect(&c, -3, -3); DrawFocusRect(d->hDC, &c); }
}

int CALLBACK add_font(const LOGFONTW* f, const TEXTMETRICW*, DWORD, LPARAM out) {
    if (f->lfFaceName[0] != L'@') reinterpret_cast<std::vector<std::wstring>*>(out)->push_back(f->lfFaceName);
    return 1;
}

void place() {      // positions in 96-dpi units
    static const struct { int id, x, y, w, h; } P[] = {
        {ID_THEME, 56, 13, 300, 400}, {ID_SAVE, 366, 12, 84, 28}, {ID_RENAME, 456, 12, 64, 28}, {ID_DELETE, 526, 12, 64, 28}, {ID_IMPORT, 700, 12, 68, 28}, {ID_EXPORT, 776, 12, 68, 28},
        {ID_HEX, 676, 394, 88, 24}, {ID_ROLE_RESET, 676, 424, 168, 26}, {ID_FONT, 546, 478, 214, 400}, {ID_FONT_RESET, 768, 477, 76, 26},
        {ID_LOCK, 480, 516, 364, 26}, {ID_MORE, 16, 612, 92, 30}, {ID_RESET, 116, 612, 130, 30}, {ID_CANCEL_ALL, 654, 612, 90, 30}, {ID_OK_ALL, 754, 612, 90, 30}};
    if (font_ui) DeleteObject(font_ui);
    font_ui = CreateFontW(-px(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    for (auto& p : P) {
        SendMessageW(item(p.id), WM_SETFONT, WPARAM(font_ui), TRUE);
        SetWindowPos(item(p.id), nullptr, px(p.x), px(p.y), px(p.w), px(p.h), SWP_NOZORDER);
    }
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        self = h;
        auto add = [&](int id, const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex = 0) { CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 10, 10, h, HMENU(INT_PTR(id)), module_, nullptr); };
        add(ID_THEME, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL);
        const struct { int id; const wchar_t* text; } B[] = {{ID_SAVE, L"保存为…"}, {ID_RENAME, L"改名"}, {ID_DELETE, L"删除"}, {ID_IMPORT, L"导入…"}, {ID_EXPORT, L"导出…"}, {ID_ROLE_RESET, L"这一项用官方颜色"}, {ID_FONT_RESET, L"恢复默认"}, {ID_LOCK, L"白色系和暗色系都用这一套配色"}, {ID_MORE, L"功能开关"}, {ID_RESET, L"全部恢复官方"}, {ID_CANCEL_ALL, L"取消"}, {ID_OK_ALL, L"确定"}};
        for (int i = 0; i < 5; ++i) add(B[i].id, L"BUTTON", B[i].text, BS_OWNERDRAW);
        add(ID_HEX, L"EDIT", L"", ES_AUTOHSCROLL | ES_CENTER, WS_EX_CLIENTEDGE);
        add(B[5].id, L"BUTTON", B[5].text, BS_OWNERDRAW);
        add(ID_FONT, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL);
        for (int i = 6; i < 12; ++i) add(B[i].id, L"BUTTON", B[i].text, BS_OWNERDRAW);
        std::vector<std::wstring> fonts;
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        HDC dc = GetDC(h);
        EnumFontFamiliesExW(dc, &lf, add_font, LPARAM(&fonts), 0);
        ReleaseDC(h, dc);
        std::sort(fonts.begin(), fonts.end(), [](auto& a, auto& b) { return CompareStringEx(LOCALE_NAME_USER_DEFAULT, 0, a.c_str(), -1, b.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN; });
        fonts.erase(std::unique(fonts.begin(), fonts.end()), fonts.end());
        SendMessageW(item(ID_FONT), CB_ADDSTRING, 0, LPARAM(L"跟随配色（一般是默认字体）"));
        for (auto& f : fonts) SendMessageW(item(ID_FONT), CB_ADDSTRING, 0, LPARAM(f.c_str()));
        place();
        pull_color();
        sync();
        return 0;
    }
    case WM_DPICHANGED: {
        dpi = LOWORD(w);
        const RECT* r = reinterpret_cast<RECT*>(l);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        place();
        InvalidateRect(h, nullptr, TRUE);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        paint(mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DRAWITEM: draw_button(reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE;
    case WM_LBUTTONDOWN: {
        const int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        const POINT p{x, y};
        SetFocus(h);
        const double d = hypot(x - px(CX), y - px(CY));
        if (d >= px(R_IN) - 2 && d <= px(R_OUT) + 2) drag = 1;
        else if (abs(x - px(CX)) <= px(HALF) && abs(y - px(CY)) <= px(HALF)) drag = 2;
        if (drag) { SetCapture(h); wheel_to(x, y); return 0; }
        for (int r = 0; r < ROLE_COUNT; ++r) { const RECT c = role_rect(r); if (PtInRect(&c, p)) { pick(r); return 0; } }
        for (size_t i = spots.size(); i--;) if (PtInRect(&spots[i].r, p)) { pick(spots[i].role); return 0; }
        return 0;
    }
    case WM_MOUSEMOVE: if (drag) wheel_to(GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_LBUTTONUP: if (drag) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: if (drag) { drag = 0; sync(); } return 0;
    case WM_TIMER: KillTimer(h, TIMER); host.apply(draft); return 0;
    case WM_COMMAND: command(LOWORD(w), HIWORD(w)); return 0;
    case WM_CLOSE: command(ID_CANCEL_ALL, 0); return 0;
    case WM_DESTROY: self = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

HWND window() { return self; }

void open(HWND owner, HINSTANCE module, const Host& h, Settings* settings) {
    if (self) { SetForegroundWindow(self); return; }
    module_ = module;
    host = h;
    live = settings;
    draft = *settings;
    static ULONG_PTR gdip;
    if (!gdip) {
        G::GdiplusStartupInput in;
        G::GdiplusStartup(&gdip, &in, nullptr);
        WNDCLASSEXW c{};
        c.cbSize = sizeof c;
        c.lpfnWndProc = proc;
        c.hInstance = module;
        c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
        c.lpszClassName = CLASS;
        RegisterClassExW(&c);
        c.lpfnWndProc = prompt_proc;
        c.lpszClassName = PROMPT;
        c.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        RegisterClassExW(&c);
    }
    using DpiFn = UINT(WINAPI*)(HWND);
    using AdjustFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    HMODULE user = GetModuleHandleW(L"user32.dll");
    auto dpi_of = reinterpret_cast<DpiFn>(reinterpret_cast<void*>(GetProcAddress(user, "GetDpiForWindow")));
    auto adjust = reinterpret_cast<AdjustFn>(reinterpret_cast<void*>(GetProcAddress(user, "AdjustWindowRectExForDpi")));
    dpi = dpi_of && owner ? int(dpi_of(owner)) : 96;
    if (!owner) { HDC dc = GetDC(nullptr); dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(nullptr, dc); }
    MONITORINFO mi{sizeof mi, {}, {}, 0};
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY), &mi);
    // A small screen at high scaling: shrink the whole panel rather than hide its buttons.
    dpi = min(dpi, int(min((mi.rcWork.bottom - mi.rcWork.top - 40) * 96 / H, (mi.rcWork.right - mi.rcWork.left) * 96 / W)));
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    RECT r{0, 0, px(W), px(H)};
    if (adjust) adjust(&r, style, FALSE, 0, UINT(dpi)); else AdjustWindowRectEx(&r, style, FALSE, 0);
    const int cw = r.right - r.left, ch = r.bottom - r.top;
    HWND hwnd = CreateWindowExW(0, CLASS, L"SAI2 主题配色", style, (mi.rcWork.left + mi.rcWork.right - cw) / 2, (mi.rcWork.top + mi.rcWork.bottom - ch) / 2, cw, ch, owner, nullptr, module, nullptr);
    if (hwnd) ShowWindow(hwnd, SW_SHOW);
}

}  // namespace panel
