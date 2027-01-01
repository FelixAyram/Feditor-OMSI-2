#pragma once
// Where a street crosses a railway: what stands there and where, by the map's tags and the country's ways, and how it is drawn.
// Off plain numbers: no map is needed to try it out. Gen::add_steps (route_map_gen_steps.inc.cpp) puts it on the map.
#include <functional>
#include <string>
#include <vector>

#include "routegen/foot_sheet.hpp"
#include "routegen/osm_data.hpp"

namespace omsi::routegen::gear {

enum class Arms : signed char { unknown = -1, none, half, full, four }; // four: both halves on both sides
struct Told { // what the map says of it (railway=level_crossing)
    Arms arms = Arms::unknown;
    signed char lamps = -1, bell = -1, guard = -1; // 1 yes, 0 no, -1 it does not say
};
[[nodiscard]] Told told_by(const Tags& t);
void add(Told& a, const Told& b); // two nodes of the same crossing, one a track

struct Form { // what a country's look like
    std::string cc;
    foot::Stripe stripe = foot::Stripe::red_white;
    enum Cross : signed char { none, red_ends, red_rim, black_rim, yellow_red, yellow_black } cross = red_ends;
    bool lamps = true;       // two red ones where there are barriers
    bool hut = false;        // the guard's cabin
    bool maze = false;       // those on foot go round a railing on the sidewalk
    bool banded = false;     // its posts are striped as the arm
    Arms usual = Arms::half; // where nobody says
    foot::SheetLook sheet;
};
[[nodiscard]] Form form_of(const std::string& cc);
[[nodiscard]] Arms arms_of(const Told& t, const Form& f, int rank, int tracks); // rank: RoadClass::rank

struct Track { // the middle of one, where it crosses the street's middle line
    double y = 0; // metres along the street from Site::c
    V2d d{1, 0};  // along the track
};
struct Site {
    V2d c, d;                      // a place on the street's middle line, the way it runs
    double half = 3, wl = 0, wr = 0; // half its asphalt, its sidewalks to the left and right of d
    bool ahead = true, against = true; // it is driven along d, against it
    int rank = 1;
    std::vector<Track> tracks;
    Told told;
    double reach[2] = {60, 60};    // how far along it the street is there, against d and along it
    [[nodiscard]] V2d at(double x, double y) const { return c + right_of(d) * x + d * y; } // x to the right of d
    [[nodiscard]] double off(V2d p) const; // to the nearest track's middle
};
// The hits of a street's tracks (metres along it) that make one crossing: none farther than 14 m from the next.
[[nodiscard]] std::vector<std::vector<std::size_t>> together(const std::vector<double>& along);

struct Part {
    enum What : unsigned char { mast, arm, cross, hut, maze, ahead, line } what = mast; // mast: the cross, the lamps and the bell on one post;
    // arm: a barrier, raised; cross: only that on its post; ahead: the sign before it; line: where one stops, painted
    V2d p, out;       // its foot; the way to who comes there by the street
    V2d in;           // towards the street's middle (arm, maze, line: along it)
    double reach = 0; // an arm's length; how wide the maze's sidewalk, the line is
    bool lamps = false, bell = false;
    int tracks = 1;
};
constexpr double kOff = 0.70; // a mast's foot from the kerb
// room: is there nothing of anybody else's within so many metres? Never less than kOff from the asphalt.
[[nodiscard]] std::vector<Part> plan(const Site& s, const Form& f, bool left_hand, const std::function<bool(V2d, double)>& room);

// The paving between the rails: panels over the asphalt and both sidewalks, their rails let in. surface: the street's splines' height
void draw_floor(foot::Pen& q, const Site& s, const std::function<double(V2d)>& surface, bool rubber);
// foot: the height of what it stands on
void draw(foot::Pen& q, const Part& p, const Form& f, double foot);

} // namespace omsi::routegen::gear
