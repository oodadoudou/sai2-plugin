#include "film.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <numeric>
#include <thread>

namespace film {
namespace {
constexpr float TURN = 6.2831853f;
constexpr int LONGEST_ROUND = 240;
const wchar_t WORD[] = L"动画";
}

int Track::length() const { int n = 0; for (const Cel& c : cels) n += c.hold; return n; }
int Track::at(int tick) const {
    const int n = length();
    if (!n) return -1;
    tick %= n;
    for (size_t i = 0; i < cels.size(); ++i) { if (tick < cels[i].hold) return int(i); tick -= cels[i].hold; }
    return -1;
}
int Track::start(int cel) const { int n = 0; for (int i = 0; i < cel && i < int(cels.size()); ++i) n += cels[size_t(i)].hold; return n; }

int hold_of(const std::wstring& name, std::wstring* plain) {
    size_t i = name.size();
    while (i && name[i - 1] >= L'0' && name[i - 1] <= L'9') --i;
    const size_t digits = name.size() - i;
    if (digits && digits < 4 && i && name[i - 1] == L'\u00d7') {
        const int n = std::stoi(name.substr(i));
        if (n >= 1 && n <= MOST_HOLD) {
            size_t end = i - 1;
            while (end && name[end - 1] == L' ') --end;
            if (plain) *plain = name.substr(0, end);
            return n;
        }
    }
    if (plain) *plain = name;
    return 1;
}
std::wstring with_hold(const std::wstring& plain, int hold) { return hold > 1 ? plain + (plain.empty() ? L"\u00d7" : L" \u00d7") + std::to_wstring(std::min(hold, MOST_HOLD)) : plain; }
bool is_track(const std::wstring& name) { return name.find(WORD) != std::wstring::npos; }
std::wstring as_track(const std::wstring& name) { return is_track(name) ? name : name.empty() ? WORD : name + L" " + WORD; }
std::wstring next_name(const std::vector<std::wstring>& names) {
    int most = 0;
    for (const std::wstring& n : names) if (!n.empty() && n.size() < 6 && std::all_of(n.begin(), n.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) most = std::max(most, std::stoi(n));
    return std::to_wstring(std::max(most, int(names.size())) + 1);
}

int total(const std::vector<Track>& tracks) {
    int all = 1, longest = 0;
    for (const Track& t : tracks) if (const int n = t.length()) {
        longest = std::max(longest, n);
        if (all <= LONGEST_ROUND) all = all / std::gcd(all, n) * n;
    }
    return !longest ? 0 : all <= LONGEST_ROUND ? all : longest;
}
std::vector<Shot> shots(const std::vector<Track>& tracks) {
    std::vector<Shot> out;
    const int n = total(tracks);
    for (int i = 0; i < n; ++i) {
        Shot s;
        for (const Track& t : tracks) s.cel.push_back(t.at(i));
        s.start = i; s.ticks = 1;
        if (!out.empty() && out.back().cel == s.cel) ++out.back().ticks; else out.push_back(std::move(s));
    }
    return out;
}
std::vector<int> order(int n, int mode) {
    std::vector<int> o(size_t(std::max(0, n)));
    std::iota(o.begin(), o.end(), 0);
    if (mode == BACK_AND_FORTH) for (int i = n - 2; i > 0; --i) o.push_back(i);
    return o;
}
int delay(int from, int to, int fps) { return int((int64_t(to) * 200 + fps) / (2 * fps) - (int64_t(from) * 200 + fps) / (2 * fps)); }

float ease(int how, float t) {
    if (how == STEADY) return t;
    if (how == SPRINGY) { const float u = t - 1; return t <= 0 ? 0 : 1 + 2.70158f * u * u * u + 1.70158f * u * u; }
    return t * t * (3 - 2 * t);
}
std::vector<Still> stills(const Move& m, int count) {
    std::vector<Still> o;
    if (m.way == BLINK) return {{0, std::min(MOST_HOLD, count * 3 * m.pace)}, {0.55f, m.pace}, {1, m.pace}, {0.55f, m.pace}};
    if (m.way == SLIDE) for (int i = 0; i < count; ++i) { const int k = m.enter ? i : count - 1 - i; o.push_back({1 - ease(m.ease, float(k) / float(std::max(1, count - 1))), 1}); }
    else for (int i = 0; i < count; ++i) o.push_back({float(i) / float(count), 1});
    if (m.way == SLIDE && !o.empty()) (m.enter ? o.back() : o.front()).t = 0;
    return o;
}
namespace { float grown(const Move& m, float t) { return std::max(0.02f, 1 + (m.grow - 1) * t); } }
Spot target(const Move& m, const Box& b, float t, Spot p) {
    const float w = b.x1 - b.x0, h = b.y1 - b.y0, cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2, g = grown(m, t), c = cosf(m.angle * t), k = sinf(m.angle * t), x = p.x - cx, y = p.y - cy;
    return {cx + m.dx * w * t + (x * c - y * k) * g, cy + m.dy * h * t + (x * k + y * c) * g};
}
Spot source(const Move& m, const Box& b, float t, Spot p) {
    const float w = b.x1 - b.x0, h = b.y1 - b.y0, s = sinf(TURN * t), rise = (1 - cosf(TURN * t)) / 2, side = std::min(w, h);
    const bool upright = m.side == BELOW || m.side == ABOVE;
    const float root = m.side == BELOW ? b.y1 : m.side == ABOVE ? b.y0 : m.side == LEFT ? b.x0 : b.x1, away = m.side == BELOW || m.side == RIGHT ? -1.0f : 1.0f;
    const float length = upright ? h : w, cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2;
    switch (m.way) {
    case FLOW: {
        const float d = std::max(0.0f, ((upright ? p.y : p.x) - root) * away / length), lag = 0.9f * std::min(d, 1.3f);
        const float by = m.much * 0.3f * length * powf(d, 1.7f) * (s * cosf(lag) - (cosf(TURN * t) - cosf(2 * TURN * t)) * 0.6f * sinf(lag));
        return upright ? Spot{p.x - by, p.y} : Spot{p.x, p.y - by};
    }
    case SWING: {
        const float a = m.much * 0.6f * s, c = cosf(a), k = sinf(a), ox = upright ? cx : root, oy = upright ? root : cy, x = p.x - ox, y = p.y - oy;
        return {ox + x * c + y * k, oy - x * k + y * c};
    }
    case BREATHE: {
        const float along = 1 + m.much * 0.12f * rise, across = 1 + m.much * 0.05f * rise;
        return upright ? Spot{cx + (p.x - cx) / across, root + (p.y - root) / along} : Spot{root + (p.x - root) / along, cy + (p.y - cy) / across};
    }
    case FLOAT: {
        const float by = m.much * 0.25f * side * rise * away;
        return upright ? Spot{p.x, p.y - by} : Spot{p.x - by, p.y};
    }
    case BOUNCE: {
        const float u = (t - 0.2f) / 0.6f, up = u > 0 && u < 1 ? 4 * u * (1 - u) : 0, ground = u <= 0 ? sinf(TURN / 2 * std::max(0.0f, t) / 0.2f) : u >= 1 ? sinf(TURN / 2 * std::min(1.0f, t - 0.8f) / 0.2f) : 0;
        const float along = 1 - m.much * 0.4f * ground + (u > 0 && u < 1 ? m.much * 0.16f * sinf(TURN * u) * sinf(TURN * u) : 0), across = 1 / sqrtf(along), by = m.much * 0.8f * side * up * away;
        return upright ? Spot{cx + (p.x - cx) / across, root + (p.y - by - root) / along} : Spot{root + (p.x - by - root) / along, cy + (p.y - cy) / across};
    }
    case TURNING: {
        const float c = cosf(TURN * t), k = sinf(TURN * t), x = p.x - cx, y = p.y - cy;
        return {cx + x * c + y * k, cy - x * k + y * c};
    }
    case FADE: return p;
    case BLINK: {
        const float open = std::max(0.03f, 1 - m.much * 0.95f * t);
        return upright ? Spot{p.x, root + (p.y - root) / open} : Spot{root + (p.x - root) / open, p.y};
    }
    case SLIDE: {
        const float g = grown(m, t), c = cosf(m.angle * t), k = sinf(m.angle * t), x = (p.x - cx - m.dx * w * t) / g, y = (p.y - cy - m.dy * h * t) / g;
        return {cx + x * c + y * k, cy - x * k + y * c};
    }
    default: {
        const float a = m.much * 0.05f * sinf(TURN * 4 * t), far_ = m.much * 0.06f * side, x = p.x - cx - far_ * (0.7f * sinf(TURN * 3 * t) + 0.3f * sinf(TURN * 7 * t)), y = p.y - cy - far_ * (0.7f * sinf(TURN * 5 * t) + 0.3f * sinf(TURN * 2 * t)), c = cosf(a), k = sinf(a);
        return {cx + x * c + y * k, cy - x * k + y * c};
    }
    }
}

float strength(const Move& m, float t) { return m.way == FADE ? 1 - m.much * (1 - cosf(TURN * t)) / 2 : m.way == SLIDE && m.fade ? 1 - std::min(1.0f, std::max(0.0f, t)) : 1; }

Box bounds(const uint16_t* px, int w, int h) {
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; ++y) {
        const uint16_t* r = px + size_t(y) * size_t(w) * 4;
        int a = 0, b = w;
        while (a < w && !r[a * 4 + 3]) ++a;
        if (a == w) continue;
        while (!r[(b - 1) * 4 + 3]) --b;
        x0 = std::min(x0, a); x1 = std::max(x1, b); y0 = std::min(y0, y); y1 = y + 1;
    }
    return {float(x0), float(y0), float(x1), float(y1)};
}
void warp_rows(const uint16_t* px, int w, int h, const Box& b, const Move& m, float t, uint16_t* out, int from, int to) {
    const float slack = 3, force = strength(m, t), g = m.way == SLIDE ? grown(m, t) : m.way == BLINK ? std::max(0.03f, 1 - m.much * 0.95f * t) : 1;
    const int fine = std::max(1, std::min(8, int(ceilf(1 / g - 0.35f)))), across = m.way == SLIDE || (m.way == BLINK && m.side > ABOVE) ? fine : 1, down = m.way == SLIDE || (m.way == BLINK && m.side < LEFT) ? fine : 1;
    for (int y = from; y < to; ++y) {
        uint16_t* o = out + size_t(y) * size_t(w) * 4;
        memset(o, 0, size_t(w) * 8);
        for (int x = 0; x < w; ++x, o += 4) {
            float sum[4] = {};
            for (int part = 0; part < across * down; ++part) {
            const Spot s = source(m, b, t, {float(x) + (float(part % across) + 0.5f) / float(across), float(y) + (float(part / across) + 0.5f) / float(down)});
            if (s.x < b.x0 - slack || s.y < b.y0 - slack || s.x > b.x1 + slack || s.y > b.y1 + slack) continue;
            const float fx = s.x - 0.5f, fy = s.y - 0.5f;
            const int ix = int(floorf(fx)), iy = int(floorf(fy));
            const auto weights = [](float f, float* k) {
                k[0] = ((-0.5f * f + 1) * f - 0.5f) * f; k[1] = (1.5f * f - 2.5f) * f * f + 1; k[2] = ((-1.5f * f + 2) * f + 0.5f) * f; k[3] = (0.5f * f - 0.5f) * f * f;
            };
            float kx[4], ky[4];
            weights(fx - float(ix), kx); weights(fy - float(iy), ky);
            for (int j = 0; j < 4; ++j) {
                const int v = iy + j - 1;
                if (v < 0 || v >= h) continue;
                for (int i = 0; i < 4; ++i) {
                    const int u = ix + i - 1;
                    if (u < 0 || u >= w) continue;
                    const uint16_t* q = px + (size_t(v) * size_t(w) + size_t(u)) * 4;
                    const float k = kx[i] * ky[j];
                    for (int n = 0; n < 4; ++n) sum[n] += k * float(q[n]);
                }
            }
            }
            if (across * down > 1) for (float& v : sum) v /= float(across * down);
            const float a = std::min(16384.0f, std::max(0.0f, sum[3]));
            o[3] = uint16_t(a + 0.5f);
            if (o[3]) for (int n = 0; n < 3; ++n) o[n] = uint16_t(std::min(a, std::max(0.0f, sum[n])) + 0.5f);
            if (force < 1) for (int n = 0; n < 4; ++n) o[n] = uint16_t(float(o[n]) * force + 0.5f);
        }
    }
}
void warp(const uint16_t* px, int w, int h, const Box& b, const Move& m, float t, uint16_t* out) {
    if (b.empty()) { memset(out, 0, size_t(w) * size_t(h) * 8); return; }
    const int n = int(std::max(1u, std::min(8u, std::thread::hardware_concurrency())));
    std::vector<std::thread> team;
    for (int i = 1; i < n; ++i) team.emplace_back(warp_rows, px, w, h, std::cref(b), std::cref(m), t, out, h * i / n, h * (i + 1) / n);
    warp_rows(px, w, h, b, m, t, out, 0, h / n);
    for (std::thread& k : team) k.join();
}

namespace {
void put(std::string& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o += char(v >> s & 255); }
void put2(std::string& o, int v) { o += char(v >> 8 & 255); o += char(v & 255); }
uint32_t get(const std::string& s, size_t i) { return uint32_t(uint8_t(s[i])) << 24 | uint32_t(uint8_t(s[i + 1])) << 16 | uint32_t(uint8_t(s[i + 2])) << 8 | uint8_t(s[i + 3]); }
void chunk(std::string& o, const char* kind, const std::string& body) {
    static const std::vector<uint32_t> table = [] { std::vector<uint32_t> t(256); for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1; t[i] = c; } return t; }();
    put(o, uint32_t(body.size()));
    const size_t at = o.size();
    o += kind; o += body;
    uint32_t c = ~0u;
    for (size_t i = at; i < o.size(); ++i) c = table[(c ^ uint8_t(o[i])) & 255] ^ c >> 8;
    put(o, ~c);
}
}

