// Part of route_map_gen.cpp: the company's depot, where the line's buses come from in the morning and go back to at night.
// It stands where OpenStreetMap has a bus depot on the map, else in a quiet street near the terminals. From there to each
// place a line begins at, and from each it ends at, there is a way of its own (Route::depot), driven empty.

static bool bus_depot(const Tags& t) {
    return tag(t, "amenity") == "bus_depot" || tag(t, "landuse") == "depot" || tag(t, "industrial") == "bus_depot" || tag(t, "industrial") == "depot" || tag(t, "building") == "bus_depot" || tag(t, "depot") == "bus";
}

void Gen::add_depot() {
    std::map<std::vector<std::int64_t>, std::set<std::string>> of; // (lines that chose the same one share it)
    const auto& all = opt.edits.depot;
    std::set<std::string> rest;
    for (const auto& r : routes) {
        if (r.nearby) continue;
        const auto i = opt.edits.line_depot.find(r.v.ref);
        if (i == opt.edits.line_depot.end() || i->second.size() < 2 || (i->second == all && opt.edits.more_depots.empty() && opt.edits.near_depots != 1)) rest.insert(r.v.ref);
        else of[i->second].insert(r.v.ref);
    }
    join_roads();
    add_depot(0, rest, all);
    int yard = 0;
    for (const auto& [by_hand, refs] : of) add_depot(++yard, refs, by_hand);
    if (!opt.edits.more_depots.empty() || opt.edits.finds_depots()) add_near_depots(yard + 1, rest);
}

