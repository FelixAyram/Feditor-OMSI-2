#pragma once
// The street lamps of a place: which kind stands in which street of which country (lamp_look), where they stand (plan_lamps) and
// their models (lamp_models.cpp). No map is needed to try any of it out; Gen::add_lamps puts them there (route_map_gen_lamps.inc.cpp).
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/graph.hpp"
#include "routegen/street_rules.hpp"

namespace omsi::routegen {

enum class LampForm : unsigned char {
    concrete, // a concrete column, a short tube clamped to it: Latin America, India, Africa, Russia
    timber,   // a wooden post with the same tube: the quarters outside the centre there
    bent,     // a steel tube that bends over the road: Argentina's avenues, Spain, Italy, Turkey
    straight, // a tapered steel column with a flat fitting: Germany and round it
    collar,   // Britain: a grey column, thick below, a short arm
    cobra,    // North America, Australia: the wires' wooden pole, a rising arm of tube, a "cobra head"
    mast,     // a tall tapered steel column with a long arm
    grid,     // Japan, Korea, the south-east of Asia: a small light on the wires' concrete pole
    ornate,   // the avenues of China and the Gulf
    classic,  // the old lantern on cast iron: Europe's old quarters and squares
    globe,    // a white ball on a post: squares
    acorn,    // North America's parks
    disc,     // a flat hat on a post: the parks of the north of Europe
    count
};
[[nodiscard]] constexpr bool post_top(LampForm f) { return f >= LampForm::classic; } // (its light over the post: nothing over the road)
enum class LampLight : unsigned char { none, white, warm, sodium }; // (none: not known)

struct LampLook {
    LampForm form = LampForm::straight;
    int high_dm = 80; // its light over its foot
    int arm_dm = 0;   // from the post to the light, towards the road
    bool twin = false; // an arm to each side: between the two halves of an avenue
    LampLight light = LampLight::white;
    bool operator==(const LampLook&) const = default;
    [[nodiscard]] std::string stem() const; // of its .sco: "farol_hormigon_75_15_s"
};

struct LampTold { // what the map says of a lamp (0, none: nothing)
    int high_dm = 0;
    LampLight light = LampLight::none;
    char mast = 0; // 'b' bent, 's' straight, 'p' on a pole of the electric grid
    bool old = false; // gaslight
};
[[nodiscard]] LampTold lamp_told(const Tags& t); // lamp_mount, lamp_type, support, height, light:colour, light:method

struct LampStreet {
    std::string cc;     // "AR"; "": in Europe
    int rank = 0;       // RoadClass::rank
    double road = 7;    // its carriageway, m
    bool old = false;   // of an old quarter: setts, people on foot
    bool rural = false;
    unsigned seed = 0;  // the same all along the street
    bool foot = false;  // people on foot alone (and a bus)
};
[[nodiscard]] LampStreet lamp_street(const Edge& e, const std::string& cc);
[[nodiscard]] LampLook lamp_look(const LampStreet& s, const LampTold& told = {});
// The same street's between its two halves; half: from the asphalt to the middle, m
[[nodiscard]] LampLook median_look(const LampStreet& s, double half, const LampTold& told = {});
[[nodiscard]] bool usual_median(const std::string& cc); // are they lit from the middle there?
[[nodiscard]] LampLook square_lamp(const std::string& cc, bool plaza); // of a square, or of a park

// How a street's row of them goes: `step` m apart; on both sides in turn, or all on one
struct LampRow {
    double step = 30;
    bool one_side = false;
};
[[nodiscard]] LampRow lamp_row(const LampStreet& s, const LampLook& l);

struct LampKeep { // no lamp of a row nearer to p than r; across: than r along the street it is on (people cross there)
    V2d p;
    double r = 0;
    bool across = false;
};
constexpr double kSignalKeep = 7; // m from a mouth with traffic lights to the first lamp of its row: neither before them nor beside
constexpr double kMedianLeast = 0.6, kMedianMost = 3.5; // m from the asphalt to the middle, where one lamp there lights both halves

// Every 2 m of each street, how far it is from its asphalt to the middle of the ground between it and the other half of its avenue
// (less than 0: the same, and the lamps there are the other half's). Empty: it is no half of one.
[[nodiscard]] std::vector<std::vector<float>> median_halves(const Network& n);

// All the streets' lamps, by street. told: the mapped ones by street (lamps_by_street). ours: false for a lamp of the user's own or of the
// game's: the usual row. The one rule for who puts them there and for who keeps off them.
[[nodiscard]] std::vector<std::vector<LampSpot>> plan_lamps(const Network& n, const std::string& cc, const std::vector<std::vector<LampSpot>>& told, const std::vector<LampKeep>& keep, bool ours);
// The model of one of them
[[nodiscard]] LampLook look_of_spot(const Edge& e, const std::string& cc, const LampSpot& l, const std::vector<LampTold>& told);

// ---- their models (lamp_models.cpp) ----
struct LampShape {
    o3d::WritableMesh mesh; // the road towards +y, z up from its foot; one picture: f4_farol.dds
    o3d::WritableMesh hard; // what a bus runs into: the post alone, never the arm over the road
    std::vector<std::array<double, 3>> lights;
    double thick = 0.1;     // the post's radius at its foot
};
[[nodiscard]] LampShape lamp_shape(const LampLook& l);
// <dir>\<stem>.sco with its lights as the game's own lamps have them. False: it could not be written.
bool write_lamp_sco(const std::filesystem::path& dir, const LampLook& l);

} // namespace omsi::routegen
