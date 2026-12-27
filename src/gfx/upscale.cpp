#include "gfx/upscale.hpp"

#include "gfx/dx12/shader_cache.hpp"
#include "gfx/gpu_choice.hpp"
#include "gfx/streamline.hpp"
#include "omsi/logger.hpp"

#include "../../third_party/fsr31/include/ffx_api/dx12/ffx_api_dx12.h"
#include "../../third_party/fsr31/include/ffx_api/ffx_upscale.h"

#include <windows.h>

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

namespace omsi::gfx::upscale {
namespace {

using namespace DirectX;
using Microsoft::WRL::ComPtr;

const char* const kMotionHlsl =
#include "gfx/upscale_motion_hlsl.inc"
    ;

std::filesystem::path beside_exe(const wchar_t* name) {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path() / name;
}

// Only the file beside the program, never one found along the way.
HMODULE load(const wchar_t* name) {
    const auto p = beside_exe(name);
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return nullptr;
    return LoadLibraryExW(p.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}

// FSR 3.1's entry points (amd_fidelityfx_dx12.dll of the FidelityFX SDK 1.1.4)
struct FsrDll {
    PfnFfxCreateContext create = nullptr;
    PfnFfxDestroyContext destroy = nullptr;
    PfnFfxDispatch dispatch = nullptr;
    bool found = false;
    [[nodiscard]] bool whole() const { return create && destroy && dispatch; }
};
const FsrDll& fsr_dll() {
    static const FsrDll s = [] {
        FsrDll d;
        HMODULE m = load(L"amd_fidelityfx_dx12.dll"); // (kept until the program ends)
        if (!m) return d;
        d.found = true;
        d.create = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(m, "ffxCreateContext"));
        d.destroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(m, "ffxDestroyContext"));
        d.dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(m, "ffxDispatch"));
        return d;
    }();
    return s;
}

