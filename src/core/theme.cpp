#include "theme.h"
#include <math.h>
#include <string.h>
#include <algorithm>

namespace theme {

#include "roles.inc"

const RoleInfo& role(int r) { return ROLES[r]; }

bool Theme::operator==(const Theme& o) const {
    if (name != o.name || base != o.base || font != o.font || pixel != o.pixel || mono != o.mono) return false;
    for (int r = 0; r < ROLE_COUNT; ++r)
        if (set[r] != o.set[r] || (set[r] && color[r] != o.color[r])) return false;
    return true;
}

namespace {

struct Lab { double l, a, b; };
double to_linear(int c) { const double x = c / 255.0; return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }
double from_linear(double x) { return x <= 0.0031308 ? 12.92 * x : 1.055 * pow(x, 1 / 2.4) - 0.055; }
int byte(double x) { return int(std::min(1.0, std::max(0.0, x)) * 255 + 0.5); }

// OKLab, Bjorn Ottosson 2020.
Lab lab(uint32_t c) {
    const double r = to_linear(c >> 16 & 255), g = to_linear(c >> 8 & 255), b = to_linear(c & 255);
    const double l = cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}

uint32_t rgb(const Lab& c) {
    const double l0 = c.l + 0.3963377774 * c.a + 0.2158037573 * c.b, m0 = c.l - 0.1055613458 * c.a - 0.0638541728 * c.b,
                 s0 = c.l - 0.0894841775 * c.a - 1.2914855480 * c.b;
    const double l = l0 * l0 * l0, m = m0 * m0 * m0, s = s0 * s0 * s0;
    return uint32_t(byte(from_linear(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s))) << 16 |
           uint32_t(byte(from_linear(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s))) << 8 |
           uint32_t(byte(from_linear(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s)));
}

double luminance(uint32_t c) { return 0.2126 * to_linear(c >> 16 & 255) + 0.7152 * to_linear(c >> 8 & 255) + 0.0722 * to_linear(c & 255); }

// The member keeps the step it had from the role's official colour. A step that would leave the
// range of lightness is taken the other way, or a border on a very dark panel would vanish.
uint32_t follow(uint32_t member, uint32_t from, uint32_t to) {
    if (member == from) return safe_color(to);
    const Lab m = lab(member), f = lab(from), t = lab(to);
    double l = t.l + (m.l - f.l);
    if (l > 1.0 || l < 0.0) l = t.l - (m.l - f.l);
    return safe_color(rgb({std::min(1.0, std::max(0.0, l)), t.a + (m.a - f.a), t.b + (m.b - f.b)}));
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

}  // namespace

uint32_t safe_color(uint32_t c) {
    c &= 0xffffff;
    return c == 0 ? 0x010101 : c == 0xffffff ? 0xfefefe : c;
}

double contrast(uint32_t a, uint32_t b) {
    const double x = luminance(a) + 0.05, y = luminance(b) + 0.05;
    return x > y ? x / y : y / x;
}

uint32_t color_of(const Theme& t, int r, const uint32_t* official) {
    if (t.set[r]) return t.color[r];
    const uint32_t own = official[ROLES[r].base] & 0xffffff;
    const int p = ROLES[r].parent;
    return p >= 0 && t.set[p] ? follow(own, official[ROLES[p].base] & 0xffffff, t.color[p]) : own;
}

void build_table(const Theme& t, const uint32_t* official, uint32_t* out) {
    memcpy(out, official, sizeof(uint32_t) * COLORS);
    for (int r = 0; r < ROLE_COUNT; ++r) {
        if (!t.set[r] && (ROLES[r].parent < 0 || !t.set[ROLES[r].parent])) continue;
        const uint32_t to = color_of(t, r, official) & 0xffffff, from = official[ROLES[r].base] & 0xffffff;
        for (int i : ROLES[r].members) out[i] = (official[i] & 0xff000000) | follow(official[i] & 0xffffff, from, to);
        out[ROLES[r].base] = (official[ROLES[r].base] & 0xff000000) | safe_color(to);
    }
    // The headings in the shortcut window are title bars in all but name: same colours, not the same step.
    const auto differs = [&](int r) { return t.set[r] && (t.color[r] & 0xffffff) != (official[ROLES[r].base] & 0xffffff); };
    if (differs(TITLE)) for (int i : {273, 274, 275, 276}) out[i] = (official[i] & 0xff000000) | safe_color(t.color[TITLE]);
    if (differs(TITLE_TEXT)) out[288] = (official[288] & 0xff000000) | safe_color(t.color[TITLE_TEXT]);
    if (!t.mono) return;
    // Everything keeps its lightness and takes the panel's tint; roles the user set stay as they are.
    const Lab tint = lab(color_of(t, PANEL, official));
    bool keep[COLORS] = {};
    for (int i : {0, 1, 53, 54, 63, 64, 121, 122}) keep[i] = true;      // no colours, see roles.inc
    for (int r = 0; r < ROLE_COUNT; ++r) keep[ROLES[r].base] = t.set[r];
    for (int i = 0; i < COLORS; ++i)
        if (!keep[i]) out[i] = (out[i] & 0xff000000) | safe_color(rgb({lab(out[i] & 0xffffff).l, tint.a, tint.b}));
}

void rgb_to_hsv(uint32_t c, double* h, double* s, double* v) {
    const double r = (c >> 16 & 255) / 255.0, g = (c >> 8 & 255) / 255.0, b = (c & 255) / 255.0;
    const double hi = std::max({r, g, b}), lo = std::min({r, g, b}), d = hi - lo;
    *v = hi;
    *s = hi > 0 ? d / hi : 0;
    if (d <= 0) { *h = 0; return; }
    double x = hi == r ? (g - b) / d : hi == g ? 2 + (b - r) / d : 4 + (r - g) / d;
    *h = x < 0 ? x * 60 + 360 : x * 60;
}

uint32_t hsv_to_rgb(double h, double s, double v) {
    h = fmod(fmod(h, 360) + 360, 360) / 60;
    const int i = int(h);
    const double f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    const double R[6] = {v, q, p, p, t, v}, G[6] = {t, v, v, q, p, p}, B[6] = {p, p, t, v, v, q};
    return uint32_t(byte(R[i])) << 16 | uint32_t(byte(G[i])) << 8 | uint32_t(byte(B[i]));
}

bool parse_hex(const std::wstring& text, uint32_t* out) {
    std::wstring d;
    for (wchar_t c : text) {
        if (c >= 0xff01 && c <= 0xff5e) c = wchar_t(c - 0xfee0);  // typed with a Chinese input method
        if (c == L' ' || c == L'\t' || (c == L'#' && d.empty())) continue;
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F'))) return false;
        d += c;
    }
    if (d.size() == 3) d = {d[0], d[0], d[1], d[1], d[2], d[2]};
    if (d.size() != 6) return false;
    *out = uint32_t(wcstoul(d.c_str(), nullptr, 16));
    return true;
}

std::wstring to_hex(uint32_t c) {
    wchar_t b[16];
    swprintf(b, 16, L"#%06X", c & 0xffffff);
    return b;
}

std::string utf8(const std::wstring& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        uint32_t c = uint16_t(s[i]);
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < s.size() && uint16_t(s[i + 1]) >= 0xdc00 && uint16_t(s[i + 1]) < 0xe000)
            c = 0x10000 + ((c - 0xd800) << 10) + (uint16_t(s[++i]) - 0xdc00);
        if (c < 0x80) o += char(c);
        else if (c < 0x800) { o += char(0xc0 | c >> 6); o += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += char(0xe0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
        else { o += char(0xf0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    }
    return o;
}

std::wstring wide(const std::string& s) {
    std::wstring o;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = s[i];
        const int n = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : -1;
        uint32_t v = n == 0 ? c : n == 1 ? c & 31 : n == 2 ? c & 15 : c & 7;
        bool ok = n >= 0 && i + n < s.size() + 0u;
        for (int k = 1; ok && k <= n; ++k) {
            ok = (static_cast<unsigned char>(s[i + k]) & 0xc0) == 0x80;
            v = v << 6 | (s[i + k] & 63);
        }
        if (!ok) { o += wchar_t(0xfffd); ++i; continue; }
        if (v >= 0x10000) { o += wchar_t(0xd800 + ((v - 0x10000) >> 10)); o += wchar_t(0xdc00 + ((v - 0x10000) & 0x3ff)); }
        else o += wchar_t(v);
        i += n + 1;
    }
    return o;
}

std::string serialize(const Theme& t) {
    std::wstring name = t.name;
    for (wchar_t& c : name) if (c < 32) c = L' ';
    std::string o = "SAI2 theme 1\nname=" + utf8(name) + "\nbase=" + (t.base ? "dark" : "light") + "\n";
    if (!t.font.empty()) o += "font=" + utf8(t.font) + "\n";
    if (t.pixel) o += "pixel=1\n";
    if (t.mono) o += "mono=1\n";
    for (int r = 0; r < ROLE_COUNT; ++r)
        if (t.set[r]) o += std::string(ROLES[r].key) + "=" + utf8(to_hex(t.color[r])) + "\n";
    return o;
}

bool parse(const std::string& text, Theme* out, std::wstring* error) {
    Theme t;
    bool header = false;
    if (text.size() > 65536) { *error = L"文件太大，不是配色文件"; return false; }
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = trim(text.substr(at, end - at));
        at = end + 1;
        if (!header) {
            if (line.compare(0, 3, "\xef\xbb\xbf") == 0) line = line.substr(3);
            if (line != "SAI2 theme 1") { *error = L"这不是本插件的配色文件"; return false; }
            header = true;
            continue;
        }
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == ';' || eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (key == "name") { t.name = wide(value).substr(0, 60); continue; }
        if (key == "font") { t.font = wide(value).substr(0, 31); continue; }
        if (key == "pixel") { t.pixel = value == "1"; continue; }
        if (key == "mono") { t.mono = value == "1"; continue; }
        if (key == "base") {
            if (value != "light" && value != "dark") { *error = L"配色文件里的底色写法不对"; return false; }
            t.base = value == "dark";
            continue;
        }
        for (int r = 0; r < ROLE_COUNT; ++r) {   // keys from newer versions are skipped
            if (key != ROLES[r].key) continue;
            if (!parse_hex(wide(value), &t.color[r])) { *error = std::wstring(L"颜色写法不对：") + ROLES[r].label; return false; }
            t.set[r] = true;
        }
    }
    if (!header) { *error = L"文件是空的"; return false; }
    if (t.name.empty()) t.name = L"未命名";
    *out = t;
    return true;
}

#include "builtin.inc"

}  // namespace theme
