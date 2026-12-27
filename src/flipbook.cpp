#include <atomic>
#include <math.h>
#include <memory>
#include <mutex>
#include <string.h>
#include "bridge.h"
#include "core/gif.h"
#include "edits.h"
#include "extras.h"
#include "form.h"
#include "merged.h"
#include "sai.h"
#include "store.h"
#include "view.h"

// Layers as the frames of an animation: played in a window of its own, with the frames before and
// after shown faintly over the canvas while drawing. Nothing in the picture is changed.
namespace {
using namespace tools;
namespace G = Gdiplus;
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
constexpr UINT_PTR WATCH = 1, PLAY = 2;
const wchar_t SHEET[] = L"Sai2PluginOnion";

struct Frame { uint32_t id = 0; std::wstring name; win::Picture p; };
struct Want { int longest = 900, before = 0, after = 0; bool all = false, ground = false; uint64_t known = 0; };
struct Got { bool open = false, same = false; uint64_t mark = 0; int now = -1, canvas_w = 0, canvas_h = 0; std::vector<Frame> frames; Frame ground; };

// ---- on SAI2's thread
void* next_beside(void* l) { const int d = in<uint8_t>(l, 0x209); do l = in<void*>(l, 0); while (l && in<uint8_t>(l, 0x209) > d); return l && in<uint8_t>(l, 0x209) == d ? l : nullptr; }
void add_layer(void* l, int level, win::Picture* p, std::vector<float>& sum, bool whatever) {       // over what is there
    if (in<int>(l, 0x204) != 4 || in<uint8_t>(l, 0x208) > 1 || (!whatever && !in<uint8_t>(l, 0x210))) return;
    void* image = in<void*>(l, 0xf0 + 8 * level);
    if (!image) return;
    const auto unpack = in<uint8_t>(l, 0x208) == 1 ? reinterpret_cast<void (*)(void*, const void*, int)>(in<uintptr_t>(in<void*>(l, 0x18), 0x338)) : nullptr;
    auto** state = in<const uint8_t**>(image, 0);
    auto** cell = in<const uint64_t**>(image, 8);
    const float k = float(in<uint16_t>(l, 0x40)) / 16384 / 16384;
    alignas(16) uint16_t t[4096];
    for (int ty = max(0, in<int>(image, 0x24)); ty < min(in<int>(image, 0x2c), (p->h + 31) / 32); ++ty) for (int tx = max(0, in<int>(image, 0x20)); tx < min(in<int>(image, 0x28), (p->w + 31) / 32); ++tx) {
        const int s = state[ty][tx];
        const uint64_t c = cell[ty][tx];
        if (s & 1) { if (unpack) unpack(t, reinterpret_cast<const void*>(c), 1024); else memcpy(t, reinterpret_cast<const void*>(c), 8192); }
        else if (s & 2 && c) { alignas(16) uint64_t flat[2] = {c, 0}, px[2] = {c, 0}; if (unpack) unpack(px, flat, 1); for (int i = 0; i < 1024; ++i) memcpy(t + i * 4, px, 8); }
        else continue;
        for (int y = 0; y < 32 && ty * 32 + y < p->h; ++y) for (int x = 0; x < 32 && tx * 32 + x < p->w; ++x) {
            const uint16_t* q = t + (y * 32 + x) * 4;
            if (!q[3]) continue;
            float* o = &sum[(size_t(ty * 32 + y) * size_t(p->w) + size_t(tx * 32 + x)) * 4];
            const float bare = 1 - float(q[3]) * k;
            for (int n = 0; n < 4; ++n) o[n] = o[n] * bare + float(q[n]) * k;
        }
    }
}
Frame read(void* l, const merged::Size& s) {
    Frame f;
    f.id = in<uint32_t>(l, 0x200);
    if (const wchar_t* n = in<const wchar_t*>(l, 0x278)) f.name = std::wstring(n, wcsnlen(n, 60));
    f.p.w = s.w; f.p.h = s.h;
    std::vector<float> sum(size_t(s.w) * size_t(s.h) * 4, 0.0f);
    if (in<int>(l, 0x204) == 3) {       // a folder: what is in it, from the bottom, laid over each other
        std::vector<void*> parts;
        const int d = in<uint8_t>(l, 0x209);
        for (void* q = in<void*>(l, 0); q && in<uint8_t>(q, 0x209) > d; q = in<void*>(q, 0)) parts.push_back(q);
        for (size_t i = parts.size(); i-- > 0;) add_layer(parts[i], s.level, &f.p, sum, false);
    } else add_layer(l, s.level, &f.p, sum, true);
    f.p.px.resize(size_t(s.w) * size_t(s.h));
    for (size_t i = 0; i < f.p.px.size(); ++i) {
        const float *o = &sum[i * 4], a = min(1.0f, o[3]);
        uint32_t c = uint32_t(a * 255 + 0.5f) << 24;
        if (c) for (int n = 0; n < 3; ++n) c |= uint32_t(min(255.0f, max(0.0f, o[n] / a * 255 + 0.5f))) << (8 * n);
        f.p.px[i] = c;
    }
    return f;
}
void collect(const Want& w, Got* g) {
    void* doc = sai::at<void*>(sai::host->filters.doc);
    if (!edits::ready() || !doc) return;
    void* cur = in<void*>(doc, 0x230);
    if (!cur) return;
    // The folder the chosen layer lies in, or that is chosen itself; else everything at the top.
    void* first = in<void*>(doc, 0x1d0);
    std::vector<void*> path;            // the folders around the chosen layer
    for (void* l = first; l && l != cur; l = in<void*>(l, 0)) { while (!path.empty() && in<uint8_t>(path.back(), 0x209) >= in<uint8_t>(l, 0x209)) path.pop_back(); if (in<int>(l, 0x204) == 3) path.push_back(l); }
    while (!path.empty() && in<uint8_t>(path.back(), 0x209) >= in<uint8_t>(cur, 0x209)) path.pop_back();
    void* inner = cur;                  // which frame the chosen layer belongs to
    if (path.size() > 1) inner = path[1];       // frames that are folders themselves
    void* start = path.empty() ? (in<int>(cur, 0x204) == 3 && in<void*>(cur, 0) && in<uint8_t>(in<void*>(cur, 0), 0x209) > in<uint8_t>(cur, 0x209) ? in<void*>(cur, 0) : first) : in<void*>(path[0], 0);
    std::vector<void*> all;             // top one first
    for (void* l = start; l; l = next_beside(l)) all.push_back(l);
    std::reverse(all.begin(), all.end());
    void* ground = nullptr;
    if (w.ground && all.size() > 1) { ground = all[0]; all.erase(all.begin()); }
    const merged::Size s = merged::fit(doc, w.longest);
    const RECT r = in<RECT>(doc, 0x20);
    g->open = true;
    g->canvas_w = r.right - r.left; g->canvas_h = r.bottom - r.top;
    uint64_t mark = uint64_t(uintptr_t(doc)) * 31 + uint64_t(s.level) + (ground ? 7 : 0);
    for (void* l : all) mark = (mark ^ in<uint32_t>(l, 0x200)) * 1099511628211ull;
    for (size_t i = 0; i < all.size(); ++i) if (all[i] == inner) g->now = int(i);
    mark = (mark ^ uint64_t(uint32_t(g->now))) * 1099511628211ull;
    mark = (mark ^ uint64_t(w.before * 16 + w.after)) * 1099511628211ull;
    g->mark = mark;
    if (!w.all && mark == w.known) { g->same = true; return; }
    for (int i = 0; i < int(all.size()); ++i) {
        const bool near_ = g->now >= 0 && i != g->now && i >= g->now - w.before && i <= g->now + w.after;
        if (w.all || near_) g->frames.push_back(read(all[size_t(i)], s));
        else { Frame f; f.id = in<uint32_t>(all[size_t(i)], 0x200); g->frames.push_back(f); }
    }
    if (ground && w.all) g->ground = read(ground, s);
}

class Flip : public win::Window {
public:
    Flip() : Window(L"Sai2PluginFlip", L"动画", ToolSettings::FRAMES_, 520, 520, 500, 380) {}
    void drop_sheet() { if (sheet) DestroyWindow(sheet); sheet = nullptr; UnregisterClassW(SHEET, module_); }
private:
    std::shared_ptr<Got> film = std::make_shared<Got>(), skin = std::make_shared<Got>();
    std::atomic<bool> waiting{false};
    std::mutex lock;
    std::shared_ptr<Got> fresh;             // from SAI2's thread, for skin
    int fps = 12, at = 0, before = 1, after = 1;
    bool playing = false, onion = true, ground = false;
    std::wstring said;
    HWND sheet = nullptr;
    struct { POINT a, b; RECT r; uint64_t mark; } seen{};
    RECT screen{};

