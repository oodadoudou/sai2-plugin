#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/core/lut.h"
using namespace filters;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static std::string big(uint64_t v, int n) { std::string s; while (n--) s += char(v >> (8 * n)); return s; }
static std::string key(const char* k) { return strlen(k) == 4 ? big(0, 4) + k : big(strlen(k), 4) + k; }
static std::string text(const wchar_t* t) { std::string s = big(wcslen(t) + 1, 4); for (; *t; ++t) s += big(uint16_t(*t), 2); return s + big(0, 2); }
static std::string real(double d) { uint64_t v; memcpy(&v, &d, 8); return "doub" + big(v, 8); }
static std::string object(const char* name, int n, const std::string& parts) { return big(0, 4).substr(0, 0) + text(L"") + key(name) + big(uint64_t(n), 4) + parts; }
static std::string stop(int at, int mid, const std::string& color, const char* type) { return "Objc" + object("Clrt", 4, key("Clr ") + color + key("Type") + "enum" + key("Clry") + key(type) + key("Lctn") + "long" + big(uint64_t(at), 4) + key("Mdpn") + "long" + big(uint64_t(mid), 4)); }
int main() {
    // A table that turns the colours round, and one that changes nothing.
    std::string c = "# made for this test\r\nTITLE \"x\"\r\nLUT_3D_SIZE 5\r\n", same = "LUT_3D_SIZE 3\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n";
    char b[90];
    for (int z = 0; z < 5; ++z) for (int y = 0; y < 5; ++y) for (int x = 0; x < 5; ++x) { snprintf(b, sizeof b, "%.6f %.6f %.6f\r\n", 1 - x / 4.0, z / 4.0, y / 4.0); c += b; }
    for (int z = 0; z < 3; ++z) for (int y = 0; y < 3; ++y) for (int x = 0; x < 3; ++x) { snprintf(b, sizeof b, "%.6f %.6f %.6f\n", x / 2.0, y / 2.0, z / 2.0); same += b; }
    Lut l, s; CHECK(!parse_cube(c, &l)); CHECK(!parse_cube(same, &s));
    for (int i = 0; i < 2000; ++i) { const float r = float(i % 13) / 12, g = float(i % 29) / 28, a = float(i % 41) / 40; float p[3] = {r, g, a}, q[3] = {r, g, a}; l.apply(p); s.apply(q); CHECK(fabsf(p[0] - 1 + r) < 1e-4f && fabsf(p[1] - a) < 1e-4f && fabsf(p[2] - g) < 1e-4f); CHECK(fabsf(q[0] - r) < 1e-5f && fabsf(q[1] - g) < 1e-5f && fabsf(q[2] - a) < 1e-5f); }
    Lut one; CHECK(!parse_cube("LUT_1D_SIZE 3\nLUT_1D_INPUT_RANGE 0 1\n0 0 0\n0.25 0.5 0.75\n1 1 1\n", &one)); float p[3] = {0.5f, 0.25f, 1}; one.apply(p); CHECK(fabsf(p[0] - 0.25f) < 1e-6f && fabsf(p[1] - 0.25f) < 1e-6f && p[2] == 1);
    CHECK(parse_cube("hello", &one)); CHECK(parse_cube(c.substr(0, 700), &one)); CHECK(parse_cube("LUT_3D_SIZE 9999\n", &one)); CHECK(parse_cube("LUT_3D_SIZE 2\nDOMAIN_MAX 0 0 0\n", &one)); CHECK(one.n1 == 3);
    { float n[3] = {NAN, -5, 9}; s.apply(n); for (float v : n) CHECK(v >= 0 && v <= 1); }
    // Gradients: our text there and back, the middle, the ends.
    const auto& own = own_gradients(); CHECK(own.size() == 10); const auto back = parse_gradient_lines(gradient_lines(own)); CHECK(back.size() == own.size()); for (size_t i = 0; i < own.size() && i < back.size(); ++i) { CHECK(back[i].name == own[i].name && back[i].stops.size() == own[i].stops.size()); for (size_t k = 0; k < back[i].stops.size(); ++k) CHECK(fabsf(back[i].stops[k].rgb[1] - own[i].stops[k].rgb[1]) < 0.003f && fabsf(back[i].stops[k].at - own[i].stops[k].at) < 1e-4f); }
    static float t[3][1025]; gradient_table(own[0], t); for (int i = 0; i <= 1024; i += 64) CHECK(fabsf(t[0][i] - float(i) / 1024) < 1e-5f);
    // A .grd put together by hand, the way the format is documented.
    const std::string red = "Objc" + object("RGBC", 3, key("Rd  ") + real(255) + key("Grn ") + real(0) + key("Bl  ") + real(51)), blue = "Objc" + object("HSBC", 3, key("H   ") + "UntF#Ang" + real(240).substr(4) + key("Strt") + real(100) + key("Brgh") + real(100)), ink = "Objc" + object("CMYC", 4, key("Cyn ") + real(0) + key("Mgnt") + real(100) + key("Ylw ") + real(100) + key("Blck") + real(50));
    const std::string grad = "Objc" + object("Grdn", 5, key("Nm  ") + "TEXT" + text(L"测试") + key("GrdF") + "enum" + key("GrdF") + key("CstS") + key("Intr") + real(4096) + key("Clrs") + "VlLs" + big(3, 4) + stop(0, 50, red, "UsrS") + stop(1024, 25, blue, "UsrS") + stop(4096, 50, ink, "UsrS") + key("Trns") + "VlLs" + big(0, 4));
    const std::string grd = "8BGR" + big(5, 2) + big(16, 4) + object("null", 1, key("GrdL") + "VlLs" + big(2, 4) + "Objc" + object("Grdn", 1, key("Grad") + grad) + "Objc" + object("Grdn", 1, key("Grad") + grad));
    const auto g = parse_grd(grd); CHECK(g.size() == 2); if (g.size() == 2) { CHECK(g[1].name == L"测试" && g[1].stops.size() == 3); const Stop* q = g[1].stops.data(); CHECK(q[0].rgb[0] == 1 && fabsf(q[0].rgb[2] - 0.2f) < 1e-5f); CHECK(q[1].at == 0.25f && q[1].rgb[2] == 1 && q[1].rgb[0] < 1e-5f && q[1].middle == 0.25f); CHECK(fabsf(q[2].rgb[0] - 0.5f) < 1e-5f && q[2].rgb[1] == 0); gradient_table(g[1], t); CHECK(fabsf(t[2][448] - 0.5f) < 1e-3f); CHECK(t[0][0] == 1 && fabsf(t[0][1024] - 0.5f) < 1e-5f); }
    for (size_t n = 0; n < grd.size(); n += 3) { parse_grd(grd.substr(0, n)); std::string x = grd; x[n] = char(x[n] ^ 0x5a); parse_grd(x); ++checks; }      // damaged files: no crash
    CHECK(from_utf8(to_utf8(L"a中\xd83d\xde00")) == L"a中\xd83d\xde00");
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
