// Part of route_map_gen.cpp: railways under the ground. Their tracks lie in a tunnel of their own, as deep as the map's
// layer says and never steeper than a train climbs, up to where they come out; their stations have platforms, a hall over
// them and moving stairs up to the ways in from the street, which go through a hole in the ground.

namespace {
using metro::Mesher, metro::kHigh, metro::kWall, metro::kEdge, metro::kPlatform;
constexpr double kMetroLong = 90.0;   // a platform
constexpr double kHallUp = 5.05;      // the hall's floor over the rails' foot, and how high it is
constexpr double kHallHigh = 2.9, kWayHigh = 2.6, kWayHalf = 1.45;
constexpr double kStairs = metro::kRise / metro::kStep; // their slope
constexpr double kSidePlatform = 3.8, kMouthLong = 4.6;
bool under_ground(const Tags& t) {
    const auto &u = tag(t, "tunnel"), &r = tag(t, "railway");
    return !u.empty() && u != "no" && u != "building_passage" && r != "tram" && !r.empty();
}
double depth_of(int layer) { return 10.5 + ((std::clamp)(-layer, 1, 6) - 1) * 5.6; }
bool says_metro(const Tags& t) {
    return tag(t, "subway") == "yes" || tag(t, "monorail") == "yes" || tag(t, "light_rail") == "yes" || tag(t, "station") == "subway" || tag(t, "station") == "monorail" || tag(t, "station") == "light_rail";
}
} // namespace

// The tunnels as lines of their own (the lines' are rail_chains'). Without the option nothing of a metro is laid.
std::vector<Edge> Gen::metro_paths() {
    if (!opt.metro) return {};
    std::vector<const OWay*> v;
    OsmData d;
    for (const auto& [id, w] : osm.ways) {
        if (!under_ground(w.tags) || tag(w.tags, "service") == "yard" || w.nodes.size() < 2) continue;
        auto& o = d.ways[id];
        o = w;
        std::erase_if(o.tags, [](const auto& t) { return t.first == "tunnel" || t.first == "layer" || t.first == "bridge" || t.first == "service"; });
        for (auto& [k, x] : o.tags)
            if (k == "railway" && x != "monorail") x = x == "subway" ? "subway" : "rail";
        for (const auto n : w.nodes)
            if (const auto i = osm.nodes.find(n); i != osm.nodes.end()) d.nodes.emplace(n, i->second);
    }
    if (d.ways.empty()) return {};
    return rail_paths(d, fr, [&](V2d p) { return tile_near(p, nullptr, 60); }, own_rails);
}

