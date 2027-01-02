// Part of route_map_gen.cpp: a line of a railway as the map's own line. Its track is laid whole, over its bridges too, with
// a profile a train can climb; its stations have their stop on the track and people on the platform, and its trips run on it.

// The tracks of the lines, each stretch once: cut where two of them part or meet. r.chain: the stretches in the order driven.
std::vector<Edge> Gen::rail_chains() {
    std::vector<Edge> out;
    std::map<std::int64_t, std::set<std::int64_t>> beside_; // node -> the ones next to it on any of the lines
    std::set<std::int64_t> cut;
    std::map<EditSeg, const OWay*> way;
    own_rails.clear();
    for (auto& r : routes) {
        if (!r.rail || r.nodes.size() < 2) continue;
        cut.insert(r.nodes.front()), cut.insert(r.nodes.back());
        for (std::size_t i = 0; i + 1 < r.nodes.size(); ++i) {
            if (r.nodes[i] == r.nodes[i + 1]) continue;
            beside_[r.nodes[i]].insert(r.nodes[i + 1]), beside_[r.nodes[i + 1]].insert(r.nodes[i]);
            own_rails.insert(edit_seg(r.nodes[i], r.nodes[i + 1]));
        }
    }
    high_rails = own_rails;
    for (const auto& [n, v] : beside_)
        if (v.size() != 2) cut.insert(n);
    for (const auto& [id, w] : osm.ways)
        if (!tag(w.tags, "railway").empty())
            for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
                if (const auto s = edit_seg(w.nodes[i], w.nodes[i + 1]); own_rails.count(s)) way.emplace(s, &w);
    if (metro_on) { // where it goes under the ground, too
        std::map<std::int64_t, int> on; // 1: in the open, 2: in a tunnel
        for (const auto& [s, w] : way)
            for (const auto n : {s.first, s.second}) on[n] |= under_ground(w->tags) ? 2 : 1;
        for (const auto& [n, k] : on)
            if (k == 3) cut.insert(n);
    }
    const auto at = [&](std::int64_t n) {
        const auto& q = osm.nodes.at(n);
        return fr.to_plane(q.lat, q.lon);
    };
    for (const auto& r : routes) // (a monorail where it goes under the ground: each part with its own height)
        if (r.rail)
            for (const auto n : track_breaks(r.nodes, [&](std::int64_t a, std::int64_t b) {
                     const auto w = way.find(edit_seg(a, b));
                     return w == way.end() ? -1 : is_monorail(w->second->tags) && !raised_monorail(w->second->tags) ? 1 : 0;
                 })) cut.insert(n);
    std::map<EditSeg, std::pair<int, std::int64_t>> laid; // step -> its stretch, the node it is entered by there
    for (auto& r : routes) {
        if (!r.rail) continue;
        r.chain.clear();
        for (std::size_t a = 0; a + 1 < r.nodes.size();) {
            if (r.nodes[a] == r.nodes[a + 1]) {
                ++a;
                continue;
            }
            std::size_t b = a + 1;
            while (b + 1 < r.nodes.size() && !cut.count(r.nodes[b])) ++b;
            const auto first = edit_seg(r.nodes[a], r.nodes[a + 1]);
            auto it = laid.find(first);
            if (it == laid.end()) {
                Edge e;
                std::map<const OWay*, int> most;
                for (std::size_t i = a; i <= b; ++i) {
                    if (!osm.nodes.count(r.nodes[i])) continue;
                    e.osm.push_back(r.nodes[i]), e.pts.push_back(at(r.nodes[i]));
                    if (i > a) {
                        const auto s = edit_seg(r.nodes[i - 1], r.nodes[i]);
                        laid.emplace(s, std::pair{static_cast<int>(out.size()), r.nodes[i - 1]});
                        if (const auto w = way.find(s); w != way.end()) ++most[w->second];
                    }
                }
                const OWay* w = nullptr;
                for (const auto& [q, n] : most)
                    if (!w || n > most[w]) w = q;
                if (w) e.way = e.way_a = e.way_b = w->id, e.tags = w->tags;
                e.highway = "railway", e.cls = RoadClass{}, e.cls.bike = true;
                // (it goes on from the stretch before and into the next one without a corner)
                V2d t0{}, t1{};
                const bool h0 = a > 0 && r.nodes[a - 1] != r.nodes[a + 1], h1 = b + 1 < r.nodes.size() && r.nodes[b + 1] != r.nodes[b - 1];
                if (h0) t0 = norm(at(r.nodes[a + 1]) - at(r.nodes[a - 1]));
                if (h1) t1 = norm(at(r.nodes[b + 1]) - at(r.nodes[b - 1]));
                e.pts = smooth_line(e.pts, h0 ? &t0 : nullptr, h1 ? &t1 : nullptr);
                for (std::size_t i = 1; i < e.pts.size(); ++i) e.length += len(e.pts[i] - e.pts[i - 1]);
                e.lift = {0.06, 0.06};
                out.push_back(std::move(e));
                it = laid.find(first);
            }
            r.chain.push_back({it->second.first, it->second.second == r.nodes[a]});
            a = b;
        }
    }
    own_chains = out.size();
    // Railways and tramways that go over a street by a bridge, whether a line of the map runs on them or not: laid whole, as
    // those are. (Not a tramway in a street that has a bridge itself: it goes over by that one, lay_rails.)
    // (left out, there was a gap in the tracks at every bridge)
    {
        const auto over = [&](const OWay& w) { return raised_monorail(w.tags) || (!tag(w.tags, "bridge").empty() && tag(w.tags, "bridge") != "no" && !on_street_bridge(w)); };
        std::map<EditSeg, const OWay*> decks_;
        for (const auto& [id, w] : osm.ways)
            if (!tag(w.tags, "railway").empty() && over(w) && (tag(w.tags, "tunnel").empty() || raised_monorail(w.tags)))
                for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) decks_.emplace(edit_seg(w.nodes[i], w.nodes[i + 1]), &w);
        if (!decks_.empty())
            for (auto& e : rail_paths(osm, fr, [&](V2d p) { return tile_near(p, nullptr, 200); }, own_rails, [&](const OWay& w) { return over(w) && std::atoi(tag(w.tags, "layer").c_str()) >= 0; })) {
                std::vector<std::pair<EditSeg, const OWay*>> on;
                for (std::size_t i = 0; i + 1 < e.osm.size(); ++i)
                    if (const auto it = decks_.find(edit_seg(e.osm[i], e.osm[i + 1])); it != decks_.end()) on.push_back(*it);
                if (on.empty()) continue;
                for (const auto& [s, w] : on) way.emplace(s, w);
                for (std::size_t i = 0; i + 1 < e.osm.size(); ++i) high_rails.insert(edit_seg(e.osm[i], e.osm[i + 1]));
                out.push_back(std::move(e));
            }
    }
    if (out.empty()) return out;
    // their heights: the ground smoothed over 120 m, a street's where they cross it on the level, over the streets under their
    // bridges, and up and down to there as steep as such a line goes (deck_profile)
    std::map<EditSeg, int> bridge; // DeckPoint::deck
    for (const auto& [s, w] : way) {
        const auto &b = tag(w->tags, "bridge"), &rw = tag(w->tags, "railway");
        if (!b.empty() && b != "no") bridge[s] = b == "viaduct" || rw == "light_rail" || rw == "subway" ? 3 : 2;
        else if (raised_monorail(w->tags) || std::atoi(tag(w->tags, "layer").c_str()) > 0) bridge[s] = 1;
    }
    std::vector<std::pair<V2d, V2d>> decks;
    std::vector<int> deck_kind;
    for (const auto& [s, kind] : bridge) decks.push_back({at(s.first), at(s.second)}), deck_kind.push_back(kind);
    std::map<std::pair<int, int>, std::vector<std::size_t>> deck_at;
    for (std::size_t i = 0; i < decks.size(); ++i)
        for (double q = 0, l = len(decks[i].second - decks[i].first); q <= l + 20; q += 20) {
            auto& v = deck_at[cell(decks[i].first + (decks[i].second - decks[i].first) * ((std::min)(q, l) / (std::max)(l, 0.01)))];
            if (v.empty() || v.back() != i) v.push_back(i);
        }
    const auto on_bridge = [&](V2d p) {
        const auto c = cell(p);
        int kind = 0;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = deck_at.find({c.first + x, c.second + y}); it != deck_at.end())
                    for (const auto i : it->second) {
                        const auto& [a, b] = decks[i];
                        const double l2 = (std::max)(dot(b - a, b - a), 1e-6), t = (std::clamp)(dot(p - a, b - a) / l2, 0.0, 1.0);
                        if (len(p - a - (b - a) * t) < 3) kind = (std::max)(kind, deck_kind[i]);
                    }
        return kind;
    };
    rail_z.clear(), rail_z_at.clear();
    constexpr double kStep = 5;
    struct Run { // one track: its points, how far it is lifted for its bridges
        std::vector<RailZ> v;
        std::vector<double> z, fix;
        double step = 0;
        bool mono = false;
        double sunk = 0; // (raillevel::kSunk; a tram's rails are let into the street)
    };
    std::vector<Run> runs;
    std::vector<DeckRun> lines; // the same ones, for level_decks
    for (const auto& e : out) {
        const int n = (std::max)(1, static_cast<int>(std::lround(e.length / kStep)));
        Run r;
        DeckRun line;
        auto& v = r.v;
        const auto& rw = tag(e.tags, "railway");
        r.mono = raised_monorail(e.tags); // (monorail_profiles: only the ground is wanted here)
        if (rw == "rail") r.sunk = raillevel::kSunk;
        if (rw == "light_rail" || rw == "tram" || rw == "narrow_gauge") line.slope = 0.04;
        double run = 0;
        std::size_t k = 0;
        for (int i = 0; i <= n; ++i) {
            const double want = e.length * i / n;
            while (k + 2 < e.pts.size() && run + len(e.pts[k + 1] - e.pts[k]) < want) run += len(e.pts[k + 1] - e.pts[k]), ++k;
            const double l = len(e.pts[k + 1] - e.pts[k]);
            RailZ q;
            q.p = e.pts[k] + (e.pts[k + 1] - e.pts[k]) * (l > 0 ? (std::clamp)((want - run) / l, 0.0, 1.0) : 0.0);
            const int kind = on_bridge(q.p);
            q.deck = kind > 0;
            q.z = natural(q.p);
            v.push_back(q);
            DeckPoint d{q.z, -1e9, r.mono ? 0 : kind};
            if (d.deck)
                if (const Beside by = beside(q.p); by.side <= 0) d.over = by.z + 5.9;
            line.p.push_back(q.p), line.at.push_back(d);
        }
        r.step = line.step = e.length / n;
        runs.push_back(std::move(r)), lines.push_back(std::move(line));
    }
    // Where a track ends on another (a switch) the two are one: the one that is lifted for a bridge lifts the other, going down
    // along it by the same slope. (Each on its own, there was a step of metres in the middle of a viaduct.)
    std::vector<LiftJoin> joins;
    for (std::size_t a = 0; a < runs.size(); ++a)
        for (const std::size_t at_ : {std::size_t{0}, runs[a].v.size() - 1})
            for (std::size_t b = 0; b < runs.size(); ++b)
                for (std::size_t i = 0; b != a && i + 1 < runs[b].v.size(); ++i) {
                    const V2d p = runs[a].v[at_].p, q = runs[b].v[i].p, d = runs[b].v[i + 1].p - q;
                    if (std::fabs(p.x - q.x) > 12 || std::fabs(p.y - q.y) > 12) continue;
                    const double t = (std::clamp)(dot(p - q, d) / (std::max)(dot(d, d), 1e-6), 0.0, 1.0);
                    if (len(p - q - d * t) > 0.5) continue;
                    joins.push_back({a, at_, b, i, t});
                    break;
                }
    level_decks(lines);
    { // (one that ends up on another's bridge: that one goes on from its banks)
        bool any = false;
        for (const auto& j : joins) {
            const auto &a = lines[j.run], &b = lines[j.other];
            if (!a.at[j.at].deck || !b.at[j.i].deck || !b.at[j.i + 1].deck) continue;
            double h = b.is.z[j.i] + (b.is.z[j.i + 1] - b.is.z[j.i]) * j.f;
            if (const double s = (static_cast<double>(j.i) + j.f) * b.step; s < 1 || s > b.step * static_cast<double>(b.at.size() - 1) - 1) h = (std::max)(h, a.is.z[j.at]); // (both end there)
            double& q = j.at == 0 ? lines[j.run].ends.a : lines[j.run].ends.b;
            q = std::isnan(q) ? h : (std::max)(q, h), any = true;
        }
        if (any) level_decks(lines);
    }
    for (std::size_t i = 0; i < runs.size(); ++i) runs[i].z = std::move(lines[i].is.z), runs[i].fix = std::move(lines[i].is.lift);
    std::vector<MonoRun> mono;
    for (auto& r : runs)
        if (r.mono) mono.push_back({&r.v, &r.z, r.step});
    monorail_profiles(mono);
    {
        std::vector<std::vector<double>> lifts;
        std::vector<double> steps;
        for (auto& r : runs) lifts.push_back(std::move(r.fix)), steps.push_back(r.step);
        share_lifts(lifts, steps, joins);
        for (std::size_t i = 0; i < runs.size(); ++i) runs[i].fix = std::move(lifts[i]);
    }
    for (auto& r : runs) {
        auto &v = r.v;
        auto &z = r.z, &fix = r.fix;
        const double step = r.step;
        const int n = static_cast<int>(v.size()) - 1;
        if (r.sunk > 0) {
            std::vector<bool> held(z.size());
            for (std::size_t i = 0; i < z.size(); ++i) held[i] = v[i].deck || fix[i] > 0.05;
            const auto down = raillevel::cut_through(z, step, held);
            for (std::size_t i = 0; i < z.size(); ++i) z[i] -= down[i];
        }
        for (std::size_t i = 0; i < z.size(); ++i) z[i] += fix[i];
        // on the level across a street: its height there, let go over 50 m
        std::vector<std::pair<int, double>> level;
        for (int i = 0; i <= n; ++i) {
            const auto x = static_cast<std::size_t>(i);
            if (v[x].deck || fix[x] > 2.5) continue;
            const Beside by = beside(v[x].p);
            const bool plate = on_crossing(v[x].p);
            if (!plate && by.side > 0) continue;
            // (the street came to the rails' height already, at_the_rails: one much higher or lower is a bridge's end beside them)
            if (const double d = (plate ? on_plate(v[x].p, by.z) : by.z) - r.sunk - z[x]; std::fabs(d) < 1.5) level.push_back({i, d});
        }
        const int let = static_cast<int>(50 / step);
        for (int i = 0; i <= n && !level.empty(); ++i) {
            double s = 0, w = 0, most = 0;
            for (auto q = std::lower_bound(level.begin(), level.end(), std::pair{i - let, -1e9}); q != level.end() && q->first <= i + let; ++q) {
                const double f = 1.0 - std::abs(q->first - i) / (let + 1.0), g = f * f * f * f;
                s += q->second * g, w += g, most = (std::max)(most, f);
            }
            if (w > 0) v[static_cast<std::size_t>(i)].up = s / w * most * most * (3 - 2 * most);
        }
        for (std::size_t i = 0; i < z.size(); ++i) v[i].z = z[i] + v[i].up, v[i].up = fix[i];
    }
    // (what is left between them, the crossings on the level: let go over 60 m of the one that ends)
    for (const auto& j : joins) {
        auto &a = runs[j.run], &b = runs[j.other];
        const bool beam = a.mono || b.mono; // (it goes down to where it goes under the ground, not that part up to it, and as such a train can)
        if (beam && !a.mono && is_monorail(out[j.run].tags)) continue;
        const double d = b.v[j.i].z + (b.v[j.i + 1].z - b.v[j.i].z) * j.f - a.v[j.at].z, reach = beam ? (std::clamp)(std::fabs(d) * 30, 60.0, 250.0) : 60.0;
        for (std::size_t i = 0; i < a.v.size(); ++i) {
            const double out_ = std::fabs(static_cast<double>(i) - static_cast<double>(j.at)) * a.step / (std::min)(reach, a.step * static_cast<double>(a.v.size() - 1));
            if (out_ < 1) a.v[i].z += d * (1 - out_) * (1 - out_) * (1 + 2 * out_);
        }
    }
    for (std::size_t k = 0; k < runs.size(); ++k) {
        if (k < own_chains && metro_on && under_ground(out[k].tags)) continue; // (its height is sink_metro's)
        auto& v = runs[k].v;
        for (std::size_t i = 0; i < v.size(); ++i) {
            v[i].next = i + 1 < v.size() ? static_cast<int>(rail_z.size() + 1) : -1;
            rail_z_at[cell(v[i].p)].push_back(static_cast<int>(rail_z.size()));
            rail_z.push_back(v[i]);
        }
    }
    return out;
}

