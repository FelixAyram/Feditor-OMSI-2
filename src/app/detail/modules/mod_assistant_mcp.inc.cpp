    // ---------------------------------------------------------------------------------------------------------------
    // The Assistant for an AI of the person's own (omsi/mcp.hpp): what each tool reads of the map and changes in it. A change
    // is a plan of the Assistant like any other - counted, marked on the map, with its one Ctrl+Z - and waits for the same
    // "Aplicar", unless the person has let it go ahead on its own. Also the model asked when the word lists do not understand.
    //   Everything here runs in the editor's thread, one request at a time; the long ones go on over several frames.
    // ---------------------------------------------------------------------------------------------------------------
    namespace mcp = omsi::mcp;
    struct ConnectedAi {
        mcp::Settings set = mcp::load_settings();
        std::string problem, exe;
        // the request in hand
        std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now(); // of its present step
        std::vector<std::string> lines;                                                 // what its plan said
        std::filesystem::path shot;
        int quiet = 0; // frames without anything loading
        // of the tools of mod_mcp_more
        bool mine = false;    // the request is one of its own
        bool ready = false;   // what it needed is there: to be planned and asked for like the rest
        bool outside = false; // it does not touch the open map
        std::string failed;   // what it did once allowed went wrong
        mcp::Json told = mcp::Json::make_object(); // and what there is to tell of it
        // the files there are, as the tools take them and in small letters: objects, streets, vehicles
        struct Files {
            std::vector<std::pair<std::string, std::string>> v;
            std::chrono::steady_clock::time_point at{};
        } files[3];
        struct Walk { // through the folders of the vehicles, on a worker
            std::atomic<bool> done{false};
            std::vector<std::filesystem::path> v;
        };
        std::shared_ptr<Walk> walk;
        // the vehicle it has asked for, until it is on its way
        struct Riding {
            bool on = false;
            AssistantState::Ride r;
            int step = 0; // 0 it is being loaded, 1 on the ground, 2 to the first stop, 3 it sets off
            double since = 0.0, tried = 0.0;
            std::string why; // it did not work
        } riding;
        std::string rides; // the vehicle that it, and not the person, put there
        bool alone = false; // the request in hand may change things without asking
        bool lent = false;  // listening for the link or a pasted plan (omsi/ai_link.hpp), though the box is off
        ~ConnectedAi() { mcp::attend(false); } // (the map is being closed: whoever waits is told)
    } ia_;
    enum IaStep { ia_new, ia_person, ia_doing, ia_picture, ia_looking, ia_riding };
    {
        wchar_t me[1024]{};
        GetModuleFileNameW(nullptr, me, static_cast<DWORD>(std::size(me) - 1));
        ia_.exe = omsi::wide_to_utf8(me);
    }
    // The tools of mod_mcp_more, which comes later (ia_.mine: it is one of its own).
    std::function<std::optional<mcp::Answer>(mcp::Job&)> ia_more;
    std::function<std::string(const std::string&, const mcp::Json&)> ia_more_plan;
    std::function<void()> ia_more_tick = [] {}, ia_more_left = [] {}; // every frame; whoever asked is gone
    auto ia_switch = [&]() { // as the boxes say
        ia_.problem.clear();
        ia_.lent = !ia_.set.on && omsi::ai_link::busy();
        if (std::string why; (ia_.set.on || ia_.lent) && !mcp::start(ia_.set, why)) {
            ia_.set.on = ia_.lent = false;
            ia_.problem = std::string(omsi::ui::i18n::tr_lit("No se pudo abrir la conexión: los puertos están ocupados")) + " (" + why + ")";
        }
        if (!ia_.set.on && !ia_.lent) mcp::stop();
        mcp::attend(ia_.set.on || ia_.lent);
    };
    if (ia_.set.on || omsi::ai_link::busy()) {
        const int port = ia_.set.port;
        ia_switch();
        if (ia_.set.on && ia_.set.port != port) mcp::save_settings(ia_.set);
    }

    // ---- what it is told ----
    const auto ia_num = [](double v) { return mcp::Json::make_number(std::round(v * 100.0) / 100.0); };
    const auto ia_str = [](std::string s) { return mcp::Json::make_string(std::move(s)); };
    const auto ia_yes = [](bool b) { return mcp::Json::make_bool(b); };
    const auto ia_not = [](std::string why) { return mcp::Answer{false, std::move(why), {}}; };
    const auto ia_says = [](const mcp::Json& j) { return mcp::Answer{true, bng::json_write_compact(j), {}}; };
    const auto ia_xyz = [&](double x, double y, double z) {
        auto v = mcp::Json::make_array();
        v.push_back(ia_num(x)), v.push_back(ia_num(y)), v.push_back(ia_num(z));
        return v;
    };
    const auto ia_ids = [&](const std::vector<std::int32_t>& ids) {
        auto v = mcp::Json::make_array();
        for (const auto id : ids) v.push_back(mcp::Json::make_number(id));
        return v;
    };
    // "Sceneryobjects\...\x.sco"; of what is not under OMSI, its name alone (nobody else needs to know this PC's folders)
    auto ia_file = [&](const std::filesystem::path& p) -> std::string {
        auto a = p.native(), root = as_root().native();
        for (auto* s : {&a, &root}) std::replace(s->begin(), s->end(), L'/', L'\\');
        while (!root.empty() && root.back() == L'\\') root.pop_back();
        if (!root.empty() && a.size() > root.size() + 1 && a[root.size()] == L'\\' && _wcsnicmp(a.c_str(), root.c_str(), root.size()) == 0) return omsi::wide_to_utf8(a.substr(root.size() + 1));
        return p.is_relative() ? omsi::wide_to_utf8(a) : omsi::wide_to_utf8(p.filename().native());
    };
    enum class IaFile { object, street, vehicle };
    auto ia_path = [&](const std::string& text, IaFile what) -> std::filesystem::path { // "": not one of OMSI's
        static constexpr const wchar_t* kWhere[] = {L"Sceneryobjects", L"Splines", L"Vehicles"};
        static constexpr const wchar_t* kEnds[] = {L".sco", L".sli", L".bus"};
        const auto p = std::filesystem::path(omsi::utf8_to_wide(text)).lexically_normal();
        if (p.empty() || p.has_root_path() || p.native().find(L':') != std::wstring::npos) return {};
        for (const auto& part : p)
            if (part == L"..") return {};
        if (_wcsicmp(p.begin()->c_str(), kWhere[static_cast<int>(what)]) != 0 || _wcsicmp(p.extension().c_str(), kEnds[static_cast<int>(what)]) != 0) return {};
        std::error_code ec;
        auto full = as_root() / p;
        full.make_preferred();
        return std::filesystem::is_regular_file(full, ec) ? full : std::filesystem::path{};
    };
    const auto ia_kind = [&](const map::MapObjectInst& o) -> const char* {
        if (as_is_stop(o)) return "stop";
        static constexpr std::pair<asst::Thing, const char*> kNames[] = {{asst::Thing::tree, "tree"}, {asst::Thing::lamp, "lamp"}, {asst::Thing::house, "house"}, {asst::Thing::bench, "bench"}, {asst::Thing::bin, "bin"}};
        for (const auto& [t, n] : kNames)
            if (as_is(o, t)) return n;
        return nullptr;
    };
    const auto ia_thing = [](const std::string& s) {
        return s == "tree" ? asst::Thing::tree : s == "lamp" ? asst::Thing::lamp : s == "house" ? asst::Thing::house : s == "bench" ? asst::Thing::bench : s == "bin" ? asst::Thing::bin : asst::Thing::chosen;
    };
    auto ia_hangs = [&](std::int32_t id) { // on a street or on another object: its place is the other's
        return spline_attach_obj_to_entry.count(id) != 0 || std::any_of(edit_attachments.begin(), edit_attachments.end(), [&](const auto& a) { return a.child_id == id; });
    };
    auto ia_of_a_run = [&](std::int32_t id) { // one of many along a street that the map keeps as one
        const auto it = spline_attach_obj_to_entry.find(id);
        return it != spline_attach_obj_to_entry.end() && it->second < edit_spline_attachments.size() && edit_spline_attachments[it->second].att.is_repeater;
    };
    auto ia_loaded = [&](float x, float y) { return find_tile_mut_xy(x, y) != nullptr; };
    constexpr const char* kIaFar = " is outside the part of the map that is loaded: call look_at there first.";
    const auto ia_point = [](const mcp::Json& a) { return std::array<float, 2>{a.get("x").as_float(), a.get("y").as_float()}; };
    auto ia_around = [&](const mcp::Json& a) { return a.find("x") && a.find("y") ? ia_point(a) : std::array<float, 2>{camera.target_x, camera.target_y}; };

    static constexpr const char* kIaWeather[] = {"clear", "cloudy", "rain", "snow", "fog", "storm"}; // (by weather_id)
    auto ia_status = [&]() {
        auto j = mcp::Json::make_object();
        j.set("map", ia_str(cfg.global.friendly_name));
        auto v = mcp::Json::make_object();
        v.set("at", ia_xyz(camera.target_x, camera.target_y, camera.target_z));
        v.set("distance", ia_num(camera.radius));
        v.set("heading", ia_num(std::fmod(std::atan2(-std::cos(camera.theta), -std::sin(camera.theta)) * 57.2957795 + 360.0, 360.0)));
        v.set("tilt", ia_num(camera.phi * 57.2957795));
        j.set("view", std::move(v));
        auto l = mcp::Json::make_object();
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (const auto& t : world.tiles()) {
            const auto [x, y] = tile_rel(t.grid_x, t.grid_y);
            x0 = (std::min)(x0, x), x1 = (std::max)(x1, x + 300.f), y0 = (std::min)(y0, y), y1 = (std::max)(y1, y + 300.f);
        }
        l.set("tiles", mcp::Json::make_number(static_cast<double>(world.tiles().size())));
        if (x1 > x0) l.set("from", ia_xyz(x0, y0, 0.0)), l.set("to", ia_xyz(x1, y1, 0.0));
        l.set("objects", mcp::Json::make_number(static_cast<double>(edit_objects.size())));
        l.set("streets", mcp::Json::make_number(static_cast<double>(edit_splines.size())));
        l.set("still_loading", ia_yes(sa_pause_lists || stream_busy()));
        j.set("loaded", std::move(l));
        std::vector<std::int32_t> ob = group_sel_obj_ids, sp = group_sel_spl_ids;
        if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size())
            if (const auto id = edit_objects[static_cast<std::size_t>(selected_object)].id; std::find(ob.begin(), ob.end(), id) == ob.end()) ob.push_back(id);
        if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
            if (const auto id = edit_splines[static_cast<std::size_t>(selected_spline)].id; std::find(sp.begin(), sp.end(), id) == sp.end()) sp.push_back(id);
        if (ob.size() > 300) ob.resize(300);
        if (sp.size() > 300) sp.resize(300);
        j.set("chosen_objects", ia_ids(ob)), j.set("chosen_streets", ia_ids(sp));
        j.set("steps_to_undo", mcp::Json::make_number(static_cast<double>(undo_stack.size())));
        j.set("steps_to_redo", mcp::Json::make_number(static_cast<double>(redo_stack.size())));
        j.set("unsaved_changes", ia_yes(!dirty_tile_keys.empty()));
        j.set("only_to_look_at", ia_yes(view_only));
        j.set("person_is_driving", ia_yes((bus_drive_active && !autopilot.on) || coop_walk_active));
        {
            const auto& ui = panel.imgui_state();
            auto c = mcp::Json::make_object();
            c.set("hour", ia_num(ui.sim_hour)), c.set("clock_runs", ia_yes(ui.time_running));
            c.set("month", mcp::Json::make_number(ui.sim_month)), c.set("day", mcp::Json::make_number(ui.sim_day));
            c.set("weather", ia_str(kIaWeather[(std::clamp)(ui.weather_id, 0, 5)]));
            c.set("traffic", ia_yes(ui.ai_traffic_on)), c.set("cars", mcp::Json::make_number(ui.ai_traffic_cars));
            j.set("scene", std::move(c));
        }
        if (pending_bus_spawn) j.set("vehicle", ia_str("loading"));
        else if (omsi_bus) {
            auto c = mcp::Json::make_object();
            OoStatus now{};
            if (omsi_bus->oo) oo_status(omsi_bus->oo, &now);
            c.set("file", ia_str(ia_file(omsi::is_valid_utf8(omsi_bus->bus_file) ? std::filesystem::path(omsi::utf8_to_wide(omsi_bus->bus_file)) : omsi::text_path(omsi_bus->bus_file))));
            c.set("at", ia_xyz(omsi_bus->x, omsi_bus->y, omsi_bus->z)), c.set("heading", ia_num(omsi_bus->heading_deg));
            c.set("km_h", ia_num(now.speed_kmh));
            c.set("being_driven", ia_yes(bus_drive_active)), c.set("drives_itself", ia_yes(autopilot.on)), c.set("paused", ia_yes(sim_paused));
            c.set("people_in_it", mcp::Json::make_number(bus_riders));
            if (const auto d = omsi::duty::current(); d.active) {
                c.set("line", ia_str(d.line)), c.set("to", ia_str(d.destination)), c.set("seconds_late", ia_num(d.delay_s));
                c.set("stops", mcp::Json::make_number(static_cast<double>(d.stops.size())));
                if (d.next_stop >= 0 && static_cast<std::size_t>(d.next_stop) < d.stops.size()) c.set("next_stop", ia_str(d.stops[static_cast<std::size_t>(d.next_stop)].name)), c.set("next_stop_number", mcp::Json::make_number(d.next_stop + 1));
            }
            j.set("vehicle", std::move(c));
        }
        if (!ia_.riding.why.empty()) j.set("vehicle_problem", ia_str(ia_.riding.why));
        j.set("changes_without_asking", ia_yes(ia_.alone));
        if (as_.foreign) {
            auto w = mcp::Json::make_array();
            for (const auto& s : as_.lines) w.push_back(ia_str(s));
            j.set("waiting_for_the_person", std::move(w));
        }
        return ia_says(j);
    };
    auto ia_streets = [&](const mcp::Json& a) {
        const auto c = ia_around(a);
        const float reach = a.find("radius") ? a.get("radius").as_float() : 150.f;
        const auto most = static_cast<std::size_t>(a.get("limit").as_int(50));
        std::vector<std::pair<float, const map::SplineInst*>> v;
        for (const auto& s : edit_splines) {
            if (std::fabs(s.position.x - c[0]) > s.length + reach || std::fabs(s.position.y - c[1]) > s.length + reach) continue;
            const auto e = spline::evaluate_spline(s, (std::clamp)(street_along(s, c[0], c[1]), 0.f, static_cast<float>(s.length)));
            if (const float d = std::hypot(e.x - c[0], e.y - c[1]); d <= reach) v.push_back({d, &s});
        }
        std::sort(v.begin(), v.end());
        auto all = mcp::Json::make_array();
        for (std::size_t i = 0; i < v.size() && i < most; ++i) {
            const auto& s = *v[i].second;
            const auto p = spline::evaluate_spline(s, 0.f), q = spline::evaluate_spline(s, s.length);
            auto j = mcp::Json::make_object();
            j.set("id", mcp::Json::make_number(s.id));
            j.set("file", ia_str(ia_file(s.sli_path)));
            j.set("from", ia_xyz(p.x, p.y, p.z)), j.set("to", ia_xyz(q.x, q.y, q.z));
            j.set("length", ia_num(s.length));
            if (s.radius != 0.f) j.set("curve_radius", ia_num(s.radius));
            if (const auto w = asst::way_of(s)) {
                using K = asst::Way::Kind;
                j.set("for", ia_str(w->kind == K::rail ? "trains" : w->kind == K::foot ? "people" : "cars"));
                j.set("width", ia_num(w->r - w->l)), j.set("width_with_sidewalks", ia_num(w->er - w->el));
            }
            if (const auto def = spline::load_sli_shared(s.sli_path); def && lc_has_cars(s)) {
                bool with = false, against = false;
                for (const auto& k : def->paths)
                    if (k.typ == 0) with = with || k.direction != 1, against = against || k.direction != 0;
                j.set("one_way", ia_yes(with != against));
            }
            j.set("distance", ia_num(v[i].first));
            all.push_back(std::move(j));
        }
        auto r = mcp::Json::make_object();
        r.set("found", mcp::Json::make_number(static_cast<double>(v.size())));
        r.set("streets", std::move(all));
        return ia_says(r);
    };
    auto ia_objects = [&](const mcp::Json& a) {
        const auto c = ia_around(a);
        const float reach = a.find("radius") ? a.get("radius").as_float() : 150.f;
        const auto most = static_cast<std::size_t>(a.get("limit").as_int(50));
        const auto kind = a.get("kind").as_string(), name = asst::fold(a.get("name").as_string());
        std::vector<std::pair<float, const map::MapObjectInst*>> v;
        for (const auto& o : edit_objects) {
            const float d = std::hypot(o.position.x - c[0], o.position.y - c[1]);
            if (d > reach || (kind == "stop" ? !as_is_stop(o) : !kind.empty() && !as_is(o, ia_thing(kind)))) continue;
            if (!name.empty() && asst::fold(ia_file(o.sco_path)).find(name) == std::string::npos && (o.strings.empty() || !as_is_stop(o) || asst::fold(o.strings[0]).find(name) == std::string::npos)) continue;
            v.push_back({d, &o});
        }
        std::sort(v.begin(), v.end());
        auto all = mcp::Json::make_array();
        for (std::size_t i = 0; i < v.size() && i < most; ++i) {
            const auto& o = *v[i].second;
            auto j = mcp::Json::make_object();
            j.set("id", mcp::Json::make_number(o.id));
            j.set("file", ia_str(ia_file(o.sco_path)));
            if (const char* k = ia_kind(o)) j.set("kind", ia_str(k));
            if (as_is_stop(o) && !o.strings.empty() && !o.strings[0].empty()) j.set("name", ia_str(o.strings[0]));
            j.set("at", ia_xyz(o.position.x, o.position.y, st_height(o)));
            j.set("turn", ia_num(o.rotation_deg.x));
            if (ia_hangs(o.id)) j.set("attached", ia_yes(true));
            j.set("distance", ia_num(v[i].first));
            all.push_back(std::move(j));
        }
        auto r = mcp::Json::make_object();
        r.set("found", mcp::Json::make_number(static_cast<double>(v.size())));
        r.set("objects", std::move(all));
        return ia_says(r);
    };
    auto ia_waited = [&]() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - ia_.since).count(); };
    auto ia_search = [&](const mcp::Json& a) -> std::optional<mcp::Answer> {
        const bool street = a.get("what").as_string() == "street", vehicle = a.get("what").as_string() == "vehicle";
        auto& f = ia_.files[vehicle ? 2 : street ? 1 : 0];
        if (f.v.empty() || std::chrono::steady_clock::now() - f.at > std::chrono::minutes(5)) {
            const auto root = as_root() / (street ? "Splines" : "Sceneryobjects");
            std::vector<std::filesystem::path> v;
            if (vehicle) {
                if (!ia_.walk) {
                    ia_.walk = std::make_shared<ConnectedAi::Walk>();
                    omsi::JobSystem::global().submit([w = ia_.walk, in = as_root() / "Vehicles"] {
                        namespace fs = std::filesystem;
                        try {
                            std::error_code ec, ec2;
                            for (fs::directory_iterator d(in, ec), end; !ec && d != end; d.increment(ec)) {
                                if (!d->is_directory(ec2)) continue;
                                for (fs::directory_iterator q(d->path(), ec2), last; !ec2 && q != last; q.increment(ec2))
                                    if (_wcsicmp(q->path().extension().c_str(), L".bus") == 0) w->v.push_back(q->path());
                            }
                        } catch (...) {
                        }
                        w->done.store(true, std::memory_order_release);
                    }, omsi::JobSystem::Priority::Low);
                }
                if (!ia_.walk->done.load(std::memory_order_acquire)) return ia_waited() < 30.0 ? std::optional<mcp::Answer>{} : ia_not("Feditor is still reading the folders of the vehicles. Try again in a minute.");
                v = std::move(ia_.walk->v), ia_.walk = nullptr;
            } else if (!omsi::ui::asset_search::files_under(root, street, 200000, v)) { // (its folders are still being read)
                if (!omsi::ui::asset_search::status(root).scanning) {
                    bool later = false;
                    (void)omsi::ui::asset_search::query({root, root, {}, street}, later);
                }
                if (ia_waited() < 30.0) return std::nullopt;
                return ia_not("Feditor is still reading OMSI's folders for the first time. Try again in a minute.");
            }
            f.v.clear(), f.v.reserve(v.size());
            for (const auto& p : v) {
                auto n = ia_file(p);
                auto low = asst::fold(n);
                f.v.emplace_back(std::move(n), std::move(low));
            }
            f.at = std::chrono::steady_clock::now();
        }
        std::vector<std::string> words;
        std::istringstream in(asst::fold(a.get("text").as_string()));
        for (std::string w; in >> w;) words.push_back(std::move(w));
        if (words.empty()) return ia_not("Say what to look for.");
        std::vector<std::pair<int, const std::string*>> v; // (those with the words in the name itself first)
        for (const auto& [n, low] : f.v) {
            const auto cut = low.find_last_of('\\');
            int off = 0;
            bool all = true;
            for (const auto& w : words) {
                const auto at = low.rfind(w);
                all = all && at != std::string::npos;
                off += cut != std::string::npos && at != std::string::npos && at < cut ? 1 : 0;
            }
            if (all) v.push_back({off, &n});
        }
        std::stable_sort(v.begin(), v.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
        auto all = mcp::Json::make_array();
        for (std::size_t i = 0; i < v.size() && i < static_cast<std::size_t>(a.get("limit").as_int(40)); ++i) all.push_back(ia_str(*v[i].second));
        auto r = mcp::Json::make_object();
        r.set("found", mcp::Json::make_number(static_cast<double>(v.size())));
        r.set("files", std::move(all));
        return ia_says(r);
    };
    auto ia_select = [&](const mcp::Json& a) {
        std::vector<int> ob, sp;
        int lost = 0;
        for (const auto& q : a.get("objects").items()) {
            const auto it = std::find_if(edit_objects.begin(), edit_objects.end(), [&](const auto& o) { return o.id == q.as_int(); });
            if (it == edit_objects.end()) ++lost;
            else ob.push_back(static_cast<int>(it - edit_objects.begin()));
        }
        for (const auto& q : a.get("streets").items()) {
            const auto it = std::find_if(edit_splines.begin(), edit_splines.end(), [&](const auto& s) { return s.id == q.as_int(); });
            if (it == edit_splines.end()) ++lost;
            else sp.push_back(static_cast<int>(it - edit_splines.begin()));
        }
        group_sel_obj.clear(), group_sel_obj_ids.clear(), group_sel_spl.clear(), group_sel_spl_ids.clear();
        selected_object = selected_spline = -1;
        if (ob.size() + sp.size() == 1) {
            if (ob.empty()) selected_spline = sp[0];
            else selected_object = ob[0];
        } else {
            for (const int i : ob) group_sel_obj.push_back(i), group_sel_obj_ids.push_back(edit_objects[static_cast<std::size_t>(i)].id);
            for (const int i : sp) group_sel_spl.push_back(i), group_sel_spl_ids.push_back(edit_splines[static_cast<std::size_t>(i)].id);
        }
        return mcp::Answer{true, "Chosen: " + std::to_string(ob.size()) + " objects and " + std::to_string(sp.size()) + " streets." + (lost ? " " + std::to_string(lost) + " of those numbers are not loaded." : ""), {}};
    };
    auto ia_look = [&](const mcp::Json& a) -> std::string { // "": on its way
        if (bus_drive_active || coop_walk_active) return "The view goes with the vehicle being driven, or with the person on foot. control_vehicle with leave goes back to editing.";
        const float away = a.find("distance") ? a.get("distance").as_float() : 0.f;
        if (const auto& name = a.get("place").as_string(); !name.empty()) {
            asst::Order q;
            q.act = asst::Act::go, q.text = name;
            if (!asst::limit(q)) return "Say the name of the place.";
            if (auto why = as_go(q.text); !why.empty()) return why;
        } else if (a.find("object")) {
            const auto* o = find_edit_obj_mut(a.get("object").as_int());
            if (!o) return "That object is not loaded.";
            as_look(o->position.x, o->position.y, st_height(*o), away > 0.f ? away : 60.f);
        } else if (a.find("street")) {
            const auto* s = st_find(a.get("street").as_int());
            if (!s) return "That street is not loaded.";
            const auto e = spline::evaluate_spline(*s, s->length * 0.5f);
            as_look(e.x, e.y, e.z, away > 0.f ? away : (std::clamp)(static_cast<float>(s->length), 40.f, 300.f));
        } else if (a.find("x") && a.find("y")) {
            const auto p = ia_point(a);
            as_look(p[0], p[1], ia_loaded(p[0], p[1]) ? sample_terrain_editor_xy(p[0], p[1]) : camera.target_z, away > 0.f ? away : camera.radius);
        } else if (!a.find("distance") && !a.find("heading") && !a.find("tilt")) {
            return "Say where: place, object, street, or x and y.";
        }
        if (away > 0.f) camera.radius = away;
        if (a.find("heading")) {
            const float h = a.get("heading").as_float() * 0.0174532925f;
            camera.theta = std::atan2(-std::cos(h), -std::sin(h));
        }
        if (a.find("tilt")) camera.phi = (std::clamp)(a.get("tilt").as_float() * 0.0174532925f, 0.1f, 1.5f);
        camera_track_last = {camera.target_x, camera.target_y, camera.target_z, camera.radius};
        return {};
    };

    // ---- what it asks to change: into the plan; what they return is why not ("": done) ----
    auto ia_missing = [&](const mcp::Json& ids, bool street) -> std::string {
        for (const auto& q : ids.items())
            if (street ? st_find(q.as_int()) == nullptr : find_edit_obj_mut(q.as_int()) == nullptr) return std::string(street ? "Street " : "Object ") + std::to_string(q.as_int()) + " is not loaded.";
        return {};
    };
    auto ia_plan_words = [&](const std::string& request) -> std::string {
        const auto r = asst::read(request);
        if (r.orders.empty())
            return r.why == asst::Why::negated ? "That says what not to do." : r.why == asst::Why::stops ? "The assistant does not delete stops by kind: give their numbers to delete." : "The assistant did not understand that. Use the other tools: they say exactly what to do.";
        const auto alone = [](asst::Act a) { return a == asst::Act::help || a == asst::Act::go || a == asst::Act::line || a == asst::Act::undo || a == asst::Act::one_way || a == asst::Act::both_ways || a == asst::Act::bump; };
        if (r.orders.size() > 1 && std::any_of(r.orders.begin(), r.orders.end(), [&](const auto& q) { return alone(q.act); })) return "Ask for those one at a time.";
        switch (r.orders.front().act) {
        case asst::Act::help: return "There is a tool for each thing it can do.";
        case asst::Act::go: return "Use look_at for that.";
        case asst::Act::line: return "Use open_line_generator for that.";
        case asst::Act::undo: return "Use undo for that.";
        default: return as_plan(r.orders);
        }
    };
    auto ia_plan_put = [&](const std::string& tool, const mcp::Json& a) -> std::string { // the ones the Assistant has too
        asst::Order q;
        q.every = a.get("every").as_float(), q.around = a.get("radius").as_float(), q.many = a.get("most").as_int();
        if (tool == "place_along_street" || tool == "fill_block") {
            q.act = tool == "fill_block" ? asst::Act::fill : asst::Act::row;
            q.where = tool == "fill_block" ? asst::Where::block : asst::Where::street;
            q.thing = ia_thing(a.get("thing").as_string());
            const auto& side = a.get("side").as_string();
            q.side = side == "left" ? asst::Side::left : side == "right" ? asst::Side::right : side == "alternate" ? asst::Side::turns : side == "both" ? asst::Side::both : asst::Side::unsaid;
            if (const auto& f = a.get("file").as_string(); !f.empty()) {
                as_.file = ia_path(f, IaFile::object);
                if (as_.file.empty()) return "There is no such object file: take one from search_catalogue.";
            } else if (q.thing == asst::Thing::chosen) {
                return "For \"file\", say which file.";
            }
            if (auto why = ia_missing(a.get("streets"), true); !why.empty()) return why;
            for (const auto& s : a.get("streets").items()) as_.only_streets.push_back(s.as_int());
        } else {
            q.act = tool == "add_bus_stop" ? asst::Act::stop : asst::Act::bump;
            q.text = a.get("name").as_string(), q.shelter = a.get("shelter").as_bool();
        }
        if (a.find("x") && a.find("y")) {
            as_.at = ia_point(a);
            if (!ia_loaded((*as_.at)[0], (*as_.at)[1])) return std::string("That point") + kIaFar;
        }
        return as_plan({q});
    };
    auto ia_plan_objects = [&](const mcp::Json& a) -> std::string {
        using omsi::ui::i18n::tr_lit;
        for (const auto& q : a.get("objects").items()) {
            const auto p = ia_point(q);
            const auto f = ia_path(q.get("file").as_string(), IaFile::object);
            if (f.empty()) return "There is no such object file: \"" + q.get("file").as_string().substr(0, 260) + "\". Take it from search_catalogue.";
            if (!ia_loaded(p[0], p[1])) return "An object" + std::string(kIaFar);
            if (!as_add(f, p[0], p[1], q.find("height") ? std::optional<float>(q.get("height").as_float()) : std::nullopt, q.get("turn").as_float())) return "This object file cannot be read: \"" + q.get("file").as_string().substr(0, 260) + "\".";
        }
        as_count_line(tr_lit("Poner"), tr_lit("objetos"), as_.put.size());
        as_models_line(0);
        return {};
    };
    auto ia_plan_change = [&](const mcp::Json& a) -> std::string {
        using omsi::ui::i18n::tr_lit;
        std::unordered_set<std::int32_t> seen;
        for (const auto& q : a.get("objects").items()) {
            const auto* o = find_edit_obj_mut(q.get("id").as_int());
            const auto who = "Object " + std::to_string(q.get("id").as_int());
            if (!o) return who + " is not loaded.";
            if (!seen.insert(o->id).second) return who + " is there twice.";
            if (ia_hangs(o->id)) return who + " hangs on a street or on another object: it goes where that one goes.";
            auto m = *o;
            if (q.find("x")) m.position.x = q.get("x").as_float();
            if (q.find("y")) m.position.y = q.get("y").as_float();
            if (!ia_loaded(m.position.x, m.position.y)) return who + ": that place" + kIaFar;
            if (q.find("turn")) m.rotation_deg.x = std::fmod(q.get("turn").as_float() + 720.f, 360.f);
            const auto* was = sco::load_sco(o->sco_path);
            const auto* now = was;
            if (const auto& f = q.get("file").as_string(); !f.empty()) {
                m.sco_path = ia_path(f, IaFile::object);
                now = m.sco_path.empty() ? nullptr : sco::load_sco(m.sco_path);
                if (!now) return "There is no such object file: \"" + f.substr(0, 260) + "\". Take it from search_catalogue.";
                if (as_is_stop(*o) != as_is_stop(m)) return who + ": a stop can only be swapped for another stop (timetables use it).";
                if (!as_is_stop(*o)) m.strings.clear(), m.string_line_count = 0, m.path_rules.clear();
                m.tree_texture.clear();
                fill_sco_map_extras(m);
            }
            // (over the ground as it was, unless a height is given; some files count theirs from 0 and not from the ground)
            const float over = st_height(*o) - sample_terrain_editor_xy(o->position.x, o->position.y);
            const float z = q.find("height") ? q.get("height").as_float() : sample_terrain_editor_xy(m.position.x, m.position.y) + over;
            m.position.z = z - terrain_add(now && sco::skip_terrain_add(*now), m.position.x, m.position.y);
            as_.moves.push_back(std::move(m));
        }
        as_count_line(tr_lit("Mover o cambiar"), tr_lit("objetos"), as_.moves.size());
        return {};
    };
    auto ia_plan_delete = [&](const mcp::Json& a, bool& stops) -> std::string {
        using omsi::ui::i18n::tr_lit;
        if (auto why = ia_missing(a.get("objects"), false); !why.empty()) return why;
        if (auto why = ia_missing(a.get("streets"), true); !why.empty()) return why;
        std::size_t n_stops = 0;
        std::unordered_set<std::int32_t> seen;
        for (const auto& q : a.get("objects").items()) {
            if (!seen.insert(q.as_int()).second) continue;
            if (ia_of_a_run(q.as_int())) return "Object " + std::to_string(q.as_int()) + " is one of a run along a street that the map keeps as one: the person can take it away from the street's panel.";
            if (as_is_stop(*find_edit_obj_mut(q.as_int()))) ++n_stops;
            as_.gone.push_back(q.as_int());
        }
        seen.clear();
        for (const auto& q : a.get("streets").items())
            if (seen.insert(q.as_int()).second) as_.streets_gone.push_back(q.as_int());
        if (as_.gone.size() > n_stops) as_count_line(tr_lit("Borrar"), tr_lit("objetos"), as_.gone.size() - n_stops);
        if (n_stops) as_count_line(tr_lit("Borrar"), tr_lit("paradas (los horarios las usan)"), n_stops);
        if (!as_.streets_gone.empty()) as_count_line(tr_lit("Borrar"), tr_lit("tramos de calle, con lo que tienen enganchado"), as_.streets_gone.size());
        // (stops, or a street with one hanging from it, are always the person's to say)
        stops = n_stops > 0 || std::any_of(edit_spline_attachments.begin(), edit_spline_attachments.end(), [&](const auto& e) { return seen.count(e.parent_spline_id) && as_is_stop(map::MapObjectInst{0, e.att.sco_path}); });
        return {};
    };
    auto ia_plan_street = [&](const mcp::Json& a) -> std::string {
        using omsi::ui::i18n::tr_lit;
        AssistantState::Draw d;
        float len = 0.f;
        for (const auto& q : a.get("points").items()) {
            const auto p = ia_point(q);
            if (!ia_loaded(p[0], p[1])) return "A point" + std::string(kIaFar);
            if (!d.at.empty()) {
                const float l = std::hypot(p[0] - d.at.back()[0], p[1] - d.at.back()[1]);
                if (l < 2.f) return "Two points are less than 2 m apart.";
                len += l;
            }
            d.at.push_back(p);
        }
        if (len > 5000.f) return "That is more than 5 km: draw it in parts.";
        if (const auto& f = a.get("file").as_string(); !f.empty()) {
            d.sli = ia_path(f, IaFile::street);
            if (d.sli.empty()) return "There is no such street file: take one from search_catalogue with what = street.";
        } else {
            StreetTools::Spot at;
            const auto* s = st_street_at(d.at[0][0], d.at[0][1], 500.f, at) ? st_find(at.id) : nullptr;
            if (!s) return "There is no street near to take the type from: give a file from search_catalogue with what = street.";
            d.sli = s->sli_path;
        }
        // (the same way it will be laid, to know now whether it can be)
        const int kind = st.draw_kind;
        st.only_sli = d.sli, st.draw_kind = d.at.size() == 2 ? 0 : 2;
        std::vector<StreetTools::Pt> pts;
        for (const auto& p : d.at) pts.push_back(st_draw_at(p[0], p[1], sample_terrain_editor_xy(p[0], p[1])));
        const auto pieces = st_draw_pieces(pts);
        st.only_sli.clear(), st.draw_kind = kind;
        if (pieces.empty()) return tr_lit("Esos puntos no dan una calle: probá con esquinas más abiertas.");
        char b[160];
        std::snprintf(b, sizeof b, tr_lit("Calle nueva de %.0f m"), static_cast<double>(len));
        as_.lines.push_back(b);
        as_.lines.push_back(omsi::path_utf8(d.sli.filename()));
        as_.draw = std::move(d);
        return {};
    };
    auto ia_line_of = [&](const mcp::Json& a, float radius, std::vector<std::array<float, 2>>& line) -> std::string {
        float len = 0.f;
        for (const auto& q : a.get("points").items()) {
            const auto p = ia_point(q);
            if (!ia_loaded(p[0], p[1])) return "A point" + std::string(kIaFar);
            if (!line.empty()) len += std::hypot(p[0] - line.back()[0], p[1] - line.back()[1]);
            line.push_back(p);
        }
        if (len > 2000.f || len > 150.f * radius) return "That line is too long for that radius: do it in parts.";
        return {};
    };
    auto ia_plan_ground = [&](const mcp::Json& a) -> std::string {
        using omsi::ui::i18n::tr_lit;
        using K = asst::GroundShape::Kind;
        asst::GroundShape g;
        const auto& how = a.get("how").as_string();
        g.kind = how == "raise" ? K::raise : how == "lower" ? K::lower : how == "level" ? K::level : K::smooth;
        g.radius = a.get("radius").as_float();
        if (auto why = ia_line_of(a, g.radius, g.at); !why.empty()) return why;
        g.metres = a.find("metres") ? a.get("metres").as_float() : 1.f;
        if (g.kind == K::level) {
            g.metres = a.find("height") ? a.get("height").as_float() : sample_terrain_editor_xy(g.at[0][0], g.at[0][1]);
            g.metres_end = a.find("height_end") ? a.get("height_end").as_float() : g.metres;
        }
        char b[200];
        if (g.kind == K::smooth) std::snprintf(b, sizeof b, tr_lit("Suavizar el suelo, %.0f m a cada lado"), static_cast<double>(g.radius));
        else if (g.kind == K::level) std::snprintf(b, sizeof b, tr_lit("Nivelar el suelo a %.1f m de altura, %.0f m a cada lado"), static_cast<double>(g.metres), static_cast<double>(g.radius));
        else std::snprintf(b, sizeof b, g.kind == K::raise ? tr_lit("Subir el suelo %.1f m, %.0f m a cada lado") : tr_lit("Bajar el suelo %.1f m, %.0f m a cada lado"), static_cast<double>(g.metres), static_cast<double>(g.radius));
        as_.lines.push_back(b);
        as_.ground = std::move(g);
        return {};
    };
    auto ia_plan_paint = [&](const mcp::Json& a) -> std::string {
        using omsi::ui::i18n::tr_lit;
        AssistantState::Paint p;
        p.layer = a.get("texture").as_int(), p.radius = a.get("radius").as_float(), p.erase = a.get("erase").as_bool();
        if (static_cast<std::size_t>(p.layer) >= cfg.global.ground_textures.size()) return "This map has no such ground texture: see list_ground_textures.";
        if (auto why = ia_line_of(a, p.radius, p.at); !why.empty()) return why;
        as_.lines.push_back(std::string(p.erase ? tr_lit("Borrar del suelo la pintura") : tr_lit("Pintar el suelo con")) + " " + omsi::path_utf8(cfg.global.ground_textures[static_cast<std::size_t>(p.layer)].diffuse.filename()));
        as_.paint = std::move(p);
        return {};
    };
    // The lane nearest to a point, and the way it goes; wanted: of two, the one that goes that way
    auto ia_lane = [&](float x, float y, std::optional<float> wanted, std::array<float, 3>& out) {
        float best = 1e9f;
        for (const auto& s : edit_splines) {
            if (std::hypot(s.position.x - x, s.position.y - y) > 100.f + s.length) continue;
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def || def->only_editor) continue;
            for (const auto& lane : def->paths) {
                if (lane.typ != 0) continue;
                for (float along = (std::min)(1.f, s.length * 0.5f); along < s.length; along += 3.f) {
                    const auto p = spline::evaluate_spline(s, along, lane.lateral);
                    const float d = std::hypot(p.x - x, p.y - y);
                    if (d > 100.f || d >= best) continue;
                    for (const bool back : {false, true}) {
                        if (lane.direction == (back ? 0 : 1)) continue;
                        const float h = p.heading_rad * 57.2957795f + (back ? 180.f : 0.f);
                        const float cost = d + (wanted ? 0.3f * std::fabs(street_wrap(h - *wanted)) : back ? 0.5f : 0.f);
                        if (cost < best) best = cost, out = {p.x, p.y, std::fmod(h + 720.f, 360.f)};
                    }
                }
            }
        }
        return best < 1e9f;
    };
    auto ia_hour = [](double s) { // "14:05"
        const int m = static_cast<int>(s / 60.0 + 0.5) % 1440;
        char b[16];
        std::snprintf(b, sizeof b, "%02d:%02d", m / 60, m % 60);
        return std::string(b);
    };
    auto ia_plan_ride = [&](const std::string& tool, const mcp::Json& a, bool& ask) -> std::string {
        using omsi::ui::i18n::tr_lit;
        using What = AssistantState::Ride::What;
        AssistantState::Ride r;
        if (coop_walk_active || play_shared.on) return "The person is playing or on foot in the map: the vehicle is theirs to choose.";
        if (ia_.riding.on) return "The vehicle asked for before is still on its way: look with get_status.";
        r.itself = !a.find("drives_itself") || a.get("drives_itself").as_bool();
        if (const auto& f = a.get("file").as_string(); !f.empty()) {
            const auto p = ia_path(f, IaFile::vehicle);
            if (p.empty()) return "There is no such vehicle file: take one from search_catalogue with what = vehicle.";
            r.file = omsi::wide_to_utf8(p.native());
        }
        const auto name = [&] { return omsi::path_utf8(std::filesystem::path(omsi::utf8_to_wide(r.file)).filename()); };
        if (tool == "control_vehicle") {
            static constexpr std::pair<const char*, What> kDo[] = {{"drive_itself", What::itself}, {"hand_back", What::hand_back}, {"pause", What::pause}, {"go_on", What::go_on}, {"leave", What::leave}, {"remove", What::remove}};
            const auto& act = a.get("action").as_string();
            for (const auto& [n, w] : kDo)
                if (act == n) r.what = w;
            if (!omsi_bus || (!bus_drive_active && r.what != What::remove)) return "No vehicle is being driven: put_vehicle first.";
            const bool its = !ia_.rides.empty() && omsi_bus->bus_file == ia_.rides;
            if (its && (autopilot.on || r.what != What::itself)) ask = false; // (what it put there is its own to drive)
            as_.lines.push_back(r.what == What::itself ? tr_lit("Que el vehículo se maneje solo") : r.what == What::hand_back ? tr_lit("Devolverte el volante") : r.what == What::pause ? tr_lit("Pausar el manejo")
                                : r.what == What::go_on ? tr_lit("Seguir manejando") : r.what == What::leave ? tr_lit("Dejar de manejar") : tr_lit("Quitar el vehículo"));
        } else {
            if (bus_drive_active && !autopilot.on) ask = true; // (the person has the wheel)
            if (!r.file.empty()) {
                const auto at = ia_around(a);
                if (!ia_loaded(at[0], at[1])) return std::string("That point") + kIaFar;
                if (!ia_lane(at[0], at[1], a.find("heading") ? std::optional<float>(a.get("heading").as_float()) : std::nullopt, r.at)) return "There is no lane for cars within 100 m of there.";
                as_.lines.push_back(std::string(tr_lit("Poner en la calle y manejar")) + ": " + name());
            }
            if (tool == "start_line") {
                r.what = What::line;
                if (r.file.empty() && (!omsi_bus || !bus_drive_active)) return "No vehicle is being driven: give one in file.";
                if (!omsi::tt::global_tt_man().ensure_loaded_now(cfg.global.root)) return "This map has no timetable.";
                const auto line = asst::fold(a.get("line").as_string()), to = asst::fold(a.get("to").as_string());
                const double from = (a.find("hour") ? a.get("hour").as_number() : static_cast<double>(panel.imgui_state().sim_hour)) * 3600.0;
                bool known = false;
                double best = 1e18;
                for (const auto& c : omsi::duty::choices()) {
                    if ((asst::fold(c.number) != line && asst::fold(c.line) != line) || c.stop_count < 2) continue;
                    known = true;
                    if (!to.empty() && asst::fold(c.terminus).find(to) == std::string::npos) continue;
                    const double wait = std::fmod(c.departure_s - from + 172800.0, 86400.0); // (the next one, past midnight too)
                    if (wait < best) best = wait, r.trip = c;
                }
                if (!r.trip) return known ? "No route of that line ends there: see list_lines with that line." : "The map has no such line: see list_lines.";
                as_.lines.push_back(std::string(tr_lit("Hacer un viaje de la línea")) + " " + r.trip->number + ": " + r.trip->from + " - " + r.trip->terminus + (r.trip->departure_s >= 0.0 ? ", " + ia_hour(r.trip->departure_s) : ""));
            }
            if (r.itself) as_.lines.push_back(tr_lit("Se maneja solo"));
        }
        as_.ride = std::move(r);
        return {};
    };
    auto ia_plan = [&](const std::string& tool, const mcp::Json& a, bool& stops) -> std::string {
        using omsi::ui::i18n::tr_lit;
        if (tool == "shape_ground") return ia_plan_ground(a);
        if (tool == "paint_ground") return ia_plan_paint(a);
        if (ia_.ready) return ia_more_plan(tool, a);
        if (tool == "ask_assistant") return ia_plan_words(a.get("request").as_string());
        if (tool == "add_objects") return ia_plan_objects(a);
        if (tool == "change_objects") return ia_plan_change(a);
        if (tool == "delete") return ia_plan_delete(a, stops);
        if (tool == "draw_street") return ia_plan_street(a);
        if (tool == "set_street_direction") {
            if (auto why = ia_missing(a.get("streets"), true); !why.empty()) return why;
            for (const auto& s : a.get("streets").items()) as_.only_streets.push_back(s.as_int());
            asst::Order q;
            q.act = a.get("direction").as_string() == "one_way" ? asst::Act::one_way : asst::Act::both_ways;
            return as_plan({q});
        }
        if (tool == "undo" || tool == "redo") {
            const bool back = tool == "undo";
            const int have = static_cast<int>(back ? undo_stack.size() : redo_stack.size()), n = (std::min)(have, a.get("steps").as_int(1));
            if (n == 0) return back ? "There is nothing to undo." : "There is nothing to do again.";
            as_.steps = back ? -n : n;
            as_count_line(back ? tr_lit("Deshacer") : tr_lit("Rehacer"), tr_lit("pasos"), static_cast<std::size_t>(n));
            return {};
        }
        if (tool == "save_map") {
            as_.save = true;
            as_.lines.push_back(tr_lit("Guardar el mapa"));
            return {};
        }
        return ia_plan_put(tool, a);
    };

    // ---- the vehicle, once it may ----
    auto ia_no_autopilot = [&]() {
        panel.imgui_state().drive_ai_bus = false;
        if (!autopilot.on) return;
        ai_highlight(false);
        autopilot = BusAutopilot{};
        if (omsi_bus && omsi_bus->oo) oo_set_analog(omsi_bus->oo, 0, 0.f, 0.f, 0.f);
    };
    as_ride = [&](const AssistantState::Ride& r) {
        using What = AssistantState::Ride::What;
        auto& go = ia_.riding;
        go = {};
        go.r = r, go.since = glfwGetTime();
        if (r.what == What::put || r.what == What::line) {
            go.on = true;
            set_sim_paused(false);
            ia_no_autopilot();
            if (r.file.empty()) return void(go.step = 1);
            if (omsi::duty::current().active) omsi::duty::stop();
            bus_spawn_at = r.at;
            ia_.rides = r.file;
            request_spawn_omsi_bus(r.file);
            return;
        }
        if (!omsi_bus) return;
        switch (r.what) {
        case What::itself: go.on = true, go.step = 3; set_sim_paused(false); break;
        case What::hand_back: ia_no_autopilot(), ia_.rides.clear(); break;
        case What::pause: set_sim_paused(true); break;
        case What::go_on: set_sim_paused(false); break;
        case What::leave: set_sim_paused(false), ia_no_autopilot(), exit_bus_drive(); break;
        default:
            set_sim_paused(false), ia_no_autopilot();
            if (omsi::duty::current().active) omsi::duty::stop();
            despawn_omsi_bus();
            ia_.rides.clear();
        }
    };
    auto ia_ride_tick = [&]() {
        auto& go = ia_.riding;
        if (!go.on) return;
        const double now = glfwGetTime(), gone = now - go.since;
        const auto next = [&](int step) { go.step = step, go.since = now; };
        const auto no = [&](const char* why) { go.on = false, go.why = why, log::warn(std::string("mcp: vehicle: ") + why); };
        if (go.step == 0) { // (the same file again is the same one)
            if (pending_bus_spawn) return gone > 120.0 ? no("It takes too long to load.") : void();
            if (!omsi_bus || omsi_bus->bus_file != go.r.file) return gone > 2.0 ? no("That vehicle could not be loaded.") : void();
            next(1);
        }
        if (!omsi_bus || !bus_drive_active) return no("It is not being driven any more.");
        if (go.step == 1) {
            if (omsi_bus->waiting_stream || omsi_bus->age < 3.f) return gone > 60.0 ? no("The map round it does not load.") : void();
            if (!omsi_bus->oo) return no("It cannot drive: its simulation is not there.");
            if (!go.r.trip) return go.r.itself ? next(3) : void(go.on = false);
            const bool first = std::exchange(duty_ui.at_first, true), clock = std::exchange(duty_ui.set_clock, true);
            const bool ok = duty_begin(*go.r.trip);
            duty_ui.at_first = first, duty_ui.set_clock = clock;
            omsi::duty::panel_open() = false;
            if (!ok) return no("That trip could not be started.");
            duty_place.itself = go.r.itself;
            next(2);
        }
        if (go.step == 2) { // (mod_duty takes it to the first stop, and sets it off)
            if (duty_place.on) return;
            go.on = false;
            if (!duty_place.hold && !autopilot.on) go.why = go.r.itself ? "Its first stop did not load, so the trip has started where the vehicle is and it does not drive itself." : "Its first stop did not load: the vehicle is where it was.";
            return;
        }
        if (autopilot.on) return void(go.on = false);
        if (now - go.tried < 1.0) return;
        go.tried = now;
        ai_trip = AiTrip{};
        bool fine = false;
        if (const auto d = omsi::duty::current(); d.active && !d.done && trip_load(duty_place.index)) { // (on with its trip, from the stop it was going to)
            ai_trip.next = static_cast<std::size_t>((std::max)(d.next_stop, 0));
            fine = trip_route(*omsi_bus);
        }
        if (!fine) fine = ai_start(*omsi_bus);
        if (!fine) return gone > 12.0 ? no("There is no lane under it to drive along.") : void(); // (its street may still be loading)
        autopilot = BusAutopilot{};
        autopilot.on = autopilot.ai = true;
        autopilot.t = 100.f;
        go.on = false;
    };
    auto ia_scene = [&](const mcp::Json& a) {
        auto& ui = panel.imgui_state();
        if (omsi::duty::current().active && (a.find("hour") || a.find("month") || a.find("day"))) return ia_not("A trip is being driven and goes by the map's clock: the hour and the date stay until it ends.");
        if (a.find("hour")) ui.sim_hour = std::fmod(a.get("hour").as_float(), 24.f);
        if (a.find("month")) ui.sim_month = a.get("month").as_int();
        if (a.find("day")) ui.sim_day = a.get("day").as_int();
        static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        ui.sim_day = (std::min)(ui.sim_day, kDays[(std::clamp)(ui.sim_month, 1, 12) - 1]);
        if (a.find("clock_runs")) ui.time_running = a.get("clock_runs").as_bool();
        for (int i = 0; i < 6; ++i)
            if (a.get("weather").as_string() == kIaWeather[i]) ui.weather_id = i;
        if (a.find("traffic")) ui.ai_traffic_on = a.get("traffic").as_bool();
        if (a.find("cars")) ui.ai_traffic_cars = a.get("cars").as_int();
        return ia_status();
    };
    auto ia_lines = [&](const mcp::Json& a) -> mcp::Answer {
        if (!omsi::tt::global_tt_man().ensure_loaded_now(cfg.global.root)) return ia_not("This map has no timetable.");
        const auto line = asst::fold(a.get("line").as_string());
        const auto list = omsi::duty::choices();
        auto all = mcp::Json::make_array();
        if (line.empty()) {
            std::map<std::string, int> n;
            for (const auto& c : list)
                if (c.stop_count > 1) ++n[c.number.empty() ? c.line : c.number];
            for (const auto& [name, trips] : n) {
                auto j = mcp::Json::make_object();
                j.set("line", ia_str(name)), j.set("trips", mcp::Json::make_number(trips));
                all.push_back(std::move(j));
                if (all.size() >= 400) break;
            }
        } else {
            std::map<std::array<std::string, 3>, std::vector<const omsi::duty::Choice*>> ways; // day, from, to
            for (const auto& c : list)
                if (c.stop_count > 1 && (asst::fold(c.number) == line || asst::fold(c.line) == line)) ways[{c.line, c.from, c.terminus}].push_back(&c);
            if (ways.empty()) return ia_not("The map has no such line.");
            for (auto& [way, trips] : ways) {
                std::stable_sort(trips.begin(), trips.end(), [](const auto* p, const auto* q) { return p->departure_s < q->departure_s; });
                const auto* most = *std::max_element(trips.begin(), trips.end(), [](const auto* p, const auto* q) { return p->stop_count < q->stop_count; });
                auto j = mcp::Json::make_object();
                j.set("timetable", ia_str(way[0])), j.set("from", ia_str(way[1])), j.set("to", ia_str(way[2]));
                j.set("trips", mcp::Json::make_number(static_cast<double>(trips.size())));
                auto at = mcp::Json::make_array(), stops = mcp::Json::make_array();
                for (const auto* c : trips)
                    if (c->departure_s >= 0.0 && at.size() < 80) at.push_back(ia_str(ia_hour(c->departure_s)));
                for (const auto& s : omsi::duty::stop_names(most->trip_index))
                    if (stops.size() < 150) stops.push_back(ia_str(s));
                j.set("leaves", std::move(at)), j.set("stops", std::move(stops));
                all.push_back(std::move(j));
                if (all.size() >= 30) break;
            }
        }
        auto r = mcp::Json::make_object();
        r.set(line.empty() ? "lines" : "routes", std::move(all));
        return ia_says(r);
    };
    auto ia_ground_textures = [&]() {
        auto all = mcp::Json::make_array();
        for (std::size_t i = 0; i < cfg.global.ground_textures.size(); ++i) {
            auto j = mcp::Json::make_object();
            j.set("texture", mcp::Json::make_number(static_cast<double>(i)));
            j.set("file", ia_str(omsi::path_utf8(cfg.global.ground_textures[i].diffuse.filename())));
            all.push_back(std::move(j));
        }
        auto r = mcp::Json::make_object();
        r.set("textures", std::move(all));
        return ia_says(r);
    };

    // ---- one request, over as many frames as it takes ----
    auto ia_go_on = [&](mcp::Job& j) -> std::optional<mcp::Answer> {
        using omsi::ui::i18n::tr_lit;
        const auto next = [&](int step) { return j.step = step, ia_.since = std::chrono::steady_clock::now(), std::optional<mcp::Answer>{}; };
        const auto& a = j.args;
        if (ia_more && !ia_.ready) {
            auto r = ia_more(j);
            if (r || ia_.mine) return r;
        }
        switch (j.step) {
        case ia_new: {
            if (j.tool == "get_status") return ia_status();
            if (j.tool == "wait_for_person") {
                if (as_.foreign) return next(ia_person);
                if (as_.decided == 0) return ia_not("No change is waiting.");
                return next(as_.decided > 0 ? ia_doing : ia_person);
            }
            if (j.tool == "open_line_generator") {
                asst::Order q;
                q.act = asst::Act::line, q.text = a.get("line").as_string();
                if (!asst::limit(q)) return ia_not("Say which line.");
                omsi::ui::map_hub::open_route_import_line(q.text);
                return mcp::Answer{true, "The generator is open with that line. The person chooses the country and the route there; it makes a new map, this one does not change.", {}};
            }
            if (j.tool == "get_picture") {
                if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) return ia_not("Feditor is minimised, so it draws nothing: ask the person to bring its window back.");
                std::error_code ec;
                ia_.shot = std::filesystem::temp_directory_path(ec) / ("feditor_vista_" + std::to_string(GetCurrentProcessId()) + ".bmp");
                std::filesystem::remove(ia_.shot, ec);
                renderer.set_pending_screenshot(ia_.shot);
                return next(ia_picture);
            }
            // (the loading worker has the lists meanwhile: here they are empty)
            if (sa_pause_lists || as_.placing || as_.stepping != 0 || save_job_active) return ia_waited() < 40.0 ? std::optional<mcp::Answer>{} : ia_not("Feditor is still loading or busy. Try again in a while.");
            if (j.tool == "list_streets") return ia_streets(a);
            if (j.tool == "list_objects") return ia_objects(a);
            if (j.tool == "search_catalogue") return ia_search(a);
            if (j.tool == "list_ground_textures") return ia_ground_textures();
            if (j.tool == "list_lines") return ia_lines(a);
            if (j.tool == "set_scene") return ia_scene(a);
            if (j.tool == "select") return edit_mode != EditMode::None ? ia_not("The person is moving something now. Try again in a while.") : ia_select(a);
            if (j.tool == "look_at") {
                if (auto why = ia_look(a); !why.empty()) return ia_not(why);
                ia_.quiet = 0;
                return next(ia_looking);
            }
            // from here on, what changes the map, or takes the wheel
            const bool ride = j.tool == "put_vehicle" || j.tool == "start_line" || j.tool == "control_vehicle";
            if (view_only && !ride && !ia_.outside) return ia_not("This map is open only to look at it: nothing can be changed.");
            if (as_.foreign) return ia_not("Another change is still waiting for the person: call wait_for_person.");
            if (as_has_plan() || as_.thinking) return ia_not("The person has a change of their own waiting in the Assistant (Asistente). Ask them to apply or cancel it.");
            as_forget();
            as_.note.clear(), as_.examples = false, as_.decided = 0;
            bool ask = !ia_.alone;
            bool stops = false;
            if (const auto why = ride ? ia_plan_ride(j.tool, a, ask) : ia_plan(j.tool, a, stops); !why.empty() || !as_has_plan()) {
                as_forget();
                as_.examples = true;
                return ia_not("Nothing was changed. " + (why.empty() ? std::string("There is nothing to do.") : why));
            }
            ask = ask || stops;
            as_.undo_was = as_undo_now();
            as_.foreign = true, as_.ask = ask;
            ia_.lines = as_.lines;
            log::info("mcp: " + j.tool + (ask ? ", waits for the person" : ""));
            if (ask) {
                panel.imgui_state().assistant_open = true;
                FLASHWINFO f{sizeof f, glfwGetWin32Window(window), FLASHW_TRAY | FLASHW_TIMERNOFG, 3, 0};
                FlashWindowEx(&f); // (its button in the task bar, if another window is in front)
            }
            next(ia_person);
            [[fallthrough]];
        }
        case ia_person:
            if (as_.foreign && !as_.ask) {
                if (!as_apply() && as_.foreign) { // (the person is moving something, or the map is loading)
                    if (ia_waited() < 40.0) return std::nullopt;
                    const auto why = as_.note;
                    as_forget();
                    return ia_not("Nothing was changed. " + why);
                }
            }
            if (as_.foreign) {
                if (ia_waited() < 45.0) return std::nullopt;
                return mcp::Answer{true, "Not done yet: the change is waiting for the person to press Apply (Aplicar) in the Assistant window of Feditor. Tell them, and call wait_for_person.", {}};
            }
            if (std::exchange(as_.decided, as_.decided > 0 ? 1 : 0) <= 0) return ia_not("The person did not apply that change, so nothing was changed." + (as_.note.empty() ? std::string{} : " " + as_.note));
            next(ia_doing);
            [[fallthrough]];
        case ia_doing: {
            if (as_.placing || as_.stepping != 0 || history_step_wanted != 0 || save_job_active || !st.make.empty() || st.waiting) {
                if (ia_waited() < 45.0) return std::nullopt;
                return mcp::Answer{true, "Applied, and Feditor is still working on it. Look with get_status in a while.", {}};
            }
            if (j.tool == "put_vehicle" || j.tool == "start_line" || j.tool == "control_vehicle") {
                as_.decided = 0;
                return next(ia_riding);
            }
            auto r = mcp::Json::make_object();
            auto l = mcp::Json::make_array();
            for (const auto& s : ia_.lines) l.push_back(ia_str(s));
            r.set("done", std::move(l));
            if (!as_.note.empty()) r.set("note", ia_str(as_.note));
            if (!as_.made.empty()) r.set("new_objects", ia_ids(as_.made));
            if (!as_.made_streets.empty()) r.set("new_streets", ia_ids(as_.made_streets));
            r.set("steps_to_undo", mcp::Json::make_number(static_cast<double>(undo_stack.size())));
            r.set("unsaved_changes", ia_yes(!dirty_tile_keys.empty()));
            as_.decided = 0;
            if (!ia_.failed.empty()) return ia_not("It was allowed, but it could not be done: " + std::exchange(ia_.failed, {}));
            for (const auto& [k, v] : ia_.told.members()) r.set(k, v);
            return ia_says(r);
        }
        case ia_picture: {
            std::error_code ec;
            if (!std::filesystem::exists(ia_.shot, ec)) return ia_waited() < 15.0 ? std::optional<mcp::Answer>{} : ia_not("The picture could not be taken: Feditor is not drawing now.");
            auto jpg = ia_.shot;
            jpg.replace_extension(L".jpg");
            const auto im = routegen::half_image(routegen::load_image(ia_.shot), 2000);
            std::string bytes;
            if (im.ok() && routegen::save_jpeg(jpg, im)) {
                std::ifstream f(jpg, std::ios::binary);
                bytes.assign(std::istreambuf_iterator<char>(f), {});
            }
            std::filesystem::remove(ia_.shot, ec), std::filesystem::remove(jpg, ec);
            if (bytes.empty()) return ia_not("The picture could not be read.");
            return mcp::Answer{true, {}, mcp::base64(bytes)};
        }
        case ia_looking:
            ia_.quiet = sa_pause_lists || stream_busy() ? 0 : ia_.quiet + 1;
            if ((ia_.quiet < 10 || ia_waited() < 0.7) && ia_waited() < 45.0) return std::nullopt;
            return ia_status();
        case ia_riding:
            if (ia_.riding.on) return ia_waited() < 45.0 ? std::optional<mcp::Answer>{} : mcp::Answer{true, "The vehicle is still loading or on its way to the first stop. Look with get_status in a while.", {}};
            if (!ia_.riding.why.empty()) return ia_not(ia_.riding.why);
            return ia_status();
        default: return ia_not("?");
        }
    };
    auto ia_tick = [&]() { // every frame, also without anything drawn
        as_tick();
        as_model_tick();
        ia_ride_tick();
        ia_more_tick();
        if (ia_.lent && !omsi::ai_link::busy()) ia_switch(); // (the link is over)
        const auto j = mcp::next_job();
        if (!j) return;
        ia_.alone = j->linked ? omsi::ai_link::alone() : ia_.set.alone;
        if (j->left) { // (it was told that it was not done)
            if (as_.foreign) as_forget();
            ia_more_left();
            ia_.ready = ia_.outside = false;
            return mcp::finish(j, {});
        }
        if (j->step == ia_new && j->since > ia_.since) ia_.since = std::chrono::steady_clock::now();
        std::optional<mcp::Answer> a;
        try {
            a = ia_go_on(*j);
        } catch (const std::exception& e) {
            log::warn("mcp: " + j->tool + ": " + e.what());
            if (!as_.placing) as_forget(); // (nothing half prepared stays behind)
            ia_more_left();
            a = ia_not("Something went wrong in Feditor. Look with get_status before trying again.");
        }
        if (!a) return;
        ia_.ready = ia_.outside = false;
        mcp::finish(j, std::move(*a));
    };

    // ---- a model of the person's own, for what the word lists do not understand ----
    auto ia_chosen = [&]() { // all it is told of the map
        const auto n = [](std::size_t group, int one) { return group > 0 ? group : one >= 0 ? std::size_t{1} : std::size_t{0}; };
        return std::to_string(n(group_sel_spl.size(), selected_spline)) + " streets, " + std::to_string(n(group_sel_obj.size(), selected_object)) + " objects";
    };
    as_ask_model = [&]() {
        if (!ia_.set.model || ia_.set.model_name.empty() || asst::address_of(ia_.set.model_url) != asst::Address::fine) return false;
        const auto t = std::make_shared<AssistantState::Thinking>();
        as_.thinking = t;
        as_.note = omsi::ui::i18n::tr_lit("Preguntándole al modelo…");
        std::thread([t, m = asst::Model{ia_.set.model_url, ia_.set.model_name, ia_.set.model_key}, typed = as_.typed, chosen = ia_chosen()] {
            try {
                t->said = asst::ask_model(m, typed, chosen);
            } catch (...) {
                t->said.error = "?";
            }
            t->done.store(true, std::memory_order_release);
        }).detach();
        return true;
    };

    auto ia_line = [&]() { // the way to the editor for what comes from outside this PC
        if (!mcp::running()) {
            std::string why;
            if (!mcp::start(ia_.set, why)) return ia_.problem = std::string(omsi::ui::i18n::tr_lit("No se pudo abrir la conexión: los puertos están ocupados")) + " (" + why + ")", mcp::LongCall{};
            ia_.lent = true;
            mcp::attend(true);
        }
        return mcp::linked_line();
    };
    auto assistant_frame = [&]() {
        omsi::ui::ai_link_frame(panel.imgui_state().assistant_open); // (its notice, also with the window closed)
        auto& open = panel.imgui_state().assistant_open;
        if (!open) {
            if (!as_.placing && as_has_plan() && !(as_.foreign && !as_.ask)) as_forget(); // (closed: as Cancelar)
            return;
        }
        as_marks();
        omsi::ui::AssistantView v;
        v.open = &open;
        v.lines = &as_.lines;
        v.note = &as_.note;
        v.examples = as_.examples;
        v.foreign = as_.foreign;
        v.thinking = as_.thinking != nullptr;
        v.done = as_.placing ? static_cast<float>(as_.next) / static_cast<float>((std::max)(std::size_t{1}, as_.put.size())) : -1.f;
        v.ask = as_ask;
        v.apply = [&]() { (void)as_apply(); };
        v.cancel = [&]() { as_forget(), as_.thinking = nullptr, as_.note.clear(), as_.examples = true; };
        v.ai = &ia_.set;
        v.ai_problem = &ia_.problem;
        v.exe = &ia_.exe;
        v.sent = ia_chosen();
        v.line = ia_line;
        v.ai_changed = [&](bool connection) {
            if (connection) ia_switch();
            if (!mcp::save_settings(ia_.set)) ia_.problem = omsi::ui::i18n::tr_lit("No se pudo guardar el ajuste junto al programa.");
        };
        v.new_key = [&]() {
            omsi::ai_link::stop(); // (it went by the old one)
            mcp::stop();
            ia_.set.key = mcp::new_key();
            ia_switch();
            mcp::save_settings(ia_.set);
        };
        omsi::ui::draw_assistant_window(v);
    };
