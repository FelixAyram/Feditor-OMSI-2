// Part of route_map_gen.cpp: a line more on a map that is there already (extend.hpp, ExtendRequest::lines).
//
// What the line lacks of the map is made as any enlargement is: tiles put beside the ones there are, with the line's stops
// on them. Then its trips are found over the lanes of the finished map as it lies on the disk (line_follow.hpp), at the
// stops that are there, and written beside the timetable the map has. No tile that was there is written, and a restore
// point made before the first change takes all of it back.

namespace {

std::mutex g_line_mu;
std::vector<std::string> g_line_files; // what the last line added wrote in TTData
std::atomic<bool> g_line_last{false};

bool is_bus_stop(const fs::path& sco) {
    std::string n = path_utf8(sco.filename());
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return n.ends_with("bus_stop.sco") || n.ends_with("busstop.sco");
}

struct Pole { // a bus stop of the map
    std::int32_t id = 0;
    V2d p;
    std::string name;
    int tile = -1;
};

} // namespace

std::vector<V2d> Gen::drawn_way(std::size_t r) const {
    std::vector<V2d> pts;
    if (const auto g = gtfs_shapes.find(r); g != gtfs_shapes.end()) {
        for (const auto& q : g->second) pts.push_back(fr.to_plane(q.first, q.second));
    } else {
        for (const auto id : routes[r].nodes)
            if (const auto it = osm.nodes.find(id); it != osm.nodes.end()) pts.push_back(fr.to_plane(it->second.lat, it->second.lon));
    }
    return pts;
}

// The tiles the line runs over that the map has not, the nearest to it first: only what can be walked to from the map.
std::vector<TileKey> Gen::line_lacks(const map::GlobalMap& have, int most) const {
    std::set<TileKey> over;
    for (const auto& pts : line_ways)
        for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
            const double l = len(pts[i + 1] - pts[i]);
            const V2d d = norm(pts[i + 1] - pts[i]), rt = right_of(d);
            for (double s = 0; s <= l; s += 25)
                for (const double q : {0.0, 45.0, -45.0}) {
                    TileKey k;
                    fr.tile_of(pts[i] + d * s + rt * q, k.first, k.second);
                    over.insert(k);
                }
        }
    std::vector<TileKey> out;
    std::set<TileKey> todo;
    for (const auto& k : over)
        if (map::get_kachel_index_with_coord(have, k.first, k.second) < 0) todo.insert(k);
    const auto beside_any = [&](TileKey k, const auto& is) {
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (is(TileKey{k.first + a, k.second + b})) return true;
        return false;
    };
    std::set<TileKey> got;
    while (!todo.empty()) { // ring after ring
        std::vector<TileKey> ring;
        for (const auto& k : todo)
            if (beside_any(k, [&](TileKey q) { return got.count(q) > 0 || map::get_kachel_index_with_coord(have, q.first, q.second) >= 0; })) ring.push_back(k);
        if (ring.empty()) break;
        for (const auto& k : ring) {
            if (most > 0 && static_cast<int>(out.size()) >= most) return out;
            todo.erase(k), got.insert(k), out.push_back(k);
        }
    }
    return out;
}

// Of an enlargement for a line: its way over the new tiles, so that its streets are made whatever they are, and its turns.
void Gen::line_streets(std::vector<std::vector<std::int64_t>>& lines, const std::function<bool(V2d)>& here) {
    std::vector<std::vector<std::pair<double, double>>> shapes;
    std::vector<std::size_t> of;
    for (std::size_t r = 0; r < routes.size(); ++r) {
        if (const auto g = gtfs_shapes.find(r); g != gtfs_shapes.end()) {
            std::vector<std::pair<double, double>> cur;
            const auto flush = [&] {
                if (cur.size() > 1) shapes.push_back(cur), of.push_back(r);
                cur.clear();
            };
            for (std::size_t i = 0; i < g->second.size(); ++i) { // (points far apart: some between them)
                const V2d p = fr.to_plane(g->second[i].first, g->second[i].second);
                const V2d a = i ? fr.to_plane(g->second[i - 1].first, g->second[i - 1].second) : p;
                const int n = (std::max)(1, static_cast<int>(len(p - a) / 40));
                for (int k = 1; k <= n; ++k) {
                    const V2d q = a + (p - a) * (static_cast<double>(k) / n);
                    if (!here(q)) {
                        flush();
                        continue;
                    }
                    double la = 0, lo = 0;
                    fr.to_latlon(q, la, lo);
                    cur.push_back({la, lo});
                }
            }
            flush();
        } else {
            lines.push_back(routes[r].nodes);
        }
    }
    std::vector<const std::vector<std::pair<double, double>>*> drawn;
    for (const auto& s : shapes) drawn.push_back(&s);
    if (!drawn.empty()) (void)open_to_buses(osm, fr, drawn);
    for (std::size_t i = 0; i < shapes.size(); ++i) {
        const auto v = match_shape(osm, fr, shapes[i], routes[of[i]].v.ref);
        if (v.size() < 2) continue;
        auto& all = routes[of[i]].nodes;
        all.insert(all.end(), v.begin(), v.end());
        lines.push_back(v);
    }
}

