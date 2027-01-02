// Route map generator from the console (not shipped): search, generate, report.
//   route_map_gen_test search "<city>" "<line>"
//   route_map_gen_test gtfs <zip> "<line>"
//   route_map_gen_test gen <omsi root> <map folder> <max tiles> <nearby 0/1> <relation id>...
//     (GEN_EDITS=<file>: the changes of a preview, "ed ..." lines)
//   route_map_gen_test preview <radius> <only route 0/1> <relation id>...   (what the preview window shows; generates nothing)
//     (GEN_GTFS=<zip>: "<line>#<n>" instead of ids, as in "gen"; PREVIEW_CACHE=<folder>)
//   route_map_gen_test trip <zip> "<line>#<n>" <out.txt> [<country code>]   (the way and the stops it is given: "lat lon", then "stop lat lon seconds name")
//   route_map_gen_test hof <omsi root> <map folder> <out.hof> [<base.hof>]   (the depot file suggested for a map)
//   route_map_gen_test buses <omsi root>   (which vehicles are buses to drive)
//   route_map_gen_test world <line> [<country code>]   (every line of the world with that number)
//     (SEARCH_ALL=<folder>: answers kept there; WORLD_PICK=<n>: and looks for the n-th in its city's files)
//   route_map_gen_test extend <omsi root> <map folder> <gx> <gy> [<gx> <gy>...]   (add tiles to a map made by "gen")
//   route_map_gen_test selftest   (what needs neither the game nor the net; 0: all well)
#include "omsi/map_update.hpp"
#include "omsi/object_lists.hpp"
#include "omsi/route_edits.hpp"
#include "omsi/gen_time.hpp"
#include "omsi/time_left.hpp"
#include "omsi/route_map_gen.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

#include "../../third_party/miniz/miniz.h"
#include "omsi/tt_hof.hpp"
#include "routegen/gtfs_times.hpp"
#include "routegen/lane_check.hpp"
#include "routegen/local_region.hpp"
#include "routegen/line_index.hpp"
#include "routegen/art.hpp"
#include "routegen/hong_kong.hpp"
#include "routegen/metro_art.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/spline_types.hpp"
#include "routegen/bend_width.hpp"
#include "routegen/decor_shapes.hpp"
#include "routegen/spline_pack.hpp"
#include "routegen/street_look.hpp"
#include <chrono>
#include <thread>
#include "routegen/extend.hpp"
#include "routegen/resume.hpp"
#include "routegen/city_models.hpp"
#include "routegen/old_lines.hpp"
#include "routegen/own_line.hpp"
#include "routegen/zone.hpp"
#include "routegen/ground_press.hpp"
#include "routegen/hung_rim.hpp"
#include "routegen/isles.hpp"
#include "routegen/rail_level.hpp"
#include "routegen/places.hpp"
#include "routegen/yard_stops.hpp"
#include "routegen/route_map_gen_wires.hpp"
#include "routegen/route_preview.hpp"
#include "routegen/stop_bays.hpp"
#include "routegen/bus_bays.hpp"

using namespace omsi::routegen;

static int wait_and_report(Job& j) {
    std::string last;
    const char* stop = std::getenv("GEN_CANCEL"); // cancelled that many seconds after it says the servers asked for time
    double left = stop ? std::atof(stop) : 0;
    while (j.running()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        if (stop && !servers_rest().empty() && (left -= 0.2) <= 0) std::puts("cancel"), j.cancel(), stop = nullptr;
        const auto s = j.snapshot();
        if (s.stage != last) std::printf("%s\n", (last = s.stage).c_str());
        std::fflush(stdout);
    }
    const auto s = j.snapshot();
    std::printf("done %d failed %d cancelled %d %s | tiles %d/%d streets %d crossings %d houses %d trees %d stops %d lines %d km %.1f\n", s.done, s.failed, s.cancelled,
                s.error.c_str(), s.tiles_done, s.tiles_total, s.streets, s.crossings, s.houses, s.trees, s.stops, s.lines, s.route_km);
    for (const auto& n : s.notes) std::printf("note: %s\n", n.c_str());
    return s.done ? 0 : 2;
}

static std::vector<LineVariant> chosen_lines(int argc, char** argv, int from, const std::filesystem::path& gtfs) {
    std::vector<LineVariant> v;
    for (int i = from; i < argc; ++i) {
        std::string err;
        if (argv[i][0] == '@') { // "@<lat>,<lon>,<metres>": a place, no line
            LineVariant p;
            if (std::sscanf(argv[i] + 1, "%lf,%lf,%lf", &p.lat, &p.lon, &p.around) == 3) p.name = "Lugar", v.push_back(p);
            continue;
        }
        if (std::strncmp(argv[i], "rail:", 5) == 0) { // "rail:<relation>|<from>|<to>": a train's line
            const std::string a = argv[i] + 5;
            const auto p = a.find('|'), q = p == std::string::npos ? p : a.find('|', p + 1);
            for (auto& l : rail_line(a.substr(0, p), p == std::string::npos ? "" : a.substr(p + 1, q - p - 1), q == std::string::npos ? "" : a.substr(q + 1), err)) {
                std::printf("%s: relation %lld%s, %.1f km\n", l.name.c_str(), static_cast<long long>(l.osm_id), l.turned ? " turned" : "", l.km);
                v.push_back(l);
            }
            if (!err.empty()) std::printf("%s\n", err.c_str());
            continue;
        }
        if (!gtfs.empty()) { // "<line>#<n>": the n-th way of it (see "gtfs")
            const std::string a = argv[i];
            const auto p = a.find('#');
            const auto all = search_gtfs(gtfs, a.substr(0, p), err);
            if (p == std::string::npos) continue;
            if (const auto k = static_cast<std::size_t>(std::atoi(a.substr(p + 1).c_str())); k < all.size()) v.push_back(all[k]);
            continue;
        }
        for (auto& l : search_lines(argv[i], "", err)) v.push_back(l);
        if (!err.empty()) std::printf("%s\n", err.c_str());
    }
    return v;
}

// As the window searches: every agency's file of the city (kept in the folder SEARCH_ALL) and OpenStreetMap.
static std::vector<LineVariant> everywhere(const char* city, const char* line, std::string& err) {
    const std::filesystem::path dir = std::getenv("SEARCH_ALL");
    keep_answers_in(dir / "busquedas");
    const auto c = find_cities(city, err);
    if (c.empty()) return {};
    const auto s = std::make_shared<Sweep>();
    search_everywhere(c[0], line, dir, s);
    std::printf("%s: %d of %d sources\n", c[0].name.c_str(), s->done, s->total);
    err = s->error;
    return s->lines;
}

static int world_test(const std::string& line, const std::string& cc) {
    using clk = std::chrono::steady_clock;
    const auto t0 = clk::now();
    const auto secs = [&] { return std::chrono::duration<double>(clk::now() - t0).count(); };
    const char* dir = std::getenv("SEARCH_ALL");
    if (dir) keep_answers_in(std::filesystem::path(dir) / "busquedas");
    const auto s = std::make_shared<Sweep>();
    std::atomic<bool> over{false};
    std::thread t([&] {
        search_world(line, cc, s);
        over = true;
    });
    for (int seen = 0; !over;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::lock_guard<std::mutex> lk(s->mu);
        if (s->version != seen) seen = s->version, std::printf("%6.1f s  %zu lines, %d of %d requests\n", secs(), s->lines.size(), s->done, s->total);
    }
    t.join();
    std::map<std::string, int> per;
    int k = 0;
    for (const auto& l : s->lines) {
        ++per[l.cc];
        std::printf("#%d %lld | %s | %s | %s | %s -> %s | %s | %s\n", k++, static_cast<long long>(l.osm_id), l.cc.c_str(), l.place.c_str(), l.ref.c_str(), l.from.c_str(), l.to.c_str(), l.name.c_str(), l.op.c_str());
    }
    for (const auto& [c, n] : per) std::printf("%s %s: %d\n", c.c_str(), country_name(c).c_str(), n);
    std::printf("%zu lines in %.1f s %s\n", s->lines.size(), secs(), s->error.c_str());
    const char* pick = std::getenv("WORLD_PICK");
    if (!pick || !dir || static_cast<std::size_t>(std::atoi(pick)) >= s->lines.size()) return s->lines.empty();
    const auto w = std::make_shared<Sweep>();
    const auto v = find_official({s->lines[static_cast<std::size_t>(std::atoi(pick))]}, dir, w);
    std::printf("official (%d of %d files, %.1f s):\n", w->done, w->total, secs());
    for (const auto& l : v) std::printf("  %s | %s | %s -> %s | %s | %s\n", l.ref.c_str(), l.name.c_str(), l.from.c_str(), l.to.c_str(), l.op.c_str(), l.gtfs_zip.filename().string().c_str());
    return 0;
}

