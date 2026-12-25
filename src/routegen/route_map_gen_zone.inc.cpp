// Part of route_map_gen.cpp: a piece of a map that is there already, made out of the real place (zone.hpp). The zone's
// tiles are generated as a small map of their own; what lies inside the outline is then moved into the open map's
// tiles, with the ground, the water and the paving under it.

namespace {

constexpr const char* kZoneMark = "feditor_zona_temporal.txt";
constexpr double kZoneFull = 12, kZoneFade = 45; // m past the outline: the new ground whole up to here, gone at there

struct Waiting {
    ZoneRequest q;
    Frame fr;
    fs::path stage, lib, sco;
};
std::mutex g_zone_mu;
std::optional<ZoneRequest> g_zone;     // to be run
std::optional<Waiting> g_zone_made;    // to be put into its map
std::atomic<bool> g_zone_last{false};

bool in_poly(const std::vector<V2d>& p, V2d q) {
    bool in = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}
double to_edge(const std::vector<V2d>& p, V2d q) {
    double d = 1e18;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) d = (std::min)(d, seg_dist(q, p[j], p[i]));
    return d;
}
double area_of(const std::vector<V2d>& p) {
    double a = 0;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) a += p[j].x * p[i].y - p[i].x * p[j].y;
    return std::fabs(a) * 0.5;
}
LatLon middle_of(const std::vector<LatLon>& p) {
    double s = 90, n = -90, w = 180, e = -180;
    for (const auto& [la, lo] : p) s = (std::min)(s, la), n = (std::max)(n, la), w = (std::min)(w, lo), e = (std::max)(e, lo);
    return {(s + n) * 0.5, (w + e) * 0.5};
}
std::vector<V2d> on_plane(const Frame& fr, const std::vector<LatLon>& p) {
    std::vector<V2d> v;
    for (const auto& [la, lo] : p) v.push_back(fr.to_plane(la, lo));
    return v;
}
void outline_box(const std::vector<V2d>& p, V2d& lo, V2d& hi) {
    lo = {1e18, 1e18}, hi = {-1e18, -1e18};
    for (const V2d v : p) lo = {(std::min)(lo.x, v.x), (std::min)(lo.y, v.y)}, hi = {(std::max)(hi.x, v.x), (std::max)(hi.y, v.y)};
}
// The tiles it takes: the middle's first, then the others in the order a set has them (as plan_tiles() does: the
// replies kept from the preview serve the generation).
std::vector<TileKey> zone_tiles(const Frame& fr, const std::vector<LatLon>& ll) {
    const auto poly = on_plane(fr, ll);
    V2d lo, hi;
    outline_box(poly, lo, hi);
    const auto m = middle_of(ll);
    TileKey c;
    fr.tile_of(fr.to_plane(m.first, m.second), c.first, c.second);
    std::set<TileKey> s;
    const double step = (std::max)(12.0, (std::max)(hi.x - lo.x, hi.y - lo.y) / 300);
    for (double y = lo.y + 4; y < hi.y - 3; y += step)
        for (double x = lo.x + 4; x < hi.x - 3; x += step)
            if (in_poly(poly, {x, y}) && to_edge(poly, {x, y}) > 3) {
                TileKey k;
                fr.tile_of({x, y}, k.first, k.second);
                s.insert(k);
            }
    s.erase(c);
    std::vector<TileKey> v{c};
    v.insert(v.end(), s.begin(), s.end());
    return v;
}
Box box_of(const Frame& fr, TileKey k) {
    const V2d o = fr.tile_origin(k.first, k.second);
    Box b;
    fr.to_latlon(o, b.s, b.w);
    fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.n, b.e);
    return b;
}
std::string tile_file(TileKey k) { return "tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map"; }

// The open map's tiles on the generator's plane: the same ones on a map with world coordinates; on one of 300 m tiles
// theirs, moved there without turning or stretching (the streets keep fitting together).
struct Onto {
    bool world = false;
    V2d off{}; // plane + off = metres from the corner of tile 0, 0
    const Frame* fr = nullptr;
    [[nodiscard]] double side() const { return world ? fr->tile_span() : 300.0; }
    [[nodiscard]] TileKey tile(V2d p) const {
        TileKey k;
        if (world) fr->tile_of(p, k.first, k.second);
        else k = {static_cast<std::int32_t>(std::floor((p.x + off.x) / 300)), static_cast<std::int32_t>(std::floor((p.y + off.y) / 300))};
        return k;
    }
    [[nodiscard]] V2d origin(TileKey k) const { return world ? fr->tile_origin(k.first, k.second) : V2d{k.first * 300.0 - off.x, k.second * 300.0 - off.y}; }
    [[nodiscard]] V2d file(V2d p, TileKey k) const { return world ? fr->to_file(p, k.first, k.second) : p - origin(k); }
    [[nodiscard]] V2d plane(V2d f, TileKey k) const { return world ? fr->from_file(f, k.first, k.second) : f + origin(k); }
};
Onto onto(const map::GlobalMap& g, const ZoneRequest& q, const Frame& fr) {
    Onto o;
    o.fr = &fr;
    o.world = g.world_coordinates;
    if (o.world) return o;
    const auto m = middle_of(q.poly);
    if (const auto b = map::tile_wgs84_bounds(g, map::build_map_tile_layout(g), 0, 0, q.ref_lat, q.ref_lon))
        o.off = V2d{(m.second - b->west) / (b->east - b->west) * 300.0, (m.first - b->south) / (b->north - b->south) * 300.0} - fr.to_plane(m.first, m.second);
    return o;
}

