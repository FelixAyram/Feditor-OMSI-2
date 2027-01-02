// Part of route_map_gen.cpp: the generator's steps.

bool Gen::load_routes() {
    bool origin = placed;
    for (const auto& v : opt.lines) {
        if (job.cancelled()) return false;
        Route r;
        r.v = v;
        std::string err;
        if (v.osm_id) {
            job.set(std::string(tr_lit("Bajando el recorrido: ")) + v.name);
            if (!fetch_relation(v.osm_id, osm, err, &job)) {
                job.note(v.name + ": " + (err.empty() ? tr_lit("no se pudo bajar") : err));
                continue;
            }
            r.rail = v.rail;
            r.nodes = v.rail ? rail_nodes(osm, v) : route_nodes(osm, osm.rels.at(v.osm_id));
            if (r.nodes.size() < 2) continue; // (an OSM route without drivable ways is of no use)
            if (v.rail) {
                auto& file = tag(osm.ways.empty() ? Tags{} : osm.rels.at(v.osm_id).tags, "route") == "tram" ? opt.tram : opt.train;
                if (file.empty()) // (some train of those installed: without one nothing but the player's would run)
                    for (const auto& t : installed_trains(opt.omsi_root)) {
                        const bool regio = plain_text(t.file).find(&file == &opt.tram ? "tram" : "regio") != std::string::npos;
                        if (file.empty() || regio) file = t.file;
                        if (regio) break;
                    }
            }
        } else {
            GtfsTrip g;
            if (!is_place(v)) job.set(std::string(tr_lit("Leyendo el recorrido del GTFS: ")) + v.name);
            if (!line_trip(opt, v, g, err)) {
                job.note(v.name + ": " + err);
                continue;
            }
            if (!std::exchange(origin, true)) fr.set_origin(g.shape[g.shape.size() / 2].first, g.shape[g.shape.size() / 2].second);
            for (const auto& s : g.stops) r.raw_stops.push_back({s.name, fr.to_plane(s.lat, s.lon)}), r.raw_at.push_back(s.at), r.raw_bays.push_back(s.bay);
            for (std::size_t i = 1; i < g.shape.size(); ++i) r.whole += len(fr.to_plane(g.shape[i].first, g.shape[i].second) - fr.to_plane(g.shape[i - 1].first, g.shape[i - 1].second));
            gtfs_shapes[routes.size()] = std::move(g.shape);
        }
        routes.push_back(std::move(r));
    }
    if (routes.empty()) return false;
    if (!origin) {
        const auto& n = osm.nodes.at(routes[0].nodes[routes[0].nodes.size() / 2]);
        fr.set_origin(n.lat, n.lon);
    }
    {
        for (auto& r : routes) {
            if (!r.v.osm_id) continue;
            const auto& rel = osm.rels.at(r.v.osm_id);
            // stops: the platforms (where people wait) or the places the bus halts at, one of each pair
            std::vector<std::pair<std::string, V2d>> halts, plats;
            for (const auto& m : rel.members) {
                const bool st = m.role.rfind("stop", 0) == 0, pl = m.role.rfind("platform", 0) == 0;
                if (!st && !pl) continue;
                V2d p;
                const Tags* t = nullptr;
                if (m.type == 'n') {
                    const auto it = osm.nodes.find(m.ref);
                    if (it == osm.nodes.end()) continue;
                    p = fr.to_plane(it->second.lat, it->second.lon);
                    t = &it->second.tags;
                } else if (m.type == 'w') {
                    const auto it = osm.ways.find(m.ref);
                    if (it == osm.ways.end() || it->second.nodes.empty()) continue;
                    double k = 0;
                    for (const auto id : it->second.nodes)
                        if (const auto q = osm.nodes.find(id); q != osm.nodes.end()) p = p + fr.to_plane(q->second.lat, q->second.lon), k += 1;
                    if (k == 0) continue;
                    p = p * (1.0 / k);
                    t = &it->second.tags;
                    if (r.rail && pl) {
                        r.raw_plats.emplace_back();
                        for (const auto id : it->second.nodes)
                            if (const auto q = osm.nodes.find(id); q != osm.nodes.end()) r.raw_plats.back().push_back(fr.to_plane(q->second.lat, q->second.lon));
                    }
                } else {
                    continue;
                }
                (pl ? plats : halts).push_back({tag(*t, "name"), p});
            }
            r.raw_stops = r.rail ? (halts.size() >= 2 ? halts : plats) : plats.size() >= halts.size() ? plats : halts;
        }
    }
    return !routes.empty();
}

bool Gen::match_gtfs() {
    std::vector<const std::vector<std::pair<double, double>>*> drawn;
    for (const auto& [i, shape] : gtfs_shapes) drawn.push_back(&shape);
    if (const int n = open_to_buses(osm, fr, drawn)) log::info("routegen: " + std::to_string(n) + " pedestrian streets the line drives along");
    for (auto& [i, shape] : gtfs_shapes) {
        const auto& v = routes[i].v;
        routes[i].nodes = is_place(v) ? street_by(osm, fr, v.lat, v.lon) : match_shape(osm, fr, shape, v.ref);
        if (routes[i].nodes.size() < 2) job.note(routes[i].v.name + ": " + tr_lit("no se pudo ubicar sobre las calles"));
    }
    std::erase_if(routes, [](const Route& r) { return r.nodes.size() < 2; });
    return !routes.empty();
}

void Gen::find_country() {
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    char u[200];
    std::snprintf(u, sizeof(u), "https://nominatim.openstreetmap.org/reverse?format=json&zoom=3&lat=%.3f&lon=%.3f", la, lo);
    const std::string us = u;
    std::string cc;
    const auto r = http::http_get(std::wstring(us.begin(), us.end()), L"User-Agent: Feditor (OMSI map editor)\r\n");
    if (r.status == 200) {
        const std::string t(r.body.begin(), r.body.end());
        const auto at = t.find("\"country_code\":\"");
        if (at != std::string::npos) cc = t.substr(at + 16, 2);
    }
    cc = place_code(la, lo, cc);
    const bool hk_line = std::any_of(routes.begin(), routes.end(), [](const Route& route) {
        return route.v.cc == "HK" || route.v.cc == "hk";
    });
    const bool hk = cc == "hk" || hk_line;
    hong_kong = hk;
    if (hk) cc = "hk";
    left_hand = left_side(cc, opt.side);
    static const std::set<std::string> kFar = {"ar", "uy", "py", "bo", "br", "cl", "pe", "ec", "co", "ve", "gy", "sr", "pa", "cr", "ni", "hn", "sv",
                                               "gt", "bz", "mx", "us", "ca", "cu", "do", "ht", "pr", "jm", "tt"};
    far_lights = cc.empty() ? lo < -30.0 : kFar.count(cc) > 0;
    pal.yellow_centre = yellow_middle(cc, lo);
    land = cc.empty() ? country_near(la, lo) : cc;
    for (char& c : land) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    if (opt.paint == 1) cc = "gb", la = 51.5, lo = -0.1, pal.yellow_centre = false;
    hong_kong = cc == "hk";
    british = hong_kong || cc == "gb" || cc == "im" || cc == "je" || cc == "gg";
    far_lights = far_lights || british; // (a second one past the crossing, as there)
    pal.style = street_style(cc.empty() ? land : cc, la, lo, opt.textures, opt.omsi_root, [&] { return job.cancelled(); });
    if (!opt.walk_picture.empty()) pal.style = with_walk(pal.style, opt.omsi_root, opt.omsi_root / fs::u8path(opt.walk_picture), opt.walk_m);
    if (!opt.walk_picture.empty() && !(pal.style && pal.style->own_walk)) job.note(tr_lit("No se pudo leer la imagen elegida para las veredas"));
    pal.pack = SplinePack::read(opt.omsi_root, opt.pack);
    if (!opt.pack.empty() && !pal.pack) job.note(tr_lit("El pack de splines elegido no tiene calles que sirvan: van con el dibujo de Feditor"));
}

// Only what starts on the map's tiles: a street that leaves them ends there, it is not left out whole.
// A city's own list of its traffic lights, where the user has put one in the cache folder (semaforos*.csv or signals*.csv,
// columns lat and long): Buenos Aires publishes one, a point per crossing (data.buenosaires.gob.ar, "semaforos", CC-BY).
// It goes before what OpenStreetMap has: each point is the light of the crossing nearest to it.
void Gen::city_lights(const fs::path& cache) {
    std::vector<V2d> at;
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(cache, ec)) {
        std::string n = path_utf8(f.path().filename());
        for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!n.ends_with(".csv") || !(n.starts_with("semaforos") || n.starts_with("signals"))) continue;
        std::ifstream in(f.path(), std::ios::binary);
        std::string l;
        int la = -1, lo = -1;
        char sep = ',';
        while (std::getline(in, l)) {
            if (la < 0 && l.find(';') != std::string::npos) sep = ';';
            std::vector<std::string> v(1);
            for (const char c : l) {
                if (c == sep) v.emplace_back();
                else if (c != '\r' && c != '"') v.back() += c;
            }
            if (la < 0) {
                for (std::size_t i = 0; i < v.size(); ++i) {
                    std::string h;
                    for (const char c : v[i])
                        if (std::isalpha(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 128) h += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (h == "lat" || h == "latitude" || h == "latitud") la = static_cast<int>(i);
                    if (h == "long" || h == "lon" || h == "lng" || h == "longitude" || h == "longitud") lo = static_cast<int>(i);
                }
                if (la < 0 || lo < 0) break;
                continue;
            }
            if (static_cast<int>(v.size()) <= (std::max)(la, lo)) continue;
            const double a = std::strtod(v[static_cast<std::size_t>(la)].c_str(), nullptr), o = std::strtod(v[static_cast<std::size_t>(lo)].c_str(), nullptr);
            if (std::fabs(a) < 0.001 || std::fabs(a) > 85 || std::fabs(o) > 180) continue;
            const V2d p = fr.to_plane(a, o);
            if (tile_near(p, nullptr, 400)) at.push_back(p);
        }
    }
    if (at.empty()) return;
    const auto can = [](const Cluster& c) { return !c.joint && !c.roundabout && c.edges.size() >= 3; };
    const auto away = [&](const Cluster& c, V2d p) {
        double d = len(c.c - p);
        for (const auto n : c.nodes)
            if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) d = (std::min)(d, len(fr.to_plane(it->second.lat, it->second.lon) - p));
        return d;
    };
    std::set<int> has;
    for (const V2d p : at) {
        int best = -1;
        double bd = 35;
        for (std::size_t i = 0; i < net.clusters.size(); ++i) {
            const auto& c = net.clusters[i];
            if (!can(c) || std::fabs(c.c.x - p.x) > 90 || std::fabs(c.c.y - p.y) > 90) continue;
            if (const double d = away(c, p); d < bd) bd = d, best = static_cast<int>(i);
        }
        if (best >= 0) has.insert(best);
    }
    int on = 0, off = 0;
    for (std::size_t i = 0; i < net.clusters.size(); ++i) {
        auto& c = net.clusters[i];
        if (!can(c) || c.old) continue;
        if (has.count(static_cast<int>(i))) {
            on += !c.signals;
            c.signals = true;
        } else if (c.signals) {
            // the light is its neighbour's (with none in the list anywhere near, the list may just be older)
            double least = 1e9;
            for (const V2d p : at) least = (std::min)(least, away(c, p));
            if (least < 45) c.signals = false, ++off;
        }
    }
    log::info("routegen: the city's list of traffic lights: " + std::to_string(at.size()) + " near the map, " + std::to_string(on) + " crossings more, " + std::to_string(off) + " less");
}

void Gen::trim_to_map() {
    for (std::size_t c = 0; c < net.clusters.size(); ++c)
        if (TileKey k; !tile_near(net.clusters[c].c, &k, 0)) net.clusters[c].edges.clear();
    const std::size_t n = net.edges.size();
    const auto let_go = [&](std::size_t i, bool b) { // that end is at no crossing any more
        auto& e = net.edges[i];
        int& c = b ? e.b : e.a;
        auto& v = net.clusters[static_cast<std::size_t>(c)].edges;
        if (const auto it = std::find(v.begin(), v.end(), static_cast<int>(i)); it != v.end()) v.erase(it);
        Cluster end;
        end.joint = true;
        const auto& pc = b ? e.pieces.back() : e.pieces.front();
        end.c = pc.p, end.z = pc.z;
        end.edges = {static_cast<int>(i)};
        c = static_cast<int>(net.clusters.size());
        net.clusters.push_back(std::move(end));
    };
    const auto rebase = [](Edge& e) {
        const double s = e.pieces.front().s0;
        for (auto& pc : e.pieces) pc.s0 -= s;
        e.length = e.pieces.back().s0 + e.pieces.back().length;
    };
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t m = net.edges[i].pieces.size();
        std::size_t a = 0, b = m;
        while (a < m && tile_near(net.edges[i].pieces[a].p)) ++a;
        if (a == m) continue;
        while (b > a && tile_near(net.edges[i].pieces[b - 1].p)) --b;
        // (a line's own street stays whole or not at all; what is left of it must be worth a street)
        const auto worth = [&](std::size_t from, std::size_t to) {
            double l = 0;
            for (std::size_t k = from; k < to; ++k) l += net.edges[i].pieces[k].length;
            return l > 4;
        };
        const bool head = !net.edges[i].on_route && worth(0, a), tail = !net.edges[i].on_route && worth(b, m);
        if (tail) {
            Edge t = net.edges[i];
            t.pieces.erase(t.pieces.begin(), t.pieces.begin() + static_cast<std::ptrdiff_t>(b));
            const int cl = t.b;
            auto& v = net.clusters[static_cast<std::size_t>(cl)].edges;
            if (const auto it = std::find(v.rbegin(), v.rend(), static_cast<int>(i)); it != v.rend()) *it = static_cast<int>(net.edges.size());
            net.edges.push_back(std::move(t));
            let_go(net.edges.size() - 1, false);
            rebase(net.edges.back());
        }
        auto& e = net.edges[i];
        if (!head) {
            e.pieces.clear();
            continue;
        }
        e.pieces.resize(a);
        let_go(i, true);
        rebase(e);
    }
}

// What of the map are bus roads (a Metrobus, a BRT) and painted bus lanes.
void Gen::note_bus_roads() {
    double own = 0, lane = 0, on = 0;
    std::set<std::string> names;
    double cyc = 0, paths = 0;
    for (const auto& e : net.edges)
        if (!e.inner && !e.pieces.empty() && (e.cls.cyc_l_dm || e.cls.cyc_r_dm)) cyc += e.length;
    for (const auto& e : bikes.edges)
        for (const auto& pc : e.pieces) paths += pc.length;
    if (cyc > 0 || paths > 0) {
        char b[160];
        std::snprintf(b, sizeof(b), tr_lit("Ciclovías: %.1f km sobre las calles · %.1f km por camino propio"), cyc / 1000, paths / 1000);
        job.note(b);
    }
    for (const auto& e : net.edges) {
        if (e.inner || e.pieces.empty()) continue;
        if (e.cls.bus_lane) own += e.length, on += e.on_route ? e.length : 0, names.insert(e.name);
        else if (e.cls.bus_f || e.cls.bus_b) lane += e.length;
    }
    names.erase("");
    if (own > 0 || lane > 0) {
        char b[200];
        std::snprintf(b, sizeof(b), tr_lit("Metrobús / BRT: %.1f km (%.1f km del recorrido, %d paradas) · carriles Solo Bus pintados: %.1f km"), own / 1000, on / 1000, n_station.load(), lane / 1000);
        std::string s = b;
        int k = 0;
        for (const auto& n : names)
            if (k++ < 6) s += (k == 1 ? ": " : ", ") + n;
        job.note(s);
        log::info("routegen: " + s);
    }
}

void Gen::plan_tiles() {
    auto add = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        if (tile_order.count(k)) return;
        if (opt.max_tiles > 0 && static_cast<int>(tiles.size()) >= opt.max_tiles) return;
        tile_order[k] = static_cast<int>(tiles.size());
        tiles.push_back(k);
    };
    // along the first direction; the others only add what is new
    std::set<TileKey> own; // the ones a line runs on
    std::vector<std::vector<V2d>> walked;
    auto walk = [&](const std::vector<V2d>& pts) {
        for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
            const double l = len(pts[i + 1] - pts[i]);
            const V2d d = norm(pts[i + 1] - pts[i]), rt = right_of(d);
            for (double s = 0; s <= l; s += 25) {
                const V2d p = pts[i] + d * s;
                add(p);
                TileKey k;
                fr.tile_of(p, k.first, k.second);
                own.insert(k);
                add(p + rt * 45.0);
                add(p - rt * 45.0);
            }
        }
    };
    for (std::size_t i = 0; i < routes.size(); ++i) {
        if (const auto& v = routes[i].v; is_place(v)) {
            const auto round = tiles_round(fr, fr.to_plane(v.lat, v.lon), v.around);
            own.insert(round[0]);
            for (const auto& k : round) {
                if (tile_order.count(k)) continue;
                tile_order[k] = static_cast<int>(tiles.size());
                tiles.push_back(k);
            }
            continue;
        }
        std::vector<V2d> pts;
        if (const auto g = gtfs_shapes.find(i); g != gtfs_shapes.end()) {
            for (const auto& q : g->second) pts.push_back(fr.to_plane(q.first, q.second));
        } else {
            for (const auto id : routes[i].nodes)
                if (const auto it = osm.nodes.find(id); it != osm.nodes.end()) pts.push_back(fr.to_plane(it->second.lat, it->second.lon));
        }
        walk(pts);
        walked.push_back(pts);
        double km = 0;
        for (std::size_t k = 0; k + 1 < pts.size(); ++k) km += len(pts[k + 1] - pts[k]) * 0.001;
        job.edit([&](Snapshot& s) { s.route_km += static_cast<float>(km); });
    }
    // the first block of the streets that cross the line, whole (last: what a limit on the tiles leaves out first)
    for (std::size_t i = 0; i < walked.size(); ++i)
        for (std::size_t j = 0; j + 1 < walked[i].size(); ++j) {
            const V2d a = walked[i][j], d = norm(walked[i][j + 1] - a), rt = right_of(d);
            for (double s = 0, l = len(walked[i][j + 1] - a); s <= l; s += 25)
                for (const double q : {-kSideTiles, kSideTiles}) add(a + d * s + rt * q);
        }
    // as the preview was left: tiles taken out (never one a line runs on), then the added ones
    std::erase_if(tiles, [&](const TileKey& k) { return opt.edits.drop_tiles.count(k) > 0 && !own.count(k); });
    if (!tiles.empty())
        for (const auto& k : opt.edits.add_tiles)
            if (std::find(tiles.begin(), tiles.end(), TileKey{k.first, k.second}) == tiles.end()) tiles.push_back({k.first, k.second});
    tile_order.clear();
    for (std::size_t i = 0; i < tiles.size(); ++i) tile_order[tiles[i]] = static_cast<int>(i);
}

void Gen::load_areas() {
    for (const auto& [id, w] : osm.ways) {
        if (w.nodes.size() < 4 || w.nodes.front() != w.nodes.back()) continue;
        Area a;
        a.kind = kind_of(w.tags, a.use);
        if (a.kind < 0) continue;
        a.lo = {1e18, 1e18};
        a.hi = {-1e18, -1e18};
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            const auto it = osm.nodes.find(w.nodes[i]);
            if (it == osm.nodes.end()) continue;
            const V2d p = fr.to_plane(it->second.lat, it->second.lon);
            a.p.push_back(p);
            a.lo = {(std::min)(a.lo.x, p.x), (std::min)(a.lo.y, p.y)};
            a.hi = {(std::max)(a.hi.x, p.x), (std::max)(a.hi.y, p.y)};
        }
        if (a.p.size() < 3) continue;
        a.tags = &w.tags;
        a.id = id;
        areas.push_back(std::move(a));
    }
    load_multi_areas();
    clip_water();
    load_coast();
    load_walks();
    std::sort(areas.begin(), areas.end(), [](const Area& a, const Area& b) { return a.id < b.id; });
    for (std::size_t i = 0; i < areas.size(); ++i) {
        const auto c0 = cell(areas[i].lo, 100), c1 = cell(areas[i].hi, 100);
        if (static_cast<double>(c1.first - c0.first) * (c1.second - c0.second) > 40000) continue;
        for (int x = c0.first; x <= c1.first; ++x)
            for (int y = c0.second; y <= c1.second; ++y) area_grid[{x, y}].push_back(static_cast<int>(i));
    }
}

int Gen::area_at(V2d p, unsigned kinds) const {
    const auto it = area_grid.find(cell(p, 100));
    if (it == area_grid.end()) return -1;
    for (const int i : it->second) {
        const auto& a = areas[static_cast<std::size_t>(i)];
        if (((kinds >> a.kind) & 1u) && in_area(a, p)) return i;
    }
    return -1;
}

// The asphalt's width as the aerial shows it: from the middle out to where the picture stops looking like the road.
double Gen::measure(const Edge& e) const {
    // each side on its own, and only where the road's edge is seen: where a tree (or its shade) hangs over the lane
    // the asphalt seems to end short of the kerb, and a street of four lanes was taken for one of three
    std::vector<double> w[2];
    double s = 0;
    for (std::size_t i = 0; i + 1 < e.pts.size(); ++i) {
        const double l = len(e.pts[i + 1] - e.pts[i]);
        const V2d d = norm(e.pts[i + 1] - e.pts[i]), r = right_of(d);
        for (double q = 12 - std::fmod(s, 12.0); q < l; q += 12) {
            const V2d c = e.pts[i] + d * q;
            if (s + q < 14 || s + q > e.length - 14 || !has_aerial(c)) continue;
            // (the way may be drawn a metre or two off: the greyest place near it is the road)
            Rgb ref{};
            double off = 0, best = 1e9;
            for (double o = -2; o <= 2; o += 1) {
                const Rgb k = color(c + r * o);
                const double sat = (std::max)({k.r, k.g, k.b}) - (std::min)({k.r, k.g, k.b}) + std::fabs(o);
                if (sat < best) best = sat, ref = k, off = o;
            }
            if (best > 34) continue;
            for (int side = 0; side < 2; ++side) {
                double x = 0;
                int miss = 0;
                for (; x < 14 && miss < 2; x += 0.5) {
                    const Rgb k = color(c + r * (off + (side ? x : -x)), 0);
                    const double df = std::fabs(k.r - ref.r) + std::fabs(k.g - ref.g) + std::fabs(k.b - ref.b);
                    miss = df > 66 || green(k) ? miss + 1 : 0;
                }
                const double a = x - 0.5 * miss + (side ? off : -off);
                bool hidden = miss < 2; // (no edge at all as far as looked)
                for (double y = x - 1; y <= x + 1 && !hidden; y += 0.5) {
                    const Rgb k = color(c + r * (off + (side ? y : -y)), 0);
                    hidden = green(k) || k.r + k.g + k.b < 0.5f * (ref.r + ref.g + ref.b);
                }
                if (!hidden && a >= 1.5 && a <= 13) w[side].push_back(a);
            }
        }
        s += l;
    }
    double sum = 0;
    for (auto& v : w) {
        if (v.size() < 3) return 0;
        std::sort(v.begin(), v.end());
        // steady along the street, or it was shadows and cars
        if (v[v.size() * 3 / 4] - v[v.size() / 4] > 3.5) return 0;
        sum += v[v.size() * 6 / 10];
    }
    return (std::clamp)(sum, 5.0, 24.0);
}

void Gen::sample_palette() {
    std::vector<Rgb> v, wk;
    for (const auto& e : net.edges) {
        if (!e.on_route || e.inner || e.line.size() < 2) continue;
        for (std::size_t i = 0; i + 1 < e.line.size(); ++i) {
            const V2d c = (e.line[i] + e.line[i + 1]) * 0.5, r = right_of(norm(e.line[i + 1] - e.line[i]));
            if (!has_aerial(c)) continue;
            v.push_back(color(c));
            wk.push_back(color(c + r * (e.cls.road_half() + 1.5)));
        }
    }
    auto median = [](std::vector<Rgb>& a) {
        auto mid = [&](auto f) {
            std::vector<float> q;
            for (const auto& c : a) q.push_back(f(c));
            std::nth_element(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(q.size() / 2), q.end());
            return q[q.size() / 2];
        };
        return Rgb{mid([](Rgb c) { return c.r; }), mid([](Rgb c) { return c.g; }), mid([](Rgb c) { return c.b; })};
    };
    if (v.size() < 12) return;
    // the aerial's haze and shade are not the asphalt's: only its tone and part of its lightness are kept
    auto tone = [](Rgb seen, Rgb usual, float keep) {
        const float l = (seen.r + seen.g + seen.b) / 3.f, u = (usual.r + usual.g + usual.b) / 3.f;
        const float want = u + (std::clamp)(l - u, -45.f, 45.f) * keep;
        const float k = l > 1 ? want / l : 1;
        auto mix = [&](float a, float b) { return (std::clamp)(0.5f * a * k + 0.5f * b * want / u, 30.f, 230.f); };
        return Rgb{mix(seen.r, usual.r), mix(seen.g, usual.g), mix(seen.b, usual.b)};
    };
    pal.asphalt = tone(median(v), pal.asphalt, 0.35f);
    { // (it has next to no colour of its own: a photo's green cast is the camera's)
        const float l = (pal.asphalt.r + pal.asphalt.g + pal.asphalt.b) / 3.f;
        for (float* q : {&pal.asphalt.r, &pal.asphalt.g, &pal.asphalt.b}) *q = l + (*q - l) * 0.25f;
    }
    pal.sidewalk = tone(median(wk), pal.sidewalk, 0.35f);
}

void Gen::write_library() {
    write_road_base(lib_dir, pal);
    std::map<RoadClass, std::set<int>> cls;
    for (const auto& e : net.edges)
        if (!e.inner)
            for (const auto& pc : e.pieces) cls[e.cls].insert(pc.form());
    std::vector<std::pair<RoadClass, std::set<int>>> v(cls.begin(), cls.end());
    std::set<std::string> drawn;
    std::vector<char> paint;
    for (const auto& c : v) paint.push_back(drawn.insert(c.first.road_stem()).second);
    if (!opt.rail_picture.empty()) lay_rail_picture(sco_dir / "texture", opt.omsi_root / fs::u8path(opt.rail_picture));
    parallel(static_cast<int>(v.size()) + 1, workers(), job, [&](int i) {
        if (i == 0) {
            write_house_textures(sco_dir / "texture");
            if (opt.trees || british) write_place_scos(sco_dir);
            if (british) write_british_scos(sco_dir);
            if (hong_kong) write_hong_kong_scos(sco_dir);
            if (std::any_of(v.begin(), v.end(), [](const auto& c) { return c.first.bus_lane; }))
                for (const int dm : kStationWide)
                    for (const int l : kStationLens) write_station_sco(sco_dir, dm, l);
            return;
        }
        const auto& c = v[static_cast<std::size_t>(i - 1)];
        write_road(lib_dir, c.first, c.second, pal, left_hand, paint[static_cast<std::size_t>(i - 1)] != 0);
    });
    read_listed();
    if (!trees.empty()) return; // (the user's own)
    const auto tr = opt.omsi_root / "Sceneryobjects" / "Trees_MC";
    for (int i = 1; i <= 13; ++i) { // (the last three: pines and firs)
        char n[40];
        if (i > 10) std::snprintf(n, sizeof(n), "fir_medium_%02d.sco", i - 10);
        else std::snprintf(n, sizeof(n), "tree_medium_%02d.sco", i);
        std::ifstream f(tr / n, std::ios::binary);
        std::string l;
        while (std::getline(f, l)) {
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
            if (l != "[tree]" || !std::getline(f, l)) continue;
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
            (i > 10 ? firs : trees).push_back({tr / n, l});
            break;
        }
    }
}

