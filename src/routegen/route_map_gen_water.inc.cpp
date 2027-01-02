// Part of route_map_gen.cpp: the water: rivers, lakes, docks and the sea, the ground sunk under them, the piers over them.

namespace {
const Tags kNoTags;
void bounds_of(const std::vector<V2d>& p, V2d& lo, V2d& hi) {
    lo = hi = p.front();
    for (const auto& q : p) {
        lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)};
        hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
    }
}
// what of a polygon lies in a box (its parts joined along the box's sides: the even-odd rule does not mind)
std::vector<V2d> clip_to(std::vector<V2d> p, V2d lo, V2d hi) {
    for (int side = 0; side < 4 && !p.empty(); ++side) {
        const auto off = [&](V2d q) { return side == 0 ? q.x - lo.x : side == 1 ? hi.x - q.x : side == 2 ? q.y - lo.y : hi.y - q.y; };
        std::vector<V2d> o;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const V2d a = p[i], b = p[(i + 1) % p.size()];
            const double da = off(a), db = off(b);
            if (da >= 0) o.push_back(a);
            if ((da >= 0) != (db >= 0)) o.push_back(a + (b - a) * (da / (da - db)));
        }
        p = std::move(o);
    }
    return p;
}
} // namespace

// The big ones cut to the map's tiles (a river's whole shore is asked about for every point of the ground), and the rivers
// and canals that are only a line made as wide as they are.
void Gen::clip_water() {
    std::erase_if(areas, [](const Area& x) { return x.kind == 1 && x.tags && (tag(*x.tags, "amenity") == "fountain" || tag(*x.tags, "water") == "fountain"); }); // (a fountain stands on the ground: no lake at the level of the sea)
    const double span = fr.tile_span();
    std::vector<TileKey> all = tiles;
    all.insert(all.end(), ctx.begin(), ctx.end());
    std::vector<Area> cut;
    for (auto& a : areas) {
        if (a.kind != 1) continue;
        std::size_t n = a.p.size();
        for (const auto& h : a.holes) n += h.size();
        if (n < 160 && len(a.hi - a.lo) < 3000) continue;
        int part = 0;
        for (const auto& k : all) {
            const V2d o = fr.tile_origin(k.first, k.second), lo = o - V2d{40, 40}, hi = o + V2d{span + 40, span + 40};
            if (a.hi.x < lo.x || a.hi.y < lo.y || a.lo.x > hi.x || a.lo.y > hi.y) continue;
            Area q;
            q.p = clip_to(a.p, lo, hi);
            if (q.p.size() < 3) continue;
            for (const auto& h : a.holes)
                if (auto c = clip_to(h, lo, hi); c.size() >= 3) q.holes.push_back(std::move(c));
            q.kind = 1, q.tags = a.tags, q.id = a.id * 4096 - part++;
            bounds_of(q.p, q.lo, q.hi);
            cut.push_back(std::move(q));
        }
        a.p.clear();
    }
    std::erase_if(areas, [](const Area& a) { return a.p.empty(); });
    areas.insert(areas.end(), std::make_move_iterator(cut.begin()), std::make_move_iterator(cut.end()));
    const std::size_t whole = areas.size();
    std::vector<Area> lines;
    for (const auto& [id, w] : osm.ways) {
        const auto& kind = tag(w.tags, "waterway");
        if ((kind != "river" && kind != "canal" && kind != "stream" && kind != "drain") || (!tag(w.tags, "tunnel").empty() && tag(w.tags, "tunnel") != "no")) continue;
        double wide = std::atof(tag(w.tags, "width").c_str());
        if (wide <= 0) wide = kind == "river" ? 14 : kind == "canal" ? 9 : 0;
        if (wide < 6) continue; // (narrower than the ground can show)
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            const auto x = osm.nodes.find(w.nodes[i]), y = osm.nodes.find(w.nodes[i + 1]);
            if (x == osm.nodes.end() || y == osm.nodes.end()) continue;
            const V2d a = fr.to_plane(x->second.lat, x->second.lon), b = fr.to_plane(y->second.lat, y->second.lon), m = (a + b) * 0.5;
            if (len(b - a) < 0.5 || (!tile_near(a, nullptr, 60) && !tile_near(b, nullptr, 60) && !tile_near(m, nullptr, 60))) continue;
            bool in = false;
            for (std::size_t j = 0; j < whole && !in; ++j) in = areas[j].kind == 1 && in_area(areas[j], m);
            if (in) continue;
            const V2d d = norm(b - a), r = right_of(d) * (wide * 0.5), over = d * (wide * 0.2);
            Area q;
            q.p = {a - over - r, b + over - r, b + over + r, a - over + r};
            q.kind = 1, q.tags = &w.tags, q.id = id * 1024 + static_cast<std::int64_t>(i % 1024);
            bounds_of(q.p, q.lo, q.hi);
            lines.push_back(std::move(q));
        }
    }
    areas.insert(areas.end(), std::make_move_iterator(lines.begin()), std::make_move_iterator(lines.end()));
}

