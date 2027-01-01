#pragma once
// Where the traffic lights' posts of a crossing stand, as they do in reality (JunctionSignalParams::Place).
#include "omsi/junction_gen.hpp"

namespace omsi::editor {

constexpr float kHeadHigh = 3.05f, kWalkerHigh = 2.3f; // a head's middle over the sidewalk: the vehicles', the walkers'
constexpr float kArmHigh = 5.45f;                      // the same of a head on an arm over the road

// How far behind the kerb a post stands on a sidewalk so wide (m): 0.6, nearer where 1.2 m would not stay free to walk by, at the
// sidewalk's back where that is not enough either.
[[nodiscard]] float post_off(float walk);
// How far in from the mouth the post at a stop line stands: past the line, before the zebra. zebra: where that starts (0: none).
[[nodiscard]] float post_depth(float stop, float zebra);
// The heads on an arm over so many lanes, each lane's middle so far from the post: which of them have one. every: each lane its own.
[[nodiscard]] std::vector<float> heads_over(std::vector<float> lanes, bool every);

// The poles of r.signals (but the bus lanes' own) again, by sp.place. The lights are planned.
void stand_signal_posts(JunctionResult& r, const JunctionSignalParams& sp);

} // namespace omsi::editor
