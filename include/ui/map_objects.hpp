#pragma once
// The maps of an OMSI folder and the .sco / .sli each one uses, for "+ Agregar" > "De un mapa".
// The files are read on a thread of its own (a big map is hundreds of tiles); the panel only looks at what there is so far.

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace omsi::ui::map_objects {

struct MapRow {
    std::filesystem::path dir;
    std::string name;   // [friendlyname] / [name], UTF-8
    std::string folder; // folder under maps\, UTF-8
};

struct Item {
    std::filesystem::path path; // full
    std::string name;           // file name, UTF-8
    std::string where;          // folder as the map writes it, UTF-8
    int count = 0;              // times it is on the map
    bool missing = false;       // the map names it, the file is not there
};

struct Maps {
    std::vector<MapRow> rows; // by name
    bool reading = false;
};

struct Used {
    std::shared_ptr<const std::vector<Item>> items; // null until it is all read
    int done = 0, total = 0;                        // tiles
};

// Never block. `again` reads the folder once more.
Maps maps(const std::filesystem::path& omsi_root, bool again = false);
Used used_by(const std::filesystem::path& omsi_root, const std::filesystem::path& map_dir, bool spline);

// The part that reads the disk (also what the test calls).
std::vector<Item> read_used(const std::filesystem::path& omsi_root, const std::filesystem::path& map_dir, bool spline);

} // namespace omsi::ui::map_objects
