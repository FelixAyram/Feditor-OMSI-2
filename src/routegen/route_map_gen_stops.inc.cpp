// Part of route_map_gen.cpp: what stands at the bus stops, as each country has it (stop_looks.hpp says what, stop_models.hpp draws it):
// the post with the stop's name and its lines, the shelter, a bench, a bin, paving, a Metrobus' station. Where the buses halt is
// place_stops' and stays as it is.

struct Gen::StopNotes { // once for the map
    struct Note {
        V2d p;
        const Tags* tags;
    };
    std::vector<Note> stops; // OpenStreetMap's own
    std::vector<V2d> benches, bins, doors;
    std::vector<std::vector<StopLine>> lines; // by Gen::stops
};
struct Gen::StopKit { // of a tile
    StopForms forms;
    unsigned place = 0;
    StopSheet sheet;
    struct One {
        StopBody body;
        const char* stem;
        V2d p;
        double z = 0, heading = 0, lean = 0, metres = 200;
    };
    std::vector<One> v;
};

const Gen::StopNotes& Gen::notes_of_stops() {
    std::call_once(stop_notes_once, [&] {
        auto o = std::make_shared<StopNotes>();
        std::vector<std::int64_t> ids;
        for (const auto& [id, n] : osm.nodes)
            if (!n.tags.empty() && (tag(n.tags, "highway") == "bus_stop" || tag(n.tags, "amenity") == "bench" || tag(n.tags, "amenity") == "waste_basket" || !tag(n.tags, "entrance").empty() || tag(n.tags, "amenity") == "parking_entrance")) ids.push_back(id);
        std::sort(ids.begin(), ids.end());
        for (const auto id : ids) {
            const auto& n = osm.nodes.at(id);
            const V2d p = fr.to_plane(n.lat, n.lon);
            if (tag(n.tags, "highway") == "bus_stop") o->stops.push_back({p, &n.tags});
            else if (const bool thing = tag(n.tags, "amenity") == "bench" || tag(n.tags, "amenity") == "waste_basket"; thing && road_gap(p) < 0.3) continue; // (add_places puts none on a sidewalk)
            else (tag(n.tags, "amenity") == "bench" ? o->benches : tag(n.tags, "amenity") == "waste_basket" ? o->bins : o->doors).push_back(p);
        }
        o->lines.resize(stops.size());
        for (const auto& r : routes) {
            if (r.depot || r.rail || r.v.ref.empty() || r.stops.empty()) continue;
            StopLine l;
            l.ref = r.v.ref;
            for (const auto& q : r.stops) l.stops.push_back(stops[static_cast<std::size_t>(q.second)].name);
            l.to = !r.v.turn.empty() ? r.v.turn : !r.v.to.empty() ? r.v.to : l.stops.back();
            for (std::size_t i = 0; i < r.stops.size(); ++i) {
                l.at = static_cast<int>(i);
                o->lines[static_cast<std::size_t>(r.stops[i].second)].push_back(l);
            }
        }
        stop_notes = std::move(o);
    });
    return *stop_notes;
}

// Empty: the user's own list has signs, or the place has its own (Asturias), or nothing is to be added: they go on as they did.
std::shared_ptr<Gen::StopKit> Gen::stop_kit(const map::MapTileData& t, bool others) {
    if (opt.decor <= 0 || others || !write_stop_kit(sco_dir / "texture")) return {};
    auto k = std::make_shared<StopKit>();
    double la = 0, lo = 0;
    const double half = fr.tile_span() / 2;
    fr.to_latlon(fr.tile_origin(t.grid_x, t.grid_y) + V2d{half, half}, la, lo);
    k->forms = stop_forms(hong_kong ? "HK" : sign_country(), la, lo);
    k->place = hash_of(static_cast<std::int64_t>(std::floor(la * 5)), static_cast<std::int64_t>(std::floor(lo * 5)));
    return k;
}

