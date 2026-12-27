#pragma once
#include <windows.h>
#include <stdint.h>
#include <functional>
#include <string>
#include <vector>
#include "core/film.h"
#include "win.h"

namespace cels {
struct Sheet {
    bool open = false, same = false, layer = false;
    uint64_t mark = 0, rest = 0;
    int w = 0, h = 0, track = -1, cel = -1;
    uint32_t chosen = 0;
    std::wstring name;
    std::vector<film::Track> tracks;
};
void look(uint64_t known, Sheet* out);

bool show(const std::vector<uint32_t>& ids, bool all);
bool go(uint32_t id, const std::wstring& hint);

bool read(std::function<bool()> f, DWORD limit = 20000);
bool picture(const std::vector<uint32_t>& ids, int longest, win::Picture* out);
bool alone(uint32_t id, int longest, win::Picture* out);
bool drawn(win::Picture* out);
struct Parts { int w = 0, h = 0; std::vector<uint32_t> below, above; std::vector<uint16_t> own; };
bool parts(uint32_t id, const std::vector<uint32_t>& ids, int longest, Parts* out);

bool start();
bool add(uint32_t beside);
bool copy(uint32_t id);
bool remove(uint32_t id);
bool move(uint32_t id, uint32_t beside, bool above);
bool rename(uint32_t id, const std::wstring& name);
bool holds(const std::vector<uint32_t>& ids, int hold);
bool reverse(const std::vector<uint32_t>& ids);
bool animate(uint32_t id, const film::Move& move, int count);
bool spread(const wchar_t* step, const std::wstring& name, int count, const std::function<bool(int, std::vector<uint16_t>*)>& make);
std::vector<uint32_t> named(const std::wstring& part);
std::vector<uint32_t> hide(const std::vector<uint32_t>& ids);
void unhide(const std::vector<uint32_t>& ids);
void veil(const std::vector<uint32_t>& ids);
void lift();
}  // namespace cels
