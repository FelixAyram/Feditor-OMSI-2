#include "gfx/gl/gl_dx12_hooks.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"

#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/dx12/texture/internal.hpp"
#include "omsi/job_system.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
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
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "ole32.lib")

namespace omsi::gfx::dx12 {

void HelloO3dRenderer::clear_meshes() {
    if (impl_) scene_dirty(*impl_, "clear_meshes");
    if (!impl_) return;
    wait_gpu_idle_for_upload("clear_meshes");
    impl_->mesh_chunks.clear();
    impl_->occ_meshes.clear();
    impl_->highlighted_chunks.clear();
    impl_->highlight_hash = 0;
    // Free GPU textures + reclaim SRV slots so stream reload does not keep growing/whitening.
    impl_->texture_resources.clear();
    impl_->texture_cache.clear();
    impl_->texture_slot_cache.clear();
    impl_->srv_next = 1;
    impl_->srv_exhausted_logged = false;
    forget_late_textures(*impl_);
    texture_detail::forget_on_card();
    surface_maps_reset(*impl_);
}

void HelloO3dRenderer::set_chunk_world_matrix(std::size_t chunk_index, const float world_transposed[16]) {
    if (!impl_ || !world_transposed || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& w = impl_->mesh_chunks[chunk_index].local_world_transposed;
    if (std::memcmp(&w, world_transposed, sizeof(XMFLOAT4X4)) == 0) return;
    std::memcpy(&w, world_transposed, sizeof(XMFLOAT4X4));
    scene_dirty_chunk(*impl_, chunk_index, "world_matrix");
}

void HelloO3dRenderer::translate_chunk(std::size_t chunk_index, float dx, float dy, float dz) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    if (dx == 0.f && dy == 0.f && dz == 0.f) return; // (no move: the scene cache stays valid)
    scene_dirty_chunk(*impl_, chunk_index, "translate_chunk");
    auto& chunk = impl_->mesh_chunks[chunk_index];
    const DirectX::XMMATRIX wt = DirectX::XMLoadFloat4x4(&chunk.local_world_transposed);
    const DirectX::XMMATRIX w = DirectX::XMMatrixTranspose(wt);
    const DirectX::XMMATRIX shifted = w * DirectX::XMMatrixTranslation(dx, dy, dz);
    DirectX::XMStoreFloat4x4(&chunk.local_world_transposed, DirectX::XMMatrixTranspose(shifted));
}

void HelloO3dRenderer::set_chunk_split_blend(std::size_t chunk_index, bool on) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    if (impl_->mesh_chunks[chunk_index].split_blend == on) return;
    impl_->mesh_chunks[chunk_index].split_blend = on;
    scene_dirty_chunk(*impl_, chunk_index, "split_blend");
}

void HelloO3dRenderer::set_chunk_double_sided(std::size_t chunk_index, bool on) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& c = impl_->mesh_chunks[chunk_index];
    for (auto* list : {&c.opaque_batches, &c.alpha_batches, &c.alpha_nozwrite_batches})
        for (auto& b : *list) b.double_sided = on;
    scene_dirty_chunk(*impl_, chunk_index, "double_sided");
}

const std::vector<omsi::o3d::Vertex>* HelloO3dRenderer::chunk_skin_base(std::size_t chunk_index) const {
    return impl_ && chunk_index < impl_->mesh_chunks.size() ? impl_->mesh_chunks[chunk_index].skin_base.get() : nullptr;
}

bool HelloO3dRenderer::update_chunk_skin(std::size_t chunk_index, const float* pos_nrm6, std::uint32_t count) {
    if (!impl_ || !pos_nrm6 || chunk_index >= impl_->mesh_chunks.size()) return false;
    auto& d = *impl_;
    auto& c = d.mesh_chunks[chunk_index];
    if (!c.skin_base || c.skin_base->size() != count || count == 0 || !d.device) return false;
    if (!c.skin) c.skin = std::make_shared<GpuMeshChunk::SkinRing>();
    auto& sk = *c.skin;
    const auto& base = *c.skin_base;
    if (sk.mode < 0) {
        // which frame openOMSI's vertices are in against ours (it swaps the file's y and z): the one closer to the
        // vertices as uploaded, taken while the bellows are near their modelled pose
        double e0 = 0.0, e1 = 0.0;
        for (std::uint32_t v = 0; v < count; ++v) {
            const float* q = pos_nrm6 + static_cast<std::size_t>(v) * 6u;
            const auto& b = base[v].position;
            e0 += std::fabs(q[0] - b[0]) + std::fabs(q[1] - b[1]) + std::fabs(q[2] - b[2]);
            e1 += std::fabs(q[0] - b[0]) + std::fabs(q[2] - b[1]) + std::fabs(q[1] - b[2]);
        }
        sk.mode = e1 < e0 ? 1 : 0;
    }
    const std::size_t nf = static_cast<std::size_t>(count) * 6u;
    if (sk.last.size() == nf && std::memcmp(sk.last.data(), pos_nrm6, nf * sizeof(float)) == 0) return true; // same pose
    sk.last.assign(pos_nrm6, pos_nrm6 + nf);
    const UINT bytes = count * static_cast<UINT>(sizeof(omsi::o3d::Vertex));
    const std::uint32_t slot = sk.next++ % 4u; // (4 > frames in flight: never written while the GPU reads it)
    if (!sk.buf[slot]) {
        const CD3DX12_HEAP_PROPERTIES up(D3D12_HEAP_TYPE_UPLOAD);
        const CD3DX12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Buffer(bytes);
        if (FAILED(d.device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                     nullptr, IID_PPV_ARGS(sk.buf[slot].GetAddressOf()))))
            return false;
        void* mp = nullptr;
        if (FAILED(sk.buf[slot]->Map(0, nullptr, &mp))) return false;
        sk.map[slot] = static_cast<std::uint8_t*>(mp);
    }
    auto* dst = reinterpret_cast<omsi::o3d::Vertex*>(sk.map[slot]);
    for (std::uint32_t v = 0; v < count; ++v) {
        const float* q = pos_nrm6 + static_cast<std::size_t>(v) * 6u;
        omsi::o3d::Vertex o = base[v];
        if (sk.mode == 1) {
            o.position[0] = q[0], o.position[1] = q[2], o.position[2] = q[1];
            o.normal[0] = q[3], o.normal[1] = q[5], o.normal[2] = q[4];
        } else {
            o.position[0] = q[0], o.position[1] = q[1], o.position[2] = q[2];
            o.normal[0] = q[3], o.normal[1] = q[4], o.normal[2] = q[5];
        }
        dst[v] = o;
    }
    c.vertex_buffer = sk.buf[slot];
    c.vertex_buffer_view.BufferLocation = sk.buf[slot]->GetGPUVirtualAddress();
    c.vertex_buffer_view.StrideInBytes = sizeof(omsi::o3d::Vertex);
    c.vertex_buffer_view.SizeInBytes = bytes;
    scene_dirty_chunk(d, chunk_index, "skin");
    return true;
}

bool HelloO3dRenderer::make_chunk_person(std::size_t chunk_index, const omsi::o3d::Vertex* own, std::uint32_t count) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return false;
    auto& c = impl_->mesh_chunks[chunk_index];
    c.meta.mesh_file = "__person__";
    c.scenery_mesh = c.plant_mesh = false; // (those aboard are seen)
    c.content_mesh = -1;
    c.pick_positions = {};
    c.pick_indices = {};
    if (own && count > 0) {
        c.skin_base = std::make_shared<std::vector<omsi::o3d::Vertex>>(own, own + count);
        c.skin = std::make_shared<GpuMeshChunk::SkinRing>();
        c.skin->mode = 0; // (the vertices come in the frame they were given in)
        for (int a = 0; a < 3; ++a) { // (an arm or a step reaches out of the pose it was made with)
            c.meta.bbox_min[a] -= 0.4f;
            c.meta.bbox_max[a] += 0.4f;
        }
    }
    scene_dirty_chunk(*impl_, chunk_index, "person");
    return true;
}

void HelloO3dRenderer::set_chunk_vehicle_self(std::size_t chunk_index, bool on) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    if (impl_->mesh_chunks[chunk_index].vehicle_self == on) return;
    impl_->mesh_chunks[chunk_index].vehicle_self = on;
    scene_dirty_chunk(*impl_, chunk_index, "vehicle_self");
}

void HelloO3dRenderer::set_chunk_wind_sway(std::size_t chunk_index, bool on) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    if (impl_->mesh_chunks[chunk_index].wind_sway == on) return;
    impl_->mesh_chunks[chunk_index].wind_sway = on;
    scene_dirty_chunk(*impl_, chunk_index, "wind_sway");
}

void HelloO3dRenderer::set_bus_boxes(const BusBox* boxes, int n) {
    if (!impl_ || gl_) return;
    auto& d = *impl_;
    n = boxes ? (std::clamp)(n, 0, 4) : 0;
    if (n == 0 && d.bus_boxes == 0) return;
    float now[48]{};
    for (int k = 0; k < 3; ++k) d.bus_min[k] = 1e30f, d.bus_max[k] = -1e30f;
    for (int i = 0; i < n; ++i) {
        const BusBox& b = boxes[i];
        const float v[12] = {b.centre[0], b.centre[1], b.centre[2], b.half[2], b.forward[0], b.forward[1], b.half[0], b.half[1],
                             b.rise_along, b.rise_across, b.speed, 1.f};
        std::memcpy(now + i * 12, v, sizeof(v));
        const float reach[3] = {std::fabs(b.forward[1]) * b.half[0] + std::fabs(b.forward[0]) * b.half[1],
                                std::fabs(b.forward[0]) * b.half[0] + std::fabs(b.forward[1]) * b.half[1],
                                b.half[2] + std::fabs(b.rise_along) * b.half[1] + std::fabs(b.rise_across) * b.half[0]};
        for (int k = 0; k < 3; ++k) {
            d.bus_min[k] = (std::min)(d.bus_min[k], b.centre[k] - reach[k]);
            d.bus_max[k] = (std::max)(d.bus_max[k], b.centre[k] + reach[k]);
        }
    }
    static std::uint64_t s_h = 0;
    scene_dirty_if(d, s_h, scene_hash_floats_q(now, 48), "bus_boxes");
    std::memcpy(d.bus_box, now, sizeof(now));
    d.bus_boxes = n;
}

int HelloO3dRenderer::plants_near(const float box_min[3], const float box_max[3], float* out, int cap) const {
    if (!impl_ || !out) return 0;
    int n = 0;
    for (const auto& c : impl_->mesh_chunks) {
        if (n >= cap) break;
        if (!c.plant_mesh || c.wind_sway || !c.meta.visible || !c.aabb_cache_valid) continue;
        bool meets = true;
        for (int k = 0; k < 3; ++k) meets = meets && c.aabb_cache_min[k] <= box_max[k] && c.aabb_cache_max[k] >= box_min[k];
        if (!meets) continue;
        std::memcpy(out + n * 6, c.aabb_cache_min, 12);
        std::memcpy(out + n * 6 + 3, c.aabb_cache_max, 12);
        ++n;
    }
    return n;
}

void HelloO3dRenderer::set_scene_night_wind(float night_blend, float wind_x_ms, float wind_y_ms) {
    if (impl_) { const float a_[3] = {night_blend, wind_x_ms, wind_y_ms}; static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(a_, 3), "night_wind"); }
    if (!impl_) return;
    impl_->night_blend = night_blend;
    impl_->wind_x = wind_x_ms;
    impl_->wind_y = wind_y_ms;
}

void HelloO3dRenderer::set_chunk_editor_helper(std::size_t chunk_index, std::uint8_t kinds) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    if (chunk.editor_helper == kinds) return;
    const bool want = chunk.meta.visible || (chunk.editor_helper && chunk.want_visible);
    chunk.editor_helper = kinds;
    set_chunk_visible(chunk_index, want);
}

