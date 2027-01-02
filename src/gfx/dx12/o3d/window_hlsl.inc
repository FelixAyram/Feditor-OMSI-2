// Rooms behind the windows (interior mapping), put into both scene shaders at the mark in surface_hlsl.inc when they
// are compiled (pipeline.cpp with_windows; a literal of its own: the others are at the compiler's limit).
//
// t5 holds the rectangle of the window every place of the texture lies in (window_finder.hpp, out of the night
// texture). With the surface's own derivatives that is a window in metres, and the sight line goes on through it into a
// box: walls, floor, ceiling, furniture, curtains. All of it hangs from the window's place in the world, so two houses
// of one model, or two floors of one picture, never have the same rooms. Each has its own lamp, switched on and off by
// itself every few minutes.
//   pane, paneK = the relief map's own glass and how much to trust it (it is sharper, and only there near by)
//   nm = the night texture there (another window's for one that is dark in it)
//   k = how much of the room shows (0: no window), day / glow = its colour by daylight / by its lamp, on = lamp 0 / 1
//   sun = what the sun adds that comes in through this window, still to be taken times the sun's shadow on the wall
//
// Most rooms are photographs of real ones (t12, tools/room_panoramas.py; window_rooms_hlsl.inc says which are kitchens,
// shops ... and which of their walls may be the one across from the window). Until they are loaded, or without the file,
// every room is a drawn one: plain walls and solid boxes.
R"(
// The sky low over the horizon, all round (sky.cpp, draw_haze_picture): far things melt into the piece of it behind them,
// clouds too. Nothing in it (alpha 0): the one colour of the horizon.
Texture2D gHazeSky : register(t13);
float3 HazeSky(float3 v, float3 plain) {
    const float4 c = gHazeSky.SampleLevel(gSampler, float2(atan2(v.y, v.x) * 0.15915494 + 0.5, (saturate(v.z / 0.45) * 63.0 + 0.5) / 64.0), 0.0);
    return lerp(plain, c.rgb, c.a);
}
#ifndef ROOM_SET // (pipeline.cpp: the setting off, a value it never has - their code leaves the shader and with it its cost)
#define ROOM_SET 132
#endif
Texture2DArray gRooms : register(t12);
struct WinLook {
    float k, on;
    float3 day, glow, sun;
    float3 nm; // the night picture it wears
};
uint3 WinMix(uint3 v) { // (pcg3d, Jarzynski & Olano)
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
float3 WinRnd(uint3 key, uint n) { return (float3)(WinMix(key + n * uint3(7919u, 104729u, 1299709u)) >> 8u) * (1.0 / 16777216.0); }
float WinBox(float2 p, float2 lo, float2 hi) { return all(p > lo) && all(p < hi) ? 1.0 : 0.0; }
// a solid box in the room: nearer than what the ray had met? inv = 1 / direction
void WinCrate(float3 s, float3 inv, float3 lo, float3 hi, float3 c, inout float t, inout float3 col) {
    const float3 a = (lo - s) * inv, b = (hi - s) * inv, mn = min(a, b), mx = max(a, b);
    const float e = max(mn.x, max(mn.y, mn.z));
    if (e < min(mx.x, min(mx.y, mx.z)) && e > 0.0 && e < t) {
        t = e;
        col = c * (e == mn.y ? 1.15 : e == mn.x ? 0.72 : 0.92);
    }
}
// a rounded limb from a to b, seen flat: how much it is lit where p lies on it, 0 beside it
float WinLimb(float2 p, float2 a, float2 b, float ra, float rb) {
    const float2 ab = b - a, ap = p - a;
    const float h = saturate(dot(ap, ab) / max(dot(ab, ab), 1e-6)), r = lerp(ra, rb, h);
    const float2 v = (ap - ab * h) / r;
    const float q = dot(v, v);
    return q < 1.0 ? 0.42 + 0.50 * sqrt(1.0 - q) + 0.16 * v.y - 0.10 * v.x : 0.0;
}
// the photographed room at n, a place on its walls with the room as the cube -1..1; z goes away from the window
float3 WinPhoto(float3 n, int room, uint turn, float flip, float spread) {
    const float l = length(n);
    const float2 at = float2(atan2(n.x * flip, n.z) * 0.1591549 + 0.25 * (float)turn, 0.5 - 0.5 * n.y / l);
    return gRooms.SampleLevel(gSampler, float3(at.x, clamp(at.y, 0.004, 0.996), (float)room), max(0.0, log2(max(spread * 163.0 / l, 1e-4)))).rgb;
}
// a person standing there, m = metres from between the feet; how = what they are doing
void WinPerson(float2 m, float3 how, float3 skin, float3 hair, float3 top, float3 legs, bool dummy, inout float in_, inout float3 fc) {
    const float side = how.x > 0.5 ? 1.0 : -1.0, tall = 0.94 + 0.10 * how.y;
    m /= tall;
    const float hip = 0.02 * side;
    float s;
    if ((s = WinLimb(m, float2(-0.075 + hip, 0.88), float2(-0.10, 0.07), 0.082, 0.050)) > 0.0) { in_ = 1.0; fc = legs * s; }
    if ((s = WinLimb(m, float2(0.075 + hip, 0.88), float2(0.11, 0.07), 0.082, 0.050)) > 0.0) { in_ = 1.0; fc = legs * s; }
    if ((s = max(WinLimb(m, float2(-0.10, 0.035), float2(-0.15, 0.03), 0.045, 0.032), WinLimb(m, float2(0.11, 0.035), float2(0.16, 0.03), 0.045, 0.032))) > 0.0) { in_ = 1.0; fc = 0.10 * s; }
    if ((s = WinLimb(m, float2(0.0, 1.50), float2(0.0, 1.40), 0.050, 0.062)) > 0.0) { in_ = 1.0; fc = skin * s * 0.85; }
    // the far arm hangs down, the near one is bent: a cup, a phone, a hand on the hip
    const float2 e1 = float2(-0.235 * side, 1.12), h1 = float2(-0.225 * side, 0.86);
    const float2 e2 = float2(0.250 * side, 1.13), h2 = how.z < 0.35 ? float2(0.10 * side, 1.22) : how.z < 0.6 ? float2(0.13 * side, 1.52) : how.z < 0.8 ? float2(0.12 * side, 0.97) : float2(0.235 * side, 0.86);
    if ((s = WinLimb(m, e1, h1, 0.040, 0.030)) > 0.0) { in_ = 1.0; fc = (how.y > 0.5 ? top : skin) * s; }
    if ((s = WinLimb(m, h1, h1 - float2(0.0, 0.05), 0.034, 0.026)) > 0.0) { in_ = 1.0; fc = skin * s; }
    if ((s = WinLimb(m, float2(-0.165 * side, 1.375), e1, 0.058, 0.044)) > 0.0) { in_ = 1.0; fc = top * s * 0.95; }
    if ((s = WinLimb(m, float2(0.0, 1.33), float2(hip, 0.95), 0.150, 0.125)) > 0.0) { in_ = 1.0; fc = top * s; }
    if ((s = WinLimb(m, float2(-0.115, 1.375), float2(0.115, 1.375), 0.075, 0.075)) > 0.0) { in_ = 1.0; fc = top * s; }
    if ((s = WinLimb(m, float2(0.165 * side, 1.375), e2, 0.058, 0.044)) > 0.0) { in_ = 1.0; fc = top * s; }
    if ((s = WinLimb(m, e2, h2, 0.042, 0.030)) > 0.0) { in_ = 1.0; fc = (how.y > 0.5 ? top : skin) * s * 1.05; }
    if ((s = WinLimb(m, h2, h2 + float2(0.0, 0.03), 0.036, 0.032)) > 0.0) { in_ = 1.0; fc = skin * s * 1.05; }
    const float2 hd = m - float2(0.012 * side, 1.625);
    if (!dummy && length(hd * float2(0.86, 0.80) - float2(0.0, how.y > 0.5 ? 0.012 : -0.02)) < (how.y > 0.5 ? 0.092 : 0.118)) { in_ = 1.0; fc = hair * (0.8 + 2.0 * max(hd.y, 0.0)); }
    if ((s = WinLimb(m, float2(0.012 * side, 1.645), float2(0.018 * side, 1.585), 0.080, 0.062)) > 0.0 && (dummy || hd.y < 0.055 - 0.25 * abs(hd.x))) {
        in_ = 1.0;
        fc = skin * s * 1.08;
        const float2 q = float2(abs(hd.x - 0.004 * side), hd.y);
        if (!dummy && length((q - float2(0.028, 0.004)) * float2(1.0, 1.8)) < 0.010) fc = 0.05;
        if (!dummy && q.x < 0.030 && abs(q.y - 0.024) < 0.0035 && q.x > 0.012) fc = hair;
        if (!dummy && q.x < 0.020 && abs(q.y + 0.046) < 0.004) fc = skin * float3(0.75, 0.42, 0.40);
    }
}
// a plant in its pot, l = metres from the pot's foot on the floor
void WinPlant(float2 l, float3 h, float3 pot, inout float in_, inout float3 fc) {
    const float foot = 0.30, size = 0.62 + 0.45 * h.x, thin = 0.040 + 0.045 * h.y;
    [unroll] for (int k = 0; k < 2; ++k) { // those behind, then those in front
        const float2 g = l - float2(0.0, foot);
        const float r = length(g), an = atan2(g.x, g.y);
        const float bent = an / (1.0 + (0.35 + 0.5 * h.z) * r * r); // (long leaves hang over)
        const float n = (k == 0 ? 0.27 : 0.36), id = floor(bent / n + 0.5 * k), mid = (id + 0.5 - 0.5 * k) * n;
        const float len = size * (0.62 + 0.38 * frac(sin(id * 12.9 + k * 4.1 + h.x * 40.0) * 437.5)) * (1.0 - 0.22 * abs(mid));
        const float u = r / len, w = thin * sin(3.1416 * saturate(pow(u, 0.75))) + 0.006, x = (bent - mid) * r;
        if (abs(mid) < 1.75 && u < 1.0 && abs(x) < w) {
            in_ = 1.0;
            fc = lerp(float3(0.07, 0.17, 0.05), float3(0.22, 0.36, 0.12), 0.25 + 0.5 * u + 0.25 * h.z) * (k == 0 ? 0.55 : 1.0) * (x > 0.0 ? 1.1 : 0.8) * (abs(x) < 0.0035 ? 1.35 : 1.0);
        }
    }
    const float wide = 0.105 + 0.045 * saturate(l.y / 0.3) + (l.y > 0.27 ? 0.012 : 0.0);
    if (l.y > 0.0 && l.y < 0.315 && abs(l.x) < wide) { in_ = 1.0; fc = pot * (0.45 + 0.65 * sqrt(saturate(1.0 - l.x * l.x / (wide * wide))) - 0.8 * l.x); }
}
)"
R"(
WinLook WindowLook(float2 uv, float2 dx, float2 dy, float3 N, float3 rel, float3 rdx, float3 rdy, float3 wp, float3 nm, float viewZ, float pane, float paneK) {
    WinLook o = (WinLook)0;
    o.on = 1.0;
    o.nm = nm;
    float tw, th;
    gDetailMap.GetDimensions(tw, th);
    const float2 f = frac(uv);
    const int2 sz = int2((int)(tw / 3.0 + 0.5), (int)(th + 0.5));
    const int2 c = min((int2)(f * (float2)sz), sz - 1);
    const float4 a = gDetailMap.Load(int3(c.x * 3, c.y, 0)), b = gDetailMap.Load(int3(c.x * 3 + 1, c.y, 0));
    const float2 r0 = (a.xz * 65280.0 + a.yw * 255.0) / 65535.0, r1 = (b.xz * 65280.0 + b.yw * 255.0) / 65535.0;
    [branch] if (r1.x > r0.x && all(f >= r0) && all(f <= r1) && abs(N.z) < 0.5) {
        float3 T, B;
        UvFrame(N, rdx, rdy, dx, dy, T, B);
        const float3 bn = cross(B, N), nt = cross(N, T);
        const float d1 = dot(T, bn), d2 = dot(B, nt);
        // metres along the wall for one whole picture, along u and v
        const float3 Pu = bn * (abs(d1) > 1e-12 ? 1.0 / d1 : 0.0), Pv = nt * (abs(d2) > 1e-12 ? 1.0 / d2 : 0.0);
        const float2 to = 0.5 * (r0 + r1) - f, sr = r1 - r0;
        const float3 off = Pu * to.x + Pv * to.y; // to the window's middle
        const float3 Nf = dot(N, rel) > 0.0 ? -N : N;
        const float3 X = normalize(cross(float3(0.0, 0.0, 1.0), Nf)), Y = cross(Nf, X);
        float2 hs = 0.5 * float2(abs(dot(Pu, X)) * sr.x + abs(dot(Pv, X)) * sr.y, abs(dot(Pu, Y)) * sr.x + abs(dot(Pv, Y)) * sr.y);
        [branch] if (min(hs.x, hs.y) > 0.17 && hs.x < 30.0 && hs.y < 12.0) {
            float2 p = -float2(dot(off, X), dot(off, Y));
            // a strip of glass is several rooms, a tall one several floors; a shop's front is one room up to 9 m
            const float2 n = max(1.0, round(hs * 2.0 / float2(hs.y > 1.05 && hs.y < 2.3 ? 6.0 : 2.9, 3.2)));
            const float2 cell = 2.0 * hs / n, i = clamp(floor((p + hs) / cell), 0.0, n - 1.0);
            p = p + hs - (i + 0.5) * cell;
            hs = 0.5 * cell;
            const uint3 key = (uint3)((int3)floor((wp + off) / 0.83 + float3(0.371, 0.613, 0.197)) + 100000) + uint3((uint)i.x * 31u, (uint)i.y * 57u, 0u);
            const float3 h1 = WinRnd(key, 1u), h2 = WinRnd(key, 2u), h3 = WinRnd(key, 3u), h4 = WinRnd(key, 4u);
            // its lamp: on or off for some minutes, and not all of them at once at dusk
            const float share = hs.y > 1.05 ? 0.80 : n.x > 2.5 ? 0.40 : 0.56; // (shops are lit late, few offices are)
            const float turn = floor(gTime / (150.0 + 420.0 * h1.x) + 9.0 * h1.y);
            o.on = (WinRnd(key, 11u + (uint)turn).x < share && h1.z < saturate(gNightBlend * 1.35 - 0.1)) ? 1.0 : 0.0;
            const bool tv = h4.x > 0.93 && hs.y < 1.05 && n.x < 2.5;
            const float3 lamp = tv ? float3(0.55, 0.70, 1.0) * (0.40 + 0.25 * WinRnd(key, 40u + (uint)(gTime * 3.0)).x)
                                   : n.x > 2.5 && hs.y < 1.05 ? float3(0.92, 0.97, 1.0) : lerp(float3(1.0, 0.62, 0.30), float3(1.0, 0.90, 0.74), hs.y > 1.05 ? 0.6 + 0.4 * h4.y : h4.y) * (0.75 + 0.45 * h4.z);
            // --- the room: what it is goes by the window. A strip of glass is an office, one down to the floor a
            // shop, a tiny one a bathroom; the rest are homes
            const bool tall = hs.y > 1.05;
            const float what = WinRnd(key, 9u).x;
            const int kind = tall ? (hs.x < 0.75 && what < 0.5 ? 6 : 5) : n.x > 2.5 ? 4 : (hs.x < 0.42 && hs.y < 0.5) ? 3 : hs.x < 0.55 && what > 0.9 ? 6 : what < 0.42 ? 0 : what < 0.70 ? 1 : 2;
            // (6: a stairwell or a hall, behind a narrow tall window; only photographed)
            uint rw, rh, rn;
            gRooms.GetDimensions(rw, rh, rn);
            int pic = -1;
            uint turn4 = 0u;
            const float3 h5 = WinRnd(key, 60u);
            if (rn >= 38u && kind != 3) {
                const int2 some = kRoomKind[kind > 2 ? kind - 1 : kind];
                pic = some.x + min((int)(h5.x * (float)some.y), some.y - 1);
                const uint backs = kRoomBacks[pic];
                turn4 = (backs >> (2u * (uint)(h5.y * (float)(backs >> 8u)))) & 3u;
            }
            const float3 lo = float3(-hs.x - 0.15 - 1.1 * h2.x, -hs.y - (tall ? 0.04 : 0.85), 0.0);
            const float3 hi = float3(hs.x + 0.15 + 1.1 * h2.y, hs.y + 0.28, (kind > 3 ? 4.5 : 2.8) + 2.6 * h2.z);
            const float3 e = normalize(rel);
            const float3 d = float3(dot(e, X), dot(e, Y), max(-dot(e, Nf), 0.04));
            const float3 s0 = float3(p, 0.0);
            const float3 dd = float3(abs(d.x) < 1e-4 ? 1e-4 : d.x, abs(d.y) < 1e-4 ? 1e-4 : d.y, d.z), inv = 1.0 / dd;
            const float3 tt = ((dd > 0.0 ? hi : lo) - s0) * inv;
            float t = min(tt.z, min(tt.x, tt.y));
            const float3 q = s0 + dd * t;
            const float3 wall = kind == 4 ? float3(0.80, 0.81, 0.80) : kind == 5 ? lerp(float3(0.85, 0.83, 0.78), h3, 0.25)
                              : h3.x < 0.3 ? float3(0.80, 0.74, 0.62) : h3.x < 0.5 ? float3(0.78, 0.78, 0.76) : h3.x < 0.65 ? float3(0.55, 0.64, 0.60)
                              : h3.x < 0.8 ? float3(0.55, 0.62, 0.72) : h3.x < 0.92 ? float3(0.74, 0.52, 0.42) : float3(0.68, 0.60, 0.72);
            const float3 wood = lerp(float3(0.22, 0.13, 0.08), float3(0.50, 0.36, 0.23), h3.y);
            const float3 cloth = lerp(float3(0.42, 0.16, 0.12), float3(0.16, 0.28, 0.34), h1.y) * (0.7 + 0.6 * h2.z);
            const float F = lo.y, D = hi.z, mid = 0.5 * (lo.x + hi.x), wd = hi.x - lo.x, up = q.y - F;
            // a window that is dark in the night texture has the panes and the light of an equal one that is lit there
            const float4 cs = gDetailMap.Load(int3(c.x * 3 + 2, c.y, 0));
            const float2 s = (cs.xz * 65280.0 + cs.yw * 255.0) / 65535.0;
            if (any(abs(s - r0) > 1e-5)) nm = o.nm = gNormalMap.SampleGrad(gSampler, f - r0 + s, dx, dy).rgb;
            const float g1 = 1.0 - saturate(d.z), g2 = g1 * g1;
            const float3 mean = lerp(wall, wood, 0.45) * 0.24;
            if (viewZ > 91.0) { // far off the pattern would only sparkle, and nobody could see it: the room's mean
                o.day = mean * max(gAmbientScale, 0.03);
                o.glow = mean * (0.95 / 0.24) * lamp * 1.5 * o.on;
                o.k = smoothstep(0.10, 0.26, max(nm.r, max(nm.g, nm.b))) * (1.0 - 0.85 * g2 * g2 * g1);
                return o;
            }
            float3 col = wall;
            const float pxa = min(length(rdx), length(rdy)); // metres a pixel covers at the pane
            const float side = h2.x > 0.5 ? 1.0 : -1.0;
            [branch] if (pic >= 0) {
                const float3 hw = 0.5 * (hi - lo);
                                col = WinPhoto((q - lo - hw) / hw, pic, turn4, h5.z > 0.5 ? 1.0 : -1.0, pxa * (1.0 + t / max(length(rel), 0.5)) / hw.y);
                col *= lerp(1.0, wall * 1.3, 0.22); // (one room in two houses has not the same paint)
            } else {
            if (t == tt.y) {
                if (dd.y > 0.0) {
                    const bool tube = kind > 3 && frac(q.z / 1.6) < 0.12 && abs(frac(q.x / 1.7) - 0.5) < 0.38;
                    col = float3(0.85, 0.84, 0.80) + 2.4 * (tube || (kind < 4 && length(float2(q.x - mid, q.z - 0.5 * D)) < 0.22) ? 1.0 : 0.0) * o.on;
                } else if (kind == 1 || kind == 3 || kind == 5) { // tiles
                    const float2 g = floor(q.xz / 0.4);
                    col = lerp(float3(0.72, 0.70, 0.66), h2 * 0.5 + 0.2, 0.3) * (frac((g.x + g.y) * 0.5) < 0.25 ? 0.78 : 1.0);
                } else if (kind == 4) col = float3(0.30, 0.33, 0.38);
                else {
                    col = wood * (0.85 + 0.3 * frac(floor(q.x / 0.14) * 0.618));
                    const float2 rug = abs(float2(q.x - mid, q.z - 0.55 * D)) / float2(0.32 * wd, 0.28 * D);
                    if (max(rug.x, rug.y) < 1.0 && h3.z > 0.4) col = max(rug.x, rug.y) > 0.86 ? float3(0.70, 0.62, 0.48) : lerp(float3(0.45, 0.14, 0.12), float3(0.16, 0.24, 0.38), h2.x);
                }
            } else {
                if (kind == 1 && up > 0.9 && up < 1.5) col = any(frac(float2(q.x + q.z, up) / 0.15) < 0.08) ? 0.6 : float3(0.86, 0.87, 0.85);
                if (kind == 3) col = any(frac(float2(q.x + q.z, up) / 0.2) < 0.07) ? 0.62 : lerp(float3(0.84, 0.88, 0.90), h2, 0.2);
                col *= up < 0.1 ? 0.75 : 1.0;
                // on the back wall and the sides: a door, pictures
                const float a = t == tt.z ? q.x : q.z + 7.0, dc = t == tt.z ? lerp(lo.x + 0.6, hi.x - 0.6, h1.x) : 100.0;
                if (WinBox(float2(a - dc, up), float2(-0.42, 0.0), float2(0.42, 2.0)) > 0.0)
                    col = abs(a - dc) > 0.37 || up > 1.95 ? float3(0.75, 0.73, 0.68) : wood * 1.4;
                else if ((kind == 0 || kind == 2 || kind == 4) && WinRnd(key + (uint)(a / 1.3 + 40.0), 21u).x > 0.45) {
                    const float2 g = float2((frac(a / 1.3) - 0.5) * 1.3, up - 1.55);
                    const float2 half_ = 0.16 + 0.22 * h4.xy;
                    if (all(abs(g) < half_)) col = all(abs(g) < half_ - 0.035) ? lerp(h4 * 0.8, h2 * 0.7, smoothstep(-0.12, 0.12, g.y + 0.06 * sin(g.x * 14.0))) : wood;
                }
            }
)"
R"(
            // --- what stands in it, as solid boxes
            int goods = 0;
            [branch] if (kind == 0) { // a living room
                const float cx = mid + side * 0.12 * wd, z = D * (0.52 + 0.2 * h4.y);
                WinCrate(s0, inv, float3(cx - 0.95, F + 0.08, z), float3(cx + 0.95, F + 0.44, z + 0.85), cloth, t, col);
                WinCrate(s0, inv, float3(cx - 0.95, F + 0.08, z + 0.62), float3(cx + 0.95, F + 0.86, z + 0.85), cloth * 1.1, t, col);
                WinCrate(s0, inv, float3(cx - 1.12, F + 0.08, z), float3(cx - 0.94, F + 0.62, z + 0.85), cloth * 0.95, t, col);
                WinCrate(s0, inv, float3(cx + 0.94, F + 0.08, z), float3(cx + 1.12, F + 0.62, z + 0.85), cloth * 0.95, t, col);
                WinCrate(s0, inv, float3(cx - 0.5, F + 0.34, z - 0.95), float3(cx + 0.5, F + 0.40, z - 0.4), wood * 1.3, t, col);
                const float bx = side > 0.0 ? lo.x : hi.x - 0.35; // a bookcase on the side
                const float was = t;
                WinCrate(s0, inv, float3(bx, F, D * 0.35), float3(bx + 0.35, F + 1.9, D * 0.35 + 1.2), wood, t, col);
                if (t < was) goods = 1;
            } else if (kind == 1) { // a kitchen
                const float3 front = lerp(float3(0.86, 0.85, 0.80), h2, 0.45);
                WinCrate(s0, inv, float3(lo.x, F, D - 0.6), float3(hi.x, F + 0.86, D), front, t, col);
                WinCrate(s0, inv, float3(lo.x, F + 0.86, D - 0.63), float3(hi.x, F + 0.91, D), h3.y > 0.5 ? 0.22 : wood * 1.3, t, col);
                WinCrate(s0, inv, float3(lo.x, F + 1.5, D - 0.36), float3(mid + 0.2 * side, F + 2.2, D), front, t, col);
                const float fx = side > 0.0 ? hi.x - 0.7 : lo.x;
                WinCrate(s0, inv, float3(fx, F, D - 0.68), float3(fx + 0.68, F + 1.85, D), h4.y > 0.7 ? float3(0.6, 0.1, 0.1) : 0.88, t, col);
                WinCrate(s0, inv, float3(mid - 0.6, F + 0.70, 0.35 * D), float3(mid + 0.6, F + 0.75, 0.35 * D + 0.8), wood * 1.5, t, col);
                WinCrate(s0, inv, float3(mid - 0.05, F, 0.35 * D + 0.35), float3(mid + 0.05, F + 0.7, 0.35 * D + 0.45), wood, t, col);
                WinCrate(s0, inv, float3(mid - 0.9, F + 0.42, 0.35 * D + 0.2), float3(mid - 0.86, F + 0.95, 0.35 * D + 0.6), wood * 1.2, t, col);
                WinCrate(s0, inv, float3(mid + 0.86, F + 0.42, 0.35 * D + 0.2), float3(mid + 0.9, F + 0.95, 0.35 * D + 0.6), wood * 1.2, t, col);
            } else if (kind == 2) { // a bedroom
                const float bx = mid - 0.12 * side * wd;
                WinCrate(s0, inv, float3(bx - 0.8, F + 0.12, D - 2.05), float3(bx + 0.8, F + 0.42, D - 0.06), wood, t, col);
                WinCrate(s0, inv, float3(bx - 0.78, F + 0.42, D - 2.03), float3(bx + 0.78, F + 0.60, D - 0.55), lerp(cloth, 0.8, h4.y * 0.7), t, col);
                WinCrate(s0, inv, float3(bx - 0.7, F + 0.55, D - 0.52), float3(bx + 0.7, F + 0.70, D - 0.14), 0.86, t, col);
                WinCrate(s0, inv, float3(bx - 0.88, F, D - 0.07), float3(bx + 0.88, F + 1.05, D), wood * 1.2, t, col);
                const float wx = side > 0.0 ? hi.x - 0.6 : lo.x;
                WinCrate(s0, inv, float3(wx, F, D * 0.25), float3(wx + 0.6, F + 2.1, D * 0.25 + 1.5), lerp(wood * 1.4, 0.8, step(0.6, h4.z)), t, col);
            } else if (kind == 4) { // an office
                const float dz = 0.9 + 0.5 * h2.y;
                [unroll] for (int k = 0; k < 2; ++k) {
                    const float z = dz + 2.0 * k, x = mid + side * (k == 0 ? -0.35 : 0.45);
                    WinCrate(s0, inv, float3(x - 0.8, F + 0.70, z), float3(x + 0.8, F + 0.74, z + 0.75), lerp(0.75, wood * 1.4, h3.y), t, col);
                    WinCrate(s0, inv, float3(x - 0.75, F, z + 0.1), float3(x - 0.35, F + 0.7, z + 0.7), 0.55, t, col);
                    WinCrate(s0, inv, float3(x - 0.05, F + 0.84, z + 0.30), float3(x + 0.50, F + 1.18, z + 0.34), o.on > 0.5 ? float3(0.30, 0.42, 0.55) : 0.05, t, col);
                    WinCrate(s0, inv, float3(x + 0.05, F + 0.45, z + 1.0), float3(x + 0.5, F + 1.05, z + 1.08), 0.08, t, col);
                }
                const float was = t;
                WinCrate(s0, inv, float3(lo.x, F, D - 0.4), float3(mid, F + 1.9, D), 0.62, t, col);
                if (t < was) goods = 1;
            } else if (kind == 5) { // a shop
                float was = t;
                WinCrate(s0, inv, float3(lo.x, F, D - 0.45), float3(hi.x, F + 2.1, D), 0.7, t, col);
                WinCrate(s0, inv, float3(mid - 0.35 * wd, F, D * 0.42), float3(mid - 0.05, F + 1.35, D * 0.42 + 0.7), 0.7, t, col);
                WinCrate(s0, inv, float3(mid + 0.12, F, D * 0.62), float3(mid + 0.4 * wd, F + 1.35, D * 0.62 + 0.7), 0.7, t, col);
                if (t < was) goods = 2;
                was = t;
                WinCrate(s0, inv, float3(lo.x + 0.1, F, 0.25), float3(hi.x - 0.1, F + 0.35, 0.85), lerp(wood * 1.5, 0.8, h3.y), t, col); // the display
                WinCrate(s0, inv, float3(mid - side * 0.3 * wd - 0.5, F, 1.4), float3(mid - side * 0.3 * wd + 0.5, F + 1.0, 1.95), wood * 1.2, t, col);
                if (t < was) goods = 0;
            }
            if (goods > 0) { // books and files, or what a shop sells, in rows
                const float3 qh = s0 + dd * t;
                const float2 g = float2(qh.x + qh.z + 20.0, qh.y - F) / (goods == 1 ? float2(0.055, 0.36) : float2(0.16, 0.42));
                const float3 bk = WinRnd(key + uint3((uint)g.x, (uint)g.y, 5u), 20u);
                col = frac(g.y) < 0.09 ? (goods == 1 ? wood : 0.75) : (frac(g.y) < 0.55 + 0.35 * bk.x && frac(g.x) > 0.06) ? 0.10 + 0.62 * lerp(bk, dot(bk, 0.333), goods == 1 ? 0.55 : 0.45) : (goods == 1 ? wood * 0.35 : 0.30);
            }
            }
            // flat pictures across the room: a plant or a lamp, people, dummies in a shop's window
            const float zf = kind == 5 ? 0.55 : D * (0.30 + 0.22 * h4.y);
            [branch] if (zf < dd.z * t && kind != 3 && kind != 6) {
                const float2 g = s0.xy + dd.xy * (zf * inv.z) - float2(0.0, F + (kind == 5 ? 0.35 : 0.0));
                float3 fc = 0.0;
                float in_ = 0.0;
                if (kind < 3) {
                    const float2 l = g - float2(side > 0.0 ? hi.x - 0.45 : lo.x + 0.45, 0.0);
                    [branch] if (pic >= 0 && h4.z < 0.45) { // (the photograph has furniture of its own)
                    } else if (h2.y > 0.45) {
                        if (WinBox(l, float2(-0.014, 0.0), float2(0.014, 1.4)) > 0.0 || length(l * float2(1.0, 4.0)) < 0.14) { in_ = 1.0; fc = 0.16 * (1.0 - 20.0 * l.x); }
                        const float half_ = 0.13 + 0.34 * (1.62 - l.y);
                        if (abs(l.x) < half_ && l.y > 1.32 && l.y < 1.62) { in_ = 1.0; fc = float3(0.9, 0.82, 0.66) * (0.55 + 0.45 * sqrt(1.0 - l.x * l.x / (half_ * half_)) + 1.2 * o.on * (1.0 - 1.4 * abs(l.y - 1.45))); }
                    } else if (abs(l.x) < 0.95 && l.y < 1.45) WinPlant(l, h4, lerp(float3(0.55, 0.26, 0.16), h3 * 0.4 + 0.45, step(0.5, h1.y)), in_, fc);
                }
                const float who = WinRnd(key, 31u).x;
                if (who < (kind == 5 ? 0.6 : kind == 4 ? 0.30 : 0.20)) { // (they move about a little; a dummy does not)
                    const float2 m = g - float2(lerp(lo.x + 0.7, hi.x - 0.7, h1.z) + (kind == 5 ? 0.0 : 0.35 * sin(gTime * 0.05 + 6.0 * h1.x)), 0.0);
                    [branch] if (abs(m.x) < 0.36 && m.y > 0.0 && m.y < 1.85) {
                        const float3 k1 = WinRnd(key, 32u), k2 = WinRnd(key, 33u);
                        const float3 skin = kind == 5 ? 0.80 : lerp(float3(0.34, 0.20, 0.13), float3(0.82, 0.61, 0.48), sqrt(k1.x));
                        const float3 hair = k1.y < 0.45 ? float3(0.05, 0.035, 0.03) : k1.y < 0.75 ? float3(0.20, 0.11, 0.06) : k1.y < 0.9 ? float3(0.55, 0.40, 0.20) : 0.55;
                        const float grey = dot(k2, 0.333); // (clothes are seldom of a pure colour)
                        WinPerson(m, WinRnd(key, 34u), skin, hair, lerp(grey, k2, 0.55) * 0.85 + 0.06, k1.z < 0.5 ? float3(0.12, 0.17, 0.28) : k1.z < 0.8 ? 0.09 : float3(0.36, 0.30, 0.22), kind == 5, in_, fc);
                    }
                }
                if (in_ > 0.0) { col = fc; t = zf * inv.z; }
            }
            const float zq = dd.z * t;
            // light: from the window by day, from the lamp by night
            const float3 lp = float3(mid, hi.y - 0.25, 0.5 * hi.z);
            const float3 qq = s0 + dd * t;
            const float ld = length(qq - lp);
            float dl = (kind == 5 ? 0.62 : 0.52) * exp(-(kind == 5 ? 0.22 : 0.34) * zq) + 0.05, nl = kind > 3 ? 1.0 - 0.06 * zq : 1.25 / (1.0 + 0.22 * ld * ld);
            // (corners and what stands on the floor are a little darker)
            const float3 cn = min(abs(qq - lo), abs(hi - qq));
            const float crn = 0.62 + 0.38 * smoothstep(0.0, 0.35, min(cn.x, min(cn.y, zq > hi.z - 0.01 ? 1.0 : hi.z - zq)));
            dl *= crn; nl *= crn;
            if (pic >= 0) { // (the photograph has the shade of its corners already)
                dl = (0.84 * exp(-0.17 * zq) + 0.12) * lerp(1.0, crn, 0.35);
                nl = 1.15 * lerp(1.0, crn, 0.35);
            }
            // curtains and blinds, a hand's breadth behind the glass
            const float2 cp = s0.xy + dd.xy * (0.09 / dd.z);
            const float open_ = h3.y < 0.25 ? 1.0 : h3.y > 0.93 ? 0.0 : 0.45 + 0.5 * h3.z;
            bool cloth_ = false; // (a curtain or a blind hangs between the eye and the room)
            if (kind == 3) { // frosted glass
                col = lerp(float3(0.78, 0.84, 0.86), col, 0.25) * (0.94 + 0.06 * sin(cp.x * 190.0) * sin(cp.y * 170.0));
            } else if (kind > 4) {
            } else if (h2.z < 0.7 && kind != 4) {
                if (abs(cp.x) > hs.x * open_ && open_ < 0.99) {
                    const float3 cc = h4.x < 0.5 ? float3(0.86, 0.82, 0.74) : lerp(h4, float3(0.6, 0.55, 0.5), 0.62);
                    col = cc * (0.72 + 0.28 * sin(cp.x * 62.0 + 2.0 * sin(cp.x * 17.0)));
                    dl = 0.55; nl = 0.55; cloth_ = true;
                }
            } else if (cp.y > hs.y * (2.0 * open_ - 1.0) * -1.0 && open_ < 0.99) {
                col = float3(0.80, 0.78, 0.72) * lerp(frac(cp.y / 0.06) < 0.2 ? 0.55 : 1.0, 0.91, saturate(pxa * 60.0 - 0.3));
                dl = 0.55; nl = 0.50; cloth_ = true;
            }
            // the sun through the window: back from the place seen along the light to the pane. Where it comes through
            // glass there it is a lit patch, with the shadow of the bars (the night texture knows them) and the curtains
            const float3 Ls = normalize(gSunDir);
            const float sn = dot(Ls, Nf);
            [branch] if (sn > 0.03 && viewZ < 90.0 && kind != 3 && gSunColor.g > 0.02) {
                const float2 run = float2(dot(Ls, X), dot(Ls, Y)) / sn;
                float s_ = 0.0;
                if (cloth_) s_ = 0.45 * sn; // (it glows, lit from behind)
                else {
                    const float2 g = qq.xy + run * qq.z;
                    const float soft = 0.010 + 0.011 * qq.z * sqrt(1.0 + dot(run, run));
                    const float2 in2 = saturate((hs - abs(g)) / soft + 0.5);
                    s_ = in2.x * in2.y;
                    [branch] if (s_ > 0.0) {
                        float nw, nh;
                        gNormalMap.GetDimensions(nw, nh);
                        const float3 away = X * (g.x - p.x) + Y * (g.y - p.y);
                        const float2 at = f + (any(abs(s - r0) > 1e-5) ? s - r0 : 0.0) + float2(dot(T, away), dot(B, away));
                        const float3 bar = gNormalMap.SampleLevel(gSampler, at, max(0.0, log2(max(soft * length(T) * nw, 1e-3)))).rgb;
                        s_ *= smoothstep(0.08, 0.26, max(bar.r, max(bar.g, bar.b)));
                        if (kind < 5 && open_ < 0.99) {
                            if (h2.z < 0.7 && kind != 4) s_ *= lerp(0.10, 1.0, saturate((hs.x * open_ - abs(g.x)) / soft + 0.5));
                            else s_ *= lerp(0.45, 1.0, saturate((-hs.y * (2.0 * open_ - 1.0) - g.y) / soft + 0.5));
                        }
                        const float3 Lr = float3(dot(Ls, X), dot(Ls, Y), sn);
                        s_ *= t == tt.y ? (dd.y < 0.0 ? max(Lr.y, 0.0) : 0.0) : t == tt.z ? sn : t == tt.x ? saturate(dd.x > 0.0 ? -Lr.x : Lr.x) : 0.5;
                    }
                    // and the room is lighter round that patch
                    const float far_ = run.y > 0.0 ? min(-F / max(run.y, 0.05), 0.8 * hi.z) : 0.8 * hi.z;
                    const float3 pt = float3(-run.x * far_, max(-run.y * far_, F), far_);
                    s_ = s_ * 1.1 + 0.16 * smoothstep(0.03, 0.4, sn) * exp(-0.45 * length(qq - pt));
                }
                o.sun = col * gSunColor * (s_ * saturate((90.0 - viewZ) / 50.0));
            }
            const float fine = saturate((90.0 - viewZ) / 50.0);
            o.day = lerp(mean, col * dl, fine) * max(gAmbientScale, 0.03);
            o.glow = lerp(mean * (0.95 / 0.24), col * nl, fine) * lamp * 1.5 * o.on;
            const float lit_ = max(nm.r, max(nm.g, nm.b)); // (bars and frames are dark in the night texture: they stay)
            o.nm = nm * (1.0 - 0.85 * paneK); // (the night picture is blurred: near by its light does not lie on the bars)
            o.k = lerp(smoothstep(0.10, 0.26, lit_), pane, paneK) * (1.0 - 0.85 * g2 * g2 * g1); // (seen aslant the glass mirrors)
        }
    }
    return o;
}
)"
