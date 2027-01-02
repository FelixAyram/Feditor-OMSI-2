// (part of route_map_gen.cpp) A terminal's bays: the lines that share a stop there each get their own along the kerb,
// where the user wrote it (RouteEdits::bays) or the agency's timetable says so (platform_code).

// The bays the user marked or accepted in the preview. (What the photo shows is only suggested there: nothing of it gets here.)
void Gen::cut_street_bays(std::vector<std::vector<std::int64_t>>& lines) {
    road = opt.edits;
    if (opt.edits.stop_bays.empty()) return;
    int no_room = 0;
    const int made = cut_bays(osm, fr, lines, road, opt.edits.stop_bays, left_hand, &no_room);
    log::info("routegen: bus bays: " + std::to_string(opt.edits.stop_bays.size()) + " marked, " + std::to_string(made) + " made, " + std::to_string(no_room) + " without room");
    int here = 0; // (the line may go on beyond the map's tiles)
    for (const auto& b : opt.edits.stop_bays) {
        std::int32_t gx = 0, gy = 0;
        fr.tile_of(fr.to_plane(b.lat, b.lon), gx, gy);
        here += (b.is == 1 || b.is == 3) && std::any_of(tiles.begin(), tiles.end(), [&](const auto& t) { return t.first == gx && t.second == gy; });
    }
    if (here = (std::min)(here, made); here > 0) job.note(std::string(tr_lit("Dársenas en la calle")) + ": " + std::to_string(here));
}

// The bay of the i-th stop of a route's list, and whether the user wrote it
std::string Gen::line_bay(const Route& r, std::size_t i, bool& own) const {
    own = false;
    if (i >= r.raw_stops.size()) return {};
    if (const auto b = opt.edits.bays.find(bay_key(r.v.ref, r.v.to, r.raw_stops[i].first)); b != opt.edits.bays.end()) return own = true, b->second;
    return i < r.raw_bays.size() ? r.raw_bays[i] : std::string();
}

