// Part of route_map_gen.cpp: what there is to look at beyond the streets (decor_shapes.hpp): great bridges, stations,
// landmarks where OpenStreetMap has them, and the country that goes on past the map's edge.

namespace {
double number_in(const std::string& t) { return std::atof(t.c_str()); }
const char* kFarStem = "fondo_";
} // namespace

// The country round the map: its own question, asked while the streets are worked out. Without an answer the map is made all the same.
void Gen::fetch_decor() {
    if (opt.decor <= 0 || cross_only || part || far_.valid()) return;
    std::map<std::pair<int, int>, Box> parts; // by some 6 km: a long line is not one great box
    for (const auto& k : tiles) {
        const V2d o = fr.tile_origin(k.first, k.second);
        Box b;
        fr.to_latlon(o, b.s, b.w);
        fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.n, b.e);
        const auto [it, fresh] = parts.try_emplace({down(k.first, 20), down(k.second, 20)}, b);
        if (!fresh) it->second = {(std::min)(it->second.s, b.s), (std::min)(it->second.w, b.w), (std::max)(it->second.n, b.n), (std::max)(it->second.e, b.e)};
    }
    std::vector<Box> boxes;
    for (const auto& [c, b] : parts) boxes.push_back(b);
    const std::vector<std::string> walls = barrier_questions(); // (route_map_gen_edges.inc.cpp)
    const double ring = (far_rings() + 0.5) * fr.tile_span();
    const fs::path cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;
    const bool houses = opt.buildings, whole = !adding, trees_too = opt.trees;
    far_ = std::async(std::launch::async, [boxes, walls, ring, cache, houses, whole, trees_too, stop = far_stop, &job = job] {
        const auto t0 = std::chrono::steady_clock::now();
        auto f = std::make_unique<Far>();
        const auto wider = [](Box b, double m) {
            const double la = m / 111000.0, lo = la / (std::max)(0.2, std::cos((b.s + b.n) * 0.5 * kPi / 180));
            return Box{b.s - la, b.w - lo, b.n + la, b.e + lo};
        };
        std::error_code ec;
        std::future<void> leaves_there; // (the woods out there, coarse: beside the rest)
        if (whole && trees_too) {
            std::vector<Box> all;
            for (const auto& b : boxes) all.push_back(wider(b, ring));
            leaves_there = std::async(std::launch::async, [all, cache, stop, t0, &job, to = &f->leaves] {
                std::string why;
                if (!to->load(all, true, cache, [&] { return job.cancelled() || *stop || std::chrono::steady_clock::now() - t0 > std::chrono::seconds(90); }, why)) log::warn("routegen: leaves past the edge: " + why);
            });
        }
        for (const auto& b0 : boxes) {
            if (job.cancelled() || *stop) return f;
            const auto text = [](const Box& b) {
                char bb[128];
                std::snprintf(bb, sizeof(bb), "(%.4f,%.4f,%.4f,%.4f)", b.s, b.w, b.n, b.e);
                return std::string(bb);
            };
            const std::string x = text(wider(b0, ring)), y = text(wider(b0, 3000));
            std::string ask = "nw[man_made~\"^(bridge|lighthouse|chimney|water_tower|silo|storage_tank|crane|obelisk|gasometer)$\"]" + x + ";way[\"bridge:structure\"]" + x + ";node[\"bridge:support\"]" + x +
                              ";nw[power=generator][\"generator:source\"=wind]" + y + ";node[power=tower]" + x + ";way[power=line]" + x + ";way[railway=platform]" + x + ";nw[railway~\"^(station|halt)$\"]" + x + ";node[railway=stop]" + x + ";way[public_transport=platform][train=yes]" + x + ";rel[type=multipolygon][railway=platform]" + x +
                              ";nw[attraction=big_wheel]" + y + ";nw[historic~\"^(monument|memorial|castle|triumphal_arch)$\"][height]" + x + ";node[amenity~\"^(post_box|telephone)$\"]" + x + ";way[building=roof]" + x +
                              ";nw[man_made~\"^(lighthouse|chimney|water_tower|obelisk)$\"][height]" + y + ";nw[\"tower:type\"=cooling]" + y + ";nw[man_made=cooling_tower]" + y + ";node[highway=street_lamp][lamp_type=floodlight]" + x + ";";
            ask += "node[railway~\"^(level_crossing|subway_entrance|train_station_entrance)$\"]" + x + ";"; // (route_map_gen_steps.inc.cpp)
            ask += "nw[amenity=fuel]" + x + ";"; // (route_map_gen_fuel.inc.cpp)
            ask += "way[amenity=hospital]" + x + ";way[industrial~\"^(logistics|warehouse|distribution|shipyard)$\"]" + x + ";node[barrier=toll_booth]" + x + ";"; // (what stands in their yards)
            if (whole)
                ask += "way[natural~\"^(wood|water|scrub|coastline|beach|sand|heath)$\"]" + x + ";way[landuse~\"^(forest|farmland|meadow|orchard|vineyard|reservoir|residential|industrial|commercial|retail)$\"]" + x +
                       ";rel[type=multipolygon][natural~\"^(water|wood)$\"]" + x + "(if:count_members()<120);rel[type=multipolygon][landuse=forest]" + x + "(if:count_members()<80);";
            char fn[64];
            std::snprintf(fn, sizeof(fn), "far_%016zx.json", std::hash<std::string>{}(ask + "1"));
            const fs::path file = cache / fn;
            std::string t;
            OsmData d;
            const auto kept = [&] {
                std::ifstream in(file, std::ios::binary);
                t.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                if (!t.empty() && !parse_osm_json(t, d)) t.clear(), d = {};
            };
            const bool have = fs::exists(file, ec);
            if (have && !osm_stale(file)) kept();
            if (t.empty()) {
                std::string err;
                t = overpass_raced("[out:json][timeout:90];(" + ask + ")->.a;.a out body;.a >;out skel qt;", err, &job, 2);
                if (!t.empty() && parse_osm_json(t, d)) std::ofstream(file, std::ios::binary | std::ios::trunc).write(t.data(), static_cast<std::streamsize>(t.size()));
                else if (t.clear(), d = {}; have) kept();
                if (t.empty()) f->lacking = true, log::warn("routegen: decoration: " + err);
            }
            for (auto& [id, n] : d.nodes) {
                auto& o = f->osm.nodes[id];
                o.lat = n.lat, o.lon = n.lon;
                if (!n.tags.empty()) o.tags = std::move(n.tags);
            }
            for (auto& [id, w] : d.ways) f->osm.ways[id] = std::move(w);
            for (auto& [id, r] : d.rels) f->osm.rels[id] = std::move(r);
        }
        fetch_barriers(walls, cache, job, *stop, f->lacking, f->edges);
        if (houses && whole) {
            std::vector<Box> all;
            for (const auto& b : boxes) all.push_back(wider(b, ring));
            std::string why;
            const auto quit = [&job, stop] { return job.cancelled() || *stop; };
            std::vector<Footprint> atlas;
            auto far_away = std::async(std::launch::async, [&] { std::string e; return load_atlas(all, cache, quit, atlas, e); });
            (void)load_footprints(all, cache, quit, f->prints, why);
            if (far_away.get() && !quit()) (void)add_atlas(f->prints, std::move(atlas));
        }
        if (!job.cancelled() && !*stop) { // what the ground is where OpenStreetMap says nothing
            std::vector<Box> all;
            for (const auto& b : boxes) all.push_back(wider(b, whole ? ring : 0));
            std::string why;
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60); // (the map does not wait for it any longer)
            if (!load_land_cover(all, cache, [&job, stop] { return job.cancelled() || *stop; }, f->land, why, [until] { return std::chrono::steady_clock::now() > until; })) log::warn("routegen: land cover: " + why);
        }
        if (leaves_there.valid()) leaves_there.get();
        log::info("routegen: decoration: data in " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
        return f;
    });
}

