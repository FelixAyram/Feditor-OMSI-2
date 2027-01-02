// OMSI water tiles (TFileWater: one quad per tile, 4 corner heights) and OMSI weather particles
// (rain = raindrop-style streaks, snow = flakes). Water uses OMSI's own water.tga (base colour),
// water_bump.bmp (normal waves) and water_envmap.bmp (reflection), with fresnel, sky reflection,
// sun glint, body tint and distance fog from the weather preset.

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/o3d/sky_weather.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "omsi/logger.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace omsi::gfx::dx12 {
namespace {

const char* const kWaterBody = R"(
struct WaVS { float3 pos : POSITION; float2 uv : TEXCOORD0; };
struct WaPS { float4 pos : SV_POSITION; float3 wpos : TEXCOORD0; float2 uv : TEXCOORD1; };
Texture2D gPrevScene : register(t11); // the last drawn scene, half size (wet_mirror.cpp; gExtra.w = 1: there is one)
cbuffer ShadowCBWa : register(b3) {
    float4 gWaPad[4090];
    float4x4 gMirVP; // the view-projection it was drawn with (byte 65440)
};
#if SHAFT_MS
Texture2DMS<float> gSceneDepth : register(t12);
#else
Texture2D<float> gSceneDepth : register(t12);
#endif
WaPS vs_water(WaVS v) {
    WaPS o;
    o.wpos = v.pos;
    o.uv = v.uv;
    o.pos = mul(float4(v.pos, 1.0), gViewProj);
    return o;
}
// scene depth at a viewport pixel (reverse-Z, 0 = nothing there)
float waDepth(float2 px) {
    const int2 p = (int2)clamp(px, float2(0.0, 0.0), gStar.zw - 1.0);
#if SHAFT_MS
    return gSceneDepth.Load(p, 0);
#else
    return gSceneDepth.Load(int3(p, 0));
#endif
}
float4 waCloud(int ti, float2 uv) {
    if (ti == 4) return gTex[4].SampleLevel(gSamp, uv, 1);
    if (ti == 5) return gTex[5].SampleLevel(gSamp, uv, 1);
    if (ti == 6) return gTex[6].SampleLevel(gSamp, uv, 1);
    return gTex[3].SampleLevel(gSamp, uv, 1);
}
// The very sky the dome shows (OMSI's himmel pictures, haze, clouds), seen along r.
float3 waSky(float3 r, float3 from) {
    const float e = asin(clamp(r.z, 0.0, 1.0));
    const float2 uv = float2(atan2(r.y, r.x) / 6.2831853 + 0.5, 1.0 - (0.0167 + 0.9596 * (e / 1.5707963)));
    float3 col = gTex[0].SampleLevel(gSamp, uv, 2).rgb * gDayW.x + gTex[1].SampleLevel(gSamp, uv, 2).rgb * gDayW.y +
                 gTex[2].SampleLevel(gSamp, uv, 2).rgb * gDayW.z;
    float hz = gStarCfg.w * (1.0 - saturate(r.z * 4.0));
    if (gFog.w > 0.0) {
        const float low = 1.0 - saturate(r.z * 9.0);
        hz = max(hz, low * low * 0.96);
    }
    col = lerp(col, gFog.rgb, hz);
    const float cover = gCloud0.x, h = gCloud0.y - from.z;
    if (cover > 0.001 && r.z > 0.02 && h > 0.0) {
        const float t = h / r.z;
        const float2 cuv = (from.xy + r.xy * t + gCloudWind.xy * gCloudWind.z * gCam.w) / gCloud0.z;
        const float4 cs = waCloud((int)gCloud0.w, cuv);
        const float dens = (gExtra.x > 0.5) ? cs.a : cs.r;
        const float a = saturate((dens - (1.0 - cover)) * 3.0) * saturate(1.0 - t / 25000.0) * saturate(r.z * 6.0);
        const float lit = saturate((gDayW.w + 6.0) / 16.0);
        col = lerp(col, lerp(float3(0.30, 0.32, 0.36), gSunColor.rgb, lit) * gCloudWind.w, a);
    }
    return col;
}
float2 waGrad(float2 uv, float2 dx, float2 dy) {
    const float e = 1.0 / 256.0;
    return float2(gTex[8].SampleGrad(gSamp, uv + float2(e, 0), dx, dy).r - gTex[8].SampleGrad(gSamp, uv - float2(e, 0), dx, dy).r,
                  gTex[8].SampleGrad(gSamp, uv + float2(0, e), dx, dy).r - gTex[8].SampleGrad(gSamp, uv - float2(0, e), dx, dy).r);
}
// Waves of our own over the bump map's: many maps' water has a flat one, and the sun lay on it as a white disc.
float waH(float2 p) {
    p = frac(p * float2(0.1031, 0.1130));
    p += dot(p, p.yx + 33.33);
    return frac((p.x + p.y) * p.x * 7.13);
}
float waN(float2 p) {
    const float2 c = floor(p), f = frac(p), u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(waH(c), waH(c + float2(1, 0)), u.x), lerp(waH(c + float2(0, 1)), waH(c + float2(1, 1)), u.x), u.y);
}
float2 waSlope(float2 p, float len, float foot) { // foot: metres a pixel covers
    const float keep = saturate(1.25 - foot * 1.5 / len);
    if (keep <= 0.0) return float2(0.0, 0.0);
    const float2 q = p / len + 517.0;
    const float e = 0.2;
    return float2(waN(q + float2(e, 0)) - waN(q - float2(e, 0)), waN(q + float2(0, e)) - waN(q - float2(0, e))) / (2.0 * e) * keep;
}
float4 ps_water(WaPS i) : SV_TARGET {
    const float t = gCam.w;
    const float2 wd = gCloudWind.xy;                 // direction the wind pushes the waves
    const float2 wp = float2(-wd.y, wd.x);
    const float spd = 0.6 + gCloudWind.z * 0.15;
    const float2 p = i.wpos.xy;
    const float2 px = ddx(p), py = ddy(p);
    const float3 toEye = gCam.xyz - i.wpos;
    const float dist = length(toEye);
    const float3 v = toEye / max(dist, 1e-3);
    // Four sizes of OMSI's water_bump, each its own way and pace: swell, waves, chop, ripples. The derivatives go
    // with them, so far away the small ones fade into the mips instead of glittering.
    float2 g = waGrad(p / 37.0 + wd * t * 0.014 * spd, px / 37.0, py / 37.0);
    g += waGrad(p / 15.0 + (wd * 0.8 + wp * 0.45) * t * 0.026 * spd + 0.37, px / 15.0, py / 15.0) * 0.8;
    g += waGrad(p / 6.1 + (wd * 0.6 - wp * 0.7) * t * 0.050 * spd + 0.71, px / 6.1, py / 6.1) * 0.55;
    g += waGrad(p / 2.3 + (wd + wp * 0.3) * t * 0.110 * spd + 0.13, px / 2.3, py / 2.3) * 0.32;
    const float S = 15.0 * (0.55 + 0.45 * saturate(gCloudWind.z * 0.2));
    const float foot = max(length(px), length(py));
    const float2 q = float2(dot(p, wd) * 1.5, dot(p, wp)); // (crests lie across the wind)
    float2 w = waSlope(q + float2(-t * 1.6, 0.0), 8.5, foot) * 0.045;
    w += waSlope(q + float2(-t * 1.1, t * 0.35), 3.4, foot) * 0.055;
    w += waSlope(q + float2(-t * 0.8, -t * 0.30), 1.45, foot) * 0.050;
    w += waSlope(q + float2(-t * 0.6, t * 0.15), 0.62, foot) * 0.040;
    const float2 w2 = (wd * w.x * 1.5 + wp * w.y) * (0.6 + 0.4 * saturate(gCloudWind.z * 0.2));
    const float3 n = normalize(float3(-g * S - w2, 1.0));

    // ---- how deep: the ground seen through this pixel ----
    const float4 c0 = mul(float4(i.wpos, 1.0), gViewProj);
    const float3 q1 = gCam.xyz - v * (dist + 10.0);
    const float4 c1 = mul(float4(q1, 1.0), gViewProj);
    // z / w = a + b / w (the projection's own two numbers, read off two points of the ray)
    const float zb = (c0.z / c0.w - c1.z / c1.w) / (1.0 / c0.w - 1.0 / c1.w);
    const float za = c0.z / c0.w - zb / c0.w;
    const float sz = waDepth(i.pos.xy);
    const float sw = sz > 0.0 ? zb / max(sz - za, 1e-9) : 1e6;
    const float thick = max(0.0, (sw - c0.w) / c0.w * dist); // metres of water along the line of sight
    const float deep = thick * abs(v.z);                       // straight down

    const float daylight = saturate(gSunDir.z * 1.2 + 0.15) * (1.0 - 0.7 * gDayW.z);
    const float ndv = saturate(dot(n, v));
    const float f1 = 1.0 - ndv;
    const float fres = 0.02 + 0.98 * f1 * f1 * f1 * f1 * f1;

    // ---- the mirror: sky, clouds, and what stands on the banks (last frame's picture, marched in depth) ----
    float3 r = reflect(-v, n);
    r.z = abs(r.z) + 0.01;
    r = normalize(r);
    float3 mirror = waSky(r, i.wpos);
    if (gExtra.w > 0.5) {
        const float3 ns = normalize(float3(n.xy * 0.35, 1.0)); // calmer than the sparkle, so shapes stay readable
        float3 rs = reflect(-v, ns);
        rs.z = max(rs.z, 0.015);
        rs = normalize(rs);
        const float jit = frac(52.9829189 * frac(dot(i.pos.xy, float2(0.06711056, 0.00583715))));
        float lo = 0.0, hi = 0.0;
        float2 huv = float2(0.0, 0.0);
        bool hit = false;
        float s = 0.6 + 0.5 * jit;
        [loop] for (int k = 0; k < 22; ++k) {
            const float4 c = mul(float4(i.wpos + rs * s, 1.0), gViewProj);
            if (c.w < 0.1) break;
            const float2 uv = float2(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
            if (any(uv < 0.0) || any(uv > 1.0)) break;
            const float dz = waDepth(uv * gStar.zw);
            const float dw = dz > 0.0 ? zb / max(dz - za, 1e-9) : 1e6;
            if (c.w > dw && c.w - dw < 2.0 + s * 0.35) {
                hit = true;
                hi = s;
                break;
            }
            lo = s;
            s = s * 1.26 + 0.25;
        }
        if (hit) {
            [loop] for (int b = 0; b < 5; ++b) {
                const float m = 0.5 * (lo + hi);
                const float4 c = mul(float4(i.wpos + rs * m, 1.0), gViewProj);
                const float2 uv = float2(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
                const float dz = waDepth(uv * gStar.zw);
                const float dw = dz > 0.0 ? zb / max(dz - za, 1e-9) : 1e6;
                if (c.w > dw) hi = m;
                else lo = m;
                huv = uv;
            }
            // (what was met, looked up in that picture with the camera it was taken with)
            const float4 mc = mul(float4(i.wpos + rs * hi, 1.0), gMirVP);
            const float2 muv = float2(mc.x / mc.w * 0.5 + 0.5, 0.5 - mc.y / mc.w * 0.5);
            const float2 em = min(min(huv, 1.0 - huv), min(muv, 1.0 - muv));
            const float edge = mc.w > 0.1 ? saturate(min(em.x, em.y) * 9.0) : 0.0;
            const float3 rc = gPrevScene.SampleLevel(gSamp, saturate(muv), 0).rgb;
            mirror = lerp(mirror, rc, edge * 0.92);
        }
    }
    // the sun on it: a sharp sparkle in a wide glitter path
    const float rs2 = saturate(dot(r, gSunDir.xyz));
    mirror += gSunColor.rgb * gSunDir.w * (pow(rs2, lerp(420.0, 110.0, saturate(foot * 0.7))) * lerp(4.0, 1.2, saturate(foot * 0.7)) + pow(rs2, 42.0) * 0.16);

    // ---- the water itself: green-blue, darker the deeper; the wave backs let the light through ----
    // (an OMSI without water.tga / water_bump.bmp has the white 1x1 there: milky water, foam without gaps)
    uint tw, th, bw, bh;
    gTex[7].GetDimensions(tw, th);
    gTex[8].GetDimensions(bw, bh);
    const float3 tint = tw > 1 ? gTex[7].SampleLevel(gSamp, p / 24.0 + wd * t * 0.005, 3).rgb : float3(0.16, 0.24, 0.24);
    const float3 shallow = lerp(float3(0.10, 0.30, 0.28), tint * 1.3, 0.35);
    const float3 abyss = lerp(float3(0.012, 0.070, 0.095), tint * 0.5, 0.20);
    float3 body = lerp(shallow, abyss, 1.0 - exp(-deep * 0.55)) * (0.18 + 0.82 * daylight);
    body += float3(0.05, 0.16, 0.13) * saturate(-dot(n.xy, v.xy) * 2.2 + 0.05) * daylight;

    // ---- shore: clear at the edge, a thin line of foam that comes and goes ----
    const float murk = 1.0 - exp(-deep * 1.5 - thick * 0.10);
    float fn = gTex[8].SampleGrad(gSamp, p / 3.1 + wd * t * 0.03, px / 3.1, py / 3.1).r * 0.6 +
                     gTex[8].SampleGrad(gSamp, p / 1.1 - wd * t * 0.05, px / 1.1, py / 1.1).r * 0.4;
    if (bw <= 1) fn = waN(p / 0.45 + wd * t * 0.2) * 0.6 + waN(p / 0.17 - wd * t * 0.3) * 0.4;
    const float lap = 0.16 + 0.07 * sin(t * 0.9 + p.x * 0.35 + p.y * 0.27);
    const float foam = saturate((1.0 - deep / lap) * 1.6) * smoothstep(0.38, 0.62, fn) * saturate(1.0 - dist / 260.0) * 0.75;

    const float cover = 1.0 - (1.0 - saturate(fres)) * (1.0 - murk);
    float3 col = (mirror * fres + body * (1.0 - fres) * murk) / max(cover, 1e-3);
    float alpha = cover;
    const float3 foamCol = float3(0.90, 0.93, 0.94) * (0.15 + 0.85 * daylight);
    col = lerp(col, foamCol, foam);
    alpha = max(alpha, foam);
    // the very edge melts into the bank
    alpha *= saturate(thick * 12.0);
    // Distance fog from the weather preset.
    const float fogA = saturate(1.0 - exp(-gFog.w * dist));
    col = lerp(col, gFog.rgb, fogA);
    // ... and the scene's own, as all else has it (its constants: gCamForward.w, the haze's colour)
    const float fogR = floor(gWaPad[15].w * 0.1), fogS = gWaPad[15].w - fogR * 10.0;
    float fogB = saturate(1.0 - exp(-1.1e-6 * fogS * dist * dist));
    if (fogR > 1.0) {
        const float fe = saturate((dist / fogR - 0.5) * 2.0), vz = abs(toEye.z) / max(dist, 0.01);
        fogB = max(fogB, fe * fe * (3.0 - 2.0 * fe) * (1.0 - smoothstep(0.12, 0.42, vz)) * 0.97);
    }
    col = lerp(col, float3(gWaPad[12].w, gWaPad[14].xy), fogB);
    alpha = max(alpha, fogB);
    return float4(col, saturate(alpha));
}
)";

const char* const kPrecipBody = R"(
// The rainfall after openOMSI's rain.wgsl / snow.wgsl (AGPL-3.0): every drop has its own size (Marshall and Palmer's,
// by the light it catches) and falls at that size's own speed (Atlas, Srivastava and Sekhon), carried by the wind. It is
// seen as the way it goes AGAINST THE EYE in a seventieth of a second: short and upright standing, long and slanting at
// a moving bus's windscreen - and as faint as it is thinner than a pixel. Three layers, dense close by.
// gCorona[4] = wind xyz, median drop (m); [5] = the eye's velocity, that time (s); [6] = picture size, drops in the first
// two layers; [7].x = all of them
struct PrPS { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; nointerpolation float3 shape : TEXCOORD1; nointerpolation float4 col : COLOR0; };
float4 PrHash(uint n) {
    uint4 x = uint4(n, n * 747796405u + 2891336453u, n ^ 0x9e3779b9u, n * 1664525u + 1013904223u);
    x = x * 1664525u + 1013904223u;
    x.x += x.y * x.w; x.y += x.z * x.x; x.z += x.x * x.y; x.w += x.y * x.z;
    x ^= x >> 16;
    x.x += x.y * x.w; x.y += x.z * x.x; x.z += x.x * x.y; x.w += x.y * x.z;
    return float4(x & 0xffffffu) / 16777216.0;
}
PrPS vs_precip(uint vid : SV_VertexID, uint k : SV_InstanceID) {
    PrPS o;
    o.pos = float4(0.0, 0.0, 2.0, 1.0); // off-screen unless it is seen
    o.uv = float2(0.0, 0.0);
    o.shape = float3(0.0, 0.0, 0.0);
    o.col = float4(0.0, 0.0, 0.0, 0.0);
    const int type = (int)gExtra.z;
    if (type <= 0 || (float)k >= gCorona[7].x) return o;
    const float2 c = float2((vid == 0 || vid == 2 || vid == 3) ? -1.0 : 1.0, (vid == 2 || vid == 3 || vid == 5) ? 1.0 : 0.0);
    const bool snow = type == 2;
    // the column: round the eye, or (editor orbit view: gCorona[3].w = its radius) round the point looked at
    const bool far_view = gCorona[3].w > 0.5;
    const float3 centre = far_view ? gCorona[3].xyz : gCam.xyz;
    const int layer = (float)k < gCorona[6].z ? 0 : (float)k < gCorona[6].z + gCorona[6].w ? 1 : 2;
    float3 lh = layer == 0 ? float3(5.0, -2.5, 6.0) : layer == 1 ? float3(14.0, -3.0, 12.0) : float3(32.0, -3.0, 22.0);
    if (far_view) lh = float3(gCorona[3].w, -2.0, 24.0);
    const float3 size = float3(2.0 * lh.x, 2.0 * lh.x, lh.z - lh.y);
    const float4 h1 = PrHash(k * 2u + 3u), h2 = PrHash(k * 2u + 6007u);
    float d, fall;
    if (snow) {
        d = lerp(0.004, 0.012, h2.x * h2.x); // (flakes: clusters of crystals, 0.8 - 1.6 m/s)
        fall = 0.8 + 0.8 * h2.y;
    } else {
        const float lambda = 3.67 / max(gCorona[4].w, 1e-4);
        d = clamp(-log(max(h2.x * h2.y * h2.z, 1e-12)) / lambda, 0.0003, 0.006);
        fall = max(9.65 - 10.3 * exp(-600.0 * d), 0.5);
    }
    const float t = gCam.w;
    const float3 vel = float3(gCorona[4].xy, -fall);
    const float3 lo = centre + float3(-lh.x, -lh.x, lh.y);
    const float3 w0 = (h1.xyz * size + vel * t - lo) / size;
    float3 p = lo + (w0 - floor(w0)) * size;
    const float3 rel = p - lo;
    if (snow) p += float3(sin(t * 1.3 + h2.z * 40.0), cos(t * 1.1 + h2.w * 40.0), 0.0) * 0.12;
    // the player's bus is a roof: nothing falls inside it or under it (gCorona[0..2])
    if (gCorona[0].w > 0.5) {
        const float3 dd = p - gCorona[0].xyz;
        const float2 fw = gCorona[2].xy;
        if (abs(dot(dd.xy, float2(fw.y, -fw.x))) < gCorona[1].x + 0.05 && abs(dot(dd.xy, fw)) < gCorona[1].y + 0.05 && dd.z < gCorona[1].z + 0.1) return o;
    }
    const float3 e3 = min(rel, size - rel) / (lh.x * 0.3);
    const float reach = 1.0 - smoothstep(0.25 * lh.x, lh.x, length((p - gCam.xyz).xy));
    const float fade = (layer < 2 && !far_view) ? saturate(min(min(e3.x, e3.y), e3.z)) * reach : 1.0;
    const float nearK = smoothstep(0.6, 1.6, length(p - gCam.xyz));
    const float4 ch = mul(float4(p, 1.0), gViewProj);
    if (fade * nearK < 0.01 || ch.w < 0.1 || abs(ch.x) > 1.5 * ch.w || abs(ch.y) > 1.5 * ch.w) return o;
    const float3 way = (vel - gCorona[5].xyz) * gCorona[5].w;
    const float4 ct = mul(float4(p - way, 1.0), gViewProj);
    if (ct.w < 0.1) return o;
    const float2 half_px = 0.5 * gCorona[6].xy;
    const float2 al = ch.xy / ch.w * half_px - ct.xy / ct.w * half_px;
    const float len = length(al);
    const float2 dir = len > 1e-3 ? al / len : float2(0.0, 1.0);
    const float2 across = float2(-dir.y, dir.x);
    // as wide as the drop (out of focus close by: as wide as the pupil), a pixel at least - and as much fainter as it is
    // narrower than that; a long streak is a faint one too, the drop lies on each of its pixels for a moment only
    const float2 rowy = float2(gViewProj[0][1], gViewProj[1][1]);
    const float px_per_m = length(float3(rowy, gViewProj[2][1])) * half_px.y / ch.w;
    const float blur = sqrt(d * d + 0.0025 * 0.0025);
    const float w = blur * px_per_m;
    const float spread = clamp(6.0 * max(w, 1.0) / max(len, 1.0), 0.2, 1.0);
    const float cover = snow ? min(w * w, 1.0) * fade * nearK * 0.95 * clamp(3.0 * max(w, 1.0) / max(len, 1.0), 0.25, 1.0)
                             : min(w, 1.0) * (d / blur) * spread * fade * nearK * 0.85 * clamp(sqrt(d / 0.002), 0.5, 1.4);
    const float hw = max(0.5 * w, 0.4), pad = hw + 1.0;
    const float4 clip = lerp(ct, ch, c.y);
    const float2 off = across * c.x * pad + dir * (c.y * 2.0 - 1.0) * pad;
    o.pos = float4(clip.xy + off / half_px * clip.w, clip.zw);
    o.uv = float2(c.x * pad, c.y * (len + 2.0 * pad) - pad);
    o.shape = float3(hw, len, cover);
    // (a drop is a small lens of the sky over it: a little brighter than the street behind it, never a white line)
    const float3 sky = gHorizon.rgb;
    o.col = float4(snow ? saturate(lerp(dot(sky, float3(0.3, 0.59, 0.11)).xxx, sky, 0.5) * 1.2) : saturate(sky * 1.04 + 0.02), 1.0);
    return o;
}
float4 ps_precip(PrPS i) : SV_TARGET {
    const float hw = i.shape.x, len = i.shape.y;
    const float a_across = saturate(hw + 0.5 - abs(i.uv.x));
    const float a_along = saturate(0.5 + hw + min(i.uv.y, len - i.uv.y));
    const float tail = lerp(0.55, 1.0, saturate(i.uv.y / max(len, 1.0)));
    return float4(i.col.rgb, saturate(i.shape.z * a_across * a_along * tail));
}
)";

