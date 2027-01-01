// Part of route_map_gen.cpp: what the measured heights of the leaves (footprints.hpp, CanopyHeights) make of the trees: the
// closed woods as one surface from where nobody comes near them any more, and those past the map's edge.

// Asked for while the streets, the heights and the photos are. Without an answer the trees are the photo's, as ever.
void Gen::fetch_leaves(const std::vector<Box>& boxes, const fs::path& cache) {
    if (!opt.trees || cross_only) return;
    const auto t0 = std::chrono::steady_clock::now();
    const double most = 60 + 0.7 * static_cast<double>(boxes.size()); // s: a server that hardly answers holds nobody up
    std::string why;
    const bool ok = leaves.load(boxes, false, cache, [&] { return job.cancelled() || std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() > most; }, why);
    if (!why.empty()) log::warn("routegen: leaves: " + why);
    log::info("routegen: leaves " + std::string(ok ? "" : "not had ") + "in " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
}

std::vector<float> Gen::leaves_on(TileKey k) const {
    if (leaves.empty()) return {};
    double la = 0, lo = 0;
    fr.to_latlon(fr.tile_origin(k.first, k.second) + V2d{fr.tile_span() * 0.5, fr.tile_span() * 0.5}, la, lo);
    return leaves.over(la, lo);
}

// From where somebody looks at p: as street_within, also from the lines' own tracks, but from no tunnel.
double Gen::way_within(V2d p, double most) const {
    double best = 1e9;
    const auto c = cell(p);
    const auto take = [&](V2d q, double half, double z) {
        if (const double d = len(p - q) - half; d < best && terrain(q) < z + 6) best = d;
    };
    for (int r = 0; (r - 1) * 40.0 - 15 < (std::min)(best, most); ++r)
        for (int a = -r; a <= r; ++a)
            for (int b = -r; b <= r; b += (a == -r || a == r || r == 0) ? 1 : 2 * r) {
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second) take(rs[static_cast<std::size_t>(i)].p, rs[static_cast<std::size_t>(i)].half, rs[static_cast<std::size_t>(i)].z);
                if (const auto it = rail_z_at.find({c.first + a, c.second + b}); it != rail_z_at.end())
                    for (const int i : it->second) take(rail_z[static_cast<std::size_t>(i)].p, 2.0, rail_z[static_cast<std::size_t>(i)].z);
            }
    return best;
}

// How high a tree with a crown of r may be at p: under and close beside a deck or a monorail's beam lower than that. (One
// no higher than a car is a street like another: leaves hang over it.)
double Gen::tree_most(V2d p, double r) const {
    constexpr double kDeck = 1.3, kLow = 3.5; // how deep they are; over the ground
    double most = 1e9;
    const double g = terrain(p);
    const auto c = cell(p);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                for (const int i : it->second)
                    if (const auto& q = rs[static_cast<std::size_t>(i)]; q.lv > 0 && q.z - g > kLow) most = (std::min)(most, under_deck(len(p - q.p) - q.half, q.z - kDeck - g, r));
    if (double z = 0; !rail_z.empty() && rail_height(p, r * 0.9 + 0.8 + 2.2, z) && z - g > kLow) most = (std::min)(most, under_deck(-1, z - kDeck - g, r));
    return most;
}

// A tile's woods by cells of some seven metres, whoever is near: as high as their leaves, 0 none. Where the heights are not
// known, the woods the map has, where its photo does not show them cut.
std::vector<float> Gen::wood_on(TileKey k, const std::vector<float>& leaf, int n) {
    auto v = leaf.empty() ? std::vector<float>(static_cast<std::size_t>(n) * static_cast<std::size_t>(n), -1.f) : wood_cells(leaf, 512, n);
    const V2d org = fr.tile_origin(k.first, k.second);
    const double step = fr.tile_span() / n;
    const auto it = lots.find(k);
    std::vector<const Area*> woods;
    for (const auto& a : areas)
        if (a.kind == 4 && a.hi.x > org.x && a.hi.y > org.y && a.lo.x < org.x + fr.tile_span() && a.lo.y < org.y + fr.tile_span()) woods.push_back(&a);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            auto& h = v[static_cast<std::size_t>(y * n + x)];
            const V2d p = org + V2d{(x + 0.5) * step, (y + 0.5) * step};
            if (h < 0) {
                h = 0;
                if (std::none_of(woods.begin(), woods.end(), [&](const Area* a) { return in_area(*a, p); })) continue;
                if (const int g = grows(p); g == Greenery::lawn || (g == Greenery::other && light_of(clear_color(p, 2)) > 72)) continue;
                h = 10.f + static_cast<float>(hash_of(static_cast<std::int64_t>(std::floor(p.x / 25)), static_cast<std::int64_t>(std::floor(p.y / 25))) % 5);
            }
            if (h <= 0) continue;
            for (const V2d d : {V2d{0, 0}, V2d{-0.5, -0.5}, V2d{0.5, -0.5}, V2d{0.5, 0.5}, V2d{-0.5, 0.5}}) { // (a house, a lake: newer than the leaves)
                const V2d q = p + d * step;
                if (area_at(q, 0x3) >= 0 || (it != lots.end() && std::any_of(it->second.begin(), it->second.end(), [&](const Lot& l) { return len(l.c - q) < 60 && in_ring(l.h.poly, q); }))) h = 0;
                if (h <= 0) break;
            }
        }
    return v;
}

