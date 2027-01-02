#pragma once

#include "omsi/path_utf8.hpp"
#include "gfx/gl/gl_mirror.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/o3d/csm_cache.hpp"
#include "gfx/dx12/o3d/fps_switches.hpp"
#include "gfx/dx12/o3d/look_post.hpp"
#include "gfx/dx12/o3d/occlusion.hpp"
#include "gfx/dx12/o3d/sky_weather.hpp"
#include "gfx/dx12/o3d/street_water.hpp"
#include "gfx/dx12/o3d/surface_maps.hpp"
#include "gfx/dx12/o3d/temporal.hpp"
#include "gfx/dx12/o3d/terrain_lod.hpp"

#include "omsi/model_cfg_types.hpp"
#include "omsi/model_cfg.hpp"
#include "omsi/o3d_format.hpp"

#include <DirectXMath.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <functional>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <deque>
#include <memory>
#include <mutex>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include <vector>

namespace omsi::gfx::dx12 {

// Shared by every path that records into the renderer's texture upload list.
extern std::recursive_mutex g_o3d_upload_mutex;

// ---- GPU buffer pool (draw.cpp) -------------------------------------------------------------------------------
// Creating / destroying a committed buffer goes down to the kernel and the driver (1-5 ms on the slow frames while
// tiles stream). Retired buffers go back to a pool by size class and are handed out again instead.
// acquire: a buffer of at least `size` bytes on `heap`. `final_state` is the state the caller leaves it in once
// its copy is done (it is in that state when retired). *cur_state: the state it is in now (barrier from it).
Microsoft::WRL::ComPtr<ID3D12Resource> pool_acquire_buffer(ID3D12Device* device, D3D12_HEAP_TYPE heap, UINT64 size,
                                                          D3D12_RESOURCE_STATES create_state,
                                                          D3D12_RESOURCE_STATES final_state,
                                                          D3D12_RESOURCE_STATES* cur_state);
// A few staging buffers of the larger sizes made ahead, on a thread of its own.
void pool_warm(ID3D12Device* device);
// The GPU is done with it: back to the pool when nobody else holds it, else just dropped. A buffer not from the
// pool is released on a background thread.
void pool_retire_buffer(Microsoft::WRL::ComPtr<ID3D12Resource>&& r);
// Final Release() on a background thread.
void gpu_release_later(Microsoft::WRL::ComPtr<ID3D12Resource>&& r);

// Rain: which textures get wet (road surfaces - asphalt, cobbles, pavements), by the file name. OpenOMSI-like:
// only those shine when it rains; grass, walls, buildings stay as they are.
// A traffic light's mesh by its name (Ampel_Kfz.o3d, Semaforo..., traffic_light...): 0 no, 1 its housing, 2 a lens (a mesh
// of its own that shows while its lamp is on). Poles and the crossings named after their lights are not.
inline int traffic_light_mesh(const std::filesystem::path& p) {
    std::string n = omsi::path_utf8(p.filename());
    for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto has = [&n](std::initializer_list<const char*> l) {
        for (const char* k : l)
            if (n.find(k) != std::string::npos) return true;
        return false;
    };
    if (!has({"ampel", "semaf", "semaph", "traffic_light", "trafficlight", "traffic light", "lichtsignal", "stoplight", "svetofor",
              "sygnalizator", "verkeerslicht"}))
        return 0;
    if (has({"mast", "pole", "poste", "pfosten", "stange", "main", "side", "cross", "kreuz", "surf", "schatten", "shadow"})) return 0;
    return has({"_red", "_green", "_yellow", "_rot", "_gruen", "_grun", "_gelb", "_rojo", "_verde", "_amar", "_r.o3d", "_g.o3d",
                "_y.o3d"})
               ? 2
               : 1;
}

inline bool wet_texture_name(const std::filesystem::path& p) {
    if (p.empty()) return false;
    std::string n = omsi::path_utf8(p.filename());
    for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    static const char* kWet[] = {"asph", "asfal", "strasse", "strase", "street", "road", "fahrbahn", "pflaster",
                                 "cobble", "kopfstein", "gehweg", "sidewalk", "pavement", "bordstein", "curb",
                                 "kerb", "tarmac", "beton", "concrete", "parkplatz", "parking", "bus_stop",
                                 "haltestelle", "calle", "vereda", "adoquin", "teer", "bitumen", "crossing",
                                 "zebra", "marking", "markier", "linie", "fussweg", "radweg", "kreuzung", "platten",
                                 "granit", "bitum", "road_", "_road", "gehsteig", "line", "cimento", "cemento", "pflast"};
    static const char* kDry[] = {"gras", "gruen", "grun", "verge", "rasen", "lawn", "moos", "laub", "tree", "baum"};
    for (const char* k : kDry)
        if (n.find(k) != std::string::npos) return false;
    // OMSI names most road textures str_* (Strasse) and pavements gw_* (Gehweg)
    if (n.rfind("str_", 0) == 0 || n.rfind("str-", 0) == 0 || n.rfind("gw_", 0) == 0) return true;
    for (const char* k : kWet)
        if (n.find(k) != std::string::npos) return true;
    return false;
}

// Relief per texture: textures are told apart by name without folder and ending (.dds / .bmp of one picture count
// as one), the way OMSI itself finds them.
inline std::uint32_t relief_key_hash(const std::string& key) {
    std::uint32_t h = 2166136261u;
    for (const char c : key) h = (h ^ static_cast<std::uint8_t>(c)) * 16777619u;
    return h ? h : 1u;
}

// The textures nobody is near to and their largest level (far_textures.cpp).
struct FarTextures {
    struct Move {
        std::uint64_t fence = 0; // the copy is done once it is reached
        ComPtr<ID3D12Resource> was, now;
        bool whole = false; // the new one is the whole texture again
    };
    struct Old {
        std::uint64_t fence = 0;
        ComPtr<ID3D12Resource> r;
    };
    std::vector<Move> moving;
    std::vector<Old> old;
    std::unordered_set<ID3D12Resource*> low; // shown without their largest level
    std::vector<float> near_m;               // by descriptor: metres to its nearest user, < 0 = nobody met yet
    std::size_t cursor = 0;                  // the object looked at next
    int shortage = 0;
    std::chrono::steady_clock::time_point next_look{}, said{};
    ComPtr<ID3D12DescriptorHeap> scratch_heap;
    std::size_t let = 0, got = 0;
};

struct MaterialDrawBatch {
    std::uint32_t relief_key = 0; // hash of the texture's name (relief per texture), 0 = none
    bool wet_ok = false; // the texture is a road surface: it shines when wet (rain)
    std::uint32_t index_start = 0;
    std::uint32_t index_count = 0;
    D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu{};
    bool has_texture = false;
    omsi::model_cfg::MatlAlphaMode alpha_mode = omsi::model_cfg::MatlAlphaMode::opaque;
    bool no_zwrite = false;
    bool no_zcheck = false;
    bool is_shadow = false;
    bool has_envmap = false;
    float envmap_strength = 0.f;
    float uv_off_x = 0.f;
    float uv_off_y = 0.f;
    std::string texcoord_trans_x_var;
    std::string texcoord_trans_y_var;
    // [alphascale] var: alpha multiplier driven by a script variable (rain on the windscreen, fades).
    std::string alpha_scale_var;
    float alpha_scale = 1.f;
    bool rain_film = false; // alpha_scale_var is Rain_Window_*: the water on a window (rain_glass_hlsl.inc)
    bool is_text_texture = false;
    int text_texture_index = -1;
    // its text SRV slot is its own (a loaded mesh's unique slot); a clone's copy shares the prototype's until its
    // first text is drawn, then takes one of its own - pooled: back to text_slot_free when the clone goes
    bool text_slot_own = true;
    bool text_slot_pooled = false;
    // [matl_transmap] \S:n: slot+3 is the picture n of the vehicle's script. A clone takes a table of its own (4 slots,
    // back to trans_slot_free with it) with its first picture; until then nothing is lit
    int script_trans = -1;
    bool trans_slot_pooled = false;
    bool is_freetex = false;
    std::string freetex_key;
    std::string original_albedo; // O3D embedded filename — restore after [matl_change]
    int mirror_index = -1;       // "reflexionN" texture: shows the picture of the vehicle's mirror N
    D3D12_GPU_DESCRIPTOR_HANDLE base_srv_gpu{}; // own table while a [matl_change] variant shows
    bool variant_on = false;
    bool is_on_surface = false;
    bool is_presurface = false;
    std::uint32_t srv_slot = ~0u;
    // BeamNG material: 6 contiguous SRVs (albedo, env/1x1 params, normal, detail, detail normal, opacityMap)
    // + shader params
    bool pbr = false;
    float pbr_flags = 0.f;
    float pbr_detail_scale = 0.f;
    bool pbr_opacity_map = false; // opacityMap bound at t7: mask alpha (min of alpha/luminance) x colour alpha
    bool pbr_tint_rgb = false;    // t0 is a colorMap: multiply rgb by baseColorFactor (t1)
    float alpha_ref = 0.5f;       // BeamNG alphaRef / 255 → PS discard threshold (both pixel shaders)
    bool double_sided = false;
    bool has_nightmap = false;    // matl_nightmap loaded at srv_slot+2 (= t4 in OMSI shaders)    // draw with the CULL_NONE PSO (doubleSided materials)
    bool has_transmap = false;    // [matl_transmap] loaded at srv_slot+3 (= t5): its alpha is the transparency
    bool night_always = false;    // night slot holds a [matl_item] night map: added whatever the daylight
    bool variant_night = false;   // a [matl_item] night / light map variant is set (flags below are the own ones)
    bool base_has_nightmap = false;
    bool base_lightmap_mode = false;
    float base_lightmap_scale = -1.f;
    float pbr_detail_distance = 0.f; // BeamNG detailDistances far edge in metres (0 = 80 m legacy)
    // o3d material emissive (D3D fixed function: tex * saturate(emissive + lighting) - traffic light
    // lenses, displays), 8 bits per channel packed r | g<<8 | b<<16; rides in gDetailDistance on OMSI draws
    float emissive_packed = 0.f;
    bool env_alpha_mask = false; // [matl_transmap] / [matl_envmap_mask]: the reflection by the texture alpha
    bool env_mask_file = false;  // the file at srv_slot+3 is the [matl_envmap_mask], not a transmap
    bool lightmap_mode = false; // night slot holds a [matl_lightmap] (ADDSMOOTH x albedo), not a night map
    std::string lightmap_var;   // its variable (vehicles): lit as much as the variable says
    float lightmap_scale = -1.f; // the variable's value now; < 0 = no variable (lit in the dark)
};

// [PERF] Vertex + index data of the meshes sub-allocated from big DEFAULT-heap buffers (64 MB arenas) instead
// of one committed resource per mesh: with 4 tiles streamed there were ~84k committed buffers, and the driver
// (AMD) stalled inside the draw calls tracking them (MAIN_STACK render_cpu_dx12 in amdxc64, ~38 ms). AMD's
// RDNA guide and NVIDIA's CPU guide: sub-allocate from large heaps. A range is reused only kFrameCount + 2
// frames after its last user let go (the GPU may still read it); clones share the allocation (shared_ptr).
struct VbArenaPool {
    struct Arena {
        Microsoft::WRL::ComPtr<ID3D12Resource> buf;
        UINT64 cap = 0;
        std::map<UINT64, UINT64> free_ranges; // offset -> size (coalesced)
        UINT64 max_free = 0;                  // an upper bound of the largest free range
    };
    struct Pending {
        std::uint32_t arena = 0;
        UINT64 off = 0, size = 0;
        std::uint64_t frame = 0;
    };
    std::mutex mu;
    std::vector<Arena> arenas;
    std::vector<Pending> pending;
    Microsoft::WRL::ComPtr<ID3D12Resource> spare; // the next arena, made ahead of time on another thread
    bool making = false;
    std::uint64_t frame_now = 0; // set each frame by the renderer
    std::uint64_t bytes_used = 0;

