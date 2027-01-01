    // ---------------------------------------------------------------------------------------------------------------
    // The driven bus's volume wheels (openOMSI rigid/volume.rs through oo_vehicle.h): the ground its physics thread
    // asks, the setup of each wheel kept per bus in <OMSI>/.feditor/ruedas (no file of the game is touched), what the
    // drawn wheels are like (wheel_detect), the tyres pressed flat where they stand and the wheels drawn over the view.
    // ---------------------------------------------------------------------------------------------------------------
    struct BusWheelsPrefs {
        bool read = false;
        bool on = true;     // volume wheels (off: OMSI's own, a line of points under each)
        bool strips = true; // the whole tread in strips over ground read every 4 cm (off: three rows, 12.5 cm)
        bool thread = true; // the physics on a thread of its own, 240 steps a second
        bool deform = true; // the drawn tyres pressed in where they stand
        bool tyre_sound = true, tyre_pbr = true; // (mod_tyre_sound.inc.cpp)
        int tyre_volume = 60;                    // %
        bool leaves = true;                      // (mod_bus_brush.inc.cpp)
        int leaves_volume = 70;                  // %
    };
    BusWheelsPrefs bus_wprefs;
    const auto bus_wheels_dir = [&]() { return cfg.omsi_root / ".feditor" / "ruedas"; };
    auto bus_wprefs_read = [&]() {
        if (bus_wprefs.read) return;
        bus_wprefs.read = true;
        std::ifstream f(bus_wheels_dir() / "general.cfg");
        for (std::string l; std::getline(f, l);) {
            const auto eq = l.find('=');
            if (eq == std::string::npos) continue;
            const bool v = std::atoi(l.c_str() + eq + 1) != 0;
            const std::string k = l.substr(0, eq);
            if (k == "volumen") bus_wprefs.on = v;
            else if (k == "franjas") bus_wprefs.strips = v;
            else if (k == "hilo") bus_wprefs.thread = v;
            else if (k == "deformar") bus_wprefs.deform = v;
            else if (k == "sonido_gomas") bus_wprefs.tyre_sound = v;
            else if (k == "sonido_material") bus_wprefs.tyre_pbr = v;
            else if (k == "hojas") bus_wprefs.leaves = v;
            else if (k == "volumen_hojas") bus_wprefs.leaves_volume = std::clamp(std::atoi(l.c_str() + eq + 1), 0, 100);
            else if (k == "volumen_gomas") bus_wprefs.tyre_volume = std::clamp(std::atoi(l.c_str() + eq + 1), 0, 100);
        }
    };
    auto bus_wprefs_write = [&]() {
        std::error_code ec;
        std::filesystem::create_directories(bus_wheels_dir(), ec);
        std::ofstream f(bus_wheels_dir() / "general.cfg", std::ios::trunc);
        f << "volumen=" << (bus_wprefs.on ? 1 : 0) << "\nfranjas=" << (bus_wprefs.strips ? 1 : 0) << "\nhilo=" << (bus_wprefs.thread ? 1 : 0) << "\ndeformar=" << (bus_wprefs.deform ? 1 : 0)
          << "\nsonido_gomas=" << (bus_wprefs.tyre_sound ? 1 : 0) << "\nsonido_material=" << (bus_wprefs.tyre_pbr ? 1 : 0)
          << "\nhojas=" << (bus_wprefs.leaves ? 1 : 0) << "\nvolumen_hojas=" << bus_wprefs.leaves_volume
          << "\nvolumen_gomas=" << bus_wprefs.tyre_volume << "\n";
    };

    // --- the ground for the physics thread: a copy of what lies round the bus, never changed once handed over -------
    struct BusGroundScene {
        struct Road {
            map::SplineInst sp;
            std::shared_ptr<const spline::SplineDefinition> def;
            float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
            std::vector<std::array<float, 2>> holes; // across it, where its [terrainholeprofile]s take the terrain away
        };
        using Terrain = std::array<float, 81>; // 8 m x 8 m, a height each metre
        std::vector<Road> roads;
        std::vector<SurfaceInst> surfaces;
        std::unordered_map<std::int64_t, std::shared_ptr<const Terrain>> terrain;
    };
    struct BusGroundShared {
        std::mutex m;
        std::shared_ptr<const BusGroundScene> next;
        std::atomic<std::uint32_t> version{0};
        // the physics thread's own
        std::shared_ptr<const BusGroundScene> cur;
        std::uint32_t seen = 0;
        GroundMemory last; // the ground it was last on
        // the main thread's: what the scene was made from
        std::shared_ptr<const BusGroundScene> made;
        float x = 1e30f, y = 1e30f;
        std::uint32_t surf_gen = 0;
        std::uint32_t cand_gen = ~0u;
        std::uint64_t fields = 0;
        std::unordered_set<std::int32_t> road_ids;
    };
    constexpr float kSceneReach = 44.f, kSceneStep = 6.f, kSceneNear = 30.f, kTerCell = 8.f;
    // The faces at (ex, ey) on the copy, called from the physics thread: the highest at or under top (1) and the lowest one
    // over it (2). The rules are openOMSI's (world_data/ground.rs probe_tile). Whatever hung up to 2.8 m over the road used
    // to count as its ground: under each overhead wire with a height profile of its own the bus was thrown onto it.
    static const auto bus_scene_probe = [](const BusGroundScene& s, float ex, float ey, float top, float& below, float& above) -> int {
        constexpr float kCell = 8.f; // (kTerCell)
        const int gx = static_cast<int>(std::floor(ex / kCell)), gy = static_cast<int>(std::floor(ey / kCell));
        const auto it = s.terrain.find((static_cast<std::int64_t>(gx) << 32) ^ static_cast<std::uint32_t>(gy));
        if (it == s.terrain.end()) return -1; // (out of the copy: asked again when it has moved on)
        const auto& h = *it->second;
        const float fx = std::clamp(ex - gx * kCell, 0.f, kCell), fy = std::clamp(ey - gy * kCell, 0.f, kCell);
        const int ix = (std::min)(static_cast<int>(fx), 7), iy = (std::min)(static_cast<int>(fy), 7);
        const float tx = fx - ix, ty = fy - iy;
        const auto at = [&](int x, int y) { return h[static_cast<std::size_t>(y * 9 + x)]; };
        // (its tile is not there yet: what is known of the roads counts, the earth under them does not)
        const bool earth = (std::min)({at(ix, iy), at(ix + 1, iy), at(ix, iy + 1), at(ix + 1, iy + 1)}) > -1.e8f;
        const float terrain = !earth ? -1.e9f : (at(ix, iy) * (1.f - tx) + at(ix + 1, iy) * tx) * (1.f - ty) + (at(ix, iy + 1) * (1.f - tx) + at(ix + 1, iy + 1) * tx) * ty;
        struct Faces {
            float z[96];
            int n = 0;
            void add(float v) {
                if (n < 96) z[n++] = v;
            }
            float under(float lim) const {
                float r = -1.e9f;
                for (int k = 0; k < n; ++k)
                    if (z[k] <= lim && z[k] > r) r = z[k];
                return r;
            }
            float over(float lim) const {
                float r = 1.e9f;
                for (int k = 0; k < n; ++k)
                    if (z[k] > lim && z[k] < r) r = z[k];
                return r;
            }
        } in, out; // (out: the few cm a road is stretched past its ends, only where no other one is)
        float wall = -1.e9f; // the highest top of a wall
        bool cut = false;    // the terrain is taken away here: it is not seen, and no bump
        for (const auto& r : s.roads)
            if (ex >= r.x0 && ex <= r.x1 && ey >= r.y0 && ey <= r.y1)
                spline::road_faces(r.sp, *r.def, ex, ey, terrain, true, [&](float z, bool inside, int kind) {
                    if (kind == spline::kRoadWallTop) {
                        wall = (std::max)(wall, z);
                        return;
                    }
                    if (kind == spline::kRoadDrawnOnly && z > top) return; // (stood on, but nothing to be put up onto)
                    (inside ? in : out).add(z);
                    if (!inside || z > top || cut || r.holes.empty()) return;
                    float along = 0.f, lat = 0.f;
                    if (spline::world_xy_to_spline_local(r.sp, ex, ey, along, lat))
                        for (const auto& h : r.holes) cut = cut || (lat >= h[0] && lat <= h[1]);
                });
        for (const auto& si : s.surfaces)
            if (std::fabs(ex - si.x) <= si.shape->reach + 0.5f && std::fabs(ey - si.y) <= si.shape->reach + 0.5f)
                surface_inst_faces(si, ex, ey, [&](float z) {
                    in.add(z);
                    cut = cut || (si.hole && z <= top);
                });
        float z = in.under(top);
        // (or that one is far below and a road ends here: the wedge between two pieces of a bend, no pit)
        const float end = out.under(top);
        if (z < -1.e8f || (end - z > 0.5f && end - terrain > 0.5f)) z = end;
        // what is painted on the road (lines, arrows laid as surfaces or roads of their own) is no step: the face under it
        for (int k = 0; k < 4 && z > -1.e8f; ++k) {
            const float z2 = in.under(z - 0.0005f);
            if (z2 < -1.e8f || z - z2 >= 0.02f) break;
            z = z2;
        }
        const bool road = z > -1.e8f;
        if (road) {
            // the terrain's coarse grid coming through the asphalt is no bump; well over it, it is the ground
            const float sunk = terrain <= top && !cut ? terrain - z : 0.f;
            if (sunk >= 0.3f) {
                z = terrain;
            } else if (sunk > 0.1f) {
                const float t = (sunk - 0.1f) / 0.2f;
                z += sunk * t * t * (3.f - 2.f * t);
            }
        } else if (!earth) {
            return -1;
        } else if (terrain <= top) {
            z = terrain;
        }
        float up = in.over(top); // (what is stretched is never a step)
        if (!road && terrain > top) up = (std::min)(up, terrain);
        if (z > -1.e8f && wall > z + 0.3f) up = (std::min)(up, wall);
        below = z;
        above = up;
        return (z > -1.e8f ? 1 : 0) | (up < 1.e8f ? 2 : 0);
    };
    static const OoSharedGroundFn bus_shared_ground = +[](void* user, double x, double y, double top, double* out_below, double* out_above) -> int32_t {
        auto& sh = *static_cast<BusGroundShared*>(user);
        const auto v = sh.version.load(std::memory_order_acquire);
        if (v != sh.seen || !sh.cur) {
            std::lock_guard<std::mutex> lk(sh.m);
            sh.cur = sh.next;
            sh.seen = v;
        }
        if (!sh.cur) return 0;
        float below = 0.f, above = 0.f;
        const int found = bus_scene_probe(*sh.cur, static_cast<float>(x), static_cast<float>(y), static_cast<float>(top), below, above);
        if (found < 0) { // (no ground known here yet is no void: as high as the last there was)
            const auto z = sh.last.nearest(x, y, top);
            if (!z) return 0;
            *out_below = *z;
            return 1;
        }
        if (found & 1) sh.last.note(x, y, below);
        *out_below = below;
        *out_above = above;
        return found;
    };
    // Every frame before the bus's step: the copy made anew when the bus has moved on or the ground changed, and only
    // then. everything: the heights round the bus are known to be other ones.
    auto bus_scene_refresh = [&](OmsiBusInst& b, bool everything) {
        if (!b.oo || !(b.vol || b.car_works) || !b.ground_mt) return;
        if (stream_lists_job) return; // (see ground_blind: the copy there is reaches on for 40 m)
        auto& sh = *static_cast<BusGroundShared*>(b.ground_mt.get());
        const bool first = !sh.made;
        refresh_bus_cands(b.x, b.y); // (the lists may have changed since: a road not found where it was is missing from the copy)
        std::uint64_t fields = 1469598103934665603ull;
        for (const auto& tf : terrain_fields)
            for (const std::int64_t v : {static_cast<std::int64_t>(std::lround(tf.rel_x)), static_cast<std::int64_t>(std::lround(tf.rel_y)),
                                         static_cast<std::int64_t>(tf.heights.size())})
                fields = (fields ^ static_cast<std::uint64_t>(v)) * 1099511628211ull;
        const bool fields_new = sh.fields != fields; // (not how many: one goes, another comes)
        if (!everything && !first && !fields_new && std::fabs(b.x - sh.x) < kSceneStep && std::fabs(b.y - sh.y) < kSceneStep &&
            sh.surf_gen == surface_gen && sh.cand_gen == bus_cand_gen)
            return;
        const auto t0 = std::chrono::steady_clock::now();
        auto s = std::make_shared<BusGroundScene>();
        bool changed = everything || first;
        const auto touches = [&](float x0, float y0, float x1, float y1, float reach) {
            return x1 > b.x - reach && x0 < b.x + reach && y1 > b.y - reach && y0 < b.y + reach;
        };
        // the terrain: only the squares that are new (or all, when tiles came)
        const int x0 = static_cast<int>(std::floor((b.x - kSceneReach) / kTerCell)), x1 = static_cast<int>(std::floor((b.x + kSceneReach) / kTerCell));
        const int y0 = static_cast<int>(std::floor((b.y - kSceneReach) / kTerCell)), y1 = static_cast<int>(std::floor((b.y + kSceneReach) / kTerCell));
        s->terrain.reserve(static_cast<std::size_t>((x1 - x0 + 1) * (y1 - y0 + 1)));
        for (int gy = y0; gy <= y1; ++gy)
            for (int gx = x0; gx <= x1; ++gx) {
                const std::int64_t key = surf_cell_key(gx, gy);
                std::shared_ptr<const BusGroundScene::Terrain> old;
                if (sh.made)
                    if (const auto it = sh.made->terrain.find(key); it != sh.made->terrain.end()) old = it->second;
                if (old && !everything && !fields_new) {
                    s->terrain.emplace(key, std::move(old));
                    continue;
                }
                auto t = std::make_shared<BusGroundScene::Terrain>();
                for (int j = 0; j < 9; ++j)
                    for (int i = 0; i < 9; ++i) {
                        // (not the next tile's edge, where its own is not there yet: that is another height)
                        const float tx = gx * kTerCell + static_cast<float>(i), ty = gy * kTerCell + static_cast<float>(j);
                        const auto h = sample_terrain_containing_xy(tx, ty);
                        (*t)[static_cast<std::size_t>(j * 9 + i)] = h ? *h : terrain_fields.empty() ? sample_terrain_editor_xy(tx, ty) : -1.e9f;
                    }
                if (old && *old != *t && touches(gx * kTerCell, gy * kTerCell, (gx + 1) * kTerCell, (gy + 1) * kTerCell, kSceneNear)) changed = true;
                s->terrain.emplace(key, std::move(t));
            }
        // the roads
        std::unordered_set<std::int32_t> ids;
        ids.reserve(bus_spl_cands.size());
        float lift = -1.e9f; // a road that came in over the bus, which stands on the terrain under it
        for (const auto& c : bus_spl_cands) {
            if (c.idx >= edit_splines.size() || edit_splines[c.idx].id != c.id) continue;
            const auto& sp = edit_splines[c.idx];
            const bool known = sh.road_ids.count(c.id) != 0;
            ids.insert(c.id);
            if (std::fabs(sp.position.x - b.x) > kSceneReach + sp.length + 15.f || std::fabs(sp.position.y - b.y) > kSceneReach + sp.length + 15.f) continue;
            BusGroundScene::Road r;
            float half = spline::road_half_width(*c.def);
            half += spline::road_skew_reach(sp, half);
            r.x0 = r.y0 = 1e30f;
            r.x1 = r.y1 = -1e30f;
            const int n = (std::max)(1, static_cast<int>(std::ceil(sp.length / 5.f)));
            for (int k = 0; k <= n; ++k) {
                const auto p = spline::evaluate_spline(sp, sp.length * static_cast<float>(k) / static_cast<float>(n));
                r.x0 = (std::min)(r.x0, p.x), r.x1 = (std::max)(r.x1, p.x);
                r.y0 = (std::min)(r.y0, p.y), r.y1 = (std::max)(r.y1, p.y);
            }
            const float m = half + 1.6f; // (its shoulder, a bend between two of these points)
            r.x0 -= m, r.y0 -= m, r.x1 += m, r.y1 += m;
            if (!touches(r.x0, r.y0, r.x1, r.y1, kSceneReach)) continue;
            if (!known && touches(r.x0, r.y0, r.x1, r.y1, kSceneNear)) changed = true;
            if (!known && !first && !b.waiting_stream && !c.def->paths.empty() && b.x >= r.x0 && b.x <= r.x1 && b.y >= r.y0 && b.y <= r.y1)
                spline_faces(sp, *c.def, b.x, b.y, 1.e9f, [&](float z, bool inside) {
                    if (inside && z > b.z + 0.45f && z < b.z + 2.2f) lift = (std::max)(lift, z);
                });
            r.sp = sp;
            r.sp.path_rules.clear();
            r.def = c.def;
            if (sp.terrain_align != 0)
                for (const auto& ring : spline::effective_terrain_hole_profiles(*c.def)) {
                    std::array<float, 2> h{1.e9f, -1.e9f};
                    for (const auto& p : ring) h = {(std::min)(h[0], p.x), (std::max)(h[1], p.x)};
                    if (h[1] > h[0]) r.holes.push_back(h);
                }
            s->roads.push_back(std::move(r));
        }
        // the [surface] objects
        for (const auto& si : bus_surfaces) {
            const float r = si.shape->reach + 0.5f;
            if (!touches(si.x - r, si.y - r, si.x + r, si.y + r, kSceneReach)) continue;
            s->surfaces.push_back(si);
            if (first || b.waiting_stream || si.shape->reach < 4.f || !touches(si.x - r, si.y - r, si.x + r, si.y + r, 0.f)) continue;
            // (a crossing that came in over the bus, as a road does)
            if (std::any_of(sh.made->surfaces.begin(), sh.made->surfaces.end(), [&](const SurfaceInst& o) { return o.x == si.x && o.y == si.y && o.z == si.z; })) continue;
            surface_inst_faces(si, b.x, b.y, [&](float z) {
                if (z > b.z + 0.45f && z < b.z + 2.2f) lift = (std::max)(lift, z);
            });
        }
        if (sh.surf_gen != surface_gen && !changed) {
            changed = surface_full_gen > sh.surf_gen;
            for (const auto& r : surface_dirty) changed = changed || (r.gen > sh.surf_gen && touches(r.x0, r.y0, r.x1, r.y1, kSceneNear));
        }
        sh.x = b.x;
        sh.y = b.y;
        sh.surf_gen = surface_gen;
        sh.cand_gen = bus_cand_gen;
        sh.fields = fields;
        sh.road_ids = std::move(ids);
        sh.made = s;
        {
            std::lock_guard<std::mutex> lk(sh.m);
            sh.next = std::move(s);
        }
        sh.version.fetch_add(1, std::memory_order_release);
        if (changed) oo_ground_changed(b.oo);
        if (lift > -1.e8f) {
            log::info("bus wheels: the road came in " + std::to_string(lift - b.z) + " m over the bus: put on it");
            b.ground_cache.clear(); // (the heights from before it was there)
            oo_teleport(b.oo, b.pos_x, b.pos_y, lift, b.heading_deg);
        }
        const float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (first || ms > 4.f)
            log::info("bus wheels: ground copy for the physics thread, " + std::to_string(sh.made->roads.size()) + " roads, " +
                      std::to_string(sh.made->surfaces.size()) + " surfaces, " + std::to_string(ms) + " ms");
    };

    // --- each bus's own setup --------------------------------------------------------------------------------------
    static const OoWheelSetup kWheelStock{0.f, 0.f, 0.f, -2.f, 0.f, 0.f, 0.f, 0.09f, 0.11f, 1.f, 1.f, 0.15f, 120.f, 120.f, 1.f};
    static_assert(sizeof(OoWheelSetup) == 60 && sizeof(OoWheelState) == 168); // (as wheels.rs has them)
    // The travel is a real low-floor bus's: 9 cm up and 11 down in front, 10 and 10 behind (as WheelSetup::of_axle).
    static const auto bus_wheel_stock = [](std::vector<OoWheelSetup>& all, std::size_t n) {
        all.assign(n, kWheelStock);
        for (std::size_t i = 2; i < n; ++i) all[i].up = all[i].down = 0.10f;
    };
    auto bus_wheels_file = [&](const OmsiBusInst& b) {
        const std::filesystem::path p = omsi::is_valid_utf8(b.bus_file) ? std::filesystem::path(omsi::utf8_to_wide(b.bus_file)) : std::filesystem::path(b.bus_file);
        std::wstring stem = p.stem().wstring();
        if (const auto at = stem.find(L"~feditor_tmp"); at != std::wstring::npos) stem.resize(at); // (the bus editor's copy of it)
        return bus_wheels_dir() / (p.parent_path().filename().wstring() + L"__" + stem + L".cfg");
    };
    auto bus_wheels_load = [&](OmsiBusInst& b) {
        std::ifstream f(bus_wheels_file(b));
        b.wset_own = false;
        for (std::string l; std::getline(f, l);) {
            if (l.rfind("rueda ", 0) != 0) continue;
            const char* p = l.c_str() + 6;
            char* e = nullptr;
            const long i = std::strtol(p, &e, 10);
            if (e == p || i < 0 || i >= static_cast<long>(b.wset.size())) continue;
            float v[15];
            int n = 0;
            for (p = e; n < 15; ++n, p = e) {
                v[n] = std::strtof(p, &e);
                if (e == p) break;
            }
            if (n < 15) continue;
            std::memcpy(&b.wset[static_cast<std::size_t>(i)], v, sizeof(v));
            b.wset_own = true;
        }
        return b.wset_own;
    };
    auto bus_wheels_save = [&](OmsiBusInst& b) -> bool {
        std::error_code ec;
        std::filesystem::create_directories(bus_wheels_dir(), ec);
        std::ofstream f(bus_wheels_file(b), std::ios::trunc);
        if (!f) return false;
        f << "# Feditor: ruedas del bus (metros; 0 = del archivo del bus)\n"
             "# rueda n: radio disco ancho separacion dx dy dz arriba abajo dureza amortiguacion barra psi psi_nominal adherencia\n";
        for (std::size_t i = 0; i < b.wset.size(); ++i) {
            float v[15];
            std::memcpy(v, &b.wset[i], sizeof(v));
            f << "rueda " << i;
            for (const float x : v) {
                char t[32];
                std::snprintf(t, sizeof(t), " %.5f", static_cast<double>(x));
                f << t;
            }
            f << "\n";
        }
        f.flush();
        if (!f) return false;
        b.wset_own = true;
        b.wset_dirty = false;
        log::info("bus wheels: setup saved to " + omsi::path_text(bus_wheels_file(b)));
        return true;
    };
    // what openOMSI does not have yet of it (every frame: a slider of the settings moves the travel of all; the rear
    // axles have a cm more. With that switch off: a real bus's travel, its springs always end somewhere)
    auto bus_wheels_sync = [&](OmsiBusInst& b) {
        if (!b.oo || !b.vol) return;
        const auto& g = panel.imgui_state().gfx;
        for (std::size_t i = 0; i < b.wset.size() && i < b.wsent.size(); ++i) {
            OoWheelSetup s = b.wset[i];
            if (!b.wset_own && g.bus_susp_limit) s.up = std::clamp(g.bus_susp_cm * 0.01f + (i >= 2 ? 0.01f : 0.f), 0.02f, 0.30f);
            if (std::memcmp(&s, &b.wsent[i], sizeof(s)) == 0) continue;
            oo_wheel_setup_set(b.oo, static_cast<int32_t>(i), &s);
            b.wsent[i] = s;
        }
    };
    std::vector<OoWheelSetup> bus_wheels_carry; // a setup not saved yet, over the bus being put up again where it stands
    // volume wheels on or off, and where the body is stepped, as the switches say
    auto bus_wheels_switch = [&](OmsiBusInst& b) {
        if (!b.oo) return;
        const int n = oo_volume_wheels(b.oo, bus_wprefs.on ? 1 : 0);
        b.vol = n > 0;
        oo_wheel_strips(b.oo, b.vol && bus_wprefs.strips ? 1 : 0);
        if (b.vol) {
            const bool sized = b.wset.size() == static_cast<std::size_t>(n);
            if (!sized) bus_wheel_stock(b.wset, static_cast<std::size_t>(n));
            b.wsent.assign(static_cast<std::size_t>(n), OoWheelSetup{}); // (all zero: nothing sent yet)
            if (!sized) bus_wheels_load(b);
            bus_wheels_sync(b);
            b.susp_off = 0.f;
        }
        oo_set_physics_thread(b.oo, b.vol && bus_wprefs.thread ? 1 : 0);
    };

    // --- what the drawn wheels are like -----------------------------------------------------------------------------
    // "Wheel_Rotation_1_R" -> 3 (axle * 2 + right), -1: the mesh is no wheel
    static const auto bus_wheel_of = [](const omsi::model_cfg::ModelCfgMeshEntry& m) -> int {
        for (const auto& l : m.animations)
            for (const auto& a : l.bindings) {
                std::string v = a.var_name;
                for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (v.rfind("wheel_rotation_", 0) != 0) continue;
                char* e = nullptr;
                const long ax = std::strtol(v.c_str() + 15, &e, 10);
                if (e == v.c_str() + 15 || *e != '_' || ax < 0 || ax > 7) continue;
                return static_cast<int>(ax) * 2 + (e[1] == 'r' ? 1 : 0);
            }
        return -1;
    };
    // a wheel's mesh goes up like a [smoothskin] one: its vertices can be moved (the tyre pressed flat)
    auto bus_upload_mesh = [&](const o3d::MappedO3D& mapped, const omsi::model_cfg::ModelCfgMeshEntry& mesh) -> bool {
        if (mesh.smooth_skin || bus_wheel_of(mesh) < 0) return renderer.append_o3d(mapped, &mesh);
        auto copy = mesh;
        copy.smooth_skin = true;
        copy.finer_tyre = true; // (a stock tyre has 20 corners: bent over a kerb it showed them)
        return renderer.append_o3d(mapped, &copy);
    };
    // the front section's wheel meshes, with their vertices as they were put up
    auto bus_wheels_find = [&](OmsiBusInst& b) {
        b.wheel_mesh.clear();
        const auto* lod = omsi::model_cfg::primary_lod(b.model);
        if (!lod || !b.oo) return;
        for (std::size_t mi = 0; mi < lod->meshes.size() && mi < b.oo_mesh.size() && mi < b.chunks.size(); ++mi) {
            const int w = bus_wheel_of(lod->meshes[mi]);
            if (w < 0 || b.oo_mesh[mi] < 0 || b.chunks[mi] == kNoChunk || lod->meshes[mi].mesh_file.empty()) continue;
            OmsiBusInst::WheelMesh m;
            m.wheel = w;
            m.oi = b.oo_mesh[mi];
            m.chunk = b.chunks[mi];
            m.inside_only = lod->meshes[mi].viewpoint == 2;
            m.file = b.model.cfg_path.parent_path() / lod->meshes[mi].mesh_file;
            const auto mapped = o3d::load_mapped_shared(m.file);
            if (!mapped || !mapped->valid()) continue;
            // (as it was put up, in its smaller faces; the file's own vertices come first in it)
            if (const auto* up = renderer.chunk_skin_base(m.chunk)) m.base = *up;
            else o3d::prepare_o3d_mesh_vertices_for_gpu(mapped->mesh(), m.base);
            if (!m.base.empty()) b.wheel_mesh.push_back(std::move(m));
        }
    };
    struct WheelDetectJob {
        std::atomic<bool> done{false};
        struct One {
            std::vector<omsi::vehicle::WheelMeshPart> parts;
            std::vector<omsi::vehicle::WheelTexture> tex;
            std::vector<std::filesystem::path> tex_of; // the mesh each texture is named in
            omsi::vehicle::WheelShape shape;
        };
        std::vector<One> wheels;
    };
    // mesh k of the bus -> the wheel's frame (x along the axle, y ahead, z up, from the hub), row vectors
    auto bus_wheel_frame = [&](const OmsiBusInst& b, const OmsiBusInst::WheelMesh& m, const OoWheelState& st, XMMATRIX& out) -> bool {
        float m16[16];
        if (!oo_mesh_world(b.oo, m.oi, m16)) return false;
        XMFLOAT4X4 w{};
        std::memcpy(&w, m16, sizeof(w));
        w._41 = static_cast<float>(static_cast<double>(w._41) - st.hub[0]);
        w._42 = static_cast<float>(static_cast<double>(w._42) - st.hub[1]);
        w._43 = static_cast<float>(static_cast<double>(w._43) - st.hub[2]);
        const XMVECTOR r = XMVectorSet(st.right[0], st.right[1], st.right[2], 0.f), f = XMVectorSet(st.fwd[0], st.fwd[1], st.fwd[2], 0.f);
        XMMATRIX axes(r, f, XMVector3Cross(r, f), XMVectorSet(0.f, 0.f, 0.f, 1.f)); // wheel -> world
        out = XMLoadFloat4x4(&w) * XMMatrixTranspose(axes);
        return true;
    };
    auto bus_wheels_detect = [&](OmsiBusInst& b) {
        if (!b.oo || !b.vol || b.wheel_mesh.empty()) return;
        auto job = std::make_shared<WheelDetectJob>();
        job->wheels.resize(b.wset.size());
        for (const auto& m : b.wheel_mesh) {
            OoWheelState st{};
            XMMATRIX to{};
            if (m.wheel >= static_cast<int>(job->wheels.size()) || !oo_wheel_state(b.oo, m.wheel, &st) || !bus_wheel_frame(b, m, st, to)) continue;
            const auto mapped = o3d::load_mapped_shared(m.file);
            if (!mapped || !mapped->valid()) continue;
            auto& one = job->wheels[static_cast<std::size_t>(m.wheel)];
            omsi::vehicle::WheelMeshPart p;
            p.pos.reserve(m.base.size() * 3);
            p.uv.reserve(m.base.size() * 2);
            for (const auto& v : m.base) {
                XMFLOAT3 q{};
                XMStoreFloat3(&q, XMVector3TransformCoord(XMVectorSet(v.position[0], v.position[1], v.position[2], 1.f), to));
                p.pos.insert(p.pos.end(), {q.x, q.y, q.z});
                p.uv.insert(p.uv.end(), {v.uv[0], v.uv[1]});
            }
            const int tex0 = static_cast<int>(one.tex.size());
            const auto mats = mapped->mesh().parse_materials();
            for (const auto& mt : mats) {
                omsi::vehicle::WheelTexture t;
                t.name = mt.texture;
                one.tex.push_back(std::move(t));
                one.tex_of.push_back(m.file);
            }
            const auto add = [&](const auto& tris) {
                for (const auto& t : tris) {
                    p.tri.insert(p.tri.end(), {static_cast<std::uint32_t>(t.i0), static_cast<std::uint32_t>(t.i1), static_cast<std::uint32_t>(t.i2)});
                    p.tex.push_back(t.material < mats.size() ? tex0 + static_cast<int>(t.material) : -1);
                }
            };
            if (mapped->mesh().long_triangle_indices) add(mapped->mesh().triangle_u32_span());
            else add(mapped->mesh().triangle_u16_span());
            one.parts.push_back(std::move(p));
        }
        b.wheel_job = job;
        omsi::JobSystem::global().submit([job, root = cfg.omsi_root] {
            try {
                std::unordered_map<std::string, std::pair<std::shared_ptr<gfx::dx12::CpuRgbaImage>, int>> read; // (the wheels share theirs)
                for (auto& w : job->wheels) {
                    for (std::size_t i = 0; i < w.tex.size(); ++i) {
                        auto& t = w.tex[i];
                        if (t.name.empty()) continue;
                        auto [it, fresh] = read.try_emplace(t.name);
                        if (fresh)
                            if (const auto p = gfx::dx12::resolve_texture_path_day(w.tex_of[i], t.name, root))
                                if (auto img = gfx::dx12::load_image_cpu_rgba(*p)) it->second.first = std::make_shared<gfx::dx12::CpuRgbaImage>(std::move(*img));
                        if (!it->second.first) continue;
                        t.width = it->second.first->width;
                        t.height = it->second.first->height;
                        t.rgba = it->second.first->rgba;
                    }
                    w.shape = omsi::vehicle::detect_wheel(w.parts, w.tex);
                    w.tex.clear();
                    w.parts.clear();
                }
            } catch (...) {
            }
            job->done.store(true, std::memory_order_release);
        }, omsi::JobSystem::Priority::Low);
    };
    // its answer, once it is there. Disc, width and twin of the drawn wheel count from then on where the user set
    // nothing (the bus stands as high as before: the hub's height at rest stays).
    auto bus_wheels_detected = [&](OmsiBusInst& b) {
        if (!b.wheel_job) return;
        auto job = std::static_pointer_cast<WheelDetectJob>(b.wheel_job);
        if (!job->done.load(std::memory_order_acquire)) return;
        b.wheel_job.reset();
        b.wheel_shape.clear();
        std::string t;
        for (std::size_t i = 0; i < job->wheels.size(); ++i) {
            const auto& s = job->wheels[i].shape;
            b.wheel_shape.push_back(s);
            if (!s.ok) continue;
            if (!b.wset_own && i < b.wset.size()) {
                if (s.rim_sure > 0.2f) b.wset[i].rim = s.rim;
                if (s.width < 0.45f) {
                    b.wset[i].width = s.width;
                    b.wset[i].gap = s.gap;
                }
                // (off the axle's widths, up to 28 cm on the buses there are: the tyre would meet a kerb before or
                // after the drawn one does)
                if (std::fabs(s.centre[0]) > 0.002f && std::fabs(s.centre[0]) < 0.35f) b.wset[i].dx += s.centre[0];
            }
            char l[160];
            std::snprintf(l, sizeof(l), " | %zu: r %.3f disc %.3f (%.0f%%) width %.3f gap %.3f at %.3f %.3f %.3f tilt %.1f", i, s.radius, s.rim,
                          s.rim_sure * 100.f, s.width, s.gap, s.centre[0], s.centre[1], s.centre[2], s.tilt_deg);
            t += l;
        }
        log::info("bus wheels: from the meshes" + (t.empty() ? std::string(" nothing found") : t));
    };

    // once, when the bus is put on the map
    auto bus_wheels_start = [&](OmsiBusInst& b) {
        if (!b.oo) return;
        bus_wprefs_read();
        auto sh = std::make_shared<BusGroundShared>();
        b.ground_mt = sh; // (goes after oo_despawn has ended the thread that asks it)
        oo_set_shared_ground(b.oo, bus_shared_ground, sh.get());
        car_works_start(b);
        bus_wheels_switch(b);
        if (b.vol && bus_wheels_carry.size() == b.wset.size()) {
            b.wset = bus_wheels_carry;
            b.wset_own = b.wset_dirty = true;
            bus_wheels_sync(b);
        }
        bus_wheels_carry.clear();
        bus_wheels_find(b);
        bus_wheels_detect(b);
        log::info("bus wheels: " + std::string(b.vol ? "volume" : "OMSI's") + ", " + std::to_string(b.wset.size()) + " wheels, " +
                  std::to_string(b.wheel_mesh.size()) + " meshes" + (b.wset_own ? ", own setup" : "") + (b.vol && bus_wprefs.thread ? ", physics on its thread" : ""));
    };

    // The tyres pressed flat where they stand, by what the physics has them pressed in (so by their load and pressure):
    // the rubber near the ground widened to the tyre's unloaded size, then the whole flank from the rim to the tread
    // folded into the room the ground leaves, and pushed out by 0.4 of what it lost in height (a 275/70 R22.5 on its
    // rated load: 29 mm lower, 11 mm wider a side); a kerb's edge bites into the tread, and one beside it presses the
    // flank in (oo_wheel_bend). The disc is never touched. Only seen from close by.
    auto bus_wheels_deform = [&](OmsiBusInst& b) {
        if (!b.oo || b.wheel_mesh.empty()) return;
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const bool wanted = b.vol && bus_wprefs.deform && b.susp_off == 0.f && std::hypot(ex - b.x, ey - b.y) < 25.f && std::fabs(bus_var(b, "Velocity", 0.f)) < 70.f &&
                            !(bus_drive_active && &b == omsi_bus.get() && (bus_cam_mode == 1 || bus_cam_mode == 3));
        for (auto& m : b.wheel_mesh) {
            if (m.inside_only) continue;
            OoWheelState st{};
            float side[8]{};
            bool flat = wanted && oo_wheel_state(b.oo, m.wheel, &st);
            if (flat) (void)oo_wheel_flank(b.oo, m.wheel, side);
            XMMATRIX to{};
            flat = flat && bus_wheel_frame(b, m, st, to);
            if (!flat && !m.flat) continue; // (as it was put up)
            if (flat) { // (standing still: as it is shown already)
                XMFLOAT4X4 t{};
                XMStoreFloat4x4(&t, to);
                float key[22];
                std::memcpy(key, &t, sizeof(t));
                for (int k = 0; k < 3; ++k) key[16 + k] = st.normal[k];
                key[19] = st.flat;
                key[20] = st.stand + st.rim * 8.f + st.width * 64.f;
                key[21] = side[0];
                bool same = m.flat;
                for (int k = 0; same && k < 22; ++k) same = std::fabs(key[k] - m.key[k]) < 2e-4f;
                if (same) continue;
                std::memcpy(m.key, key, sizeof(key));
            }
            m.now.resize(m.base.size() * 6);
            for (std::size_t i = 0; i < m.base.size(); ++i) {
                const auto& v = m.base[i];
                float* q = &m.now[i * 6];
                q[0] = v.position[0], q[1] = v.position[1], q[2] = v.position[2];
                q[3] = v.normal[0], q[4] = v.normal[1], q[5] = v.normal[2];
            }
            m.flat = flat;
            if (flat) {
                // (the shape is the physics' own: what it lays the tread over, the kerb its flank is against)
                XMVECTOR det{};
                const XMMATRIX back = XMMatrixInverse(&det, to);
                const auto* shape = static_cast<std::size_t>(m.wheel) < b.wheel_shape.size() && b.wheel_shape[static_cast<std::size_t>(m.wheel)].ok
                                        ? &b.wheel_shape[static_cast<std::size_t>(m.wheel)] : nullptr;
                static std::vector<XMFLOAT3> was, is, round;
                static std::vector<std::uint32_t> of;
                was.resize(m.base.size());
                for (std::size_t i = 0; i < m.base.size(); ++i) {
                    const auto& v = m.base[i];
                    XMStoreFloat3(&was[i], XMVector3TransformCoord(XMVectorSet(v.position[0], v.position[1], v.position[2], 1.f), to));
                }
                is = was;
                const float drawn = shape ? shape->radius : st.stand;
                if (oo_wheel_bend(b.oo, m.wheel, drawn, &is[0].x, is.size())) {
                    // which way it looks now: two points 4 mm beside it on the tyre, bent as it was (the light went on
                    // falling as on a round tyre)
                    of.clear();
                    round.clear();
                    for (std::size_t i = 0; i < is.size(); ++i) {
                        if (std::fabs(is[i].x - was[i].x) + std::fabs(is[i].y - was[i].y) + std::fabs(is[i].z - was[i].z) < 1e-3f) continue;
                        const auto& v = m.base[i];
                        const XMVECTOR n = XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(v.normal[0], v.normal[1], v.normal[2], 0.f), to));
                        const XMVECTOR a = std::fabs(XMVectorGetX(n)) < 0.8f ? XMVectorSet(1.f, 0.f, 0.f, 0.f) : XMVectorSet(0.f, 1.f, 0.f, 0.f);
                        const XMVECTOR u = XMVector3Normalize(XMVector3Cross(a, n)), w = XMVector3Cross(n, u), p = XMLoadFloat3(&was[i]);
                        of.push_back(static_cast<std::uint32_t>(i));
                        round.resize(round.size() + 2);
                        XMStoreFloat3(&round[round.size() - 2], XMVectorAdd(p, XMVectorScale(u, 0.004f)));
                        XMStoreFloat3(&round[round.size() - 1], XMVectorAdd(p, XMVectorScale(w, 0.004f)));
                    }
                    if (!round.empty()) (void)oo_wheel_bend(b.oo, m.wheel, drawn, &round[0].x, round.size());
                    for (std::size_t k = 0; k < of.size(); ++k) {
                        const XMVECTOR p = XMLoadFloat3(&is[of[k]]);
                        const XMVECTOR n = XMVector3Cross(XMVectorSubtract(XMLoadFloat3(&round[k * 2]), p), XMVectorSubtract(XMLoadFloat3(&round[k * 2 + 1]), p));
                        if (XMVectorGetX(XMVector3LengthSq(n)) < 1e-14f) continue;
                        XMFLOAT3 o{};
                        XMStoreFloat3(&o, XMVector3Normalize(XMVector3TransformNormal(n, back)));
                        float* q = &m.now[of[k] * 6];
                        q[3] = o.x, q[4] = o.y, q[5] = o.z;
                    }
                    for (std::size_t i = 0; i < is.size(); ++i) {
                        if (std::memcmp(&is[i], &was[i], sizeof(XMFLOAT3)) == 0) continue;
                        XMFLOAT3 o{};
                        XMStoreFloat3(&o, XMVector3TransformCoord(XMLoadFloat3(&is[i]), back));
                        float* q = &m.now[i * 6];
                        q[0] = o.x, q[1] = o.y, q[2] = o.z;
                    }
                }
            }
            (void)renderer.update_chunk_skin(m.chunk, m.now.data(), static_cast<std::uint32_t>(m.base.size()));
        }
    };

    // One wheel over the picture: the rubber's and the disc's circles at both flanks, the points it stands on (the
    // bigger and redder, the more load), what the ground pushes, and its figures. faces: its mesh too, rubber and disc
    // in their colours.
    auto bus_wheel_mark = [&](OmsiBusInst& b, int i, bool faces) {
        OoWheelState st{};
        if (!b.oo || !oo_wheel_state(b.oo, i, &st)) return;
        int iw = 1, ih = 1;
        glfwGetFramebufferSize(window, &iw, &ih);
        const float fw = static_cast<float>((std::max)(iw, 1)), fh = static_cast<float>((std::max)(ih, 1));
        float wvp[16]{};
        camera.build_world_view_proj(fw / fh, wvp);
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float kx = vp->Size.x / fw, ky = vp->Size.y / fh;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const auto proj = [&](const XMFLOAT3& p, ImVec2& out) {
            float sx = 0.f, sy = 0.f;
            if (!world_xy_to_screen(p.x, p.y, p.z, fw, fh, wvp, sx, sy)) return false;
            out = ImVec2(vp->Pos.x + sx * kx, vp->Pos.y + sy * ky);
            return true;
        };
        const float up[3] = {st.right[1] * st.fwd[2] - st.right[2] * st.fwd[1], st.right[2] * st.fwd[0] - st.right[0] * st.fwd[2],
                             st.right[0] * st.fwd[1] - st.right[1] * st.fwd[0]};
        const auto at = [&](float x, float y, float z) { // the wheel's frame -> world
            XMFLOAT3 o{};
            o.x = static_cast<float>(st.hub[0]) + x * st.right[0] + y * st.fwd[0] + z * up[0];
            o.y = static_cast<float>(st.hub[1]) + x * st.right[1] + y * st.fwd[1] + z * up[1];
            o.z = static_cast<float>(st.hub[2]) + x * st.right[2] + y * st.fwd[2] + z * up[2];
            return o;
        };
        constexpr ImU32 kRubber = IM_COL32(255, 150, 50, 235), kDisc = IM_COL32(80, 200, 255, 235);
        if (faces) {
            const omsi::vehicle::WheelShape* shape = static_cast<std::size_t>(i) < b.wheel_shape.size() && b.wheel_shape[static_cast<std::size_t>(i)].ok
                                                         ? &b.wheel_shape[static_cast<std::size_t>(i)] : nullptr;
            // (face by face as it was read while the disc is where it was found; moved by hand, by the radius)
            const bool as_read = shape && std::fabs(shape->rim - st.rim) < 0.002f;
            std::size_t part = 0;
            const ImDrawListFlags draw_was = dl->Flags;
            dl->Flags &= ~ImDrawListFlags_AntiAliasedFill; // (thousands of faces side by side)
            const bool room = (ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasVtxOffset) != 0; // (else 64k corners at most)
            for (const auto& m : b.wheel_mesh) {
                if (m.wheel != i) continue;
                const std::size_t pi = part++;
                XMMATRIX to{};
                const auto mapped = o3d::load_mapped_shared(m.file);
                if (!mapped || !mapped->valid() || !bus_wheel_frame(b, m, st, to)) continue;
                std::vector<XMFLOAT3> q(m.base.size());
                std::vector<ImVec2> s(m.base.size());
                std::vector<char> ok(m.base.size());
                for (std::size_t v = 0; v < m.base.size(); ++v) {
                    XMStoreFloat3(&q[v], XMVector3TransformCoord(XMVectorSet(m.base[v].position[0], m.base[v].position[1], m.base[v].position[2], 1.f), to));
                    ok[v] = proj(at(q[v].x, q[v].y, q[v].z), s[v]) ? 1 : 0;
                }
                float ex = 0.f, ey = 0.f, ez = 0.f;
                camera.eye_position(ex, ey, ez);
                const float dx = ex - static_cast<float>(st.hub[0]), dy = ey - static_cast<float>(st.hub[1]), dz = ez - static_cast<float>(st.hub[2]);
                const float side = dx * st.right[0] + dy * st.right[1] + dz * st.right[2]; // the flank that is seen
                std::size_t f = 0;
                const auto tri = [&](std::uint32_t a, std::uint32_t c, std::uint32_t d) {
                    const std::size_t fi = f++;
                    if (!room && dl->VtxBuffer.Size > 50000) return;
                    if (a >= q.size() || c >= q.size() || d >= q.size() || !ok[a] || !ok[c] || !ok[d]) return;
                    const float nx = (q[c].y - q[a].y) * (q[d].z - q[a].z) - (q[c].z - q[a].z) * (q[d].y - q[a].y);
                    const float mx = (q[a].x + q[c].x + q[d].x) / 3.f, r = (std::hypot(q[a].y, q[a].z) + std::hypot(q[c].y, q[c].z) + std::hypot(q[d].y, q[d].z)) / 3.f;
                    if (r < 0.93f * st.stand && (std::fabs(nx) < 1e-9f || mx * side < 0.f)) return; // (the flank away from the eye)
                    const bool rubber = as_read && pi < shape->rubber.size() && fi < shape->rubber[pi].size() ? shape->rubber[pi][fi] != 0 : r > st.rim;
                    dl->AddTriangleFilled(s[a], s[c], s[d], rubber ? IM_COL32(255, 140, 40, 70) : IM_COL32(60, 180, 255, 70));
                };
                if (mapped->mesh().long_triangle_indices)
                    for (const auto& t : mapped->mesh().triangle_u32_span()) tri(t.i0, t.i1, t.i2);
                else
                    for (const auto& t : mapped->mesh().triangle_u16_span()) tri(t.i0, t.i1, t.i2);
            }
            dl->Flags = draw_was;
        }
        const auto ring = [&](float r, float x, ImU32 col, float th, float lift = 0.f) {
            constexpr int kN = 36;
            ImVec2 was{};
            bool had = false;
            for (int k = 0; k <= kN; ++k) {
                const float a = 6.2831853f * static_cast<float>(k) / kN;
                ImVec2 p;
                const bool has = proj(at(x, std::sin(a) * r, std::cos(a) * r + lift), p);
                if (had && has) dl->AddLine(was, p, col, th);
                was = p;
                had = has;
            }
        };
        const float mid = st.gap >= 0.f ? 0.5f * (st.width + st.gap) : 0.f, half = 0.5f * st.width;
        for (const float s : {-1.f, 1.f}) {
            ring(st.radius, s * (mid + half), kRubber, 2.f);
            ring(st.rim, s * (mid + half), kDisc, 2.f);
            if (st.gap >= 0.f) ring(st.radius, s * (mid - half), kRubber, 1.2f);
        }
        if (faces) { // where the stops hold it
            ring(st.radius, mid + half, IM_COL32(255, 90, 70, 150), 1.f, st.up - st.travel);
            ring(st.radius, mid + half, IM_COL32(150, 150, 255, 150), 1.f, -st.down - st.travel);
        }
        // the points it touches the ground at
        static std::vector<float> dots;
        dots.resize(4 * 68);
        const std::size_t n = oo_wheel_dots(b.oo, i, dots.data(), dots.size());
        for (std::size_t k = 0; k < n; ++k) {
            const float* d = &dots[k * 4];
            ImVec2 p;
            if (!proj(XMFLOAT3(static_cast<float>(st.hub[0]) + d[0], static_cast<float>(st.hub[1]) + d[1], static_cast<float>(st.hub[2]) + d[2]), p)) continue;
            const float u = std::clamp(d[3] / (std::max)(st.rest_load, 1.f) * 12.f, 0.f, 1.f);
            dl->AddCircleFilled(p, 2.f + 4.f * u, IM_COL32(static_cast<int>(90 + 165 * u), static_cast<int>(235 - 175 * u), 70, 230));
        }
        const float share = st.load / (std::max)(st.rest_load, 1.f);
        if (st.on_ground) {
            const float len = 0.6f * (std::min)(share, 3.f);
            const XMFLOAT3 p0(static_cast<float>(st.point[0]), static_cast<float>(st.point[1]), static_cast<float>(st.point[2]));
            const XMFLOAT3 p1(p0.x + st.normal[0] * len, p0.y + st.normal[1] * len, p0.z + st.normal[2] * len);
            ImVec2 a, e;
            if (proj(p0, a) && proj(p1, e)) dl->AddLine(a, e, IM_COL32(120, 255, 130, 240), 3.f);
        }
        ImVec2 tp;
        if (proj(at(0.f, 0.f, st.radius + 0.12f), tp)) {
            char t[128];
            std::snprintf(t, sizeof(t), "%.1f kN  %.0f mm  %+.1f cm", st.load / 1000.f, st.flat * 1000.f, st.travel * 100.f);
            const ImVec2 ts = ImGui::CalcTextSize(t);
            const float over = (std::max)(st.travel / (std::max)(st.up, 0.01f), -st.travel / (std::max)(st.down, 0.01f));
            dl->AddRectFilled(ImVec2(tp.x - ts.x * 0.5f - 4.f, tp.y - ts.y - 3.f), ImVec2(tp.x + ts.x * 0.5f + 4.f, tp.y + 1.f), IM_COL32(0, 0, 0, 170), 4.f);
            dl->AddText(ImVec2(tp.x - ts.x * 0.5f, tp.y - ts.y - 1.f), over > 0.85f ? IM_COL32(255, 120, 90, 255) : IM_COL32(235, 240, 245, 255), t);
        }
    };
    int bus_wheel_sel = 0;        // the wheel in the panel (axle * 2 + right)
    int bus_wheel_scope = 1;      // what a change goes to: 0 it, 1 its axle, 2 all
    bool bus_wheel_faces = false; // its rubber and disc in colours
    bus_wheels_draw_vol = [&](OmsiBusInst& b) {
        for (int i = 0; i < static_cast<int>(b.wset.size()); ++i) bus_wheel_mark(b, i, false);
    };

    // The pressures alone, in the buses' window: all at once, one by one, and kept for this bus by themselves.
    auto bus_psi_panel = [&](OmsiBusInst& b) {
        using omsi::ui::i18n::tr_lit;
        if (!b.oo) return;
        bus_wprefs_read();
        const int n = static_cast<int>(b.wset.size());
        if (!b.vol || n == 0) {
            if (bus_wprefs.on) {
                ImGui::TextDisabled("%s", tr_lit("Este vehículo no admite ruedas con volumen."));
            } else if (ImGui::Button(tr_lit("Prender las ruedas con volumen"))) { // (without them there is no pressure)
                bus_wprefs.on = true;
                bus_wprefs_write();
                bus_wheels_switch(b);
            }
            return;
        }
        ImGui::PushID("psi");
        static bool s_only_psi = false; // (nothing else unsaved in the bus editor: these are saved when let go)
        bool done = false;
        const auto put = [&](int i, float v) {
            if (!b.wset_own)
                for (int k = 0; k < n; ++k) b.wset[static_cast<std::size_t>(k)].up = b.wsent[static_cast<std::size_t>(k)].up;
            if (!b.wset_dirty) s_only_psi = true;
            b.wset_own = b.wset_dirty = true;
            b.wset[static_cast<std::size_t>(i)].psi = v;
        };
        float all = 0.f;
        for (const auto& w : b.wset) all += w.psi / static_cast<float>(n);
        ImGui::SetNextItemWidth(220.f);
        if (ImGui::SliderFloat(tr_lit("Todas"), &all, 10.f, 180.f, "%.0f psi", ImGuiSliderFlags_AlwaysClamp))
            for (int i = 0; i < n; ++i) put(i, all);
        done |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Normal"))) {
            for (int i = 0; i < n; ++i) put(i, b.wset[static_cast<std::size_t>(i)].psi_nominal);
            done = true;
        }
        for (int i = 0; i < n; ++i) {
            OoWheelState st{};
            if (!oo_wheel_state(b.oo, i, &st)) continue;
            ImGui::PushID(i);
            if (st.side) ImGui::SameLine(235.f);
            char t[64];
            std::snprintf(t, sizeof(t), "%s %d %s", tr_lit("Eje"), st.axle, st.side ? tr_lit("der") : tr_lit("izq"));
            float v = b.wset[static_cast<std::size_t>(i)].psi;
            ImGui::SetNextItemWidth(130.f);
            if (ImGui::SliderFloat(t, &v, 10.f, 180.f, "%.0f psi", ImGuiSliderFlags_AlwaysClamp)) put(i, v);
            done |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::PopID();
        }
        if (done && s_only_psi) (void)bus_wheels_save(b);
        if (done) s_only_psi = false;
        ImGui::TextDisabled("%s", tr_lit("Queda guardado para este bus. Baja: la goma se aplasta y rueda pesada. Alta: más dura."));
        ImGui::PopID();
    };

    // The wheels' part of the bus editor: per wheel, per axle or for all.
