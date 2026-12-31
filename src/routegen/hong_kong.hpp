#pragma once
// Hong Kong's streets, all drawn here: the words where one steps off the kerb (LOOK RIGHT, LOOK LEFT, and in Chinese), the
// ones at a bus stop, and the railings along the sidewalks of its busy parts. Its lines are in street_look.cpp (paint_of),
// where all of it is put in route_map_gen_hongkong.inc.cpp.
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace omsi::routegen {

// Where somebody who steps off a kerb has to look: right (else left). side: the kerb, -1 the left one as the street runs;
// against: the lane beside it is driven against that way.
[[nodiscard]] constexpr bool look_right(int side, bool against) { return (side < 0) != against; }

// The panels of a railing along one kerb of a street: where the middle of each is, and its length (8 or 4 m). keep: stretches
// (from, to) that stay open.
struct RailPanel {
    double at = 0, length = 8;
};
[[nodiscard]] std::vector<RailPanel> rail_panels(double length, std::vector<std::pair<double, double>> keep);

inline constexpr const char *kLookRight = "mira_der_hk", *kLookLeft = "mira_izq_hk", *kStopWords = "parada_hk", *kRail8 = "baranda_hk_8", *kRail4 = "baranda_hk_4";
inline constexpr double kLookWide = 1.9, kLookTall = 0.8, kStopWide = 7.6, kStopTall = 0.8;
// Those objects, in that folder, the street along their y: LOOK is read by who walks towards +x, the bus stop's words by who
// looks towards -x.
bool write_hong_kong_scos(const std::filesystem::path& dir);

} // namespace omsi::routegen
