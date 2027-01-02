#pragma once
// What stands at a bus stop, as each country has it: the kind of post, the shelter, the bench, the bin, the paving people without sight
// follow. What OpenStreetMap says of a stop goes before all of it. Numbers and words alone, no map is needed to try it out: the models
// are in stop_models.hpp, Gen::dress_stop (route_map_gen_stops.inc.cpp) puts them on the map.
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen {

enum class Pole : signed char {
    flag,   // a plate on one side of its post: Britain, Ireland, Oceania, North America
    plates, // a head, and under it a plate for each line: Uruguay, Taiwan
    disc,   // a round H over the name and the lines: Germany, Austria
    panel,  // a tall plate with a row for each line: Italy, France, Spain
    square, // the road sign of a stop over its name and its lines
    totem,  // a slab from the ground up
    drum,   // Japan: a round head on a pole in a round foot
    board,  // China: each line's stops one after the other, under a small roof
    arm,    // the city of Buenos Aires: a black pole through a wide black plate, the numbers to the street, where they go to the houses
    blades  // round it: two narrow plates, one on each side of the post: a P, and how to queue over the lines
};
enum class Shed : signed char {
    none,
    glass,   // glass at the back, a poster at one end
    arch,    // the same under a bent roof
    bent,    // three posts bent over to the street: for narrow sidewalks
    sheet,   // corrugated sheet on four posts
    slab,    // cast concrete, painted below
    brick,   // a village's: brick, its roof of tiles
    wood,    // the same of boards
    cabin,   // closed, with cooled air: the Gulf
    lights,  // China: long, its back all lit boxes
    hoarding // India: a board with a poster over its roof
};
enum class Coat : signed char { dark, steel, white, black, red, green, blue, yellow, orange, cream, grey, teal, navy, wood, mosaic, count }; // what it is painted (stop_models.cpp has them)
enum class Bus : signed char { side, front, tram, h, d, none }; // the picture in its head

struct ShedKind {
    Shed what = Shed::none;
    Coat coat = Coat::dark;
    int town = 0, village = 0; // how many of 100 are of this kind
};

constexpr double kFreeWay = 1.2; // what is left to walk by, m

struct StopForms { // a country's
    std::string cc;
    Pole town = Pole::square, village = Pole::square, big = Pole::square; // big: where many lines stop
    Bus picture = Bus::side;
    std::string word, word2; // "PARADA"; in another language
    Rgb ground{238, 238, 234}, ink{28, 28, 30}, head{0, 82, 158}, head_ink{240, 240, 236}, post{128, 132, 136};
    Rgb tile{28, 28, 30}, tile_ink{240, 240, 236}; // a line's number
    bool by_line = false; // each on a colour of its own
    std::vector<ShedKind> sheds;
    float shed_town = 0.35f, shed_village = 0.25f; // how many stops nobody has described have one
    float bench = 0.f, bin = 0.2f, tactile = 0.f, times = 0.5f; // a loose bench, a bin, paving, a timetable on the post
    signed char blister = 0;  // 0 yellow, 1 light grey, 2 buff
    bool live = false;        // its cities show when the next one comes
    bool caps = false;        // the name in capitals
    double free = kFreeWay;   // where more than that is left to walk by
    bool clear_roof = false;  // Shed::bent of the city of Buenos Aires: a roof of tinted glass, a poster at its end
};
[[nodiscard]] StopForms stop_forms(const std::string& cc, double lat, double lon);
[[nodiscard]] bool in_asturias(double lat, double lon); // where the stops are the red poles of its bus consortium
[[nodiscard]] StopForms tram_forms(StopForms f); // the same where trams halt

struct StopFacts { // what is known of one
    const Tags* tags = nullptr; // its node in OpenStreetMap (null: none near)
    double walk = 0;            // the sidewalk there, m; without one the ground beside the street, `verge`
    bool verge = false;
    int lines = 0;              // how many stop there
    bool big = false;           // a line begins there, or many pass
    bool town = true;           // houses all round it
    bool bench_there = false, bin_there = false; // one is mapped beside it: it is put by itself
    unsigned seed = 0;          // its own
};
struct StopLook {
    Pole pole = Pole::square;
    Shed shed = Shed::none;
    Coat coat = Coat::dark;
    double deep = 0, wide = 0; // the shelter, m: from the street to its back, along it
    bool seat = true;          // a bench in it
    bool bench = false, bin = false, tactile = false, times = false, live = false, lit = false; // bench: a loose one
    int poster = -1;           // which (-1: none)
};
// The two or three kinds of shelter one place has, of all its country's: `place` is that of some 20 km round it.
[[nodiscard]] std::vector<ShedKind> sheds_of(const StopForms& f, unsigned place);
[[nodiscard]] StopLook stop_look(const StopForms& f, const StopFacts& s, unsigned place);
// How deep a shelter may be on a sidewalk of `walk` metres, 1.2 m left free before it. 0: there is no room for that kind.
[[nodiscard]] double shed_deep(Shed s, double walk);
// The same where it stands by the kerb and people walk behind it, past the houses' doors: its floor begins shed_kerb() from the kerb, for
// its roof to stay 0.6 m off it.
[[nodiscard]] double shed_kerb(Shed s);
[[nodiscard]] double kerb_deep(Shed s, double walk);

// Where they stand on it: metres along the way from the head of the stop, and from the kerb.
[[nodiscard]] double pole_off(double reach, double walk); // the post, whose plates reach so far out to the street (pole_reach)
struct StopSeat {
    double along = 0, off = 0, deep = 0;
    bool ok = false;
};
// The shelter: by the kerb where people can walk behind it, else by the back of the sidewalk (on a `verge` always there); behind the front
// door's place, else ahead of the bus. free(along, off, deep, strict): may its middle be there; strict: against nobody's house or door
// either. told: the map says there is one, so a door is no reason for leaving it out.
[[nodiscard]] StopSeat seat_shed(Shed s, double walk, bool verge, bool told, const std::function<bool(double along, double off, double deep, bool strict)>& free,
                                 double way = kFreeWay); // way: what is left to walk by

struct StopLine { // a line that stops there
    std::string ref, to;
    std::vector<std::string> stops; // its stops in the map, in order
    int at = -1;                    // which of them this one is
};
// Each number once, in order ("2" before "10"); after the map's own those of route_ref ("60;152").
[[nodiscard]] std::vector<StopLine> stop_lines(std::vector<StopLine> v, const std::string& route_ref);
[[nodiscard]] Rgb line_colour(const std::string& cc, const std::string& ref);
[[nodiscard]] bool latin_name(const std::string& utf8);
// The stop's name as its signs have it, and the second one under it ("": none): in Latin letters, in Irish, Hong Kong's English one.
[[nodiscard]] std::pair<std::string, std::string> stop_names(const std::string& name, const Tags* tags, const std::string& cc);
// The name on its rows, no more than `most` letters each: "Avenida Rivadavia / Medrano" in two.
[[nodiscard]] std::vector<std::string> stop_rows(const std::string& name, std::size_t most, std::size_t rows);

} // namespace omsi::routegen
