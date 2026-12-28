#include "stage.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_3.h>
#include <string.h>
#include <algorithm>
#include <mutex>
#include <string>
#include "store.h"

namespace stage {
using clay::V;

// ---- the eye
Camera::Camera(const clay::Look& l) {
    const float x = l.turn[0], y = l.turn[1], z = l.turn[2], w = l.turn[3];
    const float m[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x), 2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)};
    memcpy(r, m, sizeof r);
    half = 12 / std::max(12.0f, std::min(300.0f, l.lens));       // a film 24 high behind a lens so long
    distance = std::max(1.35f / half + 0.6f, 1.75f);
    half = half / std::max(0.05f, l.zoom);
    this->x = l.x; this->y = l.y;
}
void Camera::ray(float u, float v, V* from, V* way) const {
    *from = from_eye({0, 0, distance});
    *way = clay::unit(from_eye({(u - x) * half, (v - y) * half, -1}));
}
bool Camera::where(V p, int w, int h, float* px, float* py) const {
    const V o = to_eye(p);
    const float d = distance - o.z;
    *px = float(w) / 2 + (o.x / std::max(d, 0.05f) / half + x) * float(h) / 2;
    *py = float(h) / 2 - (o.y / std::max(d, 0.05f) / half + y) * float(h) / 2;
    return d > 0.05f;
}
static void times(const float* a, const float* b, float* out) {         // first b, then a
    const float q[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0], a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    const float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; ++i) out[i] = q[i] / l;
}
void turn(clay::Look* l, float dx, float dy) {          // dx turns it about its own upright line, dy tips it towards the eye
    const float a[4] = {0, sinf(dx / 2), 0, cosf(dx / 2)}, b[4] = {sinf(dy / 2), 0, 0, cosf(dy / 2)};
    float q[4];
    times(l->turn, a, q);
    times(b, q, l->turn);
}
clay::Look between(const clay::Look& a, const clay::Look& b, float t) {
    clay::Look o;
    float d = 0;
    for (int i = 0; i < 4; ++i) d += a.turn[i] * b.turn[i];
    const float way = d < 0 ? -1.0f : 1.0f, c = std::min(1.0f, fabsf(d)), w = acosf(c), s = sinf(w);
    const float p = s < 1e-4f ? 1 - t : sinf((1 - t) * w) / s, q = (s < 1e-4f ? t : sinf(t * w) / s) * way;
    float l = 0;
    for (int i = 0; i < 4; ++i) { o.turn[i] = a.turn[i] * p + b.turn[i] * q; l += o.turn[i] * o.turn[i]; }
    for (float& v : o.turn) v /= sqrtf(l);
    const auto mix = [&](float x, float y) { return x + (y - x) * t; };
    o.zoom = expf(mix(logf(std::max(0.01f, a.zoom)), logf(std::max(0.01f, b.zoom))));
    o.lens = mix(a.lens, b.lens); o.x = mix(a.x, b.x); o.y = mix(a.y, b.y);
    for (int i = 0; i < 3; ++i) o.light[i] = mix(a.light[i], b.light[i]);
    return o;
}
void side(clay::Look* l, float yaw, float pitch) { l->turn[0] = l->turn[1] = l->turn[2] = 0; l->turn[3] = 1; turn(l, yaw, pitch); }