// How the deep edges of n lie: their stations, their heights. deep: by edge.
void Gen::sink_metro(Network& n, const std::vector<char>& deep, std::size_t own) {
    metro_halls.clear(), metro_stops.clear(), metro_at.clear(), metro_pts.clear();
    std::map<EditSeg, int> layer;
    for (const auto& [id, w] : osm.ways)
        if (under_ground(w.tags))
            for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
                const int l = std::atoi(tag(w.tags, "layer").c_str());
                layer.emplace(edit_seg(w.nodes[i], w.nodes[i + 1]), l < 0 ? l : -1);
            }
    struct Node {
        V2d p, d;
        double s, z, own; // own: as high as it may lie by itself
        int edge, layer;
        bool hall = false;
    };
    std::vector<Node> v;
    std::map<std::size_t, std::pair<std::size_t, std::size_t>> of; // edge -> its nodes
    for (std::size_t e = 0; e < n.edges.size(); ++e) {
        const auto& E = n.edges[e];
        if (!deep[e] || E.pieces.empty()) continue;
        std::vector<std::pair<double, int>> ls; // up to where, its layer
        double run = 0;
        for (std::size_t i = 0; i + 1 < E.osm.size(); ++i) {
            const auto a = osm.nodes.find(E.osm[i]), b = osm.nodes.find(E.osm[i + 1]);
            if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
            run += len(fr.to_plane(b->second.lat, b->second.lon) - fr.to_plane(a->second.lat, a->second.lon));
            const auto l = layer.find(edit_seg(E.osm[i], E.osm[i + 1]));
            ls.push_back({run, l == layer.end() ? -1 : l->second});
        }
        const int k = (std::max)(2, static_cast<int>(std::ceil(E.length / 5)));
        const std::size_t first = v.size();
        std::size_t at = 0;
        for (int i = 0; i <= k; ++i) {
            const double s = E.length * i / k;
            while (at + 1 < ls.size() && ls[at].first / (std::max)(run, 1.0) * E.length < s) ++at;
            const Spot q = spot(E, s);
            const int l = ls.empty() ? -1 : ls[at].second;
            v.push_back({q.p, q.d, s, 0, 0, static_cast<int>(e), l});
        }
        of[e] = {first, v.size()};
    }
    if (v.empty()) return;
    for (auto& q : v) {
        double g = natural(q.p);
        for (const double x : {-9.0, 9.0}) g = (std::min)(g, natural(q.p + right_of(q.d) * x));
        q.own = g - depth_of(q.layer);
    }
    std::map<std::pair<int, int>, std::vector<int>> grid;
    for (std::size_t i = 0; i < v.size(); ++i) grid[cell(v[i].p)].push_back(static_cast<int>(i));
    const auto around = [&](V2d p, const auto& f) {
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = grid.find({c.first + a, c.second + b}); it != grid.end())
                    for (const int i : it->second) f(i);
    };
    // ---- the stations: a stop drawn on a track, else a station's own point beside it
    struct Halt {
        std::size_t edge;
        double s;
        std::string name;
        bool drawn;
    };
    std::vector<Halt> halts;
    std::vector<std::pair<V2d, std::string>> names;
    std::vector<std::int64_t> ids;
    for (const auto& [id, o] : osm.nodes)
        if (!o.tags.empty()) ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    const auto name_of = [](const Tags& t) {
        for (const char* k : {"name:es", "name", "name:en"})
            if (const auto& s = tag(t, k); !s.empty()) return s;
        return std::string();
    };
    for (const bool drawn : {true, false})
        for (const auto id : ids) {
            const auto& o = osm.nodes.at(id);
            const auto &r = tag(o.tags, "railway"), &pt = tag(o.tags, "public_transport");
            const bool stop = r == "stop" || pt == "stop_position", station = r == "station" || r == "halt" || pt == "station";
            if (drawn ? !stop : !station) continue;
            const V2d p = fr.to_plane(o.lat, o.lon);
            if (station) names.push_back({p, name_of(o.tags)});
            if (station && !says_metro(o.tags)) continue;
            std::map<int, std::pair<double, double>> best; // edge -> how far, where
            around(p, [&](int i) {
                const double d = len(v[static_cast<std::size_t>(i)].p - p);
                auto& b = best.try_emplace(v[static_cast<std::size_t>(i)].edge, 1e9, 0.0).first->second;
                if (d < b.first) b = {d, v[static_cast<std::size_t>(i)].s};
            });
            for (const auto& [e, b] : best) {
                if (b.first > (drawn ? 4.0 : 22.0)) continue;
                const auto same = [&](const Halt& h) { return h.edge == static_cast<std::size_t>(e) && std::fabs(h.s - b.second) < (drawn ? 150 : 350); };
                if (std::none_of(halts.begin(), halts.end(), same)) halts.push_back({static_cast<std::size_t>(e), b.second, name_of(o.tags), drawn});
            }
        }
    // where another track runs into this one no platform can be
    std::map<std::size_t, std::vector<double>> joints;
    for (const auto& [e, r] : of)
        for (const std::size_t end : {r.first, r.second - 1})
            around(v[end].p, [&](int i) {
                const auto& q = v[static_cast<std::size_t>(i)];
                if (q.edge != static_cast<int>(e) && len(q.p - v[end].p) < 3.0) joints[static_cast<std::size_t>(q.edge)].push_back(q.s);
            });
    const auto room = [&](std::size_t e, double s, double& a, double& b) { // the stretch round s that is free, no longer than a platform
        const double L = n.edges[e].length;
        double lo = 3, hi = L - 3;
        if (const auto j = joints.find(e); j != joints.end())
            for (const double q : j->second) q < s ? lo = (std::max)(lo, q + 14) : hi = (std::min)(hi, q - 14);
        if (hi - lo < 46) return false;
        a = s - kMetroLong / 2, b = s + kMetroLong / 2;
        if (a < lo) b += lo - a, a = lo;
        if (b > hi) a = (std::max)(lo, a - (b - hi)), b = hi;
        return b - a >= 46 && s > a - 30 && s < b + 30;
    };
    const auto on = [&](std::size_t e, V2d p, V2d d) { // where track e passes the line across d at p; < 0: nowhere near
        double best = 3.0, s = -1;
        for (std::size_t i = of.at(e).first; i < of.at(e).second; ++i)
            if (len(v[i].p - p) < 17)
                if (const double x = std::fabs(dot(v[i].p - p, d)); x < best) best = x, s = v[i].s;
        for (int k = 0; k < 4 && s >= 0; ++k) {
            const Spot q = spot(n.edges[e], s);
            s = (std::clamp)(s - dot(q.p - p, d) * (dot(q.d, d) < 0 ? -1.0 : 1.0), 0.0, n.edges[e].length);
        }
        return s;
    };
    std::vector<char> done(halts.size(), 0);
    for (std::size_t h = 0; h < halts.size(); ++h) {
        if (done[h]) continue;
        done[h] = 1;
        double a = 0, b = 0;
        if (!room(halts[h].edge, halts[h].s, a, b)) continue;
        MetroHall H;
        H.name = halts[h].name, H.mono = is_monorail(n.edges[halts[h].edge].tags);
        const auto& E = n.edges[halts[h].edge];
        const Spot c = spot(E, (a + b) / 2);
        const int lay = v[of.at(halts[h].edge).first + static_cast<std::size_t>((std::min)((of.at(halts[h].edge).second - of.at(halts[h].edge).first - 1.0), std::round((a + b) / 2 / E.length * static_cast<double>(of.at(halts[h].edge).second - of.at(halts[h].edge).first - 1))))].layer;
        // the tracks beside it: those that are there at both of its ends, on the same level
        H.tracks.push_back({halts[h].edge, a, b, true});
        for (const auto& [e, r] : of) {
            if (e == halts[h].edge) continue;
            const double sc = on(e, c.p, c.d);
            if (sc < 0) continue;
            const Spot q = spot(n.edges[e], sc), qa = spot(E, a), qb = spot(E, b);
            if (std::fabs(dot(q.d, c.d)) < 0.95 || len(q.p - c.p) > 16 || len(q.p - c.p) < 2.6) continue;
            int l = -1;
            double least = 1e9;
            for (std::size_t i = r.first; i < r.second; ++i)
                if (std::fabs(v[i].s - sc) < least) least = std::fabs(v[i].s - sc), l = v[i].layer;
            const double s0 = on(e, qa.p, qa.d), s1 = on(e, qb.p, qb.d);
            if (l != lay || s0 < 0 || s1 < 0 || std::fabs(s1 - s0) < (b - a) * 0.8) continue;
            H.tracks.push_back({e, s0, s1, s1 > s0});
        }
        for (std::size_t k = 0; k < halts.size(); ++k)
            for (const auto& t : H.tracks)
                if (halts[k].edge == t.edge && halts[k].s > (std::min)(t.a, t.b) - 60 && halts[k].s < (std::max)(t.a, t.b) + 60) {
                    done[k] = 1;
                    if (H.name.empty()) H.name = halts[k].name;
                }
        if (H.name.empty()) {
            double least = 260;
            for (const auto& [p, s] : names)
                if (const double d = len(p - c.p); d < least && !s.empty()) least = d, H.name = s;
        }
        if (H.name.empty()) H.name = std::string(tr_lit("Estación")) + " " + std::to_string(metro_halls.size() + 1);
        TileKey t0, t1;
        fr.tile_of(spot(E, a).p, t0.first, t0.second), fr.tile_of(spot(E, b).p, t1.first, t1.second);
        if (!tile_order.count(t0) || !tile_order.count(t1)) continue;
        for (const auto& t : H.tracks)
            for (std::size_t i = of.at(t.edge).first; i < of.at(t.edge).second; ++i) v[i].hall = v[i].hall || (v[i].s > (std::min)(t.a, t.b) - 6 && v[i].s < (std::max)(t.a, t.b) + 6);
        metro_halls.push_back(std::move(H));
    }
    // ---- the heights
    struct Link {
        int to;
        double l;
    };
    std::vector<std::vector<Link>> go(v.size());
    const auto link = [&](std::size_t a, std::size_t b, double l) { go[a].push_back({static_cast<int>(b), l}), go[b].push_back({static_cast<int>(a), l}); };
    for (const auto& [e, r] : of)
        for (std::size_t i = r.first; i + 1 < r.second; ++i) link(i, i + 1, v[i].hall && v[i + 1].hall ? 0.0 : v[i + 1].s - v[i].s);
    for (std::size_t i = 0; i < v.size(); ++i)
        around(v[i].p, [&](int j) { // side by side they are as high as each other; so are two that meet
            const auto& q = v[static_cast<std::size_t>(j)];
            if (static_cast<std::size_t>(j) <= i || q.edge == v[i].edge || std::fabs(dot(q.d, v[i].d)) < 0.94 || (q.layer != v[i].layer && len(q.p - v[i].p) > 3)) return;
            if (const double d = len(q.p - v[i].p); d < (v[i].hall && q.hall ? 17.0 : 8.0)) link(i, static_cast<std::size_t>(j), 0.0);
        });
    // where they come out: as high as the track they go on as
    std::vector<double> mouth(v.size(), -1e9);
    for (const auto& [e, r] : of)
        for (const std::size_t end : {r.first, r.second - 1}) {
            double least = 1.6;
            for (std::size_t o = 0; o < n.edges.size(); ++o) {
                if (deep[o] || n.edges[o].pieces.empty()) continue;
                for (const double s : {0.0, n.edges[o].length})
                    if (const Spot q = spot(n.edges[o], s); len(q.p - v[end].p) < least) least = len(q.p - v[end].p), mouth[end] = q.z;
            }
        }
    constexpr double kSlope = 0.04;
    using Item = std::pair<double, int>;
    const auto spread = [&](std::vector<double>& z, double sign) { // sign 1: no higher than its neighbours' + the slope; -1: no lower
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
        for (std::size_t i = 0; i < z.size(); ++i) open.push({z[i] * sign, static_cast<int>(i)});
        while (!open.empty()) {
            const auto [q, i] = open.top();
            open.pop();
            if (q > z[static_cast<std::size_t>(i)] * sign + 1e-9) continue;
            for (const auto& l : go[static_cast<std::size_t>(i)])
                if (const double w = q + kSlope * l.l; w < z[static_cast<std::size_t>(l.to)] * sign - 1e-6) z[static_cast<std::size_t>(l.to)] = w * sign, open.push({w, l.to});
        }
    };
    std::vector<double> z(v.size());
    for (int turn = 0; turn < 5; ++turn) {
        for (std::size_t i = 0; i < v.size(); ++i) z[i] = v[i].own;
        spread(z, 1);
        bool again = false; // one that passes under another leaves it its floor
        for (std::size_t i = 0; i < v.size(); ++i)
            around(v[i].p, [&](int j) {
                const auto J = static_cast<std::size_t>(j);
                if (v[J].layer >= v[i].layer || v[J].edge == v[i].edge || len(v[J].p - v[i].p) > (v[i].hall || v[J].hall ? 14.0 : 7.0) || z[J] < z[i] - 5.55) return;
                v[J].own = (std::min)(v[J].own, z[i] - 5.6), again = true;
            });
        if (!again) break;
    }
    if (std::any_of(mouth.begin(), mouth.end(), [](double m) { return m > -1e8; })) {
        auto up = mouth;
        spread(up, -1);
        for (std::size_t i = 0; i < v.size(); ++i)
            if (up[i] > -1e8) z[i] = (std::max)(z[i], up[i]);
        for (std::size_t i = 0; i < v.size(); ++i)
            if (mouth[i] > -1e8) z[i] = mouth[i];
        spread(z, 1);
    }
    for (const auto& [e, r] : of) {
        std::vector<double> soft(z.begin() + static_cast<std::ptrdiff_t>(r.first), z.begin() + static_cast<std::ptrdiff_t>(r.second));
        const int k = static_cast<int>(soft.size());
        for (int i = 0; i < k; ++i) {
            int reach = (std::min)({6, i, k - 1 - i});
            for (int q = 0; q <= reach; ++q)
                if (v[r.first + static_cast<std::size_t>(i - q)].hall || v[r.first + static_cast<std::size_t>(i + q)].hall) reach = q - 1;
            double s = 0;
            for (int q = -reach; q <= reach; ++q) s += z[r.first + static_cast<std::size_t>(i + q)];
            if (reach > 0) soft[static_cast<std::size_t>(i)] = s / (2 * reach + 1);
        }
        for (int i = 0; i < k; ++i) v[r.first + static_cast<std::size_t>(i)].z = soft[static_cast<std::size_t>(i)];
        auto& E = n.edges[e];
        const auto high = [&](double s) {
            const double q = (std::clamp)(s / (std::max)(E.length, 0.01), 0.0, 1.0) * (k - 1);
            const int i = (std::min)(k - 2, static_cast<int>(q));
            return soft[static_cast<std::size_t>(i)] + (soft[static_cast<std::size_t>(i + 1)] - soft[static_cast<std::size_t>(i)]) * (q - i);
        };
        // in pieces short enough to follow that, cut where a station begins and ends
        std::vector<double> cuts;
        for (const auto& H : metro_halls)
            for (const auto& t : H.tracks)
                if (t.edge == e) cuts.push_back(t.a), cuts.push_back(t.b);
        const Edge was = E;
        E.pieces.clear();
        for (const auto& pc : was.pieces) {
            std::vector<double> at{0.0, pc.length};
            for (int i = 1, m = static_cast<int>(std::ceil(pc.length / 20)); i < m; ++i) at.push_back(pc.length * i / m);
            for (const double c : cuts)
                if (c > pc.s0 + 0.5 && c < pc.s0 + pc.length - 0.5) at.push_back(c - pc.s0);
            std::sort(at.begin(), at.end());
            for (std::size_t i = 0; i + 1 < at.size(); ++i) {
                if (at[i + 1] - at[i] < 0.05) continue;
                Piece q = pc;
                const Spot s = spot(was, pc.s0 + at[i] + 1e-7);
                q.p = s.p, q.heading = heading_of(s.d), q.length = at[i + 1] - at[i], q.s0 = pc.s0 + at[i];
                q.z = high(q.s0), q.z1 = high(q.s0 + q.length);
                q.g0 = (high(q.s0 + 2) - high(q.s0 - 2)) / 4, q.g1 = (high(q.s0 + q.length + 2) - high(q.s0 + q.length - 2)) / 4;
                E.pieces.push_back(q);
            }
        }
        for (double s = 0; s <= E.length; s += 2) {
            const Spot q = spot(E, s);
            metro_at[cell(q.p)].push_back(static_cast<int>(metro_pts.size()));
            metro_pts.push_back({q.p, q.d, q.z, s, static_cast<int>(e)});
        }
    }
    for (auto& H : metro_halls) {
        H.z = spot(n.edges[H.tracks[0].edge], (H.tracks[0].a + H.tracks[0].b) / 2).z;
        const Edge& E = n.edges[H.tracks[0].edge];
        // its frame, every 5 m along its first track, and where the others lie across it
        std::vector<double> s;
        const double l = H.tracks[0].b - H.tracks[0].a;
        for (int i = 0, k = static_cast<int>(std::ceil(l / 5)); i <= k; ++i) s.push_back(-l / 2 + l * i / k);
        const double run = (kHallUp - kPlatform) / kStairs;
        for (const double x : {-run / 2 + run * 0.32, run / 2}) s.push_back(x);
        std::sort(s.begin(), s.end());
        for (const double x : s) {
            if (!H.rows.empty() && x - H.rows.back().s < 0.05) continue;
            MetroHall::Row R;
            R.s = x, R.at = spot(E, (H.tracks[0].a + H.tracks[0].b) / 2 + x);
            for (const auto& t : H.tracks) {
                const double q = &t == &H.tracks[0] ? -1 : on(t.edge, R.at.p, R.at.d);
                R.x.push_back(q < 0 ? 0.0 : dot(spot(n.edges[t.edge], q).p - R.at.p, right_of(R.at.d)));
            }
            std::sort(R.x.begin(), R.x.end());
            H.rows.push_back(std::move(R));
        }
        for (const auto& t : H.tracks)
            for (const bool fwd : {true, false}) { // where the front of a train halts, either way
                if (t.edge < own) break; // (a line's own stops are rail_stops)
                MetroStop q;
                q.edge = t.edge, q.fwd = fwd, q.name = H.name, q.id = next_id++;
                q.s = fwd ? (std::max)(t.a, t.b) - 5 : (std::min)(t.a, t.b) + 5;
                q.at = spot(n.edges[t.edge], q.s);
                if (!fwd) q.at.d = q.at.d * -1.0;
                metro_stops.push_back(std::move(q));
            }
    }
}

