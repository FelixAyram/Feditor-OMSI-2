// The rain's water on the streets, drawn. The simulation (ffi street_water.rs, on a thread of its own: see
// mod_street_water.inc.cpp) hands over a picture some 30 times a second: per cell the height of the water, its depth, foam
// and whether there is a roof. It goes to the card as one texture (t11 of the scene shaders). Films and puddles are the
// road's own shading (street_water_hlsl.inc); where water stands deeper than 2 cm a surface is drawn over whatever is
// there - grass, kerbs, tyres - with its waves, its mirror and its murk; and what the wheels throw up, as drops.
// With no picture nothing is copied, nothing drawn, and the road shows the puddles painted by noise as before.

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "omsi/job_system.hpp"
#include "omsi/logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace omsi::gfx::dx12 {
namespace {

constexpr std::uint32_t kSlotWater = kMirrorSrvSlot + 4u;
static_assert(kMirrorSrvSlot + 12u <= kSrvDescriptorCount - 32u); // (wet_mirror.cpp's block, its last one the MSAA colour)
constexpr std::uint32_t kStampFirst = 14; // 14, 15 the copy; 16, 17 the surface and the drops
static_assert(HelloO3dRenderer::kGpuStampCount >= kStampFirst + 4u);

struct StreetCb {
    XMFLOAT4X4 vp;
    float grid[4];      // x y of the corner, cell (m), cells
    float eye[4];       // xyz, w seconds
    float sun[4];       // towards it, w strength
    float sun_color[4];
    float roof[4];      // the player's vehicle: middle, w 1 = there is one
    float roof_half[4]; // across, along, up
    float roof_fwd[4];
};
constexpr UINT kCbBytes = 256;
static_assert(sizeof(StreetCb) <= kCbBytes);
constexpr UINT kBlockBytes = StreetWaterGpu::kMaxBlocks * 4u;
constexpr UINT kDropBytes = StreetWaterGpu::kMaxDrops * sizeof(HelloO3dRenderer::StreetWaterDrop);
constexpr UINT kRingStride = (kCbBytes + kBlockBytes + kDropBytes + 255u) & ~255u;
static_assert(sizeof(HelloO3dRenderer::StreetWaterDrop) == 32);

const char* const kStreetWaterHlsl = R"(
cbuffer C : register(b0) {
    float4x4 gVP;
    float4 gGrid, gEye, gSun, gSunCol, gRoof, gRoofHalf, gRoofFwd;
};
cbuffer ShadowCB : register(b3) { // (the scene's: gPad[12].w, [14].xy the haze's colour, [15].w fog, [16].x night)
    float4 gPad[4090];
    float4x4 gMirVP;
    float4 gMirCfg;  // xy size, z pixels per radian, w mips (0 = no picture)
    float4 gMirCfg2; // x rain falling, y radians a pixel covers
};
Texture2D gMirror : register(t0);
Texture2D<float> gMirrorZ : register(t1);
Texture2D gLive : register(t2);
Texture2D gWater : register(t3);
StructuredBuffer<uint> gBlocks : register(t8);
StructuredBuffer<float4> gDrops : register(t9); // two a drop: place and size, speed and strength
SamplerState sL : register(s0);

struct VO { float4 pos : SV_POSITION; float3 w : TEXCOORD0; };
VO vs_water(uint id : SV_VertexID, uint inst : SV_InstanceID) {
    const uint b = gBlocks[inst];
    const uint2 v = uint2(id % 17u, id / 17u);
    const int2 c = min((int2)(uint2(b & 255u, b >> 8) * 16u + v), (int)gGrid.w - 1);
    const float4 s = gWater.Load(int3(c, 0));
    VO o;
    o.w = float3(gGrid.xy + (float2(c) + 0.5) * gGrid.z, max(s.x, -1000.0) - (s.y > 0.001 ? 0.0 : 0.004));
    o.pos = mul(float4(o.w, 1.0), gVP);
    return o;
}
float h1(float2 p) {
    p = frac(p * float2(0.1031, 0.1130));
    p += dot(p, p.yx + 33.33);
    return frac((p.x + p.y) * p.x * 7.13);
}
float n1(float2 p) {
    const float2 c = floor(p), f = frac(p), u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(h1(c), h1(c + float2(1, 0)), u.x), lerp(h1(c + float2(0, 1)), h1(c + float2(1, 1)), u.x), u.y);
}
float2 slope1(float2 p) {
    const float e = 0.2;
    return float2(n1(p + float2(e, 0)) - n1(p - float2(e, 0)), n1(p + float2(0, e)) - n1(p - float2(0, e))) * 2.5;
}
// Rings of the drops: a square of the ground has one at a time, each its own moment and place.
float2 rings(float2 p, float t) {
    float2 g = 0.0;
    [unroll] for (int k = 0; k < 2; ++k) {
        const float2 q = p * (k ? 3.7 : 2.6) + k * 7.3, c = floor(q);
        const float when = t * 1.3 + h1(c + 3.1) * 11.0;
        const float age = frac(when), turn = floor(when);
        const float2 at = c + 0.3 + 0.4 * float2(h1(c + turn * 1.7), h1(c.yx + turn * 2.3 + 9.0));
        const float2 d = q - at;
        const float r = length(d), front = age * 0.55;
        const float wave = sin((r - front) * 38.0) * saturate(1.0 - abs(r - front) * 9.0) * (1.0 - age) * (1.0 - age);
        g += d / max(r, 1e-3) * wave;
    }
    return g;
}
float2 mirUv(float4 c) { return float2(0.5 + 0.5 * c.x / c.w, 0.5 - 0.5 * c.y / c.w); }
float mirZ(float2 uv) { return gMirrorZ.Load(int3(uv * gMirCfg.xy, 0)); }
// What the surface mirrors: the last picture of the scene, followed through its depth; a = how sure
float4 mirrored(float3 P, float3 R, float jit) {
    if (gMirCfg.w < 0.5) return 0.0;
    const float4 c0 = mul(float4(P, 1.0), gMirVP), cd = mul(float4(R, 0.0), gMirVP);
    float lo = 0.1, s = 0.35 + 0.25 * jit;
    float2 at = 0.0;
    float a = 0.0;
    [loop] for (int k = 0; k < 18; ++k) {
        const float4 c = c0 + cd * s;
        if (c.w < 0.1) break;
        const float2 uv = mirUv(c);
        if (any(uv < 0.0) || any(uv > 1.0)) break;
        const float gap = c.w - mirZ(uv);
        if (gap > 0.0 && gap < 1.5 + 0.35 * s) {
            float hi = s;
            [unroll] for (int b = 0; b < 4; ++b) {
                const float m = 0.5 * (lo + hi);
                const float4 cm = c0 + cd * m;
                if (cm.w > mirZ(mirUv(cm))) hi = m;
                else lo = m;
            }
            at = mirUv(c0 + cd * hi);
            a = 1.0;
            break;
        }
        lo = s;
        s = s * 1.32 + 0.2;
    }
    if (a < 0.5 && cd.w > 0.02) { // far off that way: the sky, the end of the street
        at = mirUv(cd);
        a = saturate((mirZ(saturate(at)) - 40.0) / 80.0);
    }
    const float e = saturate(min(min(at.x, 1.0 - at.x) * 8.0, min(at.y * 8.0, (1.0 - at.y) * 40.0)));
    return float4(gMirror.SampleLevel(sL, at, 0.6).rgb, a * e);
}
float hazeOf(float dist, float vz) { // as the scene's
    const float fogR = floor(gPad[15].w * 0.1), fogS = gPad[15].w - fogR * 10.0;
    float f = saturate(1.0 - exp(-1.1e-6 * fogS * dist * dist));
    if (fogR > 1.0) {
        const float fe = saturate((dist / fogR - 0.5) * 2.0);
        f = max(f, fe * fe * (3.0 - 2.0 * fe) * (1.0 - smoothstep(0.12, 0.42, abs(vz))) * 0.97);
    }
    return f;
}
bool inRoof(float3 p) { // inside the player's vehicle
    if (gRoof.w < 0.5) return false;
    const float3 d = p - gRoof.xyz;
    const float al = dot(d.xy, gRoofFwd.xy), ac = dot(d.xy, float2(gRoofFwd.y, -gRoofFwd.x));
    return abs(ac) < gRoofHalf.x - 0.06 && abs(al) < gRoofHalf.y - 0.06 && abs(d.z) < gRoofHalf.z;
}
float4 ps_water(VO i) : SV_TARGET {
    const float n = gGrid.w;
    const float2 p = (i.w.xy - gGrid.xy) / gGrid.z;
    const float2 k = float2(1.0 / n, 1.0 / (n + 1.0));
    const float4 s = gWater.SampleLevel(sL, p * k, 0.0);
    const float edge = saturate((min(min(p.x, n - p.x), min(p.y, n - p.y)) - 1.5) * 0.1);
    if (s.y < 0.006 || edge <= 0.0) discard;
    if (inRoof(i.w)) discard;
    const float3 toEye = gEye.xyz - i.w;
    const float dist = max(length(toEye), 0.01);
    const float3 v = toEye / dist;
    const float foot = dist * gMirCfg2.y / max(abs(v.z), 0.03); // metres a pixel covers along the view
    const float t = gEye.w;
    const float2 hi = float2(gWater.SampleLevel(sL, (p + float2(1, 0)) * k, 0.0).x, gWater.SampleLevel(sL, (p + float2(0, 1)) * k, 0.0).x);
    const float2 lo = float2(gWater.SampleLevel(sL, (p - float2(1, 0)) * k, 0.0).x, gWater.SampleLevel(sL, (p - float2(0, 1)) * k, 0.0).x);
    float2 g = (hi - lo) / (2.0 * gGrid.z);
    // (a jump from one cell to the next is a kerb, with the film on the pavement behind it: no slope of the water's)
    const float2 bend = abs(hi + lo - 2.0 * s.x), steep = abs(g);
    g *= saturate(2.0 - max(bend.x, bend.y) * 50.0) * saturate((0.14 - max(steep.x, steep.y)) * 16.0);
    const float calm = saturate(1.3 - foot * 2.5);
    [branch] if (calm > 0.0) {
        const float2 wind = gPad[16].yz;
        const float chop = (0.010 + 0.006 * min(length(wind), 6.0)) * saturate(s.y * 8.0);
        g += (slope1(i.w.xy * 1.9 - wind * t * 0.25) + slope1(i.w.yx * 4.3 + t * 0.6) * 0.6) * chop * calm;
        if (gMirCfg2.x > 0.01 && s.w < 0.5) g += rings(i.w.xy, t) * 0.16 * gMirCfg2.x * saturate(1.2 - foot * 9.0);
    }
    const float3 N = normalize(float3(-g, 1.0));
    const float ndv = saturate(dot(N, v)), f1 = 1.0 - ndv;
    const float fres = 0.025 + 0.975 * f1 * f1 * f1 * f1 * f1;
    float3 r = reflect(-v, N);
    r.z = max(r.z, 0.02);
    r = normalize(r);
    const float night = saturate(gPad[16].x);
    const float3 haze = float3(gPad[12].w, gPad[14].xy);
    const float jit = frac(52.9829189 * frac(dot(i.pos.xy, float2(0.06711056, 0.00583715))));
    float3 mir = haze * (1.0 - 0.12 * saturate(r.z * 1.5));
    const float4 m = mirrored(i.w, r, jit);
    mir = lerp(mir, m.rgb, m.a) + gSunCol.rgb * gSun.w * pow(saturate(dot(r, gSun.xyz)), 260.0) * (1.0 - m.a);
    // rain water off a street: brown grey, a hand deep the ground is gone
    const float day = 0.06 + 0.94 * (1.0 - night);
    const float3 body = float3(0.235, 0.215, 0.180) * day;
    const float murk = 1.0 - exp(-s.y * 9.0 / max(abs(v.z), 0.35));
    float cover = 1.0 - (1.0 - fres) * (1.0 - murk);
    float3 col = (mir * fres + body * (1.0 - fres) * murk) / max(cover, 1e-3);
    const float torn = foot < 0.3 ? smoothstep(0.25, 0.7, n1(i.w.xy * 7.0) * 0.6 + n1(i.w.xy * 17.0 + t) * 0.4) : 0.5;
    const float foam = saturate(s.z * 1.4) * torn;
    col = lerp(col, float3(0.74, 0.76, 0.76) * day, foam * 0.8);
    cover = max(cover, foam * 0.8);
    col = lerp(col, haze, hazeOf(dist, v.z));
    return float4(saturate(col), saturate(cover) * smoothstep(0.006, 0.028, s.y) * edge);
}

