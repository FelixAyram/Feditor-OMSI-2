// The motion of every pixel out of the depth and how the camera moved (gfx/upscale.cpp, MotionPass). What moves by itself
// (vehicles, sway, water) is not in it. MS_DEPTH: the scene is multisampled, its first sample is read.
R"(
cbuffer C : register(b0) { row_major float4x4 toPrev; float4 k0; }; // k0.xy = 1 / drawn size
#ifdef MS_DEPTH
Texture2DMS<float> tDepth : register(t0);
#else
Texture2D<float> tDepth : register(t0);
#endif
float4 VSMain(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0, 0.0, 1.0);
}
// uv of this pixel's surface in the picture before, minus its uv now (times the drawn size: pixels)
float2 PSMotion(float4 pos : SV_Position) : SV_Target {
    const float2 uv = pos.xy * k0.xy;
#ifdef MS_DEPTH
    const float z = tDepth.Load(int2(pos.xy), 0);
#else
    const float z = tDepth.Load(int3(pos.xy, 0));
#endif
    const float4 p = mul(float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, z, 1.0), toPrev);
    if (p.w <= 1e-6) return float2(0.0, 0.0); // (it was behind the camera)
    const float2 was = float2(p.x / p.w * 0.5 + 0.5, 0.5 - p.y / p.w * 0.5);
    return was - uv;
}
)"
