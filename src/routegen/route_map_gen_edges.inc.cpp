// Part of route_map_gen.cpp: the edges of the streets and of the plots. What edges.hpp decides and draws is asked for here
// with what the map has there: medians, retaining walls and overgrown slopes, the fences of what always has one, the walls
// round the plots where a place builds them, outdoor stairs, the barriers somebody has mapped. All of a cell of some 100 m
// is one object with one sheet of pictures, its small things only drawn from near.

namespace {
constexpr double kFineFrom = 170.0; // metres: from farther off, no railings nor leaves
std::int64_t name_hash(const std::string& s) { // (std::hash is another one with each compiler)
    std::uint64_t h = 1469598103934665603ull;
    for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return static_cast<std::int64_t>(h >> 1);
}
double ring_gap(const std::vector<V2d>& r, V2d p, V2d* at = nullptr) { // to its nearest side (0 inside it)
    if (r.size() >= 3 && !at && in_ring(r, p)) return 0;
    double best = 1e9;
    for (std::size_t i = 0; i < r.size(); ++i) {
        double t = 0;
        const V2d a = r[i], b = r[(i + 1) % r.size()];
        if (const double d = seg_dist(p, a, b, &t); d < best) {
            best = d;
            if (at) *at = a + (b - a) * t;
        }
    }
    return best;
}
// What the files of shops and stations know, where those are there (they need not be)
template <class L> bool sells(const L& l) {
    if constexpr (requires { l.shops.empty(); }) return !l.shops.empty();
    else return false;
}
template <class G> double platform_gap(const G& g, V2d p) {
    if constexpr (requires { g.plat_gap(p); }) return g.plat_gap(p);
    else return 1e9;
}
} // namespace

edges::Habits Gen::habits_here() const {
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    return edges::habits_of(edges::realm_of(la, lo));
}

// Does this house stand behind a high wall?
bool Gen::walled_plot(const Lot& l) const {
    if (opt.decor <= 0 || l.h.poly.size() < 3 || l.h.height >= 15 || l.h.kind == Built::shop || sells(l)) return false; // (nobody hides his shop window)
    const edges::Habits h = habits_here();
    return h.plot_walls > 0 && edges::part(l.h.seed, 95) < h.plot_walls && area_size(l.h.poly) > 30;
}

// What add_shape tells of a yard that has no fence of its own kind: one with a high wall, drawn with the others of the tile,
// or one whose fence somebody has mapped (then only where it must stay open). Empty: as any house.
std::function<void(V2d, V2d, double, double, const std::vector<std::pair<double, double>>&)> Gen::yard_wall(const Lot& l, TileKey tk, V2d c, double k, double z0) {
    if (opt.decor <= 0 || l.h.poly.size() < 3) return {};
    std::call_once(edges_once, [&] { plan_edges(); });
    bool there = false;
    if (!mapped_at.empty()) {
        const V2d f = l.out * -1.0; // to the street
        double far_ = -1e9;
        for (const V2d& p : l.h.poly) far_ = (std::max)(far_, dot(p - l.c, f));
        there = l.yard > 0.6 && some_at(mapped_at, l.c + f * (far_ + l.yard), 2.2);
    }
    if (!there && !walled_plot(l)) return {};
    return [this, there, tk, c, k, z0, seed = l.h.seed](V2d p, V2d q, double zp, double zq, const std::vector<std::pair<double, double>>& open) {
        const V2d a = c + p * (1.0 / k), b = c + q * (1.0 / k), d = norm(b - a);
        std::lock_guard<std::mutex> lk(edges_mu);
        if (there) {
            for (const auto& w : open) yard_open[tk].push_back({a + d * ((w.first + w.second) * 0.5 / k), (w.second - w.first) * 0.5 / k});
            return;
        }
        std::vector<std::pair<double, double>> o;
        for (const auto& w : open) o.push_back({w.first / k, w.second / k});
        plot_walls[tk].push_back({a, b, zp + z0, zq + z0, std::move(o), seed});
    };
}

bool Gen::some_at(const std::map<std::pair<int, int>, std::vector<V2d>>& grid, V2d p, double r) const { // (r: 10 m at most)
    if (grid.empty()) return false;
    const auto c = cell(p, 10);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = grid.find({c.first + a, c.second + b}); it != grid.end())
                for (const V2d& q : it->second)
                    if (len(q - p) < r) return true;
    return false;
}

V2d Gen::off_paving(V2d p) const { // the way it is nearest
    for (int i = 0; i < 4; ++i) {
        const double g = beside(p).gap;
        if (g > 0.15 || g < -4) break;
        const V2d d{beside(p + V2d{0.4, 0}).gap - beside(p - V2d{0.4, 0}).gap, beside(p + V2d{0, 0.4}).gap - beside(p - V2d{0, 0.4}).gap};
        if (len(d) < 0.05) break;
        p = p + norm(d) * (0.25 - g);
    }
    return p;
}
double Gen::edge_foot(V2d p) const { // the ground, or the sidewalk it stands right behind
    const Beside b = beside(p);
    return b.gap < 1.2 && b.walk ? b.z + 0.24 : terrain(p);
}

// No house, water, path, crossing, track, bridge, stop nor mapped way in within r of it.
bool Gen::edge_free(V2d p, double r, bool ways) const {
    if (area_at(p, 0x3) >= 0 || on_crossing(p)) return false;
    if (ways && walk_near(p, r + 0.9)) return false;
    if (platform_gap(*this, p) < r + 0.5) return false;
    const auto c = cell(p);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b) {
            const std::pair<int, int> k{c.first + a, c.second + b};
            if (const auto it = lot_at.find(k); it != lot_at.end())
                for (const Lot* l : it->second)
                    if (len(l->c - p) < 70 && l->h.poly.size() >= 3 && ring_gap(l->h.poly, p) < r) return false;
            if (const auto it = rs_grid.find(k); it != rs_grid.end())
                for (const int i : it->second) {
                    const auto& q = rs[static_cast<std::size_t>(i)];
                    if ((q.lv != 0 || i >= static_cast<int>(rs_streets)) && len(p - q.p) - q.half < r) return false;
                }
            if (const auto it = stop_at.find(k); it != stop_at.end())
                for (const int i : it->second) {
                    const Stop& s = stops[static_cast<std::size_t>(i)];
                    const V2d to = p - s.p, d = stop_way[static_cast<std::size_t>(i)]; // (along the kerb it is long, not across: a median is opposite it)
                    if (std::fabs(dot(to, d)) < (std::max)(6.0, s.plat_len * 0.5 + 3) + r && std::fabs(cross(to, d)) < (std::max)(3.4, 0.1 * s.plat + 2.0) + r) return false;
                }
            if (const auto it = flight_at.find(k); it != flight_at.end())
                for (const int i : it->second) {
                    const auto& f = flights[static_cast<std::size_t>(i)];
                    for (std::size_t q = 1; q < f.way.p.size(); ++q)
                        if (seg_dist(p, f.way.p[q - 1], f.way.p[q]) < f.way.wide * 0.5 + 0.4 + r) return false;
                }
        }
    return !some_at(way_down, p, r + 2.2) && (!ways || !some_at(way_in, p, r + 2.0));
}

