#pragma once

// Maps between OMSI 2 and BeamNG.drive. In: a level (.zip or folder) as an OMSI map, its roads as splines, its meshes as
// objects. Out: a map as a level in a .zip, with its ground, streets, things, trees and the ways the game's traffic follows.
// Both run on the calling thread: give them one of their own and look at Progress. Nothing here opens a window.
// docs/BEAMNG_MAPAS.md says what passes each way and what does not.

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace omsi::beamng_map {

// Something of the map that did not pass, or passed as something plainer.
struct Lost {
    std::string what;  // the kind of thing (translated): "Objetos", "Calles"...
    std::string name;  // which one: its file or its name in the map; "" all of that kind
    std::string why;   // (translated)
    int count = 1;     // how many times it is in the map
};

struct Progress {
    std::atomic<float> frac{0.f};
    std::atomic<bool> done{false}, ok{false}, cancel{false};
    std::mutex mu;                  // of what follows
    std::string stage, error;       // (already translated)
    std::vector<std::string> notes; // what was made, what to look at
    std::vector<Lost> lost;
    std::filesystem::path out;      // the global.cfg / the .zip written
};

struct LevelChoice {
    std::string name;  // its folder in the .zip: what ImportOptions::level wants
    std::string title; // UTF-8
    float size_m = 0;  // of its ground's side, 0 not known
};
// The levels of a mod: a .zip, its unpacked folder, or the level's own folder.
[[nodiscard]] std::vector<LevelChoice> list_levels(const std::filesystem::path& source);

struct ImportOptions {
    std::filesystem::path omsi_root;
    std::filesystem::path source;     // as in list_levels
    std::string level;                // LevelChoice::name; "" the first one
    std::filesystem::path beamng_dir; // the game's folder, if there is one: only to measure what the level takes from it.
                                      // Nothing of it is ever copied: a plain thing of the same size goes in its place
    std::string folder;               // maps\<folder>
    double center_x = 0, center_y = 0, radius_m = 0; // a part of the level, in its own metres; radius 0: all of it
    bool traffic = true;              // lanes for OMSI's traffic on the roads BeamNG's drives on
    bool left_hand = false;           // it drives on the left
    bool small_paint = true;          // also the roads that are only paint on the ground: lines, stains, edges
};
void run_import(const ImportOptions& opt, Progress& pr);

struct ExportOptions {
    std::filesystem::path omsi_root, map_dir;
    std::filesystem::path out_dir;    // the .zip goes here (BeamNG's own folder for mods, or any)
    std::string name;                 // of the level: letters, digits and _ (clean_level_name makes one)
    std::string title;                // shown in the game; "" the map's own
    std::string author;               // shown in the game; "" none
    bool traffic = true, trees = true, objects = true;
    bool others = false;              // also objects, splines and pictures Feditor did not make (their authors have to
                                      // agree); without it something plain of the same size stands in their place
    std::filesystem::path papers_dir; // where the LEEME, the list of what was replaced and the bus stops go; "" not written
};
void run_export(const ExportOptions& opt, Progress& pr);

[[nodiscard]] std::string clean_level_name(const std::string& utf8);
// <user folder>\mods of the BeamNG on this computer; empty when there is none.
[[nodiscard]] std::filesystem::path find_mods_dir();

} // namespace omsi::beamng_map
