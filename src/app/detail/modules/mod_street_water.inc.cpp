    // ---------------------------------------------------------------------------------------------------------------
    // The rain's water on the streets. The simulation (ffi street_water.rs) runs on a thread of its own, 30 times a
    // second; here is what it needs from the editor: a copy of the ground round the view that is never changed once handed
    // over, the rain and the wheels that go through it. It gives back pictures the card draws (gfx street_water.cpp) and
    // how deep the driven bus's wheels stand. With the setting off, or no rain and nothing left on the ground, there is no
    // thread and nothing is looked at.
    // ---------------------------------------------------------------------------------------------------------------
    struct StreetWaterRoad {
        map::SplineInst sp;
        std::shared_ptr<const spline::SplineDefinition> def;
        float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
        bool strong = false; // something moves along it: a wire or a fence's top is no street
        bool holes = false;  // it cuts the terrain: what lies over it there is not drawn
        bool dents = false;  // its author marked it with [puddles]
    };
    struct StreetWaterScene {
        using Terrain = std::array<float, 81>; // 8 m x 8 m, a height each metre (not a number: no tile there)
        std::unordered_map<std::uint64_t, std::shared_ptr<const StreetWaterRoad>> roads; // by everything their shape depends on
        std::unordered_map<std::uint64_t, SurfaceInst> surfaces;
        std::unordered_map<std::int64_t, std::shared_ptr<const Terrain>> terrain;
        std::int64_t cx = 0, cy = 0; // the simulation's corner this was made for (cells)
    };
    struct StreetWaterShared {
        std::mutex m;
        std::condition_variable cv;
        bool quit = false;
        std::shared_ptr<const StreetWaterScene> scene;
        std::vector<std::array<float, 4>> dirty; // the ground changed in these
        std::vector<OoWaterWheel> wheels;        // their way since they were last taken
        float rain = 0.f;
        bool flood = false, paused = false;
        bool ref_on = false; // the driven bus, when it is in here: which of two streets over each other is meant
        bool drive = false;  // somebody drives (the bus may be far from here)
        float ref_x = 0.f, ref_y = 0.f, ref_z = 0.f;
        std::shared_ptr<const gfx::dx12::HelloO3dRenderer::StreetWaterPicture> pic;
        std::atomic<bool> done{false};
        std::int32_t n = 256; // (these three never change)
        float cell = 0.4f;
        const char* what = ""; // (for the log)
    };
    static constexpr float kWaterSquare = 8.f; // (of the terrain's copy)
    static const auto street_water_square = [](float x, float y) {
        return (static_cast<std::int64_t>(static_cast<int>(std::floor(x / kWaterSquare))) << 32) ^
               static_cast<std::uint32_t>(static_cast<int>(std::floor(y / kWaterSquare)));
    };

    // --- on the simulation's thread ----------------------------------------------------------------------------------
    static const auto street_water_run = [](const std::shared_ptr<StreetWaterShared>& sh) {
        using Picture = gfx::dx12::HelloO3dRenderer::StreetWaterPicture;
        using clock = std::chrono::steady_clock;
        struct Water {
            OoWater* w = nullptr;
            ~Water() {
                if (w) oo_water_destroy(w);
            }
        } water{oo_water_create(sh->n, sh->cell)};
        if (!water.w) return;
        OoWater* const w = water.w;
        const int n = oo_water_size(w);
        const float cell = sh->cell;
        const std::size_t cells = static_cast<std::size_t>(n) * n;
        const auto ms_since = [](clock::time_point t) { return std::chrono::duration<double, std::milli>(clock::now() - t).count(); };

        // which roads and surfaces reach into each square of the terrain
        struct Square {
            const StreetWaterScene::Terrain* terrain = nullptr;
            std::vector<const StreetWaterRoad*> roads;
            std::vector<const SurfaceInst*> surfaces;
        };
        std::unordered_map<std::int64_t, Square> squares;
        std::shared_ptr<const StreetWaterScene> scene;
        const auto sort_scene = [&] {
            squares.clear();
            squares.reserve(scene->terrain.size());
            for (const auto& [key, t] : scene->terrain) squares[key].terrain = t.get();
            const auto over = [&](float x0, float y0, float x1, float y1, auto&& put) {
                for (int gy = static_cast<int>(std::floor(y0 / kWaterSquare)); gy <= static_cast<int>(std::floor(y1 / kWaterSquare)); ++gy)
                    for (int gx = static_cast<int>(std::floor(x0 / kWaterSquare)); gx <= static_cast<int>(std::floor(x1 / kWaterSquare)); ++gx)
                        if (const auto it = squares.find((static_cast<std::int64_t>(gx) << 32) ^ static_cast<std::uint32_t>(gy)); it != squares.end())
                            put(it->second);
            };
            // (a road that goes across the whole map: only its part in here)
            float bx0 = 1e30f, by0 = 1e30f, bx1 = -1e30f, by1 = -1e30f;
            for (const auto& [key, t] : scene->terrain) {
                const float x = static_cast<float>(static_cast<std::int32_t>(key >> 32)) * kWaterSquare;
                const float y = static_cast<float>(static_cast<std::int32_t>(static_cast<std::uint32_t>(key))) * kWaterSquare;
                bx0 = (std::min)(bx0, x), by0 = (std::min)(by0, y), bx1 = (std::max)(bx1, x), by1 = (std::max)(by1, y);
            }
            for (const auto& one : scene->roads) {
                const StreetWaterRoad* const r = one.second.get();
                over((std::max)(r->x0, bx0), (std::max)(r->y0, by0), (std::min)(r->x1, bx1 + kWaterSquare), (std::min)(r->y1, by1 + kWaterSquare),
                     [r](Square& s) { s.roads.push_back(r); });
            }
            for (const auto& one : scene->surfaces) {
                const SurfaceInst& si = one.second;
                const float r = si.shape->reach + 0.1f;
                over((std::max)(si.x - r, bx0), (std::max)(si.y - r, by0), (std::min)(si.x + r, bx1 + kWaterSquare), (std::min)(si.y + r, by1 + kWaterSquare),
                     [&](Square& s) { s.surfaces.push_back(&si); });
            }
        };

        bool ref_on = false, was_drive = false;
        float ref_x = 0.f, ref_y = 0.f, ref_z = 0.f; // the bus when the ground was last asked for
        // What the rain falls on at (x, y): its height, and what it is (oo_water_ground's bits).
        const auto probe = [&](float x, float y, std::uint8_t& kind) -> float {
            kind = 0;
            const auto it = squares.find(street_water_square(x, y));
            constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
            if (it == squares.end()) return kNone;
            const Square& s = it->second;
            float ground = kNone;
            if (s.terrain) {
                const auto& h = *s.terrain;
                const float fx = std::clamp(x - std::floor(x / kWaterSquare) * kWaterSquare, 0.f, kWaterSquare);
                const float fy = std::clamp(y - std::floor(y / kWaterSquare) * kWaterSquare, 0.f, kWaterSquare);
                const int ix = (std::min)(static_cast<int>(fx), 7), iy = (std::min)(static_cast<int>(fy), 7);
                const float tx = fx - ix, ty = fy - iy;
                const auto at = [&](int a, int b) { return h[static_cast<std::size_t>(b * 9 + a)]; };
                ground = (at(ix, iy) * (1.f - tx) + at(ix + 1, iy) * tx) * (1.f - ty) + (at(ix, iy + 1) * (1.f - tx) + at(ix + 1, iy + 1) * tx) * ty;
            }
            const bool earth = std::isfinite(ground);
            struct Face {
                float z;
                const StreetWaterRoad* road; // null: an object's
                bool inside;
            } f[48];
            int k = 0;
            for (const auto* r : s.roads)
                if (x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1)
                    spline_faces(r->sp, *r->def, x, y, earth ? ground : -1.e9f, [&](float z, bool inside) {
                        // (a wire over the street, the top of a fence)
                        if (!r->strong && earth && z > ground + 1.2f) return;
                        if (k < 48) f[k++] = Face{z, r, inside};
                    });
            for (const auto* si : s.surfaces)
                if (std::fabs(x - si->x) <= si->shape->reach + 0.1f && std::fabs(y - si->y) <= si->shape->reach + 0.1f)
                    surface_inst_faces(*si, x, y, [&](float z) {
                        if (k < 48) f[k++] = Face{z, nullptr, true};
                    });
            if (k == 0) return ground;
            // the few cm a road is stretched past its ends count only where there is no other
            bool any_in = false;
            for (int i = 0; i < k; ++i) any_in = any_in || f[i].inside;
            if (any_in) k = static_cast<int>(std::remove_if(f, f + k, [](const Face& a) { return !a.inside; }) - f);
            // How high it may be. Driving: what can be reached from where the bus is, not the bridge over it. Else the
            // highest road; an object's face more than a storey over what is under it is a roof.
            float lim;
            if (ref_on) {
                lim = ref_z + 2.5f + 0.03f * std::hypot(x - ref_x, y - ref_y);
            } else {
                float road = -1.e9f, low = 1.e9f;
                for (int i = 0; i < k; ++i) {
                    if (f[i].road) road = (std::max)(road, f[i].z);
                    low = (std::min)(low, f[i].z);
                }
                lim = (road > -1.e8f ? road : earth ? (std::max)(low, ground) : low) + 2.5f;
            }
            const Face* best = nullptr;
            const Face* least = &f[0];
            for (int i = 0; i < k; ++i) {
                if (f[i].z < least->z) least = &f[i];
                if (f[i].z <= lim && (!best || f[i].z > best->z)) best = &f[i];
            }
            if (!best) best = least;
            const float z = best->z;
            bool roof = false;
            for (int i = 0; i < k; ++i) roof = roof || f[i].z > z + 2.5f;
            if (earth && ground > z + 0.3f && !(best->road && best->road->holes)) {
                // a hill over it: the street is a tunnel when that is where the bus is, else it is buried
                if (!(ref_on && ground > z + 2.5f && z <= ref_z + 2.5f)) return ground;
                roof = true;
            }
            const bool street = !best->road || best->road->strong;
            kind = static_cast<std::uint8_t>((street ? 1 : 0) | (roof ? 2 : 0) | (best->road && best->road->dents ? 4 : 0));
            return z;
        };

        std::vector<std::int32_t> want(cells);
        std::vector<float> want_z(cells);
        std::vector<std::uint8_t> want_kind(cells);
        std::vector<std::shared_ptr<Picture>> pool; // (drawn ones come back: a megabyte each, not made anew 30 times a second)
        std::vector<std::array<float, 4>> dirty;
        std::vector<OoWaterWheel> wheels;
        auto last = clock::now(), other_level = last - std::chrono::seconds(10);
        double step_ms = 0.0, step_worst = 0.0, ground_ms = 0.0;
        std::size_t ground_cells = 0;
        int steps = 0;
        std::shared_ptr<const Picture> drawn; // the last one
        for (;;) {
            const auto next = last + std::chrono::milliseconds(33);
            float rain = 0.f, bx = 0.f, by = 0.f, bz = 0.f;
            bool flood = false, paused = false, bus = false, drive = false;
            {
                std::unique_lock<std::mutex> lk(sh->m);
                sh->cv.wait_until(lk, next, [&] { return sh->quit; });
                if (sh->quit) return;
                if (sh->scene != scene) {
                    scene = sh->scene;
                    squares.clear();
                }
                dirty.swap(sh->dirty);
                sh->dirty.clear();
                wheels.swap(sh->wheels);
                sh->wheels.clear();
                rain = sh->rain, flood = sh->flood, paused = sh->paused;
                bus = sh->ref_on, drive = sh->drive, bx = sh->ref_x, by = sh->ref_y, bz = sh->ref_z;
            }
            const auto now = clock::now();
            const float dt = paused ? 0.f : static_cast<float>((std::min)(0.1, std::chrono::duration<double>(now - last).count()));
            last = now;
            if (!scene) continue;
            if (squares.empty()) sort_scene();
            oo_water_place(w, scene->cx, scene->cy, flood ? 1 : 0);
            for (const auto& r : dirty) oo_water_forget(w, r[0], r[1], r[2], r[3]);
            dirty.clear();
            const float ox = static_cast<float>(static_cast<double>(scene->cx) * cell), oy = static_cast<float>(static_cast<double>(scene->cy) * cell);
            const auto forget_all = [&] { oo_water_forget(w, ox - 1.f, oy - 1.f, ox + n * cell + 1.f, oy + n * cell + 1.f); };
            if (bus != ref_on) { // (got in or out, or it came here or left)
                ref_on = bus;
                ref_x = bx, ref_y = by, ref_z = bz;
                if (bus && !was_drive) forget_all(); // (one that only comes back finds the water as it lies)
            }
            was_drive = drive;
            if (bus && !paused && std::chrono::duration<double>(now - other_level).count() > 1.5) {
                // The water is about another level than the one the bus is on (it drove under a bridge, or up onto one)
                std::uint8_t kind = 0;
                float was = bz;
                if (drawn) {
                    const float* at = drawn->texels.data() + cells * 4u;
                    const float ix = (bx - at[0]) / cell, iy = (by - at[1]) / cell;
                    if (ix >= 0.f && iy >= 0.f && ix < static_cast<float>(n) && iy < static_cast<float>(n)) {
                        const float* t = drawn->texels.data() + (static_cast<std::size_t>(iy) * n + static_cast<std::size_t>(ix)) * 4u;
                        was = t[0] - t[1];
                    }
                }
                if (std::fabs(was - bz) > 1.5f) {
                    const float rx = ref_x, ry = ref_y, rz = ref_z;
                    ref_x = bx, ref_y = by, ref_z = bz;
                    const float is = probe(bx, by, kind);
                    if (std::isfinite(is) && std::fabs(is - bz) < 1.f) {
                        forget_all();
                        other_level = now;
                    } else {
                        ref_x = rx, ref_y = ry, ref_z = rz;
                    }
                }
            }
            if (const std::size_t missing = oo_water_missing(w, want.data(), want.size())) {
                const auto t0 = clock::now();
                if (bus) ref_x = bx, ref_y = by, ref_z = bz;
                for (std::size_t i = 0; i < missing; ++i) {
                    if ((i & 2047u) == 2047u) {
                        std::lock_guard<std::mutex> lk(sh->m);
                        if (sh->quit) return;
                    }
                    const int c = want[i];
                    want_z[i] = probe(static_cast<float>((static_cast<double>(scene->cx + c % n) + 0.5) * cell),
                                      static_cast<float>((static_cast<double>(scene->cy + c / n) + 0.5) * cell), want_kind[i]);
                }
                oo_water_ground(w, want.data(), want_z.data(), want_kind.data(), missing);
                ground_ms += ms_since(t0);
                ground_cells += missing;
            }
            if (paused && !wheels.empty()) wheels.clear();
            const auto t1 = clock::now();
            if (!wheels.empty()) oo_water_wheels(w, wheels.data(), wheels.size());
            wheels.clear();
            if (dt > 0.f) oo_water_step(w, dt, rain);
            std::shared_ptr<Picture> pic;
            for (const auto& p : pool)
                if (p.use_count() == 1) {
                    std::atomic_thread_fence(std::memory_order_acquire);
                    pic = p;
                    break;
                }
            if (!pic) {
                pic = std::make_shared<Picture>();
                if (pool.size() < 6) pool.push_back(pic);
            }
            pic->n = n;
            pic->texels.resize(cells * 4u + static_cast<std::size_t>(n) * 4u);
            pic->blocks.resize(static_cast<std::size_t>(n / 16) * (n / 16));
            pic->blocks.resize(oo_water_picture(w, pic->texels.data(), pic->texels.size(), pic->blocks.data(), pic->blocks.size(), &pic->deepest, &pic->volume));
            pic->flow.resize(cells / 8u); // (2 floats for 16 cells)
            pic->flow.resize(oo_water_flow(w, pic->flow.data(), pic->flow.size()) * 2u);
            const double took = ms_since(t1);
            step_ms += took;
            step_worst = (std::max)(step_worst, took);
            if (++steps >= 300) {
                char b[220];
                std::snprintf(b, sizeof(b), "STREET_WATER%s cpu_ms a step=%.2f worst=%.2f (own thread, 30 a second) | ground %zu cells %.1f ms | %.1f m3 deepest=%.3f m rain=%.2f",
                              sh->what, step_ms / steps, step_worst, ground_cells, ground_ms, pic->volume, pic->deepest, rain);
                log::info(b);
                step_ms = step_worst = ground_ms = 0.0;
                ground_cells = 0;
                steps = 0;
            }
            drawn = pic;
            std::lock_guard<std::mutex> lk(sh->m);
            sh->pic = std::move(pic);
        }
    };

    // --- on the editor's ---------------------------------------------------------------------------------------------
    struct StreetWaterWorker {
        std::shared_ptr<StreetWaterShared> sh;
        std::thread th;
        void ask_quit() {
            if (!sh) return;
            {
                std::lock_guard<std::mutex> lk(sh->m);
                sh->quit = true;
            }
            sh->cv.notify_all();
        }
        StreetWaterWorker() = default;
        StreetWaterWorker(StreetWaterWorker&&) = default;
        StreetWaterWorker& operator=(StreetWaterWorker&&) = default;
        ~StreetWaterWorker() {
            ask_quit();
            if (th.joinable()) th.join();
        }
    };
    struct StreetWaterFlying { // a drop or a cloud of spray in the air
        gfx::dx12::HelloO3dRenderer::StreetWaterDrop d;
        float floor = 0.f, left = 0.f, grow = 0.f, fade = 0.f;
    };
    struct StreetWaterPlace { // a square of water and the ground under it
        std::unique_ptr<StreetWaterWorker> run;
        std::shared_ptr<const StreetWaterScene> scene; // the last one handed over
        std::unordered_map<std::int64_t, std::shared_ptr<const StreetWaterScene::Terrain>> terrain;
        std::vector<std::int64_t> squares; // the ones the next scene needs
        std::size_t look = 0;              // which of them is looked at again next
        std::vector<std::array<float, 4>> changed; // terrain squares that are other ones now
        std::int64_t cx = 0, cy = 0;
        bool placed = false;
        double made_t = -10.0;
        std::size_t n_spl = 0;
        const void* spl_data = nullptr;
        std::uint32_t surf_gen = 0;
        std::shared_ptr<const gfx::dx12::HelloO3dRenderer::StreetWaterPicture> pic;
    };
    struct : StreetWaterPlace { // (itself: the one that is seen)
        StreetWaterPlace under; // a small one that goes with the bus, only while the free view is far from it: for its wheels
        bool under_failed = false, bus_away = false;
        std::vector<std::unique_ptr<StreetWaterWorker>> old; // told to stop, not joined yet
        int quality = -1;
        bool gave_up = false;
        double frame_t = 0.0, wheel_t = 0.0;
        std::vector<std::array<double, 2>> bus_was; // where its wheels were
        std::vector<StreetWaterFlying> flying;
        std::vector<gfx::dx12::HelloO3dRenderer::StreetWaterDrop> drops;
        std::uint32_t dice = 0x2545F491u;
        bool told_bus = false, shown = false;
        double deep_t = 0.0; // (when the traffic was told where it is deep, and whether it was anywhere)
        bool told_deep = false;
        std::vector<float> boxes;
        struct Walker {
            std::uint64_t who;
            float x, y, z;
        };
        std::vector<Walker> walkers; // the player on foot and those of the session, since it was last looked (mod_coop)
        struct Foot {
            float x = 0.f, y = 0.f;
            double seen = 0.0;
        };
        std::unordered_map<std::uint64_t, Foot> feet; // where each one's last step was
        // (without the water there is nobody to read it)
        void walks(std::uint64_t who, float x, float y, float z) {
            if (run && walkers.size() < 256) walkers.push_back({who, x, y, z});
        }
    } street_water;

    auto street_water_leave = [&](StreetWaterPlace& p) {
        if (p.run) {
            p.run->ask_quit();
            street_water.old.push_back(std::move(p.run));
        }
        p = StreetWaterPlace{};
    };
    auto street_water_stop = [&]() {
        auto& s = street_water;
        street_water_leave(s);
        street_water_leave(s.under);
        s.bus_away = false;
        s.flying.clear();
        s.bus_was.clear();
        if (std::exchange(s.shown, false)) renderer.set_street_water(nullptr, nullptr, 0);
        if (std::exchange(s.told_bus, false) && omsi_bus && omsi_bus->oo) oo_set_water(omsi_bus->oo, nullptr, 0);
        if (ai_sim && s.told_deep) {
            ai_tick.join();
            oo_traffic_set_deep(ai_sim, nullptr, 0);
        }
        s.told_deep = false;
    };

    auto street_water_start = [&](StreetWaterPlace& p, int n, float cell, const char* what) -> bool {
        auto sh = std::make_shared<StreetWaterShared>();
        sh->n = n;
        sh->cell = cell;
        sh->what = what;
        auto run = std::make_unique<StreetWaterWorker>();
        run->sh = sh;
        try {
            run->th = std::thread([sh] {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                try {
                    street_water_run(sh);
                } catch (const std::exception& e) {
                    log::warn(std::string("street water: stopped, ") + e.what());
                }
                sh->done.store(true, std::memory_order_release);
            });
        } catch (const std::exception&) {
            return false;
        }
        p.run = std::move(run);
        log::info(std::string("street water") + what + ": on, " + std::to_string(n) + " x " + std::to_string(n) + " cells of " + std::to_string(cell) + " m");
        return true;
    };

    // Puts the middle of a square at (mx, my), if it is some way off.
    auto street_water_put = [&](StreetWaterPlace& s, float mx, float my) {
        const auto& sh = *s.run->sh;
        const double want_x = static_cast<double>(mx) / sh.cell - sh.n * 0.5, want_y = static_cast<double>(my) / sh.cell - sh.n * 0.5;
        // (one move at a time: its ground is still being gathered)
        const bool gathering = s.placed && (!s.scene || s.scene->cx != s.cx || s.scene->cy != s.cy);
        const double off = (std::max)(std::fabs(want_x - static_cast<double>(s.cx)), std::fabs(want_y - static_cast<double>(s.cy)));
        if (s.placed && (off <= 12.0 || gathering) && off <= sh.n * 0.5) return;
        const auto snap = [](double v) { return static_cast<std::int64_t>(std::floor(v / 16.0 + 0.5)) * 16; };
        const auto cx = snap(want_x), cy = snap(want_y);
        if (!s.placed || cx != s.cx || cy != s.cy) {
            s.cx = cx, s.cy = cy;
            s.placed = true;
            s.squares.clear();
        }
    };

    // The copy of the ground for the square at (cx, cy): a little each picture, handed over when whole.
    auto street_water_ground = [&](StreetWaterPlace& s, double now) {
        auto& sh = *s.run->sh;
        const int n = sh.n;
        const float cell = sh.cell;
        const float x0 = static_cast<float>(s.cx) * cell, y0 = static_cast<float>(s.cy) * cell, x1 = x0 + n * cell, y1 = y0 + n * cell;
        const bool moved = !s.scene || s.scene->cx != s.cx || s.scene->cy != s.cy;
        if (moved && s.squares.empty()) {
            for (int gy = static_cast<int>(std::floor(y0 / kWaterSquare)); gy <= static_cast<int>(std::floor(y1 / kWaterSquare)); ++gy)
                for (int gx = static_cast<int>(std::floor(x0 / kWaterSquare)); gx <= static_cast<int>(std::floor(x1 / kWaterSquare)); ++gx)
                    s.squares.push_back(surf_cell_key(gx, gy));
        }
        // the terrain: the squares that are missing, then a few of the others again (a tile came, somebody shaped it)
        const auto copy = [&](std::int64_t key) {
            const float gx = static_cast<float>(static_cast<std::int32_t>(key >> 32)) * kWaterSquare;
            const float gy = static_cast<float>(static_cast<std::int32_t>(static_cast<std::uint32_t>(key))) * kWaterSquare;
            auto t = std::make_shared<StreetWaterScene::Terrain>();
            for (int j = 0; j < 9; ++j)
                for (int i = 0; i < 9; ++i)
                    (*t)[static_cast<std::size_t>(j * 9 + i)] =
                        sample_terrain_containing_xy(gx + static_cast<float>(i), gy + static_cast<float>(j)).value_or(std::numeric_limits<float>::quiet_NaN());
            return t;
        };
        int left = 40;
        bool whole = true;
        for (const auto key : s.squares) {
            if (s.terrain.count(key)) continue;
            if (left-- <= 0) {
                whole = false;
                break;
            }
            s.terrain.emplace(key, copy(key));
        }
        if (whole && !s.squares.empty())
            for (int k = 0; k < 3; ++k) {
                const auto key = s.squares[s.look++ % s.squares.size()];
                auto t = copy(key);
                auto& was = s.terrain[key];
                if (was && std::memcmp(was->data(), t->data(), sizeof(*t)) == 0) continue; // (bytes: not a number is not itself)
                was = std::move(t);
                const float gx = static_cast<float>(static_cast<std::int32_t>(key >> 32)) * kWaterSquare;
                const float gy = static_cast<float>(static_cast<std::int32_t>(static_cast<std::uint32_t>(key))) * kWaterSquare;
                s.changed.push_back({gx, gy, gx + kWaterSquare, gy + kWaterSquare});
            }
        if (!whole) return;
        const bool lists = s.n_spl != edit_splines.size() || s.spl_data != edit_splines.data() || s.surf_gen != surface_gen;
        if (!moved && now - s.made_t < (lists || !s.changed.empty() ? 0.25 : 1.0)) return;

        const auto next = std::make_shared<StreetWaterScene>();
        next->cx = s.cx, next->cy = s.cy;
        const auto mix = [](std::uint64_t& h, const auto& v) {
            const auto* p = reinterpret_cast<const unsigned char*>(&v);
            for (std::size_t i = 0; i < sizeof(v); ++i) h = (h ^ p[i]) * 1099511628211ull;
        };
        for (const auto& sp : edit_splines) {
            if (sp.position.x + sp.length < x0 - 30.f || sp.position.x - sp.length > x1 + 30.f || sp.position.y + sp.length < y0 - 30.f ||
                sp.position.y - sp.length > y1 + 30.f || sp.sli_path.empty())
                continue;
            std::uint64_t sig = 1469598103934665603ull;
            mix(sig, sp.id);
            for (const float v : {sp.position.x, sp.position.y, sp.position.z, sp.heading_deg, sp.length, sp.radius, sp.start_grad, sp.end_grad,
                                  sp.delta_height, sp.cant_start, sp.cant_end, sp.skew_start, sp.skew_end})
                mix(sig, v);
            for (const bool v : {sp.is_spline_h, sp.use_delta_height, sp.mirror}) mix(sig, v);
            mix(sig, sp.terrain_align);
            for (const auto c : sp.sli_path.native()) mix(sig, c);
            if (s.scene)
                if (const auto it = s.scene->roads.find(sig); it != s.scene->roads.end()) {
                    if (it->second->x1 >= x0 && it->second->x0 <= x1 && it->second->y1 >= y0 && it->second->y0 <= y1) next->roads.emplace(sig, it->second);
                    continue;
                }
            auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor || def->ground_profiles.empty()) continue;
            auto r = std::make_shared<StreetWaterRoad>();
            float half = 0.f;
            for (const auto& hp : def->ground_profiles) half = (std::max)({half, std::fabs(hp.left), std::fabs(hp.right)});
            r->x0 = r->y0 = 1e30f;
            r->x1 = r->y1 = -1e30f;
            const int parts = (std::max)(1, static_cast<int>(std::ceil(sp.length / 5.f)));
            for (int k = 0; k <= parts; ++k) {
                const auto p = spline::evaluate_spline(sp, sp.length * static_cast<float>(k) / static_cast<float>(parts));
                r->x0 = (std::min)(r->x0, p.x), r->x1 = (std::max)(r->x1, p.x);
                r->y0 = (std::min)(r->y0, p.y), r->y1 = (std::max)(r->y1, p.y);
            }
            const float m = half + 1.6f; // (its shoulder, a bend between two of these points)
            r->x0 -= m, r->y0 -= m, r->x1 += m, r->y1 += m;
            if (r->x1 < x0 || r->x0 > x1 || r->y1 < y0 || r->y0 > y1) continue;
            r->sp = sp;
            r->sp.path_rules.clear();
            r->strong = !def->paths.empty();
            r->holes = sp.terrain_align != 0 && !spline::effective_terrain_hole_profiles(*def).empty();
            for (const auto& t : def->texture_extra) r->dents = r->dents || t.puddles;
            r->def = std::move(def);
            next->roads.emplace(sig, std::move(r));
        }
        for (const auto& si : bus_surfaces) {
            const float r = si.shape->reach + 0.1f;
            if (si.x + r < x0 || si.x - r > x1 || si.y + r < y0 || si.y - r > y1) continue;
            std::uint64_t sig = 1469598103934665603ull;
            for (const float v : {si.x, si.y, si.z, si.yaw, si.pitch, si.bank, si.shape->reach}) mix(sig, v);
            mix(sig, si.shape->tris.size());
            next->surfaces.emplace(sig, si);
        }
        // what is new, gone or other than it was (what only came in with the square's move has cells nobody knows yet)
        std::vector<std::array<float, 4>> dirty = std::move(s.changed);
        s.changed.clear();
        if (s.scene) {
            const auto roads = [&](const StreetWaterScene& a, const StreetWaterScene& b) {
                for (const auto& [sig, r] : a.roads)
                    if (!b.roads.count(sig)) dirty.push_back({r->x0, r->y0, r->x1, r->y1});
            };
            const auto surfaces = [&](const StreetWaterScene& a, const StreetWaterScene& b) {
                for (const auto& [sig, si] : a.surfaces)
                    if (!b.surfaces.count(sig)) {
                        const float r = si.shape->reach + 0.1f;
                        dirty.push_back({si.x - r, si.y - r, si.x + r, si.y + r});
                    }
            };
            // A road that merely left or came with the move lies over cells that stay, too: those know it already only
            // if it was in the other scene. The scenes hold whatever touches their square, so what stays was in both.
            roads(*s.scene, *next), roads(*next, *s.scene);
            surfaces(*s.scene, *next), surfaces(*next, *s.scene);
        }
        s.made_t = now;
        s.n_spl = edit_splines.size();
        s.spl_data = edit_splines.data();
        s.surf_gen = surface_gen;
        if (!moved && dirty.empty()) return; // (nothing new)
        if (moved) { // (the squares behind)
            const std::unordered_set<std::int64_t> need(s.squares.begin(), s.squares.end());
            std::erase_if(s.terrain, [&](const auto& t) { return !need.count(t.first); });
        }
        next->terrain = s.terrain;
        s.scene = next;
        std::lock_guard<std::mutex> lk(sh.m);
        sh.scene = s.scene;
        sh.dirty.insert(sh.dirty.end(), dirty.begin(), dirty.end());
    };

    // The wheels near the view, some 30 times a second: they push the water, throw it up, and the bus feels it.
    auto street_water_wheels = [&](double dt, bool drive) {
        auto& s = street_water;
        const auto* pic = s.pic.get();
        std::vector<OoWaterWheel> out;
        const auto push = [&](StreetWaterPlace& p) {
            if (!out.empty() && p.run) {
                std::lock_guard<std::mutex> lk(p.run->sh->m);
                auto& q = p.run->sh->wheels;
                if (q.size() < 4096) q.insert(q.end(), out.begin(), out.end()); // (it is behind: these are lost)
            }
            out.clear();
        };
        const auto roll = [&] { // 0..1
            s.dice ^= s.dice << 13, s.dice ^= s.dice >> 17, s.dice ^= s.dice << 5;
            return static_cast<float>(s.dice >> 8) / 16777216.f;
        };
        // how deep a wheel with its lowest point at z stands in the water of the last picture
        const auto depth_at = [&](float x, float y, float z, float& surface) -> float {
            if (!pic || pic->n <= 0) return 0.f;
            const float* at = pic->texels.data() + static_cast<std::size_t>(pic->n) * pic->n * 4u;
            const float cx = (x - at[0]) / at[2], cy = (y - at[1]) / at[2];
            if (!(cx >= 0.f && cy >= 0.f && cx < static_cast<float>(pic->n) && cy < static_cast<float>(pic->n))) return 0.f;
            const float* t = pic->texels.data() + (static_cast<std::size_t>(cy) * pic->n + static_cast<std::size_t>(cx)) * 4u;
            surface = t[0];
            if (t[1] < 0.0005f || z < t[0] - t[1] - 0.6f || z > t[0] + 0.03f) return 0.f; // (another street over or under it)
            return std::clamp((std::min)(t[0] - z, t[1] + 0.05f), 0.f, 1.f);
        };
        // how fast that water runs there (m/s)
        const auto flow_at = [&](float x, float y) -> std::array<float, 2> {
            if (!pic || pic->n <= 0) return {};
            const float* at = pic->texels.data() + static_cast<std::size_t>(pic->n) * pic->n * 4u;
            const int m = pic->n / 4, ix = static_cast<int>(std::floor((x - at[0]) / (at[2] * 4.f))), iy = static_cast<int>(std::floor((y - at[1]) / (at[2] * 4.f)));
            const std::size_t k = (static_cast<std::size_t>((std::max)(iy, 0)) * m + static_cast<std::size_t>((std::max)(ix, 0))) * 2u;
            if (ix < 0 || iy < 0 || ix >= m || iy >= m || k + 1u >= pic->flow.size()) return {};
            return {pic->flow[k], pic->flow[k + 1u]};
        };
        // half: half its width, share: how much of it all is thrown up
        const auto wheel = [&](float x0, float y0, float x1, float y1, float z, float half, float share) -> float {
            const float dx = x1 - x0, dy = y1 - y0, len = std::hypot(dx, dy), v = static_cast<float>(len / dt);
            float surface = 0.f;
            const float d = depth_at(x1, y1, z, surface);
            if (len > 4.f || v < 0.3f || v > 80.f) return d; // (put somewhere else, or standing)
            out.push_back(OoWaterWheel{x0, y0, x1, y1, half, z, v});
            if (d < 0.003f || v < 2.f || s.flying.size() >= 480) return d;
            const float fx = dx / len, fy = dy / len, much = (std::min)(d / 0.03f, 1.5f) * share;
            const float want = (std::min)(v * 0.16f, 3.5f) * much;
            for (int k = static_cast<int>(want + roll()); k > 0 && s.flying.size() < 480; --k) {
                const float side = roll() < 0.5f ? -1.f : 1.f, out_v = (0.5f + 0.20f * v * (0.4f + 0.6f * roll())) * side, fwd = v * (0.15f + 0.35f * roll());
                StreetWaterFlying p;
                p.d = {x1 + fy * side * half, y1 - fx * side * half, surface + 0.02f, 0.006f + 0.014f * roll(), fx * fwd + fy * out_v, fy * fwd - fx * out_v,
                       0.6f + (0.05f + 0.13f * roll()) * (std::min)(v, 16.f), 0.75f};
                p.floor = surface;
                p.left = 1.2f;
                s.flying.push_back(p);
            }
            if (v > 4.f && roll() < 0.35f * much) { // the cloud that hangs behind it
                StreetWaterFlying p;
                p.d = {x1 - fx * 0.3f, y1 - fy * 0.3f, surface + 0.12f, 0.10f + 0.08f * roll(), fx * v * 0.35f, fy * v * 0.35f, 0.4f + 0.03f * v,
                       0.10f + 0.012f * (std::min)(v, 16.f)};
                p.floor = surface;
                p.left = 0.7f;
                p.grow = 0.5f;
                p.fade = p.d.alpha / p.left;
                s.flying.push_back(p);
            }
            return d;
        };

        std::vector<float> bus_water; // how it flows (x, y) and how deep it is, each wheel its own: a puddle on one side pulls that way
        bool bus_wet = false;
        if (omsi_bus && !omsi_bus->waiting_stream) {
            auto& b = *omsi_bus;
            std::vector<std::array<float, 4>> at; // x, y, lowest point, half width
            for (int i = 0, k = b.oo && b.vol ? oo_wheel_count(b.oo) : 0; i < k; ++i) {
                OoWheelState st{};
                if (!oo_wheel_state(b.oo, i, &st)) {
                    at.clear();
                    break;
                }
                at.push_back({static_cast<float>(st.hub[0]), static_cast<float>(st.hub[1]), static_cast<float>(st.hub[2]) - st.radius + st.flat, st.width * 0.5f});
            }
            if (at.empty()) { // (OMSI's own wheels: where its file has the axles)
                const float h = b.heading_deg * 3.14159265f / 180.f, sn = std::sin(h), cs = std::cos(h);
                for (const auto& ax : b.doc.axles)
                    for (const float side : {-1.f, 1.f}) {
                        const float r = side * 0.25f * (ax.maxwidth + ax.minwidth);
                        at.push_back({b.x + sn * ax.long_m + cs * r, b.y + cs * ax.long_m - sn * r, b.z,
                                      std::clamp(0.25f * (ax.maxwidth - ax.minwidth), 0.12f, 0.4f)});
                    }
            }
            if (b.oo) { // what it tows
                std::array<float, 4 * 40> behind;
                const int k = (std::min)(oo_section_wheels(b.oo, behind.data(), 40), 64 - static_cast<int>((std::min)(at.size(), std::size_t{64})));
                for (int i = 0; i < k; ++i) at.push_back({behind[i * 4u], behind[i * 4u + 1u], behind[i * 4u + 2u], behind[i * 4u + 3u]});
            }
            if (s.bus_away) pic = s.under.pic.get(); // (out of the square that is seen)
            const bool known = s.bus_was.size() == at.size();
            if (!known) s.bus_was.assign(at.size(), {});
            for (std::size_t i = 0; i < at.size(); ++i) {
                const auto& a = at[i];
                const float x0 = known ? static_cast<float>(s.bus_was[i][0]) : a[0], y0 = known ? static_cast<float>(s.bus_was[i][1]) : a[1];
                const float d = wheel(x0, y0, a[0], a[1], a[2], a[3], 1.f);
                const std::array<float, 2> v = d > 0.f ? flow_at(a[0], a[1]) : std::array<float, 2>{};
                bus_water.insert(bus_water.end(), {v[0], v[1], d});
                bus_wet |= d > 0.f;
                s.bus_was[i] = {a[0], a[1]};
            }
            if (s.bus_away) push(s.under);
            pic = s.pic.get();
        } else {
            s.bus_was.clear();
        }
        if (omsi_bus && omsi_bus->oo) {
            const bool tell = drive && bus_wet;
            if (tell || s.told_bus) oo_set_water(omsi_bus->oo, bus_water.data(), tell ? static_cast<std::int32_t>(bus_water.size() / 3u) : 0);
            s.told_bus = tell;
        }

        // the traffic: with a bus out its boxes are gathered anyway (mod_ai_traffic), else here, between two of its steps
        const std::vector<float>* boxes = &ai_boxes_snap;
        if (!omsi_bus) {
            boxes = &s.boxes;
            if (!ai_traffic) {
                s.boxes.clear();
            } else if (ai_tick.settled()) {
                s.boxes.resize(8 * 2048);
                s.boxes.resize(8 * oo_traffic_boxes(ai_traffic, s.boxes.data(), 2048));
            }
        } else if (!ai_traffic) {
            boxes = nullptr;
        }
        // (where it is deep the cars slow down: two metres of street at a time, twice a second)
        if (const double t_now = glfwGetTime(); pic && pic->n > 0 && t_now - s.deep_t > 0.5 && ai_traffic) {
            s.deep_t = t_now;
            static std::vector<float> deep;
            deep.clear();
            const float* at = pic->texels.data() + static_cast<std::size_t>(pic->n) * pic->n * 4u;
            const int step = (std::max)(1, static_cast<int>(std::lround(2.f / at[2])));
            for (int y = step / 2; y < pic->n; y += step)
                for (int x = step / 2; x < pic->n && deep.size() < 4u * 4096u; x += step) {
                    const float* c = pic->texels.data() + (static_cast<std::size_t>(y) * pic->n + x) * 4u;
                    if (c[1] >= 0.06f) deep.insert(deep.end(), {at[0] + at[2] * (x + 0.5f), at[1] + at[2] * (y + 0.5f), c[0], c[1]});
                }
            if (!deep.empty() || s.told_deep) oo_traffic_set_deep(ai_traffic, deep.data(), deep.size() / 4u);
            s.told_deep = !deep.empty();
        }
        if (boxes && pic && pic->n > 0) {
            const float* at = pic->texels.data() + static_cast<std::size_t>(pic->n) * pic->n * 4u;
            const float gx1 = at[0] + at[2] * static_cast<float>(pic->n), gy1 = at[1] + at[2] * static_cast<float>(pic->n);
            for (std::size_t k = 0; k + 7 < boxes->size() && out.size() < 1024; k += 8) {
                const float* c = boxes->data() + k; // x y z, forward x y, half length, half width, speed
                if (std::fabs(c[7]) < 0.3f || c[0] < at[0] || c[1] < at[1] || c[0] > gx1 || c[1] > gy1) continue;
                const float step = c[7] * static_cast<float>(dt);
                const bool single = c[6] < 0.45f; // (two wheels, one behind the other)
                for (const float along : {-0.62f, 0.62f})
                    for (const float side : {-0.8f, 0.8f}) {
                        if (single && side > 0.f) continue;
                        const float a = along * c[5], r = single ? 0.f : side * c[6];
                        const float x = c[0] + c[3] * a + c[4] * r, y = c[1] + c[4] * a - c[3] * r;
                        (void)wheel(x - c[3] * step, y - c[4] * step, x, y, c[2], single ? 0.04f : c[6] > 1.1f ? 0.2f : 0.1f, single ? 0.3f : 0.6f);
                    }
            }
        }
        // who walks through it, once a step and not all the time: at a walk's pace it would be swept dry under them
        if (pic && pic->n > 0) {
            const float* at = pic->texels.data() + static_cast<std::size_t>(pic->n) * pic->n * 4u;
            const float gx1 = at[0] + at[2] * static_cast<float>(pic->n), gy1 = at[1] + at[2] * static_cast<float>(pic->n);
            const double now = glfwGetTime();
            const auto walker = [&](std::uint64_t who, float x, float y, float z) {
                if (!(x >= at[0] && y >= at[1] && x < gx1 && y < gy1) || out.size() >= 2048) return;
                const auto [it, first] = s.feet.try_emplace(who);
                auto& f = it->second;
                const float dx = x - f.x, dy = y - f.y, len = std::hypot(dx, dy);
                const double gone = now - f.seen;
                if (!first && len < 0.65f && gone < 20.0) return;
                f.x = x, f.y = y, f.seen = now;
                float surface = 0.f;
                if (first || len < 0.3f || len > 3.f || gone <= 0.0 || depth_at(x, y, z, surface) < 0.003f) return;
                const float fx = dx / len, fy = dy / len;
                out.push_back(OoWaterWheel{x - fx * 0.25f, y - fy * 0.25f, x, y, 0.08f, z, std::clamp(static_cast<float>(len / gone), 0.5f, 7.f)});
            };
            for (std::size_t i = 0; i < people.n && i < people.all.size(); ++i)
                if (const auto& q = people.all[i]; q.bus == 0) walker(q.id, q.m[12], q.m[13], q.m[14]);
            for (const auto& w : s.walkers) walker(w.who, w.x, w.y, w.z);
            if (s.feet.size() > 4096) std::erase_if(s.feet, [&](const auto& e) { return now - e.second.seen > 20.0; });
        }
        s.walkers.clear();
        push(s);
    };

    // Every picture. rain: 0..1 falling now; wet: how wet the roads look (0..1). Returns how wet they are to look: while
    // water lies on them they are.
    auto street_water_frame = [&](float rain, float wet) -> float {
        auto& s = street_water;
        for (std::size_t i = 0; i < s.old.size();) {
            if (s.old[i]->sh->done.load(std::memory_order_acquire)) s.old.erase(s.old.begin() + static_cast<std::ptrdiff_t>(i));
            else ++i;
        }
        const auto& ui = panel.imgui_state();
        const auto& g = ui.gfx;
        const bool on = g.street_water > 0 && ui.wet_roads && !s.gave_up && !renderer.is_opengl();
        if (!on || (!s.run && (rain <= 0.f || wet < 0.02f))) {
            if (s.run || s.shown) street_water_stop();
            return wet;
        }
        const double now = glfwGetTime();
        if (s.run && s.quality != g.street_water_quality) street_water_stop();
        if (!s.run) {
            if (!s.old.empty()) return wet; // (one at a time)
            s.quality = g.street_water_quality;
            if (!street_water_start(s, s.quality <= 0 ? 192 : s.quality == 1 ? 256 : 384, s.quality <= 0 ? 0.5f : s.quality == 1 ? 0.4f : 0.3f, "")) {
                s.gave_up = true;
                return wet;
            }
            s.under_failed = false;
            s.frame_t = s.wheel_t = now;
        }
        auto& sh = *s.run->sh;
        if (sh.done.load(std::memory_order_acquire)) { // (it cannot, or it broke: the painted puddles)
            s.gave_up = true;
            street_water_stop();
            return wet;
        }
        const float dt = static_cast<float>(std::clamp(now - s.frame_t, 0.0, 0.1));
        s.frame_t = now;

        // the middle of the square: the driven bus, or what is looked at (on foot: a little ahead). The free view (F4) of
        // a driven bus stays or goes where it likes: the square goes with the view then, up to 20 m towards the bus.
        const bool driving = bus_drive_active && omsi_bus && !omsi_bus->waiting_stream;
        float mx = camera.target_x, my = camera.target_y;
        if (driving && bus_cam_mode != 4) {
            mx = omsi_bus->x, my = omsi_bus->y;
        } else {
            float ex = 0.f, ey = 0.f, ez = 0.f;
            camera.eye_position(ex, ey, ez);
            const float dx = mx - ex, dy = my - ey, len = std::hypot(dx, dy);
            if (len > 30.f && std::fabs(ez - camera.target_z) < 15.f) mx = ex + dx * 30.f / len, my = ey + dy * 30.f / len;
            if (driving) {
                const float bx = omsi_bus->x - mx, by = omsi_bus->y - my, d = std::hypot(bx, by), k = d > 20.f ? 20.f / d : 1.f;
                mx += bx * k, my += by * k;
            }
        }
        if (!std::isfinite(mx) || !std::isfinite(my)) return wet;
        street_water_put(s, mx, my);
        if (!ai_traffic) refresh_surface_index(); // (neither bus nor traffic: nobody else asks for the crossings' faces)
        street_water_ground(s, now);
        // The bus near the edge of that square or out of it: a small one goes with it, so that its wheels still feel water.
        const float half = 0.5f * static_cast<float>(sh.n) * sh.cell;
        const float bus_off = !driving ? 0.f
                                       : (std::max)(std::fabs(omsi_bus->x - static_cast<float>(s.cx) * sh.cell - half),
                                                    std::fabs(omsi_bus->y - static_cast<float>(s.cy) * sh.cell - half));
        s.bus_away = driving && bus_off > half - 12.f;
        auto& u = s.under;
        if (u.run && u.run->sh->done.load(std::memory_order_acquire)) s.under_failed = true;
        if (!driving || bus_cam_mode != 4 || !g.street_water_drive || s.under_failed || bus_off < half - 26.f) {
            if (u.run) street_water_leave(u);
        } else if (!u.run && bus_off > half - 20.f && s.old.empty()) {
            s.under_failed = !street_water_start(u, 80, 0.5f, " (under the bus)");
        }
        if (u.run) {
            street_water_put(u, omsi_bus->x, omsi_bus->y);
            street_water_ground(u, now);
            auto& ush = *u.run->sh;
            std::lock_guard<std::mutex> lk(ush.m);
            ush.rain = std::clamp(rain, 0.f, 1.f);
            ush.flood = g.street_water >= 2;
            ush.paused = sim_paused;
            ush.ref_on = ush.drive = true;
            ush.ref_x = omsi_bus->x, ush.ref_y = omsi_bus->y, ush.ref_z = omsi_bus->z;
            u.pic = ush.pic;
        }
        {
            std::lock_guard<std::mutex> lk(sh.m);
            sh.rain = std::clamp(rain, 0.f, 1.f);
            sh.flood = g.street_water >= 2;
            sh.paused = sim_paused;
            sh.drive = driving;
            sh.ref_on = driving && !s.bus_away;
            if (driving) sh.ref_x = omsi_bus->x, sh.ref_y = omsi_bus->y, sh.ref_z = omsi_bus->z;
            s.pic = sh.pic;
        }
        if (sim_paused) {
            s.wheel_t = now;
        } else if (now - s.wheel_t >= 1.0 / 31.0) {
            const double gone = now - s.wheel_t;
            if (gone > 0.25) s.bus_was.clear(); // (the picture stood still: no way to go by)
            street_water_wheels((std::min)(gone, 0.25), g.street_water_drive);
            s.wheel_t = now;
        }
        // what is in the air
        s.drops.clear();
        if (!s.flying.empty()) {
            const float t = sim_paused ? 0.f : dt;
            std::erase_if(s.flying, [&](StreetWaterFlying& p) {
                p.left -= t;
                p.d.x += p.d.vx * t, p.d.y += p.d.vy * t, p.d.z += p.d.vz * t;
                if (p.grow > 0.f) { // (spray: the air holds it back, it spreads and thins out)
                    const float hold = std::exp(-3.f * t);
                    p.d.vx *= hold, p.d.vy *= hold, p.d.vz *= hold;
                    p.d.size += p.grow * t;
                    p.d.alpha -= p.fade * t;
                } else {
                    p.d.vz -= 9.81f * t;
                }
                return p.left <= 0.f || p.d.alpha <= 0.f || (p.d.z < p.floor && p.d.vz < 0.f);
            });
            for (const auto& p : s.flying) s.drops.push_back(p.d);
        }
        renderer.set_street_water(s.pic, s.drops.data(), static_cast<std::uint32_t>(s.drops.size()));
        s.shown = true;
        if (!s.pic) return wet;
        const float deep = s.pic->deepest;
        if (rain <= 0.f && wet <= 0.f && deep < 0.003f) { // dry again
            street_water_stop();
            return wet;
        }
        const float lies = std::clamp((deep - 0.003f) / 0.017f, 0.f, 1.f);
        return (std::max)(wet, 0.55f * lies);
    };
