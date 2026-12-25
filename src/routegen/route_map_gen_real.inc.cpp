// Part of route_map_gen.cpp: what OpenStreetMap says is really there: the zebras, the railways and tramways, and the lines'
// own direction arrows. (The water is in route_map_gen_water.inc.cpp.)

// ---- zebras ----
void Gen::load_zebras() {
    zebras.clear();
    zebra_grid.clear();
    std::vector<std::pair<std::int64_t, Zebra>> v;
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty()) continue;
        const std::string &h = tag(n.tags, "highway"), &c = tag(n.tags, "crossing"), &m = tag(n.tags, "crossing:markings");
        if (h != "crossing" && c.empty()) continue;
        if (tag(n.tags, "railway") == "level_crossing" || tag(n.tags, "railway") == "crossing") continue;
        const bool none = c == "no" || c == "unmarked" || c == "informal" || m == "no";
        v.push_back({id, {fr.to_plane(n.lat, n.lon), !none}});
    }
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [id, z] : v) {
        zebra_grid[cell(z.p)].push_back(static_cast<int>(zebras.size()));
        zebras.push_back(z);
    }
    log::info("routegen: " + std::to_string(zebras.size()) + " pedestrian crossings mapped");
    if (!case_dir.empty())
        for (std::size_t i = 0; i < net.clusters.size(); ++i) { // (every place streets meet, a crossing or not)
            const auto& c = net.clusters[i];
            std::string s = "place " + std::to_string(i) + " at " + std::to_string(static_cast<int>(c.c.x)) + "," + std::to_string(static_cast<int>(c.c.y)) + " nodes " + std::to_string(c.nodes.size()) + (c.joint ? " joint" : "") + (c.round ? " round" : "") + " |";
            for (const int ei : c.edges) {
                const auto& e = net.edges[static_cast<std::size_t>(ei)];
                s += " " + std::to_string(ei) + ":" + std::to_string(e.a) + "-" + std::to_string(e.b) + " " + e.highway + " " + std::to_string(static_cast<int>(e.length)) + "m p" + std::to_string(e.pieces.size()) + (e.oneway ? " >" : "") + (e.roundabout ? " ring" : "") + ",";
            }
            log::info(s);
        }
    }

// Has this road a zebra where it comes into that crossing? Where nobody has mapped any round there: yes, as before.
bool Gen::zebra_on(int ci, int ei) const {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    const auto& e = net.edges[static_cast<std::size_t>(ei)];
    const auto k = cell(c.c);
    bool no = false;
    const bool b = e.b == ci && e.a != ci;
    const double reach = (b ? e.cut_b : e.cut_a) + 18;
    int known = 0;
    for (int a = -7; a <= 7; ++a)
        for (int q = -7; q <= 7; ++q) {
            const auto it = zebra_grid.find({k.first + a, k.second + q});
            if (it == zebra_grid.end()) continue;
            known += static_cast<int>(it->second.size());
            if (std::abs(a) > 2 || std::abs(q) > 2) continue;
            for (const int i : it->second) {
                const Zebra& z = zebras[static_cast<std::size_t>(i)];
                double s = 0;
                for (std::size_t j = 1; j < e.pts.size() && s < reach; ++j) {
                    const V2d p0 = b ? e.pts[e.pts.size() - j] : e.pts[j - 1], p1 = b ? e.pts[e.pts.size() - 1 - j] : e.pts[j];
                    double t = 0;
                    const double l = len(p1 - p0), d = seg_dist(z.p, p0, p1, &t);
                    if (d < 4.0 && s + t * l < reach && (t > 0 || j > 1 || d < 1.0)) {
                        if (z.painted) return true;
                        no = true;
                    }
                    s += l;
                }
            }
        }
    if (no) return false;
    return c.signals || known < 4;
}