int Gen::far_rings() const { return opt.decor >= 2 ? 5 : 3; }

namespace {
struct FarArea {
    std::vector<V2d> p;
    std::vector<std::vector<V2d>> holes;
    V2d lo, hi;
    decor::Picture what = decor::kTown;
    int rank = 0; // water over a wood over a field over a town
};
bool ring_has(const std::vector<V2d>& p, V2d q) {
    bool in = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}
// Land the satellite's map tells of, as the country past the edge is drawn. kPlain: bare rock.
decor::Picture far_look(Land l, decor::Picture unknown) {
    switch (l) {
    case Land::forest: return decor::kCrown;
    case Land::crop: return decor::kField;
    case Land::urban: return decor::kTown;
    case Land::sand: return decor::kBeach;
    case Land::barren: case Land::rock: case Land::snow: return decor::kPlain;
    case Land::shrub: case Land::grass: case Land::wetland: return decor::kGrass;
    default: return unknown;
    }
}
// A piece of it, a to d against the clock from its south-west: in one, or where a wood, a shore, the houses end in it in
// n x n, on the very same two triangles. Without that a river is a stair with steps of 90 m.
template <class F> void far_ground(o3d::WritableMesh& m, const std::array<decor::V3, 4>& c, decor::Picture what, int n, F&& look) {
    const auto lay = [&](const decor::V3& p, const decor::V3& q, const decor::V3& r, const decor::V3& s, decor::Picture k) {
        k == decor::kPlain ? decor::quad(m, p, q, r, s, decor::kConcrete) : decor::ground(m, p, q, r, s, k);
    };
    std::array<decor::Picture, 25> k{};
    bool same = true;
    for (int i = 0; i < n * n; ++i) k[static_cast<std::size_t>(i)] = look((i % n + 0.5) / n, (i / n + 0.5) / n), same &= k[static_cast<std::size_t>(i)] == what;
    if (same) return lay(c[0], c[1], c[2], c[3], what);
    const auto at = [&](int x, int y) { // (split from its south-west corner to its north-east one)
        const double s = static_cast<double>(x) / n, t = static_cast<double>(y) / n;
        const auto z = [&](double a, double b, double e, double d) { return s > t ? a + (b - a) * s + (e - b) * t : a + (d - a) * t + (e - d) * s; };
        return decor::V3{z(c[0].x, c[1].x, c[2].x, c[3].x), z(c[0].y, c[1].y, c[2].y, c[3].y), z(c[0].z, c[1].z, c[2].z, c[3].z)};
    };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n;) {
            int e = x + 1; // (alike side by side: one piece, unless it would leave the triangles)
            const auto w = k[static_cast<std::size_t>(y * n + x)];
            while (e < n && k[static_cast<std::size_t>(y * n + e)] == w && (x > y || e < y)) ++e;
            lay(at(x, y), at(e, y), at(e, y + 1), at(x, y + 1), w);
            x = e;
        }
}
} // namespace

