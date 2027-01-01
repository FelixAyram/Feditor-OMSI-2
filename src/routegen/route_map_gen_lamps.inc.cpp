// Part of route_map_gen.cpp: the street lamps (lamp_looks.hpp says which and where; add_lamps, route_map_gen_build.inc.cpp, puts them there).

// The model of one of the country's own lamps, made when the first one stands. Empty: it could not be written.
fs::path Gen::own_lamp(const LampLook& l) {
    const std::string stem = l.stem();
    std::lock_guard<std::mutex> lk(lamp_mu);
    const auto [it, fresh] = lamp_done.try_emplace(stem, false);
    if (fresh) {
        it->second = !sco_dir.empty() && write_lamp_sco(sco_dir, l);
        if (!it->second) log::warn("routegen: the lamp " + stem + " could not be written to " + path_utf8(sco_dir));
    }
    return it->second ? sco_dir / (stem + ".sco") : fs::path{};
}

// All the streets' lamps, once: those that are mapped, with what is said of them, and a row where they are not.
void Gen::plan_streets_lamps() {
    std::vector<std::pair<std::int64_t, V2d>> v;
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty() || tag(n.tags, "highway") != "street_lamp") continue;
        const std::string &m = tag(n.tags, "lamp_mount"), &s = tag(n.tags, "support"), &y = tag(n.tags, "lamp_type");
        if (m.find("wall") != std::string::npos || m.find("ceiling") != std::string::npos || m == "bollard" || s.find("wall") != std::string::npos || s == "ceiling" || s == "catenary" || y == "floodlight" || y == "bollard") continue;
        v.push_back({id, fr.to_plane(n.lat, n.lon)});
    }
    if (!v.empty()) {
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<V2d> p;
        for (const auto& [id, q] : v) p.push_back(q), lamp_notes.push_back(lamp_told(osm.nodes.at(id).tags));
        lamps_there = lamps_by_street(net, p);
        std::size_t all = 0, few = 0;
        for (std::size_t i = 0; i < lamps_there.size(); ++i)
            if (!lamps_there[i].empty()) (enough_lamps(net.edges[i], lamps_there[i]) ? all : few) += 1;
        log::info("routegen: " + std::to_string(p.size()) + " lamps mapped: " + std::to_string(all) + " streets have theirs, " + std::to_string(few) + " too few of them");
    }
    std::vector<LampKeep> keep;
    for (const auto& s : stops)
        if (!s.start_only) keep.push_back({s.p, 6, false});
    for (const auto& s : stops) // (behind its head, where the doors open and the shelter stands)
        if (!s.start_only && s.edge >= 0 && !net.edges[static_cast<std::size_t>(s.edge)].pieces.empty()) {
            const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
            keep.push_back({s.p - spot(e, s.fwd ? s.s : e.length - s.s).d * (s.fwd ? 7.0 : -7.0), 4, false});
        }
    for (const auto& s : rail_stops)
        if (!s.deep) keep.push_back({s.wait.p, 4, false});
    // nobody's gate nor door: where a drive, steps or a marked way across comes over the sidewalk
    std::set<std::int64_t> made_ways;
    for (const auto& e : net.edges) made_ways.insert(e.way);
    for (const auto& [id, w] : osm.ways) {
        const std::string &hw = tag(w.tags, "highway"), &fw = tag(w.tags, "footway");
        const bool drive = hw == "service" || hw == "track" || drivable(w.tags);
        if ((!drive && fw != "crossing" && hw != "steps") || made_ways.count(id)) continue;
        for (std::size_t i = 1; i < w.nodes.size(); ++i) {
            const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]);
            if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
            const V2d p = fr.to_plane(a->second.lat, a->second.lon), v = fr.to_plane(b->second.lat, b->second.lon) - p;
            const double l = len(v);
            for (double s = 0; s <= l; s += 1.5)
                if (const V2d q = p + v * (s / (std::max)(l, 0.01)); off_asphalt(q) > 0 && off_asphalt(q) < 4) keep.push_back({q, drive ? 2.4 : 1.6, false});
        }
    }
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && (!tag(n.tags, "entrance").empty() || tag(n.tags, "amenity") == "parking_entrance")) keep.push_back({fr.to_plane(n.lat, n.lon), 1.8, false});
    for (const auto& [p, r] : fuel_gates) keep.push_back({p, r + 0.4, false});
    for (const auto& z : zebras) keep.push_back({z.p, 3, true});
    if (opt.signals) // the traffic lights stand at the mouths, and are read from some way off
        for (const auto& e : net.edges) {
            if (e.inner || e.pieces.empty()) continue;
            for (const auto& [c, s] : {std::pair{e.a, 0.0}, std::pair{e.b, e.length}})
                if (c >= 0 && net.clusters[static_cast<std::size_t>(c)].signals) keep.push_back({spot(e, s).p, kSignalKeep, true});
        }
    for (const auto& t : surface())
        for (double s = 0; s <= t.e.length; s += 1.5) keep.push_back({spot(t.e, s).p, 2, false});
    for (const auto& k : keep) // (for those that are moved later, add_lamps; the lights' posts it knows by themselves)
        if (k.r != kSignalKeep) lamps_keep[cell(k.p)].push_back(k);
    lamp_cc = sign_country();
    own_lamps = mine[static_cast<std::size_t>(ObjectKind::lamp)].empty(); // (the user's list goes first)
    lamps_plan = plan_lamps(net, lamp_cc, lamps_there, keep, own_lamps);
    std::map<std::string, int> kinds;
    for (std::size_t i = 0; own_lamps && i < lamps_plan.size(); ++i)
        for (const LampSpot& l : lamps_plan[i]) ++kinds[look_of_spot(net.edges[i], lamp_cc, l, lamp_notes).stem()];
    if (kinds.empty()) return;
    const auto usual = std::max_element(kinds.begin(), kinds.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    for (std::size_t i = 0; i < lamps_plan.size(); ++i)
        for (const LampSpot& l : lamps_plan[i])
            if (const LampLook k = look_of_spot(net.edges[i], lamp_cc, l, lamp_notes); k.stem() == usual->first) {
                // (no place to write them to: the game's, in their usual rows)
                if (own_lamp(k).empty()) own_lamps = false, lamps_plan = plan_lamps(net, lamp_cc, lamps_there, keep, false);
                log::info("routegen: lamps of " + (lamp_cc.empty() ? std::string("no known country") : lamp_cc) + ": " + std::to_string(kinds.size()) + " kinds, most of them " + usual->first + (own_lamps ? "" : " (not written: the game's)"));
                return;
            }
}

