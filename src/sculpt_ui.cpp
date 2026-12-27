#include <math.h>
#include <memory>
#include "board.h"
#include "bridge.h"
#include "cels.h"
#include "core/clay.h"
#include "core/model_in.h"
#include "edits.h"
#include "extras.h"
#include "form.h"
#include "onto.h"
#include "stage.h"
#include "store.h"
#include "view.h"

// A lump of clay beside the canvas: shaped, painted, lit, and put on the canvas as a layer.
namespace {
using namespace tools;
namespace G = Gdiplus;
using clay::V;
const wchar_t VIEW[] = L"Sai2PluginClayView";
constexpr long long LARGEST = 800ll << 20;     // bytes of a file that is opened
constexpr UINT_PTR BEGIN = 1, KEEP = 2;
constexpr UINT CANVAS = WM_APP + 1, NUMBER = WM_APP + 2;             // to the picture: how large SAI2's canvas is
enum Own { MOVE = clay::TOOLS, TUBES, SPIN, CUTS, HANDS };
struct Name { icon::Id icon; const wchar_t* name; };
const Name TILES[] = {{icon::HEAP, L"堆"}, {icon::SWELL, L"膨胀"}, {icon::PINCH, L"捏"}, {icon::GRAB, L"抓"}, {icon::SMOOTH, L"抹平"}, {icon::FLATTEN, L"压平"}, {icon::CREASE, L"刻线"}, {icon::OIL, L"上色"}, {icon::PULL, L"拉长"}, {icon::MASK, L"遮罩"}, {icon::MOVE, L"移动"}, {icon::TUBE, L"管子"}, {icon::LATHE, L"陶轮"}, {icon::CUT, L"剪切"}};
const Name SHAPES_[] = {{icon::SPHERE, L"球"}, {icon::CUBE, L"方块"}, {icon::CYLINDER, L"圆柱"}, {icon::HEAD, L"人头"}, {icon::FACE, L"漫画头"}, {icon::CONE, L"圆锥"}, {icon::RING, L"圆环"}, {icon::PILL, L"胶囊"}, {icon::PLATE, L"平板"}};
const wchar_t KINDS[] = L"3D 工程和模型 (*.clay;*.obj;*.fbx;*.glb;*.gltf;*.stl;*.ply)\0*.clay;*.obj;*.fbx;*.glb;*.gltf;*.stl;*.ply\0\0";
Name kind_of(int k) {
    if (k >= 0 && k < clay::SHAPES) return SHAPES_[k];
    return k == clay::TUBE ? Name{icon::TUBE, L"管子"} : k == clay::LATHE ? Name{icon::LATHE, L"陶轮"} : k == clay::SHELL ? Name{icon::SHELL, L"外壳"} : Name{icon::BOX, L"模型"};
}
enum Handle { NONE, FREE, MOVE_X, MOVE_Y, MOVE_Z, TURN_X, TURN_Y, TURN_Z, TURN_V, GROW, GROW_X, GROW_Y, GROW_Z };
float wrap(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }

class Sculpt : public win::Window {
public:
    Sculpt() : Window(L"Sai2PluginSculpt", L"3D", ToolSettings::SCULPT, 1140, 820, 940, 760) {}
private:
    HWND pic = nullptr;                 // the picture; the graphics card draws in it
    stage::Stage stage;
    clay::Work w;
    stage::View view;
    bool had = false, broken = false;   // there is clay; no card will draw it
    ULONGLONG tried = 0;
    int vw = 0, vh = 0, cw = 0, ch = 0; // the picture, SAI2's canvas
    int tool = clay::HEAP;
    bool mirror = true, invert = false, lamp = false, taper = true, apart = false, onto = false;
    float size = 0.55f, strength = 0.5f, dense = 0.35f, lens = 0.2f, thick = 0.35f;
    float edge_ = 0.5f, soft_ = 0, dark_ = 0.45f, weight_ = 0.5f, inner_ = 0.5f;
    std::wstring said, path;
    uint32_t shown = 0;                 // the colour the button shows
    unsigned kept = 0;                  // the count that was saved last

