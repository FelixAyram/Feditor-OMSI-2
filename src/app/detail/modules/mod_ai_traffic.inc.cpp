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
        std::unordered_map<std::size_t, std::vector<int>> pictures; // ... the [scripttexture]s it shows (matrix displays)
        std::unordered_map<std::size_t, std::vector<std::pair<std::string, std::string>>> free_tex; // ... [matl_freetex]: slot, string variable
        std::shared_ptr<VehModelAssets> assets = std::make_shared<VehModelAssets>(); // (the worker's until read_done)
        // its files, held open until they are on the GPU (the worker's until read_done): opened again here, once the
        // shared list had been emptied, one of them stood for 25 ms
        std::shared_ptr<std::unordered_map<std::string, std::shared_ptr<o3d::MappedO3D>>> files =
            std::make_shared<std::unordered_map<std::string, std::shared_ptr<o3d::MappedO3D>>>();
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
        unsigned paint_round = 0; // the last round in which it was looked at whether it is
        // [CTC] paint still to show: (mesh index, "ctc:<default>" key, scheme file) until its texture is up
        std::vector<std::tuple<std::size_t, std::string, std::filesystem::path>> paint;
        // its displays (destination, line number, plate): [useTextTexture] slots drawn with its script's strings
        std::vector<BusTextTex> texttex;
        // and those its script draws dot by dot ([scripttexture]) or names the file of ([matl_freetex]: side signs)
        struct Work {
            std::atomic<bool> done{false};
            std::shared_ptr<const void> pic;
            std::filesystem::path file;
        };
        struct Picture {
            int n = 0;
            std::vector<std::size_t> chunks;
            std::size_t up = 0; // the chunks that have it
            bool ever = false;
            double t = -1.0;
            std::shared_ptr<Work> work;
        };
        std::vector<Picture> pictures;
        struct FreeTex {
            std::size_t chunk = 0;
            std::string slot, var, shown;
            std::filesystem::path base; // the mesh it is on
            std::shared_ptr<Work> work;
        };
        std::vector<FreeTex> free_tex;
        std::vector<std::string> parts; // the .bus / .ovh files of its sections, once each
        // It is drawn between two steps of the traffic, not as the last one left it (traffic_smooth.rs keeps where its parts
        // stood; see ai_move_on): its meshes in the frame of their part as they were worked out last (_44 = 0: none),
        // those that move by themselves (`turns`: wheels, doors) on their way there from where they were drawn (`from`)
        std::vector<XMFLOAT4X4> base, from;
        std::vector<char> turns;
        bool any_turn = false;
        double from_t = 0.0, base_at = 0.0;
        float blend = 1.f;
        std::vector<XMFLOAT4X4> stood, drawn; // its body and coaches as the last step left them, and as they are drawn
        double at = -1.0;                     // that step's moment on the traffic's clock
        float px = 0.f, py = 0.f, pz = 0.f;   // where its body stood then
        float ox = 0.f, oy = 0.f, oz = 0.f;   // how far from there it is drawn
        bool base_new = false;
        double shown_t = -1.0;                // the traffic's clock in the last picture it was put in its place for
        // its coaches: x, y, z and the way each points (x, y), 5 a coach; and per mesh the part it is of (0 in front)
        std::vector<float> tail;
        std::vector<int> part_of;
    };
    std::unordered_map<std::uint64_t, AiTrafficCar> ai_traffic_cars;
    // Where every vehicle stood after the last steps of the traffic, and where it is in this picture. Main thread only.
    struct AiSmooth {
        OoSmooth* s = nullptr;
        AiSmooth() = default;
        AiSmooth(const AiSmooth&) = delete;
        AiSmooth& operator=(const AiSmooth&) = delete;
        ~AiSmooth() { oo_smooth_destroy(s); }
        OoSmooth* get() { return s ? s : (s = oo_smooth_create()); }
    } ai_smooth;
    // The player's own breakdown truck (mod_tow): what it asks of the traffic, done between two of its steps, and how the
    // car it is about stands.
    struct AiTow {
        std::function<bool(double[3])> hook_at; // x, y, the way it faces (deg); false: no truck at work
        bool want = false, start = false;       // a car within `radius` of x, y; it goes on the cable
        double x = 0.0, y = 0.0, radius = 0.0, near_ = 0.0, ask_t = 0.0;
        int end = -1; // 0 left alone, 1 delivered
        bool busy = false;            // the job is on, and
        const void* truck = nullptr;  // at work with this one (its lamps go by themselves)
        std::uint64_t id = 0;
        int state = 0;    // oo_traffic_tow_state
        double v[8]{};
    } ai_tow;
    auto ai_tow_step = [&](OoTraffic* t) {
        double h[3]{};
        const bool on = ai_tow.hook_at && ai_tow.hook_at(h);
        oo_traffic_tow_hook(t, on ? 1 : 0, h[0], h[1], h[2]);
        if (ai_tow.end >= 0) {
            if (ai_tow.id) oo_traffic_tow_end(t, ai_tow.id, ai_tow.end);
            ai_tow.end = -1, ai_tow.id = 0, ai_tow.state = 0, ai_tow.start = false;
        }
        if (ai_tow.want && !ai_tow.id && glfwGetTime() - ai_tow.ask_t > 1.0) {
            ai_tow.ask_t = glfwGetTime();
            ai_tow.id = oo_traffic_tow_call(t, ai_tow.x, ai_tow.y, ai_tow.radius, ai_tow.near_, nullptr);
            if (ai_tow.id) ai_tow.want = false;
        }
        if (!ai_tow.id) return;
        if (ai_tow.start) (void)oo_traffic_tow_start(t, ai_tow.id), ai_tow.start = false;
        ai_tow.state = oo_traffic_tow_state(t, ai_tow.id, ai_tow.v);
        if (!ai_tow.state) ai_tow.id = 0;
    };
    double ai_play_t = 0.0; // the moment of the traffic's clock this picture shows
    constexpr int kAiParts = 33;
    // Something that is with car `c` as the last step left it (a rider, a lamp), taken along to where the car is drawn.
    static const auto ai_car_carry = [](const AiTrafficCar& c, XMFLOAT4X4& m) {
        if (c.drawn.empty() || c.drawn.size() != c.stood.size()) return;
        std::size_t part = 0;
        float best = 1e30f;
        for (std::size_t k = 0; k < c.stood.size(); ++k) {
            const float dx = m._41 - c.stood[k]._41, dy = m._42 - c.stood[k]._42, dz = m._43 - c.stood[k]._43;
            if (const float d = dx * dx + dy * dy + dz * dz; d < best) best = d, part = k;
        }
        const XMMATRIX to = XMMatrixInverse(nullptr, XMLoadFloat4x4(&c.stood[part])) * XMLoadFloat4x4(&c.drawn[part]);
        XMStoreFloat4x4(&m, XMLoadFloat4x4(&m) * to);
    };
    // A mesh of its own movement `k` (0..1) of the way from `a` to `b`: a wheel turns about its hub (traffic_smooth.rs).
    static const auto ai_mesh_between = [](const XMFLOAT4X4& a, const XMFLOAT4X4& b, float k) -> XMMATRIX {
        XMFLOAT4X4 m = b;
        if (k < 1.f) oo_smooth_mesh(&a._11, &b._11, k, &m._11);
        return XMLoadFloat4x4(&m);
    };
    // What a step of the traffic leaves to be drawn, worked out on its thread as the last part of the step: here, mesh by
    // mesh, a handful of articulated buses took 7 to 17 ms of a picture. One is shown while the next one is filled.
    struct AiPose {
        std::uint64_t id = 0;
        std::int32_t meshes = 0;
        bool all = false; // every mesh is in (else only its body: out of the view cars take turns)
        float body[16]{};
        std::vector<float> tail;         // of a train or an articulated bus: x, y, z, dx, dy of each section behind
        std::vector<float> parts;        // its body and each section behind in the world, 16 each
        std::vector<float> m;            // 16 a mesh, in the frame of its part
        std::vector<std::uint8_t> shows; // what oo_traffic_car_mesh_local answers for it
    };
    struct AiPicture {
        std::vector<AiPose> cars;
        std::size_t n = 0;
        std::vector<float> lamps; // oo_traffic_lamps_of: the lamps, the car of each one and where that car was
        std::vector<std::uint64_t> lamps_car;
        std::vector<float> lamps_body;
        std::size_t lamps_n = 0;
    };
    struct AiEye { // the view a picture is for
        float x = 0.f, y = 0.f, z = 0.f, fx = 0.f, fy = 0.f, fz = 0.f;
        std::uint64_t follow = 0;
        std::uint32_t turn = 0;
        // The meshes (wheels, doors) of cars further than `near_m` are worked out anew less and less often, down to every
        // `every`th time (1: all of them always); out of the view and further than `close` not at all. Where the cars are
        // comes with every step all the same (traffic_smooth.rs, mesh_rate).
        float near_m = 100.f;
        std::uint32_t every = 1;
        float close = 40.f;
    };
    // The nearest to (x, y, z) a vehicle comes with all its coaches, and whether any of it lies in the view: by the
    // engine alone the rest of a train, seen from its middle, went on six times a second.
    static const auto ai_near_of = [](const float* front, const std::vector<float>& tail, float x, float y, float z, float fx, float fy, float fz, bool& in_view) -> float {
        float ax = front[0], ay = front[1], az = front[2], best = 1e9f;
        in_view = false;
        const auto look = [&](float px, float py, float pz) {
            const float dx = px - x, dy = py - y, dz = pz - z, d = std::sqrt(dx * dx + dy * dy + dz * dz);
            best = (std::min)(best, d);
            in_view |= d <= 40.f || dx * fx + dy * fy + dz * fz >= 0.42f * d;
        };
        look(ax, ay, az);
        for (std::size_t k = 0; k + 4 < tail.size(); k += 5) {
            look(0.5f * (ax + tail[k]), 0.5f * (ay + tail[k + 1]), 0.5f * (az + tail[k + 2])); // (where two are coupled)
            ax = tail[k], ay = tail[k + 1], az = tail[k + 2];
            look(ax, ay, az);
        }
        return best;
    };
    AiPicture ai_pictures[2];
    int ai_picture = 0;                      // the one shown
    bool ai_picture_due = false;             // the step under way fills the other one
    std::vector<std::size_t> ai_pose_left;   // cars of it still to be moved (indices)
    std::size_t ai_pose_from = 0;            // the car to begin with, so that the last ones have their turn too
    std::unordered_set<std::int64_t> ai_traffic_owners_sent; // (owner << 1 | object) whose lanes went over
    struct AiLanesDue { // (ai_lanes_over)
        std::vector<OoLaneDesc> descs;
        std::vector<float> pts;
        std::vector<float> groups; // (group, density) pairs of every lane's [rule] trafficdensity
        std::size_t owners = 0;
    } ai_lanes_due;
    std::vector<std::shared_ptr<AiLanesDue>> ai_lanes_go; // handed over with the next step of the traffic, on its thread
    std::deque<std::pair<float, float>> ai_feed_soon;     // places whose edited roads go over next, a part a picture
    bool ai_live_all_soon = false;                        // all the roads sent are looked at with the next picture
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
        float park = 15.f, dbl = 4.f, mood = 50.f, calls = 6.f, flats = 1.f;
        float motos = 14.f, bicis = 5.f; // % of the vehicles (mod_two_wheels)
        int near_m = 100, every = 4;     // the cars further away are worked out every so many times (AiEye)
        bool by_horn = true, flashes = true, clears = true; // towards your bus (oo_traffic_set_manners)
        bool sent = false; // the traffic has them
        int stat[7]{0, 0, 0, 0, -1, 0, 0}; // oo_traffic_life
        double stat_t = 0.0;
    } ai_life;
    bool ai_life_spaces_sent = false; // the traffic has the parking spaces (a new one asks for them again)
    std::function<void(double)> ai_life_parking = [](double) {}; // the parking spaces' exchange (mod_parked_cars)
    std::unordered_set<std::int32_t> ai_traffic_light_objs;
    struct AiServiceBus {
        std::uint64_t id = 0;
        std::size_t trip = 0; // index into ai_departures (all bits: its departure is gone from the timetable)
        double born = 0.0;
        bool own_time = false; // put at the start of its route from the list: its stop times count from then
        std::uint64_t key = 0; // its departure (AiDeparture::key)
        double base = 0.0;     // the clock (minutes) its stop times count from
        std::vector<int> owed; // stations of its trip not handed over yet: their tiles are not loaded
        std::uint64_t next = 0; // the departure its tour goes on with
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
    std::atomic<int> ai_ground_asks{0}; // how often a step stood still for the main thread's answer (the log)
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
        // (0.6 m over the lane, objects' faces no higher either: a tram wire 1.4 m over its street carried the cars. The
        //  lane is the highest one 4 to 8 m around, so uphill it is not under the wheel's own)
        if (lane > -1.e8f) over = lane + 0.6f;
        float h = bus_ground(cx, cy, over, 0.f);
        // (nothing near its height, a path laid well under its bridge's deck: as far up as it used to be, not off the bridge)
        if (lane > -1.e8f && h < lane - 1.5f) h = bus_ground(cx, cy, lane + 1.f);
        ai_traffic_ground_table.put(key, AiGroundTable::pack(h, ai_ground_snap.gen, used));
        ai_ground_misses.fetch_add(1, std::memory_order_relaxed);
        ai_ground_miss_us.fetch_add(static_cast<std::uint64_t>(
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - q0).count()),
            std::memory_order_relaxed);
        return h;
    };
    // The traffic's tick on a thread of its own, beside the main thread's editor logic. A cell the table does not hold is
    // asked of the main thread, which answers inside settled() (the editor's lists change between frames, so no other
    // thread may read them). The picture never waits for a tick: join() is for leaving the editor only.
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
        // Whether no tick is under way, without waiting or answering anything.
        bool rest() {
            if (!in_flight) return true;
            {
                std::lock_guard<std::mutex> lk(mu);
                if (busy) return false;
            }
            in_flight = false;
            off_main.store(false);
            return true;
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
    // The people (mod_people): what they need of the main thread before a step, whether they take part in it, and their
    // step, after the traffic's and on its thread. Without them: not called.
    std::function<bool()> people_before;
    std::function<void(OoTraffic*, float)> people_step;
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
        // (a height known from before a [surface] object came or went over it: a car keeps it for the few pictures until
        //  the main thread has it again, instead of all cars standing still for the answer - near the view too: a step
        //  gets an answer or two a picture, and with a street of cells to ask for it took a second, all cars with it)
        if (slot && !hit && !ai_old_way) {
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
        if (!ai_tick.off_main.load()) return ai_ground_query(key, true);
        // (never read: the same street half a metre or a metre beside it does until the main thread has this one)
        if (!ai_old_way)
            for (int r = 1; r <= 2; ++r)
                for (int dy = -r; dy <= r; ++dy)
                    for (int dx = -r; dx <= r; ++dx) {
                        std::uint64_t q = 0;
                        if ((std::max)(std::abs(dx), std::abs(dy)) != r || !ai_traffic_ground_table.find(ai_ground_key(ix + dx, iy + dy), q)) continue;
                        if (ai_ground_valid(AiGroundTable::gen(q), (ix + dx + 0.5f) * kAiGroundCell, (iy + dy + 0.5f) * kAiGroundCell)) return AiGroundTable::height(q);
                    }
        ai_ground_asks.fetch_add(1, std::memory_order_relaxed);
        return ai_tick.ask(key);
    };
    // The same for the people, who never wait for the main thread: a cell nobody has read yet goes to it for the next
    // pictures (false meanwhile). 60 people appearing at once waited a picture each, and the cars with them: half a second.
    std::function<bool(float, float, float&)> ai_ground_known = [&](float gx, float gy, float& h) {
        const int ix = static_cast<int>(std::floor(gx / kAiGroundCell)), iy = static_cast<int>(std::floor(gy / kAiGroundCell));
        const std::int64_t key = ai_ground_key(ix, iy);
        std::uint64_t v = 0;
        const bool found = ai_traffic_ground_table.find(key, v) != nullptr;
        if (found) h = AiGroundTable::height(v);
        if (!found || !ai_ground_valid(AiGroundTable::gen(v), (ix + 0.5f) * kAiGroundCell, (iy + 0.5f) * kAiGroundCell)) {
            std::lock_guard<std::mutex> lk(ai_ground_edge_mu);
            (found ? ai_ground_stale : ai_ground_edge).push_back(key);
        }
        if (found) return true;
        // (meanwhile the same street up to a metre beside it, as for the cars)
        for (int r = 1; r <= 2; ++r)
            for (int dy = -r; dy <= r; ++dy)
                for (int dx = -r; dx <= r; ++dx)
                    if ((std::max)(std::abs(dx), std::abs(dy)) == r && ai_traffic_ground_table.find(ai_ground_key(ix + dx, iy + dy), v)) return h = AiGroundTable::height(v), true;
        return false;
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
            // (the newest first: in the order they came, somebody walking was out of a cell before its turn, and so of every
            //  one after it - they kept their height while the street went down, up to 1.8 m in the air for a minute)
            const std::int64_t key = ai_ground_ahead.back();
            ai_ground_ahead.pop_back();
            const int ix = static_cast<int>(key >> 32), iy = static_cast<std::int32_t>(static_cast<std::uint32_t>(key));
            if (std::uint64_t v = 0; !ai_traffic_ground_table.find(key, v)) (void)ai_ground_query(key, false); // (its own before the ones round it)
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                    std::uint64_t v = 0;
                    const std::int64_t k = ai_ground_key(ix + dx, iy + dy);
                    if (ai_traffic_ground_table.find(k, v) &&
                        ai_ground_valid(AiGroundTable::gen(v), (ix + dx + 0.5f) * kAiGroundCell, (iy + dy + 0.5f) * kAiGroundCell))
                        continue;
                    if (!ai_old_way && spent() > budget_ms) { // (its other cells on the next picture)
                        ai_ground_ahead.push_back(key);
                        return;
                    }
                    (void)ai_ground_query(k, false);
                }
            if (spent() > budget_ms) break;
        }
    };
    // (leaving the editor with a tick under way: it ends before anything it uses goes; and the traffic with its sounds
    //  goes with its map)
    struct AiTickJoin {
        AiTickThread& t;
        OoTraffic*& sim;
        ~AiTickJoin() {
            t.join();
            if (sim) oo_traffic_destroy(sim);
            sim = nullptr;
        }
    } ai_tick_join{ai_tick, ai_traffic};
    // The pointer itself: to set it, and to ask whether there is any traffic at all. Never to be handed to an oo_traffic_
    // function while a tick may be under way (but the sounds' own, see traffic_audio.rs).
    OoTraffic*& ai_sim = ai_traffic;
    // From here on `ai_traffic` is the traffic at rest: null while a tick is under way as well as without any. It used to
    // wait for the tick, on every use: one that read a bus from the disk held the whole editor up, for 14.7 s at worst.
    // Who finds it null tries again with the next picture. Main thread only.
    auto ai_traffic_at_rest = [&]() -> OoTraffic* { return ai_tick.rest() ? ai_sim : nullptr; };
