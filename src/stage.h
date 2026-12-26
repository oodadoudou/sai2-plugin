#pragma once
// The clay on the graphics card. All calls to it happen on a thread of its own; the window only leaves messages.
#include <windows.h>
#include <stdint.h>
#include <vector>
#include "core/clay.h"

namespace stage {
enum Style { GREY, LINES, COLOR, STYLES };
constexpr float DISTANCE = 4.2f;                // how far the eye is when a whole model fills the picture, for a view of `angle()`

struct View {
    clay::Look look;
    int style = GREY;
    uint32_t back = 0x303030;                   // behind it, 0x00RRGGBB
    uint32_t line = 0x201c1a;
    bool ring = false;                          // the brush on the surface
    clay::V at, normal;
    float radius = 0;
    bool mirror = false;                        // and on the other side
    bool lamp = false;                          // shows where the light comes from
    RECT frame{};                               // what goes to the canvas, in pixels of the window; empty: none
};
struct Camera {                                 // from the clay to the eye and back
    float r[9];                                 // turn, row by row
    float distance, half;                       // of the eye to the middle; half the picture's height at distance 1
    float x, y;                                 // shifted, in half heights
    explicit Camera(const clay::Look& l);
    clay::V to_eye(clay::V v) const { return {r[0] * v.x + r[1] * v.y + r[2] * v.z, r[3] * v.x + r[4] * v.y + r[5] * v.z, r[6] * v.x + r[7] * v.y + r[8] * v.z}; }
    clay::V from_eye(clay::V v) const { return {r[0] * v.x + r[3] * v.y + r[6] * v.z, r[1] * v.x + r[4] * v.y + r[7] * v.z, r[2] * v.x + r[5] * v.y + r[8] * v.z}; }
    // u, v: from the middle of the picture, in half heights, v upwards.
    void ray(float u, float v, clay::V* from, clay::V* way) const;
};
void turn(clay::Look* l, float dx, float dy);           // like rolling a ball under the hand; radians
void side(clay::Look* l, float yaw, float pitch);       // looked at from there

class Stage {
public:
    bool open(HWND window);                     // null: only pictures. False: no graphics card would do it, not even a slow one
    void close();
    bool is_open() const { return thread != nullptr; }
    bool lost();                                // it has stopped working: open it again
    void show(const View& v, int w, int h);     // the newest one wins
    void update(clay::Work& w);                 // takes over what became stale
    // b, g, r, alpha up to 16384, colour multiplied by alpha; without the background. The middle and the scale are
    // those of `part` of a window w x h. Waits.
    bool picture(const View& v, int w, int h, const RECT& part, int pw, int ph, std::vector<uint16_t>* px);
    const wchar_t* card() const { return name; }
    struct Inner;

private:
    HANDLE thread = nullptr;
    Inner* in = nullptr;
    wchar_t name[128] = {};
};
}  // namespace stage
