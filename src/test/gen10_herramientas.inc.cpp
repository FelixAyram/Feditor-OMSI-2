// The tools of 1.50: a line followed over the lanes of a map that is there (line_follow.hpp), several tiles out of it
// (map_tiles_delete.hpp).
#include "omsi/map_restore_points.hpp"
#include "omsi/map_tiles_delete.hpp"
#include "omsi/map_types.hpp"
#include "omsi/tt_loader.hpp"
#include "omsi/tt_man.hpp"
#include "routegen/line_follow.hpp"

static void checks_follow(const std::function<void(const char*, bool)>& check) {
    // A street going east in pieces of 50 m, both ways; at x = 400 a crossing with one going north.
    std::vector<LaneRun> v;
    const auto lane = [&](std::int32_t id, int path, V2d a, V2d b, bool crossing = false) {
        LaneRun r;
        r.from.p = a, r.to.p = b;
        r.from.d = r.to.d = norm(b - a);
        r.length = len(b - a), r.typ = 0, r.crossing = crossing, r.id = id, r.path = path, r.back = path == 1;
        r.way = {a, b};
        v.push_back(r);
    };
    const auto both = [&](std::int32_t id, V2d a, V2d b) { // (on the left: the way out on its left side)
        const V2d rt = right_of(norm(b - a));
        lane(id, 0, a - rt * 1.5, b - rt * 1.5);
        lane(id, 1, b + rt * 1.5, a + rt * 1.5);
    };
    for (int i = 0; i < 7; ++i) both(100 + i, {i * 50.0, 0}, {(i + 1) * 50.0, 0});
    for (int i = 0; i < 6; ++i) both(200 + i, {400, 50 + i * 50.0}, {400, 50 + (i + 1) * 50.0});
    for (int i = 0; i < 6; ++i) both(300 + i, {450 + i * 50.0, 0}, {450 + (i + 1) * 50.0, 0});
    lane(500, 0, {350, 1.5}, {450, 1.5}, true);    // straight on
    lane(500, 1, {450, -1.5}, {350, -1.5}, true);  // and back
    lane(500, 2, {350, 1.5}, {398.5, 50}, true);   // east to north
    lane(500, 3, {401.5, 50}, {350, -1.5}, true);  // north to west
    lane(500, 4, {401.5, 50}, {450, 1.5}, true);   // north to east
    v[v.size() - 3].from.d = {1, 0}, v[v.size() - 3].to.d = {0, 1};
    v[v.size() - 2].from.d = {0, -1}, v[v.size() - 2].to.d = {-1, 0};
    v[v.size() - 1].from.d = {0, -1}, v[v.size() - 1].to.d = {1, 0};

    const auto ids = [&](const Followed& f) {
        std::string s;
        for (const auto r : f.runs) s += std::to_string(v[r].id) + (v[r].path ? "/" + std::to_string(v[r].path) : std::string()) + " ";
        return s;
    };
    // drawn some metres off, as GTFS files are
    const auto there = follow_way(v, {{5, 4}, {395, 3}, {404, 345}}, true);
    if (std::getenv("GEN_SHOW"))
        for (const auto& f : there) std::printf("%.0f-%.0f: %s\n", f.from, f.to, ids(f).c_str());
    check("line: round the corner by its own turn", there.size() == 1 && ids(there[0]) == "100 101 102 103 104 105 106 500/2 200 201 202 203 204 205 ");
    const auto back = follow_way(v, {{403, 340}, {401, 2}, {8, -3}}, true);
    check("line: and back on the other side", back.size() == 1 && ids(back[0]) == "205/1 204/1 203/1 202/1 201/1 200/1 500/3 106/1 105/1 104/1 103/1 102/1 101/1 100/1 ");
    bool joined = !there.empty();
    for (std::size_t i = 1; joined && i < there[0].runs.size(); ++i) joined = len(v[there[0].runs[i - 1]].to.p - v[there[0].runs[i]].from.p) < 0.8;
    check("line: each lane begins where the one before ends", joined);
    const auto off = follow_way(v, {{5, 0}, {395, 0}, {400, -900}, {1400, -900}}, true);
    check("line: where the map has no street it ends", off.size() == 1 && off[0].to < 480);
    check("line: nothing of one that runs elsewhere", follow_way(v, {{5, 900}, {900, 900}}, true).empty());

    { // a block whose near side is missing: round by the far one
        const auto keep = v;
        v.clear();
        for (int i = 0; i < 4; ++i) lane(1 + i, 0, {i * 50.0, 0}, {(i + 1) * 50.0, 0});
        lane(10, 0, {200, 0}, {200, 150}), lane(11, 0, {200, 150}, {400, 150}), lane(12, 0, {400, 150}, {400, 0});
        for (const std::size_t k : {4u, 5u, 6u}) { // (joined as by crossings: the way out is the next one's way in)
            v[k].from.d = k == 4 ? V2d{1, 0} : v[k - 1].to.d;
            v[k].to.d = k == 6 ? V2d{1, 0} : norm(v[k].to.p - v[k].from.p);
        }
        for (int i = 0; i < 4; ++i) lane(20 + i, 0, {400 + i * 50.0, 0}, {450 + i * 50.0, 0});
        const auto round = follow_way(v, {{0, 1}, {600, 1}}, true);
        check("line: round the block where a street is missing", round.size() == 1 && ids(round[0]) == "1 2 3 4 10 11 12 20 21 22 23 ");
        v.erase(v.begin() + 5); // and with no way round at all
        const auto two = follow_way(v, {{0, 1}, {600, 1}}, true);
        check("line: two stretches where there is no way round", two.size() == 2 && ids(two[0]) == "1 2 3 4 " && ids(two[1]) == "20 21 22 23 ");
        v = keep;
    }
    const std::vector<V2d> poles = {{120, 4}, {122, -4}, {396, 220}, {404, 222}, {300, 40}};
    if (there.size() == 1 && back.size() == 1) {
        const auto a = stops_on(v, there[0], {{{121, 2}, 116}, {{300, 3}, 295}, {{399, 218}, 610}}, poles, true);
        check("line: its stops at the poles of its own side", a.size() == 2 && a[0].pole == 0 && a[1].pole == 2 && a[0].stop == 0 && a[1].stop == 2);
        check("line: and where on the lane they are", a.size() == 2 && std::fabs(a[0].in - 20) < 0.1 && v[there[0].runs[a[0].run]].id == 102 && a[1].at > a[0].at);
        const auto b = stops_on(v, back[0], {{{399, 218}, 120}, {{121, 2}, 620}}, poles, true);
        check("line: the way back at the ones across the street", b.size() == 2 && b[0].pole == 3 && b[1].pole == 1);
    } else check("line: its stops at the poles of its own side", false);
}