// The user's list of objects: the ones that are installed.
void Gen::read_listed() {
    if (std::exchange(mine_read, true)) return;
    int n = 0, gone = 0;
    std::error_code ec;
    for (int k = 0; k < kObjectKinds; ++k)
        for (const auto& o : opt.objects.of[static_cast<std::size_t>(k)])
            fs::is_regular_file(opt.omsi_root / fs::u8path(o.path), ec) ? (++n, mine[static_cast<std::size_t>(k)].push_back(o)) : void(++gone);
    for (const auto& o : mine[static_cast<std::size_t>(ObjectKind::tree)]) {
        const fs::path p = opt.omsi_root / fs::u8path(o.path);
        std::ifstream f(p, std::ios::binary);
        std::string l, tex;
        const auto next = [&] {
            if (!std::getline(f, l)) return false;
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
            return true;
        };
        while (next())
            if (l == "[tree]" && next()) {
                tex = l;
                break;
            }
        trees.push_back({p, tex});
    }
    if (!opt.objects.empty()) log::info("routegen: objects of the list " + opt.objects.name + ": " + std::to_string(n) + ", not installed " + std::to_string(gone));
    if (gone) {
        char b[160];
        std::snprintf(b, sizeof(b), tr_lit("%d objetos de la lista no están instalados: van los de siempre en su lugar."), gone);
        job.note(b);
    }
}

void Gen::look_at_lanes(const fs::path& map_dir) const {
    const auto t0 = std::chrono::steady_clock::now();
    bool whole = true; // (a very large map: no more than half a minute of it)
    const auto seen = check_map(opt.omsi_root, map_dir, [&] { return job.cancelled() || (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(30) && !(whole = false)); });
    if (seen.lanes.empty()) return;
    const std::string s = "routegen: " + omsi::routegen::told(seen) + (whole ? "" : "\n  (not all of the map was looked at)");
    if (seen.gaps.empty() && seen.walls.empty()) log::info(s);
    else log::warn(s);
}

std::vector<fs::path> Gen::check_splines() const {
    std::map<fs::path, std::pair<const RoadClass*, int>> named; // (no class: the railway's)
    const auto add = [&](const Edge& e) {
        for (const auto& pc : e.pieces) named.try_emplace(lib_dir / (e.cls.stem() + kind_suffix(pc.form()) + ".sli"), &e.cls, pc.form());
    };
    for (const auto& e : net.edges)
        if (!e.old) add(e);
    for (const auto& e : bikes.edges) add(e);
    for (const auto& r : tracks)
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i)
            named.try_emplace(lib_dir / track_file(r, i), nullptr, 0);
    std::vector<fs::path> made_now;
    int gone = 0;
    for (const auto& [p, what] : named) {
        std::error_code ec;
        if (fs::exists(p, ec)) continue;
        if (what.first) (void)write_road(lib_dir, *what.first, {what.second}, pal, left_hand, !fs::exists(lib_dir / "texture" / (what.first->road_stem() + ".bmp"), ec) && !fs::exists(lib_dir / "texture" / (what.first->road_stem() + ".dds"), ec));
        else (void)write_rails(lib_dir);
        const bool now = fs::exists(p, ec);
        now ? made_now.push_back(p) : void(++gone);
        log::warn("routegen: spline file missing at the end: " + path_utf8(p.filename()) + (now ? " (made now)" : " (NOT MADE: its streets will not show)"));
    }
    log::info("routegen: spline files named " + std::to_string(named.size()) + ", missing " + std::to_string(gone));
    return made_now;
}

// A crossing up in the air: on a bridge, or lifted with a street passing under it. Any other lifted one stands on the
// ground, which comes up to it: no walls round it.
bool Gen::is_hung(const Cluster& c) const {
    if (std::all_of(c.edges.begin(), c.edges.end(), [&](int ei) { return net.edges[static_cast<std::size_t>(ei)].bridge; })) return true;
    if (c.lift <= 0.5) return false;
    const auto k = cell(c.c);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = rs_grid.find({k.first + a, k.second + b}); it != rs_grid.end())
                for (const int i : it->second) {
                    const auto& r = rs[static_cast<std::size_t>(i)];
                    if (r.edge >= 0 && r.z < c.z - 2.5 && len(r.p - c.c) - r.half < 14 && std::find(c.edges.begin(), c.edges.end(), r.edge) == c.edges.end()) return true;
                }
    return false;
}

void Gen::index_roads() {
    auto add = [&](V2d p, double z, double half, int e, int lv, V2d dir, double road, double wl, double wr) {
        rs_grid[cell(p)].push_back(static_cast<int>(rs.size()));
        rs.push_back({p, z, half, e, lv, dir, road, wl, wr});
    };
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const auto& e = net.edges[i];
        for (const auto& pc : e.pieces) {
            const int k = (std::max)(1, static_cast<int>(pc.length / 4.0));
            for (int q = 0; q <= k; ++q) {
                const double t = static_cast<double>(q) / k, x = t * pc.length;
                const V2d d = dir_of_heading(pc.heading);
                V2d p = pc.p + d * x;
                if (pc.radius != 0) {
                    const V2d o = pc.p + right_of(d) * pc.radius, u = pc.p - o;
                    const double a = -x / pc.radius, ca = std::cos(a), sa = std::sin(a);
                    p = o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
                }
                // the same cubic the game bends the street with
                const double L = pc.length, m0 = pc.g0 * L, m1 = pc.g1 * L, dz = pc.z1 - pc.z;
                const double z = pc.z + m0 * t + (3 * dz - 2 * m0 - m1) * t * t + (m0 + m1 - 2 * dz) * t * t * t;
                add(p, z, e.cls.half(), static_cast<int>(i), pc.kind == 0 ? 0 : pc.kind >= 10 ? -1 : 1, dir_of_heading(pc.heading + (pc.radius != 0 ? x / pc.radius * 57.29578 : 0.0)),
                    e.cls.road_half(), 0.1 * e.cls.side_l_dm, 0.1 * e.cls.side_r_dm);
            }
        }
    }
    for (std::size_t c = 0; c < net.clusters.size(); ++c) {
        auto& cl = net.clusters[c];
        if ((cl.edges.size() < 2 && !cl.round) || cl.joint) continue;
        double z = 0, n = 0;
        struct End {
            V2d p;
            double z, h, w; // w: its sidewalk
        };
        std::vector<End> ends;
        int walks = 0, rank = 0;
        for (const int ei : cl.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty()) continue;
            if (e.a == static_cast<int>(c)) ends.push_back({e.pieces.front().p, e.pieces.front().z, e.cls.half(), 0.1 * e.cls.side_dm()});
            if (e.b == static_cast<int>(c)) ends.push_back({e.line.back(), e.pieces.back().z1, e.cls.half(), 0.1 * e.cls.side_dm()});
            walks += e.cls.side_dm() >= 10;
            rank = (std::max)(rank, e.cls.rank);
        }
        for (const auto& q : ends) z += q.z, n += 1;
        if (n == 0) continue;
        cl.z = z / n;
        const bool hung = is_hung(cl);
        const bool paved = rank < 3 && walks >= 2; // (add_crossing gives it sidewalks)
        if (!hung && cl.lift >= -1.2) {
            double far_ = 0;
            for (const auto& q : ends) far_ = (std::max)(far_, len(q.p - cl.c));
            add_plate(cl.c, far_, ends);
            auto& pl = plates.back();
            for (const auto& q : ends) {
                const V2d side = right_of(norm(q.p - cl.c)) * ((std::max)(1.0, q.h - q.w) + 0.6);
                pl.mouths.push_back({q.p - side, q.p + side});
            }
            pl.island = cl.ring_r > 0 ? (std::max)(0.0, cl.ring_r - cl.ring_w / 2 - 1.0) : 0.0;
        }
        for (const auto& q : ends)
            for (double t = 0; t <= 1.0; t += 0.2)
                add(q.p + (cl.c - q.p) * t, q.z + (cl.z - q.z) * t, q.h, -1, hung ? 1 : cl.lift < -1.2 ? -1 : 0, len(cl.c - q.p) > 0.1 ? norm(cl.c - q.p) : V2d{0, 1},
                    paved ? q.h - q.w : q.h, paved ? q.w : 0.0, paved ? q.w : 0.0);
    }
}

void Gen::number_all() {
    for (auto& e : net.edges)
        for (auto& p : e.pieces) p.id = next_id++;
}

// the ways the lines take through each crossing
void Gen::list_needs() {
    for (const auto& e : net.edges)
        for (const auto& pc : e.pieces) {
            if (pc.kind != 1 && pc.kind != 2) continue;
            const Spot s = spot(e, pc.s0 + pc.length * 0.5);
            decks.push_back({s.p, s.d, e.cls.half(), pc.length * 0.5 + 0.5, s.z});
        }
    turn_rounds();
    for (auto& r : routes) need_ways(r.steps);
}

// Where a line turns round in the middle of a crossing, back into the street it came by (the bus does it in a yard the map
// does not know): round the block instead, or its way ended there and went on as another trip.
void Gen::turn_rounds() {
    const auto back_at = [&](const std::vector<Step>& s, std::size_t k) {
        if (s[k - 1].edge < 0 || s[k].edge != s[k - 1].edge || s[k].fwd == s[k - 1].fwd) return false;
        const auto& e = net.edges[static_cast<std::size_t>(s[k].edge)];
        const int c = s[k - 1].fwd ? e.b : e.a;
        return !e.pieces.empty() && c >= 0 && !net.clusters[static_cast<std::size_t>(c)].joint;
    };
    for (auto& r : routes)
        drop_stubs(r.steps);
    if (std::none_of(routes.begin(), routes.end(), [&](const Route& r) {
            for (std::size_t k = 1; k < r.steps.size() && !r.nearby; ++k)
                if (back_at(r.steps, k)) return true;
            return false;
        })) return;
    const std::size_t N = net.edges.size() * 2;
    const auto open = [&](int e, bool fwd) {
        const auto& x = net.edges[static_cast<std::size_t>(e)];
        return !x.pieces.empty() && !x.inner && !x.cls.bike && (fwd ? x.cls.fwd : x.cls.back) > 0 && (fwd || !x.oneway);
    };
    std::vector<std::vector<int>> next(N); // (edge * 2 + along it) -> the ones it may go on into
    for (std::size_t c = 0; c < net.clusters.size(); ++c) {
        const auto& cl = net.clusters[c];
        const auto join = [&](int a, bool af, int b, bool bf) {
            if (open(a, af) && open(b, bf)) next[static_cast<std::size_t>(a * 2 + af)].push_back(b * 2 + bf);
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
    for (auto& r : routes) {
        if (r.nearby) continue;
        for (std::size_t k = 1; k < r.steps.size(); ++k) {
            if (!back_at(r.steps, k)) continue;
            const int from = r.steps[k - 1].edge * 2 + r.steps[k - 1].fwd, to = r.steps[k].edge * 2 + r.steps[k].fwd;
            std::map<int, std::pair<double, int>> got{{from, {0.0, -1}}};
            std::set<std::pair<double, int>> todo{{0.0, from}};
            while (!todo.empty()) {
                const auto [d, s] = *todo.begin();
                todo.erase(todo.begin());
                if (s == to || d > 3000) break;
                for (const int t : next[static_cast<std::size_t>(s)]) {
                    const double q = d + (t == to ? 0.0 : net.edges[static_cast<std::size_t>(t / 2)].length + 25);
                    const auto had = got.find(t);
                    if (had != got.end() && had->second.first <= q) continue;
                    if (had != got.end()) todo.erase({had->second.first, t});
                    got[t] = {q, s};
                    todo.insert({q, t});
                }
            }
            const std::string where = net.edges[static_cast<std::size_t>(from / 2)].name;
            if (!got.count(to)) {
                log::info("routegen: " + r.v.name + " turns round in " + where + ": no way round");
                continue;
            }
            std::vector<Step> way;
            for (int s = got.at(to).second; s != from; s = got.at(s).second) way.push_back({s / 2, (s & 1) != 0});
            std::reverse(way.begin(), way.end());
            log::info("routegen: " + r.v.name + " turns round in " + where + ": by " + std::to_string(way.size()) + " streets, " + std::to_string(static_cast<int>(got.at(to).first)) + " m");
            r.steps.insert(r.steps.begin() + static_cast<std::ptrdiff_t>(k), way.begin(), way.end());
            k += way.size();
        }
    }
}

void Gen::drop_stubs(std::vector<Step>& steps) const {
    // out of a crossing and straight back into it over a stub (how the avenue is drawn there): not a way a bus drives
    for (std::size_t k = 0; k + 3 < steps.size();) {
        const auto a = steps[k + 1], b = steps[k + 2];
        bool stub = steps[k].edge >= 0 && a.edge >= 0 && b.edge >= 0 && steps[k + 3].edge >= 0;
        if (stub) {
            const auto &ea = net.edges[static_cast<std::size_t>(a.edge)], &eb = net.edges[static_cast<std::size_t>(b.edge)];
            stub = (a.fwd ? ea.a : ea.b) == (b.fwd ? eb.b : eb.a) && ea.length + eb.length < 60;
        }
        if (stub) steps.erase(steps.begin() + static_cast<std::ptrdiff_t>(k) + 1, steps.begin() + static_cast<std::ptrdiff_t>(k) + 3);
        else ++k;
    }
}

// the ways one line takes through the crossings, as its streets are numbered now
void Gen::need_ways(std::vector<Step>& steps) {
    for (std::size_t k = 1; k < steps.size(); ++k) {
        const auto &a = steps[k - 1], &b = steps[k];
        if (a.edge < 0 || b.edge < 0) continue;
        const auto &ea = net.edges[static_cast<std::size_t>(a.edge)], &eb = net.edges[static_cast<std::size_t>(b.edge)];
        const int c = a.fwd ? ea.b : ea.a;
        if (c != (b.fwd ? eb.a : eb.b) || ea.pieces.empty() || eb.pieces.empty() || net.clusters[static_cast<std::size_t>(c)].joint) continue;
        needs[c].insert({a.fwd ? ea.pieces.back().id : ea.pieces.front().id, b.fwd ? eb.pieces.front().id : eb.pieces.back().id});
    }
}

std::vector<std::pair<std::int32_t, std::int32_t>> Gen::missing_ways(int cluster) const {
    std::vector<std::pair<std::int32_t, std::int32_t>> out;
    const auto it = needs.find(cluster);
    if (it == needs.end()) return out;
    for (const auto& w : it->second) {
        std::set<int> lanes;
        for (const auto& h : made[static_cast<std::size_t>(cluster)].hops)
            if (h.first && h.from_spline == w.first) lanes.insert(h.from_sli);
        if (std::none_of(lanes.begin(), lanes.end(), [&](int l) { return !through(cluster, w.first, l, w.second, nullptr).empty(); })) out.push_back(w);
    }
    return out;
}

// the streets' ends at a crossing, as the crossing tool takes them
std::vector<map::SplineInst> Gen::arms_of(int ci) const {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    std::vector<map::SplineInst> arms;
    std::set<std::int32_t> seen;
    for (const int ei : c.edges) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.pieces.empty()) continue;
        if (e.a == ci && seen.insert(e.pieces.front().id).second) arms.push_back(inst(e, 0, e.pieces.front().p - c.c, 1.0));
        if (e.b == ci && seen.insert(e.pieces.back().id).second) arms.push_back(inst(e, e.pieces.size() - 1, e.pieces.back().p - c.c, 1.0));
    }
    return arms;
}

// What each lane may do at a crossing: the arrows painted on it (turn:lanes), no way into a street the map does not
// lead to or forbids turning into, and a way into every one it does lead to.
Gen::Plan Gen::plan_crossing(int ci, const std::vector<map::SplineInst>& arms, editor::JunctionParams p) const {
    Plan out;
    p.median_ext = p.splitters = false;
    p.crossings = p.pedestrians = p.stop_lines = p.refuges = p.turn_islands = p.lane_lines = p.give_way_marks = false;
    p.signals = {};
    p.kind = 0;
    p.quiet = true;
    p.links_only = true;
    out.radius = p.corner_radius;
    auto r = editor::build_junction(arms, opt.omsi_root, p);
    if (!r.error.empty()) return out;
    out.ok = true;
    struct End {
        int edge = -1;
        bool b = false;
        V2d d;                       // out of the crossing
        std::vector<int> in, out;    // its lanes (.sli paths), the kerb's first
    };
    std::map<std::int32_t, End> ends;
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    for (const int ei : c.edges) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.pieces.empty()) continue;
        const auto ln = lanes_of(e.cls, left_hand);
        for (int b = 0; b < 2; ++b) {
            if ((b ? e.b : e.a) != ci) continue;
            End x;
            x.edge = ei;
            x.b = b;
            const Spot s = spot(e, b ? e.length : 0.0);
            x.d = b ? s.d * -1.0 : s.d;
            for (std::size_t q = 0; q < ln.size(); ++q)
                if (ln[q].typ == 0) ((ln[q].dir == 1) == (b == 1) ? x.out : x.in).push_back(static_cast<int>(q));
            // (lanes_of goes from the left; the lanes along the street keep to its right, the others to its left)
            const auto kerb_first = [&](std::vector<int>& v, bool along) {
                if (along != left_hand) std::reverse(v.begin(), v.end());
            };
            kerb_first(x.in, b == 1);
            kerb_first(x.out, b == 0);
            ends[b ? e.pieces.back().id : e.pieces.front().id] = std::move(x);
        }
    }
    // the arrows
    for (const auto& a : r.arms) {
        editor::JunctionLaneRule rule{a.spline_id, {}};
        bool any = false;
        for (const int key : a.in_sli) {
            std::uint8_t mv = 0;
            for (const auto& l : a.lanes) {
                if (l.sli != key || l.typ != 0) continue;
                const auto it = ends.find(l.spline_id);
                if (it == ends.end()) break;
                const auto tl = turn_lanes(net.edges[static_cast<std::size_t>(it->second.edge)], !it->second.b, left_hand);
                const int own = l.src_sli >= 0 ? l.src_sli : l.sli;
                const auto at = std::find(it->second.in.begin(), it->second.in.end(), own);
                if (tl.size() == it->second.in.size() && at != it->second.in.end()) mv = tl[static_cast<std::size_t>(at - it->second.in.begin())];
                break;
            }
            any |= mv != 0;
            rule.moves.push_back(mv);
        }
        if (any) out.rules.push_back(std::move(rule));
    }
    if (!out.rules.empty()) {
        p.lane_rules = out.rules;
        auto r2 = editor::build_junction(arms, opt.omsi_root, p);
        if (r2.error.empty()) r = std::move(r2);
        else out.rules.clear(), p.lane_rules.clear();
    }
    std::set<std::pair<std::int32_t, std::int32_t>> may, must, lawful; // (lawful: without what only the line is let do)
    {
        // a Metrobus down the middle: no car turns across it (the junction leaves those ways out, they are not asked for
        // again; a line that drives one has it all the same)
        const double side = left_hand ? 1.0 : -1.0; // where one turns across: to the right of A's way in, or left
        const auto over_bus_road = [&](const End& A, const End& B) {
            const auto mouth = [&](const End& x) { const auto& e = net.edges[static_cast<std::size_t>(x.edge)]; return spot(e, x.b ? e.length : 0.0).p; };
            const V2d in = A.d * -1.0, across = right_of(in) * side, p = mouth(A);
            if (dot(B.d, across) < 0.5 && dot(B.d, in) > -0.8) return false;
            for (const auto& [s, x] : ends) {
                if (!net.edges[static_cast<std::size_t>(x.edge)].cls.bus_lane || std::fabs(dot(x.d, in)) < 0.9) continue;
                const double off = dot(mouth(x) - p, across);
                if (off > 1.0 && off < 25.0) return true;
            }
            return false;
        };
        std::map<int, std::int32_t> id;
        for (const auto& [s, x] : ends) id[x.edge * 2 + x.b] = s;
        for (const auto& [f, t] : allowed_turns(net, ci, inner[static_cast<std::size_t>(ci)], turns)) {
            const auto a = id.find(f), b = id.find(t);
            if (a == id.end() || b == id.end()) continue;
            may.insert({a->second, b->second});
            const auto &A = ends[a->second], &B = ends[b->second];
            const bool bus = net.edges[static_cast<std::size_t>(A.edge)].cls.bus_lane || net.edges[static_cast<std::size_t>(B.edge)].cls.bus_lane;
            if (dot(A.d, B.d) < 0.8 && !bus && !over_bus_road(A, B)) must.insert({a->second, b->second}); // (not back into the street beside it)
        }
        lawful = may;
        if (const auto it = needs.find(ci); it != needs.end())
            for (const auto& w : it->second) may.insert(w), must.insert(w);
    }
    using Key = std::tuple<std::int32_t, int, std::int32_t>; // road, its lane, the road it goes to
    std::map<Key, std::vector<int>> now, was;
    std::map<std::pair<std::int32_t, int>, std::pair<std::int32_t, int>> own; // (road, lane) -> its own spline and path
    std::map<std::pair<std::int32_t, int>, std::pair<std::int32_t, int>> key_of;
    for (const auto& a : r.arms)
        for (const auto& l : a.lanes)
            if (l.typ == 0) own[{a.spline_id, l.sli}] = {l.spline_id, l.src_sli >= 0 ? l.src_sli : l.sli}, key_of[own[{a.spline_id, l.sli}]] = {a.spline_id, l.sli};
    for (const auto& a : r.arms)
        for (const auto& k : a.links) now[{a.spline_id, k.from_sli, r.arms[static_cast<std::size_t>(k.to_arm)].spline_id}].push_back(k.to_sli);
    was = now;
    std::set<std::pair<std::int32_t, std::int32_t>> have;
    for (auto& [k, v] : now) {
        const auto f = own[{std::get<0>(k), std::get<1>(k)}].first;
        std::erase_if(v, [&](int to) {
            const auto t = own[{std::get<2>(k), to}].first;
            if (may.count({f, t}) || !ends.count(f) || !ends.count(t)) {
                have.insert({f, t});
                return false;
            }
            ++out.cut;
            return true;
        });
    }
    for (const auto& w : must) {
        if (have.count(w)) continue;
        const auto fa = ends.find(w.first), fb = ends.find(w.second);
        if (fa == ends.end() || fb == ends.end() || fa->second.in.empty() || fb->second.out.empty()) continue;
        const auto &A = fa->second, &B = fb->second;
        const V2d in = A.d * -1.0;
        const double phi = std::atan2(cross(in, B.d), dot(in, B.d)) * 57.2958; // + left
        std::vector<std::pair<int, int>> pairs;
        if (std::fabs(phi) < 35)
            for (std::size_t i = 0; i < (std::max)(A.in.size(), B.out.size()); ++i)
                pairs.push_back({A.in[(std::min)(i, A.in.size() - 1)], B.out[(std::min)(i, B.out.size() - 1)]});
        else if ((phi > 0) == left_hand) pairs.push_back({A.in.front(), B.out.front()});
        else pairs.push_back({A.in.back(), B.out.back()});
        bool put = false;
        for (const auto& [i, o] : pairs) {
            const auto ka = key_of.find({w.first, i}), kb = key_of.find({w.second, o});
            if (ka == key_of.end() || kb == key_of.end() || ka->second.first == kb->second.first) continue;
            auto& v = now[{ka->second.first, ka->second.second, kb->second.first}];
            if (std::find(v.begin(), v.end(), kb->second.second) == v.end()) v.push_back(kb->second.second);
            put = true;
        }
        if (put) ++out.added;
        else ++out.lost;
    }
    // A lane whose only ways on were the forbidden ones (the inner lanes of a street that may only turn to its kerb side): it
    // turns beside the others, or cars came to a dead end in it.
    {
        std::map<std::int32_t, int> arm_at;
        for (std::size_t i = 0; i < r.arms.size(); ++i) arm_at[r.arms[i].spline_id] = static_cast<int>(i);
        std::vector<std::vector<editor::JunctionArmInfo::Link>> links(r.arms.size());
        for (const auto& [k, v] : now)
            for (const int to : v) links[static_cast<std::size_t>(arm_at.at(std::get<0>(k)))].push_back({std::get<1>(k), arm_at.at(std::get<2>(k)), to, 0, false});
        const auto car_end = [&](int arm, int sli) -> std::int32_t { // the street's own spline that lane is on (0: a bus road, none)
            const auto o = own.find({r.arms[static_cast<std::size_t>(arm)].spline_id, sli});
            if (o == own.end()) return 0;
            const auto e = ends.find(o->second.first);
            return e == ends.end() || net.edges[static_cast<std::size_t>(e->second.edge)].cls.bus_lane ? 0 : e->first;
        };
        const auto got = editor::join_loose_lanes(r.arms, out.rules, [&](int a, int from, int b, int to) {
            const auto f = car_end(a, from), t = car_end(b, to);
            return f && t && lawful.count({f, t}) && (must.count({f, t}) || have.count({f, t}));
        }, links);
        for (std::size_t i = 0; i < got.size(); ++i) {
            if (!got[i]) continue;
            const auto id = r.arms[i].spline_id;
            for (auto& [k, v] : now)
                if (std::get<0>(k) == id) v.clear();
            for (const auto& l : links[i]) now[{id, l.from_sli, r.arms[static_cast<std::size_t>(l.to_arm)].spline_id}].push_back(l.to_sli);
            out.added += got[i];
        }
    }
    for (auto& [k, v] : now)
        if (v != was[k]) out.picks.push_back({std::get<0>(k), std::get<1>(k), std::get<2>(k), v});
    out.off = r.off_road_paths;
    for (const auto& a : r.arms) {
        editor::JunctionArmInfo m;
        m.mouth_x = a.mouth_x, m.mouth_y = a.mouth_y, m.dir_x = a.dir_x, m.dir_y = a.dir_y;
        m.u_l = a.u_l, m.u_r = a.u_r;
        out.arms.push_back(std::move(m));
    }
    if (!out.picks.empty()) {
        p.link_picks = out.picks;
        const auto r3 = editor::build_junction(arms, opt.omsi_root, p);
        if (r3.error.empty()) out.off = r3.off_road_paths;
        else out.picks.clear(), p.link_picks.clear();
    }
    // a lane that still runs over a kerb: rounder corners leave it more road
    const float r0 = p.corner_radius;
    for (const float rad : {r0 * 1.7f, r0 * 2.6f, 2.5f}) {
        if (out.off == 0) break;
        p.corner_radius = rad;
        const auto r4 = editor::build_junction(arms, opt.omsi_root, p);
        if (r4.error.empty() && r4.off_road_paths < out.off) out.off = r4.off_road_paths, out.radius = rad;
    }
    return out;
}

