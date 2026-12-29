// Part of route_map_gen.cpp: the company's depot, where the line's buses come from in the morning and go back to at night.
// It stands where OpenStreetMap has a bus depot on the map, else in a quiet street near the terminals. From there to each
// place a line begins at, and from each it ends at, there is a way of its own (Route::depot), driven empty.

void Gen::add_depot() {
    struct End { // a way of the line: where it begins, where it ends
        int route = 0;
        std::size_t first = 0, last = 0; // steps of its first and last stop
    };
    std::vector<End> ends;
    std::set<int> starts, stops_at; // stops served already
    std::set<int> driven;
    const std::size_t lines = routes.size();
    for (std::size_t i = 0; i < lines; ++i) {
        const auto& r = routes[i];
        if (r.nearby || is_place(r.v) || r.stops.size() < 2) continue;
        ends.push_back({static_cast<int>(i), static_cast<std::size_t>(r.stops.front().first), static_cast<std::size_t>(r.stops.back().first)});
        for (const auto& s : r.steps)
            if (s.edge >= 0) driven.insert(s.edge);
    }
    if (ends.empty()) return;

    // the streets as a bus drives them: (edge, along or against it) -> the ones it may go on into
    const std::size_t N = net.edges.size() * 2;
    const auto open = [&](int e, bool fwd) {
        const auto& x = net.edges[static_cast<std::size_t>(e)];
        return !x.pieces.empty() && !x.inner && !x.cls.bike && (fwd ? x.cls.fwd : x.cls.back) > 0 && (fwd || !x.oneway);
    };
    std::vector<std::vector<int>> next(N), prev(N);
    for (std::size_t c = 0; c < net.clusters.size(); ++c) {
        const auto& cl = net.clusters[c];
        const auto join = [&](int a, bool af, int b, bool bf) {
            if (!open(a, af) || !open(b, bf)) return;
            next[static_cast<std::size_t>(a * 2 + af)].push_back(b * 2 + bf);
            prev[static_cast<std::size_t>(b * 2 + bf)].push_back(a * 2 + af);
        };
        if (cl.joint) {
            for (const int a : cl.edges)
                for (const int b : cl.edges)
                    if (a != b) join(a, net.edges[static_cast<std::size_t>(a)].b == static_cast<int>(c), b, net.edges[static_cast<std::size_t>(b)].a == static_cast<int>(c));
        } else if (c < inner.size()) {
            for (const auto& [f, t] : allowed_turns(net, static_cast<int>(c), inner[c], turns))
                if (f / 2 != t / 2) join(f / 2, f & 1, t / 2, !(t & 1));
        }
    }
    struct Reach {
        std::vector<double> d; // metres to the middle of nothing: as far as the end of the state's street
        std::vector<int> via;
    };
    const auto spread = [&](int from, const std::vector<std::vector<int>>& go) {
        Reach r{std::vector<double>(N, 1e18), std::vector<int>(N, -1)};
        std::set<std::pair<double, int>> todo{{0.0, from}};
        r.d[static_cast<std::size_t>(from)] = 0;
        while (!todo.empty()) {
            const auto [d, s] = *todo.begin();
            todo.erase(todo.begin());
            if (d > (opt.edits.depot.size() >= 2 ? 40000 : 9000)) break;
            for (const int t : go[static_cast<std::size_t>(s)]) {
                const double q = d + net.edges[static_cast<std::size_t>(t / 2)].length + 25;
                auto& had = r.d[static_cast<std::size_t>(t)];
                if (q >= had) continue;
                todo.erase({had, t});
                had = q, r.via[static_cast<std::size_t>(t)] = s;
                todo.insert({q, t});
            }
        }
        return r;
    };
    std::vector<Reach> to_start, from_end;
    for (const auto& e : ends) {
        const auto& st = routes[static_cast<std::size_t>(e.route)].steps;
        const auto &a = st[e.first], &b = st[e.last];
        to_start.push_back(spread(a.edge * 2 + a.fwd, prev));
        from_end.push_back(spread(b.edge * 2 + b.fwd, next));
        driven.insert(a.edge), driven.insert(b.edge);
    }

    // the one chosen in the preview: its street, whichever way every terminal is reached from
    // (a yard with one gate: the bus comes in the other way of the street from the one it leaves by. A terminal no way
    // leads to goes without: the others keep theirs)
    int chosen = -1, home_in = -1;
    const auto way_cost = [&](std::size_t out, std::size_t in) {
        double sum = 0;
        for (std::size_t i = 0; i < ends.size(); ++i)
            for (const double d : {to_start[i].d[out], from_end[i].d[in]}) sum += d < 1e17 ? d : 1e8;
        return sum;
    };
    if (const auto& w = opt.edits.depot; w.size() >= 2) {
        double least = 1e30;
        for (std::size_t s = 0; s < N; ++s) {
            const auto& e = net.edges[s / 2];
            if (!open(static_cast<int>(s / 2), s & 1) || e.length < 14) continue;
            const auto a = std::find(e.osm.begin(), e.osm.end(), w[0]), b = std::find(e.osm.begin(), e.osm.end(), w[1]);
            if (a == e.osm.end() || b == e.osm.end()) continue;
            TileKey k;
            const V2d mid = spot(e, e.length * 0.5).p;
            fr.tile_of(mid, k.first, k.second);
            if (!tile_order.count(k)) continue;
            for (const std::size_t in : {s, s ^ 1}) {
                if (in != s && !open(static_cast<int>(in / 2), in & 1)) continue;
                const double sum = way_cost(s, in) + (in != s ? 400 : 0);
                if (sum < least) least = sum, chosen = static_cast<int>(s), home_in = static_cast<int>(in);
            }
        }
        if (least >= 1e8 * 2.0 * static_cast<double>(ends.size())) chosen = home_in = -1;
        log::info("routegen depot: chosen street " + std::string(chosen < 0 ? "not reached" : home_in != chosen ? "left and entered by the same gate" : "driven through") + ", " + std::to_string(static_cast<int>(least / 1e8)) + " ways missing");
        if (chosen < 0) job.note(tr_lit("Desde ese depósito no se llega a la línea por las calles que hay: elegí otra calle o ampliá el radio."));
    }

    // the depots the map knows
    std::vector<V2d> known;
    const auto is_depot = [](const Tags& t) {
        return tag(t, "amenity") == "bus_depot" || tag(t, "landuse") == "depot" || tag(t, "industrial") == "bus_depot" || tag(t, "industrial") == "depot" || tag(t, "building") == "bus_depot" || tag(t, "depot") == "bus";
    };
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && is_depot(n.tags)) known.push_back(fr.to_plane(n.lat, n.lon));
    for (const auto& [id, w] : osm.ways) {
        if (w.nodes.empty() || !is_depot(w.tags)) continue;
        V2d c{};
        int k = 0;
        for (const auto n : w.nodes)
            if (const auto i = osm.nodes.find(n); i != osm.nodes.end()) c = c + fr.to_plane(i->second.lat, i->second.lon), ++k;
        if (k) known.push_back(c * (1.0 / k));
    }

    double best = 1e17;
    int at = -1;
    bool real = false;
    // one the map has, if a street of it is here: the nearest to it, also with a single gate
    if (chosen < 0 && !known.empty()) {
        double least = 1e30;
        for (std::size_t s = 0; s < N; ++s) {
            const auto& e = net.edges[s / 2];
            if (!open(static_cast<int>(s / 2), s & 1) || e.length < 14 || e.cls.rank > 1 || e.cls.bus_lane || e.roundabout || e.old) continue;
            if (std::any_of(e.pieces.begin(), e.pieces.end(), [](const Piece& p) { return p.kind != 0; })) continue;
            const V2d mid = spot(e, e.length * 0.5).p;
            TileKey k;
            fr.tile_of(mid, k.first, k.second);
            double off = 1e9;
            for (const V2d p : known) off = (std::min)(off, len(p - mid));
            if (off > 120 || !tile_order.count(k)) continue;
            for (const std::size_t in : {s, s ^ 1}) {
                if (in != s && !open(static_cast<int>(in / 2), in & 1)) continue;
                const double w = way_cost(s, in);
                if (w >= 1e8) continue; // (every line gets there and back)
                const double sum = w * 0.1 + off * 20 + (e.highway == "service" ? 0 : 1000) + (in != s ? 100 : 0);
                if (sum < least) least = sum, chosen = static_cast<int>(s), home_in = static_cast<int>(in), real = true;
            }
        }
    }
    if (chosen >= 0) at = chosen;
    for (std::size_t s = 0; s < N && chosen < 0; ++s) {
        const int ei = static_cast<int>(s / 2);
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (!open(ei, s & 1) || e.length < 45 || e.cls.rank > 2 || e.cls.bus_lane || e.roundabout || e.old || driven.count(ei)) continue;
        if (std::any_of(e.pieces.begin(), e.pieces.end(), [](const Piece& p) { return p.kind != 0; })) continue;
        double sum = 0, least = 1e18;
        bool ok = true;
        for (std::size_t i = 0; i < ends.size() && ok; ++i)
            for (const double d : {to_start[i].d[s], from_end[i].d[s]}) ok = ok && d < 1e17, sum += d, least = (std::min)(least, d);
        if (!ok) continue;
        const V2d mid = spot(e, e.length * 0.5).p;
        TileKey k;
        fr.tile_of(mid, k.first, k.second);
        if (!tile_order.count(k)) continue;
        double cost = sum / static_cast<double>(ends.size() * 2) + 300.0 * e.cls.rank + (least < 250 ? 600.0 : 0.0);
        bool there = false;
        for (const V2d p : known)
            if (const double d = len(p - mid); d < 160) there = true, cost = (std::min)(cost, d - 1e6);
        if (cost < best) best = cost, at = static_cast<int>(s), real = there;
    }
    if (at < 0) {
        log::info("routegen depot: no street reaches every terminal");
        return;
    }

    const double kerb = left_hand ? -1.0 : 1.0;
    const auto& home = net.edges[static_cast<std::size_t>(at / 2)];
    const bool fwd = at & 1;
    Stop s;
    s.edge = at / 2, s.fwd = fwd, s.s = home.length * 0.5;
    s.name = tr_lit("Depósito");
    s.depot = true;
    {
        const Spot m = spot(home, s.s);
        const V2d d = fwd ? m.d : m.d * -1.0;
        s.p = m.p + right_of(d) * (kerb * (home.cls.road_half() - 0.4));
        fr.tile_of(s.p, s.tile.first, s.tile.second);
        if (!tile_order.count(s.tile)) return;
    }
    s.id = next_id++;
    const int home_stop = static_cast<int>(stops.size());
    int in_stop = home_stop;
    stops.push_back(s);
    if (chosen >= 0 && home_in != chosen) { // (where they come back to: across the street)
        const Spot m = spot(home, s.s);
        s.fwd = !fwd;
        s.p = m.p - right_of(fwd ? m.d : m.d * -1.0) * (kerb * (home.cls.road_half() - 0.4));
        fr.tile_of(s.p, s.tile.first, s.tile.second);
        s.id = next_id++;
        in_stop = static_cast<int>(stops.size());
        stops.push_back(s);
    }

    int made_n = 0;
    double metres = 0;
    for (std::size_t i = 0; i < ends.size(); ++i)
        for (const bool out : {true, false}) {
            const auto& line = routes[static_cast<std::size_t>(ends[i].route)];
            const int stop = out ? line.stops.front().second : line.stops.back().second;
            const auto& reach = (out ? to_start : from_end)[i];
            const int at_home = out || chosen < 0 ? at : home_in;
            if (reach.d[static_cast<std::size_t>(at_home)] >= 1e17) continue;
            if (!(out ? starts : stops_at).insert(stop).second) continue;
            Route r;
            r.v.ref = line.v.ref, r.v.name = line.v.name;
            r.v.to = std::string(out ? "Depot_out_" : "Depot_in_") + std::to_string(++made_n);
            r.nearby = true;
            r.depot = out ? 1 : 2;
            const auto& via = reach.via;
            std::vector<int> way;
            for (int q = at_home; q >= 0 && way.size() < N; q = via[static_cast<std::size_t>(q)]) way.push_back(q);
            if (!out) std::reverse(way.begin(), way.end());
            if (out && i == 0 && chosen >= 0 && opt.edits.depot.size() > 2) { // by the places drawn
                std::vector<int> drawn{at};
                bool ok = true;
                const auto leg = [&](const std::function<bool(int)>& there) {
                    const auto r = spread(drawn.back(), next);
                    int to = -1;
                    for (std::size_t q = 0; q < N; ++q)
                        if (r.d[q] < 1e17 && there(static_cast<int>(q)) && (to < 0 || r.d[q] < r.d[static_cast<std::size_t>(to)])) to = static_cast<int>(q);
                    if (to < 0) return ok = false, void();
                    std::vector<int> v;
                    for (int q = to; q >= 0 && q != drawn.back() && v.size() < N; q = r.via[static_cast<std::size_t>(q)]) v.push_back(q);
                    drawn.insert(drawn.end(), v.rbegin(), v.rend());
                };
                for (std::size_t k = 2; k < opt.edits.depot.size() && ok; ++k)
                    leg([&](int q) {
                        const auto& o = net.edges[static_cast<std::size_t>(q / 2)].osm;
                        return std::find(o.begin(), o.end(), opt.edits.depot[k]) != o.end();
                    });
                const auto& f = routes[static_cast<std::size_t>(ends[0].route)].steps[ends[0].first];
                if (ok) leg([&](int q) { return q == f.edge * 2 + f.fwd; });
                if (ok) way = std::move(drawn);
            }
            for (const int q : way) r.steps.push_back({q / 2, (q & 1) != 0}), metres += net.edges[static_cast<std::size_t>(q / 2)].length;
            // (need_ways takes short ways out and back away: here such a one is how the bus turns round)
            for (std::size_t k = 1; k < r.steps.size(); ++k) {
                const Step a = r.steps[k - 1], b = r.steps[k];
                const auto &ea = net.edges[static_cast<std::size_t>(a.edge)], &eb = net.edges[static_cast<std::size_t>(b.edge)];
                if (const int c = a.fwd ? ea.b : ea.a; !net.clusters[static_cast<std::size_t>(c)].joint)
                    needs[c].insert({a.fwd ? ea.pieces.back().id : ea.pieces.front().id, b.fwd ? eb.pieces.front().id : eb.pieces.back().id});
            }
            const int last = static_cast<int>(r.steps.size()) - 1;
            r.stops = {{0, out ? home_stop : stop}, {last, out ? stop : in_stop}};
            r.stops_at = {-1, -1};
            routes.push_back(std::move(r));
        }
    job.note(tr_lit("Los turnos salen de un depósito y vuelven ahí al terminar. Se puede mover la parada «Depósito» en el editor."));
    log::info("routegen depot: in " + home.name + (real ? " (mapped)" : "") + ", " + std::to_string(made_n) + " empty ways, " + std::to_string(static_cast<int>(metres)) + " m");
}

