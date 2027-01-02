// Part of route_map_gen.cpp: what stands along the sea wall of a town (seafront.hpp says where): one object a tile.

void Gen::plan_seafront() {
    std::vector<const OWay*> coast;
    for (const auto& [id, w] : osm.ways)
        if (tag(w.tags, "natural") == "coastline" && w.nodes.size() > 1) coast.push_back(&w);
    if (coast.empty()) return;
    std::sort(coast.begin(), coast.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    const auto points = [&](const OWay& w) {
        std::vector<V2d> p;
        for (const auto n : w.nodes)
            if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
        return p;
    };
    using Seg = std::pair<V2d, V2d>;
    std::map<std::pair<int, int>, std::vector<Seg>> walks, downs, fences, streets; // by 40 m
    std::vector<std::vector<V2d>> sands;
    const auto lay = [&](std::map<std::pair<int, int>, std::vector<Seg>>& to, const std::vector<V2d>& p) {
        for (std::size_t i = 1; i < p.size(); ++i) {
            std::set<std::pair<int, int>> in;
            const double l = len(p[i] - p[i - 1]);
            for (double s = 0; s < l + 10; s += 10) in.insert(cell(p[i - 1] + (p[i] - p[i - 1]) * ((std::min)(s, l) / (std::max)(l, 0.01))));
            for (const auto& c : in) to[c].push_back({p[i - 1], p[i]});
        }
    };
    for (const auto& [id, w] : osm.ways) {
        if (w.tags.empty()) continue;
        const auto &hw = tag(w.tags, "highway"), &bar_ = tag(w.tags, "barrier"), &made = tag(w.tags, "man_made");
        const bool under = tag(w.tags, "tunnel") == "yes" || std::atof(tag(w.tags, "layer").c_str()) < 0;
        const auto& surf = tag(w.tags, "surface");
        const bool rough = surf == "sand" || surf == "ground" || surf == "grass" || surf == "dirt" || surf == "earth" || surf == "gravel" || surf == "unpaved" || surf == "fine_gravel" || surf == "pebblestone";
        if ((hw == "pedestrian" || hw == "footway" || hw == "cycleway" || (hw == "path" && !surf.empty())) && !rough && !under) lay(walks, points(w));
        if (drivable(w.tags) && hw != "service" && !tag(w.tags, "name").empty() && !under) lay(streets, points(w));
        if (tag(w.tags, "natural") == "beach" && w.nodes.size() > 3 && w.nodes.front() == w.nodes.back()) sands.push_back(points(w));
        if ((!hw.empty() && !under) || made == "pier") lay(downs, points(w));
        if (bar_ == "fence" || bar_ == "wall" || bar_ == "handrail" || bar_ == "guard_rail") lay(fences, points(w));
    }
    if (walks.empty()) return;
    const auto near_ = [](const std::map<std::pair<int, int>, std::vector<Seg>>& g, V2d p, int n = 1) {
        double best = 1e9;
        const auto c = cell(p);
        for (int a = -n; a <= n; ++a)
            for (int b = -n; b <= n; ++b)
                if (const auto it = g.find({c.first + a, c.second + b}); it != g.end())
                    for (const auto& [u, v] : it->second) best = (std::min)(best, seg_dist(p, u, v));
        return best;
    };
    seafront::Site at;
    at.walk = [&](V2d p) { return near_(walks, p); };
    at.street = [&](V2d p) { return near_(streets, p, 3); };
    at.free = [&](V2d p, double by) {
        if (road_gap(p) < by || rail_lines.nearest(p, by + 1.7).gap < by + 1.6) return false;
        if (std::any_of(sands.begin(), sands.end(), [&](const std::vector<V2d>& s) { return s.size() > 2 && wires::on(s, p, 0); })) return false; // (on the beach itself)
        for (const V2d o : {V2d{0, 0}, V2d{by, 0}, V2d{-by, 0}, V2d{0, by}, V2d{0, -by}})
            if (area_at(p + o, 1u) >= 0) return false;
        return true;
    };
    at.passed = [&](V2d a, V2d b) { return near_(downs, (a + b) * 0.5) < 1.6 && [&] { // (one that crosses, not one that runs along)
        const auto it = downs.find(cell((a + b) * 0.5));
        if (it == downs.end()) return false;
        const V2d d = norm(b - a), m = (a + b) * 0.5, r = right_of(d) * 2.5;
        return std::any_of(it->second.begin(), it->second.end(), [&](const Seg& s) { return std::fabs(dot(norm(s.second - s.first), d)) < 0.8 && seg_dist(m, s.first, s.second) < 1.6 && (seg_dist(m + r, s.first, s.second) < 2.4 || seg_dist(m - r, s.first, s.second) < 2.4); });
    }(); };
    at.fenced = [&](V2d p) { return near_(fences, p) < 3; };
    seafront::Plan plan;
    for (const auto* w : coast) seafront::along(points(*w), at, plan);

    struct Part {
        o3d::WritableMesh m;
        double z = 0;
    };
    std::map<TileKey, Part> parts;
    const double span = fr.tile_span();
    const auto draw = [&](V2d p, auto&& what) {
        TileKey t;
        fr.tile_of(p, t.first, t.second);
        if (!tile_order.count(t)) return;
        auto& c = parts[t];
        if (c.m.materials.empty()) decor::begin(c.m), c.z = terrain(p);
        const V2d o = fr.tile_origin(t.first, t.second) + V2d{span / 2, span / 2};
        const double k = fr.scale(t.second), z0 = c.z;
        what(c.m, [=](V2d a, double z) { return decor::V3{(a.x - o.x) * k, (a.y - o.y) * k, z - z0}; });
    };
    using namespace decor;
    double metres = 0;
    for (const auto& r : plan.rails) {
        std::vector<double> z;
        for (const V2d p : r) z.push_back(terrain(p));
        for (std::size_t i = 0; i < r.size(); ++i) {
            draw(r[i], [&](o3d::WritableMesh& m, auto&& to) { bar(m, to(r[i], z[i] - 0.4), to(r[i], z[i] + 1.1), 0.07, kWhite); });
            if (i == 0) continue;
            metres += len(r[i] - r[i - 1]);
            draw((r[i] + r[i - 1]) * 0.5, [&](o3d::WritableMesh& m, auto&& to) {
                for (const double h : {0.4, 0.75, 1.1}) bar(m, to(r[i - 1], z[i - 1] + h), to(r[i], z[i] + h), 0.05, kWhite);
            });
        }
    }
    int sheds = 0;
    for (const auto& s : plan.seats) {
        const double z = terrain(s.p);
        const V2d f = s.sea, r = right_of(f);
        sheds += s.shelter;
        draw(s.p, [&](o3d::WritableMesh& m, auto&& to) {
            const auto bench = [&](V2d c, V2d look, double half) { // its seat, its back, two feet
                const V2d side = right_of(look);
                block(m, to(c, z + 0.42), side, half, 0.22, to(c, z + 0.48).z, kWood);
                block(m, to(c - look * 0.24, z + 0.55), side, half, 0.03, to(c, z + 0.92).z, kWood);
                for (const double x : {-half + 0.15, half - 0.15}) block(m, to(c + side * x, z - 0.2), side, 0.04, 0.2, to(c, z + 0.42).z, kDark);
            };
            if (!s.shelter) return bench(s.p, f, 0.9);
            // a roof on six posts over two benches back to back, glass between them
            for (const double x : {-2.3, 0.0, 2.3})
                for (const double y : {-1.3, 1.3}) bar(m, to(s.p + r * x + f * y, z - 0.3), to(s.p + r * x + f * y, z + 2.45), 0.1, kGreen);
            block(m, to(s.p, z + 2.45), r, 2.75, 1.75, to(s.p, z + 2.6).z, kGreen);
            block(m, to(s.p, z + 2.6), r, 1.9, 0.9, to(s.p, z + 2.85).z, kGreen);
            block(m, to(s.p, z + 0.95), r, 2.25, 0.03, to(s.p, z + 2.3).z, kGlass);
            bench(s.p + f * 0.32, f, 2.1), bench(s.p - f * 0.32, f * -1.0, 2.1);
        });
    }
    for (auto& [t, c] : parts) {
        const std::string stem = "costanera_" + std::to_string(t.first) + "_" + std::to_string(t.second);
        if (c.m.triangles.empty() || !decor::write(sco_dir, stem, std::move(c.m), true)) continue;
        std::lock_guard<std::mutex> lk(abs_mu);
        sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        seafront_things[t] = {stem, c.z};
    }
    if (metres > 0) log::info("routegen: seafront: " + std::to_string(static_cast<int>(metres)) + " m of railing, " + std::to_string(plan.seats.size()) + " benches and shelters (" + std::to_string(sheds) + ")");
}

void Gen::add_seafront(map::MapTileData& t) {
    std::call_once(seafront_once, [&] { plan_seafront(); });
    if (const auto it = seafront_things.find(TileKey{t.grid_x, t.grid_y}); it != seafront_things.end())
        put(t, sco_dir / (it->second.first + ".sco"), fr.tile_origin(t.grid_x, t.grid_y) + V2d{fr.tile_span() / 2, fr.tile_span() / 2}, it->second.second, 0, {}, 0, true);
}
