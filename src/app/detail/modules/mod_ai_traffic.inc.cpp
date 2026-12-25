    // ===== AI road traffic (openOMSI TrafficSim through omsi_vehicle_ffi, AGPL-3.0) =========================
    // OMSI_AI_TRAFFIC=<cars> or Vista > Trafico IA: the map's random traffic (ailists.cfg /
    // unsched_vehgroups.txt types, every car a full openOMSI vehicle: scripts, animations, paint schemes,
    // trailers) on the lanes of the editor's own paths (the same network the bus autopilot drives), giving way
    // at junctions and stopping at the crossings' traffic lights. Each car type's model is put on the GPU once;
    // every car is clones of it (shared vertex buffers: drawn instanced).
    int ai_traffic_target = 0;
    float ai_traffic_radius = 400.f;
    struct AiTrafficProto {
        // 0 new, 1 read on a worker (model.cfg, .o3d, textures decoded), 2 going up to the GPU a few meshes
        // a frame, 3 ready, -1 failed. A car shows once all its parts are ready (loading a model at once on
        // the main thread froze the editor every time a new type came on the road).
        int state = 0;
        std::shared_ptr<std::atomic<bool>> read_done = std::make_shared<std::atomic<bool>>(false);
        std::shared_ptr<std::optional<omsi::model_cfg::ModelCfgDocument>> model =
            std::make_shared<std::optional<omsi::model_cfg::ModelCfgDocument>>();
        std::size_t next_mesh = 0;
        std::string name;
        bool ok = false;
        std::unordered_map<std::string, std::vector<std::size_t>> by_file; // lower .o3d path -> prototype chunks
        std::vector<std::size_t> all;
        std::unordered_map<std::size_t, std::vector<VehMatlChange>> changes; // prototype chunk -> its lamp slots
        std::unordered_map<std::size_t, int> viewpoint; // prototype chunk -> its mesh's [viewpoint]
        std::unordered_map<std::size_t, std::vector<BusTextTex>> texttex; // prototype chunk -> its [useTextTexture] slots
        std::shared_ptr<VehModelAssets> assets = std::make_shared<VehModelAssets>(); // (the worker's until read_done)
        std::unordered_map<std::wstring, int> tex_asked; // textures looked after once before their mesh goes up
        int budget_wait = 0;                        // pictures its next mesh waited for a share of the texture uploads
    };
    std::unordered_map<std::string, AiTrafficProto> ai_traffic_protos; // lower part file (.bus / .ovh)
    struct AiTrafficCar {
        std::vector<std::size_t> chunks; // per mesh of the car's train (kNoChunk: none)
        std::vector<const std::vector<VehMatlChange>*> changes; // per mesh: its lamp slots (null: none)
        std::vector<std::vector<signed char>> mc_state;
        std::vector<char> hide; // per mesh: [viewpoint] says not for an AI-driven vehicle (bit 4 unset)
        double lamps_t = -1.0;
        bool seen = false;
        // put together over a few pictures (an articulated bus: over 200 meshes): the next mesh to come, -1 done
        int dress_k = -1;
        std::unordered_map<std::string, std::unordered_map<std::string, std::size_t>> dress_used; // part -> file -> taken
        double dressed_t = 0.0;
        bool wait_paint = false; // not shown before its paint is up (it changed its colours in view)
        // [CTC] paint still to show: (mesh index, "ctc:<default>" key, scheme file) until its texture is up
        std::vector<std::tuple<std::size_t, std::string, std::filesystem::path>> paint;
        // its displays (destination, line number, plate): [useTextTexture] slots drawn with its script's strings
        std::vector<BusTextTex> texttex;
        // Seen from the player's bus it moves on between two ticks of the traffic (see ai_move_on): its meshes as the
        // tick left them (_44 = 0: none), of which moment of the traffic's clock, its body's place and speed
        std::vector<XMFLOAT4X4> base;
        double base_at = 0.0, at = -1.0;
        float px = 0.f, py = 0.f, pz = 0.f, vx = 0.f, vy = 0.f, vz = 0.f;
        float ox = 0.f, oy = 0.f, oz = 0.f; // how far on it is drawn
        bool base_new = false, has_v = false;
    };
    std::unordered_map<std::uint64_t, AiTrafficCar> ai_traffic_cars;
    std::unordered_set<std::int64_t> ai_traffic_owners_sent; // (owner << 1 | object) whose lanes went over
    struct AiLanesDue { // (ai_lanes_over)
        std::vector<OoLaneDesc> descs;
        std::vector<float> pts;
        std::vector<float> groups; // (group, density) pairs of every lane's [rule] trafficdensity
        std::size_t owners = 0;
    } ai_lanes_due;
    std::shared_ptr<AiLanesDue> ai_lanes_go; // handed over with the next step of the traffic, on its thread
    double ai_lanes_due_t = 0.0; // the last time nothing was held back
    // Live network: a fingerprint of every owner whose lanes went over (its geometry, .sli / .sco, rules). An owner
    // edited (moved, another .sli, rules) or deleted has its lanes retired and sent again once the edit has settled
    // (the same fingerprint two checks running): the traffic drives the road as it is now.
    std::unordered_map<std::int64_t, std::uint64_t> ai_traffic_sent_fp, ai_traffic_seen_fp;
    double ai_traffic_live_t = 0.0;
    std::unordered_set<std::int64_t> ai_traffic_away;          // sent, their tile streamed out: their lanes stay
    std::unordered_map<std::int64_t, double> ai_traffic_hold;  // changed under a timetable bus: since when it waits
    bool ai_stream_seen = false;                               // the map streamed since the last look at the owners
    // cars that wait for each other at a crossing (ai_jam_check): how long each one has given way, where one was
    // taken off last
    std::unordered_map<std::uint64_t, double> ai_jam_since; // (seconds given way)
    struct AiJamSpot {
        float x = 0.f, y = 0.f;
        double t = 0.0;
    };
    std::vector<AiJamSpot> ai_jam_spots;
    double ai_jam_clock = 0.0, ai_jam_check_t = 0.0; // (seconds of traffic, not of the wall)
    int ai_jams_broken = 0;
    // What the "Auto IA" options ask of the traffic: % of the cars that park and that double-park, the drivers' mood
    // (0 calm .. 100 in a hurry), emergency vehicles sent out an hour. Kept in a small file next to the editor's
    // preferences (ai_life_file).
    struct AiLife {
        float park = 15.f, dbl = 4.f, mood = 50.f, calls = 6.f;
        float motos = 14.f, bicis = 5.f; // % of the vehicles (mod_two_wheels)
        bool sent = false; // the traffic has them
        int stat[7]{0, 0, 0, 0, -1, 0, 0}; // oo_traffic_life
        double stat_t = 0.0;
    } ai_life;
    bool ai_life_spaces_sent = false; // the traffic has the parking spaces (a new one asks for them again)
    std::function<void(double)> ai_life_parking = [](double) {}; // the parking spaces' exchange (mod_parked_cars)
    std::unordered_set<std::int32_t> ai_traffic_light_objs;
    struct AiServiceBus {
        std::uint64_t id = 0;
        std::size_t trip = 0; // index into ai_departures
        double born = 0.0;
        bool own_time = false; // put at the start of its route from the list: its stop times count from then
    };
    std::vector<AiServiceBus> ai_service_buses;   // crossings whose light program the traffic has
    // lanes go over around a ring of points (the view, the bus and 8 points 380 m out) one a quarter second,
    // each 250 m cell again whenever the map streamed in more roads: the cars always find the road on ahead
    // (fed only around the view every 120 m, a car came to the end of what it knew and was taken off)
    std::unordered_map<std::int64_t, std::size_t> ai_traffic_fed_cells; // cell -> map size when fed
    int ai_traffic_ring_i = 0;
    double ai_traffic_feed_t = -1.0, ai_traffic_log_t = 0.0;
    // Ground heights under the AI cars, a 0.5 m grid cell each: a flat two-way table read without a lock (openOMSI
    // steps the cars on several threads); only the main thread or a holder of ai_traffic_ground_query_mu writes.
    constexpr std::int64_t kAiNoCell = (std::numeric_limits<std::int64_t>::min)();
    struct AiGroundTable {
        enum : std::size_t { kSize = std::size_t{1} << 18 };
        struct Slot {
            Slot() : key((std::numeric_limits<std::int64_t>::min)()), val(0) {}
            std::atomic<std::int64_t> key;
            std::atomic<std::uint64_t> val; // height bits << 32 | surface_gen << 1 | read by a car
        };
        std::vector<Slot> slots = std::vector<Slot>(kSize);
        static std::uint64_t pack(float h, std::uint32_t gen, bool used) {
            std::uint32_t b = 0;
            std::memcpy(&b, &h, sizeof(b));
            return (static_cast<std::uint64_t>(b) << 32) | (gen << 1) | (used ? 1u : 0u);
        }
        static float height(std::uint64_t v) {
            const auto b = static_cast<std::uint32_t>(v >> 32);
            float h = 0.f;
            std::memcpy(&h, &b, sizeof(h));
            return h;
        }
        static std::uint32_t gen(std::uint64_t v) { return static_cast<std::uint32_t>(v) >> 1; }
        static std::size_t home(std::int64_t key) {
            return static_cast<std::size_t>((static_cast<std::uint64_t>(key) * 0x9E3779B97F4A7C15ull) >> 46);
        }
        Slot* find(std::int64_t key, std::uint64_t& v) {
            const std::size_t h = home(key);
            for (std::size_t w = 0; w < 2; ++w) {
                Slot& s = slots[h ^ w];
                if (s.key.load() != key) continue;
                v = s.val.load();
                if (s.key.load() == key) return &s; // (not replaced between the two reads)
            }
            return nullptr;
        }
        void put(std::int64_t key, std::uint64_t v) {
            const std::size_t h = home(key);
            Slot* to = nullptr;
            for (std::size_t w = 0; w < 2 && !to; ++w)
                if (slots[h ^ w].key.load() == key) to = &slots[h ^ w];
            for (std::size_t w = 0; w < 2 && !to; ++w)
                if (slots[h ^ w].key.load() == kAiNoCell) to = &slots[h ^ w];
            if (!to) to = &slots[h ^ (evict++ & 1u)];
            to->key.store(kAiNoCell);
            to->val.store(v);
            to->key.store(key);
        }
        std::size_t evict = 0;
    };
    AiGroundTable ai_traffic_ground_table;
    // The highest lane over each 4 m cell, noted once when the lanes go over: a wheel stands on what is under its lane's
    // height, not on a wire, a gantry or a bridge over it (main thread only).
    std::unordered_map<std::int64_t, float> ai_lane_top;
    constexpr float kAiLaneCell = 4.f;
    // what surface_cache_valid looks at, copied while no tick runs: the cars' threads never read the live lists
    struct AiGroundSnap {
        std::uint32_t gen = 0, full_gen = 0;
        std::vector<SurfDirty> dirty;
        float ex = 1e9f, ey = 1e9f; // the view
    } ai_ground_snap;
    auto ai_ground_valid = [&ai_ground_snap](std::uint32_t gen, float x, float y) {
        if (gen >= ai_ground_snap.gen) return true;
        if (gen < ai_ground_snap.full_gen) return false;
        for (const auto& r : ai_ground_snap.dirty)
            if (r.gen > gen && x >= r.x0 && x <= r.x1 && y >= r.y0 && y <= r.y1) return false;
        return true;
    };
    constexpr float kAiGroundCell = 0.5f;
    const auto ai_ground_key = [](int ix, int iy) {
        return (static_cast<std::int64_t>(ix) << 32) ^ static_cast<std::uint32_t>(iy);
    };
    std::mutex ai_traffic_ground_query_mu;
    std::atomic<std::uint64_t> ai_ground_hits{0}, ai_ground_misses{0}, ai_ground_miss_us{0}; // (AI_SLOW)
    // the editor's own surface height (roads, objects, terrain); its lists belong to the main thread
    auto ai_ground_query = [&](std::int64_t key, bool used) {
        const auto q0 = std::chrono::steady_clock::now();
        const float cx = (static_cast<int>(key >> 32) + 0.5f) * kAiGroundCell;
        const float cy = (static_cast<std::int32_t>(static_cast<std::uint32_t>(key)) + 0.5f) * kAiGroundCell;
        std::lock_guard<std::mutex> q(ai_traffic_ground_query_mu);
        float over = camera.target_z + 40.f, lane = -1.e9f;
        const int lx = static_cast<int>(std::floor(cx / kAiLaneCell)), ly = static_cast<int>(std::floor(cy / kAiLaneCell));
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (const auto it = ai_lane_top.find(ai_ground_key(lx + dx, ly + dy)); it != ai_lane_top.end())
                    lane = (std::max)(lane, it->second);
        if (lane > -1.e8f) over = lane + 1.f;
        const float h = bus_ground(cx, cy, over);
        ai_traffic_ground_table.put(key, AiGroundTable::pack(h, ai_ground_snap.gen, used));
        ai_ground_misses.fetch_add(1, std::memory_order_relaxed);
        ai_ground_miss_us.fetch_add(static_cast<std::uint64_t>(
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - q0).count()),
            std::memory_order_relaxed);
        return h;
    };
    // The traffic's tick on a thread of its own, beside the main thread's editor logic: join() waits for it. A cell the
    // table does not hold is asked of the main thread, which answers inside join() (the editor's lists change
    // between frames, so no other thread may read them).
    struct AiTickThread {
        struct Ask {
            std::int64_t key;
            float h = 0.f;
            bool done = false;
        };
        std::mutex mu;
        std::condition_variable cv_work, cv_main, cv_answer;
        std::function<void()> job;
        std::deque<Ask*> asks;
        std::function<float(std::int64_t)> answer; // main thread
        bool busy = false, quit = false;
        bool in_flight = false;            // main thread only
        std::atomic<bool> off_main{false}; // the running tick is not on the main thread
        std::thread th;
        void start(std::function<void()> j) {
            if (!th.joinable()) th = std::thread([this] { run(); });
            in_flight = true;
            off_main.store(true);
            {
                std::lock_guard<std::mutex> lk(mu);
                job = std::move(j);
                busy = true;
            }
            cv_work.notify_one();
        }
        void run() {
            std::unique_lock<std::mutex> lk(mu);
            for (;;) {
                cv_work.wait(lk, [&] { return busy || quit; });
                if (quit) return;
                lk.unlock();
                job();
                lk.lock();
                busy = false;
                cv_main.notify_one();
            }
        }
        float ask(std::int64_t key) {
            Ask a{key};
            std::unique_lock<std::mutex> lk(mu);
            asks.push_back(&a);
            cv_main.notify_one();
            cv_answer.wait(lk, [&] { return a.done; });
            return a.h;
        }
        void join() {
            if (!in_flight) return;
            std::unique_lock<std::mutex> lk(mu);
            for (;;) {
                cv_main.wait(lk, [&] { return !busy || !asks.empty(); });
                if (asks.empty()) break;
                Ask* a = asks.front();
                asks.pop_front();
                lk.unlock();
                const float h = answer(a->key);
                lk.lock();
                a->h = h;
                a->done = true;
                cv_answer.notify_all();
            }
            in_flight = false;
            off_main.store(false);
        }
        // Whether no tick is under way any more, waiting `ms` for it at most. What it asks of the ground is answered on
        // the way (it stands still until then), for 2 ms a picture. (A tick that puts an articulated bus on the road
        // reads it from the disk first: 0.1 to 0.6 s the picture must not wait for.)
        bool settled(double ms = 0.0) {
            if (!in_flight) return true;
            using clock = std::chrono::steady_clock;
            const auto t0 = clock::now();
            auto answered = t0 - std::chrono::seconds(1);
            const auto since = [](clock::time_point t) { return std::chrono::duration<double, std::milli>(clock::now() - t).count(); };
            for (;;) {
                Ask* a = nullptr;
                {
                    std::unique_lock<std::mutex> lk(mu);
                    if (asks.empty() && busy && ms > 0.0) {
                        const double left = ms - since(t0);
                        if (left > 0.05)
                            cv_main.wait_for(lk, std::chrono::duration<double, std::milli>(left), [&] { return !busy || !asks.empty(); });
                    }
                    if (!asks.empty()) {
                        a = asks.front();
                        asks.pop_front();
                    } else if (!busy) {
                        break;
                    }
                }
                if (a) {
                    const float h = answer(a->key);
                    {
                        std::lock_guard<std::mutex> lk(mu);
                        a->h = h;
                        a->done = true;
                    }
                    cv_answer.notify_all();
                    answered = clock::now();
                    if (since(t0) > (std::max)(ms, ai_old_way ? 2.0 : 1.2)) return false;
                    continue;
                }
                if (since(answered) < 0.05) { // (its next question comes within microseconds)
                    std::this_thread::yield();
                    continue;
                }
                if (since(t0) >= ms) return false;
            }
            in_flight = false;
            off_main.store(false);
            return true;
        }
        ~AiTickThread() {
            if (!th.joinable()) return;
            {
                std::lock_guard<std::mutex> lk(mu);
                quit = true;
            }
            cv_work.notify_one();
            th.join();
        }
    } ai_tick;
    ai_tick.answer = [&](std::int64_t key) {
        std::uint64_t v = 0;
        const float cx = (static_cast<int>(key >> 32) + 0.5f) * kAiGroundCell;
        const float cy = (static_cast<std::int32_t>(static_cast<std::uint32_t>(key)) + 0.5f) * kAiGroundCell;
        // (two wheels asked for the same cell)
        if (ai_traffic_ground_table.find(key, v) && ai_ground_valid(AiGroundTable::gen(v), cx, cy))
            return AiGroundTable::height(v);
        return ai_ground_query(key, true);
    };
    // cells a car read for the first time: the main thread fills the ones around them ahead of the wheels
    std::mutex ai_ground_edge_mu;
    std::vector<std::int64_t> ai_ground_edge, ai_ground_stale; // (stale: read once more though something came or went there)
    std::deque<std::int64_t> ai_ground_ahead; // main thread
    std::function<float(float, float)> ai_traffic_ground_fn = [&](float gx, float gy) {
        const int ix = static_cast<int>(std::floor(gx / kAiGroundCell)), iy = static_cast<int>(std::floor(gy / kAiGroundCell));
        const std::int64_t key = ai_ground_key(ix, iy);
        std::uint64_t v = 0;
        auto* slot = ai_traffic_ground_table.find(key, v);
        const bool hit = slot && ai_ground_valid(AiGroundTable::gen(v), (ix + 0.5f) * kAiGroundCell, (iy + 0.5f) * kAiGroundCell);
        if (hit && (v & 1u) && AiGroundTable::gen(v) == ai_ground_snap.gen) return AiGroundTable::height(v);
        // (a height known from before a [surface] object came or went over it: well away from the view a car keeps it for
        //  the few pictures until the main thread has it again, instead of all cars standing still for the answer)
        if (slot && !hit && !ai_old_way && std::hypot(gx - ai_ground_snap.ex, gy - ai_ground_snap.ey) > 80.f) {
            std::lock_guard<std::mutex> lk(ai_ground_edge_mu);
            ai_ground_stale.push_back(key);
            return AiGroundTable::height(v);
        }
        if (!hit || !(v & 1u)) {
            std::lock_guard<std::mutex> lk(ai_ground_edge_mu);
            ai_ground_edge.push_back(key);
        }
        if (hit) {
            const float h = AiGroundTable::height(v);
            slot->val.compare_exchange_strong(v, AiGroundTable::pack(h, ai_ground_snap.gen, true));
            return h;
        }
        return ai_tick.off_main.load() ? ai_tick.ask(key) : ai_ground_query(key, true);
    };
    auto ai_ground_fill_ahead = [&](double budget_ms) {
        ai_ground_ahead.insert(ai_ground_ahead.end(), ai_ground_edge.begin(), ai_ground_edge.end());
        ai_ground_edge.clear();
        while (ai_ground_ahead.size() > 4000) ai_ground_ahead.pop_front(); // (long passed by)
        const auto t0 = std::chrono::steady_clock::now();
        const auto spent = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
        if (ai_ground_stale.size() > 2000) // (the oldest: their cars are gone or ask again)
            ai_ground_stale.erase(ai_ground_stale.begin(), ai_ground_stale.end() - 1000);
        while (!ai_ground_stale.empty() && spent() < budget_ms) {
            const std::int64_t key = ai_ground_stale.back();
            ai_ground_stale.pop_back();
            std::uint64_t v = 0;
            const float cx = (static_cast<int>(key >> 32) + 0.5f) * kAiGroundCell;
            const float cy = (static_cast<std::int32_t>(static_cast<std::uint32_t>(key)) + 0.5f) * kAiGroundCell;
            if (ai_traffic_ground_table.find(key, v) && ai_ground_valid(AiGroundTable::gen(v), cx, cy)) continue;
            (void)ai_ground_query(key, true);
        }
        budget_ms += spent(); // (the cells ahead have a share of their own)
        while (!ai_ground_ahead.empty()) {
            const std::int64_t key = ai_ground_ahead.front();
            ai_ground_ahead.pop_front();
            const int ix = static_cast<int>(key >> 32), iy = static_cast<std::int32_t>(static_cast<std::uint32_t>(key));
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                    std::uint64_t v = 0;
                    const std::int64_t k = ai_ground_key(ix + dx, iy + dy);
                    if (ai_traffic_ground_table.find(k, v) &&
                        ai_ground_valid(AiGroundTable::gen(v), (ix + dx + 0.5f) * kAiGroundCell, (iy + dy + 0.5f) * kAiGroundCell))
                        continue;
                    if (!ai_old_way && spent() > budget_ms) { // (its other cells on the next picture)
                        ai_ground_ahead.push_front(key);
                        return;
                    }
                    (void)ai_ground_query(k, false);
                }
            if (spent() > budget_ms) break;
        }
    };
    // (leaving the editor with a tick under way: it ends before anything it uses goes)
    struct AiTickJoin {
        AiTickThread& t;
        ~AiTickJoin() { t.join(); }
    } ai_tick_join{ai_tick};
    // From here on `ai_traffic` waits for the tick under way first: every use of the traffic by the rest of the main
    // loop is safe without knowing about the thread. Main thread only.
    auto ai_traffic_joined = [&]() -> OoTraffic*& {
        ai_tick.join();
        return ai_traffic;
    };