// What the tunnel is there: how each of its sides is, or a station.
metro::Section Gen::metro_section(std::size_t edge, double s, const Spot& at, bool mono) const {
    metro::Section o;
    o.mono = mono;
    for (const auto& H : metro_halls)
        for (const auto& t : H.tracks)
            if (t.edge == edge && s > (std::min)(t.a, t.b) && s < (std::max)(t.a, t.b)) return o.hall = true, o;
    const auto c = cell(at.p);
    double l = 4.2, r = 4.2;
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = metro_at.find({c.first + a, c.second + b}); it != metro_at.end())
                for (const int i : it->second) {
                    const auto& q = metro_pts[static_cast<std::size_t>(i)];
                    if (q.edge == static_cast<int>(edge) || std::fabs(q.z - at.z) > 1.5 || std::fabs(dot(q.p - at.p, at.d)) > 1.2) continue;
                    const double x = dot(q.p - at.p, right_of(at.d));
                    x < 0 ? l = (std::min)(l, -x) : r = (std::min)(r, x);
                }
    if (l < 4.2) o.l = (std::max)(6, 2 * static_cast<int>(std::ceil(l * 2.5 - 0.01)));
    if (r < 4.2) o.r = (std::max)(6, 2 * static_cast<int>(std::ceil(r * 2.5 - 0.01)));
    return o;
}

// Not deep enough for its roof, with nothing over it: an open cutting.
bool Gen::metro_open(const Spot& at) const {
    if (natural(at.p) - at.z > kHigh + 0.8) return false;
    for (const double x : {-2.5, 0.0, 2.5}) {
        const V2d p = at.p + right_of(at.d) * x;
        if (beside(p).gap < 0.8 || area_at(p, 1u) >= 0) return false;
    }
    return true;
}

