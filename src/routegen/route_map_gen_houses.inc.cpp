// Part of route_map_gen.cpp: the houses. The ones on the map as they are drawn there; where nobody has drawn them and
// the photo shows roofs, lots along the streets: houses of our own and, among them, some of the game's.

// Buildings every OMSI 2 has (Sceneryobjects\Buildings_MC, made for its own maps), so a map can be handed on: plain
// blocks and shops of the 1950s to 80s with blind side walls. No town halls, churches, stations nor 19th century Berlin.
// front: the side with the door, in the object's own frame (0: +x, 3: -y). Their sizes are read from the model.
struct StockName {
    const char* name;
    int front;
};
constexpr StockName kStock[] = {
    {"bw_50s_05", 0},    {"bw_50s_06B", 0},   {"bw_50s_09", 3},    {"bw_50s_11", 0},    {"bw_50s_16", 0},   {"bw_50s_17", 0},
    {"bw_50s_18", 0},    {"bw_50s_24", 0},    {"bw_70s_07", 0},    {"bw_80s_05", 0},    {"bw_row50s_03", 0}, {"bw_row50s_04", 0},
    {"bw_row50s_06", 0}, {"bw_row50s_07", 0}, {"bw_row80s_04", 0}, {"bw_row80s_07", 0}, {"bw_row80s_08", 0}, {"bw_row80s_09", 0},
    {"bw_row80s_10", 0}, {"bw_row80s_11A", 0}, {"bw_row80s_11B", 0}, {"bw_row80s_16", 0},
    // (over the roofs)
    {"bw_50s_03A", 0},   {"bw_50s_04", 0},    {"bw_50s_06A", 0},   {"bw_60s_02A", 0},   {"bw_70s_02A", 0},  {"bw_70s_04A", 0},
    {"bw_hoch_12", 0},
};

[[nodiscard]] bool quads_meet(const std::vector<V2d>& a, const std::vector<V2d>& b, double slack) {
    for (const auto* s : {&a, &b})
        for (std::size_t i = 0; i < s->size(); ++i) {
            const V2d n = right_of(norm((*s)[(i + 1) % s->size()] - (*s)[i]));
            double a0 = 1e18, a1 = -1e18, b0 = 1e18, b1 = -1e18;
            for (const auto& p : a) a0 = (std::min)(a0, dot(p, n)), a1 = (std::max)(a1, dot(p, n));
            for (const auto& p : b) b0 = (std::min)(b0, dot(p, n)), b1 = (std::max)(b1, dot(p, n));
            if (a1 < b0 + slack || b1 < a0 + slack) return false;
        }
    return true;
}


// The stock buildings that are there, with the size of their models.
void Gen::load_stock() {
    const fs::path dir = opt.omsi_root / "Sceneryobjects" / "Buildings_MC";
    for (const auto& n : kStock) {
        std::ifstream in(dir / (std::string(n.name) + ".sco"), std::ios::binary);
        if (!in) continue;
        Stock s;
        s.sco = dir / (std::string(n.name) + ".sco");
        s.front = n.front;
        double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
        std::string l;
        bool ok = true, any = false;
        const auto line = [&] {
            if (!std::getline(in, l)) return false;
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
            return true;
        };
        while (line()) {
            if (l != "[mesh]" || !line()) continue;
            const auto m = o3d::load_mapped(dir / "model" / l);
            if (!m) {
                ok = false;
                break;
            }
            std::vector<o3d::Vertex> v;
            o3d::prepare_o3d_mesh_vertices_for_gpu(m->mesh(), v);
            for (const auto& q : v)
                for (int k = 0; k < 3; ++k) lo[k] = (std::min)(lo[k], static_cast<double>(q.position[k])), hi[k] = (std::max)(hi[k], static_cast<double>(q.position[k]));
            any |= !v.empty();
        }
        if (!ok || !any) continue;
        const bool x = n.front == 0 || n.front == 2; // (its front looks along its own x)
        s.width = x ? hi[1] - lo[1] : hi[0] - lo[0];
        s.depth = x ? hi[0] - lo[0] : hi[1] - lo[1];
        s.height = hi[2];
        s.mid = {(lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5};
        if (s.width < 6 || s.width > 34 || s.depth < 6 || s.depth > 24 || s.height < 3 || lo[2] < -1.5) continue;
        stock.push_back(std::move(s));
    }
    log::info("routegen: " + std::to_string(stock.size()) + " of " + std::to_string(std::size(kStock)) + " stock buildings");
}

// How far the nearest street's paving is, looked for as far as `most` (road_gap sees 40 m).
double Gen::street_within(V2d p, double most) const {
    double best = 1e9;
    const auto c = cell(p);
    for (int r = 0; (r - 1) * 40.0 - 15 < (std::min)(best, most); ++r)
        for (int a = -r; a <= r; ++a)
            for (int b = -r; b <= r; b += (a == -r || a == r || r == 0) ? 1 : 2 * r)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second) best = (std::min)(best, len(p - rs[static_cast<std::size_t>(i)].p) - rs[static_cast<std::size_t>(i)].half);
    return best;
}

