// Part of route_map_gen.cpp: what a beach, a wood and a square have besides trees and benches: tents, umbrellas, lifeguards'
// towers, boards over the sand, rocks, fallen logs, tables. Drawn here, all of a 64 m cell in one mesh.

namespace {
using V3 = std::array<double, 3>;
void add_face(o3d::WritableMesh& m, std::initializer_list<V3> p, int band, bool both) { // three or four corners, in turn
    const V3* v = p.begin();
    const V3 a{v[1][0] - v[0][0], v[1][1] - v[0][1], v[1][2] - v[0][2]}, b{v[2][0] - v[0][0], v[2][1] - v[0][1], v[2][2] - v[0][2]};
    V3 n{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-9) return;
    for (int side = 0; side < (both ? 2 : 1); ++side) {
        const auto at = static_cast<std::uint32_t>(m.vertices.size());
        const double s = side ? -1 / l : 1 / l;
        std::uint32_t i = 0;
        for (const V3& q : p) {
            o3d::Vertex x{};
            for (std::size_t c = 0; c < 3; ++c) x.position[c] = static_cast<float>(q[c]), x.normal[c] = static_cast<float>(n[c] * s);
            x.uv[0] = i == 1 || i == 2 ? 1.f : 0.f;
            x.uv[1] = (static_cast<float>(band) + (i >= 2 ? 0.1f : 0.9f)) / 8.f;
            m.vertices.push_back(x);
            ++i;
        }
        for (std::uint32_t k = 1; k + 1 < i; ++k) {
            if (side) m.triangles.push_back({at, at + k + 1, at + k, 0});
            else m.triangles.push_back({at, at + k, at + k + 1, 0});
        }
    }
}
V3 at3(V2d p, double z) { return {p.x, p.y, z}; }

// (the colours of f4_plaza.bmp: 0 stone, 1 dark grey, 2 sand, 3 red, 4 blue, 5 yellow, 6 wood, 7 white)
void add_tent(o3d::WritableMesh& m, V2d c, V2d sea, double z, int band) { // a canvas one of a row, open towards the sea
    const V2d r = right_of(sea);
    const V2d bl = c - sea * 1.0 - r * 0.97, br = c - sea * 1.0 + r * 0.97, fl = c + sea * 1.0 - r * 0.97, fr = c + sea * 1.0 + r * 0.97;
    const double up = z + 1.75, top = z + 2.35;
    add_face(m, {at3(br, z - 0.3), at3(bl, z - 0.3), at3(bl, up), at3(br, up)}, 7, true);
    add_face(m, {at3(bl, z - 0.3), at3(fl, z - 0.3), at3(fl, up), at3(bl, up)}, band, true);
    add_face(m, {at3(fr, z - 0.3), at3(br, z - 0.3), at3(br, up), at3(fr, up)}, band, true);
    const V2d rb = c - sea * 1.05, rf = c + sea * 1.3;
    add_face(m, {at3(bl, up), at3(fl + sea * 0.3, up), at3(rf, top), at3(rb, top)}, band, true);
    add_face(m, {at3(fr + sea * 0.3, up), at3(br, up), at3(rb, top), at3(rf, top)}, 7, true);
}
void add_rock(o3d::WritableMesh& m, V2d c, double z, double w, unsigned h) { // seven sides, no two alike, drawn in towards its top
    constexpr int kSides = 7;
    V3 low[kSides], high[kSides];
    for (int i = 0; i < kSides; ++i) {
        const unsigned q = hash_of(h, i);
        const double a = (i + 0.01 * (q % 50)) * kPi * 2 / kSides, r = w * (0.75 + 0.01 * ((q >> 6) % 50)), t = r * (0.45 + 0.01 * ((q >> 12) % 25));
        low[i] = at3(c + V2d{std::cos(a), std::sin(a)} * r, z - 0.4), high[i] = at3(c + V2d{std::cos(a), std::sin(a)} * t, z + w * (0.45 + 0.01 * ((q >> 18) % 30)));
    }
    const V3 top = at3(c, z + w * 0.72);
    for (int i = 0; i < kSides; ++i) {
        const int j = (i + 1) % kSides;
        add_face(m, {low[i], low[j], high[j], high[i]}, 1, false);
        add_face(m, {high[i], high[j], top}, 1, false);
    }
}
void add_umbrella(o3d::WritableMesh& m, V2d c, double z, int band, unsigned h) {
    add_block(m, c, {1, 0}, 0.025, 0.025, z - 0.3, z + 2.25, 7);
    constexpr int kSides = 8;
    const double turn = 0.1 * (h % 8);
    for (int i = 0; i < kSides; ++i) {
        const double a = turn + i * kPi * 2 / kSides, b = turn + (i + 1) * kPi * 2 / kSides;
        add_face(m, {at3(c + V2d{std::cos(a), std::sin(a)} * 1.2, z + 1.9), at3(c + V2d{std::cos(b), std::sin(b)} * 1.2, z + 1.9), at3(c, z + 2.35)}, i % 2 ? 7 : band, true);
    }
}
void add_lounger(o3d::WritableMesh& m, V2d c, V2d sea, double z, int band) { // its foot to the sea
    const V2d r = right_of(sea);
    add_block(m, c + sea * 0.2, sea, 0.7, 0.3, z + 0.26, z + 0.33, band);
    for (const double s : {-0.45, 0.8}) add_block(m, c + sea * s, r, 0.28, 0.03, z - 0.1, z + 0.26, 7);
    const V2d a = c - sea * 0.5, b = c - sea * 1.0;
    add_face(m, {at3(a - r * 0.3, z + 0.33), at3(a + r * 0.3, z + 0.33), at3(b + r * 0.3, z + 0.85), at3(b - r * 0.3, z + 0.85)}, band, true);
}
void add_tower(o3d::WritableMesh& m, V2d c, V2d sea, double z) { // a lifeguard's: a hut on legs, its flag
    const V2d r = right_of(sea);
    for (const double a : {-0.9, 0.9})
        for (const double b : {-0.9, 0.9}) add_block(m, c + sea * a + r * b, sea, 0.07, 0.07, z - 0.6, z + 1.7, 6);
    add_block(m, c + sea * 0.35, sea, 1.45, 1.1, z + 1.7, z + 1.82, 6);
    add_block(m, c - sea * 0.95, r, 1.0, 0.05, z + 1.82, z + 3.6, 7);
    for (const double b : {-0.95, 0.95}) add_block(m, c - sea * 0.1 + r * b, sea, 0.9, 0.05, z + 1.82, z + 3.6, 7);
    add_block(m, c + sea * 0.75, r, 1.0, 0.04, z + 1.82, z + 2.7, 3);
    add_block(m, c + sea * 0.1, sea, 1.35, 1.25, z + 3.6, z + 3.72, 3);
    for (int i = 0; i < 6; ++i) add_block(m, c - sea * (1.25 + i * 0.24) , r, 0.4, 0.1, z + 1.45 - i * 0.28, z + 1.52 - i * 0.28, 6);
    add_block(m, c + sea * 0.9 + r * 1.0, sea, 0.03, 0.03, z + 1.82, z + 6.2, 7);
    add_block(m, c + sea * 0.9 + r * 1.42, r, 0.4, 0.01, z + 5.5, z + 6.1, 5);
}
void add_net(o3d::WritableMesh& m, V2d c, V2d d, double z) { // beach volleyball: 16 x 8 m along d
    const V2d r = right_of(d);
    for (const double s : {-4.8, 4.8}) add_block(m, c + r * s, d, 0.06, 0.06, z - 0.5, z + 2.5, 5);
    for (int i = 0; i < 5; ++i) add_block(m, c, r, 4.75, 0.008, z + 1.45 + i * 0.24, z + (i == 4 ? 2.47 : 1.475 + i * 0.24), i == 4 ? 7 : 1);
    for (const double s : {-4.0, 4.0}) add_block(m, c + r * s, d, 8.0, 0.03, z - 0.05, z + 0.03, 4);
    for (const double s : {-8.0, 8.0}) add_block(m, c + d * s, r, 4.0, 0.03, z - 0.05, z + 0.03, 4);
}
void add_table(o3d::WritableMesh& m, V2d c, V2d d, double z, bool wood) { // with a bench on either side
    const V2d r = right_of(d);
    const double l = wood ? 0.9 : 0.42;
    add_block(m, c, d, l, 0.38, z + 0.68, z + 0.75, wood ? 6 : 0);
    if (wood)
        for (const double s : {-0.65, 0.65}) add_block(m, c + d * s, r, 0.72, 0.05, z - 0.3, z + 0.68, 6);
    else add_block(m, c, d, 0.1, 0.1, z - 0.3, z + 0.68, 0);
    for (const double s : {-0.72, 0.72}) {
        add_block(m, c + r * s, d, wood ? 0.9 : 0.24, 0.14, z + 0.40, z + 0.46, wood ? 6 : 0);
        if (!wood) add_block(m, c + r * s, d, 0.08, 0.08, z - 0.3, z + 0.40, 0);
    }
}
void add_pergola(o3d::WritableMesh& m, V2d c, V2d d, double z) { // 7 x 3 m of posts and beams, a bench under it
    const V2d r = right_of(d);
    for (const double a : {-3.2, 0.0, 3.2})
        for (const double b : {-1.4, 1.4}) add_block(m, c + d * a + r * b, d, 0.09, 0.09, z - 0.5, z + 2.5, 7);
    for (const double b : {-1.4, 1.4}) add_block(m, c + r * b, d, 3.6, 0.06, z + 2.5, z + 2.68, 6);
    for (int i = 0; i < 9; ++i) add_block(m, c + d * (i * 0.85 - 3.4), r, 1.8, 0.04, z + 2.68, z + 2.8, 6);
    add_block(m, c + r * 1.0, d, 1.4, 0.2, z + 0.4, z + 0.47, 6);
    for (const double a : {-1.1, 1.1}) add_block(m, c + r * 1.0 + d * a, r, 0.17, 0.06, z - 0.3, z + 0.4, 0);
}
// A pitch of a camp site, d along it: 0 a mobile home with its veranda, 1 a caravan and its awning, 2 a tent.
void add_pitch(o3d::WritableMesh& m, V2d c, V2d d, double z, int what, int band) {
    const V2d r = right_of(d);
    const auto roof = [&](V2d o, double l, double w, double low, double high, int b) { // two slopes along d and the ends under them
        const V2d a0 = o - d * l - r * w, a1 = o + d * l - r * w, b0 = o - d * l + r * w, b1 = o + d * l + r * w, t0 = o - d * l, t1 = o + d * l;
        add_face(m, {at3(a0, low), at3(a1, low), at3(t1, high), at3(t0, high)}, b, true);
        add_face(m, {at3(b1, low), at3(b0, low), at3(t0, high), at3(t1, high)}, b, true);
        add_face(m, {at3(a0, low), at3(b0, low), at3(t0, high)}, b, true);
        add_face(m, {at3(a1, low), at3(b1, low), at3(t1, high)}, b, true);
    };
    if (what == 0) {
        const V2d o = c - r * 0.9;
        add_block(m, o, d, 3.8, 1.45, z - 0.4, z + 0.35, 1);
        add_block(m, o, d, 3.9, 1.5, z + 0.35, z + 2.6, 7);
        roof(o, 4.05, 1.7, z + 2.6, z + 3.15, band);
        for (const double at : {-2.4, 0.2, 2.6}) add_block(m, o + r * 1.51 + d * at, d, at > 0 && at < 1 ? 0.42 : 0.6, 0.02, at > 0 && at < 1 ? z + 0.4 : z + 1.25, z + 2.25, 1);
        for (const double at : {-2.4, 2.4}) add_block(m, o - r * 1.51 + d * at, d, 0.6, 0.02, z + 1.25, z + 2.25, 1);
        add_block(m, o + r * 2.6, d, 2.4, 1.1, z - 0.3, z + 0.3, 6);
        for (const double at : {-2.3, 2.3}) add_block(m, o + r * 3.6 + d * at, d, 0.05, 0.05, z + 0.3, z + 2.35, 7);
        add_face(m, {at3(o + r * 1.5 - d * 2.4, z + 2.6), at3(o + r * 1.5 + d * 2.4, z + 2.6), at3(o + r * 3.7 + d * 2.4, z + 2.3), at3(o + r * 3.7 - d * 2.4, z + 2.3)}, band, true);
    } else if (what == 1) {
        const V2d o = c - r * 1.2;
        add_block(m, o, d, 2.5, 1.1, z + 0.45, z + 2.55, 7);
        add_block(m, o, d, 2.52, 1.12, z + 1.0, z + 1.12, band);
        for (const double at : {-1.6, 1.6}) add_block(m, o + r * 1.11 + d * at, d, 0.45, 0.02, z + 1.4, z + 2.1, 1);
        add_block(m, o - d * 0.2, r, 1.0, 0.32, z - 0.05, z + 0.55, 1);
        add_block(m, o + d * 3.1, d, 0.65, 0.05, z + 0.4, z + 0.5, 1);
        const V2d q = o + r * 2.35;
        add_face(m, {at3(o + r * 1.1 - d * 2.0, z + 2.5), at3(o + r * 1.1 + d * 2.0, z + 2.5), at3(q + r * 1.2 + d * 2.0, z + 2.0), at3(q + r * 1.2 - d * 2.0, z + 2.0)}, band, true);
        for (const double s : {-2.0, 2.0}) add_face(m, {at3(o + r * 1.1 + d * s, z - 0.2), at3(q + r * 1.2 + d * s, z - 0.2), at3(q + r * 1.2 + d * s, z + 2.0), at3(o + r * 1.1 + d * s, z + 2.5)}, band, true);
    } else {
        roof(c, 1.9, 1.35, z - 0.1, z + 1.75, band);
        add_block(m, c + d * 2.9, r, 0.42, 0.3, z + 0.62, z + 0.68, 7);
        add_block(m, c + d * 2.9, r, 0.05, 0.05, z - 0.2, z + 0.62, 1);
    }
}
} // namespace

