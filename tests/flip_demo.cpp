#include "../src/main.cpp"
#include <functional>
#include <math.h>
#include "tables.inc"

namespace filter_host {
bool ready() { return true; }
Result open(int) { return OPENED; }
Result open_live(int, const int*) { return OPENED; }
void stop() {}
}
namespace bridge {
HWND find_main_window() { return nullptr; }
bool open(HWND) { return false; }
void post(std::function<void()> f) { f(); }
bool run(std::function<void()> f, DWORD) { f(); return true; }
void close() {}
}

namespace {
namespace GP = Gdiplus;
constexpr wchar_t DESK[] = L"Sai2PluginFlipDemo";
int W = 960, H = 640;
bool bare = false;
std::wstring art;
int failed, checks;
void check(bool ok, const char* what) { ++checks; if (!ok) { ++failed; printf("failed: %s\n", what); } }

struct Page { film::Cel cel; float jump, blink; bool on; int look; };
std::vector<film::Track> tracks;
std::vector<Page> pages;
uint32_t next_id = 1, chosen;
uint64_t version = 1;
int wraps, moves;

Page* page(uint32_t id) { for (Page& p : pages) if (p.cel.id == id) return &p; return nullptr; }
uint32_t fresh(int track, size_t at, float jump, int look, const std::wstring& name, int hold) {
    Page p{{next_id++, name, hold, false, 0}, jump, 0, true, look};
    p.cel.print = p.cel.id * 7919ull;
    pages.push_back(p);
    auto& c = tracks[size_t(track)].cels;
    c.insert(c.begin() + std::ptrdiff_t(at), p.cel);
    ++version;
    return p.cel.id;
}
void body(GP::Graphics& g, const Page& p) {
    const float y = 450 - p.jump * 170, s = p.jump < 0.05f ? 0.82f : 1.0f + 0.1f * p.jump, w = 190 / s, h = 200 * s;
    GP::SolidBrush pink(GP::Color(255, 243, 166, 178)), dark(GP::Color(255, 92, 52, 70)), cheek(GP::Color(130, 232, 90, 110)), leaf(GP::Color(255, 120, 178, 116));
    GP::Pen line(GP::Color(255, 92, 52, 70), 6);
    if (p.look == 0) {
        GP::GraphicsPath f;
        f.AddBezier(480.0f, y - h, 480 + w * 0.7f, y - h, 480 + w * 0.8f, y, 480.0f, y);
        f.AddBezier(480.0f, y, 480 - w * 0.8f, y, 480 - w * 0.7f, y - h, 480.0f, y - h);
        g.FillPath(&pink, &f); g.DrawPath(&line, &f);
        g.FillEllipse(&leaf, 484.0f, y - h - 42, 60.0f, 30.0f); g.DrawEllipse(&line, 484.0f, y - h - 42, 60.0f, 30.0f);
        g.FillEllipse(&cheek, 405.0f, y - h * 0.42f, 34.0f, 20.0f); g.FillEllipse(&cheek, 521.0f, y - h * 0.42f, 34.0f, 20.0f);
        g.DrawArc(&line, 466.0f, y - h * 0.46f, 28.0f, 22.0f, 10.0f, 160.0f);
        for (float x : {436.0f, 512.0f}) g.FillEllipse(&dark, x, y - h * 0.62f, 14.0f, 20.0f);
    } else {
        GP::SolidBrush star(GP::Color(255, 250, 206, 96));
        for (int i = 0; i < 5; ++i) { const float a = p.jump * 1.2f + float(i) * 1.26f, r = 16 + 8 * sinf(a * 3); g.FillEllipse(&star, 480 + 330 * cosf(a) - r, 280 + 190 * sinf(a) - r, r * 2, r * 2); }
    }
}
void paint(GP::Graphics& g, const std::wstring& name) {
    GP::Bitmap b((art + L"\\" + name + L".png").c_str());
    g.SetInterpolationMode(GP::InterpolationModeNearestNeighbor);
    g.SetPixelOffsetMode(GP::PixelOffsetModeHalf);
    g.DrawImage(&b, GP::Rect(0, 0, W, H), 0, 0, INT(b.GetWidth()), INT(b.GetHeight()), GP::UnitPixel);
}
win::Picture draw(const std::vector<uint32_t>& ids, bool ground) {
    win::Picture o;
    o.w = W; o.h = H; o.px.assign(size_t(W) * H, 0);
    GP::Bitmap b(W, H, W * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(o.px.data()));
    GP::Graphics g(&b);
    g.SetSmoothingMode(GP::SmoothingModeAntiAlias);
    if (ground && !art.empty()) paint(g, L"back");
    else if (ground) { GP::SolidBrush sky(GP::Color(255, 220, 236, 244)), grass(GP::Color(255, 178, 212, 160)); g.FillRectangle(&sky, 0, 0, W, 430); g.FillRectangle(&grass, 0, 430, W, 210); }
    for (const film::Track& t : tracks) for (const film::Cel& c : t.cels) if (std::count(ids.begin(), ids.end(), c.id)) { if (art.empty()) body(g, *page(c.id)); else { wchar_t n[40]; swprintf(n, 40, L"%ls_%02d", t.name.substr(0, t.name.find(L' ')) == L"池塘" ? L"pond" : t.name[0] == L'小' ? L"cat" : L"fly", _wtoi(c.name.c_str())); paint(g, n); } }
    return o;
}
void shrink(win::Picture* p, int longest) {
    int k = 1;
    while (std::max(p->w, p->h) / (k * 2) >= longest) k *= 2;
    win::Picture o;
    o.w = p->w / k; o.h = p->h / k;
    for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) {
        uint32_t a = 0, c[3] = {};
        for (int i = 0; i < k * k; ++i) { const uint32_t v = p->px[size_t(y * k + i / k) * size_t(p->w) + size_t(x * k + i % k)]; a += v >> 24; for (int s = 0; s < 3; ++s) c[s] += (v >> (8 * s) & 255) * (v >> 24); }
        uint32_t v = a / uint32_t(k * k) << 24;
        if (a) for (int s = 0; s < 3; ++s) v |= c[s] / a << (8 * s);
        o.px.push_back(v);
    }
    *p = std::move(o);
}
bool place(uint32_t id, int* track, int* cel) { for (*track = 0; *track < int(tracks.size()); ++*track) for (*cel = 0; *cel < int(tracks[size_t(*track)].cels.size()); ++*cel) if (tracks[size_t(*track)].cels[size_t(*cel)].id == id) return true; return false; }
}  // namespace