std::function<double(V2d)> Gen::at_the_rails(const std::vector<std::vector<V2d>>& rails) const {
    const std::function<double(V2d)> plain = [this](V2d p) { return height(p); };
    std::vector<std::vector<V2d>> streets;
    for (const auto& e : net.edges) {
        const auto set = [&](const char* k) { return !tag(e.tags, k).empty() && tag(e.tags, k) != "no"; };
        if (!e.inner && e.layer == 0 && !set("bridge") && !set("tunnel")) streets.push_back(e.pts);
    }
    auto pins = raillevel::pins_of(streets, rails, plain);
    if (!pins.empty()) log::info("routegen: streets brought to the rails' height at " + std::to_string(pins.size()) + " places");
    return raillevel::ground_at(std::move(pins), plain);
}

bool Gen::deck_along(V2d p, V2d d, double reach, double& z, double& gap) const {
    const auto c = cell(p);
    double best = 1e9;
    bool any = false;
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                for (const int i : it->second) {
                    const auto& r = rs[static_cast<std::size_t>(i)];
                    if (r.lv <= 0 || std::fabs(dot(r.d, d)) < 0.9) continue;
                    const double along = dot(p - r.p, r.d), side = std::fabs(cross(r.d, p - r.p));
                    // (in whose asphalt it lies, not whose sidewalk reaches it: a bridge's roadways can be at two heights)
                    const double key = (std::max)(0.0, side - r.road) * 10 + side;
                    if (std::fabs(along) > 6 || side - r.half >= reach || key >= best - (any ? 0.05 : 0.0)) continue;
                    // (between its points: the line to the next one)
                    double q = r.z;
                    for (const int j : {i - 1, i + 1})
                        if (j >= 0 && j < static_cast<int>(rs.size()))
                            if (const auto& o = rs[static_cast<std::size_t>(j)]; o.edge == r.edge && o.lv == r.lv)
                                if (const double l = dot(o.p - r.p, r.d); std::fabs(l) > 0.5 && std::fabs(l) < 12 && l * along > 0) q = r.z + (o.z - r.z) * (std::min)(1.0, along / l);
                    best = key, z = q, gap = side - r.road, any = true;
                }
    return any;
}

