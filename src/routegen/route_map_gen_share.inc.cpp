// Part of route_map_gen.cpp: crossings that are alike share one object (.sco). A street's last metres are bent by a few
// centimetres where that makes its crossing the very same as another one, turned.

// Moves an edge's end to p (dir: along the edge there; z, slope: likewise); its last stretch bends over to it.
bool Gen::move_end(Edge& e, bool b, V2d p, V2d dir, double z, double slope) {
    if (e.pieces.empty() || e.length < 14) return false;
    const double L = e.length, reach = (std::min)(20.0, L * 0.5);
    // the place it joins the old line again: its pose there, height and slope
    const double at = b ? L - reach : reach;
    std::size_t ip = 0;
    for (std::size_t i = 0; i < e.pieces.size(); ++i)
        if (e.pieces[i].s0 <= at) ip = i;
    const Spot j = spot(e, at);
    const auto slope_at = [&](double s) {
        const auto& pc = e.pieces[ip];
        const double l = (std::max)(pc.length, 1e-6), t = (std::clamp)((s - pc.s0) / l, 0.0, 1.0), m0 = pc.g0 * l, m1 = pc.g1 * l, dz = pc.z1 - pc.z;
        return (m0 + 2 * (3 * dz - 2 * m0 - m1) * t + 3 * (m0 + m1 - 2 * dz) * t * t) / l;
    };
    const double gj = slope_at(at);
    Arc arc[2];
    if (!(b ? biarc(j.p, j.d, p, dir, arc[0], arc[1]) : biarc(p, dir, j.p, j.d, arc[0], arc[1]))) return false;
    const double l = arc[0].len + arc[1].len;
    if (l > reach + 6 || l < 4) return false;
    for (const auto& a : arc)
        if (a.r != 0 && std::fabs(a.r) < 25) return false; // (no kink for the sake of it)
    const double za = b ? j.z : z, zb = b ? z : j.z, m0 = (b ? gj : slope) * l, m1 = (b ? slope : gj) * l, dz = zb - za;
    std::vector<Piece> bend;
    double s = 0;
    for (const auto& a : arc) {
        if (a.len < 0.05) continue;
        const auto zz = [&](double x) {
            const double t = (std::clamp)(x / l, 0.0, 1.0);
            return za + m0 * t + (3 * dz - 2 * m0 - m1) * t * t + (m0 + m1 - 2 * dz) * t * t * t;
        };
        const auto gg = [&](double x) {
            const double t = (std::clamp)(x / l, 0.0, 1.0);
            return (m0 + 2 * (3 * dz - 2 * m0 - m1) * t + 3 * (m0 + m1 - 2 * dz) * t * t) / l;
        };
        Piece pc;
        pc.p = a.p;
        pc.heading = heading_of(a.d);
        pc.length = a.len;
        pc.radius = a.r;
        pc.z = zz(s), pc.g0 = gg(s);
        s += a.len;
        pc.z1 = zz(s), pc.g1 = gg(s);
        bend.push_back(pc);
    }
    if (bend.empty()) return false;
    // what is left of the piece it joins
    Piece rest = e.pieces[ip];
    const double x = at - rest.s0;
    std::vector<Piece> all;
    if (b) {
        all.assign(e.pieces.begin(), e.pieces.begin() + static_cast<std::ptrdiff_t>(ip));
        if (x > 0.05) rest.length = x, rest.z1 = j.z, rest.g1 = gj, all.push_back(rest);
        all.insert(all.end(), bend.begin(), bend.end());
    } else {
        all = bend;
        if (rest.length - x > 0.05) {
            rest.p = j.p, rest.heading = heading_of(j.d), rest.length -= x, rest.z = j.z, rest.g0 = gj;
            all.push_back(rest);
        }
        all.insert(all.end(), e.pieces.begin() + static_cast<std::ptrdiff_t>(ip) + 1, e.pieces.end());
    }
    (b ? e.cut_b : e.cut_a) += reach - l;
    e.pieces = std::move(all);
    s = 0;
    for (auto& pc : e.pieces) pc.s0 = s, s += pc.length;
    e.length = s;
    e.line.clear();
    for (const auto& pc : e.pieces) {
        const int n = pc.radius != 0 ? (std::max)(2, static_cast<int>(pc.length / 3)) : 1;
        for (int i = 0; i < n; ++i) e.line.push_back(spot(e, pc.s0 + pc.length * i / n).p);
    }
    e.line.push_back(spot(e, e.length).p);
    return true;
}