edges::Lie Gen::edge_lie() {
    edges::Lie l;
    l.ground = [this](V2d p) { return terrain(p); };
    l.hill = [this](V2d p) { return height(p); };
    l.street = [this](V2d p) {
        const Beside b = beside(p);
        return edges::Near{b.gap, b.side, b.z, b.walk};
    };
    l.open = [this](V2d p, double r) { return edge_free(p, r); };
    l.grows = [this](V2d p) {
        const int g = grows(p);
        if (g < 0) return -1;
        if (g == Greenery::crown) return 2;
        if (g == Greenery::lawn) return 1;
        const Rgb c = clear_color(p, 1); // (bare branches and shade are no paving)
        return light_of(c) < 60 || (c.r > c.b * 1.25f && light_of(c) < 150) ? -1 : 0;
    };
    return l;
}

// Once: the streets as places every 4 m, the medians between them, the stairs, where one drives in
void Gen::plan_edges() {
    for (std::size_t i = 0; i < stops.size(); ++i)
        if (!stops[i].depot && !stops[i].start_only) stop_at[cell(stops[i].p)].push_back(static_cast<int>(i));
    strips.resize(net.edges.size());
    std::vector<int> mine;
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const Edge& e = net.edges[i];
        if (e.pieces.empty() || e.length < 4) continue;
        edges::Strip& s = strips[i];
        s.oneway = e.oneway, s.bus = e.cls.bus_lane || e.highway == "busway" || e.highway == "bus_guideway", s.round = e.roundabout, s.rank = e.cls.rank;
        s.seed = hash_of(e.name.empty() ? e.way : name_hash(e.name));
        const int n = (std::max)(1, static_cast<int>(std::lround(e.length / 4.0)));
        for (int k = 0; k <= n; ++k) {
            const Spot q = spot(e, e.length * k / n);
            edges::Place p{q.p, q.d, q.z, e.cls.road_half(), 0.1 * e.cls.side_l_dm, 0.1 * e.cls.side_r_dm, q.kind == 0, false};
            const auto c = cell(q.p);
            for (int a = -1; a <= 1 && !p.cross; ++a)
                for (int b = -1; b <= 1 && !p.cross; ++b)
                    if (const auto it = zebra_grid.find({c.first + a, c.second + b}); it != zebra_grid.end())
                        for (const int z : it->second) {
                            const V2d to = zebras[static_cast<std::size_t>(z)].p - q.p;
                            p.cross = p.cross || (std::fabs(dot(to, q.d)) < 4.0 && std::fabs(cross(to, q.d)) < p.road + 1.5);
                        }
            s.at.push_back(p);
        }
        mine.push_back(static_cast<int>(i));
    }
    stop_way.assign(stops.size(), V2d{0, 1});
    for (std::size_t i = 0; i < stops.size(); ++i) { // the way of its street where it is
        double best = 1e9;
        if (const int e = stops[i].edge; e >= 0 && e < static_cast<int>(strips.size()))
            for (const auto& q : strips[static_cast<std::size_t>(e)].at)
                if (const double d = len(q.p - stops[i].p); d < best) best = d, stop_way[i] = q.d;
    }
    // ways in: whatever is mapped as driven on and is none of the streets there are
    std::vector<const OWay*> ways, stairs;
    for (const auto& [id, w] : osm.ways) {
        const std::string& h = tag(w.tags, "highway");
        if (h == "service" || h == "track" || h == "residential" || h == "living_street" || h == "unclassified") ways.push_back(&w);
        else if (h == "steps") stairs.push_back(&w);
    }
    const auto by_id = [](const OWay* a, const OWay* b) { return a->id < b->id; };
    std::sort(ways.begin(), ways.end(), by_id), std::sort(stairs.begin(), stairs.end(), by_id);
    const auto line_of = [&](const OWay& w) {
        std::vector<V2d> p;
        for (const auto id : w.nodes)
            if (const auto it = osm.nodes.find(id); it != osm.nodes.end())
                if (const V2d q = fr.to_plane(it->second.lat, it->second.lon); p.empty() || len(q - p.back()) > 0.05) p.push_back(q);
        return p;
    };
    for (const OWay* w : ways) {
        const auto p = line_of(*w);
        for (std::size_t i = 1; i < p.size(); ++i)
            for (double s = 0, l = len(p[i] - p[i - 1]); s < l; s += 2)
                if (const V2d q = p[i - 1] + (p[i] - p[i - 1]) * (s / l); road_gap(q) > -0.5) way_in[cell(q, 10)].push_back(q);
    }
    // Stairs that lead to a tunnel or a bridge for people, or down to a railway under ground, are a part of that (and mostly not
    // mapped as being under anything themselves): not drawn here, and nothing is put across them.
    std::set<std::int64_t> under_over;
    std::vector<const OWay*> tunnels;
    for (const auto& [id, w] : osm.ways) {
        const std::string &h = tag(w.tags, "highway"), &tu = tag(w.tags, "tunnel"), &br = tag(w.tags, "bridge");
        if (h != "footway" && h != "path" && h != "pedestrian" && h != "corridor" && h != "cycleway" && h != "steps") continue;
        const bool under = !tu.empty() && tu != "no", over = !br.empty() && br != "no";
        if (under || over) under_over.insert(w.nodes.begin(), w.nodes.end());
        if (under) tunnels.push_back(&w);
    }
    std::vector<V2d> entrances;
    for (const auto& [id, n] : osm.nodes)
        if (const std::string& r = tag(n.tags, "railway"); r == "subway_entrance" || (r == "train_station_entrance" && tag(n.tags, "subway") == "yes")) entrances.push_back(fr.to_plane(n.lat, n.lon));
    const auto keep_off = [&](const std::vector<V2d>& p, double ends) { // ends: only so many metres from either end
        double all = 0, run = 0;
        for (std::size_t i = 1; i < p.size(); ++i) all += len(p[i] - p[i - 1]);
        for (std::size_t i = 1; i < p.size(); ++i) {
            const double l = len(p[i] - p[i - 1]);
            for (double s = 0; s < l; s += 1)
                if (run + s < ends || run + s > all - ends) {
                    const V2d q = p[i - 1] + (p[i] - p[i - 1]) * (s / l);
                    way_down[cell(q, 10)].push_back(q);
                }
            run += l;
        }
    };
    for (const OWay* w : tunnels) keep_off(line_of(*w), 9); // (without stairs of its own it goes down in its first metres)
    for (const OWay* w : stairs) {
        const Tags& t = w->tags;
        const auto no = [&](const char* k) { return !tag(t, k).empty() && tag(t, k) != "no" && tag(t, k) != "0"; };
        if (no("indoor") || no("tunnel") || no("bridge") || no("layer") || no("covered") || no("conveying") || tag(t, "area") == "yes" || tag(t, "level").find_first_of(";-1") != std::string::npos) continue;
        std::vector<V2d> p = line_of(*w);
        if (p.size() < 2) continue;
        if (under_over.count(w->nodes.front()) || under_over.count(w->nodes.back()) ||
            std::any_of(entrances.begin(), entrances.end(), [&](V2d q) { return len(q - p.front()) < 4 || len(q - p.back()) < 4; })) {
            keep_off(p, 1e9);
            continue;
        }
        // only what is off the paving and in the open: the longest such piece of it
        double L = 0;
        for (std::size_t i = 1; i < p.size(); ++i) L += len(p[i] - p[i - 1]);
        if (L < 1.2 || L > 160) continue;
        const auto at = [&](double s) {
            for (std::size_t i = 1; i < p.size(); ++i) {
                const double l = len(p[i] - p[i - 1]);
                if (s <= l || i + 1 == p.size()) return p[i - 1] + (p[i] - p[i - 1]) * (std::min)(1.0, s / l);
                s -= l;
            }
            return p.back();
        };
        const double wide = (std::clamp)(std::atof(tag(t, "width").c_str()) > 0 ? std::atof(tag(t, "width").c_str()) : 1.9 + 0.1 * (hash_of(w->id) % 9), 1.2, 9.0);
        const int n = (std::max)(4, static_cast<int>(std::ceil(L / 0.5)));
        const auto fine = [&](V2d q) {
            if (beside(q).gap < 0.05 || on_crossing(q) || area_at(q, 0x3) >= 0) return false;
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = lot_at.find({cell(q).first + a, cell(q).second + b}); it != lot_at.end())
                        for (const Lot* l : it->second)
                            if (l->h.poly.size() >= 3 && in_ring(l->h.poly, q)) return false;
            return road_gap(q) > -3 && !below_deck(q, terrain(q));
        };
        int from = 0, to = -1;
        for (int i = 0, b = 0; i <= n + 1; ++i)
            if (i > n || !fine(at(L * i / n))) {
                if (i - 1 - b > to - from) from = b, to = i - 1;
                b = i + 1;
            }
        if (to - from < 3) continue;
        const double step = L / n;
        std::vector<double> z;
        for (int i = from; i <= to; ++i) { // the sidewalk's height where it begins at one, the ground's elsewhere
            const V2d q = at(i * step);
            const Beside b = beside(q);
            const double t0 = (std::clamp)((b.gap - 0.3) / 2.0, 0.0, 1.0);
            z.push_back(b.gap < 2.3 ? (b.z + (b.walk ? 0.25 : 0.05)) * (1 - t0) + (terrain(q) + 0.02) * t0 : terrain(q) + 0.02);
        }
        const double up = std::fabs(z.back() - z.front());
        const int count = std::atoi(tag(t, "step_count").c_str());
        for (const auto& [a, b] : edges::climbs(z)) {
            std::vector<double> g(z.begin() + static_cast<std::ptrdiff_t>(a), z.begin() + static_cast<std::ptrdiff_t>(b) + 1);
            const bool turn = g.back() < g.front();
            if (turn) std::reverse(g.begin(), g.end());
            Stairs f;
            if (!edges::plan_flight(g, step, up > 0.1 ? static_cast<int>(std::lround(count * std::fabs(g.back() - g.front()) / up)) : 0, f.flight)) continue;
            const double s0 = (from + static_cast<int>(a)) * step, s1 = (from + static_cast<int>(b)) * step;
            f.way.p.push_back(at(s0));
            double run = 0;
            for (std::size_t i = 1; i + 1 < p.size(); ++i)
                if (run += len(p[i] - p[i - 1]); run > s0 + 0.15 && run < s1 - 0.15) f.way.p.push_back(p[i]);
            f.way.p.push_back(at(s1));
            if (turn) std::reverse(f.way.p.begin(), f.way.p.end());
            f.way.wide = wide, f.way.rails = tag(t, "handrail") != "no";
            f.seed = hash_of(w->id, static_cast<std::int64_t>(a));
            for (double s = 0; s <= s1 - s0 + 10; s += 20) {
                const auto c = cell(at((std::min)(s0 + s, s1)));
                if (auto& v = flight_at[c]; v.empty() || v.back() != static_cast<int>(flights.size())) v.push_back(static_cast<int>(flights.size()));
            }
            flights.push_back(std::move(f));
        }
    }
    const edges::Habits h = habits_here();
    edges::Lie lie = edge_lie();
    lie.open = [this](V2d p, double r) { return edge_free(p, r, false) && !walk_near(p, r + 0.4) && !below_deck(p, terrain(p)); }; // (a turning place across it is mapped as a street)
    medians = edges::find_medians(strips, mine, lie, h);
    double bare = 0, green_ = 0;
    for (auto& m : medians) { // where the photo sees paving over the whole of a wide one, it is paved
        int yes = 0, no = 0;
        for (const auto& q : m.at)
            if (const int g = q.wide >= 4 ? lie.grows(q.p) : -1; g >= 0) yes += g > 0, no += g == 0;
        if (m.what == edges::MedianRun::trees && no > 3 * yes + 4) m.what = edges::MedianRun::bare;
        (m.what == edges::MedianRun::bare ? bare : green_) += 4.0 * static_cast<double>(m.at.size());
        if (m.what != edges::MedianRun::bare)
            for (const auto& q : m.at) median_at[cell(q.p, 10)].push_back(q.p);
    }
    plan_barriers(h);
    log::info("routegen: edges: " + std::to_string(medians.size()) + " stretches of median (" + std::to_string(static_cast<int>(green_)) + " m), " + std::to_string(flights.size()) + " of " +
              std::to_string(stairs.size()) + " outdoor stairs, " + std::to_string(mapped.size()) + " mapped walls, fences and hedges");
}

