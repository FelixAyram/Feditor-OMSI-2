#pragma once
// What stands on the sidewalks and at the corners besides lamps, trees and signs: post boxes, newsstands, cabinets, hydrants, bollards,
// racks, vending machines, railings, the squares the trees grow in, the covers in the ground. Which a country has, how often and where:
// decided here off the streets alone (no map is needed to try it out). corner_shapes.cpp draws them; Gen::add_corner_things
// (route_map_gen_corners.inc.cpp) puts them on the map, all of a part of a tile in one mesh with one picture.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::corners {

enum class Thing : unsigned char {
    post_box, phone, bike_rack, charger, hydrant, cabinet, meter_box, bollard, ad_column, poster, billboard, vending, water, clock, taxi, kiosk, meter, planter,
    picnic, cover, news_box, scooters, bikes, stall, parcel, docks, // (the ones OpenStreetMap can have come this far)
    lamp_box, rail, pit, pole, drain, lid, patch, count
};
constexpr int kThings = static_cast<int>(Thing::count);

struct Form {
    signed char shape = 0; // which of its models (corner_shapes.cpp)
    Rgb paint{150, 152, 154};
};
enum class Row : signed char { kerb, wall, any, road }; // (any: in the middle of the sidewalk, flat; road: on the asphalt)
struct Rule {
    Thing what = Thing::count;
    float every[4]{};      // metres of sidewalk to one of them where there is nobody, among houses, in a town, among shops (0: none)
    Row row = Row::kerb;
    bool corner = false;   // near a crossing, not anywhere along the street
    signed char lo = 0, hi = 2; // RoadClass::rank of its streets
};
struct Words { // on them, in the country's language
    std::string letters, papers, phone, water, theatre, concert, museum, circus;
};
struct Kit { // what a country's corners have
    std::string cc;
    Form form[kThings];
    std::vector<Rule> rules;
    Words words;
    float lamp_box = 0;           // the share of its lamps with a box on them
    signed char wires = 0;        // poles with wires: 0 none, 1 among houses, 2 in towns too
    signed char rails = 0;        // a railing between the carriageway and the sidewalk: 0 none, 1 at some crossings with lights, 2 all along the avenues
    [[nodiscard]] const Form& of(Thing t) const { return form[static_cast<int>(t)]; }
};
[[nodiscard]] Kit kit_of(const std::string& cc); // ("": a European one)

struct Extent {
    double half = 0.3, deep = 0.3; // half its length along the street, half its depth
    bool tall = false;             // it would hide a light or be hit by a mirror: 0.6 m off the kerb, far from the crossings with lights
    bool solid = false;            // a bus runs into it
};
struct ThingAt {
    Thing what = Thing::count;
    signed char shape = 0;
    int edge = -1;       // the street it stands at, s metres along it (-1: none, it stands at p)
    double s = 0;
    int side = 1;        // -1 its left, 1 its right
    Row row = Row::kerb;
    int n = 1;           // how many side by side
    double turn = 0;     // of a row of bikes: how each stands to the kerb, degrees; a poster: 90 looks along the street
    double x = 0;        // (Row::road) how far to the right of the street's middle; (Row::any) how far from the kerb, 0..1 of the room there is
    unsigned seed = 0;
    std::int64_t id = 0; // OpenStreetMap's (0: by rule)
    V2d p, face;         // its middle, the way its front looks
    double z = 0, rise = 0; // the street's height there, how it climbs towards right_of(face)
};
[[nodiscard]] Extent extent_of(const ThingAt& t);
// Would it leave less than 1.2 m to who walks between it and something round (r) beside it, at v from its middle? d: along the street
[[nodiscard]] bool narrows(const ThingAt& t, V2d d, V2d v, double r);
// Would it hide a light from who comes to it? v: from the light to it; looks: the way the light does
[[nodiscard]] bool hides_light(const ThingAt& t, V2d looks, V2d v);

// How much goes on beside a street s metres along it, on that side: 0 nobody lives there, 1 houses, 2 a town, 3 shops
using Life = std::function<int(double s, int side)>;
// What stands along a street by rule, in the order of the rules. lights_a, lights_b: the crossings at its ends have them. left: driven on the left.
[[nodiscard]] std::vector<ThingAt> along(const Edge& e, const Kit& k, const Life& life, bool lights_a, bool lights_b, bool left);
// Puts it `by` metres farther along on its sidewalk. False: there is no room for it there (1.2 m stay free for who walks).
[[nodiscard]] bool seat(const Edge& e, ThingAt& t, double by);
// The mapped ones are all there are when there are at least a third as many as the rules would put.
[[nodiscard]] constexpr bool enough_mapped(std::size_t mapped, double by_rule) { return mapped > 0 && static_cast<double>(mapped) * 3 >= by_rule; }
[[nodiscard]] double usual_count(const Rule& r, const std::vector<std::pair<int, double>>& metres); // metres of sidewalk by Life (one entry per stretch)

// What a node of OpenStreetMap is of these (count: none)
struct Told {
    Thing what = Thing::count;
    signed char shape = -1; // -1: the country's
    int n = 1;
    double looks = -1;      // degrees from the north (-1: nobody says)
};
[[nodiscard]] Told told_by(const Tags& t, const Kit& k);
[[nodiscard]] std::string question(const std::string& box); // for Overpass; box: "(s,w,n,e)"

// Where a railing runs along one side of a street: from, to. keep: stretches that stay open.
[[nodiscard]] std::vector<std::pair<double, double>> rail_runs(double length, double end_a, double end_b, std::vector<std::pair<double, double>> keep);

// ---- poles and their wires ----
struct PoleAt {
    V2d p, d;            // d: along the wires
    double z = 0;        // the sidewalk's height
    int edge = -1, side = 1;
    double s = 0;
    unsigned seed = 0;
};
struct Lines {
    std::vector<PoleAt> poles;
    std::vector<std::pair<int, int>> spans;
};
// wanted: does this street have them, and on which side (0: no)? free: may one stand there?
[[nodiscard]] Lines plan_lines(const Network& n, const std::function<int(int edge)>& wanted, const std::function<bool(V2d)>& free);

// ---- their models (corner_shapes.cpp): z up, metres, one material with the kit's picture ----
void begin(o3d::WritableMesh& m, const Kit& k);
void draw(o3d::WritableMesh& m, const Kit& k, const ThingAt& t, V2d at, double z); // at, z: where its foot is in the mesh
void draw_rail(o3d::WritableMesh& m, const Kit& k, const std::vector<std::pair<V2d, double>>& posts); // from post to post
void draw_pit(o3d::WritableMesh& m, const Kit& k, V2d at, double z, V2d d, double half, unsigned seed);    // round a tree's foot
void draw_pole(o3d::WritableMesh& m, const Kit& k, V2d at, double z, V2d d, unsigned seed);
void draw_wires(o3d::WritableMesh& m, const Kit& k, V2d a, double za, V2d da, V2d b, double zb, V2d db);
void draw_walls(o3d::WritableMesh& m, const ThingAt& t, V2d at, double z); // what a bus runs into: its four sides
[[nodiscard]] std::string picture_of(const Kit& k, bool night = false);         // f4_cosas_ar.dds
bool write_pictures(const std::filesystem::path& texture_dir, const Kit& k);    // unless they are there
// <dir>\<stem>.sco, its heights the world's, gone from `metres` on. walls: what a bus runs into (empty: nothing)
bool write(const std::filesystem::path& dir, const std::string& stem, const Kit& k, o3d::WritableMesh mesh, o3d::WritableMesh walls, double metres);

} // namespace omsi::routegen::corners
