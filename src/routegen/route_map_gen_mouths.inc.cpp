// Part of route_map_gen.cpp: how far from a crossing its streets stop. build_network leaves what their kerbs and corners
// need; where a turn is then too sharp for a bus, a lane goes over a kerb or some street is lost, the crossing is tried with
// its mouths further out or further in, all of them or one by one, and is given the ones that do best (CrossFlaws says how
// well; streets that then lie over each other count against it).

// The photo round a crossing, in its own coordinates; empty where there is none.
SeenAt Gen::photo_at(V2d mid) {
    if (!opt.aerials || !has_aerial(mid)) return {};
    auto close = std::make_shared<std::vector<std::pair<TileKey, Photo>>>();
    for (const V2d o : {V2d{0, 0}, V2d{-60, -60}, V2d{60, -60}, V2d{-60, 60}, V2d{60, 60}}) {
        TileKey k;
        fr.tile_of(mid + o, k.first, k.second);
        if (std::none_of(close->begin(), close->end(), [&](const auto& q) { return q.first == k; }))
            if (auto im = close_photo(k); im && im->ok()) close->push_back({k, std::move(im)});
    }
    return [this, close, mid](V2d q) {
        q = q + mid;
        TileKey k;
        double lx = 0, ly = 0;
        fr.tile_of(q, k.first, k.second, &lx, &ly);
        for (const auto& [tk, im] : *close) {
            if (tk != k) continue;
            const double size = fr.tile_span();
            return im->at(static_cast<int>(lx / size * im->w), static_cast<int>((1.0 - ly / size) * im->h));
        }
        return color(q, 0);
    };
}

// d metres off an edge's end (b: its last one), as it is laid, or more of it (d < 0, along its mapped line); the piece at the
// mouth keeps its number.
void Gen::shorten(Edge& e, bool b, double d) {
    if (d == 0 || e.pieces.empty() || e.length < d + 1) return;
    if (d < 0) {
        double& cut = b ? e.cut_b : e.cut_a;
        const double to = (std::max)(1.0, cut + d), more = cut - to;
        if (more < 0.3) return;
        const auto on_map = [&](double q) { // q metres from that end
            const std::size_t n = e.pts.size();
            const auto P = [&](std::size_t i) { return e.pts[b ? n - 1 - i : i]; };
            for (std::size_t i = 1; i < n; ++i) {
                const double l = len(P(i) - P(i - 1));
                if (q <= l || i + 1 == n) return P(i - 1) + (P(i) - P(i - 1)) * (l > 1e-9 ? q / l : 0.0);
                q -= l;
            }
            return P(0);
        };
        const V2d mouth = spot(e, b ? e.length : 0.0).p;
        // (two straight ones: the last few metres as the street heads there, the rest)
        const double split = more > 7 ? to + 5 : 0;
        std::vector<V2d> line{on_map(to)};
        if (split > 0) line.push_back(on_map(split));
        line.push_back(mouth);
        Piece at = b ? e.pieces.back() : e.pieces.front();
        const auto id = at.id;
        const double rise = b ? at.g1 : -at.g0; // (going in)
        double z = b ? at.z1 : at.z;
        for (std::size_t i = line.size() - 1; i-- > 0;) {
            const double l = len(line[i] - line[i + 1]);
            if (l < 0.05) continue;
            Piece k;
            k.p = b ? line[i + 1] : line[i];
            k.heading = heading_of(b ? line[i] - line[i + 1] : line[i + 1] - line[i]);
            k.length = l, k.kind = at.kind, k.lift = at.lift, k.id = id;
            k.g0 = k.g1 = b ? rise : -rise;
            (b ? k.z : k.z1) = z;
            z += rise * l;
            (b ? k.z1 : k.z) = z;
            if (b) k.s0 = e.length, e.pieces.push_back(k);
            else {
                for (auto& q : e.pieces) q.s0 += l;
                e.pieces.insert(e.pieces.begin(), k);
            }
            e.length += l;
        }
        cut = to;
        return;
    }
    const double at = b ? e.length - d : d;
    const Spot s = spot(e, at), p = spot(e, at - 0.5), q = spot(e, at + 0.5);
    const double slope = q.z - p.z;
    auto& v = e.pieces;
    const auto id = b ? v.back().id : v.front().id;
    if (b) {
        while (v.size() > 1 && v.back().s0 > at - 0.01) v.pop_back();
        auto& k = v.back();
        k.length = at - k.s0, k.z1 = s.z, k.g1 = slope, k.id = id;
    } else {
        std::size_t n = 0;
        while (n + 1 < v.size() && v[n + 1].s0 < at + 0.01) ++n;
        v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n));
        auto& k = v.front();
        k.length -= at - k.s0, k.p = s.p, k.heading = heading_of(s.d), k.z = s.z, k.g0 = slope, k.s0 = at, k.id = id;
        for (auto& r : v) r.s0 -= at;
    }
    e.length -= d;
    (b ? e.cut_b : e.cut_a) += d;
}

// A street that ends nowhere, d metres longer at that end (b: its last one).
void Gen::stretch(Edge& e, bool b, double d) {
    if (d <= 0 || e.pts.size() < 2) return;
    V2d &end = b ? e.pts.back() : e.pts.front(), was = end;
    const V2d on = norm(end - (b ? e.pts[e.pts.size() - 2] : e.pts[1]));
    end = end + on * d;
    if (e.pieces.empty()) return;
    Piece k = b ? e.pieces.back() : e.pieces.front();
    k.p = b ? was : end, k.heading = heading_of(b ? on : on * -1.0), k.length = d, k.radius = 0;
    const double slope = b ? k.g1 : k.g0;
    k.z = b ? k.z1 : k.z - slope * d, k.z1 = k.z + slope * d, k.g0 = k.g1 = slope;
    if (b) k.s0 = e.length, e.pieces.push_back(k);
    else {
        for (auto& q : e.pieces) q.s0 += d;
        k.s0 = 0;
        e.pieces.insert(e.pieces.begin(), k);
    }
    e.length += d;
}

