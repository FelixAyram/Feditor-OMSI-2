// What is there for those who go on foot, and where a street crosses a railway: barriers, lamps, the paving between the rails; the
// squares' paths with their borders; streets without cars; the mouths of the ways under ground; bridges over the tracks. What stands
// where is decided in crossing_gear.cpp and footways.cpp; here it meets the map. Included by route_map_gen.cpp.

#if !__has_include("routegen/edges.hpp") // (that one draws the stairs in the open, with the walls beside them)
#define FEDITOR_OWN_STAIRS 1
#endif

struct Gen::FootWork { // of the whole map, once
    struct Path {
        std::vector<walks::Cut> c;
        std::vector<char> on; // by cut, streets only: a wall was found on both sides
        foot::Floor floor = foot::Floor::none, side = foot::Floor::none;
        double half = 1.2, lift = 0.066;
        bool street = false, hard = false; // hard: it is paved wherever it goes, not only in a square
        unsigned seed = 0;
        V2d lo, hi;
    };
    struct Over {
        walks::Span s;
        std::vector<walks::Cut> c;
        std::vector<double> z;
        std::vector<char> tall;
        std::vector<std::pair<walks::Stair, double>> stairs; // and the deck's height there
        std::vector<std::pair<V2d, V2d>> posts;
        std::vector<double> post_top;
        walks::BridgeLook look;
        V2d mid;
    };
    struct Flight {
        std::vector<V2d> line;
        double wide = 2;
        std::vector<walks::Tread> t;
    };
    std::vector<Path> paths;
    std::vector<Flight> flights; // up a slope, from street to street
    std::vector<walks::Mouth> mouths;
    std::vector<Over> over;
    std::vector<gear::Site> sites;
    std::vector<std::vector<std::pair<double, double>>> level; // by site: metres along its street, the splines' own height there
    gear::Form form;
    struct Along { // what such a street has already: a spline (Gen::lay_bikes), every metre of it
        V2d p, d;
        double z = 0, g = 0; // its height, how it rises
    };
    std::map<std::pair<int, int>, std::vector<Along>> laid; // by 10 m
};

// Is there a street without cars this near? (Its shops look at it.)
bool Gen::on_promenade(V2d p, double within) {
    std::call_once(malls_once, [&] {
        for (const auto& [id, w] : osm.ways)
            if (tag(w.tags, "highway") == "pedestrian" && tag(w.tags, "area") != "yes" && on_ground(w.tags)) {
                std::vector<V2d> v;
                for (const auto n : w.nodes)
                    if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) v.push_back(fr.to_plane(it->second.lat, it->second.lon));
                for (const auto& c : walks::cuts_of(v, 3)) malls[cell(c.p, 20)].push_back(c.p);
            }
    });
    const auto c = cell(p, 20);
    for (int a = -1; a <= 1 && !malls.empty(); ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = malls.find({c.first + a, c.second + b}); it != malls.end())
                for (const V2d q : it->second)
                    if (len(q - p) < within) return true;
    return false;
}

// (the stations' own file may not be there: its platforms are solid ground for whoever walks)
double Gen::plat_off(V2d p) const {
#if __has_include("routegen/station_shapes.hpp")
    return plat_gap(p);
#else
    (void)p;
    return 1e9;
#endif
}
double Gen::feet_z(V2d p) const {
#if __has_include("routegen/station_shapes.hpp")
    return stand_z(p);
#else
    return terrain(p);
#endif
}
bool Gen::in_hall(V2d p) const {
#if __has_include("routegen/station_shapes.hpp")
    return std::any_of(station_halls.begin(), station_halls.end(), [&](const StationHall& h) {
        const V2d v = p - h.h.a;
        return dot(v, h.h.d) > -0.3 && dot(v, h.h.d) < h.h.wide + 0.3 && dot(v, h.h.back) > -0.3 && dot(v, h.h.back) < h.h.deep + 0.3;
    });
#else
    (void)p;
    return false;
#endif
}