// The same, kept: a crossing whose streets have not changed is not judged again.
Gen::Plan Gen::plan_of(int ci, const std::vector<map::SplineInst>& arms, const editor::JunctionParams& p) {
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&](const void* d, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) h = (h ^ static_cast<const unsigned char*>(d)[i]) * 1099511628211ull;
    };
    const auto num = [&](auto v) { mix(&v, sizeof(v)); };
    std::vector<std::int32_t> ids;
    for (const auto& a : arms) {
        const auto& s = a.sli_path.native();
        mix(s.data(), s.size() * sizeof(s[0]));
        for (const float v : {a.position.x, a.position.y, a.position.z, a.heading_deg, a.length, a.radius, a.start_grad, a.end_grad, a.delta_height}) num(v);
        ids.push_back(a.id);
    }
    for (const auto n : net.clusters[static_cast<std::size_t>(ci)].nodes) num(n);
    num(p.corner_radius);
    num(p.sidewalks);
    num(p.ways.size());
    const bool need = needs.count(ci) > 0;
    if (!need) {
        std::lock_guard<std::mutex> lk(plans_mu);
        if (const auto it = plans.find(h); it != plans.end()) {
            Plan q = it->second;
            const auto now = [&](std::int32_t& id) {
                for (std::size_t i = 0; i < q.ids.size() && i < ids.size(); ++i)
                    if (q.ids[i] == id) {
                        id = ids[i];
                        return;
                    }
            };
            for (auto& x : q.rules) now(x.spline_id);
            for (auto& x : q.picks) now(x.from_spline), now(x.to_spline);
            q.ids = ids;
            return q;
        }
    }
    Plan q = plan_crossing(ci, arms, p);
    q.ids = ids;
    if (!need) {
        std::lock_guard<std::mutex> lk(plans_mu);
        plans[h] = q;
    }
    return q;
}

// Crossings that were made of several mapped ones, where a lane then runs over a sidewalk: taken apart again, one
// crossing each with a short street between them, wherever that makes it better.
void Gen::split_crossings(const std::function<void()>& make) {
    using Ends = std::pair<std::int64_t, std::int64_t>;
    const auto ends_of = [](const Edge& e) { return Ends{(std::min)(e.osm.front(), e.osm.back()), (std::max)(e.osm.front(), e.osm.back())}; };
    const auto judge = [&](const std::vector<int>& which) {
        std::vector<int> bad(net.clusters.size(), 0);
        std::int32_t id = 1;
        for (auto& e : net.edges)
            for (auto& p : e.pieces) p.id = id++;
        inner = inner_edges(net);
        parallel(static_cast<int>(which.size()), workers(), job, [&](int i) {
            const int ci = which[static_cast<std::size_t>(i)];
            const auto& c = net.clusters[static_cast<std::size_t>(ci)];
            if (c.joint || c.round || c.edges.size() < 3) return;
            const auto arms = arms_of(ci);
            if (arms.size() < 3) return;
            editor::JunctionParams p;
            p.drive_side = left_hand ? 1 : 0;
            int rank = 0, walks = 0;
            for (const int ei : c.edges) {
                const auto& k = net.edges[static_cast<std::size_t>(ei)].cls;
                rank = (std::max)(rank, k.rank);
                walks += k.side_dm() > 0;
            }
            p.corner_radius = rank >= 2 ? 7.f : 5.f;
            p.sidewalks = rank < 3 && walks >= 2;
            ground_of(net, ci, inner[static_cast<std::size_t>(ci)], turns, p);
            p.ways_first = true;
            const auto pl = plan_of(ci, arms, p);
            // (one of many mapped crossings is a square of asphalt nobody could read: better several)
            bad[static_cast<std::size_t>(ci)] = (pl.ok ? pl.off * 2 + pl.lost * 3 : 6) + (std::max)(0, static_cast<int>(c.nodes.size()) - 4) * 2;
        });
        return bad;
    };
    std::vector<int> all;
    for (std::size_t c = 0; c < net.clusters.size(); ++c)
        if (net.clusters[c].nodes.size() > 1 && net.clusters[c].edges.size() >= 3) all.push_back(static_cast<int>(c));
    auto bad = judge(all);
    int before = 0, first = 0;
    for (const int b : bad) before += b, first += b > 0;
    std::set<Ends> tried;
    int score = before;
    for (int round = 0; round < 5 && !job.cancelled(); ++round) {
        struct Try {
            std::vector<Ends> e;
            std::vector<std::int64_t> nodes;
            int bad;
        };
        std::vector<Try> tries;
        for (std::size_t c = 0; c < net.clusters.size(); ++c) {
            if (bad[c] == 0 || net.clusters[c].round) continue;
            const Edge* pick = nullptr;
            std::vector<Ends> many;
            for (const int ii : inner[c]) {
                const auto& e = net.edges[static_cast<std::size_t>(ii)];
                if (e.length < 9 || e.osm.front() == e.osm.back() || tried.count(ends_of(e))) continue;
                if (!pick || e.length > pick->length) pick = &e;
                if (e.length >= 14) many.push_back(ends_of(e));
            }
            if (!pick) continue;
            if (round > 0 || net.clusters[c].nodes.size() <= 4 || many.size() < 2) many = {ends_of(*pick)};
            tries.push_back({std::move(many), net.clusters[c].nodes, bad[c]});
        }
        if (tries.empty()) break;
        for (const auto& t : tries) {
            apart.insert(t.e.begin(), t.e.end());
            if (t.e.size() == 1) tried.insert(t.e[0]); // (all of them at once did not do: one by one)
        }
        make();
        std::set<int> look;
        for (std::size_t c = 0; c < net.clusters.size(); ++c)
            if (net.clusters[c].nodes.size() > 1) look.insert(static_cast<int>(c));
        std::vector<std::set<int>> parts;
        for (const auto& t : tries) {
            parts.emplace_back();
            for (const auto n : t.nodes)
                if (const auto it = net.node_cluster.find(n); it != net.node_cluster.end()) parts.back().insert(it->second), look.insert(it->second);
        }
        bad = judge({look.begin(), look.end()});
        bool undo = false;
        for (std::size_t i = 0; i < tries.size(); ++i) {
            int now = 0;
            for (const int c : parts[i]) now += bad[static_cast<std::size_t>(c)];
            if (now < tries[i].bad) continue;
            for (const auto& e : tries[i].e) apart.erase(e);
            undo = true;
        }
        if (undo) {
            make();
            look.clear();
            for (std::size_t c = 0; c < net.clusters.size(); ++c)
                if (net.clusters[c].nodes.size() > 1) look.insert(static_cast<int>(c));
            for (const auto& t : tries)
                for (const auto n : t.nodes)
                    if (const auto it = net.node_cluster.find(n); it != net.node_cluster.end()) look.insert(it->second);
            bad = judge({look.begin(), look.end()});
        }
        score = 0;
        for (const int b : bad) score += b;
    }
    int last = 0;
    for (const int b : bad) last += b > 0;
    log::info("routegen: crossings taken apart: " + std::to_string(apart.size()) + "; lanes over a kerb at " + std::to_string(first) + " crossings (" +
              std::to_string(before) + ") -> " + std::to_string(last) + " (" + std::to_string(score) + "), turn rules " + std::to_string(turns.count));
}


// The streets that pass by a crossing at its height without meeting it.
std::vector<editor::JunctionWay> Gen::streets_beside(int ci, bool own, bool inside) const {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    std::vector<editor::JunctionWay> out;
    std::set<int> seen;
    if (!own) seen.insert(c.edges.begin(), c.edges.end());
    const auto at = cell(c.c);
    for (int a = -2; a <= 2; ++a)
        for (int b = -2; b <= 2; ++b) {
            const auto it = rs_grid.find({at.first + a, at.second + b});
            if (it == rs_grid.end()) continue;
            for (const int i : it->second) {
                const auto& s = rs[static_cast<std::size_t>(i)];
                if (s.edge < 0 || (!own && s.lv != 0) || len(s.p - c.c) > 60 || !seen.insert(s.edge).second) continue;
                const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
                editor::JunctionWay w;
                w.half = static_cast<float>(e.cls.road_half());
                w.oneway = e.oneway;
                // (a long straight one has its points far away: the stretch that is here all the same)
                const auto add = [&](V2d q) { w.x.push_back(static_cast<float>(q.x - c.c.x)), w.y.push_back(static_cast<float>(q.y - c.c.y)); };
                for (std::size_t k = 1; k < e.line.size(); ++k) {
                    const V2d p0 = e.line[k - 1], d = e.line[k] - p0;
                    const double l = len(d);
                    if (l < 1e-6) continue;
                    const V2d u = d * (1 / l);
                    const double m = dot(c.c - p0, u), h2 = 90.0 * 90.0 - dot(c.c - (p0 + u * m), c.c - (p0 + u * m));
                    if (h2 <= 0) continue;
                    const double s0 = (std::max)(0.0, m - std::sqrt(h2)), s1 = (std::min)(l, m + std::sqrt(h2));
                    if (s1 <= s0) continue;
                    if (s0 > 0 && w.x.size() >= 2) out.push_back(w), w.x.clear(), w.y.clear(); // (it had left and comes back)
                    if (w.x.empty()) add(p0 + u * s0);
                    add(p0 + u * s1);
                }
                if (w.x.size() >= 2) out.push_back(std::move(w));
                // ...and through the crossing it ends at, where that one is next to this: its lanes went under this one's kerb
                // (Elephant and Castle, 26 cm)
                for (const bool b : {false, true}) {
                    const int other = b ? e.b : e.a;
                    const double cut = b ? e.cut_b : e.cut_a;
                    if (!inside || own || other < 0 || other == ci || cut < 1 || e.pts.size() < 2 || len(net.clusters[static_cast<std::size_t>(other)].c - c.c) > 60) continue;
                    editor::JunctionWay q;
                    q.half = static_cast<float>(e.cls.road_half()), q.oneway = e.oneway;
                    const std::size_t n = e.pts.size();
                    const auto at = [&](std::size_t k) { return e.pts[b ? n - 1 - k : k]; };
                    const auto add = [&](V2d p) { q.x.push_back(static_cast<float>(p.x - c.c.x)), q.y.push_back(static_cast<float>(p.y - c.c.y)); };
                    add(at(0));
                    double left = cut + 0.5;
                    for (std::size_t k = 1; k < n && left > 0; ++k) {
                        const V2d d = at(k) - at(k - 1);
                        const double l = len(d);
                        if (l < 1e-6) continue;
                        add(at(k - 1) + d * ((std::min)(l, left) / l));
                        left -= l;
                    }
                    if (q.x.size() >= 2) out.push_back(std::move(q));
                }
            }
        }
    return out;
}

// Cars stay out of a Metrobus and of the bus lanes at a kerb: the ways of a crossing that come from one or lead into
// one get the [rule] its street's lane has.
void Gen::close_bus_ways(int ci, map::MapObjectInst& o) const {
    std::map<std::int32_t, std::vector<int>> bus; // a street's end -> its paths
    for (const int ei : net.clusters[static_cast<std::size_t>(ci)].edges) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.pieces.empty()) continue;
        const auto b = bus_paths(e.cls, left_hand);
        bus[e.pieces.front().id] = b;
        bus[e.pieces.back().id] = b;
    }
    auto of = [&](std::int32_t id, int sli) {
        const auto i = bus.find(id);
        return i == bus.end() || sli < 0 || sli >= static_cast<int>(i->second.size()) ? 0 : i->second[static_cast<std::size_t>(sli)];
    };
    const auto& hops = made[static_cast<std::size_t>(ci)].hops;
    std::map<int, bool> shut; // (a street drawn over another: shut only if it is so for both)
    std::map<std::pair<std::int32_t, int>, bool> way_on; // a car lane coming in: does it still lead anywhere?
    for (const auto& h : hops) {
        const int f = of(h.from_spline, h.from_sli), t = of(h.to_spline, h.to_sli);
        const auto [i, isnew] = shut.try_emplace(h.index, f || t);
        if (!isnew) i->second = i->second && (f || t);
        if (!f) way_on[{h.from_spline, h.from_sli}] |= !t;
    }
    for (const auto& h : hops)
        if (!of(h.from_spline, h.from_sli) && of(h.to_spline, h.to_sli) == 1 && !way_on[{h.from_spline, h.from_sli}]) shut[h.index] = false;
    for (const auto& [i, s] : shut)
        if (s) o.path_rules.push_back({i, false, "trafficdensity", 0.f, 0});
}

// The ways through a crossing, as its result has them.
void Gen::read_hops(int ci, const editor::JunctionResult& r, V2d& at) {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    Made& m = made[static_cast<std::size_t>(ci)];
    m.hops.clear();
    at = {c.c.x + r.cx, c.c.y + r.cy};
    for (std::size_t i = 0; i < r.paths.size(); ++i) {
        const auto& q = r.paths[i];
        if (q.typ != 0) continue;
        Hop h;
        // (parallel streets - an avenue's two halves, its bus lanes - count as one road there: each lane's own spline)
        h.from_spline = q.src_from_spline ? q.src_from_spline : q.from_spline;
        h.to_spline = q.src_to_spline ? q.src_to_spline : q.to_spline;
        h.from_sli = q.src_from_spline ? q.src_from_sli : q.from_sli;
        h.to_sli = q.src_to_spline ? q.src_to_sli : q.to_sli;
        h.first = q.first;
        h.len = q.length;
        h.index = static_cast<int>(i);
        h.a = {q.x, q.y};
        const V2d d = dir_of_heading(q.heading_deg);
        h.b = h.a + d * q.length;
        if (q.radius != 0.f) {
            const V2d o = h.a + right_of(d) * q.radius, u = h.a - o;
            const double a = -q.length / q.radius, ca = std::cos(a), sa = std::sin(a);
            h.b = o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
        }
        m.hops.push_back(h);
    }
    // a street drawn over another one (bus lanes mapped a metre from the avenue's): its lanes were taken as the same,
    // so what holds for the one it lies on holds for it
    for (const auto& a : r.arms)
        for (const auto id : a.member_ids) {
            if (std::any_of(a.lanes.begin(), a.lanes.end(), [&](const auto& l) { return l.typ == 0 && l.spline_id == id; })) continue;
            const RoadClass* cl = nullptr;
            for (const int ei : c.edges) {
                const auto& e = net.edges[static_cast<std::size_t>(ei)];
                if (!e.pieces.empty() && (e.pieces.front().id == id || e.pieces.back().id == id)) cl = &e.cls;
            }
            if (!cl) continue;
            std::vector<int> own;
            const auto ln = lanes_of(*cl, left_hand);
            for (std::size_t q = 0; q < ln.size(); ++q)
                if (ln[q].typ == 0) own.push_back(static_cast<int>(q));
            std::map<std::pair<std::int32_t, int>, int> as; // the lanes of the road under it -> its own
            for (const auto& l : a.lanes)
                if (l.typ == 0 && !own.empty()) {
                    const auto n = as.size();
                    as[{l.spline_id, l.src_sli >= 0 ? l.src_sli : l.sli}] = own[(std::min)(n, own.size() - 1)];
                }
            const std::size_t nh = m.hops.size();
            std::vector<Hop> more;
            for (std::size_t i = 0; i < nh; ++i) {
                Hop h = m.hops[i];
                const auto f = as.find({h.from_spline, h.from_sli}), g = as.find({h.to_spline, h.to_sli});
                if (f == as.end() && g == as.end()) continue;
                if (f != as.end()) h.from_spline = id, h.from_sli = f->second;
                if (g != as.end()) h.to_spline = id, h.to_sli = g->second;
                more.push_back(h);
            }
            m.hops.insert(m.hops.end(), more.begin(), more.end());
        }
}

