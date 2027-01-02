#pragma once
// The data behind the route's preview window: the chosen lines, every street round them, which ones the generator would
// make (by asking build_network itself), the tiles and the other lines there. Generates nothing. Works on its own thread.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "omsi/route_edits.hpp"
#include "omsi/route_map_gen.hpp"
#include "routegen/graph.hpp"
#include "routegen/gtfs_times.hpp"

namespace omsi::routegen {

using TileXY = std::pair<int, int>; // grid x, grid y (Frame::tile_of / tile_origin)

struct PreviewStreet { // one drivable OSM way, or a bike path of its own (path)
    std::int64_t way = 0;
    std::string name, highway; // highway: "residential", "motorway", "busway" (a Metrobus' own road), "cycleway"...
    std::vector<std::int64_t> nodes;
    std::vector<V2d> pts;      // on Preview::fr's plane, metres, y to the north
    V2d lo, hi;                // their bounding box
    RoadClass cls;             // with the edits: fwd / back lanes, bus lanes, width (road_half())...
    int cycle = 0;             // bike lane: 0 none, 1 left, 2 right, 3 both
    bool oneway = false, bridge = false, tunnel = false, path = false;
    // per segment (pts.size() - 1): 0 not generated, 1 generated, 2 generated: a chosen line runs on it
    std::vector<std::uint8_t> on;
};
struct PreviewLine {
    LineVariant v;
    std::vector<V2d> pts;
    std::vector<V2d> stops;
    std::vector<std::string> stop_names; // of each of them ("" not known)
    double km = 0;
    std::string error; // its route could not be read
};
struct PreviewNearby { // another line on these streets
    std::string ref, name; // (one entry per ref; name of its longest way)
    std::vector<std::vector<V2d>> ways;
    double metres = 0;     // on the streets that are generated
};
struct Preview { // never changed once shown
    Frame fr;
    std::vector<PreviewLine> lines; // as Options::lines, in that order
    std::vector<PreviewStreet> streets;
    std::vector<PreviewNearby> nearby; // the longest first
    std::set<TileXY> route_tiles;   // the ones the lines' streets lie on
    std::set<TileXY> tiles;         // the map's: route_tiles + add_tiles - drop_tiles
    std::set<TileXY> loaded;        // where the streets are known (the radius asked for)
    std::vector<StopBay> stop_bays; // what OpenStreetMap says on the stops themselves (mapped_stop_bays)
    bool left_hand = false;
    int radius = 0;                 // metres round the lines the streets reach
    double street_km = 0;           // of what is generated
    int crossings = 0;
    std::uint64_t edits_no = 0;     // which set_edits() it has
    V2d lo, hi;                     // the lines' bounding box
};

struct BusDepot {
    std::string name; // "" when the map has none
    double lat = 0, lon = 0;
};
// The bus depots OpenStreetMap knows in a box. Blocking.
[[nodiscard]] std::vector<BusDepot> find_bus_depots(double s, double w, double n, double e, std::string& err);

void refresh_streets(); // what was downloaded before now is asked for again

class PreviewJob {
public:
    ~PreviewJob();
    // Loads the lines (opt.lines, gtfs_zip, only_route, corridor_m, max_tiles, nearby_lines, cache_dir...) and the
    // streets within `radius` m (50..1000) of them. Anything running is dropped.
    void open(const Options& opt, int radius, const RouteEdits& edits);
    void look_at(double lat, double lon);        // the streets round there and up to the lines too (a depot farther away)
    void set_radius(int metres);                 // loads what is missing; what is there stays shown meanwhile
    std::uint64_t set_edits(const RouteEdits& e); // works the streets out again (the newest wins); its number
    void close();
    [[nodiscard]] std::shared_ptr<const Preview> get() const; // null until the lines are in
    [[nodiscard]] bool busy() const;
    [[nodiscard]] std::shared_ptr<const LineTimes> times(const LineVariant& v) const; // its departures; null: none, or not read yet
    [[nodiscard]] bool times_busy() const;
    [[nodiscard]] std::string stage() const; // translated, "" when idle
    [[nodiscard]] std::string error() const; // translated, "" when fine

private:
    struct Impl;
    std::shared_ptr<Impl> p_;
};
PreviewJob& preview_job();

// The stretches of the same street (its name; without one, the straightest way on at each crossing) from segment `seg` of
// street `street`, both ways, until they leave the tile of that segment.
[[nodiscard]] std::vector<EditSeg> to_tile_edge(const Preview& p, std::size_t street, std::size_t seg);
// The whole street of that name on the map's tiles, both carriageways, connected or not. A motorway / a Metrobus' road
// without a name: all that is connected to it of the same kind.
[[nodiscard]] std::vector<EditSeg> whole_street(const Preview& p, std::size_t street);
// Every street of a tile (without service ways and tunnels).
[[nodiscard]] std::vector<EditSeg> streets_of_tile(const Preview& p, TileXY t);
// The ways of a depot chosen by hand (RouteEdits::depot): to where each line begins, by the places drawn for the first of
// them, and from where each ends. Empty: from there no street leads to them. of: what of a line is wanted, 1 the way to its start
// + 2 the way from its end (all of both without it).
[[nodiscard]] std::vector<EditSeg> depot_ways(const Preview& p, const std::vector<std::int64_t>& depot, const std::function<int(const PreviewLine&)>& of = {});
// How far it is by the streets from each of these depots to where each line begins: [line of p][depot], metres; 1e18: there is
// no way (for nearest_depot).
[[nodiscard]] std::vector<std::vector<double>> depot_metres(const Preview& p, const std::vector<std::vector<std::int64_t>>& depots);
// All of a kind on the map's tiles: 0 Metrobus roads, 1 motorways with their ramps, 2 bike paths, 3 main avenues.
[[nodiscard]] std::vector<EditSeg> all_of_kind(const Preview& p, int kind);

} // namespace omsi::routegen