std::pair<std::int64_t, std::int64_t> Gen::mouth_key(const Edge& e, bool b) {
    return b ? std::pair{e.osm.back(), e.osm[e.osm.size() - 2]} : std::pair{e.osm.front(), e.osm[1]};
}

namespace {
constexpr double kLeast = 1.5;   // of a street between two crossings, m
constexpr double kStretch = 5.0; // a street that ends nowhere may go on this much

// Is q on the carriageway of a street inside the crossing, other than the one whose mouth is there?
bool on_another(V2d q, V2d mouth, const std::vector<editor::JunctionWay>& ways) {
    for (const auto& w : ways) {
        const std::size_t n = (std::min)(w.x.size(), w.y.size());
        if (w.loose || n < 2 || len(V2d{w.x[0], w.y[0]} - mouth) < 1.6 || len(V2d{w.x[n - 1], w.y[n - 1]} - mouth) < 1.6) continue; // (its own goes on a metre past it)
        for (std::size_t i = 1; i < n; ++i) {
            const V2d a{w.x[i - 1], w.y[i - 1]}, d = V2d{w.x[i], w.y[i]} - a;
            const double l = len(d);
            if (l < 1e-6) continue;
            const V2d u = d * (1.0 / l);
            const double s = dot(q - a, u);
            if (s > -0.3 && s < l + 0.3 && std::fabs(dot(q - a, right_of(u))) < w.half) return true; // (not off its end: the same street, straight on)
        }
    }
    return false;
}
} // namespace

// (the network has just been made again: the mouths found before)
void Gen::set_mouths() {
    if (mouths.empty()) return;
    for (auto& e : net.edges) {
        if (e.inner || e.osm.size() < 2) continue;
        double add[2] = {};
        for (const bool b : {false, true})
            if (const auto it = mouths.find(mouth_key(e, b)); it != mouths.end()) add[b] = it->second;
        for (const bool b : {false, true})
            if (double& cut = b ? e.cut_b : e.cut_a; add[b] < 0) cut = (std::min)(cut, (std::max)(1.0, cut + add[b])), add[b] = 0;
        if (add[0] + add[1] <= 0) continue;
        double l = 0;
        for (std::size_t i = 1; i < e.pts.size(); ++i) l += len(e.pts[i] - e.pts[i - 1]);
        double room = l - e.cut_a - e.cut_b - kLeast;
        for (const bool b : {false, true}) // (one that ends nowhere goes on a little instead)
            if (const int c = b ? e.b : e.a; add[!b] > room && c >= 0 && net.clusters[static_cast<std::size_t>(c)].edges.size() == 1 && !net.clusters[static_cast<std::size_t>(c)].round && !net.clusters[static_cast<std::size_t>(c)].joint) {
                const double more = (std::min)(add[!b] - room, kStretch);
                stretch(e, b, more), room += more;
            }
        const double k = (std::clamp)(room / (add[0] + add[1]), 0.0, 1.0);
        e.cut_a += add[0] * k, e.cut_b += add[1] * k;
    }
}

struct Gen::MouthCase { // a crossing with its streets, on its own
    int ci = -1;
    std::int64_t key = 0; // its lowest node: the same when the network is made again
    Network sub;          // (it is cluster 0 there)
    std::vector<int> within;
    struct Leg {
        int edge;
        bool b;
        double least = 0, most = 0; // how far in and out its mouth may go
        double own = 0;             // out by more than this the street's other end gives way
        bool ends = false;          // which is no crossing: it gets longer there
        bool on = false;            // its mouth lies on another street's carriageway
        double off = 0;             // and is clear of it this much further out (0: nowhere)
        std::pair<std::int64_t, std::int64_t> key, other; // (mouths: this end, the other one)
        [[nodiscard]] double over(double out) const { return (std::max)(0.0, out - own); }
    };
    std::vector<Leg> legs;
    std::vector<editor::JunctionWay> beside;
    std::vector<std::pair<std::int32_t, std::int32_t>> must; // the ways the lines drive (its streets' splines)
    editor::JunctionParams p;
    SeenAt photo; // (130 m of it, a point every half metre: a tile's whole photo is 50 MB)
    int off_max = -1;
    bool ok = false;
    double score = 0, lost = 0; // (lost: m2 of street, CrossFlaws)
    double over = 0; // m2 its streets lie over each other as they are
};

