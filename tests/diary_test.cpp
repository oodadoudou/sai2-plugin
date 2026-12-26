#include <stdio.h>
#include "../src/core/diary.h"
using namespace diary;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
int main() {
    CHECK(back(20261226, 0) == 20261226 && back(20261226, 26) == 20261130 && back(20270101, 1) == 20261231 && back(20280301, 1) == 20280229 && back(20270301, 1) == 20270228 && back(20261226, 365) == 20251226);
    CHECK(clock(0) == "0:00" && clock(3900000) == "1:05" && clock(90000000) == "25:00");
    Book b; int c1 = 0, c2 = 0; int64_t t = 1000; const int today = 20261226;
    auto step = [&](const void* c, uint32_t last, uint32_t place, int strokes, const char* brush, bool work = true) { Sample s; s.canvas = c; s.last = last; s.place = place; s.strokes = strokes; s.brush = brush; s.working = work; s.date = today; s.ms = t += 100; b.sample(s); };
    step(&c1, 50, 12, 9, "a"); CHECK(b.day(today).strokes == 0 && b.seen(&c1) == 50 && b.seen(&c2) == 0);       // what was there before is not counted
    step(&c1, 51, 13, 1, "铅笔"); step(&c1, 53, 15, 2, "橡皮擦"); step(&c1, 53, 14, 0, "铅笔"); step(&c1, 53, 12, 0, ""); step(&c1, 53, 13, 0, ""); CHECK(b.day(today).strokes == 3 && b.day(today).undos == 3 && b.day(today).brush["铅笔"] == 1);
    step(&c1, 54, 13, 1, "铅笔"); CHECK(b.day(today).undos == 4);                     // a stroke and its undo between two looks
    step(&c1, 55, 14, 0, "铅笔"); CHECK(b.day(today).strokes == 4);                   // a new layer is no stroke
    step(&c2, 3, 3, 3, "x"); step(&c2, 4, 4, 1, "x"); step(&c1, 55, 14, 0, ""); CHECK(b.day(today).strokes == 5 && b.day(today).undos == 4);     // going from canvas to canvas counts nothing twice
    step(&c1, 2, 1, 2, "x"); CHECK(b.day(today).strokes == 5 && b.seen(&c1) == 2);     // a new canvas at the same address
    const int64_t act = b.day(today).active; step(nullptr, 0, 0, 0, ""); step(&c1, 2, 1, 0, "", false); CHECK(b.day(today).active == act && b.day(today).idle == 100); t += 60000; step(&c1, 2, 1, 0, ""); CHECK(b.day(today).active == act);
    Book r; const std::string s = b.text(); CHECK(r.read(s) && r.text() == s && r.total().strokes == 5 && r.day(today).brush["铅笔"] == 2); CHECK(!r.read("nonsense") && r.days().empty()); CHECK(!r.read(s + "day x\n  -3 q\n") && r.total().strokes == 5);
    for (size_t i = 0; i < s.size(); ++i) { r.read(s.substr(0, i)); std::string q = s; q[i] = '\xff'; r.read(q); } ++checks;
    Book w; CHECK(w.read("SAI2 drawing diary 1\nday 20261220 60000 0 5 1\n  5 A\nday 20261219 60000 0 7 0\nday 20261226 1000 5 2 0\n") && w.last(today, 7).strokes == 7 && w.last(today, 8).strokes == 14 && w.total().brush["A"] == 5 && w.days()[0].date == 20261219);
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
