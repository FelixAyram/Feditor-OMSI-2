// Part of route_map_gen.cpp: what a street, a railway or a monorail up in the air has round it: the parapets of the railways'
// decks, and the piers under all of them, shared by those that lie side by side (bents.hpp says where and how).

// Which edges of each railway deck have a parapet: those with no other deck, no street's bridge and no platform beside them.
void Gen::plan_rims() {
    std::map<std::pair<int, int>, std::vector<std::pair<DeckAxis, int>>> near_; // by 16 m; whose they are
    const auto add = [&](const DeckAxis& a, int who) { near_[cell(a.p, 16)].push_back({a, who}); };
    bool any = false;
    for (std::size_t t = 0; t < tracks.size(); ++t) {
        auto& r = tracks[t];
        r.rim.assign(r.e.pieces.size(), 0);
        if (is_monorail(r.e.tags)) continue;
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i)
            for (double s = 0; r.in_road[i] == 2 && s < r.e.pieces[i].length; s += 4) {
                const Spot q = spot(r.e, r.e.pieces[i].s0 + s);
                add({q.p, q.d, q.z, kRimOut}, static_cast<int>(t)), any = true;
            }
    }
    if (!any) return;
    for (const auto& k : decks)
        for (double s = -k.len; s <= k.len; s += 4) add({k.p + k.d * s, k.d, k.z, k.half + 0.3}, -1);
    std::vector<std::pair<V2d, V2d>> plats;
    for (const auto& [id, w] : osm.ways)
        if ((tag(w.tags, "railway") == "platform" || tag(w.tags, "railway") == "platform_edge") && std::atoi(tag(w.tags, "layer").c_str()) >= 0)
            for (std::size_t i = 1; i < w.nodes.size(); ++i)
                if (const auto a = osm.nodes.find(w.nodes[i - 1]), b = osm.nodes.find(w.nodes[i]); a != osm.nodes.end() && b != osm.nodes.end())
                    plats.push_back({fr.to_plane(a->second.lat, a->second.lon), fr.to_plane(b->second.lat, b->second.lon)});
    for (std::size_t t = 0; t < tracks.size(); ++t) {
        auto& r = tracks[t];
        if (is_monorail(r.e.tags)) continue;
        for (std::size_t i = 0; i < r.e.pieces.size(); ++i) {
            if (r.in_road[i] != 2) continue;
            const auto& pc = r.e.pieces[i];
            std::vector<DeckAxis> along, others;
            const int n = (std::max)(1, static_cast<int>(std::ceil(pc.length / 4)));
            for (int k = 0; k <= n; ++k) {
                const Spot q = spot(r.e, pc.s0 + (std::min)(pc.length * k / n, pc.length - 1e-6));
                along.push_back({q.p, q.d, q.z, kRimOut});
            }
            std::set<std::pair<int, int>> seen;
            for (const auto& a : along)
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto c = cell(a.p, 16); seen.insert({c.first + x, c.second + y}).second)
                            if (const auto it = near_.find({c.first + x, c.second + y}); it != near_.end())
                                for (const auto& [q, who] : it->second)
                                    if (who != static_cast<int>(t)) others.push_back(q);
            int free_ = free_sides(along, others);
            for (const auto& a : along)
                for (const auto& [u, v] : plats)
                    for (const int s : {-1, 1})
                        if (seg_dist(a.p + right_of(a.d) * (s * 2.6), u, v) < 2.0) free_ &= s < 0 ? ~1 : ~2;
            r.rim[i] = static_cast<char>(free_);
        }
    }
}

// The houses as they are built, and the stations with a model of their own.
bool Gen::in_house(V2d p) const {
    const auto it = house_at.find(cell(p, 20));
    if (it != house_at.end() && std::any_of(it->second.begin(), it->second.end(), [&](const std::vector<V2d>* r) { return in_ring(*r, p); })) return true;
    const int a = area_at(p, 1u);
    if (a < 0 || static_cast<std::size_t>(a) >= area_out.size() || area_out[static_cast<std::size_t>(a)] != 2) return false;
    const auto& t = *areas[static_cast<std::size_t>(a)].tags;
    return tag(t, "building") == "train_station" || tag(t, "amenity") == "bus_station";
}

