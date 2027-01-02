#pragma once
// The street network round a bus route, ready to lay as splines (route_map_gen.hpp).
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "omsi/route_edits.hpp"
#include "routegen/osm_data.hpp"

namespace omsi::routegen {

struct V2d {
    double x = 0, y = 0;
};
inline V2d operator+(V2d a, V2d b) { return {a.x + b.x, a.y + b.y}; }
inline V2d operator-(V2d a, V2d b) { return {a.x - b.x, a.y - b.y}; }
inline V2d operator*(V2d a, double k) { return {a.x * k, a.y * k}; }
inline double dot(V2d a, V2d b) { return a.x * b.x + a.y * b.y; }
inline double cross(V2d a, V2d b) { return a.x * b.y - a.y * b.x; }
inline double len(V2d a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline V2d norm(V2d a) {
    const double l = len(a);
    return l > 1e-9 ? a * (1.0 / l) : V2d{0, 1};
}
inline V2d right_of(V2d d) { return {d.y, -d.x}; }
inline double heading_of(V2d d) { return std::atan2(d.x, d.y) * 57.29577951308232; }
inline V2d dir_of_heading(double h) { return {std::sin(h * 0.017453292519943295), std::cos(h * 0.017453292519943295)}; }
// distance of p to the segment a-b; t (0..1) along it
double seg_dist(V2d p, V2d a, V2d b, double* t = nullptr);

// The whole map on one plane: metres at the scale of the route's middle (Web Mercator, so angles are true). A tile
// of another row is a hair wider or narrower: scale() turns a length here into that tile's metres, to_file() a place
// into the numbers its .map takes, as OMSI reads them (see map::TileFit).
class Frame {
public:
    void set_origin(double lat, double lon);
    [[nodiscard]] V2d to_plane(double lat, double lon) const;
    void to_latlon(V2d p, double& lat, double& lon) const;
    // the tile under p and the place inside it, in metres of the plane
    void tile_of(V2d p, std::int32_t& gx, std::int32_t& gy, double* lx = nullptr, double* ly = nullptr) const;
    [[nodiscard]] V2d tile_origin(std::int32_t gx, std::int32_t gy) const; // its south-west corner
    [[nodiscard]] double tile_span() const { return s0_; }                 // every tile's side on the plane
    [[nodiscard]] double scale(std::int32_t gy) const;
    [[nodiscard]] V2d to_file(V2d p, std::int32_t gx, std::int32_t gy) const;
    [[nodiscard]] V2d from_file(V2d f, std::int32_t gx, std::int32_t gy) const;

private:
    double xt0_ = 0, yt0_ = 0, s0_ = 600;
};

// A street's cross-section: every spline with the same one shares a generated .sli.
struct RoadClass {
    int fwd = 1, back = 1;     // lanes along / against the edge's direction
    int lane_dm = 30;          // lane width, decimetres
    int park_l_dm = 0, park_r_dm = 0; // parking strips
    int side_l_dm = 30, side_r_dm = 30; // sidewalks (0 none), or the half of the median beside it
    int rank = 0;              // 0 residential / service, 1 collector, 2 main road, 3 motorway
    bool bus_lane = false;     // buses only: a Metrobus' / BRT's own carriageway
    bool guided = false;       // (with bus_lane) a guided busway: two strips of concrete between the kerbs that steer the bus, gravel elsewhere
    int bus_f = 0, bus_b = 0;  // a bus lane painted on it, along / against: 0 none, 1 the kerb's lane, 2 the one beside it...
    int surf = 0;              // what it is paved with: 0 asphalt, 1 setts, 2 concrete, 3 nothing (earth, gravel)
    int cyc_l_dm = 0, cyc_r_dm = 0; // bike lanes, at the kerb (outside the parking strip)
    int tone = 0, walk = 0;    // which asphalt and which sidewalk, as the photo has them (art.hpp; 0 the plain ones)
    int yellow = 0;            // (left-hand traffic) nobody may stop there, as mapped: 1 at the left kerb, 2 at the right one
    bool bike = false;         // a bike path of its own: nothing else on it (it is never part of a Network of streets)
    bool foot = false;         // (with bike) a promenade: people on foot, paved
    bool operator<(const RoadClass& o) const;
    [[nodiscard]] double road_half() const { return 0.05 * ((fwd + back) * lane_dm + park_l_dm + park_r_dm + cyc_l_dm + cyc_r_dm); }
    [[nodiscard]] int side_dm() const { return side_l_dm > side_r_dm ? side_l_dm : side_r_dm; }
    [[nodiscard]] double half() const { return road_half() + 0.1 * side_dm(); }
    [[nodiscard]] double half_at(int side) const { return road_half() + 0.1 * (side < 0 ? side_l_dm : side_r_dm); } // < 0: left
    [[nodiscard]] std::string stem() const;
    [[nodiscard]] std::string road_stem() const; // of its asphalt's texture: whatever lies beside it
};

struct Piece { // one spline of an edge
    V2d p;
    double heading = 0, length = 0, radius = 0; // radius > 0 to the right
    double z = 0, z1 = 0, g0 = 0, g1 = 0;       // heights and slopes (fractions) at its ends
    std::int32_t id = 0;
    double s0 = 0; // along the edge
    int kind = 0;  // 0 on the ground, 1 a deck in the air, 2 a ramp between walls, 10 + n: a cutting with walls n/2 m high,
                   // 100 + n: a tunnel, the ground over it n/2 m above the road
    double lift = 0;
    int open = 0;  // where its wall or parapet would stand across another street's lanes, and is left out: 1 on the left, 2 on the right (open_sides.cpp)
    [[nodiscard]] int form() const { return kind + 1000 * open; } // both in one: what its .sli is named after (kind_suffix)
};

struct Edge {
    int a = -1, b = -1;                 // clusters
    std::vector<std::int64_t> osm;      // node ids along it
    std::vector<V2d> pts;               // the same as points
    std::string name, highway;
    std::int64_t way = 0, way_a = 0, way_b = 0; // (the OSM ways at its two ends)
    Tags tags;
    bool oneway = false;
    bool inner = false;                 // inside a cluster: no spline
    bool on_route = false;
    bool roundabout = false;
    bool old = false;                   // it lies in the map already (enlarging one)
    double measured = 0;                // carriageway width seen on the aerial (0: not measured)
    RoadClass cls;
    double cut_a = 0, cut_b = 0;        // left free at its ends for the crossings
    std::vector<V2d> line;              // cut
    std::vector<Piece> pieces;
    double length = 0;
    // heights (levels.cpp)
    int layer = 0;                      // over (+) or under (-) the streets it crosses without meeting them
    bool bridge = false, tunnel = false;
    bool span = false;                  // straight from base_a to base_b instead of following the ground
    double base_a = 0, base_b = 0;
    std::vector<double> lift;           // over the base, evenly along pts
    std::vector<double> grade;          // the base itself, smoothed as a road is built, evenly along pts (empty: base_a..b or the ground)
    std::vector<char> drop;             // as grade: a street right beside it lies lower
    std::vector<std::pair<double, double>> over;  // (where, half width) of what passes sunk under it
    std::vector<std::pair<double, double>> under; // and of what passes over it, sunk itself
    std::vector<double> rail_over;                // (where) a railway passes over it, sunk itself: it gets its own deck
    bool slim = false;                            // made narrower for a bend of its own (bend_width.hpp)
    [[nodiscard]] double base_at(double s, const std::function<double(V2d)>& ground) const;
    [[nodiscard]] double lift_at(double s) const;
    [[nodiscard]] bool drops(double s0, double s1) const; // drop, anywhere in between
};

struct Cluster { // a crossing: one or more OSM nodes close together
    std::vector<std::int64_t> nodes;
    V2d c;
    double z = 0;
    std::vector<int> edges;             // the ones that leave it
    bool signals = false, roundabout = false;
    bool joint = false;                 // two edges run on into each other: no crossing needed
    double ring_r = 0;                  // roundabout: its ring's middle line
    double ring_w = 0;                  // the ring's carriageway
    int ring_lanes = 1;
    bool round = false;                 // a true circle round c, nothing but its own roads in it: built as a roundabout
    bool mini = false;                  // a painted dot in the middle of a crossing
    int mid = 0;                        // a light in the middle of a block: 1 where people cross, 2 where a tramway does, 3 a light alone (a bus lane's gate, a narrow place)
    V2d mid_to;                         // (3) whom it is for: who drives that way; 0, 0: everybody
    double mid_cut = 0;                 // how far from its middle the vehicles stop
    double lift = 0;
    bool old = false;                   // it is in the map already (enlarging one)
};

struct Step { // a stretch of a route: an edge, in its direction or against it
    int edge = -1;
    bool fwd = true;
};

struct Pass { // the edge `up` passes over `low` (-1 and less: a railway), at su, sl metres along their pts
    int up = 0, low = 0;
    double su = 0, sl = 0;
    double wu = 0, wl = 0; // as far to each side of there
    int place = 0;         // the same for all that belong to one overlap (one along the other has many)
};

struct Network {
    std::vector<Edge> edges;
    std::vector<Pass> passes; // (solve_levels)
    int rails_laid = 0;       // so many of the rails solve_levels is given, the first ones, get a track on the map
    std::vector<Cluster> clusters;
    std::unordered_map<std::int64_t, int> node_cluster;
    // OSM segment (from, to) -> edge * 2 + (1: against its direction)
    std::map<std::pair<std::int64_t, std::int64_t>, int> seg_edge;
    bool left_hand = false;
    // the second block of the side streets: they are there so that nothing ends too soon, no houses along them
    std::map<EditSeg, std::pair<V2d, V2d>> outer;
};

// How far tracks are lifted for their bridges, one height for each of their points, `step` metres apart. Where the end of one
// (`run`, its point `at`) lies on another (between its points i and i + 1), both get the higher lift, let go by 2.5 in a hundred.
struct LiftJoin {
    std::size_t run = 0, at = 0, other = 0, i = 0;
    double f = 0;
};
// A tile's one sheet of water is bent between its four corners. The corners' heights that take the sheets along a river
// that goes down its valley: near under the wet points' ground, not over the dry ones'.
struct SheetPoint {
    std::array<int, 4> c{}; // the corners of its tile: south-west, south-east, north-west, north-east
    double u = 0, v = 0;    // where in it, 0..1
    double z = 0;           // the height wanted there; on dry ground, the most there may be
    bool wet = false;
};
void bend_sheets(std::vector<double>& corner, const std::vector<char>& fixed, const std::vector<SheetPoint>& pts);
void share_lifts(std::vector<std::vector<double>>& lift, const std::vector<double>& step, const std::vector<LiftJoin>& joins);

// The streets within `corridor` of the routes (their node sequences are always kept), as edges between crossings.
// corridor < 0: the routes' own streets only, with the first metres of those that meet them.
int one_width(std::vector<Edge>& edges); // (graph.cpp) a street's measured width, the same for all its blocks
Network build_network(const OsmData& d, const Frame& fr, const std::vector<std::vector<std::int64_t>>& routes, double corridor,
                      bool left_hand, const std::function<double(const Edge&)>& measure,
                      const std::set<std::pair<std::int64_t, std::int64_t>>& apart = {}, // (short streets, by their end nodes, that keep their two crossings)
                      const std::function<bool(V2d)>& also = {},  // (streets wanted however far from the route: the map's tiles)
                      const RouteEdits* edits = nullptr);         // (add / drop: what the preview changed)
// The directions that have their green together at the crossings with lights that are one in reality (an avenue's two
// halves, a triangle), the same for each of them; and at a light in the middle of a block. Per crossing, empty: on its own.
struct SignalAxis {
    V2d d;             // along it
    double share = 1;  // of the cycle
    double least = 15; // seconds of green
};
int bay_of(const Tags& t, bool left_hand); // a bay for buses beside the lanes, as mapped (bus_bay): 1 on the left, 2 on the right
std::vector<std::vector<SignalAxis>> signal_axes(const Network& n);
// Turns forbidden or prescribed (OSM restriction relations).
struct TurnRules {
    struct Rule {
        std::int64_t from = 0, to = 0;
        bool only = false;
    };
    std::unordered_map<std::int64_t, std::vector<Rule>> at_node, over_way;
    int count = 0;
};
TurnRules read_turn_rules(const OsmData& d);
std::vector<std::vector<int>> inner_edges(const Network& n); // per crossing: the streets inside it
// (edge * 2 + at its end b) in -> out: what may be driven through the crossing
// via: the shortest way of each, the streets inside it takes (edge * 2 + 1 where against its direction)
std::set<std::pair<int, int>> allowed_turns(const Network& n, int cluster, const std::vector<int>& inner, const TurnRules& t,
                                            std::map<std::pair<int, int>, std::vector<int>>* via = nullptr);
// turn:lanes of the lanes along / against e, the kerb's first: 1 kerb side, 2 straight, 4 across; empty: not known
std::vector<std::uint8_t> turn_lanes(const Edge& e, bool against, bool left_hand);
// Fills the edges' heights over the ground: bridges, their ramps, underpasses. rails: only what must be passed over.
void solve_levels(Network& n, const std::function<double(V2d)>& ground, const std::vector<std::vector<V2d>>& rails);
// How well the heights came out, of the pieces as they are laid.
struct LevelReport {
    double step = 0, slope = 0, mouth = 0; // worst: between carriageways side by side (m), along a street, a mouth off its crossing's plane (m)
    V2d step_at, slope_at, mouth_at;
    std::string step_of, slope_of, mouth_of;
    int steps = 0, beside = 0;   // places side by side over 0.3 m apart, of so many
    int jumps = 0, crossings = 0; // crossings with a mouth over 0.15 m off, of so many
    double steep = 0, walled = 0; // metres steeper than their kind of street is built, metres of ramp between walls
};
LevelReport level_report(const Network& n);
// The least cut at that end of an edge (b: its last one) with its whole mouth, sidewalks and all, a metre off the ring of a
// roundabout; 0: there is none there.
double ring_clear(const Network& n, const Edge& e, bool b);
// Trims the edges at the crossings and lays lines and arcs along them. height: the ground (smoothed).
void lay_pieces(Network& n, const std::function<double(V2d)>& height);
// (its last step) No street walled in against another one's lanes: which pieces have no wall on a side, cut where that begins and ends.
void open_sides(Network& n);
std::vector<Step> steps_of(const Network& n, const std::vector<std::int64_t>& route);
// The way nodes of a relation in driving order.
std::vector<std::int64_t> route_nodes(const OsmData& d, const ORelation& r, bool rail = false);
[[nodiscard]] bool rail_route(const ORelation& r); // a train's, a tram's
// The track of a railway's relation as the variant wants it (from station to station, turned); empty: it has no such
// station, and `stations` says which ones it has.
std::vector<std::int64_t> rail_nodes(const OsmData& d, const LineVariant& v, std::vector<std::string>* stations = nullptr);
// The pedestrian streets these lines are drawn along, made streets a bus drives: an old town's, closed since or open to
// buses alone. Before match_shape. How many.
int open_to_buses(OsmData& d, const Frame& fr, const std::vector<const std::vector<std::pair<double, double>>*>& shapes);
// A GTFS shape laid over the streets: the OSM nodes it runs along.
std::vector<std::int64_t> match_shape(const OsmData& d, const Frame& fr, const std::vector<std::pair<double, double>>& shape,
                                      const std::string& ref = {}); // (the line's number: which of the lanes there are its own)
// The street nearest to a place, some 150 m of it each way (a map without a line begins there).
std::vector<std::int64_t> street_by(const OsmData& d, const Frame& fr, double lat, double lon);
// The tiles with a part less than r from p, the nearest first.
std::vector<std::pair<int, int>> tiles_round(const Frame& fr, V2d p, double r);
bool drivable(const Tags& t);
// (even_lanes.cpp) Streets in several ways: one nobody counted the lanes of, or a few metres with other ones than before and
// after, get those of the ways they run on from. How many.
int even_lanes(OsmData& d);
double lane_drawn(const Tags& t, int lanes); // (as well) a one-way street's line, in lanes from its left kerb: its middle, or as its placement=* says
bool country_road(const Tags& t);    // (as well) between two towns, by its limit or its number, and nobody says a word of a sidewalk
int bare_country_roads(OsmData& d); // those have none: sidewalk=no. How many
int ring_widths(OsmData& d, bool left_hand); // (as well) roundabouts as wide as the island somebody drew leaves them. How many
bool side_way(const Tags& t); // (a service road, a passage: only where the bus uses it)
// The cross-section of a plain way with these tags (after apply_edits). As build_network draws it: along its nodes, or
// against them where oneway=-1.
RoadClass classify_way(const Tags& t, bool left_hand);
// A bike path of its own, no street: highway=cycleway, or a path / footway signed for bikes.
bool bike_path(const Tags& t);
// The bike paths among edits.add: one edge per run of segments, without crossings. The streets know nothing of them.
std::vector<Edge> bike_paths(const OsmData& d, const Frame& fr, const RouteEdits& edits);
// The streets for people on foot (highway=pedestrian, no squares), and the bike paths that run beside one within 40 m.
std::vector<Edge> promenades(const OsmData& d, const Frame& fr);
// The railways and tramways on the ground, the ways that run on into each other as one. wanted: is a place wanted?
// A map has the tiles within this of its lines: the side streets' first block fits on them.
constexpr double kSideTiles = 100.0;
// The traffic islands mapped as areas (the pieces one is drawn in - grass, the paved part walkers cross - made one again),
// anticlockwise.
struct Island {
    std::vector<V2d> rim;
    bool green = false;
};
std::vector<Island> traffic_islands(const OsmData& d, const Frame& fr);
// Where a track ends on another (a switch): that one was smoothed and runs beside its node. The end goes onto it, along it.
// Only those from `first` on are moved.
void join_switches(std::vector<Edge>& tracks, std::size_t first);
// The railways on the ground, as lines; the first `laid` of them are the ones rail_paths lays, the others are yards.
std::vector<std::vector<V2d>> ground_rails(const OsmData& d, const Frame& fr, int& laid);
// mine: a step of them laid already; keep: a way over a bridge is laid too; by_platform: a railway's yard track that is one of a station's.
std::vector<Edge> rail_paths(const OsmData& d, const Frame& fr, const std::function<bool(V2d)>& wanted, const std::set<std::pair<std::int64_t, std::int64_t>>& mine = {},
                             const std::function<bool(const OWay&)>& keep = {}, const std::function<bool(const OWay&)>& by_platform = {});

} // namespace omsi::routegen