std::uint8_t HelloO3dRenderer::chunk_editor_helper(std::size_t chunk_index) const {
    return impl_ && chunk_index < impl_->mesh_chunks.size() ? impl_->mesh_chunks[chunk_index].editor_helper : 0;
}

void HelloO3dRenderer::set_editor_helper_mask(std::uint8_t shown_kinds) {
    if (!impl_ || impl_->editor_helper_mask == shown_kinds) return;
    impl_->editor_helper_mask = shown_kinds;
    for (std::size_t i = 0; i < impl_->mesh_chunks.size(); ++i)
        if (impl_->mesh_chunks[i].editor_helper) set_chunk_visible(i, impl_->mesh_chunks[i].want_visible);
    scene_dirty(*impl_, "editor_helpers");
}

void HelloO3dRenderer::set_chunk_visible(std::size_t chunk_index, bool visible) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    chunk.want_visible = visible;
    if (chunk.editor_helper & ~impl_->editor_helper_mask) visible = false;
    if (chunk.meta.visible == visible) return;
    // Netted per frame (populate): editor passes hide and show the same chunk within one frame.
    auto& stamp = impl_->vis_stamp;
    if (stamp.size() <= chunk_index) stamp.resize(impl_->mesh_chunks.size(), 0u);
    if (stamp[chunk_index] != impl_->vis_round) {
        stamp[chunk_index] = impl_->vis_round;
        impl_->vis_before.emplace_back(chunk_index, !visible);
    }
    chunk.meta.visible = visible;
}

void HelloO3dRenderer::set_chunk_terrain(std::size_t chunk_index, bool on) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    bool changed = chunk.is_terrain != on;
    chunk.is_terrain = on; // survives mesh replacements (see replace_textured_mesh)
    if (on) {
        if (chunk.meta.mesh_file != "__oo_terrain__") changed = true;
        chunk.meta.mesh_file = "__oo_terrain__"; chunk.content_mesh = -1;
    } else if (chunk.meta.mesh_file == "__oo_terrain__") {
        chunk.meta.mesh_file.clear();
    }
    if (changed) scene_dirty_chunk(*impl_, chunk_index, "set_chunk_terrain");
}

void HelloO3dRenderer::set_chunk_lod_capable(std::size_t chunk_index, bool capable) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    if (chunk.lod_capable == capable && (capable ? chunk.lod_listed : chunk.lod_level == 0)) return; // (unchanged)
    scene_dirty_chunk(*impl_, chunk_index, "set_chunk_lod_capable");
    chunk.lod_capable = capable;
    if (!capable) {
        // Drop the cluster LODs requested so far: the chunk is drawn at full detail from now on.
        for (auto& lod : chunk.lod_ib) {
            if (lod.buffer) impl_->lod_graveyard.emplace_back(impl_->lod_frame_counter + 8u, std::move(lod.buffer));
            lod = GpuMeshChunk::LodIndexBuffer{};
        }
        chunk.lod_level = 0;
        chunk.lod_job_submitted = false;
        return;
    }
    if (!chunk.lod_listed) {
        chunk.lod_listed = true;
        impl_->lod_chunks.push_back(chunk_index);
    }
}

void HelloO3dRenderer::set_chunk_size_cull_scale(std::size_t chunk_index, float scale) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    const float next = scale > 0.f ? scale : 1.f;
    if (impl_->mesh_chunks[chunk_index].size_cull_scale == next) return;
    impl_->mesh_chunks[chunk_index].size_cull_scale = next;
    impl_->cull_touched.push_back(chunk_index);
}

void HelloO3dRenderer::set_chunk_no_size_cull(std::size_t chunk_index, bool exempt) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    if (impl_->mesh_chunks[chunk_index].no_size_cull == exempt) return;
    scene_dirty_chunk(*impl_, chunk_index, "set_chunk_no_size_cull");
    impl_->mesh_chunks[chunk_index].no_size_cull = exempt;
}

void HelloO3dRenderer::release_chunk_gpu(std::size_t chunk_index) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    scene_dirty_chunk(*impl_, chunk_index, "release_chunk_gpu");
    auto& chunk = impl_->mesh_chunks[chunk_index];
    // (a clone's own text slots go back to the pool for the next AI bus)
    for (auto* list : {&chunk.opaque_batches, &chunk.alpha_batches, &chunk.alpha_nozwrite_batches, &chunk.shadow_batches})
        for (auto& b : *list)
            if (b.is_text_texture && b.text_slot_pooled && b.srv_slot != ~0u) {
                impl_->text_slot_free.push_back(b.srv_slot);
                b.text_slot_pooled = false;
            } else if (b.trans_slot_pooled && b.srv_slot != ~0u) {
                impl_->trans_slot_free.push_back(b.srv_slot);
                b.trans_slot_pooled = false;
            }
    chunk.meta.visible = false;
    // (freed later, off the render thread: destroying a buffer goes down to the kernel / driver and was a large
    //  part of the slow frames when tiles unload)
    if (chunk.vertex_buffer) impl_->lod_graveyard.emplace_back(impl_->lod_frame_counter + 8u, std::move(chunk.vertex_buffer));
    if (chunk.index_buffer) impl_->lod_graveyard.emplace_back(impl_->lod_frame_counter + 8u, std::move(chunk.index_buffer));
    chunk.vertex_buffer.Reset();
    chunk.index_buffer.Reset();
    chunk.vb_alloc.reset(); // (its arena range is reused once the frames in flight are done)
    if (chunk.skin) // (the poses still on their way to the card go with it, later too)
        for (auto& b : chunk.skin->buf)
            if (b) impl_->lod_graveyard.emplace_back(impl_->lod_frame_counter + 8u, b);
    chunk.skin.reset();
    chunk.skin_base.reset();
    chunk.gl_mesh.reset();
    chunk.vertex_buffer_view = {};
    chunk.index_buffer_view = {};
    chunk.shadow_batches.clear();
    chunk.opaque_batches.clear();
    chunk.alpha_batches.clear();
    chunk.alpha_nozwrite_batches.clear();
    chunk.phase_applied = 0;
    clear_chunk_detail(chunk_index);
    // Textures stay in texture_cache (shared); VB/IB was the bulk of RAM growth.
}

void HelloO3dRenderer::set_chunk_presurface(std::size_t chunk_index, bool enabled) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    {
        chunk.phase_applied = 0; // (its batches may change below; checked again on the next set_chunk_render_phase)
        bool same = chunk.is_presurface == enabled;
        for (const auto* list : {&chunk.opaque_batches, &chunk.alpha_batches, &chunk.alpha_nozwrite_batches})
            for (const auto& b : *list)
                same = same && b.is_presurface == enabled && (!enabled || (!b.no_zcheck && !b.no_zwrite));
        if (same) return; // (unchanged: the scene cache stays valid)
    }
    scene_dirty_chunk(*impl_, chunk_index, "set_chunk_presurface");
    chunk.is_presurface = enabled;
    auto mark = [enabled](MaterialDrawBatch& b) {
        b.is_presurface = enabled;
        // Unit126 TMap.Render pass 0: normal Z. Do not set no_zcheck — that drew the
        // hole.tga quad on top of the stairs (pink 4x4 DXT3) and skipped the depth punch.
        if (enabled) {
            b.no_zcheck = false;
            b.no_zwrite = false;
        }
    };
    for (auto& b : chunk.opaque_batches) mark(b);
    for (auto& b : chunk.alpha_batches) mark(b);
    for (auto& b : chunk.alpha_nozwrite_batches) mark(b);
}

void HelloO3dRenderer::set_chunk_render_phase(std::size_t chunk_index, WorldRenderPhase phase, bool surface_bias,
                                              bool decal) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    const std::uint32_t want = 1u + static_cast<std::uint32_t>(phase) * 4u + (surface_bias ? 1u : 0u) + (decal ? 2u : 0u);
    if (chunk.phase_applied == want) return;
    {
        // Nothing to change: no scene_dirty. The editor sets the path rails' phase every frame; dirtying the scene each
        // time turned the scene cache off for good while paths were shown (~300 fps of a still view -> ~70).
        const bool pre = phase == WorldRenderPhase::PreSurface;
        const bool on_surface = decal || phase == WorldRenderPhase::OnSurface;
        bool same = chunk.render_phase == phase && chunk.surface_bias == surface_bias && chunk.decal == decal &&
                    chunk.is_presurface == pre;
        auto same_b = [&](const MaterialDrawBatch& b) {
            return b.is_presurface == pre && b.is_on_surface == on_surface && (!pre || (!b.no_zcheck && !b.no_zwrite));
        };
        for (const auto* list : {&chunk.opaque_batches, &chunk.alpha_batches, &chunk.alpha_nozwrite_batches})
            for (const auto& b : *list) same = same && same_b(b);
        if (same) {
            chunk.phase_applied = want;
            return;
        }
    }
    scene_dirty_chunk(*impl_, chunk_index, "set_chunk_render_phase");
    chunk.render_phase = phase;
    chunk.surface_bias = surface_bias;
    chunk.decal = decal;
    chunk.is_presurface = (phase == WorldRenderPhase::PreSurface);
    auto mark = [&](MaterialDrawBatch& b) {
        b.is_presurface = chunk.is_presurface;
        b.is_on_surface = decal || phase == WorldRenderPhase::OnSurface;
        if (chunk.is_presurface) {
            b.no_zcheck = false;
            b.no_zwrite = false;
        }
    };
    for (auto& b : chunk.opaque_batches) mark(b);
    for (auto& b : chunk.alpha_batches) mark(b);
    for (auto& b : chunk.alpha_nozwrite_batches) mark(b);
    chunk.phase_applied = want;
}

void HelloO3dRenderer::set_shadow_updates_paused(bool paused) {
    if (!impl_) return;
    if (impl_->shadow_paused && !paused) impl_->shadow_dir_dirty = true; // redraw all cascades once
    impl_->shadow_paused = paused;
}

void HelloO3dRenderer::set_draw_shadow_decals(bool enabled) {
    if (!impl_ || impl_->draw_shadow_decals == enabled) return;
    scene_dirty(*impl_, "set_draw_shadow_decals");
    impl_->draw_shadow_decals = enabled;
}

void HelloO3dRenderer::set_chunk_highlight(std::size_t chunk_index, float amount, float r, float g,
                                                 float b) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    const float prev = chunk.highlight;
    const float next = (std::max)(0.f, (std::min)(amount, 1.f));
    if (prev == next && (next <= 0.001f || (chunk.highlight_r == r && chunk.highlight_g == g && chunk.highlight_b == b)))
        return;
    // the scene cache compares the final highlight set per frame (highlight_hash)
    if (prev > 0.001f) impl_->highlight_hash -= highlight_term(chunk_index, chunk);
    chunk.highlight = next;
    chunk.highlight_r = r;
    chunk.highlight_g = g;
    chunk.highlight_b = b;
    if (next > 0.001f) impl_->highlight_hash += highlight_term(chunk_index, chunk);
    if (chunk.path_rail) return; // (rails keep their colour from frame to frame: clear_chunk_highlights leaves them)
    auto& stack = impl_->highlighted_chunks;
    if (chunk.highlight > 0.001f) {
        if (prev <= 0.001f) stack.push_back(chunk_index);
    } else if (prev > 0.001f) {
        stack.erase(std::remove(stack.begin(), stack.end(), chunk_index), stack.end());
    }
}

void HelloO3dRenderer::set_chunk_opacity(std::size_t chunk_index, float opacity) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    const float clamped = (std::max)(0.f, (std::min)(opacity, 1.f));
    if (chunk.opacity == clamped) return;
    chunk.opacity = clamped;
    scene_dirty_chunk(*impl_, chunk_index, "opacity");
}