// All of it worked out once, before the tiles are made: what goes on each of them.
void Gen::plan_decor() {
    plan_stations();
    if (!far_.valid() && !far_got) return plan_fuel(nullptr);
    job.set(tr_lit("Decorando los alrededores"));
    const auto t0 = std::chrono::steady_clock::now();
    const Far* const told_ = far_data();
    if (!told_ || job.cancelled()) return;
    land_cover = std::move(far_got->land); // (told_ is that one, but const: it would be copied)
    far_lacking = told_->lacking;
    edge_osm = std::move(far_got->edges);
    if (told_->lacking) job.note(tr_lit("OpenStreetMap no respondió por la decoración: puede faltar algún puente, monumento o fondo."));
    const OsmData& w = told_->osm;
    for (const auto& [id, n] : w.nodes)
        if (tag(n.tags, "railway") == "level_crossing") crossing_notes.push_back({fr.to_plane(n.lat, n.lon), n.tags});
        else if (walks::entrance(n.tags)) ways_down.push_back(fr.to_plane(n.lat, n.lon));
    plan_fuel(&w);
    const double span = fr.tile_span();
    const auto tile_at = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        return k;
    };
    const auto mid_of = [&](TileKey k) { return fr.tile_origin(k.first, k.second) + V2d{span * 0.5, span * 0.5}; };
    // the map's tile nearest to a place outside
    const auto owner = [&](TileKey k, int reach, TileKey& own) {
        double best = 1e18;
        for (int x = -reach; x <= reach; ++x)
            for (int y = -reach; y <= reach; ++y)
                if (const TileKey q{k.first + x, k.second + y}; tile_order.count(q))
                    if (const double d = std::hypot(x, y) + 0.001 * (x + 0.37 * y); d < best) best = d, own = q;
        return best < 1e17;
    };
    const auto points = [&](const OWay& o) {
        std::vector<V2d> p;
        for (const auto id : o.nodes)
            if (const auto it = w.nodes.find(id); it != w.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
        return p;
    };
    const auto closed = [](const OWay& o) { return o.nodes.size() > 3 && o.nodes.front() == o.nodes.back(); };
    const auto middle = [](const std::vector<V2d>& p) {
        V2d c{};
        for (const auto& q : p) c = c + q * (1.0 / static_cast<double>(p.size()));
        return c;
    };
    std::vector<const OWay*> ways; // (in the same order every time)
    for (const auto& [id, o] : w.ways) ways.push_back(&o);
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    std::vector<std::pair<std::int64_t, const ONode*>> dots;
    for (const auto& [id, n] : w.nodes)
        if (!n.tags.empty()) dots.push_back({id, &n});
    std::sort(dots.begin(), dots.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

    // ---- what is one with the map's tiles: one model for each, at the tile's middle, its heights the world's
    std::map<TileKey, o3d::WritableMesh> on_tile;
    const auto scale_at = [&](TileKey k) { return fr.scale(k.second); };
    const auto mesh_for = [&](V2d p, V2d& mid) -> o3d::WritableMesh* {
        TileKey own = tile_at(p);
        if (!tile_order.count(own) && !owner(own, 4, own)) return nullptr;
        mid = mid_of(own);
        auto& m = on_tile[own];
        decor::begin(m);
        return &m;
    };

    // ---- bridges ----
    struct Area2 {
        std::vector<V2d> p;
        const Tags* tags;
    };
    std::vector<Area2> decks;
    std::vector<std::pair<V2d, std::string>> supports;
    for (const OWay* o : ways)
        if (closed(*o) && tag(o->tags, "man_made") == "bridge") decks.push_back({points(*o), &o->tags});
    for (const auto& [id, n] : dots)
        if (const auto& s = tag(n->tags, "bridge:support"); !s.empty()) supports.push_back({fr.to_plane(n->lat, n->lon), s});
    struct Bit { // a stretch of a street or a railway up on one
        std::vector<Spot> s;
        double half;
        const Tags* tags;
        const Area2* deck = nullptr;
        decor::Bridge kind;
        int group = -1;
        int edge = -1;
    };
    std::vector<Bit> bits;
    const auto cut_bits = [&](const Edge& e, int index) {
        if (e.pieces.empty() || e.inner) return;
        Bit cur;
        const auto done = [&] {
            if (cur.s.size() >= 3) {
                const V2d c = cur.s[cur.s.size() / 2].p;
                for (const auto& a : decks)
                    if (a.p.size() > 2 && ring_has(a.p, c)) cur.deck = &a;
                const auto told = [](const Tags& t) {
                    const auto& s = tag(t, "bridge:structure");
                    return s.empty() ? tag(t, "bridge") : s;
                };
                cur.kind = decor::bridge_of(told(e.tags));
                if (cur.kind == decor::Bridge::none && cur.deck) cur.kind = decor::bridge_of(told(*cur.deck->tags));
                if (cur.kind == decor::Bridge::none)
                    if (const auto it = w.ways.find(e.way); it != w.ways.end()) cur.kind = decor::bridge_of(told(it->second.tags));
                if (cur.kind != decor::Bridge::none) bits.push_back(cur);
            }
            cur.s.clear();
        };
        for (double q = 0;; q += 5) {
            const bool end = q >= e.length;
            const Spot s = spot(e, (std::min)(q, e.length));
            if (s.kind == 1 || (e.bridge && s.kind == 2)) {
                cur.half = e.cls.half(), cur.tags = &e.tags, cur.edge = index;
                cur.s.push_back(s);
            } else done();
            if (end) break;
        }
        done();
    };
    for (std::size_t i = 0; i < net.edges.size(); ++i) cut_bits(net.edges[i], static_cast<int>(i));
    // the stretches of one bridge: one after the other, or side by side
    int groups = 0;
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (bits[i].group >= 0) continue;
        std::vector<std::size_t> todo{i};
        bits[i].group = groups;
        while (!todo.empty()) {
            const Bit a = bits[todo.back()];
            todo.pop_back();
            for (std::size_t j = 0; j < bits.size(); ++j) {
                Bit& b = bits[j];
                if (b.group >= 0 || b.kind != a.kind) continue;
                bool one = a.deck && a.deck == b.deck;
                const V2d da = a.s[a.s.size() / 2].d, db = b.s[b.s.size() / 2].d;
                if (!one && std::fabs(dot(da, db)) > 0.8)
                    for (std::size_t x = 0; x < a.s.size() && !one; x += a.s.size() / 40 + 1)
                        for (const std::size_t y : {std::size_t{0}, b.s.size() / 2, b.s.size() - 1}) one = one || len(a.s[x].p - b.s[y].p) < a.half + b.half + 9;
                if (one) b.group = groups, todo.push_back(j);
            }
        }
        ++groups;
    }
    int n_bridges = 0;
    std::map<int, double> reach; // how long each is
    for (const auto& b : bits)
        for (const auto& c : bits)
            if (b.group == c.group) reach[b.group] = (std::max)({reach[b.group], len(b.s.front().p - c.s.back().p), len(b.s.front().p - c.s.front().p), len(b.s.back().p - c.s.back().p)});
    for (int g = 0; g < groups; ++g) {
        std::vector<const Bit*> of;
        for (const auto& b : bits)
            if (b.group == g) of.push_back(&b);
        // its axis: between its two ends
        V2d a = of[0]->s[0].p, z = a;
        for (int k = 0; k < 3; ++k) {
            V2d f = a;
            for (const auto* b : of)
                for (const auto& s : b->s)
                    if (len(s.p - a) > len(f - a)) f = s.p;
            z = a, a = f;
        }
        const double k = scale_at(tile_at(a)), L = len(z - a);
        if (L * k < 24) continue;
        // (a short stretch by itself beside a far longer one of the same kind: its way up, not another bridge)
        bool ramp = false;
        for (const auto& b : bits)
            if (b.group != g && b.kind == of[0]->kind && len(b.s[b.s.size() / 2].p - a) * k < 3000)
                if (const auto it = reach.find(b.group); it != reach.end()) ramp = ramp || it->second > L * 3;
        if (ramp && (of[0]->kind == decor::Bridge::suspension || of[0]->kind == decor::Bridge::stayed)) continue;
        const V2d u = (z - a) * (1 / L), r = right_of(u);
        const int n = (std::max)(3, static_cast<int>(L / 6));
        struct Slot {
            double lo = 1e18, hi = -1e18, z = 0;
            int m = 0;
        };
        std::vector<Slot> slot(static_cast<std::size_t>(n + 1));
        for (const auto* b : of)
            for (const auto& s : b->s) {
                auto& q = slot[static_cast<std::size_t>((std::clamp)(static_cast<int>(std::lround(dot(s.p - a, u) / L * n)), 0, n))];
                const double v = dot(s.p - a, r);
                q.lo = (std::min)(q.lo, v - b->half), q.hi = (std::max)(q.hi, v + b->half), q.z += s.z, ++q.m;
            }
        std::vector<decor::Deck> way;
        for (int i = 0; i <= n; ++i) {
            const auto& q = slot[static_cast<std::size_t>(i)];
            if (!q.m) continue;
            const V2d p = a + u * (L * i / n) + r * ((q.lo + q.hi) / 2);
            decor::Deck d;
            d.p = {p.x, p.y, q.z / q.m}, d.right = r, d.half = (q.hi - q.lo) / 2 * k;
            d.under = (std::min)(terrain(p), d.p.z - 1.5);
            double lv = 0;
            if (water_level(p, lv)) d.under = (std::min)(d.under, lv - 2);
            way.push_back(d);
        }
        if (way.size() < 3) continue;
        const double wide = [&] { // (the widest of it: its sides are straight)
            double m = 0;
            for (const auto& d : way) m = (std::max)(m, d.half);
            return m;
        }();
        const auto whole = way;
        for (std::size_t i = 0; i < way.size(); ++i) { // (its middle without steps, where a second carriageway begins)
            double x = 0, y = 0, m = 0;
            for (std::size_t j = i > 4 ? i - 4 : 0; j < (std::min)(way.size(), i + 5); ++j) x += whole[j].p.x, y += whole[j].p.y, m += 1;
            if (i > 0 && i + 1 < way.size()) way[i].p.x = x / m, way[i].p.y = y / m;
            way[i].half = (std::min)(wide, way[i].half + len(V2d{whole[i].p.x - way[i].p.x, whole[i].p.y - way[i].p.y}) * k);
            double most = way[i].half;
            for (std::size_t j = i > 6 ? i - 6 : 0; j < (std::min)(way.size(), i + 7); ++j) most = (std::max)(most, whole[j].half);
            way[i].half = most;
            if (i > 0) way[i].s = way[i - 1].s + std::hypot(way[i].p.x - way[i - 1].p.x, way[i].p.y - way[i - 1].p.y) * k;
        }
        decor::BridgeLook look;
        look.kind = of[0]->kind;
        std::string colour, name;
        for (const auto* b : of)
            for (const Tags* t : {b->tags, b->deck ? b->deck->tags : nullptr}) {
                if (!t) continue;
                if (colour.empty()) colour = tag(*t, "colour");
                if (name.empty()) name = tag(*t, "bridge:name");
                if (name.empty()) name = tag(*t, "name");
            }
        look.paint = decor::paint_of(colour, name.find("Golden Gate") != std::string::npos ? decor::kOrange : look.kind == decor::Bridge::suspension ? decor::kSteel
                                             : look.kind == decor::Bridge::stayed ? decor::kWhite : decor::kGreen);
        for (const auto& [p, what] : supports)
            if (what == "pylon" || what == "tower") {
                const double s = dot(p - a, u), v = dot(p - a, r);
                if (s > 0 && s < L && std::fabs(v) * k < 60) look.towers.push_back(s * k);
            }
        // (from here on in metres round its first end, as the models are)
        const auto metres = [&](decor::V3 p) { return decor::V3{(p.x - a.x) * k, (p.y - a.y) * k, p.z}; };
        for (auto& d : way) d.p = metres(d.p);
        o3d::WritableMesh spare;
        decor::draw_bridge(way, look, [&](decor::V3& c) -> o3d::WritableMesh& {
            V2d m;
            auto* to = mesh_for(a + V2d{c.x, c.y} * (1 / k), m);
            if (!to) return spare;
            c = {(m.x - a.x) * k, (m.y - a.y) * k, 0};
            return *to;
        });
        for (const auto* b : of)
            if (look.kind != decor::Bridge::truss) no_pillars.insert(b->edge);
        ++n_bridges;
        log::info("routegen: bridge " + name + ", " + std::to_string(static_cast<int>(way.back().s)) + " m, kind " + std::to_string(static_cast<int>(look.kind)) + ", " + std::to_string(look.towers.size()) +
                  " towers mapped");
    }

    // ---- landmarks ----
    struct Seen {
        decor::Mark m;
        V2d p, d;
        bool tall; // seen from far
        int area = -1; // on this building: not without it
    };
    std::vector<Seen> marks;
    const auto add = [&](std::string kind, double h, double size, double size2, V2d p, V2d d, int paint = -1, bool tall = true) {
        decor::Mark m;
        m.kind = std::move(kind), m.high = std::round(h * 2) / 2, m.size = std::round(size * 2) / 2, m.size2 = std::round(size2 * 2) / 2, m.paint = paint;
        for (const auto& o : marks)
            if (o.tall == tall && o.m.kind == m.kind && len(o.p - p) < 4) return;
        marks.push_back({m, p, d, tall});
    };
    const auto mark = [&](const Tags& t, V2d p, double wide, std::int64_t id) {
        const auto& mm = tag(t, "man_made");
        const double h = number_in(tag(t, "height")), dia = tag(t, "diameter").empty() ? wide : number_in(tag(t, "diameter"));
        const unsigned q = hash_of(id);
        const V2d d = dir_of_heading(static_cast<double>(q % 360));
        const auto col = tag(t, "colour").empty() ? -1 : static_cast<int>(decor::paint_of(tag(t, "colour"), decor::kConcrete));
        const auto or_ = [&](double none) { return (std::clamp)(h > 0 ? h : none, 2.0, 330.0); };
        if (mm == "lighthouse") add("lighthouse", or_(22), 0, 0, p, d, col);
        else if (mm == "chimney") add("chimney", or_(35), (std::min)(dia, 14.0), 0, p, d, col);
        else if (mm == "water_tower") add("watertower", or_(32), 0, 0, p, d, col);
        else if (mm == "silo") add("silo", or_(16), (std::clamp)(dia > 0 ? dia : 6.0, 3.0, 30.0), 0, p, d, col);
        else if (mm == "storage_tank" || mm == "gasometer") add("tank", or_(mm == "gasometer" ? 30 : 11), (std::clamp)(dia > 0 ? dia : 14.0, 3.0, 90.0), 0, p, d, col);
        else if (decor::cooling_tower(t)) {
            if (const double l = (std::clamp)(dia > 0 ? dia : h * 0.8, 0.0, 180.0); l * l * 0.785 > decor::kCoolingLeast) {
                const double rate = number_in(tag(t, "hyperboloid:top_rate"));
                add("cooling", h > 0 ? (std::min)(h, 210.0) : l * 1.2, l, rate > 0.3 && rate <= 1 ? std::round(rate * 100) : 0, p, d, col);
            }
        } else if (mm == "crane") {
            const auto& c = tag(t, "crane:type");
            if (c == "portal_crane" || c == "gantry_crane" || c.find("container") != std::string::npos || c.empty()) add("portcrane", or_(55), 0, 0, p, d, col);
            else if (c == "tower_crane") add("crane", or_(42), 0, 0, p, d);
        } else if (mm == "obelisk" || tag(t, "artwork_type") == "obelisk" || tag(t, "memorial") == "obelisk" || (tag(t, "monument") == "obelisk")) add("obelisk", or_(wide > 1.5 ? wide * 9.5 : 12), 0, 0, p, d, col);
        else if (tag(t, "generator:source") == "wind") add("turbine", h > 0 ? h : 85, 0, 0, p, V2d{0.8, 0.6});
        else if (tag(t, "attraction") == "big_wheel") add("wheel", or_(40), 0, 0, p, d);
        else if (tag(t, "historic") == "triumphal_arch") add("arch", or_(18), (std::clamp)(wide, 8.0, 50.0), 0, p, d);
        else if ((tag(t, "historic") == "monument" || tag(t, "historic") == "memorial") && h >= 9 && tag(t, "building").empty()) add(tag(t, "name").find("belisco") != std::string::npos ? "obelisk" : "column", or_(12), 0, 0, p, d);
        else if (tag(t, "power") == "tower") add("pylon", or_(30), 0, 0, p, d);
    };
    std::map<std::int64_t, V2d> line_of; // a pylon's arms go across its line
    std::vector<std::pair<std::int64_t, std::int64_t>> wires;
    for (const OWay* o : ways)
        if (tag(o->tags, "power") == "line")
            for (std::size_t i = 0; i + 1 < o->nodes.size(); ++i) {
                const auto a = w.nodes.find(o->nodes[i]), b = w.nodes.find(o->nodes[i + 1]);
                if (a == w.nodes.end() || b == w.nodes.end()) continue;
                const V2d d = norm(fr.to_plane(b->second.lat, b->second.lon) - fr.to_plane(a->second.lat, a->second.lon));
                line_of[a->first] = d, line_of.try_emplace(b->first, d);
                wires.push_back({a->first, b->first});
            }
    std::map<std::int64_t, double> pylon_high;
    for (const auto& [id, n] : dots) {
        const V2d p = fr.to_plane(n->lat, n->lon);
        const std::size_t before = marks.size();
        mark(n->tags, p, 0, id);
        if (marks.size() > before && marks.back().m.kind == "pylon") {
            if (const auto it = line_of.find(id); it != line_of.end()) marks.back().d = it->second;
            pylon_high[id] = marks.back().m.high;
        }
    }
    for (const OWay* o : ways) {
        if (!closed(*o)) continue;
        auto p = points(*o);
        if (p.size() < 4) continue;
        p.pop_back();
        const Turned b = box_of(p);
        const std::size_t before = marks.size();
        const double k = scale_at(tile_at(b.c));
        mark(o->tags, b.c, (b.l + b.w) * 0.5 * k, o->id);
        if (marks.size() > before && marks.back().m.kind == "arch") marks.back().d = right_of(b.d), marks.back().m.size = std::round(b.l * k * 2) / 2;
        // roofs with nothing under them: a filling station's, a station's
        if (tag(o->tags, "building") == "roof" && !of_station.count(o->id) && !(tag(o->tags, "amenity") == "bus_station" && places::ready()) && b.w * k > 4 && b.l * k < 60) {
            const double h = number_in(tag(o->tags, "height")) > 3 ? number_in(tag(o->tags, "height")) : 5.2;
            bool free = true;
            for (const int x : {-1, 1})
                for (const int y : {-1, 1}) free = free && road_gap(b.c + b.d * (x * (b.l / 2 - 0.8)) + right_of(b.d) * (y * (b.w / 2 - 0.6))) > 0.5;
            if (free) add("canopy", (std::min)(h, 14.0), b.l * k, b.w * k, b.c, b.d, -1, false);
        }
    }
    // what stands in a yard, where the map says what yard it is (luck99A's idea): trucks at a haulier's, an ambulance at the
    // hospital, a ship being built. Only on free ground: off the streets, the houses and the trees' areas.
    for (const OWay* o : ways) {
        const auto& ind = tag(o->tags, "industrial");
        const bool sick = tag(o->tags, "amenity") == "hospital", ships = ind == "shipyard", trucks = ind == "logistics" || ind == "warehouse" || ind == "distribution";
        if ((!sick && !ships && !trucks) || !closed(*o) || !opt.buildings) continue;
        auto p = points(*o);
        if (p.size() < 4) continue;
        p.pop_back();
        const Turned b = box_of(p);
        if (!tile_order.count(tile_at(b.c))) continue;
        const double k = scale_at(tile_at(b.c)), l = b.l * k, wd = b.w * k;
        const V2d r = right_of(b.d);
        const double L = ships ? (std::clamp)(std::round(l * 0.35), 24.0, 60.0) : sick ? 6 : 16, W = ships ? 15 : 3.4;
        const auto open = [&](V2d c) { // all of its place: in the yard, and nothing else there
            for (int i = -2; i <= 2; ++i)
                for (int j = -1; j <= 1; ++j) {
                    const V2d q = c + b.d * (i * L / 4 / k) + r * (j * W / 2 / k);
                    if (!in_ring(p, q) || road_gap(q) < 1.5 || area_at(q, 0xFFFFFFFFu) >= 0) return false;
                    if (!ships && has_aerial(q) && green(color(q))) return false; // (under the trees)
                }
            return true;
        };
        const unsigned seed = hash_of(o->id);
        const int most = ships ? 1 : sick ? 2 : (std::clamp)(static_cast<int>(l * wd / 2500), 1, 8);
        int n = 0, tried = 0;
        for (double y = -l / 2 + L / 2 + 2; y <= l / 2 - L / 2 - 2 && n < most && tried < 3000; y += L + (ships ? 10 : 3))
            for (double x = -wd / 2 + W / 2 + 2; x <= wd / 2 - W / 2 - 2 && n < most && tried < 3000; x += ships ? 6 : 4.2) {
                ++tried;
                const V2d c = b.c + b.d * (y / k) + r * (x / k);
                if (!open(c)) continue;
                if (ships) add("ship", (std::clamp)(L * 0.3, 8.0, 16.0), L, 0, c, b.d, -1, false);
                else if (sick) add("ambulance", 3, L, 0, c, n % 2 ? b.d * -1.0 : b.d, -1, false);
                else {
                    static constexpr int kCabs[5] = {decor::kBlue, decor::kRed, decor::kWhite, decor::kGreen, decor::kOrange};
                    add("truck", 4, L, static_cast<double>((seed + static_cast<unsigned>(n)) % 3), c, b.d, kCabs[(seed / 3 + static_cast<unsigned>(n)) % 5], false);
                }
                ++n;
            }
        if (n) log::info("routegen: yard of " + (sick ? std::string("a hospital") : ind) + " " + tag(o->tags, "name") + ": " + std::to_string(n) + " put there");
    }
    // a toll's cabins: beside the lane that has one
    for (const auto& [id, n] : dots) {
        if (tag(n->tags, "barrier") != "toll_booth") continue;
        const V2d at = fr.to_plane(n->lat, n->lon);
        if (!tile_order.count(tile_at(at))) continue;
        for (const auto& e : net.edges) {
            if (e.pieces.empty() || std::find(e.osm.begin(), e.osm.end(), id) == e.osm.end()) continue;
            const double k = scale_at(tile_at(at));
            double best = 1e18, where = 0;
            for (double s = 0; s <= e.length; s += 1)
                if (const double g = len(spot(e, s).p - at); g < best) best = g, where = s;
            const Spot m = spot(e, where);
            for (const double side : {-1.0, 1.0}) { // (the driver's window first)
                const V2d p = m.p + right_of(m.d) * ((left_hand ? -side : side) * (e.cls.road_half() + 1.0) / k);
                if (road_gap(p) < 0.8 || area_at(p, 0x1u) >= 0) continue;
                add("tollbooth", 2.5, 1.5, 0, p, m.d, -1, false);
                break;
            }
            break;
        }
    }
    // the churches' towers: at one end of the building that stands there
    const std::string cc = pal.style ? pal.style->cc : std::string();
    const bool south = cc == "IT" || cc == "ES" || cc == "PT" || cc == "AR" || cc == "BR" || cc == "MX" || cc == "FR";
    for (std::size_t i = 0; i < areas.size() && opt.buildings; ++i) {
        const auto& a = areas[i];
        if (a.kind != 0 || !a.tags) continue;
        const auto& kind = tag(*a.tags, "building");
        const bool church = kind == "church" || kind == "cathedral" || kind == "chapel" || (tag(*a.tags, "amenity") == "place_of_worship" && tag(*a.tags, "religion") == "christian"), mosque = kind == "mosque";
        if (!church && !mosque) continue;
        const Turned b = box_of(a.p);
        const double k = scale_at(tile_at(b.c)), l = b.l * k, wd = b.w * k;
        if (l * wd < (kind == "chapel" ? 90 : 160)) continue;
        const double side = (std::clamp)(wd * 0.3, 3.5, 10.0), told = number_in(tag(*a.tags, "height"));
        const double h = (std::clamp)(told > 14 ? told : l * (kind == "cathedral" ? 0.85 : 0.75) + 6, 14.0, 95.0);
        const V2d west = b.d.x > 0 ? b.d * -1.0 : b.d; // (the end towards the sunset)
        const V2d p = b.c + west * ((l / 2 - side / 2 - 0.3) / k);
        const unsigned q = hash_of(a.id);
        std::size_t first = marks.size();
        if (mosque) add("minaret", h, (std::min)(side, 4.0), 0, p, b.d);
        else if (kind == "cathedral" && wd > 18)
            for (const int s : {-1, 1}) add(south ? "dome" : "spire", h, side, 0, p + right_of(b.d) * (s * (wd / 2 - side / 2 - 0.3) / k), b.d);
        else add(south && q % 3 ? "dome" : "spire", h, side, 0, p, b.d, !south && q % 3 == 0 ? decor::kBrick : -1);
        for (; first < marks.size(); ++first) marks[first].area = static_cast<int>(i);
    }
    std::map<TileKey, std::vector<Seen>> far_marks;
    const auto free_for = [&](const Seen& s) {
        if (s.m.kind == "spire" || s.m.kind == "dome" || s.m.kind == "minaret" || s.m.kind == "canopy" || s.m.kind == "arch" ||
            s.m.kind == "truck" || s.m.kind == "ambulance" || s.m.kind == "ship" || s.m.kind == "tollbooth") return true; // (these: looked at where they were put)
        const double foot = s.m.kind == "portcrane" ? 13 : s.m.kind == "pylon" ? s.m.high * 0.09 : s.m.kind == "wheel" ? 5 : s.m.size > 0 ? s.m.size / 2 : (std::max)(0.8, s.m.high * 0.07);
        return road_gap(s.p) > foot + 0.4 && area_at(s.p, s.m.kind == "chimney" || s.m.kind == "silo" || s.m.kind == "tank" || s.m.kind == "cooling" || s.m.kind == "watertower" || s.m.kind == "lighthouse" || s.m.kind == "obelisk" ? 0u : 0x1u) < 0;
    };
    for (auto& s : marks) {
        const TileKey k = tile_at(s.p);
        if (tile_order.count(k)) {
            if (s.tall && !free_for(s)) { // (a street runs a few metres off here and there: the nearest place beside it)
                const V2d was = s.p;
                const double sc = fr.scale(k.second);
                for (double q = 2; q <= 26 && s.p.x == was.x && s.p.y == was.y; q += 2)
                    for (int a = 0; a < 16; ++a) {
                        Seen t = s;
                        t.p = was + dir_of_heading(a * 22.5) * (q / sc);
                        if (tile_order.count(tile_at(t.p)) && free_for(t)) {
                            s.p = t.p;
                            break;
                        }
                    }
                if (s.p.x == was.x && s.p.y == was.y && s.m.kind == "obelisk") { // (smaller, where there is most room)
                    double room = road_gap(was);
                    for (double q = 2; q <= 26; q += 2)
                        for (int a = 0; a < 16; ++a)
                            if (const V2d t = was + dir_of_heading(a * 22.5) * (q / sc); tile_order.count(tile_at(t)) && road_gap(t) > room + 0.2) room = road_gap(t), s.p = t;
                    s.m.high = std::floor((std::min)(s.m.high, (room - 0.3) / 0.06) * 2) / 2;
                    if (s.m.high >= 8) {
                        decor_marks[tile_at(s.p)].push_back({s.m, s.p, heading_of(s.d), s.area});
                        continue;
                    }
                    s.p = was;
                }
                if (s.p.x == was.x && s.p.y == was.y) log::info("routegen: decoration: no room for a " + s.m.kind + ", " + std::to_string(road_gap(s.p)) + " m from a street");
            }
            if (free_for(s)) decor_marks[tile_at(s.p)].push_back({s.m, s.p, heading_of(s.d), s.area});
        } else if (s.tall) far_marks[k].push_back(s);
    }
    for (const auto& [id, n] : dots) {
        const auto& am = tag(n->tags, "amenity");
        if (am == "post_box" || am == "telephone") corner_told.push_back({id, fr.to_plane(n->lat, n->lon), n->tags}); // (add_corner_things puts them, as each country has them)
    }

    // ---- past the edge ----
    int n_far = 0, n_town = 0, n_wood = 0;
    if (!adding) {
        const int rings = far_rings();
        std::map<TileKey, std::pair<TileKey, int>> out; // a tile there is not: whose it is, how far out
        for (const auto& k : tiles)
            for (int x = -rings; x <= rings; ++x)
                for (int y = -rings; y <= rings; ++y) {
                    const TileKey q{k.first + x, k.second + y};
                    if (tile_order.count(q) || out.count(q) || x * x + y * y > rings * rings + 1) continue;
                    TileKey own;
                    if (!owner(q, rings, own)) continue;
                    int away = 99;
                    for (int a = -rings; a <= rings; ++a)
                        for (int b = -rings; b <= rings; ++b)
                            if (tile_order.count({q.first + a, q.second + b})) away = (std::min)(away, (std::max)(std::abs(a), std::abs(b)));
                    out[q] = {own, away};
                }
        for (auto& [k, v] : far_marks) // (what is seen from farther away goes to the last tile before it)
            if (TileKey own; !out.count(k) && owner(k, 10, own)) out[k] = {own, 99};
        Dem high((opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir) / "dem", opt.own_ground, dem ? dem->world() : opt.world_ground);
        for (const auto& [k, v] : out) {
            const V2d o = fr.tile_origin(k.first, k.second);
            for (const double x : {0.0, 1.0})
                for (const double y : {0.0, 1.0}) {
                    double la = 0, lo = 0;
                    fr.to_latlon(o + V2d{x * span, y * span}, la, lo);
                    high.need(la, lo);
                }
        }
        (void)high.load(job);
        // what covers the ground there
        std::vector<FarArea> cover;
        std::map<TileKey, std::vector<int>> cover_at;
        const auto kind_there = [](const Tags& t, FarArea& a) {
            const std::string &n = tag(t, "natural"), &l = tag(t, "landuse");
            if (n == "water" || l == "reservoir") a.what = decor::kSea, a.rank = 4;
            else if (n == "beach" || n == "sand") a.what = decor::kBeach, a.rank = 3;
            else if (n == "wood" || l == "forest" || n == "scrub") a.what = decor::kCrown, a.rank = 2;
            else if (l == "farmland" || l == "orchard" || l == "vineyard") a.what = decor::kField, a.rank = 1;
            else if (l == "meadow" || n == "heath") a.what = decor::kGrass, a.rank = 1;
            else if (l == "residential" || l == "industrial" || l == "commercial" || l == "retail") a.what = decor::kTown, a.rank = 0;
            else return false;
            return true;
        };
        const auto keep = [&](FarArea a) {
            if (a.p.size() < 3) return;
            bounds_of(a.p, a.lo, a.hi);
            const TileKey c0 = tile_at(a.lo), c1 = tile_at(a.hi);
            if (static_cast<double>(std::abs(c1.first - c0.first) + 1) * (std::abs(c1.second - c0.second) + 1) > 20000) return;
            const int id = static_cast<int>(cover.size());
            for (int x = (std::min)(c0.first, c1.first); x <= (std::max)(c0.first, c1.first); ++x)
                for (int y = (std::min)(c0.second, c1.second); y <= (std::max)(c0.second, c1.second); ++y)
                    if (out.count({x, y})) cover_at[{x, y}].push_back(id);
            cover.push_back(std::move(a));
        };
        std::vector<std::pair<V2d, V2d>> coast;
        for (const OWay* o : ways) {
            if (tag(o->tags, "natural") == "coastline") {
                const auto p = points(*o);
                for (std::size_t i = 0; i + 1 < p.size(); ++i) coast.push_back({p[i], p[i + 1]});
                continue;
            }
            FarArea a;
            if (closed(*o) && kind_there(o->tags, a)) a.p = points(*o), keep(std::move(a));
        }
        for (const auto& [id, r] : w.rels) {
            FarArea a;
            if (!kind_there(r.tags, a)) continue;
            // (its ways end to end)
            std::vector<std::vector<std::int64_t>> open, rings_in[2];
            for (int inner_ = 0; inner_ < 2; ++inner_) {
                open.clear();
                for (const auto& m : r.members)
                    if (m.type == 'w' && (m.role == "inner") == (inner_ == 1))
                        if (const auto it = w.ways.find(m.ref); it != w.ways.end() && it->second.nodes.size() > 1) open.push_back(it->second.nodes);
                while (!open.empty()) {
                    auto c = std::move(open.back());
                    open.pop_back();
                    for (bool more = true; more && c.front() != c.back();) {
                        more = false;
                        for (std::size_t i = 0; i < open.size(); ++i) {
                            auto& q = open[i];
                            if (q.back() == c.back()) std::reverse(q.begin(), q.end());
                            if (q.front() != c.back()) continue;
                            c.insert(c.end(), q.begin() + 1, q.end());
                            open.erase(open.begin() + static_cast<std::ptrdiff_t>(i));
                            more = true;
                            break;
                        }
                    }
                    if (c.size() > 3 && c.front() == c.back()) rings_in[inner_].push_back(std::move(c));
                }
            }
            const auto plane = [&](const std::vector<std::int64_t>& n) {
                OWay o;
                o.nodes = n;
                return points(o);
            };
            for (const auto& c : rings_in[0]) {
                FarArea q = a;
                q.p = plane(c);
                for (const auto& h : rings_in[1]) q.holes.push_back(plane(h));
                keep(std::move(q));
            }
        }
        double sea = 0;
        bool sea_known = false;
        for (const auto& a : areas)
            if (a.kind == 1 && a.tags == &kNoTags && !sea_known) sea_known = water_level((a.lo + a.hi) * 0.5, sea) || (!a.p.empty() && water_level(a.p[0], sea));
        const auto in_sea = [&](V2d p) { // (the coast has the land on its left)
            double best = 1e18, turn = 0;
            for (const auto& [a, b] : coast) {
                const V2d d = b - a;
                const double l2 = dot(d, d);
                if (l2 < 1e-9) continue;
                const double t = (std::clamp)(dot(p - a, d) / l2, 0.0, 1.0), away = len(p - (a + d * t)), c = cross(d, p - a) / std::sqrt(l2);
                if (away < best - 0.01 || (away < best + 0.01 && std::fabs(c) > std::fabs(turn))) best = (std::min)(best, away), turn = c;
            }
            return best < 1e17 && turn < 0;
        };
        const decor::Picture usual = [&] { // where nothing is said: the town's own ground, or grass
            int town = 0, open = 0;
            for (const auto& a : cover) (a.what == decor::kTown ? town : open) += 1;
            return town > open || cover.empty() ? decor::kTown : decor::kGrass;
        }();
        // the buildings by the tile they would be on
        std::map<TileKey, std::vector<int>> prints;
        for (std::size_t i = 0; i < told_->prints.size(); ++i) {
            const auto& q = told_->prints[i].outer;
            if (q.size() < 3) continue;
            const TileKey k = tile_at(fr.to_plane(q[0].first, q[0].second));
            if (out.count(k)) prints[k].push_back(static_cast<int>(i));
        }
        const std::vector<std::pair<TileKey, std::pair<TileKey, int>>> list(out.begin(), out.end());
        std::vector<o3d::WritableMesh> made_(list.size());
        std::atomic<int> a_town{0}, a_wood{0};
        const bool many = opt.decor >= 2;
        parallel(static_cast<int>(list.size()), workers(), job, [&](int li) {
            const auto& [k, whose] = list[static_cast<std::size_t>(li)];
            const auto& [own, away] = whose;
            auto& m = made_[static_cast<std::size_t>(li)];
            decor::begin(m);
            const V2d o = fr.tile_origin(k.first, k.second), mid = mid_of(own);
            const double sc = fr.scale(own.second);
            const auto at = [&](V2d p, double z) { return decor::V3{(p.x - mid.x) * sc, (p.y - mid.y) * sc, z}; };
            const auto cover_of = [&](V2d p) {
                decor::Picture what = usual;
                int rank = -1;
                if (const auto it = cover_at.find(k); it != cover_at.end())
                    for (const int i : it->second) {
                        const auto& a = cover[static_cast<std::size_t>(i)];
                        if (a.rank <= rank || p.x < a.lo.x || p.y < a.lo.y || p.x > a.hi.x || p.y > a.hi.y || !ring_has(a.p, p)) continue;
                        if (std::any_of(a.holes.begin(), a.holes.end(), [&](const auto& h) { return h.size() > 2 && ring_has(h, p); })) continue;
                        what = a.what, rank = a.rank;
                    }
                if (rank < 0) what = far_look(land_at(p), what);
                if (rank < 4 && !coast.empty() && in_sea(p)) what = decor::kSea;
                return what;
            };
            // its heights: the real ones, and beside the map the map's own
            const auto real = [&](V2d p) {
                double s = 0, n = 0;
                for (const V2d d : {V2d{0, 0}, V2d{25, 0}, V2d{-25, 0}, V2d{0, 25}, V2d{0, -25}}) {
                    double la = 0, lo = 0;
                    fr.to_latlon(p + d, la, lo);
                    if (const double z = high.at(la, lo); !std::isnan(z)) s += z, n += 1;
                }
                return n > 0 ? s / n : 0.0;
            };
            const auto level = [&](V2d p) {
                V2d e = p;
                double least = 1e18;
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (tile_order.count({k.first + x, k.second + y})) {
                            const V2d a = fr.tile_origin(k.first + x, k.second + y), c{(std::clamp)(p.x, a.x + 0.01, a.x + span - 0.01), (std::clamp)(p.y, a.y + 0.01, a.y + span - 0.01)};
                            if (const double d = len(c - p); d < least) least = d, e = c;
                        }
                const double z = real(p);
                if (least > 110) return z;
                const double t = least / 110;
                return z * t + (terrain(e) - 0.25) * (1 - t);
            };
            if (away < 99) {
                constexpr int N = 6;
                decor::V3 v[N + 1][N + 1];
                bool wet[N + 1][N + 1];
                for (int y = 0; y <= N; ++y)
                    for (int x = 0; x <= N; ++x) {
                        const V2d p = o + V2d{span * x / N, span * y / N};
                        wet[y][x] = cover_of(p) == decor::kSea;
                        double z = level(p);
                        if (wet[y][x] && !coast.empty() && in_sea(p)) z = sea + 0.02;
                        v[y][x] = at(p, z);
                    }
                for (int y = 0; y < N; ++y)
                    for (int x = 0; x < N; ++x) {
                        const V2d c = o + V2d{span * (x + 0.5) / N, span * (y + 0.5) / N};
                        auto what = wet[y][x] && wet[y][x + 1] && wet[y + 1][x] && wet[y + 1][x + 1] ? decor::kSea : cover_of(c);
                        far_ground(m, {v[y][x], v[y][x + 1], v[y + 1][x + 1], v[y + 1][x]}, what, away < 3 ? 5 : 3, [&](double s, double t) { return cover_of(o + V2d{span * (x + s) / N, span * (y + t) / N}); });
                    }
                // its buildings: beside the map all of them, farther on the big ones
                int n = 0;
                const int most = away == 1 ? (many ? 170 : 110) : many ? 60 : 34;
                if (const auto it = prints.find(k); it != prints.end()) {
                    struct Big {
                        double worth;
                        Turned b;
                        double h;
                        bool roof;
                        unsigned seed;
                    };
                    std::vector<Big> v2;
                    for (const int i : it->second) {
                        const auto& f = told_->prints[static_cast<std::size_t>(i)];
                        std::vector<V2d> p;
                        for (const auto& q : f.outer) p.push_back(fr.to_plane(q.first, q.second));
                        if (p.size() > 3 && len(p.front() - p.back()) < 0.01) p.pop_back();
                        const Turned b = box_of(p);
                        const double l = b.l * sc, wd = b.w * sc;
                        if (l * wd < 45 || l > 260) continue;
                        const unsigned q = static_cast<unsigned>(f.key ^ (f.key >> 32));
                        const double h = (std::clamp)(f.height > 2 ? f.height : f.floors > 0 ? f.floors * 3.1 : f.guess > 2 ? f.guess : l * wd > 900 ? 9.0 : 5.6 + (q % 3), 3.0, 330.0);
                        v2.push_back({h * h * (l + wd), b, h, h < 13 && l * wd < 500 && f.group != "industrial", q});
                    }
                    std::sort(v2.begin(), v2.end(), [](const Big& a, const Big& b) { return a.worth > b.worth; });
                    for (const auto& q : v2) {
                        if (n >= most) break;
                        if (cover_of(q.b.c) == decor::kSea) continue;
                        const auto c = at(q.b.c, level(q.b.c));
                        decor::house(m, c, q.b.d, q.b.l * sc / 2, q.b.w * sc / 2, q.h - (q.roof ? 1.5 : 0.0), q.roof, q.seed);
                        ++n;
                    }
                }
                a_town += n;
                const auto drawn = [&](V2d p) { // as high as the faces above
                    const double fx = (std::clamp)((p.x - o.x) / span * N, 0.0, N - 1e-6), fy = (std::clamp)((p.y - o.y) / span * N, 0.0, N - 1e-6);
                    const int x = static_cast<int>(fx), y = static_cast<int>(fy);
                    const double u = fx - x, w_ = fy - y, a = v[y][x].z, b = v[y][x + 1].z, c = v[y + 1][x + 1].z, d = v[y + 1][x].z;
                    return u >= w_ ? a + (b - a) * u + (c - b) * w_ : a + (c - d) * u + (d - a) * w_;
                };
                const int known = opt.trees && !told_->leaves.empty() ? far_woods(m, told_->leaves, k, mid, sc, away, [&](V2d p) { return cover_of(p) == decor::kSea; }, level, drawn) : -1;
                if (known >= 0) a_wood += known;
                else if (opt.trees) { // woods, and trees here and there between the houses
                    const double step = away == 1 ? (many ? 15 : 20) : away == 2 ? (many ? 22 : 30) : (many ? 32 : 46);
                    int planted = 0;
                    for (double y = step / 2; y < span; y += step)
                        for (double x = step / 2; x < span; x += step) {
                            const unsigned q = hash_of(static_cast<std::int64_t>(k.first) * 100003 + k.second, static_cast<std::int64_t>(y) * 4096 + static_cast<std::int64_t>(x));
                            const V2d p = o + V2d{x + (q % 100 / 100.0 - 0.5) * step * 0.8, y + ((q >> 8) % 100 / 100.0 - 0.5) * step * 0.8};
                            const auto what = cover_of(p);
                            const bool thick = what == decor::kCrown;
                            if (!thick && (what == decor::kSea || what == decor::kBeach || (q >> 16) % (what == decor::kField ? 40 : 7) != 0)) continue;
                            const double hgt = 8 + (q >> 20) % 9;
                            decor::wood(m, at(p, level(p)), thick ? step * 0.62 : 4.0 + (q >> 12) % 3, thick ? hgt + 3 : hgt, q);
                            ++planted;
                        }
                    a_wood += planted;
                }
            }
            if (const auto it = far_marks.find(k); it != far_marks.end())
                for (const auto& s : it->second) decor::draw(m, s.m, at(s.p, away < 99 ? level(s.p) : real(s.p)), s.d);
        });
        if (job.cancelled()) return;
        n_town = a_town, n_wood = a_wood;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (made_[i].triangles.empty()) continue;
            const auto& [k, whose] = list[i];
            const std::string stem = kFarStem + std::to_string(k.first) + "_" + std::to_string(k.second);
            if (!decor::write(sco_dir, stem, std::move(made_[i]), true)) continue;
            decor_whole[whose.first].push_back(stem);
            ++n_far;
        }
    }
    // the wires between the pylons
    for (const auto& [ia, ib] : wires) {
        const auto ha = pylon_high.find(ia), hb = pylon_high.find(ib);
        if (ha == pylon_high.end() || hb == pylon_high.end()) continue;
        const auto &na = w.nodes.at(ia), &nb = w.nodes.at(ib);
        const V2d a = fr.to_plane(na.lat, na.lon), b = fr.to_plane(nb.lat, nb.lon);
        if (len(b - a) > 700 || !tile_order.count(tile_at(a)) || !tile_order.count(tile_at(b))) continue; // (both on the map: the others stand on ground this does not know)
        V2d m;
        auto* mesh = mesh_for((a + b) * 0.5, m);
        if (!mesh) continue;
        const double k = scale_at(tile_at(a)), za = terrain(a), zb = terrain(b);
        const V2d da = right_of(line_of.at(ia)), db = right_of(line_of.at(ib));
        const double turned = dot(da, db) < 0 ? -1 : 1;
        for (int i = 0; i < 3; ++i)
            for (const int s : {-1, 1}) {
                const double f = 0.68 + i * 0.12, l = i == 1 ? 0.2 : 0.15;
                const V2d pa = (a - m) * k + da * (s * ha->second * l), pb = (b - m) * k + db * (s * turned * hb->second * l);
                const double ya = za + ha->second * f, yb = zb + hb->second * f, sag = len(b - a) * 0.03;
                const auto p = [&](double t) { return decor::V3{pa.x + (pb.x - pa.x) * t, pa.y + (pb.y - pa.y) * t, ya + (yb - ya) * t - 4 * sag * t * (1 - t)}; };
                for (int j = 0; j < 4; ++j) decor::bar(*mesh, p(j / 4.0), p((j + 1) / 4.0), 0.05, decor::kDark);
            }
    }
    for (auto& [k, m] : on_tile) {
        const std::string stem = "decorado_" + std::to_string(k.first) + "_" + std::to_string(k.second);
        if (!m.triangles.empty() && decor::write(sco_dir, stem, std::move(m), true)) decor_whole[k].push_back(stem);
    }
    std::size_t n_marks = 0;
    std::set<decor::Mark> kinds;
    for (const auto& [k, v] : decor_marks)
        for (const auto& s : v) ++n_marks, kinds.insert(s.m);
    for (const auto& q : kinds) {
        if (!own_truck(q).empty()) continue;
        o3d::WritableMesh m;
        decor::draw(m, q, {}, {0, 1});
        (void)decor::write(sco_dir, q.stem(), std::move(m), false);
    }
    log::info("routegen: decoration: " + std::to_string(n_bridges) + " bridges, " + std::to_string(n_marks) + " landmarks; past the edge " + std::to_string(n_far) +
              " pieces, " + std::to_string(n_town) + " buildings, " + std::to_string(n_wood) + " trees; " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
    far_got.reset();
}

