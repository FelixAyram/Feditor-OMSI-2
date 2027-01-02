// Part of route_map_gen.cpp: the islands nobody mapped. Between a street and a road that leaves it and comes back (a station's
// forecourt) neither has a sidewalk on the inner side, and what lay there was the ground's own grey. Where the photo sees no
// green it is a plate with a kerb round it, as high as the sidewalks. And those somebody did map for what they are: the
// platforms of a bus station, straight or a sawtooth, as far as no carriageway goes over them.

void Gen::plan_isles() {
    const auto t0 = std::chrono::steady_clock::now();
    std::call_once(edges_once, [&] { plan_edges(); }); // (the medians that have something of their own)
    const double span = fr.tile_span();
    constexpr double kMore = 45; // (no wider than that past the tile its middle is on)
    std::mutex mu;
    std::array<int, 8> why{};
    double area = 0;
    int made = 0;
    std::map<std::pair<int, int>, std::vector<std::size_t>> by; // the crossings' outlines, by 40 m
    for (std::size_t c = 0; c < plate_tri.size(); ++c)
        for (const auto& t : plate_tri[c]) {
            const auto k = cell((t[0] + t[1] + t[2]) * (1.0 / 3));
            if (auto& v = by[k]; v.empty() || v.back() != c) v.push_back(c);
        }
    std::map<std::pair<int, int>, std::vector<V2d>> waits; // where people wait for a bus, by 10 m: in a station's forecourt, which is of yard roads
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && tag(n.tags, "highway") == "bus_stop") {
            const V2d p = fr.to_plane(n.lat, n.lon);
            waits[cell(p, 10)].push_back(p);
        }
    struct Wait {
        std::vector<V2d> v;
        bool shut;
        V2d lo, hi;
    };
    std::vector<Wait> plat_ways;
    std::vector<std::vector<V2d>> stations; // a bus station's ground: what its roads shut in is where people wait
    for (const auto& [id, w] : osm.ways) {
        if (w.nodes.size() > 3 && w.nodes.front() == w.nodes.back() && tag(w.tags, "amenity") == "bus_station" && ground::open_ground(w.tags)) {
            auto& v = stations.emplace_back();
            for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
                if (const auto it = osm.nodes.find(w.nodes[i]); it != osm.nodes.end()) v.push_back(fr.to_plane(it->second.lat, it->second.lon));
            if (v.size() < 3) stations.pop_back();
            continue;
        }
        if (w.nodes.size() < 2 || !ground::bus_platform(w.tags)) continue;
        Wait q{{}, w.nodes.front() == w.nodes.back() && w.nodes.size() > 3, {1e18, 1e18}, {-1e18, -1e18}};
        for (std::size_t i = 0; i + (q.shut ? 1 : 0) < w.nodes.size(); ++i)
            if (const auto it = osm.nodes.find(w.nodes[i]); it != osm.nodes.end()) q.v.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (q.v.size() < (q.shut ? 3u : 2u)) continue;
        for (const V2d p : q.v) q.lo = {(std::min)(q.lo.x, p.x), (std::min)(q.lo.y, p.y)}, q.hi = {(std::max)(q.hi.x, p.x), (std::max)(q.hi.y, p.y)};
        if (q.hi.x - q.lo.x > 160 || q.hi.y - q.lo.y > 160) continue;
        plat_ways.push_back(std::move(q));
    }
    std::sort(plat_ways.begin(), plat_ways.end(), [](const Wait& a, const Wait& b) { return a.lo.x != b.lo.x ? a.lo.x < b.lo.x : a.lo.y < b.lo.y; });
    int n_plat = 0;
    parallel(static_cast<int>(tiles.size()), workers(), job, [&](int ti) {
        const TileKey tk = tiles[static_cast<std::size_t>(ti)];
        const V2d org = fr.tile_origin(tk.first, tk.second), lo = org - V2d{kMore, kMore};
        const double wide = span + 2 * kMore;
        // the crossings as they will be, every quarter of a metre
        constexpr double kDot = 0.25;
        const int N = static_cast<int>(wide / kDot) + 1;
        std::vector<char> on(static_cast<std::size_t>(N) * static_cast<std::size_t>(N), 0);
        std::set<std::size_t> cs;
        for (auto x = cell(lo).first - 1; x <= cell(lo + V2d{wide, 0}).first + 1; ++x)
            for (auto y = cell(lo).second - 1; y <= cell(lo + V2d{0, wide}).second + 1; ++y)
                if (const auto it = by.find({x, y}); it != by.end()) cs.insert(it->second.begin(), it->second.end());
        for (const auto c : cs)
            for (const auto& t : plate_tri[c]) {
                const V2d a = (t[0] - lo) * (1 / kDot), b = (t[1] - lo) * (1 / kDot), q = (t[2] - lo) * (1 / kDot);
                const double w = cross(b - a, q - a);
                if (std::fabs(w) < 1e-9) continue;
                for (int y = (std::max)(0, static_cast<int>(std::floor((std::min)({a.y, b.y, q.y})))); y <= (std::min)(N - 1, static_cast<int>(std::ceil((std::max)({a.y, b.y, q.y})))); ++y)
                    for (int x = (std::max)(0, static_cast<int>(std::floor((std::min)({a.x, b.x, q.x})))); x <= (std::min)(N - 1, static_cast<int>(std::ceil((std::max)({a.x, b.x, q.x})))); ++x) {
                        const V2d p{static_cast<double>(x), static_cast<double>(y)};
                        const double u = cross(b - a, p - a) / w, v = cross(q - b, p - b) / w, s = cross(a - q, p - q) / w;
                        if (u >= -1e-6 && v >= -1e-6 && s >= -1e-6) on[static_cast<std::size_t>(y) * static_cast<std::size_t>(N) + static_cast<std::size_t>(x)] = 1;
                    }
            }
        const auto plate_gap = [&](V2d p) { // metres from a crossing's edge, up to 1.5
            const double fx = (p.x - lo.x) / kDot, fy = (p.y - lo.y) / kDot;
            const int x = static_cast<int>(std::lround(fx)), y = static_cast<int>(std::lround(fy));
            if (x < 0 || y < 0 || x >= N || y >= N) return 1.5;
            const char me = on[static_cast<std::size_t>(y) * static_cast<std::size_t>(N) + static_cast<std::size_t>(x)];
            double best = 1.5;
            for (int j = (std::max)(0, y - 6); j <= (std::min)(N - 1, y + 6); ++j)
                for (int i = (std::max)(0, x - 6); i <= (std::min)(N - 1, x + 6); ++i)
                    if (on[static_cast<std::size_t>(j) * static_cast<std::size_t>(N) + static_cast<std::size_t>(i)] != me) best = (std::min)(best, std::hypot(i - fx, j - fy) * kDot - kDot * 0.5);
            return me ? -best : best;
        };
        const auto gap = [&](V2d p) {
            const double g = beside(p).gap;
            return static_cast<float>((std::min)(g, plate_gap(p)));
        };
        const auto grid = [&](V2d o, V2d to, double st) {
            isles::Grid g;
            g.o = o, g.st = st, g.w = static_cast<int>((to.x - o.x) / st) + 1, g.h = static_cast<int>((to.y - o.y) / st) + 1;
            g.f.resize(static_cast<std::size_t>(g.w) * static_cast<std::size_t>(g.h));
            for (int y = 0; y < g.h; ++y)
                for (int x = 0; x < g.w; ++x) g.f[g.at(x, y)] = gap(g.p(x, y));
            return g;
        };
        const auto g = grid(lo, lo + V2d{wide, wide}, isles::kCoarse);
        const auto edge = [&](V2d p) {
            const double z = beside(p).z;
            return (on_crossing(p) || plate_gap(p) < 0.3 ? on_plate(p, z) : z) + 0.245;
        };
        for (const auto& pc : isles::shut_in(g)) {
            if (pc.c.x < org.x || pc.c.y < org.y || pc.c.x >= org.x + span || pc.c.y >= org.y + span) continue;
            const auto no = [&](std::size_t i) { std::lock_guard<std::mutex> lk(mu); ++why[i]; };
            if (pc.at.size() > 420 || pc.deep > 8) continue; // (a block of houses, a square)
            if (pc.at.size() < 5 || pc.deep < 0.5) { no(0); continue; }
            int green_ = 0, seen = 0, street = 0, other = 0;
            bool taken = false, wait = std::any_of(stations.begin(), stations.end(), [&](const auto& v) { return ground::ring_holds(v, pc.c); });
            V2d a{1e18, 1e18}, b{-1e18, -1e18}, in = pc.c;
            double most = -1;
            for (const auto& [x, y] : pc.at) {
                const V2d p = g.p(x, y);
                a = {(std::min)(a.x, p.x), (std::min)(a.y, p.y)}, b = {(std::max)(b.x, p.x), (std::max)(b.y, p.y)};
                if (g.f[g.at(x, y)] > most) most = g.f[g.at(x, y)], in = p;
                if (g.f[g.at(x, y)] < 1.2) {
                    const int e = beside(p).edge;
                    const auto& h = e >= 0 ? net.edges[static_cast<std::size_t>(e)].highway : std::string();
                    if (e >= 0) ++(h == "service" || h == "track" || h == "pedestrian" ? other : street);
                }
                const int in_ = area_at(p, 0x1FFu);
                taken = taken || (in_ >= 0 && (areas[static_cast<std::size_t>(in_)].use != Use::plaza)) || plat_off(p) < 0.5 || in_hall(p) || below_deck(p, terrain(p));
                const auto c = cell(p);
                for (int i = -1; i <= 1 && !taken; ++i)
                    for (int j = -1; j <= 1 && !taken; ++j) {
                        if (const auto it = lot_at.find({c.first + i, c.second + j}); it != lot_at.end())
                            for (const Lot* l : it->second) taken = taken || in_ring(l->h.poly, p);
                        if (const auto it = rs_grid.find({c.first + i, c.second + j}); it != rs_grid.end())
                            for (const int q : it->second)
                                if (const auto& r = rs[static_cast<std::size_t>(q)]; r.lv != 0 && len(r.p - p) < r.half + 2) taken = true;
                    }
                if (const auto m = median_at.find(cell(p, 10)); m != median_at.end()) taken = taken || std::any_of(m->second.begin(), m->second.end(), [&](V2d q) { return len(q - p) < 3; });
                for (const auto& q : fuel_gates) taken = taken || len(q.first - p) < 12;
                for (int k = 0; k < 9 && !wait; ++k)
                    if (const auto q = waits.find({cell(p, 10).first + k % 3 - 1, cell(p, 10).second + k / 3 - 1}); q != waits.end()) wait = std::any_of(q->second.begin(), q->second.end(), [&](V2d n) { return len(n - p) < 4; });
                if (const int w = grows(p); w >= 0) ++seen, green_ += w == Greenery::lawn || w == Greenery::crown;
                if (taken) break;
            }
            if (taken) { no(1); continue; }
            if (len(b - a) > 70) { no(3); continue; } // (a block long: the middle of an avenue, with its grass and trees as the blocks before and after it)
            if (!wait && (!street || street * 4 < other)) { no(2); continue; } // (between the rows of a car park, a yard's roads)
            if (seen * 2 < static_cast<int>(pc.at.size()) ? pc.at.size() > 60 : green_ * 10 > seen * 3) { no(3); continue; }
            if (track_off(in) < pc.deep + 4) { no(4); continue; }
            const auto f = grid(a - V2d{2, 2}, b + V2d{2, 2}, isles::kFine);
            auto pl = isles::plate_of(f, in, edge);
            if (pl.top.empty() || pl.steep > 0.25) { no(5); continue; }
            double over = 0;
            for (const auto& t : pl.top) over = (std::max)(over, terrain(t[0].p) - t[0].z);
            if (over > 0.6) { no(6); continue; } // (a bank between two streets, one over the other)
            std::lock_guard<std::mutex> lk(mu);
            area += pl.area, ++made;
            isles_on[tk].push_back(std::move(pl));
        }
        // ---- the platforms that are mapped
        for (const auto& w : plat_ways) {
            const V2d mid = (w.lo + w.hi) * 0.5;
            if (mid.x < org.x || mid.y < org.y || mid.x >= org.x + span || mid.y >= org.y + span) continue;
            {
                std::lock_guard<std::mutex> lk(mu); // (one of those above is it already)
                const auto& done = isles_on[tk];
                if (std::any_of(done.begin(), done.end(), [&](const isles::Plate& o) { return std::any_of(o.top.begin(), o.top.end(), [&](const auto& t) { return ground::platform_in((t[0].p + t[1].p + t[2].p) * (1.0 / 3), w.v, w.shut) > 0.3; }); })) continue;
            }
            auto f = grid(w.lo - V2d{2.5, 2.5}, w.hi + V2d{2.5, 2.5}, isles::kFine);
            for (int y = 0; y < f.h; ++y)
                for (int x = 0; x < f.w; ++x) {
                    const V2d p = f.p(x, y);
                    auto& v = f.f[f.at(x, y)];
                    v = (std::min)(v, static_cast<float>(ground::platform_in(p, w.v, w.shut)));
                    if (v > 0 && (in_hall(p) || plat_off(p) < 0.5 || below_deck(p, terrain(p)) || track_off(p) < 1.8)) v = -1.f;
                    if (v > 0)
                        if (const auto it = lot_at.find(cell(p)); it != lot_at.end())
                            for (const Lot* l : it->second)
                                if (in_ring(l->h.poly, p)) v = -1.f;
                }
            for (const auto& pc : isles::shut_in(f)) { // (a road across it makes two of it)
                if (pc.at.size() * isles::kFine * isles::kFine < 6 || pc.deep < 0.7) continue;
                V2d in = pc.c;
                float most = -1;
                for (const auto& [x, y] : pc.at)
                    if (f.f[f.at(x, y)] > most) most = f.f[f.at(x, y)], in = f.p(x, y);
                // (away from any street it is a kerb over the ground there; beside one, that one's height)
                auto pl = isles::plate_of(f, in, [&](V2d p) { return gap(p) < 1.2 ? edge(p) : terrain(p) + 0.17; });
                if (pl.top.empty() || pl.steep > 0.25) continue;
                std::lock_guard<std::mutex> lk(mu);
                area += pl.area, ++n_plat;
                isles_on[tk].push_back(std::move(pl));
            }
        }
    });
    if (n_plat) log::info("routegen: platforms of bus stations: " + std::to_string(n_plat) + " of the map's");
    log::info("routegen: islands between carriageways: " + std::to_string(made) + " (" + std::to_string(static_cast<int>(area)) + " m2); left: " + std::to_string(why[0]) + " too small, " + std::to_string(why[1]) +
              " in use, " + std::to_string(why[2]) + " of yards, " + std::to_string(why[3]) + " green, " + std::to_string(why[4]) + " by a railway, " + std::to_string(why[5] + why[6]) + " on a slope; " +
              std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
}

