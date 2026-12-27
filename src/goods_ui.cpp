#include <math.h>
#include <algorithm>
#include <memory>
#include "bridge.h"
#include "cels.h"
#include "core/gif.h"
#include "extras.h"
#include "form.h"
#include "movie.h"
#include "shelf.h"
#include "store.h"

namespace {
using namespace tools;
using std::max; using std::min;
namespace G = Gdiplus;
constexpr UINT_PTR MOVE = 1;
constexpr int LONGEST = 2400, SIDE = 240;
constexpr float SWING = 0.44f, ROUND = 6.2831853f;
const wchar_t FOIL_NAME[] = L"烫金";

struct Sort {
    int kind;
    const wchar_t *name, *size[goods::SIZES], *pose[3];
    int crops;
    bool faces;
    float turn;
};
const Sort SORTS[] = {
    {goods::FOLD, L"立体卡", {L"中", L"小", L"大"}, {L"跨页", L"单页", L"封面"}, 0, true, 0.8f},
    {goods::BADGE, L"吧唧", {L"75", L"58", L"44", L"32"}, {L"单个", L"三个"}, 2, true, 1},
    {goods::BOOK, L"精装书", {L"A5", L"B5", L"A4", L"方形"}, {L"立着", L"躺着", L"翻开"}, 3, true, 1},
    {goods::SOFT_BOOK, L"平装本", {L"A5", L"B5", L"A4"}, {L"立着", L"躺着", L"翻开"}, 3, true, 1},
    {goods::ENVELOPE, L"信封", {L"C6", L"C5", L"长信封"}, {L"正面", L"装卡片"}, 2, true, 1},
    {goods::STAND, L"立牌", {L"10 cm", L"15 cm", L"6 cm"}, {L"立着"}, 0, true, 1},
    {goods::CHARM, L"钥匙扣", {L"6 cm", L"8 cm", L"5 cm"}, {L"挂着", L"躺着"}, 0, true, 1},
    {goods::TICKET, L"镭射票", {L"大", L"小"}, {L"单张", L"一叠"}, 2, true, 1},
    {goods::BOARD, L"色纸", {L"标准", L"迷你"}, {L"立着"}, 2, true, 1},
    {goods::POSTCARD, L"明信片", {L"标准", L"大"}, {L"单张", L"一叠"}, 2, true, 1},
    {goods::INSTANT, L"拍立得", {L"窄", L"方"}, {L"单张", L"三张"}, 2, true, 1},
    {goods::SCROLL, L"挂画", {L"B2", L"A3"}, {L"挂着"}, 2, false, 0.6f},
    {goods::MUG, L"马克杯", {L"标准"}, {L"立着"}, 2, false, 1.4f},
    {goods::CUSHION, L"抱枕", {L"45 cm"}, {L"立着"}, 2, false, 1},
    {goods::PHONE, L"手机壳", {L"标准"}, {L"立着", L"躺着"}, 2, true, 1},
};
enum { CARD = 0, BADGE_AT = 1, TICKET_AT = 7, MUG_AT = 12, PHONE_AT = 14 };
constexpr int COUNT = int(sizeof SORTS / sizeof *SORTS);
const wchar_t* const CROPS[] = {L"铺满", L"完整", L"包书脊"};
const wchar_t* const FACES[] = {L"哑光", L"亮膜", L"镭射", L"细闪"};
const wchar_t* const WHERE[] = {L"不烫", L"细框", L"线条", L"同色", L"图层"};
const wchar_t* const FOILS[] = {L"画的颜色", L"金", L"银", L"玫瑰金", L"镭射箔"};
constexpr uint32_t FOIL_COLORS[] = {0, 0xe0a030, 0xc9ccd2, 0xd99a86, 0xb7a6e8};
constexpr uint32_t BODIES[] = {0xf4f1ea, 0xffffff, 0xd8c9ae, 0x26392f, 0xecd6cf, 0x9aaba0};
const wchar_t* const BODY_NAMES[] = {L"米白纸", L"白纸", L"牛皮纸", L"墨绿纸", L"粉纸", L"灰绿纸"};
const wchar_t* const BACK_NAMES[] = {L"墨色背景", L"黑背景", L"沙色背景", L"灰绿背景", L"粉背景", L"白背景"};
constexpr uint32_t BACKS[] = {0x2b322f, 0x1c1c1e, 0xd6cdbd, 0xb4bfb5, 0xe0c8bf, 0xffffff};

class Goods : public win::Window {
public:
    Goods() : Window(L"Sai2PluginGoods", L"周边", ToolSettings::MOCK, 1046, 700, 916, 620) {}
#ifdef PLUGIN_DEV
    std::wstring test_write(const std::wstring& path, int w, int h, bool clear, bool round) { write(path, w, h, clear, round); return said; }
#endif
private:
    struct Set { int size = 0, pose = 0, crop = goods::FILL, finish = shelf::MATTE; float yaw = 0, pitch = 0, zoom = 1, x = 0, y = 0, big = 1; bool turned = false, chosen = false; };
    enum Source { NOTHING, LINE, LINES, COLOR, LAYER, NAMED };
    shelf::Shelf shelf;
    win::Picture art;
    std::vector<uint8_t> mask;
    goods::Thing thing;
    Set set[COUNT];
    int now = 0, foil = shelf::GOLD, source = NAMED, hold = 0;
    uint32_t body = BODIES[0], back_ = BACKS[0], tone = 0xe9e4de, metal = 0xe0a030, foil_color = 0, foil_layer = 0;
    float lamp = 0;
    bool moving = false;
    double start = 0;
    POINT last{};
    std::wstring said;
    std::vector<uint32_t> shown, small_;
    int sw = 0, sh = 0, thumb = 0;
    bool stale = true;
    RECT area{};