// Its stops on the new tiles: on the street it drives along there, at the kerb its doors open to.
void Gen::line_stops() {
    const double kerb = left_hand ? -1.0 : 1.0;
    for (std::size_t ri = 0; ri < routes.size(); ++ri) {
        auto& r = routes[ri];
        r.steps = steps_of(net, r.nodes);
        for (auto& s : r.steps)
            if (s.edge >= 0 && net.edges[static_cast<std::size_t>(s.edge)].pieces.empty()) s.edge = -1;
        const auto& way = line_ways[ri];
        for (std::size_t i = 0; i < r.raw_stops.size(); ++i) {
            const V2d p = r.raw_stops[i].second;
            TileKey k;
            fr.tile_of(p, k.first, k.second);
            if (!tile_order.count(k)) continue;
            // the way it drives there: of the passes near the stop the one that has it on the doors' side
            V2d dir;
            double near_ = 80;
            for (std::size_t q = 1; q < way.size(); ++q) {
                const double d = seg_dist(p, way[q - 1], way[q]);
                if (len(way[q] - way[q - 1]) < 0.01) continue;
                const V2d h = norm(way[q] - way[q - 1]);
                const double cost = d + (dot(p - way[q - 1], right_of(h)) * kerb < -2 ? 25.0 : 0.0);
                if (cost < near_) near_ = cost, dir = h;
            }
            if (near_ >= 80) continue;
            int edge = -1;
            bool fwd = true;
            double at = 0, least = 45;
            for (std::size_t e = 0; e < net.edges.size(); ++e) {
                const auto& x = net.edges[e];
                if (x.old || x.inner || x.pieces.empty() || x.length < 16 || x.cls.rank >= 3) continue;
                if (len(x.pts.front() - p) > x.length + 60 && len(x.pts.back() - p) > x.length + 60) continue;
                const double own = std::any_of(r.steps.begin(), r.steps.end(), [&](const Step& s) { return s.edge == static_cast<int>(e); }) ? 0.0 : 15.0;
                for (double s = 0; s <= x.length; s += 4) {
                    const Spot q = spot(x, s);
                    const double same = dot(q.d, dir), cost = len(q.p - p) + own;
                    if (std::fabs(same) < 0.5 || cost >= least || (same > 0 ? x.cls.fwd : x.cls.back) < 1) continue;
                    least = cost, edge = static_cast<int>(e), fwd = same > 0, at = same > 0 ? s : x.length - s;
                }
            }
            if (edge < 0) {
                log::info("routegen: " + r.v.ref + ": no street for the stop " + r.raw_stops[i].first + " on the new tiles");
                continue;
            }
            const auto& e = net.edges[static_cast<std::size_t>(edge)];
            at = (std::clamp)(at, (std::min)(13.0, e.length * 0.6), (std::max)(e.length - 3.0, e.length * 0.6));
            int id = -1;
            for (std::size_t q = 0; q < stops.size(); ++q)
                if (stops[q].edge == edge && stops[q].fwd == fwd && std::fabs(stops[q].s - at) < 30) id = static_cast<int>(q);
            if (id < 0) {
                Stop s;
                s.edge = edge, s.fwd = fwd, s.s = at;
                const Spot q = spot(e, fwd ? at : e.length - at);
                const V2d d = fwd ? q.d : q.d * -1.0;
                s.p = q.p + right_of(d) * (kerb * (e.cls.road_half() - 0.4));
                s.name = !r.raw_stops[i].first.empty() ? r.raw_stops[i].first : e.name.empty() ? std::string(tr_lit("Parada")) : e.name;
                fr.tile_of(s.p, s.tile.first, s.tile.second);
                if (!tile_order.count(s.tile)) continue;
                s.id = next_id++;
                id = static_cast<int>(stops.size());
                stops.push_back(std::move(s));
            }
            auto& s = stops[static_cast<std::size_t>(id)];
            ++(i == 0 ? s.begins : i + 1 == r.raw_stops.size() ? s.ends : s.passes);
            int step = -1;
            for (std::size_t q = r.stops.empty() ? 0 : static_cast<std::size_t>(r.stops.back().first); q < r.steps.size() && step < 0; ++q)
                if (r.steps[q].edge == edge && r.steps[q].fwd == fwd) step = static_cast<int>(q);
            if (step < 0) step = static_cast<int>(r.steps.size()), r.steps.push_back({edge, fwd});
            r.stops.push_back({step, id});
            r.stops_at.push_back(i < r.raw_at.size() ? r.raw_at[i] : -1);
            r.stops_raw.push_back(static_cast<int>(i));
        }
    }
    log::info("routegen: " + std::to_string(stops.size()) + " stops of the line on the new tiles");
}

