#pragma once

// New maps from OMSI's own template (<OMSI>\template\NewMap, what OMSI's editor uses for "new map") and
// pasted coordinates -> [worldcoordinates] tiles.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace omsi::map {

// Reads "-34.6037, -58.3816", "-34.6037 -58.3816", Google Maps links (".../@-34.6,-58.38,17z"),
// and degrees/minutes/seconds ("34°36'13.3\"S 58°22'53.8\"W"). False when nothing usable is found.
[[nodiscard]] bool parse_lat_lon(const std::string& text, double& lat, double& lon);

// A WGS84 point on OMSI's [worldcoordinates] grid (Web Mercator z16 tiles, see latlon_from_world_grid).
struct WorldTilePos {
    std::int32_t grid_x = 0, grid_y = 0; // tile_<grid_x>_<grid_y>.map
    double local_x = 0.0, local_y = 0.0; // meters inside the tile from its south-west corner (x east, y north)
    double tile_size_m = 0.0;            // ground size of that tile
    int url_x = 0, url_y = 0;            // z16 aerial tile (Editor_LinkAerial ~x/~y)
    double center_lat = 0.0, center_lon = 0.0;
};
[[nodiscard]] WorldTilePos world_tile_from_lat_lon(double lat, double lon);

struct NewMapOptions {
    std::string folder;       // maps\<folder> (UTF-8)
    std::string friendly;     // name shown in OMSI (UTF-8); empty = folder
    std::string description;  // optional
    bool world_coordinates = false;
    double lat = 0.0, lon = 0.0; // first tile when world_coordinates
    std::filesystem::path into; // the folder it goes in ("": <OMSI>\maps, or the other disk chosen for new maps)
    bool here = false;          // in <OMSI>\maps all the same (one that is only for a while)
};

[[nodiscard]] std::filesystem::path omsi_new_map_template(const std::filesystem::path& omsi_root);
// Characters Windows / OMSI cannot have in a folder name; empty when the name is fine.
[[nodiscard]] std::string invalid_map_folder_reason(const std::filesystem::path& omsi_root, const std::string& folder);

// Copies the template into maps\<folder>, names it, and for world coordinates renames the first tile to the
// grid tile of (lat, lon) and adds [worldcoordinates]. Returns the new global.cfg (empty + error on failure).
[[nodiscard]] std::filesystem::path create_map_from_template(const std::filesystem::path& omsi_root,
                                                             const NewMapOptions& opt, std::string* error_out);

// One installed map for the map browser (maps\<folder>\global.cfg). Edit copies of older Feditor versions
// (_actual / _original / " cambios") and maps\aerials are left out.
struct MapSummary {
    std::filesystem::path dir;
    std::string folder;   // UTF-8
    std::string friendly; // [friendlyname], else [name], else folder
    bool world_coordinates = false;
    int tiles = 0;
    std::filesystem::path picture; // picture.jpg when the map has one
    std::filesystem::path real;    // on another disk: its real folder (map_elsewhere.hpp)
    bool missing = false;          // ... which is not there now
};
[[nodiscard]] std::vector<MapSummary> list_omsi_maps(const std::filesystem::path& omsi_root, bool with_missing = false);

} // namespace omsi::map
