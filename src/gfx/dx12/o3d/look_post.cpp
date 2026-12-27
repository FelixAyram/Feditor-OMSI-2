#include "gfx/dx12/o3d/look_post.hpp"
#include "gfx/dx12/shader_cache.hpp"

#include "omsi/logger.hpp"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace omsi::gfx::dx12 {
namespace {

const char* const kLookHlsl = R"(
cbuffer C : register(b0) { float4 k0; float4 k1; float4 k2; float4 k3; float4 k4; float4 k5; float4 k6; };
Texture2D tA : register(t0);
#ifdef MS_DEPTH
Texture2DMS<float> tDepthMs : register(t1);
#else
Texture2D tB : register(t1);
#endif
Texture2D tC : register(t2);
SamplerState sL : register(s0);
SamplerState sP : register(s1);
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VO VSMain(uint id : SV_VertexID) {
    VO o;
    o.uv = float2(id == 1 ? 2.0 : 0.0, id == 2 ? 2.0 : 0.0);
    o.pos = float4(o.uv.x * 2.0 - 1.0, 1.0 - o.uv.y * 2.0, 0.0, 1.0);
    return o;
}
float Ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
// uv = 0..1 over what is drawn, which may be a corner of tA and tB (k5, k6: its size, then the last place inside it)
float4 At(SamplerState s, float2 uv) { return tA.SampleLevel(s, min(uv * k5.xy, k5.zw), 0); }
#ifndef MS_DEPTH
float4 Bt(SamplerState s, float2 uv) { return tB.SampleLevel(s, min(uv * k6.xy, k6.zw), 0); }
#endif

#ifdef MS_DEPTH
// k0.xy = depth size / target size, k0.z k0.w = inv(view z) as z * k0.z + k0.w
float PSLinZMs(VO i) : SV_Target {
    const float z = tDepthMs.Load(int2(i.pos.xy * k0.xy), 0);
    return z <= 0.0 ? 1e5 : min(1e5, 1.0 / max(1e-6, z * k0.z + k0.w));
}
#else
float PSLinZ(VO i) : SV_Target {
    const float z = tB.Load(int3(i.pos.xy * k0.xy, 0)).r;
    return z <= 0.0 ? 1e5 : min(1e5, 1.0 / max(1e-6, z * k0.z + k0.w));
}

// FXAA (Lottes' short form with an edge walk): k0.xy = 1 / size
float4 PSFxaa(VO i) : SV_Target {
    const float2 px = k0.xy;
    const float3 cM = At(sP, i.uv).rgb;
    const float lM = Luma(cM);
    const float lN = Luma(At(sP, i.uv + float2(0, -px.y)).rgb), lS = Luma(At(sP, i.uv + float2(0, px.y)).rgb);
    const float lW = Luma(At(sP, i.uv + float2(-px.x, 0)).rgb), lE = Luma(At(sP, i.uv + float2(px.x, 0)).rgb);
    const float hi = max(lM, max(max(lN, lS), max(lW, lE))), lo = min(lM, min(min(lN, lS), min(lW, lE)));
    const float range = hi - lo;
    if (range < max(0.035, hi * 0.11)) return float4(cM, 1.0);
    const float lNW = Luma(At(sP, i.uv + float2(-px.x, -px.y)).rgb), lNE = Luma(At(sP, i.uv + float2(px.x, -px.y)).rgb);
    const float lSW = Luma(At(sP, i.uv + float2(-px.x, px.y)).rgb), lSE = Luma(At(sP, i.uv + float2(px.x, px.y)).rgb);
    const float eh = abs(lNW - 2.0 * lN + lNE) + 2.0 * abs(lW - 2.0 * lM + lE) + abs(lSW - 2.0 * lS + lSE);
    const float ev = abs(lNW - 2.0 * lW + lSW) + 2.0 * abs(lN - 2.0 * lM + lS) + abs(lNE - 2.0 * lE + lSE);
    const bool horz = eh >= ev;
    const float l1 = horz ? lN : lW, l2 = horz ? lS : lE;
    const float g1 = abs(l1 - lM), g2 = abs(l2 - lM);
    float2 across = horz ? float2(0, px.y) : float2(px.x, 0);
    const float2 along = horz ? float2(px.x, 0) : float2(0, px.y);
    if (g1 >= g2) across = -across;
    const float lEdge = 0.5 * ((g1 >= g2 ? l1 : l2) + lM), gS = 0.25 * max(g1, g2);
    const float2 base = i.uv + across * 0.5;
    float dA = 0.0, dB = 0.0, eA = 0.0, eB = 0.0;
    bool doneA = false, doneB = false;
    float dist = 1.0;
    [unroll] for (int s = 0; s < 8; ++s) {
        if (!doneA) { dA = dist; eA = Luma(At(sL, base - along * dist).rgb) - lEdge; doneA = abs(eA) >= gS; }
        if (!doneB) { dB = dist; eB = Luma(At(sL, base + along * dist).rgb) - lEdge; doneB = abs(eB) >= gS; }
        dist += s < 3 ? 1.0 : 2.5;
    }
    const float dMin = min(dA, dB), eMin = dA < dB ? eA : eB;
    float off = ((eMin < 0.0) != (lM - lEdge < 0.0)) ? 0.5 - dMin / (dA + dB) : 0.0;
    const float avg = (2.0 * (lN + lS + lW + lE) + lNW + lNE + lSW + lSE) / 12.0;
    float sub = saturate(abs(avg - lM) / range);
    sub = (3.0 - 2.0 * sub) * sub * sub;
    off = max(off, sub * sub * 0.6);
    return float4(At(sL, i.uv + across * off).rgb, 1.0);
}

// Contact shadows. tA = linear depth (half size). k0.xy = tan of the half view, k0.zw = 1 / size,
// k1.x = radius (m), k1.y = pixels per metre at 1 m, k1.z = fade start (m), k1.w = fade end
float3 ViewPos(float2 uv, float z) { return float3((uv.x * 2.0 - 1.0) * k0.x * z, (1.0 - uv.y * 2.0) * k0.y * z, z); }
float PSAo(VO i) : SV_Target {
    const float z = At(sP, i.uv).r;
    if (z > k1.w) return 1.0;
    const float3 p = ViewPos(i.uv, z);
    const float zl = At(sP, i.uv - float2(k0.z, 0)).r, zr = At(sP, i.uv + float2(k0.z, 0)).r;
    const float zu = At(sP, i.uv - float2(0, k0.w)).r, zd = At(sP, i.uv + float2(0, k0.w)).r;
    const float3 dx = abs(zl - z) < abs(zr - z) ? p - ViewPos(i.uv - float2(k0.z, 0), zl) : ViewPos(i.uv + float2(k0.z, 0), zr) - p;
    const float3 dy = abs(zu - z) < abs(zd - z) ? p - ViewPos(i.uv - float2(0, k0.w), zu) : ViewPos(i.uv + float2(0, k0.w), zd) - p;
    float3 n = normalize(cross(dx, dy));
    if (dot(n, p) > 0.0) n = -n;
    // A wider reach from afar, else it is under a pixel; a hand's width in a cab, where a metre reaches from the
    // dashboard to everything around it. Up close the reach is what the pixels looked at really cover: with the
    // metre kept and only the pixels cut short, every sample counted as touching and the cab was full of smudges.
    const float want = k1.x * clamp(z / 40.0, 1.0, 3.0) * lerp(0.28, 1.0, smoothstep(1.0, 7.0, z));
    const float rpx = min(want * k1.y / z, 80.0);
    if (rpx < 1.0) return 1.0;
    const float radius = rpx * z / k1.y;
    const float a0 = Ign(i.pos.xy) * 6.2831853;
    const float bias = 0.012 * saturate(radius) + z * 0.0022;
    float occ = 0.0;
    float sa, ca;
    sincos(a0, sa, ca);
    [unroll] for (int s = 0; s < 12; ++s) {
        const float t = (s + 0.5) / 12.0, a = t * 6.2831853 * 5.0; // (constants: only their turn by a0 is worked out)
        const float2 uv = i.uv + float2(cos(a) * ca - sin(a) * sa, sin(a) * ca + cos(a) * sa) * (t * rpx) * k0.zw;
        const float3 v = ViewPos(uv, At(sP, uv).r) - p;
        const float vv = dot(v, v), vn = dot(v, n) - bias;
        const float f = max(radius * radius - vv, 0.0);
        occ += f * f * f * max(vn / (vv + 0.02), 0.0);
    }
    const float r2 = radius * radius;
    occ *= 5.0 * radius / (r2 * r2 * r2 * 12.0);
    // A second, wide ring (3 m) with the vehicles in view from outside: the road under a bus is shut in from above by
    // a floor that starts a metre away, the wheel wells by the whole side. Darkest where the gap is smallest.
    const float wideK = smoothstep(3.5, 8.0, z) * (1.0 - smoothstep(45.0, 70.0, z));
    if (wideK > 0.0) {
        const float wr = 3.0, wpx = min(wr * k1.y / z, 170.0), rr = wpx * z / k1.y;
        float o2 = 0.0;
        [unroll] for (int j = 0; j < 8; ++j) {
            const float t = (j + 0.6) / 8.0, a = t * 6.2831853 * 3.0;
            const float2 uv = i.uv + float2(cos(a) * ca - sin(a) * sa, sin(a) * ca + cos(a) * sa) * (t * wpx) * k0.zw;
            const float3 v = ViewPos(uv, At(sP, uv).r) - p;
            const float vv = dot(v, v), vn = dot(v, n) - 0.10 - z * 0.004;
            const float f = saturate(1.0 - vv / (rr * rr));
            o2 += f * f * saturate(vn / sqrt(vv + 0.04));
        }
        occ += o2 * 0.16 * wideK;
    }
    const float ao = max(0.0, 1.0 - occ);
    return lerp(ao, 1.0, saturate((z - k1.z) / (k1.w - k1.z)));
}
// depth-aware blur: tA = ao, tB = linear depth, k0.xy = step, k0.z = where the shadows have faded out (m)
float PSAoBlur(VO i) : SV_Target {
    const float z = Bt(sP, i.uv).r;
    if (z > k0.z) return 1.0;
    float sum = 0.0, w = 0.0;
    [unroll] for (int s = -4; s <= 4; ++s) {
        const float2 uv = i.uv + k0.xy * s;
        const float zz = Bt(sP, uv).r;
        const float ww = exp(-s * s * 0.10) * saturate(1.0 - abs(zz - z) / (0.03 + z * 0.035)) + 1e-4;
        sum += At(sP, uv).r * ww;
        w += ww;
    }
    return sum / w;
}

// Bloom: k0.xy = 1 / source size, k0.z = threshold
float3 Tap4(float2 uv, float2 o) {
    return 0.25 * (At(sL, uv + float2(-o.x, -o.y)).rgb + At(sL, uv + float2(o.x, -o.y)).rgb +
                   At(sL, uv + float2(-o.x, o.y)).rgb + At(sL, uv + float2(o.x, o.y)).rgb);
}
float4 PSPrefilter(VO i) : SV_Target {
    const float3 c = Tap4(i.uv, k0.xy);
    const float l = max(c.r, max(c.g, c.b));
    return float4(c * smoothstep(k0.z, 1.0, l), 1.0);
}
float4 PSDown(VO i) : SV_Target { return float4(0.5 * Tap4(i.uv, k0.xy) + 0.5 * Tap4(i.uv, k0.xy * 2.0), 1.0); }
float4 PSUp(VO i) : SV_Target { return float4(0.5 * Tap4(i.uv, k0.xy) + 0.5 * Tap4(i.uv, k0.xy * 1.8), 1.0); }

// tA = scene, tB = ao, tC = bloom
// k0 = 1 / scene size, exposure, contrast; k1 = saturation, warmth, lift, vignette;
// k2 = sharpen, bloom, ao, noise seed; k3.xy = ao size, k3.z = supersampled (0 / 1), k3.w = dither amount
#ifdef FSR1
float3 Rcas(float2 pos, float amount);
#endif
float3 AoOver(float3 c, float2 uv, float amount) { // bright pixels (lamps, sky mirrored in glass) keep their light
    return c * lerp(1.0, Bt(sL, uv).r, amount * (1.0 - 0.55 * smoothstep(0.75, 1.0, Luma(c))));
}
float3 Grade(VO i) {
    float3 c;
#ifndef LITE
    if (k3.z > 0.5) c = Tap4(i.uv, k0.xy * 0.5); // over the window's size: every source pixel counts
    else
#endif
        c = At(sL, i.uv).rgb;
#ifdef FSR1 // (the scene comes enlarged already: k4.zw = its size)
    if (k2.x > 0.001) c = Rcas(i.pos.xy, k2.x);
#else
    if (k2.x > 0.001) {
        // contrast-adaptive: no halos on edges that are strong already
        const float3 n = At(sL, i.uv + float2(0, -k0.y)).rgb, s = At(sL, i.uv + float2(0, k0.y)).rgb;
        const float3 w = At(sL, i.uv + float2(-k0.x, 0)).rgb, e = At(sL, i.uv + float2(k0.x, 0)).rgb;
        const float3 lo = min(c, min(min(n, s), min(w, e))), hi = max(c, max(max(n, s), max(w, e)));
        const float3 amp = sqrt(saturate(min(lo, 1.0 - hi) / max(hi, 1e-3)));
        const float3 wt = -amp * lerp(0.05, 0.2, k2.x);
        c = saturate((c + (n + s + w + e) * wt) / (1.0 + 4.0 * wt));
    }
#endif
#ifndef LITE
    if (k2.z > 0.001) c = AoOver(c, i.uv, k2.z);
    if (k2.y > 0.001) {
        const float3 b = tC.SampleLevel(sL, i.uv, 0).rgb * k2.y;
        c = 1.0 - (1.0 - saturate(c)) * (1.0 - saturate(b)); // screen: never burns out
    }
#endif
    c *= k0.z;
    const float l0 = Luma(c);
    c += k1.z * 0.30 * c * saturate(1.0 - l0 * 2.2) * saturate(1.0 - l0 * 2.2) * 3.0; // opens the shadows, black stays black
    c *= float3(1.0 + 0.10 * k1.y, 1.0 + 0.015 * k1.y, 1.0 - 0.11 * k1.y);
    const float l = Luma(c);
    c = lerp(l.xxx, c, k1.x);
    c = (c - 0.42) * k0.w + 0.42;
    // soft shoulder over 0.85
    c = max(c, 0.0);
    c = c < 0.85 ? c : 0.85 + 0.15 * (1.0 - exp(-(c - 0.85) / 0.15));
    const float2 q = i.uv - 0.5;
    c *= 1.0 - k1.w * smoothstep(0.18, 0.75, dot(q, q) * 1.6);
    return c;
}
// Colour blindness (k4.x = kind, k4.y = amount): what the eye loses is worked out (Machado et al. 2009, linear RGB)
// and moved to the channels it does see.
float3 ColorFilter(float3 c) {
    if (k4.x < 0.5) return c;
    const float3 lin = pow(saturate(c), 2.2);
    float3 o;
    if (k4.x > 3.5) {
        o = dot(lin, float3(0.2126, 0.7152, 0.0722)).xxx;
    } else {
        float3x3 m = float3x3(0.367322, 0.860646, -0.227968, 0.280085, 0.672501, 0.047413, -0.011820, 0.042940, 0.968881);
        if (k4.x > 2.5) m = float3x3(1.255528, -0.076749, -0.178779, -0.078411, 0.930809, 0.147602, 0.004733, 0.691367, 0.303900);
        else if (k4.x > 1.5) m = float3x3(0.152286, 1.052583, -0.204868, 0.114503, 0.786281, 0.099216, -0.003882, -0.048116, 1.051998);
        const float3 e = lin - saturate(mul(m, lin));
        o = k4.x > 2.5 ? lin + float3(e.r + 0.7 * e.b, e.g + 0.7 * e.b, 0.0) : lin + float3(0.0, 0.7 * e.r + e.g, 0.7 * e.r + e.b);
    }
    return lerp(c, pow(saturate(o), 1.0 / 2.2), k4.y);
}
float4 PSFinal(VO i) : SV_Target {
    const float n = Ign(i.pos.xy + k2.w) - 0.5;
#ifdef LITE
    return float4(Grade(i) + n * k3.w, 1.0);
#else
    return float4(ColorFilter(Grade(i)) + n * k3.w, 1.0);
#endif
}
// The contact shadows laid over the scene before it is enlarged out of several frames. k0.x = amount
float4 PSAoApply(VO i) : SV_Target { return float4(AoOver(tA.Load(int3(i.pos.xy, 0)).rgb, i.uv, k0.x), 1.0); }
float4 PSCopy(VO i) : SV_Target { return float4(tA.Load(int3(i.pos.xy, 0)).rgb + (Ign(i.pos.xy) - 0.5) / 255.0, 1.0); }
#endif
)";