struct DO { float4 pos : SV_POSITION; float2 q : TEXCOORD0; nointerpolation float2 a : TEXCOORD1; float3 w : TEXCOORD2; };
DO vs_drop(uint id : SV_VertexID, uint inst : SV_InstanceID) {
    const float4 p = gDrops[inst * 2u], v = gDrops[inst * 2u + 1u];
    const float3 toEye = normalize(gEye.xyz - p.xyz);
    // drawn out along its way as an eye sees it, never thinner than a pixel
    float3 along = v.xyz - toEye * dot(v.xyz, toEye);
    const float sp = length(along);
    along = sp > 0.05 ? along / sp : normalize(cross(toEye, float3(0.0, 1.0, 0.0)) + 1e-5);
    const float3 side = normalize(cross(along, toEye));
    const float size = max(p.w, 0.7 * gMirCfg2.y * length(gEye.xyz - p.xyz));
    const float2 q = float2((id & 1u) ? 1.0 : -1.0, (id & 2u) ? 1.0 : -1.0);
    DO o;
    o.w = p.xyz + side * (q.x * size) + along * (q.y * (size + min(sp * 0.02, 3.0 * size)));
    o.pos = mul(float4(o.w, 1.0), gVP);
    o.q = q;
    o.a = float2(v.w * p.w / size, p.w);
    return o;
}
float4 ps_drop(DO i) : SV_TARGET {
    const float r = dot(i.q, i.q);
    if (r >= 1.0 || inRoof(i.w)) discard;
    const float day = 0.10 + 0.90 * (1.0 - saturate(gPad[16].x));
    const float soft = i.a.y > 0.05 ? (1.0 - r) * (1.0 - r) : saturate(1.6 - 1.6 * r); // (a cloud of spray, a drop)
    return float4(float3(0.72, 0.75, 0.78) * day, i.a.x * soft);
}
)";