// Whether a house of so many floors can be seen from a street that is there: only the line's own streets are made, so
// what lies behind the first row stays out, but for towers over its roofs.
bool Gen::house_shows(const std::vector<V2d>& poly, int floors) const {
    if (!opt.only_route) return true;
    const double most = floors >= 8 ? 160.0 : 60.0;
    V2d c{};
    double r = 0;
    for (const auto& p : poly) c = c + p * (1.0 / static_cast<double>(poly.size()));
    for (const auto& p : poly) r = (std::max)(r, len(p - c));
    const double g = street_within(c, most + r);
    if (g <= most) return true;
    if (g > most + r) return false;
    return std::any_of(poly.begin(), poly.end(), [&](V2d p) { return street_within(p, most) <= most; });
}

// The asphalt's usual colour along a street, as its photo has it (cars and shadows left out: the middle one).
Rgb Gen::street_tone(const Edge& e) const {
    std::vector<Rgb> v;
    for (double s = 2; s < e.length; s += 4) {
        const Spot o = spot(e, s);
        if (!has_aerial(o.p)) continue;
        for (const double q : {-1.6, 0.0, 1.6}) v.push_back(color(o.p + right_of(o.d) * q, 0));
    }
    if (v.empty()) return {0, 0, 0};
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end(),
                     [](Rgb a, Rgb b) { return a.r + a.g + a.b < b.r + b.g + b.b; });
    return v[v.size() / 2];
}

// lot: front left, front right, back right, back left
Gen::Look Gen::look_at(const std::vector<V2d>& lot, Rgb street) const {
    Look o;
    const V2d u = lot[1] - lot[0], v = lot[3] - lot[0];
    const int nu = (std::max)(3, static_cast<int>(len(u) / 1.0)), nv = (std::max)(3, static_cast<int>(len(v) / 1.0));
    std::vector<double> l(static_cast<std::size_t>(nu * nv));
    double sum = 0, sq = 0;
    const double sl = (street.r + street.g + street.b) / 3.0;
    for (int j = 0; j < nv; ++j)
        for (int i = 0; i < nu; ++i) {
            const Rgb c = color(lot[0] + u * ((i + 0.5) / nu) + v * ((j + 0.5) / nv), 0);
            const double q = (c.r + c.g + c.b) / 3.0;
            l[static_cast<std::size_t>(j * nu + i)] = q;
            sum += q, sq += q * q;
            o.green += green(c);
            o.dark += q < 45;
            o.light += q > 150;
            o.red += c.r > c.b + 28 && c.r > c.g + 14;
            o.street += std::fabs(q - sl) < 14 && std::fabs((c.r - c.b) - (street.r - street.b)) < 10;
        }
    for (int j = 0; j < nv; ++j)
        for (int i = 0; i < nu; ++i) {
            const double q = l[static_cast<std::size_t>(j * nu + i)];
            const double a = i + 1 < nu ? std::fabs(l[static_cast<std::size_t>(j * nu + i + 1)] - q) : 0;
            const double b = j + 1 < nv ? std::fabs(l[static_cast<std::size_t>((j + 1) * nu + i)] - q) : 0;
            o.edges += (std::max)(a, b) > 22;
        }
    const double n = nu * nv;
    o.green /= n, o.street /= n, o.dark /= n, o.light /= n, o.red /= n, o.edges /= n;
    o.spread = std::sqrt((std::max)(0.0, sq / n - (sum / n) * (sum / n)));
    return o;
}

// Whether the photo has houses there. Measured on the aerials of Buenos Aires: a roof is seldom of one colour (lit and
// shaded faces, tanks, yards), lawn and asphalt are: the first test holds for 82 of 100 lots with a mapped building, 19
// in parks, 5 on asphalt. A square with its trees, paving and parked cars passes that one, so what lies round and
// behind the lot counts too: in a block little of it is green or bright paving, and tiles are red (93 of 100 lots in
// blocks, 7 in squares). In the middle of a block that is enough by itself: a roof all in shade, one of plain sheet.
// A strip between two streets is no block.
bool Gen::roofs_there(const std::vector<V2d>& q, Rgb street) const {
    const V2d u = norm(q[1] - q[0]) * 8.0, out = norm(q[3] - q[0]), mid = (q[0] + q[1]) * 0.5;
    for (double d = 8; d < 17; d += 2)
        if (road_gap(mid + out * d) <= 0) return false;
    const Look l = look_at(q, street);
    if (l.green >= 0.75) return false;
    const Look b = look_at({q[0] - u, q[1] + u, q[1] + u + out * 28.0, q[0] - u + out * 28.0}, street);
    const double open = b.green + 0.5 * b.light - 3.0 * b.red;
    if (open < 0.28) return true;
    return open < 0.42 && (l.green < 0.5 || l.light > 0.08) && l.street < 0.3 && l.spread >= 20 && l.edges >= 0.2;
}