static void checks_tiles_gone(const std::function<void(const char*, bool)>& check) {
    namespace fs = std::filesystem;
    using namespace omsi;
    const fs::path root = fs::temp_directory_path() / "feditor_prueba_borrar", dir = root / "maps" / "prueba";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(dir / "TTData", ec);
    const auto put = [&](const fs::path& f, const std::string& s) { std::ofstream(dir / f, std::ios::binary) << s; };
    const auto get = [&](const fs::path& f) {
        std::ifstream in(dir / f, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    std::string cfg = "[name]\r\nprueba\r\n\r\n[version]\r\n14\r\n\r\n[mapcam]\r\n1\r\n0\r\n0\r\n0\r\n0\r\n0\r\n0\r\n50\r\n\r\n[entrypoints]\r\n2\r\n";
    for (const int t : {1, 3}) cfg += "0\r\n" + std::to_string(900 + t) + "\r\n0\r\n10\r\n0\r\n10\r\n0\r\n0\r\n0\r\n1\r\n" + std::to_string(t) + "\r\nEntrada " + std::to_string(t) + "\r\n";
    cfg += "\r\n";
    for (int i = 0; i < 5; ++i) {
        const auto f = "tile_" + std::to_string(i) + "_0.map";
        cfg += "[map]\r\n" + std::to_string(i) + "\r\n0\r\n" + f + "\r\n\r\n";
        for (const char* x : {"", ".terrain", ".LM.bmp", ".water"}) put(f + x, "x");
    }
    put("global.cfg", cfg);
    const auto track = [&](const std::string& n, int a, int b) {
        tt::Track t;
        t.path = dir / "TTData" / (n + ".ttr");
        for (const int k : {a, b}) {
            tt::TrackEntry e;
            e.id = 10 + k, e.tile_index = k, e.length = 50;
            t.entries.push_back(e);
        }
        tt::Trip p;
        p.path = dir / "TTData" / (n + ".ttp"), p.track_name = n, p.line = "1", p.terminus = "Fin";
        tt::TripStation s;
        s.object_id = 900 + b, s.track_entry_index = 2, s.name = "Parada", s.tile_index = b;
        p.stations.push_back(s);
        p.profiles.push_back({"standard", 5});
        return tt::save_track_ttr(t) && tt::save_trip_ttp(p);
    };
    bool made = track("corta", 3, 4) && track("larga", 0, 2);
    tt::Line l;
    l.path = dir / "TTData" / "1.ttl";
    for (const char* n : {"corta", "larga"}) {
        tt::Tour t;
        t.number = n, t.depot_name = "Busses";
        t.trips.push_back({n, 0, 480}), t.trips.push_back({"corta", 0, 500});
        l.tours.push_back(t);
    }
    l.tours[1].trips.pop_back();
    made = made && tt::save_line_ttl(l);
    std::vector<tt::BusstopListEntry> stops(2);
    stops[0].name = "Dos", stops[0].tile_index = 2, stops[0].object_id = 902;
    stops[1].name = "Cuatro", stops[1].tile_index = 4, stops[1].object_id = 904;
    made = made && tt::save_busstops_cfg(dir / "TTData" / "Busstops.cfg", stops);
    check("tiles out: the map to try it on is made", made && map::load_global_map(dir / "global.cfg"));

    const auto before = get("global.cfg");
    const auto say = map::look_at_tiles_gone(dir, {{1, 0}, {2, 0}});
    check("tiles out: what goes with them is told first", say.error.empty() && say.tiles == 2 && say.trips == 1 && say.stops == 1 && say.entries == 1);
    check("tiles out: and nothing is written by asking", get("global.cfg") == before && fs::exists(dir / "tile_1_0.map"));
    check("tiles out: not all of them", !map::delete_map_tiles(dir, {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}}).error.empty() && get("global.cfg") == before);
    check("tiles out: none that is not there", !map::delete_map_tiles(dir, {{9, 9}}).error.empty() && get("global.cfg") == before);

    const auto done = map::delete_map_tiles(dir, {{1, 0}, {2, 0}});
    const auto g = map::load_global_map(dir / "global.cfg");
    check("tiles out: two at once", done.error.empty() && g && g->tiles.size() == 3 && g->tiles[1].grid_x == 3);
    const auto after = get("global.cfg");
    std::size_t tags = 0;
    for (std::size_t at = 0; (at = after.find("[map]", at)) != std::string::npos; ++at) ++tags;
    check("tiles out: no empty [map] stays in global.cfg", tags == 3); // (up to 1.49 one did for each: OMSI read the next lines as a tile)
    bool files = true;
    for (const char* x : {"", ".terrain", ".LM.bmp", ".water"})
        files = files && !fs::exists(dir / (std::string("tile_1_0.map") + x)) && !fs::exists(dir / (std::string("tile_2_0.map") + x)) && fs::exists(dir / (std::string("tile_3_0.map") + x));
    check("tiles out: all their files go, and nobody else's", files);
    check("tiles out: the entry points that stay name their tile", g && g->entrypoints.size() == 1 && after.find("[entrypoints]\r\n1\r\n") != std::string::npos && after.find("\r\n1\r\n1\r\nEntrada 3") != std::string::npos);
    check("tiles out: the editor's view is on one that is there", after.find("[mapcam]\r\n0\r\n0\r\n") != std::string::npos);
    tt::Track t;
    tt::Trip p;
    check("tiles out: a trip elsewhere finds its tiles by their new numbers",
          tt::load_track_ttr(dir / "TTData" / "corta.ttr", t) && t.entries.size() == 2 && t.entries[0].tile_index == 1 && t.entries[1].tile_index == 2 && tt::load_trip_ttp(dir / "TTData" / "corta.ttp", p) &&
              p.stations.size() == 1 && p.stations[0].tile_index == 2);
    tt::Line left;
    check("tiles out: the trip over them is out of the timetable, with its tour",
          !fs::exists(dir / "TTData" / "larga.ttp") && !fs::exists(dir / "TTData" / "larga.ttr") && tt::load_line_ttl(dir / "TTData" / "1.ttl", left) && left.tours.size() == 1 && left.tours[0].trips.size() == 2);
    std::vector<tt::BusstopListEntry> list;
    check("tiles out: and the list of stops too", tt::load_busstops_cfg(dir / "TTData" / "Busstops.cfg", list) && list.size() == 1 && list[0].object_id == 904 && list[0].tile_index == 2);

    std::string point;
    for (const auto& q : map::restore_list_points(dir))
        if (q.key && q.id != map::kBaselinePointId) {
            point = q.id;
            break;
        }
    check("tiles out: with its restore point all is back", map::restore_apply_point(dir, point) && get("global.cfg") == before && fs::exists(dir / "tile_1_0.map.water") && fs::exists(dir / "TTData" / "larga.ttp"));
    fs::remove_all(root, ec);
}

// A line another hand wrote in the live map, put in with what is being edited (the editor after "Sumar al mapa abierto").
static void checks_join(const std::function<void(const char*, bool)>& check) {
    namespace fs = std::filesystem;
    using namespace omsi;
    const fs::path root = fs::temp_directory_path() / "feditor_prueba_sumar", live = root / "vivo" / "TTData", edit = root / "copia" / "TTData";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(live, ec), fs::create_directories(edit, ec);
    const auto write = [](const fs::path& dir, const std::string& n, int tile, std::int32_t stop) {
        tt::Track t;
        t.path = dir / (n + ".ttr");
        tt::TrackEntry e;
        e.id = 5, e.tile_index = tile, e.length = 30;
        t.entries.push_back(e);
        tt::Trip p;
        p.path = dir / (n + ".ttp"), p.track_name = n, p.line = n, p.terminus = "Fin";
        tt::TripStation s;
        s.object_id = stop, s.track_entry_index = 1, s.name = "Parada", s.tile_index = tile;
        p.stations.push_back(s), p.profiles.push_back({"standard", 5});
        tt::Line l;
        l.path = dir / (n + ".ttl");
        tt::Tour r;
        r.number = "1", r.depot_name = "Busses", r.trips.push_back({n, 0, 480});
        l.tours.push_back(r);
        return tt::save_track_ttr(t) && tt::save_trip_ttp(p) && tt::save_line_ttl(l);
    };
    std::vector<tt::BusstopListEntry> one(1), two(2);
    one[0].name = two[0].name = "Vieja", one[0].object_id = two[0].object_id = 70;
    two[1].name = "Nueva", two[1].object_id = 71, two[1].tile_index = 3;
    bool made = write(edit, "1", 0, 70) && tt::save_busstops_cfg(edit / "Busstops.cfg", one) && write(live, "2", 3, 71) && tt::save_busstops_cfg(live / "Busstops.cfg", two);
    tt::TimeTableMan m;
    made = made && m.load(root / "copia") && m.data.lines.size() == 1;
    check("line joined: the two timetables are made", made);
    if (!made) return;
    m.data.lines[0].tours[0].number = "99"; // (changed here and not saved yet)
    m.dirty = true;
    const int n = m.join_files(live, {"2.ttr", "2.ttp", "2.ttl", "Busstops.cfg"}, [](std::int32_t i) { return i == 3 ? 1 : i; });
    check("line joined: with what was being edited", n == 1 && m.data.lines.size() == 2 && m.data.lines[0].tours[0].number == "99" && m.dirty);
    check("line joined: its trip finds its track, and its tile by the number it has here", m.data.trips.size() == 2 && m.data.trips[1].track_index == 1 && m.data.tracks[1].entries[0].tile_index == 1 && m.data.trips[1].stations[0].tile_index == 1);
    check("line joined: only the stops that were missing", m.data.busstops.size() == 2 && m.data.busstops[1].object_id == 71 && m.data.busstops[1].tile_index == 1);
    check("line joined: and saving keeps it", m.save() && fs::exists(edit / "2.ttl") && fs::exists(edit / "2.ttr") && fs::exists(edit / "1.ttl"));
    fs::remove_all(root, ec);
}

static void checks_herramientas(const std::function<void(const char*, bool)>& check) {
    checks_follow(check);
    check("line: a short street between two crossings is laid, a scrap of one is not", worth_laying(1.2, true, true) && !worth_laying(1.2, true, false) && !worth_laying(1.2, false, true) && worth_laying(3, false, false));
    checks_tiles_gone(check);
    checks_join(check);
}
