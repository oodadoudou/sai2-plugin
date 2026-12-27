#include "../src/main.cpp"
#include <functional>
#include <shlobj.h>
#include <chrono>
#include <stdio.h>
#include "tables.inc"
#include "../src/shelf.h"

namespace filter_host {
bool ready() { return true; }
Result open(int) { return OPENED; }
Result open_live(int, const int*) { return OPENED; }
void stop() {}
}
namespace bridge {
bool live = false;
HWND find_main_window() { return nullptr; }
bool open(HWND) { return false; }
void post(std::function<void()>) {}
bool run(std::function<void()> f, DWORD) { if (live) f(); return live; }
void close() {}
}
namespace cels {
win::Picture gold;
std::vector<uint32_t> named(const std::wstring&) { return {7}; }
void look(uint64_t, Sheet* o) { o->open = true; o->chosen = 7; }
bool alone(uint32_t, int, win::Picture* o) { *o = gold; return true; }
bool picture(const std::vector<uint32_t>&, int, win::Picture*) { return false; }
bool read(std::function<bool()> f, DWORD) { return f(); }
bool drawn(win::Picture*) { return false; }
bool show(const std::vector<uint32_t>&, bool) { return true; }
bool go(uint32_t, const std::wstring&) { return true; }
bool parts(uint32_t, const std::vector<uint32_t>&, int, Parts*) { return false; }
bool start() { return false; }
bool add(uint32_t) { return false; }
bool copy(uint32_t) { return false; }
bool remove(uint32_t) { return false; }
bool move(uint32_t, uint32_t, bool) { return false; }
bool rename(uint32_t, const std::wstring&) { return false; }
bool holds(const std::vector<uint32_t>&, int) { return false; }
bool reverse(const std::vector<uint32_t>&) { return false; }
bool animate(uint32_t, const film::Move&, int) { return false; }
bool spread(const wchar_t*, const std::wstring&, int, const std::function<bool(int, std::vector<uint16_t>*)>&) { return false; }
std::vector<uint32_t> hide(const std::vector<uint32_t>&) { return {}; }
void unhide(const std::vector<uint32_t>&) {}
void veil(const std::vector<uint32_t>&) {}
void lift() {}
}
namespace {
int checks, failed;
void check(bool ok, const char* what) { ++checks; if (!ok) { ++failed; printf("failed: %s\n", what); } }
void pump(DWORD ms) { const DWORD end = GetTickCount() + ms; MSG m; while (GetTickCount() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(3); } }
HWND window() { return FindWindowExW(nullptr, nullptr, L"Sai2PluginGoods", nullptr); }
std::vector<uint32_t> shot(const std::wstring& path) {
    RECT r; GetWindowRect(window(), &r);
    tools::Buffer b; b.size(r.right - r.left, r.bottom - r.top);
    PrintWindow(window(), b.dc, 0); GdiFlush();
    if (!path.empty()) win::save_png(path, b.px, b.w, b.h, false);
    return std::vector<uint32_t>(b.px, b.px + size_t(b.w) * size_t(b.h));
}
void drop(const std::wstring& path) {
    HGLOBAL g = GlobalAlloc(GHND, sizeof(DROPFILES) + (path.size() + 2) * 2);
    auto* d = static_cast<DROPFILES*>(GlobalLock(g)); d->pFiles = sizeof(DROPFILES); d->fWide = TRUE;
    memcpy(d + 1, path.c_str(), path.size() * 2); GlobalUnlock(g);
    SendMessageW(window(), WM_DROPFILES, WPARAM(g), 0); pump(300);
}
bool hit(const wchar_t* name) { const bool ok = extras::goods().click(name); check(ok, "button there"); if (!ok) wprintf(L"  %ls\n", name); pump(60); return ok; }
void pull(int x0, int y0, int x1, int y1, WPARAM keys = 0) {
    const int d = int(tools::window_dpi(window()));
    const auto at = [&](int x, int y) { return MAKELPARAM(MulDiv(x, d, 96), MulDiv(y, d, 96)); };
    SendMessageW(window(), WM_LBUTTONDOWN, MK_LBUTTON | keys, at(x0, y0));
    for (int i = 1; i <= 5; ++i) SendMessageW(window(), WM_MOUSEMOVE, MK_LBUTTON | keys, at(x0 + (x1 - x0) * i / 5, y0 + (y1 - y0) * i / 5));
    SendMessageW(window(), WM_LBUTTONUP, keys, at(x1, y1)); pump(60);
}
uint32_t foreground = 0x4a78c8;
int shop(bool dark, const std::wstring& art, const std::wstring& out, uint32_t color, bool films, wchar_t** more = nullptr) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    g_module = GetModuleHandleW(nullptr); foreground = color;
    static bool night; night = dark;
    main_window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 1600, 1000, nullptr, nullptr, g_module, nullptr);
    tools::Host t; t.owner = main_window; t.color = [] { return foreground; }; t.second = [] { return 0xf7d117u; }; t.set_color = [](uint32_t) {};
    t.look = [](int role) { theme::Theme plain; return theme::color_of(plain, role, night ? DARK_TABLE : LIGHT_TABLE); };
    t.canvas = [] { return HWND(nullptr); };
    tools::init(g_module, t, &tool_settings);
    win::Window& w = extras::goods();
    w.show(); pump(400);
    const int d = int(tools::window_dpi(window()));
    const auto pick = [&](int i) { const LPARAM at = MAKELPARAM(MulDiv(40 + (i % 2) * 76, d, 96), MulDiv(40 + (i / 2) * 82, d, 96)); SendMessageW(window(), WM_LBUTTONDOWN, MK_LBUTTON, at); SendMessageW(window(), WM_LBUTTONUP, 0, at); pump(60); };
    if (more) {
        drop(art); pick(_wtoi(more[1]));
        if (more[4]) { bridge::live = win::load(more[4], 2000, &cels::gold); hit(L"图层"); bridge::live = false; } else { hit(more[0]); hit(L"沙色背景"); }
        const std::wstring said = extras::goods_write(out, _wtoi(more[2]), _wtoi(more[3]), false, false);
        wprintf(L"%ls\n", said.c_str()); w.close(); return 0;
    }
    const std::wstring tag = out + (dark ? L"\\d_" : L"\\l_");
    shot(tag + L"empty.png");
    drop(art);
    const auto bare = shot(tag + L"bare.png");
    hit(L"同色"); pump(200);
    const auto gilded = shot(tag + L"card.png");
    check(bare != gilded, "foil changes the picture");
    pull(400, 300, 480, 300);
    check(shot(L"") != gilded, "turns");
    hit(L"还原");
    check(shot(L"") == gilded, "back again");
    for (const wchar_t* n : {L"画的颜色", L"银", L"玫瑰金", L"镭射箔"}) { hit(n); check(shot(L"") != gilded, "another foil"); }
    hit(L"金");
    hit(L"不烫"); check(shot(L"") != gilded, "none");
    hit(L"细框"); const auto framed = shot(tag + L"frame.png"); check(framed != bare && framed != gilded, "thin frame");
    hit(L"线条"); const auto drawn = shot(tag + L"lines.png"); check(drawn != bare && drawn != framed, "lines only");
    hit(L"不烫"); pump(400); { const auto again_ = shot(tag + L"none.png"); size_t off = 0; for (size_t i = 0; i < again_.size(); ++i) for (int k = 0; k < 24; k += 8) if (abs(int(again_[i] >> k & 255) - int(bare[i] >> k & 255)) > 1) { ++off; break; } check(!off, "none again"); if (off) printf("  %zu of %zu differ\n", off, again_.size()); }
    win::load(art, 600, &cels::gold);
    for (size_t i = 0; i < cels::gold.px.size(); ++i) if (int(i) % cels::gold.w > cels::gold.w / 2) cels::gold.px[i] = 0;
    bridge::live = true;
    hit(L"图层"); shot(tag + L"layer.png");
    bridge::live = false;
    hit(L"同色");
    for (int i = 0; i < 15; ++i) {
        pick(i);
        {
            std::wstring one = tag + L"fit.png";
            extras::goods_write(one, 300, 300, true, false);
            win::Picture p; win::load(one, 300, &p); DeleteFileW(one.c_str());
            int x0 = 300, x1 = 0, y0 = 300, y1 = 0;
            for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) if (p.px[size_t(y * p.w + x)] >> 24 > 215) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
            const bool fits = x0 > 8 && y0 > 8 && x1 < 292 && y1 < 292 && abs(x0 + x1 - 300) < 40 && abs(y0 + y1 - 300) < 40 && std::max(x1 - x0, y1 - y0) > 180;
            check(fits, "in the middle and whole"); if (!fits) printf("  kind %d: %d..%d, %d..%d\n", i, x0, x1, y0, y1);
        }
        shot(tag + std::to_wstring(i) + L".png");
    }
    pick(0);
    check(extras::goods_write(tag + L"out.png", 1080, 1440, false, false).rfind(L"存好了", 0) == 0, "picture");
    check(extras::goods_write(tag + L"clear.png", 1440, 1440, true, false).rfind(L"存好了", 0) == 0, "clear picture");
    if (films) {
        const DWORD t0 = GetTickCount();
        check(extras::goods_write(tag + L"swing.gif", 720, 540, false, false).rfind(L"存好了", 0) == 0, "gif");
        const DWORD t1 = GetTickCount();
        check(extras::goods_write(tag + L"round.mp4", 1080, 1080, false, true).rfind(L"存好了", 0) == 0, "mp4");
        printf("gif %lu ms, mp4 %lu ms\n", t1 - t0, GetTickCount() - t1);
    }
    hit(L"摆动"); pump(200); const auto one = shot(L""); pump(300); check(one != shot(L""), "moves"); hit(L"摆动");
    w.close(); pump(50); w.show(); pump(200); w.close();
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
}
int wmain(int n, wchar_t** a) {
    ULONG_PTR token; Gdiplus::GdiplusStartupInput in; Gdiplus::GdiplusStartup(&token, &in, nullptr);
    if (n < 3 || (n < 4 && std::wstring(a[1]) != L"perf")) return 2;
    if (a[1][0] == L'@') {
        if (GetEnvironmentVariableW(L"SHOP", nullptr, 0)) return shop(a[1][1] == L'd', a[2], a[3], uint32_t(wcstoul(a[4], nullptr, 16)), n == 6, n > 8 ? a + 5 : nullptr);
        std::wstring own = L"Sai2PluginShop" + std::to_wstring(GetCurrentProcessId()), call = GetCommandLineW();
        HDESK desk = CreateDesktopW(own.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        SetEnvironmentVariableW(L"SHOP", L"1");
        STARTUPINFOW s{}; s.cb = sizeof s; s.lpDesktop = &own[0]; s.dwFlags = STARTF_USESTDHANDLES; s.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE); s.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        PROCESS_INFORMATION p{};
        if (!desk || !CreateProcessW(nullptr, &call[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &p)) return 3;
        DWORD code = 4;
        if (WaitForSingleObject(p.hProcess, 90000) == WAIT_OBJECT_0) GetExitCodeProcess(p.hProcess, &code); else { TerminateProcess(p.hProcess, 5); code = 5; }
        return int(code);
    }
    if (std::wstring(a[1]) == L"perf") {
        win::Picture q;
        if (!win::load(a[2], 2400, &q)) return 3;
        const auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        shelf::Shelf one;
        double t = now(); one.open(); printf("%d x %d. card opens %.0f ms\n", q.w, q.h, now() - t);
        one.close(); t = now(); one.open(); printf("card opens again %.0f ms\n", now() - t);
        t = now(); auto l = goods::lines(q.px.data(), q.w, q.h); printf("lines %.0f ms\n", now() - t);
        t = now(); auto k = goods::like(q.px.data(), q.w, q.h, 0xe0a030); printf("same colour %.0f ms\n", now() - t);
        t = now(); one.print(q.px.data(), q.w, q.h, l.data()); printf("print %.0f ms\n", now() - t);
        std::vector<uint32_t> px;
        double all = 0;
        for (int i = 0; i < goods::KINDS; ++i) {
            goods::Order o; o.kind = i; shelf::View v;
            t = now(); const goods::Thing x = goods::make(o, q.px.data(), q.w, q.h); one.put(x); const double made = now() - t;
            v = one.framed(v, x.yaw, x.pitch, 1100, 1100); one.draw(v, 1100, 1100, &px);
            double worst = 0, sum = 0;
            for (int j = 0; j < 60; ++j) { v.yaw += 0.02f; const double u = now(); one.draw(v, 1100, 1100, &px); const double d = now() - u; worst = std::max(worst, d); sum += d; }
            t = now(); one.draw(v, 180, 180, &px); all += made + now() - t;
            printf("kind %2d: change %.0f ms, turning %.1f ms a frame, worst %.1f\n", i, made, sum / 60, worst);
        }
        printf("all small pictures %.0f ms\n", all);
        return 0;
    }
    win::Picture p, m;
    if (!win::load(a[1], 2000, &p)) return 3;
    std::vector<uint8_t> mask;
    if (a[2][0] == L'#') mask = goods::like(p.px.data(), p.w, p.h, uint32_t(wcstoul(a[2] + 1, nullptr, 16)));
    else if (std::wstring(a[2]) == L"lines") mask = goods::lines(p.px.data(), p.w, p.h);
    else if (std::wstring(a[2]) != L"-" && std::wstring(a[2]) != L"frame" && win::load(a[2], 2000, &m)) { mask.resize(m.px.size()); for (size_t i = 0; i < mask.size(); ++i) mask[i] = uint8_t(m.px[i] >> 24); }
    wchar_t wide[16] = {};
    const int side = GetEnvironmentVariableW(L"SIDE", wide, 16) ? _wtoi(wide) : 700;
    shelf::Shelf s;
    if (!s.open()) { printf("no card\n"); return 4; }
    s.print(p.px.data(), p.w, p.h, mask.empty() ? nullptr : mask.data());
    for (int i = 4; i < n; ++i) {
        goods::Order o; shelf::View v; float yaw = 99, pitch = 99; unsigned body = v.body, back = v.back; int clear = 0;
        v.line = std::wstring(a[2]) == L"frame";
        swscanf(a[i], L"%d,%d,%d,%d,%d,%d,%f,%f,%x,%x,%d", &o.kind, &o.size, &o.pose, &o.crop, &v.finish, &v.foil, &yaw, &pitch, &body, &back, &clear);
        const auto t0 = std::chrono::steady_clock::now();
        const goods::Thing t = goods::make(o, p.px.data(), p.w, p.h);
        const auto t1 = std::chrono::steady_clock::now();
        s.put(t);
        v = s.framed(v, t.yaw, t.pitch, side, side); v.yaw = yaw < 90 ? yaw : t.yaw; v.pitch = pitch < 90 ? pitch : t.pitch; v.body = body; v.back = back; v.clear = clear != 0;
        std::vector<uint32_t> px;
        const bool ok = s.draw(v, side, side, &px);
        const auto t2 = std::chrono::steady_clock::now();
        for (int k = 0; k < 10; ++k) s.draw(v, side, side, &px);
        const auto t3 = std::chrono::steady_clock::now();
        const auto ms = [](auto q) { return std::chrono::duration<double, std::milli>(q).count(); };
        wprintf(L"%ls: %d, made %.0f ms, first %.0f ms, then %.1f ms\n", a[i], ok, ms(t1 - t0), ms(t2 - t1), ms(t3 - t2) / 10);
        win::save_png(std::wstring(a[3]) + L"\\" + std::to_wstring(i - 4) + L".png", px.data(), side, side, clear != 0);
    }
    return 0;
}
