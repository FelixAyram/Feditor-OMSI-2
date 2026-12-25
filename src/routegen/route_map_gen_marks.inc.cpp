// Part of route_map_gen.cpp: what is painted on the streets beside their own lines: the lanes' arrows, the give-way teeth,
// the word before a stop, humps, yellow boxes. Only where OpenStreetMap or the photo has them.

// A box of yellow lines on the crossing: yellow in every quarter of its middle, and asphalt between it.
bool Gen::yellow_box(int ci) const {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    if (c.joint || c.round || c.edges.size() < 3 || !has_aerial(c.c)) return false;
    int hit[4] = {}, all = 0;
    for (double y = -6; y <= 6; y += 0.4)
        for (double x = -6; x <= 6; x += 0.4) {
            const Rgb k = color(c.c + V2d{x, y}, 0);
            ++all;
            if (k.r > 118 && k.r - k.b > 42 && k.g - k.b > 26 && k.g > k.r * 0.72f && k.g < k.r * 1.02f) ++hit[(x > 0 ? 1 : 0) + (y > 0 ? 2 : 0)];
        }
    const int sum = hit[0] + hit[1] + hit[2] + hit[3];
    return sum * 100 > all * 9 && sum * 100 < all * 55 && *std::min_element(hit, hit + 4) * 4 * 100 > all * 5;
}

namespace {
constexpr int kPaintWhite = 7, kPaintYellow = 5; // (bands of f4_plaza.bmp)

void flat_poly(o3d::WritableMesh& m, std::vector<V2d> p, int band) { // convex, seen from above
    double a = 0;
    for (std::size_t i = 0; i < p.size(); ++i) a += cross(p[i], p[(i + 1) % p.size()]);
    if (a < 0) std::reverse(p.begin(), p.end());
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (const V2d q : p) {
        o3d::Vertex v{};
        v.position[0] = static_cast<float>(q.x), v.position[1] = static_cast<float>(q.y);
        v.normal[2] = 1.f;
        v.uv[0] = static_cast<float>(0.25 + q.x * 0.1), v.uv[1] = (static_cast<float>(band) + 0.5f) / 8.f;
        m.vertices.push_back(v);
    }
    for (std::uint32_t i = 1; i + 1 < p.size(); ++i) m.triangles.push_back({at, at + i, at + i + 1, 0});
}

// An arrow 5 m long towards +y. ways: 1 to the right, 2 straight on, 4 to the left
void draw_arrow(o3d::WritableMesh& m, int ways) {
    const double top = ways & 2 ? 1.25 : 0.5;
    flat_poly(m, {{-0.08, -2.5}, {0.08, -2.5}, {0.08, top}, {-0.08, top}}, kPaintWhite);
    if (ways & 2) flat_poly(m, {{-0.32, 1.2}, {0.32, 1.2}, {0, 2.5}}, kPaintWhite);
    const double y = ways & 2 ? -0.55 : 0.5; // (where it bends off)
    for (const int s : {1, -1}) {
        if (!(ways & (s > 0 ? 1 : 4))) continue;
        flat_poly(m, {{s * 0.02, y - 0.25}, {s * 0.02, y + 0.1}, {s * 0.5, y + 0.75}, {s * 0.5, y + 0.4}}, kPaintWhite);
        flat_poly(m, {{s * 0.48, y + 0.05}, {s * 0.48, y + 1.1}, {s * 1.0, y + 0.72}}, kPaintWhite);
    }
}
std::mutex g_marks_mu;
} // namespace