fs::path photo_kept(const Options& o, TileKey k) {
    const fs::path cache = o.cache_dir.empty() ? o.omsi_root / ".feditor" / "osm" : o.cache_dir;
    return cache / "aerial" / ("t_" + std::to_string(k.first) + "_" + std::to_string(k.second) + "_" + std::to_string(o.aerial_px) + "_" +
                               std::to_string(static_cast<int>(o.satellite)) + "_b.jpg");
}
fs::path map_photo(const ZoneRequest& q, TileKey k, int least) { // the aerial a tile of the map has
    const auto f = map::find_tile_aerial_jpg(q.omsi_root, q.map_dir, q.map_dir / tile_file(k));
    if (!f) return {};
    const auto d = map::read_jpeg_dimensions(*f);
    return d && d->first >= least ? *f : fs::path{};
}
// The aerial of a generator's tile as the map has it: its own file, or on a map of 300 m tiles the pictures of the ones
// it lies on put together into `made`. "" when the map does not have all of it. made "": only look.
fs::path photo_there(const ZoneRequest& q, const Onto& on, TileKey k, const fs::path& made) {
    if (on.world) return map_photo(q, k, 1000);
    const V2d o = on.fr->tile_origin(k.first, k.second);
    const double span = on.fr->tile_span();
    const TileKey a = on.tile(o), b = on.tile(o + V2d{span - 0.01, span - 0.01});
    std::map<TileKey, fs::path> files;
    for (int y = a.second; y <= b.second; ++y)
        for (int x = a.first; x <= b.first; ++x) {
            const auto f = map_photo(q, {x, y}, 500);
            if (f.empty()) return {};
            files[{x, y}] = f;
        }
    if (made.empty()) return files.begin()->second;
    std::map<TileKey, Image> im;
    for (const auto& [t, f] : files) {
        auto i = load_image(f);
        if (!i.ok()) return {};
        im[t] = std::move(i);
    }
    Image out;
    out.w = out.h = q.opt.aerial_px;
    out.bgr.resize(static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 3);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const V2d p = o + V2d{(x + 0.5) * span / out.w, (out.h - y - 0.5) * span / out.h};
            const TileKey t = on.tile(p);
            const auto it = im.find(t);
            if (it == im.end()) continue;
            const V2d l = p - on.origin(t);
            const Rgb c = it->second.at(static_cast<int>(l.x / 300 * it->second.w), static_cast<int>((1 - l.y / 300) * it->second.h));
            auto* d = &out.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(out.w) + static_cast<std::size_t>(x)) * 3];
            d[0] = static_cast<std::uint8_t>(c.b), d[1] = static_cast<std::uint8_t>(c.g), d[2] = static_cast<std::uint8_t>(c.r);
        }
    return save_jpeg(made, out) ? made : fs::path{};
}

std::string zone_problem(const ZoneRequest& q, const std::optional<map::GlobalMap>& g) {
    if (q.map_dir.empty()) return tr_lit("No hay un mapa abierto");
    if (q.poly.size() < 3) return tr_lit("Primero marcá una zona en el mapa");
    if (!g) return tr_lit("No se pudo leer el global.cfg del mapa");
    if (!g->world_coordinates && q.ref_lat == 0 && q.ref_lon == 0)
        return tr_lit("El mapa no tiene ubicación guardada: no se sabe a qué lugar real corresponde.");
    return {};
}
std::string too_large(std::size_t n) {
    char b[200];
    std::snprintf(b, sizeof(b), tr_lit("La zona es muy grande: ocupa %d tiles de 611 m y el máximo es %d. Hacela en partes."), static_cast<int>(n), kZoneTiles);
    return b;
}

// The line as far as it lies inside, as stretches.
void clip_line(const std::vector<V2d>& poly, const std::vector<V2d>& l, const std::function<void(const std::vector<V2d>&)>& out) {
    std::vector<V2d> run;
    const auto end = [&] {
        if (run.size() > 1) out(run);
        run.clear();
    };
    for (std::size_t i = 0; i + 1 < l.size(); ++i) {
        const V2d a = l[i], d = l[i + 1] - a;
        std::vector<double> t{0, 1};
        for (std::size_t m = 0, n = poly.size() - 1; m < poly.size(); n = m++) {
            const V2d c = poly[n], e = poly[m] - c;
            const double k = d.x * e.y - d.y * e.x;
            if (std::fabs(k) < 1e-9) continue;
            const double u = ((c.x - a.x) * e.y - (c.y - a.y) * e.x) / k, v = ((c.x - a.x) * d.y - (c.y - a.y) * d.x) / k;
            if (u > 0 && u < 1 && v >= 0 && v <= 1) t.push_back(u);
        }
        std::sort(t.begin(), t.end());
        for (std::size_t m = 0; m + 1 < t.size(); ++m) {
            if (t[m + 1] - t[m] < 1e-6) continue;
            if (!in_poly(poly, a + d * ((t[m] + t[m + 1]) * 0.5))) {
                end();
                continue;
            }
            if (run.empty()) run.push_back(a + d * t[m]);
            run.push_back(a + d * t[m + 1]);
        }
    }
    end();
}

ZoneLook::Kind look_kind(const Tags& t) {
    const auto &h = tag(t, "highway"), &n = tag(t, "natural"), &l = tag(t, "landuse"), &e = tag(t, "leisure");
    if (!h.empty()) {
        if (!drivable(t) || h == "service" || h == "track") return tag(t, "area") == "yes" ? ZoneLook::green : ZoneLook::path;
        return h == "residential" || h == "living_street" || h == "unclassified" || h == "road" ? ZoneLook::street : ZoneLook::main_street;
    }
    if (!tag(t, "railway").empty()) return ZoneLook::rail;
    if (!tag(t, "man_made").empty()) return ZoneLook::pier;
    if (const auto& b = tag(t, "building"); !b.empty() && b != "no") return ZoneLook::building;
    if (n == "water" || n == "coastline" || !tag(t, "waterway").empty() || l == "basin" || l == "reservoir") return ZoneLook::water;
    if (n == "wood" || n == "scrub" || n == "grassland" || l == "grass" || l == "forest" || l == "recreation_ground" || l == "village_green" ||
        l == "cemetery" || e == "park" || e == "garden" || e == "playground" || e == "pitch" || e == "common" || tag(t, "place") == "square")
        return ZoneLook::green;
    return ZoneLook::kinds;
}

} // namespace

