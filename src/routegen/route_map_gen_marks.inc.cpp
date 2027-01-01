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

void Gen::load_notes() {
    std::call_once(notes_once, [&] {
        for (const auto& [id, n] : osm.nodes) {
            if (n.tags.empty()) continue;
            const std::string &h = tag(n.tags, "highway"), &c = tag(n.tags, "traffic_calming");
            const int what = h == "stop" ? 0 : h == "give_way" ? 1 : c == "bump" || c == "hump" || c == "table" ? 2 : c == "cushion" ? (british ? 3 : 2) : -1;
            if (what >= 0) road_notes.push_back({fr.to_plane(n.lat, n.lon), what, what == 0 && tag(n.tags, "stop") == "all"});
        }
        std::sort(road_notes.begin(), road_notes.end(), [](const RoadNote& a, const RoadNote& b) { return std::tie(a.p.x, a.p.y) < std::tie(b.p.x, b.p.y); });
    });
}

void Gen::add_marks(map::MapTileData& t) {
    const TileKey here{t.grid_x, t.grid_y};
    const auto in_tile = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        return k == here;
    };
    load_notes();
    int n = 0;
    // a flat object at q metres along e, x to its right; back: it is read by who drives against e
    const auto lay = [&](const Edge& e, double q, double x, bool back, const std::string& stem, const auto& draw, bool ground = false) { // (draw makes the mesh, or the whole object given its folder)
        const Spot s = spot(e, q);
        const V2d p = s.p + right_of(s.d) * x;
        if (s.kind != 0 || !in_tile(p)) return;
        const auto f = sco_dir / (stem + ".sco");
        {
            std::lock_guard<std::mutex> lk(g_marks_mu);
            std::error_code ec;
            if (!fs::exists(f, ec)) {
                if constexpr (std::is_invocable_r_v<bool, decltype(draw), const fs::path&>) {
                    if (!draw(sco_dir)) return;
                } else {
                o3d::WritableMesh m;
                place_materials(m);
                draw(m);
                if (m.triangles.empty() || !(ground ? write_ground_sco(sco_dir, stem, std::move(m)) : write_house_sco(sco_dir, stem, std::move(m), true))) return;
                }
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
    // a post on the sidewalk of the side they drive on, turned to who comes along e (back: against it)
    const auto stand = [&](const Edge& e, double q, bool back, const char* stem) {
        const Spot s = spot(e, q);
        const V2d p = s.p + right_of(s.d) * ((left_hand ? -1.0 : 1.0) * (back ? -1.0 : 1.0) * (e.cls.road_half() + 0.55));
        if (s.kind != 0 || !in_tile(p) || e.cls.side_dm() < 8) return;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (std::string(stem) + ".sco"))] = true;
        }
        put(t, sco_dir / (std::string(stem) + ".sco"), p, s.z + 0.25, heading_of(s.d) + (back ? 180 : 0), {}, 0, true);
        ++n;
    };
    const auto lanes_in = [&](const Edge& e, bool back) { // their middles, the kerb's first
        std::vector<double> v;
        for (const auto& l : lanes_of(e.cls, left_hand))
            if (l.typ == 0 && (l.dir == 1) == back) v.push_back(l.x);
        if (back == left_hand) std::reverse(v.begin(), v.end());
        return v;
    };
    // the middle of a mark `wide` across in the lane by the kerb: 0.8 m off the kerb, and on its own side of a two-way street
    const auto in_lane = [&](const Edge& e, double x, double wide) {
        const double most = e.cls.road_half() - 0.8 - wide / 2, least = e.cls.back && e.cls.fwd ? wide / 2 + 0.2 : 0.0;
        return (x < 0 ? -1.0 : 1.0) * (std::max)((std::min)(std::fabs(x), most), (std::min)(least, e.cls.road_half() / 2));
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
    // a word or a number written over a lane, long for who comes along it
    // the speed limits: a sign where one that is not the street's before it begins; in Britain painted in its ring too
    const bool plates = [&] {
        double la = 0, lo = 0;
        fr.to_latlon({0, 0}, la, lo);
        return lo < -50 && la > 24.5; // (the United States, Canada)
    }();
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const auto& e = net.edges[i];
        if (e.old || e.inner || e.pieces.empty() || e.length < 40 || e.cls.bike || e.cls.bus_lane) continue;
        const Limit lim = limit_of(e);
        if (!lim.says) continue;
        for (const bool back : {false, true}) {
            const auto xs = lanes_in(e, back);
            const int ci = back ? e.b : e.a;
            if (xs.empty()) continue;
            bool begins = ci < 0;
            if (ci >= 0)
                for (const int o : net.clusters[static_cast<std::size_t>(ci)].edges) {
                    if (o == static_cast<int>(i)) continue;
                    const Limit q = limit_of(net.edges[static_cast<std::size_t>(o)]);
                    begins = begins || (q.says && q.says != lim.says);
                }
            if (begins) {
                const std::string stem = (plates ? "senal_maxima_" : "senal_limite_") + std::to_string(lim.says);
                {
                    std::lock_guard<std::mutex> lk(g_marks_mu);
                    std::error_code ec;
                    if (!fs::exists(sco_dir / (stem + ".sco"), ec) && !write_limit_sco(sco_dir, stem, lim.says, plates)) continue;
                }
                stand(e, back ? e.length - 9 : 9, back, stem.c_str());
            }
            // (30 is what a lit street has: there it is not painted)
            if (!british || lim.says == (hong_kong ? 50 : 30) || e.length < 70 || e.cls.surf || e.cls.rank >= 3) continue;
            const double q = back ? e.length - 20 : 20;
            const V2d p = spot(e, q).p;
            const auto by = [&](const auto& v) { return std::any_of(v.begin(), v.end(), [&](const auto& o) { return len(o.p - p) < 16; }); };
            if (by(road_notes) || by(zebras) || by(stops)) continue;
            lay(e, q, in_lane(e, xs.front(), 1.6), back, "limite_gb_" + std::to_string(lim.says),
                [&](const fs::path& at) -> bool { return write_mark_sco(at, "limite_gb_" + std::to_string(lim.says), mark_limit, std::to_string(lim.says), 1.6, 3.6); });
        }
    }
    // Britain: guard rails at the corners with lights; the sign where a lesser street gives way
    for (std::size_t i = 0; british && i < net.edges.size(); ++i) {
        const auto& e = net.edges[i];
        if (e.old || e.inner || e.pieces.empty() || e.length < 12 || e.cls.bike || e.cls.bus_lane || e.cls.rank >= 3 || e.cls.side_dm() < 14) continue;
        for (const bool at_b : {false, true}) {
            const int ci = at_b ? e.b : e.a;
            if (ci < 0) continue;
            const auto& c = net.clusters[static_cast<std::size_t>(ci)];
            if (c.joint || c.round || c.edges.size() < 3) continue;
            if (!c.signals) {
                int top = 0;
                for (const int o : c.edges) top = (std::max)(top, net.edges[static_cast<std::size_t>(o)].cls.rank);
                if (top >= 1 && e.cls.rank < top && !lanes_in(e, !at_b).empty()) stand(e, at_b ? e.length - 1.2 : 1.2, !at_b, "senal_ceda_gb");
                continue;
            }
            if (e.cls.rank < 1 || hong_kong) continue; // (that has railings all along)
            for (const int side : {-1, 1})
                for (const double from : {4.5, 10.6}) { // (its middle; past where they cross)
                    if (from + 4 > e.length * 0.5) break;
                    const double q = at_b ? e.length - from : from;
                    const Spot s = spot(e, q), s0 = spot(e, q - 3), s1 = spot(e, q + 3);
                    const V2d p = s.p + right_of(s.d) * (side * (e.cls.road_half() + 0.35));
                    if (s.kind != 0 || !in_tile(p) || std::fabs(cross(s.d, s1.p - s.p)) > 0.12 || std::fabs(cross(s.d, s0.p - s.p)) > 0.12) break;
                    if (std::any_of(stops.begin(), stops.end(), [&](const Stop& o) { return len(o.p - p) < 16; })) break;
                    {
                        std::lock_guard<std::mutex> lk(abs_mu);
                        sco_abs[path_utf8(sco_dir / "reja_gb.sco")] = true;
                    }
                    put(t, sco_dir / "reja_gb.sco", p, s.z + 0.25, heading_of(s.d), {}, 0, true);
                    t.objects.back().rotation_deg.y = static_cast<float>(-std::atan((s1.z - s0.z) / 6.0) * 180.0 / kPi);
                    ++n;
                }
        }
    }
    // Britain's bus stops: a box of broken yellow lines, BUS STOP written along the outer one
    for (const auto& s : stops) {
        if (!british || hong_kong || s.edge < 0 || s.bare || s.depot || s.plat || s.start_only) continue;
        const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
        const double q = s.fwd ? s.s : e.length - s.s, rh = e.cls.road_half();
        if (e.pieces.empty() || e.cls.bus_lane || e.cls.surf == 3 || rh < 2.8) continue;
        const Spot mid = spot(e, q);
        double hl = 0;
        for (const double h : {11.5, 9.5, 7.5}) {
            if (hl > 0 || h > s.room || q - h < 1 || q + h > e.length - 1) continue;
            bool even = true;
            const double up = (spot(e, q + 1.5).z - spot(e, q - 1.5).z) / 3.0;
            for (const double o : {-h, h}) {
                const Spot b = spot(e, q + o);
                even = even && b.kind == 0 && std::fabs(cross(mid.d, b.p - mid.p)) < 0.25 && std::fabs(b.z - mid.z - up * o) < 0.06;
            }
            if (even) hl = h;
        }
        if (hl <= 0) continue;
        const double kerb = (left_hand ? -1.0 : 1.0), wide = 2.7; // (its kerb's side as its bus sees it)
        lay(e, q, (s.fwd ? 1.0 : -1.0) * kerb * (rh - 0.15 - wide / 2), !s.fwd, "parada_gb_" + std::to_string(static_cast<int>(hl * 2)) + (left_hand ? "" : "d"), [&](o3d::WritableMesh& m) {
            const double out = -kerb * wide / 2;
            const auto rect = [&](double x0, double y0, double x1, double y1) { flat_poly(m, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, kPaintYellow); };
            for (double y = -hl; y + 0.5 < hl; y += 1.0) {
                if (std::fabs(y + 0.3) < 4.2) continue; // (where it is written)
                rect(out - 0.05, y, out + 0.05, y + 0.6);
            }
            for (const double y : {-hl, hl})
                for (double x = -wide / 2; x < wide / 2; x += 0.9) rect(x, y - 0.05, (std::min)(x + 0.6, wide / 2), y + 0.05);
            // read from the carriageway: along the street, its feet towards the middle of it
            const auto write = [&](const char* text, double from, double tall, double len_) {
                for (const auto& q : letter_strokes(text, len_, tall, 0.12)) { // (left_hand: the reader looks to -x, his right is +y)
                    std::vector<V2d> p;
                    for (const V2d v : q) p.push_back({out + kerb * (tall / 2 + 0.05 + v.y), kerb < 0 ? from + len_ / 2 + v.x : -(from + len_ / 2 + v.x)});
                    flat_poly(m, std::move(p), kPaintYellow);
                }
            };
            write("BUS", -3.9, 0.8, 3.2);
            write("STOP", -0.1, 0.8, 4.0);
        });
    }
    // Italy's: a yellow line between the bay and the lane, BUS across it at both ends
    for (const auto& s : stops) {
        if (!pal.style || pal.style->cc != "IT" || s.edge < 0 || s.bare || s.depot || s.plat || s.start_only) continue;
        const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
        const double q = s.fwd ? s.s : e.length - s.s, rh = e.cls.road_half();
        if (e.pieces.empty() || e.cls.bus_lane || e.cls.surf == 3 || rh < 2.8) continue;
        const Spot mid = spot(e, q);
        double hl = 0;
        for (const double h : {9.0, 7.0, 5.0}) {
            if (hl > 0 || h > s.room || q - h < 1 || q + h > e.length - 1) continue;
            bool even = true;
            const double up = (spot(e, q + 1.5).z - spot(e, q - 1.5).z) / 3.0;
            for (const double o : {-h, h}) {
                const Spot b = spot(e, q + o);
                even = even && b.kind == 0 && std::fabs(cross(mid.d, b.p - mid.p)) < 0.25 && std::fabs(b.z - mid.z - up * o) < 0.06;
            }
            if (even) hl = h;
        }
        if (hl <= 0) continue;
        const double kerb = left_hand ? -1.0 : 1.0, wide = 2.7;
        lay(e, q, (s.fwd ? 1.0 : -1.0) * kerb * (rh - 0.1 - wide / 2), !s.fwd, "parada_it_" + std::to_string(static_cast<int>(hl * 2)), [&](o3d::WritableMesh& m) {
            const double out = -kerb * wide / 2;
            flat_poly(m, {{out - 0.07, -hl}, {out + 0.07, -hl}, {out + 0.07, hl}, {out - 0.07, hl}}, kPaintYellow);
            for (const double y : {-hl, hl}) flat_poly(m, {{-wide / 2, y - 0.06}, {wide / 2, y - 0.06}, {wide / 2, y + 0.06}, {-wide / 2, y + 0.06}}, kPaintYellow);
            for (const double y : {-hl + 2.0, hl - 2.0})
                for (const auto& g : letter_strokes("BUS", 1.9, 1.6, 0.16)) {
                    std::vector<V2d> p;
                    for (const V2d v : g) p.push_back({v.x + kerb * 0.05, y + v.y});
                    flat_poly(m, std::move(p), kPaintYellow);
                }
        });
    }
    // the signs' own paint, and the humps
    const std::string word = road_word(land);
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
        if (british && z.what >= 2) {
            const double room = z.what == 3 ? 2.2 : 3.2;
            if (at < room || at > e.length - room) continue;
            const int tone = hash_of(e.osm.empty() ? static_cast<std::int64_t>(ei) : static_cast<std::int64_t>(std::hash<std::string>{}(e.name))) % 3 == 0 ? 1 : 0;
            const bool walked = std::any_of(zebras.begin(), zebras.end(), [&](const Zebra& q) { return q.painted && len(q.p - z.p) < 7; }); // (add_zebras lays its table)
            if (z.what == 3) { // one to a lane, as wide as a car: a bus has its wheels either side
                for (const bool back : {false, true})
                    for (const double x : lanes_in(e, back))
                        lay(e, at, x, back, std::string("cojin_gb_") + (tone ? "r" : "n"), [&](o3d::WritableMesh& m) { draw_hump(m, 0, 0.85, 1.5, 0.3, 0.7, 1, tone ? 1 : 2, {0.0}); }, true);
            } else if (!walked) {
                const int dm = static_cast<int>(std::lround(rh * 20));
                const double w = dm * 0.05 - 0.05;
                lay(e, at, 0, false, "loma_gb_" + std::to_string(dm) + (e.oneway ? "u" : left_hand ? "" : "d") + (tone ? "r" : ""), [&](o3d::WritableMesh& m) {
                    draw_hump(m, 0, w, 2.4, 0.15, 1.1, e.oneway ? 1 : 3, tone, e.oneway ? std::vector<double>{0.0} : std::vector<double>{(left_hand ? -1 : 1) * w * 0.5, (left_hand ? 1 : -1) * w * 0.5});
                }, true);
            }
            // a sign some way before the first one of a row
            for (const bool back : {false, true}) {
                if (back && e.oneway) continue;
                const double q = at + (back ? 22 : -22);
                if (q < 3 || q > e.length - 3) continue;
                const V2d before = spot(e, at).p - spot(e, at).d * (back ? -30.0 : 30.0);
                if (std::any_of(road_notes.begin(), road_notes.end(), [&](const RoadNote& o) { return o.what >= 2 && len(o.p - before) < 28; })) continue;
                stand(e, q, back, walked ? "senal_cebra_gb" : "senal_loma_gb");
                const double w = at + (back ? 13 : -13);
                if (const auto xs = lanes_in(e, back); e.cls.rank >= 1 && !xs.empty() && w > 4 && w < e.length - 4)
                    lay(e, w, in_lane(e, xs.front(), 1.9), back, "slow_gb", [&](const fs::path& at) -> bool { return write_mark_sco(at, "slow_gb", mark_text, "SLOW", 1.9, 2.2); });
            }
            continue;
        }
        if (z.what == 2) {
            if (at < 4 || at > e.length - 4) continue;
            const int dm = static_cast<int>(std::lround(rh * 20));
            if (std::any_of(zebras.begin(), zebras.end(), [&](const Zebra& q) { return q.painted && len(q.p - z.p) < 7; })) continue; // (add_zebras lays its table)
            // (rumble strips are mapped one by one, a few metres apart: the first of a row stands for them)
            if (std::any_of(road_notes.begin(), road_notes.end(), [&](const RoadNote& q) { return &q < &z && q.what == 2 && len(q.p - z.p) < 7; })) continue;
            lay(e, at, 0, false, "lomo_" + std::to_string(dm), [&](o3d::WritableMesh& m) { draw_hump(m, 0, dm * 0.05 - 0.05, 1.7, 0.15, 0.8, 0, 4, {}); }, true);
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
            if (z.what == 1 && british) continue; // (the crossing paints its lines)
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
                    if (word[0] < ' ')
                        for (auto& q : road_quads(word, w)) flat_poly(m, std::move(q), kPaintWhite);
                    const double wide = (std::min)(w * 0.78, 2.4), tall = 2.2;
                    const int cols = static_cast<int>(word.size()) * 6 - 1;
                    for (int r = 0; r < 7 && word[0] >= ' '; ++r)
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
    add_signs(t);
}