bool Gen::on_street_bridge(const OWay& w) const {
    if (tag(w.tags, "railway") != "tram" && tag(w.tags, "railway") != "light_rail") return false;
    if (tag(w.tags, "bridge").empty() || tag(w.tags, "bridge") == "no") return false;
    int on = 0, all = 0;
    for (std::size_t i = 1; i < w.nodes.size(); ++i) {
        const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]);
        if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
        const V2d p = fr.to_plane(a->second.lat, a->second.lon), q = fr.to_plane(b->second.lat, b->second.lon);
        const double l = len(q - p);
        for (double s = 2; s < l; s += 5) {
            double z = 0, gap = 0;
            ++all, on += deck_along(p + (q - p) * (s / l), norm(q - p), 5, z, gap);
        }
    }
    return all > 0 && on * 10 >= all * 7;
}

const Gen::RailZ* Gen::rail_height(V2d p, double reach, double& z) const {
    const RailZ* best = nullptr;
    double least = reach;
    const auto c = cell(p);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = rail_z_at.find({c.first + a, c.second + b}); it != rail_z_at.end())
                for (const int i : it->second) {
                    const auto& q = rail_z[static_cast<std::size_t>(i)];
                    if (q.next < 0) {
                        if (const double d = len(p - q.p); d < least) least = d, best = &q, z = q.z;
                        continue;
                    }
                    const auto& n = rail_z[static_cast<std::size_t>(q.next)];
                    const V2d s = n.p - q.p;
                    const double t = (std::clamp)(dot(p - q.p, s) / (std::max)(dot(s, s), 1e-9), 0.0, 1.0), d = len(p - q.p - s * t);
                    if (d < least) least = d, best = &q, z = q.z + (n.z - q.z) * t;
                }
    return best;
}

