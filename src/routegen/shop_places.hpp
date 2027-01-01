#pragma once
// Overture's places: which shops there are where OpenStreetMap has few. Read by shop_places.inc.cpp (part of footprints.cpp, whose
// archives and tiles they come in too), told apart by shop_fronts.cpp.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "routegen/osm_data.hpp"

namespace omsi::routegen {

struct PlaceSeen {
    std::uint64_t key = 0;
    double lat = 0, lon = 0;
    std::string kind, fine;
    float sure = 0;    // 0..1
    bool open = true;  // (not: closed for good or for a time)
};
// The places in the map tiles (of some two kilometres a side) the boxes reach into. False: none could be had. Blocking; kept on disk.
[[nodiscard]] bool load_places(const std::vector<Box>& boxes, const std::filesystem::path& cache, const std::function<bool()>& stop, std::vector<PlaceSeen>& out, std::string& err);
void places_of_tile(const std::vector<std::uint8_t>& tile, int x, int y, std::vector<PlaceSeen>& out); // (its bytes, unpacked; x and y of zoom 14)

} // namespace omsi::routegen
