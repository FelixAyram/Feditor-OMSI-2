#pragma once
// What the user changed in the route's preview (route_preview_window.cpp) before the map is generated.
// A stretch of street is a pair of OSM node ids, the smaller one first (see edit_seg): a street can be taken, left out
// or go without houses from one corner to the next.
#include <cstdint>
#include <iosfwd>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace omsi::routegen {

using EditSeg = std::pair<std::int64_t, std::int64_t>;
[[nodiscard]] inline EditSeg edit_seg(std::int64_t a, std::int64_t b) { return a < b ? EditSeg{a, b} : EditSeg{b, a}; }

struct LaneEdit { // per OSM way, along / against its nodes' order; -1: as the map has it
    int fwd = -1, back = -1;
    int cycle = -1; // bike lane: 0 none, 1 left, 2 right, 3 both sides (left / right looking along the way)
    [[nodiscard]] bool empty() const { return fwd < 0 && back < 0 && cycle < 0; }
    bool operator==(const LaneEdit&) const = default;
};

struct RouteEdits {
    std::set<EditSeg> add;      // generated although the generator would leave them out
    std::set<EditSeg> drop;     // not generated (never the line's own streets)
    std::set<EditSeg> no_house; // nothing built along these
    std::map<std::int64_t, LaneEdit> lanes;
    std::set<std::pair<int, int>> add_tiles, drop_tiles; // the map's tiles (grid x, grid y): besides the route's / left out
    std::set<std::string> ai_skip;                       // lines (ref) not wanted as AI traffic
    std::map<std::string, std::string> line_bus;         // line (ref) -> "Vehicles\\...\\x.bus"; the others: Options::bus
    std::vector<std::int64_t> depot;                     // chosen by hand: the two nodes of its street, then the ones its way
                                                         // to where the line begins goes by. Empty: the generator chooses
    std::set<EditSeg> depot_add;                         // which of `add` are there for its ways
    std::set<std::pair<int, int>> depot_tiles;           // the same of add_tiles
    bool cycleways = true;                               // bike lanes as OpenStreetMap has them
    bool side_houses = true;                             // houses along the streets of `add` too
    bool operator==(const RouteEdits&) const = default;
    [[nodiscard]] bool empty() const { return *this == RouteEdits{}; }
};

// As text lines, each one starting with "ed " (the map's recipe keeps them; read_edits skips any other line).
void write_edits(std::ostream& f, const RouteEdits& e);
void read_edits(std::istream& f, RouteEdits& e);

} // namespace omsi::routegen
