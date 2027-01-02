// Part of route_map_gen.cpp: the wires over the streets, one over each tramway's track and the two of a trolleybus over the
// lane it keeps to, and what they hang from: an arm from a post where that reaches, else a cable across the street between
// two posts or house fronts, and stays in the bends. Only where OpenStreetMap has them (route_map_gen_wires.hpp). Planned
// when the houses stand, for all the map at once; all of a 100 m cell is one object, with a plainer one for seen from afar.

void Gen::plan_wires() {
    using namespace decor;
    constexpr double kStep = 2.0, kSpan = 28.0, kBase = 0.1; // (the asphalt lies that much over its spline)
    struct At {
        V2d p, d;
        double z = 0, h = wires::kContact; // the road, the wire over it
        [[nodiscard]] double top() const { return z + h; }
    };
    struct Line {
        std::vector<At> v;
        bool pair = false; // a trolleybus'
        bool cross = false; // over a crossing, from one street into the next
        std::set<std::size_t> held;
    };
    std::vector<Line> lines;

    // --- the tramways
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, V2d>>> fed; // those with a wire, by 40 m
    const auto wired = wires::wired_trams(osm, fr);
    for (const auto& [id, w] : osm.ways)
        if (wired.count(id))
            for (std::size_t i = 1; i < w.nodes.size(); ++i)
                if (const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]); a != osm.nodes.end() && b != osm.nodes.end()) {
                    const V2d p = fr.to_plane(a->second.lat, a->second.lon), q = fr.to_plane(b->second.lat, b->second.lon);
                    std::set<std::pair<int, int>> in;
                    for (double s = 0, l = len(q - p); s < l + 10; s += 10) in.insert(cell(p + (q - p) * ((std::min)(s, l) / (std::max)(l, 0.01))));
                    for (const auto& c : in) fed[c].push_back({p, q});
                }
    const auto is_fed = [&](V2d p) {
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = fed.find({c.first + a, c.second + b}); it != fed.end())
                    for (const auto& [u, v] : it->second)
                        if (seg_dist(p, u, v) < 1.6) return true;
        return false;
    };
    if (!fed.empty())
        for (const auto& t : surface()) {
            if (tag(t.e.tags, "railway") != "tram") continue;
            Line l;
            const auto flush = [&] {
                if (l.v.size() > 1) lines.push_back(std::move(l));
                l = {};
            };
            const int n = (std::max)(1, static_cast<int>(std::lround(t.e.length / kStep)));
            for (int i = 0; i <= n; ++i) {
                const Spot q = spot(t.e, t.e.length * i / n);
                if (is_fed(q.p)) l.v.push_back({q.p, q.d, q.z + kBase});
                else flush();
            }
            flush();
        }
    // --- the trolleybuses
    const auto ways = wires::trolley_streets(osm, net);
    std::map<std::pair<int, bool>, std::size_t> line_of;
    for (const auto& w : ways.on) {
        const auto& e = net.edges[static_cast<std::size_t>(w.first)];
        const double x = wires::lane_across(e.cls, w.second, left_hand);
        Line l;
        l.pair = true;
        const int n = (std::max)(1, static_cast<int>(std::lround(e.length / kStep)));
        for (int i = 0; i <= n; ++i) {
            const Spot q = spot(e, e.length * (w.second ? i : n - i) / n);
            l.v.push_back({q.p + right_of(q.d) * x, q.d * (w.second ? 1.0 : -1.0), q.z + kBase});
        }
        line_of[w] = lines.size();
        lines.push_back(std::move(l));
    }
    // where the street has a lane more or less from there on, the wires go over to the other one little by little
    std::map<std::pair<int, bool>, int> goes, comes;
    for (const auto& [a, b] : ways.through) ++goes[a], ++comes[b];
    for (const auto& [a, b] : ways.through) {
        auto &p = lines[line_of.at(a)].v, &q = lines[line_of.at(b)].v;
        const At &u = p.back(), &v = q.front();
        if (goes[a] != 1 || comes[b] != 1 || dot(u.d, v.d) < 0.9 || len(v.p - u.p) > 25) continue;
        const double aside = std::fabs(cross(u.d, v.p - u.p));
        if (aside < 0.5) continue;
        const std::size_t cut = static_cast<std::size_t>(std::ceil((std::max)(0.0, aside * 8 - len(v.p - u.p)) / 2 / kStep));
        p.resize(p.size() - (std::min)(cut, p.size() / 3));
        q.erase(q.begin(), q.begin() + static_cast<std::ptrdiff_t>((std::min)(cut, q.size() / 3)));
    }
    for (const auto& [a, b] : ways.through) {
        const At u = lines[line_of.at(a)].v.back(), v = lines[line_of.at(b)].v.front();
        if (len(v.p - u.p) < 0.05) continue;
        const auto& ea = net.edges[static_cast<std::size_t>(a.first)];
        const auto& c = net.clusters[static_cast<std::size_t>(a.second ? ea.b : ea.a)];
        std::vector<V2d> p;
        if (c.ring_r > 6) { // round it, over its ring's middle
            const double hand = left_hand ? -1.0 : 1.0;
            const auto ang = [&](V2d q) { return std::atan2(q.y - c.c.y, q.x - c.c.x); };
            const double in = 0.45, a0 = ang(u.p) + hand * in;
            double turn = std::fmod((ang(v.p) - ang(u.p)) * hand + 4 * kPi, 2 * kPi) - 2 * in;
            if (turn < 0.1) turn = 0.1;
            const auto on = [&](double t) { return c.c + V2d{std::cos(a0 + hand * t), std::sin(a0 + hand * t)} * c.ring_r; };
            const auto dir = [&](double t) { return V2d{-std::sin(a0 + hand * t), std::cos(a0 + hand * t)} * hand; };
            p = wires::bend(u.p, u.d, on(0), dir(0));
            for (double t = 1.5 / c.ring_r; t < turn; t += 1.5 / c.ring_r) p.push_back(on(t));
            for (const V2d q : wires::bend(on(turn), dir(turn), v.p, v.d)) p.push_back(q);
        } else {
            p = wires::bend(u.p, u.d, v.p, v.d);
        }
        std::vector<double> s{0};
        for (std::size_t i = 1; i < p.size(); ++i) s.push_back(s.back() + len(p[i] - p[i - 1]));
        Line l;
        l.pair = l.cross = true;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const V2d d = i == 0 ? u.d : i + 1 == p.size() ? v.d : norm(p[i + 1] - p[i - 1]);
            l.v.push_back({p[i], d, u.z + (v.z - u.z) * (s[i] / (std::max)(s.back(), 0.01))});
        }
        lines.push_back(std::move(l));
    }
    if (lines.empty()) return;

    // --- under a bridge and in a tunnel they come down
    std::map<std::pair<int, int>, std::vector<Deck>> over;
    const auto roof = [&](const Deck& k) {
        const int r = static_cast<int>(std::ceil((k.len + k.half) / 40)), cx = cell(k.p).first, cy = cell(k.p).second;
        for (int a = -r; a <= r; ++a)
            for (int b = -r; b <= r; ++b) over[{cx + a, cy + b}].push_back(k);
    };
    for (const auto& k : decks) roof(k);
    for (const auto& t : surface())
        for (std::size_t i = 0; i < t.e.pieces.size(); ++i)
            if (t.in_road[i] == 2) {
                const auto& pc = t.e.pieces[i];
                const Spot s = spot(t.e, pc.s0 + pc.length * 0.5);
                roof({s.p, s.d, 2.5, pc.length * 0.5 + 0.5, s.z});
            }
    const auto headroom = [&](V2d p, double z) { // over the road there: 1e9 under the open sky
        double h = 1e9;
        if (const auto it = over.find(cell(p)); it != over.end())
            for (const auto& k : it->second)
                if (k.z > z + 3 && std::fabs(cross(k.d, p - k.p)) < k.half + 0.6 && std::fabs(dot(k.d, p - k.p)) < k.len) h = (std::min)(h, k.z - 0.9 - z);
        return h;
    };
    struct Tube {
        V2d p;
        double z, half, h;
    };
    std::map<std::pair<int, int>, std::vector<Tube>> tubes;
    for (const auto& e : net.edges)
        for (const auto& pc : e.pieces)
            if (pc.kind > 100 && !e.inner)
                for (double x = 0; x <= pc.length; x += 4) {
                    const Spot s = spot(e, pc.s0 + x);
                    tubes[cell(s.p)].push_back({s.p, s.z, e.cls.half(), (std::min)(5.4, (pc.kind - 100) * 0.5 - 0.6)});
                }
    const auto in_tube = [&](V2d p, double z) {
        double h = 1e9;
        const auto c = cell(p);
        for (int a = -1; a <= 1 && !tubes.empty(); ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = tubes.find({c.first + a, c.second + b}); it != tubes.end())
                    for (const auto& t : it->second)
                        if (std::fabs(t.z - z) < 1.5 && len(t.p - p) < t.half + 2) h = (std::min)(h, t.h);
        return h;
    };
    const auto place = [](V2d p) { return std::pair{std::llround(p.x * 5), std::llround(p.y * 5)}; };
    for (auto& l : lines)
        for (auto& q : l.v)
            if (const double h = (std::min)(headroom(q.p, q.z), in_tube(q.p, q.z)); h < 1e8) q.h = (std::clamp)(h - 0.25, wires::kLowest, wires::kContact);
    for (int pass = 0; pass < 4; ++pass) { // (from one line into the next, too)
        std::map<std::pair<long long, long long>, double> least;
        for (const auto& l : lines)
            for (const At* q : {&l.v.front(), &l.v.back()}) {
                auto& h = least.try_emplace(place(q->p), q->h).first->second;
                h = (std::min)(h, q->h);
            }
        for (auto& l : lines) {
            std::vector<double> h;
            for (const auto& q : l.v) h.push_back(q.h);
            h.front() = (std::min)(h.front(), least.at(place(l.v.front().p))), h.back() = (std::min)(h.back(), least.at(place(l.v.back().p)));
            wires::lower(h, kStep);
            for (std::size_t i = 0; i < h.size(); ++i) l.v[i].h = h[i];
        }
    }

    // --- what is in a post's way
    struct Paved {
        V2d p, d;
        double z, road, wl, wr, reach; // reach: how far out there is anything to stand on (a bridge: its parapet)
    };
    std::map<std::pair<int, int>, std::vector<Paved>> asphalt; // every metre, by 20 m
    for (const auto& e : net.edges) {
        if (e.inner || e.pieces.empty()) continue;
        for (const auto& pc : e.pieces) {
            const int n = (std::max)(1, static_cast<int>(std::ceil(pc.length)));
            for (int i = 0; i <= n; ++i) {
                const Spot s = spot(e, pc.s0 + pc.length * i / n);
                asphalt[cell(s.p, 20)].push_back({s.p, s.d, s.z, e.cls.road_half(), 0.1 * e.cls.side_l_dm, 0.1 * e.cls.side_r_dm, pc.kind == 0 ? 1e9 : e.cls.road_half() + (std::max)(0.3, 0.1 * e.cls.side_dm()) + 0.2});
            }
        }
    }
    for (const auto& r : rs) // (the crossings)
        if (r.edge < 0 && r.road != 1.8) asphalt[cell(r.p, 20)].push_back({r.p, r.d, r.z, r.road, r.wl, r.wr, 1e9});
    struct Cross {
        std::vector<V2d> ring;
        double z;
    };
    std::map<std::pair<int, int>, std::vector<Cross>> crosses; // the crossings' own asphalt, between the mouths of their streets; by 20 m
    for (std::size_t ci = 0; ci < net.clusters.size(); ++ci) {
        std::vector<wires::Mouth> m;
        double z = 0;
        for (const int ei : net.clusters[ci].edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.inner || e.pieces.empty()) continue;
            for (const bool end : {false, true})
                if ((end ? e.b : e.a) == static_cast<int>(ci)) {
                    const Spot s = spot(e, end ? e.length : 0);
                    m.push_back({s.p, s.d * (end ? -1.0 : 1.0), e.cls.road_half()}), z += s.z;
                }
        }
        if (m.size() < 2) continue;
        z /= static_cast<double>(m.size());
        const auto ring = wires::between(std::move(m));
        V2d lo = ring.front(), hi = lo;
        for (const V2d q : ring) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        const auto a = cell(lo, 20), b = cell(hi, 20);
        for (int x = a.first; x <= b.first; ++x)
            for (int y = a.second; y <= b.second; ++y) crosses[{x, y}].push_back({ring, z});
    }
    std::map<std::pair<int, int>, std::vector<V2d>> rails, keep_off, slim; // tracks; stops and entrances (3.5 m); lamps and trees (0.9 m)
    for (const auto& t : surface())
        for (double s = 0; s <= t.e.length; s += 1) rails[cell(spot(t.e, s).p, 20)].push_back(spot(t.e, s).p);
    for (const auto& s : stops)
        if (!s.start_only && s.edge >= 0) {
            const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
            if (e.pieces.empty()) continue;
            const V2d d = spot(e, s.fwd ? s.s : e.length - s.s).d * (s.fwd ? 1.0 : -1.0), out = right_of(d) * (left_hand ? -1.0 : 1.0);
            for (double y = -9; y <= 3; y += 3) keep_off[cell(s.p, 20)].push_back(s.p + d * y + out * 1.2); // (its doors, its shelter)
        }
    for (const auto& s : rail_stops) keep_off[cell(s.wait.p, 20)].push_back(s.wait.p);
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty()) continue;
        const V2d p = fr.to_plane(n.lat, n.lon);
        if (!tag(n.tags, "entrance").empty() || tag(n.tags, "amenity") == "parking_entrance" || tag(n.tags, "highway") == "bus_stop") keep_off[cell(p, 20)].push_back(p);
        if (tag(n.tags, "natural") == "tree" || tag(n.tags, "highway") == "street_lamp") slim[cell(p, 20)].push_back(p);
    }
    struct Mouth { // where people cross, where a yard or a tram's platform is come into: a stretch across the sidewalk
        V2d a, b;
        double wide;
        bool drive;
    };
    std::map<std::pair<int, int>, std::vector<Mouth>> mouths_;
    const auto mouth = [&](V2d a, V2d b, double wide, bool drive) {
        std::set<std::pair<int, int>> in;
        for (double s = 0, l = len(b - a); s < l + 10; s += 10) in.insert(cell(a + (b - a) * ((std::min)(s, l) / (std::max)(l, 0.01)), 20));
        for (const auto& c : in) mouths_[c].push_back({a, b, wide, drive});
    };
    for (const auto& [id, w] : osm.ways) {
        const auto &hw = tag(w.tags, "highway"), &fw = tag(w.tags, "footway");
        const bool plat = hw == "platform" || tag(w.tags, "railway") == "platform" || tag(w.tags, "public_transport") == "platform";
        const bool drive = hw == "service" || hw == "track" || (drivable(w.tags) && !plat), walk = fw == "crossing" || tag(w.tags, "path") == "crossing" || hw == "steps";
        if (!plat && !drive && !walk) continue;
        for (std::size_t i = 1; i < w.nodes.size(); ++i)
            if (const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]); a != osm.nodes.end() && b != osm.nodes.end())
                mouth(fr.to_plane(a->second.lat, a->second.lon), fr.to_plane(b->second.lat, b->second.lon), plat ? 1.2 : 2.8, drive);
    }
    for (const auto& z : zebras) { // (its ramps, on both sides of the street it is painted on)
        const Paved* on = nullptr;
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = asphalt.find({cell(z.p, 20).first + a, cell(z.p, 20).second + b}); it != asphalt.end())
                    for (const auto& r : it->second)
                        if (!on || len(r.p - z.p) < len(on->p - z.p)) on = &r;
        if (on) mouth(z.p - right_of(on->d) * (on->road + 3), z.p + right_of(on->d) * (on->road + 3), 3.0, false);
    }
    if (opt.lamps) // (as add_lamps has them: on the one side or the other)
        for (const auto& e : net.edges) {
            for (const LampSpot& l : lamps_of(e))
                for (const double side : {-1.0, 1.0}) {
                    if (l.twin && side != l.side) continue; // (that one never changes sides)
                    const Spot q = spot(e, l.s);
                    const V2d p = q.p + right_of(q.d) * (side * (e.cls.road_half() + l.out));
                    slim[cell(p, 20)].push_back(p);
                }
        }
    struct Front {
        V2d a, b;
        double high;
    };
    std::map<std::pair<int, int>, std::vector<Front>> fronts;
    for (const auto& [k, v] : lots)
        for (const auto& l : v) {
            if (l.stock >= 0 || l.bare) continue; // (no wall along its outline)
            for (std::size_t i = 0; i < l.h.poly.size(); ++i) {
                const V2d a = l.h.poly[i], b = l.h.poly[(i + 1) % l.h.poly.size()];
                std::set<std::pair<int, int>> in;
                for (double s = 0, w = len(b - a); s < w + 5; s += 5) in.insert(cell(a + (b - a) * ((std::min)(s, w) / (std::max)(w, 0.01)), 20));
                for (const auto& c : in) fronts[c].push_back({a, b, l.h.height});
            }
        }
    const auto near_of = [&](const auto& grid, V2d p, auto&& what) { // until it says true
        const auto c = cell(p, 20);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = grid.find({c.first + a, c.second + b}); it != grid.end())
                    for (const auto& q : it->second)
                        if (what(q)) return true;
        return false;
    };
    // May a post stand at p, beside a road z high? foot: what it stands on
    const auto stands = [&](V2d p, double z, double& foot) {
        const Paved* by = nullptr;
        double gap = 1e9;
        if (near_of(asphalt, p, [&](const Paved& r) {
                if (r.z < z - 3 || r.z > z + 9) return false;
                const double g = len(p - r.p) - r.road;
                if (g < gap) gap = g, by = &r;
                return g < 0.4;
            })) return false;
        if (near_of(crosses, p, [&](const Cross& c) { return std::fabs(c.z - z) < 3 && wires::on(c.ring, p, 0.4); })) return false;
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        if (!tile_order.count(k)) return false;
        foot = terrain(p);
        if (by) {
            const double x = dot(p - by->p, right_of(by->d)), w = x < 0 ? by->wl : by->wr;
            if (std::fabs(x) > by->reach && gap < 6) return false;
            if (gap < w || (by->reach < 1e8 && gap < 6)) foot = by->z + 0.25;
        }
        if (std::fabs(foot - z) > 2.0 || below_deck(p, foot) || headroom(p, foot) < 12 || in_tube(p, z) < 1e8) return false;
        if (near_of(rails, p, [&](V2d q) { return len(q - p) < 2.1; }) || near_of(keep_off, p, [&](V2d q) { return len(q - p) < 3.0; }) || near_of(slim, p, [&](V2d q) { return len(q - p) < 0.9; })) return false;
        if (near_of(mouths_, p, [&](const Mouth& m) {
                if (seg_dist(p, m.a, m.b) > m.wide) return false;
                return !m.drive || !by || std::fabs(dot(norm(m.b - m.a), by->d)) < 0.8; // (not the street it stands beside)
            })) return false;
        if (near_of(fronts, p, [&](const Front& f) { return seg_dist(p, f.a, f.b) < 0.35; })) return false;
        return area_at(p, 1u << 1) < 0;
    };
    const auto hits = [](V2d a, V2d b, V2d c, V2d d, double& t) { // a-b over c-d, how far along a-b
        const V2d u = b - a, v = d - c;
        const double k = cross(u, v);
        if (std::fabs(k) < 1e-9) return false;
        t = cross(c - a, v) / k;
        const double s = cross(c - a, u) / k;
        return t >= 0 && t <= 1 && s >= 0 && s <= 1;
    };
    struct Hook { // what a cable is tied to
        V2d p;
        double foot = 0, top = 0;
        bool wall = false;
    };
    std::vector<Hook> posts;
    std::map<std::pair<int, int>, std::vector<std::size_t>> post_at; // by 20 m
    // The first place for one from p on along r, no further than `far_`: a post, or a house's front behind a narrow sidewalk.
    const auto look = [&](V2d p, V2d r, double from, double far_, double z, double top, Hook& out) {
        double wall = 1e9, high = 0;
        for (double m = 0; m <= far_ + 5; m += 20)
            (void)near_of(fronts, p + r * m, [&](const Front& f) {
                double t = 0;
                if (hits(p, p + r * (far_ + 5), f.a, f.b, t) && t * (far_ + 5) < wall) wall = t * (far_ + 5), high = f.high;
                return false;
            });
        for (double k = from; k <= (std::min)(far_, wall - 0.35); k += 0.25) {
            const V2d q = p + r * k;
            // (one that stands already)
            Hook had;
            if (near_of(post_at, q, [&](std::size_t i) { return len(posts[i].p - q) < 1.5 && std::fabs(posts[i].foot - z) < 2.5 ? (had = posts[i], true) : false; })) return out = had, true;
            double foot = 0;
            if (!stands(q, z, foot)) continue;
            if (wall < k + 4.0 && terrain(p + r * wall) + high > top + 0.6) break; // (the front instead)
            out = {q, foot, top, false};
            return true;
        }
        if (wall > from && wall <= far_ && terrain(p + r * wall) + high > top + 0.6) return out = {p + r * wall, 0, top, true}, true;
        return false;
    };
    const auto keep = [&](const Hook& h) {
        if (h.wall) return;
        if (near_of(post_at, h.p, [&](std::size_t i) { return len(posts[i].p - h.p) < 0.1 ? (posts[i].top = (std::max)(posts[i].top, h.top), true) : false; })) return;
        post_at[cell(h.p, 20)].push_back(posts.size());
        posts.push_back(h);
    };

    // --- the supports
    struct Ref {
        std::size_t l, i;
    };
    std::map<std::pair<int, int>, std::vector<Ref>> at_; // the lines, by 20 m
    for (std::size_t l = 0; l < lines.size(); ++l)
        for (std::size_t i = 0; i < lines[l].v.size(); ++i) at_[cell(lines[l].v[i].p, 20)].push_back({l, i});
    struct Load {
        double x; // from the middle of the support's line, along r
        At at;
        bool pair;
    };
    struct Support {
        At q;
        V2d r;
        Hook a, b; // an arm: only a
        bool arm = false;
        std::vector<Load> on;
    };
    std::vector<Support> sup;
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, V2d>>> held_at; // where a wire is held, and its direction; by 20 m
    const auto held = [&](const At& q, double within) {
        return near_of(held_at, q.p, [&](const std::pair<V2d, V2d>& h) { return std::fabs(dot(h.second, q.d)) > 0.8 && std::fabs(dot(h.first - q.p, q.d)) < within && std::fabs(cross(q.d, h.first - q.p)) < 1.2; });
    };
    int n_arm = 0, n_span = 0, n_wall = 0, n_stay = 0, n_none = 0;
    const auto support = [&](std::size_t li, std::size_t i) {
        const At q = lines[li].v[i];
        if (headroom(q.p, q.z) < 9 || in_tube(q.p, q.z) < 1e8) return false;
        const V2d r = right_of(q.d);
        std::map<std::size_t, std::pair<double, std::size_t>> by; // of each line, its point nearest to the cross-section
        for (double m : {-10.0, 0.0, 10.0})
            (void)near_of(at_, q.p + r * m, [&](const Ref& f) {
                const At& o = lines[f.l].v[f.i];
                const double y = std::fabs(dot(o.p - q.p, q.d)), x = dot(o.p - q.p, r);
                if (y > 1.05 || std::fabs(x) > 13 || std::fabs(o.z - q.z) > 1.5 || std::fabs(dot(o.d, q.d)) < 0.85) return false;
                const auto it = by.find(f.l);
                if (it == by.end() || y < it->second.first) by[f.l] = {y, f.i};
                return false;
            });
        Support s;
        s.q = q, s.r = r;
        for (const auto& [l, w] : by) s.on.push_back({dot(lines[l].v[w.second].p - q.p, r), lines[l].v[w.second], lines[l].pair});
        std::sort(s.on.begin(), s.on.end(), [](const Load& a, const Load& b) { return a.x < b.x; });
        // (not over a house, nor over another carriageway's far side: from the outermost wires on)
        const double lo = s.on.front().x, hi = s.on.back().x, top = q.top() + 1.3;
        Hook a, b;
        const bool left = look(q.p + r * lo, r * -1.0, 1.0, 13, q.z, top, a), right = look(q.p + r * hi, r, 1.0, 13, q.z, top, b);
        const double ra = left ? hi - dot(a.p - q.p, r) : 1e9, rb = right ? dot(b.p - q.p, r) - lo : 1e9;
        const double arm_a = a.wall ? 1e9 : ra, arm_b = b.wall ? 1e9 : rb, reach = (std::min)(arm_a, arm_b);
        if (reach < 6.8 || (reach < 9.0 && !(left && right))) {
            s.arm = true;
            s.a = arm_a <= arm_b ? a : b;
            ++n_arm;
        } else if (left && right && len(b.p - a.p) < 30) {
            s.a = a, s.b = b;
            keep(b), ++n_span, n_wall += a.wall + b.wall;
        } else {
            return false;
        }
        keep(s.a);
        for (const auto& [l, w] : by) lines[l].held.insert(w.second), held_at[cell(lines[l].v[w.second].p, 20)].push_back({lines[l].v[w.second].p, lines[l].v[w.second].d});
        sup.push_back(std::move(s));
        return true;
    };
    for (const bool crossing : {false, true})
        for (std::size_t li = 0; li < lines.size(); ++li) {
            const auto& v = lines[li].v;
            if (lines[li].cross != crossing) continue;
            const double whole = kStep * static_cast<double>(v.size() - 1);
            if (crossing && whole < kSpan) continue;
            // (a post keeps clear of the mouths, where the signals are)
            const std::size_t n = v.size(), first = whole > 24 ? 4 : n / 2, last = whole > 24 ? n - 5 : n / 2;
            const std::size_t gap = static_cast<std::size_t>(kSpan / kStep);
            for (std::size_t i = first; i <= last;) {
                std::size_t next = i + gap;
                if (last > i && next > last && last - i > 5) next = last;
                if (!held(v[i], 13)) {
                    bool done = false;
                    for (const int m : {0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6, 8, -8})
                        if (const auto k = static_cast<std::ptrdiff_t>(i) + m; !done && k >= 0 && k < static_cast<std::ptrdiff_t>(n) && (held(v[static_cast<std::size_t>(k)], 11) || support(li, static_cast<std::size_t>(k)))) done = true;
                    n_none += !done;
                }
                i = next;
            }
        }

    // --- the wires, their corners; in a bend each is held from outside
    struct Wire {
        std::vector<At> v;
        bool pair;
    };
    std::vector<Wire> drawn;
    struct Stay {
        decor::V3 a, b;
        bool wall;
    };
    std::vector<Stay> stays;
    double m_tram = 0, m_trolley = 0;
    for (auto& l : lines) {
        const auto at = wires::corners(l.v, l.held, 0.18, 0.12);
        Wire w;
        w.pair = l.pair;
        V2d tied{1e9, 1e9};
        for (const auto i : at) w.v.push_back(l.v[i]);
        for (std::size_t i = 1; i < w.v.size(); ++i) (l.pair ? m_trolley : m_tram) += len(w.v[i].p - w.v[i - 1].p);
        for (std::size_t i = 1; i + 1 < w.v.size(); ++i) {
            const At& q = w.v[i];
            const V2d u = norm(q.p - w.v[i - 1].p), v = norm(w.v[i + 1].p - q.p);
            const double turn = std::acos((std::clamp)(dot(u, v), -1.0, 1.0));
            if (turn < 0.09 || len(q.p - tied) < 4.5 || l.held.count(at[i]) || headroom(q.p, q.z) < 9 || in_tube(q.p, q.z) < 1e8) continue;
            const V2d out = norm(u - v); // (the wire pulls the other way)
            const Hook* best = nullptr;
            double near_ = 20;
            for (double m : {0.0, 12.0})
                (void)near_of(post_at, q.p + out * m, [&](std::size_t k) {
                    const V2d t = posts[k].p - q.p;
                    if (const double d = len(t); d > 2 && d < near_ && dot(norm(t), out) > 0.6 && std::fabs(posts[k].foot - q.z) < 2.5) near_ = d, best = &posts[k];
                    return false;
                });
            Hook made_;
            if (!best && look(q.p, out, 1.5, 16, q.z, q.top() + 1.2, made_)) keep(made_), best = &made_;
            if (!best) continue;
            // (no cable through a house)
            double t = 0;
            bool shut = false;
            for (double m = 0; m <= len(best->p - q.p); m += 15)
                shut = shut || near_of(fronts, q.p + norm(best->p - q.p) * m, [&](const Front& f) { return hits(q.p, best->p, f.a, f.b, t) && t < 0.98; });
            if (shut) continue;
            ++n_stay, tied = q.p;
            stays.push_back({{q.p.x, q.p.y, q.top() + 0.04}, {best->p.x, best->p.y, (std::max)(q.top() + 0.3, best->top - 0.25)}, best->wall});
        }
        drawn.push_back(std::move(w));
    }

    // --- all of it drawn: [0] near, [1] from afar
    struct Cell {
        o3d::WritableMesh m[2];
        double z = 0;
    };
    // (as wide as the houses' cells: with 64 m a tile had twice the objects, of some 200 triangles each)
    const double kCell = fr.tile_span() / (std::max)(1.0, std::round(fr.tile_span() / 100.0));
    std::map<std::pair<TileKey, std::pair<int, int>>, Cell> cells;
    const auto mid = [&](TileKey t, std::pair<int, int> c) {
        const V2d o = fr.tile_origin(t.first, t.second);
        return V2d{o.x + (c.first + 0.5) * kCell, o.y + (c.second + 0.5) * kCell};
    };
    const auto draw = [&](V2d p, double z, auto&& what) {
        TileKey t;
        fr.tile_of(p, t.first, t.second);
        if (!tile_order.count(t)) return;
        const V2d o = fr.tile_origin(t.first, t.second);
        const std::pair<int, int> q{static_cast<int>((p.x - o.x) / kCell), static_cast<int>((p.y - o.y) / kCell)};
        auto& c = cells[{t, q}];
        if (c.m[0].materials.empty()) begin(c.m[0]), begin(c.m[1]), c.z = z;
        const V2d m = mid(t, q);
        const double k = fr.scale(t.second), z0 = c.z;
        what(c.m, [=](V2d a, double za) { return decor::V3{(a.x - m.x) * k, (a.y - m.y) * k, za - z0}; });
    };
    // three sides are enough for a wire
    const auto wire = [](o3d::WritableMesh& m, decor::V3 a, decor::V3 b, double wide) {
        const double l = std::hypot(b.x - a.x, b.y - a.y);
        if (l < 0.01) return bar(m, a, b, wide, kBlack);
        const double rx = (b.y - a.y) / l * wide * 0.5, ry = -(b.x - a.x) / l * wide * 0.5, up = wide * 0.5;
        const auto at = [&](decor::V3 p, int i) { return i == 0 ? decor::V3{p.x - rx, p.y - ry, p.z - up} : i == 1 ? decor::V3{p.x + rx, p.y + ry, p.z - up} : decor::V3{p.x, p.y, p.z + up}; };
        for (int i = 0; i < 3; ++i) quad(m, at(a, i), at(b, i), at(b, (i + 1) % 3), at(a, (i + 1) % 3), kBlack);
    };
    for (const auto& w : drawn)
        for (std::size_t i = 1; i < w.v.size(); ++i) {
            const At &a = w.v[i - 1], &b = w.v[i];
            draw((a.p + b.p) * 0.5, a.z, [&](o3d::WritableMesh* m, auto&& to) {
                if (!w.pair) {
                    wire(m[0], to(a.p, a.top()), to(b.p, b.top()), 0.028), wire(m[1], to(a.p, a.top()), to(b.p, b.top()), 0.03);
                    return;
                }
                for (const double x : {-wires::kPairHalf, wires::kPairHalf}) wire(m[0], to(a.p + right_of(a.d) * x, a.top()), to(b.p + right_of(b.d) * x, b.top()), 0.028);
                wire(m[1], to(a.p, a.top()), to(b.p, b.top()), 0.04); // (afar the two are one)
            });
        }
    const auto hanger = [&](o3d::WritableMesh& m, auto&& to, const Load& l, double from) { // from the cable down to the wire
        const V2d p = l.at.p;
        const double t = l.at.top();
        if (l.pair) {
            const V2d r = right_of(l.at.d) * wires::kPairHalf;
            bar(m, to(p - r, t + 0.08), to(p + r, t + 0.08), 0.035, kDark);
            bar(m, to(p, t + 0.08), to(p, from), 0.03, kDark);
        } else {
            bar(m, to(p, t), to(p, from), 0.03, kDark);
        }
    };
    for (const auto& s : sup)
        draw(s.q.p, s.q.z, [&](o3d::WritableMesh* m, auto&& to) {
            const double low = s.q.top();
            if (s.arm) {
                const double from = dot(s.a.p - s.q.p, s.r), side = from < s.on.front().x ? 1.0 : -1.0, end = side > 0 ? s.on.back().x + 0.35 : s.on.front().x - 0.35;
                const double h = low + 0.42;
                const V2d tip = s.q.p + s.r * end;
                bar(m[0], to(s.a.p, h), to(tip, h), 0.055, kSteel);
                wire(m[1], to(s.a.p, h), to(tip, h), 0.06);
                wire(m[0], to(s.a.p, (std::max)(s.a.top - 0.05, h + 0.5)), to(s.a.p + (tip - s.a.p) * 0.75, h + 0.03), 0.025);
                for (const auto& l : s.on) hanger(m[0], to, l, h);
                return;
            }
            // the cable: from its hooks down to the wires it carries, straight between them
            decor::V3 was = to(s.a.p, s.a.top);
            for (const auto& l : s.on) {
                const decor::V3 now = to(l.at.p, l.at.top() + 0.4);
                wire(m[0], was, now, 0.02);
                was = now;
                hanger(m[0], to, l, l.at.top() + 0.4);
            }
            wire(m[0], was, to(s.b.p, s.b.top), 0.02);
            for (const Hook* k : {&s.a, &s.b})
                if (k->wall) block(m[0], to(k->p, k->top - 0.12), s.r, 0.05, 0.12, to(k->p, k->top + 0.12).z, kDark);
        });
    for (const auto& s : stays)
        draw({s.a.x, s.a.y}, s.a.z - wires::kContact, [&](o3d::WritableMesh* m, auto&& to) {
            wire(m[0], to({s.a.x, s.a.y}, s.a.z), to({s.b.x, s.b.y}, s.b.z), 0.02);
            if (s.wall) block(m[0], to({s.b.x, s.b.y}, s.b.z - 0.12), norm(V2d{s.b.x - s.a.x, s.b.y - s.a.y}), 0.05, 0.12, to({s.b.x, s.b.y}, s.b.z + 0.12).z, kDark);
        });
    for (const auto& p : posts)
        draw(p.p, p.foot, [&](o3d::WritableMesh* m, auto&& to) {
            const double top = p.top + 0.2;
            decor::round(m[0], to(p.p, p.foot - 0.6), 0.13, 0.08, to(p.p, top).z, 6, kSteel);
            decor::round(m[0], to(p.p, p.foot - 0.1), 0.2, 0.17, to(p.p, p.foot + 0.35).z, 6, kSteel);
            decor::round(m[1], to(p.p, p.foot - 0.6), 0.13, 0.1, to(p.p, top).z, 3, kSteel, false);
        });
    std::size_t near_n = 0, far_n = 0, most = 0, made_n = 0;
    for (auto& [k, c] : cells) {
        const auto& [t, q] = k;
        if (c.m[0].triangles.empty()) continue;
        const std::string stem = "cables_" + std::to_string(t.first) + "_" + std::to_string(t.second) + "_" + std::to_string(q.first) + "_" + std::to_string(q.second);
        near_n += c.m[0].triangles.size(), far_n += c.m[1].triangles.size(), most = (std::max)(most, c.m[0].triangles.size());
        const bool afar = !c.m[1].triangles.empty() && write(sco_dir, stem + "_l", std::move(c.m[1]), true);
        if (!write(sco_dir, stem, std::move(c.m[0]), true)) continue;
        if (afar) { // one object of the two
            std::error_code ec;
            fs::remove(sco_dir / (stem + "_l.sco"), ec);
            std::ofstream o(sco_dir / (stem + ".sco"), std::ios::trunc);
            o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n[LOD]\n1.2\n\n[mesh]\n" << stem << ".o3d\n\n[LOD]\n0.2\n\n[mesh]\n" << stem << "_l.o3d\n\n[fixed]\n\n[nocollision]\n\n[absheight]\n\n";
        }
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        wire_things[t].push_back({stem, mid(t, q), c.z});
        ++made_n;
    }
    log::info("routegen: wires: " + std::to_string(static_cast<int>(m_tram)) + " m over tramways, " + std::to_string(static_cast<int>(m_trolley)) + " m for trolleybuses (" + std::to_string(ways.on.size()) + " street sides, " +
              std::to_string(ways.through.size()) + " ways over crossings); " + std::to_string(posts.size()) + " posts, " + std::to_string(n_arm) + " arms, " + std::to_string(n_span) + " cables across, " +
              std::to_string(n_wall) + " ends on houses, " + std::to_string(n_stay) + " stays, no room " + std::to_string(n_none) + "; " + std::to_string(made_n) + " objects, " + std::to_string(near_n) + " triangles (most " +
              std::to_string(most) + "), from afar " + std::to_string(far_n));
    if (const char* f = std::getenv("GEN_TELL_WIRES")) { // (for looking at it without the editor)
        std::ofstream o(f, std::ios::trunc);
        for (const auto& [c, v] : asphalt)
            for (const auto& r : v) o << "r " << r.p.x << ' ' << r.p.y << ' ' << r.road << ' ' << r.z << '\n';
        for (const auto& [k, v] : lots)
            for (const auto& l : v) {
                o << 'h';
                for (const V2d p : l.h.poly) o << ' ' << p.x << ' ' << p.y;
                o << '\n';
            }
        for (const auto& w : drawn) {
            o << (w.pair ? "t" : "w");
            for (const auto& q : w.v) o << ' ' << q.p.x << ' ' << q.p.y << ' ' << q.z << ' ' << q.h;
            o << '\n';
        }
        for (const auto& s : sup) {
            const V2d e = s.arm ? s.q.p + s.r * (dot(s.a.p - s.q.p, s.r) < s.on.front().x ? s.on.back().x : s.on.front().x) : s.b.p;
            o << (s.arm ? "a " : "c ") << s.a.p.x << ' ' << s.a.p.y << ' ' << e.x << ' ' << e.y << ' ' << s.a.wall << ' ' << s.b.wall << '\n';
        }
        for (const auto& s : stays) o << "y " << s.a.x << ' ' << s.a.y << ' ' << s.b.x << ' ' << s.b.y << '\n';
        for (const auto& p : posts) o << "p " << p.p.x << ' ' << p.p.y << ' ' << p.foot << ' ' << p.top << '\n';
        for (const auto& s : stops) o << "s " << s.p.x << ' ' << s.p.y << '\n';
        for (const auto& z : zebras) o << "z " << z.p.x << ' ' << z.p.y << '\n';
    }
}

void Gen::add_wires(map::MapTileData& t) {
    std::call_once(wires_once, [&] { plan_wires(); });
    if (const auto it = wire_things.find(TileKey{t.grid_x, t.grid_y}); it != wire_things.end())
        for (const auto& o : it->second) put(t, sco_dir / (o.stem + ".sco"), o.p, o.z, 0, {}, 0, true);
}