// AMD's FSR 1 (third_party/fsr1: ffx_a.h, ffx_fsr1.h) between the two halves of what calls it here
const char* const kFsr1Head =
#include "gfx/dx12/o3d/fsr1_head_hlsl.inc"
    ;
const char* const kFsr1Tail =
#include "gfx/dx12/o3d/fsr1_tail_hlsl.inc"
    ;

// kLookHlsl with FSR 1 in it. Its two files are too long for a string of the compiler's: read beside the program, as SMAA is.
std::string look_with_fsr1() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    const std::filesystem::path dirs[] = {std::filesystem::path(buf).parent_path() / "third_party" / "fsr1", "third_party/fsr1",
                                          "../third_party/fsr1", "../../third_party/fsr1"};
    const auto read = [&](const char* name) {
        for (const auto& d : dirs) {
            std::ifstream in(d / name, std::ios::binary);
            if (in) return std::string(std::istreambuf_iterator<char>(in), {});
        }
        return std::string();
    };
    const std::string a = read("ffx_a.h"), f = read("ffx_fsr1.h");
    if (a.empty() || f.empty()) return {};
    return std::string("#define FSR1 1\n") + kLookHlsl + "\n#define A_GPU 1\n#define A_HLSL 1\n" + a +
           "\n#define FSR_EASU_F 1\n#define FSR_RCAS_F 1\n" + kFsr1Head + f + "\n" + kFsr1Tail;
}