double Gen::held_up(V2d p, TileKey k) { // how much a slope of ours is over the ground there: a tree on it stands on that
    std::vector<std::pair<edges::Side, edges::Side>>* v = nullptr;
    {
        std::lock_guard<std::mutex> lk(edges_mu);
        if (const auto it = held.find(k); it != held.end()) v = &it->second; // (only its own tile's thread writes it)
    }
    if (!v) return 0;
    double z = 0;
    for (const auto& [a, b] : *v)
        if (len(a.foot - p) < 30) z = (std::max)(z, edges::raised(a, b, p, {[this](V2d q) { return terrain(q); }, {}, {}, {}, {}}));
    return z;
}

void Gen::add_edges(map::MapTileData& t) {
    if (opt.decor <= 0) return;
    std::call_once(edges_once, [&] { plan_edges(); });
    const TileKey tk{t.grid_x, t.grid_y};
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double span = fr.tile_span(), k = fr.scale(tk.second);
    const edges::Habits habit = habits_here();
    const edges::Lie lie = edge_lie();
    const auto here = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    // ---- a cell's two meshes ----
    struct Cell {
        o3d::WritableMesh big, fine;
        V2d c;
        double z0 = 0;
        int part_no = 0;
    };
    std::map<std::pair<int, int>, Cell> cells;
    const int across = (std::max)(1, static_cast<int>(std::lround(span / 100.0)));
    int objects = 0;
    const auto finish = [&](std::pair<int, int> at, Cell& c) {
        const std::string stem = "bordes_" + std::to_string(tk.first) + "_" + std::to_string(tk.second) + "_" + std::to_string(at.first) + "_" + std::to_string(at.second) +
                                 (c.part_no ? "_" + std::to_string(c.part_no) : std::string());
        ++c.part_no;
        if (edges::write(sco_dir, stem, std::move(c.big), std::move(c.fine), kFineFrom)) {
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            put(t, sco_dir / (stem + ".sco"), c.c, c.z0, 0, {}, 0, true);
            ++objects;
        }
        c.big = {}, c.fine = {};
        edges::begin(c.big), edges::begin(c.fine);
    };
    const auto draw = [&](V2d p, auto&& what) { // what(big, fine): into the cell p is in
        const auto idx = [&](double v, double o) { return (std::clamp)(static_cast<int>((v - o) / span * across), 0, across - 1); };
        const std::pair<int, int> at{idx(p.x, org.x), idx(p.y, org.y)};
        auto it = cells.find(at);
        if (it == cells.end()) {
            it = cells.emplace(at, Cell{}).first;
            it->second.c = {org.x + (at.first + 0.5) * span / across, org.y + (at.second + 0.5) * span / across};
            it->second.z0 = terrain(it->second.c);
            edges::begin(it->second.big), edges::begin(it->second.fine);
        }
        Cell& c = it->second;
        if (c.big.vertices.size() > 50000 || c.fine.vertices.size() > 50000) finish(at, c); // (up to 65535 its triangles take 16 bit numbers)
        edges::Pen big{c.big, c.c, k, c.z0}, fine{c.fine, c.c, k, c.z0};
        what(big, fine);
    };

    // ---- medians ----
    int planted = 0;
    const auto post_by = [&](V2d p) { // a lamp, a sign, a signal that stands in it already
        return std::any_of(t.objects.begin(), t.objects.end(), [&](const auto& o) { return len(fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y) - p) < 1.6; });
    };
    const auto under_ = deck_keep.find(tk); // (the railways' decks and the columns: below_deck knows the streets' bridges only)
    const auto by_deck = [&](V2d p) { return under_ != deck_keep.end() && std::any_of(under_->second.begin(), under_->second.end(), [&](const auto& q) { return len(q.first - p) < q.second; }); };
    for (const auto& r : medians) {
        if (r.what == edges::MedianRun::bare) continue;
        for (std::size_t i = 0; i + 1 < r.at.size(); ++i)
            if (const V2d m = (r.at[i].p + r.at[i + 1].p) * 0.5; here(m) && near_street(m, 120)) draw(m, [&](edges::Pen& big, edges::Pen& fine) { edges::draw_median(big, fine, r, i, habit); });
        if (!opt.trees) continue;
        for (const auto& s : edges::median_trees(r))
            if (here(s.p) && planted < 90 && !below_deck(s.p, s.z) && !by_deck(s.p) && near_street(s.p, 80) && !post_by(s.p)) put_tree(t, s.p, 5.5 + 0.1 * (s.seed % 35), s.seed), ++planted;
    }

    // ---- what a street cuts into the land, or falls away beside it ----
    std::vector<std::pair<edges::Side, edges::Side>> kept;
    int walls_ = 0, guards = 0;
    for (std::size_t ei = 0; ei < strips.size(); ++ei) {
        const edges::Strip& s = strips[ei];
        if (s.at.size() < 3 || std::none_of(s.at.begin(), s.at.end(), [&](const edges::Place& p) { return here(p.p); })) continue;
        for (const bool right : {false, true}) {
            auto v = edges::measure_side(s, right, lie);
            if (std::none_of(v.begin(), v.end(), [](const edges::Side& q) { return !q.rise.empty(); })) continue;
            for (auto& q : v) // a stop's shelter stands at the back of a narrow sidewalk
                if (q.open > 0)
                    for (int a = -1; a <= 1; ++a)
                        for (int b = -1; b <= 1; ++b)
                            if (const auto it = stop_at.find({cell(q.foot).first + a, cell(q.foot).second + b}); it != stop_at.end())
                                for (const int i : it->second)
                                    if (len(stops[static_cast<std::size_t>(i)].p - q.foot) < 11) q.open = 0, q.rise.clear();
            edges::shape_side(v);
            for (std::size_t i = 0; i + 1 < v.size();) {
                if (v[i].high <= 0) {
                    ++i;
                    continue;
                }
                std::size_t e = i;
                int wild = 0, lawn = 0, bare = 0;
                double steep = 0;
                for (; e < v.size() && v[e].high > 0; ++e) {
                    wild += v[e].wild, lawn += v[e].green == 1, bare += v[e].green == 0;
                    steep += (v[e].back - v[e].high) / (std::max)(1.0, v[e].deep);
                }
                steep /= static_cast<double>(e - i);
                edges::Slope look;
                look.seed = hash_of(static_cast<std::int64_t>(s.seed), right);
                look.skin = edges::part(s.seed, 30) < (habit.stone ? 0.7 : 0.25) ? edges::sStone : edges::sConcrete;
                look.cover = bare > 2 * lawn && steep > 0.75                                       ? edges::Slope::stones
                             : (lawn && wild * 4 < lawn && steep < 0.55) || (bare > lawn && steep < 0.35) || habit.dry ? edges::Slope::lawn
                                                                                                    : edges::Slope::shrubs;
                for (std::size_t q = i; q + 1 < e; ++q)
                    if (const V2d m = (v[q].foot + v[q + 1].foot) * 0.5; here(m) && near_street(m, 120)) {
                        draw(m, [&](edges::Pen& big, edges::Pen& fine) { edges::draw_side(big, fine, v, q, look, lie); });
                        kept.push_back({v[q], v[q + 1]});
                        ++walls_;
                    }
                i = e;
            }
            for (std::size_t i = 0; i + 1 < v.size(); ++i) {
                const edges::Side &a = v[i], &b = v[i + 1];
                const V2d m = (a.foot + b.foot) * 0.5;
                if (!a.guard || !b.guard || !here(m) || !near_street(m, 90) || some_at(mapped_at, m, 1.5) || !edge_free(m + a.out * 0.2, 1.4)) continue;
                const double o = a.walk ? 0.12 : 0.35;
                draw(m, [&](edges::Pen& big, edges::Pen& fine) {
                    if (s.rank >= 2 && !a.walk) edges::beam(fine, a.foot + a.out * o, b.foot + b.out * o, a.z, b.z, a.out * -1.0, a.s);
                    else edges::fence(fine, a.foot + a.out * o, b.foot + b.out * o, a.z, b.z, habit.white_rail ? edges::rTown : edges::rIron, habit.white_rail ? 1.1 : 1.0, a.s, true);
                    (void)big;
                });
                ++guards;
            }
        }
    }
    const auto held_here = [&](V2d p) { return std::any_of(kept.begin(), kept.end(), [&](const auto& q) { return len(q.first.foot - p) < 30 && edges::raised(q.first, q.second, p, lie) > 0; }); };

    // ---- steep ground: thickets, and rock where nothing holds on to it ----
    struct Clump {
        V2d p;
        double steep = 0;
        V2d down;
        unsigned h = 0;
        bool rock = false;
    };
    std::vector<Clump> clumps;
    for (double y = org.y + 1.6; y < org.y + span; y += 3.2)
        for (double x = org.x + 1.6; x < org.x + span; x += 3.2) {
            const unsigned h = hash_of(static_cast<std::int64_t>(std::llround(x * 10)), static_cast<std::int64_t>(std::llround(y * 10)));
            const V2d p{x + (edges::part(h, 1) - 0.5) * 2.4, y + (edges::part(h, 2) - 0.5) * 2.4};
            const V2d g{(terrain(p + V2d{2.5, 0}) - terrain(p - V2d{2.5, 0})) / 5, (terrain(p + V2d{0, 2.5}) - terrain(p - V2d{0, 2.5})) / 5};
            const double steep = len(g);
            if (steep < 0.45 || !here(p) || street_within(p, 72) > 70 || beside(p).gap < 1.2 || road_gap(p) < 0.6) continue;
            const int grown = lie.grows(p);
            if (grown == 0 && steep < 0.8) continue; // (terraces, roofs, paving)
            const double keep = grown == 0 ? 0.55 : grown == 1 && steep < 0.6 ? 0.35 : habit.dry ? 0.4 : 0.85;
            if (edges::part(h, 3) > keep || !edge_free(p, 1.2) || held_here(p)) continue;
            clumps.push_back({p, steep, norm(g) * -1.0, h, steep > 0.9 && grown <= 0 && edges::part(h, 4) < (grown == 0 ? 0.9 : 0.3)});
        }
    constexpr std::size_t kMost = 700;
    if (clumps.size() > kMost) { // evenly thinner, not cut off
        std::sort(clumps.begin(), clumps.end(), [](const Clump& a, const Clump& b) { return a.h != b.h ? a.h < b.h : a.p.x < b.p.x; });
        clumps.resize(kMost);
    }
    for (const auto& c : clumps)
        draw(c.p, [&](edges::Pen& big, edges::Pen& fine) {
            const double z = terrain(c.p), r = 0.95 + 0.85 * edges::part(c.h, 5);
            if (c.rock) edges::rock(big, c.p, z, r * 1.5, r * 0.9, c.down, c.h);
            else edges::bush(big, &fine, c.p, z - 0.15, r, r * (0.8 + 0.4 * edges::part(c.h, 6)), c.h);
        });

    // ---- stairs ----
    int steps = 0;
    for (const auto& f : flights)
        if (const V2d m = f.way.p[f.way.p.size() / 2]; here(m) && near_street(m, 160)) draw(m, [&](edges::Pen& big, edges::Pen& fine) { edges::draw_flight(big, fine, f.way, f.flight, lie); }), ++steps;

    add_fences(t, draw);
    add_plot_walls(t, draw);
    add_barriers(t, draw, [&](V2d p) {
        double z = 0;
        for (const auto& q : kept)
            if (len(q.first.foot - p) < 30) z = (std::max)(z, edges::raised(q.first, q.second, p, lie));
        return z;
    });

    {
        std::lock_guard<std::mutex> lk(edges_mu);
        held[tk] = std::move(kept);
    }
    for (auto& [at, c] : cells) finish(at, c);
    if (objects) log::info("routegen: tile " + std::to_string(tk.first) + " " + std::to_string(tk.second) + ": edges: " + std::to_string(objects) + " objects, " + std::to_string(walls_) + " pieces of retaining wall, " +
                           std::to_string(guards) + " of railing, " + std::to_string(clumps.size()) + " thickets, " + std::to_string(steps) + " stairs, " + std::to_string(planted) + " trees in medians");
}

