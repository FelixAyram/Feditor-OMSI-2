#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "omsi/path_utf8.hpp"
#include "ui/win32_dark.hpp"
#include "omsi/vfs_overlay.hpp"
#include "ui/i18n.hpp"
#include "omsi/map_geo_tools.hpp"
#include "omsi/utf8_win32.hpp"
#include "omsi/warm_module.hpp"
#include <cstdio>
#include <GLFW/glfw3.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include "app/crash_report.hpp"

#include <cmath>
#include <algorithm>
#include <chrono>

#include <filesystem>

#include <iostream>

#include <sstream>

#include <filesystem>
#include <memory>
#include <optional>
#include <thread>

#include <vector>



#include "app/hello_cube_app.hpp"
#include "app/hello_o3d_app.hpp"
#include "app/map_editor_app.hpp"
#include "app/start_menu.hpp"
#include "app/beamng_main.hpp"
#include "beamng/bng_session.hpp"
#include "app/spline_creator_app.hpp"
#include "gfx/common/rhi.hpp"
#include "gfx/gfx_backend.hpp"
#include "gfx/debug_mesh.hpp"
#include "omsi/test/vehicle_test_runner.hpp"

#include "input/orbit_camera.hpp"

#include "omsi/o3d_format.hpp"
#include "omsi/logger.hpp"
#include "omsi/mcp.hpp"
#include "omsi/editor_map_workspace.hpp"
#include <fstream>
#include "omsi/map_merge.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_restore_points.hpp"
#include "omsi/fs_cow.hpp"

#include "omsi/map_types.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/map_tile_layout.hpp"

#include "omsi/options.hpp"
#include "o3d/o3d_loader.hpp"
#include "omsi/world.hpp"

#include "omsi/world_load_job.hpp"

#include "ui/launcher.hpp"
#include "ui/map_hub.hpp"
#include "ui/bus_picker.hpp"

#include "ui/loading_screen.hpp"
#include "omsi/updater.hpp"



namespace {



std::filesystem::path find_omsi_root() {

    const std::vector<std::filesystem::path> candidates = {

        R"(C:\Program Files (x86)\Steam\steamapps\common\OMSI 2)",

    };

    for (const auto& p : candidates)

        if (std::filesystem::exists(p / "Omsi.exe")) return p;

    return {};

}



omsi::world::LoadOptions make_load_opts(const omsi::options::OmsiOptions& opts) {

    omsi::world::LoadOptions load{};

    load.omsi_root = opts.omsi_root;

    const auto tr = static_cast<std::int32_t>(std::lround(opts.tile_dist_max));
    load.tile_radius = tr < 1 ? 1 : tr;

    load.max_object_dist = opts.max_object_dist;

    load.load_splines = false;

    load.load_terrain = false;

    return load;
}

struct RenderMesh {
    std::shared_ptr<omsi::o3d::MappedO3D> o3d;
    f4f23ma::ma4 transform = f4f23ma::ma4::identity();
};

std::wstring normalize_cli_wpath(std::wstring w) {
    while (!w.empty() && (w.front() == L' ' || w.front() == L'\t')) w.erase(w.begin());
    while (!w.empty() && (w.back() == L' ' || w.back() == L'\t')) w.pop_back();
    if (!w.empty() && w.front() == L'@') w.erase(w.begin());
    if (w.size() >= 2 && ((w.front() == L'"' && w.back() == L'"') || (w.front() == L'\'' && w.back() == L'\'')))
        w = w.substr(1, w.size() - 2);
    return w;
}

std::filesystem::path normalize_cli_path(std::filesystem::path path) {
    std::wstring s = path.wstring();
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) s.erase(s.begin());
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
    if (!s.empty() && s.front() == L'@') s.erase(s.begin());
    if (s.size() >= 2 && ((s.front() == L'"' && s.back() == L'"') || (s.front() == L'\'' && s.back() == L'\'')))
        s = s.substr(1, s.size() - 2);
    return std::filesystem::path(s);
}

std::filesystem::path default_debug_o3d(const std::filesystem::path& omsi_root) {
    const std::vector<std::filesystem::path> candidates = {
        omsi_root / "Vehicles/MAN_NL202/model/MAN_NL202.o3d",
        omsi_root / "Vehicles/MAN_LC_G/model/MAN_LC_G.o3d",
        omsi_root / "Vehicles/C2_Family/model/C2_Family.o3d",
    };
    for (const auto& p : candidates)
        if (std::filesystem::exists(p)) return p;

    std::filesystem::path best;
    std::uintmax_t best_size = 0;
    const std::vector<std::filesystem::path> roots = {
        omsi_root / "Vehicles",
        omsi_root / "Sceneryobjects",
    };
    for (const auto& root : roots) {
        if (!std::filesystem::exists(root)) continue;
        std::error_code ec;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(root, ec)) {
            if (ec || !entry.is_regular_file()) continue;
            if (entry.path().extension() != ".o3d") continue;
            if (entry.path().parent_path().filename() != "model") continue;
            const auto size = entry.file_size(ec);
            if (ec) continue;
            // Prefer a large but still reasonable vehicle mesh (avoid multi‑MB scenery blobs).
            if (size < 200'000 || size > 8'000'000) continue;
            if (size <= best_size) continue;
            best_size = size;
            best = entry.path();
        }
    }
    return best;
}

std::optional<std::filesystem::path> find_o3d_by_name(const std::filesystem::path& omsi_root,
                                                        const std::string& filename) {
    const std::vector<std::filesystem::path> roots = {omsi_root / "Sceneryobjects", omsi_root / "Vehicles"};
    for (const auto& root : roots) {
        if (!std::filesystem::exists(root)) continue;
        std::error_code ec;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(root, ec)) {
            if (ec || !entry.is_regular_file()) continue;
            if (omsi::path_utf8(entry.path().filename()) == filename) return entry.path();
        }
    }
    return std::nullopt;
}

struct MeshBounds {
    f4f23ma::f4 min{f4f23ma::f32(1e9f), f4f23ma::f32(1e9f), f4f23ma::f32(1e9f), 1.f};
    f4f23ma::f4 max{f4f23ma::f32(-1e9f), f4f23ma::f32(-1e9f), f4f23ma::f32(-1e9f), 1.f};
    bool valid = false;
};

MeshBounds compute_mesh_bounds(const omsi::o3d::MappedO3D& o3d, const f4f23ma::ma4& transform) {
    MeshBounds b{};
    for (const auto& v : o3d.mesh().vertex_span()) {
        const f4f23ma::f4 p = transform.transform_point({v.position[0], v.position[1], v.position[2], 1.f});
        b.min.x = (std::min)(b.min.x, p.x);
        b.min.y = (std::min)(b.min.y, p.y);
        b.min.z = (std::min)(b.min.z, p.z);
        b.max.x = (std::max)(b.max.x, p.x);
        b.max.y = (std::max)(b.max.y, p.y);
        b.max.z = (std::max)(b.max.z, p.z);
        b.valid = true;
    }
    return b;
}

void frame_orbit_on_bounds(omsi::input::OrbitCamera& camera, const MeshBounds& b) {
    if (!b.valid) return;
    camera.frame_bounds(b.min, b.max);
}

#ifdef _WIN32
struct WinCommandLine {
    int argc = 0;
    LPWSTR* argv = nullptr;

    WinCommandLine() { argv = CommandLineToArgvW(GetCommandLineW(), &argc); }
    ~WinCommandLine() { if (argv) LocalFree(argv); }

    WinCommandLine(const WinCommandLine&) = delete;
    WinCommandLine& operator=(const WinCommandLine&) = delete;
};

bool warg_is(const wchar_t* w, const wchar_t* lit) { return wcscmp(w, lit) == 0; }

std::string wide_to_utf8(const wchar_t* w) {
    if (!w || !*w) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) return {};
    std::string out(static_cast<std::size_t>(bytes - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), bytes, nullptr, nullptr);
    return out;
}
#else
std::filesystem::path path_from_utf8(const std::string& utf8) { return omsi::text_path(utf8); }
#endif

} // namespace



