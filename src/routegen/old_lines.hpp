#pragma once
// Lines as they ran in another year, though nobody runs them today. From three places: OpenStreetMap's own past (its public
// servers keep it since the end of 2012), OpenHistoricalMap (any year, only what volunteers have drawn there) and the files
// agencies have withdrawn from the catalogue. The streets the map gets are today's; the way and the stops, those of then.
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "routegen/osm_data.hpp"

namespace omsi::routegen {

inline constexpr int kPastFrom = 2012; // the first year OpenStreetMap can be asked for

struct OldLine {
    LineVariant v;
    int from = 0;      // 0 OpenStreetMap's past, 1 OpenHistoricalMap, 2 a withdrawn file (all there already)
    int year = 0;
    std::string since, until; // "1951-04", as OpenHistoricalMap says ("" not said)
};
struct OldSweep {
    std::mutex mu; // of what follows
    std::vector<OldLine> lines;
    std::string now, error;
    std::vector<std::string> silent; // who did not answer
    int version = 0;
    std::atomic<std::uint64_t> bytes{0};
    std::atomic<bool> stop{false};
};
// The lines of a city in that year with that number or name ("" all of them); they come into `s` as they are found. Blocking.
void search_old_lines(const std::string& city, const std::string& line, int year, const std::filesystem::path& gtfs_cache, const std::shared_ptr<OldSweep>& s);
// One of them ready for a map: its way and stops as they were, kept as a GTFS file in `dir` (one way, or both when it is
// drawn as one). Its timetable is made up: nobody kept that. Blocking.
[[nodiscard]] std::vector<LineVariant> take_old_line(const OldLine& l, const std::filesystem::path& dir, std::string& err);

} // namespace omsi::routegen
