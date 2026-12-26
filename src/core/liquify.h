#pragma once
// Pushing paint around: a map of where each place of the picture takes its colour from.
// One thread changes it while others may read; a half-made dab is drawn again right after.
#include <stdint.h>
#include <deque>
#include <memory>
#include <unordered_map>
#include <vector>

namespace liquify {

enum Mode { PUSH, BLOAT, PINCH, CLOCKWISE, COUNTER, RESTORE, SMOOTH, MODES, RUB = MODES };     // RUB: x is not a way but how much is gone, 0..1; move.x is how hard its edge is
struct Vec { float x, y; };
struct Box {                        // canvas pixels, right and bottom not included
    int left = 0, top = 0, right = 0, bottom = 0;
    bool empty() const { return left >= right || top >= bottom; }
    void add(const Box& b);
};

class Field {
public:
    void start(int width, int height);      // nothing moved
    bool ready() const { return !node.empty(); }
    void stroke();                          // what follows is one step for undo()
    // One touch of the brush at (x, y). move is only for PUSH; amount 0..1; returns what changed.
    Box dab(Mode mode, float x, float y, float radius, float amount, Vec move = {0, 0});
    Box undo();                             // the last stroke
    Box clear();
    bool moved() const { return !steps.empty(); }
    Box all() const { return touched; }     // everything that was ever moved
    Vec at(float x, float y) const;         // add this to a place to find where its colour comes from
    bool still(int left, int top, int right, int bottom) const;     // nothing moved in there
    size_t memory() const;
private:
    enum { BLOCK = 32, KEEP = 40 };
    int w = 0, h = 0, step = 2, nx = 0, ny = 0, bx = 0;
    std::vector<Vec> node, scratch;
    std::vector<uint8_t> dirty;             // per block of nodes: something is not zero, or was not
    struct Step { std::unordered_map<int, std::unique_ptr<Vec[]>> was; Box area; };
    std::deque<Step> steps;
    bool fresh = false;
    Box touched;
    void save(int block);
};

}  // namespace liquify
