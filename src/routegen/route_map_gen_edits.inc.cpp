// Part of route_map_gen.cpp: what the route's preview changed (Options::edits), as far as it is not the network's own
// business (graph.cpp): bike paths, streets without houses, the lines' buses.

// The streets nobody generates where an added bridge or viaduct passes over them: it has to be up there all the same.
void Gen::find_under() {
    unders.clear();
    if (opt.edits.add.empty()) return;
    const auto at = [&](std::int64_t id, V2d& p) {
        const auto it = osm.nodes.find(id);
        if (it == osm.nodes.end()) return false;
        p = fr.to_plane(it->second.lat, it->second.lon);
        return true;
    };
    const auto set = [](const Tags& t, const char* k) { return !tag(t, k).empty() && tag(t, k) != "no"; };
    struct Up {
        V2d a, b, lo, hi;
    };
    std::vector<Up> up;
    const auto box = [](V2d a, V2d b) { return Up{a, b, {(std::min)(a.x, b.x), (std::min)(a.y, b.y)}, {(std::max)(a.x, b.x), (std::max)(a.y, b.y)}}; };
    for (const auto& [id, w] : osm.ways) {
        if (!drivable(w.tags) || set(w.tags, "tunnel") || !(set(w.tags, "bridge") || std::atoi(tag(w.tags, "layer").c_str()) > 0)) continue;
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
            if (V2d a, b; opt.edits.add.count(edit_seg(w.nodes[i], w.nodes[i + 1])) && at(w.nodes[i], a) && at(w.nodes[i + 1], b)) up.push_back(box(a, b));
    }
    if (up.empty()) return;
    for (const auto& [id, w] : osm.ways) {
        if (!drivable(w.tags) || tag(w.tags, "highway") == "service" || set(w.tags, "bridge") || set(w.tags, "tunnel") || std::atoi(tag(w.tags, "layer").c_str()) != 0) continue;
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            V2d a, b;
            if (!at(w.nodes[i], a) || !at(w.nodes[i + 1], b)) continue;
            const Up s = box(a, b);
            const bool over = std::any_of(up.begin(), up.end(), [&](const Up& u) {
                if (u.lo.x > s.hi.x || u.hi.x < s.lo.x || u.lo.y > s.hi.y || u.hi.y < s.lo.y) return false;
                const V2d da = u.b - u.a, db = b - a, o = a - u.a;
                const double den = cross(da, db);
                if (std::fabs(den) < 1e-9) return false;
                const double t = cross(o, db) / den, v = cross(o, da) / den;
                return t >= 0 && t <= 1 && v > 0.001 && v < 0.999; // (not where it only meets it)
            });
            if (over) unders.push_back({w.nodes[i], w.nodes[i + 1], {a, b}});
        }
    }
    std::sort(unders.begin(), unders.end(), [](const Under& a, const Under& b) { return std::tie(a.a, a.b) < std::tie(b.a, b.b); });
    log::info("routegen: " + std::to_string(unders.size()) + " streets lie under the bridges that were added");
}

std::vector<std::vector<V2d>> Gen::to_pass_over(const std::vector<std::vector<V2d>>& rails) const {
    auto out = rails;
    for (const auto& u : unders)
        if (!net.seg_edge.count({u.a, u.b})) out.push_back(u.line); // (the generated ones are seen in the network itself)
    return out;
}