void Gen::plan_bents() {
    // --- the decks
    std::vector<CarriedDeck> v;
    std::vector<std::pair<V2d, std::pair<V2d, double>>> rims; // the ends of the parapets: where, along, how high
    const auto sample = [&](const Edge& e, Carry kind, double lo, double hi, double deep, auto&& open) {
        CarriedDeck c;
        c.kind = kind, c.lo = lo, c.hi = hi, c.deep = deep;
        const int n = (std::max)(1, static_cast<int>(std::lround(e.length / 2)));
        c.step = e.length / n;
        bool any = false;
        for (int i = 0; i <= n; ++i) {
            const double s = (std::clamp)(c.step * i, 0.01, (std::max)(0.01, e.length - 0.01));
            const Spot q = spot(e, s);
            c.at.push_back({q.p, q.d, q.z, open(q, s)});
            any = any || c.at.back().open;
        }
        if (any && c.at.size() > 2) v.push_back(std::move(c));
    };
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const auto& e = net.edges[i];
        if (e.inner || e.pieces.empty() || no_pillars.count(static_cast<int>(i)) || std::none_of(e.pieces.begin(), e.pieces.end(), [](const Piece& p) { return p.kind == 1; })) continue;
        const double r = e.cls.road_half() + 0.22; // (as write_road has them: out to its parapets)
        const auto side = [&](int dm) { return dm > 0 ? 0.1 * dm : 0.35; };
        sample(e, Carry::street, -r - side(e.cls.side_l_dm), r + side(e.cls.side_r_dm), 0.9, [](const Spot& q, double) { return q.kind == 1; });
    }
    std::map<std::pair<int, int>, std::vector<DeckAxis>> towers; // by 40 m: the streets' bridges that have those
    for (const int i : no_pillars) {
        const auto& e = net.edges[static_cast<std::size_t>(i)];
        for (double s = 0; s < e.length; s += 6)
            if (const Spot q = spot(e, s); q.kind == 1) towers[cell(q.p)].push_back({q.p, q.d, q.z, e.cls.half()});
    }
    const auto held = [&](const Spot& q) {
        const auto c = cell(q.p);
        for (int x = -1; x <= 1 && !towers.empty(); ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = towers.find({c.first + x, c.second + y}); it != towers.end() && std::any_of(it->second.begin(), it->second.end(), [&](const DeckAxis& b) { return held_by({q.p, q.d, q.z, 2.7}, b); })) return true;
        return false;
    };
    for (const auto& r : surface()) {
        if (r.e.pieces.empty()) continue;
        const bool beam = is_monorail(r.e.tags);
        if (!beam && std::none_of(r.in_road.begin(), r.in_road.end(), [](char c) { return c == 2; })) continue;
        const auto piece = [&](double s) {
            std::size_t k = 0;
            while (k + 1 < r.e.pieces.size() && r.e.pieces[k + 1].s0 <= s) ++k;
            return k;
        };
        sample(r.e, beam ? Carry::beam : Carry::rail, beam ? -0.43 : -2.15, beam ? 0.43 : 2.15, beam ? kBeamDeep : 0.95,
               [&](const Spot& q, double s) { return (beam ? !passage_at(q.p) : r.in_road[piece(s)] == 2) && !held(q); });
        for (std::size_t i = 0; i < r.rim.size(); ++i)
            for (const int bit : {1, 2}) {
                if (!(r.rim[i] & bit)) continue;
                const auto end = [&](double s) {
                    const Spot q = spot(r.e, s);
                    rims.push_back({q.p + right_of(q.d) * ((bit == 1 ? -1 : 1) * (kRimOut - 0.11)), {q.d, q.z}});
                };
                if (i == 0 || !(r.rim[i - 1] & bit)) end(r.e.pieces[i].s0 + 0.01);
                if (i + 1 == r.rim.size() || !(r.rim[i + 1] & bit)) end(r.e.pieces[i].s0 + r.e.pieces[i].length - 0.01);
            }
    }
    if (v.empty()) return;
    std::error_code ec;
    if (!fs::exists(sco_dir / "texture" / "f4_hormigon.bmp", ec)) (void)write_concrete(sco_dir / "texture");
    // --- what is under them
    for (const auto& [k, l] : lots)
        for (const auto& q : l) {
            if (q.h.poly.size() < 3) continue;
            V2d lo = q.h.poly[0], hi = lo;
            for (const V2d p : q.h.poly) lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y)};
            const auto a = cell(lo, 20), b = cell(hi, 20);
            for (int x = a.first; x <= b.first; ++x)
                for (int y = a.second; y <= b.second; ++y) house_at[{x, y}].push_back(&q.h.poly);
        }
    std::map<std::pair<int, int>, std::vector<V2d>> halts; // by 40 m: where people wait and get on
    for (const auto& s : stops) halts[cell(s.p)].push_back(s.p);
    std::map<std::pair<int, int>, std::vector<DeckAxis>> under; // by 16 m: the tracks up in the air, with room for their trains
    for (const auto& c : v)
        for (std::size_t i = 0; c.kind != Carry::street && i < c.at.size(); i += 2)
            if (const auto& q = c.at[i]; q.open) under[cell(q.p, 16)].push_back({q.p, q.d, q.z, c.kind == Carry::beam ? 1.7 : 2.8});
    const auto at_zebra = [this](V2d p, const Rs& r) { // where people wait to cross that street, or on their way over
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = zebra_grid.find({c.first + a, c.second + b}); it != zebra_grid.end())
                    for (const int i : it->second)
                        if (const V2d q = p - zebras[static_cast<std::size_t>(i)].p; std::fabs(dot(r.d, q)) < 3 && std::fabs(cross(r.d, q)) < r.road + 3) return true;
        return false;
    };
    // where the lamps and the lights stand, as the corners' poles know them: by 8 m, how high
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, double>>> posts;
    for (const Edge& e : net.edges) {
        if (e.inner || e.pieces.empty()) continue;
        const auto post = [&](double s, double side, double out) {
            const Spot q = spot(e, s);
            const V2d p = q.p + right_of(q.d) * (side * (e.cls.road_half() + out));
            posts[cell(p, 8)].push_back({p, q.z});
        };
        if (opt.lamps)
            for (const LampSpot& l : lamps_of(e)) post(l.s, l.side, l.out);
        for (const auto& [ci, end, way] : {std::tuple{e.a, 0.0, 1.0}, std::tuple{e.b, e.length, -1.0}})
            if (opt.signals && ci >= 0 && net.clusters[static_cast<std::size_t>(ci)].signals)
                for (const double side : {-1.0, 1.0}) post((std::clamp)(end + way * 0.5, 0.0, e.length), side, 0.5);
    }
    BentSite site;
    site.ground = [this](V2d p) { return terrain(p); };
    site.beneath = [this, &halts, &under, &at_zebra, &posts](V2d p, double z) {
        Beneath o;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second) {
                        const auto& r = rs[static_cast<std::size_t>(i)];
                        if (r.z > z - 1) continue; // (the deck itself, and what lies as high)
                        double d = len(p - r.p);
                        if (const auto j = static_cast<std::size_t>(i) + 1; j < rs.size() && rs[j].edge == r.edge && rs[j].lv == r.lv && len(rs[j].p - r.p) < 7) d = seg_dist(p, r.p, rs[j].p);
                        o.asphalt = (std::min)(o.asphalt, d - r.road), o.paved = (std::min)(o.paved, d - r.half);
                        if (d < r.road && r.edge >= -1) o.road = (std::max)(o.road, r.z + 0.1);
                        if (!o.kept && r.edge >= 0 && d < r.road + 3) o.kept = at_zebra(p, r);
                    }
        const auto n = cell(p, 16);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = under.find({n.first + a, n.second + b}); it != under.end())
                    for (const auto& q : it->second)
                        if (q.z < z - 1 && std::fabs(dot(q.d, p - q.p)) < 3) o.asphalt = (std::min)(o.asphalt, std::fabs(cross(q.d, p - q.p)) - q.half);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = halts.find({c.first + a, c.second + b}); it != halts.end()) o.kept = o.kept || std::any_of(it->second.begin(), it->second.end(), [&](V2d q) { return len(q - p) < 6; });
        const auto m = cell(p, 8);
        for (int a = -1; a <= 1 && !o.kept; ++a) // (asked for a column's middle and its corners; a lamp up on the deck is none of its business)
            for (int b = -1; b <= 1 && !o.kept; ++b)
                if (const auto it = posts.find({m.first + a, m.second + b}); it != posts.end()) o.kept = std::any_of(it->second.begin(), it->second.end(), [&](const auto& q) { return q.second < z - 1 && len(q.first - p) < 1.0; });
        if (!o.kept && o.asphalt > 0 && plat_gap(p) < 0.5) o.kept = true; // (a railway platform)
        if (o.asphalt > 0 && in_house(p)) o.asphalt = o.paved = -1;
        return o;
    };
    BentCount n;
    const auto t0 = std::chrono::steady_clock::now();
    for (auto& b : shared_bents(v, site, &n)) {
        TileKey k;
        fr.tile_of(b.p, k.first, k.second);
        carried[k].bents.push_back(std::move(b));
    }
    for (const auto& w : deck_walls(v, site)) {
        TileKey k;
        fr.tile_of((w.a + w.b) * 0.5, k.first, k.second);
        carried[k].walls.push_back(w);
    }
    std::vector<V2d> at;
    for (const auto& r : rims) at.push_back(r.first);
    for (const auto i : lone_ends(at)) {
        TileKey k;
        fr.tile_of(at[i], k.first, k.second);
        carried[k].posts.push_back({at[i], rims[i].second});
    }
    // --- where a tree would grow through one, or into a pier
    for (const auto& [k, c] : carried)
        for (const auto& b : c.bents)
            for (const auto& f : b.feet) {
                const V2d p = b.p + right_of(b.d) * f.x;
                TileKey t;
                fr.tile_of(p, t.first, t.second);
                deck_keep[t].push_back({p, 2.6});
            }
    for (const auto& c : v) {
        if (c.kind == Carry::street) continue; // (nothing grows on a street's own places)
        const int by = (std::max)(1, static_cast<int>(3 / c.step));
        for (std::size_t i = 0; i < c.at.size(); i += static_cast<std::size_t>(by)) {
            const auto& q = c.at[i];
            if (!q.open || q.z - c.deep - terrain(q.p) > 15) continue;
            TileKey t;
            fr.tile_of(q.p, t.first, t.second);
            deck_keep[t].push_back({q.p, c.kind == Carry::beam ? 2.6 : 4.6});
        }
    }
    log::info("routegen: piers: " + std::to_string(n.tee) + " with one column, " + std::to_string(n.more) + " with more, " + std::to_string(n.frame) + " frames, " + std::to_string(n.none) + " with no room, for " +
              std::to_string(v.size()) + " decks; " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
}