void HelloO3dRenderer::clear_chunk_highlights() {
    if (!impl_) return;
    auto& stack = impl_->highlighted_chunks;
    for (const std::size_t ci : stack) {
        if (ci >= impl_->mesh_chunks.size()) continue;
        auto& chunk = impl_->mesh_chunks[ci];
        if (chunk.path_rail) continue;
        if (chunk.highlight > 0.001f) impl_->highlight_hash -= highlight_term(ci, chunk);
        chunk.highlight = 0.f;
        chunk.highlight_r = 1.f;
        chunk.highlight_g = 0.95f;
        chunk.highlight_b = 0.55f;
    }
    stack.clear();
    // Opacity is now owned by the editor's scene-place/spline pass. Resetting every GPU
    // chunk here turned into an O(total_chunks) scan every frame on large maps.
}

void HelloO3dRenderer::set_chunk_invert_color(std::size_t chunk_index, bool invert) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    if (impl_->mesh_chunks[chunk_index].invert_color == invert) return;
    impl_->mesh_chunks[chunk_index].invert_color = invert;
    scene_dirty_chunk(*impl_, chunk_index, "invert");
}

void HelloO3dRenderer::set_chunk_wireframe(std::size_t chunk_index, bool wireframe) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    if (chunk.wireframe == wireframe) return;
    chunk.wireframe = wireframe;
    scene_dirty_chunk(*impl_, chunk_index, "wireframe");
}

void HelloO3dRenderer::set_chunk_path_rail(std::size_t chunk_index, bool rail) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    if (impl_->mesh_chunks[chunk_index].path_rail == rail) return; // (unchanged: the scene cache stays valid)
    scene_dirty(*impl_, "set_chunk_path_rail");
    impl_->mesh_chunks[chunk_index].path_rail = rail;
}

void HelloO3dRenderer::set_chunk_merge_vertices(std::size_t chunk_index, const omsi::o3d::Vertex* vertices,
                                                std::uint32_t count) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& e = impl_->rail_cpu_verts[chunk_index];
    if (!vertices || count == 0) {
        impl_->rail_cpu_verts.erase(chunk_index);
        return;
    }
    e.verts.assign(vertices, vertices + count);
    e.gen = ++impl_->rail_cpu_gen;
}

void HelloO3dRenderer::set_chunk_fixed_lit(std::size_t chunk_index, bool fixed_lit) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& chunk = impl_->mesh_chunks[chunk_index];
    if (chunk.fixed_lit != fixed_lit) scene_dirty_chunk(*impl_, chunk_index, "set_chunk_fixed_lit");
    chunk.fixed_lit = fixed_lit;
    if (!fixed_lit) return;
    auto mark = [&](const std::vector<MaterialDrawBatch>& batches) {
        for (const auto& b : batches) {
            if (b.srv_slot != ~0u) impl_->texture_slot_ignore_season.insert(b.srv_slot);
        }
    };
    mark(chunk.opaque_batches);
    mark(chunk.alpha_batches);
    mark(chunk.alpha_nozwrite_batches);
    mark(chunk.shadow_batches);
}

void HelloO3dRenderer::mark_texture_slot_ignore_season(std::uint32_t slot) {
    if (!impl_) return;
    impl_->texture_slot_ignore_season.insert(slot);
}

bool HelloO3dRenderer::chunk_has_uv_vars(std::size_t chunk_index) const {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return false;
    return impl_->mesh_chunks[chunk_index].has_uv_vars;
}

void HelloO3dRenderer::apply_chunk_uv_vars(std::size_t chunk_index,
                                           const std::function<float(const std::string&)>& get) {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size() || !get) return;
    bool changed = false;
    auto set_if = [&](float& dst, float v) {
        if (dst != v) {
            dst = v;
            changed = true;
        }
    };
    auto apply = [&](std::vector<MaterialDrawBatch>& batches) {
        for (auto& b : batches) {
            if (!b.texcoord_trans_x_var.empty()) set_if(b.uv_off_x, get(b.texcoord_trans_x_var));
            if (!b.texcoord_trans_y_var.empty()) set_if(b.uv_off_y, get(b.texcoord_trans_y_var));
            if (!b.alpha_scale_var.empty()) set_if(b.alpha_scale, std::clamp(get(b.alpha_scale_var), 0.f, 1.f));
            if (!b.lightmap_var.empty()) set_if(b.lightmap_scale, std::clamp(get(b.lightmap_var), 0.f, 1.f));
        }
    };
    auto& chunk = impl_->mesh_chunks[chunk_index];
    apply(chunk.opaque_batches);
    apply(chunk.alpha_batches);
    apply(chunk.alpha_nozwrite_batches);
    apply(chunk.shadow_batches);
    if (changed) scene_dirty_chunk(*impl_, chunk_index, "uv_vars");
}

bool HelloO3dRenderer::replace_chunk_albedo_rgba(std::size_t chunk_index, const std::uint8_t* rgba,
                                                 std::uint32_t width, std::uint32_t height,
                                                 int text_texture_index) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (impl_ && chunk_index < impl_->mesh_chunks.size()) scene_dirty_chunk(*impl_, chunk_index, "replace_chunk_albedo_rgba");
    if (!impl_ || !rgba || width == 0 || height == 0) return false;
    if (chunk_index >= impl_->mesh_chunks.size()) return false;
    auto& d = *impl_;
    if (!d.device || !d.upload_command_list || !d.upload_allocator || !d.queue) return false;

    auto& chunk = d.mesh_chunks[chunk_index];
    std::vector<MaterialDrawBatch*> targets;
    auto collect = [&](std::vector<MaterialDrawBatch>& batches) {
        for (auto& b : batches) {
            if (!b.is_text_texture) continue;
            if (text_texture_index >= 0 && b.text_texture_index != text_texture_index) continue;
            targets.push_back(&b);
        }
    };
    collect(chunk.opaque_batches);
    collect(chunk.alpha_batches);
    collect(chunk.alpha_nozwrite_batches);
    collect(chunk.shadow_batches);
    if (targets.empty()) return false;

    // Same async path as append_textured_mesh: never wait_gpu_idle (that hitch'd stream + sco_visibility).
    wait_pending_texture_uploads();
    if (!reset_upload_command_list("texttex cmd reset")) return false;

    const D3D12_CPU_DESCRIPTOR_HANDLE white_srv_cpu =
        offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount);

    bool any = false;
    for (auto* batch : targets) {
        std::uint32_t slot = batch->srv_slot;
        if (!batch->text_slot_own) {
            // a clone's display: a slot pair of its own (pooled), never the prototype's shared one
            if (!d.text_slot_free.empty()) {
                slot = d.text_slot_free.back();
                d.text_slot_free.pop_back();
            } else {
                if (d.srv_next + 2u > kSrvDescriptorCount) continue;
                slot = d.srv_next;
                d.srv_next += 2;
                omsi_gl_copy_descriptors(d.device, 
                    1,
                    offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                                      kCbvDescriptorCount + slot + 1),
                    white_srv_cpu, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            }
            batch->srv_slot = slot;
            batch->text_slot_own = true;
            batch->text_slot_pooled = true;
        }
        if (slot == ~0u) {
            if (d.srv_next + 2u > kSrvDescriptorCount) continue;
            slot = d.srv_next;
            d.srv_next += 2;
            omsi_gl_copy_descriptors(d.device, 
                1,
                offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                                  kCbvDescriptorCount + slot + 1),
                white_srv_cpu, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            batch->srv_slot = slot;
        }
        const D3D12_CPU_DESCRIPTOR_HANDLE dst_cpu = offset_cpu_handle(
            d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
        const D3D12_GPU_DESCRIPTOR_HANDLE dst_gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot);
        try {
            const auto tex = texture_detail::upload_rgba_texture(d.device.Get(), d.upload_command_list.Get(), dst_cpu,
                                                                 dst_gpu, rgba, width, height, width * 4u, 1u);
            if (!tex.valid) continue;
            d.texture_by_slot[slot] = tex.resource; // drops previous default-heap tex for this slot
            if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
            d.texture_slot_files.erase(slot);
            batch->srv_gpu = dst_gpu;
            batch->has_texture = true;
            any = true;
        } catch (...) {
            continue;
        }
    }

    if (!any) {
        try {
            d.upload_command_list->Close();
        } catch (...) {
        }
        return false;
    }
    const HRESULT close_hr = d.upload_command_list->Close();
    if (FAILED(close_hr)) {
        recover_upload_command_list("texttex cmd close");
        return false;
    }
    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 upload_fence = d.fence_value++;
    throw_hr(d.queue->Signal(d.fence.Get(), upload_fence), "texttex Signal");
    d.pending_tex_upload_fence = upload_fence; // cleared (+ scratch) on next wait_pending / frame
    return true;
}

namespace {
struct ScriptPicture {
    std::vector<std::uint8_t> rgba;
    std::uint32_t width = 0, height = 0;
    texture_detail::RgbaMipChain chain;
};
} // namespace

std::shared_ptr<const void> HelloO3dRenderer::make_script_picture(std::vector<std::uint8_t> rgba, std::uint32_t width,
                                                                  std::uint32_t height) {
    auto p = std::make_shared<ScriptPicture>();
    if (width == 0 || height == 0 || rgba.size() < std::size_t{4} * width * height) return nullptr;
    p->chain = texture_detail::build_rgba_mip_chain(rgba.data(), width, height, width * 4u, 0u);
    p->rgba = std::move(rgba);
    p->width = width;
    p->height = height;
    return p;
}

bool HelloO3dRenderer::set_chunk_script_picture(std::size_t chunk_index, int n, const std::shared_ptr<const void>& picture) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || !picture || chunk_index >= impl_->mesh_chunks.size()) return true;
    auto& d = *impl_;
    if (!d.device || !d.upload_command_list || !d.upload_allocator || !d.queue || !d.srv_heap) return false;
    const auto& pic = *static_cast<const ScriptPicture*>(picture.get());
    auto& chunk = d.mesh_chunks[chunk_index];
    std::vector<MaterialDrawBatch*> targets;
    bool text = false;
    for (auto* list : {&chunk.opaque_batches, &chunk.alpha_batches, &chunk.alpha_nozwrite_batches, &chunk.shadow_batches})
        for (auto& b : *list) {
            text = text || (b.is_text_texture && b.text_texture_index == kScriptTextureBase + n);
            if (b.script_trans == n && b.srv_slot != ~0u) targets.push_back(&b);
        }
    if (text && !replace_chunk_albedo_rgba(chunk_index, pic.rgba.data(), pic.width, pic.height, kScriptTextureBase + n)) return false;
    if (targets.empty()) return true;
    wait_pending_texture_uploads();
    if (!reset_upload_command_list("script picture cmd reset")) return false;
    const auto cpu_of = [&](std::uint32_t slot) {
        return offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
    };
    bool any = false;
    for (auto* b : targets) {
        if (!b->trans_slot_pooled) {
            std::uint32_t slot = ~0u;
            if (!d.trans_slot_free.empty()) {
                slot = d.trans_slot_free.back();
                d.trans_slot_free.pop_back();
            } else if (d.srv_next + 4u <= kSrvDescriptorCount) {
                slot = d.srv_next;
                d.srv_next += 4;
            } else {
                continue;
            }
            for (std::uint32_t k = 0; k < 3u; ++k) {
                omsi_gl_copy_descriptors(d.device, 1, cpu_of(slot + k), cpu_of(b->srv_slot + k),
                                         D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                late_copy(d, b->srv_slot + k, slot + k);
            }
            b->srv_slot = slot;
            b->trans_slot_pooled = true;
        }
        const std::uint32_t at = b->srv_slot + 3u;
        try {
            const auto tex = texture_detail::upload_rgba_mip_chain(d.device.Get(), d.upload_command_list.Get(), cpu_of(at),
                                                                   offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, at), pic.chain);
            if (!tex.valid) continue;
            auto& held = d.texture_by_slot[at];
            // (the frames in flight still read the last picture)
            if (held) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(held));
            held = tex.resource;
            if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
            b->srv_gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, b->srv_slot);
            b->has_transmap = true;
            any = true;
        } catch (...) {
        }
    }
    const HRESULT close_hr = d.upload_command_list->Close();
    if (FAILED(close_hr)) {
        recover_upload_command_list("script picture cmd close");
        return false;
    }
    if (!any) return false;
    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 fence = d.fence_value++;
    throw_hr(d.queue->Signal(d.fence.Get(), fence), "script picture Signal");
    d.pending_tex_upload_fence = fence;
    scene_dirty_chunk(d, chunk_index, "script_picture");
    return true;
}

