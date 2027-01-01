#pragma once
// What an underground railway is built of: its tunnel's splines, the textures of its stations, its moving stairs and the
// way down to it from the street. Where they go: route_map_gen_metro.inc.cpp.
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::metro {
constexpr double kHigh = 4.6;      // the tunnel, over the rails' foot
constexpr double kWall = 2.05;     // from the middle of a track to the tunnel's wall
constexpr double kEdge = 1.62;     // and to the platform's edge
constexpr double kPlatform = 1.02; // the platform over the rails' foot
constexpr double kBeam = 1.55;     // a monorail's floor under its beam's top
constexpr double kStep = 0.4, kRise = 0.23094; // one step of the stairs: 30 degrees

// A side of a track's tunnel: closed by its wall, or open to the track beside it, so many decimetres wide; hall: a station,
// where only the bed is the spline's.
struct Section {
    int l = 0, r = 0; // 0: the wall
    bool hall = false;
    bool mono = false; // a monorail's beam in place of the rails, its floor that much lower
    bool operator==(const Section&) const = default;
};
[[nodiscard]] std::string section_file(const Section& s);
bool write_section(const std::filesystem::path& dir, const Section& s);
bool write_textures(const std::filesystem::path& texture_dir);
bool write_walkway(const std::filesystem::path& dir); // f4_subte_paso.sli: where people walk, nothing to see

// A mesh put together from quads, each seen from the side `see` lies on
struct Mesher {
    using P3 = std::array<double, 3>;
    o3d::WritableMesh m;
    int mat(const std::string& texture);
    void quad(const std::array<P3, 4>& p, P3 see, int material, const std::array<std::array<double, 2>, 4>& uv);
    // lying flat (up or down) and standing: the texture `per` times a metre
    void flat(const std::array<V2d, 4>& p, double z, bool up, int material, double per);
    void wall(V2d a, V2d b, double z0, double z1, V2d see, int material, double per, double u0 = 0);
    void box(V2d c, V2d d, double half_l, double half_w, double z0, double z1, int material, double per, bool top = true, bool bottom = false);
};

// The moving stairs: they climb `rise` m towards +y from the origin (their foot). up: which way they run
[[nodiscard]] std::string escalator_stem(double rise, bool up);
bool write_escalator(const std::filesystem::path& dir, double rise, bool up);
// A .sco of a mesh whose heights are the world's. hole: the outline (seen from above, the object's own metres) that is cut
// out of the ground, with its heights
bool write_deep_sco(const std::filesystem::path& dir, const std::string& stem, o3d::WritableMesh m, const std::vector<std::array<double, 3>>& hole = {});
} // namespace omsi::routegen::metro
