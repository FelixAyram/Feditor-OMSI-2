#pragma once

// The renderer's runtime graphics settings (Ajustes > Graficos), the picture styles and the quality presets.
// Independent of how the editor was started (environment variables only override them for tests).

#include <cmath>

namespace omsi {

enum class PostAa : int { None = 0, Fxaa = 1, Smaa = 2 };

// How a scene drawn smaller than the window is brought to its size
enum class Upscale : int { Plain = 0, Fsr1 = 1, Fsr = 2, Dlss = 3 }; // (the last two: gfx/upscale.hpp says whether they can be used)

struct PictureStyle {
    float exposure = 1.f;    // gain
    float contrast = 1.f;    // round mid grey
    float saturation = 1.f;
    float warmth = 0.f;      // -1 cold .. 1 warm
    float lift = 0.f;        // opens the shadows (0..1)
    float vignette = 0.f;    // 0..1
};

inline constexpr int kPictureStyleCount = 5;
// 0 OMSI (the picture as it comes), 1 Natural, 2 Calido, 3 Suave (ASMR), 4 Vivo
inline PictureStyle picture_style(int id) {
    switch (id) {
    case 1: return {1.03f, 1.02f, 1.08f, 0.04f, 0.30f, 0.06f};
    case 2: return {1.04f, 0.99f, 1.08f, 0.32f, 0.38f, 0.12f};
    case 3: return {1.05f, 0.90f, 0.96f, 0.18f, 0.55f, 0.16f};
    case 4: return {1.04f, 1.09f, 1.28f, 0.06f, 0.25f, 0.06f};
    default: return {};
    }
}

struct GraphicsSettings {
    int msaa = 4;               // 1 (off), 2, 4, 8
    int post_aa = 2;            // PostAa
    bool still_aa = true;       // camera still: 16 sub-pixel shifted frames averaged
    float render_scale = 1.f;   // 0.25 .. 2 (over 1: supersampling)
    int upscale = 1;            // Upscale, for a render_scale under 1
    float upscale_sharpen = 0.2f; // 0..1, in place of sharpen while the scene is enlarged
    bool dynamic_scale = false; // the scale goes down by itself to keep the frame rate (HelloO3dRenderer::set_dynamic_scale)
    float dynamic_scale_min = 0.7f; // 0.5..1 of render_scale, at the least
    int aniso = 16;             // 1, 2, 4, 8, 16
    float ao = 0.7f;            // contact shadows, 0 = off
    float bloom = 0.25f;        // glow, 0 = off
    float sharpen = 0.2f;       // 0..1
    int style = 1;              // picture_style()
    int shadow_size = 4096;     // px of a sun shadow cascade
    float brightness = 0.f;     // -1..1 on top of the style
    float relief = 0.3f;        // relief read out of every texture (normal map on the fly), 0 = off
    bool material_maps = true;  // the _nn / _height / _orm ... files of the textures that have them are drawn
    bool window_rooms = false;  // rooms behind the windows of the houses, found in their night textures, each with its own lamp
    bool wall_shapes = false;   // windows set back, joints, cobbles and ledges in relief near by, read out of the textures
    bool surface_detect = true; // what has depth, and how much, by what the texture shows (surface_kind.hpp); off: every one alike
    bool simple_shading = false; // short pixel shaders: no relief, no material maps, plain light in the trees
    bool fixed_reflections = true; // the picture OMSI's glass and paint mirror ([matl_envmap])
    bool edge_fog = true;       // the loaded edge dissolves in the horizon
    int color_filter = 0;       // colour blindness: 0 off, 1 deuteranopia, 2 protanopia, 3 tritanopia, 4 greys
    float color_filter_amount = 1.f;
    float text_scale = 1.f;     // of the interface
    // the driven bus's mirrors
    bool mirrors = true;           // off: their meshes keep their own texture
    bool mirror_shadows = false;   // sun shadows in them
    float mirror_distance = 150.f; // m: objects and cars further off are left out (ground and roads: 250 at least)
    int mirror_px = 512;           // 256, 512, 1024
    int mirror_hz = 30;            // pictures a second of each, 0 = as many as there are frames
    int mirror_min_px = 5;         // parts smaller than this in the mirror are left out
    // what is round the camera mirrored live in glass and paint
    bool live_reflections = true;
    int reflect_px = 512;            // of each of the six sides: 128, 256, 512, 1024
    int reflect_every = 4;           // one side is drawn again every so many frames
    float reflect_amount = 0.8f;     // 0..1
    float reflect_distance = 120.f;  // m: how far off things are mirrored
    int tree_density = 1;            // 0 the flat boards of OMSI, 1 a crown with depth near by, 2 further off too
    bool tree_shapes = true;         // those crowns irregular, no two trees alike
    // (no part of the picture: left out of the comparison)
    int street_water = 1;         // the rain's water on the streets: 0 painted puddles, 1 it gathers in puddles, 2 it floods them
    int street_water_quality = 1; // its cells: 0 192 of 50 cm, 1 256 of 40 cm, 2 384 of 30 cm a side
    bool street_water_drive = true; // deep water slows the driven bus and takes some of its grip
    int fps_limit = 0;        // pictures a second at most: 0 = no limit, -1 = as the monitor, else 20..500
    bool vrr = false;         // the monitor has a variable refresh rate: paced by the limit, a little under its rate
    bool keep_fps = true;     // "Mantener FPS": far and unseen things done less often when the PC falls behind
    int keep_fps_target = 60; // 30, 60, or 0 = as the monitor
    bool bus_susp_limit = true;    // the driven bus: past this much spring travel the wheels lift the body
    float bus_susp_cm = 9.f;       // cm the springs may go in from where the bus stands at rest
    bool bus_labels = true;        // what the switch under the cursor is, in the cab (mod_cab_hover)
    bool bus_precise = true;       // the bus's own shape (mirrors too) for its collisions, not its file's box
    bool bus_damage = true;        // a crash breaks the bus (its script's collision, the glass)
    bool bus_tyre_fine = true;     // the ground under the tyres on a 12 cm grid at town speeds (kerbs, small steps)
    bool bus_wheel_view = false;   // (not kept) the wheels, their travel and the ground they feel drawn over the bus
    bool bus_susp_preview = false; // (not kept) the bus shown pressed down to that limit
    bool tutorial_seen = false;    // the guided tour was offered once
    bool support_seen = false;     // the note about supporting Feditor was shown once
    int support_minutes = 0;       // minutes of use so far, until that note
    int tutorial_done = 0;         // a bit for each of its lessons gone through
    bool minimap = true;           // driving: the streets round the bus, also with the editor's panels hidden
    float minimap_x = 0.985f, minimap_y = 0.94f; // where: 0..1 of the room left in the window
    float minimap_px = 280.f;      // its side
    float minimap_m = 160.f;       // m from its middle to its edge
    bool discord = true;           // «Playing Feditor» on Discord (never the map's name)
    int perf_panel = 0;            // the performance panel: 0 off, 1 whole, 2 small
    bool no_log = false;           // nothing is written to the .log files nor to the console
    bool bus_full_tex = true;      // the textures of the bus one drives always whole, whatever the limit
    int tex_edge = 256;            // px of the largest side of a texture while they are limited (tex_max_256): 128, 256, 512

