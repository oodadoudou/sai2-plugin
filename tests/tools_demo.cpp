// The colour window and grey previews without SAI2: for looking at them and for tools/tools_test.py.
#include <windows.h>
#include <stdio.h>
#include "../src/store.h"
#include "../src/tools.h"
#include "tables.inc"
static uint32_t current = 0x878ac2;
static int base = 1, spots;
static HWND canvas;
static LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r);
        FillRect(dc, &r, HBRUSH(GetStockObject(WHITE_BRUSH)));
        static const uint32_t C[8] = {0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0x00ffff, 0xff00ff, 0x878ac2, 0x808080};
        for (int i = 0; i < 8; ++i) { RECT q{r.right * i / 8, r.bottom / 4, r.right * (i + 1) / 8, r.bottom * 3 / 4}; HBRUSH b = CreateSolidBrush(RGB(C[i] >> 16, C[i] >> 8 & 255, C[i] & 255)); FillRect(dc, &q, b); DeleteObject(b); }
        for (int i = 0; i < spots; ++i) { RECT q{37 + i * 61, 13 + i * 29, 60 + i * 61, 31 + i * 29}; HBRUSH b = CreateSolidBrush(RGB(200 - i * 20, 40 + i * 18, 90)); FillRect(dc, &q, b); DeleteObject(b); }
        EndPaint(h, &ps); return 0;
    }
    if (m == WM_DESTROY && !GetParent(h)) PostQuitMessage(0);
    if (m == WM_APP + 1) return LRESULT(current);                       // what "SAI2" draws with
    if (m == WM_APP + 2) { current = uint32_t(w); return 0; }
    if (m == WM_APP + 3) { if (w == 1) tools::toggle_picker(); if (w == 2) tools::toggle_gray(); if (w == 3) tools::toggle_overlay(); return 0; }
    if (m == WM_APP + 5) { const RECT q{37 + spots * 61, 13 + spots * 29, 60 + spots * 61, 31 + spots * 29}; ++spots; InvalidateRect(canvas, &q, FALSE); return 0; }     // one more small change
    if (m == WM_APP + 4) { base = int(w); tools::look_changed(); return 0; }
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE i, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW c{}; c.lpfnWndProc = canvas_proc; c.hInstance = i; c.lpszClassName = L"ToolsDemo"; RegisterClassW(&c);
    static HWND top = CreateWindowExW(WS_EX_NOACTIVATE, L"ToolsDemo", L"tools demo", WS_OVERLAPPEDWINDOW, 60, 60, 900, 600, nullptr, nullptr, i, nullptr);
    canvas = CreateWindowExW(0, L"ToolsDemo", L"", WS_CHILD | WS_VISIBLE, 20, 20, 640, 400, top, nullptr, i, nullptr);
    wchar_t other[32];      // watch a window of another program instead: for measuring on the real SAI2
    if (GetEnvironmentVariableW(L"DEMO_CANVAS", other, 32)) canvas = HWND(INT_PTR(_wtoi64(other)));
    ShowWindow(top, SW_SHOWNOACTIVATE);
    static ToolSettings s = store::load_tools();
    tools::Host h;
    h.owner = top; h.color = [] { return current; }; h.second = [] { return 0xf7d117u; }; h.set_color = [](uint32_t v) { current = v; };
    h.look = [](int role) { theme::Theme t; return theme::color_of(t, role, base ? DARK_TABLE : LIGHT_TABLE); };
    h.canvas = [] { return canvas; };
    tools::init(i, h, &s);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
}
