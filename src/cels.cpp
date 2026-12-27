#include "cels.h"
#include <string.h>
#include <algorithm>
#include <functional>
#include <memory>
#include "bridge.h"
#include "edits.h"
#include "merged.h"
#include "sai.h"
#include "solo.h"

namespace cels {
namespace {
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
constexpr int FOLDER = 3, PIXELS = 4, PRINT_LEVEL = 3;
const sai::Film& at() { return sai::host->film; }
void* doc_now() { return sai::at<void*>(sai::host->filters.doc); }
uint32_t id_of(void* l) { return in<uint32_t>(l, 0x200); }
int kind(void* l) { return in<int>(l, 0x204); }
int depth(void* l) { return in<uint8_t>(l, 0x209); }
uint8_t& eye(void* l) { return in<uint8_t>(l, 0x20b); }
std::wstring name_of(void* l) { const wchar_t* n = in<const wchar_t*>(l, 0x278); return n ? std::wstring(n, wcsnlen(n, 250)) : L""; }

struct Node { void* layer; int up, end; };
struct Tree { std::vector<Node> n; std::vector<int> tracks; };
Tree tree(void* doc) {
    Tree t;
    std::vector<int> path;
    for (void* l = in<void*>(doc, 0x1d0); l && t.n.size() < 8000; l = in<void*>(l, 0)) {
        while (!path.empty() && depth(t.n[size_t(path.back())].layer) >= depth(l)) path.pop_back();
        t.n.push_back({l, path.empty() ? -1 : path.back(), int(t.n.size()) + 1});
        for (int p : path) t.n[size_t(p)].end = int(t.n.size());
        if (kind(l) == FOLDER) path.push_back(int(t.n.size()) - 1);
    }
    for (int i = 0; i < int(t.n.size());) {
        if (kind(t.n[size_t(i)].layer) == FOLDER && film::is_track(name_of(t.n[size_t(i)].layer))) { t.tracks.push_back(i); i = t.n[size_t(i)].end; } else ++i;
    }
    return t;
}
template <class F> void each_cel(const Tree& t, int track, F f) { for (int i = track + 1; i < t.n[size_t(track)].end; i = t.n[size_t(i)].end) f(i); }
int find(const Tree& t, uint32_t id) { for (size_t i = 0; i < t.n.size(); ++i) if (id_of(t.n[i].layer) == id) return int(i); return -1; }

void mix(uint64_t* h, uint64_t v) { *h = (*h ^ v) * 0x9e3779b97f4a7c15ull; *h ^= *h >> 29; }
void mix(uint64_t* h, const void* p, size_t bytes) {
    const uint64_t* q = static_cast<const uint64_t*>(p);
    uint64_t a = *h, b = ~*h;
    for (size_t i = 0; i + 1 < bytes / 8; i += 2) { a = (a ^ q[i]) * 0x9e3779b97f4a7c15ull; b = (b ^ q[i + 1]) * 0xc2b2ae3d27d4eb4full; a ^= a >> 31; b ^= b >> 29; }
    mix(h, a); mix(h, b);
}
void image_print(void* image, uint64_t* h) {
    if (!image) return;
    auto** state = in<const uint8_t**>(image, 0);
    auto** cell = in<const uint64_t**>(image, 8);
    for (int y = in<int>(image, 0x24); y < in<int>(image, 0x2c); ++y) for (int x = in<int>(image, 0x20); x < in<int>(image, 0x28); ++x) {
        const int s = state[y][x];
        if (s & 1) { mix(h, uint64_t(y) << 32 | uint32_t(x)); mix(h, reinterpret_cast<const void*>(cell[y][x]), 8192); }
        else if (s & 2) { mix(h, uint64_t(y) << 32 | uint32_t(x)); mix(h, cell[y][x]); }
    }
}
void set_print(void* l, bool eyes, uint64_t* h) {
    for (int o : {0x214, 0x218, 0x224}) mix(h, in<uint32_t>(l, o));
    mix(h, uint64_t(in<uint16_t>(l, 0x40)) << 8 | (eyes ? eye(l) : 0));
}
uint64_t print(const Tree& t, int from, int to, bool eyes_of_first) {
    uint64_t h = 1469598103934665603ull;
    for (int i = from; i < to; ++i) {
        void* l = t.n[size_t(i)].layer;
        mix(&h, uint64_t(kind(l)) << 8 | uint64_t(depth(l)));
        set_print(l, i > from || eyes_of_first, &h);
        const std::wstring n = name_of(l);
        if (kind(l) == PIXELS && i > from) for (wchar_t c : n) mix(&h, c);
        if (kind(l) != FOLDER) { image_print(in<void*>(l, 0xf0 + 8 * PRINT_LEVEL), &h); if (void* mask = in<void*>(l, 0x28)) image_print(in<void*>(mask, 0xf0 + 8 * PRINT_LEVEL), &h); }
    }
    return h;
}

void* task_doc(void* task) { return in<void*>(task, 0x60); }
const std::function<void(void*)>* quiet_job;
void quiet(void* task) { (*quiet_job)(task_doc(task)); }
void quietly(const std::function<void(void*)>& f) {
    quiet_job = &f;
    call<int(void (*)(void*), void*, void*)>(sai::host->act.quiet_run)(quiet, doc_now(), nullptr);
    quiet_job = nullptr;
}
bool can() { return edits::ready() && !solo::now() && IsWindowEnabled(tools::host.owner); }

merged::Size size_for(void* doc, int longest) {
    merged::Size s = merged::fit(doc, longest);
    if (s.level && std::max(s.w, s.h) < longest) s = merged::fit(doc, std::max(s.w, s.h) * 2);
    return s;
}
void straight(const uint16_t* p, uint32_t* to, int count) {
    for (int i = 0; i < count; ++i, p += 4) {
        const int a = std::min<int>(p[3], 16384);
        uint32_t c = uint32_t((a * 255 + 8192) >> 14) << 24;
        if (c) for (int k = 0; k < 3; ++k) c |= uint32_t(std::min(255, (int(p[k]) * 255 + a / 2) / a)) << (8 * k);
        to[i] = c ? c : 0;
    }
}
void draw(void* doc, const merged::Size& s, std::vector<uint32_t>* px, std::vector<uint16_t>* deep) {
    if (px) px->assign(size_t(s.w) * size_t(s.h), 0);
    if (deep) deep->assign(size_t(s.w) * size_t(s.h) * 4, 0);
    alignas(16) uint16_t t[4096];
    uint32_t c[1024];
    for (int y = 0; y < s.h; y += 32) for (int x = 0; x < s.w; x += 32) {
        merged::tile(doc, s.level, x / 32, y / 32, t, true);
        const int w = std::min(32, s.w - x), h = std::min(32, s.h - y);
        if (px) { straight(t, c, 1024); for (int r = 0; r < h; ++r) memcpy(&(*px)[size_t(y + r) * size_t(s.w) + size_t(x)], c + r * 32, size_t(w) * 4); }
        if (deep) for (int r = 0; r < h; ++r) memcpy(&(*deep)[(size_t(y + r) * size_t(s.w) + size_t(x)) * 4], t + r * 128, size_t(w) * 8);
    }
}
struct Eyes {
    void* doc;
    const Tree& t;
    std::vector<uint8_t> was;
    int single;
    Eyes(void* d, const Tree& tree_) : doc(d), t(tree_), single(in<int>(d, 0x27c)) { for (const Node& n : t.n) was.push_back(eye(n.layer)); in<int>(d, 0x27c) = 0; }
    void set() { call<void(void*)>(sai::host->edits.finish[0])(doc); }
    ~Eyes() { for (size_t i = 0; i < was.size(); ++i) eye(t.n[i].layer) = was[i]; in<int>(doc, 0x27c) = single; set(); }
};
bool inside(const Tree& t, int i, int of) { return i >= of && i < t.n[size_t(of)].end; }
bool leads_to(const Tree& t, int i, int to) { return i < to && t.n[size_t(i)].end > to; }
void only_cels(const Tree& t, const std::vector<uint32_t>& ids) {
    for (int k : t.tracks) each_cel(t, k, [&](int i) { eye(t.n[size_t(i)].layer) = std::count(ids.begin(), ids.end(), id_of(t.n[size_t(i)].layer)) ? 1 : 0; });
}
void set_eyes(const std::vector<std::pair<void*, uint8_t>>& change) {
    quietly([&](void* d) {
        for (const auto& c : change) eye(c.first) = c.second;
        call<void(void*)>(sai::host->edits.finish[0])(d);
        call<void(void*)>(at().saved_mark)(d);
        call<void(void*)>(sai::host->edits.finish[2])(d);
        call<void(void*)>(sai::host->edits.finish[4])(d);
        call<void(void*)>(at().panel)(d);
    });
}
}  // namespace

void look(uint64_t known, Sheet* out) {
    lift();
    void* doc = doc_now();
    if (!can() || !doc) { out->same = doc && known; return; }
    const Tree t = tree(doc);
    out->open = true;
    void* cur = in<void*>(doc, 0x230);
    void* past = in<void*>(doc, 0x2c0);
    uint64_t m = 1469598103934665603ull;
    mix(&m, uintptr_t(doc)); mix(&m, cur ? id_of(cur) : 0);
    if (past) { mix(&m, in<uint32_t>(past, 0x60)); mix(&m, in<uint32_t>(past, 0x70)); }
    std::vector<char> cel(t.n.size(), 0);
    for (int k : t.tracks) each_cel(t, k, [&](int i) { cel[size_t(i)] = 1; });
    for (size_t i = 0; i < t.n.size(); ++i) { void* l = t.n[i].layer; mix(&m, uint64_t(id_of(l)) << 8 | uint64_t(depth(l))); set_print(l, !cel[i], &m); }
    out->mark = m ? m : 1;
    if (out->mark == known) { out->same = true; return; }
    const RECT r = in<RECT>(doc, 0x20);
    out->w = r.right - r.left; out->h = r.bottom - r.top;
    const int now = cur ? find(t, id_of(cur)) : -1;
    if (cur) { out->chosen = id_of(cur); out->name = name_of(cur); out->layer = kind(cur) == PIXELS; }
    for (int k : t.tracks) {
        film::Track track;
        track.id = id_of(t.n[size_t(k)].layer);
        track.name = name_of(t.n[size_t(k)].layer);
        if (now >= 0 && inside(t, now, k)) out->track = int(out->tracks.size());
        each_cel(t, k, [&](int i) {
            void* l = t.n[size_t(i)].layer;
            film::Cel c;
            c.id = id_of(l);
            c.folder = kind(l) == FOLDER;
            c.hold = film::hold_of(name_of(l), &c.name);
            c.print = print(t, i, t.n[size_t(i)].end, false);
            if (now >= 0 && inside(t, now, i)) out->cel = int(track.cels.size());
            track.cels.push_back(std::move(c));
        });
        std::reverse(track.cels.begin(), track.cels.end());
        if (out->track == int(out->tracks.size()) && out->cel >= 0) out->cel = int(track.cels.size()) - 1 - out->cel;
        out->tracks.push_back(std::move(track));
    }
    uint64_t rest = 1469598103934665603ull;
    mix(&rest, uint64_t(uint32_t(out->w)) << 32 | uint32_t(out->h));
    for (int i = 0; i < int(t.n.size());) {
        const bool track = std::count(t.tracks.begin(), t.tracks.end(), i) != 0;
        mix(&rest, print(t, i, i + 1, true));
        i = track ? t.n[size_t(i)].end : i + 1;
    }
    out->rest = rest;
}

bool show(const std::vector<uint32_t>& ids, bool all) {
    if (!can()) return false;
    void* doc = doc_now();
    const Tree t = tree(doc);
    std::vector<std::pair<void*, uint8_t>> change;
    for (int k : t.tracks) each_cel(t, k, [&](int i) {
        void* l = t.n[size_t(i)].layer;
        const uint8_t want = all || std::count(ids.begin(), ids.end(), id_of(l)) ? 1 : 0;
        if ((eye(l) != 0) != (want != 0)) change.push_back({l, want});
    });
    if (change.empty()) return true;
    set_eyes(change);
    return true;
}
namespace {
std::vector<uint32_t> set_eye(const std::vector<uint32_t>& ids, uint8_t to) {
    std::vector<uint32_t> done;
    if (!can()) return done;
    const Tree t = tree(doc_now());
    std::vector<std::pair<void*, uint8_t>> change;
    for (uint32_t id : ids) { const int i = find(t, id); if (i >= 0 && (eye(t.n[size_t(i)].layer) != 0) != (to != 0)) { change.push_back({t.n[size_t(i)].layer, to}); done.push_back(id); } }
    if (!change.empty()) set_eyes(change);
    return done;
}
}  // namespace
std::vector<uint32_t> hide(const std::vector<uint32_t>& ids) { return set_eye(ids, 0); }
void unhide(const std::vector<uint32_t>& ids) { set_eye(ids, 1); }
bool go(uint32_t id, const std::wstring& hint) {
    if (!can()) return false;
    const Tree t = tree(doc_now());
    const int i = find(t, id);
    if (i < 0) return false;
    int to = i;
    if (kind(t.n[size_t(i)].layer) == FOLDER) for (int k = t.n[size_t(i)].end - 1; k > i; --k) if (kind(t.n[size_t(k)].layer) == PIXELS && (to == i || name_of(t.n[size_t(k)].layer) == hint || name_of(t.n[size_t(to)].layer) != hint)) to = k;
    int arg[2] = {int(id_of(t.n[size_t(to)].layer)), 0};
    call<int(void (*)(void*), void*, void*)>(sai::host->act.quiet_run)(call<void(void*)>(sai::host->act.go_to), doc_now(), arg);
    return true;
}

std::vector<uint32_t> named(const std::wstring& part) {
    std::vector<uint32_t> o;
    if (!can()) return o;
    const Tree t = tree(doc_now());
    for (int i = 0; i < int(t.n.size()); ++i) if (name_of(t.n[size_t(i)].layer).find(part) != std::wstring::npos) { o.push_back(id_of(t.n[size_t(i)].layer)); i = t.n[size_t(i)].end - 1; }
    return o;
}
bool read(std::function<bool()> f, DWORD limit) {
    const ULONGLONG begun = GetTickCount64();
    for (;;) {
        auto done = std::make_shared<int>(0);
        const ULONGLONG gone = GetTickCount64() - begun;
        if (gone >= limit || !bridge::run([=] { if (merged::calm()) *done = f() ? 1 : 2; }, DWORD(limit - gone))) return false;
        if (*done) return *done == 1;
        Sleep(4);
    }
}
bool picture(const std::vector<uint32_t>& ids, int longest, win::Picture* out) {
    if (!can() || !merged::calm()) return false;
    void* doc = doc_now();
    const Tree t = tree(doc);
    const merged::Size s = size_for(doc, longest);
    out->w = s.w; out->h = s.h;
    Eyes e(doc, t);
    only_cels(t, ids);
    e.set();
    draw(doc, s, &out->px, nullptr);
    return true;
}
bool alone(uint32_t id, int longest, win::Picture* out) {
    if (!can() || !merged::calm()) return false;
    void* doc = doc_now();
    const Tree t = tree(doc);
    const int me = find(t, id);
    if (me < 0) return false;
    const merged::Size s = size_for(doc, longest);
    out->w = s.w; out->h = s.h;
    Eyes e(doc, t);
    for (int i = 0; i < int(t.n.size()); ++i) if (!inside(t, i, me)) eye(t.n[size_t(i)].layer) = leads_to(t, i, me) ? 1 : 0;
    eye(t.n[size_t(me)].layer) = 1;
    e.set();
    draw(doc, s, &out->px, nullptr);
    return true;
}
bool drawn(win::Picture* out) {
    lift();
    if (!can()) return false;
    void* doc = doc_now();
    void* layer = in<void*>(doc, 0x230);
    if (!layer || !alone(id_of(layer), 1 << 14, out)) return false;
    void* pick = in<uint8_t>(doc, 0x294) ? in<void*>(doc, 0x2e0) : nullptr;
    void* mask = pick ? in<void*>(pick, 0xf0) : nullptr;
    if (!mask) return true;
    const RECT all = in<RECT>(doc, 0x20), m{in<int>(mask, 0x20), in<int>(mask, 0x24), in<int>(mask, 0x28), in<int>(mask, 0x2c)};
    const double kx = double(all.right - all.left) / out->w, ky = double(all.bottom - all.top) / out->h;
    auto** state = in<const uint8_t**>(mask, 0);
    auto** cell = in<const uint64_t**>(mask, 8);
    for (int y = 0; y < out->h; ++y) for (int x = 0; x < out->w; ++x) {
        uint32_t& c = out->px[size_t(y) * size_t(out->w) + size_t(x)];
        if (!c) continue;
        const int px = all.left + int((x + 0.5) * kx), py = all.top + int((y + 0.5) * ky), tx = px >> 5, ty = py >> 5;
        uint32_t k = 0;
        if (tx >= m.left && ty >= m.top && tx < m.right && ty < m.bottom) { const uint8_t s = state[ty][tx]; k = s & 1 ? reinterpret_cast<const uint16_t*>(cell[ty][tx])[(py & 31) * 32 + (px & 31)] : s & 2 ? uint16_t(cell[ty][tx]) : 0; }
        const uint32_t a = ((c >> 24) * std::min<uint32_t>(k, 0x4000) + 0x2000) >> 14;
        c = a ? a << 24 | (c & 0xffffff) : 0;
    }
    return true;
}
bool parts(uint32_t id, const std::vector<uint32_t>& ids, int longest, Parts* out) {
    if (!can() || !merged::calm()) return false;
    void* doc = doc_now();
    const Tree t = tree(doc);
    const int me = find(t, id);
    if (me < 0) return false;
    const merged::Size s = size_for(doc, longest);
    out->w = s.w; out->h = s.h;
    Eyes e(doc, t);
    only_cels(t, ids);
    std::vector<uint8_t> now;
    for (const Node& n : t.n) now.push_back(eye(n.layer));
    for (int step = 0; step < 3; ++step) {
        for (int i = 0; i < int(t.n.size()); ++i) {
            const bool mine = inside(t, i, me), way = leads_to(t, i, me);
            eye(t.n[size_t(i)].layer) = way ? 1 : step == 1 ? mine : mine || (i < me) == (step == 0) ? 0 : now[size_t(i)];
        }
        e.set();
        if (step == 1) draw(doc, s, nullptr, &out->own); else draw(doc, s, step ? &out->above : &out->below, nullptr);
    }
    return true;
}

namespace {
struct NewLayer { int a = 0, kind = PIXELS; uint8_t b = 0, c = 1, d[2] = {}; RECT area{}; int e = 0; void *f = nullptr, *g = nullptr; };
static_assert(sizeof(NewLayer) == 0x30, "layout");
void* list_of(void* doc) { return in<void*>(doc, 0x2c8); }
void* add_beside(void* doc, void* beside, int what, bool wraps, const std::wstring& name) {
    NewLayer n;
    n.kind = what; n.b = wraps;
    if (what == PIXELS) n.area = in<RECT>(doc, 0x20); else n.c = 0;
    void* l = call<void*(void*, void*, NewLayer*)>(at().add_beside)(doc, beside, &n);
    if (l) edits::name_layer(doc, l, name.c_str());
    return l;
}
void put_into(void* doc, void* layer, void* folder) {
    call<int(void*, void*, int)>(at().gather)(list_of(doc), layer, 0);
    call<void(void*, void*, int)>(at().move)(doc, folder, 2);
}
void* wrap(void* doc, void* layer, bool all, const std::wstring& own = L"") {
    std::wstring name = film::as_track(own);
    const Tree t = tree(doc);
    if (!t.tracks.empty()) name += L" " + std::to_wstring(t.tracks.size() + 1);
    if (all) call<int(void*, void*, int)>(at().gather_all)(list_of(doc), doc, 0x1ff8); else call<int(void*, void*, int)>(at().gather)(list_of(doc), layer, 0);
    void* folder = add_beside(doc, layer, FOLDER, true, name);
    if (!folder) return nullptr;
    if (all) call<int(void*, void*, int)>(at().gather_all)(list_of(doc), doc, 0x1ff8); else call<int(void*, void*, int)>(at().gather)(list_of(doc), layer, 0);
    call<void(void*, void*, int)>(at().move)(doc, folder, 2);
    return folder;
}
void make_current(void* doc, void* l) { call<void(void*, void*)>(sai::host->edits.make_current)(doc, l); }
std::vector<std::wstring> names(const Tree& t, int track) {
    std::vector<std::wstring> n;
    each_cel(t, track, [&](int i) { std::wstring p; film::hold_of(name_of(t.n[size_t(i)].layer), &p); n.push_back(p); });
    return n;
}
int track_of(const Tree& t, int i) { for (int k : t.tracks) if (i > k && inside(t, i, k)) return k; return -1; }
}  // namespace

bool start() {
    if (!can()) return false;
    void* doc = doc_now();
    void* cur = in<void*>(doc, 0x230);
    const Tree t = tree(doc);
    if (!cur) return false;
    const int me = find(t, id_of(cur));
    for (int k : t.tracks) if (inside(t, me, k)) return false;
    if (kind(cur) == FOLDER && !in<uint8_t>(doc, 0x292)) return rename(id_of(cur), film::as_track(name_of(cur)));
    return edits::work(L"新建动画", [&](void* d) { wrap(d, cur, in<uint8_t>(d, 0x292) != 0); });
}
bool add(uint32_t beside) {
    if (!can()) return false;
    const Tree t = tree(doc_now());
    const int me = find(t, beside), k = me < 0 ? -1 : track_of(t, me);
    if (k < 0) return false;
    const std::wstring name = film::next_name(names(t, k));
    void* const old = t.n[size_t(me)].layer;
    return edits::work(L"新建一帧", [&](void* d) {
        if (kind(old) != FOLDER) { if (void* l = add_beside(d, old, PIXELS, false, name)) make_current(d, l); return; }
        void* folder = add_beside(d, old, FOLDER, false, name);
        if (!folder) return;
        void* last = folder;
        for (int i = t.n[size_t(me)].end - 1; i > me; --i) {
            void* from = t.n[size_t(i)].layer;
            if (kind(from) != PIXELS || t.n[size_t(i)].up != me) continue;
            void* l = add_beside(d, folder, PIXELS, false, name_of(from));
            if (!l) break;
            in<uint16_t>(l, 0x40) = in<uint16_t>(from, 0x40);
            in<uint32_t>(l, 0x218) = in<uint32_t>(from, 0x218);
            put_into(d, l, folder);
            last = l;
        }
        make_current(d, last);
    });
}
bool send(uint32_t id, int command) {
    if (!can()) return false;
    int arg[2] = {int(id), 0};
    call<int(void (*)(void*), void*, void*)>(sai::host->act.quiet_run)(call<void(void*)>(sai::host->act.go_to), doc_now(), arg);
    call<int64_t(int, void*)>(sai::host->act.dispatch)(command, nullptr);
    return true;
}
bool copy(uint32_t id) { return send(id, 0x20109); }
bool remove(uint32_t id) { return send(id, 0x2010a); }
bool move(uint32_t id, uint32_t beside, bool above) {
    if (!can() || id == beside) return false;
    const Tree t = tree(doc_now());
    const int a = find(t, id), b = find(t, beside);
    if (a < 0 || b < 0 || t.n[size_t(a)].up != t.n[size_t(b)].up) return false;
    void *const what = t.n[size_t(a)].layer, *const where = t.n[size_t(b)].layer;
    return edits::work(L"移动一帧", [&](void* d) {
        call<int(void*, void*, int)>(at().gather)(list_of(d), what, 0);
        call<void(void*, void*, int)>(at().move)(d, where, above ? 0 : 1);
    });
}
bool rename(uint32_t id, const std::wstring& name) {
    if (!can()) return false;
    struct Rename { int id, a = 0, what = 1; char none[0x5e] = {}; wchar_t name[256] = {}; } r;
    static_assert(offsetof(Rename, name) == 0x6a, "layout");
    r.id = int(id);
    wcsncpy(r.name, name.c_str(), 255);
    call<int(void (*)(void*), void*, void*)>(sai::host->edits.run)(call<void(void*)>(sai::host->live.rename), doc_now(), &r);
    return true;
}
bool holds(const std::vector<uint32_t>& ids, int hold) {
    if (!can()) return false;
    const Tree t = tree(doc_now());
    std::vector<std::pair<void*, std::wstring>> all;
    for (uint32_t id : ids) {
        const int i = find(t, id);
        if (i < 0) return false;
        std::wstring plain;
        const std::wstring was = name_of(t.n[size_t(i)].layer);
        film::hold_of(was, &plain);
        const std::wstring to = film::with_hold(plain, hold);
        if (to != was) all.push_back({t.n[size_t(i)].layer, to});
    }
    return all.empty() || edits::work(L"每张停几格", [&](void* d) { for (const auto& o : all) edits::name_layer(d, o.first, o.second.c_str()); });
}
bool reverse(const std::vector<uint32_t>& ids) {
    if (!can() || ids.size() < 2) return false;
    const Tree t = tree(doc_now());
    std::vector<void*> all;
    for (uint32_t id : ids) { const int i = find(t, id); if (i < 0) return false; all.push_back(t.n[size_t(i)].layer); }
    return edits::work(L"整段倒过来", [&](void* d) {
        for (size_t i = 1; i < all.size(); ++i) {
            call<int(void*, void*, int)>(at().gather)(list_of(d), all[i], 0);
            call<void(void*, void*, int)>(at().move)(d, all[i - 1], 1);
        }
    });
}
bool animate(uint32_t id, const film::Move& m, int count) {
    const std::vector<film::Still> cut = film::stills(m, count);
    if (cut.size() < 2 || cut.size() > 60) return false;
    Parts p;
    {
        void* doc = doc_now();
        if (!can()) return false;
        const Tree t = tree(doc);
        const int me = find(t, id);
        if (me < 0 || kind(t.n[size_t(me)].layer) != PIXELS) return false;
        void* image = in<void*>(t.n[size_t(me)].layer, 0xf0);
        if (!image) return false;
        const RECT r = in<RECT>(doc, 0x20);
        p.w = r.right - r.left; p.h = r.bottom - r.top;
        p.own.assign(size_t(p.w) * size_t(p.h) * 4, 0);
        void* l = t.n[size_t(me)].layer;
        if (in<uint8_t>(l, 0x208) != 0) return false;
        for (int ty = std::max(0, in<int>(image, 0x24)); ty < std::min(in<int>(image, 0x2c), (p.h + 31) / 32); ++ty) for (int tx = std::max(0, in<int>(image, 0x20)); tx < std::min(in<int>(image, 0x28), (p.w + 31) / 32); ++tx) {
            const int s = in<const uint8_t**>(image, 0)[ty][tx], w = std::min(32, p.w - tx * 32), h = std::min(32, p.h - ty * 32);
            const uint64_t c = in<const uint64_t**>(image, 8)[ty][tx];
            if (!(s & 1) && !(s & 2 && c)) continue;
            for (int y = 0; y < h; ++y) {
                uint16_t* to = &p.own[(size_t(ty * 32 + y) * size_t(p.w) + size_t(tx) * 32) * 4];
                if (s & 1) memcpy(to, reinterpret_cast<const uint16_t*>(c) + y * 128, size_t(w) * 8);
                else for (int x = 0; x < w; ++x) memcpy(to + x * 4, &c, 8);
            }
        }
    }
    const film::Box box = film::bounds(p.own.data(), p.w, p.h);
    if (box.empty()) return false;
    const Tree t = tree(doc_now());
    const int me = find(t, id), k = track_of(t, me);
    if (k >= 0 && t.n[size_t(me)].up != k) return false;
    void* const old = t.n[size_t(me)].layer;
    std::wstring plain;
    const int hold = film::hold_of(name_of(old), &plain);
    std::vector<uint16_t> px(p.own.size());
    return edits::work(L"动一动", [&](void* d) {
        if (k < 0 && !wrap(d, old, false)) return;
        void* last = old;
        const bool before = m.way == film::SLIDE && m.enter;
        const size_t home = before ? cut.size() - 1 : 0;
        if (cut[home].hold > 1) edits::name_layer(d, old, film::with_hold(plain, hold * cut[home].hold).c_str());
        for (size_t i = 0; i < cut.size(); ++i) {
            if (i == home) continue;
            film::warp(p.own.data(), p.w, p.h, box, m, cut[i].t, px.data());
            void* l = add_beside(d, last, PIXELS, false, film::with_hold(std::to_wstring(i + 1), hold * cut[i].hold));
            if (!l) return;
            in<uint16_t>(l, 0x40) = in<uint16_t>(old, 0x40);
            in<uint32_t>(l, 0x218) = in<uint32_t>(old, 0x218);
            edits::write_pixels(d, l, px.data(), p.w, p.h);
            if (!before) { last = l; continue; }
            call<int(void*, void*, int)>(at().gather)(list_of(d), old, 0);
            call<void(void*, void*, int)>(at().move)(d, l, 0);
        }
        make_current(d, old);
    });
}
bool spread(const wchar_t* step, const std::wstring& name, int count, const std::function<bool(int, std::vector<uint16_t>*)>& make) {
    if (!can() || count < 1) return false;
    void* doc = doc_now();
    void* cur = in<void*>(doc, 0x230);
    if (!cur) return false;
    const Tree t = tree(doc);
    int me = find(t, id_of(cur));
    while (me >= 0 && t.n[size_t(me)].up >= 0) me = t.n[size_t(me)].up;
    if (me < 0) return false;
    void* const beside = t.n[size_t(me)].layer;
    const RECT r = in<RECT>(doc, 0x20);
    const int w = r.right - r.left, h = r.bottom - r.top;
    int made = 0;
    return edits::work(step, [&](void* d) {
        std::vector<uint16_t> px;
        void *last = beside, *first = nullptr;
        for (int i = 0; i < count; ++i) {
            if (!make(i, &px) || px.size() != size_t(w) * size_t(h) * 4) return;
            void* l = add_beside(d, last, PIXELS, false, std::to_wstring(i + 1));
            if (!l) return;
            if (!first && kind(beside) == FOLDER) {
                call<int(void*, void*, int)>(at().gather)(list_of(d), l, 0);
                call<void(void*, void*, int)>(at().move)(d, beside, 0);
            }
            edits::write_pixels(d, l, px.data(), w, h);
            if (!first) { first = l; if (!wrap(d, l, false, name)) return; }
            last = l;
            ++made;
        }
        make_current(d, first);
    }) && made == count;
}
namespace {
struct Veil { void* doc = nullptr; uint32_t with = 0; std::vector<uint32_t> ids; } veiled;
}
void veil(const std::vector<uint32_t>& ids) {
    veiled = {};
    if (ids.empty() || !can()) return;
    void* doc = doc_now();
    void* cur = in<void*>(doc, 0x230);
    if (cur) veiled = {doc, id_of(cur), hide(ids)};
}
void lift() {
    if (veiled.ids.empty() || !can() || doc_now() != veiled.doc || find(tree(veiled.doc), veiled.with) >= 0) return;
    const auto ids = std::move(veiled.ids);
    veiled = {};
    unhide(ids);
}
}  // namespace cels
