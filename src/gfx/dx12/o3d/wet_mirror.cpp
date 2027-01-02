// The picture the wet road and the water mirror: the scene as it was last drawn, at half its size, with softer and
// softer mips (the rougher the surface, the lower the mip) and its depth in metres next to it.
// Taken in the middle of the frame: after the solid scene, the water and the lamps' glows, before the rain, the
// light shafts and the interface - what falls through the air in front of the lens has no place in the mirror, and
// flickered there. ONE persistent copy, with the matrix it was drawn with: it is there on every frame, whichever
// back buffer comes next, and can be read from any later camera.

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "omsi/logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <string>

namespace omsi::gfx::dx12 {
namespace {

constexpr DXGI_FORMAT kMirColorFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT kMirDepthFormat = DXGI_FORMAT_R32_FLOAT;

const char* const kMirrorHlsl = R"(
// k0.xy = scene size / mirror size, k0.zw = 1 / w as depth * z + w; k1.xy = 1 / size of the mip read, k1.z = samples
cbuffer C : register(b0) { float4 k0; float4 k1; };
#if MIR_MS && !MIR_ENV
Texture2DMS<float4> tColor : register(t0);
Texture2DMS<float> tDepth : register(t1);
#elif MIR_MS
Texture2DMS<float> tDepth : register(t1);
#else
Texture2D<float4> tColor : register(t0);
Texture2D<float> tDepth : register(t1);
#endif
Texture2D<float4> tMip : register(t0);
SamplerState sL : register(s0);
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VO VSMain(uint id : SV_VertexID) {
    VO o;
    o.uv = float2(id == 1 ? 2.0 : 0.0, id == 2 ? 2.0 : 0.0);
    o.pos = float4(o.uv.x * 2.0 - 1.0, 1.0 - o.uv.y * 2.0, 0.0, 1.0);
    return o;
}
#if MIR_GRAB
struct PO { float4 col : SV_Target0; float z : SV_Target1; };
PO PSGrab(VO i) {
    const int2 p = int2(floor(i.pos.xy) * k0.xy);
    float3 c = 0.0;
    float z = 0.0; // (reverse-Z: the largest is the nearest)
    [unroll] for (uint n = 0; n < 4; ++n) {
        const int2 q = p + int2(n & 1, n >> 1);
#if MIR_MS
        const uint ns = (uint)k1.z;
        c += tColor.Load(q, n % ns).rgb + tColor.Load(q, (n + 2) % ns).rgb;
        z = max(z, tDepth.Load(q, n % ns));
#else
        c += tColor.Load(int3(q, 0)).rgb * 2.0;
        z = max(z, tDepth.Load(int3(q, 0)));
#endif
    }
    PO o;
    o.col = float4(c * 0.125, 1.0);
    o.z = z <= 0.0 ? 1e5 : min(1e5, 1.0 / max(1e-6, z * k0.z + k0.w));
    return o;
}
#elif MIR_ENV
// a side of the live reflections: k0.xy = its corner, k0.zw = 1 / w as depth * z + w; k1.xyz = where from, k1.w = that row
Texture2D<float4> tSide : register(t0);
float4 PSEnv(VO i) : SV_Target {
    const int2 p = int2(i.pos.xy - k0.xy);
    if (k1.w > 0.5) {
        const uint u = asuint(p.x == 0 ? k1.x : p.x == 1 ? k1.y : k1.z);
        return float4(u & 255u, (u >> 8) & 255u, (u >> 16) & 255u, u >> 24) / 255.0;
    }
#if MIR_MS
    const float z = tDepth.Load(p, 0);
#else
    const float z = tDepth.Load(int3(p, 0));
#endif
    const float m = z <= 0.0 ? 1024.0 : 1.0 / max(1e-4, z * k0.z + k0.w);
    return float4(tSide.Load(int3(p, 0)).rgb, saturate(log2(max(m, 1.0)) * 0.1));
}
#else
float4 PSDown(VO i) : SV_Target { // 4 x 4 of the finer mip: overlapping, so a bright dot does not jump from texel to texel
    const float2 d = k1.xy;
    return 0.25 * (tMip.SampleLevel(sL, i.uv + float2(-d.x, -d.y), 0) + tMip.SampleLevel(sL, i.uv + float2(d.x, -d.y), 0) +
                   tMip.SampleLevel(sL, i.uv + float2(-d.x, d.y), 0) + tMip.SampleLevel(sL, i.uv + float2(d.x, d.y), 0));
}
#endif
)";

// Descriptors of the block at kMirrorSrvSlot (internal.hpp): 0 = shadow map (csm.cpp), 1 = the mirror, all mips,
// 2 = its depth, 3 = the live reflections (device.cpp), 4 = the streets' water (street_water.cpp), 5.. = single mips,
// 11 = the multisampled scene colour.
constexpr std::uint32_t kSlotColor = kMirrorSrvSlot + 1u;
constexpr std::uint32_t kSlotDepth = kMirrorSrvSlot + 2u;
constexpr std::uint32_t kSlotMsaa = kMirrorSrvSlot + 11u;
constexpr std::uint32_t kSlotMips = kMirrorSrvSlot + 5u;

bool mirror_pipelines(HelloO3dRenderer::Impl& d) {
    auto& m = d.road_mirror;
    const UINT samples = (std::max)(1u, d.msaa_samples);
    if (m.grab_pso && m.down_pso && m.pso_samples == samples) return true;
    if (m.failed) return false;
    try {
        if (!m.root) {
            D3D12_DESCRIPTOR_RANGE r[2]{};
            D3D12_ROOT_PARAMETER p[3]{};
            for (UINT i = 0; i < 2; ++i) {
                r[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
                r[i].NumDescriptors = 1;
                r[i].BaseShaderRegister = i;
                p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                p[i].DescriptorTable.NumDescriptorRanges = 1;
                p[i].DescriptorTable.pDescriptorRanges = &r[i];
                p[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            }
            p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[2].Constants.Num32BitValues = 8;
            p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_STATIC_SAMPLER_DESC s{};
            s.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
            s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            s.MaxLOD = D3D12_FLOAT32_MAX;
            s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_ROOT_SIGNATURE_DESC rd{};
            rd.NumParameters = 3;
            rd.pParameters = p;
            rd.NumStaticSamplers = 1;
            rd.pStaticSamplers = &s;
            ComPtr<ID3DBlob> blob, err;
            throw_hr(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, blob.GetAddressOf(), err.GetAddressOf()),
                     "road mirror root signature");
            throw_hr(d.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                   IID_PPV_ARGS(m.root.GetAddressOf())),
                     "road mirror root signature");
        }
        const std::string grab_src = std::string("#define MIR_GRAB 1\n#define MIR_ENV 0\n#define MIR_MS ") + (samples > 1 ? "1\n" : "0\n") + kMirrorHlsl;
        const std::string down_src = std::string("#define MIR_GRAB 0\n#define MIR_ENV 0\n#define MIR_MS 0\n") + kMirrorHlsl;
        const auto make = [&](const std::string& src, const char* ps_name, bool grab, ComPtr<ID3D12PipelineState>& out) {
            const auto vs = compile_shader(src.c_str(), "VSMain", "vs_5_0");
            const auto ps = compile_shader(src.c_str(), ps_name, "ps_5_0");
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
            pd.pRootSignature = m.root.Get();
            pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
            pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
            pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            pd.RasterizerState.DepthClipEnable = TRUE;
            for (auto& b : pd.BlendState.RenderTarget) b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            pd.SampleMask = UINT_MAX;
            pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pd.NumRenderTargets = grab ? 2 : 1;
            pd.RTVFormats[0] = kMirColorFormat;
            if (grab) pd.RTVFormats[1] = kMirDepthFormat;
            pd.SampleDesc.Count = 1;
            out.Reset();
            throw_hr(d.device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(out.GetAddressOf())), "road mirror PSO");
        };
        make(grab_src, "PSGrab", true, m.grab_pso);
        if (!m.down_pso) make(down_src, "PSDown", false, m.down_pso);
        m.pso_samples = samples;
        return true;
    } catch (const std::exception& e) {
        m.failed = true; // (the road mirrors the sky's colour only)
        m.grab_pso.Reset();
        omsi::log::warn(std::string("road mirror: ") + e.what());
        return false;
    }
}

