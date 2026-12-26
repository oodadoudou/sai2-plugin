#include "solo.h"
#include <windows.h>
#include <atomic>
#include <vector>
#include "bridge.h"
#include "edits.h"
#include "engine.h"
#include "live.h"
#include "sai.h"
#include "tools_ui.h"
#include "view.h"

namespace solo {
namespace {
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
constexpr int HOLD_MS = 450;
const ToolSettings* on;
UINT_PTR timer;
std::atomic<bool> waiting{false}, alone{false}, held{false};    // held: a test keeps it so without the mouse
using Mix = void(void*, void*, void*);
void nothing(void*, void*, void*) {}
struct Out { void* layer; Mix* mix; };
std::vector<Out> out;
void* out_doc;

void all_again() {
    if (!alone) return;
    for (void* d = sai::at<void*>(sai::host->live.canvases); d; d = in<void*>(d, 0)) if (d == out_doc)
        for (void* l = in<void*>(d, 0x1d0); l; l = in<void*>(l, 0)) for (const Out& o : out) if (o.layer == l && in<Mix*>(l, 0x78) == nothing) in<Mix*>(l, 0x78) = o.mix;
    out.clear();
    alone = false;
    if (out_doc == view::doc()) live::redraw();
}
bool only(int id) {
    void* doc = view::doc();
    if (alone || !doc || !edits::ready()) return false;
    std::vector<void*> all, keep;
    void* chosen = nullptr;
    for (void* l = in<void*>(doc, 0x1d0); l; l = in<void*>(l, 0)) {
        while (!chosen && !keep.empty() && in<uint8_t>(keep.back(), 0x209) >= in<uint8_t>(l, 0x209)) keep.pop_back();      // left that group
        if (!chosen && in<int>(l, 0x200) == id) { chosen = l; keep.push_back(l); }
        else if (!chosen && in<int>(l, 0x204) == 3) keep.push_back(l);
        all.push_back(l);
    }
    if (!chosen) return false;
    bool inside = false;
    for (void* l : all) {
        if (l == chosen) { inside = true; continue; }
        if (inside && in<uint8_t>(l, 0x209) > in<uint8_t>(chosen, 0x209)) continue;        // in the chosen group
        inside = false;
        bool kept = false;
        for (void* k : keep) kept |= k == l;
        if (kept || !in<Mix*>(l, 0x78)) continue;
        out.push_back({l, in<Mix*>(l, 0x78)});
    }
    if (out.empty()) return false;
    out_doc = doc;
    alone = true;               // before anything is changed: live.cpp keeps its hands off
    for (const Out& o : out) in<Mix*>(o.layer, 0x78) = nothing;
    live::redraw();
    return true;
}

int row() {             // the layer the mouse is on, by its number, or -1
    HWND main = tools::host.owner, list = nullptr;
    POINT p;
    struct Find { HWND found; } f{nullptr};
    if (main) EnumChildWindows(main, [](HWND h, LPARAM l) -> BOOL { if (GetDlgCtrlID(h) != sai::host->layer_list) return TRUE; reinterpret_cast<Find*>(l)->found = h; return FALSE; }, LPARAM(&f));
    list = f.found;
    if (!list || GetForegroundWindow() != GetAncestor(list, GA_ROOT) || !GetCursorPos(&p) || WindowFromPoint(p) != list) return -1;
    auto* info = static_cast<char*>(GetPropW(list, L"SYSTEMAX-WININFO"));
    void* item = info ? in<void*>(info, 0x548) : nullptr;
    return item && in<int>(item, 0x54) == 4 ? in<int>(item, 0x50) : -1;
}

void CALLBACK tick(HWND, UINT, UINT_PTR, DWORD) {
    static POINT first;
    static DWORD since;
    static bool was, spent;         // spent: this press has done its work, or moved away
    const bool down = GetAsyncKeyState(VK_LBUTTON) < 0;
    POINT p;
    GetCursorPos(&p);
    if (down && !was) { first = p; since = GetTickCount(); spent = !on->solo || !tools::host.owner || GetForegroundWindow() != tools::host.owner; }
    was = down;
    if (alone && !down && !held) { bridge::post(all_again); return; }
    if (!down || spent || waiting) return;
    if (abs(p.x - first.x) > 4 || abs(p.y - first.y) > 4) { spent = true; return; }
    if (GetTickCount() - since < HOLD_MS) return;
    spent = true;
    waiting = true;
    bridge::post([] { const int id = row(); if (id >= 0 && GetAsyncKeyState(VK_LBUTTON) < 0) only(id); waiting = false; });
}
}  // namespace

bool now() { return alone; }
void start(const ToolSettings* settings) { on = settings; timer = SetTimer(nullptr, 0, 40, tick); }
void stop() { KillTimer(nullptr, timer); bridge::run(all_again); }
#ifdef PLUGIN_DEV
bool test(int id) { held = id >= 0; if (id < 0) { all_again(); return true; } return only(id); }
#endif
}  // namespace solo
