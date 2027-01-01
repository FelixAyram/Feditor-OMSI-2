#pragma once
// A closed wood as it is seen from outside: the roof of its crowns and the leafy edge down to the ground, one surface for
// all of it. And which places of a square of measured heights are such a wood (footprints.hpp, CanopyHeights).
#include <cstdint>
#include <functional>
#include <vector>

#include "omsi/o3d_writer.hpp"

namespace omsi::routegen {

// The woods in a square of heights (n x n, the first row the south, m of leaves over the ground, < 0: not known), by
// cells x cells: how high its crowns are, 0: no wood (fewer than half of it under leaves), -1: not known.
[[nodiscard]] std::vector<float> wood_cells(const std::vector<float>& h, int n, int cells, double least = 3.0);
// A few trees together are no wood: groups of fewer than `few` cells go, but for those that reach the square's edge.
void drop_groves(std::vector<float>& cells, int n, int few);

// The woods from `from` m on (away: (n / 2) x (n / 2), each four cells' distance), and not the crumbs of them that leaves.
void keep_far(std::vector<float>& cells, int n, const std::vector<float>& away, double from);

// What the coarse picture says of a place past the map's edge: the leaves over 3 x 3 of its points (< 0: not known).
struct FarTrees {
    enum : std::uint8_t { unknown, none, tree, wood } what = unknown;
    double high = 0;
};
[[nodiscard]] FarTrees far_trees(const int (&h)[9]);

namespace decor {

struct Canopy {
    // What a cell is: no wood; its own; wood of the same cells that another mesh draws; wood of other cells there
    enum : std::uint8_t { none, own, same, other };
    int n = 0;                       // cells a side, and one more all round in `what` and `high`: (n + 2) x (n + 2)
    double x = 0, y = 0, step = 0;   // the first one's south-west corner in the mesh, a cell's side
    std::vector<std::uint8_t> what;
    std::vector<float> high;         // m over the ground
    std::int64_t gx = 0, gy = 0;     // the first cell's number among all of that size: its neighbour's edge is the same as its own
    int across = 0;                  // cells to a tile's side: their rows wave, but for the tile's edges (0: straight)
    double wave = 0;                 // how far, m
    int firs = 0;                    // of a hundred crowns: pointed ones
    bool full = false;               // seen from near: the others are domes (12 triangles each, else 4)
    double foot = 0.6;               // how far its edge goes into the ground
    std::function<double(double, double)> ground; // the ground's height at a place of the mesh
};
[[nodiscard]] int canopy_size(const Canopy& c); // triangles
void canopy(o3d::WritableMesh& m, const Canopy& c); // (with the picture of decor::wood)

// The same for a square of country nobody goes to, c without `what` and `high`: those by the leaves' heights at a place
// (< 0: not known). wet: nothing grows there; ends: a wood that goes on past the square has its edge there all the same;
// ones: how many trees by themselves at the most. How much was drawn; -1: too little is known there, nothing was.
int far_canopy(o3d::WritableMesh& m, Canopy c, const std::function<int(double, double)>& leaves, const std::function<bool(double, double)>& wet, const std::function<bool(double, double)>& ends, int ones);

} // namespace decor

// A tile's woods cut into the pieces they are drawn in, kForestParts x kForestParts of them, each of fine cells where
// somebody comes near and of cells twice as wide farther on.
constexpr int kForestParts = 4;
struct ForestPlan {
    struct Part {
        int px = 0, py = 0;
        decor::Canopy c; // (its place from the tile's south-west corner; no `ground` yet)
    };
    std::vector<Part> parts;
    double fine_to = 0; // as far from a street as the fine cells go, m
    int triangles = 0;
};
// high: n x n cells (n a multiple of 2 kForestParts), m, 0 no wood. away: (n / 2) x (n / 2), how far each four of them are
// from the nearest street or track. beyond: the cells past the tile's edges, n each: west, east, south, north. side: the
// tile's, m. firs: decor::Canopy's. most: triangles; a tile that would take more has fewer fine cells.
[[nodiscard]] ForestPlan plan_forest(const std::vector<float>& high, int n, const std::vector<float>& away, const std::vector<float> (&beyond)[4], double side, int firs, int most);

} // namespace omsi::routegen