// The ways in from the street: beside the points the map has for them where there is room for a hole of 3 x 5 m that is no
// street, no sidewalk and no house; without any, wherever there is some near the station.
void Gen::find_metro_mouths(std::vector<Rs>& keep) {
    std::vector<std::pair<std::int64_t, V2d>> in;
    for (const auto& [id, o] : osm.nodes)
        if (tag(o.tags, "railway") == "subway_entrance" || (tag(o.tags, "railway") == "train_station_entrance" && tag(o.tags, "subway") == "yes")) in.push_back({id, fr.to_plane(o.lat, o.lon)});
    std::sort(in.begin(), in.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<V2d> taken;
    int none = 0;
    const auto by_crossing = [&](V2d p) { // on it or on its corners' sidewalks, which lie outside the carriageways it knows
        for (int i = 0; i < 16; ++i)
            if (on_crossing(p + dir_of_heading(i * 45.0) * (i < 8 ? 3.0 : 6.0))) return true;
        return on_crossing(p);
    };
    const auto free_at = [&](V2d e, V2d u) { // the stairs come up to e, going u
        TileKey k0;
        fr.tile_of(e, k0.first, k0.second);
        if (!tile_order.count(k0)) return false;
        for (double y = -kMouthLong - 0.4; y <= 1.3; y += 1.05)
            for (const double x : {-1.7, 0.0, 1.7}) {
                const V2d p = e + u * y + right_of(u) * x;
                TileKey k;
                fr.tile_of(p, k.first, k.second);
                if (k != k0 || road_gap(p) < 1.2 || by_crossing(p) || area_at(p, (1u << 0) | (1u << 1) | (1u << 7)) >= 0) return false;
            }
        return std::none_of(taken.begin(), taken.end(), [&](V2d q) { return len(q - e) < 9; });
    };
    for (auto& H : metro_halls) {
        const auto& mid = H.rows[H.rows.size() / 2];
        H.top = natural(mid.at.p);
        for (const double x : {-8.0, 8.0})
            for (const double y : {-9.0, 9.0}) H.top = (std::min)(H.top, natural(mid.at.p + right_of(mid.at.d) * x + mid.at.d * y));
        if (H.top - H.z < kHallUp + kHallHigh + 0.5) continue; // (no room for its hall over it)
        std::vector<V2d> want;
        for (const auto& [id, p] : in)
            if (len(p - mid.at.p) < 190 && std::none_of(metro_halls.begin(), metro_halls.end(), [&](const MetroHall& o) { return len(o.rows[o.rows.size() / 2].at.p - p) < len(mid.at.p - p) - 1; })) want.push_back(p);
        std::sort(want.begin(), want.end(), [&](V2d a, V2d b) { return len(a - mid.at.p) < len(b - mid.at.p); });
        const bool mapped = !want.empty();
        if (!mapped) want = {mid.at.p + right_of(mid.at.d) * 25.0, mid.at.p - right_of(mid.at.d) * 25.0};
        for (const V2d w : want) {
            if (H.mouths.size() >= 4) break;
            bool ok = false;
            for (double r = 0; r <= (mapped ? 24 : 60) && !ok; r += 3)
                for (int a = 0; a < (r > 0 ? 12 : 1) && !ok; ++a) {
                    const V2d e = w + dir_of_heading(a * 30.0) * r;
                    if (r == 0 ? road_gap(e) < 0.25 : false) break;
                    const V2d away = norm(e - mid.at.p);
                    double best = -2;
                    V2d got{};
                    for (int h = 0; h < 16; ++h) // (rather going on away from the station)
                        if (const V2d u = dir_of_heading(h * 22.5); dot(u, away) > best && dot(u, away) > -0.3 && free_at(e, u)) best = dot(u, away), got = u;
                    if (best < -1) continue;
                    H.mouths.push_back({e, got, -1});
                    taken.push_back(e);
                    for (double y = -kMouthLong; y <= 1.1; y += 1.4) keep.push_back({e + got * y, natural(e), 2.1, -1, 0, got, 1.7, 0, 0});
                    ok = true;
                }
            none += !ok;
        }
    }
    int ways = 0;
    for (const auto& H : metro_halls) ways += static_cast<int>(H.mouths.size());
    if (!metro_halls.empty()) log::info("routegen: metro: " + std::to_string(metro_halls.size()) + " stations under the ground, " + std::to_string(ways) + " ways in from the street, " + std::to_string(none) + " without room for one");
}

// Every mesh of the metro, once the ground is made. By the tile each belongs to.
void Gen::plan_metro() {
    metro_things.clear();
    if (!opt.metro || metro_pts.empty()) return;
    (void)metro::write_textures(sco_dir / "texture");
    (void)write_concrete(sco_dir / "texture");
    int n = 0;
    const auto keep = [&](const std::string& stem, V2d p, double z, double heading, bool cuts) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        std::lock_guard<std::mutex> lk(abs_mu);
        sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        metro_things[k].push_back({stem, p, z, heading, cuts});
        ++n;
    };
    const auto moving = [&](V2d foot, V2d d, double z, double rise, bool up) {
        rise = std::round(rise * 100) / 100;
        if (metro::write_escalator(sco_dir, rise, up)) keep(metro::escalator_stem(rise, up), foot, z, heading_of(d), false);
    };
    metro_walks.clear();
    const auto walk = [&](V2d a, V2d b, double z0, double z1) { // where people go
        if (len(b - a) < 1) return;
        Edge e;
        Piece p;
        p.p = a, p.heading = heading_of(norm(b - a)), p.length = len(b - a), p.z = z0, p.z1 = z1, p.g0 = p.g1 = (z1 - z0) / p.length, p.id = next_id++;
        e.pieces.push_back(p), e.length = p.length;
        metro_walks.push_back(std::move(e));
    };
    // ---- the way out into the open: a wall with the tunnel's mouth in it
    for (const auto& r : tracks) {
        if (!r.deep) continue;
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i) {
            if (r.in_road[i] != 4) continue;
            const auto& pc = r.e.pieces[i];
            for (const bool first : {true, false}) {
                const bool edge_ = first ? i == 0 : i + 1 == r.e.pieces.size();
                if (!edge_ && r.in_road[first ? i - 1 : i + 1] == 4) continue;
                const Spot s = spot(r.e, first ? pc.s0 : pc.s0 + pc.length - 1e-4);
                if (edge_) { // (does it go on in another stretch of tunnel, or end at the map's?)
                    bool on = false, open = false;
                    for (const auto& o : tracks)
                        if (&o != &r)
                            for (const double q : {0.0, o.e.length})
                                if (len(spot(o.e, q).p - s.p) < 1.6) (o.deep && o.in_road[q > 0 ? o.in_road.size() - 1 : 0] == 4 ? on : open) = true;
                    if (on || !open) continue;
                }
                const auto& sec = r.sections[i];
                const V2d out = first ? s.d * -1.0 : s.d, R = right_of(s.d);
                const double l = sec.l ? sec.l * 0.1 : kWall, w = sec.r ? sec.r * 0.1 : kWall, scale = fr.scale(0), low = sec.mono ? -metro::kBeam : -0.6;
                Mesher m;
                const int c = m.mat("f4_hormigon.bmp");
                const auto P = [&](double x) { return R * (x * scale); };
                const auto top = [&](double x) { return (std::max)(kHigh + 0.7, terrain(s.p + R * x + out * -3.0) - s.z + 0.5); };
                if (!sec.l) m.wall(P(-l - 7), P(-l), low, top(-l - 3), out, c, 0.25);
                if (!sec.r) m.wall(P(w), P(w + 7), low, top(w + 3), out, c, 0.25);
                m.wall(P(-l), P(w), kHigh, top(0), out, c, 0.25);
                const std::string stem = "subte_boca_" + std::to_string(pc.id) + (first ? "a" : "b");
                if (metro::write_deep_sco(sco_dir, stem, std::move(m.m))) keep(stem, s.p, s.z, 0, false);
            }
        }
    }
    for (std::size_t hi = 0; hi < metro_halls.size(); ++hi) build_metro_hall(metro_halls[hi], hi, keep, moving, walk);
    if (n) log::info("routegen: metro: " + std::to_string(n) + " objects under the ground");
}

