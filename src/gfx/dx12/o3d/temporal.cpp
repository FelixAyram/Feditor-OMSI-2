#include "gfx/dx12/o3d/temporal.hpp"

#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/shader_cache.hpp"
#include "omsi/logger.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

namespace omsi::gfx::dx12 {
namespace {

using namespace DirectX;

const char* const kTemporalHlsl =
#include "gfx/dx12/o3d/temporal_hlsl.inc"
    ;

constexpr auto kSrvAll = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kSrvPs = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto kSrvCs = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;

struct ObjectCb { // cbuffer C of temporal_hlsl.inc
    XMFLOAT4X4 cur, was;
    float k0[4], k1[4], k2[4];
};
static_assert(sizeof(ObjectCb) == 44 * 4);

void to(ID3D12GraphicsCommandList* c, ID3D12Resource* r, const D3D12_RESOURCE_STATES a, const D3D12_RESOURCE_STATES b) {
    const auto x = dx12_transition_barrier(r, a, b);
    c->ResourceBarrier(1, &x);
}

// The low part of a chunk's place counts for the place it was said for (chunk_wvp, draw.cpp)
void low_part(const GpuMeshChunk& c, float lo[3]) {
    const auto& w = c.local_world_transposed;
    const bool has = w._14 == c.world_lo_at[0] && w._24 == c.world_lo_at[1] && w._34 == c.world_lo_at[2];
    for (int k = 0; k < 3; ++k) lo[k] = has ? c.world_lo[k] : 0.f;
}

// As chunk_wvp, for any view: the same order of operations, so that the depths agree
XMFLOAT4X4 wvp_of(const Temporal::View& v, XMFLOAT4X4 w, const float lo[3]) {
    w._14 = (w._14 - v.eye_hi[0]) + (lo[0] - v.eye_lo[0]);
    w._24 = (w._24 - v.eye_hi[1]) + (lo[1] - v.eye_lo[1]);
    w._34 = (w._34 - v.eye_hi[2]) + (lo[2] - v.eye_lo[2]);
    XMFLOAT4X4 out;
    XMStoreFloat4x4(&out, XMMatrixMultiply(XMLoadFloat4x4(&v.rot_proj_transposed), XMLoadFloat4x4(&w)));
    return out;
}

void shift(XMFLOAT4X4& vp_transposed, const float jx, const float jy) {
    for (int c = 0; c < 4; ++c) {
        vp_transposed.m[0][c] += jx * vp_transposed.m[3][c];
        vp_transposed.m[1][c] += jy * vp_transposed.m[3][c];
    }
}

} // namespace

bool Temporal::init(ID3D12Device* device) {
    if (inited_) return true;
    device_ = device;
    if (!motion_.init(device)) return false;
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 3;
    D3D12_ROOT_PARAMETER rp[2]{};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = sizeof(ObjectCb) / 4;
    rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable.NumDescriptorRanges = 1;
    rp[1].DescriptorTable.pDescriptorRanges = &range;
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 2;
    rs.pParameters = rp;
    rs.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()))))
        return false;
    const auto pipeline = [&](const char* vs_name, const char* ps_name, const DXGI_FORMAT format, const bool mesh, ComPtr<ID3D12PipelineState>& out) {
        ComPtr<ID3DBlob> vs, ps, e;
        if (FAILED(shader_cache::compile(kTemporalHlsl, nullptr, vs_name, "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, &vs, &e)) ||
            FAILED(shader_cache::compile(kTemporalHlsl, nullptr, ps_name, "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, &ps, e.ReleaseAndGetAddressOf()))) {
            omsi::log::warn(std::string("temporal pass ") + ps_name + ": " + (e ? static_cast<const char*>(e->GetBufferPointer()) : "?"));
            return false;
        }
        const D3D12_INPUT_ELEMENT_DESC in{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root_.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        if (mesh) p.InputLayout = {&in, 1};
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        p.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = format;
        p.SampleDesc.Count = 1;
        return SUCCEEDED(device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(out.ReleaseAndGetAddressOf())));
    };
    if (!pipeline("VSObject", "PSObject", DXGI_FORMAT_R16G16_FLOAT, true, object_) ||
        !pipeline("VSWhole", "PSReactive", DXGI_FORMAT_R8_UNORM, false, reactive_pso_))
        return false;
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.NumDescriptors = 1;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(rtv_.ReleaseAndGetAddressOf())))) return false;
    hd.NumDescriptors = 3 * LookPost::kScenes; // depth, the solid scene, the whole one: for each of the scene's targets
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(srv_.ReleaseAndGetAddressOf())))) return false;
    srv_inc_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    inited_ = true;
    return true;
}