#define ai_traffic (ai_traffic_at_rest())

    bool ai_traffic_night = false;
    // the AI cars' lit lamps (10 floats each), as the last step left them: the coronas and the night lamps of the
    // rest of the frame take them from here - asking the traffic there waited for the whole tick
    std::vector<float> ai_lamps;
    std::size_t ai_lamps_n = 0;
    std::vector<float> ai_lamps_base, ai_lamps_body; // as read, and where the car each one is on was then (x, y, z)
    std::vector<std::uint64_t> ai_lamps_car;         // its id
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
    // Everything drawn of the traffic, two milliseconds of it a call; true once it is all gone.
    auto ai_traffic_release_all = [&]() {
        const auto t0 = std::chrono::steady_clock::now();
        const auto late = [&] { return std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(2000); };
        while (!ai_traffic_cars.empty()) {
            auto& chunks = ai_traffic_cars.begin()->second.chunks;
            while (!chunks.empty()) {
                if (chunks.back() != kNoChunk) renderer.release_chunk_gpu(chunks.back());
                chunks.pop_back();
                if ((chunks.size() & 15u) == 0 && late()) return false;
            }
            ai_traffic_cars.erase(ai_traffic_cars.begin());
        }
        for (auto it = ai_traffic_protos.begin(); it != ai_traffic_protos.end();) {
            auto& all = it->second.all;
            while (!all.empty()) {
                renderer.release_chunk_gpu(all.back());
                all.pop_back();
                if ((all.size() & 15u) == 0 && late()) {
                    return false; // (half gone: nobody uses it before ai_traffic_stop is through)
                }
            }
            // (a model still read on a worker keeps its entry: the job writes into it)
            if (it->second.state == 1) ++it;
            else it = ai_traffic_protos.erase(it);
        }
        return true;
    };
    // A timetable bus to be put on the road by the traffic's thread ahead of its next step (it is read from the disk
    // first: a tenth of a second and more, for an articulated one two of them).
    struct AiTripText { // a whole trip for the bus's script and the people waiting for it
        std::vector<std::int64_t> ids;
        std::vector<double> times; // seconds of the day
        std::string names;         // one a line
    };
    struct AiPutJob {
        bool on = false, done = false; // asked for; tried (not before its vehicle has been read, see kAiPutWait)
        std::uint64_t key = 0;         // its departure (AiDeparture::key)
        bool pick = false, start = false; // the one picked in the list; where its route begins, by its own times
        double base = 0.0;             // the clock (minutes) its stop times count from
        bool by_place = false;         // the second try: its track came out on a replaced lane
        std::vector<std::int64_t> ent; // the track's entries (none: by stations from x, y)
        std::vector<double> stops;
        std::string line, terminus, note;
        std::string file; // a train's .zug (none: one of the map's buses)
        std::vector<int> given, owed; // the trip's stations in `stops`, and those not loaded yet
        AiTripText text;
        double x = 0.0, y = 0.0;
        std::uint64_t id = 0;
    } ai_put_job;
    // The longest step since the last line of the log (AI_STEP), in milliseconds: written on the traffic's thread.
    std::atomic<double> ai_step_ms{0.0};
    // (the step under way reads ai_put_job: leaving the editor, it ends before that goes. ai_tick_join, further up, would
    //  come too late)
    struct AiTickLast {
        AiTickThread& t;
        ~AiTickLast() { t.join(); }
    } ai_tick_last{ai_tick};
    std::deque<std::string> ai_prewarm; // types of the map's lists still to be read ahead of their first car
    std::function<void()> ai_tips_clear = [] {};
    // (asked again with every picture until it is through)
    bool ai_stopping = false;
    auto ai_traffic_stop = [&]() {
        ai_stopping = true;
        // (settled, not rest: the step under way may stand waiting for a ground height, which only settled answers here)
        if (!ai_tick.settled()) return;
        ai_prewarm.clear();
        if (!ai_traffic_release_all()) return;
        if (ai_sim) // (hundreds of vehicles to take apart: not here)
            omsi::JobSystem::global().submit([old = ai_sim]() { oo_traffic_destroy(old); });
        ai_sim = nullptr;
        ai_stopping = false;
        ai_traffic_owners_sent.clear();
        ai_lanes_due = {};
        ai_lanes_go.clear();
        ai_feed_soon.clear();
        ai_live_all_soon = false;
        ai_tow.id = 0, ai_tow.state = 0, ai_tow.end = -1;
        ai_picture_due = false;
        for (auto& p : ai_pictures) p.n = p.lamps_n = 0;
        ai_pose_left.clear();
        oo_smooth_clear(ai_smooth.get());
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
        ai_boxes_snap.clear();
        if (omsi_bus) oo_meet_traffic(omsi_bus->oo, nullptr, 0); // (nobody left to run into)
        ai_put_job = {};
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
        auto files = pr.files;
        // (its textures on three workers, one at a time each: on all cores at once they took the picture's own)
        struct Rest {
            std::atomic<std::size_t> next{0};
            std::atomic<int> left{3};
        };
        omsi::JobSystem::global().submit(
            [part_file, done, holder, assets, files, alive = ai_reading.on, root = cfg.omsi_root, read = read_model_assets]() {
                bool have = false;
                try {
                    if (alive->load())
                        if (const auto doc = omsi::bus::load_bus(std::filesystem::u8path(part_file))) {
                            auto model = omsi::model_cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*doc));
                            if (model && omsi::model_cfg::primary_lod(*model)) {
                                read(*model, root, assets.get());
                                // (and finds the pictures its lamps switch to: looked for as its meshes went up, they
                                //  took 25 ms of one picture)
                                for (const auto& mesh : omsi::model_cfg::primary_lod(*model)->meshes) {
                                    if (mesh.mesh_file.empty()) continue;
                                    const auto o3d_path = model->cfg_path.parent_path() / mesh.mesh_file;
                                    if (const auto [at, first] = files->try_emplace(mesh.mesh_file); first)
                                        at->second = o3d::load_mapped_shared(o3d_path);
                                    // (its bytes off the disk here: a mapped file is read when it is first looked at,
                                    //  and that was the picture putting it on the GPU - 0.3 s once, on a busy disk)
                                    if (const auto& held = files->at(mesh.mesh_file)) {
                                        const auto bytes = held->bytes();
                                        std::uint8_t sum = 0;
                                        for (std::size_t at_b = 0; at_b < bytes.size(); at_b += 4096) sum ^= bytes[at_b];
                                        static std::atomic<std::uint8_t> s_read{0};
                                        s_read.store(sum, std::memory_order_relaxed); // (so that it is not left out)
                                    }
                                    for (const auto& m : mesh.materials)
                                        for (const auto* map : {&m.item_nightmap_texture, &m.item_lightmap_texture})
                                            if (m.is_matl_change && *map && !(*map)->empty())
                                                (void)gfx::dx12::resolve_texture_path(o3d_path, **map, root);
                                }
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
        std::vector<std::pair<float, std::string>> found, listed;
        std::string line;
        int at = -1; // lines into an [aigroup_2]; -1 outside
        bool use = false, first = true;
        // OMSI 1's list: every vehicle, and groups that name them by their places in it. Those in no group drive.
        int list_at = -1, group_at = -1, group_n = 0;
        std::unordered_set<std::string> grouped;
        const auto add = [&](std::vector<std::pair<float, std::string>>& to, const std::string& file, float weight) {
            const auto u8 = (cfg.omsi_root / std::filesystem::u8path(file)).u8string();
            to.emplace_back(weight, std::string(u8.begin(), u8.end()));
        };
        while (std::getline(f, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
            const std::string l = low(line);
            if (!l.empty() && l[0] == '[') {
                at = l == "[aigroup_2]" ? 0 : -1;
                list_at = l == "[ailist]" ? 0 : -1;
                group_at = l == "[aigroup]" ? 0 : -1;
                continue;
            }
            if (list_at >= 0 && ++list_at > 3) { // (after a line nobody reads, the default group and the count)
                const bool plain = std::none_of(line.begin(), line.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
                if (plain) add(listed, line, 10.f);
                else listed.emplace_back(0.f, std::string{}); // (keeps its place)
            }
            if (group_at >= 0) {
                ++group_at;
                if (group_at == 2) group_n = std::atoi(l.c_str());
                else if (group_at > 2 && group_at <= 2 + group_n)
                    if (const int k = std::atoi(l.c_str()); k >= 0 && static_cast<std::size_t>(k) < listed.size())
                        grouped.insert(low(listed[static_cast<std::size_t>(k)].second));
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
            add(found, line.substr(0, tab), weight);
        }
        if (found.empty())
            for (auto& e : listed) {
                const std::string l = low(e.second);
                if (l.size() < 5 || (l.substr(l.size() - 4) != ".bus" && l.substr(l.size() - 4) != ".ovh")) continue;
                if (grouped.insert(l).second) found.push_back(std::move(e)); // (once each)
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
                const auto held = pr.files->find(mesh.mesh_file);
                const auto mapped = held != pr.files->end() ? held->second : o3d::load_mapped_shared(o3d_path);
                // (a mesh without a material is a bone or a lamp's place: OMSI draws none of it, here it went as white
                //  boxes along the road. Its file is noted with nothing to draw: no car misses it)
                if (mapped && mapped->valid() && mapped->mesh().material_count == 0) {
                    if (as != pr.assets->meshes.end()) (void)pr.by_file[as->second.canon];
                    continue;
                }
                if (!mapped || !mapped->valid() || !renderer.append_o3d(*mapped, &mesh)) continue;
                const std::size_t chunk = renderer.chunk_count() - 1;
                renderer.set_chunk_visible(chunk, false);
                // (one-sided, depth-written alpha 2 in file order, as Omsi.exe draws a vehicle: CULLMODE stays
                //  CCW for meshes, ZWRITEENABLE = !noZwrite - see model_cfg_loader apply_omsi_material_state)
                std::string real = as != pr.assets->meshes.end() ? as->second.canon : std::string{};
                if (real.empty()) { // (as it is written: asking the disk is not for here)
                    const auto lex = o3d_path.lexically_normal().u8string();
                    real = ai_traffic_lower(std::string(lex.begin(), lex.end()));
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
                for (const auto& m : mesh.materials) {
                    for (const auto& n : {m.use_script_texture, m.script_transmap})
                        if (n && *n >= 0) {
                            auto& p = pr.pictures[chunk];
                            if (std::find(p.begin(), p.end(), *n) == p.end()) p.push_back(*n);
                        }
                    if (m.freetex_label && !m.freetex_label->empty() && !m.is_matl_change)
                        pr.free_tex[chunk].emplace_back(m.texture_key, *m.freetex_label);
                }
                if (auto mc = vehicle_matl_changes(mesh, o3d_path); !mc.empty()) pr.changes.emplace(chunk, std::move(mc));
            }
            if (lod && pr.next_mesh < lod->meshes.size()) continue; // (waits for a texture: the next type meanwhile)
            // (one would show white; not waited for without end)
            if (!ai_old_way && renderer.chunk_textures_late(pr.all) && ++pr.budget_wait < 600) continue;
            pr.state = 3;
            pr.ok = !pr.all.empty();
            pr.files->clear();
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
    // road). A gap gets a short lane across it; at a real dead end cars leave the map.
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
    int ai_bridge_gaps = 0;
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
        ai_bridge_gaps = 0;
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
            if (OoTraffic* const sim = ai_traffic) (void)oo_traffic_retire_owner(sim, b.id, b.source);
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
            const AiTip *gap = nullptr, *over = nullptr, *turn = nullptr;
            float gap_s = 1e9f, over_s = 1e9f, turn_s = 1e9f;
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
                        }
                        // (never round into the lane that comes back: where a street ends cars leave the map, as in Omsi.exe)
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
            const AiTip* tos[2] = {gap ? gap : over ? over : turn, cross && over && turn ? turn : nullptr};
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
            if (!gap && to != over) d.speed_limit_kmh = 25.f;
            const float dist = std::hypot(to->x - e.x, to->y - e.y), pull = dist * (to == turn ? 1.2f : 1.f);
            for (int k = 0; k <= 10; ++k) {
                const float t = static_cast<float>(k) * 0.1f, t2 = t * t, t3 = t2 * t;
                const float a = 2.f * t3 - 3.f * t2 + 1.f, b = t3 - 2.f * t2 + t, c = 3.f * t2 - 2.f * t3, g = t3 - t2;
                ai_lanes_due.pts.insert(ai_lanes_due.pts.end(), {a * e.x + b * pull * e.hx + c * to->x + g * pull * to->hx,
                                                                a * e.y + b * pull * e.hy + c * to->y + g * pull * to->hy, e.z + (to->z - e.z) * t});
            }
            ai_lanes_due.descs.push_back(d);
            ai_bridges.push_back({d.id, e.ok, to->ok, d.source});
            ++ai_bridge_gaps;
            ++made;
            }
        }
        if (made == 0) return false;
        ai_lanes_due.owners += static_cast<std::size_t>(made);
        log::info("ai traffic: " + std::to_string(made) + " open lane ends closed (" + std::to_string(ai_bridge_gaps) + " gaps and crossings in all)");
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
        // (the first ones too: the first crossings of Hamburg Linie 20 took 55 ms of one picture)
        if (!ai_lanes_due.descs.empty()) {
            if (ai_old_way) ai_lanes_add(ai_traffic, ai_lanes_due, x, y);
            else ai_lanes_go.push_back(std::make_shared<AiLanesDue>(std::move(ai_lanes_due)));
        }
        ai_lanes_due = {};
    };
#include "mod_two_wheels.inc.cpp"
#include "mod_own_cars.inc.cpp"
    auto ai_traffic_feed = [&](float x, float y, std::size_t most = ~std::size_t{0}) -> bool {
        AiNet keep = std::move(ai_net);
        ai_build_quiet = true;
        ai_build_skip = &ai_traffic_owners_sent;
        ai_build_most = most == kAiFeedAll ? 0 : 600;
        ai_build_walks = true;
        ai_build(x, y);
        ai_build_walks = false;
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
        // the crossings' light programs, each asked for once: its index, -1 none, -2 its .sco is still being read. A
        // crossing whose program is not there yet goes over with a later call
        std::unordered_map<std::int32_t, std::int32_t> lights;
        const auto light_of = [&](std::int32_t obj) {
            const auto [at, fresh] = lights.try_emplace(obj, -1);
            if (!fresh) return at->second;
            if (const auto it = edit_obj_by_id.find(obj); it != edit_obj_by_id.end() && it->second) {
                const auto u8 = it->second->sco_path.u8string();
                at->second = oo_traffic_light_program(ai_traffic, obj, std::string(u8.begin(), u8.end()).c_str());
            }
            return at->second;
        };
        std::unordered_set<std::int64_t> unread;
        for (const auto& ap : around.paths)
            if (ap.light_obj >= 0 && ap.light_idx >= 0 && light_of(ap.light_obj) == -2)
                unread.insert((static_cast<std::int64_t>(ap.owner) << 1) | (ap.from_object ? 1 : 0));
        std::unordered_set<std::int64_t> owners_now;
        for (const auto& ap : around.paths) {
            const std::int64_t ok = (static_cast<std::int64_t>(ap.owner) << 1) | (ap.from_object ? 1 : 0);
            if (ai_traffic_owners_sent.count(ok)) continue;
            if (!unread.empty() && unread.count(ok)) {
                more = true;
                continue;
            }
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
                if (c == was) return; // (the height at its first point will do: uphill the next cell's is over it)
                was = c;
                const auto [it, fresh] = ai_lane_top.try_emplace(c, z);
                if (!fresh) it->second = (std::max)(it->second, z);
            };
            // (no pavement: a footbridge would lift the cars under it)
            for (std::size_t k = 0; !ap.walk && !ap.rail && k + 1 < ap.pts.size(); ++k) { // (a straight may have its two ends only)
                const auto &a = ap.pts[k], &b = ap.pts[k + 1];
                const int n = (std::max)(1, static_cast<int>(std::ceil(std::hypot(b[0] - a[0], b[1] - a[1]) / kAiLaneCell)));
                for (int s = 0; s <= n; ++s) {
                    const float t = static_cast<float>(s) / static_cast<float>(n);
                    lane_at(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t);
                }
            }
            was = kAiNoCell; // (its end too: after it there may be no next cell)
            if (!ap.walk && !ap.rail) lane_at(ap.pts.back()[0], ap.pts.back()[1], ap.pts.back()[2]);
            OoLaneDesc d{};
            d.kind = ap.walk ? 1 : ap.rail ? 2 : 0;
            d.width = ap.width;
            d.turn = ap.turn;
            d.offset = ap.offset;
            // ([crossingproblem] not passed on: it makes the meeting place both whole lanes - a car waited until
            //  the other had driven its whole path, as Omsi.exe stalls with it; the geometric meeting place decides)
            d.crossing_problem = 0;
            d.speed_limit_kmh = ap.speed_limit;
            d.density = ap.rail ? 0.f : 1.f; // (trains come by the timetable alone)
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
            if (ap.light_obj >= 0 && ap.light_idx >= 0 && light_of(ap.light_obj) >= 0) {
                ai_traffic_light_objs.insert(ap.light_obj);
                d.light_object = ap.light_obj;
                d.light_index = ap.light_idx;
            }
            d.group_first = static_cast<std::int32_t>(g0);
            d.n_groups = static_cast<std::int32_t>(groups.size() / 2 - g0);
            for (const bool rev : {false, true}) {
                if (ap.walk ? rev : (ap.dir == 0 && rev) || (ap.dir == 1 && !rev)) continue; // (people walk a pavement both ways)
                OoLaneDesc e = d;
                e.reversed = rev ? 1 : 0;
                e.n_points = static_cast<std::int32_t>(ap.pts.size());
                if (!rev)
                    for (const auto& q : ap.pts) pts.insert(pts.end(), {q[0], q[1], q[2]});
                else
                    for (auto it = ap.pts.rbegin(); it != ap.pts.rend(); ++it) pts.insert(pts.end(), {(*it)[0], (*it)[1], (*it)[2]});
                descs.push_back(e);
                if (ap.walk || ap.rail) continue;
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
        if (!ai_lanes_due.descs.empty() || !ai_lanes_go.empty()) return; // (roads counted as sent whose lanes are still to go over: in a moment)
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
        // their lanes again (and those of anything new around), with the next pictures, where they are first
        std::unordered_set<std::int64_t> cells;
        constexpr float kCell = 250.f;
        for (const auto& [x, y] : where) {
            const std::int64_t cell = (static_cast<std::int64_t>(std::floor(x / kCell)) << 32) ^
                                      static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(y / kCell)));
            if (!cells.insert(cell).second || cells.size() > 4) continue;
            ai_feed_soon.emplace_back((std::floor(x / kCell) + 0.5f) * kCell, (std::floor(y / kCell) + 0.5f) * kCell);
        }
        while (ai_feed_soon.size() > 12) ai_feed_soon.pop_front(); // (the ring has them)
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
    // All of it is good for one state of the timetable (TimeTableMan::generation): the indices of another map's, kept
    // over its reload, took the editor down on X10 Berlin. See ai_timetable_sync.
    struct AiTripTimes { // a trip by one of its profiles, shared by all its departures
        std::vector<float> times;       // minutes from departure, per station
        std::vector<int> station_entry; // track entry index per station (-1 unknown)
    };
    struct AiDeparture {
        std::size_t trip = 0; // see ai_departure_trip
        int profile = 0;
        double dep_min = 0.0, dur_min = 0.0;
        std::uint64_t key = 0; // trip, profile and time: the same one again in a list made anew
        std::shared_ptr<const AiTripTimes> at;
        std::uint64_t next = 0; // the key of the next one of its tour, 0 none
        std::string train; // the .zug it runs with, where its group is one of trains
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
    std::uint64_t ai_pick_key = 0; // (AiDeparture::key)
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
    std::unordered_set<std::uint64_t> ai_departures_done;        // (keys) served already (not again until the clock is moved)
    std::unordered_map<std::uint64_t, double> ai_departures_retry; // (keys) could not be put: not again before then
    std::uint64_t ai_tt_gen = 0; // the TimeTableMan::generation the departures are of
    std::size_t ai_service_di = 0; // how far the pass over the departures has come
    std::uint64_t ai_pending_key = 0; // the picked one while the list is made anew
    bool ai_pending_key_drive = false;
    struct AiTimetableBuild {
        int stage = 0; // 0 the trips by name, 1 the departures, 2 each line's by time of day
        std::size_t i = 0, line = 0, tour = 0, entry = 0;
        std::unordered_map<std::string, std::size_t> by_name;
        std::unordered_map<std::string, std::vector<std::string>> trains; // the map's groups of trains, by name
        std::unordered_map<std::uint64_t, std::shared_ptr<const AiTripTimes>> times; // trip << 16 | profile
        std::unordered_map<std::string, std::size_t> group_of;
        std::unordered_set<std::string> open; // lines unfolded in the window before
        std::vector<AiDeparture> deps;
        std::vector<AiLineGroup> groups;
        std::size_t before = static_cast<std::size_t>(-1); // the departure before, of the same tour
    } ai_tt_build;
    const auto ai_departure_find = [&](std::uint64_t key) {
        for (std::size_t i = 0; key != 0 && i < ai_departures.size(); ++i)
            if (ai_departures[i].key == key) return i;
        return static_cast<std::size_t>(-1);
    };
    // The trip of departure `di`, null when the timetable is not the one the list was made of (or was cut short since).
    const auto ai_departure_trip = [&](std::size_t di) -> const omsi::tt::Trip* {
        const auto& tm = omsi::tt::global_tt_man();
        if (di >= ai_departures.size() || ai_tt_gen != tm.generation || !ai_departures[di].at) return nullptr;
        const std::size_t t = ai_departures[di].trip;
        return t < tm.data.trips.size() ? &tm.data.trips[t] : nullptr;
    };
    // The departures with everything that holds an index of theirs. The buses on the road drive on.
    const auto ai_timetable_forget = [&]() {
        constexpr std::size_t kNone = static_cast<std::size_t>(-1);
        const std::size_t pend = ai_pending_follow != kNone ? ai_pending_follow : ai_pending_drive;
        if (pend < ai_departures.size()) {
            ai_pending_key = ai_departures[pend].key;
            ai_pending_key_drive = ai_pending_drive != kNone;
        }
        ai_pending_follow = ai_pending_drive = kNone;
        for (auto& b : ai_service_buses) b.trip = kNone;
        std::unordered_set<std::string> open = std::move(ai_tt_build.open);
        for (const auto& g : ai_line_groups)
            if (g.open) open.insert(g.line);
        ai_tt_build = {};
        ai_tt_build.open = std::move(open);
        ai_departures.clear();
        ai_line_groups.clear();
        ai_departures_built = false;
        ai_buses_running = 0;
        ai_service_di = 0;
    };
    // The departures follow the timetable: it changed (a map read in, an edit, undo), and they are made anew, `budget_ms`
    // of it a picture (the 16000 of Hamburg at once stood for 56 ms). True once they are those of the timetable as it is.
    const auto ai_timetable_sync = [&](double budget_ms) -> bool {
        auto& tm = omsi::tt::global_tt_man();
        if (!ai_departures_built && !tm.ensure_loaded(cfg.global.root) && ai_tt_gen == tm.generation) return false; // (read on a worker)
        if (ai_tt_gen != tm.generation) {
            ai_timetable_forget();
            ai_tt_gen = tm.generation;
        }
        if (ai_departures_built) return true;
        if (!tm.loaded || tm.loaded_root != cfg.global.root) return false;
        const auto t0 = std::chrono::steady_clock::now();
        const auto late = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > budget_ms; };
        const auto lower = [](std::string s) {
            for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        auto& b = ai_tt_build;
        unsigned n = 0;
        if (b.stage == 0) {
            if (b.i == 0) { // [aigroup_2]: its name, a depot, and its .zug files
                b.trains.clear();
                std::ifstream f(cfg.global.root / "ailists.cfg", std::ios::binary);
                std::string l, group;
                int at = -1;
                while (std::getline(f, l)) {
                    while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
                    if (!l.empty() && l[0] == '[') {
                        at = lower(l) == "[aigroup_2]" ? 0 : -1;
                        continue;
                    }
                    if (at < 0) continue;
                    if (++at == 1) group = lower(l);
                    const std::string file = l.substr(0, l.find('\t'));
                    if (file.size() > 4 && lower(file.substr(file.size() - 4)) == ".zug") b.trains[group].push_back(file);
                }
            }
            for (; b.i < tm.data.trips.size(); ++b.i) {
                if ((++n & 31u) == 0 && late()) return false;
                b.by_name.emplace(lower(tm.data.trips[b.i].name), b.i);
            }
            b.stage = 1;
        }
        if (b.stage == 1) {
            const auto& lines = tm.data.lines;
            for (; b.line < lines.size(); ++b.line, b.tour = 0)
                for (; b.tour < lines[b.line].tours.size(); ++b.tour, b.entry = 0)
                    for (; b.entry < lines[b.line].tours[b.tour].trips.size(); ++b.entry) {
                        if ((++n & 31u) == 0 && late()) return false;
                        if (b.entry == 0) b.before = static_cast<std::size_t>(-1);
                        const auto& tt = lines[b.line].tours[b.tour].trips[b.entry];
                        const auto it = b.by_name.find(lower(tt.trip_name));
                        if (it == b.by_name.end() || it->second >= tm.data.trips.size()) continue;
                        const auto& tr = tm.data.trips[it->second];
                        auto& at = b.times[(static_cast<std::uint64_t>(it->second) << 16) | static_cast<std::uint16_t>(tt.profile_index)];
                        if (!at) {
                            auto made = std::make_shared<AiTripTimes>();
                            made->times = tm.station_times(static_cast<int>(it->second), tt.profile_index);
                            for (const auto& stn : tr.stations) made->station_entry.push_back(stn.typ2 ? -1 : stn.track_entry_index);
                            // (a train that only runs through: from one end of its track to the other)
                            if (made->times.empty() && tr.stations.empty() && !tr.track_name.empty() && !tr.profiles.empty() &&
                                b.trains.count(lower(lines[b.line].tours[b.tour].depot_name)))
                                made->times = {0.f, (std::max)(0.5f, static_cast<float>(tr.profiles[(std::min)(tr.profiles.size() - 1, static_cast<std::size_t>((std::max)(0, static_cast<int>(tt.profile_index))))].minutes))};
                            at = std::move(made);
                        }
                        if (at->times.empty()) continue;
                        AiDeparture d;
                        d.trip = it->second;
                        d.profile = tt.profile_index;
                        d.dep_min = tt.departure_minutes;
                        d.dur_min = at->times.back();
                        // (one station: its times span nothing, and it was never under way - Grundorf's regional train)
                        if (tr.stations.size() == 1 && !tr.track_name.empty() && !tr.profiles.empty())
                            d.dur_min = (std::max)({d.dur_min, 0.5, static_cast<double>(tr.profiles[(std::min)(tr.profiles.size() - 1, static_cast<std::size_t>((std::max)(0, static_cast<int>(tt.profile_index))))].minutes)});
                        d.at = at;
                        std::uint64_t h = 1469598103934665603ull;
                        for (const char c : it->first) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
                        h = (h ^ static_cast<std::uint32_t>(d.profile)) * 1099511628211ull;
                        h = (h ^ static_cast<std::uint64_t>(std::llround(d.dep_min * 60.0))) * 1099511628211ull;
                        d.key = h != 0 ? h : 1;
                        if (const auto g = b.trains.find(lower(lines[b.line].tours[b.tour].depot_name)); g != b.trains.end())
                            d.train = g->second[static_cast<std::size_t>(h >> 7) % g->second.size()];
                        const auto [git, fresh] = b.group_of.try_emplace(tr.line, b.groups.size());
                        if (fresh) {
                            b.groups.emplace_back();
                            b.groups.back().line = tr.line;
                            b.groups.back().open = b.open.count(tr.line) != 0;
                        }
                        b.groups[git->second].deps.push_back(b.deps.size());
                        if (b.before < b.deps.size()) b.deps[b.before].next = d.key;
                        b.before = b.deps.size();
                        b.deps.push_back(std::move(d));
                    }
            b.stage = 2;
            b.i = 0;
        }
        // by line for the list: the lines in natural order (9 before 84 before 84A), each one's departures by time of day
        for (; b.i < b.groups.size(); ++b.i) {
            if (late()) return false;
            auto& deps = b.groups[b.i].deps;
            std::stable_sort(deps.begin(), deps.end(), [&](std::size_t x, std::size_t y) {
                return std::fmod(b.deps[x].dep_min, 1440.0) < std::fmod(b.deps[y].dep_min, 1440.0);
            });
        }
        std::sort(b.groups.begin(), b.groups.end(), [](const AiLineGroup& a, const AiLineGroup& b) {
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
        ai_departures = std::move(b.deps);
        ai_line_groups = std::move(b.groups);
        ai_tt_build = {};
        ai_departures_built = true;
        // what held one of the old list's finds it again
        for (auto& bus : ai_service_buses) bus.trip = ai_departure_find(bus.key);
        if (ai_pending_key != 0) {
            (ai_pending_key_drive ? ai_pending_drive : ai_pending_follow) = ai_departure_find(ai_pending_key);
            ai_pending_key = 0;
        }
        log::info("ai traffic: timetable " + std::to_string(ai_departures.size()) + " departures in " + std::to_string(tm.data.lines.size()) +
                  " lines, " + omsi::path_text(tm.loaded_root.filename()) + " (state " + std::to_string(ai_tt_gen) + ")");
        return true;
    };
    // the platform side of a stop object for openOMSI (its 6th [busstop] string, as OMSI reads it), once per object (and
    // again to a traffic made anew)
    std::unordered_set<std::int32_t> ai_stop_sides_sent;
    auto ai_stop_side = [&](std::int32_t id) {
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
        // (its height is nobody's concern here: the .sco was read for it)
        out = {it->second->position.x, it->second->position.y, it->second->position.z};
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
            if (!ai_traffic_feed(along[ai_pending_fed][0], along[ai_pending_fed][1], std::size_t{40})) ++ai_pending_fed;
            ai_pending_try_t = -100.0; // (on with it next frame)
        }
        return ai_pending_fed >= along.size();
    };
    const auto ai_station_time = [](const AiTripTimes& at, double base_min, std::size_t q) { // (seconds of the day)
        return std::fmod((base_min + (at.times.empty() ? 0.0 : at.times[(std::min)(q, at.times.size() - 1)])) * 60.0, 86400.0);
    };
    auto ai_station_name = [&](const omsi::tt::TripStation& s) -> std::string {
        if (!s.name.empty()) return s.name;
        for (const auto& e : omsi::tt::global_tt_man().data.busstops)
            if (e.object_id == s.object_id) return e.name;
        ensure_edit_obj_index();
        const auto it = edit_obj_by_id.find(s.object_id);
        return it != edit_obj_by_id.end() && it->second && !it->second->strings.empty() ? it->second->strings[0] : std::string{};
    };
    auto ai_trip_text = [&](const omsi::tt::Trip& tr, const AiTripTimes& at, double base_min, AiTripText& out) {
        out = {};
        for (std::size_t q = 0; q < tr.stations.size(); ++q) {
            out.ids.push_back(tr.stations[q].object_id);
            out.times.push_back(ai_station_time(at, base_min, q));
            out.names += (q ? "\n" : "") + ai_station_name(tr.stations[q]);
        }
    };
    struct AiPutCount {
        int run = 0, track = 0, loaded = 0, close = 0;
    };
    // Departure `di` on the road, `rel` minutes into its trip. pick: the one chosen in the list - the camera goes to
    // it, its lanes go over first, and why it has to wait is told. at_start: where its route begins, its stop times
    // counted from now. kAiPutQueued: ai_put_job holds it, the traffic's thread puts it down; 0: not to be put (yet).
    // (kAiPutWait, from the traffic: its vehicle is being read on another thread, asked again with the next step)
    static constexpr std::uint64_t kAiPutQueued = ~std::uint64_t{0}, kAiPutWait = ~std::uint64_t{0};
    auto ai_put_departure = [&](std::size_t di, double rel, bool pick, bool at_start, double clock_min, float ex, float ey,
                                double now, AiPutCount& cnt) -> std::uint64_t {
        auto& tm = omsi::tt::global_tt_man();
        const omsi::tt::Trip* const trip = ai_departure_trip(di);
        if (!trip || ai_put_job.on) return 0; // (the list is being made anew; one at a time)
        const auto& d = ai_departures[di];
        const auto& tr = *trip;
        const auto& times = d.at->times;
        const auto& station_entry = d.at->station_entry;
        const bool resume = pick && ai_resume.on; // (to where it was a moment ago)
        const double base_min = !at_start ? d.dep_min : resume ? ai_resume.base : clock_min; // its stop times count from here
        const float near_m = 420.f;
        std::size_t k = 0; // the station it left last
        if (!at_start)
            while (k + 1 < times.size() && times[k + 1] <= rel) ++k;
        else if (resume)
            for (const double el = std::fmod(clock_min - base_min + 1440.0, 1440.0); k + 1 < times.size() && times[k + 1] <= el;) ++k;
        // the stations still ahead, at their times (seconds of the day)
        std::vector<double> stops;
        std::vector<std::array<float, 2>> stop_at;
        std::vector<int> given, owed;
        bool from_first = false; // (the trip's only station is still to come)
        auto stops_ahead = [&](bool skip_missing) {
            for (std::size_t q = from_first ? 0 : k + 1; q < tr.stations.size(); ++q) {
                const std::int32_t sid = tr.stations[q].object_id;
                std::array<float, 3> sp{};
                if (!ai_stop_pos(sid, sp)) {
                    owed.push_back(static_cast<int>(q));
                    if (skip_missing) continue;
                    while (++q < tr.stations.size()) owed.push_back(static_cast<int>(q));
                    break; // (the rest is not loaded yet)
                }
                given.push_back(static_cast<int>(q));
                ai_stop_side(sid);
                stops.insert(stops.end(), {static_cast<double>(sp[0]), static_cast<double>(sp[1]), static_cast<double>(sid), ai_station_time(*d.at, base_min, q)});
                stop_at.push_back({sp[0], sp[1]});
            }
        };
        const auto queue = [&](std::vector<std::int64_t> ent, float x, float y, std::string note) {
            ai_put_job = {};
            ai_put_job.on = true;
            ai_put_job.key = d.key;
            ai_put_job.pick = pick;
            ai_put_job.start = pick && at_start;
            ai_put_job.base = base_min;
            ai_put_job.ent = std::move(ent);
            ai_put_job.stops = std::move(stops);
            ai_put_job.given = std::move(given);
            ai_put_job.owed = std::move(owed);
            ai_trip_text(tr, *d.at, base_min, ai_put_job.text);
            ai_put_job.line = tr.line;
            ai_put_job.file = d.train;
            ai_put_job.terminus = tr.terminus;
            ai_put_job.x = x;
            ai_put_job.y = y;
            ai_put_job.note = std::move(note);
            return kAiPutQueued;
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
            if (k + 1 >= tr.stations.size() || k + 1 >= times.size()) return 0;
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
            const double span = (std::max)(0.01f, times[k + 1] - times[k]);
            const float f = static_cast<float>(at_start ? 0.0 : std::clamp((rel - times[k]) / span, 0.0, 1.0));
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
            const std::size_t n_stops = stops.size() / 4;
            return queue({}, here[0], here[1],
                         "timetable bus '" + tr.name + "' (line " + tr.line + ", stations only) " + std::to_string(static_cast<int>(rel)) +
                             " min under way, " + std::to_string(static_cast<int>(std::hypot(here[0] - ex, here[1] - ey))) +
                             " m from the view, " + std::to_string(n_stops) + " stops ahead");
        }
        const auto& entries = tm.data.tracks[static_cast<std::size_t>(tk)].entries;
        if (entries.size() < 2) return 0;
        ++cnt.track;
        // where it is now: between the station it left and the next, by the share of that stretch's time
        int e0 = k < station_entry.size() ? station_entry[k] : -1;
        int e1 = k + 1 < station_entry.size() ? station_entry[k + 1] : -1;
        if (e0 < 0) e0 = 0;
        if (e1 < e0) e1 = static_cast<int>(entries.size()) - 1;
        const bool lone = tr.stations.size() == 1; // (from one end of its track to the other, by way of its station)
        if (lone) e0 = 0, e1 = static_cast<int>(entries.size()) - 1;
        const double span = lone ? (std::max)(0.5, d.dur_min) : k + 1 < times.size() ? (std::max)(0.01f, times[k + 1] - times[k]) : 1.0;
        const double f = at_start || k >= times.size() ? 0.0 : std::clamp((rel - times[k]) / span, 0.0, 1.0);
        std::size_t ke = (std::min)(entries.size() - 1, static_cast<std::size_t>(e0 + (e1 - e0) * f));
        if (pick) ke = (std::min)(entries.size() - 1, ke + static_cast<std::size_t>(ai_pending_skip));
        // the picked bus: which of its route's owners are loaded, and where (asked for many entries at a time)
        if (pick) {
            ensure_edit_obj_index();
            ai_spl_index_ready();
        }
        auto owner_at = [&](std::int32_t oid) -> std::optional<std::array<float, 2>> {
            if (const auto* s = ai_spl_find(oid)) return std::array<float, 2>{s->position.x, s->position.y};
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
                while (k + 1 < station_entry.size() && k + 1 < tr.stations.size() && station_entry[k + 1] >= 0 &&
                       station_entry[k + 1] <= static_cast<int>(ke)) ++k;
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
        from_first = lone && !station_entry.empty() && station_entry[0] >= static_cast<int>(ke);
        stops_ahead(true);
        const std::size_t n_stops = stops.size() / 4;
        return queue(std::move(ent), pts[0][0], pts[0][1],
                     "timetable bus '" + tr.name + "' (line " + tr.line + ") dep " + std::to_string(static_cast<int>(d.dep_min / 60)) + ":" +
                         std::to_string(static_cast<int>(std::fmod(d.dep_min, 60.0))) + ", " + std::to_string(static_cast<int>(rel)) +
                         " min under way, at entry " + std::to_string(ke) + "/" + std::to_string(entries.size()) + ", " +
                         std::to_string(static_cast<int>(std::hypot(pts[0][0] - ex, pts[0][1] - ey))) + " m from the view, " +
                         std::to_string(n_stops) + " stops ahead");
    };
    // ai_put_job once the traffic's thread has tried it: true when it is over (its car's id in `id`, 0: not placed)
    auto ai_put_over = [&](std::uint64_t& id) -> bool {
        auto& j = ai_put_job;
        if (!j.on || !j.done) return false;
        if (j.id != 0 && ai_bus_on_retired_lane(j.id)) {
            j.id = 0;
            if (!j.by_place && !j.ent.empty() && !j.stops.empty()) {
                // (its track came out on a replaced lane: by where it is instead, from station to station over the lanes in
                //  use. One of the timetable's own only as far as it is seen: the way through all of a line's stops took
                //  0.1-0.2 s to look for)
                j.by_place = true;
                j.ent.clear();
                if (!j.pick && j.given.size() > 16) { // (the others with the way on, see mod_ai_buses)
                    j.stops.resize(std::size_t{16} * 4);
                    j.owed.insert(j.owed.end(), j.given.begin() + 16, j.given.end());
                    std::sort(j.owed.begin(), j.owed.end());
                    j.given.resize(16);
                }
                j.note += ", by position";
                j.done = false;
                return false;
            }
        }
        j.on = false;
        id = j.id;
        if (id != 0) log::info("ai traffic: " + j.note);
        return true;
    };
    // On through the departures for the next one to put on the road, a millisecond of it a picture.
    AiPutCount ai_service_cnt, ai_service_told;
    auto ai_service_pass = [&](float ex, float ey, double now, int cap) {
        // (a bus picked in the list comes first: the others not in its way, nor in its time)
        constexpr std::size_t kNone = static_cast<std::size_t>(-1);
        if (ai_pending_follow != kNone || ai_pending_drive != kNone || ai_put_job.on || ai_service_di >= ai_departures.size() ||
            static_cast<int>(ai_service_buses.size()) >= cap)
            return;
        const double clock_min = static_cast<double>(panel.imgui_state().sim_hour) * 60.0;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t looked = 0; ai_service_di < ai_departures.size(); ++looked) {
            if ((looked & 15u) == 15u && std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(1000)) return;
            const std::size_t di = ai_service_di++;
            const auto& d = ai_departures[di];
            const double rel = ai_departure_rel(d, clock_min);
            if (rel >= d.dur_min) continue; // not under way now
            ++ai_service_cnt.run;
            if (ai_departures_done.count(d.key) != 0 ||
                std::any_of(ai_service_buses.begin(), ai_service_buses.end(), [&](const AiServiceBus& b) {
                    return b.key == d.key || (b.next == d.key && rel < 10.0); // (its tour's bus is on its way to it)
                }))
                continue;
            if (const auto r = ai_departures_retry.find(d.key); r != ai_departures_retry.end()) {
                if (now < r->second) continue;
                ai_departures_retry.erase(r);
            }
            if (ai_put_departure(di, rel, false, false, clock_min, ex, ey, now, ai_service_cnt) == kAiPutQueued) return; // (one at a time)
        }
        ai_service_told = ai_service_cnt;
    };
#include "mod_ai_buses.inc.cpp"
    auto ai_service_frame = [&](float ex, float ey, double now) {
        static const int env_n = [] {
            const char* e = std::getenv("OMSI_AI_SERVICE");
            return e && *e ? std::atoi(e) : -1;
        }();
        const int cap = env_n >= 0 ? env_n : 16;
        if (cap <= 0) return;
        if (!ai_put_job.pick) {
            if (std::uint64_t id = 0; ai_put_over(id)) {
                if (id != 0) {
                    ai_service_buses.push_back({id, ai_departure_find(ai_put_job.key), now, false, ai_put_job.key, ai_put_job.base, ai_put_job.owed});
                    ai_service_t = (std::min)(ai_service_t, now - 1.6); // (the next one soon)
                } else {
                    ai_departures_retry[ai_put_job.key] = now + 15.0;
                }
            }
        }
        if (!ai_timetable_sync(1.5)) return;
        ai_buses_view(now);
        if (now - ai_service_t < 2.0) {
            ai_service_pass(ex, ey, now, cap);
            return;
        }
        const double dt_wall = ai_service_t < 0.0 ? 0.0 : now - ai_service_t;
        ai_service_t = now;
        const double clock_min = static_cast<double>(panel.imgui_state().sim_hour) * 60.0;
        // the clock jumped (set by hand, not run): every bus to where the new time has it
        const bool jumped = ai_service_clock >= 0.0 && std::fabs(clock_min - ai_service_clock) > 3.0 + dt_wall * 0.5 &&
                            std::fabs(std::fabs(clock_min - ai_service_clock) - 1440.0) > 3.0;
        ai_service_clock = clock_min;
        if (jumped) {
            ai_departures_done.clear();
            ai_departures_retry.clear();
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
            if ((vanished && !moved) || (gone_far && it->own_time)) ai_departures_done.insert(it->key);
            if (gone_far || vanished) {
                log::info(std::string("ai traffic: timetable bus ") + std::to_string(it->id) + " off: " +
                          (moved ? "clock moved" : gone_far ? "far from the view" : "trip done / taken off"));
                it = ai_service_buses.erase(it);
            }
            else ++it;
        }
        ai_buses_follow(clock_min);
        ai_buses_running = 0;
        for (const auto& d : ai_departures) ai_buses_running += ai_departure_rel(d, clock_min) < d.dur_min ? 1 : 0;
        ai_service_di = 0;
        ai_service_cnt = {};
        ai_service_pass(ex, ey, now, cap);
        static double s_diag_t = 0.0;
        if (now - s_diag_t > 10.0) {
            s_diag_t = now;
            const AiPutCount cnt = ai_service_cnt.run > ai_service_told.run ? ai_service_cnt : ai_service_told; // (the last whole pass)
            log::info("ai traffic: timetable at " + std::to_string(static_cast<int>(clock_min / 60)) + "h: " +
                      std::to_string(cnt.run) + " under way, " + std::to_string(cnt.track) + " with a track, " +
                      std::to_string(cnt.loaded) + " where the map is loaded, " + std::to_string(cnt.close) + " near the view, " +
                      std::to_string(ai_departures_retry.size()) + " not placed, " + std::to_string(ai_service_buses.size()) + " buses on the road");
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
    std::uint64_t ai_ride_id = 0;              // the one the player rides in as a passenger (mod_transit): seen from inside
    std::function<void()> transit_pin = [] {}; // and goes with it in every picture
    int ai_follow_cam = 0, ai_follow_drv_idx = -1, ai_follow_pax_idx = 0; // cam: 0 behind, 1 driver, 2 outside, 3 pax
    float ai_fc_dth = 0.f, ai_fc_dph = 0.f, ai_fc_last_th = 0.f, ai_fc_last_ph = 0.f;
    struct AiBusDoc {
        std::atomic<bool> done{false};
        std::optional<omsi::bus::BusDocument> doc;
    };
    std::unordered_map<std::string, std::shared_ptr<AiBusDoc>> ai_bus_docs; // part file -> .bus
    // (read on a worker: null and `reading` until it is there)
    auto ai_bus_doc = [&](const std::string& file, bool& reading) -> const omsi::bus::BusDocument* {
        auto [it, fresh] = ai_bus_docs.try_emplace(file);
        if (fresh) {
            it->second = std::make_shared<AiBusDoc>();
            omsi::JobSystem::global().submit([d = it->second, file]() {
                try {
                    d->doc = omsi::bus::load_bus(std::filesystem::u8path(file));
                } catch (...) {
                }
                d->done.store(true, std::memory_order_release);
            });
        }
        const AiBusDoc& d = *it->second;
        reading = !d.done.load(std::memory_order_acquire);
        return !reading && d.doc ? &*d.doc : nullptr;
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
        ai_pending_key = 0;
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
    // (diagnostics, FEDITOR_SIGN_SHOTS=n: before one timetable bus after the other, a picture of its front and the one
    // its script draws, n in all, then the editor closes)
    static const int s_sign_shots = std::getenv("FEDITOR_SIGN_SHOTS") ? std::atoi(std::getenv("FEDITOR_SIGN_SHOTS")) : 0;
    auto ai_sign_shots = [&]() {
        static int s_n = 0;
        static bool s_wait = false;
        static double s_next = glfwGetTime() + 25.0;
        static std::unordered_set<std::uint64_t> s_seen;
        const double t = glfwGetTime();
        if (!ai_traffic || t < s_next) return;
        if (s_wait && ai_follow_id != 0) {
            const std::string name = "sign_" + std::to_string(s_n) + "_" + std::to_string(ai_follow_id);
            renderer.set_pending_screenshot(std::filesystem::path("shots") / (name + ".bmp"));
            const int nc = oo_traffic_car_count(ai_traffic);
            for (int i = 0; i < nc; ++i) {
                std::uint64_t cid = 0;
                int mc = 0;
                if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || cid != ai_follow_id) continue;
                std::string says;
                for (const char* v : {"Matrix_Nr", "Matrix_TerminusL1", "Matrix_TerminusL2"}) {
                    char nb[300]{};
                    (void)oo_traffic_car_texttex_string(ai_traffic, i, v, nb, sizeof(nb));
                    says += std::string(says.empty() ? "" : " / ") + nb;
                }
                std::vector<std::uint8_t> px(std::size_t{4} * 2048 * 1024);
                std::uint32_t w = 0, h = 0;
                std::size_t got = 0;
                for (int n = 0; n < 3 && w < 1024; ++n) // (the display is the large one)
                    if (const std::size_t g = oo_traffic_car_script_texture(ai_traffic, i, n, 1, px.data(), px.size(), &w, &h)) got = g;
                if (got) std::ofstream(std::filesystem::path("shots") / (name + ".rgba"), std::ios::binary).write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(got));
                log::info("ai sign shot " + name + " '" + says + "' picture " + std::to_string(w) + "x" + std::to_string(h));
            }
            s_wait = false;
            s_next = t + 0.7;
            if (++s_n >= s_sign_shots) glfwSetWindowShouldClose(window, GLFW_TRUE);
            return;
        }
        s_next = t + 1.0;
        for (const auto& s : ai_service_buses)
            if (s_seen.insert(s.id).second) {
                ai_follow_start(s.id);
                ai_follow_cam = 2;
                s_wait = true;
                s_next = t + 7.0;
                return;
            }
        s_seen.clear(); // (all of them: round again)
    };
    // Test (FEDITOR_AI_SCENE=horn|gap|side|back, with OMSI_TEST_SPAWN_BUS): the player's bus is put across the way of a car that
    // comes along a straight - in its lane (then two toots), or only partly over the line - and what it does is logged
    // and photographed, shots/scene_<try>_<n>.bmp. side: beside a car that stands, indicating to it, two toots; back: in
    // front of one, in reverse, two toots. FEDITOR_AI_SCENE_N tries (6), then the editor closes.
    static const std::string s_scene = std::getenv("FEDITOR_AI_SCENE") ? std::getenv("FEDITOR_AI_SCENE") : "";
    auto ai_scene_test = [&]() {
        static const int s_tries = std::getenv("FEDITOR_AI_SCENE_N") ? std::atoi(std::getenv("FEDITOR_AI_SCENE_N")) : 6;
        static int s_try = 0, s_shot = 0, s_key = 0;
        static std::uint64_t s_car = 0;
        static double s_t0 = 0.0, s_log = 0.0, s_still = -1.0, s_toot = -1.0;
        static float s_o[2]{}, s_f[2]{}, s_at[2]{}, s_was[2]{};
        static std::unordered_set<std::uint64_t> s_used;
        if (!omsi_bus || !omsi_bus->oo || omsi_bus->age < 45.f || !ai_traffic) return; // (the spawn's own drive is over)
        const double t = glfwGetTime();
        const bool side = s_scene == "side", back = s_scene == "back", horn = s_scene == "horn" || side || back;
        if (static bool s_tool = false; !s_tool) { // (no yellow object under the mouse in the pictures)
            s_tool = true;
            panel.set_tool(ui::EditorTool::SplineExp);
            panel.queue_imgui_tool_tab(static_cast<int>(ui::EditorTool::SplineExp));
        }
        struct Seen { std::uint64_t id; float x, y, z, fx, fy; };
        std::vector<Seen> cars;
        const int nc = oo_traffic_car_count(ai_traffic);
        for (int i = 0; i < nc; ++i) {
            std::uint64_t id = 0;
            int mc = 0;
            float m[16];
            if (!oo_traffic_car(ai_traffic, i, &id, &mc) || !oo_traffic_car_body(ai_traffic, i, m)) continue;
            const float l = (std::max)(1e-3f, std::hypot(m[4], m[5]));
            cars.push_back({id, m[12], m[13], m[14], m[4] / l, m[5] / l});
        }
        if (bus_drive_active) exit_bus_drive();
        oo_set_analog(omsi_bus->oo, 1, 0.f, 1.f, 0.f);
        if (s_car == 0) {
            if (t < s_log) return;
            s_log = t + 0.25;
            for (const auto& b : cars) {
                OoCarState st{};
                if (side || back) {
                    if (s_used.count(b.id) || !oo_traffic_car_state(ai_traffic, b.id, &st) || (st.action != 3 && st.action != 4) || st.speed_kmh > 0.5f ||
                        st.stopped_s < 1.f || st.stopped_s > 12.f || std::hypot(b.x - omsi_bus->x, b.y - omsi_bus->y) > 350.f)
                        continue;
                    const float d = side ? 1.f : 12.f, off = side ? -3.1f : 0.f;
                    if (std::any_of(cars.begin(), cars.end(), [&](const Seen& a) {
                            const float dx = a.x - b.x, dy = a.y - b.y;
                            return a.id != b.id && std::fabs(dx * b.fx + dy * b.fy - d) < 10.f && std::fabs(dx * b.fy - dy * b.fx - off) < 2.6f;
                        }))
                        continue;
                    s_at[0] = b.x + b.fx * d + b.fy * off;
                    s_at[1] = b.y + b.fy * d - b.fx * off;
                    const float hd = std::atan2(b.fx, b.fy) * 57.2957795f;
                    oo_teleport(omsi_bus->oo, s_at[0], s_at[1], bus_stand_height(s_at[0], s_at[1], b.z + 3.f), hd);
                    omsi_bus->x = s_at[0];
                    omsi_bus->y = s_at[1];
                    omsi_bus->heading_deg = hd;
                    omsi_bus->ground_cache.clear();
                    omsi_bus->obst_age = 1e9f;
                    s_car = b.id;
                    s_used.insert(b.id);
                    s_o[0] = s_was[0] = b.x; s_o[1] = s_was[1] = b.y; s_f[0] = b.fx; s_f[1] = b.fy;
                    s_t0 = s_log = t;
                    s_still = s_toot = -1.0;
                    s_shot = s_key = 0;
                    bus_key(*omsi_bus, side ? "blinker_right_set" : "automatic_R", true);
                    log::info("ai scene " + s_scene + " try " + std::to_string(s_try) + ": car " + std::to_string(b.id) + " stands, why " + st.why);
                    break;
                }
                if (s_used.count(b.id) || !oo_traffic_car_state(ai_traffic, b.id, &st) || st.speed_kmh < 15.f || st.speed_kmh > 55.f) continue;
                if (std::hypot(b.x - omsi_bus->x, b.y - omsi_bus->y) > 350.f) continue;
                // (a car further on, on the same line and heading: the road between them is straight)
                const Seen* lead = nullptr;
                float lead_y = 0.f;
                bool free = true;
                for (const auto& a : cars) {
                    const float dx = a.x - b.x, dy = a.y - b.y, along = dx * b.fx + dy * b.fy, across = dx * b.fy - dy * b.fx;
                    if (a.id == b.id || along < 1.f || along > 140.f || std::fabs(across) > 6.f) continue;
                    if (std::fabs(across) < 0.6f && a.fx * b.fx + a.fy * b.fy > 0.9994f && along > 58.f && (!lead || along < lead_y)) {
                        lead = &a;
                        lead_y = along;
                    } else if (along < 62.f) {
                        free = false;
                    }
                }
                if (!lead || !free) continue;
                const float d = lead_y - 13.f, over = horn ? 0.f : -2.3f; // (- = to its left, the lane that comes the other way)
                s_at[0] = b.x + b.fx * d + b.fy * over;
                s_at[1] = b.y + b.fy * d - b.fx * over;
                const float hd = std::atan2(-b.fx, -b.fy) * 57.2957795f;
                oo_teleport(omsi_bus->oo, s_at[0], s_at[1], bus_stand_height(s_at[0], s_at[1], b.z + 3.f), hd);
                omsi_bus->x = s_at[0];
                omsi_bus->y = s_at[1];
                omsi_bus->heading_deg = hd;
                omsi_bus->ground_cache.clear();
                omsi_bus->obst_age = 1e9f;
                s_car = b.id;
                s_used.insert(b.id);
                s_o[0] = b.x; s_o[1] = b.y; s_f[0] = b.fx; s_f[1] = b.fy;
                s_was[0] = b.x; s_was[1] = b.y;
                s_t0 = s_log = t;
                s_still = s_toot = -1.0;
                s_shot = s_key = 0;
                log::info("ai scene " + s_scene + " try " + std::to_string(s_try) + ": car " + std::to_string(b.id) + " at " +
                          std::to_string(st.speed_kmh) + " km/h, the bus " + std::to_string(d) + " m ahead of it");
                break;
            }
            return;
        }
        const Seen* c = nullptr;
        for (const auto& x : cars)
            if (x.id == s_car) c = &x;
        const double due = side || back ? 20.0 : horn ? 32.0 : 26.0;
        const float bd = (s_at[0] - s_o[0]) * s_f[0] + (s_at[1] - s_o[1]) * s_f[1];
        const float along = c ? (c->x - s_o[0]) * s_f[0] + (c->y - s_o[1]) * s_f[1] : 0.f;
        if (!c || t - s_t0 > due || (!horn && along > bd + 25.f)) {
            log::info("ai scene " + s_scene + " try " + std::to_string(s_try) + " over: " + (!c ? "car gone" : along > bd + 8.f ? "it went past" : "it stayed before the bus"));
            if (s_key % 2) bus_key(*omsi_bus, "horn", false);
            if (side || back) {
                log::info("ai scene " + s_scene + ": it went " + std::to_string(along) + " m on");
                bus_key(*omsi_bus, side ? "blinker_right_set" : "automatic_R", false);
                bus_key(*omsi_bus, side ? "blinker_off" : "automatic_N", true);
                bus_key(*omsi_bus, side ? "blinker_off" : "automatic_N", false);
            }
            s_car = 0;
            if (++s_try >= s_tries) glfwSetWindowShouldClose(window, GLFW_TRUE);
            return;
        }
        // from above and to the side, both of them in the picture
        camera.z_up = true;
        camera.editor_nav = false;
        camera.orbit_target_locked = true;
        camera.target_x = s_at[0] - s_f[0] * (side ? 0.f : 9.f);
        camera.target_y = s_at[1] - s_f[1] * (side ? 0.f : 9.f);
        camera.target_z = camera.ground_z = c->z + 1.f;
        camera.radius = 24.f;
        camera.theta = std::atan2(-s_f[1], -s_f[0]) + (side ? 1.2f : -0.7f);
        camera.phi = 0.75f;
        if (horn) {
            // it stands before the bus: two toots, and again 9 s later
            const bool near_bus = bd - along < 24.f && (!(side || back) || t - s_t0 > 4.0);
            if (std::hypot(c->x - s_was[0], c->y - s_was[1]) > 0.01f || !near_bus) s_still = t;
            if (s_toot < 0.0 && near_bus && s_still > 0.0 && t - s_still > 1.5) {
                s_toot = t;
                log::info("ai scene: two toots, indicator " + std::to_string(oo_var(omsi_bus->oo, "lights_sw_blinker", -9.f)) + ", reversing lamp " +
                          std::to_string(oo_var(omsi_bus->oo, "lights_rueckfahr", -9.f)) + ", gear " + std::to_string(oo_var(omsi_bus->oo, "antrieb_getr_aktugang", -9.f)));
            }
            static const double at[] = {0.0, 0.25, 0.6, 0.85, 9.0, 9.25, 9.6, 9.85};
            if (s_toot > 0.0 && s_key < 8 && t - s_toot >= at[s_key]) {
                bus_key(*omsi_bus, "horn", s_key % 2 == 0);
                ++s_key;
            }
        }
        s_was[0] = c->x;
        s_was[1] = c->y;
        if (t >= s_log) {
            s_log = t + 1.0;
            OoCarState st{};
            (void)oo_traffic_car_state(ai_traffic, s_car, &st);
            const float across = (c->x - s_o[0]) * s_f[1] - (c->y - s_o[1]) * s_f[0];
            char line[260];
            std::snprintf(line, sizeof(line), "ai scene %s %d: t=%.1f moved=%.2f m to_bus=%.2f m across=%.2f m v=%.1f km/h toots=%d why=%.15s", s_scene.c_str(), s_try,
                          t - s_t0, static_cast<double>(along), static_cast<double>(bd - along), static_cast<double>(across), static_cast<double>(st.speed_kmh), s_key / 2, st.why);
            log::info(line);
            if (bd - along < 26.f && (!horn || side || back || s_toot > 0.0) && s_shot < 20)
                renderer.set_pending_screenshot(std::filesystem::path("shots") / ("scene_" + std::to_string(s_try) + "_" + std::to_string(s_shot++) + ".bmp"));
        }
    };
    auto ai_follow_frame = [&]() {
        // (with every picture; what only the traffic knows is asked while it is at rest, and kept in between)
        const bool rest = ai_traffic != nullptr;
        if (rest && s_sign_shots > 0) ai_sign_shots();
        if (!s_scene.empty()) {
            if (rest) ai_scene_test();
            return;
        }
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
        if (!ai_sim || (!ai_follow_sticky && !random_mode)) {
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
        static std::uint64_t s_of = 0; // the vehicle `doc` below is of
        if (!rest && (ai_follow_id == 0 || s_of != ai_follow_id)) return;
        int fi = rest && ai_follow_id ? find_i(ai_follow_id) : -1;
        if (rest && fi < 0) {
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
        // (where it is drawn in this picture, not where the last step left it: the camera and the car as one)
        if (const auto it = ai_traffic_cars.find(ai_follow_id); it != ai_traffic_cars.end() && !it->second.drawn.empty())
            std::memcpy(body16, &it->second.drawn[0], sizeof(body16));
        else if (!rest || (!oo_traffic_car_body(ai_traffic, fi, body16) && !oo_traffic_car_mesh_world(ai_traffic, fi, 0, body16)))
            return;
        int mode = (omsi_bus && bus_drive_active) ? 0 : ai_follow_cam;
        static const omsi::bus::BusDocument* s_doc = nullptr; // (they are kept: ai_bus_docs)
        if (rest) s_of = ai_follow_id;
        static std::uint64_t s_doc_of = 0;                    // whose
        if (!rest && mode != 0 && s_doc_of != ai_follow_id) return; // (its cameras: in a moment)
        const omsi::bus::BusDocument* doc = rest ? nullptr : s_doc;
        if (mode != 0) {
            char part[1024]{};
            static bool s_doc_wait = false; // (seen from outside until its cameras are read, then from its own at once)
            bool reading = false;
            if (rest) {
                if (oo_traffic_car_part_file(ai_traffic, fi, 0, part, sizeof(part))) doc = ai_bus_doc(part, reading);
                s_doc = doc;
                s_doc_of = ai_follow_id;
                if (reading || s_doc_wait) ai_follow_snap = true;
                s_doc_wait = reading;
            }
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
        const auto fwd = dir_world(0.f, 1.f, 0.f);
        if (s_sign_shots > 0 && doc) {
            const auto nose = to_world(doc->bbox_center_x, doc->bbox_offset_y + doc->bbox_half_y, 2.4f);
            camera.target_x = nose.x;
            camera.target_y = nose.y;
            camera.target_z = nose.z;
            camera.radius = 4.5f;
            ai_fc_dth = ai_fc_dph = 0.f;
            set_angles(std::atan2(fwd.y, fwd.x) - 0.35f, 1.45f);
            ai_follow_snap = false;
            return;
        }
        const auto ctr = doc ? to_world(doc->bbox_center_x, doc->bbox_offset_y, doc->bbox_center_z) : to_world(0.f, 0.f, 1.5f);
        eased(ctr.x, ctr.y, ctr.z);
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
        ai_pending_key = 0;
        ai_resume = {};
    };
    auto ai_pick_departure = [&](std::size_t di, bool drive, bool start, bool to_its_hour) {
        const omsi::tt::Trip* const trip = ai_departure_trip(di);
        if (!trip) return;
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
        log::info("ai pick: '" + trip->name + "' (line " + trip->line + ")" + (to_its_hour ? ", at its hour" : start ? ", from its start now" : ", where it is now"));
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
                        const omsi::tt::Trip* const trip = ai_departure_trip(di);
                        if (!trip) break;
                        const auto& tr = *trip;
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
                    const std::size_t was = ai_departure_find(ai_pick_key);
                    if (again <= 3 && was != kNone && ai_pending_follow == kNone && ai_pending_drive == kNone) {
                        ai_pending_set(was, false, ai_pick_start);
                        ai_pending_t0 = t0;
                        ai_pick_again = again;
                        ai_resume = {true, followed, ai_pick_x, ai_pick_y, ai_pick_base, now};
                    }
                }
            }
        }
        std::size_t* const pend = ai_pending_follow != kNone ? &ai_pending_follow : ai_pending_drive != kNone ? &ai_pending_drive : nullptr;
        if (!pend) { // (given up while its bus was being put down: one of the timetable's then)
            if (std::uint64_t id = 0; ai_put_job.pick && ai_put_over(id) && id != 0)
                ai_service_buses.push_back({id, ai_departure_find(ai_put_job.key), now, ai_put_job.start, ai_put_job.key, ai_put_job.base, ai_put_job.owed});
            return;
        }
        const std::size_t di = *pend;
        const omsi::tt::Trip* const trip = ai_departure_trip(di);
        if (!trip) {
            if (di >= ai_departures.size()) *pend = kNone;
            return;
        }
        const bool drive = pend == &ai_pending_drive;
        const auto& d = ai_departures[di];
        const auto& tr = *trip;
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
        ai_departures_done.erase(d.key);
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
        std::uint64_t id = 0;
        if (ai_put_job.on && ai_put_job.pick) {
            if (!ai_put_over(id)) { // (with the traffic's thread; a kind of bus not seen yet is read from the disk first)
                ai_pending_why = omsi::ui::i18n::tr_lit("leyendo el colectivo");
                return;
            }
            if (ai_put_job.key != d.key || ai_put_job.start != ai_pending_start) { // (another one was picked meanwhile)
                if (id != 0) (void)oo_traffic_remove_car(ai_traffic, id);
                return;
            }
            if (id == 0) {
                // (openOMSI says why: no bus type, the track not in the lanes yet, something standing there)
                char eb[256]{};
                oo_traffic_last_error(ai_traffic, eb, sizeof(eb));
                ai_pending_why = eb[0] ? std::string(omsi::ui::i18n::tr_lit("no se pudo poner: ")) + eb
                                       : omsi::ui::i18n::tr_lit("sus carriles aun no estan en la red del trafico (") +
                                             std::to_string(ai_put_job.ent.size() / 2) + " tramos)";
                // (something it cannot push aside stands there - a parked car, the player's bus: a little further on)
                if (!stream_busy()) ai_pending_skip = (ai_pending_skip + 1) % 6;
                return;
            }
        } else {
            if (now - ai_pending_try_t < 0.1) return;
            ai_pending_try_t = now;
            AiPutCount cnt;
            (void)ai_put_departure(di, rel, true, ai_pending_start, clock_min, ex, ey, now, cnt);
            return;
        }
        ai_service_buses.push_back({id, di, now, ai_pending_start, d.key, ai_put_job.base, ai_put_job.owed});
        tell_placed(id);
        if (drive) return; // (ai_take_over, right after this)
        ai_picked_id = id;
        ai_pick_key = d.key;
        ai_pick_start = ai_pending_start;
        ai_pick_shown = false;
        ai_pick_t0 = ai_pending_t0;
        ai_pick_placed_t = now;
        ai_pick_base = ai_put_job.base;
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
        (void)ai_timetable_sync(1.0); // (the timetable may have changed since the traffic's last look at it)
        if (!ai_sim) ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("Activa Trafico IA (Vista) para ver los buses."));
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
        static std::uint64_t s_rows_of = ~std::uint64_t{0}; // (the state of the timetable they are of: they hold indices)
        const std::uint64_t rows_now = ai_tt_gen * 2 + (ai_departures_built ? 1 : 0);
        if (s_rows_stale || filter_edited || s_rows_of != rows_now) {
            s_rows_stale = false;
            s_rows_of = rows_now;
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
                    const omsi::tt::Trip* const trip = ai_departure_trip(di);
                    if (!trip) continue;
                    const auto& d = ai_departures[di];
                    const auto& tr = *trip;
                    const double rel = ai_departure_rel(d, clock_min);
                    const bool under_way = rel < d.dur_min;
                    const double dep_day = std::fmod(d.dep_min, 1440.0);
                    const int dep_i = static_cast<int>(dep_day);
                    bool on_map = false;
                    for (const auto& b : ai_service_buses) on_map |= b.trip == di;
                    const bool waits = di == ai_pending_follow || di == ai_pending_drive;
                    ImGui::Text("%02d:%02d", dep_i / 60, dep_i % 60);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(omsi::text::on_screen(tr.terminus.empty() ? tr.name : tr.terminus).c_str());
                    ImGui::TableNextColumn();
                    if (on_map) ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("en el mapa"));
                    else if (waits) ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("cargando..."));
                    else if (under_way) ImGui::Text(omsi::ui::i18n::tr_lit("en camino, %d de %d min"), static_cast<int>(rel), static_cast<int>(d.dur_min));
                    else if (dep_day > clock_min) ImGui::TextDisabled(omsi::ui::i18n::tr_lit("sale a las %02d:%02d"), dep_i / 60, dep_i % 60);
                    else ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("ya termino"));
                    ImGui::TableNextColumn();
                    ImGui::PushID(static_cast<int>(di));
                    ImGui::BeginDisabled(!ai_sim);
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
        // (the timetable is still being read: in a moment)
        if (stv.drive_ai_bus && !autopilot.on && !omsi::tt::global_tt_man().ensure_loaded(cfg.global.root)) return;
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
                {
                    // (a line a second: how many park, stand double and let the player's bus out of its stop)
                    int out = 0;
                    for (const auto& c : cars) out += std::strncmp(c.s.why, "let_out", sizeof(c.s.why)) == 0;
                    f << "S " << ai_jam_clock << " cars=" << cars.size() << " parked=" << ai_life.stat[0] << " double=" << ai_life.stat[1]
                      << " parking=" << ai_life.stat[2] << " let_out=" << out << " spaces=" << ai_life.stat[5] << " free=" << ai_life.stat[6] << '\n';
                }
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
                    f << "V " << c.id << ' ' << w.second << '\n';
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
            else if (key == "pinchaduras") ai_life.flats = std::clamp(v, 0.f, 20.f);
            else if (key == "motos") ai_life.motos = std::clamp(v, 0.f, 50.f);
            else if (key == "bicis") ai_life.bicis = std::clamp(v, 0.f, 40.f);
            else if (key == "retroceden_con_bocina") ai_life.by_horn = v > 0.5f;
            else if (key == "hacen_luces") ai_life.flashes = v > 0.5f;
            else if (key == "despejan") ai_life.clears = v > 0.5f;
            else if (key == "radio_detalle") ai_life.near_m = static_cast<int>(std::clamp(v, 20.f, 400.f));
            else if (key == "lejos_cada") ai_life.every = static_cast<int>(std::clamp(v, 1.f, 12.f));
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
        row("##flats", i18n::tr_lit("Ruedas pinchadas"), &l.flats, 20.f, l.flats < 0.5f ? i18n::tr_lit("ninguna") : "%.0f %%",
            i18n::tr_lit("Cuántos autos pinchan una rueda. Paran donde los demás puedan pasar o en un hueco entre los estacionados, "
                         "cambian la rueda o esperan el auxilio, y siguen."));
        const auto manner = [&](const char* name, bool* v, const char* tip) {
            if (ImGui::Checkbox(name, v)) l.sent = false, done = true;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
        };
        manner(i18n::tr_lit("Los autos sólo retroceden si tocás bocina"), &l.by_horn,
               i18n::tr_lit("Dos bocinazos: el de adelante. Intermitente y un bocinazo: los de ese lado, para atrás o para adelante."));
        manner(i18n::tr_lit("No frenan cruzados en tu camino"), &l.clears,
               i18n::tr_lit("Si entran los dos, el que cruza acelera y te deja libre el paso."));
        manner(i18n::tr_lit("Te hacen luces para que pases"), &l.flashes,
               i18n::tr_lit("Cuando los dos esperan, el otro te da el paso con dos destellos."));
        const auto whole = [&](const char* id, const char* name, int* v, int lo, int hi, const char* fmt, const char* tip) {
            ImGui::TextUnformatted(name);
            ImGui::SetNextItemWidth(260.f);
            (void)ImGui::SliderInt(id, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(380.f);
                ImGui::TextUnformatted(tip);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        };
        whole("##near", i18n::tr_lit("Radio con todo el detalle"), &l.near_m, 20, 400, "%d m",
              i18n::tr_lit("Los autos de la IA dentro de este radio se actualizan siempre. Más allá, cada vez menos. Más chico: menos "
                           "trabajo para el procesador."));
        whole("##every", i18n::tr_lit("Actualización de los lejanos"), &l.every, 1, 12,
              l.every <= 1 ? i18n::tr_lit("siempre") : i18n::tr_lit("1 de cada %d veces"),
              i18n::tr_lit("Cada cuánto se recalculan los autos más lejanos. Su lugar y su giro se siguen dibujando en cada cuadro; lo que se mira menos son las ruedas, las puertas y las luces."));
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
        own_cars_options();
        bins_options_ref();
        ImGui::PopID();
        if (done) {
            std::ofstream f(ai_life_file(), std::ios::trunc);
            f << "estacionan=" << std::lround(l.park) << "\ndoble_fila=" << std::lround(l.dbl) << "\nanimo=" << std::lround(l.mood)
              << "\nemergencias_hora=" << std::lround(l.calls) << "\npinchaduras=" << std::lround(l.flats) << "\nmotos=" << std::lround(l.motos) << "\nbicis=" << std::lround(l.bicis)
              << "\nretroceden_con_bocina=" << (l.by_horn ? 1 : 0) << "\nhacen_luces=" << (l.flashes ? 1 : 0) << "\ndespejan=" << (l.clears ? 1 : 0)
              << "\nradio_detalle=" << l.near_m << "\nlejos_cada=" << l.every << "\n";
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
            oo_traffic_set_flats(sim, ai_life.flats);
            oo_traffic_set_manners(sim, (ai_life.by_horn ? 1 : 0) | (ai_life.flashes ? 2 : 0) | (ai_life.clears ? 4 : 0));
        }
        if (now - ai_life.stat_t > 1.0) {
            ai_life.stat_t = now;
            (void)oo_traffic_life(sim, ai_life.stat, std::size(ai_life.stat));
        }
        ai_life_parking(now);
    };
    // (on the traffic's thread, after its step; `last`: the picture shown meanwhile, only read)
    const auto ai_pose_fill = [](OoTraffic* const sim, AiPicture& out, const AiPicture& last, const AiEye& v) {
        const std::int32_t n = oo_traffic_car_count(sim);
        if (out.cars.size() < static_cast<std::size_t>((std::max)(n, 0))) out.cars.resize(static_cast<std::size_t>(n));
        out.n = 0;
        for (std::int32_t i = 0; i < n; ++i) {
            AiPose& p = out.cars[out.n];
            p.all = false;
            if (!oo_traffic_car(sim, i, &p.id, &p.meshes) || !oo_traffic_car_body(sim, i, p.body)) continue;
            ++out.n;
            p.parts.resize(16 * kAiParts);
            p.parts.resize(16 * static_cast<std::size_t>((std::max)(oo_traffic_car_parts(sim, i, p.parts.data(), kAiParts), 0)));
            p.tail.clear();
            for (std::size_t k = 16; k + 15 < p.parts.size(); k += 16)
                p.tail.insert(p.tail.end(), {p.parts[k + 12], p.parts[k + 13], p.parts[k + 14], p.parts[k + 4], p.parts[k + 5]});
            if (p.meshes <= 0) continue;
            if (p.id != v.follow) {
                bool in_view = false;
                const float dl = ai_near_of(p.body + 12, p.tail, v.x, v.y, v.z, v.fx, v.fy, v.fz, in_view);
                if (!oo_traffic_meshes_due(sim, p.id, v.turn, dl, v.near_m, v.every, in_view ? 1 : 0, dl < v.close ? 1 : 0)) continue;
            }
            const auto count = static_cast<std::size_t>(p.meshes);
            p.m.resize(count * 16u);
            p.shows.resize(count);
            for (std::size_t k = 0; k < count; ++k)
                p.shows[k] = static_cast<std::uint8_t>(oo_traffic_car_mesh_local(sim, i, static_cast<std::int32_t>(k), &p.m[k * 16u]));
            p.all = true;
        }
        // its lit lamps: the near ones each time; the far ones, a pixel or two of movement, every other time
        constexpr double kNear = 80.0;
        out.lamps.resize(kAiLampCap * 10);
        out.lamps_car.resize(kAiLampCap);
        out.lamps_body.resize(kAiLampCap * 3);
        if (v.turn & 1u) {
            out.lamps_n = oo_traffic_lamps_of(sim, v.x, v.y, 260.0, out.lamps.data(), out.lamps_car.data(), out.lamps_body.data(), kAiLampCap);
        } else {
            out.lamps_n = oo_traffic_lamps_of(sim, v.x, v.y, kNear, out.lamps.data(), out.lamps_car.data(), out.lamps_body.data(), kAiLampCap);
            for (std::size_t i = 0; i < last.lamps_n && out.lamps_n < kAiLampCap; ++i) {
                const float* q = &last.lamps[i * 10];
                if (std::hypot(q[0] - v.x, q[1] - v.y) <= kNear) continue;
                std::memcpy(&out.lamps[out.lamps_n * 10], q, 10 * sizeof(float));
                out.lamps_car[out.lamps_n] = last.lamps_car[i];
                std::memcpy(&out.lamps_body[out.lamps_n * 3], &last.lamps_body[i * 3], 3 * sizeof(float));
                ++out.lamps_n;
            }
        }
    };
    auto ai_traffic_frame = [&](float dt) {
        if (stream_busy()) ai_stream_seen = true;
        ai_drive_bus_sync();
        static const int env_target = [] {
            const char* e = std::getenv("OMSI_AI_TRAFFIC");
            return e && *e ? std::atoi(e) : 0;
        }();
        const auto& stv = panel.imgui_state();
        // (not before the map is seen: its cars were read from the disk at the same time as the streets, and a cold start took half
        //  a minute more)
        const int asked = boot_hidden_frames > 0 ? 0 : env_target > 0 ? env_target : (stv.ai_traffic_on ? stv.ai_traffic_cars : 0);
        // ("Mantener FPS": fewer new ones come while the processor falls behind; those on the road stay)
        const int want = asked > 0 ? (std::max)(1, static_cast<int>(asked * keep_now.traffic + 0.5)) : 0;
        if (want <= 0 || ai_stopping) {
            ai_lamps_n = 0;
            if (ai_follow_locked) ai_follow_stop(); // (nobody would let the camera go)
            if (ai_sim) ai_traffic_stop();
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
        // A step covers a quarter of a second at the most. Where one takes longer the clock runs that much slower, and the
        // cars with it: at its full pace it ran the quarter and stopped, and every car stood still and jumped with each step.
        static float s_pace = 1.f, s_step_real = 0.f;
        {
            const float was = s_owed_dt;
            s_step_real += dt;
            s_owed_dt = (std::min)(s_owed_dt + dt * s_pace, 0.25f);
            s_clock += s_owed_dt - was;
        }
        // The pictures come faster than the steps, and what a step works out comes a picture or two later. Every vehicle is
        // drawn where it was a moment ago (40 ms or so), between two steps: place and turn, each coach by itself. (It
        // used to be drawn on along its speed instead: in a bend its turn stood still for up to six steps and then
        // jumped, braking it slid on and back, and the vehicle followed by the camera, and all others with it, moved with
        // the steps alone.)
        const float mirrors = omsi_bus && bus_drive_active ? 150.f : 40.f; // (at the wheel one sees what is behind, too)
        const auto ai_move_on = [&]() {
            static double s_last = 0.0;
            const double play = ai_play_t = oo_smooth_step(ai_smooth.get(), s_clock, (std::max)(0.0, s_clock - s_last));
            s_last = s_clock;
            float mx = 0.f, my = 0.f, mz = 0.f;
            camera.eye_position(mx, my, mz);
            float lx = camera.target_x - mx, ly = camera.target_y - my, lz = camera.target_z - mz;
            if (const float l = std::sqrt(lx * lx + ly * ly + lz * lz); l > 1e-5f) lx /= l, ly /= l, lz /= l;
            XMFLOAT4X4 now[kAiParts];
            for (auto& [id, car] : ai_traffic_cars) {
                if (car.base.empty()) continue;
                // (out of the view and well away only as its pictures come: nobody sees it in between, and coming back
                //  into the view it is put where it is by then, its places are kept all along)
                const float at[3] = {car.px, car.py, car.pz};
                bool in_view = false;
                const float dl = ai_near_of(at, car.tail, mx, my, mz, lx, ly, lz, in_view);
                if (!car.base_new && !in_view && dl > mirrors && id != ai_follow_id) {
                    // (its meshes still stand where it was last seen: turned that way, one would find it there)
                    bool left_there = false;
                    for (const XMFLOAT4X4& q : car.drawn) {
                        const float dx = q._41 - mx, dy = q._42 - my, dz = q._43 - mz, d = std::sqrt(dx * dx + dy * dy + dz * dz);
                        left_there |= d <= 40.f || dx * lx + dy * ly + dz * lz >= 0.42f * d;
                    }
                    if (!left_there) continue;
                }
                const int n = oo_smooth_pose(ai_smooth.get(), id, &now[0]._11, kAiParts);
                if (n <= 0) continue;
                // (the car on the player's own hook is drawn a moment behind as all are, and his truck is not: its nose
                //  goes to where the hook is in this picture)
                if (double h[3]; id == ai_tow.id && ai_tow.state >= 3 && ai_tow.v[5] < 0.03 && ai_tow.hook_at && ai_tow.hook_at(h)) {
                    const float front = static_cast<float>(ai_tow.v[4]);
                    const float ox = static_cast<float>(h[0]) - (now[0]._41 + now[0]._21 * front), oy = static_cast<float>(h[1]) - (now[0]._42 + now[0]._22 * front);
                    if (ox * ox + oy * oy < 9.f) now[0]._41 += ox, now[0]._42 += oy;
                }
                car.shown_t = s_clock;
                const float span = static_cast<float>(car.base_at - car.from_t);
                const float blend = !car.any_turn || span <= 1e-4f ? 1.f : (std::clamp)(static_cast<float>(play - car.from_t) / span, 0.f, 1.f);
                // (a third of a pixel nobody sees: far away it takes more of a step to be worth moving every mesh)
                const float least = 0.002f + 0.00015f * dl;
                bool moved = car.base_new || blend != car.blend || car.drawn.size() != static_cast<std::size_t>(n);
                for (int k = 0; k < n && !moved; ++k) {
                    const XMFLOAT4X4 &a = car.drawn[static_cast<std::size_t>(k)], &b = now[k];
                    moved = std::fabs(a._41 - b._41) + std::fabs(a._42 - b._42) + std::fabs(a._43 - b._43) >= least ||
                            // (its ends, 6 m from the middle)
                            6.f * (std::fabs(a._21 - b._21) + std::fabs(a._22 - b._22) + std::fabs(a._23 - b._23) + std::fabs(a._13 - b._13)) >= least;
                }
                if (!moved) continue;
                car.base_new = false;
                car.blend = blend;
                car.drawn.assign(now, now + n);
                car.ox = now[0]._41 - car.px, car.oy = now[0]._42 - car.py, car.oz = now[0]._43 - car.pz;
                XMMATRIX parts[kAiParts];
                for (int k = 0; k < n; ++k) parts[k] = XMLoadFloat4x4(&now[k]);
                for (std::size_t k = 0; k < car.base.size() && k < car.chunks.size(); ++k) {
                    if (car.base[k]._44 == 0.f || car.chunks[k] == kNoChunk) continue;
                    const int part = k < car.part_of.size() && car.part_of[k] < n ? (std::max)(car.part_of[k], 0) : 0;
                    const XMMATRIX own = car.turns[k] ? ai_mesh_between(car.from[k], car.base[k], blend) : XMLoadFloat4x4(&car.base[k]);
                    XMFLOAT4X4 m;
                    XMStoreFloat4x4(&m, XMMatrixTranspose(own * parts[part]));
                    renderer.set_chunk_world_matrix(car.chunks[k], &m._11);
                }
            }
            // (diagnostics, FEDITOR_AI_SMOOTH: how far each picture's step of a car near by is from the one before it, and
            //  how much its turn is; as drawn, and as the steps alone would leave it)
            static const bool s_smooth_log = std::getenv("FEDITOR_AI_SMOOTH") != nullptr;
            if (s_smooth_log) {
                static std::uint64_t s_id = 0;
                static double s_was_t = 0.0, s_sum[2]{}, s_max[2]{}, s_turn[2]{};
                static float s_was[2][3]{}, s_v[2][3]{};
                static int s_n = 0, s_seen = 0;
                const auto good = [&](const AiTrafficCar& c) {
                    // (out of the view it is not put in its place: coming back it goes there at once, which is no jerk)
                    return !c.drawn.empty() && !c.stood.empty() && c.shown_t == s_clock && std::hypot(c.px - mx, c.py - my) < 90.f;
                };
                auto it = ai_traffic_cars.find(s_id);
                if (it == ai_traffic_cars.end() || !good(it->second) || s_n >= 300) {
                    if (s_n >= 300) {
                        char line[240];
                        std::snprintf(line, sizeof(line),
                                      "AI_SMOOTH uneven per picture: drawn avg %.2f max %.1f cm, turn max %.2f deg; steps alone avg %.2f max %.1f cm, turn max %.2f deg",
                                      100.0 * s_sum[0] / s_n, 100.0 * s_max[0], s_turn[0], 100.0 * s_sum[1] / s_n, 100.0 * s_max[1], s_turn[1]);
                        omsi::log::info(line);
                        s_n = 0;
                        for (int k = 0; k < 2; ++k) s_sum[k] = s_max[k] = s_turn[k] = 0.0;
                    }
                    s_id = 0;
                    s_seen = 0;
                    for (auto i = ai_traffic_cars.begin(); i != ai_traffic_cars.end() && s_id == 0; ++i) // (one that is on the move)
                        if (good(i->second) && std::hypot(i->second.ox, i->second.oy) > 0.1f) s_id = i->first, it = i;
                }
                const float step = static_cast<float>(s_clock - s_was_t);
                s_was_t = s_clock;
                if (s_id != 0 && step > 1e-4f) {
                    const auto& c = it->second;
                    const XMFLOAT4X4* const at[2] = {&c.drawn[0], &c.stood[0]};
                    ++s_seen;
                    for (int k = 0; k < 2; ++k) {
                        const float p[3] = {at[k]->_41, at[k]->_42, std::atan2(at[k]->_21, at[k]->_22) * 57.29578f};
                        float v[3];
                        for (int a = 0; a < 3; ++a) v[a] = p[a] - s_was[k][a];
                        v[2] = std::remainder(v[2], 360.f);
                        for (int a = 0; a < 3; ++a) v[a] /= step;
                        if (s_seen > 2) {
                            const double e = std::hypot(v[0] - s_v[k][0], v[1] - s_v[k][1]) * step;
                            s_sum[k] += e;
                            s_max[k] = (std::max)(s_max[k], e);
                            s_turn[k] = (std::max)(s_turn[k], static_cast<double>(std::fabs(v[2] - s_v[k][2]) * step));
                        }
                        for (int a = 0; a < 3; ++a) s_was[k][a] = p[a], s_v[k][a] = v[a];
                    }
                    if (s_seen > 2) ++s_n;
                }
            }
            // The lamps go with their car as it is drawn - not along its speed on their own: slid into its place, or worked
            // out less often, it was somewhere else and its lights ran ahead of it in jumps.
            const std::size_t lamps = (std::min)({ai_lamps_n, ai_lamps_car.size(), ai_lamps_body.size() / 3, ai_lamps_base.size() / 10});
            for (std::size_t i = 0; i < lamps; ++i) {
                const auto it = ai_traffic_cars.find(ai_lamps_car[i]);
                if (it == ai_traffic_cars.end() || it->second.drawn.empty()) continue;
                const auto& car = it->second;
                // (the far ones are of the step before: first to where the car stood after the last one)
                float d[3] = {car.px - ai_lamps_body[i * 3], car.py - ai_lamps_body[i * 3 + 1], car.pz - ai_lamps_body[i * 3 + 2]};
                if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > 30.f * 30.f) continue; // (put somewhere else: its next picture has both)
                XMFLOAT4X4 m;
                XMStoreFloat4x4(&m, XMMatrixTranslation(ai_lamps_base[i * 10] + d[0], ai_lamps_base[i * 10 + 1] + d[1], ai_lamps_base[i * 10 + 2] + d[2]));
                ai_car_carry(car, m);
                ai_lamps[i * 10] = m._41, ai_lamps[i * 10 + 1] = m._42, ai_lamps[i * 10 + 2] = m._43;
            }
        };
        // one car's meshes where its picture has them
        const auto pose_put = [&](AiTrafficCar& car, const AiPose& p) {
            const std::size_t all = car.chunks.size();
            // (what moves by itself goes on from where it is drawn; after a longer while it is just there)
            const bool on = car.base.size() == all && s_shown - car.base_at < 0.06;
            std::vector<XMFLOAT4X4> was;
            if (on) {
                was = car.base;
                for (std::size_t k = 0; k < all; ++k)
                    if (car.turns[k]) XMStoreFloat4x4(&was[k], ai_mesh_between(car.from[k], car.base[k], car.blend));
            }
            car.base.assign(all, XMFLOAT4X4{});
            car.turns.assign(all, 0);
            car.from = std::move(was);
            car.any_turn = false;
            car.blend = 0.f;
            car.from_t = ai_play_t;
            car.base_at = (std::max)(s_shown, ai_play_t + 0.01);
            car.base_new = true;
            // [viewpoint] by the view: the car followed from its cab or saloon (follow views driver / passenger)
            // is seen from inside (bit 2); every other AI car - and the followed one from behind or outside - as
            // OMSI shows AI vehicles (bit 4: simplified saloons, no cab gauges)
            const int vp_bit = ((p.id == ai_follow_id && (ai_follow_cam == 1 || ai_follow_cam == 3)) || (ai_ride_id && p.id == ai_ride_id)) ? 2 : 4;
            const std::size_t count = (std::min)(car.chunks.size(), p.shows.size());
            for (std::size_t k = 0; k < count; ++k) {
                const std::size_t ch = car.chunks[k];
                if (ch == kNoChunk) continue;
                const char vpm = k < car.hide.size() ? car.hide[k] : 0;
                // (a mesh not shown is not moved either: each move has the renderer look at it again)
                if (p.shows[k] != 1 || car.wait_paint || (vpm != 0 && (vpm & vp_bit) == 0)) {
                    renderer.set_chunk_visible(ch, false);
                    continue;
                }
                XMFLOAT4X4& m = car.base[k];
                std::memcpy(&m, &p.m[k * 16u], sizeof(m));
                if (on && car.from[k]._44 != 0.f) {
                    const float *a = &m._11, *b = &car.from[k]._11;
                    float off = 0.f;
                    for (int q = 0; q < 16; ++q) off = (std::max)(off, std::fabs(a[q] - b[q]));
                    if (off > 1e-4f) car.turns[k] = 1, car.any_turn = true;
                }
                renderer.set_chunk_visible(ch, true);
            }
        };
        // The cars the picture had no time for, a millisecond and a half of them with each of the next ones (a car whole:
        // no bus torn in two).
        const auto pose_rest = [&]() {
            const auto t0 = std::chrono::steady_clock::now();
            while (!ai_pose_left.empty()) {
                const AiPose& p = ai_pictures[ai_picture].cars[ai_pose_left.back()];
                ai_pose_left.pop_back();
                const auto it = ai_traffic_cars.find(p.id);
                if (it == ai_traffic_cars.end() || it->second.dress_k >= 0 || it->second.chunks.empty()) continue;
                pose_put(it->second, p);
                if (std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(1500)) break;
            }
        };
        // Steps of a 60th of a second or longer, whatever the frame rate (openOMSI's own are 0.02 s): in those of a
        // 200 fps frame a standing car never gathered the speed to move off, and queues stood through green lights.
        if (s_owed_dt < 0.0155f) {
            pose_rest();
            ai_move_on();
            ai_follow_frame(), transit_pin();
            return;
        }
        if (!ai_tick.settled()) {
            pose_rest();
            ai_move_on();
            ai_follow_frame(), transit_pin();
            return;
        }
        if (ai_picture_due) { // (what the step has left to be drawn)
            ai_picture_due = false;
            ai_picture ^= 1;
            ai_pose_left.clear();
        }
        // what the player's bus needs of the traffic till the next step is done
        if (ai_traffic && omsi_bus) {
            ai_boxes_snap.resize(8 * 2048);
            ai_boxes_snap.resize(8 * oo_traffic_boxes(ai_traffic, ai_boxes_snap.data(), 2048));
            // (the cars it meets, with their speed and weight, and the hits they got from it)
            oo_meet_traffic(omsi_bus->oo, ai_traffic, panel.imgui_state().col_bus_ai ? 1 : 0);
            static const bool s_tilt = std::getenv("OMSI_TRACE_AI_TILT") != nullptr;
            for (int i = 0, nc = s_tilt ? oo_traffic_car_count(ai_traffic) : 0; i < nc; ++i) {
                std::array<float, 16> m{};
                if (!oo_traffic_car_body(ai_traffic, i, m.data())) continue;
                // (test: OMSI_TRACE_AI_TILT=1 names every car leaning more than 20 degrees)
                static int s_tilt_n = 0;
                if (s_tilt && m[15] == 1.f && m[10] < 0.94f && ++s_tilt_n % 30 == 1)
                    log::info("AI_TILT up.z=" + std::to_string(m[10]) + " at (" + std::to_string(m[12]) + "," +
                              std::to_string(m[13]) + "," + std::to_string(m[14]) + ")");
            }
        }
        s_shown = s_covers;
        oo_smooth_arrived(ai_smooth.get(), s_clock, s_shown);
        s_covers = s_clock;
        {
            const float pace = (std::min)(1.f, 0.24f / (std::max)(s_step_real, 0.01f));
            s_pace += (pace - s_pace) * (pace < s_pace ? 0.5f : 0.25f);
            if (s_pace > 0.995f) s_pace = 1.f;
            s_step_real = 0.f;
        }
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
        if (!ai_sim) {
            // (made on a worker: it reads the map's ailists and loads every AI vehicle type - a third of a second
            //  and more of a frozen editor when done here)
            static std::future<OoTraffic*> s_creating;
            static std::string s_creating_for; // (the map's folder: another one may be open by the time it is made)
            static double s_none_until = 0.0;
            const auto u8 = cfg.global.root.u8string();
            std::string dir(u8.begin(), u8.end());
            // (test hook: another folder's ailists.cfg / unsched_vehgroups.txt - other vehicles on the same map)
            if (const char* td = std::getenv("FEDITOR_TEST_AI_DIR"); td && *td) dir = td;
            if (!s_creating.valid()) {
                if (glfwGetTime() < s_none_until && s_creating_for == dir) return;
                const float radius = ai_traffic_radius;
                s_creating_for = dir;
                s_creating = std::async(std::launch::async, [dir, want, radius, own = two_wheels_assets()]() {
                    if (!own.empty()) (void)oo_two_wheels_install(own.c_str());
                    return oo_traffic_create(dir.c_str(), want, radius, 0);
                });
                return;
            }
            if (s_creating.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            OoTraffic* const made = s_creating.get();
            if (s_creating_for != dir) { // (of the map left meanwhile)
                if (made) omsi::JobSystem::global().submit([made]() { oo_traffic_destroy(made); });
                return;
            }
            if (!made) {
                s_none_until = glfwGetTime() + 30.0;
                log::warn("ai traffic: none could be made for " + omsi::path_text(cfg.global.root.filename()) + " (see the lines above), again in 30 s");
                return;
            }
            ai_sim = made;
            ai_stop_sides_sent.clear();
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
            oo_traffic_set_target(ai_traffic, want, ai_traffic_radius);
        }
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const double now = glfwGetTime();
        // edited roads / crossings: their lanes again, so that the traffic drives what is there now
        if (now - ai_traffic_live_t > (ai_old_way ? 0.35 : 0.09) || ai_live_all_soon) {
            ai_traffic_live_t = now;
            const bool all = ai_old_way || ai_live_all_soon;
            // (it looks at nothing while lanes wait to go over or the streaming has the lists: then with the next picture)
            if (ai_lanes_due.descs.empty() && ai_lanes_go.empty() && !stream_lists_job) ai_live_all_soon = false;
            ai_traffic_live_refresh(all);
        }
        if (ai_lanes_due.descs.empty()) ai_lanes_due_t = now;
        else if (now - ai_lanes_due_t > 1.5) ai_lanes_over(ex, ey); // (the view went elsewhere before the place was done)
        // new lanes around the ring of points, a cell again when the map grew since it was fed (what was edited first)
        if (!ai_feed_soon.empty()) {
            const auto [px, py] = ai_feed_soon.front();
            if (!ai_traffic_feed(px, py, std::size_t{40})) ai_feed_soon.pop_front();
        } else if (now - ai_traffic_feed_t > 0.25) {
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
                    ai_traffic_feed_t = now - 0.23;
                }
                break; // (one a quarter second: a network build is a few milliseconds on X10 Berlin)
            }
            if (ai_traffic_fed_cells.size() > 4096) ai_traffic_fed_cells.clear();
        }
        // (once the feeding has been quiet for a moment: an end may only wait for its neighbour)
        if (ai_bridge_seen != ai_lane_ends.size()) {
            ai_bridge_seen = ai_lane_ends.size();
            ai_bridge_t = now;
        } else if (now - ai_bridge_t > 1.5 && ai_lanes_due.descs.empty() && ai_lanes_go.empty()) {
            if (!stream_busy() || now - ai_bridge_t > 4.0) {
                ai_bridge_t = now;
                if (ai_bridge_ends(ex, ey)) ai_lanes_over(ex, ey);
            }
        }
        ai_lap(1);
        // the player's bus: its front section's box and every coupled section's (the traffic sees the whole
        // articulated bus, not a 12 m box around its front)
        ai_tow_step(ai_traffic);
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
                const auto rears = bus_rear_boxes(*omsi_bus);
                const int nc = oo_traffic_car_count(ai_traffic);
                for (int i = 0; i < nc; ++i) {
                    std::uint64_t cid = 0;
                    int mc = 0;
                    float b16[16];
                    if (!oo_traffic_car(ai_traffic, i, &cid, &mc) || !oo_traffic_car_body(ai_traffic, i, b16)) continue;
                    const float dx = b16[12] - cx, dy = b16[13] - cy;
                    const float along = dx * fx2 + dy * fy2, side = dx * fy2 - dy * fx2;
                    // (the car's own half size, about 2.5 x 1 m, counts too)
                    bool in = std::fabs(along) < hl + 2.5f && std::fabs(side) < hw + 1.f;
                    for (std::size_t r = 0; r < rears.size() && !in; ++r) { // (nor in its rear sections)
                        const double sn = std::sin(rears[r].heading), cs = std::cos(rears[r].heading), rx = b16[12] - rears[r].center.x, ry = b16[13] - rears[r].center.y;
                        in = std::fabs(rx * sn + ry * cs) < rears[r].half.y + 3.5 && std::fabs(rx * cs - ry * sn) < rears[r].half.x + 2.0;
                    }
                    if (in) under.push_back(cid);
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
            oo_traffic_set_screen(ai_traffic, static_cast<float>(fbh));
        }
        // (on its own thread with a bus of yours too: it takes the bus's outline above and does not touch it again. Here
        //  it held the picture up for 2 ms, in the worst frames for 13)
        oo_traffic_set_night(ai_traffic, ai_traffic_night ? 1 : 0);
        {
            const auto& wet = omsi::sky::weather_preset(panel.imgui_state().weather_id);
            oo_traffic_set_rain(ai_traffic, wet.precip == 0 ? 0.f : (std::min)(1.f, 0.4f + 0.6f * wet.precip_intensity));
        }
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
        ai_traffic_pump_protos(ai_picked_id != 0 && !ai_pick_shown ? 2.0 : ai_old_way ? 3.0 : 1.2);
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
        const AiPicture& pic = ai_pictures[ai_picture];
        // where car `id`, the traffic's i-th, is in the picture (cars taken off since moved the others up); pic.n: nowhere
        std::size_t pose_shift = 0;
        const auto pose_of = [&](std::uint64_t id, int i) {
            std::size_t q = static_cast<std::size_t>(i) + pose_shift;
            if (q < pic.n && pic.cars[q].id == id) return q;
            for (q = 0; q < pic.n && pic.cars[q].id != id; ++q) {}
            if (q < pic.n && q >= static_cast<std::size_t>(i)) pose_shift = q - static_cast<std::size_t>(i);
            return q;
        };
        using clk = std::chrono::steady_clock;
        const auto ms_since = [](clk::time_point t) { return std::chrono::duration<double, std::milli>(clk::now() - t).count(); };
        double lamp_ms = 0.0, pose_ms = 0.0, dress_ms = 0.0, paint_ms = 0.0; // spent on each in this picture
        const std::size_t pose_first = n > 0 ? ai_pose_from % static_cast<std::size_t>(n) : 0;
        bool pose_over = false;
        static unsigned s_paint_round = 1; // (every waiting car once, over as many pictures as it takes)
        static double s_paint_round_t = 0.0;
        bool paint_left = false;
        bool dressed_one = false; // (one new car's meshes a frame: a few milliseconds each)
        for (int turn_i = 0; turn_i < n; ++turn_i) {
            const int i = static_cast<int>((static_cast<std::size_t>(turn_i) + pose_first) % static_cast<std::size_t>(n));
            std::uint64_t id = 0;
            int mc = 0;
            if (!oo_traffic_car(ai_traffic, i, &id, &mc)) continue;
            auto& car = ai_traffic_cars[id];
            car.seen = true;
            ai_lap(5);
            const std::size_t pose_i = pose_of(id, i);
            if (pose_i >= pic.n) continue; // (just put there: with the next step)
            const AiPose& pose = pic.cars[pose_i];
            if (const std::size_t parts = pose.parts.size() / 16; parts > 0 && s_shown > car.at) {
                car.at = s_shown;
                car.px = pose.body[12], car.py = pose.body[13], car.pz = pose.body[14];
                car.tail = pose.tail;
                car.stood.resize(parts);
                std::memcpy(car.stood.data(), pose.parts.data(), parts * sizeof(XMFLOAT4X4));
                oo_smooth_push(ai_smooth.get(), s_shown, id, pose.parts.data(), static_cast<std::int32_t>(parts));
            }
            if ((car.chunks.empty() || car.dress_k >= 0) && mc > 0) {
                if (dressed_one && id != ai_picked_id) continue; // (the picked bus not behind every car of its new place)
                const auto dress_t0 = clk::now();
                if (car.parts.empty()) // (its meshes come part by part)
                    for (int k = 0; k < mc; ++k)
                        if (oo_traffic_car_part_file(ai_traffic, i, k, buf, sizeof(buf)) && (car.parts.empty() || car.parts.back() != buf))
                            car.parts.emplace_back(buf);
                bool parts_ready = true;
                if (car.chunks.empty())
                    for (const auto& part : car.parts) { // (all of them asked for at once)
                        const int stt = ai_traffic_proto(part).state;
                        parts_ready &= stt == 3 || stt == -1;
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
                    car.part_of.assign(static_cast<std::size_t>(mc), 0);
                    for (int k = 0; k < mc; ++k) car.part_of[static_cast<std::size_t>(k)] = (std::max)(0, oo_traffic_car_mesh_part(ai_traffic, i, k));
                    car.dress_k = 0;
                }
                auto& used = car.dress_used;
                const int dress_from = car.dress_k;
                bool dress_later = false;
                for (int k = dress_from; k < mc && k < static_cast<int>(car.chunks.size()); ++k) {
                    // (a millisecond of it a picture, two with the picked bus; none of it shows before all of it is there)
                    if (k > dress_from && !ai_old_way && dress_ms + ms_since(dress_t0) > (id == ai_picked_id ? 2.0 : 1.0)) {
                        car.dress_k = k;
                        dress_later = true;
                        break;
                    }
                    if (!oo_traffic_car_part_file(ai_traffic, i, k, buf, sizeof(buf))) continue;
                    const std::string part(buf);
                    auto& pr = ai_traffic_proto(part);
                    if (!pr.ok || !oo_traffic_car_mesh_file(ai_traffic, i, k, buf, sizeof(buf))) continue;
                    // its paint scheme (openOMSI picks one per car from the model's [CTC] .cti list), the files of which are
                    // looked for on a thread of the traffic's: mesh by mesh here, they made up most of 140 ms
                    char pb[4096];
                    const std::size_t pn = oo_traffic_car_paint(ai_traffic, i, k, pb, sizeof(pb));
                    if (pn == ~std::size_t{0}) {
                        car.dress_k = k;
                        dress_later = true;
                        break;
                    }
                    static std::unordered_map<std::string, std::string> s_canon; // (once each)
                    auto [cit, unknown] = s_canon.try_emplace(buf);
                    if (unknown) {
                        const auto lex = std::filesystem::u8path(buf).lexically_normal().u8string();
                        std::string& real = cit->second = ai_traffic_lower(std::string(lex.begin(), lex.end()));
                        if (const auto known = pr.assets->canon.find(real); known != pr.assets->canon.end()) {
                            real = known->second; // (the worker that read the model has asked the disk)
                        } else if (!pr.by_file.count(real)) {
                            // (the same file written another way: the only one of its name in the model. The disk, which
                            //  knows for certain, is not asked from here)
                            const auto name_of = [](const std::string& f) { return std::string_view(f).substr(f.find_last_of('\\') + 1); };
                            const std::string* only = nullptr;
                            int same = 0;
                            for (const auto& [f, chunks] : pr.by_file)
                                if (name_of(f) == name_of(real)) {
                                    only = &f;
                                    ++same;
                                }
                            if (same == 1) real = *only;
                        }
                    }
                    const std::string& file = cit->second;
                    const auto it = pr.by_file.find(file);
                    if (it == pr.by_file.end()) {
                        static std::unordered_set<std::string> s_logged_miss;
                        if (s_logged_miss.size() < 20 && s_logged_miss.insert(file).second)
                            log::info("ai traffic: DIAG no model mesh for " + file + " (part " + pr.name + ", " +
                                      std::to_string(pr.by_file.size()) + " files in its model)");
                        continue;
                    }
                    // (by coach, not by its file alone: of a train's five equal coaches only the first had meshes, the
                    //  others were gaps along the track)
                    const int nth = static_cast<std::size_t>(k) < car.part_of.size() ? car.part_of[static_cast<std::size_t>(k)] : 0;
                    std::size_t& taken = used[ai_traffic_lower(part) + '#' + std::to_string(nth)][file];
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
                        if (const auto pt = pr.pictures.find(src); pt != pr.pictures.end())
                            for (const int n : pt->second) {
                                auto p = std::find_if(car.pictures.begin(), car.pictures.end(), [&](const auto& e) { return e.n == n; });
                                if (p == car.pictures.end()) {
                                    car.pictures.emplace_back();
                                    p = car.pictures.end() - 1;
                                    p->n = n;
                                }
                                p->chunks.push_back(*cl);
                            }
                        if (const auto ft = pr.free_tex.find(src); ft != pr.free_tex.end())
                            for (const auto& [slot, var] : ft->second) {
                                auto& f = car.free_tex.emplace_back();
                                f.chunk = *cl;
                                f.slot = slot;
                                f.var = var;
                                f.base = std::filesystem::u8path(file);
                            }
                        renderer.set_chunk_size_cull_scale(*cl, 5.f); // (small parts of far cars not drawn)
                        // its mesh's [viewpoint] (OMSI: 1 outside, 2 inside, 4 AI), chosen each frame by the view:
                        // 0x40 marks a mesh that has one (0 = every view)
                        if (const auto vp = pr.viewpoint.find(src); vp != pr.viewpoint.end() && vp->second != 0) {
                            if (car.hide.size() < static_cast<std::size_t>(mc)) car.hide.assign(static_cast<std::size_t>(mc), 0);
                            car.hide[static_cast<std::size_t>(k)] = static_cast<char>(0x40 | (vp->second & 7));
                        }
                        // every slot showing a [CTCTexture] default takes the scheme's file, as Omsi.exe repaints a vehicle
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
                dress_ms += ms_since(dress_t0);
                if (dress_later) {
                    ai_lap(4);
                    continue;
                }
                car.dress_k = -1;
                car.dress_used.clear();
                car.dressed_t = now;
                car.wait_paint = !ai_old_way && !car.paint.empty() && id != ai_picked_id;
                // (diagnostics, FEDITOR_AI_DIAG: per type once, how many of its meshes the openOMSI vars hide)
                static const bool s_diag = std::getenv("FEDITOR_AI_DIAG") != nullptr;
                static std::unordered_set<std::string> s_logged_vis;
                if (s_diag && oo_traffic_car_part_file(ai_traffic, i, 0, buf, sizeof(buf)) && s_logged_vis.size() < 60 &&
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
                                hidden_names += std::string(" ") + omsi::path_utf8(std::filesystem::u8path(fb).filename());
                        } else ++none;
                    }
                    int chunks = 0;
                    for (const auto c : car.chunks) chunks += c != kNoChunk;
                    log::info("ai traffic: DIAG type " + omsi::path_utf8(std::filesystem::u8path(buf).filename()) + ": " +
                              std::to_string(mc) + " meshes, " + std::to_string(chunks) + " with a model chunk, shown " +
                              std::to_string(shown) + " hidden " + std::to_string(hidden) + hidden_names);
                    for (std::size_t k = 0; k < car.chunks.size() && k < 10; ++k)
                        if (car.chunks[k] != kNoChunk)
                            log::info("ai traffic: DIAG   " + renderer.chunk_debug_line(car.chunks[k]));
                }
            }
            ai_lap(4);
            // (a millisecond of them a picture: the other cars' with the next ones)
            const bool lamps = now - car.lamps_t > 0.15 && lamp_ms < 1.0;
            // (all the cars waiting for their paint, looked at in every picture, took 8 to 10 ms of each for as long as
            //  the disk needed: 12 times a second at most, each in its turn, half a millisecond of them a picture)
            const bool paint_due = !lamps && car.wait_paint && car.paint_round != s_paint_round;
            const bool paint_now = lamps || (paint_due && paint_ms < 0.5);
            if (paint_now) car.paint_round = s_paint_round;
            else paint_left |= paint_due;
            if (lamps) car.lamps_t = now;
            const auto lamps_t0 = clk::now();
            // paint: the scheme's texture decodes on a worker; the slot shows its own until then (looked at on
            // the lamp tick, not every frame: one texture goes up a frame, the rest of the cars only wait)
            for (auto pit = car.paint.begin(); paint_now && pit != car.paint.end();) {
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
                        if (!e.job->img && !e.job->text.empty()) { // (its font was still being read: asked again)
                            e.job.reset();
                            continue;
                        }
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
            // the matrix displays its script draws dot by dot, and its side signs (a file it names): near by only, looked at
            // twice a second, the work on a worker, one of them up to the GPU a picture over all cars
            if (lamps && (!car.pictures.empty() || !car.free_tex.empty()) &&
                (id == ai_follow_id || std::hypot(pose.body[12] - ex, pose.body[13] - ey) < 160.f)) {
                static std::uint64_t s_pic_frame = ~0ull;
                static std::vector<std::uint8_t> s_px;
                const auto room = [&] {
                    if (s_pic_frame == s_pose_frame) return false;
                    s_pic_frame = s_pose_frame;
                    return true;
                };
                for (auto& p : car.pictures) {
                    if (p.work) {
                        if (!p.work->done.load(std::memory_order_acquire)) continue;
                        if (p.work->pic && p.up < p.chunks.size()) {
                            if (room() && renderer.set_chunk_script_picture(p.chunks[p.up], p.n, p.work->pic)) ++p.up;
                            if (p.up < p.chunks.size()) continue;
                        }
                        p.work.reset();
                    }
                    if (now - p.t < 0.5) continue;
                    p.t = now;
                    s_px.resize(std::size_t{4} * 2048 * 1024);
                    std::uint32_t w = 0, h = 0;
                    const std::size_t got = oo_traffic_car_script_texture(ai_traffic, i, p.n, p.ever ? 0 : 1, s_px.data(), s_px.size(), &w, &h);
                    if (got == 0) continue;
                    p.ever = true;
                    p.up = 0;
                    p.work = std::make_shared<AiTrafficCar::Work>();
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
                for (auto& f : car.free_tex) {
                    if (f.work) {
                        if (!f.work->done.load(std::memory_order_acquire)) continue;
                        // (an empty name, or a file that is not there: the slot's own texture)
                        if (!renderer.chunk_freetex_variant_ready(f.chunk, f.slot, f.work->file)) {
                            if (room()) (void)renderer.set_chunk_freetex_variant(f.chunk, f.slot, f.work->file);
                            continue;
                        }
                        (void)renderer.set_chunk_freetex_variant(f.chunk, f.slot, f.work->file);
                        f.work.reset();
                    }
                    char nb[600];
                    const std::size_t nn = oo_traffic_car_texttex_string(ai_traffic, i, f.var.c_str(), nb, sizeof(nb));
                    const std::string_view name(nb, (std::min)(nn, sizeof(nb) - 1));
                    if (name == f.shown) continue;
                    f.shown = name;
                    f.work = std::make_shared<AiTrafficCar::Work>();
                    omsi::JobSystem::global().submit(
                        [work = f.work, name = f.shown, base = f.base, root = cfg.omsi_root]() {
                            try {
                                if (!name.empty())
                                    if (const auto p = gfx::dx12::resolve_texture_path(base, name, root)) work->file = *p;
                            } catch (...) {
                            }
                            work->done.store(true, std::memory_order_release);
                        },
                        omsi::JobSystem::Priority::Low);
                }
            }
            if (lamps && pose.all) {
                // its lamps (head / brake / blinker textures) and light maps follow its script variables
                const auto car_var = [&](const std::string& name) { return oo_traffic_car_var(ai_traffic, i, name.c_str(), 0.f); };
                for (std::size_t k = 0; k < car.chunks.size() && k < pose.shows.size(); ++k) {
                    const std::size_t ch = car.chunks[k];
                    if (ch == kNoChunk || pose.shows[k] != 1) continue;
                    if (const auto* chg = car.changes[k]) vehicle_apply_changes(ch, *chg, car.mc_state[k], car_var);
                    if (renderer.chunk_has_uv_vars(ch)) renderer.apply_chunk_uv_vars(ch, car_var);
                }
            }
            if (paint_now) (lamps ? lamp_ms : paint_ms) += ms_since(lamps_t0);
            if (!pose.all || car.chunks.empty()) continue;
            if (id != ai_follow_id && !ai_old_way && pose_ms > 1.5) {
                if (!pose_over) ai_pose_from = static_cast<std::size_t>(i); // (these first the next time)
                pose_over = true;
                ai_pose_left.push_back(pose_i);
                continue;
            }
            const auto pose_t0 = clk::now();
            pose_put(car, pose);
            pose_ms += ms_since(pose_t0);
        }
        if (!paint_left && now - s_paint_round_t > 0.08) {
            ++s_paint_round;
            s_paint_round_t = now;
        }
        ai_lap(5);
        for (auto it = ai_traffic_cars.begin(); it != ai_traffic_cars.end();) {
            if (it->second.seen) {
                ++it;
                continue;
            }
            for (const auto ch : it->second.chunks)
                if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
            oo_smooth_forget(ai_smooth.get(), it->first);
            it = ai_traffic_cars.erase(it);
        }
        if (now - ai_traffic_log_t > 10.0) {
            ai_traffic_log_t = now;
            if (oo_traffic_stats(ai_traffic, buf, sizeof(buf)))
                log::info(std::string("ai traffic: ") + buf + " asked=" + std::to_string(want) + " longest_step_ms=" +
                          std::to_string(static_cast<int>(ai_step_ms.exchange(0.0))) + " ground_asks=" + std::to_string(ai_ground_asks.exchange(0)));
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
        ai_lamps_n = pic.lamps_n;
        ai_lamps.resize(kAiLampCap * 10);
        std::copy_n(pic.lamps.begin(), ai_lamps_n * 10, ai_lamps.begin());
        ai_lamps_car.assign(pic.lamps_car.begin(), pic.lamps_car.begin() + static_cast<std::ptrdiff_t>(ai_lamps_n));
        ai_lamps_body.assign(pic.lamps_body.begin(), pic.lamps_body.begin() + static_cast<std::ptrdiff_t>(ai_lamps_n * 3));
        ai_lamps_base.assign(ai_lamps.begin(), ai_lamps.begin() + static_cast<std::ptrdiff_t>(ai_lamps_n * 10));
        ai_move_on();
        // the camera on the followed vehicle after the cars are where this picture has them, with every picture
        ai_follow_frame(), transit_pin();
        if (OoTraffic* const sim = ai_traffic) {
            AiPutJob* const put = ai_put_job.on && !ai_put_job.done ? &ai_put_job : nullptr;
            std::atomic<double>* const worst = &ai_step_ms;
            const std::vector<std::shared_ptr<AiLanesDue>> lanes = std::move(ai_lanes_go);
            ai_lanes_go.clear();
            AiPicture* const next = &ai_pictures[ai_picture ^ 1];
            const AiPicture* const last = &ai_pictures[ai_picture];
            const AiEye eye{ex, ey, ez, vfx, vfy, vfz, ai_follow_id, s_pose_frame,
                            static_cast<float>(ai_life.near_m), ai_old_way ? 1u : static_cast<std::uint32_t>(ai_life.every), mirrors};
            ai_picture_due = true;
            const auto* const people = people_before && people_before() ? &people_step : nullptr;
            ai_tick.start([=] {
                const auto t0 = std::chrono::steady_clock::now();
                for (const auto& l : lanes) ai_lanes_add(sim, *l, ex, ey);
                if (put) {
                    const std::uint64_t id =
                        put->ent.empty() ? oo_traffic_service_bus_stations(sim, "", put->x, put->y, put->stops.data(), put->stops.size() / 4,
                                                                           put->line.c_str(), put->terminus.c_str())
                                         : oo_traffic_service_bus(sim, put->file.c_str(), put->ent.data(), put->ent.size() / 2, put->stops.data(),
                                                                  put->stops.size() / 4, put->line.c_str(), put->terminus.c_str());
                    if (id != kAiPutWait) { // (else its vehicle is still being read: asked again with the next step)
                        if (id != 0)
                            (void)oo_traffic_bus_trip(sim, id, put->text.ids.data(), put->text.times.data(), put->text.names.c_str(),
                                                      put->text.ids.size(), put->line.c_str(), put->terminus.c_str(), put->owed.empty() ? 0 : 1);
                        put->id = id;
                        put->done = true;
                    }
                }
                // (what a long step left behind is caught up with in short ones)
                const int steps = (std::max)(1, static_cast<int>(std::ceil(dt / 0.05f)));
                for (int k = 0; k < steps; ++k) oo_traffic_tick(sim, dt / static_cast<float>(steps), ex, ey, ez, fx, fy, nullptr, tick_hour);
                if (people) (*people)(sim, dt);
                ai_pose_fill(sim, *next, *last, eye);
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                if (ms > worst->load()) worst->store(ms);
            });
        }
    };