    static void insert_free(Arena& a, UINT64 off, UINT64 size) {
        auto next = a.free_ranges.lower_bound(off);
        if (next != a.free_ranges.begin()) {
            auto prev = std::prev(next);
            if (prev->first + prev->second == off) {
                off = prev->first;
                size += prev->second;
                a.free_ranges.erase(prev);
            }
        }
        if (next != a.free_ranges.end() && off + size == next->first) {
            size += next->second;
            a.free_ranges.erase(next);
        }
        a.free_ranges[off] = size;
        if (size > a.max_free) a.max_free = size;
    }
    void reclaim_locked(std::uint64_t frames_in_flight) {
        std::size_t w = 0;
        for (std::size_t i = 0; i < pending.size(); ++i) {
            const auto& pd = pending[i];
            if (pd.frame + frames_in_flight + 2 <= frame_now && pd.arena < arenas.size()) {
                insert_free(arenas[pd.arena], pd.off, pd.size);
                bytes_used -= pd.size;
            } else {
                pending[w++] = pd;
            }
        }
        pending.resize(w);
    }
};

void vb_pool_warm(ID3D12Device* device, const std::shared_ptr<VbArenaPool>& pool); // its first arena, on another thread (mesh.cpp)

struct VbArenaAlloc {
    std::shared_ptr<VbArenaPool> pool;
    std::uint32_t arena = 0;
    UINT64 off = 0, size = 0;
    ~VbArenaAlloc() {
        if (!pool) return;
        std::lock_guard<std::mutex> lk(pool->mu);
        pool->pending.push_back({arena, off, size, pool->frame_now});
    }
};

struct GpuMeshChunk {
    // OpenGL backend (gfx/gl/gl_mirror.hpp): this chunk's geometry in GL (null on D3D12 / Vulkan / WARP)
    std::shared_ptr<omsi::gfx::gl::mirror::Mesh> gl_mesh;
    std::shared_ptr<omsi::gfx::gl::mirror::Mesh> gl_detail;
    mutable std::int8_t content_mesh = -1; // cached: mesh_file is a .o3d / .x (back faces culled)
    std::shared_ptr<VbArenaAlloc> vb_alloc; // (set when the VB/IB live in a VbArenaPool arena)
    Microsoft::WRL::ComPtr<ID3D12Resource> vertex_buffer;
    Microsoft::WRL::ComPtr<ID3D12Resource> index_buffer;
    D3D12_VERTEX_BUFFER_VIEW vertex_buffer_view{};
    D3D12_INDEX_BUFFER_VIEW index_buffer_view{};
    std::vector<MaterialDrawBatch> shadow_batches;
    std::vector<MaterialDrawBatch> opaque_batches;
    std::vector<MaterialDrawBatch> alpha_batches;       // alpha with depth test, may write depth (mode 1)
    std::vector<MaterialDrawBatch> alpha_nozwrite_batches; // matl_alpha=2 glass (OMSI: ZWRITE off)
    LoadedMeshChunkInfo meta{};
    std::size_t cfg_mesh_index = 0;
    DirectX::XMFLOAT4X4 local_world_transposed{};
    // set_chunk_world_lo: what the floats of its place leave out, and the place it was said for. Once the mesh is put
    // elsewhere without a new one (or the slot goes to another mesh) it counts for nothing: see chunk_wvp in draw.cpp.
    float world_lo[3]{};
    float world_lo_at[3]{};
    // World-space AABB cache: recomputing 8 transformed corners for every chunk every frame was
    // the dominant CPU cost of culling on large maps. Cache keyed by the world matrix itself so
    // it is always correct (no invalidation bugs) and only recomputed when the matrix changes.
    mutable DirectX::XMFLOAT4X4 aabb_cache_matrix{};
    mutable float aabb_cache_min[3]{0.f, 0.f, 0.f};
    mutable float aabb_cache_max[3]{0.f, 0.f, 0.f};
    mutable bool aabb_cache_valid = false;
    // CSM caster bounding sphere, keyed by world matrix + local bbox (recomputed only when either changes).
    mutable DirectX::XMFLOAT4X4 csm_sphere_matrix{};
    mutable float csm_sphere_bbox[6]{0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    mutable float csm_sphere_c[3]{0.f, 0.f, 0.f};
    mutable float csm_sphere_r = 0.f;
    mutable bool csm_sphere_valid = false;
    float highlight = 0.f; // 0..1 tint strength
    float highlight_r = 1.f;
    float highlight_g = 0.95f;
    float highlight_b = 0.55f;
    float opacity = 1.f; // 0..1 mesh opacity (editor ghost slider)
    bool screen_space = false; // verts already in NDC; skip world*VP
    bool invert_color = false; // editor spline arrows: REV_SUBTRACT pass at frame end
    bool wireframe = false;    // editor spline preview: full mesh, WIREFRAME fill, no texture
    std::int32_t tree_seed = 0; // of a tree with a crown of its own shape (tree_crown.cpp): its object's number
    bool wind_sway = false;    // vegetation: VS sway + tilted lighting (tree billboards)
    bool interior = false;     // [illumination_interior] names a lamp: lit by its vehicle's [interiorlight]s
    bool vehicle_self = false; // a mesh of the player's bus: its own headlight pools leave it dark
    bool vehicle_mesh = false; // of OMSI's Vehicles folder: AI traffic and parked cars mirror what their material says
    bool scenery_mesh = false; // of the Sceneryobjects folder: not drawn inside the driven bus (Impl::bus_touch)
    bool plant_mesh = false;   // of those, a tree, a bush or a hedge by its name: it bends out of the bus's way
    // the reflection's bits of gOpacityMapOn (the player's bus keeps the look it had)
    [[nodiscard]] float env_bits(const MaterialDrawBatch& b) const {
        if (b.pbr) return 0.f;
        const bool other = vehicle_mesh && !vehicle_self;
        float f = other && b.has_envmap ? 8388608.f : 0.f;
        if (b.env_alpha_mask || (b.env_mask_file && !other)) f += 32.f;
        if (b.has_transmap && (!b.env_mask_file || other)) f += 32768.f;
        return f;
    }
    // the mirrors' glasses in it (a cab's mirrors are often one mesh): which mirror each shows, its middle and radius
    struct MirrorGlass {
        int index = 0;
        DirectX::XMFLOAT3 mid{};
        float radius = 0.f;
    };
    std::shared_ptr<const std::vector<MirrorGlass>> mirror_glass;
    // [smoothskin]: the vertices as uploaded (their uvs) - update_chunk_skin writes the bones' pose over them
    std::shared_ptr<std::vector<omsi::o3d::Vertex>> skin_base;
    struct SkinRing {
        ComPtr<ID3D12Resource> buf[4];
        std::uint8_t* map[4]{};
        std::uint32_t next = 0;
        int mode = -1; // -1 unknown, 0 same frame as the file's vertices, 1 y/z swapped
        std::vector<float> last;
    };
    std::shared_ptr<SkinRing> skin;
    std::uint8_t editor_helper = 0; // helper kinds (1 [onlyeditor] / entrypoint, 2 carpark box): drawn only while
                                    // every kind it has is shown (editor_helper_mask)
    bool want_visible = true;   // what set_chunk_visible asked for (the helper switch masks it)
    bool split_blend = false;  // vehicle: [matl_alpha] 2 drawn as a solid core with depth + its glass blended
    bool path_rail = false;    // editor path rail: drawn after the scene, pulled over the ground (never sinks)
    bool fixed_lit = false;    // path rails / UI: ignore sun/season lighting (constant day shade)
    bool is_presurface = false; // [rendertype] presurface — TMap pass 0, before terrain+splines
    WorldRenderPhase render_phase = WorldRenderPhase::Normal;
    // set_chunk_render_phase's last call when its batches were marked for it (0: not since they changed): the
    // editor sets every path rail's phase every frame and the check over all batches was a cache miss each
    std::uint32_t phase_applied = 0;
    bool surface_bias = false;
    bool decal = false;
    bool has_uv_vars = false; // cached: any batch uses script-driven UV offset variables
    // CPU copy for editor/mouseevent mesh picks (AABB alone is too loose for long splines).
    std::vector<DirectX::XMFLOAT3> pick_positions;
    std::vector<std::uint32_t> pick_indices;
    // SIZE_MAX = this chunk owns pick verts. Else index of proto whose tris we share.
    std::size_t pick_src = static_cast<std::size_t>(-1);
    std::filesystem::path bound_tex;
    std::uintmax_t bound_tex_size = 0;
    std::filesystem::file_time_type bound_tex_mtime{};

    // --- Terrain tile LOD (see terrain_lod.hpp): index-only LODs over the SAME vertex buffer ---------
    static constexpr int kLodLevels = 4;
    struct LodIndexBuffer {
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        D3D12_INDEX_BUFFER_VIEW view{};
        std::uint32_t index_count = 0;
    };
    // BeamNG TSStatic / forest / ground-cover chunks: never hidden by the projected-size cull in draw.cpp.
    // Their app-side streaming radius is the only limit (a rock 200 m away must not blink out).
    bool no_size_cull = false;
    // x the projected-size threshold for this chunk (AI / parked cars: their small parts - lamps, interior,
    // badges - stop being drawn far sooner than scenery; set_chunk_size_cull_scale, kept by clones)
    float size_cull_scale = 1.f;
    // Terrain tile (set_chunk_terrain): drawn in the terrain pass, BEFORE surfaces, with
    // pipeline_state_terrain_bias (openOMSI: no push, no bias - formerly pushed away by 2 cm + 0.15 % of the
    // distance). Without this the tile went to the surface pass with the plain PSO, so its
    // stamped triangles (flushed to the road/object height) covered splines and SCOs up close.
    // Kept as its own flag because meta.mesh_file is rewritten by every mesh upload.
    bool is_terrain = false;
    bool lod_capable = false;       // heavy single-batch tile mesh (decided at upload)
    bool lod_listed = false;        // already in Impl::lod_chunks
    // Terrain tile detail (cut) mesh. The chunk's own VB/IB is the cheap uncut 61x61 grid; `detail_*` holds the
    // polycut mesh built only for tiles near the camera. While the detail is drawn, the base mesh becomes an
    // "underlay" pushed back in depth so a gap in the cut shows terrain instead of the clear colour.
    Microsoft::WRL::ComPtr<ID3D12Resource> detail_vb;
    Microsoft::WRL::ComPtr<ID3D12Resource> detail_ib;
    D3D12_VERTEX_BUFFER_VIEW detail_vbv{};
    D3D12_INDEX_BUFFER_VIEW detail_ibv{};
    std::vector<MaterialDrawBatch> detail_batches;
    bool detail_ready = false;   // detail_* valid
    bool detail_active = false;  // camera ring within detail_ring_max this frame
    int detail_ring_max = -1;    // < 0: tile has no detail mesh
    bool detail_alone = false;   // the base is not drawn behind it
    bool lod_job_submitted = false; // worker building the levels for lod_gen
    std::uint32_t lod_gen = 0;      // bumped when the geometry is replaced (drops stale jobs / buffers)
    std::uint8_t lod_level = 0;     // level used this frame (0 = full quality)
    LodIndexBuffer lod_ib[kLodLevels]; // [k] = level k+1
};

// (tree_crown.cpp) the tree's world matrix with the turn, the stretch and the lean that are its own
DirectX::XMFLOAT4X4 tree_own_shape(const GpuMeshChunk& c);

namespace {

using Microsoft::WRL::ComPtr;
using DirectX::XMFLOAT4X4;
using omsi::o3d::MappedO3D;
using omsi::o3d::Vertex;

using omsi::model_cfg::MatlAlphaMode;
using omsi::model_cfg::ModelCfgDocument;
using omsi::model_cfg::ModelCfgMeshEntry;
using omsi::model_cfg::resolve_cfg_material_by_o3d_texture;
using omsi::model_cfg::apply_omsi_material_state;

struct SceneConstantBuffer {
    XMFLOAT4X4 world_view_proj;
};

struct AxisConstantBuffer {
    XMFLOAT4X4 view_proj;
};

constexpr std::uint32_t kConstantBufferSize = (sizeof(SceneConstantBuffer) + 255u) & ~255u;
// Per-draw WVP slots: one shared mapped CB was overwritten before GPU execute (all draws saw last matrix).
// Per-frame scene CB budget. 131072 total / kFrameCount(3) = 43690 slots/frame.
// Was 65536 (~21845/frame) which overflowed on very dense maps (>21k chunk draws).
constexpr std::uint32_t kSceneCbSlotCount = 131072;
constexpr std::uint32_t kSceneCbRingBytes = kConstantBufferSize * kSceneCbSlotCount;
constexpr std::uint32_t kAxisConstantBufferSize = (sizeof(AxisConstantBuffer) + 255u) & ~255u;
// Shared shader-visible SRV heap. Was 2048 → white after ~1k mat instances (2 slots each).
// Reuse by path below; 64k pairs ≈ room for large maps (~8 GB texture RAM is the real cap).
constexpr std::uint32_t kSrvDescriptorCount = 65536;
constexpr std::uint32_t kCbvDescriptorCount = 2;
constexpr float kAxisGizmoScreenFraction = 0.20f;
constexpr float kAxisGizmoMarginFraction = 0.015f;
constexpr std::uint32_t kHeapDescriptorCount = kCbvDescriptorCount + kSrvDescriptorCount;
// Reserved block of the SRV heap: the shadow map (t3) and right after it the mirror of the wet road (t8, t9), which
// share one root table; the live reflections (t10) and the streets' water (t11, street_water.cpp) after them, then the views
// the mirror is made from (wet_mirror.cpp).
constexpr std::uint32_t kMirrorSrvSlot = kSrvDescriptorCount - 48u;
constexpr std::uint32_t kMirCbOffset = 65392; // gOwnBus, gMirVP ... in the ShadowCB (its last 144 bytes)
constexpr std::uint32_t kBusCbOffset = kMirCbOffset - 192; // gBusBox, right before it

// O3D native vertex (32 B): position + normal + uv — UV at byte 24.
static_assert(sizeof(omsi::o3d::Vertex) == 32);

struct AxisVertex {
    float pos[3];
    float color[4];
};

// Expanded triangle list uses GpuVertex (position + uv).

float axis_gizmo_viewport_size(std::uint32_t width, std::uint32_t height) {
    return (std::min)(static_cast<float>(width), static_cast<float>(height)) * kAxisGizmoScreenFraction;
}

float axis_gizmo_margin(std::uint32_t width, std::uint32_t height) {
    return (std::min)(static_cast<float>(width), static_cast<float>(height)) * kAxisGizmoMarginFraction;
}

void scene_viewport_rect(std::uint32_t width, std::uint32_t height, D3D12_VIEWPORT& vp, D3D12_RECT& scissor) {
    vp.TopLeftX = 0.f;
    vp.TopLeftY = 0.f;
    vp.Width = static_cast<float>(width);
    vp.Height = static_cast<float>(height);
    vp.MinDepth = 0.f;
    vp.MaxDepth = 1.f;
    scissor.left = 0;
    scissor.top = 0;
    scissor.right = static_cast<LONG>(width);
    scissor.bottom = static_cast<LONG>(height);
}

struct AxisStroke {
    float u0, v0, u1, v1;
};

enum class AxisLetterPlane { YZ, XZ, XY };

void axis_map_letter_point(AxisLetterPlane plane, float ox, float oy, float oz, float u, float v, float scale,
                           float& x, float& y, float& z) {
    u *= scale;
    v *= scale;
    switch (plane) {
    case AxisLetterPlane::YZ:
        x = ox;
        y = oy + u;
        z = oz + v;
        break;
    case AxisLetterPlane::XZ:
        x = ox + u;
        y = oy;
        z = oz + v;
        break;
    case AxisLetterPlane::XY:
        x = ox + u;
        y = oy + v;
        z = oz;
        break;
    }
}

void axis_add_segment(std::vector<AxisVertex>& out, float ax, float ay, float az, float bx, float by, float bz,
                      float r, float g, float b) {
    out.push_back(AxisVertex{{ax, ay, az}, {r, g, b, 1.f}});
    out.push_back(AxisVertex{{bx, by, bz}, {r, g, b, 1.f}});
}

void axis_add_letter(std::vector<AxisVertex>& out, std::initializer_list<AxisStroke> strokes, float ox, float oy,
                     float oz, AxisLetterPlane plane, float scale, float r, float g, float b) {
    for (const AxisStroke& stroke : strokes) {
        float ax = 0.f, ay = 0.f, az = 0.f, bx = 0.f, by = 0.f, bz = 0.f;
        axis_map_letter_point(plane, ox, oy, oz, stroke.u0, stroke.v0, scale, ax, ay, az);
        axis_map_letter_point(plane, ox, oy, oz, stroke.u1, stroke.v1, scale, bx, by, bz);
        axis_add_segment(out, ax, ay, az, bx, by, bz, r, g, b);
    }
}

// Compiled shaders are kept in <exe dir>/shader_cache, keyed by a hash of source + entry + profile + flags:
// D3DCompile of the scene shaders took 3-4 s on the main thread at every start.
inline std::filesystem::path shader_cache_dir() {
    static const std::filesystem::path dir = [] {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::filesystem::path p = std::filesystem::path(buf).parent_path() / L"shader_cache";
        std::error_code ec;
        std::filesystem::create_directories(p, ec);
        return p;
    }();
    return dir;
}

ComPtr<ID3DBlob> compile_shader(const char* source, const char* entry, const char* profile) {
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const std::size_t src_len = std::strlen(source);
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&h](const void* p, std::size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    };
    mix(source, src_len);
    mix(entry, std::strlen(entry) + 1);
    mix(profile, std::strlen(profile) + 1);
    mix(&flags, sizeof(flags));
    char name[48];
    std::snprintf(name, sizeof(name), "%016llx.cso", static_cast<unsigned long long>(h));
    const std::filesystem::path path = shader_cache_dir() / name;
    {
        std::FILE* f = _wfopen(path.c_str(), L"rb");
        if (f) {
            std::fseek(f, 0, SEEK_END);
            const long n = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (n >= 64 && SUCCEEDED(D3DCreateBlob(static_cast<SIZE_T>(n), blob.GetAddressOf())) &&
                std::fread(blob->GetBufferPointer(), 1, static_cast<std::size_t>(n), f) == static_cast<std::size_t>(n) &&
                std::memcmp(blob->GetBufferPointer(), "DXBC", 4) == 0) {
                std::fclose(f);
                return blob;
            }
            std::fclose(f);
            blob.Reset();
        }
    }
    const HRESULT hr = D3DCompile(source, src_len, nullptr, nullptr, nullptr, entry, profile, flags, 0,
                                  blob.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(hr)) {
        if (errors) throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
        throw_hr(hr, "D3DCompile failed");
    }
    {
        std::filesystem::path tmp = path;
        tmp += L".tmp";
        if (std::FILE* f = _wfopen(tmp.c_str(), L"wb")) {
            const bool ok = std::fwrite(blob->GetBufferPointer(), 1, blob->GetBufferSize(), f) == blob->GetBufferSize();
            std::fclose(f);
            std::error_code ec;
            if (ok) std::filesystem::rename(tmp, path, ec);
            else std::filesystem::remove(tmp, ec);
        }
    }
    return blob;
}

const char* kShaderSource = R"(
cbuffer SceneCB : register(b0) {
    float4x4 gWorldViewProj;
};
cbuffer EnvCB : register(b2) {
    float gEnvStrength;
    float gMaterialMode; // 0=normal, 1=shadow decal, 2=invert-color overlay (white PS)
    float gHighlightAmount;
    float gHighlightR;
    float gHighlightG;
    float gHighlightB;
    float gUvOffX;
    float gUvOffY;
    float gAlphaMode; // 0=none, 1=1-bit punch, 2=blend
    float gPointSample; // 1 = [useTextTexture] only (point, mip 0). Alpha-test uses aniso mips.
    float gOpacity; // 0..1 per-chunk opacity (editor)
    // OMSI-style dynamic lights (editor realtime approx of light_enh + maplight)
    float gAmbientScale; // 1=day, ~0.25 night
    float gLightCount;   // 0..4
    // BeamNG material params (root-constant indices 13..15; unused by the OMSI modes).
    float gAlphaRef;        // alphaRef / 255 -> alpha-test discard threshold (default 0.5)
    float gOpacityMapOn;    // 1 = opacityMap bound at t7 (mask in alpha and/or luminance)
    float gDetailDistance;  // BeamNG detailDistances far edge in metres (0 = 80 m legacy)
    float4 gLightPosRange[4];  // xyz world, w = range (full until range, then 1/d^2)
    float4 gLightColorInt[4];  // rgb, w = intensity
    float3 gSunDir;      // light direction toward scene (OMSI Z-up)
    float gSunShadowEnable;
    float3 gSunColor;
    float gSunPad;
};
Texture2D gAlbedo : register(t0);
Texture2D gEnvmap : register(t1);
// BeamNG materials (gMaterialMode 5): normal / detail / detail-normal maps (second range of the same table).
Texture2D gNormalMap : register(t4);
Texture2D gDetailMap : register(t5);
Texture2D gDetailNormal : register(t6);
Texture2D gOpacityMap : register(t7); // BeamNG opacityMap (mask in alpha and/or luminance)
Texture2DArray gShadowMap : register(t3);
Texture2D gMirror : register(t8);         // wet-road mirror: the last drawn scene, half size, with mips (wet_mirror.cpp)
Texture2D<float> gMirrorZ : register(t9); // its depth in metres
Texture2D gLiveEnv : register(t10);       // live reflections: six sides round the camera, 3 x 2 (gMirCfg2.z = how much)
SamplerState gSampler : register(s0);
SamplerState gSamplerPoint : register(s1);
SamplerState gSamplerClamp : register(s2);
SamplerComparisonState gShadowSampler : register(s3);
cbuffer ShadowCB : register(b3) {
    float4x4 gLightVP[3];
    float4 gCascadeSplits; // x,y,z far distances; w = fog red
    float4 gCamPos;        // xyz camera world, w = shadow enable
    float4 gShadowBias;    // xy = fog green, blue; z = pcf texel; w = tan(fov_y / 2) for the wet-road mirror
    float4 gCamForward;    // xyz unit look dir (camera → target), w = fog scale (0 = no fog)
    float4 gEnvExtra;      // x = night blend, y/z = wind m/s world XY, w = time s (written per frame)
    float4 gXLightInfo;    // x = scenery light count, yz = light grid origin (world XY), w = grid cell (m)
    float4 gXLight[1024];  // 512 lights: (xyz, core m), (rgb x intensity, cut-off m)
    uint4 gXCell[576];     // 48 x 48 world grid cells, 4 per entry: (index offset << 10) | light count
    uint4 gXIdx[2457];     // the cells' light indices, 16 bit, 8 per entry
    float4 gBusBox[12];    // (byte 65200, kBusCbOffset) the driven bus's sections, 3 each (bus_brush_hlsl.inc)
    float4 gOwnBus[3];     // (byte 65392, kMirCbOffset) the player's vehicle as a box: centre, w = there is one; half across, along, up; its direction xy
    float4x4 gMirVP;       // the view-projection gMirror was drawn with
    float4 gMirCfg;        // xy = its size, z = its pixels per radian, w = its mips (0 = there is none)
    float4 gMirCfg2;       // x = rain falling 0..1 (ripples), y = radians a pixel of the scene covers, z = live reflections, w = fuller trees + 0.4 x how much the clouds hide the sun (ends at 64 KB)
};
#define gNightBlend gEnvExtra.x
#define gWindX gEnvExtra.y
#define gWindY gEnvExtra.z
#define gTime gEnvExtra.w
struct VSIn {
    float3 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};
struct VSOut {
    float4 pos : SV_POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float3 worldPos : TEXCOORD2;
    float viewZ : TEXCOORD3;
    float3 rel : TEXCOORD4; // from the eye: its derivatives stay exact kilometres away from the map's origin
};
struct InstanceData {
    float4x4 wvp;
    float4x4 world;
};
StructuredBuffer<InstanceData> gInstance : register(t2);
// Interleaved gradient noise (Jimenez) — breaks fog / tonemap banding at distance.
float WetNoise(float2 p) {
    const float2 i = floor(p), f = frac(p);
    const float2 u = f * f * (3.0 - 2.0 * f);
    const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
    const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
    const float d = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}
)"
// The wet road's mirror. gMirror is the last fully drawn scene (taken before the rain and the interface are drawn
// over it) and gMirrorZ its depth; both are read with the camera THEY were drawn with, so what is mirrored does not
// slide or jump while the view moves. The mirrored ray is followed through that depth to the thing it meets.
R"(
// Rings where the drops hit standing water (openOMSI puddle_common.wgsl): the bump along the water.
float2 RainRings(float2 xy, float rain) {
    const float2 cell = floor(xy), local = frac(xy) - 0.5;
    const float seed = frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453);
    const float phase = frac(gTime * (0.8 + seed * 0.9) + seed * 13.0);
    const float ring = abs(length(local) - phase * 0.45);
    const float hit = step(1.0 - clamp(0.25 + 0.6 * rain, 0.0, 0.9), frac(seed * 31.7 + floor(gTime * (0.8 + seed * 0.9) + seed * 13.0) * 0.618));
    return normalize(local + float2(1e-5, 0.0)) * ((1.0 - smoothstep(0.0, 0.07, ring)) * (1.0 - phase) * rain * hit);
}
float3 MirrorTap(float2 uv, float spread) { // spread: how many of its pixels the reflection is blurred over
    const float lod = clamp(log2(max(spread, 1.0)), 0.0, gMirCfg.w - 1.0);
    const float dy = 0.9 * exp2(lod) / gMirCfg.y; // (wet asphalt smears what it mirrors up and down)
    return gMirror.SampleLevel(gSamplerClamp, uv, lod).rgb * 0.5 +
           gMirror.SampleLevel(gSamplerClamp, uv + float2(0.0, dy), lod).rgb * 0.25 +
           gMirror.SampleLevel(gSamplerClamp, uv - float2(0.0, dy), lod).rgb * 0.25;
}
)"
// The live picture: six sides round the camera, 3 x 2; its alpha = how far off what is shown is (log2 m / 10), and under
// the sides a row of texels with the place each side was taken from (the floats' bytes).
R"(
int LiveFace(float3 r) {
    const float3 a = abs(r);
    if (a.z >= a.x && a.z >= a.y) return r.z >= 0.0 ? 4 : 5;
    if (a.x >= a.y) return r.x >= 0.0 ? 0 : 1;
    return r.y >= 0.0 ? 2 : 3;
}
float3 LiveEye(int f, int px) {
    float3 e;
    [unroll] for (int k = 0; k < 3; ++k) {
        const uint4 b = (uint4)(gLiveEnv.Load(int3(f * 3 + k, px * 2, 0)) * 255.0 + 0.5);
        e[k] = asfloat(b.x | (b.y << 8) | (b.z << 16) | (b.w << 24));
    }
    return e;
}
float2 LiveUv(int f, float3 r, out float d) {
    const float s = (f & 1) != 0 ? -1.0 : 1.0;
    const float3 F = f >= 4 ? float3(0.0, 0.0, s) : f >= 2 ? float3(0.0, s, 0.0) : float3(s, 0.0, 0.0);
    const float3 U = f >= 4 ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
    d = max(dot(r, F), 1e-4);
    return float2(f % 3, f / 3) + clamp(0.5 + 0.485 * float2(dot(r, cross(F, U)) / d, -dot(r, U) / d), 0.003, 0.997);
}
float3 LiveTap(float3 v, int f, float2 dim) {
    float d;
    return gLiveEnv.SampleLevel(gSamplerClamp, LiveUv(f, v, d) * (dim.x / 3.0) / dim, 0.0).rgb;
}
// how far behind what the picture shows there the point is (m along that side's axis; below 0: in front, in the open)
float LiveBehind(float3 X, int px, float2 dim, inout int fe, inout float3 eye) {
    const int f = LiveFace(X - eye);
    if (f != fe) { eye = LiveEye(f, px); fe = f; }
    float d;
    const float2 tc = LiveUv(f, X - eye, d) * (float)px / dim;
    // (the mean of four places: leaves are full of holes, one ray hit and the next went through)
    const float2 o = 2.0 / dim;
    const float a = gLiveEnv.SampleLevel(gSamplerClamp, tc + float2(o.x, o.y * 0.5), 0.0).a + gLiveEnv.SampleLevel(gSamplerClamp, tc + float2(-o.x * 0.5, o.y), 0.0).a +
                    gLiveEnv.SampleLevel(gSamplerClamp, tc - float2(o.x, o.y * 0.5), 0.0).a + gLiveEnv.SampleLevel(gSamplerClamp, tc + float2(o.x * 0.5, -o.y), 0.0).a;
    return d - exp2(a * 2.5);
}
// What a surface at P mirrors along r: the point of the scene the ray meets, looked for in the picture's distances.
float3 LiveEnv(float3 P, float3 r, float spread) { // spread: how rough the surface is (rad)
    float2 dim;
    gLiveEnv.GetDimensions(dim.x, dim.y);
    const int px = (int)(dim.x / 3.0 + 0.5);
    // Step by step; where the ray goes from the open to behind something the place is halved in on: there it meets a
    // surface, or it only passed behind a post or a tree, and goes on.
    int fe = -1;
    float3 eye = gCamPos.xyz;
    float t = 900.0, t0 = 0.0, t1 = 0.4;
    bool open_ = true;
    [loop] for (int n = 0; n < 24; ++n) {
        const float b1 = LiveBehind(P + r * t1, px, dim, fe, eye);
        if (b1 > 0.0 && open_) {
            float lo = t0, hi = t1, gap = b1;
            [loop] for (int k = 0; k < 7; ++k) {
                const float m = 0.5 * (lo + hi);
                const float bm = LiveBehind(P + r * m, px, dim, fe, eye);
                if (bm > 0.0) { hi = m; gap = bm; } else lo = m;
            }
            if (gap < 2.0 + 0.2 * hi) { t = 0.5 * (lo + hi); break; }
        }
        open_ = b1 <= 0.0;
        t0 = t1;
        t1 = t1 * 1.34 + 0.1;
    }
    float3 v = P + r * t - gCamPos.xyz;
    int f = LiveFace(v);
    v = P + r * t - LiveEye(f, px);
    f = LiveFace(v);
    if (spread < 0.001) return LiveTap(v, f, dim);
    const float3 a = normalize(cross(v, abs(r.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0))) * spread * length(v);
    const float3 b = cross(normalize(v), a);
    float3 c = LiveTap(v, f, dim) * 0.28 + (LiveTap(v + a, LiveFace(v + a), dim) + LiveTap(v - a, LiveFace(v - a), dim) +
                                            LiveTap(v + b, LiveFace(v + b), dim) + LiveTap(v - b, LiveFace(v - b), dim)) * 0.18;
    [branch] if (spread > 0.010) { // (lacquer: a wider blur, in two rings)
        const float3 g = (a + b) * 0.36, h = (a - b) * 0.36;
        c = c * 0.45 + (LiveTap(v + g, LiveFace(v + g), dim) + LiveTap(v - g, LiveFace(v - g), dim) +
                        LiveTap(v + h, LiveFace(v + h), dim) + LiveTap(v - h, LiveFace(v - h), dim)) * 0.1375;
    }
    return c;
}
float2 MirrorUv(float4 c) { return float2(0.5 + 0.5 * c.x / c.w, 0.5 - 0.5 * c.y / c.w); }
float MirrorZ(float2 uv) { return gMirrorZ.Load(int3(uv * gMirCfg.xy, 0)); }
)"
// How surely a ray at depth w meets what is drawn at uv: 1 on its face, softly 0 where the ray passes behind it and
// towards its outline (yes or no there drew the mirror's edges as stairs that crawled with the view).
R"(
float MirrorHit(float2 uv, float w, float s) {
    const float2 f = uv * gMirCfg.xy - 0.5;
    const int2 lim = (int2)gMirCfg.xy - 1;
    const int2 p0 = clamp((int2)floor(f), int2(0, 0), lim), p1 = min(p0 + 1, lim);
    const float2 t = saturate(f - floor(f));
    const float4 z = float4(gMirrorZ.Load(int3(p0, 0)), gMirrorZ.Load(int3(p1.x, p0.y, 0)),
                            gMirrorZ.Load(int3(p0.x, p1.y, 0)), gMirrorZ.Load(int3(p1, 0)));
    const float4 gap = w - z;
    const float4 on = saturate(1.0 - (gap - (0.4 + 0.05 * s)) / (2.0 + 0.25 * s)) * saturate(1.0 + gap / (0.4 + 0.06 * w));
    const float2 row = lerp(on.xz, on.yw, t.x);
    return saturate(2.0 * lerp(row.x, row.y, t.y) - 1.0);
}
// 1 inside the picture, softly 0 at its border (at the bottom only just: the road before the eye mirrors from there)
float MirrorEdge(float2 uv) {
    const float e = saturate(min(min(uv.x, 1.0 - uv.x) * 8.0, min(uv.y * 8.0, (1.0 - uv.y) * 40.0)));
    return e * e * (3.0 - 2.0 * e);
}
// foot: metres of road a pixel covers along the view; cone: how wide the surface spreads the reflection.
// rgb = what is mirrored, a = how sure (0 = nothing found: the caller shows the sky's colour).
float4 WetMirror(float3 P, float3 R, float foot, float cone) {
    float3 col = float3(0.0, 0.0, 0.0);
    float a = 0.0;
    float2 seenUv = float2(-1.0, -1.0); // where the ray was last in the open
    [branch] if (gMirCfg.w > 0.5) {
        const float4 c0 = mul(float4(P, 1.0), gMirVP);
        const float4 cd = mul(float4(R, 0.0), gMirVP);
        const float blur = cone * gMirCfg.z;
        float lo = 2.0 * foot; // (closer than that the road's own pixels look like something in the way)
        float s = lo * 1.18 + 0.15;
        bool behind = false;
        [loop] for (int k = 0; k < 32; ++k) {
            const float4 c = c0 + cd * s;
            if (c.w < 0.1) break;
            const float2 uv = MirrorUv(c);
            if (any(uv < 0.0) || any(uv > 1.0)) break;
            const bool inside = c.w > MirrorZ(uv);
            // it went behind something: found where, and laid over what was met before by how sure it is. Not (quite)
            // sure: the ray goes on, to what stands further back
            [branch] if (inside && !behind) {
                float l = lo, h = s;
                float4 ch = c;
                float2 uh = uv;
                [loop] for (int b = 0; b < 5; ++b) {
                    const float m = 0.5 * (l + h);
                    const float4 cm = c0 + cd * m;
                    const float2 um = MirrorUv(cm);
                    if (cm.w > MirrorZ(um)) {
                        h = m;
                        ch = cm;
                        uh = um;
                    } else {
                        l = m;
                    }
                }
                const float hw = (1.0 - a) * MirrorHit(uh, ch.w, h) * MirrorEdge(uh);
                [branch] if (hw > 0.004) {
                    col += MirrorTap(uh, blur * h / ch.w) * hw;
                    a += hw;
                }
                if (a > 0.98) break;
            }
            behind = inside;
            if (!inside) seenUv = uv;
            lo = s;
            s = s * 1.18 + 0.15;
        }
        col /= max(a, 1e-3);
        // nothing on the way: what lies far off in that direction - the sky, hills, the end of the street
        [branch] if (a < 0.99 && cd.w > 0.02) {
            const float2 ui = MirrorUv(cd);
            if (all(ui > 0.0) && all(ui < 1.0)) {
                const float fa = saturate((MirrorZ(ui) - 40.0) / 80.0) * MirrorEdge(ui) * (1.0 - a);
                col = (col * a + MirrorTap(ui, blur) * fa) / max(a + fa, 1e-3);
                a += fa;
            }
        }
    }
    // the player's vehicle, as a box: its picture where the ray meets its side and the scene shows that side, dark where
    // it does not (its underside) - the search through the depth lost it there and the sky shone under the bus
    [branch] if (a < 0.98 && gOwnBus[0].w > 0.5) {
        const float2 fw = gOwnBus[2].xy, o2 = P.xy - gOwnBus[0].xy;
        const float3 o = float3(dot(o2, float2(fw.y, -fw.x)), dot(o2, fw), P.z - gOwnBus[0].z);
        float3 dl = float3(dot(R.xy, float2(fw.y, -fw.x)), dot(R.xy, fw), R.z);
        dl = float3(abs(dl.x) < 1e-5 ? 1e-5 : dl.x, abs(dl.y) < 1e-5 ? 1e-5 : dl.y, abs(dl.z) < 1e-5 ? 1e-5 : dl.z);
        const float3 t0 = (-gOwnBus[1].xyz - o) / dl, t1 = (gOwnBus[1].xyz - o) / dl;
        const float3 tn = min(t0, t1), tx = max(t0, t1);
        const float tin = max(max(tn.x, tn.y), max(tn.z, 0.0)), tout = min(tx.x, min(tx.y, tx.z));
        [branch] if (tout > tin) {
            float3 bc = float3(gCascadeSplits.w, gShadowBias.xy) * 0.10;
            const float4 ch = mul(float4(P + R * tin, 1.0), gMirVP);
            if (tin > 0.01 && ch.w > 0.1 && gMirCfg.w > 0.5) {
                const float2 uh = MirrorUv(ch);
                const float near = 1.0 - saturate((abs(ch.w - MirrorZ(saturate(uh))) - 0.35) / 0.5);
                bc = lerp(bc, MirrorTap(uh, cone * gMirCfg.z * tin / ch.w), near * MirrorEdge(uh));
            }
            col = col * a + bc * (1.0 - a);
            a = 1.0;
        }
    }
    // Lost behind something or over the picture's edge: a soft piece of what it last passed. (The sky's colour stood in:
    // bright rags with hard edges between the mirrored trees and cars.)
    [branch] if (a < 0.99 && seenUv.x >= 0.0) {
        col = col * a + MirrorTap(seenUv, 14.0) * (1.0 - a);
        a = 1.0;
    }
    return float4(col, a);
}
)"
#include "gfx/dx12/o3d/street_water_hlsl.inc"
R"(
float IgnNoise(float2 p) {
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}
// Compact AgX-ish tonemap (split from lighting): soft shoulder, no ACES wash.
float3 TonemapAgX(float3 c) {
    c = max(c, 0.0);
    float3 x = c / (1.0 + c * 0.85);
    x = saturate(x);
    return x * x * (3.0 - 2.0 * x);
}
float SampleShadowCascade(float3 worldPos, float3 N, int ci) {
    // normal offset grows with the cascade's texel (the far ones cover 10x the ground per texel)
    // slope-scaled normal offset: only as much as the surface turns from the sun (1 - N.L) - a flat
    // pavement under a high sun needs none, and a fixed lift moved the pole's shadow off its foot
    // Normal-offset shadows (Holbert): the offset is one texel of THIS cascade (its world size read off the
    // light matrix: x scale = 1/radius), times how far the surface turns from the sun - a flat pavement
    // under a high sun needs almost none. A fixed factor per cascade pushed far shadows a hand off the feet.
    const float ndl_s = saturate(dot(normalize(N), normalize(gSunDir)));
    const float3 xs = float3(gLightVP[ci][0][0], gLightVP[ci][1][0], gLightVP[ci][2][0]);
    const float3 zs = float3(gLightVP[ci][0][2], gLightVP[ci][1][2], gLightVP[ci][2][2]);
    const float texel_w = 2.0 * gShadowBias.z / max(length(xs), 1e-6);
    float3 offsetPos = worldPos + N * texel_w * (0.25 + 1.25 * (1.0 - ndl_s));
    float4 lp = mul(float4(offsetPos, 1.0), gLightVP[ci]);
    float3 ndc = lp.xyz / max(lp.w, 1e-5);
    float2 uv = float2(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) return 1.0;
    // depth bias in metres along the light (z scale = 1 / depth range): 1.5 cm in every cascade
    float depth = ndc.z - 0.015 * length(zs);
    float dx = gShadowBias.z;
#ifdef PCF_TAPS9
    float sh = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sh += gShadowMap.SampleCmpLevelZero(gShadowSampler, float3(uv + float2(x, y) * dx, (float)ci), depth);
    return sh / 9.0;
#else
    // The same 3x3 bilinear taps (4x4 texels, weights 1-f 1 1 f on each axis) read with 4 gathers instead of 9.
    const float2 st = uv / dx - 0.5;
    const float2 bs = floor(st);
    const float2 f1 = st - bs;
    const float2 f0 = 1.0 - f1;
    const float2 c0 = bs * dx;         // texel corners: the middle of each 2x2 quad
    const float2 c1 = (bs + 2.0) * dx;
    const float ca = (float)ci;
    // (gather order, u then v: x = 0 1, y = 1 1, z = 1 0, w = 0 0)
    const float4 q00 = gShadowMap.GatherCmp(gShadowSampler, float3(c0.x, c0.y, ca), depth);
    const float4 q10 = gShadowMap.GatherCmp(gShadowSampler, float3(c1.x, c0.y, ca), depth);
    const float4 q01 = gShadowMap.GatherCmp(gShadowSampler, float3(c0.x, c1.y, ca), depth);
    const float4 q11 = gShadowMap.GatherCmp(gShadowSampler, float3(c1.x, c1.y, ca), depth);
    const float sh = dot(q00, float4(f0.x, 1.0, f0.y, f0.x * f0.y)) + dot(q10, float4(1.0, f1.x, f1.x * f0.y, f0.y)) +
                     dot(q01, float4(f0.x * f1.y, f1.y, 1.0, f0.x)) + dot(q11, float4(f1.y, f1.x * f1.y, f1.x, 1.0));
    return sh / 9.0;
#endif
}
float SampleShadowCSM(float3 worldPos, float3 N, float viewZ) {
    if (gCamPos.w < 0.5 || gSunShadowEnable < 0.5) return 1.0;
    float farEdge = gCascadeSplits.z;
    if (viewZ > farEdge) return 1.0;
    int ci = 2;
    if (viewZ < gCascadeSplits.x) ci = 0;
    else if (viewZ < gCascadeSplits.y) ci = 1;
    float sh = SampleShadowCascade(worldPos, N, ci);
    // Soft blend into next cascade to hide seam swimming (texel snap already on matrices).
    if (ci < 2) {
        float edge = (ci == 0) ? gCascadeSplits.x : gCascadeSplits.y;
        float band = max(edge * 0.12, 1.5);
        float t = saturate((viewZ - (edge - band)) / band);
        if (t > 0.0) sh = lerp(sh, SampleShadowCascade(worldPos, N, ci + 1), t);
    }
    // Soft fade last ~15% of far cascade so shadows do not hard-cut at visual radius.
    float fadeStart = farEdge * 0.85;
    if (viewZ > fadeStart) {
        float fade = saturate((viewZ - fadeStart) / max(farEdge - fadeStart, 1e-3));
        sh = lerp(sh, 1.0, fade);
    }
    return sh;
}
// World direction -> the instance's local frame (row-vector world: local = world x inverse(M)).
float3 WorldToLocalDir(float3 wd, float4x4 W) {
    const float3 r0 = W[0].xyz, r1 = W[1].xyz, r2 = W[2].xyz;
    const float3 c0 = cross(r1, r2), c1 = cross(r2, r0), c2 = cross(r0, r1);
    const float det = dot(r0, c0);
    if (abs(det) < 1e-12) return wd;
    return float3(dot(wd, c0), dot(wd, c1), dot(wd, c2)) / det;
}
// dz: a FIXED world-vertical offset of where the vertex is drawn (the ground layers' order: terrain under
// roads under the things lying on them). It does not depend on the camera at all, unlike the pull towards
// the eye it replaces; lighting and shadows keep the true position (worldPos).
VSOut vs_core(VSIn vin, uint iid, float dz) {
    VSOut o;
    InstanceData inst = gInstance[iid];
    float3 lp = vin.pos;
    // Vegetation wind sway (gOpacityMapOn bit 8 = tree billboard). mul(v,M) convention: row 0 / row 2 of
    // inst.world are the local X / Z axis images, so their lengths are width / height in metres.
    if ((((int)(gOpacityMapOn + 0.5)) & 8) != 0 && (gWindX * gWindX + gWindY * gWindY) > 1e-6) {
        const float wspd = sqrt(gWindX * gWindX + gWindY * gWindY);
        const float h = saturate(lp.z);                  // 0 at root, 1 at crown (unit billboard)
        const float ph = inst.world[3].x * 0.031 + inst.world[3].y * 0.017 + lp.x * 0.7 + lp.y * 0.4;
        const float gust = 0.65 + 0.35 * sin(gTime * 0.23 + inst.world[3].x * 0.011);
        const float sway = sin(gTime * 1.7 + ph) + 0.4 * sin(gTime * 3.9 + ph * 1.7);
        const float disp_m = 0.10 * wspd * gust * sway * h * h; // crown offset in m (~0.3-0.5 m in a gale)
        lp += WorldToLocalDir(float3(float2(gWindX, gWindY) / wspd * disp_m, 0.0), inst.world); // (down the wind, however the tree is turned)
    }
    const float3 lp_draw = dz != 0.0 ? lp + WorldToLocalDir(float3(0.0, 0.0, dz), inst.world) : lp;
    o.pos = mul(float4(lp_draw, 1.0f), inst.wvp);
    o.worldPos = mul(float4(lp, 1.0f), inst.world).xyz;
    o.normal = normalize(mul(vin.normal, (float3x3)inst.world));
    o.uv = vin.uv + float2(gUvOffX, gUvOffY);
    o.rel = o.worldPos - gCamPos.xyz;
    o.viewZ = max(0.0, dot(o.rel, gCamForward.xyz));
    return o;
}
VSOut vs_main(VSIn vin, uint iid : SV_InstanceID) { return vs_core(vin, iid, 0.0); }
)"
R"(
// openOMSI scene_clip: road surfaces are pulled towards the eye along the line of sight (depth
// only, the picture does not move) by a share of the distance plus a fixed amount, so they win
// over the flush terrain beside/under them at every distance. The raster DepthBias alone is
// sub-millimetre near the eye with reverse-Z D32, and the terrain won up close.
// Reverse-Z with a far plane >= 10 km: depth ~ k / viewZ, so moving the vertex to t * viewZ is
// clip.z / t (clip.w = viewZ, x/y unchanged).
// Grazing view: a step along the line of sight is worth only its cosine across the surface - looking
// along the street from just above it, the pull that keeps the road 1 cm over the ground at a steep look
// is a millimetre, and terrain, roads and objects a centimetre apart fought, worse the lower the eye.
// The pull is stretched by 1 / cos (up to 5x), so it is the same height over the surface at every angle.
float GrazeScale(float3 worldPos, float3 N) {
    const float3 vd = normalize(worldPos - gCamPos.xyz);
    const float c = abs(dot(vd, normalize(N)));
    return 1.0 / max(c, 0.2);
}
float4 SurfacePull(float4 clip, float3 N, float share, float fixedm, float graze) {
    const float w = clip.w;
    if (w <= 1e-3) return clip;
    const bool flat = abs(N.z) > 0.5;
    const float pull = min((min(share * w, flat ? 0.5 : 0.05) + fixedm) * graze, w * 0.3);
    const float t = 1.0 - pull / w;
    clip.z = min(clip.z / t, w); // never in front of the near plane
    return clip;
}
// Distance-relative pull (no cap but the near plane): ground layers keep the same order at every
// distance (terrain < splines < surface objects), and far roads still beat the coarser terrain LOD,
// which can rise above the real ground on slopes (a fixed cap let it cover roads far away).
float4 RelPull(float4 clip, float share, float fixedm) {
    const float w = clip.w;
    if (w <= 1e-3) return clip;
    const float pull = min(share * w + fixedm, w * 0.3);
    clip.z = min(clip.z / (1.0 - pull / w), w);
    return clip;
}
// Ground layers, FIXED world-vertical draw offsets (camera-independent; see vs_core):
//   terrain base under a cut tile -40 cm < terrain -2 mm < roads 0 < [surface] objects / decals +2 mm
//   < editor path rails +6 cm. Millimetres only break exact ties (reverse-Z D32 resolves them at any
//   distance): wherever one surface is really higher, even by a centimetre, it wins - the true geometry. Only where things are drawn moves - heights, picking and shadows keep the
//   true positions - so nothing changes with the viewing angle or distance.
VSOut vs_surface(VSIn vin, uint iid : SV_InstanceID) { return vs_core(vin, iid, 0.002); }
// [useTextTexture] text over its board: pulled towards the eye along the line of sight (4 mm + 0.04 % of the
// distance), not lifted in world Z - on an upright sign a vertical lift stays in the board's plane, the two
// fought and the letters came out dotted
VSOut vs_text(VSIn vin, uint iid : SV_InstanceID) {
    VSOut o = vs_core(vin, iid, 0.0);
    o.pos = RelPull(o.pos, 0.0004, 0.004);
    return o;
}
VSOut vs_terrain_under(VSIn vin, uint iid : SV_InstanceID) { return vs_core(vin, iid, -0.40); }
VSOut vs_terrain(VSIn vin, uint iid : SV_InstanceID) { return vs_core(vin, iid, -0.002); }
VSOut vs_spline(VSIn vin, uint iid : SV_InstanceID) { return vs_core(vin, iid, 0.0); }
VSOut vs_rail(VSIn vin, uint iid : SV_InstanceID) { return vs_core(vin, iid, 0.06); }
// OMSI vehicle ground shadow ([isshadow] shadow.o3d, Shadow_car.tga): a flat quad at the wheels' contact
// height, which is the road's own height - drawn 5 cm up so it never fights the road (Omsi.exe draws it with
// noZcheck; the depth test stays on here so walls and kerbs in front still cover it).
VSOut vs_vehshadow(VSIn vin, uint iid : SV_InstanceID) { return vs_core(vin, iid, 0.05); }
// openOMSI tex_address: pass UVs through; hardware WRAP (s0) / CLAMP (s2) does addressing.
)"
R"(
// Relief out of the texture itself: its light and dark read as height (what a "normal map generator" does), so
// cobbles, bricks, joints and tiles catch the sun without any extra file. Two scales: the grain and the shapes.
float ReliefH(float2 uv, float lod) {
    return dot(gAlbedo.SampleLevel(gSampler, uv, lod).rgb, float3(0.30, 0.59, 0.11));
}
// (white paint on asphalt is no bar standing on it: nothing stands out more than a little over what lies around it)
float ReliefTop(float2 uv, float lod, float top) { return min(ReliefH(uv, lod), top); }
// Parallax occlusion: the picture slides with the view as if its light parts stood out (relief 5..7, near only).
float2 ParallaxUv(float2 uv, float3 N, float3 wp, float viewZ, float k) {
    const float2 dx = ddx(uv), dy = ddy(uv);
    const float fade = saturate((22.0 - viewZ) / 10.0);
    const float3 dp1 = ddx(wp), dp2 = ddy(wp);
    float2 outUv = uv;
    [branch] if (fade > 0.0) {
        const float3 r1 = cross(dp2, N), r2 = cross(N, dp1);
        const float det = dot(dp1, r1);
        const float3 V = normalize(gCamPos.xyz - wp);
        const float nv = max(abs(dot(N, V)), 0.25);
        // metres of slide per metre of depth -> texture coordinates
        const float2 slide = (abs(det) > 1e-12) ? (dx * dot(V, r1) + dy * dot(V, r2)) / det : float2(0.0, 0.0);
        const float2 total = clamp(slide / nv * (0.012 * k * fade * smoothstep(0.10, 0.45, abs(dot(N, V)))), -0.03, 0.03);
        float tw, th, tl;
        gAlbedo.GetDimensions(0, tw, th, tl);
        const float2 a = dx * float2(tw, th), b = dy * float2(tw, th);
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float mean = ReliefH(uv, lod + 5.0);
        float depth = 0.0, prevGap = 0.0;
        float2 p = uv;
        [loop] for (int i = 0; i <= 8; ++i) {
            depth = i / 8.0;
            p = uv - total * (depth - 0.5);
            const float d = saturate(0.5 - 1.6 * (ReliefTop(p, lod, mean + 0.02) - mean));
            const float gap = d - depth;
            if (gap <= 0.0) {
                const float t = i > 0 ? saturate(-gap / max(prevGap - gap, 1e-4)) : 0.0;
                p += total * (t / 8.0);
                break;
            }
            prevGap = gap;
        }
        outUv = p;
    }
    return outUv;
}
// That relief's own shadow (relief 5..7): from the point seen up towards the sun. 1 = the sun reaches it.
float ParallaxShadow(float2 uv, float2 dx, float2 dy, float3 dp1, float3 dp2, float3 N, float3 L, float viewZ, float k) {
    const float fade = saturate((22.0 - viewZ) / 10.0), nl = dot(N, L);
    float open_ = 1.0;
    [branch] if (fade > 0.0 && nl > 0.02) {
        const float3 r1 = cross(dp2, N), r2 = cross(N, dp1);
        const float det = dot(dp1, r1);
        const float2 slide = (abs(det) > 1e-12) ? (dx * dot(L, r1) + dy * dot(L, r2)) / det : float2(0.0, 0.0);
        const float2 total = clamp(slide / max(nl, 0.18) * (0.012 * k), -0.03, 0.03);
        float tw, th, tl;
        gAlbedo.GetDimensions(0, tw, th, tl);
        const float2 a = dx * float2(tw, th), b = dy * float2(tw, th);
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float mean = ReliefH(uv, lod + 5.0);
        const float h0 = saturate(0.5 + 1.6 * (ReliefTop(uv, lod, mean + 0.02) - mean));
        [unroll] for (int i = 1; i <= 6; ++i) {
            const float t = (float)i / 6.0;
            const float h = saturate(0.5 + 1.6 * (ReliefTop(uv + total * ((1.0 - h0) * t), lod, mean + 0.02) - mean));
            open_ = min(open_, 1.0 - saturate((h - lerp(h0, 1.0, t) - 0.03) * 6.0) * (1.0 - 0.6 * t));
        }
        open_ = lerp(1.0, open_, fade * 0.75);
    }
    return open_;
}
float3 ReliefNormal(float3 N, float3 dp1, float3 dp2, float2 uv, float2 duv1, float2 duv2, float viewZ, float k) {
    const float fade = saturate((75.0 - viewZ) / 35.0);
    float3 outN = N;
    [branch] if (fade > 0.0) {
        float tw, th, tl;
        gAlbedo.GetDimensions(0, tw, th, tl);
        const float2 sz = float2(tw, th);
        const float2 a = duv1 * sz, b = duv2 * sz;
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float2 e = exp2(lod) / sz;
        const float mean = ReliefH(uv, lod + 5.0), top = max(mean, ReliefH(uv, lod + 7.0)) + 0.012;
        const float2 e2 = e * 4.0;
        const float3 f = float3(ReliefH(uv, lod), ReliefH(uv + float2(e.x, 0.0), lod), ReliefH(uv + float2(0.0, e.y), lod));
        const float3 c = float3(ReliefH(uv, lod + 2.0), ReliefH(uv + float2(e2.x, 0.0), lod + 2.0), ReliefH(uv + float2(0.0, e2.y), lod + 2.0));
        const float3 ft = min(f, top), ct = min(c, top);
        float2 g = (ft.yz - ft.x) + 1.4 * (ct.yz - ct.x);
        // Paint lies flat: it is far lighter than what lies around it, more than any stone over its joints. Looked for as
        // far as the wide samples reach, or the asphalt beside a line still sloped up to it and the line stood as a bar.
        const float2 e3 = e * 4.5;
        const float4 r = float4(ReliefH(uv + float2(e3.x, 0.0), lod + 1.7), ReliefH(uv - float2(e3.x, 0.0), lod + 1.7),
                                ReliefH(uv + float2(0.0, e3.y), lod + 1.7), ReliefH(uv - float2(0.0, e3.y), lod + 1.7));
        const float hi = max(max(f.x, max(f.y, f.z)), max(max(r.x, r.y), max(r.z, r.w)));
        g *= 1.0 - saturate((max(hi, max(c.x, max(c.y, c.z))) - mean - 0.05) * 14.0);
        const float3 dp2perp = cross(dp2, N), dp1perp = cross(N, dp1);
        const float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
        const float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
        // (T and B still carry the sign of the determinant: without it the relief came out sunken instead of raised)
        const float invmax = (dot(dp1, dp2perp) < 0.0 ? -1.0 : 1.0) * rsqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
        const float2 s = clamp(g * (k * 3.0 * fade), -1.5, 1.5);
        outN = normalize(N - (T * s.x + B * s.y) * invmax);
    }
    return outN;
}
// A leaf of a tree with a real crown (tree_crown.cpp): the normal given is the crown's own, outwards.
float3 LeafNormal(float3 Ng, float2 uv, out float sun, out float ao, out float edge) {
    const float h = 1.0 - saturate(uv.y), cu = uv.x * 2.0 - 1.0, ch = (h - 0.58) * 1.9;
    const float r = saturate(sqrt(cu * cu + ch * ch));
    sun = exp(-1.3 * saturate(0.5 - 0.5 * dot(Ng, normalize(gSunDir)))) * 1.12;
    edge = r * r;
    ao = lerp(0.68, 1.10, saturate(0.75 * r * r + 0.35 * h)); // (the heart of the crown is dark)
    return normalize(Ng + float3(0.0, 0.0, 0.8)); // (leaves let light through: no black undersides)
}
// A flat tree picture lit as the round crown it shows: the normal turns with the place in the picture, the side
// away from the sun and the heart of the crown lie in the leaves' own shade. The unit billboard's uv spans it.
float3 CrownNormal(float3 Ng, float3 wp, float3 dx, float3 dy, float2 uv, float2 ux, float2 uy, out float sun, out float ao, out float edge) {
    float3 side = cross(Ng, float3(0.0, 0.0, 1.0));
    side = dot(side, side) > 1e-6 ? normalize(side) : float3(1.0, 0.0, 0.0);
    const float su = (ux.x * dot(dx, side) + uy.x * dot(dy, side)) >= 0.0 ? 1.0 : -1.0;
    const float sv = (ux.y * dx.z + uy.y * dy.z) >= 0.0 ? 1.0 : -1.0;
    const float2 fuv = saturate(uv);
    const float cu = (fuv.x * 2.0 - 1.0) * su;
    const float h = sv > 0.0 ? fuv.y : 1.0 - fuv.y; // 0 root .. 1 top
    const float3 toCam = gCamPos.xyz - wp;
    const float3 Nf = dot(Ng, toCam) < 0.0 ? -Ng : Ng;
    const float ch = (h - 0.58) * 1.9;
    const float r = saturate(sqrt(cu * cu + ch * ch));
    const float3 from_c = normalize(side * cu + float3(0.0, 0.0, 1.0) * ch + Nf * (0.35 + 0.5 * (1.0 - r)));
    const float3 L = normalize(gSunDir);
    const float through = saturate(0.5 - 0.5 * dot(from_c, L));
    sun = exp(-1.5 * through) * 1.12;
    edge = r * r;
    ao = lerp(0.74, 1.05, saturate(0.55 * r * r + 0.55 * h));
    return normalize(from_c * 0.75 + float3(0.0, 0.0, 0.62));
}
)"
#include "gfx/dx12/o3d/surface_hlsl.inc"
R"(
float4 ps_main(VSOut pin) : SV_TARGET {
    if (gMaterialMode > 3.5 && gMaterialMode < 4.5) {
        // Path rails fixed_lit:
        // amount < ~1 → MULTIPLY tint (texture pattern stays, color washes over it).
        // amount ≥ ~1 → solid lerp (modern solid-colored lines / full hover).
        float4 a = gAlbedo.Sample(gSampler, pin.uv);
        float3 col = a.rgb * 0.85;
        if (gHighlightAmount > 0.001) {
            const float3 tint = float3(gHighlightR, gHighlightG, gHighlightB);
            const float amt = saturate(gHighlightAmount);
            if (amt >= 0.99)
                col = lerp(col, tint, amt);
            else
                col *= lerp(float3(1.0, 1.0, 1.0), tint, amt);
        }
        return float4(col, saturate(gOpacity));
    }
    const bool cutout = (gAlphaMode > 0.5 && gAlphaMode < 1.5);
    float2 uv = pin.uv;
    const bool uv_unit = all(uv >= 0.0) && all(uv <= 1.0);
    // Material maps of this texture (surface_hlsl.inc): 0 = none
    const int mapAll = (gMaterialMode < 0.5 && gPointSample < -0.5) ? (int)(0.5 - gPointSample) : 0;
    const bool shape = mapAll == 16384; // the shape read out of the picture (relief_hlsl.inc)
    const int mapBits = shape ? 0 : mapAll;
    const float2 uvDx = ddx(uv), uvDy = ddy(uv);
    float3 mapT = float3(0.0, 0.0, 0.0), mapB = float3(0.0, 0.0, 0.0);
    float reliefSun = 1.0; // what the relief lets through of the sun
    [branch] if (mapBits != 0) {
        UvFrame(normalize(pin.normal), ddx(pin.rel), ddy(pin.rel), uvDx, uvDy, mapT, mapB);
        if ((mapBits & 2) != 0 && gAlphaMode < 0.5) {
            uv = MapParallax(mapBits, uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, pin.rel, pin.viewZ);
            reliefSun = MapShadow(mapBits, uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, normalize(gSunDir), pin.viewZ);
        }
    }
    [branch] if (shape) {
        UvFrame(normalize(pin.normal), ddx(pin.rel), ddy(pin.rel), uvDx, uvDy, mapT, mapB);
        uv = ReliefWalk(uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, pin.rel, pin.viewZ, 1.0);
        reliefSun = ReliefSun(uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, normalize(gSunDir), pin.viewZ, 1.0);
    }
    const int reliefP = mapAll != 0 ? 0 : (((int)(gOpacityMapOn + 0.5)) >> 20) & 7;
    if (reliefP >= 5 && gMaterialMode < 0.5 && gAlphaMode < 0.5) {
        uv = ParallaxUv(uv, normalize(pin.normal), pin.worldPos, pin.viewZ, (float)(reliefP - 4));
        reliefSun = ParallaxShadow(uv, uvDx, uvDy, ddx(pin.worldPos), ddy(pin.worldPos), normalize(pin.normal), normalize(gSunDir), pin.viewZ, (float)(reliefP - 4));
    }
    // (the ground's sampler takes a softer picture against shimmer; a bus's paint is one picture for its whole length and
    // came out blurred: the one driven, and the other vehicles)
    const int vehBits = gMaterialMode < 0.5 ? (int)(gOpacityMapOn + 0.5) : 0;
    const float sharper = (vehBits & 262144) != 0 ? -1.0 : (vehBits & 8388608) != 0 ? -0.75 : 0.0;
    float4 albedo;
    [branch] if (mapAll != 0 && !cutout) albedo = gAlbedo.SampleGrad(gSampler, uv, uvDx * exp2(sharper), uvDy * exp2(sharper));
    // (one picture read, not all three and one of them kept: 16x anisotropic each)
    else {
        if (gPointSample > 0.5 && gMaterialMode < 4.5) albedo = gAlbedo.Sample(gSamplerPoint, uv);
        else {
            albedo = gAlbedo.SampleBias(gSampler, uv, sharper);
            if (cutout) {
                const float4 clamped = gAlbedo.Sample(gSamplerClamp, uv);
                if (uv_unit) albedo = clamped;
            }
        }
    }
#ifndef SIMPLE_PS
    // Fuller trees (Graficos > Arboles): the holes between the leaves filled from a softer picture of the crown
    if (gMirCfg2.w > 0.5 && gMaterialMode < 0.5 && (((int)(gOpacityMapOn + 0.5)) & 72) == 8) {
        const float4 soft = gAlbedo.SampleBias(gSamplerClamp, uv, 1.5);
        const float fill = saturate(soft.a * 2.2 - 0.45);
        albedo.rgb = lerp(soft.rgb * 0.82, albedo.rgb, saturate(albedo.a * 1.5));
        albedo.a = max(albedo.a, fill);
    }
#endif
    // [matl_transmap] (Omsi.exe material setter 0x7fd9b0 sets gMatlTransMapOn; OMSI SDK: the transmap's alpha
    // is the transparency, the texture's own alpha stays the reflection mask). Bound at t5 (slot+3), bit 15.
    float reflMask = albedo.a;
    if (gMaterialMode < 4.5 && ((((int)(gOpacityMapOn + 0.5)) & 32768) != 0)) {
        const float t5a = gDetailMap.Sample(gSampler, uv).a;
        if ((((int)(gOpacityMapOn + 0.5)) & 32) != 0) albedo.a = t5a;
        else reflMask = t5a;
    }
    // BeamNG material params: t1 = 1x1 solid, rgb = baseColorFactor, a = opacityFactor (always bound in
    // mode 5). gOpacityMapOn bit 0 = opacityMap bound at t7, bit 1 = t0 is a colorMap (baseColorFactor tint).
    if (gMaterialMode > 4.5) {
        const int mflags = (int)(gOpacityMapOn + 0.5);
        const float4 mt = gEnvmap.Sample(gSamplerPoint, float2(0.5, 0.5));
        if ((mflags & 2) != 0) albedo.rgb *= mt.rgb; // colorMap x baseColorFactor
        if ((mflags & 1) != 0) {
            // Opacity mask: alpha = min(opacityMap alpha, luminance) x colorMap alpha.
            const float4 om = gOpacityMap.Sample(gSampler, uv);
            const float chroma = max(max(om.r, om.g), om.b);
            float mask = min(saturate(om.a), saturate(chroma));
            // Masks without a usable alpha channel (BC4 = R only, a = 1; or mask authored in rgb).
            if (om.a > 0.999) mask = saturate(chroma);
            else if (chroma < 0.004) mask = saturate(om.a); // mask in alpha over a black rgb
            albedo.a *= mask;
        } else if ((int(gPointSample + 0.5) & 8) != 0) {
            // No colorMap: t0 carries the mask, the solid colour comes from baseColorFactor.
            const float chroma = max(max(albedo.r, albedo.g), albedo.b);
            float mask = min(saturate(albedo.a), saturate(chroma));
            if (albedo.a > 0.999) mask = saturate(chroma);
            else if (chroma < 0.004) mask = saturate(albedo.a);
            albedo = float4(mt.rgb, mask);
        }
        albedo.a *= saturate(mt.a); // opacityFactor
    }
    bool gone = cutout && albedo.a < gAlphaRef;
    // alpha mode 3 = opaque core of a [matl_alpha] 2 material: keep only texels that are (nearly) opaque,
    // they write depth here so the translucent remainder cannot show back faces through solid parts.
    gone = gone || (gAlphaMode > 2.5 && albedo.a < 0.98);
    if (gone) discard;
#ifdef SIMPLE_PS
    // (nothing after this looks at the neighbouring pixels: a thrown-away one may leave at once)
    float3 nightTex = float3(0.0, 0.0, 0.0);
    [branch] if ((((int)(gOpacityMapOn + 0.5)) & 4) != 0) nightTex = gNormalMap.Sample(gSampler, uv).rgb;
#ifndef SIMPLE_ENV
    [branch] if (gone) return float4(0.0, 0.0, 0.0, 0.0);
#endif
#endif
    // what the rest takes from the neighbouring pixels, read while all of them are still here
    const float3 relDx = ddx(pin.rel), relDy = ddy(pin.rel), wpDx = ddx(pin.worldPos), wpDy = ddy(pin.worldPos);
    const float2 uvX = ddx(uv), uvY = ddy(uv);
    // The rooms behind this house's windows (window_hlsl.inc): bit 128 of a plain night map
    WinLook room = (WinLook)0;
#ifndef SIMPLE_PS
    [branch] if ((((int)(gOpacityMapOn + 0.5)) & 156) == ROOM_SET && gMaterialMode < 0.5 && gAlphaMode < 1.5)
        room = WindowLook(uv, uvDx, uvDy, normalize(pin.normal), pin.rel, ddx(pin.rel), ddy(pin.rel), pin.worldPos,
                          gNormalMap.SampleGrad(gSampler, uv, uvDx, uvDy).rgb, pin.viewZ,
                          shape ? gDetailNormal.SampleGrad(gSampler, uv, uvDx, uvDy).a : 0.0, shape ? ReliefNear(pin.viewZ) : 0.0);
    else
#endif
        room.on = 1.0;
    float3 Nw = normalize(pin.normal);
    if (gMaterialMode > 4.5) {
        // BeamNG: gEnvStrength = detail U scale; gPointSample = flags (1 normal, 2 detail, 4 detail normal,
        // 8 opacity mask) + 16 * round(detail V scale * 64)
        const float packed = gPointSample + 0.5;
        const int fl = ((int)packed) & 15;
        const float dsy = floor(packed / 16.0) / 64.0;
        const float2 ds = float2(max(gEnvStrength, 0.0001), dsy > 0.0 ? dsy : max(gEnvStrength, 0.0001));
        // detail fades out with distance (BeamNG detailDistances) so it never aliases into streaks
        const float detail_w = saturate(1.0 - pin.viewZ / (gDetailDistance > 0.5 ? gDetailDistance : 80.0));
        if ((fl & 2) != 0 && detail_w > 0.0) {
            const float3 dt = gDetailMap.Sample(gSampler, uv * ds).rgb;
            albedo.rgb = saturate(albedo.rgb * lerp(float3(1, 1, 1), dt * 2.0, detail_w));
        }
        if ((fl & 5) != 0) {
            // Cotangent frame from screen derivatives (no tangent attribute needed).
            const float3 dp1 = ddx(pin.worldPos), dp2 = ddy(pin.worldPos);
            const float2 duv1 = ddx(uv), duv2 = ddy(uv);
            const float3 dp2perp = cross(dp2, Nw), dp1perp = cross(Nw, dp1);
            const float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
            const float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
            const float invmax = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
            float2 nxy = (fl & 1) != 0 ? gNormalMap.Sample(gSampler, uv).xy * 2.0 - 1.0 : float2(0, 0);
            if ((fl & 4) != 0)
                nxy += (gDetailNormal.Sample(gSampler, uv * ds).xy * 2.0 - 1.0) * ((fl & 1) != 0 ? 0.5 : 1.0) * detail_w;
            const float3 nt = float3(nxy, sqrt(saturate(1.0 - dot(nxy, nxy))));
            Nw = normalize(T * invmax * nt.x - B * invmax * nt.y + Nw * nt.z);
        }
    }
    // Relief (Graficos > Relieve): bits 20..22 = strength 1..7
#ifdef SIMPLE_PS
    const int reliefQ = 0;
#else
    const int reliefQ = mapBits != 0 ? 0 : (((int)(gOpacityMapOn + 0.5)) >> 20) & 7;
#endif
    // grain by the picture's light and dark; with a shape only where that is no paint, and the shape's own lean
    float4 shapeAt = float4(1.0, 1.0, 1.0, 0.0);
    [branch] if (shape) shapeAt = lerp(shapeAt, gDetailNormal.SampleGrad(gSampler, uv, uvDx, uvDy), ReliefNear(pin.viewZ));
    if (reliefQ > 0 && gMaterialMode < 4.5) Nw = ReliefNormal(Nw, relDx, relDy, uv, shape ? uvDx : uvX, shape ? uvDy : uvY, pin.viewZ, (float)reliefQ * 0.55 * shapeAt.r);
    [branch] if (shape) Nw = normalize(Nw - ReliefSlope(uv, uvDx, uvDy, mapT, mapB, pin.viewZ, 1.0));
    MapSurf ms = MapNone(Nw);
    [branch] if (mapBits != 0) {
        ms = MapRead(mapBits, uv, uvDx, uvDy, Nw, mapT, mapB, pin.rel);
        Nw = ms.N;
    }
    float3 base = albedo.rgb;
    if (gAlphaMode < 0.5 && albedo.a < 0.05 && dot(base, float3(1, 1, 1)) < 0.001)
        base = float3(0.15, 0.15, 0.18);
    if (gHighlightAmount > 0.001) {
        const float3 tint = float3(gHighlightR, gHighlightG, gHighlightB);
        base = lerp(base, tint, saturate(gHighlightAmount) * 0.65);
    }
    if (mapBits != 0) base = MapBase(ms, base);
    float3 N = Nw;
    const bool veg = (((int)(gOpacityMapOn + 0.5)) & 8) != 0;
    // (the mesh's own normal: a wet road or a pane mirrors flat, whatever relief its texture has)
    const float3 Ngeom = (mapAll != 0 || reliefQ > 0) ? normalize(pin.normal) : N;
    // Flat billboards: tilt the lighting normal toward up so leaves catch sun/sky like foliage.
    // A vertical quad has N.z = 0 (no sun term, dark crowns); both faces get the same tilt (two-sided).
    float crownSun = 1.0, crownEdge = 0.0;
    if (veg) {
        float crownAo = 0.95;
#ifdef SIMPLE_PS
        N = normalize(Ngeom + float3(0.0, 0.0, 0.8));
        crownSun = 0.85;
        crownEdge = 0.4;
#else
        if ((((int)(gOpacityMapOn + 0.5)) & 64) != 0) N = LeafNormal(Ngeom, uv, crownSun, crownAo, crownEdge);
        else N = CrownNormal(Ngeom, pin.worldPos, wpDx, wpDy, uv, uvX, uvY, crownSun, crownAo, crownEdge);
#endif
        base *= crownAo;
    }
    // Warm cozy hemi + underside bounce (Quilez-ish) before AgX.
    float hemi_t = saturate(N.z * 0.5 + 0.5);
    float3 hemi = lerp(float3(0.22, 0.16, 0.12), float3(0.42, 0.50, 0.62), hemi_t);
    float3 lit = base * hemi * max(gAmbientScale, 0.12);
    lit += base * float3(0.40, 0.28, 0.20) * saturate(-N.z) * 0.35 * max(gAmbientScale, 0.12);
    lit *= shapeAt.g; // (little of the sky gets into a joint, or beside a window)
    float3 mapSpec = float3(0.0, 0.0, 0.0); // what the mapped material mirrors: sky, lamps, sun
    if (mapBits != 0) {
        lit *= ms.ao;
        mapSpec = MapSky(ms);
    }
    const int lc = (int)gLightCount;
    for (int i = 0; i < 4; ++i) {
        if (i >= lc) break;
        float3 Lpos = gLightPosRange[i].xyz;
        float range = max(gLightPosRange[i].w, 0.5);
        float3 toL = Lpos - pin.worldPos;
        float dist = length(toL);
        if (dist >= range * 6.0) continue;
        float att = (dist <= range) ? 1.0 : saturate((range * range) / max(dist * dist, 1e-4));
        float3 Ldir = toL / max(dist, 1e-4);
        float ndl = saturate(dot(N, Ldir));
        float3 col = gLightColorInt[i].rgb * gLightColorInt[i].a;
        lit += base * col * att * ndl;
        if (mapBits != 0) mapSpec += col * att * MapSpec(ms, Ldir);
    }
)"
R"(
    // Scenery [maplight]s (openOMSI): full colour within the core, inverse-square beyond, cut off at six
    // times the core. Lights terrain, splines, objects alike (they all shade here).
    {
        // every light of the view radius, through a world grid: a pixel loops only the lights whose
        // reach covers its cell (nearest to the camera first), not the whole list
        const uint xl = (uint)gXLightInfo.x;
        const float2 xg = (pin.worldPos.xy - gXLightInfo.yz) / max(gXLightInfo.w, 1.0);
        uint xoff = 0u, xcnt = 0u;
        if (xl > 0u && xg.x >= 0.0 && xg.y >= 0.0 && xg.x < 48.0 && xg.y < 48.0) {
            const uint ci = (uint)xg.y * 48u + (uint)xg.x;
            const uint cell = gXCell[ci >> 2][ci & 3u];
            xoff = cell >> 10;
            xcnt = min(cell & 1023u, 64u);
        }
        for (uint k = 0u; k < xcnt; ++k) {
            const uint ii = xoff + k;
            const uint xw = gXIdx[ii >> 3][(ii >> 1) & 3u];
            const uint li = (ii & 1u) != 0u ? (xw >> 16) : (xw & 0xFFFFu);
            const float4 pr = gXLight[li * 2u];
            const float4 cc = gXLight[li * 2u + 1u];
            const float3 toL = pr.xyz - pin.worldPos;
            const float dist = length(toL);
            // a vehicle's [interiorlight] (negative reach) lights only the meshes of its [illumination_interior]
            if (cc.w < 0.0 && ((((int)(gOpacityMapOn + 0.5)) & 131072) == 0)) continue;
            const float reach = abs(cc.w);
            if (dist >= reach) continue;
            // the player's bus's own headlight pool (negative core) lights neither the bus nor any saloon
            if (pr.w < 0.0 && ((((int)(gOpacityMapOn + 0.5)) & (131072 | 262144)) != 0)) continue;
            const float core = max(abs(pr.w), 0.5);
            float att = dist <= core ? 1.0 : (core * core) / (dist * dist);
            att *= saturate((reach - dist) / (0.25 * reach));
            const float ndl = saturate(dot(N, toL / max(dist, 1e-4)));
            // (x3 at night: openOMSI's eye adapts to the dark - its night exposure makes the same lamp
            //  pools read bright; at our fixed exposure a 2.5 m lamp 5 m up left a dim smudge)
            lit += base * cc.rgb * att * (0.2 + 0.8 * ndl) * (1.0 + 2.0 * gNightBlend);
            if (mapBits != 0) mapSpec += cc.rgb * att * (1.0 + 2.0 * gNightBlend) * MapSpec(ms, toL / max(dist, 1e-4));
        }
    }
    float sunSh = 1.0;
    {
        float3 L = normalize(gSunDir);
        float ndl = saturate(dot(N, L));
        float3 Nsh = mapAll != 0 ? Ngeom : N;
        if (veg) { // near by, the leaf card's own face towards the sun: off the crown's round normal it striped itself with shadow
            const float3 card = cross(relDx, relDy);
            const float3 face = card * ((dot(card, L) < 0.0 ? -1.0 : 1.0) / max(length(card), 1e-12));
            Nsh = normalize(lerp(N, face, saturate(2.0 - pin.viewZ * 0.1)) + L * 0.001);
        }
#ifdef SIMPLE_PS
        float sh = 1.0;
        [branch] if (gCamPos.w > 0.5 && gSunShadowEnable > 0.5) sh = SampleShadowCSM(pin.worldPos, Nsh, pin.viewZ);
#else
        float sh = SampleShadowCSM(pin.worldPos, Nsh, pin.viewZ);
#endif
        sunSh = sh;
        sh *= reliefSun;
        if (gMaterialMode < 0.5 && (uint)(gDetailDistance + 0.5) == 0xA8A8A9u) sh = 1.0; // (a traffic light is read in any shade)
        lit += base * gSunColor * ndl * sh * crownSun;
        if (mapBits != 0) lit += gSunColor * sh * MapSpec(ms, L) + mapSpec;
        if (reliefQ > 0) {
            // grain catches the light: a faint, wide highlight that follows the relief
            const float3 H = normalize(L + normalize(gCamPos.xyz - pin.worldPos));
            const float nh = saturate(dot(N, H)), nh2 = nh * nh, nh4 = nh2 * nh2, nh8 = nh4 * nh4;
            lit += gSunColor * (nh8 * nh8 * 0.05) * ndl * sh;
        }
        // Translucency: sun through the far side of a leaf (back-lit foliage glows).
        // Looking towards the sun through the crown the thin outer leaves shine yellow-green, the heart stays dark.
        if (veg) {
            const float3 ev = normalize(pin.worldPos - gCamPos.xyz);
            const float fw = saturate(dot(ev, L));
            const float back = 0.28 * (1.0 - ndl) + 1.1 * fw * fw * fw;
            lit += base * float3(1.15, 1.22, 0.62) * gSunColor * back * (0.25 + 0.75 * crownEdge) * (0.35 + 0.65 * sh);
        }
        // Soft floor in shadow so AgX does not crush blacks.
        lit += base * float3(0.04, 0.035, 0.03) * (1.0 - sh) * max(gAmbientScale, 0.12);
        // A wall in the shade is lit by the street in front of it, as far as the sun is on that: none at night, next to none in the rain.
        if (!veg) {
            const float wall = saturate(1.0 - abs(Ngeom.z) * 1.6);
            lit += base * gSunColor * (0.14 * wall * (1.0 - saturate(ndl * sh * 3.0)) * (1.0 - saturate(gNightBlend * 2.0)) * shapeAt.g);
        }
    }
    // moonlight: a cool, faint light from high up at night (openOMSI lights the street with the moon as a
    // directional light of its own); without it the unlit streets were black
    if (gNightBlend > 0.001)
        lit += base * float3(0.12, 0.14, 0.19) * gNightBlend * (0.30 + 0.20 * saturate(N.z)) * ms.ao; // sky fill (the moon is the directional light, with shadows)
)"
    // [matl_envmap] (openOMSI / Omsi.exe environment stage): a sphere map looked up by the reflection in
    // the camera's frame (D3DTSS_TCI_SPHEREMAP) and laid over the lit texture (D3DTOP_LERP) by the
    // material's factor times the light the object stands in - glass and paint mirror the sky by day
    // and fade out at night; the alpha stays as it was (a clear pane reflects as faintly as it shows).