// ---- the card
namespace {
const char SHADER[] = R"(
cbuffer C : register(b0) {
    float4x4 eye, clip, lamp;       // clay to eye, eye to screen, clay to the lamp's picture
    float4 light;                   // towards it, from the eye
    float4 back, ink;
    float4 size;                    // of the target in samples, samples per pixel, how wide a line is in samples
    float4 depth;                   // near, far, 1: with background, style
    float4 cel;
    float4 dusk;
    float4 pen;
    float4 frame;
    float4 more;
};
cbuffer W : register(b1) { float4 which; float4 print_[80]; };
struct Vin { float3 p : P; float3 n : N; float4 c : C; };
struct Mid { float4 at : SV_Position; float3 n : N; float3 e : E; float3 l : L; float4 c : C; float3 o : O; float3 m : M; };
Mid vs(Vin i) {
    Mid o;
    float4 e = mul(eye, float4(i.p, 1));
    o.at = mul(clip, e); o.n = mul((float3x3)eye, i.n); o.e = e.xyz; o.c = i.c; o.o = i.p; o.m = i.n;
    float4 l = mul(lamp, float4(i.p + i.n * 0.006, 1));
    o.l = l.xyz;
    return o;
}
float4 vs_lamp(float3 p : P) : SV_Position { return mul(lamp, float4(p, 1)); }
struct Out { float4 c : SV_Target0; float4 n : SV_Target1; float4 m : SV_Target2; };
Texture2D shade : register(t0);
SamplerComparisonState cmp : register(s0);
Texture2D<float4> pic[16] : register(t8);
SamplerState crisp : register(s2);
float4 printed(float4 c, float3 p, float3 n) {
    const float3 dx = ddx(p), dy = ddy(p);
    [unroll] for (int i = 0; i < 16; ++i) {
        [branch] if (i < (int)which.y) {
            const float4 a = print_[i * 5], b = print_[i * 5 + 1], w = print_[i * 5 + 2], e = print_[i * 5 + 3], f = print_[i * 5 + 4];
            const float3 q = float3(dot(a, float4(p, 1)), dot(b, float4(p, 1)), dot(w, float4(p, 1)));
            const float2 uv = q.xy / max(q.z, 1e-5);
            const float2 gx = (float2(dot(a.xyz, dx), dot(b.xyz, dx)) - uv * dot(w.xyz, dx)) / max(q.z, 1e-5), gy = (float2(dot(a.xyz, dy), dot(b.xyz, dy)) - uv * dot(w.xyz, dy)) / max(q.z, 1e-5);
            const float2 in_ = saturate(min(uv, 1 - uv) / max(abs(gx) + abs(gy), 1e-6) + 0.5);
            const float4 s = pic[i].SampleGrad(crisp, uv, gx, gy) * (in_.x * in_.y * smoothstep(0.08, 0.24, dot(n, normalize(e.xyz - p))) * step(e.w, q.z) * step(q.z, f.x) * step(1e-4, q.z));
            c = c * (1 - s.a) + float4(s.rgb, s.a - dot(s.rgb, float3(0.299, 0.587, 0.114)));
        }
    }
    return c;
}
Out ps(Mid i) {
    Out o;
    float3 n = normalize(i.n);
    float2 uv = i.l.xy * float2(0.5, -0.5) + 0.5;
    float lit = 0;
    [unroll] for (int y = -2; y <= 2; ++y) [unroll] for (int x = -2; x <= 2; ++x) lit += shade.SampleCmpLevelZero(cmp, uv + float2(x, y) * (1.6 / 4096), i.l.z - 0.0015);
    const float4 c = printed(float4(i.c.rgb, 0), i.o, normalize(i.m));
    o.c = float4(c.rgb, lit / 25);
    o.m = float4(i.c.a, which.x, c.a, which.z);
    o.n = float4(n, -i.e.z);
    return o;
}
float4 vs_all(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1); }
Texture2D<float4> paint : register(t1);
Texture2D<float4> form : register(t2);
Texture2D<float4> mark : register(t3);
Texture2D<float4> under : register(t4);
SamplerState smooth_ : register(s1);
float3 lin(float3 c) { return pow(max(c, 0), 2.2); }
float4 look(int2 p) { return form.Load(int3(clamp(p, 0, (int2)size.xy - 1), 0)); }
float whose(int2 p) { return mark.Load(int3(clamp(p, 0, (int2)size.xy - 1), 0)).g; }
float4 own(int2 p, float id) { const float4 o = look(p); return whose(p) == id ? o : float4(o.xyz, 0); }
static const int2 AROUND[8] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, 1), int2(1, -1), int2(-1, -1)};
float dusk_at(int2 p, float4 m) {
    float3 n = m.xyz * 2;
    float lit = paint.Load(int3(p, 0)).a * 2, sum = 2;
    const float id = whose(p);
    const int r = max(1, (int)(ink.w / m.w * 0.42));
    [unroll] for (int k = 0; k < 16; ++k) {
        const int2 q = clamp(p + AROUND[k & 7] * (k < 8 ? r : max(1, r / 2)), 0, (int2)size.xy - 1);
        const float4 o = look(q);
        if (o.w <= 0 || abs(o.w - m.w) > 0.05 || whose(q) != id) continue;
        n += o.xyz; lit += paint.Load(int3(q, 0)).a; sum += 1;
    }
    const float up = dot(normalize(n), light.xyz) - cel.x, thrown = cel.z > 0.5 ? (lit / sum - 0.5) * 0.8 : 1;
    const float wide = 0.012 + cel.y * 0.5;
    return 1 - smoothstep(-wide, wide, min(up, thrown));
}
float hollow(int2 p, float4 m) {
    const float unit_ = ink.w / 0.045 / m.w, r = min(0.16 * unit_, 110 * size.z);
    float sum = 0;
    const float turn = ((p.x & 1) * 2 + (p.y & 1)) * 0.19635;
    [loop] for (int k = 0; k < 24; ++k) {
        const float a = turn + k * 0.7854 + (k / 8) * 0.26, far_ = r * ((k / 8) + 0.7) / 3;
        const float2 o = float2(cos(a), sin(a)) * far_;
        const float4 q = look(p + (int2)o);
        if (q.w <= 0) continue;
        const float3 v = float3(o.x / unit_, -o.y / unit_, m.w - q.w);
        const float d2 = dot(v, v);
        sum += max(0, dot(m.xyz, v) / sqrt(d2 + 1e-6) - 0.12) * saturate(1 - d2 / 0.0484);
    }
    return saturate(1 - sum / 24 * more.x);
}
// How much more it turns on one side of p than on the other. Bends less than r wide are 0 in their middle.
float bend(int2 p, int2 r, float d, float id) {
    const float4 a = own(p - r, id), m = own(p, id), b = own(p + r, id);
    if (a.w <= 0 || m.w <= 0 || b.w <= 0 || abs(a.w + b.w - 2 * m.w) > d) return 9;
    return acos(clamp(dot(a.xyz, m.xyz), -1, 1)) - acos(clamp(dot(b.xyz, m.xyz), -1, 1));
}
float fold(int2 p, int2 d, int r, float id) {
    const int2 h = d * max(1, r / 2);
    const float f0 = bend(p - h, d * r, 0.06, id), f1 = bend(p + h, d * r, 0.06, id);
    return f0 > 8 || f1 > 8 || f0 * f1 >= 0 ? 0 : abs(f0 - f1);
}
// 1 where the shape ends, lies before something, or bends sharply.
float edge(int2 p, float4 m) {
    const int w = max(1, (int)(size.w * pen.y + 0.5));
    const float id = whose(p);
    const int2 D[2] = {int2(1, 0), int2(0, 1)};
    const int r = max(3, (int)(ink.w / m.w));       // as wide on the clay wherever it is
    float e = 0;
    [unroll] for (int j = 0; j < 2; ++j) {
        // Only the side that is in front draws, so that a line has one width; and only where the depth jumps, not where a slope is seen from low.
        float4 a = look(p + D[j] * w), b = look(p - D[j] * w);
        if (a.w <= 0) a.w = 1e6;
        if (b.w <= 0) b.w = 1e6;
        if (max(a.w, b.w) - m.w - max(m.w - min(a.w, b.w), 0) * 1.5 > 0.035) e = 1;
        const float ia = whose(p + D[j] * w), ib = whose(p - D[j] * w);
        if ((a.w < 1e5 && ia != id && (m.w < a.w - 0.03 || (abs(m.w - a.w) <= 0.03 && id > ia))) || (b.w < 1e5 && ib != id && (m.w < b.w - 0.03 || (abs(m.w - b.w) <= 0.03 && id > ib)))) e = 1;
        if (pen.x < 0.02) continue;
        const float4 u = own(p - D[j] * r, id), v = own(p + D[j] * r, id);
        if (u.w <= 0 || v.w <= 0 || dot(u.xyz, v.xyz) > lerp(0.1, 1.1, pen.x)) continue;
        const float open = j ? u.y - v.y : v.x - u.x;       // a ridge, not a valley (down the picture y goes the other way)
        if (open < 0.5) continue;
        const int2 h = D[j] * max(1, r / 2);
        const float f0 = bend(p - h, D[j] * r, 0.06, id), f = bend(p, D[j] * r, 0.06, id), f1 = bend(p + h, D[j] * r, 0.06, id);
        if (f0 > 8 || f1 > 8 || f > 8 || f0 * f1 >= 0 || abs(f0 - f1) < lerp(0.8, 0.1, pen.x)) continue;
        if (abs(f) > abs(f0 - f1) / (2 * (r / 2)) * w * 0.5) continue;
        const int2 on = D[1 - j] * r;
        if (max(fold(p + on, D[j], r, id), fold(p - on, D[j], r, id)) < lerp(0.8, 0.1, pen.x) * 0.75) continue;
        e = 1;
    }
    // Valleys: the narrower the darker, like a pen pressed into them.
    if (pen.x < 0.02) return e;
    const int q = max(w, (int)(r * 0.3));
    const float4 a = own(p - int2(q, 0), id), b = own(p + int2(q, 0), id), c = own(p - int2(0, q), id), d = own(p + int2(0, q), id);
    if (a.w > 0 && b.w > 0 && c.w > 0 && d.w > 0 && max(abs(a.w - b.w), abs(c.w - d.w)) < 0.05) e = max(e, smoothstep(lerp(0.68, 0.28, pen.x), lerp(0.92, 0.52, pen.x), a.x - b.x + d.y - c.y));
    return e;
}
float2 skin_at(int2 p) { const float v = floor(mark.Load(int3(p, 0)).a * 65535 + 0.5), s = floor(v / 256); return float2(s, v - s * 256) / 200; }
float4 one(int2 p) {
    const float4 c = paint.Load(int3(p, 0)), m = form.Load(int3(p, 0));
    const int style = (int)(depth.w + 0.5);
    float4 o = float4(0, 0, 0, 0);
    const int only_ = (int)(pen.w + 0.5);
    if (m.w > 0 && (only_ > 0 || style == 3)) {
        const float k = only_ == 1 || only_ == 2 ? 0 : dusk_at(p, m) * dusk.a * skin_at(p).x;
        if (only_ == 3) o = float4(dusk.rgb * k, k);
        else if (only_ != 1) o = float4(lerp(c.rgb, dusk.rgb, k), 1);
    } else if (m.w > 0 && style == 4) {
        o = float4(c.rgb, 1);
    } else if (m.w > 0) {
        const float2 skin = style == 2 ? skin_at(p) : float2(1, 0.5);
        const float3 n = m.xyz, l = light.xyz;
        const float up = dot(n, l);
        const float key = saturate(up) * c.a;
        const float3 base = style == 0 ? float3(0.60, 0.585, 0.565) : lin(c.rgb);
        const float sky = 0.5 + 0.5 * n.y;
        float3 k = base * (key * float3(1.05, 1.00, 0.94) * 0.95 + lerp(float3(0.13, 0.125, 0.13), float3(0.26, 0.28, 0.32), sky));
        const float tent = style == 2 ? more.w : 0;
        if (tent > 0) {
            const float v = (0.52 + 0.44 * smoothstep(-0.9, 0.9, up) + 0.10 * n.y) * lerp(1, lerp(0.86, 1, c.a), smoothstep(0, 0.45, up));
            const float3 own_ = base / max(max(base.r, base.g), max(base.b, 0.02));
            k = lerp(k, base * v * lerp(own_, 1, saturate(v * 1.05)), tent);
        }
        const float rim = pow(1 - saturate(n.z), 3) * (1 - tent * 0.6);
        float3 shine = rim * 0.10 * float3(0.8, 0.9, 1.0) * (0.4 + 0.6 * sky);
        const float3 h = normalize(l + float3(0, 0, 1));
        const float wet = saturate(skin.y * 2 - 1);
        shine += pow(saturate(dot(n, h)), 28 + 92 * wet) * (0.10 + 0.45 * wet) * c.a * step(0, up) * (1 - tent * 0.5);
        shine *= min(1, skin.y * 2) * saturate(skin.x * 4);
        const float deep = more.x > 0 && style != 1 ? lerp(0.35, 1, hollow(p, m)) : 1;
        k = (skin.x < 0.999 ? lerp(base, k * deep, skin.x) : k * deep) + shine * deep;
        o = float4(pow(saturate(k), 1 / 2.2), 1);
        if (style == 1) o = 0;
    }
    if (m.w > 0 && (only_ == 1 || (only_ == 0 && (style == 1 || cel.w > 0.5)))) { const float e = max(edge(p, m), style == 1 ? smoothstep(0.45, 0.8, mark.Load(int3(p, 0)).b) : 0); o = float4(ink.rgb * e + o.rgb * (1 - e), e + o.a * (1 - e)); }
    if (m.w > 0 && pen.z > 0.5) o = lerp(o, float4(0.10, 0.13, 0.20, 1), mark.Load(int3(p, 0)).r * 0.62);
    if (depth.z > 0.5) {
        float3 b = style == 1 && m.w > 0 ? float3(0.965, 0.96, 0.95) : back.rgb;
        const float2 uv = (float2(p) + 0.5 - frame.xy) / max(frame.zw, 1);
        if (more.y > 0.5 && all(uv > 0) && all(uv < 1)) { b = under.SampleLevel(smooth_, uv, 0).rgb; if (style != 1) o *= more.z; }
        o = float4(o.rgb + b * (1 - o.a), 1);
    }
    return o;
}
float4 ps_all(float4 at : SV_Position) : SV_Target {
    const int s = (int)size.z;
    const int2 p = (int2)at.xy * s;
    float4 o = 0;
    [loop] for (int y = 0; y < s; ++y) [loop] for (int x = 0; x < s; ++x) o += one(p + int2(x, y));
    return o / (s * s);
}
struct Lin { float2 p : P; float4 c : C; };
struct Lmid { float4 at : SV_Position; float4 c : C; };
Lmid vs_line(Lin i) { Lmid o; o.at = float4(i.p, 0, 1); o.c = i.c; return o; }
float4 ps_line(Lmid i) : SV_Target { return i.c; }
)";
struct Consts { float eye[16], clip[16], lamp[16], light[4], back[4], ink[4], size[4], depth[4], cel[4], dusk[4], pen[4], frame[4], more[4]; };
struct Vertex { V p, n; uint32_t c; };
template <class T> void drop(T*& p) { if (p) p->Release(); p = nullptr; }
constexpr int SHADOW = 4096;
constexpr size_t LINES_MOST = 24000;
}  // namespace