#define ai_traffic (ai_traffic_joined())

    bool ai_traffic_night = false;
    // the AI cars' lit lamps (10 floats each), read before the tick starts: the coronas and the night lamps of the
    // rest of the frame take them from here - asking the traffic there waited for the whole tick
    std::vector<float> ai_lamps;
    std::size_t ai_lamps_n = 0;
    std::vector<float> ai_lamps_base, ai_lamps_v; // as read, and the speed of the car each one is on (x, y, z)
    double ai_lamps_at = 0.0;
    constexpr std::size_t kAiLampCap = 240;
    // the AI car picked with a click (0: none): its details / delete window (map_editor_run_loop_04)
    std::uint64_t ai_selected_id = 0;
    ai_pick_hook = [&](float mx, float my, float fw, float fh, const float* wvp, float* t_out,
                       std::uint64_t* id_out) -> bool {
        static std::vector<std::size_t> s_chunks;
        s_chunks.clear();
        for (const auto& [id, car] : ai_traffic_cars)
            for (const auto ch : car.chunks)
                if (ch != kNoChunk) s_chunks.push_back(ch);
        if (s_chunks.empty()) return false;
        float t = 1e30f;
        const auto hit = renderer.pick_chunk(mx, my, static_cast<std::uint32_t>(fw), static_cast<std::uint32_t>(fh), wvp,
                                             false, s_chunks.data(), s_chunks.size(), &t);
        if (!hit) return false;
        for (const auto& [id, car] : ai_traffic_cars)
            if (std::find(car.chunks.begin(), car.chunks.end(), *hit) != car.chunks.end()) {
                if (t_out) *t_out = t;
                if (id_out) *id_out = id;
                return true;
            }
        return false;
    };
    const auto ai_traffic_lower = [](std::string t) {
        for (auto& c : t) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return t;
    };
    auto ai_traffic_release_all = [&]() {
        for (auto& [id, car] : ai_traffic_cars)
            for (const auto ch : car.chunks)
                if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
        ai_traffic_cars.clear();
        for (auto it = ai_traffic_protos.begin(); it != ai_traffic_protos.end();) {
            for (const auto ch : it->second.all) renderer.release_chunk_gpu(ch);
            // (a model still read on a worker keeps its entry: the job writes into it)
            if (it->second.state == 1) ++it;
            else it = ai_traffic_protos.erase(it);
        }
    };
    // A timetable bus to be put on the road by the traffic's thread ahead of its next step (it is read from the disk
    // first: a tenth of a second and more, for an articulated one two of them).
    struct AiPutJob {
        bool on = false, done = false; // asked for; tried
        std::size_t di = 0;
        std::vector<std::int64_t> ent; // the track's entries (none: by stations from x, y)
        std::vector<double> stops;
        std::string line, terminus, note;
        double x = 0.0, y = 0.0;
        std::uint64_t id = 0;
    } ai_put_job;
    // How many cars the traffic may have by now while each new one takes long to read (see ai_spawn_target).
    struct AiSpawnPace {
        double car_ms = 0.0;    // what one more car took lately
        double wait_until = 0.0, tried_s = 0.0;
        double density = 1.0;   // cars the traffic keeps per car asked for (the map's curve by the hour, found by trying)
        int before = -1, sent = -1;
        std::atomic<double> step_ms{0.0};
        AiSpawnPace() = default;
        AiSpawnPace& operator=(const AiSpawnPace& o) {
            car_ms = o.car_ms, wait_until = o.wait_until, tried_s = o.tried_s, density = o.density, before = o.before, sent = o.sent;
            step_ms.store(o.step_ms.load());
            return *this;
        }
    } ai_spawn;
    // The cars to ask of the next step, `n` being there and `dt` seconds gone by since the last. New ones come three at a
    // time: with articulated buses that is half a second of one step, all other cars standing still meanwhile. Then one
    // at a time, and the thread at it for a third of the time at most.
    auto ai_spawn_target = [&](int n, int want, float dt, double now) -> int {
        auto& p = ai_spawn;
        const int more = p.before >= 0 ? n - p.before : 0;
        const double ms = p.step_ms.load();
        if (more > 0) p.car_ms = p.car_ms * 0.5 + ms / more * 0.5;
        const bool was_slow = p.car_ms > 25.0;
        p.before = n;
        if (!was_slow) {
            p.density = 1.0;
            p.tried_s = 0.0;
            return want;
        }
        if (p.sent > 0) {
            p.tried_s += dt;
            if (more > 0) {
                p.wait_until = now + 0.002 * ms;
                if (more > 1) p.density = (std::min)(2.0, p.density * 1.15);
                p.tried_s = 0.0;
            } else if (p.tried_s > 0.3) { // (a try is made every quarter of a second)
                p.density = (std::max)(0.15, p.density * 0.85);
                p.tried_s = 0.0;
            }
        }
        if (now < p.wait_until) return 0; // (none; those there stay)
        return (std::clamp)(static_cast<int>(std::ceil((n + 1) / p.density)), 1, want);
    };
    std::deque<std::string> ai_prewarm; // types of the map's lists still to be read ahead of their first car
    std::function<void()> ai_tips_clear = [] {};
    auto ai_traffic_stop = [&]() {
        ai_prewarm.clear();
        ai_traffic_release_all();
        if (ai_traffic) oo_traffic_destroy(ai_traffic);
        ai_traffic = nullptr;
        ai_traffic_owners_sent.clear();
        ai_lanes_due = {};
        ai_lanes_go.reset();
        ai_traffic_sent_fp.clear();
        ai_traffic_seen_fp.clear();
        ai_traffic_away.clear();
        ai_traffic_hold.clear();
        ai_jam_since.clear();
        ai_jam_spots.clear();
        ai_tips_clear();
        ai_traffic_fed_cells.clear();
        ai_traffic_light_objs.clear();
        ai_service_buses.clear();
        ai_bodies_snap.clear();
        ai_body_mats_snap.clear();
        ai_put_job = {};
        ai_spawn = {};
        ai_life.sent = false;
        ai_life_spaces_sent = false;
        ai_life.stat_t = 0.0;
        std::fill(std::begin(ai_life.stat), std::end(ai_life.stat), 0);
        ai_life.stat[4] = -1;
    };
    // (the editor closed with types still being read: the workers leave the rest)
    struct AiReading {
        std::shared_ptr<std::atomic<bool>> on = std::make_shared<std::atomic<bool>>(true);
        ~AiReading() { on->store(false); }
    } ai_reading;
    // a part's model (front or coupled section of a car type) on the GPU once, hidden: the cars clone it
    auto ai_traffic_proto = [&](const std::string& part_file) -> AiTrafficProto& {
        const std::string key = ai_traffic_lower(part_file);
        auto [it, fresh] = ai_traffic_protos.try_emplace(key);
        auto& pr = it->second;
        if (!fresh) return pr;
        pr.state = 1;
        pr.name = omsi::path_text(std::filesystem::u8path(part_file).filename());
        auto done = pr.read_done;
        auto holder = pr.model;
        auto assets = pr.assets;
        // (its textures on three workers, one at a time each: on all cores at once they took the picture's own)
        struct Rest {
            std::atomic<std::size_t> next{0};
            std::atomic<int> left{3};
        };
        omsi::JobSystem::global().submit(
            [part_file, done, holder, assets, alive = ai_reading.on, root = cfg.omsi_root, read = read_model_assets]() {
                bool have = false;
                try {
                    if (alive->load())
                        if (const auto doc = omsi::bus::load_bus(std::filesystem::u8path(part_file))) {
                            auto model = omsi::model_cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*doc));
                            if (model && omsi::model_cfg::primary_lod(*model)) {
                                read(*model, root, assets.get());
                                *holder = std::move(model);
                                have = !assets->texs.empty();
                            }
                        }
                } catch (...) {
                }
                if (!have) {
                    done->store(true, std::memory_order_release);
                    return;
                }
                const auto rest = std::make_shared<Rest>();
                const auto lane = [rest, done, assets, alive]() {
                    while (alive->load()) {
                        const std::size_t i = rest->next.fetch_add(1);
                        if (i >= assets->texs.size()) break;
                        try {
                            gfx::dx12::prefetch_textures_cpu({assets->texs[i]});
                        } catch (...) {
                        }
                    }
                    if (rest->left.fetch_sub(1) == 1) done->store(true, std::memory_order_release);
                };
                omsi::JobSystem::global().submit(lane, omsi::JobSystem::Priority::Low);
                omsi::JobSystem::global().submit(lane, omsi::JobSystem::Priority::Low);
                lane();
            },
            omsi::JobSystem::Priority::Low);
        return pr;
    };
    // The car types of the map's random traffic read ahead, the common ones first, one after the other: the first car of
    // each stood on the road unseen until its model was read. (Not the rare ones of a list, nor the timetable's buses:
    // they would fill the video memory for nothing.)
    auto ai_prewarm_fill = [&]() {
        ai_prewarm.clear();
        if (ai_old_way || cfg.global.root.empty() || cfg.omsi_root.empty()) return;
        const auto low = [](std::string s) {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        std::string named; // the groups on the road; without the file only the first one is
        if (std::ifstream u(cfg.global.root / "unsched_vehgroups.txt", std::ios::binary); u)
            named = low(std::string(std::istreambuf_iterator<char>(u), std::istreambuf_iterator<char>()));
        std::ifstream f(cfg.global.root / "ailists.cfg", std::ios::binary);
        std::vector<std::pair<float, std::string>> found;
        std::string line;
        int at = -1; // lines into an [aigroup_2]; -1 outside
        bool use = false, first = true;
        while (std::getline(f, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
            const std::string l = low(line);
            if (!l.empty() && l[0] == '[') {
                at = l == "[aigroup_2]" ? 0 : -1;
                continue;
            }
            if (at < 0) continue;
            if (++at == 1) {
                use = named.empty() ? first : !l.empty() && named.find(l) != std::string::npos;
                first = false;
                continue;
            }
            if (at == 2 && !l.empty() && l.find(".bus") == std::string::npos && l.find(".ovh") == std::string::npos) use = false; // (a depot)
            if (!use || std::any_of(line.begin(), line.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; })) continue;
            const auto tab = line.find('\t');
            const std::string file = l.substr(0, tab);
            if (file.size() < 5 || (file.substr(file.size() - 4) != ".bus" && file.substr(file.size() - 4) != ".ovh")) continue;
            const float weight = tab == std::string::npos ? 10.f : static_cast<float>(std::atof(line.c_str() + tab + 1));
            if (weight < 5.f) continue;
            const auto u8 = (cfg.omsi_root / std::filesystem::u8path(line.substr(0, tab))).u8string();
            found.emplace_back(weight, std::string(u8.begin(), u8.end()));
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (std::size_t i = 0; i < found.size() && i < 16; ++i) ai_prewarm.push_back(std::move(found[i].second));
        if (!ai_prewarm.empty()) log::info("ai traffic: " + std::to_string(ai_prewarm.size()) + " car types read ahead");
    };
    // the models read so far go up to the GPU, a few milliseconds a frame
    auto ai_traffic_pump_protos = [&](double budget_ms) {
        const auto t0 = std::chrono::steady_clock::now();
        auto spent = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
        for (auto& [key, pr] : ai_traffic_protos) {
            if (pr.state == 1 && pr.read_done->load(std::memory_order_acquire)) pr.state = pr.model->has_value() ? 2 : -1;
            if (pr.state != 2) continue;
            if (spent() > budget_ms) return;
            const auto& model = **pr.model;
            const auto* lod = omsi::model_cfg::primary_lod(model);
            while (lod && pr.next_mesh < lod->meshes.size()) {
                if (spent() > budget_ms) return;
                const auto& mesh = lod->meshes[pr.next_mesh];
                const auto as = pr.assets->meshes.find(mesh.mesh_file);
                if (!ai_old_way && as != pr.assets->meshes.end()) {
                    // its textures at hand first: none is read or decoded here (what the workers could not keep, or
                    // another type has used up meanwhile, they read again)
                    bool wait = false;
                    for (const auto& t : as->second.texs)
                        if (!renderer.texture_file_resident(t))
                            wait |= texture_not_at_hand(pr.tex_asked, t);
                    // (over the picture's share of uploads they would come up later, a night map not at all)
                    if (!wait && !renderer.texture_budget_left() && ++pr.budget_wait < 30) wait = true;
                    if (wait) break;
                }
                pr.budget_wait = 0;
                ++pr.next_mesh;
                if (mesh.mesh_file.empty()) continue;
                const auto o3d_path = model.cfg_path.parent_path() / mesh.mesh_file;
                const auto mapped = o3d::load_mapped_shared(o3d_path);
                if (!mapped || !mapped->valid() || !renderer.append_o3d(*mapped, &mesh)) continue;
                const std::size_t chunk = renderer.chunk_count() - 1;
                renderer.set_chunk_visible(chunk, false);
                // (one-sided, depth-written alpha 2 in file order, as Omsi.exe draws a vehicle: CULLMODE stays
                //  CCW for meshes, ZWRITEENABLE = !noZwrite - see model_cfg_loader apply_omsi_material_state)
                std::string real = as != pr.assets->meshes.end() ? as->second.canon : std::string{};
                if (real.empty()) { // (asks the disk)
                    const auto canon = std::filesystem::weakly_canonical(o3d_path).u8string();
                    real = ai_traffic_lower(std::string(canon.begin(), canon.end()));
                }
                pr.by_file[real].push_back(chunk);
                pr.all.push_back(chunk);
                if (mesh.viewpoint != 0) pr.viewpoint.emplace(chunk, mesh.viewpoint);
                // its [useTextTexture] slots with the model's [texttexture(_enh)] of that index (as the player's bus)
                for (const auto& m : mesh.materials) {
                    if (!m.use_text_texture) continue;
                    const int ti = *m.use_text_texture;
                    if (ti < 0 || static_cast<std::size_t>(ti) >= model.text_textures.size()) continue;
                    auto& slots = pr.texttex[chunk];
                    bool dup = false;
                    for (const auto& e : slots) dup |= e.ti == ti;
                    if (dup) continue;
                    const auto& src = model.text_textures[static_cast<std::size_t>(ti)];
                    BusTextTex e;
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
                    slots.push_back(std::move(e));
                }
                if (auto mc = vehicle_matl_changes(mesh, o3d_path); !mc.empty()) pr.changes.emplace(chunk, std::move(mc));
            }
            if (lod && pr.next_mesh < lod->meshes.size()) continue; // (waits for a texture: the next type meanwhile)
            // (one would show white; not waited for without end)
            if (!ai_old_way && renderer.chunk_textures_late(pr.all) && ++pr.budget_wait < 600) continue;
            pr.state = 3;
            pr.ok = !pr.all.empty();
            log::info("ai traffic: model " + pr.name + " " + std::to_string(pr.all.size()) + " meshes on the GPU");
        }
    };
    // a spline by its id: where each one is in edit_splines, kept from one look to the next (all of them put into a map
    // again three times a second took 1-3 ms)
    std::unordered_map<std::int32_t, std::size_t> ai_spl_index;
    std::size_t ai_spl_index_n = 0;
    std::int32_t ai_spl_index_last = 0;
    auto ai_spl_index_ready = [&]() {
        const std::size_t n = edit_splines.size();
        if (ai_spl_index_n > 0 && (n < ai_spl_index_n || edit_splines[ai_spl_index_n - 1].id != ai_spl_index_last)) {
            ai_spl_index.clear();
            ai_spl_index_n = 0;
        }
        if (ai_spl_index_n == 0) ai_spl_index.reserve(n);
        for (; ai_spl_index_n < n; ++ai_spl_index_n) ai_spl_index.emplace(edit_splines[ai_spl_index_n].id, ai_spl_index_n);
        ai_spl_index_last = n > 0 ? edit_splines[n - 1].id : 0;
    };
    auto ai_spl_find = [&](std::int32_t id) -> const map::SplineInst* {
        for (int tries = 0; tries < 2; ++tries) {
            const auto it = ai_spl_index.find(id);
            if (it == ai_spl_index.end()) return nullptr;
            if (it->second < edit_splines.size() && edit_splines[it->second].id == id) return &edit_splines[it->second];
            ai_spl_index_n = 0; // (the list was changed in its middle: all of it again)
            ai_spl_index.clear();
            ai_spl_index_ready();
        }
        return nullptr;
    };
    // the lanes of the paths around (x, y) not handed over yet (the bus autopilot's own network builder). `most` roads
    // and crossings at the most, and only a share of the new ones worked out: true when there are more
    constexpr std::size_t kAiFeedAll = ~std::size_t{0};
    // Lanes gathered, a few roads a slice, and handed over together: the traffic works its whole network out anew for each
    // hand-over, be it of three lanes (25-45 ms each, up to 14 within a second of driving into new streets).
    // It goes over on the traffic's own thread, before its next step (18 ms of one picture here).
    // Lane ends that meet no other lane. A driver there runs out of road and is gone that moment, in plain view (Omsi.exe
    // does the same, but maps laid by hand leave gaps of a few metres everywhere: of 200 cars asked for 5 were on the
    // road). A gap gets a short lane across it, a real dead end a turn into the lane that comes back.
    struct AiTip {
        float x = 0.f, y = 0.f, z = 0.f, hx = 0.f, hy = 0.f; // the point and the way driven there
        std::int64_t ok = 0;
        OoLaneDesc d{};
        std::size_t looked = 0; // how many starts there were when it was looked at (all bits: nothing more to do)
    };
    std::vector<AiTip> ai_lane_ends, ai_lane_starts;
    struct AiBridge {
        std::int64_t id = 0, from = 0, to = 0;
        int source = 1;
    };
    std::vector<AiBridge> ai_bridges;
    std::int64_t ai_bridge_next = 3000000000ll;
    int ai_bridge_gaps = 0, ai_bridge_turns = 0;
    double ai_bridge_t = 0.0;
    std::size_t ai_bridge_seen = 0;
    const auto ai_tips_add = [&](const OoLaneDesc& d, const float* p, std::int64_t ok) { // p: its points, in the way driven
        const int n = d.n_points;
        const auto tip = [&](int at, int step) {
            AiTip t;
            t.x = p[at * 3], t.y = p[at * 3 + 1], t.z = p[at * 3 + 2];
            for (int k = at + step; k >= 0 && k < n; k += step) {
                t.hx = (p[k * 3] - t.x) * static_cast<float>(step), t.hy = (p[k * 3 + 1] - t.y) * static_cast<float>(step);
                const float l = std::hypot(t.hx, t.hy);
                if (l < 0.05f) continue;
                t.hx /= l, t.hy /= l;
                break;
            }
            t.ok = ok;
            t.d = d;
            return t;
        };
        if (n < 2) return;
        ai_lane_starts.push_back(tip(0, 1));
        ai_lane_ends.push_back(tip(n - 1, -1));
    };
    ai_tips_clear = [&]() {
        ai_lane_ends.clear();
        ai_lane_starts.clear();
        ai_bridges.clear();
        ai_bridge_gaps = ai_bridge_turns = 0;
        ai_bridge_seen = 0;
    };
    // these roads / crossings were changed or deleted: their ends, and the bridges to and from them, go
    auto ai_tips_forget = [&](const std::vector<std::int64_t>& gone) {
        const std::unordered_set<std::int64_t> set(gone.begin(), gone.end());
        const auto of = [&](const AiTip& t) { return set.count(t.ok) != 0; };
        std::erase_if(ai_lane_starts, of);
        std::erase_if(ai_lane_ends, of);
        std::erase_if(ai_bridges, [&](const AiBridge& b) {
            if (!set.count(b.from) && !set.count(b.to)) return false;
            if (ai_traffic) (void)oo_traffic_retire_owner(ai_traffic, b.id, b.source);
            return true;
        });
        for (auto& e : ai_lane_ends) e.looked = 0;
    };
    // The open ends within 520 m (all that is there has been handed over by then); true: lanes are waiting to go over.
    auto ai_bridge_ends = [&](float x, float y) -> bool {
        constexpr float kC = 24.f;
        constexpr std::size_t kDone = ~std::size_t{0};
        const std::size_t have = ai_lane_starts.size();
        const auto key = [&](float px, float py) { return ai_ground_key(static_cast<int>(std::floor(px / kC)), static_cast<int>(std::floor(py / kC))); };
        std::unordered_map<std::int64_t, std::vector<std::size_t>> grid;
        for (std::size_t i = 0; i < ai_lane_starts.size(); ++i)
            if (std::hypot(ai_lane_starts[i].x - x, ai_lane_starts[i].y - y) < 570.f) grid[key(ai_lane_starts[i].x, ai_lane_starts[i].y)].push_back(i);
        int made = 0;
        for (auto& e : ai_lane_ends) {
            if (e.looked == kDone || e.looked == have || std::hypot(e.x - x, e.y - y) > 520.f) continue;
            e.looked = have; // (what comes with the next tiles may be its way on)
            const AiTip *gap = nullptr, *back = nullptr, *over = nullptr, *turn = nullptr;
            float gap_s = 1e9f, back_s = 1e9f, over_s = 1e9f, turn_s = 1e9f;
            bool joined = false;
            for (int gx = -2; gx <= 2 && !joined; ++gx)
                for (int gy = -2; gy <= 2 && !joined; ++gy) {
                    const auto it = grid.find(key(e.x + gx * kC, e.y + gy * kC));
                    if (it == grid.end()) continue;
                    for (const std::size_t i : it->second) {
                        const AiTip& s = ai_lane_starts[i];
                        const float dx = s.x - e.x, dy = s.y - e.y, dist = std::hypot(dx, dy);
                        if (std::fabs(s.z - e.z) > 3.f || dist > 48.f) continue;
                        const float same = e.hx * s.hx + e.hy * s.hy;
                        if (dist < 1.5f) {
                            if (same > 0.f) {
                                joined = true;
                                break;
                            }
                            continue;
                        }
                        const float ahead = (dx * e.hx + dy * e.hy) / dist, into = (dx * s.hx + dy * s.hy) / dist;
                        if (same > 0.4f && ahead > 0.35f && into > 0.35f && dist < 14.f) {
                            const float score = dist * (2.f - same) * (2.f - ahead);
                            if (score < gap_s) gap_s = score, gap = &s;
                        } else if (same < -0.7f && dist > 2.f && dist < 14.f && std::fabs(ahead) * dist < 8.f && !s.d.no_cars && s.ok != e.ok) {
                            // (never round into its own spline's other lane: where a street is cut off cars leave the map, as in Omsi.exe)
                            if (dist < back_s) back_s = dist, back = &s;
                        }
                        // A crossing whose streets are only laid up to it (hand-made maps: the asphalt runs through, the
                        // lanes stop at the lights): straight over it into the lane opposite, or round its near corner.
                        const float side = dx * e.hy - dy * e.hx; // m to the right
                        const bool open = !s.d.no_cars && s.d.density > 0.f;
                        if (same > 0.85f && ahead > 0.9f && into > 0.9f && std::fabs(side) < 5.f) {
                            const float score = dist + 5.f * std::fabs(side) + (open ? 0.f : 60.f);
                            if (score < over_s) over_s = score, over = &s;
                        } else if (std::fabs(same) < 0.5f && ahead > 0.25f && into > 0.25f && dist > 4.f && dist < 30.f && open) {
                            const float score = dist + (side > 0.f ? 0.f : 15.f);
                            if (score < turn_s) turn_s = score, turn = &s;
                        }
                    }
                }
            if (joined) {
                e.looked = kDone;
                continue;
            }
            const bool cross = !gap && (over || turn);
            const AiTip* tos[2] = {gap ? gap : over ? over : turn ? turn : back, cross && over && turn ? turn : nullptr};
            for (const AiTip* to : tos) {
            if (!to) continue;
            e.looked = kDone;
            OoLaneDesc d = to->d;
            d.source = gap ? 1 : 2; // (a turn, or a way over a crossing, gives way as a lane of a crossing does)
            d.id = ai_bridge_next++;
            d.path = 0;
            d.reversed = 0;
            d.offset = 0.f;
            d.light_object = -1;
            d.light_index = -1;
            d.n_groups = 0;
            d.group_first = static_cast<std::int32_t>(ai_lanes_due.groups.size() / 2);
            d.width = (std::min)(d.width, e.d.width);
            d.n_points = 11;
            if (!gap && to != over) d.speed_limit_kmh = to == turn ? 25.f : 15.f;
            const float dist = std::hypot(to->x - e.x, to->y - e.y), pull = gap || cross ? dist * (to == turn ? 1.2f : 1.f) : dist * 2.2f;
            for (int k = 0; k <= 10; ++k) {
                const float t = static_cast<float>(k) * 0.1f, t2 = t * t, t3 = t2 * t;
                const float a = 2.f * t3 - 3.f * t2 + 1.f, b = t3 - 2.f * t2 + t, c = 3.f * t2 - 2.f * t3, g = t3 - t2;
                ai_lanes_due.pts.insert(ai_lanes_due.pts.end(), {a * e.x + b * pull * e.hx + c * to->x + g * pull * to->hx,
                                                                a * e.y + b * pull * e.hy + c * to->y + g * pull * to->hy, e.z + (to->z - e.z) * t});
            }
            ai_lanes_due.descs.push_back(d);
            ai_bridges.push_back({d.id, e.ok, to->ok, d.source});
            ++(gap || cross ? ai_bridge_gaps : ai_bridge_turns);
            ++made;
            }
        }
        if (made == 0) return false;
        ai_lanes_due.owners += static_cast<std::size_t>(made);
        log::info("ai traffic: " + std::to_string(made) + " open lane ends closed (" + std::to_string(ai_bridge_gaps) + " gaps and crossings, " +
                  std::to_string(ai_bridge_turns) + " turns back in all)");
        return true;
    };
    const auto ai_lanes_add = [](OoTraffic* const sim, const AiLanesDue& due, float x, float y) {
        if (!due.descs.empty() && sim) {
            // FEDITOR_AI_DUMP=<file>: every lane handed over, a line each (tests)
            if (static const char* s_dump = std::getenv("FEDITOR_AI_DUMP"); s_dump && *s_dump) {
                std::ofstream f(s_dump, std::ios::app);
                std::size_t at = 0;
                for (const auto& d : due.descs) {
                    f << "L " << d.id << ' ' << d.source << ' ' << d.path << ' ' << d.reversed << ' ' << d.density << ' ' << d.n_groups << ' ' << d.no_cars << ' '
                      << d.rule_bus << ' ' << d.rule_trucks << ' ' << d.light_index << ' ' << d.n_points;
                    for (int k = 0; k < d.n_points * 3; ++k) f << ' ' << due.pts[at + static_cast<std::size_t>(k)];
                    for (int k = 0; k < d.n_groups * 2; ++k) f << (k ? ' ' : '|') << due.groups[static_cast<std::size_t>(d.group_first) * 2 + static_cast<std::size_t>(k)];
                    f << '\n';
                    at += static_cast<std::size_t>(d.n_points) * 3;
                }
            }
            const int added = oo_traffic_add_lanes(sim, due.descs.data(), due.descs.size(), due.pts.data(),
                                                   due.groups.empty() ? nullptr : due.groups.data());
            log::info("ai traffic: +" + std::to_string(added) + " lanes from " + std::to_string(due.owners) +
                      " roads / crossings around (" + std::to_string(static_cast<int>(x)) + "," +
                      std::to_string(static_cast<int>(y)) + "), " + std::to_string(oo_traffic_lane_count(sim)) +
                      " in all");
        }
    };
    auto ai_lanes_over = [&](float x, float y) {
        if (ai_lanes_go) { // (the ones before first)
            ai_lanes_add(ai_traffic, *ai_lanes_go, x, y);
            ai_lanes_go.reset();
        }
        if (ai_lanes_due.descs.empty() || !ai_traffic) {
        } else if (ai_old_way || oo_traffic_lane_count(ai_traffic) < 300) {
            ai_lanes_add(ai_traffic, ai_lanes_due, x, y);
        } else {
            ai_lanes_go = std::make_shared<AiLanesDue>(std::move(ai_lanes_due));
        }
        ai_lanes_due = {};
    };
#include "mod_two_wheels.inc.cpp"
    auto ai_traffic_feed = [&](float x, float y, std::size_t most = ~std::size_t{0}) -> bool {
        AiNet keep = std::move(ai_net);
        ai_build_quiet = true;
        ai_build_skip = &ai_traffic_owners_sent;
        ai_build_most = most == kAiFeedAll ? 0 : 1500;
        ai_build(x, y);
        ai_build_most = 0;
        ai_build_skip = nullptr;
        ai_build_quiet = false;
        AiNet around = std::move(ai_net);
        ai_net = std::move(keep);
        bool more = ai_build_more;
        if (around.paths.empty()) { // (nothing new here)
            if (!more) ai_lanes_over(x, y);
            return more;
        }
        ensure_edit_obj_index();
        ai_spl_index_ready();
        auto& descs = ai_lanes_due.descs;
        auto& pts = ai_lanes_due.pts;
        auto& groups = ai_lanes_due.groups;
        auto rules_of = [&](const AiPath& ap) -> const std::vector<map::PathRuleEntry>* {
            if (ap.from_object) {
                const auto it = edit_obj_by_id.find(ap.owner);
                return it != edit_obj_by_id.end() && it->second ? &it->second->path_rules : nullptr;
            }
            const auto* sp = ai_spl_find(ap.owner);
            return sp ? &sp->path_rules : nullptr;
        };
        auto kw_is = [](const std::string& k, const char* w) {
            if (k.size() != std::strlen(w)) return false;
            for (std::size_t i = 0; i < k.size(); ++i)
                if (std::tolower(static_cast<unsigned char>(k[i])) != w[i]) return false;
            return true;
        };
        std::unordered_set<std::int64_t> owners_now;
        for (const auto& ap : around.paths) {
            const std::int64_t ok = (static_cast<std::int64_t>(ap.owner) << 1) | (ap.from_object ? 1 : 0);
            if (ai_traffic_owners_sent.count(ok)) continue;
            if (owners_now.size() >= most && !owners_now.count(ok)) {
                more = true;
                continue;
            }
            owners_now.insert(ok);
            if (ap.pts.size() < 2) continue;
            std::int64_t was = kAiNoCell;
            const auto lane_at = [&](float x, float y, float z) {
                const std::int64_t c = ai_ground_key(static_cast<int>(std::floor(x / kAiLaneCell)),
                                                     static_cast<int>(std::floor(y / kAiLaneCell)));
                if (c == was) return; // (the height at its first point will do: the wheels have a metre over it)
                was = c;
                const auto [it, fresh] = ai_lane_top.try_emplace(c, z);
                if (!fresh) it->second = (std::max)(it->second, z);
            };
            for (std::size_t k = 0; k + 1 < ap.pts.size(); ++k) { // (a straight may have its two ends only)
                const auto &a = ap.pts[k], &b = ap.pts[k + 1];
                const int n = (std::max)(1, static_cast<int>(std::ceil(std::hypot(b[0] - a[0], b[1] - a[1]) / kAiLaneCell)));
                for (int s = 0; s <= n; ++s) {
                    const float t = static_cast<float>(s) / static_cast<float>(n);
                    lane_at(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t);
                }
            }
            OoLaneDesc d{};
            d.kind = 0;
            d.width = ap.width;
            d.turn = ap.turn;
            d.offset = ap.offset;
            // ([crossingproblem] not passed on: it makes the meeting place both whole lanes - a car waited until
            //  the other had driven its whole path, as Omsi.exe stalls with it; the geometric meeting place decides)
            d.crossing_problem = 0;
            d.speed_limit_kmh = ap.speed_limit;
            d.density = 1.f;
            d.priority = -1.f;
            d.source = ap.from_object ? 2 : 1;
            d.id = ap.owner;
            d.path = ap.path_index;
            d.light_object = -1;
            d.light_index = -1;
            const std::size_t g0 = groups.size() / 2;
            if (const auto* rules = rules_of(ap)) {
                float dens0 = -1.f, dens_max = 0.f;
                for (const auto& r : *rules) {
                    if (r.path_index != ap.path_index || r.kill) continue;
                    if (kw_is(r.keyword, "trafficdensity")) {
                        if (r.extra == 0) dens0 = r.value;
                        dens_max = (std::max)(dens_max, r.value);
                        // per group, as Omsi.exe keeps it: which AI groups may spawn and drive on the path
                        groups.push_back(static_cast<float>((std::max)(0, static_cast<int>(r.extra))));
                        groups.push_back(r.value);
                    } else if (kw_is(r.keyword, "no_cars")) {
                        d.no_cars = 1;
                    } else if (kw_is(r.keyword, "buses") || kw_is(r.keyword, "bus")) {
                        d.rule_bus = 1;
                    } else if (kw_is(r.keyword, "trucks")) {
                        d.rule_trucks = 1;
                    } else if (kw_is(r.keyword, "overtaking_prohib")) {
                        d.no_overtaking = 1;
                    } else if (kw_is(r.keyword, "priority")) {
                        d.priority = r.value;
                    }
                }
                // (openOMSI path_densities: the first group's density, else 1, and at least any group's)
                d.density = (std::max)(dens0 >= 0.f ? dens0 : 1.f, dens_max);
            }
            if (ap.light_obj >= 0 && ap.light_idx >= 0) {
                const auto it = edit_obj_by_id.find(ap.light_obj);
                if (it != edit_obj_by_id.end() && it->second) {
                    const auto u8 = it->second->sco_path.u8string();
                    if (oo_traffic_light_program(ai_traffic, ap.light_obj, std::string(u8.begin(), u8.end()).c_str()) >= 0) {
                        ai_traffic_light_objs.insert(ap.light_obj);
                        d.light_object = ap.light_obj;
                        d.light_index = ap.light_idx;
                    }
                }
            }
            d.group_first = static_cast<std::int32_t>(g0);
            d.n_groups = static_cast<std::int32_t>(groups.size() / 2 - g0);
            for (const bool rev : {false, true}) {
                if ((ap.dir == 0 && rev) || (ap.dir == 1 && !rev)) continue;
                OoLaneDesc e = d;
                e.reversed = rev ? 1 : 0;
                e.n_points = static_cast<std::int32_t>(ap.pts.size());
                if (!rev)
                    for (const auto& q : ap.pts) pts.insert(pts.end(), {q[0], q[1], q[2]});
                else
                    for (auto it = ap.pts.rbegin(); it != ap.pts.rend(); ++it) pts.insert(pts.end(), {(*it)[0], (*it)[1], (*it)[2]});
                descs.push_back(e);
                if (!ap.from_object)
                    if (const auto* sp = ai_spl_find(ap.owner)) {
                        const auto strip = two_wheels_strip(*sp, ap, rev);
                        oo_traffic_bike_strip(ai_traffic, ap.owner, ap.path_index, rev ? 1 : 0, strip[0], strip[1]);
                    }
                ai_tips_add(e, pts.data() + pts.size() - static_cast<std::size_t>(e.n_points) * 3, ok);
            }
        }
        ai_lanes_due.owners += owners_now.size();
        if (!more || most == kAiFeedAll || oo_traffic_lane_count(ai_traffic) < 300) ai_lanes_over(x, y);
        ai_traffic_owners_sent.insert(owners_now.begin(), owners_now.end());
        for (const std::int64_t ok : owners_now) {
            const std::int32_t oid = static_cast<std::int32_t>(ok >> 1);
            if (ok & 1) {
                const auto it = edit_obj_by_id.find(oid);
                if (it != edit_obj_by_id.end() && it->second) ai_traffic_sent_fp[ok] = ai_fp_object(*it->second);
            } else if (const auto* sp = ai_spl_find(oid)) {
                ai_traffic_sent_fp[ok] = ai_fp_spline(*sp);
            }
            ai_traffic_seen_fp.erase(ok);
        }
        return more;
    };
    // A timetable bus put on a replaced lane: those stay in the network's list, 100 km down, and a trip's track finds
    // them by their owner. Such a bus is taken off again (true: it was one).
    auto ai_bus_on_retired_lane = [&](std::uint64_t id) {
        const std::int32_t n = oo_traffic_car_count(ai_traffic);
        for (std::int32_t i = n - 1; i >= 0; --i) {
            std::uint64_t cid = 0;
            std::int32_t mc = 0;
            float m[16]{};
            if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || cid != id) continue;
            if (!oo_traffic_car_body(ai_traffic, i, m) || m[14] > -50000.f) return false;
            (void)oo_traffic_remove_car(ai_traffic, id);
            return true;
        }
        return false;
    };
    // the owners edited / deleted since their lanes went over: lanes out, the new ones in (see ai_traffic_sent_fp)
    // (all: every one; else a quarter of them, the next one with each call)
    unsigned ai_live_part = 0;
    int ai_live_streamed = 0; // calls for which the map still counts as having streamed: a whole round of the quarters
    auto ai_traffic_live_refresh = [&](bool all = true) {
        if (!ai_traffic || ai_traffic_sent_fp.empty()) return;
        if (!ai_lanes_due.descs.empty() || ai_lanes_go) return; // (roads counted as sent whose lanes are still to go over: in a moment)
        // (while the streaming works its lists out on a thread they are empty here: every road read as deleted, its
        //  lanes were replaced and the buses on them went)
        if (stream_lists_job) return;
        if (ai_stream_seen || stream_busy()) ai_live_streamed = 5;
        const bool streamed = ai_live_streamed > 0;
        if (streamed) ai_live_streamed -= all ? 5 : 1;
        if (ai_live_streamed < 0) ai_live_streamed = 0;
        ai_stream_seen = stream_busy();
        ai_live_part = (ai_live_part + 1u) & 3u;
        ensure_edit_obj_index();
        ai_spl_index_ready();
        std::vector<std::int64_t> redo;
        std::vector<std::pair<float, float>> where;
        const double t_now = glfwGetTime();
        int n_gone = 0, n_held = 0;
        // the timetable buses that may not lose their road now: just put down, or the map still loading
        std::vector<std::array<float, 2>> keep_at;
        bool keep_read = false;
        const std::int32_t sel_spl = selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()
                                         ? edit_splines[static_cast<std::size_t>(selected_spline)].id : -1;
        const std::int32_t sel_obj = selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()
                                         ? edit_objects[static_cast<std::size_t>(selected_object)].id : -1;
        const auto under_bus = [&](std::int64_t ok, std::int32_t oid, float x, float y) {
            if (!keep_read) {
                keep_read = true;
                const int nc = ai_service_buses.empty() ? 0 : oo_traffic_car_count(ai_traffic);
                for (int i = 0; i < nc; ++i) {
                    std::uint64_t cid = 0;
                    int mc = 0;
                    float m[16]{};
                    if (!oo_traffic_car(ai_traffic, i, &cid, &mc)) continue;
                    for (const auto& b : ai_service_buses)
                        if (b.id == cid && (stream_busy() || t_now - b.born < 20.0) && oo_traffic_car_body(ai_traffic, i, m))
                            keep_at.push_back({m[12], m[13]});
                }
            }
            const map::SplineInst* s = nullptr;
            if (!(ok & 1)) s = ai_spl_find(oid);
            for (const auto& b : keep_at) {
                if (!s) {
                    if (std::hypot(x - b[0], y - b[1]) < 90.f) return true;
                    continue;
                }
                for (int q = 0; q <= 4; ++q) {
                    const auto c = spline::evaluate_spline(*s, s->length * 0.25f * static_cast<float>(q));
                    if (std::hypot(c.x - b[0], c.y - b[1]) < 70.f) return true;
                }
            }
            return false;
        };
        for (const auto& [ok, sent] : ai_traffic_sent_fp) {
            if (!all && ((static_cast<std::uint64_t>(ok) * 0x9E3779B97F4A7C15ull) >> 62) != ai_live_part) continue;
            const std::int32_t oid = static_cast<std::int32_t>(ok >> 1);
            std::uint64_t now_fp = 0;
            bool exists = false;
            float x = 0.f, y = 0.f;
            if (ok & 1) {
                const auto it = edit_obj_by_id.find(oid);
                if (it != edit_obj_by_id.end() && it->second) {
                    exists = true;
                    now_fp = ai_fp_object(*it->second);
                    x = it->second->position.x;
                    y = it->second->position.y;
                }
            } else if (const auto* sp = ai_spl_find(oid)) {
                exists = true;
                now_fp = ai_fp_spline(*sp);
                x = sp->position.x;
                y = sp->position.y;
            }
            if (exists) ai_traffic_away.erase(ok);
            if (exists && now_fp == sent) {
                ai_traffic_hold.erase(ok);
                ai_traffic_seen_fp.erase(ok);
                continue;
            }
            // (its tile streamed out, not deleted: the lanes are right as they are, and there when it comes back)
            if (!exists && !((ok & 1) ? editor_deleted_object_ids.count(oid) : editor_deleted_spline_ids.count(oid)) &&
                (streamed || ai_traffic_away.count(ok))) {
                ai_traffic_away.insert(ok);
                continue;
            }
            if (exists) {
                // still being dragged: wait until it stays put for one check
                auto [sit, fresh] = ai_traffic_seen_fp.try_emplace(ok, now_fp);
                if (fresh || sit->second != now_fp) {
                    sit->second = now_fp;
                    continue;
                }
                // (the loading map set a value of it: not under a bus that was just put there. What the user edits goes on)
                if (oid != ((ok & 1) ? sel_obj : sel_spl) && under_bus(ok, oid, x, y)) {
                    const double since = ai_traffic_hold.try_emplace(ok, t_now).first->second;
                    if (t_now - since < 30.0) {
                        ++n_held;
                        continue;
                    }
                }
                where.emplace_back(x, y);
            } else {
                ++n_gone;
            }
            redo.push_back(ok);
        }
        if (n_held > 0) {
            static double s_held_log_t = -100.0;
            if (t_now - s_held_log_t > 10.0) {
                s_held_log_t = t_now;
                log::info("ai traffic: " + std::to_string(n_held) + " changed roads / crossings wait for a timetable bus on them");
            }
        }
        if (redo.empty()) return;
        int retired = 0;
        ai_tips_forget(redo);
        for (const std::int64_t ok : redo) {
            retired += oo_traffic_retire_owner(ai_traffic, ok >> 1, (ok & 1) ? 2 : 1);
            ai_traffic_owners_sent.erase(ok);
            // (and the paths computed from its old shape: the rebuild read them back from this cache, so an
            //  edited road or crossing kept its old lanes for the traffic)
            ai_path_cache.erase(ok);
            ai_traffic_sent_fp.erase(ok);
            ai_traffic_seen_fp.erase(ok);
            ai_traffic_hold.erase(ok);
            ai_traffic_away.erase(ok);
        }
        // their lanes again (and those of anything new around), right away where they are
        std::unordered_set<std::int64_t> cells;
        constexpr float kCell = 250.f;
        for (const auto& [x, y] : where) {
            const std::int64_t cell = (static_cast<std::int64_t>(std::floor(x / kCell)) << 32) ^
                                      static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(y / kCell)));
            if (!cells.insert(cell).second || cells.size() > 4) continue;
            ai_traffic_feed((std::floor(x / kCell) + 0.5f) * kCell, (std::floor(y / kCell) + 0.5f) * kCell);
        }
        ai_traffic_fed_cells.clear(); // (the ring feeds the rest again)
        ai_net.cx = 1e9f;             // (the bus autopilot's network too)
        log::info("ai traffic: live update, " + std::to_string(redo.size()) + " edited roads / crossings, " +
                  std::to_string(retired) + " lanes replaced (" + std::to_string(n_gone) + " deleted, first " +
                  std::to_string(redo.front() >> 1) + ((redo.front() & 1) ? " .sco)" : " .sli)"));
    };
    // Timetable buses: the map's trips (TTData) served by its AI buses, as Omsi.exe runs the timetable. A trip
    // whose track starts near the view gets a bus now and then (OMSI_AI_SERVICE=<n>, default 4 at once); it drives
    // the track's lanes and serves its stations at their times (openOMSI BusService).
    double ai_service_t = -100.0;
    // The timetable as it runs (Omsi.exe / openOMSI timetable_run): every tour's trips at their departure times. A
    // departure under way now is somewhere on its track - where, follows from the trip's station times and the
    // clock (no simulation off screen: the position is worked out). Where that point lies in the loaded network
    // near the view, its bus is put there and drives on, serving the stations left at their times; it goes once
    // its trip is done or the view is far from it, and comes back where it should be when the view returns.
    // Moving the clock puts every bus where the new time has it.
    struct AiDeparture {
        std::size_t trip = 0;
        int profile = 0;
        double dep_min = 0.0, dur_min = 0.0;
        std::vector<float> times;      // minutes from departure, per station
        std::vector<int> station_entry; // track entry index per station (-1 unknown)
    };
    std::vector<AiDeparture> ai_departures;
    // Herramientas > Buses IA: every departure of the day by line (made with the departures, by their time of day)
    struct AiLineGroup {
        std::string line;
        std::vector<std::size_t> deps; // indices into ai_departures
        bool open = false;
    };
    std::vector<AiLineGroup> ai_line_groups;
    int ai_buses_running = 0; // departures under way now on the whole map, seen or not
    std::uint64_t ai_drive_request = 0;
    std::uint64_t ai_follow_id = 0, ai_follow_pick = 0;
    // The bus picked in the list (Seguir / Conducir / Poner ahora / Ir a su hora), until it is on the road. It is
    // looked after every frame (ai_pick_frame), not at the timetable's own pace of every two seconds.
    std::size_t ai_pending_follow = static_cast<std::size_t>(-1), ai_pending_drive = static_cast<std::size_t>(-1);
    bool ai_pending_start = false; // where its route begins, its stop times counted from now (else where the clock has it)
    // why the pending bus is not on the map yet (shown in the list, logged every 10 s), since when it waits, and
    // the station tile the camera was sent to for it
    std::string ai_pending_why;
    double ai_pending_t0 = 0.0, ai_pending_try_t = -100.0, ai_pending_goto_t = -100.0;
    int ai_pending_tile = -1;
    int ai_pending_skip = 0;           // route entries passed over: something stands where it would start
    std::size_t ai_pending_fed = 0;    // points along its route whose lanes went over, for the map size below
    std::size_t ai_pending_fed_map = 0;
    // the picked bus once on the road: put again if its lane is replaced under it while the map settles
    std::uint64_t ai_picked_id = 0;
    std::size_t ai_pick_di = 0;
    bool ai_pick_start = false, ai_pick_shown = false;
    int ai_pick_again = 0;
    double ai_pick_t0 = 0.0, ai_pick_placed_t = 0.0;
    double ai_pick_base = 0.0;                 // the clock (minutes) its stop times count from, when put at its start
    float ai_pick_x = 0.f, ai_pick_y = 0.f;    // where it was last
    // the picked bus went with its road: back to where it was, the camera left alone (else: as picked in the list)
    struct AiPickResume {
        bool on = false, followed = false;
        float x = 0.f, y = 0.f;
        double base = 0.0, t = 0.0;
    } ai_resume;
    // where the camera is to go (editor space): handled in the run loop by teleport_camera_to_entrypoint, which the
    // streaming follows (setting the camera target alone did not bring the bus's tiles in)
    std::optional<std::array<float, 2>> ai_goto_request;
    bool ai_departures_built = false;
    double ai_service_clock = -1.0;
    std::unordered_set<std::size_t> ai_departures_done; // served already (not again until the clock is moved)
    auto ai_service_build = [&]() {
        ai_departures_built = true;
        auto& tm = omsi::tt::global_tt_man();
        if (!tm.loaded) tm.ensure_loaded_now(cfg.global.root);
        std::unordered_map<std::string, std::size_t> by_name;
        for (std::size_t i = 0; i < tm.data.trips.size(); ++i) {
            std::string n = tm.data.trips[i].name;
            for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            by_name.emplace(n, i);
        }
        for (const auto& ln : tm.data.lines)
            for (const auto& tour : ln.tours)
                for (const auto& tt : tour.trips) {
                    std::string n = tt.trip_name;
                    for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    const auto it = by_name.find(n);
                    if (it == by_name.end()) continue;
                    AiDeparture d;
                    d.trip = it->second;
                    d.profile = tt.profile_index;
                    d.dep_min = tt.departure_minutes;
                    d.times = tm.station_times(static_cast<int>(d.trip), d.profile);
                    if (d.times.empty()) continue;
                    d.dur_min = d.times.back();
                    for (const auto& stn : tm.data.trips[d.trip].stations) d.station_entry.push_back(stn.typ2 ? -1 : stn.track_entry_index);
                    ai_departures.push_back(std::move(d));
                }
        // by line for the list: the lines in natural order (9 before 84 before 84A), each one's departures by time of day
        ai_line_groups.clear();
        std::unordered_map<std::string, std::size_t> group_of;
        for (std::size_t di = 0; di < ai_departures.size(); ++di) {
            const std::string& ln = tm.data.trips[ai_departures[di].trip].line;
            const auto [git, fresh] = group_of.try_emplace(ln, ai_line_groups.size());
            if (fresh) {
                ai_line_groups.emplace_back();
                ai_line_groups.back().line = ln;
            }
            ai_line_groups[git->second].deps.push_back(di);
        }
        for (auto& g : ai_line_groups)
            std::stable_sort(g.deps.begin(), g.deps.end(), [&](std::size_t a, std::size_t b) {
                return std::fmod(ai_departures[a].dep_min, 1440.0) < std::fmod(ai_departures[b].dep_min, 1440.0);
            });
        std::sort(ai_line_groups.begin(), ai_line_groups.end(), [](const AiLineGroup& a, const AiLineGroup& b) {
            const auto digit = [](char c) { return c >= '0' && c <= '9'; };
            std::size_t i = 0, j = 0;
            while (i < a.line.size() && j < b.line.size()) {
                if (digit(a.line[i]) && digit(b.line[j])) {
                    std::uint64_t na = 0, nb = 0;
                    for (; i < a.line.size() && digit(a.line[i]); ++i) na = na * 10 + static_cast<std::uint64_t>(a.line[i] - '0');
                    for (; j < b.line.size() && digit(b.line[j]); ++j) nb = nb * 10 + static_cast<std::uint64_t>(b.line[j] - '0');
                    if (na != nb) return na < nb;
                    continue;
                }
                const int ca = std::tolower(static_cast<unsigned char>(a.line[i])), cb = std::tolower(static_cast<unsigned char>(b.line[j]));
                if (ca != cb) return ca < cb;
                ++i;
                ++j;
            }
            const std::size_t ra = a.line.size() - i, rb = b.line.size() - j;
            return ra != rb ? ra < rb : a.line < b.line;
        });
        log::info("ai traffic: timetable " + std::to_string(ai_departures.size()) + " departures in " +
                  std::to_string(tm.data.lines.size()) + " lines");
    };
    // the platform side of a stop object for openOMSI (its 6th [busstop] string, as OMSI reads it), once per object
    std::unordered_set<std::int32_t> ai_stop_sides_sent;
    auto ai_stop_side = [&](std::int32_t id) {
        static OoTraffic* s_sides_for = nullptr; // (a new traffic after Trafico IA off / on: every side again)
        if (s_sides_for != ai_traffic) {
            s_sides_for = ai_traffic;
            ai_stop_sides_sent.clear();
        }
        if (!ai_traffic || !ai_stop_sides_sent.insert(id).second) return;
        ensure_edit_obj_index();
        float side = 0.f;
        if (const auto it = edit_obj_by_id.find(id); it != edit_obj_by_id.end() && it->second && it->second->strings.size() > 5) {
            try {
                side = std::clamp(std::stof(it->second->strings[5]), 0.f, 2.f);
            } catch (...) {
            }
        }
        oo_traffic_stop_side(ai_traffic, id, side);
    };
    // Minutes into departure `d` at the clock's `clock_min` (past midnight counted on); from its duration on: not under way.
    auto ai_departure_rel = [](const AiDeparture& d, double clock_min) {
        double rel = clock_min - d.dep_min;
        while (rel < 0.0) rel += 1440.0;
        return rel;
    };
    // A stop of a trip, if its object is loaded (as trip_stop_position with `exact`, by the object index: that one
    // walks every object of the map per stop).
    auto ai_stop_pos = [&](std::int32_t id, std::array<float, 3>& out) {
        ensure_edit_obj_index();
        const auto it = edit_obj_by_id.find(id);
        if (it == edit_obj_by_id.end() || !it->second) return false;
        const auto& ob = *it->second;
        const auto* sco = sco::load_sco(ob.sco_path);
        const float tz = (sco && sco::skip_terrain_add(*sco)) ? 0.f : sample_terrain_editor_xy(ob.position.x, ob.position.y);
        out = {ob.position.x, ob.position.y, ob.position.z + tz};
        return true;
    };
    // The camera to where the picked bus goes (the streaming follows it).
    auto ai_pending_go = [&](float x, float y, double now) {
        if (ai_resume.on || now - ai_pending_goto_t < 0.3) return false;
        ai_pending_goto_t = now;
        stream_near_first = true;
        ai_goto_request = std::array<float, 2>{x, y};
        return true;
    };
    auto ai_pending_go_station = [&](const omsi::tt::Trip& tr, std::size_t q, double now) {
        const int ti = q < tr.stations.size() ? tr.stations[q].tile_index : -1;
        if (ti < 0 || ti >= static_cast<int>(cfg.global.tiles.size()) || ti == ai_pending_tile) return;
        const auto& tl = cfg.global.tiles[static_cast<std::size_t>(ti)];
        const auto [wx, wy] = world_from_tile_local(150.f, 150.f, tl.grid_x, tl.grid_y);
        if (ai_pending_go(wx - tile_ox, wy - tile_oy, now)) ai_pending_tile = ti;
    };
    // The picked bus's lanes to the traffic right away, one point of its route a frame (a feed reaches 450 m; the
    // ring round the view took up to 2.5 s to come by). True once all went over; the map grown: again.
    auto ai_pending_feed = [&](const std::vector<std::array<float, 2>>& along) {
        const std::size_t map_n = edit_splines.size() + edit_objects.size();
        if (ai_pending_fed_map != map_n) {
            ai_pending_fed_map = map_n;
            ai_pending_fed = 0;
        }
        if (ai_pending_fed < along.size()) {
            ai_traffic_feed(along[ai_pending_fed][0], along[ai_pending_fed][1]);
            ++ai_pending_fed;
            ai_pending_try_t = -100.0; // (on with it next frame)
        }
        return ai_pending_fed >= along.size();
    };
    struct AiPutCount {
        int run = 0, track = 0, loaded = 0, close = 0, fail = 0;
        int retired = 0; // buses that came out on a replaced lane
    };
    // Departure `di` on the road, `rel` minutes into its trip. pick: the one chosen in the list - the camera goes to
    // it, its lanes go over first, and why it has to wait is told. at_start: where its route begins, its stop times
    // counted from now. The car's id, 0 when it could not be put (yet).
    // (kAiPutQueued: ai_put_job holds it, the traffic's thread puts it down; not for a picked one)
    static constexpr std::uint64_t kAiPutQueued = ~std::uint64_t{0};
    auto ai_put_departure = [&](std::size_t di, double rel, bool pick, bool at_start, double clock_min, float ex, float ey,
                                double now, AiPutCount& cnt) -> std::uint64_t {
        auto& tm = omsi::tt::global_tt_man();
        const auto& d = ai_departures[di];
        const auto& tr = tm.data.trips[d.trip];
        const bool resume = pick && ai_resume.on; // (to where it was a moment ago)
        const double base_min = !at_start ? d.dep_min : resume ? ai_resume.base : clock_min; // its stop times count from here
        const float near_m = 420.f;
        std::size_t k = 0; // the station it left last
        if (!at_start)
            while (k + 1 < d.times.size() && d.times[k + 1] <= rel) ++k;
        else if (resume)
            for (const double el = std::fmod(clock_min - base_min + 1440.0, 1440.0); k + 1 < d.times.size() && d.times[k + 1] <= el;) ++k;
        // the stations still ahead, at their times (seconds of the day)
        std::vector<double> stops;
        std::vector<std::array<float, 2>> stop_at;
        auto stops_ahead = [&](bool skip_missing) {
            for (std::size_t q = k + 1; q < tr.stations.size(); ++q) {
                const std::int32_t sid = tr.stations[q].object_id;
                std::array<float, 3> sp{};
                if (!ai_stop_pos(sid, sp)) {
                    if (skip_missing) continue;
                    break; // (the rest is not loaded yet)
                }
                const double dep = (base_min + (q < d.times.size() ? d.times[q] : d.dur_min)) * 60.0;
                ai_stop_side(sid);
                stops.insert(stops.end(), {static_cast<double>(sp[0]), static_cast<double>(sp[1]), static_cast<double>(sid), std::fmod(dep, 86400.0)});
                stop_at.push_back({sp[0], sp[1]});
            }
        };
        auto failed = [&](const std::string& no_reason) {
            ++cnt.fail;
            if (!pick) return;
            // (openOMSI says why: no bus type, the track not in the lanes yet, something standing there)
            char eb[256]{};
            oo_traffic_last_error(ai_traffic, eb, sizeof(eb));
            ai_pending_why = eb[0] ? std::string(omsi::ui::i18n::tr_lit("no se pudo poner: ")) + eb : no_reason;
        };
        auto far_off = [&](float x, float y) {
            const float dist = pick ? std::hypot(x - camera.target_x, y - camera.target_y) : std::hypot(x - ex, y - ey);
            if (dist <= near_m || resume) return false;
            if (pick) (void)ai_pending_go(x, y, now); // (loaded: to where it is)
            return true;
        };
        int tk = tr.track_index;
        if (tk == omsi::tt::Trip::kUnresolved) tk = tm.find_track_by_name(tr.track_name);
        if (tk < 0 || tk >= static_cast<int>(tm.data.tracks.size())) {
            // a trip with stations only (OMSI type 2): between the station it left and the next, by time
            if (k + 1 >= tr.stations.size()) return 0;
            std::array<float, 3> pa{}, pb{};
            const bool ha = ai_stop_pos(tr.stations[k].object_id, pa), hb = ai_stop_pos(tr.stations[k + 1].object_id, pb);
            if (!ha && (!hb || (pick && at_start))) {
                if (pick) {
                    ai_pending_go_station(tr, k, now);
                    ai_pending_why = omsi::ui::i18n::tr_lit("sus paradas aun no estan cargadas");
                }
                return 0;
            }
            ++cnt.loaded;
            const double span = (std::max)(0.01f, d.times[k + 1] - d.times[k]);
            const float f = static_cast<float>(at_start ? 0.0 : std::clamp((rel - d.times[k]) / span, 0.0, 1.0));
            const std::array<float, 2> here = resume   ? std::array<float, 2>{ai_resume.x, ai_resume.y}
                                              : ha && hb ? std::array<float, 2>{pa[0] + (pb[0] - pa[0]) * f, pa[1] + (pb[1] - pa[1]) * f}
                                              : ha     ? std::array<float, 2>{pa[0], pa[1]}
                                                       : std::array<float, 2>{pb[0], pb[1]};
            if (far_off(here[0], here[1])) return 0;
            ++cnt.close;
            stops_ahead(false);
            if (stops.empty()) {
                if (pick) ai_pending_why = omsi::ui::i18n::tr_lit("sus paradas aun no estan cargadas");
                return 0;
            }
            if (pick) {
                std::vector<std::array<float, 2>> along;
                along.push_back(here);
                for (const auto& s : stop_at)
                    if (along.size() < (resume ? 2u : 6u) && std::hypot(s[0] - along.back()[0], s[1] - along.back()[1]) > 250.f) along.push_back(s);
                if (!ai_pending_feed(along)) return 0;
            }
            if (!pick) {
                ai_put_job = {};
                ai_put_job.on = true;
                ai_put_job.di = di;
                ai_put_job.stops = stops;
                ai_put_job.line = tr.line;
                ai_put_job.terminus = tr.terminus;
                ai_put_job.x = here[0];
                ai_put_job.y = here[1];
                ai_put_job.note = "timetable bus '" + tr.name + "' (line " + tr.line + ", stations only) " +
                                  std::to_string(static_cast<int>(rel)) + " min under way, " +
                                  std::to_string(static_cast<int>(std::hypot(here[0] - ex, here[1] - ey))) + " m from the view";
                return kAiPutQueued;
            }
            std::uint64_t id = oo_traffic_service_bus_stations(ai_traffic, "", here[0], here[1], stops.data(), stops.size() / 4,
                                                               tr.line.c_str(), tr.terminus.c_str());
            if (id && ai_bus_on_retired_lane(id)) id = 0;
            if (!id) {
                failed(std::string(omsi::ui::i18n::tr_lit("no se pudo poner: ")) + "?");
                return 0;
            }
            log::info("ai traffic: timetable bus '" + tr.name + "' (line " + tr.line + ", stations only) " +
                      std::to_string(static_cast<int>(rel)) + " min under way, " +
                      std::to_string(static_cast<int>(std::hypot(here[0] - ex, here[1] - ey))) + " m from the view, " +
                      std::to_string(stops.size() / 4) + " stops ahead");
            return id;
        }
        const auto& entries = tm.data.tracks[static_cast<std::size_t>(tk)].entries;
        if (entries.size() < 2) return 0;
        ++cnt.track;
        // where it is now: between the station it left and the next, by the share of that stretch's time
        int e0 = k < d.station_entry.size() ? d.station_entry[k] : -1;
        int e1 = k + 1 < d.station_entry.size() ? d.station_entry[k + 1] : -1;
        if (e0 < 0) e0 = 0;
        if (e1 < e0) e1 = static_cast<int>(entries.size()) - 1;
        const double span = k + 1 < d.times.size() ? (std::max)(0.01f, d.times[k + 1] - d.times[k]) : 1.0;
        const double f = at_start || k >= d.times.size() ? 0.0 : std::clamp((rel - d.times[k]) / span, 0.0, 1.0);
        std::size_t ke = (std::min)(entries.size() - 1, static_cast<std::size_t>(e0 + (e1 - e0) * f));
        if (pick) ke = (std::min)(entries.size() - 1, ke + static_cast<std::size_t>(ai_pending_skip));
        // the picked bus: which of its route's owners are loaded, and where (asked for many entries at a time)
        std::unordered_map<std::int32_t, std::array<float, 2>> spl_at;
        if (pick) {
            ensure_edit_obj_index();
            spl_at.reserve(edit_splines.size());
            for (const auto& sp : edit_splines) spl_at.emplace(sp.id, std::array<float, 2>{sp.position.x, sp.position.y});
        }
        auto owner_at = [&](std::int32_t oid) -> std::optional<std::array<float, 2>> {
            if (const auto s = spl_at.find(oid); s != spl_at.end()) return s->second;
            if (const auto o = edit_obj_by_id.find(oid); o != edit_obj_by_id.end() && o->second)
                return std::array<float, 2>{o->second->position.x, o->second->position.y};
            return std::nullopt;
        };
        std::vector<std::array<float, 3>> pts;
        if (resume) { // the entry that begins nearest to where it was
            float best = 200.f;
            std::size_t bq = entries.size();
            std::vector<std::array<float, 3>> q_pts;
            for (std::size_t q = 0; q < entries.size(); ++q) {
                const auto at = owner_at(entries[q].id);
                if (!at || std::hypot((*at)[0] - ai_resume.x, (*at)[1] - ai_resume.y) > 400.f) continue;
                q_pts.clear();
                if (!track_entry_points(entries[q], nullptr, q_pts) || q_pts.empty()) continue;
                // (a road driven twice: the pass nearest to where the clock has it)
                const float far_by = q > ke ? static_cast<float>(q - ke) : static_cast<float>(ke - q);
                const float dist = std::hypot(q_pts.front()[0] - ai_resume.x, q_pts.front()[1] - ai_resume.y) + 0.2f * far_by;
                if (dist < best) best = dist, bq = q;
            }
            if (bq < entries.size()) {
                ke = (std::min)(entries.size() - 1, bq + static_cast<std::size_t>(ai_pending_skip));
                k = 0; // the stops it has passed by then
                while (k + 1 < d.station_entry.size() && k + 1 < tr.stations.size() && d.station_entry[k + 1] >= 0 &&
                       d.station_entry[k + 1] <= static_cast<int>(ke)) ++k;
            }
        }
        if ((pick && !owner_at(entries[ke].id)) || !track_entry_points(entries[ke], nullptr, pts) || pts.empty()) {
            if (!pick) return 0; // (not loaded: not here)
            // the picked bus: the nearest entry of its stretch between the two stations that is loaded; none: the camera
            // to the tile of the station it is nearer to (the entry where the timetable has it could lie on a tile that
            // never streamed in, and it waited for ever)
            bool found = false;
            // (at its start: once the tile of its first station is in, the entry nearest to it)
            std::array<float, 3> first_at{};
            if (!at_start || !stream_busy() || (k < tr.stations.size() && ai_stop_pos(tr.stations[k].object_id, first_at)))
                for (int dq = 1; dq <= 40 && !found; ++dq)
                    for (const int q : {static_cast<int>(ke) + dq, static_cast<int>(ke) - dq})
                        if (q >= e0 && q <= e1 && q < static_cast<int>(entries.size()) &&
                            owner_at(entries[static_cast<std::size_t>(q)].id) &&
                            track_entry_points(entries[static_cast<std::size_t>(q)], nullptr, pts) && !pts.empty()) {
                            ke = static_cast<std::size_t>(q);
                            found = true;
                            break;
                        }
            if (!found) {
                ai_pending_go_station(tr, f < 0.5 || tr.stations.empty() ? k : (std::min)(k + 1, tr.stations.size() - 1), now);
                ai_pending_why = omsi::ui::i18n::tr_lit("su recorrido entre '") + (k < tr.stations.size() ? tr.stations[k].name : std::string("?")) +
                                 omsi::ui::i18n::tr_lit("' y la siguiente parada aun no esta cargado");
                return 0;
            }
        }
        ++cnt.loaded;
        if (far_off(pts[0][0], pts[0][1])) return 0;
        ++cnt.close;
        if (pick) {
            // (its route ends where the lanes the traffic knows end: those of what is loaded of it first)
            std::vector<std::array<float, 2>> along;
            along.push_back({pts[0][0], pts[0][1]});
            for (std::size_t q = ke + 1; q < entries.size() && along.size() < (resume ? 2u : 6u); ++q) {
                const auto at = owner_at(entries[q].id);
                if (!at) break;
                if (std::hypot((*at)[0] - along.back()[0], (*at)[1] - along.back()[1]) > 380.f) along.push_back(*at);
            }
            if (!ai_pending_feed(along)) return 0;
        }
        std::vector<std::int64_t> ent;
        for (std::size_t q = ke; q < entries.size(); ++q)
            ent.insert(ent.end(), {static_cast<std::int64_t>(entries[q].id), static_cast<std::int64_t>(entries[q].path_index)});
        stops_ahead(true);
        if (!pick) {
            ai_put_job = {};
            ai_put_job.on = true;
            ai_put_job.di = di;
            ai_put_job.ent = std::move(ent);
            ai_put_job.stops = stops;
            ai_put_job.line = tr.line;
            ai_put_job.terminus = tr.terminus;
            ai_put_job.x = pts[0][0];
            ai_put_job.y = pts[0][1];
            ai_put_job.note = "timetable bus '" + tr.name + "' (line " + tr.line + ") dep " +
                              std::to_string(static_cast<int>(d.dep_min / 60)) + ":" +
                              std::to_string(static_cast<int>(std::fmod(d.dep_min, 60.0))) + ", " +
                              std::to_string(static_cast<int>(rel)) + " min under way, at entry " + std::to_string(ke) + "/" +
                              std::to_string(entries.size()) + ", " +
                              std::to_string(static_cast<int>(std::hypot(pts[0][0] - ex, pts[0][1] - ey))) + " m from the view, " +
                              std::to_string(stops.size() / 4) + " stops ahead";
            return kAiPutQueued;
        }
        std::uint64_t id = oo_traffic_service_bus(ai_traffic, "", ent.data(), ent.size() / 2, stops.data(), stops.size() / 4,
                                                  tr.line.c_str(), tr.terminus.c_str());
        if (id && ai_bus_on_retired_lane(id)) {
            // (by where it is instead: from station to station over the lanes in use. One of the timetable's own only as
            //  far as it is seen: the way through all of a line's stops took 0.1-0.2 s to look for)
            ++cnt.retired;
            const std::size_t n_st = pick ? stops.size() / 4 : (std::min)(stops.size() / 4, std::size_t{4});
            id = stops.empty() ? 0
                               : oo_traffic_service_bus_stations(ai_traffic, "", pts[0][0], pts[0][1], stops.data(), n_st,
                                                                 tr.line.c_str(), tr.terminus.c_str());
            if (id && ai_bus_on_retired_lane(id)) id = 0;
            log::info(std::string("ai traffic: timetable bus on a replaced lane, ") + (id ? "put by position" : "not placed"));
        }
        if (!id) {
            failed(omsi::ui::i18n::tr_lit("sus carriles aun no estan en la red del trafico (") + std::to_string(ent.size() / 2) + " tramos)");
            return 0;
        }
        log::info("ai traffic: timetable bus '" + tr.name + "' (line " + tr.line + ") dep " +
                  std::to_string(static_cast<int>(d.dep_min / 60)) + ":" + std::to_string(static_cast<int>(std::fmod(d.dep_min, 60.0))) +
                  ", " + std::to_string(static_cast<int>(rel)) + " min under way, at entry " + std::to_string(ke) + "/" +
                  std::to_string(entries.size()) + ", " + std::to_string(static_cast<int>(std::hypot(pts[0][0] - ex, pts[0][1] - ey))) +
                  " m from the view, " + std::to_string(stops.size() / 4) + " stops ahead");
        return id;
    };
    auto ai_service_frame = [&](float ex, float ey, double now) {
        static const int env_n = [] {
            const char* e = std::getenv("OMSI_AI_SERVICE");
            return e && *e ? std::atoi(e) : -1;
        }();
        const int cap = env_n >= 0 ? env_n : 16;
        if (cap <= 0) return;
        static std::unordered_map<std::size_t, double> s_retry_at; // departures that could not be put: not again at once
        if (ai_put_job.on) {
            if (!ai_put_job.done) return; // (with the traffic's thread)
            auto& j = ai_put_job;
            j.on = false;
            if (j.id != 0 && ai_bus_on_retired_lane(j.id)) {
                j.id = 0;
                if (!j.ent.empty() && !j.stops.empty()) {
                    // (its track came out on a replaced lane: by where it is instead, from station to station over the
                    //  lanes in use, and only as far as it is seen: the way through all of a line's stops took 0.1-0.2 s)
                    j.ent.clear();
                    j.stops.resize((std::min)(j.stops.size(), std::size_t{16}));
                    j.note += ", by position";
                    j.done = false;
                    j.on = true;
                    return;
                }
            }
            if (j.id != 0) {
                log::info("ai traffic: " + j.note);
                ai_service_buses.push_back({j.id, j.di, now, false});
                ai_service_t = (std::min)(ai_service_t, now - 1.6); // (the next one soon)
            } else {
                s_retry_at[j.di] = now + 15.0;
            }
        }
        if (now - ai_service_t < 2.0) return;
        const double dt_wall = ai_service_t < 0.0 ? 0.0 : now - ai_service_t;
        ai_service_t = now;
        if (!ai_departures_built) ai_service_build();
        const double clock_min = static_cast<double>(panel.imgui_state().sim_hour) * 60.0;
        // the clock jumped (set by hand, not run): every bus to where the new time has it
        const bool jumped = ai_service_clock >= 0.0 && std::fabs(clock_min - ai_service_clock) > 3.0 + dt_wall * 0.5 &&
                            std::fabs(std::fabs(clock_min - ai_service_clock) - 1440.0) > 3.0;
        ai_service_clock = clock_min;
        if (jumped) {
            ai_departures_done.clear();
            s_retry_at.clear();
        }
        // buses gone (trip done, taken off) or gone_far from the view
        std::unordered_map<std::uint64_t, std::array<float, 2>> pos_of;
        {
            const int nc = oo_traffic_car_count(ai_traffic);
            for (int i = 0; i < nc; ++i) {
                std::uint64_t cid = 0;
                int mc = 0;
                if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || mc <= 0) continue;
                float m16[16];
                if (oo_traffic_car_mesh_world(ai_traffic, i, 0, m16)) pos_of[cid] = {m16[12], m16[13]};
            }
        }
        for (auto it = ai_service_buses.begin(); it != ai_service_buses.end();) {
            // (one put at the start of its route from the list runs by its own times: the clock's jumps leave it alone)
            const bool moved = jumped && !it->own_time;
            bool gone_far = moved;
            if (const auto pp = pos_of.find(it->id); pp != pos_of.end() && (!it->own_time || now - it->born > 5.0))
                gone_far = gone_far || std::hypot(pp->second[0] - ex, pp->second[1] - ey) > 650.f;
            if (gone_far) (void)oo_traffic_remove_car(ai_traffic, it->id);
            const bool vanished = !pos_of.count(it->id) && now - it->born > 6.0;
            // (nor does the timetable send one that ran ahead of it out a second time)
            if ((vanished && !moved) || (gone_far && it->own_time)) ai_departures_done.insert(it->trip);
            if (gone_far || vanished) {
                log::info(std::string("ai traffic: timetable bus ") + std::to_string(it->id) + " off: " +
                          (moved ? "clock moved" : gone_far ? "far from the view" : "trip done / taken off"));
                it = ai_service_buses.erase(it);
            }
            else ++it;
        }
        ai_buses_running = 0;
        for (const auto& d : ai_departures) ai_buses_running += ai_departure_rel(d, clock_min) < d.dur_min ? 1 : 0;
        // (a bus picked in the list comes first: the others not in its way, nor in its time)
        constexpr std::size_t kNone = static_cast<std::size_t>(-1);
        if (ai_pending_follow != kNone || ai_pending_drive != kNone) return;
        if (static_cast<int>(ai_service_buses.size()) >= cap) return;
        int placed = 0;
        AiPutCount cnt;
        for (std::size_t di = 0; di < ai_departures.size() && placed < 2; ++di) {
            const double rel = ai_departure_rel(ai_departures[di], clock_min);
            if (rel >= ai_departures[di].dur_min) continue; // not under way now
            ++cnt.run;
            bool active = ai_departures_done.count(di) != 0;
            for (const auto& b : ai_service_buses) active |= b.trip == di;
            if (active) continue;
            if (const auto r = s_retry_at.find(di); r != s_retry_at.end() && now < r->second) continue;
            const std::uint64_t id = ai_put_departure(di, rel, false, false, clock_min, ex, ey, now, cnt);
            if (id == kAiPutQueued) break; // (one at a time)
            if (!id) {
                if (cnt.retired == 0) continue;
                s_retry_at[di] = now + 30.0;
                break; // (one of those a pass: each costs a search)
            }
            ai_service_buses.push_back({id, di, now, false});
            ++placed;
            if (cnt.retired > 0) break;
            if (static_cast<int>(ai_service_buses.size()) >= cap) break;
        }
        static double s_diag_t = 0.0;
        if (now - s_diag_t > 10.0) {
            s_diag_t = now;
            log::info("ai traffic: timetable at " + std::to_string(static_cast<int>(clock_min / 60)) + "h: " +
                      std::to_string(cnt.run) + " under way, " + std::to_string(cnt.track) + " with a track, " +
                      std::to_string(cnt.loaded) + " where the map is loaded, " + std::to_string(cnt.close) + " near the view, " +
                      std::to_string(cnt.fail) + " not placed, " + std::to_string(ai_service_buses.size()) + " buses on the road");
            for (const auto& b : ai_service_buses) {
                char dbg[512];
                if (oo_traffic_car_debug(ai_traffic, b.id, dbg, sizeof(dbg)))
                    log::info("ai traffic: timetable bus " + std::to_string(b.id) + ": " + dbg);
            }
        }
    };
    // The camera on an AI vehicle: Seguir in the Auto IA window (any car) or the Buses IA window (a timetable
    // bus, picked by hand: sticky), or Vista > Seguir bus IA / OMSI_FOLLOW_SERVICE (a random timetable bus,
    // another when it is gone). Escape stops following. Views as for the player's bus: behind it (free orbit),
    // F1 driver's seat (again: the next one), F2 outside turning with it, F3 passenger (again: the next), F4 behind.
    bool ai_follow_sticky = false, ai_follow_env_off = false, ai_follow_locked = false, ai_follow_snap = true;
    int ai_follow_cam = 0, ai_follow_drv_idx = -1, ai_follow_pax_idx = 0; // cam: 0 behind, 1 driver, 2 outside, 3 pax
    float ai_fc_dth = 0.f, ai_fc_dph = 0.f, ai_fc_last_th = 0.f, ai_fc_last_ph = 0.f;
    std::unordered_map<std::string, std::shared_ptr<const omsi::bus::BusDocument>> ai_bus_docs; // part file -> .bus
    auto ai_bus_doc = [&](const std::string& file) -> const omsi::bus::BusDocument* {
        auto [it, fresh] = ai_bus_docs.try_emplace(file);
        if (fresh) {
            try {
                if (auto d = omsi::bus::load_bus(std::filesystem::u8path(file)))
                    it->second = std::make_shared<const omsi::bus::BusDocument>(std::move(*d));
            } catch (...) {
            }
        }
        return it->second.get();
    };
    auto ai_follow_release_cam = [&]() {
        if (!ai_follow_locked) return;
        ai_follow_locked = false;
        camera.editor_nav = true;
        camera.orbit_target_locked = false;
        camera.radius = (std::max)(camera.radius, 25.f);
        camera.reset_mouse();
    };
    auto ai_follow_start = [&](std::uint64_t id) {
        ai_follow_id = id;
        ai_follow_sticky = true;
        ai_follow_snap = true;
        log::info("ai traffic: camera follows " + std::to_string(id));
    };
    auto ai_follow_stop = [&]() {
        ai_follow_id = 0;
        ai_follow_sticky = false;
        ai_follow_env_off = true;
        ai_pending_follow = static_cast<std::size_t>(-1);
        ai_resume = {};
        panel.imgui_state().follow_ai_bus = false;
        ai_follow_release_cam();
        ai_follow_cam = 0;
    };
    // the views of the followed vehicle (buttons in the Auto IA / Buses IA windows)
    auto ai_follow_cam_buttons = [&]() {
        const char* kNames[] = {omsi::ui::i18n::tr_lit("Detras"), "Conductor", omsi::ui::i18n::tr_lit("Exterior"), omsi::ui::i18n::tr_lit("Pasajero")};
        for (int m = 0; m < 4; ++m) {
            if (m) ImGui::SameLine();
            if (ImGui::RadioButton(kNames[m], ai_follow_cam == m)) {
                if (m == 1 && ai_follow_cam == 1) ++ai_follow_drv_idx;
                if (m == 3 && ai_follow_cam == 3) ++ai_follow_pax_idx;
                ai_follow_cam = m;
                ai_follow_snap = true;
            }
        }
        ImGui::TextDisabled(omsi::ui::i18n::tr_lit("F1-F4 camaras, Esc deja de seguir"));
    };
    auto ai_follow_frame = [&]() {
        static const bool env_follow = std::getenv("OMSI_FOLLOW_SERVICE") != nullptr;
        auto& stv = panel.imgui_state();
        if (ai_follow_pick) {
            ai_follow_start(ai_follow_pick);
            ai_follow_pick = 0;
        }
        const bool following = ai_follow_id != 0 || stv.follow_ai_bus || ai_pending_follow != static_cast<std::size_t>(-1);
        // (the key itself, not ImGui's: with keyboard navigation on, the Auto IA / Buses IA window that was just
        //  clicked keeps the focus and WantCaptureKeyboard - Escape never stopped following; only typing blocks it)
        static bool s_esc_was = false;
        const bool esc_now = glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS;
        const bool esc_hit = esc_now && !s_esc_was && !ImGui::GetIO().WantTextInput;
        s_esc_was = esc_now;
        if (following && esc_hit) {
            ai_follow_stop();
            panel.set_status(omsi::ui::i18n::tr_lit("Seguir IA: detenido"));
            return;
        }
        const bool random_mode = (env_follow && !ai_follow_env_off) || stv.follow_ai_bus;
        if (!ai_traffic || (!ai_follow_sticky && !random_mode)) {
            ai_follow_id = 0;
            ai_follow_sticky = false;
            ai_follow_release_cam();
            return;
        }
        auto find_i = [&](std::uint64_t want) {
            const int nc = oo_traffic_car_count(ai_traffic);
            for (int i = 0; i < nc; ++i) {
                std::uint64_t cid = 0;
                int mc = 0;
                if (oo_traffic_car(ai_traffic, i, &cid, &mc) && cid == want && mc > 0) return i;
            }
            return -1;
        };
        int fi = ai_follow_id ? find_i(ai_follow_id) : -1;
        if (fi < 0) {
            if (ai_follow_sticky && ai_resume.on && ai_resume.followed) return; // (back in a moment, where it was)
            if (ai_follow_sticky) {
                log::info("ai traffic: followed vehicle " + std::to_string(ai_follow_id) + " gone");
                ai_follow_id = 0;
                ai_follow_sticky = false;
                ai_follow_release_cam();
                return;
            }
            ai_follow_id = 0;
            if (!ai_service_buses.empty()) {
                ai_follow_id = ai_service_buses[static_cast<std::size_t>(std::rand()) % ai_service_buses.size()].id;
                ai_follow_snap = true;
                log::info("ai traffic: camera follows timetable bus " + std::to_string(ai_follow_id));
                fi = find_i(ai_follow_id);
            }
            if (fi < 0) return;
        }
        // F1-F4 as for the player's bus (only while no bus of the player's is out)
        if (!omsi_bus && !ImGui::GetIO().WantCaptureKeyboard) {
            const ImGuiKey keys[4] = {ImGuiKey_F4, ImGuiKey_F1, ImGuiKey_F2, ImGuiKey_F3};
            for (int m = 0; m < 4; ++m)
                if (ImGui::IsKeyPressed(keys[m], false)) {
                    if (m == 1 && ai_follow_cam == 1) ++ai_follow_drv_idx;
                    if (m == 3 && ai_follow_cam == 3) ++ai_follow_pax_idx;
                    ai_follow_cam = m;
                    ai_follow_snap = true;
                }
        }
        float body16[16];
        if (!oo_traffic_car_body(ai_traffic, fi, body16) && !oo_traffic_car_mesh_world(ai_traffic, fi, 0, body16)) return;
        int mode = (omsi_bus && bus_drive_active) ? 0 : ai_follow_cam;
        const omsi::bus::BusDocument* doc = nullptr;
        if (mode != 0) {
            char part[1024]{};
            if (oo_traffic_car_part_file(ai_traffic, fi, 0, part, sizeof(part))) doc = ai_bus_doc(part);
            if (mode == 1 && (!doc || doc->driver_cameras.empty())) mode = 2;
            if (mode == 3 && (!doc || doc->passenger_cameras.empty())) mode = (doc && !doc->driver_cameras.empty()) ? 1 : 2;
        }
        // (outside views: the target eased over ~50 ms - the body's small bounces and the uneven frame times no
        //  longer shake the picture; a jump of more than 15 m is taken at once)
        static double s_ease_t = -1.0;
        static float s_tx = 0.f, s_ty = 0.f, s_tz = 0.f;
        const double t_now = glfwGetTime();
        const float ease_dt = s_ease_t < 0.0 ? 1.f : static_cast<float>((std::min)(0.25, t_now - s_ease_t));
        s_ease_t = t_now;
        auto eased = [&](float x, float y, float z) {
            const float k = 1.f - std::exp(-ease_dt / 0.05f);
            if (ai_follow_snap || std::hypot(x - s_tx, y - s_ty) > 15.f) {
                s_tx = x;
                s_ty = y;
                s_tz = z;
            } else {
                s_tx += (x - s_tx) * k;
                s_ty += (y - s_ty) * k;
                s_tz += (z - s_tz) * k;
            }
            camera.target_x = s_tx;
            camera.target_y = s_ty;
            camera.target_z = s_tz;
        };
        if (mode == 0) {
            ai_follow_release_cam();
            eased(body16[12], body16[13], body16[14] + 2.f);
            camera.ground_z = camera.target_z;
            ai_follow_snap = false;
            return;
        }
        XMFLOAT4X4 bm{};
        std::memcpy(&bm, body16, sizeof(bm));
        const XMMATRIX body = XMLoadFloat4x4(&bm);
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
        if (!ai_follow_locked) ai_follow_snap = true;
        ai_follow_locked = true;
        camera.ground_z = body16[14];
        camera.z_up = true;
        camera.editor_nav = false;
        camera.orbit_target_locked = true;
        // (mouse look since the last frame stays an offset from the view's own direction)
        if (ai_follow_snap) {
            ai_fc_dth = 0.f;
            ai_fc_dph = 0.f;
        } else {
            ai_fc_dth += camera.theta - ai_fc_last_th;
            ai_fc_dph += camera.phi - ai_fc_last_ph;
        }
        const auto set_angles = [&](float base_th, float base_ph) {
            camera.theta = base_th + ai_fc_dth;
            camera.phi = std::clamp(base_ph + ai_fc_dph, 0.1f, 3.14159265f - 0.1f);
            ai_fc_dph = camera.phi - base_ph;
            ai_fc_last_th = camera.theta;
            ai_fc_last_ph = camera.phi;
        };
        if (mode == 1 || mode == 3) {
            const auto& list = mode == 1 ? doc->driver_cameras : doc->passenger_cameras;
            int& idx = mode == 1 ? ai_follow_drv_idx : ai_follow_pax_idx;
            if (idx < 0) idx = mode == 1 ? (std::max)(0, doc->std_driver_camera_index) : 0;
            if (idx >= static_cast<int>(list.size())) idx = 0;
            const auto& c = list[static_cast<std::size_t>(idx)];
            const float yaw = c.yaw_deg * 3.14159265f / 180.f, pitch = c.pitch_deg * 3.14159265f / 180.f;
            const auto f = dir_world(std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
            const auto eye = to_world(c.pos_x, c.pos_y, c.pos_z);
            constexpr float kR = 0.05f;
            camera.radius = kR;
            camera.target_x = eye.x + f.x * kR;
            camera.target_y = eye.y + f.y * kR;
            camera.target_z = eye.z + f.z * kR;
            set_angles(std::atan2(-f.y, -f.x), std::acos(std::clamp(-f.z, -1.f, 1.f)));
            ai_follow_snap = false;
            return;
        }
        const auto ctr = doc ? to_world(doc->bbox_center_x, doc->bbox_offset_y, doc->bbox_center_z) : to_world(0.f, 0.f, 1.5f);
        eased(ctr.x, ctr.y, ctr.z);
        const auto fwd = dir_world(0.f, 1.f, 0.f);
        if (ai_follow_snap) {
            camera.radius = doc ? (std::max)(doc->bbox_half_y * 2.f + 6.f, 10.f) : 12.f;
            ai_fc_last_ph = camera.phi = 1.2f;
            ai_fc_dph = 0.f;
        }
        set_angles(std::atan2(-fwd.y, -fwd.x), 1.2f); // turns with it
        ai_follow_snap = false;
    };
    // A departure picked in the list. start: from the start of its route (its hour or not), else where the clock has it.
    auto ai_pending_set = [&](std::size_t di, bool drive, bool start) {
        constexpr std::size_t kNone = static_cast<std::size_t>(-1);
        ai_pending_follow = drive ? kNone : di;
        ai_pending_drive = drive ? di : kNone;
        ai_pending_start = start;
        ai_pending_why.clear();
        ai_pending_t0 = glfwGetTime();
        ai_pending_try_t = ai_pending_goto_t = -100.0;
        ai_pending_tile = -1;
        ai_pending_skip = 0;
        ai_pending_fed = ai_pending_fed_map = 0;
        ai_pick_again = 0;
        ai_picked_id = 0;
        ai_resume = {};
    };
    auto ai_pick_departure = [&](std::size_t di, bool drive, bool start, bool to_its_hour) {
        if (di >= ai_departures.size()) return;
        // (a vehicle followed, or the player's bus driven, held the camera and brought it back from the new place)
        if (bus_drive_active) exit_bus_drive();
        if (ai_follow_id != 0) {
            ai_follow_id = 0;
            ai_follow_sticky = false;
            ai_follow_release_cam();
        }
        panel.imgui_state().follow_ai_bus = false;
        if (to_its_hour) {
            // (a few seconds past it: exactly on it, rounding left the trip a day away)
            panel.imgui_state().sim_hour = static_cast<float>(std::fmod(ai_departures[di].dep_min + 0.1, 1440.0) / 60.0);
            ai_service_t = -100.0; // (the other buses to where that hour has them, at once)
        }
        ai_pending_set(di, drive, start);
        const auto& tr = omsi::tt::global_tt_man().data.trips[ai_departures[di].trip];
        log::info("ai pick: '" + tr.name + "' (line " + tr.line + ")" + (to_its_hour ? ", at its hour" : start ? ", from its start now" : ", where it is now"));
    };
    // Every frame of the traffic (its cars at rest): the picked bus on the road as soon as its place allows it.
    auto ai_pick_frame = [&](float ex, float ey, double now) {
        constexpr std::size_t kNone = static_cast<std::size_t>(-1);
        const double clock_min = static_cast<double>(panel.imgui_state().sim_hour) * 60.0;
        // OMSI_AI_TEST_PICK=now|hour: 5 s after the map came up, a departure that has not left yet, starting on a part
        // of the map that is not loaded if there is one
        {
            static const char* const s_test = std::getenv("OMSI_AI_TEST_PICK");
            static bool s_tested = false;
            static double s_ready_t = -1.0;
            if (s_test && *s_test && !s_tested && !ai_departures.empty() && !stream_busy()) {
                if (s_ready_t < 0.0) s_ready_t = now;
                if (now - s_ready_t > 5.0) {
                    s_tested = true;
                    std::size_t best = kNone;
                    double best_score = 1e30;
                    for (std::size_t di = 0; di < ai_departures.size(); ++di) {
                        const auto& d = ai_departures[di];
                        const auto& tr = omsi::tt::global_tt_man().data.trips[d.trip];
                        if (tr.stations.size() < 4 || ai_departure_rel(d, clock_min) < d.dur_min) continue;
                        double wait = std::fmod(d.dep_min, 1440.0) - clock_min;
                        if (wait < 10.0) wait += 1440.0;
                        std::array<float, 3> at{};
                        const double score = wait + (ai_stop_pos(tr.stations[0].object_id, at) ? 10000.0 : 0.0);
                        if (score < best_score) {
                            best_score = score;
                            best = di;
                        }
                    }
                    if (best == kNone) log::warn("ai pick: test found no departure to pick");
                    else ai_pick_departure(best, false, true, std::strcmp(s_test, "hour") == 0);
                }
            }
        }
        // the one just put: its road's lanes can still be replaced while the map settles, and it goes with them
        if (ai_picked_id != 0) {
            const auto bus = std::find_if(ai_service_buses.begin(), ai_service_buses.end(),
                                          [&](const AiServiceBus& b) { return b.id == ai_picked_id; });
            if (bus == ai_service_buses.end() || (now - ai_pick_placed_t > 30.0 && !stream_busy()) || now - ai_pick_placed_t > 120.0) {
                ai_picked_id = 0; // (settled, or taken off by the timetable)
            } else {
                bool there = false;
                const int nc = oo_traffic_car_count(ai_traffic);
                for (int i = 0; i < nc && !there; ++i) {
                    std::uint64_t cid = 0;
                    int mc = 0;
                    if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || cid != ai_picked_id) continue;
                    float m16[16]{};
                    if (!oo_traffic_car_body(ai_traffic, i, m16)) {
                        there = true;
                        break;
                    }
                    if (m16[14] < -50000.f) break; // (on a replaced lane, far down)
                    there = true;
                    ai_pick_x = m16[12], ai_pick_y = m16[13];
                }
                if (!there) {
                    (void)oo_traffic_remove_car(ai_traffic, ai_picked_id);
                    const bool followed = ai_follow_id == ai_picked_id;
                    ai_service_buses.erase(bus);
                    const int again = ai_pick_again + 1;
                    const double t0 = ai_pick_t0;
                    ai_picked_id = 0;
                    log::info("ai pick: gone again after " + std::to_string(static_cast<int>((now - ai_pick_placed_t) * 1000.0)) + " ms" +
                              (again <= 3 ? ", put back at " + std::to_string(ai_pick_x) + "," + std::to_string(ai_pick_y) : ""));
                    if (again <= 3 && ai_pending_follow == kNone && ai_pending_drive == kNone) {
                        ai_pending_set(ai_pick_di, false, ai_pick_start);
                        ai_pending_t0 = t0;
                        ai_pick_again = again;
                        ai_resume = {true, followed, ai_pick_x, ai_pick_y, ai_pick_base, now};
                    }
                }
            }
        }
        std::size_t* const pend = ai_pending_follow != kNone ? &ai_pending_follow : ai_pending_drive != kNone ? &ai_pending_drive : nullptr;
        if (!pend) return;
        const std::size_t di = *pend;
        if (di >= ai_departures.size()) {
            *pend = kNone;
            return;
        }
        const bool drive = pend == &ai_pending_drive;
        const auto& d = ai_departures[di];
        const auto& tr = omsi::tt::global_tt_man().data.trips[d.trip];
        auto tell_placed = [&](std::uint64_t id) {
            float m16[16]{};
            const int nc = oo_traffic_car_count(ai_traffic);
            for (int i = nc - 1; i >= 0; --i) {
                std::uint64_t cid = 0;
                int mc = 0;
                if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || cid != id) continue;
                (void)oo_traffic_car_body(ai_traffic, i, m16);
                break;
            }
            log::info("ai pick: placed after " + std::to_string(static_cast<int>((now - ai_pending_t0) * 1000.0)) + " ms: line " + tr.line +
                      " '" + tr.name + "' at " + std::to_string(m16[12]) + "," + std::to_string(m16[13]) + "," + std::to_string(m16[14]) +
                      ", car " + std::to_string(id));
        };
        ai_departures_done.erase(di);
        for (const auto& b : ai_service_buses)
            if (b.trip == di) {
                tell_placed(b.id);
                if (!drive) { // (Conducir: ai_take_over, right after this)
                    ai_follow_pick = b.id;
                    *pend = kNone;
                }
                return;
            }
        if (ai_resume.on && now - ai_resume.t > 8.0) { // (its road does not come back: as picked in the list)
            const bool followed = ai_resume.followed;
            ai_resume = {};
            if (followed && ai_follow_id != 0) {
                ai_follow_id = 0;
                ai_follow_sticky = false;
                ai_follow_release_cam();
            }
        }
        const double waited = now - (ai_resume.on ? ai_resume.t : ai_pending_t0);
        static double s_pend_log_t = 0.0;
        if (waited > 2.0 && now - s_pend_log_t > 10.0) {
            s_pend_log_t = now;
            log::info("ai traffic: list bus '" + tr.name + "' (line " + tr.line + ") not placed after " +
                      std::to_string(static_cast<int>(waited)) + " s: " +
                      (ai_pending_why.empty() ? std::string("waiting for its place to load") : ai_pending_why));
        }
        if (waited > 90.0) {
            panel.set_status(omsi::ui::i18n::tr_lit("Bus IA: no se pudo colocar '") + tr.name + "': " +
                             (ai_pending_why.empty() ? std::string(omsi::ui::i18n::tr_lit("su zona no cargo")) : ai_pending_why));
            log::warn("ai traffic: list bus '" + tr.name + "' given up after 90 s: " + ai_pending_why);
            *pend = kNone;
            return;
        }
        const double rel = ai_pending_start ? 0.0 : ai_departure_rel(d, clock_min);
        if (!ai_pending_start && rel >= d.dur_min) {
            *pend = kNone;
            panel.set_status(omsi::ui::i18n::tr_lit("Bus IA: ese viaje ya termino"));
            return;
        }
        if (now - ai_pending_try_t < 0.1) return;
        ai_pending_try_t = now;
        AiPutCount cnt;
        const std::uint64_t id = ai_put_departure(di, rel, true, ai_pending_start, clock_min, ex, ey, now, cnt);
        if (!id) {
            // (something it cannot push aside stands there - a parked car, the player's bus: a little further on)
            if (cnt.fail > 0 && !stream_busy()) ai_pending_skip = (ai_pending_skip + 1) % 6;
            return;
        }
        ai_service_buses.push_back({id, di, now, ai_pending_start});
        tell_placed(id);
        if (drive) return; // (ai_take_over, right after this)
        ai_picked_id = id;
        ai_pick_di = di;
        ai_pick_start = ai_pending_start;
        ai_pick_shown = false;
        ai_pick_t0 = ai_pending_t0;
        ai_pick_placed_t = now;
        ai_pick_base = ai_resume.on ? ai_resume.base : clock_min;
        if (!ai_resume.on) ai_follow_pick = id;
        else if (ai_resume.followed) ai_follow_id = id; // (the camera stays with it, no jump)
        ai_resume = {};
        *pend = kNone;
    };
    // Herramientas > Buses IA (horario): every departure of the day by line. One under way: Seguir / Conducir; any
    // other: put now where its route begins, or the clock to its hour.
    auto ai_bus_list_window = [&]() {
        auto& stv = panel.imgui_state();
        constexpr std::size_t kNone = static_cast<std::size_t>(-1);
        // (the 90 s limit of a bus picked in the list also from here: it held even if the timetable pass did not run)
        if ((ai_pending_follow != kNone || ai_pending_drive != kNone) && glfwGetTime() - ai_pending_t0 > 95.0) {
            panel.set_status(omsi::ui::i18n::tr_lit("Bus IA: no se pudo colocar el bus: ") + (ai_pending_why.empty() ? std::string(omsi::ui::i18n::tr_lit("su zona no cargo")) : ai_pending_why));
            log::warn("ai traffic: list bus given up after 95 s (window): " + ai_pending_why);
            ai_pending_follow = ai_pending_drive = kNone;
        }
        if (!stv.show_ai_bus_list) return;
        ImGui::SetNextWindowSize(ImVec2(620.f, 460.f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(omsi::ui::i18n::tr_lit("Buses IA (horario)##ai_bus_list"), &stv.show_ai_bus_list)) {
            ImGui::End();
            return;
        }
        if (!ai_traffic) ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("Activa Trafico IA (Vista) para ver los buses."));
        ImGui::Text(omsi::ui::i18n::tr_lit("%d en servicio ahora, %d en el mapa"), ai_buses_running, static_cast<int>(ai_service_buses.size()));
        if (ai_follow_id) ai_follow_cam_buttons();
        else if (ai_pending_follow != kNone)
            ImGui::TextColored(ImVec4(1.f, 0.85f, 0.3f, 1.f), omsi::ui::i18n::tr_lit("cargando... %s (%.0f s, Esc cancela)"),
                               ai_pending_why.empty() ? omsi::ui::i18n::tr_lit("la zona del bus") : ai_pending_why.c_str(), glfwGetTime() - ai_pending_t0);
        static char s_filter[48] = "";
        ImGui::SetNextItemWidth(-1.f);
        const bool filter_edited = ImGui::InputTextWithHint("##ai_bus_filter", omsi::ui::i18n::tr_lit("Filtrar por linea"), s_filter, sizeof(s_filter));
        // the rows shown (a line, or one of an open line's departures: line index, departure in it or -1), made again
        // only when the timetable, the filter or an open line changes
        static std::vector<std::pair<int, int>> s_rows;
        static bool s_rows_stale = true;
        static std::size_t s_rows_of = 0;
        if (s_rows_stale || filter_edited || s_rows_of != ai_departures.size()) {
            s_rows_stale = false;
            s_rows_of = ai_departures.size();
            auto lower = [](std::string s) {
                for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return s;
            };
            const std::string want = lower(s_filter);
            std::vector<int> hits;
            for (std::size_t g = 0; g < ai_line_groups.size(); ++g)
                if (want.empty() || lower(ai_line_groups[g].line).find(want) != std::string::npos) hits.push_back(static_cast<int>(g));
            if (filter_edited && !want.empty() && hits.size() == 1) ai_line_groups[static_cast<std::size_t>(hits[0])].open = true;
            s_rows.clear();
            for (const int g : hits) {
                s_rows.emplace_back(g, -1);
                const auto& grp = ai_line_groups[static_cast<std::size_t>(g)];
                if (!grp.open) continue;
                for (std::size_t q = 0; q < grp.deps.size(); ++q) s_rows.emplace_back(g, static_cast<int>(q));
            }
        }
        if (ai_departures_built && ai_departures.empty())
            ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Este mapa no tiene horarios de colectivos"));
        else if (s_rows.empty() && s_filter[0])
            ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Ninguna linea con ese nombre"));
        const double clock_min = static_cast<double>(stv.sim_hour) * 60.0;
        if (ImGui::BeginTable("##aibl", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_BordersOuter)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(omsi::ui::i18n::tr_lit("Hora"), ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("00:00").x + ImGui::GetFontSize());
            ImGui::TableSetupColumn(omsi::ui::i18n::tr_lit("Destino"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn(omsi::ui::i18n::tr_lit("Estado"), ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableHeadersRow();
            ImGuiListClipper clip;
            clip.Begin(static_cast<int>(s_rows.size()));
            while (clip.Step()) {
                for (int ri = clip.DisplayStart; ri < clip.DisplayEnd; ++ri) {
                    const auto [gi, qi] = s_rows[static_cast<std::size_t>(ri)];
                    auto& grp = ai_line_groups[static_cast<std::size_t>(gi)];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (qi < 0) {
                        int on_way = 0;
                        for (const std::size_t di : grp.deps) on_way += ai_departure_rel(ai_departures[di], clock_min) < ai_departures[di].dur_min ? 1 : 0;
                        char head[256];
                        std::snprintf(head, sizeof(head), omsi::ui::i18n::tr_lit("%s: %d salidas, %d en camino"), grp.line.empty() ? "?" : grp.line.c_str(),
                                      static_cast<int>(grp.deps.size()), on_way);
                        // (the text in the wide column: a label in this one is cut at its edge)
                        const std::string label = std::string(grp.open ? "-" : "+") + "###ai_line" + std::to_string(gi);
                        if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
                            grp.open = !grp.open;
                            s_rows_stale = true; // (the rows of this frame stay as they are)
                        }
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(head);
                        continue;
                    }
                    const std::size_t di = grp.deps[static_cast<std::size_t>(qi)];
                    const auto& d = ai_departures[di];
                    const auto& tr = omsi::tt::global_tt_man().data.trips[d.trip];
                    const double rel = ai_departure_rel(d, clock_min);
                    const bool under_way = rel < d.dur_min;
                    const double dep_day = std::fmod(d.dep_min, 1440.0);
                    const int dep_i = static_cast<int>(dep_day);
                    bool on_map = false;
                    for (const auto& b : ai_service_buses) on_map |= b.trip == di;
                    const bool waits = di == ai_pending_follow || di == ai_pending_drive;
                    ImGui::Text("%02d:%02d", dep_i / 60, dep_i % 60);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(tr.terminus.empty() ? tr.name.c_str() : tr.terminus.c_str());
                    ImGui::TableNextColumn();
                    if (on_map) ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("en el mapa"));
                    else if (waits) ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("cargando..."));
                    else if (under_way) ImGui::Text(omsi::ui::i18n::tr_lit("en camino, %d de %d min"), static_cast<int>(rel), static_cast<int>(d.dur_min));
                    else if (dep_day > clock_min) ImGui::TextDisabled(omsi::ui::i18n::tr_lit("sale a las %02d:%02d"), dep_i / 60, dep_i % 60);
                    else ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("ya termino"));
                    ImGui::TableNextColumn();
                    ImGui::PushID(static_cast<int>(di));
                    ImGui::BeginDisabled(!ai_traffic);
                    if (on_map || under_way) {
                        if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Seguir"))) ai_pick_departure(di, false, false, false);
                        ImGui::SameLine();
                        if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Conducir"))) ai_pick_departure(di, true, false, false);
                    } else {
                        if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Poner ahora"))) ai_pick_departure(di, false, true, false);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Sale ya desde el principio de su recorrido, sin cambiar la hora"));
                        ImGui::SameLine();
                        if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Ir a su hora"))) ai_pick_departure(di, false, true, true);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Pone el reloj a la hora en que sale y lo muestra al principio de su recorrido"));
                    }
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
        ImGui::End();
    };
    // Conducir: the AI bus is taken off and the same bus put there as the player's own
    auto ai_take_over = [&]() {
        if (!ai_traffic) return;
        if (ai_pending_drive != static_cast<std::size_t>(-1))
            for (const auto& b : ai_service_buses)
                if (b.trip == ai_pending_drive) {
                    ai_drive_request = b.id;
                    ai_pending_drive = static_cast<std::size_t>(-1);
                }
        if (!ai_drive_request) return;
        const std::uint64_t want = ai_drive_request;
        ai_drive_request = 0;
        const int nc = oo_traffic_car_count(ai_traffic);
        for (int i = 0; i < nc; ++i) {
            std::uint64_t cid = 0;
            int mc = 0;
            if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || cid != want || mc <= 0) continue;
            char file[1024];
            float m16[16];
            if (!oo_traffic_car_part_file(ai_traffic, i, 0, file, sizeof(file)) || !oo_traffic_car_mesh_world(ai_traffic, i, 0, m16))
                return;
            const float heading = std::atan2(m16[4], m16[5]) * 57.2957795f;
            (void)oo_traffic_remove_car(ai_traffic, want);
            if (want == ai_picked_id) ai_picked_id = 0; // (not gone: taken over)
            bus_spawn_at = std::array<float, 3>{m16[12], m16[13], heading};
            log::info(std::string("ai traffic: driving timetable bus ") + std::to_string(want) + " (" + file + ")");
            request_spawn_omsi_bus(std::string(file));
            return;
        }
    };
    // Herramientas > Drive AI bus: the player's bus driven by the editor's bus AI (the P autopilot): the trip
    // selected in Tracks/Trips stop by stop on its track when the bus stands on that track, else the track under
    // the bus, else the paths; off - or P pressed - gives the bus back to the driver
    auto ai_drive_bus_sync = [&]() {
        auto& stv = panel.imgui_state();
        static bool s_flag_was = false, s_ours = false;
        if (stv.drive_ai_bus && (!omsi_bus || !omsi_bus->oo)) {
            stv.drive_ai_bus = false;
            panel.set_status(omsi::ui::i18n::tr_lit("Drive AI bus: no hay bus del jugador"));
        }
        if (s_ours && !autopilot.on && stv.drive_ai_bus && s_flag_was) {
            stv.drive_ai_bus = false; // (P turned it off: so is the option)
            s_ours = false;
        }
        if (stv.drive_ai_bus && !autopilot.on) {
            auto& b = *omsi_bus;
            auto& tm = omsi::tt::global_tt_man();
            std::size_t entry = 0;
            const int under = track_under(b.x, b.y, entry);
            int trip_track = -1;
            const int sel = tm.selected_trip;
            if (tm.loaded && sel >= 0 && sel < static_cast<int>(tm.data.trips.size())) {
                const auto& tr = tm.data.trips[static_cast<std::size_t>(sel)];
                trip_track = tr.track_index;
                if (trip_track == omsi::tt::Trip::kUnresolved) trip_track = tm.find_track_by_name(tr.track_name);
            }
            if (under >= 0 && under == trip_track && trip_load(static_cast<std::size_t>(sel))) {
                autopilot = BusAutopilot{};
                autopilot.on = true;
                autopilot.track = under;
                autopilot.next_entry = entry;
                autopilot.t = 100.f;
                extend_route();
                panel.set_status(omsi::ui::i18n::tr_lit("Drive AI bus: trip '") + ai_trip.name + "' (" + std::to_string(ai_trip.stops.size()) + omsi::ui::i18n::tr_lit(" paradas)"));
                log::info("drive ai bus: trip '" + ai_trip.name + "' on its track from entry " + std::to_string(entry));
            } else if (under >= 0) {
                autopilot = BusAutopilot{};
                autopilot.on = true;
                autopilot.track = under;
                autopilot.next_entry = entry;
                autopilot.t = 100.f;
                extend_route();
                panel.set_status(omsi::ui::i18n::tr_lit("Drive AI bus: siguiendo el track ") + tm.data.tracks[static_cast<std::size_t>(under)].name);
                log::info("drive ai bus: track " + std::to_string(under) + " from entry " + std::to_string(entry));
            } else if (ai_start(b)) {
                autopilot = BusAutopilot{};
                autopilot.on = true;
                autopilot.ai = true;
                autopilot.t = 100.f;
                panel.set_status(omsi::ui::i18n::tr_lit("Drive AI bus: maneja como la IA por los paths"));
                log::info("drive ai bus: on the paths");
            } else {
                stv.drive_ai_bus = false;
                panel.set_status(omsi::ui::i18n::tr_lit("Drive AI bus: no hay ningun path ni track bajo el bus"));
            }
            s_ours = autopilot.on;
        } else if (!stv.drive_ai_bus && s_flag_was && s_ours) {
            if (autopilot.on) {
                ai_highlight(false);
                autopilot = BusAutopilot{};
                if (omsi_bus && omsi_bus->oo) oo_set_analog(omsi_bus->oo, 0, 0.f, 0.f, 0.f);
                panel.set_status(omsi::ui::i18n::tr_lit("Drive AI bus: apagado, manejo manual"));
                log::info("drive ai bus: off");
            }
            s_ours = false;
        }
        s_flag_was = stv.drive_ai_bus;
    };
    // Cars that wait for each other at a crossing: openOMSI lets a driver go after 10-30 s of giving way, but with more
    // cars behind each of them the same ones are held again, up to a minute and a half. Once a second (the traffic at
    // rest): whoever has given way for long, and whom it waits for in the end. A circle, or one that gives way to
    // nobody who moves: one car of it goes, out of sight if there is one; the traffic puts another in somewhere else.
    // Queues at a red light, at a stop or behind the player are left alone.
    auto ai_jam_check = [&](float dt, float ex, float ey, float ez) {
        ai_jam_clock += dt;
        if (ai_jam_clock - ai_jam_check_t < 1.0) return;
        const double jam_step = (std::min)(ai_jam_clock - ai_jam_check_t, 5.0);
        ai_jam_check_t = ai_jam_clock;
        struct Seen {
            std::uint64_t id = 0;
            float x = 0.f, y = 0.f, z = 0.f;
            OoCarState s{};
            bool standing = false, yields = false, spare = false; // spare: may be taken off
            double held = 0.0;
        };
        std::vector<Seen> cars;
        std::unordered_map<std::uint64_t, std::size_t> at;
        const int nc = oo_traffic_car_count(ai_traffic);
        cars.reserve(static_cast<std::size_t>((std::max)(0, nc)));
        for (int i = 0; i < nc; ++i) {
            Seen c;
            int mc = 0;
            float m[16]{};
            if (!oo_traffic_car(ai_traffic, i, &c.id, &mc) || !oo_traffic_car_body(ai_traffic, i, m) ||
                !oo_traffic_car_state(ai_traffic, c.id, &c.s))
                continue;
            c.x = m[12], c.y = m[13], c.z = m[14];
            c.standing = std::fabs(c.s.speed_kmh) < 2.f;
            const auto why = [&](const char* w) { return std::strncmp(c.s.why, w, sizeof(c.s.why)) == 0; };
            c.yields = c.standing && (c.s.action == 5 || c.s.action == 9 ||
                                      (c.s.action == 10 && (why("yield") || why("merge") || why("keep_back"))));
            // (nor one at the kerb or on an emergency drive)
            c.spare = c.s.phase[0] == 0 && c.s.action != 11 && c.s.action != 7 && !(c.s.action >= 12 && c.s.action <= 14) && c.id != ai_follow_id && c.id != ai_selected_id && c.id != ai_picked_id &&
                      c.id != ai_follow_pick && c.id != ai_drive_request &&
                      std::none_of(ai_service_buses.begin(), ai_service_buses.end(), [&](const AiServiceBus& b) { return b.id == c.id; });
            // (a red light in between does not count, nor does it start the count again: one stood through three greens)
            if (c.yields) c.held = ai_jam_since[c.id] += jam_step;
            else if (!c.standing || c.s.action == 6) ai_jam_since.erase(c.id);
            at.emplace(c.id, cars.size());
            cars.push_back(c);
        }
        {
            // how many left the road since the last look, and how many of them before one's eyes (the log says so)
            static std::unordered_map<std::uint64_t, std::array<float, 2>> s_last;
            static const char* s_dump = std::getenv("FEDITOR_AI_DUMP"); // (tests: what each car was doing a second before it left)
            static std::unordered_map<std::uint64_t, std::pair<double, std::string>> s_was;
            if (s_dump && *s_dump) {
                std::ofstream f(s_dump, std::ios::app);
                for (auto it = s_was.begin(); it != s_was.end();) {
                    if (at.count(it->first)) {
                        ++it;
                        continue;
                    }
                    f << "C " << it->first << " lived " << ai_jam_clock - it->second.first << " s; " << it->second.second << '\n';
                    it = s_was.erase(it);
                }
                for (const auto& c : cars) {
                    char buf[700]{};
                    (void)oo_traffic_car_explain(ai_traffic, c.id, buf, sizeof(buf));
                    auto& w = s_was.try_emplace(c.id, ai_jam_clock, "").first->second;
                    w.second = "at " + std::to_string(c.x) + "," + std::to_string(c.y) + " " + std::to_string(c.s.speed_kmh) + " km/h " + c.s.why + " from eye " +
                               std::to_string(std::hypot(c.x - ex, c.y - ey)) + " m: " + buf;
                }
            }
            static int s_near = 0, s_all = 0;
            static double s_said = 0.0;
            for (const auto& [id, p] : s_last)
                if (!at.count(id)) {
                    ++s_all;
                    const float dx = p[0] - ex, dy = p[1] - ey, d = std::hypot(dx, dy);
                    const float fx = camera.target_x - ex, fy = camera.target_y - ey, fl = (std::max)(1e-4f, std::hypot(fx, fy));
                    if (d < 200.f && (dx * fx + dy * fy) / ((std::max)(d, 1.f) * fl) > 0.5f) ++s_near;
                }
            s_last.clear();
            for (const auto& c : cars) s_last.emplace(c.id, std::array<float, 2>{c.x, c.y});
            if (ai_jam_clock - s_said > 30.0) {
                s_said = ai_jam_clock;
                log::info("ai traffic: " + std::to_string(cars.size()) + " cars on the road, " + std::to_string(s_all) + " left it in 30 s, " +
                          std::to_string(s_near) + " of them in view within 200 m");
                s_near = s_all = 0;
            }
        }
        std::erase_if(ai_jam_since, [&](const auto& e) { return !at.count(e.first); });
        std::erase_if(ai_jam_spots, [&](const AiJamSpot& s) { return ai_jam_clock - s.t > 5.0; });
        float vx = camera.target_x - ex, vy = camera.target_y - ey, vz = camera.target_z - ez;
        if (const float l = std::sqrt(vx * vx + vy * vy + vz * vz); l > 1e-4f) vx /= l, vy /= l, vz /= l;
        const auto dist_of = [&](const Seen& c) { return std::sqrt((c.x - ex) * (c.x - ex) + (c.y - ey) * (c.y - ey) + (c.z - ez) * (c.z - ez)); };
        const auto in_view = [&](const Seen& c) {
            const float d = dist_of(c);
            return d < 15.f || (d < 350.f && ((c.x - ex) * vx + (c.y - ey) * vy + (c.z - ez) * vz) / d > 0.72f);
        };
        std::unordered_set<std::uint64_t> done;
        for (std::size_t i = 0; i < cars.size(); ++i) {
            if (!cars[i].yields || cars[i].held < 25.0 || done.count(cars[i].id)) continue;
            // from one to the one it waits for
            std::vector<std::size_t> chain{i};
            std::size_t ring = cars.size(); // where in the chain a circle begins
            while (chain.size() < 24) {
                const std::uint64_t next = cars[chain.back()].s.waits_on;
                const auto it = next ? at.find(next) : at.end();
                if (it == at.end()) break;
                if (const auto had = std::find(chain.begin(), chain.end(), it->second); had != chain.end()) {
                    ring = static_cast<std::size_t>(had - chain.begin());
                    break;
                }
                chain.push_back(it->second);
                const Seen& n = cars[it->second];
                if (!n.standing || (!n.yields && n.s.action != 3)) break; // (it drives, or something else holds it)
            }
            std::vector<std::size_t> of; // any of these gets it going
            bool passing = false;        // it gives way to cars that go by
            if (ring < cars.size()) {
                of.assign(chain.begin() + static_cast<std::ptrdiff_t>(ring), chain.end());
            } else {
                const Seen& root = cars[chain.back()];
                if (root.yields) {
                    of.push_back(chain.back());
                    // (it waits for something that is not a car of the traffic: the player's bus)
                    passing = root.s.waits_on != 0;
                } else if (!root.standing) {
                    of.push_back(i);
                    passing = true;
                } else {
                    continue; // a red light, a stop, people, a siren
                }
            }
            const double held = cars[i].held;
            std::size_t pick = cars.size();
            float best = -1.f;
            for (const std::size_t q : of) {
                const Seen& c = cars[q];
                if (!c.spare || !c.standing) continue;
                const bool seen = in_view(c);
                if (held < (passing ? 45.0 : 25.0) + (seen ? 20.0 : 0.0)) continue;
                const float score = dist_of(c) + (seen ? 0.f : 10000.f);
                if (score > best) best = score, pick = q;
            }
            if (pick >= cars.size()) continue;
            const Seen& c = cars[pick];
            if (std::any_of(ai_jam_spots.begin(), ai_jam_spots.end(), [&](const AiJamSpot& s) { return std::hypot(s.x - c.x, s.y - c.y) < 40.f; }))
                continue;
            ai_jam_spots.push_back({c.x, c.y, ai_jam_clock});
            for (const std::size_t q : chain) done.insert(cars[q].id);
            ++ai_jams_broken;
            log::info("ai traffic: jam at " + std::to_string(static_cast<int>(c.x)) + "," + std::to_string(static_cast<int>(c.y)) + " broken: car " +
                      std::to_string(c.id) + " taken off (" + (ring < cars.size() ? "circle of " + std::to_string(of.size()) : passing ? std::string("passing traffic") : std::string("nobody moves")) +
                      ", gave way " + std::to_string(static_cast<int>(held)) + " s, why " + c.s.why + (in_view(c) ? ", in view)" : ")"));
            ai_jam_since.erase(c.id);
            (void)oo_traffic_remove_car(ai_traffic, c.id);
        }
    };
    auto ai_life_file = [&]() { return options::editor_ui_prefs_path().parent_path() / "feditor_ia_trafico.txt"; };
    {
        std::ifstream f(ai_life_file());
        std::string line;
        while (std::getline(f, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq);
            const float v = static_cast<float>(std::atoi(line.c_str() + eq + 1));
            if (key == "estacionan") ai_life.park = std::clamp(v, 0.f, 100.f);
            else if (key == "doble_fila") ai_life.dbl = std::clamp(v, 0.f, 100.f);
            else if (key == "animo") ai_life.mood = std::clamp(v, 0.f, 100.f);
            else if (key == "emergencias_hora") ai_life.calls = std::clamp(v, 0.f, 60.f);
            else if (key == "motos") ai_life.motos = std::clamp(v, 0.f, 50.f);
            else if (key == "bicis") ai_life.bicis = std::clamp(v, 0.f, 40.f);
        }
    }
    // The options (Opciones del editor > Trafico, and the "Auto IA" window)
    auto ai_life_options = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& l = ai_life;
        bool done = false;
        ImGui::PushID("ai_life");
        const auto row = [&](const char* id, const char* name, float* v, float hi, const char* fmt, const char* tip) {
            ImGui::TextUnformatted(name);
            ImGui::SetNextItemWidth(260.f);
            if (ImGui::SliderFloat(id, v, 0.f, hi, fmt, ImGuiSliderFlags_AlwaysClamp)) {
                *v = std::round(*v);
                l.sent = false;
            }
            done |= ImGui::IsItemDeactivatedAfterEdit();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(380.f);
                ImGui::TextUnformatted(tip);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        };
        row("##park", i18n::tr_lit("Autos que estacionan"), &l.park, 100.f, l.park < 0.5f ? i18n::tr_lit("ninguno") : "%.0f %%",
            i18n::tr_lit("Cuántos buscan lugar entre los autos estacionados, entran marcha atrás, se quedan un rato y salen. "
                         "También se van autos estacionados del mapa. Usa los lugares de los objetos carpark."));
        row("##dbl", i18n::tr_lit("Doble fila"), &l.dbl, 100.f, l.dbl < 0.5f ? i18n::tr_lit("ninguno") : "%.0f %%",
            i18n::tr_lit("Cuántos paran un rato con balizas al lado de los estacionados. Sólo donde queda lugar para pasarlos, "
                         "nunca en cruces ni paradas."));
        row("##motos", i18n::tr_lit("Motos"), &l.motos, 50.f, l.motos < 0.5f ? i18n::tr_lit("sólo las del mapa") : "%.0f %%",
            i18n::tr_lit("Cuántos de cada cien vehículos son motos. Pasan entre las filas, adelantan cuando entran con margen y "
                         "en el semáforo se ponen adelante. Usa las que tengas en Vehicles y las propias del editor."));
        row("##bicis", i18n::tr_lit("Bicicletas"), &l.bicis, 40.f, l.bicis < 0.5f ? i18n::tr_lit("sólo las del mapa") : "%.0f %%",
            i18n::tr_lit("Cuántos de cada cien vehículos son bicicletas. Van junto al cordón o por la bicisenda, y los autos las "
                         "pasan dejando distancia."));
        row("##mood", i18n::tr_lit("Ánimo del tráfico"), &l.mood, 100.f,
            l.mood < 34.f ? i18n::tr_lit("tranquilo") : l.mood < 67.f ? i18n::tr_lit("normal") : i18n::tr_lit("apurado"),
            i18n::tr_lit("Qué tan pegados manejan, cuánto aceleran, cuánto tardan en arrancar y qué huecos aceptan."));
        row("##calls", i18n::tr_lit("Emergencias"), &l.calls, 60.f, l.calls < 0.5f ? i18n::tr_lit("ninguna") : i18n::tr_lit("%.0f por hora"),
            i18n::tr_lit("Patrulleros, ambulancias y bomberos con sirena que piden paso. Usa los que tengas instalados en Vehicles."));
        if (l.sent) {
            ImGui::TextDisabled(i18n::tr_lit("Ahora: %d estacionados, %d en doble fila, %d estacionando, %d con sirena"), l.stat[0], l.stat[1],
                                l.stat[2], l.stat[3]);
            if (l.park >= 0.5f) {
                if (l.stat[5] == 0) ImGui::TextDisabled("%s", i18n::tr_lit("No hay lugares para estacionar cerca (carpark)"));
                else ImGui::TextDisabled(i18n::tr_lit("Lugares cerca: %d, libres: %d"), l.stat[5], l.stat[6]);
            }
            if (l.calls >= 0.5f && l.stat[4] == 0)
                ImGui::TextColored(ImVec4(1.f, 0.6f, 0.3f, 1.f), "%s", i18n::tr_lit("No hay vehículos de emergencia instalados"));
        }
        ImGui::PopID();
        if (done) {
            std::ofstream f(ai_life_file(), std::ios::trunc);
            f << "estacionan=" << std::lround(l.park) << "\ndoble_fila=" << std::lround(l.dbl) << "\nanimo=" << std::lround(l.mood)
              << "\nemergencias_hora=" << std::lround(l.calls) << "\nmotos=" << std::lround(l.motos) << "\nbicis=" << std::lround(l.bicis) << "\n";
        }
    };
    ui::set_options_traffic_section([&]() { ai_life_options(); });
    // (the traffic at rest: before its next step starts)
    auto ai_life_step = [&](double now) {
        OoTraffic* const sim = ai_traffic;
        if (!sim) return;
        if (!ai_life.sent) {
            ai_life.sent = true;
            oo_traffic_set_behaviour(sim, ai_life.park, ai_life.dbl, ai_life.mood, ai_life.calls);
            oo_traffic_set_two_wheels(sim, ai_life.motos, ai_life.bicis);
        }
        if (now - ai_life.stat_t > 1.0) {
            ai_life.stat_t = now;
            (void)oo_traffic_life(sim, ai_life.stat, std::size(ai_life.stat));
        }
        ai_life_parking(now);
    };
    auto ai_traffic_frame = [&](float dt) {
        if (stream_busy()) ai_stream_seen = true;
        ai_drive_bus_sync();
        static const int env_target = [] {
            const char* e = std::getenv("OMSI_AI_TRAFFIC");
            return e && *e ? std::atoi(e) : 0;
        }();
        const auto& stv = panel.imgui_state();
        const int want = env_target > 0 ? env_target : (stv.ai_traffic_on ? stv.ai_traffic_cars : 0);
        if (want <= 0) {
            ai_lamps_n = 0;
            if (ai_traffic) ai_traffic_stop();
            return;
        }
        if (!oo_ready()) return;
        // (AI_SLOW: where a slow traffic frame went, one line when it takes over 6 ms)
        auto ai_lap_t = std::chrono::steady_clock::now();
        double ai_ms[7]{};
        auto ai_lap = [&](int slot) {
            const auto t = std::chrono::steady_clock::now();
            ai_ms[slot] += std::chrono::duration<double, std::milli>(t - ai_lap_t).count();
            ai_lap_t = t;
        };
        struct AiSlowLog {
            double* ms;
            float* last;
            std::atomic<std::uint64_t>* g_hit;
            std::atomic<std::uint64_t>* g_miss;
            std::atomic<std::uint64_t>* g_us;
            ~AiSlowLog() {
                double tot = 0.0;
                for (int k = 0; k < 7; ++k) tot += ms[k];
                const float t = static_cast<float>(glfwGetTime());
                if (tot < 6.0 || t - *last < 0.25f) return;
                *last = t;
                char b[320];
                // (ground: cache hits / misses and the misses' query time since the last line)
                std::snprintf(b, sizeof(b), "AI_SLOW total=%.2f surf=%.2f feed=%.2f tick=%.2f protos=%.2f spawn=%.2f cars=%.2f reap=%.2f ground_hit=%llu ground_miss=%llu ground_miss_ms=%.2f",
                              tot, ms[0], ms[1], ms[2], ms[3], ms[4], ms[5], ms[6],
                              static_cast<unsigned long long>(g_hit->exchange(0)),
                              static_cast<unsigned long long>(g_miss->exchange(0)), g_us->exchange(0) / 1000.0);
                log::warn(b);
            }
        };
        static float s_ai_slow_t = 0.f;
        AiSlowLog ai_slow_log{ai_ms, &s_ai_slow_t, &ai_ground_hits, &ai_ground_misses, &ai_ground_miss_us};
        // The pictures below show the tick started before. One still under way is left alone and its time goes into
        // the next one: with many cars a tick takes longer than the rest of a frame. Never for long, and not with a
        // bus of your own or a car followed or selected (they move in step with the picture).
        static float s_owed_dt = 0.f;
        // The traffic's clock: now, the moment the tick under way brings it to, the moment of the pictures shown.
        static double s_clock = 0.0, s_covers = 0.0, s_shown = 0.0;
        {
            const float was = s_owed_dt;
            s_owed_dt = (std::min)(s_owed_dt + dt, 0.25f);
            s_clock += s_owed_dt - was;
        }
        // At the wheel of the player's bus: the picture (and the bus) moves every frame, the traffic ticks 40 to 60 times
        // a second and its result comes a frame later. Drawn as the tick left them, the cars around jerked back and
        // forth by up to 20 cm against the bus; every car is drawn where it is by now, along its speed.
        const bool ai_carry = omsi_bus != nullptr && ai_follow_id == 0;
        const auto ai_move_on = [&]() {
            if (!ai_carry) return;
            float mx = 0.f, my = 0.f, mz = 0.f;
            camera.eye_position(mx, my, mz);
            for (auto& [id, car] : ai_traffic_cars) {
                if (car.base.empty()) continue;
                float ox = 0.f, oy = 0.f, oz = 0.f;
                const float dx = car.px - mx, dy = car.py - my;
                if (car.has_v && dx * dx + dy * dy < 250.f * 250.f) {
                    const float lag = static_cast<float>((std::clamp)(s_clock - car.base_at, 0.0, 0.3));
                    ox = car.vx * lag;
                    oy = car.vy * lag;
                    oz = car.vz * lag;
                }
                if (!car.base_new && std::fabs(ox - car.ox) + std::fabs(oy - car.oy) + std::fabs(oz - car.oz) < 0.002f) continue;
                car.base_new = false;
                car.ox = ox;
                car.oy = oy;
                car.oz = oz;
                for (std::size_t k = 0; k < car.base.size() && k < car.chunks.size(); ++k) {
                    if (car.base[k]._44 == 0.f || car.chunks[k] == kNoChunk) continue;
                    XMFLOAT4X4 m = car.base[k];
                    m._14 += ox;
                    m._24 += oy;
                    m._34 += oz;
                    renderer.set_chunk_world_matrix(car.chunks[k], &m._11);
                }
            }
            // (diagnostics, FEDITOR_AI_SMOOTH: how far each picture's step of a car near by is from an even one, drawn on
            //  along its speed and as the ticks alone would leave it)
            static const bool s_smooth_log = std::getenv("FEDITOR_AI_SMOOTH") != nullptr;
            if (s_smooth_log) {
                static std::uint64_t s_id = 0;
                static double s_last = 0.0, s_sum[2]{}, s_max[2]{};
                static float s_was[2][2]{};
                static int s_n = 0;
                auto it = ai_traffic_cars.find(s_id);
                const auto good = [&](const AiTrafficCar& c) {
                    const float dx = c.px - mx, dy = c.py - my;
                    return !c.base.empty() && c.base[0]._44 != 0.f && c.has_v && c.vx * c.vx + c.vy * c.vy > 9.f && dx * dx + dy * dy < 90.f * 90.f;
                };
                const bool same = it != ai_traffic_cars.end() && good(it->second);
                if (!same) {
                    s_id = 0;
                    for (auto i = ai_traffic_cars.begin(); i != ai_traffic_cars.end(); ++i)
                        if (good(i->second)) {
                            s_id = i->first;
                            it = i;
                            break;
                        }
                }
                if (s_id != 0) {
                    const auto& c = it->second;
                    const float at[2][2] = {{c.base[0]._14 + c.ox, c.base[0]._24 + c.oy}, {c.base[0]._14, c.base[0]._24}};
                    const float step = static_cast<float>(s_clock - s_last);
                    for (int k = 0; k < 2; ++k) {
                        if (same) {
                            const double e = std::hypot(at[k][0] - s_was[k][0] - c.vx * step, at[k][1] - s_was[k][1] - c.vy * step);
                            s_sum[k] += e;
                            s_max[k] = (std::max)(s_max[k], e);
                        }
                        s_was[k][0] = at[k][0];
                        s_was[k][1] = at[k][1];
                    }
                    if (same && ++s_n >= 300) {
                        char line[200];
                        std::snprintf(line, sizeof(line), "AI_SMOOTH uneven cm per picture: shown avg %.2f max %.1f, ticks alone avg %.2f max %.1f",
                                      100.0 * s_sum[0] / s_n, 100.0 * s_max[0], 100.0 * s_sum[1] / s_n, 100.0 * s_max[1]);
                        omsi::log::info(line);
                        s_n = 0;
                        for (int k = 0; k < 2; ++k) s_sum[k] = s_max[k] = 0.0;
                    }
                }
                s_last = s_clock;
            }
            const float lag = static_cast<float>((std::clamp)(s_clock - ai_lamps_at, 0.0, 0.3));
            for (std::size_t i = 0; i < ai_lamps_n && (i + 1) * 3 <= ai_lamps_v.size() && (i + 1) * 10 <= ai_lamps_base.size(); ++i)
                for (int a = 0; a < 3; ++a) ai_lamps[i * 10 + a] = ai_lamps_base[i * 10 + a] + ai_lamps_v[i * 3 + a] * lag;
        };
        // Steps of a 60th of a second or longer, whatever the frame rate (openOMSI's own are 0.02 s): in those of a
        // 200 fps frame a standing car never gathered the speed to move off, and queues stood through green lights.
        if (s_owed_dt < 0.0155f) {
            ai_move_on();
            return;
        }
        // (a car followed or selected moves in step with the picture as far as that goes: a tick is waited for, but
        //  not one that is long at it)
        if (!ai_tick.settled(ai_follow_id != 0 || ai_selected_id != 0 ? 10.0 : 0.0)) {
            ai_move_on();
            return;
        }
        // what the player's bus needs of the traffic till the next step is done
        if (ai_traffic && omsi_bus) {
            ai_bodies_snap.resize(4 * 2048);
            ai_bodies_snap.resize(4 * oo_traffic_bodies(ai_traffic, ai_bodies_snap.data(), 2048));
            ai_body_mats_snap.clear();
            for (int i = 0, nc = oo_traffic_car_count(ai_traffic); i < nc; ++i) {
                std::array<float, 16> m{};
                if (oo_traffic_car_body(ai_traffic, i, m.data())) ai_body_mats_snap.push_back(m);
                // (test: OMSI_TRACE_AI_TILT=1 names every car leaning more than 20 degrees)
                static const bool s_tilt = std::getenv("OMSI_TRACE_AI_TILT") != nullptr;
                static int s_tilt_n = 0;
                if (s_tilt && m[15] == 1.f && m[10] < 0.94f && ++s_tilt_n % 30 == 1)
                    log::info("AI_TILT up.z=" + std::to_string(m[10]) + " at (" + std::to_string(m[12]) + "," +
                              std::to_string(m[13]) + "," + std::to_string(m[14]) + ")");
            }
        }
        s_shown = s_covers;
        s_covers = s_clock;
        dt = s_owed_dt;
        s_owed_dt = 0.f;
        refresh_surface_index(); // the cars stand on every [surface] object, bus or no bus
        if (ai_ground_snap.gen != surface_gen) {
            ai_ground_snap.gen = surface_gen;
            ai_ground_snap.full_gen = surface_full_gen;
            ai_ground_snap.dirty.assign(surface_dirty.begin(), surface_dirty.end());
        }
        {
            float vx = 0.f, vy = 0.f, vz = 0.f;
            camera.eye_position(vx, vy, vz);
            ai_ground_snap.ex = vx;
            ai_ground_snap.ey = vy;
        }
        ai_ground_fill_ahead(ai_old_way ? 0.3 : 0.4);
        ai_lap(0);
        if (!ai_traffic) {
            // (made on a worker: it reads the map's ailists and loads every AI vehicle type - a third of a second
            //  and more of a frozen editor when done here)
            static std::future<OoTraffic*> s_creating;
            if (!s_creating.valid()) {
                const auto u8 = cfg.global.root.u8string();
                std::string dir(u8.begin(), u8.end());
                // (test hook: another folder's ailists.cfg / unsched_vehgroups.txt - other vehicles on the same map)
                if (const char* td = std::getenv("FEDITOR_TEST_AI_DIR"); td && *td) dir = td;
                const float radius = ai_traffic_radius;
                s_creating = std::async(std::launch::async, [dir, want, radius, own = two_wheels_assets()]() {
                    if (!own.empty()) (void)oo_two_wheels_install(own.c_str());
                    return oo_traffic_create(dir.c_str(), want, radius, 0);
                });
                return;
            }
            if (s_creating.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            ai_traffic = s_creating.get();
            if (!ai_traffic) return;
            ai_traffic_target = want;
            oo_traffic_set_ground(
                ai_traffic,
                +[](void* user, double x, double y, double* out_z) -> int32_t {
                    auto* f = static_cast<std::function<float(float, float)>*>(user);
                    *out_z = (*f)(static_cast<float>(x), static_cast<float>(y));
                    return 1;
                },
                &ai_traffic_ground_fn);
            log::info("ai traffic: on, " + std::to_string(want) + " cars within " +
                      std::to_string(static_cast<int>(ai_traffic_radius)) + " m");
            ai_prewarm_fill();
        }
        if (want != ai_traffic_target) {
            ai_traffic_target = want;
            ai_spawn.sent = want;
            oo_traffic_set_target(ai_traffic, want, ai_traffic_radius);
        }
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const double now = glfwGetTime();
        // edited roads / crossings: their lanes again, so that the traffic drives what is there now
        if (now - ai_traffic_live_t > (ai_old_way ? 0.35 : 0.09)) {
            ai_traffic_live_t = now;
            ai_traffic_live_refresh(ai_old_way);
        }
        if (ai_lanes_due.descs.empty()) ai_lanes_due_t = now;
        else if (now - ai_lanes_due_t > 1.5) ai_lanes_over(ex, ey); // (the view went elsewhere before the place was done)
        // new lanes around the ring of points, a cell again when the map grew since it was fed
        if (now - ai_traffic_feed_t > 0.25) {
            ai_traffic_feed_t = now;
            const std::size_t stamp = edit_splines.size() + edit_objects.size();
            const bool bus = omsi_bus != nullptr;
            const int n_ring = bus ? 10 : 9;
            for (int tries = 0; tries < n_ring; ++tries) {
                const int r = ai_traffic_ring_i++ % n_ring;
                float px = ex, py = ey;
                if (r >= 1 && r <= 8) {
                    const float a = static_cast<float>(r - 1) * 0.785398f;
                    px += 380.f * std::cos(a);
                    py += 380.f * std::sin(a);
                } else if (r == 9) {
                    px = omsi_bus->x;
                    py = omsi_bus->y;
                }
                constexpr float kCell = 250.f;
                const std::int64_t cell = (static_cast<std::int64_t>(std::floor(px / kCell)) << 32) ^
                                          static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(py / kCell)));
                auto [it, fresh] = ai_traffic_fed_cells.try_emplace(cell, stamp);
                if (!fresh && it->second == stamp) continue;
                it->second = stamp;
                if (ai_traffic_feed((std::floor(px / kCell) + 0.5f) * kCell, (std::floor(py / kCell) + 0.5f) * kCell,
                                    ai_old_way ? kAiFeedAll : std::size_t{40})) {
                    it->second = ~std::size_t{0}; // (the rest of it in a moment)
                    --ai_traffic_ring_i;
                    ai_traffic_feed_t = now - 0.2;
                }
                break; // (one a quarter second: a network build is a few milliseconds on X10 Berlin)
            }
            if (ai_traffic_fed_cells.size() > 4096) ai_traffic_fed_cells.clear();
        }
        // (once the feeding has been quiet for a moment: an end may only wait for its neighbour)
        if (ai_bridge_seen != ai_lane_ends.size()) {
            ai_bridge_seen = ai_lane_ends.size();
            ai_bridge_t = now;
        } else if (now - ai_bridge_t > 1.5 && ai_lanes_due.descs.empty() && !ai_lanes_go) {
            if (!stream_busy() || now - ai_bridge_t > 4.0) {
                ai_bridge_t = now;
                if (ai_bridge_ends(ex, ey)) ai_lanes_over(ex, ey);
            }
        }
        ai_lap(1);
        // the player's bus: its front section's box and every coupled section's (the traffic sees the whole
        // articulated bus, not a 12 m box around its front)
        oo_traffic_set_bus(ai_traffic, omsi_bus && omsi_bus->oo ? omsi_bus->oo : nullptr);
        // the player's bus just put down (spawned, reset, taken over from a timetable bus): the AI cars whose bodies
        // overlap its rectangle (plus 1 m) are taken off - they stood inside it
        {
            static const void* s_bus_seen = nullptr;
            const void* bus_now = omsi_bus ? static_cast<const void*>(omsi_bus.get()) : nullptr;
            if (bus_now && (bus_now != s_bus_seen || omsi_bus->age < 0.5f)) {
                const float hl = omsi_bus->doc.bbox_half_y + 1.f, hw = omsi_bus->doc.bbox_half_x + 1.f;
                const float hr = omsi_bus->heading_deg * 3.14159265f / 180.f;
                const float fx2 = std::sin(hr), fy2 = std::cos(hr); // forward (OMSI heading)
                const float cx = omsi_bus->x + fx2 * omsi_bus->doc.bbox_offset_y, cy = omsi_bus->y + fy2 * omsi_bus->doc.bbox_offset_y;
                std::vector<std::uint64_t> under;
                const int nc = oo_traffic_car_count(ai_traffic);
                for (int i = 0; i < nc; ++i) {
                    std::uint64_t cid = 0;
                    int mc = 0;
                    float b16[16];
                    if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || !oo_traffic_car_body(ai_traffic, i, b16)) continue;
                    const float dx = b16[12] - cx, dy = b16[13] - cy;
                    const float along = dx * fx2 + dy * fy2, side = dx * fy2 - dy * fx2;
                    // (the car's own half size, about 2.5 x 1 m, counts too)
                    if (std::fabs(along) < hl + 2.5f && std::fabs(side) < hw + 1.f) under.push_back(cid);
                }
                for (const auto cid : under) (void)oo_traffic_remove_car(ai_traffic, cid);
                if (!under.empty())
                    log::info("ai traffic: " + std::to_string(under.size()) + " AI car(s) under the player's bus taken off");
            }
            s_bus_seen = bus_now;
        }
        ai_jam_check(dt, ex, ey, ez);
        ai_life_step(now);
        ai_service_frame(ex, ey, now);
        ai_pick_frame(ex, ey, now);
        ai_take_over();
        // the lights as the editor shows them (the crossing's or its [varparent]'s program, on the editor's
        // clock and time scale): the traffic ran a program of its own, out of step with the lamps on screen
        // (at x5 completely), and drove through what looked red
        for (const auto obj : ai_traffic_light_objs)
            for (int li = 0; li < 32; ++li) {
                const int ph = scenery_scripts.traffic_light_phase(obj, li);
                if (ph < 0 || !oo_traffic_light_set(ai_traffic, obj, li, ph)) break;
            }
        const float fx = camera.target_x - ex, fy = camera.target_y - ey;
        {
            int fbw = 1, fbh = 1;
            glfwGetFramebufferSize(window, &fbw, &fbh);
            oo_traffic_set_view(ai_traffic, camera.target_x - ex, camera.target_y - ey, camera.target_z - ez, 45.f,
                                fbh > 0 ? static_cast<float>(fbw) / static_cast<float>(fbh) : 1.78f);
        }
        // (on its own thread with a bus of yours too: it takes the bus's outline above and does not touch it again. Here
        //  it held the picture up for 2 ms, in the worst frames for 13)
        oo_traffic_set_night(ai_traffic, ai_traffic_night ? 1 : 0);
        const float tick_hour = panel.imgui_state().sim_hour;
        // the view cone for the pictures below: a car well out of it is posed every 6th frame only
        float vfx = camera.target_x - ex, vfy = camera.target_y - ey, vfz = camera.target_z - ez;
        {
            const float l = std::sqrt(vfx * vfx + vfy * vfy + vfz * vfz);
            if (l > 1e-5f) {
                vfx /= l;
                vfy /= l;
                vfz /= l;
            }
        }
        static std::uint32_t s_pose_frame = 0;
        ++s_pose_frame;
        ai_lap(2);
        ai_traffic_pump_protos(ai_picked_id != 0 && !ai_pick_shown ? 10.0 : ai_old_way ? 3.0 : 1.2);
        if (!ai_prewarm.empty() && std::none_of(ai_traffic_protos.begin(), ai_traffic_protos.end(),
                                                [](const auto& e) { return e.second.state == 1 || e.second.state == 2; })) {
            const std::string file = std::move(ai_prewarm.front());
            ai_prewarm.pop_front();
            (void)ai_traffic_proto(file);
        }
        ai_lap(3);
        // pictures: clones of each type's model, posed by openOMSI
        for (auto& [id, car] : ai_traffic_cars) car.seen = false;
        const int n = oo_traffic_car_count(ai_traffic);
        char buf[1024];
        bool dressed_one = false; // (one new car's meshes a frame: a few milliseconds each)
        for (int i = 0; i < n; ++i) {
            std::uint64_t id = 0;
            int mc = 0;
            if (!oo_traffic_car(ai_traffic, i, &id, &mc)) continue;
            auto& car = ai_traffic_cars[id];
            car.seen = true;
            ai_lap(5);
            if (float b16[16]; ai_carry && oo_traffic_car_body(ai_traffic, i, b16)) {
                const double since = s_shown - car.at;
                if (car.at >= 0.0 && since > 0.004 && since < 0.3) {
                    const float inv = static_cast<float>(1.0 / since);
                    const float nx = (b16[12] - car.px) * inv, ny = (b16[13] - car.py) * inv, nz = (b16[14] - car.pz) * inv;
                    if (nx * nx + ny * ny + nz * nz > 55.f * 55.f) {
                        car.vx = car.vy = car.vz = 0.f; // (put somewhere else)
                        car.has_v = false;
                    } else if (!car.has_v) {
                        car.vx = nx;
                        car.vy = ny;
                        car.vz = 0.f;
                        car.has_v = true;
                    } else {
                        // (the springs' bobbing is not carried on: only the slope of the road)
                        car.vx += (nx - car.vx) * 0.6f;
                        car.vy += (ny - car.vy) * 0.6f;
                        car.vz += (nz - car.vz) * 0.1f;
                    }
                } else if (since >= 0.3) {
                    car.vx = car.vy = car.vz = 0.f;
                    car.has_v = false;
                }
                if (since > 0.004) {
                    car.at = s_shown;
                    car.px = b16[12];
                    car.py = b16[13];
                    car.pz = b16[14];
                }
            }
            if ((car.chunks.empty() || car.dress_k >= 0) && mc > 0) {
                if (dressed_one && id != ai_picked_id) continue; // (the picked bus not behind every car of its new place)
                bool parts_ready = true;
                std::string last_part; // (its meshes come part by part: each part looked up once)
                for (int k = 0; k < mc && parts_ready && car.chunks.empty(); ++k)
                    if (oo_traffic_car_part_file(ai_traffic, i, k, buf, sizeof(buf))) {
                        if (last_part == buf) continue;
                        last_part = buf;
                        const int stt = ai_traffic_proto(std::string(buf)).state;
                        parts_ready = stt == 3 || stt == -1;
                    }
                if (!parts_ready) continue; // (its model is still being read: it shows once that is done)
                dressed_one = true;
                if (id == ai_picked_id && !ai_pick_shown) {
                    ai_pick_shown = true;
                    log::info("ai pick: shown after " + std::to_string(static_cast<int>((now - ai_pick_t0) * 1000.0)) + " ms");
                }
                if (car.chunks.empty()) {
                    car.chunks.assign(static_cast<std::size_t>(mc), kNoChunk);
                    car.changes.assign(static_cast<std::size_t>(mc), nullptr);
                    car.mc_state.assign(static_cast<std::size_t>(mc), {});
                    car.dress_k = 0;
                }
                auto& used = car.dress_used;
                const auto dress_t0 = std::chrono::steady_clock::now();
                const int dress_from = car.dress_k;
                bool dress_later = false;
                for (int k = dress_from; k < mc && k < static_cast<int>(car.chunks.size()); ++k) {
                    // (a millisecond of it a picture; none of it shows before all of it is there)
                    if (k > dress_from && !ai_old_way && id != ai_picked_id &&
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - dress_t0).count() > 1.0) {
                        car.dress_k = k;
                        dress_later = true;
                        break;
                    }
                    if (!oo_traffic_car_part_file(ai_traffic, i, k, buf, sizeof(buf))) continue;
                    const std::string part(buf);
                    auto& pr = ai_traffic_proto(part);
                    if (!pr.ok || !oo_traffic_car_mesh_file(ai_traffic, i, k, buf, sizeof(buf))) continue;
                    static std::unordered_map<std::string, std::string> s_canon; // (opens the file: once each)
                    auto [cit, unknown] = s_canon.try_emplace(buf);
                    if (unknown) {
                        const auto lex = std::filesystem::u8path(buf).lexically_normal().u8string();
                        if (const auto known = pr.assets->canon.find(ai_traffic_lower(std::string(lex.begin(), lex.end())));
                            known != pr.assets->canon.end()) {
                            cit->second = known->second; // (the worker that read the model has asked the disk)
                        } else {
                            const auto canon = std::filesystem::weakly_canonical(std::filesystem::u8path(buf)).u8string();
                            cit->second = ai_traffic_lower(std::string(canon.begin(), canon.end()));
                        }
                    }
                    const std::string& file = cit->second;
                    const auto it = pr.by_file.find(file);
                    if (it == pr.by_file.end()) {
                        static std::unordered_set<std::string> s_logged_miss;
                        if (s_logged_miss.size() < 200 && s_logged_miss.insert(file).second)
                            log::info("ai traffic: DIAG no model mesh for " + file + " (part " + pr.name + ", " +
                                      std::to_string(pr.by_file.size()) + " files in its model)");
                        continue;
                    }
                    std::size_t& taken = used[ai_traffic_lower(part)][file];
                    if (taken >= it->second.size()) continue;
                    const std::size_t src = it->second[taken++];
                    if (const auto cl = renderer.clone_chunk(src)) {
                        renderer.set_chunk_visible(*cl, false); // (shown where its car is once the car is posed)
                        car.chunks[static_cast<std::size_t>(k)] = *cl;
                        if (const auto tt = pr.texttex.find(src); tt != pr.texttex.end())
                            for (auto e : tt->second) {
                                e.chunk = *cl;
                                car.texttex.push_back(std::move(e));
                            }
                        renderer.set_chunk_size_cull_scale(*cl, 5.f); // (small parts of far cars not drawn)
                        // its mesh's [viewpoint] (OMSI: 1 outside, 2 inside, 4 AI), chosen each frame by the view:
                        // 0x40 marks a mesh that has one (0 = every view)
                        if (const auto vp = pr.viewpoint.find(src); vp != pr.viewpoint.end() && vp->second != 0) {
                            if (car.hide.size() < static_cast<std::size_t>(mc)) car.hide.assign(static_cast<std::size_t>(mc), 0);
                            car.hide[static_cast<std::size_t>(k)] = static_cast<char>(0x40 | (vp->second & 7));
                        }
                        // its paint scheme (openOMSI picks one per car from the model's [CTC] .cti list): every slot
                        // showing a [CTCTexture] default takes the scheme's file, as Omsi.exe repaints a vehicle
                        char pb[4096];
                        const std::size_t pn = oo_traffic_car_paint(ai_traffic, i, k, pb, sizeof(pb));
                        std::string_view rest(pb, (std::min)(pn, sizeof(pb) - 1));
                        while (!rest.empty()) {
                            const auto eol = rest.find('\n');
                            const std::string_view line = rest.substr(0, eol);
                            rest = eol == std::string_view::npos ? std::string_view{} : rest.substr(eol + 1);
                            const auto tab = line.find('\t');
                            if (tab == std::string_view::npos || tab == 0 || tab + 1 >= line.size()) continue;
                            std::string key = "ctc:" + std::string(line.substr(0, tab));
                            for (char& c : key) {
                                if (c == '\\') c = '/';
                                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                            }
                            std::filesystem::path file = std::filesystem::u8path(std::string(line.substr(tab + 1)));
                            if (file.is_relative()) {
                                // (not found in the scheme folder: beside the model's own textures, as openOMSI does)
                                if (pr.model && pr.model->has_value())
                                    file = (*pr.model)->cfg_path.parent_path().parent_path() / "Texture" / file;
                            }
                            car.paint.emplace_back(static_cast<std::size_t>(k), std::move(key), std::move(file));
                        }
                        if (const auto ci = pr.changes.find(src); ci != pr.changes.end())
                            car.changes[static_cast<std::size_t>(k)] = &ci->second;
                    }
                }
                if (dress_later) {
                    ai_lap(4);
                    continue;
                }
                car.dress_k = -1;
                car.dress_used.clear();
                car.dressed_t = now;
                car.wait_paint = !ai_old_way && !car.paint.empty() && id != ai_picked_id;
                // (diagnostics: per type once, how many of its meshes the openOMSI vars hide)
                static std::unordered_set<std::string> s_logged_vis;
                if (oo_traffic_car_part_file(ai_traffic, i, 0, buf, sizeof(buf)) && s_logged_vis.size() < 60 &&
                    s_logged_vis.insert(buf).second) {
                    int shown = 0, hidden = 0, none = 0;
                    std::string hidden_names;
                    for (int k = 0; k < mc; ++k) {
                        float m16[16];
                        const int r = oo_traffic_car_mesh_world(ai_traffic, i, k, m16);
                        if (r == 1) ++shown;
                        else if (r == 2) {
                            ++hidden;
                            char fb[512];
                            if (hidden <= 6 && oo_traffic_car_mesh_file(ai_traffic, i, k, fb, sizeof(fb)))
                                hidden_names += std::string(" ") + std::filesystem::u8path(fb).filename().string();
                        } else ++none;
                    }
                    int chunks = 0;
                    for (const auto c : car.chunks) chunks += c != kNoChunk;
                    log::info("ai traffic: DIAG type " + std::filesystem::u8path(buf).filename().string() + ": " +
                              std::to_string(mc) + " meshes, " + std::to_string(chunks) + " with a model chunk, shown " +
                              std::to_string(shown) + " hidden " + std::to_string(hidden) + hidden_names);
                    for (std::size_t k = 0; k < car.chunks.size() && k < 10; ++k)
                        if (car.chunks[k] != kNoChunk)
                            log::info("ai traffic: DIAG   " + renderer.chunk_debug_line(car.chunks[k]));
                }
            }
            ai_lap(4);
            const bool lamps = now - car.lamps_t > 0.15;
            if (lamps) car.lamps_t = now;
            // paint: the scheme's texture decodes on a worker; the slot shows its own until then (looked at on
            // the lamp tick, not every frame: one texture goes up a frame, the rest of the cars only wait)
            for (auto pit = car.paint.begin(); (lamps || car.wait_paint) && pit != car.paint.end();) {
                const auto& [pk, key, file] = *pit;
                const std::size_t pch = pk < car.chunks.size() ? car.chunks[pk] : kNoChunk;
                if (pch == kNoChunk) { pit = car.paint.erase(pit); continue; }
                renderer.set_chunk_freetex_variant(pch, key, file);
                if (renderer.chunk_freetex_variant_ready(pch, key, file)) pit = car.paint.erase(pit);
                else ++pit;
            }
            if (car.wait_paint && (car.paint.empty() || now - car.dressed_t > 4.0)) car.wait_paint = false;
            // its displays: the script's strings (a timetable bus's line and destination, the plate) drawn in
            // their .oft fonts on a worker and put up when baked - on the lamp tick, at most two new bakes a frame
            // over all cars, and again only when the text changes
            if (lamps && !car.texttex.empty()) {
                static std::uint64_t s_tt_frame = ~0ull;
                static int s_tt_sub = 0;
                static bool s_tt_up = false; // (one baked display goes up to the GPU a frame)
                if (s_tt_frame != s_pose_frame) {
                    s_tt_frame = s_pose_frame;
                    s_tt_sub = 0;
                    s_tt_up = false;
                }
                for (auto& e : car.texttex) {
                    if (!s_tt_up && e.job && e.job->done.load(std::memory_order_acquire)) {
                        s_tt_up = true;
                        const auto& img = e.job->img;
                        const std::uint8_t clear[16]{};
                        const bool up = img && !img->rgba.empty()
                                            ? renderer.replace_chunk_albedo_rgba(e.chunk, img->rgba.data(), img->width, img->height, e.ti)
                                            : renderer.replace_chunk_albedo_rgba(e.chunk, clear, 2, 2, e.ti);
                        if (!up && ++e.job->tries < 20) continue; // (the upload lists were all in flight: next frame)
                        e.shown = e.job->text;
                        e.ever = true;
                        e.job.reset();
                    }
                    if (e.job || s_tt_sub >= 2) continue;
                    char tb[1024];
                    const std::size_t tn = oo_traffic_car_texttex_string(ai_traffic, i, e.field.c_str(), tb, sizeof(tb));
                    std::string text(tb, (std::min)(tn, sizeof(tb) - 1));
                    if (e.ever && text == e.shown) continue;
                    auto job = std::make_shared<BusTextBake>();
                    job->text = text;
                    e.job = job;
                    ++s_tt_sub;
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
            auto car_var = [&](const std::string& name) { return oo_traffic_car_var(ai_traffic, i, name.c_str(), 0.f); };
            // (out of the view - more than ~65 degrees off it and 40 m away: not drawn, posed every 6th frame, each
            //  car on its own beat; its first mesh tells where it is)
            if (!car.chunks.empty() && id != ai_follow_id && ((s_pose_frame + static_cast<std::uint32_t>(i)) % 6u) != 0u) {
                float p16[16];
                if (oo_traffic_car_mesh_world(ai_traffic, i, 0, p16)) {
                    const float dx = p16[12] - ex, dy = p16[13] - ey, dz = p16[14] - ez;
                    const float dl = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (dl > 40.f && (dx * vfx + dy * vfy + dz * vfz) < 0.42f * dl) continue;
                    // (far off, every other time: it is carried on along its speed in between, see ai_move_on)
                    if (ai_carry && !ai_old_way && !lamps && car.has_v && dl > 150.f && dl < 245.f &&
                        ((s_pose_frame + static_cast<std::uint32_t>(i)) & 1u) != 0u) continue;
                }
            }
            if (ai_carry) {
                car.base.assign(car.chunks.size(), XMFLOAT4X4{});
                car.base_at = s_shown;
                car.base_new = true;
            } else if (!car.base.empty()) {
                car.base.clear();
            }
            for (int k = 0; k < mc && k < static_cast<int>(car.chunks.size()); ++k) {
                const std::size_t ch = car.chunks[static_cast<std::size_t>(k)];
                if (ch == kNoChunk) continue;
                float m16[16];
                const int r = oo_traffic_car_mesh_world(ai_traffic, i, k, m16);
                if (lamps && r == 1) {
                    // its lamps (head / brake / blinker textures) and light maps follow its script variables
                    if (const auto* chg = car.changes[static_cast<std::size_t>(k)])
                        vehicle_apply_changes(ch, *chg, car.mc_state[static_cast<std::size_t>(k)], car_var);
                    if (renderer.chunk_has_uv_vars(ch)) renderer.apply_chunk_uv_vars(ch, car_var);
                }
                // [viewpoint] by the view: the car followed from its cab or saloon (follow views driver / passenger)
                // is seen from inside (bit 2); every other AI car - and the followed one from behind or outside - as
                // OMSI shows AI vehicles (bit 4: simplified saloons, no cab gauges)
                const int vp_bit = (id == ai_follow_id && (ai_follow_cam == 1 || ai_follow_cam == 3)) ? 2 : 4;
                const char vpm = static_cast<std::size_t>(k) < car.hide.size() ? car.hide[static_cast<std::size_t>(k)] : 0;
                // (a mesh not shown is not moved either: each move has the renderer look at it again)
                if (r != 1 || car.wait_paint || (vpm != 0 && (vpm & vp_bit) == 0)) {
                    renderer.set_chunk_visible(ch, false);
                    continue;
                }
                XMFLOAT4X4 m{};
                std::memcpy(&m, m16, sizeof(m));
                if (ai_carry)
                    XMStoreFloat4x4(&car.base[static_cast<std::size_t>(k)], XMMatrixTranspose(XMLoadFloat4x4(&m)));
                else
                    renderer.set_chunk_world_matrix(ch, store_world_transposed(XMLoadFloat4x4(&m)).data());
                renderer.set_chunk_visible(ch, true);
            }
        }
        ai_lap(5);
        for (auto it = ai_traffic_cars.begin(); it != ai_traffic_cars.end();) {
            if (it->second.seen) {
                ++it;
                continue;
            }
            for (const auto ch : it->second.chunks)
                if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
            it = ai_traffic_cars.erase(it);
        }
        if (now - ai_traffic_log_t > 10.0) {
            ai_traffic_log_t = now;
            if (oo_traffic_stats(ai_traffic, buf, sizeof(buf))) log::info(std::string("ai traffic: ") + buf);
            int slots = 0, lit = 0, cars_lit = 0;
            for (const auto& [cid, c] : ai_traffic_cars) {
                int on = 0;
                for (const auto& st : c.mc_state)
                    for (const auto v : st) {
                        ++slots;
                        on += v == 1;
                    }
                lit += on;
                cars_lit += on > 0;
            }
            log::info("ai traffic: lamps " + std::to_string(lit) + "/" + std::to_string(slots) + " slots on, " +
                      std::to_string(cars_lit) + " cars with a lamp lit");
        }
        ai_lap(6);
        // the camera on the followed vehicle after the tick and the pictures: run before them it stood on the last
        // frame's pose while the car was drawn on this one's - a frame behind, by a different amount each frame
        ai_follow_frame();
        // Test (OMSI_AI_TEST=1): the camera over the nearest junction with lights, day shots every 30 s with the
        // stuck cars in the log; then a car selected (shots before / after: nothing else may vanish), then a
        // timetable bus followed from its driver's seat; closes the editor at the end. Shots in shots/aitest_*.bmp
        static const bool s_ai_test = std::getenv("OMSI_AI_TEST") != nullptr;
        if (s_ai_test) {
            static double s_t0 = -1.0, s_next = 0.0;
            static int s_step = 0;
            static float s_jx = 0.f, s_jy = 0.f, s_jz = 0.f;
            if (s_t0 < 0.0) s_t0 = now;
            const double t = now - s_t0;
            ui::set_hide_all_ui(s_step < 6);
            auto shot = [&](const std::string& name) {
                renderer.set_pending_screenshot(std::filesystem::path("shots") / ("aitest_" + name + ".bmp"));
                log::info("ai test: shot " + name);
            };
            auto stuck_report = [&](const char* tag) {
                const int nc = oo_traffic_car_count(ai_traffic);
                int n_near = 0, standing = 0, stuck = 0;
                int by_action[16]{};
                std::string lines;
                for (int i = 0; i < nc; ++i) {
                    std::uint64_t cid = 0;
                    int mc = 0;
                    float m16[16];
                    if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || !oo_traffic_car_mesh_world(ai_traffic, i, 0, m16)) continue;
                    if (std::hypot(m16[12] - s_jx, m16[13] - s_jy) > 150.f) continue;
                    ++n_near;
                    OoCarState cs{};
                    if (!oo_traffic_car_state(ai_traffic, cid, &cs)) continue;
                    if (cs.action >= 0 && cs.action < 16) ++by_action[cs.action];
                    if (cs.speed_kmh < 1.f) ++standing;
                    if (cs.stopped_s > 45.f) {
                        ++stuck;
                        if (stuck <= 8)
                            lines += " [" + std::to_string(cid) + " act=" + std::to_string(cs.action) + " why=" + cs.why + " " +
                                     std::to_string(static_cast<int>(cs.why_dist)) + "m stood=" +
                                     std::to_string(static_cast<int>(cs.stopped_s)) + "s waits_on=" + std::to_string(cs.waits_on) + " at " + std::to_string(static_cast<int>(m16[12])) + "," +
                                     std::to_string(static_cast<int>(m16[13])) + "," + std::to_string(static_cast<int>(m16[14])) + "]";
                    }
                }
                for (const auto obj : ai_traffic_light_objs) {
                    const auto oit = edit_obj_by_id.find(obj);
                    if (oit == edit_obj_by_id.end() || !oit->second) continue;
                    if (std::hypot(oit->second->position.x - s_jx, oit->second->position.y - s_jy) > 150.f) continue;
                    lines += " {lights " + std::to_string(obj) + " t=" + std::to_string(static_cast<int>(scenery_scripts.traffic_light_elapsed(obj)));
                    for (int li = 0; li < 8; ++li) lines += " " + std::to_string(scenery_scripts.traffic_light_phase(obj, li));
                    lines += "}";
                }
                std::string acts;
                for (int a = 0; a < 16; ++a) acts += " " + std::to_string(by_action[a]);
                log::info(std::string("ai test: ") + tag + " cars within 150 m=" + std::to_string(n_near) + " standing=" +
                          std::to_string(standing) + " stood>45s=" + std::to_string(stuck) + " jams broken=" + std::to_string(ai_jams_broken) + " actions[0..15]=" + acts + lines);
            };
            if (s_step == 0 && t > 25.0 && !ai_traffic_light_objs.empty()) {
                // the crossing with lights nearest the view
                float best = 1e30f;
                for (const auto obj : ai_traffic_light_objs) {
                    const auto it = edit_obj_by_id.find(obj);
                    if (it == edit_obj_by_id.end() || !it->second) continue;
                    const float d = std::hypot(it->second->position.x - ex, it->second->position.y - ey);
                    if (d < best) {
                        best = d;
                        s_jx = it->second->position.x;
                        s_jy = it->second->position.y;
                        s_jz = it->second->position.z;
                    }
                }
                panel.imgui_state().sim_hour = 13.f;
                camera.target_x = s_jx;
                camera.target_y = s_jy;
                camera.target_z = s_jz + 1.f;
                camera.ground_z = camera.target_z;
                camera.radius = 70.f;
                camera.phi = 0.75f;
                camera.reset_mouse();
                log::info("ai test: junction at " + std::to_string(s_jx) + "," + std::to_string(s_jy) + " (" +
                          std::to_string(static_cast<int>(best)) + " m from the view)");
                s_step = 1;
                s_next = t + 30.0;
            } else if (s_step >= 1 && s_step <= 4 && t > s_next) {
                stuck_report(("junction " + std::to_string(s_step)).c_str());
                shot("junction_" + std::to_string(s_step));
                ++s_step;
                s_next = t + 30.0;
            } else if (s_step == 5 && t > s_next) {
                // item 1: a car selected; nothing else may vanish
                float best = 1e30f;
                std::uint64_t pick = 0;
                for (const auto& [cid, car] : ai_traffic_cars) {
                    for (const auto ch : car.chunks)
                        if (ch != kNoChunk) {
                            const auto r = static_cast<std::size_t>(ch);
                            (void)r;
                        }
                    const int nc = oo_traffic_car_count(ai_traffic);
                    for (int i = 0; i < nc; ++i) {
                        std::uint64_t id2 = 0;
                        int mc = 0;
                        float m16[16];
                        if (oo_traffic_car(ai_traffic, i, &id2, &mc) && id2 == cid && oo_traffic_car_mesh_world(ai_traffic, i, 0, m16)) {
                            const float d = std::hypot(m16[12] - s_jx, m16[13] - s_jy);
                            if (d < best) {
                                best = d;
                                pick = cid;
                            }
                        }
                    }
                }
                shot("select_before");
                ai_selected_id = pick;
                log::info("ai test: selected car " + std::to_string(pick));
                s_step = 6;
                s_next = t + 3.0;
            } else if (s_step == 6 && t > s_next) {
                shot("select_after");
                s_step = 7;
                s_next = t + 2.0;
            } else if (s_step == 7 && t > s_next) {
                ai_selected_id = 0;
                if (!ai_service_buses.empty()) {
                    ai_follow_start(ai_service_buses.front().id);
                    ai_follow_cam = 1;
                    ai_follow_snap = true;
                }
                s_step = 8;
                s_next = t + 6.0;
            } else if (s_step == 8 && t > s_next) {
                shot(ai_follow_id ? "bus_driver" : "bus_none");
                s_step = 9;
                s_next = t + 2.0;
            } else if (s_step == 9 && t > s_next) {
                ai_follow_stop();
                glfwSetWindowShouldClose(window, GLFW_TRUE);
                s_step = 10;
            }
        }
        {
            // (the near ones each time; the far ones, a pixel or two of movement, every other time)
            constexpr double kLampNear = 80.0;
            static std::vector<float> s_far;
            static std::size_t s_far_n = 0;
            static std::uint32_t s_far_turn = 0;
            ai_lamps.resize(kAiLampCap * 10);
            if (++s_far_turn & 1u) {
                ai_lamps_n = oo_traffic_lamps(ai_traffic, ex, ey, 260.0, ai_lamps.data(), kAiLampCap);
                s_far.assign(ai_lamps.begin(), ai_lamps.begin() + static_cast<std::ptrdiff_t>(ai_lamps_n * 10));
                s_far_n = ai_lamps_n;
            } else {
                ai_lamps_n = oo_traffic_lamps(ai_traffic, ex, ey, kLampNear, ai_lamps.data(), kAiLampCap);
                for (std::size_t i = 0; i < s_far_n && ai_lamps_n < kAiLampCap; ++i) {
                    const float* q = &s_far[i * 10];
                    if (std::hypot(q[0] - ex, q[1] - ey) <= kLampNear) continue;
                    std::memcpy(&ai_lamps[ai_lamps_n * 10], q, 10 * sizeof(float));
                    ++ai_lamps_n;
                }
            }
        }
        ai_lamps_v.assign(ai_lamps_n * 3, 0.f);
        ai_lamps_base.assign(ai_lamps.begin(), ai_lamps.begin() + static_cast<std::ptrdiff_t>(ai_lamps_n * 10));
        ai_lamps_at = s_shown;
        if (ai_carry && ai_lamps_n > 0) {
            static std::vector<const AiTrafficCar*> s_moving;
            s_moving.clear();
            for (const auto& [cid, car] : ai_traffic_cars)
                if (car.has_v && car.vx * car.vx + car.vy * car.vy > 0.04f && std::fabs(car.px - ex) < 250.f && std::fabs(car.py - ey) < 250.f)
                    s_moving.push_back(&car);
            for (std::size_t i = 0; i < ai_lamps_n; ++i) {
                float near2 = 8.f * 8.f;
                for (const auto* car : s_moving) {
                    const float dx = ai_lamps[i * 10] - car->px, dy = ai_lamps[i * 10 + 1] - car->py;
                    if (const float d2 = dx * dx + dy * dy; d2 < near2) {
                        near2 = d2;
                        ai_lamps_v[i * 3] = car->vx;
                        ai_lamps_v[i * 3 + 1] = car->vy;
                        ai_lamps_v[i * 3 + 2] = car->vz;
                    }
                }
            }
        }
        ai_move_on();
        if (OoTraffic* const sim = ai_traffic) {
            if (const int t = ai_spawn_target(oo_traffic_car_count(sim), want, dt, now); t != ai_spawn.sent) {
                ai_spawn.sent = t;
                oo_traffic_set_target(sim, t, ai_traffic_radius);
            }
            AiPutJob* const put = ai_put_job.on && !ai_put_job.done ? &ai_put_job : nullptr;
            std::atomic<double>* const took = &ai_spawn.step_ms;
            const std::shared_ptr<AiLanesDue> lanes = std::move(ai_lanes_go);
            ai_lanes_go.reset();
            ai_tick.start([=] {
                if (lanes) ai_lanes_add(sim, *lanes, ex, ey);
                if (put) {
                    put->id = put->ent.empty()
                                  ? oo_traffic_service_bus_stations(sim, "", put->x, put->y, put->stops.data(), put->stops.size() / 4,
                                                                    put->line.c_str(), put->terminus.c_str())
                                  : oo_traffic_service_bus(sim, "", put->ent.data(), put->ent.size() / 2, put->stops.data(),
                                                           put->stops.size() / 4, put->line.c_str(), put->terminus.c_str());
                    put->done = true;
                }
                const auto t0 = std::chrono::steady_clock::now();
                // (what a long step left behind is caught up with in short ones)
                const int steps = (std::max)(1, static_cast<int>(std::ceil(dt / 0.05f)));
                for (int k = 0; k < steps; ++k) oo_traffic_tick(sim, dt / static_cast<float>(steps), ex, ey, ez, fx, fy, nullptr, tick_hour);
                took->store(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            });
        }
    };