void Gen::mouth_case(int ci, MouthCase& m) {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    m = {};
    m.ci = ci;
    if (c.joint || c.old || c.nodes.empty() || (c.edges.size() < 2 && !c.round)) return;
    m.key = *std::min_element(c.nodes.begin(), c.nodes.end());
    const auto arms = arms_of(ci);
    if (arms.size() < (c.round ? 1u : 2u)) return;
    m.sub.left_hand = net.left_hand;
    m.sub.clusters.push_back(c);
    m.sub.clusters[0].edges.clear();
    std::set<int> had;
    for (const int ei : c.edges) {
        if (!had.insert(ei).second) continue;
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        const int at = static_cast<int>(m.sub.edges.size());
        m.sub.clusters[0].edges.push_back(at);
        m.sub.edges.push_back(e);
        m.sub.edges.back().a = e.a == ci ? 0 : -1, m.sub.edges.back().b = e.b == ci ? 0 : -1;
        if (e.pieces.empty()) continue;
        double laid = 0;
        for (std::size_t i = 1; i < e.line.size(); ++i) laid += len(e.line[i] - e.line[i - 1]);
        for (const bool b : {false, true}) {
            if ((b ? e.b : e.a) != ci || (b && e.a == ci && e.pieces.size() == 1)) continue;
            MouthCase::Leg l;
            l.edge = at, l.b = b, l.key = mouth_key(e, b), l.other = mouth_key(e, !b);
            // (left as it is: a loop, one the map's edge cut, a bridge's end, one that is in the map already)
            const bool fixed = e.a == e.b || e.old || e.bridge || e.tunnel || std::fabs(laid - e.length) > 1.0;
            const int far_ = b ? e.a : e.b;
            const auto* to = far_ < 0 ? nullptr : &net.clusters[static_cast<std::size_t>(far_)];
            const bool alone = !to || to->joint || to->edges.size() == 1;
            l.own = (std::max)(0.0, e.length - kLeast), l.ends = to && to->edges.size() == 1 && !to->round && !to->joint;
            if (!fixed) {
                l.most = (std::clamp)((e.length - 8.0) * (alone ? 1.0 : 0.5), 0.0, 12.0);
                // (a few metres of street between two crossings, or up to where it ends: 6 m all the same)
                const auto spare = [&](bool q) { // how far in that end's mouth may go: never into a ring, nor further into one it cannot get off
                    const double cut = q ? e.cut_b : e.cut_a, clear = ring_clear(net, e, q);
                    const auto& at_ = net.clusters[static_cast<std::size_t>(q ? e.b : e.a)];
                    return at_.round && !at_.mini && clear <= 0 ? 0.0 : (std::max)(0.0, cut - (std::max)(1.0, clear));
                };
                const double gives = l.ends ? kStretch : alone || to->old ? 0.0 : spare(!b);
                l.most = (std::max)(l.most, (std::min)(6.0, l.own + gives));
                l.least = -(std::min)(80.0, spare(b));
            }
            m.legs.push_back(l);
        }
    }
    for (const int ii : inner[static_cast<std::size_t>(ci)]) {
        m.within.push_back(static_cast<int>(m.sub.edges.size()));
        m.sub.edges.push_back(net.edges[static_cast<std::size_t>(ii)]);
        m.sub.edges.back().a = m.sub.edges.back().b = 0;
    }
    // as build_crossing makes it, without what changes nothing in its shape
    auto& p = m.p;
    int rank = 0, walks = 0;
    for (const int ei : c.edges) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (!e.pieces.empty()) rank = (std::max)(rank, e.cls.rank);
        walks += e.cls.side_dm() >= 10 ? 1 : 0;
    }
    p.tex_road = lib_dir / "texture" / "f4_asfalto.bmp", p.tex_side = lib_dir / "texture" / "f4_vereda.bmp", p.tex_kerb = lib_dir / "texture" / "f4_cordon.bmp";
    p.corner_radius = rank >= 2 ? 7.f : 5.f;
    p.drive_side = left_hand ? 1 : 0;
    if (const auto it = corner_r.find(m.key); it != corner_r.end()) p.corner_radius = it->second;
    p.pedestrians = true;
    if (rank < 2 && arms.size() <= 4) p.refuges = p.turn_islands = false;
    p.sidewalks = rank < 3 && walks >= 2;
    p.crossings = p.sidewalks && arms.size() >= 3;
    p.quiet = true;
    if (c.round) {
        p.kind = 1;
        p.ring_width = static_cast<float>(c.ring_w);
        p.ring_radius = static_cast<float>(c.ring_r + c.ring_w * 0.5);
        p.ring_lanes = (std::clamp)(c.ring_lanes, 1, 3);
        p.ring_at = true;
        p.dome = c.mini;
        p.splitters = !c.mini;
    }
    ground_of(net, ci, inner[static_cast<std::size_t>(ci)], turns, p);
    p.beside = m.beside = streets_beside(ci);
    // a mouth that lies on another street (one that leaves it at a narrow angle): it may go out as far as it takes, and a bit
    for (auto& l : m.legs) {
        const auto& e = m.sub.edges[static_cast<std::size_t>(l.edge)];
        const auto at = [&](double d) { return spot(e, l.b ? e.length - d : d).p - c.c; };
        // (one still at its node, where every street starts and is taken for its own: looked at from two metres out, past the
        // end of its own. Without this it counted as clear, and judge_mouths let it nowhere: all the way out lies on another)
        const V2d nowhere{1e9, 1e9};
        const bool at_node = (l.b ? e.cut_b : e.cut_a) < 1.6 && e.length > 2 && on_another(at(2), nowhere, p.ways);
        if (!at_node && !on_another(at(0), at(0), p.ways)) continue;
        l.on = true;
        if (l.most <= 0) continue; // (one that stays where it is)
        for (double d = at_node ? 2 : 1; d <= (std::min)(20.0, l.own) && l.off <= 0; d += 1)
            if (!on_another(at(d), at_node ? nowhere : at(0), p.ways)) l.off = d;
        if (l.off > 0) l.most = (std::max)(l.most, (std::min)(l.off + 8, l.own));
    }
    if (const auto it = needs.find(ci); it != needs.end()) m.must.assign(it->second.begin(), it->second.end());
    p.ways_first = c.nodes.size() > 1 || arms.size() > 2;
    const SeenAt photo = photo_at(c.c);
    if (photo) {
        constexpr int kN = 260;
        auto px = std::make_shared<std::vector<unsigned char>>(static_cast<std::size_t>(kN) * kN * 3);
        for (int y = 0; y < kN; ++y)
            for (int x = 0; x < kN; ++x) {
                const Rgb k = photo({(x + 0.5) * 0.5 - 65, (y + 0.5) * 0.5 - 65});
                auto* q = &(*px)[static_cast<std::size_t>(y * kN + x) * 3];
                q[0] = static_cast<unsigned char>(k.r), q[1] = static_cast<unsigned char>(k.g), q[2] = static_cast<unsigned char>(k.b);
            }
        m.photo = [px](V2d q) -> Rgb {
            const int x = static_cast<int>(std::floor((q.x + 65) * 2)), y = static_cast<int>(std::floor((q.y + 65) * 2));
            if (x < 0 || y < 0 || x >= kN || y >= kN) return {};
            const auto* c = &(*px)[static_cast<std::size_t>(y * kN + x) * 3];
            return {static_cast<float>(c[0]), static_cast<float>(c[1]), static_cast<float>(c[2])};
        };
    }
    if (p.kind == 0 && arms.size() >= 3) {
        auto pl = plan_of(ci, arms, p);
        if (pl.ok) p.corner_radius = pl.radius;
        if (pl.ok && photo) {
            if (opt.aerial_crossings) p.corner_radii = read_aerial_cross(pl.arms, photo, p.corner_radius).radii;
            if (std::none_of(p.corner_radii.begin(), p.corner_radii.end(), [](float x) { return x > 0; })) p.corner_radii.clear();
            m.off_max = pl.off;
        }
        p.lane_rules = std::move(pl.rules);
        p.link_picks = std::move(pl.picks);
    }
    m.ok = true;
    m.over = lie_over(m, m.sub);
    m.score = judge_mouths(m, {}, 0, &m.lost);
}

