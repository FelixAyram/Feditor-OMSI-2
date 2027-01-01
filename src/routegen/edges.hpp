#pragma once
// The edges of the streets and of the plots: planted or fenced medians, retaining walls and overgrown slopes, the fences
// round what always has one, the high walls round the plots where a place builds them, outdoor stairs. What is put where is
// decided here, without a map, so that it can be tried out; Gen::add_edges (route_map_gen_edges.inc.cpp) tells it what lies
// there and writes a cell's meshes. All of it from one sheet of pictures (f4_casa_malla.dds), and nothing in it stops a bus.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::edges {

constexpr const char* kSheetTexture = "f4_casa_malla.dds"; // (f4_casa_: left out of every collision mesh, is_trim)

[[nodiscard]] unsigned mix(std::int64_t a, std::int64_t b = 0);     // the same number every time for the same two
[[nodiscard]] double part(unsigned seed, unsigned salt);            // 0..1

// ---- what a part of the world does ----
enum class Realm : signed char { europe, east_europe, britain, north_america, latin_america, southern_cone, east_asia, south_east_asia, south_asia, gulf, africa, oceania };
[[nodiscard]] Realm realm_of(double lat, double lon);
struct Habits {
    double plot_walls = 0;             // how many of its houses stand behind a high wall with a gate
    double wall_lo = 2.0, wall_hi = 2.4;
    double bare_blocks = 0.2;          // of those walls: grey blocks or brick nobody has rendered
    double median_rail = 0.4;          // how many of the narrow medians of its main streets have a railing
    bool white_rail = false;           // a town's painted steel one (else dark iron)
    bool stone = true;                 // its retaining walls are of stone (else mostly cast)
    bool dry = false;                  // what grows on a slope there is sparse
    double boards = 0.10;              // how many of its fences, where nobody says of what, are of wood
};
[[nodiscard]] Habits habits_of(Realm r);

// ---- what the planning asks of the map: places on the plane, heights the world's ----
struct Near { // the nearest street on the ground
    double gap = 1e9, side = 1e9; // outside its paving, outside its asphalt (less than 0: on it)
    double z = 0;
    bool walk = false;            // it has a sidewalk on this side
};
struct Lie {
    std::function<double(V2d)> ground;       // the terrain
    std::function<double(V2d)> hill;         // the land as it lay before the streets were made in it
    std::function<Near(V2d)> street;
    std::function<bool(V2d, double)> open;   // nobody's house, no water, path, crossing, track or stop within so many metres
    std::function<int(V2d)> grows;           // 2 leaves there, 1 grass, 0 none, -1 nobody knows
};

// A street as it lies, a place every few metres
struct Place {
    V2d p, d;
    double z = 0, road = 0, left = 0, right = 0; // half its asphalt, its sidewalks
    bool level = true;                           // on the ground: no bridge, no cutting
    bool cross = false;                          // people cross it here
};
struct Strip {
    std::vector<Place> at;
    bool oneway = false, bus = false, round = false;
    int rank = 0;
    unsigned seed = 0; // (of its name: all of an avenue is planted alike)
};

// ---- medians ----
struct Median { // one place along the middle of it
    V2d p, d;
    double z = 0, tilt = 0; // height of the kerbs' foot there; how much higher its right side is than its left
    double wide = 0;        // from asphalt to asphalt
    double kerb = 0;        // the paved strip along each side of it
};
struct MedianRun {
    std::vector<Median> at;
    enum What : signed char { bare, railing, barrier, beam, shrubs, trees } what = bare;
    unsigned seed = 0;
};
// The one-way streets that lie side by side, and what stands between them. `open` of the lie ends a run (people cross there).
[[nodiscard]] std::vector<MedianRun> find_medians(const std::vector<Strip>& s, const std::vector<int>& mine, const Lie& lie, const Habits& h);
[[nodiscard]] MedianRun::What median_kind(double wide, int rank, bool bus, unsigned seed, const Habits& h);

// ---- a street's outer side: walls that hold the slope back, a parapet where it falls away ----
struct Side {
    V2d foot, out;          // the back edge of its sidewalk; away from the street
    double z = 0, s = 0;    // the sidewalk's height; metres along
    double open = 0;        // how far out nothing stands
    double near_rise = 0;   // how much higher the land lay 7 m behind the sidewalk
    std::vector<float> rise; // the ground over the sidewalk, every metre outwards (as far as it was looked at)
    int green = -1, wild = 0; // what the photo shows on it: 1 something grows; it is leaves, not grass
    bool walk = true;         // it has a sidewalk
    // decided
    double high = 0, deep = 0, back = 0; // the wall's height over the sidewalk (0: none), how far back what it holds goes, how high the ground is there
    bool guard = false;                  // it falls away: a railing
};
constexpr int kDeep = 18; // m
[[nodiscard]] std::vector<Side> measure_side(const Strip& s, bool right, const Lie& lie); // (every place of the strip, those with nothing to do too)
void shape_side(std::vector<Side>& v);                                                    // decides, evenly along it

