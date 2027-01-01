#pragma once
// What a street has along it by rule, for who puts it there and for who keeps off it: its lamps, and the footways that lie on the ground.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen {

// Is it said to be without lamps?
[[nodiscard]] inline bool unlit(const Tags& t) {
    const std::string& l = tag(t, "lit");
    return l == "no" || l == "disused";
}

struct LampSpot {
    double s = 0;      // metres along the street
    int side = 1;      // of it: -1 the left, 1 the right
    double out = 0.45; // from the edge of the asphalt to its foot
    bool mine = true;  // false: it lights this street from beside another one, which has it
    bool twin = false; // between the two halves of an avenue, an arm over each
    int told = -1;     // which of the mapped ones it is (-1: of the row)
};

// Are the lamps mapped along a street all it has? (A street mapped by halves would lose those of the other one.)
[[nodiscard]] inline bool enough_lamps(const Edge& e, const std::vector<LampSpot>& told) {
    if (told.empty() || static_cast<double>(told.size()) * 60 < e.length) return false;
    double was = 0, gap = 0;
    for (const auto& l : told) gap = (std::max)(gap, l.s - was), was = l.s;
    return (std::max)(gap, e.length - was) <= 75;
}

// Where a street's lamps stand, in order. told: the ones mapped along it (lamps_by_street): those, when they are all there are;
// else the usual row, on the one side and the other in turn; none where the map says it is dark.
[[nodiscard]] inline std::vector<LampSpot> lamp_spots(const Edge& e, const std::vector<LampSpot>& told = {}) {
    std::vector<LampSpot> v;
    if (e.inner || e.pieces.empty() || e.cls.side_dm() == 0) return v;
    if (enough_lamps(e, told)) {
        for (const auto& l : told)
            if (l.mine) v.push_back(l);
        return v;
    }
    if (unlit(e.tags)) return v;
    int n = 0;
    for (double s = 9; s <= e.length - 4; s += e.cls.rank >= 2 ? 34 : 30) {
        int side = (n++ & 1) ? 1 : -1;
        if ((side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 10) side = -side; // (not on a median with no room for it)
        v.push_back({s, side});
    }
    return v;
}

// Does a footway lie on the ground, so that it is painted there? Not on a bridge, in a tunnel, nor inside a building.
[[nodiscard]] inline bool on_ground(const Tags& t) {
    const auto yes = [&](const char* k) {
        const std::string& v = tag(t, k);
        return !v.empty() && v != "no";
    };
    return !yes("bridge") && !yes("tunnel") && !yes("indoor") && std::atoi(tag(t, "layer").c_str()) == 0;
}

} // namespace omsi::routegen