struct Stage::Inner {
    HWND window = nullptr;
    std::mutex lock;
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr), ready = CreateEventW(nullptr, TRUE, FALSE, nullptr), taken = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool good = false, dead = false, quit = false;
    wchar_t name[128] = {};
    // left by the window
    bool want = false;
    View view;
    int w = 0, h = 0;
    bool whole = false;
    std::vector<Vertex> all;
    std::vector<uint32_t> tri;
    struct Part { uint32_t from; std::vector<Vertex> v; };
    std::vector<Part> parts;
    std::vector<uint32_t> picture_;
    int picture_w = 0, picture_h = 0;
    bool picture_new = false;
    struct Shot { View view; int w, h, pw, ph; RECT part; std::vector<uint16_t> px; bool keep = false, quick = false, done = false, ok = false; } *shot = nullptr;

    // the thread's own
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* c = nullptr;
    IDXGISwapChain1* chain = nullptr;
    ID3D11RenderTargetView* screen = nullptr;
    int cw = 0, ch = 0;
    ID3D11Buffer *points = nullptr, *faces = nullptr, *consts = nullptr, *lines = nullptr, *which = nullptr;
    UINT corners = 0, count = 0;
    ID3D11VertexShader *vs = nullptr, *vs_lamp = nullptr, *vs_all = nullptr, *vs_line = nullptr;
    ID3D11PixelShader *ps = nullptr, *ps_all = nullptr, *ps_line = nullptr;
    ID3D11InputLayout *layout = nullptr, *line_layout = nullptr;
    ID3D11Texture2D *shade = nullptr, *paint = nullptr, *form = nullptr, *mark = nullptr, *deep = nullptr, *under = nullptr;
    ID3D11DepthStencilView *shade_d = nullptr, *deep_d = nullptr;
    ID3D11ShaderResourceView *shade_r = nullptr, *paint_r = nullptr, *form_r = nullptr, *mark_r = nullptr, *under_r = nullptr;
    ID3D11RenderTargetView *paint_t = nullptr, *form_t = nullptr, *mark_t = nullptr;
    int gw = 0, gh = 0;
    ID3D11SamplerState *cmp = nullptr, *soft = nullptr, *crisp = nullptr;
    struct Pic { std::shared_ptr<const clay::Picture> of; ID3D11Texture2D* t = nullptr; ID3D11ShaderResourceView* r = nullptr; };
    std::vector<Pic> pics;
    ID3D11ShaderResourceView* pic(const std::shared_ptr<const clay::Picture>& p);
    void drop_pics(bool all);
    ID3D11RasterizerState *solid = nullptr, *both = nullptr;
    ID3D11DepthStencilState *test = nullptr, *none = nullptr;
    ID3D11BlendState* over = nullptr;
    int fine = 2;                   // samples per pixel and direction
    float reach = 1.3f;             // how far the clay goes from the middle: the lamp's picture must hold it

    ~Inner() { CloseHandle(wake); CloseHandle(ready); CloseHandle(taken); }
    bool begin();
    void finish();
    bool targets(int w, int h);
    bool resize(int w, int h);
    void take();
    void consts_for(const View& v, int w, int h, const RECT& part, int pw, int ph, int samples, bool back, const RECT& tile, Consts* k);
    void draw(const Consts& k, const View& v, ID3D11RenderTargetView* to, int w, int h);
    void overlay(const View& v, int w, int h);
    bool shoot(Shot& s);
    void let_go();
    ID3D11Texture2D *shot_t = nullptr, *shot_back = nullptr;
    ID3D11RenderTargetView* shot_v = nullptr;
    int shot_n = 0;
    bool held = false;
    void run();
    static DWORD WINAPI start(void* p) { static_cast<Inner*>(p)->run(); return 0; }
};