// Is it the sand of a playground, or of a pitch laid on it?
bool Gen::sand_pit(const Area& a) {
    if (a.use == Use::none || !a.tags) return false;
    const std::string& s = tag(*a.tags, "surface");
    if (a.use == Use::playground) return s.empty() || s == "sand";
    return a.use == Use::pitch && (s == "sand" || tag(*a.tags, "sport").find("beach") != std::string::npos);
}
bool Gen::in_sand_pit(V2d p) const {
    const auto it = area_grid.find(cell(p, 100));
    return it != area_grid.end() && std::any_of(it->second.begin(), it->second.end(), [&](int i) {
               const auto& a = areas[static_cast<std::size_t>(i)];
               return sand_pit(a) && in_area(a, p);
           });
}

// What was put, with the room it takes: the trees keep off it.
std::vector<std::pair<V2d, double>> Gen::add_outdoors(map::MapTileData& t) {
    std::vector<std::pair<V2d, double>> put_here;
    const V2d org = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), k = fr.scale(t.grid_y);
    const auto inside = [&](V2d p) { return p.x >= org.x && p.y >= org.y && p.x < org.x + span && p.y < org.y + span; };
    const auto here = [&](const Area& a) { return a.hi.x >= org.x && a.hi.y >= org.y && a.lo.x <= org.x + span && a.lo.y <= org.y + span; };
    if (std::none_of(areas.begin(), areas.end(), [&](const Area& a) { return (a.kind == 8 || a.kind == 4 || a.use == Use::park || a.use == Use::plaza || a.use == Use::camp) && here(a); })) return put_here;
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, double>>> full; // by 8 m
    const auto room = [&](V2d p, double r) {
        const auto c = cell(p, 8);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = full.find({c.first + a, c.second + b}); it != full.end())
                    for (const auto& [q, w] : it->second)
                        if (len(q - p) < w + r) return false;
        return true;
    };
    const auto take = [&](V2d p, double r) { full[cell(p, 8)].push_back({p, r}), put_here.push_back({p, r}); };
    for (const auto& o : t.objects) {
        const auto name = path_utf8(o.sco_path.filename());
        if (name.rfind("casas_", 0) == 0 || name.rfind("pasos_", 0) == 0 || name.rfind("bordes_", 0) == 0 || name.rfind("tumbas_", 0) == 0 || name.rfind("via_", 0) == 0 || name.rfind("muelle_", 0) == 0 || name.rfind("cruce_", 0) == 0 || name.rfind("placas_", 0) == 0) continue;
        full[cell(fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y), 8)].push_back({fr.from_file({o.position.x, o.position.y}, t.grid_x, t.grid_y), name.rfind("juegos", 0) == 0 ? 5.5 : name.rfind("refugio_parada_", 0) == 0 ? 2.8 : 1.0});
    }
    for (const auto& s : stops)
        if (inside(s.p)) full[cell(s.p, 8)].push_back({s.p, 3.5});
    for (const auto& [p, r] : foot_taken(t)) full[cell(p, 8)].push_back({p, r});
    if (const auto it = deck_keep.find({t.grid_x, t.grid_y}); it != deck_keep.end())
        for (const auto& [p, r] : it->second) full[cell(p, 8)].push_back({p, (std::min)(r, 2.6)});
    std::map<std::pair<int, int>, o3d::WritableMesh> cells;
    std::map<std::pair<int, int>, double> level;
    const auto mid = [&](std::pair<int, int> c) { return V2d{org.x + (c.first + 0.5) * 64.0, org.y + (c.second + 0.5) * 64.0}; };
    // draw(mesh, where in it, height of the ground there)
    const auto draw = [&](V2d p, auto&& what) {
        const std::pair<int, int> q{static_cast<int>((p.x - org.x) / 64.0), static_cast<int>((p.y - org.y) / 64.0)};
        const V2d c = mid(q);
        const auto it = level.find(q);
        const double z0 = it == level.end() ? level[q] = terrain(c) : it->second;
        auto& m = cells[q];
        if (m.materials.empty()) place_materials(m);
        what(m, (p - c) * k, terrain(p) - z0);
    };
    // open ground: no street, house, water, leaves nor path on it
    const auto open_at = [&](V2d p, double r, double walk) {
        if (!inside(p) || area_at(p, 0x3) >= 0 || road_gap(p) < r + 0.8 || on_crossing(p) || walk_near(p, r + walk) || !room(p, r)) return false;
        if (double w = 0; water_level(p, w) && terrain(p) < w + 0.15) return false;
        return grows(p) != Greenery::crown;
    };
    const auto sandy = [&](V2d p) { // (no photo: as the map says)
        const int g = grows(p);
        if (g < 0) return true;
        if (g != Greenery::other) return false;
        const Rgb c = clear_color(p, 1);
        return light_of(c) < 45 || light_of(c) > 175 || c.r > c.b * 1.05f; // (in the shade, a white tent, sand: not a grey terrace)
    };
    // the resorts the map has as a point: 44 x 26 m of the sand by it
    std::vector<Area> spots;
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty() || tag(n.tags, "leisure") != "beach_resort") continue;
        const V2d p = fr.to_plane(n.lat, n.lon);
        const Shore* s = nullptr;
        if (p.x < org.x - 120 || p.y < org.y - 120 || p.x > org.x + span + 120 || p.y > org.y + span + 120 || shore_gap(p, 120, &s) > 1e8 || !s) continue;
        Area a;
        const V2d in = s->in, d = right_of(in), c = s->p - in * (std::clamp)(dot(s->p - p, in), 30.0, 45.0);
        a.p = {c - d * 22.0 - in * 13.0, c + d * 22.0 - in * 13.0, c + d * 22.0 + in * 13.0, c - d * 22.0 + in * 13.0};
        a.lo = a.hi = a.p.front();
        for (const auto& q : a.p) a.lo = {(std::min)(a.lo.x, q.x), (std::min)(a.lo.y, q.y)}, a.hi = {(std::max)(a.hi.x, q.x), (std::max)(a.hi.y, q.y)};
        a.kind = 8, a.use = Use::resort, a.tags = &n.tags, a.id = id;
        spots.push_back(std::move(a));
    }
    std::vector<const Area*> sands; // the resorts first: their rows take the room the umbrellas would
    for (const auto& a : spots) sands.push_back(&a);
    for (const auto& a : areas)
        if (a.kind == 8 && here(a)) sands.push_back(&a);
    std::stable_sort(sands.begin(), sands.end(), [](const Area* a, const Area* b) { return a->use == Use::resort && b->use != Use::resort; });
    int tents = 0, shades = 0, towers = 0, stones = 0, boards = 0, logs = 0, sets = 0, pitches = 0;
    for (const Area* one : sands) {
        const Area& a = *one;
        const double x0 = (std::max)(a.lo.x, org.x), x1 = (std::min)(a.hi.x, org.x + span), y0 = (std::max)(a.lo.y, org.y), y1 = (std::min)(a.hi.y, org.y + span);
        const unsigned h = hash_of(a.id);
        if (a.use == Use::rock) {
            if (tag(*a.tags, "natural") != "bare_rock") continue; // (shingle and gravel are the ground's)
            for (double y = std::floor(y0 / 4) * 4; y < y1; y += 4)
                for (double x = std::floor(x0 / 4) * 4; x < x1 && stones < 260; x += 4) {
                    const unsigned q = hash_of(static_cast<std::int64_t>(x), static_cast<std::int64_t>(y));
                    const V2d p{x + 0.1 * (q % 34), y + 0.1 * ((q >> 6) % 34)};
                    if (q % 100 < 45 || !in_area(a, p) || !open_at(p, 0.6, 0.6) || !near_street(p, 130)) continue;
                    draw(p, [&](o3d::WritableMesh& m, V2d c, double z) {
                        const double w = 0.4 + 0.1 * ((q >> 12) % 8);
                        add_rock(m, c, z, w, q);
                        if (q % 2) add_rock(m, c + dir_of_heading(static_cast<double>(q % 360)) * (w * 1.3), z, w * 0.55, q + 1);
                    });
                    ++stones;
                }
            continue;
        }
        if (a.use != Use::beach && a.use != Use::resort) continue;
        const Turned b = box_of(a.p);
        const Shore* s = nullptr;
        const V2d sea = shore_gap(b.c, 240, &s) < 1e8 && s ? s->in : right_of(b.d), d = right_of(sea);
        static constexpr int kCloth[] = {4, 3, 5, 4};
        const int cloth = kCloth[h % 4];
        if (a.use == Use::resort) { // rows of tents, their mouths to the sea; an aisle every twelve
            double u0 = 1e18, u1 = -1e18, v0 = 1e18, v1 = -1e18;
            for (const auto& q : a.p) {
                u0 = (std::min)(u0, dot(q, d)), u1 = (std::max)(u1, dot(q, d));
                v0 = (std::min)(v0, dot(q, sea)), v1 = (std::max)(v1, dot(q, sea));
            }
            for (double v = v1 - 3; v > v0 + 1.5; v -= 5.4)
                for (int i = 0; u0 + 2 + i * 2.05 < u1 - 1 && tents < 420; ++i) {
                    if (i % 14 >= 12) continue;
                    const V2d p = d * (u0 + 2 + i * 2.05) + sea * v;
                    if (!inside(p) || !in_area(a, p) || !in_area(a, p - sea * 1.2) || !open_at(p, 0.95, 0.4) || !sandy(p) || shore_gap(p, 14) < 14 || !near_street(p, 180)) continue;
                    draw(p, [&](o3d::WritableMesh& m, V2d c, double z) { add_tent(m, c, sea, z, cloth); });
                    take(p, 1.0);
                    ++tents;
                }
        }
        for (double y = std::floor(y0 / 7) * 7; y < y1; y += 7) // umbrellas: most of them by the water
            for (double x = std::floor(x0 / 7) * 7; x < x1 && shades < 240; x += 7) {
                const unsigned q = hash_of(static_cast<std::int64_t>(x) + 7, static_cast<std::int64_t>(y));
                const V2d p{x + 0.1 * (q % 45), y + 0.1 * ((q >> 7) % 45)};
                if (!inside(p) || !in_area(a, p)) continue;
                const Shore* w = nullptr;
                const double far_ = shore_gap(p, 48, &w);
                if (far_ < 8 || (q >> 14) % 100 >= (far_ < 1e8 ? 34u : 5u) || !open_at(p, 1.6, 0.6) || !sandy(p) || !near_street(p, 180)) continue;
                const V2d to = w ? w->in : sea;
                const int band = kCloth[(q >> 20) % 4];
                draw(p, [&](o3d::WritableMesh& m, V2d c, double z) {
                    add_umbrella(m, c, z, band, q);
                    for (unsigned n = 0; n < 1 + (q >> 23) % 2; ++n) add_lounger(m, c + right_of(to) * (n ? 0.75 : -0.75), to, z, n ? 7 : band);
                });
                take(p, 1.6);
                ++shades;
            }
    }
    const auto beach_at = [&](V2d p) {
        const int i = area_at(p, 1u << 8);
        return i >= 0 && (areas[static_cast<std::size_t>(i)].use == Use::beach || areas[static_cast<std::size_t>(i)].use == Use::resort);
    };
    std::vector<V2d> posts;
    for (std::size_t i = 0; i < shore.size(); i += 100) { // every 75 m of the water's edge
        const Shore& s = shore[i];
        if (s.paved || s.wide < 15) continue;
        const bool tower = (i / 100) % 2 == 0;
        const V2d p = s.p - s.in * (tower ? 13.0 : 28.0), d = right_of(s.in);
        if (!inside(p) || !beach_at(p) || !near_street(p, 200)) continue;
        if (tower) {
            if (!open_at(p, 2.0, 0.5) || std::any_of(posts.begin(), posts.end(), [&](V2d q) { return len(q - p) < 110; })) continue;
            posts.push_back(p);
            draw(p, [&](o3d::WritableMesh& m, V2d c, double z) { add_tower(m, c, s.in, z); });
            take(p, 2.2);
            ++towers;
        } else {
            bool ok = (i / 100) % 4 == 1 && open_at(p, 4.0, 0);
            for (const double a : {-8.0, 0.0, 8.0})
                for (const double b : {-4.0, 4.0}) ok = ok && beach_at(p + d * a + s.in * b) && room(p + d * a + s.in * b, 0.5) && std::fabs(terrain(p + d * a + s.in * b) - terrain(p)) < 0.8;
            if (!ok) continue;
            draw(p, [&](o3d::WritableMesh& m, V2d c, double z) { add_net(m, c, d, z); });
            for (const double a : {-6.0, 0.0, 6.0}) take(p + d * a, 4.0);
        }
    }
    for (const auto& w : walks) { // the ways down to the water: boards
        if (boards >= 420) break;
        if (!inside(w.p) || !beach_at(w.p) || area_at(w.p, 0x3) >= 0 || road_gap(w.p) < 0.4 || shore_gap(w.p, 4) < 4 || !near_street(w.p, 180) || !sandy(w.p)) continue;
        draw(w.p, [&](o3d::WritableMesh& m, V2d c, double z) { add_block(m, c, w.d, 1.03 * k, 0.8, z - 0.4, z + 0.05, 6); });
        ++boards;
    }
    for (const auto& a : areas) {
        if (!here(a)) continue;
        const double x0 = (std::max)(a.lo.x, org.x), x1 = (std::min)(a.hi.x, org.x + span), y0 = (std::max)(a.lo.y, org.y), y1 = (std::min)(a.hi.y, org.y + span);
        const unsigned h = hash_of(a.id);
        if (a.kind == 4) { // what lies about in a wood, where a street or a path sees it
            for (double y = std::floor(y0 / 17) * 17; y < y1; y += 17)
                for (double x = std::floor(x0 / 17) * 17; x < x1 && logs < 160; x += 17) {
                    const unsigned q = hash_of(static_cast<std::int64_t>(x) + 3, static_cast<std::int64_t>(y));
                    const V2d p{x + 0.1 * (q % 150), y + 0.1 * ((q >> 8) % 150)};
                    if (q % 100 < 58 || !inside(p) || !in_area(a, p) || area_at(p, 0x3) >= 0 || road_gap(p) < 2.5 || on_crossing(p) || walk_near(p, 1.8) || !room(p, 1.2) || !near_street(p, 70)) continue;
                    const V2d d = dir_of_heading(static_cast<double>(q % 360));
                    draw(p, [&](o3d::WritableMesh& m, V2d c, double z) {
                        const unsigned what = (q >> 16) % 5;
                        if (what < 2) add_block(m, c, d, 1.1 + 0.1 * ((q >> 19) % 14), 0.17, z - 0.1, z + 0.28, 6);
                        else if (what == 2) add_block(m, c, d, 0.24, 0.22, z - 0.3, z + 0.42, 6);
                        else {
                            add_rock(m, c, z, 0.5, q);
                            add_rock(m, c + d * 0.65, z, 0.28, q + 1);
                        }
                    });
                    take(p, 1.0);
                    ++logs;
                }
        }
        if (a.use == Use::camp) { // two rows back to back, then a lane: most of them holiday homes, as by the sea in Italy
            const Turned b = box_of(a.p);
            const V2d d = b.d, r = right_of(d);
            double u0 = 1e18, u1 = -1e18, v0 = 1e18, v1 = -1e18;
            for (const auto& q : a.p) {
                u0 = (std::min)(u0, dot(q, d)), u1 = (std::max)(u1, dot(q, d));
                v0 = (std::min)(v0, dot(q, r)), v1 = (std::max)(v1, dot(q, r));
            }
            const bool vans = tag(*a.tags, "tourism") == "caravan_site", tents_only = tag(*a.tags, "caravans") == "no";
            static constexpr int kCanvas[] = {4, 4, 3, 7, 6, 4, 5, 3};
            int row = 0;
            for (double v = v0 + 5; v < v1 - 4; v += row % 2 ? 9.0 : 14.5, ++row)
                for (int i = 0; u0 + 6 + i * 10.0 < u1 - 5 && pitches < 420; ++i) {
                    const V2d p = d * (u0 + 6 + i * 10.0) + r * v;
                    if (!inside(p)) continue;
                    const unsigned q = hash_of(a.id * 31 + row, i);
                    const int kind = tents_only ? 2 : vans ? 1 : q % 100 < 55 ? 0 : q % 100 < 78 ? 1 : 2;
                    if (q % 11 == 0) continue; // (nobody there)
                    bool ok = open_at(p, 3.4, 0.3) && near_street(p, 220);
                    for (const V2d o : {d * 4.2, d * -4.2, r * 3.4, r * -3.4}) ok = ok && in_area(a, p + o) && area_at(p + o, 0x3) < 0 && std::fabs(terrain(p + o) - terrain(p)) < 0.7;
                    if (!ok) continue;
                    const V2d face = d * (row % 2 ? -1.0 : 1.0); // (its veranda to the lane)
                    draw(p, [&](o3d::WritableMesh& m, V2d c, double z) { add_pitch(m, c, face, z, kind, kCanvas[(q >> 8) % 8]); });
                    take(p, 3.6);
                    ++pitches;
                }
            continue;
        }
        if (a.use != Use::park && a.use != Use::plaza) continue;
        const double size = area_size(a.p);
        if (size < 900) continue;
        const Turned b = box_of(a.p);
        const auto free_at = [&](V2d p, double r) {
            for (const V2d o : {V2d{0, 0}, V2d{r, 0}, V2d{-r, 0}, V2d{0, r}, V2d{0, -r}})
                if (!in_area(a, p + o)) return false;
            return open_at(p, r, 0.7) && !in_sand_pit(p) && near_street(p, 120);
        };
        if (size > 3500 && (h >> 7) % 2)
            if (const V2d p = b.c - b.d * (b.l * 0.28); free_at(p, 4.0)) {
                draw(p, [&](o3d::WritableMesh& m, V2d c, double z) { add_pergola(m, c, b.d, z); });
                take(p, 4.0), ++sets;
            }
        const int most = (std::min)(6, 1 + static_cast<int>(size / 2500));
        for (int i = 0, n = 0; i < 40 && n < most; ++i) { // tables, not far from a path
            const unsigned q = hash_of(a.id * 41 + 5, i);
            const V2d p = b.c + b.d * (b.l * (0.001 * (q % 1000) - 0.5)) + right_of(b.d) * (b.w * (0.001 * ((q >> 10) % 1000) - 0.5));
            if (!free_at(p, 1.4) || (walks.size() && !walk_near(p, 9) && i < 25)) continue;
            draw(p, [&](o3d::WritableMesh& m, V2d c, double z) { add_table(m, c, dir_of_heading(static_cast<double>(q % 180)), z, a.use == Use::park); });
            take(p, 1.6), ++n, ++sets;
        }
    }
    for (auto& [q, m] : cells) {
        const std::string stem = "afuera_" + std::to_string(t.grid_x) + "_" + std::to_string(t.grid_y) + "_" + std::to_string(q.first) + "_" + std::to_string(q.second);
        if (m.triangles.empty() || !write_house_sco(sco_dir, stem, std::move(m), true)) continue;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        }
        put(t, sco_dir / (stem + ".sco"), mid(q), level[q], 0, {}, 0, true);
    }
    if (!cells.empty())
        log::info("routegen: tile " + std::to_string(t.grid_x) + " " + std::to_string(t.grid_y) + ": " + std::to_string(tents) + " beach tents, " + std::to_string(shades) + " umbrellas, " +
                  std::to_string(towers) + " lifeguards, " + std::to_string(boards) + " boards, " + std::to_string(stones) + " rocks, " + std::to_string(logs) + " logs, " + std::to_string(sets) + " tables, " + std::to_string(pitches) + " pitches");
    return put_here;
}