// The bike paths of their own: laid beside the streets, not into them. On a sidewalk they lie on its paving; where a
// street or a crossing is they stop at the kerb and go on at the other one.
void Gen::lay_bikes() {
    bikes = {};
    auto whole = bike_paths(osm, fr, opt.edits);
    {
        std::set<std::int64_t> had;
        for (const auto& e : whole) had.insert(e.way);
        for (auto& e : promenades(osm, fr)) {
            if (had.count(e.way)) continue;
            int near_by = 0, all = 0;
            for (const V2d p : e.pts) ++all, near_by += street_within(p, 90) < 90;
            if (near_by * 2 < all) continue; // (nobody sees it from a street)
            if (e.cls.foot) { // as wide as the houses let it be
                const auto fits = [&](double hw) {
                    int ok = 0, n = 0;
                    for (std::size_t i = 0; i + 1 < e.pts.size(); ++i) {
                        const V2d v = e.pts[i + 1] - e.pts[i], r = right_of(norm(v)) * hw;
                        for (double s = 1; s < len(v); s += 4, ++n)
                            if (const V2d p = e.pts[i] + norm(v) * s; area_at(p + r, 1u) < 0 && area_at(p - r, 1u) < 0) ++ok;
                    }
                    return ok * 10 >= n * 9;
                };
                while (e.cls.lane_dm > 25 && !fits(e.cls.road_half())) e.cls.lane_dm -= 5;
            }
            whole.push_back(std::move(e));
        }
    }
    if (whole.empty()) return;
    const auto free_at = [&](V2d p, V2d d, double more) { // more: its half width past a bike path's
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second) {
                        const auto& r = rs[static_cast<std::size_t>(i)];
                        const V2d o = p - r.p;
                        const double off = (std::fabs(dot(o, r.d)) < 3 ? std::fabs(cross(o, r.d)) : len(o)) - r.road;
                        // (a deck in the air is no obstacle, what is sunk is)
                        if (r.lv <= 0 && off < 0.3 + (0.95 + more) * std::fabs(dot(d, r.d))) return false;
                    }
        return true;
    };
    Network n;
    for (const auto& e : whole) {
        std::vector<V2d> run;
        V2d last{};
        const auto flush = [&] {
            if (!run.empty() && len(run.back() - last) > 0.05) run.push_back(last);
            double l = 0;
            for (std::size_t i = 1; i < run.size(); ++i) l += len(run[i] - run[i - 1]);
            if (l > 6) {
                Edge q = e;
                q.pts = run;
                q.bridge = q.tunnel = false;
                q.layer = 0;
                q.lift = {0.06, 0.06}; // (and so in short pieces: they follow the sidewalk closely)
                n.edges.push_back(std::move(q));
            }
            run.clear();
        };
        for (std::size_t i = 0; i + 1 < e.pts.size(); ++i) {
            const V2d a = e.pts[i], v = e.pts[i + 1] - a, d = norm(v);
            const int k = (std::max)(1, static_cast<int>(std::ceil(len(v))));
            for (int q = i == 0 ? 0 : 1; q <= k; ++q) {
                const V2d p = a + v * (static_cast<double>(q) / k);
                if (!free_at(p, d, (std::max)(0.0, e.cls.road_half() - 1.25))) {
                    flush();
                    continue;
                }
                last = p;
                if (run.empty() || q == k) run.push_back(p);
            }
        }
        flush();
    }
    lay_pieces(n, [&](V2d p) {
        const double z = natural(p) - 0.02;
        const Beside by = beside(p);
        if (!by.walk) return z;
        const double t = (std::clamp)(by.gap / 3.0, 0.0, 1.0);
        return (by.z + 0.14) * (1 - t) + z * t; // (its surface 5 cm over the sidewalk's)
    });
    // what lies on the map's tiles, every stretch an edge of its own
    std::vector<Rs> more;
    double m = 0;
    for (auto& e : n.edges) {
        std::vector<Piece> all = std::move(e.pieces);
        e.pieces.clear();
        const auto keep = [&] {
            if (!e.pieces.empty()) bikes.edges.push_back(e);
            e.pieces.clear();
        };
        for (auto& pc : all) {
            TileKey k;
            fr.tile_of(pc.p, k.first, k.second);
            if (!tile_order.count(k)) {
                keep();
                continue;
            }
            pc.id = next_id++;
            m += pc.length;
            e.pieces.push_back(pc);
        }
        keep();
    }
    for (const auto& e : bikes.edges)
        for (const auto& pc : e.pieces)
            for (double s = 0; s < pc.length; s += 4) {
                const Spot q = spot(e, pc.s0 + s);
                if (beside(q.p).gap > 0) more.push_back({q.p, q.z, e.cls.half(), e.cls.foot ? -2 : -1, 0, q.d, e.cls.road_half(), 0, 0}); // (the ground is levelled for it, no house on it)
            }
    for (const auto& r : more) {
        rs_grid[cell(r.p)].push_back(static_cast<int>(rs.size()));
        rs.push_back(r);
    }
    log::info("routegen: bike paths of their own: " + std::to_string(static_cast<int>(m)) + " m in " + std::to_string(bikes.edges.size()) + " stretches");
}