void Temporal::release() {
    up_.reset();
    reactive_.Reset();
    solid_.Reset();
    was_.clear();
    forget();
}

void Temporal::forget() {
    camera_.forget();
    still_ = 0;
}

bool Temporal::create(ID3D12Device* device, ID3D12Resource* const* scenes, const UINT scene_count, ID3D12Resource* depth, const UINT scene_w,
                      const UINT scene_h, const UINT win_w, const UINT win_h) {
    release();
    if (!device || !depth || scene_count > LookPost::kScenes || !init(device) || !motion_.resize(scene_w, scene_h, depth, 1)) return false;
    const auto texture = [&](const DXGI_FORMAT f, const D3D12_RESOURCE_FLAGS flags, const D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource>& out) {
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = scene_w;
        rd.Height = scene_h;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = f;
        rd.SampleDesc.Count = 1;
        rd.Flags = flags;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, state, nullptr, IID_PPV_ARGS(out.ReleaseAndGetAddressOf())));
    };
    if (!texture(DXGI_FORMAT_R8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kSrvCs, reactive_) ||
        !texture(DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE, kSrvPs, solid_))
        return false;
    device->CreateRenderTargetView(reactive_.Get(), nullptr, rtv_->GetCPUDescriptorHandleForHeapStart());
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    auto h = srv_->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < scene_count; ++i) {
        ID3D12Resource* const r[3] = {depth, solid_.Get(), scenes[i]};
        for (int k = 0; k < 3; ++k) {
            sv.Format = k == 0 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
            device->CreateShaderResourceView(r[k], &sv, h);
            h.ptr += srv_inc_;
        }
    }
    win_w_ = win_w;
    win_h_ = win_h;
    solid_kept_ = false;
    stand_in_ = false;
    up_ = upscale::make(kind, device, scene_w, scene_h, win_w, win_h);
    if (!up_ && kind == upscale::Kind::Dlss && (scene_w < win_w || scene_h < win_h) && upscale::works(upscale::Kind::Fsr, device)) {
        omsi::log::warn("DLSS not for these sizes: FSR 3.1 instead");
        stand_in_ = true;
        up_ = upscale::make(upscale::Kind::Fsr, device, scene_w, scene_h, win_w, win_h);
    }
    return up_ != nullptr;
}

void Temporal::begin(XMFLOAT4X4& view_proj_transposed, XMFLOAT4X4& view_rot_proj_transposed, const float eye_hi[3], const float eye_lo[3],
                     const float forward[3], const float fov_y, const UINT drawn_w, const UINT drawn_h) {
    before_ = now_;
    now_.rot_proj_transposed = view_rot_proj_transposed;
    std::memcpy(now_.eye_hi, eye_hi, sizeof now_.eye_hi);
    std::memcpy(now_.eye_lo, eye_lo, sizeof now_.eye_lo);
    drawn_w_ = drawn_w;
    drawn_h_ = drawn_h;
    fov_y_ = fov_y;
    std::memcpy(forward_, forward, sizeof forward_);
    solid_kept_ = false;
    ++frame_;
    upscale::CameraMotion::View v{};
    v.rot_proj_transposed = view_rot_proj_transposed;
    for (int k = 0; k < 3; ++k) {
        v.eye[k] = static_cast<double>(eye_hi[k]) + static_cast<double>(eye_lo[k]);
        v.forward[k] = forward[k];
    }
    v.fov_y = fov_y;
    v.time_s = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    camera_.step(v);
    frames_ = upscale::jitter_frames(static_cast<float>(drawn_w), static_cast<float>(win_w_));
    jitter_ = upscale::jitter(n_, frames_);
    n_ = (n_ + 1) % frames_;
    const float jx = 2.f * jitter_.x / static_cast<float>(drawn_w), jy = -2.f * jitter_.y / static_cast<float>(drawn_h);
    shift(view_proj_transposed, jx, jy);
    shift(view_rot_proj_transposed, jx, jy);
}

void Temporal::keep_solid(ID3D12GraphicsCommandList* cmd, ID3D12Resource* scene) {
    if (!solid_ || !scene) return;
    D3D12_RESOURCE_BARRIER b[2] = {dx12_transition_barrier(scene, kRt, D3D12_RESOURCE_STATE_COPY_SOURCE),
                                   dx12_transition_barrier(solid_.Get(), kSrvPs, D3D12_RESOURCE_STATE_COPY_DEST)};
    cmd->ResourceBarrier(2, b);
    cmd->CopyResource(solid_.Get(), scene);
    b[0] = dx12_transition_barrier(scene, D3D12_RESOURCE_STATE_COPY_SOURCE, kRt);
    b[1] = dx12_transition_barrier(solid_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kSrvPs);
    cmd->ResourceBarrier(2, b);
    solid_kept_ = true;
}

