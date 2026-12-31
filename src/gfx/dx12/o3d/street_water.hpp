#pragma once
// The rain's water on the streets on the card (street_water.cpp): the picture the simulation makes (mod_street_water),
// read by the road's shader (street_water_hlsl.inc), and the surface drawn where it stands deep.

#include "gfx/dx12/hello_o3d_renderer.hpp"

#include <d3d12.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace omsi::gfx::dx12 {

struct StreetWaterGpu {
    static constexpr std::uint32_t kFrames = HelloO3dRenderer::kSwapchainBuffers;
    static constexpr std::uint32_t kMaxDrops = 512;
    static constexpr std::uint32_t kMaxBlocks = 1024;
    // made by a worker: the shaders are not compiled in the picture the first puddle shows in
    struct Pipelines {
        std::atomic<int> state{0}; // 0 under way, 1 there, -1 failed
        Microsoft::WRL::ComPtr<ID3D12PipelineState> surface, drops;
    };

    std::shared_ptr<const HelloO3dRenderer::StreetWaterPicture> picture; // what is to be seen, null: nothing
    std::vector<HelloO3dRenderer::StreetWaterDrop> drops;

    Microsoft::WRL::ComPtr<ID3D12Resource> tex;
    std::uint32_t n = 0;       // its cells a side
    const void* shown = nullptr; // the picture that is in it
    bool failed = false;       // the card cannot: the painted puddles stay
    Microsoft::WRL::ComPtr<ID3D12Resource> upload[kFrames];
    std::uint8_t* upload_cpu[kFrames]{};
    std::shared_ptr<const HelloO3dRenderer::StreetWaterPicture> in_tex; // (keeps `shown` alive: no other gets its address)

    Microsoft::WRL::ComPtr<ID3D12Resource> ring; // each frame's constants, blocks and drops
    std::uint8_t* ring_cpu = nullptr;
    Microsoft::WRL::ComPtr<ID3D12Resource> ib;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
    std::shared_ptr<Pipelines> pipes;
    std::uint32_t pipes_samples = 0;

    // the stopwatch (GPU ms, averaged into the log)
    bool copied[kFrames]{}, drew[kFrames]{};
    double copy_ms = 0.0, draw_ms = 0.0, worst_ms = 0.0;
    std::uint32_t copies = 0, draws = 0, pictures = 0;
};

} // namespace omsi::gfx::dx12
