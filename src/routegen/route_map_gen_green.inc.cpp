// Part of route_map_gen.cpp: what stands in the open: trees, parked cars, plazas, playgrounds, cemeteries, pitches.

static bool in_ring(const std::vector<V2d>& r, V2d p) {
    bool in = false;
    for (std::size_t k = 0, j = r.size() - 1; k < r.size(); j = k++)
        if ((r[k].y > p.y) != (r[j].y > p.y) && p.x < (r[j].x - r[k].x) * (p.y - r[k].y) / (r[j].y - r[k].y) + r[k].x) in = !in;
    return in;
}

bool Gen::in_area(const Area& a, V2d p) {
    if (p.x < a.lo.x || p.y < a.lo.y || p.x > a.hi.x || p.y > a.hi.y || !in_ring(a.p, p)) return false;
    for (const auto& h : a.holes)
        if (in_ring(h, p)) return false;
    return true;
}

std::shared_ptr<const Greenery> Gen::grown_on(TileKey k) {
    {
        std::lock_guard<std::mutex> lk(grown_mu);
        if (const auto it = grown_kept.find(k); it != grown_kept.end()) return it->second;
    }
    std::shared_ptr<const Greenery> g; // (a square photo of the tile's square on the plane)
    if (const auto it = aerial.find(k); it != aerial.end() && it->second.ok())
        if (auto q = std::make_shared<Greenery>(read_greenery(it->second, fr.tile_span() * fr.scale(k.second))); q->n > 0) g = std::move(q);
    std::lock_guard<std::mutex> lk(grown_mu);
    return grown_kept.try_emplace(k, std::move(g)).first->second;
}
int Gen::grows(V2d p) {
    TileKey k;
    double lx = 0, ly = 0;
    fr.tile_of(p, k.first, k.second, &lx, &ly);
    const auto g = grown_on(k);
    const double m = fr.scale(k.second);
    return g ? static_cast<int>(g->at(lx * m, ly * m)) : -1;
}
Rgb Gen::clear_color(V2d p, int r) {
    TileKey k;
    fr.tile_of(p, k.first, k.second);
    const auto g = grown_on(k);
    const Rgb c = color(p, r);
    return g ? g->tone.clear(c) : c;
}

// What an area is by its tags: Area::kind (-1: nothing of interest) and its use
int Gen::kind_of(const Tags& t, Use& use) {
    const std::string &b = tag(t, "building"), &n = tag(t, "natural"), &l = tag(t, "landuse"), &e = tag(t, "leisure"), &am = tag(t, "amenity"),
                      &pl = tag(t, "place");
    use = Use::none;
    if (!b.empty() && b != "no") return 0;
    if (const std::string& w = tag(t, "waterway"); n == "water" || w == "riverbank" || w == "dock" || l == "basin" || l == "reservoir") {
        // (a dry basin, a pool on a roof)
        if (tag(t, "intermittent") == "yes" || std::atoi(tag(t, "layer").c_str()) > 0 || tag(t, "basin") == "infiltration" || tag(t, "basin") == "detention") return -1;
        return 1;
    }
    if (const std::string& to = tag(t, "tourism"); to == "camp_site" || to == "caravan_site") return use = Use::camp, 2;
    if (n == "wood" || l == "forest") return 4;
    if (n == "beach") {
        const std::string& s = tag(t, "surface");
        return use = s == "pebblestone" || s == "gravel" || s == "shingle" || s == "rock" || s == "stone" ? Use::rock : Use::beach, 8;
    }
    if (n == "sand" || n == "dune") return use = Use::sand, 8;
    if (n == "shingle" || n == "bare_rock") return use = Use::rock, 8;
    if (e == "beach_resort") return use = Use::resort, 8;
    if (l == "cemetery" || am == "grave_yard") return use = Use::cemetery, 2;
    if (e == "playground") return use = Use::playground, 2;
    if (e == "pitch") return use = Use::pitch, 2;
    if (e == "park" || e == "garden" || e == "common" || e == "dog_park" || e == "recreation_ground" || e == "nature_reserve") return use = Use::park, 2;
    if (pl == "square") return use = Use::plaza, 2;
    if (const std::string& h = tag(t, "highway"); (h == "pedestrian" || h == "footway") && tag(t, "area") == "yes") return use = Use::plaza, 2;
    // (a green with a name is a square somebody goes to)
    if (l == "recreation_ground" || l == "village_green" || (l == "grass" && !tag(t, "name").empty())) return use = Use::park, 2;
    if (l == "grass" || l == "flowerbed" || l == "recreation_ground" || l == "village_green" || n == "scrub" || n == "grassland" || n == "heath") return 2;
    if (l == "farmland" || l == "meadow") return 3;
    if (am == "parking") return use = Use::parking, 5;
    if (am == "school" || e == "schoolyard") return use = Use::school, 6;
    return -1;
}

// Areas drawn as relations: their outer ways joined into rings, the inner ones their holes. A building around a courtyard comes in
// two halves that leave it open (the blocks of a Hungarian town are drawn so, and were all missing).
void Gen::load_multi_areas() {
    for (const auto& [id, rel] : osm.rels) {
        if (const auto& ty = tag(rel.tags, "type"); ty != "multipolygon" && ty != "boundary") continue;
        Use use{};
        const int kind = kind_of(rel.tags, use);
        if (kind < 0) continue;
        const bool house = kind == 0 && tag(rel.tags, "building") != "train_station"; // (Budapest-Keleti is one, and stays whole)
        std::vector<std::vector<std::int64_t>> outer, inner;
        for (const auto& m : rel.members) {
            if (m.type != 'w') continue;
            const auto it = osm.ways.find(m.ref);
            if (it == osm.ways.end() || it->second.nodes.size() < 2) continue;
            const auto& w = it->second;
            const bool hole = m.role == "inner";
            if (Use u{}; !hole && w.nodes.front() == w.nodes.back() && kind_of(w.tags, u) == kind) continue; // (an area by itself already)
            (hole ? inner : outer).push_back(w.nodes);
        }
        const auto rings = [&](std::vector<std::vector<std::int64_t>> v) {
            std::vector<std::vector<V2d>> out;
            while (!v.empty()) {
                auto r = std::move(v.back());
                v.pop_back();
                for (bool more = true; more && r.front() != r.back();) {
                    more = false;
                    for (std::size_t i = 0; i < v.size() && !more; ++i) {
                        auto& q = v[i];
                        if (q.front() != r.back() && q.back() != r.back()) continue;
                        if (q.front() != r.back()) std::reverse(q.begin(), q.end());
                        r.insert(r.end(), q.begin() + 1, q.end());
                        v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
                        more = true;
                    }
                }
                if (r.front() != r.back() || r.size() < 4) continue; // (part of it was not downloaded)
                std::vector<V2d> p;
                for (std::size_t i = 0; i + 1 < r.size(); ++i)
                    if (const auto it = osm.nodes.find(r[i]); it != osm.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
                if (p.size() >= 3) out.push_back(std::move(p));
            }
            return out;
        };
        const auto holes = rings(std::move(inner));
        int part = 0;
        for (auto& r : rings(std::move(outer))) {
            if (house) {
                for (auto& h : ground::around_courts(std::move(r), holes)) {
                    Area a;
                    a.kind = kind, a.use = use, a.tags = &rel.tags;
                    a.id = -(id * 64 + (part++ & 63));
                    a.lo = a.hi = h.front();
                    for (const auto& p : h) a.lo = {(std::min)(a.lo.x, p.x), (std::min)(a.lo.y, p.y)}, a.hi = {(std::max)(a.hi.x, p.x), (std::max)(a.hi.y, p.y)};
                    a.p = std::move(h);
                    areas.push_back(std::move(a));
                }
                continue;
            }
            Area a;
            a.kind = kind;
            a.use = use;
            a.tags = &rel.tags;
            a.id = -(id * 64 + (part++ & 63)); // (no way has that)
            a.lo = a.hi = r.front();
            for (const auto& p : r) {
                a.lo = {(std::min)(a.lo.x, p.x), (std::min)(a.lo.y, p.y)};
                a.hi = {(std::max)(a.hi.x, p.x), (std::max)(a.hi.y, p.y)};
            }
            for (const auto& h : holes)
                if (in_ring(r, h.front())) a.holes.push_back(h);
            a.p = std::move(r);
            areas.push_back(std::move(a));
        }
    }
}

// The footways that are not a street's sidewalk, as points every 2 m
void Gen::load_walks() {
    std::vector<const OWay*> v;
    for (const auto& [id, w] : osm.ways) {
        const std::string &h = tag(w.tags, "highway"), &f = tag(w.tags, "footway");
        if ((h == "footway" || h == "path" || h == "pedestrian") && f != "sidewalk" && f != "crossing" && tag(w.tags, "area") != "yes" && on_ground(w.tags)) v.push_back(&w);
    }
    std::sort(v.begin(), v.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    int n = 0;
    for (const OWay* w : v) {
        double left = 0;
        const ONode* was = nullptr;
        for (const auto id : w->nodes) {
            const auto it = osm.nodes.find(id);
            if (it == osm.nodes.end()) continue;
            if (was) {
                const V2d a = fr.to_plane(was->lat, was->lon), b = fr.to_plane(it->second.lat, it->second.lon);
                const double l = len(b - a);
                if (l > 0.01 && l < 2000) {
                    const V2d d = (b - a) * (1 / l);
                    double s = left;
                    for (; s < l; s += 2) {
                        walk_grid[cell(a + d * s, 10)].push_back(static_cast<int>(walks.size()));
                        walks.push_back({a + d * s, d, n++});
                    }
                    left = s - l;
                }
            }
            was = &it->second;
        }
    }
}

const Gen::Walk* Gen::walk_near(V2d p, double within) const {
    const Walk* best = nullptr;
    const auto c = cell(p, 10);
    const int r = static_cast<int>(std::ceil(within / 10));
    for (int a = -r; a <= r; ++a)
        for (int b = -r; b <= r; ++b)
            if (const auto it = walk_grid.find({c.first + a, c.second + b}); it != walk_grid.end())
                for (const int i : it->second)
                    if (const double d = len(walks[static_cast<std::size_t>(i)].p - p); d < within) within = d, best = &walks[static_cast<std::size_t>(i)];
    return best;
}

// Is there a street of the map this near? (With the bus' own streets only, nothing is seen from farther.)
bool Gen::near_street(V2d p, double within) const {
    if (!opt.only_route) return true;
    const auto c = cell(p);
    const int r = static_cast<int>(std::ceil(within / 40));
    for (int n = 0; n <= r; ++n) // (from the inside out)
        for (int a = -n; a <= n; ++a)
            for (int b = -n; b <= n; ++b) {
                if ((std::max)(std::abs(a), std::abs(b)) != n) continue;
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& q = rs[static_cast<std::size_t>(i)]; len(p - q.p) - q.half < within) return true;
            }
    return false;
}

static double area_size(const std::vector<V2d>& p) {
    double s = 0;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) s += cross(p[j], p[i]);
    return std::fabs(s) * 0.5;
}
struct Turned { // the box round an area, turned like its longest side
    V2d c, d;   // middle, along its length
    double l = 0, w = 0;
};
static Turned box_of(const std::vector<V2d>& p) {
    Turned o;
    double far_ = 0;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if (const double l = len(p[i] - p[j]); l > far_) far_ = l, o.d = norm(p[i] - p[j]);
    double u0 = 1e18, u1 = -1e18, v0 = 1e18, v1 = -1e18;
    const V2d r = right_of(o.d);
    for (const auto& q : p) {
        u0 = (std::min)(u0, dot(q, o.d)), u1 = (std::max)(u1, dot(q, o.d));
        v0 = (std::min)(v0, dot(q, r)), v1 = (std::max)(v1, dot(q, r));
    }
    o.c = o.d * ((u0 + u1) / 2) + r * ((v0 + v1) / 2);
    o.l = u1 - u0, o.w = v1 - v0;
    if (o.w > o.l) std::swap(o.l, o.w), o.d = r;
    return o;
}

