// Part of route_map_gen.cpp: what stands on the sidewalks and at the corners besides lamps, trees and signs (corner_things.hpp says what a
// country has there and where). The mapped ones first, where they are; then what there nearly always is where nobody has mapped it.

struct Gen::Corners {
    corners::Kit kit;
    struct Mapped {
        std::int64_t id = 0;
        V2d p;
        corners::Told told;
    };
    std::map<TileKey, std::vector<Mapped>> mapped;
    bool enough[corners::kThings]{}; // they are all mapped: none by rule
    std::map<std::pair<int, int>, std::vector<std::pair<int, V2d>>> known; // the mapped ones' kinds, by 60 m
    std::map<std::pair<int, int>, std::vector<V2d>> shops;                 // by 45 m
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, double>>> gates; // by 8 m: where a drive, steps or a marked way across comes over the sidewalk, a door, a way down to an underground
    // is p nearer than r to one?
    [[nodiscard]] bool at_gate(V2d p, double r) const {
        const auto q = cell(p, 8);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = gates.find({q.first + a, q.second + b}); it != gates.end())
                    for (const auto& [o, w] : it->second)
                        if (len(o - p) < w + r) return true;
        return false;
    }
    corners::Lines lines;
    std::map<TileKey, std::vector<int>> poles, spans;
};

// Asked for by itself, beside the streets: they are kept in a file of their own, and without an answer the rules do.
void Gen::fetch_things() {
    if (opt.decor <= 0 || cross_only || things_.valid()) return;
    std::map<std::pair<int, int>, Box> parts;
    for (const auto& k : tiles) {
        const V2d o = fr.tile_origin(k.first, k.second);
        Box b;
        fr.to_latlon(o, b.s, b.w);
        fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.n, b.e);
        const auto [it, fresh] = parts.try_emplace({down(k.first, 8), down(k.second, 8)}, b);
        if (!fresh) it->second = {(std::min)(it->second.s, b.s), (std::min)(it->second.w, b.w), (std::max)(it->second.n, b.n), (std::max)(it->second.e, b.e)};
    }
    std::vector<std::string> asks;
    int n = 0;
    for (const auto& [c, b] : parts) {
        char bb[128];
        std::snprintf(bb, sizeof(bb), "(%.4f,%.4f,%.4f,%.4f)", b.s, b.w, b.n, b.e);
        if (n++ % 6 == 0) asks.emplace_back();
        asks.back() += corners::question(bb);
    }
    const fs::path cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;
    things_ = std::async(std::launch::async, [asks, cache, stop = far_stop, &job = job] {
        auto all = std::make_unique<OsmData>();
        std::error_code ec;
        for (const auto& ask : asks) {
            if (job.cancelled() || *stop) return all;
            char fn[64];
            std::snprintf(fn, sizeof(fn), "things_%016zx.json", std::hash<std::string>{}(ask + "1"));
            const fs::path file = cache / fn;
            std::string t, err;
            OsmData d;
            const auto kept = [&] {
                std::ifstream in(file, std::ios::binary);
                t.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                if (!t.empty() && !parse_osm_json(t, d)) t.clear(), d = {};
            };
            const bool have = fs::exists(file, ec);
            if (have && !osm_stale(file)) kept();
            if (t.empty()) {
                t = overpass_raced("[out:json][timeout:60];(" + ask + ")->.a;.a out body;.a >;out skel qt;", err, &job, 2);
                if (!t.empty() && parse_osm_json(t, d)) std::ofstream(file, std::ios::binary | std::ios::trunc).write(t.data(), static_cast<std::streamsize>(t.size()));
                else if (t.clear(), d = {}; have) kept();
                if (t.empty()) log::warn("routegen: the corners' things: " + err);
            }
            for (auto& [id, q] : d.nodes) {
                auto& o = all->nodes[id];
                o.lat = q.lat, o.lon = q.lon;
                if (!q.tags.empty()) o.tags = std::move(q.tags);
            }
            for (auto& [id, w] : d.ways) all->ways[id] = std::move(w);
        }
        return all;
    });
}

// How much goes on there: 0 nobody lives there, 1 houses, 2 a town, 3 shops
int Gen::street_life(const Corners& c, const Edge& e, V2d p) const {
    int shops = 0, n = 0;
    double floors = 0;
    const auto s = cell(p, 45), q = cell(p);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b) {
            if (const auto it = c.shops.find({s.first + a, s.second + b}); it != c.shops.end())
                for (const V2d o : it->second) shops += len(o - p) < 45 ? 2 : 0;
            if (const auto it = lot_at.find({q.first + a, q.second + b}); it != lot_at.end())
                for (const Lot* l : it->second)
                    if (len(l->c - p) < 40) ++n, floors += (std::min)(l->h.floors, 12), shops += l->h.kind == Built::shop;
        }
    if (lot_at.empty()) return e.cls.rank >= 1 ? 2 : e.highway == "residential" || e.highway == "living_street" ? 1 : 0; // (made without houses)
    if (!n) return shops >= 4 ? 2 : 0;
    floors /= n;
    if (shops >= 6 || (shops >= 2 && floors >= 3.5) || floors >= 7) return 3;
    return floors >= 2.7 || shops >= 2 || (n >= 7 && e.cls.rank >= 1) ? 2 : 1;
}

