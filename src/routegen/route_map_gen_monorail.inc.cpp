// Part of route_map_gen.cpp: a monorail (Chongqing's line 2): its beam on columns, high over the ground whatever that does
// under it, and the buildings it goes through (Liziba station): open where it goes in and comes out, floors under and over it.

namespace {
bool is_monorail(const Tags& t) { return tag(t, "railway") == "monorail"; }
// in the open or inside a building; not one under the ground
bool raised_monorail(const Tags& t) {
    const auto& u = tag(t, "tunnel");
    return is_monorail(t) && (u.empty() || u == "no" || u == "building_passage");
}
std::vector<V2d> side_of(const std::vector<V2d>& p, V2d on, V2d in) { // what of a polygon lies where `in` points to
    std::vector<V2d> o;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double da = dot(a - on, in), db = dot(b - on, in);
        if (da >= 0) o.push_back(a);
        if ((da >= 0) != (db >= 0)) o.push_back(a + (b - a) * (da / (da - db)));
    }
    return o;
}
struct Storeys { // what OpenStreetMap has not got
    double la, lo;
    int floors;
};
constexpr Storeys kStoreys[] = {{29.55566, 106.53392, 19}}; // Liziba, Chongqing
constexpr double kBeamDeep = 1.5, kTrainHigh = 4.8, kMonoClear = 4.5, kMonoSlope = 0.055;
} // namespace

const char* Gen::track_file(const Rail& r, std::size_t i) {
    if (is_monorail(r.e.tags)) return "f4_monorriel.sli";
    return r.in_road[i] == 2 ? "f4_via_puente.sli" : r.in_road[i] == 3 ? "f4_tranvia_losa.sli" : r.in_road[i] ? "f4_tranvia.sli" : "f4_via.sli";
}

// One of the two tracks of such a passage may be on the map as a tunnel under the ground: where it begins and ends on a
// building's own outline, between two stretches in the open, it is the way through that building.
void Gen::tidy_monorails() {
    std::set<std::int64_t> open, wall;
    for (const auto& [id, w] : osm.ways) {
        if (raised_monorail(w.tags) && !w.nodes.empty()) open.insert(w.nodes.front()), open.insert(w.nodes.back());
    }
    if (open.empty()) return;
    for (const auto& [id, w] : osm.ways)
        if (!tag(w.tags, "building").empty())
            for (const auto n : w.nodes)
                if (open.count(n)) wall.insert(n);
    for (auto& [id, w] : osm.ways)
        if (is_monorail(w.tags) && !raised_monorail(w.tags) && w.nodes.size() >= 2 && wall.count(w.nodes.front()) && wall.count(w.nodes.back()))
            for (auto& [key, value] : w.tags) {
                if (key == "tunnel") value = "building_passage";
                if (key == "layer") value = "1";
            }
}

