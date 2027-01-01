// Part of route_map_gen.cpp: the great towers of open ironwork, the lights hung over a promenade.

namespace {
double metres_of(const std::string& t) { return std::atof(t.c_str()); }
bool iron_tower(const Tags& t) {
    if (tag(t, "man_made") != "tower" || metres_of(tag(t, "height")) < 25) return false;
    const std::string &n = tag(t, "name"), &c = tag(t, "tower:construction"), &k = tag(t, "tower:type");
    if (c == "lattice") return true;
    if (!c.empty()) return false;
    return n.find("Blackpool Tower") != std::string::npos || (k == "communication" && tag(t, "building").empty());
}
} // namespace

// By their mapped height; over a building that stands round their feet they come out of its roof by themselves.
void Gen::add_towers(map::MapTileData& t) {
    const auto stand = [&](const Tags& g, V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        if (k != TileKey{t.grid_x, t.grid_y}) return;
        const int h = static_cast<int>(std::lround((std::min)(metres_of(tag(g, "height")), 400.0)));
        const bool sight = tag(g, "tower:type") == "observation" || !tag(g, "tourism").empty();
        if (road_gap(p) < (sight ? 1.0 : h * 0.03)) return;
        if (sight && places::ready() && (tag(g, "wikidata") == "Q880905" || tag(g, "name").find("Blackpool Tower") != std::string::npos)) { // (its own model)
            put(t, own_place("torre_blackpool_" + std::to_string(h), [&](places::Model& m) { m.add("torre", {}, {0, 1}, {h / 158.0, h / 158.0, h / 158.0}); }), p, 0, 0);
            return;
        }
        const std::string stem = std::string(sight ? "torre_" : "antena_") + std::to_string(h);
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            std::error_code ec;
            if (!fs::exists(sco_dir / (stem + ".sco"), ec)) (void)write_tower_sco(sco_dir, stem, h, sight);
        }
        put(t, sco_dir / (stem + ".sco"), p, 0, 0);
        log::info("routegen: tower " + tag(g, "name") + ", " + std::to_string(h) + " m");
    };
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && iron_tower(n.tags)) stand(n.tags, fr.to_plane(n.lat, n.lon));
    for (const auto& [id, w] : osm.ways) {
        if (!iron_tower(w.tags)) continue;
        V2d c{};
        double m = 0;
        for (std::size_t i = 0; i + (w.nodes.size() > 1 && w.nodes.front() == w.nodes.back() ? 1 : 0) < w.nodes.size(); ++i)
            if (const auto it = osm.nodes.find(w.nodes[i]); it != osm.nodes.end()) c = c + fr.to_plane(it->second.lat, it->second.lon), m += 1;
        if (m > 0) stand(w.tags, c * (1 / m));
    }
}

// Blackpool's Illuminations: an arch of bulbs over the Promenade every 45 m, high enough for a double-decker.
void Gen::add_illuminations(map::MapTileData& t) {
    double la = 0, lo = 0;
    fr.to_latlon(fr.tile_origin(t.grid_x, t.grid_y), la, lo);
    if (!opt.lamps || la < 53.76 || la > 53.89 || lo < -3.07 || lo > -3.02) return;
    int n = 0;
    for (const auto& e : net.edges) {
        if (e.inner || e.pieces.empty() || e.name.find("Promenade") == std::string::npos || e.length < 25) continue;
        const int half = static_cast<int>(std::ceil((e.cls.road_half() + 0.5) * 2)); // (by the half metre)
        for (double s = 12; s < e.length - 8; s += 45) {
            const Spot o = spot(e, s);
            TileKey k;
            fr.tile_of(o.p, k.first, k.second);
            if (o.kind != 0 || k != TileKey{t.grid_x, t.grid_y}) continue;
            const int motif = n++ % 3;
            const std::string stem = "luces_" + std::to_string(half * 5) + "_" + std::to_string(motif);
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                std::error_code ec;
                if (!fs::exists(sco_dir / (stem + ".sco"), ec)) (void)write_lights_sco(sco_dir, stem, half * 0.5, motif);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            put(t, sco_dir / (stem + ".sco"), o.p, o.z + 0.1, heading_of(o.d), {}, 0, true);
        }
    }
    if (n) log::info("routegen: " + std::to_string(n) + " arches of lights");
}