// How much of the crossing's streets, sidewalks and all, lies on the asphalt of another one of them, 45 m from their mouths.
double Gen::lie_over(const MouthCase& m, const Network& n) const {
    struct Strip {
        std::vector<V2d> p;
        double road, l, r; // looking out of the crossing
        V2d lo, hi;
    };
    std::vector<Strip> v;
    for (const auto& g : m.legs) {
        const auto& e = n.edges[static_cast<std::size_t>(g.edge)];
        Strip s{{}, e.cls.road_half(), e.cls.half_at(g.b ? 1 : -1), e.cls.half_at(g.b ? -1 : 1), {1e9, 1e9}, {-1e9, -1e9}};
        const double far_ = (std::min)(45.0, e.length);
        const int k = (std::max)(1, static_cast<int>(far_ / 1.5));
        for (int i = 0; i <= k; ++i) {
            const V2d q = spot(e, g.b ? e.length - far_ * i / k : far_ * i / k).p;
            s.p.push_back(q);
            s.lo = {(std::min)(s.lo.x, q.x), (std::min)(s.lo.y, q.y)}, s.hi = {(std::max)(s.hi.x, q.x), (std::max)(s.hi.y, q.y)};
        }
        v.push_back(std::move(s));
    }
    double sum = 0;
    for (std::size_t i = 0; i < v.size(); ++i)
        for (std::size_t j = 0; j < v.size(); ++j) {
            const auto &a = v[i], &b = v[j];
            const double w = (std::max)(a.l, a.r) + b.road;
            if (i == j || a.lo.x > b.hi.x + w || b.lo.x > a.hi.x + w || a.lo.y > b.hi.y + w || b.lo.y > a.hi.y + w) continue;
            const auto to_b = [&](V2d q) {
                double d = 1e9;
                for (std::size_t k = 1; k < b.p.size(); ++k) d = (std::min)(d, seg_dist(q, b.p[k - 1], b.p[k]));
                return d;
            };
            for (std::size_t k = 1; k < a.p.size(); ++k) {
                const V2d d = a.p[k] - a.p[k - 1], x = a.p[k - 1] + d * 0.5;
                const double l = len(d);
                if (l < 1e-6 || to_b(x) > w) continue;
                const V2d side = right_of(norm(d));
                const int c = (std::max)(2, static_cast<int>((a.l + a.r) / 0.5));
                for (int q = 0; q < c; ++q)
                    if (to_b(x + side * (-a.l + (a.l + a.r) * (q + 0.5) / c)) < b.road - 0.3) sum += l * (a.l + a.r) / c;
            }
        }
    return sum * 0.5;
}

// The ways the lines drive that a crossing does not have, not even after what build_crossing does about them: once more with
// the bus lanes as any lane, then with those very lanes joined.
int Gen::ways_short(const std::vector<map::SplineInst>& arms, editor::JunctionParams p, const editor::JunctionResult& r, const std::vector<std::pair<std::int32_t, std::int32_t>>& must) const {
    const auto lacking = [&](const editor::JunctionResult& q) {
        const auto under = [&](std::int32_t id) { // (it lies on another one: read_hops gives it that one's ways)
            return std::none_of(q.arms.begin(), q.arms.end(), [&](const auto& a) { return std::any_of(a.lanes.begin(), a.lanes.end(), [&](const auto& l) { return l.typ == 0 && l.spline_id == id; }); });
        };
        auto v = must;
        std::erase_if(v, [&](const auto& w) {
            // (or into a lane beside it on the same road: the bus changes over at the crossing's end)
            const auto beside = [&](std::int32_t id) {
                return id == w.second || std::any_of(q.arms.begin(), q.arms.end(), [&](const auto& a) {
                           const auto has = [&](std::int32_t k) { return std::any_of(a.lanes.begin(), a.lanes.end(), [&](const auto& l) { return l.spline_id == k; }); };
                           return has(id) && has(w.second);
                       });
            };
            return under(w.first) || under(w.second) || std::any_of(q.paths.begin(), q.paths.end(), [&](const auto& x) {
                       return x.typ == 0 && (x.src_from_spline ? x.src_from_spline : x.from_spline) == w.first && beside(x.src_to_spline ? x.src_to_spline : x.to_spline);
                   });
        });
        return v;
    };
    auto miss = lacking(r);
    std::size_t best = miss.size();
    if (!best) return 0;
    auto open = arms;
    for (auto& a : open) a.path_rules.clear();
    p.links_only = true;
    for (int round = 0; round < 2 && best; ++round) {
        const auto r2 = editor::build_junction(open, opt.omsi_root, p);
        if (!r2.error.empty()) break;
        miss = lacking(r2);
        best = (std::min)(best, miss.size());
        for (const auto& [from, to] : miss)
            for (const auto& A : r2.arms)
                for (const auto& la : A.lanes) {
                    if (la.typ != 0 || !la.in || la.spline_id != from) continue;
                    for (const auto& B : r2.arms) {
                        editor::JunctionLinkPick pk{A.spline_id, la.sli, B.spline_id, {}};
                        for (const auto& lb : B.lanes)
                            if (lb.typ == 0 && lb.out && lb.spline_id == to) pk.to_sli.push_back(lb.sli);
                        if (pk.to_sli.empty() || &A == &B) continue;
                        const auto had = std::find_if(p.link_picks.begin(), p.link_picks.end(), [&](const auto& q) {
                            return q.from_spline == pk.from_spline && q.from_sli == pk.from_sli && q.to_spline == pk.to_spline;
                        });
                        if (had == p.link_picks.end()) p.link_picks.push_back(std::move(pk));
                        else had->to_sli.insert(had->to_sli.end(), pk.to_sli.begin(), pk.to_sli.end());
                    }
                }
    }
    return static_cast<int>(best);
}