// The post of a stop and what is round it; shed: with its shelter. top: the sidewalk's height at its head; walk: its width (0: none)
void Gen::dress_stop(map::MapTileData& t, StopKit& kit, const Stop& s, double top, double walk, bool shed) {
    const Edge& e = net.edges[static_cast<std::size_t>(s.edge)];
    const auto& notes = notes_of_stops();
    const double way = s.fwd ? 1.0 : -1.0, kerb = left_hand ? -1.0 : 1.0, k = fr.scale(t.grid_y), half = e.cls.road_half(), q0 = s.fwd ? s.s : e.length - s.s;
    const double z0 = spot(e, q0).z;
    // so far along the way from its head, so far from the kerb; d: the way there
    const auto at = [&](double along, double off, V2d* d = nullptr, double* z = nullptr) {
        const double q = q0 + along * way, c = (std::clamp)(q, 0.0, e.length);
        const Spot o = spot(e, c);
        const V2d f = o.d * way;
        if (d) *d = f;
        if (z) *z = top + o.z - z0;
        return o.p + o.d * (q - c) + right_of(f) * (kerb * (half + off));
    };
    const V2d head = at(0, 0);

    StopFacts facts;
    { // its node: the nearest one, best on this side of the street and of its name
        double best = 32;
        for (const auto& n : notes.stops) {
            double far_ = len(n.p - head);
            if (far_ > 32) continue;
            V2d d;
            (void)at(0, 0, &d);
            if (dot(n.p - head, right_of(d)) * kerb < -half) far_ += 14;
            if (tag(*n.tags, "name") == s.name) far_ -= 10;
            if (far_ < best) best = far_, facts.tags = n.tags;
        }
    }
    const auto near_to = [&](const std::vector<V2d>& v, double r) { return std::any_of(v.begin(), v.end(), [&](V2d p) { return len(p - head) < r; }); };
    facts.bench_there = near_to(notes.benches, 11), facts.bin_there = near_to(notes.bins, 9);
    facts.verge = walk <= 0, facts.walk = walk > 0 ? walk : 3.2;
    facts.big = s.begins > 0 || s.passes >= 4 || s.station;
    facts.seed = hash_of(static_cast<std::int64_t>(std::llround(head.x)), static_cast<std::int64_t>(std::llround(head.y)));
    { // houses all round: an eighth of the ground within 90 m
        std::set<int> seen;
        double built = 0;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = area_grid.find(cell(head + V2d{x * 60.0, y * 60.0}, 100)); it != area_grid.end())
                    for (const int i : it->second)
                        if (const auto& a = areas[static_cast<std::size_t>(i)]; a.kind == 0 && len((a.lo + a.hi) * 0.5 - head) < 90 && seen.insert(i).second) built += area_size(a.p);
        facts.town = built * k * k > 3200 || (areas.empty() && walk >= 2);
    }
    StopText text;
    std::tie(text.name, text.second) = stop_names(s.name, facts.tags, kit.forms.cc);
    const std::size_t me = static_cast<std::size_t>(&s - stops.data());
    text.lines = stop_lines(me < notes.lines.size() ? notes.lines[me] : std::vector<StopLine>{}, facts.tags ? tag(*facts.tags, "route_ref") : std::string());
    facts.lines = static_cast<int>(text.lines.size());
    StopLook look = stop_look(kit.forms, facts, kit.place);
    if (s.depot) look = {}, look.pole = kit.forms.village;

    // ---- is it free there? ----
    const auto lamps = opt.lamps ? lamps_of(e) : std::vector<LampSpot>{}; // (they are put later, and where they are planned)
    const int hand = way * kerb > 0 ? 1 : -1;
    const auto lamp_in = [&](double along, double off, double hl, double hw) {
        return std::any_of(lamps.begin(), lamps.end(), [&](const LampSpot& l) { return l.side == hand && std::fabs(l.s - q0 - along * way) < hl + 0.4 && std::fabs(l.out - off) < hw + 0.5; });
    };
    const auto clear = [&](double along, double off, double hl, double hw, bool strict) { // hl: half its length along the way
        V2d d;
        double z = 0;
        const V2d c = at(along, off, &d, &z), r = right_of(d) * kerb;
        const double q = q0 + along * way;
        if (q - hl < 0.8 || q + hl > e.length - 0.8 || lamp_in(along, off, hl, hw)) return false;
        if (facts.verge && (spot(e, q).kind != 0 || std::fabs(terrain(c) - z) > 0.6)) return false; // (a bridge, a bank)
        if (const int to = s.fwd ? e.b : e.a; hl > 1.5 && to >= 0 && net.clusters[static_cast<std::size_t>(to)].signals && (s.fwd ? e.length - q : q) < hl + 7) return false; // (it would hide the lights)
        for (const double u : {-hl, 0.0, hl})
            for (const double v : {-hw, hw}) {
                const V2d p = c + d * u + r * v;
                if (on_crossing(p) || area_at(p, 1u) >= 0) return false;
                if (facts.verge && (area_at(p, 0x3) >= 0 || road_gap(p) < 0.3 || std::fabs(terrain(p) - terrain(c)) > 0.35)) return false;
                if (const Beside by = beside(p); !facts.verge && by.edge != s.edge && by.side < 0.4) return false; // (another street's asphalt)
                if (len(at(along + u, off + v) - p) > 0.35) return false; // (the street bends away under it)
            }
        for (const auto& o : t.objects) { // (the traffic lights are the crossings')
            const V2d p = fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y) - c;
            if (std::fabs(dot(p, d)) > hl + 0.6 || std::fabs(dot(p, r)) > hw + 0.4) continue;
            const auto name = path_utf8(o.sco_path.filename());
            if (name.rfind("people_", 0) != 0 && name.rfind("bus_stop", 0) != 0) return false;
        }
        for (const auto& o : kit.v)
            if (const V2d p = o.p - c; std::fabs(dot(p, d)) < hl + 2.4 && std::fabs(dot(p, r)) < hw + 1.0) return false;
        for (const auto& z1 : zebras)
            if (const V2d p = z1.p - c; std::fabs(dot(p, d)) < hl + 2.6 && std::fabs(dot(p, r)) < half * 2 + 4) return false;
        if (strict) { // no door behind it without room to come out; a shelter not right against a house, whose doors nobody knows yet
            for (const V2d o : notes.doors)
                if (const V2d p = o - c; std::fabs(dot(p, d)) < hl + 0.5 && dot(p, r) > -hw && dot(p, r) < hw + kFreeWay) return false;
            for (const double u : {-hl, 0.0, hl})
                if (hl > 1.5 && area_at(c + d * u + r * (hw + 0.7), 1u) >= 0) return false;
        }
        return true;
    };

    // ---- the shelter first: when there is no room for it, the post may have more on it ----
    if (shed && look.shed != Shed::none) {
        const bool says = facts.tags && tag(*facts.tags, "shelter") == "yes";
        const auto seat_of = [&](Shed what, bool told) {
            return seat_shed(what, facts.walk, facts.verge, told, [&](double along, double off, double deep, bool strict) { return clear(along, off, look.wide / 2 + 0.15, deep / 2, strict); }, kit.forms.free);
        };
        StopSeat seat = seat_of(look.shed, false);
        if (!seat.ok && !facts.verge && look.shed != Shed::bent) // (the slim one fits by the kerb of a usual sidewalk)
            if (const StopSeat slim = seat_of(Shed::bent, false); slim.ok) {
                seat = slim, look.shed = Shed::bent, look.wide = 4.0;
                if (look.coat == Coat::mosaic || look.coat == Coat::cream || look.coat == Coat::wood) look.coat = Coat::dark;
            }
        if (!seat.ok && says) seat = seat_of(look.shed, true);
        if (seat.ok) {
            look.deep = seat.deep;
            V2d d;
            double z = 0;
            const V2d p = at(seat.along, seat.off, &d, &z);
            kit.v.push_back({stop_shed(kit.sheet, kit.forms, look, text, left_hand), "refugio_parada_", p, facts.verge ? terrain(p) : z, heading_of(d), 0, 240});
        } else look.shed = Shed::none, look.bench = !facts.bench_there && look.seat && facts.walk >= kFreeWay + 0.75;
    } else look.shed = Shed::none;

    V2d d;
    double z = 0;
    const double off = pole_off(pole_reach(look.pole), walk);
    double along = look.pole == Pole::board ? 1.2 : 0.5;
    const auto post_free = [&](double a) { // (the stop has its post in any case: where nothing is in its way, if there is such a place)
        const double hl = look.pole == Pole::board ? 0.9 : 0.1;
        V2d way_;
        const V2d p = at(a, off, &way_);
        if (lamp_in(a, off, hl, 0.25) || on_crossing(p)) return false;
        if (const Beside by = beside(p); by.edge != s.edge && by.side < 0.3) return false;
        for (const auto& o : kit.v)
            if (const V2d v = o.p - p; std::fabs(dot(v, way_)) < hl + (o.stem[0] == 'r' ? 2.7 : 0.9) && std::fabs(dot(v, right_of(way_))) < 1.2) return false;
        for (const auto& o : t.objects) {
            const V2d v = fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y) - p;
            if (std::fabs(dot(v, way_)) > hl + 0.5 || std::fabs(dot(v, right_of(way_))) > 0.6) continue;
            const auto name = path_utf8(o.sco_path.filename());
            if (name.rfind("people_", 0) != 0 && name.rfind("bus_stop", 0) != 0) return false;
        }
        return true;
    };
    for (const double by : {0.0, 0.8, -0.8, 1.6, -1.6})
        if (post_free(along + by)) { along += by; break; }
    const V2d foot = at(along, off, &d, &z), r = right_of(d) * kerb;
    StopGround g;
    g.walk = facts.walk;
    g.at = [&](double a, double o) {
        double h = 0;
        const V2d p = at(a, o, nullptr, &h), v = (p - foot) * k;
        return P3m{dot(v, r), dot(v, d), (facts.verge ? terrain(p) : h) - z};
    };
    if (look.bench)
        for (const double a : {3.3, -4.4, 4.6})
            if (g.bench == 0 && clear(a, facts.walk - 0.32, 0.85, 0.28, true)) g.bench = a;
    if (look.bin)
        for (const double a : {1.6, 2.1})
            if (g.bin == 0 && look.pole != Pole::board && clear(a, 0.72, 0.25, 0.22, true)) g.bin = a;
    if (look.tactile && !clear(-1.5, facts.walk / 2, 0.45, (std::max)(0.1, facts.walk / 2 - 0.35), false)) look.tactile = false;
    kit.v.push_back({stop_post(kit.sheet, kit.forms, look, text, g, left_hand), "poste_parada_", foot, z, heading_of(d), 0, 190});
}