    void opened() override { SetTimer(self, WATCH, 60, nullptr); fetch(); }
    void closed() override { playing = false; if (sheet) ShowWindow(sheet, SW_HIDE); film = std::make_shared<Got>(); skin = std::make_shared<Got>(); seen = {}; }
    void fetch() {
        said.clear();
        auto g = std::make_shared<Got>();
        Want w;
        w.all = true; w.ground = ground;
        if (!bridge::run([w, g] { collect(w, g.get()); }, 20000) || !g->open) { said = L"没有打开画布，或者 SAI2 正在忙。"; return; }
        film = g;
        at = max(0, min(g->now, int(g->frames.size()) - 1));
    }
    // What lies around the frame being drawn, asked for again only when another one is chosen.
    void look() {
        if (!onion || waiting.exchange(true)) return;
        auto g = std::make_shared<Got>();
        Want w;
        w.before = before; w.after = after; w.ground = ground; w.known = skin->mark; w.longest = 1300;
        bridge::post([this, w, g] { if (GetAsyncKeyState(VK_LBUTTON) >= 0) collect(w, g.get()); waiting = false; if (g->open && !g->same) { std::lock_guard<std::mutex> hold(lock); fresh = g; } });
    }
    void show_skin() {
        HWND canvas = view::window();
        if (!onion || !canvas || !IsWindowVisible(canvas) || IsIconic(host.owner) || skin->now < 0 || skin->frames.empty() || playing) { if (sheet && IsWindowVisible(sheet)) { ShowWindow(sheet, SW_HIDE); seen = {}; } return; }
        decltype(seen) s{};
        GetWindowRect(canvas, &s.r);
        view::to_client(0, 0, &s.a);
        view::to_client(float(skin->canvas_w), float(skin->canvas_h), &s.b);
        s.mark = skin->mark;
        if (sheet && !memcmp(&s, &seen, sizeof s)) return;
        if (!sheet) {
            WNDCLASSW c{};
            c.lpfnWndProc = DefWindowProcW;
            c.hInstance = module_;
            c.lpszClassName = SHEET;
            RegisterClassW(&c);
            sheet = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, SHEET, L"", WS_POPUP, 0, 0, 1, 1, host.owner, nullptr, module_, nullptr);
            if (!sheet) return;
        }
        seen = s;
        Buffer b;
        const int w = s.r.right - s.r.left, h = s.r.bottom - s.r.top;
        if (!b.size(w, h)) return;
        memset(b.px, 0, size_t(w) * size_t(h) * 4);
        {
            G::Bitmap m(w, h, w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(b.px));
            G::Graphics g(&m);
            POINT o{}, x{}, y{};
            view::to_client(0, 0, &o); view::to_client(float(skin->canvas_w), 0, &x); view::to_client(0, float(skin->canvas_h), &y);
            const G::PointF to[3] = {{G::REAL(o.x), G::REAL(o.y)}, {G::REAL(x.x), G::REAL(x.y)}, {G::REAL(y.x), G::REAL(y.y)}};
            g.SetInterpolationMode(G::InterpolationModeBilinear);
            g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
            for (int far_ = max(before, after); far_ > 0; --far_) for (int side = -1; side < 2; side += 2) {
                const int i = skin->now + side * far_;
                if (i < 0 || i >= int(skin->frames.size()) || skin->frames[size_t(i)].p.px.empty() || far_ > (side < 0 ? before : after)) continue;
                win::Picture& p = skin->frames[size_t(i)].p;
                G::Bitmap pic(p.w, p.h, p.w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(p.px.data()));
                // Red: before. Blue: after. The further the fainter.
                const float r = side < 0 ? 0.55f : 0.0f, gr = side < 0 ? 0.05f : 0.22f, bl = side < 0 ? 0.08f : 0.6f;
                const G::ColorMatrix tint = {{{0.45f, 0, 0, 0, 0}, {0, 0.45f, 0, 0, 0}, {0, 0, 0.45f, 0, 0}, {0, 0, 0, 0.42f / float(far_), 0}, {r, gr, bl, 0, 1}}};
                G::ImageAttributes a;
                a.SetColorMatrix(&tint);
                g.DrawImage(&pic, to, 3, 0, 0, G::REAL(p.w), G::REAL(p.h), G::UnitPixel, &a);
            }
        }
        SIZE size = {w, h};
        POINT zero = {}, where = {s.r.left, s.r.top};
        BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(sheet, nullptr, &where, &size, b.dc, &zero, 0, &how, ULW_ALPHA);
        ShowWindow(sheet, SW_SHOWNOACTIVATE);
    }
    void tick(UINT_PTR id) override {
        if (id == WATCH) { { std::lock_guard<std::mutex> hold(lock); if (fresh) { skin = fresh; fresh.reset(); } } look(); show_skin(); }
        if (id == PLAY && playing && !film->frames.empty()) { at = (at + 1) % int(film->frames.size()); InvalidateRect(self, &screen, FALSE); }
    }
    void play() { playing = !playing; if (playing) { fetch(); at = 0; SetTimer(self, PLAY, UINT(1000 / fps), nullptr); } else KillTimer(self, PLAY); }
    void speed(int d) { fps = max(1, min(30, fps + d)); if (playing) SetTimer(self, PLAY, UINT(1000 / fps), nullptr); }
    static void over_(uint32_t* to, const win::Picture& p) {
        for (size_t i = 0; i < p.px.size(); ++i) {
            const uint32_t c = p.px[i], a = c >> 24, b = to[i], ba = b >> 24;
            if (!a) continue;
            if (a == 255 || !ba) { to[i] = c; continue; }
            const uint32_t all = a * 255 + ba * (255 - a);
            uint32_t o = (all + 127) / 255;
            for (int s = 16; s >= 0; s -= 8) o = o << 8 | ((c >> s & 255) * a * 255 + (b >> s & 255) * ba * (255 - a) + all / 2) / all;
            to[i] = o;
        }
    }
    std::vector<uint32_t> whole(size_t i, bool paper) const {
        const win::Picture& p = film->frames[i].p;
        std::vector<uint32_t> o(p.px.size(), paper ? 0xffffffff : 0);
        if (!film->ground.p.px.empty()) over_(o.data(), film->ground.p);
        over_(o.data(), p);
        return o;
    }
    std::shared_ptr<Got> larger(int longest) const {        // read again for a file
        auto g = std::make_shared<Got>();
        Want w;
        w.all = true; w.ground = ground; w.longest = longest;
        return bridge::run([w, g] { collect(w, g.get()); }, 60000) && g->open ? g : nullptr;
    }
    void save_gif() {
        if (film->frames.empty()) return;
        std::vector<form::Field> f{{L"每秒几帧", std::to_wstring(fps), true, 1, 30}, {L"背景", L"白色"}};
        f[1].choice = {L"白色", L"透明"};
        if (!form::ask(self, L"导出 GIF", &f)) return;
        std::wstring path = L"动画.gif";
        if (!form::file(self, true, L"导出 GIF", L"GIF 动画 (*.gif)\0*.gif\0\0", L"gif", &path)) return;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        const auto g = larger(1600);
        if (!g || g->frames.empty()) { said = L"没有读到画布，再试一次。"; return; }
        const auto keep = film;
        film = g;
        gif::Writer w(film->frames[0].p.w, film->frames[0].p.h);
        const int each = f[0].get();
        for (size_t i = 0; i < film->frames.size(); ++i) w.add(whole(i, f[1].value == L"白色").data(), int((i + 1) * 100 / size_t(each) - i * 100 / size_t(each)));
        said = store::write_file(path, w.done()) ? L"存好了，" + std::to_wstring(film->frames.size()) + L" 帧，" + std::to_wstring(g->frames[0].p.w) + L" × " + std::to_wstring(g->frames[0].p.h) + L"。" : L"没有保存成功，可能磁盘满了。";
        film = keep;
    }
    void save_all() {
        std::wstring dir;
        if (!form::folder(self, L"每一帧存成一张 PNG，放在哪个文件夹", &dir)) return;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        const auto g = larger(1 << 30);
        if (!g) { said = L"没有读到画布，再试一次。"; return; }
        std::wstring base = dir + L"\\帧";
        for (int k = 2; GetFileAttributesW((base + L"_001.png").c_str()) != INVALID_FILE_ATTRIBUTES; ++k) base = dir + L"\\帧(" + std::to_wstring(k) + L")";
        const auto keep = film;
        film = g;
        size_t good = 0;
        for (size_t i = 0; i < g->frames.size(); ++i) { wchar_t n[16]; swprintf(n, 16, L"_%03d.png", int(i) + 1); good += win::save_png(base + n, whole(i, false).data(), g->frames[i].p.w, g->frames[i].p.h, true); }
        film = keep;
        said = good == g->frames.size() ? L"存好了，" + std::to_wstring(good) + L" 张。" : L"有 " + std::to_wstring(g->frames.size() - good) + L" 张没有保存成功。";
    }
    void press(POINT p, Press) override { drag(p); }
    void drag(POINT p) override { if (film->frames.size() > 1 && p.y >= screen.bottom && p.y < screen.bottom + px(24)) { at = max(0, min(int(film->frames.size()) - 1, int(double(p.x - screen.left) / (screen.right - screen.left) * double(film->frames.size())))); again(); } }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10);
        int x = m, y = m;
        x = row(g, x, y, icon::ONION, L"洋葱皮", [this] { onion = !onion; }, onion);
        text(g, L"前", {x, y, x + px(18), y + px(26)}, px(13), ink()); x += px(20);
        x = row(g, x, y, std::to_wstring(before).c_str(), [this] { before = (before + 1) % 4; }, false, onion);
        text(g, L"后", {x, y, x + px(18), y + px(26)}, px(13), ink()); x += px(20);
        x = row(g, x, y, std::to_wstring(after).c_str(), [this] { after = (after + 1) % 4; }, false, onion);
        x = row(g, x + px(6), y, icon::BACKDROP, L"最下层当背景", [this] { ground = !ground; fetch(); }, ground);
        screen = {m, y + px(34), b.w - m, b.h - px(98)};
        const int n = int(film->frames.size());
        G::SolidBrush floor(argb(host.look(theme::CANVAS)));
        g.FillRectangle(&floor, INT(screen.left), INT(screen.top), INT(screen.right - screen.left), INT(screen.bottom - screen.top));
        if (n) {
            at = min(at, n - 1);
            const win::Picture& p = film->frames[size_t(at)].p;
            const double k = min(double(screen.right - screen.left) / p.w, double(screen.bottom - screen.top) / p.h);
            const int w = max(1, int(p.w * k)), h = max(1, int(p.h * k)), left = (screen.left + screen.right - w) / 2, top = (screen.top + screen.bottom - h) / 2;
            std::vector<uint32_t> all = whole(size_t(at), true);
            G::Bitmap pic(p.w, p.h, p.w * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(all.data()));
            g.SetInterpolationMode(playing ? G::InterpolationModeBilinear : G::InterpolationModeHighQualityBilinear);
            g.DrawImage(&pic, left, top, w, h);
            const int bar = screen.right - screen.left;
            for (int i = 0; i < n; ++i) { const int l = screen.left + bar * i / n, r = screen.left + bar * (i + 1) / n; G::SolidBrush s(argb(i == at ? host.look(theme::ACCENT) : mix(back(), ink(), 0.22))); g.FillRectangle(&s, l, INT(screen.bottom) + px(8), max(1, r - l - (bar / n > 4 ? 2 : 0)), px(8)); }
        }
        y = b.h - px(70);
        const std::wstring line = n ? std::to_wstring(at + 1) + L" / " + std::to_wstring(n) + (film->frames[size_t(at)].name == L"图层" ? L"" : L"　" + film->frames[size_t(at)].name) : L"没有图层";
        text(g, said.empty() ? line : said, {m, y, b.w - m, y + px(22)}, px(12), soft(), 0);
        y = b.h - px(38); x = m;
        x = row(g, x, y, playing ? icon::PAUSE : icon::PLAY, playing ? L"停" : L"播放", [this] { play(); }, playing, n > 1 || playing);
        x = row(g, x, y, icon::MINUS, L"慢一点", [this] { speed(-1); });
        text(g, std::to_wstring(fps) + L" fps", {x - px(4), y, x + px(56), y + px(26)}, px(12), ink()); x += px(56);
        x = row(g, x, y, icon::PLUS, L"快一点", [this] { speed(1); });
        x = row(g, x + px(4), y, icon::REFRESH, L"重新读画布", [this] { fetch(); });
        x = row(g, x, y, icon::FILM, L"导出 GIF", [this] { save_gif(); }, false, n > 0);
        x = row(g, x, y, icon::EXPORT_ALL, L"导出每帧", [this] { save_all(); }, false, n > 0);
        help(g, x, y, L"每个图层或文件夹是一帧，最下面的是第一帧");
    }
};
Flip& flip() { static Flip w; return w; }
}  // namespace
win::Window& extras::flipbook() { return flip(); }
void extras::before_unload() { flip().drop_sheet(); }
