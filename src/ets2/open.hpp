#pragma once
#include "ets2/archive.hpp"

namespace omsi::ets2 {

// The game's archives (all but the languages and the trucks) and then the mods over them. notes: what did not open.
void open_all(Files& f, const std::vector<std::filesystem::path>& mods, const std::filesystem::path& game_dir, std::vector<std::string>* notes);

struct MapSectors {
    std::vector<std::string> names; // sec+0001-0002.base
    bool addon = false;             // from mods that add to a map that is not theirs
};
// The sectors of map/<map>. Of a mod that adds to the game's map: the mod's alone, unless whole.
[[nodiscard]] MapSectors map_sectors(Files& f, const std::string& map, bool whole);

} // namespace omsi::ets2