void Gen::part_bays() {
    struct Use {
        std::size_t route, at;
        std::string bay;
    };
    struct Place {
        int off;   // steps from the one the stop is on
        double s, d; // along that street; from the stop, along the way
    };
    const std::size_t had = stops.size();
    std::vector<std::vector<Use>> uses(had);
    std::vector<char> named(had, 0);
    for (std::size_t r = 0; r < routes.size(); ++r)
        for (std::size_t k = 0; k < routes[r].stops.size() && !routes[r].rail; ++k) {
            bool own = false;
            const int raw = k < routes[r].stops_raw.size() ? routes[r].stops_raw[k] : -1;
            const auto id = static_cast<std::size_t>(routes[r].stops[k].second);
            uses[id].push_back({r, k, raw < 0 ? std::string() : line_bay(routes[r], static_cast<std::size_t>(raw), own)});
            named[id] |= static_cast<char>(own);
        }
    const auto street = [&](int e) -> const Edge& { return net.edges[static_cast<std::size_t>(e)]; };
    int parted = 0, shared = 0;
    for (std::size_t i = 0; i < had; ++i) {
        const Stop old = stops[i];
        if (old.start_only || old.edge < 0) continue;
        std::vector<std::string> bays;
        bool none = false;
        for (const auto& u : uses[i]) {
            if (u.bay.empty()) none = true;
            else if (std::find(bays.begin(), bays.end(), u.bay) == bays.end()) bays.push_back(u.bay);
        }
        if (bays.empty() || (bays.size() == 1 && !named[i])) continue;
        std::sort(bays.begin(), bays.end(), bay_before);
        if (bays.size() == 1 && !none) { // (all of them there: only its number)
            stops[i].name += " (" + bays[0] + ")";
            continue;
        }
        std::vector<Use> with; // (the others stay where the stop is)
        for (const auto& u : uses[i])
            if (!u.bay.empty()) with.push_back(u);
        // the streets all of them come along and go on by, and how much of each is free
        std::vector<Place> places;
        const auto look = [&](int off, double from) { // `from`: metres from the stop to where that street begins
            const auto& u0 = with.front();
            const Step& st = routes[u0.route].steps[static_cast<std::size_t>(routes[u0.route].stops[u0.at].first + off)];
            const Edge& e = street(st.edge);
            double lo = (std::min)(12.0, e.length * 0.6), hi = (std::max)(e.length - 3.0, e.length * 0.6);
            for (const auto& u : with) { // (not past the stops before and after it)
                const auto& r = routes[u.route];
                const int k = r.stops[u.at].first + off;
                if (u.at > 0) {
                    const auto& q = r.stops[u.at - 1];
                    if (q.first > k) return;
                    if (q.first == k) lo = (std::max)(lo, stops[static_cast<std::size_t>(q.second)].s + 25);
                }
                if (u.at + 1 < r.stops.size()) {
                    const auto& q = r.stops[u.at + 1];
                    if (q.first < k) return;
                    if (q.first == k) hi = (std::min)(hi, stops[static_cast<std::size_t>(q.second)].s - 25);
                }
            }
            double s = lo;
            if (off == 0) { // (from the stop itself, unless more of them fit from the street's beginning)
                const double from_stop = old.s - std::floor((std::max)(0.0, old.s - lo) / kBayApart) * kBayApart;
                if (none || std::floor((hi - from_stop) / kBayApart) >= std::floor((hi - lo) / kBayApart)) s = from_stop;
            }
            if (off < 0 && hi > lo) s = hi - std::floor((hi - lo) / kBayApart) * kBayApart; // (from the terminal's end)
            for (; s <= hi + 0.01; s += kBayApart) {
                if (none && off == 0 && std::fabs(s - old.s) < 1) continue; // (those without a bay stay there)
                bool free = true;
                for (std::size_t k = 0; k < stops.size() && free; ++k) free = k == i || stops[k].edge != st.edge || stops[k].fwd != st.fwd || std::fabs(stops[k].s - s) > kBayApart - 1;
                TileKey t{};
                fr.tile_of(spot(e, st.fwd ? s : e.length - s).p, t.first, t.second);
                if (free && tile_order.count(t)) places.push_back({off, s, from + s});
            }
        };
        const auto common = [&](int off) {
            int edge = -1;
            bool fwd = false;
            for (const auto& u : with) {
                const auto& r = routes[u.route];
                const int k = r.stops[u.at].first + off;
                if (k < 0 || k >= static_cast<int>(r.steps.size())) return false;
                const auto& st = r.steps[static_cast<std::size_t>(k)];
                if (st.edge < 0 || (edge >= 0 && (st.edge != edge || st.fwd != fwd))) return false;
                edge = st.edge, fwd = st.fwd;
            }
            const auto& e = street(edge);
            return !e.pieces.empty() && e.length >= 16 && e.cls.rank < 3 && e.cls.bus_lane == street(old.edge).cls.bus_lane;
        };
        const auto length = [&](int off) { return street(routes[with[0].route].steps[static_cast<std::size_t>(routes[with[0].route].stops[with[0].at].first + off)].edge).length; };
        look(0, -old.s);
        double at = length(0) - old.s;
        for (int off = 1; off < 6 && at < 130 && common(off); ++off) look(off, at), at += length(off);
        at = -old.s;
        // (lines that begin here have no street before it: they begin further back along the same one, as far as it takes)
        std::map<std::size_t, int> longer; // a route -> how many steps more it has
        const auto further = [&](int off) {
            const auto at_step = [&](const Use& u, int o) { return routes[u.route].stops[u.at].first + o; };
            const Step first = routes[with[0].route].steps[static_cast<std::size_t>(at_step(with[0], off + 1))]; // (all of them have it)
            Step best{};
            bool some = false;
            for (const auto& u : with) { // (one that does come from further back says from where; what is before a first stop nobody drives)
                const int k = at_step(u, off);
                if (u.at == 0) {
                    some = true;
                    continue;
                }
                if (k < 0) return false;
                if (const auto& st = routes[u.route].steps[static_cast<std::size_t>(k)]; best.edge < 0) best = st;
                else if (best.edge != st.edge || best.fwd != st.fwd) return false;
            }
            if (!some) return false;
            const Edge& e = street(first.edge);
            const V2d on = spot(e, first.fwd ? 0.0 : e.length).d * (first.fwd ? 1.0 : -1.0);
            const int cl = first.fwd ? e.a : e.b;
            double most = 0.85;
            const bool told = best.edge >= 0;
            for (const int oi : net.clusters[static_cast<std::size_t>(cl)].edges) {
                const Edge& o = street(oi);
                if (told || oi == first.edge || o.pieces.empty() || o.length < 16 || o.cls.rank >= 3 || o.a == o.b || o.cls.foot || o.cls.bike) continue;
                const bool fwd = o.b == cl;
                if ((fwd ? o.cls.fwd : o.cls.back) < 1) continue;
                if (const double c = dot(spot(o, fwd ? o.length : 0.0).d * (fwd ? 1.0 : -1.0), on); c > most) most = c, best = first, best.edge = oi, best.fwd = fwd;
            }
            if (best.edge < 0) return false;
            for (const auto& u : with) {
                if (u.at != 0) continue;
                auto& r = routes[u.route];
                if (const int k = at_step(u, off); k >= 0) {
                    r.steps.erase(r.steps.begin(), r.steps.begin() + k + 1);
                    for (auto& q : r.stops) q.first -= k + 1;
                }
                r.steps.insert(r.steps.begin(), best);
                for (auto& q : r.stops) ++q.first;
                ++longer[u.route];
            }
            log::info("routegen: " + old.name + ": its lines begin further back, " + street(best.edge).name);
            return true;
        };
        for (int off = -1; off > -6 && at > -130; --off) {
            if (!common(off) && (places.size() >= bays.size() || !further(off) || !common(off))) break;
            at -= length(off), look(off, at);
        }
        const auto trim = [&] { // (no longer than its own bay asks for)
            for (const auto& [ri, n] : longer) {
                auto& r = routes[ri];
                const int cut = (std::min)(n, r.stops.front().first);
                r.steps.erase(r.steps.begin(), r.steps.begin() + cut);
                for (auto& q : r.stops) q.first -= cut;
            }
        };
        std::vector<double> along;
        for (const auto& p : places) along.push_back(p.d);
        const auto seat = seat_bays(bays.size(), along);
        if (seat.empty()) {
            ++shared;
            trim();
            log::info("routegen: no room for the bays of " + old.name);
            continue;
        }
        std::map<int, std::pair<int, std::string>> made; // a place -> its stop, the bays there
        for (std::size_t b = 0; b < bays.size(); ++b) {
            auto& m = made[seat[b]];
            m.second += (m.second.empty() ? "" : "/") + bays[b];
        }
        shared += made.size() < bays.size();
        bool first = !none; // (the stop there was becomes one of them)
        for (auto& [p, m] : made) {
            const auto& pl = places[static_cast<std::size_t>(p)];
            const Step& st = routes[with[0].route].steps[static_cast<std::size_t>(routes[with[0].route].stops[with[0].at].first + pl.off)];
            const Edge& e = street(st.edge);
            Stop s = old;
            const Spot q = spot(e, st.fwd ? pl.s : e.length - pl.s);
            s.edge = st.edge, s.fwd = st.fwd, s.s = pl.s, s.room = kBayApart / 2;
            s.p = q.p + right_of(q.d) * ((st.fwd ? 1.0 : -1.0) * (left_hand ? -1.0 : 1.0) * (e.cls.road_half() - 0.4));
            fr.tile_of(s.p, s.tile.first, s.tile.second);
            if (!tile_order.count(s.tile)) s.tile = old.tile;
            s.name = old.name + " (" + m.second + ")";
            s.plat = s.plat_len = 0; // (a bus road's one platform is as long as several bays: each has its sign at the kerb)
            s.begins = s.ends = s.passes = 0;
            if (std::exchange(first, false)) {
                m.first = static_cast<int>(i);
                stops[i] = std::move(s);
            } else {
                s.id = next_id++;
                m.first = static_cast<int>(stops.size());
                stops.push_back(std::move(s));
            }
        }
        if (none) stops[i].begins = stops[i].ends = stops[i].passes = 0, stops[i].room = kBayApart / 2, stops[i].plat = stops[i].plat_len = 0;
        for (const auto& u : uses[i]) {
            auto& r = routes[u.route];
            if (!u.bay.empty()) {
                const int p = seat[static_cast<std::size_t>(std::find(bays.begin(), bays.end(), u.bay) - bays.begin())];
                r.stops[u.at] = {r.stops[u.at].first + places[static_cast<std::size_t>(p)].off, made[p].first};
            }
            auto& s = stops[static_cast<std::size_t>(r.stops[u.at].second)];
            ++(u.at == 0 ? s.begins : u.at + 1 == r.stops.size() ? s.ends : s.passes);
        }
        trim();
        ++parted;
        log::info("routegen: " + old.name + ": " + std::to_string(bays.size()) + " bays in " + std::to_string(made.size()) + " places");
    }
    if (parted) job.note(std::string(tr_lit("Dársenas: paradas repartidas por línea en las terminales")) + ": " + std::to_string(parted));
    if (shared) job.note(tr_lit("En alguna terminal no entran todas las dársenas a lo largo de su calle: las que faltan comparten parada."));
}
