#include "diary.h"
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>

namespace diary {

void Day::add(const Day& d) {
    active += d.active; idle += d.idle; strokes += d.strokes; undos += d.undos;
    for (auto& b : d.brush) brush[b.first] += b.second;
}

Day& Book::at(int date) {
    auto i = std::lower_bound(all.begin(), all.end(), date, [](const Day& d, int v) { return d.date < v; });
    if (i == all.end() || i->date != date) { Day d; d.date = date; i = all.insert(i, d); }
    return *i;
}

uint32_t Book::seen(const void* c) const { auto i = canvases.find(c); return i == canvases.end() ? 0 : i->second.last; }

void Book::sample(const Sample& s) {
    const int64_t gone = before < 0 ? 0 : s.ms - before;
    before = s.ms;
    if (!s.canvas) return;
    // A long gap means the computer slept or SAI2 was busy: not counted as work.
    if (gone > 0 && gone < 5000) { (s.working ? at(s.date).active : at(s.date).idle) += gone; changed = true; }
    auto i = canvases.find(s.canvas);
    if (i == canvases.end() || s.last < i->second.last) { canvases[s.canvas] = {s.last, s.place}; if (canvases.size() > 64) { canvases.clear(); canvases[s.canvas] = {s.last, s.place}; } return; }
    Canvas& c = i->second;
    const uint32_t made = s.last - c.last;
    if (!made && s.place == c.place) return;
    if (made > 10000) { c = {s.last, s.place}; return; }        // another canvas in the same place
    Day& d = at(s.date);
    d.strokes += s.strokes;
    if (s.strokes && !s.brush.empty()) d.brush[s.brush] += s.strokes;
    const int64_t taken = int64_t(c.place) + made - s.place;
    if (taken > 0 && taken < 10000) d.undos += int(taken);
    c = {s.last, s.place};
    changed = true;
}

Day Book::day(int date) const { for (auto& d : all) if (d.date == date) return d; Day d; d.date = date; return d; }
Day Book::total() const { Day t; for (auto& d : all) t.add(d); return t; }
Day Book::last(int date, int days) const { Day t; const int from = back(date, days - 1); for (auto& d : all) if (d.date >= from && d.date <= date) t.add(d); return t; }

std::string Book::text() const {
    std::string s = "SAI2 drawing diary 1\n";
    for (size_t i = all.size() > 1500 ? all.size() - 1500 : 0; i < all.size(); ++i) {
        const Day& d = all[i];
        char b[160];
        snprintf(b, sizeof b, "day %d %lld %lld %d %d\n", d.date, static_cast<long long>(d.active), static_cast<long long>(d.idle), d.strokes, d.undos);
        s += b;
        for (auto& k : d.brush) s += "  " + std::to_string(k.second) + " " + k.first + "\n";
    }
    return s;
}

bool Book::read(const std::string& t) {
    all.clear();
    if (t.compare(0, 20, "SAI2 drawing diary 1")) return false;
    bool good = true;
    Day* now = nullptr;
    for (size_t a = t.find('\n'); a != std::string::npos && a + 1 < t.size();) {
        const size_t b = t.find('\n', a + 1);
        std::string line = t.substr(a + 1, b == std::string::npos ? b : b - a - 1);
        a = b;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        long long active, idle;
        int date, strokes, undos, used = 0;
        if (sscanf(line.c_str(), "day %d %lld %lld %d %d%n", &date, &active, &idle, &strokes, &undos, &used) == 5 && size_t(used) == line.size() && date > 20000000 && date < 30000000 && active >= 0 && idle >= 0 && strokes >= 0 && undos >= 0) {
            now = &at(date);
            now->active = active; now->idle = idle; now->strokes = strokes; now->undos = undos;
        } else if (now && line.size() > 4 && !line.compare(0, 2, "  ")) {
            char* end;
            const long n = strtol(line.c_str() + 2, &end, 10);
            if (*end == ' ' && end[1] && n > 0) now->brush[end + 1] = int(n); else good = false;
        } else good = false;
    }
    return good;
}

int back(int date, int days) {
    // Through the count of days since a fixed one.
    int y = date / 10000, m = date / 100 % 100, d = date % 100;
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int z = era * 146097 + doe - days;
    const int e = z / 146097, o = z - e * 146097, yy = (o - o / 1460 + o / 36524 - o / 146096) / 365, dy = o - (365 * yy + yy / 4 - yy / 100), mp = (5 * dy + 2) / 153;
    m = mp < 10 ? mp + 3 : mp - 9;
    return (yy + e * 400 + (m <= 2)) * 10000 + m * 100 + dy - (153 * mp + 2) / 5 + 1;
}

std::string clock(int64_t ms) {
    char b[40];
    snprintf(b, sizeof b, "%lld:%02d", static_cast<long long>(ms / 3600000), int(ms / 60000 % 60));
    return b;
}

}  // namespace diary
