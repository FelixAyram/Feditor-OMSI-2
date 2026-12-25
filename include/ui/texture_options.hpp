#pragma once
#include <filesystem>

namespace omsi::ui {

// "Texturas: de la ciudad / del juego / mezcladas" (routegen::Options::textures), with its tooltip, as wide as what is left of the line.
// Choosing the game's has them listed in the background at once. True when it changed.
bool draw_texture_source(int& source, const std::filesystem::path& omsi_root);

} // namespace omsi::ui
