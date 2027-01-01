// Part of route_map_gen.cpp: the filling stations (fuel_station.hpp has their shapes and what is decided about them). amenity=fuel is a
// point, the ground it stands on, its building or its roof: here its place is found, on which nobody else puts anything from then on.

namespace {
const Tags kFuelSite{{"building", "fuel_station"}}; // (Gen::areas points at it)
} // namespace

// Once the ground is there, before the landmarks: a roof that is mapped as one is not drawn as plain columns and a slab then.
// far_osm: what was asked for the decoration (null: nobody was asked, or answered).
void Gen::plan_fuel(const OsmData* far_osm) {
    if (opt.decor <= 0 || cross_only || tiles.empty()) return;
    const auto t0 = std::chrono::steady_clock::now();
    struct Mapped2 {
        std::int64_t id = 0;
        std::vector<V2d> ring; // (empty: a point)
        V2d c;
        const Tags* t = nullptr;
    };
    const auto tile_at = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        return k;
    };
    std::map<std::int64_t, Mapped2> grounds, shops, roofs, dots; // (by their numbers: the same every time)
    for (const OsmData* d : {static_cast<const OsmData*>(&osm), far_osm}) {
        if (!d) continue;
        for (const auto& [id, n] : d->nodes)
            if (!n.tags.empty() && tag(n.tags, "amenity") == "fuel") {
                Mapped2 q;
                q.id = id, q.c = fr.to_plane(n.lat, n.lon), q.t = &n.tags;
                if (tile_order.count(tile_at(q.c))) dots.try_emplace(id, std::move(q));
            }
        for (const auto& [id, w] : d->ways) {
            const std::string& b = tag(w.tags, "building");
            const bool sells = tag(w.tags, "amenity") == "fuel", roof = b == "roof" || b == "carport";
            if ((!sells && !roof) || w.nodes.size() < 4 || w.nodes.front() != w.nodes.back() || of_station.count(id) || tag(w.tags, "location") == "underground") continue;
            Mapped2 q;
            q.id = id, q.t = &w.tags;
            for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
                if (const auto it = d->nodes.find(w.nodes[i]); it != d->nodes.end()) q.ring.push_back(fr.to_plane(it->second.lat, it->second.lon));
            if (q.ring.size() < 3) continue;
            for (const V2d p : q.ring) q.c = q.c + p * (1.0 / static_cast<double>(q.ring.size()));
            if (!tile_order.count(tile_at(q.c))) continue;
            (roof ? roofs : b.empty() || b == "no" ? grounds : shops).try_emplace(id, std::move(q));
        }
    }
    // (a roof over anything else stays what it was)
    const auto near_dot = [&](const Mapped2& r) {
        const Turned b = box_of(r.ring);
        const double size = b.l * b.w;
        return std::any_of(dots.begin(), dots.end(), [&](const auto& q) {
            return fuel::in_box(q.second.c, b.c, b.d, b.l, b.w, 3) || (size > 40 && size < 900 && fuel::in_box(q.second.c, b.c, b.d, b.l, b.w, 14));
        });
    };
    const auto ground_of = [&](V2d p) -> const Mapped2* {
        for (const auto& [id, g] : grounds)
            if (in_ring(g.ring, p)) return &g;
        return nullptr;
    };
    std::erase_if(roofs, [&](const auto& q) { return tag(*q.second.t, "amenity") != "fuel" && !ground_of(q.second.c) && !near_dot(q.second); });
    if (grounds.empty() && shops.empty() && roofs.empty() && dots.empty()) return;
    index_bare(); // (may_build goes by it; plan_houses does it again)
    const std::string cc = hong_kong ? std::string("HK") : sign_country();
    if (!fuel::write_pictures(sco_dir / "texture", cc)) {
        log::warn("routegen: filling stations: could not write their pictures");
        return;
    }

    struct Site {
        const Mapped2* m = nullptr;
        const std::vector<V2d>* within = nullptr; // its ground
        const Mapped2* roof = nullptr;
        bool sign = true;
    };
    // somebody's building, water, a park... there
    const auto built = [&](V2d p, const Site& s) {
        const auto it = area_grid.find(cell(p, 100));
        if (it != area_grid.end())
            for (const int i : it->second) {
                const Area& a = areas[static_cast<std::size_t>(i)];
                const bool counts = a.kind <= 1 || (!s.within && ((a.kind == 2 && a.use != Use::none) || a.kind == 4 || a.kind == 6 || a.kind == 8));
                if (counts && !(a.kind == 0 && s.roof && a.id == s.roof->id) && in_area(a, p)) return true;
            }
        return std::any_of(fuel_rings.begin(), fuel_rings.end(), [&](const auto& r) { return in_ring(r, p); });
    };
    const auto free = [&](V2d p, const Site& s) {
        if (!tile_order.count(tile_at(p)) || (s.within && !s.roof && !in_ring(*s.within, p)) || beside(p).gap < 0.05 || on_crossing(p) || built(p, s) || plat_off(p) < 0.5) return false;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a) // (up in the air, in a cutting, a track, a bike path: nothing under nor beside them)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& q = rs[static_cast<std::size_t>(i)]; (q.lv != 0 || i >= static_cast<int>(rs_streets)) && fuel::off_band(p - q.p, q.d, q.half) < 1.0) return false;
        for (const auto& H : metro_halls)
            for (const auto& o : H.mouths) {
                const V2d v = p - o.p;
                if (const double y = dot(v, o.u); y > -kMouthLong - 1.5 && y < 2.4 && std::fabs(cross(o.u, v)) < 2.8) return false;
            }
        return std::none_of(stops.begin(), stops.end(), [&](const Stop& q) { return len(q.p - p) < 3; }) && std::none_of(ways_down.begin(), ways_down.end(), [&](V2d q) { return len(q - p) < 4; });
    };

    // the streets it may look onto, the nearest first
    struct Front {
        int edge = -1, side = 1;
        double s = 0, gap = 1e9;
        V2d o, x, out; // the sidewalk's outer edge there, to the right as one looks in, into the plot
    };
    const auto fronts_by = [&](V2d p, double most) {
        std::vector<Front> v;
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const Edge& e = net.edges[i];
            if (e.inner || e.pieces.empty() || e.tunnel || e.bridge || e.length < 8 || e.cls.rank >= 3 || e.cls.bike || e.cls.foot || e.cls.bus_lane) continue;
            if (len(spot(e, e.length / 2).p - p) > e.length / 2 + most + 20) continue;
            Front f;
            for (double s = 1; s < e.length; s += 2)
                if (const Spot q = spot(e, s); q.kind == 0 && len(q.p - p) < f.gap) f.gap = len(q.p - p), f.s = s;
            if (f.gap > most) continue;
            const Spot q = spot(e, f.s);
            f.edge = static_cast<int>(i), f.side = dot(p - q.p, right_of(q.d)) < 0 ? -1 : 1;
            f.out = right_of(q.d) * static_cast<double>(f.side), f.x = right_of(f.out), f.o = q.p + f.out * e.cls.half_at(f.side);
            f.gap -= e.cls.half_at(f.side);
            v.push_back(f);
        }
        std::stable_sort(v.begin(), v.end(), [](const Front& a, const Front& b) { return a.gap < b.gap; });
        if (v.size() > 2) v.resize(2);
        return v;
    };

    int n_roof = 0, n_shop = 0, n_sign = 0;
    std::vector<V2d> done;
    // All of it laid out on a front: its floor, its ways in, its sign. False: the ground there is not for it.
    const auto lay = [&](const Site& s, const Front& f, fuel::Layout l, double xa, double xb, double from, double least, double back, double steep, double rough) {
        const Edge& e = net.edges[static_cast<std::size_t>(f.edge)];
        const double k = fr.scale(tile_at(f.o).second);
        const auto P = [&](V2d q) { return f.o + (f.x * q.x + f.out * q.y) * (1 / k); };
        const auto L = [&](V2d p) { return V2d{dot(p - f.o, f.x), dot(p - f.o, f.out)} * k; };
        fuel::Station st;
        const int n = (std::max)(2, static_cast<int>(std::ceil((xb - xa) / 2)));
        int good = 0;
        std::vector<std::pair<V2d, double>> under;
        for (int i = 0; i <= n; ++i) {
            fuel::Strip q;
            q.x = xa + (xb - xa) * i / n;
            if (free(P({q.x, from}), s)) {
                double y = from;
                while (y - 0.25 >= least && free(P({q.x, y - 0.25}), s)) y -= 0.25;
                q.front = y;
                if (const Beside by = beside(P({q.x, y - 0.25})); by.gap < 0.1) q.street = true, q.front_z = by.z + (by.walk ? 0.26 : 0.11);
                y = from;
                while (y + 0.25 <= back && free(P({q.x, y + 0.25}), s)) y += 0.25;
                q.back = y, q.ok = q.back - q.front > 1.5;
            }
            good += q.ok;
            for (double y = q.front; q.ok && y <= q.back; y += 2) under.push_back({{q.x, y}, terrain(P({q.x, y}))});
            st.pad.push_back(q);
        }
        if (!s.roof && good * 10 < (n + 1) * 9) return false;
        if (l.roof)
            for (const double u : {-0.5, 0.0, 0.5})
                for (const double v : {-0.5, 0.0, 0.5}) {
                    const V2d q = l.c + l.d * (u * l.l) + V2d{-l.d.y, l.d.x} * (v * l.w);
                    under.push_back({q, terrain(P(q))});
                }
        double off = 0;
        st.floor = fuel::fit_floor(under, off), st.floor.z += 0.08; // (the ground's own squares are 8 m wide and bend)
        if (st.floor.slope() > steep || off > rough) return false;
        fuel::settle(st.pad, st.floor, [&](V2d q) { return terrain(P(q)); });
        // (a street nobody has drawn a roof over goes through it all the same)
        std::erase_if(l.islands, [&](const fuel::Island& o) { return off_asphalt(P(o.c + o.d * o.half())) < 0.8 || off_asphalt(P(o.c - o.d * o.half())) < 0.8; });
        if (l.roof && l.islands.empty()) return false;
        const unsigned seed = hash_of(s.m->id, 301);
        if (s.sign)
            if (const auto at = fuel::place_sign(st.pad, l, !left_hand)) l.sign = true, l.sign_c = *at;
        // the ways in
        for (const double want : fuel::gate_places(st.pad, l))
            for (const double by : {0.0, 1.5, -1.5, 3.0, -3.0, 4.5, -4.5}) {
                fuel::Gate g;
                const double mid = want + by;
                bool ok = !(l.sign && std::fabs(mid - l.sign_c.x) < fuel::kGateHalf + 0.4);
                for (const int i : {0, 1}) {
                    const double x = mid + (i ? fuel::kGateHalf : -fuel::kGateHalf);
                    const auto y = fuel::street_front(st.pad, x);
                    if (!ok || !y) {
                        ok = false;
                        break;
                    }
                    const V2d p = P({x, *y});
                    double best = 1e9, at = 0;
                    for (double q = (std::max)(0.0, f.s - std::fabs(x) - 12); q <= (std::min)(e.length, f.s + std::fabs(x) + 12); q += 0.25)
                        if (const double d = len(spot(e, q).p - p); d < best) best = d, at = q;
                    const Spot o = spot(e, at);
                    const V2d r = right_of(o.d) * static_cast<double>(f.side);
                    const double wide = e.cls.half_at(f.side) - e.cls.road_half();
                    // (this street's own sidewalk, and not where it meets another)
                    if (o.kind != 0 || at < 7 || at > e.length - 7 || std::fabs(dot(p - o.p, r) - e.cls.half_at(f.side)) > 0.8) ok = false;
                    g.in[i] = {x, *y + 0.05}, g.zi[i] = o.z + (wide > 0.05 ? 0.265 : 0.115);
                    g.kerb[i] = L(o.p + r * e.cls.road_half()), g.zk[i] = g.zi[i];
                    g.lip[i] = L(o.p + r * (e.cls.road_half() - 0.35)), g.zl[i] = o.z + 0.11;
                }
                if (!ok) continue;
                const V2d way = P({mid, (g.in[0].y + g.in[1].y + g.kerb[0].y + g.kerb[1].y) / 4});
                if (on_crossing(way) || std::any_of(stops.begin(), stops.end(), [&](const Stop& q) { return len(q.p - way) < 12; }) || std::any_of(zebras.begin(), zebras.end(), [&](const Zebra& q) { return len(q.p - way) < 8; }) ||
                    std::any_of(st.gates.begin(), st.gates.end(), [&](const fuel::Gate& o) { return std::fabs((o.in[0].x + o.in[1].x) / 2 - mid) < 2 * fuel::kGateHalf + 1; })) continue;
                st.gates.push_back(g);
                fuel_gates.push_back({way, fuel::kGateHalf + 0.3});
                break;
            }
        st.l = l, st.seed = seed, st.mid = l.roof ? l.c : V2d{(xa + xb) / 2, from}, st.z0 = st.floor.at(st.mid);
        // nobody else's from here on
        std::vector<V2d> lo, hi;
        const auto claim = [&] {
            if (lo.size() > 1) lo.insert(lo.end(), hi.rbegin(), hi.rend()), fuel_rings.push_back(lo);
            lo.clear(), hi.clear();
        };
        for (const fuel::Strip& q : st.pad) {
            if (!q.ok) claim();
            else lo.push_back(P({q.x, q.front + 0.1})), hi.push_back(P({q.x, q.back}));
        }
        claim();
        if (l.roof && std::none_of(fuel_rings.begin(), fuel_rings.end(), [&](const auto& r) { return in_ring(r, P(l.c)); })) {
            const V2d a = l.d * (l.l / 2), b = V2d{-l.d.y, l.d.x} * (l.w / 2);
            fuel_rings.push_back({P(l.c - a - b), P(l.c + a - b), P(l.c + a + b), P(l.c - a + b)});
        }
        fuel::Model m;
        fuel::draw(m, st);
        const std::string stem = "nafta_" + std::string(s.m->ring.empty() ? "n" : "w") + std::to_string(s.m->id);
        if (!fuel::write(sco_dir, stem, std::move(m))) {
            log::warn("routegen: could not write " + stem);
            return true;
        }
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        const V2d c = P(st.mid);
        fuel_things[tile_at(c)].push_back({stem, c, st.z0, heading_of(f.out)});
        done.push_back(c), n_roof += l.roof, n_shop += l.shop, n_sign += l.sign;
        return true;
    };
    const auto plot = [&](V2d mid, const fuel::Layout& l, const Front& f, double k) { // (may_build asks for its corners)
        const auto P = [&](V2d q) { return f.o + (f.x * q.x + f.out * q.y) * (1 / k); };
        std::vector<V2d> v{P(mid)};
        for (const double u : {-0.5, 0.5})
            for (const double w : {-0.5, 0.5}) v.push_back(P(l.c + l.d * (u * l.l) + V2d{-l.d.y, l.d.x} * (w * l.w)));
        return v;
    };

    // ---- the roofs that are mapped ----
    const auto on_roof = [&](const Mapped2& r) {
        const double k = fr.scale(tile_at(r.c).second);
        const Turned b = box_of(r.ring);
        if (b.w * k < 4 || b.l * k > 60 || b.l * k < 5) return false;
        const auto fronts = fronts_by(b.c, 75);
        if (fronts.empty() || !may_build(r.ring)) return false;
        Site s;
        s.m = s.roof = &r;
        const Mapped2* const ground_ = ground_of(r.c);
        if (ground_) s.within = &ground_->ring;
        s.sign = std::none_of(done.begin(), done.end(), [&](V2d q) { return len(q - b.c) * k < 45; }); // (one for all of its roofs)
        for (const double size : {1.0, 0.9, 0.8, 0.7}) { // (its box may reach over what it goes round)
            const V2d across = right_of(b.d);
            bool open = true;
            for (const double u : {-0.5, -0.25, 0.0, 0.25, 0.5})
                for (const double v : {-0.5, 0.0, 0.5}) {
                    const V2d p = b.c + b.d * (u * (b.l * size - 1.2)) + across * (v * (b.w * size - 1.0));
                    open = open && road_gap(p) > 0.5 && tile_order.count(tile_at(p)) && !built(p, s);
                }
            if (!open) continue;
            for (const Front& f : fronts) {
                const auto L = [&](V2d p) { return V2d{dot(p - f.o, f.x), dot(p - f.o, f.out)} * k; };
                const double told_high = number_in(tag(*r.t, "height"));
                const fuel::Layout l = fuel::under_roof(L(b.c), {dot(b.d, f.x), dot(b.d, f.out)}, b.l * k * size, b.w * k * size, told_high > 4.5 ? (std::min)(told_high - fuel::kFascia, 8.0) : 4.9);
                const V2d n{-l.d.y, l.d.x};
                const double hx = std::fabs(l.d.x) * l.l / 2 + std::fabs(n.x) * l.w / 2, hy = std::fabs(l.d.y) * l.l / 2 + std::fabs(n.y) * l.w / 2;
                if (lay(s, f, l, l.c.x - hx - 3, l.c.x + hx + 3, l.c.y, (std::max)(-8.0, l.c.y - hy - 22), l.c.y + hy + 3.5, 0.08, 1.3)) return true;
            }
        }
        return false;
    };
    std::vector<V2d> plain; // these keep the plain roof of plan_decor: no second one beside it
    const auto stays_plain = [&](const Mapped2& r) {
        const double k = fr.scale(tile_at(r.c).second);
        const Turned b = box_of(r.ring);
        if (!far_osm || !far_osm->ways.count(r.id) || tag(*r.t, "building") != "roof" || b.w * k <= 4 || b.l * k >= 60) return false;
        bool open = true;
        for (const int x : {-1, 1})
            for (const int y : {-1, 1}) open = open && road_gap(b.c + b.d * (x * (b.l / 2 - 0.8)) + right_of(b.d) * (y * (b.w / 2 - 0.6))) > 0.5;
        return open;
    };
    for (const auto& [id, r] : roofs)
        if (job.cancelled()) return;
        else if (on_roof(r)) of_station.insert(id); // (no house, nor the plain roof of plan_decor)
        else if (stays_plain(r)) plain.push_back(r.c);

    // ---- the others: where there is room ----
    const auto find_room = [&](const Mapped2& m, const std::vector<V2d>* within) {
        const double k = fr.scale(tile_at(m.c).second);
        Site s;
        s.m = &m, s.within = within;
        // is there a building for it?
        bool housed = false;
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = area_grid.find(cell(m.c + V2d{a * 40.0, b * 40.0}, 100)); it != area_grid.end())
                    for (const int i : it->second) {
                        const Area& q = areas[static_cast<std::size_t>(i)];
                        if (q.kind != 0 || !q.tags || tag(*q.tags, "building") == "roof" || tag(*q.tags, "building") == "carport") continue;
                        const V2d c = (q.lo + q.hi) * 0.5;
                        housed = housed || (within ? in_ring(*within, c) : in_area(q, m.c) || (len(c - m.c) * k < 30 && (tag(*q.tags, "shop") == "convenience" || tag(*q.tags, "amenity") == "fuel")));
                    }
        const unsigned seed = hash_of(m.id, 302);
        fuel::Ask ask;
        ask.shop = opt.buildings && !housed, ask.most = within ? (std::clamp)(static_cast<int>(area_size(*within) * k * k / 260), 2, 6) : 2 + static_cast<int>(seed % 3), ask.reach = within ? 60 : 26;
        const auto fronts = fronts_by(m.c, within ? 70 : 45);
        std::vector<fuel::Grid> grids;
        for (const Front& f : fronts) {
            fuel::Grid g;
            g.x0 = -44.25, g.y0 = 0.75, g.nx = 60, g.ny = within ? 30 : 24;
            for (int j = 0; j < g.ny; ++j)
                for (int i = 0; i < g.nx; ++i) g.open.push_back(free(f.o + (f.x * (g.x0 + i * g.step) + f.out * (g.y0 + j * g.step)) * (1 / k), s));
            g.seal();
            ask.want = V2d{dot(m.c - f.o, f.x), dot(m.c - f.o, f.out)} * k;
            int tried = 0;
            for (const fuel::Found& o : fuel::search(g, ask)) {
                if (++tried > 12) break;
                const fuel::Layout l = fuel::arrange(o);
                if (!may_build(plot({o.x, o.y}, l, f, k))) continue;
                if (lay(s, f, l, o.x - o.form.wide / 2 + 0.1, o.x + o.form.wide / 2 - 0.1, o.y + o.form.back / 2, (std::max)(-6.0, o.y - 24), o.y + o.form.back, 0.05, 0.7)) return true;
            }
            grids.push_back(std::move(g));
        }
        for (std::size_t i = 0; i < grids.size(); ++i) { // no room: its sign at least
            const Front& f = fronts[i];
            const auto at = fuel::sign_room(grids[i], V2d{dot(m.c - f.o, f.x), dot(m.c - f.o, f.out)} * k, 25);
            if (!at) continue;
            const V2d p = f.o + (f.x * at->x + f.out * at->y) * (1 / k);
            if (!may_build({p})) continue;
            fuel::Station st;
            st.l.sign = true, st.l.sign_c = *at, st.floor.z = terrain(p), st.seed = hash_of(m.id, 301), st.mid = *at, st.z0 = st.floor.z;
            fuel::Model o;
            fuel::draw(o, st);
            const std::string stem = "nafta_" + std::string(m.ring.empty() ? "n" : "w") + std::to_string(m.id);
            if (!fuel::write(sco_dir, stem, std::move(o))) return false;
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            const V2d u = f.x * (0.6 / k), w = f.out * (1.4 / k);
            fuel_rings.push_back({p - u - w, p + u - w, p + u + w, p - u + w});
            fuel_things[tile_at(p)].push_back({stem, p, st.z0, heading_of(f.out)});
            done.push_back(p), ++n_sign;
            return true;
        }
        return false;
    };
    const auto there = [&](const Mapped2& m, double metres) {
        const double k = fr.scale(tile_at(m.c).second);
        for (const auto* of : {&done, &plain})
            if (fuel::any_by(*of, m.c, metres / k) || (!m.ring.empty() && std::any_of(of->begin(), of->end(), [&](V2d q) { return in_ring(m.ring, q); }))) return true;
        return false;
    };
    int n_none = 0;
    for (const auto& [id, g] : grounds)
        if (job.cancelled()) return;
        else if (!there(g, 12)) n_none += !find_room(g, area_size(g.ring) > 90 ? &g.ring : nullptr);
    for (const auto* of : {&shops, &dots})
        for (const auto& [id, q] : *of) {
            if (job.cancelled()) return;
            const Mapped2* const on = ground_of(q.c); // (the same one twice)
            if (there(q, 30) || (on && there(*on, 12))) continue;
            n_none += !find_room(q, nullptr);
        }
    log::info("routegen: filling stations: " + std::to_string(done.size()) + " (" + std::to_string(n_roof) + " with their roof, " + std::to_string(n_shop) + " with a shop of ours, " + std::to_string(n_sign) + " signs), no room for " + std::to_string(n_none) +
              "; " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
}

