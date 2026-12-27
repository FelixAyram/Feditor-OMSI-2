#pragma once
// Upscalers that build the picture out of several frames: AMD FSR 3.1 (third_party/fsr31, its DLL beside the program), and
// what any of them needs from the renderer. NVIDIA DLSS (gfx/streamline.cpp) is not part of this program: it is there for whoever
// has an RTX card and puts NVIDIA's files beside it; its entry in Ajustes is grey otherwise and says why. The plain enlargement and FSR 1 (one frame each) are in dx12/o3d/look_post.cpp, the frames of
// this one in dx12/o3d/temporal.cpp.

#include <DirectXMath.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <memory>

namespace omsi::gfx::upscale {

enum class Kind { Fsr, Dlss };

struct Status {
    bool usable = false;
    const char* why = ""; // Spanish, for i18n::tr_lit; "" when usable
};
// Asked of the disk once; cheap afterwards.
const Status& status(Kind kind);
// It broke: not usable from here on, and this is why.
void refuse(Kind kind, const char* why);
// (Fsr) Does its library take this card? Tried once; a no is status(kind)'s from then on. (Dlss: streamline::start)
bool works(Kind kind, ID3D12Device* device);

// Where in the pixel frame n is drawn (Halton 2, 3), in pixels -0.5..0.5; frames(): after how many it starts over.
int jitter_frames(float render_w, float window_w);
DirectX::XMFLOAT2 jitter(int n, int frames);

// How the camera moved since the picture before.
class CameraMotion {
public:
    struct View {
        DirectX::XMFLOAT4X4 rot_proj_transposed{}; // the view turned about an eye at 0, times the projection, without jitter
        double eye[3]{};                           // where that eye is
        float forward[3]{};
        float fov_y = 0.f;
        double time_s = 0.0;
    };
    // Once per frame drawn. The history is worthless (reset() is true) on the first one, after a jump or a cut of the camera,
    // another field of view, or a pause in which it moved. (Another drawn size keeps it: the upscalers take that.)
    void step(const View& now);
    void forget() { have_ = false; }
    [[nodiscard]] bool reset() const { return reset_; }
    [[nodiscard]] float frame_ms() const { return ms_; }
    // clip space now -> clip space of the picture before, for row vectors
    [[nodiscard]] const DirectX::XMFLOAT4X4& to_previous() const { return to_prev_; }

private:
    View was_{};
    DirectX::XMFLOAT4X4 to_prev_{};
    float ms_ = 16.f;
    bool have_ = false, reset_ = true;
};

// Draws the motion of the pixels (R16G16_FLOAT, in uv) out of the scene's depth.
class MotionPass {
public:
    bool init(ID3D12Device* device);
    bool resize(UINT w, UINT h, ID3D12Resource* depth, UINT samples); // the card idle
    // depth: PIXEL_SHADER_RESOURCE. motion(): NON_PIXEL_SHADER_RESOURCE in and out. Leaves its own heap and root signature set.
    void record(ID3D12GraphicsCommandList* cmd, const DirectX::XMFLOAT4X4& to_previous, UINT drawn_w, UINT drawn_h);
    [[nodiscard]] ID3D12Resource* motion() const { return tex_.Get(); }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE rtv() const { return rtv_->GetCPUDescriptorHandleForHeapStart(); }

private:
    template <class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12PipelineState> pso_[2]; // one sample, several
    ComPtr<ID3D12DescriptorHeap> rtv_, srv_;
    ComPtr<ID3D12Resource> tex_;
    UINT samples_ = 1;
};

struct Frame {
    ID3D12GraphicsCommandList* cmd = nullptr;
    // (all of them NON_PIXEL_SHADER_RESOURCE, in and out)
    ID3D12Resource* color = nullptr;    // the scene as shown (sRGB numbers), one sample, in a corner of drawn_w x drawn_h
    ID3D12Resource* depth = nullptr;    // reverse-Z: 1 near, 0 far
    ID3D12Resource* motion = nullptr;   // MotionPass
    ID3D12Resource* reactive = nullptr; // 0..1, how little the history counts; may be null
    ID3D12Resource* output = nullptr;   // the window's size, UNORDERED_ACCESS in and out
    UINT drawn_w = 0, drawn_h = 0, window_w = 0, window_h = 0;
    DirectX::XMFLOAT2 jitter{}; // pixels
    float frame_ms = 16.f, near_m = 0.1f, far_m = 1e6f, fov_y = 0.8f;
    bool reset = false;
    // (Dlss) from this picture's clip space to the one before's, without jitter; where the camera looks
    DirectX::XMFLOAT4X4 to_previous{};
    DirectX::XMFLOAT3 forward{0.f, 1.f, 0.f};
};

class Upscaler {
public:
    virtual ~Upscaler() = default;
    // False: the output is worth nothing (the caller enlarges the frame its own way). Sets a descriptor heap of its own.
    virtual bool record(const Frame& f) = 0;
};
// Null unless status(kind).usable, and also when its library refuses this card. Made and let go with the card idle.
std::unique_ptr<Upscaler> make(Kind kind, ID3D12Device* device, UINT scene_w, UINT scene_h, UINT window_w, UINT window_h);

} // namespace omsi::gfx::upscale
