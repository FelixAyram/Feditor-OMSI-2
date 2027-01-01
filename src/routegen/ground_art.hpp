#pragma once
// Pictures of the ground, drawn blade by blade and stone by stone: 512 x 512 points, some 6 m of it, the same every time,
// repeating both ways. Without wide patches: what comes back every 6 m is seen from far away.
#include <filesystem>

#include "routegen/art.hpp"

namespace omsi::routegen {

enum class Cover { lawn, brush, stones };
[[nodiscard]] Image ground_picture(Cover what, Rgb mean); // mean: its colour from afar
bool save_ground_picture(const std::filesystem::path& bmp, Cover what, Rgb mean);

} // namespace omsi::routegen
