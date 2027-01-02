#include "gfx/gl/gl_dx12_hooks.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"

#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/fast_adapter.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/gfx_backend.hpp"
#include "gfx/streamline.hpp"
#include "omsi/logger.hpp"
#include "omsi/model_cfg.hpp"
#include "omsi/visible_runtime.hpp"
#include "omsi/o3d_format.hpp"
#include "o3d/o3d_loader.hpp"
#include "ui/imgui_overlay.hpp"

#include <DirectXMath.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <objbase.h>
#include <wrl/client.h>

#include <fstream>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "ole32.lib")

namespace omsi::gfx::dx12 {

bool HelloO3dRenderer::create_device_and_swapchain(HWND__* hwnd) {
    auto& d = *impl_;
    throw_hr(CreateDXGIFactory2(0, IID_PPV_ARGS(d.factory.GetAddressOf())), "CreateDXGIFactory2");

    // Backend (docs/GFX_BACKENDS.md): hardware adapter at FL 11_0 (native D3D12 or vkd3d-proton/Vulkan,
    // chosen by which d3d12.dll got loaded), or the WARP software adapter.
    if (gfx::backend::use_warp()) {
        throw_hr(d.factory->EnumWarpAdapter(IID_PPV_ARGS(d.adapter.ReleaseAndGetAddressOf())), "EnumWarpAdapter");
        throw_hr(D3D12CreateDevice(d.adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(d.device.GetAddressOf())),
                 "D3D12CreateDevice(WARP)");
    } else {
        // FEDITOR_ADAPTER=<part of the name> (e.g. "vega"): that GPU instead of the first one (tests on an iGPU)
        std::wstring want;
        {
            wchar_t env[128]{};
            if (GetEnvironmentVariableW(L"FEDITOR_ADAPTER", env, 128) > 0) want = env;
            for (auto& c : want) c = static_cast<wchar_t>(towlower(c));
        }
        for (UINT i = 0; fast_adapter(d.factory.Get(), i, d.adapter); ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            d.adapter->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            if (!want.empty()) {
                std::wstring name = desc.Description;
                for (auto& c : name) c = static_cast<wchar_t>(towlower(c));
                if (name.find(want) == std::wstring::npos) continue;
            }
            gfx::gpu::start_begin(d.adapter.Get()); // (before: the driver may crash in there)
            if (SUCCEEDED(D3D12CreateDevice(d.adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                                            IID_PPV_ARGS(d.device.GetAddressOf()))))
                break;
            gfx::gpu::card_refused(d.adapter.Get(), false);
        }
        if (!d.device)
            throw_hr(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(d.device.GetAddressOf())),
                     "D3D12CreateDevice");
    }
    {
        DXGI_ADAPTER_DESC1 desc{};
        if (d.adapter) d.adapter->GetDesc1(&desc);
        gfx::streamline::set_card(desc.VendorId, !gl_ && gfx::backend::active() == gfx::backend::Kind::D3D12);
        D3D12_FEATURE_DATA_FEATURE_LEVELS fl{};
        static const D3D_FEATURE_LEVEL kLevels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1,
                                                    D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_12_1};
        fl.NumFeatureLevels = 4;
        fl.pFeatureLevelsRequested = kLevels;
        d.device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &fl, sizeof(fl));
        std::string adapter_name;
        for (const wchar_t* c = desc.Description; *c; ++c) adapter_name.push_back(*c < 128 ? char(*c) : '?');
        char fl_txt[16];
        std::snprintf(fl_txt, sizeof(fl_txt), "%x_%x", (fl.MaxSupportedFeatureLevel >> 12) & 0xF,
                      (fl.MaxSupportedFeatureLevel >> 8) & 0xF);
        omsi::log::info(std::string("GFX_DEVICE backend=") + gfx::backend::name(gfx::backend::active()) +
                        " adapter=\"" + adapter_name + "\" max_fl=" + fl_txt);
    }

    set_texture_block_device(d.device.Get());

    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    throw_hr(d.device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(d.queue.GetAddressOf())), "CreateCommandQueue");

    // COPY queue: geometry/texture uploads without blocking the 3D queue.
    D3D12_COMMAND_QUEUE_DESC copy_qd{};
    copy_qd.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    throw_hr(d.device->CreateCommandQueue(&copy_qd, IID_PPV_ARGS(d.copy_queue.GetAddressOf())), "CreateCopyQueue");
    throw_hr(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COPY,
                                               IID_PPV_ARGS(d.copy_allocator.GetAddressOf())),
             "CreateCopyAllocator");
    throw_hr(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COPY, d.copy_allocator.Get(), nullptr,
                                         IID_PPV_ARGS(d.copy_command_list.GetAddressOf())),
             "CreateCopyCommandList");
    throw_hr(d.copy_command_list->Close(), "copy list initial close");
    throw_hr(d.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(d.copy_fence.GetAddressOf())),
             "CreateCopyFence");
    d.copy_fence_event = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!d.copy_fence_event) throw std::runtime_error("CreateEvent copy fence failed");

    // COMPUTE queue: ready for GPU-driven work later.
    D3D12_COMMAND_QUEUE_DESC comp_qd{};
    comp_qd.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    throw_hr(d.device->CreateCommandQueue(&comp_qd, IID_PPV_ARGS(d.compute_queue.GetAddressOf())),
             "CreateComputeQueue");
    throw_hr(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE,
                                               IID_PPV_ARGS(d.compute_allocator.GetAddressOf())),
             "CreateComputeAllocator");
    throw_hr(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, d.compute_allocator.Get(), nullptr,
                                         IID_PPV_ARGS(d.compute_command_list.GetAddressOf())),
             "CreateComputeCommandList");
    throw_hr(d.compute_command_list->Close(), "compute list initial close");
    throw_hr(d.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(d.compute_fence.GetAddressOf())),
             "CreateComputeFence");

    DXGI_SWAP_CHAIN_DESC1 scd{};
    scd.Width = width_;
    scd.Height = height_;
    scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = kFrameCount;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    {
        BOOL tearing = FALSE;
        if (SUCCEEDED(d.factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing,
                                                     sizeof(tearing))) &&
            tearing)
            d.allow_tearing = true;
    }
    if (d.allow_tearing) scd.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    // Paced by a waitable object: without it frames pile up until a Present finds the queue full and returns at some
    // point of the refresh (11 to 20 ms apart on a 60 Hz screen), and the simulated step wanders with it.
    // OMSI_FRAME_WAIT=0: as before.
    static const bool s_wait = [] {
        const char* e = std::getenv("OMSI_FRAME_WAIT");
        return !(e && *e == '0');
    }();
    const UINT plain_flags = scd.Flags;
    if (s_wait && !gl_) scd.Flags |= DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    ComPtr<IDXGISwapChain1> swapchain1;
    HRESULT made = d.factory->CreateSwapChainForHwnd(d.queue.Get(), hwnd, &scd, nullptr, nullptr, swapchain1.GetAddressOf());
    if (FAILED(made) && scd.Flags != plain_flags) {
        scd.Flags = plain_flags;
        made = d.factory->CreateSwapChainForHwnd(d.queue.Get(), hwnd, &scd, nullptr, nullptr, swapchain1.ReleaseAndGetAddressOf());
    }
    if (FAILED(made) && d.allow_tearing) { // (a screen that hangs from another card may not take it)
        d.allow_tearing = false;
        scd.Flags = 0;
        made = d.factory->CreateSwapChainForHwnd(d.queue.Get(), hwnd, &scd, nullptr, nullptr, swapchain1.ReleaseAndGetAddressOf());
    }
    throw_hr(made, "CreateSwapChainForHwnd");
    throw_hr(swapchain1.As(&d.swapchain), "SwapChain3");
    d.swap_flags = scd.Flags;
    if (scd.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) {
        // two: one picture drawn by the card while the next is recorded (with one, processor and card would have to fit
        // in the same refresh); one less than the three that waited in the queue before
        (void)d.swapchain->SetMaximumFrameLatency(2);
        d.frame_slot = d.swapchain->GetFrameLatencyWaitableObject();
    }
    d.factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    frame_index_ = d.swapchain->GetCurrentBackBufferIndex();
    // Diagnosis for "capped at 60 on a 144 Hz monitor": if tearing is OFF, Present(0, flags=0)
    // gets paced by the OS/DWM. Needed to know whether to fix tearing or reduce GPU cost.
    omsi::log::info(std::string("DX12_SWAPCHAIN buffers=") + std::to_string(scd.BufferCount) +
                    " tearing=" + (d.allow_tearing ? "on" : "OFF") +
                    " waitable=" + (d.frame_slot ? "on" : "OFF") +
                    " present_sync=0 (unlimited; OS may pace if tearing=OFF)");

    D3D12_DESCRIPTOR_HEAP_DESC rtv_heap_desc{};
    // backbuffers + scene_color + MSAA + SMAA edges + SMAA blend
    rtv_heap_desc.NumDescriptors = kFrameCount * 2u + 3u;
    rtv_heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    throw_hr(d.device->CreateDescriptorHeap(&rtv_heap_desc, IID_PPV_ARGS(d.rtv_heap.GetAddressOf())), "RTV heap");
    rtv_descriptor_size_ = d.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC shader_heap_desc{};
    shader_heap_desc.NumDescriptors = kHeapDescriptorCount;
    shader_heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    shader_heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    throw_hr(d.device->CreateDescriptorHeap(&shader_heap_desc, IID_PPV_ARGS(d.srv_heap.GetAddressOf())), "SRV heap");
    d.cbv_heap = d.srv_heap;
    d.srv_stride = d.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    d.srv_heap_gpu = offset_gpu_handle(d.srv_heap->GetGPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount);
    if (!gl_) views::set_heap(d.srv_heap->GetCPUDescriptorHandleForHeapStart().ptr, kHeapDescriptorCount, d.srv_stride);
    // OpenGL backend: materials keep GPU handles into this heap; the mirror maps them back to their GL textures
    omsi::gfx::gl::mirror::add_heap(d.srv_heap->GetCPUDescriptorHandleForHeapStart().ptr,
                                    d.srv_heap->GetGPUDescriptorHandleForHeapStart().ptr, kHeapDescriptorCount,
                                    d.srv_stride);

    const D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu_white =
        offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount);

    D3D12_RESOURCE_DESC tex_desc{};
    tex_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex_desc.Width = 1;
    tex_desc.Height = 1;
    tex_desc.DepthOrArraySize = 1;
    tex_desc.MipLevels = 1;
    tex_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    tex_desc.SampleDesc.Count = 1;

    CD3DX12_HEAP_PROPERTIES default_heap(D3D12_HEAP_TYPE_DEFAULT);
    throw_hr(d.device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &tex_desc,
                                               D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(d.white_texture.GetAddressOf())),
             "white tex");

    const std::uint32_t pixel = 0xFFFFFFFFu;
    CD3DX12_HEAP_PROPERTIES upload_heap(D3D12_HEAP_TYPE_UPLOAD);
    CD3DX12_RESOURCE_DESC upload_desc = CD3DX12_RESOURCE_DESC::Buffer(256);
    ComPtr<ID3D12Resource> white_upload;
    throw_hr(d.device->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &upload_desc,
                                               D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                               IID_PPV_ARGS(white_upload.GetAddressOf())),
             "white upload");
    void* mapped = nullptr;
    white_upload->Map(0, nullptr, &mapped);
    std::memset(mapped, 0, 256);
    std::memcpy(mapped, &pixel, sizeof(pixel));
    white_upload->Unmap(0, nullptr);

    for (std::uint32_t i = 0; i < kFrameCount; ++i) {
        throw_hr(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                   IID_PPV_ARGS(d.frames[i].allocator.GetAddressOf())),
                 "CreateCommandAllocator");
        throw_hr(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, d.frames[i].allocator.Get(), nullptr,
                                             IID_PPV_ARGS(d.frames[i].command_list.GetAddressOf())),
                 "CreateCommandList");
        throw_hr(d.frames[i].command_list->Close(), "initial cmd close");
        d.frames[i].fence_value = 0;
    }

    // Per-frame GPU timestamp query/readback. The query heap is shared, but each
    // frame slot owns its 16-byte readback buffer. We only map it after the
    // corresponding frame fence completes, so this adds no GPU/CPU sync to the
    // steady-state render path.
    {
        D3D12_QUERY_HEAP_DESC qd{};
        qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        qd.Count = HelloO3dRenderer::kFrameCount * HelloO3dRenderer::kGpuStampCount;
        throw_hr(d.device->CreateQueryHeap(&qd, IID_PPV_ARGS(d.timestamp_query_heap.GetAddressOf())),
                 "Create timestamp query heap");
        if (FAILED(d.queue->GetTimestampFrequency(&d.timestamp_frequency)) || d.timestamp_frequency == 0)
            throw std::runtime_error("GetTimestampFrequency failed");
        {
            UINT64 gpu_ts = 0, cpu_ts = 0;
            if (SUCCEEDED(d.queue->GetClockCalibration(&gpu_ts, &cpu_ts))) {
                omsi::log::info("GPU_CLOCK freq=" + std::to_string(d.timestamp_frequency) +
                                " calib_gpu=" + std::to_string(gpu_ts) + " calib_qpc=" + std::to_string(cpu_ts));
            }
        }

        CD3DX12_HEAP_PROPERTIES readback_heap(D3D12_HEAP_TYPE_READBACK);
        const auto readback_desc =
            CD3DX12_RESOURCE_DESC::Buffer(sizeof(UINT64) * HelloO3dRenderer::kGpuStampCount);
        for (std::uint32_t i = 0; i < kFrameCount; ++i) {
            throw_hr(d.device->CreateCommittedResource(
                         &readback_heap, D3D12_HEAP_FLAG_NONE, &readback_desc,
                         D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                         IID_PPV_ARGS(d.frames[i].timestamp_readback.GetAddressOf())),
                     "Create timestamp readback");
        }
    }

    // Dedicated upload list (texture/mesh offline) — never shares a frame's in-flight allocator.
    throw_hr(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                               IID_PPV_ARGS(d.upload_allocator.GetAddressOf())),
             "CreateUploadAllocator");
    throw_hr(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, d.upload_allocator.Get(), nullptr,
                                         IID_PPV_ARGS(d.upload_command_list.GetAddressOf())),
             "CreateUploadCommandList");
    throw_hr(d.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(d.fence.GetAddressOf())), "CreateFence");
    d.fence_event = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!d.fence_event) throw std::runtime_error("CreateEvent failed");

    D3D12_TEXTURE_COPY_LOCATION dst_loc{};
    dst_loc.pResource = d.white_texture.Get();
    dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst_loc.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION src_loc{};
    src_loc.pResource = white_upload.Get();
    src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src_loc.PlacedFootprint.Offset = 0;
    src_loc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src_loc.PlacedFootprint.Footprint.Width = 1;
    src_loc.PlacedFootprint.Footprint.Height = 1;
    src_loc.PlacedFootprint.Footprint.Depth = 1;
    src_loc.PlacedFootprint.Footprint.RowPitch = 256;
    d.upload_command_list->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
    D3D12_RESOURCE_BARRIER white_barrier = dx12_transition_barrier(
        d.white_texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    d.upload_command_list->ResourceBarrier(1, &white_barrier);
    throw_hr(d.upload_command_list->Close(), "white cmd close");

    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 white_fence = d.fence_value++;
    throw_hr(d.queue->Signal(d.fence.Get(), white_fence), "white Signal");
    if (d.fence->GetCompletedValue() < white_fence) {
        throw_hr(d.fence->SetEventOnCompletion(white_fence, d.fence_event), "white SetEventOnCompletion");
        WaitForSingleObject(d.fence_event, INFINITE);
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
    srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv_desc.Texture2D.MipLevels = 1;
    omsi_gl_create_srv(d.device, d.white_texture.Get(), &srv_desc, srv_cpu_white);
    d.srv_next = 1;

    D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle = d.rtv_heap->GetCPUDescriptorHandleForHeapStart();
    for (std::uint32_t i = 0; i < kFrameCount; ++i) {
        throw_hr(d.swapchain->GetBuffer(i, IID_PPV_ARGS(d.render_targets[i].GetAddressOf())), "GetBuffer");
        d.device->CreateRenderTargetView(d.render_targets[i].Get(), nullptr, rtv_handle);
        rtv_handle.ptr += static_cast<SIZE_T>(rtv_descriptor_size_);
    }

    d.gfx = graphics_;
    pick_msaa_quality();
    if (!gl_ && !d.look.init(d.device.Get())) omsi::log::warn("picture passes off: their shaders are not available");
    create_scene_targets();

    throw_hr(d.upload_allocator->Reset(), "upload allocator reset after white");
    d.tex_slots[0].allocator = d.upload_allocator;
    d.tex_slots[0].list = d.upload_command_list;
    d.tex_slot_cur = 0;
    if (!gl_) { // (the memory a map's first tiles ask for, before there is a map)
        pool_warm(d.device.Get());
        vb_pool_warm(d.device.Get(), d.vb_pool);
    }

    d.viewport = {0.f, 0.f, static_cast<float>(width_), static_cast<float>(height_), 0.f, 1.f};
    scene_viewport_rect(width_, height_, d.viewport, d.scissor);
    return true;
}
void HelloO3dRenderer::wait_pending_texture_uploads() {
    if (!impl_ || !impl_->fence) return;
    auto& d = *impl_;
    const UINT64 done = d.fence->GetCompletedValue();
    for (std::uint32_t i = 0; i < Impl::kTexUploadSlots; ++i) {
        auto& s = d.tex_slots[i];
        if (i == d.tex_slot_cur || s.fence == 0 || done < s.fence) continue;
        s.fence = 0;
        for (auto& r : s.scratch) pool_retire_buffer(std::move(r)); // (back to the pool, not freed on this thread)
        s.scratch.clear();
    }
    if (d.pending_tex_upload_fence == 0 || done < d.pending_tex_upload_fence) return;
    d.pending_tex_upload_fence = 0;
    for (auto& r : d.texture_upload_scratch) pool_retire_buffer(std::move(r)); // (back to the pool, not freed on this thread)
    d.texture_upload_scratch.clear();
}

// Ring of texture upload lists (like proc_slots for VB/IB on the COPY queue): take any slot whose
// last submit finished, instead of refusing while the single list was in flight. Mesh copies use
// their own allocators, so a busy COPY queue no longer blocks texture uploads.
bool HelloO3dRenderer::try_reset_upload_allocator() {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || !impl_->upload_allocator || !impl_->fence || !impl_->device) return false;
    auto& d = *impl_;
    const UINT64 done = d.fence->GetCompletedValue();
    {
        auto& cur = d.tex_slots[d.tex_slot_cur];
        if (!cur.allocator) {
            cur.allocator = d.upload_allocator;
            cur.list = d.upload_command_list;
        }
        if (d.pending_tex_upload_fence != 0) cur.fence = d.pending_tex_upload_fence;
        for (auto& r : d.texture_upload_scratch) cur.scratch.push_back(std::move(r));
        d.texture_upload_scratch.clear();
        d.pending_tex_upload_fence = 0;
    }
    for (std::uint32_t n = 0; n < Impl::kTexUploadSlots; ++n) {
        const std::uint32_t i = (d.tex_slot_cur + n) % Impl::kTexUploadSlots;
        auto& s = d.tex_slots[i];
        if (s.allocator && s.fence != 0 && done < s.fence) continue;
        try {
            if (!s.allocator) {
                throw_hr(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                          IID_PPV_ARGS(s.allocator.GetAddressOf())),
                         "tex ring allocator");
                throw_hr(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s.allocator.Get(), nullptr,
                                                     IID_PPV_ARGS(s.list.GetAddressOf())),
                         "tex ring list");
                throw_hr(s.list->Close(), "tex ring list close");
            }
        } catch (...) {
            s.allocator.Reset();
            s.list.Reset();
            continue;
        }
        // (a list that somebody could not close stays broken for good, and with it every picture after it came out white)
        if (FAILED(s.allocator->Reset()) || FAILED(s.list->Reset(s.allocator.Get(), nullptr)) || FAILED(s.list->Close())) {
            static int said = 0;
            if (said++ < 20) omsi::log::warn("texture upload list " + std::to_string(i) + " was broken: made again");
            s.allocator.Reset();
            s.list.Reset();
            try {
                throw_hr(d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(s.allocator.GetAddressOf())), "tex ring allocator");
                throw_hr(d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s.allocator.Get(), nullptr, IID_PPV_ARGS(s.list.GetAddressOf())),
                         "tex ring list");
                throw_hr(s.list->Close(), "tex ring list close");
            } catch (...) {
                s.allocator.Reset();
                s.list.Reset();
                continue;
            }
        }
        s.fence = 0;
        for (auto& r : s.scratch) pool_retire_buffer(std::move(r)); // (back to the pool, not freed on this thread)
        s.scratch.clear();
        d.tex_slot_cur = i;
        d.upload_allocator = s.allocator;
        d.upload_command_list = s.list;
        d.pending_upload_reset = false;
        return true;
    }
    // All slots in flight: restore the current slot's pending fence so waits still see it.
    d.pending_tex_upload_fence = d.tex_slots[d.tex_slot_cur].fence;
    d.pending_upload_reset = true;
    return false;
}

