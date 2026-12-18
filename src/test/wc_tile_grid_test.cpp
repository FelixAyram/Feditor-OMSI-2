// Tile grid of [worldcoordinates] maps (and classic 300 m maps, which must not change).
//
// The world-coordinates case is Berlin-Spandau's crossing at tile_2403_11279 (object 191432,
// Kreuz_MC\Extra_Altst_4_5.sco): the road splines 156076 (tile_2403_11280, the row north) and 156078
// (tile_2402_11279, the column west) end on its two edges in OMSI. Rows of such maps are w(gy) wide and
// high, w(gy) = 2πR·cos(lat(gy))/2^16 (371.9764 m for row 11279), and tiles of the same column sit straight
// above each other around the camera - the layout used to count columns from the map's westmost one
// (2379), which put row 11280 0.68 m west of row 11279 at column 2403.

#include "omsi/map_tile_layout.hpp"
#include "omsi/spline_types.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace {

int fail(const std::string& msg) {
    std::cerr << "FAIL: " << msg << '\n';
    return 1;
}

constexpr double kPi = 3.14159265358979323846;

struct V2 {
    double x = 0.0;
    double y = 0.0;
};

// OMSI heading: degrees clockwise from north (+y); a positive radius turns the heading up along the spline.
V2 spline_end(const V2 start, const double heading_deg, const double length, const double radius) {
    const double h0 = heading_deg * kPi / 180.0;
    if (std::abs(radius) < 1e-6) return {start.x + length * std::sin(h0), start.y + length * std::cos(h0)};
    const double turn = length / radius;
    const double chord = 2.0 * radius * std::sin(turn / 2.0);
    const double hm = h0 + turn / 2.0;
    return {start.x + chord * std::sin(hm), start.y + chord * std::cos(hm)};
}

// A point of an object in its own frame (x right, y ahead) placed at pos with heading.
V2 object_point(const V2 pos, const double heading_deg, const V2 local) {
    const double h = heading_deg * kPi / 180.0;
    return {pos.x + local.x * std::cos(h) + local.y * std::sin(h), pos.y - local.x * std::sin(h) + local.y * std::cos(h)};
}

struct Spandau {
    // tile_2403_11279.map: [object] 191432, the crossing's paths run local y -8.5 .. +8.5
    V2 crossing{0.283149687538582, 335.867301540659};
    double crossing_heading = 9.77740508841378;
    // tile_2403_11280.map: [spline_h] 156076, ends on the crossing's north edge
    V2 s76{8.00281531141587, 15.8119564599624};
    double s76_heading = 186.626207435981;
    double s76_length = 43.9999986223022;
    double s76_radius = 799.9999874454;
    // tile_2402_11279.map: [spline] 156078, starts on the crossing's south edge
    V2 s78{370.815828385333, 327.490878362878};
};

// World gaps (m) of both joints for a layout.
struct Gaps {
    double north = 0.0; // spline 156076 end -> crossing north edge
    double south = 0.0; // spline 156078 start -> crossing south edge
};

Gaps spandau_gaps(const omsi::map::GlobalMap& g, const omsi::map::MapTileLayout& layout) {
    const Spandau s{};
    const auto t79 = omsi::map::grid_tile_rect_at(g, layout, 2403, 11279);
    const auto t80 = omsi::map::grid_tile_rect_at(g, layout, 2403, 11280);
    const auto w79 = omsi::map::grid_tile_rect_at(g, layout, 2402, 11279);

    const V2 north_local = object_point(s.crossing, s.crossing_heading, {0.0, 8.5});
    const V2 south_local = object_point(s.crossing, s.crossing_heading, {0.0, -8.5});
    const V2 north{t79.origin_x + north_local.x, t79.origin_y + north_local.y};
    const V2 south{t79.origin_x + south_local.x, t79.origin_y + south_local.y};

    const V2 e76 = spline_end(s.s76, s.s76_heading, s.s76_length, s.s76_radius);
    const V2 end76{t80.origin_x + e76.x, t80.origin_y + e76.y};
    const V2 start78{w79.origin_x + s.s78.x, w79.origin_y + s.s78.y};

    Gaps out{};
    out.north = std::hypot(end76.x - north.x, end76.y - north.y);
    out.south = std::hypot(start78.x - south.x, start78.y - south.y);
    return out;
}