void Gen::plan_steps() {
    const auto w = std::make_shared<FootWork>();
    const std::string cc = land.empty() ? sign_country() : land;
    w->form = gear::form_of(cc);

    // ---- where a street crosses a railway ----
    struct Hit {
        V2d p, d; // of the track, there
        const Rs* road;
    };
    std::vector<Hit> hits;
    for (const auto& tr : surface()) {
        if (tag(tr.e.tags, "railway") == "tram") continue;
        for (std::size_t i = 0; i < tr.e.pieces.size();) {
            if (tr.in_road[i] != 1) {
                ++i;
                continue;
            }
            const double s0 = tr.e.pieces[i].s0;
            while (i < tr.e.pieces.size() && tr.in_road[i] == 1) ++i;
            const double s1 = tr.e.pieces[i - 1].s0 + tr.e.pieces[i - 1].length;
            if (s1 - s0 > 45) continue; // (it runs along a street)
            const Spot at = spot(tr.e, (s0 + s1) / 2);
            const Rs* road = nullptr;
            double least = 14;
            const auto c = cell(at.p);
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                        for (const int k : it->second)
                            if (const auto& r = rs[static_cast<std::size_t>(k)]; r.edge >= 0 && r.edge < static_cast<int>(net.edges.size()) && r.lv == 0 && len(r.d) > 0.5 && len(r.p - at.p) < least) least = len(r.p - at.p), road = &r;
            if (road && std::fabs(cross(road->d, at.d)) > 0.4) hits.push_back({at.p, at.d, road});
        }
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.p.x != b.p.x ? a.p.x < b.p.x : a.p.y < b.p.y; });
    std::vector<char> used(hits.size(), 0);
    for (std::size_t i = 0; i < hits.size(); ++i) {
        if (used[i]) continue;
        const Rs& r = *hits[i].road;
        std::vector<std::size_t> who;
        std::vector<double> along;
        for (std::size_t j = i; j < hits.size(); ++j) {
            const Hit& h = hits[j];
            const V2d v = h.p - r.p;
            if (used[j] || len(v) > 60 || std::fabs(cross(r.d, h.d)) < 0.4 || std::fabs(cross(r.d, h.road->p - r.p)) > r.road + 1.5) continue;
            who.push_back(j), along.push_back(cross(v, h.d) / cross(r.d, h.d)); // (where its line meets the street's middle)
        }
        for (const auto& g : gear::together(along)) {
            if (std::none_of(g.begin(), g.end(), [&](std::size_t k) { return who[k] == i; })) continue;
            const Edge& e = net.edges[static_cast<std::size_t>(r.edge)];
            gear::Site s;
            const double y0 = (along[g.front()] + along[g.back()]) * 0.5;
            s.c = r.p + r.d * y0, s.d = r.d, s.half = r.road, s.wl = r.wl, s.wr = r.wr, s.rank = e.cls.rank;
            s.ahead = e.cls.fwd > 0, s.against = e.cls.back > 0;
            if (dot(spot(e, e.length / 2).d, r.d) < -0.5) std::swap(s.ahead, s.against);
            double last = -1e9;
            for (const std::size_t k : g) {
                used[who[k]] = 1;
                if (along[k] - last < 1.6) continue; // (the same one, in two pieces)
                last = along[k];
                s.tracks.push_back({along[k] - y0, hits[who[k]].d});
            }
            for (const int side : {0, 1}) // as far as its middle line stays one's own
                for (double y = 1; y <= 75; y += 1) {
                    const V2d p = s.c + s.d * (side ? y : -y);
                    double off = 1e9;
                    const auto c = cell(p);
                    for (int a = -1; a <= 1; ++a)
                        for (int b = -1; b <= 1; ++b)
                            if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                                for (const int k : it->second)
                                    if (const auto& q = rs[static_cast<std::size_t>(k)]; q.edge >= 0 && std::fabs(dot(q.d, s.d)) > 0.97 && std::fabs(dot(q.p - p, s.d)) < 5) off = (std::min)(off, std::fabs(cross(s.d, q.p - p)));
                    s.reach[side] = y;
                    if (off > 0.9 || (y > 4 && on_crossing(p))) break;
                }
            for (const auto& [p, t] : crossing_notes)
                if (len(p - s.c) < 14 || s.off(p) + std::fabs(cross(s.d, p - s.c)) < 5) gear::add(s.told, gear::told_by(t));
            // (the street alone: beside the kerb its nearest neighbour may be the railway's bed, which is at another height)
            std::set<int> of_it;
            const auto c = cell(s.c);
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                        for (const int k : it->second)
                            if (const auto& q = rs[static_cast<std::size_t>(k)]; q.edge >= 0 && q.edge < static_cast<int>(net.edges.size()) && q.lv == 0 && std::fabs(dot(q.d, s.d)) > 0.9 && std::fabs(cross(s.d, q.p - s.c)) < 1.5 && len(q.p - s.c) < 30) of_it.insert(q.edge);
            std::vector<std::pair<double, double>> level;
            for (const int k : of_it) {
                const Edge& o = net.edges[static_cast<std::size_t>(k)];
                if (o.pieces.empty()) continue;
                for (double x = 0; x <= o.length; x += 0.5)
                    if (const Spot q = spot(o, x); len(q.p - s.c) < 30 && std::fabs(cross(s.d, q.p - s.c)) < 3) level.push_back({dot(s.d, q.p - s.c), q.z});
            }
            std::sort(level.begin(), level.end());
            w->level.push_back(std::move(level));
            w->sites.push_back(std::move(s));
        }
    }

    // ---- the ways on foot ----
    for (const auto& e : bikes.edges)
        for (const auto& pc : e.pieces)
            for (double s = 0.5; e.cls.foot && s < pc.length; s += 1) {
                const Spot a = spot(e, pc.s0 + s - 0.4), b = spot(e, pc.s0 + s + 0.4);
                w->laid[cell(a.p, 10)].push_back({(a.p + b.p) * 0.5, a.d, (a.z + b.z) * 0.5, (b.z - a.z) / 0.8});
            }
    std::vector<const OWay*> of;
    for (const auto& [id, o] : osm.ways)
        if (!tag(o.tags, "highway").empty()) of.push_back(&o);
    std::sort(of.begin(), of.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    std::vector<walks::Way> all;
    struct Raw {
        walks::Way w;
        foot::Floor floor, side;
        double half;
        bool street, hard;
        unsigned seed;
    };
    std::vector<Raw> raw;
    for (const OWay* o : of) {
        walks::Way v;
        if (!walks::way_of(*o, osm, fr, v)) continue;
        const std::string &h = tag(o->tags, "highway"), &surface = tag(o->tags, "surface");
        if (!v.under && !v.over && !v.inside && !v.steps && v.layer == 0 && (h == "footway" || h == "path" || h == "pedestrian")) {
            Raw r{v, foot::Floor::none, foot::Floor::none, 1.2, h == "pedestrian", !surface.empty(), hash_of(o->id)};
            const V2d m = v.p[v.p.size() / 2], m2 = (v.p[0] + v.p[1]) * 0.5;
            int in = area_at(m2, 1u << 2);
            if (in < 0) in = area_at(m, 1u << 2);
            if (in >= 0) r.seed = hash_of(areas[static_cast<std::size_t>(in)].id); // (one square, one paving)
            r.floor = h == "path" && surface.empty() && in < 0 ? foot::Floor::none : walks::floor_of(o->tags, cc, r.seed, r.street);
            if (r.street) {
                r.hard = true, r.side = r.floor == foot::Floor::slabs ? foot::Floor::tiles : foot::Floor::slabs;
                if (r.floor == foot::Floor::none) r.floor = foot::Floor::gravel, r.side = r.floor;
                r.half = 0.5 * walks::wide_of(v.wide, 7, 3, 16);
            } else r.half = 0.5 * walks::wide_of(v.wide, h == "path" ? 1.8 : 2.4, 1.2, 6);
            if (r.floor != foot::Floor::none && std::any_of(v.p.begin(), v.p.end(), [&](V2d p) { return near_street(p, 110); })) raw.push_back(std::move(r));
        }
        all.push_back(std::move(v));
    }
    w->mouths = walks::mouths(all);
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && walks::entrance(n.tags)) ways_down.push_back(fr.to_plane(n.lat, n.lon));
    [[maybe_unused]] const auto by_mouth = w->mouths; // (the stairs of an entrance are no stairs in the open either)
    std::erase_if(w->mouths, [&](const walks::Mouth& m) { return walks::leads_to(m, ways_down); });
    // one after the other where only two of a kind meet, else both go a little over each other
    std::map<std::int64_t, int> meets; // node -> how many ways touch it, one that goes through twice
    for (const auto& r : raw)
        for (std::size_t i = 0; i < r.w.n.size(); ++i) meets[r.w.n[i]] += i && i + 1 < r.w.n.size() ? 2 : 1;
    std::map<std::int64_t, std::vector<std::size_t>> ends;
    for (std::size_t i = 0; i < raw.size(); ++i) ends[raw[i].w.n.front()].push_back(i), ends[raw[i].w.n.back()].push_back(i);
    std::vector<char> gone(raw.size(), 0);
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (gone[i]) continue;
        for (int turn = 0; turn < 2; ++turn) {
            for (;;) {
                auto& a = raw[i].w;
                const auto n = a.n.back();
                if (a.n.front() == n || meets[n] != 2) break;
                std::size_t j = raw.size();
                for (const std::size_t q : ends[n])
                    if (q != i && !gone[q]) j = q;
                if (j == raw.size() || raw[j].floor != raw[i].floor || raw[j].street != raw[i].street || std::fabs(raw[j].half - raw[i].half) > 0.4) break;
                auto b = raw[j].w;
                if (b.n.front() != n) std::reverse(b.n.begin(), b.n.end()), std::reverse(b.p.begin(), b.p.end());
                if (b.n.front() != n) break;
                a.n.insert(a.n.end(), b.n.begin() + 1, b.n.end()), a.p.insert(a.p.end(), b.p.begin() + 1, b.p.end());
                gone[j] = 1;
                ends[a.n.back()].push_back(i);
            }
            std::reverse(raw[i].w.n.begin(), raw[i].w.n.end()), std::reverse(raw[i].w.p.begin(), raw[i].w.p.end());
        }
    }
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < raw.size(); ++i)
        if (!gone[i]) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { // the streets first, the wide ones, the long ones
        const auto key = [&](std::size_t i) { return std::tuple(!raw[i].street, -static_cast<int>(raw[i].half * 10), -static_cast<int>(raw[i].w.p.size()), raw[i].w.id); };
        return key(a) < key(b);
    });
    struct Laid {
        V2d a, b;
        double half;
        int depth;
    };
    std::map<std::pair<int, int>, std::vector<Laid>> laid; // by 12 m
    const auto under = [&](V2d p, int& depth) { // is it on one that has been laid?
        bool yes = false;
        if (const auto it = laid.find(cell(p, 12)); it != laid.end())
            for (const Laid& l : it->second) {
                double t = 0;
                const double d = seg_dist(p, l.a, l.b, &t);
                if (d < l.half - 0.1 && t > 0 && t < 1) yes = true, depth = (std::max)(depth, l.depth + 1);
            }
        return yes;
    };
    for (const std::size_t i : order) {
        const Raw& r = raw[i];
        auto line = r.w.p;
        const bool ring = r.w.n.front() == r.w.n.back();
        if (!ring && meets[r.w.n.front()] > 1) line.front() = line.front() + norm(line[0] - line[1]) * (r.half * 0.6);
        if (!ring && meets[r.w.n.back()] > 1) line.back() = line.back() + norm(line.back() - line[line.size() - 2]) * (r.half * 0.6);
        const auto fine = walks::cuts_of(line, 0.5);
        int depth = 0;
        std::vector<char> in(fine.size(), 0);
        for (std::size_t k = 0; k < fine.size(); ++k) in[k] = under(fine[k].p, depth);
        depth = (std::min)(depth, 5);
        for (std::size_t k = 0; k < fine.size();) {
            if (in[k]) {
                ++k;
                continue;
            }
            std::size_t e = k;
            while (e + 1 < fine.size() && !in[e + 1]) ++e;
            const std::size_t from = k ? k - 1 : 0, to = (std::min)(e + 1, fine.size() - 1); // (its end lies under the other)
            k = e + 1;
            const double s0 = fine[from].s, s1 = fine[to].s;
            if (s1 - s0 < 1.2) continue;
            std::vector<V2d> part{fine[from].p};
            double s = 0;
            for (std::size_t q = 1; q + 1 < line.size(); ++q)
                if (s += len(line[q] - line[q - 1]); s > s0 + 0.35 && s < s1 - 0.35) part.push_back(line[q]);
            part.push_back(fine[to].p);
            FootWork::Path o;
            o.c = walks::cuts_of(part, r.street ? 4.0 : 2.5), o.floor = r.floor, o.side = r.side, o.half = r.half, o.street = r.street, o.hard = r.hard, o.seed = r.seed;
            o.lift = 0.072 - 0.006 * depth;
            if (o.c.size() < 2) continue;
            o.lo = o.hi = o.c[0].p;
            for (const auto& c : o.c) o.lo = {(std::min)(o.lo.x, c.p.x), (std::min)(o.lo.y, c.p.y)}, o.hi = {(std::max)(o.hi.x, c.p.x), (std::max)(o.hi.y, c.p.y)};
            w->paths.push_back(std::move(o));
        }
        for (std::size_t q = 1; q < line.size(); ++q) {
            const V2d a = line[q - 1], b = line[q], g{r.half, r.half};
            const auto lo = cell(V2d{(std::min)(a.x, b.x), (std::min)(a.y, b.y)} - g, 12), hi = cell(V2d{(std::max)(a.x, b.x), (std::max)(a.y, b.y)} + g, 12);
            for (int x = lo.first; x <= hi.first; ++x)
                for (int y = lo.second; y <= hi.second; ++y) laid[{x, y}].push_back({a, b, r.half, depth});
        }
    }
    const auto wall_at = [&](V2d p) {
        if (area_at(p, 1u) >= 0 || in_hall(p)) return true;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = lot_at.find({c.first + a, c.second + b}); it != lot_at.end())
                    for (const Lot* l : it->second)
                        if (len(l->c - p) < 60 && in_ring(l->h.poly, p)) return true;
        return false;
    };
    // a street without cars goes from wall to wall
    for (auto& o : w->paths)
        if (o.street)
            for (const double side : {-1.0, 1.0}) {
                std::vector<double> seen;
                for (const auto& c : o.c) {
                    double d = 0.6;
                    while (d < 8 && !wall_at(c.p + c.r * (side * d))) d += 0.4;
                    seen.push_back(d);
                }
                auto sorted = seen;
                std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
                const double usual = sorted[sorted.size() / 2] > 7.8 ? o.half : (std::max)(1.5, sorted[sorted.size() / 2] - 0.05);
                for (std::size_t i = 0; i < o.c.size(); ++i) (side < 0 ? o.c[i].lo : o.c[i].hi) = side * (std::max)(1.0, (std::min)(usual, seen[i] - 0.05));
            }
        else
            for (auto& c : o.c) c.lo = -o.half, c.hi = o.half;

    // ---- the bridges ----
    auto spans = walks::spans(all);