// The buses' days begin and end at the depot: the empty way to where the first trip begins, and from where the last ends.
void Gen::from_depot(tt::TimeTableData& d, tt::Tour& t, const DepotTrips& way) const {
    if (t.trips.empty() || (way.out.empty() && way.home.empty())) return;
    const auto trip = [&](const std::string& name) {
        const auto i = std::find_if(d.trips.begin(), d.trips.end(), [&](const tt::Trip& x) { return x.name == name; });
        return i == d.trips.end() ? nullptr : &*i;
    };
    const auto length = [](const tt::Trip& x, int profile) { return profile >= 0 && static_cast<std::size_t>(profile) < x.profiles.size() ? x.profiles[static_cast<std::size_t>(profile)].minutes : 0.f; };
    if (const auto* last = trip(t.trips.back().trip_name); last && !last->stations.empty())
        if (const auto i = way.home.find(last->stations.back().object_id); i != way.home.end()) {
            const float at = std::floor(t.trips.back().departure_minutes + length(*last, t.trips.back().profile_index)) + 3.f;
            if (at < 1440.f) t.trips.push_back({d.trips[static_cast<std::size_t>(i->second)].name, 0, at});
        }
    if (const auto* first = trip(t.trips.front().trip_name); first && !first->stations.empty())
        if (const auto i = way.out.find(first->stations.front().object_id); i != way.out.end()) {
            const auto& w = d.trips[static_cast<std::size_t>(i->second)];
            const float at = std::floor(t.trips.front().departure_minutes - length(w, 0)) - 4.f;
            if (at >= 0.f) t.trips.insert(t.trips.begin(), {w.name, 0, at});
        }
}