R"(
    float liveK = 0.0; // live reflections: laid over after the tone map (their picture is a finished one)
    float3 liveRgb = float3(0.0, 0.0, 0.0);
    float liveTint = 0.0; // how much a pane darkens what is behind it
    if (gEnvStrength > 0.001 && gMaterialMode < 4.5) {
        const float3 fwd = normalize(gCamForward.xyz);
        float3 rgt = cross(fwd, float3(0.0, 0.0, 1.0));
        rgt = dot(rgt, rgt) > 1e-6 ? normalize(rgt) : float3(1.0, 0.0, 0.0);
        const float3 upv = cross(rgt, fwd);
        const float3 e = normalize(pin.worldPos - gCamPos.xyz);
        const float3 r = reflect(e, mapBits != 0 ? N : normalize(Ngeom));
        const float3 rv = float3(dot(r, rgt), dot(r, upv), -dot(r, fwd));
        const float m = 2.0 * sqrt(rv.x * rv.x + rv.y * rv.y + (rv.z + 1.0) * (rv.z + 1.0));
        const float2 envUV = float2(rv.x / max(m, 1e-4) + 0.5, -rv.y / max(m, 1e-4) + 0.5);
        const int envBits = (int)(gOpacityMapOn + 0.5);
        const bool env_masked = (envBits & (32 | 32768)) != 0;
        const bool env_veh = (envBits & 8388608) != 0; // (another vehicle: surface_hlsl.inc)
        VehEnv ve = (VehEnv)0;
        if (env_veh) ve = VehicleEnv(normalize(Ngeom), normalize(pin.normal), e, albedo, reflMask, env_masked);
        float3 env = gEnvmap.SampleBias(gSamplerClamp, envUV, ve.spread * 130.0).rgb;
        if (mapBits != 0) { // (a rough surface mirrors a blurred picture)
            float ew, eh, el;
            gEnvmap.GetDimensions(0, ew, eh, el);
            env = gEnvmap.SampleLevel(gSamplerClamp, envUV, ms.rough * max(el - 2.0, 0.0)).rgb;
        }
)"
        // (with a [matl_transmap] / [matl_envmap_mask] the stage blends by the texture's alpha times the
        //  light alone - D3DTOP_BLENDCURRENTALPHA; without, by the material's factor. Unmasked, 3_ggr_7's
        //  walls mirrored the sky wall to wall: chrome)
