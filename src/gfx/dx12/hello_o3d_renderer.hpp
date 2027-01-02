#pragma once

#include "omsi/graphics_settings.hpp"

#include <cstdint>
#include <filesystem>

#include "f4f23ma/math.hpp"
#include "omsi/model_cfg_types.hpp"
#include "omsi/o3d_format.hpp"
#include "omsi/visible_runtime.hpp"

#include <cstddef>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::o3d {
class MappedO3D;
}

struct HWND__;
struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12GraphicsCommandList;
struct ID3D12CommandList;
struct ID3D12Resource;

namespace omsi::ui {
class ImGuiOverlay;
class UltralightOverlay;
}

namespace omsi::gfx::dx12 {

struct MaterialDrawBatch;
struct GpuMeshChunk;

struct LoadedMeshChunkInfo {
    std::string mesh_file;
    std::optional<std::string> mouseevent_var;
    std::optional<std::string> visible_var;
    int visible_required = 0;
    bool visible = true;
    float bbox_min[3]{};
    float bbox_max[3]{};
};

// OpenOMSI omsi-render RenderPhase::DRAW_ORDER.
enum class WorldRenderPhase : std::uint8_t {
    PreSurface = 0,
    Terrain = 1,
    Surface = 2,
    Spline = 3,
    OnSurface = 4,
    BeforeNormal = 5,
    Normal = 6,
    Layer1 = 7,
    Layer3 = 8,
    Layer4 = 9,
};

/// The other pictures of a .x part's [matl]: its texture's own alpha only says how much it mirrors when there is a
/// [matl_transmap], whose alpha is the transparency then. The night one glows in the dark ([matl_nightmap], or the same
/// file in a `night` folder); `lightmap`: it is a [matl_lightmap], laid on the light instead.
struct ProcMaterialMaps {
    std::filesystem::path transmap_path;
    std::filesystem::path nightmap_path;
    bool lightmap = false;
    std::filesystem::path envmap_path;
    float envmap_strength = 0.f;
};

/// One material draw inside a merged procedural chunk (splines: N strips → 1 VB/IB).
struct ProcMeshSubrange {
    std::uint32_t index_start = 0;
    std::uint32_t index_count = 0;
    std::filesystem::path texture_path;
    std::uint8_t alpha_mode = 0;
    int text_texture_index = -1;
    // BeamNG materials (optional): extra maps + detail tiling; solid colour when there is no albedo map.
    std::filesystem::path normal_path;
    std::filesystem::path detail_path;
    std::filesystem::path detail_normal_path;
    float detail_scale = 0.f;
    float detail_scale_y = 0.f; // 0 = same as detail_scale
    bool has_solid = false;
    float solid_rgba[4]{1.f, 1.f, 1.f, 1.f};
    // Opacity-mask material (tyre marks / decals): t0 = mask texture, t1 = 1x1 solid tint, alpha = opacityFactor.
    // With a colorMap present, the mask is bound to t7 and multiplies the colour alpha instead.
    std::filesystem::path mask_path;
    float mask_tint[4]{1.f, 1.f, 1.f, 1.f};
    // Alias of mask_path (same value) for callers that fill it by another name.
    std::filesystem::path mask;
    // BeamNG stage0 params, same values as mask_tint rgb/a but named explicitly:
    // rgb = baseColorFactor (applied to the colorMap), opacity_factor = opacityFactor.
    float base_color[4]{1.f, 1.f, 1.f, 1.f};
    float opacity_factor = 1.f;
    // BeamNG alphaRef (0..255 in materials.json) → PS discard threshold (default 127 = 0.5).
    int alpha_ref = 127;
    // BeamNG doubleSided: draw with CULL_NONE PSOs (leaves, bus-stop glass, grass billboards).
    bool double_sided = false;
    // BeamNG detailDistances far edge in metres; 0 = keep the legacy 80 m fade.
    float detail_distance = 0.f;
};

// Luna-style DX12 renderer for a single .o3d mesh (same pipeline as HelloCubeRenderer).
class HelloO3dRenderer {
  public:
    static constexpr std::uint32_t kSwapchainBuffers = 3;

public:
    HelloO3dRenderer() = default;
    ~HelloO3dRenderer();

    HelloO3dRenderer(const HelloO3dRenderer&) = delete;
    HelloO3dRenderer& operator=(const HelloO3dRenderer&) = delete;

