#pragma once
// What stands on a building's roof and stands out of its fronts, and the roof the map says it has: the decisions only
// (what, where, how many), as plain functions. house_shapes.cpp draws them (rooftop.inc.cpp).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/city_look.hpp"

namespace omsi::routegen {

using TagOf = std::function<const std::string&(const char*)>; // a building's tag of that name, "" where it has none

// Its roof by its tags; what Overture says comes under the same names.
[[nodiscard]] RoofTold roof_told(const TagOf& tag);
// The map's height goes up to the roof's top: how high the eaves are then. Never lower than its storeys need.
[[nodiscard]] double eaves_of(double height, double floors, const RoofTold& r);
// What it is for (House::use)
[[nodiscard]] char use_of(const TagOf& tag);

// How the roofs of a place are used. Shares, 0..1.
struct Habits {
    const char* id; // the looks whose id begins with it
    float solar, dish, aerial, window, laundry; // panels, dishes, television aerials, windows in the slope, clothes lines
    bool walked;    // one goes up there: a stair hut, a parapet as high as a railing
};
[[nodiscard]] const Habits& habits_of(const CityLook& l);

// Triangles a building may take: its trims by its storeys and the way round it (m), what stands on its roof by that
// one's area. gap: how far from the street it is.
[[nodiscard]] int trim_budget(int floors, double round);
[[nodiscard]] int roof_budget(double area, int floors, double gap);

// ---- a flat roof ----
struct RoofThing {
    // hut: over the stairs or the lift; drum, cube: water tanks; plant: a large cooling unit; split: a small one; lattice: a mast;
    // cell: a telephone company's; strip, dome: skylights; vent: a chimney of sheet iron, stack: a row of
    // walled ones
    enum Kind : signed char { hut, drum, cube, plant, split, duct, lattice, aerial, cell, dish, solar, strip, dome, vent, stack, lawn, hedge, bush, pergola, laundry } kind = hut;
    V2d c, u;                   // its middle; along it: its front looks to the right of u
    double w = 1, d = 1, h = 1; // along u, across, up
    double z = 0;               // its foot over the roof (on a hut)
    int look = 0;               // which of its pictures
};
[[nodiscard]] int triangles_of(const RoofThing& t);
struct RoofAsk {
    std::vector<V2d> ring; // the outline, counter-clockwise
    int floors = 1;
    char use = 0;          // House::use
    unsigned seed = 0;
    float ac = 0;
    char tank = 0;
    Habits habits{};
    double lat = 45;       // panels look to the equator
    int most = 90;         // triangles
    std::function<bool(V2d)> taken; // something stands there already: a tower of the same building
    std::function<bool(V2d)> green; // the aerial has plants there
};
// All of it inside the outline by 0.8 m at least, nothing on another thing. The same every time.
[[nodiscard]] std::vector<RoofThing> plan_rooftop(const RoofAsk& q);
constexpr double kRoofEdge = 0.85; // how far from the outline
constexpr double kLeastRoof = 60;  // m2: a smaller one stays empty

// ---- the walls of tall buildings ----
struct BalconyRow { // one column of balconies: metres along the wall
    double s0 = 0, s1 = 0;
    int bays = 1;   // how many flats' width it is
};
enum class Balconies : signed char { single, pairs, along }; // one bay each, two, all along the wall
// Where they are on a wall so long. The bays are the drawn walls' own (3.5 m or so), so each is before a window.
[[nodiscard]] std::vector<BalconyRow> balcony_rows(double len, Balconies how, unsigned seed);
[[nodiscard]] inline int bays_of(double len) { return len / 3.5 + 0.5 < 1 ? 1 : static_cast<int>(len / 3.5 + 0.5); }
// Air conditioners one over the other: the picture has four storeys, full or half empty. Is there one on this?
[[nodiscard]] constexpr bool has_unit(bool full, int storey) { return full || storey % 4 == 0 || storey % 4 == 3; }

} // namespace omsi::routegen
