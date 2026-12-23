// Route map generator from the console (not shipped): search, generate, report.
//   route_map_gen_test search "<city>" "<line>"
//   route_map_gen_test gtfs <zip> "<line>"
//   route_map_gen_test gen <omsi root> <map folder> <max tiles> <nearby 0/1> <relation id>...
//   route_map_gen_test extend <omsi root> <map folder> <gx> <gy> [<gx> <gy>...]   (add tiles to a map made by "gen")
#include "omsi/route_map_gen.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "routegen/extend.hpp"

using namespace omsi::routegen;

static int wait_and_report(Job& j) {
    std::string last;
    while (j.running()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto s = j.snapshot();
        if (s.stage != last) std::printf("%s\n", (last = s.stage).c_str());
        std::fflush(stdout);
    }
    const auto s = j.snapshot();
    std::printf("done %d failed %d %s | tiles %d/%d streets %d crossings %d houses %d trees %d stops %d lines %d km %.1f\n", s.done, s.failed,
                s.error.c_str(), s.tiles_done, s.tiles_total, s.streets, s.crossings, s.houses, s.trees, s.stops, s.lines, s.route_km);
    for (const auto& n : s.notes) std::printf("note: %s\n", n.c_str());
    return s.done ? 0 : 2;
}

int main(int argc, char** argv) {
    if (argc >= 4 && (!std::strcmp(argv[1], "search") || !std::strcmp(argv[1], "gtfs"))) {
        std::string err;
        const auto v = !std::strcmp(argv[1], "gtfs") ? search_gtfs(argv[2], argv[3], err) : search_lines(argv[2], argv[3], err);
        int k = 0;
        for (const auto& l : v) std::printf("#%d %lld | %s | %s | %s -> %s | %s | %s\n", k++, static_cast<long long>(l.osm_id), l.ref.c_str(), l.name.c_str(), l.from.c_str(), l.to.c_str(), l.op.c_str(), l.gtfs_shape.c_str());
        std::printf("%zu lines %s\n", v.size(), err.c_str());
        return 0;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "feeds")) {
        std::string err;
        for (const auto& f : find_feeds(argv[2], argv[3], err)) std::printf("%s | %s | %s | %s\n", f.id.c_str(), f.provider.c_str(), f.place.c_str(), f.url.c_str());
        std::printf("%s\n", err.c_str());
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
    if (argc >= 6 && !std::strcmp(argv[1], "extend")) {
        ExtendRequest q;
        q.omsi_root = argv[2];
        q.map_dir = q.omsi_root / "maps" / argv[3];
        for (int i = 4; i + 1 < argc; i += 2) q.tiles.push_back({std::atoi(argv[i]), std::atoi(argv[i + 1])});
        Job& j = global_job();
        if (!start_extension(j, q)) return 1;
        return wait_and_report(j);
    }
    if (argc < 7) return 1;
    Options o;
    if (const char* v = std::getenv("GEN_PHOTO")) o.satellite = static_cast<omsi::map::SatelliteProvider>(std::atoi(v));
    if (const char* v = std::getenv("GEN_PX")) o.aerial_px = std::atoi(v);
    o.omsi_root = argv[2];
    o.folder = argv[3];
    o.max_tiles = std::atoi(argv[4]);
    o.nearby_lines = std::atoi(argv[5]) != 0;
    if (const char* v = std::getenv("GEN_GTFS")) o.gtfs_zip = v;
    for (int i = 6; i < argc; ++i) {
        std::string err;
        if (!o.gtfs_zip.empty()) { // "<line>#<n>": the n-th way of it (see "gtfs")
            const std::string a = argv[i];
            const auto p = a.find('#');
            const auto all = search_gtfs(o.gtfs_zip, a.substr(0, p), err);
            const auto k = static_cast<std::size_t>(std::atoi(a.substr(p + 1).c_str()));
            if (p != std::string::npos && k < all.size()) o.lines.push_back(all[k]);
            continue;
        }
        for (auto& l : search_lines(argv[i], "", err)) o.lines.push_back(l);
        if (!err.empty()) std::printf("%s\n", err.c_str());
    }
    Job& j = global_job();
    j.start(o);
    return wait_and_report(j);
}
