// SAI2's brush folder, other programs' brushes and ZIP files, on made-up data only.
#include <windows.h>
#include <stdio.h>
#include <filesystem>
#include "../src/core/brushes.h"
#include "../src/core/pack.h"
#include "../src/core/toolbox.h"
static int good, bad;
#define CHECK(x) do { if (x) ++good; else { ++bad; printf("line %d: %s\n", __LINE__, #x); } } while (0)
using namespace toolbox;
static std::string be(uint32_t v, int n = 4) { std::string s; while (n--) s += char(v >> (8 * n)); return s; }
static std::string u(const char* t) { std::string s = be(uint32_t(strlen(t) + 1)); for (const char* p = t; ; ++p) { s += '\0'; s += *p; if (!*p) return s; } }
static std::string id(const char* t) { return strlen(t) == 4 ? be(0) + t : be(uint32_t(strlen(t))) + t; }
static std::string dbl(double d) { uint64_t v; memcpy(&v, &d, 8); return be(uint32_t(v >> 32)) + be(uint32_t(v)); }
static std::string item(const char* k, const char* type, const std::string& v) { return id(k) + type + v; }
static std::string unit(const char* k, const char* un, double v) { return item(k, "UntF", un + dbl(v)); }
static std::string object(const char* cls, std::initializer_list<std::string> v) { std::string s = u("") + id(cls) + be(uint32_t(v.size())); for (auto& i : v) s += i; return s; }