// The pipeline that puts a side of the live reflections in its place
bool env_pack_pipeline(HelloO3dRenderer::Impl& d) {
    const UINT samples = (std::max)(1u, d.msaa_samples);
    if (d.env_pack_pso && d.env_pack_samples == samples) return true;
    if (d.env_pack_samples == samples) return false; // (it failed once)
    d.env_pack_samples = samples;
    d.env_pack_pso.Reset();
    try {
        const std::string src = std::string("#define MIR_GRAB 0\n#define MIR_ENV 1\n#define MIR_MS ") + (samples > 1 ? "1\n" : "0\n") + kMirrorHlsl;
        const auto vs = compile_shader(src.c_str(), "VSMain", "vs_5_0");
        const auto ps = compile_shader(src.c_str(), "PSEnv", "ps_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = d.road_mirror.root.Get();
        pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pd.RasterizerState.DepthClipEnable = TRUE;
        for (auto& b : pd.BlendState.RenderTarget) b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pd.SampleMask = UINT_MAX;
        pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pd.NumRenderTargets = 1;
        pd.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_UNORM;
        pd.SampleDesc.Count = 1;
        throw_hr(d.device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(d.env_pack_pso.GetAddressOf())), "live reflections PSO");
        return true;
    } catch (const std::exception& e) {
        omsi::log::warn(std::string("live reflections: ") + e.what());
        return false;
    }
}

} // namespace

