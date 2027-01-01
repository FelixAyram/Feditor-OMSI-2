// A building whose wall stands on the sidewalk goes back from it, it is not lost (massing.hpp, pull_walls). Part of the self test.
#include "routegen/massing.hpp"

static void checks_pared(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    const auto taken = [](V2d p) { return p.y < 1.4; }; // a street along the south
    const std::vector<V2d> box{{0, 0}, {40, 0}, {40, 20}, {0, 20}};
    const auto a = pull_walls(box, taken);
    bool clear = a.size() == 4;
    for (const V2d p : a) clear = clear && p.y >= 1.4;
    check("wall on the sidewalk: drawn in, and only as far as it takes", clear && ring_area(a) > 40 * 18.2 && ring_area(a) < 40 * 18.6);
    const std::vector<V2d> ell{{0, 0}, {40, 0}, {40, 30}, {30, 30}, {30, 12}, {0, 12}};
    const auto b = pull_walls(ell, taken);
    check("wall on the sidewalk: an L stays an L", b.size() == 6 && std::fabs(ring_area(b) - (ring_area(ell) - 40 * 1.5)) < 12);
    check("wall on the sidewalk: nothing in the way, nothing changed", pull_walls(box, [](V2d) { return false; }).size() == 4);
    const auto c = pull_walls(box, [](V2d p) { return p.x > 18 && p.x < 22; }); // a street right through it
    check("wall on the sidewalk: a street right through it is not drawn back from", c.size() == 4 && std::fabs(ring_area(c) - 800) < 1);
    check("wall on the sidewalk: what is all street is nothing", pull_walls({{0, 0}, {8, 0}, {8, 6}, {0, 6}}, [](V2d p) { return p.y < 5; }).empty());
}