std::string HelloO3dRenderer::chunk_freetex_original(std::size_t chunk_index,
                                                     std::string_view texture_key) const {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return {};
    const auto& chunk = impl_->mesh_chunks[chunk_index];
    auto scan = [&](const std::vector<MaterialDrawBatch>& batches) -> std::string {
        for (const auto& b : batches) {
            if (!b.is_freetex) continue;
            if (!texture_key.empty() && b.freetex_key != texture_key) continue;
            if (!b.original_albedo.empty()) return b.original_albedo;
        }
        return {};
    };
    if (auto s = scan(chunk.opaque_batches); !s.empty()) return s;
    if (auto s = scan(chunk.alpha_batches); !s.empty()) return s;
    if (auto s = scan(chunk.alpha_nozwrite_batches); !s.empty()) return s;
    return scan(chunk.shadow_batches);
}

namespace {
// a [matl_change] texture decoded and its mips built on a worker (a 2-4k TGA took a second of the main thread)
struct VariantJob {
    std::atomic<bool> done{false};
    texture_detail::RgbaMipChain chain;
    // a real DDS (by its bytes): read on the worker into the raw-file cache, the main thread only uploads it
    std::filesystem::path dds_path;
};
} // namespace

bool HelloO3dRenderer::chunk_freetex_variant_ready(std::size_t chunk_index, std::string_view texture_key,
                                                   const std::filesystem::path& path, int target) const {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size() || path.empty()) return true;
    const auto& d = *impl_;
    const auto& chunk = d.mesh_chunks[chunk_index];
    const std::string pkey = (target != 0 ? "t" + std::to_string(target) + "|" : std::string{}) + omsi::path_utf8(path);
    bool ready = true;
    auto each = [&](const std::vector<MaterialDrawBatch>& batches) {
        for (const auto& b : batches)
            if (b.is_freetex && b.freetex_key == texture_key && b.srv_slot != ~0u &&
                !d.freetex_variants.count(std::to_string(b.srv_slot) + "|" + pkey))
                ready = false;
    };
    each(chunk.opaque_batches);
    each(chunk.alpha_batches);
    each(chunk.alpha_nozwrite_batches);
    each(chunk.shadow_batches);
    return ready;
}

bool HelloO3dRenderer::set_chunk_freetex_variant(std::size_t chunk_index, std::string_view texture_key,
                                                 const std::filesystem::path& path, int target) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return false;
    auto& d = *impl_;
    if (!d.device || !d.srv_heap) return false;
    auto& chunk = d.mesh_chunks[chunk_index];
    const std::string pkey = path.empty() ? std::string{} : omsi::path_utf8(path);      // the texture file
    const std::string vkey = (target != 0 ? "t" + std::to_string(target) + "|" : std::string{}) + pkey; // the table
    bool changed = false, recording = false, failed = false;
    auto cpu = [&](std::uint32_t slot) {
        return offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                                 kCbvDescriptorCount + slot);
    };
    auto table_for = [&](const MaterialDrawBatch& b) -> std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> {
        const std::string vk = std::to_string(b.srv_slot) + "|" + vkey;
        if (const auto it = d.freetex_variants.find(vk); it != d.freetex_variants.end()) return it->second;
        if (failed) return std::nullopt;
        const bool own_night = b.variant_night ? b.base_has_nightmap : b.has_nightmap;
        const std::uint32_t n_own = b.has_transmap ? 4u : (own_night ? 3u : 2u); // (the transmap at +3 stays the slot's own)
        const std::uint32_t n = target != 0 ? (std::max)(n_own, 3u) : n_own;
        // the texture itself, once: a .dds goes up as it is (no per-texel work); anything else is decoded and
        // its mips built on a worker first - until then the slot keeps its own texture (null: try again)
        auto ts = d.variant_tex_slot.find(pkey);
        if (ts == d.variant_tex_slot.end()) {
            // Every file is read (and, if not a DDS, decoded with its mips) on a worker - a CTC paint named
            // ".dds" went up through load_texture_file on the main thread, and one that was a BMP by its
            // bytes was WIC-decoded there: freezes of up to 2.7 s with 120 AI cars.
            std::shared_ptr<VariantJob> job;
            {
                auto& jp = d.variant_jobs[pkey];
                if (!jp) {
                    auto nj = std::make_shared<VariantJob>();
                    jp = nj;
                    const std::filesystem::path p0 = path;
                    omsi::JobSystem::global().submit(
                        [nj, p0]() {
                            const TextureOf of(p0);
                            try {
                                // as load_texture_file: <stem>.dds first, then the file; the format by its bytes
                                std::filesystem::path p = p0;
                                if (!texture_detail::iequals_ext(p0, L".dds")) {
                                    const auto dds = p0.parent_path() / (p0.stem().wstring() + L".dds");
                                    if (texture_detail::path_exists(dds)) p = dds;
                                }
                                if (texture_detail::sniff_texture_format(p) == texture_detail::TexFormat::dds) {
                                    std::vector<std::uint8_t> bytes;
                                    if (texture_detail::read_file_bytes(p, bytes)) {
                                        std::vector<std::uint8_t> rgba;
                                        std::uint32_t uw = 0, uh = 0;
                                        if (texture_detail::dds_uncompressed_to_rgba(bytes.data(), bytes.size(), rgba, uw, uh)) {
                                            // (uncompressed: converted here, with its mips, not on the main thread)
                                            nj->chain = texture_detail::build_rgba_mip_chain(rgba.data(), uw, uh, uw * 4u, 0u);
                                        } else {
                                            // (a DXT one without mips, or to be made smaller: load_texture_dds unpacks
                                            //  it and filters its mips. The 4096 x 4096 paints of some cars took the
                                            //  main thread 0.6 s each that way: done here, only an upload is left)
                                            static const bool s_old_way = std::getenv("FEDITOR_AI_SYNC") != nullptr;
                                            texture_detail::DdsInfo info;
                                            if (!s_old_way && texture_detail::dds_parse_header(bytes.data(), bytes.size(), info) &&
                                                (info.format == DXGI_FORMAT_BC1_UNORM || info.format == DXGI_FORMAT_BC2_UNORM ||
                                                 info.format == DXGI_FORMAT_BC3_UNORM) &&
                                                bytes.size() > info.data_offset) {
                                                const auto avail = static_cast<std::uint32_t>(bytes.size() - info.data_offset);
                                                const std::uint32_t top = texture_detail::dds_bc_mip_bytes(info.width, info.height, info.format);
                                                if (top > 0 && top <= avail &&
                                                    (texture_max_edge() > 0 ||
                                                     texture_detail::dds_usable_mip_count(info.width, info.height, info.format, avail, info.mips) <= 1u)) {
                                                    const auto px = texture_detail::decompress_dds_blocks(
                                                        bytes.data() + info.data_offset, info.width, info.height, info.format);
                                                    nj->chain = texture_detail::build_rgba_mip_chain(px.data(), info.width, info.height,
                                                                                                     info.width * 4u, 0u);
                                                }
                                            }
                                            if (nj->chain.levels == 0) {
                                                texture_detail::raw_file_cache_put(p, std::move(bytes));
                                                nj->dds_path = p;
                                            }
                                        }
                                    }
                                } else if (const auto img = load_image_cpu_rgba(p)) {
                                    nj->chain = texture_detail::build_rgba_mip_chain(img->rgba.data(), img->width,
                                                                                     img->height, img->width * 4u, 0u);
                                }
                                texture_detail::compress_mip_chain(nj->chain);
                            } catch (...) {
                            }
                            nj->done.store(true, std::memory_order_release);
                        },
                        omsi::JobSystem::Priority::Low);
                    return std::nullopt;
                }
                job = std::static_pointer_cast<VariantJob>(jp);
                if (!job->done.load(std::memory_order_acquire)) return std::nullopt;
            }
            // at most one new texture up per frame (the rest wait their turn: the slot shows its own until then)
            if (d.variant_upload_frame == d.variant_frame) return std::nullopt;
            if (d.srv_next + 1u > kSrvDescriptorCount) return std::nullopt;
            if (!recording) {
                if (!d.queue || !reset_upload_command_list("variant cmd reset")) {
                    failed = true;
                    return std::nullopt;
                }
                recording = true;
            }
            const std::uint32_t tslot = d.srv_next;
            const D3D12_GPU_DESCRIPTOR_HANDLE tgpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, tslot);
            std::uint32_t got = ~0u;
            try {
                Dx12Texture tex{};
                const TextureOf of(path);
                d.variant_upload_frame = d.variant_frame;
                if (job->chain.levels > 0)
                    tex = texture_detail::upload_rgba_mip_chain(d.device.Get(), d.upload_command_list.Get(),
                                                                cpu(tslot), tgpu, job->chain);
                else if (!job->dds_path.empty()) // (its bytes are in the raw-file cache: an upload, no disk)
                    tex = load_texture_file(d.device.Get(), d.upload_command_list.Get(), cpu(tslot), tgpu,
                                            job->dds_path);
                if (tex.valid) {
                    d.srv_next += 1;
                    d.texture_by_slot[tslot] = tex.resource;
                    // (put up without its largest level on a full card, a paint never got it back: nobody knew its file)
                    d.texture_slot_files[tslot] = path;
                    if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
                    got = tslot;
                }
            } catch (...) {
            }
            d.variant_jobs.erase(pkey);
            ts = d.variant_tex_slot.emplace(pkey, got).first;
        }
        if (ts->second == ~0u) {
            d.freetex_variants[vk] = b.base_srv_gpu; // (no file to read: keep showing its own texture)
            return b.base_srv_gpu;
        }
        if (d.srv_next + n > kSrvDescriptorCount) return std::nullopt;
        const std::uint32_t slot = d.srv_next;
        const D3D12_GPU_DESCRIPTOR_HANDLE gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot);
        d.srv_next += n;
        if (target == 0) {
            omsi_gl_copy_descriptors(d.device, 1, cpu(slot), cpu(ts->second), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            // the rest of the table (env map, night / light map) stays the slot's own
            for (std::uint32_t k = 1; k < n; ++k) {
                omsi_gl_copy_descriptors(d.device, 1, cpu(slot + k), cpu(b.srv_slot + k), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                late_copy(d, b.srv_slot + k, slot + k);
            }
        } else {
            // the slot's own table with the item's night / light map in the night slot (+2 = t4)
            for (std::uint32_t k = 0; k < n; ++k)
                if (k != 2u && k < n_own) {
                    omsi_gl_copy_descriptors(d.device, 1, cpu(slot + k), cpu(b.srv_slot + k), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                    late_copy(d, b.srv_slot + k, slot + k);
                }
            omsi_gl_copy_descriptors(d.device, 1, cpu(slot + 2u), cpu(ts->second), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        d.freetex_variants[vk] = gpu;
        return gpu;
    };
    auto each = [&](std::vector<MaterialDrawBatch>& batches) {
        for (auto& b : batches) {
            if (!b.is_freetex || b.freetex_key != texture_key || b.srv_slot == ~0u) continue;
            if (!b.variant_on) b.base_srv_gpu = b.srv_gpu;
            auto restore_night = [&]() {
                if (!b.variant_night) return;
                b.has_nightmap = b.base_has_nightmap;
                b.lightmap_mode = b.base_lightmap_mode;
                b.lightmap_scale = b.base_lightmap_scale;
                b.night_always = false;
                b.variant_night = false;
            };
            if (pkey.empty()) {
                if (b.variant_on) {
                    b.srv_gpu = b.base_srv_gpu;
                    b.variant_on = false;
                    restore_night();
                    changed = true;
                }
                continue;
            }
            const auto t = table_for(b);
            if (!t) continue;
            if (b.srv_gpu.ptr != t->ptr) changed = true;
            b.srv_gpu = *t;
            b.variant_on = true;
            if (target != 0 && t->ptr != b.base_srv_gpu.ptr) {
                if (!b.variant_night) {
                    b.base_has_nightmap = b.has_nightmap;
                    b.base_lightmap_mode = b.lightmap_mode;
                    b.base_lightmap_scale = b.lightmap_scale;
                    b.variant_night = true;
                }
                b.has_nightmap = true;
                b.night_always = target == 2;
                b.lightmap_mode = target == 3;
                if (target == 3) b.lightmap_scale = 1.f;
            } else if (target == 0) {
                restore_night();
            }
        }
    };
    each(chunk.opaque_batches);
    each(chunk.alpha_batches);
    each(chunk.alpha_nozwrite_batches);
    each(chunk.shadow_batches);
    if (recording) {
        const HRESULT close_hr = d.upload_command_list->Close();
        if (FAILED(close_hr)) {
            recover_upload_command_list("variant cmd close");
            return false;
        }
        ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
        d.queue->ExecuteCommandLists(1, lists);
        const UINT64 upload_fence = d.fence_value++;
        throw_hr(d.queue->Signal(d.fence.Get(), upload_fence), "variant Signal");
        d.pending_tex_upload_fence = upload_fence;
    }
    if (changed) scene_dirty_chunk(d, chunk_index, "freetex_variant");
    return changed;
}

bool HelloO3dRenderer::replace_chunk_albedo_file(std::size_t chunk_index, const std::filesystem::path& path,
                                                 std::string_view texture_key) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || path.empty() || chunk_index >= impl_->mesh_chunks.size()) return false;
    // A named slot ([matl_freetex] / [matl_change] / CTC key) gets a table of its own for THIS chunk: written
    // into the slot in place, the texture changed every clone sharing it - the parked cars cloned from a
    // repainted scenery car took its colour while their [LOD] mesh (another prototype) kept the default, so
    // the car changed colour at the LOD switch. Read and decoded on a worker (set_chunk_freetex_variant);
    // true once this chunk shows it.
    if (!texture_key.empty()) {
        set_chunk_freetex_variant(chunk_index, texture_key, path);
        return chunk_freetex_variant_ready(chunk_index, texture_key, path);
    }
    if (impl_ && chunk_index < impl_->mesh_chunks.size()) scene_dirty_chunk(*impl_, chunk_index, "replace_chunk_albedo_file");
    auto& d = *impl_;
    if (!d.device || !d.upload_command_list || !d.upload_allocator || !d.queue) return false;

    auto& chunk = d.mesh_chunks[chunk_index];
    std::vector<MaterialDrawBatch*> targets;
    auto collect = [&](std::vector<MaterialDrawBatch>& batches) {
        for (auto& b : batches) {
            if (!b.is_freetex) continue;
            if (!texture_key.empty() && b.freetex_key != texture_key) continue;
            targets.push_back(&b);
        }
    };
    collect(chunk.opaque_batches);
    collect(chunk.alpha_batches);
    collect(chunk.alpha_nozwrite_batches);
    collect(chunk.shadow_batches);
    if (targets.empty()) return false;

    if (!reset_upload_command_list("freetex cmd reset")) return false;

    const D3D12_CPU_DESCRIPTOR_HANDLE white_srv_cpu =
        offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount);

    bool any = false;
    for (auto* batch : targets) {
        std::uint32_t slot = batch->srv_slot;
        if (slot == ~0u) {
            if (d.srv_next + 2u > kSrvDescriptorCount) continue;
            slot = d.srv_next;
            d.srv_next += 2;
            omsi_gl_copy_descriptors(d.device, 
                1,
                offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride,
                                  kCbvDescriptorCount + slot + 1),
                white_srv_cpu, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            batch->srv_slot = slot;
        }
        const D3D12_CPU_DESCRIPTOR_HANDLE dst_cpu = offset_cpu_handle(
            d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
        const D3D12_GPU_DESCRIPTOR_HANDLE dst_gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot);
        try {
            const auto tex = load_texture_file(d.device.Get(), d.upload_command_list.Get(), dst_cpu, dst_gpu, path);
            if (!tex.valid) continue;
            d.texture_by_slot[slot] = tex.resource;
            if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
            d.texture_slot_files[slot] = path;
            batch->srv_gpu = dst_gpu;
            batch->has_texture = true;
            any = true;
        } catch (...) {
            continue;
        }
    }

    if (!any) {
        try {
            d.upload_command_list->Close();
        } catch (...) {
        }
        return false;
    }
    const HRESULT close_hr = d.upload_command_list->Close();
    if (FAILED(close_hr)) {
        recover_upload_command_list("freetex cmd close");
        return false;
    }
    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 upload_fence = d.fence_value++;
    throw_hr(d.queue->Signal(d.fence.Get(), upload_fence), "freetex Signal");
    d.pending_tex_upload_fence = upload_fence;
    return true;
}

