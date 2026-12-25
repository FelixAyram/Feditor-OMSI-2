#pragma once
// Generated textures, street splines and houses of the route map generator (route_map_gen.hpp).
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "omsi/spline_types.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

struct Rgb {
    float r = 0, g = 0, b = 0; // 0..255
};
struct Image {
    int w = 0, h = 0;
    std::vector<std::uint8_t> bgr;
    [[nodiscard]] bool ok() const { return w > 0; }
    [[nodiscard]] Rgb at(int x, int y) const {
        x = x < 0 ? 0 : x >= w ? w - 1 : x;
        y = y < 0 ? 0 : y >= h ? h - 1 : y;
        const auto* p = &bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3];
        return {static_cast<float>(p[2]), static_cast<float>(p[1]), static_cast<float>(p[0])};
    }
};
[[nodiscard]] Image load_image(const std::filesystem::path& p);
[[nodiscard]] Image half_image(Image im, int most = 1024); // half as wide and high, until no wider than that
bool save_jpeg(const std::filesystem::path& p, const Image& im);
// Text on an image, in Segoe UI: from x (its width comes back), centred up and down on y, cut with "..." at x1.
// With no colour (null) it is only measured.
int draw_text(Image& im, const std::string& utf8, int x, int y, int x1, int px, bool bold, const Rgb* col);

struct Palette {
    Rgb asphalt{92, 92, 94};
    Rgb sidewalk{168, 164, 156};
    bool yellow_centre = false; // the double line between the two ways
};

struct SliLane {
    int typ = 0; // 0 car, 1 people
    double x = 0, w = 3;
    int dir = 0; // 0 along, 1 against, 2 both
};
// The [path]s of a class, in the .sli's order.
[[nodiscard]] std::vector<SliLane> lanes_of(const RoadClass& c, bool left_hand);
// Per path of lanes_of(): 2 a Metrobus' own lane, 1 the bus lane at the kerb of a street, 0 any other.
[[nodiscard]] std::vector<int> bus_paths(const RoadClass& c, bool left_hand);
// What Piece::kind adds to the .sli's name.
[[nodiscard]] std::string kind_suffix(int kind);
// <dir>\<stem><suffix>.sli of every kind, and their texture (texture\<stem>.bmp). False when one could not be written.
bool write_road(const std::filesystem::path& dir, const RoadClass& c, const std::set<int>& kinds, const Palette& pal, bool left_hand,
                bool paint = true); // paint: its asphalt's texture too (one for all that differ only in their sidewalks)
// <dir>\pilar.sco: a round column, its top at the object's height
// The railway's splines: f4_via.sli on its bed, f4_tranvia.sli only the rails, in a street
bool write_rails(const std::filesystem::path& dir);
bool write_pillar_sco(const std::filesystem::path& dir);
// <dir>\parada_metrobus_<dm>.sco: a Metrobus / BRT station, dm wide: its platform along y, the kerb the buses halt at on the left
bool write_station_sco(const std::filesystem::path& dir, int dm);
constexpr double kStationLen = 24, kStationTop = 0.30;
// Plain blocks of stone, wood and paint (texture f4_plaza.bmp): c the middle, d along its length, hl and hw half its length
// and width. band: 0 light stone, 1 dark stone, 2 sand, 3 red, 4 blue, 5 yellow, 6 wood, 7 white wall
void place_materials(o3d::WritableMesh& m);
void add_block(o3d::WritableMesh& m, V2d c, V2d d, double hl, double hw, double z0, double z1, int band);
// <dir>\juegos.sco (a playground, 10 x 7 m, along y), monumento.sco, mastil.sco (a flagpole), and that texture
bool write_place_scos(const std::filesystem::path& dir);
// The textures every street shares: f4_asfalto.bmp, f4_vereda.bmp, f4_cordon.bmp, f4_hormigon.bmp
bool write_road_base(const std::filesystem::path& dir, const Palette& pal);

constexpr int kFacades = 8;
constexpr int kRoofs = 16;
bool write_house_textures(const std::filesystem::path& texture_dir);
[[nodiscard]] int nearest_roof(Rgb c); // the roof swatch for a colour seen on the aerial

struct House {
    std::vector<V2d> poly; // any turn; closed by itself
    double base = 0;       // its ground floor's height (relative to the cell's)
    double height = 3;     // up to the eaves
    double deep = 1.5;     // how far its plinth goes on below that
    int floors = 1;
    int facade = 0;
    int roof = 0;
    bool gable = false;    // (4 corners only)
    int plain_mask = 0;    // bit i: wall i without windows
    unsigned seed = 0;
    std::vector<float> hidden; // per wall: nobody sees it up to this far above base (past the eaves: it is left out)
    bool roofed = true;        // false: its walls only
};
// Adds a house to a cell's mesh (z up, the cell's own coordinates). Materials: 0..kFacades-1 facades, then the roofs.
void add_house(o3d::WritableMesh& m, const House& h);
void house_materials(o3d::WritableMesh& m);
// <dir>\<stem>.sco with its model
bool write_house_sco(const std::filesystem::path& dir, const std::string& stem, o3d::WritableMesh mesh, bool abs_height = false);

} // namespace omsi::routegen
