#include "engine.h"
#include <string.h>
#include <mutex>

namespace engine {
namespace {

Table saved[2];
std::mutex font_lock;
std::wstring font_face;
bool font_pixel;
using CreateFontFn = HFONT(WINAPI*)(const LOGFONTW*);
CreateFontFn real_create_font;
void** font_slot;

bool for_skin() {
    void* from[6];
    const int n = RtlCaptureStackBackTrace(0, 6, from, nullptr);
    for (int i = 0; i < n; ++i) {
        const uintptr_t a = uintptr_t(from[i]) - sai::base;
        if (a >= sai::host->skin_fonts[0] && a < sai::host->skin_fonts[1]) return true;
    }
    return false;
}

HFONT WINAPI hook_create_font(const LOGFONTW* lf) {
    // Only the fonts of a skin; the text tool's fonts go through untouched.
    if (lf && for_skin()) {
        std::wstring face;
        bool pixel;
        {
            std::lock_guard<std::mutex> g(font_lock);
            face = font_face;
            pixel = font_pixel;
        }
        if (!face.empty() && face.size() < LF_FACESIZE) {
            LOGFONTW own = *lf;
            wcscpy(own.lfFaceName, face.c_str());
            if (pixel) own.lfQuality = NONANTIALIASED_QUALITY;
            if (HFONT f = CreateFontIndirectW(&own)) return f;
        }
    }
    return real_create_font(lf);
}

void** import_slot(const char* dll, const char* name) {
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(sai::base + reinterpret_cast<IMAGE_DOS_HEADER*>(sai::base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(sai::base + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<char*>(sai::base + d->Name), dll)) continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA64*>(sai::base + d->OriginalFirstThunk);
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(sai::base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            if (!strcmp(reinterpret_cast<char*>(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(sai::base + names->u1.AddressOfData)->Name), name))
                return reinterpret_cast<void**>(&slots->u1.Function);
        }
    }
    return nullptr;
}

void put_slot(void** slot, void* value) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return;
    *slot = value;
    VirtualProtect(slot, sizeof *slot, old, &old);
}

struct Skin { Skin *next, *prev; };
Skin* retired;

void free_retired() {
    while (retired) {
        Skin* const next = retired->next;
        reinterpret_cast<void (*)(Skin*)>(sai::base + sai::host->skin_free)(retired);
        retired = next;
    }
}

// A style remembers the scheme it was built for and is only rebuilt for another one.
BOOL CALLBACK forget_scheme(HWND hwnd, LPARAM) {
    if (auto* info = static_cast<unsigned char*>(GetPropW(hwnd, L"SYSTEMAX-WININFO")))
        if (auto* style = *reinterpret_cast<unsigned char**>(info + 0x30)) style[0xc] = 0xff;
    return TRUE;
}

}  // namespace

void start() {
    for (int s = 0; s < 2; ++s) memcpy(saved[s], &sai::at<uint32_t>(sai::host->table[s]), sizeof saved[s]);
}

const uint32_t* official(int scheme) { return saved[scheme == sai::DARK]; }
int scheme() { return sai::at<int>(sai::host->scheme) == 1; }

bool write_table(int scheme, const uint32_t* colors) {
    uint32_t* to = &sai::at<uint32_t>(sai::host->table[scheme == sai::DARK]);
    DWORD old;
    if (!VirtualProtect(to, sizeof(Table), PAGE_READWRITE, &old)) return false;
    memcpy(to + sai::FIRST_COLOR, colors + sai::FIRST_COLOR, sizeof(Table) - sizeof(uint32_t) * sai::FIRST_COLOR);
    VirtualProtect(to, sizeof(Table), old, &old);
    return true;
}

void set_font(const std::wstring& face, bool pixel) {
    std::lock_guard<std::mutex> g(font_lock);
    font_face = face;
    font_pixel = pixel;
    if (font_slot || face.empty()) return;
    font_slot = import_slot("GDI32.dll", "CreateFontIndirectW");
    if (!font_slot) return;
    real_create_font = reinterpret_cast<CreateFontFn>(*font_slot);
    put_slot(font_slot, reinterpret_cast<void*>(&hook_create_font));
}

void refresh() {
    // SAI keeps one built skin (fonts, tinted icons) per scheme. Take them out of its list so the
    // next lookup builds new ones. The old are freed one change later: by then every window has
    // looked its style up twice, and nothing further up this thread's stack can hold them either.
    Skin*& head = sai::at<Skin*>(sai::host->skins_head);
    Skin* const old = head;
    head = sai::at<Skin*>(sai::host->skins_tail) = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), forget_scheme, 0);
    reinterpret_cast<void (*)(int)>(sai::base + sai::host->restyle)(sai::at<int>(sai::host->ui_scale));
    free_retired();
    retired = old;
}

