#pragma once
// Making a map that came from a bus line larger: tiles added beside the ones it has, with their real streets, houses
// and trees, joined to what is there (route_map_gen_extend.inc.cpp).
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "omsi/route_map_gen.hpp"
#include "routegen/route_arrows.hpp"

namespace omsi::routegen {

struct ExtendRequest {
    std::filesystem::path omsi_root;
    std::filesystem::path map_dir; // maps\<map>, not the editor's working copy
    std::vector<std::pair<std::int32_t, std::int32_t>> tiles;
    // With lines: instead of `tiles`, those the lines lack (`most` at the most; 0: all), then their trips and hours over the
    // whole map. Nothing that is on the map's tiles is changed, and a restore point is made before (route_map_gen_addline.inc.cpp).
    std::vector<LineVariant> lines;
    std::filesystem::path gtfs_zip; // for those that do not say theirs
    int most = 0;
};
// "" when the map can be made larger, or why not (translated; a map generated before this existed has no recipe)
[[nodiscard]] std::string extend_problem(const std::filesystem::path& map_dir);
// Runs it on the job's thread, like a generation. The map changes only at the very end, all at once.
bool start_extension(Job& job, ExtendRequest req);
// Maps generated up to 1.29 may name the wrong tile in their timetables and entry points (the place of a tile in
// global.cfg's [map] list). How many such numbers there are (reads the whole map: not on the main thread).
[[nodiscard]] int wrong_tile_numbers(const std::filesystem::path& map_dir);
// Puts them right in maps\<map> (not the editor's working copy) and touches nothing else; a restore point is made first.
// "" when done, or why not (translated; the files are as they were then). fixed: how many numbers were changed.
std::string repair_tile_numbers(const std::filesystem::path& map_dir, int* fixed);
// What the last job wrote in TTData for a line it added ({}: it was no such job): the editor's own copy wants it too.
[[nodiscard]] std::vector<std::string> last_line_files();
[[nodiscard]] bool last_was_extension(); // what the job did last (its timetable and entry points are the map's own)

} // namespace omsi::routegen
