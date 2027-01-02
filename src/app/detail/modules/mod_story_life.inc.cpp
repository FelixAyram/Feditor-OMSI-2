    // ===== The story: homes, service stations, how the vehicles are, the trips of the lines ==========================
    // (inside mod_story, which has the state)
    const auto story_part = [](float v) { return (std::clamp)(v, 0.f, 1.f); };
    // What it runs on: 0 the legs, 1 fuel, 2 a battery
    auto story_burns = [&](const std::string& file) {
        std::string k = file;
        for (char& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto* c = story_car(file);
        if ((c ? c->kind == 0 : k.find("bici") != std::string::npos)) return k.find("monopat") != std::string::npos || k.find("electr") != std::string::npos ? 2 : 0;
        return 1;
    };
    const auto story_range = [](int kind) { return kind == 0 ? 22.0 : kind == 1 ? 110.0 : kind == 2 ? 75.0 : kind == 3 ? 60.0 : 110.0; }; // km
    const auto story_fill = [](int kind) { return kind == 0 ? 2.0 : kind == 1 ? 11.0 : kind == 2 ? 42.0 : kind == 3 ? 58.0 : 140.0; };   // $ from empty
    // A vehicle out of the company's or the rental's yard: the cheaper, the worse. sold: bought, in better care
    auto story_make_state = [&](const std::string& file, int way) { // 0 rented, 1 bought, 2 lent for a line
        StoryVeh q;
        q.file = file;
        const auto r = [&](double lo, double hi) { return static_cast<float>(story_random(lo, hi)); };
        const auto* c = story_car(file);
        const int kind = c ? c->kind : 4;
        const double lo[5] = {250, 1400, 7500, 16000, 45000}, hi[5] = {550, 4200, 24000, 32000, 150000};
        const float good = c ? story_part(static_cast<float>((c->price - lo[kind]) / (hi[kind] - lo[kind]))) : 0.5f;
        if (way == 0) q.engine = 0.5f + 0.4f * good + r(0.0, 0.08), q.brakes = 0.55f + 0.35f * good + r(0.0, 0.08), q.gears = (1.f - good) * r(0.4, 0.95), q.dirt = r(0.1, 0.9), q.fuel = r(0.35, 0.75);
        else if (way == 1) q.engine = 0.82f + 0.15f * good, q.brakes = 0.85f + 0.13f * good, q.gears = 0.25f * (1.f - good), q.dirt = 0.05f;
        else {
            // (each of its troubles or not; the company likes who is kind and drives well, and gives them better ones)
            const double luck = 0.35 + 0.1 * story_tier(3) + 0.0025 * story.kind;
            const auto fine = [&] { return story_random(0.0, 1.0) < luck; };
            q.engine = fine() ? 1.f : r(0.68, 0.9), q.brakes = fine() ? 1.f : r(0.6, 0.85), q.gears = fine() ? 0.f : r(0.3, 0.9), q.dirt = fine() ? 0.f : r(0.3, 1.0);
        }
        if (way != 1 && kind > 0 && story_random(0.0, 1.0) < 0.4) q.soft = r(0.2, 0.5), q.wheel = static_cast<int>(story_random(0.0, kind == 1 ? 1.99 : 3.99));
        if (kind == 0) q.engine = 1.f, q.gears = 0.f;
        q.engine = story_part(q.engine), q.brakes = story_part(q.brakes);
        return q;
    };
    // The one of a vehicle of theirs (made the first time it is asked for), or of the bus they were lent; none: not theirs
    auto story_state = [&](const std::string& rel) -> StoryVeh* {
        auto& s = story;
        if (s.line_at >= 2 && !s.line.own && story_same(s.line.bus, rel)) return &s.line.state;
        const bool own = story_owns(rel);
        if (!own && !(!s.rented.empty() && story_same(s.rented, rel))) return nullptr;
        for (auto& q : s.vehs)
            if (story_same(q.file, rel)) return &q;
        s.vehs.push_back(story_make_state(rel, own ? 1 : 0));
        s.dirty = true;
        return &s.vehs.back();
    };
    auto story_forget = [&](const std::string& rel) { std::erase_if(story.vehs, [&](const StoryVeh& q) { return story_same(q.file, rel); }); };
    // In words; bad: how many troubles
    auto story_troubles = [&](const StoryVeh& q, int* bad = nullptr) {
        namespace i18n = omsi::ui::i18n;
        std::string out;
        int n = 0;
        const auto add = [&](const char* t) { out += (n++ ? ", " : "") + std::string(t); };
        if (q.brakes < 0.72f) add(i18n::tr_lit("frenos muy gastados"));
        else if (q.brakes < 0.9f) add(i18n::tr_lit("frenos lentos"));
        if (q.engine < 0.72f) add(i18n::tr_lit("motor sin fuerza"));
        else if (q.engine < 0.9f) add(i18n::tr_lit("motor cansado"));
        if (q.gears > 0.3f) add(i18n::tr_lit("caja ruidosa"));
        if (q.soft > 0.12f) add(i18n::tr_lit("una rueda desinflada"));
        if (q.dirt > 0.45f) add(i18n::tr_lit("sucio"));
        if (bad) *bad = n;
        return n ? out : std::string(i18n::tr_lit("en buen estado"));
    };
    auto story_mend_cost = [&](const StoryVeh& q) {
        const auto* c = story_car(q.file);
        const double worth = c ? c->price : 9000.0;
        return std::round(((1.0 - q.engine) * 0.09 + (1.0 - q.brakes) * 0.05 + q.gears * 0.03) * worth);
    };
    // Onto the vehicle being driven: its pull, its brakes, the howl of its gearbox, its dirt, the soft tyre
    auto story_apply = [&](double now) {
        static OoBus* s_on = nullptr;
        static double s_t = -10.0;
        if (!omsi_bus || !omsi_bus->oo) return;
        auto& b = *omsi_bus;
        const StoryVeh* q = story.on ? story_state(story_rel(b.bus_file)) : nullptr;
        if (s_on == b.oo && q && now - s_t < 0.5) return;
        if (!q && s_on != b.oo) return;
        s_t = now;
        const StoryVeh fresh;
        const StoryVeh& w = q ? *q : fresh;
        const auto* c = story_car(w.file);
        const bool burns = q && story_burns(w.file) != 0;
        // (a cheap one also has a weak engine to begin with)
        const float weak = q && c && c->kind == 2 ? 0.72f + 0.28f * story_part((static_cast<float>(c->price) - 7500.f) / 9000.f) : 1.f;
        oo_set_wear(b.oo, w.engine * weak, w.brakes, w.gears, burns && w.fuel <= 0.f ? 1 : 0);
        oo_set_var(b.oo, "Dirt_Norm", w.dirt);
        if (b.vol && b.wsent.size() == b.wset.size())
            for (std::size_t i = 0; i < b.wset.size(); ++i) { // (never into its own saved setup)
                OoWheelSetup have{}, want = b.wsent[i];
                if (want.psi_nominal <= 0.f || oo_wheel_setup_get(b.oo, static_cast<int32_t>(i), &have) == 0) continue;
                if (static_cast<int>(i) == w.wheel) want.psi *= 1.f - w.soft;
                if (std::fabs(have.psi - want.psi) > 0.5f) oo_wheel_setup_set(b.oo, static_cast<int32_t>(i), &want);
            }
        s_on = q ? b.oo : nullptr;
    };
    auto story_near_place = [&](std::vector<StoryPlace>& v, float x, float y, float r, bool mine_only) -> StoryPlace* {
        StoryPlace* best = nullptr;
        double d = r;
        for (auto& p : v) {
            if (p.map != story.map || (mine_only && !p.mine)) continue;
            if (const double e = std::hypot(p.x - tile_ox - x, p.y - tile_oy - y); e < d) d = e, best = &p;
        }
        return best;
    };
    auto story_home_index = [&](const StoryPlace* p) { return p ? static_cast<int>(p - story.homes.data()) : -1; };
    auto story_has_home = [&]() { return std::any_of(story.homes.begin(), story.homes.end(), [&](const StoryPlace& p) { return p.mine && p.map == story.map; }); };
    const auto story_home_name = [](int t) {
        namespace i18n = omsi::ui::i18n;
        return t == 0 ? i18n::tr_lit("Casa sencilla") : t == 1 ? i18n::tr_lit("Casa con patio") : t == 2 ? i18n::tr_lit("Chalet") : i18n::tr_lit("Casa grande");
    };
    // (the first one of a map is within reach of who begins)
    auto story_home_price = [&](const StoryPlace& p) { return story_has_home() ? p.price : p.tier == 0 ? 0 : p.tier == 1 ? 600 : p.tier == 2 ? 1200 : p.price; };
    auto story_garage_count = [&](int home) { return static_cast<int>(std::count_if(story.vehs.begin(), story.vehs.end(), [&](const StoryVeh& q) { return q.home == home; })); };
    // The end of the day at the company: the day's wage, and the next one by how it was driven
    auto story_payday = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        if (!s.shift_trips) return;
        const double mean = s.shift_stars / s.shift_trips;
        s.money += std::round(s.wage);
        story_note(std::string(i18n::tr_lit("Sueldo del día")) + "  +" + story_money(s.wage), 1);
        if (mean >= 4.0) s.wage = (std::min)(5000.0, s.wage * 1.08), story_note(std::string(i18n::tr_lit("Manejaste bien: la empresa te aumenta el sueldo a")) + " " + story_money(s.wage), 1);
        else if (mean < 2.5) s.wage = (std::max)(40.0, s.wage * 0.93), story_note(std::string(i18n::tr_lit("Quejas en la empresa: tu sueldo baja a")) + " " + story_money(s.wage), 2);
        s.shift_trips = 0, s.shift_stars = s.shift_t = 0.0;
        s.dirty = true;
    };
    auto story_sleep = [&](const StoryPlace& p) {
        auto& s = story;
        const float rest[4] = {85.f, 92.f, 100.f, 100.f};
        s.sleep = (std::max)(s.sleep, rest[(std::clamp)(p.tier, 0, 3)]);
        s.energy = 100.f, s.tired = false;
        s.hunger = (std::max)(5.f, s.hunger - 18.f);
        auto& st = panel.imgui_state();
        st.sim_hour = std::fmod(st.sim_hour + 8.f, 24.f);
        s.place_t = story_now();
        story_meta_new();
        s.lines_t = s.orders_t = -1e9;
        story_payday();
        story_note(omsi::ui::i18n::tr_lit("Dormiste ocho horas."), 1);
        story_save();
    };
    // Kept under its name as well
    auto story_save_slot = [&](std::string name) {
        namespace i18n = omsi::ui::i18n;
        for (char& c : name)
            if (static_cast<unsigned char>(c) < 32 || std::strchr("\\/:*?\"<>|=", c)) c = ' ';
        while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
        while (!name.empty() && name.front() == ' ') name.erase(name.begin());
        if (name.empty()) return story_note(i18n::tr_lit("Escribí un nombre para la partida."), 2);
        story.slot = name;
        std::error_code ec;
        std::filesystem::create_directories(story_slots(), ec);
        story_save();
        if (story_write(story_slots() / std::filesystem::u8path(name + ".txt"))) story_note(std::string(i18n::tr_lit("Partida guardada")) + ": " + name, 1);
        else story_note(i18n::tr_lit("No se pudo guardar la partida."), 2);
    };
    auto story_load_slot = [&](const std::filesystem::path& p) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        if (story_lines(p).empty()) return story_note(i18n::tr_lit("Esa partida no se puede leer."), 2);
        story_save();
        if (!s.slot.empty()) (void)story_write(story_slots() / std::filesystem::u8path(s.slot + ".txt")); // (the one being played stays as it is now)
        if (s.job != StoryJob::None) story_drop_job(false);
        s.line_at = 0, s.order = 0, s.orders.clear(), s.lines.clear(), s.lines_t = s.orders_t = -1e9, s.nav = false;
        story_shared.goal = false;
        story_read(p);
        s.on = true, s.dirty = true;
        story_note(std::string(i18n::tr_lit("Partida cargada")) + ": " + s.slot, 1);
    };

    // From the beginning again; the one being played stays as it is under its name
    auto story_new = [&]() {
        auto& s = story;
        story_save();
        if (!s.slot.empty()) (void)story_write(story_slots() / std::filesystem::u8path(s.slot + ".txt"));
        if (s.job != StoryJob::None) story_drop_job(false);
        s.line_at = 0, s.line_bus = nullptr, s.order = 0, s.orders.clear(), s.lines.clear(), s.lines_t = s.orders_t = -1e9, s.nav = false;
        story_shared.goal = false;
        const Story fresh{};
        s.money = fresh.money, s.xp = s.jobs = s.crashes = 0, s.stars = 0.0, s.hunger = s.energy = s.sleep = 100.f, s.kind = 50.f, s.rented.clear(), s.rent_share = true, s.day_s = 0.0;
        s.employed = true, s.wage = fresh.wage, s.shift_t = s.shift_stars = 0.0, s.shift_trips = 0, s.slot.clear();
        s.owned.clear(), s.vehs.clear(), s.homes.clear(), s.pumps.clear(), s.debts.clear(), s.pay_t = 0.0, s.clients.clear(), s.chain = 0;
        for (auto& c : s.cat) c = {};
        story_meta_new();
        s.on = s.dirty = true;
        story_note(omsi::ui::i18n::tr_lit("Partida nueva. ¡Suerte!"), 1);
    };
    // The name the map's homes and vehicles are kept under
    auto story_map_name = [&]() {
        auto& s = story;
        if (!s.map.empty()) return;
        s.map = story_u8(cfg.global.root.filename().empty() ? cfg.global.root.parent_path().filename() : cfg.global.root.filename());
        if (s.map.ends_with("_actual")) s.map.resize(s.map.size() - 7); // (the editor's working copy)
        for (char& c : s.map)
            if (c == '|') c = ' ';
    };

    // --- the lines that need a driver
    auto story_line_km = [&](const omsi::duty::Choice& c, StoryLine& o) -> bool {
        const auto& d = omsi::tt::global_tt_man().data;
        if (c.trip_index < 0 || static_cast<std::size_t>(c.trip_index) >= d.trips.size()) return false;
        const auto& t = d.trips[static_cast<std::size_t>(c.trip_index)];
        if (t.stations.size() < 2) return false;
        double m = 0.0;
        float was[3] = {0.f, 0.f, 0.f}, p[3];
        bool have = false, exact = false;
        for (std::size_t i = 0; i < t.stations.size(); ++i) {
            if (!duty_stop_pos(t.stations[i].object_id, t.stations[i].tile_index, p, exact)) {
                if (!i) return false;
                continue;
            }
            if (!i) o.x = p[0] + tile_ox, o.y = p[1] + tile_oy, o.z = p[2], o.exact = exact, o.stop = t.stations[i].object_id, o.tile = t.stations[i].tile_index;
            if (have) m += std::hypot(p[0] - was[0], p[1] - was[1]);
            std::copy(p, p + 3, was);
            have = true;
        }
        o.km = m * 0.0013;
        return true;
    };
    auto story_find_lines = [&](double now) {
        auto& s = story;
        s.lines_t = now;
        s.lines.clear();
        if (!omsi::tt::global_tt_man().ensure_loaded(cfg.global.root)) return;
        static std::vector<omsi::duty::Choice> s_all;
        static std::string s_map;
        if (s_map != s.map) s_map = s.map, s_all = omsi::duty::choices();
        std::vector<const StoryCar*> buses;
        for (const auto& c : s.cars)
            if (c.kind == 4) buses.push_back(&c);
        if (s_all.empty()) return;
        const double hour = panel.imgui_state().sim_hour * 3600.0;
        // (who is kind and known is wanted more)
        const std::size_t want = static_cast<std::size_t>(3 + story_tier(3) + static_cast<int>(s.kind / 30.f));
        std::unordered_set<int> had;
        for (int tries = 0; tries < 400 && s.lines.size() < want; ++tries) {
            const auto& c = s_all[static_cast<std::size_t>(story_random(0.0, static_cast<double>(s_all.size()) - 0.01))];
            const double wait = std::fmod(c.departure_s - hour + 86400.0, 86400.0);
            if (c.stop_count < 3 || (tries < 250 && (wait < 300.0 || wait > 7200.0)) || !had.insert(c.trip_index).second) continue;
            StoryLine o;
            o.pick = c;
            if (!story_line_km(c, o)) continue;
            if (!buses.empty()) {
                const auto* bus = buses[static_cast<std::size_t>(story_random(0.0, static_cast<double>(buses.size()) - 0.01))];
                o.bus = bus->file, o.bus_name = bus->name;
                o.state = story_make_state(bus->file, 2);
            }
            int bad = 0;
            (void)story_troubles(o.state, &bad);
            // (a bus in a bad way pays a little more; long routes go to the higher steps by paying them better)
            o.pay = std::round((16.0 + c.stop_count * 2.6 + o.km * 2.4 + bad * 3.0) * kStoryPay[story_tier(3)] * (0.9 + 0.0025 * s.kind));
            s.lines.push_back(std::move(o));
        }
        std::sort(s.lines.begin(), s.lines.end(), [](const StoryLine& a, const StoryLine& b) { return a.pay < b.pay; });
        log::info("story: " + std::to_string(s.lines.size()) + " lines want a driver");
    };
    auto story_line_goal = [&]() {
        auto& s = story;
        story_goal(s.line.x, s.line.y, s.line.z, s.line.pick.from.empty() ? omsi::ui::i18n::tr_lit("Primera parada") : s.line.pick.from);
    };
    auto story_line_take = [&](const StoryLine& o, bool own, double now) {
        auto& s = story;
        s.line = o, s.line.own = own, s.line_at = 1, s.line_t = now, s.line_bus = nullptr, s.line_moved = false, s.nav = false;
        if (own) s.line.pay = std::round(o.pay * 1.5);
        std::erase_if(s.lines, [&](const StoryLine& q) { return q.pick.trip_index == o.pick.trip_index; });
        story_line_goal();
        log::info("story: line '" + o.pick.line + "' taken, bus '" + o.bus + "', " + std::to_string(o.km) + " km");
    };
    auto story_line_bus_gone = [&]() { // the lent one goes back to its yard
        auto& s = story;
        if (!s.line_bus) return;
        if (omsi_bus && omsi_bus.get() == s.line_bus) despawn_omsi_bus();
        else
            for (std::size_t i = 0; i < parked_buses.size(); ++i)
                if (parked_buses[i].get() == s.line_bus) {
                    bus_release(*parked_buses[i]);
                    parked_buses.erase(parked_buses.begin() + static_cast<std::ptrdiff_t>(i));
                    break;
                }
        s.line_bus = nullptr;
    };
    auto story_line_drop = [&](bool fault) {
        auto& s = story;
        if (!s.line_at) return;
        const bool there = s.line_at >= 2;
        if (s.line_at == 3) omsi::duty::stop();
        if (fault && s.line_at < 4) {
            ++s.cat[3].jobs, s.cat[3].stars += 1.0, ++s.jobs, s.stars += 1.0;
            story_kind(-2.f);
            story_note(omsi::ui::i18n::tr_lit("Dejaste el trabajo: baja tu puntaje."), 2);
        }
        if (there && !s.line.own && !(bus_drive_active && omsi_bus && omsi_bus.get() == s.line_bus)) story_line_bus_gone();
        else if (there && !s.line.own) {
            s.line_at = 4, s.dirty = true; // (still at its wheel: it goes once they have got off)
            return;
        }
        s.line_at = 0, s.line_bus = nullptr, s.dirty = true;
        story_shared.goal = false;
    };
    auto story_line_tick = [&](double now, bool driving, float kmh, float x, float y) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        auto& l = s.line;
        const auto duty = omsi::duty::current();
        static double s_look = 0.0;
        if (s.line_at == 1 && !l.exact && now - s_look > 1.0) {
            s_look = now;
            float p[3];
            bool exact = false;
            if (duty_stop_pos(l.stop, l.tile, p, exact) && exact) {
                l.x = p[0] + tile_ox, l.y = p[1] + tile_oy, l.z = p[2], l.exact = true;
                story_line_goal();
                if (s.line_moved && coop_walk_active) walk.x = p[0] + 2.f, walk.y = p[1], walk.z = coop_ground(walk.x, walk.y, p[2] + 2.5f);
            }
        }
        const float d = std::hypot(static_cast<float>(l.x - tile_ox) - x, static_cast<float>(l.y - tile_oy) - y);
        const auto begin = [&]() {
            const bool was_first = duty_ui.at_first, was_clock = duty_ui.set_clock;
            duty_ui.at_first = duty_ui.set_clock = true;
            const bool ok = duty_begin(l.pick);
            duty_ui.at_first = was_first, duty_ui.set_clock = was_clock;
            story_shared.goal = false;
            if (!ok) return story_line_drop(false);
            s.line_at = 3, s.line_t = now;
            omsi::duty::panel_open() = false;
        };
        const bool in_it = driving && (l.own ? story_same(story_rel(omsi_bus->bus_file), l.bus) : omsi_bus.get() == s.line_bus);
        switch (s.line_at) {
        case 1:
            if (duty.active) return story_line_drop(true);
            if (!l.exact || d > 90.f) break;
            if (l.own) {
                if (in_it && d < 70.f && kmh < 3.f) begin();
                break;
            }
            if (!coop_walk_active) {
                static double s_said = -100.0;
                if (kmh < 3.f && now - s_said > 25.0) s_said = now, story_note(i18n::tr_lit("Dejá tu vehículo acá y bajate con F7: el colectivo te espera en la parada."));
                break;
            }
            if (float p[4]; !pending_bus_spawn && story_place(static_cast<float>(l.x - tile_ox), static_cast<float>(l.y - tile_oy), 0.f, 90.f, true, p, 0)) {
                bus_spawn_at = std::array<float, 3>{p[0], p[1], p[3]};
                bus_spawn_keep_next = omsi_bus != nullptr;
                const void* before = omsi_bus.get();
                request_spawn_omsi_bus(story_u8(cfg.omsi_root / std::filesystem::u8path(l.bus)));
                s.line_bus = before; // (until it is there: the one before it)
                s.line_at = 2, s.line_t = now, s.line_here = false;
                story_note(i18n::tr_lit("Tu colectivo está llegando a la parada. Subite con F7."));
            }
            break;
        case 2: {
            const bool there = omsi_bus && story_same(story_rel(omsi_bus->bus_file), l.bus);
            if (there && !pending_bus_spawn && !s.line_here && omsi_bus.get() != s.line_bus) s.line_here = true, s.line_bus = omsi_bus.get();
            if (duty.active) return story_line_drop(true);
            if (s.line_here && driving && omsi_bus.get() == s.line_bus) begin();
            else if (!pending_bus_spawn && !s.line_here && now - s.line_t > 20.0) { // (it did not load: another one)
                s.line_bus = nullptr, s.line_at = 1;
                std::vector<const StoryCar*> buses;
                for (const auto& c : s.cars)
                    if (c.kind == 4) buses.push_back(&c);
                if (!buses.empty()) {
                    const auto* c = buses[static_cast<std::size_t>(story_random(0.0, static_cast<double>(buses.size()) - 0.01))];
                    l.bus = c->file, l.bus_name = c->name;
                }
            }
            break;
        }
        case 3:
            if (!duty.active && now - s.line_t > 3.0) story_line_drop(true); // (given up on the way)
            break;
        case 4:
            if (l.own) s.line_at = 0;
            else if (!driving && coop_walk_active) {
                const OmsiBusInst* b = omsi_bus && omsi_bus.get() == s.line_bus ? omsi_bus.get() : nullptr;
                for (const auto& q : parked_buses)
                    if (q.get() == s.line_bus) b = q.get();
                if (!b || std::hypot(b->x - x, b->y - y) > 28.f) {
                    story_line_bus_gone();
                    s.line_at = 0;
                }
            } else if (driving && !in_it) {
                story_line_bus_gone();
                s.line_at = 0;
            }
            break;
        default: break;
        }
    };
    // Homes and service stations of this map, one at a time as its streets load; the player's own things, every frame
    auto story_life = [&](double now, float dt, bool driving, bool mine, int kind, float kmh, float x, float y) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        (void)mine;
        static double s_place = 0.0;
        if (now - s_place > 1.5 && (driving || coop_walk_active)) {
            s_place = now;
            const auto count = [&](const std::vector<StoryPlace>& v) { return std::count_if(v.begin(), v.end(), [&](const StoryPlace& p) { return p.map == s.map; }); };
            const auto apart = [&](const std::vector<StoryPlace>& v, float px, float py) {
                double d = 1e9;
                for (const auto& p : v)
                    if (p.map == s.map) d = (std::min)(d, std::hypot(p.x - tile_ox - px, p.y - tile_oy - py));
                return d;
            };
            const auto homes = count(s.homes), pumps = count(s.pumps);
            float p[4];
            const auto keep = [&](std::vector<StoryPlace>& v, int tier, int price, const char* what) {
                const std::string near_to = story_near_stop(p[0], p[1]);
                v.push_back({s.map, near_to.empty() ? std::string(what) : near_to, p[0] + tile_ox, p[1] + tile_oy, p[2], tier, price, false});
                std::replace(v.back().name.begin(), v.back().name.end(), '|', ' ');
                s.dirty = true;
            };
            if (homes < 8 && (homes <= pumps * 2 || pumps >= 4)) {
                // (at one of the map's houses; after a while of finding none, anywhere by the road)
                static int s_none = 0;
                const float hi = homes < 3 ? 900.f : 5000.f;
                bool got = false;
                for (int n = 0; n < 4000 && !got && !edit_objects.empty(); ++n) {
                    const auto& o = edit_objects[(std::min)(edit_objects.size() - 1, static_cast<std::size_t>(story_random(0.0, static_cast<double>(edit_objects.size()))))];
                    if (std::hypot(o.position.x - x, o.position.y - y) > hi) continue;
                    std::wstring f = o.sco_path.filename().wstring();
                    for (auto& c : f) c = static_cast<wchar_t>(std::towlower(c));
                    if (f.find(L"wartehaus") != f.npos || f.find(L"bushaus") != f.npos || f.find(L"krankenhaus") != f.npos) continue;
                    if (f.find(L"haus") == f.npos && f.find(L"house") == f.npos && f.find(L"casa") == f.npos && f.find(L"wohn") == f.npos && f.find(L"villa") == f.npos && f.find(L"edif") == f.npos && f.find(L"building") == f.npos && f.find(L"home") == f.npos) continue;
                    got = story_place(o.position.x, o.position.y, 0.f, 35.f, false, p);
                }
                if (!got && ++s_none > 6) got = story_place(x, y, homes < 3 ? 60.f : 400.f, hi, false, p, 2);
                if (got && apart(s.homes, p[0], p[1]) > (homes < 3 ? 140.0 : 450.0) && apart(s.pumps, p[0], p[1]) > 60.0) {
                    const int tier = homes < 3 ? static_cast<int>(homes) : static_cast<int>(story_random(0.0, 3.99));
                    const int price[4] = {4500, 13000, 28000, 60000};
                    keep(s.homes, tier, static_cast<int>(std::round(price[tier] * story_random(0.85, 1.25) / 100.0)) * 100, story_home_name(tier));
                }
            } else if (pumps < 4) {
                // (the map's own, where it has them)
                static std::size_t s_at = 0;
                bool got = false;
                for (std::size_t n = 0; n < 60000 && s_at < edit_objects.size(); ++n, ++s_at) {
                    const auto& o = edit_objects[s_at];
                    std::wstring f = o.sco_path.filename().wstring();
                    for (auto& c : f) c = static_cast<wchar_t>(std::towlower(c));
                    if (f.find(L"tankst") == f.npos && f.find(L"gasolin") == f.npos && f.find(L"petrol") == f.npos && f.find(L"gas_st") == f.npos && f.find(L"fuel") == f.npos && f.find(L"nafta") == f.npos) continue;
                    if (apart(s.pumps, o.position.x, o.position.y) < 300.0) continue;
                    got = story_place(o.position.x, o.position.y, 0.f, 60.f, false, p) && apart(s.homes, p[0], p[1]) > 40.0;
                    if (got) break;
                }
                if (!got) got = story_place(x, y, pumps ? 700.f : 150.f, pumps ? 5000.f : 1200.f, false, p, 2) && apart(s.pumps, p[0], p[1]) > 700.0 && apart(s.homes, p[0], p[1]) > 60.0;
                if (got) keep(s.pumps, 0, 0, i18n::tr_lit("Estación de servicio"));
            }
        }
        // the vehicle: what it burns, its wear, where it is
        if (StoryVeh* q = driving ? story_state(story_rel(omsi_bus->bus_file)) : nullptr; q && dt > 0.f) {
            const double km = kmh / 3600.0 * dt;
            const bool lent = q == &s.line.state;
            const float was = q->fuel;
            if (!lent && story_burns(q->file)) q->fuel = (std::max)(0.f, q->fuel - static_cast<float>((km + dt * 0.0006) / story_range(kind)));
            if (was > 0.12f && q->fuel <= 0.12f) story_note(i18n::tr_lit("Queda poco: buscá una estación de servicio en el celular."), 2);
            if (was > 0.f && q->fuel <= 0.f) story_note(i18n::tr_lit("Te quedaste sin energía. Pedí auxilio con el celular."), 2), s.dirty = true;
            if (!lent) {
                q->km += km, q->home = -1, q->map = s.map, q->x = omsi_bus->x + tile_ox, q->y = omsi_bus->y + tile_oy;
                const float k = static_cast<float>(km);
                q->dirt = story_part(q->dirt + k * 0.012f);
                q->brakes = (std::max)(0.35f, q->brakes - k * 0.0006f - (std::max)(0.f, s.acc - 3.f) * dt * 0.0004f);
                if (kind > 0) q->engine = (std::max)(0.35f, q->engine - k * 0.0005f), q->gears = story_part(q->gears + k * 0.0006f);
                if (q->soft > 0.f) q->soft = (std::min)(0.75f, q->soft + k * 0.004f);
                else if (kind > 0 && story_random(0.0, 1.0) < km / 180.0) q->soft = 0.15f, q->wheel = static_cast<int>(story_random(0.0, kind == 1 ? 1.99 : 3.99)), story_note(i18n::tr_lit("Una rueda pierde aire. Se infla en la estación de servicio."), 2);
            }
        }
        // the shift
        if (s.shift_trips && dt > 0.f && (driving || coop_walk_active)) {
            s.shift_t += dt;
            if (s.shift_t > 1440.0) story_payday();
        }
        story_line_tick(now, driving, kmh, x, y);
        if (s.nav && story_shared.goal && std::hypot(story_shared.wx - tile_ox - x, story_shared.wy - tile_oy - y) < 12.0) s.nav = false, story_shared.goal = false;
        // the orders there are, for the phone
        std::erase_if(s.orders, [&](const StoryOrder& o) { return now > o.until; });
        static int s_with = -1; // (the vehicle they are for: another one, other orders)
        const int with = kind < 0 || kind == 4 ? 2 : kind;
        if (s_with != with) s_with = with, s.orders.clear();
        if (s.phone && s.app == 1 && s.orders.size() < 6 && now - s.orders_t > (s.orders.size() < 3 ? 0.4 : 9.0)) {
            s.orders_t = now;
            StoryOrder o;
            if (story_make_order(story_wanted(with), with, x, y, o)) o.until = now + (o.urgent ? story_random(60.0, 140.0) : story_random(110.0, 280.0)), s.orders.push_back(std::move(o));
        }
        if (s.phone && s.app == 2 && now - s.lines_t > (s.lines.empty() ? 5.0 : 300.0) && !s.scan.valid()) story_find_lines(now);
    };