void write_stub(const fs::path& p) {
    std::ofstream f(p);
    f << "[version]\n1\n";
}

} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "omsi_wc_tile_grid_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    // ---- [worldcoordinates]: Spandau's crossing --------------------------------------------------------
    omsi::map::GlobalMap g{};
    g.world_coordinates = true;
    g.root = root;
    for (const auto& [gx, gy] : {std::pair{2379, 11279}, std::pair{2402, 11279}, std::pair{2403, 11279},
                                  std::pair{2403, 11280}, std::pair{2402, 11280}, std::pair{2413, 11290}}) {
        const auto name = "tile_" + std::to_string(gx) + "_" + std::to_string(gy) + ".map";
        write_stub(root / name);
        g.tiles.push_back({gx, gy, root / name});
    }

    // row size: OMSI's 371.976 m joints of row 11279
    if (std::abs(omsi::map::tile_size_meters_from_grid_y(11279) - 371.9764f) > 0.005f)
        return fail("row 11279 size " + std::to_string(omsi::map::tile_size_meters_from_grid_y(11279)));

    // the editor's own spline curve ends where the arc above does (same heading/radius convention)
    {
        const Spandau s{};
        omsi::map::SplineInst sp{};
        sp.position = {static_cast<float>(s.s76.x), static_cast<float>(s.s76.y), 33.88f, 1.f};
        sp.heading_deg = static_cast<float>(s.s76_heading);
        sp.length = static_cast<float>(s.s76_length);
        sp.radius = static_cast<float>(s.s76_radius);
        const auto e = omsi::spline::evaluate_spline(sp, sp.length);
        const V2 arc = spline_end(s.s76, s.s76_heading, s.s76_length, s.s76_radius);
        const double d = std::hypot(e.x - arc.x, e.y - arc.y);
        if (d > 0.005) return fail("evaluate_spline end differs from the arc by " + std::to_string(d) + " m");
    }

    // the old layout (westmost column as anchor) is what broke the crossing: proves the check sees it
    {
        const auto old_layout = omsi::map::build_map_tile_layout(g, 2379, 11279);
        const auto gaps = spandau_gaps(g, old_layout);
        if (gaps.north < 0.5) return fail("old anchor north gap only " + std::to_string(gaps.north));
        std::cout << "old anchor (2379): north gap " << gaps.north << " m, south gap " << gaps.south << " m\n";
    }

    // the session anchored on the crossing's tile: both joints close (OMSI: 0.5 mm north, ~1 cm south)
    {
        auto gs = g;
        omsi::map::set_world_grid_anchor(gs, 2403, 11279);
        const auto layout = omsi::map::build_map_tile_layout(gs);
        if (layout.origin_anchor_gx != 2403 || layout.origin_anchor_gy != 11279) return fail("anchor not used");
        const auto gaps = spandau_gaps(gs, layout);
        std::cout << "anchor (2403,11279): north gap " << gaps.north << " m, south gap " << gaps.south << " m\n";
        if (gaps.north > 0.01) return fail("north joint gap " + std::to_string(gaps.north));
        if (gaps.south > 0.03) return fail("south joint gap " + std::to_string(gaps.south));
    }

    // without a session anchor, a world-coordinates map lays out around its [mapcam] tile (Spandau: 2402,11280)
    {
        auto gm = g;
        gm.mapcam.valid = true;
        gm.mapcam.grid_x = 2402;
        gm.mapcam.grid_y = 11280;
        const auto layout = omsi::map::build_map_tile_layout(gm);
        if (layout.origin_anchor_gx != 2402 || layout.origin_anchor_gy != 11280) return fail("mapcam anchor not used");
        const auto gaps = spandau_gaps(gm, layout);
        std::cout << "mapcam anchor (2402,11280): north gap " << gaps.north << " m, south gap " << gaps.south
                  << " m\n";
        // one column from the anchor: one row step's 2.8 cm at most
        if (gaps.north > 0.035) return fail("mapcam north joint gap " + std::to_string(gaps.north));
        if (gaps.south > 0.03) return fail("mapcam south joint gap " + std::to_string(gaps.south));
        // a [mapcam] off the map is ignored (the WC tables span tiles + anchor)
        gm.mapcam.grid_x = 0;
        gm.mapcam.grid_y = 0;
        const auto off = omsi::map::build_map_tile_layout(gm);
        if (off.origin_anchor_gx != 2379 || off.origin_anchor_gy != 11279) return fail("off-map mapcam used");
        if (off.wc_nx > 100 || off.wc_ny > 100) return fail("off-map mapcam grew the WC tables");
    }

    // seams of one row / one column at the anchor stay closed
    {
        auto gs = g;
        omsi::map::set_world_grid_anchor(gs, 2403, 11279);
        const auto layout = omsi::map::build_map_tile_layout(gs);
        const auto r00 = omsi::map::grid_tile_rect_at(gs, layout, 2402, 11279);
        const auto r10 = omsi::map::grid_tile_rect_at(gs, layout, 2403, 11279);
        const auto r11 = omsi::map::grid_tile_rect_at(gs, layout, 2403, 11280);
        if (!r00.resolved || !r10.resolved || !r11.resolved) return fail("rect not resolved");
        if (std::abs(r10.origin_x - (r00.origin_x + r00.width_m)) > 0.005f) return fail("X seam gap");
        if (std::abs(r11.origin_y - (r10.origin_y + r10.height_m)) > 0.005f) return fail("Y seam gap");
        if (std::abs(r11.origin_x - r10.origin_x) > 0.005f) return fail("column not straight at the anchor");
        if (std::abs(r10.origin_x) > 0.001f || std::abs(r10.origin_y) > 0.001f) return fail("anchor tile not at 0,0");

        // an empty cell rows and columns away from the anchor is found (camera tile, tile creation)
        for (const auto& [gx, gy] : {std::pair{2405, 11281}, std::pair{2398, 11277}, std::pair{2410, 11286}}) {
            const auto rect = omsi::map::grid_tile_rect_at(gs, layout, gx, gy);
            const auto cell = omsi::map::grid_cell_at_world_xy(gs, layout, rect.origin_x + rect.width_m * 0.5f,
                                                               rect.origin_y + rect.height_m * 0.5f);
            if (!cell.resolved || cell.grid_x != gx || cell.grid_y != gy)
                return fail("empty cell (" + std::to_string(gx) + "," + std::to_string(gy) + ") resolved to (" +
                            std::to_string(cell.grid_x) + "," + std::to_string(cell.grid_y) + ")" +
                            (cell.resolved ? "" : " unresolved"));
        }
    }

    // ---- classic 300 m map: unchanged (min grid at 0,0; anchors and [mapcam] ignored) -------------------
    {
        const fs::path croot = root / "classic";
        fs::create_directories(croot, ec);
        omsi::map::GlobalMap c{};
        c.world_coordinates = false;
        c.root = croot;
        for (const auto& [gx, gy] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{0, 1}, std::pair{-2, 3}}) {
            const auto name = "tile_" + std::to_string(gx) + "_" + std::to_string(gy) + ".map";
            write_stub(croot / name);
            c.tiles.push_back({gx, gy, croot / name});
        }
        c.mapcam.valid = true;
        c.mapcam.grid_x = 1;
        c.mapcam.grid_y = 0;
        omsi::map::set_world_grid_anchor(c, 1, 0);
        if (c.wc_anchor_set) return fail("classic map took a world-grid anchor");
        const auto layout = omsi::map::build_map_tile_layout(c);
        if (layout.origin_anchor_gx != -2 || layout.origin_anchor_gy != 0) return fail("classic anchor moved");
        const auto o10 = omsi::map::tile_origin_xy(layout, 1, 0);
        const auto o01 = omsi::map::tile_origin_xy(layout, 0, 1);
        const auto o00 = omsi::map::tile_origin_xy(layout, 0, 0);
        if (std::abs(o10.first - o00.first - 300.f) > 0.001f || std::abs(o10.second - o00.second) > 0.001f)
            return fail("classic X step not 300");
        if (std::abs(o01.second - o00.second - 300.f) > 0.001f || std::abs(o01.first - o00.first) > 0.001f)
            return fail("classic Y step not 300");
        if (std::abs(o00.first - 600.f) > 0.001f || std::abs(o00.second) > 0.001f)
            return fail("classic origin of tile 0_0 moved");
        if (omsi::map::tile_size_meters_at_grid(c, layout, 0, 0) != 300.f) return fail("classic size not 300");
    }

    fs::remove_all(root, ec);
    std::cout << "OK wc_tile_grid_test\n";
    return 0;
}
