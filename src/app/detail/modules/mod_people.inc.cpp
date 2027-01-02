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
        int stop_most = 10;     // never more than so many at one stop
        int stops = 60;         // % of the stops with people whatever the timetable says (0: the map's rule alone)
        int each = 5;           // how many wait at one of those
        int walking = 70;       // on the pavements round the camera
        int needs = 8;          // % in a wheelchair, with a pram, blind...
        bool questions = true;  // they ask the driver things
        bool by_town = true;    // more or fewer by the place, the hour and the weather
        int feel = 50;          // % of the bus's push its riders feel
        int police = 3;         // on foot near the camera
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
        std::size_t prop = kNoChunk; // what they have with them (a wheelchair, a pram...), and which
        int prop_kind = 0;
        std::array<std::size_t, 2> wheels{kNoChunk, kNoChunk}; // of the wheelchair: the big ones and the small ones, which turn
        float rolled = -1.f;
    };
    struct People {
        OoPeople* sim = nullptr;
        std::future<OoPeople*> making;
        std::string dir; // the map it is of
        double none_until = 0.0;
        bool leaving = false;    // switched off: it goes with the next moment no step runs
        bool fresh = false;      // a new picture since the last frame
        bool limits_sent = false;
        int asks_sent = -1;      // what oo_people_set_folk was last told of who drives
        float dogs = 0.f;        // which share of those who stroll has a dog (mod_wildlife)
        std::vector<std::uint64_t> arms; // ... and who lets go of something just now
        OoPeopleView view{};     // (written while no step runs, read by the step)
        double day_s = 0.0;
        float owed = 0.f;        // time not stepped yet, without traffic
        std::vector<OoPerson> all;
        std::size_t n = 0;
        std::unordered_map<std::uint32_t, PeopleShown> shown;
        std::unordered_map<int, PeopleLook> looks;
        std::unordered_map<std::int64_t, PeoplePose> poses;
        std::array<std::size_t, 11> props{kNoChunk, kNoChunk, kNoChunk, kNoChunk, kNoChunk, kNoChunk, kNoChunk, kNoChunk, kNoChunk, kNoChunk, kNoChunk}; // the first of each kind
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
        std::uint32_t hand = 0;           // whose wheelchair the player pushes (mod_walk_body): drawn before their hands,
        std::array<float, 4> hand_at{};   // here (x y z, the way it faces), and not where the last step left it
        bool map_due = false;
        bool ground_due = false; // a stop whose ground is not read yet
        int ground_waits = 0;
        std::vector<OoPeopleObject> objects;
        std::vector<std::string> files;
    } people;
    // The player's own body on foot, one of the map's people (mod_coop says where; the boxes stay where there are no people)
    struct PlayerBody {
        bool on = false, drawn = false, sit = false;
        int human = -1; // which of them (-1: one of its own for each map)
        float x = 0.f, y = 0.f, z = 0.f, yaw = 0.f, speed = 0.f;
    } player_body;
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
            else if (key == "parada_tope") people_opt.stop_most = (std::clamp)(v, 1, 40);
            else if (key == "paradas") people_opt.stops = (std::clamp)(v, 0, 100), newer = true;
            else if (key == "por_parada") people_opt.each = (std::clamp)(v, 1, 30);
            else if (key == "caminando") people_opt.walking = (std::clamp)(v, 0, 300);
            else if (key == "necesidades") people_opt.needs = (std::clamp)(v, 0, 50);
            else if (key == "preguntas") people_opt.questions = v != 0;
            else if (key == "segun_lugar") people_opt.by_town = v != 0;
            else if (key == "frenazos") people_opt.feel = (std::clamp)(v, 0, 150);
            else if (key == "policias") people_opt.police = (std::clamp)(v, 0, 20);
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
        if (const char* e = std::getenv("FEDITOR_PEOPLE_NEEDS"); e && *e) people_opt.needs = (std::clamp)(std::atoi(e), 0, 100); // (test)
        if (const char* e = std::getenv("FEDITOR_PEOPLE_POLICE"); e && *e) people_opt.police = (std::clamp)(std::atoi(e), 0, 40); // (test)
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
            row("##stopmost", i18n::tr_lit("Personas por parada como máximo"), &o.stop_most, 1, 40,
                i18n::tr_lit("Nunca esperan más, pida lo que pida el mapa. Con un bus cargando o con vos cerca no aparece gente nueva."));
            row("##crowdwalk", i18n::tr_lit("Personas caminando por las veredas"), &o.walking, 0, 300,
                i18n::tr_lit("Alrededor de la cámara, con el tráfico encendido y donde el mapa tiene veredas. Como mucho la mitad del "
                             "máximo."));
            done |= ImGui::Checkbox(i18n::tr_lit("Más o menos gente según el lugar, la hora y el clima"), &o.by_town);
            tip(i18n::tr_lit("Los números de arriba valen para una calle común al mediodía. Hay más donde paran muchas líneas y en las horas "
                             "pico, y menos de noche, en las afueras y con lluvia."));
            row("##police", i18n::tr_lit("Policías en las veredas"), &o.police, 0, 20,
                i18n::tr_lit("Caminan, se quedan parados en una esquina y a veces los llaman por radio. Si alguien queda en el suelo, se "
                             "acercan. Necesitan el tráfico encendido."));
            row("##needs", i18n::tr_lit("Con silla de ruedas, cochecito, bastón… (%)"), &o.needs, 0, 50,
                i18n::tr_lit("Cuántos van en silla de ruedas, con un cochecito, con un bebé en brazos, son ciegos o necesitan más lugar. "
                             "Tienen prioridad en los asientos."));
            row("##feel", i18n::tr_lit("Cuánto sienten los frenazos (%)"), &o.feel, 0, 150,
                i18n::tr_lit("Los pasajeros de tu bus: se inclinan, se quejan o se caen. Con 100 sienten todo, con 0 nada."));
            if (ImGui::Checkbox(i18n::tr_lit("Le preguntan cosas al chofer"), &o.questions)) people.limits_sent = false, done = true;
            tip(i18n::tr_lit("Si vas a su parada, si pueden bajar adelante, la rampa. Se contesta con los botones o con Ctrl+1 a Ctrl+4."));
            if (people.sim && !people.leaving)
                ImGui::TextDisabled(i18n::tr_lit("Ahora: %d esperando, %d caminando, %d en tu bus, %d en otros buses"), people.st.waiting, people.st.strolling,
                                    people.st.riding_mine,
                                    people.st.riding_ai);
        }
        ImGui::PopID();
        if (done) {
            std::ofstream f(people_file(), std::ios::trunc);
            f << "gente=" << (o.on ? 1 : 0) << "\ntope=" << o.most << "\ndetalle=" << o.skins << "\ncantidad=" << std::lround(o.density) << "\nparadas=" << o.stops
              << "\npor_parada=" << o.each << "\nparada_tope=" << o.stop_most << "\ncaminando=" << o.walking << "\nnecesidades=" << o.needs
              << "\npreguntas=" << (o.questions ? 1 : 0) << "\nsegun_lugar=" << (o.by_town ? 1 : 0) << "\nfrenazos=" << o.feel << "\npolicias=" << o.police << "\nversion=2\n";
        }
    };
    std::function<void()> wild_options_ref = [] {}; // (set where the birds are, mod_wildlife)
    std::function<void()> clip_options_ref = [] {}; // (mod_clips)
    ui::set_options_traffic_section([&]() {
        ai_life_options();
        ImGui::Separator();
        people_options();
        ImGui::Separator();
        clip_options_ref();
        ImGui::Separator();
        wild_options_ref();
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
    auto people_put_down = [&](PeopleShown& w) { // what they have with them off the card
        for (auto* ch : {&w.prop, &w.wheels[0], &w.wheels[1]})
            if (*ch != kNoChunk) renderer.release_chunk_gpu(*ch), *ch = kNoChunk;
    };
    auto people_clear = [&]() { // nothing of them is left on the card
        for (auto& [id, w] : people.shown) {
            people_undress(w);
            people_put_down(w);
        }
        for (auto& ch : people.props) {
            if (ch != kNoChunk) renderer.release_chunk_gpu(ch);
            ch = kNoChunk;
        }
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
            oo_people_set_stop_most(p.sim, people_opt.stop_most);
            oo_people_set_feel(p.sim, people_opt.feel * 0.01f);
            p.asks_sent = -1;
        }
        // (the questions are for the player: the editor at the wheel cannot answer, and its bus stood at the stop for good)
        if (const int asks = autopilot.on ? 2 : people_opt.questions ? 1 : 0; asks != p.asks_sent) {
            p.asks_sent = asks;
            oo_people_set_folk(p.sim, people_opt.needs * 0.01f, asks);
        }
        {
            const auto& wp = omsi::sky::weather_preset(panel.imgui_state().weather_id);
            oo_people_set_city(p.sim, wp.precip != 0 ? wp.precip_intensity : 0.f, wp.precip == 2 ? 1 : 0, people_opt.police, people_opt.by_town ? 1 : 0);
        }
        oo_people_set_dogs(p.sim, p.dogs);
        oo_people_set_arms(p.sim, p.arms.data(), p.arms.size());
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
            bus_riders_aboard = p.st.riding_mine;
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
            if (name.size() == 7 && name[0] == '#') { // (a plain colour: a uniform's)
                const auto rgb = std::strtoul(name.c_str() + 1, nullptr, 16);
                r.has_solid = true;
                r.solid_rgba[0] = static_cast<float>((rgb >> 16) & 255u) / 255.f, r.solid_rgba[1] = static_cast<float>((rgb >> 8) & 255u) / 255.f;
                r.solid_rgba[2] = static_cast<float>(rgb & 255u) / 255.f, r.solid_rgba[3] = 1.f;
                l.parts.push_back(std::move(r));
                continue;
            }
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
    // What somebody has with them, in their own frame (feet at the origin, y ahead, z up): 1 a wheelchair, 2 a pram,
    // 3 a baby in the arms, 4 a white cane, 5 to 8 an open umbrella of one colour or another; 9 and 10 the wheelchair's big
    // and small wheels, about their axle
    auto people_prop_mesh = [&](int kind) -> std::size_t {
        std::vector<omsi::o3d::Vertex> v;
        std::vector<std::uint32_t> idx;
        std::vector<omsi::gfx::dx12::ProcMeshSubrange> parts;
        const auto colour = [&](float r, float g, float b) {
            if (!parts.empty()) parts.back().index_count = static_cast<std::uint32_t>(idx.size()) - parts.back().index_start;
            omsi::gfx::dx12::ProcMeshSubrange s;
            s.index_start = static_cast<std::uint32_t>(idx.size());
            s.has_solid = true;
            s.solid_rgba[0] = r, s.solid_rgba[1] = g, s.solid_rgba[2] = b, s.solid_rgba[3] = 1.f;
            parts.push_back(std::move(s));
        };
        const auto face = [&](const float p[4][3], const float n[3]) {
            const auto b = static_cast<std::uint32_t>(v.size());
            for (int k = 0; k < 4; ++k) {
                omsi::o3d::Vertex q{};
                for (int c = 0; c < 3; ++c) q.position[c] = p[k][c], q.normal[c] = n[c];
                v.push_back(q);
            }
            idx.insert(idx.end(), {b, b + 1, b + 2, b, b + 2, b + 3, b + 2, b + 1, b, b + 3, b + 2, b});
        };
        // a bar from a to b, w wide
        const auto bar = [&](std::array<float, 3> a, std::array<float, 3> b, float w) {
            const XMVECTOR A = XMVectorSet(a[0], a[1], a[2], 0.f), B = XMVectorSet(b[0], b[1], b[2], 0.f), d = XMVector3Normalize(B - A);
            const XMVECTOR up = std::fabs(XMVectorGetZ(d)) > 0.9f ? XMVectorSet(1.f, 0.f, 0.f, 0.f) : XMVectorSet(0.f, 0.f, 1.f, 0.f);
            const XMVECTOR s = XMVector3Normalize(XMVector3Cross(d, up)) * (w * 0.5f), t = XMVector3Normalize(XMVector3Cross(s, d)) * (w * 0.5f);
            const XMVECTOR c[4] = {s + t, t - s, -s - t, s - t};
            for (int k = 0; k < 4; ++k) {
                XMFLOAT3 q[4], n;
                XMStoreFloat3(&q[0], A + c[k]), XMStoreFloat3(&q[1], A + c[(k + 1) % 4]), XMStoreFloat3(&q[2], B + c[(k + 1) % 4]), XMStoreFloat3(&q[3], B + c[k]);
                XMStoreFloat3(&n, XMVector3Normalize(c[k] + c[(k + 1) % 4]));
                const float pt[4][3] = {{q[0].x, q[0].y, q[0].z}, {q[1].x, q[1].y, q[1].z}, {q[2].x, q[2].y, q[2].z}, {q[3].x, q[3].y, q[3].z}}, nn[3] = {n.x, n.y, n.z};
                face(pt, nn);
            }
        };
        const auto ball = [&](std::array<float, 3> c, std::array<float, 3> r) { // (round, smooth)
            const auto b = static_cast<std::uint32_t>(v.size());
            for (int i = 0; i <= 8; ++i)
                for (int k = 0; k <= 12; ++k) {
                    const float e = 3.14159265f * static_cast<float>(i) / 8.f, w = 6.2831853f * static_cast<float>(k) / 12.f;
                    const float d[3] = {std::sin(e) * std::cos(w), std::sin(e) * std::sin(w), std::cos(e)};
                    omsi::o3d::Vertex q{};
                    for (int a = 0; a < 3; ++a) q.position[a] = c[a] + d[a] * r[a], q.normal[a] = d[a];
                    v.push_back(q);
                    const std::uint32_t p = b + static_cast<std::uint32_t>(i * 13 + k);
                    if (i < 8 && k < 12) idx.insert(idx.end(), {p, p + 1, p + 14, p, p + 14, p + 13, p + 14, p + 1, p, p + 13, p + 14, p});
                }
        };
        const auto box = [&](float x, float y, float z, float hx, float hy, float hz) { // (six sides)
            const float c[3] = {x, y, z}, h[3] = {hx, hy, hz};
            for (int f = 0; f < 6; ++f) {
                const int ax = f / 2, u = (ax + 1) % 3, w = (ax + 2) % 3;
                const float s = f % 2 ? 1.f : -1.f;
                float pt[4][3], n[3] = {0.f, 0.f, 0.f};
                n[ax] = s;
                for (int k = 0; k < 4; ++k) {
                    pt[k][ax] = c[ax] + s * h[ax];
                    pt[k][u] = c[u] + ((k == 1 || k == 2) ? h[u] : -h[u]);
                    pt[k][w] = c[w] + (k >= 2 ? h[w] : -h[w]);
                }
                face(pt, n);
            }
        };
        const auto wheel = [&](float x, float y, float r, float w) {
            constexpr int kN = 16;
            for (int k = 0; k < kN; ++k) {
                const float a = 6.2831853f * k / kN, b = 6.2831853f * (k + 1) / kN;
                bar({x, y + r * std::cos(a), r + r * std::sin(a)}, {x, y + r * std::cos(b), r + r * std::sin(b)}, w);
                if (k % 4 == 0 && r > 0.2f) bar({x, y, r}, {x, y + r * std::cos(a), r + r * std::sin(a)}, w * 0.35f);
            }
        };
        if (kind == 1) {
            colour(0.05f, 0.05f, 0.06f);
            box(0.f, 0.05f, 0.44f, 0.23f, 0.22f, 0.025f);  // seat
            box(0.f, -0.2f, 0.68f, 0.23f, 0.02f, 0.22f);   // back
            box(0.f, 0.52f, 0.1f, 0.2f, 0.08f, 0.012f);    // for the feet
            colour(0.62f, 0.64f, 0.68f);
            for (const float x : {-0.26f, 0.26f}) {
                bar({x, -0.2f, 0.3f}, {x, -0.22f, 0.95f}, 0.025f);
                bar({x, -0.22f, 0.95f}, {x, -0.36f, 0.95f}, 0.03f); // handles
                bar({x, -0.2f, 0.42f}, {x, 0.3f, 0.42f}, 0.025f);
                bar({x, 0.3f, 0.42f}, {x, 0.5f, 0.1f}, 0.025f);
                bar({x, -0.2f, 0.66f}, {x, 0.2f, 0.66f}, 0.035f);
            }
        } else if (kind == 2) {
            colour(0.05f, 0.05f, 0.06f);
            for (const float x : {-0.24f, 0.24f}) wheel(x, 0.55f, 0.11f, 0.035f), wheel(x, 1.05f, 0.11f, 0.035f);
            colour(0.62f, 0.64f, 0.68f);
            for (const float x : {-0.22f, 0.22f}) bar({x, 0.36f, 1.02f}, {x, 1.05f, 0.12f}, 0.025f), bar({x, 0.55f, 0.12f}, {x, 0.95f, 0.62f}, 0.025f);
            bar({-0.22f, 0.36f, 1.02f}, {0.22f, 0.36f, 1.02f}, 0.03f);
            colour(0.12f, 0.24f, 0.46f);
            box(0.f, 0.82f, 0.56f, 0.2f, 0.32f, 0.12f);
            box(0.f, 0.62f, 0.8f, 0.2f, 0.12f, 0.12f); // hood
        } else if (kind == 3) {
            colour(0.92f, 0.86f, 0.7f);
            ball({0.04f, 0.25f, 1.24f}, {0.2f, 0.09f, 0.095f}); // in a blanket, the head on the left arm
            colour(0.86f, 0.64f, 0.5f);
            ball({-0.17f, 0.25f, 1.3f}, {0.066f, 0.066f, 0.072f});
        } else if (kind == 9 || kind == 10) {
            const float r = kind == 9 ? 0.29f : 0.09f, x0 = kind == 9 ? 0.31f : 0.248f;
            const std::size_t first = v.size();
            colour(0.05f, 0.05f, 0.06f);
            for (const float x : {-x0, x0}) wheel(x, 0.f, r, 0.035f);
            colour(0.70f, 0.72f, 0.75f);
            if (kind == 9) // (what the hands push)
                for (const float x : {-x0 - 0.03f, x0 + 0.03f})
                    for (int k = 0; k < 16; ++k) {
                        const float a = 6.2831853f * k / 16.f, b = 6.2831853f * (k + 1) / 16.f;
                        bar({x, 0.25f * std::cos(a), r + 0.25f * std::sin(a)}, {x, 0.25f * std::cos(b), r + 0.25f * std::sin(b)}, 0.014f);
                    }
            else
                for (const float x : {-x0, x0}) bar({x, 0.f, r - 0.07f}, {x, 0.f, r + 0.07f}, 0.02f); // (so that one sees it turn)
            for (std::size_t k = first; k < v.size(); ++k) v[k].position[2] -= r;
        } else if (kind >= 5) {
            // (held in the left hand, leaning over the head: eight ribs, the cloth hollow between them)
            static constexpr float kCloth[4][3] = {{0.05f, 0.05f, 0.07f}, {0.10f, 0.14f, 0.30f}, {0.42f, 0.07f, 0.09f}, {0.16f, 0.28f, 0.20f}};
            const auto& k = kCloth[(kind - 5) & 3];
            colour(0.30f, 0.30f, 0.33f);
            bar({-0.208f, 0.237f, 1.25f}, {-0.135f, 0.15f, 2.09f}, 0.013f);
            colour(0.09f, 0.07f, 0.06f);
            bar({-0.208f, 0.237f, 1.25f}, {-0.197f, 0.223f, 1.38f}, 0.026f);
            colour(k[0], k[1], k[2]);
            constexpr int kSides = 16, kRings = 4;
            const auto at = [](int ring, int side) -> std::array<float, 3> {
                const float t = static_cast<float>(ring) / kRings, a = 6.2831853f * static_cast<float>(side) / kSides;
                const float r = 0.53f * t * (side % 2 ? 0.94f : 1.f); // (in between two ribs the edge comes in)
                return {-0.137f + r * std::cos(a), 0.152f + r * std::sin(a), 2.06f - 0.215f * t * t + (side % 2 ? 0.012f * t : 0.f)};
            };
            for (int ring = 0; ring < kRings; ++ring)
                for (int side = 0; side < kSides; ++side) {
                    const std::array<float, 3> q[4] = {at(ring, side), at(ring + 1, side), at(ring + 1, side + 1), at(ring, side + 1)};
                    float pt[4][3];
                    for (int c = 0; c < 4; ++c)
                        for (int d = 0; d < 3; ++d) pt[c][d] = q[c][d];
                    XMFLOAT3 n;
                    const float a = 6.2831853f * (static_cast<float>(side) + 0.5f) / kSides, lean = 0.8f * (static_cast<float>(ring) + 0.5f) / kRings;
                    XMStoreFloat3(&n, XMVector3Normalize(XMVectorSet(lean * std::cos(a), lean * std::sin(a), 1.f, 0.f)));
                    const float nn[3] = {n.x, n.y, n.z};
                    face(pt, nn);
                }
        } else {
            colour(0.95f, 0.95f, 0.95f);
            bar({0.27f, 0.36f, 0.95f}, {0.08f, 1.1f, 0.12f}, 0.022f);
            colour(0.8f, 0.1f, 0.08f);
            bar({0.08f, 1.1f, 0.12f}, {0.055f, 1.2f, 0.01f}, 0.024f);
        }
        parts.back().index_count = static_cast<std::uint32_t>(idx.size()) - parts.back().index_start;
        if (!renderer.append_textured_mesh_merged(v.data(), static_cast<std::uint32_t>(v.size()), idx.data(), static_cast<std::uint32_t>(idx.size()), parts)) return kNoChunk;
        const std::size_t ch = renderer.chunk_count() - 1;
        (void)renderer.make_chunk_person(ch, nullptr, static_cast<std::uint32_t>(v.size())); // (never picked with the mouse)
        renderer.set_chunk_visible(ch, false);
        return ch;
    };
    // What somebody says (OoFolkEvent kind 9)
    auto people_line = [](int what) -> const char* {
        namespace i18n = omsi::ui::i18n;
        switch (what) {
        case 1: return i18n::tr_lit("Gracias, ya estoy bien.");
        case 2: return i18n::tr_lit("¿Está bien? Venga, lo ayudo.");
        case 3: return i18n::tr_lit("¡Ya va, ya va!");
        case 4: return i18n::tr_lit("¡Buen día!");
        case 5: return i18n::tr_lit("¿Alguien me ayuda a levantarme?");
        case 6: return i18n::tr_lit("¡Atropellaron a alguien!");
        case 7: return i18n::tr_lit("¿Alguien me ayuda a subir con la silla?");
        case 8: return i18n::tr_lit("Yo lo ayudo.");
        default: return nullptr;
        }
    };
    (void)people_line;
    auto people_draw = [&](double now, float dt) {
        auto& p = people;
        const auto t0 = std::chrono::steady_clock::now();
        ++p.round;
        p.all.resize(1024);
#ifdef OO_BODY_API
        {
            // (without its head: the view is from inside it; on a seat, from where the hip meets it)
            auto& q = player_body;
            if (q.on || q.drawn) oo_people_body(p.sim, q.on ? 2 : 0, q.human, q.x, q.y, q.z + (q.sit ? 0.87f : 0.f), q.yaw * 57.29578f, q.speed, q.sit ? 1 : 0);
            q.drawn = q.on;
        }
#endif
        p.n = oo_people_picture(p.sim, omsi_bus ? omsi_bus->oo : nullptr, dt, p.all.data(), p.all.size());
        // (tests, FEDITOR_CHECK_FLOAT=1: who is in the air over what is drawn under them, every two seconds)
        static const bool s_float = std::getenv("FEDITOR_CHECK_FLOAT") != nullptr;
        static double s_float_t = 0.0;
        if (s_float && now - s_float_t > 2.0 && ((ai_traffic && oo_traffic_car_count(ai_traffic) > 0) || now - s_float_t > 4.0)) { // (the cars at rest, if it can be)
            s_float_t = now;
            int total[2]{}, high[2]{};
            const auto look = [&](int kind, std::uint64_t id, float x, float y, float z) {
                ++total[kind];
                const float under = bus_ground(x, y, z + 0.5f, 0.f), d = z - under;
                if (d < 0.6f) return;
                ++high[kind];
                float known = 0.f;
                const bool has = ai_ground_known(x, y, known);
                const auto lane = ai_lane_top.find(ai_ground_key(static_cast<int>(std::floor(x / kAiLaneCell)), static_cast<int>(std::floor(y / kAiLaneCell))));
                char b[240];
                std::snprintf(b, sizeof(b), "FLOAT %s %llu at %.1f %.1f %.2f: %.2f over %.2f, terrain %.2f, table %.2f%s, lane %.2f, eye %.0f m", kind ? "person" : "car",
                              static_cast<unsigned long long>(id), x, y, z, d, under, sample_terrain_editor_xy(x, y), known, has ? "" : " (none)",
                              lane != ai_lane_top.end() ? lane->second : -1.f, std::hypot(x - p.view.x, y - p.view.y));
                log::info(b);
            };
            for (std::size_t i = 0; i < p.n; ++i)
                if (!p.all[i].bus) look(1, p.all[i].id, p.all[i].m[12], p.all[i].m[13], p.all[i].m[14]);
            for (std::int32_t i = ai_traffic ? oo_traffic_car_count(ai_traffic) - 1 : -1; i >= 0; --i) {
                std::uint64_t id = 0;
                std::int32_t n = 0;
                float m[16]{};
                if (oo_traffic_car(ai_traffic, i, &id, &n) && oo_traffic_car_body(ai_traffic, i, m) && m[14] > -50000.f) look(0, id, m[12], m[13], m[14]);
            }
            log::info("FLOAT cars " + std::to_string(high[0]) + " of " + std::to_string(total[0]) + ", people " + std::to_string(high[1]) + " of " + std::to_string(total[1]));
        }
        int make = 2; // meshes put on the card this frame at the most
        static std::vector<float> s_skin;
        for (std::size_t i = 0; i < p.n; ++i) {
            const OoPerson& q = p.all[i];
            PeopleLook& l = people_look(q.look);
            if (l.bad) continue;
            PeopleShown& w = p.shown[q.id];
            const int has = q.prop & 15; // (16: a dog's lead, drawn with the dog)
            const int prop = has == 5 ? 5 + static_cast<int>((q.id * 2654435761u) >> 30) : has >= 1 && has <= 4 ? has : 0;
            if (w.prop != kNoChunk && w.prop_kind != prop) people_put_down(w);
            if (prop == 1)
                for (std::size_t k = 0; k < 2; ++k) {
                    if (w.wheels[k] != kNoChunk) continue;
                    auto& first = p.props[9 + k];
                    if (first == kNoChunk) first = people_prop_mesh(9 + static_cast<int>(k));
                    if (first != kNoChunk)
                        if (const auto c = renderer.clone_chunk(first)) w.wheels[k] = *c, renderer.set_chunk_visible(*c, false);
                    w.rolled = -1.f;
                }
            if (prop && w.prop == kNoChunk) {
                auto& first = p.props[static_cast<std::size_t>(prop)];
                if (first == kNoChunk) first = people_prop_mesh(prop);
                if (first != kNoChunk)
                    if (const auto c = renderer.clone_chunk(first)) w.prop = *c, w.prop_kind = prop, renderer.set_chunk_visible(*c, false);
            }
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
                if (std::all_of(l.parts.begin(), l.parts.end(), [&](const omsi::gfx::dx12::ProcMeshSubrange& r) { return r.has_solid || renderer.texture_file_resident(r.texture_path); })) {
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
            if (w.pose < 0 && skin && (q.moves != 0 || w.at._44 == 0.f)) {
                s_skin.resize(oo_people_skin(p.sim, q.skin, nullptr, 0));
                if (!s_skin.empty() && oo_people_skin(p.sim, q.skin, s_skin.data(), s_skin.size()) == s_skin.size())
                    (void)renderer.update_chunk_skin(w.chunk, s_skin.data(), static_cast<std::uint32_t>(s_skin.size() / 6));
            }
            XMFLOAT4X4 m{};
            std::memcpy(&m, q.m, sizeof(m));
            if (p.hand && q.id == p.hand) {
                const float s = std::sin(p.hand_at[3]), c = std::cos(p.hand_at[3]);
                m = XMFLOAT4X4(c, -s, 0.f, 0.f, s, c, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, p.hand_at[0], p.hand_at[1], p.hand_at[2], 1.f);
            }
            if (q.bus != 0 && q.bus != UINT64_MAX) // (a car is drawn between two steps, turning too: they go with it)
                if (const auto it = ai_traffic_cars.find(q.bus); it != ai_traffic_cars.end() && !it->second.base.empty()) ai_car_carry(it->second, m);
            if (w.prop_kind == 1 && w.prop != kNoChunk && (w.rolled != q.rolled || std::memcmp(&m, &w.at, sizeof(m)) != 0)) {
                // (ahead: the top of the wheel goes forward)
                static constexpr float kAxle[2][2] = {{-0.08f, 0.29f}, {0.42f, 0.09f}}; // where along the chair, and the radius
                w.rolled = q.rolled;
                for (std::size_t k = 0; k < 2; ++k) {
                    if (w.wheels[k] == kNoChunk) continue;
                    const float r = kAxle[k][1];
                    const XMMATRIX turn = XMMatrixRotationX(-std::fmod(q.rolled / r, 6.2831853f)) * XMMatrixTranslation(0.f, kAxle[k][0], r) * XMLoadFloat4x4(&m);
                    renderer.set_chunk_world_matrix(w.wheels[k], store_world_transposed(turn).data());
                    if (q.bus == UINT64_MAX) renderer.set_chunk_world_lo(w.wheels[k], q.lo[0], q.lo[1], q.lo[2]);
                    renderer.set_chunk_visible(w.wheels[k], true);
                }
            }
            if (std::memcmp(&m, &w.at, sizeof(m)) != 0) {
                w.at = m;
                renderer.set_chunk_world_matrix(w.chunk, store_world_transposed(XMLoadFloat4x4(&m)).data());
                if (q.bus == UINT64_MAX) renderer.set_chunk_world_lo(w.chunk, q.lo[0], q.lo[1], q.lo[2]);
            }
            if (w.prop != kNoChunk) {
                renderer.set_chunk_world_matrix(w.prop, store_world_transposed(XMLoadFloat4x4(&m)).data());
                if (q.bus == UINT64_MAX) renderer.set_chunk_world_lo(w.prop, q.lo[0], q.lo[1], q.lo[2]);
                renderer.set_chunk_visible(w.prop, true);
            }
            renderer.set_chunk_visible(w.chunk, true);
        }
        for (auto it = p.shown.begin(); it != p.shown.end();) {
            if (it->second.seen == p.round) {
                ++it;
                continue;
            }
            people_undress(it->second);
            people_put_down(it->second);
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
                for (const auto ch : {w.chunk, w.prop, w.wheels[0], w.wheels[1]})
                    if (ch != kNoChunk) renderer.set_chunk_visible(ch, false);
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
        if (p.sim) people_draw(now, dt);
    };
