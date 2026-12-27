#include <math.h>
#include <memory>
#include "board.h"
#include "bridge.h"
#include "core/clay.h"
#include "edits.h"
#include "extras.h"
#include "form.h"
#include "stage.h"
#include "store.h"

// A lump of clay beside the canvas: shaped, painted, lit, and put on the canvas as a layer.
namespace {
using namespace tools;
namespace G = Gdiplus;
using clay::V;
const wchar_t VIEW[] = L"Sai2PluginClayView";
constexpr long long LARGEST = 800ll << 20;     // bytes of a file that is opened
constexpr UINT_PTR BEGIN = 1, KEEP = 2;
constexpr UINT CANVAS = WM_APP + 1;             // to the picture: how large SAI2's canvas is
const wchar_t* const TOOLS_[] = {L"堆", L"膨胀", L"捏", L"抓", L"抹平", L"压平", L"刻线", L"上色"};
const icon::Id ICONS_[] = {icon::HEAP, icon::SWELL, icon::PINCH, icon::GRAB, icon::SMOOTH, icon::FLATTEN, icon::CREASE, icon::OIL};
const wchar_t* const SHAPES_[] = {L"球", L"方块", L"圆柱", L"人头"};
const wchar_t KINDS[] = L"3D 工程和模型 (*.clay;*.obj)\0*.clay;*.obj\0\0";

class Sculpt : public win::Window {
public:
    Sculpt() : Window(L"Sai2PluginSculpt", L"3D", ToolSettings::SCULPT, 980, 740, 760, 640) {}
private:
    HWND pic = nullptr;                 // the picture; the graphics card draws in it
    stage::Stage stage;
    clay::Work w;
    stage::View view;
    bool had = false, broken = false;   // there is clay; no card will draw it
    ULONGLONG tried = 0;
    int vw = 0, vh = 0, cw = 0, ch = 0; // the picture, SAI2's canvas
    int tool = clay::HEAP;
    bool mirror = true, invert = false, lamp = false;
    float size = 0.55f, strength = 0.5f, dense = 0.35f, lens = 0.2f;     // sliders, 0..1
    std::wstring said, path;
    uint32_t shown = 0;                 // the colour the button shows
    unsigned kept = 0;                  // the count that was saved last

    // what the hand is doing
    enum Doing { NOTHING, BRUSH, HOLD, TURN, SHIFT_, LIGHT } doing = NOTHING;
    clay::Brush brush;
    POINT last{}, down{};
    float pressed = 1;
    double left = 0;                    // way to the next drop
    V held;
    float held_far = 1;
    bool moved = false, right = false, pen = false;
    struct Slide { RECT r; float* v; };
    std::vector<Slide> slides;
    float* sliding = nullptr;
    RECT slide_at{};

    float pixels() const { return float(px(6)) * powf(45.0f, size); }           // the brush's radius
    int detail() const { return int(60 * powf(7.0f, dense) + 0.5f); }

