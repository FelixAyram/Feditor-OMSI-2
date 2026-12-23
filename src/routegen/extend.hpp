#pragma once
// Making a map that came from a bus line larger: tiles added beside the ones it has, with their real streets, houses
// and trees, joined to what is there (route_map_gen_extend.inc.cpp).
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "omsi/route_map_gen.hpp"

namespace omsi::routegen {

struct ExtendRequest {
    std::filesystem::path omsi_root;
    std::filesystem::path map_dir; // maps\<map>, not the editor's working copy
    std::vector<std::pair<std::int32_t, std::int32_t>> tiles;
};
// "" when the map can be made larger, or why not (translated; a map generated before this existed has no recipe)
[[nodiscard]] std::string extend_problem(const std::filesystem::path& map_dir);
// Runs it on the job's thread, like a generation. The map changes only at the very end, all at once.
bool start_extension(Job& job, ExtendRequest req);
[[nodiscard]] bool last_was_extension(); // what the job did last (its timetable and entry points are the map's own)

} // namespace omsi::routegen