// The sea: a coastline has the land on its left. Each tile's part of it closed along the tile's sides, the water on the
// right; a tile no coastline comes near is sea when the one beside it is, all along their common side.
void Gen::load_coast() {
    std::vector<std::vector<std::int64_t>> v;
    {
        std::vector<const OWay*> w;
        for (const auto& [id, x] : osm.ways)
            if (tag(x.tags, "natural") == "coastline" && x.nodes.size() >= 2) w.push_back(&x);
        if (w.empty()) return;
        std::sort(w.begin(), w.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
        for (const auto* x : w) v.push_back(x->nodes);
    }
    for (bool again = true; again;) { // (never turned round: which side is which is all there is)
        again = false;
        for (std::size_t i = 0; i < v.size() && !again; ++i)
            for (std::size_t j = 0; j < v.size() && !again; ++j)
                if (i != j && v[i].front() != v[i].back() && v[i].back() == v[j].front()) {
                    v[i].insert(v[i].end(), v[j].begin() + 1, v[j].end());
                    v.erase(v.begin() + static_cast<std::ptrdiff_t>(j));
                    again = true;
                }
    }
    std::vector<std::vector<V2d>> lines;
    for (const auto& n : v) {
        std::vector<V2d> p;
        for (const auto id : n)
            if (const auto it = osm.nodes.find(id); it != osm.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (p.size() >= 2) lines.push_back(std::move(p));
    }
    const double span = fr.tile_span();
    std::vector<TileKey> all = tiles;
    all.insert(all.end(), ctx.begin(), ctx.end());
    std::map<TileKey, std::vector<Area>> sea;
    std::set<TileKey> open; // no coast in it
    std::int64_t next = -(1LL << 60);
    const auto area_of = [&](std::vector<V2d> p) {
        Area a;
        a.p = std::move(p);
        a.kind = 1, a.tags = &kNoTags, a.id = next++;
        bounds_of(a.p, a.lo, a.hi);
        return a;
    };
    for (const auto& k : all) {
        const V2d o = fr.tile_origin(k.first, k.second), lo = o - V2d{30, 30}, hi = o + V2d{span + 30, span + 30};
        const double W = hi.x - lo.x, H = hi.y - lo.y, round = 2 * (W + H);
        const auto in = [&](V2d p) { return p.x >= lo.x && p.y >= lo.y && p.x <= hi.x && p.y <= hi.y; };
        const auto rim = [&](V2d p) { // how far along the box's sides, clockwise from its south-west corner
            const double d[4] = {std::fabs(p.x - lo.x), std::fabs(hi.y - p.y), std::fabs(hi.x - p.x), std::fabs(p.y - lo.y)};
            const int s = static_cast<int>(std::min_element(d, d + 4) - d);
            return s == 0 ? p.y - lo.y : s == 1 ? H + p.x - lo.x : s == 2 ? H + W + hi.y - p.y : 2 * H + W + hi.x - p.x;
        };
        struct Part {
            std::vector<V2d> p;
            double in = -1, out = -1; // where on the rim it comes in and goes out
        };
        std::vector<Part> parts;
        std::vector<std::vector<V2d>> islands;
        for (const auto& line : lines) {
            const bool ring = len(line.front() - line.back()) < 0.01;
            if (ring && std::all_of(line.begin(), line.end(), in)) {
                double s = 0;
                for (std::size_t i = 0; i + 1 < line.size(); ++i) s += cross(line[i], line[i + 1]);
                if (s > 0) islands.push_back(line);
                continue;
            }
            std::vector<V2d> pts = line;
            if (ring) { // begun outside, so that no part of it is cut in two
                const auto at = std::find_if(line.begin(), line.end(), [&](V2d p) { return !in(p); });
                pts.assign(at, line.end());
                pts.insert(pts.end(), line.begin() + 1, at + 1);
            }
            Part cur;
            for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
                const V2d a = pts[i], d = pts[i + 1] - a;
                double t0 = 0, t1 = 1;
                bool any = true;
                for (int s = 0; s < 4 && any; ++s) {
                    const double q = s == 0 ? a.x - lo.x : s == 1 ? hi.x - a.x : s == 2 ? a.y - lo.y : hi.y - a.y, g = s == 0 ? d.x : s == 1 ? -d.x : s == 2 ? d.y : -d.y;
                    if (std::fabs(g) < 1e-12) any = q >= 0;
                    else if (g > 0) t0 = (std::max)(t0, -q / g);
                    else t1 = (std::min)(t1, -q / g);
                }
                if (!any || t0 >= t1) continue;
                if (t0 > 0 || cur.p.empty()) {
                    cur = {};
                    cur.p.push_back(a + d * t0);
                    if (t0 > 0) cur.in = rim(cur.p[0]);
                }
                cur.p.push_back(a + d * t1);
                if (t1 < 1) {
                    cur.out = rim(cur.p.back());
                    if (cur.in >= 0) parts.push_back(std::move(cur));
                    cur = {};
                }
            }
            // (a line that begins or ends inside: part of the coast was not downloaded; not guessed at)
        }
        if (parts.empty()) {
            if (islands.empty()) open.insert(k);
            else {
                Area a = area_of({lo, {lo.x, hi.y}, hi, {hi.x, lo.y}});
                a.holes = islands;
                sea[k].push_back(std::move(a));
            }
            continue;
        }
        std::vector<char> used(parts.size(), 0);
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (used[i]) continue;
            std::vector<V2d> p;
            std::size_t at = i;
            for (std::size_t guard = 0; guard <= parts.size() && !used[at]; ++guard) {
                used[at] = 1;
                p.insert(p.end(), parts[at].p.begin(), parts[at].p.end());
                // on along the sides, the water at the right hand: clockwise, to the next one that comes in
                const double from = parts[at].out;
                std::size_t to = i;
                double best = 1e18;
                for (std::size_t j = 0; j < parts.size(); ++j) {
                    double d = parts[j].in - from;
                    if (d < 0) d += round;
                    if (d < best) best = d, to = j;
                }
                const std::pair<double, V2d> corner[4] = {{0, lo}, {H, {lo.x, hi.y}}, {H + W, hi}, {2 * H + W, {hi.x, lo.y}}};
                std::vector<std::pair<double, V2d>> pass;
                for (const auto& [c, q] : corner) {
                    double d = c - from;
                    if (d < 0) d += round;
                    if (d < best) pass.push_back({d, q});
                }
                std::sort(pass.begin(), pass.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& q : pass) p.push_back(q.second);
                at = to;
            }
            if (p.size() < 3) continue;
            Area a = area_of(std::move(p));
            for (const auto& h : islands)
                if (in_ring(a.p, h.front())) a.holes.push_back(h);
            sea[k].push_back(std::move(a));
        }
    }
    for (bool again = true; again;) {
        again = false;
        for (auto it = open.begin(); it != open.end();) {
            const TileKey k = *it;
            const V2d o = fr.tile_origin(k.first, k.second);
            bool wet = false;
            const std::pair<TileKey, std::pair<V2d, V2d>> side[4] = {{{k.first - 1, k.second}, {{0, 0}, {0, span}}},
                                                                     {{k.first + 1, k.second}, {{span, 0}, {span, span}}},
                                                                     {{k.first, k.second - 1}, {{0, 0}, {span, 0}}},
                                                                     {{k.first, k.second + 1}, {{0, span}, {span, span}}}};
            for (const auto& [q, s] : side) {
                const auto n = sea.find(q);
                if (n == sea.end()) continue;
                bool all_wet = true;
                for (double t = 0.05; t < 1 && all_wet; t += 0.1) {
                    const V2d p = o + s.first + (s.second - s.first) * t;
                    all_wet = std::any_of(n->second.begin(), n->second.end(), [&](const Area& a) { return in_area(a, p); });
                }
                wet |= all_wet;
            }
            if (!wet) {
                ++it;
                continue;
            }
            sea[k].push_back(area_of({o - V2d{30, 30}, o + V2d{-30, span + 30}, o + V2d{span + 30, span + 30}, o + V2d{span + 30, -30}}));
            it = open.erase(it);
            again = true;
        }
    }
    std::size_t n = 0;
    for (auto& [k, a] : sea) n += a.size(), areas.insert(areas.end(), std::make_move_iterator(a.begin()), std::make_move_iterator(a.end()));
    log::info("routegen: " + std::to_string(n) + " pieces of sea from " + std::to_string(lines.size()) + " coastlines");
}