// The stations of each line, where the front of the train halts: at the far end of the platform, else 45 m past the middle.
void Gen::place_rail_stops() {
    rail_stops.clear();
    for (auto& r : routes) {
        if (!r.rail) continue;
        r.rail_way.clear(), r.rail_at.clear();
        // its way over the tracks as they were laid, and the metres each begins at
        double total = 0;
        std::vector<double> begins;
        for (const auto& [ch, fwd] : r.chain) {
            std::vector<std::size_t> of;
            for (std::size_t i = 0; i < tracks.size(); ++i)
                if (tracks[i].chain == ch) of.push_back(i);
            if (!fwd) std::reverse(of.begin(), of.end());
            for (const auto i : of) r.rail_way.push_back({i, fwd}), begins.push_back(total), total += tracks[i].e.length;
        }
        if (r.rail_way.empty()) continue;
        const auto place = [&](double s) { // where that is on the way: its track, metres along it, the point, the direction
            s = (std::clamp)(s, 0.0, total);
            std::size_t k = 0;
            while (k + 1 < begins.size() && begins[k + 1] <= s) ++k;
            const auto [t, fwd] = r.rail_way[k];
            const double q = (std::clamp)(s - begins[k], 0.0, tracks[t].e.length);
            Spot at = spot(tracks[t].e, fwd ? q : tracks[t].e.length - q);
            if (!fwd) at.d = at.d * -1.0;
            return std::tuple{k, q, at};
        };
        std::vector<Spot> line; // every 4 m
        for (double s = 0; s <= total; s += 4) line.push_back(std::get<2>(place(s)));
        const auto project = [&](V2d p, double from, double& off) {
            double best = -1;
            off = 1e9;
            for (std::size_t i = static_cast<std::size_t>((std::max)(0.0, from) / 4); i < line.size(); ++i)
                if (const double d = len(line[i].p - p); d < off) off = d, best = static_cast<double>(i) * 4;
            return best;
        };
        struct Cand {
            double s, off;
            std::string name;
        };
        std::vector<Cand> cand;
        for (const auto& [name, p] : r.raw_stops) {
            double off = 0;
            const double s = project(p, 0, off);
            if (off < 60) cand.push_back({s, off, name});
        }
        std::vector<std::pair<std::string, V2d>> signs; // the names of the stations there are
        for (const auto& [id, n] : osm.nodes)
            if (const auto& k = tag(n.tags, "railway"); (k == "station" || k == "halt" || k == "stop" || k == "tram_stop") && !tag(n.tags, "name").empty()) signs.push_back({tag(n.tags, "name"), fr.to_plane(n.lat, n.lon)});
        if (cand.size() < 2)
            for (const auto& [name, p] : signs) {
                double off = 0;
                const double s = project(p, 0, off);
                if (off < 60) cand.push_back({s, off, name});
            }
        std::sort(cand.begin(), cand.end(), [](const Cand& a, const Cand& b) { return a.s < b.s; });
        double last = -1e9;
        std::string was;
        for (std::size_t c = 0; c < cand.size(); ++c) {
            auto& q = cand[c];
            if (q.name.empty()) {
                double least = 300;
                for (const auto& [name, p] : signs)
                    if (const double d = len(p - line[static_cast<std::size_t>(q.s / 4)].p); d < least) least = d, q.name = name;
            }
            if (q.s - last < 150 || (plain_text(q.name) == was && !was.empty() && q.s - last < 700)) continue;
            // its platform: the one beside the track there
            double s0 = -1, s1 = -1, side = 0, close = 9;
            for (const auto& pl : r.raw_plats) {
                double lo = 1e9, hi = -1, near_ = 1e9, mid = 0;
                for (const V2d p : pl) {
                    double off = 1e9, s = 0;
                    for (std::size_t i = static_cast<std::size_t>((std::max)(0.0, q.s - 400) / 4); i < line.size() && i * 4.0 < q.s + 400; ++i)
                        if (const double d = len(line[i].p - p); d < off) off = d, s = static_cast<double>(i) * 4;
                    if (off > 25) continue;
                    lo = (std::min)(lo, s), hi = (std::max)(hi, s), near_ = (std::min)(near_, off);
                    const Spot& at = line[static_cast<std::size_t>(s / 4)];
                    mid += dot(p - at.p, right_of(at.d)) / static_cast<double>(pl.size());
                }
                if (hi - lo < 25 || q.s < lo - 60 || q.s > hi + 60 || near_ >= close) continue;
                close = near_, s0 = lo, s1 = hi, side = mid;
            }
            RailStop st;
            st.name = q.name.empty() ? std::string(tr_lit("Estación")) + " " + std::to_string(r.rail_at.size() + 1) : q.name;
            st.s = (std::clamp)(s1 >= 0 ? s1 - 4 : q.s + 45, 12.0, total - 6);
            {
                const auto spot_ = place(q.s);
                const std::size_t leg = std::get<0>(spot_);
                const double q0 = std::get<1>(spot_);
                const auto& on = tracks[r.rail_way[leg].first];
                const double by = on.deep ? metro_halt(on, r.rail_way[leg].second, q0) : 1e9;
                if (by < 1e8) st.deep = true, st.s = (std::clamp)(q.s + by, 1.0, total - 1);
                else if (c == 0 && st.s < 60) st.s = (std::min)(total - 6, 60.0); // (a whole train stands behind it)
            }
            const auto [k, in, at] = place(st.s);
            st.at = at, st.leg = k, st.in = in;
            st.wait = std::get<2>(place(s1 >= 0 ? (s0 + s1) / 2 : q.s));
            st.side = s1 >= 0 ? (side < 0 ? -1.0 : 1.0) * (std::clamp)(std::fabs(side), 3.2, 6.0) : (left_hand ? -1.0 : 1.0) * 3.6;
            st.plat = s1 >= 0;
            fr.tile_of(st.at.p, st.tile.first, st.tile.second);
            if (!tile_order.count(st.tile)) continue;
            last = q.s, was = plain_text(q.name);
            st.id = next_id++;
            r.rail_at.push_back(static_cast<int>(rail_stops.size()));
            rail_stops.push_back(std::move(st));
        }
        log::info("routegen: " + r.v.name + ": " + std::to_string(static_cast<int>(total)) + " m of track, " + std::to_string(r.rail_at.size()) + " stations");
        if (r.rail_at.size() < 2) job.note(r.v.name + ": " + tr_lit("no se encontraron sus estaciones: queda la vía, sin viajes"));
    }
    const int n = static_cast<int>(rail_stops.size());
    if (n) job.edit([&](Snapshot& s) { s.stops += n; });
}

