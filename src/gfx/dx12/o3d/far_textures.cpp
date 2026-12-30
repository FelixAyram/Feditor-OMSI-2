// The largest level of the textures nobody is near to, let go while the video memory is short and fetched again on
// coming closer. Leaving it out costs nothing: the card copies the smaller levels into a smaller texture. What is
// within kNear of the camera always shows its whole texture, and a road keeps it twice as far.
// (Without shortage nothing is touched: the far levels cost memory, not time - the card reads the small ones there.)
#include "gfx/gl/gl_dx12_hooks.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/dx12_helpers.hpp"

#include "gfx/dx12/texture/internal.hpp"
#include "gfx/dx12/texture/views.hpp"
#include "omsi/logger.hpp"

#include <cstdlib>

namespace omsi::gfx::dx12 {
namespace {

constexpr float kFar = 150.f;  // m: from here on the largest level may go
constexpr float kNear = 120.f; // m: closer than this it is fetched again
constexpr std::uint32_t kMinEdge = 1024;
constexpr std::size_t kChunksAFrame = 1500;

bool block_format(const DXGI_FORMAT f) {
    return f == DXGI_FORMAT_BC1_UNORM || f == DXGI_FORMAT_BC2_UNORM || f == DXGI_FORMAT_BC3_UNORM || f == DXGI_FORMAT_BC7_UNORM;
}

} // namespace

void HelloO3dRenderer::pump_far_textures() {
    static const bool s_on = [] {
        const char* e = std::getenv("FEDITOR_TEX_FAR");
        return !(e && *e == '0');
    }();
    if (!s_on || gl_ || !impl_ || !impl_->device || !impl_->srv_heap || !impl_->fence || !impl_->queue) return;
    auto& d = *impl_;
    auto& ft = d.far_tex;
    const UINT64 done = d.fence->GetCompletedValue();

    // --- 3. what was replaced goes once no picture on its way can still show it
    for (std::size_t i = 0; i < ft.old.size();)
        if (done >= ft.old[i].fence) {
            ft.old[i] = std::move(ft.old.back());
            ft.old.pop_back();
        } else {
            ++i;
        }

    // --- 2. copied: every view of the old one shows the new one from now on
    for (std::size_t i = 0; i < ft.moving.size();) {
        auto& m = ft.moving[i];
        if (done < m.fence) {
            ++i;
            continue;
        }
        const auto desc = m.now->GetDesc();
        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = desc.Format;
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels = desc.MipLevels;
        std::vector<SIZE_T> at;
        {
            auto& t = views::table();
            std::lock_guard<std::mutex> lk(t.mu);
            for (std::size_t k = 0; k < t.slot.size(); ++k)
                if (t.slot[k] == m.was.Get()) at.push_back(t.first + k * t.stride);
            for (const auto& [cpu, r] : t.other)
                if (r == m.was.Get()) at.push_back(cpu);
        }
        for (const SIZE_T cpu : at) omsi_gl_create_srv(d.device, m.now.Get(), &sv, D3D12_CPU_DESCRIPTOR_HANDLE{cpu});
        bool used = false;
        for (const SIZE_T cpu : at) {
            const std::size_t k = (cpu - d.srv_heap->GetCPUDescriptorHandleForHeapStart().ptr) / d.srv_stride;
            if (k < kCbvDescriptorCount || k >= kCbvDescriptorCount + kSrvDescriptorCount) continue;
            const auto it = d.texture_by_slot.find(static_cast<std::uint32_t>(k - kCbvDescriptorCount));
            if (it != d.texture_by_slot.end() && it->second == m.was) {
                it->second = m.now;
                used = true;
            }
        }
        if (used && !m.whole) ft.low.insert(m.now.Get());
        ft.low.erase(m.was.Get());
        if (used) scene_dirty_look(d, "far textures");
        ft.old.push_back({d.fence_value, std::move(m.was)}); // (the value the next frame signals)
        if (!used) ft.old.push_back({d.fence_value, std::move(m.now)});
        ft.moving[i] = std::move(ft.moving.back());
        ft.moving.pop_back();
    }

    const auto now = std::chrono::steady_clock::now();
    if (now >= ft.next_look) {
        ft.next_look = now + std::chrono::milliseconds(500);
        ft.shortage = texture_shortage();
    }
    texture_take_low([&](ID3D12Resource* r) { ft.low.insert(r); });
    if (ft.shortage == 0 && ft.low.empty()) {
        ft.cursor = 0;
        ft.near_m.clear();
        return;
    }

    // --- 1. how near the nearest user of each texture is, a share of the objects a frame
    if (ft.near_m.empty()) ft.near_m.assign(kSrvDescriptorCount, -1.f);
    const std::size_t n = d.mesh_chunks.size();
    const std::size_t end = (std::min)(n, ft.cursor + kChunksAFrame);
    const float* eye = d.camera_world_pos;
    for (; ft.cursor < end; ++ft.cursor) {
        const auto& c = d.mesh_chunks[ft.cursor];
        if (!c.aabb_cache_valid) continue;
        float q = 0.f;
        for (int k = 0; k < 3; ++k) {
            const float o = (std::max)({0.f, c.aabb_cache_min[k] - eye[k], eye[k] - c.aabb_cache_max[k]});
            q += o * o;
        }
        const float whole = std::sqrt(q);
        for (const auto* list : {&c.opaque_batches, &c.alpha_batches, &c.alpha_nozwrite_batches})
            for (const auto& b : *list) {
                if (!b.has_texture || b.srv_gpu.ptr < d.srv_heap_gpu.ptr) continue;
                const float m = b.wet_ok || b.is_on_surface ? whole * 0.5f : whole; // (roads: seen flat and long)
                const std::size_t s0 = (b.srv_gpu.ptr - d.srv_heap_gpu.ptr) / d.srv_stride;
                for (std::size_t s = s0; s < s0 + (b.pbr ? 6u : 4u) && s < kSrvDescriptorCount; ++s)
                    if (ft.near_m[s] < 0.f || m < ft.near_m[s]) ft.near_m[s] = m;
            }
    }
    if (ft.cursor < n || !ft.moving.empty()) return;
    ft.cursor = 0;

    // by texture: its nearest view
    std::unordered_map<ID3D12Resource*, float> near_of;
    {
        auto& t = views::table();
        std::lock_guard<std::mutex> lk(t.mu);
        for (std::size_t s = 0; s < kSrvDescriptorCount && s + kCbvDescriptorCount < t.slot.size(); ++s) {
            ID3D12Resource* r = t.slot[s + kCbvDescriptorCount];
            if (!r || ft.near_m[s] < 0.f) continue;
            const auto [it, fresh] = near_of.try_emplace(r, ft.near_m[s]);
            if (!fresh) it->second = (std::min)(it->second, ft.near_m[s]);
        }
    }
    std::fill(ft.near_m.begin(), ft.near_m.end(), -1.f);

    struct Job {
        float m;
        ComPtr<ID3D12Resource> r;
        std::filesystem::path file;
    };
    std::vector<Job> up, down;
    std::unordered_set<ID3D12Resource*> alive;
    for (const auto& [slot, r] : d.texture_by_slot) {
        if (!r || !alive.insert(r.Get()).second) continue;
        const auto it = near_of.find(r.Get());
        if (it == near_of.end()) continue;
        const bool low = ft.low.count(r.Get()) != 0;
        if (low ? it->second > kNear : (ft.shortage == 0 || it->second < kFar)) continue;
        const auto f = d.texture_slot_files.find(slot);
        if (f == d.texture_slot_files.end() || f->second.empty() || is_virtual_path(f->second)) continue;
        if (!low && texture_kept_whole(f->second)) continue; // (the bus one drives)
        if (!low) {
            const auto desc = r->GetDesc();
            if (!block_format(desc.Format) && desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM) continue;
            if (desc.MipLevels < 3 || (std::max)(static_cast<UINT>(desc.Width), desc.Height) < kMinEdge ||
                (desc.Width / 2) % 4 != 0 || (desc.Height / 2) % 4 != 0)
                continue;
        }
        (low ? up : down).push_back({it->second, r, f->second});
    }
    for (auto it = ft.low.begin(); it != ft.low.end();) it = alive.count(*it) ? std::next(it) : ft.low.erase(it);
    // (the nearest first when fetching, the farthest first when letting go; a few a round. On a card over its limit
    //  nothing is fetched until something else has made room.)
    std::sort(up.begin(), up.end(), [](const Job& a, const Job& b) { return a.m < b.m; });
    std::sort(down.begin(), down.end(), [](const Job& a, const Job& b) { return a.m > b.m; });
    if (ft.shortage >= 2) std::erase_if(up, [](const Job& j) { return !texture_kept_whole(j.file); });
    std::vector<Job> fetch;
    for (auto& j : up) {
        if (fetch.size() >= 4) break;
        if (!texture_in_work(j.file, true)) fetch.push_back(std::move(j));
    }
    if (down.size() > 24) down.resize(24);
    if (fetch.empty() && down.empty()) return;

    if (!try_reset_upload_allocator() || !d.upload_command_list || !d.upload_allocator) return;
    if (FAILED(d.upload_command_list->Reset(d.upload_allocator.Get(), nullptr))) return;
    auto* cl = d.upload_command_list.Get();
    std::vector<FarTextures::Move> made;
    if (!ft.scratch_heap) {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = 1;
        (void)d.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(ft.scratch_heap.GetAddressOf()));
    }
    std::size_t got = 0, let = 0;
    for (auto& j : fetch) {
        if (!ft.scratch_heap) break;
        try {
            set_thread_keep_largest_level(true);
            const auto at = ft.scratch_heap->GetCPUDescriptorHandleForHeapStart();
            const auto tex = load_texture_file(d.device.Get(), cl, at, D3D12_GPU_DESCRIPTOR_HANDLE{}, j.file);
            set_thread_keep_largest_level(false);
            views::made(at.ptr, nullptr);
            if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
            if (!tex.valid) {
                ft.low.erase(j.r.Get()); // (not over and over)
                continue;
            }
            made.push_back({0, j.r, tex.resource, true});
            ++got;
        } catch (...) {
            set_thread_keep_largest_level(false);
        }
    }
    for (auto& j : down) {
        try {
            auto desc = j.r->GetDesc();
            desc.Width /= 2;
            desc.Height /= 2;
            desc.MipLevels = static_cast<UINT16>(desc.MipLevels - 1);
            desc.Alignment = 0;
            auto lesser = make_texture_in_block(d.device.Get(), desc);
            if (!lesser) continue;
            auto b = dx12_transition_barrier(j.r.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_RESOURCE_BARRIER al{};
            al.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
            al.Aliasing.pResourceAfter = lesser.Get();
            cl->ResourceBarrier(1, &al);
            cl->ResourceBarrier(1, &b);
            for (UINT mip = 0; mip < desc.MipLevels; ++mip) {
                D3D12_TEXTURE_COPY_LOCATION to{}, from{};
                to.pResource = lesser.Get();
                to.Type = from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                to.SubresourceIndex = mip;
                from.pResource = j.r.Get();
                from.SubresourceIndex = mip + 1;
                cl->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            }
            D3D12_RESOURCE_BARRIER bs[2] = {
                dx12_transition_barrier(j.r.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
                dx12_transition_barrier(lesser.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
            cl->ResourceBarrier(2, bs);
            made.push_back({0, j.r, lesser, false});
            ++let;
        } catch (...) {
        }
    }
    throw_hr(cl->Close(), "far tex close");
    ID3D12CommandList* lists[] = {cl};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 fv = d.fence_value++;
    throw_hr(d.queue->Signal(d.fence.Get(), fv), "far tex signal");
    d.pending_tex_upload_fence = fv;
    for (auto& m : made) {
        m.fence = fv;
        ft.moving.push_back(std::move(m));
    }
    ft.let += let;
    ft.got += got;
    if (now - ft.said > std::chrono::seconds(5)) {
        ft.said = now;
        const auto tm = texture_memory();
        omsi::log::info("far textures: let go " + std::to_string(ft.let) + ", fetched " + std::to_string(ft.got) + ", without their largest level " +
                        std::to_string(ft.low.size()) + ", shortage " + std::to_string(ft.shortage) + ", used_mb=" +
                        std::to_string(tm.used_mb) + " free_in_blocks_mb=" + std::to_string(tm.free_mb));
    }
}

} // namespace omsi::gfx::dx12