// A garden that is somebody's own has no benches for the street to use; a lawn between streets, as wide as a square and
// with nothing on it, is one, whatever its tags say. (Not the ones inside a roundabout nor beside a motorway.)
void Gen::sort_greens() {
    int up = 0, off = 0;
    for (auto& a : areas) {
        if (a.kind != 2 || !a.tags) continue;
        const Tags& t = *a.tags;
        if (a.use == Use::park && tag(t, "leisure") == "garden") {
            const std::string& who = tag(t, "access");
            if (who == "private" || who == "no" || tag(t, "garden:type") == "residential" || (tag(t, "name").empty() && area_size(a.p) < 900)) a.use = Use::none, ++off;
            continue;
        }
        if (a.use != Use::none || tag(t, "landuse") != "grass") continue;
        const double size = area_size(a.p);
        if (size < 800 || size > 20000) continue;
        const Turned b = box_of(a.p);
        if (b.w < 22 || size < b.l * b.w * 0.6 || !tile_near(b.c)) continue;
        int all = 0, by = 0, fast = 0, ring = 0;
        for (std::size_t i = 0, n = a.p.size(); i < n; ++i) {
            const V2d p = a.p[i], d = a.p[(i + 1) % n] - p;
            const int m = (std::max)(1, static_cast<int>(len(d) / 6));
            for (int j = 0; j < m; ++j, ++all) {
                const Beside q = beside(p + d * ((j + 0.5) / m));
                if (q.gap > 14) continue;
                const Edge* e = q.edge >= 0 ? &net.edges[static_cast<std::size_t>(q.edge)] : nullptr;
                fast += e && e->cls.rank >= 3, ring += e && e->roundabout;
                by += !e || e->cls.rank < 3;
            }
        }
        if (by * 100 < all * 30 || fast * 100 > all * 20 || ring * 100 > all * 35) continue;
        if (std::any_of(net.clusters.begin(), net.clusters.end(), [&](const Cluster& c) { return c.round && in_area(a, c.c); })) continue;
        int in = 0, built = 0;
        const double step = (std::max)(4.0, b.l / 14);
        for (double y = a.lo.y + step / 2; y < a.hi.y; y += step)
            for (double x = a.lo.x + step / 2; x < a.hi.x; x += step)
                if (in_area(a, {x, y})) ++in, built += area_at({x, y}, 1u) >= 0;
        if (in < 8 || built * 100 > in * 6) continue;
        a.use = Use::park, ++up;
    }
    log::info("routegen: " + std::to_string(up) + " lawns that are squares, " + std::to_string(off) + " private gardens");
}