constexpr float kClear[4] = {0.f, 0.f, 0.f, 0.f};

} // namespace

D3D12_CPU_DESCRIPTOR_HANDLE LookPost::rtv(UINT i) const {
    D3D12_CPU_DESCRIPTOR_HANDLE h = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(i) * rtv_inc_;
    return h;
}

D3D12_GPU_DESCRIPTOR_HANDLE LookPost::srv(UINT i) const {
    D3D12_GPU_DESCRIPTOR_HANDLE h = srv_heap_->GetGPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<UINT64>(i) * srv_inc_;
    return h;
}

void LookPost::to(ID3D12GraphicsCommandList* c, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) const {
    D3D12_RESOURCE_BARRIER x{};
    x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    x.Transition.pResource = r;
    x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    x.Transition.StateBefore = a;
    x.Transition.StateAfter = b;
    c->ResourceBarrier(1, &x);
}

bool LookPost::init(ID3D12Device* device) {
    device_ = device;
    D3D12_DESCRIPTOR_RANGE range[3]{};
    D3D12_ROOT_PARAMETER rp[4]{};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = 28;
    rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    for (UINT i = 0; i < 3; ++i) {
        range[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range[i].NumDescriptors = 1;
        range[i].BaseShaderRegister = i;
        rp[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rp[i + 1].DescriptorTable.NumDescriptorRanges = 1;
        rp[i + 1].DescriptorTable.pDescriptorRanges = &range[i];
        rp[i + 1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_STATIC_SAMPLER_DESC sm[2]{};
    for (UINT i = 0; i < 2; ++i) {
        sm[i].AddressU = sm[i].AddressV = sm[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sm[i].ShaderRegister = i;
        sm[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        sm[i].MaxLOD = D3D12_FLOAT32_MAX;
    }
    sm[0].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sm[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 4;
    rs.pParameters = rp;
    rs.NumStaticSamplers = 2;
    rs.pStaticSamplers = sm;
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()))))
        return false;

    const std::string fsr1 = look_with_fsr1();
    if (fsr1.empty()) omsi::log::warn("FSR 1: third_party/fsr1 is not beside the program, enlarging the simple way");
    auto compile = [](const char* text, const char* entry, const char* target, bool ms) -> ComPtr<ID3DBlob> {
        const D3D_SHADER_MACRO defs[] = {{"MS_DEPTH", "1"}, {nullptr, nullptr}};
        ComPtr<ID3DBlob> out, e;
        if (FAILED(shader_cache::compile(text, ms ? defs : nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &out, &e))) {
            omsi::log::warn(std::string("look pass ") + entry + ": " + (e ? static_cast<const char*>(e->GetBufferPointer()) : "?"));
            return {};
        }
        return out;
    };
    const auto vs = compile(kLookHlsl, "VSMain", "vs_5_0", false);
    if (!vs) return false;
    struct Def {
        const char* ps;
        DXGI_FORMAT fmt;
        int blend; // 0 none, 1 additive, 2 by the blend factor
        bool ms;
    };
    constexpr DXGI_FORMAT kRgba8 = DXGI_FORMAT_R8G8B8A8_UNORM, kHdr = DXGI_FORMAT_R11G11B10_FLOAT;
    const Def defs[kPsoCount] = {
        {"PSFxaa", kRgba8, 0, false},          {"PSLinZ", DXGI_FORMAT_R32_FLOAT, 0, false},
        {"PSLinZMs", DXGI_FORMAT_R32_FLOAT, 0, true}, {"PSAo", DXGI_FORMAT_R8_UNORM, 0, false},
        {"PSAoBlur", DXGI_FORMAT_R8_UNORM, 0, false}, {"PSPrefilter", kHdr, 0, false},
        {"PSDown", kHdr, 0, false},            {"PSUp", kHdr, 1, false},
        {"PSFinal", kRgba8, 0, false},         {"PSFinal", DXGI_FORMAT_R16G16B16A16_FLOAT, 2, false},
        {"PSCopy", kRgba8, 0, false},          {"PSAoApply", kRgba8, 0, false},
        {"PSFinal", kRgba8, 0, false},         {"PSEasu", kRgba8, 0, false},
        {"PSFinal", kRgba8, 0, false},
        {"PSFinal", DXGI_FORMAT_R16G16B16A16_FLOAT, 2, false},
    };
    const std::string lite = std::string("#define LITE 1\n") + kLookHlsl;
    for (UINT i = 0; i < kPsoCount; ++i) {
        const bool amd = i >= pEasu;
        if (amd && fsr1.empty()) continue;
        const auto ps = compile(amd ? fsr1.c_str() : i == pFinalLite ? lite.c_str() : kLookHlsl, defs[i].ps, "ps_5_0", defs[i].ms);
        if (!ps && amd) continue; // (its errors are in the log)
        if (!ps) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root_.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        auto& b = p.BlendState.RenderTarget[0];
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        if (defs[i].blend) {
            b.BlendEnable = TRUE;
            b.SrcBlend = b.SrcBlendAlpha = defs[i].blend == 1 ? D3D12_BLEND_ONE : D3D12_BLEND_BLEND_FACTOR;
            b.DestBlend = b.DestBlendAlpha = defs[i].blend == 1 ? D3D12_BLEND_ONE : D3D12_BLEND_INV_BLEND_FACTOR;
            b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = defs[i].fmt;
        p.SampleDesc.Count = 1;
        if (FAILED(device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(pso_[i].ReleaseAndGetAddressOf())))) {
            omsi::log::warn(std::string("look pass: pipeline failed ") + defs[i].ps);
            return false;
        }
    }
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.NumDescriptors = kTexCount;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(rtv_heap_.ReleaseAndGetAddressOf())))) return false;
    hd.NumDescriptors = kTexCount + 1 + kScenes;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(srv_heap_.ReleaseAndGetAddressOf())))) return false;
    rtv_inc_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    srv_inc_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    ready_ = true;
    return true;
}