bool HelloO3dRenderer::reset_upload_command_list(const char* reason) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || !impl_->device || !impl_->upload_command_list || !impl_->upload_allocator ||
        !try_reset_upload_allocator())
        return false;
    auto& d = *impl_;
    const HRESULT hr = d.upload_command_list->Reset(d.upload_allocator.Get(), nullptr);
    if (SUCCEEDED(hr)) return true;
    omsi::log::error(std::string("texture upload command-list reset failed: ") + (reason ? reason : "unknown") +
                     " hr=" + std::to_string(static_cast<unsigned>(hr)));
    recover_upload_command_list(reason);
    return false;
}

void HelloO3dRenderer::recover_upload_command_list(const char* reason) noexcept {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || !impl_->device) return;
    auto& d = *impl_;
    const HRESULT old_close = d.upload_command_list ? d.upload_command_list->Close() : E_POINTER;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    HRESULT hr = d.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                  IID_PPV_ARGS(allocator.GetAddressOf()));
    if (SUCCEEDED(hr))
        hr = d.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                         IID_PPV_ARGS(list.GetAddressOf()));
    if (SUCCEEDED(hr)) hr = list->Close();
    if (FAILED(hr)) {
        omsi::log::error(std::string("texture upload list recovery failed: ") + (reason ? reason : "unknown") +
                         " hr=" + std::to_string(static_cast<unsigned>(hr)) +
                         " old_close_hr=" + std::to_string(static_cast<unsigned>(old_close)));
        return;
    }
    auto& slot = d.tex_slots[d.tex_slot_cur];
    slot.allocator = allocator;
    slot.list = list;
    slot.fence = 0;
    slot.scratch.clear();
    d.upload_allocator = std::move(allocator);
    d.upload_command_list = std::move(list);
    d.pending_tex_upload_fence = 0;
    d.pending_upload_reset = false;
    omsi::log::warn(std::string("recovered texture upload command list after ") + (reason ? reason : "failure") +
                    " old_close_hr=" + std::to_string(static_cast<unsigned>(old_close)));
}