// It is somebody else's library: a crash in it is a no, never the end of the editor.
constexpr ffxReturnCode_t kFell = 0xFE11u;
ffxReturnCode_t guarded_create(ffxContext* ctx, ffxCreateContextDescHeader* desc) {
    __try {
        return fsr_dll().create(ctx, desc, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return kFell;
    }
}
ffxReturnCode_t guarded_dispatch(ffxContext* ctx, const ffxDispatchDescHeader* desc) {
    __try {
        return fsr_dll().dispatch(ctx, desc);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return kFell;
    }
}

Status look() {
    if (!fsr_dll().found) return {false, "Falta amd_fidelityfx_dx12.dll junto al programa."};
    if (!fsr_dll().whole()) return {false, "amd_fidelityfx_dx12.dll no es de una versión compatible."};
    return {true, ""};
}
const char* g_dlss_no = nullptr; // it was tried, and this came of it
Status& status_of(const Kind kind) {
    static Status s_fsr = look(), s_dlss;
    if (kind == Kind::Fsr) return s_fsr;
    const char* const no = g_dlss_no ? g_dlss_no : streamline::missing(); // (each time: the card is known once the renderer is up)
    s_dlss = {!*no, no};
    return s_dlss;
}

class Fsr31 final : public Upscaler {
public:
    ~Fsr31() override {
        if (ctx_) (void)fsr_dll().destroy(&ctx_, nullptr);
    }
    bool init(ID3D12Device* device, const UINT scene_w, const UINT scene_h, const UINT window_w, const UINT window_h) {
        device_ = device;
        ffxCreateBackendDX12Desc backend{};
        backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        backend.device = device;
        ffxCreateContextDescUpscale desc{};
        desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        desc.header.pNext = &backend.header;
        desc.flags = FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION | FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
        desc.maxRenderSize = {scene_w, scene_h};
        desc.maxUpscaleSize = {window_w, window_h};
        const ffxReturnCode_t rc = guarded_create(&ctx_, &desc.header);
        if (rc == FFX_API_RETURN_OK && ctx_) return true;
        log::warn("FSR 3.1: no context for this card, code " + std::to_string(rc));
        ctx_ = nullptr;
        if (rc == kFell) gpu::upscaler_failed();
        return false;
    }
    bool record(const Frame& f) override {
        if (!ctx_ || !f.cmd || !f.color || !f.depth || !f.motion || !f.output) return false;
        ffxDispatchDescUpscale d{};
        d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        d.commandList = f.cmd;
        d.color = ffxApiGetResourceDX12(f.color);
        d.depth = ffxApiGetResourceDX12(f.depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.motionVectors = ffxApiGetResourceDX12(f.motion);
        d.reactive = ffxApiGetResourceDX12(f.reactive);
        d.output = ffxApiGetResourceDX12(f.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        d.jitterOffset = {f.jitter.x, f.jitter.y};
        d.motionVectorScale = {static_cast<float>(f.drawn_w), static_cast<float>(f.drawn_h)}; // (they come in uv)
        d.renderSize = {f.drawn_w, f.drawn_h};
        d.upscaleSize = {f.window_w, f.window_h};
        d.enableSharpening = false; // (the picture passes sharpen after it)
        d.frameTimeDelta = f.frame_ms;
        d.preExposure = 1.f;
        d.reset = f.reset;
        d.cameraNear = f.near_m;
        d.cameraFar = f.far_m;
        d.cameraFovAngleVertical = f.fov_y;
        d.viewSpaceToMetersFactor = 1.f;
        d.flags = FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
        const ffxReturnCode_t rc = guarded_dispatch(&ctx_, &d.header);
        if (rc != FFX_API_RETURN_OK) log::warn("FSR 3.1: dispatch failed, code " + std::to_string(rc));
        if (rc == kFell) {
            ctx_ = nullptr; // (whatever is left of it: not touched again)
            gpu::upscaler_failed();
        }
        static int s_drawn = 0; // (the card draws these later: what goes wrong there shows some pictures after)
        if (rc == FFX_API_RETURN_OK && s_drawn < 90 && ++s_drawn == 90) gpu::upscaler_fine();
        return rc == FFX_API_RETURN_OK;
    }

private:
    ComPtr<ID3D12Device> device_; // (its library keeps the bare pointer)
    ffxContext ctx_ = nullptr;
};

float halton(int i, const int b) {
    float f = 1.f, r = 0.f;
    for (; i > 0; i /= b) {
        f /= static_cast<float>(b);
        r += f * static_cast<float>(i % b);
    }
    return r;
}

} // namespace

const Status& status(const Kind kind) { return status_of(kind); }

void refuse(const Kind kind, const char* why) {
    if (kind == Kind::Dlss) g_dlss_no = why;
    else status_of(kind) = {false, why};
}

bool works(const Kind kind, ID3D12Device* device) {
    Status& s = status_of(kind);
    if (!device) return false;
    if (!s.usable) {
        static bool s_said = false;
        if (!std::exchange(s_said, true)) log::warn(std::string("FSR 3.1 not used, enlarging with FSR 1: ") + s.why);
        return false;
    }
    static bool s_tried = false; // (FSR 3.1 is the only one that gets here)
    if (s_tried) return true;
    s_tried = true;
    if (gpu::upscaler_off()) {
        s = {false, "FSR 3.1 cerró el editor la última vez: queda apagado hasta la próxima versión o hasta que vuelvas a elegir la placa."};
        log::warn("FSR 3.1 not used: it ended the editor in an earlier try");
        return false;
    }
    gpu::upscaler_try();
    if (!Fsr31{}.init(device, 640, 360, 960, 540)) s = {false, "Esta placa de video o su controlador no aceptan FSR 3.1."}, gpu::upscaler_fine();
    return s.usable;
}

int jitter_frames(const float render_w, const float window_w) {
    const float k = window_w / (std::max)(1.f, render_w);
    return (std::clamp)(static_cast<int>(std::ceil(8.f * k * k)), 8, 72);
}

XMFLOAT2 jitter(const int n, const int frames) {
    const int i = n % (std::max)(1, frames) + 1;
    return {halton(i, 2) - 0.5f, halton(i, 3) - 0.5f};
}

void CameraMotion::step(const View& now) {
    const XMMATRIX cur = XMMatrixTranspose(XMLoadFloat4x4(&now.rot_proj_transposed));
    XMVECTOR det{};
    const XMMATRIX inv = XMMatrixInverse(&det, cur);
    double moved = 0.0;
    float d[3]{}, turn = 0.f;
    for (int k = 0; k < 3; ++k) {
        const double x = now.eye[k] - was_.eye[k]; // (in doubles: a map is kilometres wide, a frame's move millimetres)
        d[k] = static_cast<float>(x);
        moved += x * x;
        turn += now.forward[k] * was_.forward[k];
    }
    const double dt = now.time_s - was_.time_s;
    const float dv = XMVectorGetX(det);
    const bool solvable = std::isfinite(dv) && dv != 0.f;
    // 250 km/h is 70 m/s; anything well past it, or a turn of over 40 degrees in one frame, is a cut
    const bool cut = moved > (std::max)(9.0, 300.0 * dt * 300.0 * dt) || turn < 0.766f;
    // (a picture kept while nothing moves is drawn again twice a second: that pause is none)
    const bool paused = dt > 0.5 && (moved > 1e-6 || turn < 0.999999f);
    reset_ = !have_ || !solvable || cut || dt <= 0.0 || paused || std::fabs(now.fov_y - was_.fov_y) > 0.02f;
    ms_ = static_cast<float>((std::clamp)(have_ ? dt * 1000.0 : 16.0, 1.0, 100.0));
    XMMATRIX to = XMMatrixIdentity();
    if (!reset_) to = inv * XMMatrixTranslation(d[0], d[1], d[2]) * XMMatrixTranspose(XMLoadFloat4x4(&was_.rot_proj_transposed));
    XMStoreFloat4x4(&to_prev_, to);
    was_ = now;
    have_ = solvable;
}

bool MotionPass::init(ID3D12Device* device) {
    device_ = device;
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER rp[2]{};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = 20;
    rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable.NumDescriptorRanges = 1;
    rp[1].DescriptorTable.pDescriptorRanges = &range;
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 2;
    rs.pParameters = rp;
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()))))
        return false;
    const auto compile = [](const char* entry, const char* target, const bool ms) {
        const D3D_SHADER_MACRO defs[] = {{"MS_DEPTH", "1"}, {nullptr, nullptr}};
        ComPtr<ID3DBlob> out, e;
        if (FAILED(dx12::shader_cache::compile(kMotionHlsl, ms ? defs : nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &out, &e))) {
            log::warn(std::string("motion pass: ") + (e ? static_cast<const char*>(e->GetBufferPointer()) : "?"));
            out.Reset();
        }
        return out;
    };
    const auto vs = compile("VSMain", "vs_5_0", false);
    if (!vs) return false;
    for (int ms = 0; ms < 2; ++ms) {
        const auto ps = compile("PSMotion", "ps_5_0", ms != 0);
        if (!ps) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root_.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = DXGI_FORMAT_R16G16_FLOAT;
        p.SampleDesc.Count = 1;
        if (FAILED(device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(pso_[ms].ReleaseAndGetAddressOf())))) return false;
    }
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.NumDescriptors = 1;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(rtv_.ReleaseAndGetAddressOf())))) return false;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    return SUCCEEDED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(srv_.ReleaseAndGetAddressOf())));
}

