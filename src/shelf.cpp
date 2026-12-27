#include "shelf.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <string.h>
#include <algorithm>
#include <thread>
#include "store.h"

namespace shelf {
using clay::V;
namespace {
const char SHADER[] = R"(
cbuffer C : register(b0) {
    float4x4 thing, eye, lamp, below;
    float4 from;
    float4 sun;
    float4 body, back;
    float4 fit;
    float4 how;
    float4 plane;
    float4 art;
    float4 rim;
};
Texture2D paint : register(t0);
Texture2D<float> foil : register(t1);
Texture2D<float> thrown : register(t2);
Texture2D<float> under : register(t3);
SamplerState fine : register(s0);
SamplerComparisonState cmp : register(s1);
SamplerState near_ : register(s2);
struct Vin { float3 p : P; float3 n : N; float2 uv : U; float s : S; };
struct Mid { float4 at : SV_Position; float3 w : W; float3 n : N; float2 uv : U; nointerpolation float s : S; };
Mid vs(Vin i) {
    Mid o;
    const float4 w = mul(thing, float4(i.p, 1));
    o.w = w.xyz; o.at = mul(eye, w); o.n = mul((float3x3)thing, i.n); o.uv = i.uv; o.s = i.s;
    return o;
}
float4 vs_lamp(float3 p : P) : SV_Position { return mul(lamp, mul(thing, float4(p, 1))); }
float4 vs_below(float3 p : P) : SV_Position { return mul(below, mul(thing, float4(p, 1))); }
static const float PI = 3.14159265;
float hash(float2 p) { p = frac(p * float2(123.34, 456.21)); p += dot(p, p + 45.32); return frac(p.x * p.y); }
float2 hash2(float2 p) { return float2(hash(p), hash(p + 17.7)); }
float noise(float2 p) {
    const float2 i = floor(p), f = frac(p), u = f * f * (3 - 2 * f);
    return lerp(lerp(hash(i), hash(i + float2(1, 0)), u.x), lerp(hash(i + float2(0, 1)), hash(i + float2(1, 1)), u.x), u.y);
}
float3 lin(float3 c) { return pow(max(c, 0), 2.2); }
float panel(float3 d, float3 c, float2 half_, float soft) {
    const float3 x = normalize(cross(float3(0, 1, 0), c)), y = cross(c, x);
    const float z = dot(d, c);
    const float2 q = abs(float2(dot(d, x), dot(d, y)) / max(z, 1e-3)) - half_;
    const float2 k = 1 - smoothstep(-soft, soft, q);
    return z > 0 ? k.x * k.y * half_.x * half_.y / ((half_.x + soft * 0.35) * (half_.y + soft * 0.35)) : 0;
}
float3 studio(float3 d, float rough) {
    const float s = 0.05 + rough * 1.5;
    const float up = d.y;
    float3 c = lerp(float3(0.30, 0.29, 0.28), float3(0.62, 0.63, 0.65), smoothstep(-0.7 - rough, 0.35 + rough, up));
    c = lerp(c, c * (0.55 + 0.9 * saturate(back.rgb)), 0.6 * saturate(0.6 - up));
    c *= lerp(0.72 + 0.28 * sin(d.x * 5.5 + 0.6), 1, saturate(rough * 2.2));
    c += 3.2 * panel(d, sun.xyz, float2(0.55, 0.42), s) * float3(1.0, 0.985, 0.96);
    c += 1.7 * panel(d, normalize(float3(0.95, 0.18, 0.35)), float2(0.16, 0.9), s) * float3(0.95, 0.98, 1.0);
    c += 1.1 * panel(d, normalize(float3(-0.8, 0.25, -0.75)), float2(0.35, 0.7), s);
    c += 1.5 * panel(d, normalize(float3(0.15, 0.42, 1.0)), float2(0.85, 0.11), s);
    return c;
}
cbuffer R : register(b1) { float4 across, upward, ahead; };
float lobe(float3 d, float3 c, float2 tight) {
    const float3 x = normalize(cross(float3(0, 1, 0), c)), y = cross(c, x);
    const float2 q = float2(dot(d, x), dot(d, y));
    return dot(d, c) > 0 ? exp(-dot(q * q, tight)) : 0;
}
float gilt(float3 d) {
    const float3 x = normalize(across.xyz), y = normalize(upward.xyz), z = cross(x, y);
    d = float3(dot(d, x), dot(d, y), dot(d, z));
    const float cs = cos(sun.w), sn = sin(sun.w);
    d.xz = float2(cs * d.x + sn * d.z, cs * d.z - sn * d.x);
    float c = 0.24 + 0.24 * smoothstep(-0.7, 0.6, d.y) + 0.08 * smoothstep(0.1, 1.0, d.z);
    c += 2.7 * lobe(d, normalize(float3(0.20, 0.30, 0.93)), float2(34, 70));
    c += 2.1 * lobe(d, normalize(float3(-0.36, -0.13, 0.92)), float2(80, 30));
    c += 1.7 * lobe(d, normalize(float3(0.12, -0.44, 0.89)), float2(24, 90));
    c += 2.2 * lobe(d, normalize(float3(0.66, 0.02, 0.75)), float2(90, 22));
    c += 1.8 * lobe(d, normalize(float3(-0.52, 0.48, 0.70)), float2(30, 60));
    c += 1.9 * lobe(d, normalize(float3(-0.86, -0.05, 0.50)), float2(60, 16));
    c += 1.7 * lobe(d, normalize(float3(0.90, 0.34, 0.26)), float2(50, 18));
    c += 1.6 * lobe(d, normalize(float3(0.05, 0.80, 0.60)), float2(9, 60));
    return c;
}
float2 crumple(float2 q) {
    q += 0.55 * float2(noise(q * 0.9 + 3), noise(q * 0.9 + 47));
    const float e = 0.12;
    #define HILL(p) (noise((p) * 0.42) * 2.6 + noise((p) * 1.1 + 19) * 0.75 + abs(noise((p) * 0.8 + 51) - 0.5) * 0.55)
    const float o = HILL(q);
    return float2(HILL(q + float2(e, 0)) - o, HILL(q + float2(0, e)) - o) / e;
}
float shadow_at(float3 w, float3 n) {
    const float4 l = mul(lamp, float4(w + n * plane.w * 0.004, 1));
    if (any(abs(l.xy) > 0.98) || l.z > 0.995) return 1;
    const float2 uv = l.xy * float2(0.5, -0.5) + 0.5;
    float gap = 0, hits = 0;
    const float turn = hash(floor(w.xz * 97 / plane.w * 8) + w.y) * 6.28;
    [loop] for (int i = 0; i < 12; ++i) { const float a = turn + i * 2.4, r = sqrt((i + 0.5) / 12) * 0.035; const float d = thrown.SampleLevel(near_, uv + float2(cos(a), sin(a)) * r, 0); if (d < l.z - 0.001) { gap += l.z - d; hits += 1; } }
    if (hits < 0.5) return 1;
    const float wide = clamp(gap / hits * 0.22, 0.0012, 0.045);
    float lit = 0;
    [loop] for (int k = 0; k < 28; ++k) { const float a = turn + k * 2.4, r = sqrt((k + 0.5) / 28) * wide; lit += thrown.SampleCmpLevelZero(cmp, uv + float2(cos(a), sin(a)) * r, l.z - 0.0012); }
    return lit / 28;
}
float3 rainbow(float t) { return saturate(0.5 + 0.5 * cos(6.2832 * (t + float3(0, 0.33, 0.67)))); }
struct Skin { float3 base; float rough, metal, coat, coat_rough, rain, spark, alpha, cloth; };
void frame_of(float3 w, float3 n, float2 uv, out float3 t, out float3 b) {
    const float3 dx = ddx(w), dy = ddy(w);
    const float2 ux = ddx(uv), uy = ddy(uv);
    const float3 r1 = cross(dy, n), r2 = cross(n, dx);
    t = r1 * ux.x + r2 * uy.x; b = r1 * ux.y + r2 * uy.y;
    const float k = 1 / sqrt(max(max(dot(t, t), dot(b, b)), 1e-20));
    t *= k; b *= k;
}
float4 light_up(Mid i, bool front, out float gleam) {
    gleam = 0;
    float3 n = normalize(i.n);
    const float3 v = normalize(from.xyz - i.w);
    if (dot(n, v) < 0 && !front) n = -n;
    const int s = (int)(i.s + 0.5);
    const float2 uv = (i.uv - 0.5) * fit.xy + 0.5 + fit.zw;
    float3 t, b;
    frame_of(i.w, n, i.uv, t, b);
    const bool inked = s == 0 || s == 5 || s == 8 || s == 9;
    const float2 a = saturate(min(uv, 1 - uv) / max(fwidth(uv), 1e-6) + 0.5);
    const float inside = inked ? a.x * a.y : 0;
    float4 picture = inked ? paint.Sample(fine, uv) : float4(0, 0, 0, 0);
    if (picture.a > 0) picture.rgb /= picture.a;
    picture.a *= inside;
    float stamp = inked && how.y > 0 ? smoothstep(0.35, 0.65, foil.Sample(fine, uv)) * inside : 0;
    float hair = 0;
    if (rim.x > 0.5 && (s == 0 || s == 5 || s == 8)) {
        const float small_ = min(art.z, art.w);
        const float2 e2 = min(i.uv, 1 - i.uv) * art.zw;
        const float d = rim.y > 0.5 ? (0.5 - length(i.uv - 0.5)) * art.z - 0.03 * small_ : min(e2.x, e2.y), w = max(fwidth(d), 1e-5);
        const float one = 0.0036 * small_, two = 0.0013 * small_;
        const float2 q = float2(abs(d - 0.060 * small_), abs(d - 0.078 * small_));
        hair = max(saturate((one - q.x) / w + 0.5) * saturate(2 * one / w), saturate((two - q.y) / w + 0.5) * saturate(2 * two / w));
        stamp = max(stamp, hair);
    }
    Skin k;
    k.base = lin(body.rgb); k.rough = 0.75; k.metal = 0; k.coat = 0; k.coat_rough = 0.1; k.rain = 0; k.spark = 0; k.alpha = 1; k.cloth = 0;
    const int finish = (int)(how.x + 0.5);
    if (inked) k.base = lerp(s == 9 ? float3(1, 1, 1) : k.base, picture.rgb, picture.a);
    if (s == 0 || s == 1) {
        k.coat = finish == 0 ? 0.3 : 1; k.coat_rough = finish == 0 ? 0.42 : 0.07;
        k.rain = s == 0 && finish == 2; k.spark = s == 0 && finish == 3;
    }
    if (s == 2) { const float stripe = noise(float2(i.uv.x * 140, i.uv.y * 3)) * 0.6 + noise(float2(i.uv.x * 420, i.uv.y * 2)) * 0.4; k.base = float3(0.90, 0.87, 0.80) * lerp(0.72, 1.04, stripe); }
    if (s == 3) { k.base = float3(0.80, 0.81, 0.83); k.metal = 1; k.rough = 0.32; }
    if (s == 5) { const float2 q = i.uv * how.z * 0.9; k.cloth = 1; const float weave = 0.5 + 0.25 * sin(q.x * 6.2832) * cos(q.y * 6.2832) + 0.25 * noise(q * 2); k.base *= lerp(0.93, 1.05, weave); k.rough = 0.95; }
    if (s == 6) { k.base = float3(0.93, 0.80, 0.52); k.metal = 1; k.rough = 0.2; }
    if (s == 7) { k.base = float3(0.93, 0.92, 0.90); }
    if (s == 8) { k.coat = 1; k.coat_rough = 0.05; }
    if (s == 9) { k.alpha = picture.a; k.coat = 1; k.coat_rough = 0.06; k.rain = finish == 2; k.spark = finish == 3; if (dot(i.n, v) < 0) { k.base = float3(0.94, 0.94, 0.94); stamp = 0; k.rain = k.spark = 0; } }
    if (s == 10) { k.base = float3(0.03, 0.03, 0.035); k.coat = 1; k.coat_rough = 0.05; }
    if (s == 11) { const float g = noise(float2(i.uv.x * 5 + noise(i.uv * 3) * 1.4, i.uv.y * 60)); k.base = lerp(float3(0.42, 0.26, 0.15), float3(0.58, 0.39, 0.23), g); k.coat = 0.5; k.coat_rough = 0.35; }
    if (s == 4) { k.base = 1; k.alpha = 0.05; k.coat = 1; k.coat_rough = 0.03; }

    const int leaf = (int)(how.y + 0.5) - 1;
    float3 m = n;
    if (stamp > 0.001 || (inked && how.y > 0)) {
        const float2 e = 1.5 / art.xy;
        const float2 slope = float2(foil.Sample(fine, uv + float2(e.x, 0)) - foil.Sample(fine, uv - float2(e.x, 0)), foil.Sample(fine, uv + float2(0, e.y)) - foil.Sample(fine, uv - float2(0, e.y)));
        m = normalize(n - (t * slope.x + b * slope.y) * 0.45);
        const float2 q = i.uv * art.zw * (26 / how.z);
        const float calm = 1 - 0.75 * hair;
        const float2 fold = crumple(q), grain = float2(noise(q * 11), noise(q * 11 + 31)) - 0.5 + 0.7 * (float2(noise(q * 27), noise(q * 27 + 77)) - 0.5);
        m = normalize(m + stamp * calm * (t * (fold.x * 0.060 + grain.x * 0.062) + b * (fold.y * 0.060 + grain.y * 0.062)));
        const float3 metal[4] = {float3(1.00, 0.46, 0.035), float3(0.80, 0.81, 0.84), float3(1.00, 0.37, 0.24), float3(0.92, 0.92, 0.95)};
        const float grey = dot(picture.rgb, float3(0.3, 0.59, 0.11));
        const float3 own = max(lerp(grey, picture.rgb, 1.18), 0) * 1.45;
        k.base = lerp(k.base, leaf == 0 && hair < 0.01 ? own : metal[max(leaf - 1, 0)], stamp); k.metal = lerp(k.metal, 1, stamp); k.rough = lerp(k.rough, 0.17, stamp); k.coat *= 1 - stamp; k.alpha = max(k.alpha, stamp);
        k.rain = max(k.rain * (1 - stamp), leaf == 4 ? stamp : 0); k.spark *= 1 - stamp;
    }
    const float nv = saturate(dot(m, v)), shade = shadow_at(i.w, n);
    const float3 r = reflect(-v, m), h = normalize(v + sun.xyz);
    const float key = saturate(dot(m, sun.xyz));
    const float floor_ = plane.x > 0.5 ? saturate((i.w.y - plane.y) / (plane.w * 0.25)) : 1;
    const float room = (0.62 + 0.16 * m.y + 0.10 * m.z) * lerp(0.72, 1, floor_);
    float3 c = k.base * (1 - k.metal) * (key * shade * 0.62 + room) * float3(1.0, 0.995, 0.985);
    c += k.cloth * k.base * pow(1 - nv, 3) * 0.25;
    const float open = lerp(0.55, 1, shade);
    if (s == 0 || s == 8) c = lerp(c, k.base * (1 - k.metal) * (0.80 + 0.21 * key * lerp(0.35, 1, shade) + 0.035 * m.y), s == 0 && finish < 2 ? 0.88 : 0.5);
    if (k.metal > 0) {
        const float3 plain = k.base * lerp(1, k.base, 0.3) * studio(r, k.rough) * open, gold = k.base * gilt(r) * lerp(0.7, 1, shade);
        c += k.metal * lerp(plain, gold, stamp);
    }
    const float edge = 0.04 + 0.96 * pow(1 - nv, 5);
    c += k.coat * edge * max(studio(r, k.coat_rough) - 0.38, 0) * 1.25 * open;
    if (k.rain > 0) {
        const float2 q = i.uv * how.z;
        const float bend = dot(h, t) * 2.4 + dot(h, b) * 1.7 + dot(v, t) * 1.3 + noise(q * 0.03) * 0.35;
        const float3 hue = rainbow(bend * 1.6 + 0.1);
        const float bright = 0.35 + 0.65 * pow(saturate(dot(m, h)), 6);
        c = k.metal > 0.5 ? lerp(c, c * (0.35 + 1.5 * hue), 0.75 * k.rain) : lerp(c, c * 0.72 + (0.55 * hue + 0.12) * bright * (0.35 + 0.65 * k.base), 0.62 * k.rain);
    }
    if (k.spark > 0) {
        [unroll] for (int z = 0; z < 2; ++z) {
            const float2 q = i.uv * how.z * (z ? 1.1 : 0.55), cell = floor(q);
            const float2 o = hash2(cell + z * 91) - 0.5, tip = hash2(cell + 7 + z * 53) - 0.5;
            const float3 g = normalize(m + (t * tip.x + b * tip.y) * 0.9);
            const float hit = pow(saturate(dot(g, h)), 260) + 0.35 * pow(saturate(dot(g, normalize(v + float3(0.6, 0.2, 0.75)))), 260);
            const float dot_ = saturate(1.4 - length(frac(q) - 0.5 - o * 0.5) * 5);
            c += k.spark * hit * dot_ * 3 * lerp(1, rainbow(hash(cell)), 0.55);
        }
    }
    if (s == 4) {
        const float rim = 1 - smoothstep(0.25, 0.75, abs(i.uv.x));
        k.alpha = saturate(0.05 + edge * 0.9 + rim * 0.42);
        c = studio(r, 0.03) * edge + rim * (0.42 * studio(refract(-v, n, 0.67), 0.1) * float3(0.93, 1.0, 0.98) + 0.05);
        return float4(c, k.alpha);
    }
    return float4(c * k.alpha, k.alpha);
}
float4 ps(Mid i, bool front : SV_IsFrontFace) : SV_Target {
    float g;
    float4 c = light_up(i, front, g);
    if (c.a < 0.004) discard;
    return float4(saturate(c.rgb), c.a);
}
struct All { float4 at : SV_Position; float2 p : P; };
All vs_all(uint i : SV_VertexID) { All o; o.p = float2(i == 1 ? 3 : -1, i == 2 ? -3 : 1); o.at = float4(o.p, 1, 1); return o; }
float4 ps_back(All i) : SV_Target {
    const float3 d = normalize(ahead.xyz + across.xyz * i.p.x + upward.xyz * i.p.y);
    float3 c = lin(back.rgb);
    const float glow = 1 - 0.10 * dot(i.p * float2(0.75, 0.85), i.p * float2(0.75, 0.85)) + 0.03 * i.p.y;
    float dark = 0;
    if (plane.x > 0.5) {
        const float3 n = plane.z > 0.5 ? float3(0, 0, 1) : float3(0, 1, 0);
        const float t = (plane.y - dot(from.xyz, n)) / dot(d, n);
        if (t > 0) {
            const float3 w = from.xyz + d * t;
            dark = 1 - shadow_at(w, n);
            const float4 l = mul(below, float4(w, 1));
            const float2 uv = l.xy * float2(0.5, -0.5) + 0.5;
            float near = 0;
            const float turn = hash(i.at.xy) * 6.28;
            [loop] for (int k = 0; k < 40; ++k) { const float a = turn + k * 2.4, q = (k + 0.5) / 40, r = q * q * 0.13; const float h = under.SampleLevel(near_, uv + float2(cos(a), sin(a)) * r, 0) * 4; near += saturate(1 - h / 0.30) * saturate(1 - h / 0.30) * (1.25 - q * 0.5); }
            const float fade = saturate(1.6 - length(w - n * dot(w, n)) / (plane.w * 3));
            dark = saturate(dark * 0.36 + near / 40 * 0.85 * (1 - dark * 0.36)) * fade;
        }
    }
    if (how.w > 0.5) return float4(0, 0, 0, dark * 0.8);
    c = c * glow * (1 - dark * (1 - 0.18 * lin(back.rgb)));
    return float4(saturate(c + (hash(i.at.xy) - 0.5) * 0.004), 1);
}
)";
struct Consts { float thing[16], eye[16], lamp[16], below[16], from[4], sun[4], body[4], back[4], fit[4], how[4], plane[4], art[4], rim[4]; };
struct Rays { float across[4], upward[4], ahead[4]; };
template <class T> void drop(T*& p) { if (p) p->Release(); p = nullptr; }
constexpr int SHADOW = 2048, MANY = 4;
void cell(float* m, int row, int col, float f) { m[col * 4 + row] = f; }
}  // namespace

