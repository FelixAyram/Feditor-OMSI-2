#pragma once
// The frames of an upscaler that builds its picture out of several (gfx/upscale.hpp): the scene drawn a part of a pixel
// off, the motion of everything in it, and the enlarging itself. On only while that upscaler is chosen and usable.

#include "gfx/upscale.hpp"

#include <DirectXMath.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace omsi::gfx::dx12 {

struct GpuMeshChunk;

class Temporal {
public:
    bool on = false;     // the scene's pipelines and targets are made for it (one sample)
    upscale::Kind kind = upscale::Kind::Fsr; // whose it is, while on
    bool failed = false; // it broke here: not tried again until another upscaler is chosen
    float sway_time = 0.f; // gTime of the frame being drawn

    // What a view needs to say where a point is on the screen (set_view_exact)
    struct View {
        DirectX::XMFLOAT4X4 rot_proj_transposed{};
        float eye_hi[3]{}, eye_lo[3]{};
    };
    struct Frame {
        ID3D12GraphicsCommandList* cmd = nullptr;
        UINT frame = 0;                   // of the scene's targets
        ID3D12Resource* scene = nullptr;  // PIXEL_SHADER_RESOURCE in and out, as color
        ID3D12Resource* color = nullptr;  // what is enlarged: the scene, or it with its contact shadows
        ID3D12Resource* depth = nullptr;  // DEPTH_WRITE in and out
        ID3D12Resource* output = nullptr; // UNORDERED_ACCESS in and out
        const std::vector<GpuMeshChunk>* chunks = nullptr;
        const std::vector<std::size_t>* visible = nullptr;
        // the crown a tree is drawn with instead of its boards, how many of its indices and where (its world matrix)
        std::function<const GpuMeshChunk*(const GpuMeshChunk&, UINT&, DirectX::XMFLOAT4X4&)> crown;
        float eye[3]{}, wind[2]{};
    };

    // The card idle, once the scene's targets are there. Without it (false) the scene is enlarged the plain ways.
    bool create(ID3D12Device* device, ID3D12Resource* const* scenes, UINT scene_count, ID3D12Resource* depth, UINT scene_w, UINT scene_h,
                UINT win_w, UINT win_h);
    void release();
    [[nodiscard]] bool ready() const { return up_ != nullptr && !failed; }

    // same: nothing changed since the frame before. True while the picture still gets better by drawing it again.
    bool settling(bool same) {
        still_ = same ? still_ + 1 : 0;
        if (still_ > 1000) still_ = 1000;
        return still_ < 2 * frames_;
    }
    // The frame's view, which comes back in both matrices with its jitter in it
    void begin(DirectX::XMFLOAT4X4& view_proj_transposed, DirectX::XMFLOAT4X4& view_rot_proj_transposed, const float eye_hi[3],
               const float eye_lo[3], const float forward[3], float fov_y, UINT drawn_w, UINT drawn_h);
    void forget(); // (a frame drawn without it)
    // The scene (RENDER_TARGET in and out) before what leaves no depth is blended over it
    void keep_solid(ID3D12GraphicsCommandList* cmd, ID3D12Resource* scene);
    // The picture at the window's size into f.output. Leaves its own descriptor heap and root signatures set.
    bool enlarge(const Frame& f);

private:
    template <class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    bool init(ID3D12Device* device);
    void objects(const Frame& f);
    struct Was { // where a vehicle's mesh was
        std::uint64_t frame = 0;
        D3D12_GPU_VIRTUAL_ADDRESS mesh = 0;
        DirectX::XMFLOAT4X4 world{};
        float lo[3]{};
    };

    ComPtr<ID3D12Device> device_;
    std::unique_ptr<upscale::Upscaler> up_;
    upscale::MotionPass motion_;
    upscale::CameraMotion camera_;
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12PipelineState> object_, reactive_pso_;
    ComPtr<ID3D12DescriptorHeap> rtv_, srv_;
    ComPtr<ID3D12Resource> reactive_, solid_;
    UINT srv_inc_ = 0;
    UINT win_w_ = 0, win_h_ = 0, drawn_w_ = 0, drawn_h_ = 0;
    View now_{}, before_{};
    float fov_y_ = 0.8f, sway_before_ = 0.f, forward_[3]{0.f, 1.f, 0.f};
    DirectX::XMFLOAT2 jitter_{}; // pixels
    int n_ = 0, frames_ = 8, still_ = 0;
    bool solid_kept_ = false, inited_ = false;
    bool stand_in_ = false; // FSR 3.1 in DLSS's place, for sizes it has no mode for
    std::uint64_t frame_ = 0;
    std::unordered_map<std::uint32_t, Was> was_;
};

} // namespace omsi::gfx::dx12