// With the scene's render targets (the GPU idle). The views always exist: the scene shaders name them.
void create_road_mirror(HelloO3dRenderer::Impl& d) {
    auto& m = d.road_mirror;
    m.valid = false;
    m.color.Reset();
    m.depth.Reset();
    m.w = m.h = m.mips = 0;
    if (!d.device || !d.srv_heap) return;
    const auto cpu_slot = [&](std::uint32_t slot) {
        return offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
    };
    const UINT w = (std::max)(1u, d.scene_w / 2u), h = (std::max)(1u, d.scene_h / 2u);
    UINT mips = 1;
    while (mips < HelloO3dRenderer::Impl::RoadMirror::kMaxMips && (std::min)(w, h) >> mips >= 8u) ++mips;

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w;
    rd.Height = h;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = static_cast<UINT16>(mips);
    rd.Format = kMirColorFormat;
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    HRESULT hr = d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                                   nullptr, IID_PPV_ARGS(m.color.GetAddressOf()));
    if (SUCCEEDED(hr)) {
        rd.MipLevels = 1;
        rd.Format = kMirDepthFormat;
        hr = d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                               nullptr, IID_PPV_ARGS(m.depth.GetAddressOf()));
    }
    if (SUCCEEDED(hr) && !m.rtv_heap) {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = HelloO3dRenderer::Impl::RoadMirror::kMaxMips + 1u; // the mips, then the depth
        hr = d.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(m.rtv_heap.GetAddressOf()));
    }
    if (FAILED(hr)) {
        m.color.Reset();
        m.depth.Reset();
        omsi::log::warn("road mirror: no memory for its picture");
    }

    // (a null view where there is no texture: reads as black, and gMirCfg.w = 0 keeps the shaders off it)
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Format = kMirDepthFormat;
    sv.Texture2D.MipLevels = 1;
    d.device->CreateShaderResourceView(m.depth.Get(), &sv, cpu_slot(kSlotDepth));
    sv.Format = kMirColorFormat;
    sv.Texture2D.MipLevels = m.color ? mips : 1u;
    d.device->CreateShaderResourceView(m.color.Get(), &sv, cpu_slot(kSlotColor));
    bind_env_atlas(d);
    bind_street_water(d);
    bind_room_pictures(d);
    bind_haze_picture(d);
    if (!m.color) return;
    m.w = w;
    m.h = h;
    m.mips = mips;
    m.rtv_stride = d.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const auto rtv0 = m.rtv_heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < mips; ++i) {
        sv.Texture2D.MostDetailedMip = i;
        sv.Texture2D.MipLevels = 1;
        d.device->CreateShaderResourceView(m.color.Get(), &sv, cpu_slot(kSlotMips + i));
        D3D12_RENDER_TARGET_VIEW_DESC rv{};
        rv.Format = kMirColorFormat;
        rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        rv.Texture2D.MipSlice = i;
        d.device->CreateRenderTargetView(m.color.Get(), &rv, offset_cpu_handle(rtv0, m.rtv_stride, i));
    }
    d.device->CreateRenderTargetView(m.depth.Get(), nullptr,
                                     offset_cpu_handle(rtv0, m.rtv_stride, HelloO3dRenderer::Impl::RoadMirror::kMaxMips));
    if (d.msaa_samples > 1 && d.msaa_color) {
        D3D12_SHADER_RESOURCE_VIEW_DESC ms{};
        ms.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        ms.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
        ms.Format = kMirColorFormat;
        d.device->CreateShaderResourceView(d.msaa_color.Get(), &ms, cpu_slot(kSlotMsaa));
    }
    // (made now, not in the frame the first drop falls or the first car mirrors)
    if (mirror_pipelines(d) && d.gfx.live_reflections) (void)env_pack_pipeline(d);
}

