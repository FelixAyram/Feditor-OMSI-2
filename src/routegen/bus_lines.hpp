#pragma once
// Every bus line of the metropolitan area of Buenos Aires (city, conurbano and La Plata) in one go.
// Ported from OpenAgus src/bus_lines.rs (AGPL-3.0, see NOTICE.md).
#include <string>
#include <vector>

#include "omsi/route_map_gen.hpp"

namespace omsi::routegen {

// The ways of every line as OpenStreetMap has them: ref is the line's number, place says which one where a municipal
// number (500 and up) is used by several towns. line: only that number ("" all). Blocking.
[[nodiscard]] std::vector<LineVariant> lines_of_buenos_aires(const std::string& line, std::string& err);
// The same from an Overpass reply ("out tags bb").
[[nodiscard]] std::vector<LineVariant> read_buenos_aires(const std::string& reply, std::string& err);

} // namespace omsi::routegen