// Its flaws with every mouth so much further out (by leg; empty: as they are). round: its corners' radius (0: as it is).
double Gen::judge_mouths(const MouthCase& m, const std::vector<double>& out, float round, double* lost) const {
    const Network* n = &m.sub;
    Network moved;
    if (std::any_of(out.begin(), out.end(), [](double d) { return d != 0; })) {
        moved = m.sub;
        for (std::size_t i = 0; i < m.legs.size() && i < out.size(); ++i) {
            const auto& l = m.legs[i];
            auto& e = moved.edges[static_cast<std::size_t>(l.edge)];
            if (const double x = l.over(out[i]); x > 0) l.ends ? stretch(e, !l.b, x) : shorten(e, !l.b, -x);
            shorten(e, l.b, out[i]);
        }
        n = &moved;
    }
    const double over = n == &moved ? (std::max)(0.0, lie_over(m, moved) - m.over) : 0.0;
    if (over > 40) return 1000; // (no need to make it)
    auto p = m.p;
    if (n == &moved) {
        ground_of(moved, 0, m.within, turns, p);
        // (moved in onto another street: the kerb round it cuts into that one's lanes, whatever else it mends)
        for (const auto& l : m.legs) {
            const auto& e = moved.edges[static_cast<std::size_t>(l.edge)];
            const V2d q = spot(e, l.b ? e.length : 0.0).p - n->clusters[0].c;
            if (!l.on && on_another(q, q, p.ways)) return 1000;
        }
    }
    if (round > 0) p.corner_radius = round;
    const V2d mid = n->clusters[0].c;
    std::vector<map::SplineInst> arms;
    std::set<std::int32_t> seen;
    for (const auto& l : m.legs) {
        const auto& e = n->edges[static_cast<std::size_t>(l.edge)];
        const std::size_t i = l.b ? e.pieces.size() - 1 : 0;
        if (seen.insert(e.pieces[i].id).second) arms.push_back(inst(e, i, e.pieces[i].p - mid, 1.0));
    }
    auto r = editor::build_junction(arms, opt.omsi_root, p);
    if (!p.corner_radii.empty() && m.off_max >= 0 && (!r.error.empty() || r.off_road_paths > m.off_max)) {
        p.corner_radii.clear();
        r = editor::build_junction(arms, opt.omsi_root, p);
    }
    ring_as_streets(arms, opt.omsi_root, p, r, m.beside); // (as build_crossing does)
    bare_walks(arms, opt.omsi_root, p, r, m.beside);
    const auto as_is = flaws_of(r, p, m.beside, &m.photo);
    double s = as_is.score();
    if (lost) *lost = as_is.lost;
    // a street the crossing leaves out, a turn a line drives and finds no way for
    for (const auto& a : arms)
        if (std::none_of(r.arms.begin(), r.arms.end(), [&](const auto& q) { return q.spline_id == a.id || std::find(q.member_ids.begin(), q.member_ids.end(), a.id) != q.member_ids.end(); })) s += 40;
    if (p.kind == 0 && !m.must.empty()) s += 40 * ways_short(arms, p, r, m.must);
    return s + over * 2;
}

