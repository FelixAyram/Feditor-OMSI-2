// Part of route_map_gen.cpp: the houses. The ones on the map as they are drawn there (and as route_map_gen_prints.inc.cpp
// leaves them); where nobody has drawn them and the photo shows roofs, lots along the streets: houses of our own and, out
// of Latin America, some of the game's among them. What a house is and how high follows OpenAgus (src/zone/plan.rs).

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
    read_listed();
    std::vector<std::pair<fs::path, int>> files;
    const auto& own = mine[static_cast<std::size_t>(ObjectKind::house)];
    for (const auto& o : own) files.push_back({opt.omsi_root / fs::u8path(o.path), o.face < 0 ? 0 : o.face});
    if (own.empty())
        for (const auto& n : kStock) files.push_back({opt.omsi_root / "Sceneryobjects" / "Buildings_MC" / (std::string(n.name) + ".sco"), n.front});
    std::vector<std::optional<Stock>> got(files.size()); // (a disk with a hundred models to read: some at a time)
    parallel(static_cast<int>(files.size()), workers(), job, [&](int fi) {
        const auto& [file, front] = files[static_cast<std::size_t>(fi)];
        const fs::path dir = file.parent_path();
        std::ifstream in(file, std::ios::binary);
        if (!in) return;
        Stock s;
        s.sco = file;
        s.front = front;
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
            const auto m = o3d::load_mapped(dir / "model" / text_path(l)); // (its name is in the user's code page, as the game reads it)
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
        if (!ok || !any) return;
        const bool x = front == 0 || front == 2; // (its front looks along its own x)
        s.width = x ? hi[1] - lo[1] : hi[0] - lo[0];
        s.depth = x ? hi[0] - lo[0] : hi[1] - lo[1];
        s.height = hi[2];
        s.mid = {(lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5};
        if (own.empty() ? s.width < 6 || s.width > 34 || s.depth < 6 || s.depth > 24 || s.height < 3 || lo[2] < -1.5
                        : s.width < 3 || s.width > 70 || s.depth < 3 || s.depth > 50 || s.height < 2) return;
        got[static_cast<std::size_t>(fi)] = std::move(s);
    });
    for (auto& g : got)
        if (g) stock.push_back(std::move(*g));
    log::info("routegen: " + std::to_string(stock.size()) + " of " + std::to_string(files.size()) + " stock buildings");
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
    const bool photos = latin(); // (outlines drawn from photos)
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    const bool cut_corners = la < -17 && la > -56 && lo < -53 && lo > -76; // (the "ochava": the law in the River Plate and Chile)
    const bool spanish = lo < -30 && says_y(land); // (the words over the shops of our photographs)
    std::vector<Lot*> all;
    for (auto& [k, v] : lots)
        for (auto& l : v)
            if (l.stock < 0) all.push_back(&l);
    find_series(all);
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
                    for (double d = 0.3; d < 16; d += 1.2) {
                        const V2d o = q + out * d;
                        if (d > 1 && other(o)) break;
                        if (beside(o).gap > 0.3 && !on_promenade(o, 3)) continue;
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
        // (none near: its widest open side is the front; but not of a hut at the back of a plot)
        if (!ours && photos && std::none_of(s.begin(), s.end(), [](Wall w) { return w == Wall::front; }) && std::fabs(area) >= 90) {
            double best = 0;
            std::size_t at = p.size();
            bool crowded = true;
            for (std::size_t k = 0; k < p.size(); ++k) {
                const V2d a = p[k], b = p[(k + 1) % p.size()], out = right_of(norm(b - a));
                const double l = len(b - a);
                double open = 0.4;
                while (open < 16 && !other((a + b) * 0.5 + out * open) && !in_ring(p, (a + b) * 0.5 + out * open)) open += 0.4;
                crowded &= open < 15.5 || l < 2.5;
                if (const double worth = open * 4 + (std::min)(l, 12.0); open >= 7 && l >= 2.5 && worth > best) best = worth, at = k;
            }
            if (at < p.size() && !crowded) s[at] = Wall::front;
        }
        if (!ours && l.more.empty())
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
                    if (by.gap > 5) break; // (too far to be brought there: a house with no street near has 1e9)
                    for (double d = 0.5; d < by.gap; d += 1) green_ += green(color(q + out * d, 0)), n += 1;
                }
                // (a front garden stays; a wall askew to the street has a corner near it only)
                if (l.yard > 0 || !walk || most - least > 1.6 || least < -1.5 || least > 3.2 || std::fabs(least - 0.05) < 0.1 || (n > 0 && green_ > n * 0.35)) continue;
                const V2d by = out * (least - 0.05);
                if (least > 0 && (other(a + by * 0.9 + norm(b - a) * 0.4) || other(b + by * 0.9 - norm(b - a) * 0.4))) continue;
                a = a + by, b = b + by;
                ++moved;
            }
        if (cut_corners && l.more.empty() && l.h.kind != Built::shed && l.h.kind != Built::drawn && !l.h.gable)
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
    const int twins = join_series(all, poly, sides);
    std::map<int, unsigned> kin_look; // by series: the front its first house has
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, std::vector<int>>>> seen; // by 26 m
    int with = 0, plain = 0;
    int shaped = 0;
    std::array<int, 4> kinds{}; // by Built
    std::map<int, int> by_look;
    for (std::size_t i = 0; i < all.size(); ++i) {
        House& h = all[i]->h;
        if (poly[i].empty()) {
            h.kind = Built::drawn;
            continue;
        }
        if (poly[i].size() != h.poly.size()) h.plain_mask = 0;
        h.poly = std::move(poly[i]), h.sides = std::move(sides[i]);
        const CityLook& city = all_looks()[static_cast<std::size_t>(h.city)];
        if (h.kind != Built::drawn && h.floors == 1 && all[i]->more.empty() && h.poly.size() < 31 && area_size(h.poly) < 26 &&
            std::none_of(h.sides.begin(), h.sides.end(), [](Wall w) { return w == Wall::party; })) { // (a booth or a shed by itself: the picture of a house does not fit on it)
            std::size_t wide = 0;
            const auto side = [&](std::size_t k) { return len(h.poly[(k + 1) % h.poly.size()] - h.poly[k]) + (k < h.sides.size() && h.sides[k] == Wall::front ? 100.0 : 0.0); };
            for (std::size_t k = 1; k < h.poly.size(); ++k)
                if (side(k) > side(wide)) wide = k;
            h.kind = Built::drawn, h.height = (std::min)(h.height, 2.7), h.plain_mask = ((1 << h.poly.size()) - 1) & ~(1 << wide);
        }
        if (h.kind == Built::drawn) { // (blind walls towards the neighbours)
            if (all[i]->out.x == 0 && all[i]->out.y == 0)
                for (std::size_t k = 0; k < h.sides.size() && k < 31; ++k)
                    if (h.sides[k] == Wall::party) h.plain_mask |= 1 << k;
            if (all[i]->more.empty()) all[i]->shape = plan_shape(h, city);
            ++plain;
            continue;
        }
        ++with;
        if (all[i]->may_sell && all[i]->kin < 0) { // one front in eight is a shop's, on a corner two and a half times as many
            int streets = 0;
            double broad = 0;
            for (std::size_t k = 0; k < h.sides.size(); ++k)
                if (const double l = len(h.poly[(k + 1) % h.poly.size()] - h.poly[k]); h.sides[k] == Wall::front) broad += l, streets += l > 4;
            if (broad >= 3 && hash_of(h.seed, 5) % 1000 < (streets > 1 ? 300u : 120u)) h.kind = Built::shop;
        }
        ++kinds[static_cast<std::size_t>(h.kind)];
        if (all[i]->more.empty()) all[i]->shape = plan_shape(h, city); // (before its front is chosen: a pitched roof has no parapet)
        shaped += all[i]->shape.mine;
        ++by_look[h.city];
        h.words = spanish;
        if (h.tint.r < 0 && h.roof >= 4 && h.roof <= 7) h.tint = {196, 150, 118}; // (under tiles the walls are warm more often than not)
        const V2d c = all[i]->c;
        const auto at = cell(c, 26);
        const unsigned first = h.seed;
        double least = 1e18;
        unsigned best = first;
        std::vector<int> mine;
        const auto alike = kin_look.find(all[i]->kin);
        const bool as_they = alike != kin_look.end() && (h.kind == Built::flats || h.own % 11 != 0); // (one in eleven has been done up since)
        for (unsigned t = 0; t < (as_they ? 1u : 14u); ++t) {
            h.look = as_they ? alike->second : first + t * 0x9E3779B9u;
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
        if (all[i]->kin >= 0) kin_look.emplace(all[i]->kin, best);
        if (!mine.empty()) seen[at].push_back({c, std::move(mine)});
    }
    log::info("routegen: houses: " + std::to_string(with) + " with photographed fronts (" + std::to_string(kinds[0]) + " homes, " + std::to_string(kinds[1]) + " shops, " + std::to_string(kinds[2]) + " flats, " + std::to_string(kinds[3]) + " works), " + std::to_string(plain) + " drawn, " + std::to_string(moved.load()) + " fronts put to the sidewalk's edge, " + std::to_string(corners.load()) + " cut corners, " + std::to_string(shaped) + " roofs of their own, " + std::to_string(twins) + " in series");
    std::string of;
    for (const auto& [k, n] : by_look) of += (of.empty() ? "" : ", ") + all_looks()[static_cast<std::size_t>(k)].id + " " + std::to_string(n) + (fronts_of(all_looks()[static_cast<std::size_t>(k)]).empty() && !has_fronts(sco_dir / "texture") ? " (from the like)" : "");
    if (!of.empty()) log::info("routegen: houses: looks: " + of);
    lot_at.clear();
    for (const auto& [k, v] : lots)
        for (const auto& l : v) lot_at[cell(l.c)].push_back(&l);
}

