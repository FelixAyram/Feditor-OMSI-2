#pragma once
// What a generated map has to look at beyond its streets: great bridges, stations, landmarks, and the country that goes on
// past its edge. All made of a few parts, with pictures of its own (no file of anybody else).
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::decor {

struct V3 {
    double x = 0, y = 0, z = 0;
};
// The plain colours (f4_deco.bmp), then the pictures
enum Paint { kSteel, kDark, kWhite, kRed, kOrange, kGreen, kConcrete, kStone, kBrick, kCopper, kYellow, kGlass, kWood, kBlue, kSand, kBlack, kPaints };
enum Picture { kPlain, kWindows, kCrown, kGrass, kField, kTown, kBeach, kSea, kTiles, kPictures };

void begin(o3d::WritableMesh& m); // its materials
void quad(o3d::WritableMesh& m, V3 a, V3 b, V3 c, V3 d, Paint paint); // seen from where they turn against the clock
void bar(o3d::WritableMesh& m, V3 a, V3 b, double wide, Paint paint);
void block(o3d::WritableMesh& m, V3 c, V2d d, double hl, double hw, double z1, Paint paint); // from c.z up to z1
void round(o3d::WritableMesh& m, V3 c, double r0, double r1, double z1, int sides, Paint paint, bool lid = true); // a cone, a pipe
void ground(o3d::WritableMesh& m, V3 a, V3 b, V3 c, V3 d, Picture what);
void house(o3d::WritableMesh& m, V3 c, V2d d, double hl, double hw, double high, bool pitched, unsigned seed); // seen from far
void wood(o3d::WritableMesh& m, V3 c, double r, double high, unsigned seed); // a crown, or a clump of them

// A power station's cooling tower; one of fewer m2 than that is a box of fans on the ground or a roof
constexpr double kCoolingLeast = 300;
inline bool cooling_tower(const Tags& t) { return tag(t, "man_made") == "cooling_tower" || tag(t, "tower:type") == "cooling" || tag(t, "building") == "cooling_tower"; }

struct Mark { // a landmark, on the ground at its own middle
    std::string kind; // turbine lighthouse chimney watertower silo tank cooling (size2: its top, in percent of its foot) crane portcrane pylon wheel obelisk column floodlight arch
                      // spire dome minaret (these three: a tower of its own, `size` wide) canopy (size x size2) postbox phonebox
                      // truck (size2: 0 with its trailer, 1 a cooled one, 2 the trailer alone) ambulance tollbooth ship (on its blocks)
    double high = 0, size = 0, size2 = 0;
    int paint = -1;
    [[nodiscard]] bool operator<(const Mark& o) const;
    [[nodiscard]] std::string stem() const;
};
void draw(o3d::WritableMesh& m, const Mark& k, V3 at, V2d d);

struct Deck { // one step along a bridge
    V3 p;            // its middle, on the road
    V2d right;       // to the right
    double half = 5; // to its railings
    double under = 0; // the ground or the bed of the water below
    double s = 0;
};
enum class Bridge { none, suspension, stayed, arch, truss };
[[nodiscard]] Bridge bridge_of(const std::string& structure);
// into: the mesh for what stands at a place (split by the map's tiles), and that mesh's own middle
using Sink = std::function<o3d::WritableMesh&(V3& p)>;
struct BridgeLook {
    Bridge kind = Bridge::none;
    std::vector<double> towers; // where along it, if they are mapped
    double high = 0;            // over the road (0: as such a span has them)
    Paint paint = kSteel;
};
void draw_bridge(const std::vector<Deck>& way, const BridgeLook& look, const Sink& into);

[[nodiscard]] Paint paint_of(const std::string& colour, Paint none);
// <dir>\<stem>.sco with its model, nothing in it stops a bus. abs: its heights are the world's
bool write(const std::filesystem::path& dir, const std::string& stem, o3d::WritableMesh mesh, bool abs);

} // namespace omsi::routegen::decor