    bool initialize(HWND__* hwnd, std::uint32_t width, std::uint32_t height, bool clip_x_mirrored = false);
    bool load_o3d(const omsi::o3d::MappedO3D& source,
                  const omsi::model_cfg::ModelCfgMeshEntry* cfg_mesh = nullptr);
    bool load_model_cfg(const omsi::model_cfg::ModelCfgDocument& cfg);
    void apply_mesh_visibility(
        const std::function<bool(const omsi::model_cfg::ModelCfgMeshEntry&)>& is_visible);
    void apply_visible_runtime(const omsi::model_cfg::ModelCfgDocument& cfg, const omsi::visible::VisibleRuntime& rt);
    [[nodiscard]] std::vector<LoadedMeshChunkInfo> chunk_info() const;
    // the [mouseevent] trigger of one chunk (a cab button / switch), none when it has no such event
    [[nodiscard]] std::optional<std::string> chunk_mouseevent(std::size_t chunk) const;
    // require_mouseevent: bus/viewer mesh clicks. Editor: false + optional allow-list (SCO/SLI chunks).
    [[nodiscard]] std::optional<std::size_t> pick_chunk(float mouse_x, float mouse_y, std::uint32_t fb_width,
                                                        std::uint32_t fb_height,
                                                        const float view_proj_transposed[16],
                                                        bool require_mouseevent = true,
                                                        const std::size_t* allowed_chunks = nullptr,
                                                        std::size_t allowed_count = 0,
                                                        float* out_t = nullptr) const;
    // Vertical/world ray vs visible mesh triangles. Returns world-space hit Z (nearest along ray).
    // exclude_chunks: skip draft object / markers while placing.
    [[nodiscard]] std::optional<float> pick_surface_hit_z(float ox, float oy, float oz, float dx, float dy,
                                                          float dz, const std::size_t* exclude_chunks = nullptr,
                                                          std::size_t exclude_count = 0, float* out_t = nullptr) const;
    // Same, plus the hit triangle's three corners in world space (x,y,z ×3): snap to vertex / edge / face.
    [[nodiscard]] std::optional<float> pick_surface_hit_tri(float ox, float oy, float oz, float dx, float dy, float dz,
                                                            const std::size_t* exclude_chunks, std::size_t exclude_count,
                                                            float out_tri[9], float* out_t = nullptr) const;
    // The texture file drawn at the point the ray hits first (eyedropper); empty = nothing there or no texture.
    [[nodiscard]] std::filesystem::path pick_surface_texture(float ox, float oy, float oz, float dx, float dy, float dz,
                                                             const std::size_t* exclude_chunks, std::size_t exclude_count,
                                                             std::size_t* out_chunk = nullptr) const;
    void set_world_view_proj(const float world_view_proj_transposed[16]);
    // Right after set_world_view_proj: the same view turned about an eye at 0, and the eye's place in two parts
    // (place = hi + lo). Meshes are then placed against the eye and not against the map's origin: kilometres away a float
    // is half a millimetre wide, and a dashboard 60 cm from the eye shivered. Counts until the next set_world_view_proj.
    void set_view_exact(const float view_rot_proj_transposed[16], const float eye_hi[3], const float eye_lo[3]);
    // What the floats of the chunk's place leave out (m): place = translation of its world matrix + this. Call it after
    // set_chunk_world_matrix; it is for that place only.
    void set_chunk_world_lo(std::size_t chunk_index, float x, float y, float z);
    void set_camera_world_pos(float x, float y, float z);
    // Render-only distance cull (metres; 0 = disabled). Terrain is never distance-culled.
    void set_cull_max_distance(float metres);
    /// Skip drawing chunks whose projected size is < pct % of screen height (0 = off). Cheap per-chunk test.
    void set_min_screen_size_pct(float pct);
    // Monitor vertical sync (DXGI Present sync interval 0/1).
    void set_vsync(bool enabled);
    [[nodiscard]] bool vsync() const;
    /// Terrain tile LOD: the tile under the camera keeps full quality, neighbouring heavy tiles switch to
    /// index-only clustered LODs (ring 1..4). Default on. Heights/pick/objects never see the LOD mesh.
    void set_terrain_lod_enabled(bool on);
    /// Look direction (unit) + vertical FOV / aspect for CSM cascade frustum fit.
    void set_camera_view(float fwd_x, float fwd_y, float fwd_z, float aspect, float fov_y_rad);
    /// PSSM cascade far (meters). Recomputes 3 splits with λ=0.5; default ~300 m when visual radius unset.
    void set_csm_far_distance(float far_m);
    // Scene fog strength (1 = the default distance fog, 0 = none): Ajustes > Graficos > Niebla.
    void set_fog_scale(float scale);
    void set_chunk_fixed_lit(std::size_t chunk_index, bool fixed_lit);
    void set_chunk_path_rail(std::size_t chunk_index, bool rail);
    // A path rail's vertices kept on the CPU (its indices are the pick copy): rails that look the same are then
    // drawn merged, a few draws per 128 m cell instead of one per rail. Dropped when the mesh is replaced.
    void set_chunk_merge_vertices(std::size_t chunk_index, const omsi::o3d::Vertex* vertices, std::uint32_t count);
    void mark_texture_slot_ignore_season(std::uint32_t slot);
    // Coarse frustum bins: WC row size (not 300 m). Origin is editor-space SW of the cell at (0,0).
    void set_tile_cull_cell(float origin_x, float origin_y, float width_m, float height_m);
    void set_chunk_world_matrices(const std::vector<std::array<float, 16>>& matrices_transposed);
    void set_axis_gizmo_matrices(const float view_proj_transposed[16]);
    void set_pending_screenshot(const std::filesystem::path& path);
    bool upload_ground_plane(float center_x, float center_y, float z, float half_extent_x, float half_extent_y);
    // Blender-style tile mesh in local OMSI Z-up space (origin 0,0,0). Same draw path as ground plane / bus.
    bool upload_terrain_mesh(const omsi::o3d::Vertex* vertices, std::uint32_t vertex_count,
                             const std::uint32_t* indices, std::uint32_t index_count,
                             const std::filesystem::path& texture_path = {});
    // Append another .o3d without clearing existing chunks (map editor instances).
    // Optional cfg_mesh supplies [matl]/[matl_alpha] from .sco / model.cfg (decals, glass).
    bool append_o3d(const omsi::o3d::MappedO3D& source,
                    const omsi::model_cfg::ModelCfgMeshEntry* cfg_mesh = nullptr,
                    const std::vector<omsi::o3d::Vertex>* vertex_override = nullptr,
                    const std::filesystem::path& texture_owner = {}); // (its .sco: resolve_object_texture)
    // Procedural mesh chunk (tree billboards / splines / terrain) with optional OMSI alpha mode (0/1/2).
    bool append_textured_mesh(const omsi::o3d::Vertex* vertices, std::uint32_t vertex_count,
                              const std::uint32_t* indices, std::uint32_t index_count,
                              const std::filesystem::path& texture_path, std::uint8_t alpha_mode = 0,
                              int text_texture_index = -1, const float* solid_rgba = nullptr,
                              const float* emissive_rgb = nullptr, const ProcMaterialMaps* maps = nullptr);
    // Several materials / index ranges sharing one VB+IB (stream spline upload).
    bool append_textured_mesh_merged(const omsi::o3d::Vertex* vertices, std::uint32_t vertex_count,
                                     const std::uint32_t* indices, std::uint32_t index_count,
                                     const std::vector<ProcMeshSubrange>& subranges);
    // Bind file textures into SRV cache (batched upload list). Call before bulk spline GPU upload.
    void ensure_texture_files_resident(const std::vector<std::filesystem::path>& paths);
    // Submit batched COPY-queue VB/IB uploads (safe to call outside render; no CPU wait on GPU).
    void flush_batched_mesh_uploads();
    // Rebuild VB/IB of an existing procedural chunk (spline remesh).
    // Empty texture_path → untextured preview mesh (does not keep prior textures).
    // wait_gpu=false for live editor preview (avoids fence hitch every mouse move).
    bool replace_textured_mesh(std::size_t chunk_index, const omsi::o3d::Vertex* vertices,
                               std::uint32_t vertex_count, const std::uint32_t* indices,
                               std::uint32_t index_count, const std::filesystem::path& texture_path,
                               std::uint8_t alpha_mode = 0, bool wait_gpu = true, bool wireframe = false,
                               bool force_tex = false);
    // Reset upload allocator if copy/tex fences are done (start of frame). Never wait here.
    void flush_deferred_upload_reset();
    // Copy a cached file albedo SRV into an ImGui descriptor. false = not bound yet.
    bool copy_file_texture_srv(const std::filesystem::path& path, std::uint64_t dst_cpu_ptr);
    // Frees a texture loaded by copy_file_texture_srv once the frames in flight are done with it (big one-off
    // images such as Street View panoramas; scenery textures stay cached). Its descriptor slot is not reused.
    void release_file_texture(const std::filesystem::path& path);
    // Share VB/IB/SRVs of an existing chunk (same .o3d GPU mesh, new world matrix).
    [[nodiscard]] std::optional<std::size_t> clone_chunk(std::size_t src_chunk_index);
    // VB+IB present and at least one draw batch (false after release_chunk_gpu).
    [[nodiscard]] bool chunk_has_gpu(std::size_t chunk_index) const;
    [[nodiscard]] std::string chunk_debug_line(std::size_t chunk_index) const;
    void clear_meshes();
    void clear_ground();
    [[nodiscard]] bool is_gpu_idle() const;
    void translate_chunk(std::size_t chunk_index, float dx, float dy, float dz);
    void set_chunk_world_matrix(std::size_t chunk_index, const float world_transposed[16]);
    // The chunk's current world matrix (transposed, as set_chunk_world_matrix takes it). False: no such chunk.
    [[nodiscard]] bool chunk_world_transposed(std::size_t chunk_index, float out[16]) const;
    // What the chunk covers of the ground where it stands now (its box, turned and scaled). False: no such chunk, no box.
    [[nodiscard]] bool chunk_world_box_xy(std::size_t chunk_index, float out_min[2], float out_max[2]) const;
    void set_chunk_visible(std::size_t chunk_index, bool visible);
    // Vegetation (tree billboards): vertex wind sway + tilted, translucent lighting.
    void set_chunk_wind_sway(std::size_t chunk_index, bool on);
    // The driven bus, a box a section (at most 4; world, metres): plants bend out of them and scenery is not drawn inside
    // (bus_brush_hlsl.inc). n = 0: none.
    struct BusBox {
        float centre[3];
        float forward[2];            // unit, along the ground
        float half[3];               // across, along, up
        float rise_along, rise_across; // metres up for each metre forward / to the right
        float speed;                 // m/s, backwards below 0
    };
    void set_bus_boxes(const BusBox* boxes, int n);
    // The plants made as meshes (no [tree] boards) whose box meets this one: 6 floats each, its least and its greatest x, y, z.
    int plants_near(const float box_min[3], const float box_max[3], float* out, int cap) const;
    // a tree's boards: a crown with depth is made of their picture for the trees near by (tree_crown.cpp)
    void grow_tree_crown(std::size_t chunk_index, const std::filesystem::path& picture);
    // its object's number: what makes this tree's crown unlike the next one's (0: as the picture says)
    void set_chunk_tree_seed(std::size_t chunk_index, std::int32_t object_id);
    // a mesh of the player's bus: its own headlight pools (SceneLight interior = -1) do not light it
    void set_chunk_vehicle_self(std::size_t chunk_index, bool on);
    // [smoothskin]: a skinned chunk's vertices as its bones hold them now (6 floats each: position, normal, in the
    // file's vertex order and the mesh's frame). The uvs stay. False when the chunk is not skinned or counts differ.
    bool update_chunk_skin(std::size_t chunk_index, const float* pos_nrm6, std::uint32_t count);
    // its vertices as they were put up (nullptr: not skinned)
    [[nodiscard]] const std::vector<omsi::o3d::Vertex>* chunk_skin_base(std::size_t chunk_index) const;
    // A merged mesh that is a person: drawn, culled and shadowed like an object (not like the strips of a road), never
    // picked by its triangles. `own` (its vertices): it gets a skin of its own, moved by update_chunk_skin.
    bool make_chunk_person(std::size_t chunk_index, const omsi::o3d::Vertex* own, std::uint32_t count);
    // Both sides of every batch (vehicle meshes: some .o3d are wound inside out - openOMSI turns those round -
    // and drawn one-sided their front showed nothing: AI car bodies, parts of buses).
    void set_chunk_double_sided(std::size_t chunk_index, bool on);
    // A vehicle's [matl_alpha] 2 materials (glass in the body texture): the opaque texels drawn with depth in
    // the opaque phase, only the translucent ones blended (all blended without depth, bodies looked like glass).
    void set_chunk_split_blend(std::size_t chunk_index, bool on);
    // Editor helper meshes by kind: kEditorHelperOnlyEditor ([onlyeditor] objects, entrypoints - Vista > objetos
    // onlyeditor), kEditorHelperCarpark (carpark boxes - hidden under the real parked cars unless Show carpark).
    // A chunk is drawn only while every kind it has is in the shown mask. 0 = an ordinary mesh.
    static constexpr std::uint8_t kEditorHelperOnlyEditor = 1, kEditorHelperCarpark = 2;
    void set_chunk_editor_helper(std::size_t chunk_index, std::uint8_t kinds);
    [[nodiscard]] std::uint8_t chunk_editor_helper(std::size_t chunk_index) const;
    void set_editor_helper_mask(std::uint8_t shown_kinds);
    // Per frame: night blend 0..1 (OMSI nightmaps fade in) and wind vector in m/s (world XY).
    void set_scene_night_wind(float night_blend, float wind_x_ms, float wind_y_ms);
    // Mark/unmark a chunk as terrain: terrain chunks are never cut by the render-distance cull
    // (meta.mesh_file = "__oo_terrain__") and use the terrain pipeline bias.
    void set_chunk_terrain(std::size_t chunk_index, bool on);
    // Override the terrain-LOD (vertex clustering) candidate flag decided at upload time.
    // BeamNG TSStatic prototypes call this with `false`: a big city / road-system mesh is not a survey tile.
    void set_chunk_lod_capable(std::size_t chunk_index, bool capable);
    /// Terrain tile detail: attach a second (cut) mesh to a chunk whose own mesh is the cheap uncut grid. The detail is
    /// drawn only while the chunk's tile is within `ring_max` tiles (Chebyshev) of the camera, and the base mesh is
    /// then drawn behind it as an underlay (not if `alone`: the detail brings its own). Reuses the chunk's
    /// texture/material. Returns false on upload failure.
    bool set_chunk_detail_mesh(std::size_t chunk_index, const omsi::o3d::Vertex* vertices, std::uint32_t vertex_count,
                               const std::uint32_t* indices, std::uint32_t index_count, int ring_max,
                               bool alone = false);
    void clear_chunk_detail(std::size_t chunk_index);
    [[nodiscard]] bool chunk_has_detail(std::size_t chunk_index) const;
    /// Chebyshev tile distance from the camera to the chunk's tile (300 m tiles); -1 if unknown.
    [[nodiscard]] int chunk_camera_ring(std::size_t chunk_index) const;
    // Exempt a chunk from the projected-size cull (set_min_screen_size_pct) in the draw pass: used by the
    // BeamNG backend for TSStatic / forest / ground-cover chunks, whose visibility is decided app side by the
    // load radius. Clones (clone_chunk) inherit the flag. Does NOT enable the cluster LOD.
    void set_chunk_no_size_cull(std::size_t chunk_index, bool exempt);
    // Multiplies the projected-size threshold for one chunk (> 1: hidden while still bigger on screen).
    void set_chunk_size_cull_scale(std::size_t chunk_index, float scale);
    /// Free VB/IB GPU memory; hide chunk. Safe on already-released indices.
    void release_chunk_gpu(std::size_t chunk_index);
    /// Drain graphics + copy queues before reusing upload allocators.
    void wait_gpu_idle_for_upload(const char* reason = "unspecified");
    // [rendertype] presurface: TMap pass 0 (before terrain). Normal Z, hole writes depth.
    void set_chunk_presurface(std::size_t chunk_index, bool enabled);
    void set_chunk_render_phase(std::size_t chunk_index, WorldRenderPhase phase, bool surface_bias,
                                bool decal);
    // Map editor: skip OMSI shadow-decal pass (huge draw-call win for scenery).
    void set_draw_shadow_decals(bool enabled);
    // Map editor: freeze the sun shadow cascades (no redraw) while objects are being moved; unfreezing redraws
    // every cascade once. Thousands of selected objects moving made every frame redraw the shadow maps.
    void set_shadow_updates_paused(bool paused);
    // Hover/select tint: amount 0..1, RGB target (default light yellow).
    void set_chunk_highlight(std::size_t chunk_index, float amount, float r = 1.f, float g = 0.95f,
                             float b = 0.55f);
    // Per-chunk opacity 0..1 (editor mesh opacity slider). Forces alpha blend when < 1.
    void set_chunk_opacity(std::size_t chunk_index, float opacity);
    void set_chunk_invert_color(std::size_t chunk_index, bool invert);
    void set_chunk_wireframe(std::size_t chunk_index, bool wireframe);
    [[nodiscard]] bool chunk_has_uv_vars(std::size_t chunk_index) const;
    void apply_chunk_uv_vars(std::size_t chunk_index, const std::function<float(const std::string&)>& get);
    // Replace albedo of [useTextTexture] batches (unique SRV per instance). RGBA8, top-down.
    bool replace_chunk_albedo_rgba(std::size_t chunk_index, const std::uint8_t* rgba, std::uint32_t width,
                                   std::uint32_t height, int text_texture_index = -1);
    // The picture n a vehicle's script draws ([scripttexture]), on this chunk's slots that show it ([useScriptTexture] n,
    // [matl_transmap] \S:n). make_script_picture: on a worker, with its mips. False: no upload list free, try again.
    [[nodiscard]] static std::shared_ptr<const void> make_script_picture(std::vector<std::uint8_t> rgba, std::uint32_t width,
                                                                         std::uint32_t height);
    bool set_chunk_script_picture(std::size_t chunk_index, int n, const std::shared_ptr<const void>& picture);
    static constexpr int kScriptTextureBase = 1000; // [useScriptTexture] n among the text texture indices
    // [matl_freetex]: swap instance albedo (unique SRV). texture_key empty = all freetex batches.
    bool replace_chunk_albedo_file(std::size_t chunk_index, const std::filesystem::path& path,
                                   std::string_view texture_key = {});
    // Embedded O3D albedo for a [matl_change] freetex key (`mc:<id>`).
    [[nodiscard]] std::string chunk_freetex_original(std::size_t chunk_index,
                                                     std::string_view texture_key) const;
    // [matl_change] on one chunk only (clones share the source's texture slots): the slot `texture_key`
    // shows `path` (empty: its own texture again). Each (slot, texture) table is uploaded once and reused,
    // so lamps that blink cost a pointer swap, and one AI car's brake lights leave the others alone.
    // target: 0 = the albedo (t0); 2 = a [matl_item] night map at the night slot, glowing while set (by day
    // too); 3 = a [matl_item] light map there, fully lit while set. An empty path restores the slot's own.
    bool set_chunk_freetex_variant(std::size_t chunk_index, std::string_view texture_key,
                                   const std::filesystem::path& path, int target = 0);
    // whether that variant's table is up already (setting it is then only a pointer swap)
    [[nodiscard]] bool chunk_freetex_variant_ready(std::size_t chunk_index, std::string_view texture_key,
                                                   const std::filesystem::path& path, int target = 0) const;
    // Re-upload file-backed albedo/env (same SRV slots) after set_texture_max_edge. Skips OFT text.
    bool reload_file_textures();
    /// Queue all file-backed slots for season/night path rebind (no sync GPU walk).
    void begin_season_texture_rebind();
    /// Re-resolve + upload up to max_n slots this frame. Returns how many were touched.
    int pump_season_texture_rebinds(int max_n = 3);
    // Once a frame: textures far from everything let go of their largest level while the video memory is short, and
    // get it back on coming closer (far_textures.cpp).
    void pump_far_textures();
    // Textures of meshes created while every texture upload list was in flight (drawn white until then):
    // loaded into their descriptor slot later, a few a frame. Returns how many went up.
    int pump_late_textures(int max_n = 4);
    // This texture file is on the GPU already.
    [[nodiscard]] bool texture_file_resident(const std::filesystem::path& path) const;
    // This frame's share of texture uploads is not used up yet (what goes over it comes through pump_late_textures).
    [[nodiscard]] bool texture_budget_left() const;
    // A mesh may go up before its textures are read: they come through pump_late_textures, which is running.
    [[nodiscard]] bool textures_come_later() const;
    // How many textures pump_late_textures still waits for.
    [[nodiscard]] std::size_t late_texture_count() const;
    // One of these chunks still waits for a texture of its own in pump_late_textures (it would show white).
    [[nodiscard]] bool chunk_textures_late(const std::vector<std::size_t>& chunks) const;
    // Drop GPU+CPU cache entries so an overwritten file (e.g. ground_paint.bmp) reloads.
    void invalidate_texture_path(const std::filesystem::path& path);
    void clear_chunk_highlights();