// --selftest-merge <omsi root> <map A folder> <map B folder> <new folder> <report.txt> [rot_deg] [gap_tiles]:
// places B east of A, joins them with bridge tiles and builds maps\<new folder> (map union, no UI).
static int selftest_merge(const std::filesystem::path& root, const std::wstring& a, const std::wstring& b,
                          const std::wstring& folder, const std::filesystem::path& report, double rot, int gap) {
    namespace mg = omsi::map::merge;
    std::ofstream rep(report, std::ios::trunc);
    const auto pa = mg::load_preview(root, root / "maps" / a);
    const auto pb = mg::load_preview(root, root / "maps" / b);
    if (!pa->error.empty() || !pb->error.empty()) {
        rep << "FAIL preview " << pa->error << " " << pb->error << "\n";
        return 1;
    }
    mg::Plan plan;
    plan.omsi_root = root;
    plan.a_dir = root / "maps" / a;
    plan.b_dir = root / "maps" / b;
    plan.folder = omsi::wide_to_utf8(folder);
    plan.friendly = plan.folder;
    plan.pb.rot_deg = rot;
    plan.pb.tx = (pa->max_x + gap * mg::kCell + (pb->max_x - pb->min_x) * 0.5) - pb->pivot_x;
    plan.pb.ty = pa->pivot_y - pb->pivot_y;
    plan.pb.dz = mg::matching_dz(*pa, plan.pa, *pb, plan.pb);
    const auto ca = mg::covered_cells(*pa, plan.pa), cb = mg::covered_cells(*pb, plan.pb);
    plan.bridge = mg::auto_bridge(ca, cb);
    rep << "A tiles " << pa->tiles.size() << " cells " << ca.size() << " splines " << pa->splines << " objects " << pa->objects << "\n";
    rep << "B tiles " << pb->tiles.size() << " cells " << cb.size() << " splines " << pb->splines << " objects " << pb->objects << "\n";
    rep << "gap m " << mg::footprint_gap(*pa, plan.pa, *pb, plan.pb) << " bridge " << plan.bridge.size()
        << " connected " << mg::cells_connected(ca, cb, plan.bridge) << " dz " << plan.pb.dz << "\n";
    mg::Progress pr;
    const auto t0 = std::chrono::steady_clock::now();
    mg::run_merge(plan, pr);
    rep << "seconds " << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << "\n";
    for (const auto& l : pr.report) rep << "  " << l << "\n";
    rep << (pr.ok ? "OK" : "FAIL " + pr.error) << "\n";
    return pr.ok ? 0 : 1;
}

// --selftest-restore <maps\Name\global.cfg> <report.txt>: edit copy -> publish -> restore points round trip on a
// throwaway map (writes its first tile). Exit code 0 when every step matched.
static int selftest_restore_points(const std::filesystem::path& cfg, const std::filesystem::path& report) {
    std::ofstream rep(report, std::ios::trunc);
    int fails = 0;
    auto check = [&](bool ok, const std::string& what) {
        rep << (ok ? "OK   " : "FAIL ") << what << "\n";
        if (!ok) ++fails;
    };
    auto read_all = [](const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    auto ws = omsi::map::ensure_editor_map_workspace(cfg);
    check(ws.has_value(), "edit copy created");
    if (!ws) return 1;
    const auto live = omsi::map::workspace_live_map_dir(*ws);
    check(ws->actual_dir.parent_path().filename() == ".feditor", "edit copy outside maps\\: " + omsi::path_utf8(ws->actual_dir));
    rep << "pending at open: " << omsi::map::workspace_pending_changes(*ws) << "\n";
    std::filesystem::path tile;
    for (const auto& e : std::filesystem::directory_iterator(live))
        if (e.path().extension() == ".map") { tile = e.path().filename(); break; }
    check(!tile.empty(), "tile found " + omsi::path_utf8(tile));
    const std::string v0 = read_all(live / tile);
    auto edit = [&](const std::string& tag) {
        const auto p = ws->actual_dir / tile;
        omsi::fsutil::break_link(p);
        std::ofstream o(p, std::ios::binary | std::ios::app);
        o << "\r\n" << tag << "\r\n";
    };
    edit("v1");
    check(omsi::map::workspace_pending_changes(*ws) >= 1, "edit seen as pending");
    check(read_all(live / tile) == v0, "live map untouched before save");
    check(omsi::map::publish_workspace_to_live(*ws, "Guardado") >= 1, "save published");
    const std::string v1 = read_all(live / tile);
    check(v1 != v0 && v1.find("v1") != std::string::npos, "live has v1");
    check(omsi::map::workspace_pending_changes(*ws) == 0, "nothing pending after save");
    const auto key = omsi::map::restore_create_point(live, "clave v1", true);
    check(!key.empty(), "key point " + key);
    edit("v2");
    omsi::map::publish_workspace_to_live(*ws, "Guardado");
    check(read_all(live / tile).find("v2") != std::string::npos, "live has v2");
    std::size_t n = 0;
    check(omsi::map::restore_apply_point(live, key, &n) && read_all(live / tile) == v1, "restore key point -> v1");
    check(omsi::map::restore_apply_point(live, omsi::map::kBaselinePointId, &n) && read_all(live / tile) == v0,
          "restore original -> v0");
    const auto pts = omsi::map::restore_list_points(live);
    std::string undo_id;
    for (const auto& p : pts)
        if (p.label == "Antes de restaurar") { undo_id = p.id; break; }
    check(!undo_id.empty() && omsi::map::restore_apply_point(live, undo_id, &n) && read_all(live / tile) == v1,
          "undo the restore -> v1");
    for (const auto& p : omsi::map::restore_list_points(live))
        rep << "point " << p.id << " | " << p.label << " | key=" << p.key << " files=" << p.files << "\n";
    rep << "store bytes: " << omsi::map::restore_store_bytes(live) << "\n";
    (void)omsi::map::discard_editor_workspace(*ws);
    check(!std::filesystem::exists(ws->actual_dir), "edit copy removed");
    rep << (fails ? "FAILED " : "PASSED ") << fails << "\n";
    return fails ? 1 : 0;
}

#ifdef _WIN32
// A tidy install folder: the editor's DLLs, data folders and docs get the Hidden attribute, so Explorer shows the
// .exe (and the user's own files) only. Nothing moves: the updater and the program find everything as before.
// Not in a build tree (a CMakeCache.txt one folder up).
static void hide_install_payload() {
    std::error_code ec;
    wchar_t buf[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, buf, MAX_PATH)) return;
    const std::filesystem::path exe(buf);
    const auto dir = exe.parent_path();
    if (std::filesystem::exists(dir.parent_path() / "CMakeCache.txt", ec)) return;
    static const wchar_t* kDirs[] = {L"assets", L"tools", L"shaders", L"third_party", L"vkd3d"};
    static const wchar_t* kFiles[] = {L"LICENSE", L"NOTICE.md", L"README.md"};
    auto hide = [](const std::filesystem::path& p) {
        const DWORD a = GetFileAttributesW(p.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_HIDDEN))
            SetFileAttributesW(p.c_str(), a | FILE_ATTRIBUTE_HIDDEN);
    };
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        const auto& p = e.path();
        std::wstring ext = p.extension().wstring();
        for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
        if (e.is_regular_file(ec) && (ext == L".dll" || ext == L".pdb" || (ext == L".exe" && p != exe))) hide(p);
    }
    for (const auto* d : kDirs) hide(dir / d);
    for (const auto* f : kFiles) hide(dir / f);
}
#endif

