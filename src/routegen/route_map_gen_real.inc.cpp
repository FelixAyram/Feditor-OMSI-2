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
        // (in Britain most places to cross have no paint at all: only what is said to be a zebra is one)
        const bool lights = c == "traffic_signals" || tag(n.tags, "crossing:signals") == "yes";
        const bool gb = c == "zebra" || c == "marked" || tag(n.tags, "crossing_ref") == "zebra" || m.rfind("zebra", 0) == 0 || lights;
        v.push_back({id, {fr.to_plane(n.lat, n.lon), !none && (!british || gb), lights}});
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
    if (british) return c.signals;
    return c.signals || (known < 4 && e.cls.surf != 3 && e.highway != "service");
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
void flat_poly(o3d::WritableMesh& m, std::vector<V2d> p, int band); // (route_map_gen_marks.inc.cpp)
} // namespace

// The ones along a block: painted across its street (seen only: nothing to run into).
void Gen::add_zebras(map::MapTileData& t) {
    int n = 0;
    const auto beacon = [&](const Spot& s, double x, bool walk) {
        const V2d p = s.p + right_of(s.d) * x;
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        if (s.kind != 0 || k != TileKey{t.grid_x, t.grid_y}) return;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / "belisha.sco")] = true;
        }
        put(t, sco_dir / "belisha.sco", p, s.z + (walk ? 0.25 : 0.05), heading_of(s.d), {}, 0, true);
    };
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
            return !q.joint && q.edges.size() >= 2 && from_end < (q.mid ? 4.0 : 18.5);
        };
        if ((e.a >= 0 && taken(e.a, at)) || (e.b >= 0 && taken(e.b, e.length - at))) continue;
        const Spot s = spot(e, at);
        if (s.kind != 0) continue;
        const int dm = static_cast<int>(std::lround(e.cls.road_half() * 20));
        // Britain: a give-way line 1 m before it, zigzags of 2 m strokes either way, as many as the street has room for, straight and even
        int strokes = 0;
        bool table = false; // on a hump: a raised one
        const bool italian = pal.style && pal.style->cc == "IT";
        {
            load_notes();
            for (const auto& q : road_notes) table = table || (q.what == 2 && len(q.p - z.p) < 7);
            table = table && at > 4 && at < e.length - 4;
        }
        const double in = table ? 0.7 : 0.0; // (its lines start that much further out)
        if (british)
            for (int k = 8; k >= 2 && !strokes; k -= 2) {
                const double reach = 3.2 + in + 2 * k;
                if (at - reach < 1 || at + reach > e.length - 1) continue;
                const Spot m0 = spot(e, at);
                bool even = true;
                const double up = (spot(e, at + 1.5).z - spot(e, at - 1.5).z) / 3.0;
                for (const double q : {-reach, -reach / 2, reach / 2, reach}) {
                    const Spot s1 = spot(e, at + q);
                    even = even && s1.kind == 0 && std::fabs(cross(m0.d, s1.p - m0.p)) < 0.2 && std::fabs(s1.z - m0.z - up * q) < 0.06;
                }
                if (even) strokes = k;
            }
        const std::string stem = (british ? (z.lights ? "senda_" : "cebra_") + std::string(hong_kong ? "hk" : "gb") + std::to_string(strokes) + (table ? "e" : "") + (e.oneway ? "u_" : left_hand ? "_" : "d_") : std::string(table ? "cebra_e" : "cebra_")) + std::to_string(dm);
        {
            std::lock_guard<std::mutex> lk(g_zebra_mu);
            std::error_code ec;
            if (!fs::exists(sco_dir / (stem + ".sco"), ec)) {
                o3d::WritableMesh m;
                place_materials(m);
                const double full = dm * 0.1 - 0.4, w = full - (hong_kong && dm >= 50 ? 2.0 : 0.0); // (LOOK RIGHT, LOOK LEFT at its ends)
                const int bars = (std::max)(2, static_cast<int>(w));
                const bool studs = british && !hong_kong && z.lights;
                for (const double y : {-1.6, 1.6}) // (at lights: two rows of studs)
                    for (double x = -w / 2; studs && x <= w / 2; x += 0.5) flat_poly(m, {{x - 0.06, y - 0.06}, {x + 0.06, y - 0.06}, {x + 0.06, y + 0.06}, {x - 0.06, y + 0.06}}, 7);
                for (int i = 0; i < bars && !studs; ++i) flat_strip(m, (i + 0.5) * w / bars - w / 2, 0.25, 1.6, table ? 0.062 : 0.0, hong_kong && z.lights ? 5 : 7);
                if (const double w = full; british) {
                    const auto bar = [&](V2d a, V2d b, double hw) {
                        const V2d u = norm(b - a), o = V2d{-u.y, u.x} * hw;
                        flat_poly(m, {a - o, b - o, b + o, a + o}, 7);
                    };
                    for (const int way : {-1, 1}) { // -1: who drives towards +y comes from there
                        if (e.oneway && way > 0) continue;
                        const double kerb = (left_hand ? -1 : 1) * -way * w / 2; // the side they drive on
                        for (double q = 0.1; q + 0.3 < (e.oneway ? w : w / 2); q += studs ? 0.6 : 0.9) { // (a line to stop at, without gaps)
                            const double x0 = e.oneway ? -w / 2 + q : kerb > 0 ? q : -q, x1 = e.oneway ? x0 + 0.6 : x0 + (kerb > 0 ? 0.6 : -0.6);
                            bar({(std::clamp)(x0, -w / 2, w / 2), way * (2.7 + in)}, {(std::clamp)(x1, -w / 2, w / 2), way * (2.7 + in)}, 0.1);
                        }
                    }
                    for (const int way : {-1, 1})
                        for (const double x : {-w / 2 + 0.35, 0.0, w / 2 - 0.35}) {
                            if (x == 0.0 && w < 6) continue;
                            for (int i = 0; i < strokes; ++i) {
                                const double off = i % 2 ? 0.15 : -0.15;
                                bar({x + off, way * (3.2 + in + i * 2.0 + 0.1)}, {x - off, way * (3.2 + in + i * 2.0 + 1.9)}, 0.05);
                            }
                        }
                }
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
        if (table) {
            const std::string under = british ? "meseta_gb_" + std::to_string(dm) + (e.oneway ? "u" : left_hand ? "" : "d") : (italian ? "meseta_it_" : "meseta_") + std::to_string(dm);
            {
                std::lock_guard<std::mutex> lk(g_zebra_mu);
                std::error_code ec;
                if (!fs::exists(sco_dir / (under + ".sco"), ec)) {
                    o3d::WritableMesh m;
                    const double w = dm * 0.05 - 0.05;
                    if (!british) draw_hump(m, 0, w, 2.95, 0.15, 1.15, 0, italian ? 3 : 4, {});
                    else draw_hump(m, 0, w, 2.95, 0.15, 1.15, e.oneway ? 1 : 3, 0, e.oneway ? std::vector<double>{0.0} : std::vector<double>{(left_hand ? -1 : 1) * w * 0.5, (left_hand ? 1 : -1) * w * 0.5});
                    if (!write_ground_sco(sco_dir, under, std::move(m))) return;
                }
            }
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (under + ".sco"))] = true;
            }
            put(t, sco_dir / (under + ".sco"), s.p, s.z + 0.118, heading_of(s.d), {}, 0, true);
            t.objects.back().rotation_deg.y = static_cast<float>(-std::atan(rise) * 180.0 / kPi);
        }
        if (e.cls.side_dm() >= 14) { // the kerb brought down at both ends of it
            const int tone = british ? 2 : 0;
            for (const int side : {-1, 1}) {
                const double walk = e.cls.half_at(side) - e.cls.road_half();
                if (walk < 1.2) continue;
                const int deep = static_cast<int>((std::min)(1.3, walk - 0.3) * 10 + 0.01);
                const std::string drop = "bajada_" + std::to_string(tone) + (table ? "e" : "_" + std::to_string(deep));
                {
                    std::lock_guard<std::mutex> lk(g_zebra_mu);
                    std::error_code ec;
                    if (!fs::exists(sco_dir / (drop + ".sco"), ec) && !(table ? write_drop_sco(sco_dir, drop, tone, true) : street::write_ramp_sco(sco_dir, drop, tone + 1, static_cast<float>(deep) * 0.1f, 0.132f))) return;
                }
                {
                    std::lock_guard<std::mutex> lk(abs_mu);
                    sco_abs[path_utf8(sco_dir / (drop + ".sco"))] = true;
                }
                put(t, sco_dir / (drop + ".sco"), s.p + right_of(s.d) * (side * e.cls.road_half()), s.z + 0.25, heading_of(s.d) + (side > 0 ? 180 : 0), {}, 0, true);
                t.objects.back().rotation_deg.y = static_cast<float>(-std::atan(rise) * side * -180.0 / kPi);
            }
        }
        if (hong_kong && dm >= 50) {
            std::vector<bool> against; // (by lane, from the left)
            for (const auto& l : lanes_of(e.cls, left_hand))
                if (l.typ == 0) against.push_back(l.dir == 1);
            for (const int side : {-1, 1})
                if (!against.empty()) put_look(t, s.p + right_of(s.d) * (side * (e.cls.road_half() - 0.65)), s.z + (table ? 0.19 : 0.124), heading_of(s.d) - side * 90, side < 0 ? rise : -rise, look_right(side, side < 0 ? against.front() : against.back()));
        }
        if (british && !z.lights)
            for (const int side : {-1, 1}) beacon(s, side * (e.cls.road_half() + 0.4), e.cls.side_dm() >= 8);
    }
    // the beacons of the ones the crossings paint at their mouths
    for (std::size_t ei = 0; british && ei < net.edges.size(); ++ei) {
        const auto& e = net.edges[ei];
        if (e.old || e.inner || e.pieces.empty() || e.length < 8 || e.cls.bike || e.cls.side_dm() < 8) continue;
        for (const bool at_b : {false, true}) {
            const int ci = at_b ? e.b : e.a;
            if (ci < 0) continue;
            const auto& c = net.clusters[static_cast<std::size_t>(ci)];
            if (c.joint || c.signals || c.edges.size() < 3 || !zebra_on(ci, static_cast<int>(ei))) continue;
            const Spot s = spot(e, at_b ? e.length - 0.3 : 0.3);
            for (const int side : {-1, 1}) beacon(s, side * (e.cls.road_half() + 0.4), true);
        }
    }
    if (n) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(n) + " zebras along the blocks");
}

