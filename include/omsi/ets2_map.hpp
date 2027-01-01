#pragma once

// Maps between OMSI 2 and Euro Truck Simulator 2, both ways.
// In: a map of the game or of a mod (.scs, .zip or a folder) as an OMSI map: its streets as splines of their own, its ground.
// Out: an OMSI map as a mod with a map of its own, in real size. Nothing of SCS's is copied either way: what is theirs is left
// out, or stands as a plain box of the same size, and is said in Progress::skipped.
// Both run on the calling thread: give them one of their own and look at Progress. Needs neither Windows nor a window.
// How it is done, what passes and what does not: docs/ETS2_MAPAS.md

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace omsi::ets2 {

struct Skipped {
    std::string what; // (already translated) "Carteles", "Trenes"...
    std::string why;
    int count = 0;
};

struct Progress {
    std::atomic<float> frac{0.f};
    std::atomic<bool> done{false}, ok{false}, cancel{false}; // cancel: set it, and wait for done; what was written is taken away
    std::mutex mu;                  // of what follows
    std::string stage, error;       // (already translated)
    std::vector<std::string> notes; // what was made, what to look at
    std::vector<Skipped> skipped;   // what could not be passed
    std::filesystem::path out;      // the global.cfg written / the mod's folder
    std::filesystem::path zip;      // the mod as a .scs, where one was asked for
    std::filesystem::path models;   // (out to the game) the models for SCS's Conversion Tools; empty: none were needed
};

struct MapInfo {
    std::string name;      // map/<name>
    bool game = false;     // the game's own
    bool addon = false;    // a mod that adds to a map that is not its own (usa, europe): sectors and the square are the mod's alone
    int sectors = 0;       // pieces of 4 x 4 km
    std::uint32_t version = 0;
    double x0 = 0, z0 = 0, x1 = 0, z1 = 0; // the square the sectors take, in metres of the game (x to the east, z to the south)
    double start_x = 0, start_z = 0;       // where its editor opens it: a good middle for ImportOptions::center_*
};
// The maps in those files and folders; mods: of someone's making, game_dir: where Euro Truck Simulator 2 is (may be empty).
// notes: the files that did not open, with why (translated).
[[nodiscard]] std::vector<MapInfo> list_maps(const std::vector<std::filesystem::path>& mods, const std::filesystem::path& game_dir,
                                             std::vector<std::string>* notes = nullptr, bool open_locked = false);

struct ImportOptions {
    std::filesystem::path omsi_root;
    std::vector<std::filesystem::path> mods; // .scs, .zip or folders, in the order the game loads them (the last one wins)
    std::filesystem::path game_dir;          // optional: for the lanes and sizes of the game's own streets and models
    std::string map;                         // MapInfo::name
    std::string folder;                      // maps\<folder>, which must not exist
    double radius_m = 0;                     // only what is this near center_x, center_z; 0: all of it
    double center_x = 0, center_z = 0;
    bool terrain = true;
    bool objects = true;                     // crossings, models, trees and signs
    // Also mods only marked as locked (no real password): for the person's own use, so off unless they ask for it. The result
    // is not to be handed on without the author's leave, and the notes say so. What is really encrypted is never opened.
    bool open_locked = false;
    bool whole_map = false;                  // of a mod that adds to the game's map (MapInfo::addon): the game's part too
};
void run_import(const ImportOptions& opt, Progress& pr);

struct ExportOptions {
    std::filesystem::path omsi_root, map_dir;
    std::filesystem::path mods_dir; // the mod goes in <mods_dir>\<name>
    std::string name;               // of the map: a to z, 0 to 9 and _, up to 12 (clean_name makes one)
    std::string title;              // as the game's mod manager shows it; empty: the map's own name
    std::string author;
    bool terrain = true;
    bool scs = false;               // also as one .scs file, to hand on (without the models: they are converted after)
    bool objects = true;            // crossings with their lanes and lights, houses, trees and other objects
    bool others = false;            // also models Feditor did not make (their authors have to agree); else a plain shape as big
    std::filesystem::path models_dir; // where the models to convert go, in a folder <name>; empty: feditor_modelos beside mods_dir
    // The game's street put in place of OMSI's. These are the ones known to exist in the game; another can be given.
    std::string road_look = "ger1", road_variant = "broken_de", road_color = "ger_1", road_edge = "ger_sh_15";
    std::string ground = "34";      // its grass ("grass_ger_main")
};
void run_export(const ExportOptions& opt, Progress& pr);

[[nodiscard]] std::string clean_name(const std::string& utf8); // as the game takes the name of a map
// Documents\Euro Truck Simulator 2\mod of this user, if it is there; else empty.
[[nodiscard]] std::filesystem::path find_mods_dir();

} // namespace omsi::ets2