namespace {
// A colour as the map writes it: "#aabbcc" or its name (r < 0: none)
Rgb colour_said(const std::string& s) {
    if (s.size() == 7 && s[0] == '#')
        if (const long v = std::strtol(s.c_str() + 1, nullptr, 16); v > 0) return {static_cast<float>(v >> 16 & 255), static_cast<float>(v >> 8 & 255), static_cast<float>(v & 255)};
    static const std::map<std::string, Rgb> kNamed{{"white", {228, 226, 220}}, {"grey", {150, 150, 150}}, {"gray", {150, 150, 150}}, {"red", {170, 80, 66}}, {"brown", {140, 98, 72}}, {"yellow", {222, 194, 110}}, {"beige", {216, 200, 168}},
                                                   {"orange", {210, 138, 84}}, {"green", {132, 156, 118}}, {"blue", {116, 142, 176}}, {"pink", {216, 164, 156}}, {"black", {62, 62, 64}}, {"cream", {230, 218, 186}}, {"brick", {168, 92, 70}}};
    const auto it = kNamed.find(s);
    return it == kNamed.end() ? Rgb{-1, -1, -1} : it->second;
}
} // namespace

// The houses as they will be built: a front a step off the sidewalk's edge comes up to it (the outlines are drawn from
// photos, a metre or three off), what each wall looks onto, the cut corner of a house where two streets meet, and
// photographs that no neighbour has.
void Gen::dress_houses() {
    const bool photos = has_fronts(sco_dir / "texture");
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    const bool cut_corners = la < -17 && la > -56 && lo < -53 && lo > -76; // (the "ochava": the law in the River Plate and Chile)
    const bool spanish = lo < -30 && lo > -118 && la < 33 && !(la < 5 && la > -34 && lo > -57.5);
    std::vector<Lot*> all;
    for (auto& [k, v] : lots)
        for (auto& l : v)
            if (l.stock < 0) all.push_back(&l);
    std::map<std::pair<int, int>, std::vector<const Lot*>> filled; // by 40 m: the lots of our own, for their neighbours
    for (const Lot* l : all)
        if (l->out.x != 0 || l->out.y != 0) filled[cell(l->c)].push_back(l);
    std::map<std::pair<int, int>, std::vector<const Lot*>> games;
    for (const auto& [k, v] : lots)
        for (const auto& l : v)
            if (l.stock >= 0) games[cell(l.c)].push_back(&l);
    std::atomic<int> moved{0}, corners{0};
    std::vector<std::vector<V2d>> poly(all.size()); // (the others are looked at as they were)
    std::vector<std::vector<Wall>> sides(all.size());
    parallel(static_cast<int>(all.size()), workers(), job, [&](int i) {
        const Lot& l = *all[static_cast<std::size_t>(i)];
        const bool ours = l.out.x != 0 || l.out.y != 0;
        std::vector<V2d> p;
        for (const auto& q : l.h.poly)
            if (p.empty() || len(q - p.back()) > 0.3) p.push_back(q);
        while (p.size() > 1 && len(p.front() - p.back()) < 0.3) p.pop_back();
        double area = 0;
        for (std::size_t k = 0; k < p.size(); ++k) area += cross(p[k], p[(k + 1) % p.size()]);
        if (p.size() < 3 || std::fabs(area) < 24) return;
        if (area < 0) std::reverse(p.begin(), p.end());
        const auto other = [&](V2d q) { // another house there
            if (const auto it = area_grid.find(cell(q, 100)); it != area_grid.end())
                for (const int ai : it->second)
                    if (const auto& a = areas[static_cast<std::size_t>(ai)]; a.kind == 0 && !area_out[static_cast<std::size_t>(ai)] && in_area(a, q) && (ours || len((a.lo + a.hi) * 0.5 - l.c) > 0.01) && !(ours ? false : hash_of(a.id) == l.h.seed)) return true;
            const auto c = cell(q);
            for (const auto* of : {&filled, &games})
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto it = of->find({c.first + x, c.second + y}); it != of->end())
                            for (const Lot* o : it->second)
                                if (o != &l && in_ring(o->h.poly, q)) return true;
            return false;
        };
        const auto look = [&] {
            std::vector<Wall> s(p.size(), Wall::back);
            for (std::size_t k = 0; k < p.size(); ++k) {
                const V2d a = p[k], b = p[(k + 1) % p.size()], out = right_of(norm(b - a));
                int next = 0, street = 0;
                for (const double t : {0.2, 0.5, 0.8}) {
                    const V2d q = a + (b - a) * t;
                    next += other(q + out * 1.0) || other(q + out * 0.4);
                    // (walked to: the nearest street of a corner house's side is the one before it)
                    for (double d = 0.3; d < 12; d += 1.2) {
                        const V2d o = q + out * d;
                        if (d > 1 && other(o)) break;
                        if (beside(o).gap > 0.3) continue;
                        ++street;
                        break;
                    }
                }
                s[k] = next >= 2 ? Wall::party : street >= 2 ? Wall::front : Wall::back;
            }
            if (ours && s.size() == 4 && p.size() == l.h.poly.size() && area > 0) s[0] = Wall::front; // (quad(): its front first)
            return s;
        };
        auto s = look();
        if (!ours)
            for (std::size_t k = 0; k < p.size(); ++k) {
                if (s[k] != Wall::front) continue;
                V2d &a = p[k], &b = p[(k + 1) % p.size()];
                const V2d out = right_of(norm(b - a));
                const double L = len(b - a);
                if (L < 3) continue;
                double least = 1e9, most = -1e9, green_ = 0, n = 0;
                bool walk = true;
                for (double t = 0.1; t < 0.95; t += 0.2) {
                    const V2d q = a + (b - a) * t;
                    const Beside by = beside(q);
                    walk &= by.walk && by.edge >= 0;
                    least = (std::min)(least, by.gap), most = (std::max)(most, by.gap);
                    for (double d = 0.5; d < by.gap; d += 1) green_ += green(color(q + out * d, 0)), n += 1;
                }
                // (a front garden stays; a wall askew to the street has a corner near it only)
                if (!walk || most - least > 1.6 || least < -1.5 || least > 3.2 || std::fabs(least - 0.05) < 0.1 || (n > 0 && green_ > n * 0.35)) continue;
                const V2d by = out * (least - 0.05);
                if (least > 0 && (other(a + by * 0.9 + norm(b - a) * 0.4) || other(b + by * 0.9 - norm(b - a) * 0.4))) continue;
                a = a + by, b = b + by;
                ++moved;
            }
        if (cut_corners && l.h.kind != Built::shed && l.h.kind != Built::drawn && !l.h.gable)
            for (std::size_t k = 0; k < p.size() && p.size() < 40; ++k) {
                const std::size_t before = (k + p.size() - 1) % p.size(), after = (k + 1) % p.size();
                if (s[before] != Wall::front || s[k] != Wall::front) continue;
                const V2d u = p[before] - p[k], v = p[after] - p[k];
                const double lu = len(u), lv = len(v), c = dot(u, v) / (lu * lv);
                if (lu < 6 || lv < 6 || std::fabs(c) > 0.5 || cross(v, u) <= 0) continue; // (about square, and pointing out)
                const Beside x = beside(p[k] - norm(v) * 5), y = beside(p[k] - norm(u) * 5); // (over the one street, and over the other)
                if (beside(p[k]).gap > 5 || (x.edge == y.edge && x.edge >= 0)) continue;
                const V2d q0 = p[k] + norm(u) * 2.8, q1 = p[k] + norm(v) * 2.8;
                p[k] = q0;
                p.insert(p.begin() + static_cast<std::ptrdiff_t>(k + 1), q1);
                s.insert(s.begin() + static_cast<std::ptrdiff_t>(k), Wall::front); // (the cut itself, then the wall that began here)
                ++corners;
                ++k;
            }
        poly[static_cast<std::size_t>(i)] = std::move(p);
        sides[static_cast<std::size_t>(i)] = std::move(s);
    });
    if (job.cancelled()) return;
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, std::vector<int>>>> seen; // by 26 m
    int with = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        House& h = all[i]->h;
        if (poly[i].empty()) {
            h.kind = Built::drawn;
            continue;
        }
        if (poly[i].size() != h.poly.size()) h.plain_mask = 0;
        h.poly = std::move(poly[i]), h.sides = std::move(sides[i]);
        if (!photos) h.kind = Built::drawn;
        if (h.kind == Built::drawn) continue;
        ++with;
        h.words = spanish;
        if (h.tint.r < 0 && h.roof >= 4 && h.roof <= 7) h.tint = {196, 150, 118}; // (under tiles the walls are warm more often than not)
        const V2d c = all[i]->c;
        const auto at = cell(c, 26);
        const unsigned first = h.seed;
        double least = 1e18;
        unsigned best = first;
        std::vector<int> mine;
        for (unsigned t = 0; t < 12; ++t) {
            h.look = first + t * 0x9E3779B9u;
            const Shown q = shown_by(h);
            double bad = q.off * 0.6; // (the nearer the one alike, the worse)
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    if (const auto it = seen.find({at.first + x, at.second + y}); it != seen.end())
                        for (const auto& [p, had] : it->second)
                            if (const double d = len(p - c); d < 26)
                                for (const int f : had)
                                    if (std::binary_search(q.photos.begin(), q.photos.end(), f)) bad += 26 - d;
            if (bad < least) least = bad, best = h.look, mine = q.photos;
            if (bad < 0.01) break;
        }
        h.look = best;
        if (!mine.empty()) seen[at].push_back({c, std::move(mine)});
    }
    log::info("routegen: houses: " + std::to_string(with) + " with photographed fronts, " + std::to_string(moved.load()) + " fronts put to the sidewalk's edge, " + std::to_string(corners.load()) + " cut corners");
}