// ---- rails ----
// On the ground on their own bed; where they run in a street, or across one, only the rails in its asphalt.
void Gen::lay_rails() {
    tracks.clear();
    open_tracks = 0;
    metro_pts.clear(), metro_at.clear(), metro_halls.clear(), metro_stops.clear();
    Network n;
    find_passages();
    if (!opt.metro) std::erase_if(osm.ways, [](const auto& w) { return tag(w.second.tags, "railway") == "subway"; });
    n.edges = rail_chains();
    const std::size_t chains = n.edges.size();
    {
        double z = 0;
        std::vector<std::pair<V2d, V2d>> plats; // a terminus is all yard tracks on the map: those by a platform are laid
        for (const auto& [id, w] : osm.ways) {
            if ((tag(w.tags, "railway") != "platform" && tag(w.tags, "railway") != "platform_edge") || std::atoi(tag(w.tags, "layer").c_str()) < 0 || tag(w.tags, "tunnel") == "yes") continue;
            for (std::size_t i = 1; i < w.nodes.size(); ++i)
                if (const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]); a != osm.nodes.end() && b != osm.nodes.end())
                    plats.push_back({fr.to_plane(a->second.lat, a->second.lon), fr.to_plane(b->second.lat, b->second.lon)});
        }
        const auto by_platform = [&](const OWay& w) {
            for (std::size_t i = 1; i < w.nodes.size() && !plats.empty(); ++i) {
                const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]);
                if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
                const V2d p = fr.to_plane(a->second.lat, a->second.lon), q = fr.to_plane(b->second.lat, b->second.lon);
                for (double s = 0; s <= len(q - p); s += 10)
                    for (const auto& [u, v] : plats)
                        if (seg_dist(p + norm(q - p) * s, u, v) < 5.0) return true;
            }
            return false;
        };
        auto rest = rail_paths(osm, fr, [&](V2d p) { return tile_near(p, nullptr, 200); }, high_rails, [&](const OWay& w) { // (the tracks beside a line's own go over its bridges too)
            if (on_street_bridge(w)) return true;
            return chains > 0 && std::all_of(w.nodes.begin(), w.nodes.end(), [&](std::int64_t id) {
                const auto it = osm.nodes.find(id);
                return it == osm.nodes.end() || rail_height(fr.to_plane(it->second.lat, it->second.lon), 12, z);
            });
        }, by_platform);
        for (auto& e : rest) n.edges.push_back(std::move(e));
        join_switches(n.edges, chains);
    }
    // those no line runs on: a height of their own along each
    std::vector<std::pair<V2d, double>> yard; // points, one track after another; NaN: a track ends before it
    std::map<std::pair<int, int>, std::vector<int>> yard_at;
    for (std::size_t ei = chains; ei < n.edges.size(); ++ei) {
        const auto& e = n.edges[ei];
        if (tag(e.tags, "railway") != "rail" || e.length < 8 || e.pts.size() < 2) continue;
        const int k = static_cast<int>(std::ceil(e.length / 4));
        const double step = e.length / k;
        std::vector<V2d> p;
        std::vector<double> z;
        std::vector<std::pair<int, double>> street;
        double run = 0;
        std::size_t at = 0;
        for (int i = 0; i <= k; ++i) {
            const double want = step * i;
            while (at + 2 < e.pts.size() && run + len(e.pts[at + 1] - e.pts[at]) < want) run += len(e.pts[at + 1] - e.pts[at]), ++at;
            const double l = len(e.pts[at + 1] - e.pts[at]);
            p.push_back(e.pts[at] + (e.pts[at + 1] - e.pts[at]) * (l > 0 ? (std::clamp)((want - run) / l, 0.0, 1.0) : 0.0));
            z.push_back(natural(p.back()));
            const Beside by = beside(p.back());
            if (on_crossing(p.back())) street.push_back({i, on_plate(p.back(), by.z) - raillevel::kSunk});
            else if (by.side <= 0) street.push_back({i, by.z - raillevel::kSunk});
        }
        z = raillevel::yard_track(std::move(z), step, street);
        yard.push_back({{}, std::nan("")});
        for (int i = 0; i <= k; ++i) {
            yard_at[cell(p[static_cast<std::size_t>(i)])].push_back(static_cast<int>(yard.size()));
            yard.push_back({p[static_cast<std::size_t>(i)], z[static_cast<std::size_t>(i)]});
        }
    }
    yard.push_back({{}, std::nan("")});
    const auto yard_height = [&](V2d p, double& z) {
        double least = 1.0;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = yard_at.find({c.first + a, c.second + b}); it != yard_at.end())
                    for (const int i : it->second)
                        for (const int j : {i - 1, i + 1}) {
                            const auto &q = yard[static_cast<std::size_t>(i)], &r = yard[static_cast<std::size_t>(j)];
                            if (std::isnan(r.second)) continue;
                            const V2d s = r.first - q.first;
                            const double t = (std::clamp)(dot(p - q.first, s) / (std::max)(dot(s, s), 1e-9), 0.0, 1.0), d = len(p - q.first - s * t);
                            if (d < least) least = d, z = q.second + (r.second - q.second) * t;
                        }
        return least < 1.0;
    };
    std::vector<char> deep(n.edges.size(), 0);
    for (std::size_t i = 0; i < own_chains && metro_on; ++i) deep[i] = under_ground(n.edges[i].tags);
    if (metro_on)
        for (auto& e : metro_paths()) n.edges.push_back(std::move(e)), deep.push_back(1);
    if (n.edges.empty()) return;
    std::vector<std::pair<V2d, V2d>> shared; // the tramways that go over by a street's bridge
    for (const auto& [id, w] : osm.ways)
        if (!tag(w.tags, "railway").empty() && on_street_bridge(w))
            for (std::size_t i = 1; i < w.nodes.size(); ++i)
                if (const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]); a != osm.nodes.end() && b != osm.nodes.end())
                    shared.push_back({fr.to_plane(a->second.lat, a->second.lon), fr.to_plane(b->second.lat, b->second.lon)});
    const auto on_shared = [&](V2d p, double& z, double& gap) {
        for (const auto& [a, b] : shared)
            if (seg_dist(p, a, b) < 1.5 && deck_along(p, norm(b - a), 6, z, gap)) return true;
        return false;
    };
    lay_pieces(n, [&](V2d p) {
        if (double z = 0, gap = 0; on_shared(p, z, gap)) return z;
        if (double z = 0; chains > 0 && rail_height(p, 12, z)) return z;
        if (double z = 0; yard_height(p, z)) return z;
        const Beside by = beside(p);
        return by.side <= 0 ? by.z : natural(p);
    });
    if (metro_on) sink_metro(n, deep, own_chains);
    const auto on_deck = [&](V2d p) { // a street up in the air, or over the sunken one
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(i)]; r.lv > 0 && len(p - r.p) < r.half + 1.5) return true;
        return false;
    };
    double m = 0;
    std::vector<Rs> more;
    for (std::size_t ei = 0; ei < n.edges.size(); ++ei) {
        auto& e = n.edges[ei];
        if (e.pieces.empty()) continue;
        const bool line = ei < chains; // (of those with heights of their own)
        Rail cur;
        const Edge whole = e;
        const auto flush = [&] {
            if (!cur.e.pieces.empty()) tracks.push_back(std::move(cur));
            cur = {};
            cur.e = whole;
            cur.e.pieces.clear();
            cur.chain = ei < own_chains ? static_cast<int>(ei) : -1;
            cur.edge = ei;
        };
        const bool mono = is_monorail(whole.tags);
        flush();
        for (const auto& pc : whole.pieces) {
            // cut where it runs into a street and out of it
            const int k = (std::max)(1, static_cast<int>(std::lround(pc.length / 2.0)));
            std::vector<metro::Section> section; // (deep)
            std::vector<int> how; // 0 a bed of its own, 1 in the road, 2 on a deck over a sunken street, -1 nowhere (in one, off the map)
            for (int i = 0; i < k; ++i) {
                const Spot at = spot(whole, pc.s0 + (i + 0.5) * pc.length / k);
                const V2d p = at.p;
                TileKey t;
                fr.tile_of(p, t.first, t.second);
                if (deep[ei]) { // in its tunnel, or not deep enough for one: in a cutting
                    section.push_back(metro_section(ei, pc.s0 + (i + 0.5) * pc.length / k, at, mono));
                    how.push_back(!tile_order.count(t) ? -1 : !section.back().hall && metro_open(at) ? 0 : 4);
                    continue;
                }
                double sunk = 1e9, zs = 0;
                (void)road_gap(p, -1, nullptr, nullptr, true, &sunk, &zs);
                const bool road = beside(p).gap < 0.6;
                // (as far as the ground is cut away beside that street; a street's own deck there has the asphalt for it)
                const bool deck = sunk < 7 && at.z - zs > 3.0 && !road && !on_deck(p);
                // (a tramway of its own beside a street is paved like it, unless the map says it lies in grass or ballast)
                const std::string &rw = tag(whole.tags, "railway"), &sf = tag(whole.tags, "surface"), &emb = tag(whole.tags, "embedded");
                const bool paved = rw == "tram" && emb != "no" && (sf.empty() ? emb == "yes" || british || beside(p).gap < 14.0 : sf != "grass" && sf != "ballast" && sf != "gravel" && sf != "ground" && sf != "dirt");
                double rz = 0;
                const RailZ* const own = chains > 0 ? rail_height(p, 12, rz) : nullptr;
                double dz = 0, dgap = 0;
                if (on_shared(p, dz, dgap)) { // (its rails in that street's asphalt; beside it, on a deck of its own as high)
                    how.push_back(!tile_order.count(t) ? -1 : dgap < 0.6 ? 1 : 2);
                    continue;
                }
                const bool high = own && (own->deck || (road && at.z - beside(p).z > 1.2));
                how.push_back(!tile_order.count(t) ? -1 : deck || high ? 2 : sunk < 1 ? (line ? 2 : -1) : road ? 1 : paved ? 3 : 0);
            }
            for (int i = 0; i < k;) {
                int j = i + 1;
                const auto same = [&](int q) { return section.empty() || how[static_cast<std::size_t>(i)] != 4 || section[static_cast<std::size_t>(q)] == section[static_cast<std::size_t>(i)]; };
                while (j < k && how[static_cast<std::size_t>(j)] == how[static_cast<std::size_t>(i)] && same(j)) ++j;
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
                if (const bool under = how[static_cast<std::size_t>(i)] == 4; deep[ei]) {
                    if (!cur.e.pieces.empty() && under != cur.deep) flush();
                    cur.deep = under;
                    if (under) cur.sections.push_back(section[static_cast<std::size_t>(i)]);
                }
                if (cur.e.pieces.empty()) cur.from = s0;
                q.s0 = cur.e.pieces.empty() ? 0.0 : cur.e.pieces.back().s0 + cur.e.pieces.back().length;
                cur.e.pieces.push_back(q);
                cur.in_road.push_back(static_cast<char>(how[static_cast<std::size_t>(i)]));
                m += q.length;
                i = j;
            }
        }
        flush();
    }
    for (auto& r : tracks) {
        r.e.length = r.e.pieces.back().s0 + r.e.pieces.back().length;
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i)
            for (double s = 0; (r.in_road[i] == 0 || r.in_road[i] == 3) && s < r.e.pieces[i].length; s += 4) {
                const Spot q = spot(r.e, r.e.pieces[i].s0 + s);
                more.push_back({q.p, q.z, 2.0, -1, 0, q.d, 1.8, 0, 0}); // (the ground is levelled for it, nothing is built on it)
            }
    }
    std::stable_partition(tracks.begin(), tracks.end(), [](const Rail& r) { return !r.deep; });
    for (const auto& r : tracks) open_tracks += !r.deep;
    if (metro_on) find_metro_mouths(more), write_metro_splines();
    for (const auto& r : more) {
        rs_grid[cell(r.p)].push_back(static_cast<int>(rs.size()));
        rs.push_back(r);
    }
    plan_rims();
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
    if (fs::exists(lib_dir / "f4_via.sli", ec) && fs::exists(lib_dir / "f4_tranvia.sli", ec) && fs::exists(lib_dir / rail_deck_file(0), ec) && fs::exists(lib_dir / rail_deck_file(3), ec) && fs::exists(lib_dir / "f4_tranvia_losa.sli", ec) && fs::exists(lib_dir / "f4_monorriel.sli", ec)) return out;
    const auto note = [&](const fs::path& p) { // (only what was not there: an enlargement that fails takes these out again)
        if (!fs::exists(p, ec)) out.push_back(p);
    };
    for (const char* f : {"f4_via.sli", "f4_tranvia.sli", rail_deck_file(0), rail_deck_file(1), rail_deck_file(2), rail_deck_file(3), "f4_tranvia_losa.sli", "f4_monorriel.sli"}) note(lib_dir / f);
    for (const char* f : {"f4_via.bmp", "f4_riel.bmp"}) note(lib_dir / "texture" / f);
    (void)write_rails(lib_dir);
    return out;
}