// Vehicles that moved and trees that sway, over the camera's motion (its target bound, root signature and table set)
void Temporal::objects(const Frame& f) {
    ID3D12GraphicsCommandList* const c = f.cmd;
    const bool known = !camera_.reset(); // (the picture before is of use)
    View now_drawn = now_;
    ObjectCb cb{};
    cb.k0[0] = 2.f * jitter_.x / static_cast<float>(drawn_w_);
    cb.k0[1] = -2.f * jitter_.y / static_cast<float>(drawn_h_);
    shift(now_drawn.rot_proj_transposed, cb.k0[0], cb.k0[1]);
    cb.k1[0] = f.wind[0];
    cb.k1[1] = f.wind[1];
    cb.k1[2] = sway_time;
    cb.k1[3] = sway_before_;
    const bool sways = known && f.wind[0] * f.wind[0] + f.wind[1] * f.wind[1] > 0.0025f && sway_time > sway_before_;
    c->SetPipelineState(object_.Get());
    c->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto bind = [&](const GpuMeshChunk& m) {
        c->IASetVertexBuffers(0, 1, &m.vertex_buffer_view);
        c->IASetIndexBuffer(&m.index_buffer_view);
        c->SetGraphicsRoot32BitConstants(0, sizeof(ObjectCb) / 4, &cb, 0);
    };
    const auto draw = [&](const GpuMeshChunk& m) { // (one draw for the batches that follow each other in the buffer)
        UINT start = 0, count = 0;
        const auto flush = [&] {
            if (count) c->DrawIndexedInstanced(count, 1, start, 0, 0);
            count = 0;
        };
        for (const auto* list : {&m.opaque_batches, &m.alpha_batches})
            for (const auto& b : *list) {
                if (!b.index_count || b.is_shadow) continue;
                if (count && b.index_start == start + count) {
                    count += b.index_count;
                    continue;
                }
                flush();
                start = b.index_start;
                count = b.index_count;
            }
        flush();
    };
    for (const std::size_t i : *f.visible) {
        const GpuMeshChunk& m = (*f.chunks)[i];
        const bool vehicle = m.vehicle_self || m.vehicle_mesh;
        if ((!vehicle && !(sways && m.wind_sway)) || m.screen_space || !m.vertex_buffer_view.BufferLocation || !m.index_buffer_view.BufferLocation)
            continue;
        const auto& w = m.local_world_transposed;
        const float dx = w._14 - f.eye[0], dy = w._24 - f.eye[1], dist2 = dx * dx + dy * dy;
        if (dist2 > (vehicle ? 250.f * 250.f : 80.f * 80.f)) continue;
        float lo[3];
        low_part(m, lo);
        if (vehicle) {
            Was& p = was_[static_cast<std::uint32_t>(i)];
            const Was old = p;
            p.frame = frame_;
            p.mesh = m.index_buffer_view.BufferLocation;
            p.world = w;
            std::memcpy(p.lo, lo, sizeof lo);
            if (!known || old.frame + 1 != frame_ || old.mesh != p.mesh) continue;
            if (std::memcmp(&old.world, &w, sizeof w) == 0 && std::memcmp(old.lo, lo, sizeof lo) == 0) continue; // (the camera's motion is its own)
            if (std::fabs(old.world._14 - w._14) + std::fabs(old.world._24 - w._24) + std::fabs(old.world._34 - w._34) > 10.f) continue; // (put elsewhere)
            cb.cur = wvp_of(now_drawn, w, lo);
            cb.was = wvp_of(before_, old.world, old.lo);
            cb.k2[3] = 0.f;
            bind(m);
            draw(m);
        } else {
            UINT n = 0;
            XMFLOAT4X4 own = w;
            const GpuMeshChunk* const crown = f.crown ? f.crown(m, n, own) : nullptr;
            cb.cur = wvp_of(now_drawn, own, lo);
            cb.was = wvp_of(before_, own, lo);
            // the wind in the tree's own space, and how many metres a unit of it is that way (WorldToLocalDir of vs_core)
            const float speed = std::hypot(f.wind[0], f.wind[1]), ux = f.wind[0] / speed, uy = f.wind[1] / speed;
            const float det = own._11 * own._22 - own._21 * own._12;
            const float a = (ux * own._22 - uy * own._12) / det, b = (own._11 * uy - own._21 * ux) / det, l = std::hypot(a, b);
            const bool fine = std::isfinite(l) && l > 1e-6f;
            cb.k1[0] = fine ? a / l * speed : f.wind[0];
            cb.k1[1] = fine ? b / l * speed : f.wind[1];
            cb.k2[0] = fine ? 1.f / l : 1e6f;
            cb.k2[1] = own._14;
            cb.k2[2] = own._24;
            cb.k2[3] = 1.f;
            if (crown) {
                bind(*crown);
                if (n) c->DrawIndexedInstanced(n, 1, 0, 0, 0);
            } else {
                bind(m);
                draw(m);
            }
        }
    }
    if (frame_ % 600u == 0u) std::erase_if(was_, [&](const auto& e) { return e.second.frame + 60u < frame_; });
}