// ---- a line of something: cut where it must stay open ----
struct Piece2 {
    V2d a, b;
    double from = 0; // metres along the whole line
};
// A ring's sides in pieces of some `step` metres, without those `keep` refuses (asked at both ends and the middle). Not
// closed: a line's.
[[nodiscard]] std::vector<Piece2> perimeter(const std::vector<V2d>& ring, double step, const std::function<bool(V2d)>& keep, bool closed = true);
struct Fence {
    enum Look : signed char { none, link, iron, town, wall } look = none;
    double high = 0;
    bool ends_only = false; // behind the goals alone
};
[[nodiscard]] Fence fence_of(const Tags& t, double area, bool grass_park); // of a pitch, a school, a playground

// ---- stairs ----
struct Tread {
    double s0 = 0, s1 = 0, z = 0; // from, to, its height; its riser is at s0
};
struct Flight {
    std::vector<Tread> treads;
    std::vector<double> line; // the height it follows, as the ground it was given
    double rise = 0;
};
// A way's parts that only climb or only fall: (from, to) in its heights.
[[nodiscard]] std::vector<std::pair<std::size_t, std::size_t>> climbs(const std::vector<double>& ground);
// ground: its height every `step` metres along the way, from its lower end up. count: how many steps the map says (0: it does not).
[[nodiscard]] bool plan_flight(const std::vector<double>& ground, double step, int count, Flight& out);

// ---- drawing ----
struct Pen { // one of a cell's meshes: c its middle on the plane, k metres of the file to one of the plane, z0 its height
    o3d::WritableMesh& m;
    V2d c;
    double k = 1, z0 = 0;
};
void begin(o3d::WritableMesh& m); // its one material
enum Rail : signed char { rLink, rTown, rIron };
enum Skin : signed char { sStone, sConcrete, sCream, sWhite, sOchre, sBlue, sBlocks, sBrick, sBoards };
void fence(Pen& q, V2d a, V2d b, double za, double zb, Rail look, double high, double from, bool posts = false); // heights: of its foot
void wall(Pen& q, V2d a, V2d b, double za, double zb, double ha, double hb, double thick, Skin skin, double deep, bool coping, double from, int ends = 3);
void gate(Pen& q, V2d a, V2d b, double z, double high, int colour, bool pillars);
void hedge(Pen& q, V2d a, V2d b, double za, double zb, double high, double wide, unsigned seed, int ends = 3);
void bush(Pen& q, Pen* leaves, V2d p, double z, double r, double high, unsigned seed);
void jersey(Pen& q, V2d a, V2d b, double za, double zb, int ends = 3);
void beam(Pen& q, V2d a, V2d b, double za, double zb, V2d face, double from); // face: the side the cars are on ({0,0}: both)
void hut(Pen& q, V2d p, V2d d, double z);
void rock(Pen& q, V2d p, double z, double r, double high, V2d down, unsigned seed);
void draw_median(Pen& big, Pen& fine, const MedianRun& r, std::size_t i, const Habits& h); // from its place i to the next
// What somebody has mapped as barrier=*: how it is drawn. `hold`: a wall that holds the ground on one of its sides.
struct Barrier {
    enum What : signed char { none, wall, hold, hedge, link, iron, town, boards, beam } what = none;
    double high = 0, wide = 0; // (as it is mapped, or as such a thing usually is)
    Skin skin = sConcrete;
    bool said = false;         // its height is the map's
};
[[nodiscard]] Barrier barrier_of(const Tags& t, unsigned seed, const Habits& h);
[[nodiscard]] double way_through(const Tags& node); // how wide it is open at a node of it (0: it is not)
void draw_barrier(Pen& big, Pen& fine, const Barrier& b, V2d p, V2d q, double zp, double zq, V2d cars, double from, unsigned seed, int ends);
struct Stem { // a tree on it
    V2d p;
    double z = 0;
    unsigned seed = 0;
};
[[nodiscard]] std::vector<Stem> median_trees(const MedianRun& r);
struct Slope { // what covers the ground a wall holds
    Skin skin = sConcrete;
    enum Cover : signed char { shrubs, lawn, stones } cover = shrubs;
    unsigned seed = 0;
};
void draw_side(Pen& big, Pen& fine, const std::vector<Side>& v, std::size_t i, const Slope& look, const Lie& lie); // from i to the next
[[nodiscard]] double raised(const Side& a, const Side& b, V2d p, const Lie& lie); // how much over the terrain that slope is at p (0: not on it)
struct Way { // a flight's line on the plane
    std::vector<V2d> p;
    double wide = 2;
    bool rails = true;
};
void draw_flight(Pen& big, Pen& fine, const Way& w, const Flight& f, const Lie& lie);

// <dir>\<stem>.sco: big is always drawn, fine only from nearer than some `metres`. Its heights are the world's. The sheet is
// written with the first one.
bool write(const std::filesystem::path& dir, const std::string& stem, o3d::WritableMesh big, o3d::WritableMesh fine, double metres);
bool write_sheet(const std::filesystem::path& texture_dir);

} // namespace omsi::routegen::edges
