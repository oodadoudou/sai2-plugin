#include "form.h"
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>
#include "core/action.h"
#include "tools_ui.h"

namespace form {
namespace {
const wchar_t CLASS[] = L"Sai2PluginForm";
constexpr int FIRST = 100, HINT = 99;
struct State {
    std::vector<Field>* fields = nullptr;
    std::function<std::wstring(const std::vector<Field>&)> hint;
    std::vector<HWND> box;
    HWND note = nullptr;
    int* key = nullptr;
    int got = 0;
    bool ok = false, ready = false;
};

std::wstring text_of(HWND h) {
    std::wstring s(size_t(GetWindowTextLengthW(h)) + 1, 0);
    s.resize(size_t(GetWindowTextW(h, &s[0], int(s.size()))));
    return s;
}
std::vector<Field> typed(const State& s) {
    std::vector<Field> f = *s.fields;
    for (size_t i = 0; i < f.size(); ++i) f[i].value = text_of(s.box[i]);
    return f;
}
bool take(State& s, HWND h) {
    std::vector<Field> f = typed(s);
    for (size_t i = 0; i < f.size(); ++i) {
        std::wstring& v = f[i].value;
        while (!v.empty() && iswspace(v.back())) v.pop_back();
        while (!v.empty() && iswspace(v.front())) v.erase(0, 1);
        wchar_t* end = nullptr;
        const long n = wcstol(v.c_str(), &end, 10);
        const bool good = f[i].number ? !v.empty() && !*end && n >= f[i].min && n <= f[i].max : f[i].choice.size() || f[i].may_be_empty || !v.empty();
        if (good) continue;
        if (f[i].number) say(h, L"请改一下", f[i].label + L"：填 " + std::to_wstring(f[i].min) + L" 到 " + std::to_wstring(f[i].max) + L" 之间的整数。");
        else MessageBeep(MB_ICONWARNING);
        SetFocus(s.box[i]);
        SendMessageW(s.box[i], EM_SETSEL, 0, -1);
        return false;
    }
    *s.fields = f;
    return true;
}
void refresh(State& s) { if (s.ready && s.hint && s.note) SetWindowTextW(s.note, s.hint(typed(s)).c_str()); }

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m) {
    case WM_NCCREATE: SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams)); break;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) { if (s->key || take(*s, h)) { s->ok = true; if (s->key) *s->key = s->got; DestroyWindow(h); } return 0; }
        if (LOWORD(w) == IDCANCEL) { DestroyWindow(h); return 0; }
        if (LOWORD(w) >= FIRST && (HIWORD(w) == EN_CHANGE || HIWORD(w) == CBN_SELCHANGE)) { PostMessageW(h, WM_APP, 0, 0); return 0; }
        break;
    case WM_APP: refresh(*s); return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_CTLCOLORSTATIC: SetBkMode(HDC(w), TRANSPARENT); return LRESULT(GetSysColorBrush(COLOR_BTNFACE));
    }
    return DefWindowProcW(h, m, w, l);
}