// cells: wood_on, n x n; away: how far each four of them are from a way. The woods from `from` m on, and `alone`: the trees
// by themselves that there was no room for among the tile's objects.
void Gen::add_forest(map::MapTileData& t, std::vector<float> cells, int n, const std::vector<float>& away, double from, const std::vector<Crown>& alone) {
    constexpr int kMost = 24000, kAlone = 140; // triangles, trees
    const TileKey k{t.grid_x, t.grid_y};
    const V2d org = fr.tile_origin(k.first, k.second);
    const double span = fr.tile_span(), m = fr.scale(k.second);
    keep_far(cells, n, away, from);
    // the neighbours' woods: where one goes on there, its edge is no edge. (No neighbour: the country past the map's edge has it)
    std::vector<float> beyond[4];
    static constexpr int kTo[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (int e = 0; e < 4; ++e) {
        const TileKey q{k.first + kTo[e][0], k.second + kTo[e][1]};
        const auto on_edge = [&](int i, bool mine) { // the cell along the edge, of this tile's or of the neighbour's
            const bool low = (e % 2 == 0) == mine;
            return static_cast<std::size_t>(e < 2 ? i * n + (low ? 0 : n - 1) : (low ? 0 : n - 1) * n + i);
        };
        auto& b = beyond[e];
        b.assign(static_cast<std::size_t>(n), 0.f);
        const bool before = !tile_order.count(q) && ctx.count(q); // (enlarging a map: a tile it has)
        if (before) {
            bool has = false; // (one made before there were woods has none to go on into)
            std::error_code ec;
            const std::string stem = "bosque_" + std::to_string(q.first) + "_" + std::to_string(q.second) + "_";
            for (int i = 0; i < kForestParts * kForestParts && !has; ++i) has = fs::exists(sco_dir / (stem + std::to_string(i / kForestParts) + "_" + std::to_string(i % kForestParts) + ".sco"), ec);
            if (!has) continue;
        }
        const auto there = (before || tile_order.count(q)) && std::any_of(cells.begin(), cells.end(), [](float h) { return h > 0; }) ? wood_on(q, leaves_on(q), n) : std::vector<float>();
        for (int i = 0; i < n; ++i) {
            const float h = there.empty() ? cells[on_edge(i, true)] : there[on_edge(i, false)];
            const V2d p = org + V2d{(e < 2 ? (e == 0 ? -0.5 : n + 0.5) : i + 0.5) * span / n, (e < 2 ? i + 0.5 : (e == 2 ? -0.5 : n + 0.5)) * span / n};
            if (h > 0 && (there.empty() || cells[on_edge(i, true)] <= 0 || way_within(p, from) > from)) b[static_cast<std::size_t>(i)] = h;
        }
    }
    double la = 0, lo = 0;
    fr.to_latlon(org + V2d{span * 0.5, span * 0.5}, la, lo);
    auto plan = plan_forest(cells, n, away, beyond, span * m, firs_of_100(la, lo, terrain(org + V2d{span * 0.5, span * 0.5})), kMost);
    std::map<std::pair<int, int>, o3d::WritableMesh> parts;
    const auto mid = [&](int px, int py) { return org + V2d{(px + 0.5) * span / kForestParts, (py + 0.5) * span / kForestParts}; };
    for (auto& p : plan.parts) {
        const V2d c = mid(p.px, p.py);
        p.c.x -= (c.x - org.x) * m, p.c.y -= (c.y - org.y) * m;
        // (over the whole world one row of numbers: two tiles' cells beside each other are the same size)
        const std::int64_t cells_a_side = p.c.n * kForestParts;
        p.c.gx += k.first * cells_a_side, p.c.gy += k.second * cells_a_side;
        p.c.ground = [&, c, z0 = terrain(c)](double x, double y) { return terrain(c + V2d{x / m, y / m}) - z0; };
        decor::canopy(parts[{p.px, p.py}], p.c);
    }
    int single = 0;
    for (const auto& q : alone) {
        if (single >= kAlone || plan.triangles + (single + 1) * 36 > kMost) break;
        const V2d p{q.x, q.y};
        const int px = (std::clamp)(static_cast<int>((p.x - org.x) / span * kForestParts), 0, kForestParts - 1), py = (std::clamp)(static_cast<int>((p.y - org.y) / span * kForestParts), 0, kForestParts - 1);
        auto& mesh = parts[{px, py}];
        decor::begin(mesh);
        const V2d at = (p - mid(px, py)) * m;
        decor::wood(mesh, {at.x, at.y, terrain(p) - terrain(mid(px, py))}, (std::max)(1.6, q.r), q.high, hash_of(static_cast<std::int64_t>(p.x * 4), static_cast<std::int64_t>(p.y * 4)));
        ++single;
    }
    int made_ = 0;
    for (auto& [q, mesh] : parts) {
        const std::string stem = "bosque_" + std::to_string(k.first) + "_" + std::to_string(k.second) + "_" + std::to_string(q.first) + "_" + std::to_string(q.second);
        if (mesh.triangles.empty() || !decor::write(sco_dir, stem, std::move(mesh), true)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), mid(q.first, q.second), terrain(mid(q.first, q.second)), 0, {}, 0, true);
        ++made_;
    }
    if (made_) log::info("routegen: tile " + std::to_string(k.first) + " " + std::to_string(k.second) + ": woods from " + std::to_string(static_cast<int>(from)) + " m on in " + std::to_string(made_) + " pieces, " + std::to_string(plan.triangles) + " triangles, and " + std::to_string(single) + " trees");
}

