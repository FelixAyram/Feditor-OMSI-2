    // The people at the stops and in the buses (Feditor 1.38). Who waits, boards, rides and gets off is openOMSI's
    // (oo_people_*, ffi/omsi_vehicle_ffi/src/people.rs); here: which stops there are, when its step runs, and drawing.
    //   A person near the eye has a skin of their own; the others show one of a few poses of their figure, made once
    //   and shared by every copy (clone_chunk: the renderer draws equal ones as instances). A figure is not shown
    //   before its textures are on the card, nor at all when one of them cannot be read: never a white body.
    //   Off, or with neither a bus nor traffic on the map: nothing is made and nothing runs.
    struct PeopleOptions {
        bool on = true;
        int most = 260;         // people at the most
        int skins = 24;         // of them with a skin of their own
        float density = 100.f;  // % of those the map asks for
        int stops = 60;         // % of the stops with people whatever the timetable says (0: the map's rule alone)
        int each = 5;           // how many wait at one of those
        int walking = 70;       // on the pavements round the camera
    } people_opt;
    struct PeoplePose { // a pose of a look, on the card once
        std::size_t chunk = kNoChunk;
        std::vector<std::size_t> idle; // its copies nobody wears
        std::size_t copies = 0;
        double used = 0.0;
    };
    struct PeopleLook {
        bool read = false, bad = false, ready = false;
        std::vector<std::uint32_t> indices;
        std::vector<omsi::gfx::dx12::ProcMeshSubrange> parts;
        std::vector<std::size_t> idle_skins; // chunks with a skin of their own nobody wears
        double asked = -1.0;                 // since when its textures are waited for
    };
    struct PeopleShown {
        int look = -1, pose = -1; // pose -1: a skin of their own
        std::size_t chunk = kNoChunk;
        XMFLOAT4X4 at{};
        std::uint32_t seen = 0;
    };
    struct People {
        OoPeople* sim = nullptr;
        std::future<OoPeople*> making;
        std::string dir; // the map it is of
        double none_until = 0.0;
        bool leaving = false;    // switched off: it goes with the next moment no step runs
        bool fresh = false;      // a new picture since the last frame
        bool limits_sent = false;
        OoPeopleView view{};     // (written while no step runs, read by the step)
        double day_s = 0.0;
        float owed = 0.f;        // time not stepped yet, without traffic
        std::vector<OoPerson> all;
        std::size_t n = 0;
        std::unordered_map<std::uint32_t, PeopleShown> shown;
        std::unordered_map<int, PeopleLook> looks;
        std::unordered_map<std::int64_t, PeoplePose> poses;
        std::size_t skins = 0;   // chunks with a skin of their own, worn or not
        std::uint32_t round = 0;
        OoPeopleStats st{};
        double st_t = 0.0, log_t = 0.0, draw_ms = 0.0;
        int draw_n = 0;
        // the stops around, looked for a few thousand objects a frame
        struct Stop {
            OoPeopleStop s{};
            std::string name;
        };
        struct Thing {
            std::size_t i;
            std::int32_t id;
            float x, y;
        };
        std::vector<Stop> stops;
        std::vector<Thing> things;
        std::size_t scan_i = 0;
        double scan_next = 0.0;
        std::uint64_t scan_sent = 0;
        bool map_due = false;
        bool ground_due = false; // a stop whose ground is not read yet
        int ground_waits = 0;
        std::vector<OoPeopleObject> objects;
        std::vector<std::string> files;
    } people;
    struct PeopleEnd { // (leaving the editor: the step under way ends first)
        AiTickThread& t;
        People& p;
        ~PeopleEnd() {
            t.join();
            if (p.making.valid()) p.sim = p.making.get();
            if (p.sim) oo_people_destroy(p.sim);
            p.sim = nullptr;
        }
    } people_end{ai_tick, people};
    auto people_file = [&]() { return options::editor_ui_prefs_path().parent_path() / "feditor_gente.txt"; };
    {
        std::ifstream f(people_file());
        std::string line;
        bool older = false, newer = false, current = false;
        while (std::getline(f, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq);
            const int v = std::atoi(line.c_str() + eq + 1);
            if (key == "gente") people_opt.on = v != 0;
            else if (key == "tope") people_opt.most = (std::clamp)(v, 10, 600), older = true;
            else if (key == "detalle") people_opt.skins = (std::clamp)(v, 0, 60);
            else if (key == "cantidad") people_opt.density = static_cast<float>((std::clamp)(v, 10, 500));
            else if (key == "paradas") people_opt.stops = (std::clamp)(v, 0, 100), newer = true;
            else if (key == "por_parada") people_opt.each = (std::clamp)(v, 1, 30);
            else if (key == "caminando") people_opt.walking = (std::clamp)(v, 0, 300);
            else if (key == "version") current = v >= 2;
        }
        // (a file from before 1.46: its limit left no room for the people at the stops)
        if (older && !newer) people_opt.most = (std::max)(people_opt.most, 260);
        // (1.46 while it was made: 30 on the pavements were hardly anybody)
        if (!current && people_opt.walking == 30) people_opt.walking = 70, people_opt.most = (std::max)(people_opt.most, 260);
        // (test: FEDITOR_PEOPLE=0 nobody, N at most N of them - whatever the options say)
        if (const char* e = std::getenv("FEDITOR_PEOPLE"); e && *e) {
            const int v = std::atoi(e);
            people_opt.on = v > 0;
            if (v > 0) people_opt.most = (std::clamp)(v, 1, 600);
        }
    }
    auto people_options = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& o = people_opt;
        bool done = false;
        const auto tip = [](const char* text) {
            if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) return;
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(380.f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        };
        ImGui::PushID("people");
        done |= ImGui::Checkbox(i18n::tr_lit("Gente en paradas, buses y veredas"), &o.on);
        tip(i18n::tr_lit("Esperan en las paradas, suben al bus que va a su destino si hay lugar y la puerta está abierta, y bajan en "
                         "su parada. Vale para tu bus y para los de línea del tráfico. Con el tráfico encendido, otros caminan por las "
                         "veredas del mapa y cruzan con su semáforo. Usa la gente de tu OMSI 2."));
        if (o.on) {
            const auto row = [&](const char* id, const char* name, int* v, int lo, int hi, const char* text) {
                ImGui::TextUnformatted(name);
                ImGui::SetNextItemWidth(260.f);
                if (ImGui::SliderInt(id, v, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp)) people.limits_sent = false;
                done |= ImGui::IsItemDeactivatedAfterEdit();
                tip(text);
            };
            row("##most", i18n::tr_lit("Personas como máximo"), &o.most, 10, 600,
                i18n::tr_lit("Contando las de las paradas y las que viajan. Menos personas, más FPS."));
            row("##skins", i18n::tr_lit("Personas con todo el detalle"), &o.skins, 0, 60,
                i18n::tr_lit("Las más cercanas a la cámara se mueven con toda la animación. Las demás usan poses compartidas."));
            int d = static_cast<int>(std::lround(o.density));
            row("##density", i18n::tr_lit("Cantidad de gente (%)"), &d, 10, 500,
                i18n::tr_lit("100 es la que pide el mapa para cada hora."));
            o.density = static_cast<float>(d);
            row("##crowdstops", i18n::tr_lit("Paradas con gente (%)"), &o.stops, 0, 100,
                i18n::tr_lit("Cuántas de las paradas tienen gente esperando siempre, aunque el horario no tenga un bus cerca. 0: solo "
                             "donde y cuando el mapa lo pide."));
            row("##crowdeach", i18n::tr_lit("Personas por parada"), &o.each, 1, 30,
                i18n::tr_lit("Más o menos cuántas esperan en cada una de esas paradas."));
            row("##crowdwalk", i18n::tr_lit("Personas caminando por las veredas"), &o.walking, 0, 300,
                i18n::tr_lit("Alrededor de la cámara, con el tráfico encendido y donde el mapa tiene veredas. Como mucho la mitad del "
                             "máximo."));
            if (people.sim && !people.leaving)
                ImGui::TextDisabled(i18n::tr_lit("Ahora: %d esperando, %d caminando, %d en tu bus, %d en otros buses"), people.st.waiting, people.st.strolling,
                                    people.st.riding_mine,
                                    people.st.riding_ai);
        }
        ImGui::PopID();
        if (done) {
            std::ofstream f(people_file(), std::ios::trunc);
            f << "gente=" << (o.on ? 1 : 0) << "\ntope=" << o.most << "\ndetalle=" << o.skins << "\ncantidad=" << std::lround(o.density) << "\nparadas=" << o.stops
              << "\npor_parada=" << o.each << "\ncaminando=" << o.walking << "\nversion=2\n";
        }
    };
    ui::set_options_traffic_section([&]() {
        ai_life_options();
        ImGui::Separator();
        people_options();
    });

    const auto people_pose_key = [](int look, int pose) { return (static_cast<std::int64_t>(look) << 8) | static_cast<std::int64_t>(pose & 255); };
    // what somebody wore goes back to its look, hidden
    auto people_undress = [&](PeopleShown& w) {
        if (w.chunk == kNoChunk) return;
        renderer.set_chunk_visible(w.chunk, false);
        if (w.pose < 0) people.looks[w.look].idle_skins.push_back(w.chunk);
        else people.poses[people_pose_key(w.look, w.pose)].idle.push_back(w.chunk);
        w.chunk = kNoChunk;
    };
    auto people_clear = [&]() { // nothing of them is left on the card
        for (auto& [id, w] : people.shown) people_undress(w);
        people.shown.clear();
        for (auto& [k, p] : people.poses) {
            for (const auto ch : p.idle) renderer.release_chunk_gpu(ch);
            if (p.chunk != kNoChunk) renderer.release_chunk_gpu(p.chunk);
        }
        for (auto& [k, l] : people.looks)
            for (const auto ch : l.idle_skins) renderer.release_chunk_gpu(ch);
        people.poses.clear();
        people.looks.clear();
        people.skins = 0;
        people.n = 0;
        people.fresh = false;
        people.st = {};
    };
    // (only while no step runs) switched off or another map: they go
    auto people_go = [&]() {
        if (OoTraffic* const t = ai_traffic) oo_people_leave_traffic(t);
        if (people.sim) omsi::JobSystem::global().submit([old = people.sim]() { oo_people_destroy(old); });
        people.sim = nullptr;
        people.leaving = false;
        people.limits_sent = false;
        people.scan_sent = 0;
        people.scan_i = 0;
        people.scan_next = 0.0;
        people.map_due = false;
        people.owed = 0.f;
        people_clear();
        log::info("people: off");
    };

    // The stops within kPeopleReach of the bus (or the eye), and what stands beside them: the places to wait at are in
    // the .sco of shelters, benches and OMSI's "people_standing" objects, which the DLL reads.
    auto people_scan = [&](float cx, float cy, double now) {
        constexpr float kPeopleReach = 700.f, kPeopleBeside = 30.f;
        auto& p = people;
        if (p.map_due || now < p.scan_next) return;
        if (p.scan_i == 0) {
            p.ground_due = false;
            p.stops.clear();
            p.things.clear();
        }
        const std::size_t n = edit_objects.size();
        const std::size_t to = (std::min)(n, p.scan_i + 6000);
        int looked = 0; // (which .sco an object is of is a look-up by its path: some hundreds a frame)
        for (; p.scan_i < to && looked < 400; ++p.scan_i) {
            const auto& o = edit_objects[p.scan_i];
            const float dx = o.position.x - cx, dy = o.position.y - cy;
            if (dx * dx + dy * dy > kPeopleReach * kPeopleReach) continue;
            ++looked;
            const sco::SceneryObject* const sc = sco::peek_sco(o.sco_path);
            if (!sc || editor_deleted_object_ids.count(o.id)) continue;
            p.things.push_back({p.scan_i, o.id, o.position.x, o.position.y});
            if (sc->special != sco::ScoSpecial::Busstop) continue;
            People::Stop s;
            const auto num = [&](std::size_t k, float none) {
                if (k >= o.strings.size()) return none;
                char* end = nullptr;
                const float v = std::strtof(o.strings[k].c_str(), &end);
                return end != o.strings[k].c_str() && std::isfinite(v) ? v : none;
            };
            s.name = o.strings.empty() ? std::string() : o.strings[0];
            s.s.id = o.id;
            s.s.x = o.position.x;
            s.s.y = o.position.y;
            s.s.z = sco::world_height(*sc, o.position.z, sample_terrain_editor_xy(o.position.x, o.position.y));
            // (the stop may be the flag at the top of its pole, as Westcountry's: people wait on the pavement under it)
            if (float gz = 0.f; ai_ground_known(o.position.x, o.position.y, gz)) {
                if (s.s.z - gz > 0.5 && s.s.z - gz < 6.0) s.s.z = gz;
            } else {
                p.ground_due = true;
            }
            s.s.heading = o.rotation_deg.x;
            s.s.enter_max = num(1, 1.f);
            s.s.enter_min = num(2, 0.f);
            s.s.exit_weight = num(3, 0.5f * (s.s.enter_max + s.s.enter_min));
            s.s.length = num(4, 30.f);
            s.s.side = num(5, 0.f);
            p.stops.push_back(std::move(s));
        }
        if (p.scan_i < n) return;
        p.scan_i = 0;
        p.scan_next = now + 3.0;
        // (the ground under a stop is being read: the people come to where it is, not to where its sign hangs)
        if (p.ground_due && ++p.ground_waits < 4) {
            p.scan_next = now + 0.5;
            return;
        }
        p.ground_waits = 0;
        p.objects.clear();
        p.files.clear();
        std::uint64_t h = 1469598103934665603ull;
        const auto mix = [&](const void* d, std::size_t len) {
            for (std::size_t k = 0; k < len; ++k) h = (h ^ static_cast<const unsigned char*>(d)[k]) * 1099511628211ull;
        };
        for (const auto& s : p.stops) {
            const float v[9] = {static_cast<float>(s.s.x), static_cast<float>(s.s.y), static_cast<float>(s.s.z), static_cast<float>(s.s.heading),
                                s.s.enter_max, s.s.enter_min, s.s.exit_weight, s.s.side, s.s.length};
            mix(&s.s.id, sizeof(s.s.id));
            mix(v, sizeof(v));
            mix(s.name.data(), s.name.size());
        }
        for (const auto& t : p.things) {
            if (t.i >= n || edit_objects[t.i].id != t.id) continue; // (the list changed under the scan: the next one has it)
            const bool beside = std::any_of(p.stops.begin(), p.stops.end(), [&](const People::Stop& s) {
                const float dx = t.x - static_cast<float>(s.s.x), dy = t.y - static_cast<float>(s.s.y);
                return dx * dx + dy * dy < kPeopleBeside * kPeopleBeside;
            });
            if (!beside) continue;
            const auto& o = edit_objects[t.i];
            const sco::SceneryObject* const sc = sco::peek_sco(o.sco_path);
            if (!sc) continue;
            OoPeopleObject q{};
            q.id = o.id;
            q.x = o.position.x;
            q.y = o.position.y;
            q.z = sco::world_height(*sc, o.position.z, sample_terrain_editor_xy(o.position.x, o.position.y));
            q.heading = o.rotation_deg.x;
            const float v[4] = {static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z), static_cast<float>(q.heading)};
            const auto u8 = o.sco_path.u8string();
            p.files.emplace_back(u8.begin(), u8.end());
            mix(&q.id, sizeof(q.id));
            mix(v, sizeof(v));
            mix(p.files.back().data(), p.files.back().size());
            p.objects.push_back(q);
        }
        if (h == p.scan_sent) return;
        p.scan_sent = h;
        p.map_due = true;
    };

    // Before every step, while none runs (called by the traffic's frame, or by people_frame without traffic). False: the
    // people take no part in it.
    people_before = [&]() -> bool {
        auto& p = people;
        if (!p.sim) return false;
        if (p.leaving) {
            people_go();
            return false;
        }
        if (!p.limits_sent) {
            p.limits_sent = true;
            oo_people_set_limits(p.sim, people_opt.most, people_opt.skins, people_opt.density * 0.01f);
            oo_people_set_crowd(p.sim, people_opt.stops * 0.01f, static_cast<float>(people_opt.each), people_opt.walking);
        }
        if (p.map_due) {
            p.map_due = false;
            std::vector<OoPeopleStop> stops;
            for (auto& s : p.stops) {
                stops.push_back(s.s);
                stops.back().name = s.name.c_str();
            }
            for (std::size_t k = 0; k < p.objects.size(); ++k) p.objects[k].sco = p.files[k].c_str();
            oo_people_set_map(p.sim, stops.data(), stops.size(), p.objects.data(), p.objects.size());
        }
        OoBus* const bus = omsi_bus ? omsi_bus->oo : nullptr;
        const auto duty = bus ? omsi::duty::current() : omsi::duty::View{};
        const auto trip = duty.active ? std::filesystem::path(duty.trip).u8string() : std::u8string(); // (its file's name)
        oo_people_before(p.sim, bus, duty.active ? reinterpret_cast<const char*>(trip.c_str()) : nullptr, duty.next_stop, duty.done ? 1 : 0, duty.delay_s);
        p.fresh = true;
        float x = 0.f, y = 0.f, z = 0.f;
        camera.eye_position(x, y, z);
        int fbw = 1, fbh = 1;
        glfwGetFramebufferSize(window, &fbw, &fbh);
        p.view = {x, y, z, camera.target_x - x, camera.target_y - y, camera.target_z - z, camera.fov_y_rad * 57.29578f,
                  fbh > 0 ? static_cast<float>(fbw) / static_cast<float>(fbh) : 1.78f};
        p.day_s = static_cast<double>(panel.imgui_state().sim_hour) * 3600.0;
        const double now = glfwGetTime();
        if (now - p.st_t > 0.5) {
            p.st_t = now;
            (void)oo_people_stats(p.sim, &p.st);
            bus_riders_moved = p.st.on_mine + p.st.off_mine;
            if (bus && bus_alighting == 0 && p.st.alighting_mine > 0) log::info("people: somebody in the bus wants to get off");
            bus_riders = bus ? p.st.riding_mine : 0;
            bus_alighting = bus ? p.st.alighting_mine : 0;
        }
        if (now - p.log_t > 10.0) {
            p.log_t = now;
            const auto& s = p.st;
            char b[400];
            std::snprintf(b, sizeof(b),
                          "people: %d (waiting %d, walking %d, my bus %d, others %d) on/off mine %d/%d others %d/%d stops=%d places=%d skins=%d poses=%zu "
                          "step_ms=%.2f worst=%.2f draw_ms=%.3f",
                          s.people, s.waiting, s.strolling, s.riding_mine, s.riding_ai, s.on_mine, s.off_mine, s.on_ai, s.off_ai, s.stops, s.places, s.skins,
                          p.poses.size(), s.step_ms, s.worst_ms, p.draw_n > 0 ? p.draw_ms / p.draw_n : 0.0);
            log::info(b);
            p.draw_ms = 0.0;
            p.draw_n = 0;
        }
        return true;
    };
    people_step = [&](OoTraffic* t, float dt) { oo_people_step(people.sim, t, dt, people.day_s, &people.view); };

    // a look's triangles and materials
    auto people_look = [&](int look) -> PeopleLook& {
        auto& l = people.looks[look];
        if (l.read) return l;
        l.read = true;
        l.indices.resize(oo_people_look_indices(people.sim, look, nullptr, 0));
        (void)oo_people_look_indices(people.sim, look, l.indices.data(), l.indices.size());
        // (openOMSI's front faces run the other way round from the renderer's: as they come, the near side was culled and
        //  one looked at the inside of the far one - backs for faces, no necks, elbows or shoes)
        for (std::size_t k = 0; k + 2 < l.indices.size(); k += 3) std::swap(l.indices[k + 1], l.indices[k + 2]);
        char file[1024];
        std::uint32_t first = 0, count = 0;
        std::int32_t alpha = 0;
        for (int k = 0; oo_people_look_material(people.sim, look, k, &first, &count, &alpha, file, sizeof(file)); ++k) {
            omsi::gfx::dx12::ProcMeshSubrange r;
            r.index_start = first;
            r.index_count = count;
            const std::string name = file;
            r.texture_path = std::filesystem::path(std::u8string(name.begin(), name.end()));
            r.alpha_mode = static_cast<std::uint8_t>((std::clamp)(alpha, 0, 2));
            l.parts.push_back(std::move(r));
        }
        l.bad = l.indices.empty() || l.parts.empty();
        return l;
    };
    // pose `pose` of a look put on the card, hidden (kNoChunk: it cannot be)
    auto people_mesh = [&](int look, int pose, bool skin) -> std::size_t {
        PeopleLook& l = people_look(look);
        if (l.bad) return kNoChunk;
        static std::vector<float> s_v;
        s_v.resize(oo_people_pose_mesh(people.sim, look, pose, nullptr, 0));
        const auto count = static_cast<std::uint32_t>(s_v.size() / 8);
        static_assert(sizeof(omsi::o3d::Vertex) == 8 * sizeof(float));
        if (count == 0 || oo_people_pose_mesh(people.sim, look, pose, s_v.data(), s_v.size()) != s_v.size()) return kNoChunk;
        std::vector<omsi::o3d::Vertex> v(count);
        std::memcpy(v.data(), s_v.data(), s_v.size() * sizeof(float));
        if (!renderer.append_textured_mesh_merged(v.data(), count, l.indices.data(), static_cast<std::uint32_t>(l.indices.size()), l.parts))
            return kNoChunk;
        const std::size_t ch = renderer.chunk_count() - 1;
        (void)renderer.make_chunk_person(ch, skin ? v.data() : nullptr, count);
        renderer.set_chunk_visible(ch, false);
        return ch;
    };
    auto people_draw = [&](double now) {
        auto& p = people;
        const auto t0 = std::chrono::steady_clock::now();
        ++p.round;
        p.all.resize(1024);
        p.n = oo_people_picture(p.sim, omsi_bus ? omsi_bus->oo : nullptr, p.all.data(), p.all.size());
        int make = 2; // meshes put on the card this frame at the most
        static std::vector<float> s_skin;
        for (std::size_t i = 0; i < p.n; ++i) {
            const OoPerson& q = p.all[i];
            PeopleLook& l = people_look(q.look);
            if (l.bad) continue;
            PeopleShown& w = p.shown[q.id];
            w.seen = p.round;
            const bool skin = q.skin >= 0;
            const bool dressed = w.chunk != kNoChunk && w.look == q.look && (skin ? w.pose < 0 : w.pose == q.pose);
            if (!dressed) {
                std::size_t ch = kNoChunk;
                bool as_skin = skin;
                if (skin) {
                    if (!l.idle_skins.empty()) {
                        ch = l.idle_skins.back();
                        l.idle_skins.pop_back();
                    } else if (make > 0) {
                        --make;
                        ch = people_mesh(q.look, 0, true);
                        if (ch != kNoChunk) ++p.skins;
                    }
                }
                if (ch == kNoChunk && !(w.chunk != kNoChunk && w.look == q.look)) as_skin = false; // (a pose till their skin is made)
                if (ch == kNoChunk && !as_skin) {
                    PeoplePose& pose = p.poses[people_pose_key(q.look, q.pose)];
                    pose.used = now;
                    if (pose.chunk == kNoChunk && make > 0) {
                        --make;
                        pose.chunk = people_mesh(q.look, q.pose, false);
                    }
                    if (!pose.idle.empty()) {
                        ch = pose.idle.back();
                        pose.idle.pop_back();
                    } else if (pose.chunk != kNoChunk) {
                        if (const auto c = renderer.clone_chunk(pose.chunk)) {
                            ch = *c;
                            ++pose.copies;
                            renderer.set_chunk_visible(ch, false);
                        }
                    }
                }
                if (ch != kNoChunk) { // (else they go on in what they wear)
                    people_undress(w);
                    w.look = q.look;
                    w.pose = as_skin ? -1 : q.pose;
                    w.chunk = ch;
                    w.at = {};
                }
            }
            if (w.chunk == kNoChunk) continue;
            if (w.pose >= 0) p.poses[people_pose_key(w.look, w.pose)].used = now;
            if (!l.ready) { // shown once every texture is there
                if (l.asked < 0.0) l.asked = now;
                if (std::all_of(l.parts.begin(), l.parts.end(), [&](const omsi::gfx::dx12::ProcMeshSubrange& r) { return renderer.texture_file_resident(r.texture_path); })) {
                    l.ready = true;
                } else {
                    if (now - l.asked > 20.0 && !renderer.chunk_textures_late({w.chunk})) {
                        l.bad = true;
                        log::warn("people: a texture of a figure cannot be read, it is left out: " + omsi::path_text(l.parts.front().texture_path));
                        people_undress(w);
                    }
                    continue;
                }
            }
            if (w.pose < 0 && skin && (p.fresh || w.at._44 == 0.f)) {
                s_skin.resize(oo_people_skin(p.sim, q.skin, nullptr, 0));
                if (!s_skin.empty() && oo_people_skin(p.sim, q.skin, s_skin.data(), s_skin.size()) == s_skin.size())
                    (void)renderer.update_chunk_skin(w.chunk, s_skin.data(), static_cast<std::uint32_t>(s_skin.size() / 6));
            }
            XMFLOAT4X4 m{};
            std::memcpy(&m, q.m, sizeof(m));
            if (q.bus != 0 && q.bus != UINT64_MAX) // (a car is drawn on along its speed between two steps: they go with it)
                if (const auto it = ai_traffic_cars.find(q.bus); it != ai_traffic_cars.end() && !it->second.base.empty()) {
                    m._41 += it->second.ox;
                    m._42 += it->second.oy;
                    m._43 += it->second.oz;
                }
            if (std::memcmp(&m, &w.at, sizeof(m)) != 0) {
                w.at = m;
                renderer.set_chunk_world_matrix(w.chunk, store_world_transposed(XMLoadFloat4x4(&m)).data());
                if (q.bus == UINT64_MAX) renderer.set_chunk_world_lo(w.chunk, q.lo[0], q.lo[1], q.lo[2]);
            }
            renderer.set_chunk_visible(w.chunk, true);
        }
        for (auto it = p.shown.begin(); it != p.shown.end();) {
            if (it->second.seen == p.round) {
                ++it;
                continue;
            }
            people_undress(it->second);
            it = p.shown.erase(it);
        }
        // what nobody has worn for a while goes off the card
        if (p.poses.size() > 500) {
            for (auto it = p.poses.begin(); it != p.poses.end();) {
                PeoplePose& q = it->second;
                if (now - q.used < 15.0 || q.idle.size() != q.copies) {
                    ++it;
                    continue;
                }
                for (const auto ch : q.idle) renderer.release_chunk_gpu(ch);
                if (q.chunk != kNoChunk) renderer.release_chunk_gpu(q.chunk);
                it = p.poses.erase(it);
            }
        }
        if (p.skins > static_cast<std::size_t>(people_opt.skins) * 2u + 16u)
            for (auto& [k, l] : p.looks)
                while (!l.idle_skins.empty() && p.skins > static_cast<std::size_t>(people_opt.skins) + 8u) {
                    renderer.release_chunk_gpu(l.idle_skins.back());
                    l.idle_skins.pop_back();
                    --p.skins;
                }
        p.fresh = false;
        p.draw_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ++p.draw_n;
    };

    // Once a frame, after the bus and the traffic have moved. dt 0: paused
    auto people_frame = [&](float dt) {
        auto& p = people;
        if (!people_opt.on && !p.sim && !p.making.valid()) return;
        const double now = glfwGetTime();
        const auto u8 = cfg.global.root.u8string();
        const std::string dir(u8.begin(), u8.end());
        const bool want = people_opt.on && !cfg.beamng && !dir.empty() && ((omsi_bus && omsi_bus->oo) || ai_sim != nullptr);
        if (p.sim && (!want || p.dir != dir) && !p.leaving) {
            p.leaving = true;
            for (auto& [id, w] : p.shown) // (gone at once; the rest when no step runs)
                if (w.chunk != kNoChunk) renderer.set_chunk_visible(w.chunk, false);
        }
        if (p.leaving) {
            if (ai_tick.settled()) people_go();
            return;
        }
        if (!p.sim) {
            if (p.making.valid()) {
                if (p.making.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
                p.sim = p.making.get();
                if (!p.sim) {
                    p.none_until = now + 60.0;
                    return;
                }
                oo_people_set_ground(
                    p.sim,
                    +[](void* user, double x, double y, double* out_z) -> int32_t {
                        float h = 0.f;
                        const bool known = (*static_cast<std::function<bool(float, float, float&)>*>(user))(static_cast<float>(x), static_cast<float>(y), h);
                        *out_z = h;
                        return known ? 1 : 0;
                    },
                    &ai_ground_known);
                p.limits_sent = false;
                log::info("people: on, " + std::to_string(people_opt.most) + " at the most");
                return;
            }
            if (!want || (now < p.none_until && p.dir == dir) || !oo_ready()) return;
            p.dir = dir;
            p.making = std::async(std::launch::async, [dir, o = people_opt]() { return oo_people_create(dir.c_str(), o.most, o.skins, o.density * 0.01f); });
            return;
        }
        {
            float x = 0.f, y = 0.f, z = 0.f;
            camera.eye_position(x, y, z);
            if (omsi_bus) x = omsi_bus->x, y = omsi_bus->y;
            people_scan(x, y, now);
        }
        // without traffic nobody else starts the steps: the same thread, a 60th of a second or longer each
        if (!ai_sim && dt > 0.f) {
            p.owed = (std::min)(p.owed + dt, 0.25f);
            if (p.owed >= 0.0155f && ai_tick.settled()) {
                refresh_surface_index();
                if (ai_ground_snap.gen != surface_gen) {
                    ai_ground_snap.gen = surface_gen;
                    ai_ground_snap.full_gen = surface_full_gen;
                    ai_ground_snap.dirty.assign(surface_dirty.begin(), surface_dirty.end());
                }
                ai_ground_snap.ex = static_cast<float>(p.view.x);
                ai_ground_snap.ey = static_cast<float>(p.view.y);
                ai_ground_fill_ahead(0.3);
                if (people_before()) {
                    const float step = p.owed;
                    p.owed = 0.f;
                    ai_tick.start([&people_step, step] { people_step(nullptr, step); });
                }
            }
        }
        if (p.sim) people_draw(now);
    };