    // ---- opening and keeping
    static LRESULT CALLBACK view_proc(HWND h, UINT m, WPARAM a, LPARAM b);
    void opened() override {
        WNDCLASSW c{};
        c.style = CS_DBLCLKS;
        c.lpfnWndProc = view_proc;
        c.hInstance = module_;
        c.lpszClassName = VIEW;
        RegisterClassW(&c);
        doing = NOTHING;
        said.clear();
        broken = false;
        SetTimer(self, BEGIN, 10, nullptr);
        SetTimer(self, KEEP, 20000, nullptr);
    }
    void closed() override {
        if (doing != NOTHING) w.end();
        doing = NOTHING;
        pen = false;
        keep();
        pic = nullptr;
        vw = vh = 0;
    }
    std::wstring place() const {
        const std::wstring f = store::folder();
        if (f.empty()) return f;
        CreateDirectoryW((f + L"\\3d").c_str(), nullptr);
        return f + L"\\3d\\last.clay";
    }
    void keep() {                       // so that nothing is lost, whatever happens to SAI2
        if (!had || kept == w.count || doing != NOTHING) return;
        const std::wstring p = place();
        if (!p.empty() && store::write_file(p, clay::save(w.m, view.look))) kept = w.count;
    }
    void begin() {
        if (!had) {
            std::string d;
            clay::Mesh m;
            const std::wstring p = place();
            if (!p.empty() && store::read_file(p, &d, LARGEST) && clay::load(d, &m, &view.look)) said = L"接着上次的。";
            else clay::make(clay::BALL, detail(), &m);
            w.start(std::move(m));
            kept = w.count;
            had = true;
            lens = min(1.0f, max(0.0f, log2f(view.look.lens / 24) / 3));
        }
        pic = CreateWindowExW(0, VIEW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 8, 8, self, nullptr, module_, nullptr);
        SetWindowLongPtrW(pic, GWLP_USERDATA, LONG_PTR(this));
        broken = !pic || !stage.open(pic);
        w.all_stale = true;
        ask_canvas();
        again();
    }
    void tick(UINT_PTR id) override {
        if (id == BEGIN) { KillTimer(self, BEGIN); begin(); }
        if (id == KEEP) keep();
    }
    void ask_canvas() {
        HWND to = pic;
        bridge::post([to] { int a = 0, b = 0; if (!edits::canvas_size(&a, &b)) a = b = 0; PostMessageW(to, CANVAS, WPARAM(a), b); });
    }
    void redraw() {
        if (!pic || broken || vw < 8 || vh < 8) return;
        if (stage.lost() && GetTickCount64() - tried > 3000) {      // the driver was changed, or fell over
            tried = GetTickCount64();
            stage.close();
            broken = !stage.open(pic);
            w.all_stale = true;
            if (broken) { again(); return; }
        }
        view.back = view.style == stage::LINES ? 0xf6f5f2 : back();         // lines are for white paper
        view.lamp = lamp || doing == LIGHT;
        view.mirror = mirror;
        view.look.lens = 24 * powf(8.0f, lens);
        view.frame = {};
        if (cw > 0 && ch > 0) {
            const double k = min((vw - 2 * px(14)) / double(cw), (vh - 2 * px(14)) / double(ch));
            const int fw = max(1, int(cw * k)), fh = max(1, int(ch * k));
            view.frame = {(vw - fw) / 2, (vh - fh) / 2, (vw - fw) / 2 + fw, (vh - fh) / 2 + fh};
        }
        stage.update(w);
        stage.show(view, vw, vh);
    }

