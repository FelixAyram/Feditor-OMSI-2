#pragma once
// The streets of a whole region kept on this disk (Geofabrik's OpenStreetMap extracts, .osm.pbf), for when no server answers.
#include "routegen/osm_data.hpp"

namespace omsi::routegen {

// Whether a region kept in `cache`/regiones has all of the boxes.
[[nodiscard]] bool region_covers(const std::filesystem::path& cache, const std::vector<Box>& boxes);
// What fetch_features asks the servers for, out of that file.
[[nodiscard]] bool read_region(const std::filesystem::path& cache, const std::vector<Box>& boxes, OsmData& d, std::string& err, const Job* job);
// A relation with its ways and nodes, out of whichever kept region has it.
[[nodiscard]] bool read_region_relation(std::int64_t id, OsmData& d, const Job* job);
// The map being made is there: which region it needs is looked up on a thread of its own (region_offer()).
void look_up_region(const std::filesystem::path& cache, const std::vector<Box>& boxes);
void note_region_used();

} // namespace omsi::routegen