#ifdef _WIN32
// The editor opens no console. Started from a terminal its messages go there; --console opens one for them.
static void open_console(int argc, char** argv) {
    bool own = false;
    for (int i = 1; i < argc; ++i) own = own || std::strcmp(argv[i], "--console") == 0;
    const DWORD t = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    if (!own && (t == FILE_TYPE_DISK || t == FILE_TYPE_PIPE)) return; // redirected: already going somewhere
    if (!(own ? AllocConsole() : AttachConsole(ATTACH_PARENT_PROCESS))) return;
    FILE* f = nullptr;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
    if (own) freopen_s(&f, "CONIN$", "r", stdin);
    SetConsoleOutputCP(CP_UTF8);
}
#endif

#ifdef _WIN32
static void guard_exit() {
    // Exit guard: the editor has saved and closed; if the process is still here 4 s later (a static
    // destructor or a worker joining forever - the window was gone and the process stayed for
    // minutes), write where the main thread is to exit_hang.log and end the process.
    static void* s_main_th = omsi::crash_report::open_current_thread();
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(4));
        if (std::FILE* f = std::fopen("exit_hang.log", "a")) {
            for (int k = 0; k < 3; ++k) {
                char st[1600];
                omsi::crash_report::sample_thread_stack(s_main_th, st, sizeof(st));
                std::fprintf(f, "EXIT_HANG sample %d: %s\n", k, st);
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
            std::fclose(f);
        }
        TerminateProcess(GetCurrentProcess(), 0);
    }).detach();
}
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    // started by an AI's program, to talk to the open editor (omsi/mcp.hpp): nothing else may write on its output
    if (argc > 1 && std::strcmp(argv[1], "--mcp") == 0) return omsi::mcp::bridge();
    open_console(argc, argv);
    // Before any HWND: PerMonitorV2 so 4K@200% does not bitmap-scale and desync clicks
    // (GLFW #845/#2530). Manifest also declares this; call is belt-and-suspenders.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    omsi::crash_report::install();
    omsi::ui::dark::enable_process();
    hide_install_payload();
    omsi::warm_module_async(GetModuleHandleW(nullptr));
#endif

    omsi::log::init();

    omsi::log::info("omsi_f4_viewer start");
    // The saved interface language before the first window (loading DirectX 12, updates): it was only applied
    // once the editor panel came up, so every start-up dialog was in Spanish.
    try {
        omsi::ui::i18n::set_language(omsi::ui::i18n::lang_from_int(omsi::map::load_editor_ui_settings({}).language));
    } catch (...) {
    }
#ifdef _WIN32
    // Before anything loads d3d12.dll/dxgi.dll (delay-loaded): pick d3d12 / vulkan (vkd3d) / warp, and
    // relaunch with the next backend at once if no device can be created (docs/GFX_BACKENDS.md).
    omsi::gfx::backend::select_early();
#endif

    omsi::log::info("log file: " + omsi::path_utf8(omsi::log::log_path()));
    omsi::crash_report::note("main boot");

    std::filesystem::path omsi_root = find_omsi_root();
    bool omsi_from_cli = false;

    bool headless_dump = false;

    bool load_only = false;
    bool cli_view_only = false;

    int launch_map = -1;
    std::string cli_beamng_level, cli_beamng_spawn;
    float cli_beamng_radius = 0.f;

    int launch_entry = -1; // -1 = not set on CLI; used as dialog default when >= 0

    int max_frames = -1;
    int stream_stress_hops = 0;
    bool debug_cube = false;
    bool debug_o3d = false;
    bool debug_model_cfg = false;
    bool debug_bus = false;
    bool editor_verify = false;
    bool test_spline_creator = false;
    bool sa_entry_hop_test = false;
    std::int32_t sa_watch_id = 14355;
    bool spline_creator = false;
    std::filesystem::path spline_creator_sli;
    std::filesystem::path debug_o3d_path;
    std::filesystem::path model_cfg_path;
    std::filesystem::path bus_path;
    std::filesystem::path screenshot_path;
    std::filesystem::path map_path;
    float rot_deg_fixed = -1.f;
    int axis_mode = 0;
    float origin_rx = -43.9091f, origin_ry = 90.f, origin_rz = 0.f;
    float origin_tx = 0.f, origin_ty = 0.f, origin_tz = 0.f;
    bool has_origin_trans = false;
    std::string vehicle_test_scenario;
    std::filesystem::path vehicle_test_script;

#ifdef _WIN32
    WinCommandLine wcmd{};
    if (wcmd.argv) {
        for (int i = 1; i < wcmd.argc; ++i) {
            const wchar_t* arg = wcmd.argv[i];
            if (warg_is(arg, L"--selftest-merge") && i + 5 < wcmd.argc)
                return selftest_merge(wcmd.argv[i + 1], wcmd.argv[i + 2], wcmd.argv[i + 3], wcmd.argv[i + 4],
                                      wcmd.argv[i + 5], i + 6 < wcmd.argc ? _wtof(wcmd.argv[i + 6]) : 0.0,
                                      i + 7 < wcmd.argc ? _wtoi(wcmd.argv[i + 7]) : 1);
            if (warg_is(arg, L"--selftest-restore") && i + 2 < wcmd.argc)
                return selftest_restore_points(wcmd.argv[i + 1], wcmd.argv[i + 2]);
            if (warg_is(arg, L"--omsi") && i + 1 < wcmd.argc) {
                omsi_root = std::filesystem::path(wcmd.argv[++i]);
                omsi_from_cli = true;
            } else if (warg_is(arg, L"--dump-maps")) headless_dump = true;
            else if (warg_is(arg, L"--load-only")) load_only = true;
            else if (warg_is(arg, L"--view-only")) cli_view_only = true;
            else if (warg_is(arg, L"--gfx") && i + 1 < wcmd.argc) ++i; // read by gfx::backend::select_early
            else if (warg_is(arg, L"--debug-cube")) debug_cube = true;
            else if (warg_is(arg, L"--debug-o3d")) {
                debug_o3d = true;
                if (i + 1 < wcmd.argc && wcmd.argv[i + 1][0] != L'-')
                    debug_o3d_path = normalize_cli_path(std::filesystem::path(normalize_cli_wpath(wcmd.argv[++i])));
            } else if (warg_is(arg, L"--model-cfg")) {
                debug_model_cfg = true;
                if (i + 1 < wcmd.argc && wcmd.argv[i + 1][0] != L'-')
                    model_cfg_path = normalize_cli_path(std::filesystem::path(normalize_cli_wpath(wcmd.argv[++i])));
            } else if (warg_is(arg, L"--bus")) {
                debug_bus = true;
                if (i + 1 < wcmd.argc && wcmd.argv[i + 1][0] != L'-')
                    bus_path = normalize_cli_path(std::filesystem::path(normalize_cli_wpath(wcmd.argv[++i])));
            } else if (warg_is(arg, L"--launch-map") && i + 1 < wcmd.argc) launch_map = _wtoi(wcmd.argv[++i]);
            else if (warg_is(arg, L"--beamng") && i + 1 < wcmd.argc) cli_beamng_level = wide_to_utf8(wcmd.argv[++i]);
            else if (warg_is(arg, L"--beamng-spawn") && i + 1 < wcmd.argc) cli_beamng_spawn = wide_to_utf8(wcmd.argv[++i]);
            else if (warg_is(arg, L"--beamng-radius") && i + 1 < wcmd.argc) cli_beamng_radius = static_cast<float>(_wtof(wcmd.argv[++i]));
            else if (warg_is(arg, L"--map") && i + 1 < wcmd.argc)
                map_path = normalize_cli_path(std::filesystem::path(normalize_cli_wpath(wcmd.argv[++i])));
            else if (warg_is(arg, L"--entry") && i + 1 < wcmd.argc) launch_entry = _wtoi(wcmd.argv[++i]);
            else if (warg_is(arg, L"--frames") && i + 1 < wcmd.argc) max_frames = _wtoi(wcmd.argv[++i]);
            else if (warg_is(arg, L"--stream-stress") && i + 1 < wcmd.argc)
                stream_stress_hops = _wtoi(wcmd.argv[++i]);
            else if (warg_is(arg, L"--editor-verify")) editor_verify = true;
            else if (warg_is(arg, L"--test-spline-creator")) test_spline_creator = true;
            else if (warg_is(arg, L"--sa-entry-hop-test")) sa_entry_hop_test = true;
            else if (warg_is(arg, L"--sa-watch-id") && i + 1 < wcmd.argc)
                sa_watch_id = _wtoi(wcmd.argv[++i]);
            else if (warg_is(arg, L"--spline-creator")) spline_creator = true;
            else if (warg_is(arg, L"--sli") && i + 1 < wcmd.argc)
                spline_creator_sli = normalize_cli_path(std::filesystem::path(normalize_cli_wpath(wcmd.argv[++i])));
            else if (warg_is(arg, L"--rot-deg") && i + 1 < wcmd.argc) rot_deg_fixed = static_cast<float>(_wtof(wcmd.argv[++i]));
            else if (warg_is(arg, L"--axis-mode") && i + 1 < wcmd.argc) axis_mode = _wtoi(wcmd.argv[++i]);
            else if (warg_is(arg, L"--origin-rot") && i + 3 < wcmd.argc) {
                origin_rx = static_cast<float>(_wtof(wcmd.argv[++i]));
                origin_ry = static_cast<float>(_wtof(wcmd.argv[++i]));
                origin_rz = static_cast<float>(_wtof(wcmd.argv[++i]));
            } else if (warg_is(arg, L"--origin-trans") && i + 3 < wcmd.argc) {
                origin_tx = static_cast<float>(_wtof(wcmd.argv[++i]));
                origin_ty = static_cast<float>(_wtof(wcmd.argv[++i]));
                origin_tz = static_cast<float>(_wtof(wcmd.argv[++i]));
                has_origin_trans = true;
            } else if (warg_is(arg, L"--screenshot") && i + 1 < wcmd.argc)
                screenshot_path = std::filesystem::path(wcmd.argv[++i]);
            else if (warg_is(arg, L"--log") && i + 1 < wcmd.argc) {
                omsi::log::shutdown();
                omsi::log::init(wide_to_utf8(wcmd.argv[++i]));
            } else if (warg_is(arg, L"--vehicle-test") && i + 1 < wcmd.argc)
                vehicle_test_scenario = wide_to_utf8(wcmd.argv[++i]);
            else if (warg_is(arg, L"--vehicle-test-script") && i + 1 < wcmd.argc)
                vehicle_test_script = std::filesystem::path(wcmd.argv[++i]);
            else if (warg_is(arg, L"--vehicle-test-bus") && i + 1 < wcmd.argc)
                bus_path = normalize_cli_path(std::filesystem::path(normalize_cli_wpath(wcmd.argv[++i])));
        }
    }