namespace cels {
void look(uint64_t known, Sheet* o) {
    o->open = true; o->mark = version * 1000 + chosen; o->same = known == o->mark;
    if (o->same) return;
    o->w = W; o->h = H; o->rest = 5; o->chosen = chosen; o->layer = true; o->tracks = tracks;
    int t, c;
    if (place(chosen, &t, &c)) { o->track = t; o->cel = c; o->name = tracks[size_t(t)].cels[size_t(c)].name; }
}
bool show(const std::vector<uint32_t>& ids, bool all) { for (Page& p : pages) p.on = all || std::count(ids.begin(), ids.end(), p.cel.id); return true; }
bool go(uint32_t id, const std::wstring&) { chosen = id; return true; }
bool picture(const std::vector<uint32_t>& ids, int longest, win::Picture* o) { *o = draw(ids, !bare); shrink(o, longest); return true; }
bool read(std::function<bool()> f, DWORD) { return f(); }
bool drawn(win::Picture*) { return false; }
bool alone(uint32_t id, int longest, win::Picture* o) { *o = draw({id}, false); shrink(o, longest); return true; }
bool parts(uint32_t id, const std::vector<uint32_t>&, int longest, Parts* o) {
    win::Picture under = draw({}, true), own = draw({id}, false);
    shrink(&under, longest); shrink(&own, longest);
    o->w = under.w; o->h = under.h; o->below = under.px; o->above.assign(under.px.size(), 0); o->own.resize(under.px.size() * 4);
    for (size_t i = 0; i < own.px.size(); ++i) { const uint32_t v = own.px[i], a = (v >> 24) * 16384 / 255; o->own[i * 4 + 3] = uint16_t(a); for (int k = 0; k < 3; ++k) o->own[i * 4 + size_t(k)] = uint16_t((v >> (8 * k) & 255) * a / 255); }
    return true;
}
bool start() { ++wraps; tracks.push_back({next_id++, L"动画", {}}); chosen = fresh(int(tracks.size()) - 1, 0, 0, 0, L"图层", 1); return true; }
bool add(uint32_t id) { int t, c; if (!place(id, &t, &c)) return false; std::vector<std::wstring> n; for (const auto& i : tracks[size_t(t)].cels) n.push_back(i.name); chosen = fresh(t, size_t(c) + 1, 0.5f, 0, film::next_name(n), 1); return true; }
bool copy(uint32_t id) { int t, c; if (!place(id, &t, &c)) return false; const Page p = *page(id); chosen = fresh(t, size_t(c) + 1, p.jump, p.look, p.cel.name, p.cel.hold); return true; }
bool remove(uint32_t id) { int t, c; if (!place(id, &t, &c)) return false; auto& v = tracks[size_t(t)].cels; v.erase(v.begin() + c); chosen = v.empty() ? 0 : v[size_t(std::min(c, int(v.size()) - 1))].id; ++version; return true; }
bool move(uint32_t id, uint32_t beside, bool above) {
    int t, c, t2, d;
    if (!place(id, &t, &c)) return false;
    auto& v = tracks[size_t(t)].cels;
    const film::Cel cel = v[size_t(c)];
    v.erase(v.begin() + c);
    place(beside, &t2, &d);
    v.insert(v.begin() + d + (above ? 1 : 0), cel);
    ++version; ++moves;
    return true;
}
bool rename(uint32_t id, const std::wstring& name) { int t, c; if (!place(id, &t, &c)) return false; film::Cel& e = tracks[size_t(t)].cels[size_t(c)]; e.hold = film::hold_of(name, &e.name); ++version; return true; }
bool spread(const wchar_t*, const std::wstring&, int, const std::function<bool(int, std::vector<uint16_t>*)>&) { return true; }
std::vector<uint32_t> named(const std::wstring&) { return {}; }
std::vector<uint32_t> hide(const std::vector<uint32_t>&) { return {}; }
void unhide(const std::vector<uint32_t>&) {}
void veil(const std::vector<uint32_t>&) {}
void lift() {}
film::Move last;
bool holds(const std::vector<uint32_t>& ids, int hold) { for (uint32_t id : ids) { int t, c; if (!place(id, &t, &c)) return false; tracks[size_t(t)].cels[size_t(c)].hold = hold; } ++version; return true; }
bool reverse(const std::vector<uint32_t>& ids) { int t, c; if (!place(ids[0], &t, &c)) return false; std::reverse(tracks[size_t(t)].cels.begin(), tracks[size_t(t)].cels.end()); ++version; return true; }
bool animate(uint32_t id, const film::Move& m, int count) { last = m; count = int(film::stills(m, count).size()); int t, c; if (!place(id, &t, &c)) return false; for (int i = 1; i < count; ++i) fresh(t, size_t(c + i), sinf(float(i) / float(count) * 3.14f), 0, std::to_wstring(i + 1), 1); return true; }
}  // namespace cels

