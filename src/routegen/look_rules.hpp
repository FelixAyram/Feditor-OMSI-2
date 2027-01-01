#pragma once
// What the houses of a place are like where nobody has said it, from numbers alone: how many storeys an outline has, the
// colour of its walls, and which outlines are the same house built over and over (a British terrace, an American tract,
// an estate of blocks), that must not look as if each had been built by somebody else.
#include <cstdint>
#include <string>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/city_look.hpp"

namespace omsi::routegen {

enum class Use : signed char { plain, house, flats, works };
[[nodiscard]] Use use_of(const std::string& building, double area); // (OpenStreetMap's word for it, its outline's m2)
// Storeys of a building nobody has counted nor measured, by its outline's m2. 0: the look has no rule of its own (its
// CityLook::low_m2 is 0), it goes as it always did.
[[nodiscard]] int usual_storeys(const CityLook& l, double area, Use use, unsigned seed);
// Its walls' colour (r < 0: the look has none)
[[nodiscard]] Rgb usual_wall(const CityLook& l, unsigned seed);

// ---- houses of a series ----
struct Twin { // an outline, as far as it tells one house from another
    V2d c;                      // its middle
    double area = 0;            // m2
    double wide = 0, deep = 0;  // of the narrowest box round it, m: the longer side, the shorter one
    double turn = 0;            // where the longer side points, 0..pi
    int street = -1;            // the one it stands on (-1: none near)
    std::int64_t id = 0;
};
[[nodiscard]] Twin twin_of(const std::vector<V2d>& ring); // (street and id are the caller's)
// By outline: which series it is of, 0, 1, 2... or -1. Four or more of the same area (8 %), sides and direction, each no
// farther than 80 m from another (160 m along the same street) and among the nearest houses it has.
[[nodiscard]] std::vector<int> series_of(const std::vector<Twin>& v);
// Not where the outlines are guessed from photos and brought to the street, nor where every front is another builder's.
[[nodiscard]] bool built_in_series(const CityLook& l);
// Of so many pictures, by their width, the one that covers a wall alone or side by side with itself, with little stretching.
[[nodiscard]] std::size_t same_front(const std::vector<double>& wide, double wall, unsigned seed);

} // namespace omsi::routegen
