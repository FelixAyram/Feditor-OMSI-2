#pragma once
// Railways up in the air, the decisions only: how high the track runs over its bridges, which of a deck's edges have their
// parapet, and where a line's track has to be cut. What carries the decks is in bents.hpp.
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen {

struct DeckPoint { // of a track, `step` metres from the next one
    double ground = 0;  // as high as the ground is there
    double over = -1e9; // the least its rails need (a street passes under them)
    int deck = 0;       // 0 on the ground, 1 up by its layer alone, 2 the map says bridge, 3 a viaduct, or a light railway's bridge
    double beside = -1e9; // as high as the deck right beside it is (level_decks)
};
// A track that ends up on a bridge, on another one: how high that one's bridge is there. (Not a number: nothing goes on there.)
struct DeckEnds {
    double a = std::numeric_limits<double>::quiet_NaN(), b = a;
};
struct DeckProfile {
    std::vector<double> z;    // the ground smoothed; under a bridge, straight from one bank to the other
    std::vector<double> lift; // and how much the rails are over that (what share_lifts passes on)
};
// slope: the steepest such a line climbs. A long real bridge keeps kDeckHigh over the ground away from its ends; one that
// runs along over a street is kFrameHigh higher there: its piers are frames, and the buses go under those.
inline constexpr double kDeckHigh = 6.0, kDeckBank = 2.0, kFrameHigh = 1.8;
[[nodiscard]] DeckProfile deck_profile(const std::vector<DeckPoint>& v, double step, double slope = 0.025, const DeckEnds& ends = {});

struct DeckRun { // one track
    std::vector<V2d> p;
    std::vector<DeckPoint> at;
    double step = 5, slope = 0.025;
    DeckEnds ends;
    DeckProfile is;
};
// Makes `is` of each. Decks that touch are one viaduct: what one of them needs, the one beside it goes as high.
void level_decks(std::vector<DeckRun>& runs);

// Where a street lies under a track for longer than it takes to cross it.
[[nodiscard]] std::vector<char> runs_along(const std::vector<char>& over, double step);

struct DeckAxis { // a place on a deck's axis: `half` from there to its edge
    V2d p, d;
    double z = 0, half = 0;
};
// Which edges of a stretch of a railway's deck are free, with nothing as high close beside: 1 the left one, 2 the right one.
[[nodiscard]] int free_sides(const std::vector<DeckAxis>& along, const std::vector<DeckAxis>& others);
// A track that lies on a street's bridge with towers of its own, or on a lower deck of it: that one holds it, no pier does.
[[nodiscard]] bool held_by(const DeckAxis& track, const DeckAxis& bridge);
inline constexpr double kRimOut = 3.5; // from the track's axis to the outside of a deck's parapet

// Of the ends of parapets, those where none goes on (within `near_`): each gets its post.
[[nodiscard]] std::vector<std::size_t> lone_ends(const std::vector<V2d>& ends, double near_ = 0.9);

// The nodes of a line where its track is of another kind than before. kind(a, b): -1 not known, it does not count.
[[nodiscard]] std::vector<std::int64_t> track_breaks(const std::vector<std::int64_t>& nodes, const std::function<int(std::int64_t, std::int64_t)>& kind);

} // namespace omsi::routegen