bool make_root(HelloO3dRenderer::Impl& d) {
    auto& w = d.street_water;
    if (w.root) return true;
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 4; // the mirror, its depth, the live reflections, the water
    D3D12_ROOT_PARAMETER p[5]{};
    p[0].ParameterType = p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[1].Descriptor.ShaderRegister = 3;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[2].DescriptorTable.NumDescriptorRanges = 1;
    p[2].DescriptorTable.pDescriptorRanges = &range;
    p[3].ParameterType = p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    p[3].Descriptor.ShaderRegister = 8;
    p[4].Descriptor.ShaderRegister = 9;
    for (auto& x : p) x.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_STATIC_SAMPLER_DESC s{};
    s.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    s.MaxLOD = D3D12_FLOAT32_MAX;
    s.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC rd{};
    rd.NumParameters = 5;
    rd.pParameters = p;
    rd.NumStaticSamplers = 1;
    rd.pStaticSamplers = &s;
    ComPtr<ID3DBlob> blob, err;
    return SUCCEEDED(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, blob.GetAddressOf(), err.GetAddressOf())) &&
           SUCCEEDED(d.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(w.root.GetAddressOf())));
}

// The two pipelines, asked of a worker; true once they are there.
bool pipelines(HelloO3dRenderer::Impl& d) {
    auto& w = d.street_water;
    const std::uint32_t samples = (std::max)(1u, d.msaa_samples);
    if (!w.pipes || w.pipes_samples != samples) {
        if (!make_root(d)) {
            w.failed = true;
            return false;
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
        sw_default_pso_desc(d, pd);
        pd.pRootSignature = w.root.Get();
        pd.InputLayout = {nullptr, 0};
        auto& rt = pd.BlendState.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ZERO;
        rt.DestBlendAlpha = D3D12_BLEND_ONE;
        w.pipes = std::make_shared<StreetWaterGpu::Pipelines>();
        w.pipes_samples = samples;
        omsi::JobSystem::global().submit(
            [out = w.pipes, pd, root = w.root, device = d.device]() mutable {
                const auto make = [&](const char* vs_name, const char* ps_name, ComPtr<ID3D12PipelineState>& to) {
                    ComPtr<ID3DBlob> vs, ps;
                    if (!sw_compile(kStreetWaterHlsl, vs_name, "vs_5_0", vs) || !sw_compile(kStreetWaterHlsl, ps_name, "ps_5_0", ps)) return false;
                    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
                    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
                    return SUCCEEDED(device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(to.GetAddressOf())));
                };
                bool ok = false;
                try {
                    ok = make("vs_water", "ps_water", out->surface) && make("vs_drop", "ps_drop", out->drops);
                } catch (...) {
                }
                if (!ok) omsi::log::warn("street water: its surface cannot be drawn on this card");
                out->state.store(ok ? 1 : -1, std::memory_order_release);
            },
            omsi::JobSystem::Priority::Normal);
    }
    return w.pipes->state.load(std::memory_order_acquire) == 1;
}

