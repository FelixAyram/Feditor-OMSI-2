#pragma once
// "Materiales" window: relief of the selected .sco / .sli in the editor and its modern material maps (pbr_maps.hpp).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace omsi::ui {

struct PbrWindowIn {
    bool* open = nullptr;
    std::string key, name;                        // the selected .sco / .sli ("" none)
    std::vector<std::filesystem::path> textures;  // its textures
    std::filesystem::path temp_dir;
    void* owner = nullptr;                        // HWND, for the folder picker
    std::function<std::uint64_t(const std::filesystem::path&)> thumb;
    std::function<int(const std::filesystem::path&)> relief;        // 0..7
    std::function<void(const std::filesystem::path&, int)> set_relief;
    std::function<void()> relief_commit;
    std::function<void(const std::string&)> status;
};
// Every frame, also with the window closed: a finished generation asks where to save its files.
void draw_pbr_window(const PbrWindowIn& in);

} // namespace omsi::ui