// One of a row in a bus station, its middle at p
void Gen::lone_shed(StopKit& kit, const Stop& s, V2d p, double z, double heading, double walk) {
    static const Tags yes{{"shelter", "yes"}, {"lit", "yes"}};
    StopFacts f;
    f.tags = &yes, f.walk = (std::max)(2.4, walk), f.big = true, f.seed = hash_of(static_cast<std::int64_t>(std::llround(s.p.x)), static_cast<std::int64_t>(std::llround(s.p.y)));
    StopLook l = stop_look(kit.forms, f, kit.place);
    l.live = false, l.wide = (std::min)(l.wide, 5.4);
    if (l.shed == Shed::none) return;
    StopText text;
    std::tie(text.name, text.second) = stop_names(s.name, nullptr, kit.forms.cc);
    kit.v.push_back({stop_shed(kit.sheet, kit.forms, l, text, left_hand), "refugio_parada_", p, z, heading, 0, 240});
}

// A Metrobus' station instead of the plain one (write_station_sco): p on its edge, its middle; lean: how it rises along the way
void Gen::dress_station(StopKit& kit, const Stop& s, V2d p, double z, double heading, double lean) {
    const auto& notes = notes_of_stops();
    const std::size_t me = static_cast<std::size_t>(&s - stops.data());
    StopText text;
    std::tie(text.name, text.second) = stop_names(s.name, nullptr, kit.forms.cc);
    text.lines = stop_lines(me < notes.lines.size() ? notes.lines[me] : std::vector<StopLine>{}, {});
    kit.v.push_back({stop_station(kit.sheet, kit.forms, text, s.plat * 0.1, s.plat_len, hash_of(static_cast<std::int64_t>(std::llround(p.x)), static_cast<std::int64_t>(std::llround(p.y))), left_hand), "anden_metrobus_", p, z, heading, lean, 420});
}