    // OMSI light_enh / maplight editor preview (up to 4 nearest lights).
    struct SceneLight {
        float x = 0.f, y = 0.f, z = 0.f;
        float range = 12.f;
        float r = 1.f, g = 1.f, b = 1.f;
        float intensity = 1.f;
        // 1 = a vehicle's [interiorlight]: lights only the meshes with an [illumination_interior] (its saloon),
        // never the world outside nor the vehicle's own body (it shone through the roof onto the street).
        // -1 = the player's bus's own headlight pool: lights the world, never the bus itself (nor any saloon)
        float interior = 0.f;
    };
    void set_scene_lights(const SceneLight* lights, int count, float ambient_scale = 1.f);
    /// Vehicle lamp coronas ([light_enh] / [light_enh_2]) drawn this frame: 10 floats each as the FFI gives them
    /// (x y z, axis x y z - 0: all round -, r g b, size), times `strength`. Glows only: they light nothing.
    void set_vehicle_coronas(const float* lamps10, int count, float strength);
    /// Bus mirrors as OMSI / openOMSI draw them: the views of the vehicle's [add_camera_reflexion] cameras, each
    /// drawn into a small texture that the meshes whose texture is "reflexionN" show (unlit). `draw_index` = the
    /// one mirror redrawn this frame (round robin, as OMSI takes turns), -1 none; count 0 = no mirrors.
    struct MirrorView {
        float view_proj_transposed[16]{}; // same convention as set_world_view_proj (reverse-Z)
        float eye[3]{};
        float range = 300.f; // objects farther than this from the eye are left out of the mirror
    };
    void hold_mirror_views(); // none drawn, the last pictures kept
    void set_mirror_views(const MirrorView* views, int count, int draw_index);
    /// The editor's second view: the scene from another camera into a square texture of `px`, redrawn at most every
    /// `every` full frames. Call every frame it is on; null turns it off and gives its memory back.
    void set_second_view(const MirrorView* view, int px, int every, bool sky);
    [[nodiscard]] ID3D12Resource* second_view_texture() const; // null until it has a picture
    /// The command lists of another window, after render(): whatever waits for the frame just drawn waits for them too.
    void submit_extra(ID3D12CommandList* list);
    [[nodiscard]] std::uint32_t last_frame_slot() const { return last_drawn_frame_index_; }
    /// Directional sun (OMSI Z-up) + optional cascaded shadow maps (staggered, toggleable).
    void set_sun_lighting(float dir_x, float dir_y, float dir_z, float color_r, float color_g, float color_b,
                          bool enable_shadows, std::uint32_t shadow_map_size = 1024);
    void set_clear_color(float r, float g, float b);
    /// OpenOMSI/OMSI sky dome (Z-up gradient + sun disk). Call each frame with sky::evaluate().
    void set_sky_visuals(float zenith_r, float zenith_g, float zenith_b, float horizon_r, float horizon_g,
                         float horizon_b, float sun_dir_x, float sun_dir_y, float sun_dir_z, float sun_r,
                         float sun_g, float sun_b, float sun_intensity, bool enabled = true);

