#include "actions.h"
#include <string.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include "bridge.h"
#include "core/area.h"
#include "edits.h"
#include "filters.h"
#include "live.h"
#include "patch.h"
#include "sai.h"
#include "store.h"

extern HMODULE g_module;

namespace actions {
namespace {
using action::Action;
using action::Step;

template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
const sai::Act& at() { return sai::host->act; }
const sai::Filters& how() { return sai::host->filters; }
void* doc_now() { return sai::at<void*>(how().doc); }
void* filter_now() { return sai::at<void*>(how().current); }

std::mutex lock;                        // the list, the state
std::vector<Action> list;
State now{false, false, false, -1, -1, L""};
std::function<void()> changed_;
bool ready_;
HHOOK key_hook;
std::atomic<bool> keys_on{true};
UINT_PTR timer;
bool inside;                            // a step is being carried out: what it calls is not recorded

std::wstring file() { return store::folder() + L"\\actions.txt"; }
void tell(const std::wstring& note) { { std::lock_guard<std::mutex> hold(lock); now.note = note; } changed_(); }

// ---- the undo list: a place in it, and the number of its newest entry
struct Spot { void* list; uint32_t last, place; bool busy; };
Spot spot() {
    void* d = doc_now();
    void* l = d ? in<void*>(d, 0x2c0) : nullptr;
    if (!l) return {nullptr, 0, 0, false};
    return {l, in<uint32_t>(l, 0x60), in<uint32_t>(l, 0x70), in<void*>(l, 0xa0) != nullptr};
}
bool idle() { return doc_now() && !sai::at<int>(how().busy) && !filter_now() && !spot().busy && IsWindowEnabled(bridge::find_main_window()); }

// ---- recording
struct Done { Step step; uint32_t place; };         // where the undo list stood after it
std::vector<Done> taken, undone;                    // in this recording; undone: taken back, perhaps not for good
size_t kept;                                        // steps the action had before
struct Look { uint32_t layer; int value[16]; Spot spot; };
Look before;
bool have_before, watching;                         // a filter dialog is open whose settings will be wanted
Step opened;

Look look_now() {
    Look k{};
    k.spot = spot();
    void* d = doc_now();
    void* l = d ? in<void*>(d, 0x230) : nullptr;
    if (l) { k.layer = in<uint32_t>(l, 0x200); for (int i = 0; i < 9; ++i) k.value[i] = in<int>(l, 0x214 + 4 * i); }
    return k;
}
void show_taken() {
    {
        std::lock_guard<std::mutex> hold(lock);
        if (now.which < 0 || size_t(now.which) >= list.size()) return;
        auto& s = list[size_t(now.which)].steps;
        s.resize(std::min(s.size(), kept));
        for (const Done& d : taken) s.push_back(d.step);
    }
    changed_();
}
void add(const Step& s) {
    undone.clear();
    taken.push_back({s, spot().place});
    have_before = false;
    show_taken();
}
// What was set in the layer panel, and what was undone, since the last look.
void look() {
    if (!now.recording || inside || watching) return;
    const Look k = look_now();
    if (!k.spot.list || k.spot.busy) return;
    if (!have_before || before.spot.list != k.spot.list) { before = k; have_before = true; return; }
    bool show = false;
    if (k.spot.place < before.spot.place) while (!taken.empty() && taken.back().place > k.spot.place) { undone.push_back(taken.back()); taken.pop_back(); show = true; }
    if (k.spot.place > before.spot.place && k.spot.last == before.spot.last) while (!undone.empty() && undone.back().place <= k.spot.place) { taken.push_back(undone.back()); undone.pop_back(); show = true; }
    if (k.layer != before.layer && k.layer && before.layer && k.spot.last == before.spot.last && k.spot.place == before.spot.place) {
        int i = 0, a = -1, b = -1;
        for (void* l = in<void*>(doc_now(), 0x1d0); l; l = in<void*>(l, 0), ++i) { const uint32_t id = in<uint32_t>(l, 0x200); if (id == before.layer) a = i; if (id == k.layer) b = i; }
        if (a >= 0 && b >= 0) {
            Step s;
            s.kind = Step::SELECT; s.value = {b - a};
            undone.clear();
            if (!taken.empty() && taken.back().step.kind == Step::SELECT) { taken.back().step.value[0] += b - a; if (!taken.back().step.value[0]) taken.pop_back(); }
            else taken.push_back({s, k.spot.place});
            show = true;
        }
    }
    if (k.layer == before.layer && k.spot.place >= before.spot.place) for (int i : {1, 2, 4, 5, 6, 7, 8}) if (k.value[i] != before.value[i] && action::known_property(i, k.value[i])) {
        const bool again = (k.spot.last != before.spot.last || k.spot.place == before.spot.place) && !taken.empty() && taken.back().step.kind == Step::PROPERTY && taken.back().step.id == i;     // the slider is still moving, or moved once more
        if (!again && k.spot.last == before.spot.last) continue;
        Step s;
        s.kind = Step::PROPERTY; s.id = i; s.value = {k.value[i]};
        if (again) { taken.back().step = s; taken.back().place = k.spot.place; } else { undone.clear(); taken.push_back({s, k.spot.place}); }
        show = true;
    }
    before = k;
    if (show) show_taken();
}

int64_t command(int id, void* from) {
    const auto run = call<int64_t(int, void*)>(at().dispatch);
    if (!now.recording || inside || !action::recordable(id) || !doc_now()) return run(id, from);
    look();
    const Spot was = spot();
    const int64_t r = run(id, from);
    Step s;
    s.id = id;
    if (filter_now()) { opened = s; opened.kind = Step::OWN; watching = true; }
    else if (action::quiet(id) || spot().last != was.last) add(s);
    return r;
}

std::string settings_of(void* object) {
    const int n = in<int>(object, 0x84);
    if (n <= 0 || n > 4096) return "";
    std::string b(size_t(n), 0);
    in<void (*)(void*, void*)>(object, 8)(in<void*>(object, 0x140), &b[0]);
    return b;
}
void closing(void* object, bool keep) {
    const bool mine = watching, listen = now.recording && !inside && object && keep;
    watching = false;
    Step s = opened;
    if (listen) {
        const std::string bytes = settings_of(object);
        char name[34] = {};
        memcpy(name, &in<char>(object, 0x8b), 33);
        s.bytes = bytes;
        if (!strncmp(name, "plugin.", 7)) {
            s = Step();
            s.kind = Step::FILTER;
            const size_t n = strlen(name);
            if (!strcmp(name + n - 2, ".l")) { name[n - 2] = 0; s.kind = Step::RELIVE; }
            s.filter = name;
            s.value.resize(bytes.size() / sizeof(int));
            memcpy(s.value.data(), bytes.data(), s.value.size() * sizeof(int));
        } else if (!mine) s.bytes.clear();
    }
    call<void(void*, bool)>(how().close)(object, keep);
    if (!listen) return;
    if (s.kind == Step::OWN) { if (!s.bytes.empty()) add(s); return; }
    if (!action::usable(filters::filter(filters::find(s.filter.c_str())))) { tell(L"液化、颜色查找和渐变预设录不进动作"); return; }
    if (s.kind == Step::RELIVE && !taken.empty() && taken.back().step.kind == Step::LIVE && taken.back().step.filter == s.filter) { taken.back().step.value = s.value; show_taken(); return; }
    add(s);
}

// ---- playing
Action playing;
size_t step_at;
bool half, pressed;                     // a filter is open, its settings are still to be given; OK was pressed
uint32_t last_was;
void* played_doc;
Spot play_from;
struct { void* list; uint32_t place, last; } can_undo;

void finish(const std::wstring& note) {
    if (half && filter_now()) SendMessageW(bridge::find_main_window(), WM_COMMAND, IDCANCEL, 0);
    half = false;
    const Spot s = spot();
    {
        std::lock_guard<std::mutex> hold(lock);
        now.playing = false;
        now.step = -1;
        now.note = note;
        now.can_undo = s.list && s.list == play_from.list && s.place > play_from.place;
    }
    can_undo = {s.list, play_from.place, s.last};
    changed_();
}
void run_work(uintptr_t runner, uintptr_t work, void* arg) { call<int(void (*)(void*), void*, void*)>(runner)(call<void(void*)>(work), doc_now(), arg); }
bool go_to(int down) {
    void* now_ = in<void*>(doc_now(), 0x230);
    std::vector<void*> l;
    int me = -1;
    for (void* p = in<void*>(doc_now(), 0x1d0); p; p = in<void*>(p, 0)) { if (p == now_) me = int(l.size()); l.push_back(p); }
    if (me < 0 || me + down < 0 || me + down >= int(l.size())) return false;
    int arg[2] = {in<int>(l[size_t(me + down)], 0x200), 0};
    run_work(at().quiet_run, at().go_to, arg);
    return true;
}
bool same_filter(void* f, const Step& s) {
    char name[34] = {};
    memcpy(name, &in<char>(f, 0x8b), 33);
    return s.kind == Step::OWN ? strncmp(name, "plugin.", 7) != 0 : s.filter == name;
}
// OK in its dialog, with the settings of the step in place of what the sliders say.
bool fill(const Step& s) {
    void* f = filter_now();
    const std::string bytes = s.kind == Step::OWN ? s.bytes : std::string(reinterpret_cast<const char*>(s.value.data()), s.value.size() * sizeof(int));
    char* to = f ? static_cast<char*>(in<void*>(f, 0x148)) : nullptr;
    if (!to || !same_filter(f, s) || in<int>(f, 0x84) != int(bytes.size())) return false;
    memcpy(to + 0x11, bytes.data(), bytes.size());
    half = false;
    pressed = true;
    SendMessageW(bridge::find_main_window(), WM_COMMAND, IDOK, 0);      // what the button does: SAI2 also leaves its filter mode
    return true;
}
bool carry_out(const Step& s) {
    const uint32_t was = last_was = spot().last;       // SAI2 opens the entry of a filter together with its dialog
    switch (s.kind) {
    case Step::COMMAND:
        call<int64_t(int, void*)>(at().dispatch)(s.id, nullptr);
        return spot().last != was || action::quiet(s.id) || action::may_do_nothing(s.id);
    case Step::OWN: call<int64_t(int, void*)>(at().dispatch)(s.id, nullptr); return half = filter_now() != nullptr;
    case Step::FILTER: return half = filter_host::open(filters::find(s.filter.c_str())) == filter_host::OPENED;
    case Step::PROPERTY: { int arg[4] = {0, 0, s.id, s.value[0]}; run_work(sai::host->edits.run, at().set_property, arg); return true; }
    case Step::SELECT: return go_to(s.value[0]);
    case Step::STAMP: return edits::stamp_visible();
    case Step::LIVE: return live::add(filters::find(s.filter.c_str()), s.value.empty() ? nullptr : s.value.data());
    case Step::RELIVE: return live::set(filters::find(s.filter.c_str()), s.value.data());
    default: return false;
    }
}
void go_on() {
    if (doc_now() != played_doc) { half = false; finish(L"画布换了，停下了"); return; }
    const auto failed = [] { finish(L"停在第 " + std::to_wstring(step_at) + L" 步，它没做成：" + describe(playing.steps[step_at - 1])); };
    if (half) { if (!fill(playing.steps[step_at - 1])) failed(); return; }
    if (!idle()) return;            // SAI2 asks something, or is not done yet
    if (pressed) { pressed = false; if (spot().last == last_was) { failed(); return; } }
    while (step_at < playing.steps.size() && !playing.steps[step_at].on) ++step_at;
    if (step_at >= playing.steps.size()) { finish(L"做完了：" + playing.name); return; }
    { std::lock_guard<std::mutex> hold(lock); now.step = int(step_at); }
    changed_();
    if (!carry_out(playing.steps[step_at++])) failed();
}

void CALLBACK on_time(HWND, UINT, UINT_PTR, DWORD) {
    if (!now.playing && !now.recording) { KillTimer(nullptr, timer); timer = 0; return; }
    if (inside) return;
    if (now.playing) { inside = true; go_on(); inside = false; }
    else look();
}

void clock() { if (!timer) timer = SetTimer(nullptr, 0, 40, on_time); }     // only while there is something to do

void begin_play(int which, int from = 0) {
    if (now.playing || now.recording || inside) return;
    if (!idle()) { tell(doc_now() ? L"SAI2 正忙，等它完了再播放" : L"先打开一张画布"); return; }
    {
        std::lock_guard<std::mutex> hold(lock);
        if (which < 0 || size_t(which) >= list.size()) return;
        playing = list[size_t(which)];
        now = {false, true, false, which, -1, L""};
    }
    clock();
    step_at = size_t(from);
    half = pressed = false;
    played_doc = doc_now();
    play_from = spot();
    changed_();
}

LRESULT CALLBACK on_key(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && !(l & (1u << 31)) && keys_on && w != VK_SHIFT && w != VK_CONTROL && w != VK_MENU) {
        const int key = int(w & 0xff) | (GetKeyState(VK_SHIFT) < 0 ? 0x100 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 0x200 : 0) | (GetKeyState(VK_MENU) < 0 ? 0x400 : 0);
        int found = -1;
        { std::lock_guard<std::mutex> hold(lock); for (size_t i = 0; i < list.size(); ++i) if (list[i].key == key) { found = int(i); break; } }
        wchar_t cls[32] = L"";
        if (found >= 0) GetClassNameW(GetFocus(), cls, 32);
        if (found >= 0 && !wcsstr(cls, L"Edit") && !wcsstr(cls, L"EDIT")) {
            if (!(l & (1 << 30)) && code == HC_ACTION) bridge::post([found] { begin_play(found); });       // not while the key repeats
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
}  // namespace

bool ready() { return ready_; }

void start(std::function<void()> changed) {
    changed_ = std::move(changed);
    std::string t;
    if (store::read_file(file(), &t)) {
        const wchar_t* wrong = action::parse(t, &list);
        if (wrong) { CopyFileW(file().c_str(), (file() + L".damaged").c_str(), FALSE); store::log(L"动作文件读不了：%ls", wrong); }
    }
    const DWORD tid = GetWindowThreadProcessId(bridge::find_main_window(), nullptr);
    bridge::run([] {
        ready_ = patch::redirect(at().dispatch_sites, 27, at().dispatch, &command) && patch::redirect(&at().close_site, 1, how().close, &closing);
        if (!ready_) store::log(L"动作：SAI2 里的位置对不上，录制和播放没有启用");
    });
    if (ready_) key_hook = SetWindowsHookExW(WH_KEYBOARD, on_key, g_module, tid);
}
void stop() {
    if (now.playing) finish(L"");
    if (key_hook) UnhookWindowsHookEx(key_hook);
    key_hook = nullptr;
    if (timer) KillTimer(nullptr, timer);
    timer = 0;
    now.recording = false;
}

std::vector<Action> all() { std::lock_guard<std::mutex> hold(lock); return list; }
void save() { std::string t; { std::lock_guard<std::mutex> hold(lock); t = action::text(list); } if (!store::folder().empty()) store::write_file(file(), t); }
void set(const std::vector<Action>& l) { { std::lock_guard<std::mutex> hold(lock); list = l; } save(); changed_(); }
State state() { std::lock_guard<std::mutex> hold(lock); return now; }
void keys(bool on) { keys_on = on; }

bool run(const Step& s) {
    if (now.playing || inside) return false;
    if (now.recording) look();
    const uint32_t was = spot().last;
    if (!carry_out(s)) { half = false; return false; }
    half = false;
    if (!now.recording || spot().last == was || s.kind == Step::FILTER) return true;
    Step done = s;
    if (s.kind == Step::LIVE && s.value.empty()) {          // what it starts with; its dialog changes that
        int f;
        done.value.resize(size_t(filters::ALL));
        if (!live::now(&f, done.value.data())) return true;
    }
    add(done);
    return true;
}

void record(int which) {
    bridge::post([which] {
        if (now.playing) return;
        if (which < 0) {
            if (!now.recording) return;
            look();
            { std::lock_guard<std::mutex> hold(lock); now.recording = false; now.which = -1; now.note = L"录了 " + std::to_wstring(taken.size()) + L" 步"; }
            save();
            changed_();
            return;
        }
        if (now.recording) return;
        if (!doc_now()) { tell(L"先打开一张画布"); return; }
        {
            std::lock_guard<std::mutex> hold(lock);
            if (size_t(which) >= list.size()) return;
            kept = list[size_t(which)].steps.size();
            now = {true, false, false, which, -1, L"正在录：去 SAI2 里照常操作。画笔笔画不录"};
        }
        clock();
        taken.clear();
        undone.clear();
        have_before = watching = false;
        look();
        changed_();
    });
}
void play(int which, int from) { bridge::post([=] { begin_play(which, from); }); }
void halt() { bridge::post([] { if (now.playing) finish(L"停下了"); }); }

void undo_last() {
    bridge::post([] {
        if (now.playing || now.recording || !idle()) return;
        inside = true;
        const Spot s = spot();
        if (s.list == can_undo.list && s.last == can_undo.last) for (int i = 0; i < 2000 && spot().place > can_undo.place; ++i) {
            const uint32_t was = spot().place;
            call<int64_t(int, void*)>(at().dispatch)(0x200d5, nullptr);
            if (spot().place >= was) break;
        }
        inside = false;
        { std::lock_guard<std::mutex> hold(lock); now.can_undo = false; now.note = L"撤销了刚才那一遍"; }
        changed_();
    });
}

std::wstring plain(std::wstring s) {
    s = s.substr(0, s.find_first_of(L"（(:："));
    while (!s.empty() && s.back() == L' ') s.pop_back();
    return s;
}
std::wstring describe(const Step& s) {
    auto sai_text = [](int id) {
        const wchar_t* t = call<const wchar_t*(int)>(at().text)(id);
        std::wstring w = t ? t : L"";
        for (size_t i; (i = w.find(L" ...")) != std::wstring::npos;) w.erase(i, 4);
        return w.empty() ? L"#" + std::to_wstring(id) : w;
    };
    auto of_filter = [&](const wchar_t* head) {
        const filters::Filter& f = filters::filter(filters::find(s.filter.c_str()));
        std::wstring w = f.title, v;
        for (int i = 0; i < f.count; ++i) {
            v += (i ? L"，" : L"　") + plain(f.slider[i].label) + L" " + std::to_wstring(s.value[size_t(i)]);
        }
        return head + w + v;
    };
    switch (s.kind) {
    case Step::COMMAND: return sai_text(s.id) + (action::asks(s.id) ? L"（会停下来问）" : L"");
    case Step::OWN: return sai_text(s.id) + L"（SAI2 自带）";
    case Step::FILTER: return of_filter(L"");
    case Step::LIVE: return of_filter(L"新建可再编辑图层：");
    case Step::RELIVE: return of_filter(L"修改可再编辑图层：");
    case Step::STAMP: return L"盖印可见图层";
    case Step::SELECT: return s.value[0] > 0 ? L"选下面第 " + std::to_wstring(s.value[0]) + L" 个图层" : L"选上面第 " + std::to_wstring(-s.value[0]) + L" 个图层";
    case Step::PROPERTY: {
        const int v = s.value[0];
        if (s.id == action::OPACITY) return L"不透明度 " + std::to_wstring(v) + L"%";
        if (s.id == action::MODE) return L"混合模式：" + sai_text(sai::at<int>(at().mode_names + 4 * uintptr_t(v)));
        const wchar_t* const what[] = {L"剪贴蒙版", L"锁定透明像素", L"锁定图像像素", L"锁定位置", L"锁定全部"};
        return std::wstring(v ? L"打开" : L"关掉") + what[s.id - action::CLIP];
    }
    default: return L"?";
    }
}
}  // namespace actions