R"(
        const float daylight = saturate(gAmbientScale + 0.05);
)"
        // Paint that says nothing about how much it mirrors - [matl_envmap] ... 1 (or 10) with no mask, the
        // stock car bodies, or a mask read from a texture with no alpha channel (a 24-bit repaint samples 255
        // everywhere: the MAN EN92's .bmp schemes) - is a clear coat, as openOMSI shades it: a lacquer's 4 %
        // rising towards grazing (Schlick), not the factor's whole sphere map (every car a chrome mirror).
        // Authored masks (the EN92's own 15 / 74 of 255), factors under 1 (panes, dashboards, building
        // windows) and blended glass keep Omsi.exe's blend.
R"(
        const bool env_glass = gAlphaMode > 1.5 && gAlphaMode < 2.5;
        const bool env_unsaid = !env_glass && (env_masked ? reflMask > 0.998 : gEnvStrength > 0.99);
        float k = env_masked ? saturate(reflMask) * daylight : saturate(gEnvStrength) * daylight;
        if (env_unsaid) {
            const float nv = saturate(abs(dot(normalize(Ngeom), -e)));
            const float f = 1.0 - nv;
            k = min(0.04 + 0.96 * f * f * f * f * f, 0.45) * daylight;
        }
        if (env_veh) {
            k = ve.k;
            const float3 Ls = normalize(gSunDir);
            const float gl = pow(saturate(dot(normalize(Ngeom), normalize(Ls - e))), 140.0);
            lit += gSunColor * (gl * 0.5 * ve.coat * sunSh * saturate(dot(normalize(Ngeom), Ls) * 4.0));
        }
        [branch] if (gMirCfg2.z > 0.001) {
            const float eyeM = length(pin.worldPos - gCamPos.xyz);
            const float nearW = saturate(1.6 - eyeM / 60.0); // (taken from the camera: far off it is not what is there)
            const float fg = 1.0 - saturate(abs(dot(normalize(Ngeom), -e)));
            const float f5 = fg * fg * fg * fg * fg;
            // (a pane seen from its outer side: dark behind, the street and the sky plainly on it)
            const float outer = env_glass ? saturate(dot(normalize(pin.normal), -e) * 6.0) : 0.0;
            float lk = env_glass ? lerp(0.06, 0.25, outer) + 0.75 * fg * fg * fg * lerp(0.3, 1.0, outer)
                     : env_unsaid ? 0.07 + 0.70 * f5
                     : env_masked ? saturate(reflMask) * (0.75 + 0.25 * f5)
                                  : saturate(gEnvStrength) * 0.8 + 0.4 * f5;
            // (seen from the driver's seat its own panes stay clear)
            if (env_glass && (((int)(gOpacityMapOn + 0.5)) & 262144) != 0) lk *= saturate((eyeM - 2.0) / 3.0);
            liveTint = outer * 0.55 * nearW * ((((int)(gOpacityMapOn + 0.5)) & 262144) != 0 ? saturate((eyeM - 2.0) / 3.0) : 1.0);
            liveK = saturate(lk * gMirCfg2.z) * nearW;
            if (env_veh) {
                liveTint = ve.tint * nearW;
                liveK = ve.live * nearW;
            }
            [branch] if (liveK > 0.004) liveRgb = LiveEnv(pin.worldPos, r, env_veh ? ve.spread : env_unsaid ? 0.008 : env_masked ? 0.004 : 0.0);
            k *= 1.0 - nearW;
        }
        lit = lerp(lit, env, k);
    }
)"
R"(
    // Rain (Graficos > Calle mojada): road textures (wet_ok, flag bit 2^19) get dark and glossy on their flat
    // parts - the street and the sky by Fresnel, the sun and the street lamps as streaks - openOMSI-like.
    // gSunPad = wetness. The mirror itself is laid over after the tone map (its picture is a finished one).
    const float wetv = saturate(gSunPad);
    float wetW = 0.0, wetFoot = 0.0, wetCone = 0.0; // how much it mirrors, metres a pixel covers, blur (rad)
    float3 wetR = float3(0.0, 0.0, 1.0), wetSpec = float3(0.0, 0.0, 0.0);
    if (wetv > 0.001 && gMaterialMode < 0.5 && ((((int)(gOpacityMapOn + 0.5)) >> 19) & 1) != 0) {
        const float3 Nw = normalize(Ngeom);
        float wgt = wetv * saturate((Nw.z - 0.55) / 0.35);
        if (wgt > 0.001) {
            const float3 toEye = gCamPos.xyz - pin.worldPos;
            const float eyeD = max(length(toEye), 0.01);
            const float3 ev = -toEye / eyeD;
            // (a sloping road mirrors along its slope; the bent normals of a kerb count as flat)
            float3 Nr = normalize(lerp(float3(0.0, 0.0, 1.0), Nw, saturate((Nw.z - 0.9) / 0.08)));
            const StreetWet stw = StreetWater(pin.worldPos, eyeD * gMirCfg2.y / max(-dot(ev, Nr), 0.02));
            const float stp = smoothstep(0.0006, 0.0040, stw.depth) * stw.on; // water that stands or runs here
            Nr = normalize(lerp(Nr, float3(-stw.slope, 1.0), stp * stw.even));
            wgt *= 1.0 - 0.9 * stw.roof * stw.on; // (in a tunnel the road stays dry)
            const float3 rw = reflect(ev, Nr);
            const float nvw = saturate(-dot(ev, Nr));
            const float fw = 1.0 - nvw;
            wetFoot = eyeD * gMirCfg2.y / max(nvw, 0.02);
            float3 spec = float3(0.0, 0.0, 0.0);
            const float3 Ls = normalize(gSunDir);
            spec += gSunColor * pow(saturate(dot(rw, Ls)), 220.0) * 3.0 * saturate(Ls.z * 4.0) * (1.0 - saturate(frac(gMirCfg2.w) * 2.5)); // (no sun to see through a cloud deck)
            const int nl = (int)(gLightCount + 0.5);
            [loop] for (int li = 0; li < nl && li < 4; ++li) {
                const float3 tl = gLightPosRange[li].xyz - pin.worldPos;
                const float dl = length(tl);
                const float rg = max(gLightPosRange[li].w, 1.0);
                const float at = saturate(1.0 - dl / (rg * 2.5));
                spec += gLightColorInt[li].rgb * gLightColorInt[li].w * pow(saturate(dot(rw, tl / max(dl, 1e-3))), 40.0) * at * 1.5;
            }
            // standing water: it fills the hollows of the road from the deepest up, so a puddle grows with the rain and has
            // a shore; the asphalt round it is only damp - rough, it mirrors little but at a grazing look. Both by Fresnel
            // (water, 2 % seen straight on): looking down one sees the road, far ahead the street stands on its head.
            // (each octave fades to its mean before its cells get smaller than a pixel: no shimmer far away)
            const float2 pxy = pin.worldPos.xy;
            const float hollow = lerp(WetNoise(pxy * 0.11 + 7.3), 0.5, saturate(wetFoot * 0.11 - 0.25)) * 0.50 +
                                 lerp(WetNoise(pxy * 0.43), 0.5, saturate(wetFoot * 0.43 - 0.25)) * 0.32 +
                                 lerp(WetNoise(pxy * 1.9 + 3.1), 0.5, saturate(wetFoot * 1.9 - 0.25)) * 0.18;
            const float pdeep = (hollow - lerp(0.84, 0.61, saturate(wetv * 1.3 - 0.25))) * saturate((Nw.z - 0.985) / 0.012);
            // (where the water itself is known the puddle is where it lies, not where the noise has one)
            const float pud = lerp(smoothstep(0.0, 0.035 + min(0.06 * wetFoot, 0.12), pdeep), stp, stw.on);
            float2 rip = float2(0.0, 0.0);
            const float rain = gMirCfg2.x, ripK = rain * pud * saturate(1.3 - wetFoot * 22.0);
            [branch] if (ripK > 0.003)
                rip = (RainRings(pxy * 7.0, rain) + RainRings(pxy * 4.3 + 17.7, rain) * 1.3 +
                       (float2(WetNoise(pxy * 6.0 + gTime * 1.3), WetNoise(pxy.yx * 6.0 - gTime * 1.1)) - 0.5) * 0.25) * ripK * 0.055;
            [branch] if (stp > 0.01 && wetFoot < 0.25) rip += StreetFlow(pin.worldPos.xy, stw.slope, stw.depth, gTime) * 0.10 * stp * saturate(1.25 - wetFoot * 5.0);
            lit = lerp(lit, float3(0.40, 0.42, 0.43) * (0.12 + 0.88 * saturate(gAmbientScale)), saturate(stw.foam * 0.5) * stw.on * wgt);
            wetR = normalize(rw + float3(rip, 0.0));
            wetCone = lerp(0.06, 0.004 + 0.016 * rain, pud);
            const float f5 = fw * fw * fw * fw * fw;
            wetW = wgt * lerp(0.03 + 0.08 * fw * fw + 0.55 * f5, 0.04 + 0.95 * f5 + 0.20 * fw * fw, pud);
            wetSpec = spec * wgt * lerp(0.55, 1.0, pud);
            lit *= 1.0 - wgt * lerp(0.42, 0.55, pud); // (wet stone is darker, more so under water)
        }
    }
    float fogAmt = 0.0;
    float3 fogRgb = 0.0;
    {
        float dist = length(pin.worldPos - gCamPos.xyz);
        // w = fog amount + 10 x the drawn radius (m): past half of it things fade into the horizon, seen
        // sideways only (looking down at the ground from high up stays clear)
        const float fogR = floor(gCamForward.w * 0.1), fogS = gCamForward.w - fogR * 10.0;
        fogAmt = saturate(1.0 - exp(-1.1e-6 * fogS * dist * dist));
        float3 viewDir = normalize(pin.worldPos - gCamPos.xyz);
        if (fogR > 1.0) {
            const float fe = saturate((dist / fogR - 0.5) * 2.0);
            fogAmt = max(fogAmt, fe * fe * (3.0 - 2.0 * fe) * (1.0 - smoothstep(0.12, 0.42, abs(viewDir.z))) * 0.97);
        }
#ifdef SIMPLE_PS
        fogRgb = float3(gCascadeSplits.w, gShadowBias.xy); // (no glow round the sun in the haze, no grain)
#else
        const float sunAmount = pow(saturate(dot(viewDir, normalize(gSunDir))), 8.0);
        fogRgb = saturate(float3(gCascadeSplits.w, gShadowBias.xy) * lerp(float3(1.0, 1.0, 1.0), float3(1.25, 1.1, 0.9), sunAmount));
        lit += (IgnNoise(pin.pos.xy) - 0.5) * (1.0 / 255.0);
#endif
        [branch] if (fogAmt > 0.004) fogRgb = HazeSky(viewDir, fogRgb);
    }
    // OMSI night map (matl_nightmap -> t4 for non-PBR batches, gOpacityMapOn bit 4). Emissive, fades in at night.
    if (((((int)(gOpacityMapOn + 0.5)) & 4) != 0) && gMaterialMode < 4.5) {
#ifdef SIMPLE_PS
        const float3 nm = nightTex;
#else
        const float3 nm = gNormalMap.Sample(gSampler, uv).rgb;
#endif
        if ((((int)(gOpacityMapOn + 0.5)) & 16) != 0) {
            // [matl_lightmap]: D3DTOP_ADDSMOOTH on the light, then x texture - glows in the dark
            const float v = saturate(gAmbientScale);
            // (a lightmap with a variable - a vehicle's lamps - shines as the variable says: the flags carry its
            //  value as (q - 1) / 255 above 64)
            const int lq = (((int)(gOpacityMapOn + 0.5)) >> 6) & 511; // (bits 6-14; bit 15 = transmap)
            const float lk = lq > 0 ? saturate((lq - 1) / 255.0) * (1.0 - 0.6 * v) : (1.0 - v);
            lit += albedo.rgb * nm * lk * 1.6;
        } else if ((((int)(gOpacityMapOn + 0.5)) & 65536) != 0) {
            // a [matl_item] night map, its variable on: glows whatever the daylight (openOMSI 09_vanilla:
            // warning lamps, lit displays, the saloon lights by day as well)
            lit += nm * 1.6;
        } else {
            // (the pane keeps some of its own picture over the room: dirt, reflections painted on it)
            lit = lerp(lit, lit * 0.25 + room.day + room.sun * sunSh, room.k * 0.85);
            [branch] if (room.k > 0.0) { // and mirrors a little of the sky, more so seen aslant
                const float3 ev = normalize(pin.rel), pn = normalize(pin.normal);
                const float fz = pow(1.0 - saturate(abs(dot(pn, ev))), 4.0);
                lit += lerp(float3(0.70, 0.78, 0.86), float3(0.24, 0.42, 0.72), saturate(reflect(ev, pn).z * 1.6)) * (max(gAmbientScale - 0.08, 0.0) * room.k * (0.04 + 0.5 * fz));
            }
            lit += lerp(((((int)(gOpacityMapOn + 0.5)) & 156) == ROOM_SET && gMaterialMode < 0.5 && gAlphaMode < 1.5 ? room.nm : nm) * 1.6 * room.on, room.glow, room.k) * gNightBlend;
        }
    }
    // o3d material emissive: the texture shows at least at that level whatever the light (D3D9 clamps
    // emissive + lighting to 1 before the texture) - lit traffic light lenses, displays, lamps
    float3 emis_floor = float3(0.0, 0.0, 0.0);
    if (gDetailDistance > 0.5 && (gMaterialMode < 0.5 || (gMaterialMode > 3.5 && gMaterialMode < 4.5))) {
        const uint ep = (uint)gDetailDistance; // (a whole number: + 0.5 took 0xFFFFFF to 0x1000000, no glow at all)
        const float3 em = float3(ep & 255u, (ep >> 8) & 255u, (ep >> 16) & 255u) * (1.0 / 255.0);
        // (at the texture's own level, as D3D clamps emissive + light to 1: boosted, a lens glowed like a
        //  lamp by day and stood out flat from afar)
        emis_floor = albedo.rgb * em;
        // (a traffic light's housing: less of it at night, or it stood there like a lit sign)
        if (ep == 0xA8A8A9u) emis_floor *= 1.0 - 0.7 * gNightBlend;
    }
    lit *= 2.0; // +1 stop exposure before AgX
    lit = TonemapAgX(lit);
    // (after the tone map: OMSI's D3D9 shows an emissive lens at exactly its texture's colour, day and night;
    //  through AgX a red lens came out a dull brown-red, as if switched off)
    lit = max(lit, emis_floor);
    float liveA = -1.0;
    if (liveK > 0.001) { // (a clear pane mirrors as much as a dark one: the mirrored part covers what is behind it)
        float la = gAlphaMode > 1.5 ? saturate(albedo.a) : 1.0;
        const float lt = la + (1.0 - la) * liveTint;
        lit *= la / max(lt, 0.001);
        la = lt;
        liveA = la * (1.0 - liveK) + liveK;
        lit = (lit * la * (1.0 - liveK) + liveRgb * liveK) / max(liveA, 0.001);
    }
    [branch] if (wetW > 0.001) {
        // (always the same weight: where nothing is found, or there is no picture yet, the sky's colour stands in)
        const float3 skyc = float3(gCascadeSplits.w, gShadowBias.xy) * (1.0 - 0.12 * saturate(wetR.z * 1.5));
        const float4 mir = WetMirror(pin.worldPos, wetR, wetFoot, wetCone);
        lit = lerp(lit, lerp(skyc, mir.rgb, mir.a) * 0.92, saturate(wetW));
        const float3 glint = TonemapAgX(wetSpec * 2.0) * (1.0 - 0.6 * mir.a);
        lit += glint * saturate(1.0 - lit);
    }
    // [matl_alpha] 2: blend with the texture's alpha (OMSI glass, rain overlays). gOpacity carries the
    // editor ghost opacity times [alphascale].
    lit = lerp(lit, fogRgb, fogAmt); // (after the tone map: the colour the sky has there)
    const float cov = liveA >= 0.0 ? liveA : gAlphaMode > 1.5 ? saturate(albedo.a) : 1.0;
    return float4(lit, cov * saturate(gOpacity));
}
)";

const char* kShaderSourceAlpha = R"(
cbuffer SceneCB : register(b0) {
    float4x4 gWorldViewProj;
};
cbuffer EnvCB : register(b2) {
    float gEnvStrength;
    float gMaterialMode; // 0=normal, 1=shadow decal, 2=invert-color overlay (white PS)
    float gHighlightAmount;
    float gHighlightR;
    float gHighlightG;
    float gHighlightB;
    float gUvOffX;
    float gUvOffY;
    float gAlphaMode; // 0=none, 1=1-bit punch, 2=blend
    float gPointSample; // 1 = [useTextTexture] only (point, mip 0). Alpha-test uses aniso mips.
    float gOpacity; // 0..1 per-chunk opacity (editor)
    // OMSI-style dynamic lights (editor realtime approx of light_enh + maplight)
    float gAmbientScale; // 1=day, ~0.25 night
    float gLightCount;   // 0..4
    // BeamNG material params (root-constant indices 13..15; unused by the OMSI modes).
    float gAlphaRef;        // alphaRef / 255 -> alpha-test discard threshold (default 0.5)
    float gOpacityMapOn;    // 1 = opacityMap bound at t7 (mask in alpha and/or luminance)
    float gDetailDistance;  // BeamNG detailDistances far edge in metres (0 = 80 m legacy)
    float4 gLightPosRange[4];  // xyz world, w = range (full until range, then 1/d^2)
    float4 gLightColorInt[4];  // rgb, w = intensity
    float3 gSunDir;
    float gSunShadowEnable;
    float3 gSunColor;
    float gSunPad;
};
Texture2D gAlbedo : register(t0);
Texture2D gEnvmap : register(t1);
// BeamNG materials (gMaterialMode 5): normal / detail / detail-normal maps (second range of the same table).
Texture2D gNormalMap : register(t4);
Texture2D gDetailMap : register(t5);
Texture2D gDetailNormal : register(t6);
Texture2D gOpacityMap : register(t7); // BeamNG opacityMap (mask in alpha and/or luminance)
Texture2DArray gShadowMap : register(t3);
Texture2D gMirror : register(t8);         // wet-road mirror: the last drawn scene, half size, with mips (wet_mirror.cpp)
Texture2D<float> gMirrorZ : register(t9); // its depth in metres
Texture2D gLiveEnv : register(t10);       // live reflections: six sides round the camera, 3 x 2 (gMirCfg2.z = how much)
SamplerState gSampler : register(s0);
SamplerState gSamplerPoint : register(s1);
SamplerState gSamplerClamp : register(s2);
SamplerComparisonState gShadowSampler : register(s3);
cbuffer ShadowCB : register(b3) {
    float4x4 gLightVP[3];
    float4 gCascadeSplits;
    float4 gCamPos;
    float4 gShadowBias;
    float4 gCamForward;
    float4 gEnvExtra;      // x = night blend, y/z = wind m/s world XY, w = time s (written per frame)
    float4 gXLightInfo;    // x = scenery light count, yz = light grid origin (world XY), w = grid cell (m)
    float4 gXLight[1024];  // 512 lights: (xyz, core m), (rgb x intensity, cut-off m)
    uint4 gXCell[576];     // 48 x 48 world grid cells, 4 per entry: (index offset << 10) | light count
    uint4 gXIdx[2457];     // the cells' light indices, 16 bit, 8 per entry
    float4 gBusBox[12];    // (byte 65200, kBusCbOffset) the driven bus's sections, 3 each (bus_brush_hlsl.inc)
    float4 gOwnBus[3];     // (byte 65392, kMirCbOffset) the player's vehicle as a box: centre, w = there is one; half across, along, up; its direction xy
    float4x4 gMirVP;       // the view-projection gMirror was drawn with
    float4 gMirCfg;        // xy = its size, z = its pixels per radian, w = its mips (0 = there is none)
    float4 gMirCfg2;       // x = rain falling 0..1 (ripples), y = radians a pixel of the scene covers, z = live reflections, w = fuller trees + 0.4 x how much the clouds hide the sun (ends at 64 KB)
};
#define gNightBlend gEnvExtra.x
#define gWindX gEnvExtra.y
#define gWindY gEnvExtra.z
#define gTime gEnvExtra.w
struct VSIn {
    float3 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};
