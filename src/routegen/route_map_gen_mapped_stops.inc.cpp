// Part of route_map_gen.cpp: the stops the map has where no line of ours calls: a place by itself has no lines, but its
// stops are there all the same, and whoever draws a line over the map later finds them with their names.

// The middle of the street `e` that is nearest to p, and which side of it p is on: along it, metres from its middle (right
// is positive). -1: none of its pieces.
std::pair<double, double> Gen::beside_street(const Edge& e, V2d p) {
    double best = 1e9, at = -1, side = 0;
    const auto look = [&](double q) {
        const Spot s = spot(e, q);
        if (const double d = len(p - s.p); d < best) best = d, at = q, side = dot(p - s.p, right_of(s.d));
    };
    if (e.pieces.empty()) return {-1, 0};
    for (double q = 0; q <= e.length; q += 4) look(q);
    const double mid = at;
    for (double q = (std::max)(0.0, mid - 4); q <= (std::min)(e.length, mid + 4); q += 0.5) look(q);
    return {at, side};
}

void Gen::mapped_stops() {
    const double kerb = left_hand ? -1.0 : 1.0;
    const auto tile_at = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        return k;
    };
    std::vector<const ONode*> at;
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty() || (tag(n.tags, "highway") != "bus_stop" && !(tag(n.tags, "public_transport") == "platform" && tag(n.tags, "bus") == "yes"))) continue;
        if (tag(n.tags, "bus") == "no" || tag(n.tags, "abandoned") == "yes" || tag(n.tags, "disused") == "yes") continue;
        at.push_back(&n);
    }
    std::sort(at.begin(), at.end(), [](const ONode* a, const ONode* b) { return std::pair(a->lat, a->lon) < std::pair(b->lat, b->lon); });
    int made_ = 0;
    const std::size_t of_lines = stops.size();
    for (const ONode* n : at) {
        const V2d p = fr.to_plane(n->lat, n->lon);
        if (!tile_order.count(tile_at(p))) continue;
        const Beside by = beside(p);
        if (by.edge < 0 || by.gap > 9) continue; // (in a crossing, in a bus station's yard: no street of ours)
        const Edge& e = net.edges[static_cast<std::size_t>(by.edge)];
        if (e.inner || e.pieces.empty() || e.length < 16 || e.cls.rank >= 3 || e.highway == "pedestrian" || e.highway == "cycleway") continue;
        const auto [q, side] = beside_street(e, p);
        if (q < 0) continue;
        Stop s;
        s.edge = by.edge;
        s.fwd = mapped_stop_along(e.oneway, side, left_hand, tag(n->tags, "direction"));
        s.s = s.fwd ? q : e.length - q;
        s.s = (std::clamp)(s.s, (std::min)(13.0, e.length * 0.6), (std::max)(e.length - 3.0, e.length * 0.6));
        if (e.cls.bus_lane) { // a Metrobus': where its platform fits, as place_stops has it; without room for one, no post on the cars' asphalt beside it
            // (64 m: it goes up to 24 m from where it is mapped, and half of each of the two platforms is up to 20)
            if (std::any_of(stops.begin(), stops.end(), [&](const Stop& o) { return !o.start_only && o.edge == s.edge && o.fwd == s.fwd && std::fabs(o.s - s.s) < 64; })) continue;
            seat_station(s);
            s.bare = !s.plat;
        }
        const Spot m = spot(e, s.fwd ? s.s : e.length - s.s);
        const V2d d = s.fwd ? m.d : m.d * -1.0;
        s.p = m.p + right_of(d) * (kerb * (e.cls.road_half() - 0.4));
        fr.tile_of(s.p, s.tile.first, s.tile.second);
        if (m.kind != 0 || !tile_order.count(s.tile)) continue;
        // (a line's own within 30 m is the same one: place_stops)
        if (std::any_of(stops.begin(), stops.end(), [&](const Stop& o) {
                if (o.start_only) return false;
                if (o.edge != s.edge || o.fwd != s.fwd) return len(o.p - s.p) < 5.0;
                return std::fabs(o.s - s.s) < (&o - stops.data() < static_cast<std::ptrdiff_t>(of_lines) ? 30.0 : 14.0);
            })) continue;
        s.name = tag(n->tags, "name");
        if (s.name.empty()) { // "street / cross street", as those of a line (place_stops)
            s.name = e.name.empty() ? tr_lit("Parada") : e.name;
            for (const int oi : net.clusters[static_cast<std::size_t>(q < e.length * 0.5 ? e.a : e.b)].edges)
                if (const auto& o = net.edges[static_cast<std::size_t>(oi)].name; !o.empty() && o != e.name) {
                    s.name += " / " + o;
                    break;
                }
        }
        s.id = next_id++;
        stops.push_back(std::move(s));
        ++made_;
    }
    if (!made_) return;
    log::info("routegen: " + std::to_string(made_) + " mapped stops no line calls at");
    const auto real = std::count_if(stops.begin(), stops.end(), [](const Stop& s) { return !s.start_only; });
    job.edit([&](Snapshot& s) { s.stops = static_cast<int>(real); });
}