// All the houses of the map, before the first tile is written: a lot must know its neighbours over a tile's edge too.
void Gen::plan_houses() {
    load_stock();
    index_bare();
    area_out.assign(areas.size(), 0);
    std::map<std::pair<int, int>, std::pair<double, int>> storeys; // per 60 m: the mapped houses' floors, how many
    int n_map = 0, n_far = 0, n_own = 0, n_stock = 0;
    double la0 = 0, lo0 = 0;
    fr.to_latlon({0, 0}, la0, lo0);
    const bool local_fronts = la0 < 13 && lo0 < -30 && lo0 > -92 && has_fronts(sco_dir / "texture"); // South America: few of the game's German buildings among its own
    std::map<std::pair<int, int>, std::vector<V2d>> shop_at; // by 40 m
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty()) continue;
        const std::string& am = tag(n.tags, "amenity");
        if (tag(n.tags, "shop").empty() && am != "restaurant" && am != "cafe" && am != "bar" && am != "fast_food" && am != "pharmacy" && am != "bank" && am != "ice_cream") continue;
        const V2d p = fr.to_plane(n.lat, n.lon);
        shop_at[cell(p)].push_back(p);
    }
    auto keep = [&](Lot l) {
        TileKey k;
        fr.tile_of(l.c, k.first, k.second);
        if (!tile_order.count(k)) return;
        ++(l.stock >= 0 ? n_stock : l.out.x != 0 || l.out.y != 0 ? n_own : n_map);
        lots[k].push_back(std::move(l));
    };
    for (std::size_t ai = 0; ai < areas.size(); ++ai) {
        const auto& a = areas[ai];
        if (a.kind != 0) continue;
        V2d c{};
        for (const auto& p : a.p) c = c + p;
        c = c * (1.0 / static_cast<double>(a.p.size()));
        double area = 0;
        for (std::size_t i = 0; i < a.p.size(); ++i) area += cross(a.p[i], a.p[(i + 1) % a.p.size()]);
        area = std::fabs(area) * 0.5;
        // on the street: the street wins (the map's outlines are a few metres off here and there)
        int on = 0;
        for (const auto& p : a.p) on += road_gap(p) < -1.2;
        if (area < 12 || road_gap(c) < 0 || on * 3 > static_cast<int>(a.p.size()) || !may_build(a.p)) {
            area_out[ai] = 1;
            continue;
        }
        House h;
        h.poly = a.p;
        h.seed = hash_of(a.id);
        const std::string& kind = tag(*a.tags, "building");
        double fl = std::atof(tag(*a.tags, "building:levels").c_str());
        double hm = std::atof(tag(*a.tags, "height").c_str());
        if (fl <= 0 && hm > 2) fl = (std::max)(1.0, std::floor(hm / 3.0 + 0.3));
        if (fl <= 0) {
            if (kind == "house" || kind == "detached" || kind == "bungalow" || kind == "semidetached_house") fl = 1 + (h.seed >> 4) % 2;
            else if (kind == "apartments") fl = 4 + (h.seed >> 4) % 5;
            else if (kind == "garage" || kind == "garages" || kind == "shed" || kind == "roof" || kind == "kiosk") fl = 1;
            else if (area > 900) fl = 2;
            else fl = 1 + ((h.seed >> 4) % 3 == 0 ? 1 : 0);
        }
        h.floors = (std::clamp)(static_cast<int>(fl + 0.5), 1, 60);
        if (area > 40) {
            auto& s = storeys[cell(c, 60)];
            s.first += h.floors;
            ++s.second;
        }
        if (!house_shows(h.poly, h.floors)) {
            ++n_far;
            continue;
        }
        h.height = hm > 2 ? hm : h.floors * 3.0 + 0.4;
        h.facade = static_cast<int>((h.seed >> 8) % kFacades);
        h.roof = has_aerial(c) ? nearest_roof(color(c, 2)) : static_cast<int>(h.seed % 6);
        const std::string& rf = tag(*a.tags, "roof:shape");
        h.gable = h.poly.size() == 4 && h.floors <= 3 &&
                  (rf == "gabled" || rf == "hipped" || rf == "half-hipped" || (rf.empty() && !pal.yellow_centre && area < 260 && kind != "industrial"));
        if (h.gable && (h.roof < 4 || h.roof > 7) && rf != "gabled") h.roof = 4 + static_cast<int>(h.seed % 3);
        // what it is: its fronts follow from that
        static const std::set<std::string> kSheds{"industrial", "warehouse", "factory", "hangar", "manufacture", "depot", "storage_tank", "works"},
            kShops{"retail", "commercial", "supermarket", "kiosk", "shop", "store"},
            kPlain{"garage", "garages", "shed", "roof", "church", "cathedral", "chapel", "mosque", "synagogue", "temple", "greenhouse", "carport", "hut", "stadium", "grandstand", "train_station", "silo", "ruins", "construction", "service"};
        const auto shop_in = [&] {
            const auto c0 = cell(a.lo), c1 = cell(a.hi);
            for (int x = c0.first; x <= c1.first; ++x)
                for (int y = c0.second; y <= c1.second; ++y)
                    if (const auto it = shop_at.find({x, y}); it != shop_at.end())
                        for (const V2d p : it->second)
                            if (in_area(a, p)) return true;
            return false;
        };
        const std::string& used_as = tag(*a.tags, "building:use");
        if (kPlain.count(kind)) h.kind = Built::drawn;
        else if (kSheds.count(kind) || used_as == "industrial") h.kind = Built::shed;
        else if (h.floors >= 4 || kind == "apartments" || kind == "office" || kind == "hotel" || (h.floors == 3 && kind != "house" && !kShops.count(kind))) h.kind = Built::flats;
        else if (kShops.count(kind) || !tag(*a.tags, "shop").empty() || shop_in()) h.kind = Built::shop;
        else h.kind = Built::house;
        if (h.kind == Built::shed && hm <= 2) h.height = (std::max)(h.height, area > 160 ? 5.2 + 0.1 * (h.seed % 16) : 4.2);
        h.tint = colour_said(tag(*a.tags, "building:colour"));
        keep({std::move(h), c, {}, -1});
    }
    if (!opt.fill_houses) return;

    // Where nobody has drawn the houses: the stretches of a street's side with nothing on them, side by side with the
    // houses that are there, wherever the photo has roofs.
    struct Taken {
        std::vector<V2d> q;
        V2d c;
        int stock;
    };
    std::vector<Taken> taken;
    std::map<std::pair<int, int>, std::vector<int>> taken_at; // by cells of 40 m
    std::map<std::pair<int, int>, std::vector<V2d>> tree_at;  // the mapped trees stay outside
    std::map<TileKey, int> stock_in;
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && tag(n.tags, "natural") == "tree") {
            const V2d p = fr.to_plane(n.lat, n.lon);
            tree_at[cell(p)].push_back(p);
        }
    auto built = [&](V2d p) { // a mapped building that is there, or a park, water, a wood...
        const auto it = area_grid.find(cell(p, 100));
        if (it == area_grid.end()) return false;
        for (const int i : it->second) {
            const auto& a = areas[static_cast<std::size_t>(i)];
            if (area_out[static_cast<std::size_t>(i)] || p.x < a.lo.x || p.y < a.lo.y || p.x > a.hi.x || p.y > a.hi.y) continue;
            bool in = false;
            for (std::size_t k = 0, j = a.p.size() - 1; k < a.p.size(); j = k++)
                if ((a.p[k].y > p.y) != (a.p[j].y > p.y) && p.x < (a.p[j].x - a.p[k].x) * (p.y - a.p[k].y) / (a.p[j].y - a.p[k].y) + a.p[k].x) in = !in;
            if (in) return true;
        }
        return false;
    };
    // room for a lot (front left, front right, back right, back left) of the street ei?
    auto clear = [&](const std::vector<V2d>& q, int ei) {
        const V2d u = q[1] - q[0], v = q[3] - q[0];
        const int nu = (std::max)(2, static_cast<int>(std::ceil(len(u) / 2.0))), nv = (std::max)(2, static_cast<int>(std::ceil(len(v) / 2.0)));
        const V2d iu = norm(u) * 0.25, iv = norm(v) * 0.25; // (walls may touch)
        for (int j = 0; j <= nv; ++j)
            for (int i = 0; i <= nu; ++i) {
                const V2d p = q[0] + iu + iv + (u - iu * 2) * (static_cast<double>(i) / nu) + (v - iv * 2) * (static_cast<double>(j) / nv);
                if (built(p) || road_gap(p, ei) < 0.3 || (j > 0 && road_gap(p) < 0)) return false;
            }
        const V2d c = (q[0] + q[2]) * 0.5;
        const auto at = cell(c);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b) {
                if (const auto it = taken_at.find({at.first + a, at.second + b}); it != taken_at.end())
                    for (const int i : it->second)
                        if (quads_meet(taken[static_cast<std::size_t>(i)].q, q, 0.15)) return false;
                if (const auto it = tree_at.find({at.first + a, at.second + b}); it != tree_at.end())
                    for (const V2d& t : it->second)
                        if (const double x = dot(t - q[0], norm(u)), y = dot(t - q[0], norm(v)); x > 0 && y > 0 && x < len(u) && y < len(v)) return false;
            }
        return true;
    };
    std::vector<int> order;
    for (int r = 1; r >= 0; --r) // (the line's own streets have the first pick)
        for (std::size_t i = 0; i < net.edges.size(); ++i)
            if (net.edges[i].on_route == (r == 1)) order.push_back(static_cast<int>(i));
    for (const int ei : order) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.inner || e.pieces.empty() || e.cls.side_dm() == 0 || e.cls.rank >= 3 || e.length < 12 || tag(e.tags, "bridge") == "yes") continue;
        const Rgb tone = street_tone(e);
        for (int side = -1; side <= 1; side += 2) {
            if ((side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 20) continue; // (a median)
            const auto front = [&](double s) {
                const Spot o = spot(e, s);
                return o.p + right_of(o.d) * (side * (e.cls.half_at(side) + 0.05));
            };
            const auto quad = [&](double s0, double s1, double depth, double set) {
                V2d a = front(s0), b = front(s1);
                if (side > 0) std::swap(a, b); // (counter-clockwise, seen from the street: left, right)
                const V2d out = right_of(norm(b - a)) * -1.0;
                // (on the outer side of a bend the straight wall would cut into the sidewalk)
                const double off = set + (std::max)(0.0, dot(front((s0 + s1) * 0.5) - (a + b) * 0.5, out));
                a = a + out * off, b = b + out * off;
                return std::vector<V2d>{a, b, b + out * depth, a + out * depth};
            };
            // metre by metre: is there anything?
            const int n = static_cast<int>(e.length);
            std::vector<char> open(static_cast<std::size_t>(n + 1), 0);
            for (int i = 0; i < n; ++i) {
                const Spot o = spot(e, i + 0.5);
                if (o.kind) continue; // (a bridge, a ramp or a cutting has no doors on it)
                const V2d out = right_of(o.d) * side, f = o.p + out * (e.cls.half_at(side) + 0.05);
                bool ok = true;
                for (const double d : {0.4, 2.5, 5.0, 6.5}) ok = ok && road_gap(f + out * d, ei) >= 0.3 && !built(f + out * d);
                open[static_cast<std::size_t>(i)] = ok;
            }
            int last = -1;
            for (int i = 0; i < n;) {
                if (!open[static_cast<std::size_t>(i)]) {
                    ++i;
                    continue;
                }
                int to = i;
                while (open[static_cast<std::size_t>(to)]) ++to;
                double s = i;
                i = to;
                while (to - s >= 5.0) {
                    const double left = to - s;
                    const unsigned h0 = hash_of(e.way * 4 + side, static_cast<std::int64_t>(s * 10) + ei * 100000ll);
                    // as high as the houses round it
                    const V2d at = front(s);
                    double sum = 0;
                    int cnt = 0;
                    const auto dc = cell(at, 60);
                    for (int x = -1; x <= 1; ++x)
                        for (int y = -1; y <= 1; ++y)
                            if (const auto it = storeys.find({dc.first + x, dc.second + y}); it != storeys.end()) sum += it->second.first, cnt += it->second.second;
                    const unsigned f = (h0 >> 16) % 12;
                    int want = e.cls.rank >= 2 ? (f < 4 ? 1 : f < 8 ? 2 : f < 10 ? 3 : 6) : e.cls.rank == 1 ? (f < 6 ? 1 : f < 10 ? 2 : 3) : (f < 8 ? 1 : 2);
                    if (cnt >= 4) want = (std::clamp)(static_cast<int>(sum / cnt + (f < 3 ? -0.6 : f < 8 ? 0.4 : f < 10 ? 1.4 : e.cls.rank >= 1 ? 4.4 : 1.4)), 1, 16);
                    // one of the game's own
                    TileKey tk;
                    fr.tile_of(at, tk.first, tk.second);
                    const double k = fr.scale(tk.second);
                    bool put_one = false;
                    if (!stock.empty() && left > 8 && (h0 >> 5) % 100 < (local_fronts ? 12u : e.cls.rank >= 2 ? 65u : e.cls.rank == 1 ? 55u : 45u)) {
                        const std::size_t ns = stock.size();
                        for (std::size_t j = 0; j < ns && !put_one; ++j) {
                            const int si = static_cast<int>(((h0 >> 9) + j * 7) % ns);
                            const Stock& b = stock[static_cast<std::size_t>(si)];
                            const double w = b.width / k + 0.1, fl = b.height / 3.1;
                            if (si == last || w > left || (left - w > 0.8 && left - w < 5.0) || std::fabs(fl - want) > (std::max)(3.0, want * 0.45)) continue;
                            const auto q = quad(s, s + w, b.depth / k + 0.1, 0);
                            const V2d c = (q[0] + q[2]) * 0.5;
                            if (std::any_of(taken.begin(), taken.end(), [&](const Taken& t) { return t.stock == si && len(t.c - c) < 120; })) continue;
                            TileKey ck;
                            fr.tile_of(c, ck.first, ck.second);
                            if (stock_in[ck] >= 60) continue; // (each is an object of its own)
                            if (len(q[1] - q[0]) < b.width / k || !may_build(q) || !clear(q, ei)) continue;
                            double lo = 1e9, hi = -1e9;
                            for (const auto& p : q) lo = (std::min)(lo, natural(p)), hi = (std::max)(hi, natural(p));
                            if (hi - lo > 1.6 || (has_aerial(c) && !roofs_there(q, tone))) continue;
                            Lot l;
                            l.h.poly = q;
                            l.h.seed = h0;
                            l.h.floors = (std::max)(1, static_cast<int>(fl));
                            l.h.roof = 0;
                            l.c = c;
                            l.out = norm(q[3] - q[0]);
                            l.stock = si;
                            taken_at[cell(c)].push_back(static_cast<int>(taken.size()));
                            taken.push_back({q, c, si});
                            ++stock_in[ck];
                            keep(std::move(l));
                            last = si;
                            s += w;
                            put_one = true;
                        }
                    }
                    if (put_one) continue;
                    double w = 8.4 + 0.1 * (h0 % 32);
                    if (left <= 12.5) w = left;
                    else if (left - w < 5.5) w = left * 0.5;
                    const double set = e.cls.rank == 0 && want <= 2 && (h0 >> 13) % 3 == 0 ? 2.5 : 0.0;
                    std::vector<V2d> q;
                    double depth = 11.0 + 0.1 * ((h0 >> 6) % 70);
                    bool ok = false;
                    for (; depth >= 5.5 && !ok; depth *= 0.8) ok = clear(q = quad(s, s + w, depth, set), ei);
                    if (!ok && w > 6.5) // (something in half of it)
                        for (w = 5.5, depth = 11; depth >= 5.5 && !ok; depth *= 0.8) ok = clear(q = quad(s, s + w, depth, 0), ei);
                    if (!ok) {
                        s += 1.5;
                        continue;
                    }
                    const V2d c = (q[0] + q[2]) * 0.5;
                    if (!may_build(q) || (has_aerial(c) && !roofs_there(q, tone))) {
                        s += w * 0.5;
                        continue;
                    }
                    Lot l;
                    House& h = l.h;
                    h.poly = q;
                    h.seed = h0;
                    h.floors = want;
                    h.height = h.floors * 3.0 + 0.5;
                    h.facade = static_cast<int>((h0 >> 20) % kFacades);
                    h.roof = has_aerial(c) ? nearest_roof(color(c, 2)) : static_cast<int>(h0 % 6);
                    // (a shop is on the bigger street, or where the map has one)
                    bool sells = (h0 >> 24) % 100 < (e.cls.rank >= 2 ? 50u : e.cls.rank == 1 ? 28u : 7u);
                    if (const auto it = shop_at.find(cell(c)); it != shop_at.end())
                        for (const V2d& p : it->second) sells |= len(p - c) < 7;
                    h.kind = want >= 4 || (want == 3 && (h0 >> 25) % 2) ? Built::flats : sells ? Built::shop : Built::house;
                    h.plain_mask = (1 << 1) | (1 << 3); // plain party walls (0 the front, 1 and 3 the sides)
                    l.c = c;
                    l.out = norm(q[3] - q[0]);
                    taken_at[cell(c)].push_back(static_cast<int>(taken.size()));
                    taken.push_back({q, c, -1});
                    keep(std::move(l));
                    last = -1;
                    s += w;
                }
            }
        }
    }
    log::info("routegen: houses: " + std::to_string(n_map) + " mapped (" + std::to_string(n_far) + " out of sight left out), filled in " + std::to_string(n_own) +
              " of our own and " + std::to_string(n_stock) + " of the game's");
}