void HelloO3dRenderer::wait_frame_slot() {
    if (!impl_ || gl_ || !impl_->frame_slot || impl_->frame_slot_taken) return;
    const auto t0 = std::chrono::steady_clock::now();
    // (never for long: a screen that is off or a window nobody sees must not hold the editor)
    (void)WaitForSingleObjectEx(impl_->frame_slot, 100, FALSE);
    impl_->frame_slot_taken = true;
    impl_->frame_slot_wait_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void HelloO3dRenderer::wait_for_previous_frame() {
    if (!impl_ || !impl_->swapchain) return;

    impl_->perf_wait_frame_ms = 0.0;
    wait_pending_texture_uploads();

    // Swapchain back-buffer index = which FrameResource we record into next.
    frame_index_ = impl_->swapchain->GetCurrentBackBufferIndex();

    // Wait only for THIS frame slot's previous submit (kFrameCount frames ago).
    const UINT64 fence_to_wait = impl_->frames[frame_index_].fence_value;
    const auto wait_t0 = std::chrono::steady_clock::now();
    if (fence_to_wait != 0 && impl_->fence->GetCompletedValue() < fence_to_wait) {
        throw_hr(impl_->fence->SetEventOnCompletion(fence_to_wait, impl_->fence_event), "SetEventOnCompletion");
        WaitForSingleObject(impl_->fence_event, INFINITE);
    }
    impl_->perf_wait_frame_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wait_t0).count();
    // A long wait is evidence about queue pressure, not permission to reuse GPU resources early.
    // Rate-limit diagnostics so logging itself cannot become a frame hitch.
    static std::uint64_t slow_fence_samples = 0;
    ++slow_fence_samples;
    if (impl_->perf_wait_frame_ms >= 8.0 &&
        ((slow_fence_samples % 120u) == 0u || impl_->perf_wait_frame_ms >= 100.0)) {
        const UINT64 completed = impl_->fence->GetCompletedValue();
        omsi::log::info("DX12_FRAME_FENCE_WAIT ms=" + std::to_string(impl_->perf_wait_frame_ms) +
                        " slot=" + std::to_string(frame_index_) +
                        " target=" + std::to_string(fence_to_wait) +
                        " completed=" + std::to_string(completed) +
                        " frames=" + std::to_string(kFrameCount));
    }

    // The fence guarantees that the GPU has written the timestamp readback.
    // Read it now, before this frame slot is reused.
    if (fence_to_wait != 0 && impl_->frames[frame_index_].timestamp_readback && impl_->timestamp_frequency) {
        void* mapped = nullptr;
        const D3D12_RANGE read_range{0, sizeof(UINT64) * HelloO3dRenderer::kGpuStampCount};
        if (SUCCEEDED(impl_->frames[frame_index_].timestamp_readback->Map(0, &read_range, &mapped)) && mapped) {
            const auto* ts = static_cast<const UINT64*>(mapped);
            const double freq = static_cast<double>(impl_->timestamp_frequency);
            auto ms_between = [freq](UINT64 a, UINT64 b) -> double {
                return b >= a && freq > 0.0 ? (1000.0 * static_cast<double>(b - a) / freq) : 0.0;
            };
            const UINT64 t0 = ts[0];
            const UINT64 t1 = ts[1];
            const UINT64 t2 = ts[2];
            // (resolve, SMAA, ambient occlusion and bloom were counted as interface: 2 ms of "UI" that was not)
            const bool full = impl_->stamps_full[frame_index_];
            impl_->perf_last_gpu_world_ms = full ? ms_between(t0, t1) : 0.0;
            impl_->perf_last_gpu_scene_ms = ms_between(t0, full ? ts[13] : t1);
            impl_->perf_last_gpu_ui_ms = ms_between(full ? ts[13] : t1, t2);
            impl_->perf_last_gpu_ms = ms_between(t0, t2);
            impl_->perf_last_gpu_csm_ms = impl_->stamps_csm[frame_index_] ? ms_between(ts[10], ts[11]) : 0.0;
            impl_->fps.measured(frame_index_, impl_->perf_last_gpu_ms + impl_->perf_last_gpu_csm_ms, full);
            street_water_measured(*impl_, frame_index_, ts, freq);
            if (impl_->stamps_full[frame_index_]) {
                // GPU_PASS: where the picture's time goes, averaged
                constexpr int kP = 11; // (the intervals between the stamps; the shadow maps after them)
                static double s_p[kP + 1]{};
                static int s_n = 0;
                const UINT64 seq[kP + 1] = {ts[0], ts[12], ts[3], ts[4], ts[5], ts[6], ts[7], ts[8], ts[1], ts[9], ts[13], ts[2]};
                for (int k = 0; k < kP; ++k) s_p[k] += ms_between(seq[k], seq[k + 1]);
                s_p[kP] += impl_->perf_last_gpu_csm_ms;
                if (++s_n >= 300) {
                    char b[400];
                    double all = 0.0;
                    for (const double v : s_p) all += v;
                    std::snprintf(b, sizeof(b),
                                  "GPU_PASS avg_ms total=%.2f shadows=%.2f zpre=%.2f sky=%.2f terrain=%.2f opaque=%.2f alpha=%.2f "
                                  "decal/rails=%.2f water/fx=%.2f mirrors=%.2f resolve=%.2f look=%.2f ui=%.2f views=%.2f",
                                  all / s_n, s_p[kP] / s_n, s_p[0] / s_n, s_p[1] / s_n, s_p[2] / s_n, s_p[3] / s_n, s_p[4] / s_n,
                                  s_p[5] / s_n, s_p[6] / s_n, s_p[7] / s_n, s_p[8] / s_n, s_p[9] / s_n, s_p[10] / s_n,
                                  static_cast<double>(std::exchange(impl_->views_drawn, 0u)) / s_n);
                    omsi::log::info(b);
                    for (double& v : s_p) v = 0.0;
                    s_n = 0;
                }
            }
            impl_->frames[frame_index_].timestamp_readback->Unmap(0, nullptr);
        }
    }
}

