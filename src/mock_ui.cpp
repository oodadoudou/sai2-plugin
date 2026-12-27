#include <atomic>
#include <memory>
#include <thread>
#include "core/mock.h"
#include "extras.h"
#include "form.h"

// The picture on a cup, a cushion ...: turned with the mouse.
namespace {
using namespace tools;
namespace G = Gdiplus;
constexpr UINT_PTR FINE = 1;
const wchar_t* const NAMES[] = {L"马克杯", L"抱枕", L"徽章", L"手机壳", L"立牌", L"挂画"};

void all_rows(const mock::Shot& s, const win::Picture& p, int w, int h, bool fine, uint32_t* out) {
    const int n = max(1, min(8, int(std::thread::hardware_concurrency()) - 1));
    std::atomic<int> next{0};
    auto work = [&] { for (int y; (y = next.fetch_add(8)) < h;) mock::render(s, p.px.data(), p.w, p.h, w, h, y, min(h, y + 8), fine, out); };
    std::vector<std::thread> t;
    for (int i = 1; i < n; ++i) t.emplace_back(work);
    work();
    for (auto& i : t) i.join();
}

class Mock : public win::Window {
public:
    Mock() : Window(L"Sai2PluginMock", L"打样", ToolSettings::MOCK, 560, 600, 460, 420) {}
private:
    win::Picture p;
    mock::Shot s;
    std::vector<uint32_t> shown;
    int sw = 0, sh = 0;
    bool good = false;          // shown is the fine one of what is set
    POINT last{};
    std::wstring said;
    RECT area{};

    void opened() override { fetch(); }
    void closed() override { p = {}; shown.clear(); good = false; sw = 0; }
    void fetch() {
        said.clear();
        win::Picture q;
        if (win::canvas(1600, &q)) p = std::move(q); else said = L"没有打开画布，或者 SAI2 正在忙。";
        changed();
    }
    void changed() { good = false; sw = 0; if (self) SetTimer(self, FINE, 250, nullptr); again(); }
    void tick(UINT_PTR) override { KillTimer(self, FINE); if (!good && !p.px.empty()) { make(true); again(); } }
    void make(bool fine) {
        const int w = area.right - area.left, h = area.bottom - area.top, k = fine ? 1 : 2;
        if (w < 8 || h < 8) return;
        sw = w / k; sh = h / k;
        shown.resize(size_t(sw) * size_t(sh));
        all_rows(s, p, sw, sh, fine, shown.data());
        good = fine;
    }
    void files(const std::vector<std::wstring>& f) override { win::Picture q; if (!f.empty() && win::load(f[0], 1600, &q)) { p = std::move(q); said.clear(); } else said = L"这张图片打不开。"; changed(); }
    void press(POINT at, Press) override { last = at; }
    void drag(POINT at) override { s.yaw -= float(at.x - last.x) * 0.008f; s.pitch = min(1.4f, max(-0.1f, s.pitch + float(at.y - last.y) * 0.008f)); last = at; changed(); }
    void wheel(POINT, int n) override { s.zoom = min(3.0f, max(0.5f, s.zoom * powf(1.12f, float(n)))); changed(); }
    void save() {
        std::wstring path = std::wstring(NAMES[s.kind]) + L"打样.png";
        if (!form::file(self, true, L"保存打样图", L"PNG 图片 (*.png)\0*.png\0\0", L"png", &path)) return;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        std::vector<uint32_t> big(1600 * 1600);
        all_rows(s, p, 1600, 1600, true, big.data());
        said = win::save_png(path, big.data(), 1600, 1600, false) ? L"存好了，1600 × 1600。" : L"没有保存成功。";
    }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10);
        int x = m, y = m;
        for (int i = 0; i < mock::KINDS; ++i) x = row(g, x, y, NAMES[i], [this, i] { s.kind = i; s.yaw = i == mock::MUG ? 0.3f : 0.45f; s.pitch = 0.2f; changed(); }, s.kind == i);
        const RECT now = {m, y + px(34), b.w - m, b.h - px(72)};
        if (!EqualRect(&now, &area)) { area = now; good = false; sw = 0; if (self) SetTimer(self, FINE, 250, nullptr); }
        if (!p.px.empty()) {
            if (!sw) make(!self);
            G::Bitmap pic(sw, sh, sw * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(shown.data()));
            g.SetInterpolationMode(good ? G::InterpolationModeNearestNeighbor : G::InterpolationModeBilinear);
            g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
            g.DrawImage(&pic, INT(area.left), INT(area.top), INT(area.right - area.left), INT(area.bottom - area.top));
        }
        text(g, said, {m, b.h - px(66), b.w - m, b.h - px(44)}, px(12), soft(), 0);
        x = m; y = b.h - px(38);
        x = row(g, x, y, icon::REFRESH, L"重新读画布", [this] { fetch(); });
        x = row(g, x, y, icon::RECOLOR, L"底色用前景色", [this] { s.color = host.color(); changed(); });
        x = row(g, x, y, icon::RESET, L"底色还原", [this] { s.color = 0xf4f4f2; changed(); });
        x = row(g, x, y, icon::EXPORT, L"保存图片", [this] { save(); }, false, !p.px.empty());
        help(g, x, y, L"拖动转动，滚轮放大");
    }
};
}  // namespace
win::Window& extras::mock() { static Mock w; return w; }
