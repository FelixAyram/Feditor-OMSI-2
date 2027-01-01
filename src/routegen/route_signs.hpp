#pragma once
// The signs who drives sees at the sides of a street, and the corners where its name stands: which there are and where, off the streets'
// network alone (no map is needed to try it out). Gen::add_signs (route_map_gen_signs.inc.cpp) puts them on the map.
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/graph.hpp"
#include "routegen/name_plates.hpp"
#include "routegen/street_rules.hpp"

namespace omsi::routegen {

struct OnStreet { // a place q metres along a street, as it is laid
    V2d p, d;
    double z = 0;
    int kind = 0;
};
[[nodiscard]] OnStreet on_street(const Edge& e, double q);

// The mapped lamps by the street each one lights: `mine` at the nearest one's.
[[nodiscard]] std::vector<std::vector<LampSpot>> lamps_by_street(const Network& n, const std::vector<V2d>& lamps);

enum class Board : unsigned char { stop, give_way, ring, no_entry, way, walk, keep, bend, count }; // (bend: the chevrons on a roundabout's island)

// What a country's signs are like.
struct SignForms {
    std::string cc, word;        // whose; the word on its stops (stop_word)
    bool stops = false;          // a lesser street stops before a bigger one (else it gives way)
    int top = 1;                 // and has a sign for it only where that one is at least of this kind (RoadClass::rank)
    bool across = false;         // one way: an arrow along the street, under the streets' names (else a sign where it begins)
    std::string way_word;        // written on that arrow
    bool way_white = false;      // black on white
    int face[static_cast<int>(Board::count)]{}; // the picture of each (signs.hpp)
    std::string give_words;      // on the give way, "/" between its lines
    char bend = 'K';             // the chevrons' colours (board_chevrons)
    bool bollard = false;        // keep left: on a white bollard, as in Britain
};
[[nodiscard]] SignForms sign_forms(const std::string& cc);
// The country where none is known, near enough: "" a European one.
[[nodiscard]] std::string likely_country(const std::string& cc, double lat, double lon);

struct SignNote { // somebody mapped it
    V2d p;
    int what = 0;     // 0 a stop, 1 a give way
    bool all = false; // every street that comes there has one
};
struct SignAt {
    Board what = Board::stop, under = Board::count; // under: a second one on the same post
    int cluster = -1;                               // the crossing it belongs to (-1: none)
    int edge = -1;                                  // the street it stands at, `s` metres along it; back: it is read by who drives against it
    double s = 0;
    bool back = false;
    int side = 1;        // the side of the street it stands on: -1 its left, 1 its right
    bool verge = false;  // no sidewalk there: beside the asphalt, on the ground
    V2d p;               // its foot
    double heading = 0;  // read by who drives that way
    bool route = false;  // on the bus' own way
};
constexpr double kSignOff = 0.55, kSignVerge = 0.95; // its foot, that far past the asphalt
// How far a sign's post moves along its street to find a free place (away from the crossing it is for).
[[nodiscard]] SignAt moved(const Network& n, SignAt s, double by);

// All of them, the crossings by the ids of their nodes; `walks`: where people cross in the middle of a block (painted, without lights).
// british: a lesser street's give way has been put already.
[[nodiscard]] std::vector<SignAt> plan_signs(const Network& n, const SignForms& f, const std::vector<SignNote>& notes, const std::vector<V2d>& walks, bool left_hand, bool british);

// Keep right (left) before the raised islands between the two ways of a street, at a crossing: the islands' outlines on the plane.
[[nodiscard]] std::vector<SignAt> island_signs(const Network& n, int cluster, const std::vector<std::vector<V2d>>& raised, bool left_hand);

// The most important ones first, no more than `most`; in the order they came.
[[nodiscard]] std::vector<SignAt> at_most(std::vector<SignAt> v, std::size_t most);

// ---- the corners with the streets' names ----
struct CornerSide {       // one of the two streets that meet there, from the crossing out
    int edge = -1;
    bool b = false;       // it leaves the crossing at its end b
    int side = 1;         // which side of the edge the corner is on: -1 its left, 1 its right
    V2d m, out, in;       // the middle of its mouth; the way out of the crossing; from the street towards the corner's block
    double z = 0;
    int flow = 0;         // how it is driven: 1 out of the crossing, -1 into it, 0 both ways
    bool named = false;
};
struct NameCorner {
    int cluster = -1;
    CornerSide a, b;
};
[[nodiscard]] std::vector<NameCorner> plan_corners(const Network& n);
struct Foot {
    V2d p;
    double z = 0;
};
[[nodiscard]] std::vector<Foot> corner_feet(const Network& n, const NameCorner& c, double off); // the places for its post, the best first

// A house's wall for the plate of one of the corner's streets. from, to: as the outline goes round, anticlockwise.
struct FrontWall {
    V2d from, to;
    double foot = 0, high = 0; // where its ground floor begins, how high it goes from there
};
struct WallSpot {
    V2d p, d; // the plate's middle on the wall; the way it is read (d: to the reader's right)
    double z = 0;
    bool ok = false;
};
[[nodiscard]] WallSpot wall_spot(const Network& n, const CornerSide& c, const std::vector<FrontWall>& walls, double wide);

// ---- the plates of one corner ----
struct PlateAt {
    V2d c, d;                    // the plate's middle; `front` is read along d
    double z = 0;
    int front = -1, behind = -1; // of the sheet (-1: its bare back)
    V2d foot;                    // where it belongs: its post's
    std::vector<V2d> legs;       // the posts this one brings with it, from z0 up to top
    double z0 = 0, top = 0;
};
struct PlateGround { // what is there
    std::function<bool(V2d)> mine;                         // is a place this tile's?
    std::function<bool(V2d, double)> room;                 // is it free, so far round it?
    std::function<std::vector<FrontWall>(V2d)> walls;      // the houses' round a place
};
[[nodiscard]] std::vector<PlateAt> corner_plates(const Network& n, const NameCorner& c, PlateSheet& sheet, const SignForms& f, const PlateGround& g);
// The mesh of some of them, about o and z0; k: how much longer the map's metres are (Frame::scale). The sheet has been drawn.
[[nodiscard]] o3d::WritableMesh plates_mesh(const PlateSheet& sheet, const std::vector<const PlateAt*>& v, V2d o, double z0, double k);

// ---- their models ----
[[nodiscard]] o3d::WritableMesh sign_mesh(Board what, Board under, const SignForms& f); // (its picture: f4_senales.dds)
[[nodiscard]] std::string sign_stem(Board what, Board under);
// <dir>\<sign_stem>.sco, all of a country's off one picture (f4_senales.dds): one material, nothing to run into.
bool write_sign_sco(const std::filesystem::path& dir, Board what, Board under, const SignForms& f, bool left_hand);

} // namespace omsi::routegen