namespace {
// a flat strip of one colour of the plaza's texture, seen from above only
void flat_strip(o3d::WritableMesh& m, double cx, double hw, double hl, double z, int band) {
    const auto a = static_cast<std::uint32_t>(m.vertices.size());
    const double x[4] = {cx - hw, cx + hw, cx + hw, cx - hw}, y[4] = {-hl, -hl, hl, hl};
    for (int i = 0; i < 4; ++i) {
        o3d::Vertex v{};
        v.position[0] = static_cast<float>(x[i]), v.position[1] = static_cast<float>(y[i]), v.position[2] = static_cast<float>(z);
        v.normal[2] = 1.f;
        v.uv[0] = i == 1 || i == 2 ? 0.5f : 0.f;
        v.uv[1] = (static_cast<float>(band) + (i >= 2 ? 0.08f : 0.92f)) / 8.f;
        m.vertices.push_back(v);
    }
    m.triangles.push_back({a, a + 1, a + 2, 0});
    m.triangles.push_back({a, a + 2, a + 3, 0});
}
std::mutex g_zebra_mu;
} // namespace

// The ones along a block: painted across its street (seen only: nothing to run into).
void Gen::add_zebras(map::MapTileData& t) {
    int n = 0;
    for (const auto& z : zebras) {
        TileKey k;
        fr.tile_of(z.p, k.first, k.second);
        if (!z.painted || k != TileKey{t.grid_x, t.grid_y}) continue;
        int ei = -1;
        double best = 6;
        const auto c = cell(z.p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(i)]; r.edge >= 0 && r.lv == 0 && len(r.p - z.p) < best) best = len(r.p - z.p), ei = r.edge;
        if (ei < 0) continue;
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        double at = -1, gap = 3.0;
        for (double s = 3; s < e.length - 3; s += 0.5)
            if (const double d = len(spot(e, s).p - z.p); d < gap) gap = d, at = s;
        if (at < 0 || e.cls.rank >= 3) continue;
        const auto taken = [&](int cl, double from_end) { // (that crossing has painted it at its mouth)
            const auto& q = net.clusters[static_cast<std::size_t>(cl)];
            return !q.joint && q.edges.size() >= 2 && from_end < 18.5;
        };
        if ((e.a >= 0 && taken(e.a, at)) || (e.b >= 0 && taken(e.b, e.length - at))) continue;
        const Spot s = spot(e, at);
        if (s.kind != 0) continue;
        const int dm = static_cast<int>(std::lround(e.cls.road_half() * 20));
        const std::string stem = "cebra_" + std::to_string(dm);
        {
            std::lock_guard<std::mutex> lk(g_zebra_mu);
            std::error_code ec;
            if (!fs::exists(sco_dir / (stem + ".sco"), ec)) {
                o3d::WritableMesh m;
                place_materials(m);
                const double w = dm * 0.1 - 0.4;
                const int bars = (std::max)(2, static_cast<int>(w));
                for (int i = 0; i < bars; ++i) flat_strip(m, (i + 0.5) * w / bars - w / 2, 0.25, 1.6, 0.0, 7);
                if (!write_house_sco(sco_dir, stem, std::move(m), true)) return;
            }
        }
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        const double rise = (spot(e, at + 1.5).z - spot(e, at - 1.5).z) / 3.0;
        put(t, sco_dir / (stem + ".sco"), s.p, s.z + 0.118, heading_of(s.d), {}, 0, true);
        t.objects.back().rotation_deg.y = static_cast<float>(-std::atan(rise) * 180.0 / kPi);
        ++n;
    }
    if (n) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(n) + " zebras along the blocks");
}

