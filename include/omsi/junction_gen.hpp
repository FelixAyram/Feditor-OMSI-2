#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <functional>
#include <iosfwd>
#include <memory>

#include "omsi/map_types.hpp"
#include "omsi/o3d_writer.hpp"

namespace omsi::editor {

// Junction / roundabout generator: from 2+ road splines that end around a common point, one .sco (+ .o3d)
// that closes the gap: a road plate with rounded kerbs, sidewalk corners with their kerb, a raised island
// (roundabout) and the [path]s that join the lanes.
//
// Lane logic (StreetGen / lane-connectivity style): an incoming lane only ever joins an outgoing lane of
// ANOTHER arm (never its own arm - no U-turns, two same-direction lanes of an avenue are never joined - and
// never a lane coming the other way: no head-on links). Which incoming lane serves which turn follows the
// side the traffic keeps, read from the splines themselves (works for right- and left-hand traffic): the
// kerb-side lane turns to the kerb side and goes straight, the inner lane turns across and goes straight,
// middle lanes go straight; a turn ends in the matching lane of the exit (kerb side / inner side). A
// roundabout circulates the way that traffic keeps (anticlockwise for right-hand traffic).
//
// Turn moves of an incoming lane (bits): which movements it may make. "Kerb" is the turn to the side the
// traffic keeps (right in right-hand traffic), "across" the turn over the oncoming lanes (left there).
enum : std::uint8_t { kMoveKerb = 1, kMoveStraight = 2, kMoveAcross = 4, kMoveNone = 8 }; // kMoveNone: a rule for a lane with no link
struct JunctionLaneRule {
    std::int32_t spline_id = 0;        // the road the rule belongs to
    std::vector<std::uint8_t> moves;   // per incoming lane, kerb side first; 0 = automatic
};
// Per lane of a road (a [path] of its .sli): the width its junction links get and which AI vehicles may use them.
// The links of a lane are the junction's paths that start (or end) at that lane.
struct JunctionLaneOpt {
    std::int32_t spline_id = 0;
    int sli_path = -1;      // index of the path in the road's .sli
    float width = 0.f;      // 0: as the .sli
    int group = -1;         // AI group (order of the map's ailists.cfg [aigroup_2]); -1 none
    int mode = 0;           // with a group: 0 auto (copy the road's rules), 1 only this group, 2 block this group
    float speed_kmh = 0.f;  // 0: no speed limit rule
    int flow = 0;           // 0 as the .sli says, 1 only into the junction, 2 only out of it, 3 both ways, 4 not joined
    bool bike = false;      // a bike lane: its links get a green band with white dashed edges over the junction
    bool bus = false;       // a bus lane (metrobus): straight on only, no car joins it (also read from the map's rules)
};
// A road's cross-section as the user corrects it where the automatic reading got it wrong (a sidewalk far from
// the road behind a green strip, a painted median read as a raised one, a bus or bike way...). Widths in metres
// from the road's centre line, measured looking out of the junction along the road (left -, right +); 0 = as read.
struct JunctionArmOpt {
    std::int32_t spline_id = 0;
    int kind = 0;           // 0 a road, 1 a bike way (its lanes bike lanes), 2 a bus way (metrobus), 3 left out
    int median = 0;         // 0 as read, 1 none (paint only), 2 a median between med_l and med_r
    float med_l = 0.f, med_r = 0.f;
    float road_l = 0.f, road_r = 0.f; // the carriageway's edges (kerb lines)
    float side_l = 0.f, side_r = 0.f; // the sidewalks' outer edges
    float zebra_dep = 0.f;  // its zebra's centre this far in from the mouth (m); 0 automatic, < 0 none on this road
    int pocket = 0;         // an extra lane in at the mouth: 0 none, 1 a turn pocket (2 + 2 -> 1 out + 3 in: the lane by the
                            // middle splits, one goes on, one only turns across), 2 a metrobus exit (1 + 1 -> 1 + 2: buses
                            // turning off it leave the bus lane there); the lane out it takes the place of gets no links
    // as it is in reality (0: as the crossing tool lays it)
    float in_l = 0.f, in_r = 0.f, in_len = 0.f; // the carriageway past the mouth: its edges (as road_l / road_r) in_len metres in, widening
                            // or narrowing to them little by little and going on so to the corners
    float zebra_turn = 0.f; // its zebra off square (degrees, + anticlockwise seen from above: its right end, going out, lies further out)
    float zebra_wide = 0.f; // how wide its zebra's band is, along the road (m)
    float stop_dep = 0.f;   // its stop line's middle this far in from the mouth (m); < 0 none
};
// The lanes an incoming lane is joined to on one road (picked by hand in the panel): replaces the automatic
// choice for that lane and that road (e.g. a right turn into only the kerb lane of a two-lane street).
struct JunctionLinkPick {
    std::int32_t from_spline = 0;
    int from_sli = -1;           // the incoming lane (path index in its .sli)
    std::int32_t to_spline = 0;
    std::vector<int> to_sli;     // the lanes out it joins (path indices in the other road's .sli); empty = none
};
// A light whose greens the user set on the timeline: each green's start and length (s in the cycle; it may run past the
// cycle's end into its beginning). Yellow and red-yellow go round it as in the automatic plan.
struct JunctionSignalManual {
    std::int32_t spline_id = 0; // the road
    int kind = 0;               // 0 road, 1 turn arrow, 2 pedestrians, 3 the road's bus lanes (JunctionSignalLight::kind)
    std::vector<std::pair<float, float>> greens;
};
// Traffic lights of a crossing: stages run one after another (one road each, or two opposite roads together),
// each: red-yellow, green, yellow, all red. A turn arrow is its own (protected) stage after its road's stage.
// A direction whose streets have their green together (axes of JunctionSignalParams).
struct JunctionAxis {
    float x = 0.f, y = 1.f;     // along it, either way
    float share = 1.f;          // of the cycle, next to the others'
    float min_green = 15.f;
};
struct JunctionSignalParams {
    bool enabled = false;
    bool far_side = false;      // as in the Americas: another head past the crossing, over the road on a street of 3+ lanes
    bool clear_poles = false;   // a pole that would stand on asphalt moves along its sidewalk, or is left out
    bool poles = true;          // put the signal poles (Grundorf vehicle / Berlin pedestrian signals) on the map
    bool pair_opposite = true;  // opposite roads share a stage
    bool by_axis = false;       // all parallel roads in one stage, the widest first: the same plan all along an avenue
    bool turn_arrows = true;    // a protected turn stage for a road with 2+ incoming lanes that may turn across
    bool ped = true;            // pedestrian signals on the zebra crossings
    // the bus lanes of an avenue (a metrobus, in its middle or a road of its own beside it) get a light and a post of their own,
    // and the cars that turn across them a stage of their own, the buses stopped
    bool bus_own = false;
    float cycle_max = 90.f;     // the stages share this (grows when the minimum greens do not fit)
    float yellow = 2.f;         // green -> red
    float red_yellow = 1.f;     // red -> green
    float all_red = 2.f;        // everything red between two stages
    float min_green = 20.f;     // a road's stage
    float min_turn = 10.f;      // a turn arrow stage
    float ped_speed = 1.2f;     // m/s: a pedestrian green ends this long before the road gets green again
    std::vector<float> shares;  // green share of each stage (plan order), empty / wrong size: equal
    // the stages as told, one per direction in this order, instead of worked out from the roads here: several crossings that
    // are one, each a piece of it, change together. One no road here goes along is a stage all the same: only walkers go
    // (a light in the middle of a block has its two roads and such a one).
    std::vector<JunctionAxis> axes;
    std::vector<std::int32_t> no_arrow; // roads (spline ids) whose turn arrow is off
    std::vector<std::int32_t> unlit;    // roads (spline ids) whose traffic has no light here (one in the middle of a block, for one way only)
    std::vector<JunctionSignalManual> manual; // lights whose times are the user's (the others stay automatic)
    // The posts where they stand in reality (the map generator asks for it; junction_posts.cpp): at the kerb as it runs there,
    // past the stop line, room left to walk by. Not real: as far_side and clear_poles say.
    struct Place {
        bool real = false;
        bool near_side = true;  // a post at the stop line, on the side they drive on
        int beyond = 0;         // past the crossing: 0 none, 1 on the side they drive out on (the Americas, China), 2 on the back
                                // of the opposite road's post (Britain)
        int far_lanes = 1;      // ... of the roads with so many lanes in
        int arm_lanes = 0;      // an arm over the lanes, of the roads with so many of them in (0: none)
        bool arm_far = true;    // on the post past the crossing (else on the one at the stop line)
        bool per_lane = false;  // with a head for each lane
        int both_lanes = 3;     // a one-way road with so many lanes in has a post on its other side too, and one with half as
                                // many beside a median (0: none)
        float far_most = 50.f;  // no post farther from the stop line than this: on the road's other side instead
        float gap = 0.f;        // the zebra so much further past the stop line than usual, where the corners leave room
    } place;
};
// A stretch of street inside the crossing, as the map has it: its middle line (world x / y) and half its carriageway.
struct JunctionWay {
    std::vector<float> x, y;
    float half = 3.f;
    bool oneway = false;
    bool loose = false;         // (room a vehicle needs, no street of its own)
};
struct JunctionLawn {
    float x = 0.f, y = 0.f; // world
    bool grass = false;
};
// An island as it is in reality: its outline (world x / y), raised or painted, grass or paving on top.
struct RealIsland {
    std::vector<float> x, y;
    bool raised = true, green = false;
    bool mapped = false; // drawn by somebody: it takes the place of what the streets' own widths leave there
};
// The way from one road to another through those streets (world x / y from node to node, the first and the last where
// the two roads' own middle lines come in), each stretch's half width and whether both ways share it.
struct JunctionRoute {
    std::int32_t from_spline = 0, to_spline = 0;
    std::vector<float> x, y;
    std::vector<float> half;    // of the stretch from point i to i + 1
    std::vector<char> oneway;
};
struct JunctionParams {
    int kind = 0;               // 0 crossing, 1 roundabout
    bool pedestrians = true;    // pedestrian paths round every sidewalk corner
    bool sidewalks = true;      // sidewalk corners + kerb in the mesh
    bool crossings = false;     // zebra crossing over every mouth + the pedestrian paths that cross there
    float corner_radius = 8.f;  // kerb radius at the corners (crossing), clamped to what fits
    float ring_radius = 16.f;   // roundabout: outer kerb radius
    float ring_width = 7.f;     // roundabout: carriageway width
    float flare = 6.f;          // roundabout: how far the kerb flares into each arm
    int ring_lanes = 1;         // roundabout: lanes round the ring (1..3)
    std::vector<JunctionLaneRule> lane_rules; // crossing: which incoming lane may turn where (else automatic)
    // textures picked by the user (a texture file, e.g. from a .sco / .sli of the map); empty = from the roads
    std::filesystem::path tex_road, tex_side, tex_kerb, tex_island;
    int texture_arm = 0;        // arm whose road / sidewalk textures are used
    float texture_scale = 1.f;  // multiplies the texture size taken from the .sli
    float tex_road_m = 0.f;     // metres tex_road covers each way (0: laid as the arm's own texture)
    int variant = 0;            // Regenerate: another kerb radius / ring size
    std::vector<JunctionLaneOpt> lane_opts; // per lane width / AI vehicles
    JunctionSignalParams signals;
    std::vector<float> corner_radii; // crossing: per corner (between road i and i+1 of the result), 0 = corner_radius
    // crossing: per corner (as corner_radii) its kerb as it is in reality (world x, y): from road i's left edge at its mouth to
    // road i+1's right edge at its own; empty: round. (One that does not start and end there is of another corner: left out.)
    std::vector<std::vector<std::pair<float, float>>> corner_kerbs;
    // islands as they are in reality: each cut back to where no vehicle goes (its zebras too), left out under 2 m2
    std::vector<RealIsland> real_islands;
    float ring_dx = 0.f, ring_dy = 0.f; // roundabout: its centre moved this far from where the roads meet (m)
    bool ring_at = false;       // roundabout: its centre is known (a real one): ring_x, ring_y
    float ring_x = 0.f, ring_y = 0.f;
    // the editor's own per traffic light pole (index into signals.poles): moved by hand, its kind of pole
    struct PoleOpt {
        bool moved = false;
        float x = 0.f, y = 0.f, z = 0.f; // world, when moved
        int style = 0;                   // 0 small mast, 1 whip beam, 2 gibbet beam (L), 3 head only
    };
    std::vector<PoleOpt> pole_opts;
    int drive_side = 0;        // where they drive, if no road here tells (all of them one-way): 1 on the left, else on the right
    bool dome = false;          // roundabout: a mini roundabout - the island a low dome (kerb high) cars may cross
    // Britain's marks (TSRGD 2016; the 1997 crossing regulations): where there are no lights the lesser streets give way at two
    // broken lines, with a triangle before them, and the main one has no line; at lights the walkers' way is two rows of studs
    bool british = false;
    bool hong_kong = false;     // (with british) at lights the walkers' way is yellow bars, with room for LOOK RIGHT / LEFT at each kerb
    std::vector<std::int32_t> through; // (with it) the streets that do not give way; empty: the two that go on best into each other
    bool stop_lines = true;     // a white line across the lanes coming in, where vehicles stop (before a zebra)
    bool refuges = true;        // crossing: a raised island (sidewalk + kerb) where the plate has room no car uses
    std::vector<JunctionLinkPick> link_picks; // crossing: lanes joined by hand (else automatic)
    std::vector<JunctionArmOpt> arm_opts;     // per road: its cross-section / kind corrected by hand
    int island_style = 0;       // refuges: 0 auto (raised where there is room, painted hatching where less), 1 raised, 2 painted
    float z_offset = 0.f;       // metres: the whole junction raised (+) / lowered (-) if it came out too high or low
    bool turn_islands = true;   // islands also up to the mouths: between a turn and the other lanes (channelizing islands)
    bool slip_lanes = false;    // a road with 2+ lanes in: its kerb lane only turns to the kerb side, apart from the rest
                                // (a slip lane), with an island between it and the crossing where there is room
    bool raised_crossings = false; // the zebras on a table at the kerb's height, a ramp either side (a speed table)
    bool lane_arrows = false;   // painted arrows on each lane coming in (its moves), on the road before the mouth
    bool yellow_box = false;    // a yellow criss-cross box over the middle (do not block the crossing)
    bool yellow_kerbs = false;  // the kerbs round islands and median ends painted yellow (no stopping there)
    bool median_ext = true;     // an avenue's median runs on into the junction as far as its lanes run straight
    bool lane_lines = true;     // lane lines on the plate where the lanes run on before turning (far apart roads)
    bool centre_yellow = false; // the centre line between the two ways a double yellow line (else white)
    bool give_way_marks = true; // shark's teeth where a slip lane / a roundabout's entry gives way
    bool island_frames = false; // a white frame painted round each raised island
    bool grass = false;         // grass on the medians and the roundabout's island
    bool edge_lines = false;    // a white line along the kerbs round the corners
    bool edge_yellow = false;   // the edge lines / corner zigzags yellow (no stopping there), else white
    bool corner_zigzag = false; // a zigzag along the kerbs round the corners (no stopping / parking), instead of the edge line
    bool bike_red = false;      // bike lanes red (else green)
    bool turn_guides = false;
    bool guides_yellow = false; // the turn guides yellow (else white)
    bool trees = false;         // trees on the roundabout's island, the medians, the big islands and the wide sidewalks
    bool lamps = false;         // street lamps round the corners / the roundabout   // dashed guide lines along the outside of each turn across the middle
    bool splitters = true;      // roundabout: an island between each road's way in and way out where there is room
    bool bus_no_across = true;  // an avenue with its bus lanes in the middle (a metrobus): no car turns across them
    bool bus_paint = false;     // the bus lanes' links painted red over the junction
    bool zebra_islands = false; // crossing: a road's zebra moved in to run over the islands beside it (walkers wait
                                // in their gaps) where only that road's own traffic crosses there
    // crossing: the main road (spline ids of its two roads, picked in the panel; else none): it keeps its width from
    // one mouth to the other - its kerbs run on along its edges, the corners to the side roads stay off it - and
    // its lanes go straight on from one to the other even where it bends
    std::vector<std::int32_t> main_roads;
    bool quiet = false;         // nothing in the log (a trial among many)
    // crossing: the streets' real ground inside it (a map made from real streets): the asphalt is where they run and
    // where the links need it, what lies between them a median or an island - instead of one plate from corner to corner.
    // ways_first: from the start; else only when a link of the plain crossing would leave the asphalt.
    std::vector<JunctionWay> ways;
    std::vector<JunctionRoute> routes;
    std::vector<JunctionWay> beside; // the streets beside it, at its height, that do not meet it: no sidewalk is laid over them
    bool ways_first = false;
    bool links_only = false;    // stop once the links are known (roads, links, off_road_paths; no mesh): a trial
    std::function<bool(float, float)> green_at; // is the ground there (world) grass? (an island's top)
    std::vector<JunctionLawn> lawns; // what green_at said, kept for when the crossing is edited: each island by its middle
};

// What a crossing was made from: its streets and options. Every .sco the generator writes ends with it, in lines that
// start with "#fed " (no keyword of the game: OMSI and openOMSI skip them), so the crossing can be edited again.
struct JunctionNote {
    int version = 1;
    JunctionParams prm;                    // (without green_at)
    std::vector<map::SplineInst> streets;  // of a result: as they lie on the map; as read: relative to the object, not turned
    std::vector<float> arm_ang;            // each road's way out in the result's order (rad, counterclockwise from +x)
};

struct JunctionPath {
    float x = 0.f, y = 0.f, z = 0.f; // object-local (x east, y north, z up)
    float heading_deg = 0.f;         // clockwise from +y
    float radius = 0.f;              // > 0 right turn, 0 straight
    float length = 0.f;
    float grad_start = 0.f, grad_end = 0.f; // fractions
    int typ = 0;
    float width = 3.f;
    int direction = 0; // 0 forward, 2 both ways
    int blinker = 0;   // 2 left, 3 right
    // the lanes it joins (spline id + .sli path index); 0 / -1 where it is no road's lane (round the ring)
    std::int32_t from_spline = 0, to_spline = 0;
    int from_sli = -1, to_sli = -1;
    // the same lanes as they lie on the map: a road made of several splines (a lane spline each) keys its lanes by
    // its first spline (from_spline / from_sli >= 1000), these name the lane's own spline and .sli path
    std::int32_t src_from_spline = 0, src_to_spline = 0;
    int src_from_sli = -1, src_to_sli = -1;
    int from_arm = -1;     // index into JunctionResult::arms
    int move = -1;         // crossing car link: 0 straight, 1 kerb-side turn, 2 across
    bool first = false;    // the first piece of a link (where a vehicle stops at a red light)
    int ped_arm = -1;      // a zebra crossing's leg over this arm
    int tl = -1;           // [use_traffic_light]: index of the light in the group
};

struct JunctionLaneInfo {
    int sli = -1;         // path index in the .sli (a lane of another spline of the same road: a key >= 1000)
    std::int32_t spline_id = 0; // the spline the lane is on (the road's own, or one of its lane splines)
    int src_sli = -1;     // its path index in that spline's .sli
    float lateral = 0.f;  // .sli lateral (m)
    float width = 0.f;    // .sli width
    int typ = 0;          // 0 car, 1 pedestrian, 2+ rail
    bool bus = false;     // a bus lane (cars kept off it: the map's rule / the panel)
    bool closed = false;  // a lane out whose place an extra lane in takes at the mouth: no links into it here
    bool in = false, out = false; // toward / away from the junction
};

struct JunctionSignalStage {
    std::string name;
    std::vector<int> arms;   // roads with green
    int turn_arm = -1;       // a turn arrow stage: its road (with others in `arms`: theirs too)
    float min_green = 20.f;
    float share = 0.f;       // 0..1
    float green = 0.f;       // seconds
    float start = 0.f;       // the stage's red-yellow starts here (s in the cycle)
};
struct JunctionSignalLight {
    std::string name;
    int kind = 0;            // 0 road, 1 turn arrow, 2 pedestrians, 3 the road's bus lanes
    int arm = -1;
    std::vector<std::pair<int, float>> phases; // OMSI phase (0 red, 3 red-yellow, 6 green, 9 yellow), seconds
    float green = 0.f;
    float width = 0.f;       // pedestrians: the road they cross (m)
    bool manual = false;     // its times are the user's
};
// An object the editor puts on the map with the junction (as its child): a tree or a street lamp.
struct JunctionProp {
    int kind = 0;                    // 0 tree, 1 small tree (islands), 2 street lamp
    float x = 0.f, y = 0.f, z = 0.f; // world (z: the ground it stands on)
    float heading_deg = 0.f;         // clockwise from +y (a lamp faces the road)
};
// An island of the result (world x / y round it): raised, or painted hatching.
struct JunctionIsland {
    std::vector<float> x, y;
    bool raised = false;
};
struct JunctionPole {
    int kind = 0;            // 0 road, 1 turn arrow, 2 pedestrians, 3 bus lanes (a post of its own)
    int light = 0;
    float x = 0.f, y = 0.f, z = 0.f; // world
    float heading_deg = 0.f;         // object rotation (clockwise from +y)
    int host = -1;           // its head hangs on this pole's mast (one under 3 m away): no mast of its own
    float head_h = 2.55f;    // the head's middle over the sidewalk
    int over_light = -1;     // a turn arrow hanging at the tip of this pole's beam (always a whip beam)
    int beam = 0;            // far_side: 2 on a gibbet beam, a second head of the same light at its tip over the road
    bool beam_left = false;  // that beam reaches to the left of where the head looks
    int arm = -1;            // the road it stands at (index into JunctionResult::arms): its beam reaches over it
    int place = 0;           // (JunctionSignalParams::Place) 1 at the stop line, 2 on the road's other side or its median, 3 past
                             // the crossing, 4 the same on the back of another's post (its host)
    std::vector<float> over; // the heads on its arm, so far from the post (none: no arm)
};
struct JunctionSignalPlan {
    std::vector<JunctionSignalStage> stages;
    std::vector<JunctionSignalLight> lights;
    std::vector<JunctionPole> poles;
    float cycle = 0.f;
    int dark = 0;            // streets whose light found no place for a pole: nobody sees it
    bool cycle_grew = false; // the minimum greens did not fit in cycle_max
    // two lights green at once whose movements cross, and for how long (the user's own times)
    struct Clash {
        int a = 0, b = 0;
        float seconds = 0.f;
    };
    std::vector<Clash> clashes;
};
struct JunctionCornerInfo {
    float x = 0.f, y = 0.f;   // world: the kerb's middle (a handle to drag)
    float ax = 0.f, ay = 0.f; // where the two kerb lines meet
    float radius = 0.f;       // used
    bool fillet = false;
};

struct JunctionArmInfo {
    std::int32_t spline_id = 0;
    std::vector<std::int32_t> member_ids; // the splines that make this one road (spline_id first)
    std::string sli_name;
    float road_width = 0.f;
    float sidewalk_left = 0.f, sidewalk_right = 0.f;
    int lanes_in = 0, lanes_out = 0, peds = 0;
    std::vector<std::uint8_t> moves;     // crossing: the moves each incoming lane got (kerb side first)
    std::uint8_t moves_possible = 0;     // crossing: the moves this road has at all (other roads there)
    std::vector<JunctionLaneInfo> lanes; // the .sli's paths, in .sli order
    float mouth_x = 0.f, mouth_y = 0.f, dir_x = 0.f, dir_y = 0.f; // world: the mouth's centre, outward
    float u_l = 0.f, u_r = 0.f;  // the carriageway's edges (m right of the outward direction)
    float z_l = 0.f, z_r = 0.f;  // world height of the sidewalk at those edges
    bool median = false;         // an avenue's median between its carriageways (u range, its top's height)
    float med_l = 0.f, med_r = 0.f, med_z = 0.f;
    float in_side = -1.f;        // the side (sign of u) incoming traffic keeps to
    float zebra_dep = 0.f;       // its zebra's centre this far in from the mouth (m); 0: no zebra
    float zebra_ul = 0.f, zebra_ur = 0.f, zebra_dl = 0.f, zebra_dr = 0.f; // where that meets the kerbs: u, and how far in there
    float side_l = 0.f, side_r = 0.f; // the sidewalks' outer edges (u), as read / corrected
    // crossing: every link from one of this road's lanes in (the panel's per lane "where to" window)
    struct Link {
        int from_sli = -1;
        int to_arm = -1;   // index into JunctionResult::arms
        int to_sli = -1;
        int move = 0;      // 0 straight, 1 kerb-side turn, 2 across
        bool picked = false; // from a JunctionLinkPick
    };
    std::vector<Link> links;
    std::vector<int> in_sli; // crossing: the .sli path of each incoming lane, in the order of `moves`
    std::vector<int> out_sli; // the same of each lane out, kerb side first
    float stop_dep = 0.f;     // its stop line's middle this far in from the mouth (m); 0: none
    float zebra_half = 0.f;   // half of what its zebra takes along the road
};

struct JunctionMaterial {
    std::filesystem::path sli; // texture tokens resolve from here
    std::string token;         // empty: white
    int alpha = 0;
    std::string generated;     // "zebra": the texture is drawn by write_junction_sco (no .sli token)
    std::filesystem::path file; // a texture file picked by the user (wins over sli + token)
};

struct JunctionResult {
    std::vector<JunctionLawn> lawns; // (JunctionParams::lawns, of this one)
    struct Look { float x = 0.f, y = 0.f, z = 0.f, heading_deg = 0.f, slope = 0.f; bool right = true; }; // where a walker steps off (world; faces the road; slope: up to their left), and where the cars come from
    std::vector<Look> looks; // (JunctionParams::hong_kong)
    std::string error;
    std::vector<std::string> warnings;
    o3d::WritableMesh mesh; // centred on (cx, cy, cz); materials' textures filled by write_junction_sco
    std::vector<JunctionMaterial> materials;
    // The sidewalks' outer edges, the outside to their right: write_junction_sco lets the paving run out from them, sloping
    // into the ground (it ended in an upright side, a wall wherever the ground is lower). Emptied: nothing (up in the air).
    struct OuterEdge {
        std::vector<std::array<float, 5>> p; // x y z (as the mesh) u v
        float du = 0.f;                      // u for each metre away from it
    };
    std::vector<OuterEdge> outer;
    std::vector<JunctionPath> paths;
    float cx = 0.f, cy = 0.f, cz = 0.f;
    std::vector<JunctionArmInfo> arms;
    int car_links = 0, ped_links = 0, crossings = 0, stop_lines = 0, refuges = 0;
    int painted_islands = 0, raised_crossings = 0, bike_links = 0, arrows = 0, lane_lines = 0, give_ways = 0, yellow_kerbs = 0;
    bool yellow_box = false;
    int off_road_paths = 0; // car paths whose centre line leaves the road plate (onto a sidewalk)
    std::vector<JunctionWay> off_lines; // those paths' lines
    std::vector<std::array<float, 3>> kerb_jogs; // where a kerb goes one way and at once back again (x, y from the middle, how far aside)
    // those links: from which lane to which road, and the metres they lack to keep clear of the kerb
    struct TightLink {
        int from_arm = -1, from_sli = -1, to_arm = -1, to_sli = -1;
        float lack = 0.f;
    };
    std::vector<TightLink> tight;
    int two_curve_links = 0; // links laid as a curve at each end joined by a straight (one curve ran over a kerb)
    std::vector<char> move_cross; // (arm * 3 + move) x the same: do those movements meet? (made with the signals)
    bool from_ways = false; // its asphalt follows JunctionParams::ways
    std::string ways_note;  // why it does not, or how it went (tests)
    bool right_hand = true;
    float ring_radius_used = 0.f, corner_radius_used = 0.f;
    float island_radius_used = 0.f;
    std::vector<JunctionCornerInfo> corners; // crossing: between road i and i+1
    JunctionSignalPlan signals;              // stages empty: no traffic lights
    std::vector<JunctionProp> props;         // trees / lamps to put on the map with it
    std::vector<JunctionIsland> islands;     // the islands laid on the plate
    std::shared_ptr<const JunctionNote> src; // the streets and options it was made from (null after an error)
};

// The stages / lights of a result's crossing as the params ask (build_junction calls it; the panel again when
// a slider moves, then write_junction_sco writes the new group). Sets the paths' tl.
void plan_junction_signals(JunctionResult& r, const JunctionSignalParams& sp);
// A light's greens (start, length) as its phases have them; and the phases for greens, a cycle and the changes' times.
[[nodiscard]] std::vector<std::pair<float, float>> junction_greens(const JunctionSignalLight& l, float cycle);
[[nodiscard]] std::vector<std::pair<int, float>> junction_phases(const std::vector<std::pair<float, float>>& greens, float cycle,
                                                                 float red_yellow, float yellow);
// Fills r.move_cross, unless it is there.
void junction_move_cross(JunctionResult& r);
// Fills r.signals.clashes (and r.move_cross the first time).
void junction_find_clashes(JunctionResult& r);

[[nodiscard]] JunctionResult build_junction(const std::vector<map::SplineInst>& splines,
                                            const std::filesystem::path& omsi_root, const JunctionParams& prm);

// dir/stem.sco, dir/model/stem.o3d, dir/texture/*. Empty path + err on failure.
[[nodiscard]] std::filesystem::path write_junction_sco(const JunctionResult& r, const std::filesystem::path& dir,
                                                       const std::string& stem, const std::filesystem::path& omsi_root,
                                                       std::string& err);

// The note at the end of a crossing's .sco. False: none there (not the generator's, or an older version's).
[[nodiscard]] bool read_junction_note(const std::filesystem::path& sco, const std::filesystem::path& omsi_root, JunctionNote& out);
[[nodiscard]] bool read_junction_note(std::istream& text, const std::filesystem::path& omsi_root, JunctionNote& out);
// The same lines, of a note whose streets lie on the map, for an object at x, y, z.
[[nodiscard]] std::string junction_note_text(const JunctionNote& n, float x, float y, float z, const std::filesystem::path& omsi_root);
// A note as read, for the object at (x, y, z) turned by heading_deg (clockwise): streets and options in map coordinates.
void place_junction_note(JunctionNote& n, float x, float y, float z, float heading_deg);
// Is this .sco a crossing of the generator (of any version)? Cheap: remembered per file until it changes.
[[nodiscard]] bool is_feditor_junction(const std::filesystem::path& sco);
// Lanes in that lost every way on (the turns they had are forbidden there): each gets one, in order with the lanes beside it
// so none crosses another, into a lane of its own where the street has one for each, else shared evenly. links: by arm, as
// JunctionArmInfo::links; may(arm, its lane, other arm, its lane out): is that turn allowed? rules: the arrows on the lanes,
// followed where they lead anywhere. Returns how many each arm got. (Only the map generator asks for it.)
using JunctionTurnMay = std::function<bool(int arm, int from_sli, int to_arm, int to_sli)>;
std::vector<int> join_loose_lanes(const std::vector<JunctionArmInfo>& arms, const std::vector<JunctionLaneRule>& rules, const JunctionTurnMay& may,
                                  std::vector<std::vector<JunctionArmInfo::Link>>& links);
// Every spline id in the options through `to`; what belongs to a street that comes out as 0 is dropped.
void remap_junction_ids(JunctionParams& p, const std::function<std::int32_t(std::int32_t)>& to);

} // namespace omsi::editor