namespace {
bool read_water_file(const fs::path& f, std::array<double, 4>& h) {
    std::ifstream in(f, std::ios::binary);
    std::int32_t v = 0;
    float q[4]{};
    if (!in.read(reinterpret_cast<char*>(&v), 4) || !in.read(reinterpret_cast<char*>(q), 16)) return false;
    for (int i = 0; i < 4; ++i) h[static_cast<std::size_t>(i)] = q[i];
    return true;
}
double on_plane(const std::array<double, 4>& c, double u, double v) { return (c[0] * (1 - u) + c[1] * u) * (1 - v) + (c[2] * (1 - u) + c[3] * u) * v; }
} // namespace

bool Gen::water_level(V2d p, double& z) const {
    TileKey k;
    fr.tile_of(p, k.first, k.second);
    const auto it = water.find(k);
    if (it == water.end()) return false;
    const V2d o = fr.tile_origin(k.first, k.second);
    z = on_plane(it->second, (p.x - o.x) / fr.tile_span(), (p.y - o.y) / fr.tile_span());
    return true;
}

// The water's edge, a point every 0.75 m of it with the way to the water, and whether what is behind it is paved: a quay,
// not a bank. Where two pieces of the same water meet there is none.
void Gen::find_shore() {
    shore.clear(), shore_grid.clear();
    const auto lake = [&](V2d p) { return area_at(p, 1u << 1) >= 0; };
    for (const auto& a : areas) {
        if (a.kind != 1) continue;
        const auto ring = [&](const std::vector<V2d>& r) {
            const std::size_t first = shore.size();
            std::vector<char> sand; // the map says there is a beach behind it: no quay, whatever the photo looks like
            for (std::size_t i = 0; i < r.size(); ++i) {
                const V2d p = r[i], q = r[(i + 1) % r.size()];
                const double l = len(q - p);
                if (l < 0.01) continue;
                const V2d d = (q - p) * (1 / l), n = right_of(d);
                const int m = (std::max)(1, static_cast<int>(l / 0.75));
                for (int j = 0; j < m; ++j) {
                    const V2d at = p + d * (l * (j + 0.5) / m);
                    if (!tile_near(at, nullptr, 20)) continue;
                    const bool to = lake(at + n * 0.4), from = lake(at - n * 0.4);
                    if (to == from) continue;
                    const V2d in = to ? n : n * -1.0;
                    float wide = 1;
                    while (wide < 16 && lake(at + in * static_cast<double>(wide))) wide += 1;
                    shore_grid[cell(at, 8)].push_back(static_cast<int>(shore.size()));
                    int hard = 0, seen = 0;
                    for (const double back : {2.0, 4.0, 6.0}) {
                        const V2d b = at - in * back;
                        const int g = grows(b);
                        const Rgb c = clear_color(b, 1);
                        if (g < 0 || light_of(c) < 26) continue; // (no photo, the shade of what stands there)
                        ++seen, hard += g == Greenery::other && !(c.r > c.b * 1.3f && c.r > c.g * 1.06f); // (neither sand nor earth)
                    }
                    const int beach = (std::max)(area_at(at - in * 3.0, 1u << 8), area_at(at - in * 8.0, 1u << 8));
                    sand.push_back(beach >= 0 && areas[static_cast<std::size_t>(beach)].use != Use::rock);
                    shore.push_back({at, in, wide, seen > 0 && hard * 2 > seen});
                }
            }
            std::vector<char> was; // one kind for some 30 m of it
            for (std::size_t i = first; i < shore.size(); ++i) was.push_back(shore[i].paved);
            const int all = static_cast<int>(was.size());
            for (int i = 0; i < all; ++i) {
                int yes = 0, n = 0;
                for (int j = (std::max)(0, i - 20); j <= (std::min)(all - 1, i + 20); ++j) ++n, yes += was[static_cast<std::size_t>(j)];
                shore[first + static_cast<std::size_t>(i)].paved = yes * 2 > n && !sand[static_cast<std::size_t>(i)];
            }
        };
        ring(a.p);
        for (const auto& h : a.holes) ring(h);
    }
}