    static double clock() { static LARGE_INTEGER f; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER t; QueryPerformanceCounter(&t); return double(t.QuadPart) / double(f.QuadPart); }
    const Sort& sort() const { return SORTS[now]; }
    Set& mine() { return set[now]; }

    void opened() override {
        set[TICKET_AT].finish = shelf::RAINBOW;
        set[PHONE_AT].finish = shelf::GLOSS;
        set[MUG_AT].crop = goods::WHOLE;
        set[BADGE_AT].finish = shelf::GLOSS;
        if (!shelf.open()) said = L"显卡用不了，画不出来。";
        fetch();
    }
    void closed() override { shelf.close(); art = {}; mask.clear(); shown.clear(); small_.clear(); thing = {}; moving = false; sw = 0; }

    void fetch() {
        win::Picture q;
        if (!win::canvas(LONGEST, &q)) { said = art.px.empty() ? L"先在 SAI2 里打开一张画布，或者把图片拖进来" : L"没有打开画布，或者 SAI2 正在忙。"; again(); return; }
        said.clear();
        art = std::move(q);
        gild();
        ready();
    }
    void files(const std::vector<std::wstring>& f) override {
        win::Picture q;
        if (f.empty() || !win::load(f[0], LONGEST, &q)) { said = L"这张图片打不开。"; again(); return; }
        said.clear();
        art = std::move(q); mask.clear();
        if (source == LAYER || source == NAMED) source = NOTHING;
        gild();
        ready();
    }
    void open_file() { std::wstring path; if (form::file(self, false, L"打开图片", win::PICTURES, L"png", &path)) files({path}); }