std::vector<fs::path> Gen::write_bike_road() const {
    std::vector<fs::path> out;
    std::set<std::string> done;
    for (const auto& e : bikes.edges) {
        const std::string s = e.cls.stem();
        if (!done.insert(s).second) continue;
        const auto sli = lib_dir / (s + ".sli"), bmp = lib_dir / "texture" / (e.cls.road_stem() + ".bmp");
        std::error_code ec;
        if (fs::exists(sli, ec) && fs::exists(bmp, ec)) continue;
        (void)write_road(lib_dir, e.cls, {0}, pal, left_hand, true);
        out.push_back(sli), out.push_back(bmp);
    }
    return out;
}

void Gen::put_bikes(map::MapTileData& t) const {
    for (const auto& e : bikes.edges)
        for (std::size_t i = 0; i < e.pieces.size(); ++i) {
            TileKey k;
            fr.tile_of(e.pieces[i].p, k.first, k.second);
            if (k == TileKey{t.grid_x, t.grid_y}) t.splines.push_back(inst_in(e, i, k));
        }
}

// Where nothing is to be built: the stretches chosen in the preview and, without side_houses, the added streets.
void Gen::index_bare() {
    const auto& ed = opt.edits;
    bare_at.clear();
    lived_at.clear();
    if (net.outer.empty() && ed.no_house.empty() && (ed.side_houses || ed.add.empty())) return;
    std::set<EditSeg> bare = ed.no_house;
    if (!ed.side_houses) {
        std::set<EditSeg> route;
        for (const auto& e : net.edges)
            for (std::size_t i = 0; e.on_route && i + 1 < e.osm.size(); ++i) route.insert(edit_seg(e.osm[i], e.osm[i + 1]));
        for (const auto& s : ed.add)
            if (!route.count(s)) bare.insert(s);
    }
    for (const auto& [s, line] : net.outer)
        if (!ed.add.count(s)) bare.insert(s);
    const auto at = [&](std::int64_t id, V2d& p) {
        const auto it = osm.nodes.find(id);
        if (it == osm.nodes.end()) return false;
        p = fr.to_plane(it->second.lat, it->second.lon);
        return true;
    };
    const auto put_in = [](auto& grid, V2d a, V2d b) {
        const double l = len(b - a);
        std::pair<int, int> was{1 << 30, 0};
        for (double s = 0;; s += 20) {
            const auto c = cell(s >= l ? b : a + (b - a) * (s / l), 60);
            if (c != was) grid[c].push_back({a, b}), was = c;
            if (s >= l) break;
        }
    };
    std::map<std::int64_t, std::vector<V2d>> ways_of; // node -> where a bare stretch goes from it
    for (const auto& s : bare) {
        V2d a, b;
        if (const auto o = net.outer.find(s); o != net.outer.end()) {
            put_in(bare_at, o->second.first, o->second.second); // (its end may be no node of the map's)
            continue;
        }
        if (!at(s.first, a) || !at(s.second, b)) continue;
        put_in(bare_at, a, b);
        ways_of[s.first].push_back(norm(b - a));
        ways_of[s.second].push_back(norm(a - b));
    }
    for (const auto& e : net.edges)
        for (std::size_t i = 0; i + 1 < e.osm.size() && e.pts.size() >= 2; ++i) {
            const auto x = e.osm[i], y = e.osm[i + 1];
            if (bare.count(edit_seg(x, y))) continue;
            // (a street cut short ends at no node of the map's)
            V2d a = e.pts.front(), b = e.pts.back();
            const bool ha = at(x, a), hb = at(y, b);
            if ((!ha && i > 0) || (!hb && i + 2 < e.osm.size())) continue;
            if (ha != hb) {
                const auto it = ways_of.find(ha ? x : y);
                const V2d d = norm(ha ? b - a : a - b);
                if (it != ways_of.end() && std::any_of(it->second.begin(), it->second.end(), [&](V2d w) { return dot(w, d) > 0.98; })) continue;
            }
            put_in(lived_at, a, b);
        }
}