#ifdef FEDITOR_OWN_STAIRS
    for (const auto& v : all) {
        if (!v.steps || v.under || v.over || v.inside || v.covered || v.layer != 0 || std::any_of(by_mouth.begin(), by_mouth.end(), [&](const walks::Mouth& m) { return m.id == v.id; })) continue;
        if (std::any_of(ways_down.begin(), ways_down.end(), [&](V2d p) { return len(p - v.p.front()) < 4 || len(p - v.p.back()) < 4; })) continue;
        if (std::any_of(spans.begin(), spans.end(), [&](const walks::Span& s) { return (!s.stairs[0].empty() && len(s.stairs[0].back() - v.p.front()) * len(s.stairs[0].back() - v.p.back()) < 0.01) || (!s.stairs[1].empty() && len(s.stairs[1].back() - v.p.front()) * len(s.stairs[1].back() - v.p.back()) < 0.01); })) continue;
        const auto c = walks::cuts_of(v.p, 0.5);
        std::size_t from = 0, to = 0; // the longest part of it off the streets and the houses
        for (std::size_t i = 0; i < c.size();) {
            std::size_t e = i;
            while (e < c.size() && road_gap(c[e].p) > 0.05 && !wall_at(c[e].p) && track_off(c[e].p) > 2.5) ++e;
            if (e - i > to - from) from = i, to = e;
            i = e + 1;
        }
        if (to - from < 4 || !near_street(c[from].p, 130)) continue;
        FootWork::Flight f;
        std::vector<double> h;
        const double l = c[to - 1].s - c[from].s;
        for (std::size_t i = from; i < to; ++i) f.line.push_back(c[i].p);
        if (terrain(f.line.front()) > terrain(f.line.back())) std::reverse(f.line.begin(), f.line.end());
        const int n = (std::max)(2, static_cast<int>(l / 0.5));
        const auto even = walks::cuts_of(f.line, 0.25);
        for (int i = 0; i <= n; ++i) {
            std::size_t k = 0;
            while (k + 1 < even.size() && even[k].s < l * i / n) ++k;
            h.push_back(terrain(even[k].p) + (i == 0 ? 0.02 : 0.06));
        }
        f.wide = walks::wide_of(v.wide, 2.2, 1.2, 8);
        if (walks::plan_flight(h, l / n, v.count, f.t)) w->flights.push_back(std::move(f));
    }
