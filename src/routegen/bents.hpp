#pragma once
// What carries the streets, the railways and the monorail beams that run up in the air: concrete piers under all that lie
// side by side there. A T with one column, two or three columns under a wide deck, a frame over a street that runs below.
// Where each stands is worked out here from what the caller knows of the place; the meshes are drawn here too.
#include <functional>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/decor_shapes.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

enum class Carry : signed char { street, rail, beam };
struct CarriedAt { // a place along a deck
    V2d p, d;
    double z = 0;      // its line's height (the spline's)
    bool open = false; // nothing else holds it there: no wall, no building it goes through, no towers of its own
};
struct CarriedDeck { // one deck
    Carry kind = Carry::street;
    double lo = 0, hi = 0; // its underside, across: to the left (< 0) and right of the line
    double deep = 0;       // from the line's height down to that
    double step = 2;       // between its places
    std::vector<CarriedAt> at;
};
struct Beneath { // what lies under a place, lower than some height
    double asphalt = 1e9; // how far outside the nearest road's asphalt, a track on the ground or a house (< 0: on it, in it)
    double paved = 1e9;   // and outside its sidewalk too
    double road = -1e9;   // the highest asphalt right under it
    bool kept = false;    // people wait for the bus or a train there, or cross the street, or a lamp has the place: no column
};
struct BentSite {
    std::function<double(V2d)> ground;
    std::function<Beneath(V2d, double)> beneath;
};
struct BentFoot {
    double x = 0;      // across, from the pier's middle to the right
    double a = 0, b = 0; // half its column across and along
    double z = 0, z1 = 0; // the ground there: the highest and the lowest at its corners
};
struct BentSeat { // a deck that lies on it
    double x0 = 0, x1 = 0, z = 0; // across; its underside
    Carry kind = Carry::street;
};
struct Bent {
    V2d p, d;                 // d: along the decks
    double lo = 0, hi = 0;    // its head, across
    double top = 0;
    double deep = 0, tip = 0; // how deep that is at a column, and at its two ends
    double along = 0;         // half as long as that, along the decks
    bool frame = false;       // its feet stand outside what it carries
    std::vector<BentFoot> feet;
    std::vector<BentSeat> seats;
};
struct BentCount {
    int tee = 0, more = 0, frame = 0, none = 0; // by columns; places where there was no room for any
};
[[nodiscard]] std::vector<Bent> shared_bents(const std::vector<CarriedDeck>& decks, const BentSite& site, BentCount* count = nullptr);
[[nodiscard]] double bent_span(Carry k); // m from one to the next

// Where a deck comes down to the ground there is no room for a pier: it stands on a wall. One side of it, seen from there.
struct DeckWall {
    V2d a, b;                      // seen with a to the left
    double za = 0, zb = 0, ga = 0, gb = 0; // its top and its foot at each
};
[[nodiscard]] std::vector<DeckWall> deck_walls(const std::vector<CarriedDeck>& decks, const BentSite& site);

// Into a cell's mesh (one material, f4_hormigon.bmp). to: a point of the plane at a height, as that mesh has it.
using BentMap = std::function<decor::V3(V2d, double)>;
void concrete_material(o3d::WritableMesh& m);
void draw_bent(o3d::WritableMesh& m, const Bent& b, const BentMap& to);
void draw_wall(o3d::WritableMesh& m, const DeckWall& w, const BentMap& to);
void draw_rim_post(o3d::WritableMesh& m, V2d p, V2d d, double z, const BentMap& to); // the end of a deck's parapet

} // namespace omsi::routegen