std::string apng(const std::vector<std::string>& pngs, const std::vector<int>& ticks, int fps, int plays) {
    if (pngs.empty() || pngs.size() != ticks.size()) return "";
    std::string out, head;
    uint32_t number = 0;
    for (size_t i = 0; i < pngs.size(); ++i) {
        const std::string& p = pngs[i];
        if (p.size() < 33 || p.compare(1, 3, "PNG")) return "";
        std::string mine, data;
        for (size_t at = 8; at + 12 <= p.size();) {
            const size_t n = get(p, at);
            if (n > p.size() - at - 12) return "";
            if (!p.compare(at + 4, 4, "IHDR")) mine = p.substr(at + 8, n);
            if (!p.compare(at + 4, 4, "IDAT")) data.append(p, at + 8, n);
            at += n + 12;
        }
        if (mine.size() != 13 || data.empty()) return "";
        if (!i) {
            head = mine;
            out = p.substr(0, 8);
            chunk(out, "IHDR", head);
            std::string a;
            put(a, uint32_t(pngs.size())); put(a, uint32_t(plays));
            chunk(out, "acTL", a);
        } else if (mine != head) return "";
        std::string f;
        put(f, number++); f += head.substr(0, 8); put(f, 0); put(f, 0);
        put2(f, ticks[i]); put2(f, fps);
        f += char(0); f += char(0);
        chunk(out, "fcTL", f);
        if (i) { std::string d; put(d, number++); chunk(out, "fdAT", d + data); } else chunk(out, "IDAT", data);
    }
    chunk(out, "IEND", "");
    return out;
}
}  // namespace film