struct VSOut {
    float4 pos : SV_POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float3 worldPos : TEXCOORD2;
    float viewZ : TEXCOORD3;
    float3 rel : TEXCOORD4; // from the eye: its derivatives stay exact kilometres away from the map's origin
};
struct InstanceData {
    float4x4 wvp;
    float4x4 world;
};
StructuredBuffer<InstanceData> gInstance : register(t2);
// Interleaved gradient noise (Jimenez) — breaks fog / tonemap banding at distance.
float WetNoise(float2 p) {
    const float2 i = floor(p), f = frac(p);
    const float2 u = f * f * (3.0 - 2.0 * f);
    const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
    const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
    const float d = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}
)"
// The wet road's mirror. gMirror is the last fully drawn scene (taken before the rain and the interface are drawn
// over it) and gMirrorZ its depth; both are read with the camera THEY were drawn with, so what is mirrored does not
// slide or jump while the view moves. The mirrored ray is followed through that depth to the thing it meets.
R"(
// Rings where the drops hit standing water (openOMSI puddle_common.wgsl): the bump along the water.
float2 RainRings(float2 xy, float rain) {
    const float2 cell = floor(xy), local = frac(xy) - 0.5;
    const float seed = frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453);
    const float phase = frac(gTime * (0.8 + seed * 0.9) + seed * 13.0);
    const float ring = abs(length(local) - phase * 0.45);
    const float hit = step(1.0 - clamp(0.25 + 0.6 * rain, 0.0, 0.9), frac(seed * 31.7 + floor(gTime * (0.8 + seed * 0.9) + seed * 13.0) * 0.618));
    return normalize(local + float2(1e-5, 0.0)) * ((1.0 - smoothstep(0.0, 0.07, ring)) * (1.0 - phase) * rain * hit);
}
float3 MirrorTap(float2 uv, float spread) { // spread: how many of its pixels the reflection is blurred over
    const float lod = clamp(log2(max(spread, 1.0)), 0.0, gMirCfg.w - 1.0);
    const float dy = 0.9 * exp2(lod) / gMirCfg.y; // (wet asphalt smears what it mirrors up and down)
    return gMirror.SampleLevel(gSamplerClamp, uv, lod).rgb * 0.5 +
           gMirror.SampleLevel(gSamplerClamp, uv + float2(0.0, dy), lod).rgb * 0.25 +
           gMirror.SampleLevel(gSamplerClamp, uv - float2(0.0, dy), lod).rgb * 0.25;
}
)"
// The live picture: six sides round the camera, 3 x 2; its alpha = how far off what is shown is (log2 m / 10), and under
// the sides a row of texels with the place each side was taken from (the floats' bytes).
R"(
int LiveFace(float3 r) {
    const float3 a = abs(r);
    if (a.z >= a.x && a.z >= a.y) return r.z >= 0.0 ? 4 : 5;
    if (a.x >= a.y) return r.x >= 0.0 ? 0 : 1;
    return r.y >= 0.0 ? 2 : 3;
}
float3 LiveEye(int f, int px) {
    float3 e;
    [unroll] for (int k = 0; k < 3; ++k) {
        const uint4 b = (uint4)(gLiveEnv.Load(int3(f * 3 + k, px * 2, 0)) * 255.0 + 0.5);
        e[k] = asfloat(b.x | (b.y << 8) | (b.z << 16) | (b.w << 24));
    }
    return e;
}
float2 LiveUv(int f, float3 r, out float d) {
    const float s = (f & 1) != 0 ? -1.0 : 1.0;
    const float3 F = f >= 4 ? float3(0.0, 0.0, s) : f >= 2 ? float3(0.0, s, 0.0) : float3(s, 0.0, 0.0);
    const float3 U = f >= 4 ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
    d = max(dot(r, F), 1e-4);
    return float2(f % 3, f / 3) + clamp(0.5 + 0.485 * float2(dot(r, cross(F, U)) / d, -dot(r, U) / d), 0.003, 0.997);
}
float3 LiveTap(float3 v, int f, float2 dim) {
    float d;
    return gLiveEnv.SampleLevel(gSamplerClamp, LiveUv(f, v, d) * (dim.x / 3.0) / dim, 0.0).rgb;
}
// how far behind what the picture shows there the point is (m along that side's axis; below 0: in front, in the open)
float LiveBehind(float3 X, int px, float2 dim, inout int fe, inout float3 eye) {
    const int f = LiveFace(X - eye);
    if (f != fe) { eye = LiveEye(f, px); fe = f; }
    float d;
    const float2 tc = LiveUv(f, X - eye, d) * (float)px / dim;
    // (the mean of four places: leaves are full of holes, one ray hit and the next went through)
    const float2 o = 2.0 / dim;
    const float a = gLiveEnv.SampleLevel(gSamplerClamp, tc + float2(o.x, o.y * 0.5), 0.0).a + gLiveEnv.SampleLevel(gSamplerClamp, tc + float2(-o.x * 0.5, o.y), 0.0).a +
                    gLiveEnv.SampleLevel(gSamplerClamp, tc - float2(o.x, o.y * 0.5), 0.0).a + gLiveEnv.SampleLevel(gSamplerClamp, tc + float2(o.x * 0.5, -o.y), 0.0).a;
    return d - exp2(a * 2.5);
}
// What a surface at P mirrors along r: the point of the scene the ray meets, looked for in the picture's distances.
float3 LiveEnv(float3 P, float3 r, float spread) { // spread: how rough the surface is (rad)
    float2 dim;
    gLiveEnv.GetDimensions(dim.x, dim.y);
    const int px = (int)(dim.x / 3.0 + 0.5);
    // Step by step; where the ray goes from the open to behind something the place is halved in on: there it meets a
    // surface, or it only passed behind a post or a tree, and goes on.
    int fe = -1;
    float3 eye = gCamPos.xyz;
    float t = 900.0, t0 = 0.0, t1 = 0.4;
    bool open_ = true;
    [loop] for (int n = 0; n < 24; ++n) {
        const float b1 = LiveBehind(P + r * t1, px, dim, fe, eye);
        if (b1 > 0.0 && open_) {
            float lo = t0, hi = t1, gap = b1;
            [loop] for (int k = 0; k < 7; ++k) {
                const float m = 0.5 * (lo + hi);
                const float bm = LiveBehind(P + r * m, px, dim, fe, eye);
                if (bm > 0.0) { hi = m; gap = bm; } else lo = m;
            }
            if (gap < 2.0 + 0.2 * hi) { t = 0.5 * (lo + hi); break; }
        }
        open_ = b1 <= 0.0;
        t0 = t1;
        t1 = t1 * 1.34 + 0.1;
    }
    float3 v = P + r * t - gCamPos.xyz;
    int f = LiveFace(v);
    v = P + r * t - LiveEye(f, px);
    f = LiveFace(v);
    if (spread < 0.001) return LiveTap(v, f, dim);
    const float3 a = normalize(cross(v, abs(r.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0))) * spread * length(v);
    const float3 b = cross(normalize(v), a);
    float3 c = LiveTap(v, f, dim) * 0.28 + (LiveTap(v + a, LiveFace(v + a), dim) + LiveTap(v - a, LiveFace(v - a), dim) +
                                            LiveTap(v + b, LiveFace(v + b), dim) + LiveTap(v - b, LiveFace(v - b), dim)) * 0.18;
    [branch] if (spread > 0.010) { // (lacquer: a wider blur, in two rings)
        const float3 g = (a + b) * 0.36, h = (a - b) * 0.36;
        c = c * 0.45 + (LiveTap(v + g, LiveFace(v + g), dim) + LiveTap(v - g, LiveFace(v - g), dim) +
                        LiveTap(v + h, LiveFace(v + h), dim) + LiveTap(v - h, LiveFace(v - h), dim)) * 0.1375;
    }
    return c;
}
float2 MirrorUv(float4 c) { return float2(0.5 + 0.5 * c.x / c.w, 0.5 - 0.5 * c.y / c.w); }
float MirrorZ(float2 uv) { return gMirrorZ.Load(int3(uv * gMirCfg.xy, 0)); }
)"
// How surely a ray at depth w meets what is drawn at uv: 1 on its face, softly 0 where the ray passes behind it and
// towards its outline (yes or no there drew the mirror's edges as stairs that crawled with the view).
R"(
float MirrorHit(float2 uv, float w, float s) {
    const float2 f = uv * gMirCfg.xy - 0.5;
    const int2 lim = (int2)gMirCfg.xy - 1;
    const int2 p0 = clamp((int2)floor(f), int2(0, 0), lim), p1 = min(p0 + 1, lim);
    const float2 t = saturate(f - floor(f));
    const float4 z = float4(gMirrorZ.Load(int3(p0, 0)), gMirrorZ.Load(int3(p1.x, p0.y, 0)),
                            gMirrorZ.Load(int3(p0.x, p1.y, 0)), gMirrorZ.Load(int3(p1, 0)));
    const float4 gap = w - z;
    const float4 on = saturate(1.0 - (gap - (0.4 + 0.05 * s)) / (2.0 + 0.25 * s)) * saturate(1.0 + gap / (0.4 + 0.06 * w));
    const float2 row = lerp(on.xz, on.yw, t.x);
    return saturate(2.0 * lerp(row.x, row.y, t.y) - 1.0);
}
// 1 inside the picture, softly 0 at its border (at the bottom only just: the road before the eye mirrors from there)
float MirrorEdge(float2 uv) {
    const float e = saturate(min(min(uv.x, 1.0 - uv.x) * 8.0, min(uv.y * 8.0, (1.0 - uv.y) * 40.0)));
    return e * e * (3.0 - 2.0 * e);
}
// foot: metres of road a pixel covers along the view; cone: how wide the surface spreads the reflection.
// rgb = what is mirrored, a = how sure (0 = nothing found: the caller shows the sky's colour).
float4 WetMirror(float3 P, float3 R, float foot, float cone) {
    float3 col = float3(0.0, 0.0, 0.0);
    float a = 0.0;
    float2 seenUv = float2(-1.0, -1.0); // where the ray was last in the open
    [branch] if (gMirCfg.w > 0.5) {
        const float4 c0 = mul(float4(P, 1.0), gMirVP);
        const float4 cd = mul(float4(R, 0.0), gMirVP);
        const float blur = cone * gMirCfg.z;
        float lo = 2.0 * foot; // (closer than that the road's own pixels look like something in the way)
        float s = lo * 1.18 + 0.15;
        bool behind = false;
        [loop] for (int k = 0; k < 32; ++k) {
            const float4 c = c0 + cd * s;
            if (c.w < 0.1) break;
            const float2 uv = MirrorUv(c);
            if (any(uv < 0.0) || any(uv > 1.0)) break;
            const bool inside = c.w > MirrorZ(uv);
            // it went behind something: found where, and laid over what was met before by how sure it is. Not (quite)
            // sure: the ray goes on, to what stands further back
            [branch] if (inside && !behind) {
                float l = lo, h = s;
                float4 ch = c;
                float2 uh = uv;
                [loop] for (int b = 0; b < 5; ++b) {
                    const float m = 0.5 * (l + h);
                    const float4 cm = c0 + cd * m;
                    const float2 um = MirrorUv(cm);
                    if (cm.w > MirrorZ(um)) {
                        h = m;
                        ch = cm;
                        uh = um;
                    } else {
                        l = m;
                    }
                }
                const float hw = (1.0 - a) * MirrorHit(uh, ch.w, h) * MirrorEdge(uh);
                [branch] if (hw > 0.004) {
                    col += MirrorTap(uh, blur * h / ch.w) * hw;
                    a += hw;
                }
                if (a > 0.98) break;
            }
            behind = inside;
            if (!inside) seenUv = uv;
            lo = s;
            s = s * 1.18 + 0.15;
        }
        col /= max(a, 1e-3);
        // nothing on the way: what lies far off in that direction - the sky, hills, the end of the street
        [branch] if (a < 0.99 && cd.w > 0.02) {
            const float2 ui = MirrorUv(cd);
            if (all(ui > 0.0) && all(ui < 1.0)) {
                const float fa = saturate((MirrorZ(ui) - 40.0) / 80.0) * MirrorEdge(ui) * (1.0 - a);
                col = (col * a + MirrorTap(ui, blur) * fa) / max(a + fa, 1e-3);
                a += fa;
            }
        }
    }
    // the player's vehicle, as a box: its picture where the ray meets its side and the scene shows that side, dark where
    // it does not (its underside) - the search through the depth lost it there and the sky shone under the bus
    [branch] if (a < 0.98 && gOwnBus[0].w > 0.5) {
        const float2 fw = gOwnBus[2].xy, o2 = P.xy - gOwnBus[0].xy;
        const float3 o = float3(dot(o2, float2(fw.y, -fw.x)), dot(o2, fw), P.z - gOwnBus[0].z);
        float3 dl = float3(dot(R.xy, float2(fw.y, -fw.x)), dot(R.xy, fw), R.z);
        dl = float3(abs(dl.x) < 1e-5 ? 1e-5 : dl.x, abs(dl.y) < 1e-5 ? 1e-5 : dl.y, abs(dl.z) < 1e-5 ? 1e-5 : dl.z);
        const float3 t0 = (-gOwnBus[1].xyz - o) / dl, t1 = (gOwnBus[1].xyz - o) / dl;
        const float3 tn = min(t0, t1), tx = max(t0, t1);
        const float tin = max(max(tn.x, tn.y), max(tn.z, 0.0)), tout = min(tx.x, min(tx.y, tx.z));
        [branch] if (tout > tin) {
            float3 bc = float3(gCascadeSplits.w, gShadowBias.xy) * 0.10;
            const float4 ch = mul(float4(P + R * tin, 1.0), gMirVP);
            if (tin > 0.01 && ch.w > 0.1 && gMirCfg.w > 0.5) {
                const float2 uh = MirrorUv(ch);
                const float near = 1.0 - saturate((abs(ch.w - MirrorZ(saturate(uh))) - 0.35) / 0.5);
                bc = lerp(bc, MirrorTap(uh, cone * gMirCfg.z * tin / ch.w), near * MirrorEdge(uh));
            }
            col = col * a + bc * (1.0 - a);
            a = 1.0;
        }
    }
    // Lost behind something or over the picture's edge: a soft piece of what it last passed. (The sky's colour stood in:
    // bright rags with hard edges between the mirrored trees and cars.)
    [branch] if (a < 0.99 && seenUv.x >= 0.0) {
        col = col * a + MirrorTap(seenUv, 14.0) * (1.0 - a);
        a = 1.0;
    }
    return float4(col, a);
}
)"
#include "gfx/dx12/o3d/street_water_hlsl.inc"
R"(
float IgnNoise(float2 p) {
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}
// Compact AgX-ish tonemap (split from lighting): soft shoulder, no ACES wash.
float3 TonemapAgX(float3 c) {
    c = max(c, 0.0);
    float3 x = c / (1.0 + c * 0.85);
    x = saturate(x);
    return x * x * (3.0 - 2.0 * x);
}
float SampleShadowCascade(float3 worldPos, float3 N, int ci) {
    // normal offset grows with the cascade's texel (the far ones cover 10x the ground per texel)
    // slope-scaled normal offset: only as much as the surface turns from the sun (1 - N.L) - a flat
    // pavement under a high sun needs none, and a fixed lift moved the pole's shadow off its foot
    // Normal-offset shadows (Holbert): the offset is one texel of THIS cascade (its world size read off the
    // light matrix: x scale = 1/radius), times how far the surface turns from the sun - a flat pavement
    // under a high sun needs almost none. A fixed factor per cascade pushed far shadows a hand off the feet.
    const float ndl_s = saturate(dot(normalize(N), normalize(gSunDir)));
    const float3 xs = float3(gLightVP[ci][0][0], gLightVP[ci][1][0], gLightVP[ci][2][0]);
    const float3 zs = float3(gLightVP[ci][0][2], gLightVP[ci][1][2], gLightVP[ci][2][2]);
    const float texel_w = 2.0 * gShadowBias.z / max(length(xs), 1e-6);
    float3 offsetPos = worldPos + N * texel_w * (0.25 + 1.25 * (1.0 - ndl_s));
    float4 lp = mul(float4(offsetPos, 1.0), gLightVP[ci]);
    float3 ndc = lp.xyz / max(lp.w, 1e-5);
    float2 uv = float2(ndc.x * 0.5 + 0.5, -ndc.y * 0.5 + 0.5);
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) return 1.0;
    // depth bias in metres along the light (z scale = 1 / depth range): 1.5 cm in every cascade
    float depth = ndc.z - 0.015 * length(zs);
    float dx = gShadowBias.z;
#ifdef PCF_TAPS9
    float sh = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sh += gShadowMap.SampleCmpLevelZero(gShadowSampler, float3(uv + float2(x, y) * dx, (float)ci), depth);
    return sh / 9.0;
#else
    // The same 3x3 bilinear taps (4x4 texels, weights 1-f 1 1 f on each axis) read with 4 gathers instead of 9.
    const float2 st = uv / dx - 0.5;
    const float2 bs = floor(st);
    const float2 f1 = st - bs;
    const float2 f0 = 1.0 - f1;
    const float2 c0 = bs * dx;         // texel corners: the middle of each 2x2 quad
    const float2 c1 = (bs + 2.0) * dx;
    const float ca = (float)ci;
    // (gather order, u then v: x = 0 1, y = 1 1, z = 1 0, w = 0 0)
    const float4 q00 = gShadowMap.GatherCmp(gShadowSampler, float3(c0.x, c0.y, ca), depth);
    const float4 q10 = gShadowMap.GatherCmp(gShadowSampler, float3(c1.x, c0.y, ca), depth);
    const float4 q01 = gShadowMap.GatherCmp(gShadowSampler, float3(c0.x, c1.y, ca), depth);
    const float4 q11 = gShadowMap.GatherCmp(gShadowSampler, float3(c1.x, c1.y, ca), depth);
    const float sh = dot(q00, float4(f0.x, 1.0, f0.y, f0.x * f0.y)) + dot(q10, float4(1.0, f1.x, f1.x * f0.y, f0.y)) +
                     dot(q01, float4(f0.x * f1.y, f1.y, 1.0, f0.x)) + dot(q11, float4(f1.y, f1.x * f1.y, f1.x, 1.0));
    return sh / 9.0;
#endif
}
float SampleShadowCSM(float3 worldPos, float3 N, float viewZ) {
    if (gCamPos.w < 0.5 || gSunShadowEnable < 0.5) return 1.0;
    float farEdge = gCascadeSplits.z;
    if (viewZ > farEdge) return 1.0;
    int ci = 2;
    if (viewZ < gCascadeSplits.x) ci = 0;
    else if (viewZ < gCascadeSplits.y) ci = 1;
    float sh = SampleShadowCascade(worldPos, N, ci);
    // Soft blend into next cascade to hide seam swimming (texel snap already on matrices).
    if (ci < 2) {
        float edge = (ci == 0) ? gCascadeSplits.x : gCascadeSplits.y;
        float band = max(edge * 0.12, 1.5);
        float t = saturate((viewZ - (edge - band)) / band);
        if (t > 0.0) sh = lerp(sh, SampleShadowCascade(worldPos, N, ci + 1), t);
    }
    // Soft fade last ~15% of far cascade so shadows do not hard-cut at visual radius.
    float fadeStart = farEdge * 0.85;
    if (viewZ > fadeStart) {
        float fade = saturate((viewZ - fadeStart) / max(farEdge - fadeStart, 1e-3));
        sh = lerp(sh, 1.0, fade);
    }
    return sh;
}
// World direction -> the instance's local frame (row-vector world: local = world x inverse(M)).
float3 WorldToLocalDir(float3 wd, float4x4 W) {
    const float3 r0 = W[0].xyz, r1 = W[1].xyz, r2 = W[2].xyz;
    const float3 c0 = cross(r1, r2), c1 = cross(r2, r0), c2 = cross(r0, r1);
    const float det = dot(r0, c0);
    if (abs(det) < 1e-12) return wd;
    return float3(dot(wd, c0), dot(wd, c1), dot(wd, c2)) / det;
}
VSOut vs_main(VSIn vin, uint iid : SV_InstanceID) {
    VSOut o;
    InstanceData inst = gInstance[iid];
    float3 lp = vin.pos;
    // Vegetation wind sway (gOpacityMapOn bit 8 = tree billboard). mul(v,M) convention: row 0 / row 2 of
    // inst.world are the local X / Z axis images, so their lengths are width / height in metres.
    if ((((int)(gOpacityMapOn + 0.5)) & 8) != 0 && (gWindX * gWindX + gWindY * gWindY) > 1e-6) {
        const float wspd = sqrt(gWindX * gWindX + gWindY * gWindY);
        const float h = saturate(lp.z);                  // 0 at root, 1 at crown (unit billboard)
        const float ph = inst.world[3].x * 0.031 + inst.world[3].y * 0.017 + lp.x * 0.7 + lp.y * 0.4;
        const float gust = 0.65 + 0.35 * sin(gTime * 0.23 + inst.world[3].x * 0.011);
        const float sway = sin(gTime * 1.7 + ph) + 0.4 * sin(gTime * 3.9 + ph * 1.7);
        const float disp_m = 0.10 * wspd * gust * sway * h * h; // crown offset in m (~0.3-0.5 m in a gale)
        lp += WorldToLocalDir(float3(float2(gWindX, gWindY) / wspd * disp_m, 0.0), inst.world); // (down the wind, however the tree is turned)
    }
    o.pos = mul(float4(lp, 1.0f), inst.wvp);
    o.worldPos = mul(float4(lp, 1.0f), inst.world).xyz;
    o.normal = normalize(mul(vin.normal, (float3x3)inst.world));
    o.uv = vin.uv + float2(gUvOffX, gUvOffY);
    o.rel = o.worldPos - gCamPos.xyz;
    o.viewZ = max(0.0, dot(o.rel, gCamForward.xyz));
    return o;
}
)"
R"(
)"
R"(
// Relief out of the texture itself: its light and dark read as height (what a "normal map generator" does), so
// cobbles, bricks, joints and tiles catch the sun without any extra file. Two scales: the grain and the shapes.
float ReliefH(float2 uv, float lod) {
    return dot(gAlbedo.SampleLevel(gSampler, uv, lod).rgb, float3(0.30, 0.59, 0.11));
}
// (white paint on asphalt is no bar standing on it: nothing stands out more than a little over what lies around it)
float ReliefTop(float2 uv, float lod, float top) { return min(ReliefH(uv, lod), top); }
// Parallax occlusion: the picture slides with the view as if its light parts stood out (relief 5..7, near only).
float2 ParallaxUv(float2 uv, float3 N, float3 wp, float viewZ, float k) {
    const float2 dx = ddx(uv), dy = ddy(uv);
    const float fade = saturate((22.0 - viewZ) / 10.0);
    const float3 dp1 = ddx(wp), dp2 = ddy(wp);
    float2 outUv = uv;
    [branch] if (fade > 0.0) {
        const float3 r1 = cross(dp2, N), r2 = cross(N, dp1);
        const float det = dot(dp1, r1);
        const float3 V = normalize(gCamPos.xyz - wp);
        const float nv = max(abs(dot(N, V)), 0.25);
        // metres of slide per metre of depth -> texture coordinates
        const float2 slide = (abs(det) > 1e-12) ? (dx * dot(V, r1) + dy * dot(V, r2)) / det : float2(0.0, 0.0);
        const float2 total = clamp(slide / nv * (0.012 * k * fade * smoothstep(0.10, 0.45, abs(dot(N, V)))), -0.03, 0.03);
        float tw, th, tl;
        gAlbedo.GetDimensions(0, tw, th, tl);
        const float2 a = dx * float2(tw, th), b = dy * float2(tw, th);
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float mean = ReliefH(uv, lod + 5.0);
        float depth = 0.0, prevGap = 0.0;
        float2 p = uv;
        [loop] for (int i = 0; i <= 8; ++i) {
            depth = i / 8.0;
            p = uv - total * (depth - 0.5);
            const float d = saturate(0.5 - 1.6 * (ReliefTop(p, lod, mean + 0.02) - mean));
            const float gap = d - depth;
            if (gap <= 0.0) {
                const float t = i > 0 ? saturate(-gap / max(prevGap - gap, 1e-4)) : 0.0;
                p += total * (t / 8.0);
                break;
            }
            prevGap = gap;
        }
        outUv = p;
    }
    return outUv;
}
// That relief's own shadow (relief 5..7): from the point seen up towards the sun. 1 = the sun reaches it.
float ParallaxShadow(float2 uv, float2 dx, float2 dy, float3 dp1, float3 dp2, float3 N, float3 L, float viewZ, float k) {
    const float fade = saturate((22.0 - viewZ) / 10.0), nl = dot(N, L);
    float open_ = 1.0;
    [branch] if (fade > 0.0 && nl > 0.02) {
        const float3 r1 = cross(dp2, N), r2 = cross(N, dp1);
        const float det = dot(dp1, r1);
        const float2 slide = (abs(det) > 1e-12) ? (dx * dot(L, r1) + dy * dot(L, r2)) / det : float2(0.0, 0.0);
        const float2 total = clamp(slide / max(nl, 0.18) * (0.012 * k), -0.03, 0.03);
        float tw, th, tl;
        gAlbedo.GetDimensions(0, tw, th, tl);
        const float2 a = dx * float2(tw, th), b = dy * float2(tw, th);
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float mean = ReliefH(uv, lod + 5.0);
        const float h0 = saturate(0.5 + 1.6 * (ReliefTop(uv, lod, mean + 0.02) - mean));
        [unroll] for (int i = 1; i <= 6; ++i) {
            const float t = (float)i / 6.0;
            const float h = saturate(0.5 + 1.6 * (ReliefTop(uv + total * ((1.0 - h0) * t), lod, mean + 0.02) - mean));
            open_ = min(open_, 1.0 - saturate((h - lerp(h0, 1.0, t) - 0.03) * 6.0) * (1.0 - 0.6 * t));
        }
        open_ = lerp(1.0, open_, fade * 0.75);
    }
    return open_;
}
float3 ReliefNormal(float3 N, float3 dp1, float3 dp2, float2 uv, float2 duv1, float2 duv2, float viewZ, float k) {
    const float fade = saturate((75.0 - viewZ) / 35.0);
    float3 outN = N;
    [branch] if (fade > 0.0) {
        float tw, th, tl;
        gAlbedo.GetDimensions(0, tw, th, tl);
        const float2 sz = float2(tw, th);
        const float2 a = duv1 * sz, b = duv2 * sz;
        const float lod = max(0.0, 0.25 * log2(max(dot(a, a) * dot(b, b), 1e-12)));
        const float2 e = exp2(lod) / sz;
        const float mean = ReliefH(uv, lod + 5.0), top = max(mean, ReliefH(uv, lod + 7.0)) + 0.012;
        const float2 e2 = e * 4.0;
        const float3 f = float3(ReliefH(uv, lod), ReliefH(uv + float2(e.x, 0.0), lod), ReliefH(uv + float2(0.0, e.y), lod));
        const float3 c = float3(ReliefH(uv, lod + 2.0), ReliefH(uv + float2(e2.x, 0.0), lod + 2.0), ReliefH(uv + float2(0.0, e2.y), lod + 2.0));
        const float3 ft = min(f, top), ct = min(c, top);
        float2 g = (ft.yz - ft.x) + 1.4 * (ct.yz - ct.x);
        // Paint lies flat: it is far lighter than what lies around it, more than any stone over its joints. Looked for as
        // far as the wide samples reach, or the asphalt beside a line still sloped up to it and the line stood as a bar.
        const float2 e3 = e * 4.5;
        const float4 r = float4(ReliefH(uv + float2(e3.x, 0.0), lod + 1.7), ReliefH(uv - float2(e3.x, 0.0), lod + 1.7),
                                ReliefH(uv + float2(0.0, e3.y), lod + 1.7), ReliefH(uv - float2(0.0, e3.y), lod + 1.7));
        const float hi = max(max(f.x, max(f.y, f.z)), max(max(r.x, r.y), max(r.z, r.w)));
        g *= 1.0 - saturate((max(hi, max(c.x, max(c.y, c.z))) - mean - 0.05) * 14.0);
        const float3 dp2perp = cross(dp2, N), dp1perp = cross(N, dp1);
        const float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
        const float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
        // (T and B still carry the sign of the determinant: without it the relief came out sunken instead of raised)
        const float invmax = (dot(dp1, dp2perp) < 0.0 ? -1.0 : 1.0) * rsqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
        const float2 s = clamp(g * (k * 3.0 * fade), -1.5, 1.5);
        outN = normalize(N - (T * s.x + B * s.y) * invmax);
    }
    return outN;
}
// A leaf of a tree with a real crown (tree_crown.cpp): the normal given is the crown's own, outwards.
float3 LeafNormal(float3 Ng, float2 uv, out float sun, out float ao, out float edge) {
    const float h = 1.0 - saturate(uv.y), cu = uv.x * 2.0 - 1.0, ch = (h - 0.58) * 1.9;
    const float r = saturate(sqrt(cu * cu + ch * ch));
    sun = exp(-1.3 * saturate(0.5 - 0.5 * dot(Ng, normalize(gSunDir)))) * 1.12;
    edge = r * r;
    ao = lerp(0.68, 1.10, saturate(0.75 * r * r + 0.35 * h)); // (the heart of the crown is dark)
    return normalize(Ng + float3(0.0, 0.0, 0.8)); // (leaves let light through: no black undersides)
}
// A flat tree picture lit as the round crown it shows: the normal turns with the place in the picture, the side
// away from the sun and the heart of the crown lie in the leaves' own shade. The unit billboard's uv spans it.
float3 CrownNormal(float3 Ng, float3 wp, float3 dx, float3 dy, float2 uv, float2 ux, float2 uy, out float sun, out float ao, out float edge) {
    float3 side = cross(Ng, float3(0.0, 0.0, 1.0));
    side = dot(side, side) > 1e-6 ? normalize(side) : float3(1.0, 0.0, 0.0);
    const float su = (ux.x * dot(dx, side) + uy.x * dot(dy, side)) >= 0.0 ? 1.0 : -1.0;
    const float sv = (ux.y * dx.z + uy.y * dy.z) >= 0.0 ? 1.0 : -1.0;
    const float2 fuv = saturate(uv);
    const float cu = (fuv.x * 2.0 - 1.0) * su;
    const float h = sv > 0.0 ? fuv.y : 1.0 - fuv.y; // 0 root .. 1 top
    const float3 toCam = gCamPos.xyz - wp;
    const float3 Nf = dot(Ng, toCam) < 0.0 ? -Ng : Ng;
    const float ch = (h - 0.58) * 1.9;
    const float r = saturate(sqrt(cu * cu + ch * ch));
    const float3 from_c = normalize(side * cu + float3(0.0, 0.0, 1.0) * ch + Nf * (0.35 + 0.5 * (1.0 - r)));
    const float3 L = normalize(gSunDir);
    const float through = saturate(0.5 - 0.5 * dot(from_c, L));
    sun = exp(-1.5 * through) * 1.12;
    edge = r * r;
    ao = lerp(0.74, 1.05, saturate(0.55 * r * r + 0.55 * h));
    return normalize(from_c * 0.75 + float3(0.0, 0.0, 0.62));
}
)"
#include "gfx/dx12/o3d/surface_hlsl.inc"
#include "gfx/dx12/o3d/rain_glass_hlsl.inc"
R"(
float4 ps_main(VSOut pin) : SV_TARGET {
    [branch] if (gMaterialMode > 5.5) return WindowWeather(pin); // (rain_glass_hlsl.inc)
    if (gMaterialMode > 3.5 && gMaterialMode < 4.5) {
        // Same as opaque fixed_lit: multiply wash unless solid (amt>=0.99).
        float4 a = gAlbedo.Sample(gSampler, pin.uv);
        float3 col = a.rgb * 0.85;
        if (gHighlightAmount > 0.001) {
            const float3 tint = float3(gHighlightR, gHighlightG, gHighlightB);
            const float amt = saturate(gHighlightAmount);
            if (amt >= 0.99)
                col = lerp(col, tint, amt);
            else
                col *= lerp(float3(1.0, 1.0, 1.0), tint, amt);
        }
        return float4(col, saturate(gOpacity));
    }
    const bool cutout = (gAlphaMode > 0.5 && gAlphaMode < 1.5);
    float2 uv = pin.uv;
    const bool uv_unit = all(uv >= 0.0) && all(uv <= 1.0);
    // Material maps of this texture (surface_hlsl.inc): 0 = none
    const int mapAll = (gMaterialMode < 0.5 && gPointSample < -0.5) ? (int)(0.5 - gPointSample) : 0;
    const bool shape = mapAll == 16384; // the shape read out of the picture (relief_hlsl.inc)
    const int mapBits = shape ? 0 : mapAll;
    const float2 uvDx = ddx(uv), uvDy = ddy(uv);
    float3 mapT = float3(0.0, 0.0, 0.0), mapB = float3(0.0, 0.0, 0.0);
    float reliefSun = 1.0; // what the relief lets through of the sun
    [branch] if (mapBits != 0) {
        UvFrame(normalize(pin.normal), ddx(pin.rel), ddy(pin.rel), uvDx, uvDy, mapT, mapB);
        if ((mapBits & 2) != 0 && gAlphaMode < 0.5) {
            uv = MapParallax(mapBits, uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, pin.rel, pin.viewZ);
            reliefSun = MapShadow(mapBits, uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, normalize(gSunDir), pin.viewZ);
        }
    }
    [branch] if (shape) {
        UvFrame(normalize(pin.normal), ddx(pin.rel), ddy(pin.rel), uvDx, uvDy, mapT, mapB);
        uv = ReliefWalk(uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, pin.rel, pin.viewZ, 1.0);
        reliefSun = ReliefSun(uv, uvDx, uvDy, normalize(pin.normal), mapT, mapB, normalize(gSunDir), pin.viewZ, 1.0);
    }
    const int reliefP = mapAll != 0 ? 0 : (((int)(gOpacityMapOn + 0.5)) >> 20) & 7;
    if (reliefP >= 5 && gMaterialMode < 0.5 && gAlphaMode < 0.5) {
        uv = ParallaxUv(uv, normalize(pin.normal), pin.worldPos, pin.viewZ, (float)(reliefP - 4));
        reliefSun = ParallaxShadow(uv, uvDx, uvDy, ddx(pin.worldPos), ddy(pin.worldPos), normalize(pin.normal), normalize(gSunDir), pin.viewZ, (float)(reliefP - 4));
    }
    // (the ground's sampler takes a softer picture against shimmer; a bus's paint is one picture for its whole length and
    // came out blurred: the one driven, and the other vehicles)
    const int vehBits = gMaterialMode < 0.5 ? (int)(gOpacityMapOn + 0.5) : 0;
    const float sharper = (vehBits & 262144) != 0 ? -1.0 : (vehBits & 8388608) != 0 ? -0.75 : 0.0;
    float4 albedo;
    [branch] if (mapAll != 0 && !cutout) albedo = gAlbedo.SampleGrad(gSampler, uv, uvDx * exp2(sharper), uvDy * exp2(sharper));
    // (one picture read, not all three and one of them kept: 16x anisotropic each)
    else {
        if (gPointSample > 0.5 && gMaterialMode < 4.5) albedo = gAlbedo.Sample(gSamplerPoint, uv);
        else {
            albedo = gAlbedo.SampleBias(gSampler, uv, sharper);
            if (cutout) {
                const float4 clamped = gAlbedo.Sample(gSamplerClamp, uv);
                if (uv_unit) albedo = clamped;
            }
        }
    }
#ifndef SIMPLE_PS
    // Fuller trees (Graficos > Arboles): the holes between the leaves filled from a softer picture of the crown
    if (gMirCfg2.w > 0.5 && gMaterialMode < 0.5 && (((int)(gOpacityMapOn + 0.5)) & 72) == 8) {
        const float4 soft = gAlbedo.SampleBias(gSamplerClamp, uv, 1.5);
        const float fill = saturate(soft.a * 2.2 - 0.45);
        albedo.rgb = lerp(soft.rgb * 0.82, albedo.rgb, saturate(albedo.a * 1.5));
        albedo.a = max(albedo.a, fill);
    }
#endif
    // [matl_transmap] (Omsi.exe material setter 0x7fd9b0 sets gMatlTransMapOn; OMSI SDK: the transmap's alpha
    // is the transparency, the texture's own alpha stays the reflection mask). Bound at t5 (slot+3), bit 15.
    float reflMask = albedo.a;
    if (gMaterialMode < 4.5 && ((((int)(gOpacityMapOn + 0.5)) & 32768) != 0)) {
        const float t5a = gDetailMap.Sample(gSampler, uv).a;
        if ((((int)(gOpacityMapOn + 0.5)) & 32) != 0) albedo.a = t5a;
        else reflMask = t5a;
    }
    // BeamNG material params: t1 = 1x1 solid, rgb = baseColorFactor, a = opacityFactor (always bound in
    // mode 5). gOpacityMapOn bit 0 = opacityMap bound at t7, bit 1 = t0 is a colorMap (baseColorFactor tint).
    if (gMaterialMode > 4.5) {
        const int mflags = (int)(gOpacityMapOn + 0.5);
        const float4 mt = gEnvmap.Sample(gSamplerPoint, float2(0.5, 0.5));
        if ((mflags & 2) != 0) albedo.rgb *= mt.rgb; // colorMap x baseColorFactor
        if ((mflags & 1) != 0) {
            // Opacity mask: alpha = min(opacityMap alpha, luminance) x colorMap alpha.
            const float4 om = gOpacityMap.Sample(gSampler, uv);
            const float chroma = max(max(om.r, om.g), om.b);
            float mask = min(saturate(om.a), saturate(chroma));
            // Masks without a usable alpha channel (BC4 = R only, a = 1; or mask authored in rgb).
            if (om.a > 0.999) mask = saturate(chroma);
            else if (chroma < 0.004) mask = saturate(om.a); // mask in alpha over a black rgb
            albedo.a *= mask;
        } else if ((int(gPointSample + 0.5) & 8) != 0) {
            // No colorMap: t0 carries the mask, the solid colour comes from baseColorFactor.
            const float chroma = max(max(albedo.r, albedo.g), albedo.b);
            float mask = min(saturate(albedo.a), saturate(chroma));
            if (albedo.a > 0.999) mask = saturate(chroma);
            else if (chroma < 0.004) mask = saturate(albedo.a);
            albedo = float4(mt.rgb, mask);
        }
        albedo.a *= saturate(mt.a); // opacityFactor
    }
    bool gone = false;
    if (cutout) gone = albedo.a < gAlphaRef;
    else if (gAlphaMode > 2.1 && gAlphaMode < 2.5 && albedo.a >= 0.98) gone = true; // 2.2 = blend remainder pass: opaque texels were already drawn (with depth) by the core pass
    else if (gAlphaMode > 1.5 && albedo.a < 0.001 && gOpacity > 0.995) gone = true;
    if (gone) discard;
#ifdef SIMPLE_PS
    // (nothing after this looks at the neighbouring pixels: a thrown-away one may leave at once)
    float3 nightTex = float3(0.0, 0.0, 0.0);
    [branch] if ((((int)(gOpacityMapOn + 0.5)) & 4) != 0) nightTex = gNormalMap.Sample(gSampler, uv).rgb;
#ifndef SIMPLE_ENV
    [branch] if (gone) return float4(0.0, 0.0, 0.0, 0.0);
#endif
#endif
    // what the rest takes from the neighbouring pixels, read while all of them are still here
    const float3 relDx = ddx(pin.rel), relDy = ddy(pin.rel), wpDx = ddx(pin.worldPos), wpDy = ddy(pin.worldPos);
    const float2 uvX = ddx(uv), uvY = ddy(uv);
    // The rooms behind this house's windows (window_hlsl.inc): bit 128 of a plain night map
    WinLook room = (WinLook)0;
#ifndef SIMPLE_PS
    [branch] if ((((int)(gOpacityMapOn + 0.5)) & 156) == ROOM_SET && gMaterialMode < 0.5 && gAlphaMode < 1.5)
        room = WindowLook(uv, uvDx, uvDy, normalize(pin.normal), pin.rel, ddx(pin.rel), ddy(pin.rel), pin.worldPos,
                          gNormalMap.SampleGrad(gSampler, uv, uvDx, uvDy).rgb, pin.viewZ,
                          shape ? gDetailNormal.SampleGrad(gSampler, uv, uvDx, uvDy).a : 0.0, shape ? ReliefNear(pin.viewZ) : 0.0);
    else
#endif
        room.on = 1.0;
    if (gMaterialMode > 2.5 && gMaterialMode < 3.5) {
        // Wireframe pass: respect highlight (same as hover) so path lines can be colored.
        float3 col = float3(0.12, 0.12, 0.14);
        if (gHighlightAmount > 0.001)
            col = lerp(col, float3(gHighlightR, gHighlightG, gHighlightB), saturate(gHighlightAmount));
        return float4(col, 1);
    }
    if (gMaterialMode > 1.5 && gMaterialMode < 2.5) {
        return float4(1, 1, 1, 1);
    }
    if (gMaterialMode > 0.5 && gMaterialMode < 1.5) {
        return float4(0, 0, 0, albedo.a * 0.42);
    }
    float3 Nw = normalize(pin.normal);
    if (gMaterialMode > 4.5) {
        // BeamNG: gEnvStrength = detail U scale; gPointSample = flags (1 normal, 2 detail, 4 detail normal,
        // 8 opacity mask) + 16 * round(detail V scale * 64)
        const float packed = gPointSample + 0.5;
        const int fl = ((int)packed) & 15;
        const float dsy = floor(packed / 16.0) / 64.0;
        const float2 ds = float2(max(gEnvStrength, 0.0001), dsy > 0.0 ? dsy : max(gEnvStrength, 0.0001));
        // detail fades out with distance (BeamNG detailDistances) so it never aliases into streaks
        const float detail_w = saturate(1.0 - pin.viewZ / (gDetailDistance > 0.5 ? gDetailDistance : 80.0));
        if ((fl & 2) != 0 && detail_w > 0.0) {
            const float3 dt = gDetailMap.Sample(gSampler, uv * ds).rgb;
            albedo.rgb = saturate(albedo.rgb * lerp(float3(1, 1, 1), dt * 2.0, detail_w));
        }
        if ((fl & 5) != 0) {
            // Cotangent frame from screen derivatives (no tangent attribute needed).
            const float3 dp1 = ddx(pin.worldPos), dp2 = ddy(pin.worldPos);
            const float2 duv1 = ddx(uv), duv2 = ddy(uv);
            const float3 dp2perp = cross(dp2, Nw), dp1perp = cross(Nw, dp1);
            const float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
            const float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
            const float invmax = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
            float2 nxy = (fl & 1) != 0 ? gNormalMap.Sample(gSampler, uv).xy * 2.0 - 1.0 : float2(0, 0);
            if ((fl & 4) != 0)
                nxy += (gDetailNormal.Sample(gSampler, uv * ds).xy * 2.0 - 1.0) * ((fl & 1) != 0 ? 0.5 : 1.0) * detail_w;
            const float3 nt = float3(nxy, sqrt(saturate(1.0 - dot(nxy, nxy))));
            Nw = normalize(T * invmax * nt.x - B * invmax * nt.y + Nw * nt.z);
        }
    }
    // Relief (Graficos > Relieve): bits 20..22 = strength 1..7
#ifdef SIMPLE_PS
    const int reliefQ = 0;
#else
    const int reliefQ = mapBits != 0 ? 0 : (((int)(gOpacityMapOn + 0.5)) >> 20) & 7;
#endif
    // grain by the picture's light and dark; with a shape only where that is no paint, and the shape's own lean
    float4 shapeAt = float4(1.0, 1.0, 1.0, 0.0);
    [branch] if (shape) shapeAt = lerp(shapeAt, gDetailNormal.SampleGrad(gSampler, uv, uvDx, uvDy), ReliefNear(pin.viewZ));
    if (reliefQ > 0 && gMaterialMode < 4.5) Nw = ReliefNormal(Nw, relDx, relDy, uv, shape ? uvDx : uvX, shape ? uvDy : uvY, pin.viewZ, (float)reliefQ * 0.55 * shapeAt.r);
    [branch] if (shape) Nw = normalize(Nw - ReliefSlope(uv, uvDx, uvDy, mapT, mapB, pin.viewZ, 1.0));
    MapSurf ms = MapNone(Nw);
    [branch] if (mapBits != 0) {
        ms = MapRead(mapBits, uv, uvDx, uvDy, Nw, mapT, mapB, pin.rel);
        Nw = ms.N;
    }
    float3 base = albedo.rgb;
    if (gHighlightAmount > 0.001) {
        const float3 tint = float3(gHighlightR, gHighlightG, gHighlightB);
        base = lerp(base, tint, saturate(gHighlightAmount) * 0.65);
    }
    if (mapBits != 0) base = MapBase(ms, base);
    float3 N = Nw;
    const bool veg = (((int)(gOpacityMapOn + 0.5)) & 8) != 0;
    // (the mesh's own normal: a wet road or a pane mirrors flat, whatever relief its texture has)
    const float3 Ngeom = (mapAll != 0 || reliefQ > 0) ? normalize(pin.normal) : N;
    // Flat billboards: tilt the lighting normal toward up so leaves catch sun/sky like foliage.
    // A vertical quad has N.z = 0 (no sun term, dark crowns); both faces get the same tilt (two-sided).
    float crownSun = 1.0, crownEdge = 0.0;
    if (veg) {
        float crownAo = 0.95;
#ifdef SIMPLE_PS
        N = normalize(Ngeom + float3(0.0, 0.0, 0.8));
        crownSun = 0.85;
        crownEdge = 0.4;
#else
        if ((((int)(gOpacityMapOn + 0.5)) & 64) != 0) N = LeafNormal(Ngeom, uv, crownSun, crownAo, crownEdge);
        else N = CrownNormal(Ngeom, pin.worldPos, wpDx, wpDy, uv, uvX, uvY, crownSun, crownAo, crownEdge);
#endif
        base *= crownAo;
    }
    float hemi_t = saturate(N.z * 0.5 + 0.5);
    float3 hemi = lerp(float3(0.22, 0.16, 0.12), float3(0.42, 0.50, 0.62), hemi_t);
    float3 lit = base * hemi * max(gAmbientScale, 0.12);
    lit += base * float3(0.40, 0.28, 0.20) * saturate(-N.z) * 0.35 * max(gAmbientScale, 0.12);
    lit *= shapeAt.g; // (little of the sky gets into a joint, or beside a window)
    float3 mapSpec = float3(0.0, 0.0, 0.0); // what the mapped material mirrors: sky, lamps, sun
    if (mapBits != 0) {
        lit *= ms.ao;
        mapSpec = MapSky(ms);
    }
    const int lc = (int)gLightCount;
    for (int i = 0; i < 4; ++i) {
        if (i >= lc) break;
        float3 Lpos = gLightPosRange[i].xyz;
        float range = max(gLightPosRange[i].w, 0.5);
        float3 toL = Lpos - pin.worldPos;
        float dist = length(toL);
        if (dist >= range * 6.0) continue;
        float att = (dist <= range) ? 1.0 : saturate((range * range) / max(dist * dist, 1e-4));
        float3 Ldir = toL / max(dist, 1e-4);
        float ndl = saturate(dot(N, Ldir));
        float3 col = gLightColorInt[i].rgb * gLightColorInt[i].a;
        lit += base * col * att * ndl;
        if (mapBits != 0) mapSpec += col * att * MapSpec(ms, Ldir);
    }
)"
R"(
    // Scenery [maplight]s (openOMSI): full colour within the core, inverse-square beyond, cut off at six
    // times the core. Lights terrain, splines, objects alike (they all shade here).
    {
        // every light of the view radius, through a world grid: a pixel loops only the lights whose
        // reach covers its cell (nearest to the camera first), not the whole list
        const uint xl = (uint)gXLightInfo.x;
        const float2 xg = (pin.worldPos.xy - gXLightInfo.yz) / max(gXLightInfo.w, 1.0);
        uint xoff = 0u, xcnt = 0u;
        if (xl > 0u && xg.x >= 0.0 && xg.y >= 0.0 && xg.x < 48.0 && xg.y < 48.0) {
            const uint ci = (uint)xg.y * 48u + (uint)xg.x;
            const uint cell = gXCell[ci >> 2][ci & 3u];
            xoff = cell >> 10;
            xcnt = min(cell & 1023u, 64u);
        }
        for (uint k = 0u; k < xcnt; ++k) {
            const uint ii = xoff + k;
            const uint xw = gXIdx[ii >> 3][(ii >> 1) & 3u];
            const uint li = (ii & 1u) != 0u ? (xw >> 16) : (xw & 0xFFFFu);
            const float4 pr = gXLight[li * 2u];
            const float4 cc = gXLight[li * 2u + 1u];
            const float3 toL = pr.xyz - pin.worldPos;
            const float dist = length(toL);
            // a vehicle's [interiorlight] (negative reach) lights only the meshes of its [illumination_interior]
            if (cc.w < 0.0 && ((((int)(gOpacityMapOn + 0.5)) & 131072) == 0)) continue;
            const float reach = abs(cc.w);
            if (dist >= reach) continue;
            // the player's bus's own headlight pool (negative core) lights neither the bus nor any saloon
            if (pr.w < 0.0 && ((((int)(gOpacityMapOn + 0.5)) & (131072 | 262144)) != 0)) continue;
            const float core = max(abs(pr.w), 0.5);
            float att = dist <= core ? 1.0 : (core * core) / (dist * dist);
            att *= saturate((reach - dist) / (0.25 * reach));
            const float ndl = saturate(dot(N, toL / max(dist, 1e-4)));
            // (x3 at night: openOMSI's eye adapts to the dark - its night exposure makes the same lamp
            //  pools read bright; at our fixed exposure a 2.5 m lamp 5 m up left a dim smudge)
            lit += base * cc.rgb * att * (0.2 + 0.8 * ndl) * (1.0 + 2.0 * gNightBlend);
            if (mapBits != 0) mapSpec += cc.rgb * att * (1.0 + 2.0 * gNightBlend) * MapSpec(ms, toL / max(dist, 1e-4));
        }
    }
    float sunSh = 1.0;
    {
        float3 L = normalize(gSunDir);
        float ndl = saturate(dot(N, L));
        float3 Nsh = mapAll != 0 ? Ngeom : N;
        if (veg) { // near by, the leaf card's own face towards the sun: off the crown's round normal it striped itself with shadow
            const float3 card = cross(relDx, relDy);
            const float3 face = card * ((dot(card, L) < 0.0 ? -1.0 : 1.0) / max(length(card), 1e-12));
            Nsh = normalize(lerp(N, face, saturate(2.0 - pin.viewZ * 0.1)) + L * 0.001);
        }
#ifdef SIMPLE_PS
        float sh = 1.0;
        [branch] if (gCamPos.w > 0.5 && gSunShadowEnable > 0.5) sh = SampleShadowCSM(pin.worldPos, Nsh, pin.viewZ);
#else
        float sh = SampleShadowCSM(pin.worldPos, Nsh, pin.viewZ);
#endif
        sunSh = sh;
        sh *= reliefSun;
        if (gMaterialMode < 0.5 && (uint)(gDetailDistance + 0.5) == 0xA8A8A9u) sh = 1.0; // (a traffic light is read in any shade)
        lit += base * gSunColor * ndl * sh * crownSun;
        if (mapBits != 0) lit += gSunColor * sh * MapSpec(ms, L) + mapSpec;
        if (reliefQ > 0) {
            // grain catches the light: a faint, wide highlight that follows the relief
            const float3 H = normalize(L + normalize(gCamPos.xyz - pin.worldPos));
            const float nh = saturate(dot(N, H)), nh2 = nh * nh, nh4 = nh2 * nh2, nh8 = nh4 * nh4;
            lit += gSunColor * (nh8 * nh8 * 0.05) * ndl * sh;
        }
        // Translucency: sun through the far side of a leaf (back-lit foliage glows).
        // Looking towards the sun through the crown the thin outer leaves shine yellow-green, the heart stays dark.
        if (veg) {
            const float3 ev = normalize(pin.worldPos - gCamPos.xyz);
            const float fw = saturate(dot(ev, L));
            const float back = 0.28 * (1.0 - ndl) + 1.1 * fw * fw * fw;
            lit += base * float3(1.15, 1.22, 0.62) * gSunColor * back * (0.25 + 0.75 * crownEdge) * (0.35 + 0.65 * sh);
        }
        lit += base * float3(0.04, 0.035, 0.03) * (1.0 - sh) * max(gAmbientScale, 0.12);
        // A wall in the shade is lit by the street in front of it, as far as the sun is on that: none at night, next to none in the rain.
        if (!veg) {
            const float wall = saturate(1.0 - abs(Ngeom.z) * 1.6);
            lit += base * gSunColor * (0.14 * wall * (1.0 - saturate(ndl * sh * 3.0)) * (1.0 - saturate(gNightBlend * 2.0)) * shapeAt.g);
        }
    }
    // moonlight: a cool, faint light from high up at night (openOMSI lights the street with the moon as a
    // directional light of its own); without it the unlit streets were black
    if (gNightBlend > 0.001)
        lit += base * float3(0.12, 0.14, 0.19) * gNightBlend * (0.30 + 0.20 * saturate(N.z)) * ms.ao; // sky fill (the moon is the directional light, with shadows)
)"
    // [matl_envmap] (openOMSI / Omsi.exe environment stage): a sphere map looked up by the reflection in
    // the camera's frame (D3DTSS_TCI_SPHEREMAP) and laid over the lit texture (D3DTOP_LERP) by the
    // material's factor times the light the object stands in - glass and paint mirror the sky by day
    // and fade out at night; the alpha stays as it was (a clear pane reflects as faintly as it shows).