struct Shelf::Inner {
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* c = nullptr;
    ID3D11VertexShader *vs = nullptr, *vs_lamp = nullptr, *vs_below = nullptr, *vs_all = nullptr;
    ID3D11PixelShader *ps = nullptr, *ps_back = nullptr;
    ID3D11InputLayout* layout = nullptr;
    ID3D11Buffer *points = nullptr, *faces = nullptr, *consts = nullptr, *rays = nullptr;
    ID3D11Texture2D *art = nullptr, *leaf = nullptr, *map_[2] = {}, *color = nullptr, *deep = nullptr, *flat = nullptr, *read = nullptr;
    ID3D11ShaderResourceView *art_r = nullptr, *leaf_r = nullptr, *map_r[2] = {};
    ID3D11DepthStencilView *map_d[2] = {}, *deep_d = nullptr;
    ID3D11RenderTargetView* color_t = nullptr;
    ID3D11SamplerState *fine = nullptr, *cmp = nullptr, *near_ = nullptr;
    ID3D11RasterizerState *both = nullptr, *front = nullptr, *behind = nullptr;
    ID3D11DepthStencilState *test = nullptr, *peek = nullptr, *none = nullptr;
    ID3D11BlendState* over = nullptr;
    int tw = 0, th = 0, art_w = 1, art_h = 1;
    bool stamped = false;
    UINT solid = 0, clear_ = 0;
    goods::Fit fit;
    bool hung = false, round = false;
    float reach = 1, floor_ = 0, wall_ = 0;
    std::vector<V> spots;
    V middle;

