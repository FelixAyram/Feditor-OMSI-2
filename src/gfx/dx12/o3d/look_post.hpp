#pragma once

// The picture passes between the resolved 3D scene and the interface: FXAA, contact shadows (SSAO), bloom,
// colour grading, sharpening, scaling to the window and the still-camera accumulation. Own root signature,
// descriptor heaps and targets.

#include "omsi/graphics_settings.hpp"

#include <DirectXMath.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>

namespace omsi::gfx::dx12 {

class LookPost {
public:
    static constexpr UINT kScenes = 4; // room for the renderer's back buffers

    struct Frame {
        ID3D12GraphicsCommandList* cmd = nullptr;
        ID3D12Resource* scene = nullptr; // resolved scene, RENDER_TARGET in and out
        UINT scene_index = 0;
        ID3D12Resource* depth = nullptr; // DEPTH_WRITE in and out
        bool depth_readable = false;     // comes in as DEPTH_READ | PIXEL_SHADER_RESOURCE instead (goes out DEPTH_WRITE)
        ID3D12Resource* back = nullptr;  // PRESENT in, RENDER_TARGET out
        D3D12_CPU_DESCRIPTOR_HANDLE back_rtv{};
        DirectX::XMFLOAT4X4 view_proj_transposed{};
        bool perspective = false; // has a camera (contact shadows need one)
        bool smaa_done = false;   // the scene is in smaa_target() already
        int accum = 0;            // 0 = no accumulation, n = the n-th still frame (1 starts over)
    };

    bool init(ID3D12Device* device);
    // scene_w x scene_h: the scene targets; win_w x win_h: the window
    bool create_targets(ID3D12Resource* const* scenes, UINT scene_count, ID3D12Resource* depth, UINT samples, UINT scene_w,
                        UINT scene_h, UINT win_w, UINT win_h);
    void release_targets();
    [[nodiscard]] bool ready_to_scale() const { return ready_; }
    [[nodiscard]] bool ready() const { return ready_ && targets_; }
    // SMAA writes here (RENDER_TARGET state) when the picture passes follow it
    [[nodiscard]] ID3D12Resource* smaa_target() const { return post_.Get(); }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE smaa_rtv() const { return rtv(kPost); }
    void record(const Frame& f, const GraphicsSettings& g);

private:
    enum Tex : UINT { kPost, kLinZ, kAoA, kAoB, kB0, kB1, kB2, kB3, kAccum, kTexCount };
    enum Pso : UINT { pFxaa, pLinZ, pLinZMs, pAo, pAoBlur, pPrefilter, pDown, pUp, pFinal, pFinalAccum, pCopy, kPsoCount };
    template <class T> using ComPtr = Microsoft::WRL::ComPtr<T>;

    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE rtv(UINT i) const;
    [[nodiscard]] D3D12_GPU_DESCRIPTOR_HANDLE srv(UINT i) const;
    void to(ID3D12GraphicsCommandList* c, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) const;
    void pass(ID3D12GraphicsCommandList* c, Pso p, D3D12_CPU_DESCRIPTOR_HANDLE target, UINT w, UINT h, UINT t0, UINT t1, UINT t2,
              const float* k) const;

    ID3D12Device* device_ = nullptr;
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12PipelineState> pso_[kPsoCount];
    ComPtr<ID3D12DescriptorHeap> rtv_heap_, srv_heap_;
    ComPtr<ID3D12Resource> tex_[kTexCount];
    ComPtr<ID3D12Resource>& post_ = tex_[kPost];
    UINT w_[kTexCount]{}, h_[kTexCount]{};
    UINT rtv_inc_ = 0, srv_inc_ = 0;
    UINT scene_w_ = 0, scene_h_ = 0, win_w_ = 0, win_h_ = 0, samples_ = 1;
    bool ready_ = false, targets_ = false;
    std::uint32_t frame_ = 0;
};

} // namespace omsi::gfx::dx12