Gen::Corners& Gen::corners_of() {
    std::call_once(corners_once, [&] {
        const auto o = std::make_shared<Corners>();
        o->kit = corners::kit_of(hong_kong ? "HK" : sign_country());
        // ---- the mapped ones ----
        std::map<std::int64_t, std::pair<V2d, Tags>> all;
        for (auto& q : corner_told) all.try_emplace(q.id, q.p, std::move(q.tags)); // (plan_decor's)
        std::unique_ptr<OsmData> d;
        if (things_.valid()) { // (it was asked for when the map was begun; the tiles do not wait for a server that does not answer)
            if (things_.wait_for(std::chrono::seconds(60)) == std::future_status::ready) d = things_.get();
            else log::warn("routegen: the corners' things: no answer yet, done without");
        }
        if (d) {
            for (const auto& [id, n] : d->nodes)
                if (!n.tags.empty()) all.try_emplace(id, fr.to_plane(n.lat, n.lon), n.tags);
            for (const auto& [id, w] : d->ways) { // (a stand drawn with its outline: its middle)
                V2d c{};
                double m = 0;
                for (const auto q : w.nodes)
                    if (const auto it = d->nodes.find(q); it != d->nodes.end()) c = c + fr.to_plane(it->second.lat, it->second.lon), m += 1;
                if (m > 0) all.try_emplace(-id, c * (1 / m), w.tags);
            }
        }
        std::size_t many[corners::kThings]{}, sum = 0;
        for (const auto& [id, q] : all) {
            const corners::Told told_ = corners::told_by(q.second, o->kit);
            if (told_.what == corners::Thing::count) continue;
            TileKey k;
            fr.tile_of(q.first, k.first, k.second);
            if (!tile_order.count(k)) continue;
            if (told_.what == corners::Thing::kiosk && area_at(q.first, 0x1) >= 0) continue; // (a shop in a house)
            o->mapped[k].push_back({id, q.first, told_});
            o->known[cell(q.first, 60)].push_back({static_cast<int>(told_.what), q.first});
            ++many[static_cast<int>(told_.what)], ++sum;
        }
        for (const auto& [id, n] : osm.nodes)
            if (!n.tags.empty() && (!tag(n.tags, "shop").empty() || tag(n.tags, "amenity") == "restaurant" || tag(n.tags, "amenity") == "cafe" || tag(n.tags, "amenity") == "bar" || tag(n.tags, "amenity") == "fast_food" ||
                                    tag(n.tags, "amenity") == "pharmacy" || tag(n.tags, "amenity") == "bank" || tag(n.tags, "amenity") == "ice_cream")) {
                const V2d p = fr.to_plane(n.lat, n.lon);
                o->shops[cell(p, 45)].push_back(p);
            }
        // ---- what stays open ----
        const auto keep = [&](V2d p, double r) { o->gates[cell(p, 8)].push_back({p, r}); };
        for (const auto& [p, r] : fuel_gates) keep(p, r);
        std::set<std::int64_t> streets;
        for (const auto& e : net.edges) streets.insert(e.way);
        for (const auto& [id, w] : osm.ways) {
            const std::string &hw = tag(w.tags, "highway"), &fw = tag(w.tags, "footway");
            const bool drive = hw == "service" || hw == "track" || drivable(w.tags);
            if ((!drive && fw != "crossing" && hw != "steps") || streets.count(id)) continue;
            for (std::size_t i = 1; i < w.nodes.size(); ++i) {
                const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]);
                if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
                const V2d p = fr.to_plane(a->second.lat, a->second.lon), v = fr.to_plane(b->second.lat, b->second.lon) - p;
                const double l = len(v);
                for (double s = 0; s <= l; s += 1.5)
                    if (const V2d q = p + v * (s / (std::max)(l, 0.01)); off_asphalt(q) > 0 && off_asphalt(q) < 4) keep(q, drive ? 2.2 : 1.5);
            }
        }
        for (const auto& [id, n] : osm.nodes) {
            if (n.tags.empty()) continue;
            const std::string& rail = tag(n.tags, "railway");
            if (rail == "subway_entrance" || rail == "train_station_entrance") keep(fr.to_plane(n.lat, n.lon), 3.5);
            else if (!tag(n.tags, "entrance").empty() || tag(n.tags, "amenity") == "parking_entrance") keep(fr.to_plane(n.lat, n.lon), 1.5);
        }
        // ---- which kinds are mapped as they are ----
        std::vector<std::pair<int, double>> metres;
        std::vector<int> life(net.edges.size(), 0);
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const Edge& e = net.edges[i];
            if (e.old || e.inner || e.pieces.empty() || e.cls.rank >= 3 || e.cls.bike || e.cls.bus_lane) continue;
            life[i] = street_life(*o, e, spot(e, e.length / 2).p);
            metres.push_back({life[i], e.length * ((e.cls.side_l_dm >= 15) + (e.cls.side_r_dm >= 15))});
        }
        for (const auto& r : o->kit.rules) o->enough[static_cast<int>(r.what)] = r.row != corners::Row::road && corners::enough_mapped(many[static_cast<int>(r.what)], corners::usual_count(r, metres));
        // ---- the poles with their wires ----
        if (o->kit.wires > 0) {
            std::call_once(bents_once, [&] { plan_bents(); }); // (none in a column, nor through a railway's deck)
            std::set<std::pair<int, int>> railed; // (a tram's or a trolleybus' wires are there already)
            for (const auto& t : surface())
                for (double q = 0; !t.e.pieces.empty() && q <= t.e.length; q += 6) railed.insert(cell(spot(t.e, q).p, 10));
            std::map<std::pair<int, int>, std::vector<std::pair<V2d, double>>> there; // by 8 m: the lamps, and where the lights stand
            for (const Edge& e : net.edges) {
                if (e.inner || e.pieces.empty() || e.cls.rank >= 3) continue;
                if (opt.lamps)
                    for (const LampSpot& l : lamps_of(e)) {
                        const Spot s = spot(e, l.s);
                        const V2d p = s.p + right_of(s.d) * (l.side * (e.cls.road_half() + l.out));
                        there[cell(p, 8)].push_back({p, 1.3});
                    }
                for (const auto& [ci, end, way] : {std::tuple{e.a, 0.0, 1.0}, std::tuple{e.b, e.length, -1.0}})
                    if (ci >= 0 && net.clusters[static_cast<std::size_t>(ci)].signals)
                        for (const double in : {0.5, 3.0})
                            for (const double side : {-1.0, 1.0}) {
                                const Spot s = spot(e, (std::clamp)(end + way * in, 0.0, e.length));
                                const V2d p = s.p + right_of(s.d) * (side * (e.cls.road_half() + 0.5));
                                there[cell(p, 8)].push_back({p, 2.2});
                            }
            }
            o->lines = corners::plan_lines(net, [&](int i) {
                const Edge& e = net.edges[static_cast<std::size_t>(i)];
                const int l = life[static_cast<std::size_t>(i)];
                if (l < 1 || l > (o->kit.wires == 1 ? 1 : 2) + (o->kit.wires == 2 && e.cls.rank == 0) || e.cls.rank > (o->kit.wires == 1 ? 1 : 2) || e.cls.bus_lane || e.cls.bike || tag(e.tags, "trolley_wire") == "yes") return 0;
                const auto c = cell(spot(e, e.length / 2).p, 10);
                for (int a = -1; a <= 1; ++a)
                    for (int b = -1; b <= 1; ++b)
                        if (railed.count({c.first + a, c.second + b})) return 0;
                // (the same side all along a street, whichever way its pieces were drawn; one street in six has them under the ground)
                const unsigned h = hash_of(static_cast<std::int64_t>(std::hash<std::string>{}(e.name.empty() ? std::to_string(e.way) : e.name)), 201);
                if (h % 6 == 0) return 0;
                const V2d r = right_of(spot(e, e.length / 2).d);
                const int side = ((std::fabs(r.x) > std::fabs(r.y) ? r.x : r.y) > 0) == (h / 6 % 2 == 0) ? 1 : -1;
                const auto wide = [&](int q) { return q < 0 ? e.cls.side_l_dm : e.cls.side_r_dm; };
                return wide(side) >= 14 ? side : wide(-side) >= 14 ? -side : 0;
            }, [&](V2d p) {
                TileKey k;
                fr.tile_of(p, k.first, k.second);
                if (!tile_order.count(k) || on_crossing(p) || off_asphalt(p) < 0.3 || area_at(p, 0x1) >= 0 || o->at_gate(p, 0.3)) return false;
                if (const auto it = deck_keep.find(k); it != deck_keep.end() && std::any_of(it->second.begin(), it->second.end(), [&](const auto& q) { return len(q.first - p) < q.second; })) return false;
                const auto at = cell(p, 8);
                for (int a = -1; a <= 1; ++a)
                    for (int b = -1; b <= 1; ++b)
                        if (const auto it = there.find({at.first + a, at.second + b}); it != there.end())
                            for (const auto& [q, r] : it->second)
                                if (len(q - p) < r) return false;
                return std::none_of(stops.begin(), stops.end(), [&](const Stop& q) { return len(q.p - p) < 6; }) && std::none_of(zebras.begin(), zebras.end(), [&](const Zebra& q) { return len(q.p - p) < 5; });
            });
            const auto on = [&](V2d p) {
                TileKey k;
                fr.tile_of(p, k.first, k.second);
                return k;
            };
            const auto& v = o->lines.poles;
            for (std::size_t i = 0; i < v.size(); ++i) o->poles[on(v[i].p)].push_back(static_cast<int>(i));
            for (std::size_t i = 0; i < o->lines.spans.size(); ++i) {
                const auto& [a, b] = o->lines.spans[i];
                o->spans[on((v[static_cast<std::size_t>(a)].p + v[static_cast<std::size_t>(b)].p) * 0.5)].push_back(static_cast<int>(i));
            }
        }
        log::info("routegen: the corners as in \"" + o->kit.cc + "\": " + std::to_string(sum) + " things mapped, " + std::to_string(o->lines.poles.size()) + " poles with wires");
        corners_ = o;
    });
    return *corners_;
}

