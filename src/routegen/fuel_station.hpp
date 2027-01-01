#pragma once
// Filling stations: a roof over its islands of pumps, lit from below at night, the sign with the prices by the street, a shop where
// nobody has drawn one, a concrete floor with its ways in. What goes where is decided here off plain numbers (no map is needed to try it
// out); Gen (route_map_gen_fuel.inc.cpp) finds the places and puts them on the map. No brand's colours, name nor mark on any of them.
// Everything is in metres in a frame of its own: x to the right as one looks at it from the street, y away from the street, z up.
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::fuel {

constexpr int kColours = 6;      // the liveries on the sheet
constexpr double kIslandHalf = 0.55, kFascia = 0.9;
constexpr double kSignWide = 2.0; // along y: it is read from along the street

// ---- where there is room ----
struct Grid { // the ground before a street in squares: square (i, j) has its middle at x0 + i step, y0 + j step
    double x0 = 0, y0 = 0, step = 1.5;
    int nx = 0, ny = 0;
    std::vector<char> open; // row by row
    std::vector<int> sum;   // (seal)
    void seal();            // once `open` is filled
    [[nodiscard]] bool all_open(double xa, double xb, double ya, double yb) const;
};
enum class Shop : signed char { none, behind, beside };
struct Form { // a station's size: so many islands, square to the street (deep: two pumps on each) or in a row along it
    int islands = 1;
    bool deep = false;
    Shop shop = Shop::none;
    double wide = 0, back = 0; // the rectangle it takes
};
[[nodiscard]] std::vector<Form> forms();
struct Ask {
    V2d want;          // where the map has it
    int most = 4;      // islands
    bool shop = false; // nobody has drawn a building for it
    double reach = 26; // its roof no farther than that from `want`
};
struct Found {
    Form form;
    double x = 0, y = 0, worth = 0; // the middle of its front
};
[[nodiscard]] std::vector<Found> search(const Grid& g, const Ask& a); // the best place for each form, the best form first
[[nodiscard]] std::optional<V2d> sign_room(const Grid& g, V2d want, double reach); // for the sign alone

// ---- what stands there ----
struct Island {
    V2d c, d; // d: along it
    int pumps = 1;
    [[nodiscard]] double half() const { return pumps > 1 ? 2.8 : 1.5; }
};
struct Layout {
    bool roof = false;
    V2d c, d{1, 0};         // the roof's middle, along its length
    double l = 0, w = 0, high = 5.0; // (high: to its underside)
    std::vector<Island> islands;
    bool shop = false;
    V2d shop_c;             // its front looks to the street
    double shop_l = 0, shop_w = 0;
    bool sign = false;
    V2d sign_c;
};
[[nodiscard]] Layout arrange(const Found& f);
[[nodiscard]] Layout under_roof(V2d c, V2d d, double l, double w, double high); // the islands under a roof that is mapped
[[nodiscard]] bool in_box(V2d p, V2d c, V2d d, double l, double w, double more = 0);
[[nodiscard]] double off_band(V2d v, V2d d, double half); // v from one of a street's points, which are up to 8 m apart along d: how far off its paving
[[nodiscard]] bool any_by(const std::vector<V2d>& them, V2d p, double within);
[[nodiscard]] bool taken(const Layout& l, V2d p, double more); // under its roof or in its shop?

// ---- its floor ----
struct Floor { // a plane: nothing on it is crooked
    double z = 0, gx = 0, gy = 0;
    [[nodiscard]] double at(V2d p) const { return z + gx * p.x + gy * p.y; }
    [[nodiscard]] double slope() const { return len({gx, gy}); }
};
// The plane nearest to these places, lifted until all of them are below it. rough: how far they are off it, the highest to the lowest
[[nodiscard]] Floor fit_floor(const std::vector<std::pair<V2d, double>>& ground, double& rough);
struct Strip { // the floor at one x: from its front to its back in four places, the apron that meets the sidewalk between the first three
    double x = 0;
    bool ok = false, street = false; // street: its front is at a sidewalk, which is so high: front_z
    double front = 0, back = 0, front_z = 0;
    double y[4]{}, z[4]{}; // (settle)
};
void settle(std::vector<Strip>& v, const Floor& f, const std::function<double(V2d)>& ground);
[[nodiscard]] bool on_plane(const std::vector<Strip>& v, V2d p); // is the floor there, and past its apron?
[[nodiscard]] std::optional<double> street_front(const std::vector<Strip>& v, double x); // the y its floor begins at there, by a sidewalk
[[nodiscard]] std::optional<V2d> place_sign(const std::vector<Strip>& v, const Layout& l, bool right_first);
struct Gate { // a way in over the sidewalk: its left and right corners at the floor, at the kerb, on the asphalt
    V2d in[2], kerb[2], lip[2];
    double zi[2]{}, zk[2]{}, zl[2]{};
};
constexpr double kGateHalf = 2.75;
[[nodiscard]] std::vector<double> gate_places(const std::vector<Strip>& v, const Layout& l); // where they would best be

struct Station {
    Layout l;
    Floor floor;
    std::vector<Strip> pad;
    std::vector<Gate> gates;
    unsigned seed = 0;
    V2d mid;       // the model's own middle
    double z0 = 0; // and height
};
struct Model {
    o3d::WritableMesh m[2]; // near; from afar
};
void draw(Model& m, const Station& s);

// ---- as the country has it ----
struct Price {
    std::string what, much;
};
struct Words {
    std::string fuel, shop;
};
[[nodiscard]] Words words_of(const std::string& cc);
[[nodiscard]] std::vector<Price> prices_of(const std::string& cc, unsigned seed); // at most four
bool write_pictures(const std::filesystem::path& texture_dir, const std::string& cc); // the map's, once: f4_nafta.dds
// <dir>\<stem>.sco: nothing to run into, its heights over its own
bool write(const std::filesystem::path& dir, const std::string& stem, Model&& m);

} // namespace omsi::routegen::fuel