// The beams' height: over all there is under them by what a bus needs, never steeper than such a train climbs, level inside
// a building, and two side by side as high as each other. z: the ground smoothed, comes back as the beam's top.
void Gen::monorail_profiles(std::vector<MonoRun>& runs) const {
    std::vector<std::vector<double>> top(runs.size());
    std::vector<std::vector<char>> in(runs.size());
    const auto as_high = [&] { // (as the one beside it, where that one has to be higher)
        const auto was = top;
        for (std::size_t r = 0; r < runs.size(); ++r)
            for (std::size_t o = 0; o < runs.size(); ++o)
                for (std::size_t i = 0; o != r && i < top[r].size(); ++i)
                    for (std::size_t j = 0; j < was[o].size(); ++j)
                        if (len((*runs[o].v)[j].p - (*runs[r].v)[i].p) < 9) top[r][i] = (std::max)(top[r][i], was[o][j]);
    };
    const auto slopes = [&](std::size_t r) {
        const auto least = top[r];
        std::vector<double> run(least.size(), 0.0);
        for (std::size_t i = 1; i < least.size(); ++i) run[i] = run[i - 1] + (in[r][i] && in[r][i - 1] ? 0.0 : runs[r].step);
        for (std::size_t i = 0; i < least.size(); ++i)
            for (std::size_t j = 0; j < least.size(); ++j) top[r][i] = (std::max)(top[r][i], least[j] - kMonoSlope * std::fabs(run[i] - run[j]));
    };
    for (std::size_t r = 0; r < runs.size(); ++r) {
        const auto& v = *runs[r].v;
        for (std::size_t i = 0; i < v.size(); ++i) {
            in[r].push_back(area_at(v[i].p, 1u) >= 0 && passage_at(v[i].p));
            double z = (std::max)((*runs[r].z)[i] + kMonoClear, v[i].z + 3.0);
            if (const Beside by = beside(v[i].p); by.side <= 0) z = (std::max)(z, by.z + 5.2 + kBeamDeep);
            top[r].push_back(z);
        }
    }
    as_high();
    for (std::size_t r = 0; r < runs.size(); ++r) slopes(r);
    as_high();
    for (std::size_t r = 0; r < runs.size(); ++r) {
        slopes(r);
        const auto n = static_cast<int>(top[r].size()), wide = (std::max)(1, static_cast<int>(40 / runs[r].step));
        for (int i = 0; i < n; ++i) { // (crests and hollows rounded; the level stretch stays one)
            int reach = in[r][static_cast<std::size_t>(i)] ? 0 : wide;
            for (int q = 1; q <= reach; ++q)
                if ((i >= q && in[r][static_cast<std::size_t>(i - q)]) || (i + q < n && in[r][static_cast<std::size_t>(i + q)])) reach = q - 1;
            double sum = 0, w = 0;
            for (int j = (std::max)(0, i - reach); j <= (std::min)(n - 1, i + reach); ++j) {
                const double f = 1.0 - std::abs(j - i) / (reach + 1.0);
                sum += top[r][static_cast<std::size_t>(j)] * f, w += f;
            }
            (*runs[r].z)[static_cast<std::size_t>(i)] = sum / w;
        }
    }
}

bool Gen::passage_at(V2d p) const {
    if (passages.empty()) return false;
    return std::any_of(passages.begin(), passages.end(), [&](const std::pair<V2d, V2d>& s) { return seg_dist(p, s.first, s.second) < 6; });
}

void Gen::find_passages() {
    tidy_monorails();
    passages.clear();
    for (const auto& [id, w] : osm.ways)
        if (raised_monorail(w.tags) && tag(w.tags, "tunnel") == "building_passage")
            for (std::size_t i = 1; i < w.nodes.size(); ++i)
                if (const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]); a != osm.nodes.end() && b != osm.nodes.end())
                    passages.push_back({fr.to_plane(a->second.lat, a->second.lon), fr.to_plane(b->second.lat, b->second.lon)});
}