// Makes a crossing: its result, and where its middle lies.
bool Gen::build_crossing(int ci, editor::JunctionResult& r, V2d& at, bool* fitted) {
    auto& c = net.clusters[static_cast<std::size_t>(ci)];
    if ((c.edges.size() < 2 && !c.round) || c.joint) return false;
    const std::vector<map::SplineInst> arms = arms_of(ci);
    int rank = 0;
    for (const int ei : c.edges) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (!e.pieces.empty()) rank = (std::max)(rank, e.cls.rank);
    }
    if (arms.size() < (c.round ? 1u : 2u)) return false;
    editor::JunctionParams p;
    p.drive_side = left_hand ? 1 : 0;
    {   // paved as most of its streets are
        int n[4] = {}, all = 0;
        for (const int ei : c.edges)
            if (const auto& e = net.edges[static_cast<std::size_t>(ei)]; !e.pieces.empty() && !e.cls.bus_lane) ++n[(std::clamp)(e.cls.surf, 0, 3)], ++all;
        const int surf = n[1] * 2 > all ? 1 : n[2] * 2 > all ? 2 : n[3] * 2 > all ? 3 : 0;
        const auto [tone, walk] = cross_look(ci);
        p.tex_road = lib_dir / "texture" / street_tile(surf, tone);
        p.tex_road_m = 6.f;
        p.tex_side = lib_dir / "texture" / side_tile(walk);
    }
    p.tex_kerb = lib_dir / "texture" / "f4_cordon.bmp";
    p.corner_radius = rank >= 2 ? 7.f : 5.f;
    if (const auto it = c.nodes.empty() ? corner_r.end() : corner_r.find(*std::min_element(c.nodes.begin(), c.nodes.end())); it != corner_r.end()) p.corner_radius = it->second; // (open_mouths)
    p.pedestrians = true;
    // (two neighbourhood streets that cross have no islands, however round their corners)
    if (rank < 2 && arms.size() <= 4) p.refuges = p.turn_islands = false;
    // where motorways or bus lanes split there is no corner to walk round: a sidewalk there ran across the lanes
    int walks = 0;
    for (const int ei : c.edges) walks += net.edges[static_cast<std::size_t>(ei)].cls.side_dm() >= 10 ? 1 : 0;
    p.sidewalks = rank < 3 && walks >= 2;
    if (c.mid) p.refuges = p.turn_islands = false;
    if (c.mid && rank < 3 && walks >= 1) p.sidewalks = true;
    p.crossings = p.sidewalks && (arms.size() >= 3 || c.mid == 1); // (also where a bus lane or a street with no sidewalk of its own comes in)
    // zebras where there are some: on the roads the map has none on, none
    if (p.crossings)
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty() || zebra_on(ci, ei)) continue;
            for (const bool b : {false, true})
                if ((b ? e.b : e.a) == ci) {
                    editor::JunctionArmOpt o{};
                    o.spline_id = b ? e.pieces.back().id : e.pieces.front().id;
                    o.zebra_dep = -1.f;
                    p.arm_opts.push_back(o);
                }
        }
    if (c.mid == 1 && p.crossings) { // (its one zebra, in the middle of it, over a street that comes in)
        p.arm_opts.clear();
        bool has = false;
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty()) continue;
            const bool b = e.b == ci;
            editor::JunctionArmOpt o{};
            o.spline_id = b ? e.pieces.back().id : e.pieces.front().id;
            const bool here = !has && (b ? e.cls.fwd : e.cls.back) > 0;
            o.zebra_dep = here ? static_cast<float>((std::max)(2.5, b ? e.cut_b : e.cut_a)) : -1.f;
            has |= here;
            p.arm_opts.push_back(o);
        }
    }
    p.centre_yellow = pal.yellow_centre;
    if (pal.style) p.bike_red = pal.style->paint.bike_red;
    p.yellow_box = yellow_box(ci);
    p.british = british, p.hong_kong = hong_kong;
    if (british && rank >= 1 && rank < 3) p.edge_lines = p.edge_yellow = true; // (the busier streets' yellow lines go on round the corners)
    if (p.crossings && !c.signals) { // (a table under its zebras, where the map has a hump there)
        load_notes();
        for (const auto& z : road_notes) {
            if (z.what != 2 || p.raised_crossings || len(z.p - c.c) > 70) continue;
            bool at = len(z.p - c.c) < 14;
            for (std::size_t k = 0; k < c.edges.size() && !at; ++k) { // (a wide one's mouths are far from its middle)
                const auto& e = net.edges[static_cast<std::size_t>(c.edges[k])];
                const bool b = e.b == ci && e.a != ci;
                const double reach = (b ? e.cut_b : e.cut_a) + 18; // (the street as mapped, up to the middle: zebra_on's way)
                double s = 0;
                for (std::size_t j = 1; j < e.pts.size() && s < reach && !at; ++j) {
                    const V2d p0 = b ? e.pts[e.pts.size() - j] : e.pts[j - 1], p1 = b ? e.pts[e.pts.size() - 1 - j] : e.pts[j];
                    double t = 0;
                    const double l = len(p1 - p0), d = seg_dist(z.p, p0, p1, &t);
                    at = d < 4.0 && s + t * l < reach;
                    s += l;
                }
            }
            p.raised_crossings = at;
            if (at) log::info("routegen crossing " + std::to_string(ci) + ": raised zebras");
        }
    }
    // Without lights a line across the lanes stands where somebody mapped a stop or a give way, or where a lesser street
    // comes to a bigger one: the bigger one has none, nor have like streets that meet, nor a dirt road.
    if (!british && !pal.yellow_centre && !c.signals && !c.round && arms.size() >= 3) {
        load_notes();
        int top = 0;
        for (const int ei : c.edges)
            if (const auto& e = net.edges[static_cast<std::size_t>(ei)]; !e.pieces.empty()) top = (std::max)(top, e.cls.rank);
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty()) continue;
            const bool told = std::any_of(road_notes.begin(), road_notes.end(), [&](const RoadNote& z) {
                if (z.what > 1 || len(z.p - c.c) > 30) return false;
                for (std::size_t j = 1; j < e.pts.size(); ++j)
                    if (seg_dist(z.p, e.pts[j - 1], e.pts[j]) < 2.0) return true;
                return false;
            });
            if (told || (e.cls.rank < top && e.cls.surf != 3 && e.highway != "service")) continue;
            for (const bool b : {false, true}) {
                if ((b ? e.b : e.a) != ci) continue;
                const auto id = b ? e.pieces.back().id : e.pieces.front().id;
                auto it = std::find_if(p.arm_opts.begin(), p.arm_opts.end(), [&](const auto& o) { return o.spline_id == id; });
                if (it == p.arm_opts.end()) p.arm_opts.push_back({}), it = p.arm_opts.end() - 1, it->spline_id = id;
                it->stop_dep = -1.f;
            }
        }
    }
    if (british) { // the two streets of the highest kind go on, the others give way
        int top = -1;
        std::vector<std::int32_t> ids;
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty()) continue;
            if (e.cls.rank > top) top = e.cls.rank, ids.clear();
            if (e.cls.rank < top) continue;
            if (e.a == ci) ids.push_back(e.pieces.front().id);
            if (e.b == ci) ids.push_back(e.pieces.back().id);
        }
        if (ids.size() == 2 && arms.size() > 2) p.through = std::move(ids);
    }
    if (c.round) {
        p.kind = 1;
        p.ring_width = static_cast<float>(c.ring_w);
        p.ring_radius = static_cast<float>(c.ring_r + c.ring_w * 0.5);
        p.ring_lanes = (std::clamp)(c.ring_lanes, 1, 3);
        p.ring_at = true;
        p.dome = c.mini;
        p.splitters = !c.mini;
    }
    if (c.signals && opt.signals) {
        p.signals.enabled = true;
        p.signals.poles = true;
        p.signals.far_side = far_lights;
        p.signals.clear_poles = true;
        p.signals.min_green = 15.f;
        if (british) p.signals.yellow = 3.f, p.signals.red_yellow = 2.f; // (TSRGD 2016, schedule 14)
        p.signals.by_axis = true;
        if (static_cast<std::size_t>(ci) < axes.size())
            for (const auto& a : axes[static_cast<std::size_t>(ci)]) p.signals.axes.push_back({static_cast<float>(a.d.x), static_cast<float>(a.d.y), static_cast<float>(a.share), static_cast<float>(a.least)});
        p.signals.turn_arrows = false; // (turning across waits for a gap: two stages leave each street a long green)
        p.signals.bus_own = true; // (the metrobus: its own light, and who turns over it waits for the buses to stop)
        ask_signals(signals_here(), p.signals); // (where their posts stand, and how long the changes last there)
        if (c.mid == 3 && len(c.mid_to) > 0.5) // (who comes the other way has none, nor a line to stop at)
            for (const int ei : c.edges) {
                const auto& e = net.edges[static_cast<std::size_t>(ei)];
                if (e.pieces.empty() || e.pts.size() < 2) continue;
                const bool b = e.b == ci;
                const V2d in = b ? e.pts.back() - e.pts[e.pts.size() - 2] : e.pts[0] - e.pts[1];
                if (dot(in, c.mid_to) > 0) continue;
                const auto id = b ? e.pieces.back().id : e.pieces.front().id;
                p.signals.unlit.push_back(id);
                editor::JunctionArmOpt o{};
                o.spline_id = id, o.stop_dep = -1.f;
                p.arm_opts.push_back(o);
            }
    }
    int off_max = -1;
    CrossCase kc; // (tests)
    ground_of(net, ci, inner[static_cast<std::size_t>(ci)], turns, p);
    p.beside = streets_beside(ci, false, true);
    p.ways_first = c.nodes.size() > 1 || arms.size() > 2;
    // the islands somebody drew are the ones there are: none of the tool's own then
    if (!c.round)
        if (p.real_islands = mapped_islands(ci); !p.real_islands.empty()) p.refuges = p.turn_islands = false;
    std::vector<std::pair<TileKey, Photo>> close; // the photos round here
    if (opt.aerials)
        for (const V2d o : {V2d{0, 0}, V2d{-60, -60}, V2d{60, -60}, V2d{-60, 60}, V2d{60, 60}}) {
            TileKey k;
            fr.tile_of(c.c + o, k.first, k.second);
            if (std::none_of(close.begin(), close.end(), [&](const auto& q) { return q.first == k; }))
                if (auto im = close_photo(k); im && im->ok()) close.push_back({k, std::move(im)});
        }
    const SeenAt seen = [this, &close, mid = c.c](V2d q) {
        q = q + mid;
        TileKey k;
        double lx = 0, ly = 0;
        fr.tile_of(q, k.first, k.second, &lx, &ly);
        for (const auto& [tk, im] : close) {
            if (tk != k) continue;
            const double size = fr.tile_span();
            return im->at(static_cast<int>(lx / size * im->w), static_cast<int>((1.0 - ly / size) * im->h));
        }
        return color(q, 0);
    };
    if (opt.aerials && has_aerial(c.c)) {
        if (!case_dir.empty())
            for (int y = 0; y < kCasePx; ++y) // 120 m, north up
                for (int x = 0; x < kCasePx; ++x) {
                    const double m = 120.0 / kCasePx, h = (kCasePx - 1) * 0.5;
                    const Rgb k = seen({(x - h) * m, (h - y) * m});
                    for (const float v : {k.b, k.g, k.r}) kc.bgr.push_back(static_cast<unsigned char>(v));
                }
        p.green_at = grass_on(seen, p.ways);
    }
    // (two streets, one of them one-way but for the buses: their lane against it had no way in, and every car and bus that
    // came along the other stopped there)
    const bool against = arms.size() == 2 && std::any_of(c.edges.begin(), c.edges.end(), [&](int ei) { return !tag(net.edges[static_cast<std::size_t>(ei)].tags, "feditor:contra").empty(); });
    if (p.kind == 0 && (arms.size() >= 3 || against)) {
        auto pl = plan_of(ci, arms, p);
        if (pl.ok) p.corner_radius = pl.radius;
        if (pl.ok && opt.aerials) {
            if (opt.aerial_crossings && has_aerial(c.c)) p.corner_radii
 = read_aerial_cross(pl.arms, seen, p.corner_radius).radii;
            const auto fit = std::count_if(p.corner_radii.begin(), p.corner_radii.end(), [](float x) { return x > 0; });
            n_corner += static_cast<int>(p.corner_radii.size());
            n_seen += static_cast<int>(fit);
            if (fit == 0) p.corner_radii.clear();
            off_max = pl.off;
        }
        p.lane_rules = std::move(pl.rules);
        p.link_picks = std::move(pl.picks);
        n_cut += pl.cut;
        n_added += pl.added;
        n_lost += pl.lost;
    }
    if (arms.size() == 2 && c.nodes.size() == 1 && !c.mid) ++n_taper;
    p.quiet = true;
    r = editor::build_junction(arms, opt.omsi_root, p);
    if (!case_dir.empty() || cross_only) {
        kc.id = ci;
        kc.p = p;
        kc.arms = arms;
        kc.near_ = streets_beside(ci, false, true);
        kc.own = streets_beside(ci, true);
        std::string names;
        for (const int ei : c.edges)
            if (const auto& nm = net.edges[static_cast<std::size_t>(ei)].name; !nm.empty() && names.find(nm) == std::string::npos) names += (names.empty() ? "" : " / ") + nm;
        const auto f = flaws_of(r, p, kc.near_);
        double la = 0, lo = 0;
        fr.to_latlon(c.c, la, lo);
        char b[200];
        std::snprintf(b, sizeof(b), "%zu nodes %zu streets kind %d at %.0f,%.0f %.6f,%.6f | ", c.nodes.size(), arms.size(), p.kind, c.c.x, c.c.y, la, lo);
        kc.note = b + names;
        log::info("cross " + std::to_string(ci) + " " + f.text() + " | " + kc.note);
        if (!case_dir.empty()) save_case(case_dir, kc);
    }
    if (p.kind == 1) { // (a ring that leaves a road out, or runs over a kerb: as its streets are mapped, if that is any better)
        ++n_round;
        if (ring_as_streets(arms, opt.omsi_root, p, r, p.beside)) log::info("routegen roundabout " + std::to_string(ci) + ": made as its streets");
    }
    if (!p.corner_radii.empty() && off_max >= 0 && (!r.error.empty() || r.off_road_paths > off_max)) {
        // (seen too tight for the lanes it has here)
        p.corner_radii.clear();
        r = editor::build_junction(arms, opt.omsi_root, p);
    }
    bare_walks(arms, opt.omsi_root, p, r, p.beside);
    if (const bool own = fit_photo(ci, arms, p, r, seen); fitted) *fitted = own;
    if (r.error.empty() && r.off_road_paths > 0 && p.kind == 0) {
        ++n_off;
        log::info("routegen crossing " + std::to_string(ci) + ": " + std::to_string(r.off_road_paths) + " lanes over a kerb, " + std::to_string(c.nodes.size()) +
                      " nodes, " + std::to_string(arms.size()) + " streets at " + std::to_string(static_cast<int>(c.c.x)) + "," + std::to_string(static_cast<int>(c.c.y)));
    }
    if (!r.kerb_jogs.empty())
        log::info("routegen crossing " + std::to_string(ci) + ": kerb to and fro at " + std::to_string(r.kerb_jogs.size()) + " places, first " + std::to_string(r.kerb_jogs[0][0]) + "," + std::to_string(r.kerb_jogs[0][1]) + " by " + std::to_string(r.kerb_jogs[0][2]) + " m");
    if (!r.error.empty()) {
        log::warn("routegen crossing " + std::to_string(ci) + ": " + r.error);
        ++bad_crossings;
        return false;
    }
    Made& m = made[static_cast<std::size_t>(ci)];
    auto read_ways = [&](const editor::JunctionResult& q) { read_hops(ci, q, at); };
    read_ways(r);
    // a line that finds no way through (from an avenue into its bus lanes, a turn the lanes do not make by themselves):
    // once more with the bus lanes as any lane, then with those very lanes joined
    if (auto miss = missing_ways(ci); !miss.empty() && p.kind == 0) {
        auto keep = std::move(r);
        auto arms2 = arms;
        for (auto& a : arms2) a.path_rules.clear();
        std::size_t best = miss.size();
        for (int round = 0; round < 2 && best; ++round) {
            auto r2 = editor::build_junction(arms2, opt.omsi_root, p);
            if (!r2.error.empty()) {
                log::info("routegen crossing " + std::to_string(ci) + " again: " + r2.error);
                break;
            }
            read_ways(r2);
            miss = missing_ways(ci);
            for (const auto& [from, to] : miss)
                for (const auto& A : r2.arms)
                    for (const auto& la : A.lanes) {
                        if (la.typ != 0 || !la.in || la.spline_id != from) continue;
                        for (const auto& B : r2.arms) {
                            editor::JunctionLinkPick pk{A.spline_id, la.sli, B.spline_id, {}};
                            for (const auto& lb : B.lanes)
                                if (lb.typ == 0 && lb.out && lb.spline_id == to) pk.to_sli.push_back(lb.sli);
                            if (pk.to_sli.empty() || &A == &B) continue;
                            const auto had = std::find_if(p.link_picks.begin(), p.link_picks.end(), [&](const auto& q) {
                                return q.from_spline == pk.from_spline && q.from_sli == pk.from_sli && q.to_spline == pk.to_spline;
                            });
                            if (had == p.link_picks.end()) p.link_picks.push_back(std::move(pk));
                            else had->to_sli.insert(had->to_sli.end(), pk.to_sli.begin(), pk.to_sli.end());
                        }
                    }
            if (miss.size() < best) best = miss.size(), keep = std::move(r2);
        }
        r = std::move(keep);
        read_ways(r);
        // still none: the way to the lane beside it on the same road (the bus changes lanes at the end of the crossing)
        for (const auto& [from, to] : missing_ways(ci)) {
            const editor::JunctionArmInfo* B = nullptr;
            int own = -1;
            for (const auto& a : r.arms)
                for (const auto& l : a.lanes)
                    if (l.typ == 0 && l.out && l.spline_id == to && !B) B = &a, own = l.src_sli >= 0 ? l.src_sli : l.sli;
            if (!B) continue;
            std::set<std::int32_t> road;
            for (const auto& l : B->lanes) road.insert(l.spline_id);
            std::vector<Hop> more;
            std::int32_t via = 0;
            int via_sli = -1;
            for (const auto& h : m.hops) {
                if (h.from_spline != from || !road.count(h.to_spline)) continue;
                if (!via) via = h.to_spline, via_sli = h.to_sli;
                if (h.to_spline != via || h.to_sli != via_sli) continue;
                more.push_back(h);
                more.back().to_spline = to;
                more.back().to_sli = own;
            }
            m.hops.insert(m.hops.end(), more.begin(), more.end());
        }
        // a street the crossing took as one with its neighbour (their ends a few metres apart): the neighbour's way
        auto end_of = [&](std::int32_t id, V2d& p, V2d& d) { // where it leaves the crossing, looking out
            for (const int ei : c.edges) {
                const auto& e = net.edges[static_cast<std::size_t>(ei)];
                if (e.pieces.empty()) continue;
                const bool at_a = e.a == ci && e.pieces.front().id == id;
                if (!at_a && !(e.b == ci && e.pieces.back().id == id)) continue;
                const Spot s = spot(e, at_a ? 0.0 : e.length);
                p = s.p;
                d = at_a ? s.d : s.d * -1.0;
                return true;
            }
            return false;
        };
        for (const auto& [from, to] : missing_ways(ci)) {
            auto alike = [&](std::int32_t a, std::int32_t b) {
                if (a == b) return true;
                V2d pa, da, pb, db;
                return end_of(a, pa, da) && end_of(b, pb, db) && std::fabs(cross(db, pa - pb)) < 9.0 &&
                       std::fabs(dot(db, pa - pb)) < 40.0 && dot(da, db) > 0.85;
            };
            const Hop* base = nullptr;
            for (const auto& h : m.hops)
                if (h.first && alike(h.from_spline, from) && alike(h.to_spline, to) &&
                    (!base || (h.from_spline == from) + (h.to_spline == to) > (base->from_spline == from) + (base->to_spline == to))) base = &h;
            if (!base) continue;
            auto lane0 = [&](std::int32_t id) {
                for (const int ei : c.edges) {
                    const auto& e = net.edges[static_cast<std::size_t>(ei)];
                    if (e.pieces.empty() || (e.pieces.front().id != id && e.pieces.back().id != id)) continue;
                    const auto ln = lanes_of(e.cls, left_hand);
                    for (std::size_t q = 0; q < ln.size(); ++q)
                        if (ln[q].typ == 0) return static_cast<int>(q);
                }
                return -1;
            };
            const Hop b0 = *base;
            std::vector<Hop> more;
            for (const auto& h : m.hops) {
                if (h.from_spline != b0.from_spline || h.to_spline != b0.to_spline || h.from_sli != b0.from_sli || h.to_sli != b0.to_sli) continue;
                more.push_back(h);
                if (h.from_spline != from) more.back().from_spline = from, more.back().from_sli = lane0(from);
                if (h.to_spline != to) more.back().to_spline = to, more.back().to_sli = lane0(to);
            }
            m.hops.insert(m.hops.end(), more.begin(), more.end());
        }
        for (const auto& [from, to] : missing_ways(ci)) {
            std::string s = "routegen crossing " + std::to_string(ci) + ": no way " + std::to_string(from) + " -> " + std::to_string(to) + ":";
            for (const auto& a : r.arms) {
                s += " [" + a.sli_name + " " + std::to_string(static_cast<int>(heading_of({a.dir_x, a.dir_y}))) + " @" + std::to_string(static_cast<int>(a.mouth_x)) + "," + std::to_string(static_cast<int>(a.mouth_y));
                for (const auto& l : a.lanes)
                    if (l.typ == 0) s += " " + std::to_string(l.spline_id) + "." + std::to_string(l.sli) + (l.in ? "i" : "") + (l.out ? "o" : "") + (l.closed ? "x" : "");
                s += " ->";
                for (const auto& k : a.links) s += " " + std::to_string(k.from_sli) + ">" + std::to_string(k.to_arm) + "." + std::to_string(k.to_sli);
                s += "]";
            }
            for (const int ei : c.edges) {
                const auto& e = net.edges[static_cast<std::size_t>(ei)];
                s += " {" + std::to_string(e.a) + "-" + std::to_string(e.b) + " " + e.name + " l" + std::to_string(static_cast<int>(e.length)) + " cut " + std::to_string(static_cast<int>(e.cut_a)) + "," + std::to_string(static_cast<int>(e.cut_b)) +
                     (e.oneway ? " one" : "") + " y" + std::to_string(e.layer) + (e.pieces.empty() ? " none" : " " + std::to_string(e.pieces.front().id) + ".." + std::to_string(e.pieces.back().id)) + "}";
            }
            log::warn(s);
        }
    }
    // up in the air: an underside, sides, and a parapet wherever no street arrives
    const bool hung = is_hung(c);
    if (hung) {
        r.outer.clear(); // (no ground for its paving to slope into)
        const float deep = 0.9f;
        auto& mv = r.mesh.vertices;
        auto& mt = r.mesh.triangles;
        int conc = static_cast<int>(r.materials.size());
        editor::JunctionMaterial jm;
        jm.file = lib_dir / "texture" / "f4_hormigon.bmp";
        r.materials.push_back(jm);
        std::map<std::pair<std::array<int, 2>, std::array<int, 2>>, std::pair<std::uint32_t, std::uint32_t>> rim;
        auto key = [&](std::uint32_t i) { return std::array<int, 2>{static_cast<int>(std::lround(mv[i].position[0] * 50.f)), static_cast<int>(std::lround(mv[i].position[1] * 50.f))}; };
        std::vector<std::array<V2d, 3>> paved;
        const std::size_t nt = mt.size();
        for (std::size_t i = 0; i < nt; ++i) {
            const auto q = mt[i];
            if (!r.materials[q.material].generated.empty()) continue;
            const std::uint32_t id[3] = {q.i0, q.i1, q.i2};
            const auto &A = mv[id[0]].position, &B = mv[id[1]].position, &D = mv[id[2]].position;
            if ((B[0] - A[0]) * (D[1] - A[1]) - (B[1] - A[1]) * (D[0] - A[0]) < 1e-4f) continue; // (kerbs stand upright)
            paved.push_back({V2d{A[0], A[1]}, V2d{B[0], B[1]}, V2d{D[0], D[1]}});
            for (int k = 0; k < 3; ++k) {
                const auto a = key(id[k]), b = key(id[(k + 1) % 3]);
                if (a == b) continue;
                if (const auto it = rim.find({b, a}); it != rim.end()) rim.erase(it);
                else rim[{a, b}] = {id[k], id[(k + 1) % 3]};
            }
            if (hung) {
                std::uint32_t nv[3];
                for (int k = 0; k < 3; ++k) {
                    auto v = mv[id[k]];
                    v.position[2] -= deep;
                    v.normal[0] = v.normal[1] = 0.f;
                    v.normal[2] = -1.f;
                    v.uv[0] = v.position[0] * 0.25f;
                    v.uv[1] = v.position[1] * 0.25f;
                    nv[k] = static_cast<std::uint32_t>(mv.size());
                    mv.push_back(v);
                }
                mt.push_back({nv[0], nv[2], nv[1], static_cast<std::uint16_t>(conc)});
            }
        }
        auto quad = [&](const float* a, const float* b, float lo, float hi, bool turn) {
            const float dx = b[0] - a[0], dy = b[1] - a[1], l = std::sqrt(dx * dx + dy * dy), s = turn ? -1.f : 1.f;
            const std::uint32_t at0 = static_cast<std::uint32_t>(mv.size());
            for (int k = 0; k < 4; ++k) {
                o3d::Vertex v{};
                const float* q = k == 0 || k == 3 ? a : b;
                v.position[0] = q[0];
                v.position[1] = q[1];
                v.position[2] = q[2] + (k < 2 ? lo : hi);
                v.normal[0] = s * dy / l;
                v.normal[1] = -s * dx / l;
                v.uv[0] = (q == a ? 0.f : l) * 0.25f;
                v.uv[1] = v.position[2] * -0.25f;
                mv.push_back(v);
            }
            const auto m = static_cast<std::uint16_t>(conc);
            if (turn) mt.push_back({at0, at0 + 2, at0 + 1, m}), mt.push_back({at0, at0 + 3, at0 + 2, m});
            else mt.push_back({at0, at0 + 1, at0 + 2, m}), mt.push_back({at0, at0 + 2, at0 + 3, m});
        };
        for (const auto& [k, id] : rim) {
            float a[3], b[3];
            for (int q = 0; q < 3; ++q) a[q] = mv[id.first].position[q], b[q] = mv[id.second].position[q];
            if (std::hypot(b[0] - a[0], b[1] - a[1]) < 0.03f || hung::paved_beyond(paved, {a[0], a[1]}, {b[0], b[1]})) continue;
            const V2d mid{at.x + (a[0] + b[0]) * 0.5, at.y + (a[1] + b[1]) * 0.5};
            bool mouth = false;
            for (const int ei : c.edges) {
                const auto& e = net.edges[static_cast<std::size_t>(ei)];
                if (e.pieces.empty()) continue;
                for (const double q : {0.0, e.length}) {
                    const Spot s = spot(e, q);
                    mouth |= std::fabs(dot(mid - s.p, s.d)) < 0.5 && std::fabs(cross(s.d, mid - s.p)) < e.cls.half() + 0.4;
                }
            }
            if (!mouth) { // (nor across another street's lanes, one beside it on the same bridge)
                const V2d A{at.x + a[0], at.y + a[1]}, B{at.x + b[0], at.y + b[1]};
                const double z = r.cz + (a[2] + b[2]) * 0.5;
                const auto k0 = cell(mid);
                for (int i = -1; i <= 1 && !mouth; ++i)
                    for (int j = -1; j <= 1 && !mouth; ++j)
                        if (const auto it = rs_grid.find({k0.first + i, k0.second + j}); it != rs_grid.end())
                            for (const int q : it->second) {
                                const Rs& o = rs[static_cast<std::size_t>(q)];
                                if (o.edge < 0 || o.z < z - 1.2 || o.z > z + 0.9) continue;
                                const bool mine_ = std::find(c.edges.begin(), c.edges.end(), o.edge) != c.edges.end();
                                if (hung::in_lane(A, B, o.p, o.d, mine_ ? o.road - 0.1 : o.road + 0.5)) {
                                    mouth = true;
                                    break;
                                }
                            }
            }
            quad(a, b, -deep, mouth ? 0.f : 0.95f, false);
            if (!mouth) quad(a, b, 0.f, 0.95f, true);
        }
    }
    // a tile's row may be a hair wider than the plane
    TileKey row;
    fr.tile_of(c.c, row.first, row.second);
    const float k = static_cast<float>(fr.scale(row.second));
    for (auto& v : r.mesh.vertices) v.position[0] *= k, v.position[1] *= k;
    for (auto& q : r.paths) q.x *= k, q.y *= k, q.length *= k, q.radius *= k;
    return true;
}

void Gen::add_crossing(map::MapTileData& t, int ci) {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    Made& m = made[static_cast<std::size_t>(ci)];
    const auto write = [&](const editor::JunctionResult& r, int id) {
        std::string err;
        const auto sco = editor::write_junction_sco(r, sco_dir / "cruces", "cruce_" + std::to_string(id), opt.omsi_root, err); // (one folder: a copy of the textures each took 1.6 MB)
        if (sco.empty()) ++bad_crossings;
        return sco;
    };
    editor::JunctionResult r;
    V2d at{};
    fs::path sco;
    double turn = 0;
    bool own = false; // made for itself already: the photo shows it
    // one like it has been made, or is: that one's object
    if (const Share* s = static_cast<std::size_t>(ci) < share.size() ? &share[static_cast<std::size_t>(ci)] : nullptr; s && s->group >= 0) {
        auto& g = groups[static_cast<std::size_t>(s->group)];
        std::call_once(g.once, [&] {
            g.ok = build_crossing(g.lead, g.r, g.at);
            if (g.ok) g.sco = write(g.r, g.lead);
            g.ok = g.ok && !g.sco.empty();
            g.r.mesh = {};
        });
        if (g.lead == ci) {
            if (!g.ok) return;
            r = g.r, at = g.at, sco = g.sco;
        } else if (g.ok) {
            own = photo_crossing(ci) && build_crossing(ci, r, at, &own) && own;
            if (!own) {
                r = as_member(g, *s);
                read_hops(ci, r, at);
                if (missing_ways(ci).empty()) sco = g.sco, turn = -s->rot * 180.0 / kPi, ++n_reused;
            }
        }
    }
    if (sco.empty()) {
        if (!own && !build_crossing(ci, r, at)) return;
        if (cross_only) {
            job.edit([&](Snapshot& s) { ++s.crossings; });
            return;
        }
        sco = write(r, ci);
        if (sco.empty()) return;
    }
    m.tile = {t.grid_x, t.grid_y};
    m.object = put(t, sco, at, r.cz, turn, {}, 0, true);
    for (const auto& is : r.islands) {
        if (!is.raised || is.x.size() < 3) continue;
        m.islands.emplace_back();
        for (std::size_t i = 0; i < is.x.size(); ++i) m.islands.back().push_back(c.c + V2d{is.x[i], is.y[i]});
    }
    close_bus_ways(ci, t.objects.back());
    for (const auto& l : r.looks) put_look(t, c.c + V2d{l.x, l.y}, l.z, l.heading_deg, l.slope, l.right);
    // the lights: as the country's are; else a head on a small mast behind it, as the crossing tool puts them
    const bool own_lights = add_lights(t, ci, r, m.object);
    const auto vz = opt.omsi_root / "Sceneryobjects" / "Verkehrszeichen_MC";
    const fs::path heads[3] = {vz / "Ampel_Kfz_1.sco", vz / "Ampel_VacArrow.sco", vz / "Ampel_Mensch_1.sco"};
    const fs::path mast = vz / "Mast_Ampel_klein_1.sco", over = vz / "Ampel_Kfz_Oh_1.sco";
    const fs::path beam = opt.omsi_root / "Sceneryobjects" / "Streetobjects_RUE" / "gibbet_beam.sco";
    std::error_code ec;
    const bool have_beam = fs::exists(beam, ec) && fs::exists(over, ec);
    std::vector<LightHead> lit_;
    for (const auto& q : r.signals.poles) // (a head with an arrow over it is never the same as another)
        lit_.push_back({{c.c.x + q.x, c.c.y + q.y}, q.heading_deg, q.head_h, q.over_light >= 0 ? -1 - q.light : q.light, q.kind == 3 || below_deck({c.c.x + q.x, c.c.y + q.y}, q.z) ? -2 : q.host, q.beam != 0 && have_beam});
    const auto stands = share_posts(lit_);
    if (r.signals.dark) log::info("routegen crossing " + std::to_string(ci) + ": " + std::to_string(r.signals.dark) + " streets whose light has no pole");
    for (const auto& pole : r.signals.poles) {
        const V2d w{c.c.x + pole.x, c.c.y + pole.y};
        if (below_deck(w, pole.z)) continue;
        if (own_lights && pole.kind != 3) continue;
        const V2d f = dir_of_heading(pole.heading_deg);
        if (pole.kind == 3) { // the metrobus' own: head and post in one
            std::call_once(bus_light_once, [&] { bus_light = street::bus_signal_sco(opt.omsi_root); });
            if (!bus_light.empty()) put(t, bus_light, w, pole.z, pole.heading_deg, {std::to_string(pole.light)}, m.object, true);
            continue;
        }
        const LightStand& on = stands[static_cast<std::size_t>(&pole - r.signals.poles.data())]; // (two within a metre are one post)
        if (on.drop) continue;
        put(t, heads[(std::clamp)(pole.kind, 0, 2)], on.at, pole.z + pole.head_h + on.lift, pole.heading_deg, {std::to_string(pole.light)}, m.object, true);
        if (pole.over_light >= 0 && pole.over_light != pole.light) // the arrow of the cars that turn over the metrobus, above
            put(t, heads[1], on.at, pole.z + pole.head_h + on.lift + 0.95, pole.heading_deg, {std::to_string(pole.over_light)}, m.object, true);
        if (!on.post) continue;
        if (pole.beam && have_beam && !below_deck(w, pole.z + 4.5)) {
            // a gibbet beam over the road (it reaches along its -x) with the overhead head at its attachment point
            const V2d to = right_of(f) * (pole.beam_left ? -1.0 : 1.0), foot = w - f * 0.46;
            put(t, beam, foot, pole.z, pole.heading_deg + (pole.beam_left ? 0.0 : 180.0), {}, m.object, true);
            put(t, over, foot + to * 4.854 + f * 0.38, pole.z + 4.982, pole.heading_deg, {std::to_string(pole.light)}, m.object, true);
        } else {
            put(t, mast, w - f * 0.32, pole.z, pole.heading_deg, {}, m.object, true);
        }
    }
    job.edit([&](Snapshot& s) { ++s.crossings; });
}

void Gen::add_lamps(map::MapTileData& t) {
    // how far p is from the nearest asphalt of any street, and from the middle of a track
    const auto clear = [&](V2d p) {
        double best = 1e9;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second) best = (std::min)(best, len(p - rs[static_cast<std::size_t>(i)].p) - rs[static_cast<std::size_t>(i)].road);
        return best;
    };
    std::vector<V2d> signal_posts; // (the crossings' children: a mapped lamp is at times the very same post)
    for (const auto& o : t.objects)
        if (o.varparent_id != 0) signal_posts.push_back(fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y));
    std::vector<V2d> sheds;
    for (const auto& o : t.objects)
        if (path_utf8(o.sco_path.filename()).rfind("refugio_parada_", 0) == 0) sheds.push_back(fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y));
    const auto kept_off = [&](V2d p, V2d d, double half) { // by a stop, its shelter, a zebra, a gate: where plan_lamps puts none either
        if (std::any_of(sheds.begin(), sheds.end(), [&](V2d o) { return len(o - p) < 3.2; })) return true;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = lamps_keep.find({c.first + a, c.second + b}); it != lamps_keep.end())
                    for (const LampKeep& k : it->second)
                        if (const V2d w = p - k.p; k.across ? std::fabs(dot(w, d)) < k.r && std::fabs(cross(w, d)) < half + 4 : len(w) < k.r) return true;
        return false;
    };
    int moved = 0, left_out = 0;
    for (const auto& e : net.edges) {
        const auto& there = lamps_of(e);
        if (there.empty()) continue;
        for (const auto& pc : e.pieces)
            for (const LampSpot& l : there) {
                const double s = l.s;
                if (s < pc.s0 || s >= pc.s0 + pc.length) continue;
                TileKey k;
                const V2d d = dir_of_heading(pc.heading);
                const double x = s - pc.s0;
                V2d p = pc.p + d * x, dd = d;
                if (pc.radius != 0) {
                    const V2d o = pc.p + right_of(d) * pc.radius, u = pc.p - o;
                    const double a = -x / pc.radius, ca = std::cos(a), sa = std::sin(a);
                    p = o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
                    dd = {d.x * ca - d.y * sa, d.x * sa + d.y * ca};
                }
                int side = l.side;
                V2d q = p + right_of(dd) * (side * (e.cls.road_half() + l.out));
                // (where another street comes in or runs beside, it would stand on its asphalt: across the street, or a bit farther on)
                if (clear(q) < 0.2) {
                    bool found = false;
                    if (l.twin) { ++left_out; continue; }
                    for (const auto& [way, on] : {std::pair{-1, 0.0}, std::pair{1, 5.0}, std::pair{-1, 5.0}, std::pair{1, -5.0}, std::pair{-1, -5.0}}) {
                        const int sd = side * way;
                        if ((sd < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 10 || (on != 0 && (pc.radius != 0 || x + on < 0 || x + on > pc.length))) continue;
                        const V2d r = p + dd * on + right_of(dd) * (sd * (e.cls.road_half() + 0.45));
                        if (clear(r) < 0.2 || kept_off(r, dd, e.cls.road_half())) continue;
                        q = r, side = sd, found = true;
                        break;
                    }
                    if (!found) { ++left_out; continue; }
                    ++moved;
                }
                fr.tile_of(q, k.first, k.second);
                if (k != TileKey{t.grid_x, t.grid_y}) continue;
                if (std::any_of(signal_posts.begin(), signal_posts.end(), [&](V2d w) { return len(w - q) < 1.0; })) { ++left_out; continue; }
                if (pc.kind < 10) (void)put_lamp(t, e, l, q, spot(e, s).z, right_of(dd) * -side);
            }
    }
    if (moved + left_out > 0 && !lamps_told.exchange(true)) log::info("routegen: lamps: " + std::to_string(moved) + " moved off another street's asphalt, " + std::to_string(left_out) + " left out");
}

