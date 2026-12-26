#include <atomic>
#include <memory>
#include <mutex>
#include <string.h>
#include <thread>
#include "bridge.h"
#include "core/area.h"
#include "extras.h"
#include "filters.h"

// Every filter on a small copy of the picture, side by side; a click opens the real one.
namespace {
using namespace tools;
namespace G = Gdiplus;
const wchar_t* const GROUPS[] = {L"全部", L"调色", L"模糊", L"特效", L"风格", L"漫画"};
const int GROUP[] = {-1, 0, 1, 2, 3, 5};

class Wall : public win::Window {
public:
    Wall() : Window(L"Sai2PluginWall", L"滤镜一览", ToolSettings::WALL, 760, 620, 420, 320) {}
private:
    struct Thumb { int filter; std::vector<uint32_t> px; };
    struct Job {        // the thread's, also after the window let go of it
        filters::Source source;
        std::vector<uint16_t> flat;
        int w = 0, h = 0, level = 0, ink = 0, paper = 0;
        std::mutex lock;
        std::vector<Thumb> made;
        std::atomic<bool> stop{false}, over{false};
        std::thread thread;
    };
    std::unique_ptr<Job> job;
    std::vector<Thumb> thumbs;          // px empty: not there yet
    int tw = 0, th = 0, group = 0, scroll = 0, over = -1;
    std::wstring said;
    std::vector<std::pair<RECT, int>> cells;

