#pragma once

// "Mapas" menu windows: full-screen map browser (thumbnails grid + "+" card to create a map from OMSI's
// template), new-map wizard with pasted coordinates, coordinates -> [worldcoordinates] converter, and the
// restore points of the open map. Drawn by the editor panel every frame; actions that need the editor
// (open a map, restore a point) come back through take_request().

#include <filesystem>
#include <string>

namespace omsi::ui::map_hub {

// Set by the editor once a map is open (live map = maps\<Name>, not the edit copy).
void set_context(const std::filesystem::path& omsi_root, const std::filesystem::path& live_map_dir);

void open_browser();
void open_new_map();
void open_coords();
void open_restore_points();
// "Unir mapas": two maps into a new one (map_merge_ui.cpp)
void open_merge();
void draw_merge();
[[nodiscard]] bool merge_is_open();
// for map_merge_ui.cpp
[[nodiscard]] std::filesystem::path omsi_root_for_merge();
void request_open_map(const std::filesystem::path& global_cfg);

// Draw whatever is open. Call inside an ImGui frame.
void draw();

struct Request {
    enum class Kind { None, OpenMap, RestorePoint } kind = Kind::None;
    std::filesystem::path global_cfg; // OpenMap
    std::string point_id;             // RestorePoint
};
[[nodiscard]] Request take_request();

// Shown in the restore window after the editor applied a point / created one.
void set_status(const std::string& utf8);

} // namespace omsi::ui::map_hub