std::vector<const Hop*> Gen::through(int cluster, std::int32_t from, int lane, std::int32_t to, int* to_lane) const {
    const auto& hs = made[static_cast<std::size_t>(cluster)].hops;
    auto same = [](const Hop& a, const Hop& b) {
        return a.from_spline == b.from_spline && a.to_spline == b.to_spline && a.from_sli == b.from_sli && a.to_sli == b.to_sli;
    };
    // breadth first over the crossing's paths: the pieces of a link follow each other, a roundabout's ring is joined
    // end to start
    std::vector<int> prev(hs.size(), -2);
    std::deque<int> q;
    for (std::size_t i = 0; i < hs.size(); ++i)
        if (hs[i].first && hs[i].from_spline == from && hs[i].from_sli == lane) prev[i] = -1, q.push_back(static_cast<int>(i));
    while (!q.empty()) {
        const int i = q.front();
        q.pop_front();
        const Hop& h = hs[static_cast<std::size_t>(i)];
        const bool more = static_cast<std::size_t>(i) + 1 < hs.size() && hs[static_cast<std::size_t>(i) + 1].index == h.index + 1 &&
                          !hs[static_cast<std::size_t>(i) + 1].first && same(h, hs[static_cast<std::size_t>(i) + 1]) &&
                          len(h.b - hs[static_cast<std::size_t>(i) + 1].a) < 0.4;
        if (h.to_spline == to && !more) {
            std::vector<const Hop*> out;
            for (int k = i; k >= 0; k = prev[static_cast<std::size_t>(k)]) out.push_back(&hs[static_cast<std::size_t>(k)]);
            std::reverse(out.begin(), out.end());
            if (to_lane) *to_lane = h.to_sli;
            return out;
        }
        if (more) {
            if (prev[static_cast<std::size_t>(i) + 1] == -2) prev[static_cast<std::size_t>(i) + 1] = i, q.push_back(i + 1);
            if (h.to_spline != 0 || h.from_spline != 0) continue; // (a ring: its ways out begin here as well)
        }
        if (h.to_spline != 0) continue;
        for (std::size_t j = 0; j < hs.size(); ++j)
            if (prev[j] == -2 && !hs[j].first && len(h.b - hs[j].a) < 0.4) prev[j] = i, q.push_back(static_cast<int>(j));
    }
    return {};
}

void Gen::place_stops() {
    auto laid = [&](const Step& st, double s) { // the point s metres along the driving direction, and that direction
        const auto& e = net.edges[static_cast<std::size_t>(st.edge)];
        const double q = st.fwd ? s : e.length - s;
        const Piece* pc = &e.pieces.front();
        for (const auto& k : e.pieces)
            if (k.s0 <= q) pc = &k;
        const V2d d = dir_of_heading(pc->heading);
        const double x = q - pc->s0;
        V2d p = pc->p + d * x, dd = d;
        if (pc->radius != 0) {
            const V2d o = pc->p + right_of(d) * pc->radius, u = pc->p - o;
            const double a = -x / pc->radius, ca = std::cos(a), sa = std::sin(a);
            p = o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
            dd = {d.x * ca - d.y * sa, d.x * sa + d.y * ca};
        }
        return std::pair<V2d, V2d>{p, st.fwd ? dd : dd * -1.0};
    };
    // the bus stops of the map, for lines whose relation lists none
    std::vector<std::pair<std::string, V2d>> all;
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && tag(n.tags, "highway") == "bus_stop") all.push_back({tag(n.tags, "name"), fr.to_plane(n.lat, n.lon)});
    int made_up = 0;
    for (auto& r : routes) {
        if (r.rail) continue;
        const double kerb = left_hand ? -1.0 : 1.0;
        std::vector<std::pair<std::string, V2d>> src = r.raw_stops;
        struct Cand {
            std::size_t step;
            double s;
            std::string name;
            int at = -1, raw = -1; // raw: which of its list
        };
        std::vector<Cand> cand;
        auto usable = [&](std::size_t k) {
            const auto& st = r.steps[k];
            if (st.edge < 0) return false;
            const auto& e = net.edges[static_cast<std::size_t>(st.edge)];
            return !e.pieces.empty() && e.length >= 16 && e.cls.rank < 3;
        };
        auto project = [&](V2d p, std::size_t from, std::size_t to, double max_d, bool right_side, std::size_t& bk, double& bs) {
            double best = max_d;
            bool ok = false;
            double ahead = 0;
            for (std::size_t k = from; k < to; ++k) {
                if (!usable(k)) continue;
                const auto& e = net.edges[static_cast<std::size_t>(r.steps[k].edge)];
                for (double s = 0; s <= e.length; s += 4) {
                    const auto [q, d] = laid(r.steps[k], s);
                    const double dist = len(p - q);
                    if (dist > max_d) continue;
                    if (right_side && dot(p - q, right_of(d)) * kerb < 0.5) continue;
                    const double cost = dist + (ahead + s) * 0.004;
                    if (cost < best) best = cost, bk = k, bs = s, ok = true;
                }
                ahead += e.length;
            }
            return ok;
        };
        if (src.size() >= 3) {
            std::vector<char> seated(src.size(), 0);
            // All of them at once, in their order: one by one, a stop where the line goes in and comes back out along the same
            // street was put on the way out, and every stop of the loop between the two was lost.
            struct Seat {
                std::size_t stop, step;
                double s, cost;
                int from = -1;
            };
            std::vector<Seat> seats;
            for (std::size_t i = 0; i < src.size(); ++i)
                for (std::size_t k = 0; k < r.steps.size(); ++k) {
                    if (!usable(k)) continue;
                    const double l = net.edges[static_cast<std::size_t>(r.steps[k].edge)].length;
                    if (len(src[i].second - laid(r.steps[k], l * 0.5).first) > l * 0.5 + 75) continue;
                    double best = 70, bs = 0;
                    bool ok = false;
                    for (double s = 0; s <= l; s += 4) {
                        const auto [q, d] = laid(r.steps[k], s);
                        const double away = len(src[i].second - q), cost = away + (dot(src[i].second - q, right_of(d)) * kerb < -2 ? 10.0 : 0.0); // (the other side's)
                        if (away <= 70 && (!ok || cost < best)) best = cost, bs = s, ok = true;
                    }
                    if (ok) seats.push_back({i, k, bs, best});
                }
            constexpr double kLeftOut = 90; // (more than the worst place costs)
            int last_one = -1;
            double least = kLeftOut * static_cast<double>(src.size());
            for (std::size_t a = 0; a < seats.size(); ++a) {
                auto& x = seats[a];
                const double own = x.cost;
                x.cost = own + kLeftOut * static_cast<double>(x.stop);
                for (std::size_t b = 0; b < a && seats[b].stop < x.stop; ++b) {
                    const auto& y = seats[b];
                    if (std::tie(y.step, y.s) > std::tie(x.step, x.s)) continue;
                    if (const double c = y.cost + own + kLeftOut * static_cast<double>(x.stop - y.stop - 1); c < x.cost) x.cost = c, x.from = static_cast<int>(b);
                }
                if (const double c = x.cost + kLeftOut * static_cast<double>(src.size() - 1 - x.stop); c < least) least = c, last_one = static_cast<int>(a);
            }
            for (int a = last_one; a >= 0; a = seats[static_cast<std::size_t>(a)].from) {
                const auto& x = seats[static_cast<std::size_t>(a)];
                cand.push_back({x.step, x.s, src[x.stop].first, x.stop < r.raw_at.size() ? r.raw_at[x.stop] : -1, static_cast<int>(x.stop)});
                seated[x.stop] = 1;
            }
            for (std::size_t i = 0; i < src.size() && !r.nearby; ++i)
                if (!seated[i]) {
                    double away = 1e9, l = 0;
                    std::size_t at = 0;
                    for (std::size_t k = 0; k < r.steps.size(); ++k)
                        if (r.steps[k].edge >= 0)
                            for (const V2d q : net.edges[static_cast<std::size_t>(r.steps[k].edge)].pts)
                                if (len(q - src[i].second) < away) away = len(q - src[i].second), at = k, l = net.edges[static_cast<std::size_t>(r.steps[k].edge)].length;
                    log::info("routegen: " + r.v.ref + ": no place for the stop " + src[i].first + ", " + std::to_string(static_cast<int>(away)) + " m from step " + std::to_string(at) + " of " +
                              std::to_string(r.steps.size()) + ", a street of " + std::to_string(static_cast<int>(l)) + " m");
                }
            // A terminal inside a hospital's or a station's yard, where every driveway is shorter than a stop: at the near
            // end of the closest street that has room for it. Without it the line ended a stop early, under another sign.
            for (const bool first : {true, false}) {
                const std::size_t i = first ? 0 : src.size() - 1;
                if (seated[i]) continue;
                double gone = 0;
                for (std::size_t n = 0; n < r.steps.size() && gone < 350; ++n) {
                    const std::size_t k = first ? n : r.steps.size() - 1 - n;
                    if (r.steps[k].edge < 0) break;
                    const double l = net.edges[static_cast<std::size_t>(r.steps[k].edge)].length;
                    gone += l;
                    if (!usable(k)) continue;
                    if (len(src[i].second - laid(r.steps[k], first ? 0.0 : l).first) < 250) cand.push_back({k, first ? 0.0 : l, src[i].first, i < r.raw_at.size() ? r.raw_at[i] : -1, static_cast<int>(i)});
                    break;
                }
            }
        } else {
            for (const auto& s : all) {
                std::size_t k = 0;
                double q = 0;
                if (project(s.second, 0, r.steps.size(), 22, true, k, q)) cand.push_back({k, q, s.first});
            }
        }
        std::sort(cand.begin(), cand.end(), [](const Cand& a, const Cand& b) { return std::tie(a.step, a.s) < std::tie(b.step, b.s); });
        // too few for a city bus: one every ~350 m, named after the corner
        double total = 0;
        for (std::size_t k = 0; k < r.steps.size(); ++k)
            if (usable(k)) total += net.edges[static_cast<std::size_t>(r.steps[k].edge)].length;
        if (!r.raw_at.empty() && cand.size() == 1) {
            // (of an agency's line the map has one stop alone: it stays, with one more at the far end. Lucca's E1 lost its
            // terminal for made-up ones round the corner)
            double before = 0;
            for (std::size_t k = 0; k < cand[0].step; ++k)
                if (usable(k)) before += net.edges[static_cast<std::size_t>(r.steps[k].edge)].length;
            const bool on = before + cand[0].s < total * 0.5; // (the longer way is ahead)
            for (std::size_t n = 0; n < r.steps.size(); ++n) {
                const std::size_t k = on ? r.steps.size() - 1 - n : n;
                if (!usable(k)) continue;
                const double l = net.edges[static_cast<std::size_t>(r.steps[k].edge)].length;
                if (l < 30) continue;
                if (on) cand.push_back({k, l - 6, {}});
                else cand.insert(cand.begin(), Cand{k, (std::min)(l * 0.5, 20.0), {}});
                break;
            }
        } else if (cand.size() < 2 || (static_cast<double>(cand.size()) < total / 900.0 && (r.raw_at.empty() || cand.size() * 2 < src.size()))) { // (an agency's own list is right, however far apart: Lucca's 53)
            cand.clear();
            double since = 1e9;
            for (std::size_t k = 0; k < r.steps.size(); ++k) {
                if (!usable(k)) continue;
                const auto& e = net.edges[static_cast<std::size_t>(r.steps[k].edge)];
                if (e.length >= (r.crossing ? 16 : 30) && since > 300) {
                    cand.push_back({k, (std::min)(e.length * 0.5, 20.0), {}});
                    since = 0;
                    made_up += !r.nearby;
                }
                since += e.length;
            }
            // and one at the very end
            for (std::size_t k = r.steps.size(); k-- > 0;)
                if (usable(k) && net.edges[static_cast<std::size_t>(r.steps[k].edge)].length >= (r.crossing ? 16 : 30)) {
                    const double s = net.edges[static_cast<std::size_t>(r.steps[k].edge)].length - 6;
                    if (cand.empty() || cand.back().step != k) cand.push_back({k, s, {}});
                    break;
                }
        }
        const bool place = is_place(r.v);
        if (place) { // (where the bus is put at first: no stop, the middle of the longest street)
            cand.clear();
            std::size_t most = r.steps.size();
            const auto size_of = [&](std::size_t k) { return net.edges[static_cast<std::size_t>(r.steps[k].edge)].length; };
            for (std::size_t k = 0; k < r.steps.size(); ++k)
                if (usable(k) && (most == r.steps.size() || size_of(k) > size_of(most))) most = k;
            if (most < r.steps.size()) cand.push_back({most, size_of(most) * 0.5, {}});
        }
        double last = -1e9, run = 0;
        V2d was{1e9, 1e9}; // where the one before stands (the crossings between the two are not in `run`)
        std::size_t ks = 0;
        for (auto& c : cand) {
            const auto& st = r.steps[c.step];
            const auto& e = net.edges[static_cast<std::size_t>(st.edge)];
            for (; ks < c.step; ++ks)
                if (usable(ks)) run += net.edges[static_cast<std::size_t>(r.steps[ks].edge)].length;
            c.s = (std::clamp)(c.s, (std::min)(13.0, e.length * 0.6), (std::max)(e.length - 3.0, e.length * 0.6));
            const V2d here = laid(st, c.s).first;
            if (run + c.s - last < (r.crossing ? 25 : 60) && len(here - was) < (r.crossing ? 25 : 60)) continue;
            last = run + c.s;
            was = here;
            int id = -1;
            for (std::size_t i = 0; i < stops.size(); ++i)
                if (stops[i].edge == st.edge && stops[i].fwd == st.fwd && std::fabs(stops[i].s - c.s) < 30) id = static_cast<int>(i);
            if (id < 0) {
                Stop s;
                s.edge = st.edge;
                s.fwd = st.fwd;
                s.s = c.s;
                if (e.cls.bus_lane && !r.crossing && !place) seat_station(s);
                s.name = c.name;
                if (s.name.empty()) {
                    // "street and cross street": the name of another street at the nearer end
                    s.name = e.name.empty() ? tr_lit("Parada") : e.name;
                    const int cl = (c.s < e.length * 0.5) == st.fwd ? e.a : e.b;
                    for (const int oi : net.clusters[static_cast<std::size_t>(cl)].edges) {
                        const auto& o = net.edges[static_cast<std::size_t>(oi)].name;
                        if (!o.empty() && o != e.name) {
                            s.name += " / " + o;
                            break;
                        }
                    }
                }
                const auto [q, d] = laid(st, s.s);
                s.p = q + right_of(d) * (kerb * (e.cls.road_half() - 0.4));
                fr.tile_of(s.p, s.tile.first, s.tile.second);
                if (!tile_order.count(s.tile)) continue;
                s.id = next_id++;
                s.bare = r.crossing;
                s.start_only = place;
                id = static_cast<int>(stops.size());
                stops.push_back(std::move(s));
            }
            stops[static_cast<std::size_t>(id)].bare &= r.crossing;
            stops[static_cast<std::size_t>(id)].start_only &= place;
            r.stops.push_back({static_cast<int>(c.step), id});
            r.stops_at.push_back(c.at);
            r.stops_raw.push_back(c.raw);
        }
        for (std::size_t i = 0; i < r.stops.size(); ++i) {
            auto& s = stops[static_cast<std::size_t>(r.stops[i].second)];
            ++(i == 0 ? s.begins : i + 1 == r.stops.size() ? s.ends : s.passes);
        }
    }
    if (made_up && !is_place(routes[0].v))
        job.note(std::string(tr_lit("Esta línea no tiene sus paradas en OpenStreetMap: puse una cada ~350 m, con el nombre de la esquina. Se mueven en el editor.")));
    const auto real = std::count_if(stops.begin(), stops.end(), [](const Stop& s) { return !s.start_only; });
    job.edit([&](Snapshot& s) { s.stops = static_cast<int>(real); });
}

// A stop in a bus station: said by its name, or in or beside a building the map has as one. It gets a row of shelters and
// more people waiting, not the lone post of a street's stop.
void Gen::find_stations() {
    std::vector<std::vector<V2d>> halls;
    for (const auto& [id, w] : osm.ways) {
        if (tag(w.tags, "amenity") != "bus_station" && tag(w.tags, "public_transport") != "station") continue;
        std::vector<V2d> v;
        for (const auto n : w.nodes)
            if (const auto i = osm.nodes.find(n); i != osm.nodes.end()) v.push_back(fr.to_plane(i->second.lat, i->second.lon));
        if (v.size() > 3 && tag(w.tags, "train") != "yes" && tag(w.tags, "railway").empty()) halls.push_back(std::move(v));
    }
    int n = 0;
    for (auto& s : stops) {
        if (s.bare || s.start_only || s.depot || s.edge < 0) continue;
        const std::string name = plain_text(s.name);
        s.station = false;
        for (const char* w : {"estacion de autobuses", "estacion de omnibus", "terminal de omnibus", "terminal de autobuses", "bus station", "busbahnhof", "autostazione", "gare routiere",
                              "dworzec autobusowy", "autobusz-palyaudvar", "autobuszallomas", "autobusove nadrazi", "rodoviaria", "busstation"})
            s.station = s.station || name.find(w) != std::string::npos;
        for (const auto& h : halls) {
            if (s.station) break;
            s.station = in_ring(h, s.p);
            for (std::size_t i = 1; i < h.size() && !s.station; ++i) s.station = seg_dist(s.p, h[i - 1], h[i]) < 25;
        }
        n += s.station;
    }
    if (n) log::info("routegen: " + std::to_string(n) + " stops in bus stations");
}

void Gen::add_stops(map::MapTileData& t) {
    const auto gen = opt.omsi_root / "Sceneryobjects" / "Generic", rue = opt.omsi_root / "Sceneryobjects" / "Streetobjects_RUE";
    double turn_shelter = 0, turn_sign = 0;
    const auto own_shelter = listed(ObjectKind::shelter, 0, turn_shelter), own_sign = listed(ObjectKind::stop_sign, 0, turn_sign);
    const auto red = own_shelter.empty() && own_sign.empty() ? red_stops() : std::pair<fs::path, fs::path>{};
    if (!red.second.empty()) turn_shelter = -90; // (its street before it)
    const auto shelter = !red.second.empty() ? red.second : own_shelter.empty() ? opt.omsi_root / "Sceneryobjects" / "Ruede" / "hst_70er_wartehaus.sco" : own_shelter;
    const auto sign = !red.first.empty() ? red.first : own_sign.empty() ? rue / "Busstop_Name_Timetable_1.sco" : own_sign;
    std::error_code ec;
    // (who chose signs of a country and no shelter wants no German one beside them)
    // (nor a cabin beside the red poles: the pole alone)
    const bool have_sign = fs::exists(sign, ec), have_shelter = red.first.empty() && fs::exists(shelter, ec) && (!own_shelter.empty() || own_sign.empty());
    const double kerb = left_hand ? -1.0 : 1.0;
    const auto kit = stop_kit(t, !own_sign.empty() || !red.first.empty()); // the country's own (null: the ones above)
    for (auto& s : stops) try {
        if (s.start_only || s.tile != TileKey{t.grid_x, t.grid_y}) continue;
        const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
        const double q = s.fwd ? s.s : e.length - s.s;
        const Piece* pc = &e.pieces.front();
        for (const auto& k : e.pieces)
            if (k.s0 <= q) pc = &k;
        double hd = pc->heading;
        if (pc->radius != 0) hd += (q - pc->s0) / pc->radius * 180.0 / kPi;
        if (!s.fwd) hd += 180;
        const V2d d = dir_of_heading(hd), out = right_of(d) * kerb;
        const std::string nm = game_name(s.name);
        const double zup = spot(e, q).z; // (from the street, not from the ground beside it)
        const bool up = true, deck = pc->kind != 0;
        // (its numbers: at most and at least how many get on, how many get off. "0 0 10", which stood here, is a stop
        // where nobody ever gets on)
        const bool last = s.ends > 0 && s.begins + s.passes == 0, big = s.begins > 0 || s.passes >= 4;
        const int on = last || s.depot ? 0 : big ? 15 : e.cls.rank >= 1 ? 10 : 6, off = s.depot ? 0 : last ? 50 : s.begins && !s.passes && !s.ends ? 0 : 10;
        put(t, gen / "bus_stop.sco", s.p, zup, hd, {nm, std::to_string(on), "0", std::to_string(off), "30", "", ""}, 0, up, s.id);
        if (s.depot) {
            if (kit) dress_stop(t, *kit, s, zup + 0.25, 0, false);
            else if (have_sign) put(t, sign, s.p + out * 0.95 + d * 0.5, zup + 0.25, hd + turn_sign, {nm}, 0, up);
            continue;
        }
        if (s.bare) continue;
        const int walk_dm = ((s.fwd ? 1.0 : -1.0) * kerb > 0) ? e.cls.side_r_dm : e.cls.side_l_dm;
        // a Metrobus' station: its platform on the ground between the bus road and what runs beside it, where there is any
        const int plat = s.plat;
        double lean = 0; // (how the platform rises along d)
        if (e.cls.bus_lane && !deck) {
            if (!plat) log::info("routegen: no room for a station's platform: " + s.name);
            if (plat) {
                put(t, sco_dir / (station_stem(plat, s.plat_len) + ".sco"), s.p + out * 0.42, zup, hd + (left_hand ? 180.0 : 0.0), {}, 0, up);
                const double h2 = s.plat_len * 0.5;
                lean = (spot(e, q + h2).z - spot(e, q - h2).z) / s.plat_len * (s.fwd ? 1.0 : -1.0);
                t.objects.back().rotation_deg.y = static_cast<float>(-std::atan(left_hand ? -lean : lean) * 180.0 / kPi);
                if (kit) t.objects.pop_back(), dress_station(*kit, s, s.p + out * 0.42, zup, hd, lean); // (the whole of it, with its name)
            }
            ++n_station;
        }
        const bool walk = walk_dm >= 10 || plat > 0;
        const double top = (plat ? kStationTop : walk ? 0.25 : 0.0) + zup;
        const double room = plat ? plat * 0.1 : walk ? walk_dm * 0.1 : 3.0;
        put(t, gen / "people_standing_small.sco", s.p + out * (0.4 + room * 0.6) - d * 4.0, top - lean * 4.0, hd, {}, 0, up);
        if (plat && s.plat_len > 30) put(t, gen / "people_standing_small.sco", s.p + out * (0.4 + room * 0.6) - d * 13.0, top - lean * 13.0, hd, {}, 0, up);
        if (kit && !plat) {
            dress_stop(t, *kit, s, top, walk ? room : 0, own_shelter.empty() && !s.station);
        } else if (have_sign && !kit) {
            std::string two = nm;
            const auto sl = two.find(" / ");
            two = sl == std::string::npos ? two : two.substr(0, sl) + "@" + two.substr(sl + 3);
            put(t, sign, s.p + out * 0.95 + d * 0.5, top, hd + turn_sign, {two}, 0, up);
        }
        if (s.station && !plat && !deck && own_shelter.empty() && add_bays(t, s.p + out * 0.4, d, out, top, room)) continue;
        if (s.station && !plat && !deck) { // (one behind the other along the kerb, as far as the street goes and nothing else is there)
            for (int i = 0; i < 4; ++i) {
                const double back = 7.0 + 6.0 * i;
                if (i > 0 && s.s - back < 3.0) break;
                const V2d at = s.p + out * (0.4 + room - 0.9) - d * back;
                const double z = spot(e, s.fwd ? q - back : q + back).z + (walk ? 0.25 : 0.0);
                if (const Beside by = beside(at); by.side < 0.6) break;
                if (kit && own_shelter.empty()) lone_shed(*kit, s, at, z, hd, room);
                else if (have_shelter) put(t, shelter, at, z, hd + (left_hand ? 180.0 : 0.0) + turn_shelter, {nm.substr(0, 24)}, 0, up);
                if (i > 0) put(t, gen / "people_standing_small.sco", s.p + out * (0.4 + room * 0.4) - d * back, z, hd, {}, 0, up);
            }
            continue;
        }
        if (have_shelter && !(kit && own_shelter.empty()) && !plat && walk_dm >= 20 && hash_of(s.id) % 3 == 0)
            put(t, shelter, s.p + out * (0.4 + room - 0.9) - d * 7.0, top, hd + (left_hand ? 180.0 : 0.0) + turn_shelter, {nm.substr(0, 24)}, 0, up);
    } catch (const std::system_error& e) {
        left_out("the stop " + s.name, e);
    }
    for (const auto& y : yard_stops) try {
        if (y.tile != TileKey{t.grid_x, t.grid_y}) continue;
        const V2d d = y.at.d, out = norm(y.at.post - y.at.bus);
        const double hd = heading_of(d);
        const auto floor = [&](V2d p) { // what one stands on there
            const Beside by = beside(p);
            return on_crossing(p) ? on_plate(p, by.z) + 0.1 : by.edge >= 0 && by.gap < 0 ? by.z + (by.walk ? 0.25 : 0.1) : (std::max)(terrain(p), by.edge >= 0 && by.gap < 1.5 ? by.z : -1e9);
        };
        const std::string nm = game_name(y.name);
        const double z = floor(y.at.post);
        put(t, gen / "bus_stop.sco", y.at.bus + out * 1.3, z, hd, {nm, "10", "0", "10", "30", "", ""}, 0, true, y.id);
        put(t, gen / "people_standing_small.sco", y.at.post + out * 0.9 - d * 3.5, floor(y.at.post + out * 0.9 - d * 3.5), hd, {}, 0, true);
        if (kit) lone_post(*kit, y.name, *y.tags, y.at.post, z, hd);
        else if (have_sign) put(t, sign, y.at.post, z, hd + turn_sign, {nm}, 0, true);
        // its shelter behind the post, where nothing drives
        const V2d shed = y.at.post + out * 1.1 - d * 4.5;
        const auto free_ = [&](V2d p) { return cars_gap(p, true) > 0.3 && area_at(p, 1u) < 0 && std::none_of(yard_stops.begin(), yard_stops.end(), [&](const YardStop& o) { return &o != &y && len(o.at.post - p) < 2.5; }); };
        if (tag(*y.tags, "shelter") == "yes" && kit && own_shelter.empty() && free_(shed) && free_(shed + d * 2.6) && free_(shed - d * 2.6)) {
            Stop s;
            s.name = y.name, s.p = y.at.post;
            lone_shed(*kit, s, shed, floor(shed), hd, 2.4);
        }
    } catch (const std::system_error& e) {
        left_out("the stop " + y.name, e);
    }
    if (kit) finish_stops(t, *kit);
}

