// The shape of walls and streets read out of their pictures (relief_finder.hpp), t6 = R grain allowed, G light in the
// hollows, B height, A glass. Put into both scene shaders with window_hlsl.inc. Near only: from 32 m on it is flat.
//   ReliefWalk: the sight line down to the surface, the texture coordinate it meets
//   ReliefSun: what of the sun reaches that place; ReliefSlope: how the surface leans there (metres a metre)
R"(
static const float kReliefDeep = 0.1275; // relief_finder.hpp kReliefMapDepth
float ReliefNear(float viewZ) { return saturate((32.0 - viewZ) / 12.0); }
float ReliefLod(float2 dx, float2 dy) {
    float tw, th, tl;
    gDetailNormal.GetDimensions(0, tw, th, tl);
    const float2 a = dx * float2(tw, th), b = dy * float2(tw, th);
    return max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
}
float2 ReliefWalk(float2 uv, float2 dx, float2 dy, float3 N, float3 T, float3 B, float3 rel, float viewZ, float k) {
    const float3 V = normalize(-rel);
    const float nv = abs(dot(N, V));
    const float2 total = float2(dot(V, T), dot(V, B)) * (kReliefDeep * k * ReliefNear(viewZ) * smoothstep(0.03, 0.22, nv) / max(nv, 0.2));
    float tw, th, tl;
    gDetailNormal.GetDimensions(0, tw, th, tl);
    const float lod = ReliefLod(dx, dy), len = length(total * float2(tw, th)) * exp2(-lod);
    float2 outUv = uv;
    [branch] if (len > 0.4) {
        const int n = (int)clamp(ceil(len * 1.2), 5.0, 30.0);
        float2 p = uv;
        float gap0 = 0.0;
        [loop] for (int i = 0; i <= n; ++i) {
            const float t = (float)i / (float)n;
            p = uv - total * t;
            const float gap = 1.0 - gDetailNormal.SampleLevel(gSampler, p, lod).b - t;
            if (gap <= 0.002) {
                p += total * ((i > 0 ? saturate(-gap / max(gap0 - gap, 1e-4)) : 0.0) / (float)n);
                break;
            }
            gap0 = gap;
        }
        outUv = p;
    }
    return outUv;
}
float ReliefSun(float2 uv, float2 dx, float2 dy, float3 N, float3 T, float3 B, float3 L, float viewZ, float k) {
    const float nl = dot(N, L), fade = ReliefNear(viewZ);
    float open_ = 1.0;
    [branch] if (fade > 0.0 && nl > 0.02) {
        const float lod = ReliefLod(dx, dy), h0 = gDetailNormal.SampleLevel(gSampler, uv, lod).b;
        const float2 up = float2(dot(L, T), dot(L, B)) * (kReliefDeep * k * (1.0 - h0) / max(nl, 0.12));
        [unroll] for (int i = 1; i <= 10; ++i) {
            const float t = (i - 0.5) / 10.0;
            const float over = (gDetailNormal.SampleLevel(gSampler, uv + up * t, lod).b - lerp(h0, 1.0, t)) * kReliefDeep; // metres
            open_ = min(open_, 1.0 - saturate((over - 0.0007) / 0.004));
        }
        open_ = lerp(1.0, open_, fade * 0.92);
    }
    return open_;
}
float3 ReliefSlope(float2 uv, float2 dx, float2 dy, float3 T, float3 B, float viewZ, float k) {
    float tw, th, tl;
    gDetailNormal.GetDimensions(0, tw, th, tl);
    const float lod = ReliefLod(dx, dy);
    const float2 e = exp2(lod) / float2(tw, th);
    const float hu = gDetailNormal.SampleLevel(gSampler, uv + float2(e.x, 0.0), lod).b - gDetailNormal.SampleLevel(gSampler, uv - float2(e.x, 0.0), lod).b;
    const float hv = gDetailNormal.SampleLevel(gSampler, uv + float2(0.0, e.y), lod).b - gDetailNormal.SampleLevel(gSampler, uv - float2(0.0, e.y), lod).b;
    const float3 g = (T * (hu / (2.0 * e.x)) + B * (hv / (2.0 * e.y))) * (kReliefDeep * k * ReliefNear(viewZ));
    return g * min(1.0, 1.4 / max(length(g), 1e-4));
}
)"