    void take(const std::vector<uint32_t>& ids) {
        for (uint32_t id : ids) {
            auto p = std::make_shared<win::Picture>();
            auto ok = std::make_shared<bool>(false);
            if (!bridge::run([=] { *ok = cels::alone(id, LONGEST, p.get()); }, 20000) || !*ok || p->w < 1 || p->h < 1) continue;
            mask.resize(art.px.size());
            for (int y = 0; y < art.h; ++y) for (int x = 0; x < art.w; ++x) { uint8_t& m = mask[size_t(y) * size_t(art.w) + size_t(x)]; m = max(m, uint8_t(p->px[size_t(y * p->h / art.h) * size_t(p->w) + size_t(x * p->w / art.w)] >> 24)); }
        }
        if (std::all_of(mask.begin(), mask.end(), [](uint8_t m) { return m < 8; })) mask.clear();
    }
    void gild() {
        mask.clear();
        if (art.px.empty() || source == NOTHING || source == LINE) return;
        if (source == LINES) { mask = goods::lines(art.px.data(), art.w, art.h); return; }
        if (source == COLOR) {
            mask = goods::like(art.px.data(), art.w, art.h, foil_color);
            const bool any = std::any_of(mask.begin(), mask.end(), [](uint8_t m) { return m > 100; });
            if (!any) mask.clear();
            return;
        }
        if (source == LAYER) { take({foil_layer}); return; }
        auto ids = std::make_shared<std::vector<uint32_t>>();
        if (bridge::run([=] { *ids = cels::named(FOIL_NAME); }, 20000)) take(*ids);
    }
    void gild_with(int from) {
        source = from;
        said.clear();
        if (from == LAYER) {
            source = NAMED;
            gild();
            if (!mask.empty()) { ready(); return; }
            source = LAYER;
            auto s = std::make_shared<cels::Sheet>();
            if (!bridge::run([=] { cels::look(0, s.get()); }, 20000) || !s->open || !s->chosen) { said = L"没有读到图层，再试一次。"; return; }
            foil_layer = s->chosen;
        }
        if (from == COLOR) foil_color = host.color();
        gild();
        if (mask.empty() && from >= COLOR) said = from == COLOR ? L"画里没有前景色这种颜色。" : L"这个图层是空的。";
        ready();
    }
    void ready() {
        double sum[4] = {};
        for (size_t i = 0; i < art.px.size(); i += 97) { const uint32_t p = art.px[i]; const double a = double(p >> 24) / 255; sum[3] += a; for (int k = 0; k < 3; ++k) sum[k] += a * double(p >> (16 - 8 * k) & 255); }
        if (sum[3] > 1) { tone = 0; for (int k = 0; k < 3; ++k) tone = tone << 8 | uint32_t(sum[k] / sum[3] * 0.38 + 235 * 0.62); }
        double gold[4] = {};
        for (size_t i = 0; i < mask.size(); i += 31) if (mask[i] > 100) { const uint32_t p = art.px[i]; ++gold[3]; for (int k = 0; k < 3; ++k) gold[k] += double(p >> (16 - 8 * k) & 255); }
        if (gold[3] > 0) { metal = 0; for (int k = 0; k < 3; ++k) metal = metal << 8 | uint32_t(gold[k] / gold[3]); }
        if (!set[CARD].chosen) set[CARD].pose = art.w * 10 > art.h * 11 ? 0 : 1;
        if (shelf.is_open()) shelf.print(art.px.data(), art.w, art.h, mask.empty() ? nullptr : mask.data());
        thumb = 0;
        choose(now);
    }
    goods::Order order(int i) const { goods::Order o; o.kind = SORTS[i].kind; o.size = set[i].size; o.pose = set[i].pose; o.crop = set[i].crop; return o; }
    void choose(int i) {
        now = i;
        if (art.px.empty()) return;
        thing = goods::make(order(i), art.px.data(), art.w, art.h);
        if (!mine().turned) { mine().yaw = thing.yaw; mine().pitch = thing.pitch; }
        if (shelf.is_open()) shelf.put(thing);
        stale = true;
        again();
    }
    void rebuilt() { mine().turned = false; thumb = 0; choose(now); }