void Gen::share_crossings() {
    share.assign(net.clusters.size(), {});
    groups.clear();
    struct End {
        int edge;
        bool b;
        V2d p, d; // from the crossing's middle, looking out
        double z, g;
        std::string kind;
    };
    struct Lead {
        int group;
        std::vector<End> v;
        std::vector<char> turn;
    };
    std::map<std::string, std::vector<Lead>> known;
    const auto ends_of = [&](int ci, std::vector<End>& v, std::vector<char>& turn) {
        const auto& c = net.clusters[static_cast<std::size_t>(ci)];
        if (!case_dir.empty()) return false; // (tests: each one on its own, to look at all of them)
        if (c.mid || (static_cast<std::size_t>(ci) < axes.size() && !axes[static_cast<std::size_t>(ci)].empty())) return false; // (its lights are its own)
        if (c.joint || c.round || c.mini || c.nodes.size() != 1 || c.edges.size() < 2 || std::fabs(c.lift) > 0.05) return false;
        if (!mapped_islands(ci).empty()) return false; // (they are its own)
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty() || e.a == e.b || e.bridge || e.tunnel || e.length < 14) return false;
            const bool b = e.b == ci;
            const double r = (std::min)(20.0, e.length * 0.5);
            for (const auto& pc : e.pieces)
                if (pc.kind && (b ? pc.s0 + pc.length > e.length - r : pc.s0 < r)) return false;
            const auto& pc = b ? e.pieces.back() : e.pieces.front();
            const Spot s = spot(e, b ? e.length : 0.0);
            End x{ei, b, s.p - c.c, b ? s.d * -1.0 : s.d, s.z, b ? -pc.g1 : pc.g0, plain_stem(e.cls) + (b ? "<" : ">")};
            for (const auto m : turn_lanes(e, !b, left_hand)) x.kind += std::to_string(m) + ",";
            x.kind += zebra_on(ci, ei) ? "z" : "-";
            v.push_back(std::move(x));
        }
        std::sort(v.begin(), v.end(), [](const End& a, const End& b) { return heading_of(a.d) < heading_of(b.d); });
        const auto may = allowed_turns(net, ci, inner[static_cast<std::size_t>(ci)], turns);
        for (const auto& a : v)
            for (const auto& b : v) turn.push_back(may.count({a.edge * 2 + a.b, b.edge * 2 + b.b}) > 0);
        return true;
    };
    int can = 0, shared = 0;
    double most = 0;
    int why[8] = {}; // of those left alone: no other of its kind, turns, angle, side, out, height, slope; not plain
    for (std::size_t c = 0; c < net.clusters.size(); ++c) {
        const int ci = static_cast<int>(c);
        std::vector<End> v;
        std::vector<char> turn;
        if (!ends_of(ci, v, turn)) {
            why[7] += !net.clusters[c].joint;
            continue;
        }
        ++can;
        const std::size_t n = v.size();
        std::vector<std::string> ks;
        for (const auto& x : v) ks.push_back(x.kind);
        std::sort(ks.begin(), ks.end());
        std::string key = net.clusters[c].signals ? "L" : "-";
        const auto look = cross_look(ci); // (the object has one asphalt and one sidewalk)
        key += std::to_string(look.first) + "." + std::to_string(look.second) + (yellow_box(ci) ? "y|" : "|");
        if (const auto it = corner_r.find(net.clusters[c].nodes[0]); it != corner_r.end()) key += "r" + std::to_string(static_cast<int>(it->second * 10)) + "|"; // (one node: ends_of)
        for (const auto& k : ks) key += k + "|";
        auto& leads = known[key];
        struct Fit {
            const Lead* lead = nullptr;
            std::size_t turn = 0; // the lead's street i is v[(i + turn) % n]
            double rot = 0, dz = 0, cost = 1e9;
            V2d t;
        } best;
        int reason = 0; // the farthest any got
        for (const auto& L : leads)
            for (std::size_t k = 0; k < n; ++k) {
                bool same = true;
                double sn = 0, cs = 0;
                for (std::size_t i = 0; i < n && same; ++i) {
                    same = L.v[i].kind == v[(i + k) % n].kind;
                    for (std::size_t q = 0; q < n && same; ++q) same = L.turn[i * n + q] == turn[((i + k) % n) * n + (q + k) % n];
                    const V2d a = L.v[i].d, b = v[(i + k) % n].d;
                    cs += dot(a, b), sn += cross(a, b); // (anticlockwise)
                }
                if (!same) continue;
                reason = (std::max)(reason, 2);
                const double th = std::atan2(sn, cs), co = std::cos(th), si = std::sin(th);
                const auto R = [&](V2d q) { return V2d{q.x * co - q.y * si, q.x * si + q.y * co}; };
                // where its middle comes to lie: each street on its own line, and a little for how far out they start
                double a11 = 0, a12 = 0, a22 = 0, b1 = 0, b2 = 0, dz = 0;
                bool ok = true;
                for (std::size_t i = 0; i < n; ++i) {
                    const auto& x = v[(i + k) % n];
                    const V2d D = R(L.v[i].d), u = x.p - R(L.v[i].p), N = right_of(D);
                    ok = ok && dot(D, x.d) > 0.9969; // 4.5 degrees
                    for (const auto& [w, h] : {std::pair{N, 1.0}, std::pair{D, 0.02}}) {
                        const double f = dot(u, w) * h;
                        a11 += h * w.x * w.x, a12 += h * w.x * w.y, a22 += h * w.y * w.y;
                        b1 += f * w.x, b2 += f * w.y;
                    }
                    dz += (x.z - L.v[i].z) / static_cast<double>(n);
                }
                const double det = a11 * a22 - a12 * a12;
                if (!ok || det < 1e-9) continue;
                reason = (std::max)(reason, 3);
                const V2d t{(b1 * a22 - b2 * a12) / det, (a11 * b2 - a12 * b1) / det};
                double cost = 0;
                for (std::size_t i = 0; i < n && ok; ++i) {
                    const auto& x = v[(i + k) % n];
                    const V2d D = R(L.v[i].d), u = x.p - R(L.v[i].p) - t;
                    const double side = std::fabs(cross(D, u)), out = dot(D, u), h = std::fabs(x.z - L.v[i].z - dz), g = std::fabs(x.g - L.v[i].g);
                    if (side < 0.5) reason = (std::max)(reason, out >= 1.5 || out <= -4.0 ? 4 : h >= 0.3 ? 5 : g >= 0.03 ? 6 : 3);
                    ok = side < 0.5 && out < 1.5 && out > -4.0 && h < 0.3 && g < 0.03;
                    cost += side * 4 + std::fabs(out) * 0.3 + h * 6 + g * 60 + (1 - dot(D, x.d)) * 600;
                }
                if (ok && cost < best.cost) best = {&L, k, th, dz, cost, t};
            }
        const auto alone = [&] {
            const int g = static_cast<int>(groups.size());
            groups.emplace_back();
            groups.back().lead = ci;
            for (const auto& x : v) groups.back().ends.push_back({x.edge, x.b});
            share[c].group = g;
            leads.push_back({g, v, turn});
        };
        if (!best.lead) {
            ++why[reason == 0 && !leads.empty() ? 1 : reason];
            alone();
            continue;
        }
        const auto L = *best.lead;
        const double co = std::cos(best.rot), si = std::sin(best.rot);
        const auto R = [&](V2d q) { return V2d{q.x * co - q.y * si, q.x * si + q.y * co}; };
        std::vector<Edge> old;
        for (const auto& x : v) old.push_back(net.edges[static_cast<std::size_t>(x.edge)]);
        bool ok = true;
        for (std::size_t i = 0; i < n && ok; ++i) {
            const auto& x = v[(i + best.turn) % n];
            const V2d P = net.clusters[c].c + best.t + R(L.v[i].p), D = R(L.v[i].d);
            most = (std::max)(most, std::fabs(cross(D, x.p + net.clusters[c].c - P)));
            ok = move_end(net.edges[static_cast<std::size_t>(x.edge)], x.b, P, x.b ? D * -1.0 : D, L.v[i].z + best.dz, x.b ? -L.v[i].g : L.v[i].g);
        }
        if (!ok) {
            for (std::size_t i = 0; i < n; ++i) net.edges[static_cast<std::size_t>(v[i].edge)] = old[i];
            alone();
            continue;
        }
        auto& s = share[c];
        s.group = L.group;
        s.rot = best.rot;
        s.t = best.t;
        s.dz = best.dz;
        for (std::size_t i = 0; i < n; ++i) s.ends.push_back({v[(i + best.turn) % n].edge, v[(i + best.turn) % n].b});
        ++groups[static_cast<std::size_t>(L.group)].users;
        ++shared;
    }
    log::info("routegen: crossings alike: " + std::to_string(shared) + " of " + std::to_string(can) + " plain ones use another's object (" +
              std::to_string(groups.size()) + " kinds; left alone: first of its kind " + std::to_string(why[0]) + ", turns " + std::to_string(why[1]) + ", angle " + std::to_string(why[2]) +
              ", side " + std::to_string(why[3]) + ", out " + std::to_string(why[4]) + ", height " + std::to_string(why[5]) + ", slope " + std::to_string(why[6]) + "; not plain " + std::to_string(why[7]) + "), streets moved " + std::to_string(most) + " m at most");
}

