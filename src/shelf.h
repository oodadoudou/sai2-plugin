#pragma once
#include <windows.h>
#include <stdint.h>
#include <string>
#include <vector>
#include "core/goods.h"

namespace shelf {
enum Finish { MATTE, GLOSS, RAINBOW, GLITTER, FINISHES };
enum Foil { OWN, GOLD, SILVER, ROSE, LASER, FOILS };
struct View {
    float yaw = 0.45f, pitch = 0.2f, zoom = 1, x = 0, y = 0;
    float lamp = 0, art_x = 0, art_y = 0, art_zoom = 1;
    uint32_t body = 0xf4f1ea, back = 0x2b322f;
    int finish = MATTE, foil = OWN;
    bool floor = true, clear = false, line = false;
};
class Shelf {
public:
    bool open();
    void close();
    bool is_open() const { return in != nullptr; }
    void put(const goods::Thing& t);
    View framed(const View& v, float yaw, float pitch, int w, int h) const;
    void print(const uint32_t* px, int w, int h, const uint8_t* foil);
    bool draw(const View& v, int w, int h, std::vector<uint32_t>* px);
    struct Inner;
private:
    Inner* in = nullptr;
};
}  // namespace shelf