    shelf::View view(int i, const goods::Thing& t, int w, int h) const {
        const Set& s = set[i];
        shelf::View v;
        v.zoom = s.zoom; v.x = s.x; v.y = s.y; v.art_x = s.x; v.art_y = s.y;
        v.x = v.y = 0;
        v.art_zoom = SORTS[i].crops ? s.big : 1;
        if (!SORTS[i].crops) v.art_x = v.art_y = 0;
        v.lamp = lamp; v.body = body; v.back = back_; v.finish = s.finish; v.foil = foil; v.line = source == LINE;
        v = shelf.framed(v, t.yaw, t.pitch, w, h);
        v.yaw = s.turned ? s.yaw : t.yaw; v.pitch = s.turned ? s.pitch : t.pitch;
        return v;
    }
    void small_ones(int size) {
        if (!shelf.is_open() || art.px.empty()) return;
        thumb = size;
        small_.assign(size_t(size) * size_t(size) * COUNT, 0);
        std::vector<uint32_t> one;
        for (int i = 0; i < COUNT; ++i) {
            const goods::Thing t = goods::make(order(i), art.px.data(), art.w, art.h);
            shelf.put(t);
            shelf::View v = view(i, t, size, size);
            v.yaw = t.yaw; v.pitch = t.pitch; v.zoom /= max(0.1f, set[i].zoom);
            if (shelf.draw(v, size, size, &one)) memcpy(&small_[size_t(i) * one.size()], one.data(), one.size() * 4);
        }
        shelf.put(thing);
        stale = true;
    }
    float sway(double t) const { return sinf(float(t) * ROUND) * SWING * sort().turn; }
    void render() {
        const int w = area.right - area.left, h = area.bottom - area.top;
        if (w < 8 || h < 8 || !shelf.is_open() || art.px.empty()) return;
        shelf::View v = view(now, thing, w, h);
        if (moving) v.yaw += sway((clock() - start) / 4.5);
        if (!shelf.draw(v, w, h, &shown)) { shelf.close(); if (shelf.open()) { shelf.print(art.px.data(), art.w, art.h, mask.empty() ? nullptr : mask.data()); shelf.put(thing); if (!shelf.draw(v, w, h, &shown)) return; } else return; }
        sw = w; sh = h; stale = false;
    }

    void press(POINT at, Press b) override { last = at; hold = PtInRect(&area, at) ? b == LEFT ? GetKeyState(VK_SHIFT) < 0 ? 2 : 1 : 0 : 0; }
    void drag(POINT at) override {
        const float dx = float(at.x - last.x), dy = float(at.y - last.y), wide = float(max(1L, min(area.right - area.left, area.bottom - area.top)));
        last = at;
        if (!hold) return;
        Set& s = mine();
        if (hold == 2) { if (sort().crops) { s.x = max(-1.5f, min(1.5f, s.x + dx / wide * 1.4f)); s.y = max(-1.5f, min(1.5f, s.y + dy / wide * 1.4f)); } }
        else if (GetKeyState(VK_CONTROL) < 0) lamp += dx * 0.01f;
        else {
            if (!s.turned) { s.yaw = thing.yaw; s.pitch = thing.pitch; s.turned = true; }
            s.yaw += dx * 0.009f; s.pitch = max(thing.hung ? -0.7f : -0.12f, min(thing.hung ? 0.9f : 1.5f, s.pitch + dy * 0.008f));
            if (thing.hung) s.yaw = max(-1.1f, min(1.1f, s.yaw));
        }
        stale = true;
        again();
    }
    void lift(POINT) override { if (hold == 2) { thumb = 0; again(); } hold = 0; }
    void wheel(POINT, int n) override {
        if (GetKeyState(VK_SHIFT) < 0) { if (sort().crops) { mine().big = max(0.2f, min(5.0f, mine().big * powf(1.08f, float(n)))); thumb = 0; } }
        else mine().zoom = max(0.4f, min(5.0f, mine().zoom * powf(1.1f, float(n))));
        stale = true;
        again();
    }
    void tick(UINT_PTR) override { if (moving) { stale = true; again(); } }
    void play() { moving = !moving; if (moving) { start = clock(); SetTimer(self, MOVE, 25, nullptr); } else KillTimer(self, MOVE); stale = true; }

