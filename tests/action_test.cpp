// Recorded actions: writing and reading them, and what must not get in.
#include <stdio.h>
#include <string.h>
#include "../src/core/action.h"
#include "../src/core/area.h"

using namespace action;
static int good, bad;
#define CHECK(x) do { if (x) ++good; else { ++bad; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static bool same(const Step& a, const Step& b) { return a.kind == b.kind && a.on == b.on && a.id == b.id && a.filter == b.filter && a.value == b.value && a.bytes == b.bytes; }

int main() {
    std::vector<Action> all, back;
    Action a;
    a.name = L"提取 线稿 ①";
    a.key = 0x370;
    Step s;
    s.id = 0x20109; a.steps.push_back(s);
    s.on = false; s.id = 0x2010c; a.steps.push_back(s);
    s = Step(); s.kind = Step::OWN; s.id = 0x20174; s.bytes = std::string("\0\1\xff\x80", 4); a.steps.push_back(s);
    s = Step(); s.kind = Step::PROPERTY; s.id = OPACITY; s.value = {37}; a.steps.push_back(s);
    s = Step(); s.kind = Step::SELECT; s.value = {-2}; a.steps.push_back(s);
    s = Step(); s.kind = Step::STAMP; a.steps.push_back(s);
    int written = 0;
    for (int i = 0; i < filters::total(); ++i) {
        const filters::Filter& f = filters::filter(i);
        s = Step(); s.kind = Step::FILTER; s.filter = f.id; s.value.assign(filters::ALL, 0);
        for (int k = 0; k < f.count; ++k) s.value[size_t(k)] = k % 2 ? f.slider[k].min : f.slider[k].max;
        s.value[filters::SLIDERS] = 0xabcdef;
        for (int c = 0; c < filters::CHANNELS; ++c) filters::curve_reset(&s.value[size_t(filters::VALUES + c * (1 + filters::KNOTS))]);
        if (f.panel == filters::Filter::CURVE) { int* k = &s.value[size_t(filters::VALUES)]; k[0] = 3; k[3] = k[2]; k[2] = 100 << 8 | 7; }
        if (!usable(f)) { Action b; b.name = L"x"; b.steps = {s}; CHECK(parse(text({b}), &back)); continue; }
        a.steps.push_back(s); ++written;
        s.kind = Step::LIVE; a.steps.push_back(s);
    }
    CHECK(written == filters::total() - 6);
    all = {a, Action()};
    all[1].name = L"b";
    CHECK(!parse(text(all), &back));
    CHECK(back.size() == 2 && back[0].name == a.name && back[0].key == a.key && back[1].name == L"b" && back[1].steps.empty());
    CHECK(back[0].steps.size() == a.steps.size());
    for (size_t i = 0; i < a.steps.size() && i < back[0].steps.size(); ++i) CHECK(same(a.steps[i], back[0].steps[i]));
    std::string dos = "\xef\xbb\xbf";
    for (char c : text(all)) { if (c == '\n') dos += '\r'; dos += c; }
    CHECK(!parse(dos, &back) && back.size() == 2);

    // Only picture commands: nothing that saves, closes, deletes files, or belongs to the licence.
    for (int c = 0x20000; c < 0x21000; ++c) {
        const std::string t = "SAI2-ACTIONS 1\naction 0 x\n+ command " + std::to_string(c) + "\n";
        CHECK(!parse(t, &back) == (recordable(c) && !own_filter(c)));
    }
    for (int c : {0x200ae, 0x200af, 0x200b3, 0x200ba, 0x201d9, 0x200d5, 0x200d6, 0x20115}) CHECK(!recordable(c));

    // Broken files: every one is refused or read, never a crash, and what was there stays when refused.
    const std::string whole = text(all);
    back = {Action(), Action(), Action()};
    for (const char* t : {"", "x", "SAI2-ACTIONS 2\n", "SAI2-ACTIONS 1\n+ stamp\n", "SAI2-ACTIONS 1\naction x y\n", "SAI2-ACTIONS 1\naction 0 a\n+ layer 2 101\n", "SAI2-ACTIONS 1\naction 0 a\n+ layer 3 1\n", "SAI2-ACTIONS 1\naction 0 a\n+ sai 131444 0g\n",
                          "SAI2-ACTIONS 1\naction 0 a\n+ filter plugin.box 6 0\n", "SAI2-ACTIONS 1\naction 0 a\n+ filter plugin.box 6 0 0 0\n", "SAI2-ACTIONS 1\naction 0 a\n+ filter plugin.none 6 0 0\n", "SAI2-ACTIONS 1\naction 0 a\n+ stamp 1\n", "SAI2-ACTIONS 1\naction 0 a\n+ go 0\n"}) {
        CHECK(parse(t, &back));
        CHECK(back.size() == 3);
    }
    for (size_t i = 0; i < whole.size(); i += 3) { std::string t = whole.substr(0, i); parse(t, &back); t = whole; t[i] = char(t[i] ^ 0x15); parse(t, &back); t.erase(i, 5); parse(t, &back); ++good; }

    CHECK(key_name(0) == L"" && key_name(0x370) == L"Ctrl+Shift+F1" && key_name(0x441) == L"Alt+A");
    CHECK(known_property(MODE, 34) && !known_property(MODE, 35) && !known_property(3, 0) && !known_property(9, 0) && !known_property(CLIP, 2));
    printf("action: %d good, %d bad\n", good, bad);
    return bad != 0;
}
