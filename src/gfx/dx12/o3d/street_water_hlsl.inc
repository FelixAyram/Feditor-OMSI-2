// Where the rain's water really lies (street_water.cpp), a piece of both scene shaders in internal.hpp: pulled in between
// two of their string literals, so both copies use the very same code. t11: per cell the height of the water, its depth
// (m), foam, a roof over it; under the cells a row that begins with (x and y of the corner, cell, 1). No picture: nothing
// is read, the painted puddles stay.
R"(
Texture2D gStreetWater : register(t11);
struct StreetWet {
    float on;     // 0 not known here (the painted puddles) .. 1
    float depth;  // m
    float roof;   // 1: no rain comes here
    float foam;
    float2 slope; // of the water's surface
    float even;   // 0: the slope is a kerb's step between two cells, not the water's
};
// Water bends little from cell to cell; where it jumps (the film on a pavement beside the street) that is the kerb.
float StreetEven(float2 hi, float2 lo, float mid, float2 slope) {
    const float2 bend = abs(hi + lo - 2.0 * mid), steep = abs(slope);
    return saturate(2.0 - max(bend.x, bend.y) * 50.0) * saturate((0.14 - max(steep.x, steep.y)) * 16.0);
}
StreetWet StreetWater(float3 P, float foot) {
    StreetWet o = (StreetWet)0; o.even = 1.0;
    uint sw, sh;
    gStreetWater.GetDimensions(sw, sh);
    [branch] if (sw > 8u) {
        const float4 m = gStreetWater.Load(int3(0, (int)sw, 0));
        const float n = (float)sw;
        const float2 p = (P.xy - m.xy) / max(m.z, 0.01); // in cells
        const float e = min(min(p.x, n - p.x), min(p.y, n - p.y));
        [branch] if (m.w > 0.5 && e > 1.5) {
            const float2 d = float2(1.0 / n, 1.0 / (n + 1.0));
            const float4 s = gStreetWater.SampleLevel(gSamplerClamp, p * d, 0.0);
            const float up = P.z - (s.x - max(s.y, 0.0)); // over the ground the water knows
            // (a bridge over the street it is about: nothing known; a street under what it is about: under a roof)
            o.on = saturate((e - 1.5) * 0.1) * saturate((1.6 - up) * 2.5);
            const float under = saturate((-up - 1.0) * 2.0);
            o.roof = max(under, s.w * (1.0 - saturate(s.y * 200.0)));
            // thin: as deep as the cell says; from 2 cm on by the ground's own shape, so it ends sharp at a kerb
            const float cut = saturate((s.y - 0.02) * 30.0);
            o.depth = max(lerp(s.y, min(s.x - P.z, s.y + 0.15), cut), 0.0) * (1.0 - under);
            o.foam = s.z * saturate(o.depth * 400.0);
            [branch] if (o.depth > 0.0004 && foot < 0.6) {
                const float2 a = (p + float2(1.0, 0.0)) * d, b = (p - float2(1.0, 0.0)) * d;
                const float2 c = (p + float2(0.0, 1.0)) * d, f = (p - float2(0.0, 1.0)) * d;
                const float2 hi = float2(gStreetWater.SampleLevel(gSamplerClamp, a, 0.0).x, gStreetWater.SampleLevel(gSamplerClamp, c, 0.0).x);
                const float2 lo = float2(gStreetWater.SampleLevel(gSamplerClamp, b, 0.0).x, gStreetWater.SampleLevel(gSamplerClamp, f, 0.0).x);
                o.slope = (hi - lo) / (2.0 * m.z);
                o.even = StreetEven(hi, lo, s.x, o.slope);
                o.slope = o.even * clamp(o.slope, -0.25, 0.25) * saturate(1.0 - foot * 1.7);
            }
        }
    }
    return o;
}
// The film running down a street: two sets of streaks carried along by the flow, one fading out while the other comes in.
// (Manning's formula on asphalt: 2 mm deep it creeps, 4 cm deep it runs at 0.7 m/s down 1 in 100)
float2 StreetFlow(float2 P, float2 slope, float depth, float t) {
    const float g = length(slope);
    const float2 v = -slope / max(g, 1e-4) * min(pow(clamp(depth, 0.0005, 0.2), 0.6667) * sqrt(g) * 62.5, 2.0); // m/s
    const float a = frac(t * 0.5), b = frac(t * 0.5 + 0.5);
    const float2 pa = (P - v * a * 2.0) * 3.1, pb = (P - v * b * 2.0) * 3.1 + 17.3;
    const float2 na = float2(WetNoise(pa), WetNoise(pa.yx + 5.1)) - 0.5, nb = float2(WetNoise(pb), WetNoise(pb.yx + 5.1)) - 0.5;
    return lerp(na, nb, abs(2.0 * a - 1.0)) * saturate((g - 0.004) * 60.0);
}
)"