ComPtr<ID3D12Resource> mapped_buffer(HelloO3dRenderer::Impl& d, UINT64 bytes, std::uint8_t** cpu) {
    ComPtr<ID3D12Resource> r;
    const CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_UPLOAD);
    const CD3DX12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Buffer(bytes);
    void* p = nullptr;
    const D3D12_RANGE none{0, 0};
    if (FAILED(d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                 IID_PPV_ARGS(r.GetAddressOf()))) ||
        FAILED(r->Map(0, &none, &p)) || !p)
        return {};
    *cpu = static_cast<std::uint8_t*>(p);
    return r;
}

constexpr D3D12_RESOURCE_STATES kRead = static_cast<D3D12_RESOURCE_STATES>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

// The texture for a picture of n cells a side (another size: only when the quality is changed).
bool make_texture(HelloO3dRenderer::Impl& d, std::uint32_t n) {
    auto& w = d.street_water;
    if (w.tex && w.n == n) return true;
    if (w.failed || n < 64 || n > 512 || n % 16 != 0) return false;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT fs{DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_FORMAT_SUPPORT1_NONE, D3D12_FORMAT_SUPPORT2_NONE};
    if (FAILED(d.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &fs, sizeof(fs))) || !(fs.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE)) {
        w.failed = true;
        omsi::log::warn("street water: this card cannot filter its texture, the painted puddles stay");
        return false;
    }
    if (d.queue && d.fence) { // (the frames under way read the view that is about to change: let them finish)
        const UINT64 v = d.fence_value++;
        if (SUCCEEDED(d.queue->Signal(d.fence.Get(), v)) && d.fence->GetCompletedValue() < v) d.fence->SetEventOnCompletion(v, nullptr);
    }
    w.tex.Reset();
    w.n = 0;
    w.shown = nullptr;
    w.in_tex.reset();
    const CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = n;
    rd.Height = n + 1u; // (the last row: where it lies)
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    rd.SampleDesc.Count = 1;
    bool ok = SUCCEEDED(d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, kRead, nullptr, IID_PPV_ARGS(w.tex.GetAddressOf())));
    for (std::uint32_t f = 0; f < StreetWaterGpu::kFrames && ok; ++f) {
        w.upload[f] = mapped_buffer(d, static_cast<UINT64>(n) * 16u * (n + 1u), &w.upload_cpu[f]);
        ok = w.upload[f] != nullptr;
    }
    if (!ok) {
        w.tex.Reset();
        w.failed = true;
        omsi::log::warn("street water: no memory for its texture, the painted puddles stay");
    } else {
        w.n = n;
    }
    bind_street_water(d);
    return ok;
}