#else
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--omsi" && i + 1 < argc) {
            omsi_root = path_from_utf8(argv[++i]);
            omsi_from_cli = true;
        } else if (arg == "--dump-maps") headless_dump = true;
        else if (arg == "--load-only") load_only = true;
        else if (arg == "--view-only") cli_view_only = true;
        else if (arg == "--debug-cube") debug_cube = true;
        else if (arg == "--debug-o3d") {
            debug_o3d = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') debug_o3d_path = normalize_cli_path(path_from_utf8(argv[++i]));
        } else if (arg == "--model-cfg") {
            debug_model_cfg = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') model_cfg_path = normalize_cli_path(path_from_utf8(argv[++i]));
        } else if (arg == "--bus") {
            debug_bus = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') bus_path = normalize_cli_path(path_from_utf8(argv[++i]));
        } else if (arg == "--launch-map" && i + 1 < argc) launch_map = std::stoi(argv[++i]);
        else if (arg == "--map" && i + 1 < argc) map_path = normalize_cli_path(path_from_utf8(argv[++i]));
        else if (arg == "--entry" && i + 1 < argc) launch_entry = std::stoi(argv[++i]);
        else if (arg == "--frames" && i + 1 < argc) max_frames = std::stoi(argv[++i]);
        else if (arg == "--stream-stress" && i + 1 < argc) stream_stress_hops = std::stoi(argv[++i]);
        else if (arg == "--editor-verify") editor_verify = true;
        else if (arg == "--test-spline-creator") test_spline_creator = true;
        else if (arg == "--sa-entry-hop-test") sa_entry_hop_test = true;
        else if (arg == "--sa-watch-id" && i + 1 < argc) sa_watch_id = std::stoi(argv[++i]);
        else if (arg == "--spline-creator") spline_creator = true;
        else if (arg == "--sli" && i + 1 < argc) spline_creator_sli = normalize_cli_path(path_from_utf8(argv[++i]));
        else if (arg == "--rot-deg" && i + 1 < argc) rot_deg_fixed = std::stof(argv[++i]);
        else if (arg == "--axis-mode" && i + 1 < argc) axis_mode = std::stoi(argv[++i]);
        else if (arg == "--origin-rot" && i + 3 < argc) {
            origin_rx = std::stof(argv[++i]);
            origin_ry = std::stof(argv[++i]);
            origin_rz = std::stof(argv[++i]);
        } else if (arg == "--origin-trans" && i + 3 < argc) {
            origin_tx = std::stof(argv[++i]);
            origin_ty = std::stof(argv[++i]);
            origin_tz = std::stof(argv[++i]);
            has_origin_trans = true;
        } else if (arg == "--screenshot" && i + 1 < argc) screenshot_path = path_from_utf8(argv[++i]);
        else if (arg == "--log" && i + 1 < argc) {
            omsi::log::shutdown();
            omsi::log::init(argv[++i]);
        } else if (arg == "--vehicle-test" && i + 1 < argc) {
            vehicle_test_scenario = argv[++i];
        } else if (arg == "--vehicle-test-script" && i + 1 < argc) {
            vehicle_test_script = path_from_utf8(argv[++i]);
        } else if (arg == "--vehicle-test-bus" && i + 1 < argc) {
            bus_path = normalize_cli_path(path_from_utf8(argv[++i]));
        }
    }
