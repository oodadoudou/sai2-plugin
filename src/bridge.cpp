#include "bridge.h"
#include <atomic>
#include <memory>

extern HMODULE g_module;

namespace bridge {
namespace {

constexpr UINT WM_WORK = WM_APP + 1, WM_QUIT_BRIDGE = WM_APP + 2;
std::atomic<HWND> window{nullptr};
HANDLE ready;
const wchar_t CLASS[] = L"Sai2ThemePluginBridge";

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_WORK) {
        std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(l));
        (*f)();
        return 0;
    }
    if (m == WM_QUIT_BRIDGE) { DestroyWindow(h); UnregisterClassW(CLASS, g_module); return 0; }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK on_message(int code, WPARAM w, LPARAM l) {
    if (!window.load()) {
        WNDCLASSW c{};
        c.lpfnWndProc = proc; c.hInstance = g_module; c.lpszClassName = CLASS;
        RegisterClassW(&c);
        window = CreateWindowExW(0, CLASS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_module, nullptr);
        SetEvent(ready);
    }
    return CallNextHookEx(nullptr, code, w, l);
}

BOOL CALLBACK pick(HWND h, LPARAM out) {
    DWORD pid = 0;
    wchar_t cls[32];
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    if (!GetClassNameW(h, cls, 32) || wcscmp(cls, L"sflRootWindow")) return TRUE;
    // Message boxes at start-up are root windows too; only the main one can be resized.
    if (!(GetWindowLongW(h, GWL_STYLE) & WS_MAXIMIZEBOX)) return TRUE;
    *reinterpret_cast<HWND*>(out) = h;
    return FALSE;
}

}  // namespace

HWND find_main_window() {
    HWND h = nullptr;
    EnumWindows(pick, reinterpret_cast<LPARAM>(&h));
    return h;
}

bool open(HWND main_window) {
    const DWORD tid = GetWindowThreadProcessId(main_window, nullptr);
    ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HHOOK hook = SetWindowsHookExW(WH_GETMESSAGE, on_message, g_module, tid);
    if (!hook) return false;
    for (int i = 0; i < 100 && !window.load(); ++i) {
        PostMessageW(main_window, WM_NULL, 0, 0);
        WaitForSingleObject(ready, 100);
    }
    UnhookWindowsHookEx(hook);
    return window.load() != nullptr;
}

void post(std::function<void()> work) {
    auto* f = new std::function<void()>(std::move(work));
    if (!PostMessageW(window, WM_WORK, 0, reinterpret_cast<LPARAM>(f))) delete f;
}

bool run(std::function<void()> work, DWORD timeout_ms) {
    struct Done { HANDLE e = CreateEventW(nullptr, TRUE, FALSE, nullptr); ~Done() { CloseHandle(e); } };
    auto done = std::make_shared<Done>();
    post([work, done] { work(); SetEvent(done->e); });
    return WaitForSingleObject(done->e, timeout_ms) == WAIT_OBJECT_0;
}

void close() {
    if (HWND h = window.exchange(nullptr)) SendMessageTimeoutW(h, WM_QUIT_BRIDGE, 0, 0, SMTO_NORMAL, 5000, nullptr);
}

}  // namespace bridge
