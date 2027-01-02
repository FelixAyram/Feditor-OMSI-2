// ============================================================================
// MOD: streaming - aislado (tile stream diff/merge/GPU shift/upload).
// Motor y estado compartido (world, renderer, edit_*). Editar solo aqui.
// ============================================================================
    std::unique_ptr<world::AsyncWorldLoader> stream_job;
    int stream_job_seen_done = 0;
    std::optional<map::EntryPoint> stream_queued_focus;
    bool stream_queued_force = false; // true when user teleported — may cancel in-flight load
    bool stream_defer_force = false;  // (begin_stream_diff put off one of those)
    std::int32_t stream_focus_gx = 0;
    std::int32_t stream_focus_gy = 0;
    float stream_focus_wx = 0.f;
    float stream_focus_wy = 0.f;
    bool stream_focus_valid = false; // false until first begin_stream_diff — skip deadzone check
    // Tiles outside the unload ring needed before a pure-drain diff runs (and max removed per drain diff).
    constexpr std::size_t kStreamDrainBatch = 8;
    // Prefetch: cam + velocity * look_ahead (0.6–1.0 s). EWMA of focus motion.
    float stream_vel_x = 0.f;
    float stream_vel_y = 0.f;
    float stream_vel_last_wx = 0.f;
    float stream_vel_last_wy = 0.f;
    bool stream_vel_init = false;
    std::chrono::steady_clock::time_point stream_vel_last_t{};
    enum class StreamPhase {
        Idle,
        Loading,
        PersistTiles,   // disk flush (only doomed tiles) â€” may span frames via worker
        PrepShiftMerge, // unload+merge origin (light)
        PrepShiftGpu,   // budgeted GPU chunk shifts
        PrepLists,      // budgeted substeps (erase/merge/index/terrain) — avoids UI freeze
        UploadMeshes,
        UploadTerrain,
        UploadScenery, // trees / .x-only SCOs / resync Z after terrain heights
        UploadSplines,
        Finish // substeps via stream_finish_pass
    };
    StreamPhase stream_phase = StreamPhase::Idle;
    // The next load in two goes: the tiles right round the focus first, the rest right after (a bus picked in the list
    // waited for all of them, 11 s of reading, to stand on a road of the middle one).
    bool stream_near_first = false;
    // What streaming may take of a picture once the window is on the screen, in ms (OMSI_STREAM_MS): 2, whatever is being
    // brought in. Before that the map is being opened and the load governor's bigger bites are in order.
    const double stream_ms = [] {
        const char* e = std::getenv("OMSI_STREAM_MS");
        const double v = e && *e ? std::atof(e) : 0.0;
        return v >= 0.5 && v <= 30.0 ? v : 2.0;
    }();
    auto stream_covered = [&]() { return boot_hidden_frames > 0; };
    // g_stream_last_render_ms is declared in setup_02 (before rails/remesh pumps).
    omsi::FrameBudget g_stream_budget{};
    bool g_stream_budget_inited = false;
    std::atomic<bool> stream_spline_warm_done{true};
    bool stream_spline_warm_kicked = false;
    int stream_finish_pass = 0;
    // PrepLists substeps (all time-sliced — never flush a multi-second pass on the UI thread).
    // 0 objs, 1 splines, 2 attachments, 3 SA clear, 4 merge, 5 local idx, 6 global+enqueue,
    // 7 remap, 8 terrain (1 file/frame).
    int stream_lists_pass = 0;
    std::size_t stream_restamp_i = 0;
    std::int32_t stream_keep_sid = -1;
    std::int32_t stream_keep_oid = -1;
    std::vector<std::size_t> stream_sa_enqueue_buf;
    std::vector<std::size_t> stream_lists_sa_doomed;
    std::unordered_set<std::int64_t> stream_remove_set;
    // Current camera 9×9 (AABB load window). GPU apply skips tiles that left this set.
    std::unordered_set<std::int64_t> stream_wanted_set;
    std::unordered_set<std::int64_t> stream_inflight_set;
    // Editor-space AABBs for doomed tiles — O(removes) per object, no find_existing_tile_at_world.
    struct StreamDoomBox {
        float min_x = 0.f, max_x = 0.f, min_y = 0.f, max_y = 0.f;
    };
    std::vector<StreamDoomBox> stream_doom_boxes;
    struct StreamTileBox {
        std::int32_t gx = 0, gy = 0;
        float min_x = 0.f, max_x = 0.f, min_y = 0.f, max_y = 0.f;
    };
    std::vector<StreamTileBox> stream_tile_boxes;
    std::unordered_set<std::int32_t> stream_transient_obj;
    std::unordered_set<std::int32_t> stream_transient_sli;
    int stream_persist_stage = 0; // 0 collect+sync, 1 wait async write
    std::thread stream_persist_thread;
    std::atomic<bool> stream_persist_done{true};
    std::vector<std::pair<std::filesystem::path, map::MapTileData>> stream_persist_payload;
    std::filesystem::path stream_persist_omsi;
    std::vector<map::MapAttachObjectInst> stream_keep_att;

    struct EditorDtmJob {
        std::thread thread;
        std::atomic<bool> finished{false};
        map::GeoJobResult result{};
        std::vector<float> heights;
        std::int32_t grid_x = 0;
        std::int32_t grid_y = 0;
        std::filesystem::path map_path;
    };
    std::unique_ptr<EditorDtmJob> dtm_job;

    struct EditorAerialJob {
        std::thread thread;
        std::atomic<bool> finished{false};
        map::GeoJobResult result{};
        std::int32_t grid_x = 0;
        std::int32_t grid_y = 0;
        std::filesystem::path out_jpg;
        bool set_visible = true;
    };
    std::unique_ptr<EditorAerialJob> aerial_job;

    float stream_shift_dx = 0.f, stream_shift_dy = 0.f;
    std::size_t stream_shift_i = 0;
    int stream_shift_pass = 0; // 0 places,1 terrain,2 splines,3 markers,4 rails,5 rest
    world::World stream_world{};
    std::vector<world::PlacedMesh> stream_add_meshes;
    std::vector<map::MapTileData> stream_add_tiles;
    struct StreamNewObject {
        std::int32_t id = 0;
        std::int32_t tile_gx = 0;
        std::int32_t tile_gy = 0;
        float x = 0.f, y = 0.f; // where it stands (editor metres)
    };
    // The tiles that were read, made ready for the phases below by a worker: their copies, and the snapshot the ground is
    // stamped with, all new tiles in it at once. (One snapshot a tile, over all objects, was 2-4 ms each up here.)
    struct StreamMergeJob {
        std::atomic<bool> done{false};
        world::World from;
        std::vector<std::pair<float, float>> rel; // where each of its tiles begins, in editor metres
        std::vector<map::SplineInst> splines;
        std::vector<editor::TerrainRestampObjectIn> objs;
        std::vector<editor::TerrainRestampSaIn> sas;
        std::vector<world::PlacedMesh> meshes;
        std::vector<map::MapTileData> tiles;
        std::shared_ptr<editor::TerrainRestampContext> stamp;
    };
    std::shared_ptr<StreamMergeJob> stream_merge_job;
    std::shared_ptr<editor::TerrainRestampContext> stream_stamp;
    // Big lists nobody needs any more are freed by a worker: letting go of ten thousand objects took a picture's time.
    auto free_elsewhere = [](auto&& gone) {
        auto p = std::make_shared<std::decay_t<decltype(gone)>>(std::move(gone));
        omsi::JobSystem::global().submit([p = std::move(p)]() mutable { p.reset(); }, omsi::JobSystem::Priority::Low);
    };
    struct StreamHfJob {
        std::thread thread;
        std::atomic<bool> done{false};
        std::vector<TerrainHeightField> fields;
        std::unordered_set<std::int64_t> remove_set;
        std::chrono::steady_clock::time_point t0{};
    };
    std::unique_ptr<StreamHfJob> stream_hf_job;
    struct StreamListsJob {
        std::thread thread;
        std::atomic<bool> done{false};
        std::vector<map::MapObjectInst> objects;
        std::vector<map::SplineInst> splines;
        std::vector<map::MapAttachObjectInst> attachments;
        std::vector<EditSplineAttachmentEntry> spline_attachments;
        std::vector<map::MapTileData> add_tiles;
        std::vector<StreamDoomBox> doom_boxes;
        std::vector<StreamDoomBox> stay_boxes; // the tiles that stay, to the metre: the boxes of those that go reach 1 m into them
        std::unordered_set<std::int32_t> stay_obj, stay_sli; // of a tile that stays, though they lie over one that goes
        std::unordered_set<std::int64_t> remove_set;
        std::unordered_set<std::int32_t> transient_obj;
        std::unordered_set<std::int32_t> transient_sli;
        std::vector<std::int32_t> sa_spawn_list, object_gpu_list; // (made sets of by the worker)
        std::vector<StreamNewObject> carry;                       // still to be placed from the load before
        editor::EditorTransformSoA soa;
        std::shared_ptr<editor::TerrainRestampContext> stamp;
        std::unordered_map<std::int32_t, std::size_t> obj_at; // id -> place in `objects`
        std::unordered_set<std::int32_t> sa_spawn_ids;
        std::unordered_set<std::int32_t> deleted_obj;
        std::unordered_set<std::int32_t> deleted_sli;
        std::unordered_set<std::size_t> sa_spawned;
        struct TileSliSnap {
            std::int32_t gx = 0, gy = 0;
            std::vector<std::int32_t> spline_ids;
        };
        std::vector<TileSliSnap> world_sli;
        struct AddRel {
            std::int32_t gx = 0, gy = 0;
            float rx = 0.f, ry = 0.f, size_m = 300.f;
        };
        std::vector<AddRel> add_rel;
        std::vector<TerrainHeightField> extra_heights;
        std::vector<StreamNewObject> new_objects;
        std::vector<std::int32_t> new_spline_ids;
        std::vector<std::size_t> sa_enqueue;
        std::vector<std::size_t> sa_doomed;
        std::unordered_map<std::int64_t, std::vector<std::size_t>> local_sli_idx;
        std::vector<map::GlobalSplineIndexEntry> global_index;
        bool sa_touched = false;
        std::unordered_set<std::int32_t> alive_spline_gpu;
        std::unordered_set<std::int32_t> alive_object_gpu;
        std::unordered_set<std::int64_t> wanted_tiles;
        float focus_ex = 0.f;
        float focus_ey = 0.f;
        float near_r = 300.f;
        int revived_s = 0;
        int revived_o = 0;
        int dup_s = 0;
        int dup_o = 0;
        double job_ms = 0.0; // worker wall time (logged as PrepLists job_ms)
    };
    std::unique_ptr<StreamListsJob> stream_lists_job;
    std::vector<std::pair<std::int32_t, std::int32_t>> stream_remove_grids;
    std::vector<std::int32_t> stream_new_spline_ids;
    bool stream_tex_prefetch_started = false;
    // Objects whose turn did not come before the next load had to begin (or whose tile is out of the ring for now): they
    // go in with the next one. The ground and the roads ahead never wait for the last house of the tiles behind.
    std::vector<StreamNewObject> stream_carry;
    bool stream_carry_due = false; // no next load came: they are placed on their own
    std::size_t stream_scan = 0;    // where the look over stream_new_objects goes on in the next picture
    bool stream_new_xy = false;     // their positions are filled in
    double stream_sorted_t = -1.0;  // when they were last put in order of distance
    double stream_moved_t = 0.0;    // when one of them last went in
    double stream_look_t = 0.0;     // when it was last looked whether they give way to the next load
    double stream_scenery_t0 = 0.0; // since when this load places objects
    double stream_textures_t0 = 0.0; // since when all of them are placed
    double stream_diff_t0 = 0.0;    // when this load was begun
    double stream_load_s = 6.0;     // how long one takes, begun to done (the last few)
    std::vector<std::pair<std::int32_t, std::int32_t>> stream_changed_tiles; // whose ground the lists' stamping changed
    int stream_tiles_gone = 0;      // let go since the scripts were last gone through as a whole
    std::chrono::steady_clock::time_point stream_prepshift_t0{};
    std::chrono::steady_clock::time_point stream_lists_t0{};  // PrepLists wall clock (log only)
    double stream_lists_job_ms = 0.0;                         // worker time of the last lists job (log only)
    std::thread stream_spline_cpu_thread;
    std::atomic<bool> stream_spline_cpu_done{true};
    bool stream_spline_cpu_started = false;
    struct StreamSplineCpuSlot {
        std::int32_t id = 0;
        std::vector<spline::SplineMesh> meshes;
        bool ok = false;
    };
    std::vector<StreamSplineCpuSlot> stream_spline_cpu_slots;
    std::thread stream_terrain_cpu_thread;
    std::atomic<bool> stream_terrain_cpu_done{true};
    bool stream_terrain_cpu_started = false;
    std::mutex stream_terrain_cpu_slots_mu;
    std::unordered_map<std::int64_t, std::optional<editor::LocalTerrainTile>> stream_terrain_cpu_slots;
    std::vector<StreamNewObject> stream_new_objects;
    std::size_t stream_i = 0;
    std::size_t stream_tree_i = 0;
    float stream_cam_wx = 0.f, stream_cam_wy = 0.f, stream_cam_wz = 0.f;
    std::string stream_status;
    float stream_progress_frac = 0.f; // 0..1 for busy toast
    int stream_cooldown_frames = 0;
    bool stream_sa_touched = false;
    auto stream_busy = [&]() { return stream_phase != StreamPhase::Idle; };
    // the lists of objects and splines are being changed (or are out with the worker): no index into them holds
    auto stream_removing = [&]() { return stream_phase >= StreamPhase::PersistTiles && stream_phase <= StreamPhase::PrepLists; };
    double stream_terrain_wait_t = 0.0; // since when the terrain phase only waits for its last tiles
    auto set_stream_progress = [&](float f) {
        stream_progress_frac = (std::min)(1.f, (std::max)(0.f, f));
    };
    // (its own two threads; what the rails and the attached objects work out goes on by itself)
    auto stream_join_own_workers = [&]() {
        if (stream_spline_cpu_thread.joinable()) stream_spline_cpu_thread.join();
        if (stream_terrain_cpu_thread.joinable()) stream_terrain_cpu_thread.join();
        stream_tex_prefetch_started = false;
        stream_spline_cpu_started = false;
        stream_spline_cpu_done = true;
        if (!stream_spline_cpu_slots.empty()) free_elsewhere(std::move(stream_spline_cpu_slots));
        stream_spline_cpu_slots.clear();
        stream_terrain_cpu_started = false;
        stream_terrain_cpu_done = true;
        {
            std::lock_guard<std::mutex> lk(stream_terrain_cpu_slots_mu);
            stream_terrain_cpu_slots.clear();
        }
    };
    auto stream_join_bg_list_jobs = [&]() {
        if (stream_hf_job) {
            if (stream_hf_job->thread.joinable()) stream_hf_job->thread.join();
            if (terrain_fields.empty() && !stream_hf_job->fields.empty())
                terrain_fields = std::move(stream_hf_job->fields);
            stream_hf_job.reset();
        }
        if (stream_lists_job) {
            if (stream_lists_job->thread.joinable()) stream_lists_job->thread.join();
            if (edit_objects.empty() && !stream_lists_job->objects.empty()) {
                edit_objects = std::move(stream_lists_job->objects);
                xform_soa.rebuild_from(edit_objects);
                edit_splines = std::move(stream_lists_job->splines);
                edit_attachments = std::move(stream_lists_job->attachments);
                edit_spline_attachments = std::move(stream_lists_job->spline_attachments);
            }
            if (stream_add_tiles.empty() && !stream_lists_job->add_tiles.empty())
                stream_add_tiles = std::move(stream_lists_job->add_tiles);
            stream_lists_job.reset();
            sa_pause_lists = false;
        }
    };
    // On the way out: all of them. (A thread nobody joined ends the program where its owner goes: closing the editor
    // while the lists were out, or a tile was being written, did.)
    auto stream_join_cpu_workers = [&]() {
        stream_join_own_workers();
        stream_join_bg_list_jobs();
        if (stream_persist_thread.joinable()) stream_persist_thread.join();
        path_rails_join_cpu();
        path_rails_cpu_slots.clear();
        path_rails_cpu_upload_i = 0;
        sa_join_cpu_workers();
    };
    // Nothing here waits: false while one of streaming's own workers is still at it. The rails' and the attached
    // objects' (reading a slow disk they take many seconds) are only tidied up once they are done; both work on copies.
    auto stream_try_join_cpu_workers = [&]() -> bool {
        if (stream_spline_cpu_thread.joinable() && !stream_spline_cpu_done) return false;
        if (stream_terrain_cpu_thread.joinable() && !stream_terrain_cpu_done) return false;
        if (stream_hf_job && !stream_hf_job->done.load(std::memory_order_acquire)) return false;
        if (stream_lists_job && !stream_lists_job->done.load(std::memory_order_acquire)) return false;
        stream_join_own_workers();
        if (!path_rails_cpu_thread.joinable() || path_rails_cpu_done.load(std::memory_order_acquire)) {
            path_rails_join_cpu();
            path_rails_cpu_slots.clear();
            path_rails_cpu_upload_i = 0;
        }
        if (!sa_cpu_thread.joinable() || sa_cpu_done.load(std::memory_order_acquire)) sa_join_cpu_workers();
        return true;
    };
    // Worker-side asset prep (OpenOMSI-style): .o3d vertices + texture decode never run on the UI
    // thread. The main thread only uploads what this marks ready.
    struct O3dAssetPrefetch {
        std::mutex mu;
        std::unordered_set<std::string> ready;
        std::unordered_set<std::string> inflight;
    };
    static O3dAssetPrefetch s_o3d_assets;
    const std::filesystem::path o3d_assets_root = cfg.omsi_root;
    auto o3d_assets_ready = [](const std::filesystem::path& p) -> bool {
        if (p.empty()) return true;
        std::lock_guard<std::mutex> lk(s_o3d_assets.mu);
        return s_o3d_assets.ready.count(omsi::path_utf8(p.lexically_normal())) != 0;
    };
    auto submit_o3d_assets = [o3d_assets_root](const std::filesystem::path& p, const std::filesystem::path& sco_path) {
        if (p.empty()) return;
        const auto key = omsi::path_utf8(p.lexically_normal());
        {
            std::lock_guard<std::mutex> lk(s_o3d_assets.mu);
            if (s_o3d_assets.ready.count(key) || !s_o3d_assets.inflight.insert(key).second) return;
        }
        omsi::JobSystem::global().submit(
            [p, sco_path, key, root = o3d_assets_root]() {
                bool ok = false;
                try {
                    o3d::prepared_vertex_cache().ensure_path(p);
                    ok = o3d::prepared_vertex_cache().ready(p) || o3d::prepared_vertex_cache().failed(p);
                    std::vector<std::filesystem::path> tex;
                    if (const auto m = o3d::load_mapped_shared(p); m && m->valid()) {
                        for (const auto& mat : m->mesh().parse_materials()) {
                            if (mat.texture.empty()) continue;
                            if (const auto t = gfx::dx12::resolve_texture_path(p, mat.texture, root))
                                tex.push_back(*t);
                        }
                    }
                    if (!tex.empty()) gfx::dx12::prefetch_textures_cpu(tex);
                    if (!sco_path.empty())
                        if (const auto* sco = sco::load_sco(sco_path)) (void)sco::sco_faces_turned(*sco, sco_path);
                } catch (...) {
                    ok = false;
                }
                std::lock_guard<std::mutex> lk(s_o3d_assets.mu);
                s_o3d_assets.inflight.erase(key);
                // Only mark ready when vertices are actually usable — otherwise UploadScenery
                // skips assets_pending and spins forever on DeferHeavy (est_ms > slice).
                if (ok) s_o3d_assets.ready.insert(key);
            },
            omsi::JobSystem::Priority::High);
    };
    // Everything an object of one kind needs - its .sco, meshes, textures, scripts - read by one job before the object
    // is created: up there nothing is left but to put it on the card. A tile brings two thousand objects of a hundred
    // kinds, so it is the kinds that are kept account of. (kind = the .sco, and a tree's own picture after it)
    auto stream_kind_of = [](const std::filesystem::path& sco_path, const std::string& tree_texture) {
        std::wstring k = L"k:" + sco_path.native();
        if (!tree_texture.empty()) {
            k += L'|';
            k.append(tree_texture.begin(), tree_texture.end());
        }
        return k;
    };
    struct StreamKinds {
        std::mutex mu;
        std::unordered_set<std::wstring> ready, inflight;
        unsigned map = 0; // which one of this run they are of
    };
    static StreamKinds s_kinds;
    { // (leaving a map frees its meshes: another one opened in the same run asks for all of them again)
        std::lock_guard<std::mutex> lk(s_kinds.mu);
        ++s_kinds.map;
        s_kinds.ready.clear();
        s_kinds.inflight.clear();
    }
    auto stream_ask_kind = [o3d_assets_root](const std::wstring& kind, const std::filesystem::path& sco_path,
                                             const std::string& tree_texture) {
        unsigned of_map = 0;
        {
            std::lock_guard<std::mutex> lk(s_kinds.mu);
            if (s_kinds.ready.count(kind) || !s_kinds.inflight.insert(kind).second) return;
            of_map = s_kinds.map;
        }
        omsi::JobSystem::global().submit(
            [kind, sco_path, tree_texture, of_map, root = o3d_assets_root]() {
                try {
                    std::vector<std::filesystem::path> tex;
                    const auto want = [&](const std::filesystem::path& base, const std::string& name) {
                        if (name.empty() || name.find("xxxxxxxxxx") != std::string::npos) return true;
                        auto t = gfx::dx12::resolve_texture_path(base, name, root);
                        if (t) tex.push_back(std::move(*t));
                        return t.has_value();
                    };
                    const sco::SceneryObject* sco = sco::load_sco(sco_path);
                    if (sco && sco->tree.valid) {
                        want(sco_path, !tree_texture.empty() ? tree_texture : sco->tree.texture);
                    } else if (sco) {
                        std::filesystem::path base, x_base; // (the .sco's own maps are looked for from a mesh, as when it is created)
                        for (const auto& mr : sco->meshes) {
                            if (mr.mesh_file.empty()) continue;
                            if (mr.is_o3d) {
                                if (base.empty()) base = mr.mesh_file;
                                o3d::prepared_vertex_cache().ensure_path(mr.mesh_file);
                                if (const auto m = o3d::load_mapped_shared(mr.mesh_file); m && m->valid())
                                    for (const auto& mat : m->mesh().parse_materials()) want(mr.mesh_file, mat.texture);
                            } else if (const auto xf = omsi::xfile::load_x_file(mr.mesh_file)) {
                                if (x_base.empty()) x_base = mr.mesh_file;
                                for (const auto& part : xf->parts)
                                    if (!want(mr.mesh_file, part.texture_filename)) want(sco_path, part.texture_filename);
                            }
                        }
                        (void)sco::sco_faces_turned(*sco, sco_path); // (asked for when it is created)
                        if (base.empty()) base = x_base;
                        if (!base.empty())
                            for (const auto& m : sco->materials) {
                                want(base, m.diffuse_texture);
                                for (const auto* o : {&m.envmap_texture, &m.nightmap_texture, &m.transmap_texture, &m.envmap_mask_texture,
                                                      &m.lightmap_texture, &m.item_nightmap_texture, &m.item_lightmap_texture})
                                    if (*o) want(base, **o);
                            }
                        if (!sco->crossing_height_deformation_mesh.empty())
                            (void)sco::load_crossing_height_base(
                                sco::resolve_sco_o3d(sco_path.parent_path(), sco->crossing_height_deformation_mesh));
                        // its scripts into Windows' memory: compiled when the first object of the kind is there
                        for (const auto& f : sco->script_files) {
                            std::ifstream in(sco_path.parent_path() / f, std::ios::binary);
                            char buf[4096];
                            while (in.read(buf, sizeof buf)) {
                            }
                        }
                    }
                    if (!tex.empty()) gfx::dx12::prefetch_textures_cpu(tex);
                } catch (...) {
                }
                // (ready as well when something of it could not be read: it is created without that, and the log says so)
                std::lock_guard<std::mutex> lk(s_kinds.mu);
                if (s_kinds.map != of_map) return;
                s_kinds.inflight.erase(kind);
                s_kinds.ready.insert(kind);
            },
            omsi::JobSystem::Priority::High);
    };
    // The meshes of kinds read long ago, once more into memory: Windows lets go of a mapped file's pages when it is short
    // of it, and the next object of the kind read them back in the middle of a picture (45 ms).
    auto stream_warm_kinds = [](std::vector<std::filesystem::path> scos) {
        if (scos.empty()) return;
        omsi::JobSystem::global().submit(
            [scos = std::move(scos)]() {
                unsigned sum = 0;
                for (const auto& p : scos) {
                    try {
                        const sco::SceneryObject* sco = sco::load_sco(p);
                        if (!sco) continue;
                        std::vector<std::filesystem::path> files;
                        for (const auto& mr : sco->meshes)
                            if (mr.is_o3d && !mr.mesh_file.empty()) files.push_back(mr.mesh_file);
                        for (const auto& f : files)
                            if (const auto m = o3d::load_mapped_shared(f); m && m->valid()) {
                                const auto bytes = m->bytes();
                                for (std::size_t i = 0; i < bytes.size(); i += 4096) sum += bytes[i];
                            }
                    } catch (...) {
                    }
                }
                static std::atomic<unsigned> s_sum{0};
                s_sum.fetch_add(sum, std::memory_order_relaxed); // (or the reading is left out)
            },
            omsi::JobSystem::Priority::High);
    };
    // Whether an object of this kind can go in now. One that cannot is asked for, and looked at again a moment later.
    std::unordered_set<std::wstring> stream_kinds_ready;
    std::unordered_map<std::wstring, double> stream_kinds_wait;
    auto stream_kind_ready = [&](const map::MapObjectInst& o) -> bool {
        const std::wstring kind = stream_kind_of(o.sco_path, o.tree_texture);
        if (stream_kinds_ready.count(kind)) return true;
        const double now = glfwGetTime();
        double& looked = stream_kinds_wait[kind];
        if (looked > 0.0 && now - looked < 0.03) return false;
        looked = now;
        {
            std::lock_guard<std::mutex> lk(s_kinds.mu);
            if (s_kinds.ready.count(kind)) {
                stream_kinds_wait.erase(kind);
                stream_kinds_ready.insert(kind);
                return true;
            }
        }
        stream_ask_kind(kind, o.sco_path, o.tree_texture);
        return false;
    };
    attach_kind_ready = [&](const std::filesystem::path& sco_path) {
        static map::MapObjectInst s_one; // (only its kind is looked at)
        s_one.sco_path = sco_path;
        return stream_kind_ready(s_one);
    };
    // Its meshes are still in memory. (One saved again by "Edit mesh" is not: placed all the same, the object stood
    // there without it. False: it is read again.)
    std::unordered_set<const sco::SceneryObject*> stream_kinds_whole; // (looked at once a load)
    auto stream_kind_whole = [&](const map::MapObjectInst& o, const sco::SceneryObject& sco) -> bool {
        if (stream_kinds_whole.count(&sco)) return true;
        const auto& cache = o3d::prepared_vertex_cache();
        for (const auto& mr : sco.meshes) {
            if (!mr.is_o3d || cache.ready(mr.mesh_file) || cache.failed(mr.mesh_file)) continue;
            const std::wstring kind = stream_kind_of(o.sco_path, o.tree_texture);
            stream_kinds_ready.erase(kind);
            std::lock_guard<std::mutex> lk(s_kinds.mu);
            s_kinds.ready.erase(kind);
            return false;
        }
        stream_kinds_whole.insert(&sco);
        return true;
    };
    // id -> its place in edit_objects. Made by the lists' worker, added to as objects come at the end, and made anew
    // only when a place turns out to hold another one (over ten thousand objects: every picture, twice, it was).
    std::unordered_map<std::int32_t, std::size_t> stream_obj_at;
    std::size_t stream_obj_at_n = 0;
    auto stream_object = [&](const std::int32_t id) -> map::MapObjectInst* {
        const auto tail = [&]() {
            for (; stream_obj_at_n < edit_objects.size(); ++stream_obj_at_n)
                stream_obj_at[edit_objects[stream_obj_at_n].id] = stream_obj_at_n;
        };
        if (edit_objects.size() < stream_obj_at_n) {
            stream_obj_at.clear();
            stream_obj_at_n = 0;
        }
        tail();
        auto it = stream_obj_at.find(id);
        if (it == stream_obj_at.end()) return nullptr;
        if (it->second < edit_objects.size() && edit_objects[it->second].id == id) return &edit_objects[it->second];
        stream_obj_at.clear();
        stream_obj_at_n = 0;
        tail();
        it = stream_obj_at.find(id);
        return it == stream_obj_at.end() ? nullptr : &edit_objects[it->second];
    };
    // The meshes the loader itself places (none on the classic maps): each file once, by the workers.
    auto stream_kick_mesh_tex_prefetch = [&]() {
        if (stream_tex_prefetch_started) return;
        stream_tex_prefetch_started = true;
        if (stream_add_meshes.empty()) return;
        std::vector<std::pair<std::filesystem::path, std::filesystem::path>> files; // the mesh, its .sco
        std::unordered_set<std::wstring> seen;
        for (const auto& pm : stream_add_meshes) {
            if (!pm.o3d || !pm.o3d->valid()) continue;
            const auto& p = pm.source_path.empty() ? pm.o3d->path() : pm.source_path;
            if (seen.insert(p.native()).second) files.emplace_back(p, pm.sco_path);
        }
        log::info("stream CPU prefetch o3d=" + std::to_string(files.size()));
        omsi::JobSystem::global().submit([files = std::move(files), ask = submit_o3d_assets]() {
            for (const auto& [p, sco_path] : files) ask(p, sco_path);
        });
    };
    auto stream_kick_spline_cpu = [&]() {
        if (stream_spline_cpu_started) return;
        stream_spline_cpu_started = true;
        stream_spline_cpu_slots.clear();
        stream_spline_cpu_slots.resize(stream_new_spline_ids.size());
        struct In {
            std::int32_t id = 0;
            map::SplineInst inst{};
        };
        std::vector<In> ins;
        ins.reserve(stream_new_spline_ids.size());
        // Avoid a quadratic main-thread scan before the remesh worker starts.
        // Stress logs include batches of 2,248 splines; repeatedly scanning all
        // edit_splines here makes the supposedly parallel phase hitch the UI first.
        std::unordered_map<std::int32_t, const map::SplineInst*> spline_by_id;
        spline_by_id.reserve(edit_splines.size() * 2 + 1);
        for (const auto& s : edit_splines) spline_by_id.try_emplace(s.id, &s);
        for (const std::int32_t sid : stream_new_spline_ids) {
            In in{};
            in.id = sid;
            if (const auto it = spline_by_id.find(sid); it != spline_by_id.end() && it->second)
                in.inst = *it->second;
            ins.push_back(std::move(in));
        }
        if (ins.empty()) {
            stream_spline_cpu_done = true;
            return;
        }
        stream_spline_cpu_done = false;
        const auto omsi_root = cfg.omsi_root;
        log::info("stream spline CPU remesh kick n=" + std::to_string(ins.size()) + " workers=" +
                  std::to_string(omsi::JobSystem::global().worker_count()));
        stream_spline_cpu_thread = std::thread([ins = std::move(ins), omsi_root,
                                                slots = &stream_spline_cpu_slots,
                                                &done = stream_spline_cpu_done]() {
          const omsi::BelowNormal quiet;
          try { // an exception escaping a std::thread terminates the editor
            // HDD: load unique .sli once, sorted (sequential); tessellate can stay parallel (RAM).
            {
                std::vector<std::filesystem::path> slis;
                std::unordered_set<std::string> seen;
                for (const auto& in : ins) {
                    if (in.inst.sli_path.empty()) continue;
                    const auto k = omsi::path_utf8(in.inst.sli_path.lexically_normal());
                    if (seen.insert(k).second) slis.push_back(in.inst.sli_path);
                }
                std::sort(slis.begin(), slis.end());
                const char* hdd_env = std::getenv("OMSI_HDD_LOAD");
                if (!hdd_env || !hdd_env[0]) hdd_env = std::getenv("OMSI_LOAD_HDD");
                const bool hdd = hdd_env && hdd_env[0] && hdd_env[0] != '0';
                if (hdd || slis.size() <= 1) {
                    for (const auto& p : slis) (void)spline::load_sli_shared(p);
                } else {
                    omsi::JobSystem::global().parallel_for(
                        0, slis.size(),
                        [&](std::size_t i) { (void)spline::load_sli_shared(slis[i]); }, 1,
                        omsi::JobSystem::Priority::Low);
                }
            }
            // Work-stealing job system (not std::execution::par) — balances huge vs tiny splines.
            omsi::JobSystem::global().parallel_for(0, ins.size(), [&](std::size_t i) {
                auto& slot = (*slots)[i];
                slot.id = ins[i].id;
                if (ins[i].inst.id == 0) {
                    slot.ok = false;
                    return;
                }
                const auto def = spline::load_sli_shared(ins[i].inst.sli_path); // cache hit
                if (!def) {
                    slot.ok = false;
                    return;
                }
                slot.meshes = spline::build_spline_meshes(ins[i].inst, *def, omsi_root, 0.f, std::nullopt);
                slot.ok = !slot.meshes.empty();
            }, 1, omsi::JobSystem::Priority::Low);
            std::vector<std::filesystem::path> texs;
            std::unordered_set<std::string> seen;
            for (std::size_t i = 0; i < ins.size(); ++i) {
                if (!(*slots)[i].ok) continue;
                for (const auto& mesh : (*slots)[i].meshes) {
                    if (mesh.texture_path.empty()) continue;
                    const auto tex =
                        gfx::dx12::resolve_texture_path(ins[i].inst.sli_path, omsi::path_utf8(mesh.texture_path), omsi_root);
                    if (!tex) continue;
                    if (!seen.insert(tex->string()).second) continue;
                    texs.push_back(*tex);
                }
            }
            if (!texs.empty()) gfx::dx12::prefetch_textures_cpu(texs);
          } catch (const std::exception& ex) {
            log::warn(std::string("stream worker thread aborted: ") + ex.what());
          } catch (...) {
            log::warn("stream worker thread aborted (unknown exception)");
          }
            done = true;
        });
    };
    auto stream_kick_terrain_cpu = [&]() {
        if (stream_terrain_cpu_started) return;
        stream_terrain_cpu_started = true;
        const auto& src_tiles = stream_add_tiles.empty() ? stream_world.tiles() : stream_add_tiles;
        struct Job {
            std::int64_t key = 0;
            std::filesystem::path path;
            map::GroundTex tex{};
            f4f23ma::f32 size_m = map::kStandardTileMeters;
        };
        std::vector<Job> jobs;
        jobs.reserve(src_tiles.size());
        {
            std::lock_guard<std::mutex> lk(stream_terrain_cpu_slots_mu);
            stream_terrain_cpu_slots.clear();
        }
        for (const auto& tile : src_tiles) {
            // Skip tiles that already have live GPU terrain (retry / partial upload).
            bool already = false;
            for (const auto& tc : terrain_chunks) {
                if (tc.alive && tc.tile_gx == tile.grid_x && tc.tile_gy == tile.grid_y) {
                    already = true;
                    break;
                }
            }
            if (already) continue;
            Job j{};
            j.key = tile_key(tile.grid_x, tile.grid_y);
            j.path = tile.path;
            j.tex = groundtex;
            if (const auto* m = world.tile_layout().find_grid(tile.grid_x, tile.grid_y)) j.size_m = m->size_meters;
            jobs.push_back(std::move(j));
        }
        if (jobs.empty()) {
            stream_terrain_cpu_done = true;
            return;
        }
        stream_terrain_cpu_done = false;
        const auto omsi_root = cfg.omsi_root;
        log::info("stream terrain CPU kick n=" + std::to_string(jobs.size()) + " workers=" +
                  std::to_string(omsi::JobSystem::global().worker_count()));
        stream_terrain_cpu_thread = std::thread([jobs = std::move(jobs), omsi_root, map_root = cfg.global.root,
                                                 aerials = geo_settings.tile_aerial_visible,
                                                 gtex = cfg.global.ground_textures,
                                                 slots = &stream_terrain_cpu_slots,
                                                 slots_mu = &stream_terrain_cpu_slots_mu,
                                                 &done = stream_terrain_cpu_done]() {
          const omsi::BelowNormal quiet;
          try { // an exception escaping a std::thread terminates the editor
            // (in the order they were given: the loader puts the tiles round the focus first)
            std::vector<std::size_t> idx(jobs.size());
            for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = i;
            const char* hdd_env = std::getenv("OMSI_HDD_LOAD");
            if (!hdd_env || !hdd_env[0]) hdd_env = std::getenv("OMSI_LOAD_HDD");
            const bool hdd = hdd_env && hdd_env[0] && hdd_env[0] != '0';
            // Publish each finished tile immediately so the main thread can GPU-upload while
            // the rest still build (pipeline). Never nest JobSystem::parallel_for here.
            auto publish = [&](std::size_t i, std::optional<editor::LocalTerrainTile> tile) {
                std::lock_guard<std::mutex> lk(*slots_mu);
                (*slots)[jobs[i].key] = std::move(tile);
            };
            auto build_one = [&](std::size_t i) {
                auto tex = jobs[i].tex;
                if (aerials) { // (looked for on the disk: not on the main thread)
                    try {
                        if (const auto aerial = map::find_tile_aerial_jpg(omsi_root, map_root, jobs[i].path)) tex.diffuse = *aerial;
                    } catch (const std::exception& ex) {
                        log::warn("stream aerial " + omsi::path_utf8(jobs[i].path) + ": " + ex.what());
                    }
                }
                // (always published, if only as "none": a tile that threw left the others of its batch without theirs and
                //  the load waited for it, begun again and again - no other tile came in for the rest of the session)
                std::optional<editor::LocalTerrainTile> tile;
                for (int go = 0; go < 2; ++go) {
                    try {
                        tile = editor::build_local_terrain_tile(jobs[i].path, tex, omsi_root, jobs[i].size_m, gtex);
                        break;
                    } catch (const std::exception& ex) {
                        log::warn("stream terrain " + omsi::path_utf8(jobs[i].path) + ": " + ex.what());
                    } catch (...) {
                        log::warn("stream terrain " + omsi::path_utf8(jobs[i].path) + ": unknown exception");
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // (a file somebody had open)
                }
                publish(i, std::move(tile));
            };
            if (hdd || jobs.size() <= 1) {
                for (const std::size_t i : idx) build_one(i);
            } else {
                // Saturate JobSystem workers (all affinity cores). Do not nest another pool.
                omsi::JobSystem::global().parallel_for(
                    0, idx.size(), [&](std::size_t k) { build_one(idx[k]); }, 1,
                    omsi::JobSystem::Priority::Low);
            }
          } catch (const std::exception& ex) {
            log::warn(std::string("stream worker thread aborted: ") + ex.what());
          } catch (...) {
            log::warn("stream worker thread aborted (unknown exception)");
          }
            done = true;
        });
    };

    enum class GroupSettlePhase { Idle, Applying, Persisting };
    GroupSettlePhase group_settle_phase = GroupSettlePhase::Idle;
    auto group_settle_busy = [&]() { return group_settle_phase != GroupSettlePhase::Idle; };

    // posTrack: editor / world / tile-local / GPU drift — grep "posTrack" in omsi_f4_engine.log
    auto log_pos_track = [&](std::string_view tag, std::string_view phase, std::int32_t center_gx,
                             std::int32_t center_gy, float ox, float oy) {
        if (!s_watch_scos) return;
        log::info(std::string("posTrack tag=") + std::string(tag) + " phase=" + std::string(phase) +
                  " center=(" + std::to_string(center_gx) + "," + std::to_string(center_gy) + ")" +
                  " tile_ox=" + std::to_string(ox) + " tile_oy=" + std::to_string(oy));
        auto track_obj = [&](std::int32_t id) {
            const map::MapObjectInst* obj = nullptr;
            for (const auto& eo : edit_objects)
                if (eo.id == id) {
                    obj = &eo;
                    break;
                }
            if (!obj) {
                log::info("posTrack obj id=" + std::to_string(id) + " edit=MISSING");
                return;
            }
            float spx = 0.f, spy = 0.f;
            bool has_sp = false;
            std::int32_t tgx = center_gx, tgy = center_gy;
            for (const auto& sp : scene_places) {
                if (!sp.alive || sp.object_id != id) continue;
                spx = sp.tx;
                spy = sp.ty;
                has_sp = true;
                tgx = sp.tile_gx;
                tgy = sp.tile_gy;
                break;
            }
            const float wx = obj->position.x + ox;
            const float wy = obj->position.y + oy;
            const auto tile_o = map::tile_origin_xy(world.tile_layout(), tgx, tgy);
            const float lx = wx - tile_o.first;
            const float ly = wy - tile_o.second;
            const float gpu_drift =
                has_sp ? std::hypot(spx - obj->position.x, spy - obj->position.y) : -1.f;
            log::info("posTrack obj id=" + std::to_string(id) + " editor=(" +
                      std::to_string(obj->position.x) + "," + std::to_string(obj->position.y) + ")" +
                      " world=(" + std::to_string(wx) + "," + std::to_string(wy) + ")" +
                      " local@(" + std::to_string(tgx) + "," + std::to_string(tgy) + ")=(" +
                      std::to_string(lx) + "," + std::to_string(ly) + ")" +
                      (has_sp ? " gpu=(" + std::to_string(spx) + "," + std::to_string(spy) +
                                    ") gpuDrift=" + std::to_string(gpu_drift)
                              : " gpu=none") +
                      (spline_attach_spawn_ids.count(id) ? " [splineAttach]" : ""));
        };
        track_obj(9);
        track_obj(90);
        track_obj(91);
        track_obj(92);
        for (const auto& e : edit_spline_attachments) {
            if (e.att.instance_id != 90 && e.att.instance_id != 91) continue;
            log::info("posTrack sa instId=" + std::to_string(e.att.instance_id) + " entryTile=(" +
                      std::to_string(e.tile_gx) + "," + std::to_string(e.tile_gy) + ") splineIdx=" +
                      std::to_string(e.att.spline_index));
            if (const map::SplineInst* sp = resolve_edit_spline_for_attach(e)) {
                const float wx = sp->position.x + ox;
                const float wy = sp->position.y + oy;
                const auto tile_o = map::tile_origin_xy(world.tile_layout(), e.tile_gx, e.tile_gy);
                log::info("posTrack sa instId=" + std::to_string(e.att.instance_id) + " parentSpline id=" +
                          std::to_string(sp->id) + " editor=(" + std::to_string(sp->position.x) + "," +
                          std::to_string(sp->position.y) + ") world=(" + std::to_string(wx) + "," +
                          std::to_string(wy) + ") local@entry=(" + std::to_string(wx - tile_o.first) +
                          "," + std::to_string(wy - tile_o.second) + ")");
            } else {
                log::info("posTrack sa instId=" + std::to_string(e.att.instance_id) +
                          " parentSpline=MISSING");
            }
        }
    };

    auto stream_update_velocity = [&](float wx, float wy) {
        const auto now = std::chrono::steady_clock::now();
        if (!stream_vel_init) {
            stream_vel_last_wx = wx;
            stream_vel_last_wy = wy;
            stream_vel_last_t = now;
            stream_vel_init = true;
            return;
        }
        const double dt = std::chrono::duration<double>(now - stream_vel_last_t).count();
        if (dt < 1.0e-3 || dt > 0.5) {
            stream_vel_last_wx = wx;
            stream_vel_last_wy = wy;
            stream_vel_last_t = now;
            return;
        }
        const float ix = static_cast<float>((wx - stream_vel_last_wx) / dt);
        const float iy = static_cast<float>((wy - stream_vel_last_wy) / dt);
        constexpr float kA = 0.25f;
        stream_vel_x = stream_vel_x * (1.f - kA) + ix * kA;
        stream_vel_y = stream_vel_y * (1.f - kA) + iy * kA;
        stream_vel_last_wx = wx;
        stream_vel_last_wy = wy;
        stream_vel_last_t = now;
    };
    // Prefetch focus = position + vel * look_ahead (0.75 s default).
    auto stream_prefetch_focus = [&](const map::EntryPoint& focus) -> map::EntryPoint {
        stream_update_velocity(focus.position.x, focus.position.y);
        map::EntryPoint pref = focus;
        constexpr float kLookAheadS = 0.75f;
        const float spd = std::sqrt(stream_vel_x * stream_vel_x + stream_vel_y * stream_vel_y);
        if (spd > 2.f) {
            pref.position.x += stream_vel_x * kLookAheadS;
            pref.position.y += stream_vel_y * kLookAheadS;
        }
        return pref;
    };

    // The tiles the camera stands over stay, wherever the next ones are fetched from (a right click far off, the look
    // ahead of a fast flight): the grid cell of the camera, whose neighbours are not let go either.
    auto stream_camera_cell = [&]() -> std::optional<std::pair<std::int32_t, std::int32_t>> {
        const auto t = world::find_existing_tile_at_world(cfg.global, tile_ox + camera.target_x, tile_oy + camera.target_y);
        if (!t) return std::nullopt;
        return std::pair{t->grid_x, t->grid_y};
    };
    auto stream_cell_near = [](const std::optional<std::pair<std::int32_t, std::int32_t>>& cell, std::int32_t gx, std::int32_t gy) {
        return cell && (std::max)(std::abs(gx - cell->first), std::abs(gy - cell->second)) <= 1;
    };

    // True when Chebyshev load ring (tile_radius) or unload hysteresis (R+1) differs from world.tiles().
    // Prefetch velocity is NOT used for membership — only for add-priority sort later.
    auto stream_diff_needed = [&](const map::EntryPoint& focus) -> bool {
        const auto load_opts = [&]() {
            auto o = make_editor_load_opts(cfg.game_opts, cfg.omsi_root, editor_tile_radius);
            o.workspace = cfg.workspace ? &*cfg.workspace : nullptr;
            return o;
        }();
        stream_update_velocity(focus.position.x, focus.position.y);
        // Load hysteresis: every diff costs in proportion to ALL loaded objects (lists rebuild + GPU shift), not
        // to the tiles it adds. With a big radius, crossing any tile border used to start a full diff for the
        // outermost strip. Only diff once a tile is missing inside radius - H; begin_stream_diff then loads the
        // full radius, so the far edge is refreshed every H tiles of movement instead of every tile.
        const int load_hyst = (std::max)(0, load_opts.tile_radius / 4);
        const auto origin = world::find_existing_tile_at_world(cfg.global, focus.position.x, focus.position.y);
        {
            const auto wanted = world::tiles_near_entry(cfg.global, focus, load_opts);
            for (const auto& t : wanted) {
                if (world.has_tile(t.grid_x, t.grid_y)) continue;
                if (!origin) return true;
                const int cheb =
                    (std::max)(std::abs(t.grid_x - origin->grid_x), std::abs(t.grid_y - origin->grid_y));
                if (cheb <= load_opts.tile_radius - load_hyst) return true;
            }
        }
        if (!origin) return false;
        // Hysteresis: keep 2 extra rings loaded so moving within/back to nearby tiles never reloads.
        // Drain hysteresis: a pure unload (nothing to load) only starts once kStreamDrainBatch tiles are
        // outside the unload ring. Before, every 2 stray tiles triggered a full diff (lists + GPU shift),
        // which is what kept the editor reloading while the user moved a few metres.
        // Revisits: keep H + 2 extra rings so going back a few tiles never reloads what was just loaded.
        const int unload_cheb = load_opts.tile_radius + load_hyst + 2;
        std::size_t excess = 0;
        const auto cam_cell = stream_camera_cell();
        for (const auto& t : world.tiles()) {
            const int cheb =
                (std::max)(std::abs(t.grid_x - origin->grid_x), std::abs(t.grid_y - origin->grid_y));
            if (cheb <= unload_cheb || stream_cell_near(cam_cell, t.grid_x, t.grid_y)) continue;
            // Pinned dirty tile: never unload unsaved edits (they are persisted on save/autosave).
            if (dirty_tile_keys.count(tile_dirty_key(t.grid_x, t.grid_y))) continue;
            if (++excess >= kStreamDrainBatch) return true;
        }
        return false;
    };

    // The new tiles are in memory: a worker makes them ready (StreamMergeJob) while the ones that go are saved.
    auto stream_loaded = [&]() {
        stream_add_tiles.clear();
        stream_add_meshes.clear();
        stream_kick_terrain_cpu();
        auto j = std::make_shared<StreamMergeJob>();
        j->from = std::move(stream_world);
        stream_world = world::World{};
        for (const auto& t : j->from.tiles()) j->rel.push_back(tile_rel(t.grid_x, t.grid_y));
        j->splines = edit_splines;
        for (const auto& o : edit_objects) {
            if (!o.align_terrain) continue;
            j->objs.push_back({o.position.x, o.position.y, o.position.z, o.rotation_deg.z, o.sco_path, o.rotation_deg.x});
        }
        for (const auto& e : edit_spline_attachments) { // (as make_restamp_context)
            if (!e.att.align_terrain) continue;
            const map::SplineInst* p = e.parent_spline_id > 0 ? find_edit_spline_by_id(e.parent_spline_id) : nullptr;
            if (!p && e.att.spline_index >= 0) {
                const auto at = tile_local_spline_edit_idx.find(tile_key(e.tile_gx, e.tile_gy));
                if (at != tile_local_spline_edit_idx.end() && static_cast<std::size_t>(e.att.spline_index) < at->second.size()) {
                    const std::size_t ei = at->second[static_cast<std::size_t>(e.att.spline_index)];
                    if (ei < edit_splines.size()) p = &edit_splines[ei];
                }
            }
            if (!p) continue;
            editor::TerrainRestampSaIn in;
            in.att = e.att;
            in.parent_index = static_cast<std::int32_t>(p - edit_splines.data());
            j->sas.push_back(std::move(in));
        }
        omsi::JobSystem::global().submit(
            [j]() {
                try {
                    j->meshes = j->from.meshes();
                    j->tiles = j->from.tiles();
                    std::unordered_set<std::int32_t> have;
                    for (const auto& s : j->splines) have.insert(s.id);
                    for (std::size_t ti = 0; ti < j->tiles.size() && ti < j->rel.size(); ++ti) {
                        const auto& t = j->tiles[ti];
                        const float rx = j->rel[ti].first, ry = j->rel[ti].second;
                        for (const auto& s : t.splines) {
                            if (!have.insert(s.id).second) continue;
                            auto c = s;
                            c.position.x += rx;
                            c.position.y += ry;
                            j->splines.push_back(std::move(c));
                        }
                        std::unordered_set<std::int32_t> aligned; // (tagged on the attachment, not on the object)
                        for (const auto& a : t.attachments)
                            if (a.align_terrain) aligned.insert(a.child_id);
                        for (const auto& o : t.objects)
                            if (o.align_terrain || aligned.count(o.id))
                                j->objs.push_back({o.position.x + rx, o.position.y + ry, o.position.z, o.rotation_deg.z, o.sco_path,
                                                   o.rotation_deg.x});
                    }
                    j->stamp = editor::TerrainRestampContext::build(j->splines, std::move(j->objs), std::move(j->sas));
                    j->stamp->ensure_prepared();
                } catch (const std::exception& ex) {
                    log::warn(std::string("stream merge job: ") + ex.what());
                } catch (...) {
                    log::warn("stream merge job aborted (unknown exception)");
                }
                j->done.store(true, std::memory_order_release);
            },
            omsi::JobSystem::Priority::High);
        stream_merge_job = std::move(j);
        if (view_only) {
            stream_phase = StreamPhase::PrepShiftMerge;
            stream_status = "Diff merge...";
            log::info("stream skip PersistTiles (VIEW-ONLY)");
            return;
        }
        stream_phase = StreamPhase::PersistTiles;
        stream_shift_i = 0; // index into stream_remove_grids while collecting
        stream_persist_stage = 0;
        stream_persist_payload.clear();
        stream_persist_omsi = cfg.omsi_root;
        if (stream_persist_thread.joinable()) stream_persist_thread.join(); // (it ended with the last load)
        stream_persist_done = true;
        stream_status = omsi::ui::i18n::tr_lit("Guardando tiles...");
        set_stream_progress(0.20f);
    };
    auto begin_stream_diff = [&](const map::EntryPoint& focus) {
        if (cfg.beamng) return;
        const auto load_opts = [&]() {
            auto o = make_editor_load_opts(cfg.game_opts, cfg.omsi_root, editor_tile_radius);
            o.workspace = cfg.workspace ? &*cfg.workspace : nullptr;
            return o;
        }();
        // Wanted = Chebyshev ring around REAL focus. Prefetch only warms velocity for sort order.
        stream_update_velocity(focus.position.x, focus.position.y);
        const auto wanted = world::tiles_near_entry(cfg.global, focus, load_opts);
        std::unordered_set<std::int64_t> want_set;
        want_set.reserve(wanted.size() * 2);
        for (const auto& t : wanted) want_set.insert(tile_key(t.grid_x, t.grid_y));

        std::vector<map::MapTileRef> to_add;
        for (const auto& t : wanted) {
            if (!world.has_tile(t.grid_x, t.grid_y)) to_add.push_back(t);
        }
        stream_remove_grids.clear();
        // Hysteresis: keep 2 extra rings loaded (matches load-radius +2) so short moves never
        // evict tiles that would be needed again seconds later.
        // Must match stream_diff_needed (radius + H + 2), or a diff would evict tiles the check keeps.
        const int unload_cheb = load_opts.tile_radius + (std::max)(0, load_opts.tile_radius / 4) + 2;
        if (const auto origin =
                world::find_existing_tile_at_world(cfg.global, focus.position.x, focus.position.y)) {
            const auto cam_cell = stream_camera_cell();
            for (const auto& t : world.tiles()) {
                const int cheb =
                    (std::max)(std::abs(t.grid_x - origin->grid_x), std::abs(t.grid_y - origin->grid_y));
                if (cheb <= unload_cheb || stream_cell_near(cam_cell, t.grid_x, t.grid_y)) continue;
                // Pin dirty tiles until saved: keep their document AND render resident so moving
                // away never forces a save/reload cycle and edits are never lost.
                if (dirty_tile_keys.count(tile_dirty_key(t.grid_x, t.grid_y))) continue;
                stream_remove_grids.emplace_back(t.grid_x, t.grid_y);
            }
            // Interactive: at most 2 teardown tiles/diff when loading too; a pure drain takes a full batch.
            const std::size_t remove_cap = to_add.empty() ? kStreamDrainBatch : 2;
            if (!stream_queued_force && stream_remove_grids.size() > remove_cap) {
                std::sort(stream_remove_grids.begin(), stream_remove_grids.end(),
                          [&](const auto& a, const auto& b) {
                              const int ca = (std::max)(std::abs(a.first - origin->grid_x),
                                                        std::abs(a.second - origin->grid_y));
                              const int cb = (std::max)(std::abs(b.first - origin->grid_x),
                                                        std::abs(b.second - origin->grid_y));
                              return ca > cb;
                          });
                stream_remove_grids.resize(remove_cap);
            }
        }
        // Hysteresis: nothing to load and too few stray tiles → skip the whole diff (no lists/GPU shift churn).
        if (!stream_queued_force && to_add.empty() && stream_remove_grids.size() < kStreamDrainBatch) {
            stream_remove_grids.clear();
            return;
        }
        // The last load's workers are not done yet: this one begins in a later picture (kick_queued_stream asks again).
        // Never waited for here: a jump across the map stood still until they had read what nobody needed any more.
        if (!stream_try_join_cpu_workers()) {
            stream_queued_focus = focus;
            stream_defer_force = stream_queued_force;
            return;
        }
        stream_join_bg_list_jobs();
        stream_new_objects.clear();
        stream_tree_i = 0;
        stream_diff_t0 = glfwGetTime();

        stream_cam_wx = focus.position.x;
        stream_cam_wy = focus.position.y;
        stream_cam_wz = focus.position.z;

        stream_focus_wx = focus.position.x;
        stream_focus_wy = focus.position.y;
        if (const auto origin = world::find_existing_tile_at_world(cfg.global, stream_focus_wx, stream_focus_wy)) {
            stream_focus_gx = origin->grid_x;
            stream_focus_gy = origin->grid_y;
        }
        stream_focus_valid = true;

        {
            const double target_frame_ms =
                omsi::load_turbo_enabled() ? (1000.0 / 60.0) : (1000.0 / 30.0);
            g_stream_budget =
                omsi::FrameBudget::for_stream(stream_queued_force, g_stream_last_render_ms, target_frame_ms, 16.0);
        }
        g_stream_budget_inited = true;

        log::info("stream diff add=" + std::to_string(to_add.size()) + " remove=" +
                  std::to_string(stream_remove_grids.size()) + " keep=" +
                  std::to_string(world.tiles().size() - stream_remove_grids.size()) +
                  " tile_r=" + std::to_string(load_opts.tile_radius) +
                  " unload_cheb=" + std::to_string(unload_cheb) +
                  " force=" + std::to_string(stream_queued_force ? 1 : 0));

        stream_wanted_set = want_set;
        if (to_add.empty() && stream_remove_grids.empty()) return;

        if (to_add.empty()) {
            stream_world = world::World{};
            stream_add_meshes.clear();
            stream_add_tiles.clear();
            stream_sa_touched = false;
            log_watch_scos("streamRemoveOnlyBegin");
            stream_phase = StreamPhase::PrepShiftMerge;
            stream_status = "Diff remove/shift...";
            return;
        }

        if (stream_near_first) {
            stream_near_first = false;
            if (const auto origin =
                    world::find_existing_tile_at_world(cfg.global, focus.position.x, focus.position.y)) {
                std::vector<map::MapTileRef> close;
                for (const auto& t : to_add)
                    if ((std::max)(std::abs(t.grid_x - origin->grid_x), std::abs(t.grid_y - origin->grid_y)) <= 1)
                        close.push_back(t);
                if (!close.empty() && close.size() < to_add.size()) {
                    log::info("stream near first: " + std::to_string(close.size()) + " of " +
                              std::to_string(to_add.size()) + " tiles");
                    to_add = std::move(close);
                    if (!stream_queued_focus) stream_queued_focus = focus; // (the rest, once these are in)
                }
            }
        }
        // (one that was here a moment ago is not read again: the loader keeps what it parsed, load_map_tile)
        stream_sa_touched = false;
        stream_job = std::make_unique<world::AsyncWorldLoader>();
        stream_job->start(cfg.global, focus, load_opts, std::move(to_add));
        stream_phase = StreamPhase::Loading;
        stream_status = omsi::ui::i18n::tr_lit("Cargando tiles nuevos...");
        stream_sa_touched = false;
        log_watch_scos("streamBegin");
    };

    // Build stream focus from the RMB click position (editor space) — never from live camera/mouse poll.
    auto stream_focus_from_rmb = [&](float editor_x, float editor_y, float editor_z) -> std::optional<map::EntryPoint> {
        const float wx = tile_ox + editor_x;
        const float wy = tile_oy + editor_y;
        if (!world::find_existing_tile_at_world(cfg.global, wx, wy)) return std::nullopt;
        map::EntryPoint focus = world.spawn();
        focus.position.x = wx;
        focus.position.y = wy;
        focus.position.z = editor_z;
        focus.position_local = focus.position;
        focus.category = -1;
        return focus;
    };

    // ONLY entry point for runtime 9×9 reload (boot uses AsyncWorldLoader in setup).
    auto request_tile_stream_on_rmb = [&](float editor_x, float editor_y, float editor_z) -> bool {
        if (cfg.verify_mode) return false;
        if (edit_mode != EditMode::None || !(marquee.phase == MarqueePhase::None || (marquee.phase == MarqueePhase::Select && !marquee.dragging)) ||
            group_grab_active || shift_s_move.active || group_settle_busy()) {
            editor_log::event("TILE_STREAM_BLOCKED", session_state());
            return false;
        }
        const auto focus_opt = stream_focus_from_rmb(editor_x, editor_y, editor_z);
        if (!focus_opt) return false;
        const map::EntryPoint& focus = *focus_opt;

        log::info("stream RMB trigger world=(" + std::to_string(focus.position.x) + "," +
                  std::to_string(focus.position.y) + ") editor=(" + std::to_string(editor_x) + "," +
                  std::to_string(editor_y) + ")");

        const auto focus_tile = world::find_existing_tile_at_world(cfg.global, focus.position.x, focus.position.y);
        if (stream_busy()) {
            stream_queued_focus = focus;
            // (next door to where the load under way goes: what it reads is what is wanted. Every right click threw a
            //  half-read load away and began again)
            if (stream_focus_valid && focus_tile &&
                (std::max)(std::abs(focus_tile->grid_x - stream_focus_gx), std::abs(focus_tile->grid_y - stream_focus_gy)) <= 1) {
                stream_queued_force = false;
                return true;
            }
            stream_queued_force = true;
            stream_near_first = focus_tile && !world.has_tile(focus_tile->grid_x, focus_tile->grid_y);
            if (stream_phase == StreamPhase::Loading && stream_job) {
                stream_job->request_cancel();
                stream_status = omsi::ui::i18n::tr_lit("Cancelando carga (RMB)…");
                log::info("stream cancel load — RMB retarget");
            } else {
                stream_status = "Cola stream (RMB)…";
            }
            return true;
        }
        if (!stream_diff_needed(focus)) {
            log::info("stream RMB skipped — 9×9 already loaded for this focus");
            return false;
        }
        stream_queued_force = false;
        stream_near_first = focus_tile && !world.has_tile(focus_tile->grid_x, focus_tile->grid_y);
        begin_stream_diff(focus);
        return true;
    };

    // Entrypoint menu / picker — same as boot spawn: move 9×9 to the entry tile (not RMB passive pan).
    auto request_tile_stream_for_entrypoint = [&](const map::EntryPoint& ep) -> bool {
        if (cfg.verify_mode) return false;
        log::info("stream entrypoint trigger world=(" + std::to_string(ep.position.x) + "," +
                  std::to_string(ep.position.y) + ") name=\"" + ep.name + "\"");
        // (the ground one lands on first, the rest of the ring right after)
        if (const auto t = world::find_existing_tile_at_world(cfg.global, ep.position.x, ep.position.y))
            stream_near_first = !world.has_tile(t->grid_x, t->grid_y);
        if (stream_busy()) {
            stream_queued_focus = ep;
            stream_queued_force = true;
            if (stream_phase == StreamPhase::Loading && stream_job) {
                stream_job->request_cancel();
                stream_status = omsi::ui::i18n::tr_lit("Cancelando carga (entrypoint)…");
                log::info("stream cancel load — entrypoint retarget");
            } else {
                stream_status = "Cola stream (entrypoint)…";
            }
            return true;
        }
        if (!stream_diff_needed(ep)) {
            log::info("stream entrypoint skipped — 9×9 already loaded for this entry");
            return false;
        }
        stream_queued_force = false;
        begin_stream_diff(ep);
        return true;
    };

    auto kick_queued_stream = [&]() {
        if (!stream_queued_focus) return;
        auto f = *stream_queued_focus;
        stream_queued_focus.reset();
        // Keep stream_queued_force through begin_stream_diff (uncapped unload + worker join).
        const bool force = stream_queued_force;
        stream_defer_force = false;
        if (force || stream_diff_needed(f)) begin_stream_diff(f);
        stream_queued_force = stream_queued_focus && stream_defer_force; // (put off: it stays what it was)
        stream_defer_force = false;
    };

    // Drive / pan follow: never cancel in-flight load (RMB teleport sets force).
    auto request_tile_stream_follow = [&](float editor_x, float editor_y, float editor_z) -> bool {
        if (cfg.verify_mode) return false;
        const auto focus_opt = stream_focus_from_rmb(editor_x, editor_y, editor_z);
        if (!focus_opt) return false;
        const map::EntryPoint& focus = *focus_opt;
        if (stream_busy()) {
            stream_queued_focus = focus;
            stream_queued_force = false;
            return true;
        }
        if (!stream_diff_needed(focus)) return false;
        begin_stream_diff(focus);
        return true;
    };

    float stream_follow_ex = 0.f;
    float stream_follow_ey = 0.f;
    float stream_follow_vx = 0.f, stream_follow_vy = 0.f; // m/s
    double stream_follow_t = 0.0;
    bool stream_follow_init = false;
    auto maybe_stream_follow = [&](float editor_x, float editor_y, float editor_z) -> bool {
        if (cfg.beamng) return false; // BeamNG streams by radius in mod_beamng_frame
        const float dx = editor_x - stream_follow_ex;
        const float dy = editor_y - stream_follow_ey;
        if (stream_follow_init && dx * dx + dy * dy < 10.f * 10.f) return false;
        const double now = glfwGetTime(), dt = now - stream_follow_t;
        const float step = std::sqrt(dx * dx + dy * dy);
        // (a jump is no speed, nor is the first step after a rest)
        if (stream_follow_init && dt > 0.005 && dt < 2.0 && step < 200.f) {
            stream_follow_vx += (static_cast<float>(dx / dt) - stream_follow_vx) * 0.4f;
            stream_follow_vy += (static_cast<float>(dy / dt) - stream_follow_vy) * 0.4f;
        } else {
            stream_follow_vx = stream_follow_vy = 0.f;
        }
        stream_follow_ex = editor_x;
        stream_follow_ey = editor_y;
        stream_follow_t = now;
        stream_follow_init = true;
        // Fetched for where the camera will be once the load is done. The ring's edge is some tiles off anyway; what is
        // missing to the way made in one and a half loads (their time as measured) is looked ahead, never further than
        // the ring reaches back to the camera. A bus at 80 km/h needs none of it, a flight at 100 m/s two tiles.
        float look_x = editor_x, look_y = editor_y;
        const float speed = std::sqrt(stream_follow_vx * stream_follow_vx + stream_follow_vy * stream_follow_vy);
        if (speed > 3.f) {
            const float ring = static_cast<float>(editor_tile_radius) * map::kStandardTileMeters;
            const float way = speed * static_cast<float>((std::clamp)(stream_load_s, 2.0, 12.0)) * 1.5f;
            const float lead = (std::clamp)(way - (ring - 0.5f * map::kStandardTileMeters), 20.f,
                                            (std::max)(120.f, ring - map::kStandardTileMeters));
            look_x = editor_x + stream_follow_vx / speed * lead;
            look_y = editor_y + stream_follow_vy / speed * lead;
            // (past the edge of the map there is nothing to fetch: the camera's own place then)
            if (!world::find_existing_tile_at_world(cfg.global, tile_ox + look_x, tile_oy + look_y)) look_x = editor_x, look_y = editor_y;
        }
        return request_tile_stream_follow(look_x, look_y, editor_z);
    };

    auto queued_focus_tile_differs = [&]() -> bool {
        if (!stream_queued_focus) return false;
        const auto origin = world::find_existing_tile_at_world(
            cfg.global, stream_queued_focus->position.x, stream_queued_focus->position.y);
        if (!origin) return false;
        return origin->grid_x != stream_focus_gx || origin->grid_y != stream_focus_gy;
    };

    // Freshest known mouse world pos: queued focus (mouse already moved again) or the one in flight.
    auto current_focus_xy = [&]() -> std::pair<float, float> {
        if (stream_queued_focus) return {stream_queued_focus->position.x, stream_queued_focus->position.y};
        return {stream_focus_wx, stream_focus_wy};
    };
    auto stream_tile_wanted = [&](std::int32_t gx, std::int32_t gy) -> bool {
        const auto k = tile_key(gx, gy);
        if (stream_inflight_set.count(k)) return true;
        if (stream_wanted_set.empty()) return true;
        return stream_wanted_set.count(k) != 0;
    };
    auto stream_tile_wanted_spline = [&](const map::SplineInst& sp) -> bool {
        if (SplineGpu* g = find_spline_gpu(sp.id)) {
            if (stream_tile_wanted(g->tile_gx, g->tile_gy)) return true;
        }
        const auto origin =
            world::find_existing_tile_at_world(cfg.global, sp.position.x + tile_ox, sp.position.y + tile_oy);
        if (origin && stream_tile_wanted(origin->grid_x, origin->grid_y)) return true;
        if (sp.length > 0.5f) {
            const auto samp = spline::evaluate_spline(sp, sp.length);
            const auto end_tile =
                world::find_existing_tile_at_world(cfg.global, samp.x + tile_ox, samp.y + tile_oy);
            if (end_tile && stream_tile_wanted(end_tile->grid_x, end_tile->grid_y)) return true;
        }
        if (!origin) return true;
        return stream_wanted_set.empty();
    };
    auto stream_focus_editor_xy = [&]() -> std::pair<float, float> {
        const auto [wx, wy] = current_focus_xy();
        return {wx - tile_ox, wy - tile_oy};
    };
    auto stream_spline_near_r = [&]() -> float {
        // UI visual radius only. 0 used to mean "unlimited", which made the spline CPU remesh
        // build EVERY spline in the loaded tiles and block the main thread for many seconds.
        // Use a finite fallback so the remesh batch stays bounded (matches render distance cap).
        constexpr float kSplineFallbackRadiusM = 600.f;
        return editor_visual_radius_m > 0.f ? editor_visual_radius_m : kSplineFallbackRadiusM;
    };
    auto stream_sort_focus_xy = [&]() -> std::pair<float, float> {
        map::EntryPoint f{};
        const auto [wx, wy] = current_focus_xy();
        f.position.x = wx;
        f.position.y = wy;
        const auto pref = stream_prefetch_focus(f);
        return {pref.position.x, pref.position.y};
    };
    auto stream_spline_near = [&](const map::SplineInst& sp) -> bool {
        const auto [ex, ey] = stream_focus_editor_xy();
        return spline::spline_in_radius_xy(sp, ex, ey, stream_spline_near_r());
    };
    // Once a tile is wanted (Chebyshev ring), GPU all SCO/SLI on it; visual radius gates extras.
    auto stream_spline_upload_ok = [&](const map::SplineInst& sp) -> bool {
        if (stream_tile_wanted_spline(sp)) return true;
        return stream_spline_near(sp);
    };

    // Cesium cullRequestsWhileMoving priority / UE streaming distance-based priority:
    // nearest-to-cursor tile's terrain+meshes must appear first, farther tiles fill in after.
    // Cheap reorder (no re-diff, no data loss) — resorted at each pass/phase checkpoint below
    // so priority keeps tracking the mouse even while the rest of the 9x9 keeps streaming.
    auto sort_add_tiles_by_focus = [&](float fx, float fy) {
        auto d2_u64 = [&](std::int32_t gx, std::int32_t gy) -> std::uint64_t {
            const auto o = map::tile_origin_xy(world.tile_layout(), gx, gy);
            float size_m = map::kStandardTileMeters;
            if (const auto* m = world.tile_layout().find_grid(gx, gy)) size_m = m->size_meters;
            const float cx = o.first + size_m * 0.5f - fx;
            const float cy = o.second + size_m * 0.5f - fy;
            const double d2 = static_cast<double>(cx) * static_cast<double>(cx) +
                              static_cast<double>(cy) * static_cast<double>(cy);
            if (d2 <= 0.0) return 0;
            return static_cast<std::uint64_t>(d2);
        };
        auto order_by_d2 = [&](std::size_t n, auto&& key_at) {
            std::vector<std::uint64_t> keys(n);
            std::vector<std::size_t> ord(n);
            for (std::size_t i = 0; i < n; ++i) {
                keys[i] = key_at(i);
                ord[i] = i;
            }
            std::sort(ord.begin(), ord.end(), [&](std::size_t a, std::size_t b) { return keys[a] < keys[b]; });
            return ord;
        };
        {
            const auto ord = order_by_d2(stream_add_tiles.size(), [&](std::size_t i) {
                return d2_u64(stream_add_tiles[i].grid_x, stream_add_tiles[i].grid_y);
            });
            std::vector<map::MapTileData> sorted;
            sorted.reserve(ord.size());
            for (const auto i : ord) sorted.push_back(std::move(stream_add_tiles[i]));
            stream_add_tiles = std::move(sorted);
        }
        {
            const auto ord = order_by_d2(stream_add_meshes.size(), [&](std::size_t i) {
                return d2_u64(stream_add_meshes[i].tile_grid_x, stream_add_meshes[i].tile_grid_y);
            });
            std::vector<world::PlacedMesh> sorted;
            sorted.reserve(ord.size());
            for (const auto i : ord) sorted.push_back(std::move(stream_add_meshes[i]));
            stream_add_meshes = std::move(sorted);
        }
    };

    // Only on explicit teleport while PersistTiles — passive camera queue waits for apply to finish.
    auto abort_stale_stream_apply = [&]() -> bool {
        if (!stream_busy() || !stream_queued_force || !queued_focus_tile_differs()) return false;
        if (stream_phase != StreamPhase::PersistTiles) return false;
        // (only once nothing has to be waited for; it is a phase of a few pictures otherwise)
        if ((stream_persist_thread.joinable() && !stream_persist_done.load()) || !stream_try_join_cpu_workers()) return false;

        log::info("stream abort PersistTiles for teleport — was (" + std::to_string(stream_focus_gx) + "," +
                  std::to_string(stream_focus_gy) + ")");
        if (stream_persist_thread.joinable()) {
            stream_persist_thread.join();
        }
        stream_join_bg_list_jobs();
        stream_persist_stage = 0;
        stream_persist_payload.clear();
        stream_merge_job.reset();
        stream_world = world::World{};
        stream_add_meshes.clear();
        stream_add_tiles.clear();
        stream_remove_grids.clear();
        stream_remove_set.clear();
        stream_doom_boxes.clear();
        stream_sa_enqueue_buf.clear();
        stream_lists_pass = 0;
        stream_finish_pass = 0;
        stream_i = 0;
        stream_phase = StreamPhase::Idle;
        stream_status.clear();
        set_stream_progress(0.f);
        stream_cooldown_frames = 0;
        auto f = *stream_queued_focus;
        stream_queued_focus.reset();
        stream_queued_force = false;
        begin_stream_diff(f);
        return true;
    };

    auto stream_build_remove_caches = [&]() {
        stream_remove_set.clear();
        stream_remove_set.reserve(stream_remove_grids.size() * 2);
        for (const auto& g : stream_remove_grids)
            stream_remove_set.insert(tile_key(g.first, g.second));
        stream_doom_boxes.clear();
        stream_doom_boxes.reserve(stream_remove_grids.size());
        for (const auto& g : stream_remove_grids) {
            const auto [rx, ry] = tile_rel(g.first, g.second);
            float size_m = map::kStandardTileMeters;
            if (const auto* m = world.tile_layout().find_grid(g.first, g.second)) size_m = m->size_meters;
            constexpr float pad = 1.f;
            stream_doom_boxes.push_back(
                StreamDoomBox{rx - pad, rx + size_m + pad, ry - pad, ry + size_m + pad});
        }
    };

    auto stream_kick_lists_job = [&]() {
        if (stream_lists_job) return;
        auto j = std::make_unique<StreamListsJob>();
        j->objects = std::move(edit_objects);
        j->splines = std::move(edit_splines);
        j->attachments = std::move(edit_attachments);
        j->spline_attachments = std::move(edit_spline_attachments);
        j->doom_boxes = stream_doom_boxes;
        j->remove_set = stream_remove_set;
        {
            note_edge_homes(true);
            std::unordered_set<std::int64_t> here;
            for (const auto& t : world.tiles()) {
                here.insert(tile_key(t.grid_x, t.grid_y));
                const auto [rx, ry] = tile_rel(t.grid_x, t.grid_y);
                const float size_m = tile_size_at(t.grid_x, t.grid_y);
                j->stay_boxes.push_back(StreamDoomBox{rx, rx + size_m, ry, ry + size_m});
            }
            const auto stay = [&](const auto& homes, auto& ids) {
                for (const auto& [id, v] : homes)
                    for (const auto& h : v)
                        if (here.count(tile_key(h.gx, h.gy))) ids.insert(id);
            };
            stay(edge_home_obj, j->stay_obj);
            stay(edge_home_spl, j->stay_sli);
        }
        j->transient_obj = stream_transient_obj;
        j->transient_sli = stream_transient_sli;
        j->sa_spawn_list.assign(spline_attach_spawn_ids.begin(), spline_attach_spawn_ids.end());
        j->carry = std::move(stream_carry);
        stream_carry.clear();
        stream_carry_due = false;
        j->deleted_obj = editor_deleted_object_ids;
        j->deleted_sli = editor_deleted_spline_ids;
        j->sa_spawned = sa_spawned_entries;
        {
            const auto [ex, ey] = stream_focus_editor_xy();
            j->focus_ex = ex;
            j->focus_ey = ey;
            j->near_r = stream_spline_near_r();
            j->wanted_tiles = stream_wanted_set;
            for (const auto& g : spline_gpu)
                if (g.alive && g.id != 0) j->alive_spline_gpu.insert(g.id);
            j->object_gpu_list.reserve(scene_places.size());
            for (const auto& sp : scene_places)
                if (sp.alive) j->object_gpu_list.push_back(sp.object_id);
        }
        j->add_rel.reserve(stream_add_tiles.size());
        for (const auto& tile : stream_add_tiles) {
            StreamListsJob::AddRel r{};
            r.gx = tile.grid_x;
            r.gy = tile.grid_y;
            const auto [rx, ry] = tile_rel(tile.grid_x, tile.grid_y);
            r.rx = rx;
            r.ry = ry;
            r.size_m = map::kStandardTileMeters;
            if (const auto* m = world.tile_layout().find_grid(tile.grid_x, tile.grid_y))
                r.size_m = m->size_meters;
            j->add_rel.push_back(r);
        }
        j->add_tiles = std::move(stream_add_tiles);
        j->world_sli.reserve(world.tiles().size());
        for (const auto& t : world.tiles()) {
            StreamListsJob::TileSliSnap s{};
            s.gx = t.grid_x;
            s.gy = t.grid_y;
            s.spline_ids.reserve(t.splines.size());
            for (const auto& sp : t.splines) s.spline_ids.push_back(sp.id);
            j->world_sli.push_back(std::move(s));
        }
        std::unordered_set<std::int64_t> have_hf;
        have_hf.reserve(terrain_fields.size() * 2);
        for (const auto& tf : terrain_fields) {
            if (!tf.heights.empty() || !tf.heights_base.empty())
                have_hf.insert(tile_key(tf.grid_x, tf.grid_y));
        }
        StreamListsJob* raw = j.get();
        j->thread = std::thread([raw, have_hf = std::move(have_hf), ask = stream_ask_kind, warm = stream_warm_kinds, kind_of = stream_kind_of]() {
          const omsi::BelowNormal quiet;
          try { // an exception escaping a std::thread terminates the editor
            const auto job_t0 = std::chrono::steady_clock::now();
            raw->sa_spawn_ids.insert(raw->sa_spawn_list.begin(), raw->sa_spawn_list.end());
            raw->alive_object_gpu.reserve(raw->object_gpu_list.size());
            raw->alive_object_gpu.insert(raw->object_gpu_list.begin(), raw->object_gpu_list.end());
            auto tk = [](std::int32_t gx, std::int32_t gy) -> std::int64_t {
                return (static_cast<std::int64_t>(gx) << 32) | static_cast<std::uint32_t>(gy);
            };
            auto doomed_xy = [&](float ex, float ey) {
                const auto in = [&](const StreamDoomBox& b) { return ex >= b.min_x && ex <= b.max_x && ey >= b.min_y && ey <= b.max_y; };
                return std::any_of(raw->doom_boxes.begin(), raw->doom_boxes.end(), in) &&
                       std::none_of(raw->stay_boxes.begin(), raw->stay_boxes.end(), in);
            };
            {
                std::size_t i = 0;
                while (i < raw->objects.size()) {
                    auto& o = raw->objects[i];
                    const bool keep = raw->transient_obj.count(o.id) || raw->sa_spawn_ids.count(o.id) || raw->stay_obj.count(o.id) ||
                                      !doomed_xy(o.position.x, o.position.y);
                    if (keep) ++i;
                    else {
                        o = std::move(raw->objects.back());
                        raw->objects.pop_back();
                    }
                }
            }
            {
                std::size_t i = 0;
                while (i < raw->splines.size()) {
                    auto& s = raw->splines[i];
                    float end_x = s.position.x, end_y = s.position.y;
                    if (s.length > 0.5f) {
                        const auto samp = spline::evaluate_spline(s, s.length);
                        end_x = samp.x;
                        end_y = samp.y;
                    }
                    const bool keep = raw->transient_sli.count(s.id) != 0 || raw->stay_sli.count(s.id) != 0 || !doomed_xy(s.position.x, s.position.y) ||
                                      !doomed_xy(end_x, end_y);
                    if (keep) ++i;
                    else {
                        s = std::move(raw->splines.back());
                        raw->splines.pop_back();
                    }
                }
            }
            std::unordered_set<std::int32_t> have_obj;
            have_obj.reserve(raw->objects.size() * 2);
            for (const auto& o : raw->objects) have_obj.insert(o.id);
            {
                std::vector<map::MapAttachObjectInst> keep_att;
                keep_att.reserve(raw->attachments.size());
                // (kept while its PARENT is here: the child only becomes an object when it is hung on, so
                //  filtering by the child dropped every [attachObj] not hung on yet - strsgnpN's sign
                //  never appeared after the first stream)
                std::unordered_set<std::int32_t> kept_child;
                for (const auto& a : raw->attachments)
                    if ((have_obj.count(a.child_id) || have_obj.count(a.parent_id)) && kept_child.insert(a.child_id).second)
                        keep_att.push_back(a);
                raw->attachments.swap(keep_att);
            }
            for (std::size_t ei = 0; ei < raw->spline_attachments.size(); ++ei) {
                const auto& e = raw->spline_attachments[ei];
                if (raw->remove_set.count(tk(e.tile_gx, e.tile_gy))) raw->sa_doomed.push_back(ei);
            }
            std::unordered_set<std::int32_t> have_sli;
            have_sli.reserve(raw->splines.size() * 2);
            for (const auto& s : raw->splines) have_sli.insert(s.id);
            auto find_sa = [&](std::int32_t gx, std::int32_t gy, std::int32_t id) -> std::optional<std::size_t> {
                if (id <= 0) return std::nullopt;
                for (std::size_t i = 0; i < raw->spline_attachments.size(); ++i) {
                    const auto& e = raw->spline_attachments[i];
                    if (e.tile_gx == gx && e.tile_gy == gy && e.att.instance_id == id) return i;
                }
                return std::nullopt;
            };
            for (std::size_t ti = 0; ti < raw->add_tiles.size(); ++ti) {
                const auto& tile = raw->add_tiles[ti];
                float rx = 0.f, ry = 0.f;
                if (ti < raw->add_rel.size()) {
                    rx = raw->add_rel[ti].rx;
                    ry = raw->add_rel[ti].ry;
                }
                std::unordered_set<std::int32_t> tile_sa_inst_ids;
                for (const auto& sa : tile.spline_attachments)
                    if (sa.instance_id > 0) tile_sa_inst_ids.insert(sa.instance_id);
                for (const auto& o : tile.objects) {
                    if (tile_sa_inst_ids.count(o.id)) continue;
                    if (raw->deleted_obj.count(o.id)) continue;
                    if (have_obj.count(o.id)) continue;
                    auto c = o;
                    c.position.x += rx;
                    c.position.y += ry;
                    have_obj.insert(c.id);
                    raw->new_objects.push_back({c.id, tile.grid_x, tile.grid_y, c.position.x, c.position.y});
                    raw->objects.push_back(std::move(c));
                }
                for (const auto& s : tile.splines) {
                    if (raw->deleted_sli.count(s.id)) continue;
                    if (have_sli.count(s.id)) continue;
                    auto c = s;
                    c.position.x += rx;
                    c.position.y += ry;
                    have_sli.insert(c.id);
                    raw->new_spline_ids.push_back(c.id);
                    raw->splines.push_back(std::move(c));
                }
                {
                    std::unordered_set<std::int32_t> had;
                    for (const auto& a : raw->attachments) had.insert(a.child_id);
                    for (const auto& a : tile.attachments)
                        if (had.insert(a.child_id).second) raw->attachments.push_back(a);
                }
                for (const auto& sa : tile.spline_attachments) {
                    if (sa.instance_id > 0 && raw->deleted_obj.count(sa.instance_id)) continue;
                    if (const auto existing = find_sa(tile.grid_x, tile.grid_y, sa.instance_id)) {
                        auto& e = raw->spline_attachments[*existing];
                        e.att = sa;
                        e.tile_spline_count = static_cast<std::int32_t>(tile.splines.size());
                        if (!raw->sa_spawned.count(*existing)) raw->sa_enqueue.push_back(*existing);
                        raw->sa_touched = true;
                        continue;
                    }
                    EditSplineAttachmentEntry e{};
                    e.att = sa;
                    e.tile_gx = tile.grid_x;
                    e.tile_gy = tile.grid_y;
                    e.tile_spline_count = static_cast<std::int32_t>(tile.splines.size());
                    raw->spline_attachments.push_back(std::move(e));
                    raw->sa_enqueue.push_back(raw->spline_attachments.size() - 1);
                    raw->sa_touched = true;
                }
            }
            std::unordered_map<std::int32_t, std::size_t> sli_idx;
            sli_idx.reserve(raw->splines.size() * 2);
            for (std::size_t ei = 0; ei < raw->splines.size(); ++ei) sli_idx[raw->splines[ei].id] = ei;
            for (const auto& snap : raw->world_sli) {
                auto& idx_vec = raw->local_sli_idx[tk(snap.gx, snap.gy)];
                idx_vec.assign(snap.spline_ids.size(), static_cast<std::size_t>(-1));
                for (std::size_t si = 0; si < snap.spline_ids.size(); ++si) {
                    const auto it = sli_idx.find(snap.spline_ids[si]);
                    if (it != sli_idx.end()) idx_vec[si] = it->second;
                }
            }
            for (const auto& snap : raw->world_sli) {
                for (std::int32_t i = 0; i < static_cast<std::int32_t>(snap.spline_ids.size()); ++i)
                    raw->global_index.push_back({snap.gx, snap.gy, i});
            }
            {
                // Fan-out heightfile IO across JobSystem (same work, all cores).
                struct HfJob {
                    std::size_t ti = 0;
                    std::int32_t gx = 0;
                    std::int32_t gy = 0;
                    float size_m = map::kStandardTileMeters;
                    float rx = 0.f;
                    float ry = 0.f;
                    std::filesystem::path path;
                };
                std::vector<HfJob> hf_jobs;
                hf_jobs.reserve(raw->add_tiles.size());
                for (std::size_t ti = 0; ti < raw->add_tiles.size(); ++ti) {
                    const auto& tile = raw->add_tiles[ti];
                    if (have_hf.count(tk(tile.grid_x, tile.grid_y))) continue;
                    HfJob j{};
                    j.ti = ti;
                    j.gx = tile.grid_x;
                    j.gy = tile.grid_y;
                    j.path = tile.path;
                    if (ti < raw->add_rel.size()) {
                        j.size_m = raw->add_rel[ti].size_m;
                        j.rx = raw->add_rel[ti].rx;
                        j.ry = raw->add_rel[ti].ry;
                    }
                    hf_jobs.push_back(std::move(j));
                }
                std::vector<std::optional<TerrainHeightField>> hf_out(hf_jobs.size());
                if (!hf_jobs.empty()) {
                    omsi::JobSystem::global().parallel_for(
                        0, hf_jobs.size(),
                        [&](std::size_t i) {
                            if (auto heights = editor::load_terrain_heights(hf_jobs[i].path)) {
                                TerrainHeightField field{};
                                field.grid_x = hf_jobs[i].gx;
                                field.grid_y = hf_jobs[i].gy;
                                field.rel_x = hf_jobs[i].rx;
                                field.rel_y = hf_jobs[i].ry;
                                field.size_m = hf_jobs[i].size_m;
                                field.heights_base = std::move(*heights);
                                hf_out[i] = std::move(field);
                            }
                        },
                        1, omsi::JobSystem::Priority::Low);
                }
                for (auto& f : hf_out)
                    if (f) raw->extra_heights.push_back(std::move(*f));
            }
            {
                std::unordered_set<std::int32_t> already;
                already.reserve(raw->new_spline_ids.size() * 2 + 16);
                for (const auto id : raw->new_spline_ids) already.insert(id);
                for (const auto& s : raw->splines) {
                    if (already.count(s.id)) continue;
                    if (raw->alive_spline_gpu.count(s.id)) continue;
                    const bool near_focus =
                        spline::spline_in_radius_xy(s, raw->focus_ex, raw->focus_ey, raw->near_r);
                    if (!near_focus) continue;
                    raw->new_spline_ids.push_back(s.id);
                    already.insert(s.id);
                    ++raw->revived_s;
                }
                std::unordered_set<std::int32_t> already_o;
                already_o.reserve(raw->new_objects.size() * 2 + 16);
                for (const auto& no : raw->new_objects) already_o.insert(no.id);
                // what the last load did not get round to
                for (const auto& no : raw->carry) {
                    if (!have_obj.count(no.id) || raw->alive_object_gpu.count(no.id) || !already_o.insert(no.id).second) continue;
                    raw->new_objects.push_back(no);
                }
                const float r2 = raw->near_r * raw->near_r;
                for (const auto& o : raw->objects) {
                    if (already_o.count(o.id)) continue;
                    if (raw->deleted_obj.count(o.id)) continue;
                    if (raw->sa_spawn_ids.count(o.id)) continue;
                    if (raw->alive_object_gpu.count(o.id)) continue;
                    const float dx = o.position.x - raw->focus_ex;
                    const float dy = o.position.y - raw->focus_ey;
                    if (dx * dx + dy * dy > r2) continue;
                    raw->new_objects.push_back({o.id, -2000000000, 0, o.position.x, o.position.y});
                    already_o.insert(o.id);
                    ++raw->revived_o;
                }
                std::unordered_map<std::int32_t, int> sli_cnt, obj_cnt;
                for (const auto& s : raw->splines) ++sli_cnt[s.id];
                for (const auto& o : raw->objects) ++obj_cnt[o.id];
                for (const auto& [id, c] : sli_cnt)
                    if (c > 1) ++raw->dup_s;
                for (const auto& [id, c] : obj_cnt)
                    if (c > 1) ++raw->dup_o;
            }
            // What the main thread did with the finished lists, a picture's time over ten thousand objects each: the
            // place of every object, the table of their positions, the ground tag of the attached ones, the order of
            // what is new (nearest first).
            // (room for the attached ones that are added one by one later: the list of a big map grew, copied whole, in
            //  the middle of a picture)
            raw->objects.reserve(raw->objects.size() + raw->objects.size() / 8 + raw->attachments.size() + 256);
            raw->obj_at.reserve(raw->objects.size() * 2 + 1);
            for (std::size_t i = 0; i < raw->objects.size(); ++i) raw->obj_at[raw->objects[i].id] = i;
            for (const auto& a : raw->attachments) { // attachObj AlignTerrain tag lives on the attachment
                if (!a.align_terrain) continue;
                if (const auto it = raw->obj_at.find(a.child_id); it != raw->obj_at.end()) raw->objects[it->second].align_terrain = true;
            }
            raw->soa.rebuild_from(raw->objects);
            map::compute_spline_length_accum(raw->splines);
            { // the snapshot the ground is stamped with (as make_restamp_context)
                std::vector<editor::TerrainRestampObjectIn> objs;
                for (const auto& o : raw->objects)
                    if (o.align_terrain)
                        objs.push_back({o.position.x, o.position.y, o.position.z, o.rotation_deg.z, o.sco_path, o.rotation_deg.x});
                std::vector<editor::TerrainRestampSaIn> sas;
                for (const auto& e : raw->spline_attachments) {
                    if (!e.att.align_terrain) continue;
                    std::size_t parent = static_cast<std::size_t>(-1);
                    if (e.parent_spline_id > 0)
                        if (const auto it = sli_idx.find(e.parent_spline_id); it != sli_idx.end()) parent = it->second;
                    if (parent == static_cast<std::size_t>(-1) && e.att.spline_index >= 0) {
                        const auto it = raw->local_sli_idx.find(tk(e.tile_gx, e.tile_gy));
                        if (it != raw->local_sli_idx.end() && static_cast<std::size_t>(e.att.spline_index) < it->second.size())
                            parent = it->second[static_cast<std::size_t>(e.att.spline_index)];
                    }
                    if (parent >= raw->splines.size()) continue;
                    editor::TerrainRestampSaIn in;
                    in.att = e.att;
                    in.parent_index = static_cast<std::int32_t>(parent);
                    sas.push_back(std::move(in));
                }
                raw->stamp = editor::TerrainRestampContext::build(raw->splines, std::move(objs), std::move(sas));
                raw->stamp->ensure_prepared();
            }
            {
                std::unordered_map<std::int32_t, float> d2;
                d2.reserve(raw->new_spline_ids.size() * 2 + 1);
                for (const auto id : raw->new_spline_ids)
                    if (const auto it = sli_idx.find(id); it != sli_idx.end())
                        d2[id] = spline::spline_focus_dist2_xy(raw->splines[it->second], raw->focus_ex, raw->focus_ey);
                const auto far_of = [&](std::int32_t id) {
                    const auto it = d2.find(id);
                    return it == d2.end() ? 1.e30f : it->second;
                };
                std::sort(raw->new_spline_ids.begin(), raw->new_spline_ids.end(),
                          [&](std::int32_t a, std::int32_t b) { return far_of(a) < far_of(b); });
                const auto off = [&](const StreamNewObject& o) {
                    const float dx = o.x - raw->focus_ex, dy = o.y - raw->focus_ey;
                    return dx * dx + dy * dy;
                };
                std::sort(raw->new_objects.begin(), raw->new_objects.end(),
                          [&](const StreamNewObject& a, const StreamNewObject& b) { return off(a) < off(b); });
            }
            // Their kinds are read from now on, while the roads go in: the nearest kind last, for the pool takes the one
            // asked for last first.
            {
                std::vector<const map::MapObjectInst*> first;
                std::unordered_set<std::wstring> seen;
                for (const auto& no : raw->new_objects) {
                    const auto it = raw->obj_at.find(no.id);
                    if (it == raw->obj_at.end()) continue;
                    const auto& o = raw->objects[it->second];
                    if (seen.insert(kind_of(o.sco_path, o.tree_texture)).second) first.push_back(&o);
                }
                std::vector<std::filesystem::path> known; // (read in an earlier load)
                {
                    std::lock_guard<std::mutex> lk(s_kinds.mu);
                    for (const auto* o : first)
                        if (s_kinds.ready.count(kind_of(o->sco_path, o->tree_texture))) known.push_back(o->sco_path);
                }
                warm(std::move(known));
                for (auto it = first.rbegin(); it != first.rend(); ++it)
                    ask(kind_of((*it)->sco_path, (*it)->tree_texture), (*it)->sco_path, (*it)->tree_texture);
            }
            raw->job_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - job_t0).count();
          } catch (const std::exception& ex) {
            log::warn(std::string("stream lists job aborted: ") + ex.what());
          } catch (...) {
            log::warn("stream lists job aborted (unknown exception)");
          }
            raw->done.store(true, std::memory_order_release);
        });
        stream_lists_job = std::move(j);
        sa_pause_lists = true;
    };

    auto stream_begin_prep_lists = [&]() {
        stream_phase = StreamPhase::PrepLists;
        stream_lists_t0 = std::chrono::steady_clock::now();
        stream_lists_pass = 0;
        stream_i = 0;
        stream_sa_enqueue_buf.clear();
        stream_transient_obj.clear();
        stream_transient_sli.clear();
        for (const auto& o : transient_objects) stream_transient_obj.insert(o.id);
        for (const auto& s : transient_splines) stream_transient_sli.insert(s.id);
        stream_keep_sid =
            (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
                ? edit_splines[static_cast<std::size_t>(selected_spline)].id
                : -1;
        stream_keep_oid =
            (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size())
                ? edit_objects[static_cast<std::size_t>(selected_object)].id
                : -1;
        log_watch_scos("streamPrepListsBefore");
        stream_status = "Diff lists (bg)…";
        log::info("stream PrepLists begin objs=" + std::to_string(edit_objects.size()) + " splines=" +
                  std::to_string(edit_splines.size()) + " add_tiles=" +
                  std::to_string(stream_add_tiles.size()));
        stream_tree_i = 0;
        stream_kick_lists_job();
    };

    auto stream_goto_after_upload_meshes = [&]() {
        stream_shift_i = 0;
        stream_shift_pass = 0;
        if (stream_remove_grids.empty()) {
            log::info("stream skip PrepShiftGpu (no removes)");
            stream_begin_prep_lists();
        } else {
            stream_phase = StreamPhase::PrepShiftGpu;
            stream_status = "Diff GPU shift...";
            log::info("stream PrepShiftGpu begin removes=" + std::to_string(stream_remove_grids.size()) +
                      " places=" + std::to_string(scene_places.size()) + " terrains=" +
                      std::to_string(terrain_chunks.size()) + " splines_gpu=" +
                      std::to_string(spline_gpu.size()));
            stream_prepshift_t0 = std::chrono::steady_clock::now();
        }
    };

    // Trees + .x-only SCOs are not in stream_add_meshes (world_loader skips them). Also resync Z once
    // terrain heights from PrepLists pass 8 exist.
    auto stream_spawn_object_gpu = [&](map::MapObjectInst& o, const std::int32_t tgx, const std::int32_t tgy) {
        const auto spawn_t0 = std::chrono::steady_clock::now();
        // Inner lambda keeps one exit path so even early-return cases can be timed consistently.
        [&]() {
            if (!stream_tile_wanted(tgx, tgy)) return;
            if (editor_deleted_object_ids.count(o.id)) return;
            if (spline_attach_spawn_ids.count(o.id)) return;
            // Meter visual radius: do not GPU-spawn SCOs well outside the draw disk (tile residency still holds).
            if (!visual_load_in_radius(o.position.x, o.position.y)) return;
            if (object_has_alive_gpu(o.id)) {
                // Abs/path SCOs already on GPU: visibility-only — do not resync Z from terrain.
                bool abs_z = false;
                if (const sco::SceneryObject* sco = cached_sco(o.sco_path)) abs_z = sco::skip_terrain_add(*sco);
                if (!abs_z) sync_object_gpu(o);
                return;
            }
            // (not read yet: placed by the streaming itself as soon as it is)
            if (!stream_kind_ready(o)) {
                stream_carry.push_back({o.id, tgx, tgy, o.position.x, o.position.y});
                stream_carry_due = true;
                return;
            }
            spawn_one_object_gpu(o, tgx, tgy);
        }();
        const double spawn_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - spawn_t0).count();
        if (spawn_ms >= 8.0) {
            log::warn("STREAM_SPAWN_SLOW id=" + std::to_string(o.id) + " ms=" +
                      std::to_string(spawn_ms) + " tile=" + std::to_string(tgx) + "," +
                      std::to_string(tgy) + " sco=" + omsi::path_utf8(o.sco_path.filename()));
        }
    };