ZoneLook look_at_zone(const ZoneRequest& asked, Job& job) {
    ZoneLook z;
    ZoneRequest q = asked;
    q.opt.omsi_root = q.omsi_root;
    struct Com { // (reading a picture's size needs it, whatever thread this is)
        HRESULT r = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ~Com() {
            if (SUCCEEDED(r)) CoUninitialize();
        }
    } com;
    const auto g = map::load_global_map(q.map_dir / "global.cfg");
    if (z.error = zone_problem(q, g); !z.error.empty()) return z;
    Frame fr;
    const auto m = middle_of(q.poly);
    fr.set_origin(m.first, m.second);
    const auto tiles = zone_tiles(fr, q.poly);
    z.tiles = static_cast<int>(tiles.size());
    if (z.tiles > kZoneTiles) {
        z.error = too_large(tiles.size());
        return z;
    }
    const auto on = onto(*g, q, fr);
    std::error_code ec;
    std::vector<Box> boxes;
    for (const auto& k : tiles) {
        boxes.push_back(box_of(fr, k));
        z.photos += !photo_there(q, on, k, {}).empty() || fs::exists(photo_kept(q.opt, k), ec);
    }
    OsmData d;
    std::string err;
    const fs::path cache = q.opt.cache_dir.empty() ? q.omsi_root / ".feditor" / "osm" : q.opt.cache_dir;
    if (!fetch_features(boxes, d, cache, err, job, [](int, int) {})) {
        z.error = err.empty() ? tr_lit("OpenStreetMap no respondió; probá de nuevo en un rato") : err;
        return z;
    }
    const auto poly = on_plane(fr, q.poly);
    z.area_m2 = area_of(poly);
    std::set<std::string> names;
    const auto add = [&](const OWay& w, ZoneLook::Kind k) {
        std::vector<V2d> p;
        for (const auto n : w.nodes)
            if (const auto it = d.nodes.find(n); it != d.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (p.size() < 2) return;
        const bool closed = w.nodes.front() == w.nodes.back() && p.size() > 3;
        const auto put = [&](const std::vector<V2d>& run, bool shut) {
            ZoneLook::Line l;
            l.kind = k;
            l.closed = shut;
            l.name = tag(w.tags, "name");
            for (const V2d v : run) {
                LatLon o;
                fr.to_latlon(v, o.first, o.second);
                l.pts.push_back(o);
            }
            if (shut) l.pts.pop_back();
            double km = 0;
            for (std::size_t i = 0; i + 1 < run.size(); ++i) km += len(run[i + 1] - run[i]) * 0.001;
            if (k == ZoneLook::street || k == ZoneLook::main_street) {
                z.street_km += km;
                if (!l.name.empty()) names.insert(l.name);
            }
            if (k == ZoneLook::rail) z.rail_km += km;
            z.lines.push_back(std::move(l));
        };
        if (closed && k == ZoneLook::building) { // (all of it, where its middle is inside)
            V2d c{};
            for (std::size_t i = 0; i + 1 < p.size(); ++i) c = c + p[i] * (1.0 / static_cast<double>(p.size() - 1));
            if (!in_poly(poly, c)) return;
            put(p, true);
            ++z.count[k];
            return;
        }
        if (closed && std::all_of(p.begin(), p.end(), [&](V2d v) { return in_poly(poly, v); })) {
            put(p, true);
            ++z.count[k];
            return;
        }
        bool any = false;
        clip_line(poly, p, [&](const std::vector<V2d>& run) { put(run, false), any = true; });
        z.count[k] += any;
    };
    for (const auto& [id, w] : d.ways)
        if (!w.nodes.empty())
            if (const auto k = look_kind(w.tags); k != ZoneLook::kinds) add(w, k);
    for (const auto& [id, r] : d.rels) {
        const auto k = look_kind(r.tags);
        if (k != ZoneLook::water && k != ZoneLook::green) continue;
        for (const auto& mb : r.members)
            if (mb.type == 'w')
                if (const auto it = d.ways.find(mb.ref); it != d.ways.end() && !it->second.nodes.empty() && look_kind(it->second.tags) == ZoneLook::kinds) add(it->second, k);
    }
    for (const auto& [id, n] : d.nodes) {
        if (n.tags.empty()) continue;
        const auto& h = tag(n.tags, "highway");
        auto* to = tag(n.tags, "natural") == "tree" ? &z.trees : h == "bus_stop" ? &z.stops : h == "traffic_signals" ? &z.signals : h == "crossing" ? &z.crossings : nullptr;
        if (to && in_poly(poly, fr.to_plane(n.lat, n.lon))) to->push_back({n.lat, n.lon});
    }
    z.names.assign(names.begin(), names.end());
    return z;
}

std::string start_zone(Job& job, ZoneRequest q) {
    if (job.running()) return tr_lit("Ya hay una generación en marcha");
    const auto g = map::load_global_map(q.map_dir / "global.cfg");
    if (const auto why = zone_problem(q, g); !why.empty()) return why;
    Frame fr;
    const auto m = middle_of(q.poly);
    fr.set_origin(m.first, m.second);
    if (const auto n = zone_tiles(fr, q.poly).size(); n > static_cast<std::size_t>(kZoneTiles)) return too_large(n);
    drop_zone();
    Options o;
    o.omsi_root = q.omsi_root;
    {
        std::lock_guard<std::mutex> lk(g_zone_mu);
        g_zone = std::move(q);
    }
    if (job.start(o)) return {};
    std::lock_guard<std::mutex> lk(g_zone_mu);
    g_zone.reset();
    return tr_lit("Ya hay una generación en marcha");
}
bool last_was_zone() { return g_zone_last; }
fs::path zone_waiting() {
    std::lock_guard<std::mutex> lk(g_zone_mu);
    return g_zone_made ? g_zone_made->q.map_dir : fs::path{};
}

// The small map itself (never a folder without the mark in it).
static void remove_stage(const fs::path& stage) {
    std::error_code ec;
    if (!stage.empty() && fs::exists(stage / kZoneMark, ec)) fs::remove_all(stage, ec);
}
void drop_zone() {
    std::optional<Waiting> w;
    {
        std::lock_guard<std::mutex> lk(g_zone_mu);
        w.swap(g_zone_made);
    }
    if (!w) return;
    remove_stage(w->stage);
    std::error_code ec; // (names that nothing had before it)
    fs::remove_all(w->lib, ec);
    fs::remove_all(w->sco, ec);
}

static bool run_zone(Job& job) {
    std::optional<ZoneRequest> req;
    {
        std::lock_guard<std::mutex> lk(g_zone_mu);
        req.swap(g_zone);
    }
    g_zone_last = req.has_value();
    if (!req) return false;
    const auto g = map::load_global_map(req->map_dir / "global.cfg");
    if (!g) {
        job.edit([](Snapshot& s) { s.failed = true, s.error = tr_lit("No se pudo leer el global.cfg del mapa"); });
        return true;
    }
    std::error_code ec;
    std::vector<fs::path> left; // (one a crash left behind)
    for (const auto& f : fs::directory_iterator(req->omsi_root / "maps", ec))
        if (f.path().filename().wstring().rfind(L"zona_", 0) == 0) left.push_back(f.path());
    for (const auto& f : left) remove_stage(f);
    Waiting w;
    Options o = req->opt;
    o.omsi_root = req->omsi_root;
    for (int n = 1;; ++n) { // a name nothing has yet
        o.folder = "zona_" + std::to_string(n) + "_" + file_stem(path_utf8(req->map_dir.filename()), 20);
        const auto lib = "feditor_" + file_stem(o.folder, 32);
        w.stage = o.omsi_root / "maps" / fs::u8path(o.folder);
        w.lib = o.omsi_root / "Splines" / lib;
        w.sco = o.omsi_root / "Sceneryobjects" / lib;
        if (!fs::exists(w.stage, ec) && !fs::exists(w.lib, ec) && !fs::exists(w.sco, ec)) break;
    }
    o.friendly = o.folder;
    const auto m = middle_of(req->poly);
    LineVariant v;
    v.name = tr_lit("Zona");
    v.lat = m.first, v.lon = m.second, v.around = 1;
    o.lines = {v};
    o.gtfs_zip.clear();
    o.gtfs_more.clear();
    o.only_route = false;
    o.max_tiles = 0;
    o.nearby_lines = false;
    w.fr.set_origin(m.first, m.second);
    const auto tiles = zone_tiles(w.fr, req->poly);
    o.edits = {};
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b) o.edits.drop_tiles.insert({tiles[0].first + a, tiles[0].second + b});
    for (const auto& k : tiles) o.edits.drop_tiles.erase(k), o.edits.add_tiles.insert(k);
    req->opt = o;
    Gen gen(o, job);
    gen.part = true;
    const fs::path tmp = o.omsi_root / ".feditor" / "zona";
    if (o.aerials) {
        job.set(tr_lit("Usando las fotos aéreas que ya tiene el mapa"));
        const auto on = onto(*g, *req, w.fr);
        fs::create_directories(tmp, ec);
        for (const auto& k : tiles) {
            if (fs::exists(photo_kept(o, k), ec)) continue;
            if (const auto f = photo_there(*req, on, k, tmp / ("t_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".jpg")); !f.empty()) gen.own_photos[k] = f;
        }
        log::info("routegen: zone: " + std::to_string(gen.own_photos.size()) + " of " + std::to_string(tiles.size()) + " photos from the map itself");
    }
    bool ok = false;
    try {
        ok = gen.run();
    } catch (const std::exception& e) {
        job.edit([&](Snapshot& s) { s.failed = true, s.error = e.what(); });
    }
    fs::remove_all(tmp, ec);
    if (fs::exists(w.stage, ec)) (void)write_bytes(w.stage / kZoneMark, "Feditor\r\n");
    w.fr = gen.fr; // (as the streets were laid)
    w.q = std::move(*req);
    {
        std::lock_guard<std::mutex> lk(g_zone_mu);
        g_zone_made = std::move(w);
    }
    if (!ok || job.cancelled()) {
        drop_zone();
        return true;
    }
    job.set(tr_lit("Zona lista"));
    job.edit([](Snapshot& s) { s.done = true; });
    return true;
}

namespace {

// A ground mask of 8 bits a point, as Gen::write_mask() leaves them: its side, 0 when it is of another kind.
int read_mask(const fs::path& f, std::vector<std::uint8_t>& a) {
    const std::string b = read_bytes(f);
    if (b.size() < 128 || b.compare(0, 4, "DDS ") != 0) return 0;
    std::uint32_t h[31];
    std::memcpy(h, b.data() + 4, sizeof(h));
    const std::size_t n = h[2];
    if (h[3] != n || n < 16 || n > 4096 || h[21] != 8 || h[20] != 0 || b.size() < 128 + n * n) return 0;
    a.assign(b.begin() + 128, b.begin() + 128 + static_cast<std::ptrdiff_t>(n * n));
    return static_cast<int>(n);
}

struct ZonePut { // put_zone(), step by step
    Waiting w;
    ZoneDone out;
    map::GlobalMap g, sg; // the map, the small one
    Onto on;
    std::vector<V2d> poly;
    struct Stage {
        map::MapTileData t;
        std::vector<float> h;
        std::optional<std::array<double, 4>> water;
    };
    std::map<TileKey, Stage> made;
    struct There {
        fs::path file;
        map::MapTileData was, t;
        std::vector<float> h, h1;
        std::size_t splines = 0, objects = 0; // how many of them are the map's own
        bool changed = false;
        bool ground = false, wet = false;
        std::array<double, 4> level{};
        std::map<int, std::vector<char>> masks; // by layer, as many points as the map's entry says
    };
    std::map<TileKey, There> there;
    double dz = 0;
    std::int32_t most = 0; // the highest number the map uses

    bool fail(const std::string& e) {
        out.error = e;
        return false;
    }
    [[nodiscard]] double span() const { return w.fr.tile_span(); }
    [[nodiscard]] static Piece piece_of(const map::SplineInst& s) {
        Piece pc;
        pc.p = {s.position.x, s.position.y};
        pc.heading = s.heading_deg, pc.radius = s.radius, pc.length = s.length;
        return pc;
    }
    [[nodiscard]] static V2d spline_at(const map::SplineInst& s, double x) {
        V2d p, d;
        along(piece_of(s), x, p, d);
        return p;
    }
    // the small map's tile nearest to p, and p moved onto it
    TileKey nearest(V2d& p) const {
        double best = 1e18;
        TileKey bk{};
        V2d bp = p;
        for (const auto& [k, m] : made) {
            const V2d o = w.fr.tile_origin(k.first, k.second);
            const V2d c{(std::clamp)(p.x, o.x, o.x + span()), (std::clamp)(p.y, o.y, o.y + span())};
            if (const double d = len(c - p); d < best) best = d, bk = k, bp = c;
        }
        p = bp;
        return bk;
    }
    [[nodiscard]] double new_z(V2d p) const {
        const TileKey k = nearest(p);
        const V2d o = w.fr.tile_origin(k.first, k.second);
        return editor::sample_terrain_height(made.at(k).h, static_cast<float>(span()), static_cast<float>(p.x - o.x), static_cast<float>(p.y - o.y));
    }
    [[nodiscard]] double level_at(TileKey k, V2d p) const { // of the small map's water (SW SE NW NE), as the map will have it
        const auto& lv = *made.at(k).water;
        const V2d o = w.fr.tile_origin(k.first, k.second);
        const double a = (p.x - o.x) / span(), b = (p.y - o.y) / span();
        return (lv[0] * (1 - a) + lv[1] * a) * (1 - b) + (lv[2] * (1 - a) + lv[3] * a) * b + dz;
    }
    [[nodiscard]] std::optional<double> level_at(V2d p) const {
        const TileKey k = nearest(p);
        if (!made.at(k).water) return {};
        return level_at(k, p);
    }
    [[nodiscard]] std::optional<double> old_z(V2d p) const {
        const auto it = there.find(on.tile(p));
        if (it == there.end() || it->second.h.size() < 61 * 61) return {};
        const V2d l = p - on.origin(it->first);
        return editor::sample_terrain_height(it->second.h, static_cast<float>(on.side()), static_cast<float>(l.x), static_cast<float>(l.y));
    }

    bool load() {
        auto a = map::load_global_map(w.q.map_dir / "global.cfg"), b = map::load_global_map(w.stage / "global.cfg");
        if (!a || !b) return fail(tr_lit("No se pudo leer el global.cfg del mapa"));
        g = std::move(*a), sg = std::move(*b);
        on = onto(g, w.q, w.fr);
        poly = on_plane(w.fr, w.q.poly);
        for (const auto& k : w.q.opt.edits.add_tiles) {
            const auto f = w.stage / tile_file(k);
            auto t = map::load_map_tile(f, w.q.omsi_root);
            auto h = editor::load_terrain_heights(f);
            if (!t || !h) continue;
            Stage m{std::move(*t), std::move(*h), {}};
            if (const auto by = read_bytes(w.stage / (tile_file(k) + ".water")); by.size() >= 20) {
                float v[4];
                std::memcpy(v, by.data() + 4, 16);
                m.water = {v[0], v[1], v[2], v[3]};
            }
            made.emplace(k, std::move(m));
        }
        if (made.empty()) return fail(tr_lit("No se pudo leer lo que se generó"));
        V2d lo, hi;
        outline_box(poly, lo, hi);
        const double side = on.side();
        for (const auto& ref : g.tiles) {
            most = (std::max)(most, highest_id(ref.tile_path));
            const TileKey k{ref.grid_x, ref.grid_y};
            const V2d o = on.origin(k);
            if (o.x > hi.x + kZoneFade || o.y > hi.y + kZoneFade || o.x + side < lo.x - kZoneFade || o.y + side < lo.y - kZoneFade) continue;
            map::invalidate_map_tile_cache(ref.tile_path);
            auto t = map::load_map_tile(ref.tile_path, w.q.omsi_root);
            if (!t) return fail(std::string(tr_lit("No se pudo leer ")) + path_utf8(ref.tile_path.filename()));
            There th;
            th.file = ref.tile_path;
            th.was = *t;
            th.t = std::move(*t);
            if (auto h = editor::load_terrain_heights(ref.tile_path)) th.h = std::move(*h);
            there.emplace(k, std::move(th));
        }
        return !there.empty() || fail(tr_lit("La zona no toca ningún tile del mapa"));
    }
    // a map at heights of its own (flat, or from another source): the zone is lifted to it as a whole
    void level() {
        std::vector<double> d;
        for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
            for (double s = 0, l = len(poly[i] - poly[j]); s < l; s += 8) {
                const V2d p = poly[j] + (poly[i] - poly[j]) * (s / l);
                if (const auto z = old_z(p)) d.push_back(*z - new_z(p));
            }
        if (d.empty()) return;
        std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
        if (const double m = d[d.size() / 2]; std::fabs(m) > 0.75) dz = m;
    }
    void clear() { // what the map has inside goes
        std::set<std::int32_t> starts;
        for (const auto& e : g.entrypoints) starts.insert(e.id);
        for (auto& [key, th] : there) {
            const TileKey k = key;
            auto& t = th.t;
            const auto inside = [&](V2d f) { return in_poly(poly, on.plane(f, k)); };
            const auto n0 = t.objects.size() + t.attachments.size() + t.spline_attachments.size() + t.splines.size();
            std::set<std::int32_t> gone;
            std::vector<int> index(t.splines.size(), -1);
            std::vector<map::SplineInst> keep;
            for (std::size_t i = 0; i < t.splines.size(); ++i) {
                const auto& s = t.splines[i];
                if (inside(spline_at(s, s.length * 0.5))) gone.insert(s.id);
                else index[i] = static_cast<int>(keep.size()), keep.push_back(s);
            }
            t.splines = std::move(keep);
            for (auto& s : t.splines) {
                if (gone.count(s.next_id)) s.next_id = 0;
                if (gone.count(s.prev_id)) s.prev_id = 0;
            }
            std::erase_if(t.spline_attachments, [&](map::MapSplineAttachmentInst& a) {
                if (a.spline_index < 0 || static_cast<std::size_t>(a.spline_index) >= index.size()) return false;
                a.spline_index = index[static_cast<std::size_t>(a.spline_index)];
                return a.spline_index < 0;
            });
            std::erase_if(t.objects, [&](const map::MapObjectInst& o) {
                if (starts.count(o.id) || !inside({o.position.x, o.position.y})) return false;
                gone.insert(o.id);
                return true;
            });
            std::erase_if(t.attachments, [&](const map::MapAttachObjectInst& a) { return gone.count(a.parent_id) > 0; });
            const auto n1 = t.objects.size() + t.attachments.size() + t.spline_attachments.size() + t.splines.size();
            out.removed += static_cast<int>(n0 - n1);
            th.changed |= n0 != n1;
        }
    }
    bool move_in(Gen& gen) {
        std::vector<int> group(sg.unsched_vehgroups.size(), -1); // the traffic's groups by their place in either map
        for (std::size_t i = 0; i < group.size(); ++i)
            for (std::size_t j = 0; j < g.unsched_vehgroups.size(); ++j)
                if (g.unsched_vehgroups[j].name == sg.unsched_vehgroups[i].name) group[i] = static_cast<int>(j);
        const auto rules = [&](std::vector<map::PathRuleEntry>& r) {
            std::erase_if(r, [&](map::PathRuleEntry& e) {
                if (e.keyword != "trafficdensity") return false;
                const int n = e.extra >= 0 && static_cast<std::size_t>(e.extra) < group.size() ? group[static_cast<std::size_t>(e.extra)] : -1;
                if (n >= 0) e.extra = n;
                return n < 0;
            });
        };
        for (auto& [k, th] : there) th.splines = th.t.splines.size(), th.objects = th.t.objects.size();
        std::set<std::int32_t> taken;
        int off_map = 0;
        const auto cruces = path_utf8(w.sco / "cruces");
        for (const auto& [key, m] : made) {
            const TileKey k = key;
            const auto plane = [&](V2d f) { return w.fr.from_file(f, k.first, k.second); };
            for (const auto& s : m.t.splines) {
                const V2d p = plane({s.position.x, s.position.y});
                if (!in_poly(poly, p) && !in_poly(poly, plane(spline_at(s, s.length * 0.5))) && !in_poly(poly, plane(spline_at(s, s.length)))) continue;
                const auto to = on.tile(p);
                const auto it = there.find(to);
                if (it == there.end()) {
                    ++off_map;
                    continue;
                }
                auto n = s;
                const V2d f = on.file(p, to);
                n.position.x = static_cast<float>(f.x), n.position.y = static_cast<float>(f.y), n.position.z += static_cast<float>(dz);
                rules(n.path_rules);
                it->second.t.splines.push_back(std::move(n));
                taken.insert(s.id);
                ++out.splines;
            }
            for (const auto& o : m.t.objects) {
                if (o.sco_path.filename() == "entrypoint_bus.sco") continue;
                const V2d p = plane({o.position.x, o.position.y});
                // (a crossing just outside: the streets inside end on it)
                if (!in_poly(poly, p) && !(path_utf8(o.sco_path).rfind(cruces, 0) == 0 && to_edge(poly, p) < 20)) continue;
                const auto to = on.tile(p);
                const auto it = there.find(to);
                if (it == there.end()) {
                    ++off_map;
                    continue;
                }
                auto n = o;
                const V2d f = on.file(p, to);
                n.position.x = static_cast<float>(f.x), n.position.y = static_cast<float>(f.y);
                if (gen.is_abs(o.sco_path)) n.position.z += static_cast<float>(dz);
                rules(n.path_rules);
                it->second.t.objects.push_back(std::move(n));
                taken.insert(o.id);
                ++out.objects;
            }
        }
        if (taken.empty()) return fail(tr_lit("No quedó nada adentro de la zona"));
        if (off_map) {
            char b[160];
            std::snprintf(b, sizeof(b), tr_lit("%d elementos caían fuera de los tiles del mapa y no se pusieron"), off_map);
            out.notes.push_back(b);
        }
        // numbers past the map's
        const auto renumber = [&](std::int32_t& id) { id = id && taken.count(id) ? id + most : 0; };
        for (auto& [k, th] : there) {
            for (std::size_t i = th.splines; i < th.t.splines.size(); ++i) {
                auto& s = th.t.splines[i];
                renumber(s.id), renumber(s.next_id), renumber(s.prev_id);
            }
            for (std::size_t i = th.objects; i < th.t.objects.size(); ++i) renumber(th.t.objects[i].id), renumber(th.t.objects[i].varparent_id);
            th.changed |= th.splines < th.t.splines.size() || th.objects < th.t.objects.size();
        }
        next = *taken.rbegin() + most + 1;
        return true;
    }
    std::int32_t next = 0;
    void ground() {
        // the streets that stay, just outside: the ground under them is not touched
        std::set<std::pair<int, int>> firm; // by 6 m
        const auto cell6 = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / 6)), static_cast<int>(std::floor(p.y / 6))}; };
        for (const auto& [k, th] : there)
            for (std::size_t i = 0; i < th.splines; ++i) {
                const auto& s = th.t.splines[i];
                for (double x = 0; x <= s.length; x += 5) {
                    const V2d p = on.plane(spline_at(s, x), k);
                    if (in_poly(poly, p) || to_edge(poly, p) > kZoneFade + 12) continue;
                    const auto c = cell6(p);
                    for (int a = -2; a <= 2; ++a)
                        for (int b = -2; b <= 2; ++b) firm.insert({c.first + a, c.second + b});
                }
            }
        // past the small map's own ground: the difference at its edge, fading out
        for (auto& [k, th] : there) {
            if (th.h.size() < 61 * 61) {
                if (th.changed) out.notes.push_back(path_utf8(th.file.filename()) + ": " + tr_lit("el tile no tiene terreno (.terrain): se dejó así"));
                continue;
            }
            th.h1 = th.h;
            const V2d o = on.origin(k);
            const double st = on.side() / 60;
            for (int y = 0; y < 61; ++y)
                for (int x = 0; x < 61; ++x) {
                    const V2d p = o + V2d{x * st, y * st};
                    double t = 1;
                    if (!in_poly(poly, p)) {
                        const double d = to_edge(poly, p);
                        if (d >= kZoneFade || firm.count(cell6(p))) continue;
                        t = (std::clamp)((kZoneFade - d) / (kZoneFade - kZoneFull), 0.0, 1.0);
                        t = t * t * (3 - 2 * t);
                    }
                    const auto i = static_cast<std::size_t>(y * 61 + x);
                    V2d c = p;
                    (void)nearest(c);
                    const double was = len(c - p) < 0.5 ? th.h[i] : old_z(c).value_or(th.h[i]);
                    double z = new_z(c) + dz;
                    if (t < 1 || !in_poly(poly, p)) // (a harbour's bed ends at the outline, with a bank)
                        if (const auto lv = level_at(c); lv && w.q.water && z < *lv + 0.4) z = (std::max)(was, *lv + 0.4);
                    th.h1[i] = static_cast<float>(th.h[i] + t * (z - was));
                }
            th.ground = th.h1 != th.h;
            th.changed |= th.ground;
        }
    }
    void water() {
        if (!w.q.water) return;
        std::error_code ec;
        for (auto& [k, th] : there) {
            if (!th.ground) continue;
            const V2d o = on.origin(k);
            const double side = on.side();
            // the small map's wet tile that shares most with this one inside the outline
            std::map<TileKey, int> share;
            for (double y = 5; y < side; y += 10)
                for (double x = 5; x < side; x += 10) {
                    const V2d p = o + V2d{x, y};
                    TileKey s;
                    w.fr.tile_of(p, s.first, s.second);
                    if (const auto it = made.find(s); it != made.end() && it->second.water && in_poly(poly, p)) ++share[s];
                }
            const TileKey* best = nullptr;
            for (const auto& [s, n] : share)
                if (!best || n > share.at(*best)) best = &s;
            if (!best) continue;
            const auto at = [&](V2d p) { return level_at(*best, p); };
            int in = 0, dry = 0, low = 0;
            for (int y = 0; y < 61; ++y)
                for (int x = 0; x < 61; ++x) {
                    const V2d p = o + V2d{x * side / 60, y * side / 60};
                    const bool under = th.h1[static_cast<std::size_t>(y * 61 + x)] < at(p) - 0.02;
                    if (in_poly(poly, p)) in += under;
                    else ++dry, low += under;
                }
            if (!in) continue;
            if (fs::exists(fs::path(th.file.wstring() + L".water"), ec)) continue; // (its own stays)
            if (low > 20 && low * 50 > dry) {
                out.notes.push_back(path_utf8(th.file.filename()) + ": " + tr_lit("no se puso el agua, porque taparía terreno bajo fuera de la zona"));
                continue;
            }
            th.wet = true;
            th.level = {at(o), at(o + V2d{side, 0}), at(o + V2d{0, side}), at(o + V2d{side, side})};
            th.changed = true;
        }
    }
    // the paving and the bare earth, as masks of the map's own layers
    void paving(const Gen::Layers& from, const Gen::Layers& to, const Gen::Layers& px) {
        for (std::size_t l = 0; l < from.size(); ++l) {
            if (from[l] < 1 || to[l] < 1) continue;
            const int N = px[l];
            std::map<TileKey, std::pair<int, std::vector<std::uint8_t>>> src;
            for (const auto& [k, m] : made)
                if (auto& s = src[k]; !(s.first = read_mask(Gen::ground_mask(w.stage / tile_file(k), from[l]), s.second))) src.erase(k);
            for (auto& [k, th] : there) {
                if (!th.changed) continue;
                std::error_code ec;
                const auto f = Gen::ground_mask(th.file, to[l]);
                std::vector<std::uint8_t> old;
                const int on_side = fs::exists(f, ec) ? read_mask(f, old) : 0;
                if (!on_side && fs::exists(f, ec)) continue; // (of another kind: left alone)
                std::vector<char> a(static_cast<std::size_t>(N) * N, 0);
                const V2d o = on.origin(k);
                const double st = on.side() / N;
                bool any = false;
                for (int j = 0; j < N; ++j)
                    for (int i = 0; i < N; ++i) { // (the first row is the north)
                        const V2d p = o + V2d{(i + 0.5) * st, (N - j - 0.5) * st};
                        std::uint8_t v = 0;
                        const bool in = in_poly(poly, p);
                        if (!in) v = on_side ? old[static_cast<std::size_t>(j * on_side / N) * static_cast<std::size_t>(on_side) + static_cast<std::size_t>(i * on_side / N)] : 0;
                        else {
                            TileKey s;
                            w.fr.tile_of(p, s.first, s.second);
                            if (const auto it = src.find(s); it != src.end()) {
                                const V2d so = w.fr.tile_origin(s.first, s.second);
                                const int n = it->second.first;
                                const int x = (std::clamp)(static_cast<int>((p.x - so.x) / span() * n), 0, n - 1);
                                const int y = (std::clamp)(static_cast<int>((1 - (p.y - so.y) / span()) * n), 0, n - 1);
                                v = it->second.second[static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)];
                            }
                            any |= v != 0 || on_side;
                        }
                        a[static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i)] = static_cast<char>(v);
                    }
                if (any) th.masks[to[l]] = std::move(a);
            }
        }
    }
    bool write(Gen& gen, const std::string& cfg_was, const std::string& cfg_is) {
        std::error_code ec;
        std::vector<fs::path> rel{"global.cfg"};
        for (const auto& [k, th] : there) {
            if (!th.changed) continue;
            const auto n = fs::relative(th.file, w.q.map_dir, ec);
            for (const wchar_t* sx : {L"", L".terrain", L".LM.bmp", L".water"}) rel.push_back(fs::path(n.wstring() + sx));
            for (const auto& [l, a] : th.masks) rel.push_back(fs::relative(Gen::ground_mask(th.file, l), w.q.map_dir, ec));
        }
        for (const auto& r : rel)
            if (!map::restore_track_before_write(w.q.map_dir, r)) return fail(tr_lit("No se pudo guardar el punto de restauración: no se cambió nada"));
        const auto point = map::restore_create_point(w.q.map_dir, "Antes de generar una zona", true);
        if (point.empty()) return fail(tr_lit("No se pudo guardar el punto de restauración: no se cambió nada"));
        for (const auto& r : rel) fsutil::break_link(w.q.map_dir / r);
        const auto put = [&]() -> fs::path { // the file that could not be written
            for (auto& [k, th] : there) {
                if (!th.changed) continue;
                map::remap_objects_from_file_order(th.t, th.was);
                if (!map::write_tile_map_file(th.file, th.t, w.q.omsi_root)) return th.file;
                if (th.ground) {
                    if (!map::write_terrain_heights(th.file, th.h1)) return th.file.wstring() + L".terrain";
                    (void)omsi::map::write_tile_lightmap_bmp(th.file, th.h1);
                }
                if (th.wet) gen.water[k] = th.level, gen.write_water(th.file, k);
                for (const auto& [l, a] : th.masks) {
                    const auto f = Gen::ground_mask(th.file, l);
                    if (!Gen::write_mask(f, a, static_cast<int>(std::lround(std::sqrt(static_cast<double>(a.size())))))) return f;
                }
                map::invalidate_map_tile_cache(th.file);
                ++out.tiles;
            }
            if (cfg_is != cfg_was && !replace_file(w.q.map_dir / "global.cfg", cfg_is)) return w.q.map_dir / "global.cfg";
            return {};
        };
        if (const auto bad = put(); !bad.empty()) { // all or nothing
            std::string e;
            (void)map::restore_apply_point(w.q.map_dir, point, nullptr, &e);
            return fail(std::string(tr_lit("No se pudo escribir ")) + path_utf8(bad.filename()));
        }
        return true;
    }
    bool run() {
        const std::string cfg_was = read_bytes(w.q.map_dir / "global.cfg");
        if (!load()) return false;
        // the number the map gives next
        std::string cfg_is = cfg_was;
        const bool u16 = cfg_was.size() > 1 && static_cast<unsigned char>(cfg_was[0]) == 0xFF && static_cast<unsigned char>(cfg_was[1]) == 0xFE;
        const std::size_t cw = u16 ? 2 : 1;
        const auto wide = [&](const std::string& s) {
            std::string o;
            for (const char c : s) {
                o += c;
                if (u16) o += '\0';
            }
            return o;
        };
        std::size_t id_at = cfg_is.find(wide("[NextIDCode]")), id_len = 0;
        if (id_at != std::string::npos) id_at = cfg_is.find(wide("\n"), id_at);
        if (id_at != std::string::npos) {
            id_at += cw;
            std::string n;
            while (id_at + id_len < cfg_is.size() && std::isdigit(static_cast<unsigned char>(cfg_is[id_at + id_len])) && n.size() < 9) n += cfg_is[id_at + id_len], id_len += cw;
            most = (std::max)(most, std::atoi(n.c_str()));
        }
        Job quiet;
        Gen gen(w.q.opt, quiet);
        gen.lib_dir = w.lib;
        gen.sco_dir = w.sco;
        gen.map_dir = w.q.map_dir;
        level();
        if (w.q.clear) clear();
        if (!move_in(gen)) return false;
        ground();
        water();
        if (id_at != std::string::npos) cfg_is.replace(id_at, id_len, wide(std::to_string(next)));
        std::string stage_cfg = read_bytes(w.stage / "global.cfg");
        gen.ground_layers(stage_cfg);
        const auto from = gen.layers;
        const std::string plain = cfg_is;
        gen.ground_layers(cfg_is);
        const auto to = gen.layers;
        paving(from, to, gen.layer_px);
        if (std::none_of(there.begin(), there.end(), [](const auto& t) { return !t.second.masks.empty(); })) cfg_is = plain; // (no layer for nothing)
        if (!write(gen, cfg_was, cfg_is)) return false;
        const auto mid = middle_of(w.q.poly);
        for (auto& [k, th] : there)
            if (th.ground) th.h = th.h1;
        out.z = static_cast<float>(old_z(w.fr.to_plane(mid.first, mid.second)).value_or(0));
        if (w.q.opt.aerials && on.world) { // the aerials fetched for it, where the map had none
            std::error_code ec;
            for (const auto& [k, th] : there) {
                const auto f = map::tile_aerial_jpg_path(w.q.omsi_root, w.q.map_dir, th.file);
                if (!th.changed || map::find_tile_aerial_jpg(w.q.omsi_root, w.q.map_dir, th.file) || !fs::exists(photo_kept(w.q.opt, k), ec)) continue;
                fs::create_directories(f.parent_path(), ec);
                fs::copy_file(photo_kept(w.q.opt, k), f, ec);
            }
        }
        return true;
    }
};

} // namespace

ZoneDone put_zone() {
    auto z = std::make_unique<ZonePut>();
    {
        std::lock_guard<std::mutex> lk(g_zone_mu);
        if (!g_zone_made) {
            z->out.error = tr_lit("No hay ninguna zona generada");
            return z->out;
        }
        z->w = *g_zone_made;
    }
    bool ok = false;
    try {
        ok = z->run();
    } catch (const std::exception& e) {
        z->out.error = e.what();
    }
    if (!ok) {
        if (z->out.error.empty()) z->out.error = tr_lit("No se pudo sumar la zona al mapa");
        log::warn("routegen: zone: " + z->out.error);
        drop_zone();
        return z->out;
    }
    {
        std::lock_guard<std::mutex> lk(g_zone_mu);
        g_zone_made.reset();
    }
    remove_stage(z->w.stage); // (its splines and objects stay: the map uses them now)
    log::info("routegen: zone put into " + path_utf8(z->w.q.map_dir.filename()) + ": " + std::to_string(z->out.splines) + " splines, " + std::to_string(z->out.objects) +
              " objects, " + std::to_string(z->out.removed) + " taken away, " + std::to_string(z->out.tiles) + " tiles, lifted " + std::to_string(z->dz) + " m");
    return z->out;
}
