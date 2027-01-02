#pragma once
// The stands of a bus station whose ways are all one crossing (Whitby's: six stops round a loop of 40 m): which way a bus
// faces there and where its post goes, off the ways alone. Gen::mapped_stops and add_stops (route_map_gen_mapped_stops.inc.cpp).
#include <cmath>
#include <optional>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen::yards {

struct Way { // one only buses drive on
    std::vector<V2d> p;
    bool oneway = false;
    double half = 1.7; // of its asphalt
};
struct Stand {
    V2d post, bus, d; // its post, the middle of the lane before it, the way a bus faces
};
[[nodiscard]] inline bool buses_only(const Tags& t) {
    const auto on = [](const std::string& v) { return v == "yes" || v == "designated"; };
    const std::string& h = tag(t, "highway");
    if (h.empty() || h == "footway" || h == "path" || h == "pedestrian" || h == "cycleway" || h == "platform" || h == "construction" || h == "proposed") return false;
    if (h == "busway" || h == "bus_guideway") return true;
    if (!on(tag(t, "bus")) && !on(tag(t, "psv"))) return false;
    const auto shut = [&](const char* k) { const std::string& v = tag(t, k); return v == "no" || v == "private"; };
    return shut("access") || shut("motor_vehicle") || shut("vehicle") || tag(t, "bus") == "designated" || tag(t, "psv") == "designated";
}
// at: where the stop is mapped. None: no such way within `reach` of it.
[[nodiscard]] inline std::optional<Stand> stand_at(const std::vector<Way>& ways, V2d at, bool left_hand, double reach = 9) {
    std::optional<Stand> out;
    double best = reach;
    for (const auto& w : ways)
        for (std::size_t i = 1; i < w.p.size(); ++i) {
            const V2d a = w.p[i - 1], b = w.p[i];
            const double l = len(b - a);
            if (l < 0.3) continue;
            const V2d d = (b - a) * (1 / l);
            const double s = (std::min)((std::max)(dot(at - a, d), 0.0), l);
            const V2d on = a + d * s;
            const double far_ = len(at - on);
            if (far_ >= best) continue;
            best = far_;
            V2d side = far_ > 0.3 ? (at - on) * (1 / far_) : right_of(d) * (left_hand ? -1.0 : 1.0);
            if (std::fabs(dot(side, d)) > 0.8) side = right_of(d) * (cross(d, at - on) > 0 ? -1.0 : 1.0); // (past its end)
            const bool right = dot(side, right_of(d)) > 0;
            const V2d face = w.oneway || right != left_hand ? d : d * -1.0; // (a way for both: its post on the kerb's side)
            out = Stand{on + side * (std::max)(far_, w.half + 0.5), on, face};
        }
    return out;
}

} // namespace omsi::routegen::yards