// The pictures of the looks there are on the map, made while the crossings are arranged: every tile waited for them.
void Gen::start_looks() {
    if (looks_asked || !opt.buildings || cross_only) return;
    looks_asked = true;
    std::set<int> here;
    for (const auto& [k, n] : tile_order) {
        const V2d o = fr.tile_origin(k.first, k.second);
        for (double y = 0.1; y < 1; y += 0.2)
            for (double x = 0.1; x < 1; x += 0.2) here.insert(city_at(o + V2d{x, y} * fr.tile_span()));
    }
    looks_made = std::async(std::launch::async, [this, here = std::move(here), dir = sco_dir / "texture", from = sco_dir.parent_path() / "texture"] {
        std::set<int> done;
        try {
            const auto t0 = std::chrono::steady_clock::now();
            for (const int i : here)
                if (has_look(i) && write_look(i, dir, from, opt.textures, opt.omsi_root, [this] { return job.cancelled(); })) done.insert(i);
            write_shape_textures(dir);
            log::info("routegen: houses: pictures made in " + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()) + " ms");
        } catch (const std::exception& e) {
            log::warn(std::string("routegen: houses: pictures: ") + e.what());
        }
        return done;
    });
}

// All the houses of the map, before the first tile is written: a lot must know its neighbours over a tile's edge too.
void Gen::plan_houses() {
    load_stock();
    index_bare();
    area_out.assign(areas.size(), 0);
    std::map<std::pair<int, int>, std::pair<double, int>> storeys; // per 60 m: the mapped houses' floors, how many
    int n_map = 0, n_far = 0, n_own = 0, n_stock = 0;
    start_looks(); // (long since, as a rule)
    if (looks_made.valid()) faced = looks_made.get();
    const auto vary = [](unsigned seed, int what) { return hash_of(seed, what) % 1000 * 0.001; };
    std::map<std::pair<int, int>, std::vector<V2d>> mapped_at; // by 40 m: corners and middles of the houses that are drawn
    std::map<std::pair<int, int>, std::vector<V2d>> shop_at; // by 40 m
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty()) continue;
        const std::string& am = tag(n.tags, "amenity");
        if (tag(n.tags, "shop").empty() && am != "restaurant" && am != "cafe" && am != "bar" && am != "fast_food" && am != "pharmacy" && am != "bank" && am != "ice_cream") continue;
        const V2d p = fr.to_plane(n.lat, n.lon);
        shop_at[cell(p)].push_back(p);
    }
    for (const auto& s : shops_known())
        if (s.sure < 1) shop_at[cell(s.p)].push_back(s.p); // (Overture's: the others are among them already)
    auto keep = [&](Lot l) {
        TileKey k;
        fr.tile_of(l.c, k.first, k.second);
        if (!tile_order.count(k)) return;
        ++(l.stock >= 0 ? n_stock : l.out.x != 0 || l.out.y != 0 ? n_own : n_map);
        lots[k].push_back(std::move(l));
    };
    const auto on_path = [&](V2d p) { // on a bike path of its own
        const auto at = cell(p);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = rs_grid.find({at.first + x, at.second + y}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(i)]; static_cast<std::size_t>(i) >= rs_streets && len(p - r.p) < r.half) return true;
        return false;
    };
    // (OMSI_HOUSE_DUMP=<file>: every outline there is and what became of it, to look at over the photo)
    std::ofstream dump;
    if (const char* f = std::getenv("OMSI_HOUSE_DUMP")) dump.open(f);
    const auto tell = [&](const char* what, const std::vector<V2d>& p) {
        if (!dump) return;
        dump << what;
        for (const V2d q : p) {
            double la = 0, lo = 0;
            fr.to_latlon(q, la, lo);
            dump << ' ' << std::setprecision(9) << la << ',' << lo;
        }
        dump << '\n';
    };
    std::set<int> bus_edges; // the streets some line drives along
    for (const auto& r : routes)
        for (const auto& st : r.steps) bus_edges.insert(st.edge);
    // A wall that goes right across a street: its corners may all stand clear of it, one on either side. 1: only across a
    // driveway - a shopping centre with the ramps of its car park going in (Budapest's Etele Plaza was left out for them,
    // and small houses made up all round where it stands) -, 2: across a street.
    const auto across = [&](const std::vector<V2d>& o) {
        int found = 0;
        for (std::size_t i = 0; i < o.size(); ++i) {
            const V2d q0 = o[i], d = o[(i + 1) % o.size()] - q0;
            const int n = (std::max)(1, static_cast<int>(std::ceil(len(d))));
            for (int k = 0; k < n; ++k) {
                const V2d p = q0 + d * (static_cast<double>(k) / n);
                const auto at = cell(p);
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto it = rs_grid.find({at.first + x, at.second + y}); it != rs_grid.end())
                            for (const int j : it->second)
                                if (const auto& r = rs[static_cast<std::size_t>(j)]; static_cast<std::size_t>(j) < rs_streets && r.lv == 0 && r.road > 1.5 &&
                                                                                    std::fabs(cross(r.d, p - r.p)) < r.road * 0.5 && std::fabs(dot(r.d, p - r.p)) < 2.5) {
                                    if (r.edge < 0 || bus_edges.count(r.edge)) return 2;
                                    const auto& e = net.edges[static_cast<std::size_t>(r.edge)];
                                    if (e.highway != "service" || e.on_route || e.cls.bus_lane || !tag(e.tags, "bus").empty() || !tag(e.tags, "psv").empty()) return 2;
                                    found = 1;
                                }
            }
        }
        return found;
    };
    // How far its walls come into a carriageway: a lane with a wall on a third of it is no lane (the check above only
    // tells those that reach the middle).
    const auto into_road = [&](const std::vector<V2d>& o) {
        double deep = 0;
        for (std::size_t i = 0; i < o.size(); ++i) {
            const V2d q0 = o[i], d = o[(i + 1) % o.size()] - q0;
            const int n = (std::max)(1, static_cast<int>(std::ceil(len(d) / 10)));
            for (int k = 0; k < n; ++k) {
                const V2d a = q0 + d * (static_cast<double>(k) / n), b = q0 + d * (static_cast<double>(k + 1) / n);
                const auto at = cell((a + b) * 0.5);
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto it = rs_grid.find({at.first + x, at.second + y}); it != rs_grid.end())
                            for (const int j : it->second)
                                if (const auto& r = rs[static_cast<std::size_t>(j)]; static_cast<std::size_t>(j) < rs_streets && r.lv == 0 && r.road > 1.5 && r.edge >= 0)
                                    deep = (std::max)(deep, ground::into(a, b, r.p, r.d, r.road, 2.0));
            }
        }
        return deep;
    };
    const auto bite = [&](const std::vector<V2d>& o) { // (what nothing else gets out of the street)
        V2d lo = o[0], hi = o[0];
        for (const V2d q : o) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        std::vector<ground::Strip> on;
        const auto c0 = cell(lo), c1 = cell(hi);
        for (int x = c0.first - 1; x <= c1.first + 1; ++x)
            for (int y = c0.second - 1; y <= c1.second + 1; ++y)
                if (const auto it = rs_grid.find({x, y}); it != rs_grid.end())
                    for (const int j : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(j)]; static_cast<std::size_t>(j) < rs_streets && r.lv == 0 && r.road > 1.5 && r.edge >= 0) on.push_back({r.p, r.d, r.road, 3.0});
        return LineUp::clean(ground::bitten(o, on), 0.1, 3);
    };
    constexpr double kInRoad = 0.35; // (the map's outlines are not better than that)
    std::vector<std::vector<V2d>> yards; // of bus stations, building sites...
    for (const auto& [id, w] : osm.ways) {
        if (w.nodes.size() < 4 || w.nodes.front() != w.nodes.back() || !ground::open_ground(w.tags)) continue;
        std::vector<V2d> v;
        for (const auto n : w.nodes)
            if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) v.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (v.size() > 3) yards.push_back(std::move(v));
    }
    const auto in_yard = [&](V2d p) { return std::any_of(yards.begin(), yards.end(), [&](const auto& y) { return in_ring(y, p); }); };
    std::map<std::pair<int, int>, int> drawn_near; // by 100 m: the houses OpenStreetMap itself has
    int n_across = 0, n_back = 0, n_road = 0, n_road_back = 0, n_yard = 0;
    std::unique_ptr<LineUp> up;
    const auto in_street = [&](const std::vector<V2d>& p, V2d c) {
        int on = 0;
        for (const auto& q : p) on += road_gap(q) < -1.2;
        return road_gap(c) < 0 || on * 3 > static_cast<int>(p.size());
    };
    const bool listed_only = opt.objects.only_these_houses && opt.fill_houses && !mine[static_cast<std::size_t>(ObjectKind::house)].empty() && !stock.empty();
    static const std::set<std::string> kPlainOnes{"church", "cathedral", "chapel", "mosque", "synagogue", "temple", "greenhouse", "stadium", "grandstand", "train_station", "silo", "storage_tank", "ruins", "castle", "school", "hospital"};
    for (std::size_t ai = 0; ai < areas.size(); ++ai) {
        const auto& a = areas[ai];
        if (a.kind != 0) continue;
        if (of_station.count(a.id)) { // (plan_stations has it)
            area_out[ai] = 2;
            continue;
        }
        V2d c{};
        for (const auto& p : a.p) c = c + p;
        c = c * (1.0 / static_cast<double>(a.p.size()));
        double area = 0;
        for (std::size_t i = 0; i < a.p.size(); ++i) area += cross(a.p[i], a.p[(i + 1) % a.p.size()]);
        area = std::fabs(area) * 0.5;
        // (streets go under it: a roof, or a station the buses drive into. Middlesbrough's was left out for that, whole)
        if (places::is_bus_hall(*a.tags) && may_build(a.p) && (tag(*a.tags, "building") == "roof" || (area >= 150 && across(a.p) == 2)) && make_place(ai, true)) {
            area_out[ai] = 2;
            continue;
        }
        int crossed = area >= 15 ? across(a.p) : 0;
        // (a roof over its bays, a parked bus: the photo's readers take them for houses)
        if (!tag(*a.tags, "overture").empty() && area < 600 && in_yard(c)) {
            area_out[ai] = 1, ++n_yard;
            tell("yard", a.p);
            continue;
        }
        const bool in_lane = !crossed && area >= 15 && into_road(a.p) > kInRoad;
        // (a wall on the sidewalk, or a little in the street: that wall goes back, the building is not lost for it. The
        // middle of any town was full of holes where its largest buildings stand.)
        if (area >= 40 && ai < told.size() && !told[ai].placed && (crossed == 2 || (crossed == 1 && area < 150) || in_lane || (!crossed && in_street(a.p, c)))) {
            if (!up) up = std::make_unique<LineUp>(*this);
            std::vector<V2d> p = up->drawn_back(a.p);
            if (p.size() >= 3 && (across(p) || in_street(p, LineUp::middle_of(p)))) p = up->fit(std::move(p), 0.4);
            const auto fits = [&] { return p.size() >= 3 && std::fabs(LineUp::area(p)) >= 0.4 * area && !across(p) && !in_street(p, LineUp::middle_of(p)) && into_road(p) <= kInRoad; };
            if (!fits() && in_lane && !in_street(a.p, c))
                if (p = bite(a.p); p.size() < 3 || !LineUp::simple(p)) p.clear();
            if (fits()) {
                ++n_back, n_road_back += in_lane;
                auto& b = areas[ai];
                b.p = std::move(p), told[ai].skins.clear();
                c = LineUp::middle_of(b.p), area = std::fabs(LineUp::area(b.p)), crossed = 0;
                b.lo = b.hi = b.p[0];
                for (const V2d q : b.p) b.lo = {(std::min)(b.lo.x, q.x), (std::min)(b.lo.y, q.y)}, b.hi = {(std::max)(b.hi.x, q.x), (std::max)(b.hi.y, q.y)};
            }
        }
        const bool driven_in = crossed == 1 && area >= 150;
        if (crossed && !driven_in) {
            area_out[ai] = 1;
            ++n_across;
            if (dump) tell("across", a.p);
            continue;
        }
        if (in_lane && into_road(a.p) > kInRoad) {
            area_out[ai] = 1, ++n_road;
            tell("road", a.p);
            continue;
        }
        // on the street: the street wins (the map's outlines are a few metres off here and there)
        int on = 0;
        for (const auto& p : a.p) on += road_gap(p) < -1.2;
        const std::string& kind = tag(*a.tags, "building");
        const std::string& group = tag(*a.tags, "overture");
        const Told said = ai < told.size() ? told[ai] : Told{};
        static const std::set<std::string> kLandmarks{"obelisk", "lighthouse", "chimney", "water_tower", "silo", "storage_tank", "gasometer"};
        // (what the decoration draws as what it is: no house there)
        const bool canopy = kind == "roof" || kind == "carport" || (opt.decor > 0 && !far_lacking && !adding && (kLandmarks.count(tag(*a.tags, "man_made")) || (decor::cooling_tower(*a.tags) && area > decor::kCoolingLeast))); // (a petrol station's: no house, nor room for one)
        if (area < 15 || canopy || (said.placed ? on_path(c) || std::any_of(a.p.begin(), a.p.end(), on_path) : !driven_in && (road_gap(c) < 0 || on * 3 > static_cast<int>(a.p.size()))) || !may_build(a.p)) {
            area_out[ai] = canopy ? 2 : 1;
            tell(area < 15 ? "small" : canopy ? "canopy" : !may_build(a.p) ? "edits" : said.placed ? "path" : "street", a.p);
            continue;
        }
        if (kind == "train_station" && make_place(ai, false)) {
            area_out[ai] = 2;
            continue;
        }
        if (listed_only && area < 700 && group != "civic" && !kPlainOnes.count(kind)) { // (one of the list goes in its place)
            area_out[ai] = 1;
            continue;
        }
        for (const V2d p : a.p) mapped_at[cell(p)].push_back(p);
        mapped_at[cell(c)].push_back(c);
        if (group.empty()) ++drawn_near[cell(c, 100)];
        House h;
        h.poly = a.p;
        h.seed = hash_of(a.id);
        h.city = city_at(c);
        const CityLook& city = all_looks()[static_cast<std::size_t>(h.city)];
        const bool photos = faced.count(h.city) > 0, local_fronts = photos && city.row; // (as in Buenos Aires)
        double fl = std::atof(tag(*a.tags, "building:levels").c_str());
        double hm = std::atof(tag(*a.tags, "height").c_str());
        if (hm <= 2 && fl <= 0) hm = said.height, fl = said.floors;
        const TagOf of_it = [&](const char* k) -> const std::string& { return tag(*a.tags, k); };
        h.told = roof_told(of_it), h.use = use_of(of_it);
        hm = eaves_of(hm, fl, h.told);
        // its floors and its height up to the roof: measured or counted, guessed from space (that tells one storey from
        // three, not 3 m from 3.4), or the usual
        const double edge_ = local_fronts ? kParapet : 0.0;
        const bool measured = hm > 2, guessed = !measured && fl <= 0 && said.estimate > 0;
        if (measured && fl <= 0) fl = hm < 4.8 ? 1.0 : (std::max)(1.0, std::round(hm / 3.0));
        if (guessed) {
            fl = said.estimate < 5.2 ? 1.0 : (std::max)(2.0, std::round(said.estimate / 3.05));
            if (area < 45) fl = (std::min)(fl, 2.0);
        }
        const bool usual = fl <= 0;
        if (usual) fl = usual_storeys(city, area, use_of(kind, area), h.seed); // (0: a look without such a rule)
        if (usual && local_fronts && kind != "apartments") {
            const bool front = std::any_of(a.p.begin(), a.p.end(), [&](V2d p) { return road_gap(p) < 3; });
            fl = front && area > 40 && vary(h.seed, 3) < 0.25 ? 2 : 1;
            if (front && area > 60 && city.storeys_lo >= 3) fl = city.storeys_lo + static_cast<int>((h.seed >> 4) % static_cast<unsigned>((std::max)(1, city.storeys_hi - city.storeys_lo + 1))); // (the middle of a big city)
        }
        if (fl <= 0 && !local_fronts && area <= 900 && kind != "apartments" && kind != "garage" && kind != "garages" && kind != "shed" && kind != "roof" && kind != "kiosk" && kind != "hut" && kind != "service" && area > 35)
            fl = city.storeys_lo + static_cast<int>((h.seed >> 4) % static_cast<unsigned>((std::max)(1, city.storeys_hi - city.storeys_lo + 1)));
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
            tell("far", a.p);
            continue;
        }
        h.height = measured ? (std::max)(hm - edge_, h.floors * 2.6) : local_fronts ? h.floors * 2.95 + 0.1 + (guessed ? 0.35 : 0.4) * vary(h.seed, 4) : h.floors * 3.0 + 0.4;
        if (measured && h.floors >= 3 && (h.height / h.floors < 2.7 || h.height / h.floors > 3.5)) h.floors = (std::clamp)(static_cast<int>(std::lround((h.height - 0.4) / 3.0)), 3, 60); // (counted and measured do not agree: storeys as high as they are built)
        if (usual && local_fronts && area < 40 && h.floors == 1 && road_gap(c) > 12) h.height = 2.6; // (a shed behind the house)
        h.facade = static_cast<int>((h.seed >> 8) % kFacades);
        h.roof = has_aerial(c) ? nearest_roof(color(c, 2)) : static_cast<int>(h.seed % 6);
        if (const Rgb c = colour_said(tag(*a.tags, "roof:colour")); c.r >= 0) h.roof = nearest_roof(c);
        h.gable = h.told.pitched(); // (plan_shape has the last word)
        // what it is: its fronts follow from that
        static const std::set<std::string> kSheds{"industrial", "warehouse", "factory", "hangar", "manufacture", "depot", "works", "barn", "garages"},
            kShops{"retail", "commercial", "supermarket", "kiosk", "shop", "store"},
            kPlain{"church", "cathedral", "chapel", "mosque", "synagogue", "temple", "greenhouse", "stadium", "grandstand", "train_station", "silo", "storage_tank", "ruins", "castle", "monastery"}; // (no front of a house or a shop is theirs)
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
        const bool untold = (kind.empty() || kind == "yes") && (group.empty() || group == "yes");
        const bool sells = kShops.count(kind) || group == "commercial" || !tag(*a.tags, "shop").empty() || shop_in();
        if (!photos || kPlain.count(kind)) h.kind = Built::drawn;
        else if (kSheds.count(kind) || used_as == "industrial" || group == "industrial") h.kind = Built::shed;
        else if (h.floors >= 4 || (h.floors >= 2 && (kind == "apartments" || kind == "office" || kind == "hotel"))) h.kind = Built::flats;
        else if (sells) h.kind = area > 900 ? Built::shed : Built::shop;
        else if (untold && area > 700) h.kind = Built::shed;
        else h.kind = Built::house;
        // (what a guess from space makes 3 m of is no factory's height)
        if (h.kind == Built::shed && area > 160) h.height = (std::max)(h.height, 5.2 + 1.6 * vary(h.seed, 30));
        h.tint = colour_said(tag(*a.tags, "building:colour"));
        if (!kPlain.count(kind)) high_front(h, a.tags, area, photos);
        if (h.tint.r < 0) h.tint = usual_wall(city, h.seed);
        // (a row under one outline, a slab of an estate: the same bay over and over)
        if (kind == "terrace" && !city.row) h.uniform = true;
        else if (h.floors >= 4 && kind == "apartments" && (city.id == "poland" || city.id == "hungary" || city.flats_hi > 10))
            if (const Twin t = twin_of(h.poly); t.wide > 24 && t.deep < 18 && t.area > 0.8 * t.wide * t.deep) h.uniform = true;
        const bool may_sell = h.kind == Built::house && untold;
        Lot l;
        l.h = std::move(h), l.c = c, l.may_sell = may_sell, l.yard = said.yard, l.counted = !usual;
        if (said.skinned > 0.7 * area) l.skins = said.skins; // (they are all of it)
        compose(l, ai);
        tell("house", a.p);
        keep(std::move(l));
    }
    if (n_back) log::info("routegen: houses: " + std::to_string(n_back) + " with a wall drawn back from the street");
    if (n_road || n_road_back || n_yard)
        log::info("routegen: houses: " + std::to_string(n_road + n_road_back) + " stood on a carriageway (" + std::to_string(n_road_back) + " drawn back, " + std::to_string(n_road) + " left out); " + std::to_string(n_yard) + " in the yard of a bus station left out");
    make_small_stations();
    if (!opt.fill_houses) return;
    const bool own_stock = !mine[static_cast<std::size_t>(ObjectKind::house)].empty();

    // Where nobody has drawn the houses: the stretches of a street's side with nothing on them, side by side with the
    // houses that are there, wherever the photo has roofs.
    struct Taken {
        std::vector<V2d> q;
        V2d c;
        int stock;
    };
    std::vector<Taken> taken;
    std::vector<std::vector<V2d>> stock_at(stock.size()); // where each of the game's stands already
    std::map<std::pair<int, int>, std::vector<int>> taken_at; // by cells of 40 m
    std::map<std::pair<int, int>, std::vector<V2d>> tree_at;  // the mapped trees stay outside
    std::map<TileKey, int> stock_in;
    for (const auto& q : small_stations) {
        const V2d c = (q[0] + q[2]) * 0.5;
        taken_at[cell(c)].push_back(static_cast<int>(taken.size()));
        taken.push_back({q, c, -1});
    }
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && tag(n.tags, "natural") == "tree") {
            const V2d p = fr.to_plane(n.lat, n.lon);
            tree_at[cell(p)].push_back(p);
        }
    std::map<std::pair<int, int>, std::vector<V2d>> track_at; // by 40 m: no house on a railway
    for (const auto& t : surface())
        if (!t.e.pieces.empty())
            for (double s = 0; s <= t.e.length; s += 2) {
                const V2d p = spot(t.e, s).p;
                track_at[cell(p)].push_back(p);
            }
    auto built = [&](V2d p) { // a mapped building that is there, or a park, water, a wood...
        const auto near_ = cell(p);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = track_at.find({near_.first + x, near_.second + y}); it != track_at.end())
                    for (const V2d q : it->second)
                        if (len(q - p) < 2.5) return true;
        if (in_yard(p)) return true;
        const auto it = area_grid.find(cell(p, 100));
        if (it == area_grid.end()) return false;
        for (const int i : it->second) {
            const auto& a = areas[static_cast<std::size_t>(i)];
            if (a.kind == 7 || area_out[static_cast<std::size_t>(i)] == 1 || p.x < a.lo.x || p.y < a.lo.y || p.x > a.hi.x || p.y > a.hi.y) continue;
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
    // Where the outlines are whole a gap between houses is a gap: a lot is made up only where none is drawn on that side
    // of the street for some way. (Not where they are guessed from photos: they miss a house in three there, and the houses
    // stand wall to wall. What the photo has a roof on and no outline is one of those.)
    const bool whole = prints_ok && !latin();
    const auto drawn_by = [&](V2d front, V2d out) {
        if (!whole) return false;
        // (and where OpenStreetMap has the houses round about, what it leaves open is open: a bus station, a building site,
        // the strip beside the railway. Round Budapest's Kelenföld station a hundred houses stood in them)
        const auto far_at = cell(front, 100);
        int round_ = 0;
        for (int x = -2; x <= 2; ++x)
            for (int y = -2; y <= 2; ++y)
                if (const auto it = drawn_near.find({far_at.first + x, far_at.second + y}); it != drawn_near.end()) round_ += it->second;
        if (round_ >= 12) return true;
        const V2d c = front + out * 6.0;
        const auto at = cell(c);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = mapped_at.find({at.first + x, at.second + y}); it != mapped_at.end())
                    for (const V2d p : it->second)
                        if (dot(p - front, out) > 0 && len(p - c) < 32) return true;
        return false;
    };
    // Out of town there is nothing to make up: rows of houses stood along the road 56 through the woods by Szekszárd. A town is
    // where the map has a few houses, a street people live in, or built-up land.
    std::set<std::pair<int, int>> lived; // by 100 m
    std::vector<std::vector<V2d>> towns;
    for (const auto& [id, w] : osm.ways) {
        const auto &h = tag(w.tags, "highway"), &l = tag(w.tags, "landuse");
        const bool street = h == "residential" || h == "living_street", land = l == "residential" || l == "commercial" || l == "retail" || l == "industrial";
        if (!street && !land) continue;
        std::vector<V2d> line;
        for (const auto n : w.nodes)
            if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) line.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (street)
            for (std::size_t i = 0; i < line.size(); ++i) {
                lived.insert(cell(line[i], 100));
                if (i)
                    for (double s = 50, l2 = len(line[i] - line[i - 1]); s < l2; s += 50) lived.insert(cell(line[i - 1] + norm(line[i] - line[i - 1]) * s, 100));
            }
        else if (line.size() > 3 && w.nodes.front() == w.nodes.back()) towns.push_back(std::move(line));
    }
    std::map<std::pair<int, int>, bool> town_at;
    const auto in_town = [&](V2d p) {
        const auto at = cell(p, 50);
        if (const auto it = town_at.find(at); it != town_at.end()) return it->second;
        bool yes = false;
        const auto c = cell(p, 100);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y) yes = yes || lived.count({c.first + x, c.second + y}) > 0;
        int homes = 0;
        const auto m = cell(p);
        for (int x = -4; x <= 4 && !yes; ++x)
            for (int y = -4; y <= 4; ++y)
                if (const auto it = mapped_at.find({m.first + x, m.second + y}); it != mapped_at.end()) homes += static_cast<int>(it->second.size());
        yes = yes || homes >= 20; // (four houses: each has its corners there)
        for (std::size_t i = 0; i < towns.size() && !yes; ++i)
            for (const V2d q : {p, p + V2d{30, 0}, p + V2d{-30, 0}, p + V2d{0, 30}, p + V2d{0, -30}}) yes = yes || in_ring(towns[i], q);
        return town_at[at] = yes;
    };
    for (const int ei : order) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.inner || e.pieces.empty() || e.cls.side_dm() == 0 || e.cls.rank >= 3 || e.length < 12 || tag(e.tags, "bridge") == "yes") continue;
        if (limit_of(e).kmh > 65 || tag(e.tags, "maxspeed:type").find("rural") != std::string::npos || tag(e.tags, "source:maxspeed").find("rural") != std::string::npos) continue;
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
                if (!in_town(o.p)) continue;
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
                    if (const double mid = s + (std::min)(left, 9.0) * 0.5; drawn_by(front(mid), right_of(spot(e, mid).d) * static_cast<double>(side))) {
                        s += 3;
                        continue;
                    }
                    const int whose = city_at(at);
                    const CityLook& city = all_looks()[static_cast<std::size_t>(whose)];
                    const bool photos = faced.count(whose) > 0, local_fronts = photos && city.row;
                    double sum = 0;
                    int cnt = 0;
                    const auto dc = cell(at, 60);
                    for (int x = -1; x <= 1; ++x)
                        for (int y = -1; y <= 1; ++y)
                            if (const auto it = storeys.find({dc.first + x, dc.second + y}); it != storeys.end()) sum += it->second.first, cnt += it->second.second;
                    const unsigned f = (h0 >> 16) % 12;
                    int want = e.cls.rank >= 2 ? (f < 4 ? 1 : f < 8 ? 2 : f < 10 ? 3 : 6) : e.cls.rank == 1 ? (f < 6 ? 1 : f < 10 ? 2 : 3) : (f < 8 ? 1 : 2);
                    if (city.storeys_lo >= 3 || city.low_m2 > 0 || (!local_fronts && e.cls.rank < 2)) want = city.storeys_lo + static_cast<int>(f % static_cast<unsigned>((std::max)(1, city.storeys_hi - city.storeys_lo + 1)));
                    if (cnt >= 4) want = (std::clamp)(static_cast<int>(sum / cnt + (f < 3 ? -0.6 : f < 8 ? 0.4 : f < 10 ? 1.4 : e.cls.rank >= 1 ? 4.4 : 1.4)), 1, 16);
                    // one of the game's own
                    TileKey tk;
                    fr.tile_of(at, tk.first, tk.second);
                    const double k = fr.scale(tk.second);
                    bool put_one = false;
                    if (!stock.empty() && left > (own_stock ? 3 : 8) && (h0 >> 5) % 100 < (own_stock ? 100u : photos ? (city.id == "germany" || city.id == "poland" || (opt.textures > 0 && !city.row && !city.low_m2) ? 25u : 0u) : e.cls.rank >= 2 ? 65u : e.cls.rank == 1 ? 55u : 45u)) {
                        const std::size_t ns = stock.size();
                        for (std::size_t j = 0; j < ns && !put_one; ++j) {
                            const int si = static_cast<int>(((h0 >> 9) + j * 7) % ns);
                            const Stock& b = stock[static_cast<std::size_t>(si)];
                            const double w = b.width / k + 0.1, fl = b.height / 3.1;
                            if (own_stock ? w > left || (si == last && ns > 2)
                                          : si == last || w > left || (left - w > 0.8 && left - w < 5.0) || std::fabs(fl - want) > (std::max)(3.0, want * 0.45)) continue;
                            const auto q = quad(s, s + w, b.depth / k + 0.1, 0);
                            const V2d c = (q[0] + q[2]) * 0.5;
                            if (const auto& had = stock_at[static_cast<std::size_t>(si)]; std::any_of(had.begin(), had.end(), [&](V2d q0) { return len(q0 - c) < (own_stock ? 0.5 : 120.0); })) continue;
                            TileKey ck;
                            fr.tile_of(c, ck.first, ck.second);
                            if (stock_in[ck] >= (own_stock ? 250 : 60)) continue; // (each is an object of its own)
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
                            stock_at[static_cast<std::size_t>(si)].push_back(c);
                            ++stock_in[ck];
                            keep(std::move(l));
                            last = si;
                            s += w;
                            put_one = true;
                        }
                    }
                    if (put_one) continue;
                    const double plot = (std::clamp)(static_cast<double>(city.plot), 5.2, 14.0);
                    double w = plot * (0.97 + 0.0115 * (h0 % 32));
                    if (left <= plot * 1.44) w = left;
                    else if (left - w < plot * 0.63) w = left * 0.5;
                    // (a shop is on the bigger street, or where the map has one)
                    bool sells = (h0 >> 24) % 100 < (e.cls.rank >= 2 ? 50u : e.cls.rank == 1 ? 28u : 7u);
                    const double set = want <= 3 && !sells ? yard_of(ei, side < 0, whose) : 0.0;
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
                    h.height = local_fronts ? h.floors * 2.95 + 0.1 + 0.4 * vary(h0, 4) : h.floors * 3.0 + 0.5;
                    h.facade = static_cast<int>((h0 >> 20) % kFacades);
                    h.roof = has_aerial(c) ? nearest_roof(color(c, 2)) : static_cast<int>(h0 % 6);
                    if (const auto it = shop_at.find(cell(c)); it != shop_at.end())
                        for (const V2d& p : it->second) sells |= len(p - c) < 7;
                    h.city = whose, h.tint = usual_wall(city, h0);
                    l.yard = set;
                    h.kind = !photos ? Built::drawn : want >= 4 || (want == 3 && (h0 >> 25) % 2) ? Built::flats : sells ? Built::shop : Built::house;
                    if (want >= 5) high_front(h, nullptr, len(q[1] - q[0]) * len(q[2] - q[1]), photos);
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
    log::info("routegen: houses: " + std::to_string(n_map) + " mapped (" + std::to_string(n_far) + " out of sight, " + std::to_string(n_across) + " right across a street left out), filled in " + std::to_string(n_own) +
              " of our own and " + std::to_string(n_stock) + " of the game's");
}

