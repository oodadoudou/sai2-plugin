#include <atomic>
#include <memory>
#include <thread>
#include "extras.h"
#include "form.h"

// Cuts the finished picture into pieces along lines and saves each one.
namespace {
using namespace tools;
namespace G = Gdiplus;

class Slice : public win::Window {
public:
    Slice() : Window(L"Sai2PluginSlice", L"切图", ToolSettings::SLICE, 640, 560, 520, 420) {}
private:
    win::Picture small_;
    int full_w = 0, full_h = 0, held = -1;      // held: a line, down ones first
    std::wstring name, said;
    std::vector<double> down{1 / 3.0, 2 / 3.0}, across{1 / 3.0, 2 / 3.0};       // 0..1
    bool jpeg = false, held_down = true;
    RECT shown{};
    struct Job { std::thread thread; std::atomic<bool> over{false}; std::wstring said; };
    std::unique_ptr<Job> job;

    void opened() override { fetch(); }
    void closed() override { if (job) { job->thread.join(); job.reset(); } small_ = {}; }
    void fetch() { said.clear(); if (!win::canvas(1400, &small_, &name, &full_w, &full_h)) { small_ = {}; said = L"没有打开画布，或者 SAI2 正在忙。"; } }
    void even(int cols, int rows) { down.clear(); across.clear(); for (int i = 1; i < cols; ++i) down.push_back(double(i) / cols); for (int i = 1; i < rows; ++i) across.push_back(double(i) / rows); }
    std::vector<int> cuts(std::vector<double> v, int size) { std::sort(v.begin(), v.end()); std::vector<int> o{0}; for (double d : v) { const int at = int(d * size + 0.5); if (at > o.back() && at < size) o.push_back(at); } o.push_back(size); return o; }
    void save() {
        std::wstring dir;
        if (!form::folder(self, L"切好的图放在哪个文件夹", &dir)) return;
        auto big = std::make_shared<win::Picture>();
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        std::wstring n;
        int w, h;
        if (!win::canvas(1 << 30, big.get(), &n, &w, &h)) { said = L"没有读到画布，再试一次。"; return; }
        if (big->w != w) { said = L"这张画布太大了，切不了。"; return; }
        const size_t dot = n.rfind(L'.');
        if (dot && dot != std::wstring::npos) n.resize(dot);
        for (wchar_t& c : n) if (wcschr(L"<>:\"/\\|?*", c) || c < 32) c = L'_';
        if (n.empty()) n = L"画布";
        const std::vector<int> x = cuts(down, w), y = cuts(across, h);
        std::wstring base = dir + L"\\" + n;
        const wchar_t* end = jpeg ? L".jpg" : L".png";
        // Never over files that are there.
        for (int k = 2; GetFileAttributesW((base + L"_01" + end).c_str()) != INVALID_FILE_ATTRIBUTES; ++k) base = dir + L"\\" + n + L"(" + std::to_wstring(k) + L")";
        job.reset(new Job);
        Job* j = job.get();
        said = L"正在保存 ...";
        SetTimer(self, 1, 200, nullptr);
        const bool as_jpeg = jpeg;
        j->thread = std::thread([=] {
            int good = 0, number = 0, bad = 0;
            for (size_t r = 0; r + 1 < y.size(); ++r) for (size_t c = 0; c + 1 < x.size(); ++c) {
                const int pw = x[c + 1] - x[c], ph = y[r + 1] - y[r];
                std::vector<uint32_t> piece(size_t(pw) * size_t(ph));
                bool holes = false;
                for (int q = 0; q < ph; ++q) for (int p = 0; p < pw; ++p) {
                    uint32_t v = big->px[size_t(y[r] + q) * size_t(w) + size_t(x[c] + p)];
                    const uint32_t a = v >> 24;
                    if (a < 255) { if (as_jpeg) { uint32_t o = 0xff; for (int s = 16; s >= 0; s -= 8) o = o << 8 | (((v >> s & 255) * a + 255 * (255 - a) + 127) / 255); v = o; } else holes = true; }
                    piece[size_t(q) * size_t(pw) + size_t(p)] = v;
                }
                wchar_t no[16];
                swprintf(no, 16, L"_%02d", ++number);
                const std::wstring path = base + no + end;
                if (as_jpeg ? win::save_jpeg(path, piece.data(), pw, ph, 95) : win::save_png(path, piece.data(), pw, ph, holes)) ++good; else ++bad;
            }
            j->said = bad ? L"有 " + std::to_wstring(bad) + L" 块没有保存成功，可能磁盘满了。" : L"切成 " + std::to_wstring(good) + L" 张，存好了。";
            j->over = true;
        });
    }
    void tick(UINT_PTR) override { if (job && job->over) { job->thread.join(); said = job->said; job.reset(); KillTimer(self, 1); again(); } }
    bool may_close() override { return !job; }
    int line_at(POINT p, bool* is_down) {
        if (!PtInRect(&shown, p)) return -1;
        const int near_ = px(7);
        for (size_t i = 0; i < down.size(); ++i) if (abs(p.x - int(shown.left + down[i] * (shown.right - shown.left))) < near_) { *is_down = true; return int(i); }
        for (size_t i = 0; i < across.size(); ++i) if (abs(p.y - int(shown.top + across[i] * (shown.bottom - shown.top))) < near_) { *is_down = false; return int(i); }
        return -1;
    }
    void press(POINT p, Press how) override {
        bool d = false;
        const int i = line_at(p, &d);
        if (how == RIGHT) { if (i >= 0) { auto& v = d ? down : across; v.erase(v.begin() + i); again(); } return; }
        held = i; held_down = d;
    }
    void drag(POINT p) override {
        if (held < 0) return;
        const double t = held_down ? double(p.x - shown.left) / (shown.right - shown.left) : double(p.y - shown.top) / (shown.bottom - shown.top);
        (held_down ? down : across)[size_t(held)] = min(0.999, max(0.001, t));
        again();
    }
    void lift(POINT) override { held = -1; }
    void hover(POINT p) override { bool d; const int i = line_at(p, &d); SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(i < 0 ? IDC_ARROW : d ? IDC_SIZEWE : IDC_SIZENS))); }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10);
        int x = m, y = m;
        const bool free_ = !job;
        const int cols = int(down.size()) + 1, rows = int(across.size()) + 1;
        icon::draw(g, icon::COLUMNS, {x, y, x + px(20), y + px(26)}, px(16), soft()); text(g, L"列", {x + px(22), y, x + px(38), y + px(26)}, px(12), soft(), 0); x += px(42);
        x = row(g, x, y, icon::MINUS, L"少一列", [=] { even(cols - 1, rows); }, false, free_ && cols > 1);
        text(g, std::to_wstring(cols), {x - px(4), y, x + px(22), y + px(26)}, px(13), ink()); x += px(24);
        x = row(g, x, y, icon::PLUS, L"多一列", [=] { even(cols + 1, rows); }, false, free_ && cols < 30);
        icon::draw(g, icon::ROWS, {x + px(8), y, x + px(28), y + px(26)}, px(16), soft()); text(g, L"行", {x + px(30), y, x + px(46), y + px(26)}, px(12), soft(), 0); x += px(50);
        x = row(g, x, y, icon::MINUS, L"少一行", [=] { even(cols, rows - 1); }, false, free_ && rows > 1);
        text(g, std::to_wstring(rows), {x - px(4), y, x + px(22), y + px(26)}, px(13), ink()); x += px(24);
        x = row(g, x, y, icon::PLUS, L"多一行", [=] { even(cols, rows + 1); }, false, free_ && rows < 30);
        x = named(g, x + px(6), y, icon::NINE, L"九宫格", [=] { even(3, 3); }, false, free_);
        x = named(g, x, y, icon::EVEN, L"分均匀", [=] { even(cols, rows); }, false, free_);
        const RECT area = {m, y + px(34), b.w - m, b.h - px(74)};
        shown = {};
        if (!small_.px.empty()) {
            const double k = min(double(area.right - area.left) / small_.w, double(area.bottom - area.top) / small_.h);
            const int w = max(1, int(small_.w * k)), h = max(1, int(small_.h * k)), left = (area.left + area.right - w) / 2, top = (area.top + area.bottom - h) / 2;
            shown = {left, top, left + w, top + h};
            G::Bitmap p(small_.w, small_.h, small_.w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(small_.px.data()));
            G::HatchBrush holes(G::HatchStyleLargeCheckerBoard, G::Color(255, 255, 255), G::Color(215, 215, 215));
            g.FillRectangle(&holes, left, top, w, h);
            g.SetInterpolationMode(G::InterpolationModeHighQualityBilinear);
            g.DrawImage(&p, left, top, w, h);
            G::Pen dark(G::Color(150, 0, 0, 0), G::REAL(px(3))), light(G::Color(255, 255, 90, 90), G::REAL(px(1)));
            for (G::Pen* pen : {&dark, &light}) {
                for (double d : down) g.DrawLine(pen, int(left + d * w), top, int(left + d * w), top + h);
                for (double d : across) g.DrawLine(pen, left, int(top + d * h), left + w, int(top + d * h));
            }
        }
        const std::vector<int> cx = cuts(down, max(1, full_w)), cy = cuts(across, max(1, full_h));
        const std::wstring size = small_.px.empty() ? L"" : std::to_wstring(full_w) + L" × " + std::to_wstring(full_h) + L"　" + std::to_wstring((cx.size() - 1) * (cy.size() - 1)) + L" 张";
        if (small_.px.empty()) text(g, said, area, px(13), soft());
        else text(g, said.empty() ? size : said, {m, b.h - px(68), b.w - m, b.h - px(46)}, px(12), soft(), 0);
        x = m; y = b.h - px(38);
        x = row(g, x, y, L"PNG", [this] { jpeg = false; }, !jpeg, free_);
        x = row(g, x, y, L"JPG", [this] { jpeg = true; }, jpeg, free_);
        x = named(g, x + px(8), y, icon::REFRESH, L"重读画布", [this] { fetch(); }, false, free_);
        x = named(g, x, y, icon::EXPORT, L"导出", [this] { save(); }, false, free_ && !small_.px.empty());
        help(g, x, y, L"拖线改位置，右键去掉一条线");
    }
};
}  // namespace
win::Window& extras::slice() { static Slice w; return w; }
