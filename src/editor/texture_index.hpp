#pragma once
// Every picture under the OMSI folders where textures live, listed once in the background.
#include <filesystem>
#include <string>
#include <vector>

namespace omsi::editor {
struct TextureEntry {
    std::filesystem::path path;
    std::string label; // file name, UTF-8
    std::string key;   // folder + file name, lower case: what a search looks in
};
void texture_index_start(const std::filesystem::path& omsi_root);
bool texture_index_ready();
unsigned texture_index_generation(); // grows as folders are read: a search can be repeated
// Names that contain every word of the search, those starting with it first; at most `limit`.
std::vector<TextureEntry> texture_index_search(const std::string& words, std::size_t limit);
// The folders and the pictures of one directory (folders first).
void texture_index_list(const std::filesystem::path& dir, std::vector<std::filesystem::path>& dirs,
                        std::vector<TextureEntry>& files);
} // namespace omsi::editor