bool Stage::Inner::begin() {
    HMODULE d3d = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), comp = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto create = d3d ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(d3d, "D3D11CreateDevice"))) : nullptr;
    const auto compile = comp ? reinterpret_cast<pD3DCompile>(reinterpret_cast<void*>(GetProcAddress(comp, "D3DCompile"))) : nullptr;
    if (!create || !compile) return false;
    const D3D_FEATURE_LEVEL level[] = {D3D_FEATURE_LEVEL_11_0};
    wchar_t slow[8];
    const bool only_slow = GetEnvironmentVariableW(L"SAI2_PLUGIN_WARP", slow, 8) > 0;      // for the tests
    HRESULT r = only_slow ? E_FAIL : create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, level, 1, D3D11_SDK_VERSION, &dev, nullptr, &c);
    if (FAILED(r)) { r = create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, level, 1, D3D11_SDK_VERSION, &dev, nullptr, &c); fine = 1; }
    if (FAILED(r)) return false;
    IDXGIDevice* gi = nullptr;
    IDXGIAdapter* card = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&gi))) && SUCCEEDED(gi->GetAdapter(&card))) {
        DXGI_ADAPTER_DESC d;
        if (SUCCEEDED(card->GetDesc(&d))) wcsncpy(name, d.Description, 127);
        IDXGIFactory2* f = nullptr;
        if (window && SUCCEEDED(card->GetParent(IID_PPV_ARGS(&f)))) {
            DXGI_SWAP_CHAIN_DESC1 s{};
            s.Width = s.Height = 8;
            s.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            s.SampleDesc.Count = 1;
            s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            s.BufferCount = 2;
            s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            s.Scaling = DXGI_SCALING_NONE;
            if (SUCCEEDED(f->CreateSwapChainForHwnd(dev, window, &s, nullptr, nullptr, &chain))) f->MakeWindowAssociation(window, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
            f->Release();
        }
    }
    drop(card); drop(gi);
    if (window && !chain) return false;

    auto build = [&](const char* entry, const char* model) {
        ID3DBlob *b = nullptr, *bad = nullptr;
        if (FAILED(compile(SHADER, sizeof SHADER - 1, nullptr, nullptr, nullptr, entry, model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &bad)) && bad) store::log(L"3D: %hs", static_cast<const char*>(bad->GetBufferPointer()));
        drop(bad);
        return b;
    };
    bool ok = true;
    auto vertex = [&](const char* e, ID3D11VertexShader** s, const D3D11_INPUT_ELEMENT_DESC* d, UINT n, ID3D11InputLayout** l) {
        ID3DBlob* b = build(e, "vs_5_0");
        ok = ok && b && SUCCEEDED(dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, s)) && (!l || SUCCEEDED(dev->CreateInputLayout(d, n, b->GetBufferPointer(), b->GetBufferSize(), l)));
        drop(b);
    };
    auto pixel = [&](const char* e, ID3D11PixelShader** s) { ID3DBlob* b = build(e, "ps_5_0"); ok = ok && b && SUCCEEDED(dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, s)); drop(b); };
    const D3D11_INPUT_ELEMENT_DESC v[] = {{"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"N", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"C", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    const D3D11_INPUT_ELEMENT_DESC q[] = {{"P", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"C", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    vertex("vs", &vs, v, 3, &layout);
    vertex("vs_lamp", &vs_lamp, nullptr, 0, nullptr);
    vertex("vs_all", &vs_all, nullptr, 0, nullptr);
    vertex("vs_line", &vs_line, q, 2, &line_layout);
    pixel("ps", &ps); pixel("ps_all", &ps_all); pixel("ps_line", &ps_line);

    D3D11_BUFFER_DESC b{};
    b.ByteWidth = sizeof(Consts); b.Usage = D3D11_USAGE_DEFAULT; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ok = ok && SUCCEEDED(dev->CreateBuffer(&b, nullptr, &consts));
    b.ByteWidth = 16 * 81;
    ok = ok && SUCCEEDED(dev->CreateBuffer(&b, nullptr, &which));
    b.ByteWidth = 24 * UINT(LINES_MOST); b.Usage = D3D11_USAGE_DYNAMIC; b.BindFlags = D3D11_BIND_VERTEX_BUFFER; b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ok = ok && SUCCEEDED(dev->CreateBuffer(&b, nullptr, &lines));
    D3D11_TEXTURE2D_DESC t{};
    t.Width = t.Height = SHADOW; t.MipLevels = t.ArraySize = 1; t.Format = DXGI_FORMAT_R32_TYPELESS; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ok = ok && SUCCEEDED(dev->CreateTexture2D(&t, nullptr, &shade));
    D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
    dv.Format = DXGI_FORMAT_D32_FLOAT; dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = DXGI_FORMAT_R32_FLOAT; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sv.Texture2D.MipLevels = 1;
    ok = ok && SUCCEEDED(dev->CreateDepthStencilView(shade, &dv, &shade_d)) && SUCCEEDED(dev->CreateShaderResourceView(shade, &sv, &shade_r));
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER; sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    for (float& e : sd.BorderColor) e = 1;
    ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &cmp));
    sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &soft));
    sd.Filter = D3D11_FILTER_ANISOTROPIC; sd.MaxAnisotropy = 8; sd.MaxLOD = D3D11_FLOAT32_MAX;
    ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &crisp));
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE; rd.FrontCounterClockwise = TRUE;
    ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &both));
    rd.CullMode = D3D11_CULL_BACK;
    ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &solid));
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_LESS;
    ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&dd, &test));
    dd.DepthEnable = FALSE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&dd, &none));
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0] = {TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &over));
    return ok;
}

void Stage::Inner::finish() {
    if (c) { c->ClearState(); c->Flush(); }
    drop_pics(true); drop(crisp);
    drop(screen); drop(chain); drop(shot_v); drop(shot_t); drop(shot_back);
    drop(points); drop(faces); drop(consts); drop(lines); drop(which); drop(under_r); drop(under); drop(mark_r); drop(mark_t); drop(mark); drop(soft);
    drop(vs); drop(vs_lamp); drop(vs_all); drop(vs_line); drop(ps); drop(ps_all); drop(ps_line); drop(layout); drop(line_layout);
    drop(shade_d); drop(deep_d); drop(shade_r); drop(paint_r); drop(form_r); drop(paint_t); drop(form_t);
    drop(shade); drop(paint); drop(form); drop(deep);
    drop(cmp); drop(solid); drop(both); drop(test); drop(none); drop(over);
    if (c) { c->ClearState(); c->Flush(); }
    drop(c); drop(dev);
    // The system's libraries stay loaded: drivers do not like to be put out.
}

