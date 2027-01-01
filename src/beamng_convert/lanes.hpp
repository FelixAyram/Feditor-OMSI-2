#pragma once
// The ways cars drive in a map of OMSI, as lines in the map.
#include "beamng_convert/omsi_side.hpp"

namespace omsi::beamng_map {

struct Lane {
    std::vector<V3> line; // the way it is driven
    double width = 3;
    bool both = false;    // both ways on the same lane
};
// The ways over a crossing that a traffic light holds back.
struct LitWay {
    const map::MapObjectInst* crossing = nullptr;
    int light = 0;
    std::vector<V3> line; // the way it is driven
};
std::vector<LitWay> lit_ways(const std::vector<Tile>& tiles);
std::vector<Lane> car_lanes(const std::vector<Tile>& tiles, bool rails);
// Those that go on one in the other made one, and no more points than their bends need.
std::vector<Lane> join_lanes(std::vector<Lane> lanes);

} // namespace omsi::beamng_map
