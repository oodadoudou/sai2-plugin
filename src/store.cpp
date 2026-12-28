#include "store.h"
#include <stdarg.h>
#include <stdio.h>
#include <algorithm>

namespace store {
namespace {

std::wstring preset_folder() {
    const std::wstring f = folder();
    if (f.empty()) return f;
    CreateDirectoryW((f + L"\\presets").c_str(), nullptr);
    return f + L"\\presets";
}

struct File { std::wstring path; theme::Theme theme; };
std::vector<File> preset_files() {
    std::vector<File> out;
    const std::wstring dir = preset_folder();
    WIN32_FIND_DATAW d;
    HANDLE h = dir.empty() ? INVALID_HANDLE_VALUE : FindFirstFileW((dir + L"\\*.saitheme").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        File f;
        std::string text;
        std::wstring error;
        f.path = dir + L"\\" + d.cFileName;
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && read_file(f.path, &text) && theme::parse(text, &f.theme, &error)) out.push_back(f);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    return out;
}

std::string line_value(const std::string& text, const char* key) {
    const std::string want = std::string("\n") + key + "=";
    const std::string all = "\n" + text;
    const size_t a = all.find(want);
    if (a == std::string::npos) return "";
    const size_t b = all.find('\n', a + 1);
    std::string v = all.substr(a + want.size(), b == std::string::npos ? b : b - a - want.size());
    while (!v.empty() && v.back() == '\r') v.pop_back();
    return v;
}

}  // namespace

std::wstring folder() {
    static const std::wstring f = [] {
        // From the environment: this runs while SAI2 is still loading, too early for shell functions.
        std::wstring r;
        wchar_t p[1024];
#ifdef PLUGIN_DEV
        const DWORD n = GetEnvironmentVariableW(L"TEMP", p, 1024);   // tests never touch the real settings
#else
        const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", p, 1024);
#endif
        if (n && n < 1024) r = std::wstring(p) + L"\\SAI2-Theme-Plugin";
        if (!r.empty() && !CreateDirectoryW(r.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) r.clear();
        return r;
    }();
    return f;
}

bool read_file(const std::wstring& path, std::string* out, long long most) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n;
    bool ok = GetFileSizeEx(h, &n) && n.QuadPart <= most;
    DWORD got = 0;
    if (ok) {
        out->resize(size_t(n.QuadPart));
        ok = ReadFile(h, &(*out)[0], DWORD(out->size()), &got, nullptr) && got == out->size();
    }
    CloseHandle(h);
    return ok;
}

bool write_file(const std::wstring& path, const std::string& data) {
    const std::wstring temp = path + L".tmp";
    HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = WriteFile(h, data.data(), DWORD(data.size()), &put, nullptr) && put == data.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (ok && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(temp.c_str());
    return false;
}

Settings load() {
    Settings s;
    s.slot[1].base = 1;
    s.slot[0].name = theme::builtin()[0].name;
    s.slot[1].name = theme::builtin()[1].name;
    const std::wstring dir = folder();
    std::string text;
    std::wstring error;
    if (dir.empty()) return s;
    if (read_file(dir + L"\\settings.ini", &text)) {
        s.theme_on = line_value(text, "theme") != "0";
        s.font_on = line_value(text, "font_on") != "0";
        s.lock = line_value(text, "lock") != "0";
        s.font = theme::wide(line_value(text, "font"));
    } else {
        s.lock = false;     // first start: exactly what SAI2 shows by itself
    }
    for (int i = 0; i < 2; ++i) {
        theme::Theme t;
        if (read_file(dir + (i ? L"\\current-dark.saitheme" : L"\\current-light.saitheme"), &text) && theme::parse(text, &t, &error)) s.slot[i] = t;
    }
    return s;
}

bool save(const Settings& s) {
    const std::wstring dir = folder();
    if (dir.empty()) return false;
    const std::string text = std::string("theme=") + (s.theme_on ? "1" : "0") + "\nfont_on=" + (s.font_on ? "1" : "0") + "\nlock=" + (s.lock ? "1" : "0") +
                             "\nfont=" + theme::utf8(s.font) + "\n";
    bool ok = write_file(dir + L"\\current-light.saitheme", theme::serialize(s.slot[0]));
    ok &= write_file(dir + L"\\current-dark.saitheme", theme::serialize(s.slot[1]));
    ok &= write_file(dir + L"\\settings.ini", text);
    return ok;
}

ToolSettings load_tools() {
    ToolSettings s;
    std::string text;
    if (folder().empty() || !read_file(folder() + L"\\tools.ini", &text)) return s;
    auto number = [&](const char* key, int* out, int low, int high) {
        int v;
        if (sscanf(line_value(text, key).c_str(), "%d", &v) == 1 && v >= low && v <= high) *out = v;
    };
    auto rect = [&](const char* key, RECT* out) {
        int v[4];
        if (sscanf(line_value(text, key).c_str(), "%d,%d,%d,%d", v, v + 1, v + 2, v + 3) != 4) return;
        for (int i : v) if (i < -100000 || i > 100000) return;
        if (v[2] - v[0] >= 100 && v[3] - v[1] >= 100 && v[2] - v[0] < 10000 && v[3] - v[1] < 10000) *out = {v[0], v[1], v[2], v[3]};
    };
    s.picker_button = line_value(text, "picker_button") != "0";
    s.gray_button = line_value(text, "gray_button") != "0";
    s.filter_button = line_value(text, "filter_button") != "0";
    s.more_button = line_value(text, "more_button") != "0";
    s.mixing = line_value(text, "mixing") != "0";
    s.output_button = line_value(text, "output_button") != "0";
    s.reel_on = line_value(text, "reel_on") == "1";
    s.diary_strip = line_value(text, "diary_strip") != "0";
    s.tip_cursor = line_value(text, "tip_cursor") != "0";
    s.big_thumb = line_value(text, "big_thumb") != "0";
    s.snap_turn = line_value(text, "snap_turn") != "0";
    s.snap_move = line_value(text, "snap_move") == "1";
    s.solo = line_value(text, "solo") != "0";
    s.pick_unlocked = line_value(text, "pick_unlocked") == "1";
    s.erase_locked = line_value(text, "erase_locked") == "1";
    s.turn_frame = line_value(text, "turn_frame") != "0";
    number("wheel", &s.wheel, 0, 2);
    number("groups", &s.groups, 0, 7);
    number("mix_way", &s.mix_way, 0, 4);
    number("clay_style", &s.clay_style, 0, 4);
    number("clay_edge", &s.clay_edge, 0, 100);
    number("clay_soft", &s.clay_soft, 0, 100);
    number("clay_dark", &s.clay_dark, 0, 100);
    number("clay_mild", &s.clay_mild, 0, 100);
    number("clay_weight", &s.clay_weight, 0, 100);
    number("clay_inner", &s.clay_inner, 0, 100);
    number("clay_shade", &s.clay_shade, 0, 0xffffff);
    number("film_fps", &s.film_fps, 1, 30);
    number("film_mode", &s.film_mode, 0, 2);
    number("film_before", &s.film_before, 0, 3);
    number("film_after", &s.film_after, 0, 3);
    s.film_onion = line_value(text, "film_onion") != "0";
    s.film_alone = line_value(text, "film_alone") != "0";
    s.clay_ink = line_value(text, "clay_ink") == "1";
    number("clay_between", &s.clay_between, 0, 12);
    s.clay_ease = line_value(text, "clay_ease") != "0";
    s.clay_loop = line_value(text, "clay_loop") != "0";
    s.clay_camera = line_value(text, "clay_camera") == "1";
    s.clay_cast = line_value(text, "clay_cast") != "0";
    number("gray", &s.gray_how, 0, 1);
    rect("picker_place", &s.picker);
    rect("gray_place", &s.gray);
    rect("diary_place", &s.diary);
    rect("actions_place", &s.actions);
    rect("reels_place", &s.reels);
    rect("brushes_place", &s.brushes);
    number("reel_every", &s.reel_every, 1, 60);
    for (int i = 0; i < ToolSettings::SLOTS; ++i) rect(("window" + std::to_string(i) + "_place").c_str(), &s.place[i]);
    s.pen_sound = line_value(text, "pen_sound") == "1";
    number("pen_volume", &s.pen_volume, 5, 100);
    number("pen_kind", &s.pen_kind, 0, 3);
    return s;
}

bool save_tools(const ToolSettings& s) {
    if (folder().empty()) return false;
    char b[1400];
    snprintf(b, sizeof b, "picker_button=%d\ngray_button=%d\nfilter_button=%d\nwheel=%d\ngroups=%d\ngray=%d\npicker_place=%ld,%ld,%ld,%ld\ngray_place=%ld,%ld,%ld,%ld\ndiary_strip=%d\ntip_cursor=%d\nbig_thumb=%d\nsnap_turn=%d\npick_unlocked=%d\nerase_locked=%d\nturn_frame=%d\ndiary_place=%ld,%ld,%ld,%ld\n", s.picker_button, s.gray_button, s.filter_button, s.wheel, s.groups, s.gray_how,
             s.picker.left, s.picker.top, s.picker.right, s.picker.bottom, s.gray.left, s.gray.top, s.gray.right, s.gray.bottom, s.diary_strip, s.tip_cursor, s.big_thumb, s.snap_turn, s.pick_unlocked, s.erase_locked, s.turn_frame, s.diary.left, s.diary.top, s.diary.right, s.diary.bottom);
    std::string all = b;
    auto line = [&](const char* format, auto... v) { snprintf(b, sizeof b, format, v...); all += b; };
    line("more_button=%d\n", int(s.more_button));
    line("mixing=%d\nmix_way=%d\n", int(s.mixing), s.mix_way);
    line("clay_between=%d\nclay_ease=%d\nclay_loop=%d\nclay_camera=%d\n", s.clay_between, int(s.clay_ease), int(s.clay_loop), int(s.clay_camera));
    line("film_fps=%d\nfilm_mode=%d\nfilm_before=%d\nfilm_after=%d\nfilm_onion=%d\nfilm_alone=%d\n", s.film_fps, s.film_mode, s.film_before, s.film_after, int(s.film_onion), int(s.film_alone));
    line("clay_style=%d\nclay_edge=%d\nclay_soft=%d\nclay_dark=%d\nclay_weight=%d\nclay_inner=%d\nclay_shade=%d\nclay_ink=%d\nclay_cast=%d\nclay_mild=%d\n", s.clay_style, s.clay_edge, s.clay_soft, s.clay_dark, s.clay_weight, s.clay_inner, s.clay_shade, int(s.clay_ink), int(s.clay_cast), s.clay_mild);
    line("output_button=%d\n", int(s.output_button));
    line("reel_on=%d\nreel_every=%d\n", int(s.reel_on), s.reel_every);
    line("reels_place=%ld,%ld,%ld,%ld\n", s.reels.left, s.reels.top, s.reels.right, s.reels.bottom);
    line("brushes_place=%ld,%ld,%ld,%ld\n", s.brushes.left, s.brushes.top, s.brushes.right, s.brushes.bottom);
    line("actions_place=%ld,%ld,%ld,%ld\n", s.actions.left, s.actions.top, s.actions.right, s.actions.bottom);
    for (int i = 0; i < ToolSettings::SLOTS; ++i) line("window%d_place=%ld,%ld,%ld,%ld\n", i, s.place[i].left, s.place[i].top, s.place[i].right, s.place[i].bottom);
    line("snap_move=%d\nsolo=%d\n", int(s.snap_move), int(s.solo));
    line("pen_sound=%d\npen_volume=%d\npen_kind=%d\n", int(s.pen_sound), s.pen_volume, s.pen_kind);
    return write_file(folder() + L"\\tools.ini", all);
}

std::vector<theme::Theme> presets() {
    std::vector<theme::Theme> out;
    for (auto& f : preset_files()) out.push_back(f.theme);
    std::sort(out.begin(), out.end(), [](const theme::Theme& a, const theme::Theme& b) { return CompareStringEx(LOCALE_NAME_USER_DEFAULT, 0, a.name.c_str(), -1, b.name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN; });
    return out;
}

bool save_preset(const theme::Theme& t) {
    const std::wstring dir = preset_folder();
    if (dir.empty()) return false;
    for (auto& f : preset_files())
        if (f.theme.name == t.name) return write_file(f.path, theme::serialize(t));
    std::wstring stem;
    for (wchar_t c : t.name) stem += c < 32 || wcschr(L"<>:\"/\\|?*.", c) ? L'_' : c;
    stem = L"配色-" + stem;     // never a reserved device name
    for (int i = 1; i < 1000; ++i) {
        const std::wstring path = dir + L"\\" + stem + (i > 1 ? L" " + std::to_wstring(i) : L"") + L".saitheme";
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return write_file(path, theme::serialize(t));
    }
    return false;
}

bool delete_preset(const std::wstring& name) {
    bool ok = false;
    for (auto& f : preset_files())
        if (f.theme.name == name) ok |= DeleteFileW(f.path.c_str()) != 0;
    return ok;
}

void log(const wchar_t* format, ...) {
    const std::wstring dir = folder();
    if (dir.empty()) return;
    wchar_t line[700];
    va_list a;
    va_start(a, format);
    _vsnwprintf(line, 699, format, a);
    va_end(a);
    line[699] = 0;
    SYSTEMTIME t;
    GetLocalTime(&t);
    char stamp[40];
    snprintf(stamp, sizeof stamp, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    HANDLE h = CreateFileW((dir + L"\\plugin.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER n;
    if (GetFileSizeEx(h, &n) && n.QuadPart > 200000) {
        CloseHandle(h);
        MoveFileExW((dir + L"\\plugin.log").c_str(), (dir + L"\\plugin.old.log").c_str(), MOVEFILE_REPLACE_EXISTING);
        h = CreateFileW((dir + L"\\plugin.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
    }
    const std::string text = stamp + theme::utf8(line) + "\r\n";
    DWORD put;
    WriteFile(h, text.data(), DWORD(text.size()), &put, nullptr);
    CloseHandle(h);
}

bool mark_running() {
    const std::wstring p = folder() + L"\\running";
    const bool left = GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    return left;
}

void mark_stopped() { DeleteFileW((folder() + L"\\running").c_str()); }

}  // namespace store
