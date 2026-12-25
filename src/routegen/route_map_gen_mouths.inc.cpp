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

std::pair<std::int64_t, std::int64_t> Gen::mouth_key(const Edge& e, bool b) {
    return b ? std::pair{e.osm.back(), e.osm[e.osm.size() - 2]} : std::pair{e.osm.front(), e.osm[1]};
}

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
        const double room = l - e.cut_a - e.cut_b - 6.0, k = (std::clamp)(room / (add[0] + add[1]), 0.0, 1.0);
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
        std::pair<std::int64_t, std::int64_t> key;
    };
    std::vector<Leg> legs;
    std::vector<editor::JunctionWay> beside;
    editor::JunctionParams p;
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
            MouthCase::Leg l{at, b, 0, 0, mouth_key(e, b)};
            // (left as it is: a loop, one the map's edge cut, a bridge's end, one that is in the map already)
            const bool fixed = e.a == e.b || e.old || e.bridge || e.tunnel || std::fabs(laid - e.length) > 1.0;
            const int far_ = b ? e.a : e.b;
            const bool alone = far_ < 0 || net.clusters[static_cast<std::size_t>(far_)].joint;
            if (!fixed) l.most = (std::clamp)((e.length - 8.0) * (alone ? 1.0 : 0.5), 0.0, 12.0), l.least = (std::clamp)((std::max)(1.0, ring_clear(net, e, b)) - (b ? e.cut_b : e.cut_a), -80.0, 0.0); // (never into a ring)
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
    p.ways_first = c.nodes.size() > 1 || arms.size() > 2;
    const SeenAt photo = photo_at(c.c); // (not kept: a tile's photo is 50 MB)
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
    m.beside = streets_beside(ci);
    m.ok = true;
    m.over = lie_over(m, m.sub);
    m.score = judge_mouths(m, photo, {}, 0, &m.lost);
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

// Its flaws with every mouth so much further out (by leg; empty: as they are). round: its corners' radius (0: as it is).
double Gen::judge_mouths(const MouthCase& m, const SeenAt& photo, const std::vector<double>& out, float round, double* lost) const {
    const Network* n = &m.sub;
    Network moved;
    if (std::any_of(out.begin(), out.end(), [](double d) { return d != 0; })) {
        moved = m.sub;
        for (std::size_t i = 0; i < m.legs.size() && i < out.size(); ++i) shorten(moved.edges[static_cast<std::size_t>(m.legs[i].edge)], m.legs[i].b, out[i]);
        n = &moved;
    }
    const double over = n == &moved ? (std::max)(0.0, lie_over(m, moved) - m.over) : 0.0;
    if (over > 40) return 1000; // (no need to make it)
    auto p = m.p;
    if (n == &moved) ground_of(moved, 0, m.within, turns, p);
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
    const auto as_is = flaws_of(r, p, m.beside, &photo);
    double s = as_is.score();
    if (lost) *lost = as_is.lost;
    if (p.kind == 1 && s > 25) { // (build_crossing does so where a ring leaves a road out)
        const auto f = flaws_of(r, p, m.beside);
        if (f.error || f.off > (r.from_ways ? 2 : 0) || f.none) {
            auto q = p;
            q.kind = 0;
            q.ways_first = true;
            const auto r2 = editor::build_junction(arms, opt.omsi_root, q);
            const auto g = flaws_of(r2, q, m.beside);
            if (f.error || (!g.error && g.off * 20 + g.none * 10 + g.lost < f.off * 20 + f.none * 10 + f.lost)) s = flaws_of(r2, q, m.beside, &photo).score();
        }
    }
    return s + over * 2;
}

