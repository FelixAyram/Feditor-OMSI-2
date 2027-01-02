#pragma once
// Generated textures, street splines and houses of the route map generator (route_map_gen.hpp).
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <thread>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "omsi/spline_types.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

// (another program may have the file open for a moment: the game, a viewer, an antivirus)
template <class F> bool insist(F&& f) {
    for (int k = 0; k < 5; ++k) {
        if (k) std::this_thread::sleep_for(std::chrono::milliseconds(80 * k));
        if (f()) return true;
    }
    return false;
}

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
[[nodiscard]] Image load_image(const std::vector<std::uint8_t>& bytes); // a file's, as it was downloaded
[[nodiscard]] Image half_image(Image im, int most = 1024); // half as wide and high, until no wider than that
bool save_jpeg(const std::filesystem::path& p, const Image& im);
// Text on an image, in Segoe UI: from x (its width comes back), centred up and down on y, cut with "..." at x1.
// With no colour (null) it is only measured.
[[nodiscard]] bool word_ink(std::string_view word, double u, double v); // painted letters: is there ink at u, v (0..1, from the left and the top)?
bool save_dds(const std::filesystem::path& p, const Image& im); // DXT1 with its mipmaps; sides that are powers of two
int draw_text(Image& im, const std::string& utf8, int x, int y, int x1, int px, bool bold, const Rgb* col);

// The asphalts and sidewalks a map can have (RoadClass::tone, walk): 0 the plain ones, then
//   asphalt: 1 new and dark, 2 worn light, 3 patched and cracked, 4 cast in slabs, 5 old and brownish
//   sidewalk: 1 yellow "vainilla", 2 grey tiles, 3 plain cement, 4 small red paving stones, 5 big slabs
constexpr int kTones = 6, kWalks = 6;
[[nodiscard]] std::string road_tile(int tone); // the crossings' textures: f4_asfalto.bmp, f4_asfalto_1.dds...
[[nodiscard]] std::string side_tile(int walk);
[[nodiscard]] inline std::string plain_stem(RoadClass c) { return c.tone = c.walk = 0, c.stem(); }

