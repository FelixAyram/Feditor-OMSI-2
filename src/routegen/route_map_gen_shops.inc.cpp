// Part of route_map_gen.cpp: the shops along the streets, each on the wall of the house it is in (shop_fronts.hpp decides and
// draws). OpenStreetMap's are in the map's data already; where it has few, Overture's places are asked for while the crossings
// are arranged. No answer in time: only the mapped ones.

void Gen::fetch_shops(const std::vector<Box>& boxes) {
    if (opt.decor <= 0 || shopping.f.valid()) return;
    // by map tile of zoom 14, some two kilometres a side: how much of it the map has, how many shops are mapped there
    constexpr double kTiles = 16384;
    const auto at = [](double la, double lo) { return std::pair{(lo + 180) / 360 * kTiles, (1 - std::asinh(std::tan(la * kPi / 180)) / kPi) / 2 * kTiles}; };
    std::map<std::pair<int, int>, std::pair<double, int>> by;
    for (const auto& b : boxes) {
        const auto p = at(b.n, b.w), q = at(b.s, b.e);
        for (int x = static_cast<int>(p.first); x <= static_cast<int>(q.first); ++x)
            for (int y = static_cast<int>(p.second); y <= static_cast<int>(q.second); ++y)
                by[{x, y}].first += (std::max)(0.0, (std::min)(q.first, x + 1.0) - (std::max)(p.first, static_cast<double>(x))) * (std::max)(0.0, (std::min)(q.second, y + 1.0) - (std::max)(p.second, static_cast<double>(y)));
    }
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && trade_of(n.tags) != Trade::none) {
            const auto p = at(n.lat, n.lon);
            if (const auto it = by.find({static_cast<int>(p.first), static_cast<int>(p.second)}); it != by.end()) ++it->second.second;
        }
    constexpr double kEnough = 300; // to a whole tile: a town somebody has walked through and mapped has three times as many
    std::vector<Box> few;
    for (const auto& [k, v] : by) {
        if (v.first < 0.002 || v.second >= (std::max)(12.0, kEnough * v.first)) continue;
        Box b;
        b.s = b.n = std::atan(std::sinh(kPi * (1 - 2 * (k.second + 0.5) / kTiles))) * 180 / kPi, b.w = b.e = (k.first + 0.5) / kTiles * 360 - 180;
        few.push_back(b);
    }
    if (few.empty()) return;
    const fs::path cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;
    shopping.f = std::async(std::launch::async, [few = std::move(few), cache, stop = shopping.stop, &job = job] {
        std::vector<PlaceSeen> v;
        std::string why;
        try {
            (void)load_places(few, cache, [&job, stop] { return job.cancelled() || *stop; }, v, why);
        } catch (const std::exception& e) {
            why = e.what();
        }
        if (!why.empty() && !*stop) log::info("routegen: shops: Overture's places: " + why);
        return v;
    });
}

// All that are known, the mapped ones first, always in the same order
const std::vector<ShopSeen>& Gen::shops_known() {
    std::call_once(shops_once, [&] {
        if (opt.decor <= 0) return;
        double la = 0, lo = 0;
        fr.to_latlon({0, 0}, la, lo);
        shop_look = shop_style(sign_country(), la, lo);
        std::vector<ShopSeen> mapped, places;
        for (const auto& [id, n] : osm.nodes) {
            if (n.tags.empty()) continue;
            const Trade t = trade_of(n.tags);
            if (t == Trade::none || shop_upstairs(n.tags)) continue;
            mapped.push_back({static_cast<std::uint64_t>(id) * 4, fr.to_plane(n.lat, n.lon), t, 1, shop_empty(n.tags), 0});
        }
        for (const auto& [id, w] : osm.ways) { // (a building that is one, or a shop drawn inside one)
            if (w.tags.empty() || w.nodes.size() < 4) continue;
            const Trade t = trade_of(w.tags);
            if (t == Trade::none || shop_upstairs(w.tags)) continue;
            V2d c{};
            double n = 0;
            for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
                if (const auto it = osm.nodes.find(w.nodes[i]); it != osm.nodes.end()) c = c + fr.to_plane(it->second.lat, it->second.lon), n += 1;
            if (n < 3) continue;
            mapped.push_back({static_cast<std::uint64_t>(id) * 4 + 1, c * (1.0 / n), t, 1, shop_empty(w.tags), tag(w.tags, "building").empty() ? 0.0 : 16.0});
        }
        const auto had = mapped.size();
        if (shopping.f.valid()) {
            if (shopping.f.wait_for(std::chrono::seconds(12)) != std::future_status::ready) {
                *shopping.stop = true;
                log::info("routegen: shops: Overture's places took too long: only OpenStreetMap's");
            } else
                for (const auto& p : shopping.f.get())
                    if (const Trade t = trade_of_place(p.kind, p.fine); t != Trade::none && p.open) places.push_back({p.key | std::uint64_t{1} << 63, fr.to_plane(p.lat, p.lon), t, (std::min)(p.sure, 0.99f), false, 0});
        }
        shops_all = merge_shops(std::move(mapped), places);
        log::info("routegen: shops: " + std::to_string(had) + " mapped, " + std::to_string(shops_all.size() - had) + " more of Overture's " + std::to_string(places.size()) + ", as in " + shop_look.cc + " (" + shop_look.lang + ")");
    });
    return shops_all;
}

