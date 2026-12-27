#include <atomic>
#include <math.h>
#include <memory>
#include <mutex>
#include <string.h>
#include <unordered_map>
#include "bridge.h"
#include "cels.h"
#include "core/film.h"
#include "core/gif.h"
#include "extras.h"
#include "form.h"
#include "movie.h"
#include "sai.h"
#include "store.h"
#include "view.h"

namespace {
using namespace tools;
namespace G = Gdiplus;
using win::Picture;
using Shown = std::shared_ptr<Picture>;
constexpr UINT_PTR WATCH = 1, PLAY = 2;
constexpr int LOOK_EVERY = 5, SKIN = 1300, THUMB = 150, AT_ONCE = 6, FASTEST = 30, TOP_PX = 18, ROW_PX = 58, SIDE_PX = 86, EDGE_PX = 6;
constexpr size_t ROOM = size_t(200) << 20;
const wchar_t SHEET[] = L"Sai2PluginOnion";
const wchar_t* const WAY_NAMES[] = {L"飘动", L"摆动", L"呼吸", L"浮动", L"抖动", L"弹跳", L"转圈", L"淡入淡出", L"眨眼", L"移动"};
const wchar_t* const EASE_NAMES[] = {L"缓动", L"匀速", L"回弹"};
const icon::Id WAY_ICONS[] = {icon::LEAF, icon::BELL, icon::PULSE, icon::BALLOON, icon::VIBRATE, icon::HOP, icon::ROTATE, icon::SUN_DIM, icon::EYE, icon::MOVE};
const wchar_t* const SIDE_NAMES[] = {L"下", L"上", L"左", L"右"};

struct Want { uint64_t key; std::vector<uint32_t> ids; int longest; bool alone; film::Box part{0, 0, 1, 1}; };
enum { CUT_OFF = 1, SQUARE = 2 };
struct Post { int turn = 0; bool looked = false; cels::Sheet sheet; std::vector<std::pair<uint64_t, Shown>> made; };

uint64_t key_of(std::initializer_list<uint64_t> v) { uint64_t h = 14695981039346656037ull; for (uint64_t x : v) { h = (h ^ x) * 0x9e3779b97f4a7c15ull; h ^= h >> 29; } return h; }
void over(uint32_t* to, const uint32_t* from, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        const uint32_t c = from[i], a = c >> 24, b = to[i], ba = b >> 24;
        if (!a) continue;
        if (a == 255 || !ba) { to[i] = c; continue; }
        const uint32_t all = a * 255 + ba * (255 - a);
        uint32_t o = (all + 127) / 255;
        for (int s = 16; s >= 0; s -= 8) o = o << 8 | ((c >> s & 255) * a * 255 + (b >> s & 255) * ba * (255 - a) + all / 2) / all;
        to[i] = o;
    }
}
Picture cut(const Picture& p, int x, int y, int w, int h) {
    Picture o;
    o.w = w; o.h = h; o.px.assign(size_t(w) * size_t(h), 0);
    for (int r = max(0, -y); r < h && y + r < p.h; ++r) { const int a = max(0, -x), b = min(w, p.w - x); if (b > a) memcpy(&o.px[size_t(r) * size_t(w) + size_t(a)], &p.px[size_t(y + r) * size_t(p.w) + size_t(x + a)], size_t(b - a) * 4); }
    return o;
}
RECT drawn(const Picture& p) {
    RECT r = {p.w, p.h, 0, 0};
    for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) if (p.px[size_t(y) * size_t(p.w) + size_t(x)] >> 24) { r.left = min(r.left, LONG(x)); r.right = max(r.right, LONG(x + 1)); r.top = min(r.top, LONG(y)); r.bottom = max(r.bottom, LONG(y + 1)); }
    return r;
}
Picture larger(const Picture& p, int by) {
    Picture o;
    o.w = p.w * by; o.h = p.h * by; o.px.resize(size_t(o.w) * size_t(o.h));
    for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) o.px[size_t(y) * size_t(o.w) + size_t(x)] = p.px[size_t(y / by) * size_t(p.w) + size_t(x / by)];
    return o;
}
Picture scaled(const Picture& p, int longest) {
    const double k = double(longest) / max(p.w, p.h);
    if (longest <= 0 || k >= 1) return p;
    Picture o;
    o.w = max(1, int(p.w * k + 0.5)); o.h = max(1, int(p.h * k + 0.5));
    o.px.assign(size_t(o.w) * size_t(o.h), 0);
    G::Bitmap to(o.w, o.h, o.w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(o.px.data())), from(p.w, p.h, p.w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(p.px.data())));
    G::Graphics g(&to);
    g.SetCompositingMode(G::CompositingModeSourceCopy);
    g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    G::ImageAttributes edge;
    edge.SetWrapMode(G::WrapModeTileFlipXY);
    g.DrawImage(&from, G::Rect(0, 0, o.w, o.h), 0, 0, p.w, p.h, G::UnitPixel, &edge);
    return o;
}

class Flip : public win::Window {
public:
    Flip() : Window(L"Sai2PluginFlip", L"动画", ToolSettings::FRAMES_, 860, 680, 800, 500) {}
    void drop_sheet() { if (sheet_) DestroyWindow(sheet_); sheet_ = nullptr; UnregisterClassW(SHEET, module_); }
private:
    cels::Sheet now;
    std::vector<film::Shot> plan;
    std::vector<int> run;
    int length = 0, tick_ = 0, active = 0, unit = 56, scroll = 0, down = 0, beat = 0;
    uint32_t last_chosen = 0;
    std::unordered_map<uint64_t, std::pair<Shown, uint64_t>> kept;
    uint64_t age = 0;
    Shown last_picture;
    std::atomic<bool> waiting{false};
    std::mutex lock;
    std::vector<Post> inbox;
    bool playing = false, chase = false;
    int64_t since = 0;
    int turn = 0;
    int from_ = 0;
    std::wstring said;

    enum Grab { NOTHING, RULER, CEL, HOLD, SPEED, MUCH, COUNT, SHIFT_, GROW, ROLL };
    Grab grab = NOTHING;
    int grab_track = 0, grab_cel = 0, grab_hold = 1, drop_at = -1;
    POINT grab_from{};
    RECT screen{}, strip{}, speed{}, much_{}, count_{};
    struct Block { RECT r; int track, cel; };
    std::vector<Block> blocks;

    bool moving = false;
    uint32_t moved = 0;
    film::Move move_;
    int count = 12;
    cels::Parts base;
    film::Box box;
    std::vector<Shown> frames;
    std::vector<film::Still> cut_;
    film::Move grab_move{};
    G::RectF shown{};
    bool all_ = false;

    int ticks() const { int n = 0; for (const film::Still& s : cut_) n += s.hold; return max(1, n); }
    size_t still_at(int t) const { for (size_t i = 0; i < cut_.size(); ++i) { if (t < cut_[i].hold) return i; t -= cut_[i].hold; } return cut_.empty() ? 0 : cut_.size() - 1; }
    int far_tick() const { return move_.enter ? 0 : ticks() - 1; }
    G::PointF spot(film::Spot p) const {
        const film::Spot q = film::target(move_, box, 1, p);
        return {shown.X + q.x * shown.Width / float(max(1, base.w)), shown.Y + q.y * shown.Height / float(max(1, base.h))};
    }
    void outline(G::PointF* o) const {
        const film::Spot c[4] = {{float(box.x0), float(box.y0)}, {float(box.x1), float(box.y0)}, {float(box.x1), float(box.y1)}, {float(box.x0), float(box.y1)}};
        for (int i = 0; i < 4; ++i) o[i] = spot(c[i]);
        const G::PointF top{(o[0].X + o[1].X) / 2, (o[0].Y + o[1].Y) / 2}, low{(o[2].X + o[3].X) / 2, (o[2].Y + o[3].Y) / 2};
        const float l = max(1.0f, hypotf(top.X - low.X, top.Y - low.Y)), k = float(px(24)) / l;
        o[4] = {top.X + (top.X - low.X) * k, top.Y + (top.Y - low.Y) * k};
        o[5] = {(top.X + low.X) / 2, (top.Y + low.Y) / 2};
    }
    Grab handle(POINT p) const {
        if (!moving || move_.way != film::SLIDE) return NOTHING;
        G::PointF o[6];
        outline(o);
        const auto near_ = [&](G::PointF q) { return hypotf(q.X - float(p.x), q.Y - float(p.y)) < float(px(10)); };
        if (near_(o[4])) return ROLL;
        for (int i = 0; i < 4; ++i) if (near_(o[i])) return GROW;
        if (near_(o[5])) return SHIFT_;
        int side = 0;
        for (int i = 0; i < 4; ++i) side += (o[(i + 1) % 4].X - o[i].X) * (float(p.y) - o[i].Y) - (o[(i + 1) % 4].Y - o[i].Y) * (float(p.x) - o[i].X) > 0 ? 1 : -1;
        return abs(side) == 4 ? SHIFT_ : NOTHING;
    }

