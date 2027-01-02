#pragma once

// A new map from a real bus line: the line's route and stops (OpenStreetMap, or a GTFS file of any city), the
// streets, buildings and trees round it (OpenStreetMap), the ground's height and the aerial picture. Streets
// become .sli splines, crossings are made by the editor's own junction generator, buildings .sco / .o3d, every
// stop a bus stop with its waiting people, and the timetable files (tracks, trips, line, bus stops, AI list) are
// written, so the line can be driven. Runs on its own thread, tile by tile along the route: the map can be opened
// as soon as the first tile is written, and the editor adds the others as they come.
//
// Data (c) OpenStreetMap contributors, ODbL. Moovit's own data may not be collected by programs (its terms), so
// the same lines are read from OpenStreetMap / GTFS.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "omsi/map_geo_tools.hpp"
#include "omsi/object_lists.hpp"
#include "omsi/route_edits.hpp"

namespace omsi::routegen {

// One direction / variant of a line, as listed after a search.
struct LineVariant {
    std::int64_t osm_id = 0; // relation id (0: from a GTFS file)
    std::string ref, name, from, to, op, network;
    std::string gtfs_shape;  // GTFS: "<trip_id>" that represents it
    std::string place;       // "Buenos Aires, Argentina": the town / region it is in ("" when not known)
    int stops = 0;           // how many it has (0 not known)
    double km = 0;           // its length (0 not known)
    std::filesystem::path gtfs_zip; // the file it was found in ("": Options::gtfs_zip)
    // around > 0: not a line but a place, for a map without one: the streets this many metres round lat, lon
    // (around 0, lat, lon not 0: somewhere on the line)
    double lat = 0, lon = 0, around = 0;
    std::string cc;          // its country, "AR" ("" when not known)
    // of a GTFS line: 0 one of its usual ways, 1 a stretch that goes on from where another one ends (all of them together
    // are the whole line), 2 another way it goes at times, or a branch
    int part = 0;
    std::string turn;        // it comes back to where it began: the place it goes to (what its sign says)
    std::string whole;       // what its agency calls all of it: "Lucca-A11-Viareggio-Forte Dei Marmi"
    // a relation of a railway: its track is what is driven; only from one of its stations to another ("": all of it);
    // turned: the same track the other way
    bool rail = false, turned = false;
    std::string cut_from, cut_to;
    double end_lat = 0, end_lon = 0; // where its last stop is (0 not known)
};
[[nodiscard]] inline bool same_way(const LineVariant& a, const LineVariant& b) {
    return a.osm_id == b.osm_id && a.gtfs_shape == b.gtfs_shape && a.gtfs_zip == b.gtfs_zip && a.turned == b.turned && a.cut_from == b.cut_from && a.cut_to == b.cut_to;
}
[[nodiscard]] inline bool is_place(const LineVariant& v) { return v.around > 0; }

struct Options {
    std::filesystem::path omsi_root;
    std::string folder, friendly;
    std::vector<LineVariant> lines;      // usually the way there and the way back
    std::filesystem::path gtfs_zip;      // the variants' GTFS file, for those that do not say theirs ("" = OpenStreetMap)
    std::vector<std::filesystem::path> gtfs_more; // other files to take the lines nearby from (the city's agencies)
    float corridor_m = 180.f;            // streets and buildings this far from the route
    bool only_route = true;              // only the streets the bus runs along, and the first metres of the ones that meet them
    int max_tiles = 0;                   // 0 = all
    bool buildings = true;
    bool hk_3d_buildings = true;         // use prepared Lands Department models on covered Hong Kong sheets
    bool hk_3d_auto_prepare = false;     // run the local Python preparer for missing sheets during map generation
    std::string hk_3d_api_key;           // transient; never saved in a route recipe or command line
    bool fill_houses = true;             // streets with no buildings mapped: houses along them where it is built up
    bool slim_houses = false;            // of the generated houses only the walls that can be seen from a street
    bool keep_roofs = true;              // (with slim_houses) their roofs too: seen from above, and whole shadows
    bool real_skins = true;              // the buildings a survey has photographed with their own shape and pictures
    bool trees = true;
    bool lamps = true;
    bool bins = true;                    // refuse containers and wheelie bins (they need the vehicle pack)
    std::filesystem::path vehicle_pack;  // its folder, empty: the game's Vehicles/Feditor_Coches or the pack downloaded
    bool parked = true;                  // Generic/car_park.sco spaces along the kerbs with a parking strip
    bool signals = true;
    int decor = 1;                       // great bridges, stations, landmarks, the country past the edge: 0 none, 1 usual, 2 a lot
    int paint = 0;                       // how the streets are painted: 0 as the place's country does, 1 as Britain does
    int side = 0;                        // where one drives: 0 as the place's country does, 1 on the right, 2 on the left
    int textures = 0;                    // the streets' pictures: 0 the city's, 1 the game's own, 2 both (street_look.hpp)
    std::string pack;                    // a folder under Splines whose streets the map's are drawn as ("" none; several: a | between them, in order; UTF-8; spline_pack.hpp)
    std::string walk_picture, rail_picture; // the user's own pictures for the sidewalks and the railings ("" none; UTF-8, from the game's folder or whole)
    float walk_m = 2.f;                  // metres of sidewalk the picture's height is
    bool own_ground = true;              // the place's own measurement of the ground, where there is one (place_data.hpp)
    bool aerials = true;                 // keep the aerial of each tile for the editor
    bool nearby_lines = true;            // the other lines on these streets, as AI traffic
    int max_nearby = 1000; // (stretches: a line that only crosses has one at every corner)
    int aerial_px = 2048;
    map::SatelliteProvider satellite = map::SatelliteProvider::GoogleMtSatellite;
    bool aerial_crossings = true;        // the crossings' corners as the photo shows them
    map::ElevationProvider elevation = map::ElevationProvider::Terrarium;
    bool real_times = true;              // the departures of the agency's file, for the lines that come from one
    int headway_min = 15;                // a bus every n minutes (the lines without their own)
    int first_hour = 5, last_hour = 23;
    // (a solo one: openOMSI looks up the road under every section of an articulated bus, for each of them all the time)
    std::string bus = "Vehicles\\MAN_NL_NG\\MAN_EN92_main.bus";
    std::string ai_map, ai_depot;        // another map whose traffic it takes, and whose depot's buses ("*" all; ai_source.hpp)
    std::string train, tram;             // what runs on the railways and on the tramways: a .zug under Trains (UTF-8; "" nothing)
    bool metro = true;                   // the railways under the ground: tunnels, stations, ways in from the street
    std::string metro_train;             // what runs on them: a .zug as well
    std::filesystem::path cache_dir;     // downloads ("" = <OMSI>\.feditor\osm)
    ObjectList objects;                  // the user's own list of objects, in place of the usual ones (object_lists.hpp)
    RouteEdits edits;                    // what was changed in the preview
    int world_ground = -1;               // where the country has measured nothing: 0 Terrarium, 1 GLO-30 of Mapterhorn, -1 the better one (dem_world.hpp)
};

// The name a tile's aerial is kept under, in the "aerial" folder of the downloads.
[[nodiscard]] inline std::string aerial_file(int x, int y, const Options& o) {
    return "t_" + std::to_string(x) + "_" + std::to_string(y) + "_" + std::to_string(o.aerial_px) + "_" + std::to_string(static_cast<int>(o.satellite)) + "_b.jpg";
}

struct Snapshot {
    bool running = false, done = false, failed = false, cancelled = false;
    bool openable = false;               // the first tile (with its streets and houses) is on disk
    std::string stage;                   // what it is doing (already translated)
    std::string error;
    std::vector<std::string> notes;
    int tiles_done = 0, tiles_total = 0;
    int hk_import_total = 0;
    float hk_import_progress = 0.f;
    std::string hk_import_stage;
    int streets = 0, crossings = 0, houses = 0, trees = 0, stops = 0, lines = 0;
    float route_km = 0.f;
    std::filesystem::path global_cfg;
};

struct ReadyTile {
    std::int32_t grid_x = 0, grid_y = 0;
    std::string file;
};

// "39", "Buenos Aires" -> its directions. A pasted OpenStreetMap relation link / number works too (line empty or
// not). Blocking: call it from a worker.
[[nodiscard]] std::vector<LineVariant> search_lines(const std::string& city, const std::string& line, std::string& err);
// A train's or a tram's line, by the link or the number of its relation in OpenStreetMap, whole or from one of its
// stations to another ("": its ends): the way there and the way back.
[[nodiscard]] std::vector<LineVariant> rail_line(const std::string& link, const std::string& from, const std::string& to, std::string& err);
// The lines of a GTFS .zip whose short name matches (empty: all, at most 400).
[[nodiscard]] std::vector<LineVariant> search_gtfs(const std::filesystem::path& zip, const std::string& line,
                                                   std::string& err);

// The timetables transport agencies publish themselves (GTFS, the same files they hand to Google Maps), listed by the
// Mobility Database: the ones that cover a city.
struct Feed {
    std::string id, provider, place; // "Colectivos Buenos Aires", "Buenos Aires, AR"
    std::string url, license;
    std::string page;                // where its file is looked up when url fails: a CKAN dataset (its files change name)
    bool old = false;                // no longer updated by the agency
    double area = 0;                 // square degrees covered: the smaller, the more local
};
[[nodiscard]] std::vector<Feed> find_feeds(const std::string& city, const std::filesystem::path& cache, std::string& err);
// Downloads it to the cache (once). progress: bytes so far; stop: ends it. "" + err when it failed.
[[nodiscard]] std::filesystem::path download_feed(const Feed& f, const std::filesystem::path& cache, std::string& err,
                                                  std::atomic<std::uint64_t>& progress, const std::atomic<bool>& stop);

// The spare for when OpenStreetMap's servers do not answer: the file of the region the last map generated is in, kept on
// this disk. It is only downloaded when asked for; until then this says which one it is and what it takes up.
struct RegionOffer {
    std::string name;            // "Lancashire" ("" none looked up yet)
    std::uint64_t bytes = 0;     // of the download (0: not known)
    bool kept = false;           // it is here
    std::string day;             // since when ("2026-12-28")
    bool busy = false;           // being downloaded
    std::uint64_t got = 0;
    std::string error;
    bool used = false;           // the last map came out of it, for no server answered
};
[[nodiscard]] RegionOffer region_offer();
void download_region();          // (again, when it is here)
void stop_region();

class Job {
public:
    ~Job();
    bool start(const Options& opt);
    void cancel() { cancel_ = true; }
    [[nodiscard]] bool running() const { return running_; }
    [[nodiscard]] Snapshot snapshot() const;
    // Tiles written since the last call (the open editor adds them to its session).
    [[nodiscard]] std::vector<ReadyTile> take_ready();
    [[nodiscard]] const Options& options() const { return opt_; }

    // (used by the generator itself)
    void set(const std::string& stage);
    void note(const std::string& n);
    [[nodiscard]] bool cancelled() const { return cancel_; }
    [[nodiscard]] bool closing() const { return closing_; } // (not stopped by the user: the program ends)
    template <class F> void edit(F&& f) {
        std::lock_guard<std::mutex> lk(mu_);
        f(snap_);
    }
    void push_ready(const ReadyTile& t) {
        std::lock_guard<std::mutex> lk(mu_);
        ready_.push_back(t);
    }

private:
    Options opt_;
    std::thread th_;
    std::atomic<bool> running_{false}, cancel_{false}, closing_{false};
    mutable std::mutex mu_;
    Snapshot snap_;
    std::vector<ReadyTile> ready_;
};

// The one job of the program (the window and the editor's loop share it).
Job& global_job();
// Runs the whole generation on the calling thread (Job::start's worker; the console test).
// The bus the timetable's depot uses (ailists.cfg, first vehicle of [aigroup_depot_typgroup_2]).
[[nodiscard]] bool set_depot_bus(const std::filesystem::path& ailists_cfg, const std::string& bus);

void run_generation(const Options& opt, Job& job);

} // namespace omsi::routegen
