// Part of route_map_gen.cpp: the hill over a tunnel. The ground is a grid of heights, one at every point: to let the road
// through it is cut away down to it (make_ground), and the tunnel's own spline only closes over that as a flat lid, no more
// than 30 m up. Under a mountain that was a gorge with the sky over it. Here the cut is closed again with the hill's own
// slope, and where the road goes in stands a wall of concrete with its mouth.

std::string Gen::hill_texture() {
    std::call_once(hill_once, [&] {
        std::error_code ec;
        const fs::path to = sco_dir / "texture";
        fs::create_directories(to, ec);
        const auto bring = [&](const fs::path& from, const std::string& name) {
            if (!fs::exists(from, ec)) return false;
            if (!fs::exists(to / name, ec)) fs::copy_file(from, to / name, ec);
            return fs::exists(to / name, ec);
        };
        if (const char* lawn = first_there(opt.omsi_root / "Texture", {kLawns[0], kLawns[1], kLawns[2], kLawns[3], kLawns[4]}))
            if (const std::string name = "f4_ladera" + omsi::path_utf8(fs::path(lawn).extension()); bring(opt.omsi_root / "Texture" / lawn, name)) hill_tex = name;
        if (hill_tex.empty() && bring(lib_dir / "texture" / "f4_pasto_seco.bmp", "f4_ladera.bmp")) hill_tex = "f4_ladera.bmp";
        if (hill_tex.empty()) hill_tex = "f4_hormigon.bmp";
        (void)write_concrete(to);
    });
    return hill_tex;
}

