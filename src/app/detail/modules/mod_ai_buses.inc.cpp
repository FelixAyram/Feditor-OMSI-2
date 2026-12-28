    // The timetable's AI buses on their trips (included from mod_ai_traffic, before ai_service_frame): the stations their
    // tiles bring in handed on, the next trip of the tour once one is done, and what others read of them (ai_bus_view.hpp).
    double ai_bus_view_t = 0.0;
    // Stations [from..] of a trip as the traffic takes them: those loaded, the others' indices into `owed`. `in_order`
    // (a trip of stations only): none after the first that is missing.
    auto ai_trip_stations = [&](const omsi::tt::Trip& tr, const AiTripTimes& at, double base_min, std::vector<int> want, bool in_order,
                                std::vector<double>& stops, std::vector<int>& owed) {
        owed.clear();
        for (const int q : want) {
            std::array<float, 3> p{};
            const auto& st = tr.stations[static_cast<std::size_t>(q)];
            if ((in_order && !owed.empty()) || !ai_stop_pos(st.object_id, p)) {
                owed.push_back(q);
                continue;
            }
            ai_stop_side(st.object_id);
            stops.insert(stops.end(), {static_cast<double>(p[0]), static_cast<double>(p[1]), static_cast<double>(st.object_id),
                                       ai_station_time(at, base_min, static_cast<std::size_t>(q))});
        }
    };
    // every 2 s: `clock_min` the editor's clock
    auto ai_buses_follow = [&](double clock_min) {
        const auto& tm = omsi::tt::global_tt_man();
        for (auto& b : ai_service_buses) {
            const omsi::tt::Trip* tr = ai_departure_trip(b.trip);
            if (!tr) continue;
            const AiDeparture d = ai_departures[b.trip];
            b.next = b.own_time ? 0 : d.next;
            OoBusInfo info{};
            if (!oo_traffic_bus_info(ai_traffic, b.id, &info)) continue;
            const auto track_of = [&](const omsi::tt::Trip& t) {
                int tk = t.track_index;
                if (tk == omsi::tt::Trip::kUnresolved) tk = tm.find_track_by_name(t.track_name);
                return tk >= 0 && tk < static_cast<int>(tm.data.tracks.size()) ? tk : -1;
            };
            if (info.phase != 4) {
                if (b.owed.empty()) continue;
                std::vector<double> stops;
                std::vector<int> owed;
                const std::size_t had = b.owed.size();
                ai_trip_stations(*tr, *d.at, b.base, b.owed, track_of(*tr) < 0, stops, owed);
                if (owed.size() == had) continue;
                if (oo_traffic_bus_more(ai_traffic, b.id, stops.data(), stops.size() / 4, owed.empty() ? 0 : 1)) b.owed = std::move(owed);
                continue;
            }
            // done: the next trip of its tour, unless that one is far off or another bus runs it (then it goes out of
            // service by itself, see release_done_buses)
            if (b.next == 0 || ai_departures_done.count(b.next) != 0 ||
                std::any_of(ai_service_buses.begin(), ai_service_buses.end(), [&](const AiServiceBus& o) { return o.key == b.next; }))
                continue;
            const std::size_t ni = ai_departure_find(b.next);
            const omsi::tt::Trip* nt = ai_departure_trip(ni);
            if (!nt || nt->stations.empty()) continue;
            const AiDeparture nd = ai_departures[ni];
            double wait = std::fmod(nd.dep_min - clock_min + 2880.0, 1440.0);
            if (wait > 720.0) wait -= 1440.0;
            if (wait > 15.0 || wait < -30.0) continue;
            std::vector<std::int64_t> ent;
            if (const int tk = track_of(*nt); tk >= 0)
                for (const auto& e : tm.data.tracks[static_cast<std::size_t>(tk)].entries)
                    ent.insert(ent.end(), {static_cast<std::int64_t>(e.id), static_cast<std::int64_t>(e.path_index)});
            std::vector<int> want(nt->stations.size()), owed;
            for (std::size_t q = 0; q < want.size(); ++q) want[q] = static_cast<int>(q);
            std::vector<double> stops;
            ai_trip_stations(*nt, *nd.at, nd.dep_min, std::move(want), ent.empty(), stops, owed);
            if (!oo_traffic_bus_next(ai_traffic, b.id, ent.data(), ent.size() / 2, stops.data(), stops.size() / 4, nt->line.c_str())) continue;
            AiTripText text;
            ai_trip_text(*nt, *nd.at, nd.dep_min, text);
            (void)oo_traffic_bus_trip(ai_traffic, b.id, text.ids.data(), text.times.data(), text.names.c_str(), text.ids.size(),
                                      nt->line.c_str(), nt->terminus.c_str(), owed.empty() ? 0 : 1);
            log::info("ai traffic: timetable bus " + std::to_string(b.id) + " goes on with '" + nt->name + "' (line " + nt->line + " to '" +
                      nt->terminus + "'), leaves in " + std::to_string(static_cast<int>(std::lround(wait))) + " min");
            ai_departures_done.insert(b.key);
            b.key = nd.key;
            b.trip = ni;
            b.base = nd.dep_min;
            b.next = nd.next;
            b.owed = std::move(owed);
        }
    };
    auto ai_buses_view = [&](double now) {
        if (now - ai_bus_view_t < 0.25) return;
        ai_bus_view_t = now;
        auto& list = omsi::duty::ai_buses();
        static std::unordered_map<std::uint64_t, std::uint64_t> s_key; // bus -> the departure its view was made of
        static std::uint64_t s_run = 0;
        static unsigned s_turn = 0;
        const bool look = (++s_turn & 7u) == 0; // (stations that were not loaded: every 2 s)
        std::size_t n = 0;
        for (const auto& b : ai_service_buses) {
            OoBusInfo info{};
            if (!oo_traffic_bus_info(ai_traffic, b.id, &info)) continue;
            auto it = std::find_if(list.begin() + static_cast<std::ptrdiff_t>(n), list.end(), [&](const omsi::duty::AiBus& v) { return v.id == b.id; });
            if (it == list.end()) {
                list.emplace_back();
                list.back().id = b.id;
                s_key.erase(b.id);
                it = list.end() - 1;
            }
            std::iter_swap(it, list.begin() + static_cast<std::ptrdiff_t>(n));
            auto& v = list[n++];
            auto& t = v.trip;
            const auto known = s_key.find(b.id);
            const bool fresh = known == s_key.end() || known->second != b.key;
            if (fresh)
                if (const omsi::tt::Trip* tr = ai_departure_trip(b.trip)) {
                    s_key[b.id] = b.key;
                    const auto& times = ai_departures[b.trip].at->times;
                    t = {};
                    t.active = true;
                    t.run = ++s_run;
                    t.line = tr->line;
                    t.trip = tr->name;
                    t.destination = tr->terminus;
                    t.stops.resize(tr->stations.size());
                    for (std::size_t q = 0; q < t.stops.size(); ++q) {
                        auto& s = t.stops[q];
                        s.object_id = tr->stations[q].object_id;
                        s.name = ai_station_name(tr->stations[q]);
                        if (q < times.size()) s.arr_s = s.dep_s = static_cast<float>(times[q]) * 60.f;
                    }
                }
            if (fresh || look)
                for (auto& s : t.stops)
                    if (std::array<float, 3> p{}; !s.has_pos && ai_stop_pos(static_cast<std::int32_t>(s.object_id), p)) {
                        s.x = p[0], s.y = p[1], s.z = p[2];
                        s.has_pos = true;
                    }
            t.next_stop = info.next >= 0 && info.next < static_cast<int>(t.stops.size()) ? info.next : -1;
            t.at_stop = info.phase >= 1 && info.phase <= 3;
            t.done = info.phase == 4;
            t.delay_s = info.delay;
            t.has_pos = true;
            t.bus_x = static_cast<float>(info.x), t.bus_y = static_cast<float>(info.y), t.bus_z = static_cast<float>(info.z);
            v.doors_open = info.doors_open != 0;
            v.boarding = info.phase == 1;
            v.seats = info.seats;
            v.standing = info.standing;
            v.heading_deg = info.heading_deg;
        }
        list.resize(n);
        if (list.empty()) s_key.clear();
    };
