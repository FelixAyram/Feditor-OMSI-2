    // ===== The story (Feditor 1.47) ================================================================================
    // What the passengers ask the driver (always, with or without the story), and the story itself: working with a car, a
    // motorbike or a bicycle - rides, food, parcels -, money, experience, vehicles bought and rented, hunger and strength
    // on foot. The people are openOMSI's (oo_people_fare, oo_people_event); the way there is the navigator's
    // (story_shared.goal, mod_minimap). Off until it is switched on in its window.
    struct StoryCar {
        std::string file;  // UTF-8, under the OMSI folder
        std::string name;
        int kind = 0;      // 0 bicycle or scooter without motor, 1 motorbike, 2 car, 3 van, 4 bus
        int price = 0, rent = 0; // rent: a day of work
        bool own = false;        // one of ours (Vehicles/Feditor_Coches)
    };
    // How a vehicle is: the one bought, rented or lent. All 0..1; engine and brakes 1 as new, the others 0 as new
    struct StoryVeh {
        std::string file;
        float fuel = 1.f, engine = 1.f, brakes = 1.f, gears = 0.f, dirt = 0.f, soft = 0.f;
        int wheel = 0;      // the one with little air
        double km = 0.0;
        int home = -1;      // in the garage of that house
        std::string map;    // where it was left
        double x = 0.0, y = 0.0;
    };
    struct StoryPlace { // a house; a service station
        std::string map, name;
        double x = 0.0, y = 0.0;
        float z = 0.f;
        int tier = 0, price = 0;
        bool mine = false;
        // the map's house it is (mod_house; 0: none found yet), where its middle is, its front (rad), its measures
        bool let = false; // others live in it, for a rent
        std::int64_t obj = 0;
        double hx = 0.0, hy = 0.0;
        float hz = 0.f, yaw = 0.f, w = 0.f, d = 0.f, h = 0.f;
        std::uint32_t seed = 0;
        std::vector<std::int64_t> paint; // the walls of its rooms, 0xRRGGBB, -1 as they came
    };
    struct StoryDebt { // what is paid by the day: for a vehicle ("v;" and its file) or a home ("h;")
        std::string what, name;
        double left = 0.0, daily = 0.0; // left < 0: a rent, for as long as it is kept
        int missed = 0;
    };
    struct StoryOrder {
        int kind = 0;
        double ax = 0.0, ay = 0.0, bx = 0.0, by = 0.0, pay = 0.0, km = 0.0, until = 0.0;
        float az = 0.f, bz = 0.f, ah = 0.f, bh = 0.f;
        std::string a_name, b_name;
        std::string who;   // the customer's name
        int trait = 0;     // 0 calm, 1 in a hurry, 2 talkative, 3 generous, 4 demanding
        int thing = 0;     // which food or parcel (story_thing)
        int chain = 0;     // orders one after the other before this one
        bool urgent = false, fragile = false, big = false, again = false; // again: they have ridden or ordered before
        bool by_road = false; // km measured over the streets
    };
    struct StoryClient { // somebody who may ask again
        std::string name;
        float mood = 0.5f; // what they think of the player
        int trips = 0, trait = 0;
    };
    struct StoryLine { // a trip of a line somebody is wanted for
        omsi::duty::Choice pick;
        std::string bus, bus_name;
        StoryVeh state;
        double km = 0.0, pay = 0.0, x = 0.0, y = 0.0; // the map's: its first stop
        float z = 0.f;
        std::int32_t stop = 0, tile = -1;
        bool own = false, exact = false;
    };
    struct StoryCat { // rides, food, parcels, lines
        int xp = 0, jobs = 0;
        double stars = 0.0;
    };
    enum class StoryJob { None, Offer, Pickup, Boarding, Deliver, Alighting };
    struct Story {
        bool on = false, loaded = false, dirty = false;
        double money = 1500.0;
        int xp = 0, jobs = 0, crashes = 0;
        double stars = 0.0; // sum over the jobs
        float hunger = 100.f, energy = 100.f; // 100: full
        std::vector<std::string> owned;
        std::string rented;
        bool rent_share = true; // a share of what is earned, or so much a day
        double day_s = 0.0;     // worked with it today
        // the vehicles there are
        std::vector<StoryCar> cars;
        std::future<std::vector<StoryCar>> scan;
        bool scanned = false, own_seen = false; // own_seen: our own cars are in the list
        char find[64] = {};
        int show_kind = 2;
        // the job
        bool available = false;
        StoryJob job = StoryJob::None;
        int job_kind = 0; // 0 a ride, 1 food, 2 a parcel
        double t = 0.0;   // when this part of the job began
        double next_offer = 0.0;
        double ax = 0.0, ay = 0.0, bx = 0.0, by = 0.0; // the map's: where from, where to (the kerb)
        float az = 0.f, bz = 0.f, ah = 0.f, bh = 0.f;  // h: the way the road goes there
        std::string a_name, b_name;
        double pay = 0.0, km = 0.0, due = 0.0; // due: when it should be done
        bool person = false;                   // somebody of the DLL plays the customer
        float hold = 0.f;                      // s standing at the place
        float comfort = 5.f;
        int job_crashes = 0;
        StoryOrder ord;       // the one accepted, whole
        double late = 0.0;    // s late at the pick-up
        float treat = 0.f;    // how the customer was answered
        int talk = 0;         // 0 not yet, 1 they said something, 2 answered or let be
        double talk_t = 0.0;
        int chain = 0;        // orders in a row, all well done
        std::vector<StoryClient> clients;
        // the goals of the day
        int m_jobs = 0, m_five = 0, m_mask = 0;
        double m_money = 0.0, m_t = 0.0;
        // how the vehicle is driven
        float v_was = 0.f, h_was = 0.f, acc = 0.f;
        bool drove = false;
        double crash_t = -10.0;
        // trips of a line
        int trips_seen = 0, moved_was = 0;
        int trip_crashes = 0;
        float trip_comfort = 5.f;
        // on foot
        int order = 0; // 1 a meal, 2 a ride
        double order_t = 0.0;
        bool order_person = false, tired = false;
        double to_x = 0.0, to_y = 0.0;
        float to_z = 0.f;
        std::string to_name;
        double save_t = 0.0;
        // what each kind of work thinks of them, how kind they are (0..100), and the bus company
        StoryCat cat[6]; // (4: the refuse lorry, 5: the breakdown truck)
        float kind = 50.f, sleep = 100.f;
        bool employed = true;
        double wage = 60.0, shift_t = 0.0; // a day; s since the first trip of this one
        int shift_trips = 0;
        double shift_stars = 0.0;
        std::vector<StoryVeh> vehs;
        std::vector<StoryPlace> homes, pumps;
        std::vector<StoryDebt> debts;
        double pay_t = 0.0;     // s since the last day paid
        bool on_terms = false;  // (the phone: to buy by instalments)
        std::string slot, map;
        double place_t = 0.0, back_t = -1e9;
        bool nav = false; // the navigator goes to a place of the phone's
        std::vector<StoryOrder> orders;
        double orders_t = -1e9;
        // the trip of a line: 0 none, 1 on the way to its first stop, 2 the bus stands there, 3 driving it, 4 done, to be left
        std::vector<StoryLine> lines;
        StoryLine line;
        int line_at = 0;
        double line_t = 0.0, lines_t = -1e9;
        const void* line_bus = nullptr;
        bool line_here = false;  // the lent bus has loaded
        bool line_moved = false; // a ride took them there before the map had loaded
        bool phone = false, phone_cursor = false;
        int app = 0;
        double last = 0.0;
    } story;
    struct StoryAsk {
        std::uint32_t id = 0;
        int what = 0;
        std::string text;
        double t = 0.0;
        bool open = false, pushing = false;
    } story_ask;
    struct StoryNote {
        std::string text;
        double t = 0.0;
        std::uint32_t id = 0; // over that person's head, 0: on the left
        int tone = 0;         // 1 good, 2 bad
    };
    std::vector<StoryNote> story_notes;
    std::deque<std::pair<std::string, int>> story_log; // the phone's notices: text, tone; the newest first
    int story_unread = 0;
    // The story's own clock: it stands still with the pause, so no order runs out meanwhile
    double story_rest = 0.0;
    const auto story_now = [&]() { return glfwGetTime() - story_rest; };
    std::function<void(omsi::editor::SfxCue)> story_sound = [](omsi::editor::SfxCue) {}; // (mod_phone)
    const auto story_path = [&]() { return options::editor_ui_prefs_path().parent_path() / "feditor_historia.txt"; };
    const auto story_u8 = [](const std::filesystem::path& p) {
        const auto u = p.u8string();
        return std::string(u.begin(), u.end());
    };
    auto story_note = [&](std::string s, int tone = 0, std::uint32_t id = 0) {
        if (story_notes.size() > 7) story_notes.erase(story_notes.begin());
        if (!id) {
            story_log.emplace_front(s, tone);
            if (story_log.size() > 40) story_log.pop_back();
            ++story_unread;
            story_sound(omsi::editor::SfxCue::PhoneNotice);
        }
        story_notes.push_back({std::move(s), story_now(), id, tone});
    };
    // The game is never lost: written to a file beside it first and only then put in its place, the last good ones kept as
    // copies, and one cut short (no "fin" line) is not read. The named games stand in their own folder
    const auto story_slots = [&]() { return story_path().parent_path() / "feditor_partidas"; };
    auto story_write = [&](const std::filesystem::path& to) -> bool {
        const auto tmp = std::filesystem::path(to).concat(L".tmp");
        const auto n = [](double v) {
            char b[40];
            std::snprintf(b, sizeof(b), "%.4f", std::isfinite(v) ? v : 0.0);
            return std::string(b);
        };
        std::error_code ec;
        {
            std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
            const auto& s = story;
            f << "version=2\nhistoria=" << (s.on ? 1 : 0) << "\npartida=" << s.slot << "\nplata=" << n(s.money) << "\nexperiencia=" << s.xp << "\ntrabajos=" << s.jobs << "\nchoques=" << s.crashes
              << "\nestrellas=" << n(s.stars) << "\nhambre=" << n(s.hunger) << "\nenergia=" << n(s.energy) << "\nsueno=" << n(s.sleep) << "\namabilidad=" << n(s.kind)
              << "\nalquilado=" << s.rented << "\nporcentaje=" << (s.rent_share ? 1 : 0) << "\ndia=" << n(s.day_s) << "\nempresa=" << (s.employed ? 1 : 0) << "\nsueldo=" << n(s.wage)
              << "\njornada=" << n(s.shift_t) << "|" << s.shift_trips << "|" << n(s.shift_stars) << "\n";
            for (int i = 0; i < 6; ++i) f << "categoria=" << i << "|" << s.cat[i].xp << "|" << s.cat[i].jobs << "|" << n(s.cat[i].stars) << "\n";
            for (const auto& o : s.owned) f << "propio=" << o << "\n";
            for (const auto& q : s.vehs)
                f << "estado=" << q.file << "|" << n(q.fuel) << "|" << n(q.engine) << "|" << n(q.brakes) << "|" << n(q.gears) << "|" << n(q.dirt) << "|" << n(q.soft) << "|" << q.wheel << "|" << n(q.km) << "|"
                  << q.home << "|" << q.map << "|" << n(q.x) << "|" << n(q.y) << "\n";
            for (const auto* v : {&s.homes, &s.pumps})
                for (const auto& p : *v)
                    f << (v == &s.homes ? "casa=" : "estacion=") << p.map << "|" << n(p.x) << "|" << n(p.y) << "|" << n(p.z) << "|" << p.tier << "|" << p.price << "|" << (p.mine ? 1 : 0) << "|" << p.name << "\n";
            for (const auto& p : s.homes)
                if (p.obj) {
                    f << "edificio=" << p.map << "|" << n(p.x) << "|" << n(p.y) << "|" << p.obj << "|" << n(p.hx) << "|" << n(p.hy) << "|" << n(p.hz) << "|" << n(p.yaw) << "|" << n(p.w) << "|" << n(p.d) << "|" << n(p.h) << "|"
                      << p.seed << "|" << (p.let ? 1 : 0);
                    for (const auto q : p.paint) f << "|" << q;
                    f << "\n";
                }
            f << "dia_pagos=" << n(s.pay_t) << "\n";
            for (const auto& q : s.debts) f << "deuda=" << n(q.left) << "|" << n(q.daily) << "|" << q.missed << "|" << q.name << "|" << q.what << "\n";
            for (const auto& c : s.clients) f << "cliente=" << c.name << "|" << n(c.mood) << "|" << c.trips << "|" << c.trait << "\n";
            f << "metas=" << s.m_jobs << "|" << s.m_five << "|" << n(s.m_money) << "|" << s.m_mask << "|" << n(s.m_t) << "\n";
            f << "fin=1\n";
            f.flush();
            if (!f.good()) return false;
        }
        std::filesystem::rename(tmp, to, ec);
        if (ec) log::warn("story: the game could not be saved, " + ec.message());
        return !ec;
    };
    // All its lines, or none when it was cut short
    const auto story_lines = [](const std::filesystem::path& p) {
        std::vector<std::string> out;
        std::ifstream f(p, std::ios::binary);
        bool v2 = false, story_file = false, whole = false;
        for (std::string l; std::getline(f, l);) {
            while (!l.empty() && l.back() == '\r') l.pop_back();
            v2 = v2 || l.rfind("version=", 0) == 0, story_file = story_file || l.rfind("historia=", 0) == 0, whole = whole || l == "fin=1";
            out.push_back(std::move(l));
        }
        if (!story_file || (v2 && !whole)) out.clear();
        return out;
    };
    auto story_save = [&]() {
        const double now = story_now();
        const auto main = story_path();
        std::error_code ec;
        // (a copy every five minutes, two of them, only of a whole one)
        if (now - story.back_t > 300.0 && std::filesystem::exists(main, ec) && !story_lines(main).empty()) {
            story.back_t = now;
            const auto b1 = std::filesystem::path(main).concat(L".bak1"), b2 = std::filesystem::path(main).concat(L".bak2");
            if (std::filesystem::exists(b1, ec)) std::filesystem::rename(b1, b2, ec);
            std::filesystem::copy_file(main, b1, std::filesystem::copy_options::overwrite_existing, ec);
        }
        story.save_t = now;
        if (story_write(main)) story.dirty = false;
    };
    auto story_read = [&](const std::filesystem::path& from) -> bool {
        const auto lines = story_lines(from);
        if (lines.empty()) return false;
        auto& s = story;
        s.money = 150.0, s.xp = s.jobs = s.crashes = 0, s.stars = 0.0, s.hunger = s.energy = s.sleep = 100.f, s.kind = 50.f, s.rented.clear(), s.rent_share = true, s.day_s = 0.0;
        s.employed = true, s.wage = 60.0, s.shift_t = 0.0, s.shift_trips = 0, s.shift_stars = 0.0, s.slot.clear();
        s.owned.clear(), s.vehs.clear(), s.homes.clear(), s.pumps.clear(), s.debts.clear(), s.pay_t = 0.0;
        s.clients.clear(), s.m_jobs = s.m_five = s.m_mask = 0, s.m_money = s.m_t = 0.0, s.chain = 0; // (a game of 1.47 has none of these)
        for (auto& c : s.cat) c = {};
        for (const auto& l : lines) {
            const auto eq = l.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
            std::vector<std::string> w;
            for (std::size_t i = 0;;) {
                const auto e = v.find('|', i);
                w.push_back(v.substr(i, e == std::string::npos ? e : e - i));
                if (e == std::string::npos) break;
                i = e + 1;
            }
            const auto num = [&](std::size_t i) {
                const double d = i < w.size() ? std::atof(w[i].c_str()) : 0.0;
                return std::isfinite(d) ? d : 0.0;
            };
            const auto part = [&](std::size_t i, double hi = 1.0) { return static_cast<float>((std::clamp)(num(i), 0.0, hi)); };
            const double d = num(0);
            if (k == "historia") s.on = d != 0.0;
            else if (k == "partida") s.slot = v;
            else if (k == "plata") s.money = d;
            else if (k == "experiencia") s.xp = (std::max)(0, static_cast<int>(d));
            else if (k == "trabajos") s.jobs = (std::max)(0, static_cast<int>(d));
            else if (k == "choques") s.crashes = static_cast<int>(d);
            else if (k == "estrellas") s.stars = d;
            else if (k == "hambre") s.hunger = part(0, 100.0);
            else if (k == "energia") s.energy = part(0, 100.0);
            else if (k == "sueno") s.sleep = part(0, 100.0);
            else if (k == "amabilidad") s.kind = part(0, 100.0);
            else if (k == "alquilado") s.rented = v;
            else if (k == "porcentaje") s.rent_share = d != 0.0;
            else if (k == "dia") s.day_s = d;
            else if (k == "empresa") s.employed = d != 0.0;
            else if (k == "sueldo") s.wage = (std::clamp)(d, 20.0, 5000.0);
            else if (k == "jornada") s.shift_t = d, s.shift_trips = static_cast<int>(num(1)), s.shift_stars = num(2);
            else if (k == "categoria" && d >= 0.0 && d < 6.0) s.cat[static_cast<int>(d)] = {static_cast<int>(num(1)), static_cast<int>(num(2)), num(3)};
            else if (k == "cliente" && !w[0].empty() && s.clients.size() < 24) s.clients.push_back({w[0], part(1), (std::max)(0, static_cast<int>(num(2))), static_cast<int>(part(3, 4.0))});
            else if (k == "metas") s.m_jobs = static_cast<int>(num(0)), s.m_five = static_cast<int>(num(1)), s.m_money = num(2), s.m_mask = static_cast<int>(num(3)), s.m_t = num(4);
            else if (k == "propio" && !v.empty()) s.owned.push_back(v);
            else if (k == "estado" && w.size() >= 13) s.vehs.push_back({w[0], part(1), part(2), part(3), part(4), part(5), part(6), static_cast<int>(num(7)), num(8), static_cast<int>(num(9)), w[10], num(11), num(12)});
            else if ((k == "casa" || k == "estacion") && w.size() >= 8)
                (k == "casa" ? s.homes : s.pumps).push_back({w[0], w[7], num(1), num(2), static_cast<float>(num(3)), static_cast<int>(part(4, 3.0)), static_cast<int>(num(5)), num(6) != 0.0});
            else if (k == "edificio" && w.size() >= 13) {
                for (auto& p : s.homes)
                    if (p.map == w[0] && std::hypot(p.x - num(1), p.y - num(2)) < 0.5) {
                        p.obj = static_cast<std::int64_t>(num(3)), p.hx = num(4), p.hy = num(5), p.hz = static_cast<float>(num(6)), p.yaw = static_cast<float>(num(7));
                        p.w = static_cast<float>(num(8)), p.d = static_cast<float>(num(9)), p.h = static_cast<float>(num(10)), p.seed = static_cast<std::uint32_t>(num(11)), p.let = num(12) != 0.0;
                        for (std::size_t i = 13; i < w.size() && i < 40; ++i) p.paint.push_back(static_cast<std::int64_t>(num(i)));
                        if (!omsi::house::fits(p.w, p.d, p.h)) p.obj = 0;
                    }
            } else if (k == "dia_pagos") s.pay_t = (std::clamp)(d, 0.0, 1440.0);
            else if (k == "deuda" && w.size() >= 5 && s.debts.size() < 64) {
                StoryDebt q;
                q.left = num(0), q.daily = (std::max)(0.0, num(1)), q.missed = (std::clamp)(static_cast<int>(num(2)), 0, 2), q.name = w[3], q.what = w[4];
                s.debts.push_back(std::move(q));
            }
        }
        return true;
    };
    auto story_load = [&]() {
        story.loaded = true;
        const auto main = story_path();
        std::error_code ec;
        if (story_read(main)) return;
        const bool there = std::filesystem::exists(main, ec);
        for (const wchar_t* e : {L".tmp", L".bak1", L".bak2"})
            if (story_read(std::filesystem::path(main).concat(e))) {
                log::warn("story: the game was read from its copy");
                story_note(omsi::ui::i18n::tr_lit("La partida se recuperó de su copia de seguridad."), 1);
                return;
            }
        if (there) std::filesystem::rename(main, std::filesystem::path(main).concat(L".roto"), ec); // (never written over)
    };
    // Four steps in each kind of work: more of it done, and well
    const auto story_tier = [&](int c) {
        const auto& q = story.cat[c];
        const double mean = q.jobs ? q.stars / q.jobs : 5.0;
        return q.xp >= 2200 && mean >= 4.4 ? 3 : q.xp >= 900 && mean >= 4.0 ? 2 : q.xp >= 250 && mean >= 3.2 ? 1 : 0;
    };
    const auto story_tier_name = [](int t) { return t == 3 ? omsi::ui::i18n::tr_lit("Black") : t == 2 ? omsi::ui::i18n::tr_lit("Confort") : t == 1 ? omsi::ui::i18n::tr_lit("Estándar") : omsi::ui::i18n::tr_lit("Inicial"); };
    const auto story_cat_name = [](int c) { return c == 0 ? omsi::ui::i18n::tr_lit("Pasajeros") : c == 1 ? omsi::ui::i18n::tr_lit("Comida") : c == 2 ? omsi::ui::i18n::tr_lit("Paquetes") : c == 4 ? omsi::ui::i18n::tr_lit("Recolección") : c == 5 ? omsi::ui::i18n::tr_lit("Grúa") : omsi::ui::i18n::tr_lit("Colectivo"); };
    static constexpr double kStoryPay[4] = {1.0, 1.2, 1.45, 1.9}, kStoryFar[4] = {1.0, 1.3, 1.8, 2.5};
    auto story_kind = [&](float d) { story.kind = (std::clamp)(story.kind + d, 0.f, 100.f), story.dirty = true; };
    // (what a rough moment costs: kinder customers in the higher steps, and with somebody known to be kind)
    const auto story_mild = [&]() {
        float k = 1.15f - 0.13f * static_cast<float>(story_tier(0)) - 0.003f * story.kind;
        if (story.job == StoryJob::Deliver) k *= story.ord.fragile ? 1.6f : story.ord.trait == 4 ? 1.35f : story.ord.trait == 0 ? 0.85f : 1.f;
        return k;
    };
    const auto story_level = [&]() { return 1 + story.xp / 400; };
    const auto story_needs_level = [](int kind) { return kind == 4 ? 5 : kind == 3 ? 3 : 1; };
    const auto story_money = [](double v) {
        char b[48];
        std::snprintf(b, sizeof(b), "%s$ %.0f", v <= -0.5 ? "-" : "", std::fabs(v));
        return std::string(b);
    };
    const auto story_kind_name = [](int k) {
        namespace i18n = omsi::ui::i18n;
        switch (k) {
        case 0: return i18n::tr_lit("Bicis y monopatines");
        case 1: return i18n::tr_lit("Motos");
        case 2: return i18n::tr_lit("Autos");
        case 3: return i18n::tr_lit("Furgonetas");
        default: return i18n::tr_lit("Buses");
        }
    };
    // Every vehicle of the Vehicles folder that can be driven, from its own file; on a worker
    const auto story_scan = [](std::filesystem::path root) {
        std::vector<StoryCar> out;
        std::error_code ec;
        const auto trim = [](std::string s) {
            while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.pop_back();
            std::size_t i = 0;
            while (i < s.size() && static_cast<unsigned char>(s[i]) <= ' ') ++i;
            return s.substr(i);
        };
        const auto low = [](std::string s) {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        for (std::filesystem::directory_iterator d(root / "Vehicles", ec), end; !ec && d != end; d.increment(ec)) {
            std::error_code e2;
            if (!d->is_directory(e2)) continue;
            for (std::filesystem::directory_iterator f(d->path(), e2), fend; !e2 && f != fend; f.increment(e2)) {
                const auto ext = f->path().extension().wstring();
                const bool ovh = _wcsicmp(ext.c_str(), L".ovh") == 0;
                if (!ovh && _wcsicmp(ext.c_str(), L".bus") != 0) continue;
                const auto lines = cfg::read_cfg_lines(f->path());
                std::string names[3];
                float box[3] = {0.f, 0.f, 0.f};
                bool rail = false, coupled_only = false, cam = false;
                for (std::size_t i = 0; i < lines.size(); ++i) {
                    const std::string t = low(trim(lines[i]));
                    if (t.empty() || t[0] != '[') continue;
                    if (t == "[friendlyname]") {
                        for (std::size_t k = 0; k < 3 && i + 1 + k < lines.size(); ++k) names[k] = trim(lines[i + 1 + k]);
                    } else if (t == "[boundingbox]") {
                        for (std::size_t k = 0; k < 3 && i + 1 + k < lines.size(); ++k) box[k] = static_cast<float>(std::atof(trim(lines[i + 1 + k]).c_str()));
                    } else if (t == "[add_camera_driver]") cam = true;
                    else if (t.rfind("[rail", 0) == 0 || t.rfind("[boogies", 0) == 0 || t == "[contact_shoe]") rail = true;
                    else if (t == "[couple_front]") coupled_only = true;
                }
                if (rail || !cam || box[1] < 0.8f || (coupled_only && !cam)) continue;
                StoryCar c;
                const auto rel = std::filesystem::relative(f->path(), root, e2);
                const auto u = (rel.empty() ? f->path() : rel).u8string();
                c.file.assign(u.begin(), u.end());
                const std::string key = low(c.file);
                const auto has = [&](std::initializer_list<const char*> ws) { return std::any_of(ws.begin(), ws.end(), [&](const char* w) { return key.find(w) != std::string::npos; }); };
                if (box[0] < 1.2f && box[1] < 2.9f) c.kind = has({"scooter", "moto"}) ? 1 : 0;
                else if (box[1] < 5.3f && box[0] < 2.15f && box[2] < 1.85f) c.kind = 2;
                else if (box[1] < 7.6f && box[2] < 3.2f) c.kind = 3;
                else if (!ovh && box[1] < 26.f && box[2] < 4.8f) c.kind = 4;
                else continue; // (lorries, planes)
                unsigned h = 2166136261u;
                for (const char ch : key) h = (h ^ static_cast<unsigned char>(ch)) * 16777619u;
                const int r = static_cast<int>(h % 100u);
                switch (c.kind) {
                case 0: c.price = 250 + r * 3; break;
                case 1: c.price = (has({"scooter"}) ? 1400 : 2800) + r * 14; break;
                case 2: c.price = 7500 + r * 170; break;
                case 3: c.price = 16000 + r * 160; break;
                default: c.price = 45000 + static_cast<int>(box[1] * 3500.f) + r * 250; break;
                }
                c.rent = (std::max)(4, c.price / (c.kind == 4 ? 700 : c.kind >= 2 ? 220 : 60));
                c.name = names[0];
                if (!names[1].empty() && names[1] != names[0]) c.name += (c.name.empty() ? "" : " ") + names[1];
                if (!names[2].empty() && names[2][0] != '[') c.name += "  " + names[2];
                if (c.name.empty()) {
                    const auto st = f->path().stem().u8string();
                    c.name.assign(st.begin(), st.end());
                } else if (!omsi::is_valid_utf8(c.name)) { // (Windows' own code page)
                    std::wstring w(c.name.size() + 1, L'\0');
                    const int n = MultiByteToWideChar(CP_ACP, 0, c.name.c_str(), static_cast<int>(c.name.size()), w.data(), static_cast<int>(w.size()));
                    w.resize(static_cast<std::size_t>((std::max)(n, 0)));
                    const auto wu = std::filesystem::path(w).u8string();
                    c.name.assign(wu.begin(), wu.end());
                }
                out.push_back(std::move(c));
            }
        }
        std::sort(out.begin(), out.end(), [](const StoryCar& a, const StoryCar& b) { return a.price != b.price ? a.price < b.price : a.file < b.file; });
        return out;
    };
    // Our own cars at their own price, before the rest
    auto story_own_cars = [&]() {
#ifdef OO_OWN_CARS_API
        auto& all = story.cars;
        std::vector<StoryCar> own;
        for (int32_t i = 0, n = oo_own_cars_count(); i < n; ++i) {
            OoOwnCar q{};
            if (oo_own_cars_info(i, &q) <= 0) continue;
            if (std::strcmp(q.kind, "recolector") == 0 || std::strcmp(q.kind, "ambulancia") == 0 || std::strcmp(q.kind, "patrullero") == 0) continue; // (not for sale)
            StoryCar c;
            c.file = std::string("Vehicles\\Feditor_Coches\\") + q.file;
            std::error_code ec;
            if (!std::filesystem::exists(cfg.omsi_root / std::filesystem::u8path(c.file), ec)) continue; // (not put there yet)
            c.name = omsi::ui::i18n::language() == omsi::ui::i18n::Lang::Es ? q.es : q.en;
            c.kind = std::strcmp(q.kind, "furgoneta") == 0 ? 3 : 2;
            c.price = static_cast<int>(q.price), c.rent = (std::max)(4, static_cast<int>(q.rent_day)), c.own = true;
            own.push_back(std::move(c));
        }
        // (one the scan found but the list does not have stays as any other)
        std::erase_if(all, [&](const StoryCar& c) { return std::any_of(own.begin(), own.end(), [&](const StoryCar& o) { return _stricmp(o.file.c_str(), c.file.c_str()) == 0; }); });
        std::stable_sort(own.begin(), own.end(), [](const StoryCar& a, const StoryCar& b) { return a.price < b.price; });
        all.insert(all.begin(), std::make_move_iterator(own.begin()), std::make_move_iterator(own.end()));
        log::info("story: " + std::to_string(own.size()) + " cars of our own for sale");
#endif
    };
    const auto story_same = [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; };
    auto story_car = [&](const std::string& file) -> const StoryCar* {
        for (const auto& c : story.cars)
            if (story_same(c.file, file)) return &c;
        return nullptr;
    };
    auto story_rel = [&](const std::string& bus_file) { // (as in the catalogue)
        std::string root = story_u8(cfg.omsi_root), f = bus_file;
        for (auto* s : {&root, &f})
            for (char& c : *s)
                if (c == '/') c = '\\';
        while (!root.empty() && root.back() == '\\') root.pop_back();
        if (f.size() > root.size() + 1 && _strnicmp(f.c_str(), root.c_str(), root.size()) == 0) f = f.substr(root.size() + 1);
        return f;
    };
    auto story_owns = [&](const std::string& rel) { return std::any_of(story.owned.begin(), story.owned.end(), [&](const std::string& o) { return story_same(o, rel); }); };
    // The kind of the vehicle being driven, -1 none; `mine`: owned or rented
    auto story_vehicle = [&](bool& mine) -> int {
        mine = false;
        if (!omsi_bus || !omsi_bus->oo) return -1;
        static std::string s_file, s_rel;
        if (s_file != omsi_bus->bus_file) s_file = omsi_bus->bus_file, s_rel = story_rel(s_file);
        mine = story_owns(s_rel) || (!story.rented.empty() && story_same(story.rented, s_rel));
        if (const auto* c = story_car(s_rel)) return c->kind;
        const auto& d = omsi_bus->doc;
        return d.bbox_half_x < 0.6f ? 1 : d.bbox_half_y < 2.65f ? 2 : d.bbox_half_y < 3.8f ? 3 : 4;
    };
    auto story_random = [&](double lo, double hi) {
        static std::mt19937 s_rng{std::random_device{}()};
        return std::uniform_real_distribution<double>(lo, hi)(s_rng);
    };
    // The name of the stop nearest to a place, or nothing
    auto story_near_stop = [&](float x, float y) {
        std::string name;
        float best = 350.f;
        for (const auto& s : people.stops)
            if (const float d = std::hypot(static_cast<float>(s.s.x) - x, static_cast<float>(s.s.y) - y); d < best && !s.name.empty()) best = d, name = s.name;
        return name;
    };
#include "mod_ways_out.inc.cpp"
    // A place on the kerb of some street between lo and hi metres from x, y. lane: on the lane instead; `round`: only
    // where one gets out of again without turning round
    auto story_place_in = [&](float x, float y, float lo, float hi, bool lane, float out[4], bool round) -> bool {
        if (edit_splines.empty()) return false;
        const float want = lane ? 0.f : static_cast<float>(story_random(lo, hi));
        float best = 1e9f;
        bool got = false;
        for (int tries = 0; tries < 6000; ++tries) {
            const std::size_t i = lane ? static_cast<std::size_t>(tries) : static_cast<std::size_t>(story_random(0.0, static_cast<double>(edit_splines.size()) - 0.01));
            if (i >= edit_splines.size() || (!lane && got && tries > 1500)) break;
            const auto& sp = edit_splines[i];
            const float d0 = std::hypot(sp.position.x - x, sp.position.y - y);
            if (d0 > hi + sp.length || d0 + sp.length < lo || sp.length < (lane ? 3.f : 12.f)) continue;
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor) continue;
            // the outermost lane there is on the side it runs on
            const spline::SliPath* p = nullptr;
            float at = -1e9f;
            bool walk = false;
            float walk_at = 0.f;
            for (const auto& q : def->paths) {
                if (q.typ != 0 || q.direction == 2) continue;
                const float s = (q.direction == 1 ? -1.f : 1.f) * q.lateral;
                if (s > at) at = s, p = &q;
            }
            if (!p) continue;
            const float side = p->direction == 1 ? -1.f : 1.f;
            for (const auto& q : def->paths)
                if (q.typ == 1 && side * q.lateral > at && (!walk || side * q.lateral < side * walk_at)) walk = true, walk_at = q.lateral;
            const float lat = lane ? p->lateral : walk ? walk_at : p->lateral + side * (p->width * 0.5f + 0.9f);
            const float step = lane ? 4.f : sp.length;
            for (float a = lane ? 1.f : sp.length * static_cast<float>(story_random(0.2, 0.8)); a < sp.length; a += step) {
                const auto q = spline::evaluate_spline(sp, a, lat);
                const float d = std::hypot(q.x - x, q.y - y);
                if (d < lo || d > hi || std::fabs(d - want) >= best) continue;
                if (round && ways_at(q.x, q.y) < 0) continue;
                const auto q2 = spline::evaluate_spline(sp, (std::min)(a + 1.f, sp.length), lat), q1 = spline::evaluate_spline(sp, (std::max)(a - 1.f, 0.f), lat);
                best = std::fabs(d - want);
                got = true;
                out[0] = q.x, out[1] = q.y, out[2] = q.z;
                out[3] = std::atan2((q2.x - q1.x) * side, (q2.y - q1.y) * side) * 57.29578f;
            }
        }
        return got;
    };
    // `way_out`: 0 whatever street it is, 1 one with a way out if there is any, 2 that or none
    auto story_place = [&](float x, float y, float lo, float hi, bool lane, float out[4], int way_out = 1) -> bool {
        const int known = way_out ? ways_at(x, y) : -4;
        if (known == -3 && way_out == 2) return false; // (in a moment)
        if (known >= -2 && story_place_in(x, y, lo, hi, lane, out, true)) return true;
        return (known <= -3 || way_out < 2) && story_place_in(x, y, lo, hi, lane, out, false);
    };
    auto story_goal = [&](double wx, double wy, float z, const std::string& name) {
        story_shared.goal = true;
        story_shared.wx = wx, story_shared.wy = wy, story_shared.z = z;
        story_shared.name = name;
        ++story_shared.gen;
    };
    auto story_fare = [&](int what, double x = 0.0, double y = 0.0, double z = 0.0, double h = 0.0) {
        if (people.sim && !people.leaving) oo_people_fare(people.sim, what, x, y, z, h);
    };
    auto story_fare_at = [&]() { return people.sim && !people.leaving ? oo_people_fare_at(people.sim) : 0; };
    auto story_drop_job = [&](bool fault) {
        if (story.job == StoryJob::None) return;
        if (story.person) story_fare(story.job == StoryJob::Deliver || story.job == StoryJob::Boarding ? 3 : 5);
        if (fault) {
            ++story.jobs;
            story.stars += 1.0;
            ++story.cat[story.job_kind].jobs, story.cat[story.job_kind].stars += 1.0;
            story_note(omsi::ui::i18n::tr_lit("Dejaste el trabajo: baja tu puntaje."), 2);
        }
        story.job = StoryJob::None;
        story.person = false;
        story_shared.goal = false;
        story.next_offer = story_now() + story_random(15.0, 35.0);
        if (fault) story.chain = 0;
        story.dirty = true;
    };
    // Money for work: the share or the day of a rented vehicle comes off it
    auto story_earn = [&](double pay, double tip, const std::string& what) {
        double net = pay + tip;
        bool mine = false;
        const int kind = story_vehicle(mine);
        std::string more;
        if (omsi_bus && kind >= 0 && !story.rented.empty() && story.rent_share && story_same(story.rented, story_rel(omsi_bus->bus_file))) {
            const double cut = pay * 0.25;
            net -= cut;
            more = std::string("  (") + omsi::ui::i18n::tr_lit("alquiler") + " -" + story_money(cut) + ")";
        }
        story.money += net;
        if (tip >= 0.5) more = std::string("  (") + omsi::ui::i18n::tr_lit("propina") + " " + story_money(tip) + ")" + more;
        story_note(what + "  +" + story_money(net) + more, 1);
        story.dirty = true;
    };
    auto story_rate = [&](int c, double stars, int xp) {
        auto& q = story.cat[c];
        const int was = story_tier(c);
        ++q.jobs, q.stars += stars, q.xp += xp;
        if (story_tier(c) > was) story_note(std::string(omsi::ui::i18n::tr_lit("Nueva categoría")) + ": " + story_cat_name(c) + " " + story_tier_name(story_tier(c)), 1);
    };
    // ----- the orders: what is wanted depends on the hour, the weather and the traffic; who asks, on how they were treated
    const auto story_trait_name = [](int t) {
        namespace i18n = omsi::ui::i18n;
        return t == 1 ? i18n::tr_lit("con apuro") : t == 2 ? i18n::tr_lit("con ganas de charlar") : t == 3 ? i18n::tr_lit("da buenas propinas") : t == 4 ? i18n::tr_lit("exigente") : i18n::tr_lit("de buen trato");
    };
    constexpr int kStoryFoods = 5, kStoryParcels = 6;
    const auto story_thing = [](int jk, int k) {
        namespace i18n = omsi::ui::i18n;
        if (jk == 1) switch (k) {
            case 0: return i18n::tr_lit("Comida caliente");
            case 1: return i18n::tr_lit("Helado");
            case 2: return i18n::tr_lit("Cena para varios");
            case 3: return i18n::tr_lit("Café y facturas");
            default: return i18n::tr_lit("Pizzas");
            }
        if (jk == 2) switch (k) {
            case 0: return i18n::tr_lit("Documentos");
            case 1: return i18n::tr_lit("Caja liviana");
            case 2: return i18n::tr_lit("Flores");
            case 3: return i18n::tr_lit("Remedios");
            case 4: return i18n::tr_lit("Torta de cumpleaños");
            default: return i18n::tr_lit("Compra del supermercado");
            }
        return i18n::tr_lit("Pasajero");
    };
    // Their pictures: the job's own, and every vehicle's as it is (ui::vehicle_photo). Fills p0..p1, cut to its shape
    const auto story_picture = [&](ImDrawList* d, ImVec2 p0, ImVec2 p1, const ui::TexturePreview& pv, float round, float alpha = 1.f) {
        const auto al = [&](int a) { return static_cast<int>(static_cast<float>(a) * alpha); };
        if (pv.id == 0) {
            d->AddRectFilled(p0, p1, IM_COL32(206, 212, 221, al(255)), round);
            const float r = (p1.y - p0.y) * 0.16f, cx = (p0.x + p1.x) * 0.5f, cy = (p0.y + p1.y) * 0.5f;
            if (pv.failed) { // (no picture to be had: a plain wheel)
                d->AddCircle(ImVec2(cx, cy), r, IM_COL32(150, 158, 170, al(255)), 0, r * 0.35f);
            } else {
                const float t = static_cast<float>(ImGui::GetTime()) * 4.f;
                d->PathArcTo(ImVec2(cx, cy), r, t, t + 4.2f);
                d->PathStroke(IM_COL32(130, 140, 156, al(255)), 0, r * 0.22f);
            }
            return;
        }
        const float want = (p1.x - p0.x) / (std::max)(1.f, p1.y - p0.y), is = static_cast<float>((std::max)(pv.w, 1)) / static_cast<float>((std::max)(pv.h, 1));
        ImVec2 a(0.f, 0.f), b(1.f, 1.f);
        if (want > is) a.y = (1.f - is / want) * 0.56f, b.y = a.y + is / want;
        else a.x = (1.f - want / is) * 0.5f, b.x = 1.f - a.x;
        d->AddImageRounded(static_cast<ImTextureID>(pv.id), p0, p1, a, b, IM_COL32(255, 255, 255, al(255)), round);
    };
    const auto story_job_photo = [](int kind, int thing) {
        char b[32];
        if (kind == 1 || kind == 2) std::snprintf(b, sizeof(b), "%s_%d", kind == 1 ? "comida" : "paquete", thing);
        else std::snprintf(b, sizeof(b), "%s", kind == 0 ? "viaje" : "recolector");
        return ui::job_photo(b);
    };
    const auto story_car_photo = [&](const std::string& rel) { return ui::vehicle_photo(rel.empty() ? std::filesystem::path() : cfg.omsi_root / std::filesystem::u8path(rel), cfg.omsi_root); };
    const auto story_order_tags = [&](const StoryOrder& o) {
        namespace i18n = omsi::ui::i18n;
        std::string t = story_trait_name(o.trait);
        const auto add = [&](const char* w) { t += std::string(" · ") + w; };
        if (o.again) add(i18n::tr_lit("te conoce"));
        if (o.urgent && o.kind) add(i18n::tr_lit("urgente"));
        if (o.fragile) add(i18n::tr_lit("frágil"));
        return t;
    };
    const auto story_hour = [&]() { return static_cast<double>(panel.imgui_state().sim_hour); };
    const auto story_wet = [&]() { return omsi::sky::weather_preset(panel.imgui_state().weather_id).precip; }; // 1 rain, 2 snow
    const auto story_rush = [&]() { const double h = story_hour(); return (h >= 7.0 && h < 9.5) || (h >= 16.5 && h < 19.5); };
    const auto story_night = [&]() { const double h = story_hour(); return h >= 22.0 || h < 5.5; };
    // m/s one gets along at, stops included: by the vehicle, the traffic and the weather
    const auto story_pace = [&](int kind) {
        const auto& st = panel.imgui_state();
        double v = kind == 0 ? 3.6 : kind == 1 ? 8.0 : kind == 3 ? 6.4 : 7.0;
        const double cars = st.ai_traffic_on ? (std::min)(1.0, st.ai_traffic_cars / 200.0) : 0.0;
        if (kind != 0) v /= 1.0 + cars * (story_rush() ? 0.45 : 0.25);
        return v * (story_wet() == 2 ? 0.75 : story_wet() == 1 ? 0.88 : 1.0);
    };
    // s for it, with time to spare
    const auto story_limit = [&](const StoryOrder& o, int kind) { return 50.0 + o.km * 1000.0 / story_pace(kind) * (o.urgent ? 1.35 : 1.8); };
    // The way over the streets from one place to another, m: 1 there is one, 0 not known (its streets are not loaded),
    // -1 there is none. Over the lanes the navigator has read.
    auto story_road = [&](float x0, float y0, float x1, float y1, float& m) -> int {
        m = 0.f;
        if (minimap.net.paths.empty() || minimap.rails || minimap.more || minimap.ox != tile_ox || minimap.oy != tile_oy) return 0;
        const auto& ps = minimap.net.paths;
        std::vector<int> from;
        std::unordered_set<int> to;
        for (std::size_t i = 0; i < ps.size(); ++i) {
            if (ps[i].rail || ps[i].pts.size() < 2) continue;
            float d0 = 1e9f, d1 = 1e9f;
            for (const auto& q : ps[i].pts) d0 = (std::min)(d0, std::hypot(q[0] - x0, q[1] - y0)), d1 = (std::min)(d1, std::hypot(q[0] - x1, q[1] - y1));
            if (d0 < 16.f) from.push_back(static_cast<int>(i));
            if (d1 < 16.f) to.insert(static_cast<int>(i));
        }
        if (from.empty() || to.empty()) return 0;
        std::unordered_map<int, float> len;
        const auto length = [&](int p) {
            const auto [it, fresh] = len.try_emplace(p, 0.f);
            if (fresh) {
                const auto& q = minimap.net.paths[static_cast<std::size_t>(p)].pts;
                for (std::size_t k = 0; k + 1 < q.size(); ++k) it->second += std::hypot(q[k + 1][0] - q[k][0], q[k + 1][1] - q[k][1]);
            }
            return it->second;
        };
        using QE = std::pair<float, int>;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
        std::unordered_map<int, float> seen; // lane * 2 + backwards -> m up to its beginning
        for (const int p : from) {
            (void)length(p);
            const int dir = ps[static_cast<std::size_t>(p)].dir;
            for (int rev = 0; rev < 2; ++rev)
                if (dir == 2 || (dir == 1) == (rev == 1)) seen[p * 2 + rev] = 0.f, q.push({0.f, p * 2 + rev});
        }
        int got = -1;
        // (first the lengths, then the search: ai_next reads ai_net, which holds the navigator's for the while)
        for (std::size_t i = 0; i < ps.size(); ++i)
            if (ps[i].pts.size() > 1) (void)length(static_cast<int>(i));
        std::swap(ai_net, minimap.net);
        while (!q.empty()) {
            const auto [d, k] = q.top();
            q.pop();
            if (d > seen[k]) continue;
            if (to.count(k / 2)) {
                got = 1, m = d + len[k / 2] * 0.5f;
                break;
            }
            const float nd = d + len[k / 2];
            if (nd > 20000.f) continue;
            for (const auto& nx : ai_next(AiLane{k / 2, (k & 1) != 0})) {
                const int nk = nx.path * 2 + (nx.rev ? 1 : 0);
                const auto it = seen.find(nk);
                if (it != seen.end() && it->second <= nd) continue;
                seen[nk] = nd;
                q.push({nd, nk});
            }
        }
        std::swap(ai_net, minimap.net);
        m = (std::max)(m, std::hypot(x1 - x0, y1 - y0));
        return got;
    };
    // The goals of the day: what is wanted, what it gives
    const auto story_meta = [&](int i, double& want, double& have, double& gives) {
        namespace i18n = omsi::ui::i18n;
        const int lv = story_level();
        want = i == 0 ? 3 + (std::min)(lv / 3, 4) : i == 1 ? 2 + (std::min)(lv / 5, 3) : 100.0 + 25.0 * (std::min)(lv, 20);
        have = i == 0 ? story.m_jobs : i == 1 ? story.m_five : story.m_money;
        gives = std::round((i == 0 ? 25.0 : i == 1 ? 35.0 : 40.0) * (1.0 + 0.08 * (std::min)(lv, 20)));
        return i == 0 ? i18n::tr_lit("Trabajos terminados") : i == 1 ? i18n::tr_lit("Trabajos con 4,5 estrellas o más") : i18n::tr_lit("Plata ganada");
    };
    auto story_meta_add = [&](double stars, double money) {
        auto& s = story;
        ++s.m_jobs, s.m_five += stars >= 4.5, s.m_money += money;
        for (int i = 0; i < 3; ++i) {
            double want, have, gives;
            const char* name = story_meta(i, want, have, gives);
            if (have < want || (s.m_mask >> i & 1)) continue;
            s.m_mask |= 1 << i, s.money += gives, s.xp += 30;
            story_note(std::string(omsi::ui::i18n::tr_lit("Meta del día cumplida")) + ": " + name + "  +" + story_money(gives), 1);
        }
        s.dirty = true;
    };
    auto story_meta_new = [&]() { story.m_jobs = story.m_five = story.m_mask = 0, story.m_money = story.m_t = 0.0, story.dirty = true; };
    // An order of that kind near x, y for that vehicle; the higher the step in it, the longer and the better paid
    auto story_make_order = [&](int jk, int kind, float x, float y, StoryOrder& o, bool close_by = false) -> bool {
        float a[4], b[4];
        o = {};
        o.kind = jk;
        static const char* const s_here = std::getenv("FEDITOR_STORY_HERE"); // (test: from here to here; a digit: always that kind of job)
        const float reach = close_by ? 350.f : kind == 0 ? 600.f : jk == 0 ? 700.f : 1100.f;
        float most = (jk == 0 ? 1500.f : jk == 1 ? 2200.f : 4000.f) * static_cast<float>(kStoryFar[story_tier(jk)]);
        if (kind == 0) most = (std::min)(most, 1800.f);
        if (s_here) a[0] = x + 4.f, a[1] = y + 4.f, a[2] = b[2] = omsi_bus ? omsi_bus->z : walk.z, a[3] = 0.f, b[0] = x + 4.f, b[1] = y - 4.f, b[3] = 0.f;
        // (both ends where one drives on afterwards, and on the same net of streets as whoever does it. A map with too little of
        // that for a trip: after many tries any street, or there would be no work at all)
        static int s_shut = 0;
        const int only = s_shut < 60 ? 2 : 1;
        if (!s_here) {
            const int mine = ways_at(x, y);
            if (mine == -3) return false; // (the streets are not sorted out yet: in a moment)
            if (!story_place(x, y, close_by ? 15.f : 60.f, reach, false, a, only) || !story_place(a[0], a[1], 250.f, most, false, b, only)) return ++s_shut, false;
            const int from = ways_at(a[0], a[1]);
            if (only == 2 && (from != ways_at(b[0], b[1]) || (mine >= 0 && from != mine))) return ++s_shut, false;
            s_shut = only == 2 ? 0 : 45; // (after one like that: asked for properly again)
        }
        o.ax = a[0] + tile_ox, o.ay = a[1] + tile_oy, o.az = a[2], o.ah = a[3];
        o.bx = b[0] + tile_ox, o.by = b[1] + tile_oy, o.bz = b[2], o.bh = b[3];
        // (somewhere no street leads to is not asked for. After many of those the lanes read are to blame, not the places)
        static int s_refused = 0;
        double to = std::hypot(a[0] - x, a[1] - y) * 0.00135;
        o.km = std::hypot(b[0] - a[0], b[1] - a[1]) * 0.00135; // (streets are longer than the straight line)
        if (!s_here) {
            float m = 0.f;
            const int there = story_road(a[0], a[1], b[0], b[1], m);
            if (there < 0 && ++s_refused < 12) return false;
            if (there > 0) o.km = m * 0.001, o.by_road = true, s_refused = 0;
            const int here = story_road(x, y, a[0], a[1], m);
            if (here < 0 && ++s_refused < 12) return false;
            if (here > 0) to = m * 0.001;
        }
        // (nor what the tank does not reach)
        if (omsi_bus && kind > 0)
            if (const auto* q = [&]() -> const StoryVeh* {
                    const std::string rel = story_rel(omsi_bus->bus_file);
                    for (const auto& v : story.vehs)
                        if (story_same(v.file, rel)) return &v;
                    return nullptr;
                }())
                if (const double range[5] = {22.0, 110.0, 75.0, 60.0, 110.0}; q->fuel * range[(std::clamp)(kind, 0, 4)] < (to + o.km) * 1.15) return false;
        o.a_name = story_near_stop(a[0], a[1]);
        o.b_name = story_near_stop(b[0], b[1]);
        // who: one of those who liked it, now and then, or somebody new
        std::vector<const StoryClient*> back;
        for (const auto& c : story.clients)
            if (c.mood >= 0.55f && std::none_of(story.orders.begin(), story.orders.end(), [&](const StoryOrder& q) { return q.who == c.name; })) back.push_back(&c);
        if (!back.empty() && story_random(0.0, 1.0) < 0.35) {
            const auto& c = *back[static_cast<std::size_t>(story_random(0.0, static_cast<double>(back.size()) - 0.01))];
            o.who = c.name, o.trait = c.trait, o.again = true;
        } else {
            static const char* const kNames[] = {"Martina", "Bruno", "Camila", "Tomás", "Lucía", "Andrés", "Valeria", "Nicolás", "Sofía", "Julián", "Renata", "Diego", "Carla", "Emilio", "Paula", "Ramón",
                                                 "Inés", "Gustavo", "Milena", "Hugo", "Olga", "Iván", "Noelia", "Fermín", "Rocío", "Matías", "Elena", "Pablo", "Ana", "Simón"};
            o.who = std::string(kNames[static_cast<std::size_t>(story_random(0.0, static_cast<double>(std::size(kNames)) - 0.01))]) + " " + static_cast<char>('A' + static_cast<int>(story_random(0.0, 19.99))) + ".";
            o.trait = static_cast<int>(story_random(0.0, 4.99));
        }
        if (jk == 1) {
            o.thing = static_cast<int>(story_random(0.0, kStoryFoods - 0.01));
            o.urgent = o.thing <= 1, o.fragile = o.thing == 3, o.big = o.thing == 2;
        } else if (jk == 2) {
            o.thing = static_cast<int>(story_random(0.0, kStoryParcels - 0.01));
            if (o.thing == 5 && kind <= 1) o.thing = 0; // (it does not go on two wheels)
            o.urgent = o.thing == 3 || (o.thing == 0 && story_random(0.0, 1.0) < 0.5), o.fragile = o.thing == 2 || o.thing == 4, o.big = o.thing == 5;
        } else {
            o.urgent = o.trait == 1;
        }
        const double base[3] = {5.0, 4.0, 5.5}, each[3] = {4.2, 3.2, 3.0};
        double k = kStoryPay[story_tier(jk)];
        if (story_wet()) k *= 1.2;
        if (story_night()) k *= 1.15;
        else if (story_rush()) k *= 1.1;
        if (o.urgent) k *= 1.2;
        if (o.fragile) k *= 1.1;
        if (o.again) k *= 1.08;
        o.pay = std::round((base[jk] + o.km * each[jk] + to * 0.8 + (kind == 3 ? 5.0 : 0.0) + (o.big ? 4.0 : 0.0)) * k * story_random(0.92, 1.12));
        return true;
    };
    // Which kind is wanted now: rides at the rush hours, in the rain and at night, food at meal times, parcels by day
    auto story_wanted = [&](int kind) {
        const double h = story_hour(), wet = story_wet() ? 1.0 : 0.0;
        double w[3] = {(story_rush() ? 1.7 : story_night() ? 1.3 : 0.9) * (1.0 + 0.5 * wet), ((h >= 11.5 && h < 15.0) || (h >= 19.0 && h < 23.5) ? 2.2 : h >= 2.0 && h < 7.0 ? 0.15 : 0.6) * (1.0 + 0.4 * wet),
                       h >= 8.0 && h < 19.0 ? 1.3 : 0.25};
        if (kind == 0 || kind == 3) w[0] = 0.0;
        if (kind == 3) w[1] = 0.0;
        double r = story_random(0.0, w[0] + w[1] + w[2]);
        for (int i = 0; i < 2; ++i)
            if ((r -= w[i]) < 0.0) return i;
        return 2;
    };
    auto story_take = [&](const StoryOrder& o) {
        auto& s = story;
        s.ord = o;
        s.job_kind = o.kind, s.ax = o.ax, s.ay = o.ay, s.az = o.az, s.ah = o.ah, s.bx = o.bx, s.by = o.by, s.bz = o.bz, s.bh = o.bh;
        s.a_name = o.a_name, s.b_name = o.b_name, s.pay = o.pay, s.km = o.km;
    };
    auto story_accept = [&](double now, float x, float y) {
        auto& s = story;
        bool mine = false;
        const int kind = bus_drive_active ? story_vehicle(mine) : 2;
        const float ax = static_cast<float>(s.ax - tile_ox), ay = static_cast<float>(s.ay - tile_oy);
        float m = 0.f;
        if (story_road(x, y, ax, ay, m) <= 0) m = std::hypot(ax - x, ay - y) * 1.35f;
        s.job = StoryJob::Pickup, s.t = now, s.hold = 0.f, s.person = false, s.comfort = 5.f, s.job_crashes = 0, s.nav = false;
        s.late = 0.0, s.treat = 0.f, s.talk = 0;
        s.due = now + 75.0 + m / story_pace(kind) * 1.8;
        story_goal(s.ax, s.ay, s.az, s.a_name.empty() ? story_cat_name(s.job_kind) : s.a_name);
    };
    // Picked up: off to where it goes, with the time that way takes
    auto story_leg = [&](double now) {
        auto& s = story;
        bool mine = false;
        const int kind = bus_drive_active ? story_vehicle(mine) : 2;
        s.late = (std::max)(0.0, now - s.due);
        s.due = now + story_limit(s.ord, kind);
        s.comfort = 5.f, s.job_crashes = 0;
        story_goal(s.bx, s.by, s.bz, s.b_name.empty() ? (s.job_kind == 0 ? omsi::ui::i18n::tr_lit("Destino") : omsi::ui::i18n::tr_lit("Entrega")) : s.b_name);
    };
    auto story_finish = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        const StoryOrder o = s.ord;
        const double late = (std::max)(0.0, now - s.due - 15.0) + s.late * 0.5;
        float stars = s.comfort + s.treat - static_cast<float>(s.job_crashes) * (o.fragile ? 1.7f : 1.2f) - static_cast<float>((std::min)(late / 60.0 * (o.urgent ? 1.5 : 1.0), 2.5));
        stars = (std::clamp)(stars, 1.f, 5.f);
        // the tip: how it went, how they were spoken to, who they are
        StoryClient* c = nullptr;
        for (auto& q : s.clients)
            if (q.name == o.who) c = &q;
        const double liked = (std::clamp)(stars / 5.0 * 0.6 + s.kind * 0.002 + (c ? c->mood : 0.5) * 0.2 + s.treat, 0.0, 1.3);
        double tip = 0.0;
        if (stars >= 3.5f && story_random(0.0, 100.0) < 10.0 + 60.0 * liked + (o.trait == 3 ? 25.0 : 0.0))
            tip = std::round((std::max)(1.0, s.pay * (0.04 + 0.16 * liked) * (o.trait == 3 ? 1.6 : 1.0) * (story_wet() ? 1.25 : 1.0) * story_random(0.7, 1.3)));
        s.chain = stars >= 4.f ? s.chain + 1 : 0;
        const double more = 0.05 * (std::min)(o.chain, 6), pay = std::round((stars < 2.f ? s.pay * 0.7 : s.pay) * (1.0 + more));
        ++s.jobs;
        s.stars += stars;
        const int lv = story_level();
        const int xp = static_cast<int>(20.0 + s.km * 14.0 + stars * 4.0 + o.chain * 3.0);
        s.xp += xp;
        story_rate(s.job_kind, stars, xp);
        char b[64];
        std::snprintf(b, sizeof(b), "  %.1f/5", static_cast<double>(stars));
        const char* what[3] = {i18n::tr_lit("Viaje terminado"), i18n::tr_lit("Comida entregada"), i18n::tr_lit("Paquete entregado")};
        story_earn(pay, tip, std::string(what[s.job_kind]) + b);
        story_meta_add(stars, pay + tip);
        // they remember it
        if (!c && stars >= 4.f && !o.who.empty()) {
            if (s.clients.size() >= 24) s.clients.erase(std::min_element(s.clients.begin(), s.clients.end(), [](const StoryClient& p, const StoryClient& q) { return p.mood < q.mood; }));
            s.clients.push_back({o.who, 0.5f, 0, o.trait});
            c = &s.clients.back();
        }
        if (c) {
            ++c->trips;
            c->mood = (std::clamp)(c->mood + (stars - 3.2f) * 0.12f + s.treat * 0.2f, 0.f, 1.f);
            if (c->trips == 3 && c->mood >= 0.55f) story_note(o.who + " " + i18n::tr_lit("ya es cliente habitual: va a volver a pedirte."), 1);
            if (c->mood < 0.25f) {
                story_note(o.who + " " + i18n::tr_lit("no va a volver a pedirte."), 2);
                std::erase_if(s.clients, [&](const StoryClient& q) { return q.name == o.who; });
            }
        }
        if (story_level() > lv) story_note(std::string(i18n::tr_lit("Subiste de nivel")) + ": " + std::to_string(story_level()), 1);
        s.job = StoryJob::None;
        s.person = false;
        story_shared.goal = false;
        s.next_offer = now + story_random(12.0, 40.0);
        log::info("story: job done, " + std::to_string(stars) + " stars, " + std::to_string(s.money) + " in the pocket");
        // the next one from round here, while it goes well
        bool mine = false;
        if (const int kind = bus_drive_active ? story_vehicle(mine) : -1; kind >= 0 && kind < 4 && mine && s.chain > 0 && story_random(0.0, 1.0) < 0.55) {
            StoryOrder n;
            if (story_make_order(story_wanted(kind), kind, omsi_bus->x, omsi_bus->y, n, true)) {
                n.chain = s.chain;
                story_take(n);
                s.job = StoryJob::Offer, s.t = now + 2.0;
            }
        }
    };
    auto story_offer = [&](double now, int kind, float x, float y) {
        story.next_offer = now + story_random(20.0, 60.0) * (story_wet() || story_rush() ? 0.7 : 1.0);
        static const char* const s_here = std::getenv("FEDITOR_STORY_HERE");
        int jk = story_wanted(kind);
        if (s_here && *s_here >= '0' && *s_here <= '2') jk = *s_here - '0';
        StoryOrder o;
        for (int n = 0; n < 3; ++n)
            if (story_make_order(jk, kind, x, y, o)) {
                story_take(o);
                story.job = StoryJob::Offer;
                story.t = now;
                log::info("story: offer of kind " + std::to_string(story.job_kind) + ", " + std::to_string(story.km) + " km" + (o.by_road ? " by road" : ""));
                return;
            }
        story.next_offer = now + 4.0;
    };
    // A vehicle of the player's onto the street beside them
    auto story_bring = [&](const std::string& rel) {
        namespace i18n = omsi::ui::i18n;
        float x = camera.target_x, y = camera.target_y, p[4];
        if (coop_walk_active) x = walk.x, y = walk.y;
        else if (omsi_bus) x = omsi_bus->x, y = omsi_bus->y;
        const auto full = cfg.omsi_root / std::filesystem::u8path(rel);
        std::error_code ec;
        if (!std::filesystem::exists(full, ec)) return story_note(i18n::tr_lit("Ese vehículo ya no está en la carpeta de OMSI."), 2);
        if (pending_bus_spawn) return;
        if (!story_place(x, y, 0.f, 400.f, true, p)) return story_note(i18n::tr_lit("No hay una calle cerca para traerlo."), 2);
        // (behind whatever stands there already)
        const float h = p[3] / 57.29578f;
        bus_spawn_at = std::array<float, 3>{p[0] - std::sin(h) * 5.f, p[1] - std::cos(h) * 5.f, p[3]};
        bus_spawn_keep_next = omsi_bus != nullptr;
        request_spawn_omsi_bus(story_u8(full));
        story_note(i18n::tr_lit("Tu vehículo está llegando. A pie, F7 al lado para subir."));
    };

    // ----- the passengers' questions and what they say -----
    auto story_answer = [&](int a) {
        namespace i18n = omsi::ui::i18n;
        const bool take = a == 10 && !story_ask.pushing;
        if (take) { // (their handles, from where they stand)
            const std::size_t n = (std::min)(static_cast<std::size_t>(people.n), people.all.size());
            const auto* q = [&]() -> decltype(people.all.data()) {
                for (std::size_t i = 0; i < n; ++i)
                    if (people.all[i].id == story_ask.id) return &people.all[i];
                return nullptr;
            }();
            if (!q || !coop_walk_active || std::hypot(q->m[12] - walk.x, q->m[13] - walk.y) > 3.6f) return story_note(i18n::tr_lit("Acercate un poco más a la silla."), 2);
            walk_take_cart(story_ask.id, q->m[12], q->m[13], q->m[14], std::atan2(q->m[4], q->m[5]), 0.95f, 0.5f, 0.32f);
        } else if (a == 10) {
            walk_leave_cart();
        }
        if (people.sim && !people.leaving) oo_people_answer(people.sim, story_ask.id, a);
        if (take) story_ask.pushing = true, story_ask.t = story_now();
        else story_ask = {};
    };
    auto story_events = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        if (!people.sim || people.leaving) {
            if (walk.cart.who) walk_leave_cart();
            story_ask = {};
            return;
        }
        // the wheelchair pushed: where the hands have it (openOMSI puts it 95 cm before who pushes it, facing their way)
        if (const auto& c = walk.cart; c.on && c.who && coop_walk_active) {
            oo_people_me(people.sim, 1, c.x - std::sin(c.yaw) * 0.95, c.y - std::cos(c.yaw) * 0.95, walk.z, c.yaw * 57.29578);
            static double s_seen = 0.0, s_still = 0.0;
            const bool there = std::any_of(people.all.begin(), people.all.begin() + static_cast<std::ptrdiff_t>((std::min)(static_cast<std::size_t>(people.n), people.all.size())), [&](const auto& q) { return q.id == c.who; });
            if (there || now < s_seen) s_seen = now;
            if (std::hypot(walk.vx, walk.vy) > 0.15f || now < s_still) s_still = now;
            const bool done = c.gone > 15.0 && now - s_still > 1.2; // (far enough, and stopped: they go on by themselves)
            if (done) story_answer(10);
            else if (now - s_seen > 1.5) walk_leave_cart(), story_ask = {}; // (they are not in the map any more)
        } else {
            if (story_ask.pushing) story_answer(10); // (off their feet with it in their hands)
            oo_people_me(people.sim, coop_walk_active ? 1 : 0, walk.x, walk.y, walk.z, walk.yaw * 57.29578);
        }
        OoFolkEvent e{};
        for (int n = 0; n < 32 && oo_people_event(people.sim, &e) != 0; ++n) {
            e.text[sizeof(e.text) - 1] = 0;
            static const char* s_log = std::getenv("FEDITOR_STORY_LOG"); // (test: what they say, in the log; every question answered with that number)
            if (s_log) log::info("story: event " + std::to_string(e.kind) + " id=" + std::to_string(e.id) + " what=" + std::to_string(e.what) + " value=" + std::to_string(e.value) + " " + e.text);
            const auto pick = [&](std::initializer_list<const char*> v) { return std::string(*(v.begin() + (e.id + static_cast<unsigned>(now)) % v.size())); };
            switch (e.kind) {
            case 1:
                story_ask = {e.id, e.what, e.text, now, true, false};
                break;
            case 2:
                story_note(e.what == 1 ? i18n::tr_lit("¡Me caí del asiento!") : i18n::tr_lit("¡Me caí! Más despacio, por favor."), 2, e.id);
                story.trip_comfort = (std::max)(1.f, story.trip_comfort - 0.4f);
                story.comfort = (std::max)(1.f, story.comfort - 0.6f * story_mild());
                story_kind(-1.f);
                break;
            case 3:
                story_note(pick({i18n::tr_lit("¡Eh, más despacio!"), i18n::tr_lit("¡No somos ganado!"), i18n::tr_lit("¡Cuidado con los frenos!"), i18n::tr_lit("¿Dónde aprendiste a manejar?")}), 2, e.id);
                story.trip_comfort = (std::max)(1.f, story.trip_comfort - 0.1f);
                break;
            case 4:
                story_note(i18n::tr_lit("Atropellaste a alguien. Frená y fijate cómo está."), 2);
                if (story.on) {
                    const double fine = 40.0 + e.value * 4.0;
                    story.money -= fine;
                    ++story.crashes, ++story.job_crashes, ++story.trip_crashes;
                    story_kind(-8.f);
                    story_note(std::string(i18n::tr_lit("Multa")) + "  -" + story_money(fine), 2);
                    story.dirty = true;
                }
                break;
            case 5:
                story_kind(e.what == 9 ? 1.f : e.value > 1.5f ? 3.f : 2.f);
                story_note(pick({i18n::tr_lit("¡Gracias!"), i18n::tr_lit("¡Muchas gracias!"), i18n::tr_lit("Muy amable, gracias.")}), 1, e.id);
                break;
            case 6:
                if (walk.cart.who == e.id) walk_leave_cart();
                if (story_ask.id == e.id) story_ask = {};
                break;
            case 7: story_note(i18n::tr_lit("¡Gracias por el asiento!"), 1, e.id); break;
            case 8:
                story_kind(-1.5f);
                story_note(pick({i18n::tr_lit("¡Qué falta de respeto!"), i18n::tr_lit("No puede ser…"), i18n::tr_lit("¡Voy a hacer un reclamo!")}), 2, e.id);
                break;
            case 9: // (what people say to each other: mod_people)
                if (const char* t = people_line(e.what)) story_note(t, 0, e.id);
                break;
            default: break;
            }
        }
        if (story_ask.open && !story_ask.pushing && now - story_ask.t > 40.0) story_ask = {};
    };
    // One of the buttons 1..n, by hand or with Ctrl and its number; 0 none
    auto story_buttons = [&](std::initializer_list<const char*> names) {
        int got = 0, k = 0;
        const auto& io = ImGui::GetIO();
        for (const char* n : names) {
            ++k;
            char b[160];
            std::snprintf(b, sizeof(b), play_shared.on ? "%s  (%d)###story_b%d" : "%s  (Ctrl+%d)###story_b%d", n, k, k);
            if (ImGui::Button(b, ImVec2(-1.f, 0.f))) got = k;
            if ((io.KeyCtrl || play_shared.on) && !io.KeyShift && !io.KeyAlt && !io.WantTextInput && ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + k), false)) got = k;
        }
        play_shared.digits = play_shared.on;
        return got;
    };
    // Where the 3D view begins: the bar and the cards stand there, never over the editor's panels
    const auto story_corner = [&]() {
        float a[4];
        ui::free_picture(a);
        return ImVec2(a[0] + 14.f, a[1] + a[3] * 0.1f);
    };
    constexpr ImGuiWindowFlags kStoryCard = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                                            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    auto story_draw_ask = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (!story_ask.open) return;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.62f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(360.f, 0.f), ImVec2(460.f, 600.f));
        int a = 0;
        if (ImGui::Begin("##story_ask", nullptr, kStoryCard)) {
            char t[256];
            const char* to = story_ask.text.c_str();
            switch (story_ask.what) {
            case 1: std::snprintf(t, sizeof(t), i18n::tr_lit("¿Este va hasta %s?"), to); break;
            case 2: std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("¿Puedo bajar por adelante?")); break;
            case 3: std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("¿Me ayuda a subir con la silla? ¿Tiene rampa?")); break;
            case 4: std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("Me bajo acá. ¿Me pone la rampa?")); break;
            case 5: std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("Disculpe, ¿qué línea es esta?")); break;
            default: std::snprintf(t, sizeof(t), "%s", story_ask.pushing ? i18n::tr_lit("Estás empujando la silla de ruedas.") : i18n::tr_lit("No puedo subir el cordón. ¿Me ayuda?")); break;
            }
            ImGui::PushTextWrapPos(440.f);
            ImGui::TextUnformatted(t);
            ImGui::PopTextWrapPos();
            if (story_ask.pushing) ImGui::TextDisabled("%s", walk.cart.gone > 15.0 ? i18n::tr_lit("Ya está: pará y sigue solo.") : i18n::tr_lit("Llevala unos metros por la vereda. Gira hacia donde mirás."));
            if (const auto d = omsi::duty::current(); d.active && story_ask.what != 3 && story_ask.what != 4 && story_ask.what != 6) {
                // the way one drives, for who is asked about it: whether it stops there, and what comes next
                int at = -1, n = 0;
                for (int i = (std::max)(0, d.next_stop); i < static_cast<int>(d.stops.size()); ++i) {
                    const auto& q = d.stops[static_cast<std::size_t>(i)];
                    if (!q.stops) continue;
                    ++n;
                    if (story_ask.what == 1 && at < 0 && story_same(q.name, story_ask.text)) at = n;
                }
                ImGui::PushTextWrapPos(440.f);
                if (story_ask.what == 1) {
                    if (at > 0) std::snprintf(t, sizeof(t), i18n::tr_lit("Sí: tu recorrido para ahí, dentro de %d paradas."), at);
                    else std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("No está entre las paradas que te quedan."));
                    ImGui::TextColored(at > 0 ? ImVec4(0.55f, 0.9f, 0.6f, 1.f) : ImVec4(0.98f, 0.82f, 0.4f, 1.f), "%s", t);
                }
                std::string next;
                n = 0;
                for (int i = (std::max)(0, d.next_stop); i < static_cast<int>(d.stops.size()) && n < 5; ++i)
                    if (const auto& q = d.stops[static_cast<std::size_t>(i)]; q.stops) next += (n++ ? "  ›  " : "") + omsi::text::on_screen(q.name);
                if (!next.empty()) ImGui::TextDisabled("%s %s: %s", i18n::tr_lit("Línea"), d.line.c_str(), next.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::Spacing();
            const char *yes = i18n::tr_lit("Sí"), *no = i18n::tr_lit("No"), *dunno = i18n::tr_lit("No sé");
            switch (story_ask.what) {
            case 1:
                a = story_buttons({yes, no, dunno, i18n::tr_lit("No, tomá otra línea o en sentido contrario")});
                break;
            case 2:
                a = story_buttons({yes, i18n::tr_lit("No, por la puerta de atrás")});
                break;
            case 3:
            case 4:
                if (!story_ask.text.empty()) { // (the bus has one: they wait until it is down)
                    a = story_buttons({i18n::tr_lit("Bajo la rampa"), i18n::tr_lit("No tengo rampa"), i18n::tr_lit("Bajo yo a ayudar (F7)"), i18n::tr_lit("Que ayude alguien a subirla a mano")});
                } else {
                    a = story_buttons({i18n::tr_lit("Bajo yo a ayudar (F7)"), i18n::tr_lit("Que ayude alguien a subirla a mano")});
                    a = a == 1 ? 3 : a == 2 ? 4 : 0;
                }
                break;
            case 5: {
                const auto d = omsi::duty::current();
                std::snprintf(t, sizeof(t), i18n::tr_lit("La %s a %s"), d.line.empty() ? "?" : d.line.c_str(), d.destination.empty() ? "?" : d.destination.c_str());
                a = story_buttons({d.active ? t : i18n::tr_lit("Estoy fuera de servicio"), dunno});
                break;
            }
            default:
                if (coop_walk_active) {
                    a = story_ask.pushing ? story_buttons({i18n::tr_lit("Soltar la silla")}) : story_buttons({i18n::tr_lit("Empujar la silla"), i18n::tr_lit("Ahora no")});
                    if (a == 1) a = 10;
                } else {
                    ImGui::TextDisabled("%s", i18n::tr_lit("Frená y bajate con F7 para ayudar."));
                    a = story_buttons({i18n::tr_lit("Ahora no")}) ? 2 : 0;
                }
            }
        }
        ImGui::End();
        if (a) story_answer(a);
    };
    // What people say, over their heads; the rest on the left
    auto story_draw_notes = [&](double now) {
        std::erase_if(story_notes, [&](const StoryNote& n) { return now - n.t > (n.id ? 4.5 : 8.0); });
        if (story_notes.empty() && !story_ask.open) return;
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
        input::cursor_to_framebuffer(window, mx, my, fw, fh);
        camera.build_world_view_proj(fh > 0.f ? fw / fh : 1.6f, wvp);
        const ImGuiIO& io = ImGui::GetIO();
        const float fs = ImGui::GetFontSize();
        const auto bubble = [&](ImVec2 at, const std::string& s, int tone, bool middle) {
            const ImVec2 ts = ImGui::CalcTextSize(s.c_str());
            if (middle) at.x -= ts.x * 0.5f, at.y -= ts.y;
            at.x = (std::clamp)(at.x, vp->Pos.x + 12.f, (std::max)(vp->Pos.x + 12.f, vp->Pos.x + vp->Size.x - ts.x - 12.f));
            const ImU32 back = tone == 1 ? IM_COL32(24, 92, 54, 225) : tone == 2 ? IM_COL32(140, 38, 32, 225) : IM_COL32(28, 30, 36, 225);
            dl->AddRectFilled(ImVec2(at.x - 9.f, at.y - 5.f), ImVec2(at.x + ts.x + 9.f, at.y + ts.y + 5.f), back, 7.f);
            dl->AddText(at, IM_COL32(255, 255, 255, 255), s.c_str());
        };
        const auto head = [&](std::uint32_t id, ImVec2& out) {
            for (std::size_t i = 0; i < people.n && i < people.all.size(); ++i) {
                const auto& q = people.all[i];
                if (q.id != id) continue;
                float sx = 0.f, sy = 0.f;
                if (!world_to_screen(q.m[12], q.m[13], q.m[14] + 1.95f, 0.f, 0.f, fw, fh, wvp, sx, sy)) return false;
                out = ImVec2(vp->Pos.x + sx * io.DisplaySize.x / (std::max)(fw, 1.f), vp->Pos.y + sy * io.DisplaySize.y / (std::max)(fh, 1.f));
                return out.x > vp->Pos.x && out.x < vp->Pos.x + vp->Size.x && out.y > vp->Pos.y + 20.f && out.y < vp->Pos.y + vp->Size.y;
            }
            return false;
        };
        float y = vp->Pos.y + vp->Size.y * 0.32f;
        std::unordered_set<std::uint32_t> had;
        for (auto it = story_notes.rbegin(); it != story_notes.rend(); ++it) {
            ImVec2 at;
            if (it->id && !had.insert(it->id).second) continue;
            if (it->id && head(it->id, at)) {
                bubble(at, it->text, it->tone, true);
                continue;
            }
            bubble(ImVec2(story_corner().x + 10.f, y), it->text, it->tone, false);
            y += fs + 16.f;
        }
        if (ImVec2 at; story_ask.open && !story_ask.pushing && !had.count(story_ask.id) && head(story_ask.id, at)) bubble(at, "?", 0, true);
    };

