#pragma once
#include <functional>
#include <string>
#include <vector>
#include "icon.h"

namespace board {
struct Item {
    int id = 0;
    icon::Id icon = icon::NONE;
    std::wstring name;
    bool on = false, can = true;
    std::wstring keys = L"";
    std::vector<uint32_t> strip = {};
    std::wstring help = L"";
};
struct Part {
    enum Shape { TILES, COLUMN, LIST } shape = TILES;
    std::wstring title = L"";
    std::vector<Item> items = {};
};
typedef std::vector<Part> Parts;
typedef std::function<bool(int id, Parts* parts)> Stay;

int pick(HWND owner, const RECT& anchor, Parts parts, const Stay& stay = nullptr, bool right = false);
int pick_at(HWND owner, POINT client, Parts parts, const Stay& stay = nullptr);
int pick_under(HWND owner, const RECT& client, Parts parts, const Stay& stay = nullptr);
void close();
}
