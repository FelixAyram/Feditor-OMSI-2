// Part of route_map_gen.cpp: the signs at the sides of the streets and the plates with their names (route_signs.hpp, name_plates.hpp
// say which and where).

struct Gen::RoadSigns {
    SignForms forms;
    PlateLook look;
    std::vector<SignAt> signs; // of the whole map
    std::vector<NameCorner> corners;
    std::mutex mu;
    std::map<TileKey, std::vector<V2d>> feet; // where a plate's post stands: trees keep off it
};

// The country whose signs the streets have
std::string Gen::sign_country() const {
    if (!land.empty()) return land;
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    return likely_country(pal.style ? pal.style->cc : std::string(), la, lo);
}

std::vector<V2d> Gen::plate_feet(const TileKey& k) const {
    if (!road_signs) return {};
    std::lock_guard<std::mutex> lk(road_signs->mu);
    const auto it = road_signs->feet.find(k);
    return it == road_signs->feet.end() ? std::vector<V2d>{} : it->second;
}

double Gen::off_asphalt(V2d p) const {
    double best = 1e9;
    const auto c = cell(p);
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                for (const int i : it->second) {
                    const auto& r = rs[static_cast<std::size_t>(i)];
                    const V2d v = p - r.p;
                    best = (std::min)(best, (std::fabs(dot(v, r.d)) < 4.1 && len(r.d) > 0.5 ? std::fabs(cross(r.d, v)) : len(v)) - r.road); // (they are up to 8 m apart)
                }
    return best;
}