void Gen::build_metro_hall(MetroHall& H, std::size_t number, const MetroKeep& keep, const MetroMoving& moving, const MetroWalk& walk) {
    const auto& rows = H.rows;
    const std::size_t K = rows.size();
    const auto& C = *std::min_element(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return std::fabs(a.s) < std::fabs(b.s); });
    const V2d O = C.at.p, D = C.at.d, X = right_of(D);
    TileKey home;
    fr.tile_of(O, home.first, home.second);
    const double scale = fr.scale(home.second);
    const std::size_t T = C.x.size();
    const double bed_z = H.mono ? -metro::kBeam : -0.03;
    // the platforms: between two tracks far enough apart; without one of those, on both sides
    struct Slab {
        int from, to; // the track on its left and on its right (-1: the wall)
        double c = 0, w = 0; // its middle and its width halfway along
    };
    std::vector<Slab> slabs;
    for (std::size_t i = 0; i + 1 < T; ++i)
        if (std::all_of(rows.begin(), rows.end(), [&](const auto& r) { return r.x[i + 1] - r.x[i] > 2 * kEdge + 2.2; })) slabs.push_back({static_cast<int>(i), static_cast<int>(i + 1)});
    const bool sides = slabs.empty();
    if (sides) {
        slabs.push_back({static_cast<int>(T) - 1, -1});
        if (T > 1) slabs.insert(slabs.begin(), Slab{-1, 0});
    }
    const auto left_of = [&](const Slab& s, const MetroHall::Row& r) { return s.from < 0 ? r.x[static_cast<std::size_t>(s.to)] - kEdge - kSidePlatform : r.x[static_cast<std::size_t>(s.from)] + kEdge; };
    const auto right_end = [&](const Slab& s, const MetroHall::Row& r) { return s.to < 0 ? r.x[static_cast<std::size_t>(s.from)] + kEdge + kSidePlatform : r.x[static_cast<std::size_t>(s.to)] - kEdge; };
    const auto lo = [&](const MetroHall::Row& r) { return slabs.front().from < 0 ? left_of(slabs.front(), r) : r.x.front() - kWall; };
    const auto hi = [&](const MetroHall::Row& r) { return slabs.back().to < 0 ? right_end(slabs.back(), r) : r.x.back() + kWall; };
    for (auto& s : slabs) s.w = right_end(s, C) - left_of(s, C), s.c = (left_of(s, C) + right_end(s, C)) / 2;
    // the stairs of each platform: where they stand across it
    const double run = (kHallUp - kPlatform) / kStairs, open0 = -run / 2 + run * 0.32, open1 = run / 2;
    struct Flight {
        double x, half; // its middle, half its width
        bool both;      // beside the moving stairs, plain ones
    };
    std::vector<Flight> flights;
    if (!H.mouths.empty())
        for (const auto& s : slabs) {
            const bool both = s.w >= (s.from < 0 || s.to < 0 ? 3.6 : 4.4);
            if (!both && s.w < 3.0) continue;
            const double half = both ? 1.4 : 0.72;
            flights.push_back({s.from < 0 ? left_of(s, C) + half : s.to < 0 ? right_end(s, C) - half : s.c, half, both});
        }
    if (flights.empty()) H.mouths.clear();
    Mesher m;
    const int tile = m.mat("f4_subte_azulejo.dds"), floor_ = m.mat("f4_subte_anden.dds"), kerb = m.mat("f4_subte_borde.dds"), roof = m.mat("f4_subte_techo.dds"), bed = m.mat("f4_subte_piso.dds"),
              metal = m.mat("f4_subte_metal.dds");
    const auto at = [&](const MetroHall::Row& r, double x) { return (r.at.p + right_of(r.at.d) * x - O) * scale; };
    const auto strip = [&](std::size_t k, double a0, double b0, double a1, double b1, double z, bool up, int mat, double per) { // from row k to the next one, across from a to b
        m.quad({Mesher::P3{at(rows[k], a0).x, at(rows[k], a0).y, z}, {at(rows[k], b0).x, at(rows[k], b0).y, z}, {at(rows[k + 1], b1).x, at(rows[k + 1], b1).y, z}, {at(rows[k + 1], a1).x, at(rows[k + 1], a1).y, z}},
               {0, 0, up ? 1.0 : -1.0}, mat, {{{a0 * per, rows[k].s * per}, {b0 * per, rows[k].s * per}, {b1 * per, rows[k + 1].s * per}, {a1 * per, rows[k + 1].s * per}}});
    };
    const auto upright = [&](std::size_t k, double x0, double x1, double z0, double z1, double see, int mat, double per) {
        m.wall(at(rows[k], x0), at(rows[k + 1], x1), z0, z1, right_of(rows[k].at.d) * see, mat, per, rows[k].s * per);
    };
    constexpr double kTile = 1 / 2.4;
    for (std::size_t k = 0; k + 1 < K; ++k) {
        const auto &a = rows[k], &b = rows[k + 1];
        for (const auto& s : slabs) {
            const double l0 = left_of(s, a), r0 = right_end(s, a), l1 = left_of(s, b), r1 = right_end(s, b);
            const double e0 = s.from < 0 ? 0 : 0.65, e1 = s.to < 0 ? 0 : 0.65;
            strip(k, l0 + e0, r0 - e1, l1 + e0, r1 - e1, kPlatform, true, floor_, 1 / 1.2);
            for (const int side : {-1, 1}) { // its edge over the track
                if ((side < 0 ? s.from : s.to) < 0) continue;
                const double p0 = side < 0 ? l0 : r0, p1 = side < 0 ? l1 : r1;
                m.quad({Mesher::P3{at(a, p0).x, at(a, p0).y, kPlatform}, {at(a, p0 - side * 0.65).x, at(a, p0 - side * 0.65).y, kPlatform}, {at(b, p1 - side * 0.65).x, at(b, p1 - side * 0.65).y, kPlatform}, {at(b, p1).x, at(b, p1).y, kPlatform}}, {0, 0, 1}, kerb,
                       {{{0, a.s / 0.4}, {1, a.s / 0.4}, {1, b.s / 0.4}, {0, b.s / 0.4}}});
                upright(k, p0, p1, bed_z, kPlatform, side, bed, 0.25);
            }
        }
        for (std::size_t i = 0; i + 1 < T; ++i) // the floor between two tracks
            if (a.x[i + 1] - a.x[i] > 2 * kEdge && std::none_of(slabs.begin(), slabs.end(), [&](const Slab& s) { return s.from == static_cast<int>(i) && s.to == static_cast<int>(i + 1); }))
                strip(k, a.x[i] + kEdge, a.x[i + 1] - kEdge, b.x[i] + kEdge, (std::max)(b.x[i] + kEdge, b.x[i + 1] - kEdge), bed_z, true, bed, 0.25);
        if (!sides)
            strip(k, lo(a), a.x.front() - kEdge, lo(b), b.x.front() - kEdge, bed_z, true, bed, 0.25), strip(k, a.x.back() + kEdge, hi(a), b.x.back() + kEdge, hi(b), bed_z, true, bed, 0.25);
        else if (T == 1) strip(k, a.x[0] - kWall, a.x[0] - kEdge, b.x[0] - kWall, b.x[0] - kEdge, bed_z, true, bed, 0.25);
        const auto wall_foot = [&](bool left) { return (left ? slabs.front().from : slabs.back().to) < 0 ? kPlatform : bed_z; };
        upright(k, lo(a), lo(b), wall_foot(true), kHigh, 1, tile, kTile);
        upright(k, hi(a), hi(b), wall_foot(false), kHigh, -1, tile, kTile);
        // the ceiling, open over the stairs
        const bool gap = a.s > open0 - 0.03 && b.s < open1 + 0.03;
        double x0 = lo(a), x1 = lo(b);
        if (gap)
            for (const auto& f : flights) strip(k, x0, f.x - f.half, x1, f.x - f.half, kHigh, false, roof, kTile), x0 = x1 = f.x + f.half;
        strip(k, x0, hi(a), x1, hi(b), kHigh, false, roof, kTile);
    }
    // its ends, round the tunnels
    for (const std::size_t k : {std::size_t{0}, K - 1}) {
        const auto& r = rows[k];
        std::vector<std::pair<double, double>> holes;
        for (std::size_t i = 0; i < T; ++i) {
            const double l = i > 0 && r.x[i] - r.x[i - 1] < 4.2 ? (r.x[i] - r.x[i - 1]) / 2 : kWall, w = i + 1 < T && r.x[i + 1] - r.x[i] < 4.2 ? (r.x[i + 1] - r.x[i]) / 2 : kWall;
            holes.push_back({r.x[i] - l, r.x[i] + w});
        }
        double x = lo(r);
        const V2d in = r.at.d * (k == 0 ? 1.0 : -1.0);
        for (const auto& [a, b] : holes) {
            if (a > x + 0.02) m.wall(at(r, x), at(r, a), bed_z, kHigh, in, tile, kTile);
            x = (std::max)(x, b);
        }
        if (hi(r) > x + 0.02) m.wall(at(r, x), at(r, hi(r)), bed_z, kHigh, in, tile, kTile);
    }
    // columns, benches, the station's name
    const std::string latin = text::to_latin(H.name);
    const std::string name_tex = mark_file(board_places, latin, 2.8, 0.55);
    const int board = write_mark(sco_dir / "texture" / name_tex, board_places, latin, 2.8, 0.55) ? m.mat(name_tex) : -1;
    for (std::size_t k = 1; k + 1 < K; ++k) {
        const auto& r = rows[k];
        if (std::fabs(r.s) < run / 2 + 1.5) continue;
        for (const auto& s : slabs) {
            const double c = (left_of(s, r) + right_end(s, r)) / 2;
            if (s.from >= 0 && s.to >= 0 && k % 2 == 0) m.box(at(r, c), r.at.d, 0.28 * scale, 0.28 * scale, kPlatform, kHigh, tile, kTile, false);
            const double bx = s.from < 0 ? left_of(s, r) + 0.3 : s.to < 0 ? right_end(s, r) - 0.3 : c;
            if (k % 3 == 0 && k % 2 == 1) m.box(at(r, bx), r.at.d, 0.9 * scale, 0.22 * scale, kPlatform + 0.38, kPlatform + 0.46, metal, 1, true, true), m.box(at(r, bx), r.at.d, 0.7 * scale, 0.06 * scale, kPlatform, kPlatform + 0.38, metal, 1, false);
            if (board >= 0 && k % 4 == 1)
                for (const double see : {-1.0, 1.0}) { // hung over the platform, read from both sides
                    const V2d o = at(r, c), q = right_of(r.at.d) * (1.4 * scale * (see > 0 ? -1.0 : 1.0)), e = r.at.d * (0.012 * see);
                    const double z = kPlatform + 2.35;
                    m.quad({Mesher::P3{o.x - q.x + e.x, o.y - q.y + e.y, z}, {o.x + q.x + e.x, o.y + q.y + e.y, z}, {o.x + q.x + e.x, o.y + q.y + e.y, z + 0.55}, {o.x - q.x + e.x, o.y - q.y + e.y, z + 0.55}}, {r.at.d.x * see, r.at.d.y * see, 0}, board,
                           {{{0, 1}, {1, 1}, {1, 0}, {0, 0}}});
                }
        }
    }
    const auto here = [&](double x, double y) { return (X * x + D * y) * scale; };
    const auto world = [&](double x, double y) { return O + X * x + D * y; };
    const auto steps = [&](Mesher& to, V2d foot, V2d d, double half, double z, double rise, double sc) { // plain stairs
        const int k = (std::max)(1, static_cast<int>(std::lround(rise / 0.165)));
        const int mt = to.mat("f4_subte_anden.dds");
        const V2d r = right_of(d) * (half * sc);
        const double up = rise / k, go = up / kStairs * sc;
        for (int i = 0; i < k; ++i) {
            const V2d a = foot + d * (go * i), b = a + d * go;
            to.wall(a - r, a + r, z + up * i, z + up * (i + 1), d * -1.0, mt, 0.8);
            to.flat({a - r, a + r, b + r, b - r}, z + up * (i + 1), true, mt, 0.8);
            for (const double sd : {-1.0, 1.0}) to.wall(a + r * sd, b + r * sd, z + up * (i - 1), z + up * (i + 1), right_of(d) * sd, mt, 0.8); // (its ends, seen over the wall beside them)
        }
    };
    // ---- the hall over the platforms
    if (!H.mouths.empty()) {
        double x0 = 1e9, x1 = -1e9;
        for (const auto& f : flights) x0 = (std::min)(x0, f.x - f.half - 2.2), x1 = (std::max)(x1, f.x + f.half + 2.2);
        const double y0 = open0 - 2.6, y1 = open1 + 7.0, zf = kHallUp, zc = kHallUp + kHallHigh;
        // its floor round the stairs, the sides of their opening, a rail round it
        const auto floor_part = [&](double a, double b, double c, double d) { m.flat({here(a, c), here(b, c), here(b, d), here(a, d)}, zf, true, floor_, 1 / 1.2); };
        floor_part(x0, x1, y0, open0), floor_part(x0, x1, open1, y1);
        double x = x0;
        for (const auto& f : flights) {
            floor_part(x, f.x - f.half, open0, open1);
            x = f.x + f.half;
            for (const double sd : {-1.0, 1.0}) {
                m.wall(here(f.x + sd * f.half, open0), here(f.x + sd * f.half, open1), kHigh, zf + 1.0, X * -sd, tile, kTile);
                m.wall(here(f.x + sd * (f.half + 0.12), open0 - 0.12), here(f.x + sd * (f.half + 0.12), open1), zf, zf + 1.0, X * sd, metal, 0.6);
                m.flat({here(f.x + sd * f.half, open0 - 0.12), here(f.x + sd * (f.half + 0.12), open0 - 0.12), here(f.x + sd * (f.half + 0.12), open1), here(f.x + sd * f.half, open1)}, zf + 1.0, true, metal, 0.6);
            }
            m.wall(here(f.x - f.half, open0), here(f.x + f.half, open0), kHigh, zf + 1.0, D, tile, kTile);
            m.wall(here(f.x - f.half, open0 - 0.12), here(f.x + f.half, open0 - 0.12), zf, zf + 1.0, D * -1.0, metal, 0.6);
            const double foot = -run / 2;
            if (f.both) {
                moving(world(f.x + 0.68, foot), D, H.z + kPlatform, kHallUp - kPlatform, true);
                steps(m, here(f.x - 0.72, foot), D, 0.66, kPlatform, kHallUp - kPlatform, scale);
            } else moving(world(f.x, foot), D, H.z + kPlatform, kHallUp - kPlatform, true);
            // what closes the stairs' underside
            for (const double sd : {-1.0, 1.0}) {
                const V2d a = here(f.x + sd * f.half, foot), b = here(f.x + sd * f.half, run / 2);
                m.quad({Mesher::P3{a.x, a.y, kPlatform}, {b.x, b.y, kPlatform}, {b.x, b.y, kHigh}, {a.x, a.y, kPlatform + 0.05}}, {X.x * sd, X.y * sd, 0}, tile, {{{0, 1}, {run * kTile, 1}, {run * kTile, 1 - (kHigh - kPlatform) * kTile}, {0, 1}}});
            }
            m.wall(here(f.x - f.half, run / 2), here(f.x + f.half, run / 2), kPlatform, kHigh, D, tile, kTile);
            walk(world(f.x + (f.both ? -0.72 : 0), foot), world(f.x + (f.both ? -0.72 : 0), run / 2), H.z + kPlatform, H.z + kHallUp);
            walk(world(f.x + (f.both ? -0.72 : 0), run / 2), world((x0 + x1) / 2, y1 - 2.2), H.z + kHallUp, H.z + kHallUp);
        }
        floor_part(x, x1, open0, open1);
        m.flat({here(x0, y0), here(x1, y0), here(x1, y1), here(x0, y1)}, zc, false, roof, kTile);
        const int gates = (std::max)(2, static_cast<int>((x1 - x0) / 1.1));
        for (int i = 0; i <= gates; ++i) m.box(here(x0 + 0.3 + (x1 - x0 - 0.6) * i / gates, open1 + 2.4), D, 0.7 * scale, 0.12 * scale, zf, zf + 1.0, metal, 0.8);
        // the ways from it to the street: each by the wall that looks that way
        struct Door {
            V2d p, out; // in the hall's own metres (across, along)
            double wide;
            bool used = false;
        };
        std::vector<Door> doors{{{(x0 + x1) / 2, y1}, {0, 1}, x1 - x0}, {{x0, y1 - 2.2}, {-1, 0}, 4.4}, {{x1, y1 - 2.2}, {1, 0}, 4.4}};
        for (std::size_t mi = 0; mi < H.mouths.size(); ++mi) {
            auto& M = H.mouths[mi];
            const double g = beside(M.p).gap < 0.4 ? (std::max)(terrain(M.p), beside(M.p).z + 0.25) : terrain(M.p);
            const double z = H.z + kHallUp, rise = std::round((g + 0.03 - z) * 100) / 100, far_ = rise / kStairs;
            if (rise < 3.2 || rise > 70) { // (70: the deepest there are)
                log::info("routegen: metro: no way in to " + H.name + ", " + std::to_string(rise) + " m up");
                continue;
            }
            const V2d foot = M.p - M.u * far_, before = foot - M.u * 2.5;
            int best = -1;
            double cost = 1e9;
            for (std::size_t i = 0; i < doors.size(); ++i) {
                const V2d p = world(doors[i].p.x, doors[i].p.y), o = X * doors[i].out.x + D * doors[i].out.y, q = p + o * 3.0;
                const double l = len(before - q);
                if (doors[i].used || l < 2) continue;
                const V2d w = norm(before - q);
                if (dot(w, o) < -0.35 || dot(w, M.u) < -0.35 || l > 260) continue;
                // (not through another line's tunnel or station)
                bool hit = false;
                for (double s = 0; s <= l && !hit; s += 3) {
                    const V2d a = q + w * s;
                    const auto c = cell(a);
                    for (int cx = -1; cx <= 1 && !hit; ++cx)
                        for (int cy = -1; cy <= 1 && !hit; ++cy)
                            if (const auto it = metro_at.find({c.first + cx, c.second + cy}); it != metro_at.end())
                                for (const int j : it->second)
                                    if (const auto& t = metro_pts[static_cast<std::size_t>(j)]; len(t.p - a) < 4.5 && t.z < z + kWayHigh + 0.4 && t.z + kHigh > z - 0.4) hit = true;
                }
                if (!hit && l - 20 * dot(w, o) < cost) cost = l - 20 * dot(w, o), best = static_cast<int>(i);
            }
            if (best < 0) {
                log::info("routegen: metro: no way in to " + H.name + " from a mouth " + std::to_string(len(M.p - O)) + " m off: another tunnel is between them, or it is on the wrong side");
                continue;
            }
            auto& door = doors[static_cast<std::size_t>(best)];
            door.used = true, M.door = best;
            const V2d p = world(door.p.x, door.p.y), o = X * door.out.x + D * door.out.y;
            build_metro_way({p, p + o * 3.0, before, foot}, M, z, rise, "subte_" + std::to_string(number) + "_" + std::to_string(mi), latin, moving, steps, keep);
            walk(p - o * 2.2, p + o * 3.0, z, z), walk(p + o * 3.0, before, z, z), walk(before, foot, z, z);
            walk(foot - right_of(M.u) * 0.7, M.p - right_of(M.u) * 0.7, z, z + rise);
        }
        // its walls, open where a way begins
        const std::array<V2d, 4> q{V2d{x0, y0}, V2d{x1, y0}, V2d{x1, y1}, V2d{x0, y1}};
        for (std::size_t i = 0; i < 4; ++i) {
            const V2d a = q[i], b = q[(i + 1) % 4], d = norm(b - a), in{-d.y, d.x}; // (round it counterclockwise: the inside on the left)
            const V2d see = X * in.x + D * in.y;
            double from = 0;
            const double l = len(b - a);
            std::vector<double> cuts;
            for (const auto& w : doors)
                if (w.used && std::fabs(cross(d, w.p - a)) < 0.05 && dot(w.p - a, d) > 0 && dot(w.p - a, d) < l) cuts.push_back(dot(w.p - a, d));
            std::sort(cuts.begin(), cuts.end());
            const auto piece = [&](double s0, double s1, double z0, double z1) {
                const V2d e = a + d * s0, f = a + d * s1;
                if (s1 > s0 + 0.01) m.wall(here(e.x, e.y), here(f.x, f.y), z0, z1, see, tile, kTile);
            };
            for (const double c : cuts) piece(from, c - kWayHalf, zf, zc), piece(c - kWayHalf, c + kWayHalf, zf + kWayHigh, zc), from = c + kWayHalf;
            piece(from, l, zf, zc);
        }
    }
    const std::string stem = "subte_estacion_" + std::to_string(number) + "_" + file_stem(latin, 20);
    if (metro::write_deep_sco(sco_dir, stem, std::move(m.m))) keep(stem, O, H.z, 0, false);
    // who waits, and where one walks
    for (const auto& s : slabs)
        for (std::size_t k = 1; k + 1 < K; ++k) {
            const auto& r = rows[k];
            if (std::fabs(r.s) < run / 2 + 2) continue;
            const double c = (left_of(s, r) + right_end(s, r)) / 2;
            if ((k + static_cast<std::size_t>(s.from + 2)) % 3 == 0) H.people.push_back({r.at.p + right_of(r.at.d) * (c + (s.from < 0 ? 0.6 : s.to < 0 ? -0.6 : (k % 2 ? 0.9 : -0.9))), heading_of(right_of(r.at.d) * (s.to < 0 ? -1.0 : s.from < 0 ? 1.0 : k % 2 ? 1.0 : -1.0))});
        }
}

