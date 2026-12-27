#include "board.h"
#include "bridge.h"
#include "core/lut.h"
#include "core/palette.h"
#include "extras.h"
#include "form.h"
#include "library.h"
#include "store.h"

namespace {
using namespace tools;
namespace G = Gdiplus;
constexpr int MOST = 32;

class Palette : public win::Window {
public:
    Palette() : Window(L"Sai2PluginPalette", L"色卡", ToolSettings::PALETTE, 490, 460, 480, 300) {}
private:
    std::vector<palette::Swatch> now;
    win::Picture source;
    std::vector<palette::Kept> kept;
    std::wstring from = L"", said;
    int want = 8, over = -1;
    bool loaded = false;
    std::vector<RECT> cells;

    std::wstring file() { return store::folder() + L"\\palettes.txt"; }
    void opened() override { if (!loaded) { loaded = true; std::string t; if (store::read_file(file(), &t)) kept = palette::read(t); } }
    void keep() { if (!store::write_file(file(), palette::text(kept))) form::say(self, L"色卡", L"没有保存成功，可能磁盘满了。", MB_ICONERROR); }
    void work_out() { if (!source.px.empty()) now = palette::extract(source.px.data(), source.px.size(), want); }
    void from_canvas() {
        win::Picture p;
        std::wstring name;
        if (!win::canvas(700, &p, &name)) { said = L"没有打开画布，或 SAI2 正忙。"; return; }
        source = std::move(p); from = name.empty() ? L"来自画布" : L"来自画布：" + name; said.clear(); work_out();
    }
    void from_file(const std::wstring& path) {
        win::Picture p;
        if (!win::load(path, 700, &p)) { said = L"这张图片打不开。"; return; }
        source = std::move(p); from = L"来自图片：" + path.substr(path.rfind(L'\\') + 1); said.clear(); work_out();
    }
    void files(const std::vector<std::wstring>& f) override { if (!f.empty()) from_file(f[0]); again(); }
    void pick(int i) { host.set_color(now[size_t(i)].rgb); said = L"前景色换成 " + theme::to_hex(now[size_t(i)].rgb); }
    void copy(const std::wstring& s) {
        if (!OpenClipboard(self)) return;
        EmptyClipboard();
        if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * 2)) { memcpy(GlobalLock(h), s.c_str(), (s.size() + 1) * 2); GlobalUnlock(h); if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h); }
        CloseClipboard();
    }
    void to_gradient() {
        filters::Gradient g;
        g.name = L"色卡";
        for (size_t i = 0; i < now.size(); ++i) g.stops.push_back({float(i) / float(std::max<size_t>(1, now.size() - 1)), {float(now[i].rgb >> 16 & 255) / 255, float(now[i].rgb >> 8 & 255) / 255, float(now[i].rgb & 255) / 255}, 0.5f});
        library::use(g);
    }
    void export_picture() {
        std::wstring path = L"色卡.png";
        if (!form::file(self, true, L"把色卡存成图片", L"PNG 图片 (*.png)\0*.png\0\0", L"png", &path)) return;
        const int n = int(now.size()), w = 160, h = 200;
        Buffer b;
        if (!b.size(n * w, h)) return;
        {
            G::Graphics g(b.dc);
            g.SetTextRenderingHint(G::TextRenderingHintAntiAlias);
            g.Clear(G::Color(255, 255, 255));
            for (int i = 0; i < n; ++i) { G::SolidBrush s(argb(now[size_t(i)].rgb)); g.FillRectangle(&s, i * w, 0, w, 156); text(g, theme::to_hex(now[size_t(i)].rgb), {i * w, 156, i * w + w, h}, 20, 0x333333); }
        }
        said = win::save_png(path, b.px, b.w, b.h, false) ? L"存好了。" : L"没有保存成功。";
    }
    void mine(POINT p) {
        constexpr int SAVE = 1, REMOVE = 2, FIRST = 100;
        const auto listed = [&] {
            board::Part all{board::Part::LIST};
            for (size_t i = 0; i < kept.size(); ++i) all.items.push_back({FIRST + int(i), icon::NONE, theme::wide(kept[i].name), false, true, L"", kept[i].rgb});
            return all;
        };
        const auto at = [&](int c) { return size_t(c - FIRST); };
        const int c = board::pick_at(self, p, {{board::Part::LIST, L"", {{SAVE, icon::SAVE, L"保存这套", false, !now.empty()}, {REMOVE, icon::TRASH, L"删除", false, !kept.empty()}}}, listed()});
        if (c == SAVE) {
            std::vector<form::Field> f{{L"名字", L"色卡 " + std::to_wstring(kept.size() + 1)}};
            if (!form::ask(self, L"保存色卡", &f)) return;
            palette::Kept k{theme::utf8(f[0].value.substr(0, 60)), {}};
            for (auto& s : now) k.rgb.push_back(s.rgb);
            kept.push_back(k);
            keep();
        } else if (c == REMOVE) {
            const int gone = board::pick_at(self, p, {listed()});
            if (!gone || form::say(self, L"色卡", L"删掉「" + theme::wide(kept[at(gone)].name) + L"」？", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
            kept.erase(kept.begin() + ptrdiff_t(at(gone)));
            keep();
        } else if (c) {
            const palette::Kept& k = kept[at(c)];
            now.clear();
            source = {};
            for (uint32_t v : k.rgb) now.push_back({v, 1.0f / float(k.rgb.size())});
            from = theme::wide(k.name);
            said.clear();
        }
        again();
    }
    void change(int i, POINT p) {
        const int c = board::pick_at(self, p, {{board::Part::LIST, L"", {{1, icon::PICKER, L"设为前景色"}, {2, icon::COPY, L"复制色值"}, {3, icon::RECOLOR, L"换成前景色"}, {4, icon::TRASH, L"去掉"}}}});
        if (c == 1) pick(i);
        if (c == 2) copy(theme::to_hex(now[size_t(i)].rgb));
        if (c == 3) now[size_t(i)].rgb = host.color();
        if (c == 4) now.erase(now.begin() + i);
        again();
    }
    int cell_at(POINT p) { for (size_t i = 0; i < cells.size(); ++i) if (PtInRect(&cells[i], p)) return int(i); return -1; }
    void press(POINT p, Press how) override {
        const int i = cell_at(p);
        if (i < 0 || i >= int(now.size())) return;
        if (how == LEFT || how == DOUBLE) { pick(i); again(); }
        if (how == RIGHT) change(i, p);
    }
    void hover(POINT p) override { const int i = cell_at(p); if (i != over) { over = i; again(); } }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10);
        int y = m, x = m;
        x = named(g, x, y, icon::PICKER, L"从画布", [this] { from_canvas(); });
        x = named(g, x, y, icon::IMAGE, L"从图片", [this] { std::wstring p; if (form::file(self, false, L"选一张图片", win::PICTURES, L"png", &p)) from_file(p); });
        x = named(g, x, y, icon::PASTE, L"粘贴", [this] { win::Picture p; if (win::paste(self, 700, &p)) { source = std::move(p); from = L"来自剪贴板"; said.clear(); work_out(); } else said = L"剪贴板里没有图片。"; });
        x += px(8);
        x = row(g, x, y, icon::MINUS, L"少取几个", [this] { want = max(2, want - 1); work_out(); }, false, !source.px.empty() && want > 2);
        text(g, std::to_wstring(source.px.empty() ? int(now.size()) : want), {x - px(4), y, x + px(26), y + px(26)}, px(13), ink());
        x += px(28);
        x = row(g, x, y, icon::PLUS, L"多取几个", [this] { want = min(MOST, want + 1); work_out(); }, false, !source.px.empty() && want < MOST);
        x = named(g, x + px(8), y, icon::INK, L"加前景色", [this] { if (now.size() < MOST) now.push_back({host.color(), 0}); });
        y += px(34);
        const RECT area = {m, y, b.w - m, b.h - px(72)};
        cells.clear();
        if (now.empty()) {
            text(g, L"把图片拖进来", area, px(13), soft());
        }
        // As many columns as keep the cells near a good shape.
        const int n = int(now.size()), wide = area.right - area.left, high = area.bottom - area.top;
        int cols = 1;
        double best = 1e9;
        for (int c = 1; n && c <= n; ++c) { const double cw = double(wide) / c, ch = double(high) / ((n + c - 1) / c), off = fabs(log(cw / ch / 1.35)) + (cw < px(62) ? 3 : 0) + (ch < px(34) ? 3 : 0); if (off < best) { best = off; cols = c; } }
        const int rows = n ? (n + cols - 1) / cols : 1;
        for (int i = 0; i < n; ++i) {
            const RECT r = {area.left + wide * (i % cols) / cols, area.top + high * (i / cols) / rows, area.left + wide * (i % cols + 1) / cols - px(4), area.top + high * (i / cols + 1) / rows - px(4)};
            cells.push_back(r);
            const uint32_t c = now[size_t(i)].rgb;
            G::SolidBrush s(argb(c));
            g.FillRectangle(&s, INT(r.left), INT(r.top), INT(r.right - r.left), INT(r.bottom - r.top));
            const uint32_t on = palette::lightness(c) > 0.62 ? 0x202020 : 0xf4f4f4;
            text(g, theme::to_hex(c), {r.left, r.bottom - px(22), r.right, r.bottom - px(2)}, px(12), on);
            if (now[size_t(i)].part > 0 && !source.px.empty() && r.bottom - r.top > px(46)) text(g, std::to_wstring(max(1, int(now[size_t(i)].part * 100 + 0.5f))) + L"%", {r.left, r.top + px(2), r.right, r.top + px(20)}, px(11), on);
            if (i == over) { G::Pen p(argb(on), G::REAL(px(2))); g.DrawRectangle(&p, INT(r.left + px(1)), INT(r.top + px(1)), INT(r.right - r.left - px(2)), INT(r.bottom - r.top - px(2))); }
        }
        y = b.h - px(66);
        text(g, said.empty() ? from : said, {m, y, b.w - m, y + px(22)}, px(12), soft(), 0);
        y += px(28); x = m;
        const int at = x;
        x = named(g, x, y, icon::CARDS, L"我的色卡", [this, at, y] { mine({at, y}); });
        x = named(g, x, y, icon::BLEND, L"渐变映射", [this] { to_gradient(); }, false, now.size() > 1);
        x = named(g, x, y, icon::EXPORT, L"导出图片", [this] { export_picture(); }, false, !now.empty());
        help(g, x, y, L"点色块换前景色，右键有更多");
    }
};
}  // namespace
win::Window& extras::palette() { static Palette w; return w; }
