#pragma once
// One real crossing as its aerial photo and OpenStreetMap show it: the ground cell by cell, its kerbs, islands, zebras,
// stop lines, arrows and lights. crossing_read.cpp fills it in; crossing_fit.cpp picks the crossing that is most like it.
// All places in the arms' own coordinates (metres, x east, y north). `sure`: 0 not seen .. 1 plain to see.
#include <cstdint>
#include <string>
#include <vector>

#include "routegen/aerial_cross.hpp"

namespace omsi::routegen {

enum class Ground : std::uint8_t { unknown, asphalt, sidewalk, green, roof, water, shadow };

// what OpenStreetMap has there (the generator hands it over: this file knows nothing of the network)
struct CrossHint {
    enum Kind { zebra, signals, stop, give_way, island, bump, kerb_line, footway } kind = zebra;
    std::vector<V2d> at; // a point, or the way
    std::string tag;     // crossing:markings, surface, ... as it is written there
};

struct CrossSeen {
    // the ground: n x n cells of `cell` metres, the first one's south-west corner at lo, rows northwards
    int n = 0;
    double cell = 0.25;
    V2d lo;
    std::vector<Ground> ground;
    std::vector<float> ground_sure;

    struct Corner { // between road i and i + 1
        float radius = 0.f, sure = 0.f;
        std::vector<V2d> kerb; // from road i's edge to road i + 1's
    };
    struct Island {
        std::vector<V2d> rim;
        bool raised = true, green = false;
        float sure = 0.f;
    };
    struct Lane { // of those coming in, from the kerb
        bool left = false, ahead = false, right = false;
        float sure = 0.f;
    };
    struct Arm {
        float width = 0.f, offset = 0.f, width_sure = 0.f; // its carriageway at the mouth, its middle off the street's own (+ right going out)
        float median = 0.f, median_sure = 0.f;             // how wide
        bool zebra = false;
        float zebra_at = 0.f, zebra_wide = 3.f, zebra_turn = 0.f, zebra_sure = 0.f; // metres out from the middle, along the street, degrees off square (+: its right end, going out, lies farther out); no zebra: how sure that there is none
        float stop_at = 0.f, stop_sure = 0.f;
        std::vector<Lane> lanes;
    };
    std::vector<Corner> corners; // one per arm
    std::vector<Arm> arms;
    std::vector<Island> islands;
    std::vector<V2d> lights; // poles of its traffic lights
    V2d shift;               // the photo lies this far off the map (already taken off everything above)
    float sure = 0.f;        // how much of the crossing the photo tells at all (trees, shadows)
};

[[nodiscard]] CrossSeen read_crossing(const std::vector<editor::JunctionArmInfo>& arms, const SeenAt& photo, const std::vector<CrossHint>& hints, double half_side = 60.0);

} // namespace omsi::routegen