void Gen::put_rails(map::MapTileData& t) const {
    for (const auto& r : tracks)
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i) {
            TileKey k;
            fr.tile_of(r.e.pieces[i].p, k.first, k.second);
            if (k != TileKey{t.grid_x, t.grid_y}) continue;
            auto s = inst_in(r.e, i, k);
            s.sli_path = lib_dir / track_file(r, i);
            s.path_rules.clear();
            s.path_rules.push_back({0, false, "speedlimit", static_cast<float>(rail_speed(r, i)), 0});
            t.splines.push_back(std::move(s));
        }
}

// ---- the way ----
// The game's own route arrows (shown in the game with "route arrows" on), by the rules of route_arrows.hpp: the editor puts
// them on any other map by the same ones.
void Gen::add_arrows(map::MapTileData& t) {
    const auto gen = opt.omsi_root / "Sceneryobjects" / "Generic";
    using arrows::kFile, arrows::kLeft, arrows::kRight, arrows::kDown, arrows::kEnd, arrows::kTurn, arrows::Kind, arrows::Says;
    bool have[4] = {};
    std::error_code ec;
    for (int i = 0; i < 4; ++i) have[i] = fs::exists(gen / kFile[i], ec); // (one that is not installed is left out)
    if (!have[kLeft] && !have[kRight]) return;
    struct Turn { // from the end of one street into another
        int cluster = -1;
        Step a, b;
        double ang = 0; // degrees, > 0 to the left
        V2d d0, d1;
        std::vector<Says> says;
    };
    std::map<std::tuple<int, bool, int, bool>, Turn> turns_at;
    std::set<std::pair<int, bool>> used; // streets a line drives, and which way
    std::set<int> busy;                  // crossings where one turns
    std::set<std::string> all_refs;
    for (const auto& r : routes) {
        if (r.nearby || is_place(r.v)) continue;
        std::string to = r.v.to;
        if (to.empty() && !r.stops.empty()) to = stops[static_cast<std::size_t>(r.stops.back().second)].name;
        all_refs.insert(r.v.ref);
        for (const auto& q : r.steps)
            if (q.edge >= 0) used.insert({q.edge, q.fwd});
        for (std::size_t i = 0; i + 1 < r.steps.size(); ++i) {
            const Step &a = r.steps[i], &b = r.steps[i + 1];
            if (a.edge < 0 || b.edge < 0) continue;
            const auto &x = net.edges[static_cast<std::size_t>(a.edge)], &y = net.edges[static_cast<std::size_t>(b.edge)];
            if (x.pieces.empty() || y.pieces.empty() || y.roundabout) continue; // (into a large ring, on round it: one goes the only way there is)
            const int c = a.fwd ? x.b : x.a;
            if (c < 0 || c != (b.fwd ? y.a : y.b) || net.clusters[static_cast<std::size_t>(c)].edges.size() < 3) continue; // (a bend: nothing to choose)
            const Spot out = spot(x, a.fwd ? x.length : 0), in = spot(y, b.fwd ? 0 : y.length);
            Turn q;
            q.cluster = c, q.a = a, q.b = b;
            q.d0 = a.fwd ? out.d : out.d * -1.0, q.d1 = b.fwd ? in.d : in.d * -1.0;
            q.ang = std::atan2(cross(q.d0, q.d1), dot(q.d0, q.d1)) * 180.0 / kPi;
            if (std::fabs(q.ang) >= kTurn) busy.insert(c);
            auto& v = turns_at.try_emplace({a.edge, a.fwd, b.edge, b.fwd}, q).first->second.says;
            if (std::none_of(v.begin(), v.end(), [&](const Says& o) { return o.ref == r.v.ref && o.to == to; })) v.push_back({r.v.ref, to});
        }
    }
    const auto text_of = [&](const std::vector<Says>& says) { return arrows::text_of(says, all_refs.size() > 1); };
    const auto hang = [&](Kind k, V2d p, V2d d, double road, std::vector<std::string> says) {
        TileKey at;
        fr.tile_of(p, at.first, at.second);
        if (!have[k] || at != TileKey{t.grid_x, t.grid_y}) return;
        // (from the ground there, as theirs; over a bridge or in a cutting from the road)
        const double g = terrain(p);
        put(t, gen / kFile[k], p, std::fabs(g - road) < 3 ? g : road, heading_of(d), std::move(says), 0, true);
    };
    std::map<std::tuple<int, bool, bool>, int> hung; // (street, its way, to the left) -> signs that hang there already
    std::set<std::pair<int, bool>> closed;           // streets that have it told already
    for (const auto& [key, q] : turns_at) {
        const auto &x = net.edges[static_cast<std::size_t>(q.a.edge)], &y = net.edges[static_cast<std::size_t>(q.b.edge)];
        const auto& c = net.clusters[static_cast<std::size_t>(q.cluster)];
        const Spot out = spot(x, q.a.fwd ? x.length : 0), in = spot(y, q.b.fwd ? 0 : y.length);
        if (std::fabs(q.ang) < kTurn) {
            if (!busy.count(q.cluster)) continue;
            const double into = (std::min)(arrows::kDownIn, y.length * 0.5);
            const Spot s = spot(y, q.b.fwd ? into : y.length - into);
            const V2d d = q.b.fwd ? s.d : s.d * -1.0;
            hang(kDown, s.p + right_of(d) * (y.oneway ? 0.0 : (left_hand ? -0.5 : 0.5) * y.cls.road_half()), d, s.z, {game_name(text_of(q.says))});
            continue;
        }
        // the street ahead, where there is one
        int ahead = -1;
        double best = 0.82; // 35 degrees
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty() || e.a == e.b || ei == q.a.edge || ei == q.b.edge) continue;
            const Spot s = spot(e, e.a == q.cluster ? 0 : e.length);
            if (const double k = dot(e.a == q.cluster ? s.d : s.d * -1.0, q.d0); k > best) best = k, ahead = ei;
        }
        // where its line meets the other street's, and on from there: 10 m, or as far as the houses across
        const double cr = cross(q.d0, q.d1);
        double far_ = std::fabs(cr) > 0.4 ? cross(in.p - out.p, q.d1) / cr : dot(c.c - out.p, q.d0);
        far_ = (std::clamp)(far_, 2.0, 60.0);
        double past = arrows::past(ahead >= 0, y.cls.half());
        if (c.round) past = (std::max)(past, c.ring_r + c.ring_w * 0.5 + 1.0);
        const bool left = q.ang > 0;
        const int n = hung[{q.a.edge, q.a.fwd, left}]++; // (two streets to the same side: one sign next to the other)
        const V2d p = out.p + q.d0 * (far_ + past) + right_of(q.d0) * ((left ? -1.0 : 1.0) * (arrows::kSide + arrows::kNext * n));
        hang(left ? kLeft : kRight, p, q.d0, out.z, {game_name(text_of(q.says))});
        if (ahead < 0) continue;
        const auto& e = net.edges[static_cast<std::size_t>(ahead)];
        // (the street ahead: "not this way", when no line goes in there and one could)
        if (const bool on = e.a == q.cluster; !used.count({ahead, on}) && (on ? e.cls.fwd : e.cls.back) > 0 && closed.insert({ahead, on}).second) {
            const double into = (std::min)(arrows::kEndIn, e.length * 0.6);
            const Spot s = spot(e, on ? into : e.length - into);
            hang(kEnd, s.p, on ? s.d : s.d * -1.0, s.z, {});
        }
    }
}