ID3D11ShaderResourceView* Stage::Inner::pic(const std::shared_ptr<const clay::Picture>& p) {
    for (const Pic& o : pics) if (o.of == p) return o.r;
    Pic o;
    o.of = p;
    std::vector<uint32_t> px(p->px.size());
    for (size_t i = 0; i < px.size(); ++i) { const uint32_t c = p->px[i], a = c >> 24; px[i] = a << 24 | ((c >> 16 & 255) * a + 127) / 255 << 16 | ((c >> 8 & 255) * a + 127) / 255 << 8 | ((c & 255) * a + 127) / 255; }
    D3D11_TEXTURE2D_DESC t{};
    t.Width = UINT(p->w); t.Height = UINT(p->h); t.ArraySize = 1; t.SampleDesc.Count = 1; t.Format = DXGI_FORMAT_B8G8R8A8_UNORM; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; t.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    if (SUCCEEDED(dev->CreateTexture2D(&t, nullptr, &o.t)) && SUCCEEDED(dev->CreateShaderResourceView(o.t, nullptr, &o.r))) { c->UpdateSubresource(o.t, 0, nullptr, px.data(), UINT(p->w) * 4, 0); c->GenerateMips(o.r); }
    pics.push_back(o);
    return o.r;
}
void Stage::Inner::drop_pics(bool all_) {
    for (size_t i = pics.size(); i--;) if (all_ || pics[i].of.use_count() == 1) { drop(pics[i].r); drop(pics[i].t); pics.erase(pics.begin() + ptrdiff_t(i)); }
}
bool Stage::Inner::targets(int w, int h) {
    if (w <= gw && h <= gh && deep_d) return true;
    w = std::max(w, gw); h = std::max(h, gh);
    drop(paint_t); drop(form_t); drop(mark_t); drop(paint_r); drop(form_r); drop(mark_r); drop(deep_d); drop(paint); drop(form); drop(mark); drop(deep);
    gw = gh = 0;
    D3D11_TEXTURE2D_DESC t{};
    t.Width = UINT(w); t.Height = UINT(h); t.MipLevels = t.ArraySize = 1; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    t.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &paint)) || FAILED(dev->CreateRenderTargetView(paint, nullptr, &paint_t)) || FAILED(dev->CreateShaderResourceView(paint, nullptr, &paint_r))) return false;
    t.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &mark)) || FAILED(dev->CreateRenderTargetView(mark, nullptr, &mark_t)) || FAILED(dev->CreateShaderResourceView(mark, nullptr, &mark_r))) return false;
    t.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &form)) || FAILED(dev->CreateRenderTargetView(form, nullptr, &form_t)) || FAILED(dev->CreateShaderResourceView(form, nullptr, &form_r))) return false;
    t.Format = DXGI_FORMAT_D32_FLOAT; t.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &deep)) || FAILED(dev->CreateDepthStencilView(deep, nullptr, &deep_d))) return false;
    gw = w; gh = h;
    return true;
}
bool Stage::Inner::resize(int w, int h) {
    if (w == cw && h == ch && screen) return true;
    c->OMSetRenderTargets(0, nullptr, nullptr);
    drop(screen);
    c->Flush();
    if (FAILED(chain->ResizeBuffers(0, UINT(w), UINT(h), DXGI_FORMAT_UNKNOWN, 0))) return false;
    ID3D11Texture2D* t = nullptr;
    if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&t)))) return false;
    const bool ok = SUCCEEDED(dev->CreateRenderTargetView(t, nullptr, &screen));
    t->Release();
    cw = w; ch = h;
    return ok;
}

void Stage::Inner::take() {         // the lock is held
    if (picture_new) {
        picture_new = false;
        drop(under_r); drop(under);
        if (picture_w > 0) {
            D3D11_TEXTURE2D_DESC t{};
            t.Width = UINT(picture_w); t.Height = UINT(picture_h); t.MipLevels = t.ArraySize = 1; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE; t.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            const D3D11_SUBRESOURCE_DATA d{picture_.data(), UINT(picture_w) * 4, 0};
            if (SUCCEEDED(dev->CreateTexture2D(&t, &d, &under))) dev->CreateShaderResourceView(under, nullptr, &under_r);
        }
        std::vector<uint32_t>().swap(picture_);
    }
    if (whole) {
        whole = false;
        parts.clear();
        drop(points); drop(faces);
        corners = count = 0;
        D3D11_BUFFER_DESC b{};
        D3D11_SUBRESOURCE_DATA d{};
        b.ByteWidth = UINT(all.size() * sizeof(Vertex)); b.Usage = D3D11_USAGE_DEFAULT; b.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        d.pSysMem = all.data();
        if (b.ByteWidth && SUCCEEDED(dev->CreateBuffer(&b, &d, &points))) {
            b.ByteWidth = UINT(tri.size() * 4); b.BindFlags = D3D11_BIND_INDEX_BUFFER;
            d.pSysMem = tri.data();
            if (SUCCEEDED(dev->CreateBuffer(&b, &d, &faces))) { corners = UINT(tri.size()); count = UINT(all.size()); }
        }
        reach = 0.5f;
        for (const Vertex& v : all) reach = std::max(reach, clay::dot(v.p, v.p));
        reach = sqrtf(reach) + 0.05f;
        std::vector<Vertex>().swap(all);
        std::vector<uint32_t>().swap(tri);
    }
    for (const Part& p : parts) {
        if (!points || p.from + p.v.size() > count) continue;
        for (const Vertex& v : p.v) if (clay::dot(v.p, v.p) > reach * reach) reach = clay::length(v.p) + 0.1f;
        const D3D11_BOX box{UINT(p.from * sizeof(Vertex)), 0, 0, UINT((p.from + p.v.size()) * sizeof(Vertex)), 1, 1};
        c->UpdateSubresource(points, 0, &box, p.v.data(), 0, 0);
    }
    parts.clear();
}