bool MotionPass::resize(const UINT w, const UINT h, ID3D12Resource* depth, const UINT samples) {
    tex_.Reset();
    if (!srv_ || !depth || !w || !h) return false;
    samples_ = samples;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w;
    rd.Height = h;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R16G16_FLOAT;
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr,
                                                IID_PPV_ARGS(tex_.ReleaseAndGetAddressOf()))))
        return false;
    device_->CreateRenderTargetView(tex_.Get(), nullptr, rtv_->GetCPUDescriptorHandleForHeapStart());
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = DXGI_FORMAT_R32_FLOAT;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    if (samples > 1) {
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
    } else {
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Texture2D.MipLevels = 1;
    }
    device_->CreateShaderResourceView(depth, &sv, srv_->GetCPUDescriptorHandleForHeapStart());
    return true;
}

void MotionPass::record(ID3D12GraphicsCommandList* cmd, const XMFLOAT4X4& to_previous, const UINT drawn_w, const UINT drawn_h) {
    if (!cmd || !tex_ || !drawn_w || !drawn_h) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = tex_.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    cmd->ResourceBarrier(1, &b);
    ID3D12DescriptorHeap* heaps[] = {srv_.Get()};
    cmd->SetDescriptorHeaps(1, heaps);
    cmd->SetGraphicsRootSignature(root_.Get());
    cmd->SetPipelineState(pso_[samples_ > 1 ? 1 : 0].Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT vp{0.f, 0.f, static_cast<float>(drawn_w), static_cast<float>(drawn_h), 0.f, 1.f};
    const D3D12_RECT sc{0, 0, static_cast<LONG>(drawn_w), static_cast<LONG>(drawn_h)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);
    const auto rtv = rtv_->GetCPUDescriptorHandleForHeapStart();
    cmd->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    const float k[4] = {1.f / static_cast<float>(drawn_w), 1.f / static_cast<float>(drawn_h), 0.f, 0.f};
    cmd->SetGraphicsRoot32BitConstants(0, 16, &to_previous, 0);
    cmd->SetGraphicsRoot32BitConstants(0, 4, k, 16);
    cmd->SetGraphicsRootDescriptorTable(1, srv_->GetGPUDescriptorHandleForHeapStart());
    cmd->DrawInstanced(3, 1, 0, 0);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    cmd->ResourceBarrier(1, &b);
}

std::unique_ptr<Upscaler> make(const Kind kind, ID3D12Device* device, const UINT scene_w, const UINT scene_h, const UINT window_w,
                               const UINT window_h) {
    const Status& s = status(kind);
    if (!s.usable) {
        log::info(std::string("upscaler not used: ") + s.why);
        return nullptr;
    }
    if (kind == Kind::Dlss) return streamline::make(scene_w, scene_h, window_w, window_h);
    auto fsr = std::make_unique<Fsr31>();
    if (!fsr->init(device, scene_w, scene_h, window_w, window_h)) return nullptr;
    log::info("FSR 3.1: " + std::to_string(scene_w) + "x" + std::to_string(scene_h) + " -> " + std::to_string(window_w) + "x" + std::to_string(window_h));
    return fsr;
}

} // namespace omsi::gfx::upscale