void stamp(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, std::uint32_t k) {
    if (d.timestamp_query_heap)
        cmd->EndQuery(d.timestamp_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, frame * HelloO3dRenderer::kGpuStampCount + kStampFirst + k);
}

} // namespace

void HelloO3dRenderer::set_street_water(std::shared_ptr<const StreetWaterPicture> picture, const StreetWaterDrop* drops, std::uint32_t count) {
    if (!impl_) return;
    auto& w = impl_->street_water;
    w.picture = std::move(picture);
    count = drops ? (std::min)(count, StreetWaterGpu::kMaxDrops) : 0u;
    w.drops.assign(drops, drops + count);
}

void bind_street_water(HelloO3dRenderer::Impl& d) {
    if (!d.device || !d.srv_heap) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    d.device->CreateShaderResourceView(d.street_water.tex.Get(), &sv,
                                       offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + kSlotWater));
}

// At the start of the frame's list, before anything reads it.
void upload_street_water(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame) {
    auto& w = d.street_water;
    const auto* pic = w.picture.get();
    if (!cmd || !d.device || (!pic && !w.shown)) return;
    const std::uint32_t n = pic ? static_cast<std::uint32_t>(pic->n) : w.n;
    if (pic && (pic->n <= 0 || pic->texels.size() < static_cast<std::size_t>(n) * (n + 1u) * 4u)) return;
    if (pic == w.shown || !make_texture(d, n)) return;
    (void)pipelines(d); // (asked for now, there by the time water stands anywhere)
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = w.upload[frame].Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Footprint = {DXGI_FORMAT_R32G32B32A32_FLOAT, n, n + 1u, 1u, n * 16u};
    to.pResource = w.tex.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    static_assert(16u * 16u % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0); // (n is a multiple of 16: the rows lie as in the picture)
    UINT y = 0;
    if (pic) {
        std::memcpy(w.upload_cpu[frame], pic->texels.data(), static_cast<std::size_t>(n) * (n + 1u) * 16u);
    } else { // over: only the row that says where it lies, all zero
        std::memset(w.upload_cpu[frame], 0, static_cast<std::size_t>(n) * 16u);
        from.PlacedFootprint.Footprint.Height = 1u;
        y = n;
    }
    stamp(d, cmd, frame, 0);
    const D3D12_RESOURCE_BARRIER in = dx12_transition_barrier(w.tex.Get(), kRead, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_RESOURCE_BARRIER out = dx12_transition_barrier(w.tex.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kRead);
    cmd->ResourceBarrier(1, &in);
    cmd->CopyTextureRegion(&to, 0, y, 0, &from, nullptr);
    cmd->ResourceBarrier(1, &out);
    stamp(d, cmd, frame, 1);
    w.copied[frame] = d.timestamp_query_heap != nullptr;
    w.in_tex = w.picture;
    w.shown = pic;
}

void draw_street_water_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame) {
    auto& w = d.street_water;
    if (!w.picture || w.shown != w.picture.get() || !cmd || !d.has_view_proj_ || !d.shadow_cb_gpu || d.main_rtv_cpu.ptr == 0) return;
    const auto& pic = *w.picture;
    const UINT blocks = (std::min)(static_cast<UINT>(pic.blocks.size()), StreetWaterGpu::kMaxBlocks), drops = static_cast<UINT>(w.drops.size());
    if ((blocks == 0 && drops == 0) || !pipelines(d)) return;
    if (!w.ring) {
        w.ring = mapped_buffer(d, static_cast<UINT64>(kRingStride) * StreetWaterGpu::kFrames, &w.ring_cpu);
        std::vector<std::uint16_t> idx;
        idx.reserve(16u * 16u * 6u);
        for (std::uint32_t y = 0; y < 16; ++y)
            for (std::uint32_t x = 0; x < 16; ++x) {
                const auto a = static_cast<std::uint16_t>(y * 17u + x), b = static_cast<std::uint16_t>(a + 1u), c = static_cast<std::uint16_t>(a + 17u),
                           e = static_cast<std::uint16_t>(a + 18u);
                idx.insert(idx.end(), {a, c, b, b, c, e});
            }
        w.ib = sw_upload_buffer(d, idx.data(), static_cast<UINT>(idx.size() * sizeof(std::uint16_t)));
    }
    if (!w.ring || !w.ib) return;
    std::uint8_t* const to = w.ring_cpu + static_cast<std::size_t>(frame) * kRingStride;
    const D3D12_GPU_VIRTUAL_ADDRESS at = w.ring->GetGPUVirtualAddress() + static_cast<UINT64>(frame) * kRingStride;
    StreetCb cb{};
    cb.vp = d.view_proj_transposed_;
    const float* where = pic.texels.data() + static_cast<std::size_t>(pic.n) * pic.n * 4u;
    cb.grid[0] = where[0], cb.grid[1] = where[1], cb.grid[2] = where[2], cb.grid[3] = static_cast<float>(pic.n);
    for (int k = 0; k < 3; ++k) {
        cb.eye[k] = d.camera_world_pos[k];
        cb.sun_color[k] = d.sun_color[k];
    }
    cb.eye[3] = std::fmod(d.temporal.sway_time, 4096.f);
    const float* sd = d.sun_dir;
    const float len = (std::max)(std::sqrt(sd[0] * sd[0] + sd[1] * sd[1] + sd[2] * sd[2]), 1e-4f);
    for (int k = 0; k < 3; ++k) cb.sun[k] = sd[k] / len;
    cb.sun[3] = d.sw.env_set ? (std::clamp)(d.sw.env.sun_intensity, 0.f, 2.f) * (std::clamp)(cb.sun[2] * 4.f, 0.f, 1.f) * (1.f - sun_clouded(d)) : 0.f;
    if (d.sw.env_set && d.sw.env.shelter_on) {
        const auto& e = d.sw.env;
        for (int k = 0; k < 3; ++k) cb.roof[k] = e.shelter_c[k], cb.roof_half[k] = e.shelter_half[k];
        cb.roof[3] = 1.f;
        cb.roof_fwd[0] = e.shelter_fwd[0], cb.roof_fwd[1] = e.shelter_fwd[1];
    }
    std::memcpy(to, &cb, sizeof(cb));
    auto* bl = reinterpret_cast<std::uint32_t*>(to + kCbBytes);
    for (UINT k = 0; k < blocks; ++k) bl[k] = pic.blocks[k];
    if (drops) std::memcpy(to + kCbBytes + kBlockBytes, w.drops.data(), drops * sizeof(HelloO3dRenderer::StreetWaterDrop));

    stamp(d, cmd, frame, 2);
    cmd->OMSetRenderTargets(1, &d.main_rtv_cpu, FALSE, &d.dsv_cpu);
    cmd->SetGraphicsRootSignature(w.root.Get());
    cmd->SetGraphicsRootConstantBufferView(0, at);
    cmd->SetGraphicsRootConstantBufferView(1, d.shadow_cb_gpu);
    cmd->SetGraphicsRootDescriptorTable(2, offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, kMirrorSrvSlot + 1u));
    cmd->SetGraphicsRootShaderResourceView(3, at + kCbBytes);
    cmd->SetGraphicsRootShaderResourceView(4, at + kCbBytes + kBlockBytes);
    if (blocks) {
        D3D12_INDEX_BUFFER_VIEW ibv{w.ib->GetGPUVirtualAddress(), 16u * 16u * 6u * 2u, DXGI_FORMAT_R16_UINT};
        cmd->SetPipelineState(w.pipes->surface.Get());
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->IASetIndexBuffer(&ibv);
        cmd->DrawIndexedInstanced(16u * 16u * 6u, blocks, 0, 0, 0);
    }
    if (drops) {
        cmd->SetPipelineState(w.pipes->drops.Get());
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        cmd->DrawInstanced(4, drops, 0, 0);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
    stamp(d, cmd, frame, 3);
    w.drew[frame] = d.timestamp_query_heap != nullptr;
    if (d.root_signature) cmd->SetGraphicsRootSignature(d.root_signature.Get());
}

