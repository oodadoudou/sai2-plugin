#include <math.h>
#include <memory>
#include "board.h"
#include "bridge.h"
#include "cels.h"
#include "core/clay.h"
#include "core/face.h"
#include "core/film.h"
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
constexpr UINT_PTR BEGIN = 1, KEEP = 2, ROLL = 3, THUMB = 4;
constexpr UINT CANVAS = WM_APP + 1, NUMBER = WM_APP + 2;             // to the picture: how large SAI2's canvas is
enum Own { MOVE = clay::TOOLS, TUBES, SPIN, CUTS, LOCKS, RIM, STAMP, GRADE, DENSE, FACES, HANDS };
struct Name { icon::Id icon; const wchar_t* name; };
const Name TILES[] = {{icon::HEAP, L"堆"}, {icon::SWELL, L"膨胀"}, {icon::PINCH, L"捏"}, {icon::GRAB, L"抓"}, {icon::SMOOTH, L"抹平"}, {icon::FLATTEN, L"压平"}, {icon::CREASE, L"刻线"}, {icon::OIL, L"上色"}, {icon::PULL, L"拉长"}, {icon::MASK, L"遮罩"}, {icon::MOVE, L"移动"}, {icon::TUBE, L"管子"}, {icon::LATHE, L"陶轮"}, {icon::CUT, L"剪切"}, {icon::FEATHER, L"发片"}, {icon::CURVE, L"轮廓"}, {icon::STAMP, L"印花"}, {icon::BLEND, L"渐变"}, {icon::MESH, L"加密"}, {icon::FACE, L"五官"}};
const Name SHAPES_[] = {{icon::SPHERE, L"球"}, {icon::CUBE, L"方块"}, {icon::CYLINDER, L"圆柱"}, {icon::HEAD, L"人头"}, {icon::FACE, L"漫画头"}, {icon::CONE, L"圆锥"}, {icon::RING, L"圆环"}, {icon::PILL, L"胶囊"}, {icon::PLATE, L"平板"}};
const wchar_t KINDS[] = L"3D 工程和模型 (*.clay;*.obj;*.fbx;*.glb;*.gltf;*.stl;*.ply)\0*.clay;*.obj;*.fbx;*.glb;*.gltf;*.stl;*.ply\0\0";
Name kind_of(int k) {
    if (k >= 0 && k < clay::SHAPES) return SHAPES_[k];
    return k == clay::TUBE ? Name{icon::TUBE, L"管子"} : k == clay::LATHE ? Name{icon::LATHE, L"陶轮"} : k == clay::SHELL ? Name{icon::SHELL, L"外壳"} : k == clay::LOCK ? Name{icon::FEATHER, L"发片"} : Name{icon::BOX, L"模型"};
}
enum Handle { NONE, FREE, MOVE_X, MOVE_Y, MOVE_Z, TURN_X, TURN_Y, TURN_Z, TURN_V, GROW, GROW_X, GROW_Y, GROW_Z };
float wrap(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }

class Sculpt : public win::Window {
public:
    Sculpt() : Window(L"Sai2PluginSculpt", L"3D", ToolSettings::SCULPT, 1200, 820, 1000, 760) {}
private:
    HWND pic = nullptr;                 // the picture; the graphics card draws in it
    stage::Stage stage;
    clay::Work w;
    stage::View view;
    bool had = false, broken = false;   // there is clay; no card will draw it
    ULONGLONG tried = 0;
    int vw = 0, vh = 0, cw = 0, ch = 0; // the picture, SAI2's canvas
    int tool = clay::HEAP;
    bool mirror = true, invert = false, lamp = false, taper = true, apart = false, onto = false, only_ = false, clear_ = true;
    float size = 0.55f, strength = 0.5f, dense = 0.35f, lens = 0.2f, thick = 0.35f, flat_ = 0.45f, lift_ = 0.2f, flick_ = 0, fuse_ = 0, sharp_ = 0.64f;
    float edge_ = 0.5f, soft_ = 0, dark_ = 0.45f, mild_ = 0, weight_ = 0.5f, inner_ = 0.5f;
    std::wstring said, path;
    uint32_t shown = 0;                 // the colour the button shows
    unsigned kept = 0;                  // the count that was saved last

    // what the hand is doing
    enum Doing { NOTHING, BRUSH, HOLD, TURN, SHIFT_, LIGHT, POSE, STROKE, NODE, PRINT, FEEL } doing = NOTHING;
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
    V path_up{0, 0, 1};
    float glide = -1;
    std::vector<std::pair<clay::Brush, V>> painted;
    bool tubing() const { return tool == TUBES || tool == LOCKS; }
    bool brushy() const { return tool < clay::TOOLS || tool == DENSE; }
    int print_at = -1, print_hand = 0;
    std::vector<V> rim_;
    V stalk;
    unsigned rim_count = ~0u;
    int rim_part = -1, rim_print = -1;
    float grab_u = 0, grab_v = 0;
    std::vector<std::vector<clay::Print>> prints_were;
    ULONGLONG row_time = 0;
    int row_last = -1;
    V heart;
    bool has_heart = false;
    unsigned heart_count = ~0u;
    int heart_part = -1, scroll = 0;
    RECT list{};
    bool moved = false, right = false, pen = false;
    enum { FREE_, SKIN, FEATURE };
    struct Slide { RECT r; float* v; std::wstring name; int what; };
    std::vector<Slide> slides;
    float* sliding = nullptr;
    int sliding_ = FREE_, face_page = 0, spot_ = 0;
    bool spot_right = false;
    float skin_v[2] = {1, 0.5f}, face_v[clay::FEATURES] = {};
    clay::Face face_was, face_last;
    RECT slide_at{};

    float pixels() const { return float(px(6)) * powf(45.0f, size); }           // the brush's radius
    int detail() const { return int(60 * powf(7.0f, dense) + 0.5f); }

    // ---- poses
    bool acting = false, rolling = false;
    float between_ = 5.0f / 12, rate_ = 11.0f / 29;
    clay::Work reel;
    std::vector<std::unique_ptr<clay::Between>> gaps;
    unsigned roll_count = 0;
    int64_t roll_from = 0;
    int roll_at = -1;
    clay::Look roll_look;
    std::vector<std::pair<const clay::Shape_*, std::vector<uint32_t>>> thumbs;
    std::vector<uint32_t> thumb_now;
    unsigned thumb_count = ~0u;
    std::vector<RECT> chips;
    int chip = -1, chip_to = -1;
    POINT chip_from{};
    static constexpr int TW = 84, TH = 60;