// The glow of a lit lamp: [light_enh] / [light_enh_2] of vehicles, traffic lights and signs, and the street lamps by
// night. As a lens and an eye see it: a small core, almost white in the middle, in a halo of the lamp's colour that
// falls off with the square of the distance and has no edge; a headlight looking into the eye glares, with a thin
// streak across. They light nothing (Omsi.exe's lamps light the world with [spotlight] / [interiorlight] only).
const char* const kCoronaBody = R"(
struct CoPS {
    float4 pos : SV_POSITION;
    float2 q : TEXCOORD0;                   // in halo radii
    nointerpolation float4 col : COLOR0;    // rgb, w = strength
    nointerpolation float4 shape : COLOR1;  // x width of the quad (halo radii), y streak, z how white the core burns, w core radius
};
CoPS vs_corona(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    CoPS o;
    o.pos = float4(0.0, 0.0, 2.0, 1.0);
    o.q = float2(0.0, 0.0);
    o.col = float4(0.0, 0.0, 0.0, 0.0);
    o.shape = float4(1.0, 0.0, 0.0, 0.1);
    if (iid >= (uint)gExtra.w) return o;
    const float4 a = gCorona[iid * 3u];
    const float4 dr = gCorona[iid * 3u + 1u];
    const float4 c = gCorona[iid * 3u + 2u];
    const float3 p = a.xyz;
    float3 toCam = gCam.xyz - p;
    const float dist = max(length(toCam), 1e-3);
    toCam /= dist;
    const bool street = dr.w > 1.5 && dr.w < 2.5;
    const bool lampSignal = dr.w > 2.5;
    const bool directional = (dr.w > 0.5 && dr.w < 1.5) || dr.w > 3.5;
    const float hi = max(c.r, max(c.g, c.b));
    if (hi <= 0.002) return o;
    const float sat = 1.0 - min(c.r, min(c.g, c.b)) / hi;
    // towards its axis: dark from behind, brighter and brighter towards the middle of the beam
    float k = 1.0;
    float beam = 0.0;
    if (directional) {
        const float d = dot(dr.xyz / max(length(dr.xyz), 1e-4), toCam);
        k = lampSignal ? smoothstep(0.08, 0.45, d) : smoothstep(-0.05, 0.6, d); // (a signal's lens: nothing from beside or behind)
        const float head = saturate((0.45 - sat) * 5.0) * (lampSignal ? 0.0 : 1.0); // (white: a headlight)
        beam = head * pow(saturate(d), 20.0) * saturate(a.w * 4.0);
        k *= lerp(1.0, 0.7 + 0.5 * beam, head);
    }
    // (a street lamp under a hood shines down: from above only a faint rest of it)
    if (street && dot(dr.xyz, dr.xyz) > 1e-4) k = lerp(0.2, 1.0, smoothstep(-0.35, 0.15, dot(normalize(dr.xyz), toCam)));
    if (k <= 0.004) return o;
    // its size in the picture: never under a few pixels (then dimmer: a point far off), never over a tenth of it
    const float f = length(float3(gViewProj[0][1], gViewProj[1][1], gViewProj[2][1])); // 1 / tan(fov / 2)
    const float pxPerM = max(0.5 * gStar.w * f / dist, 1e-4);
    const float halo = street ? 3.2 : (lampSignal ? 1.35 : 2.0); // (a signal's stays on its lens, inside the visor)
    const float want = a.w * halo * (1.0 + 0.6 * beam) * pxPerM;
    const float cap = 0.10 * gStar.w;
    const float least = lampSignal ? 5.5 : 4.5;
    float px = cap * (1.0 - exp(-want / cap));
    float far = 1.0;
    if (px < least) {
        far = max(sqrt(px / least), 0.35);
        px = least;
    }
    const float haze = exp(-min(max(gFog.w, 0.0) * dist, 6.0));
    const float day = saturate(gDayW.x);
    k *= far * haze * lerp(1.0, lampSignal ? 0.85 : 0.6, day);
    const float R = px / pxPerM;
    const float wide = 1.0 + 1.4 * saturate(beam * 1.3);
    // A signal's glow lies on its lens, not across the view: the visor, the housing and whatever stands before it hide
    // the part of it they would hide of the lens.
    const bool onLens = lampSignal && directional;
    const float3 face = onLens ? dr.xyz / max(length(dr.xyz), 1e-4) : toCam;
    const float3 side = normalize(cross(float3(0.0, 0.0, 1.0), face) + float3(1e-5, 0.0, 0.0));
    const float3 up = cross(face, side);
    const float u = (vid == 2 || vid == 3 || vid == 5) ? 1.0 : -1.0;
    const float v = (vid == 0 || vid == 2 || vid == 3) ? -1.0 : 1.0;
    // a little before the lamp: the body or the housing round it does not cut the halo with a hard line
    const float ahead = lampSignal ? min(0.03 + dist * 0.0012, 0.25) : min(dist * 0.3, directional ? 0.06 + min(R, 1.0) * 0.35 : (street ? 0.3 : 0.08));
    const float3 w = p + (onLens ? face : toCam) * ahead + (side * (u * wide) + up * v) * (R * (1.0 - ahead / dist));
    o.pos = mul(float4(w, 1.0), gViewProj);
    o.q = float2(u * wide, v);
    o.col = float4(c.rgb, c.a * k);
    // (few pixels: the core takes them all, or the point would swim between them)
    o.shape = float4(wide, 0.30 * beam, lerp(0.85, 0.35, saturate(sat * 1.2)), lerp(0.42, street ? 0.09 : 0.13, saturate((px - 4.0) / 20.0)));
    return o;
}
float4 ps_corona(CoPS i) : SV_TARGET {
    const float r2 = dot(i.q, i.q);
    const float ex = i.q.x / i.shape.x;
    if (r2 >= 1.0 && i.shape.y <= 0.001) discard;
    const float rc2 = i.shape.w * i.shape.w;
    const float win = saturate(1.0 - r2);
    const float haloLight = win * win * (rc2 / (rc2 + r2)); // inverse square, to nothing at its rim
    const float core = exp(-r2 / rc2);
    // the streak: a hair across the lens, and a fainter, shorter one up
    const float winX = saturate(1.0 - ex * ex);
    const float across = winX * winX * exp(-i.q.y * i.q.y * 900.0) / (1.0 + 10.0 * i.q.x * i.q.x);
    const float upward = win * win * exp(-i.q.x * i.q.x * 1200.0) / (1.0 + 30.0 * i.q.y * i.q.y);
    const float hi = max(i.col.r, max(i.col.g, i.col.b));
    const float3 hot = lerp(i.col.rgb, float3(hi, hi, hi), i.shape.z);
    float3 l = i.col.rgb * (haloLight * 0.75) + hot * (core * 1.7) + hot * ((across + upward * 0.4) * i.shape.y);
    l = 1.0 - exp(-max(l * i.col.a, 0.0)); // (rolls off towards white, no flat clipped disc)
    // half a step of noise: no rings in the dark
    const float n = frac(52.9829189 * frac(dot(i.pos.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    l = saturate(l + n / 255.0 * saturate(max(l.r, max(l.g, l.b)) * 255.0));
    return float4(l, 1.0);
}
)";

// Volumetric light shafts: per pixel, march the view ray up to kShaftDist metres and accumulate sun
// visibility from the cascaded shadow map (same CSM the scene samples). Henyey-Greenstein forward
// scattering toward the sun, warm sun colour from the environment. Additive, full screen.
const char* const kShaftBody = R"(
cbuffer ShadowCBSw : register(b3) {
    float4x4 gLightVP[3];
    float4 gSplits;   // xyz view-space cascade ends
    float4 gShCam;
    float4 gShBias;   // x depth bias
    float4 gCamFwd;
};
Texture2DArray gShadowSw : register(t11);
#if SHAFT_MS
Texture2DMS<float> gSceneDepth : register(t12); // scene depth (reverse-Z), MSAA: sample 0 only
#else
Texture2D<float> gSceneDepth : register(t12);   // scene depth (reverse-Z, 0 = nothing drawn)
#endif
SamplerComparisonState gShCmp : register(s1);
struct ShVS { float4 pos : SV_POSITION; float2 ndc : TEXCOORD0; };
ShVS vs_shaft(uint vid : SV_VertexID) {
    ShVS o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.ndc = p * float2(2.0, -2.0) + float2(-1.0, 1.0);
    o.pos = float4(o.ndc, 0.0, 1.0);
    return o;
}
// Returns (visibility, coverage). Samples outside the shadow map footprint are NOT counted as lit: the
// old code treated them as sun, which filled every far / sideways ray with uniform glow and hid the
// canopy shadows. They are dropped from the integral instead. ndc = the point in the light's own space.
float2 shaftShadow(float3 ndc, int ci) {
    float2 uv = float2(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) return float2(0.0, 0.0);
    float vis = gShadowSw.SampleCmpLevelZero(gShCmp, float3(uv, (float)ci), ndc.z - gShBias.x);
    return float2(vis, 1.0);
}
// (no sine: four of them a step were a good part of the march)
float shaftHash(float2 c) {
    float3 q = frac(c.xyx * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}
float shaftNoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = shaftHash(i);
    float b = shaftHash(i + float2(1.0, 0.0));
    float c = shaftHash(i + float2(0.0, 1.0));
    float d = shaftHash(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
// Distance along the view ray to this pixel's nearest opaque surface (metres). Reverse-Z: the cleared value is
// 0 where nothing was drawn (sky), which means "no limit". Beams stop there, so trees and poles stay dark in
// front of the light instead of being washed out by the haze behind them.
float shaftSceneDepth(float2 ndc) {
    float2 uv = float2(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
#if SHAFT_MS
    int2 px = (int2)clamp(uv * gStar.zw, float2(0.0, 0.0), gStar.zw - 1.0); // (what is drawn: maybe a corner of the depth)
    return gSceneDepth.Load(px, 0);
#else
    int2 px = (int2)clamp(uv * gStar.zw, float2(0.0, 0.0), gStar.zw - 1.0);
    return gSceneDepth.Load(int3(px, 0));
#endif
}
float shaftSurfaceDist(float2 ndc, float3 dir, float z) {
    if (z <= 0.0) return 1e9;
    float4 wp = mul(float4(ndc.x, ndc.y, z, 1.0), gInvViewProj);
    float3 ws = wp.xyz / max(wp.w, 1e-6);
    return dot(ws - gCam.xyz, dir);
}
float4 ps_shaft(ShVS pin) : SV_TARGET {
#if SHAFT_HALF
    {
        const float2 fp = floor(pin.pos.xy) * 2.0 + 1.5;
        pin.ndc = float2(fp.x / gStar.z * 2.0 - 1.0, 1.0 - fp.y / gStar.w * 2.0);
    }
#endif
    const float sceneZ = shaftSceneDepth(pin.ndc);
#if SHAFT_HALF
    // the depth this ray stopped at goes along with it, for the way back to full size (x 64: clear of the half
    // float's denormals)
    const float4 none = float4(0.0, 0.0, 0.0, sceneZ * 64.0);
#else
    const float4 none = float4(0.0, 0.0, 0.0, 0.0);
#endif
    float strength = gExtra.w;
    if (strength <= 0.001) return none;
    float4 wp = mul(float4(pin.ndc, 0.5, 1.0), gInvViewProj);
    float3 wpos = wp.xyz / max(wp.w, 1e-6);
    float3 dir = normalize(wpos - gCam.xyz);
    // Beams fade toward the horizon instead of ending on a hard line at dir.z = 0.
    const float horizonFade = smoothstep(0.0, 0.2, abs(dir.z));
    if (horizonFade <= 0.0) return none;
    const float maxT = gShaftCfg.z;
    float tmin = 0.0;
    float tmax = maxT;
    // Near cascades only (view depth < gSplits.y): the far cascades are too coarse for beams between trunks.
    const float cosF = dot(dir, gCamFwd.xyz);
    if (cosF > 1e-3) tmax = min(tmax, gSplits.y / cosF);
    // Downward rays end at the ground under the camera. Below it the terrain is in the CSM and would read as shadow.
    if (dir.z < -1e-3) tmax = min(tmax, max(0.0, (gShaftCfg3.x + 0.2 - gCam.z) / dir.z));
    // Scene depth: stop just in front of this pixel's first opaque surface.
    tmax = min(tmax, shaftSurfaceDist(pin.ndc, dir, sceneZ) - 0.3);
    if (tmax <= tmin) return none;
    float L = tmax - tmin;
    // a short ray does not need its 32 steps closer than a metre
    const int steps = clamp((int)ceil(L), min((int)gShaftCfg.x, 8), (int)gShaftCfg.x);
    float stepLen = L / (float)steps;
    float jit = frac(52.9829189 * frac(dot(pin.pos.xy, float2(0.06711056, 0.00583715))));
    float cs = dot(dir, gSunDir.xyz);
    float g = gShaftCfg.w;
    float g2 = g * g;
    // Phase capped: the forward peak near the sun was blooming instead of reading as beams.
    float phase = min((1.0 - g2) / (4.0 * 3.14159265 * pow(1.0 + g2 - 2.0 * g * cs, 1.5)), 0.8);
    phase += gShaftCfg2.x;   // side visibility floor (Plus)
    // High sun (noon): almost off.
    const float density = 0.010 * strength * gShaftCfg.y;
    const float sunScale = 1.0 - 0.85 * smoothstep(35.0, 65.0, gDayW.w);
    const float3 gain = gSunColor.rgb * gSunDir.w * 0.5 * sunScale * horizonFade;
    // The most this ray can add (every sample lit, or the best split of lit and shadowed): under half a step of the
    // 8-bit picture nothing would change, so it is not marched.
    if (gShaftCfg2.w <= 0.5 && max(gain.r, max(gain.g, gain.b)) * (1.0 - exp(-phase * density * L * 0.45)) < 0.45 / 255.0) return none;
    // (the light's projection is parallel: a ray is a straight line in its space, no matrix per step)
    const float3 lo0 = mul(float4(gCam.xyz, 1.0), gLightVP[0]).xyz, ld0 = mul(float4(dir, 0.0), gLightVP[0]).xyz;
    const float3 lo1 = mul(float4(gCam.xyz, 1.0), gLightVP[1]).xyz, ld1 = mul(float4(dir, 0.0), gLightVP[1]).xyz;
    float vis[32];           // per-step visibility (dust-modulated), for the contrast pass
    float cov[32];           // per-step shadow-map coverage
    float visSum = 0.0;      // sum of visibility over covered samples
    float covSum = 0.0;      // number of covered samples
    [loop] for (int i = 0; i < 32; ++i) {
        if (i >= steps) break;
        float t = tmin + (float(i) + jit) * stepLen;
        float3 p = gCam.xyz + dir * t;
        float dust = 1.0;
        if (gShaftCfg2.y > 0.0) {
            // Drifting dust / haze density: the beams seem to move slightly.
            float2 drift = gCloudWind.xy * gCam.w * gShaftCfg2.z;
            dust = 1.0 - gShaftCfg2.y * shaftNoise(p.xy * 0.03 + drift);
        }
        const float viewZ = t * cosF;
        const bool near0 = viewZ < gSplits.x;
        float2 sv = viewZ < 0.0 ? float2(0.0, 0.0) : shaftShadow(near0 ? lo0 + ld0 * t : lo1 + ld1 * t, near0 ? 0 : 1);
        vis[i] = sv.x * sv.y * dust;
        cov[i] = sv.y;
        visSum += vis[i];
        covSum += sv.y;
    }
    if (gShaftCfg2.w > 1.5) {
        // OMSI_SHAFT_PROBE: one sample at mid-ray. R = cascade (0 / 0.5 / 1), G = light-space depth of the
        // sample, B = depth stored in the shadow map at its UV. Shadowed where G > B; B = 1 means nothing drawn.
        float tm = 0.5 * (tmin + tmax);
        float3 pm = gCam.xyz + dir * tm;
        float vz = dot(pm - gCam.xyz, gCamFwd.xyz);
        if (vz < 0.0 || vz > gSplits.z) return float4(0.0, 0.0, 0.25, 1.0);
        int pc = 2;
        if (vz < gSplits.x) pc = 0;
        else if (vz < gSplits.y) pc = 1;
        float4 plp = mul(float4(pm, 1.0), gLightVP[pc]);
        float3 pndc = plp.xyz / max(plp.w, 1e-5);
        float2 puv = float2(pndc.x * 0.5 + 0.5, -pndc.y * 0.5 + 0.5);
        uint tw = 0, th = 0, te = 0;
        gShadowSw.GetDimensions(tw, th, te);
        float stored = gShadowSw.Load(int4((int2)(puv * float2((float)tw, (float)th)), pc, 0)).r;
        return float4((float)pc * 0.5, saturate(pndc.z), saturate(stored), 1.0);
    }
    if (gShaftCfg2.w > 0.5) {
        // OMSI_SHAFT_DEBUG: R/Y = visibility over covered samples, B = shadow-map coverage along the ray.
        float vm = visSum / max(covSum, 1.0);
        return float4(vm, vm * 0.5, covSum / (float)steps, 1.0);
    }
    // Contrast: only the lit steps above the ray's average count, so the shadowed gaps between trunks stay dark
    // and the light reads as bands. The uniform part of the ray is kept small.
    const float avg = visSum / max(covSum, 1.0);
    float hp = 0.0;
    [loop] for (int j = 0; j < 32; ++j) {
        if (j >= steps) break;
        hp += cov[j] * max(vis[j] - avg, 0.0);
    }
    // Soft clamp 1 - exp(-x): bounded per pixel, so it cannot white out the frame.
    const float x = phase * density * stepLen * (0.2 * visSum + hp);
    const float3 scat = gain * (1.0 - exp(-x));
#if SHAFT_HALF
    return float4(scat, sceneZ * 64.0);
#else
    return float4(scat, 1.0);
#endif
}
)";

// Half-size shafts back over the scene: of the four nearest half pixels only those at this pixel's own depth
// count, so beams stop at trunks and poles as sharply as when every pixel was marched.
const char* const kShaftUpBody = R"(
Texture2D gHalf : register(t11);
#if SHAFT_MS
Texture2DMS<float> gSceneDepth : register(t12);
float upDepth(int2 p) { return gSceneDepth.Load(p, 0); }
#else
Texture2D<float> gSceneDepth : register(t12);
float upDepth(int2 p) { return gSceneDepth.Load(int3(p, 0)); }
#endif
float4 vs_up(uint vid : SV_VertexID) : SV_POSITION {
    const float2 p = float2((vid << 1) & 2, vid & 2);
    return float4(p * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 ps_up(float4 pos : SV_POSITION) : SV_TARGET {
    const int2 full = (int2)gStar.zw;
    const int2 half2 = max(full / 2, int2(1, 1));
    const float zc = max(upDepth((int2)pos.xy), 1e-7);
    // (half pixel h was marched for the full pixel 2h + 1)
    const float2 hp = (pos.xy - 1.5) * 0.5;
    const int2 b = (int2)floor(hp);
    const float2 f = hp - floor(hp);
    float3 sum = float3(0.0, 0.0, 0.0);
    float ws = 0.0;
    [unroll] for (int y = -1; y <= 2; ++y)
        [unroll] for (int x = -1; x <= 2; ++x) {
            const int2 h = clamp(b + int2(x, y), int2(0, 0), half2 - 1);
            const float4 s = gHalf.Load(int3(h, 0));
            const float z = max(s.a * (1.0 / 64.0), 1e-7);
            const float2 dd = abs(float2(x, y) - f);
            // a 4x4 tent also smooths the march's per-pixel jitter
            const float w = max(2.0 - dd.x, 0.0) * max(2.0 - dd.y, 0.0) / (1.0 + 40.0 * abs(z - zc) / max(z, zc) * 4.0) + 1e-5;
            sum += s.rgb * w;
            ws += w;
        }
    return float4(sum / ws, 1.0);
}
)";

struct WaterVertex {
    float x, y, z;
    float u, v;
};

constexpr D3D12_INPUT_ELEMENT_DESC kWaterLayout[] = {
    {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
};

void set_blend_alpha(D3D12_GRAPHICS_PIPELINE_STATE_DESC& pso) {
    auto& rt = pso.BlendState.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = D3D12_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt.DestBlendAlpha = D3D12_BLEND_ZERO;
    rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
}

} // namespace

bool sw_create_water_precip_pipelines(HelloO3dRenderer::Impl& d) {
    if (!d.sw.root) return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC wp{};
    sw_default_pso_desc(d, wp);
    wp.InputLayout = {kWaterLayout, 2};
    set_blend_alpha(wp);
    const std::string water_src = std::string(d.msaa_samples > 1 ? "#define SHAFT_MS 1\n" : "") + kWaterBody;
    d.sw.water_pso = sw_make_pso(d, water_src.c_str(), "vs_water", "ps_water", wp);

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pp{};
    sw_default_pso_desc(d, pp);
    pp.InputLayout = {nullptr, 0}; // procedural quads from SV_VertexID / SV_InstanceID
    set_blend_alpha(pp);
    d.sw.precip_pso = sw_make_pso(d, kPrecipBody, "vs_precip", "ps_precip", pp);

    D3D12_GRAPHICS_PIPELINE_STATE_DESC cp{};
    sw_default_pso_desc(d, cp);
    cp.InputLayout = {nullptr, 0};
    {
        auto& rt = cp.BlendState.RenderTarget[0]; // a glow over what is behind it, laid on as a
        rt.BlendEnable = TRUE;                    // screen: two lamps together or a bright wall do not clip to white
        rt.SrcBlend = D3D12_BLEND_ONE;
        rt.DestBlend = D3D12_BLEND_INV_SRC_COLOR;
        rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ZERO;
        rt.DestBlendAlpha = D3D12_BLEND_ONE;
        rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    }
    d.sw.corona_pso = sw_make_pso(d, kCoronaBody, "vs_corona", "ps_corona", cp); // (optional: no glows if it fails)

    D3D12_GRAPHICS_PIPELINE_STATE_DESC sp{};
    sw_default_pso_desc(d, sp);
    sp.DepthStencilState.DepthEnable = FALSE; // full screen, no depth interaction
    sp.InputLayout = {nullptr, 0};
    auto& srt = sp.BlendState.RenderTarget[0];
    srt.BlendEnable = TRUE;
    srt.SrcBlend = D3D12_BLEND_ONE;
    srt.DestBlend = D3D12_BLEND_ONE;
    srt.BlendOp = D3D12_BLEND_OP_ADD;
    srt.SrcBlendAlpha = D3D12_BLEND_ONE;
    srt.DestBlendAlpha = D3D12_BLEND_ONE;
    srt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.sw.shaft_pso = sw_make_pso(d, kShaftBody, "vs_shaft", "ps_shaft", sp); // (optional: no shafts if it fails)
    D3D12_GRAPHICS_PIPELINE_STATE_DESC sdp = sp; // debug readouts: the same shader, written over the scene
    sdp.BlendState.RenderTarget[0].BlendEnable = FALSE;
    d.sw.shaft_debug_pso = sw_make_pso(d, kShaftBody, "vs_shaft", "ps_shaft", sdp);
    // MSAA variants: the scene depth is Texture2DMS and is read at sample 0.
    const std::string shaft_ms = std::string("#define SHAFT_MS 1\n") + kShaftBody;
    d.sw.shaft_pso_ms = sw_make_pso(d, shaft_ms.c_str(), "vs_shaft", "ps_shaft", sp);
    d.sw.shaft_debug_pso_ms = sw_make_pso(d, shaft_ms.c_str(), "vs_shaft", "ps_shaft", sdp);
    {
        const char* ms_def = d.msaa_samples > 1 ? "#define SHAFT_MS 1\n" : "";
        D3D12_GRAPHICS_PIPELINE_STATE_DESC hp = sdp; // into the half picture: no blending, no MSAA, no depth
        hp.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        hp.DSVFormat = DXGI_FORMAT_UNKNOWN;
        hp.SampleDesc = {1, 0};
        hp.RasterizerState.MultisampleEnable = FALSE;
        const std::string half_src = std::string(ms_def) + "#define SHAFT_HALF 1\n" + kShaftBody;
        d.sw.shaft_half_pso = sw_make_pso(d, half_src.c_str(), "vs_shaft", "ps_shaft", hp);
        const std::string up_src = std::string(ms_def) + kShaftUpBody;
        d.sw.shaft_up_pso = sw_make_pso(d, up_src.c_str(), "vs_up", "ps_up", sp);
        D3D12_GRAPHICS_PIPELINE_STATE_DESC up1 = sp; // over the resolved picture
        up1.DSVFormat = DXGI_FORMAT_UNKNOWN;
        up1.SampleDesc = {1, 0};
        up1.RasterizerState.MultisampleEnable = FALSE;
        d.sw.shaft_up_1x_pso = sw_make_pso(d, up_src.c_str(), "vs_up", "ps_up", up1);
    }
    return d.sw.water_pso && d.sw.precip_pso;
}

// Builds one mesh for all visible water tiles (world space, 8x8 cells per tile, both sides via CULL_NONE).
void HelloO3dRenderer::set_water_quads(const WaterQuad* quads, std::uint32_t count) {
    constexpr std::uint32_t kSeg = 8;
    std::vector<float> verts;
    std::vector<std::uint32_t> inds;
    if (!quads) count = 0;
    verts.reserve(static_cast<std::size_t>(count) * (kSeg + 1) * (kSeg + 1) * 5);
    inds.reserve(static_cast<std::size_t>(count) * kSeg * kSeg * 6);
    for (std::uint32_t q = 0; q < count; ++q) {
        const WaterQuad& wq = quads[q];
        const std::uint32_t base = static_cast<std::uint32_t>(verts.size() / 5);
        for (std::uint32_t j = 0; j <= kSeg; ++j)
            for (std::uint32_t i = 0; i <= kSeg; ++i) {
                const float u = static_cast<float>(i) / kSeg;
                const float v = static_cast<float>(j) / kSeg;
                const float z = wq.h[0] * (1.f - u) * (1.f - v) + wq.h[1] * u * (1.f - v) +
                                wq.h[2] * (1.f - u) * v + wq.h[3] * u * v;
                verts.insert(verts.end(), {wq.origin_x + u * wq.size_m, wq.origin_y + v * wq.size_m, z, u, v});
            }
        for (std::uint32_t j = 0; j < kSeg; ++j)
            for (std::uint32_t i = 0; i < kSeg; ++i) {
                const std::uint32_t a = base + j * (kSeg + 1) + i, b = a + 1, c = a + (kSeg + 1), dd = c + 1;
                inds.insert(inds.end(), {a, c, b, b, c, dd});
            }
    }
    set_water_mesh(verts.data(), static_cast<std::uint32_t>(verts.size() / 5), inds.data(), static_cast<std::uint32_t>(inds.size()));
}

void HelloO3dRenderer::set_water_mesh(const float* xyzuv, std::uint32_t n_verts, const std::uint32_t* inds, std::uint32_t n_inds) {
    static_assert(sizeof(WaterVertex) == 5 * sizeof(float));
    if (impl_) scene_dirty(*impl_, "set_water_quads");
    if (!impl_) return;
    auto& d = *impl_;
    if (!d.device) return;
    auto& sw = d.sw;
    if (sw.water_vb) {
        // Keep the previous buffers alive while frames that reference them are still in flight.
        sw.retired_water.push_back(sw.water_vb);
        sw.retired_water.push_back(sw.water_ib);
        while (sw.retired_water.size() > 12) sw.retired_water.pop_front();
    }
    sw.water_vb.Reset();
    sw.water_ib.Reset();
    sw.water_index_count = 0;
    if (!xyzuv || !inds || n_verts == 0 || n_inds == 0) return;
    const UINT vb_bytes = static_cast<UINT>(n_verts * sizeof(WaterVertex));
    const UINT ib_bytes = static_cast<UINT>(n_inds * sizeof(std::uint32_t));
    sw.water_vb = sw_upload_buffer(d, xyzuv, vb_bytes);
    sw.water_ib = sw_upload_buffer(d, inds, ib_bytes);
    if (!sw.water_vb || !sw.water_ib) {
        sw.water_vb.Reset();
        sw.water_ib.Reset();
        return;
    }
    sw.water_vbv.BufferLocation = sw.water_vb->GetGPUVirtualAddress();
    sw.water_vbv.StrideInBytes = sizeof(WaterVertex);
    sw.water_vbv.SizeInBytes = vb_bytes;
    sw.water_ibv.BufferLocation = sw.water_ib->GetGPUVirtualAddress();
    sw.water_ibv.Format = DXGI_FORMAT_R32_UINT;
    sw.water_ibv.SizeInBytes = ib_bytes;
    sw.water_index_count = n_inds;
}

void draw_water_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                     float vp_h) {
    auto& sw = d.sw;
    if (!cmd || !d.has_view_proj_ || !sw.water_pso || !sw.water_vb || sw.water_index_count == 0) return;
    if (!d.depth_buffer || d.depth_srv_gpu.ptr == 0 || d.depth_ro_dsv_cpu.ptr == 0 || d.main_rtv_cpu.ptr == 0 ||
        !d.shadow_cb_gpu)
        return;
    const D3D12_GPU_VIRTUAL_ADDRESS cb = sw_bind_common(d, frame, kSwPassWater, vp_w, vp_h);
    const bool mirror = d.road_mirror.valid; // (this frame's picture is taken after the water)
    {
        const std::uint32_t slot = (frame % static_cast<std::uint32_t>(std::size(d.frames))) * kSwPassCount + kSwPassWater;
        reinterpret_cast<SwCbCpu*>(sw.cb_cpu + static_cast<std::uint64_t>(slot) * kSwCbStride)->extra[3] = mirror ? 1.f : 0.f;
    }
    const D3D12_GPU_DESCRIPTOR_HANDLE prev =
        mirror ? offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, kMirrorSrvSlot + 1u) : sw.tex_table;
    // the depth is read (how deep, what stands on the bank) while it is also tested: read-only view
    const D3D12_RESOURCE_BARRIER to_read = dx12_transition_barrier(
        d.depth_buffer.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
        D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd->ResourceBarrier(1, &to_read);
    cmd->OMSetRenderTargets(1, &d.main_rtv_cpu, FALSE, &d.depth_ro_dsv_cpu);
    cmd->SetGraphicsRootSignature(sw.root.Get());
    cmd->SetPipelineState(sw.water_pso.Get());
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, sw.tex_table);
    cmd->SetGraphicsRootConstantBufferView(2, d.shadow_cb_gpu);
    cmd->SetGraphicsRootDescriptorTable(3, prev);
    cmd->SetGraphicsRootDescriptorTable(4, d.depth_srv_gpu);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->IASetVertexBuffers(0, 1, &sw.water_vbv);
    cmd->IASetIndexBuffer(&sw.water_ibv);
    cmd->DrawIndexedInstanced(sw.water_index_count, 1, 0, 0, 0);
    cmd->OMSetRenderTargets(1, &d.main_rtv_cpu, FALSE, &d.dsv_cpu);
    const D3D12_RESOURCE_BARRIER to_write = dx12_transition_barrier(
        d.depth_buffer.Get(), D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_DEPTH_WRITE);
    cmd->ResourceBarrier(1, &to_write);
    if (d.root_signature) cmd->SetGraphicsRootSignature(d.root_signature.Get());
}

void draw_precip_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                      float vp_h) {
    auto& sw = d.sw;
    if (!cmd || !d.has_view_proj_ || !sw.precip_pso || !sw.env_set) return;
    if (sw.env.precip_type <= 0 || sw.env.precip_intensity <= 0.f) return;
    const D3D12_GPU_VIRTUAL_ADDRESS cb = sw_bind_common(d, frame, kSwPassPrecip, vp_w, vp_h);
    std::uint32_t drops = 0;
    {
        // the shelter (the player's bus) right after the common part of this pass's slot
        const std::uint32_t slot = (frame % static_cast<std::uint32_t>(std::size(d.frames))) * kSwPassCount + kSwPassPrecip;
        float* s = reinterpret_cast<float*>(sw.cb_cpu + static_cast<std::uint64_t>(slot) * kSwCbStride + sizeof(SwCbCpu));
        const auto& e = sw.env;
        const float v[16] = {e.shelter_c[0], e.shelter_c[1], e.shelter_c[2], e.shelter_on ? 1.f : 0.f,
                             e.shelter_half[0], e.shelter_half[1], e.shelter_half[2], 0.f,
                             e.shelter_fwd[0], e.shelter_fwd[1], 0.f, 0.f,
                             e.precip_center[0], e.precip_center[1], e.precip_center[2],
                             e.precip_center_on ? e.precip_radius : 0.f};
        std::memcpy(s, v, sizeof(v));
        // the eye's own velocity, from where it was a frame ago (a jump of the camera is not a velocity)
        static float s_eye[3] = {0.f, 0.f, 0.f}, s_vel[3] = {0.f, 0.f, 0.f};
        static std::chrono::steady_clock::time_point s_at{};
        const auto now = std::chrono::steady_clock::now();
        const float dt = std::chrono::duration<float>(now - s_at).count();
        if (dt > 1e-4f) {
            float v3[3], sq = 0.f;
            for (int k = 0; k < 3; ++k) {
                v3[k] = (d.camera_world_pos[k] - s_eye[k]) / dt;
                sq += v3[k] * v3[k];
            }
            const bool jump = dt > 0.5f || sq > 60.f * 60.f;
            const float mix = (std::min)(1.f, dt * 8.f);
            for (int k = 0; k < 3; ++k) {
                s_vel[k] = jump ? 0.f : s_vel[k] + (v3[k] - s_vel[k]) * mix;
                s_eye[k] = d.camera_world_pos[k];
            }
            s_at = now;
        }
        const bool snow = e.precip_type == 2;
        const float rate = (std::clamp)(e.precip_intensity, 0.f, 1.f);
        const float mm_h = 0.3f + 60.f * rate * rate; // (openOMSI rain.rs: rain_rate_mm_h, median_drop_mm)
        const float drop_m = 0.001f * 3.67f / (4.1f * std::pow(mm_h, -0.21f));
        drops = static_cast<std::uint32_t>(static_cast<float>(snow ? kSwSnowMax : kSwPrecipMax) * (0.12f + 0.88f * rate));
        const float n = static_cast<float>(drops);
        // (near the ground the wind is a good third weaker than the weather's)
        const float to = e.cloud_wind_to_rad, ws = e.cloud_wind_speed * 0.65f;
        const float g[16] = {std::sin(to) * ws, std::cos(to) * ws, 0.f, drop_m, s_vel[0], s_vel[1], s_vel[2], 1.f / 70.f,
                             vp_w, vp_h, std::floor(n * 0.34f), std::floor(n * 0.34f), n, 0.f, 0.f, 0.f};
        std::memcpy(s + 16, g, sizeof(g));
    }
    cmd->SetGraphicsRootSignature(sw.root.Get());
    cmd->SetPipelineState(sw.precip_pso.Get());
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, sw.tex_table);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(6, drops, 0, 0);
    if (d.root_signature) cmd->SetGraphicsRootSignature(d.root_signature.Get());
}

void draw_corona_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                      float vp_h) {
    auto& sw = d.sw;
    if (!cmd || !d.has_view_proj_ || !sw.corona_pso || !sw.env_set) return;
    const std::size_t n = (std::min)(d.vehicle_coronas.size() / 12u, static_cast<std::size_t>(kSwCoronaMax));
    if (n == 0) return;
    const D3D12_GPU_VIRTUAL_ADDRESS cb = sw_bind_common(d, frame, kSwPassCorona, vp_w, vp_h);
    // the list right after the common part of this pass's slot (gExtra.w = how many)
    const std::uint32_t slot = (frame % static_cast<std::uint32_t>(std::size(d.frames))) * kSwPassCount + kSwPassCorona;
    std::uint8_t* base = sw.cb_cpu + static_cast<std::uint64_t>(slot) * kSwCbStride;
    reinterpret_cast<SwCbCpu*>(base)->extra[3] = static_cast<float>(n);
    std::memcpy(base + sizeof(SwCbCpu), d.vehicle_coronas.data(), n * 12u * sizeof(float));
    cmd->SetGraphicsRootSignature(sw.root.Get());
    cmd->SetPipelineState(sw.corona_pso.Get());
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, sw.tex_table);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(6, static_cast<UINT>(n), 0, 0);
    if (d.root_signature) cmd->SetGraphicsRootSignature(d.root_signature.Get());
}

} // namespace omsi::gfx::dx12

