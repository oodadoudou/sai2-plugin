#include "icon.h"
#include <stdlib.h>
#include <string.h>
#include <memory>

namespace icon {
namespace G = Gdiplus;
namespace {
#define ICON(name, line) line,
const char* const LINES[] = {
#include "core/icons.inc"
};
#undef ICON
constexpr float GRID = 24, STROKE = 1.75f;

std::unique_ptr<G::GraphicsPath> read(const char* s) {
    std::unique_ptr<G::GraphicsPath> path(new G::GraphicsPath);
    G::PointF at(0, 0);
    while (*s) {
        const char kind = *s++;
        float v[6];
        const int count = kind == 'C' ? 6 : kind == 'Z' ? 0 : 2;
        for (int i = 0; i < count; ++i) { char* end; v[i] = strtof(s, &end); s = end; while (*s == ' ') ++s; }
        if (kind == 'M') { path->StartFigure(); at = {v[0], v[1]}; }
        if (kind == 'L') { const G::PointF to(v[0], v[1]); path->AddLine(at, to); at = to; }
        if (kind == 'C') { const G::PointF a(v[0], v[1]), b(v[2], v[3]), to(v[4], v[5]); path->AddBezier(at, a, b, to); at = to; }
        if (kind == 'Z') path->CloseFigure();
    }
    return path;
}
const G::GraphicsPath& path_of(Id id) {
    static std::unique_ptr<G::GraphicsPath> kept[COUNT];
    if (!kept[id]) kept[id] = read(LINES[id]);
    return *kept[id];
}
}

void draw(G::Graphics& g, Id id, const RECT& r, int size, uint32_t color) {
    if (id < 0 || id >= COUNT) return;
    const G::GraphicsState before = g.Save();
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    g.TranslateTransform(G::REAL(r.left + (r.right - r.left - size) / 2), G::REAL(r.top + (r.bottom - r.top - size) / 2));
    g.ScaleTransform(size / GRID, size / GRID);
    G::Pen pen(tools::argb(color), STROKE);
    pen.SetStartCap(G::LineCapRound);
    pen.SetEndCap(G::LineCapRound);
    pen.SetLineJoin(G::LineJoinRound);
    g.DrawPath(&pen, &path_of(id));
    g.Restore(before);
}

void button(G::Graphics& g, Id id, const RECT& r, int dpi, bool on, bool can, bool hover) {
    const uint32_t panel = tools::host.look(theme::PANEL), ink = tools::host.look(theme::TEXT);
    const uint32_t fill = on ? tools::host.look(theme::SELECTED) : hover && can ? tools::host.look(theme::HOVER) : panel;
    tools::rounded(g, r, MulDiv(6, dpi, 96), fill, tools::host.look(theme::BORDER));
    draw(g, id, r, MulDiv(16, dpi, 96), can ? ink : tools::mix(panel, ink, 0.35));
}

void tile(G::Graphics& g, Id id, const wchar_t* name, const RECT& r, int dpi, bool on, bool can, bool hover) {
    const auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
    const uint32_t panel = tools::host.look(theme::PANEL), ink = tools::host.look(theme::TEXT), color = can ? ink : tools::mix(panel, ink, 0.35);
    button(g, NONE, r, dpi, on, can, hover);
    draw(g, id, {r.left, r.top + px(3), r.right, r.top + px(23)}, px(16), color);
    tools::text(g, name, {r.left, r.top + px(22), r.right, r.bottom - px(2)}, px(11), color);
}

Id of_filter(const char* id) {
    static const struct { const char* id; Id icon; } MAP[] = {
        {"plugin.tone", SLIDERS}, {"plugin.levels", LEVELS}, {"plugin.curves", CURVE}, {"plugin.balance", BALANCE}, {"plugin.vibrance", DROPLET},
        {"plugin.gradient", BLEND}, {"plugin.steps", STEPS}, {"plugin.threshold", HALF}, {"plugin.invert", INVERT}, {"plugin.lut", LUT}, {"plugin.preset", RAINBOW},
        {"plugin.motion", WIND}, {"plugin.zoom", ZOOM_BLUR}, {"plugin.spin", SPIN}, {"plugin.along", ROUTE}, {"plugin.lens", APERTURE}, {"plugin.surface", SMOOTH},
        {"plugin.special", SPARKLE}, {"plugin.box", SQUARE}, {"plugin.tilt", TILT}, {"plugin.average", AVERAGE},
        {"plugin.sharpen", TRIANGLE}, {"plugin.glow", GLOW}, {"plugin.mosaic", MOSAIC}, {"plugin.noise", NOISE}, {"plugin.fringe", FRINGE}, {"plugin.outline", OUTLINE},
        {"plugin.woodcut", TREE}, {"plugin.oil", OIL}, {"plugin.pencil", PENCIL}, {"plugin.edges", EDGES}, {"plugin.emboss", EMBOSS}, {"plugin.dots", DOTS},
        {"plugin.vignette", VIGNETTE}, {"plugin.fisheye", FISH}, {"plugin.waves", WAVES}, {"plugin.border", BORDER},
        {"plugin.focus", FOCUS_LINES}, {"plugin.speed", SPEED}, {"plugin.panels", PANELS}, {"plugin.bubble", BUBBLE}, {"plugin.rub", RUB}, {"plugin.liquify", LIQUIFY}};
    for (const auto& m : MAP) if (!strcmp(m.id, id)) return m.icon;
    return FILTERS;
}
}
