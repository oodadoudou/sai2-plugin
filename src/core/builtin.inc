static Theme make(const wchar_t* name, int base, std::initializer_list<std::pair<Role, uint32_t>> colors) {
    Theme t;
    t.name = name;
    t.base = base;
    for (auto& c : colors) { t.set[c.first] = true; t.color[c.first] = c.second; }
    return t;
}

const std::vector<Theme>& builtin() {
    static const std::vector<Theme> all = {
        make(L"官方白色系", 0, {}),
        make(L"官方暗色系", 1, {}),
#if __has_include("my_themes.inc")      // your own colours, never in the repository
#include "my_themes.inc"
#endif
    };
    return all;
}