    /// Full OMSI environment for one frame: sky textures (himmel day/dusk/night), clouds, sun/moon, stars,
    /// weather (cloud cover/type, precipitation, fog/haze, wind). Cheap per frame (constant data only); the
    /// textures are loaded once on the first call (decoded on worker threads).
    struct SkyEnvironment {
        std::filesystem::path asset_root;   // OMSI install root (Texture\, helper\)
        float sun_dir[3] = {0.4f, 0.22f, 0.88f};
        float sun_color[3] = {1.f, 0.95f, 0.75f};
        float sun_intensity = 1.f;          // 0 when the sun is below the horizon
        float moon_dir[3] = {-0.4f, -0.22f, 0.5f};
        float moon_intensity = 0.f;
        float day_w = 1.f, dusk_w = 0.f, night_w = 0.f; // himmel texture blend (OMSI sky_w_*)
        float sun_alt_deg = 45.f;
        float star_brightness = 0.f;        // 0 day … 1 night (OMSI night_blend)
        float lst_rad = 0.f, lat_rad = 0.9f;
        float cloud_cover = 0.f;            // 0..1
        int cloud_type = 0;                 // omsi::sky::CloudType
        float cloud_base_m = 0.f;
        float cloud_wind_to_rad = 0.f;      // direction the clouds move toward (azimuth from north)
        float cloud_wind_speed = 0.f;       // m/s
        float fog_rgb[3] = {0.7f, 0.77f, 0.87f};
        float fog_density = 0.f;            // 1/m (exp fog for water)
        float haze = 0.f;                   // 0..1 horizon haze
        int precip_type = 0;                // 0 none, 1 rain, 2 snow
        float precip_intensity = 0.f;       // 0..1
        // the player's vehicle as a roof for the rain / snow: no drop inside its box (or under it)
        bool shelter_on = false;
        float shelter_c[3] = {0.f, 0.f, 0.f};    // box centre (world)
        float shelter_half[3] = {0.f, 0.f, 0.f}; // half sizes: across, along, up
        float shelter_fwd[2] = {0.f, 1.f};       // its length's direction (xy, unit)
        // editor orbit view: the rain / snow column round this point (the one looked at), not round the eye
        bool precip_center_on = false;
        float precip_center[3] = {0.f, 0.f, 0.f};
        float precip_radius = 40.f;
        float cloud_brightness = 1.f;
        float god_ray_strength = 0.f;       // 0 = off; light shafts need sun shadows (CSM) enabled
        bool shaft_plus = false;            // false = Normal (8 steps), true = Plus (32 steps, stronger scatter)
        float ground_z = -1.0e9f;           // ground height for the light shafts (downward rays end there)
        bool shaft_debug = false;           // OMSI_SHAFT_DEBUG=1: output raw shadow visibility instead of scatter
    };
    void set_sky_environment(const SkyEnvironment& env);
    // Rain on the roads: 0 dry .. 1 soaked (the road textures darken and mirror sky, sun and lamps).
    void set_rain_wetness(float wetness);
    // The rain's water on the streets (mod_street_water): n x n cells of (height of the water, depth, foam, roof), then
    // a row that begins with (x and y of the corner, cell, 1). blocks: the squares of 16 cells with water deep enough
    // for a surface (x | y << 8). null = none: the road shows the puddles painted by noise.
    struct StreetWaterPicture {
        int n = 0;
        std::vector<float> texels;
        std::vector<float> flow; // m/s, x and y, of every 4 x 4 cells (not drawn: for who stands in it)
        std::vector<std::uint16_t> blocks;
        float deepest = 0.f;
        double volume = 0.0;
    };
    struct StreetWaterDrop { // what a wheel throws up
        float x, y, z, size, vx, vy, vz, alpha;
    };
    void set_street_water(std::shared_ptr<const StreetWaterPicture> picture, const StreetWaterDrop* drops, std::uint32_t count);
    // The weather on the player's vehicle's windows (rain_glass_hlsl.inc): how it moves, and the mist on their inner side
    struct WindowWeather {
        float vel[2] = {0.f, 0.f};           // m/s against the air, world xy
        float heading_rad = 0.f;
        float mist[3] = {0.f, 0.f, 0.f};     // optical depth: windscreen, sides, rear
        float defrost = 0.f;                 // 0..1 of the windscreen cleared
        bool eye_inside = false;
    };
    void set_window_weather(const WindowWeather& w);
    // Relief of single textures (relief_texture_key -> 0..7), over Ajustes > Graficos > Relieve.
    void set_relief_textures(const std::vector<std::pair<std::string, int>>& levels);