#include "mod_story_life.inc.cpp"
    // ----- the story, once a frame -----
    auto story_tick = [&](double now, float dt) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        if (walk_too_fast) { // (one on the screen at a time, however often the key is pressed)
            walk_too_fast = false;
            const std::string why = i18n::tr_lit("Detene el bus (menos de 5 km/h) para bajarte con F7");
            if (std::none_of(story_notes.begin(), story_notes.end(), [&](const StoryNote& n) { return n.text == why; }))
                story_notes.push_back({why, story_now(), 0, 2});
        }
        if (s.scan.valid() && s.scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            s.cars = s.scan.get();
            story_own_cars();
            log::info("story: " + std::to_string(s.cars.size()) + " vehicles to drive");
        }
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        if ((s.on || play_shared.on) && !cfg.beamng) {
            own_cars_put(glfwGetTime()); // (mod_own_cars: a look at a flag once they are in the game)
            if (!s.own_seen && s.scanned && !s.scan.valid() && own_cars.there.load()) s.own_seen = true, story_own_cars();
            story_map_name();
            if (!s.scanned && !cfg.omsi_root.empty()) {
                s.scanned = true;
                s.scan = std::async(std::launch::async, story_scan, cfg.omsi_root);
            }
        }
        if (!s.on || cfg.beamng) {
            story_shared.run = 6.5f, story_shared.walk = 2.2f;
            if (s.job != StoryJob::None) story_drop_job(false);
            if (s.line_at) s.line_at = 0, s.line_bus = nullptr, story_shared.goal = false;
            s.trips_seen = story_shared.trips;
            // (playing without the story: the rides and the way to a place are there all the same, for nothing)
            if (s.order == 1 || (s.order == 2 && !coop_walk_active) || !play_shared.on) s.order = 0;
            float px, py;
            px = coop_walk_active ? walk.x : driving ? omsi_bus->x : camera.target_x, py = coop_walk_active ? walk.y : driving ? omsi_bus->y : camera.target_y;
            if (s.nav && story_shared.goal && std::hypot(story_shared.wx - tile_ox - px, story_shared.wy - tile_oy - py) < 12.0) s.nav = false, story_shared.goal = false;
            return;
        }
        if (sim_paused) dt = 0.f;
        bool mine = false;
        const int kind = driving ? story_vehicle(mine) : -1;
        float x = camera.target_x, y = camera.target_y, kmh = 0.f;
        if (driving) {
            OoStatus st{};
            oo_status(omsi_bus->oo, &st);
            kmh = std::fabs(st.speed_kmh);
            x = omsi_bus->x, y = omsi_bus->y;
            // how it is driven: braking, corners, knocks
            if (dt > 0.0005f && s.drove) {
                const float v = st.speed_kmh / 3.6f, a = (v - s.v_was) / dt;
                float turn = omsi_bus->heading_deg - s.h_was;
                turn -= 360.f * std::round(turn / 360.f);
                const float side = std::fabs(v * turn / 57.29578f / dt);
                s.acc += (std::fabs(a) - s.acc) * (std::min)(1.f, dt * 6.f);
                const float rough = (std::max)(0.f, s.acc - 3.4f) + (std::max)(0.f, (std::min)(side, 12.f) - 4.5f);
                s.comfort = (std::max)(1.f, s.comfort - rough * dt * 0.12f * story_mild());
                s.trip_comfort = (std::max)(1.f, s.trip_comfort - rough * dt * 0.05f);
                // (no brakes do that: into something. A jump from place to place moves the speed too, but not from over 6 km/h to less)
                if (std::fabs(s.v_was) > 1.7f && std::fabs(s.v_was) - std::fabs(v) > (std::max)(1.2f, 16.f * dt) && now - s.crash_t > 2.5 && !omsi_bus->waiting_stream) {
                    s.crash_t = now;
                    const double cost = std::round(15.0 + (std::fabs(s.v_was) - std::fabs(v)) * 9.0);
                    ++s.crashes, ++s.job_crashes, ++s.trip_crashes;
                    s.money -= cost;
                    if (auto* q = story_state(story_rel(omsi_bus->bus_file))) {
                        const float hit = (std::fabs(s.v_was) - std::fabs(v)) * 0.006f;
                        q->engine = (std::max)(0.3f, q->engine - hit), q->brakes = (std::max)(0.35f, q->brakes - hit * 0.7f), q->gears = (std::min)(1.f, q->gears + hit);
                    }
                    story_note(std::string(i18n::tr_lit("Choque: arreglo")) + "  -" + story_money(cost), 2);
                    s.dirty = true;
                }
            }
            s.v_was = st.speed_kmh / 3.6f;
            s.h_was = omsi_bus->heading_deg;
        } else if (coop_walk_active) {
            x = walk.x, y = walk.y;
        }
        s.drove = driving;
        const bool playing = driving || coop_walk_active;
        if (playing && (s.m_t += dt) > 1440.0) story_meta_new(), story_note(i18n::tr_lit("Hay metas nuevas para hoy."));
        // hunger and strength
        if (playing && dt > 0.f) {
            s.hunger = (std::max)(0.f, s.hunger - dt * (story_shared.running ? 0.06f : 0.025f));
            // (tired after an hour awake; a full stomach holds it off)
            s.sleep = (std::max)(0.f, s.sleep - dt * (s.hunger > 60.f ? 0.022f : 0.032f));
            const float top = s.hunger < 15.f || s.sleep < 15.f ? 45.f : 100.f;
            const bool run = coop_walk_active && story_shared.running && !s.tired;
            if (run) s.energy = (std::max)(0.f, s.energy - dt * 2.8f);
            else if (s.energy < top) s.energy = (std::min)(top, s.energy + dt * 4.5f);
            if (s.energy <= 0.5f) s.tired = true;
            else if (s.energy > 22.f) s.tired = false;
            story_shared.run = s.tired ? 2.f : s.hunger < 15.f ? 4.8f : 6.5f;
            story_shared.walk = s.hunger < 5.f ? 1.6f : 2.2f;
            static bool s_told = false;
            if (s.hunger < 15.f && !s_told) s_told = true, story_note(i18n::tr_lit("Tenés hambre. Pedí algo de comer con el celular."), 2);
            if (s.hunger > 40.f) s_told = false;
            static bool s_yawned = false;
            if (s.sleep < 15.f && !s_yawned) s_yawned = true, story_note(i18n::tr_lit("Tenés sueño. Andá a tu casa a dormir."), 2);
            if (s.sleep > 40.f) s_yawned = false;
        }
        // the rent of a day: 24 minutes of driving it
        if (driving && dt > 0.f && !s.rented.empty() && !s.rent_share && story_same(s.rented, story_rel(omsi_bus->bus_file))) {
            s.day_s += dt;
            if (s.day_s >= 1440.0) {
                s.day_s = 0.0;
                if (const auto* c = story_car(s.rented)) {
                    s.money -= c->rent;
                    story_note(std::string(i18n::tr_lit("Alquiler del día")) + "  -" + story_money(c->rent), 0);
                }
                s.dirty = true;
            }
        }
        // the wages of a line's trip
        if (s.trips_seen != story_shared.trips) {
            s.trips_seen = story_shared.trips;
            const double late = (std::max)(0.0, std::fabs(static_cast<double>(story_shared.trip_late)) - 120.0) / 60.0;
            const int carried = (std::max)(0, bus_riders_moved - s.moved_was);
            const float stars = (std::clamp)(s.trip_comfort - static_cast<float>(s.trip_crashes) * 0.7f - static_cast<float>((std::min)(late * 0.15, 2.0)), 1.f, 5.f);
            const bool lined = s.line_at == 3;
            double pay = lined ? s.line.pay + carried * 0.4 : 20.0 + story_shared.trip_stops * 3.5 + carried * 0.4;
            if (mine && !(lined && !s.line.own)) pay = pay * (lined ? 1.0 : 1.5) + carried * 1.2; // (the fares are theirs)
            pay = std::round(pay * (0.6 + 0.08 * stars));
            ++s.jobs;
            s.stars += stars;
            const int lv = story_level();
            s.xp += 30 + story_shared.trip_stops * 5;
            story_rate(3, stars, 30 + story_shared.trip_stops * 5);
            if (s.employed) ++s.shift_trips, s.shift_stars += stars;
            if (lined) {
                s.line_at = 4, s.line_t = now;
                if (!s.line.own) story_note(i18n::tr_lit("Listo: estacioná, bajate con F7 y dejá el colectivo ahí."));
            }
            char b[64];
            std::snprintf(b, sizeof(b), "  %.1f/5", static_cast<double>(stars));
            story_earn(pay, 0.0, std::string(i18n::tr_lit("Sueldo del recorrido")) + b);
            if (story_level() > lv) story_note(std::string(i18n::tr_lit("Subiste de nivel")) + ": " + std::to_string(story_level()), 1);
        }
        const auto duty = omsi::duty::current();
        {
            static std::uint64_t s_run = 0;
            if (duty.active && duty.run != s_run) s_run = duty.run, s.trip_comfort = 5.f, s.trip_crashes = 0, s.moved_was = bus_riders_moved;
        }
        story_life(now, dt, driving, mine, kind, kmh, x, y);
        // --- the job
        const float ax = static_cast<float>(s.ax - tile_ox), ay = static_cast<float>(s.ay - tile_oy), bx = static_cast<float>(s.bx - tile_ox), by = static_cast<float>(s.by - tile_oy);
        const float da = std::hypot(ax - x, ay - y), db = std::hypot(bx - x, by - y);
        const float close = driving ? 13.f : 4.f;
        const bool stands = !driving || kmh < 3.f;
        const auto begin = [&](StoryJob j) {
            s.job = j, s.t = now, s.hold = 0.f;
            log::info("story: job part " + std::to_string(static_cast<int>(j)) + ", customer " + std::to_string(s.person ? story_fare_at() : -1));
        };
        if (s.job != StoryJob::None && s.job != StoryJob::Offer && duty.active) story_drop_job(true); // (a line's trip instead)
        switch (s.job) {
        case StoryJob::None:
            if (!s.available || !driving || duty.active || s.order || now < s.next_offer || dt <= 0.f || (play_shared.on && play_shared.mode != 2)) break;
            if (kind == 4 || !mine) {
                s.next_offer = now + 10.0;
                break;
            }
            story_offer(now, kind, x, y);
            break;
        case StoryJob::Offer:
            if (now - s.t > 25.0 || !driving) s.job = StoryJob::None, s.next_offer = now + story_random(10.0, 30.0);
            break;
        case StoryJob::Pickup:
            if (s.person && s.job_kind == 0 && story_fare_at() == 6) { // (knocked down before getting in)
                story_drop_job(true);
                break;
            }
            if (s.job_kind == 0) {
                if (!s.person && da < 150.f && people.sim && !people.leaving) {
                    const float gz = coop_ground(ax, ay, s.az + 2.f);
                    story_fare(1, ax, ay, gz, s.ah - 90.f); // (to the street)
                    s.person = true;
                }
                if (driving && da < close && stands) {
                    if (s.person) story_fare(2);
                    begin(StoryJob::Boarding);
                }
            } else if (da < close && stands) {
                s.hold += dt;
                if (s.hold > 3.f) {
                    story_note(s.job_kind == 1 ? i18n::tr_lit("Retiraste el pedido. Llevalo antes de que se enfríe.") : i18n::tr_lit("Cargaste el paquete."));
                    story_leg(now);
                    begin(StoryJob::Deliver);
                }
            } else {
                s.hold = 0.f;
            }
            if (s.job == StoryJob::Pickup && now - s.t > 900.0) story_drop_job(true);
            break;
        case StoryJob::Boarding: {
            const int at = s.person ? story_fare_at() : (now - s.t > 3.0 ? 4 : 2);
            if (s.person && kmh > 12.f && da > 25.f) { // (driven off without them)
                story_drop_job(true);
                break;
            }
            if (at == 4 || now - s.t > 45.0 || (at == 6 && now - s.t > 1.0)) {
                if (at != 4 && s.person) story_fare(5), s.person = false; // (no way to the door: they are in, unseen)
                story_leg(now);
                if (const auto* q = driving ? story_state(story_rel(omsi_bus->bus_file)) : nullptr; q && q->dirt > (s.ord.trait == 4 ? 0.4f : 0.65f)) {
                    s.treat -= 0.3f;
                    story_note(i18n::tr_lit("El pasajero se queja: el auto está sucio."), 2);
                }
                begin(StoryJob::Deliver);
            }
            break;
        }
        case StoryJob::Deliver:
            // (somebody in the back says something, once on the way)
            if (s.job_kind == 0 && s.talk == 0 && now - s.t > (s.ord.trait == 2 ? 10.0 : 22.0) && db > 120.f && !story_ask.open) s.talk = 1, s.talk_t = now;
            if (s.talk == 1 && now - s.talk_t > 20.0) s.talk = 2, s.treat -= s.ord.trait == 2 ? 0.2f : 0.05f;
            if (s.job_kind != 0 && !s.person && db < 150.f && people.sim && !people.leaving) {
                story_fare(1, bx, by, coop_ground(bx, by, s.bz + 2.f), s.bh - 90.f);
                s.person = true;
            }
            if (db < close && stands) {
                if (s.person && s.job_kind == 0) story_fare(3);
                else if (s.person) { // (to the driver's window, or the hand)
                    float tx = x, ty = y, tz = coop_walk_active ? walk.z : s.bz;
                    if (driving) {
                        const float h = omsi_bus->heading_deg / 57.29578f, r = omsi_bus->doc.bbox_half_x + 0.7f;
                        const float lx = std::cos(h) * r, ly = -std::sin(h) * r;
                        const bool right = std::hypot(x + lx - bx, y + ly - by) < std::hypot(x - lx - bx, y - ly - by);
                        tx += right ? lx : -lx, ty += right ? ly : -ly, tz = omsi_bus->z;
                    }
                    story_fare(4, tx, ty, tz);
                }
                begin(StoryJob::Alighting);
            }
            break;
        case StoryJob::Alighting: {
            const int at = s.person ? story_fare_at() : 0;
            const bool done = !s.person ? now - s.t > 2.5 : s.job_kind == 0 ? at == 6 || at == 0 : at == 7;
            if ((done && now - s.t > 1.0) || now - s.t > 25.0) {
                if (s.person && s.job_kind != 0) story_fare(5);
                story_finish(now);
            }
            break;
        }
        }
        // --- on foot: a meal, a ride
        if (s.order == 1) {
            const float px = x, py = y;
            if (!s.order_person && now > s.order_t - 14.0 && people.sim && !people.leaving && coop_walk_active && s.job == StoryJob::None) {
                float p[4];
                if (story_place(px, py, 8.f, 35.f, false, p)) {
                    story_fare(1, p[0], p[1], coop_ground(p[0], p[1], p[2] + 2.f), p[3]);
                    s.order_person = true;
                }
            }
            if (s.order_person && coop_walk_active) {
                static double s_called = 0.0;
                if (now - s_called > 2.0 && story_fare_at() != 7) s_called = now, story_fare(4, walk.x + 0.9 * std::sin(walk.yaw), walk.y + 0.9 * std::cos(walk.yaw), walk.z);
            }
            if ((s.order_person && story_fare_at() == 7) || now > s.order_t + (s.order_person ? 25.0 : 0.0)) {
                const bool by_hand = s.order_person;
                s.hunger = 100.f;
                s.order = 0;
                if (s.order_person) story_fare(5);
                s.order_person = false;
                log::info("story: the food is there, brought by " + std::string(by_hand ? "somebody" : "nobody"));
                story_note(i18n::tr_lit("Llegó la comida. ¡Buen provecho!"), 1);
                s.dirty = true;
            }
        } else if (s.order == 2 && !coop_walk_active) {
            s.order = 0;
        }
        if ((s.dirty && now - s.save_t > 1.0) || now - s.save_t > 20.0) story_save();
    };

    auto story_draw = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        float x = camera.target_x, y = camera.target_y, head = 0.f;
        if (driving) x = omsi_bus->x, y = omsi_bus->y, head = omsi_bus->heading_deg / 57.29578f;
        else if (coop_walk_active) x = walk.x, y = walk.y, head = walk.yaw;
        const auto far_text = [](double m) {
            char b[32];
            if (m < 950.0) std::snprintf(b, sizeof(b), "%.0f m", std::round(m / 10.0) * 10.0);
            else std::snprintf(b, sizeof(b), "%.1f km", m / 1000.0);
            return std::string(b);
        };
        // the bar on the left: money, level, hunger, strength
        if (s.on && (driving || coop_walk_active)) {
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const float fs = ImGui::GetFontSize(), w = fs * 11.5f, px = story_corner().x, py = story_corner().y;
            dl->AddRectFilled(ImVec2(px, py), ImVec2(px + w, py + fs * 7.9f), IM_COL32(20, 22, 27, 205), 8.f);
            const std::string money = story_money(s.money);
            dl->AddText(ImGui::GetFont(), fs * 1.35f, ImVec2(px + 10.f, py + 6.f), s.money < 0.0 ? IM_COL32(255, 120, 104, 255) : IM_COL32(130, 226, 150, 255), money.c_str());
            char b[64];
            std::snprintf(b, sizeof(b), "%s %d", i18n::tr_lit("Nivel"), story_level());
            const float lw = ImGui::CalcTextSize(b).x;
            dl->AddText(ImVec2(px + w - lw - 10.f, py + 9.f), IM_COL32(230, 232, 238, 255), b);
            const auto gauge = [&](float gy, const char* name, float v, ImU32 col) {
                dl->AddText(ImVec2(px + 10.f, gy), IM_COL32(190, 194, 204, 255), name);
                const float x0 = px + fs * 4.6f, x1 = px + w - 10.f, h = fs * 0.5f, y0 = gy + fs * 0.3f;
                dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y0 + h), IM_COL32(60, 64, 74, 255), h * 0.5f);
                if (v > 2.f) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + (x1 - x0) * v * 0.01f, y0 + h), v < 20.f ? IM_COL32(230, 80, 64, 255) : col, h * 0.5f);
            };
            gauge(py + fs * 2.1f, i18n::tr_lit("Comida"), s.hunger, IM_COL32(240, 170, 60, 255));
            gauge(py + fs * 3.5f, i18n::tr_lit("Energía"), s.energy, IM_COL32(90, 170, 250, 255));
            gauge(py + fs * 4.9f, i18n::tr_lit("Sueño"), s.sleep, IM_COL32(170, 130, 240, 255));
            const StoryVeh* q = driving ? story_state(story_rel(omsi_bus->bus_file)) : nullptr;
            const int burns = q ? story_burns(q->file) : 0;
            if (burns) gauge(py + fs * 6.3f, burns == 2 ? i18n::tr_lit("Batería") : i18n::tr_lit("Nafta"), q->fuel * 100.f, IM_COL32(120, 210, 130, 255));
            else dl->AddText(ImVec2(px + 10.f, py + fs * 6.3f), IM_COL32(190, 194, 204, 255), play_shared.on ? i18n::tr_lit("Celular: Tab") : i18n::tr_lit("Celular: Ctrl+T"));
        }
        // what there is to do now
        if (s.on && s.job != StoryJob::None) {
            ImGui::SetNextWindowPos(ImVec2(story_corner().x, story_corner().y + ImGui::GetFontSize() * 8.4f), ImGuiCond_Always);
            ImGui::SetNextWindowSizeConstraints(ImVec2(270.f, 0.f), ImVec2(340.f, 500.f));
            if (ImGui::Begin("##story_job", nullptr, kStoryCard)) {
                const char* kinds[3] = {i18n::tr_lit("Viaje"), i18n::tr_lit("Comida"), i18n::tr_lit("Paquete")};
                const double dx = story_shared.wx - tile_ox - x, dy = story_shared.wy - tile_oy - y, d = std::hypot(dx, dy);
                if (s.job == StoryJob::Offer) {
                    {
                        const ImVec2 p = ImGui::GetCursorScreenPos();
                        const float w = 300.f, h = 104.f;
                        story_picture(ImGui::GetWindowDrawList(), p, ImVec2(p.x + w, p.y + h), story_job_photo(s.job_kind, s.ord.thing), 7.f);
                        ImGui::Dummy(ImVec2(w, h));
                    }
                    if (s.ord.chain) ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.4f, 1.f), i18n::tr_lit("Pedido en cadena: +%d %%"), 5 * (std::min)(s.ord.chain, 6));
                    ImGui::Text("%s   %s", s.job_kind ? story_thing(s.job_kind, s.ord.thing) : kinds[0], story_money(s.pay).c_str());
                    if (!s.ord.who.empty()) ImGui::TextDisabled("%s, %s", s.ord.who.c_str(), story_order_tags(s.ord).c_str());
                    ImGui::Text("%s: %s  %s", i18n::tr_lit("Hasta el pedido"), far_text(std::hypot(s.ax - tile_ox - x, s.ay - tile_oy - y)).c_str(), s.a_name.c_str());
                    ImGui::Text("%s: %s  %s", i18n::tr_lit("Recorrido"), far_text(s.km * 1000.0).c_str(), s.b_name.c_str());
                    ImGui::ProgressBar(static_cast<float>((std::clamp)(1.0 - (now - s.t) / 25.0, 0.0, 1.0)), ImVec2(-1.f, 4.f), "");
                    if (story_ask.open) {
                        ImGui::TextDisabled("%s", i18n::tr_lit("Primero contestá la pregunta."));
                    } else if (const int a = story_buttons({i18n::tr_lit("Aceptar"), i18n::tr_lit("Rechazar")}); a == 1) {
                        story_accept(now, x, y);
                    } else if (a == 2) {
                        s.job = StoryJob::None;
                        s.next_offer = now + story_random(10.0, 25.0);
                    }
                } else {
                    const char* what = s.job == StoryJob::Pickup ? (s.job_kind == 0 ? i18n::tr_lit("Buscá al pasajero") : i18n::tr_lit("Retirá el pedido"))
                                       : s.job == StoryJob::Boarding ? i18n::tr_lit("Está subiendo: esperá")
                                       : s.job == StoryJob::Deliver  ? (s.job_kind == 0 ? i18n::tr_lit("Llevalo a su destino") : i18n::tr_lit("Entregá el pedido"))
                                                                     : i18n::tr_lit("Esperá un momento");
                    ImGui::TextUnformatted(what);
                    if (s.job == StoryJob::Pickup || s.job == StoryJob::Deliver) {
                        // (an arrow the way it lies)
                        const float a = static_cast<float>(std::atan2(dx, dy)) - head, r = ImGui::GetTextLineHeight() * 0.45f;
                        const ImVec2 c0 = ImGui::GetCursorScreenPos(), c(c0.x + r, c0.y + r * 1.1f), f(std::sin(a), -std::cos(a));
                        ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(c.x + f.x * r, c.y + f.y * r), ImVec2(c.x - f.x * r - f.y * r * 0.7f, c.y - f.y * r + f.x * r * 0.7f),
                                                                      ImVec2(c.x - f.x * r + f.y * r * 0.7f, c.y - f.y * r - f.x * r * 0.7f), IM_COL32(250, 206, 70, 255));
                        ImGui::Dummy(ImVec2(r * 2.f, r * 2.f));
                        ImGui::SameLine();
                        ImGui::Text("%s  %s", far_text(d).c_str(), story_shared.name.c_str());
                    }
                    if (!s.ord.who.empty()) ImGui::TextDisabled("%s, %s", s.ord.who.c_str(), story_order_tags(s.ord).c_str());
                    if (s.talk == 1 && s.job == StoryJob::Deliver) {
                        const char *say, *good, *bad;
                        switch (s.ord.trait) {
                        case 1: say = i18n::tr_lit("Llego tarde. ¿Vamos bien de tiempo?"), good = i18n::tr_lit("Voy por el camino más corto"), bad = i18n::tr_lit("Hubiera salido antes"); break;
                        case 2: say = i18n::tr_lit("¡Qué día! ¿Hace mucho que maneja?"), good = i18n::tr_lit("Charlar un rato"), bad = i18n::tr_lit("Cortar la charla"); break;
                        case 3: say = i18n::tr_lit("¿Puedo poner música?"), good = i18n::tr_lit("Claro, elija usted"), bad = i18n::tr_lit("Prefiero que no"); break;
                        case 4: say = i18n::tr_lit("Prefiero viajar en silencio."), good = i18n::tr_lit("Entendido"), bad = i18n::tr_lit("Seguir hablando"); break;
                        default: say = i18n::tr_lit("¿Le molesta si abro un poco la ventanilla?"), good = i18n::tr_lit("Para nada, abra"), bad = i18n::tr_lit("Sí, me molesta"); break;
                        }
                        ImGui::Separator();
                        ImGui::PushTextWrapPos(300.f);
                        ImGui::TextUnformatted(say);
                        ImGui::PopTextWrapPos();
                        if (const int a = story_ask.open ? 0 : story_buttons({good, bad}); a) {
                            s.talk = 2, s.treat += a == 1 ? (s.ord.trait == 2 ? 0.35f : 0.2f) : -0.35f;
                            story_kind(a == 1 ? 1.f : -1.f);
                        }
                        ImGui::Separator();
                    }
                    const int left = static_cast<int>(s.due - now);
                    if (left >= 0) ImGui::Text("%s   %d:%02d", story_money(s.pay).c_str(), left / 60, left % 60);
                    else ImGui::TextColored(ImVec4(1.f, 0.5f, 0.4f, 1.f), "%s   %s", story_money(s.pay).c_str(), i18n::tr_lit("tarde"));
                    if (ImGui::SmallButton(i18n::tr_lit("Dejar el trabajo"))) story_drop_job(true);
                }
            }
            ImGui::End();
        }
    };
    // The food or the ride asked for on foot: how long still, and the ride itself
    auto story_draw_order = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        if (!s.order) return;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(story_corner().x, story_corner().y + ImGui::GetFontSize() * 8.4f), ImGuiCond_Always);
        if (ImGui::Begin("##story_order", nullptr, kStoryCard)) {
            const int left = (std::max)(0, static_cast<int>(s.order_t - now));
            if (s.order == 1) {
                ImGui::Text("%s  %d:%02d", i18n::tr_lit("Tu comida viene en camino"), left / 60, left % 60);
            } else if (left > 0) {
                ImGui::Text("%s  %d:%02d", i18n::tr_lit("Tu viaje viene en camino"), left / 60, left % 60);
            } else {
                ImGui::Text("%s: %s", i18n::tr_lit("Llegó tu viaje"), s.to_name.c_str());
                const int a = story_ask.open ? 0 : story_buttons({i18n::tr_lit("Subir"), i18n::tr_lit("Cancelar")});
                if (a == 1 && coop_walk_active) {
                    // (the ride is not driven: the clock goes on by what it takes, and there they are)
                    const float tx = static_cast<float>(s.to_x - tile_ox), ty = static_cast<float>(s.to_y - tile_oy);
                    auto& st = panel.imgui_state();
                    st.sim_hour = std::fmod(st.sim_hour + std::hypot(tx - walk.x, ty - walk.y) * 1.3f / 8.f / 3600.f, 24.f);
                    walk.x = tx, walk.y = ty, walk.vz = 0.f;
                    walk.z = coop_ground(tx, ty, s.to_z + 2.5f);
                    camera.target_x = tx, camera.target_y = ty, camera.target_z = walk.z + 1.6f;
                    s.line_moved = s.line_at == 1;
                    story_note(std::string(i18n::tr_lit("Llegaste")) + ": " + s.to_name, 1);
                    s.order = 0;
                } else if (a == 2) {
                    s.order = 0;
                }
            }
        }
        ImGui::End();
    };
