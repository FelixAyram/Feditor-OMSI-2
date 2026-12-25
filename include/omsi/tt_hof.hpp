#pragma once
// A depot file (.hof) out of a map's own timetable: its destinations, stops and routes, so that a bus's IBIS and
// signs know the lines of that map. Made whole by itself (suggest_hof), changed by hand, written, and put into the buses.
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace omsi::tt {

struct HofCount {
    int termini = 0, stops = 0, routes = 0;
};

// Every text as in the file: Windows-1252 (hof_utf8 / hof_ansi for the screen).
struct HofTerminus {
    int code = 0;
    bool all_exit = false;         // nobody gets on (a service trip)
    std::string ident;             // the timetable's name for it
    std::vector<std::string> text; // IBIS, front 1, front 2, side, blind's picture, IBIS 2, extra plate, Krueger's picture
};
struct HofStop {
    std::string ident;
    std::vector<std::string> text; // IBIS, inside 1, inside 2, IBIS 2
};
struct HofTrip {
    int code = 0; // the line's number and two figures: 7601
    std::string name;
    int terminus = 0;
    std::string line;
    std::vector<std::string> stops;
};
struct Hof {
    std::string name, service_trip = "Betriebsfahrt";
    std::vector<std::string> globals; // folders: announcements, blinds, side signs; the IBIS' code for 900
    int terminus_texts = 8, stop_texts = 4;
    std::vector<HofTerminus> termini;
    std::vector<HofStop> stops;
    std::vector<HofTrip> trips;
    [[nodiscard]] HofCount count() const { return {static_cast<int>(termini.size()), static_cast<int>(stops.size()), static_cast<int>(trips.size())}; }
};
[[nodiscard]] std::string hof_utf8(const std::string& ansi);
[[nodiscard]] std::string hof_ansi(const std::string& utf8);

bool read_hof(const std::filesystem::path& file, Hof& out);
// What would not work in the game (translated texts, UTF-8); empty: all good
[[nodiscard]] std::vector<std::string> check_hof(const Hof& h);

// A depot file there already that knows this map's stops
struct HofBase {
    std::filesystem::path file;
    std::string name;
    int known = 0;          // how many of the map's stops and destinations it has
    bool same_name = false; // the map asks for a depot of that name
};
struct HofMap { // what the map's timetable says
    std::filesystem::path dir;
    std::vector<std::string> depots; // the names ailists.cfg asks for, the most used first
    struct Route {
        std::string line, terminus;
        std::vector<std::string> stops;
    };
    std::vector<Route> routes;
    std::vector<std::string> stops, termini; // each once
};
bool read_hof_map(const std::filesystem::path& map_dir, HofMap& out);
// The files in the buses' folders and in HOFS, best first. (Reads hundreds of files: not on the main thread.)
[[nodiscard]] std::vector<HofBase> find_hof_bases(const std::filesystem::path& omsi_root, const HofMap& map, const std::atomic<bool>& stop);
// Folders of Vehicles\Announcements (or of a blind's pictures) by how many of the names they have, best first; none without any
struct HofFolder {
    std::string name;
    int matches = 0;
};
[[nodiscard]] std::vector<HofFolder> find_announcements(const std::filesystem::path& omsi_root, const HofMap& map);
[[nodiscard]] std::vector<HofFolder> find_blinds(const std::filesystem::path& omsi_root, const HofMap& map);
// The whole file; base (may be null): what it has stays as it is, what the map has more is added.
[[nodiscard]] Hof suggest_hof(const std::filesystem::path& omsi_root, const HofMap& map, const Hof* base, const std::string& announcements, const std::string& blinds);

[[nodiscard]] bool made_by_feditor(const std::filesystem::path& hof);
// replace: also over a file somebody else made (kept beside it as <name>.hof.bak)
bool write_hof(const Hof& h, const std::filesystem::path& out, bool replace = false);
// Reads map_dir/TTData and writes `out` ([name] = the depot the map asks for, else the file's own name). False: no trips
// there, or not writable, or a file of that name that Feditor did not make stands there (never overwritten).
bool write_map_hof(const std::filesystem::path& map_dir, const std::filesystem::path& out, HofCount* count = nullptr);

// ---- the buses ----
enum class VehicleKind { bus, ai, other }; // one to be driven / a bus that only drives itself / no bus at all (cars, trailers)
struct VehicleDir {
    std::filesystem::path dir;
    std::string name;  // UTF-8, the folder's
    std::string model; // UTF-8, the first bus' name
    VehicleKind kind = VehicleKind::other;
    int hofs = 0;
};
[[nodiscard]] std::vector<VehicleDir> find_vehicles(const std::filesystem::path& omsi_root, const std::atomic<bool>& stop);
struct HofInstall {
    int done = 0, kept = 0, failed = 0; // kept: one of that name by somebody else was there
};
[[nodiscard]] HofInstall install_hof(const std::filesystem::path& hof, const std::vector<std::filesystem::path>& dirs, bool replace);

} // namespace omsi::tt
