#pragma once
// A piece of the open map made out of the real place (route_map_gen_zone.inc.cpp): what is there to look at first, then
// its streets, houses, trees, water... put into the tiles the map has.
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "omsi/route_map_gen.hpp"

namespace omsi::routegen {

using LatLon = std::pair<double, double>;

struct ZoneRequest {
    std::filesystem::path omsi_root;
    std::filesystem::path map_dir;       // maps\<map>, not the editor's working copy
    std::vector<LatLon> poly;            // its outline
    double ref_lat = 0, ref_lon = 0;     // maps of 300 m tiles: the south-west corner of tile 0, 0
    bool clear = false;                  // take away first what the map has there
    bool water = true;
    Options opt;                         // buildings, trees, lamps, parked, slim_houses: the rest is set here
};

struct ZoneLook { // what OpenStreetMap has inside
    enum Kind { street, main_street, path, building, water, green, rail, pier, kinds };
    struct Line {
        Kind kind = street;
        bool closed = false;
        std::string name;
        std::vector<LatLon> pts;
    };
    std::vector<Line> lines;
    std::vector<LatLon> trees, crossings, signals, stops; // (crossings: for people)
    std::vector<std::string> names;      // of its streets
    int count[kinds]{};
    double street_km = 0, rail_km = 0, area_m2 = 0;
    int tiles = 0, photos = 0;           // tiles to be looked up, the ones of them whose aerial is here already
    std::string error;
};
constexpr int kZoneTiles = 9; // of 611 m, the most at once

// Blocking (downloads what is not kept yet).
[[nodiscard]] ZoneLook look_at_zone(const ZoneRequest& q, Job& job);

// Made apart, on the job's thread; the map is as it was. "" or why not (translated).
std::string start_zone(Job& job, ZoneRequest q);
[[nodiscard]] bool last_was_zone();
// The map a finished zone waits for ("": none).
[[nodiscard]] std::filesystem::path zone_waiting();
struct ZoneDone {
    std::string error; // "" when it is in the map
    int tiles = 0, splines = 0, objects = 0, removed = 0;
    float z = 0; // the ground's height in its middle
    std::vector<std::string> notes;
};
// Into the map's files, after a restore point (a few seconds; the editor's working copy has to be read again after it).
ZoneDone put_zone();
void drop_zone(); // not wanted after all

} // namespace omsi::routegen