// The frame in that slot is done: what the water cost the card, averaged into the log.
void street_water_measured(HelloO3dRenderer::Impl& d, std::uint32_t frame, const UINT64* ts, double freq) {
    auto& w = d.street_water;
    if (!w.picture && w.pictures == 0) return;
    const auto ms = [&](std::uint32_t a) {
        const UINT64 t0 = ts[kStampFirst + a], t1 = ts[kStampFirst + a + 1u];
        return t1 > t0 && freq > 0.0 ? 1000.0 * static_cast<double>(t1 - t0) / freq : 0.0;
    };
    double both = 0.0;
    if (std::exchange(w.copied[frame], false)) {
        both += ms(0);
        w.copy_ms += ms(0);
        ++w.copies;
    }
    if (std::exchange(w.drew[frame], false)) {
        both += ms(2);
        w.draw_ms += ms(2);
        ++w.draws;
    }
    w.worst_ms = (std::max)(w.worst_ms, both);
    if (++w.pictures < 300) return;
    char b[220];
    std::snprintf(b, sizeof(b), "STREET_WATER gpu_ms a picture=%.3f worst=%.3f | copy=%.3f x%u surface=%.3f x%u | blocks=%zu drops=%zu deepest=%.3f m",
                  (w.copy_ms + w.draw_ms) / w.pictures, w.worst_ms, w.copies ? w.copy_ms / w.copies : 0.0, w.copies,
                  w.draws ? w.draw_ms / w.draws : 0.0, w.draws, w.picture ? w.picture->blocks.size() : std::size_t{0}, w.drops.size(),
                  w.picture ? w.picture->deepest : 0.f);
    omsi::log::info(b);
    w.copy_ms = w.draw_ms = w.worst_ms = 0.0;
    w.copies = w.draws = w.pictures = 0;
}

} // namespace omsi::gfx::dx12
