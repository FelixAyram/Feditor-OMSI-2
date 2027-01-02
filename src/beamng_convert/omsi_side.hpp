#pragma once
// A map of OMSI as the BeamNG conversion reads it: its tiles with their ground, and its objects' models.
#include "beamng_convert/common.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/map_types.hpp"
#include "omsi/sco_types.hpp"

namespace omsi::beamng_map {

struct Tile {
    map::MapTileData d;
    std::filesystem::path file;
    double ox = 0, oy = 0, size = 300; // its south-west corner in the map, its side
    std::vector<float> h;              // 61 x 61, from the south-west
    [[nodiscard]] double ground(double x, double y) const; // outside it: of its nearest side
    [[nodiscard]] V3 place(const map::MapObjectInst& o) const; // in the map, its height over the sea
};
// Every tile; classic maps keep their own coordinates (tile 0,0 starts at 0,0).
std::vector<Tile> read_map(const std::filesystem::path& omsi_root, const std::filesystem::path& map_dir, map::GlobalMap& global, Report& rep);

struct ModelPart {
    std::string texture; // its file (UTF-8 path), "" none
    bool alpha = false;
    Part shape; // (its .material is empty)
};
struct Model {
    std::vector<ModelPart> parts;
    int locked = 0, unread = 0; // meshes that are protected (left alone), and that could not be read
    V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9}; // of all of it; with something protected, about as big as it is
};
Model read_model(const sco::SceneryObject& sc, const std::filesystem::path& omsi_root);

} // namespace omsi::beamng_map
