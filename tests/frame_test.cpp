#include <stdio.h>
#include <stdlib.h>
#include "../src/core/frame_math.h"
using namespace frame;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool is(const Rect& r, double a, double b, double c, double d) { const bool ok = r.left == a && r.top == b && r.right == c && r.bottom == d; if (!ok) printf("%g %g %g %g\n", r.left, r.top, r.right, r.bottom); return ok; }
int main() {
    const Rect c = {0, 0, 1000, 600};
    CHECK(hit(c, 2, 3, 10) == 0 && hit(c, 500, -4, 10) == 1 && hit(c, 998, 4, 10) == 2 && hit(c, 1003, 200, 10) == 3 && hit(c, 1000, 600, 10) == 4 && hit(c, 700, 603, 10) == 5 && hit(c, 0, 600, 10) == 6 && hit(c, -3, 300, 10) == 7 && hit(c, 500, 300, 10) == INSIDE && hit(c, -50, 300, 10) == -1);
    CHECK(is(drag(c, 3, 200.4, 77, 0, c, 5), 0, 0, 1200, 600)); CHECK(is(drag(c, 0, -100, -50, 0, c, 5), -100, -50, 1000, 600)); CHECK(is(drag(c, 5, 9, -200, 0, c, 5), 0, 0, 1000, 400));
    CHECK(is(drag(c, 3, 3, 0, 0, c, 5), 0, 0, 1000, 600));                                      // close to where it was: exactly there
    CHECK(is(drag(c, 3, 100, 0, FROM_MIDDLE, c, 5), -100, 0, 1100, 600)); CHECK(is(drag(c, 4, 500, 10, SAME_SHAPE, c, 5), 0, 0, 1500, 900)); CHECK(is(drag(c, 4, 250, 0, SAME_SHAPE | FROM_MIDDLE, c, 5), -250, -150, 1250, 750));
    CHECK(is(drag(c, 3, 500, 0, SAME_SHAPE, c, 5), 0, -150, 1500, 750)); CHECK(is(drag(c, 6, -500, 0, SAME_SHAPE, c, 5), -500, 0, 1000, 900));
    CHECK(is(drag(c, INSIDE, 40, -30, 0, c, 5), 40, -30, 1040, 570)); CHECK(is(drag({100, 100, 300, 300}, INSIDE, -97, 298, 0, c, 5), 0, 400, 200, 600));
    CHECK(is(drag(c, 3, -5000, 0, 0, c, 5), 0, 0, 1, 600)); CHECK(drag(c, 3, 1e9, 0, 0, c, 5).right == LARGEST);
    srand(1); for (int i = 0; i < 20000; ++i) { const Rect a = {double(rand() % 100), double(rand() % 100), double(200 + rand() % 3000), double(200 + rand() % 3000)}; const int part = rand() % 9, how = rand() % 4; const Rect r = drag(a, part, rand() % 9000 - 4500 + .3, rand() % 9000 - 4500 + .7, how, c, 5); const double w = r.right - r.left, h = r.bottom - r.top;
        CHECK(w >= 1 && h >= 1 && w <= LARGEST && h <= LARGEST && w == floor(w) && h == floor(h) && r.left == floor(r.left) && r.top == floor(r.top)); if (part < 8 && how & SAME_SHAPE && w > 100 && h > 100) CHECK(fabs(w / h / ((a.right - a.left) / (a.bottom - a.top)) - 1) < 0.02); }
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