double Gen::shore_gap(V2d p, double most, const Shore** at) const {
    double best = 1e9;
    const auto c = cell(p, 8);
    const int r = static_cast<int>(std::ceil(most / 8));
    for (int a = -r; a <= r; ++a)
        for (int b = -r; b <= r; ++b)
            if (const auto it = shore_grid.find({c.first + a, c.second + b}); it != shore_grid.end())
                for (const int i : it->second)
                    if (const auto& s = shore[static_cast<std::size_t>(i)]; len(s.p - p) < best) {
                        best = len(s.p - p);
                        if (at) *at = &s;
                    }
    return best <= most ? best : 1e9;
}

// In a valley a river goes down more within a tile than its banks are high: a sheet as low as its lowest end would have the
// bed dug tens of metres under the streets beside it. There the sheets go down with the river.
bool Gen::bend_water(const std::map<TileKey, std::vector<char>>& is, const std::map<TileKey, std::vector<float>>& was, const std::set<std::pair<int, int>>& theirs) {
    std::map<std::pair<int, int>, int> no;
    std::vector<double> z;
    std::vector<char> fixed;
    std::vector<SheetPoint> pts;
    const auto corner = [](const TileKey& k, int i) { return std::pair<int, int>{k.first + (i & 1), k.second + (i >> 1)}; };
    for (const auto& [k, c] : water)
        for (int i = 0; i < 4; ++i)
            if (const auto [it, fresh] = no.try_emplace(corner(k, i), static_cast<int>(z.size())); fresh) z.push_back(c[static_cast<std::size_t>(i)]), fixed.push_back(1);
    bool any = false;
    std::set<std::pair<int, int>> level; // the corners of a tile whose water is where it was: a lake, a harbour, a flat river
    for (const auto& [k, w] : is) {
        const auto& h = was.at(k);
        std::vector<double> up;
        SheetPoint p;
        for (int i = 0; i < 4; ++i) p.c[static_cast<std::size_t>(i)] = no.at(corner(k, i));
        for (int y = 0; y < 61; ++y)
            for (int x = 0; x < 61; ++x) {
                const auto at = static_cast<std::size_t>(y * 61 + x);
                p.wet = w[at], p.u = x / 60.0, p.v = y / 60.0;
                if (!p.wet && ((x | y) & 1)) continue;
                double low = h[at];
                if (p.wet) {
                    for (int b = (std::max)(0, y - 1); b <= (std::min)(60, y + 1); ++b)
                        for (int a = (std::max)(0, x - 1); a <= (std::min)(60, x + 1); ++a) low = (std::min)(low, static_cast<double>(h[static_cast<std::size_t>(b * 61 + a)]));
                    up.push_back(low - on_plane(water.at(k), p.u, p.v));
                }
                p.z = low - (p.wet ? 0.25 : 0.4);
                pts.push_back(p);
            }
        std::sort(up.begin(), up.end());
        any = any || (up.size() >= 3 && (up[up.size() * 8 / 10] >= 3 || up[up.size() * 96 / 100] >= 6));
        if (up.size() < 3 || up[up.size() * 8 / 10] < 3) {
            for (int i = 0; i < 4; ++i) level.insert(corner(k, i));
            continue;
        }
        for (int i = 0; i < 4; ++i)
            if (!theirs.count(corner(k, i))) fixed[static_cast<std::size_t>(p.c[static_cast<std::size_t>(i)])] = 0;
    }
    if (!any) return false;
    for (const auto& c : level) fixed[static_cast<std::size_t>(no.at(c))] = 1;
    bend_sheets(z, fixed, pts);
    for (auto& [k, c] : water)
        for (int i = 0; i < 4; ++i) c[static_cast<std::size_t>(i)] = z[static_cast<std::size_t>(no.at(corner(k, i)))];
    return true;
}