// A crossing's result as another crossing has it: turned, moved, with that one's streets.
editor::JunctionResult Gen::as_member(const Group& g, const Share& s) const {
    editor::JunctionResult r;
    r.arms = g.r.arms;
    r.paths = g.r.paths;
    r.signals = g.r.signals;
    r.looks = g.r.looks;
    r.islands = g.r.islands;
    const double co = std::cos(s.rot), si = std::sin(s.rot);
    const float turn = static_cast<float>(-s.rot * 180.0 / kPi); // (headings go clockwise)
    const auto put = [&](float& x, float& y, bool move) {
        const double a = x * co - y * si, b = x * si + y * co;
        x = static_cast<float>(a + (move ? s.t.x : 0)), y = static_cast<float>(b + (move ? s.t.y : 0));
    };
    std::map<std::int32_t, std::int32_t> id{{0, 0}};
    const auto end_id = [&](std::pair<int, bool> q) {
        const auto& e = net.edges[static_cast<std::size_t>(q.first)];
        return q.second ? e.pieces.back().id : e.pieces.front().id;
    };
    for (std::size_t i = 0; i < g.ends.size() && i < s.ends.size(); ++i) id[end_id(g.ends[i])] = end_id(s.ends[i]);
    const auto now = [&](std::int32_t& v) {
        if (const auto it = id.find(v); it != id.end()) v = it->second;
    };
    r.cx = g.r.cx, r.cy = g.r.cy;
    put(r.cx, r.cy, true);
    r.cz = g.r.cz + static_cast<float>(s.dz);
    for (auto& p : r.paths) {
        put(p.x, p.y, false);
        p.heading_deg += turn;
        now(p.from_spline), now(p.to_spline), now(p.src_from_spline), now(p.src_to_spline);
    }
    for (auto& a : r.arms) {
        now(a.spline_id);
        for (auto& m : a.member_ids) now(m);
        for (auto& l : a.lanes) now(l.spline_id);
        put(a.mouth_x, a.mouth_y, true);
        put(a.dir_x, a.dir_y, false);
    }
    for (auto& p : r.signals.poles) {
        put(p.x, p.y, true);
        p.z += static_cast<float>(s.dz);
        p.heading_deg += turn;
    }
    for (auto& i : r.islands)
        for (std::size_t k = 0; k < i.x.size(); ++k) put(i.x[k], i.y[k], true);
    for (auto& l : r.looks) put(l.x, l.y, true), l.z += static_cast<float>(s.dz), l.heading_deg += turn;
    return r;
}
