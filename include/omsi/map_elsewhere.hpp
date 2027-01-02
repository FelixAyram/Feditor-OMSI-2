#pragma once
// Maps whose files are on another disk. OMSI only looks in <OMSI>\maps, so what is there is a link to the real folder:
//   a directory junction (no administrator, any disk of this PC), or a symbolic link for a network folder, which Windows
//   only allows to an administrator or in developer mode.
// What Feditor made there is written down in <OMSI>\.feditor\mapas_en_otro_disco.txt. Only those folders are ever deleted by
// way of a link; one that somebody else linked loses its link and keeps its files.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace omsi::map::elsewhere {

// ---- links ----
[[nodiscard]] bool is_link(const std::filesystem::path& p); // to a folder; also when that one is not there now
[[nodiscard]] std::optional<std::filesystem::path> target_of(const std::filesystem::path& link);
[[nodiscard]] bool reachable(const std::filesystem::path& p); // a folder that can be read, through a link or not
// Those that return a text: "" it is done, else why not, for the person to read.
[[nodiscard]] std::string make_link(const std::filesystem::path& link, const std::filesystem::path& target);
bool drop_link(const std::filesystem::path& link); // the link alone, never what it leads to

// Every file under a folder, through the links to folders as well. lost: a link that leads nowhere now, a folder that cannot
// be read. Each real folder once.
void each_file(const std::filesystem::path& dir, const std::function<void(const std::filesystem::directory_entry&)>& file,
               const std::function<void(const std::filesystem::path&)>& lost = {});
[[nodiscard]] std::uintmax_t bytes_of(const std::filesystem::path& dir);
// The maps whose disk is not there: what they use cannot be known.
[[nodiscard]] std::vector<std::filesystem::path> missing(const std::filesystem::path& omsi_root);

// ---- where new maps go ----
[[nodiscard]] std::filesystem::path home(const std::filesystem::path& omsi_root); // "": <OMSI>\maps
bool set_home(const std::filesystem::path& omsi_root, const std::filesystem::path& dir);
[[nodiscard]] std::string problem(const std::filesystem::path& omsi_root, const std::filesystem::path& dir); // why maps cannot go there ("": they can)
[[nodiscard]] std::string hint(const std::filesystem::path& omsi_root, const std::filesystem::path& dir);    // they can, but
[[nodiscard]] std::optional<std::uintmax_t> room(const std::filesystem::path& dir);
// Before a new map is written in live (<OMSI>\maps\<name>): its real folder and the link, when another place was chosen. True
// with nothing done when none was, or live is already there.
[[nodiscard]] bool prepare(const std::filesystem::path& omsi_root, const std::filesystem::path& live, std::string& why);
// The edit copy of a map that is on another disk goes on that disk too: made of hard links, it takes no space there.
void beside(const std::filesystem::path& omsi_root, const std::filesystem::path& live, const std::filesystem::path& edit_copy);

// ---- deleting ----
// A folder, and the real ones its links lead to if Feditor made them. Returns the folders that stay: another's, or on a disk
// that is not there.
std::vector<std::filesystem::path> remove_tree(const std::filesystem::path& omsi_root, const std::filesystem::path& p, std::error_code& ec);

// ---- moving a map that is already there ----
struct Progress {
    std::atomic<float> at{0.f};
    std::atomic<bool> stop{false};
    std::filesystem::path left; // read it once it is over: what could not be deleted, or is not ours to delete
};
// Copied, read again and compared, and only then is the map changed for the link. The original goes last.
[[nodiscard]] std::string move_out(const std::filesystem::path& omsi_root, const std::filesystem::path& live, const std::filesystem::path& to, Progress& p);
[[nodiscard]] std::string bring_back(const std::filesystem::path& omsi_root, const std::filesystem::path& live, Progress& p);
// A move that was cut (the PC went off) between taking the map away and putting the link: the map goes back to its place.
void recover(const std::filesystem::path& omsi_root);

} // namespace omsi::map::elsewhere