// A street's lamps, the same for who puts them there and for who keeps off them.
const std::vector<LampSpot>& Gen::lamps_of(const Edge& e) {
    std::call_once(lamps_once, [&] { plan_streets_lamps(); });
    static const std::vector<LampSpot> none;
    const auto i = static_cast<std::size_t>(&e - net.edges.data());
    return i < lamps_plan.size() ? lamps_plan[i] : none;
}

// One lamp: false where a bridge passes over it so low that it would stick out through its road.
bool Gen::put_lamp(map::MapTileData& t, const Edge& e, const LampSpot& l, V2d q, double z, V2d to_road) {
    const auto mc = opt.omsi_root / "Sceneryobjects" / "Streetobjects_MC";
    double turn = 0; // (one kind of lamp along each street)
    fs::path lamp = listed(ObjectKind::lamp, hash_of(e.way), turn);
    if (lamp.empty() && below_deck(q, z)) return false;
    if (lamp.empty() && own_lamps) lamp = own_lamp(look_of_spot(e, lamp_cc, l, lamp_notes));
    if (lamp.empty()) {
        std::error_code ec;
        lamp = mc / "strlt_str_ufo_big12.sco";
        if ((e.cls.rank < 2 && !l.twin) || !fs::exists(lamp, ec)) lamp = mc / "strlt_gwg_RSp_1.sco", turn = -90; // (its arm goes along its x)
        if (!fs::exists(lamp, ec)) return false;
    }
    const double heading = heading_of(to_road) + turn;
    if (!l.twin) return put(t, lamp, q, z + 0.25, heading, {}, 0, true), true;
    // (between the two halves: on their paving, or on the ground beyond it)
    if (const Beside by = beside(q); by.gap < 0) put(t, lamp, q, by.z + (by.walk && by.side > 0 ? 0.25 : 0.1), heading, {}, 0, true);
    else put(t, lamp, q, 0, heading);
    return true;
}

// A square's or a park's: the user's, the country's, or the game's little one
fs::path Gen::place_lamp(bool plaza) {
    double turn = 0;
    if (const auto own = listed(ObjectKind::lamp, 0, turn); !own.empty()) return own;
    if (const auto ours = own_lamp(square_lamp(sign_country(), plaza)); !ours.empty()) return ours;
    std::error_code ec;
    const auto p = opt.omsi_root / "Sceneryobjects" / "Streetobjects_MC" / "strlt_gwg_torte_1.sco";
    return fs::exists(p, ec) ? p : fs::path{};
}