// Its trips over the map as it is now, and its hours. "" when they are written, or why not.
std::string Gen::tie_line(const Recipe& rec, std::vector<std::string>& wrote) {
    job.set(tr_lit("Buscando el recorrido sobre el mapa"));
    const auto g = map::load_global_map(map_dir / "global.cfg");
    if (!g) return tr_lit("No se pudo leer el global.cfg del mapa");
    const double side = g->world_coordinates ? map::world_grid_tile_m(*g) : 300.0;
    const auto lanes = check_map(opt.omsi_root, map_dir, [&] { return job.cancelled(); }, true).lanes;
    std::vector<Pole> poles;
    for (std::size_t i = 0; i < g->tiles.size() && !job.cancelled(); ++i) {
        const auto& ref = g->tiles[i];
        auto t = map::load_map_tile(ref.tile_path, opt.omsi_root);
        if (!t) continue;
        t->grid_x = ref.grid_x, t->grid_y = ref.grid_y;
        map::fit_tile_to_grid(*t, *g);
        for (const auto& o : t->objects)
            if (is_bus_stop(o.sco_path))
                poles.push_back({o.id, {ref.grid_x * side + o.position.x, ref.grid_y * side + o.position.y}, o.strings.empty() ? std::string() : o.strings[0], static_cast<int>(i)});
    }
    if (job.cancelled()) return {};
    const auto on_map = [&](V2d p) { // the generator's plane -> the tiles', metre by metre
        std::int32_t x = 0, y = 0;
        double lx = 0, ly = 0;
        fr.tile_of(p, x, y, &lx, &ly);
        return V2d{(x + lx / fr.tile_span()) * side, (y + ly / fr.tile_span()) * side};
    };
    std::vector<V2d> at_pole;
    for (const auto& p : poles) at_pole.push_back(p.p);
    std::vector<fs::path> tile_files;
    for (const auto& t : g->tiles) tile_files.push_back(t.tile_path);
    const auto first_path = tt::first_path_numbers(opt.omsi_root, tile_files);

    const auto dir = map_dir / "TTData";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::set<std::string> taken; // names of files there, in small letters
    std::string depot = "Busses";
    for (const auto& f : fs::directory_iterator(dir, ec)) {
        std::string n = path_utf8(f.path().filename());
        for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        taken.insert(n);
        if (tt::Line l; n.ends_with(".ttl") && tt::load_line_ttl(f.path(), l))
            for (const auto& t : l.tours)
                if (depot == "Busses" && !t.depot_name.empty()) depot = t.depot_name; // (a group of buses the map's traffic has)
    }
    const auto own_name = [&](const std::string& base, const char* ext) {
        std::string n = base;
        for (int i = 2;; ++i) {
            std::string low = n + ext;
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (taken.insert(low).second) return n;
            n = base + "_" + std::to_string(i);
        }
    };

    std::map<std::string, LineTimes> times;
    if (rec.whole.real_times) {
        std::map<fs::path, std::vector<std::string>> ask;
        for (const auto& r : routes)
            if (!r.v.gtfs_shape.empty()) ask[r.v.gtfs_zip.empty() ? opt.gtfs_zip : r.v.gtfs_zip].push_back(r.v.gtfs_shape);
        for (const auto& [zip, trips] : ask)
            for (auto& [id, l] : gtfs_times(zip, trips, [&] { return job.cancelled(); })) times[path_utf8(zip) + "|" + id] = std::move(l);
    }

    struct Made {
        tt::Track track;
        tt::Trip trip;
        double mins = 0;
        LineTimes t; // (empty: no hours of its own)
        std::vector<int> minutes;
        V2d a, b; // where it begins and ends
        int next = -1; // the part that goes on from it
    };
    std::map<std::string, std::vector<Made>> of; // line ->
    std::set<std::size_t> used;
    int lost = 0, outside = 0, cut = 0;
    for (std::size_t ri = 0; ri < routes.size(); ++ri) {
        const auto& r = routes[ri];
        std::vector<V2d> way;
        for (const V2d p : line_ways[ri]) way.push_back(on_map(p));
        std::vector<double> along{0};
        for (std::size_t i = 1; i < way.size(); ++i) along.push_back(along.back() + len(way[i] - way[i - 1]));
        std::vector<WantedStop> want;
        double least = 0;
        for (const auto& s : r.raw_stops) { // (in their order: the pass after the stop before)
            WantedStop w;
            w.p = on_map(s.second);
            double best = 1e18;
            for (std::size_t i = 1; i < way.size(); ++i) {
                double t = 0;
                const double d = seg_dist(w.p, way[i - 1], way[i], &t), at = along[i - 1] + t * (along[i] - along[i - 1]);
                if (at + 5 < least) continue;
                if (const double c = d + 0.02 * (at - least); c < best) best = c, w.at = at;
            }
            least = w.at;
            want.push_back(w);
        }
        const auto parts = follow_way(lanes, way, left_hand);
        const std::string line = file_stem(r.v.ref.empty() ? r.v.name : r.v.ref, 16);
        for (std::size_t i = 0; i + 1 < parts.size(); ++i) { // where it is cut, for the log
            const double s = (parts[i].to + parts[i + 1].from) / 2;
            const auto k = static_cast<std::size_t>(std::lower_bound(along.begin(), along.end(), s) - along.begin());
            const V2d p = way[(std::min)(k, way.size() - 1)];
            const TileKey q{static_cast<std::int32_t>(std::floor(p.x / side)), static_cast<std::int32_t>(std::floor(p.y / side))};
            log::info("routegen: " + r.v.ref + " cut from " + std::to_string(static_cast<int>(parts[i].to)) + " to " + std::to_string(static_cast<int>(parts[i + 1].from)) + " m, at " + std::to_string(p.x) + "," + std::to_string(p.y) + ", tile " +
                      std::to_string(q.first) + "," + std::to_string(q.second) + (map::get_kachel_index_with_coord(*g, q.first, q.second) < 0 ? " (not on the map)" : tile_order.count(q) ? " (new)" : " (it was there)"));
        }
        int before = -1, made_here = 0;
        std::set<std::size_t> seated;
        for (const auto& f : parts) {
            const auto at = stops_on(lanes, f, want, at_pole, left_hand);
            if (at.size() < 2) continue;
            Made m;
            std::string base = line + "_" + file_stem(r.v.to.empty() ? "r" + std::to_string(of[line].size() + 1) : r.v.to, 24);
            const std::string nm = own_name(base, ".ttr");
            m.track.name = nm, m.track.path = dir / (nm + ".ttr");
            m.trip.name = m.trip.track_name = nm, m.trip.path = dir / (nm + ".ttp");
            m.trip.line = game_name(r.v.ref.empty() ? line : r.v.ref);
            // from the first stop's lane to the last one's
            double total = 0, skipped = 0;
            for (std::size_t k = 0; k < at.front().run; ++k) skipped += lanes[f.runs[k]].length;
            for (std::size_t k = at.front().run; k <= at.back().run; ++k) {
                const auto& l = lanes[f.runs[k]];
                tt::TrackEntry e;
                e.id = l.id, e.path_index = l.path, e.length = static_cast<float>(l.length);
                e.tile_index = map::get_kachel_index_with_coord(*g, l.gx, l.gy);
                if (const auto p = first_path.find(l.id); p != first_path.end()) e.internal_path_no = p->second + l.path;
                m.track.entries.push_back(e);
                total += l.length;
            }
            for (const auto& s : at) {
                const auto& p = poles[static_cast<std::size_t>(s.pole)];
                tt::TripStation ts;
                ts.object_id = p.id;
                ts.track_entry_index = static_cast<std::int32_t>(s.run - at.front().run) + 1; // (counted from 1)
                ts.name = game_name(p.name.empty() ? r.raw_stops[s.stop].first : p.name);
                ts.tile_index = p.tile;
                ts.f1 = static_cast<float>(s.at - skipped), ts.f2 = static_cast<float>(s.in);
                m.trip.stations.push_back(std::move(ts));
                used.insert(static_cast<std::size_t>(s.pole));
                seated.insert(s.stop);
            }
            m.trip.terminus = !r.v.turn.empty() ? game_name(r.v.turn) : m.trip.stations.back().name;
            m.mins = (std::max)(3.0, std::round(total / 350.0 + static_cast<double>(at.size()) / 3.0));
            m.a = at_pole[static_cast<std::size_t>(at.front().pole)], m.b = at_pole[static_cast<std::size_t>(at.back().pole)];
            tt::TripProfile pf;
            pf.name = "standard", pf.minutes = static_cast<float>(m.mins);
            m.trip.profiles.push_back(pf);
            if (const auto t = times.find(path_utf8(r.v.gtfs_zip.empty() ? opt.gtfs_zip : r.v.gtfs_zip) + "|" + r.v.gtfs_shape); t != times.end() && !t->second.v.empty()) {
                // (its hour at the first stop the map has of it, and how long it takes from there to the last)
                m.t = t->second;
                int lo = INT_MAX, hi = 0;
                const double whole = (std::max)(1.0, along.back());
                const bool all = at.front().stop == 0 && at.back().stop + 1 == want.size();
                const auto share = [&](std::size_t stop) {
                    if (stop < r.raw_at.size() && r.raw_at.size() == want.size() && r.raw_at.back() > r.raw_at.front() && r.raw_at[stop] >= 0)
                        return (std::clamp)(static_cast<double>(r.raw_at[stop] - r.raw_at.front()) / (r.raw_at.back() - r.raw_at.front()), 0.0, 1.0);
                    return (std::clamp)(want[stop].at / whole, 0.0, 1.0);
                };
                const double lead = all ? 0.0 : share(at.front().stop), part_ = all ? 1.0 : (std::max)(0.0, share(at.back().stop) - lead);
                for (auto& x : m.t.v) {
                    x.at += static_cast<int>(x.run * lead);
                    for (; x.at >= 86400; x.at -= 86400) x.days = ((x.days << 1) | (x.days >> 6)) & 0x7F;
                    x.run = (std::max)(60, static_cast<int>(x.run * part_));
                    lo = (std::min)(lo, x.run), hi = (std::max)(hi, x.run);
                }
                std::sort(m.t.v.begin(), m.t.v.end(), [](const Departure& x, const Departure& y) { return std::tie(x.at, x.run, x.days) < std::tie(y.at, y.run, y.days); });
                const int step = (std::max)(60, (hi - lo) / 10 / 60 * 60);
                m.trip.profiles.clear();
                for (auto& x : m.t.v) {
                    const int n = (std::max)(1, (x.run + step / 2) / step * step / 60);
                    if (std::find(m.minutes.begin(), m.minutes.end(), n) == m.minutes.end()) {
                        m.minutes.push_back(n);
                        tt::TripProfile p;
                        p.name = m.minutes.size() == 1 ? "standard" : std::to_string(n) + "min";
                        p.minutes = static_cast<float>(n);
                        m.trip.profiles.push_back(p);
                    }
                    x.run = n * 60;
                }
            }
            auto& v = of[line];
            if (before >= 0) v[static_cast<std::size_t>(before)].next = static_cast<int>(v.size());
            before = static_cast<int>(v.size());
            v.push_back(std::move(m));
            ++made_here;
        }
        cut += made_here > 1;
        for (std::size_t i = 0; i < want.size(); ++i)
            if (!seated.count(i)) ++(map::get_kachel_index_with_coord(*g, static_cast<std::int32_t>(std::floor(want[i].p.x / side)), static_cast<std::int32_t>(std::floor(want[i].p.y / side))) < 0 ? outside : lost);
        log::info("routegen: line added: " + r.v.name + ": " + std::to_string(parts.size()) + " stretches, " + std::to_string(made_here) + " trips, " + std::to_string(seated.size()) + " of " + std::to_string(want.size()) + " stops");
    }
    if (job.cancelled()) return {};
    std::erase_if(of, [](const auto& x) { return x.second.empty(); });
    if (of.empty()) return tr_lit("No se encontró por dónde pasa la línea en este mapa: le faltan calles o paradas.");

    std::vector<tt::Line> lines;
    for (auto& [name, v] : of) {
        tt::Line l;
        l.name = own_name(name, ".ttl");
        l.path = dir / (l.name + ".ttl");
        l.user_allowed = true;
        int num = 1;
        std::vector<int> timed, rest;
        for (std::size_t i = 0; i < v.size(); ++i) (v[i].t.v.empty() ? rest : timed).push_back(static_cast<int>(i));
        if (!timed.empty()) {
            std::vector<const LineTimes*> tl;
            for (const int i : timed) tl.push_back(&v[static_cast<std::size_t>(i)].t);
            const auto it = [&](int a) -> const Made& { return v[static_cast<std::size_t>(timed[static_cast<std::size_t>(a)])]; };
            const auto part_ = [&](int a, int b) { return it(a).next == timed[static_cast<std::size_t>(b)]; };
            const auto near_ = [&](int a, int b) { return len(it(a).b - it(b).a) < 500; };
            const auto follows = [&](int a, int b) {
                if (part_(a, b) || near_(a, b)) return true;
                if (a != b) return false;
                for (std::size_t c = 0; c < timed.size(); ++c)
                    if (near_(a, static_cast<int>(c))) return false;
                return true;
            };
            for (const int days : day_kinds(tl))
                for (const auto& bus : plan_tours(tl, std::countr_zero(static_cast<unsigned>(days)), follows, 5400, part_)) {
                    tt::Tour t;
                    t.number = std::to_string(num++);
                    t.depot_name = depot;
                    t.day_mask = (days & 0x7F) | (days & 0x40 ? 0x80 : 0) | 0x300;
                    int free = 0;
                    for (const auto& leg : bus) {
                        const auto& q = it(leg.trip);
                        const auto& x = q.t.v[static_cast<std::size_t>(leg.departure)];
                        t.trips.push_back({q.trip.name, static_cast<std::int32_t>(std::find(q.minutes.begin(), q.minutes.end(), x.run / 60) - q.minutes.begin()), static_cast<float>((std::max)(x.at / 60, free))});
                        free = (std::max)(x.at / 60, free) + x.run / 60;
                    }
                    l.tours.push_back(std::move(t));
                }
        }
        if (!rest.empty()) { // all of them in a row, a bus every so many minutes
            const int hw = (std::max)(3, rec.whole.headway_min);
            double lap = 0;
            for (const int i : rest) lap += v[static_cast<std::size_t>(i)].mins + 5;
            const int buses = (std::max)(1, static_cast<int>(std::ceil(lap / hw)));
            const double from = rec.whole.first_hour * 60.0, to = (std::max)(rec.whole.last_hour, rec.whole.first_hour + 1) * 60.0;
            for (int b = 0; b < buses; ++b) {
                tt::Tour t;
                t.number = std::to_string(num++);
                t.depot_name = depot;
                for (double at = from + b * hw; at < to; at += buses * static_cast<double>(hw)) {
                    double x = at;
                    for (const int i : rest) {
                        const auto& m = v[static_cast<std::size_t>(i)];
                        t.trips.push_back({m.trip.name, 0, static_cast<float>(std::floor(x))});
                        x += m.mins + (m.next >= 0 ? 0 : 5);
                    }
                }
                l.tours.push_back(std::move(t));
            }
        }
        lines.push_back(std::move(l));
    }

    job.set(tr_lit("Escribiendo recorridos, viajes y horarios"));
    // the list of stops: the map's own, and the line's that are not in it
    std::vector<tt::BusstopListEntry> list;
    fs::path list_file = dir / "Busstops.cfg";
    for (const auto& f : fs::directory_iterator(dir, ec))
        if (_wcsicmp(f.path().filename().c_str(), L"busstops.cfg") == 0) list_file = f.path();
    if (!tt::load_busstops_cfg(list_file, list)) return std::string(tr_lit("No se pudo leer ")) + path_utf8(list_file.filename());
    std::set<std::int32_t> listed;
    for (const auto& b : list) listed.insert(b.object_id);
    const std::size_t had = list.size();
    for (const auto i : used)
        if (listed.insert(poles[i].id).second) {
            tt::BusstopListEntry b;
            b.name = game_name(poles[i].name), b.tile_index = poles[i].tile, b.object_id = poles[i].id;
            list.push_back(std::move(b));
        }
    bool ok = true;
    const auto track_ = [&](const fs::path& f) {
        const auto rel = f.lexically_relative(map_dir);
        ok = map::restore_track_before_write(map_dir, rel) && ok;
        if (*rel.begin() == L"TTData") wrote.push_back(path_utf8(f.filename()));
        return ok;
    };
    for (auto& [name, v] : of)
        for (auto& m : v) ok = ok && track_(m.track.path) && tt::save_track_ttr(m.track) && track_(m.trip.path) && tt::save_trip_ttp(m.trip);
    if (list.size() != had) ok = ok && track_(list_file) && tt::save_busstops_cfg(list_file, list);
    for (const auto& l : lines) ok = ok && track_(l.path) && tt::save_line_ttl(l); // (last: they name the others)
    if (!ok) return tr_lit("No se pudieron escribir los horarios de la línea.");
    const auto hof = map_dir / (map_dir.filename().wstring() + L".hof");
    if (track_(hof)) (void)tt::write_map_hof(map_dir, hof);
    // and the recipe: whoever makes the map again wants this line on it
    if (const auto was = read_bytes(map_dir / kRecipe); !was.empty()) {
        std::ostringstream o;
        o.imbue(std::locale::classic());
        o.precision(12);
        for (const auto& r : routes) {
            put_line(o, r.v);
            if (r.nodes.size() > 1) {
                o << "recorrido";
                auto way = r.nodes;
                without_bay_nodes(way);
                for (const auto n : way) o << ' ' << n;
                o << '\n';
            }
        }
        if (track_(map_dir / kRecipe)) (void)replace_file(map_dir / kRecipe, was + (was.back() == '\n' ? "" : "\n") + o.str());
    }
    int trips = 0, tours = 0;
    for (const auto& [name, v] : of) trips += static_cast<int>(v.size());
    for (const auto& l : lines) tours += static_cast<int>(l.tours.size());
    char b[300];
    std::snprintf(b, sizeof(b), tr_lit("Línea sumada: %d viajes, %d turnos y %d paradas."), trips, tours, static_cast<int>(used.size()));
    job.note(b);
    if (lost > 0) {
        std::snprintf(b, sizeof(b), tr_lit("%d paradas de la línea se saltean: en los tiles que ya había no se toca nada, y ahí no hay un poste para ellas."), lost);
        job.note(b);
    }
    if (outside > 0) {
        std::snprintf(b, sizeof(b), tr_lit("%d paradas de la línea quedan fuera del mapa."), outside);
        job.note(b);
    }
    if (cut > 0) job.note(tr_lit("Le faltan calles en el medio: el recorrido quedó en varios viajes, uno después del otro."));
    job.edit([&](Snapshot& s) { s.lines = static_cast<int>(lines.size()); });
    return {};
}