#ifdef PLUGIN_DEV
namespace {
HWND fake_window;
POINT fake_point;
BOOL WINAPI fake_pos(POINT* p) { if (!fake_window) return GetCursorPos(p); *p = fake_point; return TRUE; }
HWND WINAPI fake_from(POINT p) { return fake_window ? fake_window : WindowFromPoint(p); }
HWND WINAPI fake_front() { return fake_window ? GetAncestor(fake_window, GA_ROOT) : GetForegroundWindow(); }
HWND WINAPI fake_active() { return fake_window ? GetAncestor(fake_window, GA_ROOT) : GetActiveWindow(); }
DWORD WINAPI fake_msgpos() { return fake_window ? DWORD(MAKELONG(fake_point.x, fake_point.y)) : GetMessagePos(); }
int fake_down[4];
bool faked(int vk) { for (int k : fake_down) if (k && (k == vk || (k == VK_CONTROL && vk == VK_LCONTROL) || (k == VK_SHIFT && vk == VK_LSHIFT) || (k == VK_MENU && vk == VK_LMENU))) return true; return false; }
SHORT WINAPI fake_key(int vk) { return faked(vk) ? SHORT(0x8000) : GetKeyState(vk); }
SHORT WINAPI fake_async(int vk) { return faked(vk) ? SHORT(0x8000) : GetAsyncKeyState(vk); }
struct Fake { const char* name; void* ours; void** slot; void* real; } fakes[] = {
    {"GetCursorPos", reinterpret_cast<void*>(&fake_pos)}, {"WindowFromPoint", reinterpret_cast<void*>(&fake_from)}, {"GetForegroundWindow", reinterpret_cast<void*>(&fake_front)},
    {"GetActiveWindow", reinterpret_cast<void*>(&fake_active)}, {"GetMessagePos", reinterpret_cast<void*>(&fake_msgpos)},
    {"GetKeyState", reinterpret_cast<void*>(&fake_key)}, {"GetAsyncKeyState", reinterpret_cast<void*>(&fake_async)}};
void fake() { for (Fake& f : fakes) if (!f.slot && (f.slot = import_slot("USER32.dll", f.name))) { f.real = *f.slot; put_slot(f.slot, f.ours); } }
void unfake() { for (Fake& f : fakes) if (f.slot) { put_slot(f.slot, f.real); f.slot = nullptr; } }
}  // namespace
void fake_mouse(HWND window, int x, int y) {
    fake_point = {x, y};
    fake_window = window;
    if (window) fake(); else if (!fake_down[0]) unfake();
}
HWND fake_at(POINT* screen) { *screen = fake_point; return fake_window; }
void fake_keys(const int* four) {
    memcpy(fake_down, four, sizeof fake_down);
    if (fake_down[0]) fake(); else if (!fake_window) unfake();
}
bool key_down(int vk) { return fake_async(vk) < 0; }
#else
bool key_down(int vk) { return GetAsyncKeyState(vk) < 0; }
#endif

uint32_t second_color() { return sai::at<volatile uint32_t>(sai::host->draw_color + 4) & 0xffffff; }
uint32_t draw_color() { return sai::at<volatile uint32_t>(sai::host->draw_color) & 0xffffff; }

void set_draw_color(uint32_t rgb) {
    auto wide = [&](int shift) { return uint64_t(rgb >> shift & 255) * 257; };
    reinterpret_cast<void (*)(uint64_t)>(sai::base + sai::host->set_draw_color)(wide(0) | wide(8) << 16 | wide(16) << 32);
}

HWND canvas(HWND main_window) {
    struct Find { HWND area, best; long size; } f{nullptr, nullptr, 0};
    EnumChildWindows(main_window, [](HWND h, LPARAM p) -> BOOL {
        auto* f = reinterpret_cast<Find*>(p);
        if (GetDlgCtrlID(h) != sai::host->canvas_id) return TRUE;
        f->area = h;
        return FALSE;
    }, LPARAM(&f));
    if (!f.area || !IsWindowVisible(f.area)) return nullptr;
    // Windows inside windows: the innermost one that still fills most of the area.
    RECT r;
    GetClientRect(f.area, &r);
    f.best = f.area;
    f.size = r.right * r.bottom / 2;
    for (HWND in = f.area; in;) {
        HWND next = nullptr;
        for (HWND c = GetWindow(in, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
            if (!IsWindowVisible(c) || !GetClientRect(c, &r) || r.right * r.bottom < f.size) continue;
            next = c;
            break;
        }
        if (next) f.best = next;
        in = next;
    }
    return f.best;
}

int ui_dpi(HWND window) {
    int dpi = sai::at<int>(sai::host->ui_scale);
    if (!dpi) dpi = int(GetDpiForWindow(window));
    return dpi >= 96 && dpi <= 480 ? dpi : 96;
}

void stop() {
#ifdef PLUGIN_DEV
    unfake();
#endif
    if (font_slot && *font_slot == reinterpret_cast<void*>(&hook_create_font)) put_slot(font_slot, reinterpret_cast<void*>(real_create_font));
    font_slot = nullptr;
}

}  // namespace engine
