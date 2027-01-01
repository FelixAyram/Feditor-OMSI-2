#pragma once
// The shapes a house gets over its photographed or drawn walls: its roof with chimneys and dormers, cornices, balconies,
// bay windows, the garden before it with its railings and gate, the drive over the sidewalk and the lowered kerb. All of
// it from one sheet of trims (f4_casa_piezas.dds) and one of ironwork (f4_casa_rejas.dds), some 150 triangles a house at
// most (a tall building, a flat roof: more, rooftop.hpp), and nothing on the sidewalk below head height nor on a neighbour's ground.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <utility>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"
#include "routegen/city_look.hpp"

namespace omsi::routegen {

// What its roof is, decided once for a house (its outline, sides, kind and height being final) and kept with its lot.
struct HouseShape {
    enum Roof : signed char { flat, gable, hip, mansard, sheet, half_hip, pyramid, skillion } roof = flat; // sheet: corrugated iron falling to the back
    bool mine = false;  // add_shape() makes the roof: add_house() must not
    bool across = false; // a gable's: its ridge runs back from the street
    float slope = 0;    // degrees
    float rise = 0;     // how far its top is above House::height
};
// The same for the same house every time. It brings the house in line: gable = true under any roof but a flat one (its
// walls end at the eaves, without a parapet), and under a mansard one storey less, as that is the roof's.
[[nodiscard]] HouseShape plan_shape(House& h, const CityLook& l);

// How far back the houses of a street stand (0: on the sidewalk's edge): the same for all of a side of a street, from a
// number that goes with it.
[[nodiscard]] double setback_of(const CityLook& l, unsigned street_seed);

// What lies round a house, asked in the coordinates its mesh has (its cell's, heights too). Any may be left empty: what
// needs it is left out then.
struct Around {
    struct Street {         // the nearest one
        double gap = 1e9;   // how far outside its paving, i.e. from its sidewalk's outer edge (negative: on it)
        double walk = 0;    // how wide its sidewalk is on this side (0: it has none)
        double z = 0;       // how high that sidewalk is
        bool plain = false; // no crossing: its kerb may be lowered here
    };
    struct Opening { // a door on a wall, as its photograph has it
        enum Kind : signed char { door, garage, bay } kind = garage;
        int wall = 0;
        double s0 = 0, s1 = 0; // metres from the wall's first corner
    };
    std::function<Street(V2d)> street;
    std::function<double(V2d)> ground;             // the terrain
    std::function<bool(V2d)> taken;                // another house, a tree, a pole
    std::vector<std::pair<V2d, V2d>> fronts;       // the street walls of the houses beside it, counter-clockwise as its own
    std::vector<Opening> openings;                 // known ones (of drawn walls they need not be told)
    // the picture on a wall at s metres along it and z above its base: with it a bay window is made of the photograph
    std::function<bool(int wall, double s, double z, float* uv, std::uint16_t& mat)> skin;
    bool fittings = true;                          // what stands on roofs and out of walls (rooftop.hpp); false: balconies and roofs only, as ever
    std::function<bool(V2d)> roof_taken;           // another volume of the same building stands on its roof there: nothing goes there
    std::function<bool(V2d)> green;                // the aerial has plants there
    double lat = 45;                               // panels and dishes look to the equator
    // a yard with a high wall instead of a fence: told where it runs (the yard to the left of a to b), how high the ground
    // is there, and where it is open (metres from a). Empty: a fence like anybody's.
    std::function<void(V2d a, V2d b, double za, double zb, const std::vector<std::pair<double, double>>& open)> wall;
};
// Adds all that to the mesh the house's walls are in. h: as add_house() had it (h.roofed as it was before the caller
// turned it off for a roof of ours). Returns how many triangles it took.
int add_shape(o3d::WritableMesh& m, const House& h, const CityLook& l, const HouseShape& s, const Around& a);

// The sheets into <dir> (a texture folder), unless they are there.
bool write_shape_textures(const std::filesystem::path& dir);
bool write_wood_textures(const std::filesystem::path& dir); // (the Alps' boards: house_wood.inc.cpp; only where a look has CityLook::wood)
constexpr const char* kPiecesTexture = "f4_casa_piezas.dds";
constexpr const char* kIronTexture = "f4_casa_rejas.dds"; // cut out by its alpha: [matl_alpha] 1
constexpr const char* kThingsTexture = "f4_casa_cosas.dds"; // so is this one: what is on roofs, tall buildings' balconies
constexpr const char* kThingsNight = "f4_casa_cosas_noche.dds"; // its lit windows
[[nodiscard]] inline bool is_cut_out(const std::string& texture) { return texture == kIronTexture || texture == kThingsTexture; }
// Trims are left out of the collision mesh: a bus stops at walls, not at an awning.
[[nodiscard]] inline bool is_trim(const std::string& texture) { return texture.rfind("f4_casa_", 0) == 0 || texture.rfind("f4_local_", 0) == 0; }

} // namespace omsi::routegen