void HelloO3dRenderer::set_screen_rect_overlay(float fb_x0, float fb_y0, float fb_x1, float fb_y1, float fb_w,
                                              float fb_h, bool enabled) {
    if (impl_) { const float a_[7] = {fb_x0, fb_y0, fb_x1, fb_y1, fb_w, fb_h, enabled ? 1.f : 0.f}; static std::uint64_t s_h_ = 0; scene_dirty_if(*impl_, s_h_, scene_hash_floats_q(a_, 7), "rect_overlay"); }
    if (!impl_) return;
    auto& d = *impl_;
    d.screen_rect_enabled = enabled;
    if (d.screen_rect_chunk < d.mesh_chunks.size() && d.mesh_chunks[d.screen_rect_chunk].meta.visible)
        d.cull_touched.push_back(d.screen_rect_chunk);
    if (!enabled) {
        if (d.screen_rect_chunk != static_cast<std::size_t>(-1) && d.screen_rect_chunk < d.mesh_chunks.size())
            d.mesh_chunks[d.screen_rect_chunk].meta.visible = false;
        return;
    }
    if (fb_w < 1.f || fb_h < 1.f) return;
    const float minx = (std::min)(fb_x0, fb_x1);
    const float maxx = (std::max)(fb_x0, fb_x1);
    const float miny = (std::min)(fb_y0, fb_y1);
    const float maxy = (std::max)(fb_y0, fb_y1);
    if (maxx - minx < 2.f && maxy - miny < 2.f) {
        if (d.screen_rect_chunk != static_cast<std::size_t>(-1) && d.screen_rect_chunk < d.mesh_chunks.size())
            d.mesh_chunks[d.screen_rect_chunk].meta.visible = false;
        return;
    }
    auto to_ndc = [&](float sx, float sy, float& nx, float& ny) {
        nx = (sx / fb_w) * 2.f - 1.f;
        ny = 1.f - (sy / fb_h) * 2.f;
    };
    float x0, y0, x1, y1;
    to_ndc(minx, miny, x0, y0);
    to_ndc(maxx, maxy, x1, y1);
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    const float t = (2.f / fb_h) * 2.5f; // ~2.5 px border in NDC
    const float tw = (2.f / fb_w) * 2.5f;
    std::vector<omsi::o3d::Vertex> verts;
    std::vector<std::uint32_t> inds;
    auto push_quad = [&](float ax, float ay, float bx, float by) {
        const std::uint32_t base = static_cast<std::uint32_t>(verts.size());
        const float pts[4][2] = {{ax, ay}, {bx, ay}, {bx, by}, {ax, by}};
        for (const auto& p : pts) {
            omsi::o3d::Vertex v{};
            v.position[0] = p[0];
            v.position[1] = p[1];
            v.position[2] = 0.f;
            v.normal[0] = 0.f;
            v.normal[1] = 0.f;
            v.normal[2] = 1.f;
            verts.push_back(v);
        }
        inds.insert(inds.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };
    // Border strips (outer frame).
    push_quad(x0, y1 - t, x1, y1);         // top
    push_quad(x0, y0, x1, y0 + t);         // bottom
    push_quad(x0, y0 + t, x0 + tw, y1 - t); // left
    push_quad(x1 - tw, y0 + t, x1, y1 - t); // right

    if (d.screen_rect_chunk == static_cast<std::size_t>(-1) || d.screen_rect_chunk >= d.mesh_chunks.size()) {
        if (!append_textured_mesh(verts.data(), static_cast<std::uint32_t>(verts.size()), inds.data(),
                                  static_cast<std::uint32_t>(inds.size()), {}, 0u))
            return;
        d.screen_rect_chunk = d.mesh_chunks.size() - 1;
    } else {
        replace_textured_mesh(d.screen_rect_chunk, verts.data(), static_cast<std::uint32_t>(verts.size()),
                              inds.data(), static_cast<std::uint32_t>(inds.size()), {}, 0u, false);
    }
    auto& chunk = d.mesh_chunks[d.screen_rect_chunk];
    chunk.screen_space = true;
    chunk.meta.visible = true;
    chunk.highlight = 1.f;
    chunk.highlight_r = 0.05f;
    chunk.highlight_g = 0.95f;
    chunk.highlight_b = 1.f;
    DirectX::XMStoreFloat4x4(&chunk.local_world_transposed, DirectX::XMMatrixIdentity());
}

namespace {

std::string tex_path_key(const std::filesystem::path& p) {
    try {
        const auto u8 = p.u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    } catch (const std::filesystem::filesystem_error& e) {
        omsi::log::error(std::string("tex path u8: ") + e.what());
        return {};
    }
}

bool steal_chunk_srv(const GpuMeshChunk& chunk, MaterialDrawBatch& batch) {
    auto from = [&](const std::vector<MaterialDrawBatch>& v) {
        for (const auto& b : v) {
            if (b.has_texture && b.srv_gpu.ptr != 0) {
                batch.has_texture = true;
                batch.srv_gpu = b.srv_gpu;
                batch.srv_slot = b.srv_slot;
                batch.has_nightmap = b.has_nightmap;
                return true;
            }
        }
        return false;
    };
    return from(chunk.opaque_batches) || from(chunk.alpha_batches) || from(chunk.alpha_nozwrite_batches);
}

} // namespace

void HelloO3dRenderer::flush_deferred_upload_reset() {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || !impl_->pending_upload_reset || !impl_->upload_allocator) return;
    (void)try_reset_upload_allocator();
}