void Gen::nearby_lines() {
    if (!opt.nearby_lines) return;
    job.set(tr_lit("Buscando las otras líneas que pasan por estas calles"));
    std::set<std::string> own_ref;
    for (const auto& r : routes) {
        own_ref.insert(r.v.ref);
        // (a branch - 84A - is the line itself: what OpenStreetMap has as "84" would come out as a piece of it)
        std::string s = r.v.ref;
        while (s.size() > 1 && std::isalpha(static_cast<unsigned char>(s.back())) && std::isdigit(static_cast<unsigned char>(s[0]))) s.pop_back();
        own_ref.insert(s);
    }
    const auto number = [](std::string s) { // "124B" is a branch of the 124
        while (s.size() > 1 && !std::isdigit(static_cast<unsigned char>(s.back())) && std::isdigit(static_cast<unsigned char>(s[0]))) s.pop_back();
        return s;
    };
    const auto unwanted = [&](const std::string& ref) { return opt.edits.ai_skip.count(ref) || opt.edits.ai_skip.count(number(ref)); }; // (taken out in the preview)
    std::vector<Route> more;
    std::set<std::pair<std::string, std::vector<int>>> ran; // (a line's branches over the same streets are one)
    // a way over the streets: every stretch of them, be it only from one side of a corner to the other
    const auto offer = [&](const std::vector<std::int64_t>& nodes, const LineVariant& v) {
        auto st = steps_of(net, nodes);
        for (auto& s : st) // (what lies off the map's tiles is no street of it)
            if (s.edge >= 0 && net.edges[static_cast<std::size_t>(s.edge)].pieces.empty()) s.edge = -1;
        for (std::size_t a = 0; a < st.size();) {
            std::size_t b = a;
            double l = 0;
            while (b < st.size() && st[b].edge >= 0) {
                const auto& e = net.edges[static_cast<std::size_t>(st[b].edge)];
                if (b > a) { // (consecutive edges must meet)
                    const auto& p = net.edges[static_cast<std::size_t>(st[b - 1].edge)];
                    if ((st[b - 1].fwd ? p.b : p.a) != (st[b].fwd ? e.a : e.b)) break;
                }
                if (e.oneway && !st[b].fwd) break;
                if (e.cls.rank < 3) l += e.length; // (a motorway has no stops)
                ++b;
            }
            if (l >= 50 && b - a >= 2) {
                std::vector<int> over;
                for (std::size_t q = a; q < b; ++q) over.push_back(st[q].edge * 2 + st[q].fwd);
                if (ran.insert({number(v.ref), over}).second) {
                    Route r;
                    r.nearby = true;
                    r.crossing = l < 400;
                    r.v = v;
                    r.steps.assign(st.begin() + static_cast<std::ptrdiff_t>(a), st.begin() + static_cast<std::ptrdiff_t>(b));
                    more.push_back(std::move(r));
                }
            }
            a = (std::max)(b, a + 1);
        }
    };
    // (lines come from the agencies' own files alone, never from OpenStreetMap: its relations are old or drawn by halves)
    if (!gtfs_files(opt).empty()) {
        const auto here = [&](double la, double lo) {
            TileKey k;
            fr.tile_of(fr.to_plane(la, lo), k.first, k.second);
            return tile_order.count(k) > 0;
        };
        auto all = gtfs_near(opt, here, 50);
        std::erase_if(all, [&](const GtfsNear& g) { return own_ref.count(number(g.ref)) || own_ref.count(g.ref) || unwanted(g.ref); });
        std::vector<std::vector<std::int64_t>> over(all.size());
        parallel(static_cast<int>(all.size()), workers(), job, [&](int i) { over[static_cast<std::size_t>(i)] = match_shape(osm, fr, all[static_cast<std::size_t>(i)].shape, all[static_cast<std::size_t>(i)].ref); });
        if (job.cancelled()) return;
        for (std::size_t i = 0; i < all.size(); ++i) {
            const std::size_t had = more.size();
            LineVariant v;
            v.ref = all[i].ref, v.name = all[i].name, v.to = all[i].to;
            v.gtfs_zip = all[i].zip, v.gtfs_shape = all[i].trip;
            offer(over[i], v);
            for (std::size_t k = had; k < more.size(); ++k) { // how far along its way each stretch begins
                auto& r = more[k];
                const auto& e = net.edges[static_cast<std::size_t>(r.steps.front().edge)];
                const V2d at = net.clusters[static_cast<std::size_t>(r.steps.front().fwd ? e.a : e.b)].c;
                double s = 0, best = 1e18;
                V2d was{};
                for (std::size_t q = 0; q < all[i].shape.size(); ++q) {
                    const V2d p = fr.to_plane(all[i].shape[q].first, all[i].shape[q].second);
                    if (q) s += len(p - was);
                    was = p;
                    if (const double d = len(p - at); d < best) best = d, r.before = all[i].before + s;
                }
                r.whole = all[i].whole;
            }
        }
    }
    std::sort(more.begin(), more.end(), [&](const Route& a, const Route& b) { return a.steps.size() > b.steps.size(); });
    std::set<std::string> refs;
    int n = 0;
    for (auto& r : more) {
        if (n >= opt.max_nearby) break;
        refs.insert(number(r.v.ref));
        routes.push_back(std::move(r));
        ++n;
    }
    log::info("routegen nearby: " + std::to_string(refs.size()) + " lines, " + std::to_string(n) + " stretches");
}

// A crossing the line finds no way through (a stop's own lane beside the way out of a roundabout, a loop's hairpin) cut its
// trip in two: half of the stops, and the place in the middle on the sign. It goes round instead, over streets whose
// crossings do have the ways, back into its own way as soon as it can; a stop on what is left out counts as 300 m.
void Gen::mend_ways(Route& r) const {
    const auto edge = [&](int i) -> const Edge& { return net.edges[static_cast<std::size_t>(i)]; };
    const auto open = [&](const Step& s) {
        if (s.edge < 0) return false;
        const auto& e = edge(s.edge);
        return !e.pieces.empty() && !e.inner && !e.cls.bike && (s.fwd ? e.cls.fwd : e.cls.back) > 0 && (s.fwd || !e.oneway);
    };
    const auto end_of = [&](const Step& s) { return s.fwd ? edge(s.edge).b : edge(s.edge).a; };
    const auto passes = [&](const Step& a, const Step& b) {
        const auto &ea = edge(a.edge), &eb = edge(b.edge);
        const int c = end_of(a);
        if (c < 0 || c != (b.fwd ? eb.a : eb.b)) return false;
        if (net.clusters[static_cast<std::size_t>(c)].joint) return a.edge != b.edge;
        const auto from = a.fwd ? ea.pieces.back().id : ea.pieces.front().id, to = b.fwd ? eb.pieces.front().id : eb.pieces.back().id;
        const auto ln = lanes_of(ea.cls, left_hand);
        for (std::size_t i = 0; i < ln.size(); ++i)
            if (ln[i].typ == 0 && ln[i].dir == (a.fwd ? 0 : 1) && !through(c, from, static_cast<int>(i), to, nullptr).empty()) return true;
        return false;
    };
    for (std::size_t k = 1; k < r.steps.size(); ++k) {
        if (!open(r.steps[k - 1]) || !open(r.steps[k]) || passes(r.steps[k - 1], r.steps[k])) continue;
        const auto key = [](const Step& s) { return s.edge * 2 + (s.fwd ? 1 : 0); };
        const auto step = [](int q) { return Step{q / 2, (q & 1) != 0}; };
        const int from = key(r.steps[k - 1]);
        std::map<int, std::pair<double, int>> got{{from, {0.0, -1}}};
        std::set<std::pair<double, int>> todo{{0.0, from}};
        while (!todo.empty()) {
            const auto [d, q] = *todo.begin();
            todo.erase(todo.begin());
            if (d > 1500) break;
            const Step a = step(q);
            const int c = end_of(a);
            if (c < 0) continue;
            for (const int ei : net.clusters[static_cast<std::size_t>(c)].edges)
                for (const bool fwd : {true, false}) {
                    const Step b{ei, fwd};
                    if (!open(b) || !passes(a, b)) continue;
                    const double l = d + edge(ei).length + 25;
                    const auto had = got.find(key(b));
                    if (had != got.end() && had->second.first <= l) continue;
                    if (had != got.end()) todo.erase({had->second.first, key(b)});
                    got[key(b)] = {l, q};
                    todo.insert({l, key(b)});
                }
        }
        std::size_t back = 0; // the step of its own way it comes back to
        double least = 1e18, own = 0;
        int skipped = 0;
        for (std::size_t j = k; j < r.steps.size() && j < k + 16 && r.steps[j].edge >= 0; ++j) {
            if (std::none_of(r.stops.begin(), r.stops.end(), [&](const auto& s) { return static_cast<std::size_t>(s.first) >= j; })) break; // (its last stop is not left out)
            const auto i = got.find(key(r.steps[j]));
            own += edge(r.steps[j].edge).length + 25;
            if (i != got.end() && key(r.steps[j]) != from)
                if (const double cost = i->second.first + (std::max)(0.0, i->second.first - own) + 300.0 * skipped; cost < least) least = cost, back = j;
            for (const auto& s : r.stops) skipped += static_cast<std::size_t>(s.first) == j;
        }
        if (!back) continue;
        std::vector<Step> way;
        for (int q = key(r.steps[back]); q != from && q >= 0; q = got.at(q).second) way.push_back(step(q));
        std::reverse(way.begin(), way.end());
        const auto shift = static_cast<std::ptrdiff_t>(k + way.size() - 1) - static_cast<std::ptrdiff_t>(back);
        int left = 0;
        for (std::size_t i = 0; i < r.stops.size();) {
            const auto at = static_cast<std::size_t>(r.stops[i].first);
            if (at >= k && at < back) {
                r.stops.erase(r.stops.begin() + static_cast<std::ptrdiff_t>(i));
                if (i < r.stops_at.size()) r.stops_at.erase(r.stops_at.begin() + static_cast<std::ptrdiff_t>(i));
                ++left;
                continue;
            }
            if (at >= back) r.stops[i].first += static_cast<int>(shift);
            ++i;
        }
        log::info("routegen: " + r.v.name + " goes round a crossing without a way for it, " + edge(from / 2).name + ": " + std::to_string(way.size()) + " streets instead of " +
                  std::to_string(back - k + 1) + ", " + std::to_string(left) + " stops left out");
        r.steps.erase(r.steps.begin() + static_cast<std::ptrdiff_t>(k), r.steps.begin() + static_cast<std::ptrdiff_t>(back) + 1);
        r.steps.insert(r.steps.begin() + static_cast<std::ptrdiff_t>(k), way.begin(), way.end());
        k += way.size() - 1;
    }
}

void Gen::write_timetable() {
    job.set(tr_lit("Escribiendo recorridos, viajes y horarios"));
    tt::TimeTableData d;
    d.root = map_dir / "TTData";
    std::error_code ec;
    fs::create_directories(d.root, ec);
    std::vector<fs::path> tile_files;
    for (const auto& [k, place] : cfg_place) tile_files.push_back(map_dir / ("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map"));
    const auto first_path = tt::first_path_numbers(opt.omsi_root, tile_files);
    std::map<std::string, std::vector<int>> trips_of; // line -> trips
    std::map<std::string, bool> line_nearby;
    std::map<std::string, std::string> line_depot;
    std::map<std::string, std::vector<double>> minutes;
    std::set<std::string> names;
    // the real departures, one reading per file
    std::map<std::string, LineTimes> times;
    if (opt.real_times) {
        std::map<fs::path, std::vector<std::string>> ask;
        for (const auto& r : routes)
            if (!is_place(r.v) && !r.v.gtfs_shape.empty() && r.stops.size() >= 2) ask[r.v.gtfs_zip.empty() ? opt.gtfs_zip : r.v.gtfs_zip].push_back(r.v.gtfs_shape);
        for (const auto& [zip, trips] : ask) {
            auto t = gtfs_times(zip, trips, [&] { return job.cancelled(); });
            for (auto& [id, l] : t) times[path_utf8(zip) + "|" + id] = std::move(l);
        }
        if (job.cancelled()) return;
        job.set(tr_lit("Escribiendo recorridos, viajes y horarios"));
    }
    struct Real { // a trip's departures, at the map's first stop of it
        LineTimes t;
        V2d a, b;   // where it begins and ends
        std::vector<int> minutes; // of its profiles
    };
    std::map<int, Real> real; // trip ->
    std::map<int, DepotTrips> way;       // the empty ones, by Route::yard
    std::map<std::string, int> yard_of; // line ->
    std::map<int, std::int32_t> begins; // trip -> the first stop of its line's way, also where a street is missing after it
    std::map<std::string, std::string> line_ref;
    std::set<std::pair<int, int>> goes_on; // trips that are parts of one way: (this one, the next)
    std::set<int> broken; // crossings
    for (auto& r : routes) {
        if (r.stops.size() < 2) continue;
        if (!r.nearby || r.depot) mend_ways(r);
        if (r.stops.size() < 2) continue;
        // the lane of every street of the route, so that each crossing has a way from one to the next: fewest changes,
        // the kerb lane where it can be
        struct Cell {
            double cost = 1e18;
            int from = -1;
            int in = -1; // the lane it arrives in (it may change on the way)
        };
        const std::size_t N = r.steps.size();
        std::vector<std::vector<int>> lanes(N);
        std::vector<std::vector<Cell>> dp(N);
        auto edge = [&](std::size_t k) -> const Edge& { return net.edges[static_cast<std::size_t>(r.steps[k].edge)]; };
        auto end_id = [&](std::size_t k, bool leaving) {
            const auto& e = edge(k);
            return (r.steps[k].fwd == leaving) ? e.pieces.back().id : e.pieces.front().id;
        };
        std::vector<std::vector<SliLane>> sli(N);
        for (std::size_t k = 0; k < N; ++k) {
            if (r.steps[k].edge < 0 || edge(k).pieces.empty()) continue;
            sli[k] = lanes_of(edge(k).cls, left_hand);
            for (std::size_t i = 0; i < sli[k].size(); ++i)
                if (sli[k][i].typ == 0 && sli[k][i].dir == (r.steps[k].fwd ? 0 : 1)) lanes[k].push_back(static_cast<int>(i));
            // kerb lane first
            const double kside = (left_hand ? -1.0 : 1.0) * (r.steps[k].fwd ? 1.0 : -1.0);
            std::sort(lanes[k].begin(), lanes[k].end(), [&](int a, int b) {
                return sli[k][static_cast<std::size_t>(a)].x * kside > sli[k][static_cast<std::size_t>(b)].x * kside;
            });
            dp[k].resize(lanes[k].size());
        }
        auto place = [&](std::size_t k, int lane) {
            return static_cast<int>(std::find(lanes[k].begin(), lanes[k].end(), lane) - lanes[k].begin());
        };
        auto lanes_over = [&](std::size_t k, int a, int b) { return std::abs(place(k, a) - place(k, b)); };
        auto next_lane = [&](std::size_t k, int at, int to) { // one lane nearer
            const int p = place(k, at), q = place(k, to), n = static_cast<int>(lanes[k].size());
            return p >= n || q >= n || p == q ? to : lanes[k][static_cast<std::size_t>(p < q ? p + 1 : p - 1)];
        };
        // stretches without a gap: the longest with stops is the trip
        struct Span {
            std::size_t a, b;
            std::vector<int> lane, lane_in;
        };
        std::vector<Span> spans;
        std::size_t k0 = 0;
        auto close = [&](std::size_t a, std::size_t b) { // [a, b)
            if (b <= a) return;
            Span s{a, b, std::vector<int>(b - a), std::vector<int>(b - a)};
            int c = 0;
            for (std::size_t i = 1; i < dp[b - 1].size(); ++i)
                if (dp[b - 1][i].cost < dp[b - 1][static_cast<std::size_t>(c)].cost) c = static_cast<int>(i);
            for (std::size_t k = b; k-- > a;) {
                const auto& q = dp[k][static_cast<std::size_t>(c)];
                s.lane[k - a] = lanes[k][static_cast<std::size_t>(c)];
                s.lane_in[k - a] = q.in >= 0 ? q.in : s.lane[k - a];
                c = q.from;
            }
            spans.push_back(std::move(s));
        };
        auto start = [&](std::size_t k) {
            for (std::size_t i = 0; i < dp[k].size(); ++i) dp[k][i] = {0.2 * static_cast<double>(i), -1, -1};
        };
        bool open = false;
        for (std::size_t k = 0; k < N; ++k) {
            const bool ok = r.steps[k].edge >= 0 && !lanes[k].empty();
            if (!ok) {
                if (open) close(k0, k);
                open = false;
                continue;
            }
            if (!open) {
                start(k);
                k0 = k;
                open = true;
                continue;
            }
            const int cl = r.steps[k].fwd ? edge(k).a : edge(k).b;
            const int pc = r.steps[k - 1].fwd ? edge(k - 1).b : edge(k - 1).a;
            bool any = false;
            if (cl == pc)
                for (std::size_t i = 0; i < lanes[k - 1].size(); ++i) {
                    const double base = dp[k - 1][i].cost;
                    if (base > 1e17) continue;
                    std::vector<int> arrive;
                    if (net.clusters[static_cast<std::size_t>(cl)].joint) {
                        // straight on into the next street: the lane that lies nearest
                        int b = lanes[k][0];
                        const double x = sli[k - 1][static_cast<std::size_t>(lanes[k - 1][i])].x * (r.steps[k - 1].fwd == r.steps[k].fwd ? 1 : -1);
                        for (const int q : lanes[k])
                            if (std::fabs(sli[k][static_cast<std::size_t>(q)].x - x) < std::fabs(sli[k][static_cast<std::size_t>(b)].x - x)) b = q;
                        arrive.push_back(b);
                    } else {
                        int tl = -1;
                        if (!through(cl, end_id(k - 1, true), lanes[k - 1][i], end_id(k, false), &tl).empty()) arrive.push_back(tl);
                    }
                    for (const int a : arrive)
                        for (std::size_t j = 0; j < lanes[k].size(); ++j) {
                            // (one lane over at each joint of its splines: the game joins no two lanes further apart)
                            const int over = lanes_over(k, a, lanes[k][j]);
                            const int joints = static_cast<int>(edge(k).pieces.size()) - 1;
                            const double cost = base + 0.2 * static_cast<double>(j) + 3.0 * over + 6.0 * (std::max)(0, over - joints);
                            if (cost < dp[k][j].cost) dp[k][j] = {cost, static_cast<int>(i), a}, any = true;
                        }
                }
            if (!any) {
                broken.insert(cl);
                std::string why = " [from " + std::to_string(end_id(k - 1, true)) + " lanes";
                for (const int q : lanes[k - 1]) why += " " + std::to_string(q);
                why += " to " + std::to_string(end_id(k, false)) + " lanes";
                for (const int q : lanes[k]) why += " " + std::to_string(q);
                why += " links";
                for (const auto& h : made[static_cast<std::size_t>(cl)].hops)
                    if ((h.first && h.from_spline == end_id(k - 1, true)) || h.to_spline == end_id(k, false))
                        why += " " + std::to_string(h.from_spline) + ":" + std::to_string(h.from_sli) + ">" + std::to_string(h.to_spline) + ":" + std::to_string(h.to_sli);
                log::warn("routegen: no way at crossing " + std::to_string(cl) + " (" + edge(k - 1).name + " -> " + edge(k).name + ")" + why + "] of " + r.v.name + " at " + std::to_string(net.clusters[static_cast<std::size_t>(cl)].c.x) + "," + std::to_string(net.clusters[static_cast<std::size_t>(cl)].c.y) + " kept apart " + std::to_string(cl != pc));

                close(k0, k);
                start(k);
                k0 = k;
            }
        }
        if (open) close(k0, N);
        for (std::size_t k = 0; k < N && spans.size() > 1 && !r.nearby; ++k) { // (where it is cut)
            if (r.steps[k].edge >= 0 && !lanes[k].empty()) continue;
            const int e = r.steps[k].edge;
            log::warn("routegen: " + r.v.name + " cut at step " + std::to_string(k) + " of " + std::to_string(N) +
                      (e < 0 ? std::string(", off the streets") : ", no lane its way in " + edge(k).name + " (" + edge(k).highway + ") oneway " + std::to_string(edge(k).oneway) + " fwd " + std::to_string(r.steps[k].fwd) +
                                " at " + std::to_string(edge(k).pts.front().x) + "," + std::to_string(edge(k).pts.front().y)));
        }
        const Span* longest = nullptr;
        int best_n = 1;
        std::vector<const Span*> parts; // a line's own way that is cut somewhere: all it has, one trip after the other
        for (const auto& s : spans) {
            int n = 0;
            for (const auto& [st, id] : r.stops) n += static_cast<std::size_t>(st) >= s.a && static_cast<std::size_t>(st) < s.b;
            if (n > best_n) best_n = n, longest = &s;
            if (n > 1) parts.push_back(&s);
        }
        if (!longest) continue;
        if (r.nearby || r.depot) parts = {longest};
        int part_before = -1; // the trip of the part before this one
        for (const Span* best : parts) {

        tt::Track tr;
        const std::string line = file_stem(r.v.ref.empty() ? r.v.name : r.v.ref, 16);
        std::string base = line + "_" + file_stem(r.v.to.empty() ? "r" + std::to_string(trips_of[line].size() + 1) : r.v.to, 24);
        std::string nm = base;
        for (int i = 2; !names.insert(nm).second; ++i) nm = base + "_" + std::to_string(i);
        tr.name = nm;
        tr.path = d.root / (nm + ".ttr");
        tt::Trip tp;
        tp.name = nm;
        tp.path = d.root / (nm + ".ttp");
        tp.track_name = nm;
        tp.line = game_name(r.v.ref.empty() ? line : r.v.ref);
        tp.track_index = static_cast<std::int32_t>(d.tracks.size());
        double total = 0;
        auto entry = [&](std::int32_t id, int path, double l) {
            tt::TrackEntry e;
            e.id = id;
            e.path_index = path;
            e.tile_index = tile_index_of(id); // (openOMSI finds the lane by it: without one the trip has no way)
            if (const auto at = first_path.find(id); at != first_path.end()) e.internal_path_no = at->second + path;
            e.length = static_cast<float>(l);
            tr.entries.push_back(e);
            total += l;
        };
        std::size_t next_stop = 0;
        std::vector<int> at_stop;
        while (next_stop < r.stops.size() && static_cast<std::size_t>(r.stops[next_stop].first) < best->a) ++next_stop;
        for (std::size_t k = best->a; k < best->b; ++k) {
            const auto& e = edge(k);
            const bool fwd = r.steps[k].fwd;
            const int ln = best->lane[k - best->a], li = best->lane_in[k - best->a];
            if (k > best->a) {
                const int cl = fwd ? e.a : e.b;
                if (!net.clusters[static_cast<std::size_t>(cl)].joint) {
                    int tl = -1;
                    const auto hops = through(cl, end_id(k - 1, true), best->lane[k - 1 - best->a], end_id(k, false), &tl);
                    for (const auto* h : hops) entry(made[static_cast<std::size_t>(cl)].object, h->index, h->len);
                }
            }
            double s = 0;
            const std::size_t P = e.pieces.size();
            int at_lane = li;
            for (std::size_t i = 0; i < P; ++i) {
                const auto& pc = e.pieces[fwd ? i : P - 1 - i];
                const double before = total;
                if (i > 0 || P == 1) at_lane = i + 1 == P ? ln : next_lane(k, at_lane, ln);
                entry(pc.id, at_lane, pc.length);
                while (next_stop < r.stops.size() && static_cast<std::size_t>(r.stops[next_stop].first) == k) {
                    const Stop& st = stops[static_cast<std::size_t>(r.stops[next_stop].second)];
                    if (st.s > s + pc.length + 1e-3 && i + 1 < P) break;
                    tt::TripStation ts;
                    ts.object_id = st.id;
                    ts.track_entry_index = static_cast<std::int32_t>(tr.entries.size()); // (counted from 1)
                    ts.name = game_name(st.name);
                    ts.tile_index = tile_index_of(st.id) >= 0 ? tile_index_of(st.id) : cfg_place[st.tile];
                    const double in = (std::clamp)(st.s - s, 0.0, pc.length);
                    ts.f1 = static_cast<float>(before + in);
                    ts.f2 = static_cast<float>(in);
                    tp.stations.push_back(std::move(ts));
                    at_stop.push_back(next_stop < r.stops_at.size() ? r.stops_at[next_stop] : -1);
                    ++next_stop;
                }
                s += pc.length;
            }
        }
        if (tp.stations.size() < 2 || (r.depot && best->b - best->a != N)) continue;
        tp.terminus = !r.v.turn.empty() ? game_name(r.v.turn) : best != parts.back() ? game_name(stops[static_cast<std::size_t>(r.stops.back().second)].name) : tp.stations.back().name;
        tt::TripProfile pf;
        pf.name = "standard";
        // 21 km/h between stops and 20 s at each
        const double mins = (std::max)(3.0, std::round(total / 350.0 + static_cast<double>(tp.stations.size()) / 3.0));
        pf.minutes = static_cast<float>(mins);
        tp.profiles.push_back(pf);
        if (r.depot) {
            (r.depot == 1 ? way[r.yard].out : way[r.yard].home).emplace(r.depot == 1 ? tp.stations.back().object_id : tp.stations.front().object_id, static_cast<int>(d.trips.size()));
            d.tracks.push_back(std::move(tr));
            d.trips.push_back(std::move(tp));
            continue;
        }
        begins[static_cast<int>(d.trips.size())] = stops[static_cast<std::size_t>(r.stops.front().second)].id;
        trips_of[line].push_back(static_cast<int>(d.trips.size()));
        minutes[line].push_back(mins);
        if (const auto t = times.find(path_utf8(r.v.gtfs_zip.empty() ? opt.gtfs_zip : r.v.gtfs_zip) + "|" + r.v.gtfs_shape); t != times.end() && !t->second.v.empty() && !r.v.gtfs_shape.empty()) {
            Real q;
            q.t = t->second;
            q.a = net.clusters[static_cast<std::size_t>(r.steps[best->a].fwd ? edge(best->a).a : edge(best->a).b)].c;
            q.b = net.clusters[static_cast<std::size_t>(r.steps[best->b - 1].fwd ? edge(best->b - 1).b : edge(best->b - 1).a)].c;
            double before = r.before;
            for (std::size_t k = 0; k < best->a; ++k)
                if (r.steps[k].edge >= 0) before += edge(k).length;
            const double whole = (std::max)({r.whole, before + total, 1.0});
            const double part = total / whole > 0.93 ? 1.0 : total / whole, lead = part == 1.0 ? 0.0 : before / whole;
            for (auto& x : q.t.v) {
                x.at += static_cast<int>(x.run * lead);
                for (; x.at >= 86400; x.at -= 86400) x.days = ((x.days << 1) | (x.days >> 6)) & 0x7F;
                x.run = (std::max)(60, static_cast<int>(x.run * part));
            }
            std::sort(q.t.v.begin(), q.t.v.end(), [](const Departure& x, const Departure& y) { return std::tie(x.at, x.run, x.days) < std::tie(y.at, y.run, y.days); });
            if (r.crossing) { // (a corner crossed: not each of the hundreds of buses of the day)
                std::array<int, 7> had;
                had.fill(-100000);
                for (auto& x : q.t.v)
                    for (int d = 0; d < 7; ++d)
                        if (x.days >> d & 1) (x.at - had[static_cast<std::size_t>(d)] < 600 ? x.days &= ~(1 << d) : had[static_cast<std::size_t>(d)] = x.at);
                std::erase_if(q.t.v, [](const Departure& x) { return !x.days; });
            }
            // how long it takes changes along the day: a profile for each, some ten of them
            int lo = INT_MAX, hi = 0;
            for (const auto& x : q.t.v) lo = (std::min)(lo, x.run), hi = (std::max)(hi, x.run);
            const int step = (std::max)(60, (hi - lo) / 10 / 60 * 60);
            tp.profiles.clear();
            for (auto& x : q.t.v) {
                const int m = (std::max)(1, (x.run + step / 2) / step * step / 60);
                if (std::find(q.minutes.begin(), q.minutes.end(), m) == q.minutes.end()) {
                    q.minutes.push_back(m);
                    tt::TripProfile p;
                    p.name = q.minutes.size() == 1 ? "standard" : std::to_string(m) + "min";
                    p.minutes = static_cast<float>(m);
                    tp.profiles.push_back(p);
                }
                x.run = m * 60;
            }
            real.emplace(static_cast<int>(d.trips.size()), std::move(q));
        }
        // when it is at each stop, as the agency has it: stretched to each profile's length
        if (at_stop.size() > 2 && at_stop.front() >= 0 && at_stop.back() - at_stop.front() >= 60) {
            for (auto& p : tp.profiles) {
                float was = 0;
                for (std::size_t i = 1; i + 1 < at_stop.size(); ++i) {
                    if (at_stop[i] < 0) continue;
                    const float m = std::round(p.minutes * 10 * static_cast<float>(at_stop[i] - at_stop.front()) / static_cast<float>(at_stop.back() - at_stop.front())) / 10;
                    if (m < was || m > p.minutes) continue;
                    p.man_dep.push_back({static_cast<std::int32_t>(i), was = m});
                }
            }
        }
        line_nearby[line] = r.nearby;
        yard_of[line] = r.yard;
        line_depot[line] = depot_of(r.v.ref, r.yard);
        line_ref[line] = r.v.ref;
        if (part_before >= 0) goes_on.insert({part_before, static_cast<int>(d.trips.size())});
        part_before = static_cast<int>(d.trips.size());
        d.tracks.push_back(std::move(tr));
        d.trips.push_back(std::move(tp));
        }
    }
    // a bus's day, from its depot and back: that of its line, or of several the one nearest to its first stop
    const bool several = std::any_of(yards.begin(), yards.end(), [](const auto& y) { return y.first > 0 && y.second.close_by; });
    const auto leave = [&](tt::Tour& t, const std::string& line) {
        int yard = yard_of[line];
        if (several && yard == 0 && !t.trips.empty()) {
            const auto trip = std::find_if(d.trips.begin(), d.trips.end(), [&](const tt::Trip& x) { return x.name == t.trips.front().trip_name; });
            const std::int32_t id = trip == d.trips.end() || trip->stations.empty() ? -1 : trip->stations.front().object_id;
            if (id >= 0) {
                const auto its = [&](int y) { return yards.at(y).refs.count(line_ref[line]) > 0; };
                int y = yard_near(id, [&](int q) { return its(q) && (way[q].out.count(id) > 0 || yards.at(q).here.count(id) > 0); });
                if (y < 0 && !way[0].out.count(id)) y = yard_near(id, its);
                if (const auto b = begins.find(static_cast<int>(trip - d.trips.begin())); y < 0 && !way[0].out.count(id) && b != begins.end()) y = yard_near(b->second, its);
                if (y > 0) yard = y, t.depot_name = depot_of(line_ref[line], y);
            }
        }
        from_depot(d, t, way[yard]);
    };
    std::set<std::int32_t> listed;
    for (const auto& s : stops) {
        if (s.start_only) continue;
        tt::BusstopListEntry b;
        b.name = game_name(s.name);
        b.tile_index = tile_index_of(s.id) >= 0 ? tile_index_of(s.id) : cfg_place[s.tile];
        b.object_id = s.id;
        if (listed.insert(s.id).second) d.busstops.push_back(std::move(b));
    }
    for (const auto& [line, trips] : trips_of) {
        tt::Line l;
        l.name = line;
        l.path = d.root / (line + ".ttl");
        l.user_allowed = true;
        l.priority = 1;
        const int hw = (std::max)(3, line_nearby[line] ? (std::max)(20, opt.headway_min) : opt.headway_min);
        std::vector<int> timed, rest;
        for (const int t : trips) (real.count(t) ? timed : rest).push_back(t);
        int num = 1;
        if (!timed.empty()) {
            std::vector<const LineTimes*> of;
            for (const int t : timed) of.push_back(&real.at(t).t);
            const auto near_ = [&](int a, int b) { return len(real.at(timed[static_cast<std::size_t>(a)]).b - real.at(timed[static_cast<std::size_t>(b)]).a) < 500; };
            const auto follows = [&](int a, int b) {
                if (goes_on.count({timed[static_cast<std::size_t>(a)], timed[static_cast<std::size_t>(b)]})) return true;
                if (near_(a, b)) return true;
                if (a != b) return false;
                for (std::size_t c = 0; c < timed.size(); ++c)
                    if (near_(a, static_cast<int>(c))) return false;
                return true; // (nothing goes back from there on this map: the same way again)
            };
            for (const int days : day_kinds(of)) {
                const int mask = (days & 0x7F) | (days & 0x40 ? 0x80 : 0) | 0x300; // (holidays as Sundays)
                const auto part = [&](int a, int b) { return goes_on.count({timed[static_cast<std::size_t>(a)], timed[static_cast<std::size_t>(b)]}) > 0; };
                for (const auto& bus : plan_tours(of, std::countr_zero(static_cast<unsigned>(days)), follows, line_nearby[line] ? 86400 : 5400, part)) {
                    int free = 0; // (the parts of a way follow each other to the minute)
                    tt::Tour t;
                    t.number = std::to_string(num++);
                    t.depot_name = line_depot[line];
                    t.day_mask = mask;
                    for (const auto& leg : bus) {
                        const auto& q = real.at(timed[static_cast<std::size_t>(leg.trip)]);
                        const auto& x = q.t.v[static_cast<std::size_t>(leg.departure)];
                        const auto prof = std::find(q.minutes.begin(), q.minutes.end(), x.run / 60) - q.minutes.begin();
                        t.trips.push_back({d.trips[static_cast<std::size_t>(timed[static_cast<std::size_t>(leg.trip)])].name, static_cast<std::int32_t>(prof), static_cast<float>((std::max)(x.at / 60, free))});
                        free = (std::max)(x.at / 60, free) + x.run / 60;
                    }
                    if (!line_nearby[line]) leave(t, line);
                    l.tours.push_back(std::move(t));
                }
            }
            if (rest.empty()) {
                d.lines.push_back(std::move(l));
                continue;
            }
        }
        const auto& mm = minutes[line];
        const double from = opt.first_hour * 60.0, to = opt.last_hour * 60.0;
        const bool pair = timed.empty() && trips.size() >= 2 && !line_nearby[line]; // (another line's stretches do not follow one on another)
        const bool cut = !line_nearby[line] && timed.empty() && std::any_of(trips.begin(), trips.end(), [&](int t) { return std::any_of(goes_on.begin(), goes_on.end(), [&](const auto& g) { return g.first == t; }); });
        if (cut) { // all of its trips, one after the other
            double lap = 0;
            for (std::size_t i = 0; i < trips.size(); ++i) lap += mm[i] + (i + 1 < trips.size() && goes_on.count({trips[i], trips[i + 1]}) ? 0.0 : 5.0);
            const int buses = (std::max)(1, static_cast<int>(std::ceil(lap / hw)));
            for (int b = 0; b < buses; ++b) {
                tt::Tour t;
                t.number = std::to_string(num++);
                t.depot_name = line_depot[line];
                for (double at = from + b * hw; at < to; at += (std::max)(lap, buses * static_cast<double>(hw))) {
                    double x = at;
                    for (std::size_t i = 0; i < trips.size(); ++i) {
                        t.trips.push_back({d.trips[static_cast<std::size_t>(trips[i])].name, 0, static_cast<float>(std::floor(x))});
                        x += mm[i] + (i + 1 < trips.size() && goes_on.count({trips[i], trips[i + 1]}) ? 0.0 : 5.0);
                    }
                }
                leave(t, line);
                l.tours.push_back(std::move(t));
            }
        } else if (pair) {
            // there and back again, 5 minutes at each end
            const double lap = mm[0] + mm[1] + 10.0;
            const int buses = (std::max)(1, static_cast<int>(std::ceil(lap / hw)));
            const double real = lap > buses * hw ? lap : buses * static_cast<double>(hw);
            for (int b = 0; b < buses; ++b) {
                tt::Tour t;
                t.number = std::to_string(num++);
                t.depot_name = line_depot[line];
                for (double at = from + b * hw; at < to; at += real) {
                    t.trips.push_back({d.trips[static_cast<std::size_t>(trips[0])].name, 0, static_cast<float>(std::floor(at))});
                    t.trips.push_back({d.trips[static_cast<std::size_t>(trips[1])].name, 0, static_cast<float>(std::floor(at + mm[0] + 5.0))});
                }
                if (!line_nearby[line]) leave(t, line);
                l.tours.push_back(std::move(t));
            }
        }
        for (std::size_t i = cut ? trips.size() : pair ? 2 : 0; i < trips.size(); ++i) {
            if (real.count(trips[i])) continue;
            const double off = line_nearby[line] ? static_cast<double>(hash_of(static_cast<std::int64_t>(trips[i])) % static_cast<unsigned>(hw)) : 0.0; // (not all at once)
            const int buses = (std::max)(1, static_cast<int>(std::ceil((mm[i] + 8.0) / hw)));
            for (int b = 0; b < buses; ++b) {
                tt::Tour t;
                t.number = std::to_string(num++);
                t.depot_name = line_depot[line];
                for (double at = from + off + b * hw; at < to; at += buses * static_cast<double>(hw))
                    t.trips.push_back({d.trips[static_cast<std::size_t>(trips[i])].name, 0, static_cast<float>(at)});
                if (!line_nearby[line]) leave(t, line);
                l.tours.push_back(std::move(t));
            }
        }
        d.lines.push_back(std::move(l));
    }
    // which hours they are: a line of the notes for each way chosen
    for (const auto& r : routes) {
        if (r.nearby || r.v.gtfs_shape.empty() || is_place(r.v)) continue;
        const auto t = times.find(path_utf8(r.v.gtfs_zip.empty() ? opt.gtfs_zip : r.v.gtfs_zip) + "|" + r.v.gtfs_shape);
        if (t == times.end() || t->second.v.empty()) continue;
        int n[7]{};
        for (const auto& x : t->second.v)
            for (int k = 0; k < 7; ++k) n[k] += x.days >> k & 1;
        char b[240];
        std::snprintf(b, sizeof(b), tr_lit("%s: %d salidas reales un día hábil, %d el sábado, %d el domingo"), r.v.name.c_str(), n[1], n[5], n[6]);
        std::string s = b;
        if (t->second.to.size() >= 6) s += " (" + t->second.from.substr(4, 2) + "/" + t->second.from.substr(0, 4) + ")";
        job.note(s);
    }
    write_rail_lines(d, names, first_path);
    write_trains(d, names, first_path);
    write_rail_rules();
    SetLastError(0);
    if (!tt::save_ttdata(d)) not_written("TTData");
    else if (tt::write_map_hof(map_dir, map_dir / (map_dir.filename().wstring() + L".hof")))
        job.note(tr_lit("Se creó el archivo .hof del mapa (destinos y paradas): copialo a la carpeta de tu bus."));
    if (!broken.empty()) {
        char b[200];
        std::snprintf(b, sizeof(b), tr_lit("En %d cruces la línea no encontró por dónde seguir: el viaje usa el tramo más largo."), static_cast<int>(broken.size()));
        job.note(b);
    }
    const int nl = static_cast<int>(d.lines.size());
    job.edit([&](Snapshot& s) { s.lines = nl; });
    log::info("routegen timetable: tracks " + std::to_string(d.tracks.size()) + " trips " + std::to_string(d.trips.size()) + " lines " +
              std::to_string(nl) + " broken " + std::to_string(broken.size()));
}

