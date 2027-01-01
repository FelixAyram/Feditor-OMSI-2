// Part of route_map_gen.cpp: each crossing made as its photo shows it (crossing_read.hpp, crossing_fit.hpp).

// What OpenStreetMap has round the crossings that tells of their shape: zebras, lights, signs, islands, kerbs, footways.
void Gen::load_hints() {
    isles = traffic_islands(osm, fr);
    std::vector<std::pair<std::int64_t, CrossHint>> v;
    const auto note = [](const Tags& t, std::initializer_list<const char*> keys) {
        std::string s;
        for (const char* k : keys)
            if (const auto& x = tag(t, k); !x.empty()) s += (s.empty() ? "" : ";") + std::string(k) + "=" + x;
        return s;
    };
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty()) continue;
        const std::string &h = tag(n.tags, "highway"), &c = tag(n.tags, "crossing"), &calm = tag(n.tags, "traffic_calming"), &rail = tag(n.tags, "railway");
        CrossHint q;
        q.at = {fr.to_plane(n.lat, n.lon)};
        const auto put = [&](CrossHint::Kind k) {
            q.kind = k;
            q.tag = note(n.tags, {"highway", "crossing", "crossing:markings", "crossing:island", "crossing:signals", "traffic_calming", "traffic_signals", "direction", "traffic_signals:direction", "surface", "kerb"});
            v.push_back({id, q});
        };
        if (h == "traffic_signals" || c == "traffic_signals") put(CrossHint::signals);
        if ((h == "crossing" || !c.empty()) && rail != "level_crossing" && rail != "crossing") put(CrossHint::zebra);
        if (h == "stop") put(CrossHint::stop);
        if (h == "give_way") put(CrossHint::give_way);
        if (calm == "island" || tag(n.tags, "crossing:island") == "yes") put(CrossHint::island);
        else if (calm == "bump" || calm == "hump" || calm == "table" || calm == "cushion") put(CrossHint::bump);
    }
    for (const auto& [id, w] : osm.ways) {
        const std::string &h = tag(w.tags, "highway"), &foot = tag(w.tags, "footway"), &area = tag(w.tags, "area:highway");
        CrossHint q;
        if (tag(w.tags, "traffic_calming") == "island" || area == "traffic_island") q.kind = CrossHint::island;
        else if (tag(w.tags, "barrier") == "kerb") q.kind = CrossHint::kerb_line;
        else if (h == "footway" || h == "path" || h == "pedestrian") q.kind = foot == "crossing" || tag(w.tags, "path") == "crossing" ? CrossHint::zebra : CrossHint::footway;
        else continue;
        for (const auto n : w.nodes)
            if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) q.at.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (q.at.size() < 2) continue;
        q.tag = note(w.tags, {"footway", "crossing", "crossing:markings", "crossing:island", "crossing:signals", "traffic_calming", "area:highway", "landuse", "surface", "width", "kerb"});
        v.push_back({id, std::move(q)});
    }
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second.kind < b.second.kind; });
    for (auto& [id, q] : v) {
        const int k = static_cast<int>(hints.size());
        std::set<std::pair<int, int>> cells;
        for (std::size_t i = 0; i < q.at.size(); ++i) {
            const V2d a = q.at[i ? i - 1 : 0], d = q.at[i] - a;
            const int m = 1 + static_cast<int>(len(d) / 20);
            for (int j = 0; j <= m; ++j) cells.insert(cell(a + d * (static_cast<double>(j) / m)));
        }
        for (const auto& c : cells) hint_grid[c].push_back(k);
        hints.push_back(std::move(q));
    }
}

std::vector<CrossHint> Gen::hints_at(V2d c, double r) {
    std::call_once(hints_once, [&] { load_hints(); });
    std::set<int> near_;
    const auto lo = cell(c - V2d{r, r}), hi = cell(c + V2d{r, r});
    for (int a = lo.first; a <= hi.first; ++a)
        for (int b = lo.second; b <= hi.second; ++b)
            if (const auto it = hint_grid.find({a, b}); it != hint_grid.end()) near_.insert(it->second.begin(), it->second.end());
    std::vector<CrossHint> out;
    for (const int i : near_) {
        const auto& q = hints[static_cast<std::size_t>(i)];
        double d = len(q.at[0] - c);
        for (std::size_t k = 1; k < q.at.size(); ++k) d = (std::min)(d, seg_dist(c, q.at[k - 1], q.at[k]));
        if (d > r) continue;
        out.push_back(q);
        for (auto& p : out.back().at) p = p - c; // (the arms' own coordinates)
    }
    return out;
}