// The end of the frame's ShadowCB (gMirVP, gMirCfg, gMirCfg2): the mirror as it is before this frame is drawn.
void write_road_mirror_cb(HelloO3dRenderer::Impl& d) {
    if (!d.shadow_cb_cpu) return;
    const auto& m = d.road_mirror;
    struct {
        float bus[3][4];
        XMFLOAT4X4 vp;
        float cfg[4];
        float cfg2[4];
    } cb{};
    static_assert(kMirCbOffset + sizeof(cb) == HelloO3dRenderer::Impl::kShadowCbFrameBytes);
    if (m.valid) {
        cb.vp = m.vp_t;
        const auto& up = m.vp_t.m[1]; // (its length = 1 / tan(fov_y / 2))
        cb.cfg[0] = static_cast<float>(m.w);
        cb.cfg[1] = static_cast<float>(m.h);
        cb.cfg[2] = 0.5f * static_cast<float>(m.h) * std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
        cb.cfg[3] = static_cast<float>(m.mips);
    }
    if (d.sw.env_set && d.sw.env.shelter_on) {
        const auto& e = d.sw.env;
        const float bus[3][4] = {{e.shelter_c[0], e.shelter_c[1], e.shelter_c[2], 1.f},
                                 {e.shelter_half[0], e.shelter_half[1], e.shelter_half[2], 0.f},
                                 {e.shelter_fwd[0], e.shelter_fwd[1], 0.f, 0.f}};
        std::memcpy(cb.bus, bus, sizeof(bus));
    }
    const bool rain = d.sw.env_set && d.sw.env.precip_type == 1;
    cb.cfg2[0] = rain ? (std::clamp)(d.sw.env.precip_intensity * 2.f, 0.f, 1.f) : 0.f;
    float yscale = 1.7f;
    if (d.has_view_proj_) {
        const auto& up = d.view_proj_transposed_.m[1];
        yscale = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    }
    cb.cfg2[2] = d.env_live() ? 2.f * d.gfx.reflect_amount : 0.f;
    cb.cfg2[3] = static_cast<float>(d.gfx.tree_density) + 0.4f * sun_clouded(d);
    cb.cfg2[1] = 2.f / ((std::max)(yscale, 0.05f) * static_cast<float>((std::max)(1u, d.scene_h)));
    std::memcpy(d.shadow_cb_cpu + kMirCbOffset, &cb, sizeof(cb));
}

