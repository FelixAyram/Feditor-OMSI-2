// Vectors of what moves by itself, and where the history is worth less (dx12/o3d/temporal.cpp).
R"(
cbuffer C : register(b0) {
    float4x4 cur, was; // local -> clip space, now (with the frame's jitter) and in the picture before (without)
    float4 k0;         // xy = the jitter in clip space
    float4 k1;         // wind x, y (of a tree: as it is in the tree's own space); the sway's clock now and then
    float4 k2;         // a tree: how many m one of its units is down the wind, its place x, y; w = 1: it sways
};
Texture2D<float> tDepth : register(t0);
Texture2D tSolid : register(t1);
Texture2D tScene : register(t2);
struct VO { float4 pos : SV_Position; float4 now : TEXCOORD0; float4 was : TEXCOORD1; };

// The same sway as vs_core's (o3d/internal.hpp)
float3 Sway(float3 lp, float t) {
    const float wspd = sqrt(k1.x * k1.x + k1.y * k1.y);
    const float h = saturate(lp.z);
    const float ph = k2.y * 0.031 + k2.z * 0.017 + lp.x * 0.7 + lp.y * 0.4;
    const float gust = 0.65 + 0.35 * sin(t * 0.23 + k2.y * 0.011);
    const float sway = sin(t * 1.7 + ph) + 0.4 * sin(t * 3.9 + ph * 1.7);
    const float disp_m = 0.10 * wspd * gust * sway * h * h;
    lp.xy += (k1.xy / wspd) * (disp_m / max(k2.x, 1e-3));
    return lp;
}
VO VSObject(float3 lp : POSITION) {
    VO o;
    float3 a = lp, b = lp;
    if (k2.w > 0.5) {
        a = Sway(lp, k1.z);
        b = Sway(lp, k1.w);
    }
    o.pos = o.now = mul(float4(a, 1.0), cur);
    o.was = mul(float4(b, 1.0), was);
    return o;
}
// Only where this surface is the one in the picture: the depth says so, holes of the textures included.
float2 PSObject(VO i) : SV_Target {
    const float z = tDepth.Load(int3(i.pos.xy, 0));
    if (abs(z - i.pos.z) > 1e-3 * i.pos.z || i.was.w <= 1e-4) discard;
    const float2 d = i.was.xy / i.was.w - (i.now.xy / i.now.w - k0.xy);
    return float2(d.x * 0.5, d.y * -0.5);
}

float4 VSWhole(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0, 0.0, 1.0);
}
// Rain, water and glows leave no depth: what they changed over the solid scene
float PSReactive(float4 pos : SV_Position) : SV_Target {
    const float3 d = abs(tScene.Load(int3(pos.xy, 0)).rgb - tSolid.Load(int3(pos.xy, 0)).rgb);
    return min(0.8, 3.0 * max(d.r, max(d.g, d.b)));
}
)"
