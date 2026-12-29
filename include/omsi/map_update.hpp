#pragma once

// A map made from a bus line, made again with the generator as it is now, in place. The new one is made aside
// (<OMSI>\.feditor\actualizar_<n>), what the user did to the old one is put into it, and then the two folders change
// places: until then the map is as it was, and the old one stays in <OMSI>\.feditor\anterior\<Name>, to go back to, until
// it is deleted or the map is updated again. Crossings worked out before are not worked out again (route_map_gen_kept).

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "omsi/route_map_gen.hpp"

namespace omsi::routegen {

// Why this map cannot be updated ("" = it can): it was not made here, an editor has it open elsewhere, ...
[[nodiscard]] std::string update_problem(const std::filesystem::path& map_dir);
// How it was made. False: by a version (up to 1.41) that did not write its lines down; out has the rest.
bool made_with(const std::filesystem::path& map_dir, Options& out);
// opt.folder is the map's. False: something else is running.
bool start_update(Job& job, Options opt);
[[nodiscard]] bool last_was_update();

// The editor says which map it has open (every frame; "" none). That one is not changed under it: when its new version is
// ready update_waiting is true, and the editor saves, calls put_update and opens it again.
void set_edited_map(const std::filesystem::path& live_map_dir);
[[nodiscard]] bool update_waiting(const std::filesystem::path& live_map_dir);
bool put_update(Job& job);
[[nodiscard]] bool update_pending(); // one is ready, of whatever map
void drop_update(); // (the program closes, or it could not be saved)

struct PreviousMap {
    std::filesystem::path dir;
    std::string when; // "2026-12-28 21:10"
    std::uintmax_t bytes = 0;
};
[[nodiscard]] std::optional<PreviousMap> previous_map(const std::filesystem::path& live_map_dir);
// The map as it was before its update, and the updated one kept in its place (so this undoes itself). "" = done.
std::string swap_previous_map(const std::filesystem::path& live_map_dir);

// ---- what Feditor left on the disk ----
struct Leftover {
    enum Kind { previous, library, unfinished, restore, old_copy, download, kinds } kind = library;
    std::string name;                         // a map's, a library's, or what was downloaded
    std::vector<std::filesystem::path> paths; // what is deleted
    std::uintmax_t bytes = 0;
};
// Reads every map there is to know which libraries are in use: from a worker. progress: 0..1.
[[nodiscard]] std::vector<Leftover> find_leftovers(const std::filesystem::path& omsi_root, std::atomic<float>& progress, const std::atomic<bool>& stop);
// Bytes freed. Only ever inside <OMSI>\.feditor, Splines\feditor_* and Sceneryobjects\feditor_*.
std::uintmax_t delete_leftover(const std::filesystem::path& omsi_root, const Leftover& l);

} // namespace omsi::routegen