// A yard's lorry as a model of its own (assets/camion, copied beside the map's objects); empty: not there, the plain one stays
fs::path Gen::own_truck(const decor::Mark& m) {
    if (m.kind != "truck" || sco_dir.empty()) return {};
    std::call_once(truck_once, [&] {
        wchar_t b[MAX_PATH * 4];
        const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
        if (n == 0 || n >= std::size(b)) return;
        std::error_code ec;
        fs::path from;
        for (fs::path d = fs::path(b).parent_path(); from.empty(); d = d.parent_path()) { // (beside the program, or the source's own)
            if (fs::exists(d / "assets" / "camion" / "Feditor_camion_azul.sco", ec)) from = d / "assets" / "camion";
            if (d == d.parent_path()) break;
        }
        if (from.empty()) return;
        bool ok = true;
        const auto copy = [&](const fs::path& what) {
            const auto to = sco_dir / what;
            std::error_code e;
            fs::create_directories(to.parent_path(), e);
            ok = fs::copy_file(from / what, to, fs::copy_options::overwrite_existing, e) && ok;
        };
        for (const char* sub : {"", "model", "texture"})
            for (fs::directory_iterator it(from / sub, ec), end; !ec && it != end; it.increment(ec))
                if (it->is_regular_file(ec)) copy(fs::path(sub) / it->path().filename());
        ok = ok && fs::exists(sco_dir / "Feditor_camion_azul.sco", ec);
        truck_there = ok;
        if (!ok) log::warn("routegen: the lorries could not be copied to " + path_utf8(sco_dir));
    });
    if (!truck_there) return {};
    const char* c = static_cast<int>(m.size2) == 2 ? "acoplado" : m.paint == decor::kRed || m.paint == decor::kOrange ? "rojo" : m.paint == decor::kBlue ? "azul" : "blanco";
    return sco_dir / (std::string("Feditor_camion_") + c + ".sco");
}