// Where trees keep off: the poles
std::vector<V2d> Gen::pole_feet(const TileKey& k) {
    std::vector<V2d> v;
    if (opt.decor <= 0) return v;
    const Corners& c = corners_of();
    if (const auto it = c.poles.find(k); it != c.poles.end())
        for (const int i : it->second) v.push_back(c.lines.poles[static_cast<std::size_t>(i)].p);
    return v;
}

// (after the trees: they stand where the photo has them, and each gets its square of earth)
void Gen::add_corner_things(map::MapTileData& t) {
    using corners::Thing;
    if (opt.decor <= 0) return;
    const Corners& c = corners_of();
    const TileKey here{t.grid_x, t.grid_y};
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), k = fr.scale(t.grid_y);
    const auto in_tile = [&](V2d p) {
        TileKey q;
        fr.tile_of(p, q.first, q.second);
        return q == here;
    };

    // ---- the meshes: sixteen of a tile, each gone from where it is too far to be seen ----
    constexpr int kParts = 4;
    struct Part {
        o3d::WritableMesh m, walls, wires;
        V2d c;
        double z = 0;
    };
    std::map<std::pair<int, int>, Part> made_;
    const auto part_at = [&](V2d p) -> Part& {
        const auto third = [&](double x) { return (std::clamp)(static_cast<int>(std::floor(x * kParts / span)), 0, kParts - 1); };
        const std::pair<int, int> q{third(p.x - org.x), third(p.y - org.y)};
        const auto [it, fresh] = made_.try_emplace(q);
        if (fresh) it->second.c = org + V2d{(q.first + 0.5) * span / kParts, (q.second + 0.5) * span / kParts}, it->second.z = terrain(it->second.c);
        return it->second;
    };

    // ---- what is there already ----
    struct Round {
        V2d p;
        double r;
        bool walk; // on a sidewalk: 1.2 m stay free between it and what stands across
    };
    std::map<std::pair<int, int>, std::vector<Round>> full; // by 8 m
    const auto block = [&](V2d p, double r, bool flat = false) {
        const Beside by = beside(p);
        full[cell(p, 8)].push_back({p, r, !flat && by.walk && by.side > 0 && by.gap < 0});
    };
    std::vector<V2d> trunks;
    std::vector<std::pair<V2d, V2d>> posts; // the lamps, and the way each looks
    std::vector<std::pair<V2d, V2d>> heads; // the traffic lights
    for (const auto& o : t.objects) {
        const auto name = path_utf8(o.sco_path.filename());
        const auto is = [&](const char* s) { return name.rfind(s, 0) == 0; };
        if (is("casas_") || is("bordes_") || is("tumbas_") || is("afuera_") || is("via_") || is("cruce_") || is("placas_") || is("pasos_") || is("fotos_") || is("cables_") || is("decorado_") || is("bosque_") || is("fondo_") || is("ladera_") || is("muelle_")) continue;
        const V2d p = fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y);
        if (is("reja_")) { // (Britain's railings, six metres each)
            for (int i = -2; i <= 2; ++i) block(p + dir_of_heading(o.rotation_deg.x) * (i * 1.4), 0.25);
            continue;
        }
        const bool tree = o.obj_type == 4 || std::any_of(trees.begin(), trees.end(), [&](const TreeKind& q) { return q.sco == o.sco_path; });
        if (o.varparent_id != 0) heads.push_back({p, dir_of_heading(o.rotation_deg.x)}); // (a crossing's children)
        if (tree) trunks.push_back(p);
        else if (is("strlt_") || is("farol_")) posts.push_back({p, dir_of_heading(o.rotation_deg.x)});
        block(p, tree ? 0.35 : is("car_park") ? 2.4 : is("flecha_") || is("limite_") || is("parada_") || is("lomo_") ? 2.6 : is("contenedor_") ? 1.1 : is("parkbench") ? 0.9 : is("strlt_") || is("farol_") ? 0.2 : is("refugio_parada_") ? 2.6 : 0.4);
    }
    for (const V2d p : plate_feet(here)) block(p, 0.15);
    if (const auto it = c.poles.find(here); it != c.poles.end())
        for (const int i : it->second) block(c.lines.poles[static_cast<std::size_t>(i)].p, 0.25);
    for (const auto& o : surface()) // (a tramway in the street, a railway over it)
        for (double q = 0; !o.e.pieces.empty() && q <= o.e.length; q += 1.5)
            if (const V2d p = spot(o.e, q).p; in_tile(p)) block(p, 1.3, true);
    for (int a = -1; a <= 1; ++a) // the columns under what is up in the air (a tile's next to this one may stand at its edge)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = carried.find({here.first + a, here.second + b}); it != carried.end())
                for (const auto& q : it->second.bents)
                    for (const auto& f : q.feet) block(q.p + right_of(q.d) * f.x, (std::max)(f.a, f.b));
    // (what others keep merged in a cell and tell apart - the shops' tables, the crossings' gear - where the map has them)
    const auto told_by_others = [&](auto& g) {
        if constexpr (requires { g.shop_feet(here); })
            for (const auto& [p, r] : g.shop_feet(here)) block(p, r);
        if constexpr (requires { g.foot_taken(t); })
            for (const auto& [p, r] : g.foot_taken(t)) block(p, r);
    };
    told_by_others(*this);

    // the doors and the garages near a place, as the fronts' photographs have them
    struct Door {
        V2d p, d;
        double half;
        bool garage;
    };
    std::map<const Lot*, std::vector<Door>> doors;
    const auto blocks_door = [&](V2d p, V2d d, double half, bool big) { // d: along the street
        const auto q = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = lot_at.find({q.first + a, q.second + b}); it != lot_at.end())
                    for (const Lot* l : it->second) {
                        if (l->stock >= 0 || !l->skins.empty() || len(l->c - p) > 26) continue;
                        const auto [at, fresh] = doors.try_emplace(l);
                        if (fresh)
                            for (const auto& o : openings_of(l->h)) {
                                if (o.kind == FrontOpening::bay || o.wall >= l->h.poly.size()) continue;
                                const V2d x = l->h.poly[o.wall], w = norm(l->h.poly[(o.wall + 1) % l->h.poly.size()] - x);
                                at->second.push_back({x + w * ((o.s0 + o.s1) / 2), w, (o.s1 - o.s0) / 2, o.kind == FrontOpening::garage});
                            }
                        for (const Door& o : at->second) {
                            if (std::fabs(dot(o.d, d)) < 0.7) continue; // (it is on another street)
                            const V2d v = o.p - p;
                            const double by = std::fabs(dot(v, d)), away = std::fabs(cross(d, v));
                            if (away < (o.garage || big ? 9.0 : 1.9) && by < half + o.half + (o.garage ? 0.4 : 0.25)) return true;
                        }
                    }
        return false;
    };
    // Is there room for it, its margins and all? flat: it lies on the ground
    const auto fits = [&](const corners::ThingAt& q, double margin, bool flat) {
        const corners::Extent x = corners::extent_of(q);
        const V2d f = norm(q.face), r = right_of(f), d = q.edge >= 0 ? spot(net.edges[static_cast<std::size_t>(q.edge)], q.s).d : r;
        if (!in_tile(q.p) || on_crossing(q.p)) return false;
        const double reach = std::hypot(x.half, x.deep) + 3;
        const auto lo = cell(q.p - V2d{reach, reach}, 8), hi = cell(q.p + V2d{reach, reach}, 8);
        for (int a = lo.first; a <= hi.first; ++a)
            for (int b = lo.second; b <= hi.second; ++b)
                if (const auto it = full.find({a, b}); it != full.end())
                    for (const Round& o : it->second) {
                        const V2d v = (o.p - q.p) * k;
                        if (std::hypot((std::max)(0.0, std::fabs(dot(v, r)) - x.half), (std::max)(0.0, std::fabs(dot(v, f)) - x.deep)) < o.r + margin) return false;
                        if (o.walk && !flat && q.edge >= 0 && corners::narrows(q, d, v, o.r)) return false;
                    }
        if (q.row == corners::Row::road) // (a patch would lie over a zebra's stripes)
            return std::none_of(stops.begin(), stops.end(), [&](const Stop& s) { return len(s.p - q.p) < 9; }) && (q.what != Thing::patch || std::none_of(zebras.begin(), zebras.end(), [&](const Zebra& z) { return len(z.p - q.p) < 7; }));
        for (const double a : {-1.0, 1.0})
            for (const double b : {-1.0, 1.0}) {
                const V2d p = q.p + r * (a * x.half / k) + f * (b * x.deep / k);
                if (off_asphalt(p) < 0.2 || on_crossing(p) || area_at(p, 0x3) >= 0) return false;
            }
        if (flat) return true;
        for (const auto& [p, looks] : heads)
            if (corners::hides_light(q, looks, (q.p - p) * k)) return false;
        for (double a = -x.half;; a += 1) { // nobody's drive nor door
            const double at = (std::min)(a, x.half);
            if (c.at_gate(q.p + r * (at / k), x.deep)) return false;
            if (at >= x.half) break;
        }
        const double half = std::fabs(dot(r, d)) * x.half + std::fabs(dot(f, d)) * x.deep;
        for (const auto& s : stops) { // not where people get on and off, nor along the bus that stands there
            if (len(s.p - q.p) > 24) continue;
            if (len(s.p - q.p) < 6 + half) return false;
            if (s.edge == q.edge && q.edge >= 0 && q.row != corners::Row::wall) {
                const double at = s.fwd ? s.s : net.edges[static_cast<std::size_t>(q.edge)].length - s.s, ahead = (q.s - at) * (s.fwd ? 1 : -1);
                if ((s.fwd ? 1 : -1) * (left_hand ? -1 : 1) == q.side && ahead > -14 - half && ahead < 6 + half) return false;
            }
        }
        for (const auto& z : zebras)
            if (len(z.p - q.p) < 26 && std::fabs(dot(z.p - q.p, d)) < half + 3.0 && std::fabs(cross(d, z.p - q.p)) < (q.edge >= 0 ? net.edges[static_cast<std::size_t>(q.edge)].cls.half() + 1 : 9)) return false;
        return q.edge < 0 || !blocks_door(q.p, d, half, q.row == corners::Row::wall || half > 0.8);
    };
    std::map<int, std::vector<V2d>> same; // by kind: those of the tile
    int n_mapped = 0, n_rule = 0, n_flat = 0;
    const auto put_thing = [&](const corners::ThingAt& q, bool flat) {
        Part& m = part_at(q.p);
        corners::draw(m.m, c.kit, q, (q.p - m.c) * k, q.z - m.z);
        const corners::Extent x = corners::extent_of(q);
        if (x.solid && !flat) corners::draw_walls(m.walls, q, (q.p - m.c) * k, q.z - m.z);
        const V2d r = right_of(norm(q.face));
        const int n = (std::max)(1, static_cast<int>(std::ceil(x.half / (std::max)(0.2, x.deep))));
        if (!flat || q.what == Thing::patch || q.what == Thing::lid || q.what == Thing::cover) // (as so many rounds beside each other)
            for (int i = 0; i < n; ++i) block(q.p + r * ((n == 1 ? 0.0 : (2.0 * i / (n - 1) - 1) * (x.half - x.deep)) / k), x.deep, flat);
        same[static_cast<int>(q.what)].push_back(q.p);
        ++(flat ? n_flat : q.id ? n_mapped : n_rule);
    };

    // ---- the streets of this tile ----
    struct Mine {
        int i;
        std::vector<char> life[2]; // every 8 m, its left, its right
        bool railed[2]{};
        bool side[2]{};            // a sidewalk with something behind it: not half of a median
    };
    std::vector<Mine> mine_;
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const Edge& e = net.edges[i];
        if (e.old || e.inner || e.pieces.empty() || e.length < 9 || e.cls.bike || e.cls.foot || e.cls.bus_lane || e.cls.rank >= 3) continue;
        const Spot mid = spot(e, e.length / 2);
        const V2d off = mid.p - org - V2d{span / 2, span / 2};
        if ((std::max)(std::fabs(off.x), std::fabs(off.y)) > span / 2 + e.length / 2 + 20) continue;
        bool near_ = false;
        for (double s = 0; s <= e.length && !near_; s += 20) {
            const V2d p = spot(e, s).p - org;
            near_ = p.x > -20 && p.y > -20 && p.x < span + 20 && p.y < span + 20;
        }
        if (!near_) continue;
        Mine m;
        m.i = static_cast<int>(i);
        for (const int s : {0, 1}) {
            const double way = s ? 1.0 : -1.0, wide = 0.1 * (s ? e.cls.side_r_dm : e.cls.side_l_dm);
            m.side[s] = wide >= 1.4 && off_asphalt(mid.p + right_of(mid.d) * (way * (e.cls.road_half() + wide + 1.2))) > 0.2;
            for (double q = 4; q < e.length + 4; q += 8) {
                const Spot o = spot(e, (std::min)(q, e.length));
                m.life[s].push_back(static_cast<char>(street_life(c, e, o.p + right_of(o.d) * (way * (e.cls.half() + 6)))));
            }
        }
        mine_.push_back(std::move(m));
    }
    const auto life_on = [&](const Mine& m, double s, int side) {
        const auto& v = m.life[side > 0];
        return v.empty() ? 0 : static_cast<int>(v[(std::min)(v.size() - 1, static_cast<std::size_t>((std::max)(0.0, s) / 8))]);
    };

    // ---- the railings between the carriageway and who walks ----
    int bays = 0;
    constexpr double kRailOff = 0.45;
    const auto rail_along = [&](const Edge& e, int side, double from, double to) {
        const int shape = c.kit.of(Thing::rail).shape, n = (std::max)(1, static_cast<int>(std::lround((to - from) / (shape == 0 ? 3.0 : 2.0))));
        std::vector<std::pair<V2d, double>> run;
        Part* in = nullptr;
        const auto done = [&] {
            if (run.size() >= 2) corners::draw_rail(in->m, c.kit, run), bays += static_cast<int>(run.size()) - 1;
            run.clear();
        };
        for (int i = 0; i <= n; ++i) {
            const Spot o = spot(e, from + (to - from) * i / n);
            const V2d p = o.p + right_of(o.d) * (side * (e.cls.road_half() + kRailOff));
            if (o.kind != 0 || !in_tile(p) || off_asphalt(p) < 0.2 || on_crossing(p)) {
                done();
                continue;
            }
            Part* q = &part_at(p);
            if (in != q && run.size() >= 1) { // (one bay more, so that it goes on in the next part)
                run.push_back({(p - in->c) * k, o.z + 0.25 - in->z});
                done();
            }
            in = q, run.push_back({(p - in->c) * k, o.z + 0.25 - in->z});
        }
        done();
    };
    for (Mine& m : mine_) {
        const Edge& e = net.edges[static_cast<std::size_t>(m.i)];
        if (c.kit.rails == 0 || e.cls.rank < 1 || e.length < 14) continue;
        const auto lights = [&](int ci) { return ci >= 0 && net.clusters[static_cast<std::size_t>(ci)].signals && !net.clusters[static_cast<std::size_t>(ci)].joint; };
        const unsigned h = hash_of(static_cast<std::int64_t>(std::hash<std::string>{}(e.name)), 202);
        for (const int side : {-1, 1}) {
            if (!m.side[side > 0] || (side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 20 || (side < 0 ? e.cls.park_l_dm : e.cls.park_r_dm) > 0 || life_on(m, e.length / 2, side) < 2) continue;
            std::vector<std::pair<double, double>> open;
            const auto keep = [&](V2d p, double reach, double before, double after) { // its stretch nearest to p stays open
                double best = reach, at = -1;
                for (double q = 0; q <= e.length; q += 1)
                    if (const Spot s = spot(e, q); len(s.p + right_of(s.d) * (side * e.cls.road_half()) - p) < best) best = len(s.p + right_of(s.d) * (side * e.cls.road_half()) - p), at = q;
                if (at >= 0) open.push_back({at - before, at + after});
            };
            const V2d mid = spot(e, e.length / 2).p;
            for (const auto& s : stops)
                if (len(s.p - mid) < e.length / 2 + 30) keep(s.p, 5, 16, 16);
            for (const auto& z : zebras)
                if (len(z.p - mid) < e.length / 2 + 30) keep(z.p, e.cls.road_half() * 2 + 2, 3.2, 3.2);
            for (double q = 0; q <= e.length; q += 1.5)
                if (const Spot s = spot(e, q); c.at_gate(s.p + right_of(s.d) * (side * (e.cls.road_half() + kRailOff)), 0.4)) open.push_back({q - 1, q + 1});
            if (c.kit.rails == 2) {
                if (c.kit.of(Thing::rail).shape == 1 && h % 3 == 0) continue; // (not every avenue has them)
                for (double q = 34 + h % 23; q < e.length - 12; q += 46 + h % 17) open.push_back({q, q + 3.4}); // (gates: somebody's drive)
                for (const auto& [a, b] : corners::rail_runs(e.length, 2.2, 2.2, open)) rail_along(e, side, a, b);
                m.railed[side > 0] = true;
            } else
                for (const bool b : {false, true}) {
                    const int ci = b ? e.b : e.a;
                    if (!lights(ci) || hash_of(net.clusters[static_cast<std::size_t>(ci)].nodes.empty() ? ci : net.clusters[static_cast<std::size_t>(ci)].nodes.front(), 203) % 4 != 0) continue;
                    const double a0 = b ? e.length - 6.2 : 1.6, a1 = b ? e.length - 1.6 : 6.2;
                    if (std::none_of(open.begin(), open.end(), [&](const auto& o) { return o.first < a1 && o.second > a0; })) {
                        rail_along(e, side, a0, a1);
                        for (double q = a0; q <= a1; q += 0.5) // (nothing else in its line)
                            if (const Spot s = spot(e, q); in_tile(s.p)) block(s.p + right_of(s.d) * (side * (e.cls.road_half() + kRailOff)), 0.05);
                    }
                }
        }
    }
    // (behind a railing it stands a little farther in)
    const auto seated = [&](corners::ThingAt& q, double by) {
        const Edge& e = net.edges[static_cast<std::size_t>(q.edge)];
        if (!corners::seat(e, q, by)) return false;
        const auto m = std::find_if(mine_.begin(), mine_.end(), [&](const Mine& o) { return o.i == q.edge; });
        if (m == mine_.end() || q.row != corners::Row::kerb || !m->railed[q.side > 0]) return true;
        const corners::Extent x = corners::extent_of(q);
        const double wide = 0.1 * (q.side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm);
        const V2d out = right_of(spot(e, q.s).d) * static_cast<double>(q.side);
        if (wide - (x.tall ? 0.6 : 0.45) - 2 * x.deep - 0.25 < 1.2) return false;
        return q.p = q.p + out * 0.25, true;
    };

    // ---- the mapped ones ----
    constexpr int kMostMapped = 500;
    if (const auto it = c.mapped.find(here); it != c.mapped.end())
        for (const auto& o : it->second) { // (by their numbers)
            if (n_mapped >= kMostMapped) break;
            corners::ThingAt q;
            q.what = o.told.what, q.shape = o.told.shape >= 0 ? o.told.shape : c.kit.of(q.what).shape, q.n = o.told.n, q.id = o.id, q.seed = hash_of(o.id, 204), q.p = o.p;
            const bool flat = q.what == Thing::cover;
            const auto& others = same[static_cast<int>(q.what)];
            if (q.what != Thing::bollard && q.what != Thing::cover && std::any_of(others.begin(), others.end(), [&](V2d v) { return len(v - o.p) < 2.5; })) continue; // (each lead of a row is mapped)
            const Beside by = beside(o.p);
            const bool street = by.edge >= 0 && by.edge < static_cast<int>(net.edges.size()) && by.gap < 3 && net.edges[static_cast<std::size_t>(by.edge)].cls.rank < 3;
            if (street) {
                const Edge& e = net.edges[static_cast<std::size_t>(by.edge)];
                double best = 1e9;
                for (double s = 0; s <= e.length; s += 0.5)
                    if (const double g = len(spot(e, s).p - o.p); g < best) best = g, q.s = s;
                const Spot at = spot(e, q.s);
                q.edge = by.edge, q.side = dot(o.p - at.p, right_of(at.d)) < 0 ? -1 : 1;
                const double wide = 0.1 * (q.side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm);
                if (flat && by.side < -0.35) { // a cover in the carriageway
                    q.what = Thing::lid, q.shape = 0, q.row = corners::Row::road, q.x = dot(o.p - at.p, right_of(at.d));
                    if (corners::seat(e, q, 0) && fits(q, 0.05, true)) put_thing(q, true);
                    continue;
                }
                if (q.what == Thing::bollard || flat) { // to the inch: they are mapped one by one
                    if (by.side < 0.25 || on_crossing(o.p)) continue;
                    q.face = right_of(at.d) * static_cast<double>(q.side), q.z = by.gap < 0 ? at.z + 0.25 : terrain(o.p), q.row = corners::Row::any;
                    if (in_tile(q.p) && area_at(o.p, 0x3) < 0) put_thing(q, flat);
                    continue;
                }
                if (wide >= 1.4 && by.walk) {
                    q.row = by.side > wide * 0.6 ? corners::Row::wall : corners::Row::kerb;
                    bool done = false;
                    for (const auto row : {q.row, q.row == corners::Row::wall ? corners::Row::kerb : corners::Row::wall}) {
                        for (const double way : {0.0, 0.8, -0.8, 1.6, -1.6, 2.8, -2.8, 4.0, -4.0}) {
                            corners::ThingAt v = q;
                            v.row = row;
                            if (done || !seated(v, way) || !fits(v, 0.15, false)) continue;
                            put_thing(v, false), done = true;
                        }
                        if (done) break;
                    }
                    if (done || by.gap < 0.3) continue;
                }
                q.edge = -1; // (beside the street, on the ground)
            }
            if (area_at(o.p, 0x3) >= 0 || by.side < 0.5 || on_crossing(o.p) || !near_street(o.p, 80)) continue;
            const Walk* w = walk_near(o.p, 7);
            V2d f{0, 1};
            if (o.told.looks >= 0) f = dir_of_heading(o.told.looks);
            else if (w) f = right_of(w->d) * (dot(w->p - o.p, right_of(w->d)) < 0 ? -1.0 : 1.0);
            else if (street) f = norm(spot(net.edges[static_cast<std::size_t>(by.edge)], q.s).p - o.p);
            q.edge = -1, q.face = f, q.z = terrain(o.p), q.turn = q.what == Thing::bike_rack || q.what == Thing::docks || q.what == Thing::scooters ? 90 : 0;
            const V2d r = right_of(f);
            q.rise = (terrain(o.p + r * 1.5) - terrain(o.p - r * 1.5)) / 3.0;
            if (fits(q, 0.1, flat)) put_thing(q, flat);
        }

    // ---- the rest by rule ----
    const auto apart = [](Thing w) { // no nearer to another of its kind
        switch (w) {
        case Thing::kiosk:
        case Thing::ad_column: return 80.0;
        case Thing::post_box:
        case Thing::phone: return 90.0;
        case Thing::hydrant: return 40.0;
        case Thing::poster:
        case Thing::parcel: return 28.0;
        case Thing::meter:
        case Thing::stall: return 11.0;
        case Thing::cover:
        case Thing::lid:
        case Thing::drain:
        case Thing::patch: return 3.0;
        default: return 9.0;
        }
    };
    constexpr int kMost = 260; // (of a tile, what stands)
    const bool drained = pal.style && pal.style->drain.ok(), covered = pal.style && pal.style->cover.ok(); // (the asphalt has them in its picture)
    std::vector<corners::ThingAt> wish;
    int stand = 0;
    for (const Mine& m : mine_) {
        const Edge& e = net.edges[static_cast<std::size_t>(m.i)];
        const auto lights = [&](int ci) { return ci >= 0 && net.clusters[static_cast<std::size_t>(ci)].signals; };
        for (corners::ThingAt q : corners::along(e, c.kit, [&](double s, int side) { return m.side[side > 0] ? life_on(m, s, side) : 0; }, lights(e.a), lights(e.b), left_hand)) {
            const int kind = static_cast<int>(q.what);
            const bool flat = q.what == Thing::cover || q.row == corners::Row::road;
            if (c.enough[kind] || (q.what == Thing::drain && drained) || (q.what == Thing::lid && q.shape == 0 && covered)) continue;
            q.edge = m.i, stand += !flat && in_tile(q.p);
            wish.push_back(q);
        }
    }
    for (const corners::ThingAt& q : wish) {
        const int kind = static_cast<int>(q.what);
        const bool flat = q.what == Thing::cover || q.row == corners::Row::road;
        // (too many for a tile: fewer in every street, not none in the last ones)
        if (!flat && (n_rule >= kMost || static_cast<int>(hash_of(q.seed, 205) % 1000u) * stand >= kMost * 1000)) continue;
        const double least = apart(q.what);
        for (const double by : {0.0, 1.4, -1.4, 2.8, -2.8, 4.6, -4.6}) {
            corners::ThingAt v = q;
            if (!seated(v, by)) continue;
            if (const V2d in = v.p - org; !flat && (std::min)({in.x, in.y, span - in.x, span - in.y}) < corners::extent_of(v).half + 0.3) continue; // (the next tile does not know of it)
            if (!fits(v, q.what == Thing::cover ? 0.5 : flat ? 0.05 : 0.3, flat)) continue; // (a cover: off the trees' squares)
            const auto& others = same[kind];
            if (std::any_of(others.begin(), others.end(), [&](V2d o) { return len(o - v.p) < least; })) break;
            const auto g = cell(v.p, 60);
            bool told_ = false; // (somebody has mapped the one that is there)
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = c.known.find({g.first + a, g.second + b}); it != c.known.end())
                        for (const auto& [w, p] : it->second) told_ = told_ || (w == kind && len(p - v.p) < (std::max)(least, 25.0));
            if (told_) break;
            put_thing(v, flat);
            break;
        }
    }

    // ---- the boxes on the lamps ----
    for (const auto& [p, looks] : posts) {
        const unsigned h = hash_of(static_cast<std::int64_t>(std::lround(p.x * 4)), static_cast<std::int64_t>(std::lround(p.y * 4)));
        const Beside by = beside(p);
        if (h % 100 >= static_cast<unsigned>(c.kit.lamp_box * 100) || by.gap > 0 || !by.walk) continue;
        corners::ThingAt q;
        q.what = Thing::lamp_box, q.p = p, q.face = looks * -1.0;
        Part& m = part_at(p);
        corners::draw(m.m, c.kit, q, (p - m.c) * k, by.z + 0.25 - m.z);
    }
    // ---- the squares the street's trees grow in ----
    int pits = 0;
    for (const V2d p : trunks) {
        const Beside by = beside(p);
        if (by.edge < 0 || by.edge >= static_cast<int>(net.edges.size()) || !by.walk || by.gap > -0.3 || by.side < 0.3 || on_crossing(p)) continue;
        const Edge& e = net.edges[static_cast<std::size_t>(by.edge)];
        const double half = (std::min)({0.6, by.side - 0.13, -by.gap - 0.1});
        if (half < 0.28 || e.cls.rank >= 3) continue;
        double best = 1e9, s = 0;
        for (double q = 0; q <= e.length; q += 1)
            if (const double g = len(spot(e, q).p - p); g < best) best = g, s = q;
        Part& m = part_at(p);
        corners::draw_pit(m.m, c.kit, (p - m.c) * k, by.z + 0.25 - m.z, right_of(spot(e, s).d), half, hash_of(static_cast<std::int64_t>(p.x * 10), static_cast<std::int64_t>(p.y * 10)));
        ++pits;
    }
    // ---- the poles, their wires ----
    const auto& v = c.lines.poles;
    if (const auto it = c.poles.find(here); it != c.poles.end())
        for (const int i : it->second) {
            const auto& q = v[static_cast<std::size_t>(i)];
            Part& m = part_at(q.p);
            corners::draw_pole(m.wires, c.kit, (q.p - m.c) * k, q.z - m.z, q.d, q.seed);
        }
    if (const auto it = c.spans.find(here); it != c.spans.end())
        for (const int i : it->second) {
            const auto &a = v[static_cast<std::size_t>(c.lines.spans[static_cast<std::size_t>(i)].first)], &b = v[static_cast<std::size_t>(c.lines.spans[static_cast<std::size_t>(i)].second)];
            Part& m = part_at((a.p + b.p) * 0.5);
            corners::draw_wires(m.wires, c.kit, (a.p - m.c) * k, a.z - m.z, a.d, (b.p - m.c) * k, b.z - m.z, b.d);
        }

    std::size_t tris = 0;
    for (auto& [q, m] : made_) {
        const std::string of = std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y) + "_" + std::to_string(q.first) + "_" + std::to_string(q.second);
        const auto one = [&](const std::string& stem, o3d::WritableMesh& mesh, o3d::WritableMesh walls, double metres) {
            tris += mesh.triangles.size();
            if (mesh.triangles.empty() || !corners::write(sco_dir, stem, c.kit, std::move(mesh), std::move(walls), metres)) return;
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            put(t, sco_dir / (stem + ".sco"), m.c, m.z, 0, {}, 0, true);
        };
        one("cosas_" + of, m.m, std::move(m.walls), 240);
        one("tendido_" + of, m.wires, {}, 480);
    }
    if (tris)
        log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": corners: " + std::to_string(n_mapped) + " things as mapped, " + std::to_string(n_rule) + " by rule, " + std::to_string(n_flat) + " covers and patches, " +
                  std::to_string(bays) + " bays of railing, " + std::to_string(pits) + " trees' squares, " + std::to_string(tris) + " triangles");
}
