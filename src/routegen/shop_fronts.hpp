#pragma once
// The shops along the streets: what trade each one is (OpenStreetMap's tags, Overture's places), in which wall of its house and how
// wide, what a shop's front is like in its country, what stands before it on the sidewalk: pure, no map needed. Then their shape,
// merged into the mesh of their cell's houses: a ground floor some centimetres before the wall, off one sheet of pictures drawn by
// the generator (shop_paint.inc.cpp) with the trades' names in the place's own words and letters, and its twin at night.
// Of a shop only its trade is used: never its name nor whose it is.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"
#include "routegen/osm_data.hpp"
#include "routegen/shop_places.hpp"

namespace omsi::routegen {

enum class Trade : signed char {
    none = -1, plain, pharmacy, bakery, cafe, restaurant, bar, grocer, supermarket, clothes, shoes, hairdresser, hardware, bank, kiosk, phones, books,
    furniture, optician, florist, garage, fast_food, butcher, ice_cream, laundry, gifts, count // (plain: offices, agencies, what nobody says)
};
constexpr int kTrades = static_cast<int>(Trade::count);
[[nodiscard]] const char* trade_name(Trade t); // for the log

[[nodiscard]] Trade trade_of(const Tags& t);  // OpenStreetMap's (none: no shop, or one without a front to the street)
[[nodiscard]] bool shop_empty(const Tags& t); // to let: its shutter is down
[[nodiscard]] bool shop_upstairs(const Tags& t); // on another floor (level=)
[[nodiscard]] Trade trade_of_place(const std::string& kind, const std::string& fine); // Overture's basic_category and what it says more exactly

struct ShopSeen {
    std::uint64_t id = 0;
    V2d p;
    Trade trade = Trade::plain;
    float sure = 1;     // 1: OpenStreetMap has it
    bool shut = false;  // its shutter is down
    double wide = 0;    // m, where it is known: a building that is a shop as a whole (0: as is usual)
};
constexpr float kPlaceSure = 0.7f;
// The mapped ones, and of Overture's those that are open, sure enough and no shop somebody mapped. By id, the mapped ones first.
[[nodiscard]] std::vector<ShopSeen> merge_shops(std::vector<ShopSeen> mapped, const std::vector<ShopSeen>& places);

// ---- how they look in a country ----
struct ShopStyle {
    enum Kind : signed char { latin, south, french, british, north, east, america, china, japan, korea, tropics, arab, india, africa } kind = latin;
    std::string cc, lang;
    float board = 0.55f;   // how high the board with its trade is, m
    float awning = 0;      // how many have one, 0..1, and so on
    float hang = 0;        // a small sign that stands out of the wall
    float upright = 0;     // a tall one over the ground floor, written from top to bottom
    float shut = 0;        // closed, the shutter down
    float tables = 0;      // of the cafés and restaurants
    float goods = 0;       // crates and stands before a grocer's, buckets before a florist's
    float open = 0;        // no glass: open to the street
    float wood = 0;        // a front of painted wood: panels, a cornice
    float guess = 0;       // of the wide ground floors of flats on a larger street that have shops, where nobody has mapped any
    [[nodiscard]] bool asian() const { return kind == china || kind == japan || kind == korea; }
};
[[nodiscard]] ShopStyle shop_style(const std::string& cc, double lat, double lon);
[[nodiscard]] std::string shop_language(const std::string& cc, double lat, double lon); // "es", "es-ES", "zh-TW"...
[[nodiscard]] std::string shop_word(Trade t, const std::string& lang); // "Farmacia" ("": nothing is written)
[[nodiscard]] Trade likely_trade(const ShopStyle& s, unsigned seed);   // of one that nobody has mapped

// ---- which wall, how wide ----
struct ShopWall { // of a house, looking onto a street
    V2d a, b;                                    // as its outline goes round, counter-clockwise: the street is to the right of a - b
    std::vector<std::pair<double, double>> shut; // metres from a where none can be: a door, a neighbour
    int next = -1;    // the wall of this list that begins where this one ends (-1: none that looks onto a street)
    bool cut = false; // the cut corner of a house where two streets meet
};
struct ShopFront {
    enum Part : signed char { whole, corner, side, entry } part = whole; // corner: a cut corner with its door; side: round the corner from the rest of it; entry: the way in to the storeys above
    int wall = 0;
    double s0 = 0, s1 = 0; // metres from the wall's a
    Trade trade = Trade::plain;
    unsigned seed = 0;
    std::uint64_t id = 0;
    bool shut = false;
    signed char round = 0; // it goes on round the corner: bit 0 at s0, bit 1 at s1
    float turn0 = 0, turn1 = 0; // how much the wall turns there, radians
};
constexpr double kShopLeast = 3.5, kShopMost = 8.0;
[[nodiscard]] double shop_width(Trade t, unsigned seed); // the usual one
// storeys: of the house; door: the way in is known (it is in the walls' shut)
[[nodiscard]] std::vector<ShopFront> place_shops(const std::vector<ShopWall>& walls, std::vector<ShopSeen> shops, int storeys, bool door);
// Shops nobody has mapped, side by side along a wall
[[nodiscard]] std::vector<ShopSeen> guess_shops(const ShopWall& w, const ShopStyle& s, unsigned seed);

// ---- its parts, m from s0 ----
struct ShopParts {
    double door0 = -1, door1 = -1; // (-1: it has none here)
    bool twin = false;             // a door of two leaves
    bool open = false;             // no glass; a garage: its gate is the door
    std::vector<std::pair<double, double>> panes;
    double pier = 0.2, sill = 0.35, lintel = 2.5, top = 3.1; // the piers' width; the glass from sill to lintel; the board from there to top
    bool wood = false;
};
// high: how much of the wall is free (up to the storey above). lintel 0: no room for a shop
[[nodiscard]] ShopParts shop_parts(const ShopFront& f, const ShopStyle& s, double high);

// ---- what stands before it ----
struct ShopThing {
    enum Kind : signed char { table, crates, board, plant, buckets } kind = table;
    double s = 0, out = 0;     // its middle: metres from s0, from the wall
    double half = 0.5, deep = 0.3; // half as long as it is, half as deep
    unsigned seed = 0;
    bool umbrella = false;
};
constexpr double kWayFree = 1.2, kKerbFree = 0.45; // m left to walk, and at the kerb
// room: from the wall to the kerb's edge. Nothing before a door.
[[nodiscard]] std::vector<ShopThing> shop_things(const ShopFront& f, const ShopParts& p, const ShopStyle& s, double room);

// ---- drawn ----
struct ShopPlace { // a front in the coordinates of the mesh
    V2d a, u;           // where the wall begins, along it
    double k = 1;       // metres of the mesh to one of the plane (s0, s1)
    double floor = 0;   // as high as the sidewalk before it
    double low = -0.3;  // from there down to the lowest ground along it
    double room = 0;    // m from the wall to the kerb (0: nothing may stand out)
    double above = 0;   // m of wall over its board
};
// How many triangles it took
int add_shop(o3d::WritableMesh& m, const ShopFront& f, const ShopParts& p, const ShopPlace& at, const ShopStyle& s);
// ground: the height of the sidewalk there
int add_shop_thing(o3d::WritableMesh& m, const ShopThing& t, const ShopFront& f, const ShopPlace& at, const ShopStyle& s, double ground);

[[nodiscard]] std::string shop_texture(const ShopStyle& s);           // f4_local_ar.dds
[[nodiscard]] std::string shop_night(const std::string& texture);     // of one of these, its picture at night ("": it is none of them)
bool write_shop_textures(const std::filesystem::path& dir, const ShopStyle& s); // unless they are there

} // namespace omsi::routegen