    static void shape(const std::wstring& s, int big, int* w, int* h) { *w = s[0] == L'横' ? big * 4 / 3 : big; *h = s[0] == L'竖' ? big * 4 / 3 : big; }
    void save_picture() {
        std::vector<form::Field> f{{L"形状", L"竖 3:4"}, {L"大小", L"2 倍"}, {L"背景", L"带背景"}};
        f[0].choice = {L"竖 3:4", L"方 1:1", L"横 4:3"};
        f[1].choice = {L"1 倍", L"2 倍"};
        f[2].choice = {L"带背景", L"透明"};
        if (!form::ask(self, L"导出图片", &f)) return;
        std::wstring path = std::wstring(sort().name) + L".png";
        if (!form::file(self, true, L"导出图片", L"PNG 图片 (*.png)\0*.png\0\0", L"png", &path)) return;
        int w, h;
        shape(f[0].value, f[1].value[0] == L'2' ? 2160 : 1080, &w, &h);
        write(path, w, h, f[2].value == L"透明", false);
    }
    void save_film() {
        std::vector<form::Field> f{{L"格式", L"GIF"}, {L"动作", L"摆动"}, {L"形状", L"竖 3:4"}};
        f[0].choice = {L"GIF", L"MP4"};
        f[1].choice = {L"摆动"};
        if (!thing.hung) f[1].choice.push_back(L"转一圈");
        f[2].choice = {L"竖 3:4", L"方 1:1", L"横 4:3"};
        if (!form::ask(self, L"导出动图", &f)) return;
        const bool film = f[0].value == L"MP4";
        std::wstring path = std::wstring(sort().name) + (film ? L".mp4" : L".gif");
        if (!form::file(self, true, L"导出动图", film ? L"MP4 视频 (*.mp4)\0*.mp4\0\0" : L"GIF 动画 (*.gif)\0*.gif\0\0", film ? L"mp4" : L"gif", &path)) return;
        int w, h;
        shape(f[2].value, film ? 1080 : 540, &w, &h);
        write(path, w, h, false, f[1].value != L"摆动");
    }
    void write(const std::wstring& path, int w, int h, bool clear, bool round) {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        if (!shelf.is_open() || art.px.empty()) { said = L"还没有画面。"; return; }
        shelf::View v = view(now, thing, w, h);
        const std::wstring kind = path.size() > 3 ? path.substr(path.size() - 3) : L"";
        std::vector<uint32_t> px;
        bool good = false;
        if (kind == L"png") { v.clear = clear; good = shelf.draw(v, w, h, &px) && win::save_png(path, px.data(), w, h, clear); }
        else {
            const bool film = kind == L"mp4";
            const int count = film ? 150 : 48;
            const float yaw = v.yaw;
            if (round) v.zoom *= 0.92f;
            const auto at = [&](int i) { const double t = double(i) / count; v.yaw = round ? yaw + float(t) * ROUND : yaw + sway(t); return shelf.draw(v, w, h, &px); };
            if (film) { movie::Strip s; s.w = w; s.h = h; s.fps = 30; s.count = count; s.frame = [&](int i) { at(i); return px.data(); }; const wchar_t* wrong = movie::write(path, s); if (wrong) { said = wrong; stale = true; again(); return; } good = true; }
            else {
                std::vector<std::vector<uint32_t>> all;
                std::vector<gif::Frame> frames;
                for (int i = 0; i < count; ++i) { if (!at(i)) break; for (uint32_t& p : px) p |= 0xff000000u; all.push_back(px); }
                for (const auto& a : all) frames.push_back({a.data(), 7});
                good = int(all.size()) == count && store::write_file(path, gif::make(w, h, frames));
            }
        }
        said = good ? L"存好了，" + std::to_wstring(w) + L" × " + std::to_wstring(h) + L"。" : L"没有保存成功。";
        stale = true;
        again();
    }