    HWND sheet_ = nullptr;
    struct { POINT a, b; RECT r; uint64_t mark; } seen{};

    static int64_t clock() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
    static double seconds(int64_t from) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return double(clock() - from) / double(f.QuadPart); }
    int fps() const { return settings->film_fps; }
    bool any() const { return length > 0; }

    void opened() override { SetTimer(self, WATCH, 50, nullptr); beat = 0; }
    void closed() override {
        playing = false; moving = false;
        if (sheet_) ShowWindow(sheet_, SW_HIDE);
        kept.clear(); frames.clear(); last_picture.reset(); now = cels::Sheet(); plan.clear(); run.clear(); length = 0; last_chosen = 0; seen = {}; base = cels::Parts();
        store::save_tools(*settings);
    }

    std::vector<uint32_t> ids(const film::Shot& s) const {
        std::vector<uint32_t> v;
        for (size_t i = 0; i < s.cel.size() && i < now.tracks.size(); ++i) if (s.cel[i] >= 0) v.push_back(now.tracks[i].cels[size_t(s.cel[i])].id);
        return v;
    }
    int shot_at(int t) const { for (size_t i = 0; i < plan.size(); ++i) if (t < plan[i].start + plan[i].ticks) return int(i); return plan.empty() ? -1 : int(plan.size()) - 1; }
    int preview() const { return int(min(720.0, max(220.0, sqrt(double(ROOM) * 0.6 / (max<size_t>(1, plan.size()) * 10))))); }
    uint64_t key(const film::Shot& s) const {
        uint64_t h = key_of({now.rest, uint64_t(preview())});
        for (size_t i = 0; i < s.cel.size(); ++i) h = key_of({h, s.cel[i] < 0 ? 0 : now.tracks[i].cels[size_t(s.cel[i])].print});
        return h;
    }
    std::unordered_map<uint64_t, film::Box> reach;
    film::Box zone(const film::Track& t) {
        film::Box z{1, 1, 0, 0};
        for (const film::Cel& c : t.cels) {
            const uint64_t k = thumb_key(c);
            auto i = reach.find(k);
            if (i == reach.end()) {
                const auto p = kept.find(k);
                if (p == kept.end()) return {0, 0, 1, 1};
                const Picture& q = *p->second.first;
                const RECT r = drawn(q);
                if (reach.size() > 5000) reach.clear();
                i = reach.emplace(k, r.right ? film::Box{float(r.left) / float(q.w), float(r.top) / float(q.h), float(r.right) / float(q.w), float(r.bottom) / float(q.h)} : film::Box{1, 1, 0, 0}).first;
            }
            const film::Box& b = i->second;
            z = {min(z.x0, b.x0), min(z.y0, b.y0), max(z.x1, b.x1), max(z.y1, b.y1)};
        }
        if (z.empty()) return {0, 0, 1, 1};
        z = {floorf(z.x0 * 24 - 0.3f) / 24, floorf(z.y0 * 24 - 0.3f) / 24, ceilf(z.x1 * 24 + 0.3f) / 24, ceilf(z.y1 * 24 + 0.3f) / 24};
        z = {max(0.0f, z.x0), max(0.0f, z.y0), min(1.0f, z.x1), min(1.0f, z.y1)};
        return max(z.x1 - z.x0, z.y1 - z.y0) > 0.75f ? film::Box{0, 0, 1, 1} : z;
    }
    static bool whole(const film::Box& z) { return z.x0 <= 0 && z.y0 <= 0 && z.x1 >= 1 && z.y1 >= 1; }
    uint64_t near_key(const film::Cel& c, const film::Box& z) const { return key_of({c.print, 11, uint64_t(now.w), uint64_t(z.x0 * 24 + 0.5f), uint64_t(z.y0 * 24 + 0.5f), uint64_t(z.x1 * 24 + 0.5f), uint64_t(z.y1 * 24 + 0.5f)}); }
    uint64_t thumb_key(const film::Cel& c) const { return key_of({c.print, 7, uint64_t(now.w)}); }
    uint64_t skin_key(const film::Cel& c) const { return key_of({c.print, 9, uint64_t(now.w)}); }
    Shown kept_picture(uint64_t k) { const auto i = kept.find(k); if (i == kept.end()) return nullptr; i->second.second = ++age; return i->second.first; }
    void keep(uint64_t k, Shown p) {
        kept[k] = {std::move(p), ++age};
        size_t all = 0;
        for (const auto& i : kept) all += i.second.first->px.size() * 4;
        while (all > ROOM && kept.size() > 2) {
            auto old = kept.begin();
            for (auto i = kept.begin(); i != kept.end(); ++i) if (i->second.second < old->second.second) old = i;
            all -= old->second.first->px.size() * 4;
            kept.erase(old);
        }
    }

    void take(const cels::Sheet& s) {
        const bool first = !now.open, with = now.track >= 0 && now.cel >= 0 && now.tracks[size_t(now.track)].at(tick_) == now.cel;
        now = s;
        plan = film::shots(now.tracks);
        run = film::order(int(plan.size()), settings->film_mode);
        length = film::total(now.tracks);
        active = max(0, min(active, int(now.tracks.size()) - 1));
        tick_ = max(0, min(tick_, length - 1));
        if (now.track >= 0) active = now.track;
        if ((now.chosen != last_chosen || first || with) && now.track >= 0 && now.cel >= 0 && !playing) {
            const film::Track& t = now.tracks[size_t(now.track)];
            if (t.at(tick_) != now.cel) tick_ = t.start(now.cel);
            chase = true;
        }
        last_chosen = now.chosen;
        if (!playing && !moving) see();
        again();
    }
    void see() {
        if (!any() || !settings->film_alone) return;
        const auto v = ids(plan[size_t(shot_at(tick_))]);
        bridge::post([v] { cels::show(v, false); });
    }
    void sync() {
        ++turn;
        auto s = std::make_shared<cels::Sheet>();
        if (bridge::run([s] { cels::look(0, s.get()); }, 20000) && s->open) take(*s);
    }
    template <class F> void change(F f) {
        said.clear();
        auto ok = std::make_shared<bool>(false);
        if (!bridge::run([f, ok] { *ok = f(); }, 60000)) said = L"SAI2 正在忙，等一下再点。";
        else if (!*ok) said = L"没有做成，SAI2 里可能开着别的窗口。";
        sync();
    }

    std::vector<Want> wants() {
        std::vector<Want> w;
        if (moving) return w;
        const auto ask = [&](uint64_t k, std::vector<uint32_t> v, int longest, bool alone) { if (w.size() < AT_ONCE && !kept.count(k)) w.push_back({k, std::move(v), longest, alone}); };
        const int n = int(plan.size());
        if (n) {
            const int at = shot_at(tick_);
            ask(key(plan[size_t(at)]), ids(plan[size_t(at)]), preview(), false);
            if (settings->film_onion && !playing) for (const auto& o : around()) ask(skin_key(*o.first), {o.first->id}, SKIN, true);
            for (const film::Track& t : now.tracks) for (const film::Cel& c : t.cels) ask(thumb_key(c), {c.id}, THUMB, true);
            for (const film::Track& t : now.tracks) { const film::Box z = zone(t); if (!whole(z)) for (const film::Cel& c : t.cels) { ask(near_key(c, z), {c.id}, int(THUMB / max(z.x1 - z.x0, z.y1 - z.y0)), true); if (!w.empty() && w.back().key == near_key(c, z)) w.back().part = z; } }
            for (int i = 1; i < n; ++i) { const film::Shot& s = plan[size_t((at + i) % n)]; ask(key(s), ids(s), preview(), false); }
        } else if (now.open) ask(key_of({now.rest, 5}), {}, 720, false);
        return w;
    }
    void pump(bool look) {
        if (GetAsyncKeyState(VK_LBUTTON) < 0) return;
        std::vector<Want> w = wants();
        if (!look && w.empty()) return;
        if (waiting.exchange(true)) return;
        const uint64_t mark = now.mark;
        const int t = turn;
        bridge::post([this, mark, w, t] {
            Post p;
            p.turn = t;
            cels::look(mark, &p.sheet);
            p.looked = p.sheet.open && !p.sheet.same;
            if (p.sheet.same || p.sheet.mark == mark) for (const Want& i : w) {
                auto pic = std::make_shared<Picture>();
                if (i.alone ? cels::alone(i.ids[0], i.longest, pic.get()) : cels::picture(i.ids, i.longest, pic.get())) {
                    if (!whole(i.part)) { const int x = int(i.part.x0 * float(pic->w)), y = int(i.part.y0 * float(pic->h)); *pic = cut(*pic, x, y, max(1, int(ceilf(i.part.x1 * float(pic->w))) - x), max(1, int(ceilf(i.part.y1 * float(pic->h))) - y)); }
                    p.made.push_back({i.key, pic});
                }
            }
            { std::lock_guard<std::mutex> hold(lock); inbox.push_back(std::move(p)); }
            waiting = false;
        });
    }
    void empty_inbox() {
        std::vector<Post> in;
        { std::lock_guard<std::mutex> hold(lock); in.swap(inbox); }
        for (Post& p : in) {
            for (auto& m : p.made) keep(m.first, std::move(m.second));
            if (p.looked && p.turn == turn) { if (moving && p.sheet.w != now.w) leave(); take(p.sheet); }
            if (!p.made.empty()) again();
        }
    }

    std::vector<std::pair<const film::Cel*, int>> around() const {
        std::vector<std::pair<const film::Cel*, int>> o;
        if (!any() || active >= int(now.tracks.size())) return o;
        const film::Track& t = now.tracks[size_t(active)];
        const int n = int(t.cels.size()), at = t.at(tick_);
        for (int far_ = 3; far_ > 0; --far_) for (int side = -1; side < 2; side += 2) {
            if (far_ > (side < 0 ? settings->film_before : settings->film_after)) continue;
            int i = at + side * far_;
            if (settings->film_mode == film::LOOP && n > far_ * 2) i = (i + n) % n;
            if (at >= 0 && i >= 0 && i < n && i != at) o.push_back({&t.cels[size_t(i)], side * far_});
        }
        return o;
    }
    void show_skin() {
        HWND canvas = view::window();
        const auto o = settings->film_onion && !playing && !moving ? around() : std::vector<std::pair<const film::Cel*, int>>();
        if (o.empty() || !canvas || !IsWindowVisible(canvas) || IsIconic(host.owner)) { if (sheet_ && IsWindowVisible(sheet_)) { ShowWindow(sheet_, SW_HIDE); seen = {}; } return; }
        decltype(seen) s{};
        GetWindowRect(canvas, &s.r);
        view::to_client(0, 0, &s.a);
        view::to_client(float(now.w), float(now.h), &s.b);
        std::vector<Shown> pics;
        for (const auto& i : o) { pics.push_back(kept_picture(skin_key(*i.first))); s.mark = key_of({s.mark, skin_key(*i.first), uint64_t(i.second + 8), uint64_t(pics.back() != nullptr)}); }
        if (sheet_ && !memcmp(&s, &seen, sizeof s)) return;
        if (!sheet_) {
            WNDCLASSW c{};
            c.lpfnWndProc = DefWindowProcW;
            c.hInstance = module_;
            c.lpszClassName = SHEET;
            RegisterClassW(&c);
            sheet_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, SHEET, L"", WS_POPUP, 0, 0, 1, 1, host.owner, nullptr, module_, nullptr);
            if (!sheet_) return;
        }
        seen = s;
        Buffer b;
        const int w = s.r.right - s.r.left, h = s.r.bottom - s.r.top;
        if (!b.size(w, h)) return;
        memset(b.px, 0, size_t(w) * size_t(h) * 4);
        {
            G::Bitmap m(w, h, w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(b.px));
            G::Graphics g(&m);
            POINT o0{}, x{}, y{};
            view::to_client(0, 0, &o0); view::to_client(float(now.w), 0, &x); view::to_client(0, float(now.h), &y);
            const G::PointF to[3] = {{G::REAL(o0.x), G::REAL(o0.y)}, {G::REAL(x.x), G::REAL(x.y)}, {G::REAL(y.x), G::REAL(y.y)}};
            g.SetInterpolationMode(G::InterpolationModeBilinear);
            g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
            for (size_t i = 0; i < o.size(); ++i) if (pics[i]) {
                Picture& p = *pics[i];
                G::Bitmap pic(p.w, p.h, p.w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(p.px.data()));
                const bool past = o[i].second < 0;
                const float r = past ? 0.55f : 0.0f, gr = past ? 0.05f : 0.22f, bl = past ? 0.08f : 0.6f;
                const G::ColorMatrix tint = {{{0.45f, 0, 0, 0, 0}, {0, 0.45f, 0, 0, 0}, {0, 0, 0.45f, 0, 0}, {0, 0, 0, 0.42f / float(abs(o[i].second)), 0}, {r, gr, bl, 0, 1}}};
                G::ImageAttributes a;
                a.SetColorMatrix(&tint);
                g.DrawImage(&pic, to, 3, 0, 0, G::REAL(p.w), G::REAL(p.h), G::UnitPixel, &a);
            }
        }
        SIZE size = {w, h};
        POINT zero = {}, where = {s.r.left, s.r.top};
        BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(sheet_, nullptr, &where, &size, b.dc, &zero, 0, &how, ULW_ALPHA);
        ShowWindow(sheet_, SW_SHOWNOACTIVATE);
    }

    int round() const { int n = 0; for (int i : run) n += plan[size_t(i)].ticks; return n; }
    void play(bool on) {
        if (on == playing) return;
        playing = on;
        if (on) {
            said.clear();
            since = clock();
            from_ = !moving && settings->film_mode == film::ONCE && tick_ >= length - 1 ? 0 : tick_;
            SetTimer(self, PLAY, 10, nullptr);
        } else { KillTimer(self, PLAY); if (!moving) see(); }
        again();
    }
    void advance() {
        const int passed = from_ + int(seconds(since) * fps());
        int t = 0;
        if (moving) t = passed % ticks();
        else {
            const int n = round();
            if (!n) { play(false); return; }
            if (settings->film_mode == film::ONCE && passed >= n) { tick_ = length - 1; play(false); return; }
            int left = passed % n;
            for (int i : run) { const film::Shot& s = plan[size_t(i)]; if (left < s.ticks) { t = s.start + left; break; } left -= s.ticks; }
        }
        if (t != tick_) { tick_ = t; follow(); again(); }
    }
    void follow() {
        const int x = tick_ * px(unit), room = strip.right - strip.left - px(SIDE_PX);
        if (room > 0 && (x < scroll || x + px(unit) > scroll + room)) scroll = max(0, x - room / 4);
    }
    void tick(UINT_PTR id) override {
        if (id == PLAY) { if (playing) advance(); return; }
        empty_inbox();
        if (moving) make_frames(3);
        pump(++beat % LOOK_EVERY == 1);
        show_skin();
    }

    void visit(int track, int cel) {
        if (track < 0 || track >= int(now.tracks.size()) || cel < 0 || cel >= int(now.tracks[size_t(track)].cels.size())) return;
        play(false);
        active = track;
        tick_ = now.tracks[size_t(track)].start(cel);
        follow();
        ++turn;
        const uint32_t id = now.tracks[size_t(track)].cels[size_t(cel)].id;
        const std::wstring hint = now.name;
        bridge::post([id, hint] { cels::go(id, hint); });
        see();
        again();
    }
    void step(int by) {
        if (!any() || active >= int(now.tracks.size())) return;
        const film::Track& t = now.tracks[size_t(active)];
        const int n = int(t.cels.size());
        if (n) visit(active, (max(0, t.at(tick_)) + by + n) % n);
    }
    const film::Cel* current() const {
        if (!any() || active >= int(now.tracks.size())) return nullptr;
        const film::Track& t = now.tracks[size_t(active)];
        const int i = t.at(tick_);
        return i < 0 ? nullptr : &t.cels[size_t(i)];
    }
    void hold(int track, int cel, int ticks) {
        const film::Cel c = now.tracks[size_t(track)].cels[size_t(cel)];
        ticks = max(1, min(film::MOST_HOLD, ticks));
        if (all_) { std::vector<uint32_t> v; for (const film::Cel& o : now.tracks[size_t(track)].cels) v.push_back(o.id); change([v, ticks] { return cels::holds(v, ticks); }); return; }
        if (ticks == c.hold) return;
        change([c, ticks] { return cels::rename(c.id, film::with_hold(c.name, ticks)); });
    }
    void add() { if (const film::Cel* c = current()) { const uint32_t id = c->id; play(false); change([id] { return cels::add(id); }); } }
    void copy() { if (const film::Cel* c = current()) { const uint32_t id = c->id; play(false); change([id] { return cels::copy(id); }); } }
    void remove() { if (const film::Cel* c = current()) { const uint32_t id = c->id; play(false); change([id] { return cels::remove(id); }); } }
    void turn_round() {
        if (!any() || active >= int(now.tracks.size())) return;
        std::vector<uint32_t> v;
        for (const film::Cel& o : now.tracks[size_t(active)].cels) v.push_back(o.id);
        play(false);
        last_chosen = 0;
        if (v.size() > 1) change([v] { return cels::reverse(v); });
    }
    void start() { play(false); change([] { return cels::start(); }); }

    void enter() {
        play(false);
        if (!now.layer) { said = L"先在 SAI2 里选中一个画了东西的图层。"; return; }
        if (now.track >= 0 && now.cel >= 0 && now.tracks[size_t(now.track)].cels[size_t(now.cel)].id != now.chosen) { said = L"小文件夹做的帧用不了，换单个图层。"; return; }
        const uint32_t id = now.chosen;
        const auto v = any() ? ids(plan[size_t(shot_at(tick_))]) : std::vector<uint32_t>();
        auto p = std::make_shared<cels::Parts>();
        if (!cels::read([=] { return cels::parts(id, v, 720, p.get()); })) { said = L"没有读到画布，再试一次。"; return; }
        const film::Box b = film::bounds(p->own.data(), p->w, p->h);
        if (b.empty()) { said = L"这个图层是空的，先画点东西。"; return; }
        const float w = float(b.x1 - b.x0), left = (float(b.x0) + w / 2) / w, right = (float(p->w) - float(b.x0)) / w - 0.5f;
        move_.dx = left >= right ? -min(1.2f, left) : min(1.2f, right); move_.dy = 0; move_.grow = 1; move_.angle = 0;
        base = std::move(*p); box = b; moved = id; moving = true; said.clear(); tick_ = 0;
        fresh_frames();
        play(true);
    }
    void leave() { play(false); moving = false; frames.clear(); base = cels::Parts(); tick_ = 0; }
    void fresh_frames() {
        move_.pace = max(1, (fps() + 6) / 12);
        cut_ = film::stills(move_, count);
        tick_ %= ticks();
        frames.assign(cut_.size(), nullptr);
        make_frames(1);
    }
    void make_frames(int most) {
        const int n_ = int(cut_.size()), at_ = int(still_at(tick_));
        for (int k = 0; k < n_ && most > 0; ++k) {
            const int i = (at_ + k) % n_;
            if (frames[size_t(i)]) continue;
            --most;
            auto p = std::make_shared<Picture>();
            p->w = base.w; p->h = base.h; p->px = base.below;
            std::vector<uint16_t> own(base.own.size());
            film::warp(base.own.data(), base.w, base.h, box, move_, cut_[size_t(i)].t, own.data());
            std::vector<uint32_t> flat(p->px.size());
            for (size_t n = 0; n < flat.size(); ++n) { const uint16_t* q = &own[n * 4]; if (const int a = q[3]) { uint32_t c = uint32_t((a * 255 + 8192) >> 14) << 24; for (int s = 0; s < 3; ++s) c |= uint32_t(min(255, (int(q[s]) * 255 + a / 2) / a)) << (8 * s); flat[n] = c; } }
            over(p->px.data(), flat.data(), flat.size());
            over(p->px.data(), base.above.data(), base.above.size());
            frames[size_t(i)] = p;
            again();
        }
    }
    void build() {
        const uint32_t id = moved;
        const film::Move m = move_;
        const int n = count;
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        leave();
        change([=] { return cels::animate(id, m, n); });
        if (said.empty()) play(true);
    }

    void save() {
        play(false);
        if (!any()) return;
        std::vector<form::Field> f{{L"格式", L"GIF"}, {L"大小", L"画布大小"}, {L"范围", L"整张画布"}, {L"背景", L"透明"}, {L"播放", L"一直循环"}};
        f[0].choice = {L"GIF", L"APNG", L"MP4", L"一张张 PNG", L"拼成一张图"};
        f[1].choice = {L"画布大小", L"表情 240 × 240", L"长边 1080", L"长边 800", L"长边 500", L"长边 320", L"长边 128"};
        for (int k : {8, 4, 2}) if (max(now.w, now.h) * k <= 2048) f[1].choice.insert(f[1].choice.begin() + 1, L"放大 " + std::to_wstring(k) + L" 倍");
        f[2].choice = {L"整张画布", L"只留画的部分"};
        f[3].choice = {L"透明", L"白色"};
        f[4].choice = {L"一直循环", L"1 次", L"2 次", L"3 次", L"4 次"};
        if (!form::ask(self, L"导出动画", &f)) return;
        const std::wstring kind = f[0].value;
        const std::wstring& size = f[1].value;
        const size_t digit = size.find_first_of(L"0123456789");
        const int number = digit == std::wstring::npos ? 0 : _wtoi(size.c_str() + digit), longest = size[0] == L'放' ? -number : number, rounds = _wtoi(f[4].value.c_str());
        const int how = (f[2].value == L"只留画的部分" ? CUT_OFF : 0) | (size[0] == L'表' ? SQUARE : 0);
        const bool film_ = kind == L"MP4", many = kind == L"一张张 PNG", white = film_ || f[3].value == L"白色";
        const bool sheet = kind == L"拼成一张图";
        std::wstring path = kind == L"GIF" ? L"动画.gif" : film_ ? L"动画.mp4" : L"动画.png";
        if (many ? !form::folder(self, L"每一帧存成一张 PNG，放在哪个文件夹", &path)
                 : !form::file(self, true, L"导出动画", kind == L"GIF" ? L"GIF 动画 (*.gif)\0*.gif\0\0" : film_ ? L"MP4 视频 (*.mp4)\0*.mp4\0\0" : sheet ? L"PNG 图片 (*.png)\0*.png\0\0" : L"APNG 动画 (*.png)\0*.png\0\0", kind == L"GIF" ? L"gif" : film_ ? L"mp4" : L"png", &path)) return;
        write(kind, path, longest, white, rounds, how);
    }
    void write(const std::wstring& kind, const std::wstring& path, int longest, bool white, int rounds, int how) {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_WAIT)));
        sync();
        if (!any()) return;
        const bool many = kind == L"一张张 PNG", film_ = kind == L"MP4";
        std::vector<Picture> pics;
        RECT part{0, 0, now.w, now.h};
        if (film_) {
            const double k = min(1.0, min(3840.0 / max(1, now.w), 2160.0 / max(1, now.h)));
            if (k < 1) longest = min(longest > 0 ? longest : INT_MAX, int(max(now.w, now.h) * k));
        }
        {
            const double big = max(1, max(now.w, now.h)), small_ = longest > 0 ? min(1.0, longest / big) : 1.0;
            MEMORYSTATUSEX mem{};
            mem.dwLength = sizeof mem;
            GlobalMemoryStatusEx(&mem);
            if (double(now.w) * now.h * 4 * (small_ * small_ * double(plan.size()) + 3) > double(mem.ullAvailPageFile) * 0.6) { said = L"画布太大，换小一点的尺寸再导出。"; return; }
        }
        if (how & CUT_OFF) {
            part = {now.w, now.h, 0, 0};
            for (const film::Shot& s : plan) {
                const auto v = ids(s);
                auto p = std::make_shared<Picture>();
                if (!cels::read([=] { return cels::picture(v, 1 << 30, p.get()); }, 60000)) { said = L"没有读到画布，再试一次。"; return; }
                const RECT d = drawn(*p);
                if (d.right) part = {min(part.left, d.left), min(part.top, d.top), max(part.right, d.right), max(part.bottom, d.bottom)};
            }
            if (!part.right) part = {0, 0, now.w, now.h};
        }
        for (const film::Shot& s : plan) {
            const auto v = ids(s);
            auto p = std::make_shared<Picture>();
            const int most = longest > 0 && !(how & CUT_OFF) ? longest : 1 << 30;
            if (!cels::read([=] { return cels::picture(v, most, p.get()); }, 60000)) { said = L"没有读到画布，再试一次。"; return; }
            if (how & CUT_OFF) *p = cut(*p, part.left, part.top, part.right - part.left, part.bottom - part.top);
            const int up = how & SQUARE && longest > 0 ? longest / max(1, max(p->w, p->h)) : -longest;
            Picture q = up > 1 ? larger(*p, up) : scaled(*p, longest);
            if (how & SQUARE) q = cut(q, (q.w - longest) / 2, (q.h - longest) / 2, longest, longest);
            if (white) { std::vector<uint32_t> o(q.px.size(), 0xffffffff); over(o.data(), q.px.data(), o.size()); q.px.swap(o); }
            pics.push_back(std::move(q));
        }
        const int w = pics[0].w, h = pics[0].h;
        bool good = true;
        if (many) {
            std::wstring stem = path + L"\\帧";
            for (int k = 2; GetFileAttributesW((stem + L"_001.png").c_str()) != INVALID_FILE_ATTRIBUTES; ++k) stem = path + L"\\帧(" + std::to_wstring(k) + L")";
            int n = 0;
            for (size_t i = 0; i < pics.size(); ++i) for (int k = 0; k < plan[i].ticks; ++k) { wchar_t t[16]; swprintf(t, 16, L"_%03d.png", ++n); good &= win::save_png(stem + t, pics[i].px.data(), w, h, !white); }
            said = good ? L"存好了，" + std::to_wstring(n) + L" 张。" : L"有几张没有保存成功，可能磁盘满了。";
            return;
        }
        if (kind == L"拼成一张图") {
            int least = 0;
            for (const film::Shot& s : plan) { int a = s.ticks, b = least; while (b) { const int c = a % b; a = b; b = c; } least = a; }
            std::vector<int> each;
            for (size_t i = 0; i < plan.size(); ++i) for (int k = 0; k < plan[i].ticks / max(1, least); ++k) each.push_back(int(i));
            const int n = int(each.size()), across = max(1, min(n, int(ceil(sqrt(double(n) * h / w))))), down_ = (n + across - 1) / across;
            if (w * across > 16384 || h * down_ > 16384 || double(w) * across * h * down_ > 1.2e8) { said = L"拼起来太大，换小一点的尺寸再导出。"; return; }
            Picture all;
            all.w = w * across; all.h = h * down_; all.px.assign(size_t(all.w) * size_t(all.h), white ? 0xffffffff : 0);
            for (int i = 0; i < n; ++i) for (int y = 0; y < h; ++y) memcpy(&all.px[size_t(i / across * h + y) * size_t(all.w) + size_t(i % across * w)], &pics[size_t(each[size_t(i)])].px[size_t(y) * size_t(w)], size_t(w) * 4);
            said = win::save_png(path, all.px.data(), all.w, all.h, !white) ? L"存好了，一行 " + std::to_wstring(across) + L" 张，共 " + std::to_wstring(n) + L" 张，每张 " + std::to_wstring(w) + L" × " + std::to_wstring(h) + L"。" : L"没有保存成功，可能磁盘满了。";
            return;
        }
        if (film_) {
            std::vector<int> each;
            for (int r = 0; r < max(1, rounds); ++r) for (int i : run) for (int k = 0; k < plan[size_t(i)].ticks; ++k) each.push_back(i);
            movie::Strip s;
            s.w = max(16, w & ~1); s.h = max(16, h & ~1); s.fps = fps(); s.count = int(each.size());
            std::vector<uint32_t> even(size_t(s.w) * size_t(s.h), 0xffffff);
            s.frame = [&](int i) -> const uint32_t* {
                if (i && each[size_t(i)] == each[size_t(i) - 1]) return nullptr;
                const Picture& p = pics[size_t(each[size_t(i)])];
                for (int y = 0; y < min(h, s.h); ++y) memcpy(&even[size_t(y) * size_t(s.w)], &p.px[size_t(y) * size_t(w)], size_t(min(w, s.w)) * 4);
                return even.data();
            };
            if (const wchar_t* wrong = movie::write(path, s)) { said = std::wstring(wrong) + L"。"; return; }
        } else {
            std::string all;
            if (kind == L"GIF") {
                std::vector<gif::Frame> all_;
                int t = 0;
                for (int i : run) { const int n = plan[size_t(i)].ticks; all_.push_back({pics[size_t(i)].px.data(), film::delay(t, t + n, fps())}); t += n; }
                all = gif::make(w, h, all_, rounds);
            } else {
                std::vector<std::string> one(pics.size()), pngs;
                std::vector<int> ticks;
                for (size_t i = 0; i < pics.size(); ++i) one[i] = win::png(pics[i].px.data(), w, h);
                for (int i : run) { pngs.push_back(one[size_t(i)]); ticks.push_back(plan[size_t(i)].ticks); }
                all = film::apng(pngs, ticks, fps(), rounds);
            }
            good = !all.empty() && store::write_file(path, all);
        }
        WIN32_FILE_ATTRIBUTE_DATA d{};
        GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d);
        const double kb = double(d.nFileSizeLow) / 1024;
        wchar_t size[32];
        swprintf(size, 32, kb < 1000 ? L"%.0f KB" : L"%.1f MB", kb < 1000 ? kb : kb / 1024);
        said = good ? L"存好了，" + std::to_wstring(w) + L" × " + std::to_wstring(h) + L"，" + size + L"。" : L"没有保存成功，可能磁盘满了。";
    }

    int tick_of(int x) const { return max(0, min(length - 1, (x - int(strip.left) - px(SIDE_PX) + scroll) / max(1, px(unit)))); }
    int gap_of(int x, int track) const {
        const int at = x - strip.left - px(SIDE_PX) + scroll;
        const film::Track& t = now.tracks[size_t(track)];
        int pos = 0;
        for (int i = 0; i < int(t.cels.size()); ++i) { const int w = t.cels[size_t(i)].hold * px(unit); if (at < pos + w / 2) return i; pos += w; }
        return int(t.cels.size());
    }
    float part(const RECT& r, int x) const { return min(1.0f, max(0.0f, float(x - r.left - px(7)) / float(max(1L, r.right - r.left - px(14))))); }
    void press(POINT p, Press how) override {
        if (how != LEFT) return;
        grab = NOTHING;
        if (PtInRect(&speed, p)) grab = SPEED;
        else if (moving && PtInRect(&much_, p)) grab = MUCH;
        else if (moving && PtInRect(&count_, p)) grab = COUNT;
        else if (const Grab h = handle(p)) { grab = h; grab_from = p; grab_move = move_; play(false); tick_ = far_tick(); again(); return; }
        else if (!moving && any() && PtInRect(&strip, p)) {
            for (const Block& b : blocks) if (PtInRect(&b.r, p)) {
                grab_track = b.track; grab_cel = b.cel; grab_from = p; drop_at = -1;
                grab_hold = now.tracks[size_t(b.track)].cels[size_t(b.cel)].hold;
                grab = p.x >= b.r.right - px(EDGE_PX) ? HOLD : CEL;
                if (grab == CEL) visit(b.track, b.cel);
                return;
            }
            const int row = p.y - strip.top - px(TOP_PX);
            if (p.x < strip.left + px(SIDE_PX) && row >= 0) { const int t = row / px(ROW_PX) + down; if (t < int(now.tracks.size())) visit(t, max(0, now.tracks[size_t(t)].at(tick_))); return; }
            if (row < 0 && p.x >= strip.left + px(SIDE_PX)) { grab = RULER; play(false); }
        }
        drag(p);
    }
    void drag(POINT p) override {
        switch (grab) {
        case SPEED: { const int was = fps(), f = 1 + int(part(speed, p.x) * (FASTEST - 1) + 0.5f); if (f != was) { if (playing) { from_ = moving ? tick_ : played(); since = clock(); } settings->film_fps = f; if (moving && move_.way == film::BLINK) fresh_frames(); again(); } break; }
        case MUCH: { const float m = part(much_, p.x); if (fabsf(m - move_.much) > 0.004f) { move_.much = m; fresh_frames(); again(); } break; }
        case COUNT: { const int n = 4 + int(part(count_, p.x) * 20 + 0.5f); if (n != count) { count = n; fresh_frames(); again(); } break; }
        case SHIFT_: case GROW: case ROLL: {
            if (shown.Width < 1) break;
            const float k = float(base.w) / shown.Width;
            move_ = grab_move;
            if (grab == SHIFT_) { move_.dx += float(p.x - grab_from.x) * k / float(box.x1 - box.x0); move_.dy += float(p.y - grab_from.y) * k / float(box.y1 - box.y0); }
            else {
                G::PointF o[6];
                outline(o);
                const float ax = float(grab_from.x) - o[5].X, ay = float(grab_from.y) - o[5].Y, bx = float(p.x) - o[5].X, by = float(p.y) - o[5].Y;
                if (grab == GROW) move_.grow = max(0.05f, min(8.0f, move_.grow * hypotf(bx, by) / max(1.0f, hypotf(ax, ay))));
                else {
                    move_.angle += atan2f(ax * by - ay * bx, ax * bx + ay * by);
                    if (GetKeyState(VK_SHIFT) < 0) move_.angle = floorf(move_.angle / 0.2617994f + 0.5f) * 0.2617994f;
                }
            }
            tick_ = far_tick(); fresh_frames(); again();
            break;
        }
        case RULER: { const int t = tick_of(p.x); if (t != tick_) { tick_ = t; again(); } break; }
        case HOLD: {
            const int start = strip.left + px(SIDE_PX) - scroll + now.tracks[size_t(grab_track)].start(grab_cel) * px(unit);
            const int h = max(1, min(film::MOST_HOLD, int(float(p.x - start) / float(px(unit)) + 0.5f)));
            SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_SIZEWE)));
            if (h != grab_hold) { grab_hold = h; again(); }
            break;
        }
        case CEL: { if (drop_at < 0 && abs(p.x - grab_from.x) < px(6)) break; const int g = gap_of(p.x, grab_track); if (g != drop_at) { drop_at = g; again(); } break; }
        default: break;
        }
    }
    int played() const {
        int n = 0;
        for (int i : run) { const film::Shot& s = plan[size_t(i)]; if (tick_ >= s.start && tick_ < s.start + s.ticks) return n + tick_ - s.start; n += s.ticks; }
        return 0;
    }
    void lift(POINT) override {
        const Grab was = grab;
        grab = NOTHING;
        if (was == HOLD) hold(grab_track, grab_cel, grab_hold);
        if (was == SHIFT_ || was == GROW || was == ROLL) play(true);
        if (was == RULER) see();
        if (was == CEL && drop_at >= 0) {
            const int to = drop_at > grab_cel ? drop_at - 1 : drop_at, from = grab_cel;
            drop_at = -1;
            if (to != from && grab_track < int(now.tracks.size())) { const auto& c = now.tracks[size_t(grab_track)].cels; const uint32_t a = c[size_t(from)].id, b = c[size_t(to)].id; const bool above = to > from; last_chosen = 0; change([=] { return cels::move(a, b, above); }); }
        }
        again();
    }
    void hover(POINT p) override {
        if (moving) { if (const Grab h = handle(p)) SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(h == SHIFT_ ? IDC_SIZEALL : h == ROLL ? IDC_HAND : IDC_CROSS))); return; }
        for (const Block& b : blocks) if (PtInRect(&b.r, p) && p.x >= b.r.right - px(EDGE_PX)) SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_SIZEWE)));
    }
    void wheel(POINT p, int by) override {
        if (!PtInRect(&strip, p) || moving) return;
        if (GetKeyState(VK_CONTROL) < 0) unit = max(14, min(120, unit + by * 8));
        else if (p.x < strip.left + px(SIDE_PX)) down = max(0, min(int(now.tracks.size()) - 1, down - by));
        else scroll = max(0, min(max(0, length * px(unit) - px(80)), scroll - by * px(90)));
        again();
    }
    bool key(WPARAM k) override {
        if (k == VK_ESCAPE && moving) { leave(); again(); return true; }
        if (k == VK_SPACE) { play(!playing); return true; }
        if (moving) return false;
        if (k == VK_LEFT || k == VK_RIGHT) { step(k == VK_LEFT ? -1 : 1); return true; }
        if (k == 'N') { add(); again(); return true; }
        if (k == 'D') { copy(); again(); return true; }
        if (k == VK_DELETE) { remove(); again(); return true; }
        return false;
    }

    int tag(G::Graphics& g, int x, int y, icon::Id id, const wchar_t* name, std::function<void()> go, bool on = false, bool can = true) {
        const int w = px(42 + 12 * int(wcslen(name)));
        labeled(g, {x, y, x + w, y + px(26)}, id, name, std::move(go), on, can);
        return x + w + px(6);
    }
    void slider(G::Graphics& g, const RECT& r, const wchar_t* name, const std::wstring& value, float v) {
        const int mid = r.bottom - px(9), x0 = r.left + px(7), x1 = r.right - px(7), x = x0 + int(float(x1 - x0) * v);
        text(g, name, {r.left, r.top, r.right, r.top + px(16)}, px(12), soft(), 0);
        text(g, value, {r.left, r.top, r.right, r.top + px(16)}, px(12), ink(), 2);
        G::SolidBrush line(argb(host.look(theme::BORDER))), done(argb(soft())), knob(argb(ink()));
        g.FillRectangle(&line, x0, mid - px(1), x1 - x0, px(3));
        g.FillRectangle(&done, x0, mid - px(1), x - x0, px(3));
        g.FillEllipse(&knob, x - px(6), mid - px(6) + px(1) / 2, px(12), px(12));
    }
    void picture(G::Graphics& g, Picture& p) {
        const double k = min(double(screen.right - screen.left) / p.w, double(screen.bottom - screen.top) / p.h);
        const int w = max(1, int(p.w * k)), h = max(1, int(p.h * k)), x = (screen.left + screen.right - w) / 2, y = (screen.top + screen.bottom - h) / 2;
        G::SolidBrush paper(G::Color(255, 255, 255));
        g.FillRectangle(&paper, x, y, w, h);
        shown = {float(x), float(y), float(w), float(h)};
        G::Bitmap pic(p.w, p.h, p.w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(p.px.data()));
        g.SetInterpolationMode(k >= 2 && p.w == now.w ? G::InterpolationModeNearestNeighbor : playing ? G::InterpolationModeBilinear : G::InterpolationModeHighQualityBilinear);
        g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
        G::ImageAttributes edge;
        edge.SetWrapMode(G::WrapModeTileFlipXY);
        g.DrawImage(&pic, G::Rect(x, y, w, h), 0, 0, p.w, p.h, G::UnitPixel, &edge);
    }
    static uint32_t readable(uint32_t on) { return (on >> 16 & 255) * 299 + (on >> 8 & 255) * 587 + (on & 255) * 114 > 140000 ? 0x202020 : 0xffffff; }
    void timeline(G::Graphics& g) {
        blocks.clear();
        const int left = strip.left + px(SIDE_PX), u = px(unit), rows = int(now.tracks.size());
        G::SolidBrush floor(argb(mix(back(), ink(), 0.05))), line(argb(host.look(theme::BORDER))), accent(argb(host.look(theme::ACCENT)));
        g.FillRectangle(&floor, INT(strip.left), INT(strip.top), INT(strip.right - strip.left), INT(strip.bottom - strip.top));
        if (chase) { chase = false; follow(); }
        down = max(0, min(down, rows - 1));
        scroll = max(0, min(scroll, max(0, length * u - px(80))));
        g.SetClip(G::Rect(left, strip.top, strip.right - left, strip.bottom - strip.top));
        const int every = u >= px(24) ? 1 : 5;
        for (int t = scroll / u; t < length && left + t * u - scroll < strip.right; ++t) {
            const int x = left + t * u - scroll;
            const bool big = t % fps() == 0;
            g.FillRectangle(&line, x, INT(strip.top) + px(big ? 4 : 12), 1, px(big ? 14 : 6));
            if (t % every == 0) text(g, std::to_wstring(t + 1), {x + px(3), strip.top, x + px(40), strip.top + px(TOP_PX)}, px(10), soft(), 0);
        }
        for (int row = down; row < rows; ++row) {
            const film::Track& track = now.tracks[size_t(row)];
            const int top = strip.top + px(TOP_PX) + (row - down) * px(ROW_PX) + px(2), h = px(ROW_PX) - px(4), n = track.length();
            if (top >= strip.bottom || !n) continue;
            const int playing_cel = track.at(tick_);
            const film::Box z = zone(track);
            for (int t = 0; t < length;) {
                const int cel = track.at(t);
                const film::Cel& c = track.cels[size_t(cel)];
                const bool first = t < n;
                const int ticks = first && grab == HOLD && row == grab_track && cel == grab_cel ? grab_hold : c.hold;
                const int shift = first && grab == HOLD && row == grab_track && cel > grab_cel ? grab_hold - track.cels[size_t(grab_cel)].hold : 0;
                const RECT r{left + (t + shift) * u - scroll, top, left + (t + shift + ticks) * u - scroll - px(2), top + h};
                t += c.hold;
                if (r.right < left || r.left > strip.right) continue;
                const bool on = first && row == active && cel == playing_cel;
                G::SolidBrush paper(first ? G::Color(255, 255, 255) : G::Color(120, 255, 255, 255));
                g.FillRectangle(&paper, INT(r.left), INT(r.top), INT(r.right - r.left), INT(r.bottom - r.top));
                Shown p = whole(z) ? nullptr : kept_picture(near_key(c, z));
                if (p || (p = kept_picture(thumb_key(c)))) {
                    const int most_h = h - px(15), most_w = max(px(20), min(u, int(r.right - r.left)) - px(2)), th = whole(z) || p->w * most_h <= p->h * most_w ? most_h : max(1, most_w * p->h / p->w), tw = max(1, th * p->w / max(1, p->h));
                    G::Bitmap pic(p->w, p->h, p->w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(p->px.data()));
                    G::ColorMatrix faint = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, first ? 1.0f : 0.35f, 0}, {0, 0, 0, 0, 1}}};
                    G::ImageAttributes a;
                    a.SetColorMatrix(&faint);
                    g.SetInterpolationMode(th >= p->h ? G::InterpolationModeNearestNeighbor : G::InterpolationModeHighQualityBilinear);
                    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
                    G::GraphicsState keep_ = g.Save();
                    g.IntersectClip(G::Rect(r.left, r.top, r.right - r.left, r.bottom - r.top));
                    const int room = min(u, int(r.right - r.left)), tx = r.left + (room - tw) / 2;
                    g.DrawImage(&pic, G::Rect(tx, r.top + px(1) + (most_h - th) / 2, tw, th), 0, 0, p->w, p->h, G::UnitPixel, &a);
                    g.Restore(keep_);
                }
                const uint32_t bar = on ? host.look(theme::ACCENT) : mix(back(), ink(), first ? 0.16 : 0.07);
                G::SolidBrush foot(argb(bar));
                g.FillRectangle(&foot, INT(r.left), INT(r.bottom) - px(14), INT(r.right - r.left), px(14));
                if (r.right - r.left > px(12)) text(g, (c.name == L"图层" ? L"" : c.name) + (ticks > 1 ? L"  ×" + std::to_wstring(ticks) : L""), {r.left + px(3), r.bottom - px(14), r.right - px(2), r.bottom}, px(10), on ? readable(bar) : first ? ink() : soft(), 0);
                if (on) { G::Pen pen(argb(host.look(theme::ACCENT)), G::REAL(px(2))); g.DrawRectangle(&pen, INT(r.left) + px(1), INT(r.top) + px(1), INT(r.right - r.left) - px(2), INT(r.bottom - r.top) - px(2)); }
                if (first) blocks.push_back({{max(r.left, LONG(left)), r.top, r.right + px(2), r.bottom}, row, cel});
            }
            if (grab == CEL && drop_at >= 0 && row == grab_track) g.FillRectangle(&accent, left + track.start(drop_at) * u - scroll - px(2), top - px(2), px(3), h + px(4));
        }
        G::SolidBrush head(G::Color(214, 69, 65));
        const int x = left + tick_ * u - scroll;
        g.FillRectangle(&head, x, INT(strip.top), px(2), INT(strip.bottom - strip.top));
        g.FillRectangle(&head, x - px(3), INT(strip.top), px(8), px(5));
        g.ResetClip();
        for (int row = down; row < rows; ++row) {
            const int top = strip.top + px(TOP_PX) + (row - down) * px(ROW_PX);
            if (top + px(20) > strip.bottom) break;
            if (row == active) g.FillRectangle(&accent, INT(strip.left), top + px(2), px(3), px(ROW_PX) - px(4));
            text(g, now.tracks[size_t(row)].name, {strip.left + px(9), top + px(4), left - px(4), top + px(ROW_PX) - px(18)}, px(12), row == active ? ink() : soft(), 0);
            text(g, std::to_wstring(now.tracks[size_t(row)].cels.size()) + L" 张", {strip.left + px(9), top + px(ROW_PX) - px(22), left - px(4), top + px(ROW_PX) - px(4)}, px(11), soft(), 0);
        }
    }
    void motion(G::Graphics& g, int m, int y, int right) {
        int x = m;
        for (int i = 0; i < film::WAYS; ++i) x = tag(g, x, y, WAY_ICONS[i], WAY_NAMES[i], [this, i] { move_.way = i; fresh_frames(); }, move_.way == i);
        y += px(36); x = m;
        const int w = px(76);
        labeled(g, {right - w, y, right, y + px(26)}, icon::CHECK, L"生成", [this] { build(); }, true);
        labeled(g, {right - w * 2 - px(6), y, right - w - px(6), y + px(26)}, icon::CLOSE, L"取消", [this] { leave(); });
        if (move_.way == film::SLIDE) {
            x = tag(g, x, y, icon::IMPORT, L"进场", [this] { move_.enter = true; fresh_frames(); }, move_.enter);
            x = tag(g, x, y, icon::EXPORT, L"离场", [this] { move_.enter = false; fresh_frames(); }, !move_.enter) + px(8);
            for (int i = 0; i < film::EASES; ++i) x = row(g, x, y, EASE_NAMES[i], [this, i] { move_.ease = i; fresh_frames(); }, move_.ease == i);
            x = tag(g, x + px(8), y, icon::SUN_DIM, L"渐隐", [this] { move_.fade = !move_.fade; fresh_frames(); }, move_.fade) + px(8);
            count_ = {x, y - px(5), x + px(130), y + px(27)};
            slider(g, count_, L"张数", std::to_wstring(count), float(count - 4) / 20);
            return;
        }
        const bool rooted = film::rooted(move_.way), much = move_.way != film::TURNING;
        text(g, move_.way == film::FLOAT || move_.way == film::BOUNCE ? L"从" : L"固定", {x, y, x + px(34), y + px(26)}, px(12), rooted ? soft() : mix(back(), ink(), 0.35), 0); x += px(34);
        for (int i = 0; i < film::SIDES; ++i) x = row(g, x, y, SIDE_NAMES[i], [this, i] { move_.side = i; fresh_frames(); }, rooted && move_.side == i, rooted);
        x += px(12);
        much_ = {x, y - px(5), x + px(130), y + px(27)}; x += px(146);
        slider(g, much_, L"幅度", much ? std::to_wstring(int(move_.much * 100 + 0.5f)) : L"一整圈", much ? move_.much : 1.0f);
        if (!much) much_ = {};
        count_ = {x, y - px(5), x + px(130), y + px(27)}; x += px(146);
        wchar_t gap[32];
        swprintf(gap, 32, L"%.1f 秒", cut_.empty() ? 0.0 : double(cut_[0].hold) / fps());
        const bool wink = move_.way == film::BLINK;
        slider(g, count_, wink ? L"间隔" : L"张数", wink ? gap : std::to_wstring(count), float(count - 4) / 20);
    }
    void paint(G::Graphics& g, Buffer& b) override {
        const int m = px(10), rows = moving || !any() ? 0 : max(1, min(3, int(now.tracks.size()))), low = moving ? px(76) : px(40), band = rows ? px(TOP_PX) + rows * px(ROW_PX) + px(4) : 0;
        blocks.clear(); strip = much_ = count_ = {};
        const int bar = b.h - low - (band ? band + px(8) : 0) - px(36);
        screen = {m, m, b.w - m, bar - px(8)};
        G::SolidBrush floor(argb(host.look(theme::CANVAS)));
        g.FillRectangle(&floor, INT(screen.left), INT(screen.top), INT(screen.right - screen.left), INT(screen.bottom - screen.top));
        Shown p;
        if (moving) p = frames[still_at(tick_ % ticks())];
        else if (any()) p = kept_picture(key(plan[size_t(shot_at(tick_))]));
        else p = kept_picture(key_of({now.rest, 5}));
        if (p) last_picture = p;
        if (last_picture && now.open) picture(g, *last_picture);
        else text(g, now.open ? L"正在读画布 ..." : L"先在 SAI2 里新建或打开一张画布", screen, px(13), soft());

        if (moving && move_.way == film::SLIDE && shown.Width > 1) {
            G::PointF o[6];
            outline(o);
            const uint32_t blue = 0x2f7fe0;
            g.SetClip(G::Rect(screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top));
            g.SetSmoothingMode(G::SmoothingModeAntiAlias);
            G::Pen line(argb(blue), float(px(2)) * 0.75f), path(argb(blue, 150), float(px(2)) * 0.75f);
            path.SetDashStyle(G::DashStyleDash);
            G::SolidBrush white(argb(0xffffff)), full(argb(blue));
            const G::PointF home{shown.X + float(box.x0 + box.x1) / 2 * shown.Width / float(base.w), shown.Y + float(box.y0 + box.y1) / 2 * shown.Height / float(base.h)};
            g.DrawLine(&path, home, o[5]);
            g.DrawPolygon(&line, o, 4);
            g.DrawLine(&line, G::PointF((o[0].X + o[1].X) / 2, (o[0].Y + o[1].Y) / 2), o[4]);
            const float r = float(px(5));
            for (int i = 0; i < 4; ++i) { g.FillRectangle(&white, o[i].X - r, o[i].Y - r, r * 2, r * 2); g.DrawRectangle(&line, o[i].X - r, o[i].Y - r, r * 2, r * 2); }
            g.FillEllipse(&full, o[4].X - r, o[4].Y - r, r * 2, r * 2);
            g.FillEllipse(&full, home.X - r * 0.7f, home.Y - r * 0.7f, r * 1.4f, r * 1.4f);
            g.SetSmoothingMode(G::SmoothingModeDefault);
            g.ResetClip();
        }

        const bool ready = moving || any();
        int x = m;
        x = row(g, x, bar, icon::STEP_BACK, L"上一张", [this] { step(-1); }, false, any() && !moving);
        x = row(g, x, bar, playing ? icon::PAUSE : icon::PLAY, playing ? L"停" : L"播放", [this] { play(!playing); }, playing, ready);
        x = row(g, x, bar, icon::STEP_NEXT, L"下一张", [this] { step(1); }, false, any() && !moving);
        static const icon::Id MODES_[] = {icon::REPEAT, icon::PINGPONG, icon::ONCE};
        static const wchar_t* const MODE_NAMES[] = {L"循环", L"来回", L"一次"};
        const int mode = settings->film_mode;
        x = tag(g, x + px(4), bar, MODES_[mode], MODE_NAMES[mode], [this] { settings->film_mode = (settings->film_mode + 1) % film::MODES; run = film::order(int(plan.size()), settings->film_mode); if (playing) { from_ = played(); since = clock(); } }, false, ready && !moving);
        speed = {x + px(4), bar - px(4), x + px(134), bar + px(27)};
        slider(g, speed, L"速度", std::to_wstring(fps()) + L" fps", float(fps() - 1) / (FASTEST - 1));
        x = speed.right + px(12);
        const int n = moving ? ticks() : length;
        int right = b.w - m;
        if (!moving) {
            const int after = right - px(40), before = after - px(46);
            const bool on = settings->film_onion;
            button(g, {after, bar, right, bar + px(26)}, (L"后 " + std::to_wstring(settings->film_after)).c_str(), [] { settings->film_after = (settings->film_after + 1) % 4; }, false, on);
            button(g, {before, bar, before + px(40), bar + px(26)}, (L"前 " + std::to_wstring(settings->film_before)).c_str(), [] { settings->film_before = (settings->film_before + 1) % 4; }, false, on);
            G::SolidBrush red(G::Color(on ? 255 : 90, 190, 60, 66)), blue(G::Color(on ? 255 : 90, 60, 96, 196));
            g.FillRectangle(&red, before + px(4), bar + px(22), px(32), px(2)); g.FillRectangle(&blue, after + px(4), bar + px(22), px(32), px(2));
            const int onion = before - px(6) - px(80);
            labeled(g, {onion, bar, onion + px(80), bar + px(26)}, icon::ONION, L"洋葱皮", [] { settings->film_onion = !settings->film_onion; }, on);
            const int alone = onion - px(6) - px(92);
            labeled(g, {alone, bar, alone + px(92), bar + px(26)}, icon::EYE, L"只看这帧", [this] { settings->film_alone = !settings->film_alone; if (settings->film_alone) see(); else bridge::post([] { cels::show({}, true); }); }, settings->film_alone);
            right = alone - px(6);
        }
        wchar_t time[64];
        if (n) swprintf(time, 64, L"%d / %d　%.1f 秒", tick_ + 1, n, double(n) / fps()); else wcscpy(time, now.open && !moving && now.tracks.empty() ? L"点「新建动画」开始" : L"");
        text(g, said.empty() ? time : said, {x, bar, right, bar + px(26)}, px(12), said.empty() ? soft() : ink(), 0);

        if (moving) { motion(g, m, b.h - low + px(4), b.w - m); return; }
        if (band) { strip = {m, bar + px(36), b.w - m, bar + px(36) + band}; timeline(g); }
        const int y = b.h - px(34);
        const film::Cel* c = current();
        x = m;
        if (any()) {
            x = tag(g, x, y, icon::FRAME_PLUS, L"新帧", [this] { add(); });
            x = tag(g, x, y, icon::COPY, L"复制", [this] { copy(); });
            x = tag(g, x, y, icon::TRASH, L"删除", [this] { remove(); });
            text(g, L"停", {x + px(6), y, x + px(24), y + px(26)}, px(12), soft(), 0); x += px(24);
            const auto by = [this](int d) { const film::Track& t = now.tracks[size_t(active)]; const int i = t.at(tick_); if (i >= 0) hold(active, i, t.cels[size_t(i)].hold + d); };
            x = row(g, x, y, icon::MINUS, L"少停一格", [by] { by(-1); }, false, c && c->hold > 1);
            text(g, std::to_wstring(c ? c->hold : 1), {x - px(4), y, x + px(20), y + px(26)}, px(13), ink()); x += px(22);
            x = row(g, x, y, icon::PLUS, L"多停一格", [by] { by(1); }, false, c != nullptr);
            x = tag(g, x, y, icon::COLUMNS, L"整段", [this] { all_ = !all_; }, all_);
            x = tag(g, x, y, icon::REFRESH, L"倒放", [this] { turn_round(); });
            x += px(8);
        }
        x = tag(g, x, y, icon::FOLDER_PLUS, L"新建动画", [this] { start(); }, !any() && now.open, now.open && now.track < 0);
        x = tag(g, x, y, icon::ACTIVITY, L"动一动", [this] { enter(); }, false, now.open && now.layer);
        help(g, x, y, any() ? L"文件夹里一个图层或小文件夹就是一帧；拖帧的右边改停几格，拖帧换顺序，Ctrl 加滚轮缩放" : L"名字里有「动画」的文件夹就是一段动画，里面一个图层是一帧");
        const int w = px(64);
        labeled(g, {b.w - m - w, y, b.w - m, y + px(26)}, icon::FILM, L"导出", [this] { save(); }, any(), any());
    }
#ifdef PLUGIN_DEV
public:
    std::wstring test_write(const std::wstring& kind, const std::wstring& path, int longest, bool white, int rounds, int how) { write(kind, path, longest, white, rounds, how); return said; }
    POINT test_spot(int i) { G::PointF o[6]; outline(o); return {LONG(o[i].X + 0.5f), LONG(o[i].Y + 0.5f)}; }
#endif
};
Flip& flip() { static Flip w; return w; }
}  // namespace
win::Window& extras::flipbook() { return flip(); }
void extras::before_unload() { flip().drop_sheet(); }
#ifdef PLUGIN_DEV
std::wstring extras::flip_write(const std::wstring& kind, const std::wstring& path, int longest, bool white, int rounds, int how) { return flip().test_write(kind, path, longest, white, rounds, how); }
POINT extras::flip_spot(int i) { return flip().test_spot(i); }
#endif
