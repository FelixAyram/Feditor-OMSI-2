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
#include "omsi/map_update.hpp"
#include "omsi/route_map_gen.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

#include "omsi/tt_hof.hpp"
#include "routegen/local_region.hpp"
#include "routegen/line_index.hpp"
#include <chrono>
#include <thread>
#include "routegen/extend.hpp"
#include "routegen/city_models.hpp"
#include "routegen/old_lines.hpp"
#include "routegen/own_line.hpp"
#include "routegen/zone.hpp"
#include "routegen/route_preview.hpp"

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
        if (std::sscanf(argv[i], "%lf,%lf", &la, &lo) == 2) l.way[0].points.emplace_back(la, lo);
    }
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
    l.way[0].stops = stops_every(j.drawn()->way[0], *j.map(), j.drawn()->left, says_y(l.cc), 300);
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

int main(int argc, char** argv) {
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
    if (argc >= 5 && !std::strcmp(argv[1], "preview")) return preview_test(argc, argv);
    if (argc >= 5 && !std::strcmp(argv[1], "hof")) {
        namespace tt = omsi::tt;
        std::atomic<bool> stop{false};
        tt::HofMap m;
        if (!tt::read_hof_map(argv[3], m)) return std::puts("no timetable"), 2;
        std::printf("map: %zu routes %zu stops %zu termini, depots:", m.routes.size(), m.stops.size(), m.termini.size());
        for (const auto& d : m.depots) std::printf(" [%s]", tt::hof_utf8(d).c_str());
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
        std::printf("hof %s: %d termini %d stops %d routes\n", tt::hof_utf8(h.name).c_str(), c.termini, c.stops, c.routes);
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
    if (const char* v = std::getenv("GEN_DECOR")) o.decor = std::atoi(v);
    if (const char* v = std::getenv("GEN_SIDE")) o.side = std::atoi(v);
    if (const char* v = std::getenv("GEN_PACK")) o.pack = v;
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
