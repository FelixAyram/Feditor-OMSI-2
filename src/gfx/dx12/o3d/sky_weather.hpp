#pragma once

// OMSI sky / clouds / stars / weather / water passes. Shared between sky.cpp (sky, stars, texture
// binding, environment) and water.cpp (water tiles, precipitation). Internal to the o3d renderer.

#include "gfx/dx12/hello_o3d_renderer.hpp"

#include <DirectXMath.h>
#include <atomic>
#include <memory>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <vector>

namespace omsi::gfx::dx12 {

using Microsoft::WRL::ComPtr;

// One constant block per pass per frame-in-flight. Layout is mirrored by kSwCbHlsl below (all
// float4 after the matrix, so no packing surprises). 13 float4 + float4x4 = 272 bytes.
struct SwCbCpu {
    DirectX::XMFLOAT4X4 view_proj; // same convention as the existing sky (row-vector mul in HLSL)
    float cam[4];                  // xyz camera, w time seconds
    float zenith[4];               // rgb zenith (fallback gradient), w night weight
    float horizon[4];              // rgb horizon, w dusk weight
    float sun_dir[4];              // xyz toward sun (ENU, Z-up), w sun intensity
    float sun_color[4];            // rgb
    float day_w[4];                // x day, y dusk, z night, w sun altitude (deg)
    float cloud0[4];               // x cover, y base altitude (m), z texture size (m), w texture slot index
    float cloud_wind[4];           // xy direction clouds move to, z speed (m/s), w cloud brightness
    float star[4];                 // x LST (rad), y latitude (rad), z viewport width px, w viewport height px
    float star_cfg[4];             // x star radius px, y star brightness, z moon intensity, w horizon haze
    float fog[4];                  // rgb fog colour, w density (1/m)
    float moon_dir[4];             // xyz toward moon
    float extra[4];                // x cloud alpha, y precip intensity, z precip type, w god-ray strength (corona pass: count)
    DirectX::XMFLOAT4X4 inv_vp;    // inverse view-projection (same transposed convention), for light shafts
    float shaft[4];               // x steps, y scatter strength, z max distance (m), w HG g
    float shaft2[4];              // x side-visibility floor, y dust density modulation, z dust drift speed
    float shaft3[4];              // x ground height (m)
};
static_assert(sizeof(SwCbCpu) == 384, "SwCbCpu layout must match kSwCbHlsl");

inline constexpr std::uint32_t kSwCbStride = 16384; // CBV alignment 256; 16 KB: the corona pass's list (256 x 48 B) follows the common part
inline constexpr std::uint32_t kSwPassSky = 0;
inline constexpr std::uint32_t kSwPassWater = 1;
inline constexpr std::uint32_t kSwPassPrecip = 2;
inline constexpr std::uint32_t kSwPassCorona = 3;
inline constexpr std::uint32_t kSwPassShafts = 4;
inline constexpr std::uint32_t kSwPassEnv = 5; // the sky of the live reflections
inline constexpr std::uint32_t kSwPassView = 6; // and of the editor's second view
inline constexpr std::uint32_t kSwPassHaze = 7; // the sky low over the horizon, as a picture
inline constexpr std::uint32_t kSwPassCount = 8;
inline constexpr std::uint32_t kSwCoronaMax = 256; // lit lamps' glows a frame (3 float4 each): vehicles, traffic lights, street lamps
static_assert(sizeof(SwCbCpu) + kSwCoronaMax * 48u <= kSwCbStride);
// Shader-visible SRV table (contiguous, see sky.cpp): day, dusk, night, cumulus1, cumulus3, ovc1, ovc2,
// water base, water bump, water envmap.
inline constexpr std::uint32_t kSwTexCount = 10;
inline constexpr std::uint32_t kSwTexDay = 0, kSwTexDusk = 1, kSwTexNight = 2;
inline constexpr std::uint32_t kSwTexCloudFirst = 3; // cloud_type 1..4 -> 3..6
inline constexpr std::uint32_t kSwTexWaterBase = 7, kSwTexWaterBump = 8, kSwTexWaterEnv = 9;
inline constexpr std::uint32_t kSwPrecipMax = 60000; // raindrops in a downpour (each a faint streak, see kPrecipBody)
inline constexpr std::uint32_t kSwSnowMax = 24000;    // flakes in a heavy snowfall

inline constexpr char kSwCbHlsl[] = R"(
cbuffer SwCB : register(b0) {
    float4x4 gViewProj;
    float4 gCam;        // xyz cam, w time
    float4 gZenith;     // rgb, w night
    float4 gHorizon;    // rgb, w dusk
    float4 gSunDir;     // xyz, w sun intensity
    float4 gSunColor;   // rgb
    float4 gDayW;       // x day, y dusk, z night, w sun alt deg
    float4 gCloud0;     // x cover, y base m, z tex m, w tex index
    float4 gCloudWind;  // xy dir to, z speed, w brightness
    float4 gStar;       // x lst, y lat, z vp w, w vp h
    float4 gStarCfg;    // x star radius px, y star brightness, z moon intensity, w haze
    float4 gFog;        // rgb, w density
    float4 gMoonDir;    // xyz
    float4 gExtra;      // x cloud alpha, y precip intensity, z precip type, w god-ray strength (corona pass: count)
    float4x4 gInvViewProj;
    float4 gShaftCfg;   // x steps, y scatter strength, z max distance, w HG g
    float4 gShaftCfg2;  // x side floor, y dust modulation, z dust drift, w debug (raw visibility)
    float4 gShaftCfg3;  // x ground height
    float4 gCorona[768]; // corona pass: per glow pos+size, dir (w: 0 omni, 1 directional, 2 street lamp, 3 / 4 signal omni / directional), rgb+intensity
};
Texture2D gTex[10] : register(t0);
SamplerState gSamp : register(s0);
float swHash(uint n) {
    n = (n ^ 61u) ^ (n >> 16u);
    n *= 9u;
    n = n ^ (n >> 4u);
    n *= 0x27d4eb2du;
    n = n ^ (n >> 15u);
    return float(n & 0x00ffffffu) / 16777216.0;
}
)";

