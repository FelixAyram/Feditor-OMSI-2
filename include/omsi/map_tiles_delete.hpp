#pragma once
// Taking tiles out of a map for good: the list in global.cfg, their files, and all that names a tile by its place in that
// list (timetables, stops, entry points), which would mean another one afterwards.
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace omsi::map {

struct TilesGone {
    int tiles = 0;
    int trips = 0;  // that ran over them: out of the timetable
    int stops = 0;  // of the list of stops
    int entries = 0; // entry points
    std::string error; // UTF-8; "": all well
};
// What taking those tiles out of the live map would take with them. Writes nothing.
[[nodiscard]] TilesGone look_at_tiles_gone(const std::filesystem::path& live_map_dir, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles);
// And doing it, with a restore point made before. When something cannot be written all is put back as it was.
TilesGone delete_map_tiles(const std::filesystem::path& live_map_dir, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles);

} // namespace omsi::map
