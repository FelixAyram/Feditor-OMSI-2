// Makes a map without a screen: feditor_gen_test <OMSI folder> <folder with assets> <map> place <lat> <lon> <metres>
//                                                                                     ... line <city> <line>
#include "gen/gen.hpp"
#include "vfs/vfs.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/route_map_gen.hpp"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

namespace rg = omsi::routegen;
int main(int argc, char** argv) {
    if (argc < 7) return 2;
    std::signal(SIGPIPE, SIG_IGN);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    omsi::log::init(std::filesystem::path(argv[1]) / "gen.log");
    feditor::gen::set_home(argv[2]);
    rg::Options o;
    // (through the same folder as on the phone)
    const auto cache = std::filesystem::absolute(argv[1]).string() + ".cache";
    std::filesystem::create_directories(cache);
    feditor::vfs::set_cache_dir(cache);
    auto b = feditor::vfs::begin(feditor::vfs::posix_provider(), std::filesystem::absolute(argv[1]).string());
    feditor::vfs::scan_posix(*b);
    (void)feditor::vfs::publish(b);
    o.omsi_root = feditor::vfs::k_omsi, o.folder = o.friendly = argv[3];
    std::string err;
    if (std::string(argv[4]) == "place") {
        rg::LineVariant v;
        v.lat = std::atof(argv[5]), v.lon = std::atof(argv[6]), v.around = argc > 7 ? std::atof(argv[7]) : 250, v.name = argv[3];
        o.lines.push_back(v);
    } else {
        const auto v = rg::search_lines(argv[5], argv[6], err);
        for (const auto& l : v) std::printf("  %s | %s | %s -> %s | %s | %d stops %.1f km\n", l.ref.c_str(), l.name.c_str(), l.from.c_str(), l.to.c_str(), l.place.c_str(), l.stops, l.km);
        if (v.empty()) return std::printf("no line: %s\n", err.c_str()), 1;
        for (std::size_t i = 0; i < v.size() && i < 2; ++i) o.lines.push_back(v[i]);
        if (argc > 7) o.max_tiles = std::atoi(argv[7]);
    }
    o.satellite = omsi::map::SatelliteProvider::EsriWorldImagery, o.aerial_px = 1024;
    feditor::gen::need_template(o.omsi_root);
    auto& job = rg::global_job();
    if (!job.start(o)) return std::printf("not started: %s\n", job.snapshot().error.c_str()), 1;
    std::string stage;
    for (int i = 0;; ++i) {
        const auto s = job.snapshot();
        if (s.stage != stage) {
            stage = s.stage;
            long all = 0, here = 0;
            std::ifstream("/proc/self/statm") >> all >> here;
            std::printf("%6.1f s %5ld MB  %d/%d  %s\n", i * 0.1, here / 256, s.tiles_done, s.tiles_total, stage.c_str());
        }
        if (!s.running) {
            for (const auto& n : s.notes) std::printf("  note: %s\n", n.c_str());
            std::printf("%s %s streets %d crossings %d houses %d trees %d stops %d\n", s.done ? "done" : "failed", s.error.c_str(), s.streets, s.crossings, s.houses, s.trees, s.stops);
            std::fflush(stdout);
            _exit(s.done ? 0 : 1);
        }
        usleep(100000);
    }
}