R"(
    float liveK = 0.0; // live reflections: laid over after the tone map (their picture is a finished one)
    float3 liveRgb = float3(0.0, 0.0, 0.0);
    float liveTint = 0.0; // how much a pane darkens what is behind it
    if (gEnvStrength > 0.001 && gMaterialMode < 4.5) {
        const float3 fwd = normalize(gCamForward.xyz);
        float3 rgt = cross(fwd, float3(0.0, 0.0, 1.0));
        rgt = dot(rgt, rgt) > 1e-6 ? normalize(rgt) : float3(1.0, 0.0, 0.0);
        const float3 upv = cross(rgt, fwd);
        const float3 e = normalize(pin.worldPos - gCamPos.xyz);
        const float3 r = reflect(e, mapBits != 0 ? N : normalize(Ngeom));
        const float3 rv = float3(dot(r, rgt), dot(r, upv), -dot(r, fwd));
        const float m = 2.0 * sqrt(rv.x * rv.x + rv.y * rv.y + (rv.z + 1.0) * (rv.z + 1.0));
        const float2 envUV = float2(rv.x / max(m, 1e-4) + 0.5, -rv.y / max(m, 1e-4) + 0.5);
        const int envBits = (int)(gOpacityMapOn + 0.5);
        const bool env_masked = (envBits & (32 | 32768)) != 0;
        const bool env_veh = (envBits & 8388608) != 0; // (another vehicle: surface_hlsl.inc)
        VehEnv ve = (VehEnv)0;
        if (env_veh) ve = VehicleEnv(normalize(Ngeom), normalize(pin.normal), e, albedo, reflMask, env_masked);
        float3 env = gEnvmap.SampleBias(gSamplerClamp, envUV, ve.spread * 130.0).rgb;
        if (mapBits != 0) { // (a rough surface mirrors a blurred picture)
            float ew, eh, el;
            gEnvmap.GetDimensions(0, ew, eh, el);
            env = gEnvmap.SampleLevel(gSamplerClamp, envUV, ms.rough * max(el - 2.0, 0.0)).rgb;
        }
)"
        // (with a [matl_transmap] / [matl_envmap_mask] the stage blends by the texture's alpha times the
        //  light alone - D3DTOP_BLENDCURRENTALPHA; without, by the material's factor. Unmasked, 3_ggr_7's
        //  walls mirrored the sky wall to wall: chrome)
R"(
        const float daylight = saturate(gAmbientScale + 0.05);
)"
        // Paint that says nothing about how much it mirrors - [matl_envmap] ... 1 (or 10) with no mask, the
        // stock car bodies, or a mask read from a texture with no alpha channel (a 24-bit repaint samples 255
        // everywhere: the MAN EN92's .bmp schemes) - is a clear coat, as openOMSI shades it: a lacquer's 4 %
        // rising towards grazing (Schlick), not the factor's whole sphere map (every car a chrome mirror).
        // Authored masks (the EN92's own 15 / 74 of 255), factors under 1 (panes, dashboards, building
        // windows) and blended glass keep Omsi.exe's blend.
R"(
        const bool env_glass = gAlphaMode > 1.5 && gAlphaMode < 2.5;
        const bool env_unsaid = !env_glass && (env_masked ? reflMask > 0.998 : gEnvStrength > 0.99);
        float k = env_masked ? saturate(reflMask) * daylight : saturate(gEnvStrength) * daylight;
        if (env_unsaid) {
            const float nv = saturate(abs(dot(normalize(Ngeom), -e)));
            const float f = 1.0 - nv;
            k = min(0.04 + 0.96 * f * f * f * f * f, 0.45) * daylight;
        }
        if (env_veh) {
            k = ve.k;
            const float3 Ls = normalize(gSunDir);
            const float gl = pow(saturate(dot(normalize(Ngeom), normalize(Ls - e))), 140.0);
            lit += gSunColor * (gl * 0.5 * ve.coat * sunSh * saturate(dot(normalize(Ngeom), Ls) * 4.0));
        }
        [branch] if (gMirCfg2.z > 0.001) {
            const float eyeM = length(pin.worldPos - gCamPos.xyz);
            const float nearW = saturate(1.6 - eyeM / 60.0); // (taken from the camera: far off it is not what is there)
            const float fg = 1.0 - saturate(abs(dot(normalize(Ngeom), -e)));
            const float f5 = fg * fg * fg * fg * fg;
            // (a pane seen from its outer side: dark behind, the street and the sky plainly on it)
            const float outer = env_glass ? saturate(dot(normalize(pin.normal), -e) * 6.0) : 0.0;
            float lk = env_glass ? lerp(0.06, 0.25, outer) + 0.75 * fg * fg * fg * lerp(0.3, 1.0, outer)
                     : env_unsaid ? 0.07 + 0.70 * f5
                     : env_masked ? saturate(reflMask) * (0.75 + 0.25 * f5)
                                  : saturate(gEnvStrength) * 0.8 + 0.4 * f5;
            // (seen from the driver's seat its own panes stay clear)
            if (env_glass && (((int)(gOpacityMapOn + 0.5)) & 262144) != 0) lk *= saturate((eyeM - 2.0) / 3.0);
            liveTint = outer * 0.55 * nearW * ((((int)(gOpacityMapOn + 0.5)) & 262144) != 0 ? saturate((eyeM - 2.0) / 3.0) : 1.0);
            liveK = saturate(lk * gMirCfg2.z) * nearW;
            if (env_veh) {
                liveTint = ve.tint * nearW;
                liveK = ve.live * nearW;
            }
            [branch] if (liveK > 0.004) liveRgb = LiveEnv(pin.worldPos, r, env_veh ? ve.spread : env_unsaid ? 0.008 : env_masked ? 0.004 : 0.0);
            k *= 1.0 - nearW;
        }
        lit = lerp(lit, env, k);
    }
)"
R"(
    // Rain (Graficos > Calle mojada): road textures (wet_ok, flag bit 2^19) get dark and glossy on their flat
    // parts - the street and the sky by Fresnel, the sun and the street lamps as streaks - openOMSI-like.
    // gSunPad = wetness. The mirror itself is laid over after the tone map (its picture is a finished one).
    const float wetv = saturate(gSunPad);
    float wetW = 0.0, wetFoot = 0.0, wetCone = 0.0; // how much it mirrors, metres a pixel covers, blur (rad)
    float3 wetR = float3(0.0, 0.0, 1.0), wetSpec = float3(0.0, 0.0, 0.0);
    if (wetv > 0.001 && gMaterialMode < 0.5 && ((((int)(gOpacityMapOn + 0.5)) >> 19) & 1) != 0) {
        const float3 Nw = normalize(Ngeom);
        float wgt = wetv * saturate((Nw.z - 0.55) / 0.35);
        if (wgt > 0.001) {
            const float3 toEye = gCamPos.xyz - pin.worldPos;
            const float eyeD = max(length(toEye), 0.01);
            const float3 ev = -toEye / eyeD;
            // (a sloping road mirrors along its slope; the bent normals of a kerb count as flat)
            float3 Nr = normalize(lerp(float3(0.0, 0.0, 1.0), Nw, saturate((Nw.z - 0.9) / 0.08)));
            const StreetWet stw = StreetWater(pin.worldPos, eyeD * gMirCfg2.y / max(-dot(ev, Nr), 0.02));
            const float stp = smoothstep(0.0006, 0.0040, stw.depth) * stw.on; // water that stands or runs here
            Nr = normalize(lerp(Nr, float3(-stw.slope, 1.0), stp * stw.even));
            wgt *= 1.0 - 0.9 * stw.roof * stw.on; // (in a tunnel the road stays dry)
            const float3 rw = reflect(ev, Nr);
            const float nvw = saturate(-dot(ev, Nr));
            const float fw = 1.0 - nvw;
            wetFoot = eyeD * gMirCfg2.y / max(nvw, 0.02);
            float3 spec = float3(0.0, 0.0, 0.0);
            const float3 Ls = normalize(gSunDir);
            spec += gSunColor * pow(saturate(dot(rw, Ls)), 220.0) * 3.0 * saturate(Ls.z * 4.0) * (1.0 - saturate(frac(gMirCfg2.w) * 2.5)); // (no sun to see through a cloud deck)
            const int nl = (int)(gLightCount + 0.5);
            [loop] for (int li = 0; li < nl && li < 4; ++li) {
                const float3 tl = gLightPosRange[li].xyz - pin.worldPos;
                const float dl = length(tl);
                const float rg = max(gLightPosRange[li].w, 1.0);
                const float at = saturate(1.0 - dl / (rg * 2.5));
                spec += gLightColorInt[li].rgb * gLightColorInt[li].w * pow(saturate(dot(rw, tl / max(dl, 1e-3))), 40.0) * at * 1.5;
            }
            // standing water: it fills the hollows of the road from the deepest up, so a puddle grows with the rain and has
            // a shore; the asphalt round it is only damp - rough, it mirrors little but at a grazing look. Both by Fresnel
            // (water, 2 % seen straight on): looking down one sees the road, far ahead the street stands on its head.
            // (each octave fades to its mean before its cells get smaller than a pixel: no shimmer far away)
            const float2 pxy = pin.worldPos.xy;
            const float hollow = lerp(WetNoise(pxy * 0.11 + 7.3), 0.5, saturate(wetFoot * 0.11 - 0.25)) * 0.50 +
                                 lerp(WetNoise(pxy * 0.43), 0.5, saturate(wetFoot * 0.43 - 0.25)) * 0.32 +
                                 lerp(WetNoise(pxy * 1.9 + 3.1), 0.5, saturate(wetFoot * 1.9 - 0.25)) * 0.18;
            const float pdeep = (hollow - lerp(0.84, 0.61, saturate(wetv * 1.3 - 0.25))) * saturate((Nw.z - 0.985) / 0.012);
            // (where the water itself is known the puddle is where it lies, not where the noise has one)
            const float pud = lerp(smoothstep(0.0, 0.035 + min(0.06 * wetFoot, 0.12), pdeep), stp, stw.on);
            float2 rip = float2(0.0, 0.0);
            const float rain = gMirCfg2.x, ripK = rain * pud * saturate(1.3 - wetFoot * 22.0);
            [branch] if (ripK > 0.003)
                rip = (RainRings(pxy * 7.0, rain) + RainRings(pxy * 4.3 + 17.7, rain) * 1.3 +
                       (float2(WetNoise(pxy * 6.0 + gTime * 1.3), WetNoise(pxy.yx * 6.0 - gTime * 1.1)) - 0.5) * 0.25) * ripK * 0.055;
            [branch] if (stp > 0.01 && wetFoot < 0.25) rip += StreetFlow(pin.worldPos.xy, stw.slope, stw.depth, gTime) * 0.10 * stp * saturate(1.25 - wetFoot * 5.0);
            lit = lerp(lit, float3(0.40, 0.42, 0.43) * (0.12 + 0.88 * saturate(gAmbientScale)), saturate(stw.foam * 0.5) * stw.on * wgt);
            wetR = normalize(rw + float3(rip, 0.0));
            wetCone = lerp(0.06, 0.004 + 0.016 * rain, pud);
            const float f5 = fw * fw * fw * fw * fw;
            wetW = wgt * lerp(0.03 + 0.08 * fw * fw + 0.55 * f5, 0.04 + 0.95 * f5 + 0.20 * fw * fw, pud);
            wetSpec = spec * wgt * lerp(0.55, 1.0, pud);
            lit *= 1.0 - wgt * lerp(0.42, 0.55, pud); // (wet stone is darker, more so under water)
        }
    }
    float fogAmt = 0.0;
    float3 fogRgb = 0.0;
    {
        float dist = length(pin.worldPos - gCamPos.xyz);
        // w = fog amount + 10 x the drawn radius (m): past half of it things fade into the horizon, seen
        // sideways only (looking down at the ground from high up stays clear)
        const float fogR = floor(gCamForward.w * 0.1), fogS = gCamForward.w - fogR * 10.0;
        fogAmt = saturate(1.0 - exp(-1.1e-6 * fogS * dist * dist));
        float3 viewDir = normalize(pin.worldPos - gCamPos.xyz);
        if (fogR > 1.0) {
            const float fe = saturate((dist / fogR - 0.5) * 2.0);
            fogAmt = max(fogAmt, fe * fe * (3.0 - 2.0 * fe) * (1.0 - smoothstep(0.12, 0.42, abs(viewDir.z))) * 0.97);
        }
#ifdef SIMPLE_PS
        fogRgb = float3(gCascadeSplits.w, gShadowBias.xy); // (no glow round the sun in the haze, no grain)
#else
        const float sunAmount = pow(saturate(dot(viewDir, normalize(gSunDir))), 8.0);
        fogRgb = saturate(float3(gCascadeSplits.w, gShadowBias.xy) * lerp(float3(1.0, 1.0, 1.0), float3(1.25, 1.1, 0.9), sunAmount));
        lit += (IgnNoise(pin.pos.xy) - 0.5) * (1.0 / 255.0);
#endif
        [branch] if (fogAmt > 0.004) fogRgb = HazeSky(viewDir, fogRgb);
    }
    // OMSI night map (matl_nightmap -> t4 for non-PBR batches, gOpacityMapOn bit 4). Emissive, fades in at night.
    if (((((int)(gOpacityMapOn + 0.5)) & 4) != 0) && gMaterialMode < 4.5) {
#ifdef SIMPLE_PS
        const float3 nm = nightTex;
#else
        const float3 nm = gNormalMap.Sample(gSampler, uv).rgb;
#endif
        if ((((int)(gOpacityMapOn + 0.5)) & 16) != 0) {
            // [matl_lightmap]: D3DTOP_ADDSMOOTH on the light, then x texture - glows in the dark
            const float v = saturate(gAmbientScale);
            // (a lightmap with a variable - a vehicle's lamps - shines as the variable says: the flags carry its
            //  value as (q - 1) / 255 above 64)
            const int lq = (((int)(gOpacityMapOn + 0.5)) >> 6) & 511; // (bits 6-14; bit 15 = transmap)
            const float lk = lq > 0 ? saturate((lq - 1) / 255.0) * (1.0 - 0.6 * v) : (1.0 - v);
            lit += albedo.rgb * nm * lk * 1.6;
        } else if ((((int)(gOpacityMapOn + 0.5)) & 65536) != 0) {
            // a [matl_item] night map, its variable on: glows whatever the daylight (openOMSI 09_vanilla:
            // warning lamps, lit displays, the saloon lights by day as well)
            lit += nm * 1.6;
        } else {
            // (the pane keeps some of its own picture over the room: dirt, reflections painted on it)
            lit = lerp(lit, lit * 0.25 + room.day + room.sun * sunSh, room.k * 0.85);
            [branch] if (room.k > 0.0) { // and mirrors a little of the sky, more so seen aslant
                const float3 ev = normalize(pin.rel), pn = normalize(pin.normal);
                const float fz = pow(1.0 - saturate(abs(dot(pn, ev))), 4.0);
                lit += lerp(float3(0.70, 0.78, 0.86), float3(0.24, 0.42, 0.72), saturate(reflect(ev, pn).z * 1.6)) * (max(gAmbientScale - 0.08, 0.0) * room.k * (0.04 + 0.5 * fz));
            }
            lit += lerp(((((int)(gOpacityMapOn + 0.5)) & 156) == ROOM_SET && gMaterialMode < 0.5 && gAlphaMode < 1.5 ? room.nm : nm) * 1.6 * room.on, room.glow, room.k) * gNightBlend;
        }
    }
    // o3d material emissive: the texture shows at least at that level whatever the light (D3D9 clamps
    // emissive + lighting to 1 before the texture) - lit traffic light lenses, displays, lamps
    float3 emis_floor = float3(0.0, 0.0, 0.0);
    if (gDetailDistance > 0.5 && (gMaterialMode < 0.5 || (gMaterialMode > 3.5 && gMaterialMode < 4.5))) {
        const uint ep = (uint)gDetailDistance; // (a whole number: + 0.5 took 0xFFFFFF to 0x1000000, no glow at all)
        const float3 em = float3(ep & 255u, (ep >> 8) & 255u, (ep >> 16) & 255u) * (1.0 / 255.0);
        // (at the texture's own level, as D3D clamps emissive + light to 1: boosted, a lens glowed like a
        //  lamp by day and stood out flat from afar)
        emis_floor = albedo.rgb * em;
        // (a traffic light's housing: less of it at night, or it stood there like a lit sign)
        if (ep == 0xA8A8A9u) emis_floor *= 1.0 - 0.7 * gNightBlend;
    }
    lit *= 2.0; // +1 stop exposure before AgX
    lit = TonemapAgX(lit);
    // (after the tone map: OMSI's D3D9 shows an emissive lens at exactly its texture's colour, day and night;
    //  through AgX a red lens came out a dull brown-red, as if switched off)
    lit = max(lit, emis_floor);
    float liveA = -1.0;
    if (liveK > 0.001) { // (a clear pane mirrors as much as a dark one: the mirrored part covers what is behind it)
        float la = gAlphaMode > 1.5 ? saturate(albedo.a) : 1.0;
        const float lt = la + (1.0 - la) * liveTint;
        lit *= la / max(lt, 0.001);
        la = lt;
        liveA = la * (1.0 - liveK) + liveK;
        lit = (lit * la * (1.0 - liveK) + liveRgb * liveK) / max(liveA, 0.001);
    }
    [branch] if (wetW > 0.001) {
        // (always the same weight: where nothing is found, or there is no picture yet, the sky's colour stands in)
        const float3 skyc = float3(gCascadeSplits.w, gShadowBias.xy) * (1.0 - 0.12 * saturate(wetR.z * 1.5));
        const float4 mir = WetMirror(pin.worldPos, wetR, wetFoot, wetCone);
        lit = lerp(lit, lerp(skyc, mir.rgb, mir.a) * 0.92, saturate(wetW));
        const float3 glint = TonemapAgX(wetSpec * 2.0) * (1.0 - 0.6 * mir.a);
        lit += glint * saturate(1.0 - lit);
    }
    lit = lerp(lit, fogRgb, fogAmt); // (after the tone map: the colour the sky has there)
    float cov = 1.0;
    if (gAlphaMode > 1.5) cov = saturate(albedo.a);
    if (liveA >= 0.0) cov = liveA;
    if (veg) cov = abs(gSunShadowEnable) > 1.5 ? 1.0 : saturate(albedo.a); // vegetation: alpha-to-coverage edges (MSAA)
    // (whole in the live reflections' sides: half covered, its distances came out dotted)
    return float4(lit, cov * saturate(gOpacity));
}
)";

