#pragma once
#include "omsi/proton_bus.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace omsi::proton::busfiles {

namespace fs = std::filesystem;

[[nodiscard]] std::string readme_name(); // Léeme.txt, Readme.txt... as Feditor's language has it (UTF-8)
[[nodiscard]] std::string readme_text(const std::string& name, bool to_omsi, const std::string& by, const std::string& keys);
bool write_utf8(const fs::path& p, const std::string& s);
// `what`: files or folders and where they go inside. The .zip written, or empty when it could not be.
[[nodiscard]] fs::path zip_bus(const fs::path& dir, const std::string& name, const std::vector<std::pair<fs::path, std::string>>& what, const std::string& readme, Progress& pr);

} // namespace omsi::proton::busfiles
