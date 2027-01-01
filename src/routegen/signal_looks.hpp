#pragma once
// What a country's traffic lights are like: where their posts stand, how their heads and posts look, what their changes last.
// Numbers and rules only; signal_models.hpp makes the objects, Gen::add_lights puts them on the map.
#include <cstdint>
#include <string>
#include <vector>

#include "omsi/junction_gen.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"
#include "routegen/osm_data.hpp"

namespace omsi::routegen {

struct SignalLook {
    std::string cc;
    editor::JunctionSignalParams::Place place;
    float yellow = 3.f, red_yellow = 0.f, all_red = 2.f; // seconds (red_yellow 0: straight from red to green)
    Rgb post{138, 142, 145}, box{34, 35, 37}, rim{232, 232, 228}; // the post, the heads' body, the edge of the board behind them
    enum Board : signed char { no_board, edged, plain, white, yellow_board } board = no_board; // edged: dark with a light edge
    enum Walker : signed char { figures, hand, white_man } walker = figures; // red over green men; a hand or a man side by side with
                                    // the seconds (North America); a red man over a white one
    signed char count = 0;          // the seconds left: 1 to who crosses, 2 to the vehicles too
    bool big = false;               // lenses of 30 cm on the posts too (else 20 there, 30 over the road)
    bool lying = false;             // heads over the road lie on their side
    bool low = false;               // a small head at the drivers' own height on the post at the stop line
    bool button = true;             // a push button on the walkers' posts
    float old_ones = 0.f;           // so many of its crossings have older heads and posts, in other colours
    Rgb old_box{222, 170, 30}, old_post{222, 170, 30};
};

// cc: "AR" ("": as in Germany). lat, lon: where a country has more than one kind.
[[nodiscard]] SignalLook signal_look(const std::string& cc, double lat, double lon);
// Has this crossing the older ones? (id: its first node; always the same)
[[nodiscard]] bool old_signals(const SignalLook& l, std::int64_t id);
// The look's answers for the crossing tool.
void ask_signals(const SignalLook& l, editor::JunctionSignalParams& p);

// ---- where the map says vehicles stop ----
struct LitNode { // a traffic light mapped on a street, on the way to a crossing
    double from = 0;       // metres from the crossing's own node, along the street
    int way = 0;           // whom it is for (traffic_signals:direction): 1 who comes to the crossing, -1 who leaves it, 0 not said
    bool crossing = false; // people cross there too
};
// Whom the light on node n of a street is for (LitNode::way): b: the crossing is at the end the street is drawn towards.
[[nodiscard]] int light_for(const OsmData& d, const Edge& e, std::int64_t n, bool b);
// Where the street's mouth has to be for its stop line to lie where the light is mapped: `cut` as it is, or moved out by `most`
// metres at most (never in: there the corner begins).
[[nodiscard]] double stop_cut(double cut, const std::vector<LitNode>& v, bool oneway, double most = 6);
// Did somebody map the lights round here (`lights`: all there are)? A crossing of two avenues without one has none then.
[[nodiscard]] bool lights_mapped(const std::vector<V2d>& lights, V2d at);

} // namespace omsi::routegen