    int middles() const { return int(between_ * 12 + 0.5f); }
    int rate() const { return 1 + int(rate_ * 29 + 0.5f); }
    int legs() const { const int n = int(w.m.keys.size()); return n < 2 ? 0 : settings->clay_loop ? n : n - 1; }
    int stills() const { return legs() ? legs() * (middles() + 1) + (settings->clay_loop ? 0 : 1) : 0; }
    static int64_t now_() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
    static double since_(int64_t from) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return double(now_() - from) / double(f.QuadPart); }
    void write_pose() { w.write_key(view.look, settings->clay_camera); }
    void see_pose() {
        if (!settings->clay_camera || w.m.key < 0) return;
        view.look = w.m.keys[size_t(w.m.key)].look;
        lens = min(1.0f, max(0.0f, log2f(view.look.lens / 24) / 3));
    }
    void load_reel() {
        reel = clay::Work();
        std::vector<clay::Key> keys;
        keys.swap(w.m.keys);
        try { reel.m = w.m; } catch (...) { w.m.keys.swap(keys); throw; }
        w.m.keys.swap(keys);
        reel.stale.assign(reel.m.p.size() / clay::Mesh::GROUP + 1, 0);
        reel.all_stale = true;
        gaps.clear();
        gaps.resize(size_t(legs()));
    }
    void still(int i, clay::Look* look) {
        const int each_ = middles() + 1, n = int(w.m.keys.size());
        int leg = i / each_;
        float t = float(i % each_) / float(each_);
        if (leg >= int(gaps.size())) { leg = int(gaps.size()) - 1; t = 1; }
        const clay::Key &a = w.m.keys[size_t(leg)], &b = w.m.keys[size_t((leg + 1) % n)];
        std::unique_ptr<clay::Between>& g = gaps[size_t(leg)];
        if (!g) {
            size_t held_ = 0;
            for (const auto& o : gaps) if (o) held_ += o->bytes();
            if (held_ > size_t(400) << 20) for (auto& o : gaps) o.reset();
            g = std::make_unique<clay::Between>(w.m, a, b);
        }
        if (settings->clay_ease) t = film::ease(film::GENTLE, t);
        g->at(t, &reel.m);
        reel.m.normals();
        std::fill(reel.stale.begin(), reel.stale.end(), uint8_t(1));
        if (settings->clay_camera) { const clay::Look l = stage::between(a.look, b.look, t); *look = l; }
    }
    void roll(bool on) {
        if (on == rolling) return;
        if (on) {
            if (doing != NOTHING || !legs()) return;
            write_pose();
            SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
            try { load_reel(); } catch (const std::bad_alloc&) { reel = clay::Work(); said = L"内存不够，播放不了这么大的模型。"; return; }
            roll_count = w.count; roll_from = now_(); roll_at = -1; roll_look = view.look; said.clear();
            rolling = true;
            SetTimer(self, ROLL, 10, nullptr);
            turn_over();
        } else {
            rolling = false;
            KillTimer(self, ROLL);
            if (settings->clay_camera) view.look = roll_look;
            const bool same = reel.m.p.size() == w.m.p.size() && reel.m.tri.size() == w.m.tri.size() && w.stale.size() * clay::Mesh::GROUP >= w.m.p.size() && !reel.all_stale;
            if (same && roll_count == w.count) std::fill(w.stale.begin(), w.stale.end(), uint8_t(1)); else w.all_stale = true;
            reel = clay::Work();
            gaps.clear();
            redraw();
        }
        again();
    }
    void turn_over() {
        if (!rolling) return;
        if (roll_count != w.count) { roll(false); return; }
        const int n = stills(), i = n ? int(since_(roll_from) * rate()) % n : 0;
        if (i == roll_at) return;
        roll_at = i;
        still(i, &view.look);
        redraw();
        RECT r = strip_;
        InvalidateRect(self, &r, FALSE);
    }
    void add_pose() {
        roll(false);
        const bool first = w.m.keys.empty();
        if (w.m.keys.size() >= 60) { said = L"动作太多了。"; return; }
        w.add_key(view.look, settings->clay_camera);
        said = first ? L"第 1 个记住了，现在摆第 2 个。" : L"现在摆第 " + std::to_wstring(w.m.key + 1) + L" 个。";
        redraw();
    }
    void to_pose(int k) {
        roll(false);
        if (k == w.m.key || k < 0 || k >= int(w.m.keys.size())) return;
        write_pose();
        w.to_key(k);
        see_pose();
        said.clear();
        redraw(); again();
    }
    void drop_pose() {
        roll(false);
        if (w.m.key < 0) return;
        w.drop_key(w.m.key);
        see_pose();
        said.clear();
        redraw();
    }
    static std::vector<stage::Range> ranges_of(const clay::Mesh& m) {
        std::vector<stage::Range> o;
        uint32_t c0 = 0;
        for (size_t k = 0; k < m.parts.size(); ++k) { const clay::Part& q = m.parts[k]; if (q.shown && q.corners) o.push_back({c0, q.corners, int(k), q.prints, q.shadow, q.gloss}); c0 += q.corners; }
        o.push_back({0, 0, 0, {}});
        return o;
    }
    void put_poses() {
        if (cw < 1 || ch < 1) { said = L"SAI2 里还没有打开画布。"; ask_canvas(); return; }
        if (!IsWindowEnabled(host.owner)) { said = L"SAI2 正开着一个对话框，先把它关掉。"; return; }
        roll(false);
        write_pose();
        const int n = stills();
        if (n < 2) { said = L"至少要有两个动作。"; return; }
        if (n > 120) { said = L"一共 " + std::to_wstring(n) + L" 张，太多了，把中间张数调少一点。"; return; }
        MEMORYSTATUSEX mem{};
        mem.dwLength = sizeof mem;
        GlobalMemoryStatusEx(&mem);
        if (double(cw) * ch * 8 * (n * 0.4 + 2) + double(w.m.p.size()) * 260 > double(mem.ullAvailPageFile) * 0.7) { said = L"电脑剩下的内存放不下这么多张，把画布或者张数弄小一点。"; return; }
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        redraw();
        try { load_reel(); } catch (const std::bad_alloc&) { reel = clay::Work(); said = L"内存不够。"; return; }
        auto ok = std::make_shared<bool>(false);
        const int a = cw, b = ch;
        const bool ran = bridge::run([=] {
            int x = 0, y = 0;
            if (!edits::canvas_size(&x, &y) || x != a || y != b) return;
            const auto was = edits::model_layers();
            *ok = cels::spread(L"3D 动作", L"动作", n, [=](int i, std::vector<uint16_t>* px) {
                stage::View v = view;
                v.pass = stage::WHOLE;
                still(i, &v.look);
                v.ranges = ranges_of(reel.m);
                stage.update(reel);
                return stage.picture(v, vw, vh, view.frame, a, b, px, true);
            });
            if (*ok) cels::veil(was);
        }, 300000);
        reel = clay::Work();
        gaps.clear();
        w.all_stale = true;
        redraw();
        said = ran && *ok ? L"放好了，" + std::to_wstring(n) + L" 张，在动画窗口里播放。" : L"现在放不进去：SAI2 正忙，或者画布换了。";
        if (ran && *ok) extras::flipbook().show();
    }
    bool snap(std::vector<uint32_t>* out) {
        stage::View v = view;
        v.pass = stage::WHOLE;
        v.strokes.clear();
        v.ranges = ranges_of(reel.m.parts.empty() ? w.m : reel.m);
        const int wide = vh * TW / TH, pw = px(TW), ph = px(TH);
        std::vector<uint16_t> deep;
        if (!stage.picture(v, vw, vh, {(vw - wide) / 2, 0, (vw - wide) / 2 + wide, vh}, pw, ph, &deep, false, true)) return false;
        out->resize(size_t(pw) * size_t(ph));
        for (size_t i = 0; i < out->size(); ++i) { const uint16_t* q = &deep[i * 4]; const auto c = [](int n) { return uint32_t(min(255, (n * 255 + 8192) >> 14)); }; (*out)[i] = c(q[3]) << 24 | c(q[2]) << 16 | c(q[1]) << 8 | c(q[0]); }
        return true;
    }
    const std::vector<uint32_t>* thumb_of(int k) const {
        if (k == w.m.key) return thumb_now.empty() ? nullptr : &thumb_now;
        for (const auto& t : thumbs) if (t.first == w.m.keys[size_t(k)].shape.get()) return &t.second;
        return nullptr;
    }
    void look_thumbs() {
        if (!acting || rolling || doing != NOTHING || broken || w.m.keys.empty() || vw < 8) return;
        if (thumb_count != w.count) { if (snap(&thumb_now)) again(); thumb_count = w.count; return; }
        for (size_t i = 0; i < thumbs.size();) { bool used = false; for (const clay::Key& k : w.m.keys) used |= k.shape.get() == thumbs[i].first; if (used) ++i; else thumbs.erase(thumbs.begin() + long(i)); }
        for (int k = 0; k < int(w.m.keys.size()); ++k) {
            if (thumb_of(k)) continue;
            const std::shared_ptr<const clay::Shape_> s = w.m.keys[size_t(k)].shape;
            std::vector<uint32_t> p;
            try {
                load_reel();
                const clay::Between b(w.m, w.m.keys[size_t(k)], w.m.keys[size_t(k)]);
                b.at(0, &reel.m);
                reel.m.normals();
                stage.update(reel);
                if (snap(&p)) thumbs.push_back({s.get(), p}); else thumbs.push_back({s.get(), std::vector<uint32_t>(size_t(px(TW)) * size_t(px(TH)), 0)});
            } catch (const std::bad_alloc&) { thumbs.push_back({s.get(), std::vector<uint32_t>(size_t(px(TW)) * size_t(px(TH)), 0)}); }
            reel = clay::Work();
            gaps.clear();
            w.all_stale = true;
            redraw();
            again();
            return;
        }
    }
    RECT strip_{};
    void act(G::Graphics& g, const RECT& r) {
        strip_ = r;
        chips.clear();
        const int n = int(w.m.keys.size()), tw = px(TW), th = px(TH), gap = px(6), y = r.top + px(8), add = px(62), room_ = int(r.right - r.left) - 2 * (add + gap);
        const int fits = max(1, room_ / (tw + gap)), first = n > fits ? max(0, min(n - fits, w.m.key - fits / 2)) : 0;
        int x = r.left;
        const int each_ = middles() + 1, leg = rolling && roll_at >= 0 ? roll_at / each_ : -1;
        G::SolidBrush floor(argb(host.look(theme::CANVAS))), lit(argb(ink())), under(argb(back(), 210));
        for (int k = 0; k < n; ++k) {
            if (k < first || k >= first + fits) { chips.push_back({}); continue; }
            const RECT c{x, y, x + tw, y + th};
            chips.push_back(c);
            g.FillRectangle(&floor, INT(c.left), INT(c.top), tw, th);
            if (const auto* t = thumb_of(k)) {
                if (t->size() == size_t(tw) * size_t(th)) { G::Bitmap b(tw, th, tw * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(t->data()))); g.DrawImage(&b, INT(c.left), INT(c.top), tw, th); }
            }
            const bool on = rolling ? k == leg % n : k == w.m.key;
            G::Pen edge(argb(on ? ink() : host.look(theme::BORDER)), float(px(on ? 2 : 1)));
            g.DrawRectangle(&edge, INT(c.left), INT(c.top), tw - 1, th - 1);
            g.FillRectangle(&under, INT(c.left + px(2)), INT(c.top + px(2)), px(k > 8 ? 20 : 14), px(15));
            text(g, std::to_wstring(k + 1), {c.left + px(2), c.top + px(2), c.left + px(k > 8 ? 22 : 16), c.top + px(17)}, px(11), ink());
            if (chip >= 0 && chip_to >= 0 && chip_to != chip && k == chip_to) g.FillRectangle(&lit, chip_to > chip ? INT(c.right) : INT(c.left) - px(3), INT(c.top), px(3), th);
            x += tw + gap;
        }
        tile(g, {x, y, x + add, y + th}, icon::PLUS, L"新动作", [this] { add_pose(); }, n == 0);
        const bool can = n > 1;
        tile(g, {r.right - add, y, r.right, y + th}, icon::FILM, can ? (L"放进 " + std::to_wstring(stills()) + L" 张").c_str() : L"放进动画", [this] { put_poses(); }, can, can && !broken);
        known_as(L"放进动画");
        const int by = y + th + px(8);
        x = r.left;
        labeled(g, {x, by, x + px(66), by + px(26)}, rolling ? icon::PAUSE : icon::PLAY, rolling ? L"停" : L"播放", [this] { roll(!rolling); }, rolling, can); x += px(72);
        labeled(g, {x, by, x + px(66), by + px(26)}, icon::TRASH, L"删除", [this] { drop_pose(); }, false, n > 0); known_as(L"删动作"); x += px(78);
        slider(g, {x, by - px(5), x + px(100), by + px(31)}, L"中间", std::to_wstring(middles()) + L" 张", &between_); x += px(112);
        slider(g, {x, by - px(5), x + px(100), by + px(31)}, L"速度", std::to_wstring(rate()) + L" fps", &rate_); x += px(112);
        const auto tag = [&](icon::Id id, const wchar_t* name, std::function<void()> go, bool on) { labeled(g, {x, by, x + px(66), by + px(26)}, id, name, std::move(go), on); x += px(72); };
        tag(icon::CURVE, L"缓动", [this] { settings->clay_ease = !settings->clay_ease; roll_at = -1; }, settings->clay_ease);
        tag(icon::REPEAT, L"循环", [this] { roll(false); settings->clay_loop = !settings->clay_loop; }, settings->clay_loop);
        tag(icon::VIDEO, L"镜头", [this] { roll(false); settings->clay_camera = !settings->clay_camera; }, settings->clay_camera);
    }
    int chip_at(POINT p) const { for (size_t i = 0; i < chips.size(); ++i) if (PtInRect(&chips[i], p)) return int(i); return -1; }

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
        edge_ = float(t.clay_edge) / 100; soft_ = float(t.clay_soft) / 100; dark_ = float(t.clay_dark) / 100; mild_ = float(t.clay_mild) / 100; weight_ = float(t.clay_weight) / 100; inner_ = float(t.clay_inner) / 100;
        SetTimer(self, BEGIN, 10, nullptr);
        SetTimer(self, KEEP, 20000, nullptr);
        SetTimer(self, THUMB, 300, nullptr);
        between_ = float(t.clay_between) / 12; rate_ = float(t.film_fps - 1) / 29;
        rolling = false; chip = -1; thumbs.clear(); thumb_now.clear(); thumb_count = ~0u;
    }
    void closed() override {
        roll(false);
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
        if (p.empty()) return;
        if (stuck) { std::wstring to; stuck = !set_aside(p, &to); }
        std::string d;
        if (!stuck && packed(view.look, &d) && store::write_file(p, d)) { kept = w.count; return; }
        if (said != UNKEPT) { said = UNKEPT; again(); }
    }
    static constexpr const wchar_t* UNKEPT = L"自动保存没有成功，先用「文件」里的「存工程」存一份。";
    bool stuck = false;
    bool packed(const clay::Look& l, std::string* d) const {
        try { *d = clay::save(w.m, l); } catch (const std::bad_alloc&) { return false; }
        return (long long)d->size() <= LARGEST && clay::load(*d, nullptr, nullptr);
    }
    static bool set_aside(const std::wstring& p, std::wstring* to) {
        if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) return true;
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t n[60];
        swprintf(n, 60, L"-%04d%02d%02d-%02d%02d%02d.clay", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        *to = p.substr(0, p.size() - 5) + n;
        return MoveFileExW(p.c_str(), to->c_str(), 0) != 0;
    }
    bool room(size_t gone, size_t more) {
        if (more <= gone || w.m.tri.size() - gone + more <= clay::TOTAL * 3) return true;
        said = L"没有做：全部部件加起来会超过 800 万个三角形。先把别的部件重铺得粗一点。";
        redraw();
        return false;
    }
    size_t corners(int k) const { return k >= 0 && k < int(w.m.parts.size()) ? w.m.parts[size_t(k)].corners : 0; }
    static size_t corners(const std::vector<clay::Piece>& in) { size_t n = 0; for (const clay::Piece& p : in) n += p.tri.size(); return n; }
    bool put_in(int at_, int count, std::vector<clay::Piece> in, int active, bool with = false) {
        size_t gone = 0;
        for (int k = at_; k < at_ + count; ++k) gone += corners(k);
        if (!room(gone, corners(in))) return false;
        if (w.m.parts.size() - size_t(count) + in.size() > clay::PARTS) { said = L"部件太多了。"; return false; }
        w.splice(at_, count, std::move(in), active, with);
        return true;
    }
    void keep_look() {
        ToolSettings& t = *settings;
        t.clay_style = view.style; t.clay_ink = view.inked; t.clay_cast = view.cast; t.clay_shade = int(view.shade);
        t.clay_between = middles(); t.film_fps = rate();
        t.clay_edge = int(edge_ * 100 + 0.5f); t.clay_soft = int(soft_ * 100 + 0.5f); t.clay_dark = int(dark_ * 100 + 0.5f); t.clay_mild = int(mild_ * 100 + 0.5f); t.clay_weight = int(weight_ * 100 + 0.5f); t.clay_inner = int(inner_ * 100 + 0.5f);
        store::save_tools(t);
    }
    void begin() {
        if (!had) {
            std::string d;
            clay::Mesh m;
            const std::wstring p = place();
            if (!p.empty() && store::read_file(p, &d, LARGEST) && clay::load(d, &m, &view.look)) said = L"接着上次的。";
            else {
                clay::make(clay::BALL, detail(), &m);
                plain = true;
                if (!p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    std::wstring to;
                    stuck = !set_aside(p, &to);
                    said = stuck ? L"上次的模型打不开，原文件没有动：" + p : L"上次的模型打不开，原文件留着：" + to.substr(to.rfind(L'\\') + 1) + L"（在 " + to.substr(0, to.rfind(L'\\')) + L"）";
                }
            }
            w.start(std::move(m));
            untouched = w.count;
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
        if (id == ROLL) turn_over();
        if (id == THUMB) look_thumbs();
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
        view.edge = (edge_ - 0.5f) * 1.7f; view.soft = soft_; view.dark = dark_; view.mild = mild_; view.weight = 0.4f * powf(6.25f, weight_); view.inner = inner_;
        view.behind = onto;
        if (rolling && roll_count != w.count) roll(false);
        view.ranges = ranges_of(rolling ? reel.m : w.m);
        if (rolling) { view.strokes.clear(); view.ring = false; } else overlay();
        view.frame = {};
        if (cw > 0 && ch > 0) {
            const double k = min((vw - 2 * px(14)) / double(cw), (vh - 2 * px(14)) / double(ch));
            const int fw = max(1, int(cw * k)), fh = max(1, int(ch * k));
            view.frame = {(vw - fw) / 2, (vh - fh) / 2, (vw - fw) / 2 + fw, (vh - fh) / 2 + fh};
        }
        stage.update(rolling ? reel : w);
        stage.show(view, vw, vh);
    }

    // ---- the hand on the picture
    void eye(POINT p, V* from, V* way) const { stage::Camera(view.look).ray(float(p.x - vw / 2.0) / (vh / 2.0f), float(vh / 2.0 - p.y) / (vh / 2.0f), from, way); }
    bool at(POINT p, clay::Hit* h, int only = -1) const { V from, way; eye(p, &from, &way); return w.m.hit(from, way, h, only); }
    int mine() const { return only_ ? w.active : -1; }
    float far_of(V p) const { const stage::Camera c(view.look); return max(0.05f, c.distance - c.to_eye(p).z) * c.half / (float(vh) / 2); }      // how long a pixel is there
    void drop(POINT p, float hard) {
        clay::Hit h;
        if (!at(p, &h, mine())) return;
        const bool ink = brush.tool == clay::PAINT;
        brush.radius = pixels() * far_of(h.at) * (ink ? 0.2f + 0.8f * hard : 1);
        brush.strength = strength * (ink ? min(1.0f, hard * 2.5f) : hard);
        if (tool == DENSE && brush.tool == DENSE) { painted.push_back({brush, h.at}); trail.push_back(p); }
        else if (brush.strength > 0.002f) { w.dab(brush, h.at); if (ink) painted.push_back({brush, h.at}); }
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
            if (fabsf(clay::dot(a, look)) > 0.985f) continue;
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
        if (doing == STROKE && tubing()) tube_line(path_, false);
        else if (tubing() && !lamp && w.active < int(w.m.parts.size())) tube_line(doing == NODE ? path_ : w.m.parts[size_t(w.active)].nodes, true);
        std::vector<G::PointF> l;
        for (POINT q : trail) l.push_back({float(q.x), float(q.y)});
        if (tool == SPIN && !lamp) {
            G::PointF c;
            if (screen({0, 0, 0}, &c)) {
                for (float y = 0; y < float(vh); y += float(px(14))) view.strokes.push_back({c.X, y, c.X, y + float(px(8)), 1.5f, 0xf2a33c, 0.8f});
                if (doing == STROKE) { stroke(l, 0xf2a33c, 1, float(px(2))); for (G::PointF& q : l) q.X = 2 * c.X - q.X; stroke(l, 0xf2a33c, 0.6f, float(px(2))); }
            }
        }
        if (tool == STAMP && !lamp) {
            const std::vector<G::PointF> o = outline();
            if (o.size() > 4) {
                const float k = float(px(1));
                stroke(o, 0x202020, 0.5f, 3 * k); stroke(o, 0xf2a33c, 0.95f, 1.5f * k);
                G::PointF t;
                if (screen(stalk, &t)) { stroke({o[RIMS / 2], t}, 0xf2a33c, 0.95f, 1.5f * k); blob(t, 6 * k, 0xffffff); blob(t, 4 * k, 0xf2a33c); }
                for (int i = 0; i < 4; ++i) { blob(o[size_t(i * RIMS)], 5 * k, 0xffffff); blob(o[size_t(i * RIMS)], 3 * k, 0x8a8a8a); }
            }
        }
        if (tool == GRADE && doing == STROKE && l.size() > 1) {
            const uint32_t a = host.color() & 0xffffff, b = clear_ ? 0xffffff : other_color();
            stroke({l[0], l.back()}, 0x202020, 0.6f, float(px(5)));
            for (int i = 0; i < 24; ++i) { const float t = float(i) / 24, u = float(i + 1) / 24; stroke({{l[0].X + (l.back().X - l[0].X) * t, l[0].Y + (l.back().Y - l[0].Y) * t}, {l[0].X + (l.back().X - l[0].X) * u, l[0].Y + (l.back().Y - l[0].Y) * u}}, mix(a, b, double(t)), 1, float(px(3))); }
            blob(l[0], float(px(6)), 0xffffff); blob(l[0], float(px(5)), a); blob(l.back(), float(px(6)), 0xffffff); blob(l.back(), float(px(5)), b);
        }
        if (tool == DENSE && doing == BRUSH && l.size() > 1) stroke(l, 0xf2a33c, 0.35f, pixels() * 2);
        if (tool == RIM && doing == STROKE && l.size() > 1) stroke(l, 0xf2a33c, 1, float(px(2)));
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
    uint32_t other_color() const { return (host.second ? host.second() : 0xffffff) & 0xffffff; }

    // ---- pictures printed on it
    static constexpr int RIMS = 12;
    clay::Print* chosen_print() {
        if (w.active >= int(w.m.parts.size())) return nullptr;
        auto& all = w.m.parts[size_t(w.active)].prints;
        return w.m.parts[size_t(w.active)].shown && print_at >= 0 && print_at < int(all.size()) ? &all[size_t(print_at)] : nullptr;
    }
    V on_part(const clay::Print& q, float u, float v, float deep) const {
        const V d = q.way(u, v);
        const float l = clay::length(d);
        clay::Hit h;
        return l > 0 && w.m.hit(q.eye, d * (1 / l), &h, w.active) && h.t / l > q.near_ && h.t / l < q.far_ ? h.at : q.eye + d * deep;
    }
    std::vector<G::PointF> outline() {
        const clay::Print* q = chosen_print();
        if (!q) return {};
        if (rim_count != w.count || rim_part != w.active || rim_print != print_at || doing == PRINT) {
            rim_count = w.count; rim_part = w.active; rim_print = print_at;
            const V mid = on_part(*q, 0.5f, 0.5f, (q->near_ + q->far_) / 2);
            float a, b, deep = (q->near_ + q->far_) / 2;
            if (!q->put(mid, &a, &b, &deep)) deep = (q->near_ + q->far_) / 2;
            rim_.clear();
            static const float C[5][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}};
            for (int i = 0; i < 4; ++i) for (int k = 0; k < RIMS; ++k) { const float t = float(k) / RIMS; rim_.push_back(on_part(*q, C[i][0] + (C[i + 1][0] - C[i][0]) * t, C[i][1] + (C[i + 1][1] - C[i][1]) * t, deep)); }
            rim_.push_back(rim_[0]);
            const V top = q->eye + q->way(0.5f, 0) * deep, centre_ = q->eye + q->way(0.5f, 0.5f) * deep;
            stalk = rim_[size_t(RIMS / 2)] + clay::unit(top - centre_) * (float(px(26)) * far_of(top));
        }
        std::vector<G::PointF> o;
        G::PointF c;
        for (const V& v : rim_) if (screen(v, &c)) o.push_back(c);
        if (o.size() != rim_.size()) o.clear();
        return o;
    }
    int print_handle(POINT p) {
        const std::vector<G::PointF> o = outline();
        if (o.empty()) return 0;
        const auto near_ = [&](G::PointF q) { return hypotf(q.X - float(p.x), q.Y - float(p.y)) < float(px(11)); };
        G::PointF t;
        if (screen(stalk, &t) && near_(t)) return 3;
        for (int i = 0; i < 4; ++i) if (near_(o[size_t(i * RIMS)])) return 2;
        return 0;
    }
    int print_under(const clay::Hit& h) const {
        const auto& all = w.m.parts[size_t(h.part)].prints;
        for (int i = int(all.size()); i--;) { float u, v, d; if (all[size_t(i)].put(h.at, &u, &v, &d) && (!all[size_t(i)].face || clay::spot(*all[size_t(i)].face, u, v)) && u > 0 && v > 0 && u < 1 && v < 1 && d > all[size_t(i)].near_ && d < all[size_t(i)].far_ && clay::dot(h.normal, clay::unit(all[size_t(i)].eye - h.at)) > 0.1f) return i; }
        return -1;
    }
    template <class F> void each_twin(F f) {
        clay::Print* q = chosen_print();
        if (!q) return;
        const int pair = q->pair;
        for (int k = 0; k < int(w.m.parts.size()); ++k) for (clay::Print& o : w.m.parts[size_t(k)].prints) if (&o == q || (pair && o.pair == pair)) f(k, o);
    }
    void begin_print(POINT p, int hand_, const clay::Hit& h) {
        print_hand = hand_;
        w.begin_prints();
        prints_were.clear();
        for (const clay::Part& q : w.m.parts) prints_were.push_back(q.prints);
        const clay::Print* q = chosen_print();
        float d;
        if (hand_ == 1) q->put(h.at, &grab_u, &grab_v, &d);
        G::PointF c;
        screen(on_part(*q, 0.5f, 0.5f, (q->near_ + q->far_) / 2), &c);
        middle_ = c;
        turned = 0;
        turned_at = atan2f(c.Y - float(p.y), float(p.x) - c.X);
        doing = PRINT;
    }
    G::PointF middle_;
    void print_to(POINT p, bool even) {
        clay::Hit h;
        float u = 0, v = 0, d = 0, k = 1, a = 0;
        const clay::Print& was = prints_were[size_t(w.active)][size_t(print_at)];
        if (print_hand == 1 && (!at(p, &h, w.active) || !was.put(h.at, &u, &v, &d))) return;
        if (print_hand == 2) k = min(30.0f, max(0.03f, hypotf(float(p.x) - middle_.X, float(p.y) - middle_.Y) / max(2.0f, hypotf(float(down.x) - middle_.X, float(down.y) - middle_.Y))));
        if (print_hand == 3) {
            const float now = atan2f(middle_.Y - float(p.y), float(p.x) - middle_.X);
            turned += wrap(now - turned_at);
            turned_at = now;
            a = even ? roundf(turned / 0.2617994f) * 0.2617994f : turned;
            G::PointF x, y, o;
            const float deep = (was.near_ + was.far_) / 2;
            if (screen(was.eye + was.way(0.5f, 0.5f) * deep, &o) && screen(was.eye + was.way(0.6f, 0.5f) * deep, &x) && screen(was.eye + was.way(0.5f, 0.6f) * deep, &y) && (x.X - o.X) * (y.Y - o.Y) - (x.Y - o.Y) * (y.X - o.X) < 0) a = -a;
        }
        for (int j = 0; j < int(w.m.parts.size()); ++j) w.m.parts[size_t(j)].prints = prints_were[size_t(j)];
        each_twin([&](int part, clay::Print& o) {
            if (print_hand == 1) o.slide(grab_u - u, grab_v - v); else if (print_hand == 2) o.grow(k); else o.turn(-a);
            w.m.fit(part, &o, 12);
        });
    }
    static bool trimmed(const win::Picture& p, std::shared_ptr<const clay::Picture>* out, float* crop) {
        int x0 = p.w, y0 = p.h, x1 = 0, y1 = 0;
        for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) if (p.px[size_t(y) * size_t(p.w) + size_t(x)] >> 24 > 3) { x0 = min(x0, x); x1 = max(x1, x + 1); y0 = min(y0, y); y1 = max(y1, y + 1); }
        if (x1 <= x0) return false;
        x0 = max(0, x0 - 2); y0 = max(0, y0 - 2); x1 = min(p.w, x1 + 2); y1 = min(p.h, y1 + 2);
        const int n = (max(x1 - x0, y1 - y0) + 2047) / 2048;
        auto q = std::make_shared<clay::Picture>();
        q->w = (x1 - x0 + n - 1) / n; q->h = (y1 - y0 + n - 1) / n;
        q->px.resize(size_t(q->w) * size_t(q->h));
        for (int y = 0; y < q->h; ++y) for (int x = 0; x < q->w; ++x) {
            uint32_t s[4] = {}, all = 0;
            for (int b = 0; b < n; ++b) for (int a = 0; a < n; ++a) {
                const int fx = x0 + x * n + a, fy = y0 + y * n + b;
                const uint32_t c = fx < x1 && fy < y1 ? p.px[size_t(fy) * size_t(p.w) + size_t(fx)] : 0, k = c >> 24;
                s[3] += k; s[0] += (c & 255) * k; s[1] += (c >> 8 & 255) * k; s[2] += (c >> 16 & 255) * k; ++all;
            }
            if (s[3]) q->px[size_t(y) * size_t(q->w) + size_t(x)] = (s[3] / all) << 24 | s[2] / s[3] << 16 | s[1] / s[3] << 8 | s[0] / s[3];
        }
        crop[0] = float(x0) / float(p.w); crop[1] = float(y0) / float(p.h); crop[2] = float(q->w * n) / float(p.w); crop[3] = float(q->h * n) / float(p.h);
        *out = q;
        return true;
    }
    bool layer_picture(std::shared_ptr<const clay::Picture>* out, float* crop) {
        if (!IsWindowEnabled(host.owner)) { said = L"SAI2 正开着一个对话框，先把它关掉。"; return false; }
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        struct Got { win::Picture p; bool ok = false, model = false; int w = 0, h = 0; };
        auto g = std::make_shared<Got>();
        if (!cels::read([g] { g->model = edits::on_model(); if (!g->model) g->ok = cels::drawn(&g->p); edits::canvas_size(&g->w, &g->h); return true; })) { said = L"SAI2 正忙，等一下再点。"; return false; }
        if (g->model) { said = L"现在选中的是 3D 图层，先选你画的那一层。"; return false; }
        if (!g->ok) { said = L"先在 SAI2 里选中要印的图层。"; return false; }
        if (g->w > 0 && g->h > 0) { cw = g->w; ch = g->h; redraw(); }
        if (!trimmed(g->p, out, crop)) { said = L"这个图层是空的。"; return false; }
        return true;
    }
    bool file_picture(const std::wstring& path_, std::shared_ptr<const clay::Picture>* out) {
        win::Picture p;
        float crop[4];
        if (!win::load(path_, 4096, &p)) { said = L"这张图片打不开。"; return false; }
        if (!trimmed(p, out, crop)) { said = L"这张图片是空的。"; return false; }
        return true;
    }
    clay::Print from_view(float x0, float y0, float x1, float y1) const {
        const stage::Camera c(view.look);
        const float k = float(vh) / 2, a = ((x0 + x1) / 2 - float(vw) / 2) / k - c.x, b = (float(vh) / 2 - (y0 + y1) / 2) / k - c.y;
        return clay::Print::project(c.from_eye({0, 0, c.distance}), c.from_eye({1, 0, 0}), c.from_eye({0, 1, 0}), c.from_eye({0, 0, -1}), a * c.half, b * c.half, (x1 - x0) / 2 / k * c.half, (y1 - y0) / 2 / k * c.half, 0);
    }
    void colored() { if (view.style != stage::COLOR && view.style != stage::CEL && view.style != stage::PLAIN) view.style = stage::COLOR; }
    void stamp_(const std::shared_ptr<const clay::Picture>& of, const float* crop) {
        if (w.active >= int(w.m.parts.size()) || !w.m.parts[size_t(w.active)].shown) { said = L"先选一个看得见的部件。"; return; }
        if (w.m.parts[size_t(w.active)].prints.size() + 1 >= clay::PRINTS) { said = L"这个部件上的印花满了，先删掉几个。"; return; }
        clay::Print q;
        clay::Hit h;
        bool there = false;
        if (crop && view.frame.right > view.frame.left) {
            const float fw = float(view.frame.right - view.frame.left), fh = fw * float(ch) / float(cw), x = float(view.frame.left) + crop[0] * fw, y = float(view.frame.top) + crop[1] * fh;
            q = from_view(x, y, x + crop[2] * fw, y + crop[3] * fh);
            for (int i = 0; i < 25 && !there; ++i) there = at({LONG(x + crop[2] * fw * (0.1f + 0.2f * float(i % 5))), LONG(y + crop[3] * fh * (0.1f + 0.2f * float(i / 5)))}, &h, w.active);
            if (there) std::copy(crop, crop + 4, q.crop);
        }
        if (!there) {
            uint32_t p0, p1;
            w.m.range(w.active, &p0, &p1);
            G::PointF a(1e9f, 1e9f), b(-1e9f, -1e9f), c;
            for (uint32_t i = p0; i < p1; i += 1 + (p1 - p0) / 20000) if (screen(w.m.p[i], &c)) { a = {min(a.X, c.X), min(a.Y, c.Y)}; b = {max(b.X, c.X), max(b.Y, c.Y)}; }
            const float half_ = min(b.X - a.X, b.Y - a.Y) * 0.22f, k = half_ / float(max(of->w, of->h)), x = (a.X + b.X) / 2, y = (a.Y + b.Y) / 2;
            if (!(half_ > 1)) { said = L"先选一个看得见的部件。"; return; }
            q = from_view(x - k * float(of->w), y - k * float(of->h), x + k * float(of->w), y + k * float(of->h));
        }
        q.of = of;
        w.m.fit(w.active, &q);
        const V mid = on_part(q, 0.5f, 0.5f, (q.near_ + q.far_) / 2);
        const float deep = (q.near_ + q.far_) / 2, wide = clay::length(q.way(1, 0.5f) - q.way(0, 0.5f)) * deep;
        const int other = mirror ? w.twin(w.active) : -1;
        const bool two = mirror && fabsf(mid.x) > wide * 0.3f;
        w.begin_prints();
        clay::Print o = q.through(FLIP);
        if (two) { int most = 0; for (const clay::Part& p : w.m.parts) for (const clay::Print& r : p.prints) most = max(most, r.pair); q.pair = o.pair = most + 1; }
        w.m.parts[size_t(w.active)].prints.push_back(q);
        print_at = int(w.m.parts[size_t(w.active)].prints.size()) - 1;
        if (two) { const int k = other >= 0 ? other : w.active; if (w.m.parts[size_t(k)].prints.size() < clay::PRINTS) w.m.parts[size_t(k)].prints.push_back(o); }
        w.end();
        tool = STAMP;
        lamp = false;
        colored();
        said = there || !crop ? L"印好了，可以直接拖。" : L"画不在部件上，先放在中间，可以拖。";
        redraw();
    }
    void print_layer() { std::shared_ptr<const clay::Picture> p; float crop[4]; if (layer_picture(&p, crop)) stamp_(p, crop); }
    void print_file(const std::wstring& path_) { std::shared_ptr<const clay::Picture> p; if (file_picture(path_, &p)) stamp_(p, nullptr); }
    void ask_print() { std::wstring p; if (form::file(self, false, L"选一张图片", win::PICTURES, L"png", &p)) print_file(p); }
    void swap_print() {
        std::shared_ptr<const clay::Picture> p;
        float crop[4];
        const clay::Print* q = chosen_print();
        if (!q || !layer_picture(&p, crop) || !(q = chosen_print())) return;
        const bool placed = q->crop[2] > 0;
        const float was = float(q->of->w) / float(q->of->h), now = float(p->w) / float(p->h);
        w.begin_prints();
        each_twin([&](int part, clay::Print& o) {
            if (placed) { o.frame((crop[0] - o.crop[0]) / o.crop[2], (crop[1] - o.crop[1]) / o.crop[3], crop[2] / o.crop[2], crop[3] / o.crop[3]); std::copy(crop, crop + 4, o.crop); }
            else o.frame(0.5f - now / was / 2, 0, now / was, 1);
            o.of = p;
            o.face.reset();
            w.m.fit(part, &o);
        });
        w.end();
        said = L"换好了。";
        redraw();
    }
    void print_again() {
        const clay::Print* q = chosen_print();
        if (!q) return;
        const stage::Camera c(view.look);
        const V eye_ = c.from_eye({0, 0, c.distance}), mid = on_part(*q, 0.5f, 0.5f, (q->near_ + q->far_) / 2);
        float a, b, deep = 0;
        q->put(mid, &a, &b, &deep);
        const V right_ = (q->way(1, 0.5f) - q->way(0, 0.5f)) * deep, down_ = (q->way(0.5f, 1) - q->way(0.5f, 0)) * deep, o = c.to_eye(mid), r = c.to_eye(right_);
        const float z = c.distance - o.z;
        if (z < 0.05f) return;
        const bool turned_ = q->flipped();
        const float hx = clay::length(right_) / 2 / z * (turned_ ? -1.0f : 1.0f), hy = clay::length(down_) / 2 / z, angle = hypotf(r.x, r.y) > 0.2f * clay::length(right_) ? atan2f(turned_ ? -r.y : r.y, turned_ ? -r.x : r.x) : 0;
        clay::Print n = clay::Print::project(eye_, c.from_eye({1, 0, 0}), c.from_eye({0, 1, 0}), c.from_eye({0, 0, -1}), o.x / z, o.y / z, hx, hy, angle);
        n.of = q->of; n.face = q->face; n.pair = q->pair;
        std::copy(q->crop, q->crop + 4, n.crop);
        const int mine_ = w.active, at_ = print_at;
        w.begin_prints();
        const clay::Print pair_ = n.through(FLIP);
        each_twin([&](int part, clay::Print& t) { const bool self_ = part == mine_ && &t == &w.m.parts[size_t(mine_)].prints[size_t(at_)]; const int id = t.pair; t = self_ ? n : pair_; t.pair = id; w.m.fit(part, &t); });
        w.end();
        redraw();
    }
    void drop_print() {
        const clay::Print* q = chosen_print();
        if (!q) return;
        const int pair = q->pair, mine_ = w.active, at_ = print_at;
        w.begin_prints();
        for (int k = 0; k < int(w.m.parts.size()); ++k) {
            auto& all = w.m.parts[size_t(k)].prints;
            for (int i = int(all.size()); i--;) if ((k == mine_ && i == at_) || (pair && all[size_t(i)].pair == pair)) all.erase(all.begin() + i);
        }
        w.end();
        print_at = -1;
        redraw();
    }
    // ---- eyes, brows and a mouth drawn on a head
    int face_of(int part) const {
        if (part < 0 || part >= int(w.m.parts.size())) return -1;
        const auto& all = w.m.parts[size_t(part)].prints;
        for (int i = int(all.size()); i--;) if (all[size_t(i)].face) return i;
        return -1;
    }
    const clay::Face* face_here() const { const int i = face_of(w.active); return i < 0 ? nullptr : w.m.parts[size_t(w.active)].prints[size_t(i)].face.get(); }
    void wear_face(const clay::Face& f, bool rough = false) {
        const int i = face_of(w.active);
        if (i < 0) return;
        clay::Print& q = w.m.parts[size_t(w.active)].prints[size_t(i)];
        auto n = std::make_shared<clay::Face>(f);
        n->settle();
        if (*n == *q.face) return;
        q.of = rough ? std::make_shared<const clay::Picture>(clay::draw(*n, 1024)) : clay::drawn(*n);
        q.face = n;
        face_last = *n;
    }
    void end_face() {
        const int i = face_of(w.active);
        if (i >= 0) { clay::Print& q = w.m.parts[size_t(w.active)].prints[size_t(i)]; q.of = clay::drawn(*q.face); }
        w.end();
        redraw(); again();
    }
    template <class F> bool edit_face(F f) {
        if (!face_here()) return false;
        clay::Face n = *face_here();
        if (!f(&n)) return false;
        roll(false);
        w.begin_prints();
        wear_face(n);
        w.end();
        again(); redraw();
        return true;
    }
    void add_face() {
        if (w.active >= int(w.m.parts.size()) || !w.m.parts[size_t(w.active)].shown) { said = L"先选一个看得见的部件。"; return; }
        if (w.m.parts[size_t(w.active)].prints.size() >= clay::PRINTS) { said = L"这个部件上的印花满了，先删掉几个。"; return; }
        roll(false);
        clay::Print q;
        if (!clay::give_face(w.m, w.active, face_last, &q)) return;
        w.begin_prints();
        w.m.parts[size_t(w.active)].prints.push_back(q);
        w.end();
        colored();
        said.clear();
        redraw();
    }
    void drop_face() {
        const int i = face_of(w.active);
        if (i < 0) return;
        roll(false);
        w.begin_prints();
        auto& all = w.m.parts[size_t(w.active)].prints;
        all.erase(all.begin() + i);
        w.end();
        print_at = -1;
        redraw();
    }
    void face_tool() {
        colored();
        if (face_here()) return;
        for (int k = 0; k < int(w.m.parts.size()); ++k) if (face_of(k) >= 0) { w.active = k; print_at = -1; return; }
        add_face();
    }
    bool save_face(const std::wstring& path_) {
        const bool ok = store::write_file(path_, theme::utf8(clay::words(*face_here())));
        said = ok ? L"存好了。" : L"存不进去。";
        return ok;
    }
    bool load_face(const std::wstring& path_) {
        std::string s;
        bool ok = store::read_file(path_, &s, 65536);
        ok = ok && edit_face([&](clay::Face* f) { return clay::read(theme::wide(s), f); });
        said = ok ? L"换好了。" : L"这个文件里没有五官。";
        return ok;
    }
    void ask_face(bool save) {
        static const wchar_t KIND[] = L"五官 (*.face)\0*.face\0\0";
        std::wstring p;
        if (!face_here() || !form::file(self, save, save ? L"存五官" : L"换五官", KIND, L"face", &p) || !face_here()) return;
        if (save) save_face(p); else load_face(p);
    }
    void feel(POINT p) {
        clay::Hit h;
        float u, v, d;
        const int i = face_of(w.active);
        if (i < 0 || !at(p, &h, w.active) || !w.m.parts[size_t(w.active)].prints[size_t(i)].put(h.at, &u, &v, &d)) return;
        clay::Face f = face_was;
        const float x = u - grab_u, y = grab_v - v;
        if (spot_ == clay::ON_EYE) { f.v[clay::EYE_APART] += (spot_right ? 2 : -2) * x; f.v[clay::EYE_AT] += y; }
        if (spot_ == clay::ON_BROW) f.v[clay::BROW_UP] += y * f.tall / f.v[clay::EYE_WIDE];
        if (spot_ == clay::ON_LIPS) f.v[clay::LIPS_AT] += y;
        wear_face(f, true);
    }
    void begin_change(int what) {
        if (what == FREE_) return;
        roll(false);
        if (what == SKIN) w.begin_skin(w.active); else w.begin_prints();
    }
    void change(const float* v, int what) {
        if (what == SKIN && w.active < int(w.m.parts.size())) { clay::Part& q = w.m.parts[size_t(w.active)]; (v == skin_v ? q.shadow : q.gloss) = roundf(*v * 100) / 100; redraw(); }
        if (what == FEATURE && face_here()) {
            const ptrdiff_t i = v - face_v;
            const clay::Trait& t = clay::TRAITS[i];
            const float k = t.shown >= 100 ? float(t.shown) : t.shown ? 2.0f : 1.0f;
            clay::Face f = *face_here();
            f.v[i] = roundf((t.low + (t.high - t.low) * *v) * k) / k;
            wear_face(f, true);
            redraw();
        }
    }
    void own_pairs(std::vector<clay::Piece>* in) const {
        int most = 0;
        for (const clay::Part& p : w.m.parts) for (const clay::Print& r : p.prints) most = max(most, r.pair);
        for (clay::Piece& p : *in) for (clay::Print& r : p.part.prints) if (r.pair) r.pair += most;
    }
    void end_grade() {
        const std::vector<POINT> t = std::move(trail);
        trail.clear();
        if (t.size() < 2 || w.active >= int(w.m.parts.size())) return;
        clay::Hit h;
        V a_, b_;
        const stage::Camera c(view.look);
        const V mid = at(t[0], &h, w.active) || at(t.back(), &h, w.active) ? h.at : find_heart() ? heart : V{};
        const float z = c.to_eye(mid).z;
        const auto place_ = [&](POINT p) { V from, way; eye(p, &from, &way); return from + way * ((z - c.to_eye(from).z) / min(-1e-4f, c.to_eye(way).z)); };
        a_ = place_(t[0]); b_ = place_(t.back());
        w.grade(a_, b_, host.color() & 0xffffff, other_color(), clear_, mirror);
        colored();
    }
    void end_dense() {
        trail.clear();
        if (painted.empty()) return;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        const int then = w.active, pair = mirror ? w.twin(then) : -1;
        std::vector<V> at_, flip;
        float reach = 0;
        for (const auto& d : painted) { at_.push_back(d.second); flip.push_back({-d.second.x, d.second.y, d.second.z}); reach = max(reach, d.first.radius); }
        painted.clear();
        bool with = false, full = false;
        for (int k : {then, pair}) {
            if (k < 0) continue;
            std::vector<uint8_t> on = w.near_to(k == then ? at_ : flip, reach, k);
            if (mirror && pair < 0) { const std::vector<uint8_t> o = w.near_to(flip, reach, k); for (size_t i = 0; i < on.size(); ++i) on[i] |= o[i]; }
            clay::Piece p = w.m.piece(k);
            double sum = 0;
            size_t n = 0;
            for (size_t t = 0; t < p.tri.size(); t += 3) if (on[p.tri[t]] || on[p.tri[t + 1]] || on[p.tri[t + 2]]) for (size_t i = 0; i < 3; ++i) { sum += double(clay::length(p.p[p.tri[t + i]] - p.p[p.tri[t + (i + 1) % 3]])); ++n; }
            if (!n) continue;
            if (p.tri.size() / 3 + n / 3 * 4 > clay::MOST / 2 || w.m.tri.size() / 3 + n / 3 * 4 > clay::TOTAL) { full = true; continue; }
            if (!clay::refine(&p, max(0.0012f, float(sum / double(n)) * 0.62f), &on)) continue;
            p.part.nodes.clear();
            if (put_in(k, 1, {std::move(p)}, then, with)) with = true; else full = true;
        }
        said = with ? L"这里变细了，再涂一遍会更细。" : full ? L"三角形太多了，不能再细。" : L"这里已经够细了。";
    }
    std::wstring label(int k) const {
        const clay::Part& p = w.m.parts[size_t(k)];
        int n = 1;
        for (int o = 0; o < k; ++o) n += p.name.empty() ? w.m.parts[size_t(o)].kind == p.kind : w.m.parts[size_t(o)].name == p.name;
        if (p.name.empty()) return kind_of(p.kind).name + (L" " + std::to_wstring(n));
        return theme::wide(p.name) + (n > 1 ? L" " + std::to_wstring(n) : L"");
    }
    void call_it(std::wstring n) {
        std::wstring o;
        for (wchar_t c : n) if (c >= 32 && o.size() < 24) o += c;
        while (!o.empty() && o.back() == L' ') o.pop_back();
        w.name(w.active, theme::utf8(o));
        again();
    }
    void rename_() {
        if (w.active >= int(w.m.parts.size())) return;
        std::vector<form::Field> f{{L"名字", theme::wide(w.m.parts[size_t(w.active)].name)}};
        f[0].may_be_empty = true;
        if (form::ask(self, L"改名", &f)) call_it(f[0].value);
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
        if (tool == LOCKS && path_.size() > 1) {
            const auto at_depth = [&](float z) { return from + way * ((z - c.to_eye(from).z) / min(-1e-4f, c.to_eye(way).z)); };
            const V last = c.to_eye(path_.back().at), before = c.to_eye(path_[path_.size() - 2].at);
            const bool on = w.m.hit(from, way, &h, -1, clay::LOCK);
            const V a = c.to_eye(at_depth(last.z));
            const float step = hypotf(a.x - last.x, a.y - last.y), went = max(1e-5f, hypotf(last.x - before.x, last.y - before.y));
            const V n = c.to_eye(h.normal) - c.to_eye(V{}), m = c.to_eye(path_[path_.size() - min<size_t>(path_.size(), 6)].up) - c.to_eye(V{});
            const float lean = min(max(hypotf(n.x, n.y) / max(0.05f, n.z), hypotf(m.x, m.y) / max(0.05f, m.z)), hypotf(m.x, m.y) / max(0.05f, m.z) * 1.5f + 0.5f);
            const float fall_ = on ? last.z - c.to_eye(h.at).z : 1e9f;
            if (fall_ > step * (lean * 1.6f + 0.4f) + 0.004f) {
                glide = path_.size() > 6 && glide < 0 ? min(0.45f, max(0.0f, (last.z - before.z) / went)) : max(0.0f, glide);
                q = at_depth(last.z - glide * step);
                path_.push_back({q, max(0.004f, pixels() * far_of(q) * hard), path_up});
                return;
            }
            if (on) glide = -1;
        } else glide = -1;
        if (w.m.hit(from, way, &h, -1, tool == LOCKS ? int(clay::LOCK) : -1) || (tool == LOCKS && path_.empty() && w.m.hit(from, way, &h))) { path_up = h.normal; q = tool == LOCKS ? h.at : h.at + h.normal * (pixels() * far_of(h.at) * hard * 0.5f); path_depth = c.to_eye(q).z; }
        else { const float z0 = c.to_eye(from).z, dz = c.to_eye(way).z; q = from + way * ((path_depth - z0) / min(-1e-4f, dz)); }
        path_.push_back({q, max(0.004f, pixels() * far_of(q) * hard), tool == LOCKS ? path_up : V{}});
    }
    static void face_out(std::vector<clay::Node>& s) {
        const size_t n = s.size();
        std::vector<V> want(n);
        size_t first = n;
        float best = 0;
        auto along = [&](size_t i) { return clay::unit(s[min(i + 1, n - 1)].at - s[i ? i - 1 : 0].at); };
        for (size_t i = 0; i < n; ++i) { const V t = along(i); want[i] = s[i].up - t * clay::dot(s[i].up, t); const float l = clay::length(want[i]); if (first == n && l > 0.6f) first = i; best = max(best, l); }
        if (best < 0.05f) return;
        if (first == n) for (size_t i = 0; i < n; ++i) if (clay::length(want[i]) == best) first = i;
        V up = clay::unit(want[first]);
        s[first].up = up;
        auto carry = [&](size_t i) { const V t = along(i); const float l = clay::length(want[i]); V u = up - t * clay::dot(up, t); if (clay::length(u) < 0.05f) u = want[i]; up = clay::unit(clay::unit(u) + want[i] * (l > 0.5f && clay::dot(u, want[i]) > 0 ? (l - 0.5f) * 0.8f : 0)); s[i].up = up; };
        for (size_t i = first; i-- > 0;) carry(i);
        up = s[first].up;
        for (size_t i = first + 1; i < n; ++i) carry(i);
        for (int turn_ = 0; turn_ < 12; ++turn_) for (size_t i = 0; i < n; ++i) s[i].up = clay::unit(s[i].up * 2 + s[i ? i - 1 : 0].up + s[min(i + 1, n - 1)].up);
    }
    void end_tube() {
        std::vector<clay::Node> s = path_;
        path_.clear();
        if (s.size() < 2) return;
        int calm_ = 4;
        if (tool == LOCKS) {
            float way = 0, r = 0;
            for (size_t i = 0; i < s.size(); ++i) { if (i) way += clay::length(s[i].at - s[i - 1].at); r += s[i].r; }
            const float reach = way > 0 ? 0.4f * r / way : 0;
            calm_ = min(120, max(4, int(2 * reach * reach)));
        }
        for (int turn_ = 0; turn_ < calm_; ++turn_) for (size_t i = 1; i + 1 < s.size(); ++i) { s[i].at = s[i].at * 0.5f + (s[i - 1].at + s[i + 1].at) * 0.25f; s[i].r = s[i].r * 0.5f + (s[i - 1].r + s[i + 1].r) * 0.25f; }
        float way = 0, r = 0;
        for (size_t i = 0; i < s.size(); ++i) { if (i) way += clay::length(s[i].at - s[i - 1].at); r += s[i].r; }
        r /= float(s.size());
        if (way < r * 0.5f) return;
        const bool strip = tool == LOCKS;
        if (strip) face_out(s);
        const int n = strip ? min(18, max(12, int(way / r + 0.5f))) : min(14, max(2, int(way / (r * 3) + 0.5f)));
        std::vector<clay::Node> o;
        float gone = 0;
        size_t i = 1;
        for (int k = 0; k <= n; ++k) {
            const float along_ = strip ? 1 - powf(1 - float(k) / float(n), 1.4f) : float(k) / float(n), want = way * along_;
            while (i + 1 < s.size() && gone + clay::length(s[i].at - s[i - 1].at) < want) { gone += clay::length(s[i].at - s[i - 1].at); ++i; }
            const float l = clay::length(s[i].at - s[i - 1].at), t = l > 0 ? min(1.0f, (want - gone) / l) : 0, e = along_;
            if (strip) {
                clay::Node q{s[i - 1].at + (s[i].at - s[i - 1].at) * t, s[i - 1].r + (s[i].r - s[i - 1].r) * t, clay::unit(s[i - 1].up + (s[i].up - s[i - 1].up) * t), 0.12f + 0.88f * flat_};
                const float in_ = min(1.0f, e / 0.45f), rise = in_ * in_ * (3 - 2 * in_), wide = taper ? (0.8f + 0.35f * rise) * powf(max(0.0f, 1 - powf(e, 1.4f * powf(4.5f, 1 - sharp_))), 0.6f + 0.4f * min(1.0f, sharp_ / 0.64f)) : 1;
                q.at = q.at + q.up * (r * (taper ? -q.flat * (1 - rise) * 1.08f : 0) + 0.35f * lift_ * lift_ * rise + r * flick_ * 2.5f * e * e * e);
                q.r = max(0.004f, q.r * wide);
                o.push_back(q);
                continue;
            }
            o.push_back({s[i - 1].at + (s[i].at - s[i - 1].at) * t, (s[i - 1].r + (s[i].r - s[i - 1].r) * t) * (taper ? max(0.05f, min(1.0f, 0.6f + e * 2) * sqrtf(max(0.0f, 1 - e * e))) : 1)});
        }
        clay::Piece one = clay::tube(o);
        for (uint32_t& c : one.color) c = view.style == stage::GREY ? clay::BARE : host.color();
        float off = 0;
        for (const clay::Node& q : o) off = max(off, fabsf(q.at.x) - q.r * 0.7f);
        std::vector<clay::Piece> in{one};
        if (mirror && off > 0) in.push_back(clay::moved(one, FLIP));
        const int at_ = int(w.m.parts.size());
        put_in(at_, 0, std::move(in), at_);
    }
    void end_node() {
        const std::vector<clay::Node> n = path_;
        path_.clear();
        const int k = w.active, o = mirror ? w.twin(k) : -1;
        auto again_ = [&](int part, const clay::Piece& p, bool with) { clay::Piece q = p; uint32_t p0, p1; w.m.range(part, &p0, &p1); const uint32_t c = p1 > p0 ? w.m.color[p0] & 0xffffff : clay::BARE; for (uint32_t& v : q.color) v = c; q.part.like(w.m.parts[size_t(part)]); w.splice(part, 1, {q}, k, with); };
        const clay::Piece one = clay::tube(n);
        const bool pair = o >= 0 && !w.m.parts[size_t(o)].nodes.empty();
        if (!room(corners(k) + (pair ? corners(o) : 0), one.tri.size() * (pair ? 2 : 1))) return;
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
        if (put_in(int(w.m.parts.size()), 0, {p}, int(w.m.parts.size()))) tool = MOVE;
    }
    bool rim_of(std::vector<G::PointF>* line, std::vector<V>* deep) const {
        const stage::Camera c(view.look);
        const int STEP = 2, gw = vw / STEP + 3, gh = vh / STEP + 3;
        std::vector<uint8_t> in(size_t(gw) * size_t(gh));
        uint32_t p0, p1, t0, t1;
        w.m.range(w.active, &p0, &p1, &t0, &t1);
        std::vector<G::PointF> s(p1 - p0);
        clay::each(int((p1 - p0 + 4095) / 4096), [&](int k) { for (uint32_t i = uint32_t(k) * 4096, z = min(p1 - p0, i + 4096); i < z; ++i) c.where(w.m.p[p0 + i], vw, vh, &s[i].X, &s[i].Y); });
        for (uint32_t t = t0; t < t1; ++t) {
            const uint32_t* q = &w.m.tri[size_t(t) * 3];
            const G::PointF a = s[q[0] - p0], b = s[q[1] - p0], d = s[q[2] - p0];
            const int x0 = max(1, int(min(a.X, min(b.X, d.X)) / STEP)), x1 = min(gw - 2, int(max(a.X, max(b.X, d.X)) / STEP) + 1), y0 = max(1, int(min(a.Y, min(b.Y, d.Y)) / STEP)), y1 = min(gh - 2, int(max(a.Y, max(b.Y, d.Y)) / STEP) + 1);
            const float area = (b.X - a.X) * (d.Y - a.Y) - (b.Y - a.Y) * (d.X - a.X);
            if (area == 0) continue;
            for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
                const float px_ = float(x * STEP), py = float(y * STEP), u = ((b.X - px_) * (d.Y - py) - (b.Y - py) * (d.X - px_)) / area, v = ((d.X - px_) * (a.Y - py) - (d.Y - py) * (a.X - px_)) / area;
                if (u >= -1e-4f && v >= -1e-4f && u + v <= 1.0001f) in[size_t(y) * size_t(gw) + size_t(x)] = 1;
            }
        }
        std::vector<POINT> best;
        std::vector<uint8_t> seen(in.size());
        static const int DX[] = {1, 1, 0, -1, -1, -1, 0, 1}, DY[] = {0, 1, 1, 1, 0, -1, -1, -1};
        for (int y = 1; y < gh - 1; ++y) for (int x = 1; x < gw - 1; ++x) {
            const size_t i = size_t(y) * size_t(gw) + size_t(x);
            if (!in[i] || in[i - 1] || seen[i]) continue;
            std::vector<POINT> o;
            int cx = x, cy = y, way = 6;
            for (size_t n = 0; n < in.size(); ++n) {
                o.push_back({cx, cy});
                seen[size_t(cy) * size_t(gw) + size_t(cx)] = 1;
                int k = 0;
                for (; k < 8; ++k) { const int d = (way + 6 + k) % 8, nx = cx + DX[d], ny = cy + DY[d]; if (nx < 1 || ny < 1 || nx > gw - 2 || ny > gh - 2 || !in[size_t(ny) * size_t(gw) + size_t(nx)]) continue; cx = nx; cy = ny; way = d; break; }
                if (k == 8 || (cx == x && cy == y)) break;
            }
            if (o.size() > best.size()) best.swap(o);
        }
        if (best.size() < 24) return false;
        std::vector<G::PointF> l;
        const int n = int(best.size());
        for (int i = 0; i < n; i += 3) { float x = 0, y = 0; for (int k = -4; k <= 4; ++k) { x += float(best[size_t((i + k + n) % n)].x); y += float(best[size_t((i + k + n) % n)].y); } l.push_back({x / 9 * STEP, y / 9 * STEP}); }
        const int CELL = 8, bw = vw / CELL + 3, bh = vh / CELL + 3;
        std::vector<std::vector<uint32_t>> box(size_t(bw) * size_t(bh));
        const V eye_ = c.from_eye({0, 0, c.distance});
        for (uint32_t i = p0; i < p1; ++i) {
            if (fabsf(clay::dot(w.m.n[i], clay::unit(eye_ - w.m.p[i]))) > 0.45f) continue;
            const int bx = int(s[i - p0].X / CELL) + 1, by = int(s[i - p0].Y / CELL) + 1;
            if (bx > 0 && by > 0 && bx < bw && by < bh) box[size_t(by) * size_t(bw) + size_t(bx)].push_back(i);
        }
        line->clear(); deep->clear();
        for (const G::PointF& q : l) {
            const int bx = int(q.X / CELL) + 1, by = int(q.Y / CELL) + 1;
            float least = 1e9f;
            uint32_t id = 0;
            for (int y = max(1, by - 2); y <= min(bh - 1, by + 2); ++y) for (int x = max(1, bx - 2); x <= min(bw - 1, bx + 2); ++x) for (uint32_t i : box[size_t(y) * size_t(bw) + size_t(x)]) { const float d = hypotf(s[i - p0].X - q.X, s[i - p0].Y - q.Y); if (d < least) { least = d; id = i; } }
            if (least > 14) continue;
            line->push_back(q);
            deep->push_back(w.m.p[id]);
        }
        return line->size() > 7;
    }
    void end_rim() {
        const std::vector<POINT> t = std::move(trail);
        trail.clear();
        std::vector<G::PointF> want;
        for (POINT p : t) if (want.empty() || hypotf(float(p.x) - want.back().X, float(p.y) - want.back().Y) >= 2) want.push_back({float(p.x), float(p.y)});
        if (want.size() < 3 || w.active >= int(w.m.parts.size())) return;
        const auto walk = [](const std::vector<G::PointF>& l, std::vector<float>* at_) { at_->assign(1, 0); for (size_t i = 1; i < l.size(); ++i) at_->push_back(at_->back() + hypotf(l[i].X - l[i - 1].X, l[i].Y - l[i - 1].Y)); return at_->back(); };
        std::vector<float> wa, ca;
        float len = walk(want, &wa);
        const bool whole = len > float(px(120)) && hypotf(want[0].X - want.back().X, want[0].Y - want.back().Y) < len * 0.06f;
        const auto on = [&](float s) { const size_t i = size_t(std::lower_bound(wa.begin(), wa.end(), s) - wa.begin()); if (i == 0) return want[0]; if (i >= wa.size()) return want.back(); const float k = (s - wa[i - 1]) / max(1e-6f, wa[i] - wa[i - 1]); return G::PointF(want[i - 1].X + (want[i].X - want[i - 1].X) * k, want[i - 1].Y + (want[i].Y - want[i - 1].Y) * k); };
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        base = w.m.edge(w.active) * 2.1f;
        w.begin();
        bool found = false;
        for (int turn_ = 0; turn_ < 6; ++turn_) {
            std::vector<G::PointF> line;
            std::vector<V> deep;
            if (!rim_of(&line, &deep)) break;
            const int n = int(line.size());
            const auto close_to = [&](G::PointF p) { int best = 0; float least = 1e9f; for (int i = 0; i < n; ++i) { const float d = hypotf(line[size_t(i)].X - p.X, line[size_t(i)].Y - p.Y); if (d < least) { least = d; best = i; } } return best; };
            const int a = close_to(want[0]), b = whole ? a : close_to(want.back());
            std::vector<int> pick;
            float least = 1e30f;
            for (int way : {1, -1}) {
                std::vector<int> o{a};
                for (int i = (a + way + n) % n; int(o.size()) < n && (whole || o.back() != b); i = (i + way + n) % n) o.push_back(i);
                std::vector<G::PointF> l;
                for (int i : o) l.push_back(line[size_t(i)]);
                std::vector<float> at_;
                const float all = max(1e-3f, walk(l, &at_));
                float off = 0;
                for (size_t i = 0; i < l.size(); ++i) { const G::PointF q = on(at_[i] / all * len); off += hypotf(q.X - l[i].X, q.Y - l[i].Y); }
                off /= float(l.size());
                if (off < least) { least = off; pick = o; ca = at_; }
            }
            if (pick.size() < 3) break;
            const float all = max(1e-3f, ca.back());
            std::vector<V> at_, by;
            const stage::Camera c(view.look);
            if (!turn_ && !whole) {
                std::vector<G::PointF> o;
                const float m = float(pick.size() - 1);
                for (size_t i = 0; i < pick.size(); ++i) {
                    const G::PointF p = line[size_t(pick[i])], q = on(ca[i] / all * len);
                    const float t = min(1.0f, min(float(i), m - float(i)) / (m * 0.22f)), k = t * t * (3 - 2 * t);
                    o.push_back({p.X + (q.X - p.X) * k, p.Y + (q.Y - p.Y) * k});
                }
                want.swap(o);
                len = walk(want, &wa);
            }
            for (size_t i = 0; i < pick.size(); ++i) {
                const G::PointF p = line[size_t(pick[i])];
                G::PointF q = on(ca[i] / all * len);
                if (turn_) { float best = 1e9f; G::PointF near_ = q; for (size_t k = 0; k + 1 < want.size(); ++k) { const float dx = want[k + 1].X - want[k].X, dy = want[k + 1].Y - want[k].Y, m = dx * dx + dy * dy, s = m > 0 ? min(1.0f, max(0.0f, ((p.X - want[k].X) * dx + (p.Y - want[k].Y) * dy) / m)) : 0, d = hypotf(want[k].X + dx * s - p.X, want[k].Y + dy * s - p.Y); if (d < best) { best = d; near_ = {want[k].X + dx * s, want[k].Y + dy * s}; } } q = near_; }
                const auto side_ = [&](int by_) { const int m = int(pick.size()), j = int(i) + by_; return line[size_t(pick[size_t(whole ? (j + m) % m : min(m - 1, max(0, j)))])]; };
                const G::PointF before_ = side_(-4), after_ = side_(4);
                const float tx = after_.X - before_.X, ty = after_.Y - before_.Y, tt = tx * tx + ty * ty;
                if (tt > 1) { const float s = ((q.X - p.X) * tx + (q.Y - p.Y) * ty) / tt; q.X -= tx * s; q.Y -= ty * s; }
                const float k = far_of(deep[size_t(pick[i])]);
                at_.push_back(deep[size_t(pick[i])]);
                by.push_back(c.from_eye({(q.X - p.X) * k, (p.Y - q.Y) * k, 0}));
            }
            const int cnt = int(at_.size()), span = max(1, int(float(cnt) * (whole ? 0.03f : 0.08f) / float(1 << turn_)));
            const auto calm = [&](std::vector<V>* l, int reach_, int times) {
                for (int again_ = 0; again_ < times; ++again_) {
                    std::vector<V> o(*l);
                    for (int i = 0; i < cnt; ++i) { V sum; float n_ = 0; for (int k = -reach_; k <= reach_; ++k) { const int j = whole ? (i + k + cnt * 4) % cnt : min(cnt - 1, max(0, i + k)); sum = sum + (*l)[size_t(j)]; ++n_; } o[size_t(i)] = sum * (1 / n_); }
                    l->swap(o);
                }
            };
            calm(&at_, 3, 2);
            calm(&by, span, 3);
            static const float SCALE[6] = {1, 1, 0.8f, 0.6f, 0.5f, 0.4f};
            w.bend(at_, by, pixels() * SCALE[turn_] * far_of(at_[at_.size() / 2]), mirror);
            found = true;
        }
        const unsigned before = w.count;
        w.end();
        if (!found) said = L"沿着模型的边画。";
        else if (w.count != before) mend();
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
        for (clay::Piece& p : in) p.part.like(w.m.parts[size_t(k)]);
        std::vector<clay::Piece> in2;
        if (o >= 0) for (const clay::Piece& p : in) in2.push_back(clay::moved(p, FLIP));
        const int n = int(in.size());
        if (!room(corners(k) + corners(o), corners(in) + corners(in2))) return;
        w.splice(k, 1, std::move(in), k);
        if (o >= 0) w.splice(o > k ? o + n - 1 : o, 1, std::move(in2), o > k ? k : k + n - 1, true);
    }

    void begin_hand(POINT p, int button, bool shift, bool ctrl, float hard) {   // button 0 left, 1 right, 2 middle
        SetFocus(self);
        if (doing != NOTHING) end_hand(p);
        if (button == 0 && GetKeyState(VK_SPACE) >= 0) roll(false);
        last = down = p;
        moved = false;
        right = button == 1;
        pressed = hard;
        clay::Hit h;
        const bool on = at(p, &h, tool == STAMP || tool == MOVE || tool == FACES || brushy() ? mine() : -1);
        const int grip = tool == STAMP && button == 0 && !lamp ? print_handle(p) : 0;
        if (GetKeyState(VK_SPACE) < 0 || button == 2) doing = SHIFT_;
        else if (button == 0 && lamp) doing = LIGHT;
        else if (button == 1) doing = TURN;
        else if (tubing() && node_at(p) >= 0) { node = node_at(p); path_ = w.m.parts[size_t(w.active)].nodes; held = path_[size_t(node)].at; held_far = far_of(held); base = path_[size_t(node)].r; doing = NODE; }
        else if (tubing()) { path_.clear(); path_up = stage::Camera(view.look).from_eye({0, 0, 1}); path_depth = stage::Camera(view.look).to_eye(find_heart() ? heart : V{}).z; doing = STROKE; tube_point(p, hard); }
        else if (grip) begin_print(p, grip, h);
        else if (tool == STAMP) {
            const int i = on ? print_under(h) : -1;
            if (i >= 0) { w.active = h.part; print_at = i; begin_print(p, 1, h); }
            else { if (on && h.part != w.active) w.active = h.part; else print_at = -1; doing = TURN; }
            again();
        }
        else if (tool == FACES) {
            const int i = on ? face_of(h.part) : -1;
            float d;
            spot_ = clay::NOWHERE;
            if (i >= 0 && w.m.parts[size_t(h.part)].prints[size_t(i)].put(h.at, &grab_u, &grab_v, &d) && clay::dot(h.normal, clay::unit(w.m.parts[size_t(h.part)].prints[size_t(i)].eye - h.at)) > 0.1f) spot_ = clay::spot(*w.m.parts[size_t(h.part)].prints[size_t(i)].face, grab_u, grab_v, &spot_right);
            if (spot_) { w.active = h.part; face_was = *face_here(); w.begin_prints(); doing = FEEL; again(); } else doing = TURN;
        }
        else if (tool == SPIN || tool == CUTS || tool == RIM || tool == GRADE) { trail.assign(1, p); doing = STROKE; }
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
            brush.alone = only_;
            brush.color = host.color();
            brush.radius = pixels() * far_of(h.at);
            brush.by = {};
            if (brush.tool == clay::PAINT && view.style != stage::COLOR && view.style != stage::CEL && view.style != stage::PLAIN) { view.style = stage::COLOR; again(); }
            if (h.part != w.active) { w.active = h.part; again(); }
            base = w.m.edge(h.part) * 2.1f;
            w.begin(h.at, brush);
            held = h.at; held_far = far_of(h.at);
            painted.clear();
            trail.clear();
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
        case PRINT: if (moved) print_to(p, GetKeyState(VK_SHIFT) < 0); last = p; break;
        case FEEL: if (moved) feel(p); last = p; break;
        case NODE: {
            clay::Node& n = path_[size_t(node)];
            if (GetKeyState(VK_CONTROL) < 0) n.r = max(0.004f, base * powf(1.012f, float(p.x - down.x)));
            else n.at = held + stage::Camera(view.look).from_eye({float(p.x - down.x) * held_far, float(down.y - p.y) * held_far, 0});
            last = p;
            break;
        }
        case STROKE:
            if (abs(p.x - last.x) + abs(p.y - last.y) < px(3)) return;
            if (tubing()) tube_point(p, hard); else trail.push_back(p);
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
            if (!brushy() && !lamp) {
                const int was = hot * 100 + node;
                hot = handle_at(p);
                node = tubing() ? node_at(p) : -1;
                view.ring = false;
                if (was == hot * 100 + node && !had_) return;
                break;
            }
            view.ring = !lamp && at(p, &h, mine());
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
            if (brush.tool == clay::PAINT) finer(w.count != before);
            if (brush.tool == DENSE) end_dense();
            again();
        }
        if (was == PRINT) { w.end(); prints_were.clear(); again(); }
        if (was == FEEL) end_face();
        if (was == POSE) { const unsigned before = w.count; const bool part = w.covered(); w.end(); if (part && w.count != before) mend(); handle = NONE; again(); }
        if (was == STROKE || was == NODE) { if (was == NODE) { if (moved) end_node(); else path_.clear(); } else if (tubing()) end_tube(); else if (tool == SPIN) end_spin(); else if (tool == RIM) end_rim(); else if (tool == GRADE) end_grade(); else end_cut(); again(); }
        if (was == TURN && !moved && right) { clay::Hit h; if (at(p, &h)) { host.set_color(h.color); again(); } }       // as in SAI2: the right button takes the colour
        redraw();
    }
    void finer(bool did) {
        if (painted.empty()) return;
        float least = 1e9f, most = 0;
        for (const auto& d : painted) { least = min(least, d.first.radius); most = max(most, d.first.radius); }
        const float want = max(0.0016f, least * 0.3f);
        if (want > base * 0.6f || w.m.tri.size() > size_t(clay::MOST) * 2) return;
        const int then = w.active, other = w.other();
        std::vector<V> at_, flip;
        for (const auto& d : painted) { at_.push_back(d.second); flip.push_back({-d.second.x, d.second.y, d.second.z}); }
        const float reach = most * 5 + base * 0.6f;
        std::vector<std::pair<int, clay::Piece>> in;
        if (did) w.undo();
        for (int k : {then, other}) {
            if (!in.empty() && in[0].first == k) continue;
            std::vector<uint8_t> on = w.near_to(at_, reach, k);
            if (brush.mirror) { const std::vector<uint8_t> o = w.near_to(flip, reach, k); for (size_t i = 0; i < on.size(); ++i) on[i] |= o[i]; }
            clay::Piece p = w.m.piece(k);
            std::vector<uint8_t> core = w.near_to(at_, most + want, k);
            if (brush.mirror) { const std::vector<uint8_t> o = w.near_to(flip, most + want, k); for (size_t i = 0; i < core.size(); ++i) core[i] |= o[i]; }
            bool coarse = false, any = false;
            for (uint8_t c : core) any |= c != 0;
            for (size_t t = 0; t < p.tri.size() && !coarse && any; t += 3) for (int i = 0; i < 3; ++i) if (core[p.tri[t + size_t(i)]] && clay::length(p.p[p.tri[t + size_t(i)]] - p.p[p.tri[t + size_t((i + 1) % 3)]]) > want * 1.3f) { coarse = true; break; }
            if ((coarse || !any) && clay::refine(&p, want, &on)) in.push_back({k, std::move(p)});
        }
        if (in.empty()) { if (did) w.redo(); return; }
        bool with = false;
        for (auto& p : in) { w.splice(p.first, 1, {std::move(p.second)}, then, with); with = true; }
        w.begin(at_[0], painted[0].first);
        for (const auto& d : painted) w.dab(d.first, d.second);
        const unsigned was = w.count;
        w.end();
        if (w.count != was) w.join();
        painted.clear();
    }
    void mend() {
        const int then = w.active;
        std::vector<std::pair<int, std::vector<uint8_t>>> where;
        for (int k : {w.active, w.other()}) if (where.empty() || where[0].first != k) { std::vector<uint8_t> on = w.last(k); if (!on.empty()) where.push_back({k, std::move(on)}); }
        for (auto& o : where) {
            clay::Piece p = w.m.piece(o.first);
            if (p.tri.size() < 4500000 && clay::refine(&p, base, &o.second)) put_in(o.first, 1, {p}, then, true);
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
        if (afresh || w.m.parts.empty() || (face && plain && w.count == untouched)) {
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
            if (!put_in(n, 0, {clay::moved(m.piece(0), x)}, n)) return;
            tool = MOVE;
        }
        lamp = afresh = false;
        said = L"";
        redraw();
    }
    bool afresh = false, plain = false;
    unsigned untouched = 0;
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
        if (w.active >= int(w.m.parts.size()) || !room(0, corners(w.active))) return;
        clay::Matrix x = flip ? FLIP : clay::Matrix();
        if (!flip) x.by = stage::Camera(view.look).from_eye({clay::length(w.m.box(w.active).hi - w.m.box(w.active).lo) * 0.2f, 0, 0});
        const int n = int(w.m.parts.size());
        std::vector<clay::Piece> in{clay::moved(w.m.piece(w.active), x)};
        own_pairs(&in);
        if (!put_in(n, 0, std::move(in), flip ? w.active : n)) return;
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
        if (fuse_ > 0.005f) { const clay::Box b = o.all(); clay::fuse(&o, a, fuse_ * 0.08f * max(b.hi.x - b.lo.x, max(b.hi.y - b.lo.y, b.hi.z - b.lo.z))); }
        o.parts[0].kind = clay::MODEL;
        o.parts[0].shadow = w.m.parts[size_t(w.active)].shadow; o.parts[0].gloss = w.m.parts[size_t(w.active)].gloss;
        for (const clay::Part& p : a.parts) {
            if (o.parts[0].name.empty()) o.parts[0].name = p.name;
            for (const clay::Print& q : p.prints) if (o.parts[0].prints.size() < clay::PRINTS) o.parts[0].prints.push_back(q);
        }
        in.insert(in.begin(), o.piece(0));
        if (!put_in(0, int(w.m.parts.size()), std::move(in), 0)) return;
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
            p.part.like(w.m.parts[size_t(o)]);
            out.push_back({o, std::move(p)});
        }
        if (out.empty()) { said = L"这个部件没有碰到别的部件。"; return; }
        size_t gone_ = corners(k), more_ = 0;
        for (const auto& o : out) { gone_ += corners(o.first); more_ += o.second.tri.size(); }
        if (!room(gone_, more_)) return;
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
        if (!put_in(w.active, 1, std::move(in), w.active)) return;
        said = L"拆成 " + std::to_wstring(n) + L" 块。";
        redraw();
    }
    void wear() {
        clay::Piece one;
        const float t = 0.01f * powf(20.0f, thick);
        if (!clay::shell(w.m.piece(w.active), t, &one)) { said = L"先用遮罩涂出要变成外壳的地方。"; return; }
        if (!room(0, one.tri.size())) return;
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
        if (!own && !d.compare(0, 6, "S2CLAY")) { said = L"这个工程打不开，文件可能坏了，或者内存不够。"; return; }
        const clay::Came how = own ? clay::READ : clay::read_model(d, &m, &holes);
        if (how != clay::READ) { said = how == clay::HUGE_ ? L"模型太大了，最多四百万个三角形。" : how == clay::SQUEEZED ? L"这种压缩过或分成几个文件的 GLB 打不开，换成 FBX 或 OBJ 再试。" : L"看不懂这个文件。能开 OBJ、FBX、GLB、STL、PLY。"; return; }
        if (more) {
            std::vector<clay::Piece> in;
            for (int k = 0; k < int(m.parts.size()); ++k) in.push_back(m.piece(k));
            const int n = int(w.m.parts.size());
            own_pairs(&in);
            if (!put_in(n, 0, std::move(in), n)) return;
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
        std::string d;
        if (packed(view.look, &d) && store::write_file(p, d)) { path = p; said = L"存好了。"; } else said = L"没有存成功，原来的文件没有动。";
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
        if (why == clay::FINE) { clay::Piece p = m.piece(0); p.part.like(w.m.parts[size_t(w.active)]); if (put_in(w.active, 1, {p}, w.active)) said = L"重新布好了。"; }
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
        std::string d;
        if (!packed(clay::Look(), &d)) return 0;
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
        k.look = view.look; k.style = view.style; k.inked = view.inked; k.cast = int(view.cast) | int(mild_ * 100 + 0.5f) << 8; k.shade = int(view.shade);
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
            if (!store::read_file(model_file(k.model), &d, LARGEST)) { said = L"没有找到这个图层的模型。"; return; }
            if (!clay::load(d, &m, &l)) { said = L"这个图层的模型打不开，文件可能坏了，或者内存不够。"; return; }
            w.replace(std::move(m));
        }
        view.look = k.look; view.style = k.style; view.inked = k.inked != 0; view.cast = k.cast & 1; mild_ = float(min(100, k.cast >> 8 & 255)) / 100; view.shade = uint32_t(k.shade) & 0xffffff;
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
        static const wchar_t* const NAME[] = {L"3D 灰模", L"3D 线条", L"3D 颜色", L"3D 赛璐璐", L"3D 原色"};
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
    void step(bool back_) { roll(false); if (back_ ? w.undo() : w.redo()) { said.clear(); redraw(); } again(); }
    void from_side(float yaw, float pitch) { stage::side(&view.look, yaw, pitch); view.look.x = view.look.y = 0; redraw(); }
    void files(const std::vector<std::wstring>& f) override {
        if (f.empty()) return;
        const size_t dot_ = f[0].rfind(L'.');
        std::wstring end_ = dot_ == std::wstring::npos ? L"" : f[0].substr(dot_);
        for (wchar_t& c : end_) c = wchar_t(towlower(c));
        if (end_ == L".png" || end_ == L".jpg" || end_ == L".jpeg" || end_ == L".bmp" || end_ == L".gif" || end_ == L".tif" || end_ == L".tiff") print_file(f[0]); else open_file(f[0]);
        again();
    }
    bool key(WPARAM k) override {
        const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
        if (ctrl && k == 'Z') { step(!shift); return true; }
        if (ctrl && k == 'Y') { step(false); return true; }
        if (ctrl && k == 'S') { save_(); again(); return true; }
        if (ctrl) return false;
        if (k >= '1' && k <= '9') { tool = int(k - '1'); lamp = false; again(); return true; }
        if (k == VK_OEM_4) { size = max(0.0f, size - 0.04f); again(); return true; }
        if (k == VK_OEM_6) { size = min(1.0f, size + 0.04f); again(); return true; }
        if (k == VK_DELETE) { if (tool == STAMP) drop_print(); else if (tool == FACES) drop_face(); else drop_part(); again(); return true; }
        if (k == VK_F2) { rename_(); return true; }
        if (k == 'O') { only_ = !only_; again(); redraw(); return true; }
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
        for (const Slide& s : slides) if (PtInRect(&s.r, p)) { sliding = s.v; sliding_ = s.what; slide_at = s.r; begin_change(sliding_); drag(p); return; }
        if (acting && (chip = chip_at(p)) >= 0) { chip_from = p; chip_to = -1; }
    }
    void drag(POINT p) override {
        if (chip >= 0) { const int to = chip_at(p); if (to >= 0 && (chip_to >= 0 || abs(p.x - chip_from.x) > px(8)) && to != chip_to) { chip_to = to; again(); } return; }
        if (!sliding) return;
        *sliding = min(1.0f, max(0.0f, float(p.x - slide_at.left - px(7)) / float(max(1L, slide_at.right - slide_at.left - px(14)))));
        change(sliding, sliding_);
        again();
    }
    void lift(POINT) override {
        if (sliding && sliding_ == FEATURE) end_face(); else if (sliding && sliding_ == SKIN) { w.end(); again(); }
        sliding = nullptr;
        const int k = chip, to = chip_to;
        chip = chip_to = -1;
        if (k < 0) return;
        if (to < 0 || to == k) to_pose(k); else { roll(false); write_pose(); w.shift_key(k, to); redraw(); }
        again();
    }
    void wheel(POINT p, int by) override { if (PtInRect(&list, p)) { scroll = max(0, scroll - by * 2); again(); } }
    void tile(G::Graphics& g, const RECT& r, icon::Id id, const wchar_t* name, std::function<void()> go, bool on, bool can = true) {
        button(g, r, L"", std::move(go), on, can);
        known_as(name);
        const uint32_t c = can ? ink() : mix(back(), ink(), 0.35);
        icon::draw(g, id, {r.left, r.top + px(3), r.right, r.top + px(23)}, px(17), c);
        text(g, name, {r.left, r.top + px(22), r.right, r.bottom - px(2)}, px(11), c);
    }

    void slider(G::Graphics& g, const RECT& r, const std::wstring& name, const std::wstring& value, float* v, int what = FREE_) {
        const int mid = r.bottom - px(11), x0 = r.left + px(7), x1 = r.right - px(7), x = x0 + int(float(x1 - x0) * *v);
        text(g, name, {r.left, r.top, r.right, r.top + px(18)}, px(12), soft(), 0);
        text(g, value, {r.left, r.top, r.right, r.top + px(18)}, px(12), ink(), 2);
        G::SolidBrush line(argb(host.look(theme::BORDER))), done(argb(soft())), knob(argb(ink()));
        g.FillRectangle(&line, x0, mid - px(1), x1 - x0, px(3));
        g.FillRectangle(&done, x0, mid - px(1), x - x0, px(3));
        g.FillEllipse(&knob, x - px(6), mid - px(6) + px(1) / 2, px(12), px(12));
        slides.push_back({r, v, name, what});
    }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10), rail = px(182), side = px(172), top = px(44), low = px(74), g4 = px(4);
        slides.clear();
        if (!sliding && w.active < int(w.m.parts.size())) {
            skin_v[0] = w.m.parts[size_t(w.active)].shadow; skin_v[1] = w.m.parts[size_t(w.active)].gloss;
            if (const clay::Face* f = face_here()) for (int i = 0; i < clay::FEATURES; ++i) face_v[i] = (f->v[i] - clay::TRAITS[i].low) / (clay::TRAITS[i].high - clay::TRAITS[i].low);
        }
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
        static const int ORDER[] = {clay::HEAP, clay::SWELL, clay::PULL, clay::GRAB, clay::SMOOTH, clay::FLAT, clay::PINCH, clay::CREASE, DENSE, clay::PAINT, GRADE, STAMP, clay::MASK, MOVE, RIM, TUBES, LOCKS, SPIN, CUTS, FACES};
        const int half = (rail - px(12) - g4) / 2, third = (rail - px(12) - 2 * g4) / 3;
        int yy = top;
        for (int i = 0; i < HANDS; ++i) {
            const int t = ORDER[i], tx = m + (i % 3) * (third + g4), ty = top + (i / 3) * px(45);
            tile(g, {tx, ty, tx + third, ty + px(41)}, TILES[t].icon, TILES[t].name, [this, t] { tool = t; lamp = false; hot = NONE; said.clear(); if (t == clay::PAINT || t == GRADE || t == STAMP) colored(); if (t == FACES) face_tool(); redraw(); }, tool == t && !lamp);
            yy = ty + px(45);
        }
        yy += px(6);
        const RECT wide{m, 0, m + rail - px(12), 0};
        auto slot = [&](int high) { const RECT r{wide.left, yy, wide.right, yy + px(high)}; yy += px(high + 4); return r; };
        auto pair = [&](icon::Id a, const wchar_t* an, std::function<void()> ago, icon::Id c, const wchar_t* cn, std::function<void()> cgo) { const RECT r = slot(41); tile(g, {r.left, r.top, r.left + half, r.bottom}, a, an, std::move(ago), false); tile(g, {r.left + half + g4, r.top, r.right, r.bottom}, c, cn, std::move(cgo), false); };
        if (brushy() || tubing() || tool == RIM) slider(g, slot(36), L"大小", std::to_wstring(int(pixels() * 96 / float(px(96)) + 0.5f)), &size);
        if (tool < clay::TOOLS && tool != clay::PULL && tool != clay::GRAB) slider(g, slot(36), L"力度", std::to_wstring(int(strength * 100 + 0.5f)), &strength);
        if (tool != SPIN && tool != FACES) labeled(g, slot(26), icon::MIRROR, L"对称", [this] { mirror = !mirror; redraw(); }, mirror);
        if (tool == clay::HEAP || tool == clay::SWELL || tool == clay::PINCH || tool == clay::CREASE) labeled(g, slot(26), icon::NEGATE, L"反向", [this] { invert = !invert; }, invert);
        shown = host.color();
        if (tool == STAMP) {
            const bool any = chosen_print() != nullptr;
            pair(icon::LAYERS, L"印图层", [this] { print_layer(); }, icon::IMAGE, L"印图片", [this] { ask_print(); });
            const RECT a = slot(26), b_ = slot(26);
            labeled(g, {a.left, a.top, a.left + half, a.bottom}, icon::REFRESH, L"换图", [this] { swap_print(); }, false, any);
            labeled(g, {a.left + half + g4, a.top, a.right, a.bottom}, icon::BACKDROP, L"重印", [this] { print_again(); }, false, any);
            labeled(g, b_, icon::TRASH, L"删印花", [this] { drop_print(); }, false, any);
        }
        if (tool == FACES) {
            const clay::Face* f = face_here();
            if (!f) labeled(g, slot(26), icon::FACE, L"画五官", [this] { add_face(); });
            else {
                static const struct { icon::Id i; const wchar_t* n; } PAGE[] = {{icon::EYE, L"眼形"}, {icon::RING, L"眼珠"}, {icon::FACE, L"眉嘴"}, {icon::COLORS, L"配色"}};
                using namespace clay;
                static const std::vector<int> OWN[] = {{EYE_WIDE, EYE_HIGH, EYE_APART, EYE_AT, EYE_TILT, LID_BOW}, {IRIS, LID_OVER, FADE, GLINT, LASH, LASHES, LASH_LOW}, {BROW_TILT, BROW_UP, BROW_THICK, LIPS_WIDE, LIPS_BOW, LIPS_AT, BLUSH}};
                const int quarter = (rail - px(12) - 3 * g4) / 4;
                const RECT t = slot(41);
                for (int i = 0; i < 4; ++i) { const int tx = t.left + i * (quarter + g4); tile(g, {tx, t.top, tx + quarter, t.bottom}, PAGE[i].i, PAGE[i].n, [this, i] { face_page = i; }, face_page == i); }
                if (face_page < 3) for (int i : OWN[face_page]) {
                    const clay::Trait& q = clay::TRAITS[i];
                    wchar_t n[24];
                    swprintf(n, 24, q.shown == 1 ? L"%.3g°" : L"%.0f", double(f->v[i] * float(max(1, q.shown))));
                    slider(g, slot(31), q.name, n, &face_v[i], FEATURE);
                }
                else for (int i = 0; i < clay::TINTS; i += 2) {
                    const RECT r = slot(26);
                    for (int k = i; k < min(i + 2, int(clay::TINTS)); ++k) {
                        const RECT c{k == i ? r.left : r.left + half + g4, r.top, k == i ? r.left + half : r.right, r.bottom};
                        const std::wstring whole = clay::DYES[k].name;
                        button(g, c, L"", [this, k] { const uint32_t to = host.color() & 0xffffff; edit_face([&](clay::Face* o) { o->c[k] = to; return true; }); });
                        known_as(whole.c_str());
                        G::SolidBrush now(argb(f->c[k]));
                        g.FillRectangle(&now, INT(c.left + px(7)), INT(c.top + px(6)), px(14), px(14));
                        text(g, whole.substr(0, whole.size() - 1), {c.left + px(26), c.top, c.right, c.bottom}, px(12), ink(), 0);
                    }
                }
                const RECT r = slot(26);
                labeled(g, {r.left, r.top, r.left + third, r.bottom}, icon::SAVE, L"存", [this] { ask_face(true); });
                labeled(g, {r.left + third + g4, r.top, r.left + 2 * third + g4, r.bottom}, icon::FOLDER, L"换", [this] { ask_face(false); });
                labeled(g, {r.left + 2 * (third + g4), r.top, r.right, r.bottom}, icon::TRASH, L"删", [this] { drop_face(); });
            }
        }
        if (tool == GRADE) {
            const RECT c = slot(26);
            const uint32_t a = shown & 0xffffff, b_ = clear_ ? back() : other_color();
            G::LinearGradientBrush now(G::Rect(INT(c.left) - 1, INT(c.top), INT(c.right - c.left) + 2, INT(c.bottom - c.top)), argb(a), argb(b_), G::LinearGradientModeHorizontal);
            g.FillRectangle(&now, INT(c.left), INT(c.top), INT(c.right - c.left), INT(c.bottom - c.top));
            G::Pen edge(argb(host.look(theme::BORDER)));
            g.DrawRectangle(&edge, INT(c.left), INT(c.top), INT(c.right - c.left - 1), INT(c.bottom - c.top - 1));
            labeled(g, slot(26), icon::DROPLET, L"变透明", [this] { clear_ = !clear_; redraw(); }, clear_);
        }
        if (tool == clay::PAINT || tubing()) {
            const RECT c = slot(26);
            G::SolidBrush now(argb(shown));
            G::Pen edge(argb(host.look(theme::BORDER)));
            const int cw_ = tool == clay::PAINT ? px(26) : int(c.right - c.left) - 1;
            g.FillRectangle(&now, INT(c.left), INT(c.top), cw_, INT(c.bottom - c.top));
            g.DrawRectangle(&edge, INT(c.left), INT(c.top), cw_, INT(c.bottom - c.top - 1));
            if (tool == clay::PAINT) labeled(g, {c.left + px(30), c.top, c.right, c.bottom}, icon::FILL, L"涂满", [this] { w.fill(host.color()); colored(); redraw(); });
        }
        if (tool == clay::MASK) {
            pair(icon::INVERT, L"反选", [this] { w.cover(clay::INVERT); redraw(); }, icon::CLOSE, L"清除", [this] { w.cover(clay::CLEAR); redraw(); });
            pair(icon::FEATHER, L"变软", [this] { w.cover(clay::SOFTEN); redraw(); }, icon::EDGES, L"变硬", [this] { w.cover(clay::HARDEN); redraw(); });
            slider(g, slot(36), L"厚度", std::to_wstring(int(thick * 100 + 0.5f)), &thick);
            labeled(g, slot(26), icon::SHELL, L"做外壳", [this] { wear(); });
        }
        if (tool == MOVE) labeled(g, slot(26), icon::CENTRE, L"居中", [this] { centre(); });
        if (tool == LOCKS) {
            slider(g, slot(36), L"厚薄", std::to_wstring(int(flat_ * 100 + 0.5f)), &flat_);
            slider(g, slot(36), L"抬高", std::to_wstring(int(lift_ * 100 + 0.5f)), &lift_);
            slider(g, slot(36), L"翘尖", std::to_wstring(int(flick_ * 100 + 0.5f)), &flick_);
            slider(g, slot(36), L"收尖", std::to_wstring(int(sharp_ * 100 + 0.5f)), &sharp_);
        }
        if (tubing()) labeled(g, slot(26), icon::NIB, L"尖头", [this] { taper = !taper; }, taper);
        if (tool == CUTS) labeled(g, slot(26), icon::APART, L"留下切块", [this] { apart = !apart; }, apart);

        // the parts
        const int count_ = int(w.m.parts.size()), rx = b.w - m - side + px(10), rw = b.w - m - rx, half_ = (rw - g4) / 2, lined = view.style == stage::LINES || view.inked, looks = px((view.style == stage::CEL ? 299 : view.style == stage::COLOR ? 196 : 159) + (lined ? 37 : 0)), acts = px(count_ > 1 ? 200 : 160);
        int ry = top;
        text(g, L"部件", {rx, ry, rx + rw, ry + px(20)}, px(12), soft(), 0);
        labeled(g, {rx + rw - px(94), ry - px(6), rx + rw, ry + px(18)}, icon::SOLO, L"只动选中", [this] { only_ = !only_; redraw(); }, only_);
        ry += px(22);
        list = {rx, ry, rx + rw, b.h - low - looks - acts};
        const int high = px(28), fit = max(1, int(list.bottom - list.top) / high), count = int(w.m.parts.size());
        scroll = max(0, min(scroll, count - fit));
        for (int k = scroll; k < min(count, scroll + fit); ++k, ry += high) {
            const Name n = kind_of(w.m.parts[size_t(k)].kind);
            const bool on = w.m.parts[size_t(k)].shown;
            const std::wstring called = label(k);
            labeled(g, {rx, ry, rx + rw - px(32), ry + px(26)}, n.icon, called.c_str(), [this, k] {
                const ULONGLONG now = GetTickCount64();
                const bool twice = row_last == k && k == w.active && now - row_time < GetDoubleClickTime();
                row_last = k; row_time = twice ? 0 : now;
                if (k != w.active) print_at = -1;
                w.active = k;
                redraw();
                if (twice) rename_();
            }, k == w.active);
            button(g, {rx + rw - px(28), ry, rx + rw, ry + px(26)}, on ? icon::EYE : icon::EYE_OFF, on ? L"藏起来" : L"显示", [this, k, on] { w.show(k, !on); redraw(); });
            known_as(((on ? L"藏起来 " : L"显示 ") + called).c_str());
        }
        ry = b.h - low - looks - acts + px(4);
        struct Act { icon::Id i; const wchar_t* n; std::function<void()> go; bool can; };
        const Act ACTS[] = {{icon::COPY, L"复制", [this] { copy_(false); }, true}, {icon::MIRROR, L"镜像", [this] { copy_(true); }, true}, {icon::UNITE, L"合并", [this] { unite(); }, count > 1}, {icon::SUBTRACT, L"减去", [this] { subtract(); }, count > 1}, {icon::APART, L"拆开", [this] { split(); }, true}, {icon::TRASH, L"删除", [this] { drop_part(); }, count > 1}};
        for (int i = 0; i < 6; ++i) { const int ax = rx + (i % 2) * (half_ + g4), ay = ry + (i / 2) * px(29); labeled(g, {ax, ay, ax + half_, ay + px(26)}, ACTS[i].i, ACTS[i].n, ACTS[i].go, false, ACTS[i].can); }
        labeled(g, {rx, ry + px(87), rx + rw, ry + px(113)}, icon::RENAME, L"改名", [this] { rename_(); });
        if (count_ > 1) slider(g, {rx, ry + px(117), rx + rw, ry + px(151)}, L"融合", std::to_wstring(int(fuse_ * 100 + 0.5f)), &fuse_);
        const int skin_y = ry + px(count_ > 1 ? 154 : 117);
        slider(g, {rx, skin_y, rx + half_, skin_y + px(34)}, L"阴影", std::to_wstring(int(skin_v[0] * 100 + 0.5f)), &skin_v[0], SKIN);
        slider(g, {rx + half_ + g4, skin_y, rx + rw, skin_y + px(34)}, L"光泽", std::to_wstring(int(skin_v[1] * 100 + 0.5f)), &skin_v[1], SKIN);

        // how it looks
        ry = b.h - low - looks + px(6);
        text(g, L"画面", {rx, ry, rx + rw, ry + px(20)}, px(12), soft(), 0);
        ry += px(22);
        static const struct { int style; icon::Id i; const wchar_t* n; } LOOKS[] = {{stage::GREY, icon::SPHERE, L"灰模"}, {stage::COLOR, icon::COLORS, L"颜色"}, {stage::CEL, icon::CONTRAST, L"赛璐璐"}, {stage::LINES, icon::NIB, L"线稿"}, {stage::PLAIN, icon::IMAGE, L"原色"}};
        for (int i = 0; i < 5; ++i) { const int ax = rx + (i % 2) * (half_ + g4), ay = ry + (i / 2) * px(29); labeled(g, {ax, ay, ax + half_, ay + px(26)}, LOOKS[i].i, LOOKS[i].n, [this, i] { view.style = LOOKS[i].style; redraw(); }, view.style == LOOKS[i].style); }
        if (view.style != stage::LINES) labeled(g, {rx + half_ + g4, ry + px(58), rx + rw, ry + px(84)}, icon::PENCIL, L"加描线", [this] { view.inked = !view.inked; redraw(); }, view.inked);
        ry += px(91);
        auto line = [&](int h) { const RECT r{rx, ry, rx + rw, ry + px(h)}; ry += px(h + 3); return r; };
        auto percent = [](float v) { return std::to_wstring(int(v * 100 + 0.5f)); };
        if (view.style == stage::COLOR) slider(g, line(34), L"柔光", percent(mild_), &mild_);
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
        if (lined) {
            const RECT r = line(34);
            slider(g, {r.left, r.top, r.left + half_, r.bottom}, L"粗细", percent(weight_), &weight_);
            slider(g, {r.left + half_ + g4, r.top, r.right, r.bottom}, L"内线", percent(inner_), &inner_);
        }

        // the picture
        const int act_ = acting && pic && !broken ? px(114) : 0;
        const RECT at_{m + rail, top, b.w - m - side, b.h - low - act_};
        if (act_) act(g, {at_.left, at_.bottom, at_.right, at_.bottom + act_}); else chips.clear();
        const int nw = int(at_.right - at_.left), nh = int(at_.bottom - at_.top);
        if (pic && !broken) {
            if (nw != vw || nh != vh) { vw = nw; vh = nh; SetWindowPos(pic, nullptr, at_.left, at_.top, vw, vh, SWP_NOZORDER | SWP_NOACTIVATE); }
            redraw();
        } else {
            if (pic) ShowWindow(pic, SW_HIDE);
            text(g, broken ? L"显卡画面打不开。更新一下显卡驱动再试。" : L"正在准备 ...", at_, px(13), soft());
        }

        text(g, said, {m + rail + px(32), b.h - low + px(4), b.w - m - px(226), b.h - low + px(24)}, px(12), soft(), 0);
        help(g, m + rail, b.h - low + px(3), L"拖空白处或右键拖动：转　滚轮：放大　空格拖动：平移\nShift：抹平　Ctrl：反向　[ ]：大小\n移动 G　遮罩 M　管子 T　剪切 C　对称 X　正面 F　灯光 L\n只动选中 O　改名 F2 或双击\n印花：拖着走，角上放大缩小，上面的圆点转\n五官：拖眼睛、眉毛、嘴\n管子：拖圆点改形状，Ctrl 拖圆点改粗细\n剪切：画一圈切掉，画一条线切成两半");
        x = m;
        const int by = b.h - px(38);
        labeled(g, {x, by, x + px(72), by + px(26)}, icon::LAMP, L"灯光", [this] { lamp = !lamp; said.clear(); redraw(); }, lamp);
        x += px(84);
        static const struct { const wchar_t* n; float a, b; } SIDES[] = {{L"正", 0, 0}, {L"侧", -1.5708f, 0}, {L"背", 3.14159f, 0}, {L"上", 0, 1.5708f}, {L"3/4", -0.7f, 0.12f}};
        for (const auto& s : SIDES) x = row(g, x, by, s.n, [this, s] { from_side(s.a, s.b); }) - px(2);
        x += px(8);
        slider(g, {x, b.h - px(43), x + px(100), b.h - px(7)}, L"镜头", std::to_wstring(int(24 * powf(8.0f, lens) + 0.5f)) + L" mm", &lens);
        x += px(110);
        labeled(g, {x, by, x + px(86), by + px(26)}, icon::BACKDROP, L"垫画布", [this] { behind_(); }, onto, !broken);
        const int right = b.w - m, top_ = by - px(31);
        labeled(g, {right - px(216), top_, right - px(118), top_ + px(26)}, icon::IMPORT, L"取回模型", [this] { recall_(); }, false, !broken && number_ > 0);
        labeled(g, {right - px(112), top_, right, top_ + px(26)}, icon::ROTATE, L"画布上转", [this] { on_canvas(); }, false, !broken);
        x += px(92);
        const RECT film_{x, by, x + px(74), by + px(26)};
        labeled(g, film_, icon::FILM, L"转一圈", [this, film_] { spin_(film_); }, false, !broken);
        x += px(80);
        labeled(g, {x, by, x + px(66), by + px(26)}, icon::ACTIVITY, L"动作", [this] { acting = !acting; if (!acting) roll(false); said = acting && w.m.keys.empty() ? L"先摆好第一个姿势，点「新动作」，再摆下一个。" : L""; }, acting, !broken);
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
#ifdef PLUGIN_DEV
        case WM_APP + 9: dev_hard = float(a) / 1000; return 0;
        case WM_APP + 11: return a == 0 ? LRESULT(w.m.keys.size()) : a == 1 ? w.m.key : a == 2 ? LRESULT(rolling) : a == 3 ? roll_at : a == 4 ? stills() : LRESULT(w.count);
        case WM_APP + 10: { if (a == 9) return LRESULT(w.m.parts.size()); if (a == 10) return w.active; if (w.active >= int(w.m.parts.size())) return 0; const clay::Box o = w.m.box(w.active); V q; const V in_[3] = {w.middle(&q) ? q : V{}, o.lo, o.hi}; const V& v = in_[min<size_t>(a / 3, 2)]; return LRESULT((a % 3 == 0 ? v.x : a % 3 == 1 ? v.y : v.z) * 1e6f); }
        case WM_COPYDATA: {
            const auto* d = reinterpret_cast<const COPYDATASTRUCT*>(b);
            const std::wstring s(static_cast<const wchar_t*>(d->lpData), d->cbData / 2);
            const size_t e = s.find(L'=');
            if (s.substr(0, e) == L"印图片") { print_file(s.substr(e + 1)); again(); return 1; }
            if (s.substr(0, e) == L"动作") { to_pose(_wtoi(s.c_str() + e + 1) - 1); return 1; }
            if (s.substr(0, e) == L"换位") { const int v = _wtoi(s.c_str() + e + 1); write_pose(); w.shift_key(v / 10 - 1, v % 10 - 1); redraw(); again(); return 1; }
            if (s.substr(0, e) == L"名字") { call_it(s.substr(e + 1)); return 1; }
            if (s.substr(0, e) == L"五官") return edit_face([&](clay::Face* f) { return clay::read(s.substr(e + 1), f); });
            if (s.substr(0, e) == L"存五官") return face_here() && save_face(s.substr(e + 1));
            if (s.substr(0, e) == L"换五官") return load_face(s.substr(e + 1));
            { clay::Face probe; if (e != std::wstring::npos && probe.set(s.substr(0, e), s.substr(e + 1))) return edit_face([&](clay::Face* f) { return f->set(s.substr(0, e), s.substr(e + 1)); }); }
            for (const Slide& o : slides) if (o.what != FEATURE && o.name == s.substr(0, e)) { const int what = o.what; float* const to = o.v; begin_change(what); *to = float(_wtof(s.c_str() + e + 1)); change(to, what); if (what != FREE_) w.end(); again(); redraw(); UpdateWindow(self); return 1; }
            return 0;
        }
#endif
        case CANVAS: if (int(a) != cw || int(b) != ch) { cw = int(a); ch = int(b); redraw(); } return 0;
        case NUMBER: if (int(a) != number_) { number_ = int(a); again(); } return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_MBUTTONDOWN:
            SetCapture(h);
            begin_hand(p, m == WM_MBUTTONDOWN ? 2 : m == WM_RBUTTONDOWN || m == WM_RBUTTONDBLCLK, a & MK_SHIFT, a & MK_CONTROL, dev_hard);
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            if (doing == NOTHING && GetTickCount64() - asked > 1500) { asked = GetTickCount64(); ask_canvas(); if (host.color() != shown) again(); }
            move_hand(p, dev_hard);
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
    float dev_hard = 1;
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
