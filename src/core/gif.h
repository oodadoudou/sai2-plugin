#pragma once
// Writes moving GIF files. No Windows calls, testable alone.
#include <stdint.h>
#include <string>
#include <vector>

namespace gif {
class Writer {
public:
    Writer(int w, int h, int rounds = 0);               // 0: it goes round for ever
    void add(const uint32_t* px, int hundredths);       // 0xAARRGGBB; less than half opaque: see-through
    std::string done();
private:
    int w_, h_;
    std::string out_;
    size_t last_ = 0;       // where the last frame says what happens to it afterwards
};
}  // namespace gif
