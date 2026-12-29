#pragma once
// The traffic and the buses of another map: its ailists.cfg read, and what is installed of it put into a map of ours.
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace omsi::routegen {

struct AiDepot { // [aigroup_depot]
    std::string name, hof;                                               // as written (ANSI)
    std::vector<std::pair<std::string, std::vector<std::string>>> types; // vehicle file -> its numbers, whole lines
};
struct AiSource {
    std::vector<std::pair<std::string, std::string>> cars; // file -> its weight, as written
    std::vector<AiDepot> depots;                           // the ones with buses (no trains)
    int missing = 0;                                       // vehicles it names that are not installed (left out)
};
// The maps with such a list, by name (their folders).
[[nodiscard]] std::vector<std::string> ai_source_maps(const std::filesystem::path& omsi_root);
[[nodiscard]] AiSource read_ai_source(const std::filesystem::path& omsi_root, const std::string& map);

// Into <map_dir>'s ailists.cfg (and its parklist_p.txt). depot: whose buses the map's own depots get, by its name; "*" all of
// them, "" none: they keep theirs. only_bus: just the depots that have this one ("" any). False: nothing could be used.
struct AiPick {
    std::string map, depot;
};
bool use_ai_source(const std::filesystem::path& map_dir, const std::filesystem::path& omsi_root, const AiPick& pick, const std::string& only_bus = {});
// The trains and trams that can run: the .zug under <root>\Trains whose cars are all installed, by name (as "Trains\x.zug", UTF-8).
struct TrainFile {
    std::string file;
    int cars = 0;
};
[[nodiscard]] std::vector<TrainFile> installed_trains(const std::filesystem::path& omsi_root);
[[nodiscard]] std::string ansi_text(const std::string& ansi); // to show it: UTF-8

} // namespace omsi::routegen
