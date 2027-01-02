#pragma once

// Map union: two installed OMSI 2 maps become one new classic (300 m) map.
//
// Each map is placed freely (move, rotate around its centre, raise/lower). Every [object] / [spline] is moved
// to its new world position and filed into the 300 m tile it now lands on, so [worldcoordinates] maps
// (Spandau's ~372 m tiles) and rotated maps become an ordinary 300 m grid. Terrain heights and painted ground
// layers are resampled onto the new tiles, tiles between the maps ("bridge" tiles) get a terrain that blends
// the heights of both edges, the second map's ids are moved past the first's [NextIDCode], and its timetable
// (tracks, trips, lines, bus stops, station links), entrypoints and signal routes follow its objects.
// Tile .map blocks are kept line by line: only positions, headings, heights and ids are rewritten.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace omsi::map::merge {

constexpr double kCell = 300.0; // tile size of the merged map

// Where a map goes in the merged map: rotate around the map's centre (pivot), then move.
struct Placement {
    double tx = 0.0, ty = 0.0; // metres (x east, y north)
    double rot_deg = 0.0;      // clockwise seen from above (the way OMSI headings turn)
    double dz = 0.0;           // metres added to terrain, splines, absolute-height objects, water
};

// Map frame -> merged frame.
struct Xf {
    double c = 1.0, s = 0.0, px = 0.0, py = 0.0, tx = 0.0, ty = 0.0, dz = 0.0, rot = 0.0;
    void fwd(double x, double y, double& ox, double& oy) const {
        const double dx = x - px, dy = y - py;
        ox = dx * c + dy * s + px + tx;
        oy = -dx * s + dy * c + py + ty;
    }
    void inv(double x, double y, double& ox, double& oy) const {
        const double dx = x - px - tx, dy = y - py - ty;
        ox = dx * c - dy * s + px;
        oy = dx * s + dy * c + py;
    }
};
[[nodiscard]] Xf make_xf(double pivot_x, double pivot_y, const Placement& p);

// What the union screen draws: tile squares and the road / rail network of a map, in the map's own frame.
struct PreviewTile {
    std::int32_t gx = 0, gy = 0;
    double ox = 0.0, oy = 0.0, size = kCell; // south-west corner and side
    float avg_h = 0.f, min_h = 0.f, max_h = 0.f;
    bool has_terrain = false;
};
struct MapPreview {
    std::filesystem::path dir;
    std::string folder, friendly; // UTF-8
    bool world_coordinates = false;
    std::vector<PreviewTile> tiles;
    std::vector<std::vector<float>> roads; // x,y pairs
    std::vector<std::vector<float>> rails;
    double pivot_x = 0.0, pivot_y = 0.0;
    double min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;
    int objects = 0, splines = 0, lines = 0, entrypoints = 0;
    std::string error; // UTF-8, empty when loaded
};
// Reads every tile of maps\<folder> (seconds on big maps: call it off the UI thread).
[[nodiscard]] std::shared_ptr<MapPreview> load_preview(const std::filesystem::path& omsi_root,
                                                       const std::filesystem::path& map_dir);

using Cell = std::pair<std::int32_t, std::int32_t>;
// 300 m cells of the merged map the placed map's tile squares overlap (sorted, unique).
[[nodiscard]] std::vector<Cell> covered_cells(const MapPreview& m, const Placement& p);
// Shortest gap in metres between the tile squares of the two placed maps (0 when they touch or overlap).
[[nodiscard]] double footprint_gap(const MapPreview& a, const Placement& pa, const MapPreview& b,
                                   const Placement& pb);
// Shortest chain of empty cells joining the two cell sets (4-neighbours). Empty when they already touch.
[[nodiscard]] std::vector<Cell> auto_bridge(const std::vector<Cell>& a, const std::vector<Cell>& b);
// True when a and b are joined through a, b and bridge cells (sharing an edge, or overlapping).
[[nodiscard]] bool cells_connected(const std::vector<Cell>& a, const std::vector<Cell>& b,
                                   const std::vector<Cell>& bridge);
// Mean terrain height of the tiles of each map that face the other one: b.dz that makes them meet.
[[nodiscard]] double matching_dz(const MapPreview& a, const Placement& pa, const MapPreview& b,
                                 const Placement& pb);

struct Plan {
    std::filesystem::path omsi_root;
    std::filesystem::path a_dir, b_dir; // the first map keeps its ids, settings, AI lists and timetable header
    Placement pa, pb;
    std::string folder;   // maps\<folder> (UTF-8)
    std::string friendly; // UTF-8
    std::vector<Cell> bridge;
    bool huge = false;    // over 4000 tiles too (it was asked: the game may not open it)
};

struct Progress {
    std::atomic<float> frac{0.f};
    std::atomic<bool> done{false};
    std::mutex mu;
    std::string stage;               // UTF-8, under mu
    bool ok = false;                 // valid once done
    std::string error;               // UTF-8
    std::filesystem::path global_cfg;
    std::vector<std::string> report; // UTF-8 lines
    void set_stage(const std::string& s, float f) {
        std::lock_guard lk(mu);
        stage = s;
        frac = f;
    }
};

// Builds maps\<plan.folder>. Blocking; sets progress.done at the end (also on failure).
void run_merge(const Plan& plan, Progress& progress);

} // namespace omsi::map::merge
