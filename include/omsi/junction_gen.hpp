#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "omsi/map_types.hpp"
#include "omsi/o3d_writer.hpp"

namespace omsi::editor {

// Junction / roundabout generator: from 2+ road splines that end around a common point, one .sco (+ .o3d)
// that closes the gap: a road plate with rounded kerbs, sidewalk corners with their kerb, a raised island
// (roundabout) and the [path]s that join the lanes.
//
// Lane logic (StreetGen / lane-connectivity style): an incoming lane only ever joins an outgoing lane of
// ANOTHER arm (never its own arm - no U-turns, two same-direction lanes of an avenue are never joined - and
// never a lane coming the other way: no head-on links). Which incoming lane serves which turn follows the
// side the traffic keeps, read from the splines themselves (works for right- and left-hand traffic): the
// kerb-side lane turns to the kerb side and goes straight, the inner lane turns across and goes straight,
// middle lanes go straight; a turn ends in the matching lane of the exit (kerb side / inner side). A
// roundabout circulates the way that traffic keeps (anticlockwise for right-hand traffic).
//
// Turn moves of an incoming lane (bits): which movements it may make. "Kerb" is the turn to the side the
// traffic keeps (right in right-hand traffic), "across" the turn over the oncoming lanes (left there).
enum : std::uint8_t { kMoveKerb = 1, kMoveStraight = 2, kMoveAcross = 4 };
struct JunctionLaneRule {
    std::int32_t spline_id = 0;        // the road the rule belongs to
    std::vector<std::uint8_t> moves;   // per incoming lane, kerb side first; 0 = automatic
};
struct JunctionParams {
    int kind = 0;               // 0 crossing, 1 roundabout
    bool pedestrians = true;    // pedestrian paths round every sidewalk corner
    bool sidewalks = true;      // sidewalk corners + kerb in the mesh
    bool crossings = false;     // zebra crossing over every mouth + the pedestrian paths that cross there
    float corner_radius = 8.f;  // kerb radius at the corners (crossing), clamped to what fits
    float ring_radius = 16.f;   // roundabout: outer kerb radius
    float ring_width = 7.f;     // roundabout: carriageway width
    float flare = 6.f;          // roundabout: how far the kerb flares into each arm
    int ring_lanes = 1;         // roundabout: lanes round the ring (1..3)
    std::vector<JunctionLaneRule> lane_rules; // crossing: which incoming lane may turn where (else automatic)
    // textures picked by the user (a texture file, e.g. from a .sco / .sli of the map); empty = from the roads
    std::filesystem::path tex_road, tex_side, tex_kerb, tex_island;
    int texture_arm = 0;        // arm whose road / sidewalk textures are used
    float texture_scale = 1.f;  // multiplies the texture size taken from the .sli
    int variant = 0;            // Regenerate: another kerb radius / ring size
};

struct JunctionPath {
    float x = 0.f, y = 0.f, z = 0.f; // object-local (x east, y north, z up)
    float heading_deg = 0.f;         // clockwise from +y
    float radius = 0.f;              // > 0 right turn, 0 straight
    float length = 0.f;
    float grad_start = 0.f, grad_end = 0.f; // fractions
    int typ = 0;
    float width = 3.f;
    int direction = 0; // 0 forward, 2 both ways
    int blinker = 0;   // 2 left, 3 right
};

struct JunctionArmInfo {
    std::int32_t spline_id = 0;
    std::string sli_name;
    float road_width = 0.f;
    float sidewalk_left = 0.f, sidewalk_right = 0.f;
    int lanes_in = 0, lanes_out = 0, peds = 0;
    std::vector<std::uint8_t> moves;     // crossing: the moves each incoming lane got (kerb side first)
    std::uint8_t moves_possible = 0;     // crossing: the moves this road has at all (other roads there)
};

struct JunctionMaterial {
    std::filesystem::path sli; // texture tokens resolve from here
    std::string token;         // empty: white
    int alpha = 0;
    std::string generated;     // "zebra": the texture is drawn by write_junction_sco (no .sli token)
    std::filesystem::path file; // a texture file picked by the user (wins over sli + token)
};

struct JunctionResult {
    std::string error;
    std::vector<std::string> warnings;
    o3d::WritableMesh mesh; // centred on (cx, cy, cz); materials' textures filled by write_junction_sco
    std::vector<JunctionMaterial> materials;
    std::vector<JunctionPath> paths;
    float cx = 0.f, cy = 0.f, cz = 0.f;
    std::vector<JunctionArmInfo> arms;
    int car_links = 0, ped_links = 0, crossings = 0;
    int off_road_paths = 0; // car paths whose centre line leaves the road plate (onto a sidewalk)
    bool right_hand = true;
    float ring_radius_used = 0.f, corner_radius_used = 0.f;
};

[[nodiscard]] JunctionResult build_junction(const std::vector<map::SplineInst>& splines,
                                            const std::filesystem::path& omsi_root, const JunctionParams& prm);

// dir/stem.sco, dir/model/stem.o3d, dir/texture/*. Empty path + err on failure.
[[nodiscard]] std::filesystem::path write_junction_sco(const JunctionResult& r, const std::filesystem::path& dir,
                                                       const std::string& stem, const std::filesystem::path& omsi_root,
                                                       std::string& err);

} // namespace omsi::editor
