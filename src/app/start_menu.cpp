#include "app/start_menu.hpp"

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/gfx_backend.hpp"
#include "gfx/gpu_choice.hpp"
#include "input/luna_camera.hpp"
#include "omsi/bus_catalog.hpp"
#include "omsi/game_text.hpp"
#include "omsi/editor_map_workspace.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_update.hpp"
#include "omsi/mcp.hpp"
#include "omsi/options.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/perf_profile.hpp"
#include "omsi/updater.hpp"
#include "omsi/visual_quality.hpp"
#include "ui/display_mode.hpp"
#include "ui/editor_side_panel.hpp"
#include "ui/perf_panel.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/map_editor_imgui_panel.hpp"
#include "ui/map_hub.hpp"
#include "ui/monitors.hpp"
#include "ui/speed_test.hpp"
#include "ui/win32_dark.hpp"

#include <imgui.h>

#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "beamng/bng_session.hpp"

namespace omsi::app {

namespace fs = std::filesystem;
using ui::i18n::tr_lit;

map::EditorUiSettings load_start_settings(const fs::path& map_root) {
    std::error_code prefs_ec;
    const bool first_run = !std::filesystem::exists(options::editor_ui_prefs_path(), prefs_ec) && !prefs_ec && [&] {
        // (the oldest versions kept the settings in the map's folder: those were chosen by somebody)
        for (const auto& dir : {map_root, map::live_map_dir_from_folder(map_root)}) {
            std::ifstream f(dir / ".omsi_f4_editor.cfg");
            for (std::string l; std::getline(f, l);)
                if (l.rfind("[vista]", 0) == 0) return false;
        }
        return true;
    }();
    map::EditorUiSettings editor_ui_settings = map::load_editor_ui_settings(map_root);
    log::set_off(editor_ui_settings.gfx.no_log);
    // The very first run starts with the quality that suits this PC's card, memory and processors.
    if (first_run) {
        const auto card = ui::graphics_card::info();
        const int q = omsi::perf::laptop() ? 0 : omsi::recommended_quality(card.own_mb, omsi::perf::total_ram_gb(), omsi::perf::usable_cpus());
        log::info("first run: " + card.name + " " + std::to_string(card.own_mb) + " MB, quality " + std::to_string(q));
        {
            const omsi::QualityPreset p = omsi::quality_preset(q);
            auto& s = editor_ui_settings;
            s.gfx.msaa = p.msaa;
            s.gfx.post_aa = p.post_aa;
            s.gfx.still_aa = p.still_aa;
            s.gfx.render_scale = p.render_scale;
            s.gfx.aniso = p.aniso;
            s.gfx.ao = p.ao;
            s.gfx.bloom = p.bloom;
            s.gfx.sharpen = p.sharpen;
            s.gfx.edge_fog = p.fog;
            s.gfx.mirror_distance = p.mirror_distance;
            s.gfx.mirror_px = p.mirror_px;
            s.gfx.mirror_hz = p.mirror_hz;
            s.gfx.mirror_min_px = p.mirror_min_px;
            s.gfx.live_reflections = p.live_reflections;
            s.gfx.reflect_px = p.reflect_px;
            s.gfx.reflect_every = p.reflect_every;
            s.gfx.tree_density = p.tree_density;
            s.gfx.street_water = p.street_water < 0 ? 0 : 1;
            s.gfx.street_water_quality = (std::max)(0, p.street_water);
            s.gfx.simple_shading = omsi::quality_simple(q);
            s.gfx.fixed_reflections = !omsi::quality_simple(q);
            s.show_sun_shadows = p.shadows;
            s.shadow_map_size = static_cast<std::uint32_t>(p.shadow_size);
            s.shadow_distance_m = p.shadow_distance_m;
            s.shaft_plus = p.shaft_plus;
            s.fog_enabled = p.fog;
            s.wet_roads = p.wet_roads;
            s.parked_cars_on = p.parked_cars;
            s.ui_animations = p.ui_animations;
            s.min_screen_size_pct = p.min_screen_pct;
            s.editor_tile_radius = p.tile_radius;
            s.editor_visual_radius_m = p.visual_radius_m;
            s.tex_max_256 = p.tex_edge > 0;
            s.tex_max_256_from_file = p.tex_edge > 0;
            if (p.tex_edge > 0) s.gfx.tex_edge = p.tex_edge;
        }
    }
    // Laptop profile (omsi/perf_profile.hpp): a 2-core / 4 GB PC gets the cheap Vista values once; what the user
    // changes afterwards is kept (the flag is saved with the prefs).
    log::info("perf profile: " + omsi::perf::describe());
    if (omsi::perf::laptop()) {
        auto& s = editor_ui_settings;
        if (!s.laptop_defaults) {
            s.laptop_defaults = true;
            s.show_sun_shadows = false; // (also the light shafts)
            s.tex_max_256 = true;
            s.tex_max_256_from_file = true;
            s.min_screen_size_pct = (std::max)(s.min_screen_size_pct, 0.25f);
            s.editor_visual_radius_m = (std::min)(s.editor_visual_radius_m, 300.f);
            s.editor_tile_radius = (std::min)(s.editor_tile_radius, 1);
            s.parked_cars_on = false;
            s.ui_animations = false;
            s.vsync = true;
            s.gfx.msaa = 1;
            s.gfx.post_aa = 1;
            s.gfx.render_scale = (std::min)(s.gfx.render_scale, 0.75f);
            s.gfx.aniso = (std::min)(s.gfx.aniso, 4);
            s.gfx.ao = 0.f;
            s.gfx.bloom = 0.f;
            s.gfx.relief = 0.f;
            log::info("perf profile laptop: first run - shadows off, 256 px textures, small far objects culled, "
                      "parked cars as boxes, no UI animations, vsync");
        }
        s.shadow_map_size = (std::min)(s.shadow_map_size, 1024u);
    }
    // One tile and 500 m for everybody, once, whatever was chosen before; what is changed afterwards stays.
    if (auto& s = editor_ui_settings; !s.reach_500_set) s.reach_500_set = true, s.editor_tile_radius = 1, s.editor_visual_radius_m = 500.f;
    // Relief of the textures: on, once, where it was never chosen (until now it was saved as 0 for everybody). Not on
    // a laptop, where the material maps stay off too until somebody makes some.
    if (auto& s = editor_ui_settings; !s.relief_default_set) {
        s.relief_default_set = true;
        if (omsi::perf::laptop()) s.gfx.material_maps = false;
        else if (s.gfx.relief <= 0.f) s.gfx.relief = omsi::GraphicsSettings{}.relief;
    }
    return editor_ui_settings;
}

WarmEditor::WarmEditor() = default;
WarmEditor::~WarmEditor() {
    if (window) glfwHideWindow(window);
    if (overlay) overlay->shutdown();
    if (renderer) renderer->shutdown();
    overlay.reset();
    renderer.reset();
    if (window) {
        glfwDestroyWindow(window);
        glfwTerminate();
    }
}

bool start_menu_wanted() {
    if (std::getenv("FEDITOR_MENU_BY_SCRIPT")) return true; // (test: this menu itself driven by OMSI_UI_SCRIPT)
    for (char** e = _environ; e && *e; ++e) {
        const std::string_view v = *e;
        for (const std::string_view test : {"OMSI_UI_", "OMSI_TEST_", "OMSI_BENCH_", "FEDITOR_TEST", "FEDITOR_EDIT_TEST", "FEDITOR_START_"})
            if (v.starts_with(test)) return false;
    }
    return !mcp::load_settings().on;
}

namespace {

// Where to begin, when the map has more than one place for it (the same question the editor asks: mod_play_mode).
struct Spots {
    bool open = false, fresh = false;
    ui::map_hub::Request req;
    std::vector<std::string> names;
    std::string map;
    char find[64]{};