// The depots besides that of all the lines, for the same lines: a line may leave from two towns, from the depot of each.
void Gen::add_near_depots(int yard, const std::set<std::string>& refs) {
    std::vector<DepotSite> sites;
    const auto middle = [&](const OWay& w, V2d& c) {
        int k = 0;
        for (const auto n : w.nodes)
            if (const auto i = osm.nodes.find(n); i != osm.nodes.end()) c = c + fr.to_plane(i->second.lat, i->second.lon), ++k;
        if (k) c = c * (1.0 / k);
        return k > 0;
    };
    const auto each_known = [&](const std::function<void(const Tags&, V2d)>& f) {
        for (const auto& [id, n] : osm.nodes)
            if (!n.tags.empty() && bus_depot(n.tags)) f(n.tags, fr.to_plane(n.lat, n.lon));
        for (const auto& [id, w] : osm.ways)
            if (V2d c{}; !w.nodes.empty() && bus_depot(w.tags) && middle(w, c)) f(w.tags, c);
    };
    const auto name_of = [](const Tags& t) {
        std::string name = tag(t, "name").empty() ? tag(t, "operator") : tag(t, "name");
        for (char& c : name)
            if (static_cast<unsigned char>(c) < ' ') c = ' ';
        return name;
    };
    for (const auto& w : opt.edits.more_depots) {
        if (w.size() < 2) continue;
        const auto e = std::find_if(net.edges.begin(), net.edges.end(), [&](const auto& x) {
            return x.length >= 14 && std::find(x.osm.begin(), x.osm.end(), w[0]) != x.osm.end() && std::find(x.osm.begin(), x.osm.end(), w[1]) != x.osm.end();
        });
        if (e == net.edges.end()) {
            job.note(tr_lit("Uno de los depósitos agregados no tiene su calle en el mapa: sus turnos salen de otro."));
            continue;
        }
        DepotSite s;
        s.p = spot(*e, e->length * 0.5).p, s.by_hand = w;
        double off = 250;
        each_known([&](const Tags& t, V2d p) {
            if (const double d = len(p - s.p); d < off && !name_of(t).empty()) off = d, s.name = name_of(t);
        });
        sites.push_back(std::move(s));
    }
    const auto had = yards.find(0);
    // (one the generator put in any quiet street gives way to those that are there)
    const bool common = had != yards.end() && had->second.close_by;
    // the ways of these lines, by where each begins
    std::vector<const Route*> of;
    for (const auto& r : routes)
        if (!r.nearby && !is_place(r.v) && r.stops.size() >= 2 && refs.count(r.v.ref)) of.push_back(&r);
    if (opt.edits.finds_depots()) {
        const auto taken = [&](V2d p) {
            return (common && len(had->second.p - p) < 400) || std::any_of(sites.begin(), sites.end(), [&](const DepotSite& s) { return len(s.p - p) < 400; });
        };
        // first what the timetable says: a way that begins or ends in the depot
        for (const auto* r : of)
            for (const int i : {r->stops.front().second, r->stops.back().second}) {
                const auto& s = stops[static_cast<std::size_t>(i)];
                if (!depot_stop(s.name)) continue;
                const auto same = std::find_if(sites.begin(), sites.end(), [&](const DepotSite& q) { return len(q.p - s.p) < 400; });
                if (same != sites.end()) same->here.insert(i);
                else if (common && len(had->second.p - s.p) < 400) had->second.here.insert(s.id);
                else sites.push_back({s.p, s.name, {}, {i}, {}, false});
            }
        each_known([&](const Tags& t, V2d p) {
            for (const char* k : {"depot", "railway", "industrial"})
                if (const auto& q = tag(t, k); q == "tram" || q == "train" || q == "railway") return;
            if (!taken(p)) sites.push_back({p, name_of(t), {}, {}, {}, false});
        });
    }
    // how far each is by the streets from every place a line begins at
    std::vector<std::vector<std::size_t>> doors(sites.size()); // the ways out of each one
    for (std::size_t s = 0; s < road_next.size(); ++s) {
        const auto& e = net.edges[s / 2];
        if (!road_open(static_cast<int>(s / 2), s & 1) || e.length < 14) continue;
        const V2d mid = spot(e, e.length * 0.5).p;
        const auto on = [&](std::int64_t n) { return std::find(e.osm.begin(), e.osm.end(), n) != e.osm.end(); };
        for (std::size_t k = 0; k < sites.size(); ++k) {
            const auto& w = sites[k].by_hand;
            if (w.size() >= 2 ? on(w[0]) && on(w[1]) : e.cls.rank <= 1 && !e.cls.bus_lane && !e.roundabout && !e.old && len(sites[k].p - mid) <= 200) doors[k].push_back(s);
        }
    }
    std::set<int> used;
    std::map<int, std::vector<double>> far_;
    for (const auto* r : of) {
        const int i = r->stops.front().second;
        if (far_.count(i)) continue;
        const auto& first = r->steps[static_cast<std::size_t>(r->stops.front().first)];
        const auto reach = road_reach(first.edge * 2 + first.fwd, road_prev, kDepotReach);
        auto& m = far_[i];
        for (std::size_t k = 0; k < sites.size(); ++k) {
            double d = sites[k].here.count(i) ? 0.0 : 1e18;
            for (const auto s : doors[k]) d = (std::min)(d, reach.d[s]);
            m.push_back(d);
        }
        if (common) m.push_back(had->second.here.count(stops[static_cast<std::size_t>(i)].id) ? 0.0 : had->second.state >= 0 ? reach.d[static_cast<std::size_t>(had->second.state)] : 1e18);
        if (const int k = nearest_depot(m); k >= 0) {
            used.insert(k);
            if (static_cast<std::size_t>(k) < sites.size()) sites[static_cast<std::size_t>(k)].starts.insert(i);
        }
    }
    // (nobody asked for several and one takes them all: as it is with a single one)
    if (had != yards.end() && opt.edits.more_depots.empty() && opt.edits.near_depots == 2 && used.size() < 2) return;
    // a line between two towns, too far apart for one depot of all: where none is known, each town has its own
    if (had == yards.end())
        for (const auto& [i, m] : far_) {
            if (nearest_depot(m) >= 0) continue;
            const V2d p = stops[static_cast<std::size_t>(i)].p;
            const auto near_ = std::find_if(sites.begin(), sites.end(), [&](const DepotSite& s) { return s.quiet && len(s.p - p) < 6000; });
            if (near_ != sites.end()) near_->starts.insert(i);
            else sites.push_back({p, {}, {}, {}, {i}, true});
        }
    if (std::count_if(sites.begin(), sites.end(), [](const DepotSite& s) { return !s.starts.empty(); }) < 2) // (a single town: as before)
        std::erase_if(sites, [](const DepotSite& s) { return s.quiet; });
    for (const auto& [i, m] : far_)
        for (std::size_t k = 0; k < m.size(); ++k)
            if (m[k] < 1e17) yard_way[{stops[static_cast<std::size_t>(i)].id, k < sites.size() ? yard + static_cast<int>(k) : 0}] = m[k];
    for (std::size_t k = 0; k < sites.size(); ++k)
        for (const int i : sites[k].starts)
            if (sites[k].quiet) yard_way[{stops[static_cast<std::size_t>(i)].id, yard + static_cast<int>(k)}] = 0;
    std::map<std::string, std::string> said; // depot -> where its days begin
    std::set<std::pair<int, std::string>> begin; // (`of` is gone once a depot adds its ways to `routes`)
    for (const auto* r : of) begin.insert({r->stops.front().second, r->v.ref});
    for (std::size_t i = 0; i < sites.size(); ++i) {
        const int y = yard + static_cast<int>(i);
        if (sites[i].starts.empty()) continue;
        add_depot(y, refs, sites[i].by_hand, &sites[i]);
        if (const auto at = yards.find(y); at != yards.end())
            for (const auto& [stop, ref] : begin)
                if (sites[i].starts.count(stop)) {
                    auto& t = said[at->second.name];
                    t += (t.empty() ? "" : ", ") + ref + " (" + stops[static_cast<std::size_t>(stop)].name + ")";
                }
    }
    for (const auto& [name, t] : said) job.note(name + ": " + t);
}

