#pragma once
// What was drawn on which day: time, strokes, undos, strokes per brush. No Windows calls, testable alone.
#include <stdint.h>
#include <map>
#include <string>
#include <vector>

namespace diary {

struct Day {
    int date = 0;                               // 20261226
    int64_t active = 0, idle = 0;               // milliseconds
    int strokes = 0, undos = 0;
    std::map<std::string, int> brush;           // UTF-8 name: strokes
    void add(const Day& d);
};

struct Sample {                                 // what SAI2 looks like at one moment
    const void* canvas = nullptr;               // null: none open
    uint32_t last = 0, place = 0;               // number of the newest undo entry ever made; how many are not taken back
    int strokes = 0;                            // brush strokes among the entries newer than the last sample
    std::string brush;
    bool working = false;                       // SAI2 is in front and there was input a short time ago
    int date = 0;
    int64_t ms = 0;                             // a clock that only goes forward
};

class Book {
public:
    void sample(const Sample& s);
    uint32_t seen(const void* canvas) const;    // the newest entry already counted for it, 0: not known yet
    const std::vector<Day>& days() const { return all; }
    Day day(int date) const;
    Day last(int date, int days) const;         // date and the days before it, by the calendar
    Day total() const;
    std::string text() const;
    bool read(const std::string& text);         // false: damaged; what could be read is kept
    bool changed = false;
private:
    struct Canvas { uint32_t last, place; };
    std::map<const void*, Canvas> canvases;
    std::vector<Day> all;                       // oldest first
    int64_t before = -1;
    Day& at(int date);
};
int back(int date, int days);                   // so many days earlier
std::string clock(int64_t ms);                  // 1:05 hours and minutes

}  // namespace diary