// Depth-only portal for [rendertype] presurface + [matl_alpha] 2 (TubeEntrance hole.tga).
// hole.dds is 4x4 DXT3: 1 red texel, rest a=0. Aniso mips smear that into a pink lid;
// kShaderSourceAlpha also discards a<0.02 so those pixels never write Z and terrain fills the pit.
const char* kShaderSourcePresurfaceDepth = R"(
cbuffer SceneCB : register(b0) {
    float4x4 gWorldViewProj;
};
struct VSIn {
    float3 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};
struct VSOut {
    float4 pos : SV_POSITION;
};
struct InstanceData {
    float4x4 wvp;
    float4x4 world;
};
StructuredBuffer<InstanceData> gInstance : register(t2);
VSOut vs_main(VSIn vin, uint iid : SV_InstanceID) {
    VSOut o;
    o.pos = mul(float4(vin.pos, 1.0f), gInstance[iid].wvp);
    return o;
}
float4 ps_main(VSOut pin) : SV_TARGET {
    return float4(0, 0, 0, 0);
}
)";

const char* kAxisShaderSource = R"(
cbuffer AxisCB : register(b0) {
    float4x4 gAxisViewProj;
};
struct VSIn {
    float3 pos : POSITION;
    float4 col : COLOR0;
};
struct VSOut {
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
};
VSOut vs_main(VSIn vin) {
    VSOut o;
    o.pos = mul(float4(vin.pos, 1.0f), gAxisViewProj);
    o.col = vin.col;
    return o;
}
float4 ps_main(VSOut pin) : SV_TARGET {
    return pin.col;
}
)";

} // namespace

using Microsoft::WRL::ComPtr;

struct HelloO3dRenderer::Impl {
    static constexpr int kStillFrames = 16;
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> swapchain;
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    ComPtr<ID3D12DescriptorHeap> dsv_heap;
    ComPtr<ID3D12DescriptorHeap> cbv_heap;
    ComPtr<ID3D12DescriptorHeap> srv_heap;
    ComPtr<ID3D12RootSignature> root_signature;
    ComPtr<ID3D12PipelineState> pipeline_state;
    ComPtr<ID3D12PipelineState> pipeline_state_alpha;
    // BeamNG doubleSided: same states with CULL_NONE (opaque) and CULL_NONE + alpha punch.
    ComPtr<ID3D12PipelineState> pipeline_state_double_sided;
    ComPtr<ID3D12PipelineState> pipeline_state_double_sided_cutout;
    ComPtr<ID3D12PipelineState> pipeline_state_alpha_nozwrite;
    // Editor opacity < 1 on a spline / [surface] chunk: SurfacePull VS (still wins over the terrain)
    // + SRC_ALPHA blend, depth test, no depth write.
    ComPtr<ID3D12PipelineState> pipeline_state_ghost_surface;
    // Vegetation cutout (OMSI_VEG_CUTOUT): blend OFF + depth write ON, so alpha-tested foliage
    // writes depth and stops overdrawing (alpha-blend billboards were shading every layer).
    ComPtr<ID3D12PipelineState> pipeline_state_veg_cutout;
    // [PERF] Twins of the pipelines above whose pixel shader has what a plain material never uses (mirror, material maps,
    // text, highlight, wet road...) written in as zero: same source, same picture, and the card can turn hidden pixels
    // away before shading them. Made on a thread of their own (pipeline.cpp), taken up when all are there.
    struct LitePsos {
        // any alpha | no alpha at all | flat tree | tree's leaves | the first two again for a material with a glow of its
        // own | with [matl_envmap] (glass, paint) | the same with no live reflections to look for
        enum Kind { Plain, Solid, Tree, Crown, Glow, GlowSolid, Env, EnvSolid, Sky, SkySolid, kKinds };
        struct Row {
            ComPtr<ID3D12PipelineState> base, kind[kKinds];
        };
        std::vector<Row> rows;
        std::atomic<bool> done{false};
        bool simple = false; // for a PC without a real graphics card: no relief nor material maps (gfx.simple_shading)
        // the twin for a draw with these object constants (see pack_env_object), or the pipeline itself
        // (more: the glow and env kinds too; no_live: this picture has no live reflections)
        [[nodiscard]] ID3D12PipelineState* pick(ID3D12PipelineState* pso, const float c[16], float wetness, bool more, bool no_live) const {
            if (c[1] != 0.f || c[2] > 0.001f || (simple ? c[9] > 0.f : c[9] != 0.f)) return pso;
            const bool env = c[0] > 0.001f, glow = c[15] > 0.5f;
            if ((env || glow) && !more && !simple) return pso;
            const int bits = static_cast<int>(c[14] + 0.5f);
            if ((!simple && ((bits >> 20) & 7) >= 5) || (wetness > 0.001f && (bits & 524288) != 0)) return pso;
            const bool solid = c[8] == 0.f;
            const Kind want = env ? (solid ? EnvSolid : Env) : glow ? (solid ? GlowSolid : Glow)
                                  : bits == 72 ? Crown : bits == 8 ? Tree : solid ? Solid : Plain;
            for (const Row& r : rows) {
                if (r.base.Get() != pso) continue;
                if (env && no_live && r.kind[solid ? SkySolid : Sky]) return r.kind[solid ? SkySolid : Sky].Get();
                if (r.kind[want]) return r.kind[want].Get();
                if (env || glow) return r.kind[env ? Env : Glow] ? r.kind[env ? Env : Glow].Get() : pso;
                return r.kind[Plain] ? r.kind[Plain].Get() : pso;
            }
            return pso;
        }
    };
    std::shared_ptr<LitePsos> lite_making, lite;
    std::shared_ptr<LitePsos> lite_simple_making, lite_simple; // (gfx.simple_shading)
    FpsSwitches fps;
    std::uint32_t views_drawn = 0; // mirrors and sides of the live reflections, since the last GPU_PASS line
    ComPtr<ID3D12PipelineState> pipeline_state_on_surface;
    ComPtr<ID3D12PipelineState> pipeline_state_surface_bias;
    // content meshes (.o3d / .x) keep Direct3D's back-face culling (openOMSI culls_back_faces): BACK twins
    // of the PSOs that draw both sides (vegetation / double-sided materials keep those)
    ComPtr<ID3D12PipelineState> pipeline_state_alpha_cull;
    ComPtr<ID3D12PipelineState> pipeline_state_alpha_nozwrite_cull;
    ComPtr<ID3D12PipelineState> pipeline_state_surface_bias_cull;
    ComPtr<ID3D12PipelineState> pipeline_state_ghost_surface_cull;
    ComPtr<ID3D12PipelineState> pipeline_state_text_cull; // text textures over their board (vs_text)
    // translucent remainder of a [matl_alpha] 2 road: blended, no depth write, the road's own vertex shader
    // and culling (its opaque core was drawn with depth by the spline PSO - see draw.cpp ground_core_pass)
    ComPtr<ID3D12PipelineState> pipeline_state_ghost_spline;
    // editor opacity slider ("fade"): a depth-only prepass of the see-through chunks, then their colour blended
    // where that depth is (GREATER_EQUAL, reverse-Z, no write) - only each pixel's nearest ghost surface shows over
    // the scene, whatever order they are drawn in. [0] objects (vs_main), [1] ground layers (vs_surface).
    // Their own PSOs: alpha_nozwrite stays the real [matl_noZwrite] materials'.
    ComPtr<ID3D12PipelineState> pipeline_state_fade_depth[2];
    ComPtr<ID3D12PipelineState> pipeline_state_fade_color[2];
    // [PERF] depth-only twins for the prepass of the big opaque meshes (draw.cpp z_prepass_pso):
    // 0 pipeline_state, 1 double_sided, 2 surface_bias, 3 surface_bias_cull, 4 spline_bias
    static constexpr int kZPre = 5;
    ComPtr<ID3D12PipelineState> pipeline_state_zpre[kZPre];
    ComPtr<ID3D12PipelineState> pipeline_state_on_surface_cull;
    // scenery [maplight]s (up to kMaxXLights): x, y, z, core, r, g, b (x intensity), cut-off
    std::vector<float> xlights;
    int xlight_count = 0;
    // ShadowCB from byte 272 to 64 KB: light info, 512 lights, the 48 x 48 world light grid and its
    // index list (set_scene_lights); copied to the CB when it changed
    std::vector<std::uint8_t> xlight_blob;
    bool xlight_dirty = false;
    std::uint64_t xlight_hash = 0;
    const std::uint8_t* xlight_cb_written = nullptr;
    ComPtr<ID3D12PipelineState> pipeline_state_spline_bias;
    ComPtr<ID3D12PipelineState> pipeline_state_path_rail; // vs_rail, no depth write, both sides

    ComPtr<ID3D12PipelineState> pipeline_state_terrain_bias;
    ComPtr<ID3D12PipelineState> pipeline_state_terrain_underlay; // base mesh behind the cut detail mesh
    ComPtr<ID3D12PipelineState> pipeline_state_surface_depth;
    ComPtr<ID3D12PipelineState> pipeline_state_presurface;
    ComPtr<ID3D12PipelineState> pipeline_state_presurface_alpha;
    ComPtr<ID3D12PipelineState> pipeline_state_alpha_nozcheck;      // the interface, over everything
    ComPtr<ID3D12PipelineState> pipeline_state_alpha_decal;         // [matl_noZcheck]: over what it lies on, behind what stands in front
    ComPtr<ID3D12PipelineState> pipeline_state_alpha_decal_cull;
    ComPtr<ID3D12PipelineState> pipeline_state_alpha_shadow;
    ComPtr<ID3D12PipelineState> pipeline_state_invert;
    ComPtr<ID3D12PipelineState> pipeline_state_wireframe;
    ComPtr<ID3D12RootSignature> axis_root_signature;
    ComPtr<ID3D12PipelineState> axis_pipeline_state;
    bool sky_enabled = true;
    float sky_zenith[3]{0.35f, 0.55f, 0.95f};
    float sky_horizon[3]{0.72f, 0.78f, 0.88f};
    float sky_sun_dir[3]{0.4f, 0.22f, 0.88f};
    float sky_sun_color[3]{1.f, 0.95f, 0.75f};
    float sky_sun_intensity = 1.f;
    float sky_sun_power = 256.f;
    // OMSI sky dome / clouds / stars / weather / water passes (see o3d/sky.cpp, o3d/water.cpp).
    SkyWeatherGpu sw;
    // Triple-buffered frame resources: CPU can record frame N+2 while GPU draws N.
    struct FrameResource {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> command_list;
        UINT64 fence_value = 0;

        // GPU timestamp pair for this in-flight frame. The readback is only
        // mapped after this frame resource's fence has completed.
        ComPtr<ID3D12Resource> timestamp_readback;
    };
    FrameResource frames[HelloO3dRenderer::kFrameCount]{};
    // [PERF] Multithreaded recording of the big opaque pass (draw.cpp): the frame's list is closed before it
    // ("head"), kRecWorkers lists record its parts on the job pool, and the rest of the frame goes on in a
    // second list on the same allocator ("tail", swapped into frames[].command_list). Submitted in that order.
    // (more parts than threads: whoever is done first takes the next; the last list is the prepass and the ground)
    static constexpr int kRecOpaque = 6;
    static constexpr int kRecWorkers = kRecOpaque + 1;
    ComPtr<ID3D12CommandAllocator> rec_alloc[HelloO3dRenderer::kFrameCount][kRecWorkers];
    ComPtr<ID3D12GraphicsCommandList> rec_list[kRecWorkers];
    ComPtr<ID3D12GraphicsCommandList> rec_tail[HelloO3dRenderer::kFrameCount];
    std::vector<ID3D12CommandList*> rec_pre; // this frame's head + worker lists, submitted before the main list
    // The shadow cascades recorded on a worker into their own list while the main thread records the picture
    // (submitted first): their own allocator per frame, the job's done flag, and whether this frame has one.
    ComPtr<ID3D12CommandAllocator> csm_alloc[HelloO3dRenderer::kFrameCount];
    ComPtr<ID3D12GraphicsCommandList> csm_list[HelloO3dRenderer::kFrameCount];
    // 0 queued, 3 running, 1 done, 2 failed (nothing to submit); whoever moves it 0 -> 3 records it - the
    // main thread itself when it reaches the join first (the pool may be busy with slow disk reads)
    std::shared_ptr<std::atomic<int>> csm_job;
    std::function<void()> csm_job_body;
    double csm_took_ms = 0.0; // the last one's own time
    bool csm_list_this_frame = false;
    // Offline texture/mesh uploads (not tied to swapchain index).
    // Prefer COPY queue for buffer/texture copies; GRAPHICS queue for draws.
    ComPtr<ID3D12CommandQueue> copy_queue;
    ComPtr<ID3D12CommandAllocator> copy_allocator;
    ComPtr<ID3D12GraphicsCommandList> copy_command_list;
    ComPtr<ID3D12Fence> copy_fence;
    UINT64 copy_fence_value = 0;
    HANDLE copy_fence_event = nullptr;
    // Batched proc-mesh uploads (splines / .x parts / tree billboards): recorded on COPY,
    // submitted once per frame; graphics queue waits GPU-side on copy_fence.
    struct ProcUploadSlot {
        ComPtr<ID3D12CommandAllocator> allocator;
        UINT64 fence_value = 0;
        std::vector<ComPtr<ID3D12Resource>> keep_alive;
        // Persistently mapped staging ring (reset when the slot is reused, i.e. after its fence):
        // avoids one CreateCommittedResource per staging buffer (~1-2 ms each on a 1 GHz CPU).
        ComPtr<ID3D12Resource> ring;
        std::uint8_t* ring_ptr = nullptr;
        UINT64 ring_cap = 0;
        UINT64 ring_off = 0;
    };
    static constexpr std::uint32_t kProcUploadSlots = 16;
    ProcUploadSlot proc_slots[kProcUploadSlots]{};
    std::shared_ptr<VbArenaPool> vb_pool = std::make_shared<VbArenaPool>();
    struct LateTexture {
        std::uint32_t slot = 0;
        std::filesystem::path path;
        bool night = false; // (a night or light map: black where nothing comes of it, not white)
    };
    std::deque<LateTexture> late_textures; // (see HelloO3dRenderer::pump_late_textures)
    // What a slot shows until its own texture is up: a dull grey nothing sees through a cut-out or a pane (alpha 0),
    // and one slot on black for the maps of light. 0: not made yet (made by the first pump_late_textures).
    std::uint32_t stand_in_slot = 0;
    std::chrono::steady_clock::time_point late_pumped{}; // the last pump: nobody pumps a preview's renderer
    std::chrono::steady_clock::time_point late_shadow_at{};
    bool late_shadow = false;                     // textures came for things the shadow maps hold with the stand-in
    std::unordered_set<std::uint32_t> night_slots; // slots with a night or light map in them, or one on its way
    std::unordered_set<std::string> load_now;      // written anew (invalidate_texture_path): shown at once, not after a while
    ComPtr<ID3D12GraphicsCommandList> proc_command_list;
    std::uint32_t proc_slot_i = 0;
    std::uint32_t proc_pending = 0;
    bool proc_open = false;
    // Flip-model Present(0,0) without ALLOW_TEARING still waits on DWM vsync (frames >16.7 ms snap to 30 fps).
    bool allow_tearing = false;
    // DXGI Present sync interval: 0 = immediate (tearing if allowed), 1 = vsync to monitor refresh.
    UINT present_sync_interval = 0;
    bool vsync_explicit = false; // set_vsync() was called: FELIX_O3D_VSYNC must not override it
    // Frame pacing (wait_frame_slot): the swap chain's waitable object, null where there is none
    HANDLE frame_slot = nullptr;
    bool frame_slot_taken = false;   // waited for since the last Present
    double frame_slot_wait_ms = 0.0; // how long (counted as Present time)
    UINT swap_flags = 0;             // ResizeBuffers wants the same ones the chain was made with
    // COMPUTE queue reserved for future GPU culling / LOD (created, ready to use).
    ComPtr<ID3D12CommandQueue> compute_queue;
    ComPtr<ID3D12CommandAllocator> compute_allocator;
    ComPtr<ID3D12GraphicsCommandList> compute_command_list;
    ComPtr<ID3D12Fence> compute_fence;
    UINT64 compute_fence_value = 0;
    // Legacy name: still used for DIRECT-list uploads when copy queue unavailable.
    ComPtr<ID3D12CommandAllocator> upload_allocator;
    ComPtr<ID3D12GraphicsCommandList> upload_command_list;
    // P6: per-frame instance matrix ring (UPLOAD). Max instances submitted in one draw.
    // Was 16384 (8192 with shadows) — overflowed on dense maps (>8k visible draws) and the
    // overflow path reused a stale matrix, drawing many objects at one position/scale
    // (huge/shifted/not clickable). 65536 (32768 w/ shadows) covers very dense scenes; if it
    // still overflows the draw is skipped instead of being drawn with a wrong matrix.
    static constexpr std::uint32_t kMaxInstancesPerDraw = 65536;
    static constexpr std::uint32_t kInstanceStride = 128; // float4x4 WVP + float4x4 world
    ComPtr<ID3D12Resource> instance_buffer; // UPLOAD, kFrameCount * kMaxInstancesPerDraw * stride
    struct InstanceMatrices {
        DirectX::XMFLOAT4X4 wvp{};
        DirectX::XMFLOAT4X4 world{};
    };
    std::uint8_t* instance_buffer_cpu = nullptr;
    std::uint32_t instance_write_cursor = 0; // within current frame region
    ComPtr<ID3D12Resource> render_targets[HelloO3dRenderer::kFrameCount];
    ComPtr<ID3D12Resource> scene_color[HelloO3dRenderer::kFrameCount];
    D3D12_CPU_DESCRIPTOR_HANDLE scene_rtv_cpu[HelloO3dRenderer::kFrameCount]{};
    D3D12_GPU_DESCRIPTOR_HANDLE scene_srv_gpu[HelloO3dRenderer::kFrameCount]{};
    // ---- Scene cache: reuse the last finished 3D image while nothing changed -----------------------
    // scene_epoch moves on every renderer change that alters the picture (mutators bump it only
    // when a value really changes). With the same epoch, view and size, populate copies the cached
    // image to the backbuffer and draws only the UI. Time-animated content (tree sway, water,
    // precipitation, sky clouds) still redraws at a reduced rate; a full redraw every 500 ms is
    // the safety net for any change made behind the mutators' back.
    std::uint64_t scene_epoch = 1;
    const char* scene_dirty_why = "";
    ComPtr<ID3D12Resource> scene_cache;
    D3D12_RESOURCE_STATES scene_cache_state = D3D12_RESOURCE_STATE_COPY_DEST;
    bool scene_cache_valid = false;
    std::uint64_t scene_cache_epoch = 0;
    DirectX::XMFLOAT4X4 scene_cache_vp{};
    float scene_cache_cam[3]{};
    bool scene_cache_exact = false; // view_exact and its eye (high, low part) when that picture was drawn
    float scene_cache_eye[6]{};
    UINT scene_cache_w = 0, scene_cache_h = 0;
    std::int64_t scene_last_full_ns = 0;
    std::uint64_t scene_last_tex_fence = 0;
    // previous full frame's signature (save the image only once the view stopped changing)
    std::uint64_t scene_prev_epoch = 0;
    DirectX::XMFLOAT4X4 scene_prev_vp{};
    bool frame_drew_sway = false;  // a wind-swayed chunk was drawn in the last full frame
    bool frame_drew_water = false;
    std::uint64_t scene_reused_frames = 0, scene_full_frames = 0;
    // set_chunk_visible changes of this frame: value before the first change (netted in populate)
    std::vector<std::pair<std::size_t, bool>> vis_before;
    std::vector<std::uint32_t> vis_stamp; // per chunk: the vis_round it last entered vis_before in
    std::uint32_t vis_round = 1;
    // ---- Cull data: what the frustum / distance / size tests read of a chunk, packed (the chunk structs are
    // several cache misses each, 29k of them a frame). Entries are read again when their chunk is marked:
    // scene_dirty_chunk one, scene_dirty all; a slice of them every frame besides, against a setter that forgot.
    struct CullHot {
        float mn[3]{}, mx[3]{};
        float size_scale = 1.f;
        std::uint32_t flags = 0;
    };
    enum : std::uint32_t {
        kHotLive = 1u,       // visible, with a vertex buffer
        kHotAlways = 2u,     // no test at all
        kHotDistance = 4u,   // the tests it takes
        kHotFrustum = 8u,
        kHotSize = 16u,
        kHotRail = 32u,      // path_rail (set for hidden ones too)
        kHotRailPlain = 64u, // ... drawn in the rail list
        kHotNoShadow = 128u, // never a shadow caster (see chunk_can_cast_shadow)
        kHotWall = 256u,     // big and solid: may hide what is behind it (see occlusion.hpp)
        kHotNoHide = 512u,   // drawn whatever stands before it
    };
    // What the big walls hide (occlusion.hpp): their large triangles by the chunk that owns the geometry
    struct OccMesh {
        const void* src = nullptr; // (whose vertices they were taken from: another array, read again)
        std::size_t count = 0;
        std::uint32_t gen = 0;
        omsi::gfx::occlusion::Mesh mesh;
    };
    std::unordered_map<std::size_t, OccMesh> occ_meshes;
    omsi::gfx::occlusion::Buffer occ;
    std::size_t occ_hidden = 0, occ_walls = 0;
    double occ_ms = 0.0;
    std::vector<CullHot> cull_hot;
    // 64 of them in a row lie close together (a tile's objects come in together): the box round those with a frustum test,
    // out of the picture with it all at once. Read again when one of them was.
    struct CullBlock {
        float mn[3]{}, mx[3]{};
        std::uint8_t dirty = 1, boxed = 0, others = 0; // (some with a frustum test; some live without)
    };
    static constexpr std::size_t kCullBlock = 64;
    std::vector<CullBlock> cull_blocks;
    // What the shadow pass knows of a chunk that has not changed (its sphere, the fingerprint of how it is drawn): read
    // again from the chunk, its matrix and its batches only once it was touched. By chunk, as cull_hot.
    struct CsmMemo {
        float c[3]{}, r = 0.f;
        std::uint64_t hash = 0;
        std::uint8_t known = 0, wind = 0;
    };
    std::vector<CsmMemo> csm_memo;
    std::vector<std::size_t> cull_touched;
    std::uint64_t cull_epoch = 1, cull_seen_epoch = 0; // (moved by every change not tied to known chunks)
    std::size_t cull_sweep = 0;
    std::uint64_t cull_full_count = 0, cull_stale_count = 0;
    std::uint64_t rail_epoch = 1; // moves when a path rail may look different (see the merged rails)
    std::int64_t rail_check_ns = 0;
    std::uint64_t highlight_hash = 0; // sum over the highlighted chunks, kept by the setters
    // Bus mirrors (set_mirror_views): one small render target per [add_camera_reflexion] camera
    struct MirrorRt {
        ComPtr<ID3D12Resource> color; // render target (multisampled when the scene is)
        ComPtr<ID3D12Resource> tex;   // what the mirror meshes sample (== color without MSAA)
        ComPtr<ID3D12Resource> depth;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{}, dsv{};
        D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu{};
        D3D12_RESOURCE_STATES color_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        bool ready = false;
        bool drawn = false; // has a picture (its meshes keep their own texture until then)
        double last = 0.0;  // when it was drawn last (s, steady clock)
        float seen_px = 0.f; // how big its glass is in this frame's picture (0: not in it)
    };
    static constexpr int kMaxMirrors = 10; // the bus's, the live reflections' and the editor's second view
    static constexpr int kEnvRt = 8;
    static constexpr int kViewRt = 9;
    // Live reflections: what is round the camera, six sides (+x -x +y -y +z -z) in one picture of 3 x 2 (t10). One side
    // is drawn at a time, as a mirror is, and copied to its place.
    ComPtr<ID3D12Resource> env_atlas;
    UINT env_px = 0;
    unsigned env_have = 0;       // the sides that have a picture
    int env_side = 0;            // the next one
    int env_now = -1;            // the one drawn this frame
    int env_wait = 0;            // frames until the next
    int env_hurry = 0;           // sides to draw one a frame (the camera jumped)
    std::uint32_t env_seen = 0;  // something that mirrors was drawn
    bool env_was_seen = false;   // the same, of the frame before
    float env_eye[3]{};
    ComPtr<ID3D12DescriptorHeap> env_rtv_heap;
    ComPtr<ID3D12PipelineState> env_pack_pso; // a side with its distances to its place (wet_mirror.cpp)
    UINT env_pack_samples = 0;
    // Trees with a real crown (tree_crown.cpp): by the picture's path, null while it is made or where it cannot be
    struct TreeCrown {
        GpuMeshChunk mesh;
        std::uint32_t all = 0, half = 0, few = 0; // indices: near by, further off, far
        std::shared_ptr<TreeCrown> other; // the picture's second crown (gfx.tree_shapes)
    };
    bool tree_shapes_made = true; // what gfx.tree_shapes was when they were made
    std::vector<std::shared_ptr<TreeCrown>> tree_crowns_old; // (the card may still draw them)
    std::unordered_map<std::string, std::shared_ptr<TreeCrown>> tree_crowns;
    std::unordered_map<std::uint64_t, std::string> tree_crown_of; // a tree's boards (their vertex buffer) -> its picture
    std::shared_ptr<struct TreeCrownJobs> tree_crown_jobs;
    // What the driven bus touches (set_bus_boxes, bus_brush_hlsl.inc): plants bend round it, nothing else shows inside
    // it. Drawn with twins of the pipelines, only while something touches: the rest of the scene pays nothing.
    struct BusTwins {
        struct Row {
            ComPtr<ID3D12PipelineState> base, cut, bend; // (bend also cuts what is still inside)
        };
        std::vector<Row> rows;
        std::atomic<bool> done{false};
        [[nodiscard]] ID3D12PipelineState* pick(ID3D12PipelineState* pso, bool plant) const {
            for (const Row& r : rows)
                if (r.base.Get() == pso) return plant && r.bend ? r.bend.Get() : r.cut.Get();
            return nullptr;
        }
    };
    std::shared_ptr<BusTwins> bus_twins_making, bus_twins;
    std::shared_ptr<TreeCrown> bent_boards; // a tree's two boards in many pieces, for one that has no crown
    float bus_box[48]{};                    // as gBusBox
    int bus_boxes = 0;
    float bus_min[3]{}, bus_max[3]{};       // what they cover of the world
    // 0 nothing, 1 a thing that may stand inside the bus, 2 a plant by it
    [[nodiscard]] int bus_touch(const GpuMeshChunk& c) const {
        if (bus_boxes == 0 || !bus_twins || !c.aabb_cache_valid) return 0;
        const bool plant = c.wind_sway || c.plant_mesh;
        const float room = plant ? 6.f : 0.f; // (behind the bus a branch still swings)
        for (int k = 0; k < 3; ++k)
            if (c.aabb_cache_min[k] > bus_max[k] + room || c.aabb_cache_max[k] < bus_min[k] - room) return 0;
        if (plant) return 2;
        if (!c.scenery_mesh || c.vehicle_self || c.vehicle_mesh || c.interior || c.fixed_lit || c.screen_space || c.decal || c.path_rail ||
            c.is_terrain || c.surface_bias || c.render_phase == WorldRenderPhase::Surface || c.render_phase == WorldRenderPhase::OnSurface ||
            c.render_phase == WorldRenderPhase::Spline)
            return 0;
        return 1;
    }
    bool env_live() const { return gfx.live_reflections && env_atlas && env_have == 63u; }
    UINT mirror_px_of(int i) const {
        return i == kViewRt ? view_px : i == kEnvRt ? static_cast<UINT>((std::clamp)(gfx.reflect_px, 64, 1024)) : mirror_px();
    }
    UINT mirror_px() const { return static_cast<UINT>((std::clamp)(gfx.mirror_px, 128, 1024)); }
    MirrorRt mirrors[kMaxMirrors];
    ComPtr<ID3D12DescriptorHeap> mirror_rtv_heap, mirror_dsv_heap;
    struct MirrorViewState {
        XMFLOAT4X4 vp_t{};
        float eye[3]{};
        float range = 300.f;
    };
    std::vector<MirrorViewState> mirror_views;
    int mirror_draw = -1; // >= 0: the mirrors are live
    int mirror_now = -1;  // the one drawn this frame (picked by the renderer among those in the picture)
    // the chunks near enough for a mirror, by blocks of the chunk list: two blocks are looked at again per picture (all
    // 40000 chunks for every picture were milliseconds of cache misses)
    struct MirrorNear {
        std::vector<std::vector<std::uint32_t>> list;
        std::size_t next = 0;
        float eye[2]{};
        float range = 0.f; // the range they were chosen for
    };
    MirrorNear mirror_near, env_near, view_near;
    // The editor's second view (set_second_view)
    MirrorViewState view_state;
    bool view_on = false, view_sky = false, view_stale = false;
    UINT view_px = 1024;
    int view_every = 1, view_wait = 0;
    std::uint64_t view_epoch = 0; // the scene its picture shows
    // Offscreen MSAA (flip swapchain is always 1×). Resolved to scene_color or backbuffer.
    UINT msaa_samples = 1;
    UINT msaa_quality = 0;
    ComPtr<ID3D12Resource> msaa_color;
    D3D12_CPU_DESCRIPTOR_HANDLE msaa_rtv_cpu{};
    ComPtr<ID3D12RootSignature> fxaa_root_signature;
    ComPtr<ID3D12PipelineState> fxaa_pipeline_state; // alias: SMAA ready (neighborhood PSO)
    ComPtr<ID3D12PipelineState> smaa_edge_pso;
    ComPtr<ID3D12PipelineState> smaa_blend_pso;
    ComPtr<ID3D12PipelineState> smaa_neighborhood_pso;
    // Runtime graphics settings (set_graphics_settings): the scene targets are scene_w x scene_h, the picture
    // passes (LookPost) bring them to the window
    omsi::GraphicsSettings gfx;
    int applied_aniso = -1; // what the pipelines / targets were built with
    float render_scale = 1.f;
    UINT scene_w = 0, scene_h = 0;         // what is drawn: the targets, or their corner (set_dynamic_scale)
    UINT scene_max_w = 0, scene_max_h = 0; // the targets
    float scale_part = 1.f;                // scene_w / scene_max_w, in 64ths
    LookPost look;
    Temporal temporal; // FSR 3.1
    int still_frames = 0; // frames averaged since the camera and the scene stand still
    ComPtr<ID3D12Resource> smaa_edges;
    ComPtr<ID3D12Resource> smaa_blend;
    ComPtr<ID3D12Resource> smaa_area_tex;
    ComPtr<ID3D12Resource> smaa_search_tex;
    D3D12_CPU_DESCRIPTOR_HANDLE smaa_edges_rtv{};
    D3D12_CPU_DESCRIPTOR_HANDLE smaa_blend_rtv{};
    D3D12_GPU_DESCRIPTOR_HANDLE smaa_edges_srv_gpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE smaa_blend_srv_gpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE smaa_aux_srv_gpu{}; // edges..search table base
    ComPtr<ID3D12Resource> depth_buffer;
    D3D12_CPU_DESCRIPTOR_HANDLE depth_ro_dsv_cpu{}; // read-only DSV on depth_buffer (light shafts sample it)
    D3D12_CPU_DESCRIPTOR_HANDLE main_rtv_cpu{};     // scene RTV of the current main pass (shafts rebind it)
    D3D12_GPU_DESCRIPTOR_HANDLE depth_srv_gpu{};    // scene depth SRV (R32_FLOAT view of the typeless depth)
    ComPtr<ID3D12Resource> axis_vertex_buffer;
    ComPtr<ID3D12Resource> constant_buffer;
    ComPtr<ID3D12Resource> axis_constant_buffer;
    ComPtr<ID3D12Resource> white_texture;
    ComPtr<ID3D12Fence> fence;

