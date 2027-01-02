    // ===== Navegador (Feditor 1.38) ================================================================================
    // The streets round the bus you drive, after openOMSI's navigator: turned with the bus, the trip's way ahead with its
    // stops, the next turn, the street's speed limit and the stop you are at / the next one. Off the way, a way back is
    // looked for on the streets. Its own window: «Hide UI editor» leaves it alone. The streets are the AI's paths (ai_build,
    // cached per owner), read again only after 100 m or when the map loaded more; a frame only draws those in reach.
    struct MiniRoad {
        std::vector<ImVec2> pts; // editor space
        float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f, width = 3.f;
    };
    struct NavPt {
        float x = 0.f, y = 0.f, s = 0.f; // s: m from the line's start
        int entry = 0;                   // of the trip's track
        bool cross = false, detour = false, gap = false; // gap: nothing loaded between the point before and this one
    };
    struct NavTurn {
        float s = 0.f, deg = 0.f; // deg > 0 to the right
    };
    struct MiniMap {
        std::vector<MiniRoad> roads;
        AiNet net;
        float cx = 1e9f, cy = 1e9f, ox = 0.f, oy = 0.f;
        std::size_t n_obj = 0, n_spl = 0;
        double t = -10.0;
        bool more = false;
        bool same_net = false, held = false; // the net is this map's and of this kind; a new one was not whole yet
        double whole_t = -100.0;
        bool rails = false; // the net is of tracks: a train is driven
        // the way
        std::uint64_t trip_gen = ~std::uint64_t{0};
        const void* bus = nullptr;
        std::vector<std::pair<std::int32_t, std::int32_t>> lanes; // the trip's, in order (trip_lanes)
        int entry = 0;        // entry: how far along the track the bus has come
        std::vector<NavPt> way;
        std::vector<NavTurn> turns;
        std::size_t at = 0;
        float off = 0.f;      // m from the way
        double off_t = 0.0;   // since when
        double find_t = -10.0;
        int to_stop = -1;     // (a trip without a track: the stop the way leads to)
        bool lost = false;
        // the street's limit
        double limit_t = -10.0;
        float limit = 0.f, kmh = 0.f, turn = 0.f, reach = 0.f;
        bool mph = false; // (the sign there is in miles)
        bool first = true;
        double ms_sum = 0.0, ms_max = 0.0;
        int ms_n = 0;
        std::vector<ImVec2> line;
    } minimap;

    // points of a line that turn it by `tol` m or more, and its ends
    const auto mini_thin = [](const auto& get, std::size_t n, float tol, std::vector<ImVec2>& out) {
        if (n == 0) return;
        out.push_back(get(0));
        std::size_t from = 0;
        for (std::size_t k = 2; k < n; ++k) {
            const ImVec2 a = get(from), b = get(k);
            const float dx = b.x - a.x, dy = b.y - a.y, l = (std::max)(std::hypot(dx, dy), 1e-3f);
            float off = 0.f;
            for (std::size_t m = from + 1; m < k; m += (std::max)(std::size_t{1}, (k - from) / 6)) {
                const ImVec2 q = get(m);
                off = (std::max)(off, std::fabs((q.x - a.x) * dy - (q.y - a.y) * dx) / l);
            }
            if (off > tol || k - from > 60) {
                out.push_back(get(k - 1));
                from = k - 1;
            }
        }
        if (n > 1) out.push_back(get(n - 1));
    };

    std::function<const float*()> minimap_walker = [] { return static_cast<const float*>(nullptr); }; // x, y, heading (mod_play_mode)
    auto minimap_read_roads = [&](float x, float y, double now) -> bool {
        const bool rails = bus_drive_active && omsi_bus && omsi_bus->oo && oo_is_rail(omsi_bus->oo) != 0;
        const bool moved = std::hypot(x - minimap.cx, y - minimap.cy) > 100.f || minimap.ox != tile_ox || minimap.oy != tile_oy || minimap.rails != rails;
        const bool grown = minimap.n_obj != edit_objects.size() || minimap.n_spl != edit_splines.size();
        if (!moved && !grown && !minimap.more) return false;
        if (now - minimap.t < (moved || minimap.more ? 0.25 : 1.0)) return false; // (more: the crossings come after the roads, a few at a time)
        minimap.t = now;
        AiNet keep = std::move(ai_net);
        ai_net = AiNet{};
        ai_build_quiet = true;
        if (minimap.rails != rails) minimap.same_net = false;
        ai_build_rails = minimap.rails = rails;
        ai_build_most = 600;
        ai_build(x, y);
        ai_build_most = 0;
        ai_build_quiet = ai_build_rails = false;
        // (while tiles come in the net has holes for a moment: what was there stays until the new one is whole)
        const bool whole = !ai_build_more && !ai_net.paths.empty();
        if (whole || minimap.net.paths.empty() || now - minimap.whole_t > 15.0 || !minimap.same_net) minimap.net = std::move(ai_net), minimap.same_net = true;
        else minimap.held = true;
        if (whole) minimap.held = false, minimap.whole_t = now;
        const bool held = std::exchange(minimap.held, false);
        ai_net = std::move(keep);
        minimap.more = ai_build_more || held;
        minimap.cx = x;
        minimap.cy = y;
        minimap.ox = tile_ox;
        minimap.oy = tile_oy;
        minimap.n_obj = edit_objects.size();
        minimap.n_spl = edit_splines.size();
        if (held) return false;
        minimap.roads.clear();
        minimap.roads.reserve(minimap.net.paths.size());
        for (const auto& p : minimap.net.paths) {
            if (p.pts.size() < 2) continue;
            MiniRoad r;
            r.width = (std::clamp)(p.width, 2.5f, 8.f);
            mini_thin([&](std::size_t k) { return ImVec2(p.pts[k][0], p.pts[k][1]); }, p.pts.size(), 0.4f, r.pts);
            r.x0 = r.x1 = r.pts[0].x;
            r.y0 = r.y1 = r.pts[0].y;
            for (const ImVec2& q : r.pts) {
                r.x0 = (std::min)(r.x0, q.x);
                r.x1 = (std::max)(r.x1, q.x);
                r.y0 = (std::min)(r.y0, q.y);
                r.y1 = (std::max)(r.y1, q.y);
            }
            minimap.roads.push_back(std::move(r));
        }
        if (!minimap.more) {
            static std::size_t s_said = 0;
            const auto crossings = static_cast<std::size_t>(std::count_if(minimap.net.paths.begin(), minimap.net.paths.end(), [](const AiPath& p) { return p.from_object; }));
            if (crossings != s_said) log::info("minimap: " + std::to_string(minimap.roads.size()) + " lanes, " + std::to_string(crossings) + " of them over crossings");
            s_said = crossings;
        }
        return true;
    };

    // one lane more on the way
    auto nav_add = [&](const AiLane& l, std::size_t from_pt, int entry, bool detour, bool gap) {
        const auto& p = minimap.net.paths[static_cast<std::size_t>(l.path)];
        const std::size_t n = p.pts.size();
        for (std::size_t k = from_pt; k < n; ++k) {
            const auto& q = p.pts[l.rev ? n - 1 - k : k];
            NavPt a;
            a.x = q[0], a.y = q[1], a.entry = entry, a.cross = p.from_object, a.detour = detour;
            if (!minimap.way.empty()) {
                const auto& b = minimap.way.back();
                const float d = std::hypot(a.x - b.x, a.y - b.y);
                if (d < 0.05f) continue;
                a.s = b.s + d;
                a.gap = k == from_pt && (gap || d > 12.f);
            }
            minimap.way.push_back(a);
        }
    };
    // The trip's track as far as the map is loaded, from entry `from` on
    auto nav_add_track = [&](int from, const std::unordered_map<std::int64_t, int>& where) {
        const auto& es = minimap.lanes;
        bool gap = false;
        for (int i = (std::max)(from, 0); i < static_cast<int>(es.size()); ++i) {
            const auto it = where.find((static_cast<std::int64_t>(es[static_cast<std::size_t>(i)].first) << 16) ^ es[static_cast<std::size_t>(i)].second);
            if (it == where.end()) {
                gap = !minimap.way.empty();
                continue;
            }
            const auto& p = minimap.net.paths[static_cast<std::size_t>(it->second)];
            if (p.pts.size() < 2) continue;
            bool rev = p.dir == 1;
            if (p.dir == 2 && !minimap.way.empty()) {
                const auto& e = minimap.way.back();
                rev = std::hypot(p.pts.back()[0] - e.x, p.pts.back()[1] - e.y) < std::hypot(p.pts.front()[0] - e.x, p.pts.front()[1] - e.y);
            }
            nav_add(AiLane{it->second, rev}, 0, i, false, gap);
            gap = false;
        }
    };
    auto nav_find_turns = [&]() {
        auto& w = minimap.way;
        minimap.turns.clear();
        const auto heading = [&](std::size_t a, std::size_t b) { return std::atan2(w[b].x - w[a].x, w[b].y - w[a].y) * 57.29578f; };
        for (std::size_t i = 1; i < w.size(); ++i) {
            if (!w[i].cross || w[i].gap) continue;
            std::size_t e = i;
            while (e + 1 < w.size() && !w[e + 1].gap && w[e + 1].cross) ++e;
            std::size_t a = i, b = e; // 4 m before and after the crossing
            while (a > 0 && !w[a].gap && w[i].s - w[a].s < 4.f) --a;
            while (b + 1 < w.size() && !w[b + 1].gap && w[b].s - w[e].s < 4.f) ++b;
            const std::size_t a2 = (std::min)(a + 3, e), b2 = b > i + 3 ? b - 3 : i;
            if (a2 > a && b > b2) {
                const float d = std::remainder(heading(b2, b) - heading(a, a2), 360.f);
                if (std::fabs(d) > 28.f) minimap.turns.push_back({w[i].s, d});
            }
            i = e;
        }
    };
    // How far along the way the bus is; its distance from it
    auto nav_locate = [&](float x, float y, float heading_deg) {
        auto& w = minimap.way;
        minimap.off = 1e9f;
        if (w.empty()) return;
        minimap.at = (std::min)(minimap.at, w.size() - 1);
        const float h = heading_deg * 3.14159265f / 180.f, fx = std::sin(h), fy = std::cos(h), s0 = w[minimap.at].s;
        const auto look = [&](std::size_t from, std::size_t to, bool turned) {
            std::size_t best = w.size();
            float bd = 1e9f;
            for (std::size_t k = from; k < to; ++k) {
                const float d = std::hypot(w[k].x - x, w[k].y - y);
                if (d >= bd) continue;
                if (turned && k + 1 < w.size() && !w[k + 1].gap && (w[k + 1].x - w[k].x) * fx + (w[k + 1].y - w[k].y) * fy < 0.f) continue;
                bd = d;
                best = k;
            }
            if (best < w.size()) minimap.at = best, minimap.off = bd;
        };
        std::size_t a = minimap.at, b = minimap.at;
        while (a > 0 && s0 - w[a].s < 25.f) --a;
        while (b < w.size() && w[b].s - s0 < 150.f) ++b;
        look(a, b, false);
        if (minimap.off > 25.f) { // (put down somewhere else, or the way read again)
            const std::size_t was = minimap.at;
            const float off = minimap.off;
            look(0, w.size(), true);
            if (minimap.off > 25.f && off < minimap.off) minimap.at = was, minimap.off = off;
        }
        if (minimap.off <= 25.f && !w[minimap.at].detour) minimap.entry = (std::max)(minimap.entry, w[minimap.at].entry);
    };
    // The way: the track from where the bus is; away from it - or without one - the shortest way on the streets to what is
    // left of it, or to the next stop
    auto nav_make_way = [&](const omsi::duty::View& v, float x, float y, float heading_deg, bool search) {
        minimap.way.clear();
        minimap.turns.clear();
        minimap.at = 0;
        minimap.lost = false;
        minimap.lost = v.active;
        if (!v.active || minimap.net.paths.empty()) return;
        minimap.lost = false;
        std::unordered_map<std::int64_t, int> where;
        where.reserve(minimap.net.paths.size());
        for (std::size_t i = 0; i < minimap.net.paths.size(); ++i)
            where.emplace((static_cast<std::int64_t>(minimap.net.paths[i].owner) << 16) ^ minimap.net.paths[i].path_index, static_cast<int>(i));
        const omsi::duty::Stop* stop = v.next_stop >= 0 && v.next_stop < static_cast<int>(v.stops.size()) ? &v.stops[static_cast<std::size_t>(v.next_stop)] : nullptr;
        minimap.to_stop = v.next_stop;
        const bool lanes = !minimap.lanes.empty();
        if (lanes && !search) {
            nav_add_track((std::max)(0, minimap.entry - 3), where);
            nav_find_turns();
            minimap.lost = minimap.way.empty(); // (none of it loaded here)
            return;
        }
        // where to: lanes of the track still ahead, else those that pass the stop
        std::unordered_map<int, int> goals; // path -> entry
        if (lanes) {
            const auto& es = minimap.lanes;
            for (int i = static_cast<int>(es.size()) - 1; i >= minimap.entry; --i)
                if (const auto it = where.find((static_cast<std::int64_t>(es[static_cast<std::size_t>(i)].first) << 16) ^ es[static_cast<std::size_t>(i)].second); it != where.end())
                    goals[it->second] = i;
        } else if (stop && stop->exact) {
            for (std::size_t i = 0; i < minimap.net.paths.size(); ++i)
                for (const auto& q : minimap.net.paths[i].pts)
                    if (std::hypot(q[0] - stop->x, q[1] - stop->y) < 7.f) {
                        goals[static_cast<int>(i)] = 0;
                        break;
                    }
        }
        // (the story's goal beyond what is loaded: as near to it as the streets here lead)
        const bool towards = goals.empty() && !lanes && stop && stop->exact && v.trip.empty();
        float nearest = 1e9f;
        std::swap(ai_net, minimap.net); // (ai_next and ai_lane_at read ai_net)
        std::size_t start_pt = 0;
        const AiLane start = goals.empty() && !towards ? AiLane{} : ai_lane_at(x, y, heading_deg, start_pt);
        std::vector<AiLane> seq;
        if (start.path >= 0) {
            const auto key = [](const AiLane& l) { return l.path * 2 + (l.rev ? 1 : 0); };
            std::unordered_map<int, std::pair<float, int>> seen; // lane -> cost, the one before
            using QE = std::pair<float, int>;
            std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
            seen[key(start)] = {0.f, -1};
            q.push({0.f, key(start)});
            int end = -1;
            while (!q.empty()) {
                const auto [d, k] = q.top();
                q.pop();
                if (d > seen[k].first) continue;
                const AiLane cur{k / 2, (k & 1) != 0};
                const auto& cp = ai_net.paths[static_cast<std::size_t>(cur.path)];
                if (goals.count(cur.path) && (!lanes || cur.rev == (cp.dir == 1) || cp.dir == 2)) {
                    end = k;
                    break;
                }
                if (towards && !cp.pts.empty()) {
                    const auto& last = cur.rev ? cp.pts.front() : cp.pts.back();
                    if (const float m = std::hypot(last[0] - stop->x, last[1] - stop->y); m < nearest) nearest = m, end = k;
                }
                const float nd = d + static_cast<float>(cp.pts.size());
                if (nd > 3000.f) continue;
                for (const auto& nx : ai_next(cur)) {
                    const int nk = key(nx);
                    const auto it = seen.find(nk);
                    if (it != seen.end() && it->second.first <= nd) continue;
                    seen[nk] = {nd, k};
                    q.push({nd, nk});
                }
            }
            for (int k = end; k >= 0; k = seen[k].second) seq.push_back(AiLane{k / 2, (k & 1) != 0});
            std::reverse(seq.begin(), seq.end());
        }
        std::swap(ai_net, minimap.net);
        if (seq.empty()) {
            minimap.lost = true;
            if (lanes) nav_add_track((std::max)(0, minimap.entry - 3), where); // (the way to come back to)
        } else {
            const int join = goals[seq.back().path];
            for (std::size_t i = 0; i < seq.size(); ++i) nav_add(seq[i], i == 0 ? start_pt : 0, join, lanes, false);
            if (lanes) nav_add_track(join + 1, where);
        }
        nav_find_turns();
    };

    // (true: a setting of it was changed by hand)
    auto minimap_frame = [&]() -> bool {
        auto& g = panel.imgui_state().gfx;
        const bool foot = play_shared.on && coop_walk_active_ref(); // (playing, whoever walks has it too)
        if (!g.minimap || (!foot && (!omsi_bus || !bus_drive_active))) return false;
        const float* const me = minimap_walker();
        if (foot && !me) return false;
        const OmsiBusInst* const ride = foot ? nullptr : omsi_bus.get();
        const auto t0 = std::chrono::steady_clock::now();
        const double now = glfwGetTime();
        const float x = ride ? ride->x : me[0], y = ride ? ride->y : me[1], head = ride ? ride->heading_deg : me[2], frame_dt = ImGui::GetIO().DeltaTime;
        omsi::duty::View duty = omsi::duty::current();
        if (!duty.active && story_shared.goal) { // (the story's customer or parcel: one stop, by the streets)
            duty = {};
            duty.active = true;
            duty.next_stop = 0;
            duty.destination = story_shared.name;
            duty.gen = (std::uint64_t{1} << 63) | story_shared.gen;
            omsi::duty::Stop s{};
            s.name = story_shared.name;
            s.x = static_cast<float>(story_shared.wx - tile_ox);
            s.y = static_cast<float>(story_shared.wy - tile_oy);
            s.z = story_shared.z;
            s.has_pos = s.exact = true;
            duty.stops.push_back(std::move(s));
        }
        const bool to_goal = duty.active && duty.trip.empty() && story_shared.goal;
        // another trip, or another bus
        bool fresh = false;
        if (minimap.trip_gen != duty.gen || minimap.bus != (ride ? static_cast<const void*>(ride->oo) : nullptr)) {
            if (minimap.trip_gen != duty.gen) {
                minimap.entry = 0;
                minimap.lanes.clear();
                if (duty.active && !to_goal) {
                    minimap.lanes = trip_lanes(duty.trip);
                    if (std::none_of(minimap.lanes.begin(), minimap.lanes.end(), [](const auto& e) { return e.second >= 0; })) minimap.lanes.clear();
                    log::info("navigator: trip '" + duty.trip + "', " + std::to_string(minimap.lanes.size()) + " lanes, " + std::to_string(duty.stops.size()) + " stops");
                }
            }
            minimap.trip_gen = duty.gen;
            minimap.bus = ride ? static_cast<const void*>(ride->oo) : nullptr;
            minimap.off_t = 0.0;
            minimap.limit_t = -10.0;
            fresh = true;
        }
        // (the map's middle has moved to another tile: all there is moves along, not only what is read next)
        if (!minimap.roads.empty() && (minimap.ox != tile_ox || minimap.oy != tile_oy) && minimap.cx < 1e8f) {
            const float dx = minimap.ox - tile_ox, dy = minimap.oy - tile_oy;
            for (auto& r : minimap.roads) {
                for (ImVec2& q : r.pts) q.x += dx, q.y += dy;
                r.x0 += dx, r.x1 += dx, r.y0 += dy, r.y1 += dy;
            }
            for (auto& q : minimap.way) q.x += dx, q.y += dy;
            for (auto& p : minimap.net.paths)
                for (auto& q : p.pts) q[0] += dx, q[1] += dy;
            minimap.cx += dx, minimap.cy += dy, minimap.ox = tile_ox, minimap.oy = tile_oy;
        }
        if (minimap_read_roads(x, y, now)) fresh = true;
        if (!duty.active) {
            minimap.way.clear();
            minimap.turns.clear();
            minimap.lost = false;
        } else {
            const bool by_street = minimap.lanes.empty();
            if (by_street && minimap.to_stop != duty.next_stop) fresh = true;
            if (fresh) nav_make_way(duty, x, y, head, by_street || (!minimap.way.empty() && minimap.way[(std::min)(minimap.at, minimap.way.size() - 1)].detour));
            nav_locate(x, y, head);
            if (minimap.off > 25.f) {
                if (minimap.off_t == 0.0) minimap.off_t = now;
                // off the way for 2 s: another one, looked for every 3 s at most
                if (now - minimap.off_t > 2.0 && now - minimap.find_t > 3.0) {
                    minimap.find_t = now;
                    nav_make_way(duty, x, y, head, true);
                    nav_locate(x, y, head);
                    static int s_told = 0;
                    if (s_told++ < 20) log::info("navigator: way looked for again, " + std::to_string(minimap.way.size()) + " points, " +
                              std::to_string(minimap.turns.size()) + " turns" + (minimap.lost ? ", none from here" : ""));
                }
            } else {
                minimap.off_t = 0.0;
            }
        }
        OoStatus bst{};
        if (ride && ride->oo) oo_status(ride->oo, &bst);
        minimap.kmh = std::fabs(bst.speed_kmh);
        if (foot) minimap.limit = 0.f;
        else if (now - minimap.limit_t > 0.5) {
            minimap.limit_t = now;
            std::swap(ai_net, minimap.net);
            std::size_t pt = 0;
            const AiLane l = ai_lane_at(x, y, head, pt);
            // (over a crossing, whose paths have none, the street's before it stays)
            if (l.path >= 0 && (ai_net.paths[static_cast<std::size_t>(l.path)].speed_limit > 0.f || !ai_net.paths[static_cast<std::size_t>(l.path)].from_object))
            {
                const float v = ai_net.paths[static_cast<std::size_t>(l.path)].speed_limit, m = v / 1.609344f;
                minimap.mph = v > 0.f && std::fabs(m - std::round(m / 5.f) * 5.f) < 0.05f && std::fabs(v - std::round(v / 5.f) * 5.f) > 0.05f; // (30 mph is 48.28)
                minimap.limit = minimap.mph ? v : std::round(v / 5.f) * 5.f; // (some maps say 28 or 47 for the AI)
            }
            std::swap(ai_net, minimap.net);
        }

        // --- what it says
        const bool trip = duty.active && !duty.stops.empty();
        const auto stop_no = [&](int i) { return trip && i >= 0 && i < static_cast<int>(duty.stops.size()) ? &duty.stops[static_cast<std::size_t>(i)] : nullptr; };
        const auto after = [&](int i) {
            for (++i; stop_no(i) && !stop_no(i)->stops;) ++i;
            return i;
        };
        const int here_i = trip && duty.at_stop ? duty.next_stop : -1, next_i = here_i >= 0 ? after(here_i) : trip ? duty.next_stop : -1;
        const omsi::duty::Stop *here = stop_no(here_i), *next = stop_no(next_i), *later = here ? nullptr : stop_no(after(next_i));
        const float s_bus = minimap.way.empty() ? 0.f : minimap.way[minimap.at].s;
        float to_next = -1.f;
        bool about = false;
        if (next && next->has_pos) {
            float bd = 25.f;
            for (std::size_t k = minimap.at; k < minimap.way.size() && next->exact; ++k) {
                if (k > minimap.at && minimap.way[k].gap) break;
                const float d = std::hypot(minimap.way[k].x - next->x, minimap.way[k].y - next->y);
                if (d < bd) bd = d, to_next = minimap.way[k].s - s_bus;
                else if (bd < 12.f && d > bd + 30.f) break;
            }
            if (to_next < 0.f) to_next = std::hypot(next->x - x, next->y - y), about = true;
        }
        const NavTurn* turn = nullptr;
        for (const auto& q : minimap.turns)
            if (q.s > s_bus + 1.f && !minimap.lost) {
                turn = &q;
                break;
            }
        const auto how_far = [](char* out, std::size_t cap, float m, bool approx) {
            const char* w = approx ? "~" : "";
            if (m < 95.f) std::snprintf(out, cap, "%s%d m", w, static_cast<int>(m / 5.f + 0.5f) * 5);
            else if (m < 995.f) std::snprintf(out, cap, "%s%d m", w, static_cast<int>(m / 10.f + 0.5f) * 10);
            else std::snprintf(out, cap, "%s%.1f km", w, static_cast<double>(m) / 1000.0);
        };

        float area[4];
        ui::free_picture(area); // (beside the panels, not under them)
        const ImVec2 at0(area[0], area[1]), all(area[2], area[3]);
        const float unit = ImGui::GetFontSize(), side = (std::clamp)(g.minimap_px, 140.f, (std::max)(140.f, (std::min)(all.x, all.y) * 0.7f));
        const float top_h = trip ? unit * 3.1f : 0.f, bottom_h = trip ? unit * (later || here ? 3.7f : 2.2f) : 0.f;
        const float high = (std::min)(side + top_h + bottom_h, (std::max)(all.y, 140.f));
        const ImVec2 room((std::max)(all.x - side, 1.f), (std::max)(all.y - high, 1.f));
        ImGui::SetNextWindowPos(ImVec2(story_shared.phone_x > 0.f ? (std::max)(at0.x, (std::min)(at0.x + g.minimap_x * room.x, story_shared.phone_x - side - 12.f)) : at0.x + g.minimap_x * room.x, at0.y + g.minimap_y * room.y));
        ImGui::SetNextWindowSize(ImVec2(side, high));
        // driving with the mouse, the cursor is the wheel and the pedals: the map lets it through
        const bool hands_off = mouse_drive.on && !autopilot.on && !sim_paused;
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse;
        if (hands_off) flags |= ImGuiWindowFlags_NoInputs;
        bool changed = false;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
        if (ImGui::Begin("###feditor_minimap", nullptr, flags)) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImFont* plain = ImGui::GetFont();
            ImFont* strong = ui::ui_font_strong() ? ui::ui_font_strong() : plain;
            const ImVec2 a = ImGui::GetWindowPos(), b(a.x + side, a.y + high);
            const ImVec2 ma(a.x, a.y + top_h), mb(b.x, b.y - bottom_h);
            const float map_h = mb.y - ma.y, round = unit * 0.7f, pad = unit * 0.7f;
            const ImU32 kDark = IM_COL32(17, 20, 26, 238), kText = IM_COL32(240, 243, 248, 255), kSoft = IM_COL32(158, 168, 184, 255),
                        kBlue = IM_COL32(58, 141, 255, 255), kYellow = IM_COL32(255, 205, 64, 255);
            // (text cut to the room there is)
            const auto put = [&](ImFont* f, float size, ImVec2 p, float most, ImU32 col, const char* s) {
                const ImVec4 clip(p.x, p.y - 2.f, p.x + most, p.y + size * 1.5f);
                dl->AddText(f, size, p, col, s, nullptr, 0.f, &clip);
            };
            dl->AddRectFilled(ImVec2(a.x + 2.f, a.y + 3.f), ImVec2(b.x + 2.f, b.y + 4.f), IM_COL32(0, 0, 0, 70), round);
            dl->AddRectFilled(a, b, kDark, round);

            // --- the map
            const ImVec2 mid(ma.x + side * 0.5f, ma.y + map_h * 0.68f); // (more of what lies ahead)
            const float want_reach = (std::clamp)(g.minimap_m, 60.f, 450.f) * (1.f + (std::min)(minimap.kmh, 90.f) / 110.f); // (faster: further)
            if (minimap.reach <= 0.f) minimap.reach = want_reach;
            minimap.reach += (want_reach - minimap.reach) * (1.f - std::exp(-frame_dt / 0.8f));
            const float k = side * 0.5f / minimap.reach, far_m = minimap.reach * 2.f;
            const float want = head * 3.14159265f / 180.f;
            minimap.turn = minimap.first ? want : minimap.turn + std::remainder(want - minimap.turn, 6.2831853f) * (1.f - std::exp(-frame_dt / 0.15f));
            minimap.first = false;
            const float sn = std::sin(minimap.turn), cs = std::cos(minimap.turn);
            const auto to = [&](float wx, float wy) {
                const float dx = wx - x, dy = wy - y;
                return ImVec2(mid.x + (dx * cs - dy * sn) * k, mid.y - (dx * sn + dy * cs) * k);
            };
            dl->PushClipRect(ImVec2(ma.x + 1.f, ma.y + 1.f), ImVec2(mb.x - 1.f, mb.y - 1.f), true);
            const auto draw_roads = [&](float more_px, ImU32 col) {
                for (const auto& r : minimap.roads) {
                    if (r.x0 > x + far_m || r.x1 < x - far_m || r.y0 > y + far_m || r.y1 < y - far_m) continue;
                    minimap.line.clear();
                    for (const ImVec2& q : r.pts) minimap.line.push_back(to(q.x, q.y));
                    dl->AddPolyline(minimap.line.data(), static_cast<int>(minimap.line.size()), col, ImDrawFlags_None, (std::max)((r.width + 0.8f) * k, 2.f) + more_px);
                }
            };
            draw_roads(2.5f, IM_COL32(9, 11, 15, 255));
            draw_roads(0.f, IM_COL32(92, 101, 117, 255));
            // the way: what is behind the bus dimmed, ahead bright with a light edge
            const auto draw_way = [&](std::size_t from, std::size_t until, float px, ImU32 col) {
                for (std::size_t i = from; i < until;) {
                    std::size_t e = i + 1;
                    while (e < until && !minimap.way[e].gap && minimap.way[e].detour == minimap.way[i].detour) ++e;
                    const std::size_t take = e < until && !minimap.way[e].gap ? e - i + 1 : e - i;
                    minimap.line.clear();
                    mini_thin([&](std::size_t q) { return ImVec2(minimap.way[i + q].x, minimap.way[i + q].y); }, take, 0.5f, minimap.line);
                    for (ImVec2& q : minimap.line) q = to(q.x, q.y);
                    if (minimap.line.size() > 1) dl->AddPolyline(minimap.line.data(), static_cast<int>(minimap.line.size()), col, ImDrawFlags_None, px);
                    i = e;
                }
            };
            if (minimap.way.size() > 1) {
                const float px = (std::max)(4.2f * k, unit * 0.36f);
                std::size_t from = minimap.at, until = minimap.at;
                while (from > 0 && s_bus - minimap.way[from].s < far_m) --from;
                while (until < minimap.way.size() && minimap.way[until].s - s_bus < far_m * 2.f) ++until;
                draw_way(from, (std::min)(minimap.at + 1, until), px * 0.8f, IM_COL32(74, 98, 134, 255));
                draw_way(minimap.at, until, px + 3.f, IM_COL32(205, 226, 255, 255));
                draw_way(minimap.at, until, px, minimap.lost ? IM_COL32(120, 140, 170, 255) : kBlue);
            }
            // the stops about, each a little sign with a bus (the trip's own are drawn over them)
            // (on a trip only its own: the ones across the street bear the same names. Without one, those of one's own side)
            if (foot || (play_shared.on && !trip))
                for (const auto& st : people.stops) {
                    if (!foot && std::fabs(std::remainder(static_cast<float>(st.s.heading) - head, 360.f)) > 120.f && std::hypot(st.s.x - x, st.s.y - y) < 150.0) continue;
                    const float wx = static_cast<float>(st.s.x), wy = static_cast<float>(st.s.y);
                    if (std::fabs(wx - x) > far_m || std::fabs(wy - y) > far_m) continue;
                    const ImVec2 q = to(wx, wy);
                    if (q.x < ma.x + 4.f || q.x > mb.x - 4.f || q.y < ma.y + 4.f || q.y > mb.y - 4.f) continue;
                    const float h = unit * 0.46f;
                    const ImU32 ink = IM_COL32(255, 255, 255, 255), back = IM_COL32(28, 108, 214, 255);
                    dl->AddRectFilled(ImVec2(q.x - h - 1.5f, q.y - h - 1.5f), ImVec2(q.x + h + 1.5f, q.y + h + 1.5f), ink, h * 0.5f);
                    dl->AddRectFilled(ImVec2(q.x - h, q.y - h), ImVec2(q.x + h, q.y + h), back, h * 0.4f);
                    dl->AddRectFilled(ImVec2(q.x - h * 0.58f, q.y - h * 0.62f), ImVec2(q.x + h * 0.58f, q.y + h * 0.42f), ink, h * 0.2f);
                    dl->AddRectFilled(ImVec2(q.x - h * 0.42f, q.y - h * 0.42f), ImVec2(q.x + h * 0.42f, q.y - h * 0.02f), back);
                    dl->AddCircleFilled(ImVec2(q.x - h * 0.32f, q.y + h * 0.5f), h * 0.17f, ink);
                    dl->AddCircleFilled(ImVec2(q.x + h * 0.32f, q.y + h * 0.5f), h * 0.17f, ink);
                }
            for (int i = 0; trip && i < static_cast<int>(duty.stops.size()); ++i) {
                const auto& s = duty.stops[static_cast<std::size_t>(i)];
                if (!s.has_pos || !s.exact || !s.stops) continue;
                const ImVec2 q = to(s.x, s.y);
                if (q.x < ma.x - 12.f || q.x > mb.x + 12.f || q.y < ma.y - 12.f || q.y > mb.y + 12.f) continue;
                const bool is_next = i == next_i || i == here_i, past = i < (here_i >= 0 ? here_i : next_i);
                const float r = unit * (is_next ? 0.46f : 0.3f);
                if (is_next) dl->AddCircleFilled(q, r + 5.f + 2.f * static_cast<float>(std::sin(now * 4.0)), IM_COL32(255, 205, 64, 60));
                dl->AddCircleFilled(q, r + 2.f, IM_COL32(12, 14, 18, 255));
                dl->AddCircleFilled(q, r, past ? IM_COL32(120, 128, 142, 255) : is_next ? kYellow : IM_COL32(250, 251, 253, 255));
                if (i + 1 == static_cast<int>(duty.stops.size())) dl->AddCircleFilled(q, r * 0.45f, IM_COL32(12, 14, 18, 255)); // (the last one)
                if (is_next && bus_alighting > 0) { // somebody wants to get off there: a bell
                    const ImVec2 c(q.x + r * 1.9f, q.y - r * 1.9f);
                    const float e = unit * 0.52f;
                    dl->AddCircleFilled(c, e + 1.5f, IM_COL32(255, 255, 255, 255));
                    dl->AddCircleFilled(c, e, IM_COL32(214, 40, 40, 255));
                    dl->AddCircleFilled(ImVec2(c.x, c.y - e * 0.12f), e * 0.38f, IM_COL32(255, 255, 255, 255));
                    dl->AddTriangleFilled(ImVec2(c.x, c.y - e * 0.5f), ImVec2(c.x + e * 0.58f, c.y + e * 0.34f), ImVec2(c.x - e * 0.58f, c.y + e * 0.34f), IM_COL32(255, 255, 255, 255));
                    dl->AddCircleFilled(ImVec2(c.x, c.y + e * 0.52f), e * 0.16f, IM_COL32(255, 255, 255, 255));
                }
            }
            { // the bus: an arrow the way it faces
                const float r = unit * 0.66f;
                const ImVec2 tip(mid.x, mid.y - r * 1.25f), l(mid.x - r * 0.85f, mid.y + r * 0.85f), in(mid.x, mid.y + r * 0.35f), rr(mid.x + r * 0.85f, mid.y + r * 0.85f);
                dl->AddCircleFilled(mid, r * 1.75f, IM_COL32(255, 255, 255, 34));
                dl->AddTriangleFilled(tip, in, l, IM_COL32(222, 52, 46, 255));
                dl->AddTriangleFilled(tip, rr, in, IM_COL32(255, 98, 88, 255));
                const ImVec2 o[4] = {tip, rr, in, l};
                dl->AddPolyline(o, 4, IM_COL32(255, 255, 255, 245), ImDrawFlags_Closed, 1.8f);
            }
            { // north, on the edge
                const ImVec2 c(ma.x + side * 0.5f, ma.y + map_h * 0.5f);
                const float nx = -sn, ny = -cs, h = (std::min)((side * 0.5f - unit * 0.9f) / (std::max)(std::fabs(nx), 1e-3f), (map_h * 0.5f - unit * 0.9f) / (std::max)(std::fabs(ny), 1e-3f));
                const ImVec2 q(c.x + nx * h, c.y + ny * h), ts = plain->CalcTextSizeA(unit * 0.8f, FLT_MAX, 0.f, "N");
                dl->AddCircleFilled(q, unit * 0.58f, IM_COL32(12, 14, 18, 225));
                dl->AddText(plain, unit * 0.8f, ImVec2(q.x - ts.x * 0.5f, q.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 230), "N");
            }
            if (!foot) { // the speed, and the street's limit when it has one
                char t[16];
                std::snprintf(t, sizeof(t), "%d", static_cast<int>(minimap.kmh * (minimap.mph ? 0.6213712f : 1.f) + 0.5f));
                const bool fast = minimap.limit > 0.f && minimap.kmh > minimap.limit + 3.f;
                const float big = unit * 1.45f;
                const ImVec2 ts = strong->CalcTextSizeA(big, FLT_MAX, 0.f, t), us = plain->CalcTextSizeA(unit * 0.68f, FLT_MAX, 0.f, minimap.mph ? "mph" : "km/h");
                const float w = (std::max)((std::max)(ts.x, us.x) + unit * 0.9f, unit * 2.8f), h = unit * 2.45f;
                const ImVec2 p(ma.x + unit * 0.5f, mb.y - unit * 0.5f - h);
                dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), fast ? IM_COL32(176, 32, 30, 240) : IM_COL32(17, 20, 26, 225), unit * 0.45f);
                dl->AddText(strong, big, ImVec2(p.x + (w - ts.x) * 0.5f, p.y + unit * 0.1f), kText, t);
                dl->AddText(plain, unit * 0.68f, ImVec2(p.x + (w - us.x) * 0.5f, p.y + h - us.y - unit * 0.12f), fast ? kText : kSoft, minimap.mph ? "mph" : "km/h");
                if (minimap.limit > 0.f) {
                    std::snprintf(t, sizeof(t), "%d", static_cast<int>(minimap.limit * (minimap.mph ? 0.6213712f : 1.f) + 0.5f));
                    const float r = unit * 1.12f, fs = minimap.limit >= 99.5f ? unit * 0.85f : unit * 1.08f;
                    const ImVec2 c(p.x + w + r + unit * 0.35f, p.y + h - r), ls = strong->CalcTextSizeA(fs, FLT_MAX, 0.f, t);
                    dl->AddCircleFilled(c, r, IM_COL32(255, 255, 255, 255));
                    dl->AddCircle(c, r - unit * 0.12f, IM_COL32(214, 32, 32, 255), 0, unit * 0.25f);
                    dl->AddText(strong, fs, ImVec2(c.x - ls.x * 0.5f, c.y - ls.y * 0.5f), IM_COL32(20, 20, 22, 255), t);
                }
            }
            dl->PopClipRect();

            if (trip) {
                char t[160];
                // --- above: where to turn, the line and how late
                const float turn_m = turn ? turn->s - s_bus : -1.f;
                const bool stop_first = to_next >= 0.f && !about && (!turn || to_next < turn_m);
                const ImVec2 ic(a.x + pad + unit * 1.05f, a.y + top_h * 0.5f);
                {
                    // (lost: straight at the way, or at the next stop when nothing of the way is loaded)
                    float back = 0.f;
                    if (minimap.lost && (!minimap.way.empty() || (next && next->has_pos))) {
                        const float bx = minimap.way.empty() ? next->x : minimap.way[minimap.at].x, by = minimap.way.empty() ? next->y : minimap.way[minimap.at].y;
                        back = std::remainder(std::atan2(bx - x, by - y) - minimap.turn, 6.2831853f);
                    }
                    const float ang = minimap.lost ? (std::clamp)(back, -2.88f, 2.88f) : turn && !stop_first ? (std::clamp)(turn->deg, -165.f, 165.f) * 3.14159265f / 180.f : 0.f, l = unit * 0.95f, th = unit * 0.27f;
                    const ImVec2 foot(ic.x, ic.y + l), bend(ic.x, ic.y + (ang == 0.f ? 0.f : l * 0.05f)), d(std::sin(ang), -std::cos(ang)), end(bend.x + d.x * l * 0.75f, bend.y + d.y * l * 0.75f);
                    const ImU32 col = minimap.lost ? kSoft : kText;
                    const ImVec2 path[3] = {foot, bend, end};
                    dl->AddPolyline(path, 3, col, ImDrawFlags_None, th);
                    dl->AddCircleFilled(bend, th * 0.5f, col);
                    const ImVec2 n(-d.y, d.x);
                    dl->AddTriangleFilled(ImVec2(end.x + d.x * l * 0.5f, end.y + d.y * l * 0.5f), ImVec2(end.x + n.x * l * 0.45f, end.y + n.y * l * 0.45f), ImVec2(end.x - n.x * l * 0.45f, end.y - n.y * l * 0.45f), col);
                }
                // (the line, in its box)
                float right = b.x - pad;
                if (!duty.line.empty()) {
                    const ImVec2 ls = strong->CalcTextSizeA(unit, FLT_MAX, 0.f, duty.line.c_str());
                    const float w = (std::min)(ls.x, side * 0.3f) + unit * 0.8f;
                    dl->AddRectFilled(ImVec2(right - w, a.y + unit * 0.4f), ImVec2(right, a.y + unit * 1.65f), kYellow, unit * 0.3f);
                    put(strong, unit, ImVec2(right - w + unit * 0.4f, a.y + unit * 0.42f), w - unit * 0.6f, IM_COL32(20, 20, 22, 255), duty.line.c_str());
                    const int min_late = static_cast<int>(std::lround(duty.delay_s / 60.f));
                    if (duty.departure_s >= 0.0) {
                        if (min_late == 0) std::snprintf(t, sizeof(t), "%s", omsi::ui::i18n::tr_lit("a horario"));
                        else std::snprintf(t, sizeof(t), "%+d min", min_late);
                        const ImVec2 ds = plain->CalcTextSizeA(unit * 0.85f, FLT_MAX, 0.f, t);
                        dl->AddText(plain, unit * 0.85f, ImVec2(right - ds.x, a.y + unit * 1.8f), min_late >= 3 ? IM_COL32(255, 120, 104, 255) : min_late <= -2 ? kYellow : IM_COL32(112, 220, 140, 255), t);
                    }
                    right -= w;
                }
                const float tx = ic.x + unit * 1.45f, tw = right - tx - unit * 0.4f;
                const char* what = nullptr;
                t[0] = 0;
                if (duty.done) what = omsi::ui::i18n::tr_lit("Viaje terminado");
                else if (minimap.lost) {
                    if (!minimap.way.empty()) how_far(t, sizeof(t), std::hypot(minimap.way[minimap.at].x - x, minimap.way[minimap.at].y - y), true);
                    else if (next && next->has_pos) how_far(t, sizeof(t), std::hypot(next->x - x, next->y - y), true);
                    what = to_goal ? omsi::ui::i18n::tr_lit("Hacia el destino") : omsi::ui::i18n::tr_lit("Volvé al recorrido");
                }
                else if (turn && !stop_first) {
                    how_far(t, sizeof(t), turn_m, false);
                    const float d = std::fabs(turn->deg);
                    what = d > 150.f ? omsi::ui::i18n::tr_lit("Pegá la vuelta")
                           : turn->deg > 0.f ? (d < 50.f ? omsi::ui::i18n::tr_lit("Seguí por la derecha") : omsi::ui::i18n::tr_lit("Doblá a la derecha"))
                                             : (d < 50.f ? omsi::ui::i18n::tr_lit("Seguí por la izquierda") : omsi::ui::i18n::tr_lit("Doblá a la izquierda"));
                } else {
                    if (stop_first) how_far(t, sizeof(t), to_next, false);
                    what = omsi::ui::i18n::tr_lit("Seguí derecho");
                }
                if (t[0]) {
                    put(strong, unit * 1.4f, ImVec2(tx, a.y + unit * 0.35f), tw, kText, t);
                    put(plain, unit * 0.9f, ImVec2(tx, a.y + unit * 1.85f), tw, kSoft, what);
                } else {
                    put(strong, unit * 1.05f, ImVec2(tx, a.y + top_h * 0.5f - unit * 0.6f), tw, kText, what);
                }
                // --- below: the stops
                const auto row = [&](float ry, ImU32 dot, const char* tag, const omsi::duty::Stop* s, float m, bool approx, bool first_row) {
                    char far_t[24] = "";
                    if (m >= 0.f) how_far(far_t, sizeof(far_t), m, approx);
                    const float fs = first_row ? unit : unit * 0.88f;
                    const ImVec2 fts = strong->CalcTextSizeA(fs, FLT_MAX, 0.f, far_t);
                    dl->AddCircleFilled(ImVec2(a.x + pad + unit * 0.3f, ry + unit * 0.95f), unit * 0.27f, dot);
                    const float lx = a.x + pad + unit * 0.95f, lw = b.x - pad - lx - (far_t[0] ? fts.x + unit * 0.5f : 0.f);
                    put(plain, unit * 0.68f, ImVec2(lx, ry), lw, kSoft, tag);
                    put(first_row ? strong : plain, fs, ImVec2(lx, ry + unit * 0.68f), lw, first_row ? kText : kSoft, omsi::text::on_screen(s->name).c_str());
                    if (far_t[0]) dl->AddText(strong, fs, ImVec2(b.x - pad - fts.x, ry + unit * 0.68f), first_row ? kYellow : kSoft, far_t);
                };
                const float y0 = mb.y + unit * 0.2f;
                if (here) {
                    row(y0, IM_COL32(112, 220, 140, 255), omsi::ui::i18n::tr_lit("Parada actual"), here, -1.f, false, true);
                    if (next) row(y0 + unit * 1.75f, kYellow, omsi::ui::i18n::tr_lit("Siguiente"), next, to_next, about, false);
                } else if (next) {
                    row(y0, kYellow, omsi::ui::i18n::tr_lit("Próxima parada"), next, to_next, about, true);
                    if (later) row(y0 + unit * 1.75f, IM_COL32(120, 128, 142, 255), omsi::ui::i18n::tr_lit("Después"), later, -1.f, false, false);
                }
            }
            dl->AddRect(a, b, IM_COL32(255, 255, 255, 46), round, 0, 1.2f);

            if (!hands_off) {
                // by hand: drag it, its lower right corner for the size, the wheel for how much it shows
                const float grip = unit * 1.1f, most = (std::max)(140.f, (std::min)(all.x, all.y) * 0.7f);
                ImGui::SetCursorScreenPos(ImVec2(b.x - grip, b.y - grip));
                ImGui::InvisibleButton("##size", ImVec2(grip, grip));
                const bool sizing = ImGui::IsItemActive(), over_grip = ImGui::IsItemHovered() || sizing;
                if (over_grip) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
                if (ImGui::IsWindowHovered() || sizing)
                    dl->AddTriangleFilled(ImVec2(b.x - 5.f, b.y - grip), ImVec2(b.x - 5.f, b.y - 5.f), ImVec2(b.x - grip, b.y - 5.f), IM_COL32(255, 255, 255, over_grip ? 220 : 110));
                const ImVec2 md = ImGui::GetIO().MouseDelta;
                if (sizing && (md.x != 0.f || md.y != 0.f)) {
                    const float n = (std::clamp)(side + (md.x + md.y) * 0.5f, 140.f, most);
                    g.minimap_x = (std::clamp)((a.x - at0.x) / (std::max)(all.x - n, 1.f), 0.f, 1.f);
                    g.minimap_y = (std::clamp)((a.y - at0.y) / (std::max)(all.y - n - top_h - bottom_h, 1.f), 0.f, 1.f);
                    g.minimap_px = n;
                }
                changed |= ImGui::IsItemDeactivated();
                ImGui::SetCursorScreenPos(a);
                ImGui::InvisibleButton("##move", ImVec2(side, high - grip));
                if (ImGui::IsItemActive() && (md.x != 0.f || md.y != 0.f)) {
                    g.minimap_x = (std::clamp)((a.x + md.x - at0.x) / room.x, 0.f, 1.f);
                    g.minimap_y = (std::clamp)((a.y + md.y - at0.y) / room.y, 0.f, 1.f);
                }
                changed |= ImGui::IsItemDeactivated();
                if (ImGui::IsWindowHovered()) {
                    if (const float w = ImGui::GetIO().MouseWheel; w != 0.f) {
                        g.minimap_m = (std::clamp)(g.minimap_m * std::pow(0.85f, w), 60.f, 450.f);
                        changed = true;
                    }
                }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        minimap.ms_sum += ms;
        minimap.ms_max = (std::max)(minimap.ms_max, ms);
        if (++minimap.ms_n >= 1200) {
            log::info("minimap: " + std::to_string(minimap.ms_sum / minimap.ms_n) + " ms a frame, " + std::to_string(minimap.ms_max) + " at most, " +
                      std::to_string(minimap.roads.size()) + " lanes, way " + std::to_string(minimap.way.size()) + " points, " + std::to_string(minimap.turns.size()) + " turns");
            minimap.ms_sum = minimap.ms_max = 0.0;
            minimap.ms_n = 0;
        }
        return changed;
    };