// Round a pitch, a school, a playground, and along a railway by a street
void Gen::add_fences(const map::MapTileData& t, const EdgeDraw& draw) {
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span();
    const auto here = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    const edges::Habits habit = habits_here();
    for (const auto& a : areas) {
        if ((a.use != Use::pitch && a.use != Use::school && a.use != Use::playground && a.kind != 6) || !a.tags || a.p.size() < 3) continue;
        if (a.hi.x < org.x - 5 || a.hi.y < org.y - 5 || a.lo.x > org.x + span + 5 || a.lo.y > org.y + span + 5) continue;
        const V2d mid = (a.lo + a.hi) * 0.5;
        if (!near_street(mid, 150)) continue;
        const bool in_park = std::any_of(areas.begin(), areas.end(), [&](const Area& b) { return b.kind == 2 && b.use == Use::park && b.id != a.id && in_area(b, mid); });
        edges::Fence f = edges::fence_of(*a.tags, area_size(a.p), in_park);
        if (f.look == edges::Fence::none) continue;
        const unsigned h = hash_of(a.id);
        const bool school = f.look == edges::Fence::iron;
        if (school && edges::part(h, 1) < habit.plot_walls * 0.8) f.look = edges::Fence::wall, f.high = habit.wall_lo + (habit.wall_hi - habit.wall_lo) * edges::part(h, 2);
        std::vector<V2d> ring = a.p;
        const Turned box = box_of(a.p);
        // the way in: where its edge is nearest to a street, or to a path
        V2d gate = ring[0];
        double best = 1e9, run = 0;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const V2d p = ring[i], q = ring[(i + 1) % ring.size()];
            const double l = len(q - p);
            for (double s = (std::min)(3.0, l * 0.5); s < l; s += 4) {
                const V2d m = p + (q - p) * (s / l);
                const double d = (std::min)(street_within(m, 60), walk_near(m, 8) ? 2.0 + len(walk_near(m, 8)->p - m) : 1e9) + (l < 5 ? 6 : 0) + 0.002 * run;
                if (d < best) best = d, gate = m;
                run += 4;
            }
        }
        const double gap = school ? 2.0 : f.look == edges::Fence::link ? 0.9 : 1.1;
        std::vector<const Area*> twins; // two pitches side by side have one fence
        if (!school)
            for (const auto& b : areas)
                if (b.use == a.use && b.id < a.id && b.tags && b.hi.x > a.lo.x - 3 && b.hi.y > a.lo.y - 3 && b.lo.x < a.hi.x + 3 && b.lo.y < a.hi.y + 3 &&
                    edges::fence_of(*b.tags, area_size(b.p), in_park).look != edges::Fence::none) twins.push_back(&b);
        const auto keep = [&](V2d p) {
            if (!edge_free(p, 0.35, false) || walk_near(p, school ? 1.9 : 1.3) || len(p - gate) < gap || some_at(way_in, p, 2.4)) return false;
            if (some_at(mapped_at, p, 3.0)) return false; // (somebody has mapped the one that is there)
            if (f.ends_only && std::fabs(dot(p - box.c, box.d)) < box.l - 3) return false;
            if (school && street_within(p, 40) > 32) return false; // (what nobody sees)
            for (const Area* b : twins)
                if (p.x > b->lo.x - 1.5 && p.y > b->lo.y - 1.5 && p.x < b->hi.x + 1.5 && p.y < b->hi.y + 1.5 && ring_gap(b->p, p) < 1.4) return false;
            return true;
        };
        const edges::Skin skin = edges::part(h, 3) < habit.bare_blocks ? edges::sBlocks : edges::part(h, 4) < 0.6 ? edges::sCream : edges::sWhite;
        for (const auto& piece : edges::perimeter(ring, f.look == edges::Fence::town ? 2.0 : 4.0, keep)) {
            const V2d p = off_paving(piece.a), q = off_paving(piece.b), m = (p + q) * 0.5;
            if (!here(m) || len(q - p) < 0.3 || beside(m).gap < 0.05) continue;
            draw(m, [&](edges::Pen& big, edges::Pen& fine) {
                if (f.look == edges::Fence::wall) return edges::wall(big, p, q, edge_foot(p), edge_foot(q), f.high, f.high, 0.2, skin, 0.4, true, piece.from);
                edges::fence(fine, p, q, edge_foot(p), edge_foot(q), f.look == edges::Fence::link ? edges::rLink : f.look == edges::Fence::town ? edges::rTown : edges::rIron, f.high, piece.from, true);
            });
        }
        if (school && f.look == edges::Fence::wall && here(gate) && !some_at(mapped_at, gate, 3.0) && edge_free(gate, 0.4, false) && beside(gate).gap > -1.5) { // a wall has a gate in it
            double t0 = 0, d0 = 1e9;
            V2d d{1, 0};
            for (std::size_t i = 0; i < ring.size(); ++i)
                if (const double w = seg_dist(gate, ring[i], ring[(i + 1) % ring.size()], &t0); w < d0) d0 = w, d = norm(ring[(i + 1) % ring.size()] - ring[i]);
            const V2d p = off_paving(gate - d * gap), q = off_paving(gate + d * gap);
            draw(gate, [&](edges::Pen& big, edges::Pen&) { edges::gate(big, p, q, edge_foot(gate), 2.2, static_cast<int>(h % 4), true); });
        }
    }
    // a railway: chain link between it and a street, open at its stations and where one crosses it
    for (const auto& r : surface()) {
        const std::string& kind = tag(r.e.tags, "railway");
        if (kind != "rail" && kind != "light_rail" && kind != "subway") continue;
        for (std::size_t i = 0; i < r.e.pieces.size() && i < r.in_road.size(); ++i) {
            const Piece& pc = r.e.pieces[i];
            if (r.in_road[i] != 0 || pc.kind != 0 || pc.length < 1) continue;
            const double reach = pc.length + 12; // (no farther from where it starts than it is long, and the fence beside it)
            if (pc.p.x < org.x - reach || pc.p.y < org.y - reach || pc.p.x > org.x + span + reach || pc.p.y > org.y + span + reach) continue;
            const int n = (std::max)(1, static_cast<int>(std::lround(pc.length / 4.0)));
            for (int k = 0; k < n; ++k)
                for (const double side : {-1.0, 1.0}) {
                    const Spot a = spot(r.e, pc.s0 + pc.length * k / n + 1e-4), b = spot(r.e, pc.s0 + pc.length * (k + 1) / n - 1e-4);
                    const V2d p = a.p + right_of(a.d) * (side * 5.2), q = b.p + right_of(b.d) * (side * 5.2), m = (p + q) * 0.5, out = right_of(a.d) * side;
                    if (!here(m)) continue;
                    if (const double w = street_within(m + out * 2.0, 22); w > 20 || w > street_within(m - out * 4.0, 30)) continue; // the street is on this side
                    if (some_at(mapped_at, m, 3.0) || !edge_free(p, 0.5) || !edge_free(q, 0.5) || !edge_free(m, 0.5) || beside(p).gap < 0.4 || beside(q).gap < 0.4) continue;
                    bool cut = false; // another track beside it, a level crossing, a platform
                    const auto c = cell(m);
                    for (int x = -1; x <= 1 && !cut; ++x)
                        for (int y = -1; y <= 1 && !cut; ++y)
                            if (const auto it = rs_grid.find({c.first + x, c.second + y}); it != rs_grid.end())
                                for (const int w : it->second) cut = cut || (w >= static_cast<int>(rs_streets) && len(rs[static_cast<std::size_t>(w)].p - m) < 4.3);
                    for (double s = -14; s <= 14 && !cut; s += 3.5) cut = road_gap(a.p + a.d * s) < 1.0 || walk_near(a.p + a.d * s, 1.5);
                    for (const auto& st : rail_stops) cut = cut || (!st.deep && len(st.at.p - m) < 130);
                    if (cut || std::fabs(terrain(m) - a.z) > 2.2) continue;
                    draw(m, [&](edges::Pen&, edges::Pen& fine) { edges::fence(fine, p, q, terrain(p), terrain(q), edges::rLink, 1.9, pc.s0 + pc.length * k / n, true); });
                }
        }
    }
}

