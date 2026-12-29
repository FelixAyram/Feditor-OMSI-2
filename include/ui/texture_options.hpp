#pragma once
#include <filesystem>
#include <string>

namespace omsi::ui {

// "Texturas: de la ciudad / del juego / mezcladas" (routegen::Options::textures), with its tooltip, as wide as what is left of the line.
// Choosing the game's has them listed in the background at once. True when it changed.
bool draw_texture_source(int& source, const std::filesystem::path& omsi_root);
bool draw_street_paint(int& paint); // Options::paint
// Options::train, tram: what runs on the tracks, of what is installed
bool draw_train_source(const std::filesystem::path& omsi_root, std::string& train, std::string& tram);
bool draw_decor(int& decor); // Options::decor
// Options::ai_map, ai_depot: another map's traffic and buses
bool draw_ai_source(const std::filesystem::path& omsi_root, std::string& map, std::string& depot);

} // namespace omsi::ui