void Gen::write_ai() {
    std::ofstream f(map_dir / "ailists.cfg", std::ios::binary | std::ios::trunc);
    std::error_code ec;
    f << "[aigroup_2]\r\nNormalCars\r\n\r\n";
    static const std::pair<const char*, int> kCars[] = {{"vehicles\\VW_Golf_2\\AI_VW_Golf_2.bus", 70}, {"vehicles\\MB_W123_230E\\AI_mb_w123_230e.bus", 50},
                                                        {"vehicles\\MAN_F90\\AI_MAN_F90_Wechselbruecke.bus", 20}, {"vehicles\\MB_W123_230E\\AI_mb_w123_230e_cab.bus", 10},
                                                        {"vehicles\\VW_T3\\VW_T3_Van.ovh", 10}, {"vehicles\\VW_T3\\VW_T3_Transporter.ovh", 10},
                                                        {"vehicles\\Opel_Manta_B\\ai_opel_manta_b.ovh", 10}, {"vehicles\\Citr_BX\\BX.ovh", 40},
                                                        {"vehicles\\MB_T1\\ai_mb_t1_kasten.ovh", 10}};
    for (const auto& [p, n] : kCars)
        if (fs::exists(opt.omsi_root / p, ec)) f << p << "\t" << n << "\r\n";
    f << "[end]\r\n\r\n";
    // one depot per kind of bus; every tour of the timetable names its line's
    int fleet = 0;
    for (const auto& d : depots()) {
        f << "\r\n[aigroup_depot]\r\n" << to_ansi(d.name) << "\r\nGrundorf\r\n\r\n\r\n[aigroup_depot_typgroup_2]\r\n" << to_ansi(d.bus) << "\r\n";
        for (int i = 0; i < 24; ++i, ++fleet) f << 2530 + fleet << "\tGRN-V " << 30 + fleet << "\r\n";
        f << "[end]\r\n\r\n";
    }
    f.close();
    if (!opt.ai_map.empty()) {
        auto bus = opt.bus;
        std::replace(bus.begin(), bus.end(), '/', '\\');
        if (!use_ai_source(map_dir, opt.omsi_root, {opt.ai_map, opt.ai_depot}, to_ansi(bus))) job.note(tr_lit("Del mapa elegido no hay autos ni buses instalados: quedan los de siempre."));
    }
    write_train_groups();
    std::ofstream g(map_dir / "unsched_vehgroups.txt", std::ios::binary | std::ios::trunc);
    g << "\tUnscheduled Vehicle Group (UVG)\r\n\r\n[group]\r\nNormalCars\r\n1\r\n\r\n";
    // How much traffic by the hour. A city's network has many times the lanes of Grundorf's: its curve (1.5 at the
    // rush hours) filled the streets with 480 vehicles and the game with them.
    std::ofstream d(map_dir / "unsched_trafficdens.txt", std::ios::binary | std::ios::trunc);
    d << "\t[group]\r\n\t<aigroup-name>\r\n\t<density factor>\r\n\r\n[group]\r\nNormalCars\r\n1\r\n\r\n[set_day_of_week]\r\n0\r\n";
    constexpr std::pair<double, double> kDay[] = {{0, 0.1}, {4, 0.05}, {6, 0.35}, {7.5, 0.6}, {9.5, 0.45}, {15, 0.45}, {17.5, 0.6}, {20, 0.35}, {24, 0.1}};
    for (const auto& [h, v] : kDay) d << "\r\n[trafficdensity]\r\n" << h << "\r\n" << v << "\r\n";
}

void Gen::send_strays(map::MapTileData& t) {
    std::lock_guard<std::mutex> lk(stray_mu);
    std::erase_if(t.objects, [&](map::MapObjectInst& o) {
        if (is_abs(o.sco_path)) return false;
        const V2d p = fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y);
        TileKey to;
        fr.tile_of(p, to.first, to.second);
        if (to == TileKey{t.grid_x, t.grid_y}) return false;
        if (!tile_order.count(to)) return true; // (past the end of the map)
        const V2d q = fr.to_file(p, to.first, to.second);
        o.position.x = static_cast<float>(q.x);
        o.position.y = static_cast<float>(q.y);
        strays[to].push_back(std::move(o));
        return true;
    });
    // those that have come here by now
    if (const auto it = strays.find({t.grid_x, t.grid_y}); it != strays.end()) {
        for (auto& o : it->second) t.objects.push_back(std::move(o));
        strays.erase(it);
    }
}

// Those that came after their tile was written.
void Gen::place_strays(const fs::path& dir) {
    for (auto& [k, list] : strays) {
        const auto p = dir / ("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map");
        map::invalidate_map_tile_cache(p);
        auto t = map::load_map_tile(p, opt.omsi_root);
        if (!t) continue;
        for (auto& o : list) t->objects.push_back(std::move(o));
        note_tile(*t);
        (void)map::write_tile_map_file(p, *t, opt.omsi_root);
        map::invalidate_map_tile_cache(p);
    }
    strays.clear();
}

void Gen::patch_global() {
    const auto cfg = map_dir / "global.cfg";
    std::ifstream in(cfg, std::ios::binary);
    std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    ground_layers(raw);
    real_grass(raw);
    if (left_hand) (void)mark_left_hand(raw);
    const bool u16 = raw.size() > 1 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE;
    std::wstring t;
#ifdef _WIN32
    if (u16) t.assign(reinterpret_cast<const wchar_t*>(raw.data() + 2), (raw.size() - 2) / 2);
#else // (Android: wchar_t has four bytes there)
    if (u16)
        for (std::size_t i = 2; i + 1 < raw.size(); i += 2) t += static_cast<wchar_t>(static_cast<unsigned char>(raw[i]) | static_cast<unsigned char>(raw[i + 1]) << 8);
#endif
    else t.assign(raw.begin(), raw.end());
    auto set_after = [&](const std::wstring& key, const std::wstring& v) {
        auto at = t.find(key);
        if (at == std::wstring::npos) return;
        at = t.find(L'\n', at);
        if (at == std::wstring::npos) return;
        const auto e = t.find_first_of(L"\r\n", at + 1);
        t.replace(at + 1, (e == std::wstring::npos ? t.size() : e) - at - 1, v);
    };
    set_after(L"[standarddepot]", L"Busses");
    // the map opens where the line starts (the template's own tile is not on this map)
    if (const auto at = t.find(L"[mapcam]"); at != std::wstring::npos && !tiles.empty()) {
        std::size_t p = t.find(L'\n', at);
        const std::wstring v[5] = {std::to_wstring(tiles[0].first), std::to_wstring(tiles[0].second), L"250", {}, L"250"};
        for (int i = 0; i < 5 && p != std::wstring::npos; ++i) {
            const auto e = t.find_first_of(L"\r\n", p + 1);
            if (e == std::wstring::npos) break;
            if (!v[i].empty()) t.replace(p + 1, e - p - 1, v[i]);
            p = t.find(L'\n', p + 1);
        }
    }
    set_after(L"[NextIDCode]", std::to_wstring(id_ceiling));
    std::ofstream o(cfg, std::ios::binary | std::ios::trunc);
    if (u16) {
        o.write("\xFF\xFE", 2);
#ifdef _WIN32
        o.write(reinterpret_cast<const char*>(t.data()), static_cast<std::streamsize>(t.size() * 2));
#else
        for (const wchar_t c : t) o.put(static_cast<char>(c & 255)), o.put(static_cast<char>(c >> 8 & 255));
#endif
    } else {
        for (const wchar_t c : t) o.put(static_cast<char>(c));
    }
}

// a file of the map that could not be written: the first ones by name, and why Windows says so
void Gen::not_written(const std::string& name) {
    const DWORD code = GetLastError();
    std::lock_guard<std::mutex> lk(unwritten_mu);
    if (why_unwritten.empty()) {
        wchar_t w[400]{};
        if (code) FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, w, 399, nullptr);
        std::wstring s = w;
        while (!s.empty() && (s.back() <= L' ' || s.back() == L'.')) s.pop_back();
        why_unwritten = s.empty() ? name : name + ": " + path_utf8(fs::path(s));
    }
    if (++n_unwritten <= 3) job.note(std::string(tr_lit("No se pudo escribir ")) + name);
    log::warn("routegen: not written: " + name + ", error " + std::to_string(code));
}

