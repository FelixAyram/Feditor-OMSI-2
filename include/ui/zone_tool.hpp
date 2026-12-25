#pragma once
// Terrain -> "Zona real": a tile, a rectangle or a freehand outline on the open map, what the real place has inside it
// drawn over the ground, and the button that makes it (routegen/zone.hpp).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "omsi/map_tile_layout.hpp"

namespace omsi::ui::zone_tool {

using XY = std::pair<float, float>; // the editor's metres

struct Context { // the open map, set every frame (the pointers live as long as it)
    std::filesystem::path omsi_root, live_map_dir;
    const map::GlobalMap* global = nullptr;
    const map::MapTileLayout* layout = nullptr;
    double ref_lat = 0, ref_lon = 0;
    float ox = 0, oy = 0; // the editor's metres + these = the tile grid's
    bool view_only = false;
};
void set_context(const Context& c);
// Between that map's metres and the Earth (lat, lon); near_: some place of the map not far away.
[[nodiscard]] std::optional<std::pair<double, double>> earth_of(XY p);
[[nodiscard]] std::optional<XY> map_of(double lat, double lon, XY near_);

// The sub-tab's contents. unsaved: the open map has changes that are not saved yet.
void draw_tab(bool unsaved);

// The mouse over the map while the sub-tab is open. at: where it points on the ground.
void mouse(const std::optional<XY>& at, bool down, bool over_ui);
// The outline and what was found inside. line: along the ground; dot: a mark of r pixels.
void paint(float cam_x, float cam_y, const std::function<void(const std::vector<XY>&, bool closed, std::uint32_t col, std::uint32_t fill)>& line,
           const std::function<void(float x, float y, float r, std::uint32_t col)>& dot);

// A zone is made and waits to be put into this map: the app saves its changes, calls put() and reads the map again.
[[nodiscard]] bool waiting(const std::filesystem::path& live_map_dir);
bool put();                         // true: the map's files changed
void could_not_save();              // it was not possible to save first: asked again with a button
struct Spot {
    float x = 0, y = 0, z = 0;
};
[[nodiscard]] std::optional<Spot> take_go(); // where to look once the map is open again

} // namespace omsi::ui::zone_tool