    void opened() override { fetch(); }
    void closed() override { end(); thumbs.clear(); }
    void end() { if (job) { job->stop = true; job->thread.join(); job.reset(); } }
    void fetch() {
        end();
        said.clear();
        thumbs.clear();
        for (int i = 0; i < filters::total(); ++i) { const filters::Filter& f = filters::filter(i); if (f.group != 4 && f.group >= 0 && f.panel != filters::Filter::LINES && f.panel != filters::Filter::LIQUIFY && f.panel != filters::Filter::CURVE && strcmp(f.id, "plugin.lut") && strcmp(f.id, "plugin.preset")) thumbs.push_back({i, {}}); }
        win::Picture p;
        int full_w = 0, full_h = 0;
        if (!win::canvas(340, &p, nullptr, &full_w, &full_h)) { said = L"没有打开画布，或者 SAI2 正在忙。"; return; }
        tw = p.w; th = p.h;
        job.reset(new Job);
        Job& j = *job;
        while ((full_w + (1 << j.level) - 1) >> j.level > p.w) ++j.level;
        j.w = p.w; j.h = p.h;
        j.ink = int(host.color());
        j.paper = 0xffffff;
        j.flat.resize(p.px.size() * 4);
        for (size_t i = 0; i < p.px.size(); ++i) { const uint32_t c = p.px[i], a = (c >> 24) * 16384 / 255; for (int k = 0; k < 3; ++k) j.flat[i * 4 + size_t(k)] = uint16_t((c >> (8 * k) & 255) * a / 255); j.flat[i * 4 + 3] = uint16_t(a); }
        filters::Source& s = j.source;
        s.width = full_w; s.height = full_h;
        filters::Level& v = s.level[j.level];
        v.x1 = (p.w + 31) / 32; v.y1 = (p.h + 31) / 32;
        v.left = v.top = 0; v.right = p.w; v.bottom = p.h;
        for (int ty = 0; ty < v.y1; ++ty) for (int tx = 0; tx < v.x1; ++tx) {
            std::unique_ptr<uint16_t[]> t(new uint16_t[4096]());
            for (int y = 0; y < 32 && ty * 32 + y < p.h; ++y) memcpy(&t[size_t(y) * 128], &j.flat[size_t((ty * 32 + y) * p.w + tx * 32) * 4], size_t(min(32, p.w - tx * 32)) * 8);
            v.tile.push_back(t.get()); v.flat.push_back(0);
            v.own.push_back(std::move(t));
        }
        for (int l = j.level + 1; l < filters::Source::LEVELS; ++l) s.smaller(l);
        std::vector<int> which;
        for (auto& t : thumbs) which.push_back(t.filter);
        j.thread = std::thread([&j, which] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            for (int i : which) { if (j.stop) break; Thumb t{i, draw(j, filters::filter(i))}; std::lock_guard<std::mutex> h(j.lock); j.made.push_back(std::move(t)); }
            j.over = true;
        });
        SetTimer(self, 1, 80, nullptr);
    }
    static std::vector<uint32_t> draw(const Job& j, const filters::Filter& f) {
        std::unique_ptr<filters::Work> w(new filters::Work());
        for (int i = 0; i < f.count; ++i) w->v[i] = f.slider[i].start;
        // Those that begin with nothing changed are shown with a clear setting.
        bool same = true;
        for (int i = 0; i < f.count; ++i) same &= f.slider[i].start == 0;
        if (same && f.count) for (int i = 0; i < min(2, f.count); ++i) w->v[i] = f.slider[i].max * (i ? -2 : 4) / 10 < f.slider[i].min ? f.slider[i].min : f.slider[i].max * (i ? -2 : 4) / 10;
        w->v[filters::SLIDERS] = j.ink; w->v[filters::SLIDERS + 1] = j.paper;
        for (int c = 0; c < filters::CHANNELS; ++c) filters::curve_reset(w->v + filters::VALUES + c * (1 + filters::KNOTS));
        if (f.panel == filters::Filter::BUBBLE) { const int a = j.source.width, b = j.source.height, box[7] = {1, a / 6, b / 6, a * 5 / 6, b * 3 / 5, a / 4, b * 5 / 6}; memcpy(w->v + filters::VALUES, box, sizeof box); }
        filters::prepare(f, *w);
        std::vector<uint16_t> out(j.flat.size());
        if (f.area) {
            alignas(16) uint16_t t[4096];
            for (int y = 0; y < j.h; y += 32) for (int x = 0; x < j.w; x += 32) { filters::run_area(f, *w, j.source, j.level, x, y, t); for (int r = 0; r < 32 && y + r < j.h; ++r) memcpy(&out[size_t((y + r) * j.w + x) * 4], t + r * 128, size_t(min(32, j.w - x)) * 8); }
        } else filters::run(f, *w, j.w * j.h, out.data(), j.flat.data());
        std::vector<uint32_t> px(out.size() / 4);
        for (size_t i = 0; i < px.size(); ++i) { const int bare = 16384 - min<int>(out[i * 4 + 3], 16384); uint32_t c = 0xff; for (int k = 2; k >= 0; --k) c = c << 8 | uint32_t(min(255, (int(out[i * 4 + size_t(k)]) + bare) * 255 / 16384)); px[i] = c; }
        return px;
    }
    void tick(UINT_PTR) override {
        if (!job) { KillTimer(self, 1); return; }
        const bool over_ = job->over;
        std::vector<Thumb> got;
        { std::lock_guard<std::mutex> h(job->lock); got.swap(job->made); }
        for (Thumb& t : got) for (Thumb& u : thumbs) if (u.filter == t.filter) u.px = std::move(t.px);
        if (over_ && got.empty()) { end(); KillTimer(self, 1); }
        if (!got.empty()) again();
    }
    int cell_at(POINT p) { for (auto& c : cells) if (PtInRect(&c.first, p)) return c.second; return -1; }
    void press(POINT p, Press how) override {
        const int i = cell_at(p);
        if (i < 0 || how != LEFT) return;
        said.clear();
        bridge::post([i] { if (filter_host::ready()) filter_host::open(i); });
        back_to_sai();
    }
    void hover(POINT p) override { const int i = cell_at(p); if (i != over) { over = i; again(); } }
    void wheel(POINT, int n) override { scroll -= n; again(); }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10);
        int x = m, y = m;
        for (int i = 0; i < 6; ++i) x = row(g, x, y, GROUPS[i], [this, i] { group = i; scroll = 0; }, group == i);
        x = row(g, x + px(8), y, L"重新读画布", [this] { fetch(); });
        const RECT area = {m, y + px(34), b.w - m, b.h - px(30)};
        cells.clear();
        std::vector<Thumb*> show;
        for (Thumb& t : thumbs) if (GROUP[group] < 0 || filters::filter(t.filter).group == GROUP[group]) show.push_back(&t);
        const int cols = max(1, int(area.right - area.left) / px(150)), cw = (area.right - area.left) / cols, pw = cw - px(8);
        const int ph = tw ? min(int(double(pw) * th / tw), px(190)) : px(100), ch = ph + px(30);
        const int rows = (int(show.size()) + cols - 1) / cols, fit = max(1, int(area.bottom - area.top) / ch);
        scroll = max(0, min(scroll, rows - fit));
        g.SetClip(G::Rect(area.left, area.top, area.right - area.left, area.bottom - area.top));
        g.SetInterpolationMode(G::InterpolationModeHighQualityBilinear);
        for (size_t i = 0; i < show.size(); ++i) {
            const int cx = area.left + int(i) % cols * cw, cy = area.top + (int(i) / cols - scroll) * ch;
            if (cy + ch < area.top || cy > area.bottom) continue;
            Thumb& t = *show[i];
            const double k = tw ? min(double(pw) / tw, double(ph) / th) : 1;
            const int w = tw ? max(1, int(tw * k)) : pw, h = tw ? max(1, int(th * k)) : ph, left = cx + (pw - w) / 2;
            if (!t.px.empty()) { G::Bitmap p(tw, th, tw * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(t.px.data())); g.DrawImage(&p, left, cy, w, h); }
            else { G::SolidBrush s(argb(mix(back(), ink(), 0.08))); g.FillRectangle(&s, left, cy, w, h); }
            G::Pen edge(argb(t.filter == over ? host.look(theme::ACCENT) : host.look(theme::BORDER)), G::REAL(t.filter == over ? px(2) : 1));
            g.DrawRectangle(&edge, left, cy, w, h);
            std::wstring n = filters::filter(t.filter).menu;
            n = n.substr(0, n.find(L" ..."));
            text(g, n, {cx, cy + ph + px(3), cx + pw, cy + ph + px(24)}, px(12), ink());
            RECT hit = {cx, max(LONG(cy), area.top), cx + pw, min(LONG(cy + ch), area.bottom)};
            cells.push_back({hit, t.filter});
        }
        g.ResetClip();
        text(g, !said.empty() ? said : L"按默认参数预览整张画。点一下就打开那个滤镜，只改选中的图层。", {m, b.h - px(26), b.w - m, b.h - px(4)}, px(12), soft(), 0);
    }
};
}  // namespace
win::Window& extras::wall() { static Wall w; return w; }