// Past the map's edge: the woods and the trees where they are, on a tile there is not. -1: nothing is known there.
// wet: no trees there; real, drawn: the ground's height and that of the few faces it is drawn with.
int Gen::far_woods(o3d::WritableMesh& mesh, const CanopyHeights& all, TileKey k, V2d mid, double m, int away, const std::function<bool(V2d)>& wet, const std::function<double(V2d)>& real, const std::function<double(V2d)>& drawn) const {
    const V2d org = fr.tile_origin(k.first, k.second), o = org + V2d{fr.tile_span() * 0.5, fr.tile_span() * 0.5};
    const double span = fr.tile_span();
    decor::Canopy c;
    c.n = (std::max)(6, static_cast<int>(std::lround(span * m / (away <= 1 ? 14.0 : away == 2 ? 20.0 : 32.0))));
    c.step = span * m / c.n, c.x = (org.x - mid.x) * m, c.y = (org.y - mid.y) * m;
    c.gx = static_cast<std::int64_t>(k.first) * c.n, c.gy = static_cast<std::int64_t>(k.second) * c.n;
    double la = 0, lo = 0;
    fr.to_latlon(o, la, lo);
    c.firs = firs_of_100(la, lo, real(o));
    c.foot = 8; // (the ground there is drawn with a face every 80 m: the edge goes down to wherever that lies)
    const auto there = [&](double x, double y) { return mid + V2d{x / m, y / m}; };
    c.ground = [&](double x, double y) { return (std::max)(real(there(x, y)), drawn(there(x, y))); };
    CanopyView look(all);
    const auto high = [&](double x, double y) {
        double a = 0, b = 0;
        fr.to_latlon(there(x, y), a, b);
        return look.at(a, b);
    };
    const auto ends = [&](double x, double y) { // beside a street of the map: seen from there it has an edge
        TileKey q;
        fr.tile_of(there(x, y), q.first, q.second);
        return tile_order.count(q) && way_within(there(x, y), 45) < 45;
    };
    return decor::far_canopy(mesh, std::move(c), high, [&](double x, double y) { return wet(there(x, y)); }, ends, away <= 1 ? 160 : away == 2 ? 70 : 0);
}
