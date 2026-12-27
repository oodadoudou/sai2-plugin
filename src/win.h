#pragma once
// What the plugin's small windows have in common: place, buttons, drawing without flicker.
#include <functional>
#include <vector>
#include "icon.h"
#include "tools_ui.h"

namespace win {
namespace G = Gdiplus;

class Window {
public:
    Window(const wchar_t* cls, const wchar_t* title, int slot, int width, int height, int least_w, int least_h) : cls_(cls), title_(title), slot_(slot), w_(width), h_(height), lw_(least_w), lh_(least_h) { all().push_back(this); }
    virtual ~Window() {}
    void toggle();                      // on the plugin's thread, like everything here
    void show();                        // opens it, or brings it to the front
    void close(bool keep_place = true);
    bool is_open() const { return self != nullptr; }
    void again() { if (self) InvalidateRect(self, nullptr, FALSE); }
    void draw(tools::Buffer& b);        // for the screen, or a picture in a test
    static std::vector<Window*>& all();
    static void look_changed();
#ifdef PLUGIN_DEV
    bool click(const std::wstring& name) { for (const Button& b : buttons_) if ((b.name == name || b.label == name) && b.can) { const auto go = b.go; go(); again(); return true; } return false; }
#endif
    static void close_all();            // development builds: their classes too

protected:
    HWND self = nullptr;
    int px(int v) const { return MulDiv(v, tools::window_dpi(self), 96); }
    // Draws a button and remembers what it does.
    void button(G::Graphics& g, const RECT& r, const wchar_t* text, std::function<void()> go, bool on = false, bool can = true);
    // Buttons side by side; x moves on. Returns the right end.
    int row(G::Graphics& g, int x, int y, const wchar_t* text, std::function<void()> go, bool on = false, bool can = true);
    void button(G::Graphics& g, const RECT& r, icon::Id id, const wchar_t* name, std::function<void()> go, bool on = false, bool can = true);
    int row(G::Graphics& g, int x, int y, icon::Id id, const wchar_t* name, std::function<void()> go, bool on = false, bool can = true);
    int named(G::Graphics& g, int x, int y, icon::Id id, const wchar_t* name, std::function<void()> go, bool on = false, bool can = true);
    void labeled(G::Graphics& g, const RECT& r, icon::Id id, const wchar_t* name, std::function<void()> go, bool on = false, bool can = true);
    int help(G::Graphics& g, int x, int y, const wchar_t* words);
    void known_as(const wchar_t* name) { if (!buttons_.empty()) buttons_.back().label = name; }
    uint32_t back() const { return tools::host.look(theme::PANEL); }
    uint32_t ink() const { return tools::host.look(theme::TEXT); }
    uint32_t soft() const { return tools::mix(back(), ink(), 0.62); }
    virtual void paint(G::Graphics& g, tools::Buffer& b) = 0;
    enum Press { LEFT, DOUBLE, RIGHT, MIDDLE };
    virtual void press(POINT, Press) {}         // not on a button; LEFT and MIDDLE hold the mouse until lift
    virtual void drag(POINT) {}
    virtual void hover(POINT) {}
    virtual void lift(POINT) {}
    virtual void wheel(POINT, int) {}           // notches, up is positive
    virtual bool key(WPARAM) { return false; }
    virtual void tick(UINT_PTR) {}
    virtual void files(const std::vector<std::wstring>&) {}
    virtual void opened() {}
    virtual void closed() {}
    virtual bool may_close() { return true; }

private:
    const wchar_t *cls_, *title_;
    int slot_, w_, h_, lw_, lh_;
    bool held_ = false;
    int busy_ = 0;          // in a button's work, which may wait in a file dialog: do not close under it
    struct Button { RECT r; std::function<void()> go; std::wstring name; bool can; std::wstring label; };
    std::vector<Button> buttons_;
    POINT mouse_{-1, -1};
    int hot_ = -1;
    int button_at(POINT p) const;
    void point(POINT p);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(HWND, UINT, WPARAM, LPARAM);
};

// Pictures from files and the clipboard, 0xAARRGGBB; the longer side is at most `longest`.
struct Picture { int w = 0, h = 0; std::vector<uint32_t> px; };
bool load(const std::wstring& path, int longest, Picture* out);
bool paste(HWND owner, int longest, Picture* out);
bool save_png(const std::wstring& path, const uint32_t* px, int w, int h, bool alpha);
std::string png(const uint32_t* px, int w, int h);        // with transparency, in memory
bool save_jpeg(const std::wstring& path, const uint32_t* px, int w, int h, int quality);
extern const wchar_t PICTURES[];        // for form::file

// The picture on SAI2's canvas, all layers together, 0xAARRGGBB. Waits; SAI2 goes on working in between.
bool canvas(int longest, Picture* out, std::wstring* name = nullptr, int* full_w = nullptr, int* full_h = nullptr);
}  // namespace win