// Wait until GPU finished ALL in-flight FrameResources + pending tex uploads.
// Required before Reset(upload_allocator) from offline texture/mesh paths.
void HelloO3dRenderer::wait_gpu_idle_for_upload(const char* reason) {
    if (!impl_ || !impl_->fence) return;
    using SteadyClock = std::chrono::steady_clock;
    const auto total_t0 = SteadyClock::now();
    double flush_ms = 0.0;
    double direct_wait_ms = 0.0;
    double copy_wait_ms = 0.0;

    const auto flush_t0 = SteadyClock::now();
    flush_proc_uploads();
    flush_ms = std::chrono::duration<double, std::milli>(SteadyClock::now() - flush_t0).count();

    auto& d = *impl_;
    if (d.pending_tex_upload_fence != 0 && d.fence->GetCompletedValue() < d.pending_tex_upload_fence) {
        const auto t0 = SteadyClock::now();
        throw_hr(d.fence->SetEventOnCompletion(d.pending_tex_upload_fence, d.fence_event), "tex idle fence");
        WaitForSingleObject(d.fence_event, INFINITE);
        direct_wait_ms += std::chrono::duration<double, std::milli>(SteadyClock::now() - t0).count();
    }
    d.pending_tex_upload_fence = 0;
    for (auto& r : d.texture_upload_scratch) pool_retire_buffer(std::move(r)); // (back to the pool, not freed on this thread)
    d.texture_upload_scratch.clear();
    UINT64 max_fence = 0;
    for (std::uint32_t i = 0; i < kFrameCount; ++i) {
        if (impl_->frames[i].fence_value > max_fence) max_fence = impl_->frames[i].fence_value;
    }
    for (auto& s : d.tex_slots) {
        if (s.fence > max_fence) max_fence = s.fence;
    }
    if (max_fence != 0 && impl_->fence->GetCompletedValue() < max_fence) {
        const auto t0 = SteadyClock::now();
        throw_hr(impl_->fence->SetEventOnCompletion(max_fence, impl_->fence_event), "upload idle fence");
        WaitForSingleObject(impl_->fence_event, INFINITE);
        direct_wait_ms += std::chrono::duration<double, std::milli>(SteadyClock::now() - t0).count();
    }
    // Also drain COPY queue (mesh/texture uploads). This wait is intentional for resource
    // destruction/reuse; keep it safe, but make its cost visible in the perf log.
    if (impl_->copy_fence && impl_->copy_fence_value != 0) {
        if (impl_->copy_fence->GetCompletedValue() < impl_->copy_fence_value) {
            const auto t0 = SteadyClock::now();
            throw_hr(impl_->copy_fence->SetEventOnCompletion(impl_->copy_fence_value, impl_->copy_fence_event),
                     "copy idle fence");
            WaitForSingleObject(impl_->copy_fence_event, INFINITE);
            copy_wait_ms += std::chrono::duration<double, std::milli>(SteadyClock::now() - t0).count();
        }
    }
    for (auto& s : d.tex_slots) {
        s.fence = 0;
        for (auto& r : s.scratch) pool_retire_buffer(std::move(r)); // (back to the pool, not freed on this thread)
        s.scratch.clear();
    }

    const double total_ms = std::chrono::duration<double, std::milli>(SteadyClock::now() - total_t0).count();
    static std::uint64_t slow_idle_samples = 0;
    ++slow_idle_samples;
    if (total_ms >= 8.0 && ((slow_idle_samples % 120u) == 0u || total_ms >= 100.0)) {
        omsi::log::info("DX12_UPLOAD_IDLE_WAIT reason=" + std::string(reason ? reason : "unspecified") +
                        " ms=" + std::to_string(total_ms) +
                        " flush_ms=" + std::to_string(flush_ms) +
                        " direct_wait_ms=" + std::to_string(direct_wait_ms) +
                        " copy_wait_ms=" + std::to_string(copy_wait_ms) +
                        " max_fence=" + std::to_string(max_fence) +
                        " copy_fence=" + std::to_string(impl_->copy_fence_value));
    }
}

