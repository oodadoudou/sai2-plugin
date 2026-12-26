#include <stdio.h>
#include <stdlib.h>
#include "../src/core/box_math.h"
using namespace box;
static int failed, checks;
#define CHECK(x) do { ++checks; if (!(x)) { if (++failed < 20) printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool near(P a, P b, double e = 1e-6) { return fabs(a.x - b.x) < e && fabs(a.y - b.y) < e; }
static double part() { return rand() / double(RAND_MAX); }
int main() {
    const P r[4] = {{0, 0}, {100, 0}, {100, 40}, {0, 40}};
    CHECK(parallelogram(r)); const P bent[4] = {{0, 0}, {100, 0}, {90, 40}, {0, 40}}; CHECK(!parallelogram(bent));
    std::vector<P> h = hull({{0, 0}, {5, 5}, {10, 0}, {10, 10}, {0, 10}, {5, 0}, {5, 9}}); CHECK(h.size() == 4);
    // A thin line lying at 45 degrees: a frame turned by 45 fits it closely.
    P a[4] = {{0, 0}, {100, 0}, {100, 100}, {0, 100}}, b[4]; for (int i = 0; i < 4; ++i) b[i] = a[i];
    std::vector<P> line = {{0, 2}, {2, 0}, {100, 98}, {98, 100}};
    CHECK(turn(a, b, line, atan(1))); const P side = b[3] - b[0]; CHECK(fabs(sqrt(dot(side, side)) - 2 * sqrt(2)) < 1e-6); for (int i = 0; i < 4; ++i) CHECK(near(a[i], b[i]));
    srand(3);
    for (int n = 0; n < 5000; ++n) {
        P from[4] = {{0, 0}, {50 + 900 * part(), 0}, {0, 0}, {0, 50 + 900 * part()}}; from[2] = from[1] + from[3];
        std::vector<P> all; for (int i = 0; i < 30; ++i) all.push_back({from[2].x * part(), from[2].y * part()}); all = hull(all);
        const P o = {part() * 500, part() * 500}, u = turned({80 + 600 * part(), 0}, 7 * part()), v = turned({0, (rand() & 1 ? 1 : -1) * (80 + 600 * part())}, atan2(u.y, u.x) + part() - .5);
        P to[4] = {o, o + u, o + u + v, o + v}, f2[4], t2[4]; for (int i = 0; i < 4; ++i) { f2[i] = from[i]; t2[i] = to[i]; }
        const double by = 6.3 * part() - 3.1; if (!turn(f2, t2, all, by)) { CHECK(false); continue; }
        for (int i = 0; i < 5; ++i) { const P p = {300 * part(), 300 * part()}; CHECK(near(carry(from, to, p), carry(f2, t2, p), 1e-5)); }     // nothing moves
        const P e = t2[1] - t2[0], g = t2[3] - t2[0], was = to[1] - to[0], w = to[3] - to[0];
        CHECK(fabs(dot(e, g)) < 1e-5 * (dot(e, e) + dot(g, g))); CHECK(cross(e, g) * cross(was, w) > 0);
        const double d = atan2(cross(was, e), dot(was, e)) - by; CHECK(fabs(sin(d)) < 1e-6 && cos(d) > 0);
        for (P p : all) { const P q = carry(from, to, p) - t2[0]; CHECK(dot(q, e) > -1e-4 && dot(q, e) < dot(e, e) + 1e-4 * dot(e, e) + 1 && dot(q, g) > -1e-2 && dot(q, g) < dot(g, g) * 1.0001 + 1); }
    }
    printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