// ---- rails ----
// On the ground on their own bed; where they run in a street, or across one, only the rails in its asphalt.
void Gen::lay_rails() {
    tracks.clear();
    Network n;
    n.edges = rail_paths(osm, fr, [&](V2d p) { return tile_near(p, nullptr, 200); });
    if (n.edges.empty()) return;
    lay_pieces(n, [&](V2d p) {
        const Beside by = beside(p);
        return by.side <= 0 ? by.z : natural(p);
    });
    double m = 0;
    std::vector<Rs> more;
    for (auto& e : n.edges) {
        if (e.pieces.empty()) continue;
        Rail cur;
        const Edge whole = e;
        const auto flush = [&] {
            if (!cur.e.pieces.empty()) tracks.push_back(std::move(cur));
            cur = {};
            cur.e = whole;
            cur.e.pieces.clear();
        };
        flush();
        for (const auto& pc : whole.pieces) {
            // cut where it runs into a street and out of it
            const int k = (std::max)(1, static_cast<int>(std::lround(pc.length / 2.0)));
            std::vector<int> how; // 0 a bed of its own, 1 in the road, -1 nowhere (over a sunken street, off the map)
            for (int i = 0; i < k; ++i) {
                const V2d p = spot(whole, pc.s0 + (i + 0.5) * pc.length / k).p;
                TileKey t;
                fr.tile_of(p, t.first, t.second);
                double sunk = 1e9, zs = 0;
                (void)road_gap(p, -1, nullptr, nullptr, true, &sunk, &zs);
                how.push_back(!tile_order.count(t) || sunk < 1 ? -1 : beside(p).gap < 0.6 ? 1 : 0);
            }
            for (int i = 0; i < k;) {
                int j = i + 1;
                while (j < k && how[static_cast<std::size_t>(j)] == how[static_cast<std::size_t>(i)]) ++j;
                if (how[static_cast<std::size_t>(i)] < 0) {
                    flush();
                    i = j;
                    continue;
                }
                const double s0 = pc.s0 + i * pc.length / k, s1 = pc.s0 + j * pc.length / k;
                const Spot a = spot(whole, s0 + 1e-6), b = spot(whole, s1 - 1e-6);
                Piece q = pc;
                q.p = a.p, q.heading = heading_of(a.d), q.length = s1 - s0, q.z = a.z, q.z1 = b.z, q.kind = 0;
                const auto slope = [&](double s) {
                    const double x = (std::clamp)(s, pc.s0 + 0.05, pc.s0 + pc.length - 0.05);
                    return (spot(whole, x + 0.04).z - spot(whole, x - 0.04).z) / 0.08;
                };
                q.g0 = i == 0 ? pc.g0 : slope(s0), q.g1 = j == k ? pc.g1 : slope(s1);
                q.id = next_id++;
                q.s0 = cur.e.pieces.empty() ? 0.0 : cur.e.pieces.back().s0 + cur.e.pieces.back().length;
                cur.e.pieces.push_back(q);
                cur.in_road.push_back(how[static_cast<std::size_t>(i)] == 1);
                m += q.length;
                i = j;
            }
        }
        flush();
    }
    for (auto& r : tracks) {
        r.e.length = r.e.pieces.back().s0 + r.e.pieces.back().length;
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i)
            for (double s = 0; !r.in_road[i] && s < r.e.pieces[i].length; s += 4) {
                const Spot q = spot(r.e, r.e.pieces[i].s0 + s);
                more.push_back({q.p, q.z, 2.0, -1, 0, q.d, 1.8, 0, 0}); // (the ground is levelled for it, nothing is built on it)
            }
    }
    for (const auto& r : more) {
        rs_grid[cell(r.p)].push_back(static_cast<int>(rs.size()));
        rs.push_back(r);
    }
    if (m > 0) {
        char b[120];
        std::snprintf(b, sizeof(b), tr_lit("Vías de tren y tranvía: %.1f km"), m / 1000);
        job.note(b);
        log::info("routegen: rails: " + std::to_string(static_cast<int>(m)) + " m in " + std::to_string(tracks.size()) + " stretches");
    }
}

std::vector<fs::path> Gen::write_rail_road() const {
    std::vector<fs::path> out;
    if (tracks.empty()) return out;
    std::error_code ec;
    if (fs::exists(lib_dir / "f4_via.sli", ec) && fs::exists(lib_dir / "f4_tranvia.sli", ec)) return out;
    (void)write_rails(lib_dir);
    for (const char* f : {"f4_via.sli", "f4_tranvia.sli"}) out.push_back(lib_dir / f);
    for (const char* f : {"f4_via.bmp", "f4_riel.bmp"}) out.push_back(lib_dir / "texture" / f);
    return out;
}

