#pragma once

// Where the aerial photos of a generated map come from, to choose from a list.

#include "omsi/map_geo_tools.hpp"

namespace omsi::ui {

// A combo of the width set by SetNextItemWidth, with a tooltip on every line and, below, what there is to say of the
// chosen one. True when the choice changed. (src/ui/provider_picker.cpp)
bool draw_aerial_picker(const char* id, map::SatelliteProvider& p);

} // namespace omsi::ui
