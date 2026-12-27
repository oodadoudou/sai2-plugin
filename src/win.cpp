#include "win.h"
#include <commdlg.h>
#include <shellapi.h>
#include <string.h>
#include "store.h"
#include "tip.h"

namespace win {
using namespace tools;

std::vector<Window*>& Window::all() { static std::vector<Window*> v; return v; }

void Window::draw(Buffer& b) {
    G::Graphics g(b.dc);
    g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.Clear(argb(back()));
    buttons_.clear();
    paint(g, b);
}
void Window::button(G::Graphics& g, const RECT& r, const wchar_t* s, std::function<void()> go, bool on, bool can) {
    tab(g, L"", r, px(13), on);
    text(g, s, r, px(13), can ? ink() : mix(back(), ink(), 0.35));
    buttons_.push_back({r, std::move(go), L"", can, s});
}
void Window::button(G::Graphics& g, const RECT& r, icon::Id id, const wchar_t* name, std::function<void()> go, bool on, bool can) {
    icon::button(g, id, r, tools::window_dpi(self), on, can, PtInRect(&r, mouse_));
    buttons_.push_back({r, std::move(go), name, can, L""});
}
int Window::row(G::Graphics& g, int x, int y, icon::Id id, const wchar_t* name, std::function<void()> go, bool on, bool can) {
    const int w = px(32);
    button(g, {x, y, x + w, y + px(26)}, id, name, std::move(go), on, can);
    return x + w + px(6);
}
void Window::labeled(G::Graphics& g, const RECT& r, icon::Id id, const wchar_t* name, std::function<void()> go, bool on, bool can) {
    button(g, r, L"", std::move(go), on, can);
    buttons_.back().label = name;
    const uint32_t color = can ? ink() : mix(back(), ink(), 0.35);
    icon::draw(g, id, {r.left + px(8), r.top, r.left + px(24), r.bottom}, px(16), color);
    text(g, name, {r.left + px(28), r.top, r.right - px(4), r.bottom}, px(12), color, 0);
}
int Window::named(G::Graphics& g, int x, int y, icon::Id id, const wchar_t* name, std::function<void()> go, bool on, bool can) {
    int units = 0;
    for (const wchar_t* c = name; *c; ++c) units += *c < 0x2e80 ? 7 : 12;
    const int w = px(units + 38);
    labeled(g, {x, y, x + w, y + px(26)}, id, name, std::move(go), on, can);
    return x + w + px(6);
}
int Window::help(G::Graphics& g, int x, int y, const wchar_t* words) {
    const RECT r{x, y, x + px(26), y + px(26)};
    icon::draw(g, icon::HELP, r, px(16), PtInRect(&r, mouse_) ? ink() : soft());
    buttons_.push_back({r, [] {}, words, true, L""});
    return r.right + px(6);
}
int Window::button_at(POINT p) const { for (size_t i = 0; i < buttons_.size(); ++i) if (PtInRect(&buttons_[i].r, p)) return int(i); return -1; }
void Window::point(POINT p) {
    mouse_ = p;
    const int i = held_ ? -1 : button_at(p);
    if (i >= 0) tip::at(self, buttons_[size_t(i)].r, buttons_[size_t(i)].name); else tip::off();
    if (i != hot_) { hot_ = i; again(); }
}
int Window::row(G::Graphics& g, int x, int y, const wchar_t* s, std::function<void()> go, bool on, bool can) {
    int units = 0;
    for (const wchar_t* c = s; *c; ++c) units += *c < 0x2e80 ? 7 : 13;
    const int w = px(units + 18);
    button(g, {x, y, x + w, y + px(26)}, s, std::move(go), on, can);
    return x + w + px(6);
}

LRESULT CALLBACK Window::proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* me = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!me) {          // the first messages: its class tells which one it is
        wchar_t c[64];
        GetClassNameW(h, c, 64);
        for (Window* o : all()) if (!wcscmp(o->cls_, c)) me = o;
        if (!me) return DefWindowProcW(h, m, w, l);
        SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(me));
        me->self = h;
    }
    return me->handle(h, m, w, l);
}