// w x h is the window the view was made for, `part` of it fills pw x ph, and `tile` of that is drawn now.
void Stage::Inner::consts_for(const View& v, int w, int h, const RECT& part, int pw, int ph, int samples, bool back, const RECT& tile, Consts* k) {
    memset(k, 0, sizeof *k);
    const Camera e(v.look);
    auto put = [](float* m, int row, int col, float f) { m[col * 4 + row] = f; };       // the card reads column after column
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) put(k->eye, i, j, e.r[i * 3 + j]);
    put(k->eye, 2, 3, -e.distance);
    put(k->eye, 3, 3, 1);
    const float near_ = std::max(0.05f, e.distance - reach), far_ = e.distance + reach;
    // Where a point of the eye's picture lies in the window, in pixels: middle + u * h / 2. Then into the tile, -1 .. 1.
    const float s = float(pw) / float(part.right - part.left), scale = s * float(h) / 2 / e.half;
    const float mx = (float(w) / 2 + e.x * float(h) / 2 - float(part.left)) * s - float(tile.left), my = (float(h) / 2 - e.y * float(h) / 2 - float(part.top)) * s - float(tile.top);
    const float tw = float(tile.right - tile.left), th = float(tile.bottom - tile.top);
    (void)ph;
    put(k->clip, 0, 0, 2 * scale / tw);
    put(k->clip, 0, 2, -(2 * mx / tw - 1));
    put(k->clip, 1, 1, 2 * scale / th);
    put(k->clip, 1, 2, -(1 - 2 * my / th));
    put(k->clip, 2, 2, -far_ / (far_ - near_));
    put(k->clip, 2, 3, -far_ * near_ / (far_ - near_));
    put(k->clip, 3, 2, -1);
    const V l = clay::unit({v.look.light[0], v.look.light[1], v.look.light[2]});
    const V z = e.from_eye(l), x = clay::unit(clay::cross(fabsf(z.y) < 0.9f ? V{0, 1, 0} : V{1, 0, 0}, z)), y = clay::cross(z, x);
    const V rows[2] = {x, y};
    for (int i = 0; i < 2; ++i) { put(k->lamp, i, 0, rows[i].x / reach); put(k->lamp, i, 1, rows[i].y / reach); put(k->lamp, i, 2, rows[i].z / reach); }
    put(k->lamp, 2, 0, -z.x / (2 * reach)); put(k->lamp, 2, 1, -z.y / (2 * reach)); put(k->lamp, 2, 2, -z.z / (2 * reach)); put(k->lamp, 2, 3, 0.5f);
    put(k->lamp, 3, 3, 1);
    k->light[0] = l.x; k->light[1] = l.y; k->light[2] = l.z;
    for (int i = 0; i < 3; ++i) { k->back[i] = float(v.back >> (16 - 8 * i) & 255) / 255; k->ink[i] = float(v.line >> (16 - 8 * i) & 255) / 255; }
    k->ink[3] = 0.045f * scale * float(samples);
    k->size[0] = tw * float(samples); k->size[1] = th * float(samples); k->size[2] = float(samples);
    k->size[3] = std::max(1.0f, float(ph) / 900.0f * 1.3f) * float(samples) / 1.0f;
    k->depth[0] = near_; k->depth[1] = far_; k->depth[2] = back; k->depth[3] = float(v.style);
    k->cel[0] = v.edge; k->cel[1] = v.soft; k->cel[2] = v.cast; k->cel[3] = v.inked;
    for (int i = 0; i < 3; ++i) k->dusk[i] = float(v.shade >> (16 - 8 * i) & 255) / 255;
    k->dusk[3] = v.dark;
    k->pen[0] = v.inner; k->pen[1] = v.weight; k->pen[2] = back && v.veil; k->pen[3] = float(v.pass);
    const float m = float(samples);
    k->frame[0] = float(v.frame.left) * m; k->frame[1] = float(v.frame.top) * m; k->frame[2] = float(v.frame.right - v.frame.left) * m; k->frame[3] = float(v.frame.bottom - v.frame.top) * m;
    k->more[0] = fine > 1 ? 3.4f : 0; k->more[1] = back && v.behind && under_r; k->more[2] = 0.72f; k->more[3] = v.mild;
}

void Stage::Inner::draw(const Consts& k, const View& v, ID3D11RenderTargetView* to, int w, int h) {
    const int sw = int(k.size[0]), sh = int(k.size[1]);
    if (!targets(sw, sh)) return;
    c->UpdateSubresource(consts, 0, nullptr, &k, 0, 0);
    c->VSSetConstantBuffers(0, 1, &consts);
    c->PSSetConstantBuffers(0, 1, &consts);
    ID3D11ShaderResourceView* off[5] = {};
    c->PSSetShaderResources(0, 5, off);
    c->PSSetConstantBuffers(1, 1, &which);
    auto clay_ = [&](bool named) {
        if (!corners) return;
        if (v.ranges.empty()) { c->DrawIndexed(corners, 0, 0); return; }
        for (const Range& r : v.ranges) {
            if (r.from >= corners) continue;
            if (named) {
                float id[324] = {float(r.id % 250 + 1) / 255};
                ID3D11ShaderResourceView* in[clay::PRINTS] = {};
                UINT n = 0;
                for (const clay::Print& p : r.prints) {
                    if (n >= clay::PRINTS || !p.of) break;
                    if (!(in[n] = pic(p.of))) continue;
                    float* o = id + 4 + n * 20;
                    memcpy(o, p.m, 48);
                    o[12] = p.eye.x; o[13] = p.eye.y; o[14] = p.eye.z; o[15] = p.near_; o[16] = p.far_;
                    ++n;
                }
                id[1] = float(n);
                id[2] = (floorf(std::min(1.0f, std::max(0.0f, r.shadow)) * 200 + 0.5f) * 256 + floorf(std::min(1.0f, std::max(0.0f, r.gloss)) * 200 + 0.5f)) / 65535;
                c->UpdateSubresource(which, 0, nullptr, id, 0, 0);
                c->PSSetShaderResources(8, UINT(clay::PRINTS), in);
            }
            c->DrawIndexed(std::min(r.count, corners - r.from), r.from, 0);
        }
    };
    const UINT stride = sizeof(Vertex), at = 0;
    if (points && faces) { c->IASetVertexBuffers(0, 1, &points, &stride, &at); c->IASetIndexBuffer(faces, DXGI_FORMAT_R32_UINT, 0); }
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->IASetInputLayout(layout);
    c->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    c->OMSetDepthStencilState(test, 0);
    // What the lamp sees.
    D3D11_VIEWPORT port{0, 0, SHADOW, SHADOW, 0, 1};
    c->RSSetViewports(1, &port);
    c->RSSetState(both);
    c->OMSetRenderTargets(0, nullptr, shade_d);
    c->ClearDepthStencilView(shade_d, D3D11_CLEAR_DEPTH, 1, 0);
    c->VSSetShader(vs_lamp, nullptr, 0);
    c->PSSetShader(nullptr, nullptr, 0);
    clay_(false);
    // What the eye sees.
    port = {0, 0, float(sw), float(sh), 0, 1};
    c->RSSetViewports(1, &port);
    c->RSSetState(solid);
    ID3D11RenderTargetView* three[3] = {paint_t, form_t, mark_t};
    c->OMSetRenderTargets(3, three, deep_d);
    const float zero[4] = {};
    c->ClearRenderTargetView(paint_t, zero);
    c->ClearRenderTargetView(form_t, zero);
    c->ClearRenderTargetView(mark_t, zero);
    c->ClearDepthStencilView(deep_d, D3D11_CLEAR_DEPTH, 1, 0);
    c->VSSetShader(vs, nullptr, 0);
    c->PSSetShader(ps, nullptr, 0);
    c->PSSetShaderResources(0, 1, &shade_r);
    c->PSSetSamplers(0, 1, &cmp);
    c->PSSetSamplers(1, 1, &soft);
    c->PSSetSamplers(2, 1, &crisp);
    clay_(true);
    // Light and lines, several samples to a pixel.
    port = {0, 0, float(w), float(h), 0, 1};
    c->RSSetViewports(1, &port);
    c->RSSetState(both);
    c->OMSetRenderTargets(1, &to, nullptr);
    c->OMSetDepthStencilState(none, 0);
    c->IASetInputLayout(nullptr);
    c->VSSetShader(vs_all, nullptr, 0);
    c->PSSetShader(ps_all, nullptr, 0);
    ID3D11ShaderResourceView* in[5] = {nullptr, paint_r, form_r, mark_r, under_r};
    c->PSSetShaderResources(0, 5, in);
    c->Draw(3, 0);
    c->PSSetShaderResources(0, 5, off);
}