// Which wall each is in, how wide, what stands before it: once the houses are where they will be
void Gen::plan_shops() {
    const auto& known = shops_known();
    if (opt.decor <= 0) return;
    const auto t0 = std::chrono::steady_clock::now();
    struct Body { // what stands on the ground of a house
        Lot* l;
        const House* h;
        std::vector<Wall> sides;
        double door = 0;
        V2d lo, hi;
        std::vector<ShopSeen> in;
    };
    std::vector<Body> v;
    for (auto& [k, list] : lots)
        for (auto& l : list) {
            l.shops.clear();
            if (l.stock >= 0 || !l.skins.empty() || l.yard > 5) continue; // (a front garden: only a shop somebody has mapped, below)
            const auto add = [&](const House& h, std::vector<Wall> sides) {
                if (h.poly.size() < 3 || sides.size() != h.poly.size() || !h.street || h.use == 'x' || h.piece == kChurch || h.piece == kSmooth) return;
                Body b{&l, &h, std::move(sides), 0, h.poly[0], h.poly[0], {}};
                for (const V2d p : h.poly) b.lo = {(std::min)(b.lo.x, p.x), (std::min)(b.lo.y, p.y)}, b.hi = {(std::max)(b.hi.x, p.x), (std::max)(b.hi.y, p.y)};
                v.push_back(std::move(b));
            };
            if (!l.bare) add(l.h, l.h.sides);
            else
                for (const House& p : l.more)
                    if (p.base < 0.4) add(p, sides_from(p.poly, l.h.poly, l.h.sides, Wall::back, true));
        }
    std::map<std::pair<int, int>, std::vector<int>> at; // by 24 m
    constexpr double kCell = 24, kReach = 7;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const auto a = cell(v[i].lo - V2d{kReach, kReach}, kCell), b = cell(v[i].hi + V2d{kReach, kReach}, kCell);
        for (int x = a.first; x <= b.first; ++x)
            for (int y = a.second; y <= b.second; ++y) at[{x, y}].push_back(static_cast<int>(i));
    }
    // each in the house it is in, or the one whose street wall it stands before
    std::map<std::pair<int, int>, int> dense; // by 60 m
    for (const auto& s : known) {
        ++dense[cell(s.p, 60)];
        const auto it = at.find(cell(s.p, kCell));
        if (it == at.end()) continue;
        int best = -1;
        double least = kReach;
        for (const int i : it->second) {
            const Body& b = v[static_cast<std::size_t>(i)];
            if (s.p.x < b.lo.x - kReach || s.p.y < b.lo.y - kReach || s.p.x > b.hi.x + kReach || s.p.y > b.hi.y + kReach) continue;
            const auto& p = b.h->poly;
            if (in_ring(p, s.p)) {
                best = i, least = -1;
                break;
            }
            for (std::size_t k = 0; k < p.size(); ++k) {
                if (b.sides[k] != Wall::front) continue;
                const V2d a = p[k], d = p[(k + 1) % p.size()] - a;
                const double t = (std::clamp)(dot(s.p - a, d) / (std::max)(1e-6, dot(d, d)), 0.0, 1.0), gap = len(s.p - (a + d * t));
                if (gap < least - 0.01) least = gap, best = i;
            }
        }
        if (best >= 0 && (s.sure >= 1 || v[static_cast<std::size_t>(best)].l->yard <= 0.6)) v[static_cast<std::size_t>(best)].in.push_back(s);
    }
    std::map<std::pair<int, int>, std::vector<V2d>> stands; // by 10 m: what is mapped on the sidewalks, the tables keep off it
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty() || trade_of(n.tags) != Trade::none) continue;
        for (const char* k : {"natural", "amenity", "barrier", "man_made", "advertising", "emergency", "power", "highway", "public_transport"})
            if (!tag(n.tags, k).empty()) {
                const V2d p = fr.to_plane(n.lat, n.lon);
                stands[cell(p, 10)].push_back(p);
                break;
            }
    }
    std::map<std::pair<int, int>, std::vector<V2d>> stops_at; // by 40 m
    for (const auto& s : stops)
        if (!s.start_only && !s.depot) stops_at[cell(s.p)].push_back(s.p);
    const auto near_ = [](const std::map<std::pair<int, int>, std::vector<V2d>>& m, V2d p, double size, double r) {
        const auto c = cell(p, size);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = m.find({c.first + x, c.second + y}); it != m.end())
                    for (const V2d q : it->second)
                        if (len(q - p) < r) return true;
        return false;
    };
    std::atomic<int> n_shops{0}, n_guessed{0}, n_things{0};
    std::array<std::atomic<int>, kTrades> by_trade{};
    std::mutex put_mu;
    parallel(static_cast<int>(v.size()), workers(), job, [&](int bi) {
        Body& b = v[static_cast<std::size_t>(bi)];
        const House& h = *b.h;
        const auto& p = h.poly;
        const bool may_guess = shop_look.guess > 0 && b.in.empty() && b.l->yard <= 0.6 && h.floors >= 3 && hash_of(h.seed, 105) % 1000 < static_cast<unsigned>(shop_look.guess * 1000) && [&] {
            if (h.use == 'o' || h.kind == Built::shed) return false;
            const auto c = cell(b.l->c, 60);
            int n = 0;
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    if (const auto it = dense.find({c.first + x, c.second + y}); it != dense.end()) n += it->second;
            return n < 2;
        }();
        if (b.in.empty() && !may_guess) return;
        b.door = door_level(b.l->h.poly) + (b.l->bare ? h.base : 0.0);
        // the ways in that its photograph shows, in metres of the plane
        TileKey tk;
        fr.tile_of(b.l->c, tk.first, tk.second);
        const double k = fr.scale(tk.second);
        House scaled = h;
        scaled.sides = b.sides;
        for (auto& q : scaled.poly) q = q * k;
        const auto known_doors = openings_of(scaled);
        bool door = false;
        // ---- the walls that can have one ----
        std::vector<ShopWall> walls;
        std::vector<std::size_t> of(p.size(), p.size()); // which of them each of the outline's is
        std::vector<int> rank;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const V2d a = p[i], z = p[(i + 1) % p.size()];
            const double l = len(z - a);
            if (b.sides[i] != Wall::front || l < 2.0 || (i < h.hidden.size() && h.hidden[i] > 0.05)) continue;
            const V2d u = norm(z - a), out = right_of(u);
            ShopWall w;
            w.a = a, w.b = z;
            int good = 0, all = 0, big = 0;
            double from = -1;
            for (double s = 0.25; s < l; s += 0.5, ++all) {
                const V2d q = a + u * s;
                const Beside by = beside(q);
                // (its foot stands 20 cm out: not where the asphalt begins there, nor far from any street, nor before a neighbour)
                bool ok = by.side > 0.75 && by.gap < 9;
                if (ok) {
                    const auto c = at.find(cell(q + out * 0.5, kCell));
                    if (c != at.end())
                        for (const int o : c->second)
                            if (o != bi && in_ring(v[static_cast<std::size_t>(o)].h->poly, q + out * 0.5)) {
                                ok = false;
                                break;
                            }
                }
                good += ok;
                if (by.edge >= 0) big = (std::max)(big, net.edges[static_cast<std::size_t>(by.edge)].cls.rank);
                if (!ok && from < 0) from = s - 0.25;
                if (ok && from >= 0) w.shut.push_back({from, s - 0.25}), from = -1;
            }
            if (from >= 0) w.shut.push_back({from, l});
            if (good < 4) continue;
            const auto before = w.shut;
            double room = l;
            for (const auto& o : known_doors) // (a door stays; a garage too, if there is room beside it)
                if (o.wall == i && o.kind == FrontOpening::door && h.kind != Built::shop) w.shut.push_back({o.s0 / k - 0.15, o.s1 / k + 0.15}), room -= (o.s1 - o.s0) / k + 0.3;
            for (const auto& o : known_doors)
                if (o.wall == i && o.kind == FrontOpening::garage && h.kind != Built::shop && room - (o.s1 - o.s0) / k > 4.5) w.shut.push_back({o.s0 / k - 0.1, o.s1 / k + 0.1}), room -= (o.s1 - o.s0) / k;
            if (room < 3.6) w.shut = before; // (a narrow house: the shop has all of it)
            else door |= w.shut.size() > before.size();
            of[i] = walls.size(), rank.push_back(big), walls.push_back(std::move(w));
        }
        if (walls.empty()) return;
        for (std::size_t i = 0; i < p.size(); ++i) {
            if (of[i] == p.size()) continue;
            const std::size_t j = (i + 1) % p.size(), k_ = (i + p.size() - 1) % p.size();
            if (of[j] < p.size()) walls[of[i]].next = static_cast<int>(of[j]);
            const double l = len(walls[of[i]].b - walls[of[i]].a);
            const V2d u = norm(p[j] - p[i]), before = norm(p[i] - p[k_]), after = norm(p[(j + 1) % p.size()] - p[j]);
            walls[of[i]].cut = l >= 2.0 && l < 5.2 && of[j] < p.size() && of[k_] < p.size() && cross(before, u) > 0.35 && cross(u, after) > 0.35 && len(p[i] - p[k_]) > 4 && len(p[(j + 1) % p.size()] - p[j]) > 4;
        }
        auto list = b.in;
        if (may_guess)
            for (std::size_t i = 0; i < walls.size(); ++i)
                if (rank[i] >= 1 && len(walls[i].b - walls[i].a) >= 5)
                    for (const auto& s : guess_shops(walls[i], shop_look, hash_of(h.seed, 106 + static_cast<int>(i)))) list.push_back(s);
        if (list.empty()) return;
        const auto fronts = place_shops(walls, std::move(list), h.floors + (b.l->more.empty() ? 0 : 6), door);
        // ---- how high, and what is before them ----
        const int n = (std::max)(1, h.floors);
        const double fh = h.height / n;
        const bool glass = h.piece == kBase && (h.tall < 0 || h.height < 24);
        const bool balconies = h.city >= 0 && all_looks()[static_cast<std::size_t>(h.city)].balcony > 0; // (its board under the first one)
        const double tall_ = (std::clamp)(fh * 1.28, 3.2, 4.6); // (tall_fronts.cpp's ground floor)
        const double free_ = h.tall >= 0 && !glass && n > 1 && h.height - tall_ >= 2.5 * (n - 1) ? tall_ + 0.15 : glass ? (std::max)(3.4, fh * 0.92) - 0.37 : n == 1 ? h.height - (h.kind == Built::drawn || h.gable ? 0.25 : 0.0) : (std::clamp)(fh + (balconies ? -0.16 : 0.3), 2.9, 4.2);
        std::vector<ShopAt> made_;
        for (const auto& f : fronts) {
            ShopAt o;
            o.f = f;
            const ShopWall& w = walls[static_cast<std::size_t>(f.wall)];
            o.a = w.a, o.b = w.b;
            const V2d u = norm(w.b - w.a), out = right_of(u);
            const auto ground_at = [&](double s, double d) {
                const V2d q = w.a + u * s + out * d;
                const Beside by = beside(q);
                return by.gap < 0.6 ? by.z + (by.walk ? 0.25 : 0.05) : terrain(q);
            };
            double lo_ = 1e9, hi_ = -1e9;
            o.room = 1e9;
            bool plain = true;
            const double wide = f.s1 - f.s0;
            const int m = (std::max)(2, static_cast<int>(wide / 1.5));
            for (int i = 0; i <= m; ++i) {
                const double s = f.s0 + 0.1 + (wide - 0.2) * i / m;
                const V2d q = w.a + u * s + out * 0.3;
                const Beside by = beside(q);
                const double g = ground_at(s, 0.3);
                lo_ = (std::min)({lo_, g, terrain(q)}), hi_ = (std::max)(hi_, g);
                plain &= by.edge >= 0;
                o.room = (std::min)(o.room, by.walk && by.gap < 8 ? by.side + 0.3 : 0.0);
            }
            o.floor = ground_at((f.s0 + f.s1) * 0.5, 0.3);
            if (hi_ - o.floor > 0.55) o.floor = hi_ - 0.55; // (on a slope: a step up rather than a front sunk into the street)
            o.low = lo_ - o.floor - 0.06;
            if (h.slim || o.room < 1.2) o.room = 0;
            o.high = b.door + free_ - o.floor;
            o.back = beside(w.a + u * ((f.s0 + f.s1) * 0.5) + out * 0.1).gap > 0.6;
            o.above = glass || h.slim ? 0.0 : b.door + h.height - o.floor;
            const ShopParts parts = shop_parts(f, shop_look, o.high);
            if (parts.lintel <= 0) continue;
            o.above = (std::max)(0.0, o.above - parts.top);
            const V2d mid = w.a + u * ((f.s0 + f.s1) * 0.5);
            const bool stop = near_(stops_at, mid, 40, 6 + wide * 0.5);
            if (stop && o.room < 4) o.room = 0; // (a shelter's roof may reach as far as its awning)
            if (plain && !stop && o.room > 0) {
                for (const auto& t : shop_things(f, parts, shop_look, (std::min)(o.room, 6.0))) {
                    const V2d q = w.a + u * (f.s0 + t.s) + out * t.out;
                    if (near_(stands, q, 10, 0.55 + (std::max)(t.half, t.deep)) || (t.kind == ShopThing::table && near_(stops_at, q, 40, 10))) continue;
                    if (const auto c = at.find(cell(q, kCell)); c != at.end() && std::any_of(c->second.begin(), c->second.end(), [&](int i) { return in_ring(v[static_cast<std::size_t>(i)].h->poly, q); })) continue;
                    o.things.push_back({t, ground_at(f.s0 + t.s, t.out)});
                }
                n_things += static_cast<int>(o.things.size());
            }
            if (f.part != ShopFront::side && f.part != ShopFront::entry) ++n_shops, ++by_trade[static_cast<std::size_t>(f.trade)], n_guessed += (f.id >> 62) == 1;
            made_.push_back(std::move(o));
        }
        std::lock_guard<std::mutex> lk(put_mu); // (two pieces of one lot)
        auto& to = b.l->shops;
        to.insert(to.end(), std::make_move_iterator(made_.begin()), std::make_move_iterator(made_.end()));
    });
    for (auto& [k, list] : lots) // (whichever thread came first)
        for (auto& l : list) std::sort(l.shops.begin(), l.shops.end(), [](const ShopAt& a, const ShopAt& b) { return std::tie(a.a.x, a.a.y, a.f.s0) < std::tie(b.a.x, b.a.y, b.f.s0); });
    if (n_shops > 0 && !write_shop_textures(sco_dir / "texture", shop_look)) { // (no pictures: the houses as they were)
        for (auto& [k, list] : lots)
            for (auto& l : list) l.shops.clear();
        return;
    }
    std::string s;
    for (int t = 0; t < kTrades; ++t)
        if (const int q = by_trade[static_cast<std::size_t>(t)]; q) s += (s.empty() ? "" : ", ") + std::to_string(q) + " " + trade_name(static_cast<Trade>(t));
    log::info("routegen: shops: " + std::to_string(n_shops.load()) + " fronts (" + std::to_string(n_guessed.load()) + " where nobody has mapped any), " + std::to_string(n_things.load()) + " things before them, " +
              std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()) + " ms" + (s.empty() ? "" : ": " + s));
}