// From the hall to the street: a passage with corners (w), the stairs, and the way in with its hole in the ground.
void Gen::build_metro_way(const std::vector<V2d>& w, const MetroMouth& M, double z, double rise, const std::string& stem, const std::string& name, const MetroMoving& moving, const MetroSteps& steps, const MetroKeep& keep) {
    constexpr double kTile = 1 / 2.4;
    { // the passage
        const V2d O = w[0];
        TileKey k;
        fr.tile_of(O, k.first, k.second);
        const double sc = fr.scale(k.second);
        Mesher m;
        const int tile = m.mat("f4_subte_azulejo.dds"), floor_ = m.mat("f4_subte_anden.dds"), roof = m.mat("f4_subte_techo.dds");
        std::vector<std::array<V2d, 2>> side; // its left and its right at each corner
        for (std::size_t i = 0; i < w.size(); ++i) {
            const V2d a = i ? norm(w[i] - w[i - 1]) : norm(w[1] - w[0]), b = i + 1 < w.size() ? norm(w[i + 1] - w[i]) : a, t = norm(a + b);
            const double k2 = kWayHalf / (std::max)(0.45, dot(t, a));
            side.push_back({(w[i] - right_of(t) * k2 - O) * sc, (w[i] + right_of(t) * k2 - O) * sc});
        }
        double run = 0;
        for (std::size_t i = 0; i + 1 < w.size(); ++i) {
            const double l = len(w[i + 1] - w[i]);
            const auto &a = side[i], &b = side[i + 1];
            const V2d r = right_of(norm(w[i + 1] - w[i]));
            for (const bool up : {true, false}) { // (its pictures run along it)
                const double h = up ? 0.0 : kWayHigh, per = up ? 1 / 1.2 : kTile;
                m.quad({Mesher::P3{a[0].x, a[0].y, h}, {a[1].x, a[1].y, h}, {b[1].x, b[1].y, h}, {b[0].x, b[0].y, h}}, {0, 0, up ? 1.0 : -1.0}, up ? floor_ : roof,
                       {{{0, run * per}, {2 * kWayHalf * per, run * per}, {2 * kWayHalf * per, (run + l) * per}, {0, (run + l) * per}}});
            }
            m.wall(a[0], b[0], 0, kWayHigh, r, tile, kTile, run * kTile), m.wall(a[1], b[1], 0, kWayHigh, r * -1.0, tile, kTile, run * kTile);
            run += l;
        }
        if (metro::write_deep_sco(sco_dir, stem + "_paso", std::move(m.m))) keep(stem + "_paso", O, z, 0, false);
    }
    { // the stairs and the way in: its own axes, y the way up, its origin where one comes out
        TileKey k;
        fr.tile_of(M.p, k.first, k.second);
        const double sc = fr.scale(k.second), far_ = rise / kStairs, over = kWayHigh / kStairs; // (from there on the ground is open)
        const double hw = kWayHalf, top = 1.0, hole = (std::min)(over, kMouthLong);
        Mesher m;
        const int tile = m.mat("f4_subte_azulejo.dds"), roof = m.mat("f4_subte_techo.dds"), stone = m.mat("f4_hormigon.bmp"), metal = m.mat("f4_subte_metal.dds"), dark = m.mat("f4_subte_oscuro.dds");
        const auto P = [&](double x, double y) { return V2d{x * sc, y * sc}; };
        const auto h = [&](double y) { return y * kStairs; }; // (negative: under the street)
        for (const double sd : {-1.0, 1.0}) {
            const auto part = [&](double ya, double yb, double za, double zb) { // the wall from the stairs up to za, zb
                const V2d a = P(sd * hw, ya), b = P(sd * hw, yb);
                m.quad({Mesher::P3{a.x, a.y, h(ya) - 0.3}, {b.x, b.y, h(yb) - 0.3}, {b.x, b.y, zb}, {a.x, a.y, za}}, {-sd, 0, 0}, tile,
                       {{{ya * kTile, 1 - (h(ya) - 0.3) * kTile}, {yb * kTile, 1 - (h(yb) - 0.3) * kTile}, {yb * kTile, 1 - zb * kTile}, {ya * kTile, 1 - za * kTile}}});
            };
            part(-far_, -hole, h(-far_) + kWayHigh, h(-hole) + kWayHigh);
            part(-hole, 0, top, top);
            m.wall(P(sd * (hw + 0.18), -hole - 0.18), P(sd * (hw + 0.18), 0), -0.6, top, {sd, 0}, stone, 0.25);
            m.flat({P(sd * hw, -hole - 0.18), P(sd * (hw + 0.18), -hole - 0.18), P(sd * (hw + 0.18), 0), P(sd * hw, 0)}, top, true, stone, 0.25);
            m.wall(P(sd * hw, 0), P(sd * (hw + 0.18), 0), -0.6, top, {0, 1}, stone, 0.25);
            m.quad({Mesher::P3{P(sd * (hw - 0.08), -far_).x, -far_ * sc, h(-far_) + 0.95}, {P(sd * (hw - 0.03), -far_).x, -far_ * sc, h(-far_) + 0.95}, {P(sd * (hw - 0.03), 0).x, 0, 0.95}, {P(sd * (hw - 0.08), 0).x, 0, 0.95}}, {0, 0, 1}, metal, {{{0, 0}, {0.1, 0}, {0.1, far_}, {0, far_}}});
        }
        // the slanting ceiling, the slab under the stairs, the wall at the back of the hole
        const V2d a0 = P(-hw, -far_), a1 = P(hw, -far_), b0 = P(-hw, -hole), b1 = P(hw, -hole), c0 = P(-hw, 0), c1 = P(hw, 0);
        const double s0 = far_ / std::cos(std::atan(kStairs)), s1 = hole / std::cos(std::atan(kStairs));
        m.quad({Mesher::P3{a0.x, a0.y, h(-far_) + kWayHigh}, {a1.x, a1.y, h(-far_) + kWayHigh}, {b1.x, b1.y, h(-hole) + kWayHigh}, {b0.x, b0.y, h(-hole) + kWayHigh}}, {0, 0, -1}, roof, {{{0, 0}, {2 * hw * kTile, 0}, {2 * hw * kTile, (s0 - s1) * kTile}, {0, (s0 - s1) * kTile}}});
        m.quad({Mesher::P3{a0.x, a0.y, h(-far_) - 0.28}, {a1.x, a1.y, h(-far_) - 0.28}, {c1.x, c1.y, -0.28}, {c0.x, c0.y, -0.28}}, {0, 0, 1}, dark, {{{0, 0}, {1, 0}, {1, far_}, {0, far_}}});
        m.wall(b0, b1, h(-hole) + kWayHigh, top, {0, 1}, tile, kTile);
        m.wall(P(-hw - 0.18, -hole - 0.18), P(hw + 0.18, -hole - 0.18), -0.6, top, {0, -1}, stone, 0.25);
        m.flat({P(-hw, -hole - 0.18), P(hw, -hole - 0.18), P(hw, -hole), P(-hw, -hole)}, top, true, stone, 0.25);
        m.flat({P(-hw - 0.18, -0.02), P(hw + 0.18, -0.02), P(hw + 0.18, 1.2), P(-hw - 0.18, 1.2)}, 0.02, true, stone, 0.25);
        // its sign: a post with the M, the station's name on the back wall and over it
        const int sign = m.mat("f4_subte_cartel.dds");
        const V2d post = P(hw + 0.09, -0.25);
        m.box(post, {0, 1}, 0.05, 0.05, top, 3.0, metal, 1);
        for (const double see : {-1.0, 1.0}) {
            const double y = post.y + see * 0.06;
            const double x0 = post.x - see * -0.45, x1 = post.x + see * -0.45;
            m.quad({Mesher::P3{x0, y, 2.6}, {x1, y, 2.6}, {x1, y, 3.5}, {x0, y, 3.5}}, {0, see, 0}, sign, {{{0, 1}, {1, 1}, {1, 0}, {0, 0}}});
        }
        const std::string tex = mark_file(board_places, name, 2.8, 0.55);
        std::error_code ec;
        if (fs::exists(sco_dir / "texture" / tex, ec)) {
            const int board = m.mat(tex);
            m.quad({Mesher::P3{P(1.4, 0).x, b0.y + 0.02, 0.2}, {P(-1.4, 0).x, b0.y + 0.02, 0.2}, {P(-1.4, 0).x, b0.y + 0.02, 0.75}, {P(1.4, 0).x, b0.y + 0.02, 0.75}}, {0, 1, 0}, board, {{{0, 1}, {1, 1}, {1, 0}, {0, 0}}});
        }
        steps(m, P(-0.72, -far_), {0, 1}, 0.70, -rise, rise, sc);
        const std::vector<std::array<double, 3>> cut{{P(-hw - 0.08, 0).x, P(0, -hole - 0.08).y, -0.03}, {P(hw + 0.08, 0).x, P(0, -hole - 0.08).y, -0.03}, {P(hw + 0.08, 0).x, P(0, 0.05).y, -0.03}, {P(-hw - 0.08, 0).x, P(0, 0.05).y, -0.03}};
        if (metro::write_deep_sco(sco_dir, stem + "_boca", std::move(m.m), cut)) keep(stem + "_boca", M.p, z + rise, heading_of(M.u), true);
        moving(M.p - M.u * far_ + right_of(M.u) * 0.72, M.u, z, rise, true);
    }
}

