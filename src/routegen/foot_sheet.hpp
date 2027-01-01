#pragma once
// What is drawn for those who go on foot, and where a railway is crossed: one sheet of pictures (pavings, steps, tiles, signs,
// plain paints), one of see-through railings, and the pen that draws with them. crossing_gear.hpp and footways.hpp use it.
#include <filesystem>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::foot {

enum class Floor : signed char { none = -1, tiles, vanilla, slabs, setts, asphalt, clay, gravel, concrete, bricks, boards, count };
enum class Ink : unsigned char { galva, dark, white, yellow, red, green, black, lamp, glass, stone, grey, blue, earth, leaf, rust, night, count };
enum class Stripe : unsigned char { red_white, yellow_black, red_yellow };
enum class Face : unsigned char { down, ahead, plate, lamps, up, volts, none, night, count }; // the signs' pictures

// How a country's signs at a railway look (their pictures are drawn once for a map)
struct SheetLook {
    char ahead = 't';     // the sign before a crossing: 't' a triangle with a red rim, 'd' a yellow diamond, 'r' North America's round one
    bool yellow = false;  // the triangle is yellow inside (Poland, the north, Greece)
    std::string tracks;   // written under the number of tracks: "VIAS" ("" there is no such plate)
    int many = 2;         // that number
};

struct P3 {
    double x = 0, y = 0, z = 0;
};
struct Uv {
    double u = 0, v = 0;
};
class Pen { // of a cell's mesh: its middle on the plane, how many metres of the file make one of the plane, its height
public:
    o3d::WritableMesh m;
    V2d c;
    double k = 1, z0 = 0;

    void face(P3 a, P3 b, P3 q, P3 d, Uv ta, Uv tb, Uv tq, Uv td, bool cut = false); // seen from where it turns against the clock
    void plain(P3 a, P3 b, P3 q, P3 d, Ink ink);
    void bar(P3 a, P3 b, double wide, Ink ink);                // a square rod
    void striped(P3 a, P3 b, double wide, double deep, Stripe s, double every = 0.5); // a boom: upright `wide`, across `deep`
    void block(V2d at, V2d d, double hl, double hw, double z0_, double z1, Ink side, Ink top);
    void pipe(V2d at, double r0, double r1, double za, double zb, int sides, Ink ink, bool lid = true);
    // a sign, its middle at p, looked at against `out`: corners 3 (point up), 4 (a square), 5 (a square on its point), 12 (round)
    void sign(P3 p, V2d out, double wide, double tall, Face f, int corners);
    // see-through ironwork from a to b, `high` over them. mesh: wire netting, else upright bars; on both sides
    void rail(P3 a, P3 b, double high, bool mesh, double from);
    [[nodiscard]] std::size_t triangles() const { return m.triangles.size(); }
};

// Where a paving is on the sheet: v 0..1 across a path (its borders are the first and the last tenth), u by the metres along it
[[nodiscard]] Uv on_floor(Floor f, double along, double across);
[[nodiscard]] double floor_long(); // metres until it repeats
[[nodiscard]] Uv on_rubber(double along, double across);  // of a crossing's panels, a metre across
enum class StepPart : unsigned char { riser, tread };
[[nodiscard]] Uv on_step(StepPart p, double along, double up); // up 0..1
[[nodiscard]] Uv on_tiles(double along, double up);  // a wall's tiles: 0 its top .. 1 its foot
[[nodiscard]] Uv on_shade(double along, double deep); // the same from the light (0) into the dark (1)
[[nodiscard]] Uv on_sheet(double along, double across); // corrugated iron

[[nodiscard]] Image draw_sheet(const SheetLook& l); // 1024 x 2048
constexpr const char* kSheet = "f4_pasos.dds";
constexpr const char* kIron = "f4_pasos_reja.dds";
// <dir>\<stem>.sco with its model, seen from no farther than some `metres`; nothing in it stops a bus. Its heights are the world's.
// hole: that outline (metres from the object's middle, z the ground's) is cut out of the terrain.
bool write(const std::filesystem::path& dir, const std::string& stem, const o3d::WritableMesh& mesh, double metres, const SheetLook& l, const std::vector<P3>* hole = nullptr);

} // namespace omsi::routegen::foot
