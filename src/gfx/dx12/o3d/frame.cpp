#include "gfx/gl/gl_dx12_hooks.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"

#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/streamline.hpp"
#include "omsi/logger.hpp"
#include "omsi/visual_quality.hpp"
#include "omsi/model_cfg.hpp"
#include "omsi/visible_runtime.hpp"
#include "omsi/o3d_format.hpp"
#include "o3d/o3d_loader.hpp"

#include <DirectXMath.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <objbase.h>
#include <wrl/client.h>

#include <fstream>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "ole32.lib")

namespace omsi::gfx::dx12 {

namespace {
// Is there anything for the enlarging pass to do with these settings? (its texture is made with the scene's targets)
bool enlarges(const omsi::GraphicsSettings& g) { return g.upscale != 0 && (g.render_scale < 0.999f || g.dynamic_scale); }
// DLSS is there, and it started (tried once)
bool dlss_works(HelloO3dRenderer::Impl& d) {
    using omsi::gfx::upscale::Kind;
    if (const auto& s = omsi::gfx::upscale::status(Kind::Dlss); !s.usable) {
        static const char* s_said = nullptr; // (each reason once)
        if (s_said != s.why) omsi::log::warn(std::string("DLSS not used, FSR instead: ") + (s_said = s.why));
        return false;
    }
    if (!d.device || !d.swapchain || omsi::gfx::streamline::taken(d.device.Get())) return false;
    const char* const no = omsi::gfx::streamline::start(d.device.Get(), d.adapter.Get(), d.swapchain);
    if (*no) omsi::gfx::upscale::refuse(Kind::Dlss, no);
    return !*no;
}
// Which upscaler of several frames draws with these settings (upscale::Kind; -1 = none): the one chosen, if this PC takes it, and
// FSR 3.1 in place of a DLSS that is not there.
int temporal_way(HelloO3dRenderer::Impl& d) {
    using omsi::gfx::upscale::Kind;
    const bool dlss = d.gfx.upscale == static_cast<int>(omsi::Upscale::Dlss);
    if (d.temporal.failed || d.gfx.render_scale > 1.f || (!dlss && d.gfx.upscale != static_cast<int>(omsi::Upscale::Fsr))) return -1;
    if (dlss && dlss_works(d)) return static_cast<int>(Kind::Dlss); // (at the window's size too: that is DLAA)
    return enlarges(d.gfx) && omsi::gfx::upscale::works(Kind::Fsr, d.device.Get()) ? static_cast<int>(Kind::Fsr) : -1;
}
} // namespace

void HelloO3dRenderer::pick_msaa_quality() {
    auto& d = *impl_;
    d.msaa_samples = 1;
    d.msaa_quality = 0;
    if (!d.device) return;
    const int way = gl_ ? -1 : temporal_way(d);
    d.temporal.on = way >= 0;
    if (d.temporal.on) d.temporal.kind = static_cast<omsi::gfx::upscale::Kind>(way);
    if (d.temporal.on) return; // (it smooths the edges itself, and takes one sample a pixel)
    static const int env = [] {
        const char* e = std::getenv("OMSI_MSAA");
        return e && *e ? std::atoi(e) : 0;
    }();
    const unsigned want = static_cast<unsigned>((std::clamp)(env > 0 ? env : d.gfx.msaa, 1, 8));
    if (want <= 1) return;
    const UINT candidates[] = {8u, 4u, 2u};
    for (UINT c : candidates) {
        if (c > want) continue;
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS q{};
        q.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        q.SampleCount = c;
        q.Flags = D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE;
        if (FAILED(d.device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &q, sizeof(q))))
            continue;
        if (q.NumQualityLevels == 0) continue;
        d.msaa_samples = c;
        d.msaa_quality = 0; // standard pattern (MS docs: quality 0 is valid when NumQualityLevels > 0)
        omsi::log::info("MSAA enabled samples=" + std::to_string(d.msaa_samples) + " quality_levels=" +
                        std::to_string(q.NumQualityLevels));
        return;
    }
    omsi::log::warn("MSAA requested but unsupported — falling back to 1x");
}