// Terrain tiles prepared off the main thread: restamp + heightfield/polycut applied to the mesh + texture
        // decode run on workers; the main thread only does the GPU append (one tile per frame).
        struct TerrainGpuDone {
            std::int32_t gx = 0, gy = 0;
            float rx = 0.f, ry = 0.f;
            editor::TerrainRestampResult res;
            decltype(editor::LocalTerrainTile::mesh) mesh;
            std::shared_ptr<const gfx::BufferMesh> base; // the same, kept for the cut mesh near the camera
            std::filesystem::path texture_path;
        };
        struct TerrainGpuQueue {
            std::mutex mu;
            std::deque<TerrainGpuDone> done;
            std::atomic<int> pending{0}; // submitted and not yet popped by the main thread
        };
        const auto stream_terrain_q = std::make_shared<TerrainGpuQueue>();

    auto pump_stream_apply = [&]() {
        // Low-rate steady-state snapshot. This is intentionally independent of the
        // renderer PERF60 report so we can correlate "20 FPS after loading" with
        // the amount of world state that remains alive.
        static std::uint32_t s_perf_stream_state = 0;
        if ((++s_perf_stream_state % 300u) == 1u && stream_phase == StreamPhase::Idle) {
            std::size_t alive_scene = 0;
            for (const auto& sp : scene_places)
                if (sp.alive) ++alive_scene;
            std::size_t alive_terrain = 0;
            for (const auto& tc : terrain_chunks)
                if (tc.alive) ++alive_terrain;
            std::size_t alive_splines = 0;
            for (const auto& sg : spline_gpu)
                if (sg.alive) ++alive_splines;
            std::size_t alive_markers = 0;
            for (const auto& mk : end_markers)
                if (mk.alive) ++alive_markers;
            std::size_t alive_rails = 0;
            for (const auto& r : path_rails)
                if (r.alive) ++alive_rails;
            log::info("STREAM_STATE tiles=" + std::to_string(world.tiles().size()) +
                      " edit_objects=" + std::to_string(edit_objects.size()) +
                      " scene_alive=" + std::to_string(alive_scene) +
                      " terrain_alive=" + std::to_string(alive_terrain) +
                      " spline_alive=" + std::to_string(alive_splines) +
                      " markers_alive=" + std::to_string(alive_markers) +
                      " rails_alive=" + std::to_string(alive_rails) +
                      " gpu_chunks=" + std::to_string(renderer.chunk_count()) +
                      " sa_stale=" + std::to_string(sa_stale_cpu_n) +
                      " sa_empty_along=" + std::to_string(sa_empty_along_n));
        }

        // UE-style AsyncLoadingTimeLimit. Budget starts when GPU work begins (see
        // stream_budget_begin) — NOT before joining CPU workers, or UploadTerrain/Meshes
        // can stick at 0/N forever after join ate the whole window.
        // Time slice (UE AsyncLoadingTimeLimit style). Upload phases were finishing in <1ms
        // but stopped at 12 items — raise window so byte budget can actually fill.
        // Soft budgets: idle protects 60 FPS; RMB stream may use holgura down to 30 FPS (≤16 ms).
        // Never 28 ms (that alone caps you ~35 FPS).
        if (!g_stream_budget_inited) {
            const double target_frame_ms =
                omsi::load_turbo_enabled() ? (1000.0 / 60.0) : (1000.0 / 30.0);
            g_stream_budget =
                omsi::FrameBudget::for_stream(stream_queued_force, g_stream_last_render_ms, target_frame_ms, 16.0);
            g_stream_budget_inited = true;
        } else {
            g_stream_budget.adapt(g_stream_last_render_ms);
        }
        omsi::FrameBudget& frame_budget = g_stream_budget;
        auto& gov = omsi::LoadGovernor::global();
        const bool covered = stream_covered();
        {
            // Time slice = what the shared governor leaves this frame (never collapses to 1 ms on a heavy UI frame);
            // once the window is seen no more than stream_ms of it (a map coming in was "loading" to the governor, with
            // 8-16 ms a picture, however long the user had been driving about in it).
            const double left = (std::max)(0.5, gov.remaining_ms());
            const double slice = covered ? left : (std::min)(left, stream_ms);
            frame_budget.target_ms = frame_budget.cpu_ms_hard = slice;
            frame_budget.cpu_ms_soft = slice * 0.85;
            frame_budget.slice_max_ms = gov.slice_ms();
            frame_budget.target_bytes = 64ull << 20;
            frame_budget.upload_bytes = frame_budget.geometry_bytes = frame_budget.target_bytes;
            frame_budget.target_weighted = static_cast<double>(frame_budget.target_bytes) * frame_budget.io_weight;
        }

        auto budget_end = std::chrono::steady_clock::now() +
                          std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                              std::chrono::duration<double, std::milli>(frame_budget.cpu_ms_hard));
        const auto phase_t0 = std::chrono::steady_clock::now();
        auto budget_ok = [&]() { return std::chrono::steady_clock::now() < budget_end; };
        auto stream_budget_begin = [&]() {
            frame_budget.begin_phase(frame_budget.target_ms);
            budget_end = frame_budget.deadline;
        };
        auto estimate_o3d_cost = [](const o3d::MappedO3D* m) -> omsi::FrameBudget::WorkCost {
            omsi::FrameBudget::WorkCost c;
            if (!m || !m->valid()) {
                c.bytes = 64ull * 1024ull;
                c.vertices = 256;
                c.indices = 512;
                c.est_ms = 0.2;
                return c;
            }
            const auto& mesh = m->mesh();
            c.vertices = mesh.vertex_count;
            c.indices = static_cast<std::uint64_t>(mesh.triangle_count) * 3ull;
            const std::size_t vb = static_cast<std::size_t>(mesh.vertex_count) * 32ull;
            const std::size_t ib = mesh.long_triangle_indices
                                       ? static_cast<std::size_t>(mesh.triangle_count) * 14ull
                                       : static_cast<std::size_t>(mesh.triangle_count) * 8ull;
            c.bytes = vb + ib + 4096ull;
            c.draws = 1;
            c.materials = 1;
            const auto bps = omsi::HardwareProfile::global().memcpy_bps;
            c.est_ms = static_cast<double>(c.bytes) / (static_cast<double>(bps) / 1000.0) + 0.15;
            return c;
        };
        auto estimate_o3d_bytes = [&](const o3d::MappedO3D* m) -> std::size_t {
            return static_cast<std::size_t>(estimate_o3d_cost(m).bytes);
        };
        auto estimate_spline_slot_bytes = [](const std::vector<spline::SplineMesh>& meshes) -> std::size_t {
            std::size_t b = 0;
            for (const auto& sm : meshes) {
                b += sm.vertices.size() * sizeof(sm.vertices[0]);
                b += sm.indices.size() * sizeof(sm.indices[0]);
            }
            return b + 64ull * 1024ull;
        };
        auto estimate_stream_mesh_cost = [&](const world::PlacedMesh& pm,
                                             const model_cfg::ModelCfgMeshEntry* matl) -> omsi::FrameBudget::WorkCost {
            auto c = estimate_o3d_cost(pm.o3d.get());
            std::string key = o3d_gpu_key(pm.source_path.empty() && pm.o3d ? pm.o3d->path() : pm.source_path, matl);
            if (sco::sco_faces_known(pm.sco_path))
                if (const auto* of = cached_sco(pm.sco_path); of && sco::sco_faces_turned(*of, pm.sco_path)) key += "|2s";
            const bool unique_tex =
                matl && (matl->on_surface ||
                         std::any_of(matl->materials.begin(), matl->materials.end(),
                                     [](const model_cfg::ModelCfgMaterial& m) {
                                         return m.use_text_texture.has_value() || m.freetex_label.has_value() ||
                                                m.is_matl_change;
                                     }));
            if (!unique_tex && o3d_gpu_proto.find(key) != o3d_gpu_proto.end()) {
                c.est_ms = 0.01;
                c.bytes = 0;
                c.weight = 1.0;
                c.is_clone = true;
                c.touches_io = false;
                return c;
            }
            // (its vertices and textures are in memory: o3d_assets_ready is asked before)
            c.est_ms += 0.25;
            return c;
        };
        auto stream_work_ok = [&](const omsi::FrameBudget::WorkCost& c) {
            if (frame_budget.expired() || !frame_budget.time_ok()) {
                if (frame_budget.used_items > 0) return false;
                if (c.est_ms > frame_budget.slice_max_ms) return false;
            }
            return frame_budget.can_accept(c);
        };
        auto stream_work_consume = [&](const omsi::FrameBudget::WorkCost& c) {
            frame_budget.consume(c);
        };
        // Longer than 3 ms with the window on the screen: said in the log, with what was at work (at most twice a second).
        struct Watch {
            const bool on;
            const StreamPhase was;
            const char* what = "";
            std::string name;
            const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
            ~Watch() {
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                static auto s_said = std::chrono::steady_clock::time_point{};
                if (!on || ms <= 3.0 || std::chrono::steady_clock::now() - s_said < std::chrono::milliseconds(500)) return;
                s_said = std::chrono::steady_clock::now();
                log::warn("STREAM_OVER ms=" + std::to_string(ms) + " phase=" + std::to_string(static_cast<int>(was)) + " " + what + " " + name);
            }
        } watch{!covered, stream_phase};
        if (abort_stale_stream_apply()) return;
        if (stream_phase == StreamPhase::Idle && stream_queued_focus) {
            kick_queued_stream();
            if (stream_phase == StreamPhase::Idle) return;
        }
        // Objects left over with no load after them: placed on their own.
        if (stream_phase == StreamPhase::Idle && stream_carry_due && !stream_carry.empty()) {
            stream_carry_due = false;
            stream_new_objects = std::move(stream_carry);
            stream_carry.clear();
            stream_i = stream_scan = 0;
            stream_new_xy = true;
            stream_sorted_t = -1.0;
            stream_scenery_t0 = stream_moved_t = glfwGetTime();
            stream_diff_t0 = 0.0;
            stream_phase = StreamPhase::UploadScenery;
            log::info("stream UploadScenery left over n=" + std::to_string(stream_new_objects.size()));
        }

        if (stream_phase == StreamPhase::Loading && stream_job) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.loading_poll");
            const auto progress = stream_job->poll();
            stream_status = progress.status.empty() ? omsi::ui::i18n::tr_lit("Cargando tiles nuevos...") : progress.status;
            set_stream_progress(progress.fraction * 0.20f);
            if (!progress.done || !stream_job->finished()) return;
            if (++stream_job_seen_done < 4) return; // (its thread is still letting go of what it read: not waited for)
            stream_job_seen_done = 0;
            stream_world = stream_job->take_world();
            free_elsewhere(std::move(stream_job));
            stream_job.reset();
            if (progress.cancelled || progress.failed) {
                if (progress.failed && !progress.cancelled) log::warn("tile stream failed: " + progress.status);
                stream_world = world::World{};
                stream_phase = StreamPhase::Idle;
                stream_status.clear();
                set_stream_progress(0.f);
                stream_cooldown_frames = 0;
                kick_queued_stream();
                return;
            }
            watch.what = "loaded";
            stream_loaded();
            return;
        }

        if (stream_phase == StreamPhase::PersistTiles) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.persist_tiles");
            if (view_only) {
                stream_phase = StreamPhase::PrepShiftMerge;
                stream_status = "Diff merge...";
                return;
            }
            // Stage 0: sync lists on main thread (1 tile / slice) — no disk yet.
            // Stage 1: write_tile_map_file on worker (UE AsyncLoadingThread pattern).
            if (stream_persist_stage == 0) {
                while (stream_shift_i < stream_remove_grids.size() &&
                       std::chrono::steady_clock::now() < budget_end) {
                    const auto g = stream_remove_grids[stream_shift_i++];
                    // Only edited tiles are written. (Every unloaded tile was re-serialized into the edit copy: a
                    // tile never touched then differed from the map by its bytes, so leaving the map asked to
                    // "save changes" after just flying around - and a Yes rewrote untouched tiles of the map. An
                    // edited tile is not unloaded anyway: see the dirty checks in the diff.)
                    if (!dirty_tile_keys.count(tile_dirty_key(g.first, g.second))) continue;
                    for (auto& tile : world.tiles_mut()) {
                        if (tile.grid_x != g.first || tile.grid_y != g.second) continue;
                        sync_tile_lists_only(tile);
                        stream_persist_payload.emplace_back(tile.path, tile);
                        break;
                    }
                }
                stream_status = omsi::ui::i18n::tr_lit("Guardando tiles (sync) ") + std::to_string(stream_shift_i) + "/" +
                                std::to_string(stream_remove_grids.size());
                if (stream_shift_i < stream_remove_grids.size()) return;
                stream_persist_done = false;
                stream_persist_stage = 1;
                stream_persist_thread = std::thread([payload = std::move(stream_persist_payload),
                                                     omsi = stream_persist_omsi,
                                                     ws = cfg.workspace,
                                                     &done = stream_persist_done]() mutable {
                    const omsi::BelowNormal quiet;
                    for (auto& [path, tile] : payload) {
                        if (!ws || ws->actual_dir.empty()) {
                            omsi::log::warn("persist tile async refused (no workspace) " + omsi::path_utf8(path));
                            continue;
                        }
                        std::filesystem::path write_path = map::workspace_overlay_write_path(*ws, path);
                        if (write_path.empty()) {
                            omsi::log::warn("persist tile async refused " + omsi::path_utf8(path));
                            continue;
                        }
                        const auto read_fb = map::workspace_tile_map_for_read(&*ws, path);
                        if (!map::write_tile_map_file(write_path, tile, omsi, read_fb))
                            omsi::log::warn("persist tile async failed " + omsi::path_utf8(write_path));
                    }
                    done = true;
                });
                stream_persist_payload.clear();
                stream_status = omsi::ui::i18n::tr_lit("Guardando tiles (async)…");
                return;
            }
            if (!stream_persist_done.load()) {
                stream_status = omsi::ui::i18n::tr_lit("Guardando tiles (async)…");
                return;
            }
            if (stream_persist_thread.joinable()) stream_persist_thread.join();
            stream_persist_stage = 0;
            // Tiles written on unload are clean now.
            for (const auto& g : stream_remove_grids)
                dirty_tile_keys.erase(tile_dirty_key(g.first, g.second));
            stream_phase = StreamPhase::PrepShiftMerge;
            stream_status = "Diff merge...";
            return;
        }

        if (stream_phase == StreamPhase::PrepShiftMerge) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.prep_shift_merge");
            watch.what = "merge";
            stream_add_meshes.clear();
            stream_add_tiles.clear();
            stream_stamp.reset();
            if (stream_merge_job) { // (none when tiles only go)
                if (!stream_merge_job->done.load(std::memory_order_acquire)) return;
                stream_add_meshes = std::move(stream_merge_job->meshes);
                stream_add_tiles = std::move(stream_merge_job->tiles);
                stream_stamp = std::move(stream_merge_job->stamp);
                stream_world = std::move(stream_merge_job->from);
                free_elsewhere(std::move(stream_merge_job));
                stream_merge_job.reset();
            }
            stream_inflight_set.clear();
            stream_inflight_set.reserve(stream_add_tiles.size() * 2 + 8);
            for (const auto& t : stream_add_tiles) stream_inflight_set.insert(tile_key(t.grid_x, t.grid_y));
            {
                const auto [fx, fy] = stream_sort_focus_xy();
                sort_add_tiles_by_focus(fx, fy);
            }
            stream_kick_terrain_cpu();
            stream_kick_mesh_tex_prefetch();

            const float old_ox = tile_ox;
            const float old_oy = tile_oy;
            (void)old_ox;
            (void)old_oy;

            {
                std::unordered_set<std::int64_t> leaving; // (what they have is in their files: nobody else is to write it)
                for (const auto& g : stream_remove_grids) leaving.insert(tile_key(g.first, g.second));
                note_edge_homes(true);
                if (!leaving.empty()) note_tiles_leaving(leaving);
                for (const auto k : leaving) edge_noted.erase(k);
            }
            if (!stream_remove_grids.empty()) { // (what goes is freed by a worker: tens of thousands of strings)
                std::unordered_set<std::int64_t> gone;
                for (const auto& g : stream_remove_grids) gone.insert(tile_key(g.first, g.second));
                std::vector<map::MapTileData> old;
                for (auto& t : world.tiles_mut()) {
                    if (!gone.count(tile_key(t.grid_x, t.grid_y))) continue;
                    const auto gx = t.grid_x, gy = t.grid_y;
                    old.push_back(std::move(t));
                    t.grid_x = gx;
                    t.grid_y = gy;
                }
                stream_tiles_gone += static_cast<int>(old.size());
                free_elsewhere(std::move(old));
            }
            world.unload_tiles(stream_remove_grids);
            world.merge_from(std::move(stream_world));
            {
                map::EntryPoint sp = world.spawn();
                sp.position.x = stream_cam_wx;
                sp.position.y = stream_cam_wy;
                sp.position.z = stream_cam_wz;
                world.set_spawn(sp);
            }
            // Session origin (tile_ox/tile_oy) stays fixed at boot — never recenter editor coords.
            stream_shift_dx = 0.f;
            stream_shift_dy = 0.f;
            log::info("stream merge session_ox=" + std::to_string(tile_ox) + " session_oy=" +
                      std::to_string(tile_oy) + " remove=" + std::to_string(stream_remove_grids.size()) +
                      " add=" + std::to_string(stream_add_tiles.size()));
            log_watch_scos("streamMerge");
            stream_build_remove_caches();
            stream_i = 0;
            stream_tree_i = 0;
            stream_shift_i = 0;
            stream_shift_pass = 0;
            // Terrain/meshes FIRST — PrepShiftGpu (hide old splines) was blocking visible tiles at ~20%.
            stream_phase = StreamPhase::UploadTerrain;
            stream_status = "GPU add terrain...";
            log::info("stream UploadTerrain begin tiles=" + std::to_string(stream_add_tiles.size()) +
                      " removes=" + std::to_string(stream_remove_grids.size()));
            return;
        }

        if (stream_phase == StreamPhase::UploadTerrain) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.upload_terrain");
            stream_kick_terrain_cpu();
            stream_budget_begin();
            // Stage 2: GPU append of a finished tile (CPU work already done on a worker), one a picture.
            do {
                TerrainGpuDone dn;
                {
                    std::lock_guard<std::mutex> lk(stream_terrain_q->mu);
                    if (stream_terrain_q->done.empty()) break;
                    dn = std::move(stream_terrain_q->done.front());
                    stream_terrain_q->done.pop_front();
                }
                stream_terrain_q->pending.fetch_sub(1);
                bool already = false;
                for (const auto& tc : terrain_chunks)
                    if (tc.alive && tc.tile_gx == dn.gx && tc.tile_gy == dn.gy) already = true;
                if (already || !stream_tile_wanted(dn.gx, dn.gy)) continue;
                watch.what = "ground";
                const auto t0 = std::chrono::steady_clock::now();
                for (auto& tf : terrain_fields) {
                    if (tf.grid_x != dn.gx || tf.grid_y != dn.gy) continue;
                    apply_restamp_result(tf, std::move(dn.res));
                    break;
                }
                terrain_detail_base[tile_key(dn.gx, dn.gy)] =
                    dn.base ? std::move(dn.base) : std::make_shared<const gfx::BufferMesh>(dn.mesh);
                {
                    auto _w_mesh = omsi::MainThreadWatchdog::active_scope("stream.upload_terrain.append_mesh");
                    if (renderer.append_textured_mesh(dn.mesh.vertices.data(),
                                                      static_cast<std::uint32_t>(dn.mesh.vertices.size()),
                                                      dn.mesh.indices.data(),
                                                      static_cast<std::uint32_t>(dn.mesh.indices.size()),
                                                      dn.texture_path, 0u)) {
                        const std::size_t chunk = renderer.chunk_count() - 1;
                        const auto wt = store_world_transposed(XMMatrixTranslation(dn.rx, dn.ry, 0.f));
                        renderer.set_chunk_world_matrix(chunk, wt.data());
                        register_terrain_chunk(chunk, dn.gx, dn.gy);
                    }
                }
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                gov.learn(omsi::LoadGovernor::Kind::Terrain, 128ull * 1024ull, ms);
                if (ms >= 8.0)
                    log::warn("STREAM_TERRAIN_GPU_SLOW tile=(" + std::to_string(dn.gx) + "," + std::to_string(dn.gy) +
                              ") ms=" + std::to_string(ms) + " verts=" + std::to_string(dn.mesh.vertices.size()));
            } while (covered && budget_ok());

            stream_kick_mesh_tex_prefetch();
            const bool terrain_cpu_done = stream_terrain_cpu_done.load();
            if (terrain_cpu_done && stream_terrain_cpu_thread.joinable())
                stream_terrain_cpu_thread.join();

            // Stage 1: tiles whose heights are read go off to be stamped, the nearest first, whichever is ready. The
            // snapshot they are stamped with has all of them in it already (StreamMergeJob).
            std::size_t missing_cpu = 0;
            for (std::size_t at = stream_i; at < stream_add_tiles.size() && budget_ok(); ++at) {
                // Keep at most 4 tiles in flight (memory).
                if (stream_terrain_q->pending.load() >= 4) break;
                const std::int32_t gx = stream_add_tiles[at].grid_x, gy = stream_add_tiles[at].grid_y;
                const auto done_with = [&]() { // (in front of those that still wait, whose order stays)
                    std::rotate(stream_add_tiles.begin() + static_cast<std::ptrdiff_t>(stream_i),
                                stream_add_tiles.begin() + static_cast<std::ptrdiff_t>(at),
                                stream_add_tiles.begin() + static_cast<std::ptrdiff_t>(at + 1));
                    ++stream_i;
                };
                bool terrain_already = false;
                for (const auto& tc : terrain_chunks)
                    if (tc.alive && tc.tile_gx == gx && tc.tile_gy == gy) terrain_already = true;
                if (terrain_already) {
                    done_with();
                    continue;
                }
                std::optional<editor::LocalTerrainTile> terr;
                bool there = false;
                {
                    std::lock_guard<std::mutex> lk(stream_terrain_cpu_slots_mu);
                    const auto slot_it = stream_terrain_cpu_slots.find(tile_key(gx, gy));
                    if (slot_it != stream_terrain_cpu_slots.end()) {
                        there = true;
                        terr = std::move(slot_it->second);
                        stream_terrain_cpu_slots.erase(slot_it);
                    }
                }
                if (!there) {
                    // Still building this tile; only treat as missing once CPU batch is done.
                    if (terrain_cpu_done) ++missing_cpu;
                    continue;
                }
                done_with();
                if (!terr) {
                    log::warn("stream UploadTerrain build empty tile=(" + std::to_string(gx) + "," + std::to_string(gy) + ")");
                    continue;
                }
                watch.what = "heights";
                float size_m = map::kStandardTileMeters;
                if (const auto* m = world.tile_layout().find_grid(gx, gy)) size_m = m->size_meters;
                const auto rel = tile_rel(gx, gy);
                const float rx = rel.first, ry = rel.second;
                if (terrain_dirty_tiles.count(tile_key(gx, gy))) // sculpted, not saved yet: what is in memory, not the file
                    for (const auto& tf : terrain_fields)
                        if (tf.grid_x == gx && tf.grid_y == gy && !tf.heights_base.empty()) terr->heights = tf.heights_base;
                {
                    bool found = false;
                    for (auto& tf : terrain_fields) {
                        if (tf.grid_x != gx || tf.grid_y != gy) continue;
                        tf.rel_x = rx;
                        tf.rel_y = ry;
                        tf.size_m = size_m;
                        tf.heights_base = terr->heights;
                        tf.restamp_token = 0; // invalidate any in-flight async result for this field
                        found = true;
                        break;
                    }
                    if (!found) {
                        TerrainHeightField field{};
                        field.grid_x = gx;
                        field.grid_y = gy;
                        field.rel_x = rx;
                        field.rel_y = ry;
                        field.size_m = size_m;
                        field.heights_base = terr->heights;
                        field.heights = terr->heights; // unstamped until the worker result is applied
                        terrain_fields.push_back(std::move(field));
                    }
                }
                if (!stream_stamp) stream_stamp = make_restamp_context(); // (the merge worker failed)
                auto tp = std::make_shared<editor::LocalTerrainTile>(std::move(*terr));
                stream_terrain_q->pending.fetch_add(1);
                omsi::JobSystem::global().submit(
                    [q = stream_terrain_q, tp, stamp = stream_stamp, gx, gy, rx, ry, size_m]() {
                        TerrainGpuDone dn;
                        dn.gx = gx;
                        dn.gy = gy;
                        dn.rx = rx;
                        dn.ry = ry;
                        dn.texture_path = tp->texture_path;
                        try {
                            stamp->ensure_prepared();
                            dn.res = stamp->stamp_tile(tp->heights, rx, ry, size_m);
                            dn.mesh = tp->mesh;
                            // Uncut 61x61 grid only (3.7 k vertices instead of 1-2 M): the cut mesh is built
                            // later by pump_terrain_detail, and only for tiles within 2 tiles of the camera.
                            editor::apply_heightfield_to_terrain_mesh(dn.mesh, dn.res.heights, size_m);
                            if (!dn.texture_path.empty())
                                gfx::dx12::prefetch_textures_cpu({dn.texture_path}); // decode off the UI thread
                        } catch (...) {
                            dn.mesh = tp->mesh; // fall back to the unstamped mesh
                        }
                        try {
                            dn.base = std::make_shared<const gfx::BufferMesh>(dn.mesh);
                        } catch (...) {
                        }
                        std::lock_guard<std::mutex> lk(q->mu);
                        q->done.push_back(std::move(dn));
                    },
                    omsi::JobSystem::Priority::High);
            }
            if (missing_cpu > 0) {
                bool slots_empty = false;
                {
                    std::lock_guard<std::mutex> lk(stream_terrain_cpu_slots_mu);
                    slots_empty = stream_terrain_cpu_slots.empty();
                }
                if (slots_empty) {
                    if (stream_terrain_cpu_thread.joinable()) stream_terrain_cpu_thread.join();
                    stream_terrain_cpu_started = false;
                    stream_terrain_cpu_done = false;
                    stream_kick_terrain_cpu();
                    stream_status = "CPU terrain retry…";
                } else {
                    stream_status = "GPU add terrain " + std::to_string(stream_i) + "/" +
                                    std::to_string(stream_add_tiles.size());
                }
                return;
            }
            stream_status = !terrain_cpu_done
                                ? ("CPU+GPU terrain " + std::to_string(stream_i) + "/" +
                                   std::to_string(stream_add_tiles.size()))
                                : ("GPU add terrain " + std::to_string(stream_i) + "/" +
                                   std::to_string(stream_add_tiles.size()));
            if (!stream_add_tiles.empty())
                set_stream_progress(0.20f + 0.25f * (static_cast<float>(stream_i) /
                                                     static_cast<float>(stream_add_tiles.size())));
            // Only leave this phase once every add-tile is handled and CPU publish finished.
            if (stream_i >= stream_add_tiles.size() && terrain_cpu_done && stream_terrain_q->pending.load() == 0) {
                stream_i = 0;
                stream_terrain_wait_t = 0.0;
                if (!stream_add_meshes.empty()) {
                    {
                        const auto [fx, fy] = stream_sort_focus_xy();
                        sort_add_tiles_by_focus(fx, fy);
                    }
                    stream_phase = StreamPhase::UploadMeshes;
                    stream_status = "GPU add meshes...";
                    stream_kick_mesh_tex_prefetch();
                    log::info("stream UploadMeshes begin n=" + std::to_string(stream_add_meshes.size()));
                } else {
                    stream_goto_after_upload_meshes();
                }
            } else if (stream_i >= stream_add_tiles.size()) { // (every tile sent off: say what holds them if it takes long)
                const double now_w = glfwGetTime();
                if (stream_terrain_wait_t <= 0.0) stream_terrain_wait_t = now_w;
                else if (now_w - stream_terrain_wait_t > 4.0) {
                    stream_terrain_wait_t = now_w;
                    log::warn("stream UploadTerrain waits: tiles pending=" + std::to_string(stream_terrain_q->pending.load()) + " cpu_done=" +
                              std::to_string(terrain_cpu_done) + ", " + omsi::JobSystem::global().busy_report());
                }
            }
            return;
        }

        if (stream_phase == StreamPhase::UploadMeshes) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.upload_meshes");
            o3d_defer_if_unready = true;
            stream_kick_mesh_tex_prefetch();
            stream_budget_begin();
            std::size_t n = 0;
            std::size_t bytes_used = 0;
            std::size_t tex_waits_avoided = 0;
            std::size_t n_io = 0, n_gpu = 0, n_clone = 0;
            double ms_io = 0.0, ms_gpu = 0.0, ms_clone = 0.0;
            const auto pump_t0 = std::chrono::steady_clock::now();
            std::size_t rotated = 0;
            while (stream_i < stream_add_meshes.size()) {
                const auto& pm = stream_add_meshes[stream_i];
                if (!stream_tile_wanted(pm.tile_grid_x, pm.tile_grid_y)) {
                    ++stream_i;
                    continue;
                }
                if (editor_deleted_object_ids.count(pm.object_id) || !pm.o3d || !pm.o3d->valid()) {
                    ++stream_i;
                    continue;
                }
                const auto stem = omsi::path_utf8(pm.source_path.stem());
                if (stem == "empty_lod" || stem == "empty") {
                    ++stream_i;
                    continue;
                }
                // ([attachObj] / spline-row meshes of the world loader: no [object] of that id, so they were put
                //  down with no pose at all, at the origin, and blocked the editor's own placement of them -
                //  which hangs each on its parent's final pose, as openOMSI does)
                if (!find_object(world, pm.object_id)) {
                    ++stream_i;
                    continue;
                }
                const model_cfg::ModelCfgMeshEntry* matl = nullptr;
                model_cfg::ModelCfgMeshEntry matl_store{};
                if (const map::MapObjectInst* obj0 = find_object(world, pm.object_id)) {
                    if (const sco::SceneryObject* sco = cached_sco(obj0->sco_path)) {
                        matl_store = sco_matl_cfg(*sco, pm.source_path);
                        matl = &matl_store;
                    }
                }
                // (read by a worker first, with its textures; the ones that are not go to the back meanwhile)
                if (const auto& src = pm.source_path.empty() ? pm.o3d->path() : pm.source_path; !o3d_assets_ready(src)) {
                    submit_o3d_assets(src, pm.sco_path);
                    if (++rotated >= stream_add_meshes.size() - stream_i || !budget_ok()) break;
                    std::rotate(stream_add_meshes.begin() + static_cast<std::ptrdiff_t>(stream_i),
                                stream_add_meshes.begin() + static_cast<std::ptrdiff_t>(stream_i + 1), stream_add_meshes.end());
                    continue;
                }
                auto wcost_peek = estimate_stream_mesh_cost(pm, matl);
                const std::string mesh_key = omsi::path_utf8(pm.source_path);
                {
                    const auto mesh_admit = gov.admit(
                        frame_budget,
                        wcost_peek.is_clone ? omsi::LoadGovernor::Kind::Generic : omsi::LoadGovernor::Kind::Mesh,
                        wcost_peek, &mesh_key);
                    if (mesh_admit == omsi::FrameBudget::Admit::Defer ||
                        mesh_admit == omsi::FrameBudget::Admit::DeferHeavy) {
                        (void)rotated;
                        break;
                    }
                }
                const auto item_t0 = std::chrono::steady_clock::now();
                ++stream_i;
                ++n;
                {
                    const auto chunk_opt = append_or_clone_o3d(*pm.o3d, pm.source_path, matl, pm.sco_path);
                    if (!chunk_opt) {
                        const auto wait_path = pm.source_path.empty() ? pm.o3d->path() : pm.source_path;
                        if (!o3d::prepared_vertex_cache().ready(wait_path) && !o3d::prepared_vertex_cache().failed(wait_path)) {
                            omsi::JobSystem::global().submit(
                                [wait_path]() { o3d::prepared_vertex_cache().ensure_path(wait_path); },
                                omsi::JobSystem::Priority::High);
                            --stream_i;
                            --n;
                            break;
                        }
                        continue;
                    }
                    const std::size_t chunk = *chunk_opt;
                    const map::MapObjectInst* obj = find_object(world, pm.object_id);
                    if (obj) {
                        if (const sco::SceneryObject* sco = cached_sco(obj->sco_path)) {
                            const auto phase = static_cast<gfx::dx12::WorldRenderPhase>(
                                sco::world_render_phase_from_priority(sco->render_priority));
                            const bool surface_bias =
                                sco->render_priority == sco::ScoRenderPriority::Surface || sco->surface;
                            renderer.set_chunk_render_phase(
                                chunk, phase, surface_bias,
                                sco->render_priority == sco::ScoRenderPriority::OnSurface);
                            if (sco->render_priority == sco::ScoRenderPriority::Presurface)
                                renderer.set_chunk_presurface(chunk, true);
                            if (const auto hk = sco_helper_kinds(*sco)) renderer.set_chunk_editor_helper(chunk, hk);
                        } else if (matl && matl->presurface) {
                            renderer.set_chunk_presurface(chunk, true);
                        }
                    } else if (matl && matl->presurface) {
                        renderer.set_chunk_presurface(chunk, true);
                    }
                    XMMATRIX world_m = XMMatrixIdentity();
                    ScenePlace sp{};
                    sp.object_id = pm.object_id;
                    sp.chunk = chunk;
                    sp.alive = true;
                    sp.is_tree = false;
                    sp.tile_gx = pm.tile_grid_x;
                    sp.tile_gy = pm.tile_grid_y;
                    // (the object's .sco when the prepared mesh does not say it: sync_object_gpu tells the meshes of a
                    //  replaced .sco apart by this name)
                    sp.label = "id=" + std::to_string(pm.object_id) + " " +
                               omsi::path_utf8((!pm.sco_path.empty() || !obj ? pm.sco_path : obj->sco_path).filename());
                    if (obj) {
                        const auto [rx, ry] = tile_rel(pm.tile_grid_x, pm.tile_grid_y);
                        bool abs_z = false;
                        bool ground_layer = false;
                        if (const sco::SceneryObject* sco = cached_sco(obj->sco_path)) {
                            abs_z = sco::skip_terrain_add(*sco);
                            ground_layer = sco_ground_layer(*obj, *sco);
                            for (std::size_t mi = 0; mi < sco->meshes.size(); ++mi) {
                                const auto& mr = sco->meshes[mi];
                                if (mr.mesh_file == pm.source_path ||
                                    mr.mesh_file.filename() == pm.source_path.filename()) {
                                    sp.sco_mesh_index = static_cast<int>(mi);
                                    break;
                                }
                            }
                        }
                        const float th = terrain_add(abs_z, obj->position.x + rx, obj->position.y + ry,
                                                     obj->position.z, ground_layer);
                        world_m = sco_world_matrix(*obj, pm.o3d.get(), th, rx, ry);
                        sp.tx = obj->position.x + rx;
                        sp.ty = obj->position.y + ry;
                        sp.tz = obj->position.z + th;
                        sp.abs_z = abs_z;
                    }
                    const auto wt = store_world_transposed(world_m);
                    renderer.set_chunk_world_matrix(chunk, wt.data());
                    renderer.set_chunk_visible(chunk, true);
                    // (the mesh animator poses a mesh from this base: without it the streamed objects'
                    //  animated parts - clock hands, barriers - never moved)
                    if (obj) {
                        DirectX::XMStoreFloat4x4(&sp.base_world, world_m);
                        sp.has_base_world = true;
                    }
                    scene_places.push_back(std::move(sp));
                }
                const double dt = std::chrono::duration<double, std::milli>(
                                      std::chrono::steady_clock::now() - item_t0)
                                      .count();
                frame_budget.charge(dt, wcost_peek);
                gov.learn(wcost_peek.is_clone ? omsi::LoadGovernor::Kind::Generic : omsi::LoadGovernor::Kind::Mesh,
                          wcost_peek.bytes, dt, &mesh_key);
                if (dt > frame_budget.target_ms)
                    log::warn("LOAD_SLOW tag=" +
                              std::string(wcost_peek.touches_io ? "io" : (wcost_peek.is_clone ? "apply" : "upload")) +
                              " phase=UploadMeshes frame=" + std::to_string(g_editor_frame_id) +
                              " ms=" + std::to_string(dt) + " est=" + std::to_string(wcost_peek.est_ms) +
                              " slice=" + std::to_string(frame_budget.target_ms) +
                              " kb=" + std::to_string(wcost_peek.bytes / 1024) + " " +
                              omsi::path_utf8(pm.source_path.filename()));
                bytes_used += static_cast<std::size_t>(wcost_peek.bytes);
                // [PERF] Hard-abort: if a single mesh took more than 2× the hard budget,
                // stop immediately so the renderer can present the frame. This distributes
                // the load over more frames without skipping any mesh — stream_i already
                // incremented, so the next frame picks up exactly where this one stopped.
                if (dt > frame_budget.cpu_ms_hard * 2.0 && frame_budget.cpu_ms_hard > 0.5) {
                    log::warn("STREAM_HARD_ABORT phase=UploadMeshes frame=" + std::to_string(g_editor_frame_id) +
                              " ms=" + std::to_string(dt) +
                              " budget=" + std::to_string(frame_budget.cpu_ms_hard) +
                              " " + omsi::path_utf8(pm.source_path.filename()));
                    break;
                }
                if (wcost_peek.is_clone) {
                    ms_clone += dt;
                    ++n_clone;
                } else if (wcost_peek.touches_io) {
                    ms_io += dt;
                    ++n_io;
                } else {
                    ms_gpu += dt;
                    ++n_gpu;
                }
                (void)tex_waits_avoided;
                if (!budget_ok() || frame_budget.expired() || !frame_budget.time_ok()) break;
            }
            const double pump_ms = std::chrono::duration<double, std::milli>(
                                       std::chrono::steady_clock::now() - pump_t0)
                                       .count();
            if (n > 0 || frame_budget.deferred > 0 || frame_budget.defer_heavy > 0)
                log::info("stream UploadMeshes breakdown total=" + std::to_string(pump_ms) + " io=" +
                          std::to_string(n_io) + "/" + std::to_string(ms_io) + " gpu=" + std::to_string(n_gpu) +
                          "/" + std::to_string(ms_gpu) + " clone=" + std::to_string(n_clone) + "/" +
                          std::to_string(ms_clone) + " " + frame_budget.summary() + " tot=" +
                          std::to_string(stream_i) + "/" + std::to_string(stream_add_meshes.size()));
            stream_status = "GPU add meshes " + std::to_string(stream_i) + "/" +
                            std::to_string(stream_add_meshes.size());
            if (!stream_add_meshes.empty())
                set_stream_progress(0.45f + 0.15f * (static_cast<float>(stream_i) /
                                                     static_cast<float>(stream_add_meshes.size())));
            if (stream_i >= stream_add_meshes.size()) {
                stream_i = 0;
                stream_goto_after_upload_meshes();
            }
            return;
        }

        if (stream_phase == StreamPhase::PrepShiftGpu) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.prep_shift_gpu");
            stream_budget_begin();
            const float dx = stream_shift_dx;
            const float dy = stream_shift_dy;
            (void)dx;
            (void)dy;
            auto doomed = [&](const std::int32_t gx, const std::int32_t gy) {
                return stream_remove_set.count(tile_key(gx, gy)) != 0;
            };
            // Unload has its own share (OpenOMSI Streamer::update): what the frame has left, at least half a
            // slice — never a fixed count (128/frame left 5000 doomed chunks for 40 slow frames).
            const double unload_ms = covered ? (std::max)(gov.remaining_ms(), gov.slice_ms() * 0.5) : stream_ms;
            const auto gpu_hide_deadline =
                std::chrono::steady_clock::now() +
                std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<double, std::milli>(unload_ms));
            int gpu_hide_n = 0;
            std::size_t gpu_scan_n = 0;
            // Always time-bound the scan. The old `hide_n==0` bypass scanned 10k+ places with no
            // deadline when doomed tiles sat late in the array (600–1100 ms PrepShiftGpu frames).
            // Allow one index step past the deadline so we never stall when deadline==now.
            auto gpu_hide_ok = [&]() {
                if (gpu_scan_n == 0) return true;
                return std::chrono::steady_clock::now() < gpu_hide_deadline;
            };
            auto pass_total = [&]() -> std::size_t {
                switch (stream_shift_pass) {
                    case 0:
                        return scene_places.size();
                    case 1:
                        return terrain_chunks.size();
                    case 2:
                        return spline_gpu.size();
                    case 3:
                        return end_markers.size();
                    case 4:
                        return path_rails.size();
                    default:
                        return 1;
                }
            };
            auto gpu_progress = [&]() {
                const auto tot = pass_total();
                const float frac = tot ? static_cast<float>(stream_shift_i) / static_cast<float>(tot) : 1.f;
                set_stream_progress(0.60f + 0.08f * ((static_cast<float>(stream_shift_pass) + frac) / 6.f));
            };
            const auto hide_t0 = std::chrono::steady_clock::now();
            auto hide_slice_ms = [&]() {
                return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - hide_t0)
                    .count();
            };

            if (stream_shift_pass == 0) {
                // Tile-indexed hide: only walk places that sit on doomed tiles (not O(all places)).
                static thread_local std::vector<std::size_t> doomed_place_idx;
                if (stream_shift_i == 0 && gpu_scan_n == 0) {
                    doomed_place_idx.clear();
                    doomed_place_idx.reserve(256);
                    for (std::size_t pi = 0; pi < scene_places.size(); ++pi) {
                        const auto& sp = scene_places[pi];
                        if (!sp.alive || sp.pinned) continue;
                        if (spline_attach_spawn_ids.count(sp.object_id)) continue;
                        if (doomed(sp.tile_gx, sp.tile_gy)) doomed_place_idx.push_back(pi);
                    }
                }
                while (stream_shift_i < doomed_place_idx.size() && gpu_hide_ok()) {
                    const std::size_t pi = doomed_place_idx[stream_shift_i++];
                    ++gpu_scan_n;
                    if (pi >= scene_places.size()) continue;
                    auto& sp = scene_places[pi];
                    if (!sp.alive) continue;
                    if (!sp.pinned && !spline_attach_spawn_ids.count(sp.object_id) &&
                        doomed(sp.tile_gx, sp.tile_gy)) {
                        sp.alive = false;
                        if (gpu_proto_chunks.count(sp.chunk))
                            renderer.set_chunk_visible(sp.chunk, false);
                        else
                            renderer.release_chunk_gpu(sp.chunk);
                        ++gpu_hide_n;
                    }
                }
                if (stream_shift_i >= doomed_place_idx.size()) {
                    log::info("stream PrepShiftGpu pass=objects done n=" +
                              std::to_string(doomed_place_idx.size()) + "/" +
                              std::to_string(scene_places.size()) +
                              " slice_ms=" + std::to_string(hide_slice_ms()));
                    stream_shift_i = 0;
                    stream_shift_pass = 1;
                    doomed_place_idx.clear();
                }
                stream_status = std::string("Diff GPU objects ") + std::to_string(stream_shift_i) +
                                "/" + std::to_string(doomed_place_idx.empty() ? scene_places.size()
                                                                               : doomed_place_idx.size());
                gpu_progress();
                if (stream_shift_pass == 0 || !gpu_hide_ok()) return;
            }
            if (stream_shift_pass == 1) {
                while (stream_shift_i < terrain_chunks.size() && gpu_hide_ok()) {
                    auto& tc = terrain_chunks[stream_shift_i++];
                    ++gpu_scan_n;
                    if (!tc.alive) continue;
                    if (doomed(tc.tile_gx, tc.tile_gy)) {
                        tc.alive = false;
                        renderer.release_chunk_gpu(tc.chunk);
                        ++gpu_hide_n;
                    }
                }
                if (stream_shift_i >= terrain_chunks.size()) {
                    log::info("stream PrepShiftGpu pass=terrain done n=" +
                              std::to_string(terrain_chunks.size()) +
                              " slice_ms=" + std::to_string(hide_slice_ms()));
                    stream_shift_i = 0;
                    stream_shift_pass = 2;
                }
                stream_status = std::string("Diff GPU terrain ") + std::to_string(stream_shift_i) +
                                "/" + std::to_string(terrain_chunks.size());
                gpu_progress();
                if (stream_shift_pass == 1 || !gpu_hide_ok()) return;
            }
            if (stream_shift_pass == 2) {
                while (stream_shift_i < spline_gpu.size() && gpu_hide_ok()) {
                    auto& g = spline_gpu[stream_shift_i++];
                    ++gpu_scan_n;
                    if (!g.alive) continue;
                    if (!doomed(g.tile_gx, g.tile_gy)) continue;
                    while (!g.chunks.empty() && gpu_hide_ok()) {
                        renderer.release_chunk_gpu(g.chunks.back());
                        g.chunks.pop_back();
                        ++gpu_hide_n;
                        ++gpu_scan_n;
                    }
                    if (!g.chunks.empty()) {
                        --stream_shift_i;
                        break;
                    }
                    g.alive = false;
                }
                if (stream_shift_i >= spline_gpu.size()) {
                    log::info("stream PrepShiftGpu pass=splines done n=" +
                              std::to_string(spline_gpu.size()) +
                              " slice_ms=" + std::to_string(hide_slice_ms()));
                    stream_shift_i = 0;
                    stream_shift_pass = 3;
                }
                stream_status = std::string("Diff GPU splines ") + std::to_string(stream_shift_i) +
                                "/" + std::to_string(spline_gpu.size());
                gpu_progress();
                if (stream_shift_pass == 2 || !gpu_hide_ok()) return;
            }
            if (stream_shift_pass == 3) {
                while (stream_shift_i < end_markers.size() && gpu_hide_ok()) {
                    auto& mk = end_markers[stream_shift_i++];
                    ++gpu_scan_n;
                    if (!mk.alive) continue;
                    if (!doomed(mk.tile_gx, mk.tile_gy)) continue;
                    mk.alive = false;
                    renderer.release_chunk_gpu(mk.chunk);
                    ++gpu_hide_n;
                }
                if (stream_shift_i >= end_markers.size()) {
                    log::info("stream PrepShiftGpu pass=markers done n=" +
                              std::to_string(end_markers.size()) +
                              " slice_ms=" + std::to_string(hide_slice_ms()));
                    stream_shift_i = 0;
                    stream_shift_pass = 4;
                }
                stream_status = std::string("Diff GPU markers ") + std::to_string(stream_shift_i) +
                                "/" + std::to_string(end_markers.size());
                gpu_progress();
                if (stream_shift_pass == 3 || !gpu_hide_ok()) return;
            }
            if (stream_shift_pass == 4) {
                while (stream_shift_i < path_rails.size() && gpu_hide_ok()) {
                    auto& rail = path_rails[stream_shift_i++];
                    ++gpu_scan_n;
                    if (!rail.alive) continue;
                    if (doomed(rail.tile_gx, rail.tile_gy)) {
                        rail.alive = false;
                        renderer.release_chunk_gpu(rail.chunk);
                        ++gpu_hide_n;
                    }
                }
                if (stream_shift_i >= path_rails.size()) {
                    log::info("stream PrepShiftGpu pass=rails done n=" +
                              std::to_string(path_rails.size()) +
                              " slice_ms=" + std::to_string(hide_slice_ms()));
                    stream_shift_i = 0;
                    stream_shift_pass = 5;
                }
                stream_status = std::string("Diff GPU rails ") + std::to_string(stream_shift_i) + "/" +
                                std::to_string(path_rails.size());
                gpu_progress();
                if (stream_shift_pass == 4 || !gpu_hide_ok()) return;
            }
            // Pass 5: compact heightfields on main (move-filter, ~µs). A worker stole
            // terrain_fields and the same frame then kicked PrepLists (deep tile copy) —
            // toast stuck at 67% "heightfields (bg)" with a hitch. Yield one frame
            // before lists so the copy isn't billed to this status.
            if (stream_shift_pass == 5) {
                if (stream_hf_job) {
                    if (stream_hf_job->thread.joinable()) stream_hf_job->thread.join();
                    if (terrain_fields.empty() && !stream_hf_job->fields.empty())
                        terrain_fields = std::move(stream_hf_job->fields);
                    stream_hf_job.reset();
                }
                {
                    std::size_t w = 0;
                    for (std::size_t i = 0; i < terrain_fields.size(); ++i) {
                        if (stream_remove_set.count(
                                tile_key(terrain_fields[i].grid_x, terrain_fields[i].grid_y)))
                            continue;
                        if (w != i) terrain_fields[w] = std::move(terrain_fields[i]);
                        ++w;
                    }
                    terrain_fields.resize(w);
                }
                refresh_entry_visibility();
                const auto wall_ms = std::chrono::duration<double, std::milli>(
                                         std::chrono::steady_clock::now() - stream_prepshift_t0)
                                         .count();
                log::info("stream PrepShiftGpu done wall_ms=" + std::to_string(wall_ms) +
                          " add_meshes=" + std::to_string(stream_add_meshes.size()) +
                          " hf=" + std::to_string(terrain_fields.size()));
                ++editor_obj_tile_epoch;
                editor_visual_cull_cache_dirty = true;
                stream_shift_pass = 6;
                stream_status = "Diff GPU heightfields done";
                set_stream_progress(0.68f);
                return;
            }
            if (stream_shift_pass == 6) {
                stream_begin_prep_lists();
                return;
            }
            return;
        }

        if (stream_phase == StreamPhase::PrepLists) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.prep_lists");
            stream_budget_begin();
            set_stream_progress(0.68f + (stream_lists_job && !stream_lists_job->done.load(std::memory_order_acquire)
                                              ? 0.04f
                                              : 0.08f * static_cast<float>(stream_lists_pass) / 9.0f));
            if (stream_lists_job && !stream_lists_job->done.load(std::memory_order_acquire)) {
                stream_status = "Diff lists (bg)…";
                return;
            }
            if (stream_lists_job) {
                if (stream_lists_job->thread.joinable()) stream_lists_job->thread.join();
                auto& j = *stream_lists_job;
                stream_lists_job_ms = j.job_ms;
                edit_objects = std::move(j.objects);
                xform_soa = std::move(j.soa);
                stream_obj_at = std::move(j.obj_at);
                stream_obj_at_n = edit_objects.size();
                stream_stamp = std::move(j.stamp);
                edit_splines = std::move(j.splines);
                // (what was selected, at its new place in the lists)
                selected_spline = -1;
                selected_object = -1;
                if (stream_keep_sid >= 0)
                    for (std::size_t i = 0; i < edit_splines.size(); ++i)
                        if (edit_splines[i].id == stream_keep_sid) {
                            selected_spline = static_cast<int>(i);
                            break;
                        }
                if (stream_keep_oid >= 0)
                    if (const auto* o = stream_object(stream_keep_oid)) selected_object = static_cast<int>(o - edit_objects.data());
                edit_attachments = std::move(j.attachments);
                attach_pending = true; // the streamed tiles' [attachObj]s: hang them on
                edit_spline_attachments = std::move(j.spline_attachments);
                if (stream_add_tiles.empty() && !j.add_tiles.empty())
                    stream_add_tiles = std::move(j.add_tiles);
                tile_local_spline_edit_idx = std::move(j.local_sli_idx);
                global_spline_index = std::move(j.global_index);
                stream_new_objects = std::move(j.new_objects);
                stream_new_xy = true;
                stream_new_spline_ids = std::move(j.new_spline_ids);
                stream_sa_enqueue_buf = std::move(j.sa_enqueue);
                stream_lists_sa_doomed = std::move(j.sa_doomed);
                stream_sa_touched = j.sa_touched;
                if (j.revived_s > 0)
                    log::info("stream revive dead GPU splines n=" + std::to_string(j.revived_s) +
                              " (worker)");
                if (j.revived_o > 0)
                    log::info("stream revive dead GPU objects n=" + std::to_string(j.revived_o) +
                              " (worker)");
                if (j.dup_s > 0 || j.dup_o > 0)
                    log::warn("IDs duplicados: " + std::to_string(j.dup_s) + " splines, " +
                              std::to_string(j.dup_o) + " objects — revisar mapa");
                {
                    // Merge heightfields by packed tile key rather than a nested scan.
                    std::unordered_map<std::int64_t, std::size_t> field_index;
                    field_index.reserve((terrain_fields.size() + j.extra_heights.size()) * 2 + 1);
                    for (std::size_t fi = 0; fi < terrain_fields.size(); ++fi)
                        field_index.try_emplace(tile_key(terrain_fields[fi].grid_x, terrain_fields[fi].grid_y), fi);
                    for (auto& field : j.extra_heights) {
                        const auto key = tile_key(field.grid_x, field.grid_y);
                        if (const auto it = field_index.find(key); it != field_index.end()) {
                            auto& tf = terrain_fields[it->second];
                            tf.rel_x = field.rel_x;
                            tf.rel_y = field.rel_y;
                            tf.size_m = field.size_m;
                            if (tf.heights_base.empty() || !terrain_dirty_tiles.count(key)) tf.heights_base = std::move(field.heights_base);
                        } else {
                            const auto idx = terrain_fields.size();
                            terrain_fields.push_back(std::move(field));
                            field_index.emplace(key, idx);
                        }
                    }
                }
                // UploadTerrain ran before these lists existed — restamp RAM then force GPU reload
                // so AlignTerrain under .sco/.sli is visible in viewer/stream (not only after brush).
                free_elsewhere(std::move(stream_lists_job));
                stream_lists_job.reset();
                stream_changed_tiles.clear();
                sa_pause_lists = false;
                stream_restamp_i = 0;
                stream_restamp_submitted = false;
                stream_lists_pass = 2;
                stream_i = 0;
                stream_status = "Diff lists (terrain stamp)…";
                return;
            }

            // Pass 2: time-sliced AlignTerrain restamp (avoid 10s+ hitch on big maps).
            if (stream_lists_pass == 2) {
                // Background restamp: one snapshot of the lists, one worker job per tile. The main
                // thread only submits once, then applies finished results (3 vector moves each).
                if (!stream_restamp_submitted) {
                    stream_restamp_submitted = true;
                    terrain_restamp_queue.cancel_all();
                    std::vector<editor::TerrainRestampTileIn> batch;
                    batch.reserve(terrain_fields.size());
                    for (auto& tf : terrain_fields) {
                        if (tf.heights_base.empty()) continue;
                        editor::TerrainRestampTileIn in;
                        in.key = tile_key(tf.grid_x, tf.grid_y);
                        in.token = tf.restamp_token = ++terrain_token_seq;
                        in.heights_base = tf.heights_base;
                        in.rel_x = tf.rel_x;
                        in.rel_y = tf.rel_y;
                        in.size_m = tf.size_m;
                        batch.push_back(std::move(in));
                    }
                    if (!stream_stamp) stream_stamp = make_restamp_context(); // (the lists' worker failed)
                    terrain_restamp_queue.submit(stream_stamp, std::move(batch));
                }
                const auto same_ground = [](const TerrainHeightField& tf, const editor::TerrainRestampResult& r) {
                    if (tf.heights != r.heights) return false;
                    if (!r.has_cut_data) return true;
                    if (tf.hole_mask != r.hole_mask || tf.polycut_rings.size() != r.polycut_rings.size()) return false;
                    for (std::size_t i = 0; i < r.polycut_rings.size(); ++i) {
                        const auto &a = tf.polycut_rings[i], &b = r.polycut_rings[i];
                        if (a.x != b.x || a.y != b.y || a.z != b.z) return false;
                    }
                    return true;
                };
                watch.what = "stamped";
                for (auto& d : terrain_restamp_queue.drain(covered ? static_cast<std::size_t>(-1) : 8)) {
                    for (auto& tf : terrain_fields) {
                        if (tile_key(tf.grid_x, tf.grid_y) != d.key) continue;
                        if (tf.restamp_token == d.token) { // else a newer synchronous restamp won
                            if (!same_ground(tf, d.result)) stream_changed_tiles.emplace_back(tf.grid_x, tf.grid_y);
                            apply_restamp_result(tf, std::move(d.result));
                            tf.restamp_token = 0;
                        }
                        ++stream_restamp_i;
                        break;
                    }
                }
                stream_status = "Diff lists (terrain stamp) " + std::to_string(stream_restamp_i) + "/" +
                                std::to_string(terrain_fields.size());
                if (terrain_restamp_queue.outstanding() > 0) return;
                stream_restamp_submitted = false;
                free_elsewhere(std::move(stream_stamp));
                stream_stamp.reset();
                // Only the ground the stamping changed goes up again: the new tiles came with these very heights, and the
                // old ones (all of them went up anew after every load) change where a road of a new tile crosses over.
                // (a whole look at them asked for by an edit meanwhile is left as it is)
                if (!terrain_align_gpu_dirty || terrain_align_gpu_reload_only) {
                    std::vector<std::pair<std::int32_t, std::int32_t>> again;
                    if (terrain_align_gpu_dirty) again = std::move(terrain_align_gpu_reload_tiles);
                    for (const auto& c : stream_changed_tiles)
                        if (std::find(again.begin(), again.end(), c) == again.end() &&
                            std::any_of(terrain_chunks.begin(), terrain_chunks.end(), [&](const auto& tc) {
                                return tc.alive && tc.tile_gx == c.first && tc.tile_gy == c.second;
                            }))
                            again.push_back(c);
                    terrain_align_gpu_reload_tiles = std::move(again);
                    if (!terrain_align_gpu_reload_tiles.empty()) {
                        terrain_align_gpu_reload_only = true;
                        terrain_align_gpu_needs_restamp = false; // restamp pass above already covered all RAM fields
                        terrain_align_gpu_reload_i = 0;
                        terrain_align_gpu_dirty = true;
                    }
                }
                log::info("stream ground stamped again: " + std::to_string(stream_changed_tiles.size()) + " of " +
                          std::to_string(terrain_fields.size()) + " tiles changed");
                ++editor_obj_tile_epoch;
                editor_visual_cull_cache_dirty = true;
                stream_lists_pass = 3;
                stream_i = 0;
                stream_status = "Diff lists (SA clear)…";
                return;
            }

            // Pass 3: clear SA GPU spawns (indices from worker).
            if (stream_lists_pass == 3) {
                while (stream_i < stream_lists_sa_doomed.size() &&
                       std::chrono::steady_clock::now() < budget_end) {
                    clear_sa_spawns_for_entry(stream_lists_sa_doomed[stream_i++]);
                }
                stream_status = "Diff lists (SA clear) " + std::to_string(stream_i) + "/" +
                                std::to_string(stream_lists_sa_doomed.size());
                if (stream_i < stream_lists_sa_doomed.size()) return;
                stream_lists_pass = 6;
                stream_i = 0;
                return;
            }

            // Pass 6: global index + enqueue SA (spawn is pumped later with tiny budget).
            if (stream_lists_pass == 6) {
                watch.what = "attached";
                for (; stream_i < stream_sa_enqueue_buf.size(); ++stream_i) {
                    if ((stream_i & 15u) == 15u && !budget_ok()) return;
                    fill_sa_parent_spline_id(edit_spline_attachments[stream_sa_enqueue_buf[stream_i]]);
                }
                stream_i = 0;
                if (!stream_sa_enqueue_buf.empty()) enqueue_sa_spawn(stream_sa_enqueue_buf);
                log_watch_scos("streamPrepListsAfter");
                stream_lists_pass = 7;
                stream_status = "Diff lists (remap)…";
                return;
            }

            if (stream_lists_pass == 7) {
                remap_marquee_and_group_after_stream();
                stream_lists_pass = 8;
                stream_i = 0;
                stream_status = "Diff lists (revive bg)…";
                return;
            }

            // Pass 8: lists already filtered on the worker (revive/dup/near).
            if (stream_lists_pass == 8) {
                const double lists_wall_ms = std::chrono::duration<double, std::milli>(
                                                 std::chrono::steady_clock::now() - stream_lists_t0).count();
                log::info("stream PrepLists done wall_ms=" + std::to_string(lists_wall_ms) +
                          " job_ms=" + std::to_string(stream_lists_job_ms) +
                          " objects=" + std::to_string(edit_objects.size()) +
                          " splines=" + std::to_string(edit_splines.size()) +
                          " terrains=" + std::to_string(terrain_fields.size()) +
                          " new_spline_ids=" + std::to_string(stream_new_spline_ids.size()) +
                          " new_objects=" + std::to_string(stream_new_objects.size()));
                ++editor_obj_tile_epoch;
                editor_visual_cull_cache_dirty = true;
                stream_i = 0;
                stream_tree_i = 0;
                // The streets go in before the objects: they are what one looks at first after a jump, and with
                // thousands of houses and trees ahead of them the ground stayed bare for a quarter of a minute.
                stream_phase = StreamPhase::UploadSplines;
                stream_status = "GPU add splines...";
                stream_kick_spline_cpu();
                stream_spline_warm_kicked = false;
                stream_spline_warm_done.store(true, std::memory_order_release);
                log::info("stream UploadSplines begin n=" + std::to_string(stream_new_spline_ids.size()));
                return;
            }
            return;
        }

        if (stream_phase == StreamPhase::UploadScenery) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.upload_scenery");
            o3d_defer_if_unready = true;
            stream_budget_begin();
            const double now_s = glfwGetTime();
            // The nearest to the camera first, wherever it has got to meanwhile.
            const bool opened = !stream_new_xy;
            if (opened) { // (the map being opened: they came without their places)
                for (auto& no : stream_new_objects)
                    if (const auto* o = stream_object(no.id)) no.x = o->position.x, no.y = o->position.y;
                stream_new_xy = true;
                stream_scenery_t0 = stream_moved_t = now_s;
            }
            if (stream_i < stream_new_objects.size() && (stream_sorted_t < 0.0 || now_s - stream_sorted_t > 1.0)) {
                stream_sorted_t = now_s;
                const float cx = camera.target_x, cy = camera.target_y;
                const auto off = [&](const StreamNewObject& o) { return (o.x - cx) * (o.x - cx) + (o.y - cy) * (o.y - cy); };
                std::sort(stream_new_objects.begin() + static_cast<std::ptrdiff_t>(stream_i), stream_new_objects.end(),
                          [&](const StreamNewObject& a, const StreamNewObject& b) { return off(a) < off(b); });
                stream_scan = stream_i;
            }
            if (opened) { // (their kinds, the nearest asked for last: the pool takes that one first)
                std::vector<const map::MapObjectInst*> first;
                std::unordered_set<std::wstring> seen;
                for (const auto& no : stream_new_objects)
                    if (const auto* o = stream_object(no.id); o && seen.insert(stream_kind_of(o->sco_path, o->tree_texture)).second)
                        first.push_back(o);
                for (auto it = first.rbegin(); it != first.rend(); ++it)
                    stream_ask_kind(stream_kind_of((*it)->sco_path, (*it)->tree_texture), (*it)->sco_path, (*it)->tree_texture);
            }
            std::size_t n = 0, waiting = 0;
            // What is not read yet is passed over and stays where it is in the queue; the look over it goes on in the next
            // picture where it stopped, some hundreds a picture.
            // (one look at each is all a picture can use: with the disk slow, the last hundred were gone over a hundred times
            //  in every one of them, 8 ms of it)
            const std::size_t most_looks = covered ? stream_new_objects.size() - (std::min)(stream_i, stream_new_objects.size())
                                                   : std::size_t{300};
            for (std::size_t looks = 0; stream_i < stream_new_objects.size() && looks < most_looks; ++looks) {
                if ((looks & 31u) == 31u && !budget_ok()) break;
                if (stream_scan < stream_i || stream_scan >= stream_new_objects.size()) stream_scan = stream_i;
                const std::size_t at = stream_scan;
                const StreamNewObject no = stream_new_objects[at];
                const auto done_with = [&]() { // (in front of those that still wait, whose order stays)
                    std::rotate(stream_new_objects.begin() + static_cast<std::ptrdiff_t>(stream_i),
                                stream_new_objects.begin() + static_cast<std::ptrdiff_t>(at),
                                stream_new_objects.begin() + static_cast<std::ptrdiff_t>(at + 1));
                    ++stream_i;
                    ++stream_scan;
                };
                if (no.tile_gx != -2000000000 && !stream_tile_wanted(no.tile_gx, no.tile_gy)) {
                    // (its tile is still there, out of the ring for now: it goes in with the load that wants it again)
                    if (world.has_tile(no.tile_gx, no.tile_gy)) stream_carry.push_back(no);
                    done_with();
                    continue;
                }
                map::MapObjectInst* obj = object_has_alive_gpu(no.id) ? nullptr : stream_object(no.id);
                if (!obj || editor_deleted_object_ids.count(no.id)) {
                    done_with();
                    continue;
                }
                const bool read = stream_kind_ready(*obj);
                const sco::SceneryObject* kind = read ? cached_sco(obj->sco_path) : nullptr;
                if (!read || (kind && !stream_kind_whole(*obj, *kind))) {
                    ++waiting;
                    ++stream_scan;
                    continue;
                }
                if (n > 0 && !budget_ok()) break;
                const auto item_t0 = std::chrono::steady_clock::now();
                watch.what = "object";
                if (!covered) {
                    // (a kind with many meshes comes up over several pictures, unseen; then placing it only makes copies)
                    if (kind && !sco_meshes_ahead(*kind, obj->sco_path, stream_ms)) {
                        watch.name = omsi::path_text(obj->sco_path.filename());
                        gov.learn(omsi::LoadGovernor::Kind::Scenery, 32ull * 1024ull,
                                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - item_t0).count());
                        ++waiting; // (one that never comes up is given up below, as one nobody finishes reading)
                        break;
                    }
                }
                done_with();
                ++n;
                try {
                    auto _w_spawn = omsi::MainThreadWatchdog::active_scope("stream.upload_scenery.spawn_gpu");
                    spawn_one_object_gpu(*obj, no.tile_gx, no.tile_gy);
                } catch (const std::exception& ex) {
                    log::warn("stream UploadScenery exception id=" + std::to_string(no.id) + " what=" + ex.what());
                } catch (...) {
                    log::warn("stream UploadScenery unknown exception id=" + std::to_string(no.id));
                }
                const double dt = std::chrono::duration<double, std::milli>(
                                      std::chrono::steady_clock::now() - item_t0)
                                      .count();
                gov.learn(omsi::LoadGovernor::Kind::Scenery, 32ull * 1024ull, dt);
                if (dt > (covered ? 8.0 : 3.0)) {
                    watch.name = omsi::path_text(obj->sco_path.filename());
                    log::warn("LOAD_SLOW tag=create phase=UploadScenery frame=" + std::to_string(g_editor_frame_id) +
                              " ms=" + std::to_string(dt) + " " + watch.name);
                }
                if (!budget_ok()) break;
            }
            if (n > 0) stream_moved_t = now_s;
            // Only what nobody finishes reading in 20 s, without anything else going in meanwhile, is given up.
            else if (waiting > 0 && now_s - stream_moved_t > 20.0) {
                log::warn("stream UploadScenery skip-pending-assets id=" + std::to_string(stream_new_objects[stream_i].id));
                ++stream_i;
            }
            const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_t0)
                                .count();
            static double s_said = 0.0;
            if (n > 0 && now_s - s_said > 0.5) {
                s_said = now_s;
                log::info("stream UploadScenery breakdown total=" + std::to_string(ms) + " n=" + std::to_string(n) + " waiting=" +
                          std::to_string(waiting) + " tot=" + std::to_string(stream_i) + "/" +
                          std::to_string(stream_new_objects.size()));
            }
            // Toast uses stream_i only (not max with trees) so it matches tot=i/n in logs.
            const std::size_t scenery_n = stream_new_objects.size();
            const std::size_t scenery_i = stream_i;
            stream_status = "GPU add scenery " + std::to_string(scenery_i) + "/" +
                            std::to_string(scenery_n);
            if (scenery_n > 0)
                set_stream_progress(0.88f + 0.07f * (static_cast<float>(scenery_i) /
                                                     static_cast<float>(scenery_n)));
            o3d_defer_if_unready = false;
            // The camera is over another tile already: the ground and roads there come before the last houses here. What is
            // left goes into the next load's queue (or is placed after this one, if none follows).
            if (stream_i < stream_new_objects.size() && !covered && stream_queued_focus && stream_focus_valid &&
                now_s - stream_scenery_t0 > 0.4 && now_s - stream_look_t > 0.2 && (stream_look_t = now_s, queued_focus_tile_differs()) &&
                (stream_queued_force || stream_diff_needed(*stream_queued_focus))) {
                log::info("stream UploadScenery gives way: " + std::to_string(stream_new_objects.size() - stream_i) + " left for the next load");
                stream_carry.insert(stream_carry.end(), stream_new_objects.begin() + static_cast<std::ptrdiff_t>(stream_i),
                                    stream_new_objects.end());
                stream_carry_due = true;
                stream_i = stream_new_objects.size();
            }
            if (stream_i >= stream_new_objects.size()) {
                stream_i = 0;
                stream_new_objects.clear(); // (the card of the map being opened counts what is left of them)
                stream_kinds_whole.clear();
                stream_textures_t0 = glfwGetTime();
                stream_phase = StreamPhase::Finish;
                stream_finish_pass = 0;
                stream_status = "Stream finish…";
            }
            return;
        }

        if (stream_phase == StreamPhase::UploadSplines) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.upload_splines");
            if (stream_spline_cpu_started && !stream_spline_cpu_done.load()) {
                stream_status = "CPU remesh splines " + std::to_string(stream_new_spline_ids.size()) +
                                " (parallel)…";
                return;
            }
            if (stream_spline_cpu_thread.joinable() && !stream_spline_cpu_done) {
                stream_status = "CPU remesh splines…";
                return;
            }
            if (stream_spline_cpu_thread.joinable()) {
                auto _w_join = omsi::MainThreadWatchdog::active_scope("stream.upload_splines.thread_join");
                stream_spline_cpu_thread.join();
            }
            static auto s_upl_spl_t0 = std::chrono::steady_clock::now();
            static int s_upl_spl_frames = 0;
            static std::size_t s_upl_spl_chunks0 = 0;
            if (stream_i == 0 && !stream_spline_warm_kicked) {
                auto _w_warm = omsi::MainThreadWatchdog::active_scope("stream.upload_splines.warm_textures");
                s_upl_spl_t0 = std::chrono::steady_clock::now();
                s_upl_spl_frames = 0;
                s_upl_spl_chunks0 = renderer.chunk_count();
                stream_spline_warm_kicked = true;
                // (the worker that built the meshes read their textures as its last step, before the join above: here
                //  each spline's were only looked up again, up to 16 ms)
                stream_spline_warm_done.store(true, std::memory_order_release);
                log::info("stream UploadSplines start n=" + std::to_string(stream_new_spline_ids.size()));
            }
            if (!stream_spline_warm_done.load(std::memory_order_acquire)) {
                stream_status = "CPU warm spline textures…";
                return;
            }
            if (stream_i == 0 && s_upl_spl_frames == 0) s_upl_spl_t0 = std::chrono::steady_clock::now();
            ++s_upl_spl_frames;
            {
                const double burst_ms = covered ? omsi::stream_spline_gpu_burst_ms() : stream_ms;
                frame_budget.begin_phase(burst_ms);
                frame_budget.target_ms = burst_ms;
                frame_budget.cpu_ms_hard = burst_ms;
                frame_budget.cpu_ms_soft = burst_ms * 0.9;
                frame_budget.slice_max_ms = burst_ms;
                frame_budget.target_bytes = 128ull << 20;
                frame_budget.upload_bytes = frame_budget.geometry_bytes = frame_budget.target_bytes;
                frame_budget.target_weighted =
                    static_cast<double>(frame_budget.target_bytes) * frame_budget.io_weight;
                budget_end = frame_budget.deadline;
                if (s_upl_spl_frames == 1)
                    log::info("stream UploadSplines burst_ms=" + std::to_string(burst_ms) + " gov_slice=" +
                              std::to_string(gov.slice_ms()));
            }
            std::size_t n = 0;
            std::size_t bytes_used = 0;
            std::size_t spl_rotated = 0;
            // Perf: these two id->index maps were rebuilt over ALL edit_splines every frame of the phase
            // (thousands of splines x 100+ frames). Keep them across frames; rebuild only when the vector
            // changed (size/data pointer) or an entry no longer matches its id.
            static std::unordered_map<std::int32_t, std::size_t> s_slot_idx, s_spl_idx;
            static std::size_t s_slot_built_n = static_cast<std::size_t>(-1), s_spl_built_n = static_cast<std::size_t>(-1);
            static const void* s_slot_built_p = nullptr;
            static const void* s_spl_built_p = nullptr;
            if (stream_i == 0) { // new upload phase: always start from a fresh index
                s_slot_built_n = s_spl_built_n = static_cast<std::size_t>(-1);
            }
            auto idx_lookup = [](auto& vec, std::unordered_map<std::int32_t, std::size_t>& idx,
                                 std::size_t& built_n, const void*& built_p,
                                 std::int32_t sid) -> decltype(&vec[0]) {
                auto rebuild = [&]() {
                    idx.clear();
                    idx.reserve(vec.size() * 2 + 8);
                    for (std::size_t i = 0; i < vec.size(); ++i) idx[vec[i].id] = i;
                    built_n = vec.size();
                    built_p = static_cast<const void*>(vec.data());
                };
                if (built_n != vec.size() || built_p != static_cast<const void*>(vec.data())) rebuild();
                auto it = idx.find(sid);
                if (it == idx.end()) return nullptr;
                if (it->second < vec.size() && vec[it->second].id == sid) return &vec[it->second];
                rebuild(); // contents shifted under the same size/data
                it = idx.find(sid);
                return it == idx.end() ? nullptr : &vec[it->second];
            };
            while (stream_i < stream_new_spline_ids.size()) {
                const std::int32_t sid = stream_new_spline_ids[stream_i];
                map::SplineInst* sp = idx_lookup(edit_splines, s_spl_idx, s_spl_built_n, s_spl_built_p, sid);
                StreamSplineCpuSlot* slot =
                    idx_lookup(stream_spline_cpu_slots, s_slot_idx, s_slot_built_n, s_slot_built_p, sid);
                omsi::FrameBudget::WorkCost sc;
                sc.bytes = 8ull * 1024ull;
                sc.draws = 2;
                sc.est_ms = 0.2;
                if (slot && slot->ok) {
                    sc.bytes = estimate_spline_slot_bytes(slot->meshes);
                    for (const auto& sm : slot->meshes) {
                        sc.vertices += sm.vertices.size();
                        sc.indices += sm.indices.size();
                    }
                    const auto bps = omsi::HardwareProfile::global().memcpy_bps;
                    sc.est_ms = static_cast<double>(sc.bytes) / (static_cast<double>(bps) / 1000.0) + 0.15;
                }
                // No visual-radius skip here: a spline outside the radius at the moment of the hop was
                // dropped for good, and the radius fallback (ensure_visual_radius_gpu) does not run
                // while streaming - driving on, the roads ahead never appeared. The wanted-tile set
                // already bounds what is uploaded.
                if (!sp || !stream_tile_wanted_spline(*sp) || !stream_spline_upload_ok(*sp)) {
                    ++stream_i;
                    continue;
                }
                sc.est_ms = (std::max)(sc.est_ms, gov.predict(omsi::LoadGovernor::Kind::Spline, sc.bytes));
                // Livelock guard: a spline whose predicted cost never fits the slice was rotated
                // forever ("yield-after-rotate" every frame, load never finished). The mesh is
                // already built on a worker, so after 2 frames with zero admits force one item.
                // (one a picture whatever it is thought to cost: the estimate is far over what a copy takes)
                static int s_spl_yield_frames = 0;
                auto admit = frame_budget.try_admit(sc);
                if (admit == omsi::FrameBudget::Admit::DeferHeavy && n == 0) admit = omsi::FrameBudget::Admit::Force;
                if (admit == omsi::FrameBudget::Admit::DeferHeavy) {
                    // Rotate like UploadScenery — never skip forever / Force cold GPU work.
                    const std::size_t left = stream_new_spline_ids.size() - stream_i;
                    if (spl_rotated >= left) {
                        if (n == 0) ++s_spl_yield_frames;
                        log::info("stream UploadSplines yield-after-rotate pending=" +
                                  std::to_string(left) + " id=" + std::to_string(sid));
                        break;
                    }
                    std::rotate(stream_new_spline_ids.begin() + static_cast<std::ptrdiff_t>(stream_i),
                                stream_new_spline_ids.begin() + static_cast<std::ptrdiff_t>(stream_i + 1),
                                stream_new_spline_ids.end());
                    ++spl_rotated;
                    continue;
                }
                if (admit == omsi::FrameBudget::Admit::Defer) break;
                s_spl_yield_frames = 0;
                const auto item_t0 = std::chrono::steady_clock::now();
                ++stream_i;
                ++n;
                bool ok = false;
                if (slot && slot->ok) {
                    bool meshes_ok = !slot->meshes.empty();
                    for (const auto& m : slot->meshes) {
                        if (m.vertices.empty() || m.indices.empty()) {
                            meshes_ok = false;
                            break;
                        }
                    }
                    if (meshes_ok) {
                        auto _w_mesh = omsi::MainThreadWatchdog::active_scope("stream.upload_splines.apply_gpu_mesh");
                        ok = apply_spline_gpu_meshes(*sp, slot->meshes, false, true);
                    }
                }
                if (ok) {
                    if (auto* g = find_spline_gpu(sid)) {
                        g->alive = true;
                        const std::size_t max_chunks = renderer.chunk_count();
                        const bool mesh_vis = !spline_mesh_hidden_onlyeditor(*sp);
                        for (const auto c : g->chunks) {
                            if (c >= max_chunks) continue;
                            renderer.set_chunk_visible(c, mesh_vis);
                            renderer.set_chunk_opacity(c, 1.f);
                            renderer.set_chunk_wireframe(c, false);
                        }
                    }
                }
                const double dt = std::chrono::duration<double, std::milli>(
                                      std::chrono::steady_clock::now() - item_t0)
                                      .count();
                frame_budget.charge(dt, sc);
                gov.learn(omsi::LoadGovernor::Kind::Spline, sc.bytes, dt);
                if (dt > frame_budget.target_ms && sp)
                    log::warn("LOAD_SLOW tag=upload phase=UploadSplines frame=" +
                              std::to_string(g_editor_frame_id) + " ms=" + std::to_string(dt) +
                              " est=" + std::to_string(sc.est_ms) +
                              " slice=" + std::to_string(frame_budget.target_ms) +
                              " kb=" + std::to_string(sc.bytes / 1024) + " " + omsi::path_utf8(sp->sli_path.filename()));
                bytes_used += static_cast<std::size_t>(sc.bytes);
                // [PERF] Hard-abort: spline mesh uploads can exceed estimate by 10-100×
                // when geometry is complex. Break immediately to protect frame time.
                if (dt > frame_budget.cpu_ms_hard * 2.0 && frame_budget.cpu_ms_hard > 0.5) {
                    log::warn("STREAM_HARD_ABORT phase=UploadSplines frame=" + std::to_string(g_editor_frame_id) +
                              " ms=" + std::to_string(dt) +
                              " budget=" + std::to_string(frame_budget.cpu_ms_hard));
                    break;
                }
                if (!budget_ok() || frame_budget.expired() || !frame_budget.time_ok()) break;
            }
            {
                auto _w_flush = omsi::MainThreadWatchdog::active_scope("stream.upload_splines.flush_gpu_uploads");
                renderer.flush_batched_mesh_uploads();
            }
            if (n > 0 && s_upl_spl_frames % 30 == 0)
                log::info("stream UploadSplines slice n=" + std::to_string(n) + " i=" +
                          std::to_string(stream_i) + "/" + std::to_string(stream_new_spline_ids.size()) +
                          " budget=" + frame_budget.summary());
            if (stream_i < stream_new_spline_ids.size() && n == 0 && !budget_ok())
                log::warn("stream UploadSplines budget exhausted i=" + std::to_string(stream_i) + "/" +
                          std::to_string(stream_new_spline_ids.size()));
            stream_status = "GPU add splines " + std::to_string(stream_i) + "/" +
                            std::to_string(stream_new_spline_ids.size());
            if (!stream_new_spline_ids.empty())
                set_stream_progress(0.82f + 0.06f * (static_cast<float>(stream_i) /
                                                     static_cast<float>(stream_new_spline_ids.size())));
            if (stream_i >= stream_new_spline_ids.size()) {
                log::info("stream UploadSplines done n=" + std::to_string(stream_new_spline_ids.size()) +
                          " chunks+=" + std::to_string(renderer.chunk_count() - s_upl_spl_chunks0) + " frames=" +
                          std::to_string(s_upl_spl_frames) + " ms=" +
                          std::to_string(std::chrono::duration<double, std::milli>(
                                             std::chrono::steady_clock::now() - s_upl_spl_t0)
                                             .count()));
                stream_phase = StreamPhase::UploadScenery;
                stream_i = stream_scan = 0;
                stream_sorted_t = -1.0;
                stream_scenery_t0 = stream_moved_t = glfwGetTime();
                stream_status = "GPU add scenery...";
                log::info("stream UploadScenery begin n=" + std::to_string(stream_new_objects.size()));
            }
            return;
        }

        if (stream_phase == StreamPhase::Finish) {
            auto _w_sub = omsi::MainThreadWatchdog::active_scope("stream.finish");
            // Spread marker/list refresh across frames — was a second freeze after Diff lists.
            if (stream_finish_pass == 0) {
                log_watch_scos("streamFinish");
                log_pos_track("stream", "finish", tile_gx, tile_gy, tile_ox, tile_oy);
                log::info("stream Finish begin marker_splines=" +
                          std::to_string(stream_new_spline_ids.size()) + " edit_splines=" +
                          std::to_string(edit_splines.size()));
                stream_finish_pass = 1;
                stream_i = 0;
                stream_status = "Stream markers…";
                set_stream_progress(0.95f);
                return;
            }
            if (stream_finish_pass == 1) {
                if (view_only || stream_new_spline_ids.empty()) {
                    stream_finish_pass = 2;
                    stream_i = 0;
                    stream_status = view_only ? "Stream markers (view-only skip)…" : "Stream markers (none)…";
                    set_stream_progress(0.99f);
                    return;
                }
                stream_budget_begin();
                watch.what = "markers";
                std::size_t n = 0;
                while (stream_i < stream_new_spline_ids.size()) {
                    if (n > 0 && !budget_ok()) break;
                    omsi::FrameBudget::WorkCost mc{8ull * 1024ull, 0, 0, 1, 0};
                    mc.est_ms = 0.08;
                    if (!stream_work_ok(mc)) break;
                    const std::int32_t sid = stream_new_spline_ids[stream_i++];
                    const map::SplineInst* sp = find_edit_spline_by_id(sid);
                    if (!sp) continue;
                    if (editor_visual_radius_m > 0.f && !visual_in_radius_spline(*sp))
                        continue;
                    ensure_spline_end_markers(*sp);
                    stream_work_consume(mc);
                    ++n;
                }
                if (stream_i < stream_new_spline_ids.size() && n == 0 && !budget_ok())
                    log::warn("stream Finish markers budget exhausted i=" + std::to_string(stream_i) + "/" +
                              std::to_string(stream_new_spline_ids.size()));
                stream_status = "Stream markers " + std::to_string(stream_i) + "/" +
                                std::to_string(stream_new_spline_ids.size());
                set_stream_progress(0.95f + 0.04f * (static_cast<float>(stream_i) /
                                                       static_cast<float>(stream_new_spline_ids.size())));
                if (stream_i >= stream_new_spline_ids.size()) {
                    log::info("stream Finish markers done n=" + std::to_string(stream_new_spline_ids.size()));
                    stream_finish_pass = 2;
                    stream_i = 0;
                }
                return;
            }
            if (stream_finish_pass == 2) {
                stream_budget_begin();
                watch.what = "orphans";
                std::size_t hidden = 0;
                for (std::size_t looks = 0; stream_i < end_markers.size(); ++looks) {
                    if ((looks & 63u) == 63u && !budget_ok()) break;
                    auto& mk = end_markers[stream_i++];
                    if (!mk.alive) continue;
                    if (mk.from_object ? stream_object(mk.owner_id) != nullptr : find_edit_spline_by_id(mk.owner_id) != nullptr) continue;
                    mk.alive = false;
                    renderer.release_chunk_gpu(mk.chunk);
                    ++hidden;
                }
                if (stream_i < end_markers.size()) {
                    stream_status = "Stream finish markers " + std::to_string(stream_i) + "/" +
                                    std::to_string(end_markers.size());
                    return;
                }
                log::info("stream Finish orphan markers hidden=" + std::to_string(hidden) + "/" +
                          std::to_string(end_markers.size()));
                stream_finish_pass = 3;
                stream_i = 0;
                stream_status = "Stream rails…";
                set_stream_progress(0.995f);
                return;
            }
            if (stream_finish_pass == 3) {
                stream_finish_pass = 4;
                stream_status = "Stream lists…";
                return;
            }
            if (stream_finish_pass == 4) {
                // (made in slices by the frame loop: pump_editor_lists)
                if (editor_lists_defer) editor_lists_dirty = true;
                else refresh_editor_lists();
                stream_finish_pass = 5;
                stream_status = "Stream scripts…";
                return;
            }
            if (stream_finish_pass == 5) {
                if (stream_i == 0) {
                    recreate_marquee_from_blueprint();
                    remap_marquee_and_group_after_stream();
                }
                // The scripts of the new objects, a slice of the list a picture. (Over all objects, with the ones gone
                // taken out, it was 17-105 ms after every tile: that is done once in a long while.)
                watch.what = "scripts";
                scenery_scripts.sync_new(edit_objects, cfg.omsi_root);
                if (++stream_i < 400 && !scenery_scripts.synced_all(edit_objects)) return;
                if (stream_tiles_gone >= 400) {
                    ensure_edit_obj_index();
                    if (!scenery_scripts.drop_gone([&](std::int32_t id) { return edit_obj_by_id.count(id) != 0; }, 200)) {
                        stream_i = 400; // (the rest next picture)
                        return;
                    }
                    stream_tiles_gone = 0;
                }
                stream_i = 0;
                if (selected_spline >= 0 &&
                    static_cast<std::size_t>(selected_spline) < edit_splines.size())
                    show_spline_at(static_cast<std::size_t>(selected_spline));
                else if (selected_object >= 0 &&
                         static_cast<std::size_t>(selected_object) < edit_objects.size())
                    show_object_at(static_cast<std::size_t>(selected_object));
                stream_finish_pass = 6;
                return;
            }
            if (stream_finish_pass == 6) {
                if (!stream_try_join_cpu_workers()) {
                    stream_status = "Stream join workers…";
                    return;
                }
                // The window is still to be shown: with the textures on, not with grey houses that dress up one by one.
                if (covered && glfwGetTime() - stream_textures_t0 < 10.0) {
                    std::vector<std::size_t> all(renderer.chunk_count());
                    for (std::size_t i = 0; i < all.size(); ++i) all[i] = i;
                    if (renderer.chunk_textures_late(all)) return;
                }
                stream_finish_pass = 7;
                return;
            }
            if (stream_finish_pass == 7) {
                log::info("tile stream diff done tiles=" + std::to_string(world.tiles().size()) +
                          " add_meshes=" + std::to_string(stream_add_meshes.size()) + " remove=" +
                          std::to_string(stream_remove_grids.size()) + " center=(" +
                          std::to_string(tile_gx) + "," + std::to_string(tile_gy) + ")");
                enqueue_unspawned_sa_entries();
                if (show_path_rails) sync_path_rails_after_stream();
                {
                    const auto& hid_o = panel.imgui_state().hidden_object_ids;
                    const auto& hid_s = panel.imgui_state().hidden_spline_ids;
                    if (!hid_o.empty() || !hid_s.empty()) {
                        for (auto& sp : scene_places) {
                            if (!sp.alive) continue;
                            if (!hid_o.count(sp.object_id)) continue;
                            if (gpu_proto_chunks.count(sp.chunk))
                                renderer.set_chunk_visible(sp.chunk, false);
                            else
                                renderer.release_chunk_gpu(sp.chunk);
                        }
                        for (auto& g : spline_gpu) {
                            if (!g.alive) continue;
                            if (!hid_s.count(g.id)) continue;
                            for (const auto c : g.chunks) renderer.release_chunk_gpu(c);
                        }
                    }
                }
                if (stream_diff_t0 > 0.0) // (how far a fast camera has to look ahead)
                    stream_load_s += ((std::clamp)(glfwGetTime() - stream_diff_t0, 0.5, 30.0) - stream_load_s) * 0.3;
                stream_diff_t0 = 0.0;
                if (!stream_add_tiles.empty()) free_elsewhere(std::move(stream_add_tiles));
                stream_add_meshes.clear();
                stream_add_tiles.clear();
                stream_remove_grids.clear();
                stream_new_objects.clear();
                stream_finish_pass = 0;
                stream_phase = StreamPhase::Idle;
                stream_status.clear();
                set_stream_progress(0.f);
                stream_cooldown_frames = 2;
                kick_queued_stream();
            }
        }
    };