bool HelloO3dRenderer::copy_file_texture_srv(const std::filesystem::path& path, std::uint64_t dst_cpu_ptr) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (impl_) scene_dirty_look(*impl_, "copy_file_texture_srv");
    if (!impl_ || !impl_->device || path.empty() || dst_cpu_ptr == 0) return false;
    auto& d = *impl_;
    const std::string key = tex_path_key(path);
    if (key.empty()) return false;
    std::uint32_t slot = ~0u;
    if (const auto it = d.texture_slot_cache.find(key); it != d.texture_slot_cache.end())
        slot = it->second;
    else {
        try {
            if (const auto it2 = d.texture_slot_cache.find(omsi::path_utf8(path)); it2 != d.texture_slot_cache.end())
                slot = it2->second;
        } catch (const std::filesystem::filesystem_error&) {
        }
    }
    if (slot == ~0u) {
        if (d.srv_next + 2u > kSrvDescriptorCount) return false;
        if (!reset_upload_command_list("copy_file_texture_srv cmd reset")) return false;
        slot = d.srv_next;
        d.srv_next += 2;
        const D3D12_CPU_DESCRIPTOR_HANDLE dst_cpu = offset_cpu_handle(
            d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
        const D3D12_GPU_DESCRIPTOR_HANDLE dst_gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot);
        Dx12Texture tex{};
        try {
            tex = load_texture_file(d.device.Get(), d.upload_command_list.Get(), dst_cpu, dst_gpu, path);
        } catch (const std::exception& ex) {
            recover_upload_command_list("copy_file_texture_srv upload exception");
            d.srv_next -= 2;
            omsi::log::warn(std::string("copy_file_texture_srv upload failed: ") + ex.what() + " path=" + path.string());
            return false;
        } catch (...) {
            recover_upload_command_list("copy_file_texture_srv upload exception");
            d.srv_next -= 2;
            omsi::log::warn("copy_file_texture_srv upload failed: " + path.string());
            return false;
        }
        if (!tex.valid) {
            const HRESULT cl = d.upload_command_list->Close();
            if (FAILED(cl)) {
                omsi::log::error("copy_file_texture_srv close empty hr=" +
                                 std::to_string(static_cast<unsigned>(cl)));
                recover_upload_command_list("copy_file_texture_srv close empty");
            }
            d.srv_next -= 2;
            return false;
        }
        d.texture_by_slot[slot] = tex.resource;
        if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
        d.texture_slot_files[slot] = path;
        const HRESULT cl = d.upload_command_list->Close();
        if (FAILED(cl)) {
            omsi::log::error("copy_file_texture_srv close hr=" + std::to_string(static_cast<unsigned>(cl)));
            d.texture_by_slot.erase(slot);
            d.texture_slot_files.erase(slot);
            if (tex.upload_staging && !d.texture_upload_scratch.empty()) d.texture_upload_scratch.pop_back();
            d.srv_next -= 2;
            recover_upload_command_list("copy_file_texture_srv close");
            return false;
        }
        ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
        d.queue->ExecuteCommandLists(1, lists);
        const UINT64 upload_fence = d.fence_value++;
        const HRESULT sig = d.queue->Signal(d.fence.Get(), upload_fence);
        if (FAILED(sig)) {
            omsi::log::error("copy_file_texture_srv Signal hr=" + std::to_string(static_cast<unsigned>(sig)));
            return false;
        }
        d.pending_tex_upload_fence = upload_fence;
        d.texture_slot_cache[key] = slot;
        d.texture_cache[key + "#env#white"] = dst_gpu;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE dst{};
    dst.ptr = static_cast<SIZE_T>(dst_cpu_ptr);
    const D3D12_CPU_DESCRIPTOR_HANDLE src = offset_cpu_handle(
        d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
    omsi_gl_copy_descriptors(d.device, 1, dst, src, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
}

void HelloO3dRenderer::release_file_texture(const std::filesystem::path& path) {
    if (!impl_ || path.empty()) return;
    auto& d = *impl_;
    const std::string key = tex_path_key(path);
    if (key.empty()) return;
    const auto it = d.texture_slot_cache.find(key);
    if (it == d.texture_slot_cache.end()) return;
    const std::uint32_t slot = it->second;
    d.texture_slot_cache.erase(it);
    d.texture_cache.erase(key + "#env#white");
    d.texture_slot_files.erase(slot);
    if (const auto t = d.texture_by_slot.find(slot); t != d.texture_by_slot.end()) {
        if (t->second) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(t->second));
        d.texture_by_slot.erase(t);
    }
}

void proc_upload_into_chunk(HelloO3dRenderer::Impl& d, GpuMeshChunk& chunk, const omsi::o3d::Vertex* vertices,
                            std::uint32_t vertex_count, const std::uint32_t* indices, std::uint32_t index_count); // mesh.cpp

bool HelloO3dRenderer::replace_textured_mesh(std::size_t chunk_index, const omsi::o3d::Vertex* vertices,
                                            std::uint32_t vertex_count, const std::uint32_t* indices,
                                            std::uint32_t index_count, const std::filesystem::path& texture_path,
                                            std::uint8_t alpha_mode, bool wait_gpu, bool wireframe,
                                            bool force_tex) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (impl_) scene_dirty(*impl_, "replace_textured_mesh");
    if (!impl_ || !vertices || !indices || vertex_count == 0 || index_count == 0) return false;
    if (chunk_index >= impl_->mesh_chunks.size()) return false;
    auto& d = *impl_;
    if (!d.device) return false;

    (void)wait_gpu;
    auto& chunk = d.mesh_chunks[chunk_index];
    const float keep_hl = chunk.highlight;
    const float keep_hr = chunk.highlight_r;
    const float keep_hg = chunk.highlight_g;
    const float keep_hb = chunk.highlight_b;
    const float keep_op = chunk.opacity;
    const XMFLOAT4X4 keep_world = chunk.local_world_transposed;
    const bool keep_visible = chunk.meta.visible;
    const bool keep_is_terrain = chunk.is_terrain;

    float bmin[3] = {vertices[0].position[0], vertices[0].position[1], vertices[0].position[2]};
    float bmax[3] = {bmin[0], bmin[1], bmin[2]};
    for (std::uint32_t i = 1; i < vertex_count; ++i) {
        for (int a = 0; a < 3; ++a) {
            bmin[a] = (std::min)(bmin[a], vertices[i].position[a]);
            bmax[a] = (std::max)(bmax[a], vertices[i].position[a]);
        }
    }
    for (int a = 0; a < 3; ++a) {
        chunk.meta.bbox_min[a] = bmin[a];
        chunk.meta.bbox_max[a] = bmax[a];
    }
    chunk.meta.mesh_file = texture_path.empty() ? "__proc_mesh__" : omsi::path_utf8(texture_path.filename()); chunk.content_mesh = -1;
    // A terrain tile re-uploaded (streaming, brush stroke, AlignTerrain reload) keeps its terrain marking:
    // it must stay in the terrain pass / terrain bias, never fall back into the surface pass.
    if (keep_is_terrain) chunk.meta.mesh_file = "__oo_terrain__"; chunk.content_mesh = -1;
    chunk.meta.visible = keep_visible;
    chunk.highlight = keep_hl;
    chunk.highlight_r = keep_hr;
    chunk.highlight_g = keep_hg;
    chunk.highlight_b = keep_hb;
    chunk.opacity = keep_op;
    chunk.local_world_transposed = keep_world;
    chunk.pick_positions.resize(vertex_count);
    for (std::uint32_t i = 0; i < vertex_count; ++i)
        chunk.pick_positions[i] = {vertices[i].position[0], vertices[i].position[1], vertices[i].position[2]};
    chunk.pick_indices.assign(indices, indices + index_count);

    // Geometry replaced: invalidate terrain LODs (old index buffers outlive the frames still in flight).
    for (auto& lod : chunk.lod_ib) {
        if (lod.buffer) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(lod.buffer));
        lod = GpuMeshChunk::LodIndexBuffer{};
    }
    ++chunk.lod_gen;
    chunk.lod_job_submitted = false;
    chunk.lod_level = 0;
    chunk.lod_capable = terrain_lod::is_lod_candidate(index_count, bmin, bmax);
    if (chunk.lod_capable && !chunk.lod_listed) {
        chunk.lod_listed = true;
        d.lod_chunks.push_back(chunk_index);
    }

    const UINT vertex_buffer_size = static_cast<UINT>(vertex_count * sizeof(omsi::o3d::Vertex));
    const UINT index_buffer_size = static_cast<UINT>(index_count * sizeof(std::uint32_t));
    const CD3DX12_HEAP_PROPERTIES upload_heap(D3D12_HEAP_TYPE_UPLOAD);
    const CD3DX12_RESOURCE_DESC vb_desc = CD3DX12_RESOURCE_DESC::Buffer(vertex_buffer_size);
    const CD3DX12_RESOURCE_DESC ib_desc = CD3DX12_RESOURCE_DESC::Buffer(index_buffer_size);

    d.rail_cpu_verts.erase(chunk_index); // (new geometry: the caller hands its vertices again if it is a rail)
    // (the old buffers may still be read by the frames in flight: kept until those are done, as the LODs)
    if (chunk.vertex_buffer) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(chunk.vertex_buffer));
    if (chunk.index_buffer) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(chunk.index_buffer));
    chunk.vertex_buffer.Reset();
    chunk.index_buffer.Reset();
    chunk.vb_alloc.reset();
    // (path rails, thousands of them when tiles come and go: as the new ones go up. Two buffers of their own made in
    //  the driver took 2 ms a rail, 15 times what the first upload does, and the camera moved in jerks meanwhile)
    const bool rail_in_batch = chunk.path_rail && begin_proc_upload();
    if (rail_in_batch) {
        proc_upload_into_chunk(d, chunk, vertices, vertex_count, indices, index_count);
        if (d.proc_pending >= 192u) flush_proc_uploads();
    } else {
    // (pooled: a terrain tile re-uploaded on every stream step created and destroyed two buffers in the driver)
    chunk.vertex_buffer = pool_acquire_buffer(d.device.Get(), D3D12_HEAP_TYPE_UPLOAD, vertex_buffer_size,
                                              D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr);
    if (!chunk.vertex_buffer) throw_hr(E_OUTOFMEMORY, "replace vb");
    void* mapped = nullptr;
    throw_hr(chunk.vertex_buffer->Map(0, nullptr, &mapped), "replace vb map");
    std::memcpy(mapped, vertices, vertex_buffer_size);
    chunk.vertex_buffer->Unmap(0, nullptr);
    chunk.vertex_buffer_view.BufferLocation = chunk.vertex_buffer->GetGPUVirtualAddress();
    chunk.vertex_buffer_view.StrideInBytes = sizeof(omsi::o3d::Vertex);
    chunk.vertex_buffer_view.SizeInBytes = vertex_buffer_size;

    chunk.index_buffer = pool_acquire_buffer(d.device.Get(), D3D12_HEAP_TYPE_UPLOAD, index_buffer_size,
                                             D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr);
    if (!chunk.index_buffer) throw_hr(E_OUTOFMEMORY, "replace ib");
    throw_hr(chunk.index_buffer->Map(0, nullptr, &mapped), "replace ib map");
    std::memcpy(mapped, indices, index_buffer_size);
    chunk.index_buffer->Unmap(0, nullptr);
    chunk.index_buffer_view.BufferLocation = chunk.index_buffer->GetGPUVirtualAddress();
    chunk.index_buffer_view.SizeInBytes = index_buffer_size;
    chunk.index_buffer_view.Format = DXGI_FORMAT_R32_UINT;
    chunk.gl_mesh = omsi::gfx::gl::mirror::make_mesh(vertices, vertex_buffer_size, indices, index_buffer_size);
    }

    MaterialDrawBatch batch{};
    batch.index_start = 0;
    batch.index_count = index_count;
    if (alpha_mode == 2) {
        // Splines/roads often use matl_alpha=2; without Z write the upper strip ghosts through.
        batch.alpha_mode = MatlAlphaMode::alpha_blend;
        batch.no_zwrite = false;
    } else if (alpha_mode == 1) {
        batch.alpha_mode = MatlAlphaMode::alpha_test;
        batch.no_zwrite = false;
    } else {
        batch.alpha_mode = MatlAlphaMode::opaque;
        batch.no_zwrite = false;
    }
    std::uintmax_t tex_sz = 0;
    std::filesystem::file_time_type tex_mt{};
    bool tex_id_ok = false;
    if (!texture_path.empty()) {
        // (size and date of the file, asked of the disk again at most every 2 s per texture: the path rails of a
        // tile coming in all share a few helper textures and each asked twice)
        struct TexStat {
            std::uintmax_t size = 0;
            std::filesystem::file_time_type mt{};
            bool ok = false;
            ULONGLONG at = 0;
        };
        static std::unordered_map<std::wstring, TexStat> s_stat;
        const ULONGLONG now = GetTickCount64();
        auto& st = s_stat[texture_path.native()];
        if (st.at == 0 || now - st.at > 2000) {
            std::error_code tec;
            st.ok = false;
            st.size = std::filesystem::file_size(texture_path, tec);
            if (!tec) {
                st.mt = std::filesystem::last_write_time(texture_path, tec);
                st.ok = !tec;
            }
            st.at = now;
        }
        tex_sz = st.size;
        tex_mt = st.mt;
        tex_id_ok = st.ok;
    }
    const bool same_tex = !force_tex && tex_id_ok && texture_path == chunk.bound_tex &&
                          tex_sz == chunk.bound_tex_size && tex_mt == chunk.bound_tex_mtime;
    if (same_tex && steal_chunk_srv(chunk, batch)) {
        chunk.bound_tex = texture_path;
        chunk.bound_tex_size = tex_sz;
        chunk.bound_tex_mtime = tex_mt;
    } else if (!texture_path.empty()) {
        const std::string key = tex_path_key(texture_path);
        const std::string env_key = key.empty() ? std::string{} : key + "#env#white";
        bool bound = false;
        if (!force_tex && !env_key.empty()) {
            if (auto it = d.texture_cache.find(env_key); it != d.texture_cache.end()) {
                batch.has_texture = true;
                batch.srv_gpu = it->second;
                bound = true;
            }
        }
        if (!bound && !force_tex) {
            try {
                if (auto it2 = d.texture_cache.find(omsi::path_utf8(texture_path)); it2 != d.texture_cache.end()) {
                    batch.has_texture = true;
                    batch.srv_gpu = it2->second;
                    bound = true;
                }
            } catch (...) { // path::string() throws std::system_error on non-ANSI names, not filesystem_error
            }
        }
        if (!bound && d.srv_next + 2u <= kSrvDescriptorCount) {
            const bool alloc_ok = reset_upload_command_list("replace tex cmd reset");
            if (!alloc_ok) {
                if (!steal_chunk_srv(chunk, batch))
                    omsi::log::warn("replace_textured_mesh: allocator busy, keeping prior SRV");
            } else {
                    const std::uint32_t slot = d.srv_next;
                    d.srv_next += 2;
                    const D3D12_CPU_DESCRIPTOR_HANDLE dst_cpu = offset_cpu_handle(
                        d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
                    const D3D12_GPU_DESCRIPTOR_HANDLE dst_gpu =
                        offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot);
                    const auto tex =
                        load_texture_file(d.device.Get(), d.upload_command_list.Get(), dst_cpu, dst_gpu, texture_path);
                    if (tex.valid) {
                        d.texture_by_slot[slot] = tex.resource;
                        if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
                        d.texture_slot_files[slot] = texture_path;
                        const HRESULT cl = d.upload_command_list->Close();
                        if (FAILED(cl)) {
                            omsi::log::error("replace tex close hr=" + std::to_string(static_cast<unsigned>(cl)));
                            recover_upload_command_list("replace tex close");
                            d.srv_next -= 2;
                            if (!steal_chunk_srv(chunk, batch)) return false;
                        } else {
                            ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
                            d.queue->ExecuteCommandLists(1, lists);
                            const UINT64 upload_fence = d.fence_value++;
                            const HRESULT sig = d.queue->Signal(d.fence.Get(), upload_fence);
                            if (FAILED(sig)) {
                                omsi::log::error("replace tex Signal hr=" +
                                                 std::to_string(static_cast<unsigned>(sig)));
                                if (!steal_chunk_srv(chunk, batch)) return false;
                            } else {
                                d.pending_tex_upload_fence = upload_fence;
                                batch.srv_gpu = dst_gpu;
                                batch.has_texture = true;
                                batch.srv_slot = slot;
                                if (!key.empty()) {
                                    d.texture_slot_cache[key] = slot;
                                    d.texture_cache[env_key] = dst_gpu;
                                }
                                bound = true;
                            }
                        }
                    } else {
                        const HRESULT cl = d.upload_command_list->Close();
                        if (FAILED(cl))
                            omsi::log::error("replace tex close empty hr=" +
                                             std::to_string(static_cast<unsigned>(cl)));
                        if (FAILED(cl)) recover_upload_command_list("replace tex close empty");
                        d.srv_next -= 2;
                        omsi::log::error("replace_textured_mesh: load failed");
                        if (!steal_chunk_srv(chunk, batch)) return false;
                    }
            }
        }
        if (batch.has_texture && tex_id_ok) {
            chunk.bound_tex = texture_path;
            chunk.bound_tex_size = tex_sz;
            chunk.bound_tex_mtime = tex_mt;
        }
    }

    chunk.opaque_batches.clear();
    chunk.alpha_batches.clear();
    chunk.alpha_nozwrite_batches.clear();
    chunk.phase_applied = 0;
    chunk.shadow_batches.clear();
    if (batch.alpha_mode == MatlAlphaMode::alpha_blend || batch.alpha_mode == MatlAlphaMode::alpha_test)
        chunk.alpha_batches.push_back(batch);
    else
        chunk.opaque_batches.push_back(batch);
    chunk.wireframe = wireframe;
    chunk.invert_color = false;
    return true;
}

