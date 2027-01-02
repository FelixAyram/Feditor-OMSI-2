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
        float far_at = 55.f; // m from which its far band is enough: a van's or a lorry's shows from further off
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
    // The listings of the game's big folders, asked for by the first vehicle mesh without a texture beside it: read here
    // by a worker beforehand (the one of Vehicles took a picture 463 ms, with the disk busy).
    omsi::JobSystem::global().submit(
        [root = cfg.omsi_root]() {
            try {
                for (const char* folder : {"Vehicles", "Sceneryobjects", "Splines"})
                    (void)gfx::dx12::resolve_texture_path(root / folder / "none" / "model" / "none.o3d", "none.bmp");
            } catch (...) {
            }
        },
        omsi::JobSystem::Priority::High);
    // (nothing here reads the disk on the main thread: the lists, the cars' .sco, meshes and pictures come from
    //  workers, two reads at a time, and a space whose car is not at hand is looked at again a moment later)
    struct ParkedList {
        std::atomic<bool> done{false};
        std::vector<std::string> cars; // (the worker's until done)
    };
    std::unordered_map<int, std::shared_ptr<ParkedList>> parked_lists;
    const auto parked_reads = std::make_shared<std::atomic<int>>(0); // reads under way
    constexpr int kParkedReads = 2;
    // an object near the view whose .sco nobody has read yet: when it was first met, and the read asked for it
    struct ParkedAsk {
        double t = -1.0;
        std::shared_ptr<std::atomic<int>> state; // 0 under way, 1 read, 2 no such file
    };
    std::unordered_map<std::wstring, ParkedAsk> parked_unread;
    // spaces whose car's meshes were not prepared yet (the vertex cache fills on a worker): (next try, tries)
    std::unordered_map<std::int32_t, std::pair<double, int>> parked_retry;
    std::size_t parked_scan_i = 0;
    // per object id: 1 a parking space, 2 not (looking its .sco up for every object near the view, every
    // frame, was 3-4 ms a frame)
    std::unordered_map<std::int32_t, std::uint8_t> parked_kind;
    double parked_lod_t = -1.0;
    double parked_prune_t = 0.0, parked_log_t = 0.0;
    constexpr float kParkedNear = 450.f, kParkedFar = 600.f;
    bool parked_helpers_hidden = false; // this frame: the entrypoint / carpark boxes are hidden

    // parklist_p[_n].txt, or null while it is being read
    auto parked_list = [&](int index) -> const std::vector<std::string>* {
        auto& slot = parked_lists[index];
        if (slot) return slot->done.load(std::memory_order_acquire) ? &slot->cars : nullptr;
        slot = std::make_shared<ParkedList>();
        const std::string name = index == 0 ? std::string("parklist_p.txt") : "parklist_p_" + std::to_string(index) + ".txt";
        parked_reads->fetch_add(1);
        omsi::JobSystem::global().submit([file = cfg.global.root / name, name, list = slot, reads = parked_reads]() {
            try {
                std::ifstream f(file, std::ios::binary);
                std::string line;
                while (std::getline(f, line)) {
                    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
                    std::size_t a = 0;
                    while (a < line.size() && (line[a] == ' ' || line[a] == '\t' || static_cast<unsigned char>(line[a]) >= 0xEF)) ++a;
                    line.erase(0, a);
                    if (line.size() < 5) continue;
                    std::string low = line.substr(line.size() - 4);
                    for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (low == ".sco") list->cars.push_back(line);
                }
                log::info("parked cars: " + name + " " + std::to_string(list->cars.size()) + " car types");
            } catch (...) {
            }
            list->done.store(true, std::memory_order_release);
            reads->fetch_sub(1);
        });
        return nullptr;
    };
    auto parked_release = [&](ParkedCar& pc) {
        for (const auto ch : pc.chunks) renderer.release_chunk_gpu(ch);
        pc.chunks.clear();
    };
    // a car type's .sco, meshes, textures and paint schemes, read on a worker before its first car goes up
    // (its .sco alone, cold, was 0.2 to 1 s of a standing picture)
    struct ParkedRead {
        std::atomic<bool> done{false};
        bool ok = false; // (this and what follows: the worker's until done)
        std::vector<std::filesystem::path> texs; // (empty again once all are at hand)
        std::vector<std::vector<std::pair<std::string, std::filesystem::path>>> paints; // of each [CTC] scheme
        std::unordered_map<std::wstring, int> asked;
    };
    std::unordered_map<std::wstring, std::shared_ptr<ParkedRead>> parked_read;
    // the type once all of it is at hand, else null
    auto parked_type_read = [&](const std::filesystem::path& car_path) -> std::shared_ptr<ParkedRead> {
        auto& slot = parked_read[car_path.native()];
        if (slot) {
            auto& r = *slot;
            if (!r.done.load(std::memory_order_acquire)) return nullptr;
            // (its .sco thrown out of the cache since: read again, not here)
            if (r.ok && !sco::peek_sco(car_path)) {
                slot.reset();
                return nullptr;
            }
            // (decoded, but thrown out again before its first car: read a second time on a worker, not here - 78 ms)
            bool wait = false;
            for (const auto& t : r.texs) wait |= texture_not_at_hand(r.asked, t);
            if (wait) return nullptr;
            r.texs.clear();
            return slot;
        }
        if (parked_reads->load() >= kParkedReads) return nullptr;
        slot = std::make_shared<ParkedRead>();
        parked_reads->fetch_add(1);
        omsi::JobSystem::global().submit(
            [car_path, done = slot, reads = parked_reads, root = cfg.omsi_root]() {
                try {
                    if (const auto* sco_ptr = sco::load_sco(car_path); sco_ptr && !sco_ptr->meshes.empty()) {
                        const sco::SceneryObject car = *sco_ptr; // (the cache may drop it meanwhile)
                        std::vector<std::filesystem::path> texs;
                        std::unordered_set<std::wstring> seen;
                        const auto add = [&](const std::optional<std::filesystem::path>& t) {
                            if (!t || t->empty() || !seen.insert(t->native()).second) return;
                            texs.push_back(*t);
                            if (auto night = gfx::dx12::night_picture_of(*t); !night.empty()) texs.push_back(std::move(night));
                        };
                        for (const auto& mr : car.meshes) {
                            if (!mr.is_o3d || mr.lod_index > 1) continue;
                            const auto& p = mr.mesh_file;
                            const auto m = o3d::load_mapped_shared(p);
                            if (!m || !m->valid()) continue;
                            o3d::prepared_vertex_cache().ensure_path(p);
                            for (const auto& mt : m->mesh().parse_materials())
                                if (!mt.texture.empty()) add(gfx::dx12::resolve_texture_path(p, mt.texture, root));
                            // the .sco's own: reflection, night, light and transparency maps (as upload_mesh_gpu asks)
                            const auto add_mesh = [&](const std::string& name) {
                                if (!name.empty()) add(gfx::dx12::resolve_texture_path(m->path(), name));
                            };
                            for (const auto& mm : car.materials) {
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
                        // each paint scheme's pictures: ("ctc:<default texture>", file)
                        if (!car.ctc.empty()) {
                            const auto ieq_s = [](const std::string& a, const std::string& b) {
                                if (a.size() != b.size()) return false;
                                for (std::size_t i = 0; i < a.size(); ++i)
                                    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                                        return false;
                                return true;
                            };
                            for (const auto& sc : car.ctc.front().schemes) {
                                auto& paint = done->paints.emplace_back();
                                for (const auto& [ctc_name, file] : sc.textures)
                                    for (const auto& slot : car.ctc_textures) { // (var, default texture)
                                        if (!ieq_s(slot.first, ctc_name)) continue;
                                        std::string key = slot.second;
                                        for (char& c : key) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                                        // the scheme folder's picture (its <stem>.dds first, as the loader takes it), else
                                        // the model's own
                                        std::filesystem::path f = sc.dir / std::filesystem::u8path(file);
                                        const auto dds = f.parent_path() / (f.stem().wstring() + L".dds");
                                        std::error_code ec;
                                        if (std::filesystem::exists(dds, ec)) f = dds;
                                        else if (!std::filesystem::exists(f, ec)) {
                                            if (const auto r = gfx::dx12::resolve_texture_path(car_path, file, root)) f = *r;
                                            else continue;
                                        }
                                        paint.emplace_back("ctc:" + key, f);
                                    }
                            }
                        }
                        done->texs = std::move(texs);
                        done->ok = true;
                    }
                } catch (...) {
                }
                done->done.store(true, std::memory_order_release);
                reads->fetch_sub(1);
            },
            omsi::JobSystem::Priority::Low);
        return nullptr;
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
    // The car going up now, a mesh at a time: the first of a type makes its buffers and pictures on the card, and all
    // of them in one picture was a jolt. (The ones after it are copies, a few microseconds each.)
    struct ParkedBuild {
        std::int32_t id = 0;     // its space
        std::size_t obj = 0;     // the space in edit_objects
        std::size_t mesh = 0;    // the next mesh
        std::uint64_t hash = 0;
        std::shared_ptr<ParkedRead> type;
        ParkedCar pc;
    };
    std::optional<ParkedBuild> parked_build;
    auto parked_build_drop = [&]() {
        if (!parked_build) return;
        parked_release(parked_build->pc);
        parked_build.reset();
    };
#include "mod_street_bins.inc.cpp"
    // the car for space `o` (edit_objects[obj]): 2 begun (parked_build), 0 the space stays empty, -2 its type is
    // being read
    auto parked_place = [&](const map::MapObjectInst& o, std::size_t obj, const sco::SceneryObject& space) -> int {
        int index = 0;
        if (!o.strings.empty()) {
            try {
                index = (std::max)(0, std::stoi(o.strings[0]));
            } catch (...) {
            }
        }
        const auto* list = parked_list(index);
        if (!list) return -2;
        const std::uint64_t h = (static_cast<std::uint64_t>(static_cast<std::int64_t>(o.id)) * 0x9E3779B97F4A7C15ull) >> 33;
        if (h % 4 == 0) return 0;
        if (bins_at_space(o.id, parked_pose(o, space), h)) return 0;
        // (one of the editor's own cars, by the option)
        if (own_cars_wait()) return -2;
        std::string file = own_cars_parked(h);
        if (file.empty()) {
            if (list->empty()) return 0;
            file = (*list)[(h / 4) % list->size()];
        }
        const auto car_path = cfg.omsi_root / std::filesystem::u8path(file);
        auto type = parked_type_read(car_path);
        if (!type) return -2;
        if (!type->ok) return 0;
        auto& bl = parked_build.emplace();
        bl.id = o.id;
        bl.obj = obj;
        bl.hash = h;
        bl.type = std::move(type);
        auto& pc = bl.pc;
        pc.car = car_path;
        {
            const auto u8 = car_path.u8string();
            pc.car_u8.assign(u8.begin(), u8.end());
            const auto at = parked_pose(o, space);
            pc.z = at[2];
            pc.heading = at[3];
        }
        pc.list_index = index;
        pc.x = o.position.x;
        pc.y = o.position.y;
        return 2;
    };
    // goes on with it while there is time left: 1 the car stands, 2 more to do, -1 none of its meshes went up, 0 its
    // space went meanwhile
    auto parked_build_step = [&](const auto& over) -> int {
        auto& bl = *parked_build;
        const sco::SceneryObject* car = sco::peek_sco(bl.pc.car);
        const bool there = car && bl.obj < edit_objects.size() && edit_objects[bl.obj].id == bl.id && !editor_deleted_object_ids.count(bl.id);
        const sco::SceneryObject* space = there ? sco::peek_sco(edit_objects[bl.obj].sco_path) : nullptr;
        if (!space) {
            parked_build_drop();
            return 0;
        }
        const auto& o = edit_objects[bl.obj];
        auto& pc = bl.pc;
        const XMMATRIX world_m = sco_world_matrix(o, nullptr, parked_terrain(o, *space), 0.f, 0.f);
        for (bool first = true; bl.mesh < car->meshes.size(); ++bl.mesh) {
            const auto& mr = car->meshes[bl.mesh];
            // its [LOD] bands: the near one up close, the next one (a few hundred triangles) further off
            if (!mr.is_o3d || mr.lod_index > 1) continue;
            const auto stem = omsi::path_utf8(mr.mesh_file.stem());
            if (stem == "empty_lod" || stem == "empty") continue;
            if (!first && over()) return 2;
            first = false;
            const auto mapped = o3d::load_mapped_shared(mr.mesh_file);
            if (!mapped || !mapped->valid()) continue;
            auto matl_store = sco_matl_cfg(*car, mr.mesh_file);
            const auto chunk = append_or_clone_o3d(*mapped, mr.mesh_file, &matl_store, pc.car);
            if (!chunk) continue;
            const XMMATRIX mesh_world = ma4_to_xm(o3d::o3d_unity_root_transform(mapped->mesh().object_rows())) * world_m;
            renderer.set_chunk_world_matrix(*chunk, store_world_transposed(mesh_world).data());
            renderer.set_chunk_size_cull_scale(*chunk, 5.f); // (small parts of far cars not drawn)
            // (drawn as the scenery object it is: instanced with every other car of its type)
            renderer.set_chunk_visible(*chunk, false);
            pc.chunks.push_back(*chunk);
            pc.lod.push_back(mr.lod_index);
        }
        if (pc.chunks.empty()) {
            parked_build.reset();
            return -1;
        }
        if (car->has_boundingbox) pc.far_at = std::clamp(55.f * (std::max)(car->bbox_h, 0.34f * car->bbox_l) / 1.5f, 45.f, 130.f);
        // a random .cti scheme per parked car, as Omsi.exe gives each one (openOMSI stage.rs placed_type:
        // the scheme from the same hash, (h / 64) % schemes), on all its chunks - near band and LOD alike
        if (!car->ctc.empty() && !car->ctc.front().schemes.empty()) {
            const auto& schemes = car->ctc.front().schemes;
            const std::size_t k = static_cast<std::size_t>((bl.hash / 64) % schemes.size());
            pc.scheme = static_cast<int>(k);
            pc.scheme_name = schemes[k].name;
            if (k < bl.type->paints.size()) pc.paint = bl.type->paints[k];
            pc.painted = pc.paint.empty();
        }
        pc.placed_t = glfwGetTime();
        parked_cars.emplace(bl.id, std::move(pc));
        parked_build.reset();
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
        own_cars_step(now);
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
        for (const auto& [id, p] : parked_none)
            if (!bins.spaces.count(id)) add(id, p[0], p[1], p[2], p[3], nullptr); // (a container stands on the others)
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
        static const bool s_test_ai = std::getenv("OMSI_AI_TRAFFIC") != nullptr; // (tests: the traffic without its button)
        const bool as_boxes = !((panel.imgui_state().ai_traffic_on || s_test_ai) && ai_life.park >= 0.5f);
        if (on && !parked_none.empty()) {
            static double s_box_t = -1.0;
            static std::size_t s_box_n = 0;
            const double now_b = glfwGetTime();
            // (while the spaces come in, their number changes in every picture: a few looks a second do)
            if (now_b - s_box_t > (s_box_n != parked_none.size() ? 0.15 : 0.5)) {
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
        // An object whose .sco was not at hand when its tile came in had no kind and showed as an ordinary one from
        // then on (a long drive brings hundreds of tiles): looked over again, a few in every picture.
        if (!scene_places.empty()) {
            static std::size_t s_kind_at = 0;
            const std::size_t looks = std::min<std::size_t>(scene_places.size(), 150);
            for (std::size_t n = 0; n < looks; ++n) {
                if (++s_kind_at >= scene_places.size()) s_kind_at = 0;
                const auto& sp = scene_places[s_kind_at];
                if (!sp.alive || sp.object_id == 0 || sp.chunk >= renderer.chunk_count() || renderer.chunk_editor_helper(sp.chunk) != 0) continue;
                if (std::any_of(parked_revealed.begin(), parked_revealed.end(), [&](const auto& rv) { return rv.chunk == sp.chunk; })) continue;
                const map::MapObjectInst* obj = find_object(world, sp.object_id);
                const sco::SceneryObject* sco = obj ? cached_sco(obj->sco_path) : nullptr;
                if (const auto hk = sco ? sco_helper_kinds(*sco) : std::uint8_t{0}) renderer.set_chunk_editor_helper(sp.chunk, hk);
            }
        }
        const auto t0 = std::chrono::steady_clock::now();
        auto spent = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
        if (!on) {
            // (a few a picture: hundreds of cars let go at once was a jolt)
            parked_build_drop();
            while (!parked_cars.empty() && spent() < 1.0) {
                parked_release(parked_cars.begin()->second);
                parked_cars.erase(parked_cars.begin());
            }
            if (parked_cars.empty()) {
                parked_none.clear();
                parked_retry.clear();
            }
            return;
        }
        // (no still car of the map's list where one of ours is to stand a moment later)
        if (own_cars_wait()) (void)oo_ready(); // (they come with the simulation, traffic or not)
        if (own_cars.mode != 0) own_cars_put(glfwGetTime());
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        // walk the object list a slice a picture: spaces near the view get their car, one begun being finished first
        const double now = glfwGetTime();
        const std::size_t n = edit_objects.size();
        const auto over = [&] { return spent() > 1.5; };
        // what came of a space: 1 its car stands, 0 it stays empty, -1 / -2 tried again later
        const auto settle = [&](std::int32_t id, int r) {
            const auto rt = parked_retry.find(id);
            if (r == -2) {
                parked_retry[id].first = now + 0.3;
            } else if (r == -1 && (rt == parked_retry.end() || rt->second.second < 8)) {
                auto& e = parked_retry[id];
                e.first = now + 1.5;
                ++e.second;
            } else if (rt != parked_retry.end()) {
                parked_retry.erase(rt);
            }
        };
        // finishes the car begun; false: no time left for more
        const auto finish = [&]() -> bool {
            const std::int32_t id = parked_build->id;
            const std::size_t obj = parked_build->obj;
            const int r = parked_build_step(over);
            if (r == 2) return false;
            if (r == 1) settle(id, 1);
            if (r == -1) {
                const auto rt = parked_retry.find(id);
                const bool given_up = rt != parked_retry.end() && rt->second.second >= 8;
                settle(id, -1);
                if (given_up)
                    if (const auto* space = sco::peek_sco(edit_objects[obj].sco_path))
                        parked_none.emplace(id, parked_pose(edit_objects[obj], *space));
            }
            return !over();
        };
        if ((!parked_build || finish()) && n > 0) {
            if (parked_scan_i >= n) parked_scan_i = 0;
            for (std::size_t k = 0; k < 4000 && k < n; ++k) {
                if ((k & 63u) == 63u && over()) break;
                const std::size_t at = parked_scan_i;
                const auto& o = edit_objects[at];
                parked_scan_i = (parked_scan_i + 1) % n;
                const float dx = o.position.x - ex, dy = o.position.y - ey;
                if (dx * dx + dy * dy > kParkedNear * kParkedNear) continue;
                // (what is no parking space, nearly everything, with one look)
                if (const auto kit = parked_kind.find(o.id); kit != parked_kind.end() && kit->second == 2) continue;
                if (parked_cars.count(o.id) || parked_none.count(o.id)) continue;
                if (const auto rt = parked_retry.find(o.id); rt != parked_retry.end() && now < rt->second.first) continue;
                if (editor_deleted_object_ids.count(o.id)) continue;
                const sco::SceneryObject* space = sco::peek_sco(o.sco_path);
                if (!space) {
                    // (the stream reads it when its turn comes; asked for here when that takes long)
                    auto& ask = parked_unread[o.sco_path.native()];
                    if (ask.t < 0.0) {
                        ask.t = now;
                    } else if (!ask.state && now - ask.t > 4.0 && parked_reads->load() < kParkedReads) {
                        ask.state = std::make_shared<std::atomic<int>>(0);
                        parked_reads->fetch_add(1);
                        omsi::JobSystem::global().submit(
                            [file = o.sco_path, state = ask.state, reads = parked_reads]() {
                                int r = 2;
                                try {
                                    if (sco::load_sco(file)) r = 1;
                                } catch (...) {
                                }
                                state->store(r);
                                reads->fetch_sub(1);
                            },
                            omsi::JobSystem::Priority::Low);
                    } else if (ask.state && ask.state->load() == 2) {
                        parked_kind[o.id] = 2; // (no such file)
                    }
                    continue;
                }
                auto& kind = parked_kind[o.id];
                kind = space->special == sco::ScoSpecial::Carpark ? 1 : 2;
                if (space->special == sco::ScoSpecial::Busstop) parked_stops[o.id] = {o.position.x, o.position.y, o.position.z};
                if (kind == 2) continue;
                const int r = parked_place(o, at, *space);
                if (r == 2) {
                    if (!finish()) break;
                    continue;
                }
                settle(o.id, r);
                if (r == 0) parked_none.emplace(o.id, parked_pose(o, *space));
                if (over()) break;
            }
        }
        // far ones come down (and a space far away is looked at again when the view comes back)
        if (parked_retry.size() > 4096) parked_retry.clear();
        if (parked_unread.size() > 20000) parked_unread.clear();
        if (parked_kind.size() > 400000) {
            parked_kind.clear();
            parked_stops.clear();
        }
        // the [LOD] band by distance (a car at 50 m is a few pixels of detail; the far band is ~1/20 the triangles)
        const bool lod_now = now - parked_lod_t > 0.2;
        if (lod_now) parked_lod_t = now;
        for (auto& [id, pc] : parked_cars) {
            if (!lod_now) break;
            if (spent() > 2.5) { // (the rest in the next picture: those done are only looked at)
                parked_lod_t = now - 0.2;
                break;
            }
            const float dx = pc.x - ex, dy = pc.y - ey;
            bool has_far = false;
            for (const int l : pc.lod) has_far |= l == 1;
            const int want = (has_far && dx * dx + dy * dy > pc.far_at * pc.far_at) ? 1 : 0;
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
                    if (spent() > 2.5) { // (after a jump of the view: the rest in the next picture)
                        parked_prune_t = now - 1.0;
                        break;
                    }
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