// No sheet over the streets (press::sheets_under), nor over what lies beside them. Where a corner the map has already holds
// one up over a street of a new tile, that tile goes without: better no brook there than its streets under the ground.
bool Gen::lower_water(std::map<TileKey, std::vector<char>>& is, const std::map<TileKey, std::vector<float>>& was, const std::set<std::pair<int, int>>& theirs) {
    std::map<std::pair<int, int>, int> no;
    std::vector<double> z;
    std::vector<char> fixed;
    std::vector<SheetPoint> dry;
    std::vector<std::pair<TileKey, std::size_t>> streets; // (which of them are a street, and whose)
    const auto corner = [](const TileKey& k, int i) { return std::pair<int, int>{k.first + (i & 1), k.second + (i >> 1)}; };
    for (const auto& [k, c] : water)
        for (int i = 0; i < 4; ++i)
            if (const auto [it, fresh] = no.try_emplace(corner(k, i), static_cast<int>(z.size())); fresh) z.push_back(c[static_cast<std::size_t>(i)]), fixed.push_back(theirs.count(corner(k, i)) != 0);
    const auto point = [&](const TileKey& k, double u, double v, double most) {
        SheetPoint p;
        for (int i = 0; i < 4; ++i) p.c[static_cast<std::size_t>(i)] = no.at(corner(k, i));
        p.u = u, p.v = v, p.z = most;
        dry.push_back(p);
    };
    const double span = fr.tile_span();
    for (const auto& r : rs) {
        TileKey k;
        fr.tile_of(r.p, k.first, k.second);
        if (r.lv != 0 || !water.count(k)) continue;
        const V2d o = fr.tile_origin(k.first, k.second);
        streets.push_back({k, dry.size()});
        point(k, (std::clamp)((r.p.x - o.x) / span, 0.0, 1.0), (std::clamp)((r.p.y - o.y) / span, 0.0, 1.0), r.z - 0.5);
    }
    for (const auto& [k, w] : is) {
        const auto& h = was.at(k);
        const V2d o = fr.tile_origin(k.first, k.second);
        for (int y = 0; y < 61; y += 2)
            for (int x = 0; x < 61; x += 2)
                if (const auto at = static_cast<std::size_t>(y * 61 + x); !w[at] && road_gap(o + V2d{x * span / 60, y * span / 60}, -1, nullptr, nullptr, true) < 40) point(k, x / 60.0, y / 60.0, h[at] + 0.5);
    }
    const auto before = z;
    (void)press::sheets_under(z, fixed, dry);
    double most = 0;
    for (std::size_t i = 0; i < z.size(); ++i) most = (std::max)(most, before[i] - z[i]);
    for (auto& [k, c] : water)
        for (int i = 0; i < 4; ++i) c[static_cast<std::size_t>(i)] = z[static_cast<std::size_t>(no.at(corner(k, i)))];
    if (most > 0.01) log::info("routegen: water's sheets were over the streets: a corner down by " + std::to_string(most) + " m");
    std::set<TileKey> none;
    for (const auto& [k, i] : streets) {
        const bool held = theirs.count(corner(k, 0)) || theirs.count(corner(k, 1)) || theirs.count(corner(k, 2)) || theirs.count(corner(k, 3));
        if (held && press::sheet_over(z, dry[i]) > 1.0) none.insert(k); // (half a metre over the street itself)
    }
    for (const auto& k : none) water.erase(k), is.erase(k);
    if (!none.empty()) log::info("routegen: no water on " + std::to_string(none.size()) + " tiles: the map's own beside them holds it over their streets");
    return most > 0.3;
}