struct StreetStyle; // (street_look.hpp)
class SplinePack;
struct Palette {
    Rgb asphalt{92, 92, 94};
    Rgb sidewalk{168, 164, 156};
    Rgb road[kTones]{{92, 92, 94}, {66, 66, 69}, {122, 121, 119}, {94, 93, 93}, {152, 149, 141}, {110, 102, 93}};
    Rgb side[kWalks]{{168, 164, 156}, {196, 182, 138}, {150, 150, 148}, {172, 171, 166}, {158, 112, 92}, {178, 172, 160}};
    float ref = 0, ref_walk = 0; // how light the photo's usual street and sidewalk are (0: not measured)
    bool yellow_centre = false; // the double line between the two ways
    std::shared_ptr<const StreetStyle> style; // the place's photographed tiles and its lines (null: all drawn, as before)
    std::shared_ptr<const SplinePack> pack; // the user's spline pack the streets' surface comes from (spline_pack.hpp; null: none)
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
[[nodiscard]] std::string kind_suffix(int form); // (Piece::form)
// <dir>\<stem><suffix>.sli of every kind, and their texture (texture\<stem>.bmp). False when one could not be written.
bool write_road(const std::filesystem::path& dir, const RoadClass& c, const std::set<int>& kinds, const Palette& pal, bool left_hand,
                bool paint = true); // paint: its asphalt's texture too (one for all that differ only in their sidewalks)
// The railway's splines: f4_via.sli on its bed, f4_via_puente.sli that on a deck, f4_tranvia.sli only the rails, in a street
bool write_rails(const std::filesystem::path& dir);
[[nodiscard]] const char* rail_deck_file(int rims); // the deck's with a parapet on its left (1), its right (2), both (3)
// <dir>\parada_metrobus_<dm>.sco: a Metrobus / BRT station, dm wide: its platform along y, the kerb the buses halt at on the left
bool write_station_sco(const std::filesystem::path& dir, int dm, int metres);
std::string station_stem(int dm, int metres); // its .sco's name
constexpr int kStationWide[] = {30, 22, 15, 12}, kStationLens[] = {40, 24}; // dm, m
constexpr double kStationTop = 0.30;
// Plain blocks of stone, wood and paint (texture f4_plaza.bmp): c the middle, d along its length, hl and hw half its length
// and width. band: 0 light stone, 1 dark stone, 2 sand, 3 red, 4 blue, 5 yellow, 6 wood, 7 white wall
void place_materials(o3d::WritableMesh& m);
void add_block(o3d::WritableMesh& m, V2d c, V2d d, double hl, double hw, double z0, double z1, int band);
// <dir>\juegos.sco (a playground, 10 x 7 m, along y), monumento.sco, mastil.sco (a flagpole), and that texture
// Britain's street things (texture f4_gb.bmp): belisha.sco, the amber globe on its black and white post at a zebra; reja_gb.sco, 6 m
// of guard rail along y; senal_ceda_gb.sco, senal_loma_gb.sco, senal_cebra_gb.sco, signs read by who drives towards +y.
bool write_british_scos(const std::filesystem::path& dir);
// A tower of open ironwork, h metres high: with its platforms near the top (sight), or a plain mast.
bool write_tower_sco(const std::filesystem::path& dir, const std::string& stem, double h, bool sight);
// Bulbs in colours on wires between two posts, `half` metres to either side of the middle of a street that runs along y.
bool write_lights_sco(const std::filesystem::path& dir, const std::string& stem, double half, int motif);
// A hump with sloped sides, hx by hy to either side, 0 where the paint lies: ways: 1 a white triangle for who drives towards +y, 2 for
// who comes against it. red: red asphalt in a white frame. tri: the triangles' places across.
void draw_hump(o3d::WritableMesh& m, double cx, double hx, double hy, double side, double ramp, int ways, int tone, const std::vector<double>& tri);
// A dropped kerb for a street's own sidewalk: its origin on the kerb line, x to the road. tone: 0 yellow, 1 buff, 2 red. level: no
// slope to the road, only the blister paving.
// Numbers and capitals as the lines of a brush, a box of `wide` by `tall` round the middle: each a band `thick` wide.
using Stroke = std::array<V2d, 4>;
std::vector<Stroke> letter_strokes(const std::string& text, double wide, double tall, double thick);
// a speed limit on its post, read by who drives towards +y: a red ring, or (plate) a white plate as in North America
bool write_limit_sco(const std::filesystem::path& dir, const std::string& stem, int limit, bool plate);
bool write_blisters(const std::filesystem::path& texture_dir, int tone); // f4_tactil_<tone>.bmp, 0.4 m of it
bool write_drop_sco(const std::filesystem::path& dir, const std::string& stem, int tone, bool level);
bool write_concrete(const std::filesystem::path& texture_dir); // f4_hormigon.bmp
bool write_ground_sco(const std::filesystem::path& dir, const std::string& stem, o3d::WritableMesh mesh); // wheels stand on it
bool write_place_scos(const std::filesystem::path& dir);
// The textures every street shares: f4_asfalto.bmp, f4_vereda.bmp, f4_cordon.bmp, f4_hormigon.bmp
bool write_road_base(const std::filesystem::path& dir, const Palette& pal);

constexpr int kFacades = 8;
constexpr int kRoofs = 16;
bool write_house_textures(const std::filesystem::path& texture_dir);
[[nodiscard]] int nearest_roof(Rgb c); // the roof swatch for a colour seen on the aerial

enum class Built : signed char; // (fronts.hpp)
enum class Wall : unsigned char;
// Its roof as the map says it is (roof:shape, roof:height or roof:levels, roof:direction, roof:orientation; rooftop.hpp reads them)
struct RoofTold {
    enum Shape : signed char { unknown, flat, gable, half_hip, hip, pyramid, skillion, mansard, dome } shape = unknown;
    float height = 0;        // m from the eaves to its top (0: nobody says)
    float direction = -1;    // where it falls to, degrees from the north clockwise (-1: nobody says)
    signed char across = -1; // its ridge: 0 along the longer side, 1 across it (-1: nobody says)
    [[nodiscard]] bool pitched() const { return shape >= gable && shape <= mansard; }
};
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
    bool street = true;        // false: up in the air, no doors in its lowest storey
    // with photographed fronts (fronts.hpp), kind -1: with the drawn ones
    Built kind = static_cast<Built>(-1);
    std::vector<Wall> sides;   // per wall, what it looks onto
    unsigned look = 0;         // which fronts it has follows from it
    bool words = true;         // may have signs (in Spanish) on it
    Rgb tint{-1, -1, -1};      // its walls' colour, where it is known
    int city = -1;             // whose look it has (all_looks())
    // drawn as a high building (tall_fronts.hpp's Tall; -1: not), so many storeys over its ground floor with shops, its walls' colour
    signed char tall = -1, tall_base = 0;
    unsigned tall_tint = 0; // 0xrrggbb
    // a piece of a building (massing.hpp decides, volumes.hpp draws)
    signed char piece = 0, top = 0; // Piece_, Top
    signed char wall = -1;          // a church's: ChurchWall
    signed char covering = 0;       // what its roof is covered with: 1 tiles, 2 slate, 3 metal (0: not said)
    bool soffit = false;            // up in the air: seen from below too
    bool slim = false;              // a street runs along it: nothing stands out of its walls
    float rise = 0, way = -1;       // its roof over the eaves; where that falls to, or its ridge runs (degrees from north, -1: along it)
    Rgb paint{-1, -1, -1}, cover{-1, -1, -1}; // of smooth walls, of the roof
    float alike = 0;           // one of a series of the same house (look_rules.hpp): its first wall is its front, about so wide (0: none)
    unsigned own = 0;          // of a series: the seed that is this house's alone (its garden, its fence)
    bool uniform = false;      // one photograph for all of its fronts, side by side with itself: a series, a terrace, a block of flats
    RoofTold told;             // its roof, where the map says
    char use = 0;              // what it is for (rooftop.hpp, use_of): 'a' flats, 'h' a hotel, 'o' offices, 's' shops, halls, 'x' a church and the like, 0 not known
};
// Adds a house to a cell's mesh (z up, the cell's own coordinates). Materials: 0..kFacades-1 facades, then the roofs.
void add_house(o3d::WritableMesh& m, const House& h);
void house_materials(o3d::WritableMesh& m);
// <dir>\<stem>.sco with its model
bool write_house_sco(const std::filesystem::path& dir, const std::string& stem, o3d::WritableMesh mesh, bool abs_height = false,
                     bool emit_opaque_materials = false);

} // namespace omsi::routegen