std::optional<std::size_t> HelloO3dRenderer::clone_chunk(std::size_t src_chunk_index) {
    if (!impl_ || src_chunk_index >= impl_->mesh_chunks.size()) return std::nullopt;
    scene_dirty_chunk(*impl_, impl_->mesh_chunks.size(), "clone_chunk"); // (the one it appends)
    // Released source (stream unload) has no VB/IB/batches: a clone would be pickable but never drawn.
    if (!chunk_has_gpu(src_chunk_index)) return std::nullopt;
    // (the pick arrays stay out of the copy: whole meshes were copied here only to be cleared below)
    struct PickAside {
        GpuMeshChunk& src;
        decltype(GpuMeshChunk::pick_positions) positions;
        decltype(GpuMeshChunk::pick_indices) indices;
        explicit PickAside(GpuMeshChunk& s) : src(s) {
            positions.swap(s.pick_positions);
            indices.swap(s.pick_indices);
        }
        ~PickAside() {
            src.pick_positions.swap(positions);
            src.pick_indices.swap(indices);
        }
    };
    GpuMeshChunk clone = [&] {
        PickAside aside(impl_->mesh_chunks[src_chunk_index]);
        return GpuMeshChunk(aside.src); // ComPtr share VB/IB
    }();
    clone.highlight = 0.f;
    clone.opacity = 1.f;
    clone.meta.visible = true;
    // (the helper mark is the instance's, not the mesh's: a carpark box that was the first of its mesh hid every
    //  ordinary object cloned from it while Show carpark was off)
    clone.editor_helper = 0;
    clone.want_visible = true;
    // Pick mesh is identical in local space; sharing via empty + AABB fallback (pick.cpp)
    // avoids duplicating megabytes of pick_positions per instance (RAM climb on stream).
    clone.pick_positions.clear();
    clone.pick_indices.clear();
    if (clone.pick_src == static_cast<std::size_t>(-1)) clone.pick_src = src_chunk_index;
    // (its displays: drawn into slots of its own on the first replace_chunk_albedo_rgba - every AI bus of a type
    //  showed the last one's destination otherwise)
    for (auto* list : {&clone.opaque_batches, &clone.alpha_batches, &clone.alpha_nozwrite_batches, &clone.shadow_batches})
        for (auto& b : *list)
            if (b.is_text_texture) {
                b.text_slot_own = false;
                b.text_slot_pooled = false;
            } else {
                b.trans_slot_pooled = false; // (the table it was cloned with is the other one's)
            }
    XMStoreFloat4x4(&clone.local_world_transposed, DirectX::XMMatrixIdentity());
    impl_->room_for_a_chunk();
    impl_->mesh_chunks.push_back(std::move(clone));
    return impl_->mesh_chunks.size() - 1;
}

HelloO3dRenderer::ResourceDiag HelloO3dRenderer::resource_diag() const {
    ResourceDiag out{};
    if (!impl_) return out;
    out.chunks = impl_->mesh_chunks.size();
    out.srv_next = impl_->srv_next;
    out.texture_cache = impl_->texture_cache.size();
    out.tex_slots = impl_->texture_by_slot.size();
    out.upload_scratch = impl_->texture_upload_scratch.size();
    for (const auto& c : impl_->mesh_chunks) {
        if (c.vertex_buffer && c.index_buffer) ++out.chunks_with_gpu;
        out.pick_bytes += c.pick_positions.size() * sizeof(DirectX::XMFLOAT3);
        out.pick_bytes += c.pick_indices.size() * sizeof(std::uint32_t);
    }
    return out;
}

HelloO3dRenderer::GpuTiming HelloO3dRenderer::last_gpu_timing() const {
    GpuTiming t{};
    if (!impl_) return t;
    t.gpu_scene_ms = impl_->perf_last_gpu_scene_ms;
    t.gpu_ui_ms = impl_->perf_last_gpu_ui_ms;
    t.gpu_total_ms = impl_->perf_last_gpu_ms;
    t.cpu_wait_fence_ms = impl_->perf_wait_frame_ms;
    t.cpu_wait_tex_ms = impl_->perf_wait_texture_ms;
    t.cpu_populate_ms = impl_->perf_populate_ms;
    t.cpu_cull_ms = impl_->perf_cull_ms;
    t.cpu_record_ms = impl_->perf_record_ms;
    t.cpu_submit_ms = impl_->perf_submit_ms;
    t.cpu_present_ms = impl_->perf_present_ms;
    t.draws = impl_->perf_draws;
    t.visible_chunks = impl_->perf_chunks_visible;
    t.culled_chunks = impl_->perf_chunks_culled;
    t.bound = "n/a";
    return t;
}

bool HelloO3dRenderer::chunk_has_gpu(std::size_t chunk_index) const {
    if (!impl_ || chunk_index >= impl_->mesh_chunks.size()) return false;
    const auto& c = impl_->mesh_chunks[chunk_index];
    if (!c.vertex_buffer || !c.index_buffer) return false;
    return !c.opaque_batches.empty() || !c.alpha_batches.empty() || !c.alpha_nozwrite_batches.empty() ||
           !c.shadow_batches.empty();
}