bool Gen::run() {
    const auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    auto fail = [&](const std::string& e) {
        if (!job.cancelled())
            job.edit([&](Snapshot& s) {
                s.failed = true;
                s.error = e;
            });
        return false;
    };
    if (const char* v = std::getenv("OMSI_CROSS_DUMP"); v && *v) {
        case_dir = v;
    }
    cross_only = std::getenv("OMSI_CROSS_ONLY") != nullptr;
    const std::string stem = folder_stem(opt.folder, opt.omsi_root);
    const bool aside = !aside_lib.empty();
    const std::string lib = aside ? aside_lib : "feditor_" + stem;
    map_dir = (aside ? aside_root : opt.omsi_root) / "maps" / fs::u8path(opt.folder);
    lib_dir = opt.omsi_root / "Splines" / lib;
    sco_dir = opt.omsi_root / "Sceneryobjects" / lib;
    const fs::path cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;

    {
        std::error_code xec; // (before anything is downloaded)
        if (fs::exists(map_dir, xec)) return fail(tr_lit("Ya existe un mapa con ese nombre de carpeta"));
    }
    if (!load_routes()) return fail(tr_lit("No se pudo bajar ningún recorrido con calles"));
    find_country();
    plan_tiles();
    if (tiles.empty()) return fail(tr_lit("El recorrido está vacío"));
    job.edit([&](Snapshot& s) { s.tiles_total = static_cast<int>(tiles.size()); });

    // streets, houses, trees: one box per tile of the route, a corridor wide
    std::vector<Box> boxes;
    for (const auto& k : tiles) {
        const V2d o = fr.tile_origin(k.first, k.second);
        Box b;
        fr.to_latlon(o, b.s, b.w);
        fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.n, b.e);
        boxes.push_back(b);
    }
    if (hong_kong && opt.buildings && opt.hk_3d_buildings) load_hk_buildings(boxes);
    std::string err;
    // streets, heights and aerials come from different servers: all three at once
    dem = std::make_unique<Dem>(cache / "dem", opt.own_ground, opt.world_ground);
    for (const auto& k : tiles) {
        const V2d o = fr.tile_origin(k.first, k.second);
        for (double y = -200; y <= fr.tile_span() + 200; y += 200)
            for (double x = -200; x <= fr.tile_span() + 200; x += 200) {
                double la = 0, lo = 0;
                fr.to_latlon({o.x + x, o.y + y}, la, lo);
                dem->need(la, lo);
            }
        aerial[k]; // (the slots exist before the threads fill them)
    }
    auto kept_photo = [&](TileKey k) -> fs::path {
        if (const auto it = own_photos.find(k); it != own_photos.end()) return it->second;
        return cache / "aerial" / aerial_file(k.first, k.second, opt);
    };
    if (opt.aerials) photo_file = kept_photo;
    std::atomic<int> q_done{0}, q_all{0}, dems{-1}, got{0}, tried{0};
    std::mutex st_mu;
    auto tell = [&] {
        std::lock_guard<std::mutex> lk(st_mu);
        char st[200];
        std::snprintf(st, sizeof(st), tr_lit("Bajando datos: calles %d/%d · fotos %d/%d · alturas %s"), q_done.load(), q_all.load(), tried.load(),
                      static_cast<int>(tiles.size()), dems.load() < 0 ? "..." : dems.load() ? "OK" : tr_lit("sin datos"));
        job.set(st);
    };
    q_all = static_cast<int>((boxes.size() + 5) / 6);
    tell();
    auto f_osm = std::async(std::launch::async, [&] {
        const bool ok = fetch_features(boxes, osm, cache, err, job, [&](int a, int b) {
            q_done = a;
            q_all = b;
            tell();
        });
        log::info("routegen: streets " + std::to_string(secs()) + " s");
        return ok;
    });
    auto f_dem = std::async(std::launch::async, [&] {
        dems = dem->load(job);
        prepare_heights();
        tell();
        log::info("routegen: heights " + std::to_string(secs()) + " s");
    });
    auto f_photo = std::async(std::launch::async, [&] {
        parallel(static_cast<int>(tiles.size()), 10, job, [&](int i) {
            const auto k = tiles[static_cast<std::size_t>(i)];
            const V2d o = fr.tile_origin(k.first, k.second);
            map::TileWgs84Bounds b;
            fr.to_latlon(o, b.south, b.west);
            fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.north, b.east);
            std::error_code ec;
            const fs::path kept = kept_photo(k);
            fs::create_directories(kept.parent_path(), ec);
            const auto side = static_cast<float>(fr.tile_span() * fr.scale(k.second));
            if (!fs::exists(kept, ec))
                for (int n = 0; n < 2; ++n)
                    if (map::download_tile_aerial_satellite(opt.satellite, b, side, opt.aerial_px, kept, photo_key).ok) break;
            if (fs::exists(kept, ec)) {
                auto& im = aerial.find(k)->second;
                im = half_image(load_image(kept)); // (whole again, a tile at a time, for its crossings)
                if (im.ok()) ++got;
            }
            ++tried;
            tell();
        });
        log::info("routegen: photos " + std::to_string(secs()) + " s");
    });
    auto f_leaves = std::async(std::launch::async, [&] { fetch_leaves(boxes, cache); });
    const bool streets_ok = f_osm.get();
    f_dem.get();
    land_up = raw_height({0, 0});
    f_photo.get();
    f_leaves.get();
    if (job.cancelled()) return false;
    if (!streets_ok) return fail(err.empty() ? tr_lit("OpenStreetMap no respondió; probá de nuevo en un rato") : err);
    if (dems <= 0) return fail(tr_lit("No se pudieron bajar las alturas; probá de nuevo en un rato")); // (all of it flat at 0: no)
    if (!gtfs_shapes.empty() && !match_gtfs()) return fail(tr_lit("El recorrido no coincide con las calles del mapa"));
    log::info("routegen: data " + std::to_string(secs()) + " s");
    apply_edits(osm, opt.edits, left_hand); // (once: from here on the streets are as the preview showed them)
    {
        std::vector<std::vector<std::int64_t>> lines;
        for (auto& r : routes) lines.push_back(r.rail ? std::vector<std::int64_t>{} : std::move(r.nodes));
        std::vector<std::vector<V2d>> ways;
        for (const auto& l : lines) {
            ways.emplace_back();
            for (const auto n : l)
                if (const auto q = osm.nodes.find(n); q != osm.nodes.end()) ways.back().push_back(fr.to_plane(q->second.lat, q->second.lon));
        }
        // (kept with the map: one made before is not given them when it is enlarged)
        if (const int k = add_stop_bays(opt.edits, mapped_stop_bays(osm, fr, ways, left_hand)); k > 0) log::info("routegen: bus bays: " + std::to_string(k) + " mapped on their stops");
        cut_street_bays(lines);
        for (std::size_t i = 0; i < routes.size(); ++i)
            if (!routes[i].rail) routes[i].nodes = std::move(lines[i]);
    }
    find_under();

    // the map itself, every tile already in it (the editor and OMSI can open it from the first one on)
    job.set(tr_lit("Creando el mapa"));
    if (!cross_only) {
        map::NewMapOptions o;
        o.folder = opt.folder;
        o.friendly = opt.friendly;
        if (aside) o.into = map_dir.parent_path();
        o.here = part;
        o.description = std::string(tr_lit("Generado por Feditor. Datos: © OpenStreetMap contributors (ODbL).")) + (opt.buildings ? " Overture Maps Foundation, Microsoft, Google Open Buildings, Esri, GlobalBuildingAtlas (CC BY-NC 4.0)." : "") + (opt.buildings && opt.decor > 0 ? " Places: Overture Maps Foundation (Meta, Microsoft, Foursquare, AllThePlaces)." : "") + (dem->fine() ? " Mapterhorn (mapterhorn.com/attribution)." : "") + (leaves.empty() ? "" : " Canopy heights: CHMv2, Meta and World Resources Institute (CC BY 4.0).") + "\n" + routes[0].v.name;
        o.world_coordinates = true;
        if (const auto at = o.description.find('\n'); dem->world() || opt.decor > 0) // (heights and land cover of the whole world: dem_world.hpp, land_cover.hpp)
            o.description.insert(at, std::string(dem->world() ? " Mapterhorn (mapterhorn.com/attribution)." : "") + (opt.decor > 0 ? " ESA WorldCover 2021 (CC BY 4.0)." : ""));
        if (!hk_buildings.empty()) o.description.insert((std::min)(o.description.find('\n'), o.description.size()), " Hong Kong 3D buildings: Government of the HKSAR, Lands Department, Open3Dhk (3d.map.gov.hk).");
        const V2d c = fr.tile_origin(tiles[0].first, tiles[0].second) + V2d{fr.tile_span() * 0.5, fr.tile_span() * 0.5};
        fr.to_latlon(c, o.lat, o.lon);
        std::string e;
        const auto cfg = map::create_map_from_template(opt.omsi_root, o, &e);
        if (cfg.empty()) return fail(e);
        if (!part && !aside) std::ofstream(map_dir / kHalfMade, std::ios::binary) << "Feditor\r\n"; // (run_new_map takes it away)
        patch_global();
        alone("the traffic", [&] { write_ai(); });
        auto g = map::load_global_map(cfg);
        if (!g) return fail(tr_lit("No se pudo leer el mapa recién creado"));
        global = std::move(*g);
        if (!part && !aside) job.edit([&](Snapshot& s) { s.global_cfg = cfg; });
    }
    if (job.cancelled()) return false;

    if (dems <= 0) job.note(tr_lit("Sin datos de altura: el terreno queda plano"));
    if (dem->fine()) job.note(tr_lit("Alturas del terreno: las medidas por el propio país (Mapterhorn)"));
    std::map<TileKey, fs::path> apath;
    for (const auto& k : tiles)
        apath[k] = map::tile_aerial_jpg_path(opt.omsi_root, map_dir, map_dir / ("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map"));
    if (got == 0) job.note(tr_lit("Sin fotos satelitales: anchos y colores van por defecto"));

    job.set(tr_lit("Armando la red de calles"));
    turns = read_turn_rules(osm);
    std::function<void()> make_net, level_net;
    int rails_laid = 0;
    const auto rails = ground_rails(osm, fr, rails_laid);
    {
        std::vector<std::vector<std::int64_t>> rn;
        for (const auto& r : routes) rn.push_back(r.nodes);
        std::map<std::pair<std::int64_t, std::int64_t>, double> wide; // (measured once: the network is made again where crossings are taken apart)
        make_net = [&, rn, wide]() mutable {
            net = build_network(osm, fr, rn, opt.only_route ? -1.0 : opt.corridor_m, left_hand, [&](const Edge& e) {
                const auto [it, fresh] = wide.try_emplace({e.osm.front(), e.osm.back()}, 0.0);
                if (fresh) it->second = measure(e);
                return it->second;
            }, apart, [&](V2d p) { return tile_near(p, nullptr, 20); }, &road);
            set_mouths();
            level_net();
        };
    }
    level_net = [&] {
        net.rails_laid = rails_laid;
        const auto bed = at_the_rails(rails); // (the ground, and the railway's height where a street crosses one)
        solve_levels(net, bed, to_pass_over(rails));
        lay_pieces(net, bed);
        trim_to_map();
    };
    make_net();
    alone("decoration", [&] { fetch_decor(); });
    alone("street things", [&] { fetch_things(); });
    fetch_houses(); // (in the background, while the crossings are arranged)
    sample_palette();
    write_library();
    log::info("routegen: streets laid " + std::to_string(secs()) + " s");
    if (const auto key = net_key(); net_before(key)) {
        make_net();
        log::info("routegen: crossings arranged as last time: " + std::to_string(apart.size()) + " apart, " + std::to_string(mouths.size()) + " mouths moved");
    } else {
        split_crossings(make_net);
        open_mouths(make_net);
        if (!job.cancelled()) keep_net(key);
    }
    inner = inner_edges(net);
    alone("the lights' places", [&] { city_lights(cache); });
    axes = signal_axes(net);
    tone_streets();
    log::info("routegen: crossings judged " + std::to_string(secs()) + " s");
    if (job.cancelled()) return false;
    {
        int up = 0, ramp = 0, low = 0, lights = 0;
        for (const auto& e : net.edges)
            for (const auto& pc : e.pieces) (pc.kind == 1 ? up : pc.kind == 2 ? ramp : pc.kind ? low : lights) += pc.kind != 0;
        for (const auto& c : net.clusters) lights += c.signals && c.edges.size() >= 3;
        // the free height where streets pass over each other, as they are laid (one along the other: where it is least)
        std::map<int, std::pair<double, std::string>> tight;
        std::set<int> all;
        for (const auto& o : net.passes) {
            if (o.low < 0) continue;
            all.insert(o.place);
            const auto &u = net.edges[static_cast<std::size_t>(o.up)], &l = net.edges[static_cast<std::size_t>(o.low)];
            const double a = o.su - u.cut_a, b = o.sl - l.cut_a;
            if (u.pieces.empty() || l.pieces.empty() || a < 0 || b < 0 || a > u.length || b > l.length) continue;
            const Spot su = spot(u, a);
            const double room = su.z - spot(l, b).z - 0.9; // (the deck)
            const auto [it, fresh] = tight.try_emplace(o.place, 1e9, std::string());
            if (room < it->second.first)
                it->second = {room, u.name + " over " + l.name + " at " + std::to_string(su.p.x) + "," + std::to_string(su.p.y)};
        }
        int low_ones = 0;
        double least = 1e9;
        for (const auto& [place, t] : tight) {
            least = (std::min)(least, t.first);
            if (t.first >= 3.75) continue; // 3.8 m, and a hair for the splines' rounding
            ++low_ones;
            log::info("routegen: only " + std::to_string(t.first) + " m free, " + t.second);
        }
        log::info("routegen: " + std::to_string(all.size()) + " places where streets pass over each other" +
                  (tight.empty() ? std::string() : ", least free height " + std::to_string(least) + " m, under 3.8 m: " + std::to_string(low_ones)) +
                  (tight.size() < all.size() ? ", not measured (in a crossing, off the map): " + std::to_string(all.size() - tight.size()) : std::string()));
        log::info("routegen: levels: " + std::to_string(up) + " deck pieces, " + std::to_string(ramp) + " ramp, " + std::to_string(low) + " sunk, " +
                  std::to_string(lights) + " crossings with lights");
        log_levels();
    }
    job.edit([&](Snapshot& s) {
        for (const auto& e : net.edges) s.streets += !e.pieces.empty();
    });
    for (auto& r : routes) {
        if (r.rail) continue;
        r.steps = steps_of(net, r.nodes);
        for (std::size_t i = 0; i + 1 < r.nodes.size(); ++i) // (what the streets lack of it, for the log)
            if (!net.seg_edge.count({r.nodes[i], r.nodes[i + 1]})) {
                std::string ways;
                double l = 0;
                for (const auto& [id, w] : osm.ways)
                    for (std::size_t k = 0; k + 1 < w.nodes.size(); ++k)
                        if (edit_seg(w.nodes[k], w.nodes[k + 1]) == edit_seg(r.nodes[i], r.nodes[i + 1]))
                            ways += " way " + std::to_string(id) + " " + tag(w.tags, "highway") + " oneway " + tag(w.tags, "oneway") + " access " + tag(w.tags, "access") + " area " + tag(w.tags, "area");
                const auto a = osm.nodes.find(r.nodes[i]), b = osm.nodes.find(r.nodes[i + 1]);
                if (a != osm.nodes.end() && b != osm.nodes.end()) l = len(fr.to_plane(a->second.lat, a->second.lon) - fr.to_plane(b->second.lat, b->second.lon));
                log::warn("routegen: " + r.v.name + ": no street from " + std::to_string(r.nodes[i]) + " to " + std::to_string(r.nodes[i + 1]) + ", " + std::to_string(static_cast<int>(l)) + " m" + ways);
            }
        for (auto& s : r.steps)
            if (s.edge >= 0 && net.edges[static_cast<std::size_t>(s.edge)].pieces.empty()) s.edge = -1;
        while (!r.steps.empty() && r.steps.back().edge < 0) r.steps.pop_back();
        while (!r.steps.empty() && r.steps.front().edge < 0) r.steps.erase(r.steps.begin());
    }
    nearby_lines();
    if (job.cancelled()) return false;
    trees.clear();
    alone("zebras", [&] { load_zebras(); });
    if (!cross_only && !std::getenv("OMSI_NO_SHARE")) share_crossings();
    write_library(); // (taking crossings apart may have left streets of a kind not written yet)
    load_areas();
    index_roads();
    find_squares();
    number_all();
    list_needs();
    made.resize(net.clusters.size());
    place_stops();
    part_bays();
    if (!cross_only) mapped_stops();
    if (!cross_only) find_stations(), add_depot();
    if (!cross_only && std::any_of(yards.begin(), yards.end(), [](const auto& y) { return y.first > 0; })) alone("the traffic", [&] { write_ai(); }); // (the groups of the depots that are there now)
    metro_on = opt.metro;
    if (!cross_only) lay_bikes(), (void)write_bike_road(), lay_rails(), (void)write_rail_road(), place_rail_stops(), plan_platforms(), plan_rail_things();
    std::future<void> picture; // the map chooser's: there before the map can be opened
    if (!cross_only) picture = std::async(std::launch::async, [this] { write_picture(); });
    log::info("routegen: network " + std::to_string(net.edges.size()) + " edges, " + std::to_string(net.clusters.size()) + " crossings, " +
              std::to_string(secs()) + " s");
    // the neighbours' heights are needed for what lies over an edge
    for (const auto& k : tiles) ground[k];
    parallel(static_cast<int>(tiles.size()), workers(), job, [&](int i) { make_ground(tiles[static_cast<std::size_t>(i)]); });
    press_ground();
    sink_water();
    press_crossings();
    plan_metro();
    plan_decor();

    std::vector<std::vector<int>> cl_of(tiles.size());
    std::map<TileKey, std::vector<std::pair<int, int>>> sp_of;
    for (std::size_t c = 0; c < net.clusters.size(); ++c) {
        TileKey k;
        fr.tile_of(net.clusters[c].c, k.first, k.second);
        if (const auto it = tile_order.find(k); it != tile_order.end()) cl_of[static_cast<std::size_t>(it->second)].push_back(static_cast<int>(c));
    }
    for (std::size_t e = 0; e < net.edges.size(); ++e)
        for (std::size_t i = 0; i < net.edges[e].pieces.size(); ++i) {
            TileKey k;
            if (!tile_near(net.edges[e].pieces[i].p, &k)) continue;
            sp_of[k].push_back({static_cast<int>(e), static_cast<int>(i)});
        }
    if (cross_only) {
        parallel(static_cast<int>(tiles.size()), workers(), job, [&](int i) {
            const auto ti = static_cast<std::size_t>(i);
            if (cl_of[ti].empty()) return;
            map::MapTileData t;
            t.grid_x = tiles[ti].first;
            t.grid_y = tiles[ti].second;
            for (const int c : cl_of[ti]) alone("a crossing", [&] { add_crossing(t, c); });
        });
        note_bus_roads();
        log::info("routegen: turns: " + std::to_string(n_cut) + " links not allowed taken out, " + std::to_string(n_added) + " ways put in, " + std::to_string(n_lost) + " not possible; crossings " + std::to_string(secs()) + " s");
        job.edit([&](Snapshot& s) { s.done = true; });
        return true;
    }
    if (picture.valid()) picture.get();
    claim_fuel();
    std::vector<map::EntryPoint> eps;
    std::mutex map_mu; // global.cfg, the entry points
    std::atomic<int> tiles_done{0};
    // A map nobody's first stop is on (a place chosen beside a railway: Kelenföld) had nowhere to start from and opened at
    // its corner: the street nearest to its middle is where the bus starts then.
    int begin_edge = -1;
    TileKey begin_tile{};
    if (!cross_only && std::none_of(routes.begin(), routes.end(), [&](const Route& r) {
            if (!r.rail_at.empty() && tile_order.count(rail_stops[static_cast<std::size_t>(r.rail_at.front())].tile)) return true;
            return !r.stops.empty() && !r.nearby && tile_order.count(stops[static_cast<std::size_t>(r.stops.front().second)].tile);
        })) {
        const bool at_place = !opt.lines.empty() && is_place(opt.lines[0]);
        const V2d middle = at_place ? fr.to_plane(opt.lines[0].lat, opt.lines[0].lon) : (fr.tile_origin(tiles[0].first, tiles[0].second) + fr.tile_origin(tiles[0].first + 1, tiles[0].second + 1)) * 0.5;
        double best = 1e18;
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const auto& e = net.edges[i];
            if (e.inner || e.old || e.tunnel || e.roundabout || e.pieces.empty() || e.length < 25 || e.highway == "service" || e.highway == "track" || e.highway == "pedestrian" || e.highway == "busway") continue;
            const V2d p = spot(e, e.length * 0.5).p;
            TileKey k;
            fr.tile_of(p, k.first, k.second);
            if (const double d = len(p - middle) * (e.length < 40 ? 1.5 : 1.0); d < best && tile_order.count(k)) best = d, begin_edge = static_cast<int>(i), begin_tile = k;
        }
    }
    job.set(tr_lit("Generando los tiles"));
    if (opt.buildings && !job.cancelled()) settle_houses(); // (it changes outlines the stops of every other tile look at)
    // every processor on a tile of its own, in the route's order: the first ones are ready first
    parallel(static_cast<int>(tiles.size()), workers(), job, [&](int tn) {
        const auto ti = static_cast<std::size_t>(tn);
        const auto k = tiles[ti];
        if (opt.aerials && !part) {
            std::error_code ec;
            const auto kept = kept_photo(k);
            fs::create_directories(apath.at(k).parent_path(), ec);
            if (fs::exists(kept, ec)) fs::copy_file(kept, apath.at(k), fs::copy_options::overwrite_existing, ec);
        }
        const auto& gr = ground.at(k);
        if (std::lock_guard<std::mutex> lk(map_mu); ti > 0) {
            (void)map::create_new_tile(global, k.first, k.second, opt.omsi_root, 0.f); // (listed once it is about to exist)
            // (who opens the map before it is finished finds it empty, but at its height: not a table with walls round it)
            const auto file = map_dir / ("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map");
            (void)map::write_terrain_heights(file, gr);
        }
        map::MapTileData t;
        t.grid_x = k.first;
        t.grid_y = k.second;
        t.has_terrain = true;
        t.path = map_dir / ("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map");
        const V2d o = fr.tile_origin(k.first, k.second);
        const auto mine = sp_of.find(k);
        if (mine != sp_of.end())
            for (const auto& [e, i] : mine->second)
            t.splines.push_back(inst_in(net.edges[static_cast<std::size_t>(e)], static_cast<std::size_t>(i), k));
        alone("bikes", [&] { put_bikes(t); });
        alone("rails", [&] { put_rails(t); });
        auto t1 = std::chrono::steady_clock::now();
        auto lap = [&](std::atomic<long long>& to) {
            const auto now = std::chrono::steady_clock::now();
            to += std::chrono::duration_cast<std::chrono::milliseconds>(now - t1).count();
            t1 = now;
        };
        {
            for (const int c : cl_of[ti]) {
                if (job.cancelled()) return;
                alone("a crossing", [&] { add_crossing(t, c); });
            }
        }
        lap(t_cross);
        alone("stops", [&] { add_stops(t); });
        alone("rail stops", [&] { add_rail_stops(t); });
        alone("tram stops", [&] { add_tram_stops(t); });
        alone("rail things", [&] { add_rail_things(t); });
        const auto enter = [&](V2d p, double ez, double hd, const std::string& name) {
            const auto id = put(t, opt.omsi_root / "Sceneryobjects" / "Generic" / "entrypoint_bus.sco", p, ez, hd, {}, 0, true);
            const auto& ob = t.objects.back();
            std::lock_guard<std::mutex> lk(map_mu);
            map::EntryPoint ep;
            ep.type = static_cast<std::int32_t>(eps.size());
            ep.id = id;
            ep.position_local = {ob.position.x, ob.position.y, static_cast<float>(ez), 1.f};
            const double a = hd * kPi / 360.0;
            ep.rotation_quat = {0.f, static_cast<float>(std::sin(a)), 0.f, static_cast<float>(std::cos(a))};
            ep.category = (std::max)(0, map::get_kachel_index_with_coord(global, k.first, k.second));
            ep.name = game_name(name);
            eps.push_back(ep);
            (void)map::save_global_entrypoints(map_dir / "global.cfg", eps);
        };
        for (const auto& r : routes)
            if (!r.rail_at.empty())
                if (const auto& s = rail_stops[static_cast<std::size_t>(r.rail_at.front())]; s.tile == k) enter(s.at.p, s.at.z + 0.2, heading_of(s.at.d), r.v.ref + " " + s.name);
        if (begin_edge >= 0 && begin_tile == k) {
            const auto& e = net.edges[static_cast<std::size_t>(begin_edge)];
            const auto at = spot(e, e.length * 0.5);
            enter(at.p + right_of(at.d) * (e.oneway ? 0.0 : left_hand ? -1.6 : 1.6), at.z + 0.2, heading_of(at.d), e.name.empty() ? std::string("Start") : e.name);
        }
        // where the player's bus starts: just before each line's first stop
        for (const auto& r : routes) {
            const bool home = r.depot == 1 && &r == &*std::find_if(routes.begin(), routes.end(), [&](const Route& q) { return q.depot == 1 && q.yard == r.yard; });
            if (r.stops.empty() || (r.nearby && !home)) continue;
            const Stop& s = stops[static_cast<std::size_t>(r.stops.front().second)];
            if (s.tile != k) continue;
            const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
            double hd = e.pieces.front().heading;
            for (const auto& pc : e.pieces)
                if (pc.s0 <= (s.fwd ? s.s : e.length - s.s)) hd = pc.heading;
            if (!s.fwd) hd += 180;
            const double back = (std::min)(4.0, (std::max)(0.0, s.s - 1.0)); // (the bus's middle: its front door at the sign)
            const V2d p = s.p - right_of(dir_of_heading(hd)) * ((left_hand ? -1.0 : 1.0) * 1.3) - dir_of_heading(hd) * back;
            const double ez = spot(e, s.fwd ? s.s : e.length - s.s).z + 0.2; // (over the asphalt: the ground is pressed down under it)
            enter(p, ez, hd, (r.v.ref.empty() ? "" : r.v.ref + " ") + s.name);
        }
        if (opt.buildings) {
            alone("houses", [&] { add_houses(t); });
            if (hong_kong && opt.hk_3d_buildings) alone("HK buildings", [&] { add_hk_buildings(t); });
        }
        alone("wires", [&] { add_wires(t); });
        lap(t_house);
        if (opt.lamps) alone("lamps", [&] { add_lamps(t); });
        if (opt.parked) alone("parked", [&] { add_parked(t); });
        if (opt.bins) alone("bins", [&] { add_bins(t); });
        alone("steps", [&] { add_steps(t); });
        alone("pillars", [&] { add_pillars(t); });
        alone("tunnels", [&] { add_tunnels(t); });
        alone("metro", [&] { add_metro(t); });
        if (opt.buildings) alone("towers", [&] { add_towers(t); });
        alone("illuminations", [&] { add_illuminations(t); });
        if (opt.buildings) alone("great places", [&] { add_great_places(t); });
        if (opt.decor > 0) alone("promenade", [&] { add_promenade(t), add_seafront(t); });
        alone("decor", [&] { add_decor(t); });
        alone("zebras", [&] { add_zebras(t); });
        alone("marks", [&] { add_marks(t); });
        alone("hong kong", [&] { add_hong_kong(t); });
        alone("arrows", [&] { add_arrows(t); });
        alone("piers", [&] { add_piers(t); });
        alone("edges", [&] { add_edges(t); });
        alone("islands", [&] { add_isles(t); });
        if (opt.trees) alone("green", [&] { add_green(t); });
        alone("corner things", [&] { add_corner_things(t); });
        lap(t_green);
        if (job.cancelled()) return;
        send_strays(t);
        note_tile(t);
        SetLastError(0);
        // (the .map last: by its date the editor knows that the tile is finished)
        if (!insist([&] { return map::write_terrain_heights(t.path, gr); })) not_written(path_utf8(t.path.filename()) + ".terrain");
        alone("lightmap", [&] { (void)omsi::map::write_tile_lightmap_bmp(t.path, gr); });
        if (!map::write_tile_map_file(t.path, t, opt.omsi_root)) not_written(path_utf8(t.path.filename()));
        alone("water", [&] { write_water(t.path, k); });
        alone("the ground's textures", [&] { paint_ground(t); });
        map::invalidate_map_tile_cache(t.path);
        lap(t_write);
        if (!part && !aside) job.push_ready({k.first, k.second, path_utf8(t.path.filename())});
        const int n = ++tiles_done;
        job.edit([&](Snapshot& s) {
            s.tiles_done = (std::max)(s.tiles_done, n);
            if (ti == 0 && !part && !aside) s.openable = true;
        });
        if (ti == 0) log::info("routegen: first tile " + std::to_string(secs()) + " s");
    });
    if (job.cancelled()) return false;
    place_strays(map_dir);
    (void)check_splines();
    log::info("routegen: tiles (thread seconds): crossings " + std::to_string(t_cross / 1000) + ", houses " + std::to_string(t_house / 1000) + ", green " +
              std::to_string(t_green / 1000) + ", files " + std::to_string(t_write / 1000));
    log::info("routegen: parking spaces " + std::to_string(n_parked.load()));
    // the editor may have saved the map meanwhile with fewer tiles: the list is completed
    if (const auto g = map::load_global_map(map_dir / "global.cfg")) {
        std::string add;
        for (const auto& k : tiles)
            if (map::get_kachel_index_with_coord(*g, k.first, k.second) < 0)
                add += "\r\n[map]\r\n" + std::to_string(k.first) + "\r\n" + std::to_string(k.second) + "\r\ntile_" + std::to_string(k.first) + "_" +
                       std::to_string(k.second) + ".map\r\n";
        if (!add.empty()) {
            std::ifstream in(map_dir / "global.cfg", std::ios::binary);
            const bool u16 = in.get() == 0xFF;
            in.close();
            std::ofstream f(map_dir / "global.cfg", std::ios::binary | std::ios::app);
            for (const char c : add) {
                f.put(c);
                if (u16) f.put('\0');
            }
        }
    }
    // the timetables and the entry points name a tile by its place in that list
    cfg_place = tile_order;
    if (const auto g = map::load_global_map(map_dir / "global.cfg")) {
        cfg_place.clear();
        for (std::size_t i = 0; i < g->tiles.size(); ++i) cfg_place.try_emplace({g->tiles[i].grid_x, g->tiles[i].grid_y}, static_cast<int>(i));
        bool moved = g->entrypoints.size() < eps.size();
        for (auto& ep : eps)
            if (const int at = tile_index_of(ep.id); at >= 0 && at != ep.category) ep.category = at, moved = true;
        if (moved) (void)map::save_global_entrypoints(map_dir / "global.cfg", eps);
    }
    write_timetable();
    if (bad_crossings) {

        char b[160];
        std::snprintf(b, sizeof(b), tr_lit("%d cruces no se pudieron armar solos: quedan para el creador de cruces."), bad_crossings.load());
        job.note(b);
    }
    if (n_compared) {
        char b[200];
        const double all = 100.0 * n_compared;
        std::snprintf(b, sizeof(b), tr_lit("Cruces según la foto: %d comparados, %d ajustados · parecido %.1f %% -> %.1f %%"), n_compared.load(), n_better.load(), static_cast<double>(like_was.load()) / all, static_cast<double>(like_now.load()) / all);
        job.note(b);
        log::info(std::string("routegen: ") + b + ", known already: " + std::to_string(n_known.load()));
    }
    log::info("routegen: crossings put with another one's object: " + std::to_string(n_reused.load()));
    log::info("routegen: turns: " + std::to_string(n_cut) + " links not allowed taken out, " + std::to_string(n_added) + " ways put in, " + std::to_string(n_lost) +
              " not possible; corners read off the aerial " + std::to_string(n_seen) + " of " + std::to_string(n_corner) + "; " + std::to_string(n_taper) + " lane changes, " + std::to_string(n_round) + " roundabouts; lanes over a kerb left at " + std::to_string(n_off) + " crossings");
    look_at_lanes(map_dir);
    if (!write_recipe()) log::warn("routegen: the recipe was not written: the map cannot be made larger later");
    note_bus_roads();
    log::info("routegen: done " 
+ std::to_string(secs()) + " s, ids " + std::to_string(next_id));
    if (n_unwritten) { // (a map that lacks tiles is not a finished one, nor may it take the place of a good one)
        std::error_code ec;
        const auto room = fs::space(map_dir, ec);
        char b[900];
        std::snprintf(b, sizeof(b), tr_lit("Mapa incompleto: %d archivos no se pudieron escribir (%s). Espacio libre: %.1f GB. Liberá espacio o cerrá lo que esté usando la carpeta del mapa, y generalo de nuevo."),
                      n_unwritten.load(), why_unwritten.c_str(), ec ? 0.0 : static_cast<double>(room.available) / 1073741824.0);
        log::warn(std::string("routegen: ") + b);
        return fail(b);
    }
    if (part || aside) return true;
    job.set(tr_lit("Listo"));
    job.edit([&](Snapshot& s) { s.done = true; });
    return true;
}

} // namespace

#include "routegen/route_map_gen_extend.inc.cpp"
#include "routegen/route_map_gen_zone.inc.cpp"
#include "routegen/route_map_gen_update.inc.cpp"
#include "routegen/route_map_gen_resume.inc.cpp"
#include "routegen/route_map_gen_share_text.inc.cpp"

bool set_depot_bus(const fs::path& cfg, const std::string& bus) {
    std::ifstream in(cfg, std::ios::binary);
    std::string t((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    auto at = t.find("[aigroup_depot_typgroup_2]");
    if (at == std::string::npos || (at = t.find('\n', at)) == std::string::npos) return false;
    const auto e = t.find_first_of("\r\n", at + 1);
    if (e == std::string::npos) return false;
    // (each depot has a group of the same bus)
    const std::string was = t.substr(at + 1, e - at - 1), is = to_ansi(bus);
    for (at = 0; (at = t.find("[aigroup_depot_typgroup_2]", at)) != std::string::npos;) {
        if ((at = t.find('\n', at)) == std::string::npos) break;
        const auto q = t.find_first_of("\r\n", at + 1);
        if (q == std::string::npos) break;
        if (t.compare(at + 1, q - at - 1, was) == 0) t.replace(at + 1, q - at - 1, is);
        ++at;
    }
    fsutil::break_link(cfg); // (the edit copy shares its files with the map)
    return static_cast<bool>(std::ofstream(cfg, std::ios::binary | std::ios::trunc) << t);
}

void run_generation(const Options& opt, Job& job) {
    if (run_extension(job) || run_zone(job) || run_update(job)) return;

    run_new_map(opt, job);
}

} // namespace omsi::routegen