void HelloO3dRenderer::create_msaa_color_buffer(std::uint32_t width, std::uint32_t height) {
    auto& d = *impl_;
    d.msaa_color.Reset();
    if (!d.device || width == 0 || height == 0 || d.msaa_samples <= 1) return;

    CD3DX12_HEAP_PROPERTIES default_heap(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = d.msaa_samples;
    desc.SampleDesc.Quality = d.msaa_quality;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_CLEAR_VALUE clear_value{};
    clear_value.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    clear_value.Color[0] = 0.69f;
    clear_value.Color[1] = 0.77f;
    clear_value.Color[2] = 0.87f;
    clear_value.Color[3] = 1.f;

    throw_hr(d.device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &desc,
                                               D3D12_RESOURCE_STATE_RENDER_TARGET, &clear_value,
                                               IID_PPV_ARGS(d.msaa_color.GetAddressOf())),
             "MSAA color RT");

    // RTV slot after backbuffers + scene_color: index = 2 * kFrameCount
    d.msaa_rtv_cpu =
        offset_cpu_handle(d.rtv_heap->GetCPUDescriptorHandleForHeapStart(), rtv_descriptor_size_, kFrameCount * 2u);
    D3D12_RENDER_TARGET_VIEW_DESC rtv{};
    rtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DMS;
    d.device->CreateRenderTargetView(d.msaa_color.Get(), &rtv, d.msaa_rtv_cpu);
}

void HelloO3dRenderer::create_depth_buffer(std::uint32_t width, std::uint32_t height) {
    auto& d = *impl_;
    d.depth_buffer.Reset();
    if (!d.dsv_heap) {
        D3D12_DESCRIPTOR_HEAP_DESC dsv_heap_desc{};
        dsv_heap_desc.NumDescriptors = 2; // 0: writable depth, 1: read-only depth (light shafts)
        dsv_heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        throw_hr(d.device->CreateDescriptorHeap(&dsv_heap_desc, IID_PPV_ARGS(d.dsv_heap.GetAddressOf())), "DSV heap");
        d.dsv_cpu = d.dsv_heap->GetCPUDescriptorHandleForHeapStart();
    }

    CD3DX12_HEAP_PROPERTIES default_heap(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_RESOURCE_DESC depth_desc{};
    depth_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depth_desc.Width = width;
    depth_desc.Height = height;
    depth_desc.DepthOrArraySize = 1;
    depth_desc.MipLevels = 1;
    depth_desc.Format = DXGI_FORMAT_R32_TYPELESS; // typed as D32 for the DSVs, R32 for the scene depth SRV
    depth_desc.SampleDesc.Count = (std::max)(1u, d.msaa_samples);
    depth_desc.SampleDesc.Quality = d.msaa_samples > 1 ? d.msaa_quality : 0;
    depth_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE clear_value{};
    clear_value.Format = DXGI_FORMAT_D32_FLOAT;
    clear_value.DepthStencil.Depth = 0.f; // reverse-Z far

    throw_hr(d.device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &depth_desc,
                                               D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear_value,
                                               IID_PPV_ARGS(d.depth_buffer.GetAddressOf())),
             "depth buffer");

    D3D12_DEPTH_STENCIL_VIEW_DESC dsv_desc{};
    dsv_desc.Format = DXGI_FORMAT_D32_FLOAT;
    dsv_desc.ViewDimension =
        d.msaa_samples > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
    d.device->CreateDepthStencilView(d.depth_buffer.Get(), &dsv_desc, d.dsv_cpu);

    // Read-only DSV (slot 1): the light-shaft pass binds it while sampling the depth.
    const UINT dsv_stride = d.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    d.depth_ro_dsv_cpu = offset_cpu_handle(d.dsv_heap->GetCPUDescriptorHandleForHeapStart(), dsv_stride, 1);
    D3D12_DEPTH_STENCIL_VIEW_DESC ro_desc = dsv_desc;
    ro_desc.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
    d.device->CreateDepthStencilView(d.depth_buffer.Get(), &ro_desc, d.depth_ro_dsv_cpu);

    // Scene depth SRV at a fixed slot below the CSM slot and the SMAA/scene slots (see csm.cpp, fxaa_post.cpp).
    if (d.srv_heap) {
        constexpr std::uint32_t kDepthSrvRelativeSlot = kSrvDescriptorCount - HelloO3dRenderer::kSwapchainBuffers - 6u;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (d.msaa_samples > 1) {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS; // shader reads sample 0
        } else {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Texture2D.MipLevels = 1;
        }
        omsi_gl_create_srv(d.device, 
            d.depth_buffer.Get(), &srv,
            offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                              kCbvDescriptorCount + kDepthSrvRelativeSlot));
        d.depth_srv_gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, kDepthSrvRelativeSlot);
    }
}

