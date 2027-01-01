#pragma once
// A terminal's bays: which one each line leaves from, and where along the kerb they go (route_map_gen_bays.inc.cpp).
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace omsi::routegen {

inline constexpr double kBayApart = 16; // metres from one bay to the next: a 12 m bus and room to pull out

// Whether a stop the map has beside a street (side: metres to the right of its middle, as it is drawn) is of those who drive
// along it. On the middle nobody knows, unless it says so (direction=); a one-way street has one way alone.
[[nodiscard]] inline bool mapped_stop_along(bool oneway, double side, bool left_hand, const std::string& direction) {
    if (oneway) return true;
    if (side > -1.0 && side < 1.0) return direction != "backward";
    return left_hand ? side < 0 : side > 0;
}

// What RouteEdits::bays goes by: a line's way at one of its stops
[[nodiscard]] std::string bay_key(const std::string& ref, const std::string& to, const std::string& stop);
// "2" before "10", "3a" before "3b", figures before letters
[[nodiscard]] bool bay_before(const std::string& a, const std::string& b);
// Which of the places (metres along the kerb from where the stop is) each bay gets, `bays` in order: the nearest ones to the
// stop, taken in the direction one drives; neighbours share where there are fewer places. Empty: no place at all.
[[nodiscard]] std::vector<int> seat_bays(std::size_t bays, const std::vector<double>& places);

struct BayCall { // a line's way at a stop
    std::string ref, to, stop;
    double x = 0, y = 0;
};
// One bay for each line that begins where others do (same stop, within 40 m): numbered in the lines' order, the ones
// somebody wrote kept. Only what has to be added.
[[nodiscard]] std::map<std::string, std::string> number_bays(const std::vector<BayCall>& begins, const std::map<std::string, std::string>& have);

} // namespace omsi::routegen