bool HelloO3dRenderer::is_gpu_idle() const {
    if (!impl_ || !impl_->fence) return true;
    return impl_->fence->GetCompletedValue() + 1 >= impl_->fence_value;
}

void HelloO3dRenderer::shutdown() {
    if (impl_) set_texture_block_device(nullptr);
    if (gl_) gl_shutdown();
    if (gl_dummy_hwnd_) {
        DestroyWindow(gl_dummy_hwnd_);
        gl_dummy_hwnd_ = nullptr;
    }
    if (!impl_) return;
    imgui_overlay_ = nullptr;
    if (impl_->fence && impl_->queue) wait_for_previous_frame();
    if (impl_->constant_buffer && impl_->cb_ring_cpu) {
        impl_->constant_buffer->Unmap(0, nullptr);
        impl_->cb_ring_cpu = nullptr;
    }
    if (impl_->axis_constant_buffer && impl_->axis_cb_cpu) {
        impl_->axis_constant_buffer->Unmap(0, nullptr);
        impl_->axis_cb_cpu = nullptr;
    }
    if (impl_->instance_buffer && impl_->instance_buffer_cpu) {
        impl_->instance_buffer->Unmap(0, nullptr);
        impl_->instance_buffer_cpu = nullptr;
    }
    if (impl_->fence_event) CloseHandle(impl_->fence_event);
    if (impl_->frame_slot) CloseHandle(impl_->frame_slot);
    impl_->temporal.release();
    gfx::streamline::stop(impl_->device.Get(), impl_->swapchain); // (DLSS, if it ran: before the chain and the device go)
    delete impl_;
    impl_ = nullptr;
}

void HelloO3dRenderer::set_imgui_overlay(omsi::ui::ImGuiOverlay* overlay) { imgui_overlay_ = overlay; }
void HelloO3dRenderer::set_ultralight_overlay(omsi::ui::UltralightOverlay* overlay) {
    ultralight_overlay_ = overlay;
}

void HelloO3dRenderer::set_vehicle_coronas(const float* lamps10, int count, float strength) {
    if (!impl_) return;
    auto& v = impl_->vehicle_coronas;
    v.clear();
    if (!lamps10 || count <= 0) return;
    const int n = (std::min)(count, static_cast<int>(kSwCoronaMax));
    v.reserve(static_cast<std::size_t>(n) * 12u);
    for (int i = 0; i < n; ++i) {
        const float* q = lamps10 + static_cast<std::size_t>(i) * 10u;
        const bool directional = (q[3] * q[3] + q[4] * q[4] + q[5] * q[5]) > 1e-4f;
        // (the size carries the kind: + 200 a street lamp, + 300 a traffic light's or a sign's lamp)
        const float plus = q[9] >= 300.f ? 300.f : q[9] >= 200.f ? 200.f : 0.f;
        const float size = (std::clamp)(q[9] - plus, 0.03f, 20.f);
        const float kind = plus == 300.f ? (directional ? 4.f : 3.f) : plus == 200.f ? 2.f : directional ? 1.f : 0.f;
        v.insert(v.end(), {q[0], q[1], q[2], size, q[3], q[4], q[5], kind, q[6], q[7], q[8], strength});
    }
    // (a lamp that goes on or off is a new picture for a camera that stands still)
    static std::uint64_t s_seen = 0;
    scene_dirty_if(*impl_, s_seen, scene_hash_floats_q(v.data(), v.size()), "coronas");
}

