#pragma once
// «Armá tu línea»: a line nobody publishes, drawn by hand over the streets. It is kept as a small GTFS file (.zip) with the
// points it was drawn with beside the tables, so the map comes out of it the same way as out of an agency's own.
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "omsi/route_map_gen.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

struct OsmData;

struct OwnStop {
    double lat = 0, lon = 0;
    std::string name;
    bool named = false; // its name was typed: a move does not change it
    bool operator==(const OwnStop&) const = default;
};
struct OwnWay {
    std::vector<std::pair<double, double>> points; // lat, lon: where it goes by, in order
    std::vector<OwnStop> stops;                    // in any order: they are put along the way
    std::string times;                             // "6:10 6:40 ...": its departures, for the lines that have them by hand
    bool operator==(const OwnWay&) const = default;
};
struct OwnLine {
    std::string id;                          // of its own for good: the maps made out of it know it by this
    std::string ref, name, op, place, cc;
    OwnWay way[2];                           // there, back
    enum Back { kMade = 0, kDrawn = 1, kNone = 2 };
    int back = kMade;                        // the way back: made out of the way there, drawn too, none (it ends where it starts)
    int speed = 18;                          // km/h with its stops, for the hours at each stop
    bool by_hours = false;                   // OwnWay::times, every day; else a bus every so many minutes:
    int every[3] = {15, 20, 30};             // Monday to Friday, Saturday, Sunday (0 none)
    int first = 5, last = 23;                // hours
    bool operator==(const OwnLine&) const = default;
    [[nodiscard]] bool empty() const { return way[0].points.empty() && way[1].points.empty(); }
};

// The streets known so far, on one plane.
struct OwnStreet {
    std::int64_t way = 0;
    std::string name;
    int rank = 0;    // 0 a street, 1 a collector, 2 an avenue, 3 a motorway
    int one = 0;     // 1 only along its points, -1 only against them (as a bus may drive it)
    std::vector<std::int64_t> nodes;
    std::vector<V2d> pts;
    V2d lo, hi;
};
struct OwnMap {
    Frame fr;
    std::vector<OwnStreet> streets;
    std::vector<std::pair<V2d, std::string>> poles; // the bus stops OpenStreetMap has there, with their name ("" none)
};
// "Medrano y Rivadavia": the street nearest to p and the next corner. es: joined by "y", else by "/". "" none there.
[[nodiscard]] std::string corner_name(const OwnMap& m, V2d p, bool es);

// The way along the streets through points put by hand.
class StreetRouter {
public:
    StreetRouter(const OsmData& d, const Frame& fr);
    ~StreetRouter();
    StreetRouter(const StreetRouter&) = delete;
    StreetRouter& operator=(const StreetRouter&) = delete;
    struct Leg {
        std::vector<V2d> pts;
        bool ok = false; // no street joins them: straight
    };
    // One leg between each two points. loose: the points only say about where (a way back made out of the way there: it may
    // go by the next street when theirs is one-way).
    [[nodiscard]] std::vector<Leg> through(const std::vector<V2d>& points, bool loose);

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

struct OwnDrawn { // a line as it runs, never changed once shown
    struct Stop {
        int from = -1;    // which of OwnWay::stops (-1: made)
        double at = 0;    // metres from the start
        V2d on, pole;     // on the way; at its kerb
        std::string name;
        bool off = false; // too far from the way: not used
    };
    struct Way {
        std::vector<StreetRouter::Leg> legs;
        std::vector<V2d> shape;
        std::vector<Stop> stops; // in order
        double metres = 0;
        int broken = 0;          // legs with no street
    } way[2];
    Frame fr;
    bool left = false;    // one drives on the left there
    bool waiting = false; // some of its streets are not here yet
    std::uint64_t no = 0;
};
// Where along a way p is, on the side the doors open to rather than across. False: no way.
bool put_on_way(const std::vector<V2d>& shape, V2d p, bool left, double from, OwnDrawn::Stop& out, double& away);
// The road between two points too far apart for their streets to be fetched (a coach line), by its two ends.
using FarEnds = std::array<int, 4>; // lat, lon, lat, lon: 1e-5 degrees
using FarRoads = std::map<FarEnds, std::vector<std::pair<double, double>>>;
constexpr double kFarLeg = 40000; // metres
// The way of a line: by its points, and the stops on it.
[[nodiscard]] OwnDrawn draw_own(const OwnLine& l, StreetRouter& r, const OwnMap& m, const FarRoads* by_road = nullptr);
// Stops all along a way, one every so many metres and at both ends.
[[nodiscard]] std::vector<OwnStop> stops_every(const OwnDrawn::Way& w, const OwnMap& m, bool left, bool es, double metres);
// The ones OpenStreetMap has along it.
[[nodiscard]] std::vector<OwnStop> stops_known(const OwnDrawn::Way& w, const OwnMap& m, bool left, bool es);

[[nodiscard]] OwnMap own_map(const OsmData& d, const Frame& fr);
// "6:10, 06:40 7.15 24:05" -> seconds, in order. bad: what is not an hour in it ("" nothing).
[[nodiscard]] std::vector<int> hours_of(const std::string& t, std::string* bad = nullptr);
[[nodiscard]] bool says_y(const std::string& cc); // Spanish is spoken there

// ---- its file ----
[[nodiscard]] std::filesystem::path own_lines_dir(const std::filesystem::path& omsi_root); // <OMSI>\.feditor\lineas_propias
[[nodiscard]] std::string new_own_id();
[[nodiscard]] std::string own_text(const OwnLine& l);
[[nodiscard]] bool read_own_text(const std::string& t, OwnLine& l);
// The tables, by name ("trips.txt", ...), with own_text() among them.
[[nodiscard]] std::vector<std::pair<std::string, std::string>> own_tables(const OwnLine& l, const OwnDrawn& d);
[[nodiscard]] bool write_own(const std::filesystem::path& zip, const OwnLine& l, const OwnDrawn& d, std::string& err);
[[nodiscard]] bool read_own(const std::filesystem::path& zip, OwnLine& l, std::string& err);
// Its ways, for Options::lines.
[[nodiscard]] std::vector<LineVariant> own_variants(const std::filesystem::path& zip, const OwnLine& l, const OwnDrawn& d);

// Fetches the streets where they are wanted and works the line out, on its own threads.
class OwnLineJob {
public:
    OwnLineJob();
    ~OwnLineJob();
    OwnLineJob(const OwnLineJob&) = delete;
    OwnLineJob& operator=(const OwnLineJob&) = delete;
    void open(double lat, double lon);                      // all anew, round there
    bool look(double s, double w, double n, double e);      // the streets in sight; false: too many to fetch
    std::uint64_t set(const OwnLine& l);                    // its number, as OwnDrawn::no
    void retry();                                           // what could not be fetched
    [[nodiscard]] std::shared_ptr<const OwnMap> map() const; // never null after open()
    [[nodiscard]] std::shared_ptr<const OwnDrawn> drawn() const; // null until the first one
    [[nodiscard]] bool settled() const;                     // drawn() is of the last set(), with all its streets
    [[nodiscard]] bool fetching() const;
    [[nodiscard]] std::string error() const;

private:
    struct Impl;
    std::shared_ptr<Impl> p_;
};

} // namespace omsi::routegen