void HelloO3dRenderer::set_world_view_proj(const float world_view_proj_transposed[16]) {
    if (!impl_ || !impl_->cb_ring_cpu) return;
    std::memcpy(&impl_->view_proj_transposed_, world_view_proj_transposed, sizeof(XMFLOAT4X4));
    impl_->has_view_proj_ = true;
    impl_->view_exact = false; // (until set_view_exact says so for this view)
}

void HelloO3dRenderer::set_view_exact(const float view_rot_proj_transposed[16], const float eye_hi[3], const float eye_lo[3]) {
    if (!impl_ || !impl_->has_view_proj_ || !view_rot_proj_transposed || !eye_hi || !eye_lo) return;
    static const bool s_off = [] { // (OMSI_VIEW_EXACT=0: everything against the map's origin, as before)
        const char* e = std::getenv("OMSI_VIEW_EXACT");
        return e && *e == '0';
    }();
    if (s_off) return;
    std::memcpy(&impl_->view_rot_proj_transposed_, view_rot_proj_transposed, sizeof(XMFLOAT4X4));
    std::memcpy(impl_->eye_hi, eye_hi, sizeof impl_->eye_hi);
    std::memcpy(impl_->eye_lo, eye_lo, sizeof impl_->eye_lo);
    impl_->view_exact = true;
}

void HelloO3dRenderer::set_chunk_world_lo(std::size_t chunk_index, float x, float y, float z) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& c = impl_->mesh_chunks[chunk_index];
    const float lo[3] = {x, y, z};
    const float at[3] = {c.local_world_transposed._14, c.local_world_transposed._24, c.local_world_transposed._34};
    bool moved = false, there = true;
    for (int k = 0; k < 3; ++k) {
        there = there && c.world_lo_at[k] == at[k];
        moved = moved || std::fabs(lo[k] - c.world_lo[k]) > HelloO3dRenderer::Impl::kSamePlace;
    }
    if (there && !moved) return; // (a bus at rest quivers by less: the finished picture is kept)
    std::memcpy(c.world_lo, lo, sizeof c.world_lo);
    std::memcpy(c.world_lo_at, at, sizeof c.world_lo_at);
    if (!moved) return; // (a new place alone is set_chunk_world_matrix's to tell)
    ++impl_->scene_epoch; // (the picture only: the cull goes by the world matrix)
    impl_->scene_dirty_why = "world_lo";
}

void HelloO3dRenderer::set_terrain_lod_enabled(bool on) {
    if (impl_) { static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, on ? 2ull : 1ull, "terrain_lod"); }
    if (impl_) impl_->terrain_lod_enabled = on;
}

void HelloO3dRenderer::set_min_screen_size_pct(float pct) {
    if (impl_) { static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(&pct, 1), "min_size"); }
    if (!impl_) return;
    impl_->min_screen_size_pct = pct > 0.f ? (pct < 30.f ? pct : 30.f) : 0.f;
}

void HelloO3dRenderer::set_camera_world_pos(float x, float y, float z) {
    if (!impl_) return;
    impl_->camera_world_pos[0] = x;
    impl_->camera_world_pos[1] = y;
    impl_->camera_world_pos[2] = z;
}

void HelloO3dRenderer::set_cull_max_distance(float metres) {
    if (impl_) { static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(&metres, 1), "cull_dist"); }
    if (!impl_) return;
    impl_->cull_max_distance = metres > 0.f ? metres : 0.f;
}

void HelloO3dRenderer::set_camera_view(float fwd_x, float fwd_y, float fwd_z, float aspect, float fov_y_rad) {
    if (!impl_) return;
    const float len = std::sqrt(fwd_x * fwd_x + fwd_y * fwd_y + fwd_z * fwd_z);
    if (len > 1e-6f) {
        impl_->camera_forward[0] = fwd_x / len;
        impl_->camera_forward[1] = fwd_y / len;
        impl_->camera_forward[2] = fwd_z / len;
    }
    if (aspect > 0.1f) impl_->camera_aspect = aspect;
    if (fov_y_rad > 0.05f) impl_->camera_fov_y = fov_y_rad;
}

