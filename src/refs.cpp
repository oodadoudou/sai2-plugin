#include <memory>
#include "extras.h"
#include "form.h"
#include "store.h"

// Reference pictures on a board of their own beside the canvas. Kept until they are taken away.
namespace {
using namespace tools;
namespace G = Gdiplus;
constexpr int LONGEST = 2400;

struct Item {
    std::wstring path;                      // where it is read from next time
    std::shared_ptr<win::Picture> pic;
    double x = 0, y = 0, k = 1;             // its middle on the board, and its size
    bool flip = false, gray = false;
    int turn = 0;                           // quarter turns
};

class Refs : public win::Window {
public:
    Refs() : Window(L"Sai2PluginRefs", L"参考图", ToolSettings::REFS, 460, 480, 240, 200) {}
private:
    std::vector<Item> items;                // the last one lies on top
    double ox = 0, oy = 0, zoom = 1;        // the board's point in the middle of the window, and screen pixels per board unit
    int held = -1, chosen = -1;
    bool panning = false, loaded = false, picking = false;
    POINT last{};
    std::wstring said;
    RECT area{};

    std::wstring folder() { const std::wstring f = store::folder() + L"\\refs"; CreateDirectoryW(f.c_str(), nullptr); return f; }
    std::wstring file() { return store::folder() + L"\\refs.txt"; }
    void opened() override {
        if (loaded) return;
        loaded = true;
        std::string t;
        if (!store::read_file(file(), &t)) return;
        size_t i = 0;
        while (i < t.size()) {
            const size_t e = min(t.find('\n', i), t.size());
            const std::string line = t.substr(i, e - i);
            i = e + 1;
            Item it;
            int flip, gray, at = 0;
            double a, b, c;
            if (sscanf(line.c_str(), "board %lf %lf %lf", &a, &b, &c) == 3 && c > 0.01 && c < 100) { ox = a; oy = b; zoom = c; continue; }
            if (sscanf(line.c_str(), "%lf %lf %lf %d %d %d %n", &it.x, &it.y, &it.k, &flip, &it.turn, &gray, &at) < 6 || !at || !(it.k > 0.001 && it.k < 1000)) continue;
            it.flip = flip; it.gray = gray; it.turn &= 3;
            it.path = theme::wide(line.substr(size_t(at)));
            it.pic = std::make_shared<win::Picture>();
            if (win::load(it.path, LONGEST, it.pic.get())) items.push_back(it);
        }
    }
    void closed() override { write(); }
    void write() {
        std::string t;
        char b[200];
        snprintf(b, sizeof b, "board %.2f %.2f %.4f\n", ox, oy, zoom);
        t = b;
        for (const Item& i : items) { snprintf(b, sizeof b, "%.2f %.2f %.4f %d %d %d ", i.x, i.y, i.k, i.flip, i.turn, i.gray); t += b + theme::utf8(i.path) + "\n"; }
        store::write_file(file(), t);
    }
    void size_of(const Item& i, double* w, double* h) const { *w = i.pic->w * i.k; *h = i.pic->h * i.k; if (i.turn & 1) std::swap(*w, *h); }
    double cx() const { return (area.left + area.right) / 2.0; }
    double cy() const { return (area.top + area.bottom) / 2.0; }
    void board(POINT p, double* x, double* y) const { *x = (p.x - cx()) / zoom + ox; *y = (p.y - cy()) / zoom + oy; }
    int item_at(POINT p) const {
        double x, y, w, h;
        board(p, &x, &y);
        for (int i = int(items.size()) - 1; i >= 0; --i) { size_of(items[size_t(i)], &w, &h); if (fabs(x - items[size_t(i)].x) * 2 < w && fabs(y - items[size_t(i)].y) * 2 < h) return i; }
        return -1;
    }
    bool color_at(POINT p, uint32_t* c) const {
        const int i = item_at(p);
        if (i < 0) return false;
        const Item& t = items[size_t(i)];
        double x, y;
        board(p, &x, &y);
        x = (x - t.x) / t.k; y = (y - t.y) / t.k;
        for (int q = 0; q < t.turn; ++q) { const double o = x; x = y; y = -o; }       // turned back
        if (t.flip) x = -x;
        const int px_ = min(t.pic->w - 1, max(0, int(x + t.pic->w / 2.0))), py_ = min(t.pic->h - 1, max(0, int(y + t.pic->h / 2.0)));
        *c = t.pic->px[size_t(py_) * size_t(t.pic->w) + size_t(px_)] & 0xffffff;
        return true;
    }
    void all_in() {
        if (items.empty()) return;
        double l = 1e9, t = 1e9, r = -1e9, b = -1e9, w, h;
        for (const Item& i : items) { size_of(i, &w, &h); l = min(l, i.x - w / 2); r = max(r, i.x + w / 2); t = min(t, i.y - h / 2); b = max(b, i.y + h / 2); }
        ox = (l + r) / 2; oy = (t + b) / 2;
        zoom = min(50.0, max(0.01, 0.96 * min((area.right - area.left) / (r - l), (area.bottom - area.top) / (b - t))));
    }
    // To the right of what is there, as high as that.
    void add(std::shared_ptr<win::Picture> p, const std::wstring& path) {
        Item i;
        i.pic = std::move(p);
        i.path = path;
        double r = 0, high = 1000, mid = 0, w, h;
        for (const Item& o : items) { size_of(o, &w, &h); if (&o == &items[0] || o.x + w / 2 > r) { r = o.x + w / 2; high = h; mid = o.y; } }
        i.k = high / i.pic->h;
        i.x = items.empty() ? 0 : r + i.pic->w * i.k / 2 + high * 0.02;
        i.y = mid;
        items.push_back(i);
        chosen = int(items.size()) - 1;
        all_in();
        write();
    }
    void files(const std::vector<std::wstring>& f) override {
        int bad = 0;
        for (auto& p : f) { auto pic = std::make_shared<win::Picture>(); if (win::load(p, LONGEST, pic.get())) add(pic, p); else ++bad; }
        said = bad ? std::to_wstring(bad) + L" 个文件不是能打开的图片。" : L"";
        again();
    }
    void paste_one() {
        auto p = std::make_shared<win::Picture>();
        if (!win::paste(self, LONGEST, p.get())) { said = L"剪贴板里没有图片。"; return; }
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t n[60];
        swprintf(n, 60, L"\\%04d%02d%02d-%02d%02d%02d-%03d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        const std::wstring path = folder() + n;
        said = win::save_png(path, p->px.data(), p->w, p->h, true) ? L"" : L"这张图没有存下来，下次打开就没有了。";
        add(p, path);
    }
    void remove(int i) {
        const std::wstring path = items[size_t(i)].path, mine = folder();
        items.erase(items.begin() + i);
        chosen = -1;
        // Pasted ones were only kept for this board.
        bool used = false;
        for (const Item& o : items) used |= o.path == path;
        if (!used && !_wcsnicmp(path.c_str(), mine.c_str(), mine.size())) DeleteFileW(path.c_str());
        write();
    }
    void take(POINT p) { uint32_t c; if (color_at(p, &c)) { host.set_color(c); said = L"前景色换成 " + theme::to_hex(c); } }
    void menu(POINT p) {
        const int i = item_at(p);
        HMENU m = CreatePopupMenu();
        if (i >= 0) {
            chosen = i;
            AppendMenuW(m, MF_STRING, 1, L"取这里的颜色\tAlt+左键");
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(m, MF_STRING | (items[size_t(i)].flip ? MF_CHECKED : 0), 2, L"左右翻转");
            AppendMenuW(m, MF_STRING, 3, L"转 90 度");
            AppendMenuW(m, MF_STRING | (items[size_t(i)].gray ? MF_CHECKED : 0), 4, L"看成灰度");
            AppendMenuW(m, MF_STRING, 5, L"放到最上面");
            AppendMenuW(m, MF_STRING, 6, L"只看这一张");
            AppendMenuW(m, MF_STRING, 7, L"拿走这张\tDelete");
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        }
        AppendMenuW(m, MF_STRING, 10, L"添加图片 ...");
        AppendMenuW(m, MF_STRING, 11, L"粘贴\tCtrl+V");
        AppendMenuW(m, MF_STRING | (items.empty() ? MF_GRAYED : 0), 12, L"看全部");
        AppendMenuW(m, MF_STRING | (items.empty() ? MF_GRAYED : 0), 13, L"全部拿走 ...");
        POINT s = p;
        ClientToScreen(self, &s);
        SetForegroundWindow(self);
        const int c = TrackPopupMenu(m, TPM_RETURNCMD, s.x, s.y, 0, self, nullptr);
        DestroyMenu(m);
        said.clear();
        switch (c) {
        case 1: take(p); break;
        case 2: items[size_t(i)].flip = !items[size_t(i)].flip; break;
        case 3: items[size_t(i)].turn = (items[size_t(i)].turn + 1) & 3; break;
        case 4: items[size_t(i)].gray = !items[size_t(i)].gray; break;
        case 5: { const Item t = items[size_t(i)]; items.erase(items.begin() + i); items.push_back(t); chosen = int(items.size()) - 1; break; }
        case 6: { double w, h; size_of(items[size_t(i)], &w, &h); ox = items[size_t(i)].x; oy = items[size_t(i)].y; zoom = 0.96 * min((area.right - area.left) / w, (area.bottom - area.top) / h); break; }
        case 7: remove(i); break;
        case 10: open_files(); break;
        case 11: paste_one(); break;
        case 12: all_in(); break;
        case 13: if (form::say(self, L"参考图", L"把 " + std::to_wstring(items.size()) + L" 张都拿走？原来的图片文件不会删。", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) while (!items.empty()) remove(int(items.size()) - 1); break;
        }
        if (c > 1 && c < 6) write();
        again();
    }
    void open_files() { std::vector<std::wstring> f; if (form::files(self, L"添加参考图", win::PICTURES, &f)) files(f); }
    void press(POINT p, Press how) override {
        last = p;
        said.clear();
        if (how == RIGHT) { menu(p); return; }
        picking = how == LEFT && (GetKeyState(VK_MENU) < 0);
        if (picking) { take(p); again(); return; }
        const int i = item_at(p);
        panning = how == MIDDLE || i < 0 || GetKeyState(VK_SPACE) < 0;
        if (!panning) held = chosen = i;
        else if (i < 0) chosen = -1;
        if (how == DOUBLE) all_in();
        again();
    }
    void drag(POINT p) override {
        const double dx = (p.x - last.x) / zoom, dy = (p.y - last.y) / zoom;
        last = p;
        if (picking) take(p);
        else if (panning) { ox -= dx; oy -= dy; }
        else if (held >= 0) { items[size_t(held)].x += dx; items[size_t(held)].y += dy; }
        again();
    }
    void lift(POINT) override { held = -1; panning = picking = false; write(); }
    void wheel(POINT p, int n) override {
        double x, y;
        board(p, &x, &y);
        const double k = pow(1.15, n);
        const int i = item_at(p);
        if (GetKeyState(VK_CONTROL) < 0 && i >= 0) {       // this one only
            Item& t = items[size_t(i)];
            if (t.k * k > 0.001 && t.k * k < 1000) { t.x = x + (t.x - x) * k; t.y = y + (t.y - y) * k; t.k *= k; }
        } else {
            const double z = min(50.0, max(0.01, zoom * k));
            ox = x + (ox - x) * zoom / z; oy = y + (oy - y) * zoom / z;
            zoom = z;
        }
        again();
    }
    bool key(WPARAM k) override {
        if (k == VK_DELETE && chosen >= 0) { remove(chosen); again(); return true; }
        if (k == 'V' && GetKeyState(VK_CONTROL) < 0) { paste_one(); again(); return true; }
        return false;
    }
    void paint(G::Graphics& g, Buffer& b) override {
        area = {0, 0, b.w, b.h - px(36)};
        G::SolidBrush floor(argb(host.look(theme::CANVAS)));
        g.FillRectangle(&floor, 0, 0, INT(area.right), INT(area.bottom));
        g.SetClip(G::Rect(0, 0, area.right, area.bottom));
        for (size_t n = 0; n < items.size(); ++n) {
            const Item& i = items[n];
            G::Bitmap p(i.pic->w, i.pic->h, i.pic->w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(i.pic->px.data()));
            const double k = zoom * i.k, sx = (i.x - ox) * zoom + cx(), sy = (i.y - oy) * zoom + cy();
            g.SetInterpolationMode(k > 3 ? G::InterpolationModeNearestNeighbor : k < 0.5 ? G::InterpolationModeHighQualityBilinear : G::InterpolationModeBilinear);
            g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
            G::Matrix m;
            m.Translate(G::REAL(sx), G::REAL(sy));
            m.Rotate(G::REAL(90 * i.turn));
            m.Scale(G::REAL(i.flip ? -k : k), G::REAL(k));
            g.SetTransform(&m);
            const G::RectF to(-G::REAL(i.pic->w) / 2, -G::REAL(i.pic->h) / 2, G::REAL(i.pic->w), G::REAL(i.pic->h));
            if (i.gray) {
                const G::ColorMatrix gray = {{{0.299f, 0.299f, 0.299f, 0, 0}, {0.587f, 0.587f, 0.587f, 0, 0}, {0.114f, 0.114f, 0.114f, 0, 0}, {0, 0, 0, 1, 0}, {0, 0, 0, 0, 1}}};
                G::ImageAttributes a;
                a.SetColorMatrix(&gray);
                g.DrawImage(&p, to, 0, 0, G::REAL(i.pic->w), G::REAL(i.pic->h), G::UnitPixel, &a);
            } else g.DrawImage(&p, to);
            g.ResetTransform();
            if (int(n) == chosen) { double w, h; size_of(i, &w, &h); G::Pen e(argb(host.look(theme::ACCENT)), G::REAL(px(2))); g.DrawRectangle(&e, G::REAL(sx - w * zoom / 2), G::REAL(sy - h * zoom / 2), G::REAL(w * zoom), G::REAL(h * zoom)); }
        }
        g.ResetClip();
        if (items.empty()) {
            const LONG mid = area.bottom / 2;
            const uint32_t on = theme::contrast(host.look(theme::CANVAS), 0x202020) > 4 ? 0x202020 : 0xf0f0f0;
            text(g, L"把图片拖进来，或者按 Ctrl+V 粘贴。", {0, mid - px(24), b.w, mid}, px(13), on);
            text(g, L"滚轮缩放，Ctrl+滚轮只缩放一张，Alt+左键取色。", {0, mid, b.w, mid + px(24)}, px(12), on);
        }
        int x = px(8);
        const int y = b.h - px(31);
        x = row(g, x, y, L"添加", [this] { open_files(); });
        x = row(g, x, y, L"粘贴", [this] { paste_one(); });
        x = row(g, x, y, L"看全部", [this] { all_in(); }, false, !items.empty());
        text(g, said, {x + px(4), y, b.w - px(6), y + px(26)}, px(12), soft(), 0);
    }
};
}  // namespace
win::Window& extras::refs() { static Refs w; return w; }