void LookPost::release_targets() {
    for (auto& t : tex_) t.Reset();
    targets_ = false;
}

bool LookPost::create_targets(ID3D12Resource* const* scenes, UINT scene_count, ID3D12Resource* depth, UINT samples, UINT scene_w,
                              UINT scene_h, UINT win_w, UINT win_h, bool enlarge, bool temporal) {
    release_targets();
    if (!ready_ || !depth || scene_count > kScenes || !scene_w || !scene_h || !win_w || !win_h) return false;
    scene_w_ = cur_w_ = scene_w;
    scene_h_ = cur_h_ = scene_h;
    win_w_ = win_w;
    win_h_ = win_h;
    samples_ = samples;
    auto srv_cpu = [&](UINT i) {
        D3D12_CPU_DESCRIPTOR_HANDLE h = srv_heap_->GetCPUDescriptorHandleForHeapStart();
        h.ptr += static_cast<SIZE_T>(i) * srv_inc_;
        return h;
    };
    auto div = [](UINT v, UINT n) { return (std::max)(1u, v / n); };
    const struct {
        UINT w, h;
        DXGI_FORMAT f;
    } def[kTexCount] = {
        {scene_w, scene_h, DXGI_FORMAT_R8G8B8A8_UNORM},
        {div(scene_w, 2), div(scene_h, 2), DXGI_FORMAT_R32_FLOAT},
        {div(scene_w, 2), div(scene_h, 2), DXGI_FORMAT_R8_UNORM},
        {div(scene_w, 2), div(scene_h, 2), DXGI_FORMAT_R8_UNORM},
        {div(win_w, 4), div(win_h, 4), DXGI_FORMAT_R11G11B10_FLOAT},
        {div(win_w, 8), div(win_h, 8), DXGI_FORMAT_R11G11B10_FLOAT},
        {div(win_w, 16), div(win_h, 16), DXGI_FORMAT_R11G11B10_FLOAT},
        {div(win_w, 32), div(win_h, 32), DXGI_FORMAT_R11G11B10_FLOAT},
        {win_w, win_h, DXGI_FORMAT_R16G16B16A16_FLOAT},
        {win_w, win_h, DXGI_FORMAT_R8G8B8A8_UNORM},
    };
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    for (UINT i = 0; i < kTexCount; ++i) {
        w_[i] = def[i].w;
        h_[i] = def[i].h;
        if (i == kUp && !enlarge) { // (a view of nothing: the pass is not run without its texture)
            sv.Format = def[i].f;
            device_->CreateShaderResourceView(nullptr, &sv, srv_cpu(i));
            continue;
        }
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = def[i].w;
        rd.Height = def[i].h;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = def[i].f;
        rd.SampleDesc.Count = 1;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        if (i == kUp && temporal) rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_CLEAR_VALUE cv{};
        cv.Format = def[i].f;
        // every target rests as a render target between uses
        if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv,
                                                    IID_PPV_ARGS(tex_[i].ReleaseAndGetAddressOf())))) {
            omsi::log::warn("look pass: no memory for its targets");
            release_targets();
            return false;
        }
        device_->CreateRenderTargetView(tex_[i].Get(), nullptr, rtv(i));
        sv.Format = def[i].f;
        device_->CreateShaderResourceView(tex_[i].Get(), &sv, srv_cpu(i));
    }
    for (UINT i = 0; i < scene_count; ++i) {
        sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        device_->CreateShaderResourceView(scenes[i], &sv, srv_cpu(kTexCount + 1 + i));
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC dv{};
    dv.Format = DXGI_FORMAT_R32_FLOAT;
    dv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    if (samples > 1) {
        dv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
    } else {
        dv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        dv.Texture2D.MipLevels = 1;
    }
    device_->CreateShaderResourceView(depth, &dv, srv_cpu(kTexCount));
    targets_ = true;
    return true;
}

