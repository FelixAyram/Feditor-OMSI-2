// Part of route_map_gen.cpp: the recipe a generated map keeps, and adding tiles to it later.
//
// The recipe (maps\<map>\feditor_recorrido.txt) says how the map was made and which spline is which street. For new
// tiles the network is built again round them (the tiles beside them included), what is laid already is taken from
// the map's own .map files, and only what is missing is laid, starting where the old streets end. Nothing that exists
// is written: new tiles are made in a folder apart and moved in at the end, then global.cfg gets its new entries.

namespace {

constexpr const char* kRecipe = "feditor_recorrido.txt";

struct Recipe {
    Options opt;
    bool metro = false; // (it says whether it has one)
    Options whole; // opt and all else it was made with: the lines (none in a map made up to 1.41), the bus, the times
    double lat = 0, lon = 0;
    bool left_hand = false, far_lights = false;
    Palette pal;
    std::string lib; // Splines\<lib>, Sceneryobjects\<lib>
    std::vector<std::vector<std::int64_t>> routes;
    std::set<std::pair<std::int64_t, std::int64_t>> apart;
    std::map<std::pair<std::int64_t, std::int64_t>, double> mouths; // (Gen::mouths, corner_r)
    std::map<std::int64_t, float> corner_r;
    std::vector<Cluster> clusters;
    std::vector<char> made; // by cluster: on one of the map's tiles (its crossing is there, or was left out)
    std::vector<Edge> edges; // their pieces: only id and kind
    std::string text;
    std::string land; // (Gen::land, land_up; not in older maps)
    double land_up = std::numeric_limits<double>::quiet_NaN();
};

void put_cluster(std::ostream& o, const Cluster& c, bool made) {
    o << "c " << made << ' ' << c.joint << ' ' << c.round << ' ' << c.mini << ' ' << c.c.x << ' ' << c.c.y << ' ' << c.z << ' ' << c.lift << ' ' << c.ring_r << ' ' << c.ring_w << ' '
      << c.ring_lanes << ' ' << c.nodes.size();
    for (const auto n : c.nodes) o << ' ' << n;
    o << '\n';
}
void put_edge(std::ostream& o, const Edge& e, int first_cluster) {
    const auto& k = e.cls;
    o << "e " << e.a + first_cluster << ' ' << e.b + first_cluster << ' ' << e.oneway << ' ' << e.on_route << ' ' << e.roundabout << ' ' << e.bridge << ' ' << e.tunnel << ' ' << e.layer << ' '
      << e.way << ' ' << k.fwd << ' ' << k.back << ' ' << k.lane_dm << ' ' << k.park_l_dm << ' ' << k.park_r_dm << ' ' << k.side_l_dm << ' ' << k.side_r_dm << ' ' << k.rank << ' ' << k.bus_lane
      << ' ' << k.bus_f << ' ' << k.bus_b << ' ' << e.osm.size();
    for (const auto n : e.osm) o << ' ' << n;
    o << ' ' << e.pieces.size();
    for (const auto& p : e.pieces) o << ' ' << p.id << ' ' << p.form();
    o << ' ' << k.surf << ' ' << k.cyc_l_dm << ' ' << k.cyc_r_dm << ' ' << k.tone << ' ' << k.walk << ' ' << k.yellow; // (last: maps made before them do not have them)
    o << '\n';
}

std::string line_rest(const std::string& l) { // what follows the first word
    const auto at = l.find(' ');
    std::string t = at == std::string::npos ? std::string() : l.substr(at + 1);
    while (!t.empty() && t.back() == '\r') t.pop_back();
    return t;
}
std::vector<std::string> line_parts(const std::string& l) { // (between tabs)
    std::vector<std::string> v{""};
    for (const char c : l)
        if (c == '\t') v.emplace_back();
        else if (c != '\r') v.back() += c;
    return v;
}
std::string one_line(std::string t) {
    for (char& c : t)
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    return t;
}

bool parse_recipe(Recipe& r) { // (r.text)
    std::istringstream all(r.text);
    std::string line;
    if (!std::getline(all, line) || line.rfind("feditor_recorrido 1", 0) != 0) return false;
    bool origin = false, bike_lanes = false;
    while (std::getline(all, line)) {
        std::istringstream s(line);
        s.imbue(std::locale::classic());
        std::string k;
        s >> k;
        if (k == "origen") {
            s >> r.lat >> r.lon;
            origin = !s.fail();
        } else if (k == "mano") {
            s >> r.left_hand;
            r.far_lights = r.lon < -30.0; // (maps made before had it not written)
            if (int v = 0; s >> v) r.far_lights = v != 0;
        } else if (k == "paleta") {
            auto &a = r.pal.asphalt, &w = r.pal.sidewalk;
            s >> a.r >> a.g >> a.b >> w.r >> w.g >> w.b >> r.pal.yellow_centre;
        } else if (k == "tonos") { // (not in older maps: they get theirs when they are made larger)
            s >> r.pal.ref >> r.pal.ref_walk;
            for (auto* v : {r.pal.road, r.pal.side})
                for (int i = 0; i < (v == r.pal.road ? kTones : kWalks); ++i) s >> v[i].r >> v[i].g >> v[i].b;
            if (s.fail()) r.pal.ref = 0;
        } else if (k == "opciones") {
            auto& o = r.opt;
            int sat = 0, ele = 0;
            s >> o.corridor_m >> o.buildings >> o.fill_houses >> o.trees >> o.lamps >> o.signals >> o.aerials >> o.aerial_px >> sat >> o.aerial_crossings >> ele;
            if (int v = 0; s >> v) o.parked = v != 0; // (maps made before had none of it written)
            o.only_route = false; // (and all the streets of their corridor)
            if (int v = 0; s >> v) o.only_route = v != 0;
            if (int v = 0; s >> v) o.hk_3d_buildings = v != 0;
            if (int v = 0; s >> v) o.hk_3d_auto_prepare = v != 0;
            o.satellite = static_cast<map::SatelliteProvider>(sat);
            o.elevation = static_cast<map::ElevationProvider>(ele);
        } else if (k == "ob") {
            (void)read_object_line(line, r.opt.objects);
        } else if (k == "casas") { // (not in older maps)
            s >> r.opt.slim_houses >> r.opt.keep_roofs;
            if (int v = 0; s >> v) r.opt.real_skins = v != 0;
        } else if (k == "calles") {
            s >> r.lib;
        } else if (k == "pais") {
            s >> r.land;
            if (double v = 0; s >> v && v > -1000) r.land_up = v;
        } else if (k == "mapa") { // (from 1.42 on: what the map itself is made of, for its update)
            auto& o = r.whole;
            s >> o.paint >> o.textures >> o.nearby_lines >> o.max_nearby >> o.real_times >> o.headway_min >> o.first_hour >> o.last_hour >> o.max_tiles;
            if (int v = 0; s >> v) o.decor = (std::clamp)(v, 0, 2);
            r.opt.decor = o.decor;
            r.opt.own_ground = false; // (maps made before 1.46 stand on the world's: what is added goes on from there)
            if (int v = 0; s >> v) r.opt.side = o.side = (std::clamp)(v, 0, 2);
            if (int v = 0; s >> v) r.opt.own_ground = v != 0;
            r.opt.world_ground = 0; // (as the map stands: the new tiles must meet it)
            if (int v = 0; s >> v) r.opt.world_ground = (std::clamp)(v, 0, 1);
        } else if (k == "splines") {
            r.opt.pack = line_rest(line);
        } else if (k == "propias") {
            const auto v = line_parts(line);
            if (v.size() > 3) r.opt.walk_picture = v[1], r.opt.walk_m = static_cast<float>(std::atof(v[2].c_str())), r.opt.rail_picture = v[3];
        } else if (k == "bus") {
            r.whole.bus = line_rest(line);
        } else if (k == "trafico") {
            const auto v = line_parts(line);
            if (v.size() > 2) r.whole.ai_map = v[1], r.whole.ai_depot = v[2];
        } else if (k == "trenes") {
            const auto v = line_parts(line);
            if (v.size() > 2) r.whole.train = v[1], r.whole.tram = v[2];
        } else if (k == "subtes") {
            const auto v = line_parts(line);
            r.whole.metro = v.size() > 1 && v[1] == "1";
            if (v.size() > 2) r.whole.metro_train = v[2];
            r.metro = true;
        } else if (k == "gtfs") {
            r.whole.gtfs_zip = fs::u8path(line_rest(line));
        } else if (k == "gtfs_mas") {
            r.whole.gtfs_more.push_back(fs::u8path(line_rest(line)));
        } else if (k == "linea") {
            const auto v = line_parts(line);
            if (v.size() < 14) continue;
            LineVariant l;
            std::istringstream n(v[1]);
            n.imbue(std::locale::classic());
            n >> l.osm_id >> l.stops >> l.km >> l.lat >> l.lon >> l.around >> l.part;
            std::size_t i = 2;
            for (auto* t : {&l.ref, &l.name, &l.from, &l.to, &l.op, &l.network, &l.gtfs_shape, &l.place, &l.cc, &l.turn, &l.whole}) *t = v[i++];
            l.gtfs_zip = fs::u8path(v[i]);
            if (v.size() > i + 3 && !v[i + 1].empty()) l.rail = true, l.turned = v[i + 1] == "2", l.cut_from = v[i + 2], l.cut_to = v[i + 3];
            r.whole.lines.push_back(std::move(l));
        } else if (k == "recorrido") {
            r.routes.emplace_back();
            for (std::int64_t n; s >> n;) r.routes.back().push_back(n);
        } else if (k == "separadas") {
            std::int64_t a = 0, b = 0;
            if (s >> a >> b) r.apart.insert({a, b});
        } else if (k == "boca") { // (not in older maps)
            std::int64_t a = 0, b = 0;
            if (double m = 0; s >> a >> b >> m) r.mouths[{a, b}] = m;
        } else if (k == "esquina") {
            std::int64_t a = 0;
            if (float m = 0; s >> a >> m) r.corner_r[a] = m;
        } else if (k == "c") {
            Cluster c;
            bool made = false;
            std::size_t n = 0;
            s >> made >> c.joint >> c.round >> c.mini >> c.c.x >> c.c.y >> c.z >> c.lift >> c.ring_r >> c.ring_w >> c.ring_lanes >> n;
            for (std::int64_t v; n > 0 && s >> v; --n) c.nodes.push_back(v);
            r.clusters.push_back(std::move(c));
            r.made.push_back(made);
        } else if (k == "e") {
            Edge e;
            auto& c = e.cls;
            std::size_t n = 0, m = 0;
            s >> e.a >> e.b >> e.oneway >> e.on_route >> e.roundabout >> e.bridge >> e.tunnel >> e.layer >> e.way >> c.fwd >> c.back >> c.lane_dm >> c.park_l_dm >> c.park_r_dm >> c.side_l_dm >>
                c.side_r_dm >> c.rank >> c.bus_lane >> c.bus_f >> c.bus_b >> n;
            for (std::int64_t v; n > 0 && s >> v; --n) e.osm.push_back(v);
            s >> m;
            for (Piece p; m > 0 && s >> p.id >> p.kind; --m) p.open = p.kind / 1000, p.kind %= 1000, e.pieces.push_back(p);
            if (int v = 0; s >> v && v >= 0 && v <= 3) c.surf = v;
            if (int l = 0, q = 0; s >> l >> q && l >= 0 && l <= 60 && q >= 0 && q <= 60) c.cyc_l_dm = l, c.cyc_r_dm = q, bike_lanes = true;
            if (int a = 0, w = 0; s >> a >> w && a >= 0 && a < kTones && w >= 0 && w < kWalks) c.tone = a, c.walk = w;
            if (int y = 0; s >> y && y >= 0 && y <= 3) c.yellow = y;
            if (!e.pieces.empty()) r.edges.push_back(std::move(e));
        }
    }
    {
        std::istringstream again(r.text);
        read_edits(again, r.opt.edits); // (the preview's changes hold for the new tiles too)
        r.whole.edits = r.opt.edits;
        if (!bike_lanes) r.opt.edits.cycleways = false; // (a map made before there were any: its streets go on as they are)
    }
    {
        auto w = std::move(r.whole);
        r.whole = r.opt;
        r.whole.edits = std::move(w.edits), r.whole.lines = std::move(w.lines), r.whole.gtfs_zip = std::move(w.gtfs_zip), r.whole.gtfs_more = std::move(w.gtfs_more);
        r.whole.side = w.side, r.whole.own_ground = r.opt.own_ground, r.whole.world_ground = r.opt.world_ground;
        r.whole.decor = w.decor, r.whole.paint = w.paint, r.whole.textures = w.textures, r.whole.nearby_lines = w.nearby_lines, r.whole.max_nearby = w.max_nearby, r.whole.real_times = w.real_times;
        r.whole.headway_min = w.headway_min, r.whole.first_hour = w.first_hour, r.whole.last_hour = w.last_hour, r.whole.max_tiles = w.max_tiles;
        r.whole.bus = w.bus, r.whole.ai_map = w.ai_map, r.whole.ai_depot = w.ai_depot, r.whole.train = w.train, r.whole.tram = w.tram;
        r.whole.metro = r.metro && w.metro, r.whole.metro_train = w.metro_train; // (maps made before had none)
    }
    return origin && !r.lib.empty() && !r.edges.empty();
}
bool read_recipe(const fs::path& f, Recipe& r) {
    std::ifstream in(f, std::ios::binary);
    if (!in) return false;
    r.text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return parse_recipe(r);
}

std::string read_bytes(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
bool write_bytes(const fs::path& p, const std::string& b) {
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(b.data(), static_cast<std::streamsize>(b.size()));
    o.close();
    return !o.fail();
}
// In one go: either the old file is there or the whole new one (never through a link of the editor's working copy).
bool replace_file(const fs::path& to, const std::string& bytes) {
    fs::path tmp = to;
    tmp += L".f4new";
    if (!write_bytes(tmp, bytes)) return false;
    if (MoveFileExW(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    std::error_code ec;
    fs::remove(tmp, ec);
    return false;
}

// The highest id used in a tile (UTF-16 or not): the whole numbers in the first lines of every object and spline.
std::int32_t highest_id(const fs::path& tile) {
    std::string t = read_bytes(tile);
    std::erase(t, '\0');
    std::int32_t most = 0;
    for (const char* tag : {"[object]", "[spline]", "[spline_h]", "[attachObj]", "[splineAttachement]", "[splineAttachement_repeater]"})
        for (std::size_t at = t.find(tag); at != std::string::npos; at = t.find(tag, at + 1)) {
            std::size_t p = t.find('\n', at);
            for (int i = 0; i < 5 && p != std::string::npos; ++i) {
                const std::size_t e = t.find('\n', p + 1);
                std::string l = t.substr(p + 1, e == std::string::npos ? e : e - p - 1);
                while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                if (!l.empty() && l[0] == '[') break;
                if (!l.empty() && l.size() < 10 && l.find_first_not_of("0123456789") == std::string::npos) most = (std::max)(most, std::atoi(l.c_str()));
                p = e;
            }
        }
    return most;
}

RoadClass turned(RoadClass c) { // the same street, looked at the other way
    std::swap(c.fwd, c.back);
    std::swap(c.park_l_dm, c.park_r_dm);
    std::swap(c.side_l_dm, c.side_r_dm);
    std::swap(c.cyc_l_dm, c.cyc_r_dm);
    std::swap(c.bus_f, c.bus_b);
    return c;
}

std::pair<double, double> level_at(const Piece& p, double x) { // height and slope x metres along a piece
    const double L = (std::max)(p.length, 1e-6), t = (std::clamp)(x / L, 0.0, 1.0), m0 = p.g0 * L, m1 = p.g1 * L, dz = p.z1 - p.z;
    return {p.z + m0 * t + (3 * dz - 2 * m0 - m1) * t * t + (m0 + m1 - 2 * dz) * t * t * t, (m0 + 2 * (3 * dz - 2 * m0 - m1) * t + 3 * (m0 + m1 - 2 * dz) * t * t) / L};
}
void along(const Piece& pc, double x, V2d& p, V2d& d) {
    d = dir_of_heading(pc.heading);
    p = pc.p + d * x;
    if (pc.radius == 0) return;
    const V2d c = pc.p + right_of(d) * pc.radius, u = pc.p - c;
    const double a = -x / pc.radius, ca = std::cos(a), sa = std::sin(a);
    p = c + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
    d = {d.x * ca - d.y * sa, d.x * sa + d.y * ca};
}
std::vector<Piece> part_of(const std::vector<Piece>& v, double s0, double s1) {
    std::vector<Piece> o;
    double at = 0;
    for (const auto& pc : v) {
        const double x0 = (std::max)(0.0, s0 - at), x1 = (std::min)(pc.length, s1 - at);
        at += pc.length;
        if (x1 - x0 < 0.05) continue;
        Piece q = pc;
        V2d d;
        along(pc, x0, q.p, d);
        q.heading = heading_of(d);
        q.length = x1 - x0;
        std::tie(q.z, q.g0) = level_at(pc, x0);
        std::tie(q.z1, q.g1) = level_at(pc, x1);
        o.push_back(q);
    }
    return o;
}
std::vector<Piece> backwards(const std::vector<Piece>& v) {
    std::vector<Piece> o;
    for (auto it = v.rbegin(); it != v.rend(); ++it) {
        Piece q = *it;
        V2d d;
        along(*it, it->length, q.p, d);
        q.heading = heading_of(d * -1.0);
        q.radius = -it->radius;
        q.z = it->z1, q.z1 = it->z, q.g0 = -it->g1, q.g1 = -it->g0;
        o.push_back(q);
    }
    return o;
}
// the nearest place of a street to p: how far, where along it, its direction and height there
double nearest(const std::vector<Piece>& v, V2d p, double& at, V2d& dir, double& z) {
    double best = 1e18;
    for (const auto& pc : v) {
        const V2d d = dir_of_heading(pc.heading);
        double x = dot(p - pc.p, d);
        if (pc.radius != 0) {
            const V2d c = pc.p + right_of(d) * pc.radius, u = pc.p - c, w = p - c;
            x = -std::atan2(cross(u, w), dot(u, w)) * pc.radius;
        }
        x = (std::clamp)(x, 0.0, pc.length);
        V2d q, e;
        along(pc, x, q, e);
        if (const double l = len(p - q); l < best) best = l, at = pc.s0 + x, dir = e, z = level_at(pc, x).first;
    }
    return best;
}
void measure_again(Edge& e) { // where its pieces begin, its length, its line
    double s = 0;
    for (auto& pc : e.pieces) pc.s0 = s, s += pc.length;
    e.length = s;
    e.line.clear();
    V2d p, d;
    for (const auto& pc : e.pieces) {
        const int n = pc.radius != 0 ? (std::max)(2, static_cast<int>(pc.length / 3)) : 1;
        for (int i = 0; i < n; ++i) along(pc, pc.length * i / n, p, d), e.line.push_back(p);
    }
    if (!e.pieces.empty()) along(e.pieces.back(), e.pieces.back().length, p, d), e.line.push_back(p);
}

} // namespace

// All it was asked for; world: whose ground it stands on (Options::world_ground).
static void put_line(std::ostream& o, const LineVariant& l);
static void put_options(std::ostream& o, const Options& opt, int world) {
    o << "opciones " << opt.corridor_m << ' ' << opt.buildings << ' ' << opt.fill_houses << ' ' << opt.trees << ' ' << opt.lamps << ' ' << opt.signals << ' ' << opt.aerials << ' ' << opt.aerial_px << ' '
      << static_cast<int>(opt.satellite) << ' ' << opt.aerial_crossings << ' ' << static_cast<int>(opt.elevation) << ' ' << opt.parked << ' ' << opt.only_route << ' '
      << opt.hk_3d_buildings << ' ' << opt.hk_3d_auto_prepare << '\n';
    o << "casas " << opt.slim_houses << ' ' << opt.keep_roofs << ' ' << opt.real_skins << "\n";
    write_object_list(o, opt.objects);
    // (all else it was made with: to make it again, map_update.hpp)
    o << "mapa " << opt.paint << ' ' << opt.textures << ' ' << opt.nearby_lines << ' ' << opt.max_nearby << ' ' << opt.real_times << ' ' << opt.headway_min << ' ' << opt.first_hour << ' '
      << opt.last_hour << ' ' << opt.max_tiles << ' ' << opt.decor << ' ' << opt.side << ' ' << opt.own_ground << ' ' << world << '\n';
    if (!opt.pack.empty()) o << "splines " << one_line(opt.pack) << '\n';
    if (!opt.walk_picture.empty() || !opt.rail_picture.empty()) o << "propias \t" << one_line(opt.walk_picture) << '\t' << opt.walk_m << '\t' << one_line(opt.rail_picture) << '\n';
    o << "bus " << one_line(opt.bus) << '\n';
    if (!opt.ai_map.empty()) o << "trafico \t" << one_line(opt.ai_map) << '\t' << one_line(opt.ai_depot) << '\n';
    if (!opt.train.empty() || !opt.tram.empty()) o << "trenes \t" << one_line(opt.train) << '\t' << one_line(opt.tram) << '\n';
    o << "subtes \t" << opt.metro << '\t' << one_line(opt.metro_train) << '\n';
    if (!opt.gtfs_zip.empty()) o << "gtfs " << path_utf8(opt.gtfs_zip) << '\n';
    for (const auto& z : opt.gtfs_more) o << "gtfs_mas " << path_utf8(z) << '\n';
    for (const auto& l : opt.lines) put_line(o, l);
}
static void put_line(std::ostream& o, const LineVariant& l) {
    {
        o << "linea \t" << l.osm_id << ' ' << l.stops << ' ' << l.km << ' ' << l.lat << ' ' << l.lon << ' ' << l.around << ' ' << l.part;
        for (const auto* t : {&l.ref, &l.name, &l.from, &l.to, &l.op, &l.network, &l.gtfs_shape, &l.place, &l.cc, &l.turn, &l.whole}) o << '\t' << one_line(*t);
        o << '\t' << path_utf8(l.gtfs_zip);
        if (l.rail) o << '\t' << (l.turned ? 2 : 1) << '\t' << one_line(l.cut_from) << '\t' << one_line(l.cut_to);
        o << '\n';
    }
}
// What a map needs to be made larger later on.
bool Gen::write_recipe() const {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.precision(12);
    double la = 0, lo = 0;
    fr.to_latlon({fr.tile_span() * 0.5, fr.tile_span() * 0.5}, la, lo);
    o << "feditor_recorrido 1\n";
    o << "origen " << la << ' ' << lo << "\nmano " << left_hand << ' ' << far_lights << '\n';
    o << "paleta " << pal.asphalt.r << ' ' << pal.asphalt.g << ' ' << pal.asphalt.b << ' ' << pal.sidewalk.r << ' ' << pal.sidewalk.g << ' ' << pal.sidewalk.b << ' ' << pal.yellow_centre << '\n';
    write_tones(o);
    if (land.size() == 2) o << "pais " << land << ' ' << (std::isnan(land_up) ? -9999.0 : std::round(land_up)) << '\n';
    put_options(o, opt, dem ? dem->world() : (std::max)(opt.world_ground, 0));
    o << "calles " << path_utf8(lib_dir.filename()) << '\n';
    for (const auto& r : routes) {
        if (r.nearby) continue;
        o << "recorrido";
        auto way = r.nodes;
        without_bay_nodes(way); // (they are put in again: RouteEdits::stop_bays)
        for (const auto n : way) o << ' ' << n;
        o << '\n';
    }
    for (const auto& [a, b] : apart) o << "separadas " << a << ' ' << b << '\n';
    for (const auto& [k, m] : mouths) o << "boca " << k.first << ' ' << k.second << ' ' << m << '\n';
    for (const auto& [n, m] : corner_r) o << "esquina " << n << ' ' << m << '\n';
    write_edits(o, opt.edits);
    put_network(o, 0);
    return write_bytes(map_dir / kRecipe, o.str());
}
// first: how many crossings the recipe has already
void Gen::put_network(std::ostream& o, int first) const {
    for (const auto& c : net.clusters) {
        TileKey k;
        fr.tile_of(c.c, k.first, k.second);
        put_cluster(o, c, !c.old && !c.joint && tile_order.count(k) > 0);
    }
    for (const auto& e : net.edges)
        if (!e.inner && !e.old && !e.pieces.empty()) put_edge(o, e, first);
}

// The streets there already, as their splines lie in the map now: from[] are its tiles beside the new ones.
void Gen::read_old(const std::vector<Edge>& edges, const std::map<TileKey, map::MapTileData>& from) {
    struct At {
        const map::SplineInst* s;
        TileKey k;
    };
    std::unordered_map<std::int32_t, At> by_id;
    for (const auto& [k, t] : from)
        for (const auto& s : t.splines) by_id[s.id] = {&s, k};
    int gone = 0;
    for (const auto& e : edges) {
        const auto start = [&] {
            Edge q = e;
            q.pieces.clear();
            q.old = true;
            return q;
        };
        Edge cur = start();
        const auto flush = [&](bool last) {
            if (!cur.pieces.empty()) {
                if (!last) cur.b = -1;
                measure_again(cur);
                old_edges.push_back(std::move(cur));
            }
            cur = start();
            cur.a = -1; // (what follows does not begin at its crossing)
        };
        for (const auto& id : e.pieces) {
            const auto it = by_id.find(id.id);
            if (it == by_id.end()) { // (on a tile farther away, or taken out by the user)
                flush(false);
                ++gone;
                continue;
            }
            const auto& s = *it->second.s;
            const double k = fr.scale(it->second.k.second);
            Piece p = id;
            p.p = fr.from_file({s.position.x, s.position.y}, it->second.k.first, it->second.k.second);
            p.heading = s.heading_deg;
            p.length = s.length / k;
            p.radius = std::fabs(s.radius) < 1e-3f ? 0.0 : s.radius / k;
            p.z = s.position.z;
            p.g0 = s.start_grad * 0.01;
            p.g1 = s.end_grad * 0.01;
            p.z1 = p.z + (s.use_delta_height ? static_cast<double>(s.delta_height) : (p.g0 + p.g1) * 0.5 * p.length);
            if (p.length < 0.05) continue;
            if (!cur.pieces.empty()) { // (moved apart by the user: two streets)
                V2d q, d;
                along(cur.pieces.back(), cur.pieces.back().length, q, d);
                if (len(q - p.p) > 1.0) flush(false);
            }
            cur.pieces.push_back(p);
        }
        flush(true);
    }
    // only what comes near the new tiles
    std::erase_if(old_edges, [&](const Edge& e) {
        return std::none_of(e.line.begin(), e.line.end(), [&](V2d p) { return tile_near(p, nullptr, 150); });
    });
    for (std::size_t i = 0; i < old_edges.size(); ++i) {
        const auto& n = old_edges[i].osm;
        for (std::size_t k = 0; k < n.size(); ++k) {
            if (n[k] > 0) old_at[n[k]].insert(static_cast<int>(i));
            if (k && n[k] > 0 && n[k - 1] > 0) old_seg[{(std::min)(n[k], n[k - 1]), (std::max)(n[k], n[k - 1])}].insert(static_cast<int>(i));
        }
    }
    log::info("routegen: enlarging: " + std::to_string(old_edges.size()) + " streets of the map come near, " + std::to_string(gone) + " splines not on the tiles beside");
}

// Bends an edge's end to where an old street ends; heights run together over a longer stretch.
bool Gen::pin_end(Edge& e, bool b, V2d p, V2d dir, double z, double slope) {
    if (e.pieces.empty() || e.length < 2) return false;
    const double L = e.length, dz = z - (b ? e.pieces.back().z1 : e.pieces.front().z), D = (std::min)(L, (std::max)(20.0, std::fabs(dz) * 30));
    const auto fade = [&](double s) { // how much of it s metres along, and its slope
        const double q = (b ? L - s : s) / D;
        if (q >= 1) return std::pair{0.0, 0.0};
        return std::pair{dz * (1 - q * q * (3 - 2 * q)), dz * (6 * q * q - 6 * q) / D * (b ? -1.0 : 1.0)};
    };
    for (auto& pc : e.pieces) {
        const auto f0 = fade(pc.s0), f1 = fade(pc.s0 + pc.length);
        pc.z += f0.first, pc.g0 += f0.second, pc.z1 += f1.first, pc.g1 += f1.second;
    }
    if (move_end(e, b, p, dir, z, slope)) return true;
    // short, or too far aside for that: two curves all the way
    const auto &A = e.pieces.front(), &B = e.pieces.back();
    V2d q, d;
    along(B, B.length, q, d);
    const V2d p0 = b ? A.p : p, d0 = b ? dir_of_heading(A.heading) : dir, p1 = b ? p : q, d1 = b ? dir : d;
    Arc arc[2];
    if (L > 90 || !biarc(p0, d0, p1, d1, arc[0], arc[1])) return false;
    const double l = arc[0].len + arc[1].len;
    if (l > L * 1.3 + 6 || l < 1) return false;
    for (const auto& a : arc)
        if (a.r != 0 && std::fabs(a.r) < 9) return false;
    Piece whole;
    whole.length = l;
    whole.z = b ? A.z : z, whole.g0 = b ? A.g0 : slope;
    whole.z1 = b ? z : B.z1, whole.g1 = b ? slope : B.g1;
    std::vector<Piece> v;
    double s = 0;
    for (const auto& a : arc) {
        if (a.len < 0.05) continue;
        Piece pc = A;
        pc.p = a.p;
        pc.heading = heading_of(a.d);
        pc.length = a.len;
        pc.radius = a.r;
        std::tie(pc.z, pc.g0) = level_at(whole, s);
        s += a.len;
        std::tie(pc.z1, pc.g1) = level_at(whole, s);
        v.push_back(pc);
    }
    e.pieces = std::move(v);
    measure_again(e);
    return true;
}

// Instead of trim_to_map: what of the new network the map has already, and only the rest laid.
void Gen::fit_to_old() {
    fit = {};
    const std::size_t n0 = net.edges.size(), c0 = net.clusters.size();
    std::vector<char> mine(c0, 0);
    for (std::size_t c = 0; c < c0; ++c) {
        auto& k = net.clusters[c];
        TileKey t;
        fr.tile_of(k.c, t.first, t.second);
        mine[c] = tile_order.count(t) > 0 && std::none_of(k.nodes.begin(), k.nodes.end(), [&](std::int64_t n) { return old_nodes.count(n) > 0; });
        if (!mine[c]) k.edges.clear();
    }
    std::vector<char> crossing(c0, 0); // (as the whole network has it, before anything is taken out)
    for (std::size_t c = 0; c < c0; ++c) crossing[c] = mine[c] && !net.clusters[c].joint && (net.clusters[c].edges.size() >= 2 || net.clusters[c].round);
    const auto is_crossing = [&](int c) { return crossing[static_cast<std::size_t>(c)] != 0; };
    const auto loose = [&](int edge) { // a crossing that is none: the edge just ends there
        Cluster k;
        k.joint = true;
        k.edges = {edge};
        net.clusters.push_back(std::move(k));
        return static_cast<int>(net.clusters.size()) - 1;
    };
    const auto swap_in = [&](int cluster, int from, int to, bool last) { // to < 0: out
        auto& v = net.clusters[static_cast<std::size_t>(cluster)].edges;
        std::ptrdiff_t at = -1;
        for (std::size_t i = 0; i < v.size(); ++i)
            if (v[i] == from && (at < 0 || last)) at = static_cast<std::ptrdiff_t>(i);
        if (at < 0) return;
        if (to < 0) v.erase(v.begin() + at);
        else v[static_cast<std::size_t>(at)] = to;
    };
    struct Attach { // an old street that comes into a new crossing
        int old;
        double t;     // where, along it
        bool before;  // the part before that, or the one after
        int base;     // the edge it is in the new network
        bool b;       // at that one's end b
        bool same;    // both run the same way
        int cluster;
    };
    std::vector<Attach> att;
    struct Open {
        int edge;
        bool b;
        bool must; // the old street was seen there
    };
    std::vector<Open> open;
    for (std::size_t i = 0; i < n0; ++i) {
        if (net.edges[i].inner || net.edges[i].pieces.empty()) continue;
        const Edge E = net.edges[i];
        const int ei = static_cast<int>(i);
        std::map<int, double> cand; // old street -> how far from it still is on it
        for (std::size_t k = 0; k < E.osm.size(); ++k) {
            if (const auto it = old_at.find(E.osm[k]); it != old_at.end())
                for (const int o : it->second) cand.try_emplace(o, 1.6);
            if (k == 0) continue;
            if (const auto it = old_seg.find({(std::min)(E.osm[k], E.osm[k - 1]), (std::max)(E.osm[k], E.osm[k - 1])}); it != old_seg.end())
                for (const int o : it->second) cand[o] = 3.0;
        }
        const int n = (std::max)(2, static_cast<int>(std::ceil(E.length)));
        const double step = E.length / n;
        struct On {
            int old = -1;
            double t = 0;
            bool same = true;
        };
        std::vector<On> on(static_cast<std::size_t>(n) + 1);
        if (!cand.empty())
            for (int k = 0; k <= n; ++k) {
                const Spot s = spot(E, k * step);
                double best = 1e9;
                for (const auto& [o, lim] : cand) {
                    double t = 0, z = 0;
                    V2d d;
                    const double g = nearest(old_edges[static_cast<std::size_t>(o)].pieces, s.p, t, d, z);
                    if (g > lim || g >= best || std::fabs(dot(d, s.d)) < 0.85 || std::fabs(z - s.z) > 4) continue;
                    best = g;
                    on[static_cast<std::size_t>(k)] = {o, t, dot(d, s.d) > 0};
                }
            }
        // (a few metres of it by chance, where two streets part)
        const auto runs = [&](bool covered, double least, const std::function<void(int, int)>& f) {
            for (int k = 0; k <= n;) {
                int q = k;
                while (q <= n && (on[static_cast<std::size_t>(q)].old >= 0) == (on[static_cast<std::size_t>(k)].old >= 0)) ++q;
                if ((on[static_cast<std::size_t>(k)].old >= 0) == covered && (q - k) * step < least) f(k, q);
                k = q;
            }
        };
        runs(true, 4.0, [&](int k, int q) {
            for (; k < q; ++k) on[static_cast<std::size_t>(k)].old = -1;
        });
        std::vector<std::pair<double, double>> left;
        runs(false, 1e18, [&](int k, int q) {
            if ((q - k) * step >= 4.0 || (k == 0 && q == n + 1)) left.push_back({k == 0 ? 0.0 : k * step, q == n + 1 ? E.length : (q - 1) * step});
        });
        const bool at_a = left.empty() || left.front().first > 0, at_b = left.empty() || left.back().second < E.length;
        for (const bool b : {false, true}) {
            if (!(b ? at_b : at_a)) continue;
            // the last place it is on the old street (up to 4 m before its own end)
            On q;
            for (int k = 0; k <= n && k * step <= 4.0 && q.old < 0; ++k) q = on[static_cast<std::size_t>(b ? n - k : k)];
            const int c = b ? E.b : E.a;
            if (q.old >= 0 && is_crossing(c)) att.push_back({q.old, q.t, q.same == b, ei, b, q.same, c});
        }
        // the rest, laid anew
        int used = 0;
        bool kept_a = false, kept_b = false;
        for (const auto& [u0, u1] : left) {
            Edge R = E;
            R.pieces = u0 == 0 && u1 == E.length ? E.pieces : part_of(E.pieces, u0, u1);
            const std::size_t m = R.pieces.size();
            std::size_t f = 0, g = m;
            while (f < g && !tile_near(R.pieces[f].p)) ++f;
            while (g > f && !tile_near(R.pieces[g - 1].p)) --g;
            if (f == g) continue;
            const bool own_a = u0 == 0 && f == 0, own_b = u1 == E.length && g == m;
            R.pieces = std::vector<Piece>(R.pieces.begin() + static_cast<std::ptrdiff_t>(f), R.pieces.begin() + static_cast<std::ptrdiff_t>(g));
            measure_again(R);
            if (!worth_laying(R.length, own_a, own_b)) continue;
            const int id = used++ == 0 ? ei : static_cast<int>(net.edges.size());
            if (id == ei) net.edges[i] = R;
            else net.edges.push_back(R);
            kept_a |= own_a, kept_b |= own_b;
            if (own_a) {
                if (id != ei) swap_in(E.a, ei, id, false);
                if (!is_crossing(E.a)) open.push_back({id, false, false});
            } else {
                net.edges[static_cast<std::size_t>(id)].a = -1;
                if (f == 0) open.push_back({id, false, true});
            }
            if (own_b) {
                if (id != ei) swap_in(E.b, ei, id, true);
                if (!is_crossing(E.b)) open.push_back({id, true, false});
            } else {
                net.edges[static_cast<std::size_t>(id)].b = -1;
                if (g == m) open.push_back({id, true, true});
            }
        }
        // out of the crossings it does not reach any more
        if (!kept_a) swap_in(E.a, ei, -1, false);
        if (!kept_b) swap_in(E.b, ei, -1, true);
        if (used == 0) net.edges[i].pieces.clear();
    }
    for (std::size_t i = 0; i < net.edges.size(); ++i)
        for (const bool b : {false, true})
            if (int& c = b ? net.edges[i].b : net.edges[i].a; c < 0) {
                const int k = loose(static_cast<int>(i));
                (b ? net.edges[i].b : net.edges[i].a) = k;
                const auto& e = net.edges[i];
                if (!e.line.empty()) net.clusters[static_cast<std::size_t>(k)].c = b ? e.line.back() : e.line.front();
            }
    // one old street that runs on through what is only a change of width to the new network: nothing to make there
    for (std::size_t c = 0; c < c0; ++c) {
        if (!mine[c]) continue;
        std::vector<const Attach*> here;
        for (const auto& a : att)
            if (a.cluster == static_cast<int>(c)) here.push_back(&a);
        if (here.empty()) continue;
        std::set<int> who;
        for (const auto* a : here) who.insert(a->old);
        if (net.clusters[c].edges.empty() && who.size() == 1) std::erase_if(att, [&](const Attach& a) { return a.cluster == static_cast<int>(c); });
    }
    // the old streets themselves: for the ground and the houses, and for the new crossings they come into
    std::map<int, int> as; // the recipe's crossing -> here
    const auto crossing_of = [&](int c, int edge) {
        if (c < 0 || static_cast<std::size_t>(c) >= old_clusters.size() || !old_made[static_cast<std::size_t>(c)]) return loose(edge);
        const auto [it, fresh] = as.try_emplace(c, static_cast<int>(net.clusters.size()));
        if (fresh) {
            net.clusters.push_back(old_clusters[static_cast<std::size_t>(c)]);
            auto& k = net.clusters.back();
            k.old = true;
            k.edges.clear();
            k.nodes.resize((std::min)(k.nodes.size(), std::size_t{1})); // (no more to be judged)
        }
        net.clusters[static_cast<std::size_t>(it->second)].edges.push_back(edge);
        return it->second;
    };
    std::set<std::pair<int, bool>> taken; // an old street's end that goes into a new crossing
    for (std::size_t o = 0; o < old_edges.size(); ++o) {
        const Edge& O = old_edges[o];
        std::vector<const Attach*> v;
        for (const auto& a : att)
            if (a.old == static_cast<int>(o)) v.push_back(&a);
        std::sort(v.begin(), v.end(), [](const Attach* a, const Attach* b) { return std::tie(a->t, b->before) < std::tie(b->t, a->before); });
        const auto lay = [&](double s0, double s1, const Attach* A, bool own_a, bool own_b) {
            Edge x = A ? net.edges[static_cast<std::size_t>(A->base)] : O;
            const int id = static_cast<int>(net.edges.size());
            x.pieces = part_of(O.pieces, s0, s1);
            if (x.pieces.empty()) return false;
            x.cls = O.cls;
            x.old = true;
            x.inner = false;
            x.cut_a = x.cut_b = 0;
            if (A && !A->same) x.pieces = backwards(x.pieces), x.cls = turned(x.cls);
            measure_again(x);
            const V2d p0 = x.line.front(), p1 = x.line.back();
            if (A) {
                // (its other end: the old crossing there, or none)
                const int far_ = own_a ? O.a : own_b ? O.b : -1;
                (A->b ? x.b : x.a) = A->cluster;
                net.edges.push_back(x);
                net.clusters[static_cast<std::size_t>(A->cluster)].edges.push_back(id);
                const int k = crossing_of(far_, id);
                (A->b ? net.edges.back().a : net.edges.back().b) = k;
                if (!net.clusters[static_cast<std::size_t>(k)].old) net.clusters[static_cast<std::size_t>(k)].c = A->b ? p0 : p1;
            } else {
                net.edges.push_back(x);
                for (const bool b : {false, true}) {
                    const int k = crossing_of(b ? (own_b ? O.b : -1) : (own_a ? O.a : -1), id);
                    (b ? net.edges.back().b : net.edges.back().a) = k;
                    if (!net.clusters[static_cast<std::size_t>(k)].old) net.clusters[static_cast<std::size_t>(k)].c = b ? p1 : p0;
                }
            }
            return true;
        };
        double from = 0;
        const Attach* start = nullptr;
        bool running = true; // (between a crossing and the next: the part of it inside a crossing is under its asphalt)
        for (const auto* a : v) {
            if (a->before) {
                if (!running) continue;
                const double t = (std::max)(a->t, from + 0.5);
                if (start) {
                    const double m = 0.5 * (from + t);
                    lay(from, m, start, false, false);
                    lay(m, t, a, false, false);
                } else {
                    lay(from, t, a, true, false);
                }
                running = false;
                start = nullptr;
                taken.insert({static_cast<int>(o), true});
                fit.over += O.length - a->t > 2.5 && std::none_of(v.begin(), v.end(), [&](const Attach* q) { return q != a && !q->before && q->t >= a->t - 1; });
            } else {
                if (running && start == nullptr && a->t > 0.5) { // (what lies before it goes on being there)
                    if (std::none_of(v.begin(), v.end(), [&](const Attach* q) { return q->before && q->t <= a->t + 1; })) fit.over += a->t > 2.5;
                }
                from = (std::min)(a->t, O.length - 0.5);
                start = a;
                running = true;
                taken.insert({static_cast<int>(o), false});
            }
        }
        if (running) lay(from, O.length, start, from == 0 && !start, true);
    }
    // the new ends to the old ones
    std::set<std::pair<int, bool>> used_end;
    for (const auto& q : open) {
        auto& e = net.edges[static_cast<std::size_t>(q.edge)];
        if (e.pieces.empty()) continue;
        V2d p, d;
        if (q.b) along(e.pieces.back(), e.pieces.back().length, p, d), d = d * -1.0;
        else along(e.pieces.front(), 0, p, d);
        double best = q.must ? 9.0 : 5.0;
        int to = -1;
        bool tb = false;
        V2d tp, td;
        for (std::size_t o = 0; o < old_edges.size(); ++o)
            for (const bool b : {false, true}) {
                if (taken.count({static_cast<int>(o), b}) || used_end.count({static_cast<int>(o), b})) continue;
                const Edge& O = old_edges[o];
                const int oc = b ? O.b : O.a;
                if (oc >= 0 && static_cast<std::size_t>(oc) < old_made.size() && old_made[static_cast<std::size_t>(oc)]) continue; // (its crossing is there)
                V2d r, w;
                if (b) along(O.pieces.back(), O.pieces.back().length, r, w);
                else along(O.pieces.front(), 0, r, w), w = w * -1.0;
                if (dot(w, d) < 0.8 || len(r - p) >= best) continue;
                const double oz = b ? O.pieces.back().z1 : O.pieces.front().z, ez = q.b ? e.pieces.back().z1 : e.pieces.front().z;
                if (std::fabs(oz - ez) > 5) continue;
                best = len(r - p), to = static_cast<int>(o), tb = b, tp = r, td = w;
            }
        if (to < 0) {
            fit.loose += q.must;
            continue;
        }
        const Edge& O = old_edges[static_cast<std::size_t>(to)];
        const double z = tb ? O.pieces.back().z1 : O.pieces.front().z, g = tb ? O.pieces.back().g1 : -O.pieces.front().g0; // (going out of the old one)
        const Edge was = e;
        if (!pin_end(e, q.b, tp, q.b ? td * -1.0 : td, z, q.b ? -g : g)) {
            e = was;
            ++fit.loose;
            continue;
        }
        used_end.insert({to, tb});
        e.cls = (tb != q.b) ? O.cls : turned(O.cls); // (the same street: as wide as it comes)
        ++fit.joined;
    }
}

// The ground at the old tiles' edges is theirs: the new ones come up or down to it over 50 m.
void Gen::meet_ground() {
    for (const auto& k : tiles) {
        auto& h = ground.at(k);
        if (h.size() != 61 * 61) continue;
        const auto at = [](int x, int y) { return static_cast<std::size_t>(y * 61 + x); };
        // what an edge point has to change by; false: no old tile there
        const auto want = [&](int x, int y, double& d) {
            for (int a = x == 0 ? -1 : 0; a <= (x == 60 ? 1 : 0); ++a)
                for (int b = y == 0 ? -1 : 0; b <= (y == 60 ? 1 : 0); ++b) {
                    const TileKey q{k.first + a, k.second + b};
                    if (!ctx.count(q)) continue;
                    const auto it = ground.find(q);
                    if (it == ground.end() || it->second.size() != 61 * 61) continue;
                    d = it->second[at(x - a * 60, y - b * 60)] - h[at(x, y)];
                    return true;
                }
            return false;
        };
        const auto w = [](int n) {
            const double q = (std::min)(1.0, n / 5.0);
            return 1 - q * q * (3 - 2 * q);
        };
        double c[4] = {};
        for (int i = 0; i < 4; ++i) (void)want((i & 1) * 60, (i >> 1) * 60, c[i]);
        double side[4][61]; // left, right, below, above
        for (int i = 0; i < 61; ++i) {
            const auto one = [&](int s, int x, int y, double lo, double hi) {
                double d = 0;
                side[s][i] = want(x, y, d) ? d : lo * w(i) + hi * w(60 - i);
            };
            one(0, 0, i, c[0], c[2]);
            one(1, 60, i, c[1], c[3]);
            one(2, i, 0, c[0], c[1]);
            one(3, i, 60, c[2], c[3]);
        }
        for (int y = 0; y < 61; ++y)
            for (int x = 0; x < 61; ++x) {
                const double l = w(x), r = w(60 - x), b = w(y), t = w(60 - y);
                const double d = l * side[0][y] + r * side[1][y] + b * side[2][x] + t * side[3][x] - l * b * c[0] - r * b * c[1] - l * t * c[2] - r * t * c[3];
                h[at(x, y)] += static_cast<float>(d);
            }
        for (int i = 0; i < 61; ++i) // (to the last bit)
            for (const auto& [x, y] : {std::pair{0, i}, {60, i}, {i, 0}, {i, 60}})
                if (double d = 0; want(x, y, d))
                    for (int a = x == 0 ? -1 : 0; a <= (x == 60 ? 1 : 0); ++a)
                        for (int b = y == 0 ? -1 : 0; b <= (y == 60 ? 1 : 0); ++b)
                            if (const TileKey q{k.first + a, k.second + b}; ctx.count(q) && ground.count(q) && ground.at(q).size() == 61 * 61) h[at(x, y)] = ground.at(q)[at(x - a * 60, y - b * 60)];
    }
}

// (route_map_gen_resume.inc.cpp)
static bool mark_extension(const fs::path& stage, const fs::path& map_dir, const fs::path& sco_dir);
static std::shared_ptr<void> note_pending(Job& job, const fs::path& root, const char* what, const std::string& folder, const Options* opt, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles);

bool Gen::extend(const ExtendRequest& req, const Recipe& rec) {
    const auto t0 = std::chrono::steady_clock::now();
    const auto secs = [&] { return std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s"; };
    std::vector<fs::path> aside; // what a tile taken out of the map had left behind: kept under another name
    std::vector<fs::path> added; // files put where the map's own are: taken out again if it does not end well
    fs::path stage;
    bool finished = false;
    struct Undo {
        std::function<void()> f;
        ~Undo() { f(); }
    } undo{[&] {
        std::error_code ec;
        if (finished) {
            if (!stage.empty()) fs::remove_all(stage, ec);
            return;
        }
        for (const auto& p : added) fs::remove(p, ec);
        for (const auto& p : aside) {
            fs::path was = p;
            was += L".antes_de_ampliar";
            fs::rename(was, p, ec);
        }
        if (!sco_dir.empty()) fs::remove_all(sco_dir, ec); // (this enlargement's own folder)
        if (!stage.empty()) fs::remove_all(stage, ec); // (last: cut here, it still says what there is to undo)
        log::info("routegen: enlarging: the map stays as it was");
    }};
    const auto fail = [&](const std::string& e) {
        if (!job.cancelled())
            job.edit([&](Snapshot& s) {
                s.failed = true;
                s.error = e;
            });
        return false;
    };
    map_dir = req.map_dir;
    lib_dir = opt.omsi_root / "Splines" / fs::u8path(rec.lib);
    const fs::path cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;
    fr.set_origin(rec.lat, rec.lon);
    left_hand = rec.left_hand;
    far_lights = rec.far_lights;
    pal = rec.pal;
    pal.style = kept_style(lib_dir); // (null: a map made before there were any)
    if (!opt.walk_picture.empty()) pal.style = with_walk(pal.style, opt.omsi_root, opt.omsi_root / fs::u8path(opt.walk_picture), opt.walk_m);
    pal.pack = SplinePack::read(opt.omsi_root, opt.pack);
    hong_kong = pal.style && pal.style->cc == "HK";
    british = hong_kong || (pal.style && pal.style->cc == "GB");
    // (a map made before it was written down: that of its streets, unless they were asked for British)
    land = rec.land.size() == 2 ? rec.land : pal.style && pal.style->cc.size() == 2 && opt.paint != 1 ? pal.style->cc : country_near(rec.lat, rec.lon), land_up = rec.land_up;
    apart = rec.apart, mouths = rec.mouths, corner_r = rec.corner_r;
    const auto cfg = map_dir / "global.cfg";
    const auto have = map::load_global_map(cfg);
    if (!have) return fail(tr_lit("No se pudo leer el global.cfg del mapa"));
    std::error_code ec;
    const auto file_of = [](TileKey k) { return "tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map"; };
    for (const auto& k : req.tiles) {
        if (map::get_kachel_index_with_coord(*have, k.first, k.second) >= 0 || fs::exists(map_dir / file_of(k), ec)) return fail(tr_lit("Ese tile ya está en el mapa"));
        if (tile_order.count(k)) continue;
        tile_order[k] = static_cast<int>(tiles.size());
        tiles.push_back(k);
    }
    for (const auto& k : tiles)
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const TileKey q{k.first + a, k.second + b}; !tile_order.count(q) && map::get_kachel_index_with_coord(*have, q.first, q.second) >= 0) ctx.insert(q);
    if (tiles.empty() || ctx.empty()) return fail(tr_lit("El tile nuevo tiene que estar al lado de uno del mapa"));
    job.edit([&](Snapshot& s) { s.tiles_total = static_cast<int>(tiles.size()); });
    // its own folder for the houses and crossings
    {
        const auto base = opt.omsi_root / "Sceneryobjects" / fs::u8path(rec.lib);
        const std::string n = "mas_" + std::to_string(tiles[0].first) + "_" + std::to_string(tiles[0].second);
        fs::path d = base / n;
        for (int k = 2; fs::exists(d, ec); ++k) d = base / (n + "_" + std::to_string(k));
        sco_dir = d;
        if (!opt.rail_picture.empty()) lay_rail_picture(sco_dir / "texture", opt.omsi_root / fs::u8path(opt.rail_picture));
        stage = opt.omsi_root / ".feditor" / ("ampliar_" + std::to_string(GetCurrentProcessId()) + "_" + n);
        fs::remove_all(stage, ec);
        fs::create_directories(stage / "map", ec);
        if (!fs::copy_file(cfg, stage / "map" / "global.cfg", fs::copy_options::overwrite_existing, ec)) return fail(tr_lit("No se pudo crear la carpeta de trabajo"));
        if (!mark_extension(stage, map_dir, sco_dir)) return fail(tr_lit("No se pudo crear la carpeta de trabajo"));
    }
    // what is there: the tiles beside, their ground, the highest id
    std::map<TileKey, map::MapTileData> beside_it;
    for (const auto& k : ctx) {
        const auto* ref = &have->tiles[static_cast<std::size_t>(map::get_kachel_index_with_coord(*have, k.first, k.second))];
        map::invalidate_map_tile_cache(ref->tile_path);
        auto t = map::load_map_tile(ref->tile_path, opt.omsi_root);
        if (!t) return fail(std::string(tr_lit("No se pudo leer ")) + path_utf8(ref->tile_path.filename()));
        beside_it[k] = std::move(*t);
        ground[k];
        if (auto h = editor::load_terrain_heights(ref->tile_path); h && h->size() == 61 * 61) ground[k] = std::move(*h);
    }
    old_clusters = rec.clusters;
    old_made = rec.made;
    for (std::size_t c = 0; c < old_clusters.size(); ++c)
        if (old_made[c]) old_nodes.insert(old_clusters[c].nodes.begin(), old_clusters[c].nodes.end());
    read_old(rec.edges, beside_it);
    {
        std::int32_t most = id_ceiling;
        for (const auto& t : have->tiles) most = (std::max)(most, highest_id(t.tile_path));
        std::string g = read_bytes(cfg);
        std::erase(g, '\0');
        if (const auto at = g.find("[NextIDCode]"); at != std::string::npos)
            if (const auto p = g.find('\n', at); p != std::string::npos) most = (std::max)(most, std::atoi(g.c_str() + p + 1));
        if (most > 2000000000) return fail(tr_lit("Al mapa no le quedan números de objeto libres"));
        next_id = most + 100000; // (what the editor may have placed and not saved yet lies between)
    }
    if (job.cancelled()) return false;

    // streets, heights, photos: of the new tiles and the ones beside them
    std::vector<TileKey> data = tiles;
    data.insert(data.end(), ctx.begin(), ctx.end());
    std::vector<Box> boxes;
    dem = std::make_unique<Dem>(cache / "dem", opt.own_ground, opt.world_ground);
    const auto bounds = [&](TileKey k) {
        const V2d o = fr.tile_origin(k.first, k.second);
        Box b;
        fr.to_latlon(o, b.s, b.w);
        fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.n, b.e);
        return b;
    };
    for (const auto& k : data) {
        boxes.push_back(bounds(k));
        const V2d o = fr.tile_origin(k.first, k.second);
        for (double y = -200; y <= fr.tile_span() + 200; y += 200)
            for (double x = -200; x <= fr.tile_span() + 200; x += 200) {
                double la = 0, lo = 0;
                fr.to_latlon({o.x + x, o.y + y}, la, lo);
                dem->need(la, lo);
            }
        aerial[k];
    }
    const auto kept_photo = [&](TileKey k) {
        return cache / "aerial" / ("t_" + std::to_string(k.first) + "_" + std::to_string(k.second) + "_" + std::to_string(opt.aerial_px) + "_" + std::to_string(static_cast<int>(opt.satellite)) + "_b.jpg");
    };
    if (opt.aerials) photo_file = kept_photo;
    job.set(tr_lit("Ampliando: bajando calles, alturas y fotos"));
    std::string err;
    std::atomic<int> dems{0}, got{0};
    auto f_osm = std::async(std::launch::async, [&] { return fetch_features(boxes, osm, cache, err, job, [](int, int) {}); });
    auto f_dem = std::async(std::launch::async, [&] {
        dems = dem->load(job);
        prepare_heights();
    });
    auto f_leaves = std::async(std::launch::async, [&] { fetch_leaves(boxes, cache); });
    parallel(static_cast<int>(data.size()), 10, job, [&](int i) {
        const auto k = data[static_cast<std::size_t>(i)];
        const Box b = bounds(k);
        const fs::path kept = kept_photo(k);
        std::error_code e2;
        fs::create_directories(kept.parent_path(), e2);
        const auto side = static_cast<float>(fr.tile_span() * fr.scale(k.second));
        if (!fs::exists(kept, e2))
            for (int n = 0; n < 2; ++n)
                if (map::download_tile_aerial_satellite(opt.satellite, {b.s, b.w, b.n, b.e}, side, opt.aerial_px, kept, photo_key).ok) break;
        if (!fs::exists(kept, e2)) return;
        auto& im = aerial.find(k)->second;
        im = half_image(load_image(kept));
        if (im.ok()) ++got;
    });
    const bool streets_ok = f_osm.get();
    f_dem.get();
    f_leaves.get();
    if (job.cancelled()) return false;
    if (!streets_ok) return fail(err.empty() ? tr_lit("OpenStreetMap no respondió; probá de nuevo en un rato") : err);
    if (dems <= 0) return fail(tr_lit("No se pudieron bajar las alturas; probá de nuevo en un rato")); // (flat beside hills: no)
    if (opt.world_ground == 1 && dem->world() != 1) return fail(tr_lit("No se pudieron bajar las alturas; probá de nuevo en un rato")); // (on others there would be a step)
    if (got == 0) job.note(tr_lit("Sin fotos satelitales: anchos y colores van por defecto"));
    log::info("routegen: enlarging: data " + secs());

    job.set(tr_lit("Armando la red de calles"));
    apply_edits(osm, opt.edits, left_hand);
    auto lines = rec.routes;
    if (joining) line_streets(lines, [&](V2d p) {
        TileKey q;
        fr.tile_of(p, q.first, q.second);
        return tile_order.count(q) || ctx.count(q);
    });
    cut_street_bays(lines); // (the same ones as when the map was made: its streets have to meet the new ones)
    find_under();
    turns = read_turn_rules(osm);
    std::map<std::pair<std::int64_t, std::int64_t>, double> wide;
    const auto near_data = [&](V2d p) { // on or beside the new tiles and the ones round them, as the map itself was made
        TileKey q;
        for (const V2d o : {V2d{0, 0}, V2d{20, 0}, V2d{-20, 0}, V2d{0, 20}, V2d{0, -20}}) {
            fr.tile_of(p + o, q.first, q.second);
            if (tile_order.count(q) || ctx.count(q)) return true;
        }
        return false;
    };
    int rails_laid = 0;
    const auto rails = ground_rails(osm, fr, rails_laid);
    // a map with the line's own streets only: who adds a tile beside them wants that tile's streets, or it would be empty
    RouteEdits edits = road;
    if (opt.only_route)
        for (const auto& [id, w] : osm.ways) {
            if (!drivable(w.tags) || side_way(w.tags) || tag(w.tags, "tunnel") == "yes") continue;
            for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
                const auto a = osm.nodes.find(w.nodes[i]), b = osm.nodes.find(w.nodes[i + 1]);
                if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
                const V2d p = fr.to_plane(a->second.lat, a->second.lon), q = fr.to_plane(b->second.lat, b->second.lon);
                bool in = false;
                for (const double s : {0.0, 0.25, 0.5, 0.75, 1.0}) in |= tile_near(p + (q - p) * s, nullptr, 0);
                if (in) edits.add.insert(edit_seg(w.nodes[i], w.nodes[i + 1]));
            }
        }
        if (hong_kong && opt.buildings && opt.hk_3d_buildings) load_hk_buildings(boxes);
    const std::function<void()> make_net = [&] {
        net = build_network(osm, fr, lines, opt.only_route ? -1.0 : opt.corridor_m, left_hand, [&](const Edge& e) {
            const auto [it, fresh] = wide.try_emplace({e.osm.front(), e.osm.back()}, 0.0);
            if (fresh) it->second = measure(e);
            return it->second;
        }, apart, near_data, &edits);
        set_mouths();
        net.rails_laid = rails_laid;
        const auto bed = at_the_rails(rails); // (the ground, and the railway's height where a street crosses one)
        solve_levels(net, bed, to_pass_over(rails));
        lay_pieces(net, bed);
        fit_to_old();
    };
    // (the map's own street files are not touched: made apart, and only the kinds it did not have are put beside them)
    const auto library = [&] {
        const auto real = lib_dir;
        lib_dir = stage / "lib";
        trees.clear();
        write_library();
        lib_dir = real;
        std::error_code e2;
        for (const auto& f : fs::recursive_directory_iterator(stage / "lib", e2)) {
            if (!f.is_regular_file()) continue;
            const auto to = real / fs::relative(f.path(), stage / "lib", e2);
            std::error_code e3;
            if (fs::exists(to, e3)) continue;
            fs::create_directories(to.parent_path(), e3);
            if (fs::copy_file(f.path(), to, fs::copy_options::skip_existing, e3)) added.push_back(to);
        }
    };
    make_net();
    adding = true;
    fetch_decor();
    fetch_things();
    fetch_houses(); // (in the background, while the crossings are arranged)
    library();
    split_crossings(make_net);
    open_mouths(make_net);
    inner = inner_edges(net);
    city_lights(cache);
    axes = signal_axes(net);
    if (job.cancelled()) return false;
    tone_streets();
    library();
    load_zebras();
    load_areas();
    index_roads();
    find_squares();
    number_all();
    if (joining) line_stops(); // (before the crossings are made: its turns are wanted)
    list_needs();
    made.resize(net.clusters.size());
    lay_bikes();
    for (auto& f : write_bike_road()) added.push_back(std::move(f));
    lay_rails();
    for (auto& f : write_rail_road()) added.push_back(std::move(f));
    plan_platforms();
    job.edit([&](Snapshot& s) {
        for (const auto& e : net.edges) s.streets += !e.old && !e.pieces.empty();
    });
    log_levels();
    log::info("routegen: enlarging: streets " + secs() + "; joined to the map's " + std::to_string(fit.joined) + ", not joined " + std::to_string(fit.loose) + ", old ones that run into a new crossing " +
              std::to_string(fit.over));
    for (const auto& k : tiles) ground[k];
    parallel(static_cast<int>(tiles.size()), workers(), job, [&](int i) { make_ground(tiles[static_cast<std::size_t>(i)]); });
    if (job.cancelled()) return false;
    meet_ground();
    press_ground();
    sink_water();
    press_crossings();
    plan_decor();
    claim_fuel();

    std::vector<std::vector<int>> cl_of(tiles.size());
    std::map<TileKey, std::vector<std::pair<int, int>>> sp_of;
    for (std::size_t c = 0; c < net.clusters.size(); ++c) {
        if (net.clusters[c].old) continue;
        TileKey k;
        fr.tile_of(net.clusters[c].c, k.first, k.second);
        if (const auto it = tile_order.find(k); it != tile_order.end()) cl_of[static_cast<std::size_t>(it->second)].push_back(static_cast<int>(c));
    }
    for (std::size_t e = 0; e < net.edges.size(); ++e) {
        if (net.edges[e].old) continue;
        for (std::size_t i = 0; i < net.edges[e].pieces.size(); ++i) {
            TileKey k;
            if (tile_near(net.edges[e].pieces[i].p, &k)) sp_of[k].push_back({static_cast<int>(e), static_cast<int>(i)});
        }
    }
    job.set(tr_lit("Generando los tiles"));
    {
        std::string g = read_bytes(stage / "map" / "global.cfg");
        ground_layers(g);
        if (!write_bytes(stage / "map" / "global.cfg", g)) return fail(tr_lit("No se pudo crear la carpeta de trabajo"));
    }
    auto staged = map::load_global_map(stage / "map" / "global.cfg");
    if (!staged) return fail(tr_lit("No se pudo crear la carpeta de trabajo"));
    std::mutex map_mu;
    std::atomic<int> good{0};
    std::vector<fs::path> photos(tiles.size());
    parallel(static_cast<int>(tiles.size()), workers(), job, [&](int tn) {
        const auto ti = static_cast<std::size_t>(tn);
        const auto k = tiles[ti];
        if (std::lock_guard<std::mutex> lk(map_mu); !map::create_new_tile(*staged, k.first, k.second, opt.omsi_root, 0.f)) return;
        map::MapTileData t;
        t.grid_x = k.first;
        t.grid_y = k.second;
        t.has_terrain = true;
        t.path = stage / "map" / file_of(k);
        if (const auto it = sp_of.find(k); it != sp_of.end())
            for (const auto& [e, i] : it->second) t.splines.push_back(inst_in(net.edges[static_cast<std::size_t>(e)], static_cast<std::size_t>(i), k));
        put_bikes(t);
        put_rails(t);
        for (const int c : cl_of[ti]) {
            if (job.cancelled()) return;
            add_crossing(t, c);
        }
        if (joining) add_stops(t);
        if (opt.buildings) {
            add_houses(t);
            if (hong_kong && opt.hk_3d_buildings) add_hk_buildings(t);
        }
        add_wires(t);
        if (opt.lamps) add_lamps(t);
        if (opt.parked) add_parked(t);
        if (opt.bins) add_bins(t);
        add_steps(t);
        add_pillars(t);
        add_tunnels(t);
        add_decor(t);
        add_zebras(t);
        add_marks(t);
        add_hong_kong(t);
        add_piers(t);
        add_edges(t);
        add_isles(t);
        if (opt.trees) add_green(t);
        add_corner_things(t);
        if (job.cancelled()) return;
        send_strays(t);
        note_tile(t);
        const auto& gr = ground.at(k);
        if (!map::write_terrain_heights(t.path, gr)) return;
        (void)omsi::map::write_tile_lightmap_bmp(t.path, gr);
        if (!map::write_tile_map_file(t.path, t, opt.omsi_root)) return;
        write_water(t.path, k);
        paint_ground(t);
        ++good;
        job.edit([](Snapshot& s) { ++s.tiles_done; });
    });
    if (job.cancelled()) return false;
    place_strays(stage / "map");
    for (auto& f : check_splines()) added.push_back(std::move(f));
    if (good != static_cast<int>(tiles.size())) return fail(tr_lit("No se pudieron generar todos los tiles nuevos: el mapa quedó como estaba"));

    // ---- into the map: from here on only moves and two small files ----
    job.set(tr_lit("Sumando los tiles al mapa"));
    std::string net_text = rec.text;
    {
        std::ostringstream o;
        o.imbue(std::locale::classic());
        o.precision(12);
        for (const auto& a : apart)
            if (!rec.apart.count(a)) o << "separadas " << a.first << ' ' << a.second << '\n';
        for (const auto& [k, m] : mouths)
            if (!rec.mouths.count(k)) o << "boca " << k.first << ' ' << k.second << ' ' << m << '\n';
        for (const auto& [n, m] : corner_r)
            if (!rec.corner_r.count(n)) o << "esquina " << n << ' ' << m << '\n';
        if (rec.pal.ref <= 0) write_tones(o);
        put_network(o, static_cast<int>(rec.clusters.size()));
        if (!net_text.empty() && net_text.back() != '\n') net_text += '\n';
        net_text += o.str();
    }
    const std::string before = read_bytes(cfg); // (as it is now: the editor may have saved meanwhile)
    const auto now = map::load_global_map(cfg);
    if (before.size() < 16 || !now) return fail(tr_lit("No se pudo leer el global.cfg del mapa"));
    const bool u16 = static_cast<unsigned char>(before[0]) == 0xFF && static_cast<unsigned char>(before[1]) == 0xFE;
    std::string cfg_text = before;
    const auto was = layers; // (the masks' numbers; the editor may have added a texture meanwhile)
    ground_layers(cfg_text);
    if (left_hand) (void)mark_left_hand(cfg_text); // (maps made up to 1.47 lack it)
    const auto is = layers;
    const auto wide_text = [&](const std::string& s) {
        std::string w;
        for (const char c : s) {
            w += c;
            if (u16) w += '\0';
        }
        return w;
    };
    if (auto at = cfg_text.find(wide_text("[NextIDCode]")); at != std::string::npos) {
        const auto nl = wide_text("\n");
        at = cfg_text.find(nl, at);
        if (at != std::string::npos) {
            at += nl.size();
            std::size_t e = at;
            const std::size_t w = u16 ? 2 : 1;
            while (e + w <= cfg_text.size() && cfg_text[e] >= '0' && cfg_text[e] <= '9' && (!u16 || cfg_text[e + 1] == '\0')) e += w;
            cfg_text.replace(at, e - at, wide_text(std::to_string(next_id + 1)));
        }
    }
    for (const auto& k : tiles) {
        if (map::get_kachel_index_with_coord(*now, k.first, k.second) >= 0) return fail(tr_lit("Ese tile ya está en el mapa"));
        cfg_text += wide_text("\r\n[map]\r\n" + std::to_string(k.first) + "\r\n" + std::to_string(k.second) + "\r\n" + file_of(k) + "\r\n");
    }
    struct Move {
        fs::path from, to;
        bool had = false; // (of a tile taken out of the map)
    };
    std::vector<Move> moves;
    std::string said; // (written before the first one: cut half way, undo_cut_extensions puts the map back as it was)
    const auto plan = [&](TileKey k, const fs::path& from, const fs::path& to) {
        moves.push_back({from, to, fs::exists(to, ec)});
        said += std::to_string(k.first) + ' ' + std::to_string(k.second) + '\t' + (moves.back().had ? '1' : '0') + '\t' + path_utf8(from.lexically_relative(stage)) + '\t' + path_utf8(to.lexically_relative(map_dir)) + '\n';
    };
    for (const auto& k : tiles)
        for (const char* sx : {"", ".terrain", ".LM.bmp", ".water"}) {
            const auto from = stage / "map" / (file_of(k) + sx), to = map_dir / (file_of(k) + sx);
            if (!fs::exists(from, ec)) continue;
            if (fs::exists(to, ec) && sx[0] == '\0') return fail(tr_lit("Ese tile ya está en el mapa"));
            plan(k, from, to);
        }
    for (const auto& k : tiles) // the ground's masks
        for (std::size_t i = 0; i < layers.size(); ++i) {
            if (was[i] < 1 || is[i] < 1) continue;
            const auto from = ground_mask(stage / "map" / file_of(k), was[i]), to = ground_mask(map_dir / file_of(k), is[i]);
            if (fs::exists(from, ec)) plan(k, from, to);
        }
    if (!replace_file(stage / "receta_antes.txt", rec.text) || !replace_file(stage / "mudanza.txt", said)) return fail(tr_lit("No se pudo crear la carpeta de trabajo"));
    for (const auto& m : moves) {
        fs::create_directories(m.to.parent_path(), ec);
        if (m.had) {
            fs::path keep = m.to;
            keep += L".antes_de_ampliar";
            if (fs::exists(keep, ec) || !MoveFileExW(m.to.c_str(), keep.c_str(), 0)) return fail(std::string(tr_lit("No se pudo escribir ")) + path_utf8(m.to.filename()));
            aside.push_back(m.to);
        }
        if (!MoveFileExW(m.from.c_str(), m.to.c_str(), MOVEFILE_COPY_ALLOWED)) return fail(std::string(tr_lit("No se pudo escribir ")) + path_utf8(m.to.filename()));
        added.push_back(m.to);
    }
    if (opt.aerials)
        for (const auto& k : tiles) {
            const auto to = map::tile_aerial_jpg_path(opt.omsi_root, map_dir, map_dir / file_of(k));
            fs::create_directories(to.parent_path(), ec);
            if (!fs::exists(to, ec) && fs::exists(kept_photo(k), ec) && fs::copy_file(kept_photo(k), to, ec)) added.push_back(to);
        }
    fs::path spare = map_dir / "global.cfg.antes_de_ampliar";
    for (int k = 2; fs::exists(spare, ec); ++k) spare = map_dir / ("global.cfg.antes_de_ampliar_" + std::to_string(k));
    if (!write_bytes(spare, before)) return fail(std::string(tr_lit("No se pudo escribir ")) + path_utf8(spare.filename()));
    if (!replace_file(map_dir / kRecipe, net_text)) {
        fs::remove(spare, ec);
        return fail(std::string(tr_lit("No se pudo escribir ")) + kRecipe);
    }
    if (!replace_file(cfg, cfg_text)) {
        (void)replace_file(map_dir / kRecipe, rec.text);
        fs::remove(spare, ec);
        return fail(std::string(tr_lit("No se pudo escribir ")) + "global.cfg");
    }
    finished = true;
    write_rail_rules(true);
    clear_far(opt.omsi_root / "Sceneryobjects" / fs::u8path(rec.lib), tiles); // (what was painted there to be seen from afar)
    if (fit.over) {
        char b[260];
        std::snprintf(b, sizeof(b), tr_lit("%d calles viejas entran unos metros en un cruce nuevo del borde: acortalas hasta la boca del cruce para que quede prolijo."), fit.over);
        job.note(b);
    }
    if (fit.loose) {
        char b[260];
        std::snprintf(b, sizeof(b), tr_lit("%d calles no quedaron unidas con las de al lado: revisá el borde."), fit.loose);
        job.note(b);
    }
    if (bad_crossings) {
        char b[160];
        std::snprintf(b, sizeof(b), tr_lit("%d cruces no se pudieron armar solos: quedan para el creador de cruces."), bad_crossings.load());
        job.note(b);
    }
    job.edit([&](Snapshot& s) { s.global_cfg = cfg; });
    for (const auto& k : tiles) {
        map::invalidate_map_tile_cache(map_dir / file_of(k));
        job.push_ready({k.first, k.second, file_of(k)});
    }
    if (!joining) look_at_lanes(map_dir);
    log::info("routegen: enlarging: done " + secs() + ", ids up to " + std::to_string(next_id));
    if (joining) return true; // (its timetable is still to come)
    job.set(tr_lit("Listo"));
    job.edit([&](Snapshot& s) { s.done = true; s.openable = true; });
    return true;
}

#include "routegen/route_map_gen_addline.inc.cpp"

namespace {
std::mutex g_ext_mu;
std::optional<ExtendRequest> g_ext;
std::atomic<bool> g_ext_last{false};
} // namespace

std::string extend_problem(const fs::path& map_dir) {
    std::error_code ec;
    if (map_dir.empty()) return tr_lit("No hay un mapa abierto");
    if (!fs::exists(map_dir / kRecipe, ec)) return tr_lit("Este mapa no se puede ampliar: se generó con una versión anterior o no salió de una línea de colectivo.");
    return {};
}
bool start_extension(Job& job, ExtendRequest req) {
    if (job.running()) return false;
    Options o;
    o.omsi_root = req.omsi_root;
    {
        std::lock_guard<std::mutex> lk(g_ext_mu);
        g_ext = std::move(req);
    }
    if (job.start(o)) return true;
    std::lock_guard<std::mutex> lk(g_ext_mu);
    g_ext.reset();
    return false;
}
bool last_was_extension() { return g_ext_last; }

// True: there was one to run.
static bool run_extension(Job& job) {
    std::optional<ExtendRequest> req;
    {
        std::lock_guard<std::mutex> lk(g_ext_mu);
        req.swap(g_ext);
    }
    g_ext_last = req.has_value();
    g_line_last = req && !req->lines.empty();
    if (!req) return false;
    undo_cut_extensions(req->omsi_root);
    Recipe rec;
    if (!read_recipe(req->map_dir / kRecipe, rec)) {
        const auto why = extend_problem(req->map_dir);
        job.edit([&](Snapshot& s) {
            s.failed = true;
            s.error = why.empty() ? tr_lit("La receta del mapa está dañada: no se puede ampliar") : why;
        });
        return true;
    }
    rec.opt.omsi_root = req->omsi_root;
    if (!req->lines.empty()) {
        {
            std::lock_guard<std::mutex> lk(g_line_mu);
            g_line_files.clear();
        }
        Gen g(rec.opt, job);
        (void)g.add_line(*req, rec);
        return true;
    }
    const auto pending = note_pending(job, req->omsi_root, "ampliar", path_utf8(req->map_dir.filename()), nullptr, req->tiles);
    Gen g(rec.opt, job);
    (void)g.extend(*req, rec);
    return true;
}

namespace {

// A text file's lines with the place of each in its bytes, ANSI or UTF-16 LE (blanks round the text left out).
struct RawLine {
    std::size_t at = 0, end = 0; // bytes
    std::string text;            // (a character outside Latin-1: ?)
};
struct RawText {
    std::string bytes;
    bool wide = false;
    std::vector<RawLine> lines;
    explicit RawText(std::string b) : bytes(std::move(b)) {
        wide = bytes.size() >= 2 && bytes[0] == '\xFF' && bytes[1] == '\xFE';
        const std::size_t w = wide ? 2 : 1;
        RawLine l;
        l.at = wide ? 2 : 0;
        const auto close = [&](std::size_t end) {
            l.end = end;
            const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
            while (!l.text.empty() && blank(l.text.back())) l.text.pop_back(), l.end -= w;
            std::size_t n = 0;
            while (n < l.text.size() && blank(l.text[n])) ++n;
            l.text.erase(0, n), l.at += n * w;
            lines.push_back(std::move(l));
            l = {};
        };
        for (std::size_t i = l.at; i + w <= bytes.size(); i += w) {
            const char c = wide && bytes[i + 1] != '\0' ? '?' : bytes[i];
            if (c != '\n') {
                l.text += c;
                continue;
            }
            close(i);
            l.at = i + w;
        }
        close(l.at + l.text.size() * w);
    }
    [[nodiscard]] std::optional<int> number(std::size_t line) const {
        if (line >= lines.size()) return {};
        const std::string& t = lines[line].text;
        const std::size_t sign = !t.empty() && t[0] == '-';
        if (t.size() == sign || t.size() > 9 + sign || t.find_first_not_of("0123456789", sign) != std::string::npos) return {};
        return std::atoi(t.c_str());
    }
};

struct TileNumbers { // the files with wrong ones
    struct File {
        fs::path rel;
        std::string was, is;
    };
    std::vector<File> files;
    int wrong = 0;
    bool readable = false;
};

TileNumbers find_tile_numbers(const fs::path& map_dir) {
    TileNumbers out;
    std::error_code ec;
    const auto g = map::load_global_map(map_dir / "global.cfg");
    if (!g || g->tiles.empty() || !fs::exists(map_dir / kRecipe, ec)) return out;
    // the tile of every spline and object, by its place in the list
    std::unordered_map<int, int> tile_of_id;
    for (std::size_t i = 0; i < g->tiles.size(); ++i) {
        const RawText t(read_bytes(g->tiles[i].tile_path));
        for (std::size_t l = 0; l < t.lines.size(); ++l) {
            const std::string& tag = t.lines[l].text;
            if (tag != "[object]" && tag != "[spline]" && tag != "[spline_h]" && tag != "[attachObj]" && tag != "[splineAttachement]") continue;
            if (const auto id = t.number(l + 3)) { // (after the flags and the file)
                const auto [it, fresh] = tile_of_id.try_emplace(*id, static_cast<int>(i));
                if (!fresh && it->second != static_cast<int>(i)) it->second = -1; // (twice on the map: which one is meant, nobody knows)
            }
        }
    }
    out.readable = !tile_of_id.empty();
    std::vector<fs::path> tile_files;
    for (const auto& t : g->tiles) tile_files.push_back(t.tile_path);
    const auto first_path = tt::first_path_numbers(map_dir.parent_path().parent_path(), tile_files);
    const auto look = [&](const fs::path& rel) {
        const RawText t(read_bytes(map_dir / rel));
        std::vector<std::pair<std::size_t, int>> put; // line, number
        std::size_t version_at = 0;                   // the first [map] of a global.cfg without [version]
        bool version = rel != fs::path("global.cfg");
        const auto check = [&](std::size_t id_line, std::size_t tile_line) {
            const auto id = t.number(id_line), now = t.number(tile_line);
            if (!id || !now) return;
            const auto it = tile_of_id.find(*id);
            if (it != tile_of_id.end() && it->second >= 0 && it->second != *now) put.push_back({tile_line, it->second});
        };
        for (std::size_t l = 0; l < t.lines.size(); ++l) {
            const std::string& tag = t.lines[l].text;
            if (tag.empty() || tag[0] != '[') continue;
            if (tag == "[version]") version = true;
            if (tag == "[map]" && version_at == 0) version_at = l;
            if (tag == "[track_entry]" || tag == "[StnLink_entry]") check(l + 1, l + 3);
            if (tag == "[track_entry]") { // the number of its path in the tile (up to 1.29: -1, and OMSI 2 finds no way then)
                const auto id = t.number(l + 1), path = t.number(l + 2), now = t.number(l + 4);
                const auto it = id ? first_path.find(*id) : first_path.end();
                const auto of = id ? tile_of_id.find(*id) : tile_of_id.end();
                if (path && now && it != first_path.end() && of != tile_of_id.end() && of->second >= 0 && *now != it->second + *path)
                    put.push_back({l + 4, it->second + *path});
            }
            if (tag == "[station]") check(l + 1, l + 4);
            else if (tag == "[busstop]") check(l + 3, l + 2);
            else if (tag == "[entrypoints]") // type, id, ?, place, turn, tile, name
                for (int k = 0, n = t.number(l + 1).value_or(0); k < n; ++k) check(l + 3 + static_cast<std::size_t>(k) * 12, l + 12 + static_cast<std::size_t>(k) * 12);
        }
        const bool add_version = !version && version_at > 0; // (without it OMSI skips what the timetables say of tiles)
        if (put.empty() && !add_version) return;
        out.wrong += static_cast<int>(put.size()) + add_version;
        std::string is;
        std::size_t from = 0;
        const auto type = [&](std::string_view v) {
            for (const char c : v) {
                is += c;
                if (t.wide) is += '\0';
            }
        };
        bool version_due = add_version;
        const auto up_to = [&](std::size_t at) { // the file as it is, the version going in where it belongs
            if (version_due && at >= t.lines[version_at].at) {
                is.append(t.bytes, from, t.lines[version_at].at - from);
                from = t.lines[version_at].at;
                type("[version]\r\n14\r\n\r\n");
                version_due = false;
            }
            is.append(t.bytes, from, at - from);
        };
        for (const auto& [line, v] : put) { // (in the file's order)
            up_to(t.lines[line].at);
            type(std::to_string(v));
            from = t.lines[line].end;
        }
        up_to(t.bytes.size());
        out.files.push_back({rel, t.bytes, std::move(is)});
    };
    look("global.cfg");
    if (Recipe r; read_recipe(map_dir / kRecipe, r) && r.left_hand) { // (made up to 1.47: nothing says they drive on the left)
        const bool had = !out.files.empty();
        const std::string was = had ? out.files.back().was : read_bytes(map_dir / "global.cfg");
        std::string is = had ? out.files.back().is : was;
        if (mark_left_hand(is)) {
            ++out.wrong;
            if (had) out.files.back().is = std::move(is);
            else out.files.push_back({"global.cfg", was, std::move(is)});
        }
    }
    // The stops up to 1.33: "0 0 10", at most none get on. Only where the map has no other kind (somebody may have meant it).
    {
        struct Mute {
            fs::path rel;
            std::string bytes;
            std::vector<std::size_t> lines;
        };
        std::vector<Mute> mute;
        bool other = false;
        for (const auto& p : tile_files) {
            std::string bytes = read_bytes(p);
            const RawText t(bytes);
            Mute m;
            for (std::size_t l = 0; l + 12 < t.lines.size(); ++l) {
                std::string s(t.lines[l].text);
                if (s.size() < 12) continue;
                for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (s.compare(s.size() - 12, 12, "bus_stop.sco") != 0 || t.number(l + 8) != 7) continue;
                if (t.number(l + 10) == 0 && t.number(l + 11) == 0 && t.number(l + 12) == 10) m.lines.push_back(l + 10);
                else if (t.number(l + 10).value_or(0) > 0) other = true;
            }
            if (!m.lines.empty()) m.rel = p.filename(), m.bytes = std::move(bytes), mute.push_back(std::move(m));
        }
        if (!other)
            for (auto& m : mute) {
                const RawText t(m.bytes);
                std::string is;
                std::size_t from = 0;
                for (const auto l : m.lines) {
                    is.append(t.bytes, from, t.lines[l].at - from);
                    for (const char c : std::string_view("10")) {
                        is += c;
                        if (t.wide) is += '\0';
                    }
                    from = t.lines[l].end;
                }
                is.append(t.bytes, from, t.bytes.size() - from);
                out.wrong += static_cast<int>(m.lines.size());
                out.files.push_back({m.rel, t.bytes, std::move(is)});
            }
    }
    for (const auto& f : fs::directory_iterator(map_dir / "TTData", ec)) {
        std::error_code e2;
        const auto x = f.path().extension();
        if (f.is_regular_file(e2) && (x == ".ttr" || x == ".ttp" || x == ".cfg")) look(fs::path("TTData") / f.path().filename());
    }
    return out;
}

} // namespace

int wrong_tile_numbers(const fs::path& map_dir) { return find_tile_numbers(map_dir).wrong; }

std::string repair_tile_numbers(const fs::path& map_dir, int* fixed) {
    if (fixed) *fixed = 0;
    const auto found = find_tile_numbers(map_dir);
    if (!found.readable) return tr_lit("No se pudo leer el global.cfg del mapa");
    if (found.files.empty()) return {};
    for (const auto& f : found.files)
        if (!omsi::map::restore_track_before_write(map_dir, f.rel)) return tr_lit("No se pudo guardar el punto de restauración: no se cambió nada");
    if (omsi::map::restore_create_point(map_dir, "Antes de corregir los horarios", true).empty())
        return tr_lit("No se pudo guardar el punto de restauración: no se cambió nada");
    for (std::size_t i = 0; i < found.files.size(); ++i) {
        const auto& f = found.files[i];
        if (replace_file(map_dir / f.rel, f.is)) continue;
        while (i-- > 0) (void)replace_file(map_dir / found.files[i].rel, found.files[i].was);
        return std::string(tr_lit("No se pudo escribir ")) + path_utf8(f.rel);
    }
    if (fixed) *fixed = found.wrong;
    log::info("routegen: " + std::to_string(found.wrong) + " tile numbers put right in " + std::to_string(found.files.size()) + " files of " + path_utf8(map_dir.filename()));
    return {};
}