void Gen::add_rail_stops(map::MapTileData& t) {
    const auto gen = opt.omsi_root / "Sceneryobjects" / "Generic";
    for (const auto& s : rail_stops) {
        if (s.tile == TileKey{t.grid_x, t.grid_y}) {
            const std::string nm = game_name(s.name);
            put(t, gen / "bus_stop.sco", s.at.p, s.at.z, heading_of(s.at.d), {nm, "20", "0", "20", "30", "", ""}, 0, true, s.id);
        }
        if (s.deep) continue; // (they wait on its platform, add_metro)
        const V2d p = wait_at(s.wait.p, s.wait.d, s.side), q = wait_at(s.wait.p + s.wait.d * 14.0, s.wait.d, s.side);
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        if (k != TileKey{t.grid_x, t.grid_y}) continue;
        // (on the platform there is, however high: plan_stations)
        put(t, gen / "people_standing_small.sco", p, stand_z(p), heading_of(s.wait.d), {}, 0, true);
        put(t, gen / "people_standing_small.sco", q, stand_z(q), heading_of(s.wait.d), {}, 0, true);
    }
}

// Where the trams halt, the chosen lines' and the rest: the sign with its name beside the track, one on each side's platform.
// (The platforms are plan_stations'.)
void Gen::add_tram_stops(map::MapTileData& t) {
    double turn = 0;
    const auto own = listed(ObjectKind::stop_sign, 0, turn);
    const auto sign = own.empty() ? opt.omsi_root / "Sceneryobjects" / "Streetobjects_RUE" / "Busstop_Name_Timetable_1.sco" : own;
    std::error_code ec;
    const auto kit = surface().empty() ? nullptr : stop_kit(t, !own.empty()); // the country's own (null: that one)
    if (kit) kit->forms = tram_forms(std::move(kit->forms));
    if (surface().empty() || (!kit && !fs::exists(sign, ec))) return;
    const double first = left_hand ? -1.0 : 1.0;
    struct Halt {
        V2d p;
        std::string name;
        const Tags* tags;
    };
    static const Tags kNone;
    std::vector<Halt> halts;
    std::vector<V2d> put_at;
    std::vector<std::int64_t> ids;
    for (const auto& [id, n] : osm.nodes)
        if (tag(n.tags, "railway") == "tram_stop") ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    for (const auto id : ids) {
        const auto& n = osm.nodes.at(id);
        halts.push_back({fr.to_plane(n.lat, n.lon), tag(n.tags, "name"), &n.tags});
    }
    for (const std::size_t mapped = halts.size(); const auto& s : rail_stops) // (a line's own, where nobody put its point)
        if (!s.deep && std::none_of(halts.begin(), halts.begin() + static_cast<std::ptrdiff_t>(mapped), [&](const Halt& h) { return len(h.p - s.at.p) < 60; })) halts.push_back({s.at.p, s.name, &kNone});
    const auto post = [&](const Halt& h, V2d p, double z, double way) {
        if (kit) lone_post(*kit, h.name, *h.tags, p, z, way);
        else put(t, sign, p, z, way + turn, {game_name(h.name)}, 0, true);
        put_at.push_back(p);
    };
    for (const auto& h : halts) {
        const V2d at = h.p;
        TileKey k;
        fr.tile_of(at, k.first, k.second);
        if (k != TileKey{t.grid_x, t.grid_y}) continue;
        const Rail* on = nullptr;
        double best = 8, s0 = 0;
        for (const auto& r : surface()) {
            if (tag(r.e.tags, "railway") != "tram" && tag(r.e.tags, "railway") != "light_rail") continue;
            for (double s = 0; s <= r.e.length; s += 2)
                if (const double d = len(spot(r.e, s).p - at); d < best) best = d, on = &r, s0 = s;
        }
        if (!on) continue;
        const Spot q = spot(on->e, s0);
        const auto track_near = [&](V2d p) {
            for (const auto& r : surface())
                for (double s = 0; s <= r.e.length; s += 2)
                    if (const V2d v = spot(r.e, s).p; std::fabs(v.x - p.x) < 1.8 && std::fabs(v.y - p.y) < 1.8 && len(v - p) < 1.8) return true;
            return false;
        };
        bool done = false;
        for (const double side : {first, -first})
            for (double off = 2.0; off < 11 && !done; off += 0.5) { // (the first place that is no asphalt and no track)
                const V2d p = q.p + right_of(q.d) * (side * off);
                TileKey pk;
                fr.tile_of(p, pk.first, pk.second);
                if (pk != k) break;
                const Beside by = beside(p);
                const bool on_plat = off < 3.6 && plat_gap(p) < -0.35; // the one beside it (which counts as somebody's ground, and is where it belongs)
                if ((!on_plat && ((by.gap < 0.3 && !by.walk) || by.side < 0.3)) || track_near(p)) continue;
                done = true;
                if (std::any_of(put_at.begin(), put_at.end(), [&](V2d o) { return station::one_sign(rail_lines, o, p); })) break; // (one sign for a stop mapped twice)
                post(h, p, on_plat ? stand_z(p) : by.walk && by.gap < 0.3 ? by.z + 0.25 : terrain(p), heading_of(q.d) + (side == first ? 0.0 : 180.0));
            }
    }
    // the platforms still without: one point stood for both, or it lies between the two tracks
    for (const auto& q : plats) {
        if (!q.low || !q.set || q.tile != TileKey{t.grid_x, t.grid_y}) continue;
        if (std::any_of(put_at.begin(), put_at.end(), [&](V2d o) { return o.x > q.lo.x - 3 && o.y > q.lo.y - 3 && o.x < q.hi.x + 3 && o.y < q.hi.y + 3 && plat_gap(o) < 0.5 && !station::crossed(rail_lines, o, q.mid); })) continue;
        const Halt* of = nullptr;
        double near_ = 70;
        for (const auto& h : halts)
            if (const double d = len(h.p - q.mid); d < near_) near_ = d, of = &h;
        if (!of || of->name.empty()) continue;
        const double l = station::long_of(q.cuts);
        for (const double s : {l * 0.75, l * 0.25, l * 0.5}) {
            const auto w = station::where(q.cuts, s);
            if (w.hi - w.lo < 1.2) continue;
            const V2d p = w.at(w.rail_hi && !w.rail_lo ? w.lo + 0.5 : w.rail_lo && !w.rail_hi ? w.hi - 0.5 : (w.lo + w.hi) / 2); // (behind those who wait)
            TileKey pk;
            fr.tile_of(p, pk.first, pk.second);
            if (pk != q.tile) continue;
            const V2d track = w.rail_hi ? w.r : w.r * -1.0;
            post(*of, p, w.z, heading_of(right_of(track) * first)); // (as its trams pass)
            break;
        }
    }
    if (kit) finish_stops(t, *kit, "t_");
}