void Gen::add_houses(map::MapTileData& t) {
    std::call_once(lots_once, [&] {
        plan_houses();
        dress_houses();
        hide_walls();
    });
    const TileKey tk{t.grid_x, t.grid_y};
    const auto mine = lots.find(tk);
    if (mine == lots.end()) return;
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double k = fr.scale(tk.second);
    std::map<std::pair<int, int>, std::vector<const Lot*>> cells; // 64 m: the houses of one are one object
    for (const auto& l : mine->second)
        cells[{static_cast<int>((l.c.x - org.x) / 64.0), static_cast<int>((l.c.y - org.y) / 64.0)}].push_back(&l);
    for (const auto& [ck, v] : cells) {
        const V2d c{org.x + (ck.first + 0.5) * 64.0, org.y + (ck.second + 0.5) * 64.0};
        const double z0 = terrain(c);
        o3d::WritableMesh m;
        house_materials(m);
        for (const Lot* l : v) {
            House h = l->h;
            double lo = 1e9;
            const double door = door_level(h.poly);
            for (std::size_t i = 0; i < h.poly.size(); ++i) { // (the lowest ground all along its walls)
                const V2d a = h.poly[i], b = h.poly[(i + 1) % h.poly.size()];
                const int n = (std::max)(1, static_cast<int>(len(b - a) / 4.0));
                for (int q = 0; q < n; ++q) lo = (std::min)(lo, terrain(a + (b - a) * (static_cast<double>(q) / n)));
            }
            h.base = door - z0;
            h.deep = (std::max)(1.0, door - lo + 0.5); // (the slope across it: its walls go down to the ground everywhere)
            if (l->stock >= 0) {
                // the game's building has no plinth: it stands on a slab of ours that goes down to the ground
                const Stock& b = stock[static_cast<std::size_t>(l->stock)];
                const V2d f = l->out * -1.0;
                const V2d y = b.front == 0 ? V2d{-f.y, f.x} : b.front == 1 ? f : b.front == 2 ? V2d{f.y, -f.x} : l->out, x = right_of(y);
                put(t, b.sco, l->c - (x * b.mid.x + y * b.mid.y) * (1.0 / k), door, std::atan2(y.x, y.y) * 180.0 / kPi, {}, 0, true);
                for (auto& p : h.poly) p = l->c + (p - l->c) * 0.985;
                h.base -= 0.06;
                h.height = 0.06;
                h.floors = 1;
                h.plain_mask = 0xf;
            }
            else h.roofed = !opt.slim_houses || opt.keep_roofs; // (the slab under a game's building keeps its paving)
            for (auto& p : h.poly) p = (p - c) * k;
            add_house(m, h);
        }
        const std::string stem = "casas_" + std::to_string(tk.first) + "_" + std::to_string(tk.second) + "_" + std::to_string(ck.first) + "_" +
                                 std::to_string(ck.second);
        if (m.triangles.empty() || !write_house_sco(sco_dir, stem, std::move(m), true)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), c, z0, 0, {}, 0, true); // (at a height of its own: the ground's grid is too coarse to stand on)
    }
    const int count = static_cast<int>(mine->second.size());
    job.edit([&](Snapshot& s) { s.houses += count; });
}