    bool begin();
    void finish();
    bool targets(int w, int h);
};

bool Shelf::Inner::begin() {
    HMODULE d3d = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), hlsl = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!d3d || !hlsl) return false;
    const auto create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(d3d, "D3D11CreateDevice")));
    const auto compile = reinterpret_cast<pD3DCompile>(reinterpret_cast<void*>(GetProcAddress(hlsl, "D3DCompile")));
    if (!create || !compile) return false;
    const D3D_FEATURE_LEVEL level[] = {D3D_FEATURE_LEVEL_11_0};
    if (FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, level, 1, D3D11_SDK_VERSION, &dev, nullptr, &c)) && FAILED(create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, level, 1, D3D11_SDK_VERSION, &dev, nullptr, &c))) return false;
    bool ok = true;
    static const struct { const char *entry, *model; } ENTRIES[] = {{"vs", "vs_5_0"}, {"vs_lamp", "vs_5_0"}, {"vs_below", "vs_5_0"}, {"vs_all", "vs_5_0"}, {"ps", "ps_5_0"}, {"ps_back", "ps_5_0"}};
    static std::vector<uint8_t> ready[6];
    std::vector<std::thread> crew;
    for (int i = 0; i < 6; ++i) if (ready[i].empty()) crew.emplace_back([compile, i] {
        ID3DBlob *b = nullptr, *bad = nullptr;
        if (FAILED(compile(SHADER, sizeof SHADER - 1, nullptr, nullptr, nullptr, ENTRIES[i].entry, ENTRIES[i].model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &bad)) && bad) {
            store::log(L"goods: %hs", static_cast<const char*>(bad->GetBufferPointer()));
#ifdef PLUGIN_DEV
            printf("%s\n", static_cast<const char*>(bad->GetBufferPointer()));
#endif
        }
        if (b) { const auto* p = static_cast<const uint8_t*>(b->GetBufferPointer()); ready[i].assign(p, p + b->GetBufferSize()); }
        drop(bad); drop(b);
    });
    for (auto& t : crew) t.join();
    const D3D11_INPUT_ELEMENT_DESC v[] = {{"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"N", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"U", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"S", 0, DXGI_FORMAT_R32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    const auto vertex = [&](int i, ID3D11VertexShader** s, bool with) { const auto& b = ready[i]; ok = ok && !b.empty() && SUCCEEDED(dev->CreateVertexShader(b.data(), b.size(), nullptr, s)) && (!with || SUCCEEDED(dev->CreateInputLayout(v, 4, b.data(), b.size(), &layout))); };
    const auto pixel = [&](int i, ID3D11PixelShader** s) { const auto& b = ready[i]; ok = ok && !b.empty() && SUCCEEDED(dev->CreatePixelShader(b.data(), b.size(), nullptr, s)); };
    vertex(0, &vs, true); vertex(1, &vs_lamp, false); vertex(2, &vs_below, false); vertex(3, &vs_all, false);
    pixel(4, &ps); pixel(5, &ps_back);
    D3D11_BUFFER_DESC b{};
    b.ByteWidth = sizeof(Consts); b.Usage = D3D11_USAGE_DEFAULT; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ok = ok && SUCCEEDED(dev->CreateBuffer(&b, nullptr, &consts));
    b.ByteWidth = sizeof(Rays);
    ok = ok && SUCCEEDED(dev->CreateBuffer(&b, nullptr, &rays));
    for (int i = 0; i < 2; ++i) {
        D3D11_TEXTURE2D_DESC t{};
        t.Width = t.Height = i ? SHADOW / 4 : SHADOW; t.MipLevels = t.ArraySize = 1; t.Format = DXGI_FORMAT_R32_TYPELESS; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format = DXGI_FORMAT_D32_FLOAT; dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R32_FLOAT; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sv.Texture2D.MipLevels = 1;
        ok = ok && SUCCEEDED(dev->CreateTexture2D(&t, nullptr, &map_[i])) && SUCCEEDED(dev->CreateDepthStencilView(map_[i], &dv, &map_d[i])) && SUCCEEDED(dev->CreateShaderResourceView(map_[i], &sv, &map_r[i]));
    }
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_ANISOTROPIC; sd.MaxAnisotropy = 8; sd.MaxLOD = D3D11_FLOAT32_MAX; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &fine));
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    for (float& e : sd.BorderColor) e = 1;
    ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &near_));
    sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT; sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &cmp));
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE; rd.FrontCounterClockwise = TRUE; rd.MultisampleEnable = TRUE;
    ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &both));
    rd.CullMode = D3D11_CULL_BACK;
    ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &front));
    rd.CullMode = D3D11_CULL_FRONT;
    ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &behind));
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_LESS;
    ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&dd, &test));
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&dd, &peek));
    dd.DepthEnable = FALSE;
    ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&dd, &none));
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    return ok && SUCCEEDED(dev->CreateBlendState(&bd, &over));
}
void Shelf::Inner::finish() {
    if (c) { c->ClearState(); c->Flush(); }
    drop(vs); drop(vs_lamp); drop(vs_below); drop(vs_all); drop(ps); drop(ps_back); drop(layout); drop(points); drop(faces); drop(consts); drop(rays);
    drop(art_r); drop(leaf_r); drop(art); drop(leaf);
    for (int i = 0; i < 2; ++i) { drop(map_r[i]); drop(map_d[i]); drop(map_[i]); }
    drop(color_t); drop(deep_d); drop(color); drop(deep); drop(flat); drop(read);
    drop(fine); drop(cmp); drop(near_); drop(both); drop(front); drop(behind); drop(test); drop(peek); drop(none); drop(over);
    if (c) { c->ClearState(); c->Flush(); }
    drop(c); drop(dev);
}
bool Shelf::Inner::targets(int w, int h) {
    if (w == tw && h == th && read) return true;
    drop(color_t); drop(deep_d); drop(color); drop(deep); drop(flat); drop(read);
    tw = th = 0;
    D3D11_TEXTURE2D_DESC t{};
    t.Width = UINT(w); t.Height = UINT(h); t.MipLevels = t.ArraySize = 1; t.SampleDesc.Count = MANY; t.BindFlags = D3D11_BIND_RENDER_TARGET; t.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &color)) || FAILED(dev->CreateRenderTargetView(color, nullptr, &color_t))) return false;
    t.SampleDesc.Count = 1;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &flat))) return false;
    t.Usage = D3D11_USAGE_STAGING; t.BindFlags = 0; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &read))) return false;
    t.Usage = D3D11_USAGE_DEFAULT; t.CPUAccessFlags = 0; t.SampleDesc.Count = MANY; t.BindFlags = D3D11_BIND_DEPTH_STENCIL; t.Format = DXGI_FORMAT_D32_FLOAT;
    if (FAILED(dev->CreateTexture2D(&t, nullptr, &deep)) || FAILED(dev->CreateDepthStencilView(deep, nullptr, &deep_d))) return false;
    tw = w; th = h;
    return true;
}