void Gen::add_signs(map::MapTileData& t) {
    if (opt.decor <= 0) return;
    const TileKey here{t.grid_x, t.grid_y};
    const auto tile_at = [&](V2d p) {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        return k;
    };
    std::call_once(signs_once, [&] {
        const auto s = std::make_shared<RoadSigns>();
        double la = 0, lo = 0;
        fr.to_latlon({0, 0}, la, lo);
        const std::string cc = sign_country();
        s->forms = sign_forms(cc), s->look = plate_look(cc, la, lo);
        std::vector<SignNote> notes;
        for (const auto& q : road_notes)
            if (q.what < 2) notes.push_back({q.p, q.what, q.all});
        std::vector<V2d> across;
        for (const auto& z : zebras)
            if (z.painted && !z.lights) across.push_back(z.p);
        s->signs = plan_signs(net, s->forms, notes, across, left_hand, british);
        s->corners = plan_corners(net);
        int many[static_cast<int>(Board::count)] = {};
        for (const auto& q : s->signs) ++many[static_cast<int>(q.what)];
        log::info("routegen: signs as in \"" + cc + "\": " + std::to_string(many[0]) + " stops, " + std::to_string(many[1]) + " give ways, " + std::to_string(many[3]) + " no entries, " + std::to_string(many[4]) + " of one way, " +
                  std::to_string(many[5]) + " of people crossing; names at " + std::to_string(s->corners.size()) + " corners");
        road_signs = s;
    });
    RoadSigns& rs_ = *road_signs;
    // what stands on the tile already
    std::map<std::pair<int, int>, std::vector<V2d>> full;
    for (const auto& o : t.objects) {
        const V2d p = fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y);
        full[cell(p, 4)].push_back(p);
        if (path_utf8(o.sco_path.filename()).rfind("refugio_parada_", 0) == 0) // (a stop's shelter is some 4 m long)
            for (const double by : {-1.6, 1.6}) full[cell(p + dir_of_heading(o.rotation_deg.x) * by, 4)].push_back(p + dir_of_heading(o.rotation_deg.x) * by);
    }
    for (const V2d p : pole_feet(here)) full[cell(p, 4)].push_back(p);
    auto walked = foot_taken(t); // (barriers, stairs: in meshes whose place is the middle of them all)
    for (int a = -1; a <= 1; ++a) // (and the columns under what is up in the air)
        for (int b = -1; b <= 1; ++b)
            if (const auto it = carried.find({here.first + a, here.second + b}); it != carried.end())
                for (const auto& q : it->second.bents)
                    for (const auto& f : q.feet) walked.push_back({q.p + right_of(q.d) * f.x, (std::max)(f.a, f.b)});
    const auto room = [&](V2d p, double r) { // on nobody's asphalt, off the stops
        if (std::any_of(walked.begin(), walked.end(), [&](const auto& o) { return len(o.first - p) < (std::max)(r, o.second + 0.3); })) return false;
        const auto c = cell(p, 4);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = full.find({c.first + a, c.second + b}); it != full.end())
                    for (const V2d q : it->second)
                        if (len(q - p) < r) return false;
        if (std::any_of(stops.begin(), stops.end(), [&](const Stop& o) { return !o.start_only && len(o.p - p) < 7; })) return false;
        return !on_crossing(p) && off_asphalt(p) > 0.25;
    };
    int n = 0, left_out = 0;
    const auto post = [&](const SignAt& s, double z) {
        const std::string stem = sign_stem(s.what, s.under);
        if (!write_sign_sco(sco_dir, s.what, s.under, rs_.forms, left_hand)) return;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), s.p, z, s.heading, {}, 0, true);
        full[cell(s.p, 4)].push_back(s.p), ++n;
    };
    std::vector<SignAt> mine_;
    for (const auto& s : rs_.signs)
        if (tile_at(s.p) == here) mine_.push_back(s);
    for (const auto& s : at_most(std::move(mine_), 70)) {
        if (s.edge < 0) { // on a roundabout's island
            post(s, on_plate(s.p, net.clusters[static_cast<std::size_t>(s.cluster)].z) + 0.2);
            continue;
        }
        bool ok = false;
        for (const double by : {0.0, 1.2, 2.4, 3.6}) {
            const SignAt q = moved(net, s, by);
            if (q.edge < 0 || tile_at(q.p) != here || !room(q.p, 0.9)) continue;
            post(q, q.verge ? terrain(q.p) : on_street(net.edges[static_cast<std::size_t>(q.edge)], q.s).z + 0.25), ok = true;
            break;
        }
        left_out += !ok;
    }
    // keep right: on the islands of the crossings that are this tile's
    for (std::size_t ci = 0; ci < made.size() && ci < net.clusters.size(); ++ci)
        if (tile_at(net.clusters[ci].c) == here && made[ci].object && made[ci].tile == here && !made[ci].islands.empty()) // (the others' are being made)
            for (const auto& s : island_signs(net, static_cast<int>(ci), made[ci].islands, left_hand))
                if (tile_at(s.p) == here) post(s, on_plate(s.p, net.clusters[ci].z) + 0.24);

    // ---- the streets' names ----
    PlateSheet sheet(rs_.look);
    PlateGround g;
    g.mine = [&](V2d p) { return tile_at(p) == here; };
    g.room = room;
    g.walls = [&](V2d m) {
        std::vector<FrontWall> w;
        const auto c = cell(m, 40);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = lot_at.find({c.first + a, c.second + b}); it != lot_at.end())
                    for (const Lot* l : it->second) {
                        if (l->stock >= 0 || l->bare || !l->skins.empty() || !l->h.street || len(l->c - m) > 45) continue;
                        const auto& p = l->h.poly;
                        const std::size_t was = w.size();
                        for (std::size_t i = 0; i < p.size(); ++i) {
                            const V2d x = p[i], y = p[(i + 1) % p.size()];
                            if (len((x + y) * 0.5 - m) < 30 && (i >= l->h.hidden.size() || l->h.hidden[i] < 1.0)) w.push_back({x, y, 0, l->h.height});
                        }
                        const double z = w.size() > was ? door_level(p) + (l->shops.empty() || l->h.height < 4.6 ? 0.0 : 0.95) : 0.0; // (over a shop's board, not behind it)
                        for (std::size_t i = was; i < w.size(); ++i) w[i].foot = z;
                    }
        return w;
    };
    std::vector<PlateAt> v;
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    for (const auto& c : rs_.corners) {
        const V2d m = net.clusters[static_cast<std::size_t>(c.cluster)].c - org;
        if (m.x < -60 || m.y < -60 || m.x > fr.tile_span() + 60 || m.y > fr.tile_span() + 60) continue;
        for (auto& q : corner_plates(net, c, sheet, rs_.forms, g)) full[cell(q.foot, 4)].push_back(q.foot), v.push_back(std::move(q));
    }
    if (n || !v.empty())
        log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(n) + " signs, " + std::to_string(v.size()) + " plates (" + std::to_string(left_out) + " signs had no room)");
    Image im;
    const std::string of = std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y), tex = "f4_placas_" + of + ".dds";
    std::error_code ec;
    fs::create_directories(sco_dir / "texture", ec);
    if (v.empty() || !sheet.draw(im) || !save_dds(sco_dir / "texture" / tex, im)) return;
    // (in a mesh each fifty metres or so: it goes where it is too far to be read, and a zone made again takes its own)
    std::map<std::pair<int, int>, std::vector<const PlateAt*>> cells;
    constexpr int kCells = 6;
    const auto part = [&](double x) { return (std::clamp)(static_cast<int>(x * kCells / fr.tile_span()), 0, kCells - 1); };
    for (const auto& q : v) cells[{part(q.foot.x - org.x), part(q.foot.y - org.y)}].push_back(&q);
    for (const auto& [cl, list] : cells) {
        const V2d mid = org + V2d{(cl.first + 0.5) * fr.tile_span() / kCells, (cl.second + 0.5) * fr.tile_span() / kCells};
        const PlateAt& near_ = **std::min_element(list.begin(), list.end(), [&](const PlateAt* a, const PlateAt* b) { return len(a->foot - mid) < len(b->foot - mid); });
        const V2d c = near_.foot;
        const double z0 = near_.z;
        const std::string stem = "placas_" + of + "_" + std::to_string(cl.first) + "_" + std::to_string(cl.second);
        if (!write_plates_sco(sco_dir, stem, tex, plates_mesh(sheet, list, c, z0, fr.scale(t.grid_y)), 170)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), c, z0, 0, {}, 0, true);
    }
    std::lock_guard<std::mutex> lk(rs_.mu);
    for (const auto& q : v)
        if (!q.legs.empty()) rs_.feet[here].push_back(q.foot);
}