void HelloO3dRenderer::set_fog_scale(float scale) {
    if (impl_) impl_->fog_scale = scale < 0.f ? 0.f : scale;
}

void HelloO3dRenderer::set_csm_far_distance(float far_m) {
    if (impl_) { static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(&far_m, 1), "csm_far"); }
    if (!impl_) return;
    // Practical split (NVIDIA): lerp(uniform, logarithmic, λ=0.5), near=0.5, 3 cascades.
    const float n = 0.5f;
    float f = far_m;
    if (f < 40.f) f = 40.f;
    if (f > 2000.f) f = 2000.f;
    // (lambda 0.5 gave the first cascade ~100 m at a 600 m far: 12 cm texels, so poles, posts and the
    //  contact of one object on another cast nothing. Mostly logarithmic now, the first cascade held to
    //  18 m - ~1.5 cm texels where the eye is - and the second to 80 m)
    constexpr float kLambda = 0.9f;
    for (int i = 1; i <= 3; ++i) {
        const float p = static_cast<float>(i) / 3.f;
        const float log_s = n * std::pow(f / n, p);
        const float uni_s = n + (f - n) * p;
        impl_->csm_splits[i - 1] = uni_s * (1.f - kLambda) + log_s * kLambda;
    }
    impl_->csm_splits[0] = (std::clamp)(impl_->csm_splits[0], 8.f, 18.f);
    // (the middle cascade grows with a far shadow distance: held to 80 m, everything past it fell in one
    //  coarse cascade and the shadows looked as if they stopped close to the camera)
    impl_->csm_splits[1] = (std::clamp)(impl_->csm_splits[1], impl_->csm_splits[0] * 2.5f, (std::max)(80.f, 0.15f * f));
    impl_->csm_splits[2] = f; // last cascade ends exactly at far
}

void HelloO3dRenderer::set_tile_cull_cell(float origin_x, float origin_y, float width_m, float height_m) {
    if (impl_) { const float a_[4] = {origin_x, origin_y, width_m, height_m}; static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(a_, 4), "tile_cull_cell"); }
    if (!impl_) return;
    if (width_m < 1.f) width_m = 300.f;
    if (height_m < 1.f) height_m = 300.f;
    impl_->tile_cull_ox = origin_x;
    impl_->tile_cull_oy = origin_y;
    impl_->tile_cull_w = width_m;
    impl_->tile_cull_h = height_m;
}

void HelloO3dRenderer::set_chunk_world_matrices(const std::vector<std::array<float, 16>>& matrices_transposed) {
    if (impl_) scene_dirty(*impl_, "set_chunk_world_matrices");
    if (!impl_) return;
    for (auto& chunk : impl_->mesh_chunks) {
        if (chunk.cfg_mesh_index < matrices_transposed.size()) {
            std::memcpy(&chunk.local_world_transposed, matrices_transposed[chunk.cfg_mesh_index].data(),
                        sizeof(XMFLOAT4X4));
        } else {
            DirectX::XMStoreFloat4x4(&chunk.local_world_transposed, DirectX::XMMatrixIdentity());
        }
    }
}

void HelloO3dRenderer::set_axis_gizmo_matrices(const float view_proj_transposed[16]) {
    if (impl_) { static std::uint64_t s_h_ = 0; if (view_proj_transposed) scene_dirty_if(*impl_, s_h_, scene_hash_bytes(view_proj_transposed, 64), "axis"); }
    if (!impl_ || !impl_->axis_cb_cpu) return;
    std::memcpy(&impl_->axis_cb_cpu->view_proj, view_proj_transposed, sizeof(XMFLOAT4X4));
}