void Gen::add_isles(map::MapTileData& t) {
    if (opt.decor <= 0) return;
    std::call_once(isles_once, [&] { plan_isles(); });
    const auto it = isles_on.find({t.grid_x, t.grid_y});
    if (it == isles_on.end() || it->second.empty()) return;
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    std::map<std::pair<int, int>, foot::Pen> pens;
    const auto floor = walks::floor_of(Tags{{"surface", "paving_stones"}}, land, hash_of(t.grid_x / 8, t.grid_y / 8), false);
    for (const auto& pl : it->second) {
        const V2d p = pl.top[0][0].p;
        const std::pair<int, int> c{static_cast<int>((p.x - org.x) / 100), static_cast<int>((p.y - org.y) / 100)};
        auto& q = pens[c];
        if (q.m.triangles.empty()) q.c = {org.x + (c.first + 0.5) * 100, org.y + (c.second + 0.5) * 100}, q.k = fr.scale(t.grid_y), q.z0 = terrain(q.c);
        const auto uv = [&](const isles::Corner& v) { // (two metres of it, and back)
            const double y = std::fmod(v.row * isles::kFine, 4.0);
            return foot::on_floor(floor, v.p.x - q.c.x, 0.105 + 0.79 * (y < 2 ? y : 4 - y) / 2);
        };
        const auto at = [](const isles::Corner& v, double down = 0) { return foot::P3{v.p.x, v.p.y, v.z - down}; };
        for (const auto& f : pl.top) q.face(at(f[0]), at(f[1]), at(f[2]), at(f[2]), uv(f[0]), uv(f[1]), uv(f[2]), uv(f[2]));
        for (const auto& r : pl.rim) q.plain(at(r[0], 0.4), at(r[1], 0.4), at(r[1]), at(r[0]), foot::Ink::stone);
    }
    // what stands on one already (a bus stop's post, its shelter, who waits there) goes up onto it
    for (auto& o : t.objects) {
        const V2d p = org + V2d{o.position.x, o.position.y} * (fr.tile_span() / fr.to_file(org + V2d{fr.tile_span(), 0}, t.grid_x, t.grid_y).x);
        for (const auto& pl : it->second) {
            double z = -1e9;
            for (const auto& f : pl.top) {
                const V2d &q = f[0].p, &r = f[1].p, &s = f[2].p;
                const double w = cross(r - q, s - q);
                if (std::fabs(w) < 1e-9) continue;
                const double u = cross(r - q, p - q) / w, v = cross(s - r, p - r) / w, m = 1 - u - v;
                if (u >= -1e-6 && v >= -1e-6 && m >= -1e-6) z = v * f[0].z + m * f[1].z + u * f[2].z; // (each corner by the side across from it)
            }
            if (z < -1e8) continue;
            const double ground = terrain(p), over = is_abs(o.sco_path) ? o.position.z - ground : o.position.z;
            if (over > -0.3 && over < z - ground && z - ground - over < 0.6) o.position.z += static_cast<float>(z - ground - over);
            break;
        }
    }
    for (auto& [c, q] : pens) {
        const std::string stem = "pasos_isla_" + std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y) + "_" + std::to_string(c.first) + "_" + std::to_string(c.second);
        if (!foot::write(sco_dir, stem, q.m, 300, foot_work ? foot_work->form.sheet : foot::SheetLook{})) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), q.c, q.z0, 0, {}, 0, true);
    }
}
