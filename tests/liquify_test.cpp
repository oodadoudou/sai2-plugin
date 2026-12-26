#include <math.h>
#include <stdio.h>
#include <windows.h>
#include <algorithm>
#include "../src/core/liquify.h"
using namespace liquify;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool near_to(float a, float b, float by = 0.05f) { return fabsf(a - b) <= by; }
int main() {
    Field f; f.start(1000, 700); CHECK(f.ready() && !f.moved() && f.still(0, 0, 1000, 700)); Vec d = f.at(300.5f, 200.5f); CHECK(d.x == 0 && d.y == 0);
    // Push to the right: the middle now shows what was to its left; beyond the brush nothing changes.
    f.stroke(); Box b = f.dab(PUSH, 400, 300, 80, 1, {10, 0}); d = f.at(400, 300); CHECK(near_to(d.x, -10) && near_to(d.y, 0));
    CHECK(b.left <= 322 && b.right >= 478 && b.left > 300 && b.right < 500); CHECK(f.at(400, 385).x == 0 && f.at(490, 300).x == 0 && f.still(0, 0, 200, 200) && !f.still(380, 280, 420, 320));
    for (int i = 1; i < 6; ++i) f.dab(PUSH, 400 + 10.0f * float(i), 300, 80, 1, {10, 0});
    d = f.at(460, 300); CHECK(d.x < -45 && d.x > -61);                      // the paint follows the brush
    b = f.undo(); CHECK(f.at(400, 300).x == 0 && f.at(460, 300).x == 0 && f.still(0, 0, 1000, 700) && !f.moved() && b.left <= 322 && b.right >= 530);
    CHECK(f.undo().empty());
    // Bigger: places near the middle take their colour from closer in. Smaller: from farther out.
    f.stroke(); f.dab(BLOAT, 500, 350, 100, 0.3f); CHECK(near_to(f.at(500, 350).x, 0) && f.at(530, 350).x < -5 && f.at(470, 350).x > 5 && f.at(500, 380).y < -5);
    f.stroke(); f.clear(); f.dab(PINCH, 500, 350, 100, 0.3f); CHECK(f.at(530, 350).x > 5 && f.at(500, 320).y < -5); f.clear();
    // Clockwise on the screen: what was on top moves to the right.
    f.dab(CLOCKWISE, 500, 350, 100, 0.5f); d = f.at(530, 350); CHECK(d.y < -5); f.clear(); f.dab(COUNTER, 500, 350, 100, 0.5f); CHECK(f.at(530, 350).y > 5); f.clear();
    // Turning there and back ends near the start.
    f.dab(CLOCKWISE, 500, 350, 100, 0.4f); f.dab(COUNTER, 500, 350, 100, 0.4f); d = f.at(530, 370); CHECK(near_to(d.x, 0, 0.1f) && near_to(d.y, 0, 0.1f)); f.clear();
    // Restoring and smoothing.
    f.dab(PUSH, 400, 300, 80, 1, {40, 0}); const float was = f.at(400, 300).x; f.dab(RESTORE, 400, 300, 80, 0.5f); CHECK(near_to(f.at(400, 300).x, was / 2)); for (int i = 0; i < 40; ++i) f.dab(RESTORE, 400, 300, 120, 0.5f); CHECK(near_to(f.at(400, 300).x, 0)); f.clear();
    f.dab(PUSH, 400, 300, 30, 1, {20, 0}); const float steep = fabsf(f.at(400, 300).x - f.at(415, 300).x); for (int i = 0; i < 30; ++i) f.dab(SMOOTH, 400, 300, 80, 1); CHECK(fabsf(f.at(400, 300).x - f.at(415, 300).x) < steep * 0.7f); f.clear(); CHECK(f.all().empty());
    // Rubbing out: x is how much is gone. Going over it again in one stroke takes no more; a new stroke does; undo brings it back.
    f.stroke(); f.dab(RUB, 400, 300, 60, 0.5f, {1, 0}); CHECK(near_to(f.at(400, 300).x, 0.5f)); for (int i = 0; i < 5; ++i) f.dab(RUB, 400, 300, 60, 0.5f, {1, 0}); CHECK(near_to(f.at(400, 300).x, 0.5f)); CHECK(f.at(470, 300).x == 0 && f.still(0, 0, 300, 200) && !f.still(390, 290, 410, 310));
    f.stroke(); f.dab(RUB, 400, 300, 60, 0.5f, {1, 0}); CHECK(near_to(f.at(400, 300).x, 0.75f)); f.undo(); CHECK(near_to(f.at(400, 300).x, 0.5f)); f.undo(); CHECK(f.at(400, 300).x == 0 && !f.moved());
    f.stroke(); f.dab(RUB, 400, 300, 60, 1, {0, 0}); const float soft = f.at(440, 300).x; CHECK(soft > 0.01f && soft < 0.9f); f.clear(); f.stroke(); f.dab(RUB, 400, 300, 60, 1, {1, 0}); CHECK(f.at(440, 300).x > soft && f.at(400, 300).x > 0.99f && f.at(400, 300).x <= 1); f.clear();
    // Edges, corners, outside, silly sizes: no crash, values stay finite.
    srand(3); for (int i = 0; i < 4000; ++i) { if (i % 9 == 0) f.stroke(); f.dab(Mode(rand() % MODES), float(rand() % 1200 - 100), float(rand() % 900 - 100), float(rand() % 300) / 2, float(rand() % 100) / 100, {float(rand() % 41 - 20), float(rand() % 41 - 20)}); if (i % 50 == 49) f.undo(); }
    bool ok = true; for (int y = 0; y < 700; y += 3) for (int x = 0; x < 1000; x += 3) { d = f.at(float(x), float(y)); ok &= fabsf(d.x) < 1e5f && fabsf(d.y) < 1e5f; } CHECK(ok); printf("%.0f MB\n", double(f.memory()) / 1e6);
    while (f.moved()) f.undo();
    f.start(1, 1); f.dab(PUSH, 0, 0, 50, 1, {3, 3}); f.at(0, 0);
    // Speed on a large picture.
    LARGE_INTEGER q, a, z; QueryPerformanceFrequency(&q); f.start(4000, 2800); QueryPerformanceCounter(&a); f.stroke(); for (int i = 0; i < 50; ++i) f.dab(PUSH, 1000 + float(i) * 20, 1400, 200, 1, {20, 5}); QueryPerformanceCounter(&z); printf("push, radius 200: %.2f ms a dab, %.0f MB\n", double(z.QuadPart - a.QuadPart) * 1e3 / double(q.QuadPart) / 50, double(f.memory()) / 1e6);
    f.start(20000, 15000); CHECK(f.memory() < 60e6);
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