// The piers of a tile, those of each 64 m in one object.
void Gen::add_pillars(map::MapTileData& t) {
    std::call_once(bents_once, [&] { plan_bents(); }); // (after the houses: none stands in one)
    const TileKey tk{t.grid_x, t.grid_y};
    const auto it = carried.find(tk);
    if (it == carried.end()) return;
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double k = fr.scale(tk.second);
    struct Cell {
        o3d::WritableMesh m;
        V2d c;
        double z = 0;
    };
    std::map<std::pair<int, int>, Cell> cells;
    const auto draw = [&](V2d p, double z, auto&& what) {
        const std::pair<int, int> q{static_cast<int>((p.x - org.x) / 64.0), static_cast<int>((p.y - org.y) / 64.0)};
        auto& c = cells[q];
        if (c.m.materials.empty()) concrete_material(c.m), c.c = org + V2d{(q.first + 0.5) * 64.0, (q.second + 0.5) * 64.0}, c.z = z;
        what(c.m, [mid = c.c, z0 = c.z, k](V2d a, double za) { return decor::V3{(a.x - mid.x) * k, (a.y - mid.y) * k, za - z0}; });
    };
    for (const auto& b : it->second.bents) draw(b.p, b.top, [&](o3d::WritableMesh& m, const BentMap& to) { draw_bent(m, b, to); });
    for (const auto& w : it->second.walls) draw((w.a + w.b) * 0.5, w.za, [&](o3d::WritableMesh& m, const BentMap& to) { draw_wall(m, w, to); });
    for (const auto& [p, dz] : it->second.posts) draw(p, dz.second, [&, at = p, d = dz.first, z = dz.second](o3d::WritableMesh& m, const BentMap& to) { draw_rim_post(m, at, d, z, to); });
    for (auto& [q, c] : cells) {
        // (via_: what the trees and the squares' things know as a cell of many, not as something at its middle)
        const std::string stem = "via_pila_" + std::to_string(tk.first) + "_" + std::to_string(tk.second) + "_" + std::to_string(q.first) + "_" + std::to_string(q.second);
        if (!decor::write(sco_dir, stem, std::move(c.m), true)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), c.c, c.z, 0, {}, 0, true);
    }
}