// What lies round a house, in the coordinates of its cell's mesh: its middle c, k metres of the tile to one of the plane.
Around Gen::around_of(const Lot& l, V2d c, double k, double z0) const {
    Around a;
    const auto back = [c, k](V2d q) { return c + q * (1.0 / k); };
    a.street = [this, back, z0](V2d q) {
        const Beside b = beside(back(q));
        Around::Street s;
        s.gap = b.gap, s.walk = b.walk ? b.side - b.gap : 0.0, s.z = b.z + 0.25 - z0, s.plain = b.walk && b.edge >= 0;
        if (b.gap > 1e8) s.z = terrain(back(q)) - z0; // (no street near: as high as the ground there)
        return s;
    };
    a.ground = [this, back, z0](V2d q) { return terrain(back(q)) - z0; };
    std::vector<const Lot*> near_;
    const auto at = cell(l.c);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            if (const auto it = lot_at.find({at.first + x, at.second + y}); it != lot_at.end())
                for (const Lot* o : it->second)
                    if (o != &l && o->h.poly.size() >= 3) near_.push_back(o);
    for (const Lot* o : near_)
        for (std::size_t i = 0; i < o->h.poly.size() && i < o->h.sides.size(); ++i) {
            const V2d p = o->h.poly[i], q = o->h.poly[(i + 1) % o->h.poly.size()];
            if (o->h.sides[i] == Wall::front && len((p + q) * 0.5 - l.c) < 30) a.fronts.push_back({(p - c) * k, (q - c) * k});
        }
    a.taken = [near_ = std::move(near_), back](V2d q) {
        const V2d p = back(q);
        return std::any_of(near_.begin(), near_.end(), [&](const Lot* o) { return in_ring(o->h.poly, p); });
    };
    return a;
}

