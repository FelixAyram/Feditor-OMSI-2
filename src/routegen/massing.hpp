#pragma once
// What a building is made of, beyond one outline of one height. Where nobody has mapped its parts: a large tall one is a
// broad base with towers set back from its edge, a tall office block steps in at its top (mass). Where they are mapped
// (Overture's building_part, which is OpenStreetMap's building:part): which of them stand on what, where each begins, what
// nobody sees of it (arrange). A church: its nave, its aisles, its tower (church_of). All pure: outlines and numbers in,
// House parts out, their heights over the building's own door; volumes.hpp draws them.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/footprints.hpp"

namespace omsi::routegen {

// ---- outlines ----
[[nodiscard]] double ring_area(const std::vector<V2d>& p); // > 0: counter-clockwise
[[nodiscard]] bool in_outline(const std::vector<V2d>& p, V2d q);
[[nodiscard]] double edge_gap(const std::vector<V2d>& p, V2d q); // how far inside its edge a place is (negative: outside)
struct TurnedBox { // the smallest box round an outline
    V2d c, d;      // its middle, along its length
    double l = 0, w = 0;
};
[[nodiscard]] TurnedBox box_round(const std::vector<V2d>& p);
[[nodiscard]] std::vector<V2d> drawn_in(const std::vector<V2d>& p, double by); // the outline `by` inside this one ({}: none that is sound)
[[nodiscard]] bool is_round(const std::vector<V2d>& p);
// The outline (counter-clockwise) with every wall that stands on what is taken drawn straight in until it is clear, up to
// `most` m; a wall that would have to go farther stays where it is. {}: nothing sound is left.
[[nodiscard]] std::vector<V2d> pull_walls(const std::vector<V2d>& p, const std::function<bool(V2d)>& is_taken, double most = 6.0);

// What House::piece says: 0 a whole house as ever, and
enum Piece_ : signed char { kWhole = 0, kBase = 1, kTower = 2, kPart = 3, kSmooth = 4, kChurch = 5 };
// (a base its towers stand on: glass between piers; a tower on it; a mapped part; smooth: no windows, House::paint; a church's)

// What House::top says: its roof, House::rise high over its eaves (kFlat: as add_house() makes it)
enum Top : signed char { kFlat = 0, kGabled, kHipped, kPyramid, kDome, kOnion, kSkillion, kRound, kGambrel, kMansard, kSpire, kBall };
[[nodiscard]] Top top_said(const std::string& roof_shape); // OpenStreetMap's or Overture's name

// ---- nobody mapped its parts ----
enum class MassUse : signed char { never, home, trade, office }; // trade: shops, a hotel; never: a hospital, a church, a hall
struct MassAsk {
    double height = 0; // to its eaves
    int floors = 1;
    unsigned seed = 0;
    MassUse use = MassUse::home;
    bool estates = false; // homes too are built so there (estates_at)
};
struct Volume {
    std::vector<V2d> p; // counter-clockwise
    double z0 = 0, z1 = 0;
    int floors = 1;
};
struct Mass {
    double base = 0; // how high the outline itself goes, its storeys; more empty: it stays as it is
    int floors = 0;
    std::vector<Volume> more;
};
// building=, building:use=, tourism=, the group Overture has it in
[[nodiscard]] MassUse mass_use(const std::string& building, const std::string& used, const std::string& tourism, const std::string& group, int floors);
// A tower that sends or looks out rather than one people live in: man_made=, tower:type=, Overture's group, height (0: unknown), m2
[[nodiscard]] bool sending_tower(const std::string& made, const std::string& type, const std::string& group, double height, double area);
[[nodiscard]] Mass mass(const std::vector<V2d>& ring, const MassAsk& a);
// One to six towers on a roof, z0 to z1: never nearer than 3 m to its edge nor than 10 m to each other. {}: there is no room.
[[nodiscard]] std::vector<Volume> towers_on(const std::vector<V2d>& ring, double z0, double z1, int floors, unsigned seed, MassUse use);
[[nodiscard]] bool estates_at(double lat, double lon); // East, South and Southeast Asia, the Gulf

// ---- mapped parts ----
struct MappedPart {
    std::uint64_t key = 0;
    std::vector<V2d> p;
    double height = 0, low = 0;     // its roof's top, where it begins, m over the ground; 0: not said
    int floors = 0, low_floors = 0; // the same in storeys
    Top top = kFlat;
    bool top_told = false;
    double rise = 0;   // of that height, what is roof (0: not said)
    double way = -1;   // where a skillion falls to, degrees from north
    bool across = false; // its ridge runs across it
    Rgb wall{-1, -1, -1}, cover{-1, -1, -1};
    std::string wall_of, cover_of; // the material
};
[[nodiscard]] Rgb colour_written(const std::string& s); // "#aabbcc", "#abc" or its name (r < 0: none)
[[nodiscard]] MappedPart mapped_part(const Footprint& f, std::vector<V2d> ring); // ring: its outline on the plane
// Which of the outlines a part stands in: the smallest of those most of it is in (-1: none). Not the one the data says: the
// shaft of Berlin's television tower belongs there to the halls round its foot, its ball to the tower.
[[nodiscard]] int stands_in(const std::vector<V2d>& part, const std::vector<const std::vector<V2d>*>& outlines);
// The sides of a piece of a house (House::sides): doors are where the whole's street sides are; high: none is
[[nodiscard]] std::vector<Wall> sides_from(const std::vector<V2d>& piece, const std::vector<V2d>& whole, const std::vector<Wall>& sides, Wall high, bool grounded);
struct PartsAsk {
    double height = 0; // what is told of the whole (0: nothing) and what is built if nothing is
    int floors = 0;
    double usual = 9;
    bool church = false, smooth = false; // smooth: a tower for looking or sending from
};
struct Arranged {
    bool base = true;       // the outline itself is drawn, up to
    double base_height = 0; // (when it is not: as high as what hides others there)
    int base_floors = 1;
    std::vector<House> more; // {}: nothing sound, the building stays as it is
};
constexpr int kMostParts = 60;
[[nodiscard]] Arranged arrange(const std::vector<V2d>& ring, const std::vector<MappedPart>& parts, const PartsAsk& a);

// ---- churches ----
enum class ChurchWall : signed char { plaster, cream, stone, brick };
struct ChurchAsk {
    double height = 0;         // the mapped one: its tower's (0: none)
    unsigned seed = 0;
    double lat = 48, lon = 11; // how they are built there follows from it
    bool chapel = false, cathedral = false, eastern = false; // (Orthodox: domes)
    bool tower_apart = false;  // its tower is a building of its own beside it
    int wall = -1;             // a ChurchWall, if anybody has said
    Rgb cover{-1, -1, -1};
};
[[nodiscard]] ChurchWall church_wall(double lat, double lon, unsigned seed);
[[nodiscard]] std::vector<House> church_of(const std::vector<V2d>& ring, const ChurchAsk& a);
[[nodiscard]] std::vector<House> bell_tower(const std::vector<V2d>& ring, double height, const ChurchAsk& a); // one that stands by itself
[[nodiscard]] std::vector<House> plain_tower(const std::vector<V2d>& ring, double height, unsigned seed);    // for television, with its deck and its mast

} // namespace omsi::routegen
