#pragma once
// Streets as they really bend: OpenStreetMap has a curve as a handful of points on it, joined by straight lines.
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen {

// The curve through a street's points, as a line of points close enough together to be the curve itself. Long straight
// stretches stay straight and real corners stay corners (rounded a little). before / after: the point the street goes on
// to past its ends (a crossing in the middle of a bend), null where it ends or turns.
[[nodiscard]] std::vector<V2d> smooth_line(const std::vector<V2d>& p, const V2d* before, const V2d* after);

// Bends tighter than r opened as far as that goes, no point of the line more than `most` from where it was: a street is
// drawn round a corner, or over to a bus station's lane, in a few metres nobody could drive. False: nothing changed.
bool open_bends(std::vector<V2d>& p, double r, double most);

// The same for a bend that cutting its corner does not open, a hairpin above all: it grows outward as well as inward. Its
// ends stay where they are. False: nothing changed.
bool round_out(std::vector<V2d>& p, double r, double most);

// Two streets that only meet each other, p ending where q begins: a bend right there is made a curve that takes a bit of
// each (they meet in its middle). False when there is none, or it is a corner.
bool round_joint(std::vector<V2d>& p, std::vector<V2d>& q);

struct Arc { // a stretch of road: straight (r 0) or a curve (r > 0 to the right)
    V2d p, d;
    double len = 0, r = 0;
};
// two arcs from p along t to q arriving along w
bool biarc(V2d p, V2d t, V2d q, V2d w, Arc& a, Arc& b);
// A line of points as few arcs that run into each other without a kink, never further than tol from it.
[[nodiscard]] std::vector<Arc> fit_arcs(const std::vector<V2d>& line, double tol);

} // namespace omsi::routegen