LRESULT Window::handle(HWND h, UINT m, WPARAM w, LPARAM l) {
    struct Busy { int& n; explicit Busy(int& i) : n(i) { ++n; } ~Busy() { --n; } };
    const POINT at{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_CREATE: DragAcceptFiles(h, TRUE); opened(); return 0;
    case WM_EXITSIZEMOVE: remember(h, &settings->place[slot_]); store::save_tools(*settings); return 0;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {px(lw_), px(lh_)}; return 0;
    case WM_SIZE: again(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        Buffer b;
        if (b.size(r.right, r.bottom)) { draw(b); BitBlt(dc, 0, 0, b.w, b.h, b.dc, 0, 0, SRCCOPY); }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        for (const Button& b : buttons_) if (PtInRect(&b.r, at)) { if (busy_ || !b.can) return 0; tip::off(); const auto go = b.go; const Busy now(busy_); go(); again(); return 0; }
        held_ = true;
        SetCapture(h);
        press(at, m == WM_LBUTTONDOWN ? LEFT : DOUBLE);
        return 0;
    }
    case WM_MBUTTONDOWN: held_ = true; SetCapture(h); press(at, MIDDLE); return 0;
    case WM_RBUTTONUP: if (!busy_) { const Busy now(busy_); press(at, RIGHT); } return 0;
    case WM_MOUSELEAVE: point({-1, -1}); return 0;
    case WM_MOUSEMOVE:
        point(at);
        if (held_) drag(at); else hover(at); return 0;
    case WM_LBUTTONUP: case WM_MBUTTONUP: if (held_) { held_ = false; ReleaseCapture(); lift(at); } return 0;
    case WM_CAPTURECHANGED: if (held_ && HWND(l) != h) { held_ = false; lift(at); } return 0;
    case WM_MOUSEWHEEL: { POINT p = at; ScreenToClient(h, &p); wheel(p, GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA); return 0; }
    case WM_KEYDOWN: if (key(w)) return 0; if (w == VK_ESCAPE) { SendMessageW(h, WM_CLOSE, 0, 0); return 0; } break;
    case WM_TIMER: tick(w); return 0;
    case WM_DROPFILES: {
        HDROP d = HDROP(w);
        std::vector<std::wstring> all_;
        for (UINT i = 0, n = DragQueryFileW(d, 0xffffffff, nullptr, 0); i < n; ++i) { std::wstring p(DragQueryFileW(d, i, nullptr, 0) + 1, 0); DragQueryFileW(d, i, &p[0], UINT(p.size())); p.pop_back(); all_.push_back(p); }
        DragFinish(d);
        if (!busy_) { const Busy now(busy_); files(all_); }
        return 0;
    }
    case WM_CLOSE: if (!busy_ && may_close()) { close(); back_to_sai(); } return 0;
    case WM_NCDESTROY: tip::off(); mouse_ = {-1, -1}; hot_ = -1; closed(); self = nullptr; held_ = false; buttons_.clear(); SetWindowLongPtrW(h, GWLP_USERDATA, 0); return DefWindowProcW(h, m, w, l);
    }
    return DefWindowProcW(h, m, w, l);
}

void Window::show() {
    if (self) { SetForegroundWindow(self); return; }
    HWND h = make_window(cls_, title_, proc, settings->place[slot_], w_, h_);
    if (h) SetClassLongPtrW(h, GCL_STYLE, CS_DBLCLKS);
}
void Window::toggle() { if (self) SendMessageW(self, WM_CLOSE, 0, 0); else show(); }
void Window::close(bool keep) {
    if (!self) return;
    if (keep) { remember(self, &settings->place[slot_]); store::save_tools(*settings); }
    DestroyWindow(self);
}
void Window::look_changed() { for (Window* w : all()) if (w->self) { dress(w->self); w->again(); } }
void Window::close_all() { for (Window* w : all()) { w->close(false); UnregisterClassW(w->cls_, module_); } }

// ---- pictures
const wchar_t PICTURES[] = L"图片 (*.png;*.jpg;*.bmp;*.gif;*.tif)\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff\0\0";
namespace {
bool take(G::Bitmap& b, int longest, Picture* out) {
    int w = int(b.GetWidth()), h = int(b.GetHeight());
    if (b.GetLastStatus() != G::Ok || w < 1 || h < 1) return false;
    const double k = std::min(1.0, double(longest) / std::max(w, h));
    out->w = std::max(1, int(w * k + 0.5)); out->h = std::max(1, int(h * k + 0.5));
    out->px.assign(size_t(out->w) * size_t(out->h), 0);
    G::Bitmap to(out->w, out->h, out->w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(out->px.data()));
    G::Graphics g(&to);
    g.SetCompositingMode(G::CompositingModeSourceCopy);
    g.SetInterpolationMode(k < 1 ? G::InterpolationModeHighQualityBicubic : G::InterpolationModeNearestNeighbor);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    G::ImageAttributes edge;
    edge.SetWrapMode(G::WrapModeTileFlipXY);        // no pale rim
    return g.DrawImage(&b, G::Rect(0, 0, out->w, out->h), 0, 0, w, h, G::UnitPixel, &edge) == G::Ok;
}
bool encoder(const wchar_t* kind, CLSID* id) {
    UINT n = 0, size = 0;
    G::GetImageEncodersSize(&n, &size);
    std::vector<char> room(size);
    auto* c = reinterpret_cast<G::ImageCodecInfo*>(room.data());
    if (!size || G::GetImageEncoders(n, size, c) != G::Ok) return false;
    for (UINT i = 0; i < n; ++i) if (!wcscmp(c[i].MimeType, kind)) { *id = c[i].Clsid; return true; }
    return false;
}
}  // namespace

