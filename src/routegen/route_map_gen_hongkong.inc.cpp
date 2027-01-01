// Part of route_map_gen.cpp: what only Hong Kong's streets have (hong_kong.hpp): LOOK RIGHT / LOOK LEFT where one steps off
// the kerb, its bus stops' boxes, the railings of its busy parts.

// Written where somebody steps off a kerb; heading: the way they walk; slope: how the
// street climbs to their left.
void Gen::put_look(map::MapTileData& t, V2d p, double z, double heading, double slope, bool right) {
    const auto f = sco_dir / (std::string(right ? kLookRight : kLookLeft) + ".sco");
    {
        std::lock_guard<std::mutex> lk(abs_mu);
        sco_abs[path_utf8(f)] = true;
    }
    put(t, f, p, z, heading - 90, {}, 0, true);
    t.objects.back().rotation_deg.y = static_cast<float>(-std::atan(slope) * 180.0 / kPi);
}

void Gen::add_hong_kong(map::MapTileData& t) {
    if (!hong_kong) return;
    const TileKey here{t.grid_x, t.grid_y};
    const auto in_tile = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        return k == here;
    };
    // straight, level across its length and on the ground: is there room for something `half` to each side of q?
    const auto even = [&](const Edge& e, double q, double half, double off) {
        if (q - half < 0.5 || q + half > e.length - 0.5) return false;
        const Spot mid = spot(e, q);
        const double up = (spot(e, q + 1.5).z - spot(e, q - 1.5).z) / 3.0;
        for (const double o : {-half, -half / 2, half / 2, half}) {
            const Spot b = spot(e, q + o);
            if (b.kind != 0 || std::fabs(cross(mid.d, b.p - mid.p)) > off || std::fabs(b.z - mid.z - up * o) > 0.08) return false;
        }
        return mid.kind == 0;
    };
    const auto lay = [&](const Edge& e, double q, double x, double z, double turn, const std::string& stem) {
        const Spot s = spot(e, q);
        const auto f = sco_dir / (stem + ".sco");
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(f)] = true;
        }
        put(t, f, s.p + right_of(s.d) * x, s.z + z, heading_of(s.d) + turn, {}, 0, true);
        const double rise = std::atan((spot(e, q + 1.5).z - spot(e, q - 1.5).z) / 3.0) * 180.0 / kPi;
        t.objects.back().rotation_deg.y = static_cast<float>(turn > 90 && turn < 270 ? rise : -rise);
    };
    int boxes = 0, rails = 0;
    // the bus stops: a box of broken yellow lines, its words along the outer one, read from the carriageway
    for (const auto& s : stops) {
        if (s.edge < 0 || s.bare || s.depot || s.plat || s.start_only) continue;
        const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
        const double q = s.fwd ? s.s : e.length - s.s, rh = e.cls.road_half();
        if (e.old || e.pieces.empty() || e.cls.bus_lane || e.cls.surf == 3 || rh < 2.8 || !in_tile(spot(e, q).p)) continue;
        double hl = 0;
        for (const double h : {11.5, 9.5, 7.5, 5.5})
            if (hl <= 0 && h <= s.room && even(e, q, h, 0.25)) hl = h;
        if (hl <= 0) continue;
        const double kerb = left_hand ? -1.0 : 1.0, wide = (std::min)(2.7, e.cls.back && e.cls.fwd ? rh - 0.4 : 2.7), way = s.fwd ? 1.0 : -1.0, middle = way * kerb * (rh - 0.15 - wide / 2);
        const std::string stem = "parada_hk_" + std::to_string(static_cast<int>(hl * 2)) + "_" + std::to_string(static_cast<int>(std::lround(wide * 10))) + (left_hand ? "" : "d");
        {
            std::lock_guard<std::mutex> lk(g_marks_mu);
            std::error_code ec;
            if (!fs::exists(sco_dir / (stem + ".sco"), ec)) {
                o3d::WritableMesh m;
                place_materials(m);
                const double out = -kerb * wide / 2;
                const auto rect = [&](double x0, double y0, double x1, double y1) { flat_poly(m, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, kPaintYellow); };
                for (double y = -hl; y + 0.5 < hl; y += 1.0)
                    if (std::fabs(y + 0.3) > kStopWide / 2 + 0.3) rect(out - 0.05, y, out + 0.05, y + 0.6);
                for (const double y : {-hl, hl})
                    for (double x = -wide / 2; x < wide / 2; x += 0.9) rect(x, y - 0.05, (std::min)(x + 0.6, wide / 2), y + 0.05);
                if (!write_house_sco(sco_dir, stem, std::move(m), true)) continue;
            }
        }
        lay(e, q, middle, 0.118, s.fwd ? 0 : 180, stem);
        // (who reads it stands on the carriageway and looks to the kerb)
        const double to_kerb = way * kerb;
        lay(e, q, middle - to_kerb * (wide / 2 - kStopTall / 2 - 0.05), 0.12, (s.fwd ? 0 : 180) + (left_hand ? 0 : 180), kStopWords);
        ++boxes;
    }
    // Railings: along the streets with traffic where the crossings have lights close by each other.
    std::vector<V2d> lights;
    for (const auto& c : net.clusters)
        if (c.signals && !c.joint) lights.push_back(c.c);
    for (const auto& e : net.edges) {
        if (rails >= 220) break;
        if (e.old || e.inner || e.pieces.empty() || e.length < 14 || e.cls.bike || e.cls.bus_lane || e.cls.rank < 1 || e.cls.rank >= 3) continue;
        const V2d mid = spot(e, e.length / 2).p;
        if (std::count_if(lights.begin(), lights.end(), [&](V2d p) { return len(p - mid) < 260; }) < 3) continue;
        for (const int side : {-1, 1}) {
            if ((side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 20 || (side < 0 ? e.cls.park_l_dm : e.cls.park_r_dm) > 0) continue;
            const double x = side * (e.cls.road_half() + 0.35);
            std::vector<std::pair<double, double>> open;
            const auto near_to = [&](V2d p, double reach, double r) { // its stretch within reach of p stays open
                double best = reach, at = -1;
                for (double q = 0; q <= e.length; q += 1.0)
                    if (const Spot s = spot(e, q); len(s.p + right_of(s.d) * x - p) < best) best = len(s.p + right_of(s.d) * x - p), at = q;
                if (at >= 0) open.push_back({at - r, at + r});
            };
            for (const auto& s : stops)
                if (!s.bare && len(s.p - mid) < e.length / 2 + 30) near_to(s.p, 5.0, 15.0);
            for (const auto& z : zebras)
                if (len(z.p - mid) < e.length / 2 + 30) near_to(z.p, e.cls.road_half() + 3.0, 3.0);
            for (const auto& p : rail_panels(e.length, std::move(open))) {
                const Spot s = spot(e, p.at);
                if (!in_tile(s.p + right_of(s.d) * x)) continue;
                if (even(e, p.at, p.length / 2, 0.12)) {
                    lay(e, p.at, x, 0.25, 0, p.length > 5 ? kRail8 : kRail4), ++rails;
                } else if (p.length > 5) {
                    for (const double o : {-2.0, 2.0})
                        if (even(e, p.at + o, 2.0, 0.12)) lay(e, p.at + o, x, 0.25, 0, kRail4), ++rails;
                }
            }
        }
    }
    if (boxes || rails) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": Hong Kong, " + std::to_string(boxes) + " bus stop boxes, " + std::to_string(rails) + " railings");
}
