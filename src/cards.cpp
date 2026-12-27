#include <math.h>
#include "extras.h"
#include "form.h"

// The finished picture in a ready-made setting: a strip of film, a record, a player, a ticket, a receipt.
namespace {
using namespace tools;
namespace G = Gdiplus;
enum { FILM, RECORD, PLAYER, TICKET, RECEIPT, RING, KINDS };
const wchar_t* const NAMES[] = {L"胶片", L"唱片", L"播放器", L"车票", L"小票", L"环形"};
const wchar_t FONT[] = L"Microsoft YaHei UI";
struct Words { std::wstring title, by, date, note; };

struct Pen_ {           // everything in units of one card, whatever the size it is drawn at
    G::Graphics& g;
    void box(double x, double y, double w, double h, G::Color c, double r = 0) {
        G::SolidBrush b(c);
        if (r <= 0) { g.FillRectangle(&b, G::RectF(G::REAL(x), G::REAL(y), G::REAL(w), G::REAL(h))); return; }
        G::GraphicsPath p;
        round(p, x, y, w, h, r);
        g.FillPath(&b, &p);
    }
    static void round(G::GraphicsPath& p, double x, double y, double w, double h, double r) {
        const G::REAL a = G::REAL(x), b = G::REAL(y), d = G::REAL(2 * r), c = G::REAL(x + w) - d, e = G::REAL(y + h) - d;
        p.AddArc(a, b, d, d, 180, 90); p.AddArc(c, b, d, d, 270, 90); p.AddArc(c, e, d, d, 0, 90); p.AddArc(a, e, d, d, 90, 90);
        p.CloseFigure();
    }
    void disc(double x, double y, double r, G::Color c) { G::SolidBrush b(c); g.FillEllipse(&b, G::RectF(G::REAL(x - r), G::REAL(y - r), G::REAL(2 * r), G::REAL(2 * r))); }
    void say(const std::wstring& s, double x, double y, double w, double size, G::Color c, int how = 0, bool bold = false) {     // how: 0 left, 1 middle, 2 right
        G::FontFamily f(FONT);
        G::Font font(&f, G::REAL(size), bold ? G::FontStyleBold : G::FontStyleRegular, G::UnitPixel);
        G::StringFormat a(G::StringFormatFlagsNoWrap);
        a.SetAlignment(how == 0 ? G::StringAlignmentNear : how == 1 ? G::StringAlignmentCenter : G::StringAlignmentFar);
        a.SetTrimming(G::StringTrimmingEllipsisCharacter);
        G::SolidBrush b(c);
        g.DrawString(s.c_str(), INT(s.size()), &font, G::RectF(G::REAL(x), G::REAL(y), G::REAL(w), G::REAL(size * 1.5)), &a, &b);
    }
    void picture(G::Bitmap& p, double x, double y, double w, double h) {     // fills the place, what stands over is cut off
        const double k = std::max(w / p.GetWidth(), h / p.GetHeight()), sw = w / k, sh = h / k;
        G::ImageAttributes edge;
        edge.SetWrapMode(G::WrapModeTileFlipXY);
        g.DrawImage(&p, G::RectF(G::REAL(x), G::REAL(y), G::REAL(w), G::REAL(h)), G::REAL((p.GetWidth() - sw) / 2), G::REAL((p.GetHeight() - sh) / 2), G::REAL(sw), G::REAL(sh), G::UnitPixel, &edge);
    }
};
uint32_t mean(const win::Picture& p) {
    uint64_t s[4] = {};
    for (size_t i = 0; i < p.px.size(); i += 7) { const uint32_t c = p.px[i], a = c >> 24; for (int k = 0; k < 3; ++k) s[k] += (c >> (8 * k) & 255) * a; s[3] += a; }
    if (!s[3]) return 0x808080;
    return uint32_t(s[2] / s[3]) << 16 | uint32_t(s[1] / s[3]) << 8 | uint32_t(s[0] / s[3]);
}
// The size of a card, in its own units.
void size_of(int kind, const win::Picture& p, double* w, double* h) {
    const double a = double(p.w) / p.h;
    switch (kind) {
    case FILM: *h = 1000; *w = std::min(2600.0, std::max(500.0, 720 * a)) + 80; break;
    case RECORD: *w = 1500; *h = 1000; break;
    case PLAYER: *w = 1000; *h = 1000 / std::min(1.6, std::max(0.62, a)) * 0.88 + 480; break;
    case TICKET: *w = 1900; *h = 800; break;
    case RECEIPT: *w = 900; *h = 780 / std::min(1.8, std::max(0.62, a)) + 720; break;
    default: *w = *h = 1000;
    }
}
void card(int kind, G::Graphics& g, win::Picture& pic, const Words& t, double w, double h) {
    Pen_ d{g};
    G::Bitmap p(pic.w, pic.h, pic.w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(pic.px.data()));
    const uint32_t m = mean(pic);
    const G::Color ink(255, 34, 32, 30), pale(255, 130, 126, 120);
    if (kind == FILM) {
        const G::Color black(255, 22, 20, 19), amber(255, 236, 160, 64);
        d.box(0, 0, w, h, black);
        const int n = int(w / 78);
        G::GraphicsPath holes;
        for (int i = 0; i < n; ++i) for (int q = 0; q < 2; ++q) Pen_::round(holes, (i + 0.5) * w / n - 21, q ? h - 86 : 34, 42, 52, 9);
        G::SolidBrush clear(G::Color(0, 0, 0, 0));
        g.SetCompositingMode(G::CompositingModeSourceCopy);
        g.FillPath(&clear, &holes);
        g.SetCompositingMode(G::CompositingModeSourceOver);
        d.box(40, 140, w - 80, h - 280, G::Color(255, 255, 255, 255));
        d.picture(p, 40, 140, w - 80, h - 280);
        d.say(t.title, 60, 97, w * 0.5, 24, amber, 0, true);
        d.say(t.by, w * 0.5, 97, w * 0.5 - 60, 24, amber, 2, true);
        d.say(t.date + L"   ▸ 12A", 60, h - 134, w * 0.6, 24, amber, 0, true);
        d.say(t.note, w * 0.5, h - 134, w * 0.5 - 60, 24, amber, 2, true);
    } else if (kind == RECORD) {
        const double r = 440, cx = 980, cy = h / 2;
        d.disc(cx + 6, cy + 12, r, G::Color(70, 0, 0, 0));
        d.disc(cx, cy, r, G::Color(255, 24, 23, 24));
        for (int i = 0; i < 34; ++i) { const double q = 175 + i * 7.6; G::Pen line(G::Color(i % 7 == 3 ? 255 : 120, i % 7 == 3 ? 12 : 58, i % 7 == 3 ? 12 : 57, i % 7 == 3 ? 12 : 60), i % 7 == 3 ? 4.f : 1.6f); g.DrawEllipse(&line, G::RectF(G::REAL(cx - q), G::REAL(cy - q), G::REAL(2 * q), G::REAL(2 * q))); }
        for (int i = 0; i < 2; ++i) { G::SolidBrush shine(G::Color(26, 255, 255, 255)); g.FillPie(&shine, G::RectF(G::REAL(cx - r), G::REAL(cy - r), G::REAL(2 * r), G::REAL(2 * r)), G::REAL(i * 180 - 62), 26); }
        d.disc(cx, cy, 150, argb(m)); d.disc(cx, cy, 14, G::Color(255, 240, 240, 240));
        d.box(70, 78, 860, 860, G::Color(60, 0, 0, 0), 6); d.box(60, 66, 860, 860, G::Color(255, 250, 248, 244), 4);
        d.picture(p, 84, 90, 812, 700);
        d.say(t.title, 90, 806, 560, 46, ink, 0, true); d.say(t.by, 90, 868, 560, 28, pale); d.say(t.date, 560, 868, 336, 28, pale, 2);
    } else if (kind == PLAYER) {
        d.box(0, 0, w, h, G::Color(255, 250, 249, 247), 48);
        const double ph = h - 480;
        const auto state = g.Save();
        G::GraphicsPath c;
        Pen_::round(c, 60, 60, w - 120, ph, 28);
        g.SetClip(&c);
        d.picture(p, 60, 60, w - 120, ph);
        g.Restore(state);
        double y = 60 + ph + 32;
        d.say(t.title, 60, y, w - 220, 50, ink, 0, true); d.say(t.by, 62, y + 74, w - 220, 30, pale);
        d.say(L"♥", w - 140, y + 6, 84, 52, G::Color(255, 226, 72, 92), 2);
        y += 156;
        d.box(60, y, w - 120, 8, G::Color(255, 222, 219, 214), 4); d.box(60, y, (w - 120) * 0.62, 8, argb(m), 4); d.disc(60 + (w - 120) * 0.62, y + 4, 13, argb(m));
        d.say(t.date, 60, y + 18, 400, 24, pale); d.say(t.note, w - 460, y + 18, 400, 24, pale, 2);
        const double cy = y + 116, cx = w / 2;
        G::SolidBrush b(ink);
        d.disc(cx, cy, 52, ink);
        d.box(cx - 17, cy - 21, 11, 42, G::Color(255, 250, 249, 247), 3); d.box(cx + 6, cy - 21, 11, 42, G::Color(255, 250, 249, 247), 3);
        for (int s = -1; s < 2; s += 2) { const G::PointF tri[3] = {{G::REAL(cx + s * 130), G::REAL(cy - 24)}, {G::REAL(cx + s * 130), G::REAL(cy + 24)}, {G::REAL(cx + s * 168), G::REAL(cy)}}; g.FillPolygon(&b, tri, 3); d.box(cx + s * 172 - 4, cy - 24, 8, 48, ink, 2); }
    } else if (kind == TICKET) {
        G::GraphicsPath out;
        Pen_::round(out, 0, 0, w, h, 34);
        G::SolidBrush paper(G::Color(255, 234, 242, 248));
        g.FillPath(&paper, &out);
        const auto state = g.Save();
        g.SetClip(&out);
        d.picture(p, 0, 0, 1000, h);
        g.Restore(state);
        const G::Color blue(255, 38, 78, 128), red(255, 200, 52, 48);
        G::SolidBrush clear(G::Color(0, 0, 0, 0));
        g.SetCompositingMode(G::CompositingModeSourceCopy);
        for (int q = 0; q < 2; ++q) g.FillEllipse(&clear, G::RectF(970, G::REAL(q * h - 30), 60, 60));
        g.SetCompositingMode(G::CompositingModeSourceOver);
        for (double y = 52; y < h - 50; y += 28) d.box(1034, y, 4, 15, G::Color(255, 150, 176, 200), 1);
        d.say(L"作画纪念", 1090, 60, 500, 32, red, 0, true); d.say(L"NO. " + t.date, 1400, 62, 430, 26, blue, 2);
        d.say(t.title, 1090, 170, 740, 80, blue, 0, true);
        d.box(1090, 312, 740, 3, G::Color(255, 150, 176, 200));
        const std::wstring rows[3][2] = {{L"作者", t.by}, {L"日期", t.date}, {L"备注", t.note}};
        for (int i = 0; i < 3; ++i) { d.say(rows[i][0], 1090, 344 + i * 70, 120, 30, pale); d.say(rows[i][1], 1210, 340 + i * 70, 620, 36, blue, 0, true); }
        unsigned s = 7;
        for (const wchar_t* c = t.title.c_str(); *c; ++c) s = s * 31 + *c;
        for (double x = 1090; x < 1826;) { s = s * 1103515245u + 12345; const double b = 3 + (s >> 16 & 3) * 3; d.box(x, 610, b, 120, blue); s = s * 1103515245u + 12345; x += b + 4 + (s >> 16 & 3) * 3; }
    } else if (kind == RECEIPT) {
        std::vector<G::PointF> e;
        const int n = 30;
        for (int i = 0; i <= 2 * n; ++i) e.push_back({G::REAL(w * i / (2 * n)), i & 1 ? 16.f : 0.f});
        for (int i = 2 * n; i >= 0; --i) e.push_back({G::REAL(w * i / (2 * n)), G::REAL(h - (i & 1 ? 16 : 0))});
        G::SolidBrush paper(G::Color(255, 252, 250, 245));
        g.FillPolygon(&paper, e.data(), INT(e.size()));
        const auto dashes = [&](double y) { for (double x = 60; x < w - 66; x += 20) d.box(x, y, 11, 3, pale); };
        d.say(t.title, 60, 62, w - 120, 58, ink, 1, true); d.say(L"* 作 画 小 票 *", 60, 150, w - 120, 28, pale, 1);
        dashes(212);
        const double ph = h - 720;
        d.picture(p, 60, 240, w - 120, ph);
        double y = 268 + ph;
        dashes(y);
        wchar_t size[60];
        swprintf(size, 60, L"%d × %d", pic.w, pic.h);
        const std::wstring rows[4][2] = {{L"作者", t.by}, {L"日期", t.date}, {L"备注", t.note}, {L"合计", L"1 张"}};
        for (int i = 0; i < 4; ++i) { const double at = y + 28 + i * 58; if (i == 3) dashes(at - 2); d.say(rows[i][0], 60, at + (i == 3 ? 16 : 0), 200, 32, ink, 0, i == 3); d.say(rows[i][1], 260, at + (i == 3 ? 16 : 0), w - 320, 32, ink, 2, i == 3); }
        unsigned s = 11;
        for (wchar_t c : t.title + t.by) s = s * 31 + c;
        for (double x = 160; x < w - 164;) { s = s * 1103515245u + 12345; const double b = 3 + (s >> 16 & 3) * 3; d.box(x, h - 146, b, 84, ink); s = s * 1103515245u + 12345; x += b + 4 + (s >> 16 & 3) * 3; }
    } else {
        G::GraphicsPath c;
        c.AddEllipse(G::RectF(110, 110, 780, 780));
        d.disc(500, 500, 490, argb(m)); d.disc(500, 500, 404, G::Color(255, 255, 255, 255));
        const auto state = g.Save();
        g.SetClip(&c);
        d.picture(p, 110, 110, 780, 780);
        g.Restore(state);
        // The words go around.
        const uint32_t on = theme::contrast(m, 0xffffff) > 2.6 ? 0xffffff : 0x202020;
        const std::wstring all = t.title + L"  ✦  " + t.by + L"  ✦  " + t.date + L"  ✦  ";
        G::FontFamily f(FONT);
        G::Font font(&f, 38, G::FontStyleBold, G::UnitPixel);
        G::SolidBrush b(argb(on));
        G::StringFormat mid(G::StringFormat::GenericTypographic());
        mid.SetAlignment(G::StringAlignmentCenter); mid.SetLineAlignment(G::StringAlignmentCenter);
        mid.SetFormatFlags(mid.GetFormatFlags() | G::StringFormatFlagsMeasureTrailingSpaces);
        std::vector<double> wide;
        double once = 0;
        for (wchar_t q : all) { G::RectF r; g.MeasureString(&q, 1, &font, G::PointF(0, 0), &mid, &r); wide.push_back(r.Width + 5); once += r.Width + 5; }
        const double around = 2 * 3.14159265 * 447;
        const int times = std::max(1, int(around / once));
        const double k = around / (once * times);
        double at = 0;
        for (int n = 0; n < times; ++n) for (size_t i = 0; i < all.size(); ++i) {
            const double turn = (at + wide[i] * k / 2) / around * 360;
            at += wide[i] * k;
            if (turn > 361) break;
            const auto s = g.Save();
            g.TranslateTransform(500, 500); g.RotateTransform(G::REAL(turn)); g.TranslateTransform(0, -447);
            if (k < 1) g.ScaleTransform(G::REAL(k), G::REAL(k));
            g.DrawString(&all[i], 1, &font, G::PointF(0, 0), &mid, &b);
            g.Restore(s);
        }
    }
}

class Cards : public win::Window {
public:
    Cards() : Window(L"Sai2PluginCards", L"展示图", ToolSettings::CARDS, 660, 600, 520, 380) {}
private:
    win::Picture p;
    int kind = FILM;
    Words t;
    std::wstring said;
    void opened() override {
        if (t.date.empty()) { SYSTEMTIME n; GetLocalTime(&n); wchar_t b[40]; swprintf(b, 40, L"%d.%02d.%02d", n.wYear, n.wMonth, n.wDay); t.date = b; t.by = L"作者"; t.note = L"谢谢观看"; }
        fetch();
    }
    void closed() override { p = {}; }
    void fetch() {
        said.clear();
        std::wstring name;
        win::Picture q;
        if (!win::canvas(2400, &q, &name)) { said = L"没有打开画布，或者 SAI2 正在忙。"; return; }
        p = std::move(q);
        const size_t dot = name.rfind(L'.');
        t.title = name.empty() ? L"无题" : dot && dot != std::wstring::npos ? name.substr(0, dot) : name;
    }
    void files(const std::vector<std::wstring>& f) override { win::Picture q; if (!f.empty() && win::load(f[0], 2400, &q)) { p = std::move(q); said.clear(); } else said = L"这张图片打不开。"; again(); }
    void words() {
        std::vector<form::Field> f{{L"标题", t.title}, {L"作者", t.by}, {L"日期", t.date}, {L"备注", t.note}};
        if (!form::ask(self, L"改文字", &f)) return;
        std::wstring* const to[] = {&t.title, &t.by, &t.date, &t.note};
        for (int i = 0; i < 4; ++i) *to[i] = f[size_t(i)].value.substr(0, 80);
    }
    void save() {
        std::wstring path = std::wstring(NAMES[kind]) + L".png";
        if (!form::file(self, true, L"保存展示图", L"PNG 图片 (*.png)\0*.png\0\0", L"png", &path)) return;
        double w, h;
        size_of(kind, p, &w, &h);
        const double k = 2400 / std::max(w, h);
        const int pw = int(w * k + 0.5), ph = int(h * k + 0.5);
        std::vector<uint32_t> px(size_t(pw) * size_t(ph), 0);
        { G::Bitmap b(pw, ph, pw * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(px.data())); G::Graphics g(&b); look(g, k); card(kind, g, p, t, w, h); }
        said = win::save_png(path, px.data(), pw, ph, true) ? L"存好了，" + std::to_wstring(pw) + L" × " + std::to_wstring(ph) + L"，外面是透明的。" : L"没有保存成功，可能磁盘满了。";
    }
    static void look(G::Graphics& g, double k) {
        g.SetSmoothingMode(G::SmoothingModeAntiAlias); g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic); g.SetPixelOffsetMode(G::PixelOffsetModeHalf); g.SetTextRenderingHint(G::TextRenderingHintAntiAlias);
        g.ScaleTransform(G::REAL(k), G::REAL(k));
    }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10);
        int x = m, y = m;
        for (int i = 0; i < KINDS; ++i) x = row(g, x, y, NAMES[i], [this, i] { kind = i; said.clear(); }, kind == i);
        const RECT area = {m, y + px(34), b.w - m, b.h - px(72)};
        if (!p.px.empty()) {
            double w, h;
            size_of(kind, p, &w, &h);
            const double k = std::min((area.right - area.left) / w, (area.bottom - area.top) / h);
            const int pw = std::max(1, int(w * k)), ph = std::max(1, int(h * k));
            G::Bitmap to(pw, ph, PixelFormat32bppARGB);
            { G::Graphics q(&to); look(q, k); card(kind, q, p, t, w, h); }
            G::HatchBrush holes(G::HatchStyleLargeCheckerBoard, G::Color(255, 255, 255), G::Color(225, 225, 225));
            const int left = (area.left + area.right - pw) / 2, top = (area.top + area.bottom - ph) / 2;
            g.FillRectangle(&holes, left, top, pw, ph);
            g.DrawImage(&to, left, top, pw, ph);
        }
        if (p.px.empty()) text(g, said, area, px(13), soft());
        else text(g, said, {m, b.h - px(66), b.w - m, b.h - px(44)}, px(12), soft(), 0);
        x = m; y = b.h - px(38);
        x = named(g, x, y, icon::REFRESH, L"重读画布", [this] { fetch(); });
        x = named(g, x, y, icon::TEXT, L"改文字", [this] { words(); });
        x = named(g, x, y, icon::EXPORT, L"导出图片", [this] { save(); }, false, !p.px.empty());
    }
};
}  // namespace
win::Window& extras::cards() { static Cards w; return w; }