    void swatch(G::Graphics& g, int* x, int y, uint32_t color, const wchar_t* name, std::function<void()> go, bool on, int style = 0) {
        const int s = px(26);
        const RECT r{*x, y, *x + s, y + s};
        button(g, r, icon::NONE, name, std::move(go), on);
        const G::RectF in(G::REAL(r.left + px(5)), G::REAL(r.top + px(5)), G::REAL(s - px(10)), G::REAL(s - px(10)));
        const auto full = [](uint32_t c) { return G::Color(255, BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); };
        if (style == 1) { G::LinearGradientBrush b(in, full(mix(color, 0xffffff, 0.65)), full(mix(color, 0, 0.25)), 60.0f); g.FillEllipse(&b, in); }
        else if (style == 2) { G::LinearGradientBrush b(in, full(0xf2a7c8), full(0x8fd8e8), 30.0f); G::Color c[] = {full(0xf2a7c8), full(0xf3e7a0), full(0xa5e8b8), full(0x9fb4f4)}; const G::REAL at[] = {0, 0.33f, 0.66f, 1}; b.SetInterpolationColors(c, at, 4); g.FillEllipse(&b, in); }
        else { G::SolidBrush b(full(color)); g.FillEllipse(&b, in); }
        G::Pen line(full(mix(back(), ink(), 0.35)), 1);
        g.DrawEllipse(&line, in);
        *x += s + px(3);
    }
    void head(G::Graphics& g, int x, int* y, const wchar_t* name) { text(g, name, {x, *y, x + px(SIDE), *y + px(18)}, px(12), soft(), 0); *y += px(20); }
    void words(G::Graphics& g, int x0, int* y, const wchar_t* const* names, int count, int on, const std::function<void(int)>& go) {
        int x = x0;
        for (int i = 0; i < count; ++i) {
            int units = 18;
            for (const wchar_t* c = names[i]; *c; ++c) units += *c < 0x2e80 ? 7 : 13;
            if (x > x0 && x + px(units) > x0 + px(SIDE)) { x = x0; *y += px(30); }
            x = row(g, x, *y, names[i], [go, i] { go(i); }, on == i) - px(2);
        }
        *y += px(34);
    }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10), cell_w = px(76), foot = b.h - px(38), top = m;
        const int cell_h = min(px(92), max(px(56), (foot + px(30) - top) / 8)), pic = min(cell_w - px(8), cell_h - px(20));
        if (!art.px.empty() && thumb != pic * 2 && !hold) small_ones(pic * 2);
        for (int i = 0; i < COUNT; ++i) {
            const int x = m + (i % 2) * cell_w, y = top + (i / 2) * cell_h;
            const RECT r{x, y, x + cell_w - px(4), y + cell_h - px(4)};
            button(g, r, L"", [this, i] { choose(i); }, now == i);
            const RECT p{x + (cell_w - px(4) - pic) / 2, y + px(2), x + (cell_w - px(4) - pic) / 2 + pic, y + px(2) + pic};
            if (thumb && small_.size() == size_t(thumb) * size_t(thumb) * COUNT) {
                G::Bitmap t(thumb, thumb, thumb * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(&small_[size_t(i) * size_t(thumb) * size_t(thumb)]));
                g.SetInterpolationMode(G::InterpolationModeHighQualityBilinear);
                g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
                g.DrawImage(&t, INT(p.left), INT(p.top), INT(pic), INT(pic));
            }
            text(g, SORTS[i].name, {x, p.bottom, x + cell_w - px(4), r.bottom}, px(12), ink());
        }
        const int side = b.w - m - px(SIDE);
        area = {m + 2 * cell_w + px(6), top, side - px(14), foot - px(28)};
        if (!art.px.empty() && (stale || sw != area.right - area.left || sh != area.bottom - area.top)) render();
        if (sw && !art.px.empty()) {
            G::Bitmap p(sw, sh, sw * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(shown.data()));
            g.SetInterpolationMode(G::InterpolationModeNearestNeighbor);
            g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
            g.DrawImage(&p, INT(area.left), INT(area.top), INT(area.right - area.left), INT(area.bottom - area.top));
        }
        if (art.px.empty()) text(g, said, area, px(13), soft());
        else text(g, said, {area.left, area.bottom + px(4), area.right, area.bottom + px(26)}, px(12), soft(), 0);