bool Gen::add_line(const ExtendRequest& req, const Recipe& rec) {
    const auto fail = [&](const std::string& e) {
        if (!job.cancelled())
            job.edit([&](Snapshot& s) {
                s.failed = true;
                s.error = e;
            });
        return false;
    };
    map_dir = req.map_dir;
    fr.set_origin(rec.lat, rec.lon);
    placed = true;
    left_hand = rec.left_hand;
    opt.lines.clear();
    for (auto v : req.lines) {
        if (v.rail || is_place(v)) continue;
        if (v.gtfs_zip.empty() && !v.osm_id) v.gtfs_zip = req.gtfs_zip;
        if (std::any_of(rec.whole.lines.begin(), rec.whole.lines.end(), [&](LineVariant w) {
                if (w.gtfs_zip.empty() && !w.osm_id) w.gtfs_zip = rec.whole.gtfs_zip;
                return same_way(v, w);
            })) {
            job.note(v.name + ": " + tr_lit("esa línea ya está en el mapa"));
            continue;
        }
        opt.lines.push_back(std::move(v));
    }
    if (opt.lines.empty()) return fail(tr_lit("No hay ninguna línea nueva para sumar: elegí una de colectivo que el mapa no tenga."));
    if (!load_routes()) return fail(tr_lit("No se pudo bajar ningún recorrido con calles"));
    for (std::size_t i = 0; i < routes.size(); ++i) line_ways.push_back(drawn_way(i));
    const auto have = map::load_global_map(map_dir / "global.cfg");
    if (!have) return fail(tr_lit("No se pudo leer el global.cfg del mapa"));
    bool on = false;
    for (const auto& w : line_ways)
        for (const V2d p : w) {
            TileKey k;
            fr.tile_of(p, k.first, k.second);
            on = on || map::get_kachel_index_with_coord(*have, k.first, k.second) >= 0;
        }
    auto lacks = line_lacks(*have, req.most);
    if (!on && lacks.empty()) return fail(tr_lit("Esa línea no pasa por este mapa."));
    if (job.cancelled()) return false;

    // a restore point first: global.cfg, the recipe, the timetable. (What is not there yet is taken away by going back.)
    std::vector<fs::path> touch{"global.cfg", kRecipe};
    for (const auto& k : lacks)
        for (const char* sx : {"", ".terrain", ".LM.bmp", ".water"}) touch.push_back(fs::u8path("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map" + sx));
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(map_dir / "TTData", ec))
        if (_wcsicmp(f.path().filename().c_str(), L"busstops.cfg") == 0) touch.push_back(fs::path("TTData") / f.path().filename());
    for (const auto& f : touch)
        if (!map::restore_track_before_write(map_dir, f)) return fail(tr_lit("No se pudo guardar el punto de restauración: no se cambió nada"));
    std::string name;
    for (const auto& v : opt.lines)
        if (const auto& q = v.ref.empty() ? v.name : v.ref; (", " + name + ", ").find(", " + q + ", ") == std::string::npos) name += (name.empty() ? "" : ", ") + q;
    const auto point = map::restore_create_point(map_dir, std::string(tr_lit("Antes de sumar la línea")) + " " + name, true);
    if (point.empty()) return fail(tr_lit("No se pudo guardar el punto de restauración: no se cambió nada"));

    bool larger = false;
    if (!lacks.empty()) {
        log::info("routegen: the line lacks " + std::to_string(lacks.size()) + " tiles of the map");
        ExtendRequest q = req;
        q.tiles.clear();
        for (const auto& k : lacks) q.tiles.push_back({k.first, k.second});
        Options o = rec.opt;
        o.lines = opt.lines;
        const auto pending = note_pending(job, req.omsi_root, "ampliar", path_utf8(req.map_dir.filename()), &o, q.tiles);
        joining = true;
        if (!extend(q, rec)) {
            (void)map::restore_delete_point(map_dir, point); // (nothing was changed)
            return false;
        }
        larger = true;
    }
    std::vector<std::string> wrote;
    const auto why = tie_line(rec, wrote);
    if (job.cancelled() || !why.empty()) {
        // (half of its files would be worse than none; the new tiles stay, they are whole)
        for (const auto& n : wrote)
            if (_wcsicmp(fs::u8path(n).c_str(), L"busstops.cfg") != 0) fs::remove(map_dir / "TTData" / fs::u8path(n), ec);
        if (!larger) {
            (void)map::restore_delete_point(map_dir, point);
            return fail(why);
        }
        job.note(why.empty() ? std::string(tr_lit("Se sumaron los tiles, pero no el horario de la línea.")) : why);
        wrote.clear();
    }
    {
        std::lock_guard<std::mutex> lk(g_line_mu);
        g_line_files = std::move(wrote);
    }
    job.note(tr_lit("Para volver atrás: «Puntos de restauración», el de antes de sumar la línea."));
    job.set(tr_lit("Listo"));
    job.edit([&](Snapshot& s) { s.global_cfg = map_dir / "global.cfg", s.done = true, s.openable = true; });
    return true;
}

std::vector<std::string> last_line_files() {
    if (!g_line_last) return {};
    std::lock_guard<std::mutex> lk(g_line_mu);
    return g_line_files;
}
