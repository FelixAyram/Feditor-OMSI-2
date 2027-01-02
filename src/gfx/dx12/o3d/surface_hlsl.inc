// Shading of the material maps (surface_maps.cpp), a piece of both scene shaders in internal.hpp: it is pulled in
// between two of their string literals, so both copies use the very same code.
// ---- Material maps beside the texture: _nn, _height, _orm ... ------------------------------------------------------
// gPointSample below zero = -(flags): 1 maps bound, 2 height, bits 2-6 strength of the normals x 12, 7-10 depth of the
// relief in 1/1024 of the texture, 11-13 its level (0..7), 15-18 how deep it may be (MapDeepest). t6 = normal xy, height, roughness; t7 = occlusion, metal.
R"(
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
)"
// How the texture coordinates grow over the surface, per metre: T along u, B along v. Divided by the determinant, so it
// is the same whichever way the picture is mirrored, the triangle wound or the screen flipped.
R"(
void UvFrame(float3 N, float3 dp1, float3 dp2, float2 dx, float2 dy, out float3 T, out float3 B) {
    const float3 r1 = cross(dp2, N), r2 = cross(N, dp1);
    const float det = dot(dp1, r1);
    const float k = abs(det) > 1e-20 ? 1.0 / det : 0.0;
    T = (r1 * dx.x + r2 * dy.x) * k;
    B = (r1 * dx.y + r2 * dy.y) * k;
}
//@windows
// Metres the relief goes down at most: as deep as that kind of surface is (bits 15-18, in 4 mm, at level 3), else 3 mm a level
float MapDeepest(int bits, float lv) { return (bits >> 15) != 0 ? (float)((bits >> 15) & 15) * 0.00133 * lv : 0.003 * lv; }
// Parallax occlusion over the height map: the sight line goes down through the relief until it meets it. Near only.
float2 MapParallax(int bits, float2 uv, float2 dx, float2 dy, float3 N, float3 T, float3 B, float3 rel, float viewZ) {
    const float lv = (float)((bits >> 11) & 7);
    const float fade = saturate((20.0 - viewZ) / 9.0);
    float2 outUv = uv;
    [branch] if (fade > 0.0 && lv > 0.5) {
        const float3 V = normalize(-rel);
        // as deep as the normals say (a share of the texture's width in metres), MapDeepest at most
        const float rep = sqrt(max(max(dot(T, T), dot(B, B)), 1e-8));
        const float deep = min((float)((bits >> 7) & 15) / (1024.0 * rep), MapDeepest(bits, lv)) * fade * smoothstep(0.10, 0.45, abs(dot(N, V)));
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
// The relief's own shadow: from the point seen towards the sun, up through the height map. 1 = the sun reaches it.
float MapShadow(int bits, float2 uv, float2 dx, float2 dy, float3 N, float3 T, float3 B, float3 L, float viewZ) {
    const float lv = (float)((bits >> 11) & 7), fade = saturate((20.0 - viewZ) / 9.0);
    const float nl = dot(N, L);
    float open_ = 1.0;
    [branch] if (fade > 0.0 && lv > 0.5 && nl > 0.02) {
        const float rep = sqrt(max(max(dot(T, T), dot(B, B)), 1e-8));
        const float deep = min((float)((bits >> 7) & 15) / (1024.0 * rep), MapDeepest(bits, lv));
        const float2 total = float2(dot(L, T), dot(L, B)) * (deep / max(nl, 0.18)); // from the bottom to the top
        float tw, th, tl;
        gDetailNormal.GetDimensions(0, tw, th, tl);
        const float2 a = dx * float2(tw, th), b = dy * float2(tw, th);
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float h0 = gDetailNormal.SampleLevel(gSampler, uv, lod).z;
        [unroll] for (int i = 1; i <= 8; ++i) {
            const float t = (float)i / 8.0;
            const float over = gDetailNormal.SampleLevel(gSampler, uv + total * ((1.0 - h0) * t), lod).z - lerp(h0, 1.0, t);
            open_ = min(open_, 1.0 - saturate((over - 0.02) * 7.0) * (1.0 - 0.6 * t)); // (softer the farther off it is)
        }
        open_ = lerp(1.0, open_, fade * 0.85);
    }
    return open_;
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
// ---- What the other vehicles mirror (AI traffic, parked cars: bit 23 of gOpacityMapOn) -------------------------------
// As much as each texel's material says: OMSI's cars are one [matl_alpha] 2 material with a [matl_transmap], paint,
// rubber, chrome and panes in one texture whose alpha is the share it mirrors (VW_Golf_2: paint 13 of 255, chrome and
// panes 115, rubber 0). Taken whole for a pane, a car's body mirrored the street like chrome.
// VehEnv: k = of OMSI's sphere map (far off, or with the live reflections switched off), live = of the live picture,
// tint = a pane darkens what is behind it, spread = how rough it is (rad), coat = lacquer: the sun shines on it.
// VehicleEnv: N, Nf = the surface's normal, turned to the eye and as it is; e = from the eye to it; mask = the texture's
// own alpha, masked: that alpha says how much it mirrors, else [matl_envmap]'s factor does.
//  - a factor of 1 with no mask, or a mask in a texture without an alpha channel, says nothing: a plain lacquer
//  - one factor for a whole part is meant for OMSI's pale sphere map: past a lacquer's share it counts for less, and
//    what is all but black there is mostly rubber and plastic (dull)
//  - by night there is little to mirror: the lamps and the lit windows, faintly
// (comments stay out of the literals here: MSVC takes 65535 bytes for a whole string, and kShaderSource is close)
R"(
struct VehEnv {
    float k, live, tint, spread, coat;
};
VehEnv VehicleEnv(float3 N, float3 Nf, float3 e, float4 tex, float mask, bool masked) {
    VehEnv o = (VehEnv)0;
    const float fg = 1.0 - saturate(abs(dot(N, e)));
    const float f3 = fg * fg * fg, f5 = f3 * fg * fg;
    const float factor = saturate(gEnvStrength);
    const float pane = (gAlphaMode > 1.5 && gAlphaMode < 2.5) ? 1.0 - smoothstep(0.90, 0.985, tex.a) : 0.0;
    const bool unsaid = masked ? mask > 0.998 : factor > 0.99;
    const float s = unsaid ? 0.045 : masked ? saturate(mask) : factor > 0.15 ? 0.15 + (factor - 0.15) * 0.35 : factor;
    o.coat = saturate(s * 25.0) * (1.0 - pane);
    const float dull = masked ? 1.0 : lerp(0.45, 1.0, smoothstep(0.03, 0.14, max(tex.r, max(tex.g, tex.b))));
    const float paint = (s + saturate(s * 25.0) * (0.03 + 0.42 * f5 * (1.0 - s))) * dull;
    const float outer = saturate(dot(Nf, -e) * 6.0);
    const float said = masked ? saturate(0.4 + 1.6 * mask) : saturate(0.4 + 0.8 * factor);
    const float glass = (lerp(0.10, 0.36, outer) + 1.15 * f3 * lerp(0.3, 1.0, outer)) * said;
    o.live = saturate(lerp(paint, glass, pane) * gMirCfg2.z * 0.625 * lerp(1.0, 0.4, saturate(gNightBlend)));
    o.k = lerp(min(paint, 0.6), masked ? saturate(mask) : factor, pane) * saturate(gAmbientScale + 0.05);
    o.tint = outer * 0.55 * pane;
    o.spread = pane > 0.5 ? 0.0 : lerp(0.016, 0.007, saturate((s - 0.15) * 5.0));
    return o;
}
)"
