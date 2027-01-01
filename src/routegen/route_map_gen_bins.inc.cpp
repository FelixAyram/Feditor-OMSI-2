// Included by route_map_gen.cpp, inside omsi::routegen's unnamed namespace.
// ---- the refuse: containers at the kerb and the houses' wheelie bins. Where OpenStreetMap has the containers, there;
// where it has none in a street of flats, now and then in place of a parked car (add_parked); a bin at the kerb before one
// house in two of the low ones. The models are the vehicle pack's, copied beside the map's own objects: the map takes them
// along wherever it goes. Without the pack: none.

// `name`: tacho_240, contenedor_1100, contenedor_3200, cesto_vereda; empty: there are none
fs::path Gen::own_bin(const char* name) {
    std::call_once(bins_once, [&] {
        std::error_code ec;
        fs::path from;
        for (const fs::path& d : {opt.vehicle_pack, opt.omsi_root / "Vehicles" / "Feditor_Coches", options::editor_ui_prefs_path().parent_path() / "packs" / "vehicles"})
            if (from.empty() && !d.empty() && fs::exists(d / "contenedor_1100.sco", ec)) from = d;
        if (from.empty() || sco_dir.empty()) return;
        bool ok = true;
        const auto copy = [&](const fs::path& what) {
            const auto to = sco_dir / what;
            fs::create_directories(to.parent_path(), ec);
            if (fs::exists(to, ec) && fs::file_size(to, ec) == fs::file_size(from / what, ec)) return;
            ok = fs::copy_file(from / what, to, fs::copy_options::overwrite_existing, ec) && ok;
        };
        copy(fs::path("script") / "serv_tacho_varlist.txt");
        for (const char* stem : {"tacho_240", "contenedor_1100", "contenedor_3200", "cesto_vereda"}) {
            copy(std::string(stem) + ".sco");
            for (fs::directory_iterator it(from / "model", ec), end; !ec && it != end; it.increment(ec))
                if (it->path().extension() == ".o3d" && omsi::path_utf8(it->path().filename()).rfind(std::string(stem) + "_", 0) == 0) copy(fs::path("model") / it->path().filename());
        }
        for (fs::directory_iterator it(from / "texture", ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && omsi::path_utf8(it->path().filename()).rfind("serv_piezas", 0) == 0) copy(fs::path("texture") / it->path().filename());
        bins_there = ok;
        if (!ok) log::warn("routegen: the bins could not be copied to " + path_utf8(sco_dir));
    });
    return bins_there ? sco_dir / (std::string(name) + ".sco") : fs::path{};
}

// OpenStreetMap's own containers, read once
const std::vector<V2d>& Gen::real_bins() {
    std::call_once(real_bins_once, [&] {
        for (const auto& [id, n] : osm.nodes) {
            if (n.tags.empty()) continue;
            const auto& am = tag(n.tags, "amenity");
            if (am != "waste_disposal" && !(am == "recycling" && tag(n.tags, "recycling_type") != "centre")) continue;
            real_bins_at.push_back(fr.to_plane(n.lat, n.lon));
        }
        std::sort(real_bins_at.begin(), real_bins_at.end(), [](V2d a, V2d b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
        log::info("routegen: " + std::to_string(real_bins_at.size()) + " containers in OpenStreetMap");
    });
    return real_bins_at;
}

bool Gen::buenos_aires(V2d p) const {
    double lat = 0, lon = 0;
    fr.to_latlon(p, lat, lon);
    return lat > -34.706 && lat < -34.526 && lon > -58.532 && lon < -58.335;
}

// A container in the parking space at p instead of a car (h: the space's own number): `in` towards the middle of the street
bool Gen::bin_for_car(map::MapTileData& t, V2d p, double z, V2d in, unsigned h) {
    // In Buenos Aires as many as there are (the city's open data, January 2026: 27686, 1.3 a block of 100 m, nine blocks in ten
    // have one, the next one of the same street 92 m on); elsewhere now and then
    const bool many = buenos_aires(p);
    if ((many ? h % 5 > 2 : h % 19 != 4) || own_bin("contenedor_1100").empty()) return false;
    for (const V2d q : real_bins())
        if (len(q - p) < 70) return false; // (the street's own are known)
    {
        std::lock_guard<std::mutex> lk(car_bins_mu);
        auto& near_ = car_bins[{t.grid_x, t.grid_y}];
        for (const auto& [q, w] : near_)
            // (one in seven there has another right beside it)
            if (const double d = len(q - p); !(many && d < 9 && (h >> 9) % 3 == 0) && (d < (many ? 26 : 40) || (d < (many ? 58 : 80) && std::fabs(dot(w, in)) > 0.94 && std::fabs(dot(q - p, in)) < 18))) return false;
        near_.push_back({p, in});
    }
    // (three in four there are the ones a lorry lifts at its side)
    const bool big = many ? (h / 5) % 4 != 0 : (h / 19) % 3 == 0;
    put(t, own_bin(big ? "contenedor_3200" : "contenedor_1100"), p - in * 0.4, z, heading_of(in), {}, 0, true);
    return true;
}

void Gen::add_bins(map::MapTileData& t) {
    if (own_bin("tacho_240").empty()) return;
    const TileKey tk{t.grid_x, t.grid_y};
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double span = fr.tile_span();
    const auto inside = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    std::vector<V2d> taken = pole_feet(tk);
    for (const auto& [p, r] : fuel_gates) taken.push_back(p);
    const auto free_at = [&](V2d p, double r) { return std::none_of(taken.begin(), taken.end(), [&](V2d q) { return len(q - p) < r; }); };
    const auto by_stop = [&](V2d p) { return std::any_of(stops.begin(), stops.end(), [&](const Stop& s) { return len(s.p - p) < 14; }); };
    int street = 0, homes = 0;
    // the way to the nearest street from there
    const auto to_street = [&](V2d p, V2d& way) {
        double best = 1e9;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(i)]; r.lv == 0 && len(r.p - p) < best) {
                            best = len(r.p - p);
                            const V2d side = right_of(r.d);
                            way = dot(p - r.p, side) > 0 ? side * -1.0 : side;
                        }
        return best < 45;
    };
    for (const V2d q : real_bins()) {
        if (!inside(q)) continue;
        V2d in{};
        if (!to_street(q, in) || area_at(q, 0x1) >= 0 || on_crossing(q)) continue;
        // (mapped in the middle of the lane as often as not: brought to the kerb)
        V2d p = q;
        Beside by = beside(p);
        for (int k = 0; k < 24 && by.side < -1.1; ++k) p = p - in * 0.25, by = beside(p);
        if (!free_at(p, 2.4)) continue;
        taken.push_back(p);
        const unsigned h = hash_of(static_cast<std::int64_t>(q.x * 10), static_cast<std::int64_t>(q.y * 10));
        const auto f = own_bin(h % 3 == 0 ? "contenedor_3200" : "contenedor_1100");
        if (by.gap < 0) put(t, f, p, by.z + (by.side > 0 && by.walk ? 0.25 : 0.10), heading_of(in), {}, 0, true);
        else put(t, f, p, 0, heading_of(in));
        ++street;
    }
    // the low houses' own, at the kerb, a little to one side of the door
    if (const auto mine_ = lots.find(tk); mine_ != lots.end() && !buenos_aires({org.x + span * 0.5, org.y + span * 0.5})) { // (nobody has one there: all of it goes to the street's)
        const auto low = [](const Lot& l) { return l.more.empty() && l.h.floors <= 2 && l.h.height <= 7.5; };
        // (in a place full of houses fewer of them, all over it and not at the first ones only)
        const auto n_low = static_cast<unsigned>(std::count_if(mine_->second.begin(), mine_->second.end(), low));
        const unsigned share = (std::min)(50u, 7500u / (std::max)(1u, n_low));
        for (const auto& l : mine_->second) {
            const unsigned h = hash_of(static_cast<std::int64_t>(l.c.x * 10), static_cast<std::int64_t>(l.c.y * 10));
            if (homes >= 70 || h % 100 >= share || !low(l)) continue;
            // (the ones OpenStreetMap has do not say which way they look: to the street nearest to them. No sheds)
            double big = 0;
            for (std::size_t i = 0; i < l.h.poly.size(); ++i) big += cross(l.h.poly[i], l.h.poly[(i + 1) % l.h.poly.size()]) * 0.5;
            V2d f = l.out * -1.0;
            if (std::fabs(big) < 45 || (len(f) < 0.5 && !to_street(l.c, f))) continue;
            const V2d r = right_of(f);
            V2d p = l.c + r * ((h >> 8) % 2 ? 2.2 : -2.2);
            Beside by = beside(p);
            bool there = false;
            for (int k = 0; k < 110 && !there; ++k) {
                p = p + f * 0.25;
                by = beside(p);
                there = by.edge >= 0 && by.walk && by.gap < 0 && by.side < 0.62;
            }
            if (!there || by.side < 0.2 || !inside(p) || !free_at(p, 1.6) || by_stop(p) || on_crossing(p)) continue;
            for (int k = 0, n = (h >> 12) % 4 == 0 ? 2 : 1; k < n; ++k) {
                const V2d q = p + r * (k * 0.72);
                taken.push_back(q);
                put(t, own_bin("tacho_240"), q, by.z + 0.25, heading_of(f) + static_cast<double>((h >> 16) % 13) - 6.0, {}, 0, true);
                ++homes;
            }
        }
    }
    if (street || homes) log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(street) + " containers, " + std::to_string(homes) + " wheelie bins");
}
