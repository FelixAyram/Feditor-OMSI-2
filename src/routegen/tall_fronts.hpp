#pragma once
// Fronts for what no photograph shows: office towers, flats higher than any that was photographed, the shops at a tower's
// foot, buildings put together of parts. Drawn by the generator (tall_paint.inc.cpp) as pictures of 4 modules by 4 storeys
// that repeat both ways, so a wall is one rectangle however high it is; each with the same front at night. The wall's
// colour is baked into copies: three or four to a place, few to a cell and to a map.
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen {

// House::tall. glass: a curtain wall. ribbon: windows from corner to corner. base: broad panes between piers, shops upstairs.
// balcony: flats with railings. asia: glazed-in balconies, small windows, coolers. panel: a block of cast panels. hotel:
// a balcony along each storey. stone, brick: a grid of windows.
enum class Tall : signed char { none = -1, glass, ribbon, base, balcony, asia, panel, hotel, stone, brick };
constexpr int kTalls = 9;
constexpr double kTallBay = 3.4; // metres a module

struct TallAsk {
    std::string use;      // what building it is: "office", "hotel", "apartments"... ("": nobody said)
    std::string material; // building:material or facade_material ("": nobody said)
    std::string look;     // CityLook::id of the place
    int floors = 1;
    double area = 0; // m2
    unsigned seed = 0;
    Rgb colour{-1, -1, -1}; // its walls', where the map has it
    int photographed = 0;   // storeys of the highest flats there are photographs of for the place (0: none at all)
    bool part = false;      // a part of a building cut up, or one a line goes through: always drawn
};
struct TallFront {
    Tall kind = Tall::none;
    int base = 0;      // so many of its lowest storeys have broad panes between piers
    unsigned tint = 0; // 0xrrggbb
};
// Which front it has, the same every time; none: a photographed one or one of art.cpp's does better.
[[nodiscard]] TallFront tall_front(const TallAsk& a);
// The same put into the house (Built::drawn, so that nothing looks for photographs). False: none.
bool dress_tall(House& h, const TallAsk& a);
// Storeys of the highest flats there are photographs of for a look; of one that has only another's, no more than usual there
[[nodiscard]] int photographed_storeys(int look); // (fronts.cpp)

[[nodiscard]] unsigned tame_tint(Rgb c);                                            // a colour from the map as a wall may have it: neither garish nor black
[[nodiscard]] std::vector<unsigned> tall_tints(Tall kind, const std::string& look); // the usual ones of a place

// Too many pictures cost more than they show: at most so many of them in a cell and on a map. Towers alike and close to
// each other are copies of one. The order they are given in does not matter.
struct TallUse {
    unsigned seed = 0;
    V2d c; // its middle
    double area = 0;
    int floors = 1, cell = 0; // cell: which mesh it is in
    TallFront f;
};
constexpr int kTallCell = 6, kTallMap = 20;
void settle_tall(std::vector<TallUse>& v, int per_cell = kTallCell, int per_map = kTallMap);

[[nodiscard]] std::string tall_texture(Tall kind, unsigned tint);
[[nodiscard]] std::string blind_texture(Tall kind, unsigned tint); // the bare wall that goes with it
[[nodiscard]] std::string tall_night(const std::string& texture);  // of one of these, its picture at night ("": it has none, or is none of these)
constexpr const char* kGroundTexture = "f4_torre_planta.dds";
// Those pictures, their bare walls, the ground floors and all their nights in <dir>, unless they are there. from: a folder
// that may have them already. False: some could not be made.
bool write_tall_textures(const std::filesystem::path& dir, const std::set<std::pair<Tall, unsigned>>& of, const std::filesystem::path& from = {},
                         const std::function<bool()>& stop = {});
// How many of a front's windows there are, and how many of them are lit at night
[[nodiscard]] std::pair<int, int> tall_windows(Tall kind);

// Its walls. p: its outline, counter-clockwise; hidden: House::hidden or empty; blind: bit i, wall i has no windows
void add_tall_walls(o3d::WritableMesh& m, const House& h, const std::vector<V2d>& p, const std::vector<float>& hidden, int blind);

} // namespace omsi::routegen
