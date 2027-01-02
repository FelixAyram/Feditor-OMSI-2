#pragma once
// Railway stations: where their platforms lie (off the map's lines and outlines, or off the tracks alone where nobody drew
// any), which of the outlines there are a roof over them or the station itself, and what each country's look like. All of it
// off plain numbers: no map is needed to try it out. Gen (route_map_gen_station.inc.cpp) puts them on the map.
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::station {

constexpr double kRailTop = 0.15;                  // the rails over their spline's height (write_rails)
constexpr double kClear = 1.6, kTramClear = 1.35;  // from the middle of a track to a platform's edge, m
constexpr double kTramHigh = 0.3;                  // a tram's platform over the ground
constexpr double kBay = 8.0 / 3;                   // of a station's front: a window, a door, a window

// ---- what a country's are like ----
enum class Canopy : signed char { iron, butterfly, cantilever, glass, shelter }; // two slopes of sheet on iron columns; a V on one
// row of concrete ones; a slab held from behind; the same of glass; only a small one to wait in
struct Look {
    std::string cc;
    double high = 0.76;          // the platform over the rails, m
    double wide = 3.5;           // a side one where nobody says
    int usual = 140, halt = 90;  // how long, m: a station's, a small halt's
    Canopy canopy = Canopy::butterfly;
    char paving = 's';           // 'a' asphalt, 's' slabs, 't' small tiles
    char edge = 'y';             // 'y' yellow studs behind the kerb, 'd' yellow studs at the edge, 'w' white line and grooves, 'b' white edge,
                                 // pale studs and a yellow line, 'l' a yellow line
    bool brick_front = false;    // the wall under its edge
    char house = 'p';            // the station: 'e' brick as the English built them, 'p' plaster under tiles, 'c' of our time
    int storeys = 1;
    Rgb iron{58, 74, 66}, trim{226, 220, 200}, sheet{134, 138, 140}, wall{196, 184, 158}, stone{186, 178, 160}, roof{150, 82, 62}, door{70, 52, 40};
    Rgb board{16, 60, 130}, ink{242, 242, 238}, rim{-1, -1, -1}; // the station's name (rim < 0: none)
    bool upper = false;          // in capitals
};
// year: when it was opened (0: not known). The country's usual one, or for a new station one of our time.
[[nodiscard]] Look look_of(const std::string& cc, int year = 0);
// The roofs' sheet by the colour the photo shows on them, if it shows any (else as usual)
[[nodiscard]] Rgb sheet_seen(Rgb seen, Rgb usual);

// ---- where the tracks run ----
class Tracks {
public:
    void add(std::vector<V2d> line); // its middle, a point every few metres
    [[nodiscard]] bool empty() const { return lines_.empty(); }
    // where they cross the line through o along r, no farther than `reach`: metres along r, in order
    [[nodiscard]] std::vector<double> across(V2d o, V2d r, double reach) const;
    struct On {
        double gap = 1e9;
        V2d p, d;
        int line = -1;
        double s = 0; // metres along that line
    };
    [[nodiscard]] On nearest(V2d p, double reach) const;
    // the track through a place on it, `back` metres before it and `on` metres after: a point every 5 m
    [[nodiscard]] std::vector<V2d> stretch(const On& at, double back, double on) const;

private:
    struct Line {
        std::vector<V2d> p;
        std::vector<double> s;
    };
    [[nodiscard]] V2d spot(const Line& l, double s) const;
    std::vector<Line> lines_;
    std::map<std::pair<int, int>, std::vector<std::pair<int, int>>> at_; // by 20 m: line, piece
};

// Of a platform that does not say whose it is: only trams halt beside it (all: every track; trains: those of a train).
[[nodiscard]] bool by_tram_only(const std::vector<V2d>& p, const Tracks& all, const Tracks& trains);

// Does a track run between the two places?
[[nodiscard]] bool crossed(const Tracks& t, V2d a, V2d b);
// May the name that stands at a do for b too? Not when a track lies between them: that is the platform of the other way.
[[nodiscard]] inline bool one_sign(const Tracks& t, V2d a, V2d b) { return len(b - a) < 12 && !crossed(t, a, b); }

// ---- a platform ----
struct Cut { // across it: from lo to hi along r, on either side of o
    V2d o, r;
    double lo = 0, hi = 0;
    bool ok = true;                       // there is room for it
    bool rail_lo = false, rail_hi = false; // a track runs along that edge
    bool down = false;                    // the foot of the ramp it ends with
    double z = 0, foot_lo = 0, foot_hi = 0; // its top; the ground at both edges
};
struct Place { // what is there already
    const Tracks* tracks = nullptr;
    std::function<double(V2d)> street; // how far outside the nearest street's paving
    std::function<bool(V2d)> built;    // inside somebody's house?
    std::function<bool(V2d)> dug;      // over a hole with stairs down: no platform goes over it
};
// The platform along a line of the map: as wide as `wide`, moved away from the tracks beside it until a train goes by, narrower where a
// street or a house is. Between two tracks it takes the room there is.
[[nodiscard]] std::vector<Cut> along_line(const std::vector<V2d>& line, double wide, bool low, const Place& at);
// The one of an outline: cut across every few metres, square to its own middle line. Empty: it is no long shape.
[[nodiscard]] std::vector<Cut> across_ring(const std::vector<V2d>& ring, bool low, const Place& at);
// Its stretches there is room for (a street that crosses it parts it), each with a ramp where it ends if that has room too
[[nodiscard]] std::vector<std::vector<Cut>> stretches(const std::vector<Cut>& cuts, double high, bool low, const Place& at);
[[nodiscard]] double gap_to(const Cut& a, const Cut& b, V2d p); // how far outside that piece of it (negative: on it)
[[nodiscard]] double long_of(const std::vector<Cut>& c);
struct Where { // a place along it
    V2d o, r;
    double lo = 0, hi = 0, z = 0, foot_lo = 0, foot_hi = 0;
    bool rail_lo = false, rail_hi = false;
    [[nodiscard]] V2d at(double v) const { return o + r * v; }
};
[[nodiscard]] Where where(const std::vector<Cut>& c, double s);
[[nodiscard]] double along(const std::vector<Cut>& c, V2d p); // metres along it of the place nearest to p

// ---- nobody drew them ----
struct Halt {
    V2d p;
    bool small_ = false; // railway=halt ("small" and "far" are macros of windows.h)
    bool left = false;  // the trains keep to the left
};
// The middle lines of a station's platforms: between two tracks that lie far enough apart, else outside the outer ones; beside a single
// track on the side the station is mapped on.
[[nodiscard]] std::vector<std::vector<V2d>> unmapped(const Halt& h, const Tracks& t, const Look& l);

// ---- what an outline there is ----
struct Outline {
    std::string kind;     // building=* ("" or "yes": nobody says what it is)
    int floors = 0;       // as somebody counted them (0: nobody did)
    double area = 0, on = 0; // m2, and how many of them over a platform
    double gap = 1e9;     // to the nearest platform
    double rail = 1e9;    // to where the nearest train goes by (negative: over a track)
    bool inside = false;  // on what is mapped as the station's ground
    bool through = false; // a track runs under it
};
enum class Becomes : signed char { as_ever, roof, hall, both }; // a house or a terminal as ever; a platform's roof; the station; a part of each
[[nodiscard]] Becomes what_is(const Outline& o);
// m2 of an outline that lie over what `gap` says is negative
[[nodiscard]] double covered(const std::vector<V2d>& ring, const std::function<double(V2d)>& gap);
struct Span {
    double s0 = 0, s1 = 0;
};
[[nodiscard]] std::vector<Span> over_platform(const std::vector<V2d>& ring, const std::vector<Cut>& c); // where along it the outline lies over it

struct Hall { // the station: a = its front's left end as one looks at it from the platform, along d, `deep` metres back
    V2d a, d, back;
    double wide = 0, deep = 0;
    int side = 0;   // of the platform it stands at: 1 at hi, -1 at lo, 0 by itself
    Span at;        // along that platform
};
// The longest, deepest one that fits in what the outline leaves behind the platform. False: there is no room for one.
[[nodiscard]] bool hall_behind(const std::vector<V2d>& ring, const std::vector<Cut>& c, const Place& at, Hall& out);
[[nodiscard]] bool hall_alone(const std::vector<V2d>& ring, const Place& at, Hall& out); // one that stands by itself, its front to the tracks
void meet(std::vector<Cut>& c, const Hall& h); // the platform goes up to its front

// ---- their models ----  (metres from the model's own middle, x east, y north, z up)
struct Model {
    o3d::WritableMesh m[2]; // near; from afar
    std::string board;      // the picture with its name ("" none)
    std::vector<Span> full; // a platform's: where along it something stands
};
struct Plan { // all there is on one platform
    std::vector<Cut> cuts;
    bool low = false;            // a tram's
    std::vector<Span> roofs;
    Canopy canopy = Canopy::butterfly;
    std::vector<Span> houses[2]; // where the station stands against its edge lo, hi: no fence, no lamps
    std::vector<double> ways;    // where one comes up from behind
    bool named = false;          // it has boards with the name
};
void draw_platform(Model& m, const Plan& p, const Look& l);
void draw_hall(Model& m, const Hall& h, double floor, double ground, bool roofed, const Look& l); // roofed: the platform's roof goes along its front
void draw_mast(Model& m, V2d foot, double z0, V2d track, double rail); // what holds the wire over a track, from behind the platform
// Where the platform has a roof: what is mapped, else round `mid`. told: "covered" 2, "shelter" 1, neither 0
[[nodiscard]] std::vector<Span> roof_spans(double length, double mid, int told, bool small_, std::vector<Span> mapped);
// <dir>\<stem>.sco: nothing to run into, its heights over its own.
bool write(const std::filesystem::path& dir, const std::string& stem, Model&& m);
bool write_pictures(const std::filesystem::path& texture_dir, const Look& l); // the map's, once: f4_estacion.dds and the like
bool write_name(const std::filesystem::path& file, const std::vector<std::string>& lines, const Look& l);

} // namespace omsi::routegen::station
