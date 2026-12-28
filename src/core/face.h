#pragma once
#include "clay.h"

namespace clay {
enum Feature { EYE_WIDE, EYE_HIGH, EYE_APART, EYE_AT, EYE_TILT, LID_BOW, LID_OVER, IRIS, GLINT, LASH, LASHES, BROW_TILT, BROW_UP, LIPS_WIDE, LIPS_BOW, LIPS_AT, BLUSH, FADE, LASH_LOW, BROW_THICK, FEATURES };
enum Tint { T_LASH, T_RIM, T_DARK, T_IRIS, T_LIGHT, T_PUPIL, T_GLINT, T_WHITE, T_BROW, T_LIPS, T_BLUSH, TINTS };
struct Trait { const wchar_t* name; float low, high, usual; int shown; };
struct Dye { const wchar_t* name; uint32_t usual; };
extern const Trait TRAITS[FEATURES];
extern const Dye DYES[TINTS];
struct Face {
    float v[FEATURES];
    uint32_t c[TINTS];
    float tall = 1;
    Face();
    void settle();
    bool set(const std::wstring& name, const std::wstring& value);
    bool operator==(const Face& o) const;
};
enum Spot { NOWHERE, ON_EYE, ON_BROW, ON_LIPS };
int spot(const Face& f, float u, float v, bool* right = nullptr);
Picture draw(const Face& f, int wide = 2048);
std::shared_ptr<const Picture> drawn(const Face& f);
std::wstring words(const Face& f);
bool read(const std::wstring& text, Face* f);
bool give_face(const Mesh& m, int part, const Face& like, Print* out);
}
