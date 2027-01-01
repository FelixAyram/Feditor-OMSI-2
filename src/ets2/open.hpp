#pragma once
#include "ets2/archive.hpp"

namespace omsi::ets2 {

// The game's archives (all but the languages and the trucks) and then the mods over them. notes: what did not open.
void open_all(Files& f, const std::vector<std::filesystem::path>& mods, const std::filesystem::path& game_dir, std::vector<std::string>* notes);

} // namespace omsi::ets2
