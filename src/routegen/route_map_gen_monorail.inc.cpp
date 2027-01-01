// Part of route_map_gen.cpp: a monorail (Chongqing's line 2): its beam on columns, high over the ground whatever that does
// under it, and the buildings it goes through (Liziba station): open where it goes in and comes out, floors under and over it.

namespace {
bool is_monorail(const Tags& t) { return tag(t, "railway") == "monorail"; }
// in the open or inside a building; not one under the ground
bool raised_monorail(const Tags& t) {
    const auto& u = tag(t, "tunnel");
    return is_monorail(t) && (u.empty() || u == "no" || u == "building_passage");
}
struct Storeys { // what OpenStreetMap has not got
    double la, lo;
    int floors, base; // in all, up to the roof its towers stand on
};
constexpr Storeys kStoreys[] = {{29.55566, 106.53392, 19, 8}}; // Liziba, Chongqing
bool guessed_tint(const House& h) { // nobody has said the colour of its walls: it is one the place's houses have
    if (h.city < 0 || h.tint.r < 0) return false;
    const Rgb u = usual_wall(all_looks()[static_cast<std::size_t>(h.city)], h.seed);
    return u.r == h.tint.r && u.g == h.tint.g && u.b == h.tint.b;
}
constexpr double kBeamDeep = 1.5, kTrainHigh = 4.8, kMonoClear = 4.5, kMonoSlope = 0.055;
} // namespace

std::string Gen::track_file(const Rail& r, std::size_t i) {
    if (r.in_road[i] == 4) return metro::section_file(r.sections[i]);
    if (is_monorail(r.e.tags)) return "f4_monorriel.sli";
    return r.in_road[i] == 2 ? rail_deck_file(i < r.rim.size() ? r.rim[i] : 0) : r.in_road[i] == 3 ? "f4_tranvia_losa.sli" : r.in_road[i] ? "f4_tranvia.sli" : "f4_via.sli";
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
        std::vector<char> over;
        for (const auto& q : v) over.push_back(beside(q.p).side <= 0);
        const auto along = runs_along(over, runs[r].step); // (higher over a street it runs along: its piers' heads reach over the lanes)
        for (std::size_t i = 0; i < v.size(); ++i) {
            in[r].push_back(area_at(v[i].p, 1u) >= 0 && passage_at(v[i].p));
            double z = (std::max)((*runs[r].z)[i] + kMonoClear, v[i].z + 3.0);
            if (const Beside by = beside(v[i].p); by.side <= 0) z = (std::max)(z, by.z + 5.2 + kBeamDeep + (along[i] ? 1.4 : 0.0));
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

// A house a monorail goes through, in its cell's own coordinates (c, z0, k as there): a base with the way through high in
// it, framed where the tracks come out, and its towers on the roof of that (volumes.hpp). false: none does.
bool Gen::add_pierced(o3d::WritableMesh& m, const House& h, V2d c, double z0, double k) const {
    if (passages.empty()) return false;
    std::vector<std::pair<V2d, double>> on; // the tracks inside it
    V2d d{};
    for (const auto& t : surface()) {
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
    // (it stands on a slope: storeys from the lowest ground. The way through is high in its base, what is over that stands back)
    Pierced q;
    q.base = h.base - h.deep + 0.5;
    if (floor_ < q.base + 2.5) return false;
    double la = 0, ln = 0;
    fr.to_latlon(c + o * (1 / k), la, ln);
    q.above = (std::max)(3, static_cast<int>(std::lround((h.height - (ceil_ + 1.9 - h.base)) / 3.0)));
    for (const auto& f : kStoreys)
        if (std::fabs(la - f.la) < 0.0008 && std::fabs(ln - f.lo) < 0.0009) q.base_floors = f.base, q.above = f.floors - f.base;
    q.planted = opt.decor > 0;
    volume_pictures();
    House own = h;
    own.kind = Built::drawn, own.facade = 7; // (pale, with balconies)
    if (guessed_tint(own)) own.tint = {-1, -1, -1};
    add_pierced_house(m, own, {o, d, lo, hi, floor_, ceil_}, q);
    log::info("routegen: a monorail goes through a building, " + std::to_string(zl - (h.base - h.deep + 0.5)) + " m over its lowest ground, its opening " + std::to_string(hi - lo) + " m wide");
    return true;
}