    // ---- the hand on the picture
    void eye(POINT p, V* from, V* way) const { stage::Camera(view.look).ray(float(p.x - vw / 2.0) / (vh / 2.0f), float(vh / 2.0 - p.y) / (vh / 2.0f), from, way); }
    bool at(POINT p, clay::Hit* h) const { V from, way; eye(p, &from, &way); return w.m.hit(from, way, h); }
    float far_of(V p) const { const stage::Camera c(view.look); return max(0.05f, c.distance - c.to_eye(p).z) * c.half / (float(vh) / 2); }      // how long a pixel is there
    void drop(POINT p, float hard) {
        clay::Hit h;
        if (!at(p, &h)) return;
        brush.radius = pixels() * far_of(h.at);
        brush.strength = strength * hard;
        if (brush.strength > 0.002f) w.dab(brush, h.at);
        view.at = h.at; view.normal = h.normal; view.radius = brush.radius;
    }
    void begin_hand(POINT p, int button, bool shift, bool ctrl, float hard) {   // button 0 left, 1 right, 2 middle
        SetFocus(self);
        if (doing != NOTHING) end_hand(p);
        last = down = p;
        moved = false;
        right = button == 1;
        pressed = hard;
        clay::Hit h;
        const bool on = at(p, &h);
        if (GetKeyState(VK_SPACE) < 0 || button == 2) doing = SHIFT_;
        else if (button == 0 && lamp) doing = LIGHT;
        else if (button == 1 || !on) doing = TURN;
        else {
            brush.tool = shift ? int(clay::SMOOTH) : tool;
            brush.invert = invert != ctrl;
            brush.mirror = mirror;
            brush.color = host.color();
            brush.radius = pixels() * far_of(h.at);
            if (brush.tool == clay::PAINT && view.style != stage::COLOR) { view.style = stage::COLOR; again(); }
            w.begin();
            if (brush.tool == clay::GRAB) { doing = HOLD; held = h.at; held_far = far_of(h.at); w.hold(brush, h.at); }
            else { doing = BRUSH; left = 0; along(p, hard, true); }
        }
        view.ring = doing == BRUSH || doing == HOLD;
        redraw();
    }
    void along(POINT p, float hard, bool first = false) {
        const double dx = p.x - last.x, dy = p.y - last.y, l = sqrt(dx * dx + dy * dy), gap = max(1.0, double(pixels()) * clay::GAP);
        const ULONGLONG t0 = GetTickCount64();
        if (first) { drop(p, hard); left = gap; pressed = hard; return; }
        double s = left;
        for (; s <= l; s += gap) {
            const double k = s / l;
            if (GetTickCount64() - t0 > 60) continue;       // a very fine model: rather a few drops too few than a hand that hangs
            drop({LONG(lround(last.x + dx * k)), LONG(lround(last.y + dy * k))}, float(pressed + (hard - pressed) * k));
        }
        left = s - l;
        last = p;
        pressed = hard;
    }
    void move_hand(POINT p, float hard) {
        const float dx = float(p.x - last.x), dy = float(p.y - last.y);
        if (abs(p.x - down.x) + abs(p.y - down.y) > px(3)) moved = true;
        switch (doing) {
        case BRUSH: along(p, hard); break;
        case HOLD: {
            const stage::Camera c(view.look);
            const V by = c.from_eye({float(p.x - down.x) * held_far, float(down.y - p.y) * held_far, 0});
            w.drag(by);
            view.at = held + by;
            last = p;
            break;
        }
        case TURN: if (moved) stage::turn(&view.look, dx * 0.009f, dy * 0.009f); last = p; break;
        case SHIFT_: view.look.x += dx / (float(vh) / 2); view.look.y -= dy / (float(vh) / 2); last = p; break;
        case LIGHT: {                                       // like turning a ball that has the lamp on it
            V l = clay::unit({view.look.light[0], view.look.light[1], view.look.light[2]});
            const float a = dx * 0.009f, b = dy * 0.009f;
            l = {l.x * cosf(a) + l.z * sinf(a), l.y, l.z * cosf(a) - l.x * sinf(a)};
            l = {l.x, l.y * cosf(b) - l.z * sinf(b), l.z * cosf(b) + l.y * sinf(b)};
            view.look.light[0] = l.x; view.look.light[1] = l.y; view.look.light[2] = l.z;
            last = p;
            break;
        }
        default: {
            clay::Hit h;
            const bool had_ = view.ring;
            view.ring = !lamp && at(p, &h);
            if (view.ring) { view.at = h.at; view.normal = h.normal; view.radius = pixels() * far_of(h.at); }
            else if (!had_) return;
        }
        }
        redraw();
    }
    void end_hand(POINT p) {
        const Doing was = doing;
        doing = NOTHING;
        if (was == BRUSH || was == HOLD) { w.end(); again(); }
        if (was == TURN && !moved && right) { clay::Hit h; if (at(p, &h)) { host.set_color(h.color); again(); } }       // as in SAI2: the right button takes the colour
        redraw();
    }
    void zoom(POINT p, float by) {
        const float was = view.look.zoom, now = min(20.0f, max(0.3f, was * by)), u = float(p.x - vw / 2.0) / (vh / 2.0f), v = float(vh / 2.0 - p.y) / (vh / 2.0f);
        view.look.x = u - (u - view.look.x) * now / was;
        view.look.y = v - (v - view.look.y) * now / was;
        view.look.zoom = now;
        redraw();
    }