void Gen::settle_houses() {
    std::call_once(lots_once, [&] {
        plan_houses();
        std::future<bool> high = settle_high();
        dress_houses();
        hide_walls();
        fetch_skins();
        if (!high.get())
            for (auto& [k, v] : lots)
                for (auto& l : v) l.h.tall = -1; // (as they were drawn before)
        plan_shops();
    });
}

void Gen::add_houses(map::MapTileData& t) {
    settle_houses();
    const TileKey tk{t.grid_x, t.grid_y};
    const auto mine = lots.find(tk);
    if (mine == lots.end()) return;
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double k = fr.scale(tk.second);
    // The houses of a cell are one object, some 100 m wide: with 64 m a dense tile was 61 objects and 480 draw calls of the
    // same few textures over and over, now 25 and 240. (Not larger: what lies behind the camera is left out by the object.)
    const int across = (std::max)(1, static_cast<int>(std::lround(fr.tile_span() / 100.0)));
    const double wide = fr.tile_span() / across;
    std::map<std::pair<int, int>, std::vector<const Lot*>> cells;
    for (const auto& l : mine->second)
        cells[{(std::clamp)(static_cast<int>((l.c.x - org.x) / wide), 0, across - 1), (std::clamp)(static_cast<int>((l.c.y - org.y) / wide), 0, across - 1)}].push_back(&l);
    for (const auto& [ck, v] : cells) {
        const V2d c{org.x + (ck.first + 0.5) * wide, org.y + (ck.second + 0.5) * wide};
        const double z0 = terrain(c);
        o3d::WritableMesh m;
        house_materials(m);
        int part_no = 0;
        const auto finish = [&] {
            const std::string stem = "casas_" + std::to_string(tk.first) + "_" + std::to_string(tk.second) + "_" + std::to_string(ck.first) + "_" + std::to_string(ck.second) +
                                     (part_no ? "_" + std::to_string(part_no) : std::string());
            ++part_no;
            if (m.triangles.empty() || !write_house_sco(sco_dir, stem, std::move(m), true)) return;
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            put(t, sco_dir / (stem + ".sco"), c, z0, 0, {}, 0, true); // (at a height of its own: the ground's grid is too coarse to stand on)
        };
        std::vector<const Lot*> skinned;
        for (const Lot* l : v)
            if (!l->skins.empty()) skinned.push_back(l);
        if (!skinned.empty()) add_skins(t, skinned, c, z0, k, "fotos_" + std::to_string(tk.first) + "_" + std::to_string(tk.second) + "_" + std::to_string(ck.first) + "_" + std::to_string(ck.second));
        for (const Lot* l : v) {
            if (!l->skins.empty()) continue;
            if (m.vertices.size() > 50000) finish(), m = {}, house_materials(m); // (up to 65535 its triangles take 16 bit numbers)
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
            if (l->stock < 0 && add_pierced(m, h, c, z0, k)) continue;
            add_shops(m, *l, c, k, z0);
            if (!l->more.empty()) {
                add_pieces(m, *l, h, c, k);
                continue;
            }
            const CityLook* city = l->stock < 0 ? look_of_house(h) : nullptr;
            const bool roofed = h.roofed;
            if (city && l->shape.mine) h.roofed = false; // (add_shape makes it)
            add_house(m, h);
            h.roofed = roofed;
            if (!city) continue;
            Around a = around_of(*l, c, k, z0);
            for (const auto& o : openings_of(h))
                if (!shop_over(*l, o.wall, o.s0, o.s1, k)) a.openings.push_back({o.kind == FrontOpening::door ? Around::Opening::door : o.kind == FrontOpening::bay ? Around::Opening::bay : Around::Opening::garage, static_cast<int>(o.wall), o.s0, o.s1});
            if (std::any_of(l->shops.begin(), l->shops.end(), [](const ShopAt& s) { return s.back; })) a.street = {}; // (one walks up to it)
            a.skin = skin_of(m, h);
            a.fittings = opt.decor > 0;
            a.green = [this, c, k, &h](V2d q) { const int g = grows(c + q * (1.0 / k)); return g == Greenery::lawn || (g == Greenery::crown && h.floors > 3); }; // (over a low house: the tree beside it)
            double lon = 0;
            fr.to_latlon(l->c, a.lat, lon);
            a.wall = yard_wall(*l, tk, c, k, z0); // (route_map_gen_edges.inc.cpp draws it)
            add_shape(m, h, *city, l->shape, a);
        }
        finish();
    }
    const int count = static_cast<int>(mine->second.size());
    job.edit([&](Snapshot& s) { s.houses += count; });
}
