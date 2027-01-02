#pragma once

// A map made from a line, as a text that somebody else's Feditor makes the same map from: what it was asked for and what was
// changed in its preview. No streets, no objects, no files and nothing of this disk go in it. What the user put on the map by
// hand afterwards is not in it either. (route_map_gen_share_text.inc.cpp)

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

#include "omsi/route_map_gen.hpp"

namespace omsi::routegen {

struct SharedMap {
    std::string recipe;           // "" it cannot be shared: why says so (translated)
    std::string why;
    std::string line, place, cc;  // "65", "Buenos Aires, Argentina", "AR"
    double km = 0;
    int tiles = 0, stops = 0;
    std::uintmax_t bytes = 0;     // what the map takes up on this disk, its streets and houses included
};
// Reads the whole folder: not on the main thread.
[[nodiscard]] SharedMap share_map(const std::filesystem::path& live_map_dir);

// The options to make it with, its timetable files fetched where they are not here yet. Nothing of the text is believed:
// what names a file is left out, or looked for by its name alone. On a worker. False: err (translated).
bool options_from_shared(const std::string& recipe, const std::filesystem::path& omsi_root, Options& out, std::string& err,
                         std::atomic<std::uint64_t>& progress, const std::atomic<bool>& stop);

// (used by it) A timetable file by the name it is kept under, "gtfs_mdb_1234.zip" (osm_data.cpp)
[[nodiscard]] std::filesystem::path feed_by_file(const std::string& name, const std::string& cc, double lat, double lon, const std::filesystem::path& cache,
                                                 std::string& err, std::atomic<std::uint64_t>& progress, const std::atomic<bool>& stop);

} // namespace omsi::routegen