// OMSI has one sheet of water a tile, bent between its four corners, seen wherever the ground is lower. The ground goes down
// where there is water, each of its points as deep as takes the waterline to the shore itself; the bank comes down to it
// where no street holds it up. What else would lie under the sheet comes up to it.
void Gen::sink_water() {
    water.clear();
    const double span = fr.tile_span(), st = span / 60.0;
    const auto was = ground;
    const auto idx = [](int x, int y) { return static_cast<std::size_t>(y * 61 + x); };
    const auto at = [&](TileKey k, int x, int y, double& z) { // a point past the tile's edge is its neighbour's
        if (x < 0) --k.first, x += 60;
        else if (x > 60) ++k.first, x -= 60;
        if (y < 0) --k.second, y += 60;
        else if (y > 60) ++k.second, y -= 60;
        const auto it = was.find(k);
        if (it == was.end() || it->second.size() != 61 * 61) return false;
        z = it->second[idx(x, y)];
        return true;
    };
    const auto point = [&](TileKey k, int x, int y) { return fr.tile_origin(k.first, k.second) + V2d{x * st, y * st}; };
    find_shore();
    if (shore.empty() && std::none_of(areas.begin(), areas.end(), [](const Area& a) { return a.kind == 1; })) return;
    // A point of the ground's grid: is it to be under water, how far is it from the shore (+ on the land)? A canal narrower
    // than the grid is missed by most of its points: those just beside it go down too, or it would be a row of puddles.
    struct At {
        bool wet = false, held = true; // held: a street, a house or a quay needs it where it is
        bool quay = false;
        double off = 1e9;
    };
    const auto look = [&](V2d p) {
        At o;
        const bool lake = area_at(p, 1u << 1) >= 0;
        const Shore* s = nullptr;
        const double d = shore_gap(p, 16, &s);
        o.off = d > 1e8 ? (lake ? -16.0 : 16.0) : lake ? -d : d;
        if (!lake && d > 1e8) return o;
        const double gap = road_gap(p, -1, nullptr, nullptr, true);
        const bool thin = d < 1e8 && s->wide < 11;
        o.quay = d < 1e8 && s->paved;
        o.held = gap < 6 || o.quay || area_at(p, 1u) >= 0;
        o.wet = lake ? gap > (thin ? 2.5 : 4.0) : thin && gap > 2.5 && d < (std::max)(0.0, st * 0.72 - s->wide * 0.5) + 0.3;
        return o;
    };
    constexpr double kBank = 0.45; // how steep the bank is
    std::map<TileKey, std::vector<char>> is;
    std::map<TileKey, double> level;
    std::map<TileKey, double> street; // the lowest street of each tile that is no underpass
    for (const auto& r : rs) {
        TileKey k;
        fr.tile_of(r.p, k.first, k.second);
        if (r.lv != 0 || !tile_order.count(k)) continue;
        const auto [it, fresh] = street.try_emplace(k, r.z);
        if (!fresh) it->second = (std::min)(it->second, r.z);
    }
    for (const auto& k : tiles) {
        const auto& h = was.at(k);
        const V2d lo = fr.tile_origin(k.first, k.second) - V2d{16, 16}, hi = lo + V2d{span + 32, span + 32};
        if (h.size() != 61 * 61 || std::none_of(areas.begin(), areas.end(), [&](const Area& a) { return a.kind == 1 && a.hi.x > lo.x && a.hi.y > lo.y && a.lo.x < hi.x && a.lo.y < hi.y; })) continue;
        std::vector<char> w(61 * 61, 0);
        std::vector<double> in, out;
        for (int y = 0; y < 61; ++y)
            for (int x = 0; x < 61; ++x) {
                const double z = h[idx(x, y)];
                if ((w[idx(x, y)] = look(point(k, x, y)).wet)) in.push_back(z);
                else out.push_back(z);
            }
        if (in.size() < 3) continue;
        std::sort(in.begin(), in.end());
        std::sort(out.begin(), out.end());
        double l = in[in.size() / 3] - 0.25; // (banks and trees lift the heights' data, nothing lowers it)
        if (!out.empty()) l = (std::min)(l, (std::max)(out[out.size() / 12] - 0.4, l - 5.0));
        if (const auto s = street.find(k); s != street.end()) l = (std::min)(l, (std::max)(s->second - 0.5, l - 6.0));
        level[k] = l;
        is[k] = std::move(w);
    }
    if (level.empty()) return;
    std::map<TileKey, std::array<double, 4>> theirs; // the neighbours' that are there already
    for (const auto& k : ctx) {
        std::array<double, 4> h{};
        if (read_water_file(map_dir / ("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map.water"), h)) theirs[k] = h;
    }
    std::size_t n = 0;
    std::set<std::pair<int, int>> theirs_at; // the corners the neighbours have
    for (const auto& [k, l] : level) {
        std::array<double, 4> c{};
        for (int i = 0; i < 4; ++i) {
            const int cx = i & 1, cy = i >> 1;
            c[static_cast<std::size_t>(i)] = 1e9;
            bool fixed = false;
            for (int a = cx - 1; a <= cx; ++a)
                for (int b = cy - 1; b <= cy; ++b) {
                    const TileKey q{k.first + a, k.second + b};
                    if (const auto t = theirs.find(q); t != theirs.end()) c[static_cast<std::size_t>(i)] = t->second[static_cast<std::size_t>((cx - a) + 2 * (cy - b))], fixed = true, theirs_at.insert({k.first + cx, k.second + cy});
                    else if (const auto t2 = level.find(q); t2 != level.end() && !fixed) c[static_cast<std::size_t>(i)] = (std::min)(c[static_cast<std::size_t>(i)], t2->second);
                }
        }
        water[k] = c;
    }
    const bool bent = bend_water(is, was, theirs_at), steep = lower_water(is, was, theirs_at) || bent;
    const auto kept = [&](TileKey k, int x, int y) { // on the edge of a tile the map has already
        for (int a = x == 0 ? -1 : 0; a <= (x == 60 ? 1 : 0); ++a)
            for (int b = y == 0 ? -1 : 0; b <= (y == 60 ? 1 : 0); ++b)
                if (ctx.count({k.first + a, k.second + b})) return true;
        return false;
    };
    std::vector<TileKey> jobs;
    for (const auto& [k, w] : is) jobs.push_back(k);
    std::atomic<std::size_t> sunk_points{0};
    parallel(static_cast<int>(jobs.size()), workers(), job, [&](int job_i) {
        const TileKey k = jobs[static_cast<std::size_t>(job_i)];
        auto& h = ground.at(k);
        const auto& c = water.at(k);
        // the grid's points with those just past the tile's edge, over the water's sheet
        struct Pt {
            At a;
            V2d p;
            double z = 0;
            bool there = false;
        };
        std::vector<Pt> v(63 * 63);
        const auto pt = [&](int x, int y) -> Pt& { return v[static_cast<std::size_t>((y + 1) * 63 + x + 1)]; };
        for (int y = -1; y <= 61; ++y)
            for (int x = -1; x <= 61; ++x) {
                Pt& q = pt(x, y);
                q.p = point(k, x, y);
                double z = 0;
                if (!(q.there = at(k, x, y, z))) continue;
                q.a = look(q.p);
                q.z = z - on_plane(c, x / 60.0, y / 60.0);
                if (steep && q.z > (q.a.wet ? 5.0 : 5.0 + kBank * (std::max)(q.a.off, 0.0))) { // (a pond up the hill, a gorge's side: no hole down to the sheet)
                    q.a.wet = false, q.a.held = true, q.a.off = 16;
                    continue;
                }
                if (q.a.wet) continue;
                if (!q.a.held && q.a.off < st * 1.6) q.z = (std::min)(q.z, (std::max)(0.15, kBank * (std::max)(q.a.off, 0.0))); // the bank
                double sunk = 1e9, zs = 0;
                (void)road_gap(q.p, -1, nullptr, nullptr, true, &sunk, &zs);
                if (sunk > 7) q.z = (std::max)(q.z, q.a.held ? 0.25 : 0.15);
            }
        for (int y = 0; y < 61; ++y)
            for (int x = 0; x < 61; ++x) {
                if (kept(k, x, y)) continue;
                const Pt& q = pt(x, y);
                const double pz = on_plane(c, x / 60.0, y / 60.0);
                float& z = h[idx(x, y)];
                if (!q.a.wet) {
                    if (q.there) z = static_cast<float>(pz + q.z);
                    continue;
                }
                ++sunk_points;
                struct Side {
                    double z, f, l, w; // the land's height there, where between the two the shore is, how far, how much it counts
                };
                Side to[8];
                int m = 0;
                for (int b = -1; b <= 1; ++b)
                    for (int a = -1; a <= 1; ++a) {
                        const Pt& o = pt(x + a, y + b);
                        if ((!a && !b) || !o.there || o.a.wet) continue;
                        // (behind a quay's wall the water goes on a little, under its paving: no ground before the wall)
                        const double land = (std::max)(o.a.off - (o.a.quay ? 0.6 : 0.0), 0.0), deep = (std::max)(-q.a.off, 0.0) + (o.a.quay ? 0.6 : 0.0);
                        to[m++] = {(std::max)(o.z, 0.1), (std::clamp)(land + deep > 0.01 ? land / (land + deep) : 0.5, 0.03, 0.97), st * (a && b ? 1.4142 : 1.0), a && b ? 0.6 : 1.0};
                    }
                double best = 1e18, deep = (std::clamp)(-q.a.off * kBank, 0.6, 3.0);
                if (m)
                    for (double d = 0.35; d < 11; d *= 1.15) { // the depth that puts the waterline nearest to the shore all round
                        double miss = 0;
                        for (int i = 0; i < m; ++i) {
                            const double e = to[i].l * (to[i].z / (to[i].z + d) - to[i].f);
                            miss += to[i].w * e * e;
                        }
                        if (miss < best) best = miss, deep = d;
                    }
                z = static_cast<float>(pz - deep);
            }
    });
    n = sunk_points;
    for (const auto& [k, w] : is) // the same point in a neighbour without water
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b) {
                const TileKey q{k.first + a, k.second + b};
                if ((!a && !b) || is.count(q) || !tile_order.count(q)) continue;
                auto& to = ground.at(q);
                const auto& from = ground.at(k);
                if (to.size() != 61 * 61) continue;
                for (int y = b > 0 ? 60 : 0; y <= (b < 0 ? 0 : 60); ++y)
                    for (int x = a > 0 ? 60 : 0; x <= (a < 0 ? 0 : 60); ++x) to[idx(x - a * 60, y - b * 60)] = from[idx(x, y)];
            }
    // how far the waterline is from the shore, along the ground's own lines
    double miss = 0, worst = 0;
    std::size_t asked = 0;
    for (std::size_t i = 0; i < shore.size(); i += 5) {
        const V2d p = shore[i].p, in = shore[i].in;
        double lv = 0;
        if (!tile_near(p, nullptr, 0) || !water_level(p, lv) || road_gap(p) < 8) continue;
        double e = 6;
        for (double d = 0; d < 6; d += 0.25) {
            const auto wet_at = [&](double q) {
                double l2 = 0;
                const V2d r = p + in * q;
                return water_level(r, l2) && terrain(r) < l2;
            };
            if (wet_at(d + 0.25) && !wet_at(d - 0.25)) {
                e = d;
                break;
            }
            if (wet_at(-d + 0.25) && !wet_at(-d - 0.25)) {
                e = d;
                break;
            }
        }
        miss += e, worst = (std::max)(worst, e), ++asked;
    }
    char b[240];
    std::snprintf(b, sizeof(b), "routegen: water on %zu tiles, %zu points of the ground sunk; the waterline %.2f m off the shore (mean of %zu places, worst %.1f)", water.size(), n, asked ? miss / static_cast<double>(asked) : 0.0,
                  asked, worst);
    log::info(b);
}

