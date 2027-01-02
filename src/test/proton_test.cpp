// Proton Bus maps from the console:
//   proton_test routes <OMSI> <map>                        its routes
//   proton_test out <OMSI> <map> <mods folder> <name> [corridor m] [trip...]    (no trips: the line's own ones, two at most)
//   proton_test in <OMSI> <X.map.txt> <new map's folder>
//   proton_test busin <OMSI> <X.ini> <new folder in Vehicles> [zip folder] [manual]      a bus from Proton
//   proton_test busout <OMSI> <X.bus> <mods folder> <name> [zip folder]         a bus to Proton
#include "omsi/proton_bus.hpp"
#include "omsi/proton_map.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace pb = omsi::proton;

int main(int argc, char** argv) {
    if (argc < 4) return std::printf("routes | out | in\n"), 2;
    const std::string what = argv[1];
    const std::filesystem::path omsi = argv[2];
    pb::Progress pr;
    if (what == "buses") { // the ones offered to take to Proton
        for (const auto& b : pb::list_omsi_buses(omsi)) std::printf("%s\n", b.name.c_str());
        return 0;
    }
    if (what == "routes") {
        for (const auto& r : pb::list_routes(omsi / "maps" / argv[3])) std::printf("%s %-28s %-8s %-30s %d stops %.1f km\n", r.own ? "*" : " ", r.trip.c_str(), r.line.c_str(), r.terminus.c_str(), r.stops, r.km);
        return 0;
    }
    if (what == "out" && argc >= 6) {
        pb::ExportOptions o;
        o.omsi_root = omsi, o.map_dir = omsi / "maps" / argv[3], o.mods_dir = argv[4], o.name = argv[5];
        o.others = std::getenv("PROTON_OTHERS") != nullptr;
        if (argc > 6) o.corridor_m = static_cast<float>(std::atof(argv[6]));
        for (int i = 7; i < argc; ++i) o.trips.push_back(argv[i]);
        if (o.trips.empty())
            for (const auto& r : pb::list_routes(o.map_dir))
                if (r.own && o.trips.size() < 2) o.trips.push_back(r.trip);
        o.bus_trips = o.trips;
        pb::run_export(o, pr);
    } else if (what == "in" && argc >= 5) {
        pb::ImportOptions o;
        o.omsi_root = omsi, o.map_txt = argv[3], o.folder = argv[4];
        pb::run_import(o, pr);
    } else if ((what == "busin" && argc >= 5) || (what == "busout" && argc >= 6)) {
        const auto l = what == "busin" ? pb::look_proton_bus(argv[3]) : pb::look_omsi_bus(omsi, argv[3]);
        std::printf("%s: %s\n", l.name.c_str(), l.ok ? "can be converted" : l.why.c_str());
        for (const auto& n : l.passes) std::printf("  + %s\n", n.c_str());
        for (const auto& n : l.lost) std::printf("  - %s\n", n.c_str());
        if (!l.ok) return 1;
        if (what == "busin") {
            pb::BusImportOptions o;
            o.omsi_root = omsi, o.ini = argv[3], o.folder = argv[4];
            if (argc > 5) o.zip_dir = argv[5];
            o.manual = argc > 6;
            pb::run_bus_import(o, pr);
        } else {
            pb::BusExportOptions o;
            o.omsi_root = omsi, o.bus = argv[3], o.mods_dir = argv[4], o.name = argv[5];
            if (argc > 6) o.zip_dir = argv[6];
            pb::run_bus_export(o, pr);
        }
    } else return 2;
    for (const auto& n : pr.notes) std::printf("- %s\n", n.c_str());
    if (!pr.ok) return std::printf("FAILED: %s\n", pr.error.c_str()), 1;
    std::printf("OK %s\n", pr.out.string().c_str());
    return 0;
}
