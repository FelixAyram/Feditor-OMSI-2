#pragma once
// The asphalt of a crossing from the streets that run through it: where they are, where the links need room and the
// round corners between the roads - one outline with the medians and islands left open in it - instead of one plate
// stretched from corner to corner.
#include <functional>
#include <vector>

namespace omsi::editor {

struct PlatePt {
    float x = 0.f, y = 0.f;
};
struct PlateMouth { // a road's end: its middle line's point there, the way out along it, its edges (right of the way out)
    float x = 0.f, y = 0.f, dx = 0.f, dy = 0.f, ul = 0.f, ur = 0.f;
};
struct PlateStrip {
    std::vector<PlatePt> p;
    float half = 0.f;
    bool over = false; // room a vehicle needs: no cut takes it away
};
struct PlateShape {
    bool ok = false;
    const char* why = "";
    int lost = -1; // the road that would not show
    std::vector<int> order;                   // the mouths as the outline meets them, anticlockwise
    std::vector<std::vector<PlatePt>> corner; // after mouth order[i]: the kerb from its left edge to the next one's right edge
    std::vector<char> open;                   // corner i: the two roads lie side by side, no kerb between them
    std::vector<char> off_a, off_b;           // corner i's first / last stretch runs along that road's edge past its mouth: no kerb there
    std::vector<std::vector<PlatePt>> holes;  // clockwise: the islands
    // the ground as distances to its rim, under 0 on the asphalt (a point every `step`), the roads' ends drawn on
    std::vector<float> field;
    float fx = 0.f, fy = 0.f, step = 0.25f;
    int fw = 0, fh = 0;
    [[nodiscard]] float at(float x, float y) const;
    std::vector<PlatePt> floor; // (only where two roads' ends cross each other) the asphalt's outline as it is
};
struct PlateDisc {
    float x = 0.f, y = 0.f, r = 0.f;
};
// fills: ground that is asphalt too (the round corners). seal: gaps narrower than twice this are closed.
// hole_min: an island smaller than this (m2) is left out. isle: a round island nothing goes over (r 0: none).
// cuts: ground that is no asphalt whatever street is drawn there (behind a kerb that is known).
[[nodiscard]] PlateShape plate_shape(const std::vector<PlateMouth>& mouths, const std::vector<PlateStrip>& strips,
                                     const std::vector<std::vector<PlatePt>>& fills, float seal, float hole_min, PlateDisc isle = {},
                                     const std::vector<std::vector<PlatePt>>& cuts = {});
// A kerb that goes a little way aside and at once back again (two streets' edges a hand's breadth apart, the squares the
// ground is drawn with): one line between the two. Its ends stay; nothing moves farther than 0.3 m.
void plate_even(std::vector<PlatePt>& kerb);
// What is left of an outline where there is room (metres to spare at x, y; under 0: none), without parts under 0.7 m wide:
// anticlockwise outlines of `least` m2 or more.
[[nodiscard]] std::vector<std::vector<PlatePt>> plate_carve(const std::vector<PlatePt>& rim, const std::function<float(float, float)>& room, float least);

} // namespace omsi::editor