// The squares nobody has mapped: a block with streets all round it, green on the photo and without houses; or the green
// part of a block beside its street, with trees. And the paths of those that have none on the map: the lines across them
// that are not grass.
void Gen::find_squares() {
    real_houses(); // (what is built there decides what is a square)
    if (job.cancelled()) return;
    sort_greens();
    constexpr double kStep = 4;
    const double span = fr.tile_span();
    std::map<std::pair<int, int>, std::uint8_t> grid; // 1 open ground, 2 also green, 4 a building or something mapped, 8 a tree
    std::vector<std::vector<std::pair<std::pair<int, int>, std::uint8_t>>> part(tiles.size());
    parallel(static_cast<int>(tiles.size()), workers(), job, [&](int i) {
        const auto k = tiles[static_cast<std::size_t>(i)];
        const V2d o = fr.tile_origin(k.first, k.second);
        const auto grown = grown_on(k);
        if (!grown) return;
        const double m = fr.scale(k.second);
        for (int y = static_cast<int>(std::ceil(o.y / kStep)); y * kStep < o.y + span; ++y)
            for (int x = static_cast<int>(std::ceil(o.x / kStep)); x * kStep < o.x + span; ++x) {
                const V2d p{x * kStep, y * kStep};
                if (road_gap(p) < 0.3) continue;
                const auto what = grown->at((p.x - o.x) * m, (p.y - o.y) * m);
                std::uint8_t v = what == Greenery::crown ? 11 : what == Greenery::lawn ? 3 : 1;
                if (const int a = area_at(p, 0b101111111u); a >= 0) { // (a bed of grass by itself may be a part of one)
                    const auto& q = areas[static_cast<std::size_t>(a)];
                    v = static_cast<std::uint8_t>(q.kind == 2 && q.use == Use::none ? v | 2 : v | 4);
                }
                part[static_cast<std::size_t>(i)].push_back({{x, y}, v});
            }
    });
    if (job.cancelled()) return;
    for (const auto& v : part) grid.insert(v.begin(), v.end());
    static const Tags none;
    std::set<std::pair<int, int>> done;
    int found = 0, parts = 0, lines = 0;
    // cells -> a square, where they are as wide and as whole as one is
    const auto make = [&](const std::vector<std::pair<int, int>>& in, double least) {
        std::vector<V2d> pts, hull; // its outline: a square has no dents worth a name
        for (const auto& c : in) pts.push_back({c.first * kStep, c.second * kStep});
        std::sort(pts.begin(), pts.end(), [](V2d a, V2d b) { return std::tie(a.x, a.y) < std::tie(b.x, b.y); });
        for (int turn = 0; turn < 2; ++turn) {
            const auto base = hull.size();
            for (const V2d p : pts) {
                while (hull.size() >= base + 2 && cross(hull.back() - hull[hull.size() - 2], p - hull.back()) <= 0) hull.pop_back();
                hull.push_back(p);
            }
            hull.pop_back();
            std::reverse(pts.begin(), pts.end());
        }
        if (hull.size() < 3) return false;
        const Turned b = box_of(hull);
        if (area_size(hull) > static_cast<double>(in.size()) * kStep * kStep * 1.25 || b.w < least) return false; // (a verge, a median)
        Area a;
        a.p = std::move(hull);
        a.lo = a.hi = a.p[0];
        for (const V2d p : a.p) a.lo = {(std::min)(a.lo.x, p.x), (std::min)(a.lo.y, p.y)}, a.hi = {(std::max)(a.hi.x, p.x), (std::max)(a.hi.y, p.y)};
        a.kind = 2, a.use = Use::park, a.tags = &none;
        const auto from = *std::min_element(in.begin(), in.end());
        a.id = -(std::int64_t{1} << 60) + static_cast<std::int64_t>(from.first) * 4000037 + from.second; // (nothing of the map has that)
        const auto c0 = cell(a.lo, 100), c1 = cell(a.hi, 100);
        for (int x = c0.first; x <= c1.first; ++x)
            for (int y = c0.second; y <= c1.second; ++y) area_grid[{x, y}].push_back(static_cast<int>(areas.size()));
        areas.push_back(std::move(a));
        return true;
    };
    constexpr std::pair<int, int> kNext[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    std::set<std::pair<int, int>> taken; // the cells of the blocks that are one
    for (const auto& [from, v0] : grid) {
        if (!done.insert(from).second) continue;
        std::vector<std::pair<int, int>> in{from};
        int green_ = 0, other = 0;
        bool edge = false;
        for (std::size_t i = 0; i < in.size(); ++i) {
            const auto c = in[i];
            const auto v = grid.find(c)->second;
            green_ += (v & 2) != 0, other += (v & 4) != 0;
            for (const auto& [dx, dy] : kNext) {
                const std::pair<int, int> n{c.first + dx, c.second + dy};
                if (grid.count(n)) {
                    if (done.insert(n).second) in.push_back(n);
                } else if (TileKey k; fr.tile_of({n.first * kStep, n.second * kStep}, k.first, k.second), !tile_order.count(k)) edge = true;
            }
        }
        const auto n = static_cast<int>(in.size());
        const double size = n * kStep * kStep;
        // (with the houses' outlines whole, what has none is empty)
        if (edge || size < 600 || size > 30000 || green_ * 100 < n * (prints_ok ? 45 : 55) || other * 100 > n * 4 || !make(in, 18)) continue;
        taken.insert(in.begin(), in.end());
        ++found;
    }
    if (job.cancelled()) return;
    { // the green part of a block: its own street along a third of it, houses around, trees on it
        std::set<std::pair<int, int>> open;
        const auto at = [&](int x, int y) {
            const auto it = grid.find({x, y});
            return it == grid.end() ? 0 : static_cast<int>(it->second);
        };
        for (const auto& [c, v] : grid) {
            if (!(v & 2) || (v & 4) || taken.count(c)) continue;
            int free = 0, green_ = 0;
            for (int y = -2; y <= 2; ++y)
                for (int x = -2; x <= 2; ++x)
                    if (const int q = at(c.first + x, c.second + y); q && !(q & 4)) ++free, green_ += (q & 2) != 0;
            if (green_ * 100 >= (std::max)(free, 9) * 62) open.insert(open.end(), c);
        }
        done.clear();
        for (const auto& from : open) {
            if (!done.insert(from).second) continue;
            std::vector<std::pair<int, int>> in{from};
            int leaves = 0, rim = 0, street = 0;
            for (std::size_t i = 0; i < in.size(); ++i) {
                const auto c = in[i];
                leaves += (at(c.first, c.second) & 8) != 0;
                for (const auto& [dx, dy] : kNext) {
                    const std::pair<int, int> n{c.first + dx, c.second + dy};
                    if (open.count(n)) {
                        if (done.insert(n).second) in.push_back(n);
                        continue;
                    }
                    ++rim;
                    if (TileKey k; !grid.count(n)) fr.tile_of({n.first * kStep, n.second * kStep}, k.first, k.second), street += tile_order.count(k) > 0;
                }
            }
            const auto n = static_cast<int>(in.size());
            const double size = n * kStep * kStep;
            if (size < 1200 || size > 25000 || street * 100 < rim * 30 || leaves * 100 < n * 10 || leaves * 100 > n * 92) continue;
            V2d mid{};
            for (const auto& c : in) mid = mid + V2d{c.first * kStep, c.second * kStep} * (1.0 / n);
            int houses = 0;
            for (int y = -4; y <= 4; ++y)
                for (int x = -4; x <= 4; ++x) houses += area_at(mid + V2d{x * 20.0, y * 20.0}, 1u) >= 0;
            if (houses < 9) continue; // (a field, a wood)
            parts += make(in, 26);
        }
    }
    grid.clear();
    const auto add_walk = [&](V2d a, V2d b) {
        const V2d d = norm(b - a);
        for (double s = 0; s < len(b - a); s += 2) {
            walk_grid[cell(a + d * s, 10)].push_back(static_cast<int>(walks.size()));
            walks.push_back({a + d * s, d, static_cast<int>(walks.size())});
        }
        ++lines;
    };
    const auto mapped = walks.size();
    for (const auto& a : areas) {
        if (a.use != Use::park && a.use != Use::plaza) continue;
        const double size = area_size(a.p);
        const Turned b = box_of(a.p);
        if (size < 900 || size > 40000 || b.w < 24 || size < b.l * b.w * 0.6) continue;
        TileKey k;
        fr.tile_of(b.c, k.first, k.second);
        if (!tile_order.count(k)) continue;
        std::size_t has = 0;
        for (std::size_t i = 0; i < mapped; ++i) has += in_area(a, walks[i].p);
        if (static_cast<double>(has) * 2 > b.w * 0.5) continue; // (its paths are on the map)
        const V2d l = b.d * (b.l * 0.5), r = right_of(b.d) * (b.w * 0.5);
        const std::pair<V2d, V2d> across[] = {{b.c - l - r, b.c + l + r}, {b.c - l + r, b.c + l - r}, {b.c - l, b.c + l}, {b.c - r, b.c + r}};
        int laid = 0, hidden = 0;
        for (const auto& [p, q] : across) {
            const V2d d = norm(q - p), side = right_of(d);
            int path = 0, grass = 0, all = 0;
            for (double s = 3; s < len(q - p) - 3; s += 2) {
                const V2d at = p + d * s;
                if (!in_area(a, at) || !has_aerial(at)) continue;
                ++all;
                int is = 0; // (the photo lies up to 3 m off the map)
                for (const double x : {-3.0, -1.5, 0.0, 1.5, 3.0}) {
                    const int g = grows(at + side * x);
                    is |= g >= Greenery::crown ? 4 : g == Greenery::lawn ? 1 : light_of(clear_color(at + side * x, 1)) < 38 ? 4 : 2; // (4: under a tree, in the shade)
                }
                if (is & 2) ++path;
                else if (!(is & 4)) ++grass;
            }
            if (all < 6) continue;
            const bool known = (path + grass) * 100 >= all * 35;
            hidden += !known;
            if (!known || path * 100 < (path + grass) * 72) continue;
            add_walk(p + d * 1.5, q - d * 1.5), ++laid;
        }
        // (all of it under its trees: the two diagonals every square has)
        if (!laid && hidden >= 3 && size > 2500) add_walk(across[0].first, across[0].second), add_walk(across[1].first, across[1].second);
    }
    log::info("routegen: " + std::to_string(found + parts) + " squares on the photo that nobody has mapped (" + std::to_string(parts) + " a part of their block), " +
              std::to_string(lines) + " paths seen across squares");
    colour_paths();
}

// Benches, lamps, bins, fountains, playgrounds, goals, tombs.
void Gen::add_places(map::MapTileData& t) {
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), k = fr.scale(t.grid_y);
    const auto inside = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    std::error_code ec;
    const auto have = [&](fs::path p) { return fs::exists(p, ec) ? p : fs::path{}; };
    const auto so = opt.omsi_root / "Sceneryobjects";
    const auto usual = [&](ObjectKind k, const fs::path& p) { // (the list's first, if it has any)
        double turn = 0;
        const auto own = listed(k, 0, turn);
        return own.empty() ? have(p) : own;
    };
    const auto bin_or_ours = [&](fs::path p) { return p.empty() && opt.bins ? own_bin("cesto_vereda") : p; };
    const auto bench = usual(ObjectKind::bench, so / "Streetobjects_MC" / "parkbench_1.sco"), bin = bin_or_ours(usual(ObjectKind::bin, so / "Streetobjects_BA" / "Muelleimer.sco")),
               lamp_park = opt.lamps ? place_lamp(false) : fs::path{}, lamp_plaza = opt.lamps ? place_lamp(true) : fs::path{}, fountain = have(so / "Streetobjects_MC" / "fountain_1.sco"),
               goal = have(so / "Streetobjects_BA" / "Fusballtor.sco"), column = have(so / "Streetobjects_BA" / "litfass.sco"),
               games = have(sco_dir / "juegos.sco"), monument = have(sco_dir / "monumento.sco"), flag = have(sco_dir / "mastil.sco");
    std::vector<std::pair<V2d, double>> taken = foot_taken(t);
    int n_put = 0;
    // on the ground, off the streets, the buildings and what is there already
    const auto stand = [&](const fs::path& sco, V2d p, double heading, double room, double gap = 0.5) {
        if (sco.empty() || !inside(p) || n_put >= 220 || road_gap(p) < gap + room * 0.5 || area_at(p, 0x3) >= 0 || shore_gap(p, 3.4) < 3.4) return false;
        for (const auto& [q, r] : taken)
            if (len(q - p) < r + room) return false;
        taken.push_back({p, room});
        put(t, sco, p, 0, heading);
        ++n_put;
        return true;
    };
    // where OpenStreetMap has them
    struct Seen {
        V2d p;
        int what; // 0 bench, 1 bin, 2 fountain, 3 monument
    };
    std::vector<Seen> seen;
    const auto statue = [](const Tags& g) {
        const std::string& k = tag(g, "artwork_type");
        return tag(g, "tourism") == "artwork" && (k == "statue" || k == "sculpture" || k == "bust" || k == "installation");
    };
    const auto note = [&](V2d p, int what, const Tags& tags) {
        if (p.x < org.x - 300 || p.y < org.y - 300 || p.x > org.x + span + 300 || p.y > org.y + span + 300) return;
        seen.push_back({p, what});
        if (!inside(p) || !near_street(p, 120)) return;
        const Walk* w = walk_near(p, 8);
        double h = w ? heading_of(w->d) : 0;
        if (const auto& dir = tag(tags, "direction"); what == 0 && !dir.empty() && dir[0] >= '0' && dir[0] <= '9') h = std::atof(dir.c_str()) + 90;
        if (what == 0) stand(bench, p, h, 0.5, 0.0);
        else if (what == 1) stand(bin, p, h, 0.3, 0.0);
        else if (what == 2) stand(fountain, p, h, 2.6);
        else stand(monument, p, h, 1.6);
    };
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty()) continue;
        const std::string &am = tag(n.tags, "amenity"), &hi = tag(n.tags, "historic");
        const int what = am == "bench" ? 0 : am == "waste_basket" ? 1 : am == "fountain" ? 2 : hi == "monument" || hi == "memorial" || statue(n.tags) ? 3 : -1;
        if (what < 0) continue;
        const V2d p = fr.to_plane(n.lat, n.lon);
        // (a memorial is a plaque on a wall more often than not)
        if (what == 3 && hi == "memorial" && tag(n.tags, "memorial") != "statue" && tag(n.tags, "memorial") != "obelisk" && tag(n.tags, "memorial") != "bust" && area_at(p, 1u << 2) < 0) continue;
        note(p, what, n.tags);
    }
    for (const auto& [id, w] : osm.ways) { // (a fountain or a monument drawn with its outline)
        const std::string &am = tag(w.tags, "amenity"), &hi = tag(w.tags, "historic");
        const int what = am == "fountain" ? 2 : hi == "monument" || (hi == "memorial" && tag(w.tags, "building").empty()) || statue(w.tags) ? 3 : -1;
        if (what < 0) continue;
        V2d c{};
        double m = 0;
        for (const auto q : w.nodes)
            if (const auto it = osm.nodes.find(q); it != osm.nodes.end()) c = c + fr.to_plane(it->second.lat, it->second.lon), m += 1;
        if (m > 0) note(c * (1 / m), what, w.tags);
    }
    std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.p.x != b.p.x ? a.p.x < b.p.x : a.p.y < b.p.y; });
    std::map<std::pair<int, int>, o3d::WritableMesh> graves; // 64 m cells
    std::map<std::pair<int, int>, double> level;
    int tombs = 0;
    const auto cell_of = [&](V2d p) { return std::pair<int, int>{static_cast<int>((p.x - org.x) / 64.0), static_cast<int>((p.y - org.y) / 64.0)}; };
    const auto mid = [&](std::pair<int, int> c) { return V2d{org.x + (c.first + 0.5) * 64.0, org.y + (c.second + 0.5) * 64.0}; };
    const auto mesh_at = [&](V2d p, V2d& c, double& z0) -> o3d::WritableMesh& {
        const auto q = cell_of(p);
        c = mid(q);
        const auto it = level.find(q);
        z0 = it == level.end() ? level[q] = terrain(c) : it->second;
        auto& m = graves[q];
        if (m.materials.empty()) place_materials(m);
        return m;
    };
    for (const auto& a : areas) {
        if (a.use == Use::none || a.use == Use::parking || a.hi.x < org.x || a.hi.y < org.y || a.lo.x > org.x + span || a.lo.y > org.y + span) continue;
        const double size = area_size(a.p), reach = size > 4000 ? 120 : 80;
        if (size < 60) continue;
        const Turned b = box_of(a.p);
        const unsigned h = hash_of(a.id);
        const auto free_at = [&](V2d p, double r) { // the area's own ground all round
            for (const V2d o : {V2d{0, 0}, V2d{r, 0}, V2d{-r, 0}, V2d{0, r}, V2d{0, -r}})
                if (!in_area(a, p + o) || area_at(p + o, 0x3) >= 0) return false;
            return true;
        };
        const auto other_use = [&](V2d p) { // a playground or a pitch inside a park
            const auto it = area_grid.find(cell(p, 100));
            if (it == area_grid.end()) return false;
            return std::any_of(it->second.begin(), it->second.end(), [&](int i) {
                const auto& o = areas[static_cast<std::size_t>(i)];
                return &o != &a && (o.use == Use::playground || o.use == Use::pitch) && in_area(o, p);
            });
        };
        if (a.use == Use::park || a.use == Use::plaza) {
            int benches = 0, marks = 0;
            for (const auto& s : seen)
                if ((s.what == 0 || s.what >= 2) && in_area(a, s.p)) ++(s.what ? marks : benches);
            // something to look at in the middle of a big one
            V2d c = b.c;
            // (only where the photo has a paved round there; without a photo, as squares usually are)
            int paved = 0, spots = 0;
            if (has_aerial(c))
                for (double y = -5; y <= 5; y += 1)
                    for (double x = -5; x <= 5; x += 1) {
                        ++spots, paved += grows(c + V2d{x, y}) == Greenery::other && light_of(clear_color(c + V2d{x, y}, 0)) > 55;
                    }
            if (size > 1800 && size < 60000 && marks == 0 && (spots ? paved * 100 > spots * 55 : size > 3500) && free_at(c, 5) && !other_use(c) && near_street(c, reach)) {
                if (const Walk* w = walk_near(c, 2.5)) c = c + right_of(w->d) * 3.5; // (not on the path itself)
                const auto& sco = (h & 1) && !fountain.empty() ? fountain : monument;
                if (free_at(c, 3) && stand(sco, c, heading_of(b.d), 2.8) && benches < 3 && !bench.empty())
                    for (int i = 0; i < 4; ++i) {
                        const V2d d = dir_of_heading(heading_of(b.d) + 45 + i * 90);
                        if (free_at(c + d * 6.5, 0.6)) stand(bench, c + d * 6.5, heading_of(d) + 90, 1.0);
                    }
            }
            if (size > 6000 && (h >> 4) % 3 == 0 && !column.empty())
                if (const V2d q = b.c + b.d * (b.l * 0.3); free_at(q, 2) && !other_use(q) && near_street(q, reach) && !walk_near(q, 2.5)) stand(column, q, 0, 1.2);
        }
        if (a.use == Use::park || a.use == Use::plaza || a.use == Use::cemetery) {
            const bool own = std::any_of(seen.begin(), seen.end(), [&](const Seen& s) { return s.what == 0 && in_area(a, s.p); });
            const auto c0 = cell({(std::max)(a.lo.x, org.x), (std::max)(a.lo.y, org.y)}, 10),
                       c1 = cell({(std::min)(a.hi.x, org.x + span), (std::min)(a.hi.y, org.y + span)}, 10);
            for (int x = c0.first; x <= c1.first; ++x)
                for (int y = c0.second; y <= c1.second; ++y) {
                    const auto it = walk_grid.find({x, y});
                    if (it == walk_grid.end()) continue;
                    for (const int i : it->second) {
                        const Walk& w = walks[static_cast<std::size_t>(i)];
                        const int n = w.n % 28; // (2 m each: a bench and a lamp every 28 m, on alternate sides)
                        if ((n != 3 && n != 7 && n != 17 && n != 21) || !in_area(a, w.p) || !near_street(w.p, reach)) continue;
                        const bool light = n == 7 || n == 21;
                        const V2d r = right_of(w.d) * (n < 14 ? 1.0 : -1.0);
                        const V2d q = w.p + r * (light ? -1.7 : 1.9);
                        if (!in_area(a, q) || other_use(q)) continue;
                        if (light) {
                            if (opt.lamps) stand(a.use == Use::plaza ? lamp_plaza : lamp_park, q, 0, 0.5);
                        } else if (!own && a.use != Use::cemetery) {
                            if (stand(bench, q, heading_of(w.d), 1.0) && n == 17) stand(bin, q + w.d * 1.7, heading_of(r) + 180, 0.3);
                        }
                    }
                }
        }
        // a square with no paths mapped: its benches and lamps along its edge, looking in
        if ((a.use == Use::park || a.use == Use::plaza) && size > 500 && size < 40000 && b.w > 14) {
            bool paths = false;
            for (const V2d q : {b.c, b.c + b.d * (b.l / 4), b.c - b.d * (b.l / 4)}) paths |= walk_near(q, 30) != nullptr;
            if (!paths) {
                int m = 0;
                double left = 6;
                for (std::size_t i = 0, n = a.p.size(); i < n; ++i) {
                    const V2d p0 = a.p[i], p1 = a.p[(i + 1) % n];
                    const double l = len(p1 - p0);
                    if (l < 0.5) continue;
                    const V2d d = (p1 - p0) * (1 / l);
                    double s = left;
                    for (; s < l; s += 11, ++m) {
                        V2d r = right_of(d);
                        if (!in_area(a, p0 + d * s + r * 3.5)) r = r * -1.0;
                        const V2d q = p0 + d * s + r * 3.5;
                        if (!in_area(a, q) || other_use(q) || !near_street(q, reach)) continue;
                        if (m % 3 == 2) {
                            if (opt.lamps) stand(a.use == Use::plaza ? lamp_plaza : lamp_park, q, 0, 0.5);
                        } else if (stand(bench, q, heading_of(d), 1.0) && m % 6 == 0) stand(bin, q + d * 1.7, heading_of(r) + 180, 0.3);
                    }
                    left = s - l;
                }
            }
        }
        if (a.use == Use::playground && near_street(b.c, reach)) {
            V2d c = b.c;
            if (!in_area(a, c)) continue;
            if (b.l > 12 && b.w > 8 && free_at(c, 4)) {
                if (stand(games, c, heading_of(b.d), 4.6))
                    for (const int s : {-1, 1})
                        if (const V2d q = c + b.d * (s * 7.0); in_area(a, q)) stand(bench, q, heading_of(b.d), 1.0);
            }
        }
        if (a.use == Use::pitch && b.l > 32 && b.l < 130 && b.w > 17 && size > b.l * b.w * 0.75) {
            const auto& sp = tag(*a.tags, "sport");
            if ((sp.empty() || sp.find("soccer") != std::string::npos || sp.find("futsal") != std::string::npos || sp.find("multi") != std::string::npos) &&
                near_street(b.c, reach))
                for (const int s : {-1, 1}) { // (its net is on the +y side)
                    const V2d q = b.c + b.d * (s * (b.l / 2 - 2.8));
                    if (in_area(a, q)) stand(goal, q, heading_of(b.d * static_cast<double>(s)), 1.5);
                }
        }
        if (a.use == Use::school && !flag.empty()) {
            // a yard: open ground among its buildings
            V2d best{};
            double least = 1e9;
            bool built = false;
            const double step = (std::max)(4.0, b.l / 24);
            for (double y = a.lo.y + step / 2; y < a.hi.y; y += step)
                for (double x = a.lo.x + step / 2; x < a.hi.x; x += step) {
                    const V2d p{x, y};
                    if (!in_area(a, p)) continue;
                    built |= area_at(p, 1u) >= 0;
                    if (const double g = road_gap(p); g > 5 && g < least && g < 60 && free_at(p, 4)) least = g, best = p;
                }
            if (built && least < 60 && stand(flag, best, 0, 1.0))
                for (const int s : {-1, 1})
                    if (free_at(best + b.d * (s * 3.0), 1)) stand(bench, best + b.d * (s * 3.0), heading_of(b.d) + 90, 1.0);
        }
        if (a.use == Use::cemetery) {
            // its wall, open where a way goes in
            const auto n = a.p.size();
            for (std::size_t i = 0; i < n; ++i) {
                const V2d p0 = a.p[i], p1 = a.p[(i + 1) % n];
                const double l = len(p1 - p0);
                if (l < 0.5) continue;
                const V2d d = (p1 - p0) * (1 / l);
                const int m = (std::max)(1, static_cast<int>(std::ceil(l / 4)));
                for (int j = 0; j < m; ++j) {
                    const V2d q = p0 + d * (l * (j + 0.5) / m);
                    if (!inside(q) || road_gap(q) < 0.3 || !near_street(q, 120) || walk_near(q, 3.2) || area_at(q, 1u) >= 0) continue;
                    V2d c;
                    double z0 = 0;
                    auto& mesh = mesh_at(q, c, z0);
                    const double z = terrain(q) - z0;
                    add_block(mesh, (q - c) * k, d, l / m * 0.5 + 0.02, 0.13, z - 0.8, z + 2.3, 7);
                    add_block(mesh, (q - c) * k, d, l / m * 0.5 + 0.02, 0.19, z + 2.3, z + 2.4, 0);
                }
            }
            // rows of tombs along its longest side, a lane every eighth row and every 30 m
            const V2d r = right_of(b.d);
            for (int i = 0; i * 4.6 < b.w; ++i) {
                if (i % 8 == 7) continue;
                for (int j = 0; j * 2.3 < b.l && tombs < 900; ++j) {
                    if (j % 13 == 12) continue;
                    const V2d p = b.c + r * (i * 4.6 - b.w / 2 + 2.6) + b.d * (j * 2.3 - b.l / 2 + 2);
                    if (!inside(p) || !in_area(a, p) || !in_area(a, p + r * 2.0) || !in_area(a, p - r * 2.0)) continue;
                    const unsigned q = hash_of(a.id * 131 + i, j);
                    if (q % 9 == 0 || road_gap(p) < 2 || area_at(p, 0x3) >= 0 || !near_street(p, 120) || walk_near(p, 2.6)) continue;
                    const std::array<V2d, 4> round{r * 1.8, r * -1.8, b.d * 1.3, b.d * -1.3}; // (its stone is 2 m long: none goes into a wall)
                    if (std::any_of(round.begin(), round.end(), [&](V2d o) { return area_at(p + o, 0x3) >= 0; })) continue;
                    if (std::any_of(taken.begin(), taken.end(), [&](const auto& v) { return len(v.first - p) < v.second + 1.4; })) continue;
                    V2d c;
                    double z0 = 0;
                    auto& mesh = mesh_at(p, c, z0);
                    const double z = terrain(p) - z0;
                    const V2d at = (p - c) * k;
                    const int stone = static_cast<int>((q >> 6) % 3); // light, dark, white
                    const int band = stone == 2 ? 7 : stone;
                    if ((q >> 9) % 14 == 0) { // a vault
                        add_block(mesh, at, r, 1.35, 1.0, z - 0.5, z + 2.7, band);
                        add_block(mesh, at, r, 1.5, 1.12, z + 2.7, z + 2.9, 0);
                    } else {
                        const double up = 0.7 + 0.05 * ((q >> 13) % 12);
                        add_block(mesh, at, r, 1.0, 0.45, z - 0.4, z + 0.28, band);
                        add_block(mesh, at + r * 1.05, r, 0.09, 0.42, z - 0.3, z + up, band);
                    }
                    ++tombs;
                }
            }
        }
    }
    for (auto& [q, m] : graves) {
        const std::string stem = "tumbas_" + std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y) + "_" + std::to_string(q.first) + "_" + std::to_string(q.second);
        if (m.triangles.empty() || !write_house_sco(sco_dir, stem, std::move(m), true)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), mid(q), level[q], 0, {}, 0, true);
    }
    if (n_put || tombs) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(n_put) + " plaza things, " + std::to_string(tombs) + " tombs");
}