void HelloO3dRenderer::set_scene_lights(const SceneLight* lights, int count, float ambient_scale) {
    if (impl_) { static std::uint64_t s_h_ = 0; std::uint64_t h_ = scene_hash_floats_q(&ambient_scale, 1); if (lights && count > 0) h_ = scene_hash_floats_q(reinterpret_cast<const float*>(lights), static_cast<std::size_t>(count) * (sizeof(SceneLight) / sizeof(float)), h_ ^ static_cast<std::uint64_t>(count)); scene_dirty_if(*impl_, s_h_, h_, "lights"); }
    if (!impl_) return;
    auto& d = *impl_;
    d.ambient_scale = ambient_scale > 0.01f ? ambient_scale : 1.f;
    d.scene_light_count = 0;
    // Every light the app hands over (all of the view radius, nearest first, up to 512) goes to the
    // ShadowCB with a 48 x 48 world grid over their reach: each pixel loops only the lights covering its
    // cell. (Was: the nearest 32, each looped by every pixel - lamps further off never lit the street.)
    constexpr int kMaxXLights = 512;
    constexpr int kGrid = 48;
    constexpr std::size_t kBlob = kBusCbOffset - 272; // (after it: the bus's boxes and the wet road's mirror)
    constexpr std::size_t kLightOff = 16;
    constexpr std::size_t kCellOff = kLightOff + static_cast<std::size_t>(kMaxXLights) * 32;
    constexpr std::size_t kIdxOff = kCellOff + static_cast<std::size_t>(kGrid * kGrid) * 4;
    constexpr std::size_t kIdxCap = (kBlob - kIdxOff) / 2;
    std::uint64_t h = 1469598103934665603ull ^ static_cast<std::uint64_t>(count < 0 ? 0 : count);
    if (lights && count > 0)
        h = scene_hash_floats_q(reinterpret_cast<const float*>(lights),
                                static_cast<std::size_t>(count) * (sizeof(SceneLight) / sizeof(float)), h);
    if (h == d.xlight_hash && !d.xlight_blob.empty()) return; // same lights: grid and CB stay
    d.xlight_hash = h;
    d.xlight_blob.assign(kBlob, 0);
    d.xlight_dirty = true;
    d.xlight_count = 0;
    if (!lights || count <= 0) return;
    const int nx = count > kMaxXLights ? kMaxXLights : count;
    std::uint8_t* blob = d.xlight_blob.data();
    float* lrec = reinterpret_cast<float*>(blob + kLightOff);
    float minx = 1.e30f, miny = 1.e30f, maxx = -1.e30f, maxy = -1.e30f;
    for (int i = 0; i < nx; ++i) {
        float* o = lrec + static_cast<std::size_t>(i) * 8;
        const float core = lights[i].range > 0.5f ? lights[i].range : 0.5f;
        const float inten = lights[i].intensity > 0.f ? lights[i].intensity : 1.f;
        const float cut = core * 6.f; // cut-off (openOMSI: six times the core)
        o[0] = lights[i].x;
        o[1] = lights[i].y;
        o[2] = lights[i].z;
        o[3] = lights[i].interior < -0.5f ? -core : core; // (negative: the own bus's headlight pool, see ps)
        o[4] = lights[i].r * inten;
        o[5] = lights[i].g * inten;
        o[6] = lights[i].b * inten;
        o[7] = lights[i].interior > 0.5f ? -cut : cut; // (negative: an interior-only lamp, see ps)
        minx = (std::min)(minx, lights[i].x - cut);
        miny = (std::min)(miny, lights[i].y - cut);
        maxx = (std::max)(maxx, lights[i].x + cut);
        maxy = (std::max)(maxy, lights[i].y + cut);
    }
    const float cell = (std::max)(8.f, (std::max)(maxx - minx, maxy - miny) / static_cast<float>(kGrid) + 0.01f);
    std::vector<std::uint32_t> cnt(static_cast<std::size_t>(kGrid * kGrid), 0u);
    std::vector<std::array<int, 4>> rect(static_cast<std::size_t>(nx));
    std::size_t total = 0;
    int used = 0;
    auto cell_of = [&](float v, float o) {
        return (std::clamp)(static_cast<int>(std::floor((v - o) / cell)), 0, kGrid - 1);
    };
    for (int i = 0; i < nx; ++i) {
        const float* o = lrec + static_cast<std::size_t>(i) * 8;
        auto& r = rect[static_cast<std::size_t>(i)];
        const float oc = std::fabs(o[7]);
        r = {cell_of(o[0] - oc, minx), cell_of(o[1] - oc, miny), cell_of(o[0] + oc, minx), cell_of(o[1] + oc, miny)};
        const std::size_t c = static_cast<std::size_t>(r[2] - r[0] + 1) * static_cast<std::size_t>(r[3] - r[1] + 1);
        if (total + c > kIdxCap) break; // index list full: the farther lights stay out
        total += c;
        for (int y = r[1]; y <= r[3]; ++y)
            for (int x = r[0]; x <= r[2]; ++x) ++cnt[static_cast<std::size_t>(y * kGrid + x)];
        used = i + 1;
    }
    std::vector<std::uint32_t> fill(cnt.size(), 0u);
    std::uint32_t* cells = reinterpret_cast<std::uint32_t*>(blob + kCellOff);
    std::uint32_t acc = 0;
    for (std::size_t c = 0; c < cnt.size(); ++c) {
        fill[c] = acc;
        cells[c] = (acc << 10) | (std::min)(cnt[c], 1023u);
        acc += cnt[c];
    }
    std::uint16_t* idx = reinterpret_cast<std::uint16_t*>(blob + kIdxOff);
    for (int i = 0; i < used; ++i) {
        const auto& r = rect[static_cast<std::size_t>(i)];
        for (int y = r[1]; y <= r[3]; ++y)
            for (int x = r[0]; x <= r[2]; ++x) idx[fill[static_cast<std::size_t>(y * kGrid + x)]++] = static_cast<std::uint16_t>(i);
    }
    float* info = reinterpret_cast<float*>(blob);
    info[0] = static_cast<float>(used);
    info[1] = minx;
    info[2] = miny;
    info[3] = cell;
    d.xlight_count = used;
    return;
    const int n = count > 4 ? 4 : count;
    for (int i = 0; i < n; ++i) {
        d.scene_lights[i][0] = lights[i].x;
        d.scene_lights[i][1] = lights[i].y;
        d.scene_lights[i][2] = lights[i].z;
        d.scene_lights[i][3] = lights[i].range > 0.5f ? lights[i].range : 8.f;
        d.scene_lights[i][4] = lights[i].r;
        d.scene_lights[i][5] = lights[i].g;
        d.scene_lights[i][6] = lights[i].b;
        d.scene_lights[i][7] = lights[i].intensity > 0.f ? lights[i].intensity : 1.f;
    }
    d.scene_light_count = n;
}