// The traffic islands mapped on a crossing's own ground, from its middle.
std::vector<editor::RealIsland> Gen::mapped_islands(int ci) {
    std::call_once(hints_once, [&] { load_hints(); });
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    double reach = 22; // as far as its mouths
    for (const int ei : c.edges) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.pieces.empty()) continue;
        for (const bool b : {false, true})
            if ((b ? e.b : e.a) == ci) reach = (std::max)(reach, len(spot(e, b ? e.length : 0.0).p - c.c));
    }
    reach = (std::min)(reach + 8, 90.0);
    std::vector<editor::RealIsland> out;
    for (const auto& i : isles) {
        double d = 1e9;
        for (std::size_t k = 0; k < i.rim.size(); ++k) d = (std::min)(d, seg_dist(c.c, i.rim[k], i.rim[(k + 1) % i.rim.size()]));
        if (d > reach) continue;
        // (a long median: what is within reach of it)
        std::vector<V2d> p;
        for (const V2d q : i.rim) p.push_back(q - c.c);
        for (const V2d n : {V2d{1, 0}, V2d{-1, 0}, V2d{0, 1}, V2d{0, -1}}) {
            std::vector<V2d> w;
            for (std::size_t k = 0; k < p.size(); ++k) {
                const V2d a = p[k], b = p[(k + 1) % p.size()];
                const double x = reach - dot(a, n), y = reach - dot(b, n);
                if (x >= 0) w.push_back(a);
                if ((x >= 0) != (y >= 0)) w.push_back(a + (b - a) * (x / (x - y)));
            }
            p = std::move(w);
        }
        double area = 0;
        for (std::size_t k = 0; k < p.size(); ++k) area += 0.5 * cross(p[k], p[(k + 1) % p.size()]);
        if (p.size() < 3 || area < 2) continue;
        editor::RealIsland q;
        for (const V2d v : p) q.x.push_back(static_cast<float>(v.x)), q.y.push_back(static_cast<float>(v.y));
        q.green = i.green, q.mapped = true;
        out.push_back(std::move(q));
    }
    return out;
}

// Does the photo show this crossing, so that it is worth one of its own?
bool Gen::photo_crossing(int ci) const {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    return opt.aerials && opt.aerial_crossings && !c.joint && has_aerial(c.c);
}

// The crossing just made, tried with other kerbs, islands and marks: r and p become the one that is most like the photo.
// False: it stays as it was.
bool Gen::fit_photo(int ci, const std::vector<map::SplineInst>& arms, editor::JunctionParams& p, editor::JunctionResult& r, const SeenAt& photo) {
    // (one street that runs on with other lanes has no corners to read: its kerbs were pushed out over what the photo has
    // beside it, on both sides, and it looked like a bus bay where there is none)
    if (!r.error.empty() || r.arms.size() < (p.kind == 1 ? 1u : 3u) || !photo_crossing(ci)) return false;
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    double reach = p.kind == 1 ? p.ring_radius + 4.0 : 0.0;
    for (const auto& a : r.arms) reach = (std::max)(reach, std::hypot(a.mouth_x, a.mouth_y) + 0.5 * a.road_width);
    reach = (std::clamp)(reach + 12.0, 25.0, 60.0);
    const auto beside = streets_beside(ci);
    // (asphalt out of the streets is no flaw where the photo shows it as road. Where it shows crowns, shade or grass only
    // a corner's worth may come in: a verge under its trees stays. The ways are always the map's; the crossing as it was
    // comes first.)
    double had = -1;
    const auto flaws = [&, ways = p.ways](const editor::JunctionResult& q, const editor::JunctionParams& with) {
        editor::JunctionParams w;
        w.kind = with.kind;
        w.ways = ways;
        auto f = flaws_of(q, w, beside, &photo);
        if (had < 0) had = f.extra;
        const double more = (std::max)(0.0, f.extra - had - 20.0);
        f.extra = 0;
        return f.score() + more * 0.5;
    };
    const auto seen = read_crossing(r.arms, photo, hints_at(c.c, reach + 10), reach);
    const auto key = r.src ? fit_key(arms, r, seen) : 0;
    if (r.src)
        if (const int known = fit_before(ci, key, arms, p, r); known >= 0) return known > 0;
    auto f = fit_crossing(arms, opt.omsi_root, p, r, seen, flaws);
    if (r.src) keep_fit(ci, key, arms, f);
    ++n_compared;
    like_was += std::llround(f.like_before * 1e4);
    like_now += std::llround(f.like * 1e4);
    char b[160];
    std::snprintf(b, sizeof(b), "routegen crossing %d: like its photo %.1f %% -> %.1f %% (photo %.0f %%, %d tried)", ci, f.like_before * 100, f.like * 100, seen.sure * 100.0, f.tried);
    log::info(b + (f.why.empty() ? std::string() : ": " + f.why));
    if (!f.better) return false;
    ++n_better;
    p = std::move(f.prm);
    r = std::move(f.made);
    return true;
}