// The mapped trees first, then the crowns the photo shows: beside a street on its sidewalk, by the kerb (the photo may
// lie a few metres off the map), in the parks and the inner yards where they are. Where the leaves' heights are known
// (route_map_gen_forest.inc.cpp) the crowns are theirs, each as high as it is, the nearest to a street first.
static const Tags kNoLeaf;

void Gen::add_green(map::MapTileData& t) {
    add_places(t);
    const auto outdoors = add_outdoors(t);
    if (trees.empty()) return;
    constexpr std::size_t kMost = 900;
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), k = fr.scale(t.grid_y);
    const auto inside = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    // what trees keep off: lamps, signs, stops, benches (not the cars nor the houses, whose place is their cell's middle)
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, double>>> full;
    const auto block = [&](V2d p, double r) { full[cell(p, 8)].push_back({p, r}); };
    for (const auto& o : t.objects) {
        const auto name = path_utf8(o.sco_path.filename());
        if (name.rfind("casas_", 0) == 0 || name.rfind("pasos_", 0) == 0 || name.rfind("bordes_", 0) == 0 || name.rfind("tumbas_", 0) == 0 || name.rfind("afuera_", 0) == 0 || name.rfind("via_", 0) == 0 || name.rfind("car_park", 0) == 0 || name.rfind("cruce_", 0) == 0 || name.rfind("placas_", 0) == 0) continue;
        block(fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y), name.rfind("juegos", 0) == 0 ? 5.5 : name.rfind("fountain", 0) == 0 ? 3.5 : name.rfind("refugio_parada_", 0) == 0 ? 3.2 : 1.3);
    }
    for (const auto& s : stops)
        if (inside(s.p)) block(s.p, 4.5);
    for (const auto& [p, r] : outdoors) block(p, r + 0.4);
    for (const auto& [p, r] : foot_taken(t)) block(p, r + 0.6);
    for (const V2d p : plate_feet({t.grid_x, t.grid_y})) block(p, 1.3);
    for (const V2d p : pole_feet({t.grid_x, t.grid_y})) block(p, 1.2);
    if (const auto it = deck_keep.find({t.grid_x, t.grid_y}); it != deck_keep.end())
        for (const auto& [p, r] : it->second) block(p, r);
    const auto clear = [&](V2d p, double r) {
        const auto c = cell(p, 8);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = full.find({c.first + a, c.second + b}); it != full.end())
                    for (const auto& [q, w] : it->second)
                        if (len(q - p) < (std::max)(w, r)) return false;
        return true;
    };
    const auto tables = shop_feet({t.grid_x, t.grid_y}); // (no trunk through a shop's table)
    const auto leaf = leaves_on({t.grid_x, t.grid_y});
    const auto leaf_at = [&](V2d p) { // m, -1: not known
        const auto c = [](double v) { return static_cast<std::size_t>((std::clamp)(static_cast<int>(v * 512), 0, 511)); };
        return leaf.empty() ? -1.f : leaf[c((p.y - org.y) / span) * 512 + c((p.x - org.x) / span)];
    };
    const auto tall = [&](V2d p) { // the highest leaves within 2.5 m
        float h = leaf_at(p);
        for (int i = 0; i < 12 && !leaf.empty(); ++i) h = (std::max)(h, leaf_at(p + V2d{std::cos(i * kPi / 4), std::sin(i * kPi / 4)} * ((i < 8 ? 2.5 : 1.25) / k)));
        return static_cast<double>(h);
    };
    const auto bald = [&](V2d p) { const double h = tall(p); return h >= 0 && h < 2; }; // (nothing grows there, whatever the photo looks like)
    const int cells = (std::max)(1, static_cast<int>(std::lround(span * k / (2 * kForestParts) / 7.2))) * 2 * kForestParts;
    const bool woods = opt.decor > 0;
    const std::vector<float> wood = woods ? wood_on({t.grid_x, t.grid_y}, leaf, cells) : std::vector<float>();
    const auto in_wood = [&](const std::vector<float>& w, V2d p) {
        const auto c = [&](double v) { return static_cast<std::size_t>((std::clamp)(static_cast<int>(v / span * cells), 0, cells - 1)); };
        return !w.empty() && w[c(p.y - org.y) * static_cast<std::size_t>(cells) + c(p.x - org.x)] > 0;
    };
    double lat = 0, lon = 0;
    fr.to_latlon(org + V2d{span / 2, span / 2}, lat, lon);
    std::size_t n = 0;
    // known: how high it is, where that is measured
    const auto plant = [&](V2d p, double r, unsigned seed, double apart, double known = 0) {
        if (n >= kMost || !clear(p, apart) || on_crossing(p) || plat_gap(p) < 1.0) return false; // (nor on a railway platform)
        if (std::any_of(tables.begin(), tables.end(), [&](const auto& v) { return len(v.first - p) < v.second + 0.3; })) return false;
        double high = (std::clamp)(3.4 + r * 1.55 + 0.1 * (seed % 14), 4.5, 15.0);
        const int wood_ = area_at(p, 1u << 4);
        if (known <= 0) known = tall(p);
        if (known >= 2.5) high = (std::clamp)(known * (0.95 + 0.01 * (seed % 11)), 3.0, 32.0);
        else if (opt.decor > 0 && high > 7 && (seed >> 7) % (opt.decor > 1 ? 4 : 8) == 0 && road_gap(p) > 7 && (wood_ >= 0 || area_at(p, 1u << 2) >= 0)) high *= 1.55; // (the old ones of a park, a wood)
        const double most = tree_most(p, r);
        if (most < 3) return false; // (a deck lies over it)
        const bool held = high > most;
        high = (std::min)(high, most);
        const std::string& type = wood_ >= 0 ? tag(*areas[static_cast<std::size_t>(wood_)].tags, "leaf_type") : tag(kNoLeaf, "leaf_type");
        const int firs_here = type.empty() ? firs_of_100(lat, lon, terrain(p)) : 0; // (among the houses people plant other trees than grow there)
        const bool pine = type == "needleleaved" || (type == "mixed" && (seed >> 5) % 2) || static_cast<int>((seed >> 5) % 100) < (wood_ >= 0 || in_wood(wood, p) ? firs_here : firs_here * 35 / 100);
        put_tree(t, p, high, seed, pine);
        // as wide as the crown on the photo
        auto& o = t.objects.back();
        const double ratio = (std::clamp)(2.2 * r / high, known >= 2.5 || held ? 0.45 : 0.75, 1.3);
        char b[32];
        std::snprintf(b, sizeof(b), "%.3f", ratio);
        if (o.strings.size() > 2) o.strings[2] = b;
        o.tree_aspect = static_cast<float>(ratio);
        block(p, (std::max)(3.0, r * 0.9));
        ++n;
        return true;
    };
    const auto grown = grown_on({t.grid_x, t.grid_y});
    std::vector<Crown> crowns;
    if (grown) {
        crowns = grown->crowns;
        for (auto& c : crowns) c.x = org.x + c.x / k, c.y = org.y + c.y / k; // (a square photo of the tile's square on the plane)
    }
    if (!leaf.empty()) { // the measured ones; the photo's where those have none: by a kerb (narrow ones, planted since), or lower than 3 m
        auto high = crowns_of_heights(leaf, 512, span * k);
        for (auto& c : high) c.x = org.x + c.x / k, c.y = org.y + c.y / k;
        std::map<std::pair<int, int>, std::vector<V2d>> by;
        for (const auto& c : high) by[cell({c.x, c.y}, 4)].push_back({c.x, c.y});
        for (const auto& c : crowns) {
            const V2d p{c.x, c.y};
            const auto q = cell(p, 4);
            bool near_ = false;
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = by.find({q.first + a, q.second + b}); it != by.end()) near_ = near_ || std::any_of(it->second.begin(), it->second.end(), [&](V2d o) { return len(o - p) < 4; });
            if (const double side = near_ ? 1e9 : beside(p).side; !near_ && (!bald(p) || (side > -3 && side < 4.5))) high.push_back(c);
        }
        crowns = std::move(high);
    }
    std::vector<char> used(crowns.size(), 0);
    const auto crown_near = [&](V2d p, double within) -> int {
        int best = -1;
        for (std::size_t i = 0; i < crowns.size(); ++i)
            if (const double d = len(V2d{crowns[i].x, crowns[i].y} - p); !used[i] && d < within) within = d, best = static_cast<int>(i);
        return best;
    };
    // a tree somebody mapped: there it is, as big as the photo has it
    const auto mapped = [&](V2d p, std::int64_t id) {
        if (!inside(p) || !near_street(p, 80) || area_at(p, 0x3) >= 0) return;
        if (const Beside b = beside(p); b.side < 0.4) return; // (never on the asphalt)
        const unsigned h = hash_of(id);
        const int c = crown_near(p, 3.5);
        if (!leaf.empty() && street_within(p, 31) > 30) { // (farther off: its turn comes with the others')
            if (c < 0) crowns.push_back({p.x, p.y, 2.4 + 0.1 * (h % 18)}), used.push_back(0);
            auto& o = c >= 0 ? crowns[static_cast<std::size_t>(c)] : crowns.back();
            o.x = p.x, o.y = p.y;
            if (o.high <= 0) o.high = (std::max)(tall(p), 3.4 + o.r * 1.55); // (mapped: it is there, lower on the measured day or not)
            return;
        }
        if (plant(p, c >= 0 ? crowns[static_cast<std::size_t>(c)].r : 2.4 + 0.1 * (h % 18), h, 2.0) && c >= 0) used[static_cast<std::size_t>(c)] = 1;
    };
    std::vector<std::pair<std::int64_t, V2d>> known;
    for (const auto& [id, o] : osm.nodes)
        if (!o.tags.empty() && tag(o.tags, "natural") == "tree") known.push_back({id, fr.to_plane(o.lat, o.lon)});
    for (const auto& [id, w] : osm.ways) {
        if (tag(w.tags, "natural") != "tree_row") continue;
        double left = 1;
        int m = 0;
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            const auto a = osm.nodes.find(w.nodes[i]), b = osm.nodes.find(w.nodes[i + 1]);
            if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
            const V2d p = fr.to_plane(a->second.lat, a->second.lon), q = fr.to_plane(b->second.lat, b->second.lon);
            const double l = len(q - p);
            double s = left;
            for (; s < l; s += 8) known.push_back({id * 512 + m++, p + (q - p) * (s / l)});
            left = s - l;
        }
    }
    std::sort(known.begin(), known.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [id, p] : known) mapped(p, id);
    // beside the streets
    for (std::size_t i = 0; i < crowns.size(); ++i) {
        if (used[i]) continue;
        const V2d p{crowns[i].x, crowns[i].y};
        const double r = crowns[i].r;
        const auto c = cell(p);
        const Rs* at = nullptr;
        double best = 1e9;
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int j : it->second)
                        if (const auto& q = rs[static_cast<std::size_t>(j)]; q.lv == 0)
                            if (const double g = len(p - q.p) - q.road; g < best) best = g, at = &q;
        if (!at || best > 4.5) continue; // (farther from the kerb: another one's, behind the sidewalk; the photo itself is up to 3 m off)
        const V2d d = at->d, right = right_of(d);
        const double lat = dot(p - at->p, right), side = lat < 0 ? -1 : 1, walk = lat < 0 ? at->wl : at->wr;
        if (crowns[i].high > 0 && walk >= 1.4 && best > walk + 1.5) continue; // (measured, not off as a photo is: it stands in the garden behind)
        // (no sidewalk, a motorway: where it is, if that is off the asphalt; not over a crossing)
        if (at->edge < 0 || net.edges[static_cast<std::size_t>(at->edge)].cls.rank >= 3 || walk < 1.4) {
            used[i] = best < (at->edge < 0 ? 3.0 : 1.2);
            continue;
        }
        used[i] = 1;
        if (std::fabs(lat) < at->road - r - 3.0) continue; // (in the middle of the asphalt)
        const V2d foot = at->p + d * dot(p - at->p, d) + right * (side * (at->road + 0.75));
        const unsigned h = hash_of(static_cast<std::int64_t>(foot.x * 4), static_cast<std::int64_t>(foot.y * 4));
        for (const double along : {0.0, 1.6, -1.6}) { // (beside the lamp that is there)
            const V2d q = foot + d * along;
            if (!inside(q)) continue;
            const Beside b = beside(q);
            if (b.edge < 0 || b.side < 0.45 || !b.walk) continue; // (a corner, a street that bends)
            if (road_gap(q, at->edge) < 0.5) continue;
            if (plant(q, (std::min)({r, walk + 1.6, 5.0}), h, 4.2, crowns[i].high)) break; // (no farther into the houses than leaves go)
        }
    }
    // A row with a gap: where the photo has leaves over the kerb between two trees, one stands there that ran together
    // with its neighbours on the photo.
    {
        const auto leafy = [&](V2d p) { return grows(p) == Greenery::crown; };
        for (std::size_t i = 0; i + 1 < rs.size(); ++i) {
            const Rs& q = rs[i];
            if (q.edge < 0 || q.lv != 0 || i % 2 || !inside(q.p) || net.edges[static_cast<std::size_t>(q.edge)].cls.rank >= 3) continue;
            for (const int s : {-1, 1}) {
                if ((s < 0 ? q.wl : q.wr) < 1.4) continue;
                const V2d kerb = right_of(q.d) * static_cast<double>(s), foot = q.p + kerb * (q.road + 0.75);
                if (!inside(foot) || !leafy(foot) || !leafy(foot - kerb * 1.8) || !leafy(foot + kerb * 0.8)) continue; // (as far out over the street)
                const Beside b = beside(foot);
                if (b.edge < 0 || b.side < 0.45 || !b.walk || road_gap(foot, q.edge) < 0.5) continue;
                plant(foot, 3.0, hash_of(static_cast<std::int64_t>(foot.x * 4), static_cast<std::int64_t>(foot.y * 4)), 6.5);
            }
        }
    }
    const std::size_t street = n;
    // Parks, woods, and the bigger ones of the yards: the nearest to the streets first, the widest first among those. The
    // farther off, the fewer: only the wide ones, and none in the middle of others, where nobody sees it.
    std::size_t yards = 0, far_off = 0;
    const auto in_lot = [&](V2d p) {
        const auto it = lots.find({t.grid_x, t.grid_y});
        return it != lots.end() && std::any_of(it->second.begin(), it->second.end(), [&](const Lot& l) { return len(l.c - p) < 60 && in_ring(l.h.poly, p); });
    };
    struct Rest {
        std::size_t i;
        int band; // how far from a street: up to 40 m, 120, 240
        double d;
        bool park;
    };
    std::vector<Rest> rest;
    std::vector<float> away; // from the streets and the lines' tracks, by 12 m
    if (woods && std::any_of(wood.begin(), wood.end(), [](float h) { return h > 0; })) {
        const int half = cells / 2;
        away.resize(static_cast<std::size_t>(half) * static_cast<std::size_t>(half));
        for (int y = 0; y < half; ++y)
            for (int x = 0; x < half; ++x) away[static_cast<std::size_t>(y * half + x)] = static_cast<float>(way_within(org + V2d{(x + 0.5) * span / half, (y + 0.5) * span / half}, 240));
    }
    constexpr double kWoodFrom = 45, kSingleTo = 60; // m: where the closed woods begin, where the trees one by one end
    std::vector<float> closed = away.empty() ? std::vector<float>() : wood;
    keep_far(closed, cells, away, kWoodFrom);
    std::vector<Crown> alone; // neither in those nor among the tile's own objects
    double reach = kSingleTo; // as far as there was room for them
    for (std::size_t i = 0; i < crowns.size(); ++i) {
        if (used[i]) continue;
        const V2d p{crowns[i].x, crowns[i].y};
        if (area_at(p, 0x3) >= 0) continue;
        const int ai = area_at(p, (1u << 2) | (1u << 4));
        if (crowns[i].bare && ai < 0) continue;
        const double high = crowns[i].high, road = street_within(p, 240), d = high > 0 ? way_within(p, 240) : road;
        if (road < (ai >= 0 ? 1.0 : 1.5)) continue;
        if (d > kSingleTo && (in_wood(closed, p) || (high > 0 && high < 4))) continue; // (part of a wood; a bush)
        if (d > 240) {
            if (high > 0 && (ai >= 0 || !in_lot(p))) alone.push_back(crowns[i]);
            continue;
        }
        const int band = d < 40 ? 0 : d < 120 ? 1 : 2;
        if (high <= 0 && crowns[i].r < (band == 0 ? (ai >= 0 ? 1.6 : 2.2) : band == 1 ? (ai >= 0 ? 2.2 : 2.6) : 3.4)) continue;
        if (ai < 0 && in_lot(p)) continue; // (nor on the houses put up where none are mapped)
        const Shore* s = nullptr;
        if (const double w = shore_gap(p, 3.4, &s); w < 1.2 || (w < 3.4 && s->paved)) continue; // (nor on a quay)
        if (ai >= 0) {
            const auto it = area_grid.find(cell(p, 100));
            if (it != area_grid.end() && std::any_of(it->second.begin(), it->second.end(), [&](int j) {
                    const auto& a = areas[static_cast<std::size_t>(j)];
                    return a.use == Use::pitch && in_area(a, p);
                }))
                continue;
            if (walk_near(p, 1.1)) continue;
        }
        rest.push_back({i, band, d, ai >= 0});
    }
    std::sort(rest.begin(), rest.end(), [&](const Rest& a, const Rest& b) {
        if (!leaf.empty()) // (real ones: the nearest first, a bush after the trees behind it)
            if (const double p = a.d + 6 * (std::max)(0.0, 6 - crowns[a.i].high), q = b.d + 6 * (std::max)(0.0, 6 - crowns[b.i].high); p != q) return p < q;
        return a.band != b.band ? a.band < b.band : crowns[a.i].r != crowns[b.i].r ? crowns[a.i].r > crowns[b.i].r : a.i < b.i;
    });
    for (const auto& q : rest) {
        const double high = crowns[q.i].high;
        if (high > 0 && (n >= kMost || (q.band == 2 && far_off >= 140))) {
            reach = (std::min)(reach, q.d);
            if (q.d > kSingleTo) alone.push_back(crowns[q.i]);
            continue;
        }
        if ((high <= 0 && !q.park && yards >= 240) || (q.band == 2 && far_off >= 140)) continue;
        const V2d p{crowns[q.i].x, crowns[q.i].y};
        if (q.d > 60 && high <= 0) {
            int round = 0;
            const auto c = cell(p, 8);
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = full.find({c.first + a, c.second + b}); it != full.end())
                        round += static_cast<int>(std::count_if(it->second.begin(), it->second.end(), [&](const auto& o) { return len(o.first - p) < 10.5; }));
            if (round >= 4) continue;
        }
        double r = crowns[q.i].r;
        for (; high > 0 && r > 1.6; r *= 0.75) { // (no wider than the houses round it leave room for)
            int in = 0;
            for (int i = 0; i < 8; ++i) in += area_at(p + V2d{std::cos(i * kPi / 4), std::sin(i * kPi / 4)} * (r * 0.85 / k), 1u) >= 0;
            if (in <= 1) break;
        }
        if (!plant(p, r, hash_of(static_cast<std::int64_t>(p.x * 4), static_cast<std::int64_t>(p.y * 4)), 3.0, high)) continue;
        yards += !q.park, far_off += q.band == 2;
    }
    // The gardens: leaves that ran together there, with no crown of their own on the photo; without a photo, a tree here and there.
    int gardens = 0;
    {
        const bool photo = has_aerial(org + V2d{span / 2, span / 2});
        const double step = photo ? 7.0 : 11.0;
        std::vector<std::pair<double, V2d>> spots; // the nearest to a street first
        for (double y = std::floor(org.y / step) * step; y < org.y + span; y += step)
            for (double x = std::floor(org.x / step) * step; x < org.x + span; x += step) {
                const unsigned h = hash_of(static_cast<std::int64_t>(x * 10) + 37, static_cast<std::int64_t>(y * 10));
                const V2d p{x + 0.1 * (h % 40), y + 0.1 * ((h >> 8) % 40)};
                if (!inside(p) || !clear(p, photo ? 5.5 : 7.0)) continue;
                if ((photo ? grows(p) != Greenery::crown : (h >> 16) % 3 != 0) || bald(p)) continue;
                const double d = street_within(p, 60);
                if (d < 2.0 || d > 60 || road_gap(p) < 1.5 || area_at(p, 0x7F & ~(1u << 6)) >= 0 || in_lot(p) || walk_near(p, 1.1) || shore_gap(p, 3.4) < 3.4) continue;
                bool wall = false, home = photo;
                for (int i = 0; i < 8 && !wall; ++i) {
                    const V2d u{std::cos(i * kPi / 4), std::sin(i * kPi / 4)};
                    wall = area_at(p + u * 2.2, 1u) >= 0 || in_lot(p + u * 2.2);
                    home = home || area_at(p + u * 13.0, 1u) >= 0 || in_lot(p + u * 13.0);
                }
                if (!wall && home) spots.push_back({d, p});
            }
        std::sort(spots.begin(), spots.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second.x != b.second.x ? a.second.x < b.second.x : a.second.y < b.second.y; });
        for (const auto& [d, p] : spots) {
            if (gardens >= (photo ? 220 : 160)) break;
            const unsigned h = hash_of(static_cast<std::int64_t>(std::floor(p.x * 10)), static_cast<std::int64_t>(std::floor(p.y * 10)));
            gardens += plant(p, 2.0 + 0.1 * ((h >> 16) % 14), h, photo ? 5.5 : 7.0);
        }
    }
    // the woods by a street: closed, where the photo has leaves without telling one crown from the next, and young growth between
    // (a wood of pines is next to black on the photo)
    int young = 0;
    std::vector<std::pair<double, V2d>> beds; // the nearest to a street first
    for (const auto& a : areas) {
        if (a.kind != 4 || a.hi.x < org.x || a.hi.y < org.y || a.lo.x > org.x + span || a.lo.y > org.y + span) continue;
        const V2d lo{(std::max)(a.lo.x, org.x), (std::max)(a.lo.y, org.y)}, hi{(std::min)(a.hi.x, org.x + span), (std::min)(a.hi.y, org.y + span)};
        for (double y = std::floor(lo.y / 6) * 6; y < hi.y; y += 6)
            for (double x = std::floor(lo.x / 6) * 6; x < hi.x; x += 6) {
                const unsigned h = hash_of(static_cast<std::int64_t>(x) + 11, static_cast<std::int64_t>(y));
                const V2d p{x + 0.1 * (h % 45), y + 0.1 * ((h >> 8) % 45)};
                if (!inside(p) || !in_area(a, p) || area_at(p, 0x3) >= 0) continue;
                const int g = grows(p);
                if (g < 0 || g == Greenery::lawn || (g == Greenery::other && light_of(clear_color(p, 2)) > 72) || road_gap(p) < 2.0 || walk_near(p, 1.5) || !near_street(p, 75)) continue;
                beds.push_back({street_within(p, 80), p});
            }
    }
    std::sort(beds.begin(), beds.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second.x != b.second.x ? a.second.x < b.second.x : a.second.y < b.second.y; });
    for (const auto& [d, p] : beds) {
        if (young >= 420 || n >= kMost) {
            if (leaf.empty()) reach = (std::min)(reach, d);
            break;
        }
        const unsigned h = hash_of(static_cast<std::int64_t>(std::floor(p.x * 10)), static_cast<std::int64_t>(std::floor(p.y * 10)));
        if (h % 3 != 0) young += !bald(p) && plant(p, 2.6 + 0.1 * ((h >> 16) % 16), h, 5.0);
        else if (n < kMost && clear(p, 1.6) && !on_crossing(p)) {
            put_tree(t, p, 1.3 + 0.1 * ((h >> 16) % 14), h);
            block(p, 1.0);
            ++n, ++young;
        }
    }
    // a square's trees without their leaves: twigs over the ground, light and dark a hand apart, neither grey paving nor grass
    int winter = 0;
    for (const auto& a : areas) {
        if ((a.use != Use::park && (a.use != Use::plaza || tag(*a.tags, "place") != "square")) || a.hi.x < org.x || a.hi.y < org.y || a.lo.x > org.x + span || a.lo.y > org.y + span) continue;
        const V2d lo{(std::max)(a.lo.x, org.x), (std::max)(a.lo.y, org.y)}, hi{(std::min)(a.hi.x, org.x + span), (std::min)(a.hi.y, org.y + span)};
        for (double y = std::floor(lo.y / 9) * 9; y < hi.y; y += 9)
            for (double x = std::floor(lo.x / 9) * 9; x < hi.x && winter < 70; x += 9) {
                const unsigned h = hash_of(static_cast<std::int64_t>(x) + 23, static_cast<std::int64_t>(y));
                const V2d p{x + 0.1 * (h % 50), y + 0.1 * ((h >> 8) % 50)};
                if (h % 4 == 0 || leaf_at(p) >= 0 || !inside(p) || !in_area(a, p) || area_at(p, 0x103) >= 0 || grows(p) != Greenery::other || road_gap(p) < 1.5 || walk_near(p, 1.8) || !near_street(p, 90) || in_sand_pit(p)) continue;
                double sum = 0, sum2 = 0;
                for (int j = -2; j <= 2; ++j)
                    for (int i = -2; i <= 2; ++i) {
                        const double l = light_of(clear_color(p + V2d{i * 1.2, j * 1.2}, 0));
                        sum += l, sum2 += l * l;
                    }
                const double mean = sum / 25, off = std::sqrt((std::max)(0.0, sum2 / 25 - mean * mean));
                if (mean < 45 || mean > 125 || off < mean * 0.15) continue;
                winter += plant(p, 2.6 + 0.1 * ((h >> 16) % 12), h, 5.5);
            }
    }
    // no photo: a few of them all the same
    if (!has_aerial(org + V2d{span / 2, span / 2}))
        for (const auto& a : areas) {
            if ((a.kind != 2 && a.kind != 4) || a.use == Use::pitch || a.use == Use::playground || a.hi.x < org.x || a.hi.y < org.y || a.lo.x > org.x + span || a.lo.y > org.y + span) continue;
            const double step = a.kind == 4 ? 9.0 : 13.0;
            const V2d lo{(std::max)(a.lo.x, org.x), (std::max)(a.lo.y, org.y)}, hi{(std::min)(a.hi.x, org.x + span), (std::min)(a.hi.y, org.y + span)};
            for (double y = std::floor(lo.y / step) * step; y < hi.y; y += step)
                for (double x = std::floor(lo.x / step) * step; x < hi.x; x += step) {
                    const unsigned h = hash_of(static_cast<std::int64_t>(x * 10), static_cast<std::int64_t>(y * 10));
                    const V2d p{x + 0.1 * (h % 70), y + 0.1 * ((h >> 8) % 70)};
                    if ((a.kind == 2 && h % 4) || leaf_at(p) >= 0 || !inside(p) || !in_area(a, p) || area_at(p, 0x3) >= 0 || road_gap(p) < 1 || walk_near(p, 1.1) || !near_street(p, 80)) continue;
                    plant(p, 3.0 + 0.1 * (h % 25), h, 3.0);
                }
        }
    log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(crowns.size()) + (leaf.empty() ? " crowns, " : " measured crowns, ") + std::to_string(n) + " trees (" +
              std::to_string(street) + " by streets, " + std::to_string(yards) + " in yards, " + std::to_string(gardens) + " in gardens, " + std::to_string(far_off) + " far off)");
    // the woods behind them all; nearer where there was no room for so many trees
    if (!away.empty() || !alone.empty()) {
        std::sort(alone.begin(), alone.end(), [](const Crown& a, const Crown& b) { return a.high != b.high ? a.high > b.high : a.x != b.x ? a.x < b.x : a.y < b.y; });
        if (woods) add_forest(t, away.empty() ? std::vector<float>(wood.size(), 0.f) : wood, cells, away.empty() ? std::vector<float>(wood.size() / 4, 0.f) : away, reach < kSingleTo ? (std::clamp)(reach - 6, 26.0, kWoodFrom) : kWoodFrom, alone);
    }
    job.edit([&](Snapshot& s) { s.trees += static_cast<int>(n); });
}

