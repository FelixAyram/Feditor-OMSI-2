#pragma once
// A town's seafront: the railing along the sea wall, benches that look at the sea, a shelter now and then. Where they go; no
// map is needed to try it out (Gen::add_seafront, route_map_gen_seafront.inc.cpp, has the map and draws them). For any town
// by the sea with a walk along it: nothing here is of one place, and nothing carries a name.
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen::seafront {

constexpr double kStep = 2.5;     // from post to post, m
constexpr double kInland = 0.6;   // the railing, behind the edge of the wall
constexpr double kWalkNear = 25;  // a walk no further than that...
constexpr double kTownNear = 110; // ...and a street with a name: else it is a shore like any other
constexpr double kBench = 30, kShelter = 180; // one every so many metres

struct Site {
    std::function<double(V2d)> walk;   // how far the nearest way for people on foot is
    std::function<double(V2d)> street; // and the nearest street with a name
    std::function<bool(V2d, double)> free; // is there nothing so near (a street, a track, a house)?
    std::function<bool(V2d, V2d)> passed;  // does a way go down to the sea there, or a pier begin?
    std::function<bool(V2d)> fenced;   // has the map a railing or a wall of its own there?
};
struct Seat {
    V2d p, sea; // where, and towards the sea
    bool shelter = false;
};
struct Plan {
    std::vector<std::vector<V2d>> rails; // post by post
    std::vector<Seat> seats;
};

// line: the coast, the land on its left
inline void along(const std::vector<V2d>& line, const Site& at, Plan& out) {
    struct Spot {
        V2d p, d;
    };
    std::vector<Spot> v;
    double left = 0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double l = len(line[i] - line[i - 1]);
        if (l < 1e-6) continue;
        const V2d d = (line[i] - line[i - 1]) * (1 / l);
        for (; left <= l; left += kStep) v.push_back({line[i - 1] + d * left, d});
        left -= l;
    }
    std::vector<V2d> run, dirs;
    double bench = kBench / 2, shelter = kShelter / 2;
    const auto close = [&] {
        if (run.size() > 4) {
            for (std::size_t i = 1; i + 1 < run.size(); ++i) {
                bench += kStep, shelter += kStep;
                const V2d land = right_of(dirs[i]) * -1.0;
                if (const V2d q = run[i] + land * 6.5; shelter >= kShelter && at.free(q, 3.6) && i > 2 && i + 3 < run.size()) {
                    out.seats.push_back({q, land * -1.0, true});
                    shelter = bench = 0;
                } else if (const V2d b = run[i] + land * 2.6; bench >= kBench && at.free(b, 1.2)) {
                    out.seats.push_back({b, land * -1.0, false});
                    bench = 0;
                }
            }
            out.rails.push_back(run);
        }
        run.clear(), dirs.clear();
    };
    for (std::size_t i = 0; i < v.size(); ++i) {
        const V2d p = v[i].p - right_of(v[i].d) * kInland;
        const bool ok = at.walk(p) < kWalkNear && at.street(p) < kTownNear && at.free(p, 0.5) && !at.fenced(p);
        if (!ok || (!run.empty() && (len(p - run.back()) > kStep * 1.8 || at.passed(run.back(), p)))) close();
        if (ok) run.push_back(p), dirs.push_back(v[i].d);
    }
    close();
}

} // namespace omsi::routegen::seafront