int Gen::yard_near(std::int32_t first_stop, const std::function<bool(int)>& may) const {
    std::vector<double> at;
    std::vector<int> which;
    for (const auto& [y, d] : yards)
        if (const auto w = yard_way.find({first_stop, y}); d.close_by && w != yard_way.end() && may(y)) at.push_back(w->second), which.push_back(y);
    const int i = nearest_depot(at);
    return i < 0 ? -1 : which[static_cast<std::size_t>(i)];
}

bool Gen::road_open(int e, bool fwd) const {
    const auto& x = net.edges[static_cast<std::size_t>(e)];
    return !x.pieces.empty() && !x.inner && !x.cls.bike && (fwd ? x.cls.fwd : x.cls.back) > 0 && (fwd || !x.oneway);
}

void Gen::join_roads() {
    const std::size_t N = net.edges.size() * 2;
    road_next.assign(N, {}), road_prev.assign(N, {});
    for (std::size_t c = 0; c < net.clusters.size(); ++c) {
        const auto& cl = net.clusters[c];
        const auto join = [&](int a, bool af, int b, bool bf) {
            if (!road_open(a, af) || !road_open(b, bf)) return;
            road_next[static_cast<std::size_t>(a * 2 + af)].push_back(b * 2 + bf);
            road_prev[static_cast<std::size_t>(b * 2 + bf)].push_back(a * 2 + af);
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
}

Gen::Reach Gen::road_reach(int from, const std::vector<std::vector<int>>& go, double most) const {
    Reach r{std::vector<double>(go.size(), 1e18), std::vector<int>(go.size(), -1)};
    std::set<std::pair<double, int>> todo{{0.0, from}};
    r.d[static_cast<std::size_t>(from)] = 0;
    while (!todo.empty()) {
        const auto [d, s] = *todo.begin();
        todo.erase(todo.begin());
        if (d > most) break;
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
}

// refs: the lines it is for
void Gen::add_depot(int yard, const std::set<std::string>& refs, const std::vector<std::int64_t>& by_hand, const DepotSite* site) {
    struct End { // a way of the line: where it begins, where it ends
        int route = 0;
        std::size_t first = 0, last = 0; // steps of its first and last stop
        bool out = true, home = true;    // wanted: the way to where it begins, the way from where it ends
    };
    std::vector<End> ends;
    std::set<int> starts, stops_at; // stops served already
    std::set<int> driven;
    const std::size_t lines = routes.size();
    const auto close_by = [&](const Route& r) { return !site || site->starts.count(r.stops.front().second) > 0; };
    std::set<std::string> some; // (what leaves from here comes back here, wherever the line ends)
    for (const auto& r : routes)
        if (!r.nearby && !is_place(r.v) && r.stops.size() >= 2 && refs.count(r.v.ref) && close_by(r)) some.insert(r.v.ref);
    for (std::size_t i = 0; i < lines; ++i) {
        auto& r = routes[i];
        if (r.nearby || is_place(r.v) || r.stops.size() < 2) continue;
        for (const auto& s : r.steps)
            if (s.edge >= 0) driven.insert(s.edge);
        if (!some.count(r.v.ref)) continue;
        if (!site) r.yard = yard;
        ends.push_back({static_cast<int>(i), static_cast<std::size_t>(r.stops.front().first), static_cast<std::size_t>(r.stops.back().first), close_by(r), true});
    }
    std::size_t wanted = 0, first_out = ends.size();
    for (std::size_t i = 0; i < ends.size(); ++i) wanted += ends[i].out + ends[i].home, first_out = ends[i].out ? (std::min)(first_out, i) : first_out;
    if (ends.empty()) return;

    const std::size_t N = road_next.size();
    const auto open = [&](int e, bool fwd) { return road_open(e, fwd); };
    const auto &next = road_next, &prev = road_prev;
    const auto spread = [&](int from, const std::vector<std::vector<int>>& go) { return road_reach(from, go, by_hand.size() >= 2 || site ? 40000 : 9000); };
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
            for (const auto& [want, d] : {std::pair{ends[i].out, to_start[i].d[out]}, std::pair{ends[i].home, from_end[i].d[in]}})
                if (want) sum += d < 1e17 ? d : 1e8;
        return sum;
    };
    if (const auto& w = by_hand; w.size() >= 2) {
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
        if (least >= 1e8 * static_cast<double>(wanted)) chosen = home_in = -1;
        log::info("routegen depot: chosen street " + std::string(chosen < 0 ? "not reached" : home_in != chosen ? "left and entered by the same gate" : "driven through") + ", " + std::to_string(static_cast<int>(least / 1e8)) + " ways missing");
        if (chosen < 0) job.note(tr_lit("Desde ese depósito no se llega a la línea por las calles que hay: elegí otra calle o ampliá el radio."));
    }

    // the depots the map knows
    std::vector<V2d> known;
    if (site && !site->quiet) known.push_back(site->p);
    for (const auto& [id, n] : osm.nodes)
        if (!site && !n.tags.empty() && bus_depot(n.tags)) known.push_back(fr.to_plane(n.lat, n.lon));
    for (const auto& [id, w] : osm.ways) {
        if (site || w.nodes.empty() || !bus_depot(w.tags)) continue;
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
    if (chosen < 0 && !known.empty() && by_hand.size() < (site ? 2u : SIZE_MAX)) {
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
            if (off > (site ? 200 : 120) || !tile_order.count(k)) continue;
            for (const std::size_t in : {s, s ^ 1}) {
                if (in != s && !open(static_cast<int>(in / 2), in & 1)) continue;
                const double w = way_cost(s, in);
                if (w >= 1e8 * (site ? static_cast<double>(wanted) : 1.0)) continue; // (every line gets there and back; near one of several: some)
                const double sum = w * 0.1 + off * 20 + (e.highway == "service" ? 0 : 1000) + (in != s ? 100 : 0);
                if (sum < least) least = sum, chosen = static_cast<int>(s), home_in = static_cast<int>(in), real = true;
            }
        }
    }
    if (chosen >= 0) at = chosen;
    if (site && !site->quiet && chosen < 0) return log::info("routegen depot: one of several is not reached: " + site->name);
    for (std::size_t s = 0; s < N && chosen < 0; ++s) {
        const int ei = static_cast<int>(s / 2);
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (!open(ei, s & 1) || e.length < 45 || e.cls.rank > 2 || e.cls.bus_lane || e.roundabout || e.old || driven.count(ei)) continue;
        if (std::any_of(e.pieces.begin(), e.pieces.end(), [](const Piece& p) { return p.kind != 0; })) continue;
        double sum = 0, least = 1e18;
        bool ok = true;
        for (std::size_t i = 0; i < ends.size() && ok && !site; ++i)
            for (const double d : {to_start[i].d[s], from_end[i].d[s]}) ok = ok && d < 1e17, sum += d, least = (std::min)(least, d);
        for (std::size_t i = 0; i < ends.size() && ok && site; ++i) { // (near where its own days begin; the other town's end is far whatever it is)
            if (ends[i].out) ok = to_start[i].d[s] < 9000, sum += 2 * to_start[i].d[s], least = (std::min)(least, to_start[i].d[s]);
            if (ends[i].home) sum += from_end[i].d[s] < 1e17 ? 0.0 : 20000.0, least = (std::min)(least, from_end[i].d[s]);
        }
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
    for (const auto& ref : refs)
        if (yard > 0 && !site) s.name += (ref == *refs.begin() ? " " : ", ") + ref;
    if (site) { // (its own name, or that of a stop it is for)
        const auto& of = !site->name.empty() || first_out >= ends.size() ? site->name : stops[static_cast<std::size_t>(routes[static_cast<std::size_t>(ends[first_out].route)].stops.front().second)].name;
        s.name = !site->name.empty() && depot_stop(site->name) ? site->name : s.name + " " + (of.empty() ? std::to_string(yard + 1) : of);
    }
    s.depot = true;
    {
        const Spot m = spot(home, s.s);
        const V2d d = fwd ? m.d : m.d * -1.0;
        s.p = m.p + right_of(d) * (kerb * (home.cls.road_half() - 0.4));
        fr.tile_of(s.p, s.tile.first, s.tile.second);
        if (!tile_order.count(s.tile)) return;
    }
    // (a line's own depot may be one of the others too: one stop for both)
    const auto place = [&] {
        const auto had = std::find_if(stops.begin(), stops.end(), [&](const Stop& q) { return q.depot && q.edge == s.edge && q.fwd == s.fwd; });
        if (had != stops.end()) return static_cast<int>(had - stops.begin());
        s.id = next_id++;
        stops.push_back(s);
        return static_cast<int>(stops.size()) - 1;
    };
    const bool first_one = std::none_of(stops.begin(), stops.end(), [](const Stop& q) { return q.depot; });
    const int home_stop = place();
    int in_stop = home_stop;
    yards[yard] = {s.p, s.name, site ? some : refs, site || (yard == 0 && (chosen >= 0 || real)), at, {}};
    if (site)
        for (const int i : site->here) yards[yard].here.insert(stops[static_cast<std::size_t>(i)].id);
    if (chosen >= 0 && home_in != chosen) { // (where they come back to: across the street)
        const Spot m = spot(home, s.s);
        s.fwd = !fwd;
        s.p = m.p - right_of(fwd ? m.d : m.d * -1.0) * (kerb * (home.cls.road_half() - 0.4));
        fr.tile_of(s.p, s.tile.first, s.tile.second);
        in_stop = place();
    }

    int made_n = 0;
    double metres = 0;
    for (std::size_t i = 0; i < ends.size(); ++i)
        for (const bool out : {true, false}) {
            if (!(out ? ends[i].out : ends[i].home)) continue;
            const auto& line = routes[static_cast<std::size_t>(ends[i].route)];
            const int stop = out ? line.stops.front().second : line.stops.back().second;
            const auto& reach = (out ? to_start : from_end)[i];
            const int at_home = out || chosen < 0 ? at : home_in;
            if (reach.d[static_cast<std::size_t>(at_home)] >= 1e17) continue;
            if (site && site->here.count(stop)) continue; // (it is there already)
            if (!(out ? starts : stops_at).insert(stop).second) continue;
            Route r;
            r.v.ref = line.v.ref, r.v.name = line.v.name;
            r.v.to = std::string(out ? "Depot_out_" : "Depot_in_") + std::to_string(++made_n);
            r.nearby = true;
            r.yard = yard;
            r.depot = out ? 1 : 2;
            const auto& via = reach.via;
            std::vector<int> way;
            for (int q = at_home; q >= 0 && way.size() < N; q = via[static_cast<std::size_t>(q)]) way.push_back(q);
            if (!out) std::reverse(way.begin(), way.end());
            if (out && i == first_out && chosen >= 0 && by_hand.size() > 2) { // by the places drawn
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
                for (std::size_t k = 2; k < by_hand.size() && ok; ++k)
                    leg([&](int q) {
                        const auto& o = net.edges[static_cast<std::size_t>(q / 2)].osm;
                        return std::find(o.begin(), o.end(), by_hand[k]) != o.end();
                    });
                const auto& f = routes[static_cast<std::size_t>(ends[i].route)].steps[ends[i].first];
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
    if (first_one) job.note(tr_lit("Los turnos salen de un depósito y vuelven ahí al terminar. Se puede mover la parada «Depósito» en el editor."));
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