// The tile's .water and its [water] in the .map (after [terrain], as the editor of the game writes it).
void Gen::write_water(const fs::path& tile, TileKey k) {
    const auto it = water.find(k);
    if (it == water.end()) return;
    {
        std::ofstream o(fs::path(tile.wstring() + L".water"), std::ios::binary | std::ios::trunc);
        const std::int32_t v = 1;
        o.write(reinterpret_cast<const char*>(&v), 4);
        for (const double h : it->second) {
            const float f = static_cast<float>(h);
            o.write(reinterpret_cast<const char*>(&f), 4);
        }
    }
    std::ifstream in(tile, std::ios::binary);
    std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const bool u16 = raw.size() > 1 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE;
    const auto wide = [&](const std::string& s) {
        std::string w;
        for (const char c : s) {
            w += c;
            if (u16) w += '\0';
        }
        return w;
    };
    if (raw.find(wide("[water]")) != std::string::npos) return;
    auto at = raw.find(wide("[terrain]"));
    if (at == std::string::npos) return;
    const std::string nl = wide("\n");
    for (int i = 0; i < 3; ++i) {
        if (i > 0 && raw.compare(at, wide("[").size(), wide("[")) == 0) break; // (the next block: never inside it)
        const auto e = raw.find(nl, at);
        if (e == std::string::npos) return;
        at = e + nl.size();
    }
    raw.insert(at, wide("[water]\r\n\r\n\r\n"));
    std::ofstream o(tile, std::ios::binary | std::ios::trunc);
    o.write(raw.data(), static_cast<std::streamsize>(raw.size()));
}