    // ---- what the buttons do
    void fresh(int shape) {
        clay::Mesh m;
        clay::make(shape, shape == clay::HEAD ? max(200, detail()) : detail(), &m);       // a face needs more
        w.replace(std::move(m));
        said = L"";
        redraw();
    }
    void choose_shape(const RECT& r) {
        static const icon::Id ICONS[] = {icon::SPHERE, icon::CUBE, icon::CYLINDER, icon::HEAD};
        board::Part all{board::Part::TILES};
        for (int i = 0; i < clay::SHAPES; ++i) all.items.push_back({i + 1, ICONS[i], SHAPES_[i]});
        const int c = board::pick_under(self, r, {all});
        if (c) fresh(c - 1);
    }
    void open_file(const std::wstring& p) {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        std::string d;
        clay::Mesh m;
        clay::Look l = view.look;
        int holes = 0;
        if (!store::read_file(p, &d, LARGEST)) { said = L"这个文件打不开，或者太大了（最多 800 MB）。"; return; }
        const bool own = clay::load(d, &m, &l);
        if (!own && !clay::read_obj(d, &m, &holes)) { said = L"看不懂这个文件，或者它太大了（最多四百万个三角形）。"; return; }
        w.replace(std::move(m));
        if (own) { view.look = l; lens = min(1.0f, max(0.0f, log2f(l.lens / 24) / 3)); path = p; }
        said = holes ? L"打开了，补上了 " + std::to_wstring(holes) + L" 个洞。" : std::wstring(L"打开了。");
        redraw();
    }
    void open_() { std::wstring p; if (form::file(self, false, L"打开 3D 工程或模型", KINDS, L"clay", &p)) open_file(p); }
    void save_() {
        std::wstring p = path.empty() ? std::wstring(L"我的模型.clay") : path;
        if (!form::file(self, true, L"存 3D 工程", L"3D 工程 (*.clay)\0*.clay\0\0", L"clay", &p)) return;
        if (store::write_file(p, clay::save(w.m, view.look))) { path = p; said = L"存好了。"; } else said = L"没有存成功。";
    }
    void export_() {
        std::wstring p = L"我的模型.obj";
        if (!form::file(self, true, L"导出模型", L"OBJ 模型 (*.obj)\0*.obj\0\0", L"obj", &p)) return;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        said = store::write_file(p, clay::write_obj(w.m)) ? L"导出好了。" : L"没有导出成功。";
    }
    void anew() {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        clay::Mesh m;
        const clay::Why why = clay::remesh(w.m, detail(), &m);
        if (why == clay::FINE) { w.replace(std::move(m)); said = L"重新布好了。"; }
        else said = why == clay::TOO_FINE ? L"太密了，把密度调低一点。" : L"没有东西可以布线。";
        redraw();
    }
    void place_it() {
        if (cw < 1 || ch < 1) { said = L"SAI2 里还没有打开画布。"; ask_canvas(); return; }
        if (!IsWindowEnabled(host.owner)) { said = L"SAI2 正开着一个对话框，先把它关掉。"; return; }
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        redraw();
        auto px_ = std::make_shared<std::vector<uint16_t>>();
        const int a = cw, b = ch;
        if (!stage.picture(view, vw, vh, view.frame, a, b, px_.get())) { said = L"显卡没有画出来，再试一次。"; return; }
        static const wchar_t* const NAME[] = {L"3D 灰模", L"3D 线条", L"3D 颜色"};
        const wchar_t* name = NAME[view.style];
        auto ok = std::make_shared<bool>(false);
        const bool ran = bridge::run([=] { *ok = edits::new_layer(name, *px_, a, b); }, 30000);
        said = ran && *ok ? L"放进画布了。" : L"现在放不进去：SAI2 正忙，或者画布换了。";
        ask_canvas();
    }
    void step(bool back_) { if (back_ ? w.undo() : w.redo()) { said.clear(); redraw(); } again(); }
    void from_side(float yaw, float pitch) { stage::side(&view.look, yaw, pitch); view.look.x = view.look.y = 0; redraw(); }
    void files(const std::vector<std::wstring>& f) override { if (!f.empty()) open_file(f[0]); again(); }
    bool key(WPARAM k) override {
        const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
        if (ctrl && k == 'Z') { step(!shift); return true; }
        if (ctrl && k == 'Y') { step(false); return true; }
        if (ctrl && k == 'S') { save_(); again(); return true; }
        if (ctrl) return false;
        if (k >= '1' && k < '1' + clay::TOOLS) { tool = int(k - '1'); again(); return true; }
        if (k == VK_OEM_4) { size = max(0.0f, size - 0.04f); again(); return true; }
        if (k == VK_OEM_6) { size = min(1.0f, size + 0.04f); again(); return true; }
        if (k == 'X') { mirror = !mirror; again(); redraw(); return true; }
        if (k == 'F') { from_side(0, 0); view.look.zoom = 1; redraw(); return true; }
        if (k == 'L') { lamp = !lamp; again(); redraw(); return true; }
        return k == VK_ESCAPE || k == VK_SPACE;             // Esc does not put the work away
    }
    void press(POINT p, Press how) override {
        if (how == RIGHT || how == MIDDLE) return;
        for (const Slide& s : slides) if (PtInRect(&s.r, p)) { sliding = s.v; slide_at = s.r; drag(p); return; }
    }
    void drag(POINT p) override {
        if (!sliding) return;
        *sliding = min(1.0f, max(0.0f, float(p.x - slide_at.left - px(7)) / float(max(1L, slide_at.right - slide_at.left - px(14)))));
        if (sliding == &lens) redraw();
        again();
    }
    void lift(POINT) override { sliding = nullptr; }