void Gen::add_marks(map::MapTileData& t) {
    const TileKey here{t.grid_x, t.grid_y};
    const auto in_tile = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        return k == here;
    };
    std::call_once(notes_once, [&] {
        for (const auto& [id, n] : osm.nodes) {
            if (n.tags.empty()) continue;
            const std::string &h = tag(n.tags, "highway"), &c = tag(n.tags, "traffic_calming");
            const int what = h == "stop" ? 0 : h == "give_way" ? 1 : c == "bump" || c == "hump" || c == "table" || c == "cushion" ? 2 : -1;
            if (what >= 0) road_notes.push_back({fr.to_plane(n.lat, n.lon), what});
        }
        std::sort(road_notes.begin(), road_notes.end(), [](const RoadNote& a, const RoadNote& b) { return std::tie(a.p.x, a.p.y) < std::tie(b.p.x, b.p.y); });
    });
    int n = 0;
    // a flat object at q metres along e, x to its right; back: it is read by who drives against e
    const auto lay = [&](const Edge& e, double q, double x, bool back, const std::string& stem, const auto& draw) {
        const Spot s = spot(e, q);
        const V2d p = s.p + right_of(s.d) * x;
        if (s.kind != 0 || !in_tile(p)) return;
        const auto f = sco_dir / (stem + ".sco");
        {
            std::lock_guard<std::mutex> lk(g_marks_mu);
            std::error_code ec;
            if (!fs::exists(f, ec)) {
                o3d::WritableMesh m;
                place_materials(m);
                draw(m);
                if (m.triangles.empty() || !write_house_sco(sco_dir, stem, std::move(m), true)) return;
            }
        }
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(f)] = true;
        }
        const double rise = (spot(e, q + 1.5).z - spot(e, q - 1.5).z) / 3.0 * (back ? -1 : 1);
        put(t, f, p, s.z + 0.118, heading_of(s.d) + (back ? 180 : 0), {}, 0, true);
        t.objects.back().rotation_deg.y = static_cast<float>(-std::atan(rise) * 180.0 / kPi);
        ++n;
    };
    const auto lanes_in = [&](const Edge& e, bool back) { // their middles, the kerb's first
        std::vector<double> v;
        for (const auto& l : lanes_of(e.cls, left_hand))
            if (l.typ == 0 && (l.dir == 1) == back) v.push_back(l.x);
        if (back == left_hand) std::reverse(v.begin(), v.end());
        return v;
    };
    std::map<TileKey, Photo> close;
    const auto seen = [&](V2d p) {
        TileKey k;
        double lx = 0, ly = 0;
        fr.tile_of(p, k.first, k.second, &lx, &ly);
        auto it = close.find(k);
        if (it == close.end()) it = close.emplace(k, opt.aerials ? close_photo(k) : Photo{}).first;
        if (!it->second || !it->second->ok()) return color(p, 0);
        const double size = fr.tile_span();
        return it->second->at(static_cast<int>(lx / size * it->second->w), static_cast<int>((1.0 - ly / size) * it->second->h));
    };
    // Where a white mark lies in the middle of a lane, some 3 to 8 m long: how far from the mouth its middle is (-1: none).
    // A car is as light at its sides, a line runs on.
    const auto mark_on = [&](const Edge& e, bool at_b, double x) {
        double from = -1;
        for (double q = 3; q < (std::min)(e.length * 0.6, 42.0); q += 0.25) {
            const Spot s = spot(e, at_b ? e.length - q : q);
            const V2d r = right_of(s.d);
            float mid = 0;
            for (const double o : {-0.4, -0.2, 0.0, 0.2, 0.4}) mid = (std::max)(mid, light_of(seen(s.p + r * (x + o))));
            const float a = light_of(seen(s.p + r * (x - 1.0))), b = light_of(seen(s.p + r * (x + 1.0)));
            const bool lit = mid > (std::max)(a, b) + 24 && mid > 110 && std::fabs(a - b) < 26;
            if (lit && from < 0) from = q;
            if (!lit && from >= 0) {
                if (q - from >= 3 && q - from <= 8) return (from + q) * 0.5;
                from = -1;
            }
        }
        return -1.0;
    };
    std::map<int, std::set<std::pair<int, int>>> ways_at;
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const auto& e = net.edges[i];
        if (e.old || e.inner || e.pieces.empty() || e.length < 26 || e.cls.bike || e.cls.bus_lane || e.cls.surf == 3) continue;
        for (const bool at_b : {true, false}) {
            const int ci = at_b ? e.b : e.a;
            if (ci < 0) continue;
            const auto& c = net.clusters[static_cast<std::size_t>(ci)];
            if (c.joint || c.round || c.edges.size() < 3) continue;
            const bool back = !at_b;
            const auto xs = lanes_in(e, back);
            if (xs.empty()) continue;
            // (the mouth's tile looks for them; each goes into the one it lies on, which finds the same)
            bool near_here = false;
            for (const double q : {0.0, 20.0, 40.0}) near_here |= in_tile(spot(e, at_b ? e.length - (std::min)(q, e.length) : (std::min)(q, e.length)).p);
            if (!near_here) continue;
            const auto arrow = [&](std::size_t lane, int bits, double q) { // bits as turn_lanes(): 1 the kerb's side
                int w = bits & 2;
                if (bits & 1) w |= left_hand ? 4 : 1;
                if (bits & 4) w |= left_hand ? 1 : 4;
                if (w) lay(e, at_b ? e.length - q : q, xs[lane], back, "flecha_" + std::to_string(w), [&](o3d::WritableMesh& m) { draw_arrow(m, w); });
            };
            if (const auto said = turn_lanes(e, back, left_hand); said.size() == xs.size()) {
                for (std::size_t l = 0; l < xs.size(); ++l) {
                    if (!said[l]) continue;
                    arrow(l, said[l], 9);
                    if (e.length > 62) arrow(l, said[l], 32);
                }
                continue;
            }
            if (xs.size() < 2 || e.cls.lane_dm < 26 || !has_aerial(e.line[e.line.size() / 2])) continue;
            std::vector<double> at(xs.size());
            for (std::size_t l = 0; l < xs.size(); ++l) at[l] = mark_on(e, at_b, xs[l]);
            const auto ok = std::count_if(at.begin(), at.end(), [](double q) { return q > 0; });
            if (ok < 1 || (ok < 2 && xs.size() > 2)) continue; // (one light spot among many lanes is anything)
            auto [w, fresh] = ways_at.try_emplace(ci);
            if (fresh) w->second = allowed_turns(net, ci, inner[static_cast<std::size_t>(ci)], turns);
            const V2d in = at_b ? spot(e, e.length).d : spot(e, 0).d * -1.0;
            int can = 0;
            for (const auto& [a, b] : w->second) {
                if (a != static_cast<int>(i) * 2 + (at_b ? 1 : 0) || b / 2 == static_cast<int>(i)) continue;
                const auto& o = net.edges[static_cast<std::size_t>(b / 2)];
                if (o.pieces.empty()) continue;
                const V2d d = b & 1 ? spot(o, o.length).d * -1.0 : spot(o, 0).d;
                const double turn = std::atan2(cross(in, d), dot(in, d)) * 180 / kPi; // (+: to the left)
                can |= std::fabs(turn) < 40 ? 2 : (turn < 0) != left_hand ? 1 : 4;
            }
            if (!can) continue;
            const double all = *std::max_element(at.begin(), at.end());
            for (std::size_t l = 0; l < xs.size(); ++l) {
                int b = can & 2;
                if (l == 0) b |= can & 1;
                if (l + 1 == xs.size()) b |= can & 4;
                arrow(l, b ? b : can, at[l] > 0 ? at[l] : all);
            }
        }
    }
    // the signs' own paint, and the humps
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    const std::string word = lo < -30 && la < 14.5 ? "PARE" : lo < -86 && la < 32.5 ? "ALTO" : "STOP";
    for (const auto& z : road_notes) {
        if (!in_tile(z.p)) continue;
        int ei = -1;
        double best = 5;
        const auto c = cell(z.p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(i)]; r.edge >= 0 && r.lv == 0 && len(r.p - z.p) < best) best = len(r.p - z.p), ei = r.edge;
        if (ei < 0) continue;
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.old || e.pieces.empty() || e.length < 14 || e.cls.surf == 3 || e.cls.rank >= 3) continue;
        double at = -1, gap = 6;
        for (double s = 0; s <= e.length; s += 0.5)
            if (const double d = len(spot(e, s).p - z.p); d < gap) gap = d, at = s;
        if (at < 0) continue;
        const double rh = e.cls.road_half();
        if (z.what == 2) {
            if (at < 4 || at > e.length - 4) continue;
            const int dm = static_cast<int>(std::lround(rh * 20));
            lay(e, at, 0, false, "lomada_" + std::to_string(dm), [&](o3d::WritableMesh& m) {
                const double w = dm * 0.05 - 0.1;
                for (const double y : {-1.2, -0.4, 0.4, 1.2}) flat_poly(m, {{-w, y - 0.2}, {w, y - 0.2}, {w, y + 0.2}, {-w, y + 0.2}}, kPaintYellow);
            });
            continue;
        }
        const bool at_b = at > e.length * 0.5;
        const auto xs = lanes_in(e, !at_b);
        const int ci = at_b ? e.b : e.a;
        if (xs.empty() || ci < 0 || net.clusters[static_cast<std::size_t>(ci)].joint || net.clusters[static_cast<std::size_t>(ci)].edges.size() < 3) continue;
        if ((at_b ? e.length - at : at) > 30) continue;
        const auto along = [&](double q) { return at_b ? e.length - q : q; };
        for (const double x : xs) {
            const double w = e.cls.lane_dm * 0.1;
            const std::string dm = std::to_string(e.cls.lane_dm);
            if (z.what == 1)
                lay(e, along(0.6), x, !at_b, "ceda_" + dm, [&](o3d::WritableMesh& m) { // (their points towards who comes)
                    const int k = (std::max)(2, static_cast<int>((w - 0.3) / 0.75));
                    for (int i = 0; i < k; ++i) {
                        const double cx = (i + 0.5) * (w - 0.3) / k - (w - 0.3) / 2;
                        flat_poly(m, {{cx - 0.25, 0.35}, {cx + 0.25, 0.35}, {cx, -0.35}}, kPaintWhite);
                    }
                });
            else
                lay(e, along(3.2), x, !at_b, "pare_" + dm, [&](o3d::WritableMesh& m) {
                    const double wide = (std::min)(w * 0.78, 2.4), tall = 2.2;
                    const int cols = static_cast<int>(word.size()) * 6 - 1;
                    for (int r = 0; r < 7; ++r)
                        for (int a = 0; a < cols;) {
                            const auto lit = [&](int q) { return q < cols && word_ink(word, (q + 0.5) / cols, (r + 0.5) / 7); };
                            int b = a;
                            while (lit(b)) ++b;
                            if (b > a) flat_poly(m, {{wide * a / cols - wide / 2, tall * (0.5 - (r + 1) / 7.0)}, {wide * b / cols - wide / 2, tall * (0.5 - (r + 1) / 7.0)},
                                                     {wide * b / cols - wide / 2, tall * (0.5 - r / 7.0)}, {wide * a / cols - wide / 2, tall * (0.5 - r / 7.0)}}, kPaintWhite);
                            a = b + 1;
                        }
                });
        }
    }
    if (n) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(n) + " marks painted");
}
