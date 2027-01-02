// MOD omsi_bus — spawn and drive a real OMSI 2 bus in the map editor (lives in main() until the loop).
// Replaces the GTA Vice City car (mod_vc_car). The bus is the engine's own OMSI stack:
//   - .bus + model.cfg + .o3d meshes      -> renderer chunks, model.cfg animator (doors, wheels, steering)
//   - OSC scripts, sounds, Axle_* vars    -> omsi::script::VehicleRuntime (same runtime as the viewer)
//   - keyboard.cfg [vehicles] bindings    -> omsi::inputs::VehicleInputBindings
//   - ground follow                       -> omsi::world_height over the editor terrain, splines and objects
// Simulation: openOMSI itself (ffi/omsi_vehicle_ffi, include/omsi/vehicle/oo_vehicle.h) - its scripts,
// rigid body, gearbox, sound set and auto-start, unmodified. The editor feeds it ground heights,
// obstacles, keys and the camera, and renders its pose. Without the DLL (or OMSI_CPP_BUS=1) the older
// C++ path (VehicleRuntime + BusBodyPhysics) is used.

    std::vector<omsi::bus_catalog::BusEntry> omsi_bus_catalog;
    // Scanning Vehicles/ reads every .bus (1000+ on a modded install): ~30 s that used to block the editor before its
    // first frame. It runs on a background worker; the picker shows the list once omsi_bus_catalog_pump() swaps it in.
    struct BusCatalogJob {
        std::mutex mu;
        bool done = false;
        std::vector<omsi::bus_catalog::BusEntry> result;
    };
    auto omsi_bus_catalog_job = std::make_shared<BusCatalogJob>();
    auto omsi_bus_catalog_pump = [&]() {
        const auto job = omsi_bus_catalog_job; // (kept until the lock is let go)
        if (!job) return;
        std::lock_guard<std::mutex> lk(job->mu);
        if (!job->done) return;
        omsi_bus_catalog = std::move(job->result);
        log::info("omsi bus catalog n=" + std::to_string(omsi_bus_catalog.size()) + " (background scan)");
        omsi_bus_catalog_job.reset();
    };
    // (again once the vehicle pack has been downloaded, mod_own_cars)
    auto omsi_bus_catalog_scan = [&]() {
        omsi_bus_catalog_job = std::make_shared<BusCatalogJob>();
        omsi::JobSystem::global().submit_background([job = omsi_bus_catalog_job, root = cfg.omsi_root]() {
            std::vector<omsi::bus_catalog::BusEntry> r;
            try {
                omsi::vehicle_pack::install_transit(root); // (before the list is made, for them to be in it)
                r = omsi::bus_catalog::scan_vehicles(root);
            } catch (const std::exception& ex) {
                log::warn(std::string("omsi bus catalog scan failed: ") + ex.what());
            } catch (...) {
                log::warn("omsi bus catalog scan failed");
            }
            std::lock_guard<std::mutex> lk(job->mu);
            job->result = std::move(r);
            job->done = true;
        });
    };
    if (!cfg.omsi_root.empty()) {
        omsi_bus_catalog_scan();
    } else {
        omsi_bus_catalog_job.reset();
        log::warn("omsi bus: OMSI 2 root not configured; no vehicles to list");
    }

    static constexpr std::size_t kNoChunk = static_cast<std::size_t>(-1);

    // One spawned bus. Heap-allocated: VehicleRuntime owns a thread and a mutex (not movable), and
    // MeshAnimator keeps pointers into `cfg`.
    OoTraffic* ai_traffic = nullptr; // the AI road traffic (mod_ai_traffic): the bus keeps its distance to it
    // Its vehicles as its last step left them, for the bus: the traffic itself belongs to its thread while a step runs.
    std::vector<float> ai_boxes_snap; // x y z, forward x y, half length, half width, speed of every section's box
    struct VehMatlChange {
        std::string slot_key;  // "mc:<tex>#<occurrence>" as mesh.cpp names the slot
        std::string var;
        std::filesystem::path on_path;
        std::filesystem::path o3d_path;
        int target = 0; // 0: the texture swaps to on_path; 2 / 3: item 1's night / light map at the night slot
    };
    // a [useTextTexture] slot of the bus: its [texttexture] / [texttexture_enh] drawn with the script's string
    struct BusTextBake {
        std::atomic<bool> done{false};
        std::string text;
        std::optional<sco::TextTextureImage> img;
        int tries = 0; // (main thread: uploads that found no room)
    };
    struct BusTextTex {
        std::size_t chunk = 0;
        int ti = 0;
        sco::ScoTextTexture tt;
        std::string field;
        std::string shown;
        bool ever = false;
        std::shared_ptr<BusTextBake> job;
    };
    struct OmsiBusInst {
        std::string bus_file;
        int precise_on = -1; // what oo_set_precise_collision was last told (-1: nothing yet)
        std::shared_ptr<std::atomic<bool>> depot_due; // its depot file (.hof) is being looked for; true: go and put it
        omsi::bus::BusDocument doc;
        omsi::model_cfg::ModelCfgDocument model;
        std::unique_ptr<omsi::script::VehicleRuntime> rt;
        omsi::model_cfg::MeshAnimator anim;
        std::vector<std::size_t> chunks; // per [mesh] of the primary LOD; kNoChunk = not on the GPU
        std::vector<bool> shadow;        // per mesh: a shadow blob, laid on the road (viewer rule)
        float x = 0.f, y = 0.f, z = 0.f; // editor space; z = the ground under the wheels
        float heading_deg = 0.f;         // OMSI heading: forward = (sin h, cos h), clockwise
        float pitch_deg = 0.f, roll_deg = 0.f;
        omsi::vehicle::BusBodyPhysics body; // rigid body: springs, pitch/roll, tyre grip, yaw
        float ground_z = 0.f;               // mean road height under the wheels (shadow blob)
        // openOMSI simulation (null: the C++ fallback above drives the bus)
        OoBus* oo = nullptr;
        std::unordered_map<std::string, int> oo_slots;
        std::function<float(float, float, float)> ground_fn;
        float oo_ground_hint = 0.f;
        float oo_body[16]{};
        double pos_x = 0.0, pos_y = 0.0; // where it stands, finer than oo_body's floats
        // openOMSI's tyres ask the ground hundreds of times a step; the editor's height query scans
        // splines and objects, so heights are cached on a 0.25 m grid and interpolated.
        std::unordered_map<std::int64_t, std::pair<float, std::uint32_t>> ground_cache; // height, surface_gen
        float ground_cell = 0.25f;          // of that grid
        // the springs, per wheel (axle * 2 + right): metres pressed in, at rest, the factor the scripts want and ours
        float susp_c[8]{}, susp_was[8]{}, susp_rest[8]{}, susp_base[8]{}, susp_sent[8]{};
        bool susp_known = false;
        float susp_off = 0.f; // m the shown body stands above the simulated one
        std::uint64_t ground_fp = 0; // the roads and the terrain round the bus as last looked at
        float ground_fp_t = 0.f;
        float oo_time_acc = 0.f;            // real time not simulated yet
        float obst_x = 1e9f, obst_y = 1e9f; // where the obstacles were last gathered
        float obst_h = 0.f, obst_age = 0.f;
        float age = 0.f;             // seconds since spawn
        bool waiting_stream = true;  // held still until the map around it has streamed in
        bool session_checked = false; // the app's Windows audio session put to 100 % once sound plays
        std::vector<int> oo_mesh; // per LOD mesh (our chunks): openOMSI's mesh index, -1 = none
        // coupled sections (articulated rear sections, trailers): their meshes' chunks and openOMSI
        // mesh indices, and their model.cfg's kept for the materials
        std::vector<std::size_t> sec_chunks;
        std::vector<int> sec_oo;
        std::vector<int> sec_viewpoint; // per section chunk: its mesh's [viewpoint]
        std::vector<char> sec_skin;     // per section chunk: a [smoothskin] mesh (the bellows)
        std::vector<omsi::model_cfg::ModelCfgDocument> sec_models;
        // [matl_change] slots of its chunks (main + sections) and what they show
        std::vector<std::size_t> mc_chunk;
        std::vector<std::vector<VehMatlChange>> mc_changes;
        std::vector<std::vector<signed char>> mc_state;
        // [CTC] paint still to show: (chunk, "ctc:<default>" key, scheme file) until its texture is up
        std::vector<std::tuple<std::size_t, std::string, std::filesystem::path>> paint;
        std::vector<BusTextTex> texttex; // its displays (destination, side signs, passenger info)
        float texttex_t = 0.f;
        // Feditor 1.38: the matrices the script draws dot by dot ([useScriptTexture] / [matl_transmap] \S:n), by n;
        // the picture is made on a worker and goes up to each mesh's chunk (mod_ai_traffic does the same for the AI)
        struct ScriptWork {
            std::atomic<bool> done{false};
            std::shared_ptr<const void> pic;
        };
        struct ScriptPicture {
            int n = 0;
            std::vector<std::size_t> chunks;
            std::size_t up = 0; // chunks that have it
            bool ever = false;
            std::shared_ptr<ScriptWork> work;
        };
        std::vector<ScriptPicture> pictures;
        float pictures_t = 0.f;
        // Feditor 1.38: the side sign ([matl_freetex]): the file its script's text variable names, resolved on a worker
        struct FreeWork {
            std::atomic<bool> done{false};
            std::filesystem::path file; // empty: the slot's own texture
        };
        struct FreeSlot {
            std::size_t chunk = 0;
            std::string key;   // the material's texture_key
            std::string var;   // the text variable with the file's name
            std::string shown; // the name last asked for
            std::shared_ptr<FreeWork> work;
        };
        std::vector<FreeSlot> free_tex;
        float free_t = 0.f;
        // volume wheels (mod_bus_wheels)
        struct WheelMesh {
            int wheel = 0, oi = -1; // axle * 2 + right; openOMSI's mesh
            std::size_t chunk = 0;
            bool inside_only = false, flat = false; // flat: its tyre is shown pressed in now
            std::filesystem::path file;
            std::vector<omsi::o3d::Vertex> base; // as put up
            std::vector<float> now;              // position and normal of each, as shown
            float key[22]{};                     // what `now` was made for
        };
        bool vol = false;        // it stands on them
        bool car_works = false;  // a car with an engine, a box and tyres of its own (mod_car_works): no volume wheels
        bool wset_own = false;   // set up by hand (its file in .feditor/ruedas)
        bool wset_dirty = false; // and not saved since
        bool ground_new = false; // the roads or the terrain round it are other ones: its thread's copy of them too
        std::vector<OoWheelSetup> wset, wsent;
        std::vector<omsi::vehicle::WheelShape> wheel_shape; // what the drawn ones are like
        std::vector<WheelMesh> wheel_mesh;
        std::shared_ptr<void> wheel_job, ground_mt; // (the second goes after oo_despawn below has ended the thread that asks it)
        OmsiBusInst() = default;
        OmsiBusInst(const OmsiBusInst&) = delete;
        OmsiBusInst& operator=(const OmsiBusInst&) = delete;
        ~OmsiBusInst() {
            if (oo) oo_despawn(oo);
        }
    };
    std::unique_ptr<OmsiBusInst> omsi_bus; // the one the player drives (or drove last)
    std::vector<std::unique_ptr<OmsiBusInst>> parked_buses; // the others put on the map: standing, engine and lights as left
    std::function<void(std::vector<OoBox>&, double, double)> online_boxes = [](std::vector<OoBox>&, double, double) {}; // the other players' (mod_online_play)
    bool bus_drive_active = false;
    bool bus_cam_need_snap = true;
    // OMSI views: 1 driver ([add_camera_driver], F1 again = next), 2 outside (orbits the bbox centre
    // and turns with the bus, F2 again = reset), 3 passenger ([add_camera_pax], F3 again = next),
    // 4 free orbit around the bbox centre.
    int bus_cam_mode = 1;
    // the weather for the bus's scripts (set where the sky is: wet glass, wipers, spray, wet-lane sounds)
    float bus_weather_type = 0.f, bus_weather_rate = 0.f;
    float bus_air_temp = 15.f, bus_air_dew = 5.f, bus_air_wind[2] = {0.f, 0.f}; // the weather preset's (deg C, m/s)
    int bus_riders_aboard = 0;                                                 // in the player's bus (mod_people)
    int bus_cam_driver_idx = 0;
    int bus_cam_pax_idx = 0;
    // mouse look kept as an offset from the camera's base direction (rides with the bus)
    float bus_cam_look_dth = 0.f, bus_cam_look_dph = 0.f, bus_cam_last_th = 0.f, bus_cam_last_ph = 0.f;
    float bus_cam_zoom = 1.f; // cab view zoom (mouse wheel), times the camera's own field of view
    bool bus_f1_was = false;
    bool bus_f2_was = false;
    bool bus_f3_was = false;
    bool bus_f4_was = false;
    omsi::inputs::VehicleInputBindings bus_inputs{};
    if (!cfg.omsi_root.empty()) bus_inputs.load_from_omsi_root(cfg.omsi_root);
    // the view keys of Inputs/keyboard.cfg (OMSI / openOMSI): F1 driver, F2 passenger, F3 outside, F4 map (free),
    // Left / Right the cab's cameras, Space / C look ahead again - whatever the player mapped them to
    omsi::inputs::ViewInputBindings bus_view_inputs{};
    bus_view_inputs.load_from_omsi_root(cfg.omsi_root);

    // openOMSI DLL: opened on the first spawn (it opens the audio device and the OMSI 2 content).
    int oo_state = 0; // 0 not tried, 1 ready, -1 unavailable
    auto oo_ready = [&]() -> bool {
        if (oo_state != 0) return oo_state > 0;
        oo_state = -1;
        if (const char* e = std::getenv("OMSI_CPP_BUS"); e && *e == '1') {
            log::info("omsi bus: OMSI_CPP_BUS=1, using the C++ vehicle runtime");
            return false;
        }
#ifdef _WIN32
        // delay-loaded DLL: make sure it is next to the exe before the first call (a missing delay-load
        // is an SEH exception, not something C++ can catch)
        const HMODULE oo_dll = LoadLibraryW(L"omsi_vehicle_ffi.dll");
        if (!oo_dll) {
            log::warn("omsi bus: omsi_vehicle_ffi.dll not found - using the C++ vehicle runtime");
            return false;
        }
        omsi::warm_module_async(oo_dll);
#endif
        const auto u8 = cfg.omsi_root.u8string();
        const std::string root(u8.begin(), u8.end());
        const OoLogFn logfn = +[](int32_t level, const char* msg) {
            if (level >= 2) log::error(msg);
            else if (level == 1) log::warn(msg);
            else log::info(msg);
        };
        try {
            if (oo_init(root.c_str(), logfn) == 1) oo_state = 1;
        } catch (...) {
        }
        log::info(std::string("omsi bus: openOMSI vehicle simulation ") + (oo_state > 0 ? "ready" : "NOT available"));
        // (on a worker: asking Windows for the audio sessions of every device froze the picture for 0.2 s)
        if (oo_state > 0)
            omsi::JobSystem::global().submit([] { (void)omsi::sound::restore_app_session_volume(); }, omsi::JobSystem::Priority::Low);
        return oo_state > 0;
    };
    // Bus picker preview: a throw-away openOMSI vehicle (scripts initialised, coupled sections towed) read once -
    // which meshes it shows, where (relative to its body) and the paint on each [CTCTexture] slot - then removed.
    // Runs on the preview worker; the main thread brings openOMSI up while the picker is open.
    static std::atomic<bool> oo_preview_ok{false};
    // a repaint's texture as OMSI finds it: the name in the .cti, else the same name with another extension
    // (a .cti asks for "21/21.dds" while the pack ships 21.png)
    static auto paint_file_alt = [](const std::filesystem::path& p) -> std::filesystem::path {
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) return p;
        for (const wchar_t* ext : {L".dds", L".png", L".bmp", L".tga", L".jpg"}) {
            auto q = p;
            q.replace_extension(ext);
            if (std::filesystem::exists(q, ec)) return q;
        }
        return p;
    };
    // (the preview's picture is copied by the frame that shows it: it needs a texture of its own)
    ui::set_preview3d_slot([&](std::uint64_t& cpu, std::uint64_t& gpu) -> ID3D12Device* {
        D3D12_CPU_DESCRIPTOR_HANDLE c{};
        D3D12_GPU_DESCRIPTOR_HANDLE g{};
        ID3D12Device* dev = renderer.dx12_device();
        if (!dev || !imgui_overlay.alloc_srv(&c, &g)) return nullptr;
        cpu = c.ptr;
        gpu = g.ptr;
        return dev;
    });
    struct Preview3DEnd { // (leaving this function: the viewers stop and let go of this renderer's pictures)
        ~Preview3DEnd() { ui::set_preview3d_slot(nullptr); }
    };
    Preview3DEnd preview3d_end;
    static std::mutex oo_preview_mu;
    ui::set_bus_preview_provider([](const std::filesystem::path& bus, const std::filesystem::path& cti,
                                    const std::string& label, std::vector<ui::BusPreviewMesh>& out,
                                    const std::function<bool(float)>& step) -> bool {
        // The picker has just been opened: openOMSI is on its way (the first bus was shown without it, only its front
        // part and nothing moved into place). Not for ever: it may not be installed.
        static std::atomic<bool> without{false};
        for (int k = 0; !oo_preview_ok.load(); ++k) {
            if (without.load() || !step(0.f)) return false;
            if (k >= 500 || (k >= 100 && !GetModuleHandleW(L"omsi_vehicle_ffi.dll"))) { // 10 s, or 2 s without its DLL
                without = true;
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        std::lock_guard<std::mutex> lk(oo_preview_mu);
        if (!step(0.05f)) return false;
        const auto bu8 = bus.u8string();
        const std::string bp(bu8.begin(), bu8.end());
        OoBus* ob = nullptr;
        try {
            ob = oo_spawn(bp.c_str(), 0.0, 0.0, 0.0, 0.0);
        } catch (...) {
            ob = nullptr;
        }
        if (!ob) return false;
        // (whichever way it is left)
        const std::unique_ptr<OoBus, void (*)(OoBus*)> ob_keep(ob, +[](OoBus* b) { oo_despawn(b); });
        if (!step(0.6f)) return false;
        // a flat ground under it: without one the wheels hung where the suspension let them (up in the arches,
        // the far side's showing through the windows)
        oo_set_ground(
            ob, +[](void*, double, double, double* out_z) -> int32_t {
                *out_z = 0.0;
                return 1;
            },
            nullptr);
        (void)oo_teleport(ob, 0.0, 0.0, 0.0, 0.0); // stands on it
        const auto ctid = cti.empty() ? std::nullopt : omsi::cti::load_cti(cti);
        if (ctid)
            for (const auto& [name, v] : ctid->setvars) (void)oo_set_var(ob, name.c_str(), v);
        for (int k = 0; k < 6; ++k) {
            oo_tick(ob, 0.02f, 0.f, 0.f, 50000.f, 0.f, 1.f, 0.f); // {init} scripts, settled poses
            if (!step(0.65f + 0.05f * static_cast<float>(k))) return false;
        }
        float body16[16]{};
        DirectX::XMMATRIX inv_body = DirectX::XMMatrixIdentity();
        if (oo_body_matrix(ob, body16)) inv_body = DirectX::XMMatrixInverse(nullptr, DirectX::XMMATRIX(body16));
        const auto lower_path = [](std::string t) {
            for (auto& c : t) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return t;
        };
        const auto canon_key = [&](const std::filesystem::path& p) {
            std::error_code ec;
            const auto u8 = std::filesystem::weakly_canonical(p, ec).u8string();
            return lower_path(std::string(u8.begin(), u8.end()));
        };
        // the model.cfg entries of the front part and of every coupled section, matched to openOMSI's meshes by
        // .o3d file in order (as the spawn does)
        struct Part {
            omsi::model_cfg::ModelCfgDocument model;
            std::unordered_map<std::string, std::vector<const omsi::model_cfg::ModelCfgMeshEntry*>> by_file;
        };
        std::vector<std::unique_ptr<Part>> parts;
        auto add_part = [&](const std::filesystem::path& bus_file) -> Part* {
            const auto doc = omsi::bus::load_bus(bus_file);
            if (!doc) return nullptr;
            auto model = omsi::model_cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*doc));
            if (!model) return nullptr;
            auto p = std::make_unique<Part>();
            p->model = std::move(*model);
            if (const auto* lod = omsi::model_cfg::primary_lod(p->model))
                for (const auto& me : lod->meshes)
                    if (!me.mesh_file.empty()) p->by_file[canon_key(p->model.cfg_path.parent_path() / me.mesh_file)].push_back(&me);
            for (auto& [k, v] : p->by_file) std::reverse(v.begin(), v.end());
            parts.push_back(std::move(p));
            return parts.back().get();
        };
        const int n = oo_mesh_count(ob);
        std::vector<Part*> part_of(static_cast<std::size_t>((std::max)(0, n)), nullptr);
        if (Part* front = add_part(bus))
            for (auto& pp : part_of) pp = front;
        const int nsec = oo_section_count(ob);
        for (int s = 0; s < nsec; ++s) {
            char pbuf[1024];
            int first = 0, count = 0;
            if (!oo_section_info(ob, s, pbuf, sizeof(pbuf), &first, &count)) continue;
            Part* sp = add_part(std::filesystem::u8path(pbuf));
            for (int i = first; i < first + count && i < n; ++i) part_of[static_cast<std::size_t>(i)] = sp;
        }
        auto low = [](std::string s) {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        char buf[1024];
        for (int i = 0; i < n; ++i) {
            if (std::getenv("FEDITOR_BUSPREV_LOG")) {
                char dbg[1024]{};
                (void)oo_mesh_file(ob, i, dbg, sizeof(dbg));
                log::info(std::string("[busprev] ") + std::to_string(i) + " vis=" + std::to_string(oo_mesh_visible(ob, i)) +
                          " part=" + (part_of[static_cast<std::size_t>(i)] ? "y" : "n") + " " + dbg);
            }
            if (i % 16 == 0 && !step(0.92f + 0.08f * static_cast<float>(i) / static_cast<float>(n))) return false;
            if (oo_mesh_file(ob, i, buf, sizeof(buf)) == 0) continue;
            ui::BusPreviewMesh m;
            m.o3d = std::filesystem::u8path(buf);
            Part* part = part_of[static_cast<std::size_t>(i)];
            if (part) {
                // (a hidden one takes its entry too: the next mesh of the same file has the next)
                auto it = part->by_file.find(canon_key(m.o3d));
                if (it != part->by_file.end() && !it->second.empty()) {
                    m.cfg = *it->second.back();
                    it->second.pop_back();
                }
            }
            if (!oo_mesh_visible(ob, i)) continue;
            float w16[16]{};
            DirectX::XMMATRIX w = DirectX::XMMatrixIdentity();
            if (oo_mesh_world(ob, i, w16)) w = DirectX::XMMATRIX(w16) * inv_body;
            DirectX::XMFLOAT4X4 wf{};
            DirectX::XMStoreFloat4x4(&wf, w);
            std::memcpy(m.world, &wf, sizeof(m.world));
            // paint: the chosen .cti on this part's [CTCTexture] slots, else openOMSI's (its first repaint)
            if (ctid && part) {
                for (const auto& ci : ctid->items)
                    if (label.empty() || ci.label == label) // (one repaint of the file: its items with that name)
                    for (const auto& ct : part->model.ctc_textures)
                        if (low(ct.var) == low(ci.texture_var) && !ci.texture_file.empty())
                            m.paint.emplace_back(low(omsi::path_utf8(omsi::text_path(ct.file).filename())),
                                                 paint_file_alt(cti.parent_path() / omsi::text_path(ci.texture_file)));
            } else {
                std::string pb(8192, '\0');
                const std::size_t pn = oo_bus_paint(ob, i, pb.data(), pb.size());
                pb.resize((std::min)(pn, pb.size()));
                std::size_t q = 0;
                while (q < pb.size()) {
                    std::size_t eol = pb.find('\n', q);
                    if (eol == std::string::npos) eol = pb.size();
                    const std::string line = pb.substr(q, eol - q);
                    q = eol + 1;
                    const auto tab = line.find('\t');
                    if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size()) continue;
                    std::filesystem::path file = std::filesystem::u8path(line.substr(tab + 1));
                    if (file.is_relative() && part) file = part->model.cfg_path.parent_path().parent_path() / "Texture" / file;
                    m.paint.emplace_back(low(omsi::path_utf8(std::filesystem::u8path(line.substr(0, tab)).filename())), file);
                }
            }
            out.push_back(std::move(m));
        }
        return !out.empty();
    });
    // Script variable of the bus (openOMSI slot cache, or the C++ runtime).
    auto bus_var = [&](OmsiBusInst& b, const std::string& name, float def) -> float {
        if (b.oo) {
            auto it = b.oo_slots.find(name);
            if (it == b.oo_slots.end()) it = b.oo_slots.emplace(name, oo_var_slot(b.oo, name.c_str())).first;
            return it->second >= 0 ? oo_var_at(b.oo, it->second) : def;
        }
        return b.rt ? b.rt->public_float(name, def) : def;
    };
    // The springs' stop. openOMSI lets a wheel go 24 to 32 cm up into its arch whatever the bus; here the way in ends
    // where the user says: close to it the spring gets stiff (Axle_Springfactor, the scripts' own handle on it), and
    // what still goes past it lifts the body that is shown, so that no wheel ever comes through its arch.
    static const char* const kSuspVar[8] = {"Axle_Suspension_0_L", "Axle_Suspension_0_R", "Axle_Suspension_1_L", "Axle_Suspension_1_R",
                                            "Axle_Suspension_2_L", "Axle_Suspension_2_R", "Axle_Suspension_3_L", "Axle_Suspension_3_R"};
    static const char* const kSpringVar[8] = {"Axle_Springfactor_0_L", "Axle_Springfactor_0_R", "Axle_Springfactor_1_L", "Axle_Springfactor_1_R",
                                              "Axle_Springfactor_2_L", "Axle_Springfactor_2_R", "Axle_Springfactor_3_L", "Axle_Springfactor_3_R"};
    auto bus_susp_n = [](const OmsiBusInst& b) { return static_cast<int>((std::min)(b.doc.axles.size(), std::size_t{4})) * 2; };
    auto bus_susp_max = [&](const OmsiBusInst& b, int w) {
        return (std::min)(b.susp_rest[w] + panel.imgui_state().gfx.bus_susp_cm * 0.01f, 0.30f);
    };
    auto bus_susp_before = [&](OmsiBusInst& b) {
        const bool on = panel.imgui_state().gfx.bus_susp_limit && b.susp_known && !b.vol && !b.car_works; // (volume wheels have stops of their own)
        for (int w = 0; w < bus_susp_n(b); ++w) {
            const float now = bus_var(b, kSpringVar[w], -1.f);
            if (now < 0.f) continue; // (this bus has no such variable: only the shown body is held)
            if (b.susp_base[w] <= 0.f || std::fabs(now - b.susp_sent[w]) > 1e-4f) b.susp_base[w] = now; // (the scripts' value)
            float f = b.susp_base[w];
            if (on) {
                const float soon = b.susp_c[w] + (std::max)(0.f, b.susp_c[w] - b.susp_was[w]) * 1.5f;
                const float x = (std::clamp)((soon - (bus_susp_max(b, w) - 0.03f)) / 0.03f, 0.f, 1.5f);
                f *= 1.f + 5.f * x * x;
            }
            if (std::fabs(f - now) > 1e-4f) oo_set_var(b.oo, kSpringVar[w], f);
            b.susp_sent[w] = f;
        }
    };
    auto bus_susp_read = [&](OmsiBusInst& b, float h) {
        for (int w = 0; w < bus_susp_n(b); ++w) {
            b.susp_was[w] = b.susp_c[w];
            b.susp_c[w] = (std::max)(0.f, -bus_var(b, kSuspVar[w], 0.f));
        }
        static float s_still = 0.f;
        s_still = std::fabs(bus_var(b, "Velocity", 0.f)) < 0.5f && !b.waiting_stream ? s_still + h : 0.f;
        if (!b.susp_known && s_still > 1.f) {
            for (int w = 0; w < 8; ++w) b.susp_rest[w] = b.susp_c[w];
            b.susp_known = true;
            std::string t;
            for (int w = 0; w < bus_susp_n(b); ++w) t += " " + std::to_string(static_cast<int>(b.susp_c[w] * 1000.f));
            log::info("omsi bus: springs at rest (mm)" + t);
        }
    };
    auto bus_susp_show = [&](OmsiBusInst& b, float dt) {
        const auto& g = panel.imgui_state().gfx;
        const int n = bus_susp_n(b);
        float off = 0.f;
        if (g.bus_susp_limit && b.susp_known && n > 0 && (!b.vol || g.bus_susp_preview)) {
            float over = 0.f, room = 1.f;
            for (int w = 0; w < n; ++w) {
                OoWheelState st{};
                if (b.vol && oo_wheel_state(b.oo, w, &st)) {
                    room = (std::min)(room, st.up - st.travel);
                    continue;
                }
                over = (std::max)(over, b.susp_c[w] - bus_susp_max(b, w));
                room = (std::min)(room, bus_susp_max(b, w) - b.susp_c[w]);
            }
            off = g.bus_susp_preview ? -(std::max)(0.f, room) : over;
        }
        // (up at once - no wheel in the arch - and gently down again)
        if (off > b.susp_off && !g.bus_susp_preview) b.susp_off = off;
        else b.susp_off += (off - b.susp_off) * (1.f - std::exp(-dt / 0.12f));
        if (std::fabs(b.susp_off) < 2e-4f) b.susp_off = 0.f;
        if (b.susp_off == 0.f) return;
        b.oo_body[14] += b.susp_off;
        b.z += b.susp_off;
        for (int w = 0; w < n; ++w) oo_set_var(b.oo, kSuspVar[w], -(b.susp_c[w] - b.susp_off));
    };
    std::function<void(OmsiBusInst&)> bus_wheels_draw_vol; // (mod_bus_wheels)
    // The simulated wheels over the picture (Ajustes > Bus > Ver ruedas en 3D): the tyre where it is, orange where it
    // would be with the spring at its stop, the ground heights it rolls on.
    auto bus_wheels_draw = [&]() {
        if (!omsi_bus || !omsi_bus->oo || !panel.imgui_state().gfx.bus_wheel_view) return;
        OmsiBusInst& b = *omsi_bus;
        if (b.vol && bus_wheels_draw_vol) {
            bus_wheels_draw_vol(b);
            return;
        }
        int iw = 1, ih = 1;
        glfwGetFramebufferSize(window, &iw, &ih);
        const float fw = static_cast<float>((std::max)(iw, 1)), fh = static_cast<float>((std::max)(ih, 1));
        float wvp[16]{};
        camera.build_world_view_proj(fw / fh, wvp);
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float kx = vp->Size.x / fw, ky = vp->Size.y / fh;
        XMFLOAT4X4 m{};
        std::memcpy(&m, b.oo_body, sizeof(m));
        const XMMATRIX body = XMLoadFloat4x4(&m);
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const auto proj = [&](float x, float y, float z, ImVec2& out) {
            float sx = 0.f, sy = 0.f;
            if (!world_xy_to_screen(x, y, z, fw, fh, wvp, sx, sy)) return false;
            out = ImVec2(vp->Pos.x + sx * kx, vp->Pos.y + sy * ky);
            return true;
        };
        const auto line = [&](const XMFLOAT3& p, const XMFLOAT3& q, ImU32 c, float th) {
            ImVec2 a, e;
            if (proj(p.x, p.y, p.z, a) && proj(q.x, q.y, q.z, e)) dl->AddLine(a, e, c, th);
        };
        for (int w = 0; w < bus_susp_n(b); ++w) {
            const auto& ax = b.doc.axles[static_cast<std::size_t>(w / 2)];
            const float side = (w & 1) ? 1.f : -1.f, r = (std::max)(0.15f, ax.raddurchmesser_m * 0.5f);
            const float full = b.susp_known ? bus_susp_max(b, w) : 0.24f, c = b.susp_c[w] - b.susp_off;
            char sv[32];
            std::snprintf(sv, sizeof(sv), "Axle_Steering_%d_%s", w / 2, (w & 1) ? "R" : "L");
            const float a = bus_var(b, sv, 0.f) * 3.14159265f / 180.f, ca = std::cos(a), sa = std::sin(a);
            const float cx = side * (ax.maxwidth + ax.minwidth) * 0.25f;
            const auto at = [&](float along, float up, float across, float lift) {
                XMFLOAT3 o{};
                XMStoreFloat3(&o, XMVector3TransformCoord(XMVectorSet(cx + across * ca + along * sa, ax.long_m - across * sa + along * ca, r + lift + up, 1.f), body));
                return o;
            };
            const auto tyre = [&](float lift, ImU32 col, bool whole) {
                constexpr int kN = 24;
                const float half = 0.14f;
                for (int k = 0; k < kN; ++k) {
                    const float t0 = 6.2831853f * k / kN, t1 = 6.2831853f * (k + 1) / kN;
                    for (const float s : {-half, half})
                        line(at(std::sin(t0) * r, std::cos(t0) * r, s, lift), at(std::sin(t1) * r, std::cos(t1) * r, s, lift), col, whole ? 2.f : 1.5f);
                    if (whole && k % 2 == 0) line(at(std::sin(t0) * r, std::cos(t0) * r, -half, lift), at(std::sin(t0) * r, std::cos(t0) * r, half, lift), col, 1.f);
                }
            };
            const float u = (std::clamp)(c / (std::max)(full, 0.01f), 0.f, 1.f);
            const ImU32 col = IM_COL32(static_cast<int>(80 + 175 * u), static_cast<int>(230 - 150 * u), 90, 230);
            tyre(c, col, true);
            if (b.susp_known) tyre(full, IM_COL32(255, 165, 40, 150), false);
            // the ground as the tyre reads it, along its length
            XMFLOAT3 was{};
            for (int k = -4; k <= 4; ++k) {
                XMFLOAT3 p = at(static_cast<float>(k) * r * 0.3f, -r, 0.f, c);
                p.z = b.ground_fn(p.x, p.y, b.z + 3.f);
                if (k > -4) line(was, p, IM_COL32(255, 235, 80, 230), 2.f);
                was = p;
            }
            ImVec2 tp;
            const XMFLOAT3 top = at(0.f, r + 0.12f, 0.f, c);
            if (proj(top.x, top.y, top.z, tp)) {
                char t[48];
                std::snprintf(t, sizeof(t), "%.1f / %.1f cm", c * 100.f, full * 100.f);
                const ImVec2 ts = ImGui::CalcTextSize(t);
                dl->AddRectFilled(ImVec2(tp.x - ts.x * 0.5f - 4.f, tp.y - ts.y - 3.f), ImVec2(tp.x + ts.x * 0.5f + 4.f, tp.y + 1.f), IM_COL32(0, 0, 0, 160), 4.f);
                dl->AddText(ImVec2(tp.x - ts.x * 0.5f, tp.y - ts.y - 1.f), col, t);
            }
        }
    };
    // A keyboard.cfg action (trigger name without _off) pressed or released.
    auto bus_key = [&](OmsiBusInst& b, const std::string& action, bool pressed) {
        if (b.oo) {
            oo_key(b.oo, action.c_str(), pressed ? 1 : 0);
        } else if (b.rt) {
            b.rt->apply_trigger(pressed ? action : action + "_off");
        }
    };

    // What the bus stands on, as OMSI / openOMSI give it: the terrain, the roads' height profiles
    // and the faces of [surface] objects (crossings, squares, depots) - not the boxes or collision
    // meshes of other objects (world_height's flat plates at a box's top: false steps and plateaus
    // the tyres met as walls or floated on).
    struct SurfaceShape {
        std::vector<std::array<float, 9>> tris; // object frame
        std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid; // 4 m cells
        float reach = 0.f; // farthest face corner from the object origin (m, XY)
        std::filesystem::path file;         // its .o3d, and what each face is painted with
        std::vector<std::string> tex;
        std::vector<std::uint16_t> tex_of;
    };
    // FEDITOR_AI_SYNC=1: the AI traffic's and the parked cars' one-off work on the main thread as before (to compare)
    static const bool ai_old_way = std::getenv("FEDITOR_AI_SYNC") != nullptr;
    std::unordered_map<std::wstring, std::shared_ptr<const SurfaceShape>> surface_shapes;
    // (nothing of the editor's in here: it runs on a worker)
    const auto surface_shape_build = [](const std::filesystem::path& sco_path,
                                        const std::filesystem::path& mesh_file,
                                        const std::filesystem::path& height_mesh) -> std::shared_ptr<const SurfaceShape> {
        auto shape = std::make_shared<SurfaceShape>();
        if (mesh_file.empty()) return shape;
        // Omsi.exe's ground query (0x7a0814, as openOMSI cut_terrain.rs reads it) casts down only into the
        // FIRST [mesh] of a [surface] object (0x5f9218 with mesh 0); its other meshes (kerbs, buildings,
        // lamps standing on the yard) and its [collision_mesh] are no ground
        {
            const auto path = sco::resolve_sco_o3d(sco_path.parent_path(), omsi::path_text(mesh_file));
            const auto mapped = o3d::load_mapped_shared(path);
            if (!mapped || !mapped->valid()) return shape;
            const auto& mesh = mapped->mesh();
            std::vector<o3d::Vertex> verts;
            o3d::prepare_o3d_mesh_vertices_for_gpu(mesh, verts);
            // (a crossing bent by its [crossing_heightdeformation] is stood on as it is drawn, not as the flat file)
            if (!height_mesh.empty())
                if (const auto base = sco::load_crossing_height_base(sco::resolve_sco_o3d(sco_path.parent_path(), omsi::path_text(height_mesh))))
                    if (auto bent = sco::deform_o3d_for_crossing(mesh, *base)) verts = std::move(*bent);
            shape->file = path;
            for (auto& m : mesh.parse_materials()) shape->tex.push_back(std::move(m.texture));
            const auto add = [&](std::uint32_t a, std::uint32_t b2, std::uint32_t c, std::uint16_t material) {
                if (a >= verts.size() || b2 >= verts.size() || c >= verts.size()) return;
                std::array<float, 9> t{};
                for (int k = 0; k < 3; ++k) {
                    t[k] = verts[a].position[k];
                    t[3 + k] = verts[b2].position[k];
                    t[6 + k] = verts[c].position[k];
                }
                // only faces a wheel can stand on (normal up within ~60 deg)
                const float ux = t[3] - t[0], uy = t[4] - t[1], uz = t[5] - t[2];
                const float vx = t[6] - t[0], vy = t[7] - t[1], vz = t[8] - t[2];
                const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
                const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (nl < 1e-8f || std::fabs(nz) / nl < 0.3f) return; // (as openOMSI: a steep kerb left out was a slit to the ground below)
                const auto idx = static_cast<std::uint32_t>(shape->tris.size());
                shape->tris.push_back(t);
                shape->tex_of.push_back(material);
                for (int k = 0; k < 3; ++k)
                    shape->reach = (std::max)(shape->reach, std::hypot(t[3 * k], t[3 * k + 1]));
                const float x0 = (std::min)({t[0], t[3], t[6]}), x1 = (std::max)({t[0], t[3], t[6]});
                const float y0 = (std::min)({t[1], t[4], t[7]}), y1 = (std::max)({t[1], t[4], t[7]});
                for (int gy = static_cast<int>(std::floor((y0 - 0.005f) / 4.f)); gy <= static_cast<int>(std::floor((y1 + 0.005f) / 4.f)); ++gy)
                    for (int gx = static_cast<int>(std::floor((x0 - 0.005f) / 4.f)); gx <= static_cast<int>(std::floor((x1 + 0.005f) / 4.f)); ++gx)
                        shape->grid[(static_cast<std::int64_t>(gx) << 32) ^ static_cast<std::uint32_t>(gy)].push_back(idx);
            };
            if (mesh.long_triangle_indices)
                for (const auto& t : mesh.triangle_u32_span()) add(t.i0, t.i1, t.i2, t.material);
            else
                for (const auto& t : mesh.triangle_u16_span()) add(t.i0, t.i1, t.i2, t.material);
        }
        return shape;
    };
    // The shape of a [surface] .sco; null: a worker is at it (a big crossing's faces sorted into cells here held the
    // picture up for 5-20 ms, each new type once).
    struct SurfaceShapeJob {
        std::atomic<bool> done{false};
        std::shared_ptr<const SurfaceShape> shape;
    };
    std::unordered_map<std::wstring, std::shared_ptr<SurfaceShapeJob>> surface_shape_jobs;
    auto surface_shape = [&](const map::MapObjectInst& o, const sco::SceneryObject& sco) -> std::shared_ptr<const SurfaceShape> {
        const std::wstring key = o.sco_path.wstring();
        if (const auto it = surface_shapes.find(key); it != surface_shapes.end()) return it->second;
        const std::filesystem::path mesh_file =
            !sco.meshes.empty() && sco.meshes.front().is_o3d ? sco.meshes.front().mesh_file : std::filesystem::path{};
        const std::filesystem::path height_mesh =
            sco::should_deform_crossing_mesh(sco, mesh_file) ? omsi::text_path(sco.crossing_height_deformation_mesh) : std::filesystem::path{};
        if (ai_old_way) return surface_shapes.emplace(key, surface_shape_build(o.sco_path, mesh_file, height_mesh)).first->second;
        auto& job = surface_shape_jobs[key];
        if (!job) {
            job = std::make_shared<SurfaceShapeJob>();
            omsi::JobSystem::global().submit([j = job, sco_path = o.sco_path, mesh_file, height_mesh, build = surface_shape_build] {
                try {
                    j->shape = build(sco_path, mesh_file, height_mesh);
                } catch (...) {
                }
                j->done.store(true, std::memory_order_release);
            });
        }
        return nullptr;
    };
    // The faces of one put down askew (a crossing on a slope), turned by its pitch and bank: read level, a plate tilted
    // 3 degrees was 1 to 3 m off at its arms, and the cars and the bus drove over the road or in it. In the object's own
    // heading still; one copy for all that lie alike.
    std::unordered_map<std::string, std::shared_ptr<const SurfaceShape>> surface_tilted;
    auto surface_tilt = [&](const std::shared_ptr<const SurfaceShape>& flat, float yaw_deg, float pitch_deg, float bank_deg) {
        if (!flat || flat->tris.empty() || (std::fabs(pitch_deg) < 0.01f && std::fabs(bank_deg) < 0.01f)) return flat;
        char tag[96];
        std::snprintf(tag, sizeof(tag), "%p %.3f %.3f", static_cast<const void*>(flat.get()), pitch_deg, bank_deg);
        auto& slot = surface_tilted[tag];
        if (slot) return slot;
        auto out = std::make_shared<SurfaceShape>();
        out->file = flat->file;
        out->tex = flat->tex;
        out->tex_of = flat->tex_of;
        out->tris = flat->tris;
        const XMMATRIX m = omsi_object_rotation_matrix(yaw_deg, pitch_deg, bank_deg);
        const float yaw = yaw_deg * 3.14159265f / 180.f, c = std::cos(yaw), s = std::sin(yaw);
        for (std::uint32_t i = 0; i < out->tris.size(); ++i) {
            auto& t = out->tris[i];
            for (int k = 0; k < 3; ++k) {
                XMFLOAT3 w{};
                XMStoreFloat3(&w, XMVector3TransformNormal(XMVectorSet(t[3 * k], t[3 * k + 1], t[3 * k + 2], 0.f), m));
                t[3 * k] = w.x * c - w.y * s;
                t[3 * k + 1] = w.x * s + w.y * c;
                t[3 * k + 2] = w.z;
                out->reach = (std::max)(out->reach, std::hypot(w.x, w.y));
            }
            const float x0 = (std::min)({t[0], t[3], t[6]}), x1 = (std::max)({t[0], t[3], t[6]});
            const float y0 = (std::min)({t[1], t[4], t[7]}), y1 = (std::max)({t[1], t[4], t[7]});
            for (int gy = static_cast<int>(std::floor((y0 - 0.005f) / 4.f)); gy <= static_cast<int>(std::floor((y1 + 0.005f) / 4.f)); ++gy)
                for (int gx = static_cast<int>(std::floor((x0 - 0.005f) / 4.f)); gx <= static_cast<int>(std::floor((x1 + 0.005f) / 4.f)); ++gx)
                    out->grid[(static_cast<std::int64_t>(gx) << 32) ^ static_cast<std::uint32_t>(gy)].push_back(i);
        }
        slot = std::move(out);
        return slot;
    };
    struct SurfaceInst {
        std::shared_ptr<const SurfaceShape> shape;
        float x = 0.f, y = 0.f, z = 0.f, c = 1.f, s = 0.f;
        float yaw = 0.f, pitch = 0.f, bank = 0.f; // (deg)
        bool hole = false; // it cuts the terrain away ([terrainhole])
    };
    // Every [surface] object of the loaded tiles, in 32 m cells (the bus AND the AI cars stand on them).
    // Gathered only within 120 m of the player's bus before, the AI cars anywhere else - and all of them
    // with no bus out - drove through the crossings' and squares' plates on the terrain under them.
    std::vector<SurfaceInst> bus_surfaces;
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> surface_cells;
    std::uint32_t surface_gen = 1; // bumped when the set changes: the ground caches start again
    std::size_t surface_sig = 0, surface_nobj = ~std::size_t{0};
    const void* surface_obj_data = nullptr;
    double surface_scan_t = -1.0;
    constexpr float kSurfCell = 32.f;
    auto surf_cell_key = [](int cx, int cy) {
        return (static_cast<std::int64_t>(cx) << 32) ^ static_cast<std::uint32_t>(cy);
    };
    // Changed areas (a surface came or went), so the ground caches redo only the cells under them: cleared
    // whole on every change while tiles streamed in, the AI cars' 0.5 m height cache was empty every
    // half second and each wheel went through the slow all-splines query (ai_traffic 5-12 ms a frame).
    struct SurfDirty {
        std::uint32_t gen = 0;
        float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
    };
    std::vector<SurfDirty> surface_dirty;
    std::uint32_t surface_full_gen = 0; // cache entries made before this generation are all stale
    // a cached height made under generation `gen` at (x, y) still holds
    auto surface_cache_valid = [&](std::uint32_t gen, float x, float y) -> bool {
        if (gen >= surface_gen) return true;
        if (gen < surface_full_gen) return false;
        for (const auto& r : surface_dirty)
            if (r.gen > gen && x >= r.x0 && x <= r.x1 && y >= r.y0 && y <= r.y1) return false;
        return true;
    };
    // The scan walks edit_objects a slice a frame (all ~80k objects with a load_sco lookup each at once
    // was a 10 ms frame every half second while streaming) and swaps the set in when it went through.
    std::vector<SurfaceInst> surface_scan;
    std::vector<std::uint64_t> surface_scan_keys;
    std::vector<std::pair<std::size_t, std::wstring>> surface_scan_need; // in surface_scan: its shape is still being made (.sco)
    std::unordered_map<std::uint64_t, std::array<float, 4>> surface_keys_now; // key -> rect of the current set
    std::size_t surface_scan_i = 0, surface_scan_n = 0;
    const void* surface_scan_data = nullptr;
    bool surface_scanning = false;
    std::vector<std::uint64_t> surface_keys_list; // of bus_surfaces, one for one
    std::int32_t surface_last_id = 0, surface_scan_last_id = 0; // id of the last object looked at
    double surface_full_t = -100.0;
    // Roads and terrain that came in: what was read there before them (the earth under a road not loaded yet, the edge of
    // the next tile) is read again. Cars and people kept those heights for good: sunk in the street, or under it.
    std::unordered_set<std::uint64_t> ground_seen;
    std::size_t ground_nspl = 0, ground_nter = 0;
    const void* ground_spl_data = nullptr;
    std::int32_t ground_spl_last = 0;
    std::uint64_t ground_ter_sig = 0;
    // While tiles are read in, the lists of roads and objects are out with a worker (stream_lists_job) and empty here. Taken
    // for a map without roads, the wheels had only the earth under them until they were back: a fifth of a second, five with
    // the machine busy, and the bus sank in the street and was thrown up again. What is known stays as it is meanwhile.
    std::vector<std::array<float, 4>> ground_blind; // squares asked about meanwhile whose roads were not known: read again after
    auto refresh_ground_arrivals = [&]() {
        if (stream_lists_job) return;
        if (!ground_blind.empty()) {
            ++surface_gen;
            for (const auto& r : ground_blind) surface_dirty.push_back(SurfDirty{surface_gen, r[0], r[1], r[2], r[3]});
            ground_blind.clear();
        }
        std::uint64_t sig = 1469598103934665603ull;
        for (const auto& tf : terrain_fields)
            for (const std::int64_t v : {static_cast<std::int64_t>(std::lround(tf.rel_x)), static_cast<std::int64_t>(std::lround(tf.rel_y)),
                                         static_cast<std::int64_t>(tf.heights.size())})
                sig = (sig ^ static_cast<std::uint64_t>(v)) * 1099511628211ull;
        const std::int32_t last = edit_splines.empty() ? 0 : edit_splines.back().id;
        if (sig == ground_ter_sig && ground_nter == terrain_fields.size() && ground_nspl == edit_splines.size() &&
            ground_spl_data == edit_splines.data() && ground_spl_last == last)
            return;
        ground_ter_sig = sig;
        ground_nter = terrain_fields.size();
        ground_nspl = edit_splines.size();
        ground_spl_data = edit_splines.data();
        ground_spl_last = last;
        std::unordered_set<std::uint64_t> now;
        now.reserve(edit_splines.size() + terrain_fields.size());
        std::unordered_map<std::int64_t, std::array<float, 4>> came; // per 100 m, all that is new there
        const auto note = [&](std::uint64_t key, float x0, float y0, float x1, float y1) {
            now.insert(key);
            if (ground_seen.count(key)) return;
            const auto at = surf_cell_key(static_cast<int>(std::floor((x0 + x1) * 0.005f)), static_cast<int>(std::floor((y0 + y1) * 0.005f)));
            auto [it, fresh] = came.try_emplace(at, std::array<float, 4>{x0, y0, x1, y1});
            if (!fresh) {
                auto& r = it->second;
                r = {(std::min)(r[0], x0), (std::min)(r[1], y0), (std::max)(r[2], x1), (std::max)(r[3], y1)};
            }
        };
        for (const auto& sp : edit_splines) {
            if (sp.sli_path.empty()) continue;
            const std::uint64_t key = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(sp.id)) << 32) ^
                                      static_cast<std::uint32_t>(std::lround(sp.position.x * 10.f) * 73856093L ^ std::lround(sp.position.y * 10.f) * 19349663L);
            const float r = sp.length + 20.f;
            note(key, sp.position.x - r, sp.position.y - r, sp.position.x + r, sp.position.y + r);
        }
        for (const auto& tf : terrain_fields) {
            if (tf.heights.empty()) continue;
            const std::uint64_t key = 0xFFFFFFFF00000000ull ^ static_cast<std::uint32_t>(std::lround(tf.rel_x) * 73856093L ^ std::lround(tf.rel_y) * 19349663L);
            note(key, tf.rel_x, tf.rel_y, tf.rel_x + tf.size_m, tf.rel_y + tf.size_m);
        }
        ground_seen = std::move(now);
        if (came.empty()) return;
        ++surface_gen;
        if (surface_dirty.size() + came.size() > 512) {
            surface_dirty.clear();
            surface_full_gen = surface_gen;
        } else {
            for (const auto& [k, r] : came) surface_dirty.push_back(SurfDirty{surface_gen, r[0], r[1], r[2], r[3]});
        }
    };
    auto refresh_surface_index = [&]() {
        if (stream_lists_job) return; // (see ground_blind)
        refresh_ground_arrivals();
        if (!surface_scanning) {
            if (edit_objects.size() == surface_nobj && edit_objects.data() == surface_obj_data) return;
            const double now = glfwGetTime();
            if (now - surface_scan_t < 0.5) return; // (tiles streaming in: at most twice a second)
            surface_scan_t = now;
            surface_scanning = true;
            surface_scan_need.clear();
            surface_scan_n = edit_objects.size();
            surface_scan_data = edit_objects.data();
            if (surface_nobj != ~std::size_t{0} && surface_nobj > 0 && surface_scan_n > surface_nobj &&
                edit_objects[surface_nobj - 1].id == surface_last_id && now - surface_full_t < 5.0) {
                // (only more at the end: those alone; everything again every few seconds)
                surface_scan_i = surface_nobj;
                surface_scan_last_id = surface_last_id;
                surface_scan = bus_surfaces;
                surface_scan_keys = surface_keys_list;
            } else {
                surface_full_t = now;
                surface_scan_i = 0;
                surface_scan.clear();
                surface_scan_keys.clear();
            }
        }
        if (edit_objects.size() != surface_scan_n || edit_objects.data() != surface_scan_data) {
            // (more at the end, as while the attached objects go down: on with it. From the start each time it never got
            //  through, looking up 4000 objects a picture all the while)
            if (edit_objects.size() < surface_scan_i ||
                (surface_scan_i > 0 && edit_objects[surface_scan_i - 1].id != surface_scan_last_id)) {
                surface_scan_i = 0;
                surface_scan.clear();
                surface_scan_keys.clear();
                surface_scan_need.clear();
            }
            surface_scan_n = edit_objects.size();
            surface_scan_data = edit_objects.data();
        }
        // (a slow picture takes more at once: at 5 a second a new crossing was not under the wheels for many seconds)
        static double s_scan_was = 0.0;
        const double scan_now = glfwGetTime();
        const double scan_ms = std::clamp((scan_now - s_scan_was) * 1000.0 * 0.05, 0.8, 6.0);
        s_scan_was = scan_now;
        const std::size_t end = (std::min)(surface_scan_n, surface_scan_i + static_cast<std::size_t>(4000.0 * scan_ms / 0.8));
        const auto scan_t0 = std::chrono::steady_clock::now();
        for (std::size_t n_looked = 0; surface_scan_i < end; ++surface_scan_i) {
            // (a share of the picture's time, however long each takes to look up)
            if ((++n_looked & 63u) == 0 && !ai_old_way &&
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - scan_t0).count() > scan_ms) break;
            const auto& o = edit_objects[surface_scan_i];
            const auto* sco = sco::load_sco(o.sco_path);
            if (!sco || !sco->surface || sco->only_editor_mesh || sco->meshes.empty()) continue;
            const float tz = sco::skip_terrain_add(*sco) ? 0.f : sample_terrain_editor_xy(o.position.x, o.position.y);
            const float yaw = o.rotation_deg.x * 3.14159265f / 180.f;
            auto shape = surface_shape(o, *sco);
            if (!shape) surface_scan_need.emplace_back(surface_scan.size(), o.sco_path.wstring()); // (filled in below)
            else if (shape->tris.empty()) continue;
            if (shape) shape = surface_tilt(shape, o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z);
            surface_scan.push_back(SurfaceInst{std::move(shape), o.position.x, o.position.y, o.position.z + tz,
                                               std::cos(yaw), std::sin(yaw), o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z,
                                               !sco->terrain_hole_mesh.empty()});
            const auto pos_hash = static_cast<std::uint32_t>(std::lround(o.position.x * 10.f) * 73856093L ^
                                                             std::lround(o.position.y * 10.f) * 19349663L);
            surface_scan_keys.push_back((static_cast<std::uint64_t>(static_cast<std::uint32_t>(o.id)) << 32) ^ pos_hash);
        }
        if (surface_scan_i > 0) surface_scan_last_id = edit_objects[surface_scan_i - 1].id;
        if (surface_scan_i < surface_scan_n) return; // (more next frame)
        if (!surface_scan_need.empty()) { // the shapes the workers made meanwhile
            for (const auto& [at, key] : surface_scan_need) {
                if (surface_shapes.count(key)) continue;
                const auto jt = surface_shape_jobs.find(key);
                if (jt == surface_shape_jobs.end()) { // (cannot be: no faces then)
                    surface_shapes.emplace(key, std::make_shared<SurfaceShape>());
                    continue;
                }
                if (!jt->second->done.load(std::memory_order_acquire)) return; // (looked at again next frame)
                auto made = jt->second->shape;
                if (!made) made = std::make_shared<SurfaceShape>();
                surface_shapes.emplace(key, std::move(made));
                surface_shape_jobs.erase(jt);
            }
            for (const auto& [at, key] : surface_scan_need) {
                auto& si = surface_scan[at];
                si.shape = surface_tilt(surface_shapes[key], si.yaw, si.pitch, si.bank);
            }
            surface_scan_need.clear();
            std::size_t kept = 0;
            for (std::size_t i = 0; i < surface_scan.size(); ++i) {
                if (!surface_scan[i].shape || surface_scan[i].shape->tris.empty()) continue;
                if (kept != i) {
                    surface_scan[kept] = std::move(surface_scan[i]);
                    surface_scan_keys[kept] = surface_scan_keys[i];
                }
                ++kept;
            }
            surface_scan.resize(kept);
            surface_scan_keys.resize(kept);
        }
        surface_scanning = false;
        surface_nobj = surface_scan_n;
        surface_last_id = surface_scan_last_id;
        surface_obj_data = surface_scan_data;
        // what came and what went
        std::unordered_map<std::uint64_t, std::array<float, 4>> keys_new;
        keys_new.reserve(surface_scan.size());
        std::vector<std::array<float, 4>> changed;
        for (std::size_t i = 0; i < surface_scan.size(); ++i) {
            const auto& si = surface_scan[i];
            const float r = si.shape->reach + 0.5f;
            const std::array<float, 4> rect{si.x - r, si.y - r, si.x + r, si.y + r};
            keys_new.emplace(surface_scan_keys[i], rect);
            if (!surface_keys_now.count(surface_scan_keys[i])) changed.push_back(rect);
        }
        for (const auto& [k, rect] : surface_keys_now)
            if (!keys_new.count(k)) changed.push_back(rect);
        if (changed.empty()) return;
        surface_keys_now = std::move(keys_new);
        bus_surfaces = std::move(surface_scan);
        surface_keys_list = std::move(surface_scan_keys);
        surface_scan_keys = {};
        surface_scan = {};
        surface_cells.clear();
        for (std::uint32_t i = 0; i < bus_surfaces.size(); ++i) {
            const auto& si = bus_surfaces[i];
            const float r = si.shape->reach + 0.5f;
            const int x0 = static_cast<int>(std::floor((si.x - r) / kSurfCell)), x1 = static_cast<int>(std::floor((si.x + r) / kSurfCell));
            const int y0 = static_cast<int>(std::floor((si.y - r) / kSurfCell)), y1 = static_cast<int>(std::floor((si.y + r) / kSurfCell));
            for (int cy = y0; cy <= y1; ++cy)
                for (int cx = x0; cx <= x1; ++cx) surface_cells[surf_cell_key(cx, cy)].push_back(i);
        }
        ++surface_gen;
        if (surface_dirty.size() + changed.size() > 512) {
            surface_dirty.clear();
            surface_full_gen = surface_gen; // (too many to look through: everything again)
        } else {
            for (const auto& c : changed) surface_dirty.push_back(SurfDirty{surface_gen, c[0], c[1], c[2], c[3]});
        }
        log::info("ground: " + std::to_string(bus_surfaces.size()) + " [surface] objects under the wheels (" +
                  std::to_string(changed.size()) + " changed)");
    };
    const std::vector<map::MapObjectInst> no_objects;
    // every face of one [surface] object under or over (x, y): emit(its height) (nothing of the editor's in here: the
    // bus's physics thread asks too, see mod_bus_wheels)
    static const auto surface_inst_tris = [](const SurfaceInst& si, float x, float y, auto&& emit) {
        const float dx = x - si.x, dy = y - si.y;
        const float lx = dx * si.c - dy * si.s, ly = dx * si.s + dy * si.c;
        const auto it = si.shape->grid.find((static_cast<std::int64_t>(static_cast<int>(std::floor(lx / 4.f))) << 32) ^
                                            static_cast<std::uint32_t>(static_cast<int>(std::floor(ly / 4.f))));
        if (it == si.shape->grid.end()) return;
        for (const auto ti : it->second) {
            const auto& t = si.shape->tris[ti];
            const float d = (t[4] - t[7]) * (t[0] - t[6]) + (t[6] - t[3]) * (t[1] - t[7]);
            if (std::fabs(d) < 1e-9f) continue;
            const float w0 = ((t[4] - t[7]) * (lx - t[6]) + (t[6] - t[3]) * (ly - t[7])) / d;
            const float w1 = ((t[7] - t[1]) * (lx - t[6]) + (t[0] - t[6]) * (ly - t[7])) / d;
            const float w2 = 1.f - w0 - w1;
            if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) {
                // (5 mm past its edges, as openOMSI's drive_grid: two plates laid side by side leave no crack)
                constexpr float kSeam = 0.005f;
                const float a = kSeam / std::fabs(d);
                if (w0 < -1e-4f - a * std::hypot(t[3] - t[6], t[4] - t[7]) || w1 < -1e-4f - a * std::hypot(t[0] - t[6], t[1] - t[7]) ||
                    w2 < -1e-4f - a * std::hypot(t[0] - t[3], t[1] - t[4]))
                    continue;
                if (lx < (std::min)({t[0], t[3], t[6]}) - kSeam || lx > (std::max)({t[0], t[3], t[6]}) + kSeam ||
                    ly < (std::min)({t[1], t[4], t[7]}) - kSeam || ly > (std::max)({t[1], t[4], t[7]}) + kSeam)
                    continue;
            }
            emit(si.z + w0 * t[2] + w1 * t[5] + w2 * t[8], ti);
        }
    };
    static const auto surface_inst_faces = [](const SurfaceInst& si, float x, float y, auto&& emit) {
        surface_inst_tris(si, x, y, [&](float z, std::uint32_t) { emit(z); });
    };
    // highest surface face under (x, y) at or below z_hint (slack: and this much over it), or -1e9
    auto surface_height = [&](float x, float y, float z_hint, float slack = 0.6f) {
        float best = -1.e9f;
        const auto cit = surface_cells.find(surf_cell_key(static_cast<int>(std::floor(x / kSurfCell)),
                                                          static_cast<int>(std::floor(y / kSurfCell))));
        if (cit == surface_cells.end()) return best;
        for (const auto sidx : cit->second)
            surface_inst_faces(bus_surfaces[sidx], x, y, [&](float z) {
                if (z <= z_hint + slack && z > best) best = z;
            });
        return best;
    };
    // Near-bus candidates (rebuilt every 40 m driven or when the lists change): the splines that can
    // be under a wheel with their .sli resolved, and the objects with their .sco. Every ground-cache
    // miss scanned all edit_splines (load_sli_shared + projection for each within 80 m) and both
    // gathers scanned all edit_objects with load_sco every metre: 100-700 ms bus ticks at 1 GHz.
    struct BusSplCand {
        std::size_t idx = 0;
        std::int32_t id = 0;
        std::shared_ptr<const spline::SplineDefinition> def;
        map::SplineInst kept; // as it was then, for while the list is out (see ground_blind)
    };
    const auto spline_kept = [](const map::SplineInst& sp) {
        auto k = sp;
        k.path_rules = {};
        k.sli_path.clear();
        return k;
    };
    struct BusObjCand {
        std::size_t idx = 0;
        std::int32_t id = 0;
        const sco::SceneryObject* sco = nullptr;
    };
    std::vector<BusSplCand> bus_spl_cands;
    std::vector<BusObjCand> bus_obj_cands;
    struct GroundCellCands {
        std::vector<BusSplCand> cands;
        std::size_t nspl = 0; // edit_splines looked at so far (streaming appends)
        std::int32_t last_id = 0; // id of the last of them (the list changed under it otherwise)
    };
    std::unordered_map<std::int64_t, GroundCellCands> ground_cell_cands; // 100 m cell -> its splines
    float bus_cand_cx = 1e30f, bus_cand_cy = 1e30f;
    std::size_t bus_cand_nspl = 0, bus_cand_nobj = 0;
    std::uint32_t bus_cand_gen = 0; // counted up when the roads among them change
    const void* bus_cand_spl_data = nullptr;
    const void* bus_cand_obj_data = nullptr;
    std::int32_t bus_cand_spl_last = 0, bus_cand_obj_last = 0; // id of the last entry looked at
    auto refresh_bus_cands = [&](float cx, float cy) {
        if (stream_lists_job) return; // (see ground_blind)
        if (std::fabs(cx - bus_cand_cx) < 40.f && std::fabs(cy - bus_cand_cy) < 40.f &&
            bus_cand_nspl == edit_splines.size() && bus_cand_spl_data == edit_splines.data() &&
            bus_cand_nobj == edit_objects.size() && bus_cand_obj_data == edit_objects.data() &&
            (edit_splines.empty() || edit_splines.back().id == bus_cand_spl_last) && (edit_objects.empty() || edit_objects.back().id == bus_cand_obj_last))
            return; // (one tile gone and another come can leave as many of them as before)
        // Streaming only appends: the new entries are looked at, not all ~47k objects and 14k splines again
        // (rebuilt whole each time a tile added objects - most frames while driving). Entries that moved are
        // caught by the id checks of the users and by the full rebuild every 40 m.
        const bool same_place = std::fabs(cx - bus_cand_cx) < 40.f && std::fabs(cy - bus_cand_cy) < 40.f;
        std::size_t spl_from = 0, obj_from = 0;
        // (only when the entries already looked at are still where they were: the last one keeps its id)
        const bool spl_kept = bus_cand_nspl == 0 ||
                              (edit_splines.size() >= bus_cand_nspl && edit_splines[bus_cand_nspl - 1].id == bus_cand_spl_last);
        const bool obj_kept = bus_cand_nobj == 0 ||
                              (edit_objects.size() >= bus_cand_nobj && edit_objects[bus_cand_nobj - 1].id == bus_cand_obj_last);
        if (same_place && spl_kept && obj_kept) {
            spl_from = bus_cand_nspl;
            obj_from = bus_cand_nobj;
        } else {
            bus_cand_cx = cx;
            bus_cand_cy = cy;
            bus_spl_cands.clear();
            bus_obj_cands.clear();
            ++bus_cand_gen;
        }
        cx = bus_cand_cx;
        cy = bus_cand_cy;
        bus_cand_nspl = edit_splines.size();
        bus_cand_spl_data = edit_splines.data();
        bus_cand_nobj = edit_objects.size();
        bus_cand_obj_data = edit_objects.data();
        bus_cand_spl_last = edit_splines.empty() ? 0 : edit_splines.back().id;
        bus_cand_obj_last = edit_objects.empty() ? 0 : edit_objects.back().id;
        for (std::size_t i = spl_from; i < edit_splines.size(); ++i) {
            const auto& sp = edit_splines[i];
            if (sp.sli_path.empty()) continue;
            // a query within 50 m of the centre takes splines starting within 80 m of it
            if (std::fabs(sp.position.x - cx) > 130.f + sp.length || std::fabs(sp.position.y - cy) > 130.f + sp.length) continue;
            auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor || (def->ground_profiles.empty() && def->profiles.empty())) continue;
            bus_spl_cands.push_back({i, sp.id, std::move(def), spline_kept(sp)});
            ++bus_cand_gen;
        }
        for (std::size_t i = obj_from; i < edit_objects.size(); ++i) {
            const auto& o = edit_objects[i];
            if (std::fabs(o.position.x - cx) > 170.f || std::fabs(o.position.y - cy) > 170.f) continue;
            const auto* sco = sco::load_sco(o.sco_path);
            if (!sco) continue;
            bus_obj_cands.push_back({i, o.id, sco});
            // (what there is to be seen of one with a box only: read ahead too, see bus_seen_of)
            if (sco->fixed && sco->has_boundingbox && sco->collision_mesh.empty() && !sco->surface && !sco->no_collision && !sco->tree.valid &&
                (sco->bbox_w > 1.f || sco->bbox_l > 1.f)) {
                static std::unordered_set<std::string> s_read;
                if (s_read.insert(omsi::path_text(o.sco_path)).second)
                    for (const auto& m : sco->meshes)
                        omsi::JobSystem::global().submit([file = sco::resolve_sco_o3d(o.sco_path.parent_path(), omsi::path_text(m.mesh_file))] { (void)omsi::vehicle::load_collision_shape(file); }, omsi::JobSystem::Priority::Low);
            }
            // its [collision_mesh] read on a worker, 170 m ahead of the bus (it was read when the bus came near: a hitch)
            if (!sco->collision_mesh.empty() && sco->fixed && !sco->surface && !sco->no_collision) {
                static std::unordered_set<std::string> s_asked;
                if (s_asked.insert(omsi::path_text(o.sco_path) + '|' + sco->collision_mesh).second)
                    omsi::JobSystem::global().submit(
                        [dir = o.sco_path.parent_path(), mesh = sco->collision_mesh] {
                            (void)omsi::vehicle::load_collision_shape(sco::resolve_sco_o3d(dir, mesh));
                        },
                        omsi::JobSystem::Priority::Low);
            }
        }
    };
    // every face of one road under or over the point (ex, ey): emit(its height, whether inside the road's length - not on
    // the few cm it is stretched past its ends); terrain: the ground's height there. Nothing of the editor's in here either.
    // (what is drawn of a road without a height profile counts for the wheels alone: bus_scene_probe)
    static const auto spline_faces = [](const map::SplineInst& sp, const spline::SplineDefinition& def, float ex, float ey, float terrain,
                                        auto&& emit) {
        spline::road_faces(sp, def, ex, ey, terrain, false, [&](float z, bool inside, int kind) {
            if (kind != spline::kRoadWallTop) emit(z, inside);
        });
    };
    // (slack: how much higher than z_hint a [surface] object's face may lie)
    auto bus_ground = [&](float ex, float ey, float z_hint, float slack = 0.6f) {
        // (outside the candidates' area only: a spline list grown by streaming no longer sent every query
        //  through all edit_splines - the candidates are re-checked by id and topped up on the next gather)
        // Away from the bus (the AI cars, up to 400 m off): the splines of the 100 m cell around the point,
        // found once per cell. Each query went through all edit_splines (get_height_above_all, ~1 ms with
        // 14k splines) for every car wheel entering a new 0.5 m ground cell.
        const std::vector<BusSplCand>* cands = &bus_spl_cands;
        const bool lists_out = stream_lists_job != nullptr; // (see ground_blind)
        if (std::fabs(ex - bus_cand_cx) > 50.f || std::fabs(ey - bus_cand_cy) > 50.f || bus_cand_nspl == 0) {
            constexpr float kCell = 100.f;
            const int gx = static_cast<int>(std::floor(ex / kCell)), gy = static_cast<int>(std::floor(ey / kCell));
            const std::int64_t key = (static_cast<std::int64_t>(gx) << 32) ^ static_cast<std::uint32_t>(gy);
            auto& cell = ground_cell_cands[key];
            if (lists_out && cell.nspl == 0) {
                const std::array<float, 4> r{gx * kCell, gy * kCell, (gx + 1) * kCell, (gy + 1) * kCell};
                if (std::find(ground_blind.begin(), ground_blind.end(), r) == ground_blind.end()) ground_blind.push_back(r);
            }
            if (!lists_out && (cell.nspl > edit_splines.size() || (cell.nspl > 0 && edit_splines[cell.nspl - 1].id != cell.last_id))) {
                cell.cands.clear();
                cell.nspl = 0;
            }
            if (!lists_out && cell.nspl < edit_splines.size()) {
                const float ccx = (gx + 0.5f) * kCell, ccy = (gy + 0.5f) * kCell;
                for (std::size_t i = cell.nspl; i < edit_splines.size(); ++i) {
                    const auto& sp = edit_splines[i];
                    if (sp.sli_path.empty()) continue;
                    // (a spline starting within 80 m + the half cell of any point in it, as the bus candidates)
                    if (std::fabs(sp.position.x - ccx) > 130.f + sp.length || std::fabs(sp.position.y - ccy) > 130.f + sp.length) continue;
                    auto def = spline::load_sli_shared(sp.sli_path);
                    if (!def || def->only_editor || def->ground_profiles.empty()) continue;
                    cell.cands.push_back({i, sp.id, std::move(def), spline_kept(sp)});
                }
                cell.nspl = edit_splines.size();
                cell.last_id = edit_splines.empty() ? 0 : edit_splines.back().id;
            }
            if (!lists_out && ground_cell_cands.size() > 4096) ground_cell_cands.clear(); // (rebuilt as needed)
            else cands = &cell.cands;
            if (cands == &bus_spl_cands) {
                const float base = world_height::get_height_above_all(
                    ex, ey, z_hint, [&](float x, float y) { return sample_terrain_editor_xy(x, y); }, edit_splines,
                    no_objects, cfg.omsi_root);
                return (std::max)(base, surface_height(ex, ey, z_hint, slack));
            }
        }
        // Same rule as world_height::get_height_above_all (TMapKachel_GetHeightAboveAll) over the
        // candidates only: highest spline profile under the point at or below z_hint.
        // Smoother than a plain "highest surface" (the bus bounced at the downhill joints and road edges):
        //  - a point inside a spline's length wins over the few cm another spline is stretched past its end (the
        //    upper spline's end, held flat past it, stood as a ledge over the next one going downhill);
        //  - just past a road's edge the surface slopes down to the ground over 0.6 m instead of a cliff.
        const float terrain = sample_terrain_editor_xy(ex, ey);
        float best_in = -1.e9f, best_out = -1.e9f;
        for (const auto& c : *cands) {
            if (!lists_out && c.idx >= edit_splines.size()) continue; // (the list shrank since the candidates were found)
            const auto& sp = lists_out ? c.kept : edit_splines[c.idx];
            if (sp.id != c.id) continue;
            if (std::fabs(sp.position.x - ex) > 80.f + sp.length || std::fabs(sp.position.y - ey) > 80.f + sp.length) continue; // (a long spline reaches far from its start: cars sank into the far part of every one over ~80 m)
            spline_faces(sp, *c.def, ex, ey, terrain, [&](float z, bool inside) {
                if (z > z_hint) return;
                float& best = inside ? best_in : best_out;
                best = (std::max)(best, z);
            });
        }
        const float top = (std::max)(best_in > -1.e8f ? best_in : best_out, surface_height(ex, ey, z_hint, slack));
        // (ground over the height asked about, a road under it: the road)
        return terrain > z_hint && top > -1.e8f ? top : (std::max)(terrain, top);
    };

    // Where a bus is put down: the highest face as before, but the street under it when what lies up to 3 m over that
    // street is no road (a wire with a height profile of its own: the bus was put on it, and fell).
    auto bus_stand_height = [&](float ex, float ey, float z_hint) {
        const float h = bus_ground(ex, ey, z_hint);
        float road = -1.e9f, out = -1.e9f;
        const float terrain = sample_terrain_editor_xy(ex, ey);
        for (const auto& sp : edit_splines) {
            if (sp.sli_path.empty() || std::fabs(sp.position.x - ex) > 40.f + sp.length || std::fabs(sp.position.y - ey) > 40.f + sp.length) continue;
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor || def->paths.empty() || def->ground_profiles.empty()) continue;
            spline_faces(sp, *def, ex, ey, terrain, [&](float z, bool inside) {
                if (z <= z_hint) (inside ? road : out) = (std::max)(inside ? road : out, z);
            });
        }
        return road > terrain - 0.3f && h - road > 0.7f && h - road < 3.f ? road : h;
    };

#include "mod_car_works.inc.cpp"
#include "mod_bus_wheels.inc.cpp"

    auto bus_height = [&](float ex, float ey, float z_hint) {
        return world_height::get_height_above_all(
            ex, ey, z_hint, [&](float x, float y) { return sample_terrain_editor_xy(x, y); }, edit_splines,
            edit_objects, cfg.omsi_root);
    };

    auto exit_bus_drive = [&]() {
        if (!bus_drive_active) return;
        bus_drive_active = false;
        camera.editor_nav = true;
        camera.orbit_target_locked = false;
        camera.fov_y_rad = 0.25f * 3.14159265f; // the editor's own field of view again
        camera.reset_mouse();
        panel.set_status("OMSI bus: editor (Esc)");
        log::info("omsi bus exit drive");
    };

    // Driving paused (only off line: a co-op room's world goes on for the others). The bus's physics, the AI
    // traffic, the parked cars and the clock stand still and the sound goes quiet. P while driving: pause / go on in
    // the cab. Shift+F7 while driving: paused and the editor in front (edit round the bus); Shift+F7 again: back
    // in the bus where it was, the same view, and on.
    bool sim_paused = false;
    // Playing instead of editing (mod_play_mode): what the modules before it ask about
    struct PlayShared {
        bool on = false;         // the game's interface: no bar, no panels
        bool menu = false;       // Escape's menu is up: everything stands still
        bool phone_keys = false; // the phone is open and the vehicle stands: the arrows and the pad are the phone's
        bool phone_over = false; // the mouse is over the phone (it has its own sounds)
        bool digits = false;     // a question is on the screen: 1..4 answer it, the bus does not get them
        int photo = 0;           // frames until the photo: nothing of the interface is drawn in them
        bool near_use = false;   // a door or something of a house is within reach: E is for it (mod_house)
        bool riding = false;     // a ride comes or has the player in it (mod_ride): it is not driven
        bool get = false;        // Enter, or E on foot: in or out of the vehicle (as F7)
        int mode = 0;            // 0 on foot, 1 own car, 2 work, 3 bus line
    } play_shared;
    struct DriveResume {
        bool valid = false;  // Shift+F7 left the bus paused: Shift+F7 takes the player back in
        int cam_mode = 1;
        int driver_idx = 0;
    } drive_resume;
    auto set_sim_paused = [&](bool on) {
        if (sim_paused == on) return;
        sim_paused = on;
        if (omsi_bus && omsi_bus->oo) oo_physics_hold(omsi_bus->oo, on ? 1 : 0); // (its body is stepped on a thread)
        omsi::sound::set_app_session_mute(on);
        log::info(std::string("drive pause ") + (on ? "on" : "off"));
    };

    // Entrypoint picked while driving (Herramientas > Entrypoint lleva el bus que manejo): only the bus the
    // player is in goes there, facing the entrypoint's heading; it waits for the tiles, then sits on the ground
    std::optional<std::array<float, 3>> bus_ep_pending; // x, y, heading: put on the ground once streamed
    auto teleport_driven_bus = [&](float x, float y, float z_hint, float heading_deg) -> bool {
        if (!omsi_bus || !bus_drive_active) return false;
        auto& b = *omsi_bus;
        const float gz = bus_stand_height(x, y, z_hint + 50.f);
        if (b.oo) oo_teleport(b.oo, x, y, gz, heading_deg);
        b.x = x;
        b.y = y;
        b.z = gz;
        b.heading_deg = heading_deg;
        b.waiting_stream = true; // held still until the map there has streamed in
        b.ground_cache.clear();
        b.obst_age = 1e9f;
        bus_ep_pending = std::array<float, 3>{x, y, heading_deg};
        bus_cam_need_snap = true;
        log::info("omsi bus: teleported to entrypoint (" + std::to_string(x) + "," + std::to_string(y) + ") h=" +
                  std::to_string(heading_deg));
        return true;
    };
    auto despawn_omsi_bus = [&]() {
        if (!omsi_bus) return;
        for (const auto ch : omsi_bus->chunks)
            if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
        for (const auto ch : omsi_bus->sec_chunks)
            if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
        if (bus_drive_active) exit_bus_drive();
        set_sim_paused(false); // (no bus: nothing to pause)
        drive_resume.valid = false;
        renderer.set_mirror_views(nullptr, 0, -1); // (its mirrors go with it)
        omsi_bus.reset();
        panel.set_status("OMSI bus: despawn");
        log::info("omsi bus despawned");
    };

    // Camera (OMSI views). Points of the .bus are in the vehicle frame (x right, y forward, z up)
    // and go through openOMSI's body matrix (pitch/roll ride with the chassis). The orbit camera puts
    // its eye at target + radius * (sin phi cos theta, sin phi sin theta, cos phi).
    // The head's room in the cab: many buses put the camera a hair's breadth from the seat's back, and the first jolt
    // brought the seat across the picture. The nearest place, forward or up, with free space round the eye and nothing
    // right before it is looked for on a worker, and again when something near it moves or is shown.
    struct HeadMesh {
        int oi = -1;
        std::vector<float> tri; // 9 floats each, in the mesh's own space
    };
    struct HeadJob {
        std::atomic<bool> done{false};
        std::vector<HeadMesh> near_by;
        float off[3]{};
        float clear0 = 0.f, clear1 = 0.f;
        int hits0 = 0, hits1 = 0;
    };
    struct HeadPart {
        int oi = -1;
        std::filesystem::path file; // (first look only)
        XMFLOAT4X4 rel{};           // mesh -> body
    };
    // (nothing of the editor's in here: it runs on a worker)
    static const auto head_solve = [](HeadJob& job, const std::vector<HeadPart>& parts, const std::vector<HeadMesh>* known,
                                      const XMFLOAT3 eye, const XMFLOAT3 fwd, const std::vector<char>& shown, const XMFLOAT3 now) {
        std::vector<std::array<XMFLOAT3, 3>> tris;
        const auto add = [&](const float* t, const XMMATRIX& m, float reach) {
            std::array<XMFLOAT3, 3> w{};
            for (int k = 0; k < 3; ++k)
                XMStoreFloat3(&w[k], XMVector3TransformCoord(XMVectorSet(t[k * 3], t[k * 3 + 1], t[k * 3 + 2], 1.f), m));
            const auto out = [&](float a, float b, float c, float e) {
                return (std::min)({a, b, c}) > e + reach || (std::max)({a, b, c}) < e - reach;
            };
            if (out(w[0].x, w[1].x, w[2].x, eye.x) || out(w[0].y, w[1].y, w[2].y, eye.y) || out(w[0].z, w[1].z, w[2].z, eye.z))
                return false;
            tris.push_back(w);
            return true;
        };
        constexpr float kKeep = 1.f, kUse = 0.75f;
        if (known) {
            for (std::size_t i = 0; i < known->size() && i < parts.size(); ++i) {
                if (!shown[i]) continue;
                const XMMATRIX m = XMLoadFloat4x4(&parts[i].rel);
                for (std::size_t t = 0; t + 9 <= (*known)[i].tri.size(); t += 9) add(&(*known)[i].tri[t], m, kUse);
            }
        } else {
            for (std::size_t i = 0; i < parts.size(); ++i) {
                try {
                    const auto mapped = o3d::load_mapped_shared(parts[i].file);
                    if (!mapped || !mapped->valid()) continue;
                    const auto& mesh = mapped->mesh();
                    std::vector<o3d::Vertex> v;
                    o3d::prepare_o3d_mesh_vertices_for_gpu(mesh, v);
                    HeadMesh keep;
                    keep.oi = parts[i].oi;
                    const XMMATRIX m = XMLoadFloat4x4(&parts[i].rel);
                    const auto each = [&](const auto& span) {
                        for (const auto& t : span) {
                            if (t.i0 >= v.size() || t.i1 >= v.size() || t.i2 >= v.size()) continue;
                            float f[9];
                            for (int k = 0; k < 3; ++k) {
                                f[k] = v[t.i0].position[k];
                                f[3 + k] = v[t.i1].position[k];
                                f[6 + k] = v[t.i2].position[k];
                            }
                            if (!add(f, m, kKeep)) continue;
                            if (!shown[i]) tris.pop_back();
                            keep.tri.insert(keep.tri.end(), f, f + 9);
                        }
                    };
                    if (mesh.long_triangle_indices) each(mesh.triangle_u32_span());
                    else each(mesh.triangle_u16_span());
                    if (!keep.tri.empty()) job.near_by.push_back(std::move(keep));
                } catch (...) {
                }
            }
        }
        const auto sub = [](const XMFLOAT3& a, const XMFLOAT3& b) { return XMFLOAT3{a.x - b.x, a.y - b.y, a.z - b.z}; };
        const auto dot = [](const XMFLOAT3& a, const XMFLOAT3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
        const auto cross = [](const XMFLOAT3& a, const XMFLOAT3& b) {
            return XMFLOAT3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
        };
        const auto seg2 = [&](const XMFLOAT3& p, const XMFLOAT3& a, const XMFLOAT3& b) {
            const auto ab = sub(b, a), ap = sub(p, a);
            const float l = dot(ab, ab), t = l > 0.f ? std::clamp(dot(ap, ab) / l, 0.f, 1.f) : 0.f;
            const XMFLOAT3 d{ap.x - ab.x * t, ap.y - ab.y * t, ap.z - ab.z * t};
            return dot(d, d);
        };
        const auto dist2 = [&](const XMFLOAT3& p, const std::array<XMFLOAT3, 3>& t) {
            const auto n = cross(sub(t[1], t[0]), sub(t[2], t[0]));
            const float nn = dot(n, n);
            if (nn > 1e-14f && dot(cross(sub(t[1], t[0]), sub(p, t[0])), n) >= 0.f && dot(cross(sub(t[2], t[1]), sub(p, t[1])), n) >= 0.f &&
                dot(cross(sub(t[0], t[2]), sub(p, t[2])), n) >= 0.f) {
                const float h = dot(sub(p, t[0]), n);
                return h * h / nn;
            }
            return (std::min)({seg2(p, t[0], t[1]), seg2(p, t[1], t[2]), seg2(p, t[2], t[0])});
        };
        const auto ray_hits = [&](const XMFLOAT3& p, const XMFLOAT3& d, float most) {
            for (const auto& t : tris) {
                const auto e1 = sub(t[1], t[0]), e2 = sub(t[2], t[0]);
                const auto h = cross(d, e2);
                const float a = dot(e1, h);
                if (std::fabs(a) < 1e-9f) continue;
                const auto s = sub(p, t[0]);
                const float u = dot(s, h) / a;
                if (u < 0.f || u > 1.f) continue;
                const auto q = cross(s, e1);
                const float v = dot(d, q) / a;
                if (v < 0.f || u + v > 1.f) continue;
                const float at = dot(e2, q) / a;
                if (at > 0.f && at < most) return true;
            }
            return false;
        };
        const float yaw0 = std::atan2(fwd.x, fwd.y);
        constexpr float kRoom = 0.13f, kStay = 0.09f, kAhead = 0.3f;
        const auto look = [&](const XMFLOAT3& p, float& clear, int& hits) {
            float d2 = 1.f;
            for (const auto& t : tris) d2 = (std::min)(d2, dist2(p, t));
            clear = std::sqrt(d2);
            hits = 0;
            for (const float dy : {-0.6f, 0.f, 0.6f})
                for (const float dp : {0.f, -0.35f, -0.7f}) {
                    const float y = yaw0 + dy;
                    if (ray_hits(p, XMFLOAT3{std::sin(y) * std::cos(dp), std::cos(y) * std::cos(dp), std::sin(dp)}, kAhead)) ++hits;
                }
        };
        look(eye, job.clear0, job.hits0);
        job.clear1 = job.clear0;
        job.hits1 = job.hits0;
        if (tris.empty() || (job.clear0 >= kRoom && job.hits0 == 0)) return;
        if (now.x != 0.f || now.y != 0.f || now.z != 0.f) { // (where it is still does: a seat that sways moves nobody)
            float c = 0.f;
            int h = 0;
            look(XMFLOAT3{eye.x + now.x, eye.y + now.y, eye.z + now.z}, c, h);
            if (h == 0 && c >= kStay) {
                job.off[0] = now.x;
                job.off[1] = now.y;
                job.off[2] = now.z;
                job.clear1 = c;
                job.hits1 = 0;
                return;
            }
        }
        const auto score = [&](float clear, int hits, float len) { return (std::min)(clear, kRoom) - 0.03f * static_cast<float>(hits) - 0.12f * len; };
        float best = score(job.clear0, job.hits0, 0.f) + 0.01f; // (not moved for next to nothing)
        for (int i = 0; i <= 12; ++i)
            for (int j = 0; j <= 4; ++j) {
                const float f = 0.025f * static_cast<float>(i), u = 0.025f * static_cast<float>(j);
                const XMFLOAT3 o{std::sin(yaw0) * f, std::cos(yaw0) * f, u};
                float c = 0.f;
                int h = 0;
                look(XMFLOAT3{eye.x + o.x, eye.y + o.y, eye.z + o.z}, c, h);
                const float s = score(c, h, std::sqrt(f * f + u * u));
                if (s <= best) continue;
                best = s;
                job.off[0] = o.x;
                job.off[1] = o.y;
                job.off[2] = o.z;
                job.clear1 = c;
                job.hits1 = h;
            }
    };
    // the offset (body space) for the cab camera `key`, whose eye is at `eye` looking along `fwd`
    const auto head_room = [&](const OmsiBusInst& b, int key, const XMFLOAT3 eye, const XMFLOAT3 fwd) {
        static const OmsiBusInst* s_of = nullptr;
        static int s_key = -1;
        static std::shared_ptr<HeadJob> s_job;
        static std::shared_ptr<std::vector<HeadMesh>> s_near;
        static std::uint64_t s_fp = 0;
        static float s_goal[3]{}, s_off[3]{}, s_wait = 0.f;
        static bool s_first = true;
        const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
        if (s_of != &b || s_key != key) {
            s_of = &b;
            s_key = key;
            s_job.reset();
            s_near.reset();
            s_fp = 0;
            s_wait = 0.f;
            s_first = true;
            for (int k = 0; k < 3; ++k) s_goal[k] = s_off[k] = 0.f;
        }
        if (s_job && s_job->done.load(std::memory_order_acquire)) {
            if (!s_near) s_near = std::make_shared<std::vector<HeadMesh>>(std::move(s_job->near_by));
            if (s_first || std::fabs(s_goal[1] - s_job->off[1]) + std::fabs(s_goal[2] - s_job->off[2]) > 0.02f)
                log::info("omsi bus: head room camera " + std::to_string(key) + ": " + std::to_string(s_job->clear0) + " m free, " +
                          std::to_string(s_job->hits0) + " in the way -> moved (" + std::to_string(s_job->off[0]) + "," +
                          std::to_string(s_job->off[1]) + "," + std::to_string(s_job->off[2]) + "), " + std::to_string(s_job->clear1) +
                          " m, " + std::to_string(s_job->hits1));
            for (int k = 0; k < 3; ++k) s_goal[k] = s_job->off[k];
            if (s_first)
                for (int k = 0; k < 3; ++k) s_off[k] = s_goal[k];
            s_first = false;
            s_job.reset();
        }
        s_wait -= dt;
        if (!s_job && s_wait <= 0.f && b.oo) {
            s_wait = 0.2f;
            XMFLOAT4X4 bm{};
            std::memcpy(&bm, b.oo_body, sizeof(bm));
            const XMMATRIX inv = XMMatrixInverse(nullptr, XMLoadFloat4x4(&bm));
            std::vector<HeadPart> parts;
            std::vector<char> shown;
            std::uint64_t fp = 1469598103934665603ull;
            const auto part = [&](int oi, const std::filesystem::path& file) {
                float m16[16];
                if (oi < 0 || !oo_mesh_world(b.oo, oi, m16)) {
                    if (!s_near) return;
                    std::memset(m16, 0, sizeof(m16)); // (kept in step with s_near)
                }
                XMFLOAT4X4 m{};
                std::memcpy(&m, m16, sizeof(m));
                m._43 += b.susp_off;
                HeadPart p;
                p.oi = oi;
                p.file = file;
                XMStoreFloat4x4(&p.rel, XMLoadFloat4x4(&m) * inv);
                const bool vis = oo_mesh_visible(b.oo, oi) != 0;
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 3; ++c) fp = (fp ^ static_cast<std::uint64_t>(std::lround(p.rel.m[r][c] * 50.f))) * 1099511628211ull;
                fp = (fp ^ (vis ? 1u : 0u)) * 1099511628211ull;
                parts.push_back(std::move(p));
                shown.push_back(vis ? 1 : 0);
            };
            if (s_near) {
                for (const auto& n : *s_near) part(n.oi, {});
            } else if (const auto* lod = omsi::model_cfg::primary_lod(b.model)) {
                const auto dir = b.model.cfg_path.parent_path();
                for (std::size_t mi = 0; mi < lod->meshes.size() && mi < b.oo_mesh.size(); ++mi) {
                    const auto& me = lod->meshes[mi];
                    if (me.mesh_file.empty() || me.smooth_skin || (me.viewpoint != 0 && (me.viewpoint & 2) == 0)) continue;
                    if (mi < b.shadow.size() && b.shadow[mi]) continue;
                    part(b.oo_mesh[mi], dir / me.mesh_file);
                }
            }
            if (!parts.empty() && (!s_near || fp != s_fp)) {
                s_fp = s_near ? fp : 0;
                s_job = std::make_shared<HeadJob>();
                omsi::JobSystem::global().submit(
                    [job = s_job, near_by = s_near, parts = std::move(parts), shown = std::move(shown), eye, fwd,
                     now = XMFLOAT3{s_goal[0], s_goal[1], s_goal[2]}] {
                        head_solve(*job, parts, near_by.get(), eye, fwd, shown, now);
                        job->done.store(true, std::memory_order_release);
                    },
                    omsi::JobSystem::Priority::High);
            }
        }
        const float a = bus_cam_need_snap ? 1.f : 1.f - std::exp(-dt / 0.15f);
        for (int k = 0; k < 3; ++k) s_off[k] += (s_goal[k] - s_off[k]) * a;
        return XMFLOAT3{s_off[0], s_off[1], s_off[2]};
    };
    auto apply_bus_camera = [&](const OmsiBusInst& b) {
        XMMATRIX body = omsi_object_rotation_matrix(b.heading_deg, b.pitch_deg, b.roll_deg) *
                        XMMatrixTranslation(b.x, b.y, b.z);
        if (b.oo) {
            XMFLOAT4X4 m{};
            std::memcpy(&m, b.oo_body, sizeof(m));
            body = XMLoadFloat4x4(&m);
        }
        // the same body round its own place (at_x, at_y), for the eye in the cab: exact however far out the bus is
        XMMATRIX body_near = body;
        double at_x = 0.0, at_y = 0.0;
        bool near_set = false;
        camera.exact_eye_on = false;
        {
            // The camera rides a steadied copy of the body: heading and position exact, but the pitch / roll and
            // the heave through a short low-pass (as OMSI's head inertia). Fixed rigidly to the body, the camera
            // shook with every tyre-stiff vibration of the chassis on the ground's small steps.
            static XMVECTOR s_tilt = XMQuaternionIdentity(), s_tilt2 = XMQuaternionIdentity();
            static float s_cam_z = 0.f, s_cam_z2 = 0.f;
            static bool s_cam_init = false;
            XMVECTOR sc{}, rq{}, tr{};
            if (XMMatrixDecompose(&sc, &rq, &tr, body)) {
                const XMVECTOR f = XMVector3Rotate(XMVectorSet(0.f, 1.f, 0.f, 0.f), rq);
                const float yaw = std::atan2(XMVectorGetY(f), XMVectorGetX(f)) - 1.5707963f;
                const XMVECTOR q_yaw = XMQuaternionRotationAxis(XMVectorSet(0.f, 0.f, 1.f, 0.f), yaw);
                const XMVECTOR tilt = XMQuaternionNormalize(XMQuaternionMultiply(rq, XMQuaternionInverse(q_yaw)));
                const float tz = XMVectorGetZ(tr);
                const float dtc = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
                if (!s_cam_init || bus_cam_need_snap || std::fabs(tz - s_cam_z) > 1.5f) {
                    s_tilt = s_tilt2 = tilt;
                    s_cam_z = s_cam_z2 = tz;
                    s_cam_init = true;
                } else {
                    const float a_r = 1.f - std::exp(-dtc / 0.05f), a_z = 1.f - std::exp(-dtc / 0.04f);
                    s_tilt = XMQuaternionNormalize(XMQuaternionSlerp(s_tilt, tilt, a_r));
                    s_tilt2 = XMQuaternionNormalize(XMQuaternionSlerp(s_tilt2, s_tilt, a_r));
                    s_cam_z += (tz - s_cam_z) * a_z;
                    s_cam_z2 += (s_cam_z - s_cam_z2) * a_z;
                }
                // Only the shaking is taken out: lagging further than this behind the body, the eye left its place in
                // the cab - up and down slopes at speed it went into the seat's back and then slid home again.
                // Drawn in softly, never stopped short: against a hard limit every bump ended in a small jerk. (The angle
                // from the quaternions' difference: from their dot product a float gives it in steps of 0.7 mrad.)
                const float off = 2.f * XMVectorGetX(XMVector3Length(XMQuaternionMultiply(XMQuaternionInverse(tilt), s_tilt2)));
                constexpr float kMost = 0.002f; // rad: 1 cm at the driver of a 12 m bus
                const XMVECTOR shown = XMQuaternionNormalize(XMQuaternionSlerp(tilt, s_tilt2, 1.f / std::sqrt(1.f + (off / kMost) * (off / kMost))));
                const float dz = s_cam_z2 - tz, cam_z = tz + dz / std::sqrt(1.f + (dz / 0.008f) * (dz / 0.008f));
                const XMMATRIX turned = XMMatrixScalingFromVector(sc) * XMMatrixRotationQuaternion(XMQuaternionMultiply(shown, q_yaw));
                body = turned * XMMatrixTranslation(XMVectorGetX(tr), XMVectorGetY(tr), cam_z);
                if (b.oo && std::fabs(b.pos_x - b.oo_body[12]) < 0.01 && std::fabs(b.pos_y - b.oo_body[13]) < 0.01) {
                    body_near = turned * XMMatrixTranslation(0.f, 0.f, cam_z);
                    at_x = b.pos_x;
                    at_y = b.pos_y;
                    near_set = true;
                }
            }
        }
        if (!near_set) body_near = body;
        const auto to_world = [&](float lx, float ly, float lz) {
            XMFLOAT3 w{};
            XMStoreFloat3(&w, XMVector3TransformCoord(XMVectorSet(lx, ly, lz, 1.f), body));
            return w;
        };
        const auto dir_world = [&](float lx, float ly, float lz) {
            XMFLOAT3 w{};
            XMStoreFloat3(&w, XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(lx, ly, lz, 0.f), body)));
            return w;
        };
        camera.ground_z = b.ground_z;
        camera.z_up = true;
        camera.editor_nav = false;
        camera.orbit_target_locked = true;

        const auto& drv = b.doc.driver_cameras;
        const auto& pax = b.doc.passenger_cameras;
        if (bus_cam_mode == 1 && drv.empty()) bus_cam_mode = 2;
        if (bus_cam_mode == 3 && pax.empty()) bus_cam_mode = drv.empty() ? 2 : 1;

        // mouse look since the last frame becomes part of the offset. In the cab it is a head turn (drag right =
        // look right, as OMSI / openOMSI): the orbit control turns the eye around its target the other way round.
        const bool cab = bus_cam_mode == 1 || bus_cam_mode == 3;
        if (bus_cam_need_snap) {
            bus_cam_look_dth = 0.f;
            bus_cam_look_dph = 0.f;
            bus_cam_zoom = 1.f;
        } else {
            (void)cab;
            bus_cam_look_dth += camera.theta - bus_cam_last_th;
            bus_cam_look_dph += camera.phi - bus_cam_last_ph;
        }
        // (the view glides to where the mouse points it: a mouse moves in whole pixels, a quarter of a degree each)
        static float s_dth = 0.f, s_dph = 0.f;
        const auto set_angles = [&](float base_th, float base_ph) {
            bus_cam_look_dph = std::clamp(base_ph + bus_cam_look_dph, 0.1f, 3.14159265f - 0.1f) - base_ph;
            const float a = bus_cam_need_snap ? 1.f : 1.f - std::exp(-std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f) / 0.055f);
            s_dth += (bus_cam_look_dth - s_dth) * a;
            s_dph += (bus_cam_look_dph - s_dph) * a;
            camera.theta = base_th + s_dth;
            camera.phi = std::clamp(base_ph + s_dph, 0.1f, 3.14159265f - 0.1f);
            bus_cam_last_th = camera.theta;
            bus_cam_last_ph = camera.phi;
        };

        if (bus_cam_mode == 1 || bus_cam_mode == 3) {
            const auto& list = bus_cam_mode == 1 ? drv : pax;
            int& idx = bus_cam_mode == 1 ? bus_cam_driver_idx : bus_cam_pax_idx;
            if (idx < 0 || idx >= static_cast<int>(list.size())) idx = 0;
            const auto& c = list[static_cast<std::size_t>(idx)];
            const float yaw = c.yaw_deg * 3.14159265f / 180.f, pitch = c.pitch_deg * 3.14159265f / 180.f;
            const auto f = dir_world(std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
            // OMSI / openOMSI (camera_in_body): the camera point is the head's pivot, the eye sits `distance` (the 4th
            // value of [add_camera_driver]) behind it along the view, and the camera has its own field of view
            // (the driver's eye rides on the sprung seat, as Omsi.exe 0x7e24b2 lifts it: the seat's mesh goes up and down
            //  by up to 10 cm with this value, through a camera that stayed where it was)
            // A third of it, and smoothly: with all of it the dashboard went up and down 3 cm before the driver's eyes without
            // a rest, in small hops, which the passengers' views never had.
            static float s_seat = 0.f, s_seat_v = 0.f;
            if (bus_cam_mode == 1) {
                const float want = 0.35f * std::clamp(bus_var(const_cast<OmsiBusInst&>(b), "Driver_Seat_VertTransl", 0.f), -0.1f, 0.1f);
                const float dts = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
                if (bus_cam_need_snap) {
                    s_seat = want;
                    s_seat_v = 0.f;
                } else if (dts > 0.f) {
                    constexpr float kTau = 0.12f; // (critically damped)
                    const int n = (std::max)(1, static_cast<int>(std::ceil(dts / 0.004f)));
                    const float h = dts / static_cast<float>(n);
                    for (int k = 0; k < n; ++k) {
                        s_seat_v += ((want - s_seat) / (kTau * kTau) - 2.f * s_seat_v / kTau) * h;
                        s_seat += s_seat_v * h;
                    }
                }
            }
            const float seat = bus_cam_mode == 1 ? s_seat : 0.f;
            const float behind = (std::max)(0.f, c.rotation_centre_offset);
            const XMFLOAT3 fl{std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
            const auto room = head_room(b, bus_cam_mode * 1000 + idx,
                                        XMFLOAT3{c.pos_x - fl.x * behind, c.pos_y - fl.y * behind, c.pos_z + seat - fl.z * behind}, fl);
            XMFLOAT3 pivot{}; // (from at_x, at_y)
            XMStoreFloat3(&pivot, XMVector3TransformCoord(XMVectorSet(c.pos_x + room.x, c.pos_y + room.y, c.pos_z + seat + room.z, 1.f), body_near));
            set_angles(std::atan2(-f.y, -f.x), std::acos(std::clamp(-f.z, -1.f, 1.f)));
            const float sph = std::sin(camera.phi), cph = std::cos(camera.phi);
            const float vx = -sph * std::cos(camera.theta), vy = -sph * std::sin(camera.theta), vz = -cph; // the view now
            const float back = (std::max)(0.f, c.rotation_centre_offset);
            const double ex = at_x + (pivot.x - vx * back), ey = at_y + (pivot.y - vy * back), ez = pivot.z - vz * back;
            constexpr float kR = 0.05f;
            camera.radius = kR;
            camera.target_x = static_cast<float>(ex + vx * kR);
            camera.target_y = static_cast<float>(ey + vy * kR);
            camera.target_z = static_cast<float>(ez + vz * kR);
            camera.exact_eye[0] = ex;
            camera.exact_eye[1] = ey;
            camera.exact_eye[2] = ez;
            camera.exact_eye_on = near_set;
            {
                // zoom as openOMSI (precision_zoom_step, the cab's intent 0.56): right mouse button dragged down zooms
                // in (~6.5x at most, never wider than the camera's own view), the wheel likewise (up = out);
                // Space / C put it back
                const ImGuiIO& zio = ImGui::GetIO();
                auto zoom_step = [](float mult, float dy_px, float intent) {
                    constexpr float kRange = 5.5f, kFullPx = 364.f;
                    const float z = (std::clamp)((1.f / (std::max)(mult, 0.154f) - 1.f) / kRange, 0.f, 1.f);
                    const float z2 = (std::clamp)(z + dy_px * intent / kFullPx, 0.f, 1.f);
                    return 1.f / (1.f + kRange * z2);
                };
                if (!zio.WantCaptureMouse) {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Right) && zio.MouseDelta.y != 0.f)
                        bus_cam_zoom = zoom_step(bus_cam_zoom, zio.MouseDelta.y, 0.56f);
                    if (zio.MouseWheel != 0.f) bus_cam_zoom = zoom_step(bus_cam_zoom, -zio.MouseWheel * 40.f, 0.56f);
                }
                const float fov = (c.fov_deg > 5.f && c.fov_deg < 150.f ? c.fov_deg : 60.f) * 3.14159265f / 180.f;
                static float s_zoom = 1.f; // (glides to the zoom asked for, as openOMSI)
                if (bus_cam_need_snap) s_zoom = bus_cam_zoom;
                s_zoom += (bus_cam_zoom - s_zoom) * (1.f - std::exp(-std::clamp(zio.DeltaTime, 0.f, 0.1f) / 0.06f));
                camera.fov_y_rad = fov * s_zoom;
            }
            bus_cam_need_snap = false;
            return;
        }

        camera.fov_y_rad = 0.25f * 3.14159265f; // outside / map: the normal field of view
        if (bus_cam_mode == 4) {
            // map view (F4): a free camera put above and behind the bus once, then left where the player flies it
            if (bus_cam_need_snap) {
                const auto ctr4 = to_world(b.doc.bbox_center_x, b.doc.bbox_offset_y, b.doc.bbox_center_z);
                const auto fwd4 = dir_world(0.f, 1.f, 0.f);
                camera.target_x = ctr4.x;
                camera.target_y = ctr4.y;
                camera.target_z = ctr4.z;
                camera.radius = 40.f;
                camera.phi = 0.785f; // 45 degrees down
                camera.theta = std::atan2(-fwd4.y, -fwd4.x);
                bus_cam_need_snap = false;
            }
            camera.orbit_target_locked = false;
            camera.editor_nav = true;
            bus_cam_last_th = camera.theta;
            bus_cam_last_ph = camera.phi;
            return;
        }
        // outside: orbit the middle of the bounding box, not the vehicle origin (an axle)
        const auto ctr = to_world(b.doc.bbox_center_x, b.doc.bbox_offset_y, b.doc.bbox_center_z);
        camera.target_x = ctr.x;
        camera.target_y = ctr.y;
        camera.target_z = ctr.z;
        const auto fwd = dir_world(0.f, 1.f, 0.f);
        const float behind_th = std::atan2(-fwd.y, -fwd.x);
        static float s_out_radius = 20.f;
        if (bus_cam_need_snap) {
            camera.radius = (std::max)(b.doc.bbox_half_y * 2.f + 6.f, 10.f);
            camera.phi = 1.2f;
            bus_cam_last_ph = camera.phi;
            bus_cam_look_dph = 0.f;
            s_out_radius = camera.radius;
        } else {
            // right mouse button dragged up / down: the distance, proportional (the camera's own linear 1 cm a pixel
            // was far too slow next to OMSI); the wheel still zooms as the camera does
            const ImGuiIO& zio = ImGui::GetIO();
            if (!zio.WantCaptureMouse) {
                // (as Omsi.exe / openOMSI, 0x82c5f8: up backs the camera away, 1/500 of the distance a pixel)
                if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
                    s_out_radius = (std::clamp)(s_out_radius * std::exp(-zio.MouseDelta.y * 0.002f), 3.f, 400.f);
                if (zio.MouseWheel != 0.f) s_out_radius = (std::clamp)(s_out_radius * std::pow(0.9f, zio.MouseWheel), 3.f, 400.f);
            }
            camera.radius += (s_out_radius - camera.radius) *
                             (1.f - std::exp(-std::clamp(zio.DeltaTime, 0.f, 0.1f) / 0.07f));
        }
        if (bus_cam_mode == 2) {
            set_angles(behind_th, 1.2f); // turns with the bus
        } else {
            if (bus_cam_need_snap) camera.theta = behind_th; // free orbit: world-fixed after the snap
            bus_cam_last_th = camera.theta;
            bus_cam_last_ph = camera.phi;
        }
        // Test hook: FEDITOR_TEST_ORBIT="seconds:yaw:phi:radius[:ahead];..." - the outside view from that second on (yaw 0
        // behind the bus, 90 its right, 180 its front; phi 1.5 at eye level; ahead: m from the middle towards the front)
        static const std::vector<std::array<float, 5>> s_orbit = [] {
            std::vector<std::array<float, 5>> out;
            const char* e = std::getenv("FEDITOR_TEST_ORBIT");
            for (std::stringstream all(e ? e : ""); all.good();) {
                std::string one;
                std::getline(all, one, ';');
                std::array<float, 5> v{};
                if (std::sscanf(one.c_str(), "%f:%f:%f:%f:%f", &v[0], &v[1], &v[2], &v[3], &v[4]) >= 4) out.push_back(v);
            }
            return out;
        }();
        if (!s_orbit.empty()) {
            static const double s_t0 = glfwGetTime();
            const std::array<float, 5>* now = nullptr;
            for (const auto& v : s_orbit)
                if (glfwGetTime() - s_t0 >= v[0]) now = &v;
            if (now) {
                camera.theta = behind_th - (*now)[1] * -0.0174533f;
                camera.phi = (*now)[2];
                camera.radius = s_out_radius = (*now)[3];
                camera.target_x += fwd.x * (*now)[4];
                camera.target_y += fwd.y * (*now)[4];
                bus_cam_last_th = camera.theta;
                bus_cam_last_ph = camera.phi;
            }
        }
        bus_cam_need_snap = false;
    };

    // Mirrors (openOMSI camera_util::render_mirrors / mirror_view_in): each [add_camera_reflexion] camera aimed as
    // the reflection of the line from the driver's eye to it in the glass (its yaw / pitch = the glass's normal),
    // its eye `distance` behind that point, drawn 1.6 wide (Omsi.exe's projection on its square textures), one
    // mirror a frame by turns. The renderer draws them and shows them on the "reflexionN" meshes.
    auto update_bus_mirrors = [&](const OmsiBusInst& b) {
        const auto& cams = b.doc.reflexion_cameras;
        const auto& mirror_gfx = panel.imgui_state().gfx;
        // (from outside nobody looks into them: they keep the last picture and cost nothing)
        if (!cams.empty() && mirror_gfx.mirrors && bus_drive_active && bus_cam_mode != 1 && bus_cam_mode != 3) {
            renderer.hold_mirror_views();
            return;
        }
        if (cams.empty() || !mirror_gfx.mirrors) {
            renderer.set_mirror_views(nullptr, 0, -1);
            return;
        }
        XMMATRIX body = omsi_object_rotation_matrix(b.heading_deg, b.pitch_deg, b.roll_deg) * XMMatrixTranslation(b.x, b.y, b.z);
        if (b.oo) {
            XMFLOAT4X4 m{};
            std::memcpy(&m, b.oo_body, sizeof(m));
            body = XMLoadFloat4x4(&m);
        }
        XMVECTOR det{};
        const XMMATRIX inv = XMMatrixInverse(&det, body);
        // the eye the mirrors are aimed from: the camera's in the cab, else the driver's standard camera
        XMVECTOR eye_w{};
        if (bus_drive_active && (bus_cam_mode == 1 || bus_cam_mode == 3)) {
            float ex = 0.f, ey = 0.f, ez = 0.f;
            camera.eye_position(ex, ey, ez);
            eye_w = XMVectorSet(ex, ey, ez, 1.f);
        } else if (!b.doc.driver_cameras.empty()) {
            const auto& dc = b.doc.driver_cameras[static_cast<std::size_t>(
                (std::clamp)(b.doc.std_driver_camera_index, 0, static_cast<int>(b.doc.driver_cameras.size()) - 1))];
            eye_w = XMVector3TransformCoord(XMVectorSet(dc.pos_x, dc.pos_y, dc.pos_z, 1.f), body);
        } else {
            eye_w = XMVector3TransformCoord(XMVectorSet(0.f, 4.f, 2.f, 1.f), body);
        }
        static std::vector<gfx::dx12::HelloO3dRenderer::MirrorView> views;
        views.clear();
        constexpr float kDeg = 3.14159265f / 180.f;
        for (const auto& c : cams) {
            gfx::dx12::HelloO3dRenderer::MirrorView v{};
            const XMVECTOR at = XMVector3TransformCoord(XMVectorSet(c.pos_x, c.pos_y, c.pos_z, 1.f), body);
            XMVECTOR dl = XMVector3TransformNormal(XMVectorSubtract(at, eye_w), inv); // body frame
            if (XMVectorGetX(XMVector3LengthSq(dl)) < 1e-8f) dl = XMVectorSet(0.f, -1.f, 0.f, 0.f);
            dl = XMVector3Normalize(dl);
            const float y = c.yaw_deg * kDeg, p = c.pitch_deg * kDeg;
            const XMVECTOR m = XMVectorSet(std::cos(p) * std::sin(y), std::cos(p) * std::cos(y), std::sin(p), 0.f);
            const XMVECTOR r = XMVectorSubtract(dl, XMVectorScale(m, 2.f * XMVectorGetX(XMVector3Dot(dl, m))));
            XMVECTOR fw = XMVector3Normalize(XMVector3TransformNormal(r, body));
            if (std::getenv("FEDITOR_MIRROR_BACK")) // (diagnostics: straight back, 10 deg down)
                fw = XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0.f, -1.f, -0.18f, 0.f), body));
            const XMVECTOR eye_m = XMVectorSubtract(at, XMVectorScale(fw, (std::max)(0.f, c.rotation_centre_offset)));
            XMVECTOR up = XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0.f, 0.f, 1.f, 0.f), body));
            if (std::fabs(XMVectorGetX(XMVector3Dot(up, fw))) > 0.98f) up = XMVectorSet(0.f, 1.f, 0.f, 0.f);
            const XMMATRIX view = XMMatrixLookToLH(eye_m, fw, up);
            const float fov = (c.fov_deg > 1.f ? c.fov_deg : 50.f) * kDeg;
            // reverse-Z, and x mirrored like the window's camera (luna_proj_matrix mirror_x: the OMSI world is
            // right-handed) - without it every one-sided face (ground, roads, walls) was culled away
            const XMMATRIX proj = XMMatrixPerspectiveFovLH((std::clamp)(fov, 0.1f, 2.6f), 1.6f, 800.f, 0.1f) *
                                  XMMatrixScaling(-1.f, 1.f, 1.f);
            XMFLOAT4X4 vpt{};
            XMStoreFloat4x4(&vpt, XMMatrixTranspose(view * proj));
            std::memcpy(v.view_proj_transposed, &vpt, sizeof(vpt));
            XMFLOAT3 e3{};
            XMStoreFloat3(&e3, eye_m);
            v.eye[0] = e3.x;
            v.eye[1] = e3.y;
            v.eye[2] = e3.z;
            v.range = mirror_gfx.mirror_distance;
            views.push_back(v);
        }
        static unsigned s_turn = 0;
        const int n = static_cast<int>(views.size());
        renderer.set_mirror_views(views.data(), n, static_cast<int>(s_turn++ % static_cast<unsigned>(n)));
    };

    // Spawn point: the start of the selected spline (heading along it), else the camera's target,
    // facing away from the camera. Editor space.
    std::optional<std::array<float, 3>> bus_spawn_at; // x, y, heading: set by the track test hook
    bool bus_spawn_rail = false; // a train: onto a track
    auto bus_spawn_pose = [&](float& ex, float& ey, float& heading_deg) {
        constexpr float kRad2Deg = 180.f / 3.14159265f;
        if (bus_spawn_at) {
            ex = (*bus_spawn_at)[0];
            ey = (*bus_spawn_at)[1];
            heading_deg = (*bus_spawn_at)[2];
            bus_spawn_at.reset();
            return;
        }
        if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
            const auto& fs = edit_splines[static_cast<std::size_t>(selected_spline)];
            const auto p0 = spline::evaluate_spline(fs, 0.f);
            const auto p1 = spline::evaluate_spline(fs, (std::min)(fs.length, 3.f));
            ex = p0.x;
            ey = p0.y;
            heading_deg = std::atan2(p1.x - p0.x, p1.y - p0.y) * kRad2Deg;
            return;
        }
        // The nearest vehicle lane ([path] typ 0, one-way) to a point: position and heading of travel.
        const auto nearest_lane = [&](float px, float py, float radius, float& lx, float& ly, float& lh) -> float {
            float best = radius;
            for (const auto& sp : edit_splines) {
                if (std::hypot(sp.position.x - px, sp.position.y - py) > radius + sp.length) continue;
                const auto def = spline::load_sli_shared(sp.sli_path);
                if (!def || def->only_editor) continue;
                for (const auto& pth : def->paths) {
                    if (bus_spawn_rail ? pth.typ != 2 : pth.typ != 0 || pth.direction == 2) continue;
                    const int n = (std::max)(2, static_cast<int>(sp.length / 2.f) + 1);
                    for (int i = 0; i + 1 < n; ++i) {
                        const float a0 = sp.length * static_cast<float>(i) / (n - 1);
                        const auto q = spline::evaluate_spline(sp, a0, pth.lateral);
                        const float d = std::hypot(q.x - px, q.y - py);
                        if (d >= best) continue;
                        const auto q2 = spline::evaluate_spline(sp, (std::min)(a0 + 2.f, sp.length), pth.lateral);
                        float hx = q2.x - q.x, hy = q2.y - q.y;
                        if (pth.direction == 1) {
                            hx = -hx;
                            hy = -hy;
                        }
                        best = d;
                        lx = q.x;
                        ly = q.y;
                        lh = std::atan2(hx, hy) * kRad2Deg;
                    }
                }
            }
            return best;
        };
        // 1) as OMSI / openOMSI start the player's bus: at a map entrypoint (global.cfg [entrypoints]),
        //    the one nearest the camera (where the entrypoint picker put it)
        {
            const map::EntryPoint* pick = nullptr;
            float best = 600.f;
            for (const auto& ep : cfg.global.entrypoints) {
                const float d = std::hypot(ep.position.x - tile_ox - camera.target_x, ep.position.y - tile_oy - camera.target_y);
                if (d < best) {
                    if (float a = 0.f, b = 0.f, c = 0.f; bus_spawn_rail && nearest_lane(ep.position.x - tile_ox, ep.position.y - tile_oy, 5.f, a, b, c) >= 5.f) continue;
                    best = d;
                    pick = &ep;
                }
            }
            if (pick) {
                ex = pick->position.x - tile_ox;
                ey = pick->position.y - tile_oy;
                // OMSI's quaternion is D3D (y up, z north): yaw about y, clockwise from north
                const float qx = pick->rotation_quat.x, qy = pick->rotation_quat.y, qz = pick->rotation_quat.z,
                            qw = pick->rotation_quat.w;
                heading_deg = std::atan2(2.f * (qw * qy + qx * qz), 1.f - 2.f * (qx * qx + qy * qy)) * kRad2Deg;
                float lx = 0.f, ly = 0.f, lh = 0.f;
                const float off = nearest_lane(ex, ey, 30.f, lx, ly, lh);
                log::info("omsi bus: spawn at entrypoint '" + pick->name + "' id=" + std::to_string(pick->id) +
                          " heading " + std::to_string(heading_deg) + " (nearest lane " + std::to_string(off) +
                          " m away, heading " + std::to_string(lh) + ")");
                return;
            }
        }
        // 2) else as openOMSI puts its AI vehicles: on the nearest lane, facing its direction of travel
        {
            float lx = 0.f, ly = 0.f, lh = 0.f;
            const float d = nearest_lane(camera.target_x, camera.target_y, 300.f, lx, ly, lh);
            if (d < 300.f) {
                ex = lx;
                ey = ly;
                heading_deg = lh;
                log::info("omsi bus: spawn on the nearest lane, " + std::to_string(d) + " m from the camera");
                return;
            }
        }
        ex = camera.target_x;
        ey = camera.target_y;
        heading_deg = std::atan2(-std::cos(camera.theta), -std::sin(camera.theta)) * kRad2Deg;
        log::warn("omsi bus: no entrypoint or lane near the camera - spawned at the camera");
    };

    // Every .o3d of a model and its textures read and decoded on all cores before the meshes go up one by
    // one: the HH AGG300 (some 470 meshes over three sections) froze the editor ~7 s at spawn reading them in
    // turn on the main thread.
    // What that found, by mesh of the model.cfg: its real path (lower case) and its texture files.
    struct VehModelAssets {
        struct Mesh {
            std::string canon;
            std::vector<std::filesystem::path> texs;
        };
        std::unordered_map<std::string, Mesh> meshes;      // by the model.cfg's name for it
        std::unordered_map<std::string, std::string> canon; // path as written (lower case, \) -> real path
        std::vector<std::filesystem::path> texs;           // all of them, once each
    };
    // (`out`: called on a worker for an AI car - the meshes one after the other on that thread, the textures left to
    //  the caller. Nothing of the editor's in here: it may still run when the map is closed)
    const auto read_model_assets = [](const omsi::model_cfg::ModelCfgDocument& model, const std::filesystem::path& root,
                                      VehModelAssets* out) {
        const auto lower_path = [](const std::filesystem::path& p) {
            const auto u8 = p.u8string();
            std::string s(u8.begin(), u8.end());
            for (char& c : s) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        std::vector<std::filesystem::path>* mine = nullptr;
        const auto* plod = omsi::model_cfg::primary_lod(model);
        if (!plod) return;
        const auto dir = model.cfg_path.parent_path();
        std::vector<std::filesystem::path> o3ds;
        std::vector<std::string> o3d_names; // (one for one)
        std::unordered_set<std::wstring> seen;
        std::vector<std::filesystem::path> texs;
        std::unordered_set<std::wstring> seen_tex;
        auto add_tex = [&](const std::filesystem::path& base, const std::string& name) {
            if (name.empty()) return;
            if (const auto t = gfx::dx12::resolve_texture_path(base, name, root)) {
                if (seen_tex.insert(t->native()).second) texs.push_back(*t);
                if (mine) {
                    mine->push_back(*t);
                    if (auto night = gfx::dx12::night_picture_of(*t); !night.empty()) mine->push_back(std::move(night));
                }
            }
        };
        for (const auto& mesh : plod->meshes) {
            if (mesh.mesh_file.empty()) continue;
            const auto o3d_path = dir / mesh.mesh_file;
            if (seen.insert(o3d_path.native()).second) {
                o3ds.push_back(o3d_path);
                o3d_names.push_back(mesh.mesh_file);
            }
            if (out) mine = &out->meshes[mesh.mesh_file].texs;
            for (const auto& m : mesh.materials) {
                add_tex(o3d_path, m.diffuse_texture);
                if (m.nightmap_texture) add_tex(o3d_path, *m.nightmap_texture);
                if (m.lightmap_texture) add_tex(o3d_path, *m.lightmap_texture);
                if (m.envmap_texture) add_tex(o3d_path, *m.envmap_texture);
                // (left out here, the window panes' 4 MB .tga were decoded on the main thread as the first pane went up)
                if (m.transmap_texture) add_tex(o3d_path, *m.transmap_texture);
            }
        }
        std::vector<std::vector<std::string>> mats(o3ds.size());
        std::vector<std::string> canons(o3ds.size());
        const auto read_one = [&](const std::filesystem::path& p) {
            const auto i = static_cast<std::size_t>(&p - o3ds.data());
            try {
                if (const auto m = o3d::load_mapped_shared(p); m && m->valid()) {
                    for (const auto& mt : m->mesh().parse_materials()) mats[i].push_back(mt.texture);
                    o3d::prepared_vertex_cache().ensure(*m); // (decrypted and turned round: the upload only copies them)
                }
                if (out) canons[i] = lower_path(std::filesystem::weakly_canonical(p));
            } catch (...) {
            }
        };
        if (out) std::for_each(o3ds.begin(), o3ds.end(), read_one);
        else omsi::for_each_quiet(o3ds.begin(), o3ds.end(), read_one);
        for (std::size_t i = 0; i < o3ds.size(); ++i) {
            if (out) {
                auto& me = out->meshes[o3d_names[i]];
                me.canon = canons[i];
                if (!canons[i].empty()) out->canon.emplace(lower_path(o3ds[i].lexically_normal()), canons[i]);
                mine = &me.texs;
            }
            for (const auto& t : mats[i]) add_tex(o3ds[i], t);
        }
        if (out) {
            out->texs = std::move(texs);
            return;
        }
        const auto t0 = std::chrono::steady_clock::now();
        gfx::dx12::prefetch_textures_cpu(texs);
        log::info("omsi bus: prefetched " + std::to_string(o3ds.size()) + " meshes, " + std::to_string(texs.size()) +
                  " textures in " +
                  std::to_string(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()) +
                  " ms");
    };
    auto prefetch_model_assets = [&](const omsi::model_cfg::ModelCfgDocument& model) {
        read_model_assets(model, cfg.omsi_root, nullptr);
    };
    // meshes put on the GPU a few per frame while a bus is pending: (model.cfg path # mesh index) -> chunk, taken
    // by try_spawn_omsi_bus instead of uploading them all in one frame
    std::unordered_map<std::string, std::size_t> bus_preuploaded;
    // a bus request made ahead: where it goes and openOMSI's vehicle already made on the worker
    std::optional<std::array<float, 4>> bus_pre_pose; // x, y, ground z, heading
    OoBus* bus_pre_oo = nullptr;
    const auto bus_pre_key = [](const std::filesystem::path& cfg_path, std::size_t mi) {
        return omsi::path_text(cfg_path) + "#" + std::to_string(mi);
    };
    // A vehicle mesh's [matl_change] slots: the slot's texture swaps to the change's texture while its variable
    // is on (lamps, brake lights, blinkers, destination LEDs) - openOMSI does it per vehicle from its variables;
    // the editor left every lamp off.
    auto vehicle_matl_changes = [&](const omsi::model_cfg::ModelCfgMeshEntry& mesh, const std::filesystem::path& o3d_path) {
        std::vector<VehMatlChange> out;
        for (const auto& m : mesh.materials) {
            if (!m.is_matl_change || m.change_var.empty() || m.diffuse_texture.empty()) continue;
            std::string k = m.diffuse_texture;
            for (char& c : k) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            VehMatlChange c;
            c.slot_key = "mc:" + k + "#" + std::to_string(m.mat_id);
            c.var = m.change_var;
            c.o3d_path = o3d_path;
            // a [matl_item] that adds a night / light map: the slot keeps its texture and glows by that map while
            // the variable is on (openOMSI 0x5efae8; the AGG300's saloon, cockpit and advert lights)
            const auto& item_map = m.item_nightmap_texture ? m.item_nightmap_texture : m.item_lightmap_texture;
            if (item_map && !item_map->empty()) {
                c.target = m.item_nightmap_texture ? 2 : 3;
                if (const auto p = gfx::dx12::resolve_texture_path(o3d_path, *item_map, cfg.omsi_root)) c.on_path = *p;
            } else if (const auto p = gfx::dx12::resolve_texture_path(o3d_path, m.diffuse_texture, cfg.omsi_root)) {
                c.on_path = *p;
            }
            if (!c.on_path.empty()) out.push_back(std::move(c));
        }
        // (decoded on a worker now: switched on the first time - a destination sign, the lamps - six of them
        //  read on the main thread at once froze the editor for 1.2 s)
        // (asked for and gone on: waited for here, mesh by mesh, the first bus of a type held the picture up for 0.2 s
        //  while driving. The same file not again within a minute)
        static std::unordered_map<std::wstring, std::chrono::steady_clock::time_point> s_asked;
        std::vector<std::filesystem::path> pre;
        const auto now = std::chrono::steady_clock::now();
        for (const auto& c : out) {
            auto [it, fresh] = s_asked.try_emplace(c.on_path.native(), now);
            if (!fresh && now - it->second < std::chrono::seconds(60)) continue;
            it->second = now;
            pre.push_back(c.on_path);
        }
        if (!pre.empty())
            omsi::JobSystem::global().submit(
                [pre]() {
                    try {
                        gfx::dx12::prefetch_textures_cpu(pre);
                    } catch (...) {
                    }
                },
                omsi::JobSystem::Priority::Low);
        return out;
    };
    // set chunk `ch`'s change slots for the variables now (`state`: what each slot shows, -1 unknown)
    auto vehicle_apply_changes = [&](std::size_t ch, const std::vector<VehMatlChange>& changes, std::vector<signed char>& state,
                                     const std::function<float(const std::string&)>& var) {
        if (state.size() != changes.size()) state.assign(changes.size(), -1);
        for (std::size_t j = 0; j < changes.size(); ++j) {
            const auto& c = changes[j];
            const signed char on = var(c.var) > 0.5f ? 1 : 0;
            if (state[j] == on) continue;
            // one new texture table a frame over all vehicles (the rest follow on the next frames)
            static double s_up_t = -1.0;
            static int s_up_n = 0;
            if (on && !renderer.chunk_freetex_variant_ready(ch, c.slot_key, c.on_path, c.target)) {
                const double tnow = glfwGetTime();
                if (tnow != s_up_t) {
                    s_up_t = tnow;
                    s_up_n = 0;
                }
                if (s_up_n++ >= 1) continue;
                // (starts the worker decode, or puts the finished texture up: shown once it is ready)
                (void)renderer.set_chunk_freetex_variant(ch, c.slot_key, c.on_path, c.target);
                if (!renderer.chunk_freetex_variant_ready(ch, c.slot_key, c.on_path, c.target)) continue;
            }
            state[j] = on;
            (void)renderer.set_chunk_freetex_variant(ch, c.slot_key, on ? c.on_path : std::filesystem::path{}, c.target);
        }
    };
    std::string omsi_bus_paint_pick; // .cti from the bus picker (path_text); empty = the first one, as before
    auto try_spawn_omsi_bus = [&](std::string bus_file) {
        log::info("omsi bus spawn request '" + bus_file + "' omsi_root='" + omsi::path_text(cfg.omsi_root) + "'");
        if (cfg.omsi_root.empty()) {
            panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: no hay raiz de OMSI 2 configurada"));
            log::warn("omsi bus: spawn aborted, no OMSI root configured");
            return;
        }
        if (bus_file.empty()) {
            panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: elige un vehiculo"));
            log::warn("omsi bus: spawn aborted, no vehicle selected");
            return;
        }
        // path_text gives ACP text when every character fits, UTF-8 otherwise (Cyrillic/CJK bus folders)
        const std::filesystem::path bus_path = omsi::is_valid_utf8(bus_file)
                                                   ? std::filesystem::path(omsi::utf8_to_wide(bus_file))
                                                   : omsi::text_path(bus_file);
        const auto doc = omsi::bus::load_bus(bus_path);
        bus_spawn_rail = omsi::bus::is_train(bus_path);
        if (!doc) {
            panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: no se pudo leer ") + omsi::path_text(bus_path.filename()));
            log::warn("omsi bus: load_bus failed " + bus_file);
            return;
        }
        gfx::dx12::set_texture_whole_vehicle(panel.imgui_state().gfx.bus_full_tex ? doc->bus_path : std::filesystem::path());
        const auto model_path = omsi::bus::resolve_model_cfg_path(*doc);
        auto model = omsi::model_cfg::load_model_cfg(model_path);
        if (!model) {
            panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: falta model.cfg ") + omsi::path_text(model_path.filename()));
            log::warn("omsi bus: model.cfg missing " + omsi::path_text(model_path));
            return;
        }

        despawn_omsi_bus();
        auto b = std::make_unique<OmsiBusInst>();
        b->bus_file = bus_file;
        b->doc = *doc;
        b->model = std::move(*model);
        const bool use_oo = oo_ready();
        if (use_oo) oo_set_ambient(bus_air_temp, bus_air_dew);
        if (!use_oo) {
        b->rt = std::make_unique<omsi::script::VehicleRuntime>();
        const auto rt_t0 = std::chrono::steady_clock::now();
        const bool rt_ok = b->rt->load(b->doc, cfg.omsi_root);
        log::info("omsi bus runtime load ok=" + std::to_string(rt_ok) + " consts=" +
                  std::to_string(b->rt->merged_consts().size()) + " public_vars=" +
                  std::to_string(b->rt->public_floats().size()) + " model=" + omsi::path_text(model_path) + " in " +
                  std::to_string(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rt_t0).count()) +
                  " ms");
        // Colour scheme: first CTI of the first pack (as the viewer does).
        {
            std::filesystem::path cti_pick;
            for (const auto& pack : b->model.ctc_packs) {
                for (const auto& p : pack.cti_files) {
                    if (cti_pick.empty() && omsi::path_text(p.stem()).find("ASEAG") != std::string::npos) cti_pick = p;
                }
                if (cti_pick.empty() && !pack.cti_files.empty()) cti_pick = pack.cti_files.front();
                if (!cti_pick.empty()) break;
            }
            if (cti_pick.empty() && !b->model.cti_files.empty()) cti_pick = b->model.cti_files.front();
            if (!omsi_bus_paint_pick.empty()) {
                const std::string pick_path = omsi_bus_paint_pick.substr(0, omsi_bus_paint_pick.find('\n'));
                const std::filesystem::path want = omsi::is_valid_utf8(pick_path)
                                                       ? std::filesystem::path(omsi::utf8_to_wide(pick_path))
                                                       : omsi::text_path(pick_path);
                std::error_code pec;
                if (std::filesystem::exists(want, pec)) cti_pick = want;
            }
            if (!cti_pick.empty())
                if (const auto cti = omsi::cti::load_cti(cti_pick)) b->rt->apply_cti(*cti);
        }
        } // !use_oo

        const auto* lod = omsi::model_cfg::primary_lod(b->model);
        if (!lod) {
            panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: model.cfg sin [LOD]"));
            return;
        }
        if (bus_preuploaded.empty()) prefetch_model_assets(b->model); // (already up when it came through request_spawn)
        b->chunks.assign(lod->meshes.size(), kNoChunk);
        b->shadow.assign(lod->meshes.size(), false);
        std::size_t uploaded = 0;
        for (std::size_t mi = 0; mi < lod->meshes.size(); ++mi) {
            const auto& mesh = lod->meshes[mi];
            b->shadow[mi] = mesh.is_shadow_mesh;
            if (mesh.mesh_file.empty()) continue;
            if (const auto pit = bus_preuploaded.find(bus_pre_key(b->model.cfg_path, mi)); pit != bus_preuploaded.end()) {
                renderer.set_chunk_visible(pit->second, true);
                b->chunks[mi] = pit->second;
                bus_preuploaded.erase(pit);
                ++uploaded;
                continue;
            }
            const auto o3d_path = b->model.cfg_path.parent_path() / mesh.mesh_file;
            const auto mapped = o3d::load_mapped_shared(o3d_path);
            if (!mapped || !mapped->valid()) {
                log::warn("omsi bus: mesh load failed " + omsi::path_text(o3d_path));
                continue;
            }
            if (!bus_upload_mesh(*mapped, mesh)) {
                log::warn("omsi bus: GPU upload failed " + omsi::path_text(o3d_path));
                continue;
            }
            const std::size_t chunk = renderer.chunk_count() - 1;
            renderer.set_chunk_visible(chunk, true);
            // (one-sided, depth-written alpha 2 in file order, as Omsi.exe draws a vehicle: CULLMODE stays
            //  CCW for meshes, ZWRITEENABLE = !noZwrite - see model_cfg_loader apply_omsi_material_state)
            b->chunks[mi] = chunk;
            ++uploaded;
        }
        if (uploaded == 0) {
            for (const auto ch : b->chunks)
                if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
            panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: ningun mesh del modelo se pudo subir"));
            return;
        }
        b->anim.init(b->model);
        // lamps: the [matl_change] slots of every mesh, switched from the bus variables each frame
        for (std::size_t mi = 0; mi < lod->meshes.size(); ++mi) {
            if (b->chunks[mi] == kNoChunk || lod->meshes[mi].mesh_file.empty()) continue;
            auto ch = vehicle_matl_changes(lod->meshes[mi], b->model.cfg_path.parent_path() / lod->meshes[mi].mesh_file);
            if (ch.empty()) continue;
            b->mc_chunk.push_back(b->chunks[mi]);
            b->mc_changes.push_back(std::move(ch));
            b->mc_state.emplace_back();
        }

        float ex = 0.f, ey = 0.f, heading = 0.f;
        float pre_gz = 0.f;
        if (bus_pre_pose) {
            ex = (*bus_pre_pose)[0];
            ey = (*bus_pre_pose)[1];
            pre_gz = (*bus_pre_pose)[2];
            heading = (*bus_pre_pose)[3];
        } else {
            bus_spawn_pose(ex, ey, heading);
        }
        if (use_oo) {
            const float gz = bus_pre_pose ? pre_gz : bus_stand_height(ex, ey, camera.target_z + 50.f);
            const auto u8 = bus_path.u8string();
            b->oo = bus_pre_oo ? bus_pre_oo : oo_spawn(std::string(u8.begin(), u8.end()).c_str(), ex, ey, gz, heading);
            bus_pre_oo = nullptr;
            if (b->oo && !omsi_bus_paint_pick.empty()) {
                // the repaint picked (its [item] name): openOMSI puts its scheme on - Colorscheme, its [setvar]s and
                // the textures oo_bus_paint gives every mesh (before, only the .cti files were swapped in afterwards)
                const auto nl = omsi_bus_paint_pick.find('\n');
                const std::string lbl = nl == std::string::npos ? std::string() : omsi_bus_paint_pick.substr(nl + 1);
                if (!lbl.empty()) {
                    const int pi = oo_set_paint(b->oo, lbl.c_str());
                    log::info("omsi bus: repaint '" + lbl + "' -> scheme " + std::to_string(pi));
                }
            }
            if (!b->oo) {
                for (const auto ch : b->chunks)
                    if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
                panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: openOMSI no pudo cargar ") + omsi::path_text(bus_path.filename()) + omsi::ui::i18n::tr_lit(" (ver log)"));
                return;
            }
            // its depot file (.hof) for this map and a destination on its signs - without one its IBIS had no
            // terminus to show and the destination sign stayed a blank green panel
            {
                const auto mu8 = cfg.global.root.u8string();
                const std::string mdir(mu8.begin(), mu8.end());
                // Looking for it goes through the folders of all buses: up to 47 s of a frozen editor when done here. The
                // bus is there meanwhile, and gets it from its tick.
                b->depot_due = std::make_shared<std::atomic<bool>>(false);
                const auto car8 = b->doc.bus_path.u8string();
                std::thread([due = b->depot_due, mdir, file = std::string(car8.begin(), car8.end())] {
                    try {
                        (void)oo_find_depot(mdir.c_str(), file.c_str());
                    } catch (...) {
                    }
                    due->store(true, std::memory_order_release);
                }).detach();
            }
            b->ground_fn = [&, bi = b.get()](float gx, float gy, float zh) {
                const float kCell = bi->ground_cell;
                const auto corner = [&](int ix, int iy) {
                    const std::int64_t key = (static_cast<std::int64_t>(ix) << 32) ^ static_cast<std::uint32_t>(iy);
                    if (const auto it = bi->ground_cache.find(key); it != bi->ground_cache.end()) {
                        if (surface_cache_valid(it->second.second, ix * kCell, iy * kCell)) {
                            it->second.second = surface_gen;
                            return it->second.first;
                        }
                        bi->ground_cache.erase(it); // (a [surface] object came or went over this cell)
                    }
                    if (bi->ground_cache.size() > 400000) bi->ground_cache.clear();
                    // What is at the wheels' height, on the plane the bus stands on (zh: 3 m over its middle), not a wire
                    // or a canopy over it; from up there only when nothing is near that plane (it has sunk in).
                    const float px = ix * kCell, py = iy * kCell;
                    const float* m = bi->oo_body; // (row vectors: its up axis is the third row)
                    const float plane = std::fabs(m[10]) > 0.5f ? std::clamp(m[14] - (m[8] * (px - m[12]) + m[9] * (py - m[13])) / m[10], zh - 6.f, zh)
                                                                : zh - 3.f;
                    float h = bus_ground(px, py, plane + 0.9f, 0.f);
                    if (h < plane - 1.5f) h = bus_ground(px, py, zh);
                    bi->ground_cache.emplace(key, std::make_pair(h, surface_gen));
                    return h;
                };
                const float fx = gx / kCell, fy = gy / kCell;
                const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
                const float tx = fx - ix, ty = fy - iy;
                const float h00 = corner(ix, iy), h10 = corner(ix + 1, iy);
                const float h01 = corner(ix, iy + 1), h11 = corner(ix + 1, iy + 1);
                return (h00 * (1.f - tx) + h10 * tx) * (1.f - ty) + (h01 * (1.f - tx) + h11 * tx) * ty;
            };
            b->oo_ground_hint = gz + 3.f;
            oo_set_ground(
                b->oo,
                +[](void* user, double x, double y, double* out_z) -> int32_t {
                    auto* bi = static_cast<OmsiBusInst*>(user);
                    *out_z = bi->ground_fn(static_cast<float>(x), static_cast<float>(y), bi->oo_ground_hint);
                    return 1;
                },
                b.get());
            {
                // our LOD meshes <-> openOMSI's meshes (same model.cfg, matched by .o3d path in order)
                const auto lower_path = [](std::string t) {
                    for (auto& c : t) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    return t;
                };
                std::unordered_map<std::string, std::vector<int>> by_file;
                const int n = oo_mesh_count(b->oo);
                char buf[1024];
                for (int i = 0; i < n; ++i) {
                    if (oo_mesh_file(b->oo, i, buf, sizeof(buf)) == 0) continue;
                    const auto canon = std::filesystem::weakly_canonical(std::filesystem::u8path(buf));
                    const auto u8 = canon.u8string();
                    by_file[lower_path(std::string(u8.begin(), u8.end()))].push_back(i);
                }
                for (auto& [k, v] : by_file) std::reverse(v.begin(), v.end());
                b->oo_mesh.assign(lod->meshes.size(), -1);
                int matched = 0;
                for (std::size_t mi = 0; mi < lod->meshes.size(); ++mi) {
                    if (lod->meshes[mi].mesh_file.empty()) continue;
                    const auto canon =
                        std::filesystem::weakly_canonical(b->model.cfg_path.parent_path() / lod->meshes[mi].mesh_file);
                    const auto u8 = canon.u8string();
                    auto it = by_file.find(lower_path(std::string(u8.begin(), u8.end())));
                    if (it == by_file.end() || it->second.empty()) continue;
                    b->oo_mesh[mi] = it->second.back();
                    it->second.pop_back();
                    ++matched;
                }
                log::info("omsi bus: " + std::to_string(matched) + "/" + std::to_string(lod->meshes.size()) +
                          " meshes posed by openOMSI (it has " + std::to_string(n) + ")");
                // coupled sections: each one's own model.cfg meshes, posed by openOMSI (it tows them)
                const int nsec = oo_section_count(b->oo);
                for (int sct = 0; sct < nsec; ++sct) {
                    char pbuf[1024];
                    int first = 0, count = 0;
                    if (!oo_section_info(b->oo, sct, pbuf, sizeof(pbuf), &first, &count)) continue;
                    const auto sec_bus = std::filesystem::u8path(pbuf);
                    const auto sdoc = omsi::bus::load_bus(sec_bus);
                    if (!sdoc) {
                        log::warn("omsi bus: coupled section .bus unreadable " + omsi::path_text(sec_bus));
                        continue;
                    }
                    auto smodel = omsi::model_cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*sdoc));
                    const auto* slod = smodel ? omsi::model_cfg::primary_lod(*smodel) : nullptr;
                    if (!slod) continue;
                    if (bus_preuploaded.empty()) prefetch_model_assets(*smodel);
                    std::unordered_map<std::string, std::vector<int>> sec_by_file;
                    for (int i = first; i < first + count; ++i) {
                        if (oo_mesh_file(b->oo, i, buf, sizeof(buf)) == 0) continue;
                        const auto canon = std::filesystem::weakly_canonical(std::filesystem::u8path(buf));
                        const auto u8c = canon.u8string();
                        sec_by_file[lower_path(std::string(u8c.begin(), u8c.end()))].push_back(i);
                    }
                    for (auto& [k, v] : sec_by_file) std::reverse(v.begin(), v.end());
                    int sec_up = 0;
                    for (std::size_t smi = 0; smi < slod->meshes.size(); ++smi) {
                        const auto& mesh = slod->meshes[smi];
                        if (mesh.mesh_file.empty()) continue;
                        const auto o3d_path = smodel->cfg_path.parent_path() / mesh.mesh_file;
                        std::size_t chunk = kNoChunk;
                        if (const auto pit = bus_preuploaded.find(bus_pre_key(smodel->cfg_path, smi)); pit != bus_preuploaded.end()) {
                            chunk = pit->second;
                            bus_preuploaded.erase(pit);
                        } else {
                            const auto mapped = o3d::load_mapped_shared(o3d_path);
                            if (!mapped || !mapped->valid() || !renderer.append_o3d(*mapped, &mesh)) continue;
                            chunk = renderer.chunk_count() - 1;
                        }
                        renderer.set_chunk_visible(chunk, true);
                        int oi = -1;
                        const auto canon = std::filesystem::weakly_canonical(o3d_path);
                        const auto u8c = canon.u8string();
                        if (auto it = sec_by_file.find(lower_path(std::string(u8c.begin(), u8c.end())));
                            it != sec_by_file.end() && !it->second.empty()) {
                            oi = it->second.back();
                            it->second.pop_back();
                        }
                        // (one-sided, depth-written alpha 2 in file order, as Omsi.exe draws a vehicle: CULLMODE stays
                        //  CCW for meshes, ZWRITEENABLE = !noZwrite - see model_cfg_loader apply_omsi_material_state)
                        b->sec_chunks.push_back(chunk);
                        if (auto mc = vehicle_matl_changes(mesh, o3d_path); !mc.empty()) {
                            b->mc_chunk.push_back(chunk);
                            b->mc_changes.push_back(std::move(mc));
                            b->mc_state.emplace_back();
                        }
                        b->sec_oo.push_back(oi);
                        b->sec_viewpoint.push_back(mesh.viewpoint);
                        b->sec_skin.push_back(mesh.smooth_skin ? 1 : 0);
                        ++sec_up;
                    }
                    log::info("omsi bus: coupled section " + std::to_string(sct + 1) + " " +
                              omsi::path_text(sec_bus.filename()) + ": " + std::to_string(sec_up) + " meshes");
                    b->sec_models.push_back(std::move(*smodel));
                }
                // its paint scheme (oo_bus_paint): every slot showing a [CTCTexture] default takes the scheme's
                // file - the body, its adverts and the window foils (the AGG300's VAN_A_trans.tga)
                // the repaint picked in the bus picker ("<cti>\n<item name>"): its files replace openOMSI's first repaint
                // on the [CTCTexture] slots it names (default texture name -> its file next to the .cti)
                std::unordered_map<std::string, std::filesystem::path> pick_paint;
                if (!omsi_bus_paint_pick.empty()) {
                    const auto nl = omsi_bus_paint_pick.find('\n');
                    const std::string pp = omsi_bus_paint_pick.substr(0, nl);
                    const std::string plabel = nl == std::string::npos ? std::string() : omsi_bus_paint_pick.substr(nl + 1);
                    const std::filesystem::path cpath = omsi::is_valid_utf8(pp) ? std::filesystem::path(omsi::utf8_to_wide(pp))
                                                                                : omsi::text_path(pp);
                    if (const auto cd = omsi::cti::load_cti(cpath)) {
                        auto lw = [](std::string s) {
                            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                            return s;
                        };
                        for (const auto& ci : cd->items)
                            if ((plabel.empty() || ci.label == plabel) && !ci.texture_file.empty())
                                for (const auto& ct : b->model.ctc_textures)
                                    if (lw(ct.var) == lw(ci.texture_var))
                                        pick_paint[lw(omsi::path_utf8(omsi::text_path(ct.file).filename()))] =
                                            paint_file_alt(cpath.parent_path() / omsi::text_path(ci.texture_file));
                    }
                }
                auto add_paint = [&](std::size_t chunk, int oi, const std::filesystem::path& cfg_path) {
                    if (chunk == kNoChunk || oi < 0) return;
                    std::string pb(8192, '\0');
                    const std::size_t pn = oo_bus_paint(b->oo, oi, pb.data(), pb.size());
                    pb.resize((std::min)(pn, pb.size()));
                    std::size_t q = 0;
                    while (q < pb.size()) {
                        std::size_t eol = pb.find('\n', q);
                        if (eol == std::string::npos) eol = pb.size();
                        const std::string line = pb.substr(q, eol - q);
                        q = eol + 1;
                        const auto tab = line.find('\t');
                        if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size()) continue;
                        std::string key = "ctc:" + line.substr(0, tab);
                        for (char& c : key) {
                            if (c == '\\') c = '/';
                            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        }
                        std::filesystem::path file = std::filesystem::u8path(line.substr(tab + 1));
                        if (file.is_relative()) file = cfg_path.parent_path().parent_path() / "Texture" / file;
                        if (!pick_paint.empty()) {
                            std::string dn = omsi::path_utf8(std::filesystem::u8path(line.substr(0, tab)).filename());
                            for (char& c : dn) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                            if (const auto pit = pick_paint.find(dn); pit != pick_paint.end()) file = pit->second;
                        }
                        file = paint_file_alt(file); // (the .cti's .dds name when the pack ships a .png)
                        b->paint.emplace_back(chunk, std::move(key), std::move(file));
                    }
                };
                for (std::size_t mi = 0; mi < b->chunks.size() && mi < b->oo_mesh.size(); ++mi)
                    add_paint(b->chunks[mi], b->oo_mesh[mi], b->model.cfg_path);
                {
                    std::size_t k = 0;
                    for (std::size_t sm = 0; sm < b->sec_models.size(); ++sm) {
                        const auto* sl = omsi::model_cfg::primary_lod(b->sec_models[sm]);
                        if (!sl) continue;
                        for (std::size_t smi = 0; smi < sl->meshes.size() && k < b->sec_chunks.size(); ++smi) {
                            if (sl->meshes[smi].mesh_file.empty()) continue;
                            add_paint(b->sec_chunks[k], b->sec_oo[k], b->sec_models[sm].cfg_path);
                            ++k;
                        }
                    }
                }
                log::info("omsi bus: paint scheme " + std::to_string(b->paint.size()) + " texture swaps");
                // its meshes: its own headlight pools leave them dark (they lit the cab and dash from the front corners)
                for (const auto ch : b->chunks)
                    if (ch != kNoChunk) renderer.set_chunk_vehicle_self(ch, true);
                for (const auto ch : b->sec_chunks)
                    if (ch != kNoChunk) renderer.set_chunk_vehicle_self(ch, true);
                // its displays: every [useTextTexture] slot with the model's [texttexture(_enh)] of that index
                auto add_texttex = [&](std::size_t chunk, const omsi::model_cfg::ModelCfgMeshEntry& mesh,
                                       const omsi::model_cfg::ModelCfgDocument& model) {
                    if (chunk == kNoChunk) return;
                    for (const auto& m : mesh.materials) {
                        if (!m.use_text_texture) continue;
                        const int ti = *m.use_text_texture;
                        if (ti < 0 || static_cast<std::size_t>(ti) >= model.text_textures.size()) continue;
                        const auto& src = model.text_textures[static_cast<std::size_t>(ti)];
                        bool dup = false;
                        for (const auto& e : b->texttex) dup |= e.chunk == chunk && e.ti == ti;
                        if (dup) continue;
                        BusTextTex e;
                        e.chunk = chunk;
                        e.ti = ti;
                        e.field = src.field;
                        e.tt.string_var = src.field;
                        e.tt.source_index = -1;
                        e.tt.font_name = src.font_name;
                        e.tt.width = src.width;
                        e.tt.height = src.height;
                        e.tt.color_mode = src.color_mode;
                        e.tt.r = src.r;
                        e.tt.g = src.g;
                        e.tt.b = src.b;
                        e.tt.align = src.enh ? src.align : 1;
                        e.tt.letter_spacing = src.enh ? src.letter_spacing : 0;
                        b->texttex.push_back(std::move(e));
                    }
                };
                for (std::size_t mi = 0; mi < b->chunks.size() && mi < lod->meshes.size(); ++mi)
                    add_texttex(b->chunks[mi], lod->meshes[mi], b->model);
                // Feditor 1.38: the side signs ([matl_freetex] with a text variable) of every mesh
                auto add_freetex = [&](std::size_t chunk, const omsi::model_cfg::ModelCfgMeshEntry& mesh) {
                    if (chunk == kNoChunk) return;
                    for (const auto& m : mesh.materials) {
                        if (!m.freetex_label || m.is_matl_change || m.texture_key.empty()) continue;
                        auto& f = b->free_tex.emplace_back();
                        f.chunk = chunk;
                        f.key = m.texture_key;
                        f.var = *m.freetex_label;
                    }
                };
                for (std::size_t mi = 0; mi < b->chunks.size() && mi < lod->meshes.size(); ++mi)
                    add_freetex(b->chunks[mi], lod->meshes[mi]);
                {
                    std::size_t k = 0;
                    for (std::size_t sm = 0; sm < b->sec_models.size(); ++sm) {
                        const auto* sl = omsi::model_cfg::primary_lod(b->sec_models[sm]);
                        if (!sl) continue;
                        for (std::size_t smi = 0; smi < sl->meshes.size() && k < b->sec_chunks.size(); ++smi) {
                            if (sl->meshes[smi].mesh_file.empty()) continue;
                            add_freetex(b->sec_chunks[k], sl->meshes[smi]);
                            ++k;
                        }
                    }
                }
                // Feditor 1.38: the script's matrices of the primary LOD (sections: later)
                for (std::size_t mi = 0; mi < b->chunks.size() && mi < lod->meshes.size(); ++mi) {
                    if (b->chunks[mi] == kNoChunk) continue;
                    for (const auto& m : lod->meshes[mi].materials) {
                        const auto sn = m.use_script_texture ? m.use_script_texture : m.script_transmap;
                        if (!sn) continue;
                        auto p = std::find_if(b->pictures.begin(), b->pictures.end(), [&](const auto& e) { return e.n == *sn; });
                        if (p == b->pictures.end()) {
                            b->pictures.emplace_back();
                            p = b->pictures.end() - 1;
                            p->n = *sn;
                        }
                        p->chunks.push_back(b->chunks[mi]);
                    }
                }
                {
                    std::size_t k = 0;
                    for (std::size_t sm = 0; sm < b->sec_models.size(); ++sm) {
                        const auto* sl = omsi::model_cfg::primary_lod(b->sec_models[sm]);
                        if (!sl) continue;
                        for (std::size_t smi = 0; smi < sl->meshes.size() && k < b->sec_chunks.size(); ++smi) {
                            if (sl->meshes[smi].mesh_file.empty()) continue;
                            add_texttex(b->sec_chunks[k], sl->meshes[smi], b->sec_models[sm]);
                            ++k;
                        }
                    }
                }
                log::info("omsi bus: " + std::to_string(b->texttex.size()) + " text-texture display slots");
            }
            (void)maybe_stream_follow(ex, ey, gz); // load the map around the bus before it moves
            oo_autostart(b->oo); // openOMSI's Shift+U: electrics, starter until it runs, gear
            double pose[6]{};
            oo_pose(b->oo, pose);
            oo_body_matrix(b->oo, b->oo_body);
            b->pos_x = pose[0];
            b->pos_y = pose[1];
            b->x = static_cast<float>(pose[0]);
            b->y = static_cast<float>(pose[1]);
            b->z = static_cast<float>(pose[2]);
            b->heading_deg = static_cast<float>(pose[3]);
            b->ground_z = gz;
        } else {
        b->body.init(b->doc);
        b->body.place(ex, ey, heading, [&](float gx, float gy, float zh) { return bus_height(gx, gy, zh); });
        b->rt->set_external_chassis(true);
        b->x = b->body.x();
        b->y = b->body.y();
        b->z = b->body.z();
        b->heading_deg = b->body.heading_deg();
        b->pitch_deg = b->body.pitch_deg();
        b->roll_deg = b->body.roll_deg();
        b->ground_z = bus_height(ex, ey, camera.target_z + 50.f);
        log::info("omsi bus body: wheels=" + std::to_string(b->body.wheels().size()) + " z=" + std::to_string(b->z) +
                  " ground=" + std::to_string(bus_height(ex, ey, camera.target_z + 50.f)));
        b->rt->set_driver_input(0.f, 0.f);
        b->rt->set_steering_keys(false, false, true);
        } // C++ fallback

        bus_wheels_start(*b);
        omsi_bus = std::move(b);
        bus_drive_active = true;
        {
            // driving: the editor's helpers ([onlyeditor] .sco / entrypoints and .sli) are hidden, as in the game
            // (Vista > Objetos onlyeditor / Ocultar splines onlyeditor bring them back)
            auto& vst = panel.imgui_state();
            if (vst.show_onlyeditor_objects || !vst.hide_onlyeditor_splines) {
                vst.show_onlyeditor_objects = false;
                vst.hide_onlyeditor_splines = true;
                ui::EditorSidePanelState ve{};
                ve.toggled_markers = true;
                panel.imgui_merge_pending(ve);
            }
        }
        bus_cam_mode = 1; // OMSI starts in the driver's seat (falls back to outside without cameras)
        if (const char* tc = std::getenv("FEDITOR_TEST_CAM")) bus_cam_mode = (std::clamp)(std::atoi(tc), 1, 4); // (tests)
        bus_cam_driver_idx = (std::max)(0, omsi_bus->doc.std_driver_camera_index);
        bus_cam_pax_idx = 0;
        bus_cam_need_snap = true;
        apply_bus_camera(*omsi_bus);
        editor_ui_settings.last_omsi_bus = bus_file;
        save_ui_settings_soon();
        panel.set_status("OMSI bus " + omsi::path_text(bus_path.filename()) +
                         (use_oo ? omsi::ui::i18n::tr_lit(" - arrancando solo (Shift+U)... Num8/arriba acelerar, Num2/abajo frenar, Num4-6/flechas direccion, F1-F4 camara, Esc sale")
                                 : omsi::ui::i18n::tr_lit(" - Num8/Flecha arriba acelerar, Num2/abajo frenar, Num4-6/flechas direccion, D marcha, . freno mano, F1-F4 camara, Esc sale")));
        log::info("omsi bus spawned " + bus_file + " meshes=" + std::to_string(uploaded) + "/" +
                  std::to_string(lod->meshes.size()) + " at editor=(" + std::to_string(ex) + "," +
                  std::to_string(ey) + ") backend=" + (use_oo ? "openOMSI" : "C++"));
    };

    // Pose: wheels on the ground under the four corners (front/rear axles, half track), pitch and
    // roll from the four heights exactly as the GTA car did, then the model.cfg meshes through their
    // animator (the viewer's mesh * body order, body = OMSI rotation * translation).
    auto update_bus_pose = [&](OmsiBusInst& b, float /*dt*/) {
        const auto* lod = omsi::model_cfg::primary_lod(b.model);
        if (!lod) return;
        for (std::size_t j = 0; j < b.mc_chunk.size(); ++j)
            vehicle_apply_changes(b.mc_chunk[j], b.mc_changes[j], b.mc_state[j],
                                  [&](const std::string& name) { return bus_var(b, name, 0.f); });
        XMMATRIX body = omsi_object_rotation_matrix(b.heading_deg, b.pitch_deg, b.roll_deg) *
                        XMMatrixTranslation(b.x, b.y, b.z);
        if (b.oo) {
            XMFLOAT4X4 m{};
            std::memcpy(&m, b.oo_body, sizeof(m)); // glam column order == DirectXMath row-vector, row-major
            body = XMLoadFloat4x4(&m);
        }
        // [smoothskin]: the bellows as their [setbone] bones (the joint's arches) hold them, from openOMSI
        auto bus_skin = [&](OmsiBusInst& bb, std::size_t chunk, int oi) {
            static std::vector<float> s_skin(6u * 65536u);
            const std::size_t n = oo_bus_skinned(bb.oo, oi, s_skin.data(), 65536u);
            if (n > 0) renderer.update_chunk_skin(chunk, s_skin.data(), static_cast<std::uint32_t>(n));
        };
        // [viewpoint] (OMSI: 1 outside, 2 inside - cab and saloon, 4 AI only): what the camera sees from where
        // it is - inside from the driver's and the passengers' views (F1 / F3), and whenever the eye stands in the
        // bus (walking through the saloon, the free camera put in it); outside from the chase view, the free camera
        // out there, walking past it. (It was "inside while driven" only: the outside view showed the cab, the
        // pedestrian inside saw the bare shell.) The AI-only meshes never show on the player's bus.
        bool view_inside = bus_drive_active && &b == omsi_bus.get() && (bus_cam_mode == 1 || bus_cam_mode == 3);
        if (!view_inside) {
            float ex = 0.f, ey = 0.f, ez = 0.f;
            camera.eye_position(ex, ey, ez);
            const float h = b.heading_deg * 3.14159265f / 180.f;
            const float dx = ex - b.x, dy = ey - b.y;
            const float lx = dx * std::cos(h) - dy * std::sin(h);                       // across
            const float ly = dx * std::sin(h) + dy * std::cos(h) - b.doc.bbox_offset_y; // along
            view_inside = std::fabs(lx) < b.doc.bbox_half_x + 0.1f && std::fabs(ly) < b.doc.bbox_half_y + 0.1f &&
                          ez > b.z - 0.5f && ez < b.z + 4.5f;
        }
        // a mesh's place, and what its floats leave out: kilometres from the map's origin they are half a millimetre
        // wide, and the dashboard, 60 cm from the driver's eye, shivered with it
        const auto mesh_place = [&b](int oi, XMFLOAT4X4& m, float lo[3]) {
            float m16[16];
            if (!oo_mesh_world_exact(b.oo, oi, m16, lo)) return false;
            std::memcpy(&m, m16, sizeof(m));
            if (b.susp_off != 0.f) {
                const double z = static_cast<double>(m._43) + lo[2] + b.susp_off;
                m._43 = static_cast<float>(z);
                lo[2] = static_cast<float>(z - static_cast<double>(m._43));
            }
            return true;
        };
        const int view_bit = view_inside ? 2 : 1;
        auto viewpoint_ok = [&](int vp) { return vp == 0 || (vp & view_bit) != 0; };
        if (b.oo) {
            for (std::size_t mi = 0; mi < lod->meshes.size(); ++mi) {
                const std::size_t chunk = b.chunks[mi];
                if (chunk == kNoChunk) continue;
                const int oi = mi < b.oo_mesh.size() ? b.oo_mesh[mi] : -1;
                XMMATRIX world = body;
                bool vis = viewpoint_ok(lod->meshes[mi].viewpoint);
                float lo[3]{};
                if (vis && oi >= 0) vis = oo_mesh_visible(b.oo, oi) != 0;
                if (!vis) { // (put in its place once it shows)
                    renderer.set_chunk_visible(chunk, false);
                    continue;
                }
                if (oi >= 0) {
                    XMFLOAT4X4 m{};
                    if (mesh_place(oi, m, lo)) world = XMLoadFloat4x4(&m);
                }
                renderer.set_chunk_world_matrix(chunk, store_world_transposed(world).data());
                renderer.set_chunk_world_lo(chunk, lo[0], lo[1], lo[2]);
                renderer.set_chunk_visible(chunk, vis);
                if (vis && oi >= 0 && lod->meshes[mi].smooth_skin) bus_skin(b, chunk, oi);
                if (vis && renderer.chunk_has_uv_vars(chunk))
                    renderer.apply_chunk_uv_vars(chunk, [&](const std::string& name) { return bus_var(b, name, 0.f); });
            }
            // the coupled sections (towed by openOMSI)
            for (std::size_t k = 0; k < b.sec_chunks.size(); ++k) {
                const std::size_t chunk = b.sec_chunks[k];
                const int oi = b.sec_oo[k];
                XMFLOAT4X4 m{};
                float lo[3]{};
                if (oi < 0 || (k < b.sec_viewpoint.size() && !viewpoint_ok(b.sec_viewpoint[k])) || oo_mesh_visible(b.oo, oi) == 0 ||
                    !mesh_place(oi, m, lo)) {
                    renderer.set_chunk_visible(chunk, false);
                    continue;
                }
                renderer.set_chunk_world_matrix(chunk, store_world_transposed(XMLoadFloat4x4(&m)).data());
                renderer.set_chunk_world_lo(chunk, lo[0], lo[1], lo[2]);
                renderer.set_chunk_visible(chunk, true);
                if (k < b.sec_skin.size() && b.sec_skin[k]) bus_skin(b, chunk, oi);
                if (renderer.chunk_has_uv_vars(chunk))
                    renderer.apply_chunk_uv_vars(chunk, [&](const std::string& name) { return bus_var(b, name, 0.f); });
            }
            return;
        }
        const auto mats = b.anim.matrices_dx_transposed();
        for (std::size_t mi = 0; mi < lod->meshes.size() && mi < mats.size(); ++mi) {
            const std::size_t chunk = b.chunks[mi];
            if (chunk == kNoChunk) continue;
            XMFLOAT4X4 stored{};
            std::memcpy(&stored, mats[mi].data(), sizeof(stored));
            XMMATRIX world = XMMatrixTranspose(XMLoadFloat4x4(&stored)) * body;
            if (b.shadow[mi]) {
                XMFLOAT4X4 wf{};
                XMStoreFloat4x4(&wf, world);
                world = XMMatrixTranslation(wf._41, wf._42, b.ground_z + 0.02f);
            }
            renderer.set_chunk_world_matrix(chunk, store_world_transposed(world).data());
        }
        // [visible]: a mesh shows when its script variable equals its default.
        for (std::size_t mi = 0; mi < lod->meshes.size(); ++mi) {
            const auto& mesh = lod->meshes[mi];
            if (b.chunks[mi] == kNoChunk) continue;
            bool vis = viewpoint_ok(mesh.viewpoint);
            if (vis && mesh.visible_var) {
                const int v = static_cast<int>(std::lround(bus_var(b, *mesh.visible_var, static_cast<float>(mesh.visible_default))));
                vis = v == mesh.visible_default;
            }
            renderer.set_chunk_visible(b.chunks[mi], vis);
            // [texcoordtransX/Y] and [alphascale] (rain on the glass, roller blinds) from the bus script.
            if (vis && renderer.chunk_has_uv_vars(b.chunks[mi]))
                renderer.apply_chunk_uv_vars(b.chunks[mi],
                                             [&](const std::string& name) { return bus_var(b, name, 0.f); });
        }
    };

    // Obstacles for the bus (openOMSI omsi-scene place.rs rules, AGPL-3.0): only [fixed] objects
    // (incl. [crashmode_pole]) are solid; [collision_mesh] as triangle boxes, else the [boundingbox];
    // no [surface], trees or editor helpers; boxes whose top stays under 0.3 m, flat or giant
    // ones, and big boxes a street runs through (bridges, halls) are no wall.
    std::vector<omsi::vehicle::Obb> bus_obstacles;
    std::unordered_map<std::int32_t, bool> bus_road_through; // object id -> a street crosses its box
    auto gather_bus_surfaces = [&](OmsiBusInst& b) {
        refresh_bus_cands(b.x, b.y);
        refresh_surface_index(); // (the ground cache follows surface_gen in ground_fn)
    };
    std::unordered_map<std::int32_t, std::pair<float, float>> bus_poles; // object id -> [crashmode_pole]
    // What of an object is there to be seen: the shapes of its meshes, once per object type. Nothing is run into where
    // nothing stands: neither the air of a [boundingbox] (under a lamp's arm, in a gate) nor an object whose mesh is not there.
    struct BusSeen {
        std::vector<std::shared_ptr<const omsi::vehicle::MeshShape>> shapes;
        bool any = false;   // a mesh of it is there
        bool sure = true;   // all of those could be read (not an .x)
    };
    auto bus_seen_of = [](const std::filesystem::path& file, const sco::SceneryObject& sco) -> const BusSeen& {
        static std::unordered_map<std::string, BusSeen> s_seen;
        auto [it, fresh] = s_seen.try_emplace(omsi::path_text(file));
        if (fresh) {
            std::error_code ec;
            for (const auto& m : sco.meshes) {
                const auto path = sco::resolve_sco_o3d(file.parent_path(), omsi::path_text(m.mesh_file));
                if (!std::filesystem::exists(path, ec)) continue;
                it->second.any = true;
                std::string ext = omsi::path_utf8(path.extension());
                for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (ext != ".o3d") {
                    it->second.sure = false;
                    continue;
                }
                if (auto shape = omsi::vehicle::load_collision_shape(path)) it->second.shapes.push_back(std::move(shape));
            }
        }
        return it->second;
    };
    // The sections coupled behind a bus, each as the box it stands in (articulated and double articulated ones).
    auto bus_rear_boxes = [](const OmsiBusInst& b) {
        std::vector<omsi::vehicle::Obb> out;
        for (int s = 0, n = b.oo ? oo_section_count(b.oo) : 0; s < n; ++s) {
            float m[16], bb[6];
            if (!oo_section_body(b.oo, s, m, bb)) continue;
            out.push_back(omsi::vehicle::Obb::from_box(bb, omsi::vehicle::Vec3d{m[12], m[13], m[14]}, std::atan2(m[4], m[5]) * 57.295779513082323));
        }
        return out;
    };
    auto gather_bus_obstacles = [&](const OmsiBusInst& b) {
        if (stream_lists_job) return; // (the objects are out with the worker: those found last still stand)
        bus_obstacles.clear();
        auto probes = bus_rear_boxes(b); // (and what stands beside its rear sections)
        for (auto& p : probes) p.half.x += 1.0, p.half.y += 1.0;
        const float bbb[6] = {b.doc.bbox_half_x * 2.f, b.doc.bbox_half_y * 2.f, b.doc.bbox_half_z * 2.f, b.doc.bbox_center_x,
                              b.doc.bbox_offset_y, b.doc.bbox_center_z};
        omsi::vehicle::Obb probe_box =
            omsi::vehicle::Obb::from_box(bbb, omsi::vehicle::Vec3d{b.x, b.y, b.z}, b.heading_deg);
        probe_box.half.x += 1.0;
        probe_box.half.y += 1.0;
        const double reach = probe_box.radius() + 40.0;
        refresh_bus_cands(b.x, b.y);
        for (const auto& cand : bus_obj_cands) {
            if (cand.idx >= edit_objects.size()) continue;
            const auto& o = edit_objects[cand.idx];
            if (o.id != cand.id) continue;
            if (std::fabs(o.position.x - b.x) > reach || std::fabs(o.position.y - b.y) > reach) continue;
            const auto* sco = cand.sco;
            if (!sco || !sco->fixed || sco->surface || sco->no_collision || sco->tree.valid ||
                sco->only_editor_mesh || sco->meshes.empty())
                continue;
            const float tz = sco::skip_terrain_add(*sco) ? 0.f : sample_terrain_editor_xy(o.position.x, o.position.y);
            const omsi::vehicle::Vec3d pos{o.position.x, o.position.y, o.position.z + tz};
            if (sco->crash_pole) bus_poles[o.id] = {sco->crash_pole_mass_t, sco->crash_pole_load_kn};
            const auto& seen = bus_seen_of(o.sco_path, *sco);
            if (!seen.any) continue;
            if (!sco->collision_mesh.empty()) {
                // (where its file is: looked up on the disk once per object type, not at every metre driven)
                static std::unordered_map<std::string, std::filesystem::path> s_mesh_path;
                auto [pit, fresh] = s_mesh_path.try_emplace(omsi::path_text(o.sco_path) + '|' + sco->collision_mesh);
                if (fresh) pit->second = sco::resolve_sco_o3d(o.sco_path.parent_path(), sco->collision_mesh);
                const auto& mesh_path = pit->second;
                if (auto shape = omsi::vehicle::load_collision_shape(mesh_path)) {
                    const omsi::vehicle::MeshObstacle mo(shape, pos, o.rotation_deg.x, o.id);
                    mo.parts_near(probe_box, bus_obstacles);
                    for (const auto& p : probes) mo.parts_near(p, bus_obstacles);
                }
                continue;
            }
            if (!sco->has_boundingbox) continue;
            const float bb[6] = {sco->bbox_w, sco->bbox_l, sco->bbox_h, sco->bbox_off_x, sco->bbox_off_y, sco->bbox_off_z};
            const float top = bb[5] + bb[2] * 0.5f;
            if (!(bb[2] > 0.4f && top > 0.3f && bb[0] < 400.f && bb[1] < 400.f && bb[0] > 0.05f && bb[1] > 0.05f))
                continue;
            auto ob = omsi::vehicle::Obb::from_box(bb, pos, o.rotation_deg.x);
            ob.id = o.id;
            if (bb[0] > 3.f || bb[1] > 3.f) {
                auto it = bus_road_through.find(o.id);
                if (it == bus_road_through.end()) {
                    bool through = false;
                    omsi::vehicle::Vec2d r, f;
                    ob.axes(r, f);
                    const double rad = ob.radius();
                    for (const auto& sp : edit_splines) {
                        if (through) break;
                        if (std::fabs(sp.position.x - ob.center.x) > rad + sp.length + 5.0 ||
                            std::fabs(sp.position.y - ob.center.y) > rad + sp.length + 5.0)
                            continue;
                        for (float t = 0.f; t <= sp.length && !through; t += 2.f) {
                            const auto w = spline::evaluate_spline(sp, t);
                            const omsi::vehicle::Vec2d d{w.x - ob.center.x, w.y - ob.center.y};
                            through = std::fabs(d.dot(r)) <= ob.half.x && std::fabs(d.dot(f)) <= ob.half.y &&
                                      w.z >= ob.z0 - 1.0 && w.z <= ob.z1 - 0.5;
                        }
                    }
                    it = bus_road_through.emplace(o.id, through).first;
                }
                if (it->second) continue;
            }
            if (!ob.overlaps_plan(probe_box) && std::none_of(probes.begin(), probes.end(), [&](const auto& p) { return ob.overlaps_plan(p); })) continue;
            if (seen.sure && (bb[0] > 1.f || bb[1] > 1.f)) { // (what stands there of it, not its whole box)
                for (const auto& shape : seen.shapes) {
                    const omsi::vehicle::MeshObstacle mo(shape, pos, o.rotation_deg.x, o.id);
                    mo.parts_near(probe_box, bus_obstacles);
                    for (const auto& p : probes) mo.parts_near(p, bus_obstacles);
                }
                continue;
            }
            bus_obstacles.push_back(ob);
        }
    };

    // The bus as new again: what its script and the crashes broke (Ctrl+Shift+R, or the buses window)
    auto bus_repair = [&](OmsiBusInst& b) {
        if (!b.oo) return;
        const int mended = oo_repair(b.oo);
        log::info("omsi bus: repaired, " + std::to_string(mended) + " things put back");
        panel.set_status(omsi::ui::i18n::tr_lit("Bus reparado."));
    };

    // Vista > Colisiones > Ver colisiones: every [fixed] object around the camera with the boxes the bus meets
    // (the [collision_mesh] slabs or the [boundingbox]), as a semi-transparent wireframe
    auto draw_collision_debug = [&]() {
        static const bool force_on = std::getenv("FEDITOR_SHOW_COLLISIONS") != nullptr; // (tests)
        if (!panel.imgui_state().show_collisions && !force_on) return;
        int pw = 1, ph = 1;
        glfwGetFramebufferSize(window, &pw, &ph);
        const float fw = static_cast<float>((std::max)(1, pw)), fh = static_cast<float>((std::max)(1, ph));
        float wvp[16]{};
        camera.build_world_view_proj(fw / fh, wvp);
        const ImGuiIO& io = ImGui::GetIO();
        const float sx_k = io.DisplaySize.x > 1.f ? io.DisplaySize.x / fw : 1.f;
        const float sy_k = io.DisplaySize.y > 1.f ? io.DisplaySize.y / fh : 1.f;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float cxm = camera.target_x, cym = camera.target_y;
        const float reach = (std::clamp)(camera.radius * 2.5f, 40.f, 160.f);
        std::vector<omsi::vehicle::Obb> boxes;
        std::vector<int> kinds; // 0 bbox, 1 collision mesh, 2 pole
        int drawn_objects = 0;
        for (const auto& o : edit_objects) {
            if (std::fabs(o.position.x - cxm) > reach || std::fabs(o.position.y - cym) > reach) continue;
            const auto* sco = sco::load_sco(o.sco_path);
            if (!sco || !sco->fixed || sco->surface || sco->no_collision || sco->tree.valid || sco->only_editor_mesh) continue;
            if (++drawn_objects > 600) break;
            const float tz = sco::skip_terrain_add(*sco) ? 0.f : sample_terrain_editor_xy(o.position.x, o.position.y);
            const omsi::vehicle::Vec3d pos{o.position.x, o.position.y, o.position.z + tz};
            if (!sco->collision_mesh.empty()) {
                const auto mesh_path = sco::resolve_sco_o3d(o.sco_path.parent_path(), sco->collision_mesh);
                if (auto shape = omsi::vehicle::load_collision_shape(mesh_path)) {
                    const omsi::vehicle::MeshObstacle mo(shape, pos, o.rotation_deg.x, o.id);
                    auto probe = mo.bounds;
                    probe.half.x += 1.0;
                    probe.half.y += 1.0;
                    const std::size_t n0 = boxes.size();
                    mo.parts_near(probe, boxes);
                    kinds.resize(boxes.size(), 1);
                    (void)n0;
                }
                continue;
            }
            if (!sco->has_boundingbox) continue;
            const float bb[6] = {sco->bbox_w, sco->bbox_l, sco->bbox_h, sco->bbox_off_x, sco->bbox_off_y, sco->bbox_off_z};
            auto ob = omsi::vehicle::Obb::from_box(bb, pos, o.rotation_deg.x);
            const auto& seen = bus_seen_of(o.sco_path, *sco);
            if (!seen.any) continue;
            if (seen.sure && (bb[0] > 1.f || bb[1] > 1.f)) {
                for (const auto& shape : seen.shapes) {
                    const omsi::vehicle::MeshObstacle mo(shape, pos, o.rotation_deg.x, o.id);
                    mo.parts_near(mo.bounds, boxes);
                }
                kinds.resize(boxes.size(), sco->crash_pole ? 2 : 0);
                continue;
            }
            boxes.push_back(ob);
            kinds.push_back(sco->crash_pole ? 2 : 0);
        }
        auto proj = [&](double x, double y, double z, ImVec2& out) {
            float sx = 0.f, sy = 0.f;
            if (!world_xy_to_screen(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), fw, fh, wvp, sx, sy))
                return false;
            out = ImVec2(sx * sx_k, sy * sy_k);
            return true;
        };
        if (force_on) {
            static int s_logn = 0;
            if (s_logn++ % 300 == 0)
                log::info("[colldbg] objects=" + std::to_string(drawn_objects) + " boxes=" + std::to_string(boxes.size()) +
                          " reach=" + std::to_string(reach) + " edit_objects=" + std::to_string(edit_objects.size()));
        }
        // the streets: what the wheels stand on, each [heightprofile] of the .sli along its curve (blue)
        std::size_t strips = 0;
        for (const auto& sp : edit_splines) {
            if (strips > 9000) break;
            if (sp.sli_path.empty() || std::fabs(sp.position.x - cxm) > reach + sp.length || std::fabs(sp.position.y - cym) > reach + sp.length) continue;
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor || def->ground_profiles.empty() || !(sp.length > 0.05f)) continue;
            const int n = (std::clamp)(static_cast<int>(std::ceil(sp.length / 3.f)), 1, 400);
            const auto near_it = [&](float t) {
                const auto w = spline::evaluate_spline(sp, t);
                return std::fabs(w.x - cxm) < reach && std::fabs(w.y - cym) < reach;
            };
            for (int i = 0; i < n; ++i) {
                const float t0 = sp.length * static_cast<float>(i) / static_cast<float>(n), t1 = sp.length * static_cast<float>(i + 1) / static_cast<float>(n);
                if (!near_it((t0 + t1) * 0.5f)) continue;
                for (const auto& hp : def->ground_profiles) {
                    const auto at = [&](float t, bool right, ImVec2& out) {
                        const auto w = spline::evaluate_spline(sp, t, right ? hp.right : hp.left, right ? hp.skew : hp.height);
                        return proj(w.x, w.y, w.z + 0.02, out);
                    };
                    ImVec2 q[4];
                    if (!at(t0, false, q[0]) || !at(t0, true, q[1]) || !at(t1, true, q[2]) || !at(t1, false, q[3])) continue;
                    ++strips;
                    dl->AddQuadFilled(q[0], q[1], q[2], q[3], IM_COL32(70, 130, 255, 40));
                    dl->AddLine(q[0], q[3], IM_COL32(90, 150, 255, 200), 1.f);
                    dl->AddLine(q[1], q[2], IM_COL32(90, 150, 255, 200), 1.f);
                    dl->AddLine(q[0], q[1], IM_COL32(90, 150, 255, 110), 1.f);
                }
            }
        }
        if (omsi_bus && omsi_bus->oo) { // the bus's own shape
            static std::vector<float> s_lines;
            s_lines.resize(6 * 4096);
            const std::size_t nl = oo_precise_lines(omsi_bus->oo, s_lines.data(), 4096);
            const float* const m = omsi_bus->oo_body;
            const auto put = [&](const float* p, ImVec2& out) {
                return proj(p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12], p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13],
                            p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14], out);
            };
            for (std::size_t i = 0; i < nl; ++i) {
                ImVec2 p, q;
                if (put(&s_lines[i * 6], p) && put(&s_lines[i * 6 + 3], q)) dl->AddLine(p, q, IM_COL32(90, 200, 255, 200), 1.f);
            }
        }
        const std::size_t cap = (std::min)(boxes.size(), static_cast<std::size_t>(6000));
        for (std::size_t i = 0; i < cap; ++i) {
            const auto& b = boxes[i];
            const auto cs = b.corners();
            if (cs.size() < 4) continue;
            ImVec2 lo[4], hi[4];
            bool ok = true;
            for (int k = 0; k < 4 && ok; ++k) ok = proj(cs[k].x, cs[k].y, b.z0, lo[k]) && proj(cs[k].x, cs[k].y, b.z1, hi[k]);
            if (!ok) continue;
            const int kd = i < kinds.size() ? kinds[i] : 0;
            const ImU32 line = kd == 1 ? IM_COL32(255, 160, 60, 170) : (kd == 2 ? IM_COL32(255, 70, 70, 190) : IM_COL32(90, 230, 120, 170));
            const ImU32 fill = kd == 1 ? IM_COL32(255, 160, 60, 28) : (kd == 2 ? IM_COL32(255, 70, 70, 34) : IM_COL32(90, 230, 120, 26));
            dl->AddQuadFilled(hi[0], hi[1], hi[2], hi[3], fill);
            for (int k = 0; k < 4; ++k) {
                dl->AddLine(lo[k], lo[(k + 1) % 4], line, 1.f);
                dl->AddLine(hi[k], hi[(k + 1) % 4], line, 1.f);
                dl->AddLine(lo[k], hi[k], line, 1.f);
            }
        }
    };

    // the views as OMSI / openOMSI have them, from the keys in Inputs/keyboard.cfg (view_set_driver F1,
    // view_set_passenger F2, view_set_outside F3, view_set_map F4, view_interiorcam_minus / plus the cab's
    // cameras, view_reset_direction / view_reset_all_directions look ahead again). Modes: 1 driver, 3 passenger,
    // 2 outside (orbits with the bus), 4 map (a free camera left above and behind the bus).
    auto bus_camera_keys = [&]() {
        using VA = omsi::inputs::ViewAction;
        bus_view_inputs.update(window);
        const int n_drv = omsi_bus ? static_cast<int>(omsi_bus->doc.driver_cameras.size()) : 0;
        const int n_pax = omsi_bus ? static_cast<int>(omsi_bus->doc.passenger_cameras.size()) : 0;
        const int before = bus_cam_mode;
        if (bus_view_inputs.pressed(VA::set_driver)) {
            bus_cam_mode = 1;
            bus_cam_need_snap = true;
        }
        if (bus_view_inputs.pressed(VA::set_passenger)) {
            bus_cam_mode = 3;
            bus_cam_need_snap = true;
        }
        if (bus_view_inputs.pressed(VA::set_outside)) {
            bus_cam_mode = 2;
            bus_cam_need_snap = true;
        }
        if (bus_view_inputs.pressed(VA::set_map)) {
            bus_cam_mode = 4;
            bus_cam_need_snap = true;
        }
        const bool inside = bus_cam_mode == 1 || bus_cam_mode == 3;
        if (inside && (bus_view_inputs.pressed(VA::interiorcam_plus) || bus_view_inputs.pressed(VA::interiorcam_minus))) {
            const int step = bus_view_inputs.pressed(VA::interiorcam_plus) ? 1 : -1;
            const int n = bus_cam_mode == 1 ? n_drv : n_pax;
            int& idx = bus_cam_mode == 1 ? bus_cam_driver_idx : bus_cam_pax_idx;
            if (n > 0) idx = ((idx + step) % n + n) % n;
            bus_cam_need_snap = true;
        }
        if (bus_view_inputs.pressed(VA::reset_direction)) bus_cam_need_snap = true; // look ahead again
        if (bus_view_inputs.pressed(VA::reset_all_directions)) {
            // and back to the standard camera ([set_camera_std]), not the first one in the list
            bus_cam_driver_idx = omsi_bus ? (std::max)(0, omsi_bus->doc.std_driver_camera_index) : 0;
            bus_cam_pax_idx = 0;
            bus_cam_need_snap = true;
        }
        if (before != bus_cam_mode || bus_cam_need_snap)
            log::info("omsi bus camera mode=" + std::to_string(bus_cam_mode) + " driver=" +
                      std::to_string(bus_cam_driver_idx) + "/" + std::to_string(n_drv) + " pax=" +
                      std::to_string(bus_cam_pax_idx) + "/" + std::to_string(n_pax));
    };
    // keys the view uses (Left / Right as the cab's cameras): they must not also steer
    auto bus_view_key_taken = [&](int glfw_key) {
        using VA = omsi::inputs::ViewAction;
        return (glfw_key == GLFW_KEY_LEFT && (bus_view_inputs.held(VA::interiorcam_minus) || bus_view_inputs.held(VA::interiorcam_plus))) ||
               (glfw_key == GLFW_KEY_RIGHT && (bus_view_inputs.held(VA::interiorcam_minus) || bus_view_inputs.held(VA::interiorcam_plus)));
    };

#include "mod_bus_dodge.inc.cpp"
#include "mod_bus_windows.inc.cpp"

    // Test autopilot (OMSI_TEST_AUTOPILOT=1): pure pursuit along the spline the bus was spawned on and
    // the splines chained to it (next_id / prev_id), 30 km/h, analog controls into openOMSI.
    struct BusAutopilot {
        bool on = false;
        int spline = -1;   // index into edit_splines
        bool forward = true;
        float lateral = 0.f, lateral_pending = 0.f; // lane offset from the spline's centre
        float t = 0.f, log_t = 0.f, dist = 0.f, err_max = 0.f, err_sum = 0.f;
        int err_n = 0, splines_done = 0;
        float last_x = 0.f, last_y = 0.f;
        // TTData track route (P / OMSI_TEST_TRACK): resolved entries as world polylines
        bool ai = false;                    // AI driving on the path network (P)
        int track = -1;                     // index into the track list, -1 = spline mode
        std::vector<std::array<float, 3>> route; // x, y, z every ~1 m
        std::vector<std::array<float, 2>> room;  // per route point: its road to the left and right (dodge_edges)
        std::size_t next_entry = 0;         // first entry not resolved yet (streamed later)
        std::size_t route_i = 0;            // nearest route point
        float resolve_t = 0.f;
        BusDodge dodge;                     // round the traffic (the AI driving too)
    } autopilot;
    // One track entry (spline lane or .sco path) as world points every ~1 m, oriented to start near
    // `from` (the end of the route so far) when the path can be driven both ways. `edges`: how far its road
    // reaches to each side of it (dodge_edges).
    auto track_entry_points = [&](const omsi::tt::TrackEntry& e, const std::array<float, 3>* from,
                                  std::vector<std::array<float, 3>>& out, std::array<float, 2>* edges = nullptr) -> bool {
        out.clear();
        if (edges) *edges = {1.75f, 1.75f}; // (over a crossing: about its own lane)
        for (const auto& sp : edit_splines) {
            if (sp.id != e.id) continue;
            const auto def = spline::load_sli_shared(sp.sli_path);
            float lat = 0.f, hgt = 0.f;
            int dir = 0;
            if (def && e.path_index >= 0 && static_cast<std::size_t>(e.path_index) < def->paths.size()) {
                const auto& pp = def->paths[static_cast<std::size_t>(e.path_index)];
                lat = pp.lateral;
                hgt = pp.height;
                dir = pp.direction;
            }
            const int n = (std::max)(2, static_cast<int>(sp.length) + 1);
            for (int i = 0; i < n; ++i) {
                const auto q = spline::evaluate_spline(sp, sp.length * static_cast<float>(i) / (n - 1), lat, hgt);
                out.push_back({q.x, q.y, q.z});
            }
            bool reverse = dir == 1;
            if (from && dir == 2) {
                const auto d2 = [&](const std::array<float, 3>& a) {
                    return (a[0] - (*from)[0]) * (a[0] - (*from)[0]) + (a[1] - (*from)[1]) * (a[1] - (*from)[1]);
                };
                reverse = d2(out.back()) < d2(out.front());
            }
            if (reverse) std::reverse(out.begin(), out.end());
            if (edges && def && e.path_index >= 0 && static_cast<std::size_t>(e.path_index) < def->paths.size()) {
                const auto& own = def->paths[static_cast<std::size_t>(e.path_index)];
                const std::size_t m = out.size() / 2;
                const float tx = out[m][0] - out[m - 1][0], ty = out[m][1] - out[m - 1][1], tn = (std::max)(std::hypot(tx, ty), 1e-3f);
                const auto at = [&](const auto& pp) { return spline::evaluate_spline(sp, sp.length * 0.5f, pp.lateral, pp.height); };
                const auto p0 = at(own);
                std::vector<DodgeLane> beside;
                for (const auto& pp : def->paths) {
                    if (&pp == &own || pp.typ != 0) continue;
                    const auto q = at(pp);
                    beside.push_back(DodgeLane{((q.x - p0.x) * ty - (q.y - p0.y) * tx) / tn, (pp.width > 0.1f ? pp.width : 3.f) * 0.5f,
                                               own.direction != 2 && pp.direction == own.direction});
                }
                *edges = dodge_edges((own.width > 0.1f ? own.width : 3.f) * 0.5f, beside);
            }
            return true;
        }
        // (by the index: going through every object for each departure not near held the picture up)
        ensure_edit_obj_index();
        if (const auto oit = edit_obj_by_id.find(e.id); oit != edit_obj_by_id.end() && oit->second) {
            const map::MapObjectInst& ob = *oit->second;
            const auto sco = sco::load_sco(ob.sco_path);
            if (!sco || e.path_index < 0 || static_cast<std::size_t>(e.path_index) >= sco->paths.size()) return false;
            const auto& path = sco->paths[static_cast<std::size_t>(e.path_index)];
            map::SplineInst mini = sco::sco_path_to_spline_inst(path);
            float plen = std::abs(path.length);
            if (std::abs(path.radius) > 0.001f && plen > 0.001f && plen <= 360.f && plen / std::abs(path.radius) > 3.2f)
                plen = std::abs(path.radius) * plen * (3.14159265f / 180.f);
            mini.length = (std::max)(0.05f, plen);
            const bool abs_z = sco::skip_terrain_add(*sco);
            const float th = terrain_add(abs_z, ob.position.x, ob.position.y, ob.position.z, sco_ground_layer(ob, *sco));
            const XMMATRIX world_m = sco_world_matrix(ob, nullptr, th, 0.f, 0.f);
            const int n = (std::max)(2, static_cast<int>(mini.length) + 1);
            for (int i = 0; i < n; ++i) {
                const auto q = spline::evaluate_spline(mini, mini.length * static_cast<float>(i) / (n - 1));
                XMFLOAT3 w{};
                XMStoreFloat3(&w, xform_point(world_m, q.x, q.y, q.z));
                out.push_back({w.x, w.y, w.z});
            }
            bool reverse = path.direction == 1;
            if (from && path.direction == 2) {
                const auto d2 = [&](const std::array<float, 3>& a) {
                    return (a[0] - (*from)[0]) * (a[0] - (*from)[0]) + (a[1] - (*from)[1]) * (a[1] - (*from)[1]);
                };
                reverse = d2(out.back()) < d2(out.front());
            }
            if (reverse) std::reverse(out.begin(), out.end());
            return true;
        }
        return false; // owner not loaded (yet)
    };
    // Resolve the track's entries from next_entry on, as far as the loaded map goes.
    auto extend_route = [&]() {
        auto& ap = autopilot;
        const auto& tracks = omsi::tt::global_tt_man().data.tracks;
        if (ap.track < 0 || static_cast<std::size_t>(ap.track) >= tracks.size()) return;
        const auto& tr = tracks[static_cast<std::size_t>(ap.track)];
        std::vector<std::array<float, 3>> pts;
        std::array<float, 2> edges{};
        while (ap.next_entry < tr.entries.size()) {
            const std::array<float, 3>* from = ap.route.empty() ? nullptr : &ap.route.back();
            if (!track_entry_points(tr.entries[ap.next_entry], from, pts, &edges)) break;
            ap.route.insert(ap.route.end(), pts.begin(), pts.end());
            ap.room.insert(ap.room.end(), pts.size(), edges);
            ++ap.next_entry;
        }
    };
    // The track running under (x, y): its index and the entry it is on, or -1.
    // (the timetable still being read: -1 too, nothing waits for it here)
    auto track_under = [&](float x, float y, std::size_t& entry_out) -> int {
        omsi::tt::global_tt_man().ensure_loaded(cfg.global.root);
        if (!omsi::tt::global_tt_man().loaded) return -1;
        const auto& tracks = omsi::tt::global_tt_man().data.tracks;
        int best = -1;
        float best_d = 6.f;
        std::vector<std::array<float, 3>> pts;
        std::unordered_set<std::string> used; // tracks a trip runs on: bus routes
        for (const auto& trp : omsi::tt::global_tt_man().data.trips) {
            std::string n = trp.track_name;
            for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            used.insert(n);
        }
        for (std::size_t t = 0; t < tracks.size(); ++t) {
            std::string tn = tracks[t].name;
            for (auto& c : tn) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (!used.empty() && !used.count(tn)) continue;
            for (std::size_t k = 0; k < tracks[t].entries.size(); ++k) {
                if (!track_entry_points(tracks[t].entries[k], nullptr, pts)) continue;
                for (const auto& q : pts) {
                    const float d = std::hypot(q[0] - x, q[1] - y);
                    if (d < best_d) {
                        best_d = d;
                        best = static_cast<int>(t);
                        entry_out = k;
                    }
                }
            }
        }
        return best;
    };
    std::function<void(OmsiBusInst&, float, const OoStatus&, float&)> ai_step_fn; // set below (AI driving)
    auto spline_index_by_id = [&](std::int32_t id) -> int {
        if (id == 0) return -1;
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (edit_splines[i].id == id) return static_cast<int>(i);
        return -1;
    };
    auto run_autopilot = [&](OmsiBusInst& b, float dt) {
        auto& ap = autopilot;
        if (!ap.on) {
            (void)dodge_let_go(b.oo, dt);
            return;
        }
        if (!ap.ai && ap.track < 0 && (ap.spline < 0 || ap.spline >= static_cast<int>(edit_splines.size()))) return;
        OoStatus st{};
        oo_status(b.oo, &st);
        ap.t += dt;
        if (st.autostart_running || !st.engine_running || ap.t < 12.f) {
            oo_set_analog(b.oo, 0, 0.f, 0.f, 0.f); // the auto-start has the pedals
            ap.last_x = b.x;
            ap.last_y = b.y;
            return;
        }
        if (ap.ai) {
            if (ai_step_fn) ai_step_fn(b, dt, st, ap.log_t);
            return;
        }
        if (ap.track >= 0) {
            ap.resolve_t += dt;
            if (ap.resolve_t > 1.f) {
                ap.resolve_t = 0.f;
                extend_route();
            }
            const auto& tracks = omsi::tt::global_tt_man().data.tracks;
            if (static_cast<std::size_t>(ap.track) >= tracks.size()) { // (the timetable was read again without it)
                ap = BusAutopilot{};
                oo_set_analog(b.oo, 0, 0.f, 0.f, 0.f);
                return;
            }
            if (ap.route.size() < 2) {
                oo_set_analog(b.oo, 1, 0.f, 1.f, 0.f);
                return;
            }
            // nearest point ahead of the last one (the route may cross itself)
            float best_d = 1e9f;
            const std::size_t i0 = ap.route_i, i1 = (std::min)(ap.route.size(), ap.route_i + 60);
            for (std::size_t i = i0; i < i1; ++i) {
                const float d = std::hypot(ap.route[i][0] - b.x, ap.route[i][1] - b.y);
                if (d < best_d) {
                    best_d = d;
                    ap.route_i = i;
                }
            }
            const float v = (std::max)(st.speed_kmh / 3.6f, 0.f);
            const float usual = (std::max)(7.f, v * 1.3f);
            // round the AI traffic on the way ahead, else up to it at a braking distance
            const DodgeWay way{ap.route, ap.room};
            const DodgeOrder od = bus_dodge(b, ap.dodge, way, ap.route_i, st.speed_kmh / 3.6f, dt, usual, false);
            std::size_t ti = ap.route_i;
            float aim_x = 0.f, aim_y = 0.f;
            dodge_aim(way, b.doc.bbox_half_x, ap.route_i, od.off, od.look > 0.f ? od.look : usual, ti, aim_x, aim_y);
            const bool at_end = ti + 1 >= ap.route.size() && ap.next_entry >= tracks[static_cast<std::size_t>(ap.track)].entries.size();
            const float h = b.heading_deg * 3.14159265f / 180.f;
            const float dx = aim_x - b.x, dy = aim_y - b.y;
            const float fwd = dx * std::sin(h) + dy * std::cos(h), right = dx * std::cos(h) - dy * std::sin(h);
            const float alpha = std::atan2(right, fwd);
            const float dist_t = (std::max)(std::sqrt(dx * dx + dy * dy), 1.f);
            const float steer = od.gear < 0 ? 0.f : std::clamp(2.f * std::sin(alpha) / dist_t / (std::max)(oo_inv_min_turn_radius(b.oo), 0.01f), -1.f, 1.f);
            // slower into bends: the curvature of the route ahead
            float target_kmh = std::fabs(steer) > 0.5f ? 15.f : (std::fabs(steer) > 0.2f ? 22.f : 35.f);
            if (at_end) target_kmh = (std::min)(target_kmh, dist_t * 2.f);
            if (od.traffic) target_kmh = (std::min)(target_kmh, od.vmax);
            const bool held = od.gear == 0 || (od.traffic && od.vmax < 1.f);
            const float e = target_kmh - st.speed_kmh;
            float thr = (at_end && dist_t < 4.f) || held ? 0.f : std::clamp(e * 0.08f, 0.f, 0.8f);
            float brk = (at_end && dist_t < 4.f) || held ? 0.6f : (e < -4.f ? std::clamp(-e * 0.06f, 0.f, 0.6f) : (target_kmh < 1.f ? 0.4f : 0.f));
            if (od.traffic && e < -1.5f) brk = (std::max)(brk, std::clamp(-e * 0.1f, 0.f, 0.8f)); // (for somebody: in time)
            if (od.gear < 0) dodge_back_pedals(od.vmax, st.speed_kmh, thr, brk);
            oo_set_analog(b.oo, 1, thr, brk, steer);
            ap.dist += std::hypot(b.x - ap.last_x, b.y - ap.last_y);
            ap.last_x = b.x;
            ap.last_y = b.y;
            ap.err_max = (std::max)(ap.err_max, best_d);
            ap.err_sum += best_d;
            ++ap.err_n;
            ap.log_t += dt;
            if (ap.log_t >= 2.f) {
                ap.log_t = 0.f;
                log::info("track drive '" + tracks[static_cast<std::size_t>(ap.track)].name + "': v=" + std::to_string(st.speed_kmh) +
                          " km/h dist=" + std::to_string(ap.dist) + " m off_path=" + std::to_string(best_d) + " m (mean " +
                          std::to_string(ap.err_sum / (std::max)(ap.err_n, 1)) + ") entry " + std::to_string(ap.next_entry) + "/" +
                          std::to_string(tracks[static_cast<std::size_t>(ap.track)].entries.size()) + " route " +
                          std::to_string(ap.route_i) + "/" + std::to_string(ap.route.size()) + " steer=" + std::to_string(steer) +
                          " rpm=" + std::to_string(st.engine_rpm) +
                          (od.traffic ? " traffic: at most " + std::to_string(od.vmax) + " km/h, " + std::to_string(od.off) + " m beside, gear " +
                                            std::to_string(od.gear) + ", stood " + std::to_string(ap.dodge.wait) + " s"
                                      : ""));
            }
            return;
        }
        const auto* sp = &edit_splines[static_cast<std::size_t>(ap.spline)];
        float along = 0.f, lat = 0.f;
        if (!spline::world_xy_to_spline_local(*sp, b.x, b.y, along, lat)) along = ap.forward ? 0.f : sp->length;
        const float v = (std::max)(st.speed_kmh / 3.6f, 0.f);
        const float look = (std::max)(7.f, v * 1.3f);
        float tgt_along = ap.forward ? along + look : along - look;
        // past the end of this spline: go on to the chained one
        if (tgt_along > sp->length || tgt_along < 0.f) {
            const auto& cur = *sp;
            const int nx = spline_index_by_id(ap.forward ? cur.next_id : cur.prev_id);
            const float over = ap.forward ? tgt_along - cur.length : -tgt_along;
            if (nx >= 0 && (ap.forward ? along > cur.length - 1.f : along < 1.f)) {
                const auto& nsp = edit_splines[static_cast<std::size_t>(nx)];
                ap.forward = nsp.prev_id == cur.id || nsp.next_id != cur.id;
                ap.spline = nx;
                ++ap.splines_done;
                log::info("autopilot: on spline id " + std::to_string(nsp.id) + (ap.forward ? " forward" : " reversed"));
                sp = &nsp;
                tgt_along = ap.forward ? over : nsp.length - over;
            } else {
                tgt_along = std::clamp(tgt_along, 0.f, cur.length);
            }
        }
        const auto tp = spline::evaluate_spline(*sp, std::clamp(tgt_along, 0.f, sp->length), ap.forward ? ap.lateral : -ap.lateral);
        const float h = b.heading_deg * 3.14159265f / 180.f;
        const float dx = tp.x - b.x, dy = tp.y - b.y;
        const float fwd = dx * std::sin(h) + dy * std::cos(h);
        const float right = dx * std::cos(h) - dy * std::sin(h);
        const float alpha = std::atan2(right, fwd);
        const float dist_t = (std::max)(std::sqrt(dx * dx + dy * dy), 1.f);
        const float kappa = 2.f * std::sin(alpha) / dist_t;
        const float steer = std::clamp(kappa / (std::max)(oo_inv_min_turn_radius(b.oo), 0.01f), -1.f, 1.f);
        const float target_kmh = std::fabs(steer) > 0.5f ? 15.f : 30.f;
        const float e = target_kmh - st.speed_kmh;
        const float thr = std::clamp(e * 0.08f, 0.f, 1.f);
        const float brk = e < -4.f ? std::clamp(-e * 0.06f, 0.f, 0.6f) : 0.f;
        oo_set_analog(b.oo, 1, thr, brk, steer);
        ap.dist += std::hypot(b.x - ap.last_x, b.y - ap.last_y);
        ap.last_x = b.x;
        ap.last_y = b.y;
        const float err = std::fabs(lat - (ap.forward ? ap.lateral : -ap.lateral));
        ap.err_max = (std::max)(ap.err_max, err);
        ap.err_sum += err;
        ++ap.err_n;
        ap.log_t += dt;
        if (ap.log_t >= 2.f) {
            ap.log_t = 0.f;
            log::info("autopilot: v=" + std::to_string(st.speed_kmh) + " km/h dist=" + std::to_string(ap.dist) +
                      " m off_centre=" + std::to_string(err) + " m (max " + std::to_string(ap.err_max) + ", mean " +
                      std::to_string(ap.err_sum / (std::max)(ap.err_n, 1)) + ") steer=" + std::to_string(steer) +
                      " thr=" + std::to_string(thr) + " brk=" + std::to_string(brk) + " splines=" +
                      std::to_string(ap.splines_done) + " rpm=" + std::to_string(st.engine_rpm) +
                      " voices=" + std::to_string(st.voices));
        }
    };


    // ---- AI driving on the map's path network (OMSI / openOMSI AI traffic paths) ----------------
    // Vehicle paths ([path] typ 0) of the roads (spline lanes) and of the scenery objects (crossings),
    // linked where one ends and the next starts; the bus picks its way like an AI car, keeps the
    // paths' speed limits, slows into bends and stops at the line of a red / yellow traffic light
    // ([use_traffic_light] on a path -> the object's [trafficlights] group phase).
    struct AiPath {
        std::int32_t owner = 0;
        bool from_object = false;
        int path_index = 0;
        int dir = 0; // 0 forward only, 1 backward only, 2 both ways
        std::vector<std::array<float, 3>> pts; // the path's own order, ~1 m apart
        std::int32_t light_obj = -1;
        int light_idx = -1;
        float speed_limit = 0.f; // km/h from [pathrule] speedlimit, 0 = none
        // (for the AI traffic's lanes, as openOMSI's own map loader sets them: the junction rules need the turn -
        //  a left turn waits for the oncoming traffic - and the lanes of one spline their offsets to be neighbours)
        int turn = 0;          // object path blinker: 0 none, 1 left, 2 right
        float width = 3.f;
        float offset = 0.f;    // spline path lateral
        bool crossing_problem = false;
        bool walk = false; // a pavement ([path] typ 1): only in a build that asks for them (ai_build_walks)
        bool rail = false; // a track ([path] typ 2): likewise
    };
    struct AiLane {
        int path = -1;
        bool rev = false;
    };
    struct AiNet {
        std::vector<AiPath> paths;
        std::unordered_map<std::int64_t, std::vector<AiLane>> starts; // 2 m grid of lane start points
        float cx = 1e9f, cy = 1e9f;
        std::size_t n_obj = 0, n_spl = 0;
    } ai_net;
    // computed vehicle paths per owner ((id << 1) | from_object): roads and crossings don't move while
    // driving, so a rebuild only computes owners it has not seen (it took up to 426 ms each time)
    std::unordered_map<std::int64_t, std::vector<AiPath>> ai_path_cache;
    std::size_t ai_cache_objects = 0, ai_cache_splines = 0;
    const auto ai_cell = [](float x, float y) {
        return (static_cast<std::int64_t>(static_cast<int>(std::floor(x / 2.f))) << 32) ^
               static_cast<std::uint32_t>(static_cast<int>(std::floor(y / 2.f)));
    };
    const auto lane_pt = [&](const AiLane& l, bool start) -> const std::array<float, 3>& {
        const auto& pts = ai_net.paths[static_cast<std::size_t>(l.path)].pts;
        return (start != l.rev) ? pts.front() : pts.back();
    };
    const auto rule_speed = [](const std::vector<map::PathRuleEntry>& rules, int path_index) {
        float v = 0.f;
        for (const auto& r : rules)
            if (r.path_index == path_index && !r.kill && r.keyword.size() == 10 &&
                std::equal(r.keyword.begin(), r.keyword.end(), "speedlimit",
                           [](char a, char c) { return std::tolower(static_cast<unsigned char>(a)) == c; }))
                v = r.value;
        return v;
    };
    // fingerprints of a road / crossing as its lanes see it (geometry, .sli / .sco and its rewrites, rules): the
    // path cache and the AI traffic's live network both tell an edited owner by them
    auto ai_fp_mix = [](std::uint64_t& h, const void* p, std::size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    };
    auto ai_fp_rules = [&](std::uint64_t& h, const std::vector<map::PathRuleEntry>& rules) {
        for (const auto& r : rules) {
            ai_fp_mix(h, r.keyword.data(), r.keyword.size());
            ai_fp_mix(h, &r.value, sizeof(r.value));
            ai_fp_mix(h, &r.extra, sizeof(r.extra));
            ai_fp_mix(h, &r.path_index, sizeof(r.path_index));
            ai_fp_mix(h, &r.kill, sizeof(r.kill));
        }
    };
    auto ai_fp_spline = [&](const map::SplineInst& s) {
        std::uint64_t h = 1469598103934665603ull;
        const auto& p = s.sli_path.native();
        ai_fp_mix(h, p.data(), p.size() * sizeof(wchar_t));
        ai_fp_mix(h, &s.next_id, sizeof(s.next_id));
        ai_fp_mix(h, &s.prev_id, sizeof(s.prev_id));
        ai_fp_mix(h, &s.position, sizeof(s.position));
        const float f[] = {s.heading_deg, s.length, s.radius, s.start_grad, s.end_grad, s.delta_height,
                           s.cant_start, s.cant_end, s.skew_start, s.skew_end};
        ai_fp_mix(h, f, sizeof(f));
        const bool b[] = {s.is_spline_h, s.use_delta_height, s.mirror};
        ai_fp_mix(h, b, sizeof(b));
        ai_fp_rules(h, s.path_rules);
        return h;
    };
    auto ai_fp_object = [&](const map::MapObjectInst& o) {
        std::uint64_t h = 1469598103934665603ull;
        const auto& p = o.sco_path.native();
        ai_fp_mix(h, p.data(), p.size() * sizeof(wchar_t));
        ai_fp_mix(h, &o.position, sizeof(o.position));
        ai_fp_mix(h, &o.rotation_deg, sizeof(o.rotation_deg));
        // (the same .sco rewritten - a junction regenerated or saved over, its paths edited: new lanes too)
        const std::uint32_t gen = sco::sco_file_generation(o.sco_path);
        ai_fp_mix(h, &gen, sizeof(gen));
        ai_fp_rules(h, o.path_rules);
        return h;
    };
    std::unordered_map<std::int64_t, std::uint64_t> ai_path_cache_fp; // owner -> fingerprint its cached paths had
    bool ai_build_quiet = false; // (the AI traffic's lane feed calls it every few seconds: no log line)
    // owners (as the cache's keys) left out: the AI traffic's lane feed has handed theirs over already
    const std::unordered_set<std::int64_t>* ai_build_skip = nullptr;
    // How much new it may work out in one go (0: all of it), and whether something was left for the next: 1 for an
    // object looked up, more for the paths of a road or a crossing. A new part of a town took it 10-30 ms.
    std::size_t ai_build_most = 0;
    bool ai_build_more = false;
    // Objects without a path for vehicles - most: houses, trees, signs -, by id with their .sco. Their fingerprints alone
    // were most of a build, every one of them again each time.
    std::unordered_map<std::int32_t, std::uint64_t> ai_no_paths;
    std::uint64_t ai_no_paths_ver = 0; // (a .sco written meanwhile: looked up again)
    const auto ai_path_hash = [](const std::filesystem::path& path) {
        const auto& s = path.native();
        const auto* b = reinterpret_cast<const unsigned char*>(s.data());
        const std::size_t n = s.size() * sizeof(wchar_t);
        std::uint64_t h = 1469598103934665603ull ^ n;
        for (std::size_t i = 0; i < n; i += 8) {
            std::uint64_t w = 0;
            std::memcpy(&w, b + i, (std::min)(n - i, std::size_t{8}));
            h = (h ^ w) * 0x9E3779B97F4A7C15ull;
            h ^= h >> 32;
        }
        return h;
    };
    // The pavements too: for the AI traffic's network, where the pedestrians walk (mod_people). A driver never sees them.
    bool ai_build_walks = false, ai_build_rails = false; // (rails: the tracks as well, for the map of who drives a train)
    const auto ai_take_paths = [&](const std::vector<AiPath>& known) {
        for (const auto& p : known)
            if ((!p.walk && (!p.rail || ai_build_rails)) || ai_build_walks) ai_net.paths.push_back(p);
    };
    const auto ai_keep_paths = [&](std::int64_t ck, std::size_t first_new) { // the owner's new ones into the cache
        const auto from = ai_net.paths.begin() + static_cast<std::ptrdiff_t>(first_new);
        ai_path_cache[ck].assign(from, ai_net.paths.end());
        if (!ai_build_walks) ai_net.paths.erase(std::remove_if(from, ai_net.paths.end(), [&](const AiPath& p) { return p.walk || (p.rail && !ai_build_rails); }), ai_net.paths.end());
    };
    auto ai_build = [&](float cx, float cy) {
        AiNet old = std::move(ai_net);
        ai_net = AiNet{};
        ai_net.cx = cx;
        ai_net.cy = cy;
        ai_net.n_obj = edit_objects.size();
        ai_net.n_spl = edit_splines.size();
        constexpr float kReach = 450.f;
        std::size_t work = 0;
        ai_build_more = false;
        const auto full = [&] { // (true: this one is for the next build)
            if (ai_build_most == 0 || work < ai_build_most) return false;
            ai_build_more = true;
            return true;
        };
        if (const std::uint64_t v = sco::sco_cache_version(); v != ai_no_paths_ver || ai_no_paths.size() > 400000) {
            ai_no_paths_ver = v;
            ai_no_paths.clear();
        }
        if (ai_path_cache.size() > 20000) {
            ai_path_cache.clear();
            ai_path_cache_fp.clear();
        }
        // (a cached owner edited since - moved, another .sli, its .sli / .sco saved over - is computed again: the
        //  old paths, read back from here, gave the traffic lanes that no longer met the road around them)
        auto cache_ok = [&](std::int64_t ck, std::uint64_t fp) {
            const auto fit = ai_path_cache_fp.find(ck);
            if (fit != ai_path_cache_fp.end() && fit->second == fp) return true;
            ai_path_cache.erase(ck);
            ai_path_cache_fp[ck] = fp;
            return false;
        };
        for (const auto& sp : edit_splines) {
            if (std::hypot(sp.position.x - cx, sp.position.y - cy) > kReach + sp.length) continue;
            const std::int64_t ck = static_cast<std::int64_t>(sp.id) << 1;
            if (ai_build_skip && ai_build_skip->count(ck)) continue;
            if (!cache_ok(ck, ai_fp_spline(sp))) {
            } else if (const auto cit = ai_path_cache.find(ck); cit != ai_path_cache.end()) {
                ai_take_paths(cit->second);
                continue;
            }
            if (full()) continue;
            work += 25;
            const std::size_t first_new = ai_net.paths.size();
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor) {
                ai_path_cache[ck] = {};
                continue;
            }
            for (std::size_t pi = 0; pi < def->paths.size(); ++pi) {
                const auto& pth = def->paths[pi];
                if (pth.typ < 0 || pth.typ > 2) continue;
                AiPath ap;
                ap.walk = pth.typ == 1;
                ap.rail = pth.typ == 2;
                ap.owner = sp.id;
                ap.path_index = static_cast<int>(pi);
                ap.dir = pth.direction;
                // (a mirrored spline's forward path runs backwards and the other way round - OMSI / openOMSI
                //  lanes.rs; the traffic drove the wrong way down every mirrored one-way carriageway)
                if (sp.mirror && ap.dir != 2) ap.dir = ap.dir == 1 ? 0 : 1;
                ap.speed_limit = rule_speed(sp.path_rules, static_cast<int>(pi));
                ap.width = pth.width > 0.1f ? pth.width : 3.f;
                ap.offset = sp.mirror ? -pth.lateral : pth.lateral;
                const int n = (std::max)(2, static_cast<int>(sp.length) + 1);
                for (int i = 0; i < n; ++i) {
                    const auto q = spline::evaluate_spline(sp, sp.length * static_cast<float>(i) / (n - 1), pth.lateral, pth.height);
                    ap.pts.push_back({q.x, q.y, q.z});
                }
                ai_net.paths.push_back(std::move(ap));
            }
            ai_keep_paths(ck, first_new);
        }
        for (const auto& ob : edit_objects) {
            if (std::hypot(ob.position.x - cx, ob.position.y - cy) > kReach) continue;
            const std::int64_t ck = (static_cast<std::int64_t>(ob.id) << 1) | 1;
            const std::uint64_t path_h = ai_path_hash(ob.sco_path);
            if (const auto nit = ai_no_paths.find(ob.id); nit != ai_no_paths.end() && nit->second == path_h) continue;
            if (ai_build_skip && ai_build_skip->count(ck)) continue;
            if (!cache_ok(ck, ai_fp_object(ob))) {
            } else if (const auto cit = ai_path_cache.find(ck); cit != ai_path_cache.end()) {
                ai_take_paths(cit->second);
                continue;
            }
            if (full()) continue;
            ++work;
            const std::size_t first_new = ai_net.paths.size();
            const auto sco = sco::load_sco(ob.sco_path);
            if (!sco || sco->paths.empty()) {
                if (sco && !ai_old_way) {
                    ai_no_paths[ob.id] = path_h;
                    ai_path_cache_fp.erase(ck);
                } else {
                    ai_path_cache[ck] = {};
                }
                continue;
            }
            work += 50;
            const bool abs_z = sco::skip_terrain_add(*sco);
            const float th = terrain_add(abs_z, ob.position.x, ob.position.y, ob.position.z, sco_ground_layer(ob, *sco));
            const XMMATRIX world_m = sco_world_matrix(ob, nullptr, th, 0.f, 0.f);
            for (std::size_t pi = 0; pi < sco->paths.size(); ++pi) {
                const auto& path = sco->paths[pi];
                if (path.type < 0 || path.type > 2) continue;
                map::SplineInst mini = sco::sco_path_to_spline_inst(path);
                float plen = std::abs(path.length);
                if (std::abs(path.radius) > 0.001f && plen > 0.001f && plen <= 360.f && plen / std::abs(path.radius) > 3.2f)
                    plen = std::abs(path.radius) * plen * (3.14159265f / 180.f);
                mini.length = (std::max)(0.05f, plen);
                AiPath ap;
                ap.walk = path.type == 1;
                ap.rail = path.type == 2;
                ap.owner = ob.id;
                ap.from_object = true;
                ap.path_index = static_cast<int>(pi);
                ap.dir = path.direction;
                ap.speed_limit = rule_speed(ob.path_rules, static_cast<int>(pi));
                ap.turn = path.blinker == 2 ? 1 : (path.blinker == 3 ? 2 : 0); // (openOMSI lanes.rs: 2 left, 3 right)
                ap.width = path.width > 0.1f ? path.width : 3.f;
                ap.crossing_problem = path.crossing_problem;
                if (path.has_use_traffic_light && path.use_traffic_light >= 0) {
                    ap.light_obj = ob.id;
                    ap.light_idx = path.use_traffic_light;
                    if (scenery_scripts.traffic_light_phase(ob.id, 0) < 0 && ob.varparent_id != 0)
                        ap.light_obj = ob.varparent_id;
                }
                const int n = (std::max)(2, static_cast<int>(mini.length) + 1);
                for (int i = 0; i < n; ++i) {
                    const auto q = spline::evaluate_spline(mini, mini.length * static_cast<float>(i) / (n - 1));
                    XMFLOAT3 w{};
                    XMStoreFloat3(&w, xform_point(world_m, q.x, q.y, q.z));
                    ap.pts.push_back({w.x, w.y, w.z});
                }
                ai_net.paths.push_back(std::move(ap));
            }
            ai_keep_paths(ck, first_new);
        }
        if (ai_net.paths.empty() && !old.paths.empty()) {
            ai_net = std::move(old); // the map is swapping its lists while it streams: keep what we had
            ai_net.n_obj = edit_objects.size();
            ai_net.n_spl = edit_splines.size();
            return;
        }
        int lanes = 0, lights = 0, lights_live = 0;
        for (std::size_t i = 0; i < ai_net.paths.size(); ++i) {
            const auto& ap = ai_net.paths[i];
            if (ap.light_obj >= 0) {
                ++lights;
                if (scenery_scripts.traffic_light_phase(ap.light_obj, ap.light_idx) >= 0) ++lights_live;
            }
            for (const bool rev : {false, true}) {
                if ((ap.dir == 0 && rev) || (ap.dir == 1 && !rev)) continue;
                const AiLane l{static_cast<int>(i), rev};
                const auto& st = lane_pt(l, true);
                ai_net.starts[ai_cell(st[0], st[1])].push_back(l);
                ++lanes;
            }
        }
        if (!ai_build_quiet)
        log::info("ai paths: " + std::to_string(ai_net.paths.size()) + " vehicle paths, " + std::to_string(lanes) +
                  " lanes, " + std::to_string(lights) + " with traffic lights (" + std::to_string(lights_live) +
                  " running) around (" + std::to_string(cx) + "," +
                  std::to_string(cy) + ")");
    };
    // A train's tracks for 450 m round it: again each 150 m it goes, and when the map has more or less on it.
    struct TracksFed {
        const void* of = nullptr;
        float x = 1e9f, y = 1e9f;
        std::size_t n_obj = 0, n_spl = 0;
        double t = -1e9;
    } tracks_fed;
    auto bus_tracks_feed = [&](OmsiBusInst& b) {
        if (!b.oo || oo_is_rail(b.oo) == 0) return;
        const double now = glfwGetTime();
        const bool moved = tracks_fed.of != b.oo || std::hypot(tracks_fed.x - b.x, tracks_fed.y - b.y) > 150.f;
        if (!moved && ((tracks_fed.n_obj == edit_objects.size() && tracks_fed.n_spl == edit_splines.size()) || now - tracks_fed.t < 1.5)) return;
        AiNet keep = std::move(ai_net);
        ai_net = AiNet{};
        ai_build_quiet = ai_build_walks = true;
        ai_build(b.x, b.y);
        ai_build_quiet = ai_build_walks = false;
        std::vector<std::int64_t> ids;
        std::vector<float> pts;
        for (const auto& p : ai_net.paths) {
            if (!p.rail || p.pts.size() < 2) continue;
            ids.insert(ids.end(), {static_cast<std::int64_t>(p.owner), static_cast<std::int64_t>(p.path_index), static_cast<std::int64_t>(p.pts.size())});
            for (const auto& q : p.pts) pts.insert(pts.end(), q.begin(), q.end());
        }
        ai_net = std::move(keep);
        tracks_fed = {b.oo, b.x, b.y, edit_objects.size(), edit_splines.size(), now};
        const int on = oo_rail_tracks(b.oo, ids.data(), ids.size() / 3, pts.data());
        if (moved) log::info("omsi bus: " + std::to_string(ids.size() / 3) + " tracks round the train (" + std::to_string(on) + " lanes)");
    };
    // Lanes that go on from the end of `l` (start within 0.8 m, no U-turn).
    auto ai_next = [&](const AiLane& l) {
        std::vector<AiLane> out;
        const auto& e = lane_pt(l, false);
        const auto& pts = ai_net.paths[static_cast<std::size_t>(l.path)].pts;
        const auto& e2 = l.rev ? pts[(std::min)(pts.size() - 1, std::size_t{2})] : pts[pts.size() >= 3 ? pts.size() - 3 : 0];
        float hx = e[0] - e2[0], hy = e[1] - e2[1];
        const float hl = std::hypot(hx, hy);
        if (hl > 1e-4f) {
            hx /= hl;
            hy /= hl;
        }
        const int gx = static_cast<int>(std::floor(e[0] / 2.f)), gy = static_cast<int>(std::floor(e[1] / 2.f));
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const auto it = ai_net.starts.find((static_cast<std::int64_t>(gx + dx) << 32) ^ static_cast<std::uint32_t>(gy + dy));
                if (it == ai_net.starts.end()) continue;
                for (const auto& c : it->second) {
                    if (c.path == l.path) continue;
                    const auto& s0 = lane_pt(c, true);
                    if (std::hypot(s0[0] - e[0], s0[1] - e[1]) > 0.8f) continue;
                    const auto& cp = ai_net.paths[static_cast<std::size_t>(c.path)].pts;
                    const auto& s1 = c.rev ? cp[cp.size() >= 3 ? cp.size() - 3 : 0] : cp[(std::min)(cp.size() - 1, std::size_t{2})];
                    float cx2 = s1[0] - s0[0], cy2 = s1[1] - s0[1];
                    const float cl = std::hypot(cx2, cy2);
                    if (cl > 1e-4f && (cx2 * hx + cy2 * hy) / cl < 0.2f) continue;
                    out.push_back(c);
                }
            }
        return out;
    };
    // The lane under the bus going its way.
    auto ai_lane_at = [&](float x, float y, float heading_deg, std::size_t& point) -> AiLane {
        AiLane best{};
        float best_d = 5.f;
        const float h = heading_deg * 3.14159265f / 180.f;
        const float fx = std::sin(h), fy = std::cos(h);
        for (std::size_t i = 0; i < ai_net.paths.size(); ++i) {
            const auto& ap = ai_net.paths[i];
            for (std::size_t k = 0; k + 1 < ap.pts.size(); ++k) {
                const float d = std::hypot(ap.pts[k][0] - x, ap.pts[k][1] - y);
                if (d >= best_d) continue;
                const float dx = ap.pts[k + 1][0] - ap.pts[k][0], dy = ap.pts[k + 1][1] - ap.pts[k][1];
                const float dl = (std::max)(std::hypot(dx, dy), 1e-4f);
                const float along = (dx * fx + dy * fy) / dl;
                bool rev;
                if (along > 0.5f && ap.dir != 1) rev = false;
                else if (along < -0.5f && ap.dir != 0) rev = true;
                else continue;
                best_d = d;
                best = AiLane{static_cast<int>(i), rev};
                point = rev ? ap.pts.size() - 1 - k : k;
            }
        }
        return best;
    };
    std::mt19937 ai_rng{1234567u};
    struct AiDrive {
        std::vector<AiLane> plan;            // lanes appended to the route, in order
        std::vector<std::array<float, 3>> route;
        std::vector<int> route_lane;         // per route point: index into plan
        std::vector<std::array<float, 2>> room; // per route point: its road to the left and right (dodge_edges)
        std::size_t route_i = 0;
        int light_state = -2;                // last logged light decision
        std::vector<std::size_t> lit;        // rail chunks highlighted
        int lit_from = -1;                   // plan index the highlight starts at
        std::size_t lit_plan_n = 0;          // plan size when highlighted
    } ai_drive;
    auto ai_append = [&](const AiLane& l) {
        const auto& pts = ai_net.paths[static_cast<std::size_t>(l.path)].pts;
        const int pi = static_cast<int>(ai_drive.plan.size());
        ai_drive.plan.push_back(l);
        const std::size_t n = pts.size();
        std::array<float, 2> edges{1.75f, 1.75f}; // (over a crossing: about its own lane)
        if (const auto& own = ai_net.paths[static_cast<std::size_t>(l.path)]; !own.from_object && n >= 2) {
            const std::size_t m = n / 2;
            const float way = l.rev ? -1.f : 1.f;
            const float tx = (pts[m][0] - pts[m - 1][0]) * way, ty = (pts[m][1] - pts[m - 1][1]) * way, tn = (std::max)(std::hypot(tx, ty), 1e-3f);
            std::vector<DodgeLane> beside; // (the paths of one spline lie one after the other)
            const auto look_at = [&](std::size_t k) {
                const auto& o = ai_net.paths[k];
                if (o.from_object || o.owner != own.owner) return false;
                const auto& q = o.pts[o.pts.size() / 2];
                beside.push_back(DodgeLane{((q[0] - pts[m][0]) * ty - (q[1] - pts[m][1]) * tx) / tn, o.width * 0.5f, own.dir != 2 && o.dir == own.dir});
                return true;
            };
            for (std::size_t k = static_cast<std::size_t>(l.path); k > 0 && look_at(k - 1); --k) {}
            for (std::size_t k = static_cast<std::size_t>(l.path) + 1; k < ai_net.paths.size() && look_at(k); ++k) {}
            edges = dodge_edges(own.width * 0.5f, beside);
        }
        for (std::size_t k = 0; k < n; ++k) {
            if (k == 0 && !ai_drive.route.empty()) continue; // shared joint
            ai_drive.route.push_back(l.rev ? pts[n - 1 - k] : pts[k]);
            ai_drive.room.push_back(edges);
            ai_drive.route_lane.push_back(pi);
        }
    };
    bool ai_trip_on_flag = false; // mirrors ai_trip.on (declared below)
    auto ai_extend = [&]() {
        if (ai_trip_on_flag) return; // a trip's route is planned stop to stop
        // keep ~250 m of route ahead
        while (!ai_drive.plan.empty() && ai_drive.route.size() < ai_drive.route_i + 250) {
            auto opts = ai_next(ai_drive.plan.back());
            if (opts.empty()) {
                static std::pair<int, bool> logged{-1, false};
                const auto& l = ai_drive.plan.back();
                if (logged != std::make_pair(l.path, l.rev)) {
                    logged = {l.path, l.rev};
                    const auto& ap = ai_net.paths[static_cast<std::size_t>(l.path)];
                    const auto& e = lane_pt(l, false);
                    float nearest = 1e9f;
                    for (const auto& [k, v] : ai_net.starts)
                        for (const auto& c : v) {
                            const auto& s0 = lane_pt(c, true);
                            if (c.path != l.path) nearest = (std::min)(nearest, std::hypot(s0[0] - e[0], s0[1] - e[1]));
                        }
                    std::string nxt;
                    if (!ap.from_object)
                        for (const auto& sp : edit_splines)
                            if (sp.id == ap.owner) {
                                const int want = l.rev ? sp.prev_id : sp.next_id;
                                bool loaded = false;
                                for (const auto& sp2 : edit_splines) loaded = loaded || sp2.id == want;
                                nxt = " chained spline " + std::to_string(want) + (loaded ? " loaded" : " NOT loaded");
                            }
                    log::info("ai: no lane goes on from " + std::string(ap.from_object ? "object " : "spline ") +
                              std::to_string(ap.owner) + " path " + std::to_string(ap.path_index) + " end (" +
                              std::to_string(e[0]) + "," + std::to_string(e[1]) + "); nearest lane start " +
                              std::to_string(nearest) + " m;" + nxt);
                }
                break;
            }
            // (a way that ends within 8 lanes - the map's edge, a yard - is taken only when nothing else is
            // left: chosen blindly, a long drive soon stood at the end of the network)
            std::function<bool(const AiLane&, int)> goes_on = [&](const AiLane& l, int depth) -> bool {
                if (depth <= 0) return true;
                for (const auto& n : ai_next(l))
                    if (goes_on(n, depth - 1)) return true;
                return false;
            };
            std::vector<AiLane> open;
            for (const auto& o : opts)
                if (goes_on(o, 8)) open.push_back(o);
            const auto& pool = open.empty() ? opts : open;
            ai_append(pool[std::uniform_int_distribution<std::size_t>(0, pool.size() - 1)(ai_rng)]);
        }
    };
    // (owner, from_object, path) -> rail chunks, rebuilt when the rails change
    std::unordered_map<std::int64_t, std::vector<std::size_t>> rails_by_path;
    std::size_t rails_by_path_n = static_cast<std::size_t>(-1);
    const auto rail_key = [](std::int32_t owner, bool from_object, int path_index) {
        return (static_cast<std::int64_t>(owner) << 17) ^ (static_cast<std::int64_t>(path_index) << 1) ^ (from_object ? 1 : 0);
    };
    auto ai_highlight = [&](bool on) {
        const int from = ai_drive.route_lane.empty() ? 0
                                                     : ai_drive.route_lane[(std::min)(ai_drive.route_i, ai_drive.route_lane.size() - 1)];
        // only when something changed: the lane the bus is on, or the plan (it used to scan every rail
        // of the map for every planned lane on every frame)
        if (on && from == ai_drive.lit_from && ai_drive.plan.size() == ai_drive.lit_plan_n && rails_by_path_n == path_rails.size())
            return;
        for (const auto ch : ai_drive.lit) renderer.set_chunk_highlight(ch, 0.f);
        ai_drive.lit.clear();
        ai_drive.lit_from = -1;
        ai_drive.lit_plan_n = 0;
        if (!on) return;
        if (rails_by_path_n != path_rails.size()) {
            rails_by_path.clear();
            for (const auto& r : path_rails)
                if (r.alive) rails_by_path[rail_key(r.owner_id, r.from_object, r.path_index)].push_back(r.chunk);
            rails_by_path_n = path_rails.size();
        }
        for (int k = from; k < static_cast<int>(ai_drive.plan.size()); ++k) {
            const auto& ap = ai_net.paths[static_cast<std::size_t>(ai_drive.plan[static_cast<std::size_t>(k)].path)];
            const auto it = rails_by_path.find(rail_key(ap.owner, ap.from_object, ap.path_index));
            if (it == rails_by_path.end()) continue;
            for (const auto ch : it->second) {
                renderer.set_chunk_highlight(ch, 0.9f, 0.1f, 1.f, 0.2f);
                ai_drive.lit.push_back(ch);
            }
        }
        ai_drive.lit_from = from;
        ai_drive.lit_plan_n = ai_drive.plan.size();
    };
    bool bus_ai_paths_visible = false;
    // ---- real routes: a timetable trip (TTData .ttp), stop by stop ------------------------------
    // Bus trips of most maps are "type 2": only the list of their stops; OMSI / openOMSI find the
    // way between consecutive stops on the path network. Here: Dijkstra over the AI lanes to the
    // lane point nearest the next stop (its object when loaded, else the centre of its tile from
    // Busstops.cfg, re-planned as the map streams in), a 10 s halt at each stop, then the next one.
    struct AiTrip {
        bool on = false;
        std::string name;
        struct Stop {
            std::int32_t id = 0;
            std::string name;
            int tile = -1;
        };
        std::vector<Stop> stops;
        std::size_t next = 0;      // stop being driven to
        float hold = 0.f;          // seconds left standing at a stop
        float held = 0.f;          // seconds stood there so far
        bool doors = false;        // it opened them there: closed again before it leaves
        bool to_open = false;      // the doors are still to be opened (the stop brake takes a moment)
        int shuts = 0;             // how often it has told them to close again
        bool brake = false;        // it put the stop brake on: off again before it leaves
        int moved = 0;             // riders on and off when last looked at (bus_riders_moved)
        float side = 0.f;          // metres to the right of the lane where the stop has the bus stand
        bool exact = false;        // the goal is the stop object itself (loaded)
        std::size_t goal_route_i = 0;
        float replan_t = 0.f;
        bool unreachable_logged = false;
        int unreachable = 0; // looks in a row, one a second, that found no way to the next stop
        // one place instead of stops (mod_refuse, the lorry with somebody at its wheel): drives to `past` m after `at`, stands
        // there (`there`) with its doors shut until it is told where next
        bool place = false, there = false;
        std::array<float, 3> at{};
        int past = 0;
    } ai_trip;
    int bus_riders = 0, bus_alighting = 0; // in the own bus now, and those of them who want to get off (mod_people)
    int bus_riders_moved = 0; // how many people got on or off the own bus so far (mod_people)
    auto trip_door_open = [&](OmsiBusInst& b) {
        for (const char* v : {"door_0", "door_1", "door_2", "door_3"})
            if (oo_var(b.oo, v, 0.f) > 0.1f) return true;
        return false;
    };
    // Standing at a stop of the trip: doors open, time to get on and off
    auto trip_stand = [&](OmsiBusInst& b) {
        if (ai_trip.place) {
            ai_trip.there = true, ai_trip.hold = 1e9f;
            return;
        }
        if (const auto d = omsi::duty::current(); d.active && d.trip == ai_trip.name && static_cast<int>(ai_trip.next) > d.next_stop)
            omsi::duty::skip_to(static_cast<int>(ai_trip.next)); // (stops it could not reach: the people wait for the right one)
        ai_trip.hold = 15.f;
        ai_trip.held = 0.f;
        ai_trip.moved = bus_riders_moved;
        ai_trip.doors = true;
        ai_trip.to_open = ai_trip.brake = false;
        ai_trip.shuts = 0;
        if (trip_door_open(b)) return; // (open already)
        ai_trip.to_open = true;
        // (many buses keep their doors shut until the stop brake is on)
        if (const float sw = oo_var(b.oo, "bremse_halte_sw", -1.f); sw >= 0.f && sw < 0.5f) {
            ai_trip.brake = true;
            for (const int down : {1, 0}) oo_key(b.oo, "bus_dooraft", down);
        }
    };
    // Where stop `st` is in editor space; exact = its object is loaded.
    auto trip_stop_position = [&](const AiTrip::Stop& st, std::array<float, 3>& out, bool& exact) -> bool {
        if (ai_trip.place) {
            out = ai_trip.at, exact = true;
            return true;
        }
        for (const auto& ob : edit_objects)
            if (ob.id == st.id) {
                const auto* sco = sco::load_sco(ob.sco_path);
                const float tz = (sco && sco::skip_terrain_add(*sco)) ? 0.f : sample_terrain_editor_xy(ob.position.x, ob.position.y);
                out = {ob.position.x, ob.position.y, ob.position.z + tz};
                exact = true;
                return true;
            }
        if (st.tile >= 0 && static_cast<std::size_t>(st.tile) < cfg.global.tiles.size()) {
            const auto& t = cfg.global.tiles[static_cast<std::size_t>(st.tile)];
            const auto [rx, ry] = tile_rel(t.grid_x, t.grid_y);
            out = {rx + 150.f, ry + 150.f, 0.f};
            exact = false;
            return true;
        }
        return false;
    };
    // Load trip `idx` of TTData.
    auto trip_load = [&](std::size_t idx) -> bool {
        auto& tm = omsi::tt::global_tt_man();
        tm.ensure_loaded(cfg.global.root);
        if (!tm.loaded || idx >= tm.data.trips.size()) return false;
        const auto& tr = tm.data.trips[idx];
        ai_trip = AiTrip{};
        ai_trip.name = tr.name;
        for (const auto& st : tr.stations) {
            AiTrip::Stop s2;
            s2.id = st.object_id;
            s2.name = st.name;
            for (const auto& bs : tm.data.busstops)
                if (bs.object_id == st.object_id) {
                    s2.tile = bs.tile_index;
                    if (s2.name.empty()) s2.name = bs.name;
                }
            if (s2.tile < 0) s2.tile = st.tile_index; // (a map whose stop list leaves the tile out: the trip has it)
            ai_trip.stops.push_back(s2);
        }
        ai_trip.on = !ai_trip.stops.empty();
        return ai_trip.on;
    };
    // Dijkstra over the lanes from where the bus is to the lane point nearest the next stop.
    auto trip_route = [&](OmsiBusInst& b) -> bool {
        if (!ai_trip.on || ai_trip.next >= ai_trip.stops.size()) return false;
        std::array<float, 3> goal{};
        bool exact = false;
        if (!trip_stop_position(ai_trip.stops[ai_trip.next], goal, exact)) return false;
        if (std::hypot(b.x - ai_net.cx, b.y - ai_net.cy) > 150.f || ai_net.n_obj != edit_objects.size() ||
            ai_net.n_spl != edit_splines.size())
            ai_build(b.x, b.y);
        std::size_t start_pt = 0;
        const AiLane start = ai_lane_at(b.x, b.y, b.heading_deg, start_pt);
        if (start.path < 0) return false;
        // goal: every drivable lane passing the stop (within 15 m, or the 8 nearest when the stop is only
        // known by its tile), its point nearest the stop; the reachable one with the least cost wins
        // (the nearest lane is often the other direction's)
        struct Cand {
            AiLane lane;
            std::size_t pt = 0;
            float off = 1e9f;
        };
        std::vector<Cand> cands;
        for (std::size_t i = 0; i < ai_net.paths.size(); ++i) {
            const auto& ap = ai_net.paths[i];
            for (const bool rev : {false, true}) {
                if ((ap.dir == 0 && rev) || (ap.dir == 1 && !rev)) continue;
                Cand c{AiLane{static_cast<int>(i), rev}};
                for (std::size_t k = 0; k < ap.pts.size(); ++k) {
                    const auto& q = ap.pts[rev ? ap.pts.size() - 1 - k : k];
                    const float d = std::hypot(q[0] - goal[0], q[1] - goal[1]);
                    if (d < c.off) {
                        c.off = d;
                        c.pt = k;
                    }
                }
                cands.push_back(c);
            }
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b2) { return a.off < b2.off; });
        if (cands.empty()) return false;
        const float goal_d = cands.front().off;
        {
            std::size_t keep = 0;
            while (keep < cands.size() && (cands[keep].off < 15.f || keep < (exact ? 1u : 8u))) ++keep;
            cands.resize((std::max<std::size_t>)(keep, 1));
        }
        const auto key = [](const AiLane& l) { return l.path * 2 + (l.rev ? 1 : 0); };
        std::unordered_map<int, float> dist;
        std::unordered_map<int, AiLane> prev;
        std::unordered_map<int, AiLane> lane_of;
        using QE = std::pair<float, int>;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
        dist[key(start)] = 0.f;
        lane_of[key(start)] = start;
        q.push({0.f, key(start)});
        while (!q.empty()) {
            const auto [d, k] = q.top();
            q.pop();
            if (d > dist[k] || d > 6000.f) continue;
            const AiLane cur = lane_of[k];
            const float len = static_cast<float>(ai_net.paths[static_cast<std::size_t>(cur.path)].pts.size());
            for (const auto& nx : ai_next(cur)) {
                const int nk = key(nx);
                const float nd = d + len;
                if (!dist.count(nk) || nd < dist[nk]) {
                    dist[nk] = nd;
                    prev[nk] = cur;
                    lane_of[nk] = nx;
                    q.push({nd, nk});
                }
            }
        }
        AiLane goal_lane{};
        std::size_t goal_pt = 0;
        float best_cost = 1e30f;
        for (const auto& c : cands) {
            float cost;
            if (key(c.lane) == key(start) && c.pt >= start_pt) cost = static_cast<float>(c.pt - start_pt);
            else if (dist.count(key(c.lane)) && key(c.lane) != key(start)) cost = dist[key(c.lane)] + static_cast<float>(c.pt);
            else continue;
            cost += c.off * 20.f; // a lane right at the stop beats a shorter one across the road
            if (cost < best_cost) {
                best_cost = cost;
                goal_lane = c.lane;
                goal_pt = c.pt;
            }
        }
        if (goal_lane.path < 0) {
            if (!ai_trip.unreachable_logged) {
                ai_trip.unreachable_logged = true;
                log::warn("ai trip: no way on the loaded paths to stop '" + ai_trip.stops[ai_trip.next].name + "' (" +
                          std::to_string(goal_d) + " m from the nearest lane, " + std::to_string(cands.size()) + " candidates)");
            }
            return false;
        }
        ai_trip.unreachable_logged = false;
        std::vector<AiLane> seq{goal_lane};
        if (key(start) != key(goal_lane) || goal_pt < start_pt) {
            AiLane cur = goal_lane;
            while (key(cur) != key(start)) {
                cur = prev[key(cur)];
                seq.push_back(cur);
            }
            std::reverse(seq.begin(), seq.end());
        }
        ai_drive = AiDrive{};
        for (const auto& l : seq) ai_append(l);
        ai_drive.route_i = start_pt;
        // the stop on the goal lane: its point in the route
        const std::size_t goal_lane_first = ai_drive.route.size() -
                                            ai_net.paths[static_cast<std::size_t>(goal_lane.path)].pts.size() + (seq.size() > 1 ? 1 : 0);
        ai_trip.goal_route_i = (std::min)(ai_drive.route.size() - 1, goal_lane_first + goal_pt - (seq.size() > 1 ? 1 : 0));
        ai_trip.exact = exact && goal_d < 15.f;
        if (ai_trip.place && ai_trip.past > 0) { // (past it by so much, not into a crossing)
            const std::size_t to = ai_trip.goal_route_i + static_cast<std::size_t>(ai_trip.past);
            for (int k = 0; k < 8 && ai_drive.route.size() < to + 4; ++k) {
                const auto on = ai_next(ai_drive.plan.back());
                if (on.empty() || ai_net.paths[static_cast<std::size_t>(on.front().path)].from_object) break;
                ai_append(on.front());
            }
            ai_trip.goal_route_i = (std::min)(ai_drive.route.size() - (std::min)(ai_drive.route.size(), std::size_t{6}), to); // (it never goes to the very end of its route)
        }
        // people get on with the bus within 2 m of the stop, and a lane's middle may be further out: it draws in to 1.6 m
        ai_trip.side = 0.f;
        if (const std::size_t g = ai_trip.goal_route_i; ai_trip.exact && !ai_trip.place && g >= 2) {
            const auto &p0 = ai_drive.route[g - 2], &p1 = ai_drive.route[g];
            const float dx = p1[0] - p0[0], dy = p1[1] - p0[1], n = (std::max)(std::hypot(dx, dy), 1e-3f);
            const float lat = ((goal[0] - p1[0]) * dy - (goal[1] - p1[1]) * dx) / n;
            if (std::fabs(lat) > 1.6f && std::fabs(lat) < 5.f) ai_trip.side = std::clamp(lat - std::copysign(1.6f, lat), -2.f, 2.f);
        }
        log::info("ai trip '" + ai_trip.name + "': to stop " + std::to_string(ai_trip.next + 1) + "/" +
                  std::to_string(ai_trip.stops.size()) + " '" + ai_trip.stops[ai_trip.next].name + "' " +
                  (ai_trip.exact ? "" : "(approximate, not streamed yet) ") + std::to_string(seq.size()) + " lanes, " +
                  std::to_string(ai_drive.route.size() - ai_drive.route_i) + " m");
        return true;
    };

    // Start AI driving from where the bus is; false when no lane runs under it.
    auto ai_start = [&](const OmsiBusInst& b) -> bool {
        if (std::hypot(b.x - ai_net.cx, b.y - ai_net.cy) > 150.f || ai_net.n_obj != edit_objects.size() ||
            ai_net.n_spl != edit_splines.size())
            ai_build(b.x, b.y);
        ai_drive = AiDrive{};
        std::size_t point = 0;
        const AiLane l = ai_lane_at(b.x, b.y, b.heading_deg, point);
        if (l.path < 0) return false;
        ai_append(l);
        ai_drive.route_i = point;
        ai_extend();
        return true;
    };
    // One frame of AI driving: analog controls into openOMSI; returns a log line every 2 s.
    struct AiPerf {
        double total = 0, highlight = 0, rebuild = 0;
        int n = 0;
    } ai_perf;
    auto ai_step_impl = [&](OmsiBusInst& b, float dt, const OoStatus& st, float& log_t) {
        // network refresh (the map streams) and re-seed from the bus
        ai_trip_on_flag = ai_trip.on;
        if (ai_trip.on) {
            if (ai_trip.next >= ai_trip.stops.size()) {
                oo_set_analog(b.oo, 1, 0.f, 0.7f, 0.f);
                return;
            }
            if (ai_trip.hold > 0.f) {
                ai_trip.hold -= dt;
                ai_trip.held += dt;
                oo_set_analog(b.oo, 1, 0.f, 0.7f, 0.f);
                if (ai_trip.to_open && ai_trip.held > 1.5f) {
                    ai_trip.to_open = false;
                    for (const int down : {1, 0}) oo_ctl_action(b.oo, "doors_all", down, 0);
                }
                if (ai_trip.moved != bus_riders_moved && ai_trip.doors && ai_trip.held < 90.f) { // (somebody else may be on the way)
                    ai_trip.moved = bus_riders_moved;
                    ai_trip.hold = (std::max)(ai_trip.hold, 10.f);
                }
                if (ai_trip.hold <= 0.f && ai_trip.doors) {
                    log::info("ai trip: closes the doors, " + std::to_string(bus_riders) + " in the bus, door " + std::to_string(oo_var(b.oo, "door_0", -1.f)) + " " + std::to_string(oo_var(b.oo, "door_1", -1.f)) + ", stop " + std::to_string(omsi::duty::current().next_stop + 1));
                    ai_trip.doors = false;
                    ai_trip.hold = 4.f; // (the time they take to close)
                    if (trip_door_open(b))
                        for (const int down : {1, 0}) oo_ctl_action(b.oo, "doors_all", down, 0);
                }
                // (somebody was in the doorway: a door that is still wide open is told again. With one open many buses do not move)
                if (ai_trip.hold <= 0.f && !ai_trip.place && !ai_trip.doors && ai_trip.shuts < 4) {
                    bool wide = false;
                    for (const char* v : {"door_0", "door_1", "door_2", "door_3"}) wide = wide || oo_var(b.oo, v, 0.f) > 0.9f;
                    if (wide) {
                        ++ai_trip.shuts;
                        ai_trip.hold = 4.f;
                        for (const int down : {1, 0}) oo_ctl_action(b.oo, "doors_all", down, 0);
                    }
                }
                if (ai_trip.hold <= 0.f) {
                    if (ai_trip.brake && oo_var(b.oo, "bremse_halte_sw", 0.f) > 0.5f)
                        for (const int down : {1, 0}) oo_key(b.oo, "bus_dooraft", down);
                    ai_trip.brake = false;
                    ++ai_trip.next;
                    if (ai_trip.next >= ai_trip.stops.size()) log::info("ai trip '" + ai_trip.name + "': finished");
                    else (void)trip_route(b);
                }
                return;
            }
            ai_trip.replan_t += dt;
            const float rest_to_goal = static_cast<float>(ai_trip.goal_route_i) - static_cast<float>(ai_drive.route_i);
            if (ai_drive.route.size() < 2 && ai_trip.replan_t < 1.f) {
                // (no way found: once a second, not every picture - each look goes over all the roads around)
                oo_set_analog(b.oo, 1, 0.f, 0.7f, 0.f);
                return;
            }
            if (ai_drive.route.size() < 2 || (ai_trip.replan_t > 3.f && (!ai_trip.exact || rest_to_goal < -5.f))) {
                ai_trip.replan_t = 0.f;
                if (trip_route(b)) ai_trip.unreachable = 0;
                else if (ai_drive.route.size() < 2) {
                    // (a stop in a yard, off the trip's streets: on to the next one, not waiting there for ever)
                    if (++ai_trip.unreachable >= 6 && ai_trip.next + 1 < ai_trip.stops.size()) {
                        log::info("ai trip: goes on without stop '" + ai_trip.stops[ai_trip.next].name + "'");
                        ++ai_trip.next, ai_trip.unreachable = 0;
                    }
                    oo_set_analog(b.oo, 1, 0.f, 0.7f, 0.f);
                    return;
                }
            }
        }
        static float rebuild_t = 0.f;
        rebuild_t += dt;
        const bool route_ends = ai_drive.route.size() < ai_drive.route_i + 60;
        if ((std::hypot(b.x - ai_net.cx, b.y - ai_net.cy) > 200.f || ai_net.n_obj != edit_objects.size() ||
             ai_net.n_spl != edit_splines.size() || route_ends) &&
            rebuild_t > 2.f) {
            rebuild_t = 0.f;
            const auto r0 = std::chrono::steady_clock::now();
            struct RebuildTimer {
                AiPerf& p;
                std::chrono::steady_clock::time_point t0;
                ~RebuildTimer() { p.rebuild += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
            } rebuild_timer{ai_perf, r0};
            if (ai_trip.on) {
                (void)trip_route(b);
            } else if (!ai_start(b)) {
                oo_set_analog(b.oo, 1, 0.f, 0.8f, 0.f);
                return;
            }
        }
        if (ai_drive.route.size() < 2) {
            oo_set_analog(b.oo, 1, 0.f, 0.8f, 0.f);
            return;
        }
        float best_d = 1e9f;
        for (std::size_t i = ai_drive.route_i, e = (std::min)(ai_drive.route.size(), ai_drive.route_i + 40); i < e; ++i) {
            const float d = std::hypot(ai_drive.route[i][0] - b.x, ai_drive.route[i][1] - b.y);
            if (d < best_d) {
                best_d = d;
                ai_drive.route_i = i;
            }
        }
        ai_extend();
        const float v = (std::max)(st.speed_kmh / 3.6f, 0.f);
        const float usual = (std::max)(6.f, v * 1.2f);
        // round the AI traffic on the way ahead, else up to it at a braking distance (the stress drive never)
        static const bool s_press_on = std::getenv("OMSI_TEST_FULL_SPEED") != nullptr;
        const DodgeWay way{ai_drive.route, ai_drive.room};
        const DodgeOrder od = s_press_on ? DodgeOrder{}
                                         : bus_dodge(b, autopilot.dodge, way, ai_drive.route_i, st.speed_kmh / 3.6f, dt, usual, ai_drive.light_state == 1);
        std::size_t ti = ai_drive.route_i;
        float aim_x = 0.f, aim_y = 0.f;
        dodge_aim(way, b.doc.bbox_half_x, ai_drive.route_i, od.off, od.look > 0.f ? od.look : usual, ti, aim_x, aim_y);
        if (ai_trip.on && ai_trip.exact && ai_trip.side != 0.f && ti >= 2 && od.off == 0.f) {
            float rest = 0.f;
            for (std::size_t i = ti + 1; i <= ai_trip.goal_route_i && i < ai_drive.route.size() && rest < 30.f; ++i)
                rest += std::hypot(ai_drive.route[i][0] - ai_drive.route[i - 1][0], ai_drive.route[i][1] - ai_drive.route[i - 1][1]);
            const float in = std::clamp((25.f - rest) / 17.f, 0.f, 1.f) * ai_trip.side;
            const auto &p0 = ai_drive.route[ti - 2], &p1 = ai_drive.route[ti];
            const float rx = p1[1] - p0[1], ry = p0[0] - p1[0], n = (std::max)(std::hypot(rx, ry), 1e-3f);
            aim_x += rx / n * in;
            aim_y += ry / n * in;
        }
        const float h = b.heading_deg * 3.14159265f / 180.f;
        const float dx = aim_x - b.x, dy = aim_y - b.y;
        const float fwd = dx * std::sin(h) + dy * std::cos(h), right = dx * std::cos(h) - dy * std::sin(h);
        const float dist_t = (std::max)(std::hypot(dx, dy), 1.f);
        const float steer = od.gear < 0 ? 0.f : std::clamp(2.f * std::sin(std::atan2(right, fwd)) / dist_t / (std::max)(oo_inv_min_turn_radius(b.oo), 0.01f), -1.f, 1.f);
        // speed: the lane's limit (else 50), bends ahead (curvature over 40 m), lights, route end
        const auto& cur = ai_net.paths[static_cast<std::size_t>(ai_drive.plan[static_cast<std::size_t>(ai_drive.route_lane[ai_drive.route_i])].path)];
        float target = cur.speed_limit > 1.f ? cur.speed_limit : 50.f;
        {
            float turn = 0.f, run = 0.f;
            for (std::size_t i = ai_drive.route_i + 1; i + 1 < ai_drive.route.size() && run < 40.f; ++i) {
                const auto& a0 = ai_drive.route[i - 1];
                const auto& a1 = ai_drive.route[i];
                const auto& a2 = ai_drive.route[i + 1];
                const float h1 = std::atan2(a1[0] - a0[0], a1[1] - a0[1]), h2 = std::atan2(a2[0] - a1[0], a2[1] - a1[1]);
                float dh = std::fabs(h2 - h1);
                if (dh > 3.14159265f) dh = 6.2831853f - dh;
                const float seg = std::hypot(a1[0] - a0[0], a1[1] - a0[1]);
                run += seg;
                if (seg > 0.05f) turn = (std::max)(turn, dh / seg); // curvature 1/m
                // lateral acceleration ~1.6 m/s^2 at the curvature found, reached by the time we get there
                const float vmax = std::sqrt(1.6f / (std::max)(turn, 1e-4f)) * 3.6f;
                const float reach = std::sqrt(vmax / 3.6f * vmax / 3.6f + 2.f * 1.2f * run) * 3.6f;
                target = (std::min)(target, reach);
            }
        }
        if (ai_trip.on && ai_trip.exact && ai_trip.next < ai_trip.stops.size()) {
            float rest = 0.f;
            for (std::size_t i = ai_drive.route_i + 1; i <= ai_trip.goal_route_i && i < ai_drive.route.size(); ++i)
                rest += std::hypot(ai_drive.route[i][0] - ai_drive.route[i - 1][0], ai_drive.route[i][1] - ai_drive.route[i - 1][1]);
            target = (std::min)(target, std::sqrt(2.f * 1.3f * (std::max)(rest - 0.5f, 0.f)) * 3.6f);
            if (rest < 1.5f && st.speed_kmh < 3.f) {
                trip_stand(b);
                log::info("ai trip '" + ai_trip.name + "': at stop " + std::to_string(ai_trip.next + 1) + "/" +
                          std::to_string(ai_trip.stops.size()) + " '" + ai_trip.stops[ai_trip.next].name + "' (" +
                          std::to_string(best_d) + " m off the path)");
            }
        }
        // the end of the known route (a dead end, or the map not streamed further yet): stop there
        {
            float rest = 0.f;
            for (std::size_t i = ai_drive.route_i + 1; i < ai_drive.route.size() && rest < 80.f; ++i)
                rest += std::hypot(ai_drive.route[i][0] - ai_drive.route[i - 1][0], ai_drive.route[i][1] - ai_drive.route[i - 1][1]);
            if (rest < 80.f) target = (std::min)(target, std::sqrt(2.f * 1.5f * (std::max)(rest - 2.f, 0.f)) * 3.6f);
        }
        if (od.traffic) target = (std::min)(target, od.vmax);
        // traffic lights: the first lane ahead (within 70 m) controlled by a light
        const float front = b.doc.bbox_half_y + b.doc.bbox_offset_y; // origin -> front bumper
        float stop_at = 0.f;
        bool must_stop = false;
        std::string light_info;
        {
            float run = 0.f;
            int last_lane = ai_drive.route_lane[ai_drive.route_i];
            for (std::size_t i = ai_drive.route_i + 1; i < ai_drive.route.size() && run < 70.f; ++i) {
                run += std::hypot(ai_drive.route[i][0] - ai_drive.route[i - 1][0], ai_drive.route[i][1] - ai_drive.route[i - 1][1]);
                const int lane = ai_drive.route_lane[i];
                if (lane == last_lane) continue;
                last_lane = lane;
                const auto& ap = ai_net.paths[static_cast<std::size_t>(ai_drive.plan[static_cast<std::size_t>(lane)].path)];
                if (ap.light_obj < 0) continue;
                const int phase = scenery_scripts.traffic_light_phase(ap.light_obj, ap.light_idx);
                if (phase < 0) continue;
                const bool go = phase >= 6 && phase <= 8;
                light_info = "light obj " + std::to_string(ap.light_obj) + "/" + std::to_string(ap.light_idx) + " phase " +
                             std::to_string(phase) + " at " + std::to_string(run) + " m";
                // red / yellow: stop at the line - unless already too close to stop (yellow)
                const bool can_stop = run - front > v * v / (2.f * 3.5f);
                if (!go && (phase <= 2 || can_stop) && run - front > -2.f) {
                    must_stop = true;
                    stop_at = run - front - 1.f;
                }
                break;
            }
        }
        float brk = 0.f;
        if (must_stop) {
            const float vs = std::sqrt(2.f * 1.5f * (std::max)(stop_at, 0.f)) * 3.6f;
            target = (std::min)(target, vs);
            if (stop_at < 1.f) {
                target = 0.f;
                brk = 0.6f;
            }
        }
        const int decision = must_stop ? 1 : 0;
        if (decision != ai_drive.light_state) {
            ai_drive.light_state = decision;
            if (!light_info.empty())
                log::info(std::string("ai: ") + (decision ? "stopping for " : "going on ") + light_info);
        }
        // (test OMSI_TEST_FULL_SPEED=<km/h>: the stress drive - that speed all along, never braking for bends,
        //  traffic, lights or stops: the map streams in as fast as the bus can cross it)
        static const float s_full_speed = [] {
            const char* e = std::getenv("OMSI_TEST_FULL_SPEED");
            return e && *e ? static_cast<float>(std::atof(e)) : 0.f;
        }();
        bool full_bend_brake = false;
        if (s_full_speed > 0.f) {
            target = s_full_speed;
            brk = 0.f;
            // ...except the tight bends: the speed a bend allows (lateral 3 m/s^2, a bus at its limit), looked for as
            // far ahead as it takes to brake for it (3.5 m/s^2), and full brakes while faster than the bend allows
            float turn = 0.f, run = 0.f;
            const float look = std::clamp(v * v / (2.f * 3.5f) + 30.f, 40.f, 200.f);
            for (std::size_t i = ai_drive.route_i + 1; i + 1 < ai_drive.route.size() && run < look; ++i) {
                const auto& a0 = ai_drive.route[i - 1];
                const auto& a1 = ai_drive.route[i];
                const auto& a2 = ai_drive.route[i + 1];
                const float h1 = std::atan2(a1[0] - a0[0], a1[1] - a0[1]), h2 = std::atan2(a2[0] - a1[0], a2[1] - a1[1]);
                float dh = std::fabs(h2 - h1);
                if (dh > 3.14159265f) dh = 6.2831853f - dh;
                const float seg = std::hypot(a1[0] - a0[0], a1[1] - a0[1]);
                run += seg;
                if (seg > 0.05f) turn = (std::max)(turn, dh / seg);
                const float vmax = std::sqrt(3.f / (std::max)(turn, 1e-4f)) * 3.6f;
                const float reach = std::sqrt(vmax / 3.6f * vmax / 3.6f + 2.f * 3.5f * run) * 3.6f;
                target = (std::min)(target, reach);
            }
            if (st.speed_kmh > target + 3.f) {
                brk = 1.f;
                full_bend_brake = true;
            }
        }
        const float e = target - st.speed_kmh;
        if (target < 1.f) brk = (std::max)(brk, 0.6f); // an automatic creeps: hold it
        float thr = brk > 0.f ? 0.f : std::clamp(e * 0.08f, 0.f, full_bend_brake ? 0.f : (s_full_speed > 0.f ? 1.f : 0.85f));
        if (brk == 0.f && e < -3.f && s_full_speed <= 0.f) brk = std::clamp(-e * 0.05f, 0.f, 0.7f);
        if (od.traffic && e < -1.5f) brk = (std::max)(brk, std::clamp(-e * 0.1f, 0.f, 0.8f)); // (for somebody: in time)
        if (od.gear < 0) dodge_back_pedals(od.vmax, st.speed_kmh, thr, brk);
        oo_set_analog(b.oo, 1, thr, brk, steer);
        if (bus_ai_paths_visible) {
            const auto h0 = std::chrono::steady_clock::now();
            ai_highlight(true);
            ai_perf.highlight += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - h0).count();
        }
        log_t += dt;
        if (log_t >= 2.f) {
            log_t = 0.f;
            log::info("ai drive: v=" + std::to_string(st.speed_kmh) + " target=" + std::to_string(target) + " off_path=" +
                      std::to_string(best_d) + " m lane " + std::to_string(ai_drive.route_lane[ai_drive.route_i]) + "/" +
                      std::to_string(ai_drive.plan.size()) + " (" + (cur.from_object ? "object " : "spline ") +
                      std::to_string(cur.owner) + " path " + std::to_string(cur.path_index) + ") steer=" + std::to_string(steer) +
                      " thr=" + std::to_string(thr) + " brk=" + std::to_string(brk) + (light_info.empty() ? "" : " " + light_info));
        }
    };

    auto ai_step = [&](OmsiBusInst& b, float dt, const OoStatus& st, float& log_t) {
        const auto t0 = std::chrono::steady_clock::now();
        const float log_before = log_t;
        ai_step_impl(b, dt, st, log_t);
        ai_perf.total += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ++ai_perf.n;
        if (log_t < log_before) { // a log line was written this frame
            log::info("ai perf: step " + std::to_string(ai_perf.total / ai_perf.n) + " ms/frame (highlight " +
                      std::to_string(ai_perf.highlight / ai_perf.n) + ", rebuilds " + std::to_string(ai_perf.rebuild / ai_perf.n) + ")");
            ai_perf = AiPerf{};
        }
    };
    ai_step_fn = ai_step;
    // openOMSI drives the bus: keys in, ground/obstacles/camera in, pose and variables out.
    auto editor_keys_live_for_bus = [&]() {
        return glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0 && !panel.keyboard_captured();
    };
    bool oo_arrow_was[4]{};
    bool oo_shift_u_was = false;
    // OMSI / openOMSI mouse driving (O): the cursor across the window is the full lock left to right,
    // divided by (km/h / 10) above 10 km/h; above the middle the throttle, below it the brake; the
    // wheel eases to the cursor for a second after switching on, then follows within ~60 ms.
    struct MouseDrive {
        bool on = false, o_was = false;
        float steer = 0.f, thr = 0.f, brk = 0.f, fade = 0.f, kmh = 0.f;
        double px = 0.0, py = 0.0; // the point that steers (window coordinates), drawn as a cross
        bool looking = false;
    } mouse_drive;
    std::vector<OoBox> oo_boxes;
    auto tick_omsi_bus_oo = [&](OmsiBusInst& b, float dt) {
        if (b.depot_due && b.depot_due->load(std::memory_order_acquire)) {
            b.depot_due.reset();
            const auto mu8 = cfg.global.root.u8string();
            if (!oo_bus_set_depot(b.oo, std::string(mu8.begin(), mu8.end()).c_str(), "", ""))
                log::warn("omsi bus: no depot file (.hof) for this bus on this map - its signs stay blank");
        }
        // (BUS_SLOW: where a slow bus frame went, one line when it takes over 6 ms)
        auto bus_lap_t = std::chrono::steady_clock::now();
        double bus_ms[7]{};
        auto bus_lap = [&](int slot) {
            const auto t = std::chrono::steady_clock::now();
            bus_ms[slot] += std::chrono::duration<double, std::milli>(t - bus_lap_t).count();
            bus_lap_t = t;
        };
        struct BusSlowLog {
            double* ms;
            float* last;
            ~BusSlowLog() {
                double tot = 0.0;
                for (int k = 0; k < 7; ++k) tot += ms[k];
                const float t = static_cast<float>(glfwGetTime());
                if (tot < 6.0 || t - *last < 0.25f) return;
                *last = t;
                char b[256];
                std::snprintf(b, sizeof(b), "BUS_SLOW total=%.2f diag=%.2f texttex=%.2f paint=%.2f mid=%.2f obst=%.2f sim=%.2f pose=%.2f",
                              tot, ms[0], ms[1], ms[2], ms[3], ms[4], ms[5], ms[6]);
                log::warn(b);
            }
        };
        static float s_bus_slow_t = 0.f;
        BusSlowLog bus_slow_log{bus_ms, &s_bus_slow_t};
        // (diagnostics, every 5 s: what decides the headlights, the coronas and the saloon lamps)
        {
            static float s_light_log_t = 0.f;
            s_light_log_t += dt;
            if (s_light_log_t >= 5.f && b.oo) {
                s_light_log_t = 0.f;
                float lb[48 * 10];
                const std::size_t n_spot = oo_bus_lamps(b.oo, lb, 48);
                const std::size_t n_cor = oo_bus_coronas(b.oo, lb, 48);
                float ib[32 * 8];
                const std::size_t n_in = oo_bus_interior_lights(b.oo, ib, 32);
                std::string vars;
                for (const char* vn : {"Spot_Select", "lights_abbl", "lights_fern", "lights_stand", "lights_beleuchtung_vorn_1",
                                       "elec_busbar_main", "elec_busbar_av", "engine_on", "bat_switch"})
                    vars += std::string(" ") + vn + "=" + std::to_string(bus_var(b, vn, -99.f));
                log::info("omsi bus lights:" + vars + " | headlight lamps=" + std::to_string(n_spot) +
                          " coronas=" + std::to_string(n_cor) + " interior=" + std::to_string(n_in));
            }
        }
        bus_lap(0);
        // Feditor 1.38: the matrices the script draws (look twice a second; a picture made on a worker; one chunk up a frame)
        b.pictures_t += dt;
        if (b.oo && !b.pictures.empty()) {
            for (auto& p : b.pictures) {
                if (!p.work) continue;
                if (!p.work->done.load(std::memory_order_acquire)) continue;
                if (p.work->pic && p.up < p.chunks.size()) {
                    if (renderer.set_chunk_script_picture(p.chunks[p.up], p.n, p.work->pic)) ++p.up;
                    if (p.up < p.chunks.size()) break; // (next frame: the upload list was full)
                }
                p.work.reset();
            }
            if (b.pictures_t >= 0.5f) {
                b.pictures_t = 0.f;
                static std::vector<std::uint8_t> s_px;
                for (auto& p : b.pictures) {
                    if (p.work) continue;
                    s_px.resize(std::size_t{4} * 2048 * 1024);
                    std::uint32_t w = 0, h = 0;
                    const std::size_t got = oo_bus_script_texture(b.oo, p.n, p.ever ? 0 : 1, s_px.data(), s_px.size(), &w, &h);
                    if (got == 0) continue; // no new picture
                    p.ever = true;
                    p.up = 0;
                    p.work = std::make_shared<OmsiBusInst::ScriptWork>();
                    omsi::JobSystem::global().submit(
                        [work = p.work, px = std::vector<std::uint8_t>(s_px.begin(), s_px.begin() + static_cast<std::ptrdiff_t>(got)), w, h]() mutable {
                            try {
                                work->pic = gfx::dx12::HelloO3dRenderer::make_script_picture(std::move(px), w, h);
                            } catch (...) {
                            }
                            work->done.store(true, std::memory_order_release);
                        },
                        omsi::JobSystem::Priority::Low);
                }
            }
        }
        // Feditor 1.38: the side signs: the name the script's variable holds, resolved on a worker, then the slot's
        // texture is set (looked at 2 times a second; a name that did not change costs nothing)
        b.free_t += dt;
        if (b.oo && !b.free_tex.empty()) {
            for (auto& f : b.free_tex) {
                if (f.work) {
                    if (!f.work->done.load(std::memory_order_acquire)) continue;
                    if (!renderer.chunk_freetex_variant_ready(f.chunk, f.key, f.work->file)) {
                        (void)renderer.set_chunk_freetex_variant(f.chunk, f.key, f.work->file);
                        continue;
                    }
                    (void)renderer.set_chunk_freetex_variant(f.chunk, f.key, f.work->file);
                    f.work.reset();
                }
                if (b.free_t < 0.5f) continue;
                char nb[600];
                const std::size_t nn = oo_bus_texttex_string(b.oo, f.var.c_str(), nb, sizeof(nb));
                const std::string name(nb, (std::min)(nn, sizeof(nb) - 1));
                if (name == f.shown) continue;
                f.shown = name;
                f.work = std::make_shared<OmsiBusInst::FreeWork>();
                const std::filesystem::path base = b.doc.bus_path;
                const std::filesystem::path root = cfg.omsi_root;
                omsi::JobSystem::global().submit(
                    [work = f.work, base, root, name]() {
                        try {
                            if (!name.empty())
                                if (const auto p = gfx::dx12::resolve_texture_path(base, name, root)) work->file = *p;
                        } catch (...) {
                        }
                        work->done.store(true, std::memory_order_release);
                    },
                    omsi::JobSystem::Priority::Low);
            }
            if (b.free_t >= 0.5f) b.free_t = 0.f;
        }
        // displays: the script's strings drawn in their .oft fonts on a worker, up when baked (5 times a second)
        b.texttex_t += dt;
        if (b.oo && !b.texttex.empty() && b.texttex_t >= 0.2f) {
            b.texttex_t = 0.f;
            int submitted = 0, shown = 0;
            for (auto& e : b.texttex) {
                if (e.job && e.job->done.load(std::memory_order_acquire)) {
                    if (!e.job->img && !e.job->text.empty()) { // (its font was still being read: asked again, or a text that never changes stayed blank)
                        e.job.reset();
                        continue;
                    }
                    if (shown++ >= 1) { // (one a picture: a bus full of displays changed them all in one, 5-11 ms)
                        b.texttex_t = 0.2f;
                        continue;
                    }
                    const auto& img = e.job->img;
                    const std::uint8_t clear[16]{}; // (no text: the display shows nothing, as Omsi.exe's empty TOFTTex)
                    const bool up = img && !img->rgba.empty()
                                        ? renderer.replace_chunk_albedo_rgba(e.chunk, img->rgba.data(), img->width, img->height, e.ti)
                                        : renderer.replace_chunk_albedo_rgba(e.chunk, clear, 2, 2, e.ti);
                    if (!up && ++e.job->tries < 20) { // (the upload lists were all in flight: the next picture)
                        b.texttex_t = 0.2f;
                        continue;
                    }
                    e.shown = e.job->text;
                    e.ever = true;
                    e.job.reset();
                }
                if (e.job || submitted >= 4) continue;
                char tb[1024];
                const std::size_t tn = oo_bus_texttex_string(b.oo, e.field.c_str(), tb, sizeof(tb));
                std::string text(tb, (std::min)(tn, sizeof(tb) - 1));
                if (e.ever && text == e.shown) continue;
                auto job = std::make_shared<BusTextBake>();
                job->text = text;
                e.job = job;
                ++submitted;
                omsi::JobSystem::global().submit(
                    [job, tt = e.tt, root = cfg.omsi_root]() {
                        try {
                            if (!job->text.empty()) job->img = sco::rasterize_text_texture(tt, job->text, root);
                        } catch (...) {
                        }
                        job->done.store(true, std::memory_order_release);
                    },
                    omsi::JobSystem::Priority::Low);
            }
        }
        bus_lap(1);
        // paint: the scheme's textures decode on a worker; a slot shows its own until then
        // (3 ms of them a frame: the whole bus at once was a hitch)
        const auto paint_t0 = std::chrono::steady_clock::now();
        for (auto pit = b.paint.begin(); pit != b.paint.end();) {
            if (std::chrono::steady_clock::now() - paint_t0 > std::chrono::milliseconds(3)) break;
            const auto& [pch, key, file] = *pit;
            renderer.set_chunk_freetex_variant(pch, key, file);
            if (renderer.chunk_freetex_variant_ready(pch, key, file)) pit = b.paint.erase(pit);
            else ++pit;
        }
        const bool drive = bus_drive_active;
        static const char* kArrowAction[4] = {"throttle", "brake", "steering_left", "steering_right"};
        static const int kArrowKey[4] = {GLFW_KEY_UP, GLFW_KEY_DOWN, GLFW_KEY_LEFT, GLFW_KEY_RIGHT};
        bus_lap(2);
        if (drive) {
            bus_camera_keys();
            bus_inputs.update(window, dt);
            const bool answering = play_shared.digits && (glfwGetKey(window, GLFW_KEY_1) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_2) == GLFW_PRESS ||
                                                          glfwGetKey(window, GLFW_KEY_3) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_4) == GLFW_PRESS);
            for (const auto& t : bus_inputs.pressed_triggers()) {
                if (answering) continue;
                log::info("omsi bus key press " + t);
                oo_key(b.oo, t.c_str(), 1);
            }
            for (auto t : bus_inputs.released_triggers()) {
                if (t.size() > 4 && t.compare(t.size() - 4, 4, "_off") == 0) t.resize(t.size() - 4);
                oo_key(b.oo, t.c_str(), 0);
            }
            for (int i = 0; i < 4; ++i) {
                const bool down = glfwGetKey(window, kArrowKey[i]) == GLFW_PRESS && !bus_view_key_taken(kArrowKey[i]) && !play_shared.phone_keys;
                if (down != oo_arrow_was[i]) oo_key(b.oo, kArrowAction[i], down ? 1 : 0);
                oo_arrow_was[i] = down;
            }
            const bool shift = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                               glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
            const bool shift_u = shift && glfwGetKey(window, GLFW_KEY_U) == GLFW_PRESS;
            if (shift_u && !oo_shift_u_was) {
                log::info("omsi bus: auto-start (Shift+U)");
                oo_autostart(b.oo);
                panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: arranque automatico (Shift+U)..."));
            }
            oo_shift_u_was = shift_u;
            {
                static bool s_repair_was = false;
                const bool ctrl = glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
                                  glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS;
                const bool repair = ctrl && shift && glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS;
                if (repair && !s_repair_was) bus_repair(b);
                s_repair_was = repair;
            }
            // The cab's [mouseevent]s (buttons, switches, door taps): a click on such a mesh fires its trigger and
            // letting go its `_off`, as Omsi.exe does - the same path as a key (oo_key). Before, a click in the cab
            // reached nothing (the editor's FFI had no way to them).
            {
                static bool s_me_lmb_was = false;
                static std::string s_me_held;
                const bool lmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
                if (lmb && !s_me_lmb_was && !ImGui::GetIO().WantCaptureMouse && b.oo) {
                    static std::vector<std::size_t> s_cab;
                    s_cab.clear();
                    for (const auto ch : b.chunks)
                        if (ch != kNoChunk) s_cab.push_back(ch);
                    for (const auto ch : b.sec_chunks)
                        if (ch != kNoChunk) s_cab.push_back(ch);
                    float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
                    input::cursor_to_framebuffer(window, mx, my, fw, fh);
                    float wvp[16]{};
                    camera.build_world_view_proj(fh > 0.f ? fw / fh : 1.6f, wvp);
                    if (!s_cab.empty())
                        if (const auto hit = renderer.pick_chunk(mx, my, static_cast<std::uint32_t>(fw), static_cast<std::uint32_t>(fh),
                                                                 wvp, true, s_cab.data(), s_cab.size()))
                            if (const auto me = renderer.chunk_mouseevent(*hit); me && !me->empty()) {
                                s_me_held = *me;
                                log::info("omsi bus mouseevent " + s_me_held);
                                oo_key(b.oo, s_me_held.c_str(), 1);
                            }
                } else if (!lmb && s_me_lmb_was && !s_me_held.empty()) {
                    if (b.oo) oo_key(b.oo, s_me_held.c_str(), 0);
                    s_me_held.clear();
                }
                s_me_lmb_was = lmb;
            }
            const bool o_now = editor_keys_live_for_bus() && glfwGetKey(window, GLFW_KEY_O) == GLFW_PRESS;
            if (o_now && !mouse_drive.o_was) {
                mouse_drive.on = !mouse_drive.on;
                mouse_drive.fade = 1.f;
                log::info(std::string("omsi bus: mouse driving ") + (mouse_drive.on ? "ON" : "OFF"));
                panel.set_status(mouse_drive.on ? omsi::ui::i18n::tr_lit("OMSI bus: manejo con mouse (O) - cursor: izq/der direccion, arriba acelera, abajo frena")
                                                : omsi::ui::i18n::tr_lit("OMSI bus: manejo con teclado"));
                if (!mouse_drive.on) oo_set_analog(b.oo, 0, 0.f, 0.f, 0.f);
            }
            mouse_drive.o_was = o_now;
            static bool p_was = false;
            const bool p_now = editor_keys_live_for_bus() && glfwGetKey(window, GLFW_KEY_P) == GLFW_PRESS && // (P alone: the pause)
                               (shift || glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS);
            const bool i_now = editor_keys_live_for_bus() && glfwGetKey(window, GLFW_KEY_I) == GLFW_PRESS;
            static bool i_was = false;
            if (i_now && !i_was) {
                bus_ai_paths_visible = !bus_ai_paths_visible;
                if (!bus_ai_paths_visible) ai_highlight(false);
                panel.set_status(bus_ai_paths_visible ? omsi::ui::i18n::tr_lit("OMSI bus: paths de IA visibles (I)") : omsi::ui::i18n::tr_lit("OMSI bus: paths de IA ocultos (I)"));
            }
            i_was = i_now;
            if (p_now && !p_was && !shift && !autopilot.on) {
                if (ai_start(b)) {
                    autopilot = BusAutopilot{};
                    autopilot.on = true;
                    autopilot.ai = true;
                    autopilot.t = 100.f;
                    panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: maneja como la IA por los paths (Ctrl+P para soltar, I muestra los paths)"));
                    log::info("ai drive: on from lane " + std::to_string(ai_drive.plan.front().path));
                } else {
                    panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: no hay ningun path de vehiculos bajo el bus"));
                    log::warn("ai drive: no vehicle lane under the bus");
                }
            } else if (p_now && !p_was && (shift || autopilot.on)) {
                if (autopilot.on) {
                    ai_highlight(false);
                    autopilot = BusAutopilot{};
                    oo_set_analog(b.oo, 0, 0.f, 0.f, 0.f);
                    panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: piloto de track apagado (Ctrl+P)"));
                    log::info("track drive: off");
                } else {
                    std::size_t entry = 0;
                    const int t = track_under(b.x, b.y, entry);
                    if (t < 0 && !omsi::tt::global_tt_man().loaded) {
                        panel.set_status(omsi::ui::i18n::tr_lit("Leyendo los horarios del mapa..."));
                    } else if (t < 0) {
                        panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: no hay ningun track (TTData) bajo el bus"));
                        log::warn("track drive: no track within 6 m of the bus");
                    } else {
                        autopilot = BusAutopilot{};
                        autopilot.on = true;
                        autopilot.track = t;
                        autopilot.next_entry = entry;
                        autopilot.t = 100.f; // no start-up wait: the bus is running
                        extend_route();
                        const auto& name = omsi::tt::global_tt_man().data.tracks[static_cast<std::size_t>(t)].name;
                        panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: siguiendo el track ") + name + omsi::ui::i18n::tr_lit(" (Ctrl+P para soltar)"));
                        log::info("track drive: following '" + name + "' from entry " + std::to_string(entry) + ", route " +
                                  std::to_string(autopilot.route.size()) + " points");
                    }
                }
            }
            p_was = p_now;
            if (mouse_drive.on && !autopilot.on) {
                double cx = 0.0, cy = 0.0;
                int w = 1, h = 1;
                glfwGetCursorPos(window, &cx, &cy);
                glfwGetWindowSize(window, &w, &h);
                // looking round or zooming with the mouse leaves the wheel and the pedals where they were; the cursor
                // goes back there afterwards
                const bool looking = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS ||
                                     glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
                if (!looking && mouse_drive.looking) {
                    glfwSetCursorPos(window, mouse_drive.px, mouse_drive.py);
                    camera.reset_mouse();
                } else if (!looking) {
                    mouse_drive.px = std::clamp(cx, 0.0, static_cast<double>(w));
                    mouse_drive.py = std::clamp(cy, 0.0, static_cast<double>(h));
                }
                mouse_drive.looking = looking;
                cx = mouse_drive.px;
                cy = mouse_drive.py;
                OoStatus mst{};
                oo_status(b.oo, &mst);
                mouse_drive.kmh += (std::fabs(mst.speed_kmh) - mouse_drive.kmh) * (1.f - std::exp(-dt / 0.4f));
                const float target = std::clamp(
                    (2.f * static_cast<float>(cx) / (std::max)(w, 1) - 1.f) / (std::max)(mouse_drive.kmh / 10.f, 1.f), -1.f, 1.f);
                const float y = std::clamp(2.f * static_cast<float>(cy) / (std::max)(h, 1) - 1.f, -1.f, 1.f);
                const float pt = (std::min)((std::max)(-y, 0.f), 1.f), pb = (std::min)((std::max)(y, 0.f), 1.f);
                const float k = mouse_drive.fade > 0.f ? std::exp(-0.6931472f / mouse_drive.fade * dt) : std::exp(-dt / 0.06f);
                mouse_drive.steer = target + (mouse_drive.steer - target) * k;
                mouse_drive.thr = pt + (mouse_drive.thr - pt) * k;
                mouse_drive.brk = pb + (mouse_drive.brk - pb) * k;
                if (std::fabs(mouse_drive.thr - pt) < 1e-4f) mouse_drive.thr = pt;
                if (std::fabs(mouse_drive.brk - pb) < 1e-4f) mouse_drive.brk = pb;
                mouse_drive.fade = (std::max)(mouse_drive.fade - dt, 0.f);
                oo_set_analog(b.oo, 1, mouse_drive.thr, mouse_drive.brk, mouse_drive.steer);
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                if (oo_arrow_was[i]) oo_key(b.oo, kArrowAction[i], 0);
                oo_arrow_was[i] = false;
            }
        }

        bus_lap(3);
        // A road or the terrain changed under the bus (edited while it stands or drives there): its heights are read
        // again. The cache only knew of [surface] objects, and the bus stayed sunk in the road as it had been.
        b.ground_fp_t += dt;
        if (b.ground_fp_t > 0.2f && !stream_lists_job) {
            b.ground_fp_t = 0.f;
            refresh_bus_cands(b.x, b.y); // (a load has put them elsewhere in the list)
            std::uint64_t fp = 1469598103934665603ull, roads_fp = 0; // (the roads summed: a load puts them in another order)
            const auto mix = [&](float v) {
                std::uint32_t u = 0;
                std::memcpy(&u, &v, sizeof(u));
                fp = (fp ^ u) * 1099511628211ull;
            };
            for (const auto& c : bus_spl_cands) {
                if (c.idx >= edit_splines.size()) continue;
                const auto& s = edit_splines[c.idx];
                if (std::fabs(s.position.x - b.x) > 60.f + s.length || std::fabs(s.position.y - b.y) > 60.f + s.length) continue;
                fp = 1469598103934665603ull;
                for (const float v : {s.position.x, s.position.y, s.position.z, s.heading_deg, s.length, s.radius, s.start_grad, s.end_grad,
                                      s.delta_height, s.cant_start, s.cant_end, s.skew_start, s.skew_end})
                    mix(v);
                roads_fp += (fp ^ std::hash<std::string>{}(omsi::path_text(s.sli_path))) * 1099511628211ull;
            }
            fp = (1469598103934665603ull ^ roads_fp) * 1099511628211ull;
            static std::int64_t s_at = 0;
            static OmsiBusInst* s_of = nullptr;
            const int cx = static_cast<int>(std::floor(b.x / 6.f)), cy = static_cast<int>(std::floor(b.y / 6.f));
            for (int i = -2; i <= 2; ++i)
                for (int j = -2; j <= 2; ++j) mix(sample_terrain_editor_xy((cx + i) * 6.f, (cy + j) * 6.f));
            const std::int64_t at = (static_cast<std::int64_t>(cx) << 32) ^ static_cast<std::uint32_t>(cy);
            // (driving on, other roads and other terrain points come into it: only a change seen from one spot counts)
            if (s_at == at && s_of == &b && fp != b.ground_fp) {
                b.ground_cache.clear();
                ground_cell_cands.clear();
                bus_cand_cx = 1e30f; // (another .sli may carry another profile)
                b.ground_new = true;
                ++surface_gen;       // (the AI cars' heights too)
                surface_full_gen = surface_gen;
                b.obst_age = 1e9f;
                log::info("omsi bus: the ground round the bus changed, its heights are read again");
            }
            s_at = at;
            s_of = &b;
            b.ground_fp = fp;
        }
        {
            const float v = std::fabs(bus_var(b, "Velocity", 0.f)); // km/h
            const float cell = !panel.imgui_state().gfx.bus_tyre_fine ? 0.25f : v < 30.f ? 0.125f : v > 40.f ? 0.25f : b.ground_cell;
            if (cell != b.ground_cell) {
                b.ground_cell = cell;
                b.ground_cache.clear();
            }
        }
        // obstacles: gathered again only after the bus moved 1 m / turned 3 deg, or each 2 s
        b.obst_age += dt;
        if (std::hypot(b.x - b.obst_x, b.y - b.obst_y) > 1.f || std::fabs(b.heading_deg - b.obst_h) > 3.f ||
            b.obst_age > 2.f) {
            gather_bus_surfaces(b);
            static const bool no_obstacles = std::getenv("OMSI_BUS_NO_OBSTACLES") != nullptr;
            if (no_obstacles || !panel.imgui_state().col_bus_objects) bus_obstacles.clear(); // Vista > Colisiones
            else gather_bus_obstacles(b);
            oo_boxes.clear();
            for (std::size_t k = 0; k < parked_buses.size(); ++k) { // (the other buses on the map)
                const auto& q = *parked_buses[k];
                if (std::fabs(q.x - b.x) > 60.f || std::fabs(q.y - b.y) > 60.f) continue;
                const double hr = q.heading_deg * 0.017453292519943295;
                oo_boxes.push_back(OoBox{q.x + std::sin(hr) * q.doc.bbox_offset_y, q.y + std::cos(hr) * q.doc.bbox_offset_y, q.doc.bbox_half_x,
                                         q.doc.bbox_half_y, hr, q.z + 0.2, q.z + q.doc.bbox_half_z * 2.0, -900 - static_cast<int>(k), 0.f, 0.f});
                for (const auto& r : bus_rear_boxes(q)) // (its rear sections)
                    oo_boxes.push_back(OoBox{r.center.x, r.center.y, r.half.x, r.half.y, r.heading, r.z0 + 0.2, r.z1, -900 - static_cast<int>(k), 0.f, 0.f});
            }
            online_boxes(oo_boxes, b.x, b.y);
            for (const auto& o : bus_obstacles)
                {
                OoBox ob{o.center.x, o.center.y, o.half.x, o.half.y, o.heading, o.z0, o.z1, o.id, 0.f, 0.f};
                if (const auto pit = bus_poles.find(static_cast<std::int32_t>(o.id)); pit != bus_poles.end()) {
                    ob.pole_mass_t = pit->second.first;
                    ob.pole_load_kn = pit->second.second;
                }
                oo_boxes.push_back(ob);
            }
            oo_set_obstacles(b.oo, oo_boxes.data(), oo_boxes.size());
            // the tyres meet kerbs / steps as walls only when asked (Vista > Colisiones)
            oo_set_wheel_walls(b.oo, panel.imgui_state().col_bus_wheel_walls ? 1 : 0);
            oo_set_crash_damage(b.oo, panel.imgui_state().gfx.bus_damage ? 1 : 0);
            if (const int precise = panel.imgui_state().gfx.bus_precise ? 1 : 0; precise != b.precise_on) {
                b.precise_on = precise;
                const auto t0 = std::chrono::steady_clock::now();
                const int outlines = oo_set_precise_collision(b.oo, precise);
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                log::info("omsi bus: precise collision " + std::string(precise ? "on, " : "off, ") + std::to_string(outlines) + " outlines, " +
                          std::to_string(ms) + " ms");
            }
            b.obst_x = b.x;
            b.obst_y = b.y;
            b.obst_h = b.heading_deg;
            b.obst_age = 0.f;
        }
        // (the AI cars it meets: oo_meet_traffic, with every step of the traffic)

        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        float fx = camera.target_x - ex, fy = camera.target_y - ey, fz = camera.target_z - ez;
        if (std::fabs(fx) + std::fabs(fy) + std::fabs(fz) < 1e-4f) fy = 1.f;
        b.oo_ground_hint = b.z + 3.f;
        if (b.waiting_stream) {
            // the tiles around the spawn are still coming in: the bus waits (ground, objects, paths)
            static float wait_t = 0.f;
            wait_t += dt;
            // (8 s at most: with a wide view radius the streamer is hardly ever idle, and held 30 s the bus
            //  looked dead - no start-up, no throttle; the tiles at the spawn come first and are in by then)
            if (!stream_busy() || wait_t > 8.f) {
                b.waiting_stream = false;
                b.ground_cache.clear();
                if (bus_ep_pending) {
                    // (an entrypoint teleport: now that the ground there is in, stand on it)
                    const auto [px, py, ph] = *bus_ep_pending;
                    bus_ep_pending.reset();
                    const float gz = bus_stand_height(px, py, b.z + 50.f);
                    oo_teleport(b.oo, px, py, gz, ph);
                    b.z = gz;
                }
                gather_bus_surfaces(b); // (the roads that came in since they were last looked for)
                b.ground_new = true;
                b.obst_age = 1e9f;
                ai_net.cx = 1e9f;
                log::info("omsi bus: surroundings loaded after " + std::to_string(wait_t) + " s");
                wait_t = 0.f;
                panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: listo"));
            } else {
                panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: cargando el mapa alrededor..."));
                update_bus_pose(b, dt);
                if (drive) apply_bus_camera(b);
                update_bus_mirrors(b);
                return;
            }
        }
        b.age += dt;
        {
            // diagnostics: openOMSI's sound report every 10 s; a sudden stop (ground step or obstacle)
            static float report_t = 0.f, last_kmh = 0.f, stuck_t = 0.f;
            report_t += dt;
            if (report_t > 10.f) {
                report_t = 0.f;
                oo_sound_report(b.oo);
            }
            OoStatus st{};
            oo_status(b.oo, &st);
            const float h = b.heading_deg * 3.14159265f / 180.f;
            const auto ground_ahead = [&]() {
                std::string prof = "ground ahead (m: z):";
                for (float d = 0.f; d <= 12.f; d += 1.f) {
                    const float gx = b.x + std::sin(h) * (d + 4.f), gy = b.y + std::cos(h) * (d + 4.f);
                    prof += " " + std::to_string(static_cast<int>(d)) + ":" + std::to_string(b.ground_fn(gx, gy, b.z + 3.f)).substr(0, 6);
                }
                return prof;
            };
            if (last_kmh > 12.f && st.speed_kmh < last_kmh - 8.f)
                log::warn("omsi bus: sudden stop " + std::to_string(last_kmh) + " -> " + std::to_string(st.speed_kmh) +
                          " km/h at (" + std::to_string(b.x) + "," + std::to_string(b.y) + "," + std::to_string(b.z) + "); " +
                          ground_ahead() + "; obstacles near: " + std::to_string(oo_boxes.size()));
            if (last_kmh > 12.f && st.speed_kmh < last_kmh - 8.f) oo_debug_wheels(b.oo);
            last_kmh = st.speed_kmh;
            stuck_t = ((st.throttle > 0.5f || (autopilot.on && b.age > 25.f)) && std::fabs(st.speed_kmh) < 0.5f && st.engine_running)
                          ? stuck_t + dt
                          : 0.f;
            if (stuck_t > 3.f) {
                oo_debug_wheels(b.oo);
                stuck_t = -1000.f; // once
                std::string touching = "omsi bus: stuck with throttle; " + ground_ahead() + "; touching:";
                const float bbb[6] = {b.doc.bbox_half_x * 2.f + 0.6f, b.doc.bbox_half_y * 2.f + 0.6f, b.doc.bbox_half_z * 2.f,
                                      b.doc.bbox_center_x, b.doc.bbox_offset_y, b.doc.bbox_center_z};
                const auto me = omsi::vehicle::Obb::from_box(bbb, omsi::vehicle::Vec3d{b.x, b.y, b.z}, b.heading_deg);
                int shown = 0;
                for (const auto& o : bus_obstacles) {
                    if (!me.overlaps(o) || shown >= 8) continue;
                    ++shown;
                    std::string name = "?";
                    for (const auto& eo : edit_objects)
                        if (eo.id == o.id) {
                            name = omsi::path_text(eo.sco_path.filename());
                            break;
                        }
                    touching += " [" + name + " id=" + std::to_string(o.id) + " half=" + std::to_string(o.half.x).substr(0, 5) + "x" +
                            std::to_string(o.half.y).substr(0, 5) + " z=" + std::to_string(o.z0).substr(0, 6) + ".." +
                            std::to_string(o.z1).substr(0, 6) + "]";
                }
                log::warn(touching);
            }
        }
        if (!b.session_checked && b.age > 2.f) {
            b.session_checked = true;
            omsi::JobSystem::global().submit([] { (void)omsi::sound::restore_app_session_volume(); }, omsi::JobSystem::Priority::Low);
        }
        run_autopilot(b, dt);
        bus_lap(4);
        // real time in fixed steps of at most 1/30 s (openOMSI's frame), so a slow editor frame does
        // not slow the bus down; at most 6 steps a frame
        b.oo_time_acc = (std::min)(b.oo_time_acc + dt, 0.2f);
        int steps = 0;
        const auto tick_t0 = std::chrono::steady_clock::now();
        {
            // the road: wet while it rains (dries a few minutes after), under snow while it snows
            static float s_street = 0.f;
            const float want = bus_weather_rate > 0.01f ? (bus_weather_type > 1.5f ? 2.f : 1.f) : 0.f;
            const float rate = want > s_street ? 1.f / 30.f : 1.f / 240.f;
            s_street += (std::clamp)(want - s_street, -rate * dt, rate * dt);
            oo_set_weather(b.oo, bus_weather_type, bus_weather_rate, s_street);
            oo_set_time(b.oo, static_cast<double>(panel.imgui_state().sim_hour) * 3600.0); // (its clocks said nine in the morning at any hour)
            oo_set_air(b.oo, bus_air_temp, bus_air_dew, bus_air_wind[0], bus_air_wind[1]);
            bus_windows(b, dt);
        }
        bus_wheels_detected(b);
        bus_wheels_sync(b);
        bus_scene_refresh(b, b.ground_new);
        if (!stream_lists_job) b.ground_new = false; // (not looked at meanwhile: due yet)
        bus_tyres_frame(b, true);
        bus_tracks_feed(b);
        while (b.oo_time_acc > 1e-4f && steps < 6) {
            const float h = (std::min)(b.oo_time_acc, 1.f / 30.f);
            bus_susp_before(b);
            oo_tick(b.oo, h, ex, ey, ez, fx, fy, fz);
            bus_susp_read(b, h);
            b.oo_time_acc -= h;
            ++steps;
        }
        static float tick_ms_max = 0.f;
        tick_ms_max = (std::max)(tick_ms_max, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - tick_t0).count());

        double pose[6]{};
        oo_pose(b.oo, pose);
        oo_body_matrix(b.oo, b.oo_body);
        b.pos_x = pose[0];
        b.pos_y = pose[1];
        b.x = static_cast<float>(pose[0]);
        b.y = static_cast<float>(pose[1]);
        b.z = static_cast<float>(pose[2]);
        b.heading_deg = static_cast<float>(pose[3]);
        b.ground_z = bus_ground(b.x, b.y, b.z + 0.9f, 0.f);
        bus_susp_show(b, dt);

        {
            static float state_log_t = 0.f;
            static int running_was = -1;
            static int autostart_was = -1;
            state_log_t += dt;
            OoStatus st{};
            oo_status(b.oo, &st);
            if (state_log_t >= 2.f || st.engine_running != running_was || st.autostart_running != autostart_was) {
                state_log_t = 0.f;
                log::info("omsi bus state running=" + std::to_string(st.engine_running) + " rpm=" +
                          std::to_string(st.engine_rpm) + " v_kmh=" + std::to_string(st.speed_kmh) +
                          " power=" + std::to_string(st.power_on) + " autostart=" + std::to_string(st.autostart_running) +
                          " thr=" + std::to_string(st.throttle) + " brk=" + std::to_string(st.brake) +
                          " steer=" + std::to_string(st.steering) + " voices=" + std::to_string(st.voices) +
                          " audio=" + std::to_string(st.audio_ok) + " sim_ms_max=" + std::to_string(tick_ms_max) +
                          " ground_cache=" + std::to_string(b.ground_cache.size()) + " obstacles=" +
                          std::to_string(oo_boxes.size()) + " bus=(" + std::to_string(b.x) + "," + std::to_string(b.y) + "," +
                          std::to_string(b.z) + ") ear=(" + std::to_string(ex) + "," + std::to_string(ey) + "," +
                          std::to_string(ez) + ")");
                tick_ms_max = 0.f;
                if (drive && st.autostart_running == 0 && autostart_was == 1)
                    panel.set_status(st.engine_running ? omsi::ui::i18n::tr_lit("OMSI bus: motor en marcha - Num8/arriba para acelerar")
                                                       : omsi::ui::i18n::tr_lit("OMSI bus: no arranco - Shift+U para reintentar"));
            }
            running_was = st.engine_running;
            autostart_was = st.autostart_running;
        }

        bus_lap(5);
        // (openOMSI poses the meshes; the editor's own animator worked them all out again and nobody looked)
        if (!b.oo) b.anim.update(b.model, dt, [&](const std::string& name) { return bus_var(b, name, 0.f); });
        update_bus_pose(b, dt);
        bus_wheels_deform(b);
        if (drive) apply_bus_camera(b);
        // FEDITOR_TRACE_BUS=<file> (tests): a line per picture - clock, step, place, heading, pitch, bank, km/h, the camera's eye
        if (static const char* const s_trace = std::getenv("FEDITOR_TRACE_BUS"); s_trace && *s_trace && drive) {
            static std::FILE* const s_trace_f = std::fopen(s_trace, "wb");
            static double s_trace_t = 0.0;
            static int s_trace_n = 0;
            s_trace_t += dt;
            if (s_trace_f) {
                OoStatus ts{};
                oo_status(b.oo, &ts);
                float tx = 0.f, ty = 0.f, tz = 0.f;
                camera.eye_position(tx, ty, tz);
                std::fprintf(s_trace_f, "%.4f %.5f %.4f %.4f %.4f %.4f %.4f %.4f %.2f %.4f %.4f %.4f\n", s_trace_t, static_cast<double>(dt), pose[0],
                             pose[1], pose[2], pose[3], pose[4], pose[5], static_cast<double>(ts.speed_kmh), static_cast<double>(tx),
                             static_cast<double>(ty), static_cast<double>(tz));
                if (++s_trace_n % 60 == 0) std::fflush(s_trace_f);
            }
        }
        update_bus_mirrors(b);
        bus_lap(6);
    };

    // Bus spawn in two steps: its model and every coupled section's (.o3d, textures) are read and decoded on a
    // worker, then the bus is put up from the warm caches - read at once on the main thread, the HH AGG300
    // froze the editor for seconds.
    struct PendingBusSpawn {
        std::string file;
        std::shared_ptr<std::atomic<bool>> done;
        std::shared_ptr<std::vector<omsi::model_cfg::ModelCfgDocument>> models; // the train's parts, read on the worker
        std::size_t model_i = 0, mesh_i = 0;                                   // upload progress
        std::array<float, 4> pose{};                                           // x, y, ground z, heading
        std::shared_ptr<std::atomic<OoBus*>> oo;                               // made on the worker
        bool keep = false;                                                     // the bus there now stays on the map
        bool swap = false; // in the middle of a trip: it takes the place of the bus being driven
    };
    // --- several buses: one is driven (omsi_bus), the others stand where they were left (parked_buses) ---
    std::optional<PendingBusSpawn> pending_bus_spawn;
    bool bus_spawn_keep_next = false;
    std::function<void(std::string)> request_spawn_fn;
    std::function<bool()> coop_walk_active_ref = [] { return false; }; // (set where the pedestrian is)
    auto bus_release = [&](OmsiBusInst& b) {
        for (const auto ch : b.chunks)
            if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
        for (const auto ch : b.sec_chunks)
            if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
    };
    auto park_current_bus = [&]() {
        if (!omsi_bus) return;
        if (bus_drive_active) exit_bus_drive();
        set_sim_paused(false);
        drive_resume.valid = false;
        renderer.set_mirror_views(nullptr, 0, -1);
        if (omsi_bus->oo) {
            for (const char* a : {"throttle", "brake", "steering_left", "steering_right"}) oo_key(omsi_bus->oo, a, 0);
            oo_set_analog(omsi_bus->oo, 1, 0.f, 1.f, 0.f); // (held by its brake: left in gear it would creep away)
            oo_set_obstacles(omsi_bus->oo, nullptr, 0);
            oo_set_physics_thread(omsi_bus->oo, 0); // (standing about it is stepped now and then, with the picture)
        }
        parked_buses.push_back(std::move(omsi_bus));
    };
    auto bus_make_current = [&](std::size_t i, bool drive) {
        if (i >= parked_buses.size()) return;
        auto b = std::move(parked_buses[i]);
        parked_buses.erase(parked_buses.begin() + static_cast<std::ptrdiff_t>(i));
        park_current_bus();
        omsi_bus = std::move(b);
        if (omsi_bus->oo) oo_set_analog(omsi_bus->oo, 0, 0.f, 0.f, 0.f);
        bus_wheels_switch(*omsi_bus);
        omsi_bus->ground_new = true;
        omsi_bus->obst_age = 1e9f;
        omsi_bus->oo_time_acc = 0.f;
        bus_cam_driver_idx = (std::max)(0, omsi_bus->doc.std_driver_camera_index);
        bus_cam_pax_idx = 0;
        if (drive) {
            bus_drive_active = true;
            camera.editor_nav = false;
            bus_cam_mode = 1;
            bus_cam_need_snap = true;
            apply_bus_camera(*omsi_bus);
        }
        log::info("omsi bus: now '" + omsi_bus->bus_file + "', " + std::to_string(parked_buses.size()) + " more on the map");
    };
    auto parked_bus_step = [&](OmsiBusInst& b, float dt) {
        if (!b.oo) return;
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        float fx = camera.target_x - ex, fy = camera.target_y - ey, fz = camera.target_z - ez;
        if (std::fabs(fx) + std::fabs(fy) + std::fabs(fz) < 1e-4f) fy = 1.f;
        b.oo_ground_hint = b.z + 3.f;
        bus_wheels_detected(b);
        bus_wheels_sync(b);
        bus_tyres_frame(b, false);
        for (float left = (std::min)(dt, 0.1f); left > 1e-4f; left -= 1.f / 30.f)
            oo_tick(b.oo, (std::min)(left, 1.f / 30.f), ex, ey, ez, fx, fy, fz);
        double pose[6]{};
        oo_pose(b.oo, pose);
        oo_body_matrix(b.oo, b.oo_body);
        b.susp_off = 0.f;
        b.pos_x = pose[0];
        b.pos_y = pose[1];
        b.x = static_cast<float>(pose[0]);
        b.y = static_cast<float>(pose[1]);
        b.z = static_cast<float>(pose[2]);
        b.heading_deg = static_cast<float>(pose[3]);
        update_bus_pose(b, dt);
        bus_wheels_deform(b);
    };
    // One of them a frame (each at its own real pace), only within earshot; further off they stand still.
    std::size_t parked_next = 0;
    auto tick_parked_buses = [&](float dt) {
        if (parked_buses.empty()) return;
        for (auto& p : parked_buses) p->oo_time_acc = (std::min)(p->oo_time_acc + dt, 0.1f);
        parked_next = (parked_next + 1) % parked_buses.size();
        auto& b = *parked_buses[parked_next];
        if (std::hypot(b.x - camera.target_x, b.y - camera.target_y) > 120.f) return;
        parked_bus_step(b, b.oo_time_acc);
        b.oo_time_acc = 0.f;
    };
    auto parked_bus_near = [&](float x, float y, float z) -> int { // the one a pedestrian stands next to
        for (std::size_t i = 0; i < parked_buses.size(); ++i) {
            const auto& b = *parked_buses[i];
            const float h = b.heading_deg * 3.14159265f / 180.f, dx = x - b.x, dy = y - b.y;
            const float lx = dx * std::cos(h) - dy * std::sin(h), ly = dx * std::sin(h) + dy * std::cos(h) - b.doc.bbox_offset_y;
            if (std::fabs(lx) < b.doc.bbox_half_x + 2.5f && std::fabs(ly) < b.doc.bbox_half_y + 2.5f && std::fabs(z - b.z) < 4.f)
                return static_cast<int>(i);
        }
        return -1;
    };
    // Vista: the "Buses" window, and a bus carried with the mouse over the map (never saved with it).
    OmsiBusInst* bus_carry = nullptr;
    bool bus_carry_fresh = false;
    std::array<float, 4> bus_carry_from{};
    auto bus_put_at = [&](OmsiBusInst& b, float x, float y, float z, float hd) {
        if (b.oo) oo_teleport(b.oo, x, y, z, hd);
        b.x = x;
        b.y = y;
        b.z = z;
        b.heading_deg = hd;
        b.obst_age = 1e9f;
        if (&b != omsi_bus.get()) parked_bus_step(b, 1.f / 60.f);
    };
    auto buses_frame = [&]() {
        auto& st = panel.imgui_state();
        std::vector<OmsiBusInst*> all;
        if (omsi_bus) all.push_back(omsi_bus.get());
        for (auto& p : parked_buses) all.push_back(p.get());
        if (std::find(all.begin(), all.end(), bus_carry) == all.end()) bus_carry = nullptr;
        if (bus_drive_active) bus_carry = nullptr;
        const auto chunks_of = [&](const OmsiBusInst& b, std::vector<std::size_t>& out) {
            for (const auto ch : b.chunks)
                if (ch != kNoChunk) out.push_back(ch);
            for (const auto ch : b.sec_chunks)
                if (ch != kNoChunk) out.push_back(ch);
        };
        // the bus under the mouse can be taken with a click while the window is open (in the editor, not on foot)
        static bool s_shield = false;
        const bool may_grab = st.buses_window && !bus_drive_active && camera.editor_nav && !coop_walk_active_ref();
        OmsiBusInst* under = nullptr;
        float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
        if (may_grab || bus_carry) {
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            camera.build_world_view_proj(fh > 0.f ? fw / fh : 1.6f, wvp);
        }
        if (may_grab && !bus_carry && (!ImGui::GetIO().WantCaptureMouse || s_shield) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle) &&
            !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            float best = 1e30f;
            for (auto* b : all) {
                std::vector<std::size_t> ch;
                chunks_of(*b, ch);
                float t = 1e30f;
                if (!ch.empty() && renderer.pick_chunk(mx, my, static_cast<std::uint32_t>(fw), static_cast<std::uint32_t>(fh), wvp, false,
                                                       ch.data(), ch.size(), &t) && t < best) {
                    best = t;
                    under = b;
                }
            }
        }
        // (an invisible sheet over the view: these clicks are for the bus, the editor must not select what is behind it)
        s_shield = bus_carry || under;
        if (s_shield) {
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(vp->Pos);
            ImGui::SetNextWindowSize(vp->Size);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
            ImGui::Begin("##bus_carry_sheet", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
            const bool over = ImGui::IsWindowHovered();
            if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (over && !bus_carry && under)
                ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Clic: levantar este bus y moverlo"));
            const bool click = over && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            if (bus_carry && over) {
                auto& b = *bus_carry;
                // where the mouse meets the ground (whatever way the depth runs: the eye and a point on its ray)
                float ex = 0.f, ey = 0.f, ez = 0.f;
                camera.eye_position(ex, ey, ez);
                XMFLOAT4X4 m{};
                std::memcpy(&m, wvp, sizeof(m));
                XMVECTOR det{};
                XMFLOAT4 p{};
                XMStoreFloat4(&p, XMVector4Transform(XMVectorSet(mx / fw * 2.f - 1.f, 1.f - my / fh * 2.f, 0.5f, 1.f),
                                                     XMMatrixInverse(&det, XMMatrixTranspose(XMLoadFloat4x4(&m)))));
                if (std::fabs(p.w) > 1e-9f) {
                    float dx = p.x / p.w - ex, dy = p.y / p.w - ey, dz = p.z / p.w - ez;
                    const float l = (std::max)(1e-6f, std::sqrt(dx * dx + dy * dy + dz * dz));
                    dx /= l, dy /= l, dz /= l;
                    std::vector<std::size_t> excl;
                    chunks_of(b, excl);
                    float t = 0.f;
                    if (renderer.pick_surface_hit_z(ex, ey, ez, dx, dy, dz, excl.data(), excl.size(), &t) && t > 0.f && t < 600.f) {
                        const float x = ex + dx * t, y = ey + dy * t;
                        const float step = ImGui::GetIO().KeyShift ? 1.f : 5.f;
                        bus_put_at(b, x, y, bus_ground(x, y, ez + dz * t + 1.5f), b.heading_deg + ImGui::GetIO().MouseWheel * step);
                    }
                }
                if (click && !bus_carry_fresh) {
                    bus_carry = nullptr;
                    panel.set_status(omsi::ui::i18n::tr_lit("Bus colocado"));
                }
            } else if (click && under) {
                bus_carry = under;
                bus_carry_from = {under->x, under->y, under->z, under->heading_deg};
                panel.set_status(omsi::ui::i18n::tr_lit("Llevando el bus: rueda = girar, clic = soltar, Esc = volver a donde estaba"));
            }
            ImGui::End();
            ImGui::PopStyleVar();
        }
        bus_carry_fresh = false;
        if (bus_carry && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            bus_put_at(*bus_carry, bus_carry_from[0], bus_carry_from[1], bus_carry_from[2], bus_carry_from[3]);
            bus_carry = nullptr;
        }
        if (!st.buses_window) return;
        ImGui::SetNextWindowSize(ImVec2(470.f, 300.f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin((std::string(omsi::ui::i18n::tr_lit("Buses en el mapa")) + "###buses_window").c_str(), &st.buses_window)) {
            ImGui::End();
            return;
        }
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Agregar bus…"))) {
            ui::open_bus_picker_add(editor_ui_settings.last_omsi_bus);
        }
        if (!editor_ui_settings.last_omsi_bus.empty()) {
            ImGui::SameLine();
            if (ImGui::Button(omsi::ui::i18n::tr_lit("Agregar otro igual"))) {
                bus_spawn_keep_next = true;
                request_spawn_fn(editor_ui_settings.last_omsi_bus);
            }
        }
        if (pending_bus_spawn) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Cargando…"));
        }
        if (omsi_bus && omsi_bus->oo) {
            if (ImGui::Button(omsi::ui::i18n::tr_lit("Crear .hof del mapa para este bus"))) {
                const auto hof = omsi_bus->doc.bus_dir / (cfg.global.root.filename().wstring() + L".hof");
                omsi::tt::HofCount n;
                if (omsi::tt::write_map_hof(cfg.global.root, hof, &n)) {
                    const auto mu8 = cfg.global.root.u8string();
                    const std::string mdir(mu8.begin(), mu8.end());
                    (void)oo_bus_set_depot(omsi_bus->oo, mdir.c_str(), "", "");
                    char t[200];
                    std::snprintf(t, sizeof(t), omsi::ui::i18n::tr_lit(".hof creado: %d destinos, %d paradas, %d recorridos"), n.termini, n.stops, n.routes);
                    panel.set_status(t);
                    log::info("hof written: " + omsi::path_text(hof));
                } else {
                    panel.set_status(omsi::ui::i18n::tr_lit("No se creó el .hof: el mapa no tiene horarios, o ya hay uno con ese nombre hecho por otra persona"));
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Arma los destinos, paradas y recorridos para los carteles y el IBIS desde los horarios del mapa,\n"
                                                                "y lo guarda en la carpeta del bus. Nunca pisa un .hof que no haya hecho Feditor."));
        }
        if (omsi_bus && omsi_bus->oo) {
            ImGui::SameLine();
            if (ImGui::Button(omsi::ui::i18n::tr_lit("Volante y mandos…"))) {
                ui::g_settings_page_request = 6;
                st.options_editor_open = true;
            }
            if (ImGui::CollapsingHeader(omsi::ui::i18n::tr_lit("Presión de las ruedas (PSI)"))) bus_psi_panel(*omsi_bus);
        }
        ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Son solo para manejar: no se guardan en el mapa."));
        if (all.empty()) ImGui::TextWrapped("%s", omsi::ui::i18n::tr_lit("Todavía no hay ningún bus puesto."));
        int drive_i = -1, del_i = -1;
        if (!all.empty() && ImGui::BeginTable("##buses", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY)) {
            ImGui::TableSetupColumn("n", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("d", ImGuiTableColumnFlags_WidthFixed, 64.f);
            ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthFixed);
            for (int i = 0; i < static_cast<int>(all.size()); ++i) {
                auto& b = *all[static_cast<std::size_t>(i)];
                ImGui::PushID(i);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                const auto slash = b.bus_file.find_last_of("/\\");
                std::string name = slash == std::string::npos ? b.bus_file : b.bus_file.substr(slash + 1);
                if (name.size() > 4) name.resize(name.size() - 4);
                const bool driving = bus_drive_active && &b == omsi_bus.get();
                if (driving) ImGui::TextColored(ImVec4(0.45f, 0.9f, 0.5f, 1.f), "%s", name.c_str());
                else ImGui::TextUnformatted(name.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", b.bus_file.c_str());
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%.0f m", std::hypot(b.x - camera.target_x, b.y - camera.target_y));
                ImGui::TableNextColumn();
                ImGui::BeginDisabled(driving);
                if (ImGui::Button(omsi::ui::i18n::tr_lit("Manejar"))) drive_i = i;
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(bus_drive_active);
                if (ImGui::Button(omsi::ui::i18n::tr_lit("Ir"))) {
                    camera.target_x = b.x;
                    camera.target_y = b.y;
                    camera.target_z = b.z + 1.5f;
                    camera.radius = (std::min)(camera.radius, 25.f);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Lleva la cámara hasta el bus."));
                ImGui::SameLine();
                if (ImGui::Button(omsi::ui::i18n::tr_lit("Mover"))) {
                    bus_carry = &b;
                    bus_carry_fresh = true;
                    bus_carry_from = {b.x, b.y, b.z, b.heading_deg};
                    panel.set_status(omsi::ui::i18n::tr_lit("Llevando el bus: rueda = girar, clic = soltar, Esc = volver a donde estaba"));
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("El bus sigue al mouse: la rueda lo gira (Shift: de a poco), un clic lo deja, Esc lo devuelve.\n"
                                                                    "También podés hacer clic directo sobre el bus. Mientras manejás no se puede."));
                ImGui::SameLine();
                ImGui::BeginDisabled(b.oo == nullptr);
                if (ImGui::Button(omsi::ui::i18n::tr_lit("Reparar"))) bus_repair(b);
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Arregla lo que rompieron los choques. Manejando: Ctrl+Shift+R."));
                ImGui::SameLine();
                if (ImGui::Button(omsi::ui::i18n::tr_lit("Quitar"))) del_i = i;
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::End();
        const int base = omsi_bus ? 1 : 0;
        if (del_i >= 0) {
            bus_carry = nullptr;
            if (base == 1 && del_i == 0) {
                despawn_omsi_bus();
            } else {
                const auto k = static_cast<std::size_t>(del_i - base);
                bus_release(*parked_buses[k]);
                parked_buses.erase(parked_buses.begin() + static_cast<std::ptrdiff_t>(k));
                if (omsi_bus) omsi_bus->obst_age = 1e9f;
            }
        } else if (drive_i >= 0) {
            bus_carry = nullptr;
            if (base == 1 && drive_i == 0) {
                bus_drive_active = true;
                camera.editor_nav = false;
                bus_cam_mode = 1;
                bus_cam_need_snap = true;
                apply_bus_camera(*omsi_bus);
            } else {
                bus_make_current(static_cast<std::size_t>(drive_i - base), true);
            }
        }
    };
    request_spawn_fn = [&](std::string bus_file) {
        const bool keep = std::exchange(bus_spawn_keep_next, false);
        if (bus_file.empty() || cfg.omsi_root.empty()) {
            try_spawn_omsi_bus(bus_file);
            return;
        }
        if (pending_bus_spawn && pending_bus_spawn->file == bus_file) return;
        auto done = std::make_shared<std::atomic<bool>>(false);
        auto models = std::make_shared<std::vector<omsi::model_cfg::ModelCfgDocument>>();
        // where it goes, decided now; openOMSI's vehicle (its type, coupled parts, scripts) is made on the
        // worker too - oo_spawn took half a second of the main thread for the AGG300
        std::array<float, 4> pose{};
        // (another bus in the middle of a trip takes the place of the one being driven, the way it faces)
        const bool swap = !keep && omsi_bus && bus_drive_active && !bus_spawn_at && omsi::duty::current().active;
        if (swap) bus_spawn_at = std::array<float, 3>{omsi_bus->x, omsi_bus->y, omsi_bus->heading_deg};
        bus_spawn_rail = omsi::bus::is_train(std::filesystem::u8path(bus_file));
        bus_spawn_pose(pose[0], pose[1], pose[3]);
        if (keep) {
            // (in line behind the buses standing there, not on top of them)
            const float hr = pose[3] * 3.14159265f / 180.f;
            for (int tries = 0; tries < 12; ++tries) {
                bool hit = false;
                const auto near_it = [&](const OmsiBusInst& q) {
                    if (std::hypot(q.x - pose[0], q.y - pose[1]) < q.doc.bbox_half_y + 7.f) hit = true;
                };
                if (omsi_bus) near_it(*omsi_bus);
                for (const auto& q : parked_buses) near_it(*q);
                if (!hit) break;
                pose[0] -= std::sin(hr) * 7.f;
                pose[1] -= std::cos(hr) * 7.f;
            }
        }
        pose[2] = bus_stand_height(pose[0], pose[1], swap ? omsi_bus->z + 3.f : camera.target_z + 50.f);
        auto pre_oo = std::make_shared<std::atomic<OoBus*>>(nullptr);
        const bool with_oo = oo_ready();
        if (with_oo) oo_set_ambient(bus_air_temp, bus_air_dew);
        panel.set_status(omsi::ui::i18n::tr_lit("OMSI bus: cargando ") + omsi::path_text(std::filesystem::u8path(bus_file).filename()) + "...");
        omsi::JobSystem::global().submit(
            // (by value: the worker outlives this scope, a reference to prefetch_model_assets dangled at editor close)
            [bus_file, done, models, pose, pre_oo, with_oo, root = cfg.omsi_root, read = read_model_assets]() {
                try {
                    std::filesystem::path p = std::filesystem::u8path(bus_file);
                    if (omsi::bus::is_train(p)) { // (its cars, each kind once)
                        std::set<std::filesystem::path> had;
                        for (const auto& car : omsi::bus::train_cars(p)) {
                            if (!had.insert(car).second) continue;
                            const auto doc = omsi::bus::load_bus(car);
                            if (!doc) continue;
                            if (auto model = omsi::model_cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*doc))) {
                                read(*model, root, nullptr);
                                models->push_back(std::move(*model));
                            }
                        }
                        p.clear();
                    }
                    for (int part = 0; part < 6 && !p.empty(); ++part) {
                        const auto doc = omsi::bus::load_bus(p);
                        if (!doc) break;
                        if (auto model = omsi::model_cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*doc))) {
                            read(*model, root, nullptr);
                            models->push_back(std::move(*model));
                        }
                        std::filesystem::path next;
                        const auto lines = cfg::read_cfg_lines(p);
                        for (std::size_t i = 0; i + 1 < lines.size() && next.empty(); ++i) {
                            std::string t = lines[i];
                            while (!t.empty() && (t.back() == '\r' || t.back() == ' ' || t.back() == '	')) t.pop_back();
                            if (t != "[couple_back]") continue;
                            for (std::size_t j = i + 1; j < lines.size(); ++j) {
                                std::string f = lines[j];
                                while (!f.empty() && (f.back() == '\r' || f.back() == ' ' || f.back() == '	')) f.pop_back();
                                if (f.empty()) continue;
                                next = p.parent_path() / f;
                                break;
                            }
                        }
                        p = next;
                    }
                    if (with_oo) pre_oo->store(oo_spawn(bus_file.c_str(), pose[0], pose[1], pose[2], pose[3]));
                } catch (...) {
                }
                done->store(true, std::memory_order_release);
            },
            omsi::JobSystem::Priority::High);
        pending_bus_spawn = PendingBusSpawn{bus_file, done, models, 0, 0, pose, pre_oo, keep, swap};
    };
    auto request_spawn_omsi_bus = [&](std::string bus_file) { request_spawn_fn(std::move(bus_file)); };
#include "mod_bus_brush.inc.cpp"
    auto tick_omsi_bus = [&](float dt) {
        tick_parked_buses(dt);
        if (pending_bus_spawn && pending_bus_spawn->done->load(std::memory_order_acquire)) {
            // its meshes go up 5 ms a frame (all at once the AGG300 held one frame for over a second)
            auto& pb = *pending_bus_spawn;
            const auto up_t0 = std::chrono::steady_clock::now();
            while (pb.model_i < pb.models->size()) {
                const auto& m = (*pb.models)[pb.model_i];
                const auto* plod = omsi::model_cfg::primary_lod(m);
                if (!plod || pb.mesh_i >= plod->meshes.size()) {
                    ++pb.model_i;
                    pb.mesh_i = 0;
                    continue;
                }
                if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - up_t0).count() > 5.0) break;
                const std::size_t mi = pb.mesh_i++;
                const auto& mesh = plod->meshes[mi];
                if (mesh.mesh_file.empty()) continue;
                const auto key = bus_pre_key(m.cfg_path, mi);
                if (bus_preuploaded.count(key)) continue;
                const auto mapped = o3d::load_mapped_shared(m.cfg_path.parent_path() / mesh.mesh_file);
                if (!mapped || !mapped->valid() || !bus_upload_mesh(*mapped, mesh)) continue;
                const std::size_t ch = renderer.chunk_count() - 1;
                renderer.set_chunk_visible(ch, false);
                // (one-sided, depth-written alpha 2 in file order, as Omsi.exe draws a vehicle: CULLMODE stays
                //  CCW for meshes, ZWRITEENABLE = !noZwrite - see model_cfg_loader apply_omsi_material_state)
                bus_preuploaded.emplace(key, ch);
            }
            if (pb.model_i >= pb.models->size()) {
                const std::string f = pb.file;
                bus_pre_pose = pb.pose;
                bus_pre_oo = pb.oo->exchange(nullptr);
                std::optional<std::array<float, 4>> swap_at; // (it may have gone on while the new one loaded)
                if (pb.swap && omsi_bus && bus_drive_active) swap_at = std::array<float, 4>{omsi_bus->x, omsi_bus->y, omsi_bus->z, omsi_bus->heading_deg};
                if (pb.keep) park_current_bus();
                pending_bus_spawn.reset();
                try_spawn_omsi_bus(f);
                if (swap_at && omsi_bus) teleport_driven_bus((*swap_at)[0], (*swap_at)[1], (*swap_at)[2] - 47.f, (*swap_at)[3]);
                if (bus_pre_oo) oo_despawn(bus_pre_oo); // (try_spawn gave up before using it)
                bus_pre_oo = nullptr;
                bus_pre_pose.reset();
                for (const auto& [k, ch] : bus_preuploaded) renderer.release_chunk_gpu(ch); // (not used by it)
                bus_preuploaded.clear();
            }
        }
        if (!omsi_bus) {
            bus_brush_frame(nullptr, dt);
            return;
        }
        auto& b = *omsi_bus;
        if (b.oo) {
            tick_omsi_bus_oo(b, std::clamp(dt, 0.f, 0.25f));
            bus_brush_frame(omsi_bus.get(), dt);
            return;
        }
        bus_brush_frame(&b, dt);
        dt = std::clamp(dt, 0.f, 0.05f); // VehicleRuntime clamps the same way
        const bool drive = bus_drive_active;

        if (drive) {
            // OMSI's own keys come from Inputs/keyboard.cfg (Num8/Num2 pedals, Num4/5/6 steering, D/N/R
            // gearbox, '.' parking brake). W/A/S/D are OMSI functions (wipers, view, drive) and are
            // NOT pedals; the arrow keys are a free extra (OMSI leaves Up/Down unbound).
            const bool k_w = glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS;
            const bool k_s = glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS;
            const bool k_a = glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS;
            const bool k_d = glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS;
            bus_camera_keys();

            bus_inputs.update(window, dt);
            const bool thr = k_w || bus_inputs.held("throttle");
            const bool brk = k_s || bus_inputs.held("brake");
            const bool left = (k_a && !bus_view_key_taken(GLFW_KEY_LEFT)) || bus_inputs.held("steering_left");
            const bool right = (k_d && !bus_view_key_taken(GLFW_KEY_RIGHT)) || bus_inputs.held("steering_right");
            b.rt->set_driver_input(thr ? 1.f : 0.f, brk ? 1.f : 0.f);
            b.rt->set_steering_keys(left, right, !left && !right);
            {
                const auto pressed = bus_inputs.pressed_triggers();
                const auto released = bus_inputs.released_triggers();
                for (const auto& t : pressed) log::info("omsi bus trigger press " + t);
                for (const auto& t : released) log::info("omsi bus trigger release " + t);
                b.rt->apply_triggers(pressed, released);
            }
        } else {
            b.rt->set_driver_input(0.f, 1.f);
            b.rt->set_steering_keys(false, false, true);
        }

        b.rt->tick(dt);
        {
            // Periodic state line (2 s) plus an immediate line on engine start/stop.
            static float state_log_t = 0.f;
            static int engine_on_was = -1;
            state_log_t += dt;
            const int engine_on = static_cast<int>(std::lround(b.rt->public_float("engine_on", 0.f)));
            if (drive && (state_log_t >= 2.f || engine_on != engine_on_was)) {
                state_log_t = 0.f;
                log::info("omsi bus state engine_on=" + std::to_string(engine_on) +
                          " n=" + std::to_string(b.rt->public_float("engine_n", 0.f)) +
                          " v_kmh=" + std::to_string(b.rt->public_float("Velocity", 0.f)) +
                          " throttle=" + std::to_string(b.rt->public_float("throttle", 0.f)) +
                          " batt=" + std::to_string(b.rt->public_float("elec_busbar_main", 0.f)));
            }
            engine_on_was = engine_on;
        }

        // Rigid body (springs, pitch/roll, tyre grip, yaw) from the scripts' wheel torque and brakes.
        {
            const auto& cf = b.rt->chassis_forces();
            omsi::vehicle::BusBodyPhysics::Inputs in;
            in.drive_force_n = cf.drive_n;
            in.brake_force_n = cf.brake_n;
            in.rolling_force_n = cf.rolling_n;
            in.inv_turn_radius = b.rt->inv_lenkradius();
            for (int i = 0; i < 8; ++i) {
                const float f = b.rt->public_float("Axle_Springfactor_" + std::to_string(i / 2) + "_" +
                                                       (i % 2 == 0 ? "L" : "R"),
                                                   1.f);
                in.spring_factor[i] = f > 0.05f ? f : 1.f;
            }
            b.body.step(dt, in, [&](float gx, float gy, float zh) { return bus_height(gx, gy, zh); });
            gather_bus_obstacles(b);
            if (!panel.imgui_state().col_bus_objects) bus_obstacles.clear(); // Vista > Colisiones
            for (const auto& im : b.body.collide(bus_obstacles, dt)) {
                if (im.speed > 0.4f)
                    log::info("omsi bus collision obj=" + std::to_string(im.obstacle_id) + " speed=" +
                              std::to_string(im.speed * 3.6f) + " km/h energy=" + std::to_string(im.energy) + " J");
            }
            float comp[8]{};
            const auto& ws = b.body.wheels();
            for (std::size_t i = 0; i < ws.size() && i < 8; ++i) comp[i] = ws[i].compression;
            b.rt->set_external_motion(b.body.speed_ms() * 3.6f, b.body.accel_long(), comp,
                                      static_cast<int>((std::min)(ws.size(), std::size_t{8})));
            b.x = b.body.x();
            b.y = b.body.y();
            b.z = b.body.z();
            b.heading_deg = b.body.heading_deg();
            b.pitch_deg = b.body.pitch_deg();
            b.roll_deg = b.body.roll_deg();
            float gz = 0.f;
            for (const auto& w : ws) gz += w.ground_z;
            b.ground_z = ws.empty() ? b.z : gz / static_cast<float>(ws.size());
        }

        b.anim.update(b.model, dt, [&](const std::string& name) { return b.rt->public_float(name, 0.f); });
        update_bus_pose(b, dt);
        if (drive) apply_bus_camera(b);
        update_bus_mirrors(b);
    };
