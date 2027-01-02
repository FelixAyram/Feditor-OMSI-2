#pragma once
// A bus line over the lanes of a map that is there already: which [path]s it drives along, one after the other, and where
// on them its stops are. For a line added to a map (route_map_gen_addline.inc.cpp): nothing of the map's own is changed.
#include <cstddef>
#include <utility>
#include <vector>

#include "routegen/graph.hpp"
#include "routegen/lane_check.hpp"

namespace omsi::routegen {

struct Followed {
    std::vector<std::size_t> runs; // lanes of the map, in the order they are driven
    double from = 0, to = 0;       // metres of the drawn way it begins and ends at
    std::vector<std::pair<double, double>> marks; // metres of the drawn way, metres driven: now and then (a way round is longer)
};
// The whole way is judged at once: the lanes near each place of it, and how far it is from one to the next along them. Where
// the map has no street of it the way is cut: a part for each stretch. left: one drives on the left.
[[nodiscard]] std::vector<Followed> follow_way(const std::vector<LaneRun>& lanes, const std::vector<V2d>& way, bool left);

struct StopAt {
    std::size_t stop = 0; // of `want`
    int pole = -1;        // of `poles`
    std::size_t run = 0;  // of Followed::runs: the how manieth
    double in = 0;        // metres into that lane
    double at = 0;        // metres from the start of the part
};
struct WantedStop {
    V2d p;
    double at = 0; // metres along the drawn way
};
// Each stop of the line at a pole the map has: on the side the doors open to, in the line's order, none of them twice in a row.
[[nodiscard]] std::vector<StopAt> stops_on(const std::vector<LaneRun>& lanes, const Followed& f, const std::vector<WantedStop>& want, const std::vector<V2d>& poles, bool left);

// A street of a tile being added: is what is left of it worth laying? Of one cut at the old map's streets a scrap of
// less than 2 m is not; one that is whole, from a crossing to the next, always is - without it both lack a mouth.
inline bool worth_laying(double length, bool whole_a, bool whole_b) { return length >= 2 || (whole_a && whole_b); }

} // namespace omsi::routegen