namespace {
std::wstring folder;
bool dark;
HWND window() { return FindWindowExW(nullptr, nullptr, L"Sai2PluginFlip", nullptr); }
void pump(DWORD ms) {
    const DWORD end = GetTickCount() + ms;
    MSG m;
    while (GetTickCount() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(3); }
}
void shot(const wchar_t* name) {
    RECT r;
    GetWindowRect(window(), &r);
    tools::Buffer b;
    b.size(r.right - r.left, r.bottom - r.top);
    PrintWindow(window(), b.dc, 0);
    GdiFlush();
    win::save_png(folder + L"\\" + (dark ? L"d_" : L"l_") + name + L".png", b.px, b.w, b.h, false);
}
void hit(const wchar_t* name) { const bool ok = extras::flipbook().click(name); check(ok, "button there"); if (!ok) wprintf(L"  %ls\n", name); pump(120); }
void key(WPARAM k) { SendMessageW(window(), WM_KEYDOWN, k, 0); pump(120); }
void drag(int x0, int y0, int x1, int y1) {
    const int d = int(tools::window_dpi(window()));
    const auto at = [&](int x, int y) { return MAKELPARAM(MulDiv(x, d, 96), MulDiv(y, d, 96)); };
    SendMessageW(window(), WM_MOUSEMOVE, 0, at(x0, y0));
    SendMessageW(window(), WM_LBUTTONDOWN, MK_LBUTTON, at(x0, y0));
    SendMessageW(window(), WM_MOUSEMOVE, MK_LBUTTON, at((x0 + x1) / 2, (y0 + y1) / 2));
    SendMessageW(window(), WM_MOUSEMOVE, MK_LBUTTON, at(x1, y1));
    pump(30);
    if (x0 != x1) shot(L"拖动");
    SendMessageW(window(), WM_LBUTTONUP, 0, at(x1, y1));
    pump(120);
}
std::vector<int> holds() { std::vector<int> v; for (const auto& c : tracks[0].cels) v.push_back(c.hold); return v; }
}  // namespace