void Gen::add_tunnels(map::MapTileData& t) {
    constexpr double kOver = 12.5; // past the tunnel's walls: as far as the cut may reach (5.2 m and the grid's next point)
    int n = 0, faces = 0;
    const auto deep = [&](int ei, bool at_a) { // is that end of the street inside a tunnel?
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        return !e.pieces.empty() && (at_a ? e.pieces.front() : e.pieces.back()).kind > 100;
    };
    const auto goes_on = [&](int ei, bool at_a) { // another tunnel follows there
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        const int c = at_a ? e.a : e.b;
        if (c < 0) return false;
        for (const int o : net.clusters[static_cast<std::size_t>(c)].edges) {
            const auto& f = net.edges[static_cast<std::size_t>(o)];
            if (o != ei && ((f.a == c && deep(o, true)) || (f.b == c && deep(o, false)))) return true;
        }
        return false;
    };
    for (std::size_t ei = 0; ei < net.edges.size(); ++ei) {
        const auto& e = net.edges[ei];
        if (e.inner || !e.tunnel || e.pieces.empty()) continue;
        const double L = 0.1 * e.cls.side_l_dm, R = 0.1 * e.cls.side_r_dm, hl = e.cls.road_half() + (L > 0 ? L : 0.35), hr = e.cls.road_half() + (R > 0 ? R : 0.35);
        for (std::size_t i = 0; i < e.pieces.size(); ++i) {
            const Piece& pc = e.pieces[i];
            if (pc.kind <= 100) continue;
            const Spot mid = spot(e, pc.s0 + pc.length * 0.5);
            TileKey k;
            fr.tile_of(mid.p, k.first, k.second);
            if (k != TileKey{t.grid_x, t.grid_y}) continue;
            const double inside = (std::min)(5.4, (pc.kind - 100) * 0.5 - 0.6), scale = fr.scale(t.grid_y);
            std::vector<double> xs;
            const int across = static_cast<int>(std::ceil((hl + hr + 2 * kOver) / 2.5));
            for (int q = 0; q <= across; ++q) xs.push_back(-hl - kOver + (hl + hr + 2 * kOver) * q / across);
            xs.insert(xs.end(), {-hl, hr});
            std::sort(xs.begin(), xs.end());
            xs.erase(std::unique(xs.begin(), xs.end(), [](double a, double b) { return b - a < 0.05; }), xs.end());
            const auto top = [&](const Spot& s, double x) {
                const V2d p = s.p + right_of(s.d) * x;
                const double z = natural(p);
                if (x <= xs.front() + 0.01 || x >= xs.back() - 0.01) return z - 0.35; // (its edge goes into the ground beside it)
                if (road_gap(p, static_cast<int>(ei), nullptr, nullptr, true) < 1.5) return z - 0.25; // (a street up there has its own surface)
                return x > -hl - 0.6 && x < hr + 0.6 ? (std::max)(z - 0.05, s.z + inside + 0.2) : z - 0.05;
            };
            o3d::WritableMesh m;
            for (const std::string& f : {hill_texture(), std::string("f4_hormigon.bmp")}) {
                o3d::Material mt{};
                for (float& d : mt.fixed.diffuse) d = 1.f;
                mt.fixed.power = 5.f;
                mt.texture = f;
                m.materials.push_back(mt);
            }
            const auto point = [&](V2d p, double z, const std::array<double, 3>& up, double u, double v) {
                o3d::Vertex q{};
                q.position[0] = static_cast<float>((p.x - mid.p.x) * scale), q.position[1] = static_cast<float>((p.y - mid.p.y) * scale), q.position[2] = static_cast<float>(z - mid.z);
                for (int j = 0; j < 3; ++j) q.normal[j] = static_cast<float>(up[static_cast<std::size_t>(j)]);
                q.uv[0] = static_cast<float>(u), q.uv[1] = static_cast<float>(v);
                m.vertices.push_back(q);
                return static_cast<std::uint32_t>(m.vertices.size() - 1);
            };
            // the hill (its picture lies as the ground's does, without a seam from one piece to the next)
            const int along = (std::max)(1, static_cast<int>(std::ceil(pc.length / 2.5)));
            const auto w = static_cast<std::uint32_t>(xs.size());
            for (int j = 0; j <= along; ++j) {
                const Spot s = spot(e, pc.s0 + (std::min)(pc.length * j / along, pc.length - 1e-4));
                for (const double x : xs) {
                    const V2d p = s.p + right_of(s.d) * x;
                    const double gx = (natural(p + V2d{1.5, 0}) - natural(p - V2d{1.5, 0})) / 3, gy = (natural(p + V2d{0, 1.5}) - natural(p - V2d{0, 1.5})) / 3, l = std::sqrt(gx * gx + gy * gy + 1);
                    point(p, top(s, x), {-gx / l, -gy / l, 1 / l}, p.x / 8, p.y / 8);
                }
                if (j == 0) continue;
                const std::uint32_t a = static_cast<std::uint32_t>(j - 1) * w, b = a + w;
                for (std::uint32_t q = 0; q + 1 < w; ++q) m.triangles.push_back({a + q, a + q + 1, b + q + 1, 0}), m.triangles.push_back({a + q, b + q + 1, b + q, 0});
            }
            // Another carriageway beside it at the mouth (its own tunnel begins farther on, or it has none): this one's wall stood
            // across its lanes. How high it is there (-1e9: none)
            const auto lane_by = [&](V2d p, double z) {
                double at = -1e9;
                const auto c0 = cell(p);
                for (int a = -1; a <= 1; ++a)
                    for (int b = -1; b <= 1; ++b)
                        if (const auto it = rs_grid.find({c0.first + a, c0.second + b}); it != rs_grid.end())
                            for (const int q : it->second) {
                                const Rs& o = rs[static_cast<std::size_t>(q)];
                                if (o.edge == static_cast<int>(ei) || std::fabs(o.z - z) > 3.5) continue;
                                const V2d v = p - o.p;
                                const double side = dot(v, right_of(o.d));
                                if (std::fabs(dot(v, o.d)) < 5 && std::fabs(side) < o.road + (side < 0 ? o.wl : o.wr) + 0.3) at = (std::max)(at, o.z);
                            }
                return at;
            };
            // its mouth, seen from outside
            const auto face = [&](bool first) {
                const Spot s = spot(e, first ? pc.s0 : pc.s0 + pc.length - 1e-4);
                const V2d out = first ? s.d * -1.0 : s.d;
                for (std::size_t q = 0; q + 1 < xs.size(); ++q) {
                    const double x0 = xs[q], x1 = xs[q + 1], x = (x0 + x1) / 2;
                    double low = s.z + (x > -hl && x < hr ? inside : -0.3);
                    if (x <= -hl || x >= hr)
                        for (int j = 0; j <= 4; ++j)
                            if (const double z = lane_by(s.p + right_of(s.d) * (x0 + (x1 - x0) * j / 4), s.z); z > -1e8) low = (std::max)(low, z + 5.0);
                    const double z0 = top(s, x0) + 0.05, z1 = top(s, x1) + 0.05;
                    if (z0 <= low + 0.02 && z1 <= low + 0.02) continue;
                    const V2d a = s.p + right_of(s.d) * x0, b = s.p + right_of(s.d) * x1;
                    const std::array<double, 3> up{out.x, out.y, 0};
                    const std::uint32_t v0 = point(a, low, up, x0 / 4, -low / 4), v1 = point(b, low, up, x1 / 4, -low / 4), v2 = point(b, (std::max)(z1, low), up, x1 / 4, -z1 / 4),
                                        v3 = point(a, (std::max)(z0, low), up, x0 / 4, -z0 / 4);
                    if (first) m.triangles.push_back({v0, v1, v2, 1}), m.triangles.push_back({v0, v2, v3, 1});
                    else m.triangles.push_back({v1, v0, v3, 1}), m.triangles.push_back({v1, v3, v2, 1});
                }
                ++faces;
            };
            if (i == 0 ? !goes_on(static_cast<int>(ei), true) : e.pieces[i - 1].kind <= 100) face(true);
            if (i + 1 == e.pieces.size() ? !goes_on(static_cast<int>(ei), false) : e.pieces[i + 1].kind <= 100) face(false);
            const std::string stem = "ladera_" + std::to_string(pc.id);
            if (!write_house_sco(sco_dir, stem, std::move(m), true)) continue;
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            put(t, sco_dir / (stem + ".sco"), mid.p, mid.z, 0, {}, 0, true);
            ++n;
        }
    }
    if (n) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": hill over " + std::to_string(n) + " pieces of tunnel, " + std::to_string(faces) + " mouths");
}
