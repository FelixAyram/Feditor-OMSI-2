#pragma once
#include <filesystem>
#include <string>

namespace omsi::ui {

// "Texturas: de la ciudad / del juego / mezcladas" (routegen::Options::textures), with its tooltip, as wide as what is left of the line.
// Choosing the game's has them listed in the background at once. True when it changed.
bool draw_texture_source(int& source, const std::filesystem::path& omsi_root);
bool draw_street_paint(int& paint); // Options::paint
bool draw_drive_side(int& side);    // Options::side
bool draw_spline_pack(const std::filesystem::path& omsi_root, std::string& pack); // Options::pack: of the installed ones, several in order
// Options::walk_picture, walk_m, rail_picture: pictures of the user's own
bool draw_own_pictures(const std::filesystem::path& omsi_root, std::string& walk, float& walk_m, std::string& rail);
void draw_city_models(const std::filesystem::path& omsi_root); // (opens the folder for the player's own CityGML)
// Options::train, tram, metro, metro_train: what runs on the tracks, of what is installed
bool draw_train_source(const std::filesystem::path& omsi_root, std::string& train, std::string& tram, bool& metro, std::string& metro_train);
bool draw_decor(int& decor); // Options::decor
// Options::ai_map, ai_depot: another map's traffic and buses
bool draw_ai_source(const std::filesystem::path& omsi_root, std::string& map, std::string& depot);

} // namespace omsi::ui
