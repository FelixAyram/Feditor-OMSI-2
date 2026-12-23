#pragma once
// OpenStreetMap / GTFS reading for the route map generator (route_map_gen.hpp).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "omsi/route_map_gen.hpp"

namespace omsi::routegen {

using Tags = std::vector<std::pair<std::string, std::string>>;
[[nodiscard]] const std::string& tag(const Tags& t, const char* k); // "" when missing

struct ONode {
    double lat = 0, lon = 0;
    Tags tags;
};
struct OWay {
    std::int64_t id = 0;
    std::vector<std::int64_t> nodes;
    Tags tags;
};
struct OMember {
    char type = 'w'; // n w r
    std::int64_t ref = 0;
    std::string role;
};
struct ORelation {
    std::int64_t id = 0;
    std::vector<OMember> members;
    Tags tags;
};
struct OsmData {
    std::unordered_map<std::int64_t, ONode> nodes;
    std::unordered_map<std::int64_t, OWay> ways;
    std::unordered_map<std::int64_t, ORelation> rels;
};
struct Box {
    double s = 0, w = 0, n = 0, e = 0;
};

// Adds a reply's elements (Overpass / OSM API JSON) to `d`. False: not a valid reply.
bool parse_osm_json(const std::string& text, OsmData& d);
// One Overpass query, tried on several servers with growing pauses. "" + err when none answered.
[[nodiscard]] std::string overpass(const std::string& query, std::string& err, const Job* job, int rounds = 4);
// A route relation with its ways and nodes (OpenStreetMap API, Overpass as the spare).
[[nodiscard]] bool fetch_relation(std::int64_t id, OsmData& d, std::string& err, const Job* job);
// Streets, buildings, trees, water... inside the boxes. cache: reply files kept there.
[[nodiscard]] bool fetch_features(const std::vector<Box>& boxes, OsmData& d, const std::filesystem::path& cache,
                                  std::string& err, Job& job, const std::function<void(int, int)>& progress);

struct GtfsStop {
    std::string name;
    double lat = 0, lon = 0;
};
struct GtfsTrip {
    std::vector<std::pair<double, double>> shape; // lat, lon
    std::vector<GtfsStop> stops;
};
// The bus lines of a GTFS file that run at least `least` metres over the places `here` says yes to: each one's usual way
// per direction (no stops), one entry for every stretch there; the longest first.
struct GtfsNear {
    std::string ref, name, to;
    std::vector<std::pair<double, double>> shape;
    double metres = 0;
};
[[nodiscard]] std::vector<GtfsNear> gtfs_near(const std::filesystem::path& zip, const std::function<bool(double, double)>& here, double least);
[[nodiscard]] bool gtfs_trip(const std::filesystem::path& zip, const std::string& trip_id, GtfsTrip& out, std::string& err);

} // namespace omsi::routegen