// Parking spaces along the kerbs that have a strip for it: where the photo shows a car. Under leaves, in the shade or
// without a photo, in twos and threes with gaps between; none by a corner or where a bus stops. Then the car parks'
// rows. (The game puts a car of the map's parklist_p.txt on most of them, about one in four stays empty.)
void Gen::add_parked(map::MapTileData& t) {
    const auto sco = opt.omsi_root / "Sceneryobjects" / "Generic" / "car_park.sco";
    std::error_code ec;
    if (!fs::exists(sco, ec)) return;
    constexpr double kSlot = 6.2;
    constexpr std::size_t kMost = 120, kLots = 40; // (every one is a car to draw)
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), side_m = span * fr.scale(t.grid_y), k = fr.scale(t.grid_y);
    Photo photo;
    bool asked = false;
    struct Place {
        V2d p;
        double z, heading, pitch;
        unsigned h;
        V2d in; // towards the middle of the street
    };
    std::vector<Place> v;
    int told = 0, cars = 0;
    for (std::size_t ei = 0; ei < net.edges.size(); ++ei) {
        const auto& e = net.edges[ei];
        if (e.inner || e.pieces.empty() || e.length < 24) continue;
        for (const int side : {-1, 1}) {
            const int strip = side < 0 ? e.cls.park_l_dm : e.cls.park_r_dm;
            if (strip < 18 || e.cls.rank >= 3) continue;
            if (bay_of(e.tags, left_hand) & (side < 0 ? 1 : 2)) continue; // (the buses')
            const bool with = e.oneway || (side > 0) != left_hand; // (the way its traffic runs)
            for (int n = 0; 9 + (n + 0.5) * kSlot < e.length - 9; ++n) {
                const double q = 9 + (n + 0.5) * kSlot;
                const Spot s = spot(e, q);
                if (s.kind != 0) continue;
                const V2d p = s.p + right_of(s.d) * (side * (e.cls.road_half() - strip * 0.05));
                TileKey key;
                fr.tile_of(p, key.first, key.second);
                if (key != TileKey{t.grid_x, t.grid_y} || at_fuel_gate(p, 3.2)) continue;
                bool stop = false;
                for (const auto& b : stops) {
                    if (b.edge != static_cast<int>(ei) || (b.fwd ? 1 : -1) * (left_hand ? -1 : 1) != side) continue;
                    const double at = (b.fwd ? b.s : e.length - b.s), ahead = (q - at) * (b.fwd ? 1 : -1);
                    stop |= ahead > -24 && ahead < 12;
                }
                if (stop) continue;
                if (!asked) {
                    asked = true;
                    photo = close_photo({t.grid_x, t.grid_y});
                    if (photo && (!photo->ok() || photo->w < side_m * 3.5)) photo.reset(); // (a car is a few dots on it)
                }
                const int seen = photo ? car_seen(*photo, side_m, (p - org) * k, s.d, right_of(s.d) * static_cast<double>(-side), strip * 0.05 + 1.6) : -1;
                const unsigned h = hash_of(static_cast<std::int64_t>(ei) * 4093 + n / 3 * 7 + (side > 0 ? 3 : 0));
                told += seen >= 0, cars += seen == 1;
                if (seen == 0 || (seen < 0 && (h % 100 >= 55 || (h / 100 + static_cast<unsigned>(n)) % 3 == 0))) continue;
                // on the asphalt (0.10 over the spline), leaning as the street does under it
                const double rise = (spot(e, q + 1.5).z - spot(e, q - 1.5).z) / 3.0;
                v.push_back({p, s.z + 0.10, heading_of(s.d) + (with ? 0.0 : 180.0), -std::atan(with ? rise : -rise) * 180.0 / kPi, hash_of(static_cast<std::int64_t>(ei) * 7919 + n, side), right_of(s.d) * static_cast<double>(-side)});
            }
        }
    }
    if (opt.bins) std::erase_if(v, [&](const Place& p) { return bin_for_car(t, p.p, p.z, p.in, p.h); });
    if (v.size() > kMost) { // thinned out evenly
        std::vector<unsigned> h;
        for (const auto& p : v) h.push_back(p.h);
        std::nth_element(h.begin(), h.begin() + kMost, h.end());
        const unsigned most = h[kMost];
        std::erase_if(v, [&](const Place& p) { return p.h >= most; });
    }
    for (const auto& p : v) {
        put(t, sco, p.p, p.z, p.heading, {}, 0, true);
        t.objects.back().rotation_deg.y = static_cast<float>(p.pitch);
    }
    n_parked += static_cast<int>(v.size());
    // the car parks: two rows nose to nose on every lane of 6 m
    std::size_t lots = 0;
    for (const auto& a : areas) {
        if (a.use != Use::parking || a.hi.x < org.x || a.hi.y < org.y || a.lo.x > org.x + span || a.lo.y > org.y + span) continue;
        const auto& ty = tag(*a.tags, "parking");
        if (ty == "underground" || ty == "multi-storey" || ty == "rooftop" || ty == "street_side" || ty == "lane") continue;
        const Turned b = box_of(a.p);
        const V2d r = right_of(b.d);
        for (int i = 0; i * 8.0 + 3.0 < b.w; ++i) // rows at 3, 13 | 19, 29 | ...: lanes of 5 m between their fronts
            for (int j = 0; j * 2.7 + 2 < b.l && lots < kLots; ++j) {
                const double across = (i / 2) * 16.0 + (i % 2 ? 13.0 : 3.0);
                if (across + 2.4 > b.w) break;
                const V2d p = b.c + r * (across - b.w / 2) + b.d * (j * 2.7 + 2 - b.l / 2);
                const unsigned h = hash_of(a.id * 257 + i, j);
                if (h % 100 >= 60 || !in_area(a, p + r * 2.4) || !in_area(a, p - r * 2.4)) continue;
                TileKey key;
                fr.tile_of(p, key.first, key.second);
                if (key != TileKey{t.grid_x, t.grid_y} || road_gap(p) < 2.5 || !near_street(p, 80) || area_at(p + r * 2.0, 0x3) >= 0 || area_at(p - r * 2.0, 0x3) >= 0) continue;
                const V2d ahead = r * (i % 2 ? 1.0 : -1.0);
                put(t, sco, p, 0.03, heading_of(ahead));
                t.objects.back().rotation_deg.y = static_cast<float>(-std::atan((terrain(p + ahead * 1.5) - terrain(p - ahead * 1.5)) / 3.0) * 180.0 / kPi);
                ++lots, ++n_parked;
            }
    }
    if (!v.empty() || lots)
        log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(v.size()) + " cars parked (the photo told " +
                  std::to_string(told) + " places, " + std::to_string(cars) + " with one), " + std::to_string(lots) + " in car parks");
}