#include "mod_tyre_sound.inc.cpp"

    auto bus_wheels_panel = [&](OmsiBusInst& b) {
        using omsi::ui::i18n::tr_lit;
        if (!b.oo) return;
        bus_wprefs_read();
        ImGui::PushID("ruedas3d");
        bool sw = ImGui::Checkbox(tr_lit("Ruedas con volumen (goma, disco y presión)"), &bus_wprefs.on);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Cada rueda toca el suelo con todo su cilindro: sube cordones, lomos y pozos redondeado. "
                                           "Sin esto: un punto por rueda, como OMSI."));
        if (!bus_wprefs.on) ImGui::BeginDisabled();
        sw = ImGui::Checkbox(tr_lit("Contacto con toda la banda de la goma"), &bus_wprefs.strips) || sw;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Franjas a todo el ancho y el suelo leído cada 4 cm: una junta más angosta que la goma casi no se siente "
                                           "y un pozo golpea a cualquier velocidad. Sin esto: como en la versión 1.35."));
        sw = ImGui::Checkbox(tr_lit("Física en su propio hilo"), &bus_wprefs.thread) || sw;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("240 pasos por segundo aunque bajen los fps; la imagen los interpola."));
        if (ImGui::Checkbox(tr_lit("Goma aplastada contra el suelo"), &bus_wprefs.deform)) bus_wprefs_write();
        if (!bus_wprefs.on) ImGui::EndDisabled();
        if (sw) {
            bus_wprefs_write();
            bus_wheels_switch(b);
        }
        const int n = static_cast<int>(b.wset.size());
        if (!b.vol || n == 0) {
            if (bus_wprefs.on) ImGui::TextDisabled("%s", tr_lit("Este vehículo no admite ruedas con volumen."));
            ImGui::PopID();
            return;
        }
        bus_tyre_sound_options();
        if (const float us = oo_physics_cost(b.oo); us > 0.f) ImGui::TextDisabled(tr_lit("Física: %.0f us por paso"), us);
        bus_wheel_sel = std::clamp(bus_wheel_sel, 0, n - 1);
        // every wheel: its load and where it is between its stops; a click picks it
        for (int i = 0; i < n; ++i) {
            OoWheelState st{};
            if (!oo_wheel_state(b.oo, i, &st)) continue;
            ImGui::PushID(i);
            char t[96];
            std::snprintf(t, sizeof(t), "%s %d %s", tr_lit("Eje"), st.axle, st.side ? tr_lit("der") : tr_lit("izq"));
            if (ImGui::RadioButton(t, bus_wheel_sel == i)) bus_wheel_sel = i;
            ImGui::SameLine(110.f);
            if (st.on_ground) std::snprintf(t, sizeof(t), "%.1f kN  %+.1f cm  -%.0f mm", st.load / 1000.f, st.travel * 100.f, st.flat * 1000.f);
            else std::snprintf(t, sizeof(t), "%s  %+.1f cm", tr_lit("en el aire"), st.travel * 100.f);
            float temp = 0.f;
            if (bus_wprefs.tyre_sound && oo_tyre_state(b.oo, i, &temp, nullptr))
                std::snprintf(t + std::strlen(t), sizeof(t) - std::strlen(t), "  %.0f \xC2\xB0" "C", temp);
            ImGui::ProgressBar(std::clamp((st.travel + st.down) / (std::max)(st.up + st.down, 0.01f), 0.f, 1.f), ImVec2(-1.f, 0.f), t);
            ImGui::PopID();
        }
        ImGui::TextDisabled("%s", tr_lit("Barra: 0 % colgada en su tope, 100 % contra el tope de arriba."));
        ImGui::Checkbox(tr_lit("Ver goma y disco en 3D"), &bus_wheel_faces);
        ImGui::TextUnformatted(tr_lit("Ajustar"));
        ImGui::SameLine();
        ImGui::RadioButton(tr_lit("la rueda"), &bus_wheel_scope, 0);
        ImGui::SameLine();
        ImGui::RadioButton(tr_lit("el eje"), &bus_wheel_scope, 1);
        ImGui::SameLine();
        ImGui::RadioButton(tr_lit("todas"), &bus_wheel_scope, 2);

        OoWheelState st{};
        if (!oo_wheel_state(b.oo, bus_wheel_sel, &st)) {
            ImGui::PopID();
            return;
        }
        // one changed value to every wheel it is meant for (mirrored: the other side's offset across)
        const auto put = [&](float OoWheelSetup::*field, float v, bool mirrored = false) {
            if (!b.wset_own) // (from here on the travel is its own, not the slider's of all buses)
                for (int i = 0; i < n; ++i) b.wset[static_cast<std::size_t>(i)].up = b.wsent[static_cast<std::size_t>(i)].up;
            b.wset_own = b.wset_dirty = true;
            for (int i = 0; i < n; ++i) {
                if (bus_wheel_scope == 0 ? i != bus_wheel_sel : bus_wheel_scope == 1 ? i / 2 != bus_wheel_sel / 2 : false) continue;
                b.wset[static_cast<std::size_t>(i)].*field = mirrored && (i & 1) != (bus_wheel_sel & 1) ? -v : v;
            }
        };
        const OoWheelSetup s = b.wset[static_cast<std::size_t>(bus_wheel_sel)];
        // a size in cm; own: its value now where the setup leaves it to the bus's file
        const auto size_cm = [&](const char* label, float OoWheelSetup::*field, float now, float lo, float hi) {
            float cm = (s.*field > 0.f ? s.*field : now) * 100.f;
            if (ImGui::DragFloat(label, &cm, 0.1f, lo, hi, "%.1f cm", ImGuiSliderFlags_AlwaysClamp)) put(field, cm * 0.01f);
            if (s.*field > 0.f && ImGui::BeginPopupContextItem(label)) {
                if (ImGui::MenuItem(tr_lit("Como en el archivo del bus"))) put(field, 0.f);
                ImGui::EndPopup();
            }
        };
        ImGui::SeparatorText(tr_lit("Neumático"));
        size_cm(tr_lit("Radio de la goma"), &OoWheelSetup::radius, st.radius, 20.f, 90.f);
        size_cm(tr_lit("Radio del disco"), &OoWheelSetup::rim, st.rim, 10.f, (std::max)(st.radius * 100.f - 3.f, 12.f));
        size_cm(tr_lit("Ancho de la goma"), &OoWheelSetup::width, st.width, 10.f, 60.f);
        bool twin = st.gap >= 0.f;
        if (ImGui::Checkbox(tr_lit("Ruedas gemelas"), &twin)) put(&OoWheelSetup::gap, twin ? 0.03f : -1.f);
        if (twin) {
            float cm = st.gap * 100.f;
            if (ImGui::DragFloat(tr_lit("Separación entre gemelas"), &cm, 0.1f, 0.f, 30.f, "%.1f cm", ImGuiSliderFlags_AlwaysClamp))
                put(&OoWheelSetup::gap, (std::max)(cm, 0.f) * 0.01f);
        }
        float v = s.psi;
        if (ImGui::SliderFloat(tr_lit("Presión"), &v, 10.f, 180.f, "%.0f psi", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::psi, v);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Baja: la goma se aplasta, se ensancha abajo y rueda pesada. Muy baja: queda en la llanta. Alta: casi no se deforma y es más dura."));
        if (twin) ImGui::TextDisabled("%s", tr_lit("Es la presión de cada goma: las gemelas no la suman, se reparten la carga."));
        if (st.on_ground) {
            const float side = (std::max)(st.radius - st.rim, 0.01f);
            ImGui::TextDisabled(tr_lit("La goma se aplasta %.0f de %.0f mm%s"), st.flat * 1000.f, side * 1000.f, st.flat > 0.8f * side ? tr_lit(": está en la llanta") : "");
        }
        v = s.psi_nominal;
        if (ImGui::DragFloat(tr_lit("Presión normal"), &v, 0.5f, 30.f, 180.f, "%.0f psi", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::psi_nominal, v);
        v = s.grip * 100.f;
        if (ImGui::SliderFloat(tr_lit("Agarre"), &v, 20.f, 200.f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::grip, v * 0.01f);
        ImGui::SeparatorText(tr_lit("Suspensión"));
        v = (b.wset_own ? s.up : st.up) * 100.f;
        if (ImGui::SliderFloat(tr_lit("Recorrido hacia arriba"), &v, 2.f, 25.f, "%.1f cm", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::up, v * 0.01f);
        v = s.down * 100.f;
        if (ImGui::SliderFloat(tr_lit("Recorrido hacia abajo"), &v, 2.f, 25.f, "%.1f cm", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::down, v * 0.01f);
        v = s.stiffness * 100.f;
        if (ImGui::SliderFloat(tr_lit("Dureza"), &v, 30.f, 300.f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::stiffness, v * 0.01f);
        v = s.damping * 100.f;
        if (ImGui::SliderFloat(tr_lit("Amortiguación"), &v, 20.f, 300.f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::damping, v * 0.01f);
        v = s.bar * 100.f;
        if (ImGui::SliderFloat(tr_lit("Barra estabilizadora"), &v, 0.f, 100.f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) put(&OoWheelSetup::bar, v * 0.01f);
        ImGui::SeparatorText(tr_lit("Posición"));
        const auto off_cm = [&](const char* label, float OoWheelSetup::*field, bool mirrored) {
            float cm = s.*field * 100.f;
            if (ImGui::DragFloat(label, &cm, 0.1f, -50.f, 50.f, "%+.1f cm", ImGuiSliderFlags_AlwaysClamp)) put(field, cm * 0.01f, mirrored);
        };
        off_cm(tr_lit("A la derecha"), &OoWheelSetup::dx, true);
        off_cm(tr_lit("Hacia adelante"), &OoWheelSetup::dy, false);
        off_cm(tr_lit("Hacia arriba"), &OoWheelSetup::dz, false);

        ImGui::SeparatorText(tr_lit("Detectado en el modelo"));
        const omsi::vehicle::WheelShape* shape = static_cast<std::size_t>(bus_wheel_sel) < b.wheel_shape.size() ? &b.wheel_shape[static_cast<std::size_t>(bus_wheel_sel)] : nullptr;
        if (b.wheel_job) {
            ImGui::TextDisabled("%s", tr_lit("Mirando las ruedas del modelo..."));
        } else if (shape && shape->ok) {
            ImGui::Text(tr_lit("Radio %.1f cm, disco %.1f cm, ancho %.1f cm%s"), shape->radius * 100.f, shape->rim * 100.f, shape->width * 100.f,
                        shape->gap >= 0.f ? tr_lit(", gemelas") : "");
            if (shape->rim_sure <= 0.2f)
                ImGui::TextDisabled("%s", tr_lit("La textura no separa la goma del disco: medida usual, corregila si hace falta."));
            const float off = std::hypot(shape->centre[1], shape->centre[2]);
            if (off > 0.01f) ImGui::TextDisabled(tr_lit("La malla está a %.1f cm del eje que dice el archivo."), off * 100.f);
        } else {
            ImGui::TextDisabled("%s", tr_lit("No se encontró la malla de esta rueda (Wheel_Rotation)."));
        }
        if (ImGui::Button(tr_lit("Detectar de nuevo"))) bus_wheels_detect(b);
        ImGui::SameLine();
        if (!shape || !shape->ok) ImGui::BeginDisabled();
        if (ImGui::Button(tr_lit("Usar lo detectado"))) {
            for (int i = 0; i < n; ++i) {
                if (bus_wheel_scope == 0 ? i != bus_wheel_sel : bus_wheel_scope == 1 ? i / 2 != bus_wheel_sel / 2 : false) continue;
                if (static_cast<std::size_t>(i) >= b.wheel_shape.size() || !b.wheel_shape[static_cast<std::size_t>(i)].ok) continue;
                const auto& q = b.wheel_shape[static_cast<std::size_t>(i)];
                auto& w = b.wset[static_cast<std::size_t>(i)];
                if (!b.wset_own) w.up = b.wsent[static_cast<std::size_t>(i)].up;
                w.rim = q.rim;
                w.width = q.width;
                w.gap = q.gap;
                w.radius = 0.f; // (the hub as high as the bus's file has it)
            }
            if (b.wset_own) b.wset_dirty = true;
        }
        if (!shape || !shape->ok) ImGui::EndDisabled();
        static std::string s_msg;
        static const OmsiBusInst* s_of = nullptr;
        if (s_of != &b) s_msg.clear();
        s_of = &b;
        if (ImGui::Button(tr_lit("Guardar ruedas")))
            s_msg = bus_wheels_save(b) ? tr_lit("Guardado para este bus (carpeta .feditor, sin tocar el juego).") : tr_lit("No se pudo guardar en la carpeta .feditor.");
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("De fábrica"))) {
            std::error_code ec;
            std::filesystem::remove(bus_wheels_file(b), ec);
            bus_wheel_stock(b.wset, static_cast<std::size_t>(n));
            b.wset_own = b.wset_dirty = false;
            bus_wheels_detect(b);
            s_msg = tr_lit("Ruedas como en el archivo del bus.");
        }
        if (b.wset_dirty) ImGui::TextDisabled("%s", tr_lit("Hay cambios sin guardar."));
        else if (!s_msg.empty()) ImGui::TextWrapped("%s", s_msg.c_str());
        ImGui::PopID();
    };
