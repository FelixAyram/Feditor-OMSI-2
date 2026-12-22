#pragma once
// A crossing as the aerial photo shows it: what of its shape can be read there, for the crossing tool to follow.
#include <functional>
#include <vector>

#include "omsi/junction_gen.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

using SeenAt = std::function<Rgb(V2d)>; // the photo's colour at a place (the arms' own coordinates)

struct AerialCross {
    std::vector<float> radii; // by corner (between road i and i + 1), 0 where the photo does not tell
    V2d shift;                // the photo lies this far off the map
    int told = 0;
};
[[nodiscard]] AerialCross read_aerial_cross(const std::vector<editor::JunctionArmInfo>& arms, const SeenAt& seen, float usual);

} // namespace omsi::routegen
