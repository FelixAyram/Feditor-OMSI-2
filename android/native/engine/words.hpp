#pragma once
// The picture of a text ([texttexture]) with its OMSI font, or with the phone's own letters when that font is not there.
#include "omsi/sco_types.hpp"

#include <filesystem>

namespace feditor {
// Nothing: its font is still being read, ask again
std::optional<omsi::sco::TextTextureImage> draw_words(const omsi::sco::ScoTextTexture& how, const std::string& text, const std::filesystem::path& omsi);
} // namespace feditor