void Gen::open_mouths(const std::function<void()>& make) {
    if (std::getenv("OMSI_NO_MOUTHS")) return; // (A/B)
    constexpr double kBad = 25, kTry = 18, kFine = 10, kLost = 4, kNear = 20; // (kNear: the photo makes a few points' difference later on)
    const auto key_of = [](const Cluster& c) { return c.nodes.empty() ? std::int64_t{0} : *std::min_element(c.nodes.begin(), c.nodes.end()); };
    const auto look = [&](const std::set<std::int64_t>* only) { // every crossing as the network has it now (only: those with these keys)
        std::int32_t id = 1;
        for (auto& e : net.edges)
            for (auto& p : e.pieces) p.id = id++;
        inner = inner_edges(net);
        needs.clear();
        for (const auto& r : routes) {
            auto steps = steps_of(net, r.nodes);
            drop_stubs(steps);
            need_ways(steps);
        }
        rs.clear(), rs_grid.clear(), plates.clear(), plate_grid.clear();
        index_roads();
        std::vector<MouthCase> v(net.clusters.size());
        parallel(static_cast<int>(v.size()), workers(), job, [&](int i) {
            const auto& c = net.clusters[static_cast<std::size_t>(i)];
            if (c.nodes.empty() || (only && !only->count(key_of(c)))) return;
            mouth_case(i, v[static_cast<std::size_t>(i)]);
        });
        std::erase_if(v, [](const MouthCase& m) { return !m.ok; });
        needs.clear(); // (the streets get other numbers later)
        rs.clear(), rs_grid.clear(), plates.clear(), plate_grid.clear();
        return v;
    };
    const auto t0 = std::chrono::steady_clock::now();
    const auto told = [&](const std::string& what, int done) { // (it takes a while: the window and the log say how far it is)
        job.set(std::string(tr_lit("Acomodando los cruces")) + " " + std::to_string(done) + " %");
        log::info("routegen: mouths: " + what + ", " + std::to_string(static_cast<int>(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count())) + " s");
    };
    // Every looked-at crossing retains a 260x260 photo (~200 KB) plus a
    // copied sub-network: at thousands of crossings that alone is GBs and
    // the exe dies in mouth optimisation. Past the cap, skip the
    // optimisation (crossings are still built the ordinary way).
    if (net.clusters.size() > 4000) {
        log::warn("routegen: mouths: " + std::to_string(net.clusters.size()) +
                  " crossings: optimisation skipped to protect memory (anti-crash), crossings built as they are");
        return;
    }
    told("looking at " + std::to_string(net.clusters.size()) + " crossings", 0);
    auto all = look(nullptr);
    if (job.cancelled()) return;
    int bad = 0;
    double sum = 0;
    for (const auto& m : all) bad += m.score > kBad, sum += m.score;
    told(std::to_string(bad) + " with flaws", 25);
    // Several mapped crossings made one that came out badly, with a good stretch of street between two of them: two again,
    // where both together are better than the one was. (An avenue's two halves are nearer each other than that.)
    int parted = 0;
    using Ends = std::pair<std::int64_t, std::int64_t>;
    std::set<Ends> tried;
    for (int round = 0; round < 2 && !job.cancelled(); ++round) {
        struct Try {
            Ends e;
            std::vector<std::int64_t> nodes;
            double score;
            std::int64_t key;
        };
        std::vector<Try> tries;
        for (const auto& m : all) {
            const auto& c = m.sub.clusters[0];
            if (m.score <= kBad || c.round || c.nodes.size() < 2) continue;
            const Edge* pick = nullptr;
            for (const int ii : m.within) {
                const auto& e = m.sub.edges[static_cast<std::size_t>(ii)];
                if (e.length < 16 || e.osm.front() == e.osm.back() || (pick && e.length <= pick->length)) continue;
                if (!tried.count(std::minmax({e.osm.front(), e.osm.back()}))) pick = &e;
            }
            if (pick) tries.push_back({std::minmax({pick->osm.front(), pick->osm.back()}), c.nodes, m.score, m.key});
        }
        if (tries.empty()) break;
        for (const auto& t : tries) apart.insert(t.e), tried.insert(t.e);
        make();
        std::vector<std::set<std::int64_t>> parts;
        std::set<std::int64_t> ask;
        for (const auto& t : tries) {
            parts.emplace_back();
            for (const auto n : t.nodes)
                if (const auto it = net.node_cluster.find(n); it != net.node_cluster.end()) parts.back().insert(key_of(net.clusters[static_cast<std::size_t>(it->second)]));
            ask.insert(parts.back().begin(), parts.back().end());
        }
        auto now = look(&ask);
        if (job.cancelled()) return;
        bool undo = false;
        for (std::size_t i = 0; i < tries.size(); ++i) {
            double s = 0;
            for (const auto& m : now)
                if (parts[i].count(m.key)) s += m.score;
            if (parts[i].size() < 2 || s >= tries[i].score - 5) {
                apart.erase(tries[i].e), undo = true;
                continue;
            }
            // (the others stay as they were looked at: each has all it needs with it)
            ++parted;
            std::erase_if(all, [&](const MouthCase& m) { return m.key == tries[i].key; });
            for (auto& m : now)
                if (m.ok && parts[i].count(m.key)) all.push_back(m), m.ok = false;
        }
        if (undo) make();
        told(std::to_string(tries.size()) + " tried as two, " + std::to_string(parted) + " taken apart", 30);
    }
    if (job.cancelled()) return;
    std::map<std::int64_t, double> was, was_over;
    for (const auto& m : all) was[m.key] = m.score, was_over[m.key] = m.over;
    int back = 0, changed = 0;
    for (int pass = 0; pass < 2; ++pass) { // (the second one: those that are bad still, as the first one left them)
        if (pass) {
            std::set<std::int64_t> ask;
            for (const auto& e : net.edges) {
                if (e.inner) continue;
                const std::int64_t k[2] = {key_of(net.clusters[static_cast<std::size_t>(e.a)]), key_of(net.clusters[static_cast<std::size_t>(e.b)])};
                for (int i = 0; i < 2; ++i)
                    if (const auto it = was.find(k[i]); it != was.end() && it->second > kNear) ask.insert(k[0]), ask.insert(k[1]);
            }
            if (ask.empty()) break;
            all = look(&ask);
            if (job.cancelled()) return;
        }
        const auto flawed = [&](const MouthCase& m) { return m.score > (pass ? kNear : kTry) || (!pass && m.lost >= kLost); };
        const auto mouths_was = mouths;
        const auto rounds_was = corner_r;
        std::map<std::pair<std::int64_t, std::int64_t>, std::pair<std::size_t, std::size_t>> at_end; // a mouth -> its crossing here, its leg
        {   // (kept: those, and the neighbours that would have to give way to them)
            std::set<std::pair<std::int64_t, std::int64_t>> asked;
            for (const auto& m : all)
                if (flawed(m))
                    for (const auto& l : m.legs)
                        if (!l.ends && l.most > l.own) asked.insert(l.other);
            std::erase_if(all, [&](const MouthCase& m) { return !flawed(m) && std::none_of(m.legs.begin(), m.legs.end(), [&](const auto& l) { return asked.count(l.key) > 0; }); });
            for (std::size_t i = 0; i < all.size(); ++i)
                for (std::size_t k = 0; k < all[i].legs.size(); ++k) at_end[all[i].legs[k].key] = {i, k};
        }
        struct Best {
            std::vector<double> out;
            float round = 0;
            double score = 0;
        };
        std::vector<Best> best(all.size());
        std::vector<std::uint64_t> dice(all.size());
        for (std::size_t i = 0; i < all.size(); ++i) best[i] = {std::vector<double>(all[i].legs.size(), 0.0), 0.f, all[i].score}, dice[i] = static_cast<std::uint64_t>(all[i].key) | 1;
        // In rounds: every crossing that is not good yet puts forward a few ways to do it, all of them are made by all threads
        // together (one large crossing kept a single thread busy for minutes), and it goes on from the best.
        struct Way {
            std::size_t at;
            std::vector<double> out;
            float round;
            double score = 0;
        };
        int count = 0;
        constexpr int kSure = 6, kRounds = kSure + 8; // (the last ones by chance: many short steps, each from the best so far, get further than a few long ones)
        std::vector<std::vector<Way>> gave(all.size()); // the round's, by crossing
        std::vector<std::vector<double>> from(all.size()); // and what it started from
        std::vector<int> idle(all.size(), 0); // rounds without anything better
        for (int turn = 0; turn < kRounds && !job.cancelled(); ++turn) {
            std::vector<Way> ways;
            int open = 0;
            if (turn == kSure) std::fill(idle.begin(), idle.end(), 0);
            for (std::size_t i = 0; i < all.size(); ++i) {
                const auto& m = all[i];
                const auto& b = best[i];
                if (!flawed(m)) continue;
                // (as good as it gets, or nothing helped any more: the last rounds are for those that are really bad)
                if (b.score <= (turn < 3 ? (m.lost >= kLost ? 4.0 : kFine) : turn < kSure ? kTry : kNear) || idle[i] > (turn < kSure ? 1 : 4)) {
                    gave[i].clear();
                    continue;
                }
                ++open;
                const std::size_t first = ways.size();
                const auto put = [&](std::vector<double> out, float round) {
                    for (std::size_t k = 0; k < out.size(); ++k) out[k] = (std::clamp)(out[k], m.legs[k].least, m.legs[k].most);
                    if (out == b.out && round == b.round) return;
                    for (std::size_t k = first; k < ways.size(); ++k)
                        if (ways[k].out == out && ways[k].round == round) return;
                    ways.push_back({i, std::move(out), round});
                };
                const auto n = m.legs.size();
                if (turn == 0) { // all of them alike
                    for (const double d : {1.0, 2.0, 3.0, 4.5, 6.0, 8.0, -2.0, -4.0, -8.0}) put(std::vector<double>(n, d), 0.f);
                    put(std::vector<double>(n, 0.0), 3.f);
                    if (std::any_of(m.legs.begin(), m.legs.end(), [](const auto& l) { return l.off > 0; }))
                        for (const double more : {0.0, 4.0, 8.0}) { // off the street they lie on
                            auto out = b.out;
                            for (std::size_t k = 0; k < n; ++k)
                                if (m.legs[k].off > 0) out[k] = m.legs[k].off + more;
                            put(std::move(out), 0.f);
                        }
                } else if (turn < kSure && turn % 2 == 1) { // one at a time
                    for (std::size_t k = 0; k < n; ++k)
                        for (const double d : turn == 1 ? std::vector<double>{2.0, 5.0, -2.0, -5.0, -12.0} : turn == 3 ? std::vector<double>{1.0, 3.0, -1.0, -3.0, -25.0} : std::vector<double>{1.5, -1.5, -6.0}) {
                            auto out = b.out;
                            out[k] += d;
                            put(std::move(out), b.round);
                        }
                } else if (turn < kSure) { // the ones that helped, together; and other corners
                    auto g = gave[i];
                    std::sort(g.begin(), g.end(), [](const Way& x, const Way& y) { return x.score < y.score; });
                    auto out = b.out;
                    std::vector<char> had(n, 0);
                    for (std::size_t k = 0; k < n; ++k) had[k] = from[i].size() == n && out[k] != from[i][k];
                    int used = 0;
                    for (const auto& w : g) {
                        if (w.score > all[i].score || used >= 4) break;
                        for (std::size_t k = 0; k < n; ++k)
                            if (!had[k] && from[i].size() == n && w.out[k] != from[i][k] && w.round == b.round) out[k] = w.out[k], had[k] = 1, ++used, put(out, b.round);
                    }
                    for (const float c : {2.f, 3.f, 4.5f, 9.f}) put(b.out, c);
                } else { // some of them at once, by chance (the same one every time)
                    const auto roll = [&](std::size_t of) {
                        auto& d = dice[i];
                        d ^= d << 13, d ^= d >> 7, d ^= d << 17;
                        return static_cast<std::size_t>(d % of);
                    };
                    constexpr double kStep[] = {-12, -6, -3, -1.5, 1.5, 3, 6};
                    constexpr float kRound[] = {0.f, 2.f, 4.5f, 9.f};
                    for (int t = 0; t < 12 && n > 0; ++t) {
                        auto out = b.out;
                        for (std::size_t q = 1 + roll(3); q-- > 0;) out[roll(n)] += kStep[roll(7)];
                        put(std::move(out), roll(2) ? b.round : kRound[roll(4)]);
                    }
                }
            }
            if (ways.empty()) {
                if (turn >= kSure) break;
                continue;
            }
            parallel(static_cast<int>(ways.size()), workers(), job, [&](int i) {
                auto& w = ways[static_cast<std::size_t>(i)];
                w.score = 1000;
                const auto& m = all[w.at];
                double s = judge_mouths(m, w.out, w.round);
                // what the neighbours lose that have to give way
                for (std::size_t k = 0; k < m.legs.size() && s < best[w.at].score; ++k) {
                    const auto& l = m.legs[k];
                    const double x = l.over(w.out[k]);
                    if (x < 0.05 || l.ends) continue;
                    const auto to = at_end.find(l.other);
                    if (to == at_end.end() || to->second.first == w.at) {
                        s += 50; // (nobody knows)
                        continue;
                    }
                    const auto& o = all[to->second.first];
                    std::vector<double> in(o.legs.size(), 0.0);
                    in[to->second.second] = -x;
                    const double t = judge_mouths(o, in, 0);
                    if (t > o.score + 1) s += t - o.score + (t > kTry && o.score <= kTry ? 40 : 0); // (one mended and the next one broken is no gain)
                }
                w.score = s;
            });
            if (job.cancelled()) return;
            for (auto& g : gave) g.clear();
            for (const auto& w : ways) gave[w.at].push_back(w);
            for (std::size_t i = 0; i < all.size(); ++i) {
                if (gave[i].empty()) continue;
                const auto w = std::min_element(gave[i].begin(), gave[i].end(), [](const Way& x, const Way& y) { return x.score < y.score; });
                const bool helps = w->score < best[i].score - 1;
                idle[i] = helps ? 0 : idle[i] + 1;
                from[i] = best[i].out;
                if (helps) best[i] = {w->out, w->round, w->score};
            }
            count += static_cast<int>(ways.size());
            told("pass " + std::to_string(pass + 1) + " round " + std::to_string(turn + 1) + " of " + std::to_string(kRounds) + ", " + std::to_string(open) + " crossings, " + std::to_string(count) + " made", pass ? 90 : 30 + 50 * (turn + 1) / kRounds);
        }
        if (job.cancelled()) return;
        std::set<std::int64_t> touched;
        std::map<std::int64_t, double> may; // a crossing whose streets gave way -> how much worse it may be for that
        std::set<std::pair<std::int64_t, std::int64_t>> given; // the mouths that gave way
        for (std::size_t i = 0; i < all.size(); ++i) {
            const auto& m = all[i];
            const auto& b = best[i];
            if (b.score > m.score - 3) continue; // (not worth it)
            for (std::size_t k = 0; k < m.legs.size(); ++k) {
                const auto& l = m.legs[k];
                const auto had = [&](const auto& key) { const auto it = mouths_was.find(key); return it == mouths_was.end() ? 0.0 : it->second; }; // (what is out counts from where it stands)
                if (std::fabs(b.out[k]) > 0.05 && !given.count(l.key)) mouths[l.key] = had(l.key) + b.out[k];
                if (const double x = l.over(b.out[k]); x > 0.05 && !l.ends) {
                    mouths[l.other] = had(l.other) - x, given.insert(l.other);
                    if (const auto to = at_end.find(l.other); to != at_end.end()) {
                        double& v = may[all[to->second.first].key];
                        v = (std::max)(v, (m.score - b.score) * 0.5);
                    }
                }
            }
            if (b.round > 0) corner_r[m.key] = b.round;
            touched.insert(m.key);
        }
        changed += static_cast<int>(touched.size());
        all.clear();
        // laid again; what came out worse than it was (two that wanted the same short street) goes back
        for (int round = 0; round < 4 && !touched.empty() && !job.cancelled(); ++round) {
            make();
            told("laid again", pass ? 95 : 85);
            std::set<std::int64_t> ask = touched;
            for (const auto& e : net.edges)
                for (const bool b : {false, true}) {
                    if (e.inner || e.osm.size() < 2 || !mouths.count(mouth_key(e, b))) continue;
                    for (const int c : {e.a, e.b})
                        if (const auto& n = net.clusters[static_cast<std::size_t>(c)].nodes; !n.empty()) ask.insert(*std::min_element(n.begin(), n.end()));
                }
            const auto now = look(&ask);
            bool undo = false;
            for (const auto& m : now) {
                const auto it = was.find(m.key);
                const double s = m.score + 2 * (std::max)(0.0, m.over - was_over[m.key]);
                const auto let = may.find(m.key);
                if (it == was.end() || s <= it->second + 1 + (let == may.end() ? 0.0 : let->second) || (s <= kTry && !touched.count(m.key))) continue; // (a neighbour that gave way: still fine, or worth it)
                // (as it was before this pass)
                const auto put_back = [](auto& now_, const auto& was_, const auto& key) {
                    const auto n = now_.find(key);
                    const auto o = was_.find(key);
                    if (n == now_.end() || (o != was_.end() && o->second == n->second)) return false;
                    if (o == was_.end()) now_.erase(n);
                    else n->second = o->second;
                    return true;
                };
                bool any = put_back(corner_r, rounds_was, m.key);
                for (const auto& l : m.legs)
                    for (const bool b : {false, true})
                        any |= put_back(mouths, mouths_was, mouth_key(m.sub.edges[static_cast<std::size_t>(l.edge)], b));
                back += any, undo |= any;
            }
            if (!undo) {
                for (const auto& m : now) was[m.key] = m.score, was_over[m.key] = m.over;
                break;
            }
            if (round == 3) mouths = mouths_was, corner_r = rounds_was, make(); // (never seen: rather as it was)
        }
    }
    if (job.cancelled()) return;
    int left = 0;
    double rest = 0;
    for (const auto& [k, s] : was) left += s > kBad, rest += s;
    log::info("routegen: mouths moved: " + std::to_string(mouths.size()) + " at " + std::to_string(changed) + " crossings (" + std::to_string(back) + " put back), " + std::to_string(parted) + " taken apart; crossings with flaws " +
              std::to_string(bad) + " -> " + std::to_string(left) + ", all flaws " + std::to_string(static_cast<int>(sum)) + " -> " + std::to_string(static_cast<int>(rest)));
}
