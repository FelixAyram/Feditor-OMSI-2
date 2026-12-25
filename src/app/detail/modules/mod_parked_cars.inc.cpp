    // ===== Parked cars: a car of the map's parklist on every [carpark_p] space =================================
    // As OMSI / openOMSI (omsi-scene stage.rs placed_type): the space's first string picks the list
    // (parklist_p.txt, parklist_p_<n>.txt in the map folder), a hash of the object id picks the car and leaves
    // a quarter of the spaces empty. Cars go up a few a frame around the view and come down far from it; every
    // car of a type is a clone of the first (shared vertex buffers). Vista > Autos estacionados, or
    // OMSI_PARKED=0/1.
    struct ParkedCar {
        std::vector<std::size_t> chunks;
        std::vector<int> lod; // per chunk: its [LOD] band (0 near, 1+ far)
        int shown_lod = -1;
        // its paint: the [CTC] scheme picked for it, (freetex key "ctc:<default texture>", file) - shown once
        // every chunk has it up (a car that came up in its placeholder colours first and changed later)
        std::vector<std::pair<std::string, std::filesystem::path>> paint;
        bool painted = true;
        double placed_t = 0.0;
        float x = 0.f, y = 0.f, z = 0.f, heading = 0.f; // (heading: deg, clockwise from north)
        std::string car_u8, scheme_name; // the car's file and paint, as the AI traffic asks for them
        std::filesystem::path car;  // the vehicle .sco really spawned on the space (Info .sco)
        int list_index = 0;         // parklist_p[_n].txt it came from
        int scheme = -1;            // its [CTC] paint scheme
    };
    std::unordered_map<std::int32_t, ParkedCar> parked_cars;       // carpark object id -> its car
    std::unordered_map<std::int32_t, std::array<float, 4>> parked_none; // spaces left empty (x, y, z, heading)
    // The AI traffic uses the same spaces (ai_life_parking): a still car that drives off becomes a car of the traffic,
    // and goes from here once that one's picture is up.
    struct ParkedLeaving {
        std::int32_t space = 0;
        std::uint64_t car = 0;
        double t = 0.0;
    };
    std::vector<ParkedLeaving> parked_leaving;
    std::unordered_map<std::int32_t, std::array<float, 3>> parked_stops; // bus stops: nobody double-parks there
    double parked_sent_t = 0.0;
    std::uint64_t parked_sent_fp = 0;
    std::unordered_map<int, std::vector<std::string>> parked_lists;
    // spaces whose car's meshes were not prepared yet (the vertex cache fills on a worker): (next try, tries)
    std::unordered_map<std::int32_t, std::pair<double, int>> parked_retry;
    std::size_t parked_scan_i = 0;
    // per object id: 1 a parking space, 2 not (looking its .sco up for every object near the view, every
    // frame, was 3-4 ms a frame)
    std::unordered_map<std::int32_t, std::uint8_t> parked_kind;
    double parked_scan_t = -1.0, parked_lod_t = -1.0;
    double parked_prune_t = 0.0, parked_log_t = 0.0;
    constexpr float kParkedNear = 450.f, kParkedFar = 600.f;
    bool parked_helpers_hidden = false; // this frame: the entrypoint / carpark boxes are hidden

    auto parked_list = [&](int index) -> const std::vector<std::string>& {
        auto [it, fresh] = parked_lists.try_emplace(index);
        if (!fresh) return it->second;
        const std::string name = index == 0 ? std::string("parklist_p.txt") : "parklist_p_" + std::to_string(index) + ".txt";
        std::ifstream f(cfg.global.root / name, std::ios::binary);
        std::string line;
        while (std::getline(f, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
            std::size_t a = 0;
            while (a < line.size() && (line[a] == ' ' || line[a] == '\t' || static_cast<unsigned char>(line[a]) >= 0xEF)) ++a;
            line.erase(0, a);
            if (line.size() < 5) continue;
            std::string low = line.substr(line.size() - 4);
            for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (low == ".sco") it->second.push_back(line);
        }
        log::info("parked cars: " + name + " " + std::to_string(it->second.size()) + " car types");
        return it->second;
    };
    auto parked_release = [&](ParkedCar& pc) {
        for (const auto ch : pc.chunks) renderer.release_chunk_gpu(ch);
        pc.chunks.clear();
    };
    auto parked_release_all = [&]() {
        for (auto& [id, pc] : parked_cars) parked_release(pc);
        parked_cars.clear();
        parked_none.clear();
        parked_retry.clear();
    };
    // a car type's meshes and textures read on a worker before its first car goes up (0.2 s of a standing picture)
    struct ParkedRead {
        std::atomic<bool> done{false};
        std::vector<std::filesystem::path> texs; // (the worker's until done; empty again once all are at hand)
        std::unordered_map<std::wstring, int> asked;
    };
    std::unordered_map<std::wstring, std::shared_ptr<ParkedRead>> parked_read;
    auto parked_type_read = [&](const std::filesystem::path& car_path, const sco::SceneryObject& car) -> bool {
        auto [it, fresh] = parked_read.try_emplace(car_path.native());
        if (!fresh) {
            auto& r = *it->second;
            if (!r.done.load(std::memory_order_acquire)) return false;
            // (decoded, but thrown out again before its first car: read a second time on a worker, not here - 78 ms)
            bool wait = false;
            for (const auto& t : r.texs) wait |= texture_not_at_hand(r.asked, t);
            if (!wait) r.texs.clear();
            return !wait;
        }
        it->second = std::make_shared<ParkedRead>();
        std::vector<std::filesystem::path> meshes;
        for (const auto& mr : car.meshes)
            if (mr.is_o3d && mr.lod_index <= 1) meshes.push_back(mr.mesh_file);
        omsi::JobSystem::global().submit(
            [meshes, mats = car.materials, done = it->second, root = cfg.omsi_root]() {
                try {
                    std::vector<std::filesystem::path> texs;
                    std::unordered_set<std::wstring> seen;
                    const auto add = [&](const std::optional<std::filesystem::path>& t) {
                        if (!t || t->empty() || !seen.insert(t->native()).second) return;
                        texs.push_back(*t);
                        if (auto night = gfx::dx12::night_picture_of(*t); !night.empty()) texs.push_back(std::move(night));
                    };
                    for (const auto& p : meshes) {
                        const auto m = o3d::load_mapped_shared(p);
                        if (!m || !m->valid()) continue;
                        o3d::prepared_vertex_cache().ensure_path(p);
                        for (const auto& mt : m->mesh().parse_materials())
                            if (!mt.texture.empty()) add(gfx::dx12::resolve_texture_path(p, mt.texture, root));
                        // the .sco's own: reflection, night, light and transparency maps (as upload_mesh_gpu asks)
                        const auto add_mesh = [&](const std::string& name) {
                            if (!name.empty()) add(gfx::dx12::resolve_texture_path(m->path(), name));
                        };
                        for (const auto& mm : mats) {
                            if (mm.is_matl_change && !mm.lightmap_texture) continue;
                            if (!mm.is_matl_change && mm.diffuse_texture.find("xxxxxxxxxx") == std::string::npos)
                                add_mesh(mm.diffuse_texture);
                            if (mm.envmap_texture && mm.envmap_strength > 0.f) add_mesh(*mm.envmap_texture);
                            if (mm.nightmap_texture) add_mesh(*mm.nightmap_texture);
                            if (mm.transmap_texture) add_mesh(*mm.transmap_texture);
                            if (mm.lightmap_texture) add_mesh(*mm.lightmap_texture);
                        }
                    }
                    if (!texs.empty()) gfx::dx12::prefetch_textures_cpu(texs);
                    done->texs = std::move(texs);
                } catch (...) {
                }
                done->done.store(true, std::memory_order_release);
            },
            omsi::JobSystem::Priority::Low);
        return false;
    };
    // where space `o` stands: x, y, z, heading
    // (a carpark on a [splineAttachement]: its Z is the spline's, absolute already - as the scenery places it,
    //  sco_world_matrix(..., 0) in mod_spline_attach_spawn; with the terrain added again the car floated)
    auto parked_terrain = [&](const map::MapObjectInst& o, const sco::SceneryObject& space) -> float {
        return spline_attach_spawn_ids.count(o.id)
                   ? 0.f
                   : terrain_add(sco::skip_terrain_add(space), o.position.x, o.position.y, o.position.z, sco_ground_layer(o, space));
    };
    auto parked_pose = [&](const map::MapObjectInst& o, const sco::SceneryObject& space) -> std::array<float, 4> {
        XMFLOAT4X4 m{};
        XMStoreFloat4x4(&m, sco_world_matrix(o, nullptr, parked_terrain(o, space), 0.f, 0.f));
        return {m._41, m._42, m._43, std::atan2(m._21, m._22) * 57.29578f};
    };
    // the car for space `o`: 1 placed, 0 the space stays empty, -1 try again shortly, -2 its type is being read
    auto parked_place = [&](const map::MapObjectInst& o, const sco::SceneryObject& space) -> int {
        int index = 0;
        if (!o.strings.empty()) {
            try {
                index = (std::max)(0, std::stoi(o.strings[0]));
            } catch (...) {
            }
        }
        const auto& list = parked_list(index);
        if (list.empty()) return 0;
        const std::uint64_t h = (static_cast<std::uint64_t>(static_cast<std::int64_t>(o.id)) * 0x9E3779B97F4A7C15ull) >> 33;
        if (h % 4 == 0) return 0;
        const auto car_path = cfg.omsi_root / std::filesystem::u8path(list[(h / 4) % list.size()]);
        const sco::SceneryObject* car = cached_sco(car_path);
        if (!car || car->meshes.empty()) return 0;
        if (!parked_type_read(car_path, *car)) return -2;
        const XMMATRIX world_m = sco_world_matrix(o, nullptr, parked_terrain(o, space), 0.f, 0.f);
        ParkedCar pc;
        pc.car = car_path;
        {
            const auto u8 = car_path.u8string();
            pc.car_u8.assign(u8.begin(), u8.end());
            const auto at = parked_pose(o, space);
            pc.z = at[2];
            pc.heading = at[3];
        }
        pc.list_index = index;
        pc.placed_t = glfwGetTime();
        pc.x = o.position.x;
        pc.y = o.position.y;
        for (const auto& mr : car->meshes) {
            // its [LOD] bands: the near one up close, the next one (a few hundred triangles) further off
            if (!mr.is_o3d || mr.lod_index > 1) continue;
            const auto stem = mr.mesh_file.stem().string();
            if (stem == "empty_lod" || stem == "empty") continue;
            const auto mapped = o3d::load_mapped_shared(mr.mesh_file);
            if (!mapped || !mapped->valid()) continue;
            auto matl_store = sco_matl_cfg(*car, mr.mesh_file);
            const auto chunk = append_or_clone_o3d(*mapped, mr.mesh_file, &matl_store, car_path);
            if (!chunk) continue;
            const XMMATRIX mesh_world = ma4_to_xm(o3d::o3d_unity_root_transform(mapped->mesh().object_rows())) * world_m;
            renderer.set_chunk_world_matrix(*chunk, store_world_transposed(mesh_world).data());
            renderer.set_chunk_size_cull_scale(*chunk, 5.f); // (small parts of far cars not drawn)
            // (drawn as the scenery object it is: instanced with every other car of its type)
            renderer.set_chunk_visible(*chunk, false);
            pc.chunks.push_back(*chunk);
            pc.lod.push_back(mr.lod_index);
        }
        {
            // (diagnostics: per car type once, its meshes as the renderer has them)
            static std::unordered_set<std::string> s_logged;
            const auto key = car_path.u8string();
            if (s_logged.size() < 40 && s_logged.insert(std::string(key.begin(), key.end())).second) {
                std::size_t lod0 = 0;
                for (const auto& mr : car->meshes) lod0 += mr.lod_index == 0;
                log::info("parked cars: DIAG " + car_path.filename().string() + ": " + std::to_string(car->meshes.size()) +
                          " meshes (" + std::to_string(lod0) + " in LOD 0), " + std::to_string(pc.chunks.size()) + " up");
                for (const auto& mr : car->meshes)
                    log::info("parked cars: DIAG   mesh " + mr.mesh_file.filename().string() + " lod " +
                              std::to_string(mr.lod_index) + (mr.is_o3d ? "" : " (not o3d)"));
                for (const auto ch : pc.chunks) log::info("parked cars: DIAG   " + renderer.chunk_debug_line(ch));
            }
        }
        if (pc.chunks.empty()) return -1;
        // a random .cti scheme per parked car, as Omsi.exe gives each one (openOMSI stage.rs placed_type:
        // the scheme from the same hash, (h / 64) % schemes), on all its chunks - near band and LOD alike
        if (!car->ctc.empty() && !car->ctc.front().schemes.empty()) {
            const auto& schemes = car->ctc.front().schemes;
            pc.scheme = static_cast<int>((h / 64) % schemes.size());
            const auto& sc = schemes[static_cast<std::size_t>((h / 64) % schemes.size())];
            pc.scheme_name = sc.name;
            auto ieq_s = [](const std::string& a, const std::string& b) {
                if (a.size() != b.size()) return false;
                for (std::size_t i = 0; i < a.size(); ++i)
                    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                        return false;
                return true;
            };
            for (const auto& [ctc_name, file] : sc.textures)
                for (const auto& [name, def] : car->ctc_textures) {
                    if (!ieq_s(name, ctc_name)) continue;
                    std::string key = def;
                    for (char& c : key) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    // the scheme folder's picture (its <stem>.dds first, as the loader takes it), else the model's own
                    std::filesystem::path f = sc.dir / std::filesystem::u8path(file);
                    // (the disk asked once for each)
                    const auto there = [](const std::filesystem::path& p) {
                        static std::unordered_map<std::wstring, bool> s_known;
                        const auto [kit, fresh] = s_known.try_emplace(p.native(), false);
                        std::error_code ec;
                        if (fresh || (!kit->second && ai_old_way)) kit->second = std::filesystem::exists(p, ec);
                        return kit->second;
                    };
                    const auto dds = f.parent_path() / (f.stem().wstring() + L".dds");
                    if (there(dds)) f = dds;
                    else if (!there(f)) {
                        if (const auto r = gfx::dx12::resolve_texture_path(car_path, file, cfg.omsi_root)) f = *r;
                        else continue;
                    }
                    pc.paint.emplace_back("ctc:" + key, f);
                }
            pc.painted = pc.paint.empty();
        }
        parked_cars.emplace(o.id, std::move(pc));
        return 1;
    };
    // a click on a parked car: its carpark object (edit_objects index), -1 when no car is under the ray
    parked_pick_hook = [&](float mx, float my, float fw, float fh, const float* wvp, float* t_out) -> int {
        static std::vector<std::size_t> s_chunks;
        s_chunks.clear();
        for (const auto& [oid, pc] : parked_cars)
            for (const auto ch : pc.chunks) s_chunks.push_back(ch);
        if (s_chunks.empty()) return -1;
        float t = 1e30f;
        const auto hit = renderer.pick_chunk(mx, my, static_cast<std::uint32_t>(fw), static_cast<std::uint32_t>(fh), wvp,
                                             false, s_chunks.data(), s_chunks.size(), &t);
        if (!hit) return -1;
        for (const auto& [oid, pc] : parked_cars) {
            if (std::find(pc.chunks.begin(), pc.chunks.end(), *hit) == pc.chunks.end()) continue;
            for (std::size_t i = 0; i < edit_objects.size(); ++i)
                if (edit_objects[i].id == oid) {
                    if (t_out) *t_out = t;
                    return static_cast<int>(i);
                }
        }
        return -1;
    };
    // helper boxes shown for one frame because their space is hovered / selected (restored every frame)
    struct ParkedRevealed {
        std::size_t chunk = 0;
        std::int32_t oid = 0;
        std::uint8_t kinds = 0; // its helper kinds, put back next frame
    };
    std::vector<ParkedRevealed> parked_revealed;
    std::uint8_t parked_helper_mask = 0xFF; // helper kinds shown this frame (renderer kEditorHelper*)
    parked_hot_hook = [&](std::int32_t oid, float amt, float r, float g, float b) {
        if (const auto it = parked_cars.find(oid); it != parked_cars.end()) {
            for (const auto ch : it->second.chunks) renderer.set_chunk_highlight(ch, amt, r, g, b);
            return;
        }
        // no car on it and its helper box hidden (carpark box / [onlyeditor] object): shown while hovered /
        // selected so the hover / selection colour is seen
        if (parked_helper_mask == 0xFF) return;
        // (only hidden helpers themselves: every hovered object comes through here, and an ordinary one put on
        //  this list was marked a helper on the next frame - it vanished while Show carpark was off)
        for (const auto& sp : scene_places) {
            if (!sp.alive || sp.object_id != oid) continue;
            const std::uint8_t kinds = renderer.chunk_editor_helper(sp.chunk);
            if (!(kinds & ~parked_helper_mask)) continue;
            renderer.set_chunk_editor_helper(sp.chunk, 0);
            renderer.set_chunk_highlight(sp.chunk, amt, r, g, b);
            parked_revealed.push_back({sp.chunk, oid, kinds});
        }
    };
    // The spaces and the still cars on them to the AI traffic, once a second when something changed; and the still cars
    // that have become cars of the traffic are taken away. Called with the traffic at rest (ai_life_step).
    ai_life_parking = [&](double now) {
        std::int64_t left[32];
        for (std::size_t k = 0, n = oo_traffic_parking_left(ai_traffic, left, 16); k < n; ++k)
            parked_leaving.push_back({static_cast<std::int32_t>(left[k * 2]), static_cast<std::uint64_t>(left[k * 2 + 1]), now});
        for (auto it = parked_leaving.begin(); it != parked_leaving.end();) {
            const auto car = ai_traffic_cars.find(it->car);
            const bool drawn = car != ai_traffic_cars.end() && !car->second.chunks.empty() && car->second.dress_k < 0 && !car->second.wait_paint;
            if (!drawn && now - it->t < 5.0) { // (it waits 7 s and more before it moves)
                ++it;
                continue;
            }
            if (const auto pk = parked_cars.find(it->space); pk != parked_cars.end()) {
                const auto& pc = pk->second;
                parked_none[it->space] = {pc.x, pc.y, pc.z, pc.heading};
                parked_release(pk->second);
                parked_cars.erase(pk);
            }
            it = parked_leaving.erase(it);
        }
        const bool fresh = parked_sent_t <= 0.0 || !ai_life_spaces_sent;
        if (!fresh && now - parked_sent_t < 1.0) return;
        parked_sent_t = now;
        static std::vector<OoParkingSpace> s_list;
        static std::vector<double> s_stops;
        s_list.clear();
        s_stops.clear();
        std::uint64_t fp = 1469598103934665603ull;
        const auto mix = [&](std::uint64_t v) { fp = (fp ^ v) * 1099511628211ull; };
        std::uint64_t sum = 0; // (whatever order the map gives them in)
        const auto add = [&](std::int32_t id, float x, float y, float z, float h, const ParkedCar* pc) {
            s_list.push_back({id, x, y, z, h, pc ? 1 : 0, pc ? pc->car_u8.c_str() : nullptr, pc ? pc->scheme_name.c_str() : nullptr});
            fp = 1469598103934665603ull;
            mix(static_cast<std::uint32_t>(id));
            mix(static_cast<std::uint64_t>(static_cast<std::int64_t>(x * 20.f)));
            mix(static_cast<std::uint64_t>(static_cast<std::int64_t>(y * 20.f)));
            mix(static_cast<std::uint64_t>(static_cast<std::int64_t>(z * 20.f)));
            mix(static_cast<std::uint64_t>(static_cast<std::int64_t>(h)));
            mix(pc ? 2u : 1u);
            sum += fp;
        };
        for (const auto& [id, pc] : parked_cars) add(id, pc.x, pc.y, pc.z, pc.heading, &pc);
        for (const auto& [id, p] : parked_none) add(id, p[0], p[1], p[2], p[3], nullptr);
        for (const auto& [id, p] : parked_stops) s_stops.insert(s_stops.end(), {p[0], p[1], p[2]});
        sum += s_stops.size() * 7919u + s_list.size();
        if (!fresh && sum == parked_sent_fp) return;
        ai_life_spaces_sent = true;
        parked_sent_fp = sum;
        oo_traffic_set_parking(ai_traffic, s_list.data(), s_list.size(), s_stops.data(), s_stops.size() / 3);
    };
    auto parked_frame = [&]() {
        // (only chunks still that space's mesh: a released chunk index may hold another mesh by now)
        for (const auto& rv : parked_revealed)
            for (const auto& sp : scene_places)
                if (sp.chunk == rv.chunk && sp.object_id == rv.oid && sp.alive) {
                    renderer.set_chunk_editor_helper(rv.chunk, rv.kinds);
                    break;
                }
        parked_revealed.clear();
        static const int env = [] {
            const char* e = std::getenv("OMSI_PARKED");
            return e && *e ? std::atoi(e) : -1;
        }();
        // one option, "Car park real": the real parked cars, or (off) the spaces' plain helper boxes
        const bool on = env >= 0 ? env > 0 : panel.imgui_state().parked_cars_on;
        // Vista > Show carpark keeps the boxes on next to the real cars; Vista > Objetos onlyeditor shows or hides
        // every [onlyeditor] object and entrypoint (the real parked cars are not helpers: never hidden by it)
        parked_helpers_hidden = on && !panel.imgui_state().show_carpark_helpers;
        parked_helper_mask = static_cast<std::uint8_t>(0xFF & ~(parked_helpers_hidden ? 2u : 0u) &
                                                       ~(panel.imgui_state().show_onlyeditor_objects ? 0u : 1u));
        renderer.set_editor_helper_mask(parked_helper_mask);
        // A space that spawns no car (empty by the hash, or a car that cannot load) keeps its box: it is not a
        // carpark box hidden by a real car any more, only an [onlyeditor] helper (Vista > Objetos onlyeditor).
        // (not while the AI traffic parks in them: a car would stand inside a box)
        const bool as_boxes = !(panel.imgui_state().ai_traffic_on && ai_life.park >= 0.5f);
        if (on && !parked_none.empty()) {
            static double s_box_t = -1.0;
            static std::size_t s_box_n = 0;
            const double now_b = glfwGetTime();
            if (now_b - s_box_t > 0.5 || s_box_n != parked_none.size()) {
                s_box_t = now_b;
                s_box_n = parked_none.size();
                for (const auto& sp : scene_places) {
                    if (!sp.alive || !parked_none.count(sp.object_id)) continue;
                    const std::uint8_t kinds = renderer.chunk_editor_helper(sp.chunk);
                    if (as_boxes && (kinds & 2u)) renderer.set_chunk_editor_helper(sp.chunk, static_cast<std::uint8_t>((kinds & ~2u) | 1u));
                    else if (!as_boxes && (kinds & 3u) == 1u) renderer.set_chunk_editor_helper(sp.chunk, static_cast<std::uint8_t>((kinds & ~1u) | 2u));
                }
            }
        }
        if (!on) {
            if (!parked_cars.empty() || !parked_none.empty()) parked_release_all();
            return;
        }
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const auto t0 = std::chrono::steady_clock::now();
        auto spent = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
        // walk the object list a slice a frame: spaces near the view get their car
        const double now = glfwGetTime();
        const std::size_t n = edit_objects.size();
        if (n > 0 && now - parked_scan_t > 0.03) { // (was 0.2 s and 3 cars: ~15 cars/s, they popped in slowly; a car of a type already up is a cheap clone)
            parked_scan_t = now;
            if (parked_scan_i >= n) parked_scan_i = 0;
            int placed = 0;
            for (std::size_t k = 0; k < 20000 && k < n; ++k) {
                const auto& o = edit_objects[parked_scan_i];
                parked_scan_i = (parked_scan_i + 1) % n;
                const float dx = o.position.x - ex, dy = o.position.y - ey;
                if (dx * dx + dy * dy > kParkedNear * kParkedNear) continue;
                // (what is no parking space, nearly everything, with one look)
                if (const auto kit = parked_kind.find(o.id); kit != parked_kind.end() && kit->second == 2) continue;
                if (parked_cars.count(o.id) || parked_none.count(o.id)) continue;
                const auto rt = parked_retry.find(o.id);
                if (rt != parked_retry.end() && now < rt->second.first) continue;
                auto& kind = parked_kind[o.id];
                if (kind == 2) continue;
                if (editor_deleted_object_ids.count(o.id)) continue;
                const sco::SceneryObject* space = cached_sco(o.sco_path);
                kind = (space && space->special == sco::ScoSpecial::Carpark) ? 1 : 2;
                if (space && space->special == sco::ScoSpecial::Busstop) parked_stops[o.id] = {o.position.x, o.position.y, o.position.z};
                if (kind == 2) continue;
                const int r = parked_place(o, *space);
                if (r == -2) {
                    parked_retry[o.id].first = now + 0.3;
                } else if (r == -1 && (rt == parked_retry.end() || rt->second.second < 8)) {
                    auto& e = parked_retry[o.id];
                    e.first = now + 1.5;
                    ++e.second;
                } else {
                    if (r != 1) parked_none.emplace(o.id, parked_pose(o, *space));
                    if (rt != parked_retry.end()) parked_retry.erase(rt);
                }
                if (++placed >= 24 || spent() > 2.0) break;
            }
        }
        // far ones come down (and a space far away is looked at again when the view comes back)
        if (parked_retry.size() > 4096) parked_retry.clear();
        if (parked_kind.size() > 400000) {
            parked_kind.clear();
            parked_stops.clear();
        }
        // the [LOD] band by distance (a car at 50 m is a few pixels of detail; the far band is ~1/20 the triangles)
        const bool lod_now = now - parked_lod_t > 0.2;
        if (lod_now) parked_lod_t = now;
        for (auto& [id, pc] : parked_cars) {
            if (!lod_now) break;
            const float dx = pc.x - ex, dy = pc.y - ey;
            bool has_far = false;
            for (const int l : pc.lod) has_far |= l == 1;
            const int want = (has_far && dx * dx + dy * dy > 55.f * 55.f) ? 1 : 0;
            if (!pc.painted) {
                // (its paint goes up on a worker: set it on every chunk until all show it; 4 s at most)
                bool all = true;
                for (const auto ch : pc.chunks)
                    for (const auto& [key, file] : pc.paint) {
                        (void)renderer.set_chunk_freetex_variant(ch, key, file);
                        all = all && renderer.chunk_freetex_variant_ready(ch, key, file);
                    }
                pc.painted = all || now - pc.placed_t > 0.8; // (was 4 s hidden waiting for the paint)
                if (!pc.painted) continue;
                pc.shown_lod = -1;
            }
            if (want == pc.shown_lod) continue;
            pc.shown_lod = want;
            for (std::size_t k = 0; k < pc.chunks.size(); ++k) renderer.set_chunk_visible(pc.chunks[k], pc.lod[k] == want);
        }
        if (now - parked_prune_t > 1.0) {
            parked_prune_t = now;
            for (auto it = parked_cars.begin(); it != parked_cars.end();) {
                if (std::hypot(it->second.x - ex, it->second.y - ey) > kParkedFar) {
                    parked_release(it->second);
                    it = parked_cars.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = parked_none.begin(); it != parked_none.end();)
                it = std::hypot(it->second[0] - ex, it->second[1] - ey) > kParkedFar ? parked_none.erase(it) : std::next(it);
        }
        if (now - parked_log_t > 10.0 && !parked_cars.empty()) {
            parked_log_t = now;
            std::size_t chunks = 0;
            std::size_t waiting = 0, painted_n = 0;
            for (const auto& [id, pc] : parked_cars) {
                chunks += pc.chunks.size();
                waiting += !pc.painted;
                painted_n += !pc.paint.empty();
            }
            log::info("parked cars: " + std::to_string(parked_cars.size()) + " cars (" + std::to_string(chunks) +
                      " meshes), " + std::to_string(parked_none.size()) + " empty spaces around the view, " +
                      std::to_string(painted_n) + " in a paint scheme (" + std::to_string(waiting) + " waiting for it)");
        }
    };