#endif

    if (!vehicle_test_scenario.empty() || !vehicle_test_script.empty()) {
        if (bus_path.empty()) {
            omsi::log::error("--vehicle-test requires --vehicle-test-bus <path.bus>");
            omsi::log::shutdown();
            return 2;
        }
        const int rc = vehicle_test_script.empty()
                           ? omsi::test::VehicleTestRunner::run(bus_path, omsi_root, vehicle_test_scenario)
                           : omsi::test::VehicleTestRunner::run_script_file(bus_path, omsi_root, vehicle_test_script);
        omsi::log::shutdown();
        return rc;
    }

    if (spline_creator) {
        omsi::app::SplineCreatorCli cli{};
        cli.omsi_root = omsi_root.empty() ? omsi::app::default_omsi_root() : omsi_root;
        cli.open_sli = spline_creator_sli;
        const int rc = omsi::app::run_spline_creator_app(cli);
        return rc;
    }

    if (debug_cube) {
        const int rc = omsi::app::run_hello_cube_app(max_frames);
        omsi::log::shutdown();
        return rc;
    }

    if (debug_model_cfg) {
        if (model_cfg_path.empty() && !omsi_root.empty())
            model_cfg_path = omsi_root / "Vehicles/GTA_admiral/model/model.cfg";
        const int rc = omsi::app::run_hello_model_cfg_app(model_cfg_path, omsi_root, max_frames, screenshot_path);
        omsi::log::shutdown();
        return rc;
    }

    if (debug_bus) {
        if (omsi_root.empty()) omsi_root = find_omsi_root();
        if (bus_path.empty()) {
            if (omsi_root.empty() || !std::filesystem::is_directory(omsi_root / "Vehicles")) {
                omsi::log::error("--bus sin ruta: hace falta --omsi con carpeta Vehicles");
                omsi::log::shutdown();
                return 2;
            }
            const auto picked = omsi::ui::show_bus_picker(omsi_root);
            if (!picked) {
                omsi::log::info("bus picker cancelled");
                omsi::log::shutdown();
                return 0;
            }
            bus_path = *picked;
        }
        const int rc = omsi::app::run_hello_bus_app(bus_path, omsi_root, max_frames, screenshot_path);
        omsi::log::shutdown();
        return rc;
    }

    if (debug_o3d) {
        const int rc = omsi::app::run_hello_o3d_app(debug_o3d_path, omsi_root, max_frames, screenshot_path, rot_deg_fixed,
                                                   axis_mode, origin_rx, origin_ry, origin_rz, origin_tx, origin_ty,
                                                   origin_tz, has_origin_trans);
        omsi::log::shutdown();
        return rc;
    }

    // Game choice (top of the launcher). This loop alternates the OMSI launcher and the BeamNG one as many
    // times as the user switches games; nothing is persisted until a launcher confirms, so switching never
    // rewrites the "game" preference nor kills the process.
    const bool cli_map_choice = !map_path.empty() || launch_map >= 0 || headless_dump || load_only;
    bool want_beamng = !debug_cube && (!cli_beamng_level.empty() || (!cli_map_choice && bng::load_prefs().game == "beamng"));
    std::optional<omsi::launcher::LaunchSelection> selection;
    omsi::options::OmsiOptions game_opts{};
    bool omsi_ready = false;
    // Map chosen with "Cargar mapa" from inside the BeamNG editor (rc 100): reopen it in OMSI mode.
    std::filesystem::path bng_switch_map, bng_switch_omsi;
    std::size_t bng_switch_entry = 0;
    bool bng_switch_view_only = false, have_bng_switch = false;

    // The "game" preference (which launcher opens next time) is written only on confirmation.
    auto save_game_pref = [](const char* game) {
        auto pr = bng::load_prefs();
        if (pr.game == game) return;
        pr.game = game;
        bng::save_prefs(pr);
        omsi::log::info(std::string("prefs: game=") + game);
    };
    // BeamNG does not need OMSI, so the OMSI root is resolved lazily, only when that side is entered.
    auto prepare_omsi = [&]() -> bool {
        if (omsi_ready) return true;
        if (!debug_cube) {
            if (omsi_from_cli && omsi::options::is_valid_omsi_root(omsi_root)) {
                omsi::options::save_omsi_root(omsi_root);
            } else {
                omsi_root = omsi::launcher::ensure_omsi_root(omsi_root);
            }
            if (!omsi::options::is_valid_omsi_root(omsi_root)) {
                omsi::log::error("OMSI 2 not found / not selected");
                std::cerr << "OMSI 2 no encontrado. Elegí la carpeta o usa --omsi \"…\\OMSI 2\"\n";
                return false;
            }
        }
        game_opts = debug_cube ? omsi::options::OmsiOptions{} : omsi::options::load_options(omsi_root);
        if (!debug_cube) omsi::log::info("omsi_root: " + omsi::path_utf8(omsi_root));
        omsi_ready = true;
        return true;
    };

    bool start_menu = false;     // the map explorer by itself comes first, with no map and no editor behind it
    std::optional<std::filesystem::path> recover_now; // (said yes when the program started: not asked again)
    const auto recovered_text = [](const omsi::map::RecoveredEdits& r, const wchar_t* head, const wchar_t* foot) {
        const std::wstring when(r.when.begin(), r.when.end());
        wchar_t size[32]{};
        std::swprintf(size, 32, L"%.1f MB", static_cast<double>(r.bytes) / 1048576.0);
        return std::wstring(omsi::ui::i18n::tr_litw(head)) + omsi::ui::i18n::tr_litw(L"Mapa: ") + r.live.filename().wstring() + L"\n" +
               omsi::ui::i18n::tr_litw(L"Último cambio: ") + when + L"\n" + omsi::ui::i18n::tr_litw(L"Archivos: ") +
               std::to_wstring(r.files + r.removed.size()) + L" (" + size + L")\n" + omsi::ui::i18n::tr_litw(L"Guardado en: ") + r.dir.wstring() +
               (*foot ? omsi::ui::i18n::tr_litw(foot) : L"");
    };
    for (int hop = 0; hop < 64 && !selection; ++hop) {
        if (want_beamng) {
            omsi::app::BeamngFlowArgs bargs;
            bargs.omsi_root = omsi_root;
            bargs.max_frames = max_frames;
            bargs.screenshot_path = screenshot_path;
            bargs.cli_level = cli_beamng_level;
            bargs.cli_spawn = cli_beamng_spawn;
            bargs.cli_radius = cli_beamng_radius;
            cli_beamng_level.clear(); // CLI overrides apply to the first pass only
            cli_beamng_spawn.clear();
            cli_beamng_radius = 0.f;
            omsi::app::BeamngFlowResult bres;
            const int brc = omsi::app::run_beamng_flow(bargs, bres);
            if (bres.editor_ran) {
                if (bres.rc == 100 && !bres.switch_map.empty()) {
                    // "Cargar mapa" inside BeamNG: keep going in OMSI mode with the chosen map.
                    save_game_pref("omsi");
                    bng_switch_map = bres.switch_map;
                    bng_switch_omsi = bres.switch_omsi;
                    bng_switch_entry = bres.switch_entry;
                    bng_switch_view_only = bres.switch_view_only;
                    have_bng_switch = true;
                    want_beamng = false;
                    continue;
                }
                omsi::log::info("beamng flow done rc=" + std::to_string(brc));
                omsi::log::shutdown();
                return brc;
            }
            if (bres.switch_to_omsi) {
                want_beamng = false;
                continue;
            }
            if (bres.rc != 0) { // failed before the editor opened (level / shim / VFS)
                omsi::log::shutdown();
                return bres.rc;
            }
            omsi::log::info("launcher cancelled");
            omsi::log::shutdown();
            return 0;
        }

        if (!prepare_omsi()) {
            omsi::log::shutdown();
            return 1;
        }

        if (headless_dump) {
            const int n = omsi::launcher::dump_maps_catalog(omsi_root);
            omsi::log::info("--dump-maps done, count=" + std::to_string(n));
            omsi::log::shutdown();
            return n > 0 ? 0 : 2;
        }

        if (have_bng_switch) {
            omsi::launcher::LaunchSelection sel{};
            sel.omsi_root = bng_switch_omsi.empty() ? omsi_root : bng_switch_omsi;
            sel.global_cfg = bng_switch_map;
            sel.entrypoint_index = bng_switch_entry;
            sel.view_only = bng_switch_view_only;
            sel.confirmed = true;
            have_bng_switch = false;
            selection = sel;
            omsi::log::info("beamng -> OMSI map: " + omsi::path_utf8(bng_switch_map));
            break;
        }

        if (!map_path.empty()) {
            std::filesystem::path cfg = map_path;
            if (std::filesystem::is_directory(cfg)) cfg /= "global.cfg";
            else if (cfg.extension().empty() || cfg.filename() != "global.cfg") {
                const auto candidate = omsi_root / "maps" / map_path / "global.cfg";
                if (std::filesystem::exists(candidate)) cfg = candidate;
            }
            if (!std::filesystem::exists(cfg)) {
                omsi::log::error("map not found: " + omsi::path_utf8(map_path));
                omsi::log::shutdown();
                return 2;
            }
            omsi::launcher::LaunchSelection sel{};
            sel.omsi_root = omsi_root;
            sel.global_cfg = cfg;
            sel.entrypoint_index = launch_entry < 0 ? 0u : static_cast<std::size_t>(launch_entry);
            sel.confirmed = true;
            sel.view_only = cli_view_only;
            selection = sel;
            omsi::log::info("editor map path: " + omsi::path_utf8(cfg) + (cli_view_only ? " [VIEW-ONLY]" : ""));
            break;
        }
        if (launch_map >= 0) {
            const auto cfgs = omsi::map::discover_maps(omsi_root / "maps");
            if (static_cast<std::size_t>(launch_map) >= cfgs.size()) {
                omsi::log::error("--launch-map index out of range");
                omsi::log::shutdown();
                return 2;
            }
            omsi::launcher::LaunchSelection sel{};
            sel.omsi_root = omsi_root;
            sel.global_cfg = cfgs[static_cast<std::size_t>(launch_map)];
            sel.entrypoint_index = launch_entry < 0 ? 0u : static_cast<std::size_t>(launch_entry);
            sel.confirmed = true;
            sel.view_only = cli_view_only;
            selection = sel;
            break;
        }

#ifdef _WIN32
        // Feditor update: checked as soon as the .exe opens, before the map picker (with a progress window)
        {
            static bool s_startup_update_done = false;
            if (!s_startup_update_done) {
                s_startup_update_done = true;
                // (with the start menu nobody waits for the answer: it says so when it comes)
                if (omsi::app::start_menu_wanted()) omsi::updater::start_check();
                else if (omsi::updater::run_startup_update()) {
                    omsi::log::info("updater: installing, exiting");
                    omsi::log::shutdown();
                    return 0;
                }
            }
        }
#endif
        const auto last_map = omsi::options::resolve_last_map(game_opts);
#ifdef _WIN32
        // The last session died with changes that were not saved: straight back to that map with them, if wanted
        if (const auto died = omsi::map::stash_crashed_workspaces(omsi_root); !died.empty()) {
            const auto& r = died.front();
            const int ans = omsi::ui::dark::message_box(
                nullptr, recovered_text(r, L"Feditor se cerró de golpe la última vez, pero tus cambios no se perdieron.\n\n",
                                        L"\n\nSí = abrir ese mapa y seguir donde quedaste\nNo = ahora no (se vuelve a ofrecer al abrir ese mapa)").c_str(),
                omsi::ui::i18n::tr_litw(L"Feditor — Recuperar cambios"), MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_DEFBUTTON1);
            if (ans == IDYES) {
                omsi::launcher::LaunchSelection sel{};
                sel.omsi_root = omsi_root;
                sel.global_cfg = r.live / "global.cfg";
                std::error_code rec;
                if (last_map && std::filesystem::equivalent(*last_map, sel.global_cfg, rec)) sel.entrypoint_index = game_opts.last_entrypoint_index;
                sel.confirmed = true;
                selection = sel;
                recover_now = r.dir;
                save_game_pref("omsi");
                break;
            }
        }
        // Normal start: straight into the editor with the last map and the map explorer (thumbnails) open on top,
        // instead of the old list window, also the first time or when the last map is gone.
        {
            std::error_code fec;
            const auto tmpl = omsi::map::omsi_new_map_template(omsi_root) / "global.cfg";
            const bool has_tmpl = std::filesystem::exists(tmpl, fec), has_last = last_map && std::filesystem::exists(*last_map, fec);
            const auto any = has_tmpl || has_last ? std::vector<std::filesystem::path>{} : omsi::map::discover_maps(omsi_root / "maps");
            if (has_tmpl || has_last || !any.empty()) {
                omsi::launcher::LaunchSelection sel{};
                sel.omsi_root = omsi_root;
                sel.global_cfg = has_last ? *last_map : any.empty() ? tmpl : any.front();
                sel.entrypoint_index = has_last ? game_opts.last_entrypoint_index : 0;
                sel.view_only = !has_last;
                sel.confirmed = true;
                // no map is loaded before one is picked: OMSI's own empty template (one blank tile, view-only, never
                // remembered as the last map) stands behind the explorer until a map is chosen there
                if (std::getenv("FEDITOR_START_LAST_MAP") == nullptr && has_tmpl) {
                    sel.global_cfg = tmpl;
                    sel.entrypoint_index = 0;
                    sel.view_only = true;
                }
                start_menu = omsi::app::start_menu_wanted() && max_frames < 0 && screenshot_path.empty() && !editor_verify &&
                             !test_spline_creator && !sa_entry_hop_test && !load_only;
                selection = sel;
                save_game_pref("omsi");
                omsi::ui::map_hub::set_context(omsi_root, {});
                omsi::ui::map_hub::open_browser();
                omsi::log::info("start: map explorer over " + omsi::path_text(sel.global_cfg));
                break;
            }
            // no maps at all in that folder: another one is asked for
            omsi::ui::dark::message_box(nullptr, omsi::ui::i18n::tr_litw(L"En esa carpeta de OMSI 2 no hay mapas.\n\nElegí la carpeta donde está Omsi.exe."),
                                        L"Feditor", MB_OK | MB_ICONWARNING);
            const auto dir = omsi::launcher::browse_omsi_root(nullptr);
            if (!dir) {
                omsi::log::info("no OMSI folder with maps chosen");
                omsi::log::shutdown();
                return 0;
            }
            if (omsi::options::is_valid_omsi_root(*dir)) {
                omsi_root = dir->lexically_normal();
                omsi::options::save_omsi_root(omsi_root);
                game_opts = omsi::options::load_options(omsi_root);
            }
            continue;
        }
#endif
    }

    if (!selection || !selection->confirmed) {
        omsi::log::info("launcher cancelled");
        omsi::log::shutdown();
        return 0;
    }

    omsi::ui::LoadingScreen boot_loading{};
    auto boot_progress = [&](float fraction, const std::string& status) {
        if (fraction >= 1.f) {
            boot_loading.update(1.f, status.empty() ? omsi::ui::i18n::tr_lit("Listo") : status);
            boot_loading.close();
            return;
        }
        boot_loading.open(omsi::ui::i18n::tr_litw(L"Feditor — Cargando editor"));
        boot_loading.update(fraction, status);
    };
    boot_progress(0.02f, omsi::ui::i18n::tr_lit("Iniciando…"));

    std::shared_ptr<omsi::app::WarmEditor> warm;
    bool start_play = false;
    std::function<void(omsi::ui::EditorSidePanel&)> start_session;