void Stage::Inner::overlay(const View& v, int w, int h) {
    struct P { float x, y, c[4]; };
    std::vector<P> p;
    const float W = float(w), H = float(h);
    const Camera e(v.look);
    auto where = [&](V q, float* x, float* y) { return e.where(q, w, h, x, y); };
    auto line = [&](float x0, float y0, float x1, float y1, float wide, uint32_t col, float a) {
        const float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
        if (l < 1e-3f || p.size() + 6 > LINES_MOST) return;
        const float nx = -dy / l * wide / 2, ny = dx / l * wide / 2;
        const float q[6][2] = {{x0 + nx, y0 + ny}, {x1 + nx, y1 + ny}, {x1 - nx, y1 - ny}, {x0 + nx, y0 + ny}, {x1 - nx, y1 - ny}, {x0 - nx, y0 - ny}};
        for (const auto& o : q) p.push_back({o[0] / W * 2 - 1, 1 - o[1] / H * 2, {float(col >> 16 & 255) / 255, float(col >> 8 & 255) / 255, float(col & 255) / 255, a}});
    };
    if (v.frame.right > v.frame.left) {         // outside the canvas it is darker
        const float l = float(v.frame.left), t = float(v.frame.top), r = float(v.frame.right), b = float(v.frame.bottom);
        const bool light = (v.back >> 8 & 255) > 128;
        const uint32_t veil = v.back, rim = light ? 0x000000 : 0xffffff;
        line(0, t / 2, W, t / 2, t, veil, 0.6f); line(0, (b + H) / 2, W, (b + H) / 2, H - b, veil, 0.6f);
        line(l / 2, t, l / 2, b, l, veil, 0.6f); line((r + W) / 2, t, (r + W) / 2, b, W - r, veil, 0.6f);
        line(l, t, r, t, 1, rim, 0.45f); line(l, b, r, b, 1, rim, 0.45f); line(l, t, l, b, 1, rim, 0.45f); line(r, t, r, b, 1, rim, 0.45f);
    }
    if (v.ring) for (int o = 0; o <= int(v.mirror); ++o) {
        V at = v.at, n = v.normal;
        if (o) { at.x = -at.x; n.x = -n.x; }
        const V a = clay::unit(clay::cross(fabsf(n.y) < 0.9f ? V{0, 1, 0} : V{1, 0, 0}, n)), b = clay::cross(n, a);
        float px = 0, py = 0;
        bool had = false;
        const int N = 56;
        for (int i = 0; i <= N; ++i) {
            const float t = float(i) * 6.2831853f / N;
            float x, y;
            const bool ok = where(at + (a * cosf(t) + b * sinf(t)) * v.radius, &x, &y);
            if (ok && had) { line(px, py, x, y, 3.2f, 0x000000, o ? 0.18f : 0.4f); line(px, py, x, y, 1.4f, 0xffffff, o ? 0.4f : 0.95f); }
            px = x; py = y; had = ok;
        }
    }
    for (const Stroke& s : v.strokes) line(s.x0, s.y0, s.x1, s.y1, s.wide, s.color, s.a);
    if (v.lamp) {           // a small ball in the corner of the frame that shows the light
        const bool framed = v.frame.right > v.frame.left;
        const float r = std::max(26.0f, H / 18), cx = (framed ? float(v.frame.right) : W) - r - 14, cy = (framed ? float(v.frame.top) : 0) + r + 14;
        const V l = clay::unit({v.look.light[0], v.look.light[1], v.look.light[2]});
        for (int i = 0; i < 40; ++i) { const float a = float(i) * 0.15708f, b = a + 0.15708f; line(cx + r * cosf(a), cy + r * sinf(a), cx + r * cosf(b), cy + r * sinf(b), 2, 0xffc850, 0.9f); }
        const float x = cx + l.x * r, y = cy - l.y * r;
        line(cx, cy, x, y, 2, 0xffc850, l.z >= 0 ? 0.9f : 0.35f);
        line(x - 5, y, x + 5, y, 10, 0xffc850, l.z >= 0 ? 1.0f : 0.45f);
    }
    if (p.empty()) return;
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(c->Map(lines, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    memcpy(m.pData, p.data(), p.size() * sizeof(P));
    c->Unmap(lines, 0);
    const UINT stride = sizeof(P), at = 0;
    c->IASetVertexBuffers(0, 1, &lines, &stride, &at);
    c->IASetInputLayout(line_layout);
    c->VSSetShader(vs_line, nullptr, 0);
    c->PSSetShader(ps_line, nullptr, 0);
    c->OMSetBlendState(over, nullptr, 0xffffffff);
    c->Draw(UINT(p.size()), 0);
}

bool Stage::Inner::shoot(Shot& s) {
    const int TILE = s.quick ? 640 : 512, RIM = s.quick ? 64 : 128, samples = s.quick ? 2 : 4;       // lines look a few pixels around themselves
    ID3D11Texture2D *&t = shot_t, *&back = shot_back;
    ID3D11RenderTargetView*& v = shot_v;
    D3D11_TEXTURE2D_DESC d{};
    const bool fresh = shot_n != TILE + 2 * RIM;
    if (fresh) { drop(v); drop(t); drop(back); shot_n = 0; }
    d.Width = d.Height = TILE + 2 * RIM; d.MipLevels = d.ArraySize = 1; d.SampleDesc.Count = 1; d.Format = DXGI_FORMAT_R16G16B16A16_UNORM; d.BindFlags = D3D11_BIND_RENDER_TARGET;
    bool ok = !fresh || (SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &t)) && SUCCEEDED(dev->CreateRenderTargetView(t, nullptr, &v)));
    d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ok = ok && (!fresh || SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &back)));
    if (ok) shot_n = TILE + 2 * RIM;
    if (ok) s.px.assign(size_t(s.pw) * size_t(s.ph) * 4, 0);
    for (int y = 0; ok && y < s.ph; y += TILE) for (int x = 0; ok && x < s.pw; x += TILE) {
        const RECT tile{x - RIM, y - RIM, x + TILE + RIM, y + TILE + RIM};
        Consts k;
        consts_for(s.view, s.w, s.h, s.part, s.pw, s.ph, samples, false, tile, &k);
        draw(k, s.view, v, TILE + 2 * RIM, TILE + 2 * RIM);
        c->OMSetRenderTargets(0, nullptr, nullptr);
        c->CopyResource(back, t);
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(c->Map(back, 0, D3D11_MAP_READ, 0, &m))) { ok = false; break; }
        const int w = std::min(TILE, s.pw - x), h = std::min(TILE, s.ph - y);
        for (int r = 0; r < h; ++r) {
            const auto* from = reinterpret_cast<const uint16_t*>(static_cast<const char*>(m.pData) + size_t(r + RIM) * m.RowPitch) + RIM * 4;
            uint16_t* to = &s.px[(size_t(y + r) * size_t(s.pw) + size_t(x)) * 4];
            for (int i = 0; i < w; ++i, from += 4, to += 4) {
                const uint32_t a = (uint32_t(from[3]) * 16384 + 32767) / 65535;
                to[3] = uint16_t(a);
                for (int q = 0; q < 3; ++q) to[q] = uint16_t(std::min(a, (uint32_t(from[2 - q]) * 16384 + 32767) / 65535));
            }
        }
        c->Unmap(back, 0);
    }
    held = ok && s.keep;
    if (!held) let_go();
    return ok;
}
void Stage::Inner::let_go() {
    drop(shot_v); drop(shot_t); drop(shot_back);
    shot_n = 0;
    held = false;
    drop(paint_t); drop(form_t); drop(mark_t); drop(paint_r); drop(form_r); drop(mark_r); drop(deep_d); drop(paint); drop(form); drop(mark); drop(deep);
    gw = gh = 0;
    c->ClearState(); c->Flush();
}