void HelloO3dRenderer::set_sun_lighting(float dir_x, float dir_y, float dir_z, float color_r, float color_g,
                                        float color_b, bool enable_shadows, std::uint32_t shadow_map_size) {
    if (impl_) { const float a_[6] = {dir_x, dir_y, dir_z, color_r, color_g, color_b}; static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(a_, 6) ^ (enable_shadows ? 1ull : 0ull) ^ (static_cast<std::uint64_t>(shadow_map_size) << 8), "sun"); }
    if (!impl_) return;
    auto& d = *impl_;
    float len = std::sqrt(dir_x * dir_x + dir_y * dir_y + dir_z * dir_z);
    if (len < 1e-4f) {
        dir_x = 0.4f;
        dir_y = 0.22f;
        dir_z = 0.88f;
        len = 1.f;
    }
    d.sun_dir[0] = dir_x / len;
    d.sun_dir[1] = dir_y / len;
    d.sun_dir[2] = dir_z / len;
    {
        const float dot = d.sun_dir[0] * d.shadow_sun_dir[0] + d.sun_dir[1] * d.shadow_sun_dir[1] +
                          d.sun_dir[2] * d.shadow_sun_dir[2];
        // (at most every 0.3 s: at x3600 the sun moves 15 degrees a second - all cascades 15 times a second)
        static auto s_last_step = std::chrono::steady_clock::time_point{};
        const auto now = std::chrono::steady_clock::now();
        if (dot < 0.99984770f && now - s_last_step > std::chrono::milliseconds(300)) { // (cos 1 degree)
            s_last_step = now;
            for (int k = 0; k < 3; ++k) d.shadow_sun_dir[k] = d.sun_dir[k];
            d.shadow_dir_dirty = true;
        }
    }
    d.sun_color[0] = color_r;
    d.sun_color[1] = color_g;
    d.sun_color[2] = color_b;
    d.sun_shadow_enable = enable_shadows ? 1.f : 0.f;
    if (shadow_map_size >= 512 && shadow_map_size <= 4096) d.sun_shadow_map_size = shadow_map_size;
}

void HelloO3dRenderer::set_clear_color(float r, float g, float b) {
    if (impl_) { const float a_[3] = {r, g, b}; static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(a_, 3), "clear"); }
    if (!impl_) return;
    impl_->clear_rgb[0] = r;
    impl_->clear_rgb[1] = g;
    impl_->clear_rgb[2] = b;
}

void HelloO3dRenderer::set_sky_visuals(float zenith_r, float zenith_g, float zenith_b, float horizon_r,
                                       float horizon_g, float horizon_b, float sun_dir_x, float sun_dir_y,
                                       float sun_dir_z, float sun_r, float sun_g, float sun_b,
                                       float sun_intensity, bool enabled) {
    if (impl_) { const float a_[14] = {zenith_r, zenith_g, zenith_b, horizon_r, horizon_g, horizon_b, sun_dir_x, sun_dir_y, sun_dir_z, sun_r, sun_g, sun_b, sun_intensity, enabled ? 1.f : 0.f}; static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(a_, 14), "sky_visuals"); }
    if (!impl_) return;
    auto& d = *impl_;
    d.sky_enabled = enabled;
    d.sky_zenith[0] = zenith_r;
    d.sky_zenith[1] = zenith_g;
    d.sky_zenith[2] = zenith_b;
    d.sky_horizon[0] = horizon_r;
    d.sky_horizon[1] = horizon_g;
    d.sky_horizon[2] = horizon_b;
    float len = std::sqrt(sun_dir_x * sun_dir_x + sun_dir_y * sun_dir_y + sun_dir_z * sun_dir_z);
    if (len < 1e-4f) {
        sun_dir_x = 0.4f;
        sun_dir_y = 0.22f;
        sun_dir_z = 0.88f;
        len = 1.f;
    }
    d.sky_sun_dir[0] = sun_dir_x / len;
    d.sky_sun_dir[1] = sun_dir_y / len;
    d.sky_sun_dir[2] = sun_dir_z / len;
    d.sky_sun_color[0] = sun_r;
    d.sky_sun_color[1] = sun_g;
    d.sky_sun_color[2] = sun_b;
    d.sky_sun_intensity = sun_intensity;
}

ID3D12Device* HelloO3dRenderer::dx12_device() const {
    return impl_ ? impl_->device.Get() : nullptr;
}

ID3D12CommandQueue* HelloO3dRenderer::dx12_command_queue() const {
    return impl_ ? impl_->queue.Get() : nullptr;
}

namespace {
// one mirror's render target, depth and the 2-descriptor material table (t0 = t1 = its picture) its meshes bind
bool ensure_mirror_rt(HelloO3dRenderer::Impl& d, int i) {
    using Impl = HelloO3dRenderer::Impl;
    if (i < 0 || i >= Impl::kMaxMirrors || !d.device) return false;
    auto& m = d.mirrors[i];
    if (m.ready) return true;
    try {
        if (!d.mirror_rtv_heap) {
            D3D12_DESCRIPTOR_HEAP_DESC hd{};
            hd.NumDescriptors = Impl::kMaxMirrors;
            hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            throw_hr(d.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(d.mirror_rtv_heap.GetAddressOf())), "mirror RTV heap");
            hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
            throw_hr(d.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(d.mirror_dsv_heap.GetAddressOf())), "mirror DSV heap");
        }
        const UINT px = d.mirror_px_of(i);
        const UINT samples = (std::max)(1u, d.msaa_samples);
        const UINT quality = samples > 1 ? d.msaa_quality : 0;
        CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
        D3D12_RESOURCE_DESC cd{};
        cd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        cd.Width = px;
        cd.Height = px;
        cd.DepthOrArraySize = 1;
        cd.MipLevels = 1;
        cd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        cd.SampleDesc.Count = samples;
        cd.SampleDesc.Quality = quality;
        cd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE cv{};
        cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        cv.Color[0] = d.clear_rgb[0];
        cv.Color[1] = d.clear_rgb[1];
        cv.Color[2] = d.clear_rgb[2];
        cv.Color[3] = 1.f;
        const D3D12_RESOURCE_STATES c0 = samples > 1 ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        throw_hr(d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &cd, c0, &cv, IID_PPV_ARGS(m.color.GetAddressOf())),
                 "mirror color");
        m.color_state = c0;
        if (samples > 1) {
            D3D12_RESOURCE_DESC td = cd;
            td.SampleDesc.Count = 1;
            td.SampleDesc.Quality = 0;
            td.Flags = D3D12_RESOURCE_FLAG_NONE;
            throw_hr(d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                                       nullptr, IID_PPV_ARGS(m.tex.GetAddressOf())),
                     "mirror tex");
        } else {
            m.tex = m.color;
        }
        D3D12_RESOURCE_DESC dd = cd;
        dd.Format = i == Impl::kEnvRt ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_D32_FLOAT; // (the reflections read theirs)
        dd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE dv{};
        dv.Format = DXGI_FORMAT_D32_FLOAT;
        dv.DepthStencil.Depth = 0.f; // reverse-Z
        throw_hr(d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &dd, D3D12_RESOURCE_STATE_DEPTH_WRITE, &dv,
                                                   IID_PPV_ARGS(m.depth.GetAddressOf())),
                 "mirror depth");
        const UINT rtv_inc = d.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        const UINT dsv_inc = d.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        m.rtv = offset_cpu_handle(d.mirror_rtv_heap->GetCPUDescriptorHandleForHeapStart(), rtv_inc, static_cast<UINT>(i));
        m.dsv = offset_cpu_handle(d.mirror_dsv_heap->GetCPUDescriptorHandleForHeapStart(), dsv_inc, static_cast<UINT>(i));
        D3D12_RENDER_TARGET_VIEW_DESC rv{};
        rv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        rv.ViewDimension = samples > 1 ? D3D12_RTV_DIMENSION_TEXTURE2DMS : D3D12_RTV_DIMENSION_TEXTURE2D;
        d.device->CreateRenderTargetView(m.color.Get(), &rv, m.rtv);
        D3D12_DEPTH_STENCIL_VIEW_DESC dsvd{};
        dsvd.Format = DXGI_FORMAT_D32_FLOAT;
        dsvd.ViewDimension = samples > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
        d.device->CreateDepthStencilView(m.depth.Get(), &dsvd, m.dsv);
        // the material table: two SRV slots each, below the depth, SMAA and scene images (the last 9 slots; the 4th
        // mirror's view was written over the scene depth's) and above the wet road's block (kMirrorSrvSlot)
        const std::uint32_t slot = kSrvDescriptorCount - 32u + 2u * static_cast<std::uint32_t>(i);
        static_assert(32u - 2u * Impl::kMaxMirrors >= 9u && kMirrorSrvSlot + 11u <= kSrvDescriptorCount - 32u);
        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels = 1;
        for (std::uint32_t k = 0; k < 2; ++k)
            omsi_gl_create_srv(d.device, 
                m.tex.Get(), &sv,
                offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot + k));
        if (i == Impl::kEnvRt) { // (no mesh shows this one: its second place is the depth's)
            sv.Format = DXGI_FORMAT_R32_FLOAT;
            if (samples > 1) sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
            d.device->CreateShaderResourceView(m.depth.Get(), &sv, offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                                                                                     kCbvDescriptorCount + slot + 1u));
        }
        m.srv_gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot);
        m.ready = true;
        m.drawn = false;
        omsi::log::info("mirror " + std::to_string(i) + ": " + std::to_string(px) + " px render target (msaa " +
                        std::to_string(samples) + ")");
    } catch (...) {
        m = {};
        return false;
    }
    return true;
}
} // namespace