void Gen::put_rails(map::MapTileData& t) const {
    for (const auto& r : tracks)
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i) {
            TileKey k;
            fr.tile_of(r.e.pieces[i].p, k.first, k.second);
            if (k != TileKey{t.grid_x, t.grid_y}) continue;
            auto s = inst_in(r.e, i, k);
            s.sli_path = lib_dir / (r.in_road[i] ? "f4_tranvia.sli" : "f4_via.sli");
            s.path_rules.clear();
            t.splines.push_back(std::move(s));
        }
}

// ---- the way ----
// The game's own arrows over the street before each turn of a line, as Grundorf and Spandau have them: the line and where it
// goes. (Shown in the game with "route arrows" on.)
void Gen::add_arrows(map::MapTileData& t) {
    const auto gen = opt.omsi_root / "Sceneryobjects" / "Generic";
    std::error_code ec;
    if (!fs::exists(gen / "routearrow_L.sco", ec) || !fs::exists(gen / "routearrow_R.sco", ec)) return;
    std::map<std::tuple<int, bool, bool>, std::vector<std::string>> turn_at; // (edge, its way, to the left) -> what it says
    std::map<std::tuple<int, bool, bool>, std::vector<std::string>> refs;
    for (const auto& r : routes) {
        if (r.nearby || is_place(r.v)) continue;
        std::string to = r.v.to;
        if (to.empty() && !r.stops.empty()) to = stops[static_cast<std::size_t>(r.stops.back().second)].name;
        // lines of some 12 letters, broken between words ('@' in the game's text)
        std::vector<std::string> rows;
        std::istringstream words(to);
        for (std::string w; words >> w;) {
            if (!rows.empty() && rows.back().size() + w.size() < 12) rows.back() += " " + w;
            else rows.push_back(w);
        }
        if (rows.size() > 2) rows.resize(2);
        std::string says = r.v.ref;
        for (const auto& w : rows) says += (says.empty() ? "" : "@") + w;
        for (std::size_t i = 0; i + 1 < r.steps.size(); ++i) {
            const Step &a = r.steps[i], &b = r.steps[i + 1];
            if (a.edge < 0 || b.edge < 0) continue;
            const auto &x = net.edges[static_cast<std::size_t>(a.edge)], &y = net.edges[static_cast<std::size_t>(b.edge)];
            if (x.pieces.empty() || y.pieces.empty()) continue;
            const Spot out = spot(x, a.fwd ? x.length : 0), in = spot(y, b.fwd ? 0 : y.length);
            const V2d d0 = a.fwd ? out.d : out.d * -1.0, d1 = b.fwd ? in.d : in.d * -1.0;
            const double ang = std::atan2(cross(d0, d1), dot(d0, d1)) * 180.0 / kPi; // > 0 to the left
            if (std::fabs(ang) < 35) continue;
            const std::tuple<int, bool, bool> key{a.edge, a.fwd, ang > 0};
            auto &v = turn_at[key], &q = refs[key];
            if (std::find(v.begin(), v.end(), says) == v.end()) v.push_back(says);
            if (std::find(q.begin(), q.end(), r.v.ref) == q.end()) q.push_back(r.v.ref);
        }
    }
    for (const auto& [key, says] : turn_at) {
        const auto& [ei, fwd, left] = key;
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        const double back = (std::min)(12.0, e.length * 0.5);
        const Spot s = spot(e, fwd ? e.length - back : back);
        const V2d d = fwd ? s.d : s.d * -1.0;
        // over the lanes of its own way
        const V2d p = s.p + right_of(d) * (e.oneway ? 0.0 : (left_hand ? -0.5 : 0.5) * e.cls.road_half());
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        if (k != TileKey{t.grid_x, t.grid_y}) continue;
        std::string text = says[0];
        if (says.size() > 1) { // several lines turn here: their numbers
            text.clear();
            std::size_t row = 0;
            for (const auto& q : refs.at(key)) {
                if (row > 0 && row + q.size() > 10) text += "@", row = 0;
                else if (!text.empty()) text += " ", ++row;
                text += q, row += q.size();
            }
        }
        put(t, gen / (left ? "routearrow_L.sco" : "routearrow_R.sco"), p, s.z + 0.1, heading_of(d), {to_ansi(text)}, 0, true);
    }
}
