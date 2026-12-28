#pragma once
// Street tools of the editor (Herramientas de calle): what they do to a street's cross-section (.sli) and the objects
// they write. No editor state here: src/app/detail/modules/mod_street_tools.inc.cpp puts it on the map.
// Ideas and the level crossing's light program from OpenAgus / openMapper (AGPL-3.0, see NOTICE.md).
#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "omsi/junction_gen.hpp"
#include "omsi/map_types.hpp"
#include "omsi/spline_types.hpp"

namespace omsi::street {
namespace fs = std::filesystem;
using Def = spline::SplineDefinition;
using map::SplineInst;

// ---- cross-sections ----
struct Carriage { // between the kerbs
    bool ok = false;
    float l = 0, r = 0, z = 0;
};
[[nodiscard]] Carriage carriageway(const Def& d);
struct Edges { // the outer edges, with the height there
    bool ok = false;
    float l = 0, r = 0, zl = 0, zr = 0;
};
[[nodiscard]] Edges edges(const Def& d);

// One more lane on a side (> 0 right), `width` wide of the lane's own (< 0: all of it): the same strips and paths for any
// width, so a street can grow bit by bit. nullopt: no lanes there.
[[nodiscard]] std::optional<Def> with_lane(const Def& d, int side, float width = -1.f);
[[nodiscard]] float lane_width(const Def& d, int side);
// One lane less; gone: the path that went.
[[nodiscard]] std::optional<Def> without_lane(const Def& d, int side, int& gone);
// A lay-by `w` metres deep between the outer lane and the kerb of a side (`full`: its depth where it is deepest); the
// sidewalk gives up to all but 1.5 m of its own for it. Its way comes last: from the outer lane's at w = 0. Same strips for any w.
[[nodiscard]] std::optional<Def> with_bay(const Def& d, int side, float w, float full);
[[nodiscard]] int outer_way(const Def& d, int side); // the direction of the outer lane of a side; -1 no lanes
// The strips between the two ways of an avenue (a kerbed block of our own where the street has only paint there), left for
// right when turn. lo, hi, top: what they span. nullopt: not a street of two ways.
[[nodiscard]] std::optional<Def> median_strips(const Def& d, bool turn, float& lo, float& hi, float& top);
// how: 0 all lanes along, 1 against, 2 both ways again
[[nodiscard]] bool set_ways(Def& d, int how, bool left_hand);
[[nodiscard]] bool drives_left(const Def& d);
// The inner lane of each way for buses alone, with a kerb between them and the cars; plat: metres of a platform beside each
// bus lane (0 none). bus: those lanes' paths. nullopt: fewer than two lanes a way.
[[nodiscard]] std::optional<Def> with_busway(const Def& d, float plat_l, float plat_r, std::vector<int>& bus);

enum class Deck { none, girder, slab, truss, brick, walls, cutting, tunnel };
// deep: how far below the ground a cutting's / tunnel's street lies
[[nodiscard]] Def with_deck(const Def& d, Deck k, float deep = 0.f);

// Rules that hang on path numbers, once path `gone` is not there any more.
void drop_path_rules(std::vector<map::PathRuleEntry>& r, int gone);

// ---- files ----
// <omsi>\Splines\f4_calles\<name>__<tag>_<hash>.sli with its textures: the same street, the same file; never written over.
[[nodiscard]] fs::path write_variant(const Def& d, const fs::path& from, const fs::path& omsi, const std::string& tag, std::string& err);
[[nodiscard]] fs::path original_of(const fs::path& sli, const fs::path& omsi); // the .sli it was first made from ("" none)
// A generated street (routegen) driven one way / both ways, with its paint done again. "": not one of those.
[[nodiscard]] fs::path generated_ways(const fs::path& sli, int how, std::string& err);

// ---- shapes ----
[[nodiscard]] SplineInst piece(const SplineInst& s, float a, float b); // from a to b, with its heights and slopes there
[[nodiscard]] SplineInst beside(const SplineInst& s, float right);     // the same street that far to its right
// Pieces that go up (or down) to `high` over the street and come back: ramps of `ramp` metres at the ends asked for.
struct Rise {
    float a = 0, b = 0;         // along the whole
    float h0 = 0, h1 = 0;       // over the old height
    float g0 = 0, g1 = 0;       // slopes added (fractions)
};
[[nodiscard]] std::vector<Rise> rise_plan(float length, float high, float ramp, bool at_start, bool at_end, float step_m);

// ---- objects laid like a street ----
struct Loft {
    SplineInst s;                                             // the stretch it stands for
    std::function<Def(float)> at;                             // the cross-section at 0..1: the same strips all along
    std::function<float(float along, float x, float z)> lift; // added to the height (may be null)
    std::function<int(float along, float x, float z)> paint;  // own texture (editor/street_paint.hpp) for the strip there, -1 its own
    float step = 1.f;
    int light = -1, rail_light = -1;                          // [use_traffic_light] of its lanes for cars, of its rails
    bool marks = false;                                       // a stop line where cars come in
};
void add_loft(editor::JunctionResult& r, const Loft& l);
void start_at(editor::JunctionResult& r, float x, float y, float z);

// kind 0 a hump, 1 a raised crossing, 2 a dip; high in metres
[[nodiscard]] editor::JunctionResult make_bump(const SplineInst& s, int kind, float high);
constexpr float kBumpLength = 6.f;
// from the .sli of s at its start to the wider one: more = what with_lane gave for a width; grows: from narrow to wide
[[nodiscard]] editor::JunctionResult make_widening(const SplineInst& s, int side, bool grows);
// a lay-by for buses over the whole of s: `a` metres opening at its start, `b` closing at its end
struct Bay {
    editor::JunctionResult r;
    std::vector<int> bus; // its own paths in r: no cars there
};
[[nodiscard]] Bay make_bay(const SplineInst& s, int side, float depth, float a, float b);
// a street's median going on through a crossing, along `across`; turn: the street's left is the right of `across`
[[nodiscard]] editor::JunctionResult make_median(const SplineInst& across, bool turn);
// the busway's platforms opening up (plat metres) or closing
[[nodiscard]] editor::JunctionResult make_busway_end(const SplineInst& s, const Def& plain, float plat_l, float plat_r, bool opens);
// at the end of the street (or its start): a kerb and a sidewalk across; or a circle to turn round in, radius > 0
[[nodiscard]] editor::JunctionResult make_dead_end(const SplineInst& s, bool at_start, float radius);
// a ramp over the kerb and a strip of concrete across the sidewalk
[[nodiscard]] editor::JunctionResult make_driveway(const SplineInst& s, float along, int side, float wide);

struct LevelCrossing {
    editor::JunctionResult r;
    std::string program;                      // the lights' lines of the .sco
    float street_a = 0, street_b = 0;         // what it takes of the street
    std::vector<std::pair<float, float>> track; // and of each track
    struct Post {
        float x = 0, y = 0, z = 0, heading = 0;
        int reach = 0; // half metres
    };
    std::vector<Post> posts;
};
// kind 0 half barriers, 1 full, 2 lights and bell, 3 only the cross
[[nodiscard]] LevelCrossing make_level_crossing(const SplineInst& street, const std::vector<SplineInst>& tracks, float along, int kind, float ask, float warn);

// Writes a result (write_junction_sco) with own textures and extra lines. "" + err when it could not.
[[nodiscard]] fs::path write_object(const editor::JunctionResult& r, const fs::path& dir, const std::string& stem, const fs::path& omsi,
                                    const std::string& extra, std::string& err);

// ---- a way over the street from any sidewalk to any other (street_walk.cpp) ----
// It lies on whatever is under it (streets, crossings, objects, the ground): only heights are asked for.
struct WalkOver {
    float ax = 0, ay = 0, bx = 0, by = 0; // on one sidewalk and on the other
    float wide = 3.f, deep = 1.3f;        // of the way; how far into the sidewalk its kerb starts to come down
    // 0 stripes, 1 the same on a table, 2 rows of studs, 3 only the kerbs; drawn from kerb to kerb: 4 a long asphalt hump with worn
    // stripes, 5 a short round one, 6 a rubber one with posts, 7 yellow studs, 8 a channel for the water
    int kind = 0;
    float high = 0.07f; // of 1 and 4 to 6; how deep 8 is
    bool drop = true;                     // the kerbs brought down
    int blisters = 1;                     // 0 none, 1 yellow, 2 buff, 3 red
    fs::path walk_tex, road_tex;          // what lies there ("" grey)
};
struct WalkFiles {
    fs::path cut, slab, paint; // "" not needed
    float x = 0, y = 0, z = 0; // where they stand, heading 0
    int kerbs = 0;             // sides where a kerb was found
};
// cut is drawn before the ground, as the game's underground stairs: a lid nobody sees hides the kerb that is there, and the
// lowered one shows in its place. No file of the street is touched.
[[nodiscard]] WalkFiles make_walk(const WalkOver& w, const std::function<float(float, float)>& height, const fs::path& dir, const std::string& stem, std::string& err);
// A mark on the ground, a sign on its post, a railing or an island (routegen/signs.hpp has the pictures).
inline constexpr int symbol_island = 60, symbol_rail = 61;
struct SymbolOn {
    float ax = 0, ay = 0, bx = 0, by = 0; // its middle and which way it is driven over; a sign: its foot and who it is turned to; else its ends
    int what = 0;
    std::string text = "SLOW";
    float wide = 1.9f, tall = 2.2f;
    bool left = false; // they drive on the left
    bool on_street = true; // a mark clicked on or by a kerb goes to the carriageway beside it
};
// the same ramp by itself, for a street that is straight there: its kerb at x 0, the sidewalk towards -x, `high` over the street
bool write_ramp_sco(const fs::path& dir, const std::string& stem, int tone, float deep, float high);
[[nodiscard]] WalkFiles make_symbol(const SymbolOn& w, const std::function<float(float, float)>& height, const fs::path& dir, const std::string& stem, std::string& err);

// ---- models of our own: in <omsi>\Sceneryobjects\f4_calles ----
[[nodiscard]] fs::path models_dir(const fs::path& omsi);
[[nodiscard]] fs::path lamp_sco(const fs::path& omsi, int kind);         // 0 one arm, 1 two arms, 2 wooden pole with cables
constexpr float kCableTop[3] = {8.6f, 8.6f, 7.55f};                      // where the cables hang from
[[nodiscard]] fs::path stop_sco(const fs::path& omsi, int kind, int colour); // 0 pole, 1 shelter, 2 platform's shelter, 3 only the stop
[[nodiscard]] fs::path barrier_sco(const fs::path& omsi, int reach, int kind);
[[nodiscard]] fs::path pillar_sco(const fs::path& omsi);
// a bus' own signal with its post: white bars (across: stop, upright: go, a dot between); it faces +y
[[nodiscard]] fs::path bus_signal_sco(const fs::path& omsi);
// cables through these points (world), hanging a little: an object at the first of them
[[nodiscard]] fs::path cables_sco(const fs::path& omsi, const std::vector<std::array<float, 3>>& p, float sag, std::string& err);

} // namespace omsi::street