bool Shelf::open() {
    if (in) return true;
    in = new Inner;
    if (in->begin()) return true;
    close();
    return false;
}
void Shelf::close() { if (in) { in->finish(); delete in; in = nullptr; } }
void Shelf::put(const goods::Thing& t) {
    if (!in) return;
    drop(in->points); drop(in->faces);
    in->solid = in->clear_ = 0;
    if (t.p.empty()) return;
    clay::Box b;
    for (const auto& q : t.p) b.add(q.p);
    in->middle = (b.lo + b.hi) * 0.5f;
    in->reach = clay::length(b.hi - b.lo) * 0.5f;
    in->floor_ = b.lo.y; in->wall_ = b.lo.z;
    in->fit = t.fit; in->hung = t.hung; in->round = t.round;
    in->spots.clear();
    for (const auto& q : t.p) in->spots.push_back(q.p - in->middle);
    std::vector<uint32_t> tri = t.tri;
    tri.insert(tri.end(), t.clear.begin(), t.clear.end());
    D3D11_BUFFER_DESC d{};
    D3D11_SUBRESOURCE_DATA s{};
    d.ByteWidth = UINT(t.p.size() * sizeof(goods::Point)); d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_VERTEX_BUFFER; s.pSysMem = t.p.data();
    if (FAILED(in->dev->CreateBuffer(&d, &s, &in->points))) return;
    d.ByteWidth = UINT(tri.size() * 4); d.BindFlags = D3D11_BIND_INDEX_BUFFER; s.pSysMem = tri.data();
    if (FAILED(in->dev->CreateBuffer(&d, &s, &in->faces))) return;
    in->solid = UINT(t.tri.size()); in->clear_ = UINT(t.clear.size());
}
void Shelf::print(const uint32_t* px, int w, int h, const uint8_t* mask) {
    if (!in || w < 1 || h < 1) return;
    drop(in->art_r); drop(in->leaf_r); drop(in->art); drop(in->leaf);
    in->art_w = w; in->art_h = h; in->stamped = mask != nullptr;
    std::vector<uint32_t> own(size_t(w) * size_t(h));
    for (size_t i = 0; i < own.size(); ++i) { const uint32_t p = px[i], a = p >> 24; own[i] = a == 255 ? p : a << 24 | (((p >> 16 & 255) * a + 127) / 255) << 16 | (((p >> 8 & 255) * a + 127) / 255) << 8 | ((p & 255) * a + 127) / 255; }
    D3D11_TEXTURE2D_DESC t{};
    t.Width = UINT(w); t.Height = UINT(h); t.MipLevels = 0; t.ArraySize = 1; t.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; t.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    if (SUCCEEDED(in->dev->CreateTexture2D(&t, nullptr, &in->art)) && SUCCEEDED(in->dev->CreateShaderResourceView(in->art, nullptr, &in->art_r))) { in->c->UpdateSubresource(in->art, 0, nullptr, own.data(), UINT(w) * 4, 0); in->c->GenerateMips(in->art_r); }
    if (!mask) return;
    t.Format = DXGI_FORMAT_R8_UNORM;
    if (SUCCEEDED(in->dev->CreateTexture2D(&t, nullptr, &in->leaf)) && SUCCEEDED(in->dev->CreateShaderResourceView(in->leaf, nullptr, &in->leaf_r))) { in->c->UpdateSubresource(in->leaf, 0, nullptr, mask, UINT(w), 0); in->c->GenerateMips(in->leaf_r); }
}