void Gen::add_metro(map::MapTileData& t) {
    const TileKey k{t.grid_x, t.grid_y};
    if (const auto it = metro_things.find(k); it != metro_things.end())
        for (const auto& q : it->second) {
            put(t, sco_dir / (q.stem + ".sco"), q.p, q.z, q.heading, {}, 0, true);
            t.objects.back().align_terrain = q.cuts;
        }
    const auto gen = opt.omsi_root / "Sceneryobjects" / "Generic";
    const auto mine = [&](V2d p) {
        TileKey q;
        fr.tile_of(p, q.first, q.second);
        return q == k;
    };
    for (const auto& s : metro_stops)
        if (mine(s.at.p)) put(t, gen / "bus_stop.sco", s.at.p, s.at.z, heading_of(s.at.d), {game_name(s.name), "20", "0", "20", "30", "", ""}, 0, true, s.id);
    for (const auto& H : metro_halls)
        for (const auto& [p, h] : H.people)
            if (mine(p)) put(t, gen / "people_standing_small.sco", p, H.z + kPlatform, h, {}, 0, true);
    for (const auto& e : metro_walks)
        if (mine(e.pieces[0].p)) {
            auto s = inst_in(e, 0, k);
            s.sli_path = lib_dir / "f4_subte_paso.sli";
            s.path_rules.clear();
            t.splines.push_back(std::move(s));
        }
}