bool pack_env_side(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cl, int side, const DirectX::XMFLOAT4X4& vp_t, const float eye[3]) {
    auto& mr = d.mirrors[HelloO3dRenderer::Impl::kEnvRt];
    if (!cl || !mr.ready || !d.env_atlas || !d.env_rtv_heap || !mirror_pipelines(d) || !env_pack_pipeline(d)) return false;
    const auto& T = vp_t.m;
    const float f2 = T[3][0] * T[3][0] + T[3][1] * T[3][1] + T[3][2] * T[3][2];
    const float A = f2 > 1e-8f ? (T[2][0] * T[3][0] + T[2][1] * T[3][1] + T[2][2] * T[3][2]) / f2 : 0.f;
    const float B = T[2][3] - A * T[3][3];
    if (f2 < 1e-8f || std::fabs(B) < 1e-9f) return false;
    D3D12_RESOURCE_BARRIER b[2] = {
        dx12_transition_barrier(mr.depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        dx12_transition_barrier(d.env_atlas.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET)};
    cl->ResourceBarrier(2, b);
    const auto rtv = d.env_rtv_heap->GetCPUDescriptorHandleForHeapStart();
    cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    cl->SetGraphicsRootSignature(d.road_mirror.root.Get());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->SetPipelineState(d.env_pack_pso.Get());
    cl->SetGraphicsRootDescriptorTable(0, mr.srv_gpu);
    cl->SetGraphicsRootDescriptorTable(1, offset_gpu_handle(mr.srv_gpu, d.srv_stride, 1u));
    for (int pass = 0; pass < 2; ++pass) { // the side, then the three texels of where from
        const LONG x = pass ? side * 3 : (side % 3) * static_cast<LONG>(d.env_px), y = pass ? static_cast<LONG>(d.env_px * 2u) : (side / 3) * static_cast<LONG>(d.env_px);
        const LONG w = pass ? 3 : static_cast<LONG>(d.env_px), h = pass ? 1 : static_cast<LONG>(d.env_px);
        const D3D12_VIEWPORT v{static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h), 0.f, 1.f};
        const D3D12_RECT r{x, y, x + w, y + h};
        cl->RSSetViewports(1, &v);
        cl->RSSetScissorRects(1, &r);
        const float k[8] = {static_cast<float>(x), static_cast<float>(y), 1.f / B, -A / B, eye[0], eye[1], eye[2], static_cast<float>(pass)};
        cl->SetGraphicsRoot32BitConstants(2, 8, k, 0);
        cl->DrawInstanced(3, 1, 0, 0);
    }
    b[0] = dx12_transition_barrier(mr.depth.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    b[1] = dx12_transition_barrier(d.env_atlas.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cl->ResourceBarrier(2, b);
    return true;
}

// Takes the picture. scene_rt: without MSAA the scene is drawn into scene_color[frame] (else straight into the
// window's buffer, which cannot be read: no mirror then, the road shows the sky's colour).
void draw_road_mirror_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, bool scene_rt,
                           float vp_w, float vp_h) {
    auto& m = d.road_mirror;
    // (and what the drops and the mist on the player's windows bend and blur)
    const bool wanted = d.rain_wetness > 0.001f || d.sw.water_index_count > 0 || d.window_weather.mist > 0.5f ||
                        (d.sw.env_set && d.sw.env.precip_type == 1 && d.sw.env.shelter_on);
    const bool ms = d.msaa_samples > 1 && d.msaa_color;
    ID3D12Resource* const src = ms ? d.msaa_color.Get() : scene_rt ? d.scene_color[frame].Get() : nullptr;
    // 1 / w = depth * (1 / B) - A / B, from the projection's third and fourth columns
    const auto& T = d.view_proj_transposed_.m;
    const float f2 = T[3][0] * T[3][0] + T[3][1] * T[3][1] + T[3][2] * T[3][2]; // (0 = no perspective)
    const float A = f2 > 1e-8f ? (T[2][0] * T[3][0] + T[2][1] * T[3][1] + T[2][2] * T[3][2]) / f2 : 0.f;
    const float B = T[2][3] - A * T[3][3];
    if (!wanted || !cmd || !src || !m.color || !m.depth || !d.depth_buffer || d.depth_srv_gpu.ptr == 0 || d.main_rtv_cpu.ptr == 0 ||
        !d.has_view_proj_ || f2 < 1e-8f || std::fabs(B) < 1e-9f || !mirror_pipelines(d)) {
        m.valid = false;
        return;
    }
    const auto srv = [&](std::uint32_t slot) { return offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot); };
    const auto rtv0 = m.rtv_heap->GetCPUDescriptorHandleForHeapStart();
    const auto size_to = [&](UINT w, UINT h) {
        const D3D12_VIEWPORT v{0.f, 0.f, static_cast<float>(w), static_cast<float>(h), 0.f, 1.f};
        const D3D12_RECT r{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
        cmd->RSSetViewports(1, &v);
        cmd->RSSetScissorRects(1, &r);
    };
    D3D12_RESOURCE_BARRIER b[4] = {
        dx12_transition_barrier(src, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        dx12_transition_barrier(d.depth_buffer.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        dx12_transition_barrier(m.color.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
        dx12_transition_barrier(m.depth.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET)};
    cmd->ResourceBarrier(4, b);
    cmd->SetGraphicsRootSignature(m.root.Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const D3D12_CPU_DESCRIPTOR_HANDLE rt[2] = {rtv0, offset_cpu_handle(rtv0, m.rtv_stride, HelloO3dRenderer::Impl::RoadMirror::kMaxMips)};
    cmd->OMSetRenderTargets(2, rt, FALSE, nullptr);
    size_to(m.w, m.h);
    float k[8] = {vp_w / static_cast<float>(m.w), vp_h / static_cast<float>(m.h), 1.f / B, -A / B,
                  0.f, 0.f, static_cast<float>((std::max)(1u, d.msaa_samples)), 0.f};
    cmd->SetPipelineState(m.grab_pso.Get());
    cmd->SetGraphicsRootDescriptorTable(0, ms ? srv(kSlotMsaa) : d.scene_srv_gpu[frame]);
    cmd->SetGraphicsRootDescriptorTable(1, d.depth_srv_gpu);
    cmd->SetGraphicsRoot32BitConstants(2, 8, k, 0);
    cmd->DrawInstanced(3, 1, 0, 0);

    cmd->SetPipelineState(m.down_pso.Get());
    for (UINT i = 1; i < m.mips; ++i) {
        D3D12_RESOURCE_BARRIER mb =
            dx12_transition_barrier(m.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        mb.Transition.Subresource = i - 1u;
        cmd->ResourceBarrier(1, &mb);
        const D3D12_CPU_DESCRIPTOR_HANDLE to = offset_cpu_handle(rtv0, m.rtv_stride, i);
        cmd->OMSetRenderTargets(1, &to, FALSE, nullptr);
        size_to((std::max)(1u, m.w >> i), (std::max)(1u, m.h >> i));
        k[4] = 1.f / static_cast<float>((std::max)(1u, m.w >> (i - 1u)));
        k[5] = 1.f / static_cast<float>((std::max)(1u, m.h >> (i - 1u)));
        cmd->SetGraphicsRootDescriptorTable(0, srv(kSlotMips + i - 1u));
        cmd->SetGraphicsRoot32BitConstants(2, 8, k, 0);
        cmd->DrawInstanced(3, 1, 0, 0);
    }

    b[0] = dx12_transition_barrier(src, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    b[1] = dx12_transition_barrier(d.depth_buffer.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    b[2] = dx12_transition_barrier(m.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    b[2].Transition.Subresource = m.mips - 1u; // (the others are back already)
    b[3] = dx12_transition_barrier(m.depth.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd->ResourceBarrier(4, b);
    m.vp_t = d.view_proj_transposed_;
    m.valid = true;

    // the scene's own targets again for the passes that follow
    cmd->OMSetRenderTargets(1, &d.main_rtv_cpu, FALSE, &d.dsv_cpu);
    size_to(static_cast<UINT>(vp_w), static_cast<UINT>(vp_h));
    if (d.root_signature) cmd->SetGraphicsRootSignature(d.root_signature.Get());
}

} // namespace omsi::gfx::dx12
