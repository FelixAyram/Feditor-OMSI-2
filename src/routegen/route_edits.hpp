#pragma once
// Applies a preview's changes to the OSM data, for the preview itself and for the generator alike.
#include "omsi/route_edits.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

// Which side(s) of the way have a bike lane, by its tags (cycleway, cycleway:left / :right / :both; lane, track,
// opposite_lane, opposite_track; "opposite_*" on the left of a one-way street, the right where one drives on the left):
// 0 none, 1 left, 2 right, 3 both.
[[nodiscard]] int cycle_sides(const Tags& t, bool left_hand);
// Rewrites the ways' tags: lanes / lanes:forward / lanes:backward / oneway (and drops width, turn:lanes... that would
// contradict them), and "feditor:cycle" = 0..3 on every drivable way that has or gets a bike lane (0 also where
// e.cycleways is off). classify() (graph.cpp) reads only "feditor:cycle". Call it once, before build_network.
void apply_edits(OsmData& d, const RouteEdits& e, bool left_hand);

} // namespace omsi::routegen