        const Sort& s = sort();
        int y = top, sizes = 0, poses = goods::poses(s.kind);
        while (sizes < goods::SIZES && s.size[sizes]) ++sizes;
        if (sizes > 1) { head(g, side, &y, s.kind == goods::BADGE ? L"直径 mm" : L"尺寸"); words(g, side, &y, s.size, sizes, mine().size, [this](int i) { mine().size = i; rebuilt(); }); }
        if (poses > 1) { head(g, side, &y, L"摆法"); words(g, side, &y, s.pose, poses, mine().pose, [this](int i) { mine().pose = i; mine().chosen = true; rebuilt(); }); }
        if (s.crops) { head(g, side, &y, L"画面"); words(g, side, &y, CROPS, s.crops == 3 && mine().pose == 2 ? 2 : s.crops, mine().crop, [this](int i) { mine().crop = i; mine().x = mine().y = 0; mine().big = 1; thumb = 0; choose(now); }); }
        if (s.faces) { head(g, side, &y, L"表面"); words(g, side, &y, FACES, 4, mine().finish, [this](int i) { mine().finish = i; thumb = 0; stale = true; }); }
        head(g, side, &y, FOIL_NAME);
        const bool cut = s.kind == goods::STAND || s.kind == goods::CHARM;
        const int from = source == LAYER || source == NAMED ? mask.empty() ? NOTHING : LAYER : source;
        words(g, side, &y, WHERE, 5, from, [this, cut](int i) { if (i == LINE && cut) said = L"透明的边上烫不了细框。"; else gild_with(i); });
        y -= px(4);
        int x = side;
        if (from != NOTHING) {
            for (int i = 0; i < 5; ++i) if (i != shelf::OWN || from != LINE) swatch(g, &x, y, i ? FOIL_COLORS[i] : metal, FOILS[i], [this, i] { foil = i; thumb = 0; stale = true; }, foil == i || (from == LINE && foil == shelf::OWN && i == shelf::GOLD), i == 4 ? 2 : 1);
            y += px(34);
        }
        head(g, side, &y, L"纸色");
        x = side;
        for (int i = 0; i < 6; ++i) { const uint32_t c = BODIES[i]; swatch(g, &x, y, c, BODY_NAMES[i], [this, c] { body = c; thumb = 0; stale = true; }, body == c); }
        { const uint32_t c = host.color(); swatch(g, &x, y, c, L"前景色", [this, c] { body = c; thumb = 0; stale = true; }, false); }
        y += px(34);
        head(g, side, &y, L"背景");
        x = side;
        for (int i = 0; i < 6; ++i) { const uint32_t c = BACKS[i]; swatch(g, &x, y, c, BACK_NAMES[i], [this, c] { back_ = c; thumb = 0; stale = true; }, back_ == c); }
        swatch(g, &x, y, tone, L"跟画的颜色", [this] { back_ = tone; thumb = 0; stale = true; }, back_ == tone);

        x = area.left;
        const bool can = !art.px.empty() && shelf.is_open();
        x = named(g, x, foot, icon::REFRESH, L"重读画布", [this] { fetch(); });
        x = named(g, x, foot, icon::OPEN, L"打开图片", [this] { open_file(); });
        x = named(g, x, foot, moving ? icon::PAUSE : icon::PLAY, L"摆动", [this] { play(); }, moving, can);
        x = named(g, x, foot, icon::LAMP, L"换光", [this] { lamp += 0.7f; thumb = 0; stale = true; }, false, can);
        x = named(g, x, foot, icon::RESET, L"还原", [this] { Set& q = mine(); q.turned = false; q.zoom = 1; q.x = q.y = 0; q.big = 1; lamp = 0; thumb = 0; choose(now); }, false, can);
        x = help(g, x, foot, L"拖动：转　Ctrl 拖动：光\n滚轮：大小\nShift 拖动、滚轮：移动和缩放画面");
        const int w = px(94);
        labeled(g, {b.w - m - w, foot, b.w - m, foot + px(26)}, icon::FILM, L"导出动图", [this] { save_film(); }, false, can);
        labeled(g, {b.w - m - 2 * w - px(6), foot, b.w - m - w - px(6), foot + px(26)}, icon::EXPORT, L"导出图片", [this] { save_picture(); }, false, can);
    }
};
Goods& own() { static Goods w; return w; }
}  // namespace
win::Window& extras::goods() { return own(); }
#ifdef PLUGIN_DEV
std::wstring extras::goods_write(const std::wstring& path, int w, int h, bool clear, bool round) { return own().test_write(path, w, h, clear, round); }
#endif
