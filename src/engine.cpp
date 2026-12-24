#include "engine.h"
#include <string.h>
#include <mutex>

namespace engine {
namespace {

Table saved[2];
std::mutex font_lock;
std::wstring font_face;
using CreateFontFn = HFONT(WINAPI*)(const LOGFONTW*);
CreateFontFn real_create_font;
void** font_slot;

HFONT WINAPI hook_create_font(const LOGFONTW* lf) {
    // Only the call that makes interface fonts; the text tool's fonts go through untouched.
    if (lf && uintptr_t(__builtin_return_address(0)) == sai::base + sai::host->font_return) {
        std::wstring face;
        {
            std::lock_guard<std::mutex> g(font_lock);
            face = font_face;
        }
        if (!face.empty() && face.size() < LF_FACESIZE) {
            LOGFONTW own = *lf;
            wcscpy(own.lfFaceName, face.c_str());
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

void set_font(const std::wstring& face) {
    std::lock_guard<std::mutex> g(font_lock);
    font_face = face;
    if (font_slot || face.empty()) return;
    font_slot = import_slot("GDI32.dll", "CreateFontIndirectW");
    if (!font_slot) return;
    real_create_font = reinterpret_cast<CreateFontFn>(*font_slot);
    put_slot(font_slot, reinterpret_cast<void*>(&hook_create_font));
}

void refresh() {
    // SAI keeps one built skin (fonts, tinted icons) per scheme. Take them out of its list so the
    // next lookup builds new ones; the old stay allocated because controls may still point at them.
    struct Skin { Skin *next, *prev; };
    Skin*& head = sai::at<Skin*>(sai::host->skins_head);
    Skin*& tail = sai::at<Skin*>(sai::host->skins_tail);
    head = tail = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), forget_scheme, 0);
    reinterpret_cast<void (*)(int)>(sai::base + sai::host->restyle)(sai::at<int>(sai::host->ui_scale));
}

int ui_dpi(HWND window) {
    int dpi = sai::at<int>(sai::host->ui_scale);
    if (!dpi) dpi = int(GetDpiForWindow(window));
    return dpi >= 96 && dpi <= 480 ? dpi : 96;
}

void stop() {
    if (font_slot && *font_slot == reinterpret_cast<void*>(&hook_create_font)) put_slot(font_slot, reinterpret_cast<void*>(real_create_font));
    font_slot = nullptr;
}

}  // namespace engine