namespace omsi::gfx::dx12 {
namespace {
constexpr std::uint32_t kShaftSrvRelativeSlot = kSrvDescriptorCount - 64u; // (below every reserved slot)
// The half-size picture for this viewport; false = not available (the full-size pass draws instead).
bool shaft_half_target(HelloO3dRenderer::Impl& d, std::uint32_t w, std::uint32_t h) {
    auto& sw = d.sw;
    if (!sw.shaft_half_pso || !sw.shaft_up_pso || w == 0 || h == 0) return false;
    if (sw.shaft_tex && sw.shaft_w == w && sw.shaft_h == h) return true;
    if (sw.shaft_tex) {
        sw.shaft_retired.push_back(sw.shaft_tex); // (frames in flight may still read it)
        while (sw.shaft_retired.size() > 6) sw.shaft_retired.pop_front();
        sw.shaft_tex.Reset();
        // the descriptor slot below is shared by those frames too: a resize is rare, let them finish
        if (d.queue && d.fence) {
            const UINT64 v = d.fence_value++;
            if (SUCCEEDED(d.queue->Signal(d.fence.Get(), v)) && d.fence->GetCompletedValue() < v)
                d.fence->SetEventOnCompletion(v, nullptr);
        }
    }
    if (!sw.shaft_rtv_heap) {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = 1;
        if (FAILED(d.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(sw.shaft_rtv_heap.GetAddressOf())))) return false;
    }
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w;
    rd.Height = h;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; // (rgb = light, a = the depth its ray stopped at)
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv{};
    cv.Format = rd.Format;
    if (FAILED(d.device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                                 &cv, IID_PPV_ARGS(sw.shaft_tex.GetAddressOf()))))
        return false;
    d.device->CreateRenderTargetView(sw.shaft_tex.Get(), nullptr, sw.shaft_rtv_heap->GetCPUDescriptorHandleForHeapStart());
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = rd.Format;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;
    d.device->CreateShaderResourceView(sw.shaft_tex.Get(), &srv,
                                       offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                                                         kCbvDescriptorCount + kShaftSrvRelativeSlot));
    sw.shaft_w = w;
    sw.shaft_h = h;
    return true;
}
// Full size with every sample shaded one by one: a diagnostic.
bool shaft_full_size() {
    static const bool on = [] {
        const char* e = std::getenv("OMSI_SHAFT_FULL");
        return e && e[0] == '1';
    }();
    return on;
}
// resolved_rtv: null = into the scene's own targets; else over the resolved single-sample picture (only when the
// half-size path can run: see shafts_after_resolve). True = the depth was left readable, not DEPTH_WRITE.
bool shaft_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w, float vp_h,
                const D3D12_CPU_DESCRIPTOR_HANDLE* resolved_rtv) {
    auto& sw = d.sw;
    if (!cmd || !d.has_view_proj_ || !sw.shaft_pso || !sw.env_set) return false;
    if (sw.env.god_ray_strength <= 0.001f || !d.csm_ready || !d.shadow_cb_gpu) return false;
    if (d.sun_shadow_enable < 0.5f || d.csm_srv_gpu.ptr == 0) return false;
    if (!d.depth_buffer || d.depth_srv_gpu.ptr == 0 || d.depth_ro_dsv_cpu.ptr == 0 || d.main_rtv_cpu.ptr == 0) return false;
    // no light to add at all (night, or the sun hidden): the march would write black
    if (sw.env.sun_intensity <= 0.f && !sw.env.shaft_debug) return false;
    const bool ms = d.msaa_samples > 1;
    const bool dbg = sw.env.shaft_debug;
    ID3D12PipelineState* pso = nullptr;
    if (ms) pso = (dbg && sw.shaft_debug_pso_ms) ? sw.shaft_debug_pso_ms.Get() : sw.shaft_pso_ms.Get();
    else pso = (dbg && sw.shaft_debug_pso) ? sw.shaft_debug_pso.Get() : sw.shaft_pso.Get();
    if (!pso) return false;
    static bool s_logged = false;
    if (!s_logged) {
        s_logged = true;
        omsi::log::info(std::string("light shafts: active (plus=") + (sw.env.shaft_plus ? "1" : "0") +
                        ", strength=" + std::to_string(sw.env.god_ray_strength) + ")");
    }
    const D3D12_GPU_VIRTUAL_ADDRESS cb = sw_bind_common(d, frame, kSwPassShafts, vp_w, vp_h);
    const std::uint32_t hw = static_cast<std::uint32_t>(vp_w) / 2u, hh = static_cast<std::uint32_t>(vp_h) / 2u;
    const bool half = !dbg && !shaft_full_size() && shaft_half_target(d, (std::max)(hw, d.scene_max_w / 2u), (std::max)(hh, d.scene_max_h / 2u)); // (one for every dynamic scale)
    if (resolved_rtv && !half) return false;
    // The scene depth is sampled while bound read-only: DEPTH_READ state plus the read-only DSV (no write hazard).
    const D3D12_RESOURCE_BARRIER to_read = dx12_transition_barrier(
        d.depth_buffer.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
        D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd->ResourceBarrier(1, &to_read);
    if (half) {
        const D3D12_RESOURCE_BARRIER to_rt = dx12_transition_barrier(
            sw.shaft_tex.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->ResourceBarrier(1, &to_rt);
        const auto rtv = sw.shaft_rtv_heap->GetCPUDescriptorHandleForHeapStart();
        cmd->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VIEWPORT hv{0.f, 0.f, static_cast<float>(hw), static_cast<float>(hh), 0.f, 1.f};
        const D3D12_RECT hs{0, 0, static_cast<LONG>(hw), static_cast<LONG>(hh)};
        cmd->RSSetViewports(1, &hv);
        cmd->RSSetScissorRects(1, &hs);
        pso = sw.shaft_half_pso.Get();
    } else {
        cmd->OMSetRenderTargets(1, &d.main_rtv_cpu, FALSE, &d.depth_ro_dsv_cpu);
    }
    cmd->SetGraphicsRootSignature(sw.root.Get());
    cmd->SetPipelineState(pso);
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, sw.tex_table);
    cmd->SetGraphicsRootConstantBufferView(2, d.shadow_cb_gpu);
    cmd->SetGraphicsRootDescriptorTable(3, d.csm_srv_gpu);
    cmd->SetGraphicsRootDescriptorTable(4, d.depth_srv_gpu);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(3, 1, 0, 0);
    if (half) {
        const D3D12_RESOURCE_BARRIER to_srv = dx12_transition_barrier(
            sw.shaft_tex.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cmd->ResourceBarrier(1, &to_srv);
        if (resolved_rtv) cmd->OMSetRenderTargets(1, resolved_rtv, FALSE, nullptr);
        else cmd->OMSetRenderTargets(1, &d.main_rtv_cpu, FALSE, &d.depth_ro_dsv_cpu);
        const D3D12_VIEWPORT fv{0.f, 0.f, vp_w, vp_h, 0.f, 1.f};
        const D3D12_RECT fs{0, 0, static_cast<LONG>(vp_w), static_cast<LONG>(vp_h)};
        cmd->RSSetViewports(1, &fv);
        cmd->RSSetScissorRects(1, &fs);
        cmd->SetPipelineState(resolved_rtv ? sw.shaft_up_1x_pso.Get() : sw.shaft_up_pso.Get());
        cmd->SetGraphicsRootDescriptorTable(3, offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, kShaftSrvRelativeSlot));
        cmd->DrawInstanced(3, 1, 0, 0);
    }
    if (d.root_signature) cmd->SetGraphicsRootSignature(d.root_signature.Get());
    if (resolved_rtv) return true;
    // Writable DSV and DEPTH_WRITE again: later passes and the next frame's depth clear need them.
    cmd->OMSetRenderTargets(1, &d.main_rtv_cpu, FALSE, &d.dsv_cpu);
    const D3D12_RESOURCE_BARRIER to_write = dx12_transition_barrier(
        d.depth_buffer.Get(), D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_DEPTH_WRITE);
    cmd->ResourceBarrier(1, &to_write);
    return false;
}
} // namespace
// Light shafts. Needs the CSM (sun shadows on): the cascade depth SRV and ShadowCB are bound directly.
void draw_shaft_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                     float vp_h) {
    (void)shaft_pass(d, cmd, frame, vp_w, vp_h, nullptr);
}
// With MSAA the shafts go over the resolved picture: the light is the same for all the samples of a pixel, and
// blending it into 8 of them cost several times more.
bool shafts_after_resolve(const HelloO3dRenderer::Impl& d) {
    return d.msaa_samples > 1 && d.sw.shaft_up_1x_pso && d.sw.shaft_half_pso && !d.sw.env.shaft_debug && !shaft_full_size();
}
// rtv: the resolved scene, RENDER_TARGET in and out. True = the depth stays DEPTH_READ | PIXEL_SHADER_RESOURCE for
// the passes that follow, which put DEPTH_WRITE back (LookPost::Frame::depth_readable).
bool draw_shaft_pass_resolved(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                              float vp_h, D3D12_CPU_DESCRIPTOR_HANDLE rtv) {
    return shaft_pass(d, cmd, frame, vp_w, vp_h, &rtv);
}
} // namespace omsi::gfx::dx12
