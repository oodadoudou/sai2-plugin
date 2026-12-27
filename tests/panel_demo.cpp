// The panel by itself, without SAI2: for looking at it and for tools/panel_test.py.
#include <windows.h>
#include <stdio.h>
#include "../src/panel.h"
#include "../src/tools.h"
#include "tables.inc"
int WINAPI wWinMain(HINSTANCE i, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Settings s = store::load();
    panel::Host h;
    h.apply = [](const Settings& d) { store::log(L"apply %ls lock=%d font=%ls", d.slot[0].name.c_str(), d.lock, d.font.c_str()); };
    h.scheme = [] { return 0; };
    h.official = [](int b) { return b ? DARK_TABLE : LIGHT_TABLE; };
    static ToolSettings t = store::load_tools();
    tools::Host look;
    look.look = [](int role) { theme::Theme plain; return theme::color_of(plain, role, LIGHT_TABLE); };
    tools::init(i, look, &t);
    h.tools = &t;
    h.tools_changed = [] { store::save_tools(t); };
    panel::open(nullptr, i, h, &s);
    MSG m;
    while (panel::window() && GetMessageW(&m, nullptr, 0, 0) > 0)
        if (!IsDialogMessageW(panel::window(), &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
}