    bool ask(const ui::map_hub::Request& r) { // false: nothing to ask, it can be opened
        const auto g = map::load_global_map(r.global_cfg);
        if (!g || g->entrypoints.size() < 2) return false;
        req = r;
        names.clear();
        for (const auto& e : g->entrypoints) names.push_back(e.name.empty() ? std::to_string(e.id) : omsi::text::on_screen(e.name));
        map = omsi::path_utf8(r.global_cfg.parent_path().filename());
        find[0] = 0;
        open = fresh = true;
        return true;
    }
    // -1 nothing yet, -2 never mind, else the place
    int draw() {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float fs_ = ImGui::GetFontSize();
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2((std::min)(fs_ * 34.f, vp->Size.x * 0.94f), 0.f), ImGuiCond_Always);
        if (fresh) ImGui::SetNextWindowFocus();
        int go = -1;
        if (ImGui::Begin("##start_spots", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
            if (ImFont* f = ui::ui_font_title()) ImGui::PushFont(f);
            ImGui::TextUnformatted(tr_lit("¿Dónde empezás?"));
            if (ui::ui_font_title()) ImGui::PopFont();
            ImGui::TextDisabled("%s", map.c_str());
            ImGui::SetNextItemWidth(-1.f);
            if (fresh) ImGui::SetKeyboardFocusHere();
            ImGui::InputTextWithHint("##find", tr_lit("Buscar"), find, sizeof(find));
            const auto low = [](std::string s) {
                for (char& c : s) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
                return s;
            };
            const std::string want = low(find);
            if (ImGui::BeginChild("##list", ImVec2(0.f, (std::min)(fs_ * 24.f, vp->Size.y * 0.5f)))) {
                for (std::size_t i = 0; i < names.size(); ++i) {
                    if (!want.empty() && low(names[i]).find(want) == std::string::npos) continue;
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::Selectable(names[i].c_str(), false, 0, ImVec2(0.f, fs_ * 1.7f))) go = static_cast<int>(i);
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
            if (ImGui::Button(tr_lit("Cancelar"), ImVec2(fs_ * 9.f, fs_ * 2.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) go = -2;
        }
        ImGui::End();
        fresh = false;
        return go;
    }
};

// The pictures of the maps: one slot each, two read per picture.
struct Pictures {
    struct One {
        std::uint64_t cpu = 0, gpu = 0;
        bool ok = false;
        int tries = 0;
    };
    std::unordered_map<std::wstring, One> all;
    int frame = -1, read = 0;

    std::uint64_t get(const fs::path& file, gfx::dx12::HelloO3dRenderer& renderer, ui::ImGuiOverlay& overlay) {
        if (const int now = ImGui::GetFrameCount(); now != frame) frame = now, read = 0;
        const auto it = all.find(file.native());
        if (it != all.end() && (it->second.ok || it->second.tries > 3)) return it->second.ok ? it->second.gpu : 0;
        if (read >= 2) return 0;
        if (it == all.end() && all.size() >= 96) return 0; // (the interface has 256 slots, and the editor needs its own)
        One& o = it != all.end() ? it->second : all[file.native()];
        if (!o.cpu) {
            D3D12_CPU_DESCRIPTOR_HANDLE c{};
            D3D12_GPU_DESCRIPTOR_HANDLE g{};
            if (!overlay.alloc_srv(&c, &g)) {
                o.tries = 99;
                return 0;
            }
            o.cpu = static_cast<std::uint64_t>(c.ptr), o.gpu = static_cast<std::uint64_t>(g.ptr);
        }
        ++read, ++o.tries;
        o.ok = renderer.copy_file_texture_srv(file, o.cpu);
        return o.ok ? o.gpu : 0;
    }
};

bool open_beamng() { // (a new process starts with that game; this one closes)
    auto prefs = ::bng::load_prefs();
    prefs.game = "beamng";
    ::bng::save_prefs(prefs);
    wchar_t exe[MAX_PATH * 4]{};
    GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", exe, nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

} // namespace

StartPick run_start_menu(const fs::path& omsi_root, const bool tex_max_256,
                         const std::function<void(float, const std::string&)>& boot_progress) {
    using Hub = ui::map_hub::Request::Kind;
    namespace rg = omsi::routegen;
    const auto t0 = std::chrono::steady_clock::now();
    const auto ms_so_far = [&] { return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()); };
    StartPick out;
    out.warm = std::make_shared<WarmEditor>();
    WarmEditor& w = *out.warm;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    boot_progress(0.3f, tr_lit("Iniciando GLFW / DirectX…"));
    if (!glfwInit()) {
        out.rc = 5;
        return out;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    w.window = glfwCreateWindow(1600, 900, "Feditor", nullptr, nullptr);
    if (!w.window) {
        out.rc = 6;
        return out;
    }
    GLFWwindow* const window = w.window;
    const HWND hwnd = glfwGetWin32Window(window);
    SetClassLongPtrW(hwnd, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(ui::dark::bg_brush()));
    ui::dark::apply(hwnd);
    ui::monitors::place_first(window);

    const auto tmpl_root = map::omsi_new_map_template(omsi_root);
    map::EditorUiSettings settings = load_start_settings(tmpl_root);
    if (!settings.tex_max_256_from_file) settings.tex_max_256 = tex_max_256;

    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(window, &fbw, &fbh);
    boot_progress(0.5f, std::string(tr_lit("Inicializando gráficos: ")) + gfx::backend::label(gfx::backend::active()) + "…");
    w.renderer = std::make_unique<gfx::dx12::HelloO3dRenderer>();
    auto& renderer = *w.renderer;
    if (!renderer.initialize(hwnd, static_cast<std::uint32_t>((std::max)(fbw, 1)), static_cast<std::uint32_t>((std::max)(fbh, 1)), true)) {
        log::error("start menu: HelloO3dRenderer init failed");
        // (another card, or the next backend, in a new process)
        out.rc = gfx::gpu::start_failed("the renderer could not be made") || gfx::backend::relaunch_next() ? 0 : 7;
        return out;
    }
    renderer.set_vsync(true); // (it is a menu: no more pictures than the screen shows)
    boot_progress(0.8f, tr_lit("Cargando interfaz…"));
    w.overlay = std::make_unique<ui::ImGuiOverlay>();
    auto& overlay = *w.overlay;
    if (!overlay.initialize(window, renderer)) {
        // without an interface there is nothing to choose with: the editor as it always was
        log::warn("start menu: no interface, straight to the editor");
        out.kind = StartPick::Kind::None;
        out.warm.reset();
        return out;
    }

    ui::EditorSidePanel panel{};
    panel.open(hwnd);
    panel.set_imgui_primary(true);
    panel.apply_ui_settings(settings);
    ui::set_ui_polish(settings.ui_animations, false);

    Pictures pictures;
    Spots spots;
    int spot = -1;
    ui::set_thumb_texture_provider([&](const fs::path& p) { return pictures.get(p, renderer, overlay); });
    ui::MapEditorImGuiArgs args{};
    args.panel = &panel;
    args.editor_ui_settings = &settings;
    args.omsi_root = omsi_root;
    args.start_menu = true;
    overlay.set_build_fn([&] {
        ui::build_start_menu_ui(args);
        if (spots.open) spot = spots.draw();
    });
    // nothing that was made here may be asked for once this is over
    struct Undo {
        ui::ImGuiOverlay& o;
        ~Undo() {
            o.set_build_fn({});
            ui::set_thumb_texture_provider({});
        }
    } undo{overlay};

    input::LunaCamera cam{};
    cam.editor_nav = cam.z_up = cam.mirror_x = true;
    cam.radius = 80.f;
    cam.phi = 0.55f;
    rg::set_edited_map({});

    const auto save_settings = [&] {
        panel.collect_ui_settings(settings);
        (void)map::save_editor_ui_settings(tmpl_root, settings);
    };
    const auto take = [&](const ui::map_hub::Request& r, const std::size_t entry) {
        out.kind = StartPick::Kind::Map;
        out.global_cfg = r.global_cfg;
        out.omsi_root = r.omsi_root;
        out.entry = entry;
        out.view_only = r.view_only;
        out.play = r.play;
    };

    int drawn = 0, failed = 0;
    bool chosen = false, settings_seen = false;
    while (!glfwWindowShouldClose(window) && !chosen) {
        // nobody looking: a few pictures a second; the mouse or a key wakes it at once
        if (drawn > 90 && (glfwGetWindowAttrib(window, GLFW_ICONIFIED) || !glfwGetWindowAttrib(window, GLFW_FOCUSED))) glfwWaitEventsTimeout(0.1);
        else glfwPollEvents();
        panel.pump();
        ui::display::tick(window);
        int nw = 0, nh = 0;
        glfwGetFramebufferSize(window, &nw, &nh);
        if (nw < 1 || nh < 1) continue; // (minimised)
        if (nw != fbw || nh != fbh) {
            renderer.resize(static_cast<std::uint32_t>(nw), static_cast<std::uint32_t>(nh));
            fbw = nw, fbh = nh;
        }
        float wvp[16]{};
        cam.build_world_view_proj(static_cast<float>(nw) / static_cast<float>(nh), wvp);
        renderer.set_world_view_proj(wvp);
        spot = -1;
        try {
            overlay.begin_frame();
            overlay.end_frame_and_build();
            renderer.render();
            failed = 0;
        } catch (const std::exception& ex) {
            log::error(std::string("start menu: ") + ex.what());
            if (++failed == 5) {
                if (gfx::gpu::starting() && gfx::gpu::start_failed(ex.what())) TerminateProcess(GetCurrentProcess(), 0);
                if (gfx::backend::relaunch_same()) TerminateProcess(GetCurrentProcess(), 0);
                out.rc = 7;
                break;
            }
        }
        if (++drawn == 3) { // shown with its picture already in it, never white
            ui::dark::cloak(hwnd, true);
            glfwShowWindow(window);
        } else if (drawn == 4) {
            ui::dark::cloak(hwnd, false);
            ui::dark::to_front(hwnd);
            boot_progress(1.f, tr_lit("Listo"));
            log::info("start menu: seen after " + ms_so_far() + " ms, no map read");
        } else if (drawn == 90) {
            gfx::gpu::start_ready();
        }

        // ---- the settings ----
        const bool settings_now = panel.imgui_state().options_editor_open;
        const auto ev = panel.take_events();
        if (ev.apply_editor_options) {
            settings.editor_tile_radius = (std::clamp)(ev.options_tile_radius, 1, 20);
            const float v = static_cast<float>(ev.options_visual_radius_m);
            settings.editor_visual_radius_m = v > 0.f ? (std::clamp)(v, 50.f, 2000.f) : 0.f;
            settings.union_ball_screen_pct = ev.options_union_pct;
            settings.grad_circle_screen_pct = ev.options_grad_pct;
        }
        if (ev.options_vsync_set) settings.vsync = ev.options_vsync;
        if (ev.reload_file_textures) settings.tex_max_256_from_file = true; // (there is nothing of a map to read again)
        const bool settings_shut = std::exchange(settings_seen, settings_now) && !settings_now; // (some controls do not ask to be saved)
        if (settings_shut || ev.save_ui_settings || ev.apply_editor_options || ev.options_vsync_set || ev.reload_file_textures) {
            save_settings();
            ui::set_ui_polish(settings.ui_animations, false);
        }
        ui::g_speed_test.request = false; // (it needs a map)

        // ---- a map that was being made has a new version: no window has it open, in it goes ----
        if (!rg::global_job().running() && rg::update_pending()) (void)rg::put_update(rg::global_job());

        // ---- a newer Feditor: GitHub was asked while all this was starting, and nobody waited for the answer ----
        if (static bool s_told = false; !s_told && drawn > 4 && updater::status().state == updater::State::Available) {
            s_told = true;
            if (updater::run_startup_update()) { // (it is being installed, or it was not wanted: the same as at the start)
                log::info("updater: installing, exiting");
                break;
            }
        }

        // ---- what was chosen ----
        auto hub = ui::map_hub::take_request();
        if (spots.open && spot != -1) {
            spots.open = false;
            if (spot >= 0) take(spots.req, static_cast<std::size_t>(spot)), chosen = true;
            else ui::map_hub::open_browser();
        } else if (hub.kind == Hub::OpenMap && !hub.global_cfg.empty()) {
            if (!spots.ask(hub)) take(hub, 0), chosen = true;
        } else if (hub.kind == Hub::OpenBeamng) {
            if (open_beamng()) break;
            ui::map_hub::open_browser();
        } else if (!spots.open && !ui::map_hub::browser_is_open()) {
            out.kind = StartPick::Kind::None; // («Cerrar»: the editor with the empty template, as always)
            chosen = true;
        }
    }

    if (settings_seen) save_settings(); // (chosen with the settings still open)
    out.session = [is = panel.imgui_state()](ui::EditorSidePanel& p) {
        auto& o = p.imgui_state();
        o.ai_traffic_on = is.ai_traffic_on, o.ai_traffic_cars = is.ai_traffic_cars;
        o.follow_ai_bus = is.follow_ai_bus, o.ep_move_bus = is.ep_move_bus;
        o.col_bus_objects = is.col_bus_objects, o.col_bus_ai = is.col_bus_ai;
        o.col_bus_wheel_walls = is.col_bus_wheel_walls, o.col_walk = is.col_walk;
    };
    panel.close();
    if (out.kind == StartPick::Kind::Quit) {
        gfx::gpu::start_end();
        bus_catalog::closing = true;
        log::info("start menu: closed");
        return out;
    }
    log::info("start menu: " + std::string(out.kind == StartPick::Kind::Map ? "map " + omsi::path_utf8(out.global_cfg) : "no map") + " after " + ms_so_far() + " ms");
    if (ui::display::exclusive()) {
        // a screen at a resolution of its own belongs to a window that is seen: the editor makes another one
        ui::display::leave(window);
        out.warm.reset();
    } else {
        glfwHideWindow(window); // (the loading card, and then the editor with its first picture in it)
    }
    return out;
}

} // namespace omsi::app