void Gen::open_mouths(const std::function<void()>& make) {
    if (std::getenv("OMSI_NO_MOUTHS")) return; // (A/B)
    constexpr double kBad = 25, kTry = 18, kFine = 8, kLost = 4;
    const auto kept = mouths; // (enlarging a map: those it has stay)
    const auto kept_rounds = corner_r;
    const auto key_of = [](const Cluster& c) { return c.nodes.empty() ? std::int64_t{0} : *std::min_element(c.nodes.begin(), c.nodes.end()); };
    const auto look = [&](const std::set<std::int64_t>* only) { // every crossing as the network has it now (only: those with these keys)
        std::int32_t id = 1;
        for (auto& e : net.edges)
            for (auto& p : e.pieces) p.id = id++;
        inner = inner_edges(net);
        rs.clear(), rs_grid.clear(), plates.clear(), plate_grid.clear();
        index_roads();
        std::vector<MouthCase> v(net.clusters.size());
        parallel(static_cast<int>(v.size()), workers(), job, [&](int i) {
            const auto& c = net.clusters[static_cast<std::size_t>(i)];
            if (c.nodes.empty() || (only && !only->count(key_of(c)))) return;
            mouth_case(i, v[static_cast<std::size_t>(i)]);
        });
        std::erase_if(v, [](const MouthCase& m) { return !m.ok; });
        rs.clear(), rs_grid.clear(), plates.clear(), plate_grid.clear();
        return v;
    };
    auto all = look(nullptr);
    if (job.cancelled()) return;
    int bad = 0;
    double sum = 0;
    for (const auto& m : all) bad += m.score > kBad, sum += m.score;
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
            if (pick) tries.push_back({std::minmax({pick->osm.front(), pick->osm.back()}), c.nodes, m.score});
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
        const auto now = look(&ask);
        bool undo = false;
        for (std::size_t i = 0; i < tries.size(); ++i) {
            double s = 0;
            for (const auto& m : now)
                if (parts[i].count(m.key)) s += m.score;
            if (parts[i].size() > 1 && s < tries[i].score - 5) ++parted;
            else apart.erase(tries[i].e), undo = true;
        }
        if (undo) make();
        all = look(nullptr);
    }
    if (job.cancelled()) return;
    std::map<std::int64_t, double> was, was_over;
    for (const auto& m : all) was[m.key] = m.score, was_over[m.key] = m.over;
    std::erase_if(all, [](const MouthCase& m) { return m.score <= kTry && m.lost < kLost; });
    struct Best {
        std::vector<double> out;
        float round = 0;
        double score = 0;
    };
    std::vector<Best> best(all.size());
    parallel(static_cast<int>(all.size()), workers(), job, [&](int i) {
        const auto& m = all[static_cast<std::size_t>(i)];
        auto& b = best[static_cast<std::size_t>(i)];
        const SeenAt photo = photo_at(m.sub.clusters[0].c);
        b.out.assign(m.legs.size(), 0.0), b.score = m.score;
        const auto attempt = [&](std::vector<double> out, float round, double gain) {
            for (std::size_t k = 0; k < out.size(); ++k) out[k] = (std::clamp)(out[k], m.legs[k].least, m.legs[k].most);
            if (out == b.out && round == b.round) return;
            if (const double s = judge_mouths(m, photo, out, round); s < b.score - gain) b = {std::move(out), round, s};
        };
        // all of them; the first that does is kept: the streets stay as long as they were, as near as may be
        for (const float round : {0.f, 3.f})
            for (const double d : {0.0, 1.0, 2.0, 3.0, 4.5, 6.0, 8.0, -2.0, -4.0, -8.0}) {
                if (b.score <= kFine || job.cancelled()) break;
                attempt(std::vector<double>(m.legs.size(), d), round, 1.0);
            }
        // one at a time
        for (int turn = 0; turn < 2 && b.score > kFine; ++turn) {
            const double before = b.score;
            for (std::size_t k = 0; k < m.legs.size() && b.score > kFine && !job.cancelled(); ++k)
                for (const double d : {1.5, 3.0, 6.0, -1.5, -3.0, -6.0, -12.0, -25.0}) {
                    auto out = b.out;
                    out[k] += d;
                    attempt(std::move(out), b.round, 1.0);
                }
            if (b.score > before - 2) break;
        }
        // still bad: some of them at once, by chance (the same one every time)
        auto dice = static_cast<std::uint64_t>(m.key) | 1;
        const auto roll = [&](std::size_t n) {
            dice ^= dice << 13, dice ^= dice >> 7, dice ^= dice << 17;
            return static_cast<std::size_t>(dice % n);
        };
        for (int turn = 0; turn < 120 && b.score > kBad - 5 && !m.legs.empty() && !job.cancelled(); ++turn) {
            constexpr double kStep[] = {-12, -6, -3, -1.5, 1.5, 3, 6};
            constexpr float kRound[] = {0.f, 2.f, 4.5f, 9.f};
            auto out = b.out;
            for (std::size_t q = 1 + roll(3); q-- > 0;) out[roll(out.size())] += kStep[roll(7)];
            attempt(std::move(out), roll(2) ? b.round : kRound[roll(4)], 0.5);
        }
    });
    if (job.cancelled()) return;
    std::set<std::int64_t> touched;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& m = all[i];
        const auto& b = best[i];
        if (b.score > m.score - 3) continue; // (not worth it)
        for (std::size_t k = 0; k < m.legs.size(); ++k)
            if (std::fabs(b.out[k]) > 0.05) mouths[m.legs[k].key] = b.out[k];
        if (b.round > 0) corner_r[m.key] = b.round;
        touched.insert(m.key);
    }
    all.clear();
    // laid again; what came out worse than it was (two that wanted the same short street) goes back
    int back = 0;
    for (int round = 0; round < 4 && !touched.empty() && !job.cancelled(); ++round) {
        make();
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
            if (it == was.end() || m.score + 2 * (std::max)(0.0, m.over - was_over[m.key]) <= it->second + 1) continue;
            bool any = !kept_rounds.count(m.key) && corner_r.erase(m.key) > 0;
            for (const auto& l : m.legs)
                for (const bool b : {false, true})
                    if (const auto k = mouth_key(m.sub.edges[static_cast<std::size_t>(l.edge)], b); !kept.count(k)) any |= mouths.erase(k) > 0;
            back += any, undo |= any;
        }
        if (!undo) {
            for (const auto& m : now) was[m.key] = m.score;
            break;
        }
        if (round == 3) mouths = kept, corner_r = kept_rounds, make(); // (never seen: rather as it was)
    }
    int left = 0;
    double rest = 0;
    for (const auto& [k, s] : was) left += s > kBad, rest += s;
    log::info("routegen: mouths moved: " + std::to_string(mouths.size()) + " at " + std::to_string(touched.size()) + " crossings (" + std::to_string(back) + " put back), " + std::to_string(parted) + " taken apart; crossings with flaws " +
              std::to_string(bad) + " -> " + std::to_string(left) + ", all flaws " + std::to_string(static_cast<int>(sum)) + " -> " + std::to_string(static_cast<int>(rest)));
}
