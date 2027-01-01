#pragma once
// The ways of those who go on foot: the paths of a square with their borders, the streets without cars and what stands on them, the
// mouths of the ways under ground, the bridges over a street or a railway, stairs. What there is and where, off plain numbers (no map
// is needed to try it out), and how it is drawn. Gen::add_steps (route_map_gen_steps.inc.cpp) puts it on the map.
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "routegen/foot_sheet.hpp"
#include "routegen/osm_data.hpp"

namespace omsi::routegen::walks {

struct Way { // one of the map's, on the plane
    std::int64_t id = 0;
    std::vector<std::int64_t> n; // its nodes, as many as points
    std::vector<V2d> p;
    double wide = 0;             // m, as mapped (0: nobody says)
    int count = 0;               // of steps, as mapped
    bool steps = false, under = false, over = false, inside = false, covered = false; // inside: of a building
    int layer = 0;
};
// highway=footway, path, steps, pedestrian, cycleway, corridor. False: it is none of them, or a sidewalk, or a crossing.
[[nodiscard]] bool way_of(const OWay& w, const OsmData& d, const Frame& fr, Way& out);

// ---- pavings ----
// By surface=*; where nobody says, what such a thing has in that country: a square's path, a street without cars. none: bare earth
[[nodiscard]] foot::Floor floor_of(const Tags& t, const std::string& cc, unsigned seed, bool street);
[[nodiscard]] double wide_of(double mapped, double usual, double lo, double hi);

struct Cut { // across a way
    V2d p, r;     // its middle; to the right, longer in a bend
    double s = 0; // metres along
    bool ok = true;
    double lo = -1, hi = 1; // from there to there along r
};
// Every `step` metres or less, and at its bends.
[[nodiscard]] std::vector<Cut> cuts_of(const std::vector<V2d>& line, double step);
using Height = std::function<double(V2d)>;
// The pieces between two cuts that are both ok. lift: over the ground
void draw_path(foot::Pen& q, const std::vector<Cut>& c, foot::Floor f, const Height& ground, double lift);
// A street without cars: `mid` in the middle, `side` along the houses, a drain between them
void draw_street(foot::Pen& q, const std::vector<Cut>& c, foot::Floor mid, foot::Floor side, const Height& ground, double lift);

struct Thing { // on a street without cars
    enum What : unsigned char { bench, planter, lamp } what = bench;
    double s = 0, x = 0; // metres along it, to the right of its middle
    double turn = 0;     // degrees, of the way it looks from the street's own
};
[[nodiscard]] std::vector<Thing> furnish(double length, double half, unsigned seed); // half: of the narrower side
// Bollards across a mouth so wide (metres to the right of its middle): no car fits between two, a wheelchair does.
[[nodiscard]] std::vector<double> bollards(double lo, double hi);
void draw_bench(foot::Pen& q, V2d p, V2d out, double z); // out: the way who sits there looks
void draw_planter(foot::Pen& q, V2d p, V2d d, double z, unsigned seed);
void draw_bollard(foot::Pen& q, V2d p, double z, bool iron);

// ---- under ground ----
struct Mouth {
    V2d top, d;       // the first step's edge, its middle; the way down
    double wide = 2.2, run = 7, deep = 3; // the opening; metres along, down
    bool ramp = false;
    std::int64_t id = 0;
};
constexpr double kWall = 0.18; // the walls round it
// Where one goes down into what is mapped as a tunnel for people: by its stairs, or down the tunnel's own first metres.
[[nodiscard]] std::vector<Mouth> mouths(const std::vector<Way>& v);
// railway=subway_entrance and the like: what one sees there belongs to the station below it
[[nodiscard]] bool entrance(const Tags& t);
[[nodiscard]] bool leads_to(const Mouth& m, const std::vector<V2d>& entrances); // is it the stairs of one of them?
[[nodiscard]] std::vector<V2d> corners(const Mouth& m, double more); // its rectangle, `more` metres larger all round but at its front
struct MouthLook {
    bool roof = false;
    foot::Floor floor = foot::Floor::tiles;
    signed char sign = 1; // 1 to its right, -1 to its left, 0 none (under a roof it hangs there)
};
// open: the ground is cut away under it, one looks down the stairs. Else (on a sidewalk, on a platform) a small house over them, dark
// inside: nothing of it goes under z. ground: what it stands on
void draw_mouth(foot::Pen& q, const Mouth& m, const MouthLook& l, const Height& ground, bool open);

// ---- stairs ----
struct Tread {
    double s0 = 0, s1 = 0, z = 0; // from, to, its height; its riser is at s0
};
// ground: its height every `step` metres from the foot up. count: how many steps the map says (0: it does not)
[[nodiscard]] bool plan_flight(const std::vector<double>& ground, double step, int count, std::vector<Tread>& out);
void draw_flight(foot::Pen& q, const std::vector<V2d>& line, double wide, const std::vector<Tread>& t, const Height& ground, bool rails);

// ---- over a street ----
struct Span {
    std::int64_t id = 0;
    std::vector<V2d> p;
    double wide = 2.4;
    bool covered = false;
    std::vector<V2d> stairs[2]; // the mapped ones at its beginning and its end, from the deck down (empty: none is mapped)
    bool goes_on[2] = {false, false}; // another way leaves that end level with it
};
[[nodiscard]] std::vector<Span> spans(const std::vector<Way>& v); // the ways over a bridge that end in each other are one
struct Need { // at so many metres along it the deck's top has to be so high
    double s = 0, z = 0;
};
// The deck's height every `step` metres: no lower than `need`, down to the ground at its ends as far as one can walk up (a tenth).
[[nodiscard]] std::vector<double> plan_deck(double length, double step, double za, double zb, const std::vector<Need>& need);
struct Stair { // from a deck's end down: one flight, or two side by side with a landing between them
    V2d top, d;       // its edge at the deck; the way down
    double high = 0;  // how far down it goes
    double wide = 2;
    bool folded = false;
    int side = 1;     // the second flight lies to this side of the first
    [[nodiscard]] int steps() const;
    [[nodiscard]] double run() const; // metres it goes out
    [[nodiscard]] std::vector<V2d> spots() const; // where it stands: a point every metre
};
// The first that fits of: as it is mapped, straight on, to both sides, folded. half: of the deck. free: is there room for a
// stair's metre? False: there is none.
[[nodiscard]] bool plan_stair(V2d end, V2d out, double high, double wide, double half, const std::vector<V2d>& mapped, const Height& ground, const std::function<bool(V2d, double)>& free, Stair& s);
struct BridgeLook {
    foot::Floor floor = foot::Floor::concrete;
    foot::Ink iron = foot::Ink::green;
    bool roof = false;
    // its ends: 0 open, as wide as `gate` says; 2 closed; 1, -1 closed, and its railing open to the right, the left of c for a stair
    signed char end[2] = {0, 0};
    double gate[2] = {9, 9};
};
// c: its cuts, z: the deck's heights there; tall: where a track runs below, netting as high as a man
void draw_bridge(foot::Pen& q, const std::vector<Cut>& c, const std::vector<double>& z, const std::vector<char>& tall, const BridgeLook& l);
void draw_post(foot::Pen& q, V2d p, V2d d, double wide, double foot, double top);
void draw_stair(foot::Pen& q, const Stair& s, double top, const BridgeLook& l);

} // namespace omsi::routegen::walks