static void abr() {
    std::string pic = "$tip-1"; pic.resize(37); pic.resize(37 + 264);
    pic += be(0) + be(0) + be(4) + be(6) + be(8, 2) + be(1, 1);      // 6 x 4, packed rows
    std::string rows, sizes;
    for (int y = 0; y < 4; ++y) { const std::string r = std::string("\xfe\x80", 2) + std::string("\x02\x01\x02\x03", 4); sizes += be(uint32_t(r.size()), 2); rows += r; }
    pic += sizes + rows;
    std::string samp = be(uint32_t(pic.size())) + pic;
    while (samp.size() % 4) samp += '\0';
    const std::string dyn = object("brVr", {item("bVTy", "long", be(2)), unit("jitter", "#Prc", 30)});
    const std::string turn = object("brVr", {item("bVTy", "long", be(6)), unit("jitter", "#Prc", 0)});
    const std::string one = object("brushPreset", {item("Nm  ", "TEXT", u("Pen A")), item("Brsh", "Objc", object("sampledBrush", {unit("Dmtr", "#Pxl", 40), unit("Angl", "#Ang", 200), unit("Rndn", "#Prc", 50), unit("Spcn", "#Prc", 12), item("Intr", "bool", "\x01"), item("sampledData", "TEXT", u("tip-1"))})),
        item("useTipDynamics", "bool", "\x01"), unit("minimumDiameter", "#Prc", 15), item("szVr", "Objc", dyn), item("angleDynamics", "Objc", turn), item("useTexture", "bool", "\x01"), item("InvT", "bool", "\x01"), unit("textureDepth", "#Prc", 40), unit("textureScale", "#Prc", 150), item("Txtr", "Objc", object("Ptrn", {item("Idnt", "TEXT", u("abc"))}))});
    const std::string two = object("brushPreset", {item("Nm  ", "TEXT", u("Round")), item("Brsh", "Objc", object("computedBrush", {unit("Dmtr", "#Pxl", 9), unit("Hrdn", "#Prc", 70), unit("Spcn", "#Prc", 25)}))});
    std::string desc = be(16) + object("null", {item("Brsh", "VlLs", be(2) + "Objc" + one + "Objc" + two)});
    std::string pat = be(1) + be(3) + be(2, 2) + be(2, 2) + u("P") + "\x03" "abc" + be(3), planes;
    for (int k = 0; k < 24; ++k) planes += k < 3 ? be(1) + be(4 + 16 + 3 + 4) + be(8) + be(0) + be(0) + be(2) + be(2) + be(8, 2) + be(0, 1) + std::string("\x00\x40\x80\xff", 4) : be(0);
    pat += be(uint32_t(20 + planes.size())) + be(0) + be(0) + be(2) + be(2) + be(24) + planes;
    std::string patt = be(uint32_t(pat.size())) + pat;
    while (patt.size() % 4) patt += '\0';
    const std::string f = be(6, 2) + be(2, 2) + "8BIMpatt" + be(uint32_t(patt.size())) + patt + "8BIMsamp" + be(uint32_t(samp.size())) + samp + "8BIMdesc" + be(uint32_t(desc.size())) + desc;
    std::vector<brushes::Brush> b;
    CHECK(!brushes::from_abr(f, &b) && b.size() == 2);
    if (b.size() == 2) {
        CHECK(b[0].name == L"Pen A" && b[0].tip.w == 6 && b[0].tip.h == 2 && b[0].tip.px[0] == 0x80 && b[0].tip.px[5] == 3 && b[0].tip.px[3] == 1);
        CHECK(b[0].size == 40 && b[0].spacing == 12 && b[0].min_size == 15 && b[0].size_jitter == 30 && b[0].follow == 1 && b[0].angle == 200);
        CHECK(b[0].paper.w == 2 && b[0].paper.px == (std::vector<uint8_t>{255, 191, 127, 0}) && b[0].paper_strength == 40 && b[0].paper_scale == 150 && b[1].paper.empty());
        CHECK(b[1].tip.empty() && b[1].hardness == 70 && b[1].size == 9);
        const std::string t = brushes::tool(b[0], "x", "");
        CHECK(value(t, "scatang") == "-160" && value(t, "cursize") == "400" && value(t, "fomnam") == "x" && value(t, "fomcat") == "3" && value(t, "minsize") == "15" && value(t, "szprsf") == "1" && value(t, "name") == "Pen A" && value(t, "tidstr") == "pencil");
    }
    for (size_t n = 0; n < f.size(); n += 7) { b.clear(); brushes::from_abr(f.substr(0, n), &b); }
    CHECK(brushes::from_abr("hello", &b));
}
static void zip() {
    std::vector<pack::Entry> a{{"a/b.txt", "hello hello"}, {"\xe7\xac\x94.bin", std::string(70000, 'x') + '\0'}}, b;
    const std::string z = pack::write(a);
    CHECK(pack::read(z, &b) && b.size() == 2 && b[0].name == "a/b.txt" && b[0].data == a[0].data && b[1].name == a[1].name && b[1].data == a[1].data);
    CHECK(!pack::read(z.substr(0, z.size() - 30), &b) && !pack::read("", &b));
    // made with zlib: fixed and dynamic codes
    const uint8_t fixed[] = {0x78, 0x01, 0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0xc8, 0x40, 0x90, 0x00, 0x3a, 0x2e, 0x06, 0x7d};
    const uint8_t dynamic[] = {0x78, 0xda, 0x45, 0x91, 0xb9, 0x6d, 0x45, 0x31, 0x10, 0x03, 0xf3, 0xa9, 0xe2, 0x97, 0xa0, 0xbd, 0x74, 0x14, 0xe4, 0xc0, 0x80, 0xe1, 0xfe, 0x43, 0x3f, 0xe0, 0x71, 0xe5, 0x6c, 0xb0, 0xa2, 0x48, 0xae, 0x34, 0x3e, 0x3f, 0xdf, 0xbf, 0x5f, 0x9f, 0x81, 0xbd, 0x60, 0xe4, 0x0b, 0xce, 0x79, 0x21, 0xb0, 0xf9, 0x52, 0xe2, 0xf5, 0x52, 0x11, 0x9a, 0x4d, 0x52, 0xba, 0xc5, 0xd4, 0xd5, 0xcd, 0x96, 0xdb, 0x21, 0x64, 0x3b, 0x70, 0x9d, 0xda, 0x13, 0xb1, 0x84, 0xce, 0x72, 0x61, 0xd0, 0x94, 0x44, 0x97, 0x29, 0x66, 0x4f, 0x27, 0x47, 0xe1, 0xb6, 0x88, 0xb6, 0xdd, 0xac, 0x21, 0x3c, 0x98, 0xb4, 0x3e, 0x28, 0x09, 0xdc, 0x38, 0x6a, 0xea, 0x4e, 0xf6, 0x6e, 0xc1, 0x51, 0x84, 0x27, 0xd9, 0xda, 0xe2, 0xb4, 0x60, 0x52, 0xf2, 0xf5, 0xc5, 0x16, 0x6d, 0xa6, 0x2a, 0xf8, 0xc1, 0xb5, 0x43, 0x0c, 0xb6, 0x04, 0x61, 0x94, 0x0c, 0xc2, 0x71, 0xb5, 0x89, 0x60, 0xf7, 0x53, 0x26, 0x53, 0xb9, 0xf1, 0x3c, 0xa1, 0xcc, 0x62, 0x62, 0x3d, 0x7d, 0xc2, 0x54, 0x37, 0x9e, 0xb4, 0xc6, 0x43, 0x2a, 0x22, 0x07, 0x21, 0xdf, 0x34, 0xac, 0xa7, 0x4e, 0x7f, 0xd1, 0xb3, 0x99, 0xd6, 0xc9, 0x64, 0x2b, 0x21, 0x8b, 0xa5, 0x0a, 0x39, 0x59, 0x3d, 0x5d, 0xac, 0xd6, 0xee, 0x7f, 0x3c, 0x57, 0x50, 0xe3, 0x5e, 0x2b, 0xbb, 0x66, 0xe5, 0x37, 0xa2, 0xa2, 0x73, 0x2b, 0x6f, 0x99, 0xaa, 0x5b, 0xb1, 0xe6, 0x2d, 0x5e, 0xeb, 0xae, 0x53, 0xfb, 0x2e, 0x59, 0x87, 0x3f, 0xac, 0xe6, 0xa1, 0xea};
    std::string o, want;
    CHECK(pack::unzlib(fixed, sizeof fixed, 1000, &o) && o == "hello hello hello");
    for (int i = 0; i < 60; ++i) want += std::to_string(i * i % 97) + " line " + std::to_string(i) + "\n";
    CHECK(pack::unzlib(dynamic, sizeof dynamic, 10000, &o) && o == want);
    for (size_t n = 0; n < sizeof dynamic - 5; ++n) CHECK(!pack::unzlib(dynamic, n, 10000, &o));
    CHECK(!pack::unzlib(fixed, sizeof fixed, 3, &o));
}
static std::wstring dir;
static std::string at(const wchar_t* f) { std::string t; read_file(dir + L"\\s\\custool\\nrm\\" + f, &t); return t; }
static void put(const wchar_t* f, const std::string& t) { CHECK(write_file(dir + L"\\s\\custool\\nrm\\" + f, t)); }
static std::string brush(const char* name) { return std::string("tidstr=S:brush\nxidstr=S:\nvkc=I:65\nname=U:") + name + "\naddt=U:two\n.\ncursize=I:10\n.\n.\n.\n--EOF--\n"; }
static void box() {
    wchar_t t[300]; GetTempPathW(300, t); dir = std::wstring(t) + L"sai2_brush_test";
    for (const wchar_t* d : {L"", L"\\s", L"\\s\\custool", L"\\s\\custool\\nrm", L"\\s\\custool\\nrm\\bak", L"\\s\\brushfom", L"\\s\\brushfom\\brshape", L"\\s\\brushtex", L"\\in", L"\\in\\brshape"}) CreateDirectoryW((dir + d).c_str(), nullptr);
    put(L"1.saitdat", brush("A")); put(L"2.saitdat", brush("B")); put(L"7.saitdat", brush("C")); put(L"9.saitlnk", "tarcat=I:1\ntarid=I:15\n.\n--EOF--\n");
    put(L"_0.saitgrp", "vsbpos=I:0\nname=U:\n.\n0=7\n.\n--EOF--\n"); put(L"_1.saitgrp", "vsbpos=I:0\nname=U:One\ncsrbid0=I:-1879048191\nprvbid0=I:-1879048190\n.\n0=1\n1=2\n5=9\n.\n--EOF--\n"); put(L"_3.saitgrp", "name=U:Three\n.\n.\n--EOF--\n");
    put(L"_0.saitset", "curgid=I:1\ntabno=I:0\nnewgid=I:3\nprvgid=I:1\n.\n0=3\n1=1\n.\n--EOF--\n");
    write_file(dir + L"\\in\\n1.saitdat", brush("New")); write_file(dir + L"\\in\\brshape\\tip.bmp", "BM");
    put(L"bak\\1.saitdat", brush("A")); put(L"bak\\2.saitdat", brush("B")); put(L"bak\\_3.saitgrp", "name=U:Three\n");
    const std::wstring nrm = dir + L"\\s\\custool\\nrm", in = dir + L"\\in";
    Box b;
    CHECK(b.load(nrm) && b.tools.size() == 4 && b.groups.size() == 3 && b.order == std::vector<int>({3, 1}) && b.group_of(7) == 0 && b.tools[1].name == L"A" && b.tools[1].kind == L"画笔" && b.tools[9].link);
    const std::string s0 = at(L"_0.saitset"), g1 = at(L"_1.saitgrp");
    CHECK(b.save(nrm) && at(L"_0.saitset") == s0 && at(L"_1.saitgrp") == g1);         // nothing to do: nothing changes
    std::vector<Change> c{{Change::NAME, 2, 0, 0, L"乙 1"}, {Change::GROUP, 0, NEW, 0, L"新组"}, {Change::ADD, 0, NEW, NEW + 1, L"n1.saitdat"}, {Change::COPY, 1, NEW, NEW + 2, L""}, {Change::MOVE, 2, NEW, 0, L""}, {Change::DROP, 1, 0, 0, L""}, {Change::NAME, 55, 0, 0, L"gone"}, {Change::UNGROUP, 0, 3, 0, L""}, {Change::NAME, NEW + 1, 0, 0, L"N 1"}}, d;
    std::wstring target;
    CHECK(parse(changes_text(c, L"D:\\画"), &d, &target) && target == L"D:\\画" && d.size() == c.size() && d[0].text == L"乙 1" && d[3].fresh == NEW + 2 && d[7].kind == Change::UNGROUP);
    const std::string text = changes_text(c, L"x");
    for (size_t n = 0; n < text.size() - 1; n += 5) CHECK(!parse(text.substr(0, n), &d, &target));
    const std::wstring back = dir + L"\\back";
    CHECK(at(L"bak\\1.saitdat") == brush("A"));
    CHECK(carry_out(c, dir + L"\\s", in, back, dir + L"\\going") == 8);
    CHECK(b.load(nrm) && b.tools.size() == 5 && !b.tools.count(1) && b.tools[2].name == L"乙 1" && b.tools[10].name == L"N 1" && b.tools[11].name == L"A" && value(b.tools[11].text, "vkc") == "0" && value(b.tools[2].text, "vkc") == "65");
    CHECK(b.groups.size() == 3 && b.groups[4].name == L"新组" && b.groups[4].places == (std::vector<std::pair<int, int>>{{0, 10}, {1, 11}, {2, 2}}) && b.groups[1].places == (std::vector<std::pair<int, int>>{{5, 9}}) && b.order == std::vector<int>({1, 4}));
    CHECK(value(at(L"_1.saitgrp"), "csrbid0") == "0" && value(at(L"_0.saitset"), "newgid") == "1" && value(at(L"_0.saitset"), "curgid") == "1");
    CHECK(GetFileAttributesW((dir + L"\\s\\brushfom\\brshape\\tip.bmp").c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(at(L"bak\\1.saitdat").empty() && at(L"bak\\_3.saitgrp").empty() && at(L"bak\\2.saitdat") == brush("B"));
    std::string o;
    CHECK(read_file(back + L"\\1.saitdat", &o) && o == brush("A") && read_file(back + L"\\_1.saitgrp", &o) && o == g1);
    // Something in the way: everything as it was.
    const std::string before = at(L"_4.saitgrp");
    HANDLE lock = CreateFileW((nrm + L"\\2.saitdat").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(carry_out({{Change::ADD, 0, 4, NEW, L"n1.saitdat"}, {Change::NAME, 2, 0, 0, L"no"}}, dir + L"\\s", in, back + L"2", dir + L"\\going") == -1);
    CloseHandle(lock);
    CHECK(at(L"_4.saitgrp") == before && at(L"12.saitdat").empty() && value(at(L"2.saitdat"), "name") == utf8(L"乙 1"));
    CHECK(GetFileAttributesW((dir + L"\\going").c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(restore(back, dir + L"\\s") && at(L"2.saitdat") == brush("B") && at(L"1.saitdat") == brush("A") && at(L"10.saitdat").empty() && at(L"_4.saitgrp").empty() && at(L"_0.saitset") == s0 && at(L"_1.saitgrp") == g1);
    CHECK(!restore(dir + L"\\in", dir + L"\\s") && at(L"2.saitdat") == brush("B"));
    const auto pics = pictures("fomcat=I:4\nfomnam=U:x\ntexcat=I:2\ntexnam=U:y\n.\n");
    CHECK(pics.size() == 2 && !wcscmp(pics[0].folder, L"scatter") && pics[1].name == L"y" && !wcscmp(pics[1].folder, L"brushtex") && pictures("fomcat=I:0\nfomnam=U:x\n").empty());
    std::wstring one, two;
    two_lines(L"1-2 whipped cream cake·刷痕轻纹", &one, &two);
    CHECK(one == L"1-2 whipped" && two == L"cream cake·刷痕轻纹");
    two_lines(L"石墨铅笔 [颜色抖动]·细织纹", &one, &two);
    CHECK(one == L"石墨铅笔 [颜色抖动]·细织纹" && two.empty());
    two_lines(L"一二三四五六七八九十一二三四五六", &one, &two);
    CHECK(one.size() == 15 && two == L"六");
    CHECK(renamed(L"{name} {n}", L"一二三四五六七八九十一二三四五", 7, 2) == L"一二三四五六七八九十一二 07" && renamed(L"一二三四五六七八九十一二三四五六七", L"", 1, 1).size() == 15);
    CHECK(renamed(L"{name} {n}", L"笔", 7, 3) == L"笔 007" && renamed(L"x{n}{n}", L"", 12, 1) == L"x1212" && renamed(L"\n固定", L"a", 1, 1) == L"固定");
    std::error_code e;
    std::filesystem::remove_all(std::filesystem::path(dir), e);
}
int main() {
    abr(); zip(); box();
    const brushes::Gray g{3, 2, {1, 2, 3, 4, 5, 6}};
    const std::string f = brushes::bmp(g);
    CHECK(f.size() == 1078 + 8 && f[1078] == 4 && f[1078 + 4] == 1 && uint8_t(f[54 + 4 * 200]) == 200);
    brushes::Gray r;
    CHECK(brushes::read_bmp(f, &r) && r.w == 3 && r.h == 2 && r.px == g.px && !brushes::read_bmp(f.substr(0, 1080), &r) && !brushes::read_bmp("BM", &r));
    const brushes::Gray q = brushes::fit(g, true);
    CHECK(q.w == 3 && q.h == 3 && q.px[0] == 1 && q.px[8] == 0);
    CHECK(brushes::fit({3000, 1500, std::vector<uint8_t>(3000 * 1500, 77)}, false).w == 1024);
    printf("brush: %d good, %d bad\n", good, bad);
    return bad != 0;
}