    bool operator==(const GraphicsSettings& o) const {
        return msaa == o.msaa && post_aa == o.post_aa && still_aa == o.still_aa && render_scale == o.render_scale &&
               upscale == o.upscale && upscale_sharpen == o.upscale_sharpen && dynamic_scale == o.dynamic_scale &&
               dynamic_scale_min == o.dynamic_scale_min && aniso == o.aniso && ao == o.ao && bloom == o.bloom && sharpen == o.sharpen && style == o.style &&
               brightness == o.brightness && shadow_size == o.shadow_size && edge_fog == o.edge_fog &&
               relief == o.relief && material_maps == o.material_maps && window_rooms == o.window_rooms && wall_shapes == o.wall_shapes && surface_detect == o.surface_detect && simple_shading == o.simple_shading && fixed_reflections == o.fixed_reflections && color_filter == o.color_filter && color_filter_amount == o.color_filter_amount && text_scale == o.text_scale &&
               mirrors == o.mirrors && mirror_shadows == o.mirror_shadows && mirror_distance == o.mirror_distance &&
               mirror_px == o.mirror_px && mirror_hz == o.mirror_hz && mirror_min_px == o.mirror_min_px &&
               live_reflections == o.live_reflections && reflect_px == o.reflect_px && reflect_every == o.reflect_every &&
               reflect_amount == o.reflect_amount && reflect_distance == o.reflect_distance && tree_density == o.tree_density && tree_shapes == o.tree_shapes;
    }
    bool operator!=(const GraphicsSettings& o) const { return !(*this == o); }
};

// Textures of a smaller scene are read as finely as the window would (added to the samplers' bias): the enlarging pass has
// then their detail to work with. 0 at full size and with the plain enlargement, which would only make it shimmer.
// (several: the picture is made out of several frames, which find detail finer than one of them holds)
inline float upscale_mip_bias(const GraphicsSettings& g, const bool several = false) {
    const float s = g.render_scale < 0.5f ? 0.5f : g.render_scale > 1.f ? 1.f : g.render_scale;
    if (several) return std::log2(s) - 1.f;
    return g.upscale != 0 && s < 0.99f ? std::log2(s) : 0.f;
}

// What one quality button sets: everything that costs time.
struct QualityPreset {
    int msaa, post_aa;
    bool still_aa;
    float render_scale;
    int aniso;
    float ao, bloom, sharpen;
    int tex_edge; // 0 = whole
    bool shadows;
    int shadow_size;
    float shadow_distance_m; // 0 = the visual radius
    bool shaft_plus, fog, wet_roads;
    int tile_radius;
    float visual_radius_m, min_screen_pct;
    bool parked_cars, ui_animations;
    int ai_cars; // at most
    float mirror_distance;
    int mirror_px, mirror_hz, mirror_min_px;
    bool live_reflections;
    int reflect_px, reflect_every, tree_density;
    int street_water = -1; // the quality of the rain's water on the streets, -1 = off
};

inline constexpr int kQualityPresetCount = 6;
// (beside the table: what only the lowest quality leaves out)
inline constexpr bool quality_simple(int q) { return q <= 0; }
inline constexpr int kQualityHigh = 4; // what a settings page goes back to
inline QualityPreset quality_preset(int q) {
    switch (q) {
    //     msaa post still scale af  ao   bloom sharp tex  shadows size dist   plus   fog    wet   tiles vis  min%   cars   anim   ai  mirrors: dist px  hz  min px
    // (for a PC without a real graphics card: half the pixels each way, sharpened, and little textures)
    case 0: return {1, 0, false, 0.5f, 1, 0.f, 0.f, 0.4f, 128, false, 1024, 150.f, false, true, false, 1, 500.f, 2.0f, false, false, 8, 30.f, 256, 5, 16, false, 64, 8, 0};
    case 1: return {1, 0, false, 0.75f, 2, 0.f, 0.f, 0.3f, 256, false, 1024, 150.f, false, true, false, 1, 500.f, 1.0f, false, false, 20, 60.f, 256, 10, 10, false, 64, 8, 0};
    case 2: return {1, 1, true, 1.f, 4, 0.f, 0.f, 0.2f, 512, true, 2048, 300.f, false, true, true, 1, 500.f, 0.6f, true, true, 60, 100.f, 256, 15, 8, false, 64, 8, 0};
    case 3: return {2, 2, true, 1.f, 8, 0.6f, 0.2f, 0.2f, 0, true, 2048, 500.f, false, true, true, 1, 500.f, 0.35f, true, true, 120, 120.f, 512, 20, 5, false, 256, 4, 1, 0};
    case 4: return {4, 2, true, 1.f, 16, 0.7f, 0.25f, 0.2f, 0, true, 4096, 900.f, false, true, true, 1, 500.f, 0.2f, true, true, 200, 150.f, 512, 30, 5, true, 512, 4, 1, 1};
    // (4 samples with SMAA after them, not 8: side by side the same picture, standing and driving, for a fifth less of
    //  the card's time and 60 MB less of its memory. 8 stays to be chosen by hand.)
    default: return {4, 2, true, 1.f, 16, 0.8f, 0.3f, 0.15f, 0, true, 4096, 0.f, true, true, true, 1, 500.f, 0.f, true, true, 400, 200.f, 512, 30, 3, true, 512, 4, 1, 2};
    }
}

// The preset that suits a PC: its card's own memory (MB, 0 = none or unknown), its RAM and its processors.
inline int recommended_quality(const unsigned long long card_mb, const double ram_gb, const unsigned cpus) {
    int q = card_mb >= 6000 ? 5 : card_mb >= 3500 ? 4 : card_mb >= 1900 ? 3 : card_mb >= 900 ? 2 : 1;
    if (ram_gb < 11.0) q = q < 3 ? q : 3;
    if (cpus <= 4) q = q < 3 ? q : 3;
    if (ram_gb < 6.5) q = q < 2 ? q : 2;
    if (ram_gb <= 4.5 || cpus <= 2) q = 0;
    return q;
}

} // namespace omsi