    void slider(G::Graphics& g, const RECT& r, const std::wstring& name, const std::wstring& value, float* v) {
        const int mid = r.bottom - px(11), x0 = r.left + px(7), x1 = r.right - px(7), x = x0 + int(float(x1 - x0) * *v);
        text(g, name, {r.left, r.top, r.right, r.top + px(18)}, px(12), soft(), 0);
        text(g, value, {r.left, r.top, r.right, r.top + px(18)}, px(12), ink(), 2);
        G::SolidBrush line(argb(host.look(theme::BORDER))), done(argb(soft())), knob(argb(ink()));
        g.FillRectangle(&line, x0, mid - px(1), x1 - x0, px(3));
        g.FillRectangle(&done, x0, mid - px(1), x - x0, px(3));
        g.FillEllipse(&knob, x - px(6), mid - px(6) + px(1) / 2, px(12), px(12));
        slides.push_back({r, v});
    }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10), rail = px(108), top = px(44), low = px(74);
        slides.clear();
        // along the top: files, undo, new triangles
        int x = m;
        const int y = px(9);
        const int x0 = x;
        x = row(g, x, y, icon::PLUS, L"新的", [this, x0] { choose_shape({x0, px(9), x0 + px(60), px(35)}); });
        x = row(g, x, y, icon::OPEN, L"打开", [this] { open_(); });
        x = row(g, x, y, icon::SAVE, L"存工程", [this] { save_(); });
        x = row(g, x, y, icon::EXPORT, L"导出 OBJ", [this] { export_(); }) + px(10);
        x = row(g, x, y, icon::UNDO, L"撤销", [this] { step(true); }, false, w.can_undo());
        x = row(g, x, y, icon::REDO, L"重做", [this] { step(false); }, false, w.can_redo()) + px(10);
        x = row(g, x, y, icon::MESH, L"重新布线", [this] { anew(); });
        slider(g, {x, px(4), min(x + px(170), b.w - m), px(40)}, L"密度", std::to_wstring(detail()), &dense);