// A house a monorail goes through, in its cell's own coordinates (c, z0, k as there): the floors under it, those over it,
// and at its height only what stands beside the tracks. false: none does.
bool Gen::add_pierced(o3d::WritableMesh& m, const House& h, V2d c, double z0, double k) const {
    if (passages.empty()) return false;
    std::vector<std::pair<V2d, double>> on; // the tracks inside it
    V2d d{};
    for (const auto& t : tracks) {
        if (!is_monorail(t.e.tags)) continue;
        for (double s = 0; s <= t.e.length; s += 2) {
            const Spot q = spot(t.e, s);
            const V2d p = (q.p - c) * k;
            if (!in_ring(h.poly, p) || !passage_at(q.p)) continue;
            on.push_back({p, q.z - z0});
            d = d + q.d * (dot(d, q.d) < 0 ? -1.0 : 1.0);
        }
    }
    if (on.size() < 5) return false;
    d = norm(d);
    const V2d r = right_of(d), o = on[0].first;
    double lo = 1e9, hi = -1e9, a = 1e9, b = -1e9, z = -1e9, zl = 1e9;
    for (const auto& [p, q] : on) {
        lo = (std::min)(lo, dot(p - o, r)), hi = (std::max)(hi, dot(p - o, r));
        z = (std::max)(z, q), zl = (std::min)(zl, q);
    }
    for (const V2d p : h.poly) a = (std::min)(a, dot(p - o, d)), b = (std::max)(b, dot(p - o, d));
    lo -= 2.6, hi += 2.6;
    const double floor_ = zl - kBeamDeep - 0.3, ceil_ = z + kTrainHigh;
    House part = h;
    part.base = h.base - h.deep + 0.5; // (it stands on a slope: storeys from the lowest ground)
    if (floor_ < part.base + 2.5) return false;
    double over = (std::max)(h.height, 9.0), la = 0, ln = 0;
    fr.to_latlon(c + o * (1 / k), la, ln);
    for (const auto& f : kStoreys)
        if (std::fabs(la - f.la) < 0.0008 && std::fabs(ln - f.lo) < 0.0009) over = (std::max)(9.0, f.floors * 3.0 - (ceil_ - part.base));
    part.kind = Built::drawn, part.sides.clear(), part.hidden.clear(), part.gable = false, part.plain_mask = 0;
    const auto floors = [](double q) { return (std::max)(1, static_cast<int>(std::lround(q / 3.0))); };
    part.height = floor_ - part.base, part.floors = floors(part.height), part.roofed = true;
    add_house(m, part);
    part.deep = 0, part.street = false;
    part.base = floor_, part.height = ceil_ - floor_, part.floors = 2, part.roofed = false;
    for (const int side : {-1, 1}) {
        part.poly = side_of(h.poly, o + r * (side < 0 ? lo : hi), r * static_cast<double>(side));
        if (part.poly.size() >= 3) add_house(m, part);
    }
    part.poly = h.poly;
    part.base = ceil_, part.height = over, part.floors = floors(part.height), part.roofed = true;
    add_house(m, part);
    // the ceiling over the tracks
    std::vector<V2d> q = side_of(side_of(h.poly, o + r * lo, r), o + r * hi, r * -1.0);
    if (q.size() >= 3) {
        double area = 0;
        for (std::size_t i = 0; i < q.size(); ++i) area += cross(q[i], q[(i + 1) % q.size()]);
        if (area < 0) std::reverse(q.begin(), q.end());
        House slab = part;
        slab.poly = q, slab.base = ceil_ - 0.25, slab.height = 0.25, slab.floors = 1, slab.plain_mask = ~0;
        const std::size_t t0 = m.triangles.size(), v0 = m.vertices.size();
        add_house(m, slab);
        for (std::size_t i = t0; i < m.triangles.size(); ++i) // (its roof turned round: seen from below)
            if (auto& t = m.triangles[i]; m.vertices[t.i0].normal[2] > 0.5f) std::swap(t.i1, t.i2);
        for (std::size_t i = v0; i < m.vertices.size(); ++i)
            if (auto& v = m.vertices[i]; v.normal[2] > 0.5f) v.normal[2] = -1, v.position[2] = static_cast<float>(ceil_ - 0.25);
    }
    log::info("routegen: a monorail goes through a building, " + std::to_string(zl - (h.base - h.deep + 0.5)) + " m over its lowest ground, its opening " + std::to_string(hi - lo) + " m wide");
    return true;
}

// Its columns, one under each beam every 22 m: not in a street, nor in the building
void Gen::add_mono_pillars(map::MapTileData& t) {
    const auto sco = sco_dir / "pilar.sco";
    std::error_code ec;
    for (const auto& r : tracks) {
        if (!is_monorail(r.e.tags) || r.e.pieces.empty()) continue;
        if (!fs::exists(sco, ec)) write_pillar_sco(sco_dir);
        for (double q = 8; q < r.e.length - 3; q += 22) {
            for (const double off : {0.0, 4.0, -4.0, 8.0, -8.0}) {
                if (q + off < 0 || q + off > r.e.length) continue;
                const Spot s = spot(r.e, q + off);
                if (road_gap(s.p) < 0.9 || passage_at(s.p)) continue;
                TileKey k;
                fr.tile_of(s.p, k.first, k.second);
                const double down = terrain(s.p);
                if (k == TileKey{t.grid_x, t.grid_y})
                    for (double z = s.z - kBeamDeep; z > down; z -= 15.9) put(t, sco, s.p, z, 0, {}, 0, true); // (one is 16 m long)
                break;
            }
        }
    }
}