// Their ground is a building's to everybody who looks for room: no house, tree, lamp, fence nor path on it. Called before the first
// tile is made, when nobody else is reading the areas (the map's picture is drawn off them meanwhile).
void Gen::claim_fuel() {
    std::int64_t id = (std::numeric_limits<std::int64_t>::min)() / 2;
    for (auto& r : fuel_rings) {
        if (r.size() < 3) continue;
        Area a;
        a.p = std::move(r), a.kind = 0, a.tags = &kFuelSite, a.id = id++;
        a.lo = a.hi = a.p[0];
        for (const V2d p : a.p) a.lo = {(std::min)(a.lo.x, p.x), (std::min)(a.lo.y, p.y)}, a.hi = {(std::max)(a.hi.x, p.x), (std::max)(a.hi.y, p.y)};
        of_station.insert(a.id); // (plan_houses builds nothing there)
        const auto c0 = cell(a.lo, 100), c1 = cell(a.hi, 100);
        for (int x = c0.first; x <= c1.first; ++x)
            for (int y = c0.second; y <= c1.second; ++y) area_grid[{x, y}].push_back(static_cast<int>(areas.size()));
        areas.push_back(std::move(a));
    }
    fuel_rings.clear();
}

bool Gen::at_fuel_gate(V2d p, double more) const {
    return std::any_of(fuel_gates.begin(), fuel_gates.end(), [&](const auto& g) { return len(g.first - p) < g.second + more; });
}

void Gen::add_fuel(map::MapTileData& t) {
    if (const auto it = fuel_things.find({t.grid_x, t.grid_y}); it != fuel_things.end())
        for (const auto& g : it->second) put(t, sco_dir / (g.stem + ".sco"), g.p, g.z, g.heading, {}, 0, true);
}