// A post by itself, beside a tram's track
void Gen::lone_post(StopKit& kit, const std::string& name, const Tags& tags, V2d p, double z, double heading) {
    StopLook l;
    l.pole = kit.forms.town, l.times = kit.forms.times >= 0.5f;
    StopText text;
    std::tie(text.name, text.second) = stop_names(name, &tags, kit.forms.cc);
    text.lines = stop_lines({}, tag(tags, "route_ref"));
    kit.v.push_back({stop_post(kit.sheet, kit.forms, l, text, {}, left_hand), "poste_parada_t_", p, z, heading, 0, 190});
}

// The tile's picture, then its models, each an object of its own: whoever moves a stop in the editor moves them too
void Gen::finish_stops(map::MapTileData& t, StopKit& kit, const std::string& mark) {
    if (kit.v.empty()) return;
    const std::string of = std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y), tex = "f4_paradas_" + mark + of;
    Image day, night;
    std::error_code ec;
    fs::create_directories(sco_dir / "texture", ec);
    if (!kit.sheet.draw(day, night) || !save_dds(sco_dir / "texture" / (tex + ".dds"), day) || (kit.sheet.lit() && !save_dds(sco_dir / "texture" / (tex + "_n.dds"), night)))
        return log::warn("routegen: could not write the stops' picture " + tex);
    int n = 0, sheds = 0;
    for (auto& o : kit.v) {
        const std::string stem = o.stem + of + "_" + std::to_string(++n);
        sheds += o.stem[0] == 'r';
        if (!write_stop_sco(sco_dir, stem, std::move(o.body), kit.sheet, tex + ".dds", o.metres)) {
            log::warn("routegen: could not write " + stem);
            continue;
        }
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), o.p, o.z, o.heading, {}, 0, true);
        if (o.lean != 0) t.objects.back().rotation_deg.y = static_cast<float>(-std::atan(o.lean) * 180.0 / kPi);
    }
    log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": stops as in \"" + kit.forms.cc + "\": " + std::to_string(n) + " things, " + std::to_string(sheds) + " shelters");
}
