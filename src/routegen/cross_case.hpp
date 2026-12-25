#pragma once
// One crossing of the generator on its own: what it is made from, kept in a file (cross_sim.exe makes it again in a
// moment, with no map), and what is wrong with the result.
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "omsi/junction_gen.hpp"
#include "omsi/map_types.hpp"
#include "routegen/aerial_cross.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

constexpr int kCasePx = 800;

struct CrossCase {
    int id = -1;
    std::string note;
    editor::JunctionParams p;
    std::vector<map::SplineInst> arms;
    std::vector<editor::JunctionWay> near_; // the streets beside it that do not meet it (same height)
    std::vector<editor::JunctionWay> own;   // all the streets there are, as they are laid (to look at)
    std::vector<unsigned char> bgr;         // the photo: 120 m, square, north up, the crossing in the middle
    [[nodiscard]] int side() const;         // its pixels across
    [[nodiscard]] Rgb at(V2d q) const;
};
bool save_case(const std::filesystem::path& dir, const CrossCase& c);
bool load_case(const std::filesystem::path& dir, int id, CrossCase& c);

// The streets' ground inside a crossing and the way each allowed turn takes through them, for the crossing tool.
void ground_of(const Network& n, int cluster, const std::vector<int>& inner, const TurnRules& t, editor::JunctionParams& p);

// Is there grass at a place on the photo? Asphalt is grey: what colour it has down the middle of the streets is the photo's own
// tint (greenish over Buenos Aires), and is taken off first.
[[nodiscard]] std::function<bool(float, float)> grass_on(const SeenAt& seen, const std::vector<editor::JunctionWay>& ways);

struct CrossFlaws {
    int off = 0;         // links whose line comes too near a kerb
    double lane = 0;     // m2 a bus takes along the links that are no asphalt
    double hole = 0;     // m2 with nothing on them, shut in by the crossing
    double street = 0;   // m2 of a street's own asphalt (its own or a neighbour's) under a sidewalk or an island
    double lost = 0;     // m2 the map has as street and the crossing not as asphalt
    double extra = 0;    // m2 of asphalt neither on a street, nor used by a link, nor by a street's corner
    double proven = 0;   // m2 of the like where the photo shows road: no flaw
    int tight = 0;       // links with a bend no bus makes (under 5 m)
    int bends = 0;       // the pieces of them that are (one bend may be laid as several arcs: told, not counted)
    int kink = 0;        // links that start or end across their lane
    int none = 0;        // roads with traffic coming in and no link
    bool error = false;
    [[nodiscard]] double score() const {
        return error ? 1000 : off * 20 + lane * 2 + hole * 4 + street + lost + extra * 0.15 + tight * 4 + kink * 8 + none * 15;
    }
    [[nodiscard]] std::string text() const;
};
[[nodiscard]] CrossFlaws flaws_of(const editor::JunctionResult& r, const editor::JunctionParams& p, const std::vector<editor::JunctionWay>& near_,
                                  const SeenAt* seen = nullptr); // (the photo, in the arms' own coordinates)
// A roundabout that leaves a road out, runs over a kerb or lacks some of its streets' asphalt: as its streets are mapped, if that
// is any better. true: r and p are the new ones.
bool ring_as_streets(const std::vector<map::SplineInst>& arms, const std::filesystem::path& omsi_root, editor::JunctionParams& p, editor::JunctionResult& r,
                     const std::vector<editor::JunctionWay>& beside);
// A crossing whose sidewalk lies on the asphalt of a street that only passes by it (the foot of a ramp, two streets on a quay):
// without one, where that is better. true: r and p are the new ones.
bool bare_walks(const std::vector<map::SplineInst>& arms, const std::filesystem::path& omsi_root, editor::JunctionParams& p, editor::JunctionResult& r,
                const std::vector<editor::JunctionWay>& beside);
// points along a path every ~0.5 m (world: the result's own middle added)
[[nodiscard]] std::vector<V2d> line_of(const editor::JunctionPath& p, V2d mid);

} // namespace omsi::routegen
