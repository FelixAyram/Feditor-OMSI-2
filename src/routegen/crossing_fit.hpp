#pragma once
// The crossing most like the real one: several are tried (kerbs, islands, medians, zebras, lights) and each is laid over
// what the photo shows; the best one is taken, and only if it is better than the plain one and loses no street or lane.
#include <functional>
#include <string>
#include <vector>

#include "omsi/map_types.hpp"
#include "routegen/crossing_read.hpp"

namespace omsi::routegen {

struct CrossFit {
    bool better = false;         // than the plain one
    editor::JunctionParams prm;  // to build it with
    editor::JunctionResult made; // built already with them
    double like_before = 0, like = 0; // 0..1, how much of the ground agrees with the photo
    int tried = 0;
    std::string why; // for the log: what was taken from the photo
};
// How much of a built crossing agrees with what is seen (cells the photo does not tell left out).
[[nodiscard]] double likeness(const editor::JunctionResult& r, const CrossSeen& seen);
// worse(result): flaws of a result, fewer is better (Gen's flaws_of): never more of them than the plain one has.
[[nodiscard]] CrossFit fit_crossing(const std::vector<map::SplineInst>& arms, const std::filesystem::path& omsi_root, const editor::JunctionParams& plain,
                                    const editor::JunctionResult& plain_made, const CrossSeen& seen,
                                    const std::function<double(const editor::JunctionResult&, const editor::JunctionParams&)>& worse, int most_tries = 24);

} // namespace omsi::routegen