#ifdef _WIN32
    if (start_menu) {
        auto pick = omsi::app::run_start_menu(omsi_root, game_opts.tex_max_256, boot_progress);
        if (pick.kind == omsi::app::StartPick::Kind::Quit) {
            boot_loading.close();
            pick.warm.reset();
            omsi::sco::stop_font_index();
            omsi::log::shutdown();
            guard_exit();
            return pick.rc;
        }
        if (pick.kind == omsi::app::StartPick::Kind::Map) {
            selection->global_cfg = pick.global_cfg;
            if (!pick.omsi_root.empty()) selection->omsi_root = pick.omsi_root;
            selection->entrypoint_index = pick.entry;
            selection->view_only = pick.view_only;
            start_play = pick.play;
        }
        start_session = std::move(pick.session);
        warm = std::move(pick.warm);
        boot_progress(0.03f, omsi::ui::i18n::tr_lit("Iniciando…"));
    }
#endif

    if (!selection->omsi_root.empty() && omsi::options::is_valid_omsi_root(selection->omsi_root)) {
        omsi_root = selection->omsi_root;
        omsi::options::save_omsi_root(omsi_root);
        game_opts = omsi::options::load_options(omsi_root);
    }
    std::filesystem::path map_cfg = selection->global_cfg;
    std::optional<omsi::map::EditorMapWorkspace> current_ws;
    // What a session that died left of this map: put into the edit copy before anything of it is read, if the user wants it.
    const auto offer_recovered = [&](const omsi::map::EditorMapWorkspace& ws) {
        omsi::map::g_recovered_ask_delete.reset();
        const auto r = omsi::map::pending_recovered_edits(omsi::map::workspace_live_map_dir(ws));
        if (!r) return;
        const char* test = std::getenv("FEDITOR_TEST_RECOVER"); // (tests: "1" yes, "0" no, without asking)
        const bool sure = recover_now && *recover_now == r->dir;
        recover_now.reset();
        if (!sure && !test && std::getenv("OMSI_UI_SCRIPT")) return;
        bool yes = sure;
        if (test) yes = *test == '1';
        else if (!sure)
            yes = omsi::ui::dark::message_box(nullptr, recovered_text(*r, L"Feditor se cerró de golpe y este mapa tenía cambios sin guardar. Hay una copia.\n\n",
                                                                      L"\n\nSí = abrir el mapa con esos cambios\nNo = abrirlo como estaba guardado").c_str(),
                                              omsi::ui::i18n::tr_litw(L"Feditor — Recuperar cambios"),
                                              MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_DEFBUTTON1) == IDYES;
        if (yes && !omsi::map::apply_recovered_edits(*r, ws))
            omsi::ui::dark::message_box(nullptr, recovered_text(*r, L"Algunos archivos no se pudieron recuperar. La copia sigue entera.\n\n", L"").c_str(),
                                        omsi::ui::i18n::tr_litw(L"Feditor — Recuperar cambios"), MB_OK | MB_ICONWARNING | MB_TOPMOST);
        else omsi::map::g_recovered_ask_delete = *r;
    };
    // edit copies of older versions sat in maps\ (OMSI listed them as maps): move them to .feditor\legacy
    if (!omsi_root.empty()) {
        if (const auto moved = omsi::map::migrate_legacy_workspaces(omsi_root))
            omsi::log::info("moved " + std::to_string(moved) + " old edit copies out of maps\\ (.feditor\\legacy)");
        // a map picked from an old copy (maps\X_actual) opens its live map
        const auto live = omsi::map::live_map_dir_from_folder(map_cfg.parent_path());
        if (!std::filesystem::exists(map_cfg) && std::filesystem::exists(live / "global.cfg")) map_cfg = live / "global.cfg";
    }
    bool view_only = selection->view_only || cli_view_only;
    // A map another window is editing opens to look at only: the two would share one edit copy.
    const auto look_only_if_open = [&] {
        if (view_only || omsi::vfs::under_root(map_cfg) || !omsi::map::map_open_in_other_window(map_cfg)) return;
        omsi::log::warn("map open in another window of the editor, view-only here: " + omsi::path_text(map_cfg));
        view_only = true;
        if (!std::getenv("OMSI_UI_SCRIPT"))
            omsi::ui::dark::message_box(nullptr, omsi::ui::i18n::tr_litw(L"Este mapa ya está abierto en otra ventana de Feditor.\n\nAcá se abre sólo para mirar, así no se pierden los cambios de la otra."),
                                        L"Feditor", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
    };
    look_only_if_open();
    if (view_only) {
#ifdef _WIN32
        _putenv_s("OMSI_LOAD_TURBO", "1");
#else
        setenv("OMSI_LOAD_TURBO", "1", 1);
#endif
        boot_progress(0.05f, omsi::ui::i18n::tr_lit("Modo solo visualización — sin copiar workspace…"));
        omsi::log::info("VIEW-ONLY: skipping ensure_editor_map_workspace (no robocopy *_actual); "
                        "mutations will be blocked. map=" +
                        omsi::path_utf8(map_cfg));
    } else {
        boot_progress(0.05f, omsi::ui::i18n::tr_lit("Preparando workspace del mapa…"));
        if (auto ws = omsi::map::ensure_editor_map_workspace(map_cfg, boot_progress)) {
            current_ws = *ws;
            offer_recovered(*ws);
            map_cfg = ws->actual_global_cfg;
            omsi::log::info("editor using map_actual=" + omsi::path_utf8(ws->actual_dir) +
                            " (original never written: " + omsi::path_utf8(ws->original_dir) + ")");
        }
    }
    std::size_t entry_index = selection->entrypoint_index;
    std::filesystem::path switch_map;
    std::filesystem::path switch_omsi;
    std::size_t switch_entry = 0;
    omsi::app::TileStreamRequest tile_stream{};
    omsi::map::EntryPoint stream_focus{};
    bool use_stream_focus = false;
    std::optional<std::pair<std::int32_t, std::int32_t>> session_wc_anchor;
    bool restore_orbit = false;
    float restore_radius = 50.f;
    float restore_theta = 0.f;
    float restore_phi = 0.f;
    // Entry is chosen in the main launcher UI or via --entry; never show a second modal on boot.
    bool prompt_entrypoint = false;

    for (;;) {
        boot_progress(0.55f, omsi::ui::i18n::tr_lit("Leyendo global.cfg…"));
        const auto global = omsi::map::load_global_map(map_cfg);
        if (!global) {
            boot_loading.close();
            omsi::log::error("reload global.cfg failed: " + omsi::path_utf8(map_cfg));
            omsi::log::shutdown();
            return 2;
        }
        auto global_mut = *global;
        if (current_ws) {
            // Full *_actual copy: all tile paths + root under the edit folder.
            global_mut.root = current_ws->actual_dir;
            global_mut.global_cfg_path = current_ws->actual_global_cfg;
            for (auto& t : global_mut.tiles) {
                std::error_code ec;
                auto rel = std::filesystem::relative(t.tile_path, global_mut.root, ec);
                if (ec || rel.empty() || rel.begin()->string() == "..") rel = t.tile_path.filename();
                t.tile_path = (current_ws->actual_dir / rel).lexically_normal();
            }
        }
        if (global_mut.entrypoints.empty()) {
            omsi::log::warn("map has no entrypoints — spawning at (0,0,0)");
            prompt_entrypoint = false;
        }
        if (!global_mut.entrypoints.empty() && entry_index >= global_mut.entrypoints.size()) entry_index = 0;

        if (prompt_entrypoint && !use_stream_focus && !global_mut.entrypoints.empty()) {
            const auto picked = omsi::launcher::pick_entrypoint(global_mut, entry_index);
            if (!picked) {
                omsi::log::info("entrypoint pick cancelled");
                omsi::log::shutdown();
                return 0;
            }
            entry_index = *picked;
        }
        // Map reload: keep entry_index / switch_entry; entry picker only from editor UI (open_entrypoint_picker).

        // Remember live map + entry (not *_actual / *_original).
        {
            std::filesystem::path session_map = map_cfg;
            if (current_ws && !current_ws->actual_dir.empty())
                session_map = omsi::map::workspace_live_map_dir(*current_ws) / "global.cfg";
            std::error_code tec;
            const bool is_template = std::filesystem::equivalent(
                session_map.parent_path(), omsi::map::omsi_new_map_template(omsi_root), tec);
            if (!is_template) omsi::options::save_editor_session(omsi_root, session_map, entry_index);
        }

        omsi::map::EntryPoint origin_spawn{};
        const bool spawn_at_origin = global_mut.entrypoints.empty();
        if (spawn_at_origin) origin_spawn = omsi::map::default_spawn_entrypoint();

        // [worldcoordinates]: lay the tile grid out around the tile the session starts on, as OMSI lays it
        // out around the camera's tile (rows are 2.8 cm narrower per step north; anchored on the map's
        // westmost column, Spandau's crossings 24 columns east were 0.68 m off between rows). A tile-stream
        // restart keeps its session's anchor: its focus is a world position on that grid.
        if (global_mut.world_coordinates) {
            if (use_stream_focus && session_wc_anchor) {
                omsi::map::set_world_grid_anchor(global_mut, session_wc_anchor->first, session_wc_anchor->second);
            } else if (!spawn_at_origin) {
                std::int32_t agx = 0, agy = 0;
                if (omsi::map::world_grid_anchor_for_entry(global_mut, global_mut.entrypoints[entry_index], agx,
                                                           agy)) {
                    omsi::map::set_world_grid_anchor(global_mut, agx, agy);
                    session_wc_anchor = std::pair{agx, agy};
                }
            }
        }

        omsi::map::EntryPoint ep =
            use_stream_focus ? stream_focus
                             : spawn_at_origin ? origin_spawn
                                               : global_mut.entrypoints[entry_index];
        use_stream_focus = false;

        if (load_only) {
            boot_loading.close();
            auto load_opts = omsi::app::make_editor_load_opts(game_opts, omsi_root);
            load_opts.workspace = current_ws ? &*current_ws : nullptr;
            omsi::world::World world{};
            if (!world.load_map(global_mut, ep, load_opts)) {
                omsi::log::error("map load failed (--load-only)");
                omsi::log::shutdown();
                return 4;
            }
            omsi::log::info("--load-only done tiles=" + std::to_string(world.tiles().size()) +
                            " meshes=" + std::to_string(world.meshes().size()));
            omsi::log::shutdown();
            return 0;
        }

        // Map tiles load inside the editor so the side panel appears first.
        omsi::world::World world{};

        omsi::app::MapEditorConfig editor_cfg{};
        editor_cfg.omsi_root = omsi_root;
        editor_cfg.global = std::move(global_mut);
        editor_cfg.entry_index = entry_index;
        editor_cfg.load_entry = ep;
        editor_cfg.game_opts = game_opts;
        editor_cfg.max_frames = max_frames;
        editor_cfg.stream_stress_hops = stream_stress_hops;
        editor_cfg.sa_entry_hop_test = sa_entry_hop_test;
        editor_cfg.sa_watch_id = sa_watch_id;
        editor_cfg.screenshot_path = screenshot_path;
        editor_cfg.verify_mode = editor_verify;
        editor_cfg.test_spline_creator = test_spline_creator;
        editor_cfg.switch_map_out = &switch_map;
        editor_cfg.switch_omsi_out = &switch_omsi;
        editor_cfg.switch_entry_out = &switch_entry;
        editor_cfg.switch_view_only_out = &view_only; // may flip on "Cargar mapa" launcher
        editor_cfg.tile_stream = &tile_stream;
        editor_cfg.workspace = current_ws;
        editor_cfg.boot_progress = boot_progress;
        editor_cfg.view_only = view_only;
        editor_cfg.warm = std::exchange(warm, nullptr);
        editor_cfg.start_session = std::exchange(start_session, {});
        editor_cfg.start_play = std::exchange(start_play, false);
        bool ctrl_s_saved = false;
        bool had_map_edits = false;
        editor_cfg.ctrl_s_saved_out = &ctrl_s_saved;
        editor_cfg.had_map_edits_out = &had_map_edits;
        tile_stream = {};
        switch_map.clear();
        switch_omsi.clear();
        switch_entry = 0;
        if (restore_orbit) {
            editor_cfg.restore_orbit = true;
            editor_cfg.restore_radius = restore_radius;
            editor_cfg.restore_theta = restore_theta;
            editor_cfg.restore_phi = restore_phi;
            restore_orbit = false;
        }
        if (editor_verify) {
            editor_cfg.max_frames = -1;
            if (editor_cfg.screenshot_path.empty()) {
                editor_cfg.screenshot_path =
                    std::filesystem::path("_shots/editor_entry0.bmp");
            }
            editor_cfg.screenshot_entry1_path = editor_cfg.screenshot_path.parent_path() / "editor_entry1.bmp";
            std::error_code ec;
            std::filesystem::create_directories(editor_cfg.screenshot_path.parent_path(), ec);
        }

        boot_progress(0.62f, omsi::ui::i18n::tr_lit("Abriendo ventana del editor…"));
        const int rc = omsi::app::run_map_editor_app(std::move(editor_cfg), std::move(world));
        boot_loading.close();
        if (rc == 101 && tile_stream.active) {
            stream_focus = tile_stream.focus;
            use_stream_focus = true;
            prompt_entrypoint = false;
            restore_orbit = true;
            restore_radius = tile_stream.keep_radius;
            restore_theta = tile_stream.keep_theta;
            restore_phi = tile_stream.keep_phi;
            boot_progress(0.2f, omsi::ui::i18n::tr_lit("Recargando tiles (stream)…"));
            omsi::log::info("streaming tiles around (" + std::to_string(stream_focus.position.x) + "," +
                            std::to_string(stream_focus.position.y) + ")");
            continue;
        }
        // Leaving this map (quit or load another; not a tile-stream restart): the edit copy is temporary.
        // Changes Ctrl+S did not publish yet are offered once, then the copy in .feditor is removed.
        if (rc != 101 && current_ws && !view_only && !editor_verify && !test_spline_creator && !sa_entry_hop_test) {
            wchar_t ui_script[8]{};
            const bool scripted = GetEnvironmentVariableW(L"OMSI_UI_SCRIPT", ui_script, 8) > 0 ||
                                  GetEnvironmentVariableW(L"OMSI_TEST_CONFORM", ui_script, 8) > 0 ||
                                  GetEnvironmentVariableW(L"OMSI_TEST_JUNCTION", ui_script, 8) > 0;
            const std::size_t pending =
                omsi::map::g_workspace_discard_on_exit ? 0 : omsi::map::workspace_pending_changes(*current_ws);
            omsi::map::g_workspace_discard_on_exit = false;
            if (pending > 0 && !scripted) {
                const int ans = omsi::ui::dark::message_box(
                    nullptr,
                    omsi::ui::i18n::tr_litw(L"Hay cambios que todavía no están en el mapa.\n\n"
                                            L"Sí = guardarlos en el mapa (se crea un punto de restauración)\n"
                                            L"No = descartarlos"),
                    omsi::ui::i18n::tr_litw(L"Feditor — Salir del mapa"),
                    MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_DEFBUTTON1);
                if (ans == IDYES) (void)omsi::map::publish_workspace_to_live(*current_ws, "Guardado al salir");
            } else if (pending > 0) {
                omsi::log::info("ui script run: " + std::to_string(pending) + " unpublished files discarded");
            }
            (void)omsi::map::discard_editor_workspace(*current_ws);
        }
        if (rc == 100 && !switch_map.empty()) {
            if (!switch_omsi.empty() && omsi::options::is_valid_omsi_root(switch_omsi)) {
                omsi_root = switch_omsi;
                omsi::options::save_omsi_root(omsi_root);
                game_opts = omsi::options::load_options(omsi_root);
                omsi::log::info("editor switch omsi_root=" + omsi::path_utf8(omsi_root));
            }
            map_cfg = switch_map;
            entry_index = switch_entry;
            prompt_entrypoint = false; // launcher already chose entrypoint
            current_ws.reset();
            session_wc_anchor.reset();
            look_only_if_open();
            if (view_only) {
                boot_progress(0.05f, omsi::ui::i18n::tr_lit("Modo solo visualización — sin copiar workspace…"));
                omsi::log::info("VIEW-ONLY switch: no robocopy, map=" + omsi::path_utf8(map_cfg));
            } else if (omsi::vfs::under_root(map_cfg)) {
                // co-op guest: the host's version lives in RAM, nothing is copied or linked on disk
                boot_progress(0.05f, omsi::ui::i18n::tr_lit("Version del anfitrion en RAM…"));
                omsi::log::info("coop RAM switch: no workspace, map=" + omsi::path_text(map_cfg));
            } else {
                boot_progress(0.05f, omsi::ui::i18n::tr_lit("Preparando workspace del mapa…"));
                if (auto ws = omsi::map::ensure_editor_map_workspace(map_cfg, boot_progress)) {
                    current_ws = *ws;
                    offer_recovered(*ws);
                    map_cfg = ws->actual_global_cfg;
                    if (!std::filesystem::exists(map_cfg)) {
                        const auto live = omsi::map::workspace_live_map_dir(*ws) / "global.cfg";
                        omsi::log::warn("switch missing actual global.cfg, falling back to " + omsi::path_utf8(live));
                        if (std::filesystem::exists(live)) map_cfg = live;
                    }
                    omsi::log::info("editor switch → map_actual=" + omsi::path_utf8(ws->actual_dir));
                }
            }
            omsi::log::info("reloading map: " + omsi::path_utf8(map_cfg) + " entry=" + std::to_string(entry_index) +
                            (view_only ? " [VIEW-ONLY]" : " [EDIT]"));
            continue;
        }
        omsi::sco::stop_font_index();
        omsi::log::shutdown();
#if defined(_WIN32)
        guard_exit();
#endif
        return rc;
    }
}
