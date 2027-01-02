    // What else lives in the streets round the view: birds, the dogs of those who walk one, rats at night, the leaves that
    // fall and the litter on the ground (ffi wild/). Who does what is decided there; here: the places
    // of the map they can use, who and what moves near them, and drawing. Every mesh is made once and its copies are kept,
    // so that the renderer draws equal ones together. None of it is saved in the map, nor does anything bump into it.
    //   Switched off: nothing is looked for, nothing is made and nothing runs.
    struct WildOptions {
        bool birds = true;
        int most_birds = 60;
        bool dogs = true;
        int dogs_share = 100; // % of those the place asks for
        bool rats = true;
        bool leaves = true;
        int most_leaves = 60;     // in the air at a time
        int leaves_amount = 100;  // % on the ground
        bool litter = true;
        int litter_amount = 100;  // %
    } wild_opt;
    struct Wild {
        OoWild* sim = nullptr;
        std::string map;
        struct Mesh {
            bool bad = false;
            std::vector<std::size_t> copies;
            std::vector<XMFLOAT4X4> at;
            std::size_t used = 0, shown = 0; // in this picture, in the last one
        };
        std::unordered_map<int, Mesh> meshes;
        std::vector<OoWildThing> out;
        std::vector<OoWildMover> movers;
        std::unordered_map<std::uint64_t, std::array<float, 3>> was; // where each of them was a moment ago, and its speed
        double was_t = 0.0;
        // the places, looked for a part a frame: `next` becomes `places` when the round is done
        std::vector<OoWildPlace> places, next;
        std::vector<std::array<float, 2>> road;  // points of the carriageways near by, and of this round
        std::vector<std::array<float, 2>> road_next;
        std::size_t spl_i = 0, obj_i = 0;
        double scan_t = 0.0, ray_t = 0.0, sent_t = 0.0;
        std::unordered_map<std::int32_t, std::array<float, 4>> tops; // what an object's top is (x y z, 1; 0: nothing to sit on)
        std::vector<std::int32_t> ask;                               // (by id: the one to look at next)
        std::unordered_map<std::string, float> car_tops;             // how high a parked car's roof is
        std::unordered_map<std::wstring, int> what;                  // of an object's file, by its name: 1 a square's, 2 a bin, 3 a low house; of a tree's picture: 4 it keeps its leaves
        int houses = 0, trees = 0;                                   // met in this round: how much of a place to live in it is
        std::unordered_map<std::int64_t, std::pair<float, double>> ground;
        int ground_left = 0;
        double ms = 0.0, ms_max = 0.0, log_t = 0.0;
        int frames = 0;
        ~Wild() {
            if (sim) oo_wild_destroy(sim);
        }
    } wild;
    const auto wild_file = [&]() { return options::editor_ui_prefs_path().parent_path() / "feditor_vida.txt"; };
    {
        std::ifstream f(wild_file());
        std::string line;
        while (std::getline(f, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq);
            const int v = std::atoi(line.c_str() + eq + 1);
            if (key == "pajaros") wild_opt.birds = v != 0;
            else if (key == "pajaros_tope") wild_opt.most_birds = (std::clamp)(v, 5, 150);
            else if (key == "perros") wild_opt.dogs = v != 0;
            else if (key == "perros_cantidad") wild_opt.dogs_share = (std::clamp)(v, 10, 400);
            else if (key == "ratas") wild_opt.rats = v != 0;
            else if (key == "hojas") wild_opt.leaves = v != 0;
            else if (key == "hojas_tope") wild_opt.most_leaves = (std::clamp)(v, 0, 200);
            else if (key == "hojas_suelo") wild_opt.leaves_amount = (std::clamp)(v, 0, 300);
            else if (key == "basura") wild_opt.litter = v != 0;
            else if (key == "basura_cantidad") wild_opt.litter_amount = (std::clamp)(v, 10, 400);
        }
        if (const char* e = std::getenv("FEDITOR_WILD"); e && *e == '0') wild_opt.birds = wild_opt.dogs = wild_opt.rats = wild_opt.leaves = wild_opt.litter = false; // (test: as if it were not there)
    }
    auto wild_clear = [&]() {
        auto& w = wild;
        for (auto& [k, m] : w.meshes)
            for (const auto ch : m.copies) renderer.release_chunk_gpu(ch);
        oo_wild_destroy(w.sim);
        w.sim = nullptr;
        w.meshes.clear(), w.places.clear(), w.next.clear(), w.road.clear(), w.road_next.clear(), w.was.clear(), w.tops.clear(), w.ask.clear(), w.ground.clear();
        w.spl_i = w.obj_i = 0, w.scan_t = 0.0, w.houses = w.trees = 0;
        people.dogs = 0.f;
        people.arms.clear();
    };
    // mesh `k` on the card, hidden
    auto wild_mesh = [&](int k) -> std::size_t {
        std::size_t n[3]{};
        if (!oo_wild_mesh(k, nullptr, nullptr, nullptr, nullptr, n) || n[0] == 0 || n[1] == 0) return kNoChunk;
        std::vector<omsi::o3d::Vertex> v(n[0]);
        static_assert(sizeof(omsi::o3d::Vertex) == 8 * sizeof(float));
        std::vector<std::uint32_t> idx(n[1]);
        std::vector<OoWildPart> parts(n[2]);
        (void)oo_wild_mesh(k, reinterpret_cast<float*>(v.data()), idx.data(), parts.data(), n, nullptr);
        std::vector<omsi::gfx::dx12::ProcMeshSubrange> sub;
        // one picture for all of them (photographs, see NOTICE.md): a mesh is then drawn in one go. Without the file each part
        // has a plain colour.
        static const std::filesystem::path s_picture = []() -> std::filesystem::path {
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::error_code ec;
            for (const auto& d : {std::filesystem::path(exe).parent_path(), std::filesystem::path(OMSI_F4_SOURCE_DIR)})
                if (const auto f = d / "assets" / "wild" / "wild.png"; std::filesystem::exists(f, ec)) return f;
            return {};
        }();
        if (!s_picture.empty() && !parts.empty()) {
            omsi::gfx::dx12::ProcMeshSubrange s;
            s.index_count = static_cast<std::uint32_t>(idx.size()), s.texture_path = s_picture;
            s.alpha_mode = parts.front().holes ? 1 : 0;
            sub.push_back(std::move(s));
            parts.clear();
        }
        for (const auto& p : parts) {
            omsi::gfx::dx12::ProcMeshSubrange s;
            s.index_start = p.first, s.index_count = p.count, s.has_solid = true;
            for (int c = 0; c < 4; ++c) s.solid_rgba[c] = p.rgba[c];
            if (p.count) sub.push_back(std::move(s));
        }
        if (!renderer.append_textured_mesh_merged(v.data(), static_cast<std::uint32_t>(v.size()), idx.data(), static_cast<std::uint32_t>(idx.size()), sub)) return kNoChunk;
        const std::size_t ch = renderer.chunk_count() - 1;
        (void)renderer.make_chunk_person(ch, nullptr, static_cast<std::uint32_t>(v.size())); // (never picked with the mouse)
        renderer.set_chunk_visible(ch, false);
        return ch;
    };
    // The places within reach of the view, some streets and some hundreds of objects a frame.
    auto wild_scan = [&](float ex, float ey, double now) {
        constexpr float kReach = 110.f;
        auto& w = wild;
        if (now < w.scan_t) return;
        const auto near_by = [&](float x, float y, float r) { return std::fabs(x - ex) < r && std::fabs(y - ey) < r; };
        for (std::size_t k = 0; k < 400 && w.spl_i < edit_splines.size(); ++k, ++w.spl_i) {
            const auto& sp = edit_splines[w.spl_i];
            if (sp.length < 1.f || !near_by(sp.position.x, sp.position.y, kReach + sp.length)) continue;
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def) continue;
            // (something all of it high over the street, and narrow: a wire)
            float lo = 1e9f, left = 1e9f, right = -1e9f, hi = -1e9f;
            for (const auto& pr : def->profiles)
                for (const auto& q : pr) lo = (std::min)(lo, q.z), hi = (std::max)(hi, q.z), left = (std::min)(left, q.x), right = (std::max)(right, q.x);
            const bool wire = !def->only_editor && lo < 1e8f && lo > 3.5f && right - left < 1.5f;
            // the carriageway's two edges, where a pavement goes along: things gather by a kerb
            float lo_road = 1e9f, up_road = -1e9f;
            for (const auto& p : def->paths)
                if (p.typ == 0) lo_road = (std::min)(lo_road, p.lateral - p.width * 0.5f), up_road = (std::max)(up_road, p.lateral + p.width * 0.5f);
            for (float a = 1.f; a < sp.length; a += 4.f) {
                const std::int64_t key = (static_cast<std::int64_t>(sp.id) << 20) | (static_cast<std::int64_t>(a) << 4);
                if (wire) {
                    const auto q = spline::evaluate_spline(sp, a, (left + right) * 0.5f, hi);
                    if (near_by(q.x, q.y, kReach)) w.next.push_back({key + 15, 3, q.x, q.y, q.z, q.heading_rad * 57.29578f, 0.f});
                    continue;
                }
                int n = 0;
                for (const auto& p : def->paths) {
                    if (++n > 14 || (p.typ != 0 && p.typ != 1)) continue;
                    // (a walker's way: not all in one line along it)
                    const float side = p.typ == 1 ? p.lateral + (static_cast<float>((static_cast<std::uint32_t>(key + n) * 2654435761u) >> 24) / 255.f - 0.5f) * (std::max)(p.width - 0.8f, 0.f) : p.lateral;
                    const auto q = spline::evaluate_spline(sp, a, side, spline::path_shown_height(*def, p));
                    if (!near_by(q.x, q.y, kReach)) continue;
                    if (p.typ == 0) w.road_next.push_back({q.x, q.y});
                    else w.next.push_back({key + n, 0, q.x, q.y, q.z, q.heading_rad * 57.29578f, 0.f});
                    if (p.typ != 1 || !wild_opt.litter || lo_road > up_road || !near_by(q.x, q.y, 70.f)) continue;
                    const bool left_side = p.lateral < (lo_road + up_road) * 0.5f;
                    if (std::fabs(p.lateral - (left_side ? lo_road : up_road)) > 6.f) continue; // (a green strip between them)
                    const auto k = spline::evaluate_spline(sp, a, left_side ? lo_road - 0.3f : up_road + 0.3f, spline::path_shown_height(*def, p));
                    w.next.push_back({(key + n) | (1ll << 60), 8, k.x, k.y, k.z, k.heading_rad * 57.29578f, 0.f});
                }
            }
        }
        const auto on_road = [&](float x, float y) {
            return std::any_of(w.road.begin(), w.road.end(), [&](const auto& r) { return std::hypot(r[0] - x, r[1] - y) < 4.f; });
        };
        for (std::size_t k = 0; k < 1500 && w.obj_i < edit_objects.size(); ++k, ++w.obj_i) {
            const auto& o = edit_objects[w.obj_i];
            if (!near_by(o.position.x, o.position.y, kReach)) continue;
            const sco::SceneryObject* const sc = sco::peek_sco(o.sco_path);
            if (!sc || editor_deleted_object_ids.count(o.id)) continue;
            if (sc->tree.valid) {
                ++w.trees;
                if (!wild_opt.leaves || !near_by(o.position.x, o.position.y, 75.f)) continue;
                const std::string& pic = !o.tree_texture.empty() ? o.tree_texture : sc->tree.texture;
                const auto [it, fresh] = w.what.try_emplace(o.sco_path.native() + L"|" + text_path(pic).native(), 0);
                if (fresh) {
                    std::string f = path_utf8(o.sco_path.stem()) + " " + pic;
                    for (auto& c : f) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    for (const char* q : {"tann", "fichte", "kiefer", "nadel", "conif", "pine", "pino", "spruce", "fir_", "cypre", "cipres", "zypr", "thuja", "eibe", "palm", "abete", "sapin", "cedar", "zeder", "bush", "busch", "hecke", "hedge", "kahl", "dead", "stump"})
                        if (f.find(q) != f.npos) it->second = 4;
                }
                float high = sc->tree.height, ratio = sc->tree.ratio;
                if (o.obj_type == 4) {
                    if (o.tree_height > 0.01f) high = o.tree_height;
                    if (o.tree_aspect > 0.01f) ratio = o.tree_aspect;
                }
                if (it->second == 0 && high > 3.f)
                    w.next.push_back({static_cast<std::int64_t>(o.id) * 8 + (1ll << 61) + 5, 6, o.position.x, o.position.y, sco::world_height(*sc, o.position.z, sample_terrain_editor_xy(o.position.x, o.position.y)),
                                      (std::clamp)(editor::tree_billboard_width(high, ratio, sc->tree.width, sc->tree.ratio), 1.5f, 16.f), high});
                continue;
            }
            if (sc->only_editor_mesh) continue;
            const auto [it, fresh] = w.what.try_emplace(o.sco_path.native(), 0);
            if (fresh) {
                std::wstring f = o.sco_path.stem().wstring();
                for (auto& c : f) c = static_cast<wchar_t>(std::towlower(c));
                for (const wchar_t* q : {L"bench", L"parkbank", L"sitzbank", L"banco", L"brunnen", L"fountain", L"fuente", L"denkmal", L"statue", L"monument", L"spielplatz", L"playground", L"litfass"})
                    if (f.find(q) != f.npos) it->second = 1;
                for (const wchar_t* q : {L"muell", L"tonne", L"trash", L"dumpster", L"garbage", L"litter", L"dustbin", L"wheelie", L"container", L"contenedor", L"tacho", L"basura", L"abfall", L"papierkorb"})
                    if (f.find(q) != f.npos) it->second = 2;
                if (it->second == 0 && bins_kind_of(o.sco_path) == 10) it->second = 3;
            }
            if (it->second == 3) ++w.houses;
            if (it->second == 2) w.next.push_back({static_cast<std::int64_t>(o.id) * 8 + (1ll << 61) + 3, 5, o.position.x, o.position.y, sco::world_height(*sc, o.position.z, sample_terrain_editor_xy(o.position.x, o.position.y)), o.rotation_deg.x, 0.f});
            if (it->second == 1) {
                const float h = o.rotation_deg.x / 57.29578f, x = o.position.x + std::sin(h) * 2.5f, y = o.position.y + std::cos(h) * 2.5f;
                if (!on_road(x, y)) w.next.push_back({static_cast<std::int64_t>(o.id) * 8 + (1ll << 61), 1, x, y, sco::world_height(*sc, o.position.z, sample_terrain_editor_xy(x, y)), 0.f, 0.f});
            }
            if (const auto t = w.tops.find(o.id); t == w.tops.end()) {
                if (w.ask.size() < 400) w.ask.push_back(o.id), w.tops[o.id] = {};
            } else if (t->second[3] > 0.f && std::fabs(t->second[0] - o.position.x) + std::fabs(t->second[1] - o.position.y) < 90.f) {
                w.next.push_back({static_cast<std::int64_t>(o.id) * 8 + (1ll << 61) + 1, 3, t->second[0], t->second[1], t->second[2], o.rotation_deg.x, 0.f});
            }
        }
        if (w.spl_i < edit_splines.size() || w.obj_i < edit_objects.size()) return;
        for (const auto& q : water_tiles) {
            if (!q.has) continue;
            for (const auto& f : terrain_fields) {
                if (f.grid_x != q.gx || f.grid_y != q.gy) continue;
                for (int k = 0; k < 144; ++k) {
                    const float u = (static_cast<float>(k % 12) + 0.5f) / 12.f, v = (static_cast<float>(k / 12) + 0.5f) / 12.f;
                    const float x = f.rel_x + u * f.size_m, y = f.rel_y + v * f.size_m;
                    const float z = q.h[0] * (1.f - u) * (1.f - v) + q.h[1] * u * (1.f - v) + q.h[2] * (1.f - u) * v + q.h[3] * u * v;
                    if (near_by(x, y, kReach) && z > sample_terrain_editor_xy(x, y) + 0.2f)
                        w.next.push_back(OoWildPlace{(1ll << 62) + (static_cast<std::int64_t>(q.gx & 0xFFFF) << 24) + (static_cast<std::int64_t>(q.gy & 0xFFFF) << 8) + k, 2, x, y, z, 0.f, 0.f});
                }
            }
        }
        for (const auto& [id, b] : bins.all)
            if (near_by(b.at._41, b.at._42, kReach)) w.next.push_back({id * 8 + (1ll << 61) + 4, 5, b.at._41, b.at._42, b.at._43, 0.f, 0.f});
        if (wild_opt.litter)
            for (const auto& [id, p] : parked_stops)
                if (near_by(p[0], p[1], 75.f)) w.next.push_back({static_cast<std::int64_t>(id) * 8 + (1ll << 61) + 6, 7, p[0], p[1], sample_terrain_editor_xy(p[0], p[1]) + p[2], 0.f, 0.f});
        // (one in twenty five in the middle of a city, one in four where there are houses, gardens and trees)
        people.dogs = wild_opt.dogs ? (0.04f + 0.11f * (std::min)(w.houses / 12.f, 1.f) + 0.1f * (std::min)(w.trees / 40.f, 1.f)) * wild_opt.dogs_share * 0.01f : 0.f;
        w.houses = w.trees = 0;
        w.places.swap(w.next), w.road.swap(w.road_next);
        w.next.clear(), w.road_next.clear();
        w.spl_i = w.obj_i = 0;
        w.scan_t = now + 1.5;
        if (w.tops.size() > 6000) w.tops.clear(), w.ask.clear();
    };
    // the top of one object: what a ray from above meets there, if it is this object and high enough to be safe on
    auto wild_top = [&](double now) {
        auto& w = wild;
        if (w.ask.empty() || now - w.ray_t < 0.1) return;
        const std::int32_t id = w.ask.back();
        w.ask.pop_back();
        const auto it = std::find_if(edit_objects.begin(), edit_objects.end(), [&](const auto& o) { return o.id == id; });
        const sco::SceneryObject* const sc = it == edit_objects.end() ? nullptr : sco::peek_sco(it->sco_path);
        if (!sc || (sc->has_boundingbox && sc->bbox_h < 1.8f) || sc->surface) return;
        w.ray_t = now;
        const float h = it->rotation_deg.x / 57.29578f, r = static_cast<float>((static_cast<std::uint32_t>(id) * 2654435761u) >> 24) / 255.f - 0.5f;
        const float ox = sc->has_boundingbox ? sc->bbox_off_x : 0.f, oy = sc->has_boundingbox ? sc->bbox_off_y + r * 0.8f * sc->bbox_l : 0.f;
        const float x = it->position.x + ox * std::cos(h) + oy * std::sin(h), y = it->position.y - ox * std::sin(h) + oy * std::cos(h);
        const float foot = sco::world_height(*sc, it->position.z, sample_terrain_editor_xy(it->position.x, it->position.y));
        const auto z = renderer.pick_surface_hit_z(x, y, foot + 90.f, 0.f, 0.f, -1.f);
        if (z && *z > foot + 1.8f && *z < foot + 60.f) w.tops[id] = {x, y, *z, 1.f};
    };
    auto wild_frame = [&](float dt) {
        auto& w = wild;
        const int what = (wild_opt.birds ? 1 : 0) | (wild_opt.dogs ? 2 : 0) | (wild_opt.rats ? 4 : 0) | (wild_opt.litter ? 8 : 0) | (wild_opt.leaves ? 16 : 0);
        const bool want = what != 0 && !cfg.beamng && !cfg.global.root.empty() && oo_ready();
        const std::string map = want ? path_utf8(cfg.global.root) : std::string();
        if (w.sim && (!want || map != w.map)) wild_clear();
        if (!want) return;
        if (!w.sim) {
            w.sim = oo_wild_create(), w.map = map;
            if (!w.sim) return;
        }
        const double now = glfwGetTime();
        const auto t0 = std::chrono::steady_clock::now();
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        // (from high up none of it would be seen)
        const bool high = ez - sample_terrain_editor_xy(ex, ey) > 140.f;
        if (!high) {
            wild_scan(ex, ey, now);
            wild_top(now);
            if (now - w.sent_t > 0.5) { // (the parked cars come and go: every time anew)
                w.sent_t = now;
                static std::vector<OoWildPlace> s_all;
                s_all = w.places;
                for (const auto& [id, pc] : parked_cars) {
                    if (std::fabs(pc.x - ex) > 110.f || std::fabs(pc.y - ey) > 110.f || pc.chunks.empty()) continue;
                    const auto [it, fresh] = w.car_tops.try_emplace(pc.car_u8, 0.f);
                    if (fresh)
                        if (const auto z = renderer.pick_surface_hit_z(pc.x, pc.y, pc.z + 3.2f, 0.f, 0.f, -1.f)) it->second = *z - pc.z;
                    if (it->second > 0.9f && it->second < 3.f)
                        s_all.push_back({static_cast<std::int64_t>(id) * 8 + (1ll << 61) + 2, 4, pc.x, pc.y, pc.z + it->second, pc.heading, 0.f});
                }
                oo_wild_places(w.sim, s_all.data(), s_all.size());
            }
        }
        // who and what moves near by, ten times a second
        if (dt > 0.f && now - w.was_t > 0.1) {
            const float since = static_cast<float>((std::min)(now - w.was_t, 1.0));
            w.was_t = now;
            w.movers.clear();
            std::unordered_map<std::uint64_t, std::array<float, 3>> is;
            const auto add = [&](std::uint64_t id, float x, float y, float z, float heading, float wide, float lon, int kind) {
                if (std::fabs(x - ex) > 110.f || std::fabs(y - ey) > 110.f) return;
                float v = 0.f;
                if (const auto it = w.was.find(id); it != w.was.end()) v = (std::min)(std::hypot(x - it->second[0], y - it->second[1]) / since, 40.f);
                is[id] = {x, y, v};
                w.movers.push_back({id, x, y, z, heading, wide, lon, v, kind});
            };
            for (std::size_t k = 0; k < people.n && k < people.all.size(); ++k)
                if (const auto& q = people.all[k]; q.bus == 0) add(q.id, q.m[12], q.m[13], q.m[14], std::atan2(q.m[4], q.m[5]) * 57.29578f, 0.3f, 0.3f, 0);
            for (const auto& [id, c] : ai_traffic_cars) {
                if (c.stood.empty()) continue;
                const auto& m = c.stood.front();
                const bool big = !c.parts.empty() && c.parts.front().size() > 4 && c.parts.front().compare(c.parts.front().size() - 4, 4, ".bus") == 0;
                add(id | (1ull << 62), c.px, c.py, c.pz, std::atan2(m._21, m._22) * 57.29578f, big ? 1.3f : 0.95f, big ? 6.f : 2.3f, 1);
            }
            if (omsi_bus) add(1ull << 63, omsi_bus->x, omsi_bus->y, omsi_bus->z, omsi_bus->heading_deg, omsi_bus->doc.bbox_half_x, omsi_bus->doc.bbox_half_y, 1);
            else if (ez - sample_terrain_editor_xy(ex, ey) < 2.5f) add((1ull << 63) + 1, ex, ey, ez - 1.6f, 0.f, 0.3f, 0.3f, 0); // (on foot)
            w.was.swap(is);
        }
        // (a lead is in somebody's hand: where those are in this very picture)
        for (std::size_t k = w.movers.size(); k-- > 0;)
            if (w.movers[k].kind == 2) w.movers.erase(w.movers.begin() + static_cast<std::ptrdiff_t>(k));
        if (wild_opt.dogs)
            for (std::size_t k = 0; k < people.n && k < people.all.size(); ++k)
                if (const auto& q = people.all[k]; q.bus == 0 && (q.prop & 16) != 0) {
                    const auto it = w.was.find(q.id);
                    if (it != w.was.end()) w.movers.push_back({q.id, q.m[12], q.m[13], q.m[14], std::atan2(q.m[4], q.m[5]) * 57.29578f, 0.3f, 0.3f, it->second[2], 2});
                }
        OoWildView v{};
        const auto& st = panel.imgui_state();
        const auto& wp = omsi::sky::weather_preset(st.weather_id);
        const auto wind = omsi::wind::snapshot();
        v.x = ex, v.y = ey, v.z = ez, v.dt = dt, v.hour = st.sim_hour, v.month = st.sim_month;
        v.rain = wp.precip != 0 ? wp.precip_intensity : 0.f;
        v.wind_x = wind.dir_x * wind.strength_ms, v.wind_y = wind.dir_y * wind.strength_ms;
        // (snow covers what lies on the ground)
        const bool snow = std::string_view(omsi::gfx::texture_season_state().season_dir).starts_with("WinterSnow");
        v.what = high ? 0 : snow ? what & 7 : what;
        v.most_birds = wild_opt.most_birds;
        v.most_leaves = wild_opt.most_leaves, v.leaves = wild_opt.leaves_amount * 0.01f;
        v.most_litter = 240, v.litter = wild_opt.litter_amount * 0.01f;
        // the ground in squares of 25 cm, a few new ones a picture
        w.ground_left = 12;
        if (w.ground.size() > 20000) w.ground.clear();
        const std::function<bool(float, float, float, float&)> ground = [&](float x, float y, float z, float& h) {
            const std::int64_t key = (static_cast<std::int64_t>(std::floor(x * 4.f)) << 32) ^ static_cast<std::uint32_t>(static_cast<int>(std::floor(y * 4.f)));
            auto it = w.ground.find(key);
            if (it == w.ground.end() || now - it->second.second > 20.0) {
                if (w.ground_left <= 0) {
                    if (it == w.ground.end()) return false;
                } else {
                    --w.ground_left;
                    it = w.ground.insert_or_assign(key, std::pair{bus_ground(x, y, z + 0.3f, 0.f), now}).first;
                }
            }
            h = it->second.first;
            return true;
        };
        w.out.resize(1024);
        const std::size_t n = oo_wild_frame(
            w.sim, &v, w.movers.data(), w.movers.size(),
            +[](void* user, float x, float y, float z, float* out) -> std::int32_t {
                return (*static_cast<const std::function<bool(float, float, float, float&)>*>(user))(x, y, z, *out) ? 1 : 0;
            },
            const_cast<void*>(static_cast<const void*>(&ground)), w.out.data(), w.out.size());
        people.arms.resize(16);
        people.arms.resize(oo_wild_arms(w.sim, people.arms.data(), people.arms.size()));
        // which of the copies of a mesh shows which of them does not matter
        int make = 3;
        for (auto& [k, m] : w.meshes) m.used = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& q = w.out[i];
            auto& m = w.meshes[q.mesh];
            if (m.bad) continue;
            if (m.used == m.copies.size()) {
                if (m.copies.empty()) {
                    if (make <= 0) continue;
                    --make;
                    const std::size_t ch = wild_mesh(q.mesh);
                    if (ch == kNoChunk) {
                        m.bad = true;
                        continue;
                    }
                    m.copies.push_back(ch);
                } else if (const auto c = renderer.clone_chunk(m.copies.front())) {
                    renderer.set_chunk_visible(*c, false);
                    m.copies.push_back(*c);
                } else {
                    continue;
                }
                m.at.push_back({});
            }
            XMFLOAT4X4 at{};
            std::memcpy(&at, q.m, sizeof(at));
            if (std::memcmp(&at, &m.at[m.used], sizeof(at)) != 0) {
                m.at[m.used] = at;
                renderer.set_chunk_world_matrix(m.copies[m.used], store_world_transposed(XMLoadFloat4x4(&at)).data());
            }
            if (m.used >= m.shown) renderer.set_chunk_visible(m.copies[m.used], true);
            ++m.used;
        }
        for (auto& [k, m] : w.meshes) {
            for (std::size_t c = m.used; c < m.shown && c < m.copies.size(); ++c) renderer.set_chunk_visible(m.copies[c], false);
            m.shown = m.used;
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        w.ms += ms, w.ms_max = (std::max)(w.ms_max, ms), ++w.frames;
        if (now - w.log_t > 10.0) {
            static const bool tell = std::getenv("FEDITOR_WILD_LOG") != nullptr;
            if (tell)
                log::info("PERF wild avg=" + std::to_string(w.ms / w.frames) + " ms max=" + std::to_string(w.ms_max) + " ms shown=" + std::to_string(n) + " places=" + std::to_string(w.places.size()) +
                          " movers=" + std::to_string(w.movers.size()));
            w.ms = w.ms_max = 0.0, w.frames = 0, w.log_t = now;
        }
    };
    auto wild_options = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& o = wild_opt;
        bool done = false;
        const auto tip = [](const char* text) {
            if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) return;
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(380.f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        };
        ImGui::PushID("wild");
        done |= ImGui::Checkbox(i18n::tr_lit("Pájaros"), &o.birds);
        tip(i18n::tr_lit("Palomas en plazas y veredas, gaviotas cerca del agua y pájaros sueltos. Vuelan si alguien se acerca y se posan en techos, paradas, cables y autos estacionados."));
        if (o.birds) {
            ImGui::SetNextItemWidth(260.f);
            ImGui::SliderInt(i18n::tr_lit("Pájaros como máximo"), &o.most_birds, 5, 150, "%d", ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
        }
        done |= ImGui::Checkbox(i18n::tr_lit("Gente que pasea perros"), &o.dogs);
        tip(i18n::tr_lit("Algunos de los que caminan por las veredas llevan un perro con correa. Hay más entre casas y árboles que en el centro. Necesita la gente encendida."));
        if (o.dogs) {
            ImGui::SetNextItemWidth(260.f);
            ImGui::SliderInt(i18n::tr_lit("Cantidad de perros (%)"), &o.dogs_share, 10, 400, "%d", ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
        }
        done |= ImGui::Checkbox(i18n::tr_lit("Ratas de noche"), &o.rats);
        tip(i18n::tr_lit("Muy pocas, cerca de los tachos y contenedores. Se esconden si alguien se acerca."));
        done |= ImGui::Checkbox(i18n::tr_lit("Hojas de los árboles"), &o.leaves);
        tip(i18n::tr_lit("Caen según la época del año y el viento, y quedan debajo de los árboles. En otoño hay muchas; en verano, casi ninguna."));
        if (o.leaves) {
            ImGui::SetNextItemWidth(260.f);
            ImGui::SliderInt(i18n::tr_lit("Hojas en el aire como máximo"), &o.most_leaves, 0, 200, "%d", ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetNextItemWidth(260.f);
            ImGui::SliderInt(i18n::tr_lit("Hojas en el suelo (%)"), &o.leaves_amount, 0, 300, "%d", ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
        }
        done |= ImGui::Checkbox(i18n::tr_lit("Basura en la calle"), &o.litter);
        tip(i18n::tr_lit("Papeles, latas, vasos y bolsas, más cerca de cordones, paradas y tachos. Algunos peatones tiran cosas al piso y otros usan el tacho. No choca con nada y no se guarda en el mapa."));
        if (o.litter) {
            ImGui::SetNextItemWidth(260.f);
            ImGui::SliderInt(i18n::tr_lit("Cantidad de basura (%)"), &o.litter_amount, 10, 400, "%d", ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
        }
        ImGui::PopID();
        if (done) {
            std::ofstream f(wild_file(), std::ios::trunc);
            f << "pajaros=" << (o.birds ? 1 : 0) << "\npajaros_tope=" << o.most_birds << "\nperros=" << (o.dogs ? 1 : 0) << "\nperros_cantidad=" << o.dogs_share << "\nratas=" << (o.rats ? 1 : 0) << "\nhojas=" << (o.leaves ? 1 : 0)
              << "\nhojas_tope=" << o.most_leaves << "\nhojas_suelo=" << o.leaves_amount << "\nbasura=" << (o.litter ? 1 : 0) << "\nbasura_cantidad=" << o.litter_amount << "\n";
        }
    };
    wild_options_ref = [&]() { wild_options(); };