    // Material maps of the textures (o3d/surface_maps.cpp): <texture>_nn, _height, _orm ... beside the texture, or in
    // the given folders, are found by themselves; these are for what just changed.
    struct MaterialMapFiles {
        std::filesystem::path normal, height, orm;           // orm: occlusion, roughness, metal in r, g, b
        std::filesystem::path occlusion, roughness, metal; // each on its own, when there is no orm
    };
    // Maps shown before they are saved (texture, its files); an empty list goes back to the saved ones.
    void set_material_map_preview(const std::vector<std::pair<std::filesystem::path, MaterialMapFiles>>& maps);
    // Looks for the maps of these textures again (empty: of all).
    void reload_material_maps(const std::vector<std::filesystem::path>& textures);
    void set_material_map_folders(std::vector<std::filesystem::path> folders); // before the first texture is loaded
    // 0 the scene shows none for this texture, 1 on their way, 2 shown
    [[nodiscard]] int material_map_state(const std::filesystem::path& texture) const;
    // the relief level (0..7) its maps were made with, -1 without maps
    [[nodiscard]] int material_map_level(const std::filesystem::path& texture) const;

    /// Water tiles (OMSI TFileWater): one quad per tile, world-space origin and size, corner heights in
    /// file order (x0,y0)(x1,y0)(x0,y1)(x1,y1). Rebuilt only when called (call on change).
    struct WaterQuad {
        float origin_x = 0.f, origin_y = 0.f, size_m = 0.f;
        float h[4]{0.f, 0.f, 0.f, 0.f};
    };
    void set_water_quads(const WaterQuad* quads, std::uint32_t count);
    // The same surface over any triangles: x, y, z, u, v per corner (BeamNG's seas, ponds and rivers).
    void set_water_mesh(const float* xyzuv, std::uint32_t n_verts, const std::uint32_t* inds, std::uint32_t n_inds);
    // Screen-space NDC overlay (DX12 flip model: GDI cannot draw over the swapchain).
    void set_screen_rect_overlay(float fb_x0, float fb_y0, float fb_x1, float fb_y1, float fb_w, float fb_h,
                                 bool enabled);
    [[nodiscard]] std::size_t chunk_count() const;
    // CPU-side resource footprint for MEM60 diagnostics (pick buffers, SRV slots, caches).
    struct ResourceDiag {
        std::size_t chunks = 0;
        std::size_t chunks_with_gpu = 0;
        std::size_t srv_next = 0;
        std::size_t texture_cache = 0;
        std::size_t pick_bytes = 0;
        std::size_t tex_slots = 0;
        std::size_t upload_scratch = 0;
    };
    [[nodiscard]] ResourceDiag resource_diag() const;