    D3D12_VERTEX_BUFFER_VIEW axis_vertex_buffer_view{};
    std::uint32_t axis_vertex_count = 0;
    std::uint8_t* cb_ring_cpu = nullptr;
    AxisConstantBuffer* axis_cb_cpu = nullptr;
    XMFLOAT4X4 view_proj_transposed_{};
    bool has_view_proj_ = false;
    // set_view_exact: the same view turned about an eye at 0, and where the eye is (high + low part). Off again with every
    // set_world_view_proj and while a mirror or another view is drawn.
    bool view_exact = false;
    XMFLOAT4X4 view_rot_proj_transposed_{};
    float eye_hi[3]{}, eye_lo[3]{};
    static constexpr float kSamePlace = 2.e-5f; // (m: 0.03 px on a dashboard 60 cm away; less than that is no move)
    std::uint32_t scene_cb_slot = 0;
    D3D12_GPU_VIRTUAL_ADDRESS scene_cb_gpu_base = 0;
    bool draw_shadow_decals = true;
    bool clip_x_mirrored = false;
    std::uint32_t cb_overflow_frames = 0;
    D3D12_GPU_DESCRIPTOR_HANDLE axis_cbv_gpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE srv_heap_gpu{};
    float tile_cull_ox = 0.f;
    float tile_cull_oy = 0.f;
    float tile_cull_w = 300.f;
    float tile_cull_h = 300.f;
    float ambient_scale = 1.f;
    int scene_light_count = 0;
    float scene_lights[4][8]{};
    float sun_dir[3]{0.4f, 0.22f, 0.88f};
    // The sun direction the shadow cascades are fitted to: it follows sun_dir in steps of 1 degree, and every
    // cascade is redrawn in the frame it steps. With the clock running the sun moved every frame: every
    // cascade's matrix was refitted while only one cascade's map was redrawn (shadows flickered on a camera
    // turn) and the caster cache never held (12 fps).
    float shadow_sun_dir[3]{0.4f, 0.22f, 0.88f};
    bool shadow_dir_dirty = true;
    // editor: while objects are being moved the cascades are not redrawn (maps + matrices kept as they are);
    // all of them are redrawn once when the move ends
    bool shadow_paused = false;
    float sun_color[3]{1.f, 0.96f, 0.9f};
    float sun_shadow_enable = 1.f;
    std::uint32_t sun_shadow_map_size = 4096;
    int sun_shadow_cascade_i = 0; // staggered rebuild index 0..2
    float camera_world_pos[3]{0.f, 0.f, 20.f};
    // Render-only distance cull (metres; 0 = disabled). Chunks whose cached world AABB
    // centre is farther than this are not transformed/recorded. Terrain is exempt.
    float cull_max_distance = 0.f;
    float camera_forward[3]{0.f, 1.f, 0.f}; // unit look (eye → target)
    float camera_aspect = 1.6f;
    float camera_fov_y = 0.25f * 3.14159265f;
    float min_screen_size_pct = 0.f; // see set_min_screen_size_pct
    // Terrain tile LOD state (worker jobs hand finished index lists back through the shared block).
    struct LodJobResult {
        std::size_t chunk = 0;
        std::uint32_t gen = 0;
        std::vector<std::uint32_t> idx[GpuMeshChunk::kLodLevels];
    };
    struct LodShared {
        std::mutex mu;
        std::vector<LodJobResult> ready;
        std::atomic<int> inflight{0};
    };
    std::shared_ptr<LodShared> lod_shared = std::make_shared<LodShared>();
    bool terrain_lod_enabled = true;
    std::vector<std::size_t> lod_chunks; // chunk ids with lod_capable
    std::vector<std::size_t> detail_chunks; // chunk ids with a terrain detail mesh
    std::uint64_t lod_frame_counter = 0;
    // Replaced LOD index buffers stay alive a few frames (GPU may still be reading them).
    std::vector<std::pair<std::uint64_t, Microsoft::WRL::ComPtr<ID3D12Resource>>> lod_graveyard;
    // Path rails drawn merged (set_chunk_merge_vertices): their CPU vertices, stamped so a group knows when a
    // member's mesh changed; and the merged groups (one per look and 128 m cell), rebuilt when their members change.
    struct RailCpuVerts {
        std::vector<omsi::o3d::Vertex> verts;
        std::uint64_t gen = 0;
    };
    std::unordered_map<std::size_t, RailCpuVerts> rail_cpu_verts;
    std::uint64_t rail_cpu_gen = 0;
    struct RailMergeGroup {
        std::uint64_t sig = 0;
        std::uint64_t last_frame = 0;
        GpuMeshChunk proxy;           // the first member's state, the merged buffer, one batch over it all
        Microsoft::WRL::ComPtr<ID3D12Resource> buf;
        std::vector<std::size_t> members;
    };
    std::unordered_map<std::uint64_t, RailMergeGroup> rail_groups;
    // Cascaded shadow maps (3 cascades, Texture2DArray D32).
    static constexpr int kCsmCascades = 3;
    ComPtr<ID3D12Resource> csm_depth;
    ComPtr<ID3D12DescriptorHeap> csm_dsv_heap;
    D3D12_CPU_DESCRIPTOR_HANDLE csm_dsv_cpu[kCsmCascades]{};
    D3D12_GPU_DESCRIPTOR_HANDLE csm_srv_gpu{}; // in main srv_heap
    std::uint32_t csm_srv_slot = 0;
    ComPtr<ID3D12Resource> shadow_cb;
    std::uint8_t* shadow_cb_cpu = nullptr;     // this frame's copy (see shadow_cb_base_cpu)
    D3D12_GPU_VIRTUAL_ADDRESS shadow_cb_gpu = 0;
    // One shadow CB per frame in flight: rewritten in place, the GPU still drawing the frame before sampled the
    // old shadow map with the cascade matrices of the new frame (black patches flickering whenever the
    // matrices moved - the clock running). Each frame starts from the previous frame's copy.
    static constexpr UINT kShadowCbFrameBytes = 65536;
    [[nodiscard]] float fog_cb() const {
        const float r = gfx.edge_fog && fog_scale > 0.f ? (std::min)(20000.f, std::floor(cull_max_distance)) : 0.f;
        return (std::min)(fog_scale, 9.9f) + r * 10.f;
    }
    float fog_scale = 1.f; // scene fog (Vista > Niebla), written to the shadow CB's gCamForward.w
    std::unordered_map<std::uint32_t, std::uint8_t> relief_tex; // relief_key -> 0..7, over the general level
    // gOpacityMapOn bits 20..22 of a batch: its relief strength
    [[nodiscard]] float relief_flag(const MaterialDrawBatch& b, bool foliage) const {
        if (foliage || b.pbr || !b.has_texture || b.is_text_texture || b.relief_key == 0) return 0.f;
        int q = (std::clamp)(static_cast<int>(gfx.relief * 7.f + 0.5f), 0, 7);
        if (!relief_tex.empty())
            if (const auto it = relief_tex.find(b.relief_key); it != relief_tex.end()) q = it->second;
        return static_cast<float>(q) * 1048576.f;
    }
    // the weather on the windows (rain_glass_hlsl.inc): the player's vehicle's speed, heading, the mist inside
    struct WindowWeather {
        float vel[2] = {0.f, 0.f}, heading = 0.f, defrost = 0.f, mist = 0.f;
        bool eye_inside = false;
    } window_weather;
    float rain_wetness = 0.f; // 0..1: wet-road sheen on the wet_ok batches (EnvCB gSunPad); 0 = off
    // What the wet road and the water mirror: the last drawn scene at half size, its depth and its own matrix. One
    // copy for every frame (rests in PIXEL_SHADER_RESOURCE), see wet_mirror.cpp.
    struct RoadMirror {
        static constexpr UINT kMaxMips = 6;
        ComPtr<ID3D12Resource> color, depth;
        ComPtr<ID3D12DescriptorHeap> rtv_heap;
        ComPtr<ID3D12RootSignature> root;
        ComPtr<ID3D12PipelineState> grab_pso, down_pso;
        XMFLOAT4X4 vp_t{};          // the (transposed) view-projection it was drawn with
        UINT w = 0, h = 0, mips = 0;
        UINT rtv_stride = 0;
        UINT pso_samples = 0;       // MSAA the grab pipeline was made for
        bool valid = false;         // there is a picture from the last full frame
        bool failed = false;
    } road_mirror;
    std::shared_ptr<struct RoomPictures> room_pictures; // the photographed rooms behind the windows (room_pictures.cpp)
    StreetWaterGpu street_water; // the rain's water on the streets (street_water.cpp)
    static constexpr std::uint32_t kFramesInFlight = HelloO3dRenderer::kFrameCount;
    std::uint8_t* shadow_cb_base_cpu = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS shadow_cb_base_gpu = 0;
    ComPtr<ID3D12RootSignature> csm_root_signature;
    ComPtr<ID3D12PipelineState> csm_pso_opaque;
    ComPtr<ID3D12PipelineState> csm_pso_cutout;
    DirectX::XMFLOAT4X4 csm_light_vp[kCsmCascades]{};
    float csm_splits[3]{12.f, 40.f, 120.f};
    // Shadow maps are cached while both the snapped cascade matrices and all shadow-caster
    // inputs remain unchanged. This prevents clearing and drawing all cascades every frame.
    std::uint64_t csm_cached_matrix_hash = 0;
    std::uint64_t csm_cached_scene_hash = 0;
    bool csm_shadow_cache_valid = false;
    // Per-cascade stable light volume + cache validity (see csm_cache.hpp). The three legacy fields
    // above are unused now and only kept so nothing else that references them breaks.
    CsmCascadeState csm_cascade[kCsmCascades]{};
    std::uint64_t csm_basis_hash = 0;  // sun dir / res / fov / aspect / splits the volumes were fitted for
    float csm_light_axes[9]{};         // light right, up, dir (world) - used to cull casters per cascade
    bool csm_ready = false;
    // Per-frame scene state for the EnvCB globals (night blend 0..1, wind m/s in XY).
    float night_blend = 0.f;
    float wind_x = 0.f;
    float wind_y = 0.f;
    std::vector<std::uint32_t> season_rebind_queue;
    std::size_t season_rebind_cursor = 0;
    // (set when the pool has read the new season's files: the time-sliced uploads wait for it)
    std::shared_ptr<std::atomic<bool>> season_prefetch_ready = std::make_shared<std::atomic<bool>>(true);
    float clear_rgb[3]{0.f, 0.f, 0.f}; // black until the editor sets the sky colour (boot screen)
    std::vector<GpuMeshChunk> mesh_chunks;
    // Before one more: growing the list moves every chunk (24 ms at 27000 of them); a big map gets its room in one go.
    // (65536: Porto gets past it while driving, 50 ms)
    void room_for_a_chunk() {
        if (mesh_chunks.size() != mesh_chunks.capacity() || mesh_chunks.size() < 4096 || mesh_chunks.size() >= 98304) return;
        try {
            mesh_chunks.reserve(98304);
        } catch (const std::bad_alloc&) { // (no room for that much: push_back grows it as usual)
        }
    }
    std::vector<std::size_t> highlighted_chunks;
    GpuMeshChunk ground_chunk{};
    bool has_ground_plane = false;
    std::size_t screen_rect_chunk = static_cast<std::size_t>(-1);
    bool screen_rect_enabled = false;
    std::vector<ComPtr<ID3D12Resource>> texture_resources;
    // Upload-heap copies; dropped after GPU wait (not kept for process lifetime).
    std::vector<ComPtr<ID3D12Resource>> texture_upload_scratch;
    // Live default-heap tex per SRV slot so [texttexture]/freetex replace can drop the previous one.
    std::unordered_map<std::uint32_t, ComPtr<ID3D12Resource>> texture_by_slot;
    // Replaced textures (reload_file_textures / season rebind). PBR tables and cache hits share SRV
    // descriptors via CopyDescriptorsSimple, so dropping the old default-heap resource made those
    // draws sample freed memory (pink frames). Retired resources stay alive here instead.
    std::vector<ComPtr<ID3D12Resource>> retired_textures;
    FarTextures far_tex; // (far_textures.cpp)
    std::unordered_map<std::uint32_t, std::filesystem::path> texture_slot_files;
    /// Slots that must never season-rebind (UI thumbs, path rails, fixed previews).
    std::unordered_set<std::uint32_t> texture_slot_ignore_season;
    std::map<std::string, D3D12_GPU_DESCRIPTOR_HANDLE> texture_cache;
    std::map<std::string, std::uint32_t> texture_slot_cache;
    // set_chunk_freetex_variant: "<base slot>|<texture>" -> its descriptor table
    std::unordered_map<std::string, D3D12_GPU_DESCRIPTOR_HANDLE> freetex_variants;
    SurfaceMaps surf; // normal / height / roughness maps of the textures (surface_maps.cpp)
    std::uint8_t editor_helper_mask = 0xFF; // helper kinds shown (Vista > objetos onlyeditor / Show carpark)
    // a variant texture: the slot it went up to (~0u: none to read), and the ones a worker still decodes
    std::unordered_map<std::string, std::uint32_t> variant_tex_slot;
    std::unordered_map<std::string, std::shared_ptr<void>> variant_jobs;
    std::uint64_t variant_frame = 0;            // frames drawn (bumped at the start of each frame's populate)
    std::vector<float> vehicle_coronas;         // set_vehicle_coronas: 12 floats each (pos+size, dir+flag, rgb+k)
    std::uint64_t variant_upload_frame = ~0ull; // variant_frame of the last variant texture uploaded
    std::uint32_t srv_stride = 0;
    std::uint32_t srv_next = 1;
    std::vector<std::uint32_t> text_slot_free; // slot pairs of released clones' text textures (AI buses' displays)
    std::vector<std::uint32_t> trans_slot_free; // tables of 4 (MaterialDrawBatch::script_trans)
    bool srv_exhausted_logged = false;
    UINT64 fence_value = 1;
    UINT64 pending_tex_upload_fence = 0;
    bool pending_upload_reset = false;
    // Texture upload ring: several batches in flight instead of one per GPU round trip. The
    // current slot is mirrored in upload_allocator / upload_command_list / pending_tex_upload_fence.
    struct TexUploadSlot {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        UINT64 fence = 0;
        std::vector<ComPtr<ID3D12Resource>> scratch;
    };
    static constexpr std::uint32_t kTexUploadSlots = 6;
    std::array<TexUploadSlot, kTexUploadSlots> tex_slots{};
    std::uint32_t tex_slot_cur = 0;
    HANDLE fence_event = nullptr;

    // GPU timestamp diagnostics.
    ComPtr<ID3D12QueryHeap> timestamp_query_heap;
    UINT64 timestamp_frequency = 0;
    double perf_last_gpu_ms = 0.0;
    double perf_last_gpu_scene_ms = 0.0; // the 3D picture with its picture passes (all but the interface and the shadow maps)
    double perf_last_gpu_world_ms = 0.0; // the 3D picture before the resolve
    double perf_last_gpu_ui_ms = 0.0;
    double perf_last_gpu_csm_ms = 0.0; // (shadow maps: their own list before the picture, not in perf_last_gpu_ms)
    bool stamps_full[HelloO3dRenderer::kFrameCount]{}; // this slot's pass stamps were written (not a cached picture)
    bool stamps_csm[HelloO3dRenderer::kFrameCount]{};

    // CPU/render diagnostics. Values are for the current frame; draw.cpp
    // accumulates and periodically emits a compact report.
    double perf_wait_texture_ms = 0.0;
    double perf_wait_frame_ms = 0.0;
    double perf_populate_ms = 0.0;
    double perf_cull_ms = 0.0;
    double perf_sort_ms = 0.0;
    double perf_classify_ms = 0.0;
    double perf_record_ms = 0.0;
    double perf_submit_ms = 0.0;
    double perf_present_ms = 0.0;
    std::uint64_t perf_chunks_tested = 0;
    std::uint64_t perf_chunks_visible = 0;
    std::uint64_t perf_chunks_culled = 0;
    std::uint64_t perf_tiles_seen = 0;
    std::uint64_t perf_tiles_visible = 0;
    std::uint64_t perf_vertices_visible = 0;
    std::uint64_t perf_indices_visible = 0;
    std::uint64_t perf_geometry_bytes_visible = 0;
    std::uint64_t perf_material_batches = 0;
    std::uint64_t perf_draws = 0;
    std::uint64_t perf_vb_binds = 0;
    std::uint64_t perf_instance_slots = 0;
    std::uint64_t perf_instanced_draws = 0;
    std::uint64_t perf_visible_objects_est = 0;
    // Instance-matrix ring diagnostics: proves/disproves "many objects → wrong transform".
    std::uint32_t perf_instance_cap = 0;           // effective cap this frame (half when shadows on)
    std::uint32_t perf_instance_overflow = 0;      // draws that reused a stale matrix this frame
    std::uint32_t perf_cb_slots_used = 0;          // scene CB slots consumed this frame
    std::uint32_t perf_cb_slots_cap = 0;           // per-frame scene CB budget
    std::uint64_t perf_report_frames = 0;
    double perf_sum_frame_ms = 0.0;
    double perf_sum_gpu_ms = 0.0;
    double perf_max_frame_ms = 0.0;
    double perf_max_gpu_ms = 0.0;
    double perf_sum_streaming_ms = 0.0;
    double perf_sum_prep_ms = 0.0; // populated by app-side streaming logs when available
    double perf_sum_populate_ms = 0.0;
    double perf_sum_cull_ms = 0.0;
    double perf_sum_sort_ms = 0.0;
    double perf_sum_classify_ms = 0.0;
    double perf_sum_record_ms = 0.0;
    double perf_sum_submit_ms = 0.0;
    double perf_sum_present_ms = 0.0;
    double perf_sum_wait_texture_ms = 0.0;
    double perf_sum_wait_frame_ms = 0.0;
    std::uint64_t perf_sum_tested = 0;
    std::uint64_t perf_sum_visible = 0;
    std::uint64_t perf_sum_culled = 0;
    std::uint64_t perf_sum_tiles = 0;
    std::uint64_t perf_sum_tiles_visible = 0;
    std::uint64_t perf_sum_vertices = 0;
    std::uint64_t perf_sum_indices = 0;
    std::uint64_t perf_sum_geometry_bytes = 0;
    std::uint64_t perf_sum_batches = 0;
    std::uint64_t perf_sum_draws = 0;
    std::uint64_t perf_sum_vb_binds = 0;
    std::uint64_t perf_sum_instance_slots = 0;
    std::uint64_t perf_sum_instanced_draws = 0;
    std::uint64_t perf_last_draw_log_frame = 0;
    std::string perf_hotspots;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv_cpu{};
    D3D12_VIEWPORT viewport{};
    D3D12_RECT scissor{};
    ComPtr<ID3D12Resource> screenshot_readback;
    UINT screenshot_readback_width = 0;
    UINT screenshot_readback_height = 0;
    std::filesystem::path pending_screenshot_path;
};

// ---- Scene cache dirty marking (see HelloO3dRenderer::Impl::scene_epoch) ----------------------------
inline void scene_dirty(HelloO3dRenderer::Impl& d, const char* why) {
    ++d.scene_epoch;
    ++d.cull_epoch;
    d.scene_dirty_why = why;
}
// only the picture is stale (a texture, a material; chunks appended at the end are read as new anyway)
inline void scene_dirty_look(HelloO3dRenderer::Impl& d, const char* why) {
    ++d.scene_epoch;
    d.scene_dirty_why = why;
}
// The slots are given out anew: nothing waits for one any more.
inline void forget_late_textures(HelloO3dRenderer::Impl& d) {
    d.late_textures.clear();
    d.stand_in_slot = 0;
    d.night_slots.clear();
    d.load_now.clear();
}
// A descriptor was copied out of slot `from`: if that one still waits for its texture, so does the copy.
inline void late_copy(HelloO3dRenderer::Impl& d, const std::uint32_t from, const std::uint32_t to) {
    for (std::size_t i = 0, n = d.late_textures.size(); i < n; ++i) {
        if (d.late_textures[i].slot != from) continue;
        auto also = d.late_textures[i];
        also.slot = to;
        d.late_textures.push_back(std::move(also));
        return;
    }
}
// only this chunk changed (its matrix, visibility, look): the others' cull data stays
inline void scene_dirty_chunk(HelloO3dRenderer::Impl& d, std::size_t chunk, const char* why) {
    ++d.scene_epoch;
    d.scene_dirty_why = why;
    if (d.cull_touched.size() >= 16384u) { // (all of them then; also the bound when nobody reads the list)
        d.cull_touched.clear();
        ++d.cull_epoch;
    }
    d.cull_touched.push_back(chunk);
}
inline std::uint64_t highlight_term(std::size_t chunk, const GpuMeshChunk& c) {
    std::uint32_t w[4];
    std::memcpy(w, &c.highlight, 4);
    std::memcpy(w + 1, &c.highlight_r, 4);
    std::memcpy(w + 2, &c.highlight_g, 4);
    std::memcpy(w + 3, &c.highlight_b, 4);
    std::uint64_t h = (static_cast<std::uint64_t>(chunk) + 1ull) * 0x9E3779B97F4A7C15ull;
    h = (h ^ (h >> 29) ^ w[0] ^ (static_cast<std::uint64_t>(w[1]) << 32)) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 32) ^ w[2] ^ (static_cast<std::uint64_t>(w[3]) << 32)) * 0x94D049BB133111EBull;
    return h ^ (h >> 31);
}
inline std::uint64_t scene_hash_bytes(const void* p, std::size_t n, std::uint64_t h = 1469598103934665603ull) {
    const auto* b = static_cast<const unsigned char*>(p);
    for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
// Floats quantized to 1/1024 so slow drifts (sun, sidereal time) do not dirty every frame.
inline std::uint64_t scene_hash_floats_q(const float* v, std::size_t n, std::uint64_t h = 1469598103934665603ull) {
    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t q = static_cast<std::int64_t>(std::llround(static_cast<double>(v[i]) * 1024.0));
        h = scene_hash_bytes(&q, sizeof q, h);
    }
    return h;
}
// For values of the whole frame (light, sky, camera ...): no chunk changes with them, the cull data stays.
inline void scene_dirty_if(HelloO3dRenderer::Impl& d, std::uint64_t& last, std::uint64_t h, const char* why) {
    if (h == last) return;
    last = h;
    ++d.scene_epoch;
    d.scene_dirty_why = why;
}

bool ensure_csm_resources(HelloO3dRenderer::Impl& d);
void create_road_mirror(HelloO3dRenderer::Impl& d); // (GPU idle) with the scene's render targets
void write_road_mirror_cb(HelloO3dRenderer::Impl& d); // each full frame, into its ShadowCB copy
void surface_maps_reset(HelloO3dRenderer::Impl& d);   // the SRV slots start again (every texture is dropped)
void surface_maps_reload(HelloO3dRenderer::Impl& d);  // the texture quality changed: all maps read again
void draw_road_mirror_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, bool scene_rt,
                           float vp_w, float vp_h);
void update_csm_matrices(HelloO3dRenderer::Impl& d, int only_cascade = -1);
// only_cascade >= 0: that cascade alone this frame (the others keep their slice and matrix); -1 all stale ones
bool chunk_can_cast_shadow(const GpuMeshChunk& chunk);
void render_csm_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame_index,
                     int only_cascade = -1, bool serial = false, int also_cascade = -1);
void csm_end_frame_barrier(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd);
bool ensure_sky_resources(HelloO3dRenderer::Impl& d);
void release_scene_pipelines(HelloO3dRenderer::Impl& d); // (GPU idle) everything built for one MSAA / aniso setting
void draw_sky_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                   float vp_h, int whose = 0); // 0 the window's, 1 the live reflections', 2 the second view's
bool ensure_env_atlas(HelloO3dRenderer::Impl& d); // the live reflections, their pictures (device.cpp)
void bind_env_atlas(HelloO3dRenderer::Impl& d);   // their view, null while there are none
// one side just drawn, with its distances, to its place in the picture of the six (wet_mirror.cpp)
bool pack_env_side(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cl, int side, const DirectX::XMFLOAT4X4& vp_t, const float eye[3]);
void draw_water_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                     float vp_h);
void draw_precip_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                      float vp_h);
// the streets' water (street_water.cpp): its view (null while there is none), its new picture to the card, its surface
void bind_street_water(HelloO3dRenderer::Impl& d);
// the sky low over the horizon as a picture (sky.cpp), for what fades into it: its view; drawn anew each frame
void bind_haze_picture(HelloO3dRenderer::Impl& d);
void draw_haze_picture(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame);
// 0..1: how much of the sun's own disc the clouds hide from what mirrors it on a wet street (broken clouds: nothing)
inline float sun_clouded(const HelloO3dRenderer::Impl& d) {
    const float t = d.sw.env_set ? (std::clamp)((d.sw.env.cloud_cover - 0.5f) / 0.4f, 0.f, 1.f) : 0.f;
    return t * t * (3.f - 2.f * t);
}
void upload_street_water(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame);
// the photographed rooms (room_pictures.cpp): their view, null while there are none; their only copy to the card
void bind_room_pictures(HelloO3dRenderer::Impl& d);
void upload_room_pictures(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd);
void draw_street_water_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame);
void street_water_measured(HelloO3dRenderer::Impl& d, std::uint32_t frame, const UINT64* stamps, double freq);
void draw_shaft_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                     float vp_h);
bool shafts_after_resolve(const HelloO3dRenderer::Impl& d);
bool draw_shaft_pass_resolved(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                              float vp_h, D3D12_CPU_DESCRIPTOR_HANDLE rtv);
bool sw_create_water_precip_pipelines(HelloO3dRenderer::Impl& d);
void draw_corona_pass(HelloO3dRenderer::Impl& d, ID3D12GraphicsCommandList* cmd, std::uint32_t frame, float vp_w,
                      float vp_h);
ComPtr<ID3D12Resource> sw_upload_buffer(HelloO3dRenderer::Impl& d, const void* src, UINT bytes);
bool sw_compile(const char* src, const char* entry, const char* target, ComPtr<ID3DBlob>& out);
void sw_default_pso_desc(HelloO3dRenderer::Impl& d, D3D12_GRAPHICS_PIPELINE_STATE_DESC& pso);
ComPtr<ID3D12PipelineState> sw_make_pso(HelloO3dRenderer::Impl& d, const char* body, const char* vs_entry,
                                        const char* ps_entry, D3D12_GRAPHICS_PIPELINE_STATE_DESC& pso);
D3D12_GPU_VIRTUAL_ADDRESS sw_bind_common(HelloO3dRenderer::Impl& d, std::uint32_t frame, std::uint32_t pass,
                                         float vp_w, float vp_h);

} // namespace omsi::gfx::dx12
