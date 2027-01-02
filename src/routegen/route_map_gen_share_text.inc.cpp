// Part of route_map_gen.cpp: a map's recipe as a text for others, and back (map_share.hpp).

namespace {

// (the catalogues' files only: feed_file. A file of the user's own nobody else has.)
bool catalogue_file(const std::string& n) {
    return n.size() > 9 && n.size() < 120 && n.rfind("gtfs_", 0) == 0 && n.compare(n.size() - 4, 4, ".zip") == 0 &&
           std::all_of(n.begin(), n.end() - 4, [](unsigned char c) { return std::isalnum(c) || c == '_'; });
}
std::string file_only(const fs::path& p) { return path_utf8(p.filename()); }

// Without what is of one disk: pictures, packs, buses and maps the other one may not have.
void plain_options(Options& o) {
    const Options usual;
    o.omsi_root.clear(), o.cache_dir.clear(), o.vehicle_pack.clear(), o.folder.clear(), o.friendly.clear();
    o.pack.clear(), o.walk_picture.clear(), o.rail_picture.clear(), o.ai_map.clear(), o.ai_depot.clear();
    o.bus = usual.bus, o.train.clear(), o.tram.clear(), o.metro_train.clear();
    o.objects = {};
    o.edits.line_bus.clear();
    const auto within = [](auto v, auto a, auto b) { return v >= a && v <= b ? v : a; }; // (a number that is none fails both)
    o.corridor_m = within(o.corridor_m, 20.f, 2000.f);
    o.max_tiles = within(o.max_tiles, 0, 100000);
    o.max_nearby = within(o.max_nearby, 0, 1000);
    o.aerial_px = o.aerial_px >= 256 && o.aerial_px <= 4096 ? o.aerial_px : usual.aerial_px;
    o.headway_min = within(o.headway_min, 1, 240);
    o.first_hour = within(o.first_hour, 0, 29), o.last_hour = within(o.last_hour, o.first_hour, 30);
    o.paint = within(o.paint, 0, 1), o.textures = within(o.textures, 0, 2);
    o.satellite = usual.satellite, o.elevation = usual.elevation; // (each one's own: some ask for a key)
    for (auto& l : o.lines) l.around = within(l.around, 0.0, 20000.0);
    if (!o.gtfs_zip.empty()) o.gtfs_zip = fs::u8path(file_only(o.gtfs_zip));
    for (auto& z : o.gtfs_more) z = fs::u8path(file_only(z));
    std::erase_if(o.gtfs_more, [](const fs::path& z) { return !catalogue_file(path_utf8(z)); });
    for (auto& l : o.lines)
        if (!l.gtfs_zip.empty()) l.gtfs_zip = fs::u8path(file_only(l.gtfs_zip));
}

std::uintmax_t folder_bytes(const fs::path& d) {
    std::uintmax_t n = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(d, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code e;
        if (it->is_regular_file(e)) n += it->file_size(e);
    }
    return n;
}

} // namespace

SharedMap share_map(const fs::path& dir) {
    SharedMap m;
    Recipe r;
    std::error_code ec;
    if (dir.empty() || !fs::exists(dir / "global.cfg", ec)) return m.why = tr_lit("No hay un mapa abierto"), m;
    if (!read_recipe(dir / kRecipe, r) || r.whole.lines.empty())
        return m.why = tr_lit("Este mapa no se puede compartir: no salió de una línea o de un lugar con Feditor, o es de una versión vieja."), m;
    Options o = r.whole;
    for (const auto& l : o.lines) {
        const auto& z = l.gtfs_zip.empty() ? o.gtfs_zip : l.gtfs_zip;
        if (!l.gtfs_shape.empty() && !catalogue_file(file_only(z))) return m.why = tr_lit("Esta línea salió de un archivo de horarios que los demás no pueden bajar: todavía no se puede compartir."), m;
    }
    plain_options(o);
    if (!o.gtfs_zip.empty() && !catalogue_file(path_utf8(o.gtfs_zip))) o.gtfs_zip.clear();
    std::ostringstream t;
    t.imbue(std::locale::classic());
    t.precision(12);
    t << "feditor_recorrido 1\norigen " << r.lat << ' ' << r.lon << '\n';
    put_options(t, o, (std::max)(o.world_ground, 0));
    write_edits(t, o.edits);
    m.recipe = t.str();
    std::set<std::string> refs;
    for (const auto& l : o.lines) {
        if (const auto& n = l.ref.empty() ? l.name : l.ref; !is_place(l) && !n.empty() && refs.insert(n).second) m.line += (m.line.empty() ? "" : ", ") + n;
        if (m.place.empty()) m.place = l.place.empty() && is_place(l) ? l.name : l.place;
        if (m.cc.empty()) m.cc = l.cc;
        m.km = (std::max)(m.km, l.km), m.stops = (std::max)(m.stops, l.stops);
    }
    if (const auto g = map::load_global_map(dir / "global.cfg")) m.tiles = static_cast<int>(g->tiles.size());
    const auto root = dir.parent_path().parent_path();
    m.bytes = folder_bytes(dir);
    if (inside(fs::u8path(r.lib))) m.bytes += folder_bytes(root / "Splines" / fs::u8path(r.lib)) + folder_bytes(root / "Sceneryobjects" / fs::u8path(r.lib));
    return m;
}