std::string HelloO3dRenderer::chunk_debug_line(std::size_t chunk_index) const {
    if (!impl_) return "no-renderer";
    if (chunk_index >= impl_->mesh_chunks.size())
        return "chunk=" + std::to_string(chunk_index) + " OUT_OF_RANGE max=" +
               std::to_string(impl_->mesh_chunks.size());
    const auto& c = impl_->mesh_chunks[chunk_index];
    std::uint32_t idx = 0, tex = 0;
    auto count = [&](const std::vector<MaterialDrawBatch>& v) {
        for (const auto& b : v) {
            idx += b.index_count;
            if (b.has_texture) ++tex;
        }
    };
    count(c.opaque_batches);
    count(c.alpha_batches);
    count(c.alpha_nozwrite_batches);
    char buf[512]{};
    std::snprintf(buf, sizeof(buf),
                  "chunk=%zu mesh=%s vis=%d vb=%d ib=%d batches(op=%zu a=%zu anz=%zu sh=%zu) idx=%u tex=%u "
                  "opacity=%.2f pre=%d wire=%d world=(%.2f,%.2f,%.2f) bbox=(%.2f,%.2f,%.2f)-(%.2f,%.2f,%.2f)",
                  chunk_index, c.meta.mesh_file.c_str(), c.meta.visible ? 1 : 0, c.vertex_buffer ? 1 : 0,
                  c.index_buffer ? 1 : 0, c.opaque_batches.size(), c.alpha_batches.size(),
                  c.alpha_nozwrite_batches.size(), c.shadow_batches.size(), idx, tex,
                  static_cast<double>(c.opacity), c.is_presurface ? 1 : 0, c.wireframe ? 1 : 0,
                  static_cast<double>(c.local_world_transposed._14),
                  static_cast<double>(c.local_world_transposed._24),
                  static_cast<double>(c.local_world_transposed._34), static_cast<double>(c.meta.bbox_min[0]),
                  static_cast<double>(c.meta.bbox_min[1]), static_cast<double>(c.meta.bbox_min[2]),
                  static_cast<double>(c.meta.bbox_max[0]), static_cast<double>(c.meta.bbox_max[1]),
                  static_cast<double>(c.meta.bbox_max[2]));
    std::string out = buf;
    auto txt = [&](const char* lname, const std::vector<MaterialDrawBatch>& v) {
        for (const auto& b : v) {
            if (!b.is_text_texture && !b.is_freetex) continue;
            char t[200]{};
            std::snprintf(t, sizeof(t), " [%s text=%d tt=%d srv=%u hastex=%d alpha=%d idx=%u start=%u key=%s]", lname,
                          b.is_text_texture ? 1 : 0, b.text_texture_index, b.srv_slot, b.has_texture ? 1 : 0,
                          static_cast<int>(b.alpha_mode), b.index_count, b.index_start, b.freetex_key.c_str());
            out += t;
        }
    };
    txt("op", c.opaque_batches);
    txt("a", c.alpha_batches);
    txt("anz", c.alpha_nozwrite_batches);
    return out;
}

// Textures replaced by a reload stay alive while copied SRV descriptors may still point at them.
static constexpr std::size_t kRetiredTextureCap = 768;

bool HelloO3dRenderer::reload_file_textures() {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (impl_) scene_dirty(*impl_, "reload_file_textures");
    if (!impl_) return false;
    auto& d = *impl_;
    if (!d.device || !d.upload_command_list || !d.upload_allocator || !d.queue) return false;
    std::vector<std::pair<std::uint32_t, std::filesystem::path>> jobs;
    jobs.reserve(d.texture_slot_files.size());
    for (const auto& [slot, path] : d.texture_slot_files) {
        if (!path.empty()) jobs.emplace_back(slot, path);
    }
    if (jobs.empty()) {
        omsi::log::info("reload_file_textures: no file-backed slots");
        return true;
    }
    // read, made smaller and packed on every processor first: one by one below it held the editor for seconds
    {
        std::vector<std::filesystem::path> files;
        std::unordered_set<std::string> seen;
        for (const auto& [slot, path] : jobs) {
            if (is_virtual_path(path) || !seen.insert(omsi::path_utf8(path)).second) continue;
            texture_detail::cpu_texture_cache_invalidate(path);
            files.push_back(path);
        }
        try {
            prefetch_textures_cpu(files);
        } catch (...) {
        }
    }
    wait_gpu_idle_for_upload("reload_file_textures_before");
    if (!reset_upload_command_list("reload tex cmd reset")) return false;
    int ok = 0;
    for (const auto& [slot, path] : jobs) {
        const D3D12_CPU_DESCRIPTOR_HANDLE dst_cpu = offset_cpu_handle(
            d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
        const D3D12_GPU_DESCRIPTOR_HANDLE dst_gpu = offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, slot);
        try {
            const auto tex = load_texture_file(d.device.Get(), d.upload_command_list.Get(), dst_cpu, dst_gpu, path);
            if (!tex.valid) continue;
            // PBR tables and texture_cache hits share descriptors via CopyDescriptorsSimple, so the old
            // default-heap resource may still be sampled: retire it instead of releasing it (releasing
            // produced the pink/black rectangles after a texture-quality change). Bounded, so repeated
            // reloads cannot grow VRAM without limit.
            if (const auto it = d.texture_by_slot.find(slot); it != d.texture_by_slot.end() && it->second) {
                if (d.retired_textures.size() >= kRetiredTextureCap) {
                    omsi::log::warn("reload_file_textures: retired_textures cap reached, dropping oldest");
                    d.retired_textures.erase(d.retired_textures.begin());
                }
                d.retired_textures.push_back(std::move(it->second));
            }
            d.texture_by_slot[slot] = tex.resource;
            if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
            ++ok;
        } catch (...) {
            continue;
        }
    }
    const HRESULT close_hr = d.upload_command_list->Close();
    if (FAILED(close_hr)) {
        recover_upload_command_list("reload tex cmd close");
        return false;
    }
    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    // (waited for below: without its own signal the staging buffers went back to the pool while the card still copied
    //  from them, and textures came out with the texels of others)
    const UINT64 fv = d.fence_value++;
    throw_hr(d.queue->Signal(d.fence.Get(), fv), "reload tex Signal");
    d.pending_tex_upload_fence = fv;
    wait_gpu_idle_for_upload("reload_file_textures_after");
    omsi::log::info("reload_file_textures ok=" + std::to_string(ok) + "/" + std::to_string(jobs.size()) +
                    " max_edge=" + std::to_string(texture_max_edge()));
    surface_maps_reload(d);
    return ok > 0;
}

void HelloO3dRenderer::begin_season_texture_rebind() {
    if (!impl_) return;
    auto& d = *impl_;
    d.season_rebind_queue.clear();
    d.season_rebind_cursor = 0;
    d.season_rebind_queue.reserve(d.texture_slot_files.size());
    std::vector<std::filesystem::path> files;
    files.reserve(d.texture_slot_files.size());
    for (const auto& [slot, path] : d.texture_slot_files) {
        if (path.empty()) continue;
        if (d.texture_slot_ignore_season.count(slot)) continue;
        d.season_rebind_queue.push_back(slot);
        files.push_back(path);
    }
    // The season files found and read on the pool: done here (the folder probes for every texture slot and
    // then the reads, all waited for) it held the editor 12 s when the season changed while driving.
    // The GPU upload stays time-sliced in pump_season_texture_rebinds (which reads from disk itself for a
    // slot whose file is not in RAM yet).
    auto ready = std::make_shared<std::atomic<bool>>(files.empty());
    d.season_prefetch_ready = ready;
    if (!files.empty())
        omsi::JobSystem::global().submit(
            [files = std::move(files), ready]() {
                try {
                    std::vector<std::filesystem::path> prefetch;
                    prefetch.reserve(files.size());
                    for (const auto& path : files)
                        if (auto next = resolve_season_rebind(path); next && *next != path)
                            prefetch.push_back(std::move(*next));
                    if (!prefetch.empty()) prefetch_textures_cpu(prefetch);
                } catch (...) {
                }
                ready->store(true, std::memory_order_release);
            },
            omsi::JobSystem::Priority::Low);
}

int HelloO3dRenderer::pump_season_texture_rebinds(int max_n) {
    std::lock_guard<std::recursive_mutex> upload_lock(g_o3d_upload_mutex);
    if (!impl_ || max_n <= 0) return 0;
    auto& d = *impl_;
    if (d.season_rebind_cursor >= d.season_rebind_queue.size()) return 0;
    if (d.season_prefetch_ready && !d.season_prefetch_ready->load(std::memory_order_acquire)) return 0;
    if (!d.device || !d.queue || !d.fence) return 0;
    // Never WaitForGpu on the frame thread — borrow a free tex-upload ring slot or defer.
    if (!d.upload_command_list || !d.upload_allocator) return 0;

    struct Job {
        std::uint32_t slot = 0;
        std::filesystem::path path;
    };
    // Cap hard: season hitch was from sync idle + big batches; 1–2 uploads/frame stays interactive.
    const int cap = (std::min)(max_n, 2);
    std::vector<Job> jobs;
    jobs.reserve(static_cast<std::size_t>(cap));
    // (what no worker has read yet is asked for and its slot goes to the back of the queue; a look at 32 a frame)
    int looks = 32;
    while (d.season_rebind_cursor < d.season_rebind_queue.size() && looks-- > 0 &&
           static_cast<int>(jobs.size()) < cap) {
        const std::uint32_t slot = d.season_rebind_queue[d.season_rebind_cursor++];
        if (d.texture_slot_ignore_season.count(slot)) continue;
        auto it = d.texture_slot_files.find(slot);
        if (it == d.texture_slot_files.end() || it->second.empty()) continue;
        auto next = resolve_season_rebind(it->second);
        if (!next || *next == it->second) continue;
        // Missing seasonal file: keep current path (no black flash).
        const auto st = texture_detail::texture_state(*next, true, false);
        if (st == texture_detail::TexState::unreadable) continue;
        if (st == texture_detail::TexState::coming) {
            d.season_rebind_queue.push_back(slot);
            continue;
        }
        jobs.push_back(Job{slot, std::move(*next)});
    }
    if (jobs.empty()) return 0;

    if (!reset_upload_command_list("season tex cmd reset")) return 0;
    int ok = 0;
    for (const auto& job : jobs) {
        const D3D12_CPU_DESCRIPTOR_HANDLE dst_cpu = offset_cpu_handle(
            d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + job.slot);
        const D3D12_GPU_DESCRIPTOR_HANDLE dst_gpu =
            offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, job.slot);
        try {
            const auto tex =
                load_texture_file(d.device.Get(), d.upload_command_list.Get(), dst_cpu, dst_gpu, job.path);
            // Failed load: leave previous SRV + path untouched (avoids black meshes).
            if (!tex.valid) continue;
            // Copied descriptors may still sample the replaced seasonal texture: retire, do not release.
            if (const auto it = d.texture_by_slot.find(job.slot); it != d.texture_by_slot.end() && it->second) {
                if (d.retired_textures.size() >= kRetiredTextureCap)
                    d.retired_textures.erase(d.retired_textures.begin());
                d.retired_textures.push_back(std::move(it->second));
            }
            d.texture_by_slot[job.slot] = tex.resource;
            if (tex.upload_staging) d.texture_upload_scratch.push_back(tex.upload_staging);
            d.texture_slot_files[job.slot] = job.path;
            ++ok;
        } catch (...) {
            continue;
        }
    }
    if (ok == 0) {
        (void)d.upload_command_list->Close();
        return 0;
    }
    if (FAILED(d.upload_command_list->Close())) {
        recover_upload_command_list("season tex cmd close");
        return 0;
    }
    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 upload_fence = d.fence_value++;
    if (FAILED(d.queue->Signal(d.fence.Get(), upload_fence))) return ok;
    d.pending_tex_upload_fence = upload_fence; // drained by wait_pending_texture_uploads / ring
    return ok;
}

void HelloO3dRenderer::invalidate_texture_path(const std::filesystem::path& path) {
    if (impl_) scene_dirty(*impl_, "invalidate_texture_path");
    if (!impl_ || path.empty()) return;
    auto& d = *impl_;
    texture_detail::cpu_texture_cache_invalidate(path);
    const std::string p = omsi::path_utf8(path);
    const std::string key = p + "#env#white";
    d.texture_cache.erase(key);
    d.texture_cache.erase(p);
    d.texture_slot_cache.erase(p);
    if (d.load_now.size() < 4096) d.load_now.insert(p);
}

std::size_t HelloO3dRenderer::chunk_count() const {
    return impl_ ? impl_->mesh_chunks.size() : 0;
}

} // namespace omsi::gfx::dx12