// The walls round the plots: along the street where the houses' own yards end (add_houses has told, with the places their
// drives come out), and before the houses that stand farther back
void Gen::add_plot_walls(const map::MapTileData& t, const EdgeDraw& draw) {
    const edges::Habits habit = habits_here();
    if (habit.plot_walls <= 0) return;
    const TileKey tk{t.grid_x, t.grid_y};
    std::vector<PlotWall> told_;
    {
        std::lock_guard<std::mutex> lk(edges_mu);
        if (const auto it = plot_walls.find(tk); it != plot_walls.end()) told_ = it->second;
    }
    struct Style {
        double high;
        edges::Skin skin;
        int gate;
        bool pillars;
    };
    const auto style = [&](unsigned h) {
        const double c = edges::part(h, 42);
        Style s;
        s.high = habit.wall_lo + (habit.wall_hi - habit.wall_lo) * edges::part(h, 40);
        s.skin = edges::part(h, 41) < habit.bare_blocks ? (c < 0.65 ? edges::sBlocks : edges::sBrick) : c < 0.42 ? edges::sCream : c < 0.75 ? edges::sWhite : c < 0.92 ? edges::sOchre : edges::sBlue;
        s.gate = static_cast<int>(edges::part(h, 43) * 4), s.pillars = s.skin != edges::sBlocks && edges::part(h, 44) < 0.7;
        return s;
    };
    const auto piece = [&](V2d a, V2d b, double za, double zb, const Style& s, double from) { // in lengths of 4 m: each where its middle is
        const double l = len(b - a);
        const int n = (std::max)(1, static_cast<int>(std::ceil(l / 4.0 - 0.3)));
        for (int i = 0; i < n; ++i) {
            const double t0 = static_cast<double>(i) / n, t1 = static_cast<double>(i + 1) / n;
            const V2d p = a + (b - a) * t0, q = a + (b - a) * t1;
            if (l > 0.05) draw((p + q) * 0.5, [&](edges::Pen& big, edges::Pen&) { edges::wall(big, p, q, za + (zb - za) * t0, za + (zb - za) * t1, s.high, s.high, 0.2, s.skin, 0.6, s.skin != edges::sBlocks, from + l * t0, (i == 0 ? 1 : 0) | (i + 1 == n ? 2 : 0)); });
        }
    };
    int plots = 0;
    for (const auto& w : told_) {
        const Style s = style(w.seed);
        const double l = len(w.b - w.a);
        if (l < 0.4) continue;
        const V2d d = (w.b - w.a) * (1 / l), in = right_of(d) * -0.12; // (its yard is to the left of a to b)
        const auto at = [&](double q) { return w.a + d * q + in; };
        const auto z = [&](double q) { return w.za + (w.zb - w.za) * q / l; };
        double from = 0;
        for (const auto& [a, b] : w.open) {
            if (a - from > 0.15) piece(at(from), at(a), z(from), z(a), s, from);
            if (b - a > 0.5) draw(at((a + b) * 0.5), [&](edges::Pen& big, edges::Pen&) { edges::gate(big, at(a), at(b), z((a + b) * 0.5), (std::min)(2.3, s.high), s.gate, s.pillars && a > 0.3 && b < l - 0.3); });
            from = (std::max)(from, b);
        }
        if (l - from > 0.15) piece(at(from), at(l), z(from), z(l), s, from);
        plots += !w.open.empty();
    }
    const auto it = lots.find(tk);
    if (it == lots.end()) return;
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double span = fr.tile_span();
    for (const edges::Strip& s : strips) {
        if (s.at.size() < 3 || s.rank > 2 || std::none_of(s.at.begin(), s.at.end(), [&](const edges::Place& p) { return p.p.x > org.x - 40 && p.p.y > org.y - 40 && p.p.x < org.x + span + 40 && p.p.y < org.y + span + 40; })) continue;
        for (const double side : {-1.0, 1.0}) {
            struct At {
                V2d p, out;
                double z = 0, s = 0, far_ = 0;
                const Lot* l = nullptr;
            };
            std::vector<At> v;
            double run = 0;
            for (std::size_t i = 0; i + 1 < s.at.size(); ++i) {
                const edges::Place &a = s.at[i], &b = s.at[i + 1];
                const double l = len(b.p - a.p);
                for (int q = 0; q < 2; ++q) { // every 2 m
                    const double u = 0.5 * q, w = side < 0 ? a.left : a.right;
                    At o;
                    o.out = right_of(norm(a.d * (1 - u) + b.d * u)) * side;
                    o.p = a.p + (b.p - a.p) * u + o.out * (a.road + (w > 0.5 ? w : 1.2) + 0.2), o.z = a.z + (b.z - a.z) * u + (w > 0.5 ? 0.25 : 0.03), o.s = run + l * u;
                    double best = 1e9;
                    if (a.level && b.level && !some_at(mapped_at, o.p, 3.0) && edge_free(o.p, 0.25, false) && beside(o.p).gap > 0.02 && !walk_near(o.p, 1.4)) {
                        const auto c = cell(o.p);
                        for (int x = -1; x <= 1; ++x)
                            for (int y = -1; y <= 1; ++y)
                                if (const auto near_ = lot_at.find({c.first + x, c.second + y}); near_ != lot_at.end())
                                    for (const Lot* h : near_->second) {
                                        V2d to{};
                                        if (h->h.poly.size() < 3 || len(h->c - o.p) > 60) continue;
                                        ring_gap(h->h.poly, o.p, &to);
                                        const double deep = dot(to - o.p, o.out), along = std::fabs(cross(to - o.p, o.out));
                                        if (deep < 0.05 || deep > 26 || along > 8) continue;
                                        if (const double w1 = deep + along * 1.5; w1 < best) best = w1, o.l = h, o.far_ = deep;
                                    }
                        if (o.l && (o.far_ < 1.2 || !walled_plot(*o.l))) o.l = nullptr;
                        if (o.l)
                            for (const auto& w1 : told_)
                                if (o.l && seg_dist(o.p, w1.a, w1.b) < 1.0) o.l = nullptr;
                    }
                    v.push_back(o);
                }
                run += l;
            }
            for (std::size_t i = 0; i < v.size();) {
                std::size_t e = i + 1;
                while (e < v.size() && v[e].l == v[i].l) ++e;
                const std::size_t a = i, b = e - 1;
                i = e;
                const Lot* l = v[a].l;
                TileKey of;
                if (!l || b < a + 2) continue;
                fr.tile_of(l->c, of.first, of.second);
                if (of != tk) continue; // (its own tile's)
                const unsigned h = l->h.seed;
                const Style st = style(h);
                const double L = v[b].s - v[a].s, wide = L > 7.5 ? 3.4 : 1.1;
                // the gate where one drives in, or before the house
                double want = 0;
                int seen = 0;
                for (std::size_t q = a; q <= b; ++q)
                    if (some_at(way_in, v[q].p, 1.6)) want += v[q].s, ++seen;
                const double mid = (std::clamp)(seen ? want / seen : v[a].s + L * (0.25 + 0.5 * edges::part(h, 45)), v[a].s + wide * 0.5 + 0.4, v[b].s - wide * 0.5 - 0.4), g0 = mid - wide * 0.5, g1 = mid + wide * 0.5;
                const auto on = [&](double at, double& z) {
                    std::size_t q = a;
                    while (q + 1 < b && v[q + 1].s < at) ++q;
                    const double u = (std::clamp)((at - v[q].s) / (std::max)(0.01, v[q + 1].s - v[q].s), 0.0, 1.0);
                    z = v[q].z + (v[q + 1].z - v[q].z) * u;
                    return v[q].p + (v[q + 1].p - v[q].p) * u;
                };
                double z0 = 0, z1 = 0;
                for (std::size_t q = a; q < b; ++q) {
                    const double s0 = v[q].s, s1 = v[q + 1].s;
                    for (const auto& [f0, f1] : {std::pair{s0, (std::min)(s1, g0)}, std::pair{(std::max)(s0, g1), s1}}) {
                        if (f1 - f0 < 0.05) continue;
                        const V2d p0 = on(f0, z0), p1 = on(f1, z1);
                        const int ends = (q == a || f0 == g1 ? 1 : 0) | (q + 1 == b || f1 == g0 ? 2 : 0);
                        draw((p0 + p1) * 0.5, [&](edges::Pen& big, edges::Pen&) { edges::wall(big, p0, p1, z0, z1, st.high, st.high, 0.2, st.skin, 0.8, st.skin != edges::sBlocks, f0, ends); });
                    }
                }
                const V2d p0 = on(g0, z0), p1 = on(g1, z1);
                draw((p0 + p1) * 0.5, [&](edges::Pen& big, edges::Pen&) {
                    if (side > 0) edges::gate(big, p0, p1, (z0 + z1) * 0.5, (std::min)(2.3, st.high), st.gate, st.pillars && wide > 2);
                    else edges::gate(big, p1, p0, (z0 + z1) * 0.5, (std::min)(2.3, st.high), st.gate, st.pillars && wide > 2);
                });
                // back along both sides of the plot, as far as the house stands from the street
                for (const std::size_t end : {a, b}) {
                    if (end == b && b + 1 < v.size() && v[b + 1].l) continue; // (the next one's)
                    const At& o = v[end];
                    const double deep = (std::min)(o.far_ + 6.0, 20.0);
                    double done = 0;
                    while (done + 2 <= deep && edge_free(o.p + o.out * (done + 2), 0.4) && beside(o.p + o.out * (done + 2)).gap > 0.3) done += 2;
                    if (done >= 2) piece(o.p + o.out * 0.1, o.p + o.out * done, o.z, terrain(o.p + o.out * done) + 0.1, st, 0);
                }
                if (L > 14 && habit.plot_walls > 0.7 && edges::part(h, 46) < 0.07) // somebody watches it
                    if (const V2d d = norm(p1 - p0), c = p1 + d * 1.6 + v[a].out * 1.5; edge_free(c, 1.5)) draw(c, [&](edges::Pen& big, edges::Pen&) { edges::hut(big, c, d, terrain(c) + 0.1); });
                ++plots;
            }
        }
    }
    if (plots) log::info("routegen: tile " + std::to_string(tk.first) + " " + std::to_string(tk.second) + ": " + std::to_string(plots) + " plots behind a wall");
}