#endif
    for (auto& s : spans) {
        FootWork::Over o;
        o.c = walks::cuts_of(s.p, 3.0);
        if (o.c.size() < 2 || std::none_of(s.p.begin(), s.p.end(), [&](V2d p) { return near_street(p, 130); })) continue;
        const double l = o.c.back().s;
        std::vector<walks::Need> need;
        std::vector<char> rail(o.c.size(), 0);
        int beside_road = 0, n = 0, water_ = 0;
        for (double x = 0; x <= l; x += 1, ++n) {
            std::size_t k = 0;
            while (k + 2 < o.c.size() && o.c[k + 1].s <= x) ++k;
            const V2d p = o.c[k].p + (o.c[k + 1].p - o.c[k].p) * ((x - o.c[k].s) / (std::max)(0.01, o.c[k + 1].s - o.c[k].s)), d = norm(o.c[k + 1].p - o.c[k].p);
            const auto c = cell(p);
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                        for (const int i : it->second)
                            if (const auto& q = rs[static_cast<std::size_t>(i)]; len(q.p - p) < q.road + s.wide * 0.5 + 0.6 && q.edge >= 0) need.push_back({x, q.z + 5.65});
            bool on = false;
            for (const auto& q : decks) on = on || (std::fabs(cross(q.d, p - q.p)) < q.half + 2.5 && std::fabs(dot(q.d, p - q.p)) < q.len && std::fabs(dot(q.d, d)) > 0.8);
            beside_road += on, water_ += area_at(p, 2u) >= 0;
            for (const auto& tr : surface()) { // (few, and their boxes are not known: the ends tell)
                if (tr.e.pieces.empty()) continue;
                for (const auto& pc : tr.e.pieces)
                    if (len(pc.p - p) < pc.length + 3 && std::fabs(cross(dir_of_heading(pc.heading), p - pc.p)) < 2.6 && dot(dir_of_heading(pc.heading), p - pc.p) > -1 && dot(dir_of_heading(pc.heading), p - pc.p) < pc.length + 1) {
                        need.push_back({x, pc.z + 7.1});
                        for (std::size_t i = 0; i < o.c.size(); ++i)
                            if (std::fabs(o.c[i].s - x) < 5) rail[i] = 1;
                        break;
                    }
            }
        }
        if (beside_road * 2 > n) continue; // (the footway of a street's own bridge)
        if (need.empty() && !water_) continue; // (a plank over a ditch)
        const V2d ends[2] = {o.c.front().p, o.c.back().p};
        double ze[2];
        for (const int i : {0, 1}) ze[i] = (plat_off(ends[i]) < 0 ? feet_z(ends[i]) : road_gap(ends[i]) < 0 ? beside(ends[i]).z + 0.25 : terrain(ends[i])) + 0.08;
        if (need.empty()) // over water: as its banks are, a little higher
            for (const int i : {0, 1}) ze[i] += 0.35;
        o.z = walks::plan_deck(l, l / static_cast<double>(o.c.size() - 1), ze[0], ze[1], need);
        // (plan_deck steps evenly, the cuts lie at the bends too)
        std::vector<double> z;
        for (const auto& c : o.c) {
            const double x = c.s / l * static_cast<double>(o.z.size() - 1);
            const auto k = (std::min)(static_cast<std::size_t>(x), o.z.size() - 2);
            z.push_back(o.z[k] + (o.z[k + 1] - o.z[k]) * (x - static_cast<double>(k)));
        }
        o.z = z;
        if (*std::max_element(o.z.begin(), o.z.end()) - (std::min)(ze[0], ze[1]) > 14) continue; // (heights that cannot be)
        for (auto& c : o.c) c.lo = -s.wide * 0.5, c.hi = s.wide * 0.5;
        o.tall = rail;
        const auto free_ = [&](V2d p, double r) {
            const bool plat = plat_off(p) < 0.2; // (down to a platform: as far from its edge as there is)
            return (plat || (beside(p).side > (std::max)(0.6, r - 0.6) && road_gap(p) > -4)) && !wall_at(p) && track_off(p) > r + (plat ? 1.7 : 1.9) && area_at(p, 2u) < 0;
        };
        for (const int i : {0, 1}) {
            const double zd = i ? o.z.back() : o.z.front(), g = ze[i];
            if (zd - g < 0.45 || wall_at(ends[i])) continue; // (level with the street, or into a house)
            o.look.end[i] = 2;
            const V2d out = norm(i ? o.c.back().p - o.c[o.c.size() - 2].p : o.c.front().p - o.c[1].p);
            walks::Stair st;
            const auto stand = [&](V2d p) { return plat_off(p) < 0 ? feet_z(p) : beside(p).gap < 0 ? beside(p).z + 0.25 : terrain(p); };
            if (!walks::plan_stair(ends[i], out, zd - stand(ends[i]), (std::min)(s.wide, 2.4), s.wide * 0.5, s.stairs[i], stand, free_, st)) continue;
            o.stairs.push_back({st, zd}), o.look.gate[i] = st.wide;
            const double turn = dot(st.d, right_of(i ? out : out * -1.0)); // (to the right of its own way)
            o.look.end[i] = dot(st.d, out) > 0.7 ? 0 : turn > 0 ? 1 : -1;
        }
        const int posts = (std::max)(1, static_cast<int>(std::lround(l / 14.0)));
        for (int i = 0; i <= posts; ++i) {
            const double at = (std::clamp)(l * i / posts, 0.7, l - 0.7);
            for (const double by : {0.0, 1.5, -1.5, 3.0, -3.0, 4.5, -4.5}) {
                const double x = at + by;
                if (x < 0.5 || x > l - 0.5) continue;
                std::size_t k = 0;
                while (k + 2 < o.c.size() && o.c[k + 1].s <= x) ++k;
                const double f = (x - o.c[k].s) / (std::max)(0.01, o.c[k + 1].s - o.c[k].s);
                const V2d p = o.c[k].p + (o.c[k + 1].p - o.c[k].p) * f;
                if (beside(p).side < 1.1 || track_off(p) < 2.9) continue;
                o.posts.push_back({p, norm(o.c[k + 1].p - o.c[k].p)}), o.post_top.push_back(o.z[k] + (o.z[k + 1] - o.z[k]) * f - 0.22);
                break;
            }
        }
        o.mid = o.c[o.c.size() / 2].p, o.s = std::move(s);
        w->over.push_back(std::move(o));
    }
    log::info("routegen: on foot: " + std::to_string(w->sites.size()) + " crossings of a railway (as in \"" + cc + "\", " + std::to_string(crossing_notes.size()) + " told), " + std::to_string(w->paths.size()) + " paths, " +
              std::to_string(w->mouths.size()) + " mouths of ways under ground, " + std::to_string(w->over.size()) + " footbridges, " + std::to_string(w->flights.size()) + " stairs");
    foot_work = w;
}

