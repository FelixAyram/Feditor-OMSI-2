#pragma once

// Material maps beside a texture: <texture>_nn, _height, _orm ... (Herramientas > Materiales writes them, any other
// program may as well). They are found and packed on the job pool, go up one texture a frame, and every OMSI material
// that shows the texture is drawn with them at once - splines, crossings, objects, ground - without loading it again.
//
// No binding code knows about them: a material is told by the first descriptor of its table. For the ones whose
// texture has maps there is a second table (a copy of theirs with the maps at t6 / t7) that the draw binds instead.
// The shading is in surface_hlsl.inc.

#include <d3d12.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace omsi::gfx::dx12 {

struct SurfaceMaps {
    struct Bind {
        D3D12_GPU_DESCRIPTOR_HANDLE table{}; // ptr 0: no maps
        float flags = 0.f;                   // the draw's gPointSample (below zero, see surface_hlsl.inc)
        bool rooms = false;                  // t5 = the windows of its night texture (window_hlsl.inc)
        bool shape = false;                  // t6 = the shape read out of its picture (relief_hlsl.inc)
    };
    // The table to draw a material with instead of its own (null: its own). Read by the recording threads: it only
    // changes at the start of a frame.
    [[nodiscard]] const Bind* find(D3D12_GPU_DESCRIPTOR_HANDLE own, D3D12_GPU_DESCRIPTOR_HANDLE heap,
                                   std::uint32_t stride) const {
        if (!on || own.ptr < heap.ptr || stride == 0) return nullptr;
        const auto i = static_cast<std::size_t>((own.ptr - heap.ptr) / stride);
        return i < bind.size() && bind[i].table.ptr != 0 ? &bind[i] : nullptr;
    }
    // This material is drawn near by: its shape is worth working out (any recording thread).
    void wants(D3D12_GPU_DESCRIPTOR_HANDLE own, D3D12_GPU_DESCRIPTOR_HANDLE heap, std::uint32_t stride) {
        if (own.ptr < heap.ptr || stride == 0) return;
        const auto i = static_cast<std::size_t>((own.ptr - heap.ptr) / stride);
        if (i < near_by.size()) std::atomic_ref<std::uint8_t>(near_by[i]).store(1, std::memory_order_relaxed);
    }
    // A table no cache knows (a material with a texture slot of its own: [matl_change], [matl_freetex]).
    void note(std::uint32_t slot, std::uint32_t count, const std::filesystem::path& texture) {
        notes.push_back({slot, count, texture});
    }

    struct Note {
        std::uint32_t slot = 0, count = 2;
        std::filesystem::path texture;
    };
    std::vector<Bind> bind; // by the material's first SRV slot
    std::vector<Note> notes;
    std::vector<std::uint8_t> near_by; // by the material's first SRV slot, see wants
    bool on = false;
    bool levels_changed = false; // relief per texture (set_relief_textures)
    struct State;
    std::shared_ptr<State> st; // surface_maps.cpp
};

} // namespace omsi::gfx::dx12