bool Temporal::enlarge(const Frame& f) {
    if (!up_ || !drawn_w_ || !drawn_h_) return false;
    ID3D12GraphicsCommandList* const c = f.cmd;
    to(c, f.depth, D3D12_RESOURCE_STATE_DEPTH_WRITE, kSrvAll);
    motion_.record(c, camera_.to_previous(), drawn_w_, drawn_h_); // (leaves the viewport and the scissor on the drawn part)

    ID3D12DescriptorHeap* heaps[] = {srv_.Get()};
    c->SetDescriptorHeaps(1, heaps);
    c->SetGraphicsRootSignature(root_.Get());
    auto table = srv_->GetGPUDescriptorHandleForHeapStart();
    table.ptr += static_cast<UINT64>(f.frame) * 3u * srv_inc_;
    c->SetGraphicsRootDescriptorTable(1, table);
    if (f.chunks && f.visible) {
        const auto rtv = motion_.rtv();
        to(c, motion_.motion(), kSrvCs, kRt);
        c->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        objects(f);
        to(c, motion_.motion(), kRt, kSrvCs);
    }
    sway_before_ = sway_time;
    if (solid_kept_) {
        const auto rtv = rtv_->GetCPUDescriptorHandleForHeapStart();
        to(c, reactive_.Get(), kSrvCs, kRt);
        c->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        c->SetPipelineState(reactive_pso_.Get());
        c->DrawInstanced(3, 1, 0, 0);
        to(c, reactive_.Get(), kRt, kSrvCs);
    }

    // 1 / view z = z * (b - a) + a, the same over the whole picture: its two ends are the far and the near plane
    XMVECTOR det{};
    const XMMATRIX inv = XMMatrixInverse(&det, XMMatrixTranspose(XMLoadFloat4x4(&now_.rot_proj_transposed)));
    const float a = XMVectorGetW(XMVector4Transform(XMVectorSet(0.f, 0.f, 0.f, 1.f), inv));
    const float b = XMVectorGetW(XMVector4Transform(XMVectorSet(0.f, 0.f, 1.f, 1.f), inv));

    upscale::Frame u{};
    u.cmd = c;
    u.color = f.color;
    u.depth = f.depth;
    u.motion = motion_.motion();
    u.reactive = solid_kept_ ? reactive_.Get() : nullptr;
    u.output = f.output;
    u.drawn_w = drawn_w_;
    u.drawn_h = drawn_h_;
    u.window_w = win_w_;
    u.window_h = win_h_;
    u.jitter = jitter_;
    u.frame_ms = camera_.frame_ms();
    u.near_m = std::isfinite(b) && b > 1e-4f ? (std::max)(1.f / b, 1e-3f) : 0.1f;
    u.far_m = std::isfinite(a) && a > 1e-6f ? (std::max)(1.f / a, 2.f * u.near_m) : 1e6f;
    u.fov_y = fov_y_;
    u.reset = camera_.reset();
    u.to_previous = camera_.to_previous();
    u.forward = {forward_[0], forward_[1], forward_[2]};
    to(c, f.color, kSrvPs, kSrvCs);
    const bool ok = up_->record(u);
    to(c, f.color, kSrvCs, kSrvPs);
    to(c, f.depth, kSrvAll, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    if (!ok) {
        failed = true;
        const bool dlss = kind == upscale::Kind::Dlss && !stand_in_;
        if (dlss)
            upscale::refuse(kind, "DLSS falló mientras dibujaba: la imagen sigue con FSR. El registro dice por qué.");
        omsi::log::warn(std::string(dlss ? "DLSS" : "FSR 3.1") + " failed while drawing: the picture is enlarged with FSR 1 instead");
    }
    return ok;
}

} // namespace omsi::gfx::dx12