bool Gen::may_build(const std::vector<V2d>& poly) const {
    if (bare_at.empty() || poly.empty()) return true;
    const auto nearest_of = [](const auto& grid, V2d p) {
        double best = 1e9;
        const auto c = cell(p, 60);
        for (int a = -2; a <= 2; ++a)
            for (int b = -2; b <= 2; ++b)
                if (const auto it = grid.find({c.first + a, c.second + b}); it != grid.end())
                    for (const auto& s : it->second) best = (std::min)(best, seg_dist(p, s.first, s.second));
        return best;
    };
    double bare = 1e9, lived = 1e9;
    for (const auto& p : poly) bare = (std::min)(bare, nearest_of(bare_at, p)), lived = (std::min)(lived, nearest_of(lived_at, p));
    return bare > 110 || lived + 2 < bare;
}

// The bus of a line: its own, that of the line it is a branch of, else everybody's.
std::string Gen::bus_of(const std::string& ref) const {
    const auto plain = [](std::string b) {
        std::replace(b.begin(), b.end(), '/', '\\');
        return b;
    };
    for (const auto& k : {ref, line_number(ref)}) {
        const auto it = opt.edits.line_bus.find(k);
        if (it == opt.edits.line_bus.end() || it->second.empty()) continue;
        std::error_code ec;
        if (fs::exists(opt.omsi_root / fs::u8path(plain(it->second)), ec)) return plain(it->second);
        log::warn("routegen: the bus of line " + ref + " is not there: " + it->second);
    }
    return plain(opt.bus);
}
std::vector<Gen::Depot> Gen::depots() const {
    std::vector<Depot> v;
    const auto same = [](const std::string& a, const std::string& b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
    };
    const auto add = [&](const std::string& bus) {
        if (std::any_of(v.begin(), v.end(), [&](const Depot& d) { return same(d.bus, bus); })) return;
        v.push_back({v.empty() ? std::string("Busses") : "Busses_" + std::to_string(v.size() + 1), bus});
    };
    if (!routes.empty()) add(bus_of(routes[0].v.ref)); // (the one set_depot_bus changes)
    add(bus_of(""));
    for (const auto& [ref, bus] : opt.edits.line_bus) add(bus_of(ref));
    for (const auto& [y, at] : yards) { // (its days are found under its own name)
        if (y == 0) continue;
        for (const auto& ref : at.refs) {
            const auto bus = bus_of(ref);
            if (std::any_of(v.begin(), v.end(), [&, y = y](const Depot& d) { return d.yard == y && same(d.bus, bus); })) continue;
            const std::string name = game_name(at.name);
            std::string own = name;
            for (int k = 2; std::any_of(v.begin(), v.end(), [&](const Depot& d) { return same(d.name, own); }); ++k) own = name + "_" + std::to_string(k);
            v.push_back({own, bus, y});
        }
    }
    return v;
}
std::string Gen::depot_of(const std::string& ref, int yard) const {
    const auto bus = bus_of(ref);
    for (const auto& d : depots())
        if (d.yard == yard && _stricmp(d.bus.c_str(), bus.c_str()) == 0) return d.name;
    return "Busses";
}
