// Route map generator from the console (not shipped): search, generate, report.
//   route_map_gen_test search "<city>" "<line>"
//   route_map_gen_test gtfs <zip> "<line>"
//   route_map_gen_test gen <omsi root> <map folder> <max tiles> <nearby 0/1> <relation id>...
#include "omsi/route_map_gen.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

using namespace omsi::routegen;

int main(int argc, char** argv) {
    if (argc >= 4 && (!std::strcmp(argv[1], "search") || !std::strcmp(argv[1], "gtfs"))) {
        std::string err;
        const auto v = !std::strcmp(argv[1], "gtfs") ? search_gtfs(argv[2], argv[3], err) : search_lines(argv[2], argv[3], err);
        for (const auto& l : v) std::printf("%lld | %s | %s | %s\n", static_cast<long long>(l.osm_id), l.ref.c_str(), l.name.c_str(), l.gtfs_shape.c_str());
        std::printf("%zu lines %s\n", v.size(), err.c_str());
        return 0;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "feeds")) {
        std::string err;
        for (const auto& f : find_feeds(argv[2], argv[3], err)) std::printf("%s | %s | %s | %s\n", f.id.c_str(), f.provider.c_str(), f.place.c_str(), f.url.c_str());
        std::printf("%s\n", err.c_str());
        return 0;
    }
    if (argc < 7) return 1;
    Options o;
    if (const char* v = std::getenv("GEN_PHOTO")) o.satellite = static_cast<omsi::map::SatelliteProvider>(std::atoi(v));
    if (const char* v = std::getenv("GEN_PX")) o.aerial_px = std::atoi(v);
    o.omsi_root = argv[2];
    o.folder = argv[3];
    o.max_tiles = std::atoi(argv[4]);
    o.nearby_lines = std::atoi(argv[5]) != 0;
    for (int i = 6; i < argc; ++i) {
        std::string err;
        for (auto& l : search_lines(argv[i], "", err)) o.lines.push_back(l);
        if (!err.empty()) std::printf("%s\n", err.c_str());
    }
    Job& j = global_job();
    j.start(o);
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
