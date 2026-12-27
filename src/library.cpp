#include "library.h"
#include <commdlg.h>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include "bridge.h"
#include "core/area.h"
#include "core/lut.h"
#include "filters.h"
#include "store.h"

namespace library {
namespace {
constexpr int IMPORT = 2000, CLEAR = 2001;
std::vector<filters::Gradient> kept;
bool loaded;
std::wstring last_lut;

std::wstring file() { return store::folder() + L"\\gradients.txt"; }
void load() {
    if (loaded) return;
    loaded = true;
    std::string text;
    if (store::read_file(file(), &text)) kept = filters::parse_gradient_lines(text);
}
bool ask(HWND owner, const wchar_t* title, const wchar_t* kinds, std::wstring* path) {
    wchar_t b[2000] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = owner;
    o.lpstrFilter = kinds;
    o.lpstrFile = b;
    o.nMaxFile = 2000;
    o.lpstrTitle = title;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&o)) return false;
    *path = b;
    return true;
}
void open(const char* id) { const int i = filters::find(id); filter_host::open(i); }
}  // namespace

void open_lut(HWND owner) {
    std::wstring path = last_lut;
    if (!ask(owner, L"选一个颜色表", L"颜色表 (*.cube)\0*.cube\0\0", &path)) return;
    std::string text;
    auto lut = std::make_shared<filters::Lut>();
    const wchar_t* wrong = store::read_file(path, &text) ? filters::parse_cube(text, lut.get()) : L"文件打不开";
    if (wrong) { MessageBoxW(owner, (std::wstring(L"这个颜色表用不了：") + wrong + L"。").c_str(), L"颜色查找", MB_ICONINFORMATION); return; }
    last_lut = path;
    bridge::post([lut] { if (filter_host::ready()) { filters::lut_now = std::move(*lut); open("plugin.lut"); } });
}

std::vector<uint32_t> strip(const filters::Gradient& g) {
    constexpr int STEPS = 24, LAST = 1024;
    static float t[3][LAST + 1];
    filters::gradient_table(g, t);
    std::vector<uint32_t> out;
    for (int i = 0; i < STEPS; ++i) {
        const int at = i * LAST / (STEPS - 1);
        uint32_t c = 0;
        for (int k = 0; k < 3; ++k) c = c << 8 | uint32_t(std::min(255.0f, std::max(0.0f, t[k][at] * 255 + 0.5f)));
        out.push_back(c);
    }
    return out;
}
board::Parts gradients(int first_id) {
    load();
    board::Part own{board::Part::LIST}, mine{board::Part::LIST}, more{board::Part::LIST};
    int n = 0;
    for (const auto& g : filters::own_gradients()) own.items.push_back({first_id + n++, icon::NONE, g.name, false, true, L"", strip(g)});
    for (const auto& g : kept) {
        if (n == IMPORT) break;
        mine.items.push_back({first_id + n++, icon::NONE, g.name, false, true, L"", strip(g)});
    }
    more.items = {{first_id + IMPORT, icon::IMPORT, L"导入"}, {first_id + CLEAR, icon::TRASH, L"清空导入的", false, !kept.empty()}};
    return {more, own, mine};
}

void use(const filters::Gradient& g) { bridge::post([g] { if (filter_host::ready()) { filters::gradient_table(g, filters::gradient_now); open("plugin.preset"); } }); }

void gradient_chosen(HWND owner, int which) {
    load();
    if (which == IMPORT) {
        std::wstring path;
        if (!ask(owner, L"选一个渐变文件", L"渐变 (*.grd)\0*.grd\0\0", &path)) return;
        std::string bytes;
        store::read_file(path, &bytes);
        const std::vector<filters::Gradient> more = filters::parse_grd(bytes);
        if (more.empty()) { MessageBoxW(owner, L"这个文件里没有读出渐变。太旧的格式读不了。", L"导入渐变", MB_ICONINFORMATION); return; }
        const size_t room = size_t(IMPORT) - filters::own_gradients().size() - kept.size();
        kept.insert(kept.end(), more.begin(), more.begin() + ptrdiff_t(std::min(room, more.size())));
        store::write_file(file(), filters::gradient_lines(kept));
        MessageBoxW(owner, (L"导入了 " + std::to_wstring(std::min(room, more.size())) + L" 个渐变，在「渐变映射预设」里。").c_str(), L"导入渐变", MB_ICONINFORMATION);
        return;
    }
    if (which == CLEAR) {
        if (MessageBoxW(owner, (L"把导入的 " + std::to_wstring(kept.size()) + L" 个渐变都删掉？自带的还在。").c_str(), L"渐变映射预设", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
        kept.clear();
        store::write_file(file(), "");
        return;
    }
    const auto& own = filters::own_gradients();
    const size_t i = size_t(which);
    if (which < 0 || i >= own.size() + kept.size()) return;
    const filters::Gradient g = i < own.size() ? own[i] : kept[i - own.size()];
    use(g);
}
}  // namespace library