void Stage::Inner::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    good = begin();
    SetEvent(ready);
    while (good) {
        WaitForSingleObject(wake, INFINITE);
        View v;
        int w_ = 0, h_ = 0;
        bool go = false;
        Shot* s;
        {
            std::lock_guard<std::mutex> hold(lock);
            if (quit) break;
            take();
            s = shot;
            shot = nullptr;
            if (want) { go = true; want = false; v = view; w_ = w; h_ = h; }
        }
        if (s) { s->ok = shoot(*s); s->done = true; SetEvent(taken); }
        if (go && held && !s) let_go();
        if (go && chain && w_ > 0 && h_ > 0 && resize(w_, h_)) {
            Consts k;
            const RECT all_{0, 0, w_, h_};
            consts_for(v, w_, h_, all_, w_, h_, fine, true, all_, &k);
            draw(k, v, screen, w_, h_);
            overlay(v, w_, h_);
            chain->Present(1, 0);
            v.ranges.clear();
            drop_pics(false);
        }
        if (FAILED(dev->GetDeviceRemovedReason())) { std::lock_guard<std::mutex> hold(lock); dead = true; break; }
    }
    {
        std::lock_guard<std::mutex> hold(lock);
        if (shot) { shot->done = true; shot = nullptr; }
        if (!quit) dead = true;
    }
    SetEvent(taken);
    finish();
    CoUninitialize();
}

bool Stage::open(HWND window) {
    if (thread) return true;
    in = new Inner;
    in->window = window;
    thread = CreateThread(nullptr, 0, Inner::start, in, 0, nullptr);
    if (thread) while (MsgWaitForMultipleObjects(1, &in->ready, FALSE, 15000, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1) { MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); }
    if (!thread || !in->good) { close(); return false; }
    wcscpy(name, in->name);
    return true;
}
void Stage::close() {
    if (!in) return;
    { std::lock_guard<std::mutex> hold(in->lock); in->quit = true; }
    SetEvent(in->wake);
    // The card may need a message of the window answered; one that hangs is left behind with what it holds.
    bool over_ = !thread;
    for (const ULONGLONG t = GetTickCount64(); !over_ && GetTickCount64() - t < 5000;) {
        const DWORD r = MsgWaitForMultipleObjects(1, &thread, FALSE, 200, QS_SENDMESSAGE);
        if (r == WAIT_OBJECT_0) over_ = true;
        else { MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); }
    }
    if (thread) CloseHandle(thread);
    if (over_) delete in; else store::log(L"3D: the graphics card does not answer");
    thread = nullptr;
    in = nullptr;
}
bool Stage::lost() { if (!in) return false; std::lock_guard<std::mutex> hold(in->lock); return in->dead; }
void Stage::show(const View& v, int w, int h) {
    if (!in) return;
    { std::lock_guard<std::mutex> hold(in->lock); in->view = v; in->w = w; in->h = h; in->want = true; }
    SetEvent(in->wake);
}
void Stage::backdrop(const uint32_t* px, int w, int h) {
    if (!in) return;
    std::lock_guard<std::mutex> hold(in->lock);
    in->picture_.assign(px, px + size_t(w) * size_t(h));
    in->picture_w = w; in->picture_h = h;
    in->picture_new = true;
}
void Stage::update(clay::Work& w) {
    if (!in) return;
    const clay::Mesh& m = w.m;
    auto one = [&](size_t i) { return Vertex{m.p[i], m.n[i], m.color[i]}; };
    std::vector<Vertex> v;
    if (w.all_stale) {
        v.resize(m.p.size());
        for (size_t i = 0; i < v.size(); ++i) v[i] = one(i);
        std::lock_guard<std::mutex> hold(in->lock);
        in->all.swap(v);
        in->tri = m.tri;
        in->parts.clear();
        in->whole = true;
    } else {
        std::vector<Inner::Part> parts;
        for (size_t g = 0; g < w.stale.size(); ++g) {
            if (!w.stale[g]) continue;
            size_t e = g;
            while (e + 1 < w.stale.size() && w.stale[e + 1]) ++e;
            Inner::Part p;
            p.from = uint32_t(g * clay::Mesh::GROUP);
            const size_t end = std::min(m.p.size(), (e + 1) * clay::Mesh::GROUP);
            p.v.reserve(end - p.from);
            for (size_t i = p.from; i < end; ++i) p.v.push_back(one(i));
            parts.push_back(std::move(p));
            g = e;
        }
        if (parts.empty()) return;
        std::lock_guard<std::mutex> hold(in->lock);
        if (in->whole) for (const auto& p : parts) std::copy(p.v.begin(), p.v.end(), in->all.begin() + p.from);     // not taken yet
        else for (auto& p : parts) in->parts.push_back(std::move(p));
    }
    w.all_stale = false;
    std::fill(w.stale.begin(), w.stale.end(), uint8_t(0));
    if (w.stale.size() != m.near_.size()) w.stale.assign(m.near_.size(), 0);
}
bool Stage::picture(const View& v, int w, int h, const RECT& part, int pw, int ph, std::vector<uint16_t>* px, bool keep, bool quick) {
    if (!in || pw < 1 || ph < 1 || part.right <= part.left) return false;
    Inner::Shot s{v, w, h, pw, ph, part, {}, keep, quick};
    { std::lock_guard<std::mutex> hold(in->lock); if (in->dead) return false; in->shot = &s; }
    ResetEvent(in->taken);
    SetEvent(in->wake);
    for (;;) {
        const HANDLE both[2] = {in->taken, thread};
        const DWORD r = MsgWaitForMultipleObjects(2, both, FALSE, INFINITE, QS_SENDMESSAGE);
        if (r == WAIT_OBJECT_0 + 2) { MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); continue; }
        std::lock_guard<std::mutex> hold(in->lock);
        if (s.done || r == WAIT_OBJECT_0 + 1) { in->shot = nullptr; break; }
    }
    if (!s.ok) return false;
    *px = std::move(s.px);
    return true;
}
}  // namespace stage