double Gen::cars_gap(V2d p, bool asphalt) const { // road_gap, the streets without cars left out. asphalt: to that, not to the sidewalk's edge
    double best = 1e9;
    const auto c = cell(p);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                for (const int i : it->second)
                    if (const auto& r = rs[static_cast<std::size_t>(i)]; r.edge != -2) best = (std::min)(best, len(p - r.p) - (asphalt ? r.road : r.half));
    return best;
}

double Gen::track_off(V2d p) const { // to the middle of the nearest track (1e9: none near)
    double best = 1e9;
    for (const auto& tr : surface()) {
        if (tr.e.pieces.empty()) continue;
        for (const auto& pc : tr.e.pieces) {
            const V2d v = p - pc.p;
            if (std::fabs(v.x) > pc.length + 12 || std::fabs(v.y) > pc.length + 12) continue;
            const V2d d = dir_of_heading(pc.heading);
            const double s = (std::clamp)(dot(d, v), 0.0, pc.length);
            best = (std::min)(best, len(v - d * s));
        }
    }
    return best;
}

void Gen::add_steps(map::MapTileData& t) {
    if (opt.decor <= 0) return;
    std::call_once(steps_once, [&] { plan_steps(); });
    const FootWork& w = *foot_work;
    const TileKey here{t.grid_x, t.grid_y};
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), k = fr.scale(t.grid_y);
    const auto inside = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    const auto near_ = [&](V2d lo, V2d hi, double more) { return lo.x < org.x + span + more && lo.y < org.y + span + more && hi.x > org.x - more && hi.y > org.y - more; };
    const std::string tile = "pasos_" + std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y) + "_";
    std::vector<std::pair<V2d, double>> took;
    const auto place = [&](const std::string& stem, const foot::Pen& q, double metres, const std::vector<foot::P3>* hole = nullptr) {
        if (q.m.triangles.empty() || !foot::write(sco_dir, stem, q.m, metres, w.form.sheet, hole)) return false;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), q.c, q.z0, 0, {}, 0, true);
        if (hole) t.objects.back().align_terrain = true;
        return true;
    };
    const auto pen_at = [&](V2d c) {
        foot::Pen q;
        q.c = c, q.k = k, q.z0 = terrain(c);
        return q;
    };
    constexpr double kCell = 75;
    std::map<std::pair<int, int>, foot::Pen> cells;
    const auto cell_pen = [&](V2d p) -> foot::Pen& {
        const std::pair<int, int> c{(std::clamp)(static_cast<int>((p.x - org.x) / kCell), 0, 9), (std::clamp)(static_cast<int>((p.y - org.y) / kCell), 0, 9)};
        const auto it = cells.find(c);
        return it != cells.end() ? it->second : cells.emplace(c, pen_at({org.x + (c.first + 0.5) * kCell, org.y + (c.second + 0.5) * kCell})).first->second;
    };
    // what stands there already
    std::map<std::pair<int, int>, std::vector<V2d>> full;
    for (const auto& o : t.objects) {
        const auto name = path_utf8(o.sco_path.filename());
        if (name.rfind("casas_", 0) == 0 || name.rfind("cruce_", 0) == 0 || name.rfind("via_", 0) == 0) continue; // (whose place is their cell's middle)
        const V2d p = fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y);
        full[cell(p, 6)].push_back(p);
        if (name.rfind("refugio_parada_", 0) == 0) // (a stop's shelter is some 4 m long)
            for (const double by : {-2.0, -1.0, 1.0, 2.0}) {
                const V2d q = p + dir_of_heading(o.rotation_deg.x) * by;
                full[cell(q, 6)].push_back(q);
            }
    }
    const auto alone = [&](V2d p, double r) {
        const auto c = cell(p, 6);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = full.find({c.first + a, c.second + b}); it != full.end())
                    for (const V2d q : it->second)
                        if (len(q - p) < r) return false;
        return std::none_of(took.begin(), took.end(), [&](const auto& o) { return len(o.first - p) < o.second + r; });
    };
    const auto take = [&](V2d p, double r) { took.push_back({p, r}); };
    const auto wall_at = [&](V2d p) {
        if (in_hall(p)) return true;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = lot_at.find({c.first + a, c.second + b}); it != lot_at.end())
                    for (const Lot* l : it->second)
                        if (len(l->c - p) < 60 && in_ring(l->h.poly, p)) return true;
        return false;
    };
    const auto by_stop = [&](V2d p, double r) { return std::any_of(stops.begin(), stops.end(), [&](const Stop& o) { return !o.start_only && len(o.p - p) < r; }); };
    const auto by_zebra = [&](V2d p, double r) {
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = zebra_grid.find({c.first + a, c.second + b}); it != zebra_grid.end())
                    for (const int i : it->second)
                        if (len(zebras[static_cast<std::size_t>(i)].p - p) < r) return true;
        return false;
    };
    // is one painted across the street that runs along d, less than `along` metres up or down it? (a zebra's place is its street's middle)
    const auto by_zebra_of = [&](V2d p, double along_, V2d d, double across) {
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = zebra_grid.find({c.first + a, c.second + b}); it != zebra_grid.end())
                    for (const int i : it->second)
                        if (const V2d v = zebras[static_cast<std::size_t>(i)].p - p; std::fabs(dot(v, d)) < along_ && std::fabs(cross(d, v)) < across) return true;
        return false;
    };
    const auto floor_z = [&](V2d p) { // what one stands on there
        if (plat_off(p) < 0.1) return feet_z(p);
        const Beside b = beside(p);
        if (b.gap > 0) return terrain(p);
        return (on_crossing(p) ? on_plate(p, b.z) : b.z) + (b.side < 0 ? 0.10 : 0.25);
    };

    // ---- over the railway ----
    int i_site = 0, n_parts = 0;
    for (const auto& s : w.sites) {
        ++i_site;
        if (!inside(s.c)) continue;
        double far_ = 0; // nobody parks on the rails
        for (const auto& tr : s.tracks) far_ = (std::max)(far_, std::fabs(tr.y));
        std::erase_if(t.objects, [&](const map::MapObjectInst& o) {
            if (path_utf8(o.sco_path.filename()) != "car_park.sco") return false;
            const V2d v = fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y) - s.c;
            return std::fabs(dot(v, s.d)) < far_ + 11 && std::fabs(cross(s.d, v)) < s.half + 0.5;
        });
        foot::Pen q = pen_at(s.c);
        q.z0 = beside(s.c).z;
        const auto& level = w.level[static_cast<std::size_t>(i_site) - 1];
        const auto surface = [&](V2d p) {
            const double y = dot(s.d, p - s.c);
            double z = q.z0;
            if (!level.empty()) {
                const auto it = std::lower_bound(level.begin(), level.end(), std::pair{y, -1e9});
                if (it == level.begin()) z = it->second;
                else if (it == level.end()) z = level.back().second;
                else {
                    const auto& [y0, z0] = *(it - 1);
                    z = it->first - y0 > 1e-6 ? z0 + (it->second - z0) * (y - y0) / (it->first - y0) : z0;
                }
            }
            return on_crossing(p) ? on_plate(p, z) : z;
        };
        gear::draw_floor(q, s, surface, s.rank >= 1 || s.tracks.size() > 1);
        const auto room = [&](V2d p, double r) {
            const Beside b = beside(p);
            return b.side > gear::kOff - 0.12 && !wall_at(p) && (r < 1 || (!wall_at(p + V2d{r, 0}) && !wall_at(p - V2d{r, 0}) && !wall_at(p + V2d{0, r}) && !wall_at(p - V2d{0, r}))) && alone(p, r + 0.3) && !on_crossing(p) && !by_stop(p, 6) && !by_zebra_of(p, 3.0, s.d, s.half + 4) && track_off(p) > 2.4;
        };
        for (const auto& p : gear::plan(s, w.form, left_hand, room)) {
            gear::draw(q, p, w.form, p.what == gear::Part::line ? surface(p.p) + 0.10 : p.what == gear::Part::hut ? terrain(p.p) + 0.05 : floor_z(p.p));
            if (p.what != gear::Part::line) take(p.p, p.what == gear::Part::hut ? 1.8 : p.what == gear::Part::maze ? 1.4 : 0.6);
            ++n_parts;
        }
        place(tile + "via" + std::to_string(i_site), q, 260);
    }

    // ---- under ground ----
    int n_mouth = 0;
    const auto furnished = [&](const std::vector<V2d>& r) { // a column, a shelter, a board or a bench of the platform it is on in its way
        const V2d mid = (r[0] + r[2]) * 0.5;
        for (const auto& q : plats) {
            bool on = false;
            for (std::size_t j = 0; j + 1 < q.cuts.size() && !on; ++j) on = station::gap_to(q.cuts[j], q.cuts[j + 1], mid) < 0.1;
            if (!on) continue;
            double lo = 1e9, hi = -1e9;
            for (const V2d p : r) {
                const double s = station::along(q.cuts, p);
                lo = (std::min)(lo, s), hi = (std::max)(hi, s);
            }
            if (std::any_of(q.full.begin(), q.full.end(), [&](const station::Span& f) { return f.s1 > lo - 0.5 && f.s0 < hi + 0.5; })) return true;
        }
        return false;
    };
    for (std::size_t i = 0; i < w.mouths.size(); ++i) {
        walks::Mouth m = w.mouths[i];
        if (!inside(m.top) || !near_street(m.top, 130)) continue;
        bool on_plat = false;
        if (plat_off(m.top + m.d * (m.run * 0.5)) < 8) { // beside a platform, clear of it; else on it, where nobody has to squeeze past
            const walks::Mouth was = m;
            constexpr double kAside[] = {0, 0.4, -0.4, 0.8, -0.8, 1.2, -1.2, 1.6, -1.6, 2.0, -2.0};
            const auto fits = [&](double aside, double more, auto&& ok) {
                m.top = was.top + right_of(was.d) * aside;
                const auto r = walks::corners(m, more);
                for (std::size_t a = 0; a < r.size(); ++a)
                    for (const double f : {0.0, 0.25, 0.5, 0.75})
                        if (!ok(r[a] + (r[(a + 1) % r.size()] - r[a]) * f)) return false;
                return ok((r[0] + r[2]) * 0.5);
            };
            bool found = false;
            for (const double x : kAside)
                if (!found) found = fits(x, walks::kWall + 0.15, [&](V2d p) { return plat_off(p) > 0.4; });
            if (!found) m.run = (std::min)(m.run, 4.6);
            for (const double x : kAside)
                if (!found && !on_plat) on_plat = fits(x, walks::kWall, [&](V2d p) { return plat_off(p) < 0.1 && track_off(p) > 2.9; }) && !furnished(walks::corners(m, walks::kWall));
            if (!found && !on_plat) continue;
        }
        const auto ring = walks::corners(m, walks::kWall + 0.15);
        const auto all_of = [&](const std::vector<V2d>& r, auto&& ok) {
            for (std::size_t a = 0; a < r.size(); ++a)
                for (const double f : {0.0, 0.5})
                    if (!ok(r[a] + (r[(a + 1) % r.size()] - r[a]) * f)) return false;
            return ok((r[0] + r[2]) * 0.5);
        };
        const bool open = !on_plat && all_of(ring, [&](V2d p) { return inside(p) && inside(p + V2d{1, 1}) && inside(p - V2d{1, 1}) && road_gap(p) > 0.35 && area_at(p, 2u) < 0 && track_off(p) > 2.3 && !wall_at(p) && alone(p, 0.3); }) && !below_deck(m.top, terrain(m.top));
        walks::MouthLook look;
        look.floor = foot::Floor::tiles;
        look.roof = hash_of(m.id, 5) % 100 < 45;
        look.sign = 1;
        foot::Pen q = pen_at(m.top);
        if (open) {
            walks::draw_mouth(q, m, look, [&](V2d p) { return terrain(p); }, true);
            std::vector<foot::P3> hole; // inside the walls, seen from above against the clock
            const V2d r = right_of(m.d);
            const double hw = m.wide * 0.5 + walks::kWall * 0.5;
            for (const auto& [s, x] : {std::pair{0.03, hw}, std::pair{m.run + walks::kWall * 0.5, hw}, std::pair{m.run + walks::kWall * 0.5, -hw}, std::pair{0.03, -hw}}) {
                const V2d p = m.top + m.d * s + r * x;
                hole.push_back({(p.x - m.top.x) * k, (p.y - m.top.y) * k, terrain(p) - q.z0});
            }
            if (!place(tile + "tunel" + std::to_string(i), q, 200, &hole)) continue;
        } else {
            // a small house over the stairs where one cannot dig: on a wide sidewalk, on a yard's paving
            m.run = (std::min)(m.run, 4.6);
            if (!all_of(walks::corners(m, walks::kWall), [&](V2d p) { const Beside b = beside(p); return inside(p) && (on_plat || (b.side > 0.65 && (b.gap > 0 || b.walk))) && track_off(p) > 2.6 && area_at(p, 2u) < 0 && !wall_at(p) && alone(p, 0.5) && !on_crossing(p) && !by_zebra(p, 3.5); }) || by_stop(m.top, 7)) continue;
            // (1.2 m to pass beside it)
            const V2d r = right_of(m.d);
            const auto pass = [&](double side) { const V2d p = m.top + m.d * (m.run * 0.5) + r * (side * (m.wide * 0.5 + walks::kWall + 1.2)); return !wall_at(p) && (on_plat ? plat_off(p) < 0 && track_off(p) > 1.5 : beside(p).side > 0); };
            if (!pass(1) && !pass(-1)) continue;
            walks::draw_mouth(q, m, look, floor_z, false);
            if (!place(tile + "tunel" + std::to_string(i), q, 200)) continue;
        }
        ++n_mouth;
        for (double s = -1; s <= m.run + 0.5; s += 1.2) take(m.top + m.d * s, m.wide * 0.5 + 0.5);
    }

    // ---- over it ----
    for (std::size_t i = 0; i < w.over.size(); ++i) {
        const auto& o = w.over[i];
        if (!inside(o.mid)) continue;
        foot::Pen q = pen_at(o.mid);
        walks::BridgeLook look = o.look;
        look.roof = o.s.covered, look.iron = hash_of(o.s.id, 3) % 3 == 0 ? foot::Ink::blue : hash_of(o.s.id, 3) % 3 == 1 ? foot::Ink::green : foot::Ink::galva;
        walks::draw_bridge(q, o.c, o.z, o.tall, look);
        for (std::size_t j = 0; j < o.posts.size(); ++j) {
            walks::draw_post(q, o.posts[j].first, o.posts[j].second, o.s.wide, floor_z(o.posts[j].first), o.post_top[j]);
            take(o.posts[j].first, 0.8);
        }
        for (const auto& [st, z] : o.stairs) {
            walks::draw_stair(q, st, z, look);
            for (const V2d p : st.spots()) take(p, st.wide * 0.5 + 0.4);
        }
        place(tile + "puente" + std::to_string(i), q, 420);
    }

    for (const auto& f : w.flights)
        if (const V2d m = f.line[f.line.size() / 2]; inside(m)) {
            walks::draw_flight(cell_pen(m), f.line, f.wide, f.t, [&](V2d p) { return terrain(p); }, true);
            for (const V2d p : f.line) take(p, f.wide * 0.5 + 0.4);
        }

    // ---- the paths ----
    const auto ground_ = [&](V2d p) { return terrain(p); };
    const auto street_ground = [&](V2d p) { // (over the spline that lies there already, whose paving is 0.10 over its height)
        const double z = terrain(p);
        const FootWork::Along* at = nullptr;
        double least = 9;
        const auto c = cell(p, 10);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = w.laid.find({c.first + a, c.second + b}); it != w.laid.end())
                    for (const auto& q : it->second)
                        if (const double l = len(q.p - p); l < least) least = l, at = &q;
        return at ? (std::max)(z, at->z + at->g * dot(at->d, p - at->p) + 0.14 - 0.072) : z;
    };
    struct Seg {
        const FootWork::Path* o;
        walks::Cut a, b;
        double gap;
    };
    std::vector<Seg> segs;
    const auto mine_ok = [&](const FootWork::Path& o, const walks::Cut& c) {
        const double g = cars_gap(c.p);
        if (g < -0.3) return false;
        const V2d l = c.p + c.r * (c.lo * 0.8), r = c.p + c.r * (c.hi * 0.8);
        for (const V2d p : {c.p, l, r})
            if (area_at(p, o.street ? 2u : 3u) >= 0 || wall_at(p)) return false;
        if (!o.hard && area_at(c.p, 1u << 2) < 0) return false;
        if (g < 0.9) { // (one that runs along a street is its sidewalk)
            const V2d d = right_of(norm(c.r)) * -1.0;
            if (std::fabs(cars_gap(c.p + d) - cars_gap(c.p - d)) < 0.6) return false;
        }
        for (const auto& m : w.mouths)
            if (len(m.top - c.p) < 14) {
                const V2d v = c.p - m.top;
                if (dot(v, m.d) > -0.9 && dot(v, m.d) < m.run + 0.3 && std::fabs(cross(m.d, v)) < m.wide * 0.5 + 0.3) return false;
            }
        return true;
    };
    for (const auto& o : w.paths) {
        if (!near_(o.lo, o.hi, 5)) continue;
        std::vector<walks::Cut> c = o.c;
        std::vector<char> known(c.size(), 0);
        const auto ok = [&](std::size_t i) {
            if (!known[i]) known[i] = 1, c[i].ok = mine_ok(o, c[i]);
            return c[i].ok;
        };
        for (std::size_t i = 0; i + 1 < c.size(); ++i) {
            if (!inside((c[i].p + c[i + 1].p) * 0.5)) continue;
            const bool a = ok(i), b = ok(i + 1);
            if (!a && !b) continue;
            walks::Cut x = c[i], y = c[i + 1];
            if (a != b) { // where it ends between them
                const auto at = [&](double f) {
                    walks::Cut m = f < 0.5 ? c[i] : c[i + 1];
                    m.p = c[i].p + (c[i + 1].p - c[i].p) * f, m.r = right_of(norm(c[i + 1].p - c[i].p)), m.s = c[i].s + (c[i + 1].s - c[i].s) * f;
                    m.lo = c[i].lo + (c[i + 1].lo - c[i].lo) * f, m.hi = c[i].hi + (c[i + 1].hi - c[i].hi) * f;
                    return m;
                };
                double in = a ? 0 : 1, out = a ? 1 : 0;
                for (int n = 0; n < 6; ++n) (mine_ok(o, at((in + out) * 0.5)) ? in : out) = (in + out) * 0.5;
                if (std::fabs(in - (a ? 0 : 1)) * (c[i + 1].s - c[i].s) < 0.1) continue;
                (a ? y : x) = at(in), (a ? y : x).ok = true;
            }
            segs.push_back({&o, x, y, cars_gap((x.p + y.p) * 0.5)});
        }
    }
    constexpr std::size_t kMost = 1100;
    if (segs.size() > kMost) { // the nearest to a street
        std::vector<double> g;
        for (const auto& s : segs) g.push_back(s.gap);
        std::nth_element(g.begin(), g.begin() + kMost, g.end());
        const double most = g[kMost];
        std::erase_if(segs, [&](const Seg& s) { return s.gap >= most; });
    }
    for (std::size_t i = 0; i < segs.size();) { // as many at once as follow each other in a cell
        std::vector<walks::Cut> run{segs[i].a, segs[i].b};
        const FootWork::Path& o = *segs[i].o;
        foot::Pen& q = cell_pen((segs[i].a.p + segs[i].b.p) * 0.5);
        for (++i; i < segs.size() && segs[i].o == &o && len(segs[i].a.p - run.back().p) < 1e-6 && &cell_pen((segs[i].a.p + segs[i].b.p) * 0.5) == &q; ++i) run.push_back(segs[i].b);
        if (o.street) walks::draw_street(q, run, o.floor, o.side, street_ground, o.lift);
        else walks::draw_path(q, run, o.floor, ground_, o.lift);
    }

    // what stands on a street without cars
    const auto lamp = opt.lamps ? place_lamp(true) : fs::path{}; // (as a square's)
    const bool lamps_ = !lamp.empty();
    int n_lamp = 0, n_things = 0;
    for (const auto& o : w.paths) {
        if (!o.street || !near_(o.lo, o.hi, 5)) continue;
        const double l = o.c.back().s;
        const auto at = [&](double s, V2d& d, double& lo, double& hi) {
            std::size_t i = 0;
            while (i + 2 < o.c.size() && o.c[i + 1].s <= s) ++i;
            const auto &a = o.c[i], &b = o.c[i + 1];
            const double f = (s - a.s) / (std::max)(0.01, b.s - a.s);
            d = norm(b.p - a.p), lo = a.lo + (b.lo - a.lo) * f, hi = a.hi + (b.hi - a.hi) * f;
            return a.p + (b.p - a.p) * f;
        };
        double half = 1e9;
        for (const auto& c : o.c) half = (std::min)(half, (std::min)(-c.lo, c.hi));
        for (const auto& th : walks::furnish(l, half, o.seed)) {
            V2d d;
            double lo = 0, hi = 0;
            const V2d m = at(th.s, d, lo, hi), p = m + right_of(d) * th.x;
            if (!inside(p) || cars_gap(p) < 2.5 || area_at(p, 3u) >= 0 || wall_at(p) || !alone(p, 1.0) || by_stop(p, 7) || by_zebra(p, 3) || n_things > 60) continue;
            if (th.what == walks::Thing::lamp) {
                if (!lamps_ || n_lamp >= 12) continue;
                put(t, lamp, p, street_ground(p) + o.lift, heading_of(d), {}, 0, true), ++n_lamp;
            } else if (th.what == walks::Thing::bench) walks::draw_bench(cell_pen(p), p, dir_of_heading(heading_of(d) + th.turn), street_ground(p) + o.lift);
            else walks::draw_planter(cell_pen(p), p, d, street_ground(p) + o.lift, hash_of(static_cast<std::int64_t>(o.seed), static_cast<int>(th.s)));
            take(p, 1.0), ++n_things;
        }
        // bollards where a street with cars comes in
        double was = 1e9;
        for (double s = 0; s <= l; s += 0.25) {
            V2d d;
            double lo = 0, hi = 0;
            const V2d p = at(s, d, lo, hi);
            if (!near_(p, p, 1)) {
                was = 1e9;
                continue;
            }
            const double g = cars_gap(p);
            if (was < 1e8 && (was - 0.6) * (g - 0.6) <= 0 && was != g && inside(p) && std::fabs(g - was) > 0.12)
                for (const double x : walks::bollards(lo, hi)) {
                    const V2d b = p + right_of(d) * x;
                    if (cars_gap(b, true) < 0.5 || wall_at(b) || !alone(b, 0.3) || by_zebra(b, 1.5)) continue;
                    walks::draw_bollard(cell_pen(b), b, cars_gap(b) > 0 ? street_ground(b) + o.lift : floor_z(b), hash_of(static_cast<std::int64_t>(o.seed), 9) % 100 < 65);
                    take(b, 0.3);
                }
            was = g;
        }
    }
    std::size_t tris = 0;
    for (auto& [c, q] : cells) tris += q.triangles(), place(tile + std::to_string(c.first) + "_" + std::to_string(c.second), q, 230);
    if (n_parts || n_mouth || tris) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": on foot: " + std::to_string(n_parts) + " things at the rails, " + std::to_string(n_mouth) + " mouths, " + std::to_string(segs.size()) + " pieces of path, " + std::to_string(tris) + " triangles");
    if (!took.empty()) {
        std::lock_guard<std::mutex> lk(foot_mu);
        foot_took[here] = std::move(took);
    }
}

std::vector<std::pair<V2d, double>> Gen::foot_taken(const map::MapTileData& t) {
    std::lock_guard<std::mutex> lk(foot_mu);
    const auto it = foot_took.find(TileKey{t.grid_x, t.grid_y});
    auto v = it == foot_took.end() ? std::vector<std::pair<V2d, double>>{} : it->second;
    const V2d mid = fr.tile_origin(t.grid_x, t.grid_y) + V2d{fr.tile_span() / 2, fr.tile_span() / 2};
    for (const auto& g : fuel_gates) // (nor where one drives in to fill up)
        if ((std::max)(std::fabs(g.first.x - mid.x), std::fabs(g.first.y - mid.y)) < fr.tile_span() / 2 + 6) v.push_back(g);
    return v;
}