void LookPost::set_part(UINT w, UINT h) {
    cur_w_ = (std::clamp)(w, 1u, (std::max)(1u, scene_w_));
    cur_h_ = (std::clamp)(h, 1u, (std::max)(1u, scene_h_));
}

void LookPost::part_of(UINT t, float out[4]) const {
    UINT w = 1, h = 1, tw = 1, th = 1; // (all of it)
    if (t == kPost || t > kTexCount) {
        w = cur_w_, h = cur_h_, tw = scene_w_, th = scene_h_;
    } else if (t == kLinZ || t == kAoA || t == kAoB) {
        w = (std::max)(1u, cur_w_ / 2), h = (std::max)(1u, cur_h_ / 2), tw = w_[t], th = h_[t];
    }
    out[0] = static_cast<float>(w) / static_cast<float>(tw);
    out[1] = static_cast<float>(h) / static_cast<float>(th);
    // (half a pixel inside, or the filter mixes in what an earlier, larger picture left past the edge)
    out[2] = w < tw ? out[0] - 0.5f / static_cast<float>(tw) : 1.f;
    out[3] = h < th ? out[1] - 0.5f / static_cast<float>(th) : 1.f;
}

void LookPost::pass(ID3D12GraphicsCommandList* c, Pso p, D3D12_CPU_DESCRIPTOR_HANDLE target, UINT w, UINT h, UINT t0, UINT t1,
                    UINT t2, const float* k) const {
    const D3D12_VIEWPORT vp{0.f, 0.f, static_cast<float>(w), static_cast<float>(h), 0.f, 1.f};
    const D3D12_RECT sc{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
    c->RSSetViewports(1, &vp);
    c->RSSetScissorRects(1, &sc);
    c->OMSetRenderTargets(1, &target, FALSE, nullptr);
    c->SetPipelineState(pso_[p].Get());
    c->SetGraphicsRoot32BitConstants(0, 20, k, 0);
    float part[8];
    part_of(t0, part);
    part_of(t1, part + 4);
    c->SetGraphicsRoot32BitConstants(0, 8, part, 20);
    c->SetGraphicsRootDescriptorTable(1, srv(t0));
    c->SetGraphicsRootDescriptorTable(2, srv(t1));
    c->SetGraphicsRootDescriptorTable(3, srv(t2));
    c->DrawInstanced(3, 1, 0, 0);
}

void LookPost::record(const Frame& f, const GraphicsSettings& g) {
    using namespace DirectX;
    constexpr auto RT = D3D12_RESOURCE_STATE_RENDER_TARGET;
    constexpr auto SR = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    constexpr auto DR = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bool depth_read = f.depth_readable;
    ID3D12GraphicsCommandList* c = f.cmd;
    ID3D12DescriptorHeap* heaps[] = {srv_heap_.Get()};
    c->SetDescriptorHeaps(1, heaps);
    c->SetGraphicsRootSignature(root_.Get());
    c->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ++frame_;

    to(c, f.scene, RT, SR);
    UINT src = kTexCount + 1 + f.scene_index;
    bool post_used = false;
    if (f.smaa_done) {
        to(c, tex_[kPost].Get(), RT, SR);
        src = kPost;
        post_used = true;
    } else if (!f.temporal && g.post_aa == static_cast<int>(PostAa::Fxaa)) {
        const float k[20] = {1.f / cur_w_, 1.f / cur_h_};
        pass(c, pFxaa, rtv(kPost), cur_w_, cur_h_, src, kLinZ, kB0, k);
        to(c, tex_[kPost].Get(), RT, SR);
        src = kPost;
        post_used = true;
    }

    // contact shadows
    bool ao = g.ao > 0.001f && f.perspective;
    if (ao) {
        const XMMATRIX vp = XMMatrixTranspose(XMLoadFloat4x4(&f.view_proj_transposed));
        XMVECTOR det{};
        const XMMATRIX inv = XMMatrixInverse(&det, vp);
        // 1 / view z = z * a + b (the w of the unprojected point), the same over the whole picture
        const float wa = XMVectorGetW(XMVector4Transform(XMVectorSet(0.f, 0.f, 0.f, 1.f), inv));
        const float wb = XMVectorGetW(XMVector4Transform(XMVectorSet(0.f, 0.f, 1.f, 1.f), inv));
        const float zt = 0.01f; // some depth in between
        const XMVECTOR p0 = XMVector3TransformCoord(XMVectorSet(0.f, 0.f, zt, 1.f), inv);
        const XMVECTOR px = XMVector3TransformCoord(XMVectorSet(1.f, 0.f, zt, 1.f), inv);
        const XMVECTOR py = XMVector3TransformCoord(XMVectorSet(0.f, 1.f, zt, 1.f), inv);
        const float vz = 1.f / (std::max)(1e-7f, wa + (wb - wa) * zt);
        const float tx = XMVectorGetX(XMVector3Length(XMVectorSubtract(px, p0))) / vz;
        const float ty = XMVectorGetX(XMVector3Length(XMVectorSubtract(py, p0))) / vz;
        ao = std::isfinite(tx) && std::isfinite(ty) && tx > 0.01f && tx < 20.f && ty > 0.01f && ty < 20.f;
        if (ao) {
            const UINT w = (std::max)(1u, cur_w_ / 2), h = (std::max)(1u, cur_h_ / 2);
            const float kz[20] = {static_cast<float>(cur_w_) / w, static_cast<float>(cur_h_) / h, wb - wa, wa};
            if (!depth_read) to(c, f.depth, D3D12_RESOURCE_STATE_DEPTH_WRITE, SR);
            pass(c, samples_ > 1 ? pLinZMs : pLinZ, rtv(kLinZ), w, h, src, kTexCount, kB0, kz);
            to(c, f.depth, depth_read ? DR : SR, D3D12_RESOURCE_STATE_DEPTH_WRITE);
            depth_read = false;
            to(c, tex_[kLinZ].Get(), RT, SR);
            const float ka[20] = {tx, ty, 1.f / w, 1.f / h, 1.1f, 0.5f * h / ty, 220.f, 420.f};
            pass(c, pAo, rtv(kAoA), w, h, kLinZ, kLinZ, kB0, ka);
            to(c, tex_[kAoA].Get(), RT, SR);
            const float kh[20] = {1.f / w, 0.f, 420.f};
            pass(c, pAoBlur, rtv(kAoB), w, h, kAoA, kLinZ, kB0, kh);
            to(c, tex_[kAoA].Get(), SR, RT);
            to(c, tex_[kAoB].Get(), RT, SR);
            const float kv[20] = {0.f, 1.f / h, 420.f};
            pass(c, pAoBlur, rtv(kAoA), w, h, kAoB, kLinZ, kB0, kv);
            to(c, tex_[kAoB].Get(), SR, RT);
            to(c, tex_[kAoA].Get(), RT, SR);
            to(c, tex_[kLinZ].Get(), SR, RT);
        }
    }

    if (depth_read) to(c, f.depth, DR, D3D12_RESOURCE_STATE_DEPTH_WRITE);

    // The picture at the window's size out of several frames. The contact shadows go in before it, which steadies them too.
    bool enlarged = false;
    if (f.temporal && tex_[kUp]) {
        ID3D12Resource* color = f.scene;
        if (ao) {
            const float ka[20] = {g.ao};
            pass(c, pAoApply, rtv(kPost), cur_w_, cur_h_, src, kAoA, src, ka);
            to(c, tex_[kPost].Get(), RT, SR);
            to(c, tex_[kAoA].Get(), SR, RT);
            color = tex_[kPost].Get();
            src = kPost;
            post_used = true;
            ao = false;
        }
        to(c, tex_[kUp].Get(), RT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        enlarged = f.temporal(color, tex_[kUp].Get());
        to(c, tex_[kUp].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, enlarged ? SR : RT);
        if (enlarged) src = kUp;
        c->SetDescriptorHeaps(1, heaps);
        c->SetGraphicsRootSignature(root_.Get());
        c->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    const bool bloom = g.bloom > 0.001f;
    if (bloom) {
        const float k[20] = {1.f / (enlarged ? win_w_ : cur_w_), 1.f / (enlarged ? win_h_ : cur_h_), 0.80f};
        pass(c, pPrefilter, rtv(kB0), w_[kB0], h_[kB0], src, src, src, k);
        to(c, tex_[kB0].Get(), RT, SR);
        for (UINT i = kB1; i <= kB3; ++i) {
            const float kd[20] = {1.f / w_[i - 1], 1.f / h_[i - 1]};
            pass(c, pDown, rtv(i), w_[i], h_[i], i - 1, src, src, kd);
            to(c, tex_[i].Get(), RT, SR);
        }
        for (UINT i = kB3; i > kB0; --i) {
            const float ku[20] = {1.f / w_[i], 1.f / h_[i]};
            to(c, tex_[i - 1].Get(), SR, RT);
            pass(c, pUp, rtv(i - 1), w_[i - 1], h_[i - 1], i, src, src, ku);
            to(c, tex_[i - 1].Get(), RT, SR);
        }
    }

    // The picture brought to the window's size along its edges (FSR 1); what follows then works on whole window pixels.
    if (!enlarged && g.upscale != 0 && tex_[kUp] && pso_[pEasu] && (cur_w_ < win_w_ || cur_h_ < win_h_)) {
        const float k[20] = {static_cast<float>(cur_w_), static_cast<float>(cur_h_), static_cast<float>(scene_w_), static_cast<float>(scene_h_),
                             static_cast<float>(win_w_), static_cast<float>(win_h_)};
        pass(c, pEasu, rtv(kUp), win_w_, win_h_, src, src, src, k);
        to(c, tex_[kUp].Get(), RT, SR);
        src = kUp;
        enlarged = true;
    }
    const bool rcas = enlarged && pso_[pFinalRcas] && pso_[pFinalAccumRcas]; // (FSR 1's sharpening, made for it and for FSR 3.1)

    const PictureStyle st = picture_style(g.style);
    const bool accum = f.accum > 0;
    const float seed = accum ? static_cast<float>((frame_ % 64u) * 5.588238) : 0.f;
    const float k[20] = {
        1.f / (enlarged ? win_w_ : cur_w_), 1.f / (enlarged ? win_h_ : cur_h_), st.exposure * std::pow(2.f, 0.7f * g.brightness), st.contrast,
        st.saturation, st.warmth, st.lift, st.vignette,
        enlarged ? g.upscale_sharpen : g.sharpen, bloom ? g.bloom : 0.f, ao ? g.ao : 0.f, seed,
        static_cast<float>(w_[kAoA]), static_cast<float>(h_[kAoA]), cur_w_ > win_w_ + win_w_ / 4 ? 1.f : 0.f, 1.f / 255.f,
        static_cast<float>(g.color_filter), g.color_filter_amount, static_cast<float>(win_w_), static_cast<float>(win_h_),
    };
    const UINT t_ao = ao ? static_cast<UINT>(kAoA) : src, t_bloom = bloom ? static_cast<UINT>(kB0) : src;
    to(c, f.back, D3D12_RESOURCE_STATE_PRESENT, RT);
    if (accum) {
        const float w = 1.f / static_cast<float>(f.accum);
        const float bf[4] = {w, w, w, w};
        if (f.accum == 1) c->ClearRenderTargetView(rtv(kAccum), kClear, 0, nullptr);
        c->OMSetBlendFactor(bf);
        pass(c, rcas ? pFinalAccumRcas : pFinalAccum, rtv(kAccum), win_w_, win_h_, src, t_ao, t_bloom, k);
        to(c, tex_[kAccum].Get(), RT, SR);
        pass(c, pCopy, f.back_rtv, win_w_, win_h_, kAccum, src, src, k);
        to(c, tex_[kAccum].Get(), SR, RT);
    } else {
        const bool plain = !bloom && !ao && k[14] < 0.5f && g.color_filter == 0;
        pass(c, rcas ? pFinalRcas : plain ? pFinalLite : pFinal, f.back_rtv, win_w_, win_h_, src, t_ao, t_bloom, k);
    }

    if (bloom)
        for (UINT i = kB0; i <= kB3; ++i) to(c, tex_[i].Get(), SR, RT);
    if (ao) to(c, tex_[kAoA].Get(), SR, RT);
    if (enlarged) to(c, tex_[kUp].Get(), SR, RT);
    if (post_used) to(c, tex_[kPost].Get(), SR, RT);
    to(c, f.scene, SR, RT);
}

} // namespace omsi::gfx::dx12