    // GPU timestamps (EndQuery, resolved after the slot's fence — no extra CPU stall).
    // Stamps: 0=scene start, 1=after geometry, 2=after ImGui/Ultralight (before Present).
    // 3.. = after the depth prepass, terrain, opaque, alpha, decals + rails, water + effects, resolve; 10, 11 = shadow maps;
    // 13 = the look; 14..17 = the streets' water (street_water.cpp).
    static constexpr std::uint32_t kGpuStampCount = 18;
    struct GpuTiming {
        double gpu_scene_ms = 0.0;
        double gpu_ui_ms = 0.0;
        double gpu_total_ms = 0.0;
        double cpu_wait_fence_ms = 0.0;
        double cpu_wait_tex_ms = 0.0;
        double cpu_populate_ms = 0.0;
        double cpu_cull_ms = 0.0;
        double cpu_record_ms = 0.0;
        double cpu_submit_ms = 0.0;
        double cpu_present_ms = 0.0;
        std::uint64_t draws = 0;
        std::uint64_t visible_chunks = 0;
        std::uint64_t culled_chunks = 0;
        const char* bound = "unknown";
    };
    [[nodiscard]] GpuTiming last_gpu_timing() const;
    void resize(std::uint32_t width, std::uint32_t height);
    // Waits until the screen has room for one more picture. Call it at the start of a frame, before the clock and the
    // input are read: frames start evenly and what they show is fresh. Once a frame; render() does it when nobody did.
    void wait_frame_slot();
    void render();
    bool save_screenshot_bmp(const std::filesystem::path& path);
    void shutdown();

