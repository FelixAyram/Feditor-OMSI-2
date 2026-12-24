// Shading of the material maps (surface_maps.cpp), a piece of both scene shaders in internal.hpp: it is pulled in
// between two of their string literals, so both copies use the very same code.
R"(
// ---- Material maps beside the texture: _nn, _height, _orm ... ------------------------------------------------------
// gPointSample below zero = -(flags): 1 maps bound, 2 height, bits 2-6 strength of the normals x 12, 7-10 depth of the
// relief in 1/1024 of the texture, 11-13 its level (0..7). t6 = normal xy, height, roughness; t7 = occlusion, metal.
struct MapSurf {
    float3 N;  // with the relief
    float3 V;
    float3 F0; // reflectance seen straight on
    float3 E;  // share of an even sky it mirrors: what is left goes to the diffuse
    float nv, a2, ao, rough, metal;
};
MapSurf MapNone(float3 N) {
    MapSurf s = (MapSurf)0;
    s.N = N;
    s.ao = 1.0;
    return s;
}
// How the texture coordinates grow over the surface, per metre: T along u, B along v. Divided by the determinant, so it
// is the same whichever way the picture is mirrored, the triangle wound or the screen flipped.
void UvFrame(float3 N, float3 dp1, float3 dp2, float2 dx, float2 dy, out float3 T, out float3 B) {
    const float3 r1 = cross(dp2, N), r2 = cross(N, dp1);
    const float det = dot(dp1, r1);
    const float k = abs(det) > 1e-20 ? 1.0 / det : 0.0;
    T = (r1 * dx.x + r2 * dy.x) * k;
    B = (r1 * dx.y + r2 * dy.y) * k;
}
// Parallax occlusion over the height map: the sight line goes down through the relief until it meets it. Near only.
float2 MapParallax(int bits, float2 uv, float2 dx, float2 dy, float3 N, float3 T, float3 B, float3 rel, float viewZ) {
    const float lv = (float)((bits >> 11) & 7);
    const float fade = saturate((20.0 - viewZ) / 9.0);
    float2 outUv = uv;
    [branch] if (fade > 0.0 && lv > 0.5) {
        const float3 V = normalize(-rel);
        // as deep as the normals say (a share of the texture's width in metres), 3 mm a level at most
        const float rep = sqrt(max(max(dot(T, T), dot(B, B)), 1e-8));
        const float deep = min((float)((bits >> 7) & 15) / (1024.0 * rep), 0.003 * lv) * fade * smoothstep(0.10, 0.45, abs(dot(N, V)));
        const float2 total = float2(dot(V, T), dot(V, B)) * (deep / max(abs(dot(N, V)), 0.25));
        float tw, th, tl;
        gDetailNormal.GetDimensions(0, tw, th, tl);
        const float2 sz = float2(tw, th);
        const float2 a = dx * sz, b = dy * sz;
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float len = length(total * sz) * exp2(-lod); // texels it slides over
        [branch] if (len > 0.5) {
            const int n = (int)clamp(ceil(len), 4.0, 14.0);
            float2 p = uv;
            float prevGap = 0.0;
            [loop] for (int i = 0; i <= n; ++i) {
                const float t = (float)i / (float)n;
                p = uv - total * (t - 0.5);
                const float gap = 1.0 - gDetailNormal.SampleLevel(gSampler, p, lod).z - t;
                if (gap <= 0.0) {
                    const float k = i > 0 ? saturate(-gap / max(prevGap - gap, 1e-4)) : 0.0;
                    p += total * (k / (float)n);
                    break;
                }
                prevGap = gap;
            }
            outUv = p;
        }
    }
    return outUv;
}
MapSurf MapRead(int bits, float2 uv, float2 dx, float2 dy, float3 N, float3 T, float3 B, float3 rel) {
    MapSurf s = MapNone(N);
    const float4 ma = gDetailNormal.SampleGrad(gSampler, uv, dx, dy);
    const float2 mb = gOpacityMap.SampleGrad(gSampler, uv, dx, dy).xy;
    const float2 t = (ma.xy * 255.0 - 128.0) / 127.0;
    const float k = (float)((bits >> 2) & 31) / 12.0;
    const float im = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
    s.N = normalize((T * t.x + B * t.y) * (im * k) + N * max(sqrt(saturate(1.0 - dot(t, t))), 0.1));
    s.V = normalize(-rel);
    s.nv = max(abs(dot(s.N, s.V)), 0.03);
    s.rough = clamp(ma.w, 0.045, 1.0);
    s.ao = mb.x;
    s.metal = mb.y;
    // specular anti-aliasing: what the normal turns within the pixel widens the highlight instead of sparkling
    const float3 nx = ddx(s.N), ny = ddy(s.N);
    const float a = s.rough * s.rough;
    s.a2 = saturate(a * a + min(0.5 * (dot(nx, nx) + dot(ny, ny)), 0.25));
    return s;
}
// The light is shared out: what the surface mirrors is not there for its colour. Returns the diffuse colour.
float3 MapBase(inout MapSurf s, float3 base) {
    s.F0 = lerp(float3(0.04, 0.04, 0.04), base, s.metal);
    // integral of the lobe over an even sky (Karis' fit)
    const float4 r = s.rough * float4(-1.0, -0.0275, -0.572, 0.022) + float4(1.0, 0.0425, 1.04, -0.04);
    const float a004 = min(r.x * r.x, exp2(-9.28 * s.nv)) * r.x + r.y;
    s.E = saturate(s.F0 * (-1.04 * a004 + r.z) + (1.04 * a004 + r.w));
    return base * (1.0 - s.metal) * (1.0 - s.E);
}
// GGX with the height-correlated Smith term. (x pi: the diffuse of this renderer leaves its 1 / pi out)
float3 MapSpec(MapSurf s, float3 L) {
    const float nl = saturate(dot(s.N, L));
    const float3 H = normalize(L + s.V + 1e-5);
    const float nh = saturate(dot(s.N, H)), f = 1.0 - saturate(dot(s.V, H));
    const float q = (nh * s.a2 - nh) * nh + 1.0;
    const float vis = 0.5 / max(lerp(2.0 * nl * s.nv, nl + s.nv, sqrt(s.a2)), 1e-3);
    return (s.F0 + (1.0 - s.F0) * (f * f * f * f * f)) * min(s.a2 / max(q * q, 1e-6) * vis * nl, 6.0);
}
// The sky and the ground in it: the horizon line blurs with the roughness, the hollows see less.
float3 MapSky(MapSurf s) {
    const float3 R = reflect(-s.V, s.N);
    const float up = lerp(smoothstep(-0.08, 0.10, R.z), saturate(R.z * 0.5 + 0.5), s.rough);
    const float3 sky = lerp(float3(0.62, 0.68, 0.76), float3(0.38, 0.48, 0.64), saturate(R.z));
    const float so = saturate(pow(max(s.nv + s.ao, 1e-3), exp2(-16.0 * s.rough - 1.0)) - 1.0 + s.ao);
    return lerp(float3(0.22, 0.17, 0.13), sky, up) * s.E * so * max(gAmbientScale, 0.12);
}
)"
