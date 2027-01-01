#pragma once

// Maps between OMSI 2 and Proton Bus Simulator (its "phase 4" map mods: text files, .3ds meshes and .png pictures).
// Out: a map's chosen routes with the streets, houses, trees, traffic and stops round them, each route an entry point with its
// line on the game's GPS. In: a Proton map as an OMSI map, its meshes as objects a bus can drive on, its GPS lines as timetables.
// Both run on the calling thread: give them one of their own and look at Progress.

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace omsi::proton {

struct Progress {
    std::atomic<float> frac{0.f};
    std::atomic<bool> done{false}, ok{false}, cancel{false};
    std::mutex mu;                  // of what follows
    std::string stage, error;       // (already translated)
    std::vector<std::string> notes; // what was left out, what to look at
    std::filesystem::path out;      // the .map.txt / the global.cfg written
    std::filesystem::path zip;      // the same in a .zip, where one was asked for (buses)
};

struct RouteInfo {
    std::string trip;           // its .ttp's name
    std::string line, terminus; // UTF-8
    int stops = 0;
    double km = 0;
    bool own = false;           // a line the player drives, neither AI traffic nor a way from the depot
    std::vector<int> departures; // of a working day (of any, where it has none then), minutes from midnight, in order
    int every = 0;              // minutes between two of them, mostly (0: one, or none)
};
[[nodiscard]] std::vector<RouteInfo> list_routes(const std::filesystem::path& map_dir);

// Where the game on this computer looks for its mods: the folder chosen in it, else Documents\Proton Bus Mods.
[[nodiscard]] std::filesystem::path find_mods_dir();
// The mods folder a picked one stands for: the game's own (or the one above it) means find_mods_dir(), its `maps` the one
// it is in. was_game: the game was in it.
[[nodiscard]] std::filesystem::path mods_dir_of(const std::filesystem::path& picked, bool* was_game = nullptr);

struct ExportOptions {
    std::filesystem::path omsi_root, map_dir;
    std::filesystem::path mods_dir;  // the map goes in <mods_dir>\maps
    std::string name;                // of the map there: letters, digits, space, - and _ (anything else is taken out)
    std::vector<std::string> trips;  // RouteInfo::trip
    float corridor_m = 150.f;        // how far from the routes things are taken
    bool traffic = true, people = true, trees = true;
    std::vector<std::string> bus_trips; // of these the game's own buses drive along too, as often as the timetable says
    std::vector<std::filesystem::path> ai_buses; // folders with AI bus models that go into the map's own aibuses_v1
    bool others = false;             // also objects and splines Feditor did not make (their authors have to agree)
};
void run_export(const ExportOptions& opt, Progress& pr);

struct ImportOptions {
    std::filesystem::path omsi_root;
    std::filesystem::path map_txt;   // <mods>\maps\X.map.txt
    std::string folder;              // maps\<folder>
    bool traffic = true;
};
void run_import(const ImportOptions& opt, Progress& pr);

[[nodiscard]] std::string clean_name(const std::string& utf8); // as Proton takes names: no accents, slashes or signs

} // namespace omsi::proton