    // Dear ImGui overlay (optional). Set before render(); cleared on shutdown().
    void set_imgui_overlay(omsi::ui::ImGuiOverlay* overlay);
    void set_ultralight_overlay(omsi::ui::UltralightOverlay* overlay);
    [[nodiscard]] ID3D12Device* dx12_device() const;
    [[nodiscard]] ID3D12CommandQueue* dx12_command_queue() const;
    [[nodiscard]] std::uint32_t dx12_num_frames_in_flight() const { return kFrameCount; }
    // OpenGL backend (gfx/gl): the picture is drawn with OpenGL in this window; D3D12 (WARP) only owns resources.
    [[nodiscard]] bool is_opengl() const { return gl_ != nullptr; }
    // The 3D scene is drawn at this fraction of the window (0.25..1) and stretched; the UI stays sharp.
    // (OpenGL and D3D12; the laptop profile uses 0.75 from 900 px high unless set here or FEDITOR_RENDER_SCALE)
    void set_render_scale(float scale);
    // Ajustes > Graficos: anti-aliasing, scale, filtering and the picture passes; at once, before init too
    void set_graphics_settings(const omsi::GraphicsSettings& g);
    [[nodiscard]] const omsi::GraphicsSettings& graphics_settings() const { return graphics_; }
    [[nodiscard]] float render_scale() const;
    // The part (0.5..1, each side) of that scale the next frames are drawn at, to keep the frame rate: nothing is made again.
    // available(): false with OpenGL, or without the picture passes; setting it does nothing then.
    void set_dynamic_scale(float part);
    [[nodiscard]] float dynamic_scale() const;
    [[nodiscard]] bool dynamic_scale_available() const;
    struct GlState;