// Piers on their posts, breakwaters of stone; and the quays: their wall is where the shore is, to the centimetre, and the
// paving behind it covers what the ground's coarse grid makes of that.
void Gen::add_piers(map::MapTileData& t) {
    if (!water.count({t.grid_x, t.grid_y})) return;
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double k = fr.scale(t.grid_y);
    std::map<std::pair<int, int>, o3d::WritableMesh> cells; // 64 m
    int n = 0;
    const auto mine = [&](V2d p) {
        TileKey q;
        fr.tile_of(p, q.first, q.second);
        return q == TileKey{t.grid_x, t.grid_y};
    };
    const auto deck = [&](V2d p, V2d d, double hl, double hw, bool stone) {
        double lv = 0;
        if (!mine(p) || !water_level(p, lv) || n >= 1500) return;
        if (area_at(p, 1u << 1) < 0 && terrain(p) > lv + 0.6) return; // (what of it is on land needs no deck)
        const std::pair<int, int> c{static_cast<int>((p.x - org.x) / 64), static_cast<int>((p.y - org.y) / 64)};
        auto& m = cells[c];
        if (m.materials.empty()) place_materials(m);
        const V2d mid = org + V2d{(c.first + 0.5) * 64, (c.second + 0.5) * 64}, q = (p - mid) * k;
        ++n;
        // (heights from the water's at the cell's middle: the object lies there)
        double base = lv;
        (void)water_level(mid, base);
        const double z = lv - base;
        if (stone) {
            add_block(m, q, d, hl * k, hw * k, z - 5, z + 1.1, 0);
            return;
        }
        add_block(m, q, d, hl * k, hw * k, z + 0.72, z + 1.0, 6);
        if (n % 2)
            for (const int s : {-1, 1}) add_block(m, q + V2d{-d.y, d.x} * (s * (hw - 0.15) * k), d, 0.13, 0.13, z - 5, z + 1.55, 6);
    };
    std::vector<const OWay*> v;
    for (const auto& [id, w] : osm.ways) {
        const auto& mm = tag(w.tags, "man_made");
        if (mm == "pier" || mm == "breakwater" || mm == "groyne") v.push_back(&w);
    }
    std::sort(v.begin(), v.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    for (const OWay* w : v) {
        std::vector<V2d> p;
        for (const auto id : w->nodes)
            if (const auto it = osm.nodes.find(id); it != osm.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (p.size() < 2) continue;
        const bool stone = tag(w->tags, "man_made") != "pier";
        if (len(p.front() - p.back()) < 0.01 && p.size() > 3) { // drawn as an area: planks across it
            p.pop_back();
            const Turned b = box_of(p);
            const V2d r = right_of(b.d);
            for (double s = -b.l / 2 + 1; s < b.l / 2; s += 2) {
                const V2d o = b.c + b.d * s;
                std::vector<double> x;
                for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
                    const double a = dot(p[j] - o, b.d), c = dot(p[i] - o, b.d);
                    if ((a > 0) != (c > 0)) x.push_back(dot(p[j] + (p[i] - p[j]) * (a / (a - c)) - o, r));
                }
                std::sort(x.begin(), x.end());
                for (std::size_t i = 0; i + 1 < x.size(); i += 2)
                    for (double a = x[i]; a < x[i + 1] - 0.3; a += 30) { // (short enough to belong to a tile)
                        const double e = (std::min)(x[i + 1], a + 30);
                        deck(o + r * ((a + e) / 2), b.d, 1.0, (e - a) / 2, stone);
                    }
            }
            continue;
        }
        double wide = std::atof(tag(w->tags, "width").c_str());
        if (wide <= 0) wide = stone ? 6 : 2.4;
        for (std::size_t i = 0; i + 1 < p.size(); ++i) {
            const double l = len(p[i + 1] - p[i]);
            if (l < 0.3) continue;
            const V2d d = norm(p[i + 1] - p[i]);
            const int m = (std::max)(1, static_cast<int>(std::ceil(l / 4)));
            for (int j = 0; j < m; ++j) deck(p[i] + d * (l * (j + 0.5) / m), d, l / m / 2 + 0.05, wide / 2, stone);
        }
    }
    int quays = 0;
    for (const auto& a : areas) {
        if (a.kind != 1 || a.hi.x < org.x || a.hi.y < org.y || a.lo.x > org.x + fr.tile_span() || a.lo.y > org.y + fr.tile_span()) continue;
        const auto ring = [&](const std::vector<V2d>& r) {
            for (std::size_t i = 0; i < r.size(); ++i) {
                const V2d p = r[i], q = r[(i + 1) % r.size()];
                const double l = len(q - p);
                if (l < 0.25) continue;
                const V2d d = (q - p) * (1 / l);
                const int parts = (std::max)(1, static_cast<int>(std::ceil(l / 8)));
                for (int j = 0; j < parts && quays < 700; ++j) {
                    const V2d at = p + d * (l * (j + 0.5) / parts);
                    const Shore* s = nullptr;
                    double lv = 0;
                    if (!mine(at) || shore_gap(at, 1.5, &s) > 1.5 || !s->paved || std::fabs(dot(s->in, d)) > 0.3 || !water_level(at, lv) || road_gap(at) < 0.4) continue;
                    const V2d back = s->in * -1.0;
                    const double hl = l / parts / 2;
                    double wide = 0;
                    for (const double w : {3.2, 2.2, 1.2, 0.6}) {
                        if (wide > 0) break;
                        bool room = true;
                        for (const double x : {-hl, 0.0, hl}) room = room && road_gap(at + d * x + back * w) > 0.3 && area_at(at + d * x + back * w, 1u) < 0;
                        if (room) wide = w;
                    }
                    if (wide <= 0) wide = 0.4;
                    const double top = (std::clamp)((std::max)(terrain(at + back * (wide + 0.5)), terrain(at + back * (wide + 3.5))) + 0.05 - lv, 0.4, 5.0);
                    const std::pair<int, int> c{static_cast<int>((at.x - org.x) / 64), static_cast<int>((at.y - org.y) / 64)};
                    auto& m = cells[c];
                    if (m.materials.empty()) place_materials(m);
                    const V2d mid = org + V2d{(c.first + 0.5) * 64, (c.second + 0.5) * 64};
                    double base = lv;
                    (void)water_level(mid, base);
                    const double z = lv - base, up = z + top + (quays % 2) * 0.012; // (two that overlap at a corner do not flicker)
                    add_block(m, (at + back * (wide / 2) - mid) * k, d, (hl + 0.04) * k, wide / 2 * k, z - 4, up, 0);
                    if (wide > 1 && quays % 2 == 0) add_block(m, (at + back * 0.45 - mid) * k, d, 0.15, 0.15, up - 0.05, up + 0.45, 1); // (where the boats are tied)
                    ++quays;
                }
            }
        };
        ring(a.p);
        for (const auto& h : a.holes) ring(h);
    }
    for (auto& [c, m] : cells) {
        const std::string stem = "muelle_" + std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y) + "_" + std::to_string(c.first) + "_" + std::to_string(c.second);
        if (m.triangles.empty() || !write_house_sco(sco_dir, stem, std::move(m), true)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        const V2d mid = org + V2d{(c.first + 0.5) * 64, (c.second + 0.5) * 64};
        double z = 0;
        (void)water_level(mid, z);
        put(t, sco_dir / (stem + ".sco"), mid, z, 0, {}, 0, true);
    }
    if (n || quays) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(n) + " pieces of pier, " + std::to_string(quays) + " of quay");
}