bool show(HWND owner, const std::wstring& title, State& s) {
    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.hInstance = tools::module_;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    c.lpszClassName = CLASS;
    RegisterClassW(&c);
    const int dpi = tools::window_dpi(owner), rows = s.fields ? int(s.fields->size()) : 0, note = s.key ? 60 : s.hint ? 96 : 0;
    auto px = [&](int v) { return MulDiv(v, dpi, 96); };
    size_t widest = 0;
    if (s.fields) for (auto& f : *s.fields) widest = std::max(widest, f.label.size());
    const int label = std::min(200, std::max(70, int(widest) * 13 + 12)), width = s.fields && std::all_of(s.fields->begin(), s.fields->end(), [](const Field& f) { return f.number; }) ? label + 170 : label + 330;
    const int high = 16 + rows * 38 + note + 52;
    RECT r{0, 0, px(width), px(high)}, o;
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectExForDpi(&r, style, FALSE, WS_EX_DLGMODALFRAME, UINT(dpi));
    GetWindowRect(owner, &o);
    const int w = r.right - r.left, hh = r.bottom - r.top;
    MONITORINFO mi{sizeof mi, {}, {}, 0};
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi);
    const int x = std::max(int(mi.rcWork.left), std::min(int(o.left + o.right - w) / 2, int(mi.rcWork.right) - w)), y = std::max(int(mi.rcWork.top), std::min(int(o.top + o.bottom - hh) / 2, int(mi.rcWork.bottom) - hh));
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, CLASS, title.c_str(), style, x, y, w, hh, owner, nullptr, tools::module_, &s);
    if (!h) return false;
    HFONT font = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    auto add = [&](const wchar_t* cls, const std::wstring& t, DWORD st, int id, int cx, int cy, int cw, int ch) {
        HWND e = CreateWindowExW(wcscmp(cls, L"EDIT") ? 0 : WS_EX_CLIENTEDGE, cls, t.c_str(), WS_CHILD | WS_VISIBLE | st, px(cx), px(cy), px(cw), px(ch), h, HMENU(INT_PTR(id)), tools::module_, nullptr);
        SendMessageW(e, WM_SETFONT, WPARAM(font), TRUE);
        return e;
    };
    int at = 16;
    if (s.fields) for (int i = 0; i < rows; ++i, at += 38) {
        const Field& f = (*s.fields)[size_t(i)];
        add(L"STATIC", f.label, SS_CENTERIMAGE, 0, 16, at, label - 8, 28);
        if (f.choice.empty()) {
            s.box.push_back(add(L"EDIT", f.value, WS_TABSTOP | ES_AUTOHSCROLL, FIRST + i, 16 + label, at, width - label - 32, 28));
            SendMessageW(s.box.back(), EM_LIMITTEXT, f.number ? 8 : 200, 0);
        } else {
            HWND b = add(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, FIRST + i, 16 + label, at, width - label - 32, 320);
            for (auto& t : f.choice) SendMessageW(b, CB_ADDSTRING, 0, LPARAM(t.c_str()));
            SendMessageW(b, CB_SETCURSEL, SendMessageW(b, CB_FINDSTRINGEXACT, WPARAM(-1), LPARAM(f.value.c_str())), 0);
            s.box.push_back(b);
        }
    }
    if (note) s.note = add(L"STATIC", L"", SS_NOPREFIX | (s.key ? SS_CENTER : 0), HINT, 16, at, width - 32, note - 4);
    HWND yes = add(L"BUTTON", L"确定", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, width - 188, high - 44, 82, 30);
    add(L"BUTTON", L"取消", WS_TABSTOP, IDCANCEL, width - 98, high - 44, 82, 30);
    if (!s.box.empty()) SendMessageW(s.box[0], EM_SETSEL, 0, -1);
    s.ready = true;
    refresh(s);
    const auto spell = [&] { SetWindowTextW(s.note, (L"按下想用的键，可以带 Ctrl、Alt、Shift。\n" + (s.got ? L"现在是：" + action::key_name(s.got) : std::wstring(L"现在没有快捷键（退格键：清掉）"))).c_str()); };
    if (s.key) { s.got = *s.key; spell(); }
    EnableWindow(owner, FALSE);
    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    SetFocus(s.box.empty() ? yes : s.box[0]);
    MSG m;
    while (IsWindow(h) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (s.key && (m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN) && (m.hwnd == h || IsChild(h, m.hwnd))) {
            const int k = int(m.wParam);
            if (k == VK_ESCAPE || k == VK_RETURN) { SendMessageW(h, WM_COMMAND, k == VK_ESCAPE ? IDCANCEL : IDOK, 0); continue; }
            if (k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU || k == VK_LWIN || k == VK_RWIN || k == VK_PROCESSKEY) continue;
            s.got = k == VK_BACK ? 0 : (k & 0xff) | (GetKeyState(VK_SHIFT) < 0 ? 0x100 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 0x200 : 0) | (GetKeyState(VK_MENU) < 0 ? 0x400 : 0);
            spell();
            continue;
        }
        if (!IsDialogMessageW(h, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    DeleteObject(font);
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return s.ok;
}
}  // namespace

bool ask(HWND owner, const std::wstring& title, std::vector<Field>* fields, std::function<std::wstring(const std::vector<Field>&)> hint) {
    State s;
    s.fields = fields;
    s.hint = std::move(hint);
    return show(owner, title, s);
}
bool ask_key(HWND owner, const std::wstring& title, int* key) {
    State s;
    s.key = key;
    return show(owner, title, s);
}

namespace {
bool dialog(HWND owner, bool save, bool many, const wchar_t* title, const wchar_t* kinds, const wchar_t* ending, std::wstring* b) {
    std::wstring name = b->substr(0, 200);
    b->assign(many ? 60000 : 2000, 0);
    for (size_t i = 0; i < name.size(); ++i) (*b)[i] = wcschr(L"<>:\"/\\|?*", name[i]) ? L'_' : name[i];
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = owner;
    o.lpstrFilter = kinds;
    o.lpstrFile = &(*b)[0];
    o.nMaxFile = DWORD(b->size());
    o.lpstrTitle = title;
    o.lpstrDefExt = ending;
    wchar_t start[MAX_PATH] = L"";          // the first time only: Windows remembers where the last file went. Without it: System32.
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, 0, start))) o.lpstrInitialDir = start;
    o.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST) | (many ? OFN_ALLOWMULTISELECT : 0);
    return save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o);
}
}  // namespace
bool file(HWND owner, bool save, const wchar_t* title, const wchar_t* kinds, const wchar_t* ending, std::wstring* path) {
    std::wstring b = *path;
    if (!dialog(owner, save, false, title, kinds, ending, &b)) return false;
    *path = b.c_str();
    return true;
}
bool files(HWND owner, const wchar_t* title, const wchar_t* kinds, std::vector<std::wstring>* paths) {
    std::wstring b;
    if (!dialog(owner, false, true, title, kinds, nullptr, &b)) return false;
    const std::wstring first = b.c_str();
    paths->clear();
    for (const wchar_t* p = b.c_str() + first.size() + 1; *p; p += wcslen(p) + 1) paths->push_back(first + L"\\" + p);
    if (paths->empty()) paths->push_back(first);
    return true;
}
bool folder(HWND owner, const wchar_t* title, std::wstring* path) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool ok = false;
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, reinterpret_cast<void**>(&d)))) {
        IShellItem* i = nullptr;
        wchar_t* p = nullptr;
        d->SetTitle(title);
        d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
        if (SUCCEEDED(d->Show(owner)) && SUCCEEDED(d->GetResult(&i)) && SUCCEEDED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) { *path = p; ok = true; CoTaskMemFree(p); }
        if (i) i->Release();
        d->Release();
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return ok;
}
int say(HWND owner, const std::wstring& title, const std::wstring& text, UINT flags) { return MessageBoxW(owner, text.c_str(), title.c_str(), flags); }
void close() { UnregisterClassW(CLASS, tools::module_); }
}  // namespace form
