// Part of route_map_gen.cpp: what stands along a railway: its switches (the long sleepers, the blades, the frog and their
// machine), the wire over it on its masts, or a telegraph line, signals, and the crosses and barriers where a street
// crosses it. All of a 64 m cell in one object of its own. Its signals are only to look at.

void Gen::plan_rail_things() {
    rail_things.clear();
    if (surface().empty()) return;
    using namespace decor;
    const auto V = [](V2d p, double z) { return decor::V3{p.x, p.y, z}; };
    // --- where the tracks are, every 2 m
    struct At {
        V2d p;
        int t;
    };
    std::map<std::pair<int, int>, std::vector<At>> near_;
    for (std::size_t i = 0; i < open_tracks; ++i)
        for (double s = 0; s <= tracks[i].e.length; s += 2) {
            const V2d p = spot(tracks[i].e, s).p;
            near_[cell(p, 8)].push_back({p, static_cast<int>(i)});
        }
    const auto track_gap = [&](V2d p, int but = -1) { // to the middle of the nearest one, up to 8 m
        double d = 8;
        const auto c = cell(p, 8);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = near_.find({c.first + a, c.second + b}); it != near_.end())
                    for (const auto& q : it->second)
                        if (q.t != but) d = (std::min)(d, len(q.p - p));
        return d;
    };
    // --- the meshes
    struct Cell {
        o3d::WritableMesh m;
        double z = 0;
    };
    std::map<std::pair<TileKey, std::pair<int, int>>, Cell> cells;
    const auto mid = [&](TileKey t, std::pair<int, int> c) {
        const V2d o = fr.tile_origin(t.first, t.second);
        return V2d{o.x + (c.first + 0.5) * 64.0, o.y + (c.second + 0.5) * 64.0};
    };
    // draw(mesh, to: a point of the plane at a height as that mesh has it)
    const auto draw = [&](V2d p, double z, auto&& what) {
        TileKey t;
        fr.tile_of(p, t.first, t.second);
        if (!tile_order.count(t)) return;
        const V2d o = fr.tile_origin(t.first, t.second);
        const std::pair<int, int> q{static_cast<int>((p.x - o.x) / 64.0), static_cast<int>((p.y - o.y) / 64.0)};
        auto& c = cells[{t, q}];
        if (c.m.materials.empty()) begin(c.m), c.z = z;
        const V2d m = mid(t, q);
        const double k = fr.scale(t.second), z0 = c.z;
        what(c.m, [=](V2d a, double za) { return decor::V3{(a.x - m.x) * k, (a.y - m.y) * k, za - z0}; });
    };
    int n_switch = 0, n_mast = 0, n_pole = 0, n_signal = 0, n_cross = 0;
    double wired = 0;

    // --- signals: a mast beside the track, its head towards the train that comes
    std::vector<V2d> lit;
    const auto signal = [&](V2d on, V2d dir, double z, bool go) {
        for (const double side : {left_hand ? -2.5 : 2.5, left_hand ? 2.5 : -2.5}) {
            const V2d p = on + right_of(dir) * side;
            if (track_gap(p) < 1.9 || road_gap(p) < 0.6) continue;
            if (std::any_of(lit.begin(), lit.end(), [&](V2d q) { return len(q - p) < 40; })) return;
            lit.push_back(p), ++n_signal;
            draw(p, z, [&](o3d::WritableMesh& m, auto&& to) {
                block(m, to(p, z - 0.6), dir, 0.25, 0.25, to(p, z + 0.1).z, kConcrete);
                bar(m, to(p, z), to(p, z + 4.9), 0.14, kSteel);
                block(m, to(p, z + 3.7), dir, 0.12, 0.27, to(p, z + 5.0).z, kBlack);
                const Paint on_[3] = {go ? kGreen : kDark, kDark, go ? kDark : kRed};
                for (int i = 0; i < 3; ++i) {
                    const V2d f = p - dir * 0.13, r = right_of(dir);
                    const double y = z + 4.72 - i * 0.38;
                    quad(m, to(f - r * 0.1, y - 0.1), to(f + r * 0.1, y - 0.1), to(f + r * 0.1, y + 0.1), to(f - r * 0.1, y + 0.1), on_[i]);
                    bar(m, to(f - dir * 0.02, y + 0.14), to(f - dir * 0.24, y + 0.14), 0.05, kBlack); // (its hood)
                }
                bar(m, to(p + dir * 0.2 - right_of(dir) * 0.18, z), to(p + dir * 0.2 - right_of(dir) * 0.18, z + 3.7), 0.04, kSteel); // (the ladder)
                bar(m, to(p + dir * 0.2 + right_of(dir) * 0.18, z), to(p + dir * 0.2 + right_of(dir) * 0.18, z + 3.7), 0.04, kSteel);
                for (double h = 0.4; h < 3.6; h += 0.4) bar(m, to(p + dir * 0.2 - right_of(dir) * 0.18, z + h), to(p + dir * 0.2 + right_of(dir) * 0.18, z + h), 0.03, kSteel);
            });
            return;
        }
    };

    // --- switches: where three tracks meet in a point of the map
    std::map<std::int64_t, std::set<std::int64_t>> next_to;
    for (const auto& [id, w] : osm.ways) {
        const auto& r = tag(w.tags, "railway");
        if (r != "rail" && r != "light_rail" && r != "tram" && r != "narrow_gauge") continue;
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
            if (w.nodes[i] != w.nodes[i + 1]) next_to[w.nodes[i]].insert(w.nodes[i + 1]), next_to[w.nodes[i + 1]].insert(w.nodes[i]);
    }
    struct Leg {
        int t;
        double s, way; // from there on, +1 or -1 along it
    };
    for (const auto& [n, v] : next_to) {
        if (v.size() < 3 || !osm.nodes.count(n)) continue;
        const auto& on = osm.nodes.at(n);
        const V2d p = fr.to_plane(on.lat, on.lon);
        if (!tile_near(p, nullptr, 1)) continue;
        std::set<int> by;
        const auto c = cell(p, 8);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = near_.find({c.first + a, c.second + b}); it != near_.end())
                    for (const auto& q : it->second)
                        if (len(q.p - p) < 2.5) by.insert(q.t);
        std::vector<Leg> legs;
        for (const int t : by) {
            const auto& e = tracks[static_cast<std::size_t>(t)].e;
            double best = 1e9, at = 0;
            for (double s = 0; s <= e.length; s += 0.5)
                if (const double d = len(spot(e, s).p - p); d < best) best = d, at = s;
            if (at + 25 < e.length) legs.push_back({t, at, 1});
            if (at > 25) legs.push_back({t, at, -1});
        }
        const auto go = [&](const Leg& l, double d) {
            Spot q = spot(tracks[static_cast<std::size_t>(l.t)].e, l.s + l.way * d);
            if (l.way < 0) q.d = q.d * -1.0;
            return q;
        };
        // the two that part from each other slowly
        double most = std::cos(0.35);
        const Leg *la = nullptr, *lb = nullptr, *stem = nullptr;
        for (std::size_t i = 0; i < legs.size(); ++i)
            for (std::size_t j = i + 1; j < legs.size(); ++j) {
                const V2d a = go(legs[i], 20).p, b = go(legs[j], 20).p;
                if (len(a - b) < 0.35 && len(go(legs[i], 25).p - go(legs[j], 25).p) < 0.5) continue; // (the same one, laid twice)
                if (const double q = dot(norm(a - p), norm(b - p)); q > most) most = q, la = &legs[i], lb = &legs[j];
            }
        if (!la) continue;
        for (const auto& l : legs)
            if (&l != la && &l != lb && dot(norm(go(l, 15).p - p), norm(go(*la, 15).p - p)) < -0.8) stem = &l;
        const bool street = tag(tracks[static_cast<std::size_t>(la->t)].e.tags, "railway") == "tram";
        const Spot s0 = go(*la, 0.1);
        ++n_switch;
        if (static const bool tell = std::getenv("GEN_TELL_RAILS") != nullptr; tell) {
            TileKey k;
            fr.tile_of(p, k.first, k.second);
            const V2d o = (p - fr.tile_origin(k.first, k.second)) * fr.scale(k.second);
            log::info("switch " + std::to_string(k.first) + " " + std::to_string(k.second) + " at " + std::to_string(o.x) + " " + std::to_string(o.y) + (stem ? "" : " (no stem)"));
        }
        draw(p, s0.z, [&](o3d::WritableMesh& m, auto&& to) {
            const double top = street ? 0.06 : 0.155;
            double frog = -1;
            for (double d = 0; d <= 24; d += street ? 0.5 : 0.62) {
                const Spot a = go(*la, d), b = go(*lb, d);
                const double apart = len(a.p - b.p);
                if (frog < 0 && apart > 1.505) frog = d;
                if (apart > 2.7) break;
                if (street) continue;
                const V2d o = (a.p + b.p) * 0.5, r = right_of(norm(a.d + b.d));
                const double z = (std::max)(a.z, b.z), hw = 1.3 + apart * 0.5;
                block(m, to(o, z - 0.06), r, hw, 0.13, to(o, z + 0.045).z, kWood);
            }
            const V2d d0 = s0.d, r0 = right_of(d0);
            // the blades, one against its rail and one drawn back, and the rods between them
            for (const double side : {-1.0, 1.0})
                for (int i = 0; i < 6; ++i) {
                    const Spot a = go(*la, 0.6 + i), b = go(*la, 1.6 + i);
                    const double off = side * (side > 0 ? 0.70 : 0.62 + 0.012 * i);
                    bar(m, to(a.p + right_of(a.d) * off, a.z + top - 0.04), to(b.p + right_of(b.d) * off, b.z + top - 0.04), 0.05, kSteel);
                }
            for (const double d : {0.9, 1.5}) {
                const Spot a = go(*la, d);
                bar(m, to(a.p - right_of(a.d) * 0.66, a.z + 0.06), to(a.p + right_of(a.d) * 1.6, a.z + 0.06), 0.05, kDark);
            }
            if (frog > 0) {
                const Spot a = go(*la, frog), b = go(*lb, frog);
                const double hand = dot(b.p - a.p, right_of(a.d)) > 0 ? 1 : -1; // (the way the other one goes)
                const V2d f = (a.p + b.p) * 0.5, dir = norm(a.d + b.d);
                bar(m, to(f - dir * 0.9, a.z + top - 0.06), to(f + dir * 2.4, a.z + top - 0.06), 0.13, kSteel);
                for (const double w : {-1.0, 1.0}) bar(m, to(f - dir * 1.1 + right_of(dir) * (0.05 * w), a.z + top - 0.05), to(f + dir * 0.9 + right_of(dir) * (0.19 * w), a.z + top - 0.05), 0.06, kSteel); // (the wings)
                for (const Leg* l : {la, lb}) { // the check rail beside the outer rail
                    const double out = l == la ? -hand : hand;
                    const Spot x = go(*l, (std::max)(0.5, frog - 2)), y = go(*l, frog + 2);
                    bar(m, to(x.p + right_of(x.d) * (out * 0.67), x.z + top - 0.03), to(y.p + right_of(y.d) * (out * 0.67), y.z + top - 0.03), 0.05, kSteel);
                }
            }
            const Spot q = go(*la, 1.2);
            for (const double side : {1.0, -1.0})
                if (const V2d x = q.p + right_of(q.d) * (1.95 * side); !street && track_gap(x) > 1.6) { // its machine, and its lantern
                    block(m, to(x, q.z - 0.15), q.d, 0.55, 0.22, to(x, q.z + 0.3).z, kDark);
                    const V2d y = x + q.d * 0.9;
                    bar(m, to(y, q.z - 0.2), to(y, q.z + 0.75), 0.05, kSteel);
                    block(m, to(y, q.z + 0.75), q.d, 0.13, 0.13, to(y, q.z + 1.05).z, kWhite);
                    quad(m, to(y - q.d * 0.14 - r0 * 0.09, q.z + 0.82), to(y - q.d * 0.14 + r0 * 0.09, q.z + 0.82), to(y - q.d * 0.14 + r0 * 0.09, q.z + 0.98), to(y - q.d * 0.14 - r0 * 0.09, q.z + 0.98), kYellow);
                    break;
                }
        });
        if (stem && !street)
            if (const auto& e = tracks[static_cast<std::size_t>(stem->t)].e; (stem->way > 0 ? e.length - stem->s : stem->s) > 32) {
                const Spot q = go(*stem, 30);
                signal(q.p, q.d * -1.0, q.z, true);
            }
    }
    // the way out of each station
    for (const auto& s : rail_stops)
        if (!s.deep && track_gap(s.at.p + s.at.d * 14.0) < 1) signal(s.at.p + s.at.d * 14.0, s.at.d, s.at.z, n_signal % 2 == 0);

    // --- the wire, or a telegraph line
    for (std::size_t ti = 0; ti < open_tracks; ++ti) {
        const auto& tr = tracks[ti];
        const auto& e = tr.e;
        const auto &rw = tag(e.tags, "railway"), &el = tag(e.tags, "electrified");
        const bool wire = rw != "tram" && el.find("contact_line") != std::string::npos; // (a tramway's: route_map_gen_wires.inc.cpp)
        const auto kind = [&](double s) {
            std::size_t k = 0;
            while (k + 1 < e.pieces.size() && e.pieces[k + 1].s0 <= s) ++k;
            return tr.in_road[k];
        };
        if (!wire) {
            if (rw != "rail" && rw != "narrow_gauge") continue;
            bool had = false;
            V2d was{};
            double zw = 0;
            for (double s = 12; s < e.length; s += 55) {
                const Spot q = spot(e, s);
                const V2d p = q.p + right_of(q.d) * 4.4;
                if (kind(s) != 0 || track_gap(p) < 3.9 || road_gap(p) < 1.0) {
                    had = false;
                    continue;
                }
                const V2d r = right_of(q.d);
                const double z = q.z - 0.5;
                draw(p, z, [&](o3d::WritableMesh& m, auto&& to) {
                    decor::round(m, to(p, z - 0.6), 0.13, 0.09, to(p, z + 6.6).z, 6, kWood);
                    bar(m, to(p - r * 0.8, z + 6.1), to(p + r * 0.8, z + 6.1), 0.1, kWood);
                    for (const double w : {-0.7, 0.7}) {
                        bar(m, to(p + r * w, z + 6.1), to(p + r * w, z + 6.32), 0.07, kWhite);
                        if (!had) continue;
                        const V2d a = was + r * w, b = p + r * w;
                        decor::V3 l = to(a, zw + 6.32);
                        for (int i = 1; i <= 4; ++i) {
                            const double t = i / 4.0;
                            const decor::V3 n = to(a + (b - a) * t, zw + (z - zw) * t + 6.32 - 2.4 * t * (1 - t));
                            bar(m, l, n, 0.025, kBlack);
                            l = n;
                        }
                    }
                });
                had = true, was = p, zw = z, ++n_pole;
            }
            continue;
        }
        const int spans = (std::max)(1, static_cast<int>(std::lround(e.length / (rw == "tram" ? 32.0 : 48.0))));
        const double step = e.length / spans;
        for (int i = 0; i <= spans; ++i) {
            const double s = (std::min)(i * step, e.length - 0.01);
            // its mast: beside the track, off the streets and off the next track; a few metres on if there is no room here
            for (const double move : {0.0, 4.0, -4.0, 8.0, -8.0}) {
                if (s + move < 0 || s + move > e.length) continue;
                const Spot q = spot(e, s + move);
                double at = 0;
                const bool up = kind(s + move) == 2; // (on a deck: there is nothing to stand on past its edge)
                for (const double side : {2.9, -2.9, 3.6, -3.6, 5.0, -5.0})
                    if (const V2d p = q.p + right_of(q.d) * side; !(up && std::fabs(side) > 3) && track_gap(p, static_cast<int>(ti)) > 2.4 && road_gap(p) > 0.5) {
                        at = side;
                        break;
                    }
                if (at == 0) continue;
                ++n_mast;
                const V2d r = right_of(q.d), p = q.p + r * at, in = r * (at > 0 ? -1.0 : 1.0);
                const double z = q.z, reach = std::fabs(at), low = kind(s + move) == 0 ? 1.0 : 0.3;
                draw(p, z, [&](o3d::WritableMesh& m, auto&& to) {
                    block(m, to(p, z - low), q.d, 0.3, 0.3, to(p, z + 0.02).z, kConcrete);
                    for (const double a : {-0.12, 0.12}) bar(m, to(p + q.d * a, z), to(p + q.d * a, z + 7.3), 0.07, kSteel);
                    for (double h = 0.4; h < 7.0; h += 0.8) bar(m, to(p - q.d * 0.12, z + h), to(p + q.d * 0.12, z + h + 0.4), 0.035, kSteel);
                    bar(m, to(p, z + 6.85), to(p + in * reach, z + 6.85), 0.06, kSteel);       // the arm
                    bar(m, to(p, z + 5.75), to(p + in * (reach - 0.2), z + 6.8), 0.05, kSteel); // its strut
                    bar(m, to(p + in * 0.25, z + 5.95), to(p + in * (reach + 0.3), z + 5.68), 0.035, kSteel);
                    bar(m, to(p + in * 0.1, z + 6.85), to(p + in * 0.45, z + 6.85), 0.14, kBrick); // the insulators
                    bar(m, to(p + in * 0.1, z + 5.85), to(p + in * 0.4, z + 6.02), 0.14, kBrick);
                });
                break;
            }
            if (i == spans) break;
            const int parts = (std::max)(2, static_cast<int>(std::lround(step / 10)));
            for (int k = 0; k < parts; ++k) {
                const double a = i * step + step * k / parts, b = (std::min)(i * step + step * (k + 1) / parts, e.length - 0.01);
                const Spot qa = spot(e, a), qb = spot(e, b);
                const auto hang = [&](double t) { return 5.72 + 1.1 * (1 - 4 * t * (1 - t)) + 0.03; };
                draw(qa.p, qa.z, [&](o3d::WritableMesh& m, auto&& to) {
                    bar(m, to(qa.p, qa.z + 5.6), to(qb.p, qb.z + 5.6), 0.03, kBlack);
                    bar(m, to(qa.p, qa.z + hang(static_cast<double>(k) / parts)), to(qb.p, qb.z + hang(static_cast<double>(k + 1) / parts)), 0.03, kBlack);
                    if (k) bar(m, to(qa.p, qa.z + 5.6), to(qa.p, qa.z + hang(static_cast<double>(k) / parts)), 0.018, kBlack);
                });
            }
        }
        wired += e.length;
    }

    // --- a street over a railway: a cross and a raised barrier on either side of it, on the driver's side
    std::vector<V2d> crossed_;
    for (const auto& tr : surface()) {
        if (tag(tr.e.tags, "railway") == "tram" || opt.decor > 0) continue; // (add_steps has all there is at one)
        for (std::size_t i = 0; i < tr.e.pieces.size();) {
            if (tr.in_road[i] != 1) {
                ++i;
                continue;
            }
            const double s0 = tr.e.pieces[i].s0;
            while (i < tr.e.pieces.size() && tr.in_road[i] == 1) ++i;
            const double s1 = tr.e.pieces[i - 1].s0 + tr.e.pieces[i - 1].length;
            if (s1 - s0 > 45) continue;
            const V2d p = spot(tr.e, (s0 + s1) / 2).p;
            const Rs* road = nullptr;
            double least = 14;
            const auto c = cell(p);
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                        for (const int k : it->second)
                            if (const auto& r = rs[static_cast<std::size_t>(k)]; r.edge >= 0 && len(r.p - p) < least) least = len(r.p - p), road = &r;
            if (!road || len(road->d) < 0.5) continue;
            for (const double w : {-1.0, 1.0}) {
                const V2d out = road->d * w; // away from the tracks; one comes the other way
                double k = 0;
                while (k < 16 && track_gap(road->p + out * k) < 3.4) k += 0.5;
                if (k >= 16) continue;
                const V2d on = road->p + out * k, r = right_of(out * -1.0) * (left_hand ? -1.0 : 1.0), q = on + r * (road->half + 0.6);
                if (road_gap(q) < 0.2 || track_gap(q) < 2.2 || std::any_of(crossed_.begin(), crossed_.end(), [&](V2d o) { return len(o - q) < 7; })) continue;
                crossed_.push_back(q), ++n_cross;
                const double z = road->z;
                draw(q, z, [&](o3d::WritableMesh& m, auto&& to) {
                    const V2d f = q + out * 0.08; // (its face, to the one who comes)
                    bar(m, to(q, z - 0.5), to(q, z + 3.0), 0.09, kSteel);
                    for (const double h : {-1.0, 1.0}) {
                        const auto x = [&](double t) { return to(f + r * (0.55 * t * h), z + 2.65 + 0.42 * t); };
                        bar(m, x(-1), x(-0.55), 0.13, kRed), bar(m, x(-0.55), x(0.55), 0.13, kWhite), bar(m, x(0.55), x(1), 0.13, kRed);
                    }
                    block(m, to(f, z + 1.75), out, 0.07, 0.3, to(f, z + 2.05).z, kBlack);
                    for (const double h : {-0.16, 0.16}) block(m, to(f + out * 0.08 + r * h, z + 1.82), out, 0.02, 0.09, to(f, z + 1.98).z, kRed);
                    const V2d b = q - out * 0.9; // the barrier, up
                    block(m, to(b, z - 0.4), out, 0.22, 0.22, to(b, z + 1.1).z, kYellow);
                    const auto x = [&](double t) { return to(b + out * 0.26 - r * (t * 0.35), z + 0.9 + t); };
                    const double long_ = (std::clamp)(road->half * 0.95, 2.5, 5.5);
                    for (int j = 0; j < 8; ++j) bar(m, x(long_ * j / 8), x(long_ * (j + 1) / 8), 0.09, j % 2 ? kWhite : kRed);
                });
            }
        }
    }

    for (auto& [k, c] : cells) {
        const auto& [t, q] = k;
        const std::string stem = "via_" + std::to_string(t.first) + "_" + std::to_string(t.second) + "_" + std::to_string(q.first) + "_" + std::to_string(q.second);
        if (c.m.triangles.empty() || !write(sco_dir, stem, std::move(c.m), true)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        rail_things[t].push_back({stem, mid(t, q), c.z});
    }
    log::info("routegen: along the rails: " + std::to_string(n_switch) + " switches, " + std::to_string(n_mast) + " masts for " + std::to_string(static_cast<int>(wired)) + " m of wire, " +
              std::to_string(n_pole) + " telegraph poles, " + std::to_string(n_signal) + " signals, " + std::to_string(n_cross) + " crossing signs, in " + std::to_string(cells.size()) + " objects");
}

void Gen::add_rail_things(map::MapTileData& t) {
    if (const auto it = rail_things.find(TileKey{t.grid_x, t.grid_y}); it != rail_things.end())
        for (const auto& o : it->second) put(t, sco_dir / (o.stem + ".sco"), o.p, o.z, 0, {}, 0, true);
}