    // Public so o3d translation units (CSM, draw helpers) can name the type.
    struct Impl;

private:
    static constexpr std::uint32_t kFrameCount = kSwapchainBuffers;

    void wait_for_previous_frame();
    void wait_pending_texture_uploads();
    bool try_reset_upload_allocator();
    bool reset_upload_command_list(const char* reason);
    void recover_upload_command_list(const char* reason) noexcept;
    bool begin_proc_upload();
    void flush_proc_uploads();
    void plant_tree_crowns();
    void pump_surface_maps();
    void populate_command_list();
    bool create_device_and_swapchain(HWND__* hwnd);
    bool create_pipeline();
    bool create_axis_pipeline();
    bool create_constant_buffer();
    void create_depth_buffer(std::uint32_t width, std::uint32_t height);
    void create_scene_color_buffers(std::uint32_t width, std::uint32_t height);
    void create_msaa_color_buffer(std::uint32_t width, std::uint32_t height);
    void pick_msaa_quality();
    void create_scene_targets();
    bool create_fxaa_pipeline();
    // to_look: into the picture passes' target instead of the back buffer
    void record_fxaa_pass(ID3D12GraphicsCommandList* cmd, std::uint32_t frame_index, bool to_look);
    omsi::GraphicsSettings graphics_;
    void record_msaa_resolve(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dest);
    [[nodiscard]] bool scene_postfx_active() const;
    [[nodiscard]] bool scene_msaa_active() const;
    bool upload_axis_gpu();
    bool upload_mesh_gpu(const omsi::o3d::MappedO3D& source,
                         const omsi::model_cfg::ModelCfgMeshEntry* cfg_mesh,
                         const std::vector<omsi::o3d::Vertex>* vertex_override = nullptr,
                         const std::filesystem::path& texture_owner = {});
    void bind_proc_texture(GpuMeshChunk& chunk, MaterialDrawBatch& batch, const std::filesystem::path& texture_path,
                           std::uint8_t alpha_mode, int text_texture_index, const float* solid_rgba);
    // false: no room for its table (bind_proc_texture then)
    bool bind_proc_maps(MaterialDrawBatch& batch, const std::filesystem::path& texture_path, std::uint8_t alpha_mode,
                        const ProcMaterialMaps& maps);
    void bind_pbr_textures(MaterialDrawBatch& batch, const ProcMeshSubrange& sub);

    // OpenGL backend (o3d/gl_render.cpp)
    bool gl_initialize(HWND__* hwnd);
    void gl_render();
    void gl_shutdown();
    void gl_save_screenshot(const std::filesystem::path& path);
    GlState* gl_ = nullptr;
    HWND__* gl_dummy_hwnd_ = nullptr; // hidden window of the (never shown) WARP swap chain

    HWND__* hwnd_ = nullptr;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::uint32_t frame_index_ = 0;
    std::uint32_t last_drawn_frame_index_ = 0;
    std::uint32_t rtv_descriptor_size_ = 0;

    Impl* impl_ = nullptr;
    omsi::ui::ImGuiOverlay* imgui_overlay_ = nullptr;
    omsi::ui::UltralightOverlay* ultralight_overlay_ = nullptr;
};

// fn(part) for every part in [0, parts) on the picture's own helper threads and the caller. Main thread only, outside
// render(). (The loading pool's threads are below normal: one put aside while it held a piece of such a loop kept the
// frame waiting - once 0.7 s.)
void render_helpers_run(int parts, const std::function<void(int)>& fn);

} // namespace omsi::gfx::dx12
