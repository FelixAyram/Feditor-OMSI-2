#pragma once
// What grows or lies on the ground anywhere in the world, where OpenStreetMap says nothing: the ESA WorldCover 2021 map
// (Sentinel's, 10 m; CC BY 4.0) with OpenStreetMap's own woods, marshes, sands and rocks over it, as the Overture Maps
// Foundation serves both in the "base" tiles of its releases (land_cover.inc.cpp). No account, no key; kept on disk.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "routegen/osm_data.hpp"

namespace omsi::routegen {

enum class Land : std::uint8_t { none, forest, shrub, grass, crop, wetland, barren, urban, snow, sand, rock }; // none: water, or not known

struct LandCover {
    static constexpr int kZoom = 12, kSide = 1024; // a tile of theirs, and how many points a side of it here: some 6 m each
    std::map<std::pair<int, int>, std::vector<std::uint8_t>> tiles;
    [[nodiscard]] bool empty() const { return tiles.empty(); }
    [[nodiscard]] Land at(double lat, double lon) const;
};
[[nodiscard]] Land land_named(const std::string& subtype);
// The points of a tile, from its Mapbox vector tile (not packed). Empty: it is broken or tells nothing.
[[nodiscard]] std::vector<std::uint8_t> read_land(const std::vector<std::uint8_t>& mvt);
// All that reaches into the boxes. False: nothing could be had (err says why). Blocking; stop() is asked often.
// late(): from then on nothing more is asked for, only what is kept is read.
[[nodiscard]] bool load_land_cover(const std::vector<Box>& boxes, const std::filesystem::path& cache, const std::function<bool()>& stop, LandCover& out, std::string& err, const std::function<bool()>& late = {});

} // namespace omsi::routegen
