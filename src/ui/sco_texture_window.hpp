#pragma once
// "Texturas del objeto" window: the pictures of the chosen .sco changed (tone, details, stickers and words, another
// picture, its place) and several .sco baked to one texture (sco_texture_tools.hpp). It writes copies in
// Sceneryobjects\Feditor_texturas and Sceneryobjects\Feditor_horneados, and puts them on the map if asked to.

#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace omsi::ui {

struct ScoTextureWindowIn {
    bool* open = nullptr;
    int* tab = nullptr;                                           // the tab asked for (0 texture, 1 bake), then -1
    std::vector<std::pair<std::filesystem::path, int>> chosen;    // the .sco chosen on the map and how many of each; the last clicked first
    std::filesystem::path omsi_root;
    void* owner = nullptr; // HWND, for the file picker
    // On the map, each object gives way to its copy: those chosen, or every one of that .sco. How many it changed.
    std::function<int(const std::vector<std::pair<std::filesystem::path, std::filesystem::path>>&, bool every)> swap;
    std::function<void(const std::string&)> status;
};
// Every frame while it is open or it answers true (work under way, or changes not saved yet).
bool draw_sco_texture_window(const ScoTextureWindowIn& in);
// Before the editor ends: what is under way stops, waits for its thread and is dropped (left to the program's own end, the
// thread would go on with tables already gone).
void stop_sco_texture_window();

} // namespace omsi::ui