#include "mod_refuse.inc.cpp"
#include "mod_tow.inc.cpp"
    const auto story_dist_text = [](double m) {
        char b[32];
        if (m < 950.0) std::snprintf(b, sizeof(b), "%.0f m", std::round(m / 10.0) * 10.0);
        else std::snprintf(b, sizeof(b), "%.1f km", m / 1000.0);
        return std::string(b);
    };
    std::function<void(int)> story_phone_ask = [](int) {}; // the phone out at one of its apps (mod_phone, after it)
#include "mod_ride.inc.cpp"
#include "mod_transit.inc.cpp"
#include "mod_house.inc.cpp"
#include "mod_phone.inc.cpp"
    // Test hooks: FEDITOR_SHOT_PROP, the camera beside whoever has a wheelchair, a pram, a baby, a cane, 7 s each; FEDITOR_TEST_HIT,
    // somebody put in the way of the car once it goes over 15 km/h; FEDITOR_TEST_HIT_AI, in the way of a car of the traffic
    // (its value: how many metres before its front) once one within 60 m of the bus goes over FEDITOR_TEST_HIT_KMH
    auto story_tests = [&](double now) {
        static const bool s_props = std::getenv("FEDITOR_SHOT_PROP") != nullptr;
        static bool s_hit = std::getenv("FEDITOR_TEST_HIT") != nullptr;
        if (s_props && !bus_drive_active) {
            const int want = 1 + static_cast<int>(now / 7.0) % 4;
            const std::size_t all = (std::min)(static_cast<std::size_t>(people.n), people.all.size());
            for (std::size_t i = 0; i < all * 2; ++i) { // (nobody has one here: beside somebody, those about get theirs)
                const auto& q = people.all[i % all];
                if (i < all ? (q.prop & 15) != want : q.bus != UINT64_MAX) continue;
                camera.target_x = q.m[12], camera.target_y = q.m[13], camera.target_z = camera.ground_z = q.m[14] + 0.9f;
                camera.radius = 3.6f, camera.phi = 1.25f;
                camera.reset_mouse();
                static int s_said = 0;
                if (s_said != want) s_said = want, log::info("story: looking at prop " + std::to_string(q.prop) + " of " + std::to_string(want));
                break;
            }
        }
        if (s_hit && omsi_bus && omsi_bus->oo && std::fabs(story.v_was) > (std::getenv("FEDITOR_TEST_HIT_KMH") ? static_cast<float>(std::atof(std::getenv("FEDITOR_TEST_HIT_KMH"))) : 15.f) / 3.6f) {
            s_hit = false;
            // (its value from 3 on: how many metres ahead, too near to step aside; with the free camera, F4, it looks at the spot)
            const double ahead = std::atof(std::getenv("FEDITOR_TEST_HIT")) >= 3.0 ? std::atof(std::getenv("FEDITOR_TEST_HIT")) : 14.0;
            const double h = omsi_bus->heading_deg / 57.29578, x = omsi_bus->x + std::sin(h) * ahead, y = omsi_bus->y + std::cos(h) * ahead;
            if (bus_cam_mode == 4) {
                camera.target_x = static_cast<float>(x + std::sin(h) * 5.0), camera.target_y = static_cast<float>(y + std::cos(h) * 5.0);
                camera.target_z = camera.ground_z = omsi_bus->z + 0.8f;
                camera.radius = 15.f, camera.phi = 1.15f, camera.theta = static_cast<float>(-h);
                camera.reset_mouse();
            }
            story_fare(1, x, y, coop_ground(static_cast<float>(x), static_cast<float>(y), omsi_bus->z + 1.5f), omsi_bus->heading_deg + 90.0);
            log::info("story: somebody in the way");
        }
        static const char* s_hit_ai = std::getenv("FEDITOR_TEST_HIT_AI");
        // (the traffic is made anew where the bus is placed: once it runs again)
        static double s_bus_since = -1.0;
        if (s_hit_ai && omsi_bus && s_bus_since < 0.0) s_bus_since = now;
        if (s_hit_ai && omsi_bus && now > s_bus_since + 12.0) {
            const float least = (std::getenv("FEDITOR_TEST_HIT_KMH") ? static_cast<float>(std::atof(std::getenv("FEDITOR_TEST_HIT_KMH"))) : 15.f) / 3.6f;
            for (std::size_t k = 0; k + 7 < ai_boxes_snap.size(); k += 8) {
                const float* c = ai_boxes_snap.data() + k; // x y z, forward x y, half length, half width, speed
                if (c[7] < least || c[6] < 0.6f || c[6] > 1.1f || std::hypot(c[0] - omsi_bus->x, c[1] - omsi_bus->y) > 60.0) continue;
                const float ahead = c[5] + (std::max)(1.f, static_cast<float>(std::atof(s_hit_ai))), x = c[0] + c[3] * ahead, y = c[1] + c[4] * ahead;
                const float h = std::atan2(c[3], c[4]);
                if (bus_cam_mode == 4) {
                    camera.target_x = x + c[3] * 4.f, camera.target_y = y + c[4] * 4.f;
                    camera.target_z = camera.ground_z = c[2] + 0.8f;
                    camera.radius = 12.f, camera.phi = 1.15f, camera.theta = -h;
                    camera.reset_mouse();
                }
                story_fare(1, x, y, coop_ground(x, y, c[2] + 1.5f), h * 57.29578f + 90.0);
                log::info("story: somebody in the way of a car of the traffic at " + std::to_string(c[7] * 3.6f) + " km/h");
                s_hit_ai = nullptr;
                break;
            }
        }
    };
    double story_real = glfwGetTime(); // (of the frame before)
    auto story_frame = [&]() {
        play_shared.digits = false;
        story_tests(glfwGetTime());
        if (sim_paused) story_rest += (std::max)(0.0, glfwGetTime() - story_real);
        story_real = glfwGetTime();
        const double now = story_now();
        if (!story.loaded) story_load(), coop_walk_playing = [&] { return story.on || play_shared.on; };
        const float dt = story.last > 0.0 ? static_cast<float>((std::clamp)(now - story.last, 0.0, 0.25)) : 0.f;
        story.last = now;
        // (test: FEDITOR_STORY=<.ovh under the OMSI folder>, the story on with that vehicle rented and orders taken; every offer accepted)
        static const char* s_test = std::getenv("FEDITOR_STORY");
        if (s_test && !story.on) story.on = story.available = true, story.rented = s_test, story.next_offer = now + 5.0;
        if (s_test && story.job == StoryJob::Offer && now - story.t > 2.0) {
            story.job = StoryJob::Pickup, story.t = now, story.due = now + 600.0, story.person = false, story.late = 0.0, story.treat = 0.f, story.talk = 0;
            story_goal(story.ax, story.ay, story.az, story.a_name);
        }
        story_events(now);
        // (test: FEDITOR_STORY_FOOD, a meal ordered as soon as the driver is on foot)
        static bool s_food = std::getenv("FEDITOR_STORY_FOOD") != nullptr;
        if (s_food && coop_walk_active && story.on && !story.order) s_food = false, story.order = 1, story.order_person = false, story.hunger = 10.f, story.order_t = now + 18.0;
        if (static const char* s_say = std::getenv("FEDITOR_STORY_LOG"); s_say && std::atoi(s_say) > 0 && story_ask.open && !story_ask.pushing && now - story_ask.t > 4.0) story_answer(std::atoi(s_say));
        ways_tick(glfwGetTime());
        story_tick(now, dt);
        refuse_tick(now, dt);
        tow_tick(now, dt);
        house_tick(now, dt);
        story_days_tick(dt);
        transit_tick(now);
        ride_tick(now);
        service_lamps_tick(glfwGetTime());
        story_apply(now);
        if (play_shared.photo) return;
        story_draw_ask();
        story_draw(now);
        story_draw_order(now);
        refuse_draw(now);
        tow_draw(now);
        ride_draw(now);
        transit_draw(now);
        house_draw();
        story_draw_places(now);
        story_phone(now);
        story_window(now);
        story_draw_notes(now);
    };