// The stations a way over the tracks passes, in order: which entry of its track (from 1), how far in it, along the whole.
std::vector<Gen::MetroCall> Gen::metro_calls(const std::vector<std::pair<std::size_t, bool>>& way) const {
    std::vector<MetroCall> out;
    int entry = 0;
    double total = 0;
    for (const auto& [t, fwd] : way) {
        const auto& r = tracks[t];
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i) {
            const auto& pc = r.e.pieces[fwd ? i : r.e.pieces.size() - 1 - i];
            ++entry;
            for (std::size_t s = 0; r.deep && s < metro_stops.size(); ++s) {
                const auto& q = metro_stops[s];
                const double at = q.s - r.from - pc.s0;
                if (q.edge != r.edge || q.fwd != fwd || at < 0 || at >= pc.length) continue;
                const double in = fwd ? at : pc.length - at;
                out.push_back({s, entry, in, total + in});
            }
            total += pc.length;
        }
    }
    std::sort(out.begin(), out.end(), [](const MetroCall& a, const MetroCall& b) { return a.total < b.total; });
    return out;
}

// From metres q along r (as it is driven) to where the train's front halts in the station there; 1e9: there is none.
double Gen::metro_halt(const Rail& r, bool fwd, double q) const {
    const double s = r.from + (fwd ? q : r.e.length - q);
    for (const auto& H : metro_halls)
        for (const auto& t : H.tracks) {
            const double lo = (std::min)(t.a, t.b), hi = (std::max)(t.a, t.b);
            if (t.edge == r.edge && s > lo - 60 && s < hi + 60) return fwd ? hi - 5 - s : s - lo - 5;
        }
    return 1e9;
}

void Gen::write_metro_splines() {
    std::set<std::string> made_;
    bool any = false;
    for (const auto& r : tracks)
        for (const auto& s : r.sections) any = true, made_.insert(metro::section_file(s)).second ? (void)metro::write_section(lib_dir, s) : void();
    if (!any) return;
    (void)metro::write_walkway(lib_dir), (void)metro::write_textures(lib_dir / "texture"), (void)write_rails(lib_dir);
    double m = 0;
    for (const auto& r : tracks) m += r.deep ? r.e.length : 0;
    char b[160];
    std::snprintf(b, sizeof(b), tr_lit("Subte: %.1f km de túneles, %d estaciones"), m / 1000, static_cast<int>(metro_halls.size()));
    job.note(b);
    log::info("routegen: metro: " + std::to_string(static_cast<int>(m)) + " m of tunnel, " + std::to_string(made_.size()) + " kinds of it");
}