bool options_from_shared(const std::string& text, const fs::path& root, Options& out, std::string& err, std::atomic<std::uint64_t>& progress, const std::atomic<bool>& stop) {
    const auto damaged = [&] { return err = tr_lit("El mapa compartido está dañado o es de una versión más nueva de Feditor."), false; };
    Recipe r;
    r.text = text;
    (void)parse_recipe(r); // (false: there are no streets in it)
    if (text.rfind("feditor_recorrido 1", 0) != 0 || r.whole.lines.empty() || r.whole.lines.size() > 200 || !std::isfinite(r.lat) || !std::isfinite(r.lon)) return damaged();
    out = r.whole;
    plain_options(out);
    const auto cache = root / ".feditor" / "gtfs"; // (where the window of the lines keeps them)
    std::string cc;
    for (const auto& l : out.lines)
        if (cc.empty()) cc = l.cc;
    std::map<std::string, fs::path> got;
    const auto fetch = [&](fs::path& z) {
        const auto n = path_utf8(z);
        if (!catalogue_file(n)) return false;
        auto it = got.find(n);
        if (it == got.end()) it = got.emplace(n, feed_by_file(n, cc, r.lat, r.lon, cache, err, progress, stop)).first;
        z = it->second;
        return !z.empty();
    };
    if (!out.gtfs_zip.empty() && !fetch(out.gtfs_zip)) out.gtfs_zip.clear();
    for (auto& l : out.lines) {
        if (!l.gtfs_zip.empty() && !fetch(l.gtfs_zip)) l.gtfs_zip.clear();
        if (l.gtfs_shape.empty()) {
            if (!l.osm_id && !is_place(l)) return damaged();
            continue;
        }
        const auto& z = l.gtfs_zip.empty() ? out.gtfs_zip : l.gtfs_zip;
        if (stop) return err.clear(), false;
        if (z.empty()) return err = err.empty() ? tr_lit("No se pudo bajar el archivo de horarios de esta línea.") : err, false;
        // the agency's file of today may name its trips another way than the one of the day it was shared
        const auto now = search_gtfs(z, l.ref, err);
        if (std::any_of(now.begin(), now.end(), [&](const LineVariant& v) { return v.gtfs_shape == l.gtfs_shape; })) continue;
        const LineVariant* best = nullptr;
        for (const auto& v : now)
            if (v.ref == l.ref && v.from == l.from && v.to == l.to && (!best || std::fabs(v.km - l.km) < std::fabs(best->km - l.km))) best = &v;
        if (!best) return err = tr_lit("La empresa cambió este recorrido y ya no está en su archivo de horarios."), false;
        l.gtfs_shape = best->gtfs_shape, l.stops = best->stops, l.km = best->km;
    }
    for (auto& z : out.gtfs_more) // (only the other lines nearby come from them)
        if (stop || !fetch(z)) z.clear();
    std::erase_if(out.gtfs_more, [](const fs::path& z) { return z.empty(); });
    out.omsi_root = root;
    err.clear();
    return !stop;
}