constexpr float LENS = 0.33f;
View Shelf::framed(const View& v, float yaw, float pitch, int w, int h) const {
    View o = v;
    if (!in || in->spots.empty()) return o;
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), away = in->reach / LENS * 1.12f, shape = float(w) / float(h), hx = shape >= 1 ? LENS * shape : LENS, hy = shape >= 1 ? LENS : LENS / shape;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (const V& s : in->spots) {
        const float x = cy * s.x + sy * s.z, z = cy * s.z - sy * s.x, y = cp * s.y - sp * z, d = away - (cp * z + sp * s.y);
        x0 = std::min(x0, x / d / hx); x1 = std::max(x1, x / d / hx); y0 = std::min(y0, y / d / hy); y1 = std::max(y1, y / d / hy);
    }
    const float grow = std::min(1.68f / std::max(0.01f, x1 - x0), 1.44f / std::max(0.01f, y1 - y0));
    o.zoom = v.zoom * grow; o.x = v.x - (x0 + x1) / 2 * o.zoom; o.y = v.y - (y0 + y1) / 2 * o.zoom;
    return o;
}

bool Shelf::draw(const View& v, int w, int h, std::vector<uint32_t>* px) {
    if (!in || w < 1 || h < 1 || !in->targets(w, h) || !in->points || !in->faces) return false;
    ID3D11DeviceContext* const c = in->c;
    Consts k;
    memset(&k, 0, sizeof k);
    const float R = in->reach, cy = cosf(v.yaw), sy = sinf(v.yaw), cp = cosf(v.pitch), sp = sinf(v.pitch);
    const bool hung = in->hung;
    const float floor_ = in->floor_ - in->middle.y, wall = in->wall_ - in->middle.z;
    if (hung) { const float I[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) cell(k.thing, i, j, I[i * 3 + j]); }
    else { cell(k.thing, 0, 0, cy); cell(k.thing, 0, 2, sy); cell(k.thing, 1, 1, 1); cell(k.thing, 2, 0, -sy); cell(k.thing, 2, 2, cy); }
    const V m = in->middle;
    const V moved = hung ? m : V{cy * m.x + sy * m.z, m.y, -sy * m.x + cy * m.z};
    cell(k.thing, 0, 3, -moved.x); cell(k.thing, 1, 3, -moved.y); cell(k.thing, 2, 3, -moved.z); cell(k.thing, 3, 3, 1);
    const float away = R / LENS * 1.12f, turn = hung ? -v.yaw : 0;
    const V eye = V{sinf(turn) * cp, sp, cosf(turn) * cp} * away, ahead = clay::unit(eye * -1), right = clay::unit(clay::cross(ahead, fabsf(ahead.y) > 0.999f ? V{0, 0, -1} : V{0, 1, 0})), up = clay::cross(right, ahead);
    const float half = LENS / std::max(0.1f, v.zoom), shape = float(w) / float(h), hx = shape >= 1 ? half * shape : half, hy = shape >= 1 ? half : half / shape, near_ = away - R * 2.5f > R * 0.2f ? away - R * 2.5f : R * 0.2f, far_ = away + R * 6;
    const V rows[3] = {right, up, ahead * -1};
    float view_[3][4];
    for (int i = 0; i < 3; ++i) { view_[i][0] = rows[i].x; view_[i][1] = rows[i].y; view_[i][2] = rows[i].z; view_[i][3] = -clay::dot(rows[i], eye); }
    for (int j = 0; j < 4; ++j) {
        cell(k.eye, 0, j, view_[0][j] / hx - v.x * view_[2][j]);
        cell(k.eye, 1, j, view_[1][j] / hy - v.y * view_[2][j]);
        cell(k.eye, 2, j, -view_[2][j] * far_ / (far_ - near_) - (j == 3 ? far_ * near_ / (far_ - near_) : 0));
        cell(k.eye, 3, j, -view_[2][j]);
    }
    const V sun = clay::unit({-0.55f * cosf(v.lamp) + 0.6f * sinf(v.lamp), 0.72f, 0.6f * cosf(v.lamp) + 0.55f * sinf(v.lamp)});
    const V lx = clay::unit(clay::cross({0, 1, 0}, sun)), ly = clay::cross(sun, lx);
    const V lamp[3] = {lx, ly, sun * -1};
    const float wide = R * 1.9f;
    for (int i = 0; i < 2; ++i) { cell(k.lamp, i, 0, lamp[i].x / wide); cell(k.lamp, i, 1, lamp[i].y / wide); cell(k.lamp, i, 2, lamp[i].z / wide); }
    cell(k.lamp, 2, 0, lamp[2].x / (6 * R)); cell(k.lamp, 2, 1, lamp[2].y / (6 * R)); cell(k.lamp, 2, 2, lamp[2].z / (6 * R)); cell(k.lamp, 2, 3, 0.5f); cell(k.lamp, 3, 3, 1);
    if (hung) { cell(k.below, 0, 0, 1 / wide); cell(k.below, 1, 1, 1 / wide); cell(k.below, 2, 2, 1 / (4 * R)); cell(k.below, 2, 3, -wall / (4 * R)); }
    else { cell(k.below, 0, 0, 1 / wide); cell(k.below, 1, 2, 1 / wide); cell(k.below, 2, 1, 1 / (4 * R)); cell(k.below, 2, 3, -floor_ / (4 * R)); }
    cell(k.below, 3, 3, 1);
    k.from[0] = eye.x; k.from[1] = eye.y; k.from[2] = eye.z;
    k.sun[0] = sun.x; k.sun[1] = sun.y; k.sun[2] = sun.z; k.sun[3] = v.lamp;
    for (int i = 0; i < 3; ++i) { k.body[i] = float(v.body >> (16 - 8 * i) & 255) / 255; k.back[i] = float(v.back >> (16 - 8 * i) & 255) / 255; }
    const float a = float(in->art_w) / float(in->art_h), b = in->fit.w / std::max(1e-3f, in->fit.h);
    const bool wider = a > b;
    if (in->fit.whole) { k.fit[0] = wider ? 1 : b / a; k.fit[1] = wider ? a / b : 1; } else { k.fit[0] = wider ? b / a : 1; k.fit[1] = wider ? 1 : a / b; }
    const float big = std::max(0.05f, v.art_zoom);
    k.fit[2] = -v.art_x * k.fit[0] / big; k.fit[3] = -v.art_y * k.fit[1] / big; k.fit[0] /= big; k.fit[1] /= big;
    k.how[0] = float(v.finish); k.how[1] = v.line || (in->stamped && in->leaf_r) ? float(v.foil + 1) : 0; k.how[2] = std::max(in->fit.w, in->fit.h); k.how[3] = v.clear;
    k.plane[0] = v.floor; k.plane[1] = hung ? wall : floor_; k.plane[2] = hung; k.plane[3] = R;
    k.art[0] = float(in->art_w); k.art[1] = float(in->art_h); k.art[2] = in->fit.w; k.art[3] = in->fit.h;
    k.rim[0] = v.line; k.rim[1] = in->round;
    c->UpdateSubresource(in->consts, 0, nullptr, &k, 0, 0);
    Rays y{};
    const V ax = right * hx, uy = up * hy, dir = ahead - ax * v.x - uy * v.y;
    const V three[3] = {ax, uy, dir};
    float* const to[3] = {y.across, y.upward, y.ahead};
    for (int i = 0; i < 3; ++i) { to[i][0] = three[i].x; to[i][1] = three[i].y; to[i][2] = three[i].z; }
    c->UpdateSubresource(in->rays, 0, nullptr, &y, 0, 0);

    ID3D11ShaderResourceView* off[4] = {};
    ID3D11Buffer* both_[2] = {in->consts, in->rays};
    c->PSSetShaderResources(0, 4, off);
    c->VSSetConstantBuffers(0, 2, both_);
    c->PSSetConstantBuffers(0, 2, both_);
    const UINT stride = sizeof(goods::Point), zero = 0;
    c->IASetVertexBuffers(0, 1, &in->points, &stride, &zero);
    c->IASetIndexBuffer(in->faces, DXGI_FORMAT_R32_UINT, 0);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->IASetInputLayout(in->layout);
    c->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    c->OMSetDepthStencilState(in->test, 0);
    c->RSSetState(in->both);
    c->PSSetShader(nullptr, nullptr, 0);
    for (int i = 0; i < 2; ++i) {
        const float s = float(i ? SHADOW / 4 : SHADOW);
        const D3D11_VIEWPORT port{0, 0, s, s, 0, 1};
        c->RSSetViewports(1, &port);
        c->OMSetRenderTargets(0, nullptr, in->map_d[i]);
        c->ClearDepthStencilView(in->map_d[i], D3D11_CLEAR_DEPTH, 1, 0);
        c->VSSetShader(i ? in->vs_below : in->vs_lamp, nullptr, 0);
        c->DrawIndexed(in->solid, 0, 0);
    }
    const D3D11_VIEWPORT port{0, 0, float(w), float(h), 0, 1};
    c->RSSetViewports(1, &port);
    c->OMSetRenderTargets(1, &in->color_t, in->deep_d);
    const float none_[4] = {};
    c->ClearRenderTargetView(in->color_t, none_);
    c->ClearDepthStencilView(in->deep_d, D3D11_CLEAR_DEPTH, 1, 0);
    ID3D11ShaderResourceView* maps[4] = {in->art_r, in->leaf_r, in->map_r[0], in->map_r[1]};
    ID3D11SamplerState* how[3] = {in->fine, in->cmp, in->near_};
    c->PSSetShaderResources(0, 4, maps);
    c->PSSetSamplers(0, 3, how);
    c->OMSetDepthStencilState(in->none, 0);
    c->IASetInputLayout(nullptr);
    c->VSSetShader(in->vs_all, nullptr, 0);
    c->PSSetShader(in->ps_back, nullptr, 0);
    c->Draw(3, 0);
    c->IASetInputLayout(in->layout);
    c->VSSetShader(in->vs, nullptr, 0);
    c->PSSetShader(in->ps, nullptr, 0);
    c->OMSetBlendState(in->over, nullptr, 0xffffffff);
    c->OMSetDepthStencilState(in->test, 0);
    c->DrawIndexed(in->solid, 0, 0);
    if (in->clear_) {
        c->OMSetDepthStencilState(in->peek, 0);
        c->RSSetState(in->behind); c->DrawIndexed(in->clear_, in->solid, 0);
        c->RSSetState(in->front); c->DrawIndexed(in->clear_, in->solid, 0);
    }
    c->OMSetRenderTargets(0, nullptr, nullptr);
    c->PSSetShaderResources(0, 4, off);
    c->ResolveSubresource(in->flat, 0, in->color, 0, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
    c->CopyResource(in->read, in->flat);
    D3D11_MAPPED_SUBRESOURCE r;
    if (FAILED(c->Map(in->read, 0, D3D11_MAP_READ, 0, &r))) return false;
    px->resize(size_t(w) * size_t(h));
    for (int i = 0; i < h; ++i) memcpy(&(*px)[size_t(i) * size_t(w)], static_cast<const char*>(r.pData) + size_t(i) * r.RowPitch, size_t(w) * 4);
    c->Unmap(in->read, 0);
    if (v.clear) {
        static float light[256];
        if (!light[255]) for (int i = 0; i < 256; ++i) light[i] = powf(float(i) / 255, 2.2f);
        for (uint32_t& p : *px) { const uint32_t e = p >> 24; if (!e || e == 255) continue; uint32_t o = e << 24; for (int s = 0; s < 24; s += 8) o |= uint32_t(std::min(1.0f, powf(light[p >> s & 255] * 255 / float(e), 1 / 2.2f)) * 255 + 0.5f) << s; p = o; }
    } else for (uint32_t& p : *px) p |= 0xff000000;
    return true;
}
}  // namespace shelf