        // down the side: the hand
        int yy = top + px(4);
        for (int i = 0; i < clay::TOOLS; ++i, yy += px(30)) labeled(g, {m, yy, m + rail - px(12), yy + px(27)}, ICONS_[i], TOOLS_[i], [this, i] { tool = i; lamp = false; if (i == clay::PAINT) view.style = stage::COLOR; redraw(); }, tool == i && !lamp);
        yy += px(6);
        const RECT wide{m, 0, m + rail - px(12), 0};
        auto slot = [&](int high) { const RECT r{wide.left, yy, wide.right, yy + px(high)}; yy += px(high + 4); return r; };
        slider(g, slot(38), L"大小", std::to_wstring(int(pixels() * 96 / float(px(96)) + 0.5f)), &size);
        slider(g, slot(38), L"力度", std::to_wstring(int(strength * 100 + 0.5f)), &strength);
        labeled(g, slot(26), icon::MIRROR, L"对称", [this] { mirror = !mirror; redraw(); }, mirror);
        labeled(g, slot(26), icon::NEGATE, L"反向", [this] { invert = !invert; }, invert);
        const RECT c = slot(26);
        shown = host.color();
        G::SolidBrush now(argb(shown));
        G::Pen edge(argb(host.look(theme::BORDER)));
        g.FillRectangle(&now, c.left, c.top, px(26), c.bottom - c.top);
        g.DrawRectangle(&edge, INT(c.left), INT(c.top), px(26), INT(c.bottom - c.top - 1));
        button(g, {c.left + px(30), c.top, c.right, c.bottom}, icon::FILL, L"涂满", [this] { w.fill(host.color()); view.style = stage::COLOR; redraw(); });

        // the picture
        const RECT at_{m + rail, top, b.w - m, b.h - low};
        const int nw = int(at_.right - at_.left), nh = int(at_.bottom - at_.top);
        if (pic && !broken) {
            if (nw != vw || nh != vh) { vw = nw; vh = nh; SetWindowPos(pic, nullptr, at_.left, at_.top, vw, vh, SWP_NOZORDER | SWP_NOACTIVATE); }
            redraw();
        } else {
            if (pic) ShowWindow(pic, SW_HIDE);
            text(g, broken ? L"显卡画面打不开。更新一下显卡驱动再试。" : L"正在准备 ...", at_, px(13), soft());
        }

