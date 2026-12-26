#include "tag.h"
#include <string.h>
#include <wchar.h>

namespace tag {
using namespace filters;
namespace {
constexpr wchar_t OPEN = L'\x27e8', SHUT = L'\x27e9';
const char* const DIGITS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-_";
void put(std::wstring& s, unsigned v, int n) { while (n--) s += wchar_t(DIGITS[v >> (6 * n) & 63]); }
bool get(const wchar_t*& p, int n, unsigned* v) {
    *v = 0;
    for (; n--; ++p) { const char* d = *p && *p < 128 ? strchr(DIGITS, char(*p)) : nullptr; if (!d) return false; *v = *v << 6 | unsigned(d - DIGITS); }
    return true;
}
}  // namespace

bool can(const Filter& f) { return f.color ? strcmp(f.id, "plugin.lut") && strcmp(f.id, "plugin.preset") : !strcmp(f.id, "plugin.outline"); }

std::wstring title(const std::wstring& name) {
    std::wstring s = name.substr(0, name.rfind(OPEN));
    while (!s.empty() && s.back() == L' ') s.pop_back();
    return s;
}

std::wstring write(const std::wstring& title, const Filter& f, const int* v) {
    std::wstring t;
    t += OPEN;
    for (const char* p = f.id + 7; *p; ++p) t += wchar_t(*p);
    t += L':';
    for (int i = 0; i < f.count; ++i) put(t, unsigned(v[i] + 2048), 2);
    for (int i = 0; i < 2; ++i) put(t, unsigned(v[SLIDERS + i]) & 0xffffff, 4);
    if (f.panel == Filter::CURVE) for (int c = 0; c < CHANNELS; ++c) { const int* k = v + VALUES + c * (1 + KNOTS); put(t, unsigned(k[0]), 1); for (int i = 0; i < k[0]; ++i) put(t, unsigned(k[1 + i]) & 0xffff, 3); }
    t += SHUT;
    return title.substr(0, size_t(LONGEST) - t.size() - 14) + std::wstring(14, L' ') + t;       // the blanks push it out of the narrow list
}

bool read(const wchar_t* name, const Filter** f, int* v) {
    const wchar_t* p = name ? wcsrchr(name, OPEN) : nullptr;
    if (!p) return false;
    std::string id = "plugin.";
    for (++p; *p && *p != L':' && id.size() < 40; ++p) id += char(*p);
    const int n = *p == L':' ? find(id.c_str()) : -1;
    if (n < 0 || !can(filter(n))) return false;
    ++p;
    *f = &filter(n);
    unsigned x;
    memset(v, 0, sizeof(int) * ALL);
    for (int i = 0; i < (*f)->count; ++i) { if (!get(p, 2, &x)) return false; v[i] = int(x) - 2048; if (v[i] < (*f)->slider[i].min || v[i] > (*f)->slider[i].max) return false; }
    for (int i = 0; i < 2; ++i) { if (!get(p, 4, &x)) return false; v[SLIDERS + i] = int(x); }
    if ((*f)->panel == Filter::CURVE) for (int c = 0; c < CHANNELS; ++c) {
        int* k = v + VALUES + c * (1 + KNOTS);
        if (!get(p, 1, &x) || x < 2 || x > unsigned(KNOTS)) return false;
        k[0] = int(x);
        for (int i = 0; i < k[0]; ++i) { if (!get(p, 3, &x) || x > 0xffff || (i && int(x >> 8) <= k[i] >> 8)) return false; k[1 + i] = int(x); }
    }
    return *p == SHUT;
}
}  // namespace tag