void Gen::add_decor(map::MapTileData& t) {
    const TileKey k{t.grid_x, t.grid_y};
    add_stations(t);
    add_fuel(t);
    if (const auto it = decor_whole.find(k); it != decor_whole.end())
        for (const auto& stem : it->second) {
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            put(t, sco_dir / (stem + ".sco"), fr.tile_origin(k.first, k.second) + V2d{fr.tile_span() * 0.5, fr.tile_span() * 0.5}, 0, 0, {}, 0, true);
        }
    if (const auto it = decor_marks.find(k); it != decor_marks.end())
        for (const auto& s : it->second) {
            if (s.area >= 0 && static_cast<std::size_t>(s.area) < area_out.size() && area_out[static_cast<std::size_t>(s.area)]) continue; // (known since add_houses)
            if (s.area >= 0 && static_cast<std::size_t>(s.area) < area_spired.size() && area_spired[static_cast<std::size_t>(s.area)]) continue; // (a church has its own)
            const Beside by = beside(s.p);
            auto f = own_truck(s.m);
            if (f.empty()) f = sco_dir / (s.m.stem() + ".sco");
            if (by.gap < 0 && by.walk) put(t, f, s.p, by.z + (by.side > 0 ? 0.25 : 0.1), s.heading, {}, 0, true);
            else put(t, f, s.p, 0, s.heading);
        }
}

// Tiles added to a map that had its surroundings there: these are not seen any more (their models are made empty).
void Gen::clear_far(const fs::path& scos, const std::vector<TileKey>& on) {
    std::error_code ec;
    for (const auto& k : on) {
        const std::string stem = kFarStem + std::to_string(k.first) + "_" + std::to_string(k.second);
        if (!fs::exists(scos / (stem + ".sco"), ec)) continue;
        o3d::WritableMesh m;
        decor::begin(m);
        decor::quad(m, {0, 0, -500}, {0.01, 0, -500}, {0.01, 0.01, -500}, {0, 0.01, -500}, decor::kDark);
        (void)decor::write(scos, stem, std::move(m), true);
    }
}