bool load(const std::wstring& path, int longest, Picture* out) {
    G::Bitmap b(path.c_str());
    if (b.GetLastStatus() != G::Ok) return false;
    // A photo knows which way up it was taken.
    UINT n = b.GetPropertyItemSize(0x0112);
    if (n) {
        std::vector<char> room(n);
        auto* p = reinterpret_cast<G::PropertyItem*>(room.data());
        if (b.GetPropertyItem(0x0112, n, p) == G::Ok && p->length >= 2) {
            static const G::RotateFlipType WAY[] = {G::RotateNoneFlipNone, G::RotateNoneFlipNone, G::RotateNoneFlipX, G::Rotate180FlipNone, G::Rotate180FlipX, G::Rotate90FlipX, G::Rotate90FlipNone, G::Rotate270FlipX, G::Rotate270FlipNone};
            const int v = *static_cast<const uint16_t*>(p->value);
            if (v > 1 && v < 9) b.RotateFlip(WAY[v]);
        }
    }
    b.GetLastStatus();          // most have no such note, and that is not a failure
    return take(b, longest, out);
}
bool paste(HWND owner, int longest, Picture* out) {
    if (!OpenClipboard(owner)) return false;
    bool ok = false;
    if (HANDLE h = GetClipboardData(CF_BITMAP)) { G::Bitmap b(HBITMAP(h), nullptr); ok = take(b, longest, out); for (uint32_t& c : out->px) c |= 0xff000000; }
    else if (HANDLE d = GetClipboardData(CF_HDROP)) {
        wchar_t p[1024];
        if (DragQueryFileW(HDROP(d), 0, p, 1024)) ok = load(p, longest, out);
    }
    CloseClipboard();
    return ok;
}
bool save_png(const std::wstring& path, const uint32_t* px, int w, int h, bool alpha) {
    CLSID id;
    G::Bitmap b(w, h, w * 4, alpha ? PixelFormat32bppARGB : PixelFormat32bppRGB, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)));
    if (!encoder(L"image/png", &id)) return false;
    if (alpha) return b.Save(path.c_str(), &id, nullptr) == G::Ok;
    G::Bitmap flat(w, h, PixelFormat24bppRGB);
    { G::Graphics g(&flat); g.DrawImage(&b, 0, 0, w, h); }
    return flat.Save(path.c_str(), &id, nullptr) == G::Ok;
}
std::string png(const uint32_t* px, int w, int h) {
    CLSID id;
    std::string out;
    IStream* s = nullptr;
    if (!encoder(L"image/png", &id) || CreateStreamOnHGlobal(nullptr, TRUE, &s) != S_OK) return out;
    G::Bitmap b(w, h, w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)));
    HGLOBAL m;
    STATSTG size{};
    if (b.Save(s, &id, nullptr) == G::Ok && s->Stat(&size, STATFLAG_NONAME) == S_OK && GetHGlobalFromStream(s, &m) == S_OK) { if (const void* p = GlobalLock(m)) { out.assign(static_cast<const char*>(p), size_t(size.cbSize.QuadPart)); GlobalUnlock(m); } }
    s->Release();
    return out;
}
bool save_jpeg(const std::wstring& path, const uint32_t* px, int w, int h, int quality) {
    CLSID id;
    G::Bitmap b(w, h, w * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)));
    if (!encoder(L"image/jpeg", &id)) return false;
    ULONG q = ULONG(quality);
    G::EncoderParameters p;
    p.Count = 1;
    p.Parameter[0].Guid = G::EncoderQuality;
    p.Parameter[0].Type = G::EncoderParameterValueTypeLong;
    p.Parameter[0].NumberOfValues = 1;
    p.Parameter[0].Value = &q;
    return b.Save(path.c_str(), &id, &p) == G::Ok;
}
}  // namespace win