// ---- what is mapped as barrier=* ----

// Asked for on its own, and only for the map's own tiles: runs of them side by side in one box, some thirty boxes a question
std::vector<std::string> Gen::barrier_questions() const {
    std::vector<TileKey> v = tiles;
    std::sort(v.begin(), v.end(), [](const TileKey& a, const TileKey& b) { return a.second != b.second ? a.second < b.second : a.first < b.first; });
    std::vector<std::string> out;
    int n = 0;
    for (std::size_t i = 0; i < v.size();) {
        std::size_t e = i + 1;
        while (e < v.size() && v[e].second == v[i].second && v[e].first == v[e - 1].first + 1) ++e;
        const V2d a = fr.tile_origin(v[i].first, v[i].second), b = fr.tile_origin(v[e - 1].first, v[i].second) + V2d{fr.tile_span(), fr.tile_span()};
        double s = 0, w = 0, nn = 0, ee = 0;
        fr.to_latlon(a, s, w), fr.to_latlon(b, nn, ee);
        char box[200];
        std::snprintf(box, sizeof(box), "way[barrier~\"^(wall|city_wall|fence|hedge|retaining_wall|guard_rail)$\"](%.4f,%.4f,%.4f,%.4f);", s, w, nn, ee);
        if (n++ % 30 == 0) out.push_back({});
        out.back() += box;
        i = e;
    }
    for (std::string& q : out) q = "[out:json][timeout:60];(" + q + ")->.a;.a out body;.a >;out skel qt;node(w.a)[~\"^(barrier|entrance|highway)$\"~\".\"];out body;";
    return out;
}
// Without an answer there are none, and nobody need know. dead: the servers have just not answered; what is kept is read,
// and they are asked no more, nor after one question without an answer, nor after a minute and a half.
void Gen::fetch_barriers(const std::vector<std::string>& ask, const fs::path& cache, Job& job, const std::atomic<bool>& stop, bool dead, OsmData& into) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(90);
    for (const std::string& q : ask) {
        if (job.cancelled() || stop) return;
        char fn[64];
        std::snprintf(fn, sizeof(fn), "bordes_%016llx.json", static_cast<unsigned long long>(name_hash(q)));
        const fs::path file = cache / fn;
        std::error_code ec;
        const bool have = fs::exists(file, ec);
        std::string t, err;
        const auto kept = [&] {
            std::ifstream in(file, std::ios::binary);
            t.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        };
        OsmData d;
        if (have && !osm_stale(file)) kept();
        if (t.empty() || !parse_osm_json(t, d)) {
            d = {};
            t.clear();
            if (dead || std::chrono::steady_clock::now() > until) err = "the servers are not asked any more";
            else t = overpass(q, err, &job, 1), dead = t.empty();
            if (!t.empty() && parse_osm_json(t, d)) std::ofstream(file, std::ios::binary | std::ios::trunc).write(t.data(), static_cast<std::streamsize>(t.size()));
            else {
                log::warn("routegen: mapped walls and fences: " + err);
                d = {};
                if (have)
                    if (kept(); !parse_osm_json(t, d)) d = {};
            }
        }
        for (auto& [id, n] : d.nodes) into.nodes[id] = std::move(n);
        for (auto& [id, w] : d.ways) into.ways[id] = std::move(w);
    }
}