// The trips of each line's ways, from station to station, there and back; the ones one may drive.
void Gen::write_rail_lines(tt::TimeTableData& d, std::set<std::string>& names, const std::unordered_map<std::int32_t, int>& first_path) {
    struct Way {
        std::string trip;
        double minutes;
        V2d a, b;
    };
    std::map<std::string, std::vector<Way>> lines;
    std::map<std::string, bool> trams, metros;
    for (const auto& r : routes) {
        if (!r.rail || r.rail_at.size() < 2) continue;
        const std::string line = file_stem(r.v.ref.empty() ? "Tren" : r.v.ref, 16);
        const std::string base = line + "_" + file_stem(r.v.to.empty() ? "r" + std::to_string(lines[line].size() + 1) : r.v.to, 24);
        std::string nm = base;
        for (int i = 2; !names.insert(nm).second; ++i) nm = base + "_" + std::to_string(i);
        tt::Track tr;
        tr.name = nm, tr.path = d.root / (nm + ".ttr");
        tt::Trip tp;
        tp.name = tp.track_name = nm, tp.path = d.root / (nm + ".ttp");
        tp.line = game_name(r.v.ref.empty() ? line : r.v.ref);
        tp.track_index = static_cast<std::int32_t>(d.tracks.size());
        double total = 0, minutes = 0;
        std::size_t next = 0;
        std::vector<double> due;
        for (std::size_t w = 0; w < r.rail_way.size(); ++w) {
            const auto [t, fwd] = r.rail_way[w];
            const auto& pcs = tracks[t].e.pieces;
            double s = 0;
            for (std::size_t i = 0; i < pcs.size(); ++i) {
                const std::size_t pi = fwd ? i : pcs.size() - 1 - i;
                const auto& pc = pcs[pi];
                tt::TrackEntry e;
                e.id = pc.id, e.path_index = 0, e.tile_index = tile_index_of(pc.id);
                if (const auto at = first_path.find(pc.id); at != first_path.end()) e.internal_path_no = at->second;
                e.length = static_cast<float>(pc.length);
                tr.entries.push_back(e);
                const double pace = pc.length / (rail_speed(tracks[t], pi) / 3.6 * 0.8) / 60;
                while (next < r.rail_at.size()) {
                    const auto& st = rail_stops[static_cast<std::size_t>(r.rail_at[next])];
                    if (st.leg != w || (st.in > s + pc.length + 1e-3 && i + 1 < pcs.size())) break;
                    const double in = (std::clamp)(st.in - s, 0.0, pc.length);
                    tt::TripStation ts;
                    ts.object_id = st.id;
                    ts.track_entry_index = static_cast<std::int32_t>(tr.entries.size());
                    ts.name = game_name(st.name);
                    ts.tile_index = tile_index_of(st.id) >= 0 ? tile_index_of(st.id) : cfg_place[st.tile];
                    ts.f1 = static_cast<float>(total + in), ts.f2 = static_cast<float>(in);
                    tp.stations.push_back(std::move(ts));
                    due.push_back(minutes + pace * in / pc.length + (next ? 0.9 : 0.0)); // (slowing down, the doors, pulling away)
                    if (next) minutes += 0.9;
                    ++next;
                }
                total += pc.length, s += pc.length, minutes += pace;
            }
        }
        if (tp.stations.size() < 2) continue;
        tp.terminus = tp.stations.back().name;
        tt::TripProfile pf;
        pf.name = "standard";
        const double begin = due.front();
        pf.minutes = static_cast<float>((std::max)(2.0, std::ceil(due.back() - begin)));
        for (std::size_t i = 1; i + 1 < due.size(); ++i) pf.man_dep.push_back({static_cast<std::int32_t>(i), static_cast<float>(std::round((due[i] - begin) * 10) / 10)});
        tp.profiles.push_back(pf);
        for (const int i : r.rail_at) {
            const auto& st = rail_stops[static_cast<std::size_t>(i)];
            tt::BusstopListEntry b;
            b.name = game_name(st.name), b.object_id = st.id;
            b.tile_index = tile_index_of(st.id) >= 0 ? tile_index_of(st.id) : cfg_place[st.tile];
            d.busstops.push_back(std::move(b));
        }
        trams[line] = tag(tracks[r.rail_way[0].first].e.tags, "railway") == "tram";
        metros[line] = !opt.metro_train.empty() && metro_kind(tracks[r.rail_way[0].first].e.tags);
        lines[line].push_back({nm, pf.minutes, rail_stops[static_cast<std::size_t>(r.rail_at.front())].at.p, rail_stops[static_cast<std::size_t>(r.rail_at.back())].at.p});
        d.tracks.push_back(std::move(tr));
        d.trips.push_back(std::move(tp));
    }
    for (const auto& [line, ways] : lines) {
        tt::Line l;
        l.name = line;
        while (std::any_of(d.lines.begin(), d.lines.end(), [&](const tt::Line& o) { return o.name == l.name; })) l.name += "_T";
        l.path = d.root / (l.name + ".ttl");
        l.user_allowed = true;
        l.priority = 1;
        const double every = (std::max)(10, opt.headway_min), from = opt.first_hour * 60.0, to = opt.last_hour * 60.0;
        for (std::size_t i = 0; i < ways.size();) {
            const bool pair = i + 1 < ways.size() && len(ways[i].b - ways[i + 1].a) < 800;
            const double lap = std::ceil(ways[i].minutes) + 6 + (pair ? std::ceil(ways[i + 1].minutes) + 6 : 0);
            const int trains = (std::max)(1, static_cast<int>(std::ceil(lap / every)));
            for (int b = 0; b < trains; ++b) {
                tt::Tour t;
                t.number = std::to_string(l.tours.size() + 1);
                t.depot_name = metros[line] ? kMetroGroup : trams[line] ? kTramGroup : kTrainGroup;
                for (double at = from + b * every; at < to; at += trains * every) {
                    t.trips.push_back({ways[i].trip, 0, static_cast<float>(std::floor(at))});
                    if (pair) t.trips.push_back({ways[i + 1].trip, 0, static_cast<float>(std::floor(at + ways[i].minutes + 6))});
                }
                l.tours.push_back(std::move(t));
            }
            i += pair ? 2 : 1;
        }
        d.lines.push_back(std::move(l));
    }
}