// own <out.zip> <cc> <lat,lon> <lat,lon> ...: a line through those points, kept, read back and as the generator reads it.
static int own_test(int argc, char** argv) {
    OwnLine l;
    l.id = new_own_id(), l.ref = "T1", l.name = "Prueba, \"propia\"", l.cc = argv[3];
    for (int i = 4; i < argc; ++i) {
        double la = 0, lo = 0;
        char name[80] = "";
        if (std::sscanf(argv[i], "%lf,%lf,%79[^\n]", &la, &lo, name) < 2) continue;
        l.way[0].points.emplace_back(la, lo);
        if (name[0]) l.way[0].stops.push_back({la, lo, name, true}); // (a stop there)
    }
    const bool stops_given = l.way[0].stops.size() > 1;
    if (const char* v = std::getenv("OWN_SPEED")) l.speed = std::atoi(v);
    if (const char* v = std::getenv("OWN_REF")) l.ref = v;
    if (l.way[0].points.size() < 2) return std::puts("two points at least"), 1;
    if (const char* dir = std::getenv("SEARCH_ALL")) keep_answers_in(std::filesystem::path(dir) / "busquedas");
    OwnLineJob j;
    j.open(l.way[0].points[0].first, l.way[0].points[0].second);
    const auto wait = [&] {
        (void)j.set(l);
        for (int i = 0; i < 1800 && !j.settled() && j.error().empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return j.settled();
    };
    if (!wait()) return std::printf("not worked out: %s\n", j.error().c_str()), 2;
    if (!stops_given) l.way[0].stops = stops_every(j.drawn()->way[0], *j.map(), j.drawn()->left, says_y(l.cc), 300);
    if (!wait()) return std::puts("not worked out with its stops"), 2;
    const auto d = j.drawn();
    std::string err;
    if (!write_own(argv[2], l, *d, err)) return std::puts(err.c_str()), 3;
    OwnLine back;
    if (!read_own(argv[2], back, err)) return std::puts(err.c_str()), 3;
    int bad = back.way[0].points.size() != l.way[0].points.size() || back.way[0].stops.size() != l.way[0].stops.size() || back.id != l.id || back.name != l.name;
    Options o;
    const auto v = own_variants(argv[2], l, *d);
    bad += v.size() != 2;
    for (std::size_t k = 0; k < v.size(); ++k) {
        const auto& w = d->way[k];
        GtfsTrip t;
        if (!line_trip(o, v[k], t, err)) return std::puts(err.c_str()), 4;
        const auto hours = gtfs_times(argv[2], {v[k].gtfs_shape});
        const std::size_t n = hours.count(v[k].gtfs_shape) ? hours.at(v[k].gtfs_shape).v.size() : 0;
        std::printf("%s: %.2f km, %d legs without a street, %zu stops, %zu departures | %s -> %s | drawn %d, %zu points\n", k ? "back" : "there", v[k].km, w.broken, t.stops.size(), n,
                    v[k].from.c_str(), v[k].to.c_str(), t.drawn, t.shape.size());
        bad += w.broken + !t.drawn + (t.stops.size() < 2) + (n < 10) + (static_cast<int>(t.stops.size()) != v[k].stops);
        for (const auto& s : t.stops) std::printf("   %5d s  %s\n", s.at, s.name.c_str());
    }
    std::puts(bad ? "MAL" : "BIEN");
    return bad ? 5 : 0;
}

static int preview_test(int argc, char** argv) {
    using clk = std::chrono::steady_clock;
    const auto t0 = clk::now();
    const auto secs = [&] { return std::chrono::duration<double>(clk::now() - t0).count(); };
    Options o;
    const char* cache = std::getenv("PREVIEW_CACHE");
    o.cache_dir = cache ? std::filesystem::path(cache) : std::filesystem::temp_directory_path() / "feditor_preview";
    o.only_route = std::atoi(argv[3]) != 0;
    if (const char* v = std::getenv("PREVIEW_TILES")) o.max_tiles = std::atoi(v);
    if (const char* v = std::getenv("GEN_GTFS")) o.gtfs_zip = v;
    o.lines = chosen_lines(argc, argv, 4, o.gtfs_zip);
    if (o.lines.empty()) return 1;
    if (is_place(o.lines[0])) o.only_route = false, o.corridor_m = static_cast<float>(o.lines[0].around);
    auto& j = preview_job();
    const int radius = std::atoi(argv[2]);
    j.open(o, radius, {});
    std::string last;
    std::shared_ptr<const Preview> had;
    const auto wait = [&](std::uint64_t no) {
        for (;;) {
            const auto p = j.get();
            if (const auto s = j.stage(); s != last && !s.empty()) std::printf("%6.1f s  %s\n", secs(), (last = s).c_str());
            if (p && p != had) std::printf("%6.1f s  shown: %zu streets, %zu of %zu tiles loaded\n", secs(), p->streets.size(), p->loaded.size(), p->tiles.size());
            had = p;
            std::fflush(stdout);
            if (!j.busy() && (!p || p->edits_no >= no)) return p;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    };
    const auto on_segs = [](const Preview& p) {
        std::map<EditSeg, int> m;
        for (const auto& st : p.streets)
            for (std::size_t i = 0; i < st.on.size(); ++i)
                if (st.on[i]) m[edit_seg(st.nodes[i], st.nodes[i + 1])] = st.on[i];
        return m;
    };
    const auto tell = [&](const Preview& p) {
        int cycle = 0, paths = 0, line = 0;
        for (const auto& st : p.streets) cycle += st.cycle > 0, paths += st.path;
        const auto m = on_segs(p);
        for (const auto& [k, v] : m) line += v == 2;
        std::printf("streets %zu | generated segments %zu (%d of the lines) %.1f km | crossings %d | tiles %zu (route %zu, loaded %zu) | bike lanes %d, bike paths %d | left-hand %d\n",
                    p.streets.size(), m.size(), line, p.street_km, p.crossings, p.tiles.size(), p.route_tiles.size(), p.loaded.size(), cycle, paths, p.left_hand);
    };
    auto p = wait(0);
    if (const auto e = j.error(); !e.empty()) std::printf("error: %s\n", e.c_str());
    if (!p) return 2;
    std::printf("ready after %.1f s\n", secs());
    for (const auto& l : p->lines) std::printf("line %s | %s | %.1f km | %zu points | %zu stops | %s\n", l.v.ref.c_str(), l.v.name.c_str(), l.km, l.pts.size(), l.stops.size(), l.error.c_str());
    tell(*p);
    std::printf("other lines (%zu):", p->nearby.size());
    for (const auto& n : p->nearby) std::printf(" %s (%.0f m)", n.ref.c_str(), n.metres);
    std::printf("\n");

    if (const char* v = std::getenv("PREVIEW_DEPOT")) { // a depot some way from the line's start, by a place drawn: the edits for "make" with GEN_EDITS
        const V2d at = p->lines[0].pts.front();
        std::vector<std::int64_t> d;
        for (const double far_ : {500.0, 900.0}) {
            double best = 1e18;
            std::pair<std::int64_t, std::int64_t> n{};
            for (const auto& st : p->streets)
                for (std::size_t i = 0; i + 1 < st.nodes.size() && !st.path && !st.tunnel && !st.bridge && st.highway == "residential"; ++i)
                    if (const double l = len(st.pts[i + 1] - st.pts[i]), e = std::fabs(len(st.pts[i] - at) - far_); st.on[i] != 2 && l > 40 && e < best &&
                        !depot_ways(*p, {st.nodes[i], st.nodes[i + 1]}).empty())
                        best = e, n = {st.nodes[i], st.nodes[i + 1]};
            if (d.empty()) d = {n.first, n.second};
            else d.push_back(n.first);
        }
        RouteEdits o;
        o.depot = d;
        const auto w = depot_ways(*p, d);
        for (const auto& s : w) o.add.insert(s);
        std::ofstream g(v);
        write_edits(g, o);
        std::printf("depot: %zu nodes, %zu segments of its ways\n", d.size(), w.size());
        return w.empty();
    }

    if (const char* v = std::getenv("PREVIEW_DEPOTS")) { // the city's own, as the window does it: the edits for "make" with GEN_EDITS
        double a = 0, b = 0, c = 0, d = 0;
        p->fr.to_latlon({p->lo.x - 6000, p->lo.y - 6000}, a, b), p->fr.to_latlon({p->hi.x + 6000, p->hi.y + 6000}, c, d);
        std::string err;
        const auto all = find_bus_depots(a, b, c, d, err);
        for (const auto& q : all) std::printf("depot: %s %.5f %.5f\n", q.name.c_str(), q.lat, q.lon);
        const char* want = std::getenv("PREVIEW_DEPOT_NAME");
        for (const auto& q : all) {
            if (want && q.name.find(want) == std::string::npos) continue;
            j.look_at(q.lat, q.lon);
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            while (j.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            p = j.get();
            const V2d at = p->fr.to_plane(q.lat, q.lon);
            double best = 1e18;
            RouteEdits o;
            for (const auto& st : p->streets)
                for (std::size_t i = 0; i + 1 < st.nodes.size() && !st.path && !st.tunnel; ++i)
                    if (const double l = len((st.pts[i] + st.pts[i + 1]) * 0.5 - at) + (st.highway == "service" ? 0 : 60); l < best)
                        if (const auto w = depot_ways(*p, {st.nodes[i], st.nodes[i + 1]}); !w.empty()) {
                            best = l, o = {}, o.depot = {st.nodes[i], st.nodes[i + 1]};
                            for (const auto& s : w) {
                                o.add.insert(s);
                            }
                            for (const auto& z : p->streets)
                                for (std::size_t k = 0; k + 1 < z.nodes.size(); ++k)
                                    if (o.add.count(edit_seg(z.nodes[k], z.nodes[k + 1]))) {
                                        std::int32_t x = 0, y = 0;
                                        p->fr.tile_of(z.pts[k], x, y);
                                        if (!p->route_tiles.count({x, y})) o.add_tiles.insert({x, y});
                                    }
                        }
            std::ofstream g(v);
            write_edits(g, o);
            std::printf("chosen %s: %.0f m away, %zu segments, %zu tiles more\n", q.name.c_str(), best, o.add.size(), o.add_tiles.size());
            return o.add.empty();
        }
        return std::printf("no depot %s\n", err.c_str()), 1;
    }

    // a street more, another with other lanes
    RouteEdits e;
    for (const char* kind : {"motorway", "busway", "primary", "residential"}) {
        for (std::size_t i = 0; i < p->streets.size() && e.add.empty(); ++i) {
            const auto& st = p->streets[i];
            if (st.highway != kind || st.tunnel) continue;
            const auto v = whole_street(*p, i);
            const auto edge = to_tile_edge(*p, i, 0);
            const auto have = on_segs(*p);
            int fresh = 0;
            for (const auto& s : v) fresh += !have.count(s);
            if (!fresh) continue;
            e.add.insert(v.begin(), v.end());
            std::printf("add: %s \"%s\" (way %lld): %zu segments, %d of them new; to its tile's edge %zu\n", kind, st.name.c_str(), static_cast<long long>(st.way), v.size(), fresh, edge.size());
        }
        if (!e.add.empty()) break;
    }
    std::int64_t way = 0;
    for (const auto& st : p->streets)
        if (st.on[0] == 2 && st.cls.rank < 3 && !st.path) {
            way = st.way;
            e.lanes[way] = {3, 2, 3};
            std::printf("lanes: \"%s\" (way %lld) %d + %d -> 3 + 2, bike lanes on both sides\n", st.name.c_str(), static_cast<long long>(way), st.cls.fwd, st.cls.back);
            break;
        }
    for (int k = 0; k < 4; ++k) std::printf("all of kind %d: %zu segments\n", k, all_of_kind(*p, k).size());
    if (!p->route_tiles.empty()) std::printf("streets of the first tile: %zu segments\n", streets_of_tile(*p, *p->route_tiles.begin()).size());
    if (const char* v = std::getenv("PREVIEW_OUT")) { // Metrobus, motorways and bike paths too, for "gen" with GEN_EDITS
        for (int k = 0; k < 3; ++k)
            for (const auto& s : all_of_kind(*p, k)) e.add.insert(s);
        std::ofstream g(v);
        write_edits(g, e);
        std::printf("%zu segments added, written\n", e.add.size());
    }
    std::stringstream f;
    write_edits(f, e);
    RouteEdits back;
    read_edits(f, back);
    std::printf("edits written and read again: %s\n", back == e ? "the same" : "NOT THE SAME");
    const auto t1 = clk::now();
    const auto q = wait(j.set_edits(e));
    if (!q) return 2;
    std::printf("with the edits after %.0f ms\n", std::chrono::duration<double, std::milli>(clk::now() - t1).count());
    tell(*q);
    const auto a = on_segs(*p), b = on_segs(*q);
    int more = 0, less = 0;
    for (const auto& [k, v] : b) more += !a.count(k);
    for (const auto& [k, v] : a) less += !b.count(k);
    std::printf("segments: %d more, %d less\n", more, less);
    for (const auto& st : q->streets)
        if (st.way == way) {
            std::printf("way %lld: %d + %d lanes, bike %d, %.1f m of road\n", static_cast<long long>(way), st.cls.fwd, st.cls.back, st.cycle, 2 * st.cls.road_half());
            break;
        }
    return back == e ? 0 : 3;
}

static void write_gtfs(const std::filesystem::path& f, const std::vector<std::pair<std::string, std::string>>& tables) {
    mz_zip_archive z{};
    if (!mz_zip_writer_init_file(&z, f.string().c_str(), 0)) return;
    for (const auto& [name, t] : tables) mz_zip_writer_add_mem(&z, name.c_str(), t.data(), t.size(), MZ_BEST_SPEED);
    mz_zip_writer_finalize_archive(&z);
    mz_zip_writer_end(&z);
}

#include "gen10.inc.cpp"

static int self_test(const char* only = "") {
    int bad = 0;
    std::setvbuf(stdout, nullptr, _IONBF, 0); // (into a file too, what it was at when it stopped is there)
    // One that hangs (the street lamps' did under Wine, taking its folder away) ends the run as failed, with the last check it got to.
    static std::atomic<int> seen{0};
    static std::atomic<const char*> last{"none"};
    const auto check = [&](const char* what, bool ok) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad += !ok, last = what, ++seen; };
    const char* given = std::getenv("FEDITOR_TEST_LIMIT"); // seconds from one check to the next; 0: as long as it takes
    if (const int limit = given ? std::atoi(given) : 240; limit > 0)
        std::thread([limit] {
            for (int was = -1, s = 0;; ++s) {
                if (const int now = seen; now != was) was = now, s = 0;
                if (s >= limit) {
                    std::printf("FAIL nothing more for %d s, after: %s\n", limit, last.load());
                    std::_Exit(3);
                }
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }).detach();
    // one part on its own ("selftest carriles"): several can run side by side
    static const std::pair<const char*, void (*)(const std::function<void(const char*, bool)>&)> kParts[] = {
        {"torres", checks_torres}, {"volumenes", checks_volumenes}, {"paises", checks_paises}, {"carteles", checks_carteles},
        {"arboles", checks_arboles}, {"azoteas", checks_azoteas}, {"paradas_mapa", checks_paradas_mapa}, {"pared", checks_pared},
        {"estacion", checks_estacion}, {"pasos", checks_pasos}, {"semaforos", checks_semaforos}, {"paradas", checks_paradas},
        {"faroles", checks_faroles}, {"comercios", checks_comercios}, {"esquinas", checks_esquinas}, {"vias", checks_vias},
        {"bordes", checks_bordes}, {"suelo", checks_suelo}, {"nafta", checks_nafta}, {"anchos", checks_anchos},
        {"carriles", checks_carriles}, {"caidas", checks_caidas}, {"casas", checks_casas}, {"lineas", checks_lineas}, {"paradas_pais", checks_paradas_pais}, {"herramientas", checks_herramientas}, {"tranvias", checks_tranvias},
    };
    for (const auto& [name, part] : kParts)
        if (!std::strcmp(only, name)) {
            part(check);
            return bad ? 1 : 0;
        }

    { // what was cut by closing the program: the maps stay whole, and it is offered again
        namespace fs = std::filesystem;
        const fs::path root = fs::temp_directory_path() / "feditor_cut_test", data = root / ".feditor";
        std::error_code ec;
        fs::remove_all(root, ec);
        const auto put = [&](const fs::path& p, const std::string& t) {
            fs::create_directories(p.parent_path(), ec);
            std::ofstream(p, std::ios::binary | std::ios::trunc) << t;
        };
        const auto got = [](const fs::path& p) {
            std::ifstream f(p, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(f), {});
        };
        const std::string dead = "proceso 4 1\n"; // (nobody began then)
        const std::string cfg = "[name]\r\nM\r\n\r\n[friendlyname]\r\nM\r\n\r\n[NextIDCode]\r\n9\r\n\r\n[map]\r\n0\r\n0\r\ntile_0_0.map\r\n";
        // an enlargement by (1,0) and its moves, cut after three of the five: one had a file before, one is between its two moves
        const auto cut_one = [&](const std::string& name, bool listed) {
            const auto m = root / "maps" / name, st = data / ("ampliar_4_" + name);
            put(m / "global.cfg", cfg + (listed ? "\r\n[map]\r\n1\r\n0\r\ntile_1_0.map\r\n" : ""));
            put(m / "tile_0_0.map", "viejo");
            put(m / "feditor_recorrido.txt", "receta nueva");
            put(m / "tile_1_0.map", "nuevo");
            put(m / "tile_1_0.map.terrain", "nuevo"), put(m / "tile_1_0.map.terrain.antes_de_ampliar", "suyo");
            put(m / "tile_1_0.map.water.antes_de_ampliar", "suyo"), put(st / "map" / "tile_1_0.map.water", "nuevo");
            put(m / "tile_1_0.map.LM.bmp", "suyo"), put(st / "map" / "tile_1_0.map.LM.bmp", "nuevo");
            put(st / "receta_antes.txt", "receta vieja");
            put(st / "trabajo.txt", dead + "mapa " + name + "\ncasas feditor_" + name + "\tmas_1_0\n");
            std::string moves;
            for (const char* sx : {"", ".terrain", ".water", ".LM.bmp"})
                moves += std::string("1 0\t") + (*sx ? "1" : "0") + "\tmap\\tile_1_0.map" + sx + "\ttile_1_0.map" + sx + "\n";
            put(st / "mudanza.txt", moves + "1 0\t0\tmap\\x\t..\\..\\ajeno.txt\n");
            put(root / "Sceneryobjects" / ("feditor_" + name) / "mas_1_0" / "casa.sco", "x");
            put(root / "Sceneryobjects" / ("feditor_" + name) / "vieja.sco", "x");
            put(data / ("retomar_4_" + name + ".txt"), "feditor_recorrido 1\n" + dead + "trabajo ampliar\ncarpeta " + name + "\ntile 1 0\n");
        };
        cut_one("medio", false), cut_one("entero", true);
        put(root / "ajeno.txt", "ajeno");
        // new maps: one half made, one whose name is another map's by now
        const auto make = [&](const std::string& name) {
            put(data / ("retomar_4_" + name + ".txt"), "feditor_recorrido 1\n" + dead + "trabajo hacer\ncarpeta " + name + "\nnombre El " + name + "\notras -1 0\nopciones 250 1 1 1 1 1 1 1024 0 1 0 1 0\nlinea \t77 3 1.5 0 0 0 0\t60\tn\ta\tb\to\tr\t\tp\tar\t\t\t\n");
        };
        make("nuevo"), make("otro");
        put(root / "maps" / "nuevo" / "feditor_a_medias.txt", "x"), put(root / "maps" / "nuevo" / "global.cfg", cfg);
        put(root / "maps" / "otro" / "global.cfg", cfg);
        // an update cut between its two moves
        put(data / "anterior" / "lejos" / "mapa" / "global.cfg", cfg), put(data / "anterior" / "lejos" / "mapa" / "feditor_recorrido.txt", "x");
        put(data / "retomar_4_lejos.txt", "feditor_recorrido 1\n" + dead + "trabajo actualizar\ncarpeta lejos\nlinea \t77 3 1.5 0 0 0 0\t60\tn\ta\tb\to\tr\t\tp\tar\t\t\t\n");

        const auto v = cut_jobs(root);
        const auto has = [&](CutJob::Kind k, const char* name) { return std::any_of(v.begin(), v.end(), [&](const CutJob& c) { return c.kind == k && c.folder == name; }); };
        const auto m = root / "maps" / "medio", e = root / "maps" / "entero";
        check("cut: half an enlargement is taken out", !fs::exists(m / "tile_1_0.map") && got(m / "tile_0_0.map") == "viejo" && got(m / "global.cfg") == cfg && got(m / "feditor_recorrido.txt") == "receta vieja");
        check("cut: what was there before it is back", got(m / "tile_1_0.map.terrain") == "suyo" && got(m / "tile_1_0.map.water") == "suyo" && got(m / "tile_1_0.map.LM.bmp") == "suyo" && !fs::exists(m / "tile_1_0.map.terrain.antes_de_ampliar"));
        check("cut: its folders are gone, the map's stay", !fs::exists(data / "ampliar_4_medio") && !fs::exists(root / "Sceneryobjects" / "feditor_medio" / "mas_1_0") && fs::exists(root / "Sceneryobjects" / "feditor_medio" / "vieja.sco"));
        check("cut: one that is in the map stays in it", got(e / "tile_1_0.map") == "nuevo" && got(e / "feditor_recorrido.txt") == "receta nueva" && fs::exists(root / "Sceneryobjects" / "feditor_entero" / "mas_1_0") && !fs::exists(data / "ampliar_4_entero"));
        check("cut: nothing out of the map is touched", got(root / "ajeno.txt") == "ajeno");
        check("cut: offered what can be gone on with", v.size() == 3 && has(CutJob::extend, "medio") && has(CutJob::make, "nuevo") && has(CutJob::update, "lejos"));
        check("cut: a map in neither place is back", fs::exists(root / "maps" / "lejos" / "global.cfg"));
        check("cut: twice is the same", cut_jobs(root).size() == 3 && got(m / "tile_1_0.map.terrain") == "suyo");
        for (const auto& c : v) forget_cut(c);
        check("cut: not asked again", cut_jobs(root).empty() && fs::exists(root / "maps" / "nuevo" / "global.cfg"));
        fs::remove_all(root, ec);
    }
    { // the time left: nothing at first, then the pace; a new job begins again
        omsi::TimeLeft t;
        check("time: nothing before any part", t.tell(0, 40, 0) < 0);
        double left = -1;
        for (int i = 1; i <= 20; ++i) left = t.tell(i, 40, i * 5.0);
        check("time: 20 parts of 5 s left", left > 85 && left < 115);
        check("time: done", t.tell(40, 40, 200) == 0.0);
        check("time: another job", t.tell(1, 10, 201) < 0);
    }
    { // how long a map takes, said before it begins
        omsi::GenWork w{60, 765, 60, true};
        omsi::GenSpeed s;
        s.net = 6e6, s.disk = 150e6, s.file_ms = 1;
        const auto t = omsi::gen_time(w, s);
        check("said: 765 crossings, some three minutes", t.total() > 120 && t.total() < 200);
        auto slow = s;
        slow.net = 5e5;
        check("said: a slow internet takes longer", omsi::gen_time(w, slow).net > t.net * 4);
        slow = s, slow.disk = 2e7, slow.file_ms = 15;
        check("said: and a slow disk", omsi::gen_time(w, slow).disk > t.disk * 4);
        w.photos = 0, w.data = false;
        check("said: with the data here already", omsi::gen_time(w, s).net < 3);
        // from its length alone: La Spezia 3, Viareggio 25, Mar del Plata 532 and 221, as they were made
        for (const auto& [km, lat, tiles, crossings] : {std::tuple{15.8, 44.1, 33, 357}, {26.9, 43.9, 46, 509}, {46.9, -38.0, 78, 825}, {68.7, -37.9, 119, 838}}) {
            const auto r = omsi::rough_work(km / 2, km / 2, lat, 0, true);
            check(("said: a line of " + std::to_string(tiles) + " tiles from its length, " + std::to_string(r.tiles)).c_str(), std::abs(r.tiles - tiles) <= tiles / 5 && std::abs(r.crossings - crossings) <= crossings / 2);
        }
        check("said: no longer than the tiles asked for", omsi::rough_work(50, 0, 0, 12, true).tiles == 12 && omsi::rough_work(0, 0, 0, 0, true).tiles == 0);
        const double k = omsi::gen_learn(1.0, 100, 200);
        check("said: a PC twice as slow is learned bit by bit", k > 1.3 && k < 2.0 && omsi::gen_learn(k, 100 * k, 200) > k);
    }
    { // a depot of all the lines and one of a line alone, written and read again; an old recipe has none
        RouteEdits a, b, c;
        a.depot = {11, 22, 33};
        a.line_depot["151"] = {4000000001, 5, 6};
        a.line_depot["SA"] = {7, 8};
        a.more_depots = {{4000000007, 9}, {10, 12, 13}};
        a.bays = {{bay_key("E1", "Lucca", "P.Za D'Azeglio"), "4"}, {bay_key("E1", "Forte Dei Marmi", "P.Za D'Azeglio"), "2"}};
        a.near_depots = 0;
        std::stringstream f;
        write_edits(f, a);
        read_edits(f, b);
        check("edits: each line's depot", a == b);
        std::istringstream old("ed depot 1 2\ned bus 34\tVehicles\\x.bus\n");
        read_edits(old, c);
        std::istringstream yes("ed neardepots 1\n");
        RouteEdits d;
        check("edits: depots looked for only where none is chosen", RouteEdits{}.finds_depots() && !a.finds_depots());
        read_edits(yes, d);
        d.depot = {1, 2};
        check("edits: the box ticked, also with one chosen", d.near_depots == 1 && d.finds_depots());
        check("edits: an old recipe", c.depot.size() == 2 && c.line_depot.empty() && c.more_depots.empty() && c.near_depots == 2 && !c.finds_depots() && c.line_bus.count("34"));
    }
    { // a line that leaves from two towns 25 km apart: each bus's day is of the depot of the town it begins in
        LineTimes there, back; // 0: from the first town, 1: from the second
        for (const int h : {6, 9, 12}) there.v.push_back({h * 3600, 3000, 31}), back.v.push_back({h * 3600 + 600, 3000, 31});
        const auto days = plan_tours({&there, &back}, 0, [](int a, int b) { return a != b; }, 5400);
        // (metres by the streets from each depot to where each way begins)
        const auto count = [&](const std::vector<std::vector<double>>& metres) {
            std::map<int, int> n;
            for (const auto& t : days) ++n[nearest_depot(metres[static_cast<std::size_t>(t.front().trip)])];
            return n;
        };
        auto two = count({{1900, 27000}, {26000, 2100}});
        int legs = 0;
        for (const auto& t : days) legs += static_cast<int>(t.size());
        check("depots: every departure is of one day", legs == 6);
        check("depots: each town's days are of its own", two.size() == 2 && two[0] > 0 && two[1] > 0);
        auto far_ = count({{1900, 61000}, {26000, 36000}});
        check("depots: none beyond its reach", far_[0] == two[0] && far_[-1] == two[1]);
        check("depots: none there", nearest_depot({}) == -1 && nearest_depot({1e18, 1e18}) == -1);
        check("depots: a single one takes all that begin in its reach", count({{1900}, {12000}})[0] == static_cast<int>(days.size()));
        check("depots: the river between counts, not the straight line", nearest_depot({9000, 4000}) == 1);
    }
    { // what the agency says of its buses (block_id) goes before what fits
        const auto alternate = [](int a, int b) { return a != b; };
        LineTimes there, back;
        there.v = {{6 * 3600, 3000, 31, 7}, {6 * 3600 + 300, 3000, 31, 8}, {13 * 3600, 3000, 31, 7}};
        back.v = {{7 * 3600, 3000, 31, 8}, {11 * 3600, 3000, 31, 7}};
        const auto days = plan_tours({&there, &back}, 0, alternate, 5400);
        bool one_each = days.size() == 2;
        for (const auto& t : days)
            for (const auto& l : t) one_each = one_each && (l.trip ? back : there).v[static_cast<std::size_t>(l.departure)].block == (t.front().departure == 0 ? 7 : 8);
        check("blocks: a bus keeps its own ways, though it waits for hours", one_each && days[0].size() == 3 && days[1].size() == 2);
        for (auto* l : {&there, &back})
            for (auto& d : l->v) d.block = 0;
        const auto free_ = plan_tours({&there, &back}, 0, alternate, 5400);
        check("blocks: none given, the first one free takes it as before", free_.size() == 3 && free_[0].size() == 2);
        back.v[0].block = 9;
        check("blocks: one of a block never joins those without", plan_tours({&there, &back}, 0, alternate, 5400).size() == 4);
    }
    { // block_id read from a file, one without it, and both from the kept answers
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "feditor_blocks_test";
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        keep_answers_in(dir / "kept");
        for (const bool with : {true, false}) {
            const fs::path f = dir / (with ? "with.zip" : "without.zip");
            write_gtfs(f, {{"calendar.txt", "service_id,monday,tuesday,wednesday,thursday,friday,saturday,sunday,start_date,end_date\nL,1,1,1,1,1,0,0,20260101,20261231\n"},
                           {"trips.txt", with ? "route_id,service_id,trip_id,direction_id,shape_id,block_id\nR,L,t1,0,a,B1\nR,L,t2,0,a,B2\nR,L,t3,0,a,B1\n" : "route_id,service_id,trip_id,direction_id,shape_id\nR,L,t1,0,a\nR,L,t2,0,a\nR,L,t3,0,a\n"},
                           {"stop_times.txt", "trip_id,arrival_time,departure_time,stop_id,stop_sequence\nt1,06:00:00,06:00:00,x,1\nt1,06:30:00,06:30:00,y,2\nt2,07:00:00,07:00:00,x,1\nt2,07:30:00,07:30:00,y,2\nt3,08:00:00,08:00:00,x,1\nt3,08:30:00,08:30:00,y,2\n"}});
            for (const char* how : {"read", "kept"}) {
                const auto t = gtfs_times(f, {"t1"});
                const auto i = t.find("t1");
                const bool all = i != t.end() && i->second.v.size() == 3;
                const auto& v = all ? i->second.v : std::vector<Departure>(3);
                check((std::string("blocks: ") + (with ? "with" : "without") + " block_id, " + how).c_str(),
                      all && (with ? v[0].block && v[0].block == v[2].block && v[1].block && v[1].block != v[0].block : !v[0].block && !v[1].block && !v[2].block));
            }
        }
        {
            const fs::path f = dir / "no_times.zip"; // the trip chosen has no times in the file: the stops of another one of its way
            write_gtfs(f, {{"trips.txt", "route_id,service_id,trip_id,direction_id,shape_id\nR,L,t1,0,a\nR,L,t0,1,a\nQ,L,t9,0,a\nR,L,t2,0,a\n"},
                           {"shapes.txt", "shape_id,shape_pt_lat,shape_pt_lon,shape_pt_sequence\na,51.0,0.0,1\na,51.0,0.01,2\na,51.0,0.02,3\n"},
                           {"stops.txt", "stop_id,stop_name,stop_lat,stop_lon\nx,X,51.0,0.0\ny,Y,51.0,0.01\nz,Z,51.0,0.02\n"},
                           {"stop_times.txt", "trip_id,arrival_time,departure_time,stop_id,stop_sequence\nt0,06:00:00,06:00:00,z,1\nt0,06:30:00,06:30:00,x,2\nt9,06:00:00,06:00:00,x,1\nt9,06:30:00,06:30:00,z,2\n"
                                              "t2,07:00:00,07:00:00,x,1\nt2,07:10:00,07:10:00,y,2\nt2,07:30:00,07:30:00,z,3\n"}});
            GtfsTrip t;
            std::string why;
            check("gtfs: a trip without times takes its way's stops", gtfs_trip(f, "t1", t, why) && t.stops.size() == 3 && t.stops[1].name == "Y" && t.stops[2].at == 1800);
            // (Istanbul: a file cut by a spreadsheet names a line whose trips have no stops; where it is says which 145T to ask volunteers for)
            write_gtfs(f, {{"routes.txt", "route_id,route_short_name,route_long_name,route_type\nR,145T,A - B,3\nQ,12,C - D,3\n"},
                           {"trips.txt", "route_id,service_id,trip_id,direction_id\nR,L,r1,0\nQ,L,q1,0\n"},
                           {"stop_times.txt", "trip_id,arrival_time,departure_time,stop_id,stop_sequence\nq1,08:00:00,08:00:00,a,1\nq1,08:09:00,08:09:00,b,2\n"},
                           {"stops.txt", "stop_id,stop_name,stop_lat,stop_lon\na,A,41.00,28.90\nb,B,41.10,29.10\nc,C,41.05,29.00\nz,Z,0,0\n"}});
            const auto mid = where_of(f);
            check("gtfs: a line without stops is not one of its ways", search_gtfs(f, "145T", why).empty() && search_gtfs(f, "12", why).size() == 1);
            check("gtfs: where a file is, but for its stray stops", mid.s >= 41.0 && mid.n <= 41.1 && mid.w >= 28.9 && mid.e <= 29.1 && std::fabs(mid.lat - 41.05) < 1e-6);
            { // the catalogue's files that do not say where they are: by their town's name, in their country
                std::ofstream(dir / "feeds_v2.csv", std::ios::binary)
                    << "id,data_type,location.country_code,location.municipality,provider,urls.direct_download,status,location.bounding_box.minimum_latitude,"
                       "location.bounding_box.maximum_latitude,location.bounding_box.minimum_longitude,location.bounding_box.maximum_longitude\n"
                       "box,gtfs,AR,,Una,http://a/a.zip,active,-35,-34,-59,-58\nfar,gtfs,AR,,Otra,http://a/b.zip,active,-32,-31,-65,-64\n"
                       "name,gtfs,AR,,Subter\xC3\xA1neos de Buenos Aires (SUBTE),http://a/c.zip,active,,,,\nother,gtfs,AR,Rosario,Movi,http://a/d.zip,active,,,,\n"
                       "abroad,gtfs,CO,Buenos Aires,Cauca,http://a/e.zip,active,,,,\nmdb-3128,gtfs,TR,Istanbul,IETT,http://a/page,active,,,,\n";
                CityHit c{"Buenos Aires, Argentina", -34.7, -58.6, -34.5, -58.3, "AR", "Argentina", -34.6, -58.4};
                std::string ids;
                for (const auto& x : find_feeds(c, dir, why)) ids += x.id + " ";
                check("feeds: one with no place told goes by its town's name", ids == "name box ");
                c = {"Estambul, Turqu\xC3\xAD" "a", 40.8, 28.5, 41.3, 29.4, "TR", "Turqu\xC3\xAD" "a", 41.0, 28.95};
                ids.clear();
                for (const auto& x : find_feeds(c, dir, why)) ids += x.id + " ";
                check("feeds: Istanbul's is the copy that can be fetched", ids == "tr_istanbul-iett ");
            }
        }
        keep_answers_in({});
        fs::remove_all(dir, ec);
    }
    { // a stop that is the depot, and one that is only in its street
        bool ok = true;
        for (const char* n : {"Rimessa Di Agliano", "Deposito Vezzano Basso", "Betriebshof Mitte", "D\xc3\xa9p\xc3\xb4t Nord", "Atc Mazzetta Lato Deposito"}) ok = ok && depot_stop(n);
        for (const char* n : {"Via Del Deposito", "Depot Road", "Rue du D\xc3\xa9p\xc3\xb4t", "Verdi 3", "Via Italica Officina", ""}) ok = ok && !depot_stop(n);
        check("depots: which stops are one", ok);
    }
    { // Ravensworth Road, Nottingham: Hazel and Latham Street cross it, Lime Street joins 53 m on, past a bend (OpenStreetMap's own places)
        OsmData d;
        const auto way = [&](std::int64_t id, const char* name, const char* kind, const std::vector<std::tuple<std::int64_t, double, double>>& at) {
            OWay w;
            w.id = id;
            w.tags = {{"highway", kind}, {"name", name}};
            for (const auto& [n, lat, lon] : at) {
                w.nodes.push_back(n);
                d.nodes[n].lat = lat, d.nodes[n].lon = lon;
            }
            d.ways[id] = w;
        };
        way(37081273, "Ravensworth Road", "tertiary", {{431247392, 53.0055425, -1.1986424}, {431247393, 53.0052963, -1.1985729}, {431247394, 53.005099, -1.1985171},
            {431247395, 53.0044302, -1.1983283}, {1153360599, 53.0042992, -1.1982913}, {728038175, 53.0042057, -1.1982541}, {3437765177, 53.0041366, -1.1982041},
            {3437765173, 53.0040692, -1.1981372}, {386001091, 53.0039951, -1.1980319}});
        way(33744151, "Ravensworth Road", "tertiary", {{386001091, 53.0039951, -1.1980319}, {1153360197, 53.0039364, -1.1979276}, {454568490, 53.0036878, -1.1974855},
            {454568489, 53.0033246, -1.1968815}});
        way(37081279, "Lime Street", "residential", {{431247416, 53.0032918, -1.1992365}, {386001091, 53.0039951, -1.1980319}});
        way(38449050, "Latham Street", "residential", {{431247395, 53.0044302, -1.1983283}, {3437765194, 53.00441, -1.1984004}, {1167117625, 53.0043212, -1.1987174},
            {431247412, 53.0041688, -1.1991772}, {1167117595, 53.0040164, -1.1995574}});
        way(99762600, "Hazel Street", "residential", {{1153258315, 53.0041511, -1.1976009}, {1153360172, 53.0042345, -1.1977656}, {1153258447, 53.0042829, -1.1978613},
            {431247411, 53.0044032, -1.1981019}, {3437765195, 53.004432, -1.1981885}, {1153360226, 53.0044418, -1.1982564}, {431247395, 53.0044302, -1.1983283}});
        Frame fr;
        fr.set_origin(53.0044302, -1.1983283);
        const std::vector<std::vector<std::int64_t>> line{{431247392, 431247393, 431247394, 431247395, 1153360599, 728038175, 3437765177, 3437765173, 386001091,
                                                           1153360197, 454568490, 454568489}};
        const auto net = build_network(d, fr, line, 400.0, true, [](const Edge&) { return 0.0; });
        const auto a = net.node_cluster.find(431247395), b = net.node_cluster.find(386001091);
        check("bend: two crossings, not one", a != net.node_cluster.end() && b != net.node_cluster.end() && a->second != b->second);
        double worst = 0; // from where it is mapped to where it is made
        for (const std::int64_t n : std::vector<std::int64_t>{431247395, 1153360599, 728038175, 3437765177, 3437765173, 386001091}) {
            const V2d p = fr.to_plane(d.nodes[n].lat, d.nodes[n].lon);
            double best = 1e9;
            for (const auto& e : net.edges)
                if (e.name == "Ravensworth Road")
                    for (std::size_t i = 1; i < e.pts.size(); ++i) best = (std::min)(best, seg_dist(p, e.pts[i - 1], e.pts[i]));
            worst = (std::max)(worst, best);
        }
        std::printf("     (%.2f m from its bend at most)\n", worst);
        check("bend: the avenue keeps it", worst < 1.5);
    }
    { // Lucca, Piazzale Verdi: three lanes for buses only and the street beside them, a line out of each (OpenStreetMap's and the agency's own places)
        OsmData d;
        const auto way = [&](std::int64_t id, bool bay, const std::vector<std::tuple<std::int64_t, double, double>>& at) {
            OWay w;
            w.id = id;
            w.tags = bay ? Tags{{"highway", "service"}, {"access", "no"}, {"psv", "yes"}, {"oneway", "yes"}} : Tags{{"highway", "residential"}, {"oneway", "yes"}};
            for (const auto& [n, lat, lon] : at) {
                w.nodes.push_back(n);
                d.nodes[n].lat = lat, d.nodes[n].lon = lon;
            }
            d.ways[id] = w;
        };
        way(32605885, false, {{1, 43.8422771, 10.4971665}, {2, 43.8423610, 10.4971804}, {3, 43.8429503, 10.4972482}, {4, 43.8430087, 10.4972296}, {5, 43.8430446, 10.4971809}, {6, 43.8430535, 10.4971092}, {7, 43.8430347, 10.4970108}, {8, 43.8429981, 10.4969553}, {9, 43.8428151, 10.4966866}});
        way(120078351, true, {{10, 43.8420048, 10.4964691}, {11, 43.8420002, 10.4965384}, {12, 43.8419886, 10.4966853}, {13, 43.8419543, 10.4971213}, {14, 43.8420591, 10.4971341}, {15, 43.8421555, 10.4971471}});
        way(120078353, true, {{16, 43.8422251, 10.4963801}, {17, 43.8422132, 10.4964616}, {18, 43.8421911, 10.4967241}, {15, 43.8421555, 10.4971471}});
        way(120078354, true, {{19, 43.8421153, 10.4964189}, {20, 43.8421100, 10.4964802}, {21, 43.8420925, 10.4967052}, {14, 43.8420591, 10.4971341}});
        way(180216442, false, {{22, 43.8423313, 10.4965467}, {1, 43.8422771, 10.4971665}});
        way(1161678181, true, {{15, 43.8421555, 10.4971471}, {23, 43.8422142, 10.4971565}, {24, 43.8422456, 10.4971615}, {1, 43.8422771, 10.4971665}});
        Frame fr;
        fr.set_origin(43.8422, 10.4968);
        const auto takes = [&](std::int64_t id, const std::vector<std::pair<double, double>>& shape) { // does the line go along that way?
            const auto n = match_shape(d, fr, shape, "");
            const auto& w = d.ways[id].nodes;
            for (std::size_t i = 1; i < w.size(); ++i) {
                const std::int64_t two[] = {w[i - 1], w[i]};
                if (std::search(n.begin(), n.end(), std::begin(two), std::end(two)) != n.end()) return true;
            }
            return false;
        };
        const std::vector<std::pair<double, double>> on{{43.8423286, 10.49721}, {43.8424748, 10.4971764}, {43.8429853, 10.4972416}, {43.8432007, 10.4971563}, {43.8428975, 10.4966595}};
        const auto from = [&](std::vector<std::pair<double, double>> v) { return v.insert(v.end(), on.begin(), on.end()), v; };
        check("terminal: Verdi 1 from its own lane", takes(120078351, from({{43.8419926, 10.496855}, {43.8419805, 10.497165}})));
        check("terminal: Verdi 2 from its own lane", takes(120078354, from({{43.8421324, 10.4967712}, {43.8421008, 10.4971805}})));
        check("terminal: Verdi 3 from its own lane", takes(120078353, from({{43.842232, 10.496765}, {43.8422054, 10.4971941}})));
        check("terminal: one that only passes stays in the street", takes(180216442, from({{43.8423313, 10.4965467}, {43.8422771, 10.4971665}})));
    }
    { // a light in the middle of a block, and crossings that are one
        const auto street = [](OsmData& d, std::int64_t id, std::vector<std::int64_t> n, Tags t) {
            OWay w;
            w.id = id, w.tags = std::move(t), w.nodes = std::move(n);
            d.ways[id] = std::move(w);
        };
        const auto node = [](OsmData& d, std::int64_t id, double x, double y, Tags t = {}) { // (metres round 47.5, 19.1)
            d.nodes[id].lat = 47.5 + y / 111195.0, d.nodes[id].lon = 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295)), d.nodes[id].tags = std::move(t);
        };
        Frame fr;
        fr.set_origin(47.5, 19.1);
        const auto net_of = [&](const OsmData& d) {
            return build_network(d, fr, {}, 100, false, nullptr, {}, [](V2d) { return true; });
        };
        const auto mids = [](const Network& n, int what) { return std::count_if(n.clusters.begin(), n.clusters.end(), [&](const Cluster& c) { return c.mid == what && c.signals && !c.joint; }); };
        const Tags main{{"highway", "secondary"}, {"name", "A"}, {"lanes", "2"}, {"turn:lanes:forward", "right"}}, side{{"highway", "residential"}, {"name", "B"}};
        const auto town = [&](Tags at, double x) {
            OsmData d;
            node(d, 1, -200, 0), node(d, 2, 0, 0), node(d, 3, x, 0, std::move(at)), node(d, 4, 200, 0), node(d, 5, 0, 150), node(d, 6, 0, -150), node(d, 7, 200, 150), node(d, 8, 200, -150), node(d, 9, 400, 0);
            street(d, 1, {1, 2, 3, 4, 9}, main), street(d, 2, {5, 2, 6}, side), street(d, 3, {7, 4, 8}, side);
            return d;
        };
        const Tags lit{{"highway", "crossing"}, {"crossing", "traffic_signals"}};
        const auto a = net_of(town(lit, 100));
        check("light in a block: a place of its own", mids(a, 1) == 1);
        check("light in a block: not where nothing crosses", mids(net_of(town({{"highway", "traffic_signals"}}, 100)), 1) == 0);
        check("light in a block: a plain zebra has none", mids(net_of(town({{"highway", "crossing"}, {"crossing", "marked"}}, 100)), 1) == 0);
        check("light in a block: beside a crossing it is that one's", mids(net_of(town(lit, 20)), 1) == 0);
        int arrows = 0;
        for (const auto& e : a.edges)
            for (const auto& c : {e.a, e.b})
                if (a.clusters[static_cast<std::size_t>(c)].mid) arrows += !turn_lanes(e, c == e.a, false).empty();
        check("light in a block: the next crossing's arrows are not painted at it", arrows == 0);
        {
            auto d = town({{"highway", "traffic_signals"}}, 100);
            node(d, 10, 108, 0, {{"railway", "tram_crossing"}}), node(d, 11, 112, 0), node(d, 12, 108, 90), node(d, 13, 108, -90), node(d, 14, 112, 90), node(d, 15, 112, -90);
            d.ways[1].nodes = {1, 2, 3, 10, 11, 4, 9};
            street(d, 20, {12, 10, 13}, {{"railway", "tram"}}), street(d, 21, {14, 11, 15}, {{"railway", "tram"}});
            const auto n = net_of(d);
            double cut = 0;
            for (const auto& c : n.clusters) cut += c.mid == 2 ? c.mid_cut : 0;
            check("light in a block: a tramway, both its tracks", mids(n, 2) == 1 && std::fabs(cut - 6.5) < 0.3);
            // a viaduct's branch: lifted with it at the switch, down by 2.5 in a hundred; around a loop it does not grow
            std::vector<std::vector<double>> up{std::vector<double>(41, 0.0), std::vector<double>(41, 0.0), std::vector<double>(5, 0.0)};
            for (int i = 0; i <= 40; ++i) up[0][static_cast<std::size_t>(i)] = (std::max)(0.0, 5.0 - 0.025 * 5 * std::abs(i - 20));
            share_lifts(up, {5, 5, 5}, {{1, 0, 0, 20, 0.5}, {2, 0, 0, 22, 0.0}, {2, 4, 1, 3, 0.5}});
            const double top = *std::max_element(up[1].begin(), up[1].end());
            check("tracks: a branch leaves the viaduct at its height", std::fabs(up[1][0] - (up[0][20] + up[0][21]) / 2) < 0.03 && std::fabs(up[1][8] - (up[1][0] - 1.0)) < 0.05 && top < 5.01 && up[1][40] < 0.05);
        }
        { // a river that goes down its valley 20 m a tile, streets 5 m over it: the sheets follow it, under the streets
            std::vector<SheetPoint> p;
            std::vector<double> z(8, 0.0); // four corners along, two across; all as low as the river's end
            for (int t = 0; t < 3; ++t)
                for (int y = 0; y <= 20; ++y)
                    for (int x = 0; x <= 20; ++x) {
                        const double bed = 60 - 20 * (t + x / 20.0), off = std::abs(y - 10) * 20.0;
                        p.push_back({{t, t + 1, t + 4, t + 5}, x / 20.0, y / 20.0, y == 10 ? bed : bed + 4.6 + off * 0.05, y == 10});
                    }
            bend_sheets(z, std::vector<char>(8, 0), p);
            double most = 0;
            for (int c = 0; c < 4; ++c) most = (std::max)({most, std::fabs((z[static_cast<std::size_t>(c)] + z[static_cast<std::size_t>(c + 4)]) / 2 - (60 - 20 * c)), std::fabs(z[static_cast<std::size_t>(c)] - z[static_cast<std::size_t>(c + 4)])});
            std::vector<double> held(8, 7.0);
            bend_sheets(held, {1, 0, 0, 0, 1, 0, 0, 0}, p);
            check("water: the sheets go down with the river", most < 0.6 && held[0] == 7.0 && held[4] == 7.0 && std::fabs(held[3]) < 6);
        }
        { // a monorail through a building is laid whole, as it is on its viaduct; one under the ground is not
            OsmData d;
            node(d, 1, -100, 0), node(d, 2, 0, 0), node(d, 3, 100, 0), node(d, 4, 200, 0);
            street(d, 1, {1, 2}, {{"railway", "monorail"}, {"bridge", "viaduct"}, {"layer", "1"}});
            street(d, 2, {2, 3}, {{"railway", "monorail"}, {"tunnel", "building_passage"}});
            street(d, 3, {3, 4}, {{"railway", "monorail"}, {"tunnel", "yes"}, {"layer", "-1"}});
            double laid = 0;
            for (const auto& e : rail_paths(d, fr, [](V2d) { return true; }, {}, [](const OWay&) { return true; })) laid += e.length;
            check("monorail: through a building and not under the ground", std::fabs(laid - 200) < 3);
        }
        { // the metro's things load as they were written
            const auto dir = std::filesystem::temp_directory_path() / "f4_metro_test";
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
            std::filesystem::create_directories(dir, ec);
            bool ok = true;
            for (const metro::Section& q : {metro::Section{}, metro::Section{22, 0}, metro::Section{0, 0, true}, metro::Section{0, 30, false, true}}) {
                const bool wrote = metro::write_section(dir, q);
                const auto l = omsi::spline::load_sli(dir / metro::section_file(q));
                ok = ok && wrote && l && l->paths.size() == 1 && l->paths[0].typ == 2 && l->profiles.size() > 5;
            }
            check("metro: a rail's path in every tunnel", ok);
            const bool stairs = metro::write_escalator(dir, 4.03, true) && metro::write_escalator(dir, 4.03, false);
            const auto* up = omsi::sco::load_sco(dir / (metro::escalator_stem(4.03, true) + ".sco"));
            check("metro: moving stairs", stairs && up && up->has_mesh_anims() && up->script_files.size() == 1 && omsi::sco::skip_terrain_add(*up));
            metro::Mesher m;
            m.box({0, 0}, {0, 1}, 1, 1, -1, 1, m.mat("f4_subte_metal.dds"), 1);
            const bool deep = metro::write_deep_sco(dir, "hueco", std::move(m.m), {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}});
            check("metro: a way in cuts the ground", deep && std::filesystem::file_size(dir / "model" / "hueco_h.o3d.hole", ec) > 20 && omsi::sco::load_sco(dir / "hueco.sco"));
            std::filesystem::remove_all(dir, ec);
        }
        const auto ax = signal_axes(a);
        for (std::size_t i = 0; i < a.clusters.size(); ++i)
            if (a.clusters[i].mid) check("light in a block: the street's time and the walkers'", ax[i].size() == 2 && std::fabs(ax[i][0].d.x) > 0.99 && ax[i][1].least > 12);
        {
            const auto wide = [&](Tags t) { // (a bay along the middle 40 m of three of a street's ways)
                OsmData d;
                node(d, 1, -100, 0), node(d, 2, 0, 0), node(d, 3, 40, 0), node(d, 4, 140, 0);
                const Tags plain{{"highway", "secondary"}, {"name", "A"}, {"lanes", "2"}, {"oneway", "yes"}};
                t.insert(t.begin(), plain.begin(), plain.end());
                street(d, 1, {1, 2}, plain), street(d, 2, {2, 3}, t), street(d, 3, {3, 4}, plain);
                std::pair<int, int> m{0, 0};
                for (const auto& e : net_of(d).edges) m.first = (std::max)(m.first, e.cls.park_l_dm), m.second = (std::max)(m.second, e.cls.park_r_dm);
                return m;
            };
            check("bus bay: none unless it is mapped", wide({}) == std::pair{0, 0});
            check("bus bay: on its side only", wide({{"bus_bay", "right"}}) == std::pair{0, 30} && wide({{"bus_bay", "left"}}) == std::pair{30, 0} && wide({{"bus_bay", "yes"}}) == std::pair{0, 30});
        }
        { // bays cut into a street at the stops marked (bus_bays.hpp)
            const auto mark = [&](double x, double y, int dir, int is) {
                StopBay b;
                b.lat = 47.5 + y / 111195.0, b.lon = 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295)); // (as node does)
                b.dir = dir, b.is = is;
                return b;
            };
            const Tags two{{"highway", "tertiary"}, {"name", "A"}, {"lanes", "2"}};
            const auto with = [&](const std::vector<StopBay>& m, double cross_x, const Tags& t, std::vector<std::vector<std::int64_t>>* lines, int* left_out) {
                OsmData d;
                node(d, 1, -200, 0), node(d, 2, cross_x, 0), node(d, 3, 200, 0), node(d, 4, cross_x, 100), node(d, 5, cross_x, -100);
                street(d, 1, {1, 2, 3}, t), street(d, 2, {5, 2, 4}, {{"highway", "residential"}, {"name", "B"}});
                std::vector<std::vector<std::int64_t>> own{{1, 2, 3}, {3, 2, 1}};
                auto& l = lines ? *lines : own;
                if (lines) l = own;
                RouteEdits e;
                e.no_house.insert(edit_seg(1, 2));
                const int made = cut_bays(d, fr, l, e, m, false, left_out);
                auto n = build_network(d, fr, l, 100, false, nullptr, {}, [](V2d) { return true; }, &e);
                const V2d o = fr.to_plane(47.5, 19.1); // (the plane begins at a tile's corner)
                for (auto& q : n.edges)
                    for (auto& p : q.pts) p = p - o;
                return std::pair{made, std::move(n)};
            };
            const auto wide_ones = [](const Network& n) {
                std::vector<const Edge*> v;
                for (const auto& e : n.edges)
                    if ((e.cls.park_l_dm == 30 || e.cls.park_r_dm == 30) && e.name == "A") v.push_back(&e);
                return v;
            };
            std::vector<std::vector<std::int64_t>> l;
            int out = 0;
            {
                const auto [made, n] = with({mark(-80, -5, 90, 1)}, 100, two, &l, &out);
                const auto w = wide_ones(n);
                const bool one = made == 1 && out == 0 && w.size() == 1;
                check("bay: one, where its stop is", one && w[0]->pts.front().x < -95 && w[0]->pts.back().x > -78 && std::fabs(w[0]->pts.back().x - w[0]->pts.front().x) < 50);
                // (the stop is south of a way that runs east. The street's middle goes that way by half of what it gets wider, so
                // that the lanes' own middle stays at y = 0; a street may have cars parked on both sides already)
                const bool east = one && w[0]->pts.back().x > w[0]->pts.front().x;
                const int stop_side = !one ? 0 : east ? w[0]->cls.park_r_dm : w[0]->cls.park_l_dm, other = !one ? 0 : east ? w[0]->cls.park_l_dm : w[0]->cls.park_r_dm;
                bool straight = one;
                if (one)
                    for (const auto& p : w[0]->pts) straight = straight && (p.x < -97 || p.x > -75 || std::fabs(p.y + 0.05 * (stop_side - other)) < 0.2); // (the tapers are at its ends)
                if (one && !straight)
                    for (const auto& p : w[0]->pts) std::printf("     %.2f %.2f  %d %d\n", p.x, p.y, stop_side, other);
                check("bay: on the stop's side, the lanes straight on", straight && stop_side == 30 && other < 30);
                int tapers = 0;
                for (const auto& c : n.clusters) tapers += !c.joint && c.edges.size() == 2;
                check("bay: the street gets wider and narrower little by little", tapers == 2);
                bool whole = true;
                for (const auto& r : l)
                    for (std::size_t i = 1; i < r.size(); ++i) whole = whole && n.seg_edge.count({r[i - 1], r[i]}) > 0;
                check("bay: the line still has all of its streets", whole && l[0].size() > 3 && l[1].size() == l[0].size());
                auto was = l[0];
                without_bay_nodes(was);
                check("bay: and its own places", was == std::vector<std::int64_t>{1, 2, 3});
            }
            {
                const auto [made, n] = with({mark(-80, -5, 90, 1), mark(-84, 5, 270, 1)}, 100, two, nullptr, &out);
                const auto w = wide_ones(n);
                check("bay: two that face each other are one place", made == 2 && w.size() == 1 && w[0]->cls.park_l_dm == 30 && w[0]->cls.park_r_dm == 30 && std::fabs(w[0]->pts[w[0]->pts.size() / 2].y) < 0.05);
            }
            {
                const auto [made, n] = with({mark(-60, -5, 90, 1), mark(-106, 5, 270, 1)}, 100, two, nullptr, &out);
                check("bay: one after the other, each on its side", made == 2 && wide_ones(n).size() == 2);
            }
            {
                const auto [made, n] = with({mark(118, -5, 90, 1)}, 100, two, nullptr, &out);
                const auto w = wide_ones(n);
                check("bay: right after a crossing it begins there", made == 1 && w.size() == 1 && (std::min)(w[0]->pts.front().x, w[0]->pts.back().x) < 101);
            }
            check("bay: none on a bridge", with({mark(-80, -5, 90, 1)}, 100, {{"highway", "tertiary"}, {"name", "A"}, {"bridge", "yes"}}, nullptr, &out).first == 0 && out == 1);
            check("bay: none where the user says so", with({mark(-80, -5, 90, 0)}, 100, two, nullptr, &out).first == 0);
            check("bay: nor where it was mapped", wide_ones(with({mark(-80, -5, 90, 0)}, 100, {{"highway", "tertiary"}, {"name", "A"}, {"lanes", "2"}, {"bus_bay", "right"}}, nullptr, &out).second).empty());
            RouteEdits e, again;
            BaySpot s;
            s.lat = 47.5, s.lon = 19.1, s.dir = 90, s.score = 7.f;
            check("bay: what the photo shows is only suggested", !has_bay(s, e) && bay_idea(s, e) && e.stop_bays.empty());
            mark_bay(e, s, true);
            check("bay: accepted, it is the map's", has_bay(s, e) && !bay_idea(s, e) && e.stop_bays.size() == 1 && e.stop_bays[0].is == 1);
            mark_bay(e, s, false);
            check("bay: put aside, it does not come back", !has_bay(s, e) && !bay_idea(s, e) && e.stop_bays.size() == 1 && e.stop_bays[0].is == 0);
            std::stringstream f;
            write_edits(f, e), read_edits(f, again);
            check("bay: kept with the map", again.stop_bays.size() == 1 && !has_bay(s, again) && !bay_idea(s, again));
            check("bay: none of a suggestion nobody accepted", with({mark(-80, -5, 90, 2)}, 100, two, nullptr, &out).first == 0);
            BaySpot o = s;
            o.mapped = true, e.stop_bays.clear();
            check("bay: OpenStreetMap's goes before the photo", has_bay(o, e) && !bay_idea(o, e));
            mark_bay(e, o, false);
            check("bay: and the user's word before both", !has_bay(o, e) && e.stop_bays.size() == 1);
            mark_bay(e, o, true);
            check("bay: back as the map has it", has_bay(o, e) && e.stop_bays.empty());
            { // said on the stop itself
                OsmData d;
                node(d, 1, -80, -5), node(d, 2, 60, 6), node(d, 3, 0, 0), node(d, 4, 120, -5), node(d, 5, 20, -40);
                for (const auto& [id, n] : d.nodes) d.nodes[id].tags = {{"highway", "bus_stop"}, {"bus_bay", id == 4 ? "no" : "yes"}};
                const V2d c = fr.to_plane(47.5, 19.1);
                const std::vector<V2d> go{c + V2d{-200, 0}, c + V2d{200, 0}}, back{go[1], go[0]};
                const auto two_ways = mapped_stop_bays(d, fr, {go, back}, false);
                check("bay on a stop: each on its side, none in the middle or far off", two_ways.size() == 3 && two_ways[0].dir == 90 && two_ways[0].is == 3 && two_ways[1].dir == 270 && two_ways[2].is == 4);
                const auto one_way = mapped_stop_bays(d, fr, {go}, false);
                check("bay on a stop: in the middle of a street of one way", one_way.size() == 3 && std::any_of(one_way.begin(), one_way.end(), [&](const StopBay& b) { return std::fabs(b.lon - 19.1) < 1e-6; }));
                check("bay on a stop: on the left where they drive there", mapped_stop_bays(d, fr, {go}, true).size() == 2);
                {
                    OsmData m; // (as they are in Berlin: on the street itself)
                    node(m, 1, -200, 0), node(m, 2, -60, 0), node(m, 3, 60, 0), node(m, 4, 200, 0);
                    m.nodes[2].tags = {{"public_transport", "stop_position"}, {"bus_bay", "right"}}, m.nodes[3].tags = {{"public_transport", "stop_position"}, {"bus_bay", "left"}};
                    street(m, 1, {1, 2, 3, 4}, two);
                    const auto r = mapped_stop_bays(m, fr, {go, back}, false), l = mapped_stop_bays(m, fr, {go, back}, true);
                    check("bay on a stop: on the street, its side says whose it is", r.size() == 2 && r[0].dir == 90 && r[1].dir == 270 && l.size() == 2 && l[0].dir == 270 && l[1].dir == 90);
                    check("bay on a stop: not the one of the buses that go the other way", mapped_stop_bays(m, fr, {go}, false).size() == 1);
                }
                RouteEdits u;
                u.stop_bays.push_back(mark(-84, -6, 90, 0));
                check("bay on a stop: the user's word goes first", add_stop_bays(u, two_ways) == 1 && u.stop_bays.back().is == 3 && add_stop_bays(u, two_ways) == 0);
                check("bay on a stop: it is made", with({u.stop_bays.back()}, 100, two, nullptr, &out).first == 1);
                BaySpot no, yes;
                no.lat = d.nodes[4].lat, no.lon = d.nodes[4].lon, no.dir = 90, no.score = 9;
                yes = no, yes.lat = d.nodes[1].lat, yes.lon = d.nodes[1].lon;
                tell_mapped(no, two_ways), tell_mapped(yes, two_ways);
                check("bay on a stop: a no there is no suggestion", !bay_idea(no, {}) && !has_bay(no, {}) && yes.mapped && has_bay(yes, {}));
                RouteEdits k;
                k.stop_bays = {two_ways[0]}, yes.mapped = false, yes.score = 0;
                const bool had = has_bay(yes, k);
                mark_bay(k, yes, false);
                check("bay on a stop: taken away by the user", had && k.stop_bays.size() == 1 && k.stop_bays[0].is == 0);
            }
            std::vector<BaySpot> v;
            add_bay_spots(v, fr, {{-200, 0}, {200, 0}}, {{0, -5}, {50, 0}}, {"x", "y"}, false);
            add_bay_spots(v, fr, {{200, 0}, {-200, 0}}, {{2, 5}, {1, -5}}, {"z", "x"}, false);
            check("bay: a stop is looked at once, from its own side", v.size() == 3 && v[0].dir == 90 && v[2].dir == 270 && std::fabs(v[0].away - 5) < 0.01 && v[1].away < 0 && std::fabs(v[1].mid.y + 5.4) < 0.01);
            check("bay: the network is there", !std::isnan(bay_net(std::vector<std::uint8_t>(288 * 120 * 3, 90))));
        }
        // two pieces of one crossing: the same stages in the same order, whichever street is the wider at each
        Network n;
        const auto cl = [&](V2d p) { n.clusters.push_back({}), n.clusters.back().c = p, n.clusters.back().signals = true; };
        cl({0, 0}), cl({34, 0}), cl({-200, 0}), cl({0, 200}), cl({0, -200}), cl({34, 200}), cl({34, -200}), cl({200, 0});
        for (std::size_t i = 2; i < 8; ++i) n.clusters[i].signals = false;
        const auto ed = [&](int p, int q, int lanes) {
            Edge e;
            e.a = p, e.b = q, e.pts = {n.clusters[static_cast<std::size_t>(p)].c, n.clusters[static_cast<std::size_t>(q)].c}, e.cut_a = e.cut_b = 8, e.cls.fwd = e.cls.back = lanes;
            for (const int c : {p, q}) n.clusters[static_cast<std::size_t>(c)].edges.push_back(static_cast<int>(n.edges.size()));
            n.edges.push_back(std::move(e));
        };
        ed(0, 1, 2), ed(2, 0, 2), ed(1, 7, 2), ed(0, 3, 1), ed(0, 4, 1), ed(1, 5, 3), ed(1, 6, 3);
        const auto one = signal_axes(n);
        const auto same = [](const std::vector<SignalAxis>& p, const std::vector<SignalAxis>& q) {
            return p.size() == q.size() && std::equal(p.begin(), p.end(), q.begin(), [](const auto& x, const auto& y) { return x.d.x == y.d.x && x.d.y == y.d.y && x.share == y.share && x.least == y.least; });
        };
        check("lights: the pieces of one crossing change together", one[0].size() == 2 && same(one[0], one[1]) && std::fabs(one[0][0].d.y) > 0.99);
        n.clusters[1].c = {80, 0}, n.edges[0].pts[1] = n.edges[2].pts[0] = {80, 0};
        check("lights: two crossings a block apart keep their own", signal_axes(n)[0].empty());
    }
    { // Budapest: a bike lane "lanes" does not count, a sidewalk on one side only, the bus lane beside the one to turn off
        const auto made = [](Tags t) {
            OsmData d;
            OWay w;
            w.id = 1, w.tags = std::move(t), w.nodes = {1, 2};
            d.nodes[1].lat = 47.5200, d.nodes[1].lon = 19.1130;
            d.nodes[2].lat = 47.5215, d.nodes[2].lon = 19.1150;
            d.ways[1] = w;
            Frame fr;
            fr.set_origin(47.52, 19.113);
            const auto n = build_network(d, fr, {{1, 2}}, 400.0, false, [](const Edge&) { return 0.0; });
            return n.edges.empty() ? Edge{} : n.edges.front();
        };
        const auto arrows = [&](const char* turns, const char* bikes) {
            return turn_lanes(made({{"highway", "secondary"}, {"name", "A"}, {"oneway", "yes"}, {"lanes", "2"}, {"turn:lanes", turns}, {"bicycle:lanes", bikes}}), false, false);
        };
        const std::vector<std::uint8_t> want{1, 2}; // the kerb's lane turns right, the other goes on
        check("lanes: arrows beside a bike lane", arrows("through|right|", "yes|yes|designated") == want);
        check("lanes: the bike lane in the middle", arrows("through||right", "yes|designated|yes") == want);
        check("lanes: arrows as ever", arrows("through|right", "") == want);
        check("lanes: too many, and no bike lane among them", arrows("left|through|right", "").empty());
        const auto one = made({{"highway", "secondary"}, {"name", "A"}, {"oneway", "yes"}, {"lanes", "2"}, {"sidewalk:left", "no"}, {"sidewalk:right", "separate"}}).cls;
        check("sidewalk: only a kerb on the side without", one.side_l_dm == 3 && one.side_r_dm >= 30);
        const auto right = made({{"highway", "secondary"}, {"name", "A"}, {"oneway", "yes"}, {"lanes", "2"}, {"sidewalk", "right"}}).cls;
        check("sidewalk: sidewalk=right", right.side_l_dm == 3 && right.side_r_dm >= 30);
        const auto plain = made({{"highway", "secondary"}, {"name", "A"}, {"oneway", "yes"}, {"lanes", "2"}}).cls;
        check("sidewalk: untold, both", plain.side_l_dm >= 30 && plain.side_r_dm >= 30);
        const auto bus = [&](const char* list) {
            return made({{"highway", "secondary"}, {"name", "A"}, {"oneway", "yes"}, {"lanes", "3"}, {"lanes:psv", "1"}, {"psv:lanes", list}}).cls.bus_f;
        };
        const auto lane = [&](const char* access, const char* psv) { return made({{"highway", "service"}, {"access", access}, {"oneway", "yes"}, {"psv", psv}}).cls.bus_lane; };
        check("terminal: a private lane the buses may use", lane("private", "yes") && !lane("private", "no") && !lane("yes", "yes"));
        check("bus lane: at the kerb", bus("yes|yes|designated") == 1);
        check("bus lane: beside the one to turn off", bus("yes|designated|yes") == 2);
        check("bus lane: by the middle", bus("designated|yes|yes") == 3);
        check("bus lane: a list without one", bus("yes|yes|yes") == 0);
        const auto hours = [&](const char* key, const char* v) {
            return made({{"highway", "secondary"}, {"name", "A"}, {"oneway", "yes"}, {"lanes", "3"}, {key, v}}).cls.bus_f;
        };
        check("bus lane: by the clock", hours("bus:lanes:conditional", "yes|yes|designated @ (07:00-10:00,16:00-19:00)") == 1);
        check("bus lane: by the clock, hours in the list", hours("bus:lanes:conditional", "yes|yes|designated @ (07:00-19:00); yes|yes|yes @ (PH)") == 1);
        check("bus lane: by the clock, second clause", hours("bus:lanes:conditional", "yes|yes|yes @ (00:00-07:00); yes|designated @ (franchised)|yes") == 2);
        check("bus lane: by the clock, open to all", hours("bus:lanes:conditional", "yes|yes|yes @ (franchised)") == 0);
        check("bus lane: by the clock, counted", hours("lanes:bus:conditional", "1 @ (08:00-10:00;17:00-19:00)") == 1);
        const auto both = made({{"highway", "secondary"}, {"name", "A"}, {"lanes", "4"}, {"lanes:backward", "2"}, {"lanes:forward", "2"}, {"psv:lanes:backward", "designated|yes"}}).cls;
        check("bus lane: against, by the middle", both.bus_b == 2 && both.bus_f == 0 && both.stem().find("_busv2") != std::string::npos);
        const auto own = bus_paths(both, false); // (from the left: against 2, along 2; sidewalks first and last)
        check("bus lane: closed to the cars, that one alone", own == std::vector<int>{0, 0, 1, 0, 0, 0});
    }
    { // the wires of trams and trolleybuses: only where the map says so
        const auto way = [](std::int64_t id, std::vector<std::int64_t> n, Tags t) {
            OWay w;
            w.id = id, w.nodes = std::move(n), w.tags = std::move(t);
            return w;
        };
        const auto town = [&](Tags west, Tags east, bool line, const char* version = "2") { // two streets one after the other, a third across them
            OsmData d;
            const auto node = [&](std::int64_t id, double x, double y) { d.nodes[id].lat = 47.5 + y / 111195.0, d.nodes[id].lon = 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295)); };
            node(1, -150, 0), node(2, 0, 0), node(3, 150, 0), node(4, 0, 150), node(5, 0, -150);
            for (auto* t : {&west, &east}) t->insert(t->begin(), {{"highway", "secondary"}, {"name", "A"}, {"lanes", "2"}});
            d.ways[1] = way(1, {1, 2}, west), d.ways[2] = way(2, {2, 3}, east), d.ways[3] = way(3, {4, 2, 5}, {{"highway", "residential"}, {"name", "B"}});
            if (line) {
                ORelation r;
                r.id = 9, r.tags = {{"type", "route"}, {"route", "trolleybus"}, {"public_transport:version", version}};
                r.members = {{'w', 1, ""}, {'w', 2, ""}};
                d.rels[9] = r;
            }
            return d;
        };
        const auto wired = [&](const OsmData& d) {
            Frame fr;
            fr.set_origin(47.5, 19.1);
            auto n = build_network(d, fr, {}, 200, false, nullptr, {}, [](V2d) { return true; });
            lay_pieces(n, [](V2d) { return 0.0; });
            return wires::trolley_streets(d, n);
        };
        check("wires: none where the map has none", wired(town({}, {}, false)).on.empty());
        const auto there = wired(town({}, {}, true)), both = wired(town({}, {}, true, "1"));
        check("wires: a line's streets, the way it goes", there.on.size() == 2 && there.through.size() == 1);
        check("wires: a line drawn once for both ways", both.on.size() == 4 && both.through.size() == 2);
        const auto battery = wired(town({}, {{"trolley_wire", "no"}}, true));
        check("wires: not where it runs without", battery.on.size() == 1 && battery.through.empty());
        const auto told = wired(town({{"trolley_wire", "yes"}}, {{"trolley_wire", "yes"}}, false));
        check("wires: a street said to have them, no line known", told.on.size() == 4 && told.through.size() == 2);
        check("wires: one side only", wired(town({{"trolley_wire", "forward"}}, {}, false)).on.size() == 1);
        check("wires: a tramway's, only if it is said", wires::tram_wired({{"railway", "tram"}, {"electrified", "contact_line"}}) && !wires::tram_wired({{"railway", "tram"}}) &&
                                                            !wires::tram_wired({{"railway", "tram"}, {"electrified", "ground-level_power_supply"}}) && !wires::tram_wired({{"railway", "rail"}, {"electrified", "contact_line"}}));
        RoadClass c;
        c.fwd = 2, c.back = 1;
        check("wires: over the kerb's lane", std::fabs(wires::lane_across(c, true, false) - 3.0) < 1e-6 && std::fabs(wires::lane_across(c, false, false) + 3.0) < 1e-6);
        check("wires: and where one drives on the left", std::fabs(wires::lane_across(c, true, true) + 3.0) < 1e-6 && std::fabs(wires::lane_across(c, false, true) - 3.0) < 1e-6);
        c.bus_f = 2;
        check("wires: over the bus lane", std::fabs(wires::lane_across(c, true, false)) < 1e-6);
        std::vector<double> h(101, wires::kContact);
        h[50] = 4.5;
        wires::lower(h, 2);
        double steep = 0;
        for (std::size_t i = 1; i < h.size(); ++i) steep = (std::max)(steep, std::fabs(h[i] - h[i - 1]) / 2);
        check("wires: down under a bridge, and gently", h[50] == 4.5 && steep < wires::kFall + 1e-9 && h[0] == wires::kContact && h[100] == wires::kContact && h[45] < 4.81);
        const auto arc = wires::bend({0, 0}, {0, 1}, {12, 12}, {1, 0});
        double off = 0;
        for (const V2d p : arc) off = (std::max)(off, std::fabs(len(p - V2d{12, 0}) - 12));
        check("wires: a turn is an arc", off < 0.1 && len(arc.front()) < 1e-9 && len(arc.back() - V2d{12, 12}) < 1e-9);
        { // no post on a crossing's asphalt, behind the kerb of its corners there is room
            const std::vector<wires::Mouth> four{{{12, 0}, {1, 0}, 4}, {{0, 12}, {0, 1}, 4}, {{-12, 0}, {-1, 0}, 4}, {{0, -12}, {0, -1}, 4}};
            const auto x = wires::between(four), t = wires::between({four[0], four[1], four[2]});
            check("wires: no post on a crossing", x.size() == 24 && wires::on(x, {0, 0}, 0.4) && wires::on(x, {4.5, 4.5}, 0.4) && wires::on(x, {3, 11}, 0.4) && wires::on(x, {-5, -5}, 0.4) && !wires::on(x, {8, 8}, 0.4) && !wires::on(x, {-9, 7}, 0.4) && !wires::on(x, {14, 6}, 0.4));
            check("wires: nor where a street ends at another", wires::on(t, {0, -3}, 0.4) && wires::on(t, {5, 5}, 0.4) && !wires::on(t, {0, -4.6}, 0.4) && wires::between({four[0]}).empty());
        }
        struct P {
            V2d p;
            double z = 0;
            double top() const { return z; }
        };
        std::vector<P> v;
        for (int i = 0; i <= 50; ++i) v.push_back({{i * 2.0, 0}, 0});
        check("wires: straight on needs two points", wires::corners(v, {}, 0.18, 0.12).size() == 2 && wires::corners(v, {20}, 0.18, 0.12).size() == 3);
        for (std::size_t i = 25; i < v.size(); ++i) v[i].z = (static_cast<double>(i) - 25) * 0.2;
        check("wires: they follow a ramp", wires::corners(v, {}, 0.18, 0.12).size() == 3);
    }
    { // a crossing level on a slope of one in five, the grid's points 9 m apart
        constexpr int N = 12;
        const double st = 9;
        std::vector<double> h(N * N), was;
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) h[static_cast<std::size_t>(y * N + x)] = 0.2 * x * st;
        was = h;
        const press::Point a{{40, 40}, 9}, b{{58, 40}, 9}, c{{58, 57}, 9}, d{{40, 57}, 9};
        std::vector<press::Point> v;
        press::points_of(a, b, c, 1.5, v), press::points_of(a, c, d, 1.5, v);
        const auto look = [&](std::size_t i, std::array<double, 4>& q, double& fu, double& fv) {
            const int x = static_cast<int>(v[i].p.x / st), y = static_cast<int>(v[i].p.y / st);
            for (int k = 0; k < 4; ++k) q[static_cast<std::size_t>(k)] = h[static_cast<std::size_t>((y + (k >> 1)) * N + x + (k & 1))];
            fu = v[i].p.x / st - x, fv = v[i].p.y / st - y;
            return true;
        };
        const auto lower = [&](std::size_t i, int k, double by) {
            h[static_cast<std::size_t>((static_cast<int>(v[i].p.y / st) + (k >> 1)) * N + static_cast<int>(v[i].p.x / st) + (k & 1))] -= by;
        };
        const int first = press::pass(v, look, lower);
        int left = first;
        for (int n = 1; n < press::kPasses && left; ++n) left = press::pass(v, look, lower);
        double over = -1e9, up = -1e9, deep = 1e9;
        for (std::size_t i = 0; i < v.size(); ++i) {
            std::array<double, 4> q{};
            double fu = 0, fv = 0;
            (void)look(i, q, fu, fv);
            over = (std::max)(over, press::surface(q, fu, fv).z - v[i].z);
        }
        bool same = true;
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                const auto k = static_cast<std::size_t>(y * N + x);
                up = (std::max)(up, h[k] - was[k]), deep = (std::min)(deep, h[k]);
                if (x < 4 || x > 7 || y < 4 || y > 7) same = same && h[k] == was[k];
            }
        { // a tile from a harbour (its south corners) up to a brook: a street at 7 m in the middle, and a level lake beside
            std::vector<double> c{0, 0, 60, 40, 5, 5, 5, 5};
            std::vector<SheetPoint> dry(3);
            dry[0].c = dry[1].c = {0, 1, 2, 3}, dry[2].c = {4, 5, 6, 7};
            dry[0].u = dry[0].v = 0.5, dry[0].z = 7;
            dry[1].u = 0.2, dry[1].v = 0.2, dry[1].z = 4;
            dry[2].u = dry[2].v = 0.5, dry[2].z = 3;
            const bool did = press::sheets_under(c, std::vector<char>(8, 0), dry);
            const double mid = (c[0] + c[1] + c[2] + c[3]) / 4, low = (0.64 * c[0] + 0.16 * c[1] + 0.16 * c[2] + 0.04 * c[3]);
            check("water: no sheet over a street under the hill", did && mid < 7.02 && mid > 2 && low < 4.02);
            check("water: the harbour and a level lake stay", c[0] == 0 && c[1] == 0 && c[4] == 5 && c[7] == 5);
            std::vector<double> held{0, 0, 60, 40, 5, 5, 5, 5};
            (void)press::sheets_under(held, {0, 0, 1, 1, 0, 0, 0, 0}, dry);
            check("water: what the map has already stays", held[2] == 60 && held[3] == 40);
            check("water: one told to be over a street still", press::sheet_over(held, dry[0]) > 1 && press::sheet_over(c, dry[0]) < 0.02);
        }
        { // a street over two tracks that lie on a bank a metre over the land
            const auto land = [](V2d p) { return 10 + (std::fabs(p.x) < 12 ? 1.0 : 0.0) + p.y * 0.002; };
            const std::vector<std::vector<V2d>> rails{{{-2, -300}, {-2, 300}}, {{2, -300}, {2, 300}}}, streets{{{-100, 5}, {100, 5}}, {{20, -300}, {20, 300}}};
            const auto pins = raillevel::pins_of(streets, rails, land);
            check("level crossing: one place for each track, none for the street beside them", pins.size() == 2 && std::fabs(pins[0].z - pins[1].z) < 1e-9 && std::fabs(pins[0].z - raillevel::kSunk - 11.01) < 0.01);
            const auto z = raillevel::ground_at(pins, land);
            double worst = 0;
            for (double x = -7; x <= 7; x += 0.5) worst = (std::max)(worst, std::fabs(z({x, 5}) - pins[0].z));
            check("level crossing: flat over both tracks at their height", worst < 0.02);
            check("level crossing: the land farther on", std::fabs(z({60, 5}) - 10.01) < 1e-9 && std::fabs(z({0, 100}) - land({0, 100})) < 1e-9);
            std::vector<double> bank(120, 10.0); // (points 4 m apart: a bank 6 m high, and a bridge of its own farther on)
            for (int k = 20; k < 24; ++k) bank[static_cast<std::size_t>(k)] = 16;
            std::vector<bool> held(120);
            for (int k = 105; k < 110; ++k) bank[static_cast<std::size_t>(k)] = 15, held[static_cast<std::size_t>(k)] = true;
            const auto down = raillevel::cut_through(bank, 4, held);
            check("railway: through a bank, not over it", down[21] > 5.5 && down[10] == 0 && down[107] == 0);
            std::vector<double> soil(60, 10.0);
            for (int k = 20; k < 24; ++k) soil[static_cast<std::size_t>(k)] = 16;
            const auto yard = raillevel::yard_track(soil, 4, {{22, 16.0}, {45, 10.4}});
            double climb = 0;
            for (std::size_t k = 1; k < yard.size(); ++k) climb = (std::max)(climb, std::fabs(yard[k] - yard[k - 1]) / 4);
            check("railway: a yard's track, level with the street it crosses, not with a bridge's end beside it", std::fabs(yard[45] - 10.4) < 1e-6 && yard[22] < 10.8 && climb < 0.05 && yard[0] == 10);
        }
        { // stands round a loop no street of which is long enough
            const std::vector<yards::Way> w{{{{0, 0}, {0, 20}}, true}, {{{30, 0}, {30, 20}}, false, 3.2}};
            const auto a = yards::stand_at(w, {-4, 10}, true), b = yards::stand_at(w, {1, 10}, true), c = yards::stand_at(w, {34, 10}, true), e = yards::stand_at(w, {34, 10}, false);
            check("bus station: a stand faces as its way goes", a && a->d.y > 0.99 && len(a->post - V2d{-4, 10}) < 0.01 && len(a->bus - V2d{0, 10}) < 0.01);
            check("bus station: no post on the asphalt", b && b->post.x > 2.1 && b->d.y > 0.99);
            check("bus station: on a way for both, by the side it is on", c && e && c->d.y < -0.99 && e->d.y > 0.99);
            check("bus station: none far from any", !yards::stand_at(w, {15, 10}, true));
            check("bus station: the ways only buses take", yards::buses_only({{"highway", "service"}, {"access", "no"}, {"bus", "yes"}}) && yards::buses_only({{"highway", "service"}, {"psv", "designated"}}) &&
                                                               !yards::buses_only({{"highway", "primary"}, {"bus", "yes"}}) && !yards::buses_only({{"highway", "footway"}, {"access", "no"}, {"bus", "yes"}}));
        }
        {
            OsmData d;
            const double la[] = {0, 0, 0.0003, 0.0003, 0.0006, 0.0006}, lo[] = {0, 0.0004, 0.0004, 0, 0.0004, 0};
            for (int k = 0; k < 6; ++k) d.nodes[k + 1].lat = la[k], d.nodes[k + 1].lon = lo[k];
            d.ways[1].nodes = {1, 2, 3, 4, 1}, d.ways[1].tags = {{"building", "train_station"}};
            d.ways[2].nodes = {4, 3, 5, 6, 4}, d.ways[2].tags = {{"building", "yes"}};
            d.ways[3].nodes = {4, 3, 5, 6, 4}, d.ways[3].tags = {{"building", "yes"}, {"shop", "yes"}};
            check("station: the hall behind it is the station's too, a shop there is not", station_halls(d) == 1 && tag(d.ways[2].tags, "building") == "train_station" && tag(d.ways[3].tags, "building") == "yes");
            const std::vector<std::array<V2d, 3>> two{{V2d{0, 0}, V2d{4, 0}, V2d{4, 4}}, {V2d{0, -4}, V2d{4, -4}, V2d{4, 0.4}}};
            check("a deck's crossing: a parapet at its edge, none where its lanes meet", hung::paved_beyond(two, {3, 0}, {4, 0}) && !hung::paved_beyond(two, {4, 0}, {4, 4}));
            {
                std::vector<Edge> e(5);
                for (auto& q : e) q.tags = {{"name", "A"}}, q.highway = "residential", q.length = 100;
                e[1].measured = 7, e[2].measured = 7.5, e[3].tags = {{"name", "A"}, {"lanes", "2"}}, e[4].tags = {{"name", "B"}}, e[4].measured = 9;
                const int n = one_width(e);
                std::vector<Edge> few(4);
                for (auto& q : few) q.tags = {{"name", "C"}}, q.highway = "residential", q.length = 100;
                few[0].measured = 7;
                one_width(few);
                check("streets: one measured width for all the blocks, none when too little of it was seen", n == 2 && e[0].measured == 7 && e[1].measured == 7 && e[2].measured == 7 && e[3].measured == 0 && e[4].measured == 9 && few[0].measured == 0);
            }
            { // a terminal's loop, and a busway in the middle of an avenue
                OsmData d;
                const auto node = [&](std::int64_t id, double x, double y) { ONode n; n.lat = y / 110574.0, n.lon = x / 111320.0; d.nodes[id] = n; };
                node(1, 0, 0), node(2, 60, 0), node(3, 80, 15), node(4, 60, 30), node(5, 0, 30), node(6, 30, 4), node(11, 0, 500), node(12, 300, 500), node(13, 600, 500), node(14, 150, 504);
                d.nodes[6].tags = d.nodes[14].tags = {{"highway", "bus_stop"}};
                const auto way = [&](std::int64_t id, std::vector<std::int64_t> n) { OWay w; w.id = id, w.nodes = std::move(n), w.tags = {{"highway", "service"}, {"access", "no"}, {"psv", "yes"}, {"oneway", "yes"}}; d.ways[id] = w; };
                way(1, {1, 2, 3}), way(2, {3, 4, 5}), way(3, {11, 12, 13});
                check("bus terminals: two lanes round their loop, one on a busway", bus_yards(d) == 2 && tag(d.ways[1].tags, "lanes") == "2" && tag(d.ways[2].tags, "lanes") == "2" && tag(d.ways[3].tags, "lanes").empty());
            }
            { // a street that goes straight, round a bend of 15 m, and straight on
                std::vector<V2d> p{{0, -60}, {0, -30}, {0, 0}};
                for (int k = 1; k <= 12; ++k) p.push_back({15 - 15 * std::cos(k * 0.1309), 15 * std::sin(k * 0.1309)});
                p.push_back({45, 15}), p.push_back({75, 15});
                RoadClass c;
                const auto b = broad_bends(p, c);
                const auto wide = b.empty() ? c : round_bend(c, b[0].dm);
                check("streets: broader round a tight bend, and none nearer the houses", b.size() == 1 && b[0].from > 50 && b[0].from < 66 && b[0].to < 92 && wide.lane_dm >= 45 && std::fabs(wide.half() - c.half()) < 0.06);
                check("streets: no broader where a bus gets round as it is", broad_bends({{0, 0}, {50, 0}, {100, 0}}, c).empty() && bend_extra(c, 100) == 0);
            }
            { // a hairpin of 14 m whose points are a few centimetres off
                std::vector<V2d> p{{0, -40}, {0, -20}, {0, 0}};
                const double off_[12] = {0.08, -0.07, 0.05, 0.09, -0.08, 0.02, -0.06, 0.08, 0.04, -0.09, 0.06, 0};
                const double at[12] = {0.2, 0.52, 0.7, 1.05, 1.2, 1.5, 1.85, 2.0, 2.35, 2.6, 2.8, 3.14159};
                for (int k = 0; k < 12; ++k) p.push_back({14 - (14 + off_[k]) * std::cos(at[k]), (14 + off_[k]) * std::sin(at[k])});
                p.push_back({28, -20}), p.push_back({28, -40});
                const auto end_of = [](const omsi::routegen::Arc& x, double l, V2d* way_) { // (r > 0 to the right)
                    const double t = x.r == 0 ? 0 : -l / x.r, c = std::cos(t), n = std::sin(t);
                    *way_ = {x.d.x * c - x.d.y * n, x.d.x * n + x.d.y * c};
                    if (x.r == 0) return x.p + x.d * l;
                    const V2d o = x.p + V2d{x.d.y, -x.d.x} * x.r;
                    return o - V2d{way_->y, -way_->x} * x.r;
                };
                double least = 1e9, all = 0, kink = 0;
                V2d end{}, way{0, 1};
                const auto v = fit_arcs(p, 0.12);
                for (const auto& a : v) {
                    if (a.r != 0) least = (std::min)(least, std::fabs(a.r));
                    kink = (std::max)(kink, len(a.d - way)), end = end_of(a, a.len, &way), all += a.len;
                }
                check("bends: as even as the road is, no sharp bit in the middle", least > 11 && kink < 0.03 && len(end - V2d{28, -40}) < 0.05 && all > 120 && all < 128);
            }
            { // a road up a hill: 90 m, a hairpin of 5 m the map cuts in two in its middle, 90 m back
                OsmData d;
                Frame f;
                f.set_origin(44.096, 9.78);
                const auto put = [&](std::int64_t id, double x, double y) { auto& n = d.nodes[id]; n.lat = 44.096 + y / 111195.0, n.lon = 9.78 + x / (111195.0 * std::cos(44.096 * 0.017453292519943295)); };
                put(1, 0, -90), put(2, 0, -45), put(3, 0, 0), put(4, 1.5, 3.5), put(5, 5, 5), put(6, 8.5, 3.5), put(7, 10, 0), put(8, 10, -45), put(9, 10, -90);
                for (const auto& [id, nodes] : std::vector<std::pair<std::int64_t, std::vector<std::int64_t>>>{{1, {1, 2, 3, 4, 5}}, {2, {5, 6, 7, 8, 9}}}) {
                    OWay w;
                    w.id = id, w.nodes = nodes, w.tags = {{"highway", "tertiary"}, {"name", id == 1 ? "Via A" : "Via B"}};
                    d.ways[id] = std::move(w);
                }
                auto n = build_network(d, f, {}, 100, false, nullptr, {}, [](V2d) { return true; });
                lay_pieces(n, [](V2d) { return 0.0; });
                double least = 1e9, gap = 0;
                int lane = 0, slim = 99;
                for (const auto& e : n.edges) {
                    for (const auto& p : e.pieces) if (p.radius != 0) least = (std::min)(least, std::fabs(static_cast<double>(p.radius)));
                    lane = (std::max)(lane, static_cast<int>(e.cls.lane_dm)), slim = (std::min)(slim, static_cast<int>(e.cls.lane_dm));
                    for (const auto& o : n.edges) if (&o != &e && (e.osm.back() == o.osm.front())) gap = (std::max)(gap, len(e.pts.back() - o.pts.front()));
                }
                std::printf("   hairpin: least radius %.2f, lanes %d to %d dm, %d edges, gap %.3f\n", least, slim, lane, static_cast<int>(n.edges.size()), gap);
                check("bends: a hairpin the map cuts in two is opened and broadened as one", least > 7 && lane >= 45 && gap < 0.02);
            }
            { // a lane for both ways beside a one-way street, 3.8 m between their middles
                OsmData d;
                Frame f;
                f.set_origin(54.57, -1.24);
                const auto put = [&](std::int64_t id, double x, double y) { auto& n = d.nodes[id]; n.lat = 54.57 + y / 111195.0, n.lon = -1.24 + x / (111195.0 * std::cos(54.57 * 0.017453292519943295)); };
                put(1, 0, -100), put(2, 0, 0), put(3, 0, 100), put(4, 3.8, -100), put(5, 3.8, 0), put(6, 3.8, 100);
                OWay a, b;
                a.id = 1, a.nodes = {1, 2, 3}, a.tags = {{"highway", "residential"}, {"name", "Drive"}, {"lanes", "1"}};
                b.id = 2, b.nodes = {4, 5, 6}, b.tags = {{"highway", "unclassified"}, {"name", "Street"}, {"lanes", "1"}, {"oneway", "yes"}};
                d.ways[1] = a, d.ways[2] = b;
                const auto n = build_network(d, f, {}, 200, true, nullptr, {}, [](V2d) { return true; });
                double wide = 0, slim = 9;
                for (const auto& e : n.edges) { wide += e.cls.road_half(); if (!e.oneway) slim = e.cls.road_half(); }
                std::printf("   beside: %d streets, halves %.2f m together\n", static_cast<int>(n.edges.size()), wide);
                check("streets: one lane for both ways gives way to the street beside it", n.edges.size() == 2 && slim < 2.1);
            }
            { // what stands in a yard: each has a model, no bigger than the place looked for, and the wheels on the ground
                bool ok = true;
                for (const auto& [kind, high, size, size2] : std::vector<std::tuple<const char*, double, double, double>>{{"truck", 4, 16, 0}, {"truck", 4, 16, 1}, {"truck", 4, 16, 2}, {"ambulance", 3, 6, 0}, {"tollbooth", 2.5, 1.5, 0}, {"ship", 12, 40, 0}}) {
                    decor::Mark k;
                    k.kind = kind, k.high = high, k.size = size, k.size2 = size2;
                    omsi::o3d::WritableMesh m;
                    decor::draw(m, k, {0, 0, 0}, {0, 1});
                    double top = -9, side = 0, along = 0;
                    for (const auto& v : m.vertices) top = (std::max)(top, static_cast<double>(v.position[2])), side = (std::max)(side, std::fabs(static_cast<double>(v.position[0]))), along = (std::max)(along, std::fabs(static_cast<double>(v.position[1])));
                    const bool ship = std::string(kind) == "ship", booth = std::string(kind) == "tollbooth";
                    const bool good = m.triangles.size() >= 40 && top > 1.5 && top <= high + 1.5 && side <= (ship ? 7.5 : 1.7) && along <= (booth ? 2.7 : size / 2 + 0.5);
                    if (!good) std::printf("   %s: %zu triangles, %.2f high, %.2f x %.2f\n", kind, m.triangles.size(), top, side, along);
                    ok = ok && good;
                }
                check("yards: a truck, an ambulance, a toll's cabin and a ship keep to their place", ok);
            }
            const auto river = [](V2d p) { return p.y > 6; };
            check("outlines: a strip along the water is no building, a house there is", quay_strip({{0, 0}, {30, 0}, {30, 4}, {0, 4}}, river) && !quay_strip({{0, 0}, {12, 0}, {12, 9}, {0, 9}}, river) && !quay_strip({{0, -30}, {30, -30}, {30, -26}, {0, -26}}, river));
        }
        check("bus station: its building is known by its name", places::is_bus_hall({{"building", "transportation"}, {"name", "Middlesbrough Bus Station"}}) && places::is_bus_hall({{"building", "roof"}, {"amenity", "bus_station"}}));
        check("bus station: no roof on columns for a car park over it, nor for a shop", !places::is_bus_hall({{"building", "transportation"}, {"name", "Broad Marsh Bus Station and Car Park"}, {"building:levels", "7"}}) &&
                                                                                            !places::is_bus_hall({{"building", "retail"}, {"name", "Bus Station Cafe"}}) && !places::is_bus_hall({{"amenity", "bus_station"}}));
        { // a forecourt's road that leaves a street and comes back to it: what lies between is shut in, the rest of the land is not
            const auto off = [](V2d p) { // a street 8 m wide along x, and a road 4 m wide in a half circle of 15 m over it
                const double street = std::fabs(p.y) - 4, ring = p.y > 0 ? std::fabs(len(p) - 15) - 2 : 1e9;
                return static_cast<float>((std::min)(street, ring));
            };
            const auto grid = [&](double lo, double hi, double st) {
                isles::Grid g;
                g.o = {lo, lo}, g.st = st, g.w = g.h = static_cast<int>((hi - lo) / st) + 1;
                for (int y = 0; y < g.h; ++y)
                    for (int x = 0; x < g.w; ++x) g.f.push_back(off(g.p(x, y)));
                return g;
            };
            const auto v = isles::shut_in(grid(-40, 40, isles::kCoarse));
            check("island: the one between a street and its side road", v.size() == 1 && std::fabs(v[0].c.x) < 0.5 && v[0].c.y > 6 && v[0].c.y < 10);
            const auto pl = isles::plate_of(grid(-20, 20, isles::kFine), {0, 8}, [](V2d p) { return 2 + p.x * 0.05; });
            const double whole = 13.05 * 13.05 * std::acos(3.95 / 13.05) - 3.95 * std::sqrt(13.05 * 13.05 - 3.95 * 3.95); // (the circle's segment)
            double low = 1e9, worst = 0, open = 0, rim = 0;
            for (const auto& t : pl.top) {
                low = (std::min)(low, cross(t[1].p - t[0].p, t[2].p - t[0].p));
                for (const auto& q : t) worst = (std::max)(worst, std::fabs(q.z - 2 - q.p.x * 0.05));
            }
            for (const auto& r : pl.rim) {
                rim += len(r[1].p - r[0].p);
                const V2d out = right_of(norm(r[1].p - r[0].p)), m = (r[0].p + r[1].p) * 0.5;
                if (off(m + out * 0.4) > off(m - out * 0.4)) ++open;
                worst = (std::max)(worst, std::fabs(off(m) + 0.05) > 0.12 && len(m) > 0 && std::fabs(off(m) + 0.05) > 0.3 ? 9.0 : 0.0);
            }
            const double turn = std::acos(3.95 / 13.05) * 2 * 13.05 + 2 * std::sqrt(13.05 * 13.05 - 3.95 * 3.95);
            check("island: its plate fills it", std::fabs(pl.area - whole) < whole * 0.02 && low > 0);
            check("island: level with what is round it", worst < 0.03 && pl.steep < 0.06);
            check("island: a kerb all round, looking out", std::fabs(rim - turn) < turn * 0.03 && open == 0);
            check("island: none where the land goes on", isles::plate_of(grid(-20, 20, isles::kFine), {0, -10}, [](V2d) { return 0.0; }).top.empty());
        }
        check("ground: none over a crossing on a slope", first > 0 && over < 0.03);
        check("ground: only its own squares go down, and no pit", same && up <= 0 && deep > -1e-9 && h[4 * N + 4] > 5.5);
        const auto s = press::surface({0, 1, 2, 3}, 0.25, 0.5);
        const auto by = press::shares(s, 0.4);
        double down = 0;
        for (std::size_t i = 0; i < 4; ++i) down += by[i] * s.w[i];
        check("ground: a square's height, and lowered by what it takes", std::fabs(s.z - 1.25) < 1e-9 && std::fabs(down - 0.4) < 1e-9);
    }
    { // a spline pack made here, as Hong Kong's are: halves of dual carriageways, one two-way street, a flyover, a sidewalk
        const auto root = std::filesystem::temp_directory_path() / "feditor_pack_test";
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
        const auto dir = root / "Splines" / "prueba_hk";
        std::filesystem::create_directories(dir / "texture", ec);
        const auto grey = [&](const char* name, std::uint8_t r, std::uint8_t g, std::uint8_t b, int line) { // 32 x 32, its first columns white
            std::ofstream o(dir / "texture" / name, std::ios::binary);
            const std::uint8_t h[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 32, 0, 24, 0};
            o.write(reinterpret_cast<const char*>(h), 18);
            for (int i = 0; i < 1024; ++i) {
                const char px[3] = {static_cast<char>(i % 32 < line ? 230 : b), static_cast<char>(i % 32 < line ? 230 : g), static_cast<char>(i % 32 < line ? 230 : r)};
                o.write(px, 3);
            }
        };
        grey("a.tga", 90, 90, 90, 0), grey("c.tga", 90, 90, 90, 1), grey("rojo.tga", 150, 60, 60, 0), grey("vereda.tga", 120, 100, 100, 0);
        const auto piece = [&](const char* name, const std::vector<int>& ways, double lane, double from, const char* first) {
            omsi::spline::SplineDefinition d;
            d.textures = {first, "c.tga"}, d.texture_alpha = {0, 0};
            for (std::size_t i = 0; i < ways.size(); ++i) {
                const float x0 = static_cast<float>(from + lane * static_cast<double>(i)), x1 = static_cast<float>(x0 + lane);
                d.profiles.push_back({{x0, 0.1f, 0.f, 0.167f, i ? 1 : 0}, {x1, 0.1f, 1.f, 0.167f, i ? 1 : 0}});
                d.profile_comments.emplace_back();
                omsi::spline::SliPath p;
                p.typ = 0, p.lateral = (x0 + x1) / 2, p.height = 0.1f, p.width = 2.5f, p.direction = ways[i];
                d.paths.push_back(p);
            }
            omsi::spline::write_sli(d, dir / name);
        };
        piece("2lanes.sli", {0, 1}, 3.5, 0, "a.tga"), piece("2lanes_wide.sli", {0, 1}, 5.5, 0, "a.tga");
        piece("2lanes_half.sli", {0, 0}, 3.5, 7, "a.tga"), piece("3lanes_half.sli", {0, 0, 0}, 3.5, 3.5, "a.tga"), piece("3lanes_flyover.sli", {0, 0, 0}, 3.5, 0, "a.tga");
        {
            omsi::spline::SplineDefinition d;
            d.textures = {"vereda.tga"}, d.texture_alpha = {0};
            d.profiles.push_back({{-4.f, 0.25f, 0.f, 0.2f, 0}, {-0.15f, 0.25f, 0.94f, 0.2f, 0}});
            d.profile_comments.emplace_back();
            omsi::spline::SliPath p;
            p.typ = 1, p.lateral = -2.f, p.height = 0.25f, p.width = 1.2f, p.direction = 2;
            d.paths.push_back(p);
            omsi::spline::write_sli(d, dir / "vereda.sli");
        }
        const auto pack = SplinePack::read(root, "prueba_hk");
        check("pack: read", pack && pack->size() == 5);
        if (pack) {
            const auto name = [](const PackFit& f, std::size_t k) { return k < f.parts.size() ? f.parts[k].s->file.stem().string() : std::string("-"); };
            check("pack: two ways, by the width of a lane", name(pack->like({{0, 1}, 3.3}), 0) == "2lanes" && name(pack->like({{0, 1}, 5.0}), 0) == "2lanes_wide");
            const auto right = pack->like({{1, 0}, 3.3});
            check("pack: the same street where one drives on the right", right.parts.size() == 1 && right.parts[0].mirror);
            const auto back = pack->like({{1, 1}, 3.5});
            check("pack: one way, against", name(back, 0) == "2lanes_half" && back.parts[0].round);
            check("pack: a street, a motorway", name(pack->like({{0, 0, 0}, 3.5, 0, 0, 1}), 0) == "3lanes_half" && name(pack->like({{0, 0, 0}, 3.5, 0, 0, 3}), 0) == "3lanes_flyover");
            const auto five = pack->like({{0, 0, 0, 1, 1}, 3.5, 0, 0, 2});
            check("pack: a half for each way", five.parts.size() == 2 && name(five, 0) == "3lanes_half" && name(five, 1) == "2lanes_half" && !five.parts[0].round && five.parts[1].round && five.parts[1].first == 3);
            const auto four = pack->like({{0, 0, 0, 0}, 3.5, 0, 0, 1});
            check("pack: one lane more in the middle", four.parts.size() == 1 && four.parts[0].lanes == std::vector<int>({0, 1, 1, 2}));
            check("pack: none so wide, none", !pack->like({{0, 1}, 9.0}).ok() && !pack->like({{}, 3.0}).ok());
            { // a second one, asked where the first has nothing
                const auto other = root / "Splines" / "prueba_2";
                std::filesystem::create_directories(other, ec);
                std::filesystem::copy(dir / "texture", other / "texture", ec);
                piece("anchas.sli", {0, 1}, 9, 0, "a.tga"), piece("angostas.sli", {0, 1}, 3.3, 0, "a.tga");
                for (const char* f : {"anchas.sli", "angostas.sli"}) std::filesystem::rename(dir / f, other / f, ec);
                const auto both = SplinePack::read(root, "prueba_hk|no_esta|prueba_2"), turned = SplinePack::read(root, "prueba_2|prueba_hk");
                int dots = 0;
                check("pack: two of them, in order", both && turned && name(both->like({{0, 1}, 3.3}), 0) == "2lanes" && name(both->like({{0, 1}, 9.0}), 0) == "anchas" && name(turned->like({{0, 1}, 3.3}), 0) == "angostas" &&
                                                                   turned->draw_walk(3.2, 8, [&](int, int, Rgb) { ++dots; }) && dots == 64);
            }
            // its lines on our lanes' edges, parked cars beside them or not
            const PackWant want{{0, 0, 0}, 3.0, 2.2, 0, 1};
            constexpr int W = 560;
            std::vector<float> seen(W, 0.f);
            const bool drawn = SplinePack::draw(pack->like(want), want, 24, W, 8, [&](int x, int, Rgb c, float a) { seen[static_cast<std::size_t>(x)] += (c.r - seen[static_cast<std::size_t>(x)]) * a; });
            const auto at = [&](double m) { return seen[static_cast<std::size_t>(m / want.width() * W)]; };
            check("pack: all of our width", drawn && std::all_of(seen.begin(), seen.end(), [](float v) { return v > 80; }));
            check("pack: lines where our lanes meet", at(5.24) > 180 && at(8.24) > 180 && at(1.0) < 100 && at(3.7) < 100 && at(6.7) < 100);
            int n = 0;
            float red = 0;
            check("pack: its sidewalk", pack->draw_walk(3.2, 64, [&](int, int, Rgb c) { ++n, red += c.r; }) && n == 64 * 64 && std::fabs(red / n - 120) < 1);
            // the street itself is the same with a pack or without one: no step where two of them meet
            RoadClass c;
            c.fwd = 3, c.back = 2, c.lane_dm = 33, c.rank = 2, c.side_l_dm = c.side_r_dm = 30;
            Palette plain, packed;
            packed.pack = pack;
            // (how often the picture repeats, a point's last number, is each one's own)
            const auto text = [](const std::filesystem::path& f) {
                std::ifstream in(f);
                std::string all, line;
                for (int after = 9; std::getline(in, line); ++after) {
                    if (line.find("[profilepnt]") != std::string::npos) after = 0;
                    if (after != 4) all += line + '\n';
                }
                return all;
            };
            const bool wrote = write_road(root / "x", c, {0, 1}, plain, true) && write_road(root / "y", c, {0, 1}, packed, true);
            const std::string file = c.stem() + ".sli", deck = c.stem() + "_puente.sli";
            check("pack: as wide and as high as ours", wrote && !text(root / "x" / file).empty() && text(root / "x" / file) == text(root / "y" / file) && text(root / "x" / deck) == text(root / "y" / deck));
        }
        // a terminal's bays
        check("bays: in the order one counts", bay_before("2", "10") && !bay_before("10", "2") && bay_before("3a", "3b") && bay_before("9", "A") && !bay_before("4", "4"));
        check("bays: the nearest places, along the street", seat_bays(3, {-40, 0, 16, 32}) == std::vector<int>({1, 2, 3}) && seat_bays(2, {40, 0, -16}) == std::vector<int>({2, 1}));
        check("bays: neighbours share where there is no room", seat_bays(5, {0, 16}) == std::vector<int>({0, 0, 0, 1, 1}) && seat_bays(2, {}).empty());
        {
            const std::map<std::string, std::string> have{{bay_key("E2", "Lucca", "Verdi"), "1"}};
            const auto n = number_bays({{"E1", "Pisa", "Verdi", 0, 0}, {"E2", "Lucca", "Verdi", 5, 0}, {"E1", "Pisa", "Verdi", 0, 0}, {"E3", "Barga", "Verdi", 0, 9}, {"E9", "Barga", "Altra", 0, 0}, {"E7", "Barga", "Verdi", 900, 0}}, have);
            check("bays: a number each, the written ones kept", n.size() == 2 && n.at(bay_key("E1", "Pisa", "Verdi")) == "2" && n.at(bay_key("E3", "Barga", "Verdi")) == "3");
        }
        // Hong Kong's own: yellow at the kerb, the words, the railings
        const auto st = street_style("hk", 22.3193, 114.1694, 0, {});
        check("hong kong: its lines", st && st->cc == "HK" && st->paint.kerb_yellow == 2 && !st->paint.bus_red && std::string(st->paint.bus_far) == "BUS");
        if (st) {
            const auto yellow = [&](const char* cc, int rank, int side = 30) { // rows across with yellow in the first 0.6 m: how many separate lines
                Palette pal;
                pal.style = street_style(cc, 22.3193, 114.1694, 0, {});
                RoadClass c;
                c.fwd = 1, c.back = 1, c.lane_dm = 35, c.rank = rank, c.side_l_dm = c.side_r_dm = side, c.tone = 0;
                write_road(root / cc, c, {0}, pal, true);
                std::ifstream in(root / cc / "texture" / (c.road_stem() + ".dds"), std::ios::binary);
                std::string b{std::istreambuf_iterator<char>(in), {}};
                if (b.size() < 128) return -1;
                const int w = *reinterpret_cast<const int*>(&b[16]);
                int lines = 0;
                bool on = false;
                for (int x = 0; x < static_cast<int>(0.6 / 7.0 * w); x += 4) { // (DXT1: the lighter of each block's two colours)
                    const auto* q = reinterpret_cast<const std::uint8_t*>(&b[128 + static_cast<std::size_t>(40 * (w / 4) + x / 4) * 8]);
                    const int v = (std::max)(q[0] | q[1] << 8, q[2] | q[3] << 8), r = (v >> 11) * 8, bl = (v & 31) * 8;
                    const bool lit = r > 130 && r - bl > 45;
                    lines += lit && !on, on = lit;
                }
                return lines;
            };
            check("hong kong: two yellow lines at a busy kerb, one at a quiet one, none elsewhere", yellow("hk", 1) >= 1 && yellow("hk", 0) >= 1 && yellow("ar", 1) == 0);
            check("hong kong: the picture a street without a sidewalk shares has them too", yellow("hk", 1, 0) == yellow("hk", 1));
        }
        check("hong kong: look right on both kerbs of a two-way street", look_right(-1, false) && look_right(1, true));
        check("hong kong: a one-way street, right and left", look_right(-1, false) && !look_right(1, false) && !look_right(-1, true));
        const auto rails = rail_panels(60, {{20, 40}});
        bool clear = !rails.empty();
        for (const auto& p : rails) clear = clear && p.at - p.length / 2 >= 2.999 && p.at + p.length / 2 <= 57.001 && (p.at + p.length / 2 <= 20.001 || p.at - p.length / 2 >= 39.999);
        check("hong kong: railings open at the stop and the crossings", clear && rails.size() == 4 && rail_panels(9, {}).empty());
        check("hong kong: its objects", write_hong_kong_scos(root / "hk") && std::filesystem::exists(root / "hk" / (std::string(kLookRight) + ".sco"), ec) && std::filesystem::file_size(root / "hk" / "texture" / "f4_mira_der.tga", ec) == 18 + 512 * 216 * 4);
        if (!std::getenv("KEEP_PACK")) std::filesystem::remove_all(root, ec);
    }
    { // an object's path, however the game's folder is written
        const auto low = [](std::string s) {
            for (char& ch : s) ch = ch == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        const std::string want = "sceneryobjects\\trees\\a.sco";
        check("list: the same root", low(object_path("C:\\OMSI 2", "C:\\OMSI 2\\Sceneryobjects\\Trees\\a.sco")) == want);
        check("list: the root in other letters", low(object_path("c:/omsi 2/", "C:\\OMSI 2\\Sceneryobjects\\Trees\\a.sco")) == want);
        check("list: by another drive", low(object_path("D:\\link", "C:\\OMSI 2\\Sceneryobjects\\Trees\\a.sco")) == want);
    }
    { // a picture out of memory: 2 x 1, red and blue
        const std::vector<std::uint8_t> bmp{'B', 'M', 62, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
                                            40, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0,
                                            8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                            0, 0, 255, 255, 0, 0, 0, 0};
        const Image im = load_image(bmp);
        check("picture: from memory", im.ok() && im.w == 2 && im.h == 1 && im.at(0, 0).r > 250 && im.at(1, 0).b > 250);
        check("picture: rubbish is none", !load_image(std::vector<std::uint8_t>{1, 2, 3}).ok());
    }
    std::printf("%d failed\n", bad);
    for (const auto& [name, part] : kParts) part(check);
    return bad ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc >= 2 && !std::strcmp(argv[1], "selftest")) return self_test(argc > 2 ? argv[2] : "");
    if (argc >= 4 && !std::strcmp(argv[1], "times")) { // <zip> <line>: the departures of each of its ways
        std::string err;
        const auto v = search_gtfs(argv[2], argv[3], err);
        std::vector<std::string> t;
        for (const auto& l : v) t.push_back(l.gtfs_shape);
        const auto m = gtfs_times(argv[2], t);
        for (const auto& l : v) {
            const auto i = m.find(l.gtfs_shape);
            std::printf("%s | %s -> %s\n", l.name.c_str(), l.from.c_str(), l.to.c_str());
            if (i == m.end()) continue;
            std::printf("  %s..%s\n", i->second.from.c_str(), i->second.to.c_str());
            for (const int k : day_kinds({&i->second})) {
                std::string s;
                int n = 0;
                for (const auto& d : i->second.v)
                    if (d.days & k) {
                        char b[24];
                        std::snprintf(b, sizeof(b), " %02d:%02d+%d", d.at / 3600, d.at / 60 % 60, d.run / 60);
                        if (++n <= 400) s += b;
                    }
                std::printf("  days %02x: %d departures:%s\n", k, n, s.c_str());
            }
        }
        return 0;
    }
    if (argc >= 6 && !std::strcmp(argv[1], "own")) return own_test(argc, argv);
    if (argc >= 3 && !std::strcmp(argv[1], "bays")) { // <file>: photos with the answer they had where the network was made | <lat> <lon> <dir> <cache>
        if (argc >= 6) {
            BaySpot s;
            s.lat = std::atof(argv[2]), s.lon = std::atof(argv[3]), s.dir = std::atoi(argv[4]), s.away = argc > 6 ? std::atof(argv[6]) : -1;
            const bool ok = look_at_bay(s, argv[5], false);
            return std::printf("%d %.3f\n", ok, s.score), !ok;
        }
        std::ifstream f(argv[2], std::ios::binary);
        std::int32_t n = 0;
        f.read(reinterpret_cast<char*>(&n), 4);
        double worst = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n && f; ++i) {
            std::vector<std::uint8_t> p(288 * 120 * 3);
            float want = 0;
            f.read(reinterpret_cast<char*>(p.data()), static_cast<std::streamsize>(p.size())), f.read(reinterpret_cast<char*>(&want), 4);
            const float got = bay_net(p);
            worst = (std::max)(worst, static_cast<double>(std::fabs(got - want)));
            std::printf("%.3f %.3f\n", want, got);
        }
        std::printf("worst %.4f, %.0f ms each\n", worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / (std::max)(n, 1));
        return worst > 0.05;
    }
    if (argc >= 5 && !std::strcmp(argv[1], "trip")) {
        Options o;
        o.gtfs_zip = argv[2];
        std::string err;
        const std::string a = argv[3];
        const auto h = a.find('#');
        auto all = search_gtfs(o.gtfs_zip, a.substr(0, h), err);
        const auto n = h == std::string::npos ? std::size_t{0} : static_cast<std::size_t>(std::atoi(a.substr(h + 1).c_str()));
        if (n >= all.size()) return std::printf("not found: %s (%zu ways) %s\n", argv[3], all.size(), err.c_str()), 1;
        if (argc > 5) all[n].cc = argv[5];
        GtfsTrip t;
        const auto t0 = std::chrono::steady_clock::now();
        if (!line_trip(o, all[n], t, err)) return std::printf("no way: %s\n", err.c_str()), 2;
        std::ofstream f(argv[4], std::ios::binary);
        f.precision(9);
        for (const auto& p : t.shape) f << p.first << ' ' << p.second << '\n';
        int timed = 0;
        for (const auto& s : t.stops) f << "stop " << s.lat << ' ' << s.lon << ' ' << s.at << ' ' << s.name << '\n', timed += s.at >= 0;
        std::printf("%s | %s | %s -> %s | drawn by its agency %d | %zu points, %zu stops (%d with their hour) | %.1f s\n", argv[3], all[n].name.c_str(), all[n].from.c_str(),
                    all[n].to.c_str(), t.drawn, t.shape.size(), t.stops.size(), timed, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        return 0;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "lines")) { // <zip> <words>: as the window lists a file's lines, and the ways of the first ten
        LineFinder f;
        f.start(std::filesystem::path(argv[2]).parent_path());
        f.own(argv[2]);
        f.ask(argv[3], "");
        std::shared_ptr<const LineFinder::View> v;
        for (int i = 0; i < 1200; ++i, std::this_thread::sleep_for(std::chrono::milliseconds(100)))
            if (v = f.view(); v && !v->reading && !v->hits.empty()) break;
        std::printf("%d lines read, %d found\n", v ? v->lines : 0, v ? v->found : 0);
        for (const auto& h : v->hits) std::printf("%s | %s | %s\n", h.line.ref.c_str(), h.line.name.c_str(), h.firm().c_str());
        std::string err;
        for (std::size_t i = 0; i < v->hits.size() && i < 3; ++i)
            for (const auto& l : search_gtfs(argv[2], "", nullptr, err, &v->hits[i].line)) std::printf("  #%zu %s -> %s (%d)\n", i, l.from.c_str(), l.to.c_str(), l.stops);
        return 0;
    }
    if (argc >= 5 && !std::strcmp(argv[1], "country")) { // <cache> <cc> <words>...: a country's lines as the window finds them, and the ways of the first
        LineFinder f;
        f.start(argv[2]);
        f.country(argv[3]);
        std::shared_ptr<const LineFinder::View> v;
        const auto wait = [&](const std::string& words) {
            f.ask(words, "");
            for (int i = 0; i < 6000; ++i, std::this_thread::sleep_for(std::chrono::milliseconds(100)))
                if (v = f.view(); v && v->text == words && !v->reading && v->lines > 0) break;
        };
        for (int k = 4; k < argc; ++k) {
            wait(argv[k]);
            std::printf("\"%s\": %d lines read, %d found%s\n", argv[k], v ? v->lines : 0, v ? v->found : 0, v && v->loose ? ", by the number alone" : "");
            const auto s = std::make_shared<Sweep>();
            for (std::size_t i = 0; v && i < v->hits.size() && i < 6; ++i) {
                std::printf("  %s | %s | %s\n", v->hits[i].line.ref.c_str(), v->hits[i].line.name.c_str(), v->hits[i].firm().c_str());
                if (i < 1)
                {
                    const auto w = ways_of(v->hits[i], argv[3], argv[2], s);
                    const auto in = there_and_back(w);
                    for (std::size_t k = 0; k < w.size(); ++k)
                        std::printf("  %c %s -> %s (%d)%s\n", std::find(in.begin(), in.end(), k) != in.end() ? '*' : ' ', w[k].from.c_str(), w[k].to.c_str(), w[k].stops, w[k].osm_id ? " OpenStreetMap" : "");
                }
            }
            std::fflush(stdout);
        }
        return 0;
    }
    if (argc >= 5 && !std::strcmp(argv[1], "preview")) return preview_test(argc, argv);
    if (argc >= 5 && !std::strcmp(argv[1], "hof")) {
        namespace tt = omsi::tt;
        std::atomic<bool> stop{false};
        tt::HofMap m;
        if (!tt::read_hof_map(argv[3], m)) return std::puts("no timetable"), 2;
        std::printf("map: %zu routes %zu stops %zu termini, depots:", m.routes.size(), m.stops.size(), m.termini.size());
        for (const auto& d : m.depots) std::printf(" [%s]", d.c_str());
        std::puts("");
        const auto bases = tt::find_hof_bases(argv[2], m, stop);
        for (std::size_t i = 0; i < bases.size() && i < 5; ++i) std::printf("base %d %s%s\n", bases[i].known, bases[i].file.string().c_str(), bases[i].same_name ? " (same name)" : "");
        const auto ann = tt::find_announcements(argv[2], m), bl = tt::find_blinds(argv[2], m);
        for (std::size_t i = 0; i < ann.size() && i < 3; ++i) std::printf("announcements %s %d\n", ann[i].name.c_str(), ann[i].matches);
        for (std::size_t i = 0; i < bl.size() && i < 3; ++i) std::printf("blinds %s %d\n", bl[i].name.c_str(), bl[i].matches);
        tt::Hof base;
        const bool has = argc > 5 && tt::read_hof(argv[5], base);
        const auto h = tt::suggest_hof(argv[2], m, has ? &base : nullptr, ann.empty() ? "" : ann[0].name, bl.empty() ? "" : bl[0].name);
        const auto c = h.count();
        std::printf("hof %s: %d termini %d stops %d routes\n", h.name.c_str(), c.termini, c.stops, c.routes);
        for (const auto& w : tt::check_hof(h)) std::printf("check: %s\n", w.c_str());
        return tt::write_hof(h, argv[4], true) ? 0 : 3;
    }
    if (argc >= 3 && !std::strcmp(argv[1], "buses")) {
        std::atomic<bool> stop{false};
        for (const auto& v : omsi::tt::find_vehicles(argv[2], stop))
            std::printf("%s | %s | %s | %d hof\n", v.kind == omsi::tt::VehicleKind::bus ? "BUS" : v.kind == omsi::tt::VehicleKind::ai ? "AI" : "-", v.name.c_str(), v.model.c_str(), v.hofs);
        return 0;
    }
    if (argc >= 3 && !std::strcmp(argv[1], "world")) return world_test(argv[2], argc > 3 ? argv[3] : "");
    if (argc >= 4 && (!std::strcmp(argv[1], "search") || !std::strcmp(argv[1], "gtfs"))) {
        std::string err;
        auto v = !std::strcmp(argv[1], "gtfs") ? search_gtfs(argv[2], argv[3], err) : std::getenv("SEARCH_ALL") ? everywhere(argv[2], argv[3], err) : search_lines(argv[2], argv[3], err);
        if (argc > 4 && !std::strcmp(argv[4], "all") && !v.empty()) { // every way of it, as the window lists them
            const IndexLine of{v[0].ref, "", v[0].op, ""};
            v = search_gtfs(argv[2], "", nullptr, err, &of);
            for (const auto& l : v) std::printf("part %d  %5.1f km %3d stops  %s -> %s\n", l.part, l.km, l.stops, l.from.c_str(), l.to.c_str());
        }
        int k = 0;
        for (const auto& l : v) std::printf("#%d %lld | %s | %s | %s -> %s | %s | %s\n", k++, static_cast<long long>(l.osm_id), l.ref.c_str(), l.name.c_str(), l.from.c_str(), l.to.c_str(), l.op.c_str(), l.gtfs_shape.c_str());
        std::printf("%zu lines %s\n", v.size(), err.c_str());
        return 0;
    }
    if (argc >= 6 && !std::strcmp(argv[1], "atlas")) { // <lat> <lon> <half a side, m> <cache>: the world atlas there, and with Overture's
        const double la = std::atof(argv[2]), lo = std::atof(argv[3]), r = std::atof(argv[4]), dy = r / 110574, dx = r / (111320 * std::cos(la * 3.14159265 / 180));
        Box b;
        b.s = la - dy, b.n = la + dy, b.w = lo - dx, b.e = lo + dx;
        std::vector<Footprint> v, w;
        std::string err, err2;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = load_atlas({b}, argv[5], [] { return false; }, v, err);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        double sum = 0, top = 0, off = 0;
        int high = 0, both = 0;
        for (const auto& f : v) high += f.guess > 0, sum += f.guess, top = (std::max)(top, f.guess);
        std::printf("atlas %d: %zu buildings, %d with a height, mean %.1f m, highest %.1f, %.1f s %s\n", ok, v.size(), high, sum / (std::max)(1, high), top, s, err.c_str());
        (void)load_footprints({b}, argv[5], [] { return false; }, w, err2);
        std::erase_if(w, [&](const Footprint& f) { return f.outer.empty() || f.outer[0].first < b.s || f.outer[0].first > b.n || f.outer[0].second < b.w || f.outer[0].second > b.e; });
        const auto had = w.size();
        const auto bare = std::count_if(w.begin(), w.end(), [](const Footprint& f) { return f.height <= 0 && f.floors <= 0; });
        const auto [n, more] = add_atlas(w, std::move(v));
        for (std::size_t i = 0; i < had; ++i)
            if (w[i].height > 0 && w[i].guess > 0) ++both, off += std::fabs(w[i].height - w[i].guess);
        std::printf("Overture %zu, %td without a height; the atlas knows %d of them and has %d more; %d known to both, %.1f m apart %s\n", had, bare, n, more, both, both ? off / both : 0.0, err2.c_str());
        return ok ? 0 : 2;
    }
    if (argc >= 6 && !std::strcmp(argv[1], "medidos")) { // <lat> <lon> <half a side, m> <cache> [<folder of .gml>]: the measured buildings there
        const double la = std::atof(argv[2]), lo = std::atof(argv[3]), r = std::atof(argv[4]), dy = r / 110574, dx = r / (111320 * std::cos(la * 3.14159265 / 180));
        Box b;
        b.s = la - dy, b.n = la + dy, b.w = lo - dx, b.e = lo + dx;
        std::vector<Footprint> v, w;
        std::set<std::string> who;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = measured_buildings({b}, argv[5], argc > 6 ? argv[6] : "", [] { return false; }, v, who);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        (void)load_footprints({b}, argv[5], [] { return false; }, w, err);
        const auto size = [&](const Footprint& f) {
            double a = 0;
            for (std::size_t i = 0, j = f.outer.size() - 1; i < f.outer.size(); j = i++) a += (f.outer[j].second - lo) * (f.outer[i].first - la) - (f.outer[i].second - lo) * (f.outer[j].first - la);
            return std::fabs(a) / 2 * 110574 * 111320 * std::cos(la * 3.14159265 / 180);
        };
        const auto middle = [](const Footprint& f) {
            LatLon c{};
            for (const auto& p : f.outer) c.first += p.first / static_cast<double>(f.outer.size()), c.second += p.second / static_cast<double>(f.outer.size());
            return c;
        };
        int high = 0, floors = 0, same = 0;
        double sum = 0, top = 0, area = 0, off = 0;
        std::vector<double> east, north; // (how far each lies from Overture's: a middle one off 0 is a wrong projection)
        for (const auto& f : v) {
            high += f.height > 0, floors += f.floors > 0, sum += f.height, top = (std::max)(top, f.height), area += size(f);
            const LatLon c = middle(f);
            double best = 1e9;
            LatLon to{};
            for (const auto& g : w)
                if (const double k = size(g) / (std::max)(1.0, size(f)); k > 0.8 && k < 1.25) {
                    const LatLon d = middle(g);
                    const LatLon m{(d.first - c.first) * 110574, (d.second - c.second) * 111320 * std::cos(la * 3.14159265 / 180)};
                    if (const double q = std::hypot(m.first, m.second); q < best) best = q, to = m;
                }
            if (best < 10) ++same, off += best, north.push_back(to.first), east.push_back(to.second);
        }
        std::printf("%d: %zu buildings (%d with a height, mean %.1f m, highest %.1f; %d with floors), mean size %.0f m2, %.1f s; %d as Overture has them, %.2f m off\n", ok, v.size(), high, high ? sum / high : 0, top, floors, v.empty() ? 0 : area / static_cast<double>(v.size()), s, same,
                    same ? off / same : 0);
        const auto mid = [](std::vector<double>& q) {
            if (q.empty()) return 0.0;
            std::nth_element(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(q.size() / 2), q.end());
            return q[q.size() / 2];
        };
        std::printf("  Overture has %zu there; the middle one %.2f m east, %.2f m north\n", w.size(), mid(east), mid(north));
        for (const auto& q : who) std::printf("  %s\n", q.c_str());
        return 0;
    }
    if (argc >= 6 && !std::strcmp(argv[1], "old")) { // <city> <line> <year> <folder> [<n>]: the lines of another year; the n-th kept as a file there
        const auto s = std::make_shared<OldSweep>();
        const std::filesystem::path dir = argv[5];
        keep_answers_in(dir / "busquedas");
        search_old_lines(argv[2], argv[3], std::atoi(argv[4]), dir / "gtfs", s);
        int k = 0;
        for (const auto& l : s->lines) std::printf("#%d from %d %lld | %s | %s | %s -> %s | %s | %s..%s | %d stops\n", k++, l.from, static_cast<long long>(l.v.osm_id), l.v.ref.c_str(), l.v.name.c_str(), l.v.from.c_str(), l.v.to.c_str(), l.v.op.c_str(), l.since.c_str(), l.until.c_str(), l.v.stops);
        std::printf("%d lines %s\n", k, s->error.c_str());
        for (const auto& w : s->silent) std::printf("silent: %s\n", w.c_str());
        for (int i = 6; i < argc; ++i) {
            const auto n = static_cast<std::size_t>(std::atoi(argv[i]));
            if (n >= s->lines.size()) return 1;
            std::string err;
            for (const auto& v : take_old_line(s->lines[n], dir, err)) {
                GtfsTrip t;
                std::string e2;
                const bool ok = gtfs_trip(v.gtfs_zip, v.gtfs_shape, t, e2);
                std::printf("taken %s | %s | %.1f km %d stops | %s -> %s | read %d: %zu points, %zu stops %s\n", v.gtfs_zip.string().c_str(), v.gtfs_shape.c_str(), v.km, v.stops, v.from.c_str(), v.to.c_str(), ok, t.shape.size(), t.stops.size(), e2.c_str());
                for (std::size_t q = 0; q < t.stops.size() && q < 4; ++q) std::printf("    %s %.5f %.5f %d s\n", t.stops[q].name.c_str(), t.stops[q].lat, t.stops[q].lon, t.stops[q].at);
            }
            if (!err.empty()) std::printf("%s\n", err.c_str());
        }
        return 0;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "feeds")) {
        std::string err;
        for (const auto& f : find_feeds(argv[2], argv[3], err)) std::printf("%s | %s | %s | %s\n", f.id.c_str(), f.provider.c_str(), f.place.c_str(), f.url.c_str());
        std::printf("%s\n", err.c_str());
        return 0;
    }
    if (argc >= 7 && !std::strcmp(argv[1], "region")) { // <cache> <s> <w> <n> <e> [bajar]: the kept region, against what the servers say
        const std::filesystem::path cache = argv[2];
        const std::vector<Box> v{{std::atof(argv[3]), std::atof(argv[4]), std::atof(argv[5]), std::atof(argv[6])}};
        look_up_region(cache, v);
        for (int i = 0; i < 40 && region_offer().name.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (argc > 7) {
            download_region();
            while (region_offer().busy) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        const auto o = region_offer();
        std::printf("region %s, %llu bytes, kept %d %s, error '%s'\n", o.name.c_str(), static_cast<unsigned long long>(o.bytes), o.kept, o.day.c_str(), o.error.c_str());
        OsmData a, b;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        std::printf("read %d in %llu ms %s\n", read_region(cache, v, a, err, nullptr), static_cast<unsigned long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()), err.c_str());
        Job job;
        std::printf("asked %d %s\n", fetch_features(v, b, {}, err, job, {}), err.c_str());
        const auto cmp = [](const char* n, const auto& x, const auto& y) {
            int only_x = 0, only_y = 0, k = 0;
            for (const auto& [id, e] : x) only_x += !y.count(id);
            for (const auto& [id, e] : y)
                if (!x.count(id)) {
                    if (++only_y; k++ < 4) std::printf("  missing %s %lld\n", n, static_cast<long long>(id));
                }
            std::printf("%s: file %zu, servers %zu, only file %d, only servers %d\n", n, x.size(), y.size(), only_x, only_y);
        };
        cmp("nodes", a.nodes, b.nodes), cmp("ways", a.ways, b.ways), cmp("relations", a.rels, b.rels);
        return 0;
    }
    if (argc >= 5 && !std::strcmp(argv[1], "feed")) { // feed <city> <cache> <id>
        std::string err;
        std::atomic<std::uint64_t> n{0};
        const std::atomic<bool> stop{false};
        for (const auto& f : find_feeds(argv[2], argv[3], err))
            if (f.id == argv[4]) std::printf("%s\n", download_feed(f, argv[3], err, n, stop).string().c_str());
        std::printf("%llu bytes %s\n", static_cast<unsigned long long>(n.load()), err.c_str());
        return 0;
    }
    if (argc >= 3 && !std::strcmp(argv[1], "repair")) { // <map folder>: the tile numbers of its timetables put right
        int fixed = 0;
        const int before = wrong_tile_numbers(argv[2]);
        const auto e = repair_tile_numbers(argv[2], &fixed);
        const int after = wrong_tile_numbers(argv[2]);
        std::printf("wrong %d, fixed %d, left %d %s\n", before, fixed, after, e.c_str());
        return e.empty() && after == 0 && fixed == before ? 0 : 1;
    }
    if (argc >= 8 && (!std::strcmp(argv[1], "zone") || !std::strcmp(argv[1], "zonelook"))) {
        // <omsi root> <map folder> <clear 0|1> <ref lat> <ref lon> <lat,lon> x 3 or more: what is there / put into the map
        ZoneRequest q;
        q.omsi_root = argv[2];
        q.map_dir = q.omsi_root / "maps" / argv[3];
        q.clear = std::atoi(argv[4]) != 0;
        if (const char* v = std::getenv("GEN_PX")) q.opt.aerial_px = std::atoi(v);
        q.ref_lat = std::atof(argv[5]), q.ref_lon = std::atof(argv[6]);
        for (int i = 7; i < argc; ++i) {
            LatLon p;
            if (std::sscanf(argv[i], "%lf,%lf", &p.first, &p.second) == 2) q.poly.push_back(p);
        }
        Job& j = global_job();
        const auto z = look_at_zone(q, j);
        std::printf("look: %s %.0f m2, %d tiles, %d photos here; streets %d + %d (%.1f km), paths %d, buildings %d, water %d, green %d, rails %d (%.1f km), piers %d, trees %zu, crossings %zu, signals %zu, stops %zu\n",
                    z.error.c_str(), z.area_m2, z.tiles, z.photos, z.count[ZoneLook::street], z.count[ZoneLook::main_street], z.street_km, z.count[ZoneLook::path],
                    z.count[ZoneLook::building], z.count[ZoneLook::water], z.count[ZoneLook::green], z.count[ZoneLook::rail], z.rail_km, z.count[ZoneLook::pier], z.trees.size(),
                    z.crossings.size(), z.signals.size(), z.stops.size());
        for (const auto& n : z.names) std::printf("  %s\n", n.c_str());
        if (!z.error.empty()) return 1;
        if (!std::strcmp(argv[1], "zonelook")) return 0;
        if (const auto e = start_zone(j, q); !e.empty()) return std::printf("%s\n", e.c_str()), 1;
        if (const int r = wait_and_report(j)) return r;
        const auto d = put_zone();
        std::printf("put: %s %d splines, %d objects, %d taken away, %d tiles\n", d.error.c_str(), d.splines, d.objects, d.removed, d.tiles);
        for (const auto& n : d.notes) std::printf("note: %s\n", n.c_str());
        return d.error.empty() ? 0 : 1;
    }
    if (argc >= 3 && !std::strcmp(argv[1], "cut")) { // <omsi root> [go]: what was cut (end a "gen" or an "extend" with taskkill /F) / the first one gone on with
        const auto v = cut_jobs(argv[2]);
        for (const auto& c : v) std::printf("cut: %d %s, %zu tiles\n", c.kind, c.folder.c_str(), c.tiles.size());
        if (argc < 4 || v.empty()) return 0;
        keep_answers_in(std::filesystem::path(argv[2]) / ".feditor" / "osm" / "busquedas");
        if (const auto e = resume_cut(global_job(), argv[2], v[0]); !e.empty()) return std::printf("%s\n", e.c_str()), 1;
        return wait_and_report(global_job());
    }
    if (argc >= 6 && !std::strcmp(argv[1], "addline")) { // <omsi root> <map folder> <at most so many tiles> <as for "gen">...: a line more on a map
        ExtendRequest q;
        q.omsi_root = argv[2];
        q.map_dir = q.omsi_root / "maps" / argv[3];
        q.most = std::atoi(argv[4]);
        Options o;
        o.omsi_root = q.omsi_root;
        if (const char* z = std::getenv("GEN_GTFS")) o.gtfs_zip = z;
        o.lines = chosen_lines(argc, argv, 5, o.gtfs_zip);
        q.lines = o.lines, q.gtfs_zip = o.gtfs_zip;
        Job& j = global_job();
        if (!start_extension(j, q)) return 1;
        const int r = wait_and_report(j);
        for (const auto& n : j.snapshot().notes) std::printf("note: %s\n", n.c_str());
        for (const auto& n : last_line_files()) std::printf("wrote: %s\n", n.c_str());
        return r;
    }
    if (argc >= 6 && !std::strcmp(argv[1], "extend")) {
        ExtendRequest q;
        q.omsi_root = argv[2];
        q.map_dir = q.omsi_root / "maps" / argv[3];
        for (int i = 4; i + 1 < argc; i += 2) q.tiles.push_back({std::atoi(argv[i]), std::atoi(argv[i + 1])});
        Job& j = global_job();
        if (!start_extension(j, q)) return 1;
        return wait_and_report(j);
    }
    if (argc >= 4 && !std::strcmp(argv[1], "update")) { // <omsi root> <map folder> [open] [cancel after s]
        Options o;
        const auto live = std::filesystem::path(argv[2]) / "maps" / argv[3];
        if (const auto why = update_problem(live); !why.empty()) return std::printf("%s\n", why.c_str()), 1;
        if (!made_with(live, o)) return std::printf("its lines are not known\n"), 1;
        keep_answers_in(o.omsi_root / ".feditor" / "osm" / "busquedas");
        const bool open = argc > 4 && !std::strcmp(argv[4], "open");
        if (open) set_edited_map(live);
        Job& j = global_job();
        if (!start_update(j, o)) return 1;
        if (argc > 5) {
            for (int i = 0; i < std::atoi(argv[5]) * 10 && j.running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            j.cancel();
        }
        const int r = wait_and_report(j);
        if (open) std::printf("waiting %d put %d\n", update_waiting(live), put_update(j));
        for (const auto& n : j.snapshot().notes) std::printf("note: %s\n", n.c_str());
        return r;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "back")) {
        const auto live = std::filesystem::path(argv[2]) / "maps" / argv[3];
        const auto e = swap_previous_map(live);
        const auto p = previous_map(live);
        std::printf("back: %s; before: %s %.1f MB\n", e.c_str(), p ? p->when.c_str() : "-", p ? static_cast<double>(p->bytes) / 1048576 : 0.0);
        return e.empty() ? 0 : 1;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "lanes")) { // <omsi root> <map folder> [<how many>]: do its lanes join, does a wall cross one
        const auto c = check_map(argv[2], std::filesystem::path(argv[2]) / "maps" / argv[3]);
        std::printf("%s\n", told(c, argc > 4 ? static_cast<std::size_t>(std::atoi(argv[4])) : 12).c_str());
        if (const char* f = std::getenv("GEN_LANES_OUT")) { // every lane one drives on, to draw it
            std::ofstream o(f);
            o.precision(10);
            for (const auto& l : c.lanes)
                if (l.typ == 0) {
                    o << l.id << ' ' << l.path << ' ' << l.crossing << ' ' << l.length << ' ' << l.from.z << ' ' << l.to.z << ' ' << l.from.d.x << ' ' << l.from.d.y << ' ' << l.to.d.x << ' ' << l.to.d.y;
                    for (const auto& q : l.way) o << ' ' << q.x << ' ' << q.y;
                    o << '\n';
                }
        }
        return 0;
    }
    if (argc >= 3 && !std::strcmp(argv[1], "junk")) { // only looks
        std::atomic<float> at{0};
        std::atomic<bool> stop{false};
        for (const auto& l : find_leftovers(argv[2], at, stop)) {
            std::printf("%d %s %.1f MB\n", l.kind, l.name.c_str(), static_cast<double>(l.bytes) / 1048576);
            for (const auto& p : l.paths) std::printf("   %s\n", p.string().c_str());
        }
        return 0;
    }
    if (argc < 7) return 1;
    Options o;
    if (const char* v = std::getenv("GEN_PHOTO")) o.satellite = static_cast<omsi::map::SatelliteProvider>(std::atoi(v));
    if (const char* v = std::getenv("GEN_PX")) o.aerial_px = std::atoi(v);
    o.omsi_root = argv[2];
    keep_answers_in(o.omsi_root / ".feditor" / "osm" / "busquedas"); // (and what the servers asked for, shared with the editor)
    o.folder = argv[3];
    o.max_tiles = std::atoi(argv[4]);
    o.nearby_lines = std::atoi(argv[5]) != 0;
    if (const char* v = std::getenv("GEN_GTFS")) o.gtfs_zip = v;
    if (const char* v = std::getenv("GEN_TRAIN")) o.train = v;
    if (const char* v = std::getenv("GEN_TRAM")) o.tram = v;
    if (const char* v = std::getenv("GEN_METRO")) o.metro = std::strcmp(v, "0") != 0, o.metro_train = std::strlen(v) > 1 ? v : "";
    if (const char* v = std::getenv("GEN_HK3D")) o.hk_3d_buildings = *v == '1'; // the sheets prepared in %LOCALAPPDATA%/Feditor/HK3DBuildings, nothing fetched
    if (const char* v = std::getenv("GEN_DECOR")) o.decor = std::atoi(v);
    if (const char* v = std::getenv("GEN_SIDE")) o.side = std::atoi(v);
    if (const char* v = std::getenv("GEN_PACK")) o.pack = v;
    if (const char* v = std::getenv("GEN_WALK")) o.walk_picture = v; // pictures of one's own for the sidewalks, the railings
    if (const char* v = std::getenv("GEN_RAIL")) o.rail_picture = v;
    if (const char* v = std::getenv("GEN_AI")) o.ai_map = v, o.ai_depot = "*"; // another map's traffic
    if (const char* v = std::getenv("GEN_OBJECTS")) { // the objects another map uses, as a list ("!" before it: in place of the real houses too)
        o.objects = objects_of_map(o.omsi_root, v + (*v == '!'));
        o.objects.name = "prueba", o.objects.only_these_houses = *v == '!';
        for (int k = 0; k < kObjectKinds; ++k) {
            const auto& q = o.objects.of[static_cast<std::size_t>(k)];
            std::printf("list %d: %zu %s\n", k, q.size(), q.empty() ? "" : (q[0].path + " " + std::to_string(q[0].face)).c_str());
        }
    }
    if (const char* v = std::getenv("GEN_EDITS")) {
        std::ifstream f(v, std::ios::binary);
        read_edits(f, o.edits);
    }
    o.lines = chosen_lines(argc, argv, 6, o.gtfs_zip);
    if (!o.lines.empty() && is_place(o.lines[0])) o.only_route = false, o.corridor_m = static_cast<float>(o.lines[0].around);
    Job& j = global_job();
    j.start(o);
    return wait_and_report(j);
}
