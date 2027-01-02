// A photo taken while playing: the picture the renderer left as .bmp, kept as .jpg in the user's Pictures.
#pragma once
#include <filesystem>

namespace omsi::app {
[[nodiscard]] std::filesystem::path photo_folder(); // Pictures/Feditor, made if it is not there; empty: none
// Waits for the .bmp (a few seconds at the most), writes the .jpg and takes the .bmp away. On a worker.
bool photo_to_jpg(const std::filesystem::path& bmp, const std::filesystem::path& jpg);
} // namespace omsi::app