void HelloO3dRenderer::resize(std::uint32_t width, std::uint32_t height) {
    if (gl_) { // (GL draws at the window size; the WARP swap chain stays 64 x 64)
        if (width && height) {
            width_ = width;
            height_ = height;
        }
        return;
    }
    if (!impl_ || !impl_->swapchain || width == 0 || height == 0) return;
    if (width == width_ && height == height_) return; // (same size: the scene cache stays valid)
    scene_dirty(*impl_, "resize");

    wait_for_previous_frame();
    for (std::uint32_t i = 0; i < kFrameCount; ++i) {
        impl_->render_targets[i].Reset();
        impl_->scene_color[i].Reset();
    }
    impl_->msaa_color.Reset();
    impl_->depth_buffer.Reset();

    throw_hr(impl_->swapchain->ResizeBuffers(kFrameCount, width, height, DXGI_FORMAT_UNKNOWN, impl_->swap_flags), "ResizeBuffers");
    frame_index_ = impl_->swapchain->GetCurrentBackBufferIndex();
    width_ = width;
    height_ = height;

    D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle = impl_->rtv_heap->GetCPUDescriptorHandleForHeapStart();
    for (std::uint32_t i = 0; i < kFrameCount; ++i) {
        throw_hr(impl_->swapchain->GetBuffer(i, IID_PPV_ARGS(impl_->render_targets[i].GetAddressOf())), "GetBuffer");
        impl_->device->CreateRenderTargetView(impl_->render_targets[i].Get(), nullptr, rtv_handle);
        rtv_handle.ptr += static_cast<SIZE_T>(rtv_descriptor_size_);
    }

    create_scene_targets();

    impl_->viewport.Width = static_cast<float>(width);
    impl_->viewport.Height = static_cast<float>(height);
    scene_viewport_rect(width_, height_, impl_->viewport, impl_->scissor);
}

namespace {
// The corner of the targets the next frames are drawn into
void size_scene_part(HelloO3dRenderer::Impl& d) {
    const auto part = [&](UINT all) {
        return d.scale_part >= 1.f ? all : (std::max)(1u, static_cast<UINT>(std::lround(static_cast<float>(all) * d.scale_part)));
    };
    d.scene_w = part(d.scene_max_w);
    d.scene_h = part(d.scene_max_h);
    d.look.set_part(d.scene_w, d.scene_h);
}
} // namespace

bool HelloO3dRenderer::dynamic_scale_available() const { return impl_ && !gl_ && impl_->look.ready(); }

float HelloO3dRenderer::dynamic_scale() const { return impl_ ? impl_->scale_part : 1.f; }

void HelloO3dRenderer::set_dynamic_scale(float part) {
    if (!dynamic_scale_available() || !std::isfinite(part)) return;
    auto& d = *impl_;
    const float p = std::round((std::clamp)(part, 0.5f, 1.f) * 64.f) / 64.f;
    if (p == d.scale_part) return;
    d.scale_part = p;
    size_scene_part(d);
    // whole again with the camera still: the picture being refined starts over, or the smaller frames would stay in it
    if (p >= 1.f && d.still_frames > 0) {
        d.still_frames = 0;
        d.scene_cache_valid = false;
    }
}

// Everything the 3D scene is drawn into, at the window's size times the render scale.
void HelloO3dRenderer::create_scene_targets() {
    auto& d = *impl_;
    static const float s_env = [] {
        const char* e = std::getenv("FEDITOR_RENDER_SCALE");
        return e && *e ? static_cast<float>(std::atof(e)) : 0.f;
    }();
    d.render_scale = d.look.ready_to_scale() ? (std::clamp)(s_env > 0.f ? s_env : d.gfx.render_scale, 0.25f, 2.f) : 1.f;
    // (a 4K window at 2x is 132 megapixels with 8x MSAA: hold the scene at 5120 px wide over the window's size)
    if (d.render_scale > 1.f && width_ > 0)
        d.render_scale = (std::max)(1.f, (std::min)(d.render_scale, 5120.f / static_cast<float>(width_)));
    d.scene_max_w = d.scene_w = (std::max)(1u, static_cast<UINT>(std::lround(static_cast<float>(width_) * d.render_scale)));
    d.scene_max_h = d.scene_h = (std::max)(1u, static_cast<UINT>(std::lround(static_cast<float>(height_) * d.render_scale)));
    create_msaa_color_buffer(d.scene_w, d.scene_h);
    create_depth_buffer(d.scene_w, d.scene_h);
    create_scene_color_buffers(d.scene_w, d.scene_h);
    ID3D12Resource* scenes[kFrameCount]{};
    for (std::uint32_t i = 0; i < kFrameCount; ++i) scenes[i] = d.scene_color[i].Get();
    if (d.look.ready_to_scale() && !gl_)
        (void)d.look.create_targets(scenes, kFrameCount, d.depth_buffer.Get(), (std::max)(1u, d.msaa_samples), d.scene_w, d.scene_h,
                                    width_, height_, enlarges(d.gfx) || (d.gfx.upscale != 0 && d.render_scale < 0.999f) || d.temporal.on, d.temporal.on);
    d.temporal.release();
    if (d.temporal.on && (!d.look.ready() || !d.temporal.create(d.device.Get(), scenes, kFrameCount, d.depth_buffer.Get(), d.scene_w, d.scene_h,
                                                                width_, height_)))
        omsi::log::warn("the upscaler of several frames could not start: the picture is enlarged with FSR 1 instead");
    if (!gl_) create_road_mirror(d);
    if (!dynamic_scale_available()) d.scale_part = 1.f;
    size_scene_part(d);
    d.still_frames = 0;
    d.scene_cache_valid = false;
}