// openOMSI's list of what the map's tracks are.
void Gen::write_rail_rules(bool add) const {
    if (tracks.empty()) return;
    const fs::path cfg = map_dir / "openomsi-rail.cfg";
    std::string was;
    if (add) { // (a map without one stays so: nobody knows what its other tracks are)
        std::ifstream in(cfg, std::ios::binary);
        if (!in) return;
        was.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::ofstream f(cfg, std::ios::binary | (add ? std::ios::app : std::ios::trunc));
    if (!was.empty() && was.back() != '\n') f << "\r\n\r\n";
    const auto listed_ = [&](const std::string& file) { return was.find(file) != std::string::npos; };
    for (const auto& [file, cls, street] : {std::tuple{"f4_via.sli", "train", "no"}, std::tuple{rail_deck_file(0), "train", "no"}, std::tuple{rail_deck_file(1), "train", "no"}, std::tuple{rail_deck_file(2), "train", "no"}, std::tuple{rail_deck_file(3), "train", "no"}, std::tuple{"f4_monorriel.sli", "train", "no"}, std::tuple{"f4_tranvia.sli", "tram", "yes"}, std::tuple{"f4_tranvia_losa.sli", "tram", "yes"}})
        if (!listed_(file)) f << "[track]\r\nfile = " << file << "\r\nclass = " << cls << "\r\nstreet = " << street << "\r\nthird_rail = no\r\ntunnel = no\r\n\r\n";
    std::map<std::string, bool> under; // (a monorail has no third rail)
    for (const auto& r : tracks)
        for (const auto& s : r.sections) under[metro::section_file(s)] = !s.mono;
    for (const auto& [file, third] : under)
        if (!listed_(file)) f << "[track]\r\nfile = " << file << "\r\nclass = train\r\nstreet = no\r\nthird_rail = " << (third ? "yes" : "no") << "\r\ntunnel = yes\r\n\r\n";
}