int WINAPI wWinMain(HINSTANCE i, HINSTANCE, LPWSTR line, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    folder = line;
    if (folder.rfind(L"go ", 0)) {
        const std::wstring own = DESK + std::to_wstring(GetCurrentProcessId());
        HDESK desk = CreateDesktopW(own.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        wchar_t me[1024];
        GetModuleFileNameW(nullptr, me, 1024);
        std::wstring call = L"\"" + std::wstring(me) + L"\" go " + folder, name = own;
        STARTUPINFOW s{};
        s.cb = sizeof s; s.lpDesktop = &name[0]; s.dwFlags = STARTF_USESTDHANDLES; s.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE); s.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        PROCESS_INFORMATION p{};
        if (!desk || !CreateProcessW(nullptr, &call[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &p)) return 3;
        DWORD code = 4;
        if (WaitForSingleObject(p.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(p.hProcess, &code); else { TerminateProcess(p.hProcess, 5); code = 5; }
        return int(code);
    }
    dark = folder[3] == L'd';
    if (folder[3] == L'c') { art = folder.substr(4); W = 768; H = 480; }
    folder = folder.substr(4);
    g_module = i;
    main_window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 1400, 900, nullptr, nullptr, i, nullptr);
    tools::Host t;
    t.owner = main_window;
    t.color = [] { return 0x4a78c8u; };
    t.second = [] { return 0xf7d117u; };
    t.set_color = [](uint32_t) {};
    t.look = [](int role) { theme::Theme plain; return theme::color_of(plain, role, dark ? DARK_TABLE : LIGHT_TABLE); };
    t.canvas = [] { return HWND(nullptr); };
    tools::init(i, t, &tool_settings);
    win::Window& w = extras::flipbook();
    w.show();
    pump(1500);
    if (!art.empty()) {
        tracks = {{next_id++, L"池塘 动画", {}}, {next_id++, L"小猫 动画", {}}, {next_id++, L"蝴蝶 动画", {}}};
        for (int k = 0; k < 48; ++k) for (int n = 0; n < 3; ++n) fresh(n, size_t(k), 0, 0, std::to_wstring(k + 1), 1);
        chosen = tracks[1].cels[15].id; ++version;
        pump(6000);
        shot(L"小猫窗口");
        check(extras::flip_write(L"GIF", folder + L"\\kitten.gif", 0, false, 0).rfind(L"存好了", 0) == 0, "written");
        w.close();
        printf("%d checks, %d failed\n", checks, failed);
        fflush(stdout);
        return failed ? 1 : 0;
    }
    shot(L"空");
    hit(L"新建动画");
    check(wraps == 1 && tracks.size() == 1, "wrapped");
    tracks[0].cels.clear();
    const float jumps[] = {0, 0.45f, 0.85f, 1, 0.8f, 0.4f};
    for (int k = 0; k < 6; ++k) chosen = fresh(0, size_t(k), jumps[k], 0, std::to_wstring(k + 1), k == 3 ? 2 : 1);
    chosen = tracks[0].cels[2].id; ++version;
    pump(500);
    shot(L"时间轴");
    tracks.push_back({next_id++, L"星星 动画", {}});
    for (int k = 0; k < 4; ++k) fresh(1, size_t(k), float(k), 1, std::to_wstring(k + 1), 2);
    pump(700);
    shot(L"说明");
    tracks.pop_back(); ++version;
    pump(400);
    key(VK_RIGHT);
    check(chosen == tracks[0].cels[3].id, "right goes on");
    key(VK_LEFT); key(VK_LEFT);
    check(chosen == tracks[0].cels[1].id, "left goes back");
    check(page(tracks[0].cels[1].id)->on && !page(tracks[0].cels[2].id)->on, "only this frame shows");
    for (int k = 0; k < 60; ++k) { SendMessageW(window(), WM_KEYDOWN, k % 2 ? VK_LEFT : VK_RIGHT, 0); pump(17); check(chosen == tracks[0].cels[k % 2 ? 1 : 2].id && page(chosen)->on, "quick steps stay put"); }
    hit(L"只看这帧");
    check(page(tracks[0].cels[2].id)->on, "all show");
    hit(L"只看这帧");
    hit(L"多停一格");
    check(holds() == std::vector<int>({1, 2, 1, 2, 1, 1}), "holds longer");
    hit(L"少停一格");
    check(holds() == std::vector<int>({1, 1, 1, 2, 1, 1}), "holds shorter");
    hit(L"整段"); hit(L"多停一格");
    check(holds() == std::vector<int>({3, 3, 3, 3, 3, 3}) || holds() == std::vector<int>({2, 2, 2, 2, 2, 2}), "all hold the same");
    hit(L"整段");
    {
        const uint32_t a = tracks[0].cels[0].id, z = tracks[0].cels[5].id;
        hit(L"倒放"); shot(L"倒放"); check(tracks[0].cels[0].id == z && tracks[0].cels[5].id == a, "the other way round");
        hit(L"倒放"); check(tracks[0].cels[0].id == a, "and back");
        for (int k = 0; k < 6; ++k) tracks[0].cels[size_t(k)].hold = k == 3 ? 2 : 1;
        ++version; pump(300);
    }
    hit(L"新帧");
    check(tracks[0].cels.size() == 7 && chosen == tracks[0].cels[2].id && tracks[0].cels[2].name == L"7", "a new one after it");
    hit(L"删除");
    check(tracks[0].cels.size() == 6, "taken away");
    hit(L"复制");
    check(tracks[0].cels.size() == 7, "copied");
    hit(L"删除");
    RECT c;
    GetClientRect(window(), &c);
    const int d = int(tools::window_dpi(window())), low = MulDiv(c.bottom, 96, d) - 40 - 30, left = 10 + 86;
    const uint32_t first = tracks[0].cels[0].id;
    drag(left + 20, low, left + 56 * 3 + 5, low);
    check(moves == 1 && tracks[0].cels[2].id == first, "dragged to third");
    drag(left + 20, low, left + 20, low);
    check(moves == 1 && chosen == tracks[0].cels[0].id, "a click only chooses");
    drag(left + 56 - 3, low, left + 56 * 3 - 2, low);
    check(tracks[0].cels[0].hold == 3, "dragged longer");
    cels::rename(tracks[0].cels[0].id, tracks[0].cels[0].name);
    tracks.push_back({next_id++, L"星星 动画", {}});
    for (int k = 0; k < 4; ++k) fresh(1, size_t(k), float(k), 1, std::to_wstring(k + 1), 2);
    pump(600);
    shot(L"两段");
    key(VK_SPACE);
    pump(700);
    shot(L"播放");
    key(VK_SPACE);
    hit(L"循环"); hit(L"来回"); hit(L"一次");
    for (const wchar_t* kind : {L"GIF", L"APNG", L"MP4", L"一张张 PNG", L"拼成一张图"}) {
        const std::wstring end = kind == std::wstring(L"GIF") ? L"x.gif" : kind == std::wstring(L"MP4") ? L"x.mp4" : kind == std::wstring(L"APNG") ? L"x.png" : kind == std::wstring(L"拼成一张图") ? L"sheet.png" : L"";
        const std::wstring said = extras::flip_write(kind, end.empty() ? folder : folder + L"\\" + end, 480, kind == std::wstring(L"MP4"), 0);
        check(said.rfind(L"存好了", 0) == 0, "written");
        pump(60);
    }
    bare = true;
    check(extras::flip_write(L"GIF", folder + L"\\cut.gif", 0, false, 0, 1).find(L"960 × 640") == std::wstring::npos, "cut to what is drawn");
    check(extras::flip_write(L"GIF", folder + L"\\sticker.gif", 240, false, 0, 3).find(L"240 × 240") != std::wstring::npos, "a sticker");
    bare = false;
    check(extras::flip_write(L"GIF", folder + L"\\twice.gif", -2, false, 0).find(std::to_wstring(W * 2) + L" × " + std::to_wstring(H * 2)) != std::wstring::npos, "twice as large");
    shot(L"导出后");
    chosen = tracks[0].cels[0].id; ++version;
    pump(300);
    hit(L"动一动");
    for (const wchar_t* n : {L"飘动", L"摆动", L"呼吸", L"浮动", L"抖动", L"弹跳", L"转圈", L"淡入淡出", L"眨眼", L"移动"}) { hit(n); pump(350); shot(n); }
    {
        const auto grab_ = [&](int x, int y, int a, int b_) { drag(x, y, x + a, y + b_); };
        const POINT mid = extras::flip_spot(5), corner = extras::flip_spot(2);
        grab_(MulDiv(mid.x, 96, d), MulDiv(mid.y, 96, d), 60, -30);
        const POINT mid2 = extras::flip_spot(5), corner2 = extras::flip_spot(2), knob = extras::flip_spot(4);
        check(abs(mid2.x - mid.x - MulDiv(60, d, 96)) < 3 && abs(mid2.y - mid.y + MulDiv(30, d, 96)) < 3 && abs(corner2.x - corner.x - MulDiv(60, d, 96)) < 3, "follows the hand");
        grab_(MulDiv(knob.x, 96, d), MulDiv(knob.y, 96, d), 40, 30);
        const POINT turned = extras::flip_spot(4), end = extras::flip_spot(2);
        check(turned.x > knob.x + 10, "turned");
        grab_(MulDiv(end.x, 96, d), MulDiv(end.y, 96, d), MulDiv(extras::flip_spot(5).x - end.x, 48, d), MulDiv(extras::flip_spot(5).y - end.y, 48, d));
        hit(L"渐隐"); hit(L"回弹"); hit(L"离场"); pump(200); shot(L"移动后");
        hit(L"缓动");
    }
    const size_t before_ = tracks[0].cels.size();
    hit(L"生成");
    check(tracks[0].cels.size() == before_ + 11 && cels::last.way == film::SLIDE && !cels::last.enter && cels::last.fade && fabsf(cels::last.grow - 0.5f) < 0.06f && cels::last.angle > 0.1f, "what was set is made");
    tracks[0].cels.erase(tracks[0].cels.begin() + 1, tracks[0].cels.begin() + 12); ++version; pump(300);
    chosen = tracks[0].cels[0].id; ++version; pump(300);
    hit(L"动一动"); hit(L"眨眼"); hit(L"生成");
    check(tracks[0].cels.size() == before_ + 3, "three more for a blink");
    tracks[0].cels.erase(tracks[0].cels.begin() + 1, tracks[0].cels.begin() + 4); chosen = tracks[0].cels[0].id; ++version; pump(300);
    hit(L"动一动");
    hit(L"呼吸");
    hit(L"生成");
    check(tracks[0].cels.size() == 6 + 11, "eleven more");
    pump(500);
    shot(L"生成后");
    w.close();
    printf("%d checks, %d failed\n", checks, failed);
    fflush(stdout);
    return failed ? 1 : 0;
}