void HelloO3dRenderer::set_graphics_settings(const omsi::GraphicsSettings& g) {
    graphics_ = g;
    if (gl_) set_render_scale((std::min)(1.f, g.render_scale));
    if (!impl_ || impl_->gfx == g) return;
    auto& d = *impl_;
    const omsi::GraphicsSettings old = d.gfx;
    d.gfx = g;
    scene_dirty(d, "graphics settings");
    d.still_frames = 0;
    if (gl_ || !d.device || !d.depth_buffer) return;
    if (old.upscale != g.upscale) d.temporal.failed = false; // (chosen again: tried again)
    const int was_way = d.temporal.on ? static_cast<int>(d.temporal.kind) : -1, way = temporal_way(d);
    const bool was_temporal = was_way >= 0, temporal = way >= 0;
    const bool samplers = old.aniso != g.aniso || old.simple_shading != g.simple_shading || old.window_rooms != g.window_rooms || omsi::upscale_mip_bias(old, was_temporal) != omsi::upscale_mip_bias(g, temporal);
    const bool pipes = old.msaa != g.msaa || samplers || was_way != way;
    const bool targets = old.render_scale != g.render_scale || enlarges(old) != enlarges(g);
    const bool shadows = old.shadow_size != g.shadow_size && d.csm_depth;
    if (old.mirror_px != g.mirror_px) { // (made again at the new size)
        wait_gpu_idle_for_upload("mirror size");
        for (auto& m : d.mirrors) m = {};
    }
    if (d.env_atlas && (old.reflect_px != g.reflect_px || !g.live_reflections)) { // (at the new size, or its memory given back)
        wait_gpu_idle_for_upload("reflections size");
        d.mirrors[Impl::kEnvRt] = {};
        d.env_atlas.Reset();
        d.env_have = 0;
        bind_env_atlas(d);
    }
    if (!pipes && !shadows && !targets) return;
    wait_gpu_idle_for_upload("graphics settings");
    if (shadows) { // (made again at the new size by the next frame)
        d.sun_shadow_map_size = static_cast<UINT>((std::clamp)(g.shadow_size, 512, 4096));
        d.csm_ready = false;
        d.csm_depth.Reset();
        d.shadow_dir_dirty = true;
        d.xlight_dirty = true;
        if (!pipes && !targets) return;
    }
    if (pipes) {
        const UINT samples_before = d.msaa_samples;
        pick_msaa_quality();
        if (samples_before != d.msaa_samples || samplers) {
            release_scene_pipelines(d);
            if (!create_pipeline() || !create_axis_pipeline()) omsi::log::error("graphics settings: pipelines failed");
            if (!ensure_sky_resources(d)) omsi::log::warn("graphics settings: sky pipelines failed");
            for (auto& m : d.mirrors) m = {};
        }
    }
    create_scene_targets();
    omsi::log::info("graphics settings: msaa=" + std::to_string(d.msaa_samples) + " aniso=" + std::to_string(g.aniso) +
                    " scene=" + std::to_string(d.scene_w) + "x" + std::to_string(d.scene_h));
}

void HelloO3dRenderer::set_pending_screenshot(const std::filesystem::path& path) {
    if (impl_) impl_->pending_screenshot_path = path;
}

void HelloO3dRenderer::set_vsync(bool enabled) {
    if (!impl_) return;
    impl_->present_sync_interval = enabled ? 1u : 0u;
    impl_->vsync_explicit = true;
}

bool HelloO3dRenderer::vsync() const {
    return impl_ && impl_->present_sync_interval != 0;
}

} // namespace omsi::gfx::dx12