        // along the bottom: how it looks, and onto the canvas
        const std::wstring many = L"三角形 " + (w.m.tri.size() < 30000 ? std::to_wstring(w.m.tri.size() / 3) : std::to_wstring(w.m.tri.size() / 30000) + L" 万");
        text(g, said, {m + rail + px(32), b.h - low + px(4), b.w - m - px(110), b.h - low + px(24)}, px(12), soft(), 0);
        help(g, m + rail, b.h - low + px(3), L"拖空白处转，滚轮放大，空格拖动平移\nShift 抹平，Ctrl 反向，右键拖动也能转\n[ ] 改大小，X 对称，F 回正面，L 灯光");
        text(g, many, {b.w - m - px(110), b.h - low + px(4), b.w - m, b.h - low + px(24)}, px(12), soft(), 2);
        x = m; const int by = b.h - px(38);
        static const wchar_t* const LOOKS[] = {L"灰模", L"线条", L"颜色"};
        for (int i = 0; i < stage::STYLES; ++i) x = row(g, x, by, LOOKS[i], [this, i] { view.style = i; redraw(); }, view.style == i);
        x += px(8);
        x = row(g, x, by, icon::LAMP, L"灯光", [this] { lamp = !lamp; said.clear(); redraw(); }, lamp) + px(8);
        static const struct { const wchar_t* n; float a, b; } SIDES[] = {{L"正", 0, 0}, {L"侧", -1.5708f, 0}, {L"背", 3.14159f, 0}, {L"上", 0, 1.5708f}, {L"3/4", -0.7f, 0.12f}};
        for (const auto& s : SIDES) x = row(g, x, by, s.n, [this, s] { from_side(s.a, s.b); }) - px(2);
        x += px(8);
        slider(g, {x, b.h - px(43), x + px(110), b.h - px(7)}, L"镜头", std::to_wstring(int(24 * powf(8.0f, lens) + 0.5f)) + L" mm", &lens);
        labeled(g, {b.w - m - px(112), by, b.w - m, by + px(26)}, icon::PLACE, L"放进画布", [this] { place_it(); }, true, !broken);
    }

    LRESULT message(HWND h, UINT m, WPARAM a, LPARAM b) {
        const POINT p{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
        switch (m) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: ValidateRect(h, nullptr); redraw(); return 0;
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(doing == TURN || doing == SHIFT_ ? IDC_SIZEALL : IDC_CROSS))); return TRUE;
        case CANVAS: if (int(a) != cw || int(b) != ch) { cw = int(a); ch = int(b); redraw(); } return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_MBUTTONDOWN:
            SetCapture(h);
            begin_hand(p, m == WM_MBUTTONDOWN ? 2 : m == WM_RBUTTONDOWN || m == WM_RBUTTONDBLCLK, a & MK_SHIFT, a & MK_CONTROL, 1);
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            if (doing == NOTHING && GetTickCount64() - asked > 1500) { asked = GetTickCount64(); ask_canvas(); if (host.color() != shown) again(); }
            move_hand(p, 1);
            return 0;
        }
        case WM_MOUSELEAVE: if (doing == NOTHING && view.ring) { view.ring = false; redraw(); } return 0;
        case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: if (doing != NOTHING) { end_hand(p); ReleaseCapture(); } return 0;
        case WM_CAPTURECHANGED: if (doing != NOTHING && !pen) end_hand(last); return 0;
        case WM_MOUSEWHEEL: { POINT q = p; ScreenToClient(h, &q); zoom(q, powf(1.15f, float(GET_WHEEL_DELTA_WPARAM(a)) / WHEEL_DELTA)); return 0; }
        case WM_POINTERDOWN: case WM_POINTERUPDATE: case WM_POINTERUP: case WM_POINTERLEAVE: case WM_POINTERCAPTURECHANGED: {
            POINTER_INPUT_TYPE kind = PT_POINTER;
            POINTER_PEN_INFO i{};
            if (!GetPointerType(GET_POINTERID_WPARAM(a), &kind) || kind != PT_PEN) break;       // fingers go on as a mouse
            if (m == WM_POINTERCAPTURECHANGED || m == WM_POINTERLEAVE) {       // taken away without being lifted
                if (pen) { pen = false; if (doing != NOTHING) end_hand(last); }
                if (view.ring) { view.ring = false; redraw(); }
                return 0;
            }
            if (!GetPointerPenInfo(GET_POINTERID_WPARAM(a), &i)) break;
            POINT q = p;
            ScreenToClient(h, &q);
            const bool touch = i.pointerInfo.pointerFlags & POINTER_FLAG_INCONTACT, knows = i.penMask & PEN_MASK_PRESSURE;
            const float hard = knows ? powf(float(i.pressure) / 1024, 1.3f) : 1;
            const bool rubber = i.penFlags & (PEN_FLAG_INVERTED | PEN_FLAG_ERASER), side = i.penFlags & PEN_FLAG_BARREL;
            if (m == WM_POINTERDOWN) {
                SetForegroundWindow(self);
                pen = true;
                begin_hand(q, side ? 1 : 0, rubber || GetKeyState(VK_SHIFT) < 0, GetKeyState(VK_CONTROL) < 0, hard);        // the other end of the pen smooths
            } else if (m == WM_POINTERUP) { if (pen) { pen = false; end_hand(q); } }
            else if (pen == touch) move_hand(q, hard);
            return 0;
        }
        case WM_TABLET_QUERY: return 0x1 | 0x10000 | 0x100;         // no press-and-hold, no flicks, no rings
        case WM_DESTROY: stage.close(); return 0;
        }
        return DefWindowProcW(h, m, a, b);
    }
    ULONGLONG asked = 0;
    static constexpr UINT WM_TABLET_QUERY = 0x02cc;
};
LRESULT CALLBACK Sculpt::view_proc(HWND h, UINT m, WPARAM a, LPARAM b) {
    auto* me = reinterpret_cast<Sculpt*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    return me ? me->message(h, m, a, b) : DefWindowProcW(h, m, a, b);
}
}  // namespace
win::Window& extras::sculpt() { static Sculpt w; return w; }
void extras::sculpt_unload() { UnregisterClassW(VIEW, tools::module_); }
