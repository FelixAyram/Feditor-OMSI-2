#pragma once
// The street network round a bus route, ready to lay as splines (route_map_gen.hpp).
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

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
// of another row is a hair wider or narrower: scale() turns a length here into that tile's metres.
class Frame {
public:
    void set_origin(double lat, double lon);
    [[nodiscard]] V2d to_plane(double lat, double lon) const;
    void to_latlon(V2d p, double& lat, double& lon) const;
    // the tile under p and the place inside it, in the tile's own metres
    void tile_of(V2d p, std::int32_t& gx, std::int32_t& gy, double* lx = nullptr, double* ly = nullptr) const;
    [[nodiscard]] V2d tile_origin(std::int32_t gx, std::int32_t gy) const; // its south-west corner
    [[nodiscard]] double tile_span() const { return s0_; }                 // every tile's side on the plane
    [[nodiscard]] double scale(std::int32_t gy) const;

private:
    double xt0_ = 0, yt0_ = 0, s0_ = 600;
};

// A street's cross-section: every spline with the same one shares a generated .sli.
struct RoadClass {
    int fwd = 1, back = 1;     // lanes along / against the edge's direction
    int lane_dm = 30;          // lane width, decimetres
    int park_l_dm = 0, park_r_dm = 0; // parking strips
    int side_dm = 30;          // sidewalks (0 none)
    int rank = 0;              // 0 residential / service, 1 collector, 2 main road, 3 motorway
    bool bus_lane = false;
    bool operator<(const RoadClass& o) const;
    [[nodiscard]] double road_half() const { return 0.05 * ((fwd + back) * lane_dm + park_l_dm + park_r_dm); }
    [[nodiscard]] double half() const { return road_half() + 0.1 * side_dm; }
    [[nodiscard]] std::string stem() const;
};

struct Piece { // one spline of an edge
    V2d p;
    double heading = 0, length = 0, radius = 0; // radius > 0 to the right
    double z = 0, z1 = 0, g0 = 0, g1 = 0;       // heights and slopes (fractions) at its ends
    std::int32_t id = 0;
    double s0 = 0; // along the edge
    int kind = 0;  // 0 on the ground, 1 a deck in the air, 2 a ramp between walls, 10 + n: a cutting with walls n/2 m high
    double lift = 0;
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
    std::vector<std::pair<double, double>> over;  // (where, half width) of what passes sunk under it
    std::vector<std::pair<double, double>> under; // and of what passes over it, sunk itself
    [[nodiscard]] double base_at(double s, const std::function<double(V2d)>& ground) const;
    [[nodiscard]] double lift_at(double s) const;
};

struct Cluster { // a crossing: one or more OSM nodes close together
    std::vector<std::int64_t> nodes;
    V2d c;
    double z = 0;
    std::vector<int> edges;             // the ones that leave it
    bool signals = false, roundabout = false;
    bool joint = false;                 // two edges run on into each other: no crossing needed
    double ring_r = 0;
    double lift = 0;
};

struct Step { // a stretch of a route: an edge, in its direction or against it
    int edge = -1;
    bool fwd = true;
};

struct Network {
    std::vector<Edge> edges;
    std::vector<Cluster> clusters;
    std::unordered_map<std::int64_t, int> node_cluster;
    // OSM segment (from, to) -> edge * 2 + (1: against its direction)
    std::map<std::pair<std::int64_t, std::int64_t>, int> seg_edge;
    bool left_hand = false;
};

// The streets within `corridor` of the routes (their node sequences are always kept), as edges between crossings.
Network build_network(const OsmData& d, const Frame& fr, const std::vector<std::vector<std::int64_t>>& routes, double corridor,
                      bool left_hand, const std::function<double(const Edge&)>& measure,
                      const std::set<std::pair<std::int64_t, std::int64_t>>& apart = {}); // (short streets, by their end nodes, that keep their two crossings)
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
std::set<std::pair<int, int>> allowed_turns(const Network& n, int cluster, const std::vector<int>& inner, const TurnRules& t);
// turn:lanes of the lanes along / against e, the kerb's first: 1 kerb side, 2 straight, 4 across; empty: not known
std::vector<std::uint8_t> turn_lanes(const Edge& e, bool against, bool left_hand);
// Fills the edges' heights over the ground: bridges, their ramps, underpasses. rails: only what must be passed over.
void solve_levels(Network& n, const std::function<double(V2d)>& ground, const std::vector<std::vector<V2d>>& rails);
// Trims the edges at the crossings and lays lines and arcs along them. height: the ground (smoothed).
void lay_pieces(Network& n, const std::function<double(V2d)>& height);
std::vector<Step> steps_of(const Network& n, const std::vector<std::int64_t>& route);
// The way nodes of a relation in driving order.
std::vector<std::int64_t> route_nodes(const OsmData& d, const ORelation& r);
// A GTFS shape laid over the streets: the OSM nodes it runs along.
std::vector<std::int64_t> match_shape(const OsmData& d, const Frame& fr, const std::vector<std::pair<double, double>>& shape);
bool drivable(const Tags& t);

} // namespace omsi::routegen