// A house's, into the mesh its walls are in
void Gen::add_shops(o3d::WritableMesh& m, const Lot& l, V2d c, double k, double z0) const {
    for (const auto& s : l.shops) {
        ShopPlace at;
        at.a = (s.a - c) * k, at.u = norm(s.b - s.a), at.k = k, at.floor = s.floor - z0, at.low = s.low, at.room = s.room, at.above = s.above;
        add_shop(m, s.f, shop_parts(s.f, shop_look, s.high), at, shop_look);
        for (const auto& [t, z] : s.things) add_shop_thing(m, t, s.f, at, shop_look, z - z0);
    }
}

// Where the tables and crates of a tile's houses stand on the sidewalk, and how far each reaches: what comes later keeps off them
std::vector<std::pair<V2d, double>> Gen::shop_feet(const TileKey& k) const {
    std::vector<std::pair<V2d, double>> out;
    const auto it = lots.find(k);
    if (it == lots.end()) return out;
    for (const auto& l : it->second)
        for (const auto& s : l.shops) {
            const V2d u = norm(s.b - s.a), o = right_of(u);
            for (const auto& thing : s.things) out.push_back({s.a + u * (s.f.s0 + thing.first.s) + o * thing.first.out, (std::max)(thing.first.half, thing.first.deep)});
        }
    return out;
}

// Whether a shop covers a stretch of one of its walls (s0, s1: metres of the mesh, as openings_of() has them)
bool Gen::shop_over(const Lot& l, std::size_t wall, double s0, double s1, double k) {
    if (wall >= l.h.poly.size()) return false;
    const V2d a = l.h.poly[wall];
    return std::any_of(l.shops.begin(), l.shops.end(), [&](const ShopAt& s) { return len(s.a - a) < 0.02 && (std::min)(s1 / k, s.f.s1) - (std::max)(s0 / k, s.f.s0) > 0.3; });
}
