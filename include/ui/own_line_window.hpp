#pragma once
// «Armá tu línea»: a line nobody publishes, marked on the map by hand (own_line_window.cpp, routegen/own_line.hpp).
#include <functional>
#include <string>
#include <vector>

#include "omsi/route_map_gen.hpp"

namespace omsi::ui::map_hub {

// cc, ref: the country and the number looked for ("" none). photo: whose aerial pictures. use: called with the line's ways
// once the user wants them in the map.
void open_own_line(const std::string& cc, const std::string& ref, map::SatelliteProvider photo, std::function<void(const std::vector<omsi::routegen::LineVariant>&)> use);
// Whose aerial pictures and streets are on the screen, as their owners ask to be named.
[[nodiscard]] std::string map_credit(map::SatelliteProvider photo);
void draw_own_line();
[[nodiscard]] bool own_line_is_open();

} // namespace omsi::ui::map_hub