void Gen::plan_barriers(const edges::Habits& habit) {
    std::vector<const OWay*> v;
    for (const auto& [id, w] : edge_osm.ways)
        if (w.nodes.size() >= 2 && !tag(w.tags, "barrier").empty()) v.push_back(&w);
    std::sort(v.begin(), v.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    for (const OWay* w : v) {
        Mapped m;
        m.seed = hash_of(w->id, 100);
        m.b = edges::barrier_of(w->tags, m.seed, habit);
        if (m.b.what == edges::Barrier::none) continue;
        for (const auto id : w->nodes) {
            const auto it = edge_osm.nodes.find(id);
            if (it == edge_osm.nodes.end()) continue;
            const V2d q = fr.to_plane(it->second.lat, it->second.lon);
            if (const double wide = edges::way_through(it->second.tags); wide > 0) m.open.push_back({q, wide * 0.5});
            if (m.p.empty()) m.lo = m.hi = q;
            m.lo = {(std::min)(m.lo.x, q.x), (std::min)(m.lo.y, q.y)}, m.hi = {(std::max)(m.hi.x, q.x), (std::max)(m.hi.y, q.y)};
            if (m.p.empty() || len(q - m.p.back()) > 0.05) m.p.push_back(q);
        }
        double step = 0, n = 0;
        bool seen = false;
        for (std::size_t i = 1; i < m.p.size(); ++i) {
            const double l = len(m.p[i] - m.p[i - 1]);
            const V2d r = right_of(norm(m.p[i] - m.p[i - 1]));
            for (double s = 0; s < l; s += 2) {
                const V2d q = m.p[i - 1] + (m.p[i] - m.p[i - 1]) * (s / l);
                if (street_within(q, 70) >= 70) continue;
                mapped_at[cell(q, 10)].push_back(q), seen = true;
                if (m.b.what == edges::Barrier::hold) step += std::fabs(height(q + r * 7.0) - height(q - r * 7.0)), n += 1;
            }
        }
        if (!seen) continue;
        if (m.b.what == edges::Barrier::hold && m.b.high <= 0) m.b.high = (std::clamp)(n > 0 ? 0.7 * step / n : 0.0, 0.7, 3.2); // (the land's step from one side to the other, as far as it is known)
        mapped.push_back(std::move(m));
    }
    edge_osm = {};
}

void Gen::add_barriers(const map::MapTileData& t, const EdgeDraw& draw, const std::function<double(V2d)>& up) {
    if (mapped.empty()) return;
    const TileKey tk{t.grid_x, t.grid_y};
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double span = fr.tile_span();
    const auto here = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    std::vector<std::pair<V2d, double>> yards;
    {
        std::lock_guard<std::mutex> lk(edges_mu);
        if (const auto it = yard_open.find(tk); it != yard_open.end()) yards = it->second;
    }
    std::vector<const Area*> graves; // (add_places puts a wall round them)
    for (const auto& a : areas)
        if (a.use == Use::cemetery && a.hi.x > org.x && a.hi.y > org.y && a.lo.x < org.x + span && a.lo.y < org.y + span) graves.push_back(&a);
    int pieces = 0;
    for (const Mapped& m : mapped) {
        if (m.hi.x < org.x || m.hi.y < org.y || m.lo.x > org.x + span || m.lo.y > org.y + span) continue;
        const bool beam = m.b.what == edges::Barrier::beam;
        const auto keep = [&](V2d p) {
            for (const auto& o : m.open)
                if (len(p - o.first) < o.second) return false;
            for (const auto& o : yards)
                if (len(p - o.first) < o.second + 0.2) return false;
            if (street_within(p, 60) >= 60 || beside(p).gap < -3.0 || !edge_free(p, 0.05, false) || walk_near(p, 1.3) || some_at(way_in, p, 2.0) || some_at(median_at, p, 3.5)) return false;
            if (up(p) > (m.b.what == edges::Barrier::hold ? 0.05 : 2.5)) return false; // (a wall of ours holds it already)
            return std::none_of(graves.begin(), graves.end(), [&](const Area* a) { V2d at{}; return ring_gap(a->p, p, &at) < 1.5; });
        };
        const auto v = edges::perimeter(m.p, m.b.what == edges::Barrier::hedge ? 3.9 : 4.0, keep, false);
        for (std::size_t i = 0; i < v.size(); ++i) {
            const V2d p = off_paving(v[i].a), q = off_paving(v[i].b), mid = (p + q) * 0.5;
            if (!here(mid) || len(q - p) < 0.2 || len(p - v[i].a) > 3.2 || len(q - v[i].b) > 3.2 || beside(mid).gap < 0.05 || !edge_free(mid, 0.05, false)) continue;
            V2d cars{};
            if (beam) cars = V2d{beside(mid - V2d{1, 0}).side - beside(mid + V2d{1, 0}).side, beside(mid - V2d{0, 1}).side - beside(mid + V2d{0, 1}).side};
            const int ends = (i == 0 || len(v[i - 1].b - v[i].a) > 0.05 ? 1 : 0) | (i + 1 == v.size() || len(v[i + 1].a - v[i].b) > 0.05 ? 2 : 0);
            draw(mid, [&](edges::Pen& big, edges::Pen& fine) { edges::draw_barrier(big, fine, m.b, p, q, edge_foot(p) + up(p), edge_foot(q) + up(q), cars, v[i].from, m.seed, ends); });
            ++pieces;
        }
        if (m.b.what != edges::Barrier::wall || m.b.high < 1.5) continue;
        for (const auto& [at, half] : m.open) { // a high wall has a gate in it
            if (!here(at) || half < 0.6 || street_within(at, 60) >= 60 || beside(at).gap < 0.3) continue;
            for (std::size_t i = 1; i < m.p.size(); ++i)
                if (double s = 0; seg_dist(at, m.p[i - 1], m.p[i], &s) < 0.1) {
                    const V2d d = norm(m.p[i] - m.p[i - 1]);
                    draw(at, [&, at = at, half = half](edges::Pen& big, edges::Pen&) { edges::gate(big, at - d * half, at + d * half, edge_foot(at), (std::min)(2.3, m.b.high), static_cast<int>(m.seed % 4), half > 1); });
                    break;
                }
        }
    }
    if (pieces) log::info("routegen: tile " + std::to_string(tk.first) + " " + std::to_string(tk.second) + ": " + std::to_string(pieces) + " pieces of mapped walls, fences and hedges");
}
