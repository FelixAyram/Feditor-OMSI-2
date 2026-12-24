#pragma once
// A depot file (.hof) out of a map's own timetable: its destinations, stops and routes, so that a bus's IBIS and
// signs know the lines of that map.
#include <filesystem>

namespace omsi::tt {

struct HofCount {
    int termini = 0, stops = 0, routes = 0;
};

// Reads map_dir/TTData/*.ttp and writes `out` ([name] = the file's own name). False: no trips there, or not writable,
// or a file of that name that Feditor did not make stands there (never overwritten).
bool write_map_hof(const std::filesystem::path& map_dir, const std::filesystem::path& out, HofCount* count = nullptr);

} // namespace omsi::tt