    // what the hand is doing
    enum Doing { NOTHING, BRUSH, HOLD, TURN, SHIFT_, LIGHT, POSE, STROKE, NODE } doing = NOTHING;
    clay::Brush brush;
    POINT last{}, down{};
    float pressed = 1;
    double left = 0;                    // way to the next drop
    V held;
    float held_far = 1;
    int handle = NONE, hot = NONE, node = -1;
    clay::Motion motion;
    float turned = 0, turned_at = 0, base = 0;
    std::vector<clay::Node> path_;
    const clay::Matrix FLIP{{-1, 0, 0, 0, 1, 0, 0, 0, 1}, {}};
    std::vector<POINT> trail;
    float path_depth = 0;
    V heart;
    bool has_heart = false;
    unsigned heart_count = ~0u;
    int heart_part = -1, scroll = 0;
    RECT list{};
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
        const ToolSettings& t = *settings;
        view.style = t.clay_style; view.inked = t.clay_ink; view.cast = t.clay_cast; view.shade = uint32_t(t.clay_shade);
        edge_ = float(t.clay_edge) / 100; soft_ = float(t.clay_soft) / 100; dark_ = float(t.clay_dark) / 100; weight_ = float(t.clay_weight) / 100; inner_ = float(t.clay_inner) / 100;
        SetTimer(self, BEGIN, 10, nullptr);
        SetTimer(self, KEEP, 20000, nullptr);
    }
    void closed() override {
        if (doing != NOTHING) w.end();
        doing = NOTHING;
        pen = false;
        keep_look();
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
    void keep_look() {
        ToolSettings& t = *settings;
        t.clay_style = view.style; t.clay_ink = view.inked; t.clay_cast = view.cast; t.clay_shade = int(view.shade);
        t.clay_edge = int(edge_ * 100 + 0.5f); t.clay_soft = int(soft_ * 100 + 0.5f); t.clay_dark = int(dark_ * 100 + 0.5f); t.clay_weight = int(weight_ * 100 + 0.5f); t.clay_inner = int(inner_ * 100 + 0.5f);
        store::save_tools(t);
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
        bridge::post([to] { cels::lift(); int a = 0, b = 0; if (!edits::canvas_size(&a, &b)) a = b = 0; PostMessageW(to, CANVAS, WPARAM(a), b); PostMessageW(to, NUMBER, WPARAM(edits::model_number()), 0); });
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
        view.edge = (edge_ - 0.5f) * 1.7f; view.soft = soft_; view.dark = dark_; view.weight = 0.4f * powf(6.25f, weight_); view.inner = inner_;
        view.behind = onto;
        view.ranges.clear();
        uint32_t c0 = 0;
        for (size_t k = 0; k < w.m.parts.size(); ++k) { const clay::Part& q = w.m.parts[k]; if (q.shown && q.corners) view.ranges.push_back({c0, q.corners, int(k)}); c0 += q.corners; }
        view.ranges.push_back({0, 0, 0});
        overlay();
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
    // ---- the handles that move, turn and scale a part
    bool screen(V p, G::PointF* o) const { return stage::Camera(view.look).where(p, vw, vh, &o->X, &o->Y); }
    static V axis_of(int i) { return {float(i == 0), float(i == 1), float(i == 2)}; }
    bool find_heart() {
        if (heart_count != w.count || heart_part != w.active) { heart_count = w.count; heart_part = w.active; has_heart = w.active < int(w.m.parts.size()) && w.m.parts[size_t(w.active)].shown && w.middle(&heart); }
        return has_heart;
    }
    template <class F> void handles(V at, F f) const {
        const stage::Camera c(view.look);
        const float L = float(px(78)) * far_of(at);
        const V eye = c.from_eye({0, 0, c.distance}) - at, look = clay::unit(eye);
        std::vector<G::PointF> line;
        auto add = [&](V p) { G::PointF q; if (screen(p, &q)) line.push_back(q); };
        const V right_ = c.from_eye({1, 0, 0}), up = c.from_eye({0, 1, 0});
        for (int i = 0; i < 3; ++i) {
            const V a = axis_of(i), u = axis_of((i + 1) % 3), v = axis_of((i + 2) % 3);
            for (int back_ = 1; back_ >= 0; --back_) {
                line.clear();
                for (int k = 0; k <= 72; ++k) {
                    const float t = 6.2831853f * float(k) / 72;
                    const V d = u * cosf(t) + v * sinf(t);
                    if ((clay::dot(d, look) < -0.02f) != (back_ == 1)) { if (line.size() > 1) f(TURN_X + i, line, back_ == 1); line.clear(); continue; }
                    add(at + d * L);
                }
                if (line.size() > 1) f(TURN_X + i, line, back_ == 1);
            }
            line.clear(); add(at + a * (L * 0.16f)); add(at + a * (L * 1.42f)); f(MOVE_X + i, line, false);
            line.clear(); add(at - a * (L * 0.16f)); add(at - a * (L * 1.18f)); f(GROW_X + i, line, false);
        }
        line.clear(); for (int k = 0; k <= 72; ++k) { const float t = 6.2831853f * float(k) / 72; add(at + (right_ * cosf(t) + up * sinf(t)) * (L * 1.7f)); } f(TURN_V, line, false);
        line.clear(); add(at + (right_ + up) * (L * 1.7f * 0.7071f)); f(GROW, line, false);
        line.clear(); add(at); f(FREE, line, false);
    }
    static float gap_to(const std::vector<G::PointF>& l, POINT p) {
        float best = 1e9f;
        const float x = float(p.x), y = float(p.y);
        if (l.size() == 1) return hypotf(l[0].X - x, l[0].Y - y);
        for (size_t i = 0; i + 1 < l.size(); ++i) {
            const float dx = l[i + 1].X - l[i].X, dy = l[i + 1].Y - l[i].Y, q = dx * dx + dy * dy, t = q > 0 ? min(1.0f, max(0.0f, ((x - l[i].X) * dx + (y - l[i].Y) * dy) / q)) : 0;
            best = min(best, hypotf(l[i].X + dx * t - x, l[i].Y + dy * t - y));
        }
        return best;
    }
    int handle_at(POINT p) {
        if (tool != MOVE || lamp || !find_heart()) return NONE;
        int best = NONE;
        float least = 1;
        handles(heart, [&](int id, const std::vector<G::PointF>& l, bool back_) {
            if (back_ || l.empty()) return;
            const float reach = float(px(id == FREE || id == GROW ? 11 : 7)), d = id >= GROW_X || (id >= MOVE_X && id <= MOVE_Z) ? min(gap_to(l, p), hypotf(l.back().X - float(p.x), l.back().Y - float(p.y)) * 0.6f) : gap_to(l, p);
            const float s = d / reach + (id >= TURN_X && id <= TURN_V ? 0.15f : 0);
            if (d < reach && s < least) { least = s; best = id; }
        });
        return best;
    }
    void stroke(const std::vector<G::PointF>& l, uint32_t color, float a, float wide) { for (size_t i = 0; i + 1 < l.size(); ++i) view.strokes.push_back({l[i].X, l[i].Y, l[i + 1].X, l[i + 1].Y, wide, color, a}); }
    void blob(G::PointF c, float r, uint32_t color, float a = 1) { view.strokes.push_back({c.X - r, c.Y, c.X + r, c.Y, r * 2, color, a}); }
    void ring_(G::PointF c, float r, uint32_t color, float a, float wide) { std::vector<G::PointF> l; for (int k = 0; k <= 20; ++k) l.push_back({c.X + r * cosf(6.2831853f * float(k) / 20), c.Y + r * sinf(6.2831853f * float(k) / 20)}); stroke(l, color, a, wide); }
    void tube_line(const std::vector<clay::Node>& n, bool dots) {
        std::vector<G::PointF> l;
        G::PointF q;
        G::PointF before(-1e6f, 0);
        for (const clay::Node& o : n) if (screen(o.at, &q)) { l.push_back(q); const float r = max(2.0f, o.r / far_of(o.at)); if (!dots && hypotf(q.X - before.X, q.Y - before.Y) < r * 0.4f) continue; before = q; ring_(q, r, 0xf2a33c, dots ? 0.5f : 0.35f, 1); }
        stroke(l, 0xf2a33c, 0.95f, float(px(2)));
        if (dots) for (size_t i = 0; i < l.size(); ++i) { blob(l[i], float(px(5)), 0x202020, 0.9f); blob(l[i], float(px(4)), int(i) == node ? 0xffffff : 0xf2a33c); }
    }
    void overlay() {
        view.strokes.clear();
        static const uint32_t COLORS[3] = {0xe5484d, 0x46a758, 0x3e8bff};
        if (tool == MOVE && !lamp && (doing == NOTHING || doing == POSE || doing == TURN || doing == SHIFT_) && (doing == POSE || find_heart())) {
            const V at_ = doing == POSE ? motion.middle + motion.by : heart;
            const int lit = doing == POSE ? handle : hot;
            handles(at_, [&](int id, const std::vector<G::PointF>& l, bool back_) {
                if (l.empty() || (doing == POSE && handle != FREE && id != handle)) return;
                const bool on = id == lit;
                const float k = float(px(1));
                if (id == FREE) { blob(l[0], (on ? 7 : 5) * k, 0xffffff); blob(l[0], (on ? 5 : 3) * k, 0xf2a33c); return; }
                if (id == GROW) { blob(l[0], (on ? 8 : 6) * k, 0xffffff); blob(l[0], (on ? 6 : 4) * k, 0x8a8a8a); return; }
                const uint32_t c = id == TURN_V ? 0xb8b8b8 : COLORS[id >= GROW_X ? id - GROW_X : id >= TURN_X ? id - TURN_X : id - MOVE_X];
                stroke(l, on ? 0xffe08a : c, back_ ? 0.22f : id >= GROW_X && !on ? 0.6f : 0.95f, (on ? 3.5f : 2) * k);
                const G::PointF e = l.back();
                if (id >= GROW_X) blob(e, (on ? 6 : 4) * k, on ? 0xffe08a : c);
                if (id >= MOVE_X && id <= MOVE_Z && l.size() > 1) {
                    const float dx = e.X - l[0].X, dy = e.Y - l[0].Y, n = hypotf(dx, dy);
                    if (n > 4 * k) for (int i = 0; i < 8; ++i) { const float t = float(i) / 8, h = (1 - t) * 11 * k; view.strokes.push_back({e.X + dx / n * t * 13 * k, e.Y + dy / n * t * 13 * k, e.X + dx / n * (t + 0.13f) * 13 * k, e.Y + dy / n * (t + 0.13f) * 13 * k, h, on ? 0xffe08a : c, 1}); }
                }
            });
        }
        if (doing == STROKE && tool == TUBES) tube_line(path_, false);
        else if (tool == TUBES && !lamp && w.active < int(w.m.parts.size())) tube_line(doing == NODE ? path_ : w.m.parts[size_t(w.active)].nodes, true);
        std::vector<G::PointF> l;
        for (POINT q : trail) l.push_back({float(q.x), float(q.y)});
        if (tool == SPIN && !lamp) {
            G::PointF c;
            if (screen({0, 0, 0}, &c)) {
                for (float y = 0; y < float(vh); y += float(px(14))) view.strokes.push_back({c.X, y, c.X, y + float(px(8)), 1.5f, 0xf2a33c, 0.8f});
                if (doing == STROKE) { stroke(l, 0xf2a33c, 1, float(px(2))); for (G::PointF& q : l) q.X = 2 * c.X - q.X; stroke(l, 0xf2a33c, 0.6f, float(px(2))); }
            }
        }
        if (tool == CUTS && doing == STROKE && l.size() > 1) {
            stroke(l, 0xe5484d, 1, float(px(2)));
            if (looped()) stroke({l.back(), l[0]}, 0xe5484d, 0.45f, float(px(1)));
        }
    }
    bool looped() const {
        double way = 0;
        for (size_t i = 1; i < trail.size(); ++i) way += hypot(double(trail[i].x - trail[i - 1].x), double(trail[i].y - trail[i - 1].y));
        return trail.size() > 2 && hypot(double(trail.back().x - trail[0].x), double(trail.back().y - trail[0].y)) < way * 0.8;
    }
    void begin_pose(POINT p, int h) {
        if (!w.pose(&motion.middle, mirror)) { w.end(); return; }
        const V mid = motion.middle;
        motion = clay::Motion();
        motion.middle = mid;
        base = w.m.edge(w.active) * 2.1f;
        handle = h;
        held_far = far_of(mid);
        turned = 0;
        G::PointF c;
        screen(mid, &c);
        turned_at = atan2f(c.Y - float(p.y), float(p.x) - c.X);
        doing = POSE;
    }
    void pose_to(POINT p, bool even) {
        const stage::Camera c(view.look);
        const V mid = motion.middle;
        G::PointF o, q;
        screen(mid, &o);
        const float L = float(px(78)) * held_far, dx = float(p.x - down.x), dy = float(p.y - down.y);
        auto along_axis = [&](V a, float from) { screen(mid + a * L, &q); const float ax = q.X - o.X, ay = q.Y - o.Y, n = max(ax * ax + ay * ay, float(px(12) * px(12))); return from == 0 ? (dx * ax + dy * ay) / n * L : ((float(p.x) - o.X) * ax + (float(p.y) - o.Y) * ay) / max(1.0f, (float(down.x) - o.X) * ax + (float(down.y) - o.Y) * ay); };
        if (handle == FREE) motion.by = c.from_eye({dx * held_far, -dy * held_far, 0});
        else if (handle <= MOVE_Z) { const V a = axis_of(handle - MOVE_X); motion.by = a * along_axis(a, 0); }
        else if (handle <= TURN_V) {
            const V eye = clay::unit(c.from_eye({0, 0, c.distance}) - mid);
            motion.axis = handle == TURN_V ? eye : axis_of(handle - TURN_X);
            const float facing = clay::dot(motion.axis, eye);
            if (fabsf(facing) > 0.3f) {
                const float now = atan2f(o.Y - float(p.y), float(p.x) - o.X);
                turned += wrap(now - turned_at) * (facing < 0 ? -1.0f : 1.0f);
                turned_at = now;
            } else {
                const V t = clay::unit(clay::cross(motion.axis, eye));
                screen(mid + t * L, &q);
                const float ax = q.X - o.X, ay = q.Y - o.Y;
                turned = (dx * ax + dy * ay) / max(1.0f, ax * ax + ay * ay);
            }
            motion.angle = even ? roundf(turned / 0.2617994f) * 0.2617994f : turned;
        } else if (handle == GROW) { const float k = min(20.0f, max(0.05f, hypotf(float(p.x) - o.X, float(p.y) - o.Y) / max(1.0f, hypotf(float(down.x) - o.X, float(down.y) - o.Y)))); motion.grow = {k, k, k}; }
        else { const float k = min(20.0f, max(0.05f, along_axis(axis_of(handle - GROW_X) * -1, 1))); motion.grow = {handle == GROW_X ? k : 1, handle == GROW_Y ? k : 1, handle == GROW_Z ? k : 1}; }
        w.pose(motion);
    }

    // ---- tubes, turned shapes, cuts
    void tube_point(POINT p, float hard) {
        const stage::Camera c(view.look);
        V from, way;
        clay::Hit h;
        eye(p, &from, &way);
        V q;
        if (w.m.hit(from, way, &h)) { q = h.at + h.normal * (pixels() * far_of(h.at) * hard * 0.5f); path_depth = c.to_eye(q).z; }
        else { const float z0 = c.to_eye(from).z, dz = c.to_eye(way).z; q = from + way * ((path_depth - z0) / min(-1e-4f, dz)); }
        path_.push_back({q, max(0.004f, pixels() * far_of(q) * hard)});
    }
    void end_tube() {
        std::vector<clay::Node> s = path_;
        path_.clear();
        if (s.size() < 2) return;
        for (int turn_ = 0; turn_ < 4; ++turn_) for (size_t i = 1; i + 1 < s.size(); ++i) { s[i].at = s[i].at * 0.5f + (s[i - 1].at + s[i + 1].at) * 0.25f; s[i].r = s[i].r * 0.5f + (s[i - 1].r + s[i + 1].r) * 0.25f; }
        float way = 0, r = 0;
        for (size_t i = 0; i < s.size(); ++i) { if (i) way += clay::length(s[i].at - s[i - 1].at); r += s[i].r; }
        r /= float(s.size());
        if (way < r * 0.5f) return;
        const int n = min(14, max(2, int(way / (r * 3) + 0.5f)));
        std::vector<clay::Node> o;
        float gone = 0;
        size_t i = 1;
        for (int k = 0; k <= n; ++k) {
            const float want = way * float(k) / float(n);
            while (i + 1 < s.size() && gone + clay::length(s[i].at - s[i - 1].at) < want) { gone += clay::length(s[i].at - s[i - 1].at); ++i; }
            const float l = clay::length(s[i].at - s[i - 1].at), t = l > 0 ? min(1.0f, (want - gone) / l) : 0, e = float(k) / float(n);
            o.push_back({s[i - 1].at + (s[i].at - s[i - 1].at) * t, (s[i - 1].r + (s[i].r - s[i - 1].r) * t) * (taper ? max(0.05f, min(1.0f, 0.6f + e * 2) * sqrtf(max(0.0f, 1 - e * e))) : 1)});
        }
        clay::Piece one = clay::tube(o);
        for (uint32_t& c : one.color) c = view.style == stage::GREY ? clay::BARE : host.color();
        float off = 0;
        for (const clay::Node& q : o) off = max(off, fabsf(q.at.x) - q.r * 0.7f);
        std::vector<clay::Piece> in{one};
        if (mirror && off > 0) in.push_back(clay::moved(one, FLIP));
        const int at_ = int(w.m.parts.size());
        w.splice(at_, 0, std::move(in), at_);
    }
    void end_node() {
        const std::vector<clay::Node> n = path_;
        path_.clear();
        const int k = w.active, o = mirror ? w.twin(k) : -1;
        auto again_ = [&](int part, const clay::Piece& p, bool with) { clay::Piece q = p; uint32_t p0, p1; w.m.range(part, &p0, &p1); const uint32_t c = p1 > p0 ? w.m.color[p0] & 0xffffff : clay::BARE; for (uint32_t& v : q.color) v = c; q.part.shown = w.m.parts[size_t(part)].shown; w.splice(part, 1, {q}, k, with); };
        const clay::Piece one = clay::tube(n);
        const bool pair = o >= 0 && !w.m.parts[size_t(o)].nodes.empty();
        again_(k, one, false);
        if (pair) again_(o, clay::moved(one, FLIP), true);
    }
    void end_spin() {
        const std::vector<POINT> t = std::move(trail);
        trail.clear();
        G::PointF c;
        if (t.size() < 3 || !screen({0, 0, 0}, &c)) return;
        const float k = far_of({0, 0, 0});
        std::vector<clay::Node> n;
        for (POINT p : t) n.push_back({{0, (c.Y - float(p.y)) * k, 0}, fabsf(float(p.x) - c.X) * k});
        for (int turn_ = 0; turn_ < 3; ++turn_) for (size_t i = 1; i + 1 < n.size(); ++i) { n[i].at.y = n[i].at.y * 0.5f + (n[i - 1].at.y + n[i + 1].at.y) * 0.25f; n[i].r = n[i].r * 0.5f + (n[i - 1].r + n[i + 1].r) * 0.25f; }
        clay::Mesh m, o;
        m.splice(0, 0, {clay::lathe(n)});
        if (m.tri.empty() || clay::remesh(m, max(70, detail() * 2 / 3), &o) != clay::FINE) { said = L"太小了，画大一点。"; return; }
        const stage::Camera e(view.look);
        clay::Matrix x;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) x.r[i * 3 + j] = e.r[j * 3 + i];
        clay::Piece p = clay::moved(o.piece(0), x);
        p.part.kind = clay::LATHE;
        w.splice(int(w.m.parts.size()), 0, {p}, int(w.m.parts.size()));
        tool = MOVE;
    }
    void end_cut() {
        const std::vector<POINT> t = std::move(trail);
        trail.clear();
        if (t.size() < 2 || w.active >= int(w.m.parts.size())) return;
        double way = 0;
        for (size_t i = 1; i < t.size(); ++i) way += hypot(double(t[i].x - t[i - 1].x), double(t[i].y - t[i - 1].y));
        if (way < px(8)) return;
        const bool ring = t.size() > 2 && hypot(double(t.back().x - t[0].x), double(t.back().y - t[0].y)) < way * 0.8;
        std::vector<G::PointF> l;
        for (POINT p : t) if (l.empty() || hypotf(float(p.x) - l.back().X, float(p.y) - l.back().Y) >= 3) l.push_back({float(p.x), float(p.y)});
        if (l.size() < 2) return;
        if (ring) l.push_back(l[0]);
        else {
            for (int end = 0; end < 2; ++end) { const size_t n = l.size(), a = end ? n - 1 : 0, b = end ? n - 1 - min<size_t>(n - 1, 4) : min<size_t>(n - 1, 4); const float dx = l[a].X - l[b].X, dy = l[a].Y - l[b].Y, d = max(1.0f, hypotf(dx, dy)); const G::PointF far_{l[a].X + dx / d * 20000, l[a].Y + dy / d * 20000}; if (end) l.push_back(far_); else l.insert(l.begin(), far_); }
            const float dx = l.back().X - l[0].X, dy = l.back().Y - l[0].Y, d = max(1.0f, hypotf(dx, dy));
            l.push_back({l.back().X - dy / d * 60000, l.back().Y + dx / d * 60000});
            l.push_back({l[0].X - dy / d * 60000, l[0].Y + dx / d * 60000});
            l.push_back(l[0]);
        }
        const int STEP = 2, RIM = 40, gw = vw / STEP + 2 * RIM, gh = vh / STEP + 2 * RIM;
        std::vector<float> field(size_t(gw) * size_t(gh));
        clay::each(gh, [&](int y) {
            const float py = float((y - RIM) * STEP);
            std::vector<float> cross_;
            for (size_t i = 0; i + 1 < l.size(); ++i) if ((l[i].Y <= py) != (l[i + 1].Y <= py)) cross_.push_back(l[i].X + (py - l[i].Y) / (l[i + 1].Y - l[i].Y) * (l[i + 1].X - l[i].X));
            for (int x = 0; x < gw; ++x) {
                const float px_ = float((x - RIM) * STEP);
                float best = 1e12f;
                for (size_t i = 0; i + 1 < l.size(); ++i) { const float dx = l[i + 1].X - l[i].X, dy = l[i + 1].Y - l[i].Y, q = dx * dx + dy * dy, s = q > 0 ? min(1.0f, max(0.0f, ((px_ - l[i].X) * dx + (py - l[i].Y) * dy) / q)) : 0, ex = l[i].X + dx * s - px_, ey = l[i].Y + dy * s - py; best = min(best, ex * ex + ey * ey); }
                int in = 0;
                for (float c : cross_) in += c > px_;
                field[size_t(y) * size_t(gw) + size_t(x)] = sqrtf(best) * (in & 1 ? 1.0f : -1.0f);
            }
        });
        const stage::Camera e(view.look);
        auto one = [&](V p) {
            float sx, sy;
            if (!e.where(p, vw, vh, &sx, &sy)) return -1.0f;
            const float gx = min(float(gw) - 1.01f, max(0.0f, sx / STEP + RIM)), gy = min(float(gh) - 1.01f, max(0.0f, sy / STEP + RIM));
            const int ix = int(gx), iy = int(gy);
            const float fx = gx - float(ix), fy = gy - float(iy), *f = &field[size_t(iy) * size_t(gw) + size_t(ix)];
            return ((f[0] * (1 - fx) + f[1] * fx) * (1 - fy) + (f[gw] * (1 - fx) + f[gw + 1] * fx) * fy) * max(0.05f, e.distance - e.to_eye(p).z) * e.half / (float(vh) / 2);
        };
        const int k = w.active, o = mirror ? w.twin(k) : -1;
        const clay::Box b = w.m.box(k);
        const bool both = mirror && ring && o < 0 && b.lo.x < 0 && b.hi.x > 0;
        auto away = [&](V p) { const float d = one(p); return both ? max(d, one({-p.x, p.y, p.z})) : d; };
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        const clay::Mesh a = w.m.only({k});
        const float cell = clay::cell_of(a);
        clay::Mesh rest, off;
        const bool two = apart || !ring;
        const clay::Why r1 = clay::cut(a, cell, away, &rest), r2 = clay::cut(a, cell, [&](V p) { return -away(p); }, &off);
        if (r2 == clay::EMPTY) { said = L"没有切到这个部件。"; return; }
        if (r1 != clay::FINE || r2 != clay::FINE) { said = r1 == clay::EMPTY ? L"这样会把整个部件切掉。" : L"太密了，切不了。"; return; }
        std::vector<clay::Piece> in{rest.piece(0)};
        if (two) in.push_back(off.piece(0));
        const int kind = w.m.parts[size_t(k)].kind;
        for (clay::Piece& p : in) p.part.kind = kind;
        std::vector<clay::Piece> in2;
        if (o >= 0) for (const clay::Piece& p : in) in2.push_back(clay::moved(p, FLIP));
        const int n = int(in.size());
        w.splice(k, 1, std::move(in), k);
        if (o >= 0) w.splice(o > k ? o + n - 1 : o, 1, std::move(in2), o > k ? k : k + n - 1, true);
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
        else if (button == 1) doing = TURN;
        else if (tool == TUBES && node_at(p) >= 0) { node = node_at(p); path_ = w.m.parts[size_t(w.active)].nodes; held = path_[size_t(node)].at; held_far = far_of(held); base = path_[size_t(node)].r; doing = NODE; }
        else if (tool == TUBES) { path_.clear(); path_depth = stage::Camera(view.look).to_eye(find_heart() ? heart : V{}).z; doing = STROKE; tube_point(p, hard); }
        else if (tool == SPIN || tool == CUTS) { trail.assign(1, p); doing = STROKE; }
        else if (tool == MOVE) {
            const int k = handle_at(p);
            if (k != NONE) begin_pose(p, k);
            else if (!on) doing = TURN;
            else { if (h.part != w.active) { w.active = h.part; again(); } begin_pose(p, FREE); }
        }
        else if (!on) doing = TURN;
        else {
            brush.tool = shift ? int(clay::SMOOTH) : tool;
            brush.invert = invert != ctrl;
            brush.mirror = mirror;
            brush.color = host.color();
            brush.radius = pixels() * far_of(h.at);
            brush.by = {};
            if (brush.tool == clay::PAINT && view.style != stage::COLOR && view.style != stage::CEL) { view.style = stage::COLOR; again(); }
            if (h.part != w.active) { w.active = h.part; again(); }
            base = w.m.edge(h.part) * 2.1f;
            w.begin(h.at, brush);
            held = h.at; held_far = far_of(h.at);
            if (brush.tool == clay::GRAB) { doing = HOLD; w.hold(brush, h.at); }
            else { doing = BRUSH; left = 0; if (brush.tool == clay::PULL) left = 1; else along(p, hard, true); }
        }
        view.ring = doing == BRUSH || doing == HOLD;
        redraw();
    }
    int node_at(POINT p) const {
        if (w.active >= int(w.m.parts.size()) || !w.m.parts[size_t(w.active)].shown) return -1;
        const auto& n = w.m.parts[size_t(w.active)].nodes;
        int best = -1;
        float least = float(px(11));
        for (size_t i = 0; i < n.size(); ++i) { G::PointF q; if (screen(n[i].at, &q)) { const float d = hypotf(q.X - float(p.x), q.Y - float(p.y)); if (d < least) { least = d; best = int(i); } } }
        return best;
    }
    void along(POINT p, float hard, bool first = false) {
        const double dx = p.x - last.x, dy = p.y - last.y, l = sqrt(dx * dx + dy * dy), gap = max(1.0, double(pixels()) * clay::GAP);
        const ULONGLONG t0 = GetTickCount64();
        if (first) { drop(p, hard); left = gap; pressed = hard; return; }
        double s = left;
        for (; s <= l; s += gap) {
            const double k = s / l;
            if (brush.tool == clay::PULL) {
                brush.by = stage::Camera(view.look).from_eye({float(dx / l * gap) * held_far, float(-dy / l * gap) * held_far, 0});
                w.dab(brush, held);
                held = held + brush.by;
                view.at = held;
                continue;
            }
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
        case POSE: pose_to(p, GetKeyState(VK_SHIFT) < 0); last = p; break;
        case NODE: {
            clay::Node& n = path_[size_t(node)];
            if (GetKeyState(VK_CONTROL) < 0) n.r = max(0.004f, base * powf(1.012f, float(p.x - down.x)));
            else n.at = held + stage::Camera(view.look).from_eye({float(p.x - down.x) * held_far, float(down.y - p.y) * held_far, 0});
            last = p;
            break;
        }
        case STROKE:
            if (abs(p.x - last.x) + abs(p.y - last.y) < px(3)) return;
            if (tool == TUBES) tube_point(p, hard); else trail.push_back(p);
            last = p;
            break;
        case TURN: if (moved) stage::turn(&view.look, dx * 0.009f, dy * 0.009f); last = p; break;
        case SHIFT_: view.look.x += dx / (float(vh) / 2); view.look.y -= dy / (float(vh) / 2); last = p; break;
        case LIGHT: {                                       // like turning a ball that has the lamp on it
            grab_light(dx * 0.009f, dy * 0.009f);
            last = p;
            break;
        }
        default: {
            clay::Hit h;
            const bool had_ = view.ring;
            if (tool >= clay::TOOLS && !lamp) {
                const int was = hot * 100 + node;
                hot = handle_at(p);
                node = tool == TUBES ? node_at(p) : -1;
                view.ring = false;
                if (was == hot * 100 + node && !had_) return;
                break;
            }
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
        if (was == BRUSH || was == HOLD) {
            const unsigned before = w.count;
            w.end();
            if (w.count != before && (brush.tool == clay::GRAB || brush.tool == clay::PULL)) mend();
            again();
        }
        if (was == POSE) { const unsigned before = w.count; const bool part = w.covered(); w.end(); if (part && w.count != before) mend(); handle = NONE; again(); }
        if (was == STROKE || was == NODE) { if (was == NODE) { if (moved) end_node(); else path_.clear(); } else if (tool == TUBES) end_tube(); else if (tool == SPIN) end_spin(); else end_cut(); again(); }
        if (was == TURN && !moved && right) { clay::Hit h; if (at(p, &h)) { host.set_color(h.color); again(); } }       // as in SAI2: the right button takes the colour
        redraw();
    }
    void mend() {
        const int then = w.active;
        std::vector<std::pair<int, std::vector<uint8_t>>> where;
        for (int k : {w.active, w.other()}) if (where.empty() || where[0].first != k) { std::vector<uint8_t> on = w.last(k); if (!on.empty()) where.push_back({k, std::move(on)}); }
        for (auto& o : where) {
            clay::Piece p = w.m.piece(o.first);
            if (p.tri.size() < 4500000 && clay::refine(&p, base, &o.second)) w.splice(o.first, 1, {p}, then, true);
        }
    }
    void zoom(POINT p, float by) {
        const float was = view.look.zoom, now = min(20.0f, max(0.3f, was * by)), u = float(p.x - vw / 2.0) / (vh / 2.0f), v = float(vh / 2.0 - p.y) / (vh / 2.0f);
        view.look.x = u - (u - view.look.x) * now / was;
        view.look.y = v - (v - view.look.y) * now / was;
        view.look.zoom = now;
        redraw();
    }

    // ---- what the buttons do
    void add(int shape) {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        clay::Mesh m;
        const bool face = shape == clay::HEAD || shape == clay::COMIC;
        if (afresh || w.m.parts.empty()) {
            clay::make(shape, face ? max(200, detail()) : detail(), &m);
            w.replace(std::move(m));
        } else {
            clay::make(shape, face ? max(160, detail() / 2) : max(60, detail() * 11 / 20), &m);
            clay::Matrix x;
            x.r[0] = x.r[4] = x.r[8] = 0.45f;
            const stage::Camera c(view.look);
            const clay::Box b = w.m.all();
            const V ahead = c.from_eye({0, 0, 1}), mid = (b.lo + b.hi) * 0.5f;
            x.by = mid + ahead * (max(b.hi.x - b.lo.x, b.hi.z - b.lo.z) * 0.5f);
            if (mirror && fabsf(x.by.x) < 0.2f) x.by.x = 0;
            const int n = int(w.m.parts.size());
            w.splice(n, 0, {clay::moved(m.piece(0), x)}, n);
            tool = MOVE;
        }
        lamp = afresh = false;
        said = L"";
        redraw();
    }
    bool afresh = false;
    void choose_shape(const RECT& r) {
        board::Part all{board::Part::TILES}, how{board::Part::COLUMN};
        for (int i = 0; i < clay::SHAPES; ++i) all.items.push_back({i + 1, SHAPES_[i].icon, SHAPES_[i].name});
        how.items.push_back({100, icon::REFRESH, L"换掉全部", afresh});
        const int c = board::pick_under(self, r, {all, how}, [this](int id, board::Parts* p) { if (id != 100) return false; afresh = !afresh; (*p)[1].items[0].on = afresh; return true; });
        if (c > 0 && c < 100) add(c - 1);
    }
    void choose_file(const RECT& r) {
        board::Part all{board::Part::LIST};
        all.items = {{1, icon::OPEN, L"打开"}, {2, icon::PLUS, L"加进来"}, {3, icon::SAVE, L"存工程"}, {4, icon::EXPORT, L"导出 OBJ"}, {5, icon::EXPORT, L"导出 STL"}};
        const int c = board::pick_under(self, r, {all});
        if (c == 1) open_(false);
        if (c == 2) open_(true);
        if (c == 3) save_();
        if (c == 4) export_(false);
        if (c == 5) export_(true);
        again();
    }
    void copy_(bool flip) {
        if (w.active >= int(w.m.parts.size())) return;
        clay::Matrix x = flip ? FLIP : clay::Matrix();
        if (!flip) x.by = stage::Camera(view.look).from_eye({clay::length(w.m.box(w.active).hi - w.m.box(w.active).lo) * 0.2f, 0, 0});
        const int n = int(w.m.parts.size());
        w.splice(n, 0, {clay::moved(w.m.piece(w.active), x)}, flip ? w.active : n);
        if (!flip) tool = MOVE;
        redraw();
    }
    void drop_part() { if (w.m.parts.size() > 1) { w.splice(w.active, 1, {}, max(0, w.active - 1)); redraw(); } }
    void unite() {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        std::vector<int> on;
        std::vector<clay::Piece> in;
        for (int k = 0; k < int(w.m.parts.size()); ++k) if (w.m.parts[size_t(k)].shown) on.push_back(k); else in.push_back(w.m.piece(k));
        if (on.size() < 2) { said = L"要有两个看得见的部件才能合并。"; return; }
        const clay::Mesh a = w.m.only(on);
        clay::Mesh o;
        const clay::Why why = clay::combine(a, clay::Mesh(), clay::TOGETHER, clay::cell_of(a), &o);
        if (why != clay::FINE) { said = L"太密了，合并不了。"; return; }
        o.parts[0].kind = clay::MODEL;
        in.insert(in.begin(), o.piece(0));
        w.splice(0, int(w.m.parts.size()), std::move(in), 0);
        said = L"合成一块了。";
        redraw();
    }
    void subtract() {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        const int k = w.active;
        const clay::Mesh knife = w.m.only({k});
        const clay::Box b = w.m.box(k);
        std::vector<std::pair<int, clay::Piece>> out;
        std::vector<int> gone;
        for (int o = 0; o < int(w.m.parts.size()); ++o) {
            if (o == k || !w.m.parts[size_t(o)].shown) continue;
            const clay::Box c = w.m.box(o);
            if (c.lo.x > b.hi.x || c.hi.x < b.lo.x || c.lo.y > b.hi.y || c.hi.y < b.lo.y || c.lo.z > b.hi.z || c.hi.z < b.lo.z) continue;
            const clay::Mesh a = w.m.only({o});
            clay::Mesh n;
            if (clay::combine(a, knife, clay::MINUS, clay::cell_of(a), &n) != clay::FINE) { said = L"减不了：会减光，或者太密了。"; return; }
            clay::Piece p = n.piece(0);
            p.part.kind = w.m.parts[size_t(o)].kind;
            out.push_back({o, std::move(p)});
        }
        if (out.empty()) { said = L"这个部件没有碰到别的部件。"; return; }
        bool with = false;
        for (auto& o : out) { w.splice(o.first, 1, {o.second}, k, with); with = true; }
        w.splice(k, 1, {}, out[0].first > k ? out[0].first - 1 : out[0].first, true);
        said = L"减掉了。";
        redraw();
    }
    void split() {
        std::vector<clay::Piece> in = clay::loose(w.m.piece(w.active));
        if (in.size() < 2) { said = L"它是连着的一整块。"; return; }
        if (in.size() > 200) { said = L"碎块太多了，拆不开。"; return; }
        const int n = int(in.size());
        w.splice(w.active, 1, std::move(in), w.active);
        said = L"拆成 " + std::to_wstring(n) + L" 块。";
        redraw();
    }
    void wear() {
        clay::Piece one;
        const float t = 0.01f * powf(20.0f, thick);
        if (!clay::shell(w.m.piece(w.active), t, &one)) { said = L"先用遮罩涂出要变成外壳的地方。"; return; }
        const int k = w.active, n = int(w.m.parts.size());
        const uint32_t c = view.style == stage::GREY ? clay::BARE : host.color();
        for (uint32_t& v : one.color) v = c;
        clay::Mesh m, o;
        m.splice(0, 0, {one});
        w.active = k;
        w.cover(clay::CLEAR);
        w.splice(n, 0, {one}, n, true);
        tool = MOVE;
        redraw();
    }
    void centre() {
        V mid;
        if (!w.pose(&mid)) { w.end(); return; }
        clay::Motion x;
        x.middle = mid; x.by = {-mid.x, 0, 0};
        w.pose(x);
        w.end();
        redraw();
    }
    void open_file(const std::wstring& p, bool more = false) {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        std::string d;
        clay::Mesh m;
        clay::Look l = view.look;
        int holes = 0;
        if (!store::read_file(p, &d, LARGEST)) { said = L"这个文件打不开，或者太大了（最多 800 MB）。"; return; }
        const bool own = clay::load(d, &m, &l);
        const clay::Came how = own ? clay::READ : clay::read_model(d, &m, &holes);
        if (how != clay::READ) { said = how == clay::HUGE_ ? L"模型太大了，最多四百万个三角形。" : how == clay::SQUEEZED ? L"这种压缩过或分成几个文件的 GLB 打不开，换成 FBX 或 OBJ 再试。" : L"看不懂这个文件。能开 OBJ、FBX、GLB、STL、PLY。"; return; }
        if (more) {
            std::vector<clay::Piece> in;
            for (int k = 0; k < int(m.parts.size()); ++k) in.push_back(m.piece(k));
            const int n = int(w.m.parts.size());
            w.splice(n, 0, std::move(in), n);
            tool = MOVE;
        } else w.replace(std::move(m));
        if (own && !more) { view.look = l; lens = min(1.0f, max(0.0f, log2f(l.lens / 24) / 3)); path = p; }
        said = holes ? L"打开了，补上了 " + std::to_wstring(holes) + L" 个洞。" : std::wstring(L"打开了。");
        redraw();
    }
    void open_(bool more) { std::wstring p; if (form::file(self, false, L"打开 3D 工程或模型", KINDS, L"clay", &p)) open_file(p, more); }
    void save_() {
        std::wstring p = path.empty() ? std::wstring(L"我的模型.clay") : path;
        if (!form::file(self, true, L"存 3D 工程", L"3D 工程 (*.clay)\0*.clay\0\0", L"clay", &p)) return;
        if (store::write_file(p, clay::save(w.m, view.look))) { path = p; said = L"存好了。"; } else said = L"没有存成功。";
    }
    void export_(bool stl) {
        std::wstring p = stl ? L"我的模型.stl" : L"我的模型.obj";
        if (!form::file(self, true, L"导出模型", stl ? L"STL 模型 (*.stl)\0*.stl\0\0" : L"OBJ 模型 (*.obj)\0*.obj\0\0", stl ? L"stl" : L"obj", &p)) return;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        said = store::write_file(p, stl ? clay::write_stl(w.m) : clay::write_obj(w.m)) ? L"导出好了。" : L"没有导出成功。";
    }
    void anew() {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        clay::Mesh m;
        if (w.active >= int(w.m.parts.size())) return;
        const clay::Why why = clay::remesh(w.m.only({w.active}), detail(), &m);
        if (why == clay::FINE) { clay::Piece p = m.piece(0); p.part.kind = w.m.parts[size_t(w.active)].kind; w.splice(w.active, 1, {p}, w.active); said = L"重新布好了。"; }
        else said = why == clay::TOO_FINE ? L"太细了，把精细度调低一点。" : L"没有东西可以重铺。";
        redraw();
    }
    void renew_() {
        auto what = std::make_shared<edits::Renew>(edits::NO_LAYER);
        if (!IsWindowEnabled(host.owner)) { said = L"SAI2 正开着一个对话框，先把它关掉。"; return; }
        if (!bridge::run([what] { *what = edits::renewable(); }, 10000) || *what == edits::NO_LAYER) said = L"先在 SAI2 里选中要换的 3D 图层。";
        else if (*what == edits::LOCKED_LAYER) said = L"那个图层锁住了，先解锁。";
        else place_it(*what == edits::SPLIT_LAYERS, true);
    }
    static constexpr uint32_t MARK = 0x31443353;
    struct Kept { uint32_t mark = MARK, size = sizeof(Kept); uint64_t model = 0; clay::Look look; int style = 0, inked = 0, cast = 0, shade = 0; float edge = 0, soft = 0, dark = 0, weight = 0, inner = 0; };
    static std::wstring shelf(const wchar_t* name) {
        const std::wstring f = store::folder();
        if (f.empty()) return f;
        CreateDirectoryW((f + L"\\3d").c_str(), nullptr);
        CreateDirectoryW((f + L"\\3d\\" + name).c_str(), nullptr);
        return f + L"\\3d\\" + name + L"\\";
    }
    static std::wstring model_file(uint64_t id) { wchar_t n[40]; swprintf(n, 40, L"%016llx.clay", static_cast<unsigned long long>(id)); return shelf(L"models") + n; }
    template <class F> static void each_file(const std::wstring& where, F f) {
        WIN32_FIND_DATAW d;
        const HANDLE h = FindFirstFileW((where + L"*").c_str(), &d);
        if (h == INVALID_HANDLE_VALUE) return;
        do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) f(d); while (FindNextFileW(h, &d));
        FindClose(h);
    }
    static void tidy(uint64_t in_use) {
        struct Old { std::wstring name; uint64_t when, size; };
        std::vector<Old> all;
        uint64_t sum = 0;
        const std::wstring where = shelf(L"models");
        each_file(where, [&](const WIN32_FIND_DATAW& d) { all.push_back({d.cFileName, uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime, uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow}); sum += all.back().size; });
        std::sort(all.begin(), all.end(), [](const Old& a, const Old& b) { return a.when < b.when; });
        for (const Old& o : all) { if (sum <= uint64_t(2) << 30) break; if (where + o.name == model_file(in_use)) continue; if (DeleteFileW((where + o.name).c_str())) sum -= o.size; }
    }
    uint64_t print() {
        if (print_count == w.count && print_) return print_;
        const std::string d = clay::save(w.m, clay::Look());
        uint64_t h = 14695981039346656037ull ^ d.size();
        for (size_t i = 0; i + 8 <= d.size(); i += 8) { uint64_t v; memcpy(&v, &d[i], 8); h = (h ^ v) * 0x9e3779b97f4a7c15ull; h ^= h >> 29; }
        const std::wstring p = model_file(h);
        if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) { if (!store::write_file(p, d)) return 0; tidy(h); }
        print_ = h; print_count = w.count;
        return h;
    }
    int remember() {
        Kept k;
        k.model = print();
        if (!k.model) return 0;
        k.look = view.look; k.style = view.style; k.inked = view.inked; k.cast = view.cast; k.shade = int(view.shade);
        k.edge = edge_; k.soft = soft_; k.dark = dark_; k.weight = weight_; k.inner = inner_;
        const std::wstring where = shelf(L"layers");
        int most = 0;
        each_file(where, [&](const WIN32_FIND_DATAW& d) { most = max(most, _wtoi(d.cFileName)); });
        return store::write_file(where + std::to_wstring(most + 1) + L".3d", std::string(reinterpret_cast<const char*>(&k), sizeof k)) ? most + 1 : 0;
    }
    void recall(int number) {
        std::string d;
        Kept k;
        if (number < 1 || !store::read_file(shelf(L"layers") + std::to_wstring(number) + L".3d", &d, 4096) || d.size() != sizeof k) { said = L"没有找到这个图层的模型。"; return; }
        memcpy(&k, d.data(), sizeof k);
        const float* f = &k.edge;
        for (int i = 0; i < 5; ++i) if (!(f[i] >= 0 && f[i] <= 1)) k.mark = 0;
        if (k.mark != MARK || k.size != sizeof k || k.style < 0 || k.style >= stage::STYLES) { said = L"没有找到这个图层的模型。"; return; }
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        if (print() != k.model) {
            clay::Mesh m;
            clay::Look l;
            if (!store::read_file(model_file(k.model), &d, LARGEST) || !clay::load(d, &m, &l)) { said = L"没有找到这个图层的模型。"; return; }
            w.replace(std::move(m));
        }
        view.look = k.look; view.style = k.style; view.inked = k.inked != 0; view.cast = k.cast != 0; view.shade = uint32_t(k.shade) & 0xffffff;
        edge_ = k.edge; soft_ = k.soft; dark_ = k.dark; weight_ = k.weight; inner_ = k.inner;
        lens = min(1.0f, max(0.0f, log2f(view.look.lens / 24) / 3));
        said = L"取回来了，模型和角度都是当时的。";
        redraw();
    }
    void recall_() {
        auto n = std::make_shared<int>(0);
        if (bridge::run([n] { *n = edits::model_number(); }, 10000) && *n) recall(*n); else said = L"先在 SAI2 里选中 3D 窗口放进去的图层。";
    }

    void grab_light(float a, float b) {
        V l = clay::unit({view.look.light[0], view.look.light[1], view.look.light[2]});
        l = {l.x * cosf(a) + l.z * sinf(a), l.y, l.z * cosf(a) - l.x * sinf(a)};
        l = {l.x, l.y * cosf(b) - l.z * sinf(b), l.z * cosf(b) + l.y * sinf(b)};
        view.look.light[0] = l.x; view.look.light[1] = l.y; view.look.light[2] = l.z;
    }
    void on_canvas() {
        if (cw < 1 || ch < 1) { said = L"SAI2 里还没有打开画布。"; ask_canvas(); return; }
        if (!IsWindowEnabled(host.owner)) { said = L"SAI2 正开着一个对话框，先把它关掉。"; return; }
        struct Found { edits::Renew kind = edits::NO_LAYER; int number = 0; std::vector<uint32_t> hidden; onto::Place at; bool ok = false; };
        auto f = std::make_shared<Found>();
        const int a = cw, b = ch;
        bridge::run([=] {
            int x = 0, y = 0;
            if (!edits::ready() || !edits::canvas_size(&x, &y) || x != a || y != b) return;
            f->at.over = view::window();
            f->ok = f->at.over && IsWindowVisible(f->at.over) && view::to_client(0, 0, &f->at.origin) && view::to_client(float(a), 0, &f->at.right) && view::to_client(0, float(b), &f->at.down);
            f->kind = edits::renewable();
            f->number = edits::model_number();
        }, 10000);
        if (!f->ok) { said = L"SAI2 正忙，等一下再点。"; return; }
        if (f->kind == edits::LOCKED_LAYER) { said = L"那个图层锁住了，先解锁。"; return; }
        if (f->number && f->number != number_put) recall(f->number);
        redraw();
        if (f->kind != edits::NO_LAYER) bridge::run([f] { f->hidden = cels::hide(edits::model_layers()); }, 10000);
        const clay::Look was = view.look;
        onto::Act act;
        act.paint = [this](int pw, int ph, bool quick, std::vector<uint32_t>* px) {
            std::vector<uint16_t> deep;
            stage::View v = view;
            v.pass = stage::WHOLE;
            if (!stage.picture(v, vw, vh, view.frame, pw, ph, &deep, quick, quick)) return false;
            px->resize(size_t(pw) * size_t(ph));
            for (size_t i = 0; i < px->size(); ++i) { const uint16_t* q = &deep[i * 4]; const auto c = [](int v) { return uint32_t(min(255, (v * 255 + 8192) >> 14)); }; (*px)[i] = c(q[3]) << 24 | c(q[2]) << 16 | c(q[1]) << 8 | c(q[0]); }
            return true;
        };
        act.move = [this](int how, float dx, float dy) {
            const float fw = float(view.frame.right - view.frame.left), fh = float(view.frame.bottom - view.frame.top);
            if (how == onto::TURN) stage::turn(&view.look, dx * fw * 0.009f, dy * fh * 0.009f);
            else if (how == onto::SLIDE) { view.look.x += dx * fw / (float(vh) / 2); view.look.y -= dy * fh / (float(vh) / 2); }
            else grab_light(dx * fw * 0.009f, dy * fh * 0.009f);
        };
        act.grow = [this](float by) { const float z = min(20.0f, max(0.3f, view.look.zoom * by)); view.look.x *= z / view.look.zoom; view.look.y *= z / view.look.zoom; view.look.zoom = z; };
        act.reset = [this, was] { view.look = was; };
        act.done = [this, was, f](bool keep) {
            if (!f->hidden.empty()) bridge::run([f] { cels::unhide(f->hidden); }, 10000);
            ShowWindow(self, SW_SHOWNOACTIVATE);
            if (keep) place_it(f->kind == edits::SPLIT_LAYERS, f->kind != edits::NO_LAYER); else view.look = was;
            redraw();
            again();
        };
        ShowWindow(self, SW_HIDE);
        if (!onto::start(host.owner, f->at, cw, ch, act)) { act.done(false); said = L"画布现在太小或者看不见，放大一点再试。"; }
    }
    void spin_(const RECT& r) {
        board::Part all{board::Part::COLUMN};
        for (int n : {8, 12, 16, 24, 36}) all.items.push_back({n, icon::FILM, L"转一圈 " + std::to_wstring(n) + L" 张"});
        const int n = board::pick_under(self, r, {all});
        if (n > 0) spin(n);
    }
    void spin(int n) {
        if (cw < 1 || ch < 1) { said = L"SAI2 里还没有打开画布。"; ask_canvas(); return; }
        if (!IsWindowEnabled(host.owner)) { said = L"SAI2 正开着一个对话框，先把它关掉。"; return; }
        MEMORYSTATUSEX mem{};
        mem.dwLength = sizeof mem;
        GlobalMemoryStatusEx(&mem);
        if (double(cw) * ch * 8 * (n * 0.4 + 2) > double(mem.ullAvailPageFile) * 0.7) { said = L"画布太大，电脑剩下的内存放不下这么多张。"; return; }
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        redraw();
        auto ok = std::make_shared<bool>(false);
        const int a = cw, b = ch;
        const bool ran = bridge::run([=] {
            int x = 0, y = 0;
            if (!edits::canvas_size(&x, &y) || x != a || y != b) return;
            const auto was = edits::model_layers();
            *ok = cels::spread(L"3D 转一圈", L"转圈", n, [=](int i, std::vector<uint16_t>* px) {
                stage::View v = view;
                v.pass = stage::WHOLE;
                stage::turn(&v.look, 6.2831853f * float(i) / float(n), 0);
                return stage.picture(v, vw, vh, view.frame, a, b, px, true);
            });
            if (*ok) cels::veil(was);
        }, 180000);
        said = ran && *ok ? L"转好了，在动画窗口里播放。" : L"现在放不进去：SAI2 正忙，或者画布换了。";
        if (ran && *ok) extras::flipbook().show();
    }
    void place_it(bool split_, bool again_ = false) {
        if (cw < 1 || ch < 1) { said = L"SAI2 里还没有打开画布。"; ask_canvas(); return; }
        if (!IsWindowEnabled(host.owner)) { said = L"SAI2 正开着一个对话框，先把它关掉。"; return; }
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        redraw();
        auto all = std::make_shared<std::vector<edits::Fresh>>();
        const int a = cw, b = ch;
        static const wchar_t* const NAME[] = {L"3D 灰模", L"3D 线条", L"3D 颜色", L"3D 赛璐璐"};
        if (split_) *all = {{L"3D 底色", {}}, {L"3D 影子", {}}, {L"3D 线条", {}}}; else *all = {{NAME[view.style], {}}};
        const int only[] = {stage::FLAT, stage::SHADE, stage::INK};
        const int number = remember();
        if (number) for (edits::Fresh& f : *all) f.name += L" " + std::to_wstring(number);
        for (size_t i = 0; i < all->size(); ++i) {
            stage::View v = view;
            v.pass = split_ ? only[i] : stage::WHOLE;
            if (!stage.picture(v, vw, vh, view.frame, a, b, &(*all)[i].px, true)) { said = L"显卡没有画出来，再试一次。"; return; }
        }
        auto ok = std::make_shared<bool>(false);
        const bool ran = bridge::run([=] { *ok = again_ ? edits::renew(L"更新 3D 图层", *all, a, b) : edits::new_layers(split_ ? L"3D 分层" : NAME[view.style], *all, a, b); }, 30000);
        if (ran && *ok) number_put = number;
        said = ran && *ok ? again_ ? L"换好了。" : (split_ ? L"放进去三层了。" : L"放进画布了。") : L"现在放不进去：SAI2 正忙，或者画布换了。";
        ask_canvas();
    }
    void behind_() {
        onto = !onto;
        if (onto) {
            SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
            win::Picture p;
            if (win::canvas(2048, &p) && p.w > 0) stage.backdrop(p.px.data(), p.w, p.h);
            else { onto = false; said = L"拿不到画布的画面，SAI2 可能正忙。"; }
        }
        redraw();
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
        if (k >= '1' && k <= '9') { tool = int(k - '1'); lamp = false; again(); return true; }
        if (k == VK_OEM_4) { size = max(0.0f, size - 0.04f); again(); return true; }
        if (k == VK_OEM_6) { size = min(1.0f, size + 0.04f); again(); return true; }
        if (k == VK_DELETE) { drop_part(); again(); return true; }
        const int hand = k == 'M' ? int(clay::MASK) : k == 'G' ? int(MOVE) : k == 'T' ? int(TUBES) : k == 'C' ? int(CUTS) : -1;
        if (hand >= 0) { tool = hand; lamp = false; again(); redraw(); return true; }
        if (k == 'I' && tool == clay::MASK) { w.cover(clay::INVERT); again(); redraw(); return true; }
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
        again();
    }
    void lift(POINT) override { sliding = nullptr; }
    void wheel(POINT p, int by) override { if (PtInRect(&list, p)) { scroll = max(0, scroll - by * 2); again(); } }
    void tile(G::Graphics& g, const RECT& r, icon::Id id, const wchar_t* name, std::function<void()> go, bool on, bool can = true) {
        button(g, r, L"", std::move(go), on, can);
        const uint32_t c = can ? ink() : mix(back(), ink(), 0.35);
        icon::draw(g, id, {r.left, r.top + px(3), r.right, r.top + px(23)}, px(17), c);
        text(g, name, {r.left, r.top + px(22), r.right, r.bottom - px(2)}, px(11), c);
    }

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
        const int m = px(10), rail = px(124), side = px(172), top = px(44), low = px(74), g4 = px(4);
        slides.clear();
        int x = m;
        const int y = px(9);
        const int x0 = x;
        labeled(g, {x, y, x + px(72), y + px(26)}, icon::PLUS, L"添加", [this, x0] { choose_shape({x0, px(9), x0 + px(60), px(35)}); });
        x += px(78);
        const int x1 = x;
        labeled(g, {x, y, x + px(72), y + px(26)}, icon::FOLDER, L"文件", [this, x1] { choose_file({x1, px(9), x1 + px(60), px(35)}); });
        x += px(88);
        x = row(g, x, y, icon::UNDO, L"撤销", [this] { step(true); }, false, w.can_undo());
        x = row(g, x, y, icon::REDO, L"重做", [this] { step(false); }, false, w.can_redo()) + px(10);
        slider(g, {x, px(4), x + px(150), px(40)}, L"精细度", std::to_wstring(detail()), &dense);
        x += px(158);
        labeled(g, {x, y, x + px(98), y + px(26)}, icon::MESH, L"重铺表面", [this] { anew(); });
        const std::wstring many = L"三角形 " + (w.m.tri.size() < 30000 ? std::to_wstring(w.m.tri.size() / 3) : std::to_wstring(w.m.tri.size() / 30000) + L" 万");
        text(g, many, {b.w - m - side, y, b.w - m, y + px(26)}, px(12), soft(), 2);

        // the hand
        static const int ORDER[] = {clay::HEAP, clay::SWELL, clay::PULL, clay::GRAB, clay::SMOOTH, clay::FLAT, clay::PINCH, clay::CREASE, clay::PAINT, clay::MASK, MOVE, CUTS, TUBES, SPIN};
        const int half = (rail - px(12) - g4) / 2;
        int yy = top;
        for (int i = 0; i < HANDS; ++i) {
            const int t = ORDER[i], tx = m + (i % 2) * (half + g4), ty = top + (i / 2) * px(45);
            tile(g, {tx, ty, tx + half, ty + px(41)}, TILES[t].icon, TILES[t].name, [this, t] { tool = t; lamp = false; hot = NONE; said.clear(); if (t == clay::PAINT && view.style != stage::CEL) view.style = stage::COLOR; redraw(); }, tool == t && !lamp);
            yy = ty + px(45);
        }
        yy += px(6);
        const RECT wide{m, 0, m + rail - px(12), 0};
        auto slot = [&](int high) { const RECT r{wide.left, yy, wide.right, yy + px(high)}; yy += px(high + 4); return r; };
        auto pair = [&](icon::Id a, const wchar_t* an, std::function<void()> ago, icon::Id c, const wchar_t* cn, std::function<void()> cgo) { const RECT r = slot(41); tile(g, {r.left, r.top, r.left + half, r.bottom}, a, an, std::move(ago), false); tile(g, {r.left + half + g4, r.top, r.right, r.bottom}, c, cn, std::move(cgo), false); };
        if (tool < clay::TOOLS || tool == TUBES) slider(g, slot(36), L"大小", std::to_wstring(int(pixels() * 96 / float(px(96)) + 0.5f)), &size);
        if (tool < clay::TOOLS && tool != clay::PULL && tool != clay::GRAB) slider(g, slot(36), L"力度", std::to_wstring(int(strength * 100 + 0.5f)), &strength);
        if (tool != SPIN) labeled(g, slot(26), icon::MIRROR, L"对称", [this] { mirror = !mirror; redraw(); }, mirror);
        if (tool == clay::HEAP || tool == clay::SWELL || tool == clay::PINCH || tool == clay::CREASE) labeled(g, slot(26), icon::NEGATE, L"反向", [this] { invert = !invert; }, invert);
        shown = host.color();
        if (tool == clay::PAINT || tool == TUBES) {
            const RECT c = slot(26);
            G::SolidBrush now(argb(shown));
            G::Pen edge(argb(host.look(theme::BORDER)));
            const int cw_ = tool == clay::PAINT ? px(26) : int(c.right - c.left) - 1;
            g.FillRectangle(&now, INT(c.left), INT(c.top), cw_, INT(c.bottom - c.top));
            g.DrawRectangle(&edge, INT(c.left), INT(c.top), cw_, INT(c.bottom - c.top - 1));
            if (tool == clay::PAINT) labeled(g, {c.left + px(30), c.top, c.right, c.bottom}, icon::FILL, L"涂满", [this] { w.fill(host.color()); if (view.style != stage::CEL) view.style = stage::COLOR; redraw(); });
        }
        if (tool == clay::MASK) {
            pair(icon::INVERT, L"反选", [this] { w.cover(clay::INVERT); redraw(); }, icon::CLOSE, L"清除", [this] { w.cover(clay::CLEAR); redraw(); });
            pair(icon::FEATHER, L"变软", [this] { w.cover(clay::SOFTEN); redraw(); }, icon::EDGES, L"变硬", [this] { w.cover(clay::HARDEN); redraw(); });
            slider(g, slot(36), L"厚度", std::to_wstring(int(thick * 100 + 0.5f)), &thick);
            labeled(g, slot(26), icon::SHELL, L"做外壳", [this] { wear(); });
        }
        if (tool == MOVE) labeled(g, slot(26), icon::CENTRE, L"居中", [this] { centre(); });
        if (tool == TUBES) labeled(g, slot(26), icon::NIB, L"尖头", [this] { taper = !taper; }, taper);
        if (tool == CUTS) labeled(g, slot(26), icon::APART, L"留下切块", [this] { apart = !apart; }, apart);

        // the parts
        const int rx = b.w - m - side + px(10), rw = b.w - m - rx, half_ = (rw - g4) / 2, lined = view.style == stage::LINES || view.inked, looks = px((view.style == stage::CEL ? 270 : 130) + (view.style == stage::LINES ? 0 : 29) + (lined ? 37 : 0)), acts = px(94);
        int ry = top;
        text(g, L"部件", {rx, ry, rx + rw, ry + px(20)}, px(12), soft(), 0);
        ry += px(22);
        list = {rx, ry, rx + rw, b.h - low - looks - acts};
        const int high = px(28), fit = max(1, int(list.bottom - list.top) / high), count = int(w.m.parts.size());
        scroll = max(0, min(scroll, count - fit));
        std::vector<int> number(size_t(count), 1);
        for (int k = 0; k < count; ++k) for (int o = 0; o < k; ++o) if (w.m.parts[size_t(o)].kind == w.m.parts[size_t(k)].kind) ++number[size_t(k)];
        for (int k = scroll; k < min(count, scroll + fit); ++k, ry += high) {
            const Name n = kind_of(w.m.parts[size_t(k)].kind);
            const bool on = w.m.parts[size_t(k)].shown;
            labeled(g, {rx, ry, rx + rw - px(32), ry + px(26)}, n.icon, (std::wstring(n.name) + L" " + std::to_wstring(number[size_t(k)])).c_str(), [this, k] { w.active = k; redraw(); }, k == w.active);
            button(g, {rx + rw - px(28), ry, rx + rw, ry + px(26)}, on ? icon::EYE : icon::EYE_OFF, on ? L"藏起来" : L"显示", [this, k, on] { w.show(k, !on); redraw(); });
        }
        ry = b.h - low - looks - acts + px(4);
        struct Act { icon::Id i; const wchar_t* n; std::function<void()> go; bool can; };
        const Act ACTS[] = {{icon::COPY, L"复制", [this] { copy_(false); }, true}, {icon::MIRROR, L"镜像", [this] { copy_(true); }, true}, {icon::UNITE, L"合并", [this] { unite(); }, count > 1}, {icon::SUBTRACT, L"减去", [this] { subtract(); }, count > 1}, {icon::APART, L"拆开", [this] { split(); }, true}, {icon::TRASH, L"删除", [this] { drop_part(); }, count > 1}};
        for (int i = 0; i < 6; ++i) { const int ax = rx + (i % 2) * (half_ + g4), ay = ry + (i / 2) * px(29); labeled(g, {ax, ay, ax + half_, ay + px(26)}, ACTS[i].i, ACTS[i].n, ACTS[i].go, false, ACTS[i].can); }

        // how it looks
        ry = b.h - low - looks + px(6);
        text(g, L"画面", {rx, ry, rx + rw, ry + px(20)}, px(12), soft(), 0);
        ry += px(22);
        static const struct { int style; icon::Id i; const wchar_t* n; } LOOKS[] = {{stage::GREY, icon::SPHERE, L"灰模"}, {stage::COLOR, icon::COLORS, L"颜色"}, {stage::CEL, icon::CONTRAST, L"赛璐璐"}, {stage::LINES, icon::NIB, L"线稿"}};
        for (int i = 0; i < 4; ++i) { const int ax = rx + (i % 2) * (half_ + g4), ay = ry + (i / 2) * px(29); labeled(g, {ax, ay, ax + half_, ay + px(26)}, LOOKS[i].i, LOOKS[i].n, [this, i] { view.style = LOOKS[i].style; redraw(); }, view.style == LOOKS[i].style); }
        ry += px(62);
        auto line = [&](int h) { const RECT r{rx, ry, rx + rw, ry + px(h)}; ry += px(h + 3); return r; };
        auto percent = [](float v) { return std::to_wstring(int(v * 100 + 0.5f)); };
        if (view.style == stage::CEL) {
            slider(g, line(34), L"影子大小", percent(edge_), &edge_);
            slider(g, line(34), L"边缘柔和", percent(soft_), &soft_);
            slider(g, line(34), L"影子深浅", percent(dark_), &dark_);
            const RECT r = line(26);
            labeled(g, {r.left, r.top, r.left + half_, r.bottom}, icon::ECLIPSE, L"投影", [this] { view.cast = !view.cast; redraw(); }, view.cast);
            const RECT c{r.left + half_ + g4, r.top, r.right, r.bottom};
            button(g, c, L"", [this] { view.shade = host.color(); redraw(); });
            G::SolidBrush now(argb(view.shade));
            g.FillRectangle(&now, INT(c.left + px(8)), INT(c.top + px(6)), px(14), px(14));
            text(g, L"影色", {c.left + px(28), c.top, c.right, c.bottom}, px(12), ink(), 0);
        }
        if (view.style != stage::LINES) { const RECT r = line(26); labeled(g, {r.left, r.top, r.left + half_, r.bottom}, icon::PENCIL, L"加描线", [this] { view.inked = !view.inked; redraw(); }, view.inked); }
        if (lined) {
            const RECT r = line(34);
            slider(g, {r.left, r.top, r.left + half_, r.bottom}, L"粗细", percent(weight_), &weight_);
            slider(g, {r.left + half_ + g4, r.top, r.right, r.bottom}, L"内线", percent(inner_), &inner_);
        }

        // the picture
        const RECT at_{m + rail, top, b.w - m - side, b.h - low};
        const int nw = int(at_.right - at_.left), nh = int(at_.bottom - at_.top);
        if (pic && !broken) {
            if (nw != vw || nh != vh) { vw = nw; vh = nh; SetWindowPos(pic, nullptr, at_.left, at_.top, vw, vh, SWP_NOZORDER | SWP_NOACTIVATE); }
            redraw();
        } else {
            if (pic) ShowWindow(pic, SW_HIDE);
            text(g, broken ? L"显卡画面打不开。更新一下显卡驱动再试。" : L"正在准备 ...", at_, px(13), soft());
        }

        text(g, said, {m + rail + px(32), b.h - low + px(4), b.w - m - px(226), b.h - low + px(24)}, px(12), soft(), 0);
        help(g, m + rail, b.h - low + px(3), L"拖空白处或右键拖动：转　滚轮：放大　空格拖动：平移\nShift：抹平　Ctrl：反向　[ ]：大小\n移动 G　遮罩 M　管子 T　剪切 C　对称 X　正面 F　灯光 L\n管子：拖圆点改形状，Ctrl 拖圆点改粗细\n剪切：画一圈切掉，画一条线切成两半");
        x = m;
        const int by = b.h - px(38);
        labeled(g, {x, by, x + px(72), by + px(26)}, icon::LAMP, L"灯光", [this] { lamp = !lamp; said.clear(); redraw(); }, lamp);
        x += px(84);
        static const struct { const wchar_t* n; float a, b; } SIDES[] = {{L"正", 0, 0}, {L"侧", -1.5708f, 0}, {L"背", 3.14159f, 0}, {L"上", 0, 1.5708f}, {L"3/4", -0.7f, 0.12f}};
        for (const auto& s : SIDES) x = row(g, x, by, s.n, [this, s] { from_side(s.a, s.b); }) - px(2);
        x += px(8);
        slider(g, {x, b.h - px(43), x + px(120), b.h - px(7)}, L"镜头", std::to_wstring(int(24 * powf(8.0f, lens) + 0.5f)) + L" mm", &lens);
        x += px(132);
        labeled(g, {x, by, x + px(86), by + px(26)}, icon::BACKDROP, L"垫画布", [this] { behind_(); }, onto, !broken);
        const int right = b.w - m, top_ = by - px(31);
        labeled(g, {right - px(216), top_, right - px(118), top_ + px(26)}, icon::IMPORT, L"取回模型", [this] { recall_(); }, false, !broken && number_ > 0);
        labeled(g, {right - px(112), top_, right, top_ + px(26)}, icon::ROTATE, L"画布上转", [this] { on_canvas(); }, false, !broken);
        x += px(92);
        const RECT film_{x, by, x + px(74), by + px(26)};
        labeled(g, film_, icon::FILM, L"转一圈", [this, film_] { spin_(film_); }, false, !broken);
        labeled(g, {right - px(322), by, right - px(222), by + px(26)}, icon::REFRESH, L"更新图层", [this] { renew_(); }, false, !broken);
        labeled(g, {b.w - m - px(216), by, b.w - m - px(118), by + px(26)}, icon::LAYERS, L"分层放进", [this] { place_it(true); }, false, !broken);
        labeled(g, {b.w - m - px(112), by, b.w - m, by + px(26)}, icon::PLACE, L"放进画布", [this] { place_it(false); }, true, !broken);
    }

    LRESULT message(HWND h, UINT m, WPARAM a, LPARAM b) {
        const POINT p{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
        switch (m) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: ValidateRect(h, nullptr); redraw(); return 0;
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(doing == TURN || doing == SHIFT_ ? IDC_SIZEALL : tool == MOVE ? IDC_ARROW : IDC_CROSS))); return TRUE;
        case CANVAS: if (int(a) != cw || int(b) != ch) { cw = int(a); ch = int(b); redraw(); } return 0;
        case NUMBER: if (int(a) != number_) { number_ = int(a); again(); } return 0;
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
    int number_ = 0, number_put = 0;
    uint64_t print_ = 0;
    unsigned print_count = 0;
    static constexpr UINT WM_TABLET_QUERY = 0x02cc;
};
LRESULT CALLBACK Sculpt::view_proc(HWND h, UINT m, WPARAM a, LPARAM b) {
    auto* me = reinterpret_cast<Sculpt*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    return me ? me->message(h, m, a, b) : DefWindowProcW(h, m, a, b);
}
}  // namespace
win::Window& extras::sculpt() { static Sculpt w; return w; }
void extras::sculpt_unload() { onto::unload(); UnregisterClassW(VIEW, tools::module_); }
