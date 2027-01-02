#pragma once

// "Mapas" menu windows: full-screen map browser (thumbnails grid + "+" card to create a map from OMSI's
// template), new-map wizard with pasted coordinates, coordinates -> [worldcoordinates] converter, and the
// restore points of the open map. Drawn by the editor panel every frame; actions that need the editor
// (open a map, restore a point) come back through take_request().

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace omsi::routegen {
struct Options;
}

namespace omsi::ui::map_hub {

// Set by the editor once a map is open (live map = maps\<Name>, not the edit copy).
void set_context(const std::filesystem::path& omsi_root, const std::filesystem::path& live_map_dir);

void open_browser();
[[nodiscard]] bool browser_is_open();
// "Ajustes" in the explorer: the editor's own settings window, drawn in front of it
[[nodiscard]] bool take_settings_request();
void keep_browser_behind(bool on); // the settings are open: a click on the explorer does not cover them
void open_new_map();
void open_coords();
void open_restore_points();
// "Unir mapas": two maps into a new one (map_merge_ui.cpp)
void open_merge();
void draw_merge();
[[nodiscard]] bool merge_is_open();
// A new map out of a bus line (route_import_window.cpp)
void open_route_import();
void open_route_import_line(const std::string& line); // with that line already typed
void draw_route_import();
void set_route_import_folder(const std::string& folder); // (the name already typed for the map)
// The depot file (.hof) of a map, and into the buses with it (hof_window.cpp)
void open_hof_window();
void draw_hof_window();
// What Feditor left on the disk (disk_window.cpp)
// "Borrar tiles…": several to mark in a grid, that one marked already.
void open_delete_tiles(std::int32_t gx, std::int32_t gy);
void draw_delete_tiles();
void open_disk_window();
void draw_disk_window();
// Where new maps are kept: the OMSI folder or another disk (map_place.cpp). of_a_line: one with streets and houses.
void draw_map_place(bool of_a_line);
[[nodiscard]] bool map_place_ok();
// A map that is already there, to another disk or back
void open_map_move(const std::filesystem::path& live, bool back);
void draw_map_move();
[[nodiscard]] bool map_move_open();
void refresh_browser(); // reads the list of maps again
// What no map uses in the OMSI folder (cleaner_window.cpp)
void open_cleaner_window();
void draw_cleaner_window();
[[nodiscard]] bool cleaner_window_open();
// Maps to and from Proton Bus Simulator (proton_window.cpp)
void open_proton_window(bool import);
// The same window by what is converted: maps or buses, into OMSI or out of it
void open_convert_window(bool buses, bool to_omsi = true);
void draw_proton_window();
[[nodiscard]] bool proton_window_open();
// <OMSI>\maps of the browser (its own OMSI folder if one was chosen there)
[[nodiscard]] std::filesystem::path maps_folder();
// The error logs, ready to be sent (send_log_window.cpp)
void open_send_log_window();
void draw_send_log_window();
// The Workshop: buses to download and lines people share (workshop_window.cpp)
void open_workshop_window(bool on = true);
[[nodiscard]] bool workshop_open();
void draw_workshop_window();
// A line somebody shared, made here as a map of that name (route_import_window.cpp). False: another one is being made.
bool start_shared_map(omsi::routegen::Options opt, const std::string& title);
// The preview for a map of a place, without a line: its streets that many metres round.
void open_place_preview(const std::string& folder, const std::string& friendly, double lat, double lon, int around);
// The full-screen preview of what a line's map will have (route_preview_window.cpp). start: called with the options and
// the changes made there once the user confirms; the import window calls open, map_hub::draw draws it.
void open_route_preview(const omsi::routegen::Options& opt, std::function<void(const omsi::routegen::Options&)> start);
void draw_route_preview();
[[nodiscard]] bool route_preview_is_open();
// a combo with the installed .bus files (route_import_window.cpp); true when another one was chosen
bool route_bus_combo(const char* id, std::string& bus);
[[nodiscard]] std::filesystem::path live_map_dir();
void request_set_bus(const std::string& bus);
void request_set_traffic(const std::string& map, const std::string& depot); // of another map, into the open one (ai_source.hpp)
// for map_merge_ui.cpp
[[nodiscard]] std::filesystem::path omsi_root_for_merge();
void request_open_map(const std::filesystem::path& global_cfg);
void request_reload_map(); // the open one, from its live files (unsaved edits are dropped)

// Draw whatever is open. Call inside an ImGui frame.
void draw();

struct Request {
    enum class Kind { None, OpenMap, RestorePoint, SetGeoRef, SetBus, SetTraffic, Reload, OpenBeamng } kind = Kind::None;
    std::filesystem::path global_cfg; // OpenMap
    std::filesystem::path omsi_root;  // OpenMap: another OMSI folder than the open one (empty = the same)
    bool view_only = false;           // OpenMap: only to look at
    bool play = false;                // OpenMap: and the ways of playing, once it is there
    std::string ai_map, ai_depot;     // SetTraffic
    std::string point_id;             // RestorePoint
    std::string bus;                  // SetBus: the .bus of the open map's timetable
    double lat = 0.0, lon = 0.0;      // SetGeoRef: the spot under the camera
    int then = 0;                     // SetGeoRef: what to run after (GeoThen)
};
[[nodiscard]] Request take_request();

// Classic (non [worldcoordinates]) maps have no place on Earth until the user gives one: asked before any aerial /
// Google download. The answer comes back as Request::Kind::SetGeoRef; "then" is what to run once it is set.
enum GeoThen { kGeoThenNone = 0, kGeoThenAerial = 1, kGeoThenGoogle3d = 2 };
void open_geo_ref(int then);
// Set by the editor after it stored the coordinates: one consumer per action (returns true once).
void set_geo_redo(int then);
[[nodiscard]] bool take_geo_redo(int then);

// Shown in the restore window after the editor applied a point / created one.
void set_status(const std::string& utf8);

} // namespace omsi::ui::map_hub