// Per-renderer GPU state for the sky/weather/water passes.
struct SkyWeatherGpu {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> sky_pso;
    ComPtr<ID3D12PipelineState> stars_pso;
    ComPtr<ID3D12PipelineState> haze_pso;
    ComPtr<ID3D12Resource> haze_tex; // all round x 0..27 degrees up
    ComPtr<ID3D12DescriptorHeap> haze_rtv;
    ComPtr<ID3D12PipelineState> water_pso;
    ComPtr<ID3D12PipelineState> precip_pso;
    ComPtr<ID3D12PipelineState> corona_pso;
    ComPtr<ID3D12PipelineState> shaft_pso;
    ComPtr<ID3D12PipelineState> shaft_pso_ms;        // MSAA scene depth (Texture2DMS, sample 0)
    ComPtr<ID3D12PipelineState> shaft_debug_pso_ms;
    ComPtr<ID3D12PipelineState> shaft_debug_pso; // same shader, no blending (debug readouts)
    // The march is drawn into a half-size picture and laid over the scene with an edge-aware upsample: a quarter
    // of the rays, the same beams (full size it was 4.6 of the 11 ms of an Ultra frame).
    ComPtr<ID3D12PipelineState> shaft_half_pso;
    ComPtr<ID3D12PipelineState> shaft_up_pso;
    ComPtr<ID3D12PipelineState> shaft_up_1x_pso; // the same over the resolved picture
    ComPtr<ID3D12Resource> shaft_tex;
    ComPtr<ID3D12DescriptorHeap> shaft_rtv_heap;
    std::deque<ComPtr<ID3D12Resource>> shaft_retired;
    std::uint32_t shaft_w = 0, shaft_h = 0;
    bool pipelines_ready = false;

    ComPtr<ID3D12Resource> cb_ring; // kFrameCount * kSwPassCount * kSwCbStride
    std::uint8_t* cb_cpu = nullptr;

    // Sky dome (unit sphere, scaled in the shader).
    ComPtr<ID3D12Resource> dome_vb;
    ComPtr<ID3D12Resource> dome_ib;
    D3D12_VERTEX_BUFFER_VIEW dome_vbv{};
    D3D12_INDEX_BUFFER_VIEW dome_ibv{};
    std::uint32_t dome_index_count = 0;

    // Star catalogue (instanced quads: per-instance RA, Dec, brightness).
    ComPtr<ID3D12Resource> star_vb;
    D3D12_VERTEX_BUFFER_VIEW star_vbv{};
    std::uint32_t star_count = 0;

    // Water: rebuilt on set_water_quads; old buffers kept alive for in-flight frames.
    ComPtr<ID3D12Resource> water_vb;
    ComPtr<ID3D12Resource> water_ib;
    D3D12_VERTEX_BUFFER_VIEW water_vbv{};
    D3D12_INDEX_BUFFER_VIEW water_ibv{};
    std::uint32_t water_index_count = 0;
    std::deque<ComPtr<ID3D12Resource>> retired_water;

    // Reserved contiguous SRV block (kSwTexCount) in the main shader-visible heap.
    std::uint32_t tex_base_slot = 0;
    D3D12_GPU_DESCRIPTOR_HANDLE tex_table{};
    bool textures_ready = false;
    std::uint32_t tex_attempts = 0;
    std::shared_ptr<std::atomic<bool>> tex_read; // a worker has read the pictures (null: not asked yet)
    std::uint32_t tex_ok = 0; // bit i: texture i of the block is the real one, not the white 1x1

    HelloO3dRenderer::SkyEnvironment env{};
    bool env_set = false;
    bool stars_ready = false;
};

} // namespace omsi::gfx::dx12
