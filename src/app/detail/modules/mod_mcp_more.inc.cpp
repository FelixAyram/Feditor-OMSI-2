    // ---------------------------------------------------------------------------------------------------------------
    // More tools for an AI that connects (after mod_assistant_mcp, whose hooks it fills): a whole map made from a request,
    // a house from its measures, details for an object, the place seen from above, pictures with their hour and weather, a
    // test drive, the log, and a vehicle's numbers in a copy of one's own.
    //   What takes long is done by a worker or over many frames; what writes a file or changes the map goes through the
    //   Assistant's plan and its "Aplicar" like the rest. Nothing outside OMSI's folder is read nor written by request.
    // ---------------------------------------------------------------------------------------------------------------
    namespace obld = omsi::own_building;
    namespace vtune = omsi::vehicle_tune;
    enum IaMoreStep { iam_work = 100, iam_scene, iam_shot };
    struct IaMoreWork { // a worker's: nobody else looks at it until it is done
        std::atomic<bool> done{false};
        std::string error, jpeg;
        mcp::Json told = mcp::Json::make_object();
        obld::Building what;
        obld::Made made;
        std::vector<routegen::LineVariant> lines;
    };
    static bool s_iam_map = false; // the map being made was asked for by an AI (it outlives the map that is open)
    struct IaMore {
        std::shared_ptr<IaMoreWork> work;
        std::vector<vtune::File> files;
        struct Scene { // as the person had it
            bool on = false, running = false;
            float hour = 0.f;
            int month = 1, day = 1, weather = 0;
        } scene;
        struct Drive {
            enum Step { none, loading, spawning, starting, driving, over } step = none;
            std::string id, file, why;
            std::chrono::steady_clock::time_point since{};
            bool ours = false, story = false; // story: it was on, and waits meanwhile (the test earns nothing and breaks nothing)
            std::optional<float> heading;
            int seconds = 45, quiet = 0;
            std::vector<float> ms;
            double took = 0, metres = 0, still = 0, gpu = 0;
            float fastest = 0.f, x = 0.f, y = 0.f;
            std::uintmax_t log_from = 0;
            mcp::Json told;
        } drive;
        int runs = 0;
    } iam;

    auto iam_start = [&](std::function<void(IaMoreWork&)> f) {
        auto w = std::make_shared<IaMoreWork>();
        iam.work = w;
        std::thread([w, f = std::move(f)] {
            try {
                f(*w);
            } catch (const std::exception& e) {
                w->error = e.what();
            } catch (...) {
                w->error = "?";
            }
            w->done.store(true, std::memory_order_release);
        }).detach();
    };
    auto iam_since = [](std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); };
    // "Vehicles\...\x.bus" -> its path ("": not one of OMSI's)
    auto iam_vehicle = [&](const std::string& text) -> std::filesystem::path {
        const auto p = std::filesystem::path(omsi::utf8_to_wide(text)).lexically_normal();
        if (p.empty() || p.has_root_path() || p.native().find(L':') != std::wstring::npos) return {};
        for (const auto& part : p)
            if (part == L"..") return {};
        if (_wcsicmp(p.begin()->c_str(), L"Vehicles") != 0 || (_wcsicmp(p.extension().c_str(), L".bus") != 0 && _wcsicmp(p.extension().c_str(), L".ovh") != 0)) return {};
        std::error_code ec;
        auto full = as_root() / p;
        full.make_preferred();
        return std::filesystem::is_regular_file(full, ec) ? full : std::filesystem::path{};
    };
    // What the log says from there on. Whose PC it is stays out of it.
    auto iam_log = [&](std::uintmax_t from, bool all, const std::string& text, std::size_t most, std::size_t* found) {
        std::vector<std::string> v;
        log::flush();
        std::error_code ec;
        const auto path = log::log_path();
        const auto size = std::filesystem::file_size(path, ec);
        std::ifstream f(path, std::ios::binary);
        if (ec || !f) return v;
        constexpr std::uintmax_t kMost = 4u * 1024 * 1024;
        const auto at = size > kMost ? (std::max)(from, size - kMost) : from;
        f.seekg(static_cast<std::streamoff>((std::min)(at, size)));
        std::string root = omsi::path_utf8(as_root()), l;
        for (char& c : root)
            if (c == '/') c = '\\';
        std::unordered_map<std::string, int> seen;
        std::size_t n = 0;
        if (at > from) std::getline(f, l); // (cut in two)
        while (std::getline(f, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            const auto e = l.find("] [");
            if (l.empty() || l[0] != '[' || e == l.npos || e + 3 >= l.size()) continue;
            if (!all && l[e + 3] != 'E' && l[e + 3] != 'W') continue;
            if (!text.empty() && asst::fold(l).find(text) == std::string::npos) continue;
            ++n;
            std::string s = l.substr(e + 2);
            for (std::size_t i; !root.empty() && (i = s.find(root)) != s.npos;) s.erase(i, root.size());
            for (std::size_t i = 0; (i = s.find("\\Users\\", i)) != s.npos; i += 7) {
                const auto end = s.find('\\', i + 7);
                s.replace(i + 7, (end == s.npos ? s.size() : end) - i - 7, "...");
            }
            if (s.size() > 300) s.resize(300);
            if (!all && seen[s]++) continue; // (the same one again)
            v.push_back(std::move(s));
            if (v.size() > most) v.erase(v.begin());
        }
        if (found) *found = n;
        return v;
    };
    auto iam_list = [&](const std::vector<std::string>& v) {
        auto l = mcp::Json::make_array();
        for (const auto& s : v) l.push_back(ia_str(s));
        return l;
    };

    // ---- the hour and the weather, for a while ----
    auto iam_scene_back = [&]() {
        auto& q = iam.scene;
        if (!std::exchange(q.on, false)) return;
        auto& st = panel.imgui_state();
        st.sim_hour = q.hour, st.sim_month = q.month, st.sim_day = q.day, st.weather_id = q.weather, st.time_running = q.running;
    };
    auto iam_scene_set = [&](const mcp::Json& a) -> std::string {
        if (!a.find("hour") && !a.find("month") && !a.find("day") && !a.find("weather")) return {};
        if (net_play.before.on) return "The hour and the weather are those of the host of the game being played.";
        auto& st = panel.imgui_state();
        auto& q = iam.scene;
        if (!q.on) q = {true, st.time_running, st.sim_hour, st.sim_month, st.sim_day, st.weather_id};
        if (a.find("hour")) st.sim_hour = a.get("hour").as_float(), st.time_running = false;
        if (a.find("month")) st.sim_month = a.get("month").as_int();
        if (a.find("day")) st.sim_day = a.get("day").as_int();
        static constexpr const char* kSky[] = {"clear", "cloudy", "rain", "snow", "fog", "storm"};
        for (int i = 0; i < 6; ++i)
            if (a.get("weather").as_string() == kSky[i]) st.weather_id = i;
        return {};
    };

    // ---- a map being made ----
    auto iam_map_how = [&](const routegen::Snapshot& s) {
        auto r = mcp::Json::make_object();
        r.set("state", ia_str(s.running ? "working" : s.failed ? "failed" : s.cancelled ? "cancelled" : s.done ? "done" : "none"));
        if (!s.stage.empty()) r.set("stage", ia_str(s.stage));
        if (!s.error.empty()) r.set("error", ia_str(s.error));
        r.set("tiles_done", mcp::Json::make_number(s.tiles_done)), r.set("tiles", mcp::Json::make_number(s.tiles_total));
        if (s.done) {
            r.set("streets", mcp::Json::make_number(s.streets)), r.set("crossings", mcp::Json::make_number(s.crossings)), r.set("houses", mcp::Json::make_number(s.houses));
            r.set("trees", mcp::Json::make_number(s.trees)), r.set("stops", mcp::Json::make_number(s.stops)), r.set("lines", mcp::Json::make_number(s.lines));
        }
        if (!s.notes.empty()) r.set("notes", iam_list(s.notes));
        if ((s.done || s.openable) && !s.global_cfg.empty()) r.set("folder", ia_str(omsi::path_utf8(s.global_cfg.parent_path().filename())));
        r.set("can_be_opened", ia_yes(s.done || s.openable));
        return r;
    };

    // ---- the place from above ----
    auto iam_reference = [&](const mcp::Json& a) -> std::string { // "": a worker is at it
        using P = map::SatelliteProvider;
        const auto c = ia_around(a);
        const float size = a.find("size") ? a.get("size").as_float() : 120.f, half = size * 0.5f;
        double s = 0, w = 0, n = 0, e = 0;
        if (!sv_geo(c[0] - half, c[1] - half, s, w) || !sv_geo(c[0] + half, c[1] + half, n, e)) return "This map has no place on Earth set, so there is no photo of it. The person can set it in Feditor (coordenadas del mapa).";
        map::TileWgs84Bounds q{};
        q.south = s, q.north = n, q.west = w, q.east = e;
        const auto& src = a.get("source").as_string();
        // (Google's and Bing's, which the person may have chosen to see on the screen, are not taken to hand over: the ones
        //  without a key have no official access, and Google's terms do not let its pictures be used this way)
        P from = geo_settings.satellite_provider == P::GcbaAerial2017 || geo_settings.satellite_provider == P::MapTiler ? geo_settings.satellite_provider : P::EsriWorldImagery;
        if (!src.empty()) from = src == "buenos_aires" ? P::GcbaAerial2017 : src == "maptiler" ? P::MapTiler : src == "openstreetmap" ? P::OpenStreetMap : P::EsriWorldImagery;
        if (from == P::GcbaAerial2017 && !map::bounds_in_caba(q)) {
            if (!src.empty()) return "That source has only the city of Buenos Aires.";
            from = P::EsriWorldImagery;
        }
        const auto key = map::aerial_key_saved(from);
        if (from == P::MapTiler && key.empty()) {
            if (!src.empty()) return "The person has not given a MapTiler key in Feditor.";
            from = P::EsriWorldImagery;
        }
        std::vector<std::array<float, 3>> spots;
        for (const auto& p : a.get("colors_at").items()) spots.push_back({p.get("x").as_float(), p.get("y").as_float(), p.find("radius") ? p.get("radius").as_float() : 1.5f});
        const int n_run = ++iam.runs;
        iam_start([=, credit = std::string(from == P::GcbaAerial2017 ? "Gobierno de la Ciudad de Buenos Aires" : from == P::MapTiler ? "MapTiler, OpenStreetMap contributors" : from == P::OpenStreetMap ? "OpenStreetMap contributors" : "Esri World Imagery (Esri, Maxar, Earthstar Geographics and the GIS User Community)")](IaMoreWork& k) {
            std::error_code ec;
            const auto jpg = std::filesystem::temp_directory_path(ec) / ("feditor_ref_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(n_run) + ".jpg");
            const auto got = map::download_tile_aerial_satellite(from, q, size, 1024, jpg, key);
            routegen::Image im;
            if (got.ok) im = routegen::half_image(routegen::load_image(jpg), 1024);
            if (im.ok() && routegen::save_jpeg(jpg, im)) {
                std::ifstream f(jpg, std::ios::binary);
                k.jpeg = mcp::base64(std::string(std::istreambuf_iterator<char>(f), {}));
            }
            std::filesystem::remove(jpg, ec); // (nothing of it is kept)
            if (k.jpeg.empty()) {
                k.error = "The photo could not be had" + (got.message.empty() ? std::string(".") : ": " + got.message);
                return;
            }
            const auto num = [](double v, double by) { return mcp::Json::make_number(std::round(v * by) / by); };
            const auto pair = [&](double x, double y, double by) {
                auto v = mcp::Json::make_array();
                v.push_back(num(x, by)), v.push_back(num(y, by));
                return v;
            };
            k.told.set("middle", pair(c[0], c[1], 100)), k.told.set("size_metres", num(size, 100));
            k.told.set("top_left", pair(c[0] - half, c[1] + half, 100)), k.told.set("bottom_right", pair(c[0] + half, c[1] - half, 100));
            k.told.set("pixels", pair(im.w, im.h, 1)), k.told.set("metres_per_pixel", num(size / im.w, 10000));
            k.told.set("latitude_longitude", pair((s + n) / 2, (w + e) / 2, 1e6));
            k.told.set("up", mcp::Json::make_string("north")), k.told.set("source", mcp::Json::make_string(credit));
            k.told.set("use", mcp::Json::make_string("Only to take measures and colours from: do not reproduce it nor make textures of it."));
            auto colours = mcp::Json::make_array();
            for (const auto& p : spots) {
                const double u = (p[0] - c[0] + half) / size * im.w, v = (c[1] + half - p[1]) / size * im.h, r = (std::max)(0.5, static_cast<double>(p[2] / size * im.w));
                double sum[3]{};
                int m = 0;
                for (int y = (std::max)(0, static_cast<int>(v - r)); y <= v + r && y < im.h; ++y)
                    for (int x = (std::max)(0, static_cast<int>(u - r)); x <= u + r && x < im.w; ++x, ++m)
                        for (int b = 0; b < 3; ++b) sum[b] += im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(b)];
                char hex[16] = "";
                if (m) std::snprintf(hex, sizeof hex, "#%02x%02x%02x", static_cast<int>(sum[2] / m), static_cast<int>(sum[1] / m), static_cast<int>(sum[0] / m));
                colours.push_back(m ? mcp::Json::make_string(hex) : mcp::Json{});
            }
            if (!spots.empty()) k.told.set("colors", std::move(colours));
        });
        return {};
    };

    // ---- a test drive: goes on by itself, every frame, whether or not it is asked about ----
    auto iam_drive_end = [&](const std::string& why) {
        auto& d = iam.drive;
        if (d.step == IaMore::Drive::none || d.step == IaMore::Drive::over) return;
        const bool drove = d.step == IaMore::Drive::driving;
        d.step = IaMore::Drive::over;
        if (std::exchange(d.story, false)) story.on = story.dirty = true;
        panel.imgui_state().drive_ai_bus = false;
        iam_scene_back();
        if (omsi_bus && d.ours) {
            autopilot = BusAutopilot{};
            despawn_omsi_bus();
        } else if (omsi_bus && omsi_bus->oo) {
            autopilot = BusAutopilot{};
            oo_set_analog(omsi_bus->oo, 0, 0.f, 0.f, 0.f);
        }
        auto r = mcp::Json::make_object();
        r.set("ended", ia_str(why.empty() ? "it drove the time asked for" : why));
        if (drove && !d.ms.empty()) {
            double sum = 0;
            for (const float m : d.ms) sum += m;
            auto v = d.ms;
            std::sort(v.begin(), v.end(), std::greater<>());
            const std::size_t k = (std::max)(std::size_t{1}, v.size() / 100);
            double worst = 0;
            for (std::size_t i = 0; i < k; ++i) worst += v[i];
            r.set("seconds", ia_num(d.took)), r.set("metres", ia_num(d.metres));
            r.set("average_kmh", ia_num(d.took > 0 ? d.metres / d.took * 3.6 : 0)), r.set("fastest_kmh", ia_num(d.fastest)), r.set("seconds_standing", ia_num(d.still));
            r.set("fps", ia_num(sum > 0 ? 1000.0 * static_cast<double>(v.size()) / sum : 0)), r.set("fps_worst_1_percent", ia_num(worst > 0 ? 1000.0 * static_cast<double>(k) / worst : 0));
            r.set("longest_frame_ms", ia_num(v.front())), r.set("gpu_ms", ia_num(d.gpu / static_cast<double>(v.size())));
            r.set("finished_at", ia_xyz(d.x, d.y, 0));
        }
        std::size_t n = 0;
        const auto bad = iam_log(d.log_from, false, {}, 25, &n);
        r.set("warnings_and_errors", mcp::Json::make_number(static_cast<double>(n)));
        if (!bad.empty()) r.set("log", iam_list(bad));
        d.told = std::move(r);
        log::info("mcp: test drive over: " + std::to_string(static_cast<int>(d.metres)) + " m");
    };
    auto iam_drive_begin = [&](const mcp::Json& a) -> std::string {
        auto& d = iam.drive;
        if (bus_drive_active || coop_walk_active) return "The person is driving or walking in the map.";
        if (play_shared.on || coop.role() != omsi::coop::Role::None) return "The person is playing: a test would get in the way.";
        if (pending_bus_spawn) return "A vehicle is being loaded. Try again in a moment.";
        if (!oo_ready()) return "The vehicle simulation is not there (openOMSI did not load).";
        IaMore::Drive q;
        const auto& file = a.get("vehicle").as_string();
        if (omsi_bus && (!file.empty() || a.find("x"))) return "There is already a vehicle on the map: call it without vehicle, x nor y to test that one where it stands.";
        if (!omsi_bus) {
            if (file.empty()) return "Say which vehicle: there is none on the map.";
            const auto p = iam_vehicle(file);
            if (p.empty()) return "There is no such vehicle file.";
            q.file = omsi::path_utf8(p), q.ours = true;
        }
        if (a.find("heading")) q.heading = a.get("heading").as_float();
        if (auto why = iam_scene_set(a); !why.empty()) return why;
        q.seconds = a.get("seconds").as_int(45);
        q.id = std::to_string(++iam.runs);
        std::error_code ec;
        log::flush();
        q.log_from = std::filesystem::file_size(log::log_path(), ec);
        if (ec) q.log_from = 0;
        if (omsi_bus) as_look(omsi_bus->x, omsi_bus->y, omsi_bus->z, 40.f);
        else if (a.find("x") && a.find("y")) {
            const auto p = ia_point(a);
            as_look(p[0], p[1], ia_loaded(p[0], p[1]) ? sample_terrain_editor_xy(p[0], p[1]) : camera.target_z, 40.f);
        }
        q.step = IaMore::Drive::loading, q.since = std::chrono::steady_clock::now();
        q.story = std::exchange(story.on, false);
        d = std::move(q);
        log::info("mcp: test drive of " + std::to_string(d.seconds) + " s");
        return {};
    };
    auto iam_drive_tick = [&]() {
        using D = IaMore::Drive;
        auto& d = iam.drive;
        if (d.step == D::none || d.step == D::over) return;
        const auto go = [&](D::Step s) { d.step = s, d.since = std::chrono::steady_clock::now(); };
        const double t = iam_since(d.since);
        switch (d.step) {
        case D::loading:
            d.quiet = sa_pause_lists || stream_busy() ? 0 : d.quiet + 1;
            if ((d.quiet < 10 || t < 0.7) && t < 90.0) return;
            if (d.ours) {
                if (d.heading) bus_spawn_at = std::array<float, 3>{camera.target_x, camera.target_y, *d.heading};
                request_spawn_omsi_bus(d.file);
            }
            go(D::spawning);
            return;
        case D::spawning:
            if (omsi_bus && !pending_bus_spawn && !omsi_bus->waiting_stream) {
                if (!omsi_bus->oo) return iam_drive_end("the vehicle has no simulation: its files could not be read by openOMSI");
                bus_drive_active = true;
                panel.imgui_state().drive_ai_bus = true;
                d.x = omsi_bus->x, d.y = omsi_bus->y;
                return go(D::starting);
            }
            if (!omsi_bus && !pending_bus_spawn && t > 3.0) return iam_drive_end("the vehicle could not be loaded: " + panel.status_message());
            if (t > 120.0) iam_drive_end("the vehicle took more than two minutes to load");
            return;
        case D::starting:
            if (!omsi_bus || !bus_drive_active) return iam_drive_end("the person stopped it");
            if (autopilot.on) return go(D::driving);
            if (!panel.imgui_state().drive_ai_bus) return iam_drive_end("Feditor's driver cannot start there: " + panel.status_message());
            if (t > 30.0) iam_drive_end("Feditor's driver did not start");
            return;
        case D::driving: {
            if (!omsi_bus || !bus_drive_active) return iam_drive_end("the person stopped it");
            if (!autopilot.on) return iam_drive_end("Feditor's driver stopped: the way ended or it lost it");
            if (sim_paused) return;
            const double ms = frame_profiler.fps.last_frame_ms();
            d.ms.push_back(static_cast<float>(ms)), d.took += ms / 1000.0, d.gpu += renderer.last_gpu_timing().gpu_total_ms;
            const float step = std::hypot(omsi_bus->x - d.x, omsi_bus->y - d.y);
            if (step < 50.f) d.metres += step; // (not a jump)
            d.x = omsi_bus->x, d.y = omsi_bus->y;
            const float v = std::fabs(bus_var(*omsi_bus, "Velocity", 0.f));
            d.fastest = (std::max)(d.fastest, v);
            if (v < 1.f) d.still += ms / 1000.0;
            if (d.took >= d.seconds || t > d.seconds * 4.0 + 30.0) iam_drive_end({});
            return;
        }
        default: return;
        }
    };

    // ---- an object of one's own ----
    auto iam_object_dir = [&](const std::string& name, std::string& stem) -> std::filesystem::path {
        const auto base = as_root() / "Sceneryobjects" / "Feditor_IA";
        std::error_code ec;
        const auto first = obld::folder_name(name);
        for (int i = 1; i < 1000; ++i) {
            stem = i == 1 ? first : first + "_" + std::to_string(i);
            if (!std::filesystem::exists(base / stem, ec)) return base / stem;
        }
        return {};
    };
    auto iam_write_object = [&](const std::filesystem::path& dir, const std::string& stem, const obld::Made& made) -> std::filesystem::path { // when allowed
        if (const auto why = obld::write(dir, stem, made); !why.empty()) return ia_.failed = why, std::filesystem::path{};
        const auto sco_file = dir / (stem + ".sco");
        auto n = ia_file(sco_file);
        ia_.told.set("file", ia_str(n));
        ia_.told.set("about_the_file", ia_str("undo takes the object from the map; its file stays in that folder"));
        if (!ia_.files[0].v.empty()) ia_.files[0].v.emplace_back(n, asst::fold(n)); // (so that search_catalogue has it)
        return sco_file;
    };

    ia_more_plan = [&](const std::string& tool, const mcp::Json& a) -> std::string {
        using omsi::ui::i18n::tr_lit;
        ia_.failed.clear(), ia_.told = mcp::Json::make_object();
        char b[200];
        if (tool == "make_building") {
            std::string stem;
            const auto dir = iam_object_dir(a.get("name").as_string(), stem);
            if (dir.empty()) return "There are too many objects with that name.";
            const auto& q = iam.work->what;
            as_.lines.push_back(std::string(tr_lit("Crear un objeto propio:")) + " " + q.name);
            std::snprintf(b, sizeof b, tr_lit("%.1f x %.1f m, %d pisos, %.1f m de alto"), static_cast<double>(q.volumes[0].w), static_cast<double>(q.volumes[0].d), q.volumes[0].floors, static_cast<double>(iam.work->made.high));
            as_.lines.push_back(b);
            as_.lines.push_back(std::string(tr_lit("Carpeta nueva:")) + " " + ia_file(dir));
            std::optional<std::array<float, 2>> at;
            if (a.find("x") && a.find("y")) {
                at = ia_point(a);
                if (!ia_loaded((*at)[0], (*at)[1])) return std::string("That point") + kIaFar;
                as_.lines.push_back(tr_lit("Y ponerlo en el mapa"));
            }
            as_.extra = [&, w = iam.work, dir, stem, at, turn = a.get("turn").as_float()]() -> std::string {
                const auto f = iam_write_object(dir, stem, w->made); // (w: other requests may come while the person thinks)
                if (f.empty()) return tr_lit("No se pudo guardar el objeto.");
                if (at && !as_add(f, (*at)[0], (*at)[1], std::nullopt, turn)) ia_.failed = "the object was made but it cannot be read back";
                return tr_lit("Objeto creado: está en el catálogo, en Feditor_IA.");
            };
            return {};
        }
        if (tool == "add_details") {
            const auto* o = find_edit_obj_mut(a.get("object").as_int());
            if (!o) return "That object is not loaded.";
            std::string stem;
            const auto dir = iam_object_dir(a.get("name").as_string(), stem);
            if (dir.empty()) return "There are too many objects with that name.";
            std::vector<std::int32_t> ids;
            for (const auto& q : edit_objects)
                if (q.id == o->id || (a.get("all_like_it").as_bool() && q.sco_path == o->sco_path)) ids.push_back(q.id);
            if (ids.size() > static_cast<std::size_t>(asst::kMost)) return "There are too many objects like that loaded: " + std::to_string(ids.size()) + ".";
            as_.lines.push_back(std::string(tr_lit("Agregar detalles a:")) + " " + omsi::path_utf8(o->sco_path.filename()));
            as_count_line(tr_lit("Poner"), tr_lit("objetos"), ids.size());
            as_.lines.push_back(std::string(tr_lit("Carpeta nueva:")) + " " + ia_file(dir));
            as_.lines.push_back(tr_lit("El objeto original no se modifica"));
            as_.extra = [&, w = iam.work, dir, stem, ids]() -> std::string {
                const auto f = iam_write_object(dir, stem, w->made); // (w: other requests may come while the person thinks)
                if (f.empty()) return tr_lit("No se pudo guardar el objeto.");
                for (const auto id : ids)
                    if (const auto* q = find_edit_obj_mut(id))
                        if (as_add(f, q->position.x, q->position.y, st_height(*q), q->rotation_deg.x)) as_.put.back().rotation_deg = q->rotation_deg;
                if (as_.put.empty()) ia_.failed = "the details were made but there was nothing to put them on";
                return tr_lit("Objeto creado: está en el catálogo, en Feditor_IA.");
            };
            return {};
        }
        if (tool == "tune_vehicle") {
            as_.lines.push_back(std::string(tr_lit("Copia propia de un vehículo:")) + " " + omsi::path_utf8(iam.files.back().at.filename()));
            for (const auto& q : a.get("changes").items()) as_.lines.push_back(q.get("name").as_string() + " = " + mcp::Json::format_number(q.get("value").as_number()));
            as_.lines.push_back(tr_lit("El archivo del autor no se modifica"));
            as_.extra = [&, files = iam.files]() -> std::string {
                if (const auto why = vtune::write(files); !why.empty()) return ia_.failed = why, tr_lit("No se pudo guardar la copia.");
                std::vector<std::string> names;
                for (const auto& f : files) names.push_back(ia_file(f.at));
                ia_.told.set("vehicle", ia_str(names.back()));
                ia_.told.set("new_files", iam_list(names));
                return tr_lit("Listo: la copia ya está entre los vehículos.");
            };
            return {};
        }
        if (tool == "open_map") {
            const auto& f = a.get("folder").as_string();
            const auto p = std::filesystem::path(omsi::utf8_to_wide(f));
            if (p.has_parent_path() || p.has_root_path() || p == L".." || p == L"." || f.find(':') != f.npos) return "Give only the folder's name, from list_maps.";
            const auto global = omsi::ui::map_hub::maps_folder() / p / "global.cfg";
            std::error_code ec;
            if (!std::filesystem::is_regular_file(global, ec)) return "There is no such map: take its folder from list_maps.";
            as_.lines.push_back(std::string(tr_lit("Abrir otro mapa:")) + " " + f);
            if (!dirty_tile_keys.empty()) as_.lines.push_back(tr_lit("Hay cambios sin guardar: Feditor pregunta qué hacer con ellos"));
            as_.extra = [&, global, unsaved = !dirty_tile_keys.empty()]() -> std::string {
                omsi::ui::map_hub::request_open_map(global);
                if (!unsaved) mcp::expect(std::chrono::seconds(60)); // (what is asked meanwhile waits for it)
                ia_.told.set("next", ia_str(unsaved ? "Feditor is asking the person what to do with the unsaved changes; then it opens." : "It is opening: call get_status."));
                return {};
            };
            return {};
        }
        if (tool == "make_map") {
            auto go = routegen::Options{};
            const auto& name = a.get("name").as_string();
            go.omsi_root = as_root(), go.folder = obld::folder_name(name), go.friendly = name;
            if (const auto why = map::invalid_map_folder_reason(go.omsi_root, go.folder); !why.empty()) return "Choose another name: " + why;
            std::error_code ec;
            if (std::filesystem::exists(go.omsi_root / "maps" / go.folder, ec)) return "There is already a map in the folder " + go.folder + ": choose another name.";
            if (routegen::global_job().running()) return "A map is being made already: follow it with map_progress.";
            if (!iam.work->lines.empty()) {
                go.lines = iam.work->lines;
                go.corridor_m = static_cast<float>(a.get("corridor").as_int(180)), go.only_route = !a.find("only_route") || a.get("only_route").as_bool();
                for (const auto& l : go.lines) as_.lines.push_back(l.ref + " " + l.name);
            } else {
                routegen::LineVariant v;
                v.name = name, v.lat = a.get("latitude").as_number(), v.lon = a.get("longitude").as_number(), v.around = a.get("radius").as_int(400);
                go.lines = {v};
                go.corridor_m = static_cast<float>(v.around), go.only_route = false;
                std::snprintf(b, sizeof b, tr_lit("%.0f m alrededor de %.5f, %.5f"), v.around, v.lat, v.lon);
                as_.lines.push_back(b);
            }
            const auto yes = [&](const char* k) { return !a.find(k) || a.get(k).as_bool(); };
            go.buildings = yes("buildings"), go.trees = yes("trees"), go.lamps = yes("lamps"), go.signals = yes("traffic_lights"), go.parked = yes("parked_cars"), go.metro = yes("railways"), go.nearby_lines = yes("nearby_lines");
            go.decor = a.get("scenery").as_int(1);
            go.satellite = map::SatelliteProvider::EsriWorldImagery; // (one with an official access)
            as_.lines.insert(as_.lines.begin(), std::string(tr_lit("Generar un mapa nuevo:")) + " " + name);
            as_.lines.push_back(tr_lit("Baja datos de internet y tarda varios minutos, de fondo"));
            as_.extra = [&, go]() -> std::string {
                if (!routegen::global_job().start(go)) return ia_.failed = "the generator did not start", tr_lit("El generador no pudo empezar.");
                s_iam_map = true;
                ia_.told.set("folder", ia_str(go.folder));
                ia_.told.set("next", ia_str("It is being made in the background: follow it with map_progress."));
                return tr_lit("El mapa se está generando de fondo.");
            };
            return {};
        }
        return "?";
    };

    ia_more = [&](mcp::Job& j) -> std::optional<mcp::Answer> {
        const auto& a = j.args;
        const auto wait = [&](int step) { return j.step = step, ia_.since = std::chrono::steady_clock::now(), std::optional<mcp::Answer>{}; };
        const auto plan = [&](bool outside) { return j.step = ia_new, ia_.ready = true, ia_.outside = outside, std::optional<mcp::Answer>{}; };
        const auto& t = j.tool;
        ia_.mine = j.step == ia_new || j.step >= 100;
        if (!ia_.mine) return std::nullopt;
        if (j.step == ia_new) {
            if (t == "map_progress") {
                const auto s = routegen::global_job().snapshot();
                const long long now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                const long long from = j.turn ? std::atoll(j.ticket.c_str()) : now;
                if (!s.running || j.stop || now - from >= a.get("wait").as_int(40)) return ia_says(iam_map_how(s));
                mcp::Answer r;
                r.again = true, r.ticket = std::to_string(from), r.done = s.tiles_done, r.total = s.tiles_total, r.said = s.stage;
                return r;
            }
            if (t == "cancel_map") {
                if (!routegen::global_job().running()) return ia_not("No map is being made.");
                if (!s_iam_map) return ia_not("That map was started by the person: they can stop it in its window.");
                routegen::global_job().cancel();
                return mcp::Answer{true, "It is stopping.", {}};
            }
            if (t == "list_maps") {
                iam_start([dir = omsi::ui::map_hub::maps_folder().parent_path()](IaMoreWork& k) {
                    auto v = mcp::Json::make_array();
                    for (const auto& m : map::list_omsi_maps(dir)) {
                        auto q = mcp::Json::make_object();
                        q.set("folder", mcp::Json::make_string(m.folder)), q.set("name", mcp::Json::make_string(m.friendly)), q.set("tiles", mcp::Json::make_number(m.tiles));
                        q.set("on_earth", mcp::Json::make_bool(m.world_coordinates));
                        v.push_back(std::move(q));
                    }
                    k.told.set("maps", std::move(v));
                });
                return wait(iam_work);
            }
            if (t == "find_place") {
                routegen::keep_answers_in(as_root() / ".feditor" / "osm" / "busquedas");
                iam_start([place = a.get("place").as_string(), line = a.get("line").as_string()](IaMoreWork& k) {
                    auto v = mcp::Json::make_array();
                    const auto num = [](double d) { return mcp::Json::make_number(std::round(d * 1e6) / 1e6); };
                    const auto str = [](const std::string& s) { return mcp::Json::make_string(s); };
                    if (line.empty()) {
                        for (const auto& c : routegen::find_cities(place, k.error)) {
                            auto q = mcp::Json::make_object();
                            q.set("name", str(c.name)), q.set("country", str(c.country)), q.set("latitude", num(c.lat)), q.set("longitude", num(c.lon));
                            v.push_back(std::move(q));
                        }
                        k.told.set("places", v);
                    } else {
                        for (const auto& l : routegen::search_lines(place, line, k.error)) {
                            if (l.osm_id <= 0 || v.size() >= 60) continue;
                            auto q = mcp::Json::make_object();
                            q.set("osm_line", mcp::Json::make_number(static_cast<double>(l.osm_id))), q.set("number", str(l.ref)), q.set("name", str(l.name)), q.set("from", str(l.from)), q.set("to", str(l.to)), q.set("company", str(l.op));
                            if (l.stops) q.set("stops", mcp::Json::make_number(l.stops));
                            if (l.km > 0) q.set("km", num(std::round(l.km * 10) / 10));
                            v.push_back(std::move(q));
                        }
                        k.told.set("lines", v);
                    }
                    if (v.size() == 0 && k.error.empty()) k.error = "Nothing was found with that name.";
                    if (v.size()) k.error.clear();
                    k.told.set("source", str("OpenStreetMap contributors"));
                });
                return wait(iam_work);
            }
            if (t == "make_map") {
                const bool lines = a.find("osm_lines") != nullptr;
                if (!lines && !(a.find("latitude") && a.find("longitude"))) return ia_not("Give latitude and longitude (from find_place) or osm_lines.");
                if (routegen::global_job().running()) return ia_not("A map is being made already: follow it with map_progress.");
                std::vector<std::string> ids;
                for (const auto& q : a.get("osm_lines").items()) ids.push_back(std::to_string(static_cast<long long>(q.as_number())));
                routegen::keep_answers_in(as_root() / ".feditor" / "osm" / "busquedas");
                iam_start([ids](IaMoreWork& k) {
                    for (const auto& id : ids) {
                        const auto v = routegen::search_lines(std::string(), id, k.error);
                        const auto it = std::find_if(v.begin(), v.end(), [&](const auto& l) { return std::to_string(l.osm_id) == id; });
                        if (it == v.end()) {
                            if (k.error.empty()) k.error = "There is no bus line with the number " + id + " in OpenStreetMap.";
                            return;
                        }
                        k.lines.push_back(*it);
                    }
                });
                return wait(iam_work);
            }
            if (t == "open_map") return plan(true);
            if (t == "read_log") {
                std::size_t n = 0;
                const auto v = iam_log(0, a.get("all").as_bool(), asst::fold(a.get("text").as_string()), static_cast<std::size_t>(a.get("limit").as_int(60)), &n);
                auto r = mcp::Json::make_object();
                r.set("found", mcp::Json::make_number(static_cast<double>(n))), r.set("lines", iam_list(v));
                return ia_says(r);
            }
            if (t == "read_vehicle" || t == "tune_vehicle") {
                const auto& f = a.get("file").as_string();
                if (f.empty() && !omsi_bus) return ia_not("Say which vehicle: there is none on the map.");
                const auto p = f.empty() ? std::filesystem::u8path(omsi_bus->bus_file) : iam_vehicle(f);
                if (p.empty()) return ia_not("There is no such vehicle file.");
                if (t == "tune_vehicle") {
                    std::vector<std::pair<std::string, double>> v;
                    for (const auto& q : a.get("changes").items()) v.push_back({q.get("name").as_string(), q.get("value").as_number()});
                    if (const auto why = vtune::prepare(p, a.get("name").as_string(), v, iam.files); !why.empty()) return ia_not("Nothing was made: " + why + ".");
                    return plan(true);
                }
                vtune::Vehicle v;
                if (const auto why = vtune::read(p, v); !why.empty()) return ia_not(why);
                auto r = mcp::Json::make_object();
                r.set("file", ia_str(ia_file(p))), r.set("maker", ia_str(v.maker)), r.set("model", ia_str(v.model));
                const auto want = asst::fold(a.get("text").as_string());
                auto l = mcp::Json::make_array();
                std::size_t n = 0;
                for (const auto& q : v.numbers) {
                    if (!want.empty() && asst::fold(q.name).find(want) == std::string::npos) continue;
                    if (++n > static_cast<std::size_t>(a.get("limit").as_int(150))) continue;
                    auto o = mcp::Json::make_object();
                    o.set("name", ia_str(q.name)), o.set("value", mcp::Json::make_number(q.value));
                    if (!q.about.empty()) o.set("about", ia_str(q.about));
                    l.push_back(std::move(o));
                }
                r.set("found", mcp::Json::make_number(static_cast<double>(n))), r.set("numbers", std::move(l));
                return ia_says(r);
            }
            if (t == "drive_test") {
                using D = IaMore::Drive;
                auto& d = iam.drive;
                if (j.turn == 0) {
                    if (d.step != D::none && d.step != D::over) return ia_not("A test is going on already.");
                    if (sa_pause_lists || save_job_active || as_.placing) return ia_waited() < 40.0 ? std::optional<mcp::Answer>{} : ia_not("Feditor is still loading or busy. Try again in a while.");
                    if (const auto why = iam_drive_begin(a); !why.empty()) return iam_scene_back(), ia_not(why);
                } else if (j.ticket != d.id) {
                    return ia_not("That test is over.");
                }
                if (j.stop) iam_drive_end("it was cancelled");
                if (d.step == D::over) return ia_says(d.told);
                mcp::Answer r;
                r.again = true, r.ticket = d.id, r.done = d.took, r.total = d.seconds;
                r.said = d.step == D::loading ? "loading the map" : d.step == D::spawning ? "loading the vehicle" : d.step == D::starting ? "starting" : "driving: " + std::to_string(static_cast<int>(d.metres)) + " m";
                return r;
            }
            if (t == "make_building") {
                if (view_only) return ia_not("This map is open only to look at it: nothing can be changed.");
                iam_start([a](IaMoreWork& k) { // (painting its fronts takes a second or two)
                    k.error = obld::read_building(a, k.what);
                    if (k.error.empty()) k.error = obld::make(k.what, k.made);
                });
                return wait(iam_work);
            }
            // (from here on the loading worker may have the lists: here they are empty)
            const bool lists = t == "add_details" || t == "inspect_object" || t == "get_reference_view" || t == "take_picture";
            if (!lists) return ia_.mine = false, std::nullopt;
            if (sa_pause_lists || as_.placing) return ia_waited() < 40.0 ? std::optional<mcp::Answer>{} : ia_not("Feditor is still loading or busy. Try again in a while.");
            if (t == "add_details") {
                if (view_only) return ia_not("This map is open only to look at it: nothing can be changed.");
                iam_start([a](IaMoreWork& k) {
                    k.error = obld::read_details(a, k.what);
                    if (k.error.empty()) k.error = obld::make(k.what, k.made);
                });
                return wait(iam_work);
            }
            if (t == "inspect_object") {
                std::filesystem::path p;
                if (const auto& f = a.get("file").as_string(); !f.empty()) p = ia_path(f, IaFile::object);
                else if (const auto* o = find_edit_obj_mut(a.get("object").as_int())) p = o->sco_path;
                if (p.empty()) return ia_not("That object is not loaded, or there is no such file.");
                iam_start([p, root = as_root(), name = ia_file(p)](IaMoreWork& k) {
                    const auto b = asst::body_of(p, root, 0);
                    if (!b) return void(k.error = "Its model has no measures that make sense (too small, or a whole quarter in one).");
                    const auto num = [](float v) { return mcp::Json::make_number(std::round(static_cast<double>(v) * 100) / 100); };
                    k.told.set("file", mcp::Json::make_string(name));
                    k.told.set("x_from", num(b->x0)), k.told.set("x_to", num(b->x1)), k.told.set("y_from", num(b->y0)), k.told.set("y_to", num(b->y1));
                    k.told.set("about", mcp::Json::make_string("In its own axes: turned by its turn on the map. Look at it with take_picture for its height and which side is its front."));
                });
                return wait(iam_work);
            }
            if (t == "get_reference_view") {
                if (const auto why = iam_reference(a); !why.empty()) return ia_not(why);
                return wait(iam_work);
            }
            // take_picture
            if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) return ia_not("Feditor is minimised, so it draws nothing: ask the person to bring its window back.");
            if (bus_drive_active || coop_walk_active) return ia_not("The person is driving or walking in the map: the view, the hour and the weather are theirs now. Use get_picture.");
            if (iam.drive.step != IaMore::Drive::none && iam.drive.step != IaMore::Drive::over) return ia_not("A test drive is going on.");
            if (a.find("place") || a.find("object") || a.find("street") || a.find("x") || a.find("distance") || a.find("heading") || a.find("tilt"))
                if (auto why = ia_look(a); !why.empty()) return ia_not(why);
            if (auto why = iam_scene_set(a); !why.empty()) return ia_not(why);
            ia_.quiet = 0;
            return wait(iam_scene);
        }
        if (j.step == iam_work) {
            auto& w = *iam.work;
            if (!w.done.load(std::memory_order_acquire)) return ia_waited() < 80.0 ? std::optional<mcp::Answer>{} : ia_not("It is taking too long: the internet may be slow. Try again.");
            if (!w.error.empty()) return ia_not(t == "make_building" || t == "add_details" ? "Nothing was made: " + w.error + "." : w.error);
            if (t == "make_building" || t == "add_details") return plan(false);
            if (t == "make_map") return plan(true);
            return mcp::Answer{true, bng::json_write_compact(w.told), w.jpeg};
        }
        if (j.step == iam_scene) { // all there, and a moment for the light and the clouds
            ia_.quiet = sa_pause_lists || stream_busy() ? 0 : ia_.quiet + 1;
            if ((ia_.quiet < 15 || ia_waited() < 1.5) && ia_waited() < 45.0) return std::nullopt;
            std::error_code ec;
            ia_.shot = std::filesystem::temp_directory_path(ec) / ("feditor_vista_" + std::to_string(GetCurrentProcessId()) + ".bmp");
            std::filesystem::remove(ia_.shot, ec);
            renderer.set_pending_screenshot(ia_.shot);
            return wait(iam_shot);
        }
        std::error_code ec; // iam_shot
        if (!std::filesystem::exists(ia_.shot, ec) && ia_waited() < 15.0) return std::nullopt;
        iam_scene_back();
        return wait(ia_picture), j.step = ia_picture, std::nullopt;
    };
    ia_more_tick = [&]() { iam_drive_tick(); };
    ia_more_left = [&]() {
        if (iam.drive.step == IaMore::Drive::none || iam.drive.step == IaMore::Drive::over) iam_scene_back(); // (a test drive ends by its own ticket)
    };
