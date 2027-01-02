#pragma once
// Does every lane of a map run on into the next one? A car of the game's traffic goes from one [path] to another where the
// first one's end lies on the second one's start: with a step sideways, in height or in direction between them it brakes,
// hovers or is taken off the road. And does any wall or parapet stand across a lane? Both are asked of the map as it was
// written: its tiles, its splines and its crossings.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "omsi/map_types.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

struct LaneEnd {
    V2d p, d; // where, and the way it is driven there
    double z = 0;
};
struct LaneRun { // one lane, as it is driven
    LaneEnd from, to;
    double length = 0;
    int typ = 0; // 0 cars, 1 people on foot, 2 rails
    double radius = 0;     // of a curve of more than 20 degrees; 0: none
    bool crossing = false; // a [path] of an object, not of a street
    std::string of;        // its file and id, for the report
    std::int32_t id = 0;   // of its spline or object
    int path = 0;          // which [path] of it
    bool back = false;     // driven against the way it is written
    std::int32_t gx = 0, gy = 0; // the tile it is on
    std::vector<V2d> way;  // its points, some 4 m apart in a bend; a straight one: its ends
};

struct LaneGap {
    enum What : signed char { aside, step, bend, none, tight } what = none; // off sideways or along, in height, in direction; nothing there, though the lane beside it runs on; a turn on the spot
    std::size_t run = 0, next = 0; // (next: what it nearly meets)
    bool at_end = true;            // its end finds no start; else its start finds no end
    double by = 0;                 // metres, or degrees
};
struct LaneLimits {
    double aside = 0.35, step = 0.15, bend = 12; // m, m, degrees: more than that is seen, or stops a car
    double tight = 2.0;                          // no car turns in less
    double near_ = 4.5;                          // so near and not on it: meant to meet
};
// The places where two lanes ought to meet and do not. What simply ends (a dead end, the edge of the map) is not one of them.
[[nodiscard]] std::vector<LaneGap> lane_gaps(const std::vector<LaneRun>& v, const LaneLimits& lim = {});

struct WallHit { // a wall across a lane
    V2d p;
    double z = 0;
    std::string wall, lane;
};
struct MapCheck {
    std::vector<LaneRun> lanes;
    std::vector<LaneGap> gaps;
    std::vector<WallHit> walls; // one for each pair of wall and lane (a wall cut in two counts twice)
    double wall_m = 0;          // and how long, all of it
};
// Of tiles given one after the other, each with the place of its corner, until there is none.
[[nodiscard]] MapCheck check_tiles(const std::function<std::optional<std::pair<map::MapTileData, V2d>>()>& next, bool lanes_alone = false);
// Reads the map's tiles (all of them). stop: true: no more of it is wanted.
[[nodiscard]] MapCheck check_map(const std::filesystem::path& omsi_root, const std::filesystem::path& map_dir, const std::function<bool()>& stop = {}, bool lanes_alone = false); // (without what is wrong with them)
[[nodiscard]] std::string told(const MapCheck& c, std::size_t most = 12); // a line for the log, and the worst places

} // namespace omsi::routegen