void bind_env_atlas(HelloO3dRenderer::Impl& d) {
    if (!d.device || !d.srv_heap) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    d.device->CreateShaderResourceView(d.env_atlas.Get(), &sv,
                                       offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                                                         kCbvDescriptorCount + kMirrorSrvSlot + 3u));
}

bool ensure_env_atlas(HelloO3dRenderer::Impl& d) {
    using Impl = HelloO3dRenderer::Impl;
    if (!ensure_mirror_rt(d, Impl::kEnvRt)) return false;
    if (d.env_atlas) return true;
    const UINT px = d.mirror_px_of(Impl::kEnvRt);
    CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = px * 3u;
    td.Height = px * 2u + 1u; // (the last row: where from each side was taken)
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    td.SampleDesc.Count = 1;
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (FAILED(d.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                                 nullptr, IID_PPV_ARGS(d.env_atlas.ReleaseAndGetAddressOf()))))
        return false;
    if (!d.env_rtv_heap) {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = 1;
        if (FAILED(d.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(d.env_rtv_heap.GetAddressOf())))) {
            d.env_atlas.Reset();
            return false;
        }
    }
    d.device->CreateRenderTargetView(d.env_atlas.Get(), nullptr, d.env_rtv_heap->GetCPUDescriptorHandleForHeapStart());
    d.env_px = px;
    d.env_have = 0;
    d.env_side = d.env_wait = 0;
    bind_env_atlas(d);
    omsi::log::info("live reflections: 6 x " + std::to_string(px) + " px");
    return true;
}

void HelloO3dRenderer::hold_mirror_views() {
    if (impl_) impl_->mirror_draw = -1;
}

void HelloO3dRenderer::set_mirror_views(const MirrorView* views, int count, int draw_index) {
    if (!impl_) return;
    auto& d = *impl_;
    count = (std::clamp)(count, 0, Impl::kEnvRt);
    d.mirror_views.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        auto& v = d.mirror_views[static_cast<std::size_t>(i)];
        std::memcpy(&v.vp_t, views[i].view_proj_transposed, sizeof(v.vp_t));
        v.eye[0] = views[i].eye[0];
        v.eye[1] = views[i].eye[1];
        v.eye[2] = views[i].eye[2];
        v.range = views[i].range;
        (void)ensure_mirror_rt(d, i);
    }
    d.mirror_draw = (draw_index >= 0 && draw_index < count) ? draw_index : -1;
    if (count == 0)
        for (int i = 0; i < Impl::kEnvRt; ++i) d.mirrors[i].drawn = false; // (no vehicle: its meshes show their own texture again)
}

void HelloO3dRenderer::set_second_view(const MirrorView* view, int px, int every, bool sky) {
    if (!impl_ || gl_) return;
    auto& d = *impl_;
    if (!view) {
        if (!d.view_on) return;
        d.view_on = false;
        wait_gpu_idle_for_upload("second view off");
        d.mirrors[Impl::kViewRt] = {};
        d.view_near = {};
        return;
    }
    const UINT size = static_cast<UINT>((std::clamp)(px, 256, 2048));
    if (size != d.view_px && d.mirrors[Impl::kViewRt].ready) {
        wait_gpu_idle_for_upload("second view size");
        d.mirrors[Impl::kViewRt] = {};
    }
    d.view_px = size;
    d.view_every = (std::max)(1, every);
    const bool moved = !d.view_on || sky != d.view_sky || std::memcmp(&d.view_state.vp_t, view->view_proj_transposed, sizeof(d.view_state.vp_t)) != 0;
    d.view_on = true;
    d.view_sky = sky;
    std::memcpy(&d.view_state.vp_t, view->view_proj_transposed, sizeof(d.view_state.vp_t));
    for (int k = 0; k < 3; ++k) d.view_state.eye[k] = view->eye[k];
    d.view_state.range = view->range;
    const bool fresh = !d.mirrors[Impl::kViewRt].ready;
    if (!ensure_mirror_rt(d, Impl::kViewRt)) return;
    if (moved || fresh) d.view_stale = true;
    if (d.view_stale) scene_dirty_look(d, "second view"); // (the scene drawn again, or its frame is reused without this)
}

ID3D12Resource* HelloO3dRenderer::second_view_texture() const {
    if (!impl_ || !impl_->view_on) return nullptr;
    const auto& m = impl_->mirrors[Impl::kViewRt];
    return m.ready && m.drawn ? m.tex.Get() : nullptr;
}

void HelloO3dRenderer::submit_extra(ID3D12CommandList* list) {
    if (!impl_ || !list) return;
    auto& d = *impl_;
    d.queue->ExecuteCommandLists(1, &list);
    const UINT64 fv = d.fence_value++;
    if (SUCCEEDED(d.queue->Signal(d.fence.Get(), fv))) d.frames[last_drawn_frame_index_].fence_value = fv;
}

} // namespace omsi::gfx::dx12
