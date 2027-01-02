#include "routegen/graph.hpp"
#include "routegen/signal_looks.hpp"
#include "routegen/smooth.hpp"
#include "routegen/bend_width.hpp"

#include "omsi/logger.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <numeric>
#include <optional>
#include <queue>
#include <tuple>

namespace omsi::routegen {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kN = 65536.0;
constexpr double kTileEq = 2.0 * kPi * 6378137.0 / kN;

double lat_of_row(double yt) { return std::atan(std::sinh(kPi * (1.0 - 2.0 * yt / kN))); }

struct Uf {
    std::vector<int> p;
    explicit Uf(int n) : p(static_cast<std::size_t>(n)) { std::iota(p.begin(), p.end(), 0); }
    int find(int x) {
        while (p[static_cast<std::size_t>(x)] != x)
            x = p[static_cast<std::size_t>(x)] = p[static_cast<std::size_t>(p[static_cast<std::size_t>(x)])];
        return x;
    }
    bool join(int a, int b) {
        a = find(a);
        b = find(b);
        if (a == b) return false;
        p[static_cast<std::size_t>((std::max)(a, b))] = (std::min)(a, b);
        return true;
    }
};

std::vector<V2d> cut_line(const std::vector<V2d>& p, double from, double to);

double line_len(const std::vector<V2d>& p) {
    double l = 0;
    for (std::size_t i = 1; i < p.size(); ++i) l += len(p[i] - p[i - 1]);
    return l;
}

int rank_of(const std::string& h) {
    if (h == "motorway" || h == "motorway_link" || h == "trunk" || h == "trunk_link") return 3;
    if (h == "primary" || h == "primary_link" || h == "secondary" || h == "secondary_link") return 2;
    if (h == "tertiary" || h == "tertiary_link") return 1;
    return 0;
}

// What a street is on the ground, where the map's own word says something else: bus lanes with their own kerbs
// (a Metrobus) are mapped as service ways only buses may use, and 9 de Julio - lights, zebras, 60 km/h - as a trunk road.
std::string kind_of(const Tags& t) {
    const std::string& h = tag(t, "highway");
    if (h == "bus_guideway") return h; // (closed to the rest, as its tags say too: no Metrobus for that)
    if (h == "service") {
        const auto yes = [&](const char* k) { return tag(t, k) == "designated" || tag(t, k) == "yes"; };
        // (a terminal's own lanes are "private" as often as "no": Keleti, Budapest)
        const bool shut = tag(t, "access") == "no" || tag(t, "motor_vehicle") == "no" || tag(t, "access") == "private";
        if (tag(t, "bus") == "designated" || tag(t, "psv") == "designated" || (shut && (yes("bus") || yes("psv")))) return "busway";
    }
    if (h != "service" && (tag(t, "access") == "no" || tag(t, "motor_vehicle") == "no" || tag(t, "motorcar") == "no")) {
        const auto bus = [&](const char* k) { return tag(t, k) == "designated" || tag(t, k) == "yes"; };
        if (bus("bus") || bus("psv")) return "busway";
    }
    if (h == "trunk" || h == "trunk_link") {
        const int v = std::atoi(tag(t, "maxspeed").c_str());
        if (v > 0 && v <= 70 && tag(t, "motorroad") != "yes") return h == "trunk" ? "primary" : "primary_link";
    }
    return h;
}

// OSM's surface as RoadClass::surf
int surface_of(const Tags& t) {
    const std::string& s = tag(t, "surface");
    const auto starts = [&](const char* k) { return s.rfind(k, 0) == 0; }; // ("cobblestone:flattened", "concrete:plates")
    if (starts("sett") || starts("cobblestone") || starts("unhewn_cobblestone") || starts("paving_stones") || s == "bricks" || s == "brick") return 1;
    if (starts("concrete")) return 2;
    for (const char* k : {"unpaved", "gravel", "fine_gravel", "pebblestone", "dirt", "ground", "earth", "compacted", "sand", "mud", "grass"})
        if (s == k) return 3;
    return 0;
}

// "feditor:cycle" (apply_edits): 0 none, 1 left, 2 right, 3 both, looking along the way's nodes
int cycle_of(const Tags& t) { return (std::clamp)(std::atoi(tag(t, "feditor:cycle").c_str()), 0, 3); }
void turn_cycle(Tags& t) { // the way is looked at from its other end
    for (auto& [k, v] : t)
        if (k == "bus_bay" && (v == "left" || v == "right")) v = v == "left" ? "right" : "left";
    for (auto& [k, v] : t)
        if (k == "feditor:cycle" && (v == "1" || v == "2")) v = v == "1" ? "2" : "1";
}

// A one-way street with a bus lane the other way (Italy's "corsia preferenziale" against the traffic) has two ways to go:
// "feditor:contra" 1 says that the lane against its nodes is the bus', 2 that the one along them is.
int contra_of(const Tags& t) { return (std::clamp)(std::atoi(tag(t, "feditor:contra").c_str()), 0, 2); }
void turn_contra(Tags& t) {
    for (auto& [k, v] : t)
        if (k == "feditor:contra") v = v == "1" ? "2" : "1";
}
void open_contra(Edge& e) {
    if (!e.oneway || e.roundabout || tag(e.tags, "oneway") == "-1" || rank_of(e.highway) >= 3 || e.highway == "busway" || e.highway == "bus_guideway") return;
    const auto opposite = [&](const char* k) { return tag(e.tags, k).rfind("opposite", 0) == 0; };
    if (tag(e.tags, "oneway:bus") != "no" && tag(e.tags, "oneway:psv") != "no" && !opposite("busway") && !opposite("busway:left") &&
        !opposite("busway:right") && !opposite("busway:both"))
        return;
    e.oneway = false;
    e.tags.emplace_back("feditor:contra", "1");
}

// Which sides have none, as told (sidewalk=right, sidewalk:left=no): 1 left, 2 right, looking along the way's nodes.
int no_walk(const Tags& t) {
    const std::string &all = tag(t, "sidewalk"), &both = tag(t, "sidewalk:both"), &l = tag(t, "sidewalk:left"), &r = tag(t, "sidewalk:right");
    const auto none = [&](const std::string& own, const char* other) {
        const std::string& v = !own.empty() ? own : !both.empty() ? both : all;
        return v == "no" || v == "none" || (own.empty() && both.empty() && all == other);
    };
    return (none(l, "right") ? 1 : 0) + (none(r, "left") ? 2 : 0);
}

// Which of the n lanes of that way ("", ":forward", ":backward") is the buses' own, counted from the kerb: 1 the kerb's own.
// 0 none of them, -1 nobody made a list. Budapest: psv:lanes=yes|yes|designated|yes (the last one is to turn off),
// psv:lanes:backward=designated|yes (by the middle of the street, with the tram).
// Hong Kong: bus:lanes:conditional=designated|yes|yes @ (07:00-19:00); its paint is there all day (hours: that list).
int bus_lane_of(const Tags& t, const char* way, int n, bool left_hand, bool hours = false) {
    const auto list = [&](const char* key) {
        std::string s = tag(t, (std::string(key) + way + (hours ? ":conditional" : "")).c_str());
        if (hours) { // (of its clauses the one that gives them a lane, without when)
            std::string all, one;
            int deep = 0;
            for (const char c : s) {
                if (c == '(') ++deep;
                else if (c == ')') deep = (std::max)(0, deep - 1);
                else if (!deep && c != ' ' && c != '@') all += c;
            }
            for (std::size_t i = 0, from = 0; i <= all.size(); ++i)
                if (i == all.size() || all[i] == ';') {
                    if (one = all.substr(from, i - from), from = i + 1; one.find("designated") != std::string::npos) break;
                }
            s = one;
        }
        std::vector<std::string> v;
        for (std::size_t i = 0, from = 0; !s.empty() && i <= s.size(); ++i)
            if (i == s.size() || s[i] == '|') v.push_back(s.substr(from, i - from)), from = i + 1;
        return v;
    };
    const auto bikes = list("bicycle:lanes");
    const std::vector<std::string> shut[] = {list("access:lanes"), list("vehicle:lanes"), list("motor_vehicle:lanes")};
    int out = -1;
    for (const char* key : {"bus:lanes", "psv:lanes"}) {
        const auto v = list(key);
        if (v.empty() || n <= 0) continue;
        out = (std::max)(out, 0);
        std::vector<char> own; // from the left: is it the buses'?
        for (std::size_t i = 0; i < v.size(); ++i) {
            const bool closed = std::any_of(std::begin(shut), std::end(shut), [&](const auto& q) { return q.size() == v.size() && q[i] == "no"; });
            const bool bus = v[i] == "designated" || (v[i] == "yes" && closed);
            // (a bike lane is none of those counted)
            if (!bus && v.size() - i + own.size() > static_cast<std::size_t>(n) && bikes.size() == v.size() && bikes[i] == "designated") continue;
            own.push_back(bus);
        }
        if (!left_hand) std::reverse(own.begin(), own.end());
        if (static_cast<int>(own.size()) != n) { // (it speaks of other lanes than the street got: only what the kerb's is)
            if (own.size() > 1 && n > 1 && own.front()) return 1;
            continue;
        }
        for (int i = 0; i < n; ++i)
            if (own[static_cast<std::size_t>(i)]) return i + 1;
    }
    return out;
}

RoadClass classify(const Edge& e, bool left_hand) {
    RoadClass c;
    if (bike_path(e.tags)) {
        c.fwd = 1, c.back = 0, c.lane_dm = 25;
        c.side_l_dm = c.side_r_dm = 0;
        c.bike = true;
        return c;
    }
    c.rank = rank_of(e.highway);
    const bool link = e.highway.size() > 5 && e.highway.compare(e.highway.size() - 5, 5, "_link") == 0;
    int lanes = std::atoi(tag(e.tags, "lanes").c_str());
    double width = std::atof(tag(e.tags, "width").c_str());
    if (width < 4 || width > 40) width = 0;
    if (width == 0 && e.measured > 0) width = e.measured;
    // bike lanes: 1.5 m each way, or both ways in 2.5 m on one side of a one-way street (Buenos Aires)
    if (const int cy = cycle_of(e.tags); cy && c.rank < 3 && !link && !e.roundabout && e.highway != "busway" && e.highway != "bus_guideway") {
        const int dm = e.oneway && cy != 3 ? 25 : 15;
        c.cyc_l_dm = cy & 1 ? dm : 0;
        c.cyc_r_dm = cy & 2 ? dm : 0;
        if (width > 0) width = (std::max)(2.8, width - 0.1 * (c.cyc_l_dm + c.cyc_r_dm)); // (the rest is for the cars)
    }
    const double lw = c.rank >= 3 || e.highway == "busway" || e.highway == "bus_guideway" ? 3.5 : c.rank == 2 ? 3.2 : 3.0;
    const bool own_road = e.highway == "busway" || e.highway == "bus_guideway"; // (one lane each way unless somebody counted more: the aerial shows the avenue round it)
    if (own_road && (lanes <= 0 || lanes > 12)) lanes = e.oneway ? 1 : 2;
    if (lanes <= 0 || lanes > 12) {
        // (a one-way street is nearly always two lanes wide where somebody counted them: 74 of 85 in Buenos Aires)
        if (e.oneway) lanes = c.rank == 3 ? (link ? 1 : 3) : c.rank == 2 ? (link ? 1 : 3) : link ? 1 : 2;
        else lanes = c.rank == 2 && !link ? 4 : 2; // (an avenue)
        if (e.highway == "service" || e.highway == "living_street") lanes = e.oneway ? 1 : 2;
        const int usual = std::atoi(tag(e.tags, "feditor:lanes").c_str()); // (route_edits.cpp: tell_lanes)
        if (usual > 0) lanes = usual;
        // the aerial says how wide the asphalt is: what is over the parking strips are lanes
        if (width > 0 && c.rank < 3 && !link) {
            const double usable = width - (c.rank <= 1 && width >= 8 ? 2.0 : 0.0);
            const int seen = (std::clamp)(static_cast<int>(usable / lw + 0.15), 1, e.oneway ? 5 : 8);
            lanes = e.oneway ? seen : (std::max)(2, seen / 2 * 2);
            // (where they mostly have one each way, what is left over is where the cars park)
            if (usual == (e.oneway ? 1 : 2) && width - usual * lw <= 4.6) lanes = usual;
        }
        // the arrows painted at its end are one per lane
        if (const std::string& tl = tag(e.tags, "turn:lanes"); e.oneway && !tl.empty())
            lanes = (std::max)(lanes, (std::min)(6, 1 + static_cast<int>(std::count(tl.begin(), tl.end(), '|'))));
    }
    if (e.oneway) {
        c.fwd = (std::clamp)(lanes, 1, 6);
        c.back = 0;
    } else {
        const int lf = std::atoi(tag(e.tags, "lanes:forward").c_str()), lb = std::atoi(tag(e.tags, "lanes:backward").c_str());
        if (lf > 0 && lb > 0 && lf <= 6 && lb <= 6) c.fwd = lf, c.back = lb;
        else c.fwd = (std::clamp)((lanes + 1) / 2, 1, 5), c.back = (std::clamp)(lanes / 2, 1, 5);
    }
    const int contra = contra_of(e.tags);
    if (contra) { // (those counted are its lanes and the bus')
        const int cars = std::atoi(tag(e.tags, "lanes").c_str()) > 0 ? (std::clamp)(lanes - 1, 1, 5) : c.rank >= 2 ? 2 : 1;
        c.fwd = contra == 1 ? cars : 1, c.back = contra == 1 ? 1 : cars;
    }
    c.lane_dm = static_cast<int>(lw * 10 + 0.5);
    c.lane_dm = c.lane_dm == 28 ? 27 : c.lane_dm == 29 || c.lane_dm == 31 ? 30 : c.lane_dm == 33 ? 32 : c.lane_dm == 34 ? 35 : c.lane_dm; // (10 cm nobody sees: one .sli for all of them)
    if (e.highway == "service" && width == 0) c.lane_dm = e.oneway ? 32 : 26;
    // bus lanes painted at the kerb (its own carriageway is a street of its own, see kind_of)
    if (c.rank < 3 && e.highway != "busway" && e.highway != "bus_guideway" && !e.roundabout) {
        const auto is = [&](const char* k, const char* v) { return tag(e.tags, k) == v; };
        const auto count = [&](const char* k, const char* way) { return std::atoi(tag(e.tags, (std::string(k) + way).c_str()).c_str()) > 0; };
        const char *near_side = left_hand ? "busway:left" : "busway:right", *far_side = left_hand ? "busway:right" : "busway:left";
        const bool both = is("busway", "lane") || is("busway:both", "lane");
        // (a list says which one it is, a count alone is taken for the kerb's; the only lane of a way: only if a list says so)
        const auto bus_in = [&](const char* way, int n, bool at_kerb) {
            int told = bus_lane_of(e.tags, way, n, left_hand);
            if (told <= 0) told = (std::max)(told, bus_lane_of(e.tags, way, n, left_hand, true));
            if (told >= 0) return n > 1 || c.fwd * c.back > 0 ? told : 0;
            return n > 1 && (at_kerb || count("lanes:bus", way) || count("lanes:psv", way) || count("lanes:bus", (std::string(way) + ":conditional").c_str())) ? 1 : 0;
        };
        c.bus_f = bus_in(":forward", c.fwd, both || is(near_side, "lane"));
        if (!c.bus_f && e.oneway) c.bus_f = bus_in("", c.fwd, false);
        c.bus_b = bus_in(":backward", c.back, both || is(far_side, "lane"));
        if (contra) (contra == 1 ? c.bus_b : c.bus_f) = 1;
    }
    // parking: where the asphalt is wider than its lanes, else on quiet streets as they usually have
    const double lane_sum = (c.fwd + c.back) * lw;
    if (e.roundabout) { // (its width as measured is the ring's and part of its island's)
        if (std::atoi(tag(e.tags, "lanes").c_str()) <= 0) c.fwd = c.rank >= 2 ? 2 : 1;
        c.lane_dm = c.fwd == 1 ? 55 : 40;
        if (std::atof(tag(e.tags, "width").c_str()) >= 4) c.lane_dm = (std::clamp)(static_cast<int>(width * 10 / c.fwd), 30, 60);
    }
    const bool can_park = c.rank < 3 && !link && e.highway != "service" && !e.roundabout;
    if (can_park) {
        const int cyc = c.cyc_l_dm + c.cyc_r_dm;
        const double spare = width > 0 ? width - lane_sum : surface_of(e.tags) == 3 || e.highway == "living_street" ? 0.0 : (c.rank <= 1 ? (e.oneway && c.fwd > 1 ? 2.0 : 4.0) : 0.0) - 0.1 * cyc;
        // (one strip only: on the side without the bike lane, else where it always is)
        const bool on_right = (c.cyc_l_dm > 0) != (c.cyc_r_dm > 0) ? c.cyc_l_dm > 0 : left_hand;
        if (spare >= 3.6) c.park_l_dm = c.park_r_dm = 20;
        else if (spare >= 1.6) (on_right ? c.park_r_dm : c.park_l_dm) = 20;
        // what somebody wrote down about parking there goes first
        const auto told = [&](const char* side, int& dm) {
            for (const std::string& k : {std::string("parking:") + side, std::string("parking:both"), std::string("parking:lane:") + side, std::string("parking:lane:both")}) {
                const std::string& v = tag(e.tags, k.c_str());
                if (v.empty()) continue;
                if (v == "no" || v == "none" || v == "no_parking" || v == "no_stopping" || v == "separate") dm = 0;
                else if (v == "lane" || v == "street_side" || v == "yes" || v == "parallel") dm = 20;
                return;
            }
        };
        told("left", c.park_l_dm);
        told("right", c.park_r_dm);
        // (a rule, not a strip: Britain's yellow lines. parking:both:restriction=no_stopping, parking:condition:both=no_parking...)
        if (left_hand && c.rank < 3)
            for (const auto& [bit, side] : {std::pair{1, "left"}, std::pair{2, "right"}})
                for (const std::string& k : {std::string("parking:") + side + ":restriction", std::string("parking:both:restriction"), std::string("parking:condition:") + side, std::string("parking:condition:both"),
                                             std::string("parking:lane:") + side, std::string("parking:lane:both")})
                    if (const std::string& v = tag(e.tags, k.c_str()); !v.empty()) {
                        if (v == "no_stopping" || v == "no_parking" || v == "no_standing") c.yellow |= bit, (bit == 1 ? c.park_l_dm : c.park_r_dm) = 0;
                        break;
                    }
        if (cyc && width > 0) // (the bike lane takes the strip of its side where there is no room for both)
            for (const auto& [on, park] : {std::pair{c.cyc_l_dm, &c.park_l_dm}, std::pair{c.cyc_r_dm, &c.park_r_dm}})
                if (on && *park && lane_sum + 0.1 * (c.park_l_dm + c.park_r_dm) > width + 0.5) *park = 0;
    }
    if (c.rank == 3 && !link && e.oneway && !e.roundabout) { // a hard shoulder on the slow side, a narrow one on the other (a trunk road's roundabout has none)
        c.park_l_dm = left_hand ? 25 : 8;
        c.park_r_dm = left_hand ? 8 : 25;
    }
    const std::string& sw = tag(e.tags, "sidewalk");
    int side = c.rank == 3 || sw == "no" || sw == "none" ? 0 : c.rank == 2 ? 35 : 30;
    if (link && sw.empty()) side = 0;
    if (e.highway == "service") side = 0;
    if (sw.empty() && surface_of(e.tags) == 3) side = 0; // (a dirt road: its verge)
    c.side_l_dm = c.side_r_dm = side;
    if (const int no = no_walk(e.tags); no == 3) c.side_l_dm = c.side_r_dm = 0;
    else if (no && side > 0) (no == 1 ? c.side_l_dm : c.side_r_dm) = 3; // (an avenue's half, towards the median: its kerb)
    // as wide as somebody measured it, in half metres so that there are not many kinds of street (spotteurdu932's fork)
    for (const auto& [dm, own] : {std::pair{&c.side_l_dm, "sidewalk:left:width"}, std::pair{&c.side_r_dm, "sidewalk:right:width"}})
        if (*dm >= 10)
            for (const char* key : {own, "sidewalk:both:width", "sidewalk:width"})
                if (const double w = std::atof(tag(e.tags, key).c_str()); w >= 0.5 && w <= 10) {
                    *dm = (std::clamp)(static_cast<int>(w * 2 + 0.5) * 5, 10, 60);
                    break;
                }
    if (e.roundabout) (left_hand ? c.side_r_dm : c.side_l_dm) = (std::min)(side, 10); // (its island: a kerb)
    c.bus_lane = e.highway == "busway" || e.highway == "bus_guideway"; // (its lanes: no cars, see inst())
    if (c.bus_lane) c.park_l_dm = c.park_r_dm = c.side_l_dm = c.side_r_dm = 0;
    c.guided = e.highway == "bus_guideway";
    if (c.bus_lane && !c.guided) c.side_l_dm = c.side_r_dm = 3; // (the kerb that keeps the cars out)
    if (c.bus_f == 1) (left_hand ? c.park_l_dm : c.park_r_dm) = 0;
    if (c.bus_b == 1) (left_hand ? c.park_r_dm : c.park_l_dm) = 0;
    if (const int bay = bay_of(e.tags, left_hand); bay && c.rank < 3 && !link && !c.bus_lane && !e.roundabout) { // (a strip like the parking one, as wide as a bus; nobody parks in it)
        if (bay & 1) c.park_l_dm = 30;
        if (bay & 2) c.park_r_dm = 30;
    }
    // "feditor:avenue" (route_edits.cpp: tell_avenue): one lane each way is what the map counts, not how wide it is. Kerb to
    // kerb as much as it says: a row of parked cars on each side, what is left over makes the lanes broader.
    if (const int wide = std::atoi(tag(e.tags, "feditor:avenue").c_str()); wide > 0 && !e.oneway && !contra && c.fwd == 1 && c.back == 1 && can_park && !c.bus_lane && !c.bus_f && !c.bus_b && width == 0 && surface_of(e.tags) != 3)
        if (const int cyc = c.cyc_l_dm + c.cyc_r_dm; cyc == 0 || wide >= 120) { // (no room for both on the plain ones)
            for (int* park : {&c.park_l_dm, &c.park_r_dm}) *park = (std::max)(*park, 20);
            c.lane_dm = (std::max)(c.lane_dm, (wide - 40 - cyc) / 10 * 5);
        }
    // One lane and nobody parked is still a street a lorry gets past a stopped car in, kerb to kerb: 3 m only where somebody
    // measured it (trees over the street hide the rest of it from the aerial).
    const int broad = std::atoi(tag(e.tags, "feditor:broad").c_str()); // (kerb to kerb, decimetres; route_edits.cpp: tell_lanes)
    if (e.oneway && c.fwd == 1 && c.back == 0 && c.rank < 3 && !link && !c.bus_lane && !e.roundabout && e.highway != "service" && std::atof(tag(e.tags, "width").c_str()) <= 0)
    {
        const int cyc = c.cyc_l_dm + c.cyc_r_dm;
        // (Vicente López or Azcuénaga in Recoleta: one lane and no parking on the map, a row of parked cars and room to pass in the street)
        if (broad > 0 && c.park_l_dm + c.park_r_dm == 0) (c.cyc_l_dm > 0 || left_hand ? c.park_r_dm : c.park_l_dm) = 20;
        const int least = broad <= 0 ? 48 : cyc ? 55 : broad;
        c.lane_dm = (std::max)(c.lane_dm, least - c.park_l_dm - c.park_r_dm);
    } else if (e.oneway && c.fwd == 2 && c.back == 0 && broad >= 80 && e.highway == "residential" && width == 0 && !e.roundabout) {
        // (two lanes and no parking on the map: nobody parks there, the kerbs are where they are in the next street)
        c.lane_dm = (std::max)(c.lane_dm, (broad - c.park_l_dm - c.park_r_dm - c.cyc_l_dm - c.cyc_r_dm) / 10 * 5);
    }
    if (!c.bus_lane) c.surf = surface_of(e.tags);
    if (e.highway == "living_street" && tag(e.tags, "surface").empty()) c.surf = 1; // (people walk on it: it is paved with stones)
    return c;
}

} // namespace

double seg_dist(V2d p, V2d a, V2d b, double* t) {
    const V2d d = b - a;
    const double l2 = dot(d, d);
    const double k = l2 > 1e-12 ? (std::clamp)(dot(p - a, d) / l2, 0.0, 1.0) : 0.0;
    if (t) *t = k;
    return len(p - (a + d * k));
}

void Frame::set_origin(double lat, double lon) {
    const double r = lat * kPi / 180.0;
    xt0_ = std::floor((lon + 180.0) / 360.0 * kN);
    yt0_ = std::floor((1.0 - std::asinh(std::tan(r)) / kPi) / 2.0 * kN);
    s0_ = kTileEq * std::cos(lat_of_row(yt0_ + 0.5));
}
V2d Frame::to_plane(double lat, double lon) const {
    const double r = lat * kPi / 180.0;
    const double xt = (lon + 180.0) / 360.0 * kN, yt = (1.0 - std::asinh(std::tan(r)) / kPi) / 2.0 * kN;
    return {(xt - xt0_) * s0_, (yt0_ + 1.0 - yt) * s0_};
}
void Frame::to_latlon(V2d p, double& lat, double& lon) const {
    lon = (p.x / s0_ + xt0_) / kN * 360.0 - 180.0;
    lat = lat_of_row(yt0_ + 1.0 - p.y / s0_) * 180.0 / kPi;
}
void Frame::tile_of(V2d p, std::int32_t& gx, std::int32_t& gy, double* lx, double* ly) const {
    const double fx = std::floor(p.x / s0_), fy = std::floor(p.y / s0_);
    gx = static_cast<std::int32_t>(fx + xt0_ - 32768.0);
    gy = static_cast<std::int32_t>(fy + 32767.0 - yt0_);
    if (lx) *lx = p.x - fx * s0_;
    if (ly) *ly = p.y - fy * s0_;
}
V2d Frame::tile_origin(std::int32_t gx, std::int32_t gy) const {
    return {(gx + 32768.0 - xt0_) * s0_, (gy - 32767.0 + yt0_) * s0_};
}
V2d Frame::to_file(V2d p, std::int32_t gx, std::int32_t gy) const {
    const V2d o = tile_origin(gx, gy);
    const double u = (p.x - o.x) / s0_, v = (p.y - o.y) / s0_;
    const double lo = kTileEq * std::cos(lat_of_row(32768.0 - gy)), up = kTileEq * std::cos(lat_of_row(32767.0 - gy));
    return {u * (lo + (up - lo) * v), v * up};
}
V2d Frame::from_file(V2d f, std::int32_t gx, std::int32_t gy) const {
    const V2d o = tile_origin(gx, gy);
    const double lo = kTileEq * std::cos(lat_of_row(32768.0 - gy)), up = kTileEq * std::cos(lat_of_row(32767.0 - gy));
    const double v = f.y / up;
    return {o.x + f.x / (lo + (up - lo) * v) * s0_, o.y + v * s0_};
}
double Frame::scale(std::int32_t gy) const { return kTileEq * std::cos(lat_of_row(32767.0 - gy + 0.5)) / s0_; }

bool RoadClass::operator<(const RoadClass& o) const {
    return std::tie(fwd, back, lane_dm, park_l_dm, park_r_dm, side_l_dm, side_r_dm, rank, bus_lane, guided, bus_f, bus_b, surf, cyc_l_dm, cyc_r_dm, bike, foot, tone, walk, yellow) <
           std::tie(o.fwd, o.back, o.lane_dm, o.park_l_dm, o.park_r_dm, o.side_l_dm, o.side_r_dm, o.rank, o.bus_lane, o.guided, o.bus_f, o.bus_b, o.surf, o.cyc_l_dm, o.cyc_r_dm, o.bike, o.foot, o.tone, o.walk, o.yellow);
}
static std::string bus_mark(int at, char way) { return at <= 0 ? std::string() : std::string(1, way) + (at > 1 ? std::to_string(at) : std::string()); }
std::string RoadClass::stem() const {
    if (foot) return "paseo_w" + std::to_string(lane_dm) + (surf == 1 ? "_adoquin" : surf == 3 ? "_tierra" : "");
    if (bike) return "ciclovia_w" + std::to_string(lane_dm);
    return (guided ? "guiada_" : bus_lane ? "metrobus_" : "calle_") + std::to_string(fwd) + "_" + std::to_string(back) + "_w" + std::to_string(lane_dm) + "_e" +
           std::to_string(park_l_dm) + "_" + std::to_string(park_r_dm) + "_v" + std::to_string(side_l_dm) +
           (side_l_dm != side_r_dm ? "-" + std::to_string(side_r_dm) : "") + "_t" + std::to_string(rank) + (bus_f || bus_b ? std::string("_bus") + bus_mark(bus_f, 'i') + bus_mark(bus_b, 'v') : "") +
           (surf == 1 ? "_adoquin" : surf == 2 ? "_hormigon" : surf == 3 ? "_tierra" : "") +
           (cyc_l_dm || cyc_r_dm ? "_bici" + std::to_string(cyc_l_dm) + "_" + std::to_string(cyc_r_dm) : std::string()) +
           (yellow ? "_y" + std::to_string(yellow) : std::string()) + (tone ? "_a" + std::to_string(tone) : std::string()) + (walk ? "_p" + std::to_string(walk) : std::string());
}
std::string RoadClass::road_stem() const {
    RoadClass c = *this;
    c.side_l_dm = c.side_r_dm = c.walk = 0;
    return c.stem();
}

// Ways that are no street anyone passes through: the lanes of a car park, a house's drive, closed ones.
bool side_way(const Tags& t) {
    if (kind_of(t) != "service") return false;
    const std::string &s = tag(t, "service"), &a = tag(t, "access"), &m = tag(t, "motor_vehicle");
    // (an aisle with a name is a street with parking along it: Viale Europa in Torre del Lago, and its bus)
    return (s == "parking_aisle" && tag(t, "name").empty()) || s == "driveway" || s == "drive-through" || s == "emergency_access" || a == "private" || a == "no" || m == "private" || m == "no";
}

bool drivable(const Tags& t) {
    static const std::set<std::string> kOk = {"motorway", "motorway_link", "trunk", "trunk_link", "primary", "primary_link",
                                              "secondary", "secondary_link", "tertiary", "tertiary_link", "unclassified",
                                              "residential", "living_street", "service", "busway", "road", "bus_guideway"};
    return kOk.count(tag(t, "highway")) > 0 && tag(t, "area") != "yes";
}

bool bike_path(const Tags& t) {
    const std::string& h = tag(t, "highway");
    return (h == "cycleway" || ((h == "path" || h == "footway") && tag(t, "bicycle") == "designated")) && tag(t, "area") != "yes";
}

RoadClass classify_way(const Tags& t, bool left_hand) {
    Edge e;
    e.tags = t;
    e.highway = kind_of(t);
    const std::string &ow = tag(t, "oneway"), &j = tag(t, "junction");
    e.roundabout = j == "roundabout" || j == "circular";
    e.oneway = ow == "yes" || ow == "1" || ow == "true" || ow == "-1" || e.roundabout || (e.highway == "motorway" && ow != "no");
    if (ow == "-1") turn_cycle(e.tags);
    open_contra(e);
    return classify(e, left_hand);
}

std::vector<Edge> bike_paths(const OsmData& d, const Frame& fr, const RouteEdits& edits) {
    std::vector<Edge> out;
    if (edits.add.empty()) return out;
    std::vector<const OWay*> ways;
    for (const auto& [id, w] : d.ways)
        if (w.nodes.size() >= 2 && bike_path(w.tags) && !drivable(w.tags)) ways.push_back(&w);
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    for (const OWay* w : ways) {
        if (const auto& tn = tag(w->tags, "tunnel"); !tn.empty() && tn != "no") continue;
        Edge e;
        const auto flush = [&] {
            if (e.pts.size() >= 2 && line_len(e.pts) > 4) {
                e.way = e.way_a = e.way_b = w->id;
                e.tags = w->tags;
                e.name = tag(w->tags, "name");
                e.highway = "cycleway";
                e.cls = classify(e, false);
                e.pts = smooth_line(e.pts, nullptr, nullptr);
                e.length = line_len(e.pts);
                out.push_back(std::move(e));
            }
            e = Edge{};
        };
        for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i) {
            const auto a = d.nodes.find(w->nodes[i]), b = d.nodes.find(w->nodes[i + 1]);
            if (a == d.nodes.end() || b == d.nodes.end() || !edits.add.count(edit_seg(w->nodes[i], w->nodes[i + 1]))) {
                flush();
                continue;
            }
            if (e.pts.empty()) e.osm.push_back(w->nodes[i]), e.pts.push_back(fr.to_plane(a->second.lat, a->second.lon));
            e.osm.push_back(w->nodes[i + 1]), e.pts.push_back(fr.to_plane(b->second.lat, b->second.lon));
        }
        flush();
    }
    return out;
}

std::vector<Edge> promenades(const OsmData& d, const Frame& fr) {
    std::vector<Edge> out;
    std::vector<const OWay*> ways;
    const auto shut = [](const Tags& t) {
        for (const char* k : {"tunnel", "bridge", "covered", "area", "indoor"})
            if (const auto& v = tag(t, k); !v.empty() && v != "no") return true;
        return std::atoi(tag(t, "layer").c_str()) != 0;
    };
    for (const auto& [id, w] : d.ways)
        if (w.nodes.size() >= 2 && w.nodes.front() != w.nodes.back() && !shut(w.tags) && !drivable(w.tags) && (tag(w.tags, "highway") == "pedestrian" || bike_path(w.tags))) ways.push_back(&w);
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return std::pair(!(tag(a->tags, "highway") == "pedestrian"), a->id) < std::pair(!(tag(b->tags, "highway") == "pedestrian"), b->id); });
    std::set<std::pair<int, int>> near_foot; // by 20 m
    const auto at = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / 20)), static_cast<int>(std::floor(p.y / 20))}; };
    for (const OWay* w : ways) {
        Edge e;
        for (const auto n : w->nodes)
            if (const auto it = d.nodes.find(n); it != d.nodes.end()) e.osm.push_back(n), e.pts.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (e.pts.size() < 2 || line_len(e.pts) < 12) continue;
        const bool foot = tag(w->tags, "highway") == "pedestrian";
        int in = 0, all = 0;
        for (std::size_t i = 0; i + 1 < e.pts.size(); ++i) {
            const V2d v = e.pts[i + 1] - e.pts[i];
            const int k = (std::max)(1, static_cast<int>(len(v) / 10));
            for (int q = 0; q <= k; ++q) {
                const auto c = at(e.pts[i] + v * (static_cast<double>(q) / k));
                if (foot)
                    for (int a = -2; a <= 2; ++a)
                        for (int b = -2; b <= 2; ++b) near_foot.insert({c.first + a, c.second + b});
                else ++all, in += static_cast<int>(near_foot.count(c));
            }
        }
        if (!foot && in * 2 < all) continue;
        e.way = e.way_a = e.way_b = w->id;
        e.tags = w->tags;
        e.name = tag(w->tags, "name");
        e.highway = foot ? "pedestrian" : "cycleway";
        if (foot) {
            const double wide = std::atof(tag(w->tags, "width").c_str());
            const int surf = surface_of(w->tags);
            e.cls = RoadClass{};
            e.cls.fwd = 1, e.cls.back = 0, e.cls.side_l_dm = e.cls.side_r_dm = 0;
            e.cls.bike = e.cls.foot = true;
            e.cls.lane_dm = static_cast<int>(std::lround((std::clamp)(wide > 0 ? wide : 7.0, 2.5, 14.0) * 2)) * 5;
            e.cls.surf = surf == 1 || surf == 3 ? surf : 2;
        } else {
            e.cls = classify(e, false);
        }
        e.pts = smooth_line(e.pts, nullptr, nullptr);
        e.length = line_len(e.pts);
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<Island> traffic_islands(const OsmData& d, const Frame& fr) {
    struct Part {
        std::vector<std::int64_t> n; // anticlockwise, not closed
        double area = 0;
        bool green = false;
    };
    const auto place = [&](std::int64_t n) {
        const auto& q = d.nodes.at(n);
        return fr.to_plane(q.lat, q.lon);
    };
    std::vector<std::pair<std::int64_t, Part>> parts;
    for (const auto& [id, w] : d.ways) {
        if (tag(w.tags, "area:highway") != "traffic_island" && tag(w.tags, "traffic_calming") != "island") continue;
        if (w.nodes.size() < 4 || w.nodes.front() != w.nodes.back()) continue;
        if (std::any_of(w.nodes.begin(), w.nodes.end(), [&](std::int64_t n) { return !d.nodes.count(n); })) continue;
        Part p;
        p.n.assign(w.nodes.begin(), w.nodes.end() - 1);
        for (std::size_t i = 0; i < p.n.size(); ++i) p.area += 0.5 * cross(place(p.n[i]), place(p.n[(i + 1) % p.n.size()]));
        if (p.area < 0) std::reverse(p.n.begin(), p.n.end()), p.area = -p.area;
        p.green = tag(w.tags, "landuse") == "grass" || tag(w.tags, "surface") == "grass";
        parts.push_back({id, std::move(p)});
    }
    std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    // those with a side in common: that side goes, one outline is left
    std::map<std::pair<std::int64_t, std::int64_t>, std::size_t> side;
    std::vector<std::size_t> of(parts.size());
    for (std::size_t i = 0; i < of.size(); ++i) of[i] = i;
    const auto root = [&](std::size_t i) {
        while (of[i] != i) i = of[i];
        return i;
    };
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& n = parts[i].second.n;
        for (std::size_t k = 0; k < n.size(); ++k) {
            const auto a = n[k], b = n[(k + 1) % n.size()];
            side[{a, b}] = i;
            if (const auto it = side.find({b, a}); it != side.end())
                if (const auto x = root(i), y = root(it->second); x != y) of[(std::max)(x, y)] = (std::min)(x, y);
        }
    }
    std::vector<Island> out;
    for (std::size_t r = 0; r < parts.size(); ++r) {
        if (root(r) != r) continue;
        std::vector<std::size_t> in;
        std::map<std::int64_t, std::int64_t> next;
        double all = 0, green = 0;
        bool plain = true;
        for (std::size_t i = r; i < parts.size(); ++i) {
            if (root(i) != r) continue;
            const auto& p = parts[i].second;
            in.push_back(i), all += p.area, green += p.green ? p.area : 0;
            for (std::size_t k = 0; k < p.n.size(); ++k) {
                const auto a = p.n[k], b = p.n[(k + 1) % p.n.size()];
                if (const auto it = side.find({b, a}); it != side.end() && root(it->second) == r) continue;
                plain &= next.emplace(a, b).second;
            }
        }
        std::vector<std::int64_t> loop;
        if (plain && !next.empty()) {
            auto n = next.begin()->first;
            do {
                loop.push_back(n);
                const auto it = next.find(n);
                if (it == next.end()) break;
                n = it->second;
            } while (n != loop.front() && loop.size() <= next.size());
            plain = loop.size() == next.size() && n == loop.front();
        }
        const auto put = [&](const std::vector<std::int64_t>& n, double area, bool grass) {
            if (area < 2 || n.size() < 3) return;
            Island q;
            for (const auto k : n) q.rim.push_back(place(k));
            q.green = grass;
            out.push_back(std::move(q));
        };
        if (plain) put(loop, all, green > 0.5 * all);
        else // (a hole in it, or two that only touch: as they are drawn)
            for (const auto i : in) put(parts[i].second.n, parts[i].second.area, parts[i].second.green);
    }
    return out;
}

std::vector<std::vector<V2d>> ground_rails(const OsmData& d, const Frame& fr, int& laid) {
    std::vector<std::pair<bool, std::vector<V2d>>> v; // (a yard's?)
    for (const auto& [id, w] : d.ways) {
        const auto &rw = tag(w.tags, "railway"), &s = tag(w.tags, "service");
        if ((rw != "rail" && rw != "light_rail") || !tag(w.tags, "tunnel").empty() || std::atoi(tag(w.tags, "layer").c_str()) != 0) continue;
        std::vector<V2d> p;
        for (const auto n : w.nodes)
            if (const auto it = d.nodes.find(n); it != d.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
        const auto& br = tag(w.tags, "bridge");
        if (p.size() >= 2) v.push_back({s == "yard" || s == "spur" || (!br.empty() && br != "no"), std::move(p)});
    }
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return std::tie(a.first, a.second[0].x, a.second[0].y) < std::tie(b.first, b.second[0].x, b.second[0].y); });
    laid = 0;
    std::vector<std::vector<V2d>> out;
    for (auto& [yard, p] : v) laid += !yard, out.push_back(std::move(p));
    return out;
}

std::vector<Edge> rail_paths(const OsmData& d, const Frame& fr, const std::function<bool(V2d)>& wanted, const std::set<std::pair<std::int64_t, std::int64_t>>& mine, const std::function<bool(const OWay&)>& keep, const std::function<bool(const OWay&)>& by_platform) {
    std::vector<const OWay*> ways;
    const auto set = [](const Tags& t, const char* k) { return !tag(t, k).empty() && tag(t, k) != "no"; };
    for (const auto& [id, w] : d.ways) {
        const auto &r = tag(w.tags, "railway"), &s = tag(w.tags, "service");
        if (w.nodes.size() < 2 || (r != "rail" && r != "light_rail" && r != "tram" && r != "narrow_gauge" && r != "monorail" && r != "subway")) continue;
        // (a tram's yard track in a street is its way round at the end of the line, or into the depot; a railway's own yard
        // is left out, but for the tracks at the platforms: a terminus has nothing else)
        if (r != "tram" && (s == "yard" || s == "spur") && !(by_platform && by_platform(w))) continue;
        if ((set(w.tags, "tunnel") && !(r == "monorail" && tag(w.tags, "tunnel") == "building_passage")) || ((set(w.tags, "bridge") || std::atoi(tag(w.tags, "layer").c_str()) != 0) && !(keep && keep(w)))) continue;
        ways.push_back(&w);
    }
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    struct Run {
        std::vector<std::int64_t> n;
        const OWay* w;
    };
    std::vector<Run> runs;
    for (const OWay* w : ways) runs.push_back({w->nodes, w});
    std::unordered_map<std::int64_t, std::vector<std::size_t>> at;
    for (std::size_t i = 0; i < runs.size(); ++i) at[runs[i].n.front()].push_back(i), at[runs[i].n.back()].push_back(i);
    std::vector<std::int64_t> joints;
    for (const auto& [n, v] : at)
        if (v.size() == 2 && v[0] != v[1]) joints.push_back(n);
    std::sort(joints.begin(), joints.end());
    for (const auto n : joints) {
        auto& v = at[n];
        const auto i = v[0], j = v[1];
        if (i == j || tag(runs[i].w->tags, "railway") != tag(runs[j].w->tags, "railway")) continue;
        auto &a = runs[i].n, &b = runs[j].n;
        if (a.empty() || b.empty()) continue;
        if (a.back() != n) std::reverse(a.begin(), a.end());
        if (b.front() != n) std::reverse(b.begin(), b.end());
        if (a.back() != n || b.front() != n) continue;
        a.insert(a.end(), b.begin() + 1, b.end());
        for (auto& q : at[a.back()])
            if (q == j) q = i;
        b.clear();
    }
    std::vector<Edge> out;
    for (const auto& r : runs) {
        Edge e;
        const auto flush = [&] {
            if (e.pts.size() >= 2 && line_len(e.pts) > 8) {
                e.way = e.way_a = e.way_b = r.w->id;
                e.tags = r.w->tags;
                e.highway = "railway";
                e.cls = RoadClass{};
                e.cls.bike = true; // (none of its measures as a street's)
                e.pts = smooth_line(e.pts, nullptr, nullptr);
                e.length = line_len(e.pts);
                e.lift = {0.06, 0.06}; // (in short pieces, its rails that much over the ground)
                out.push_back(std::move(e));
            }
            e = Edge{};
        };
        for (const auto n : r.n) {
            const auto it = d.nodes.find(n);
            if (it == d.nodes.end()) {
                flush();
                continue;
            }
            const V2d p = fr.to_plane(it->second.lat, it->second.lon);
            if (!mine.empty() && !e.osm.empty() && mine.count(edit_seg(e.osm.back(), n))) flush();
            if (!e.pts.empty() && !wanted(p) && !wanted(e.pts.back()) && !wanted((p + e.pts.back()) * 0.5)) flush();
            e.osm.push_back(n), e.pts.push_back(p);
        }
        flush();
    }
    return out;
}

void join_switches(std::vector<Edge>& tracks, std::size_t first) {
    const auto kind = [](const Edge& e) -> const std::string& { return tag(e.tags, "railway"); };
    for (std::size_t i = first; i < tracks.size(); ++i) {
        auto& e = tracks[i];
        if (kind(e) == "monorail" || e.pts.size() < 2) continue;
        for (const bool back : {false, true}) {
            auto& p = e.pts;
            const double all = line_len(p), tail = (std::min)(20.0, all * 0.45);
            if (all < 12) break;
            if (!back) std::reverse(p.begin(), p.end()); // (its end is the one that is looked at)
            const V2d end = p.back();
            double least = 2.0;
            V2d on, way;
            bool meets = false;
            for (std::size_t j = 0; j < tracks.size(); ++j) {
                const auto& o = tracks[j];
                if (kind(o) != kind(e) || o.pts.size() < 2) continue;
                const double l = line_len(o.pts);
                double s = 0;
                for (std::size_t k = 1; k < o.pts.size(); ++k) {
                    const V2d a = o.pts[k - 1], d = o.pts[k] - a;
                    const double dl = len(d);
                    if (dl < 1e-6) continue;
                    const double t = (std::clamp)(dot(end - a, d) / (dl * dl), 0.0, 1.0), gap = len(end - a - d * t), at = s + t * dl;
                    s += dl;
                    if (gap >= least || (j == i && at > l - 40)) continue; // (a loop comes back to itself, farther on)
                    least = gap, on = a + d * t, way = d * (1.0 / dl);
                    meets = at > 3 && at < l - 3; // (end on end: they meet already)
                }
            }
            if (meets) {
                double run = 0;
                std::size_t k = p.size() - 1;
                while (k > 0 && run + len(p[k] - p[k - 1]) < tail) run += len(p[k] - p[k - 1]), --k;
                if (k > 0) {
                    const V2d u = norm(p[k - 1] - p[k]), from = p[k] + u * (tail - run);
                    const V2d in = u * -1.0;
                    if (dot(way, in) < 0) way = way * -1.0;
                    if (dot(way, in) > 0.85) { // (no switch leaves at more than 30 degrees: the two cross)
                        const double l = len(on - from);
                        p.resize(k);
                        for (int q = 0; q <= 10; ++q) {
                            const double t = q / 10.0, t2 = t * t, t3 = t2 * t;
                            p.push_back(from * (2 * t3 - 3 * t2 + 1) + in * (l * (t3 - 2 * t2 + t)) + on * (3 * t2 - 2 * t3) + way * (l * (t3 - t2)));
                        }
                    }
                }
            }
            if (!back) std::reverse(p.begin(), p.end());
        }
        e.length = line_len(e.pts);
    }
}

// A relation drawn once for both directions sends its line against the one-way streets half of the time. Such a stretch
// goes by the shortest way a bus may take from where it begins to where it ends (a whole line drawn backwards is turned).
static std::vector<std::int64_t> keep_to_one_ways(const OsmData& d, std::vector<std::int64_t> v) {
    if (v.size() < 3) return v;
    const auto spot = [&](std::int64_t id, V2d& p) {
        const auto i = d.nodes.find(id);
        if (i == d.nodes.end()) return false;
        p = V2d{i->second.lon * std::cos(i->second.lat * 0.017453292519943295), i->second.lat} * 111195.0;
        return true;
    };
    std::set<std::int64_t> mine(v.begin(), v.end());
    struct Step {
        std::int64_t to;
        double l;
    };
    std::unordered_map<std::int64_t, std::vector<Step>> go;
    std::set<std::pair<std::int64_t, std::int64_t>> yes, no; // steps of the line's streets a bus may take, may not
    const auto look = [&](const OWay& w, bool all) { // all: every street's steps, else those of the line's own
        if (!all && std::none_of(w.nodes.begin(), w.nodes.end(), [&](std::int64_t n) { return mine.count(n) > 0; })) return;
        if (!drivable(w.tags)) return;
        const std::string &ow = tag(w.tags, "oneway"), &j = tag(w.tags, "junction"), &hw = tag(w.tags, "highway"), &ac = tag(w.tags, "access");
        const bool ring = j == "roundabout" || j == "circular";
        const bool one = ow == "yes" || ow == "1" || ow == "true" || ow == "-1" || ring || (hw == "motorway" && ow != "no");
        bool bus = tag(w.tags, "oneway:bus") == "no" || tag(w.tags, "oneway:psv") == "no";
        for (const char* k : {"busway", "busway:left", "busway:right", "busway:both"}) bus = bus || tag(w.tags, k).rfind("opposite", 0) == 0;
        const bool fwd = ow != "-1" || bus, back = !one || ow == "-1" || (bus && !ring);
        const bool shut = (ac == "no" || ac == "private") && tag(w.tags, "bus").empty() && tag(w.tags, "psv").empty();
        const double dear = hw == "service" || shut ? 4.0 : 1.0;
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            const auto a = w.nodes[i], b = w.nodes[i + 1];
            if (!all) {
                if (mine.count(a) && mine.count(b)) (fwd ? yes : no).insert({a, b}), (back ? yes : no).insert({b, a});
                continue;
            }
            V2d pa, pb;
            if (!spot(a, pa) || !spot(b, pb)) continue;
            const double l = len(pb - pa) * dear;
            if (fwd) go[a].push_back({b, l});
            if (back) go[b].push_back({a, l});
        }
    };
    for (const auto& [id, w] : d.ways) look(w, false);
    const auto wrong = [&](std::size_t i) { const std::pair k(v[i], v[i + 1]); return no.count(k) > 0 && !yes.count(k); };
    {
        double with = 0, against = 0;
        for (std::size_t i = 0; i + 1 < v.size(); ++i) {
            V2d a, b;
            if (!spot(v[i], a) || !spot(v[i + 1], b)) continue;
            if (wrong(i)) against += len(b - a);
            else if (const std::pair k(v[i + 1], v[i]); no.count(k) && !yes.count(k)) with += len(b - a);
        }
        if (against < 1) return v;
        if (against > 200 && against > with * 3) std::reverse(v.begin(), v.end());
    }
    for (const auto& [id, w] : d.ways) look(w, true);
    std::vector<std::int64_t> out{v[0]};
    for (std::size_t i = 0; i + 1 < v.size();) {
        if (!wrong(i)) {
            out.push_back(v[++i]);
            continue;
        }
        std::size_t e = i + 1;
        double own = 0;
        for (std::size_t k = i, clear = 0; k + 1 < v.size() && clear < 4; ++k) // (a few steps the right way between two of them are the same stretch)
            if (wrong(k)) e = k + 1, clear = 0;
            else ++clear;
        for (std::size_t k = i; k < e; ++k)
            if (V2d a, b; spot(v[k], a) && spot(v[k + 1], b)) own += len(b - a);
        // the shortest way there; not back over the street it came by
        std::unordered_map<std::int64_t, std::pair<double, std::int64_t>> got{{v[i], {0.0, 0}}};
        std::set<std::pair<double, std::int64_t>> open{{0.0, v[i]}};
        const double most = own * 4 + 600;
        while (!open.empty()) {
            const auto [c, n] = *open.begin();
            open.erase(open.begin());
            if (n == v[e] || c > most) break;
            const auto o = go.find(n);
            if (o == go.end()) continue;
            for (const auto& s : o->second) {
                if (n == v[i] && out.size() > 1 && s.to == out[out.size() - 2]) continue;
                const auto g = got.find(s.to);
                if (g != got.end() && g->second.first <= c + s.l) continue;
                if (g != got.end()) open.erase({g->second.first, s.to});
                got[s.to] = {c + s.l, n};
                open.insert({c + s.l, s.to});
            }
        }
        if (const auto g = got.find(v[e]); g != got.end() && g->second.first <= most) {
            std::vector<std::int64_t> leg;
            for (std::int64_t n = v[e]; n != v[i]; n = got.at(n).second) leg.push_back(n);
            out.insert(out.end(), leg.rbegin(), leg.rend());
        } else {
            out.insert(out.end(), v.begin() + static_cast<std::ptrdiff_t>(i) + 1, v.begin() + static_cast<std::ptrdiff_t>(e) + 1);
        }
        i = e;
    }
    return out;
}

bool rail_route(const ORelation& r) {
    const auto& k = tag(r.tags, "route");
    return k == "train" || k == "railway" || k == "light_rail" || k == "subway" || k == "tram" || k == "monorail";
}

static bool rail_way(const Tags& t) {
    const auto& k = tag(t, "railway");
    return k == "rail" || k == "light_rail" || k == "subway" || k == "tram" || k == "narrow_gauge" || k == "monorail";
}

std::vector<std::int64_t> rail_nodes(const OsmData& d, const LineVariant& v, std::vector<std::string>* stations) {
    const auto it = d.rels.find(v.osm_id);
    if (it == d.rels.end()) return {};
    auto n = route_nodes(d, it->second, true);
    if (n.size() < 2) return {};
    std::vector<V2d> at;
    std::vector<double> run{0.0};
    double k = 0;
    const auto plane = [&](double la, double lo) { return V2d{lo * k, la} * 111195.0; };
    std::erase_if(n, [&](std::int64_t id) { return !d.nodes.count(id); });
    if (n.size() < 2) return {};
    k = std::cos(d.nodes.at(n[0]).lat * 0.017453292519943295);
    for (const auto id : n) at.push_back(plane(d.nodes.at(id).lat, d.nodes.at(id).lon));
    for (std::size_t i = 1; i < at.size(); ++i) run.push_back(run.back() + len(at[i] - at[i - 1]));
    const std::string a = plain_text(v.cut_from), b = plain_text(v.cut_to);
    std::vector<std::pair<std::size_t, std::string>> seen; // where it passes each station: on a ring, more than once
    for (const auto& m : it->second.members) {
        if (m.role.rfind("stop", 0) != 0 && m.role.rfind("platform", 0) != 0) continue;
        V2d p{};
        std::string name;
        if (m.type == 'n') {
            const auto q = d.nodes.find(m.ref);
            if (q == d.nodes.end()) continue;
            p = plane(q->second.lat, q->second.lon), name = tag(q->second.tags, "name");
        } else if (m.type == 'w') {
            const auto w = d.ways.find(m.ref);
            if (w == d.ways.end()) continue;
            double c = 0;
            for (const auto id : w->second.nodes)
                if (const auto q = d.nodes.find(id); q != d.nodes.end()) p = p + plane(q->second.lat, q->second.lon), c += 1;
            if (c == 0) continue;
            p = p * (1 / c), name = tag(w->second.tags, "name");
        }
        if (name.empty()) continue;
        for (std::size_t i = 0; i < at.size();) { // (the nearest point of each time it comes within 150 m)
            if (len(at[i] - p) > 150) {
                ++i;
                continue;
            }
            std::size_t best = i;
            for (; i < at.size() && len(at[i] - p) <= 150; ++i)
                if (len(at[i] - p) < len(at[best] - p)) best = i;
            seen.push_back({best, name});
        }
    }
    std::sort(seen.begin(), seen.end());
    if (stations)
        for (const auto& [i, name] : seen)
            if (std::find(stations->begin(), stations->end(), name) == stations->end()) stations->push_back(name);
    std::vector<std::size_t> from, to;
    if (a.empty()) from.push_back(0);
    if (b.empty()) to.push_back(n.size() - 1);
    for (const auto& [i, name] : seen) {
        const std::string s = plain_text(name);
        if (!a.empty() && s.find(a) != std::string::npos) from.push_back(i);
        if (!b.empty() && s.find(b) != std::string::npos) to.push_back(i);
    }
    std::pair<std::size_t, std::size_t> cut{0, 0};
    double least = 1e18;
    for (const auto i : from)
        for (const auto j : to)
            if (i < j && run[j] - run[i] > 300 && run[j] - run[i] < least) least = run[j] - run[i], cut = {i, j};
    if (least > 1e17) return {};
    // (past the station's own point, where its platforms go on)
    if (!a.empty())
        for (double back = 0; cut.first > 0 && back < 250; --cut.first) back += run[cut.first] - run[cut.first - 1];
    if (!b.empty())
        for (double on = 0; cut.second + 1 < n.size() && on < 250; ++cut.second) on += run[cut.second + 1] - run[cut.second];
    std::vector<std::int64_t> out(n.begin() + static_cast<std::ptrdiff_t>(cut.first), n.begin() + static_cast<std::ptrdiff_t>(cut.second) + 1);
    if (v.turned) std::reverse(out.begin(), out.end());
    return out;
}

std::vector<std::int64_t> route_nodes(const OsmData& d, const ORelation& r, bool rail) {
    std::vector<const OWay*> ways;
    for (const auto& m : r.members) {
        if (m.type != 'w' || m.role.rfind("platform", 0) == 0 || m.role.rfind("stop", 0) == 0) continue;
        const auto it = d.ways.find(m.ref);
        if (it == d.ways.end() || it->second.nodes.size() < 2 || !(rail ? rail_way(it->second.tags) : drivable(it->second.tags))) continue;
        ways.push_back(&it->second);
    }
    // Some relations list their streets in no order at all: the line drawn along them went back and forth over the city.
    // Then they are strung together here, each time the one that begins where the last one ended (or the nearest).
    if (ways.size() > 3) {
        const auto meet = [](const OWay* a, const OWay* b) {
            for (const auto n : {b->nodes.front(), b->nodes.back()})
                if (std::find(a->nodes.begin(), a->nodes.end(), n) != a->nodes.end()) return true;
            for (const auto n : {a->nodes.front(), a->nodes.back()})
                if (std::find(b->nodes.begin(), b->nodes.end(), n) != b->nodes.end()) return true;
            return false;
        };
        std::size_t gaps = 0;
        for (std::size_t i = 1; i < ways.size(); ++i) gaps += !meet(ways[i - 1], ways[i]);
        if (gaps > 4 && gaps * 5 > ways.size()) {
            const auto at = [&](std::int64_t id) {
                const auto i = d.nodes.find(id);
                return i == d.nodes.end() ? V2d{1e9, 1e9} : V2d{i->second.lon * std::cos(i->second.lat * 0.017453292519943295), i->second.lat} * 111195.0;
            };
            std::map<std::int64_t, int> uses;
            for (const auto* w : ways) ++uses[w->nodes.front()], ++uses[w->nodes.back()];
            std::vector<const OWay*> left = ways, chain;
            std::size_t first = 0;
            for (std::size_t i = 0; i < left.size(); ++i)
                if (uses[left[i]->nodes.front()] == 1 || uses[left[i]->nodes.back()] == 1) {
                    first = i;
                    break;
                }
            chain.push_back(left[first]);
            std::int64_t end = uses[left[first]->nodes.back()] == 1 && uses[left[first]->nodes.front()] > 1 ? left[first]->nodes.front() : left[first]->nodes.back();
            left.erase(left.begin() + static_cast<std::ptrdiff_t>(first));
            while (!left.empty()) {
                const V2d p = at(end);
                double best = 1e18;
                std::size_t k = 0;
                bool back = false;
                for (std::size_t i = 0; i < left.size(); ++i)
                    for (const bool b : {false, true}) {
                        const double q = len(at(b ? left[i]->nodes.back() : left[i]->nodes.front()) - p) + (b && tag(left[i]->tags, "oneway") == "yes" ? 60 : 0);
                        if (q < best) best = q, k = i, back = b;
                    }
                if (best > 1500) break; // (the rest is another branch)
                end = back ? left[k]->nodes.front() : left[k]->nodes.back();
                chain.push_back(left[k]);
                left.erase(left.begin() + static_cast<std::ptrdiff_t>(k));
            }
            if (chain.size() * 2 > ways.size()) ways = std::move(chain);
        }
    }
    std::vector<std::int64_t> out;
    auto touches = [](const OWay* w, std::int64_t n) { return std::find(w->nodes.begin(), w->nodes.end(), n) != w->nodes.end(); };
    for (std::size_t i = 0; i < ways.size(); ++i) {
        std::vector<std::int64_t> n = ways[i]->nodes;
        const bool loop = n.front() == n.back();
        const std::string& ow = tag(ways[i]->tags, "oneway");
        const bool one = ow == "yes" || ow == "1" || tag(ways[i]->tags, "junction") == "roundabout";
        if (loop) {
            // a roundabout as one closed way: from where the route comes in to where it goes out
            std::size_t in = 0;
            if (!out.empty()) {
                const auto it = std::find(n.begin(), n.end(), out.back());
                if (it != n.end()) in = static_cast<std::size_t>(it - n.begin());
            }
            n.pop_back();
            std::rotate(n.begin(), n.begin() + static_cast<std::ptrdiff_t>(in % n.size()), n.end());
            if (i + 1 < ways.size())
                for (std::size_t k = 1; k < n.size(); ++k)
                    if (ways[i + 1]->nodes.front() == n[k] || ways[i + 1]->nodes.back() == n[k]) {
                        n.resize(k + 1);
                        break;
                    }
        } else if (!out.empty()) {
            if (n.back() == out.back()) std::reverse(n.begin(), n.end());
            else if (n.front() != out.back() && !one && i + 1 < ways.size() && touches(ways[i + 1], n.front()))
                std::reverse(n.begin(), n.end());
            else if (n.front() != out.back()) {
                // it joins in the middle of the way (a roundabout split elsewhere)
                const auto it = std::find(n.begin(), n.end(), out.back());
                if (it != n.end()) n.erase(n.begin(), it);
            }
        } else if (i + 1 < ways.size() && !touches(ways[i + 1], n.back()) && touches(ways[i + 1], n.front())) {
            std::reverse(n.begin(), n.end());
        }
        if (!out.empty() && !n.empty() && n.front() != out.back()) {
            // the last way may have run past the point where this one leaves it
            for (std::size_t k = out.size(); k-- > 1 && out.size() - k < 60;)
                if (out[k] == n.front()) {
                    out.resize(k + 1);
                    break;
                }
        }
        for (const auto id : n)
            if (out.empty() || out.back() != id) out.push_back(id);
    }
    return keep_to_one_ways(d, std::move(out));
}

// A roundabout: the streets of one ring. Mapped as a polygon of a dozen corners; made the circle it is, its streets'
// ends moved onto it.
struct Ring {
    std::vector<std::size_t> edges;
    std::set<std::int64_t> nodes; // where something joins it, or its streets change
    V2d c;
    double r = 0;
    bool round = false;
};
// a street that ends in a small loop where one turns round
static bool turning_loop(const std::vector<V2d>& p) {
    double l = 0, a = 0;
    for (std::size_t i = 1; i < p.size(); ++i) l += len(p[i] - p[i - 1]), a += 0.5 * cross(p[i - 1] - p[0], p[i] - p[0]);
    return p.size() >= 4 && len(p.front() - p.back()) < 0.1 && l > 15 && l < 110 && 4 * kPi * std::fabs(a) > 0.66 * l * l;
}
// Two streets side by side (the two sides of an avenue, the service road along an underpass) are often drawn from one
// and the same node, fanning out over the first metres. On the ground each starts at the street that crosses there, in
// its own place: that is where it is made to start.
static void start_beside(std::vector<Edge>& edges) {
    struct Arm {
        int e;
        bool b;
        std::vector<V2d> p; // from the node outwards
    };
    std::unordered_map<std::int64_t, std::vector<Arm>> at;
    for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
        const auto& e = edges[static_cast<std::size_t>(i)];
        if (e.roundabout || e.pts.size() < 2 || e.osm.front() == e.osm.back()) continue;
        at[e.osm.front()].push_back({i, false, e.pts});
        at[e.osm.back()].push_back({i, true, {e.pts.rbegin(), e.pts.rend()}});
    }
    const auto dir_at = [](const std::vector<V2d>& p, std::size_t k, double run) { // from its point k on, over `run` metres
        V2d q = p[k];
        double l = 0;
        for (std::size_t i = k + 1; i < p.size() && l < run; ++i) l += len(p[i] - p[i - 1]), q = p[i];
        return norm(q - p[k]);
    };
    for (const auto& [node, arms] : at) {
        if (arms.size() < 3) continue;
        for (std::size_t i = 0; i < arms.size(); ++i) {
            const Arm& a = arms[i];
            const V2d o = a.p[0];
            double run = 0;
            for (std::size_t k = 1; k + 1 < a.p.size() && run < 45; ++k) {
                run += len(a.p[k] - a.p[k - 1]);
                if (run > 45 || run < 3) continue;
                const V2d d1 = norm(a.p[k] - o), d2 = dir_at(a.p, k, 12);
                const double turn = std::acos(std::clamp(dot(d1, d2), -1.0, 1.0)) * 180 / kPi, off = cross(d2, a.p[k] - o);
                if (turn < 4 || turn > 65 || std::fabs(off) < 1.5 || std::fabs(off) > 25) continue;
                // what it runs beside
                bool beside = false, aside = false; // (aside: a service road along a street)
                for (std::size_t j = 0; j < arms.size(); ++j) {
                    if (j == i) continue;
                    const bool lane = edges[static_cast<std::size_t>(a.e)].highway == "service" && edges[static_cast<std::size_t>(arms[j].e)].highway != "service";
                    double l = 0;
                    for (std::size_t m = 1; m < arms[j].p.size() && l < 90; ++m) {
                        const V2d u = norm(arms[j].p[m] - arms[j].p[m - 1]);
                        l += len(arms[j].p[m] - arms[j].p[m - 1]);
                        if (dot(u, d2) > 0.978 && seg_dist(a.p[k] + d2 * 4.0, arms[j].p[m - 1], arms[j].p[m]) < std::fabs(off) * 2 + 6) beside = true, aside |= lane;
                    }
                }
                if (!beside) continue;
                // (a street of both ways that comes straight through under the same name is no half of an avenue: where it bends
                // is its own. Ravensworth Road, Nottingham, ran beside Hazel Street past its bend and was begun 17 m aside)
                const auto& me = edges[static_cast<std::size_t>(a.e)];
                bool through = false;
                for (std::size_t j = 0; j < arms.size() && !me.oneway && !me.name.empty(); ++j) {
                    const auto& o2 = edges[static_cast<std::size_t>(arms[j].e)];
                    through |= j != i && !o2.oneway && o2.name == me.name && dot(d1, dir_at(arms[j].p, 0, 10)) < -0.97;
                }
                if (through) break;
                // the street it starts at: on its own side, or the one across carried on
                double best = 0;
                V2d x;
                for (std::size_t j = 0; j < arms.size(); ++j) {
                    if (j == i) continue;
                    V2d g = dir_at(arms[j].p, 0, 10);
                    const double s = cross(d2, g);
                    if (std::fabs(s) < 0.75) continue;
                    const bool mine = (s > 0) == (off > 0);
                    // (a service road that swings out of an avenue where nothing crosses over to it: as it is drawn. Begun beside it,
                    // 11 m off, one had to turn square twice to get in)
                    if (!mine && std::fabs(off) > (aside ? 6 : 12)) continue;
                    if (!mine) g = g * -1.0;
                    const double t = off / cross(d2, g); // along it from the node: as far aside as the street is
                    if (t <= 0 || t > 40 || (mine && t > line_len(arms[j].p) * 0.6)) continue;
                    const V2d q = o + g * t;
                    if (const double w = std::fabs(s) + (mine ? 1 : 0); w > best && dot(a.p[k] - q, d2) > 1) best = w, x = q;
                }
                if (best == 0) continue;
                auto& e = edges[static_cast<std::size_t>(a.e)];
                std::vector<V2d> p = e.pts; // (its other end may have been moved already)
                if (a.b) std::reverse(p.begin(), p.end());
                std::size_t n = 1;
                while (n < p.size() && len(p[n] - a.p[k]) > 0.01) ++n;
                if (n + 1 >= p.size()) break;
                p.erase(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(n));
                p.insert(p.begin(), x);
                if (a.b) std::reverse(p.begin(), p.end());
                e.pts = std::move(p);
                break;
            }
        }
    }
}

// A street that comes back to where it left with no ground between its two sides (the way round a yard or a few parked
// cars): one stretch of street down the middle, as far as the loop went.
static void close_narrow_loops(std::vector<Edge>& edges, bool left_hand) {
    int n = 0;
    for (auto& e : edges) {
        if (e.roundabout || e.on_route || e.bridge || e.tunnel || e.osm.size() < 4 || e.osm.front() != e.osm.back() || e.pts.size() != e.osm.size()) continue;
        double l = 0, a = 0;
        std::size_t top = 1;
        for (std::size_t i = 1; i < e.pts.size(); ++i) {
            l += len(e.pts[i] - e.pts[i - 1]), a += 0.5 * cross(e.pts[i - 1] - e.pts[0], e.pts[i] - e.pts[0]);
            if (len(e.pts[i] - e.pts[0]) > len(e.pts[top] - e.pts[0])) top = i;
        }
        if (l < 1 || 2 * std::fabs(a) / l >= 2 * classify(e, left_hand).road_half()) continue;
        std::vector<V2d> p{e.pts[0]};
        for (std::size_t i = 1; i < top; ++i) { // halfway over to the other side
            double best = 1e18;
            V2d q = e.pts[i];
            for (std::size_t k = top + 1; k < e.pts.size(); ++k) {
                double t = 0;
                if (const double d = seg_dist(e.pts[i], e.pts[k - 1], e.pts[k], &t); d < best) best = d, q = e.pts[k - 1] + (e.pts[k] - e.pts[k - 1]) * t;
            }
            p.push_back((e.pts[i] + q) * 0.5);
        }
        p.push_back(e.pts[top]);
        e.osm.resize(top + 1);
        e.pts = std::move(p);
        ++n;
    }
    if (n) log::info("routegen: " + std::to_string(n) + " loops narrower than their street made one stretch of it");
}

// A ramp or a viaduct along a street of another level, drawn so close that its edge lies on that street's outer lane: moved
// over beside it (two metres at most, its ends stay). One that really runs over the other is left as it is.
// "placement": the way is drawn along one of its lanes, not along the middle of its carriageway (a lane more before a
// crossing, on one side only). How far to the right of it that middle is, in metres.
static double middle_aside(const Edge& e, bool left_hand) {
    if (e.roundabout || contra_of(e.tags) || tag(e.tags, "oneway") == "-1") return 0;
    const auto read = [&](const char* k, double& x) { // in lanes, from the left side of those it speaks of
        const std::string& v = tag(e.tags, k);
        const auto c = v.find(':');
        const int n = c == std::string::npos ? 0 : std::atoi(v.c_str() + c + 1);
        if (n < 1) return false;
        const std::string w = v.substr(0, c);
        x = w == "left_of" ? n - 1.0 : w == "middle_of" ? n - 0.5 : w == "right_of" ? n : -1.0;
        return x >= 0;
    };
    const double f = e.cls.fwd, b = e.cls.back;
    double x = 0, a = 0;
    if (e.oneway) {
        if (!read("placement", x) || x > f) return 0;
        a = f * 0.5 - x;
    } else if (read("placement:forward", x) && x <= f) {
        a = left_hand ? (f + b) * 0.5 - x : (f - b) * 0.5 - x;
    } else if (read("placement:backward", x) && x <= b) {
        a = left_hand ? x - (f + b) * 0.5 : (f - b) * 0.5 + x;
    } else {
        return 0;
    }
    const auto& c = e.cls;
    return (std::clamp)(a * 0.1 * c.lane_dm - 0.05 * (c.park_l_dm + c.cyc_l_dm - c.park_r_dm - c.cyc_r_dm), -7.0, 7.0);
}

// A street of both ways whose width is only the usual one of an avenue (classify): where something says otherwise it gives way.
static bool wide_avenue(const Edge& e) { return !e.oneway && e.cls.fwd == 1 && e.cls.back == 1 && !tag(e.tags, "feditor:avenue").empty(); }

// Every street onto the middle of its carriageway. At a crossing it comes in where it really does; where it only runs on
// into another one the two meet halfway.
// Where a mapped island reaches into it - widths are assumed, and few draw a way right to the metre - it gives way: first
// the parking strip on that side, then up to 2.5 m of its place.
static void put_in_place(Network& net, const std::vector<Island>& isles) {
    std::vector<double> off;
    bool any = false;
    for (const auto& e : net.edges) off.push_back(e.pts.size() < 2 ? 0.0 : middle_aside(e, net.left_hand)), any |= std::fabs(off.back()) > 0.05;
    std::vector<std::array<double, 2>> at(off.size()); // at its two ends
    for (std::size_t i = 0; i < off.size(); ++i) at[i] = {off[i], off[i]};
    int aside = 0;
    std::map<std::pair<int, int>, std::vector<std::size_t>> grid;
    std::vector<std::size_t> large_isles; // bbox too big to fill cell by cell
    const auto cell = [](double v) { return static_cast<int>(std::floor(v / 40.0)); };
    for (std::size_t k = 0; k < isles.size(); ++k) {
        if (isles[k].rim.empty()) continue;
        V2d lo = isles[k].rim[0], hi = lo;
        for (const V2d q : isles[k].rim) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        // Filling every 40 m cell of the bbox is quadratic in its side: one
        // stray rim node 100 km away meant millions of entries. Huge islands
        // go on a short list checked at every query instead.
        const double cells = (std::floor((hi.x + 12) / 40.0) - std::floor((lo.x - 12) / 40.0) + 1) *
                             (std::floor((hi.y + 12) / 40.0) - std::floor((lo.y - 12) / 40.0) + 1);
        if (!std::isfinite(cells) || cells > 10000) {
            large_isles.push_back(k);
            continue;
        }
        for (int x = cell(lo.x - 12); x <= cell(hi.x + 12); ++x)
            for (int y = cell(lo.y - 12); y <= cell(hi.y + 12); ++y) grid[{x, y}].push_back(k);
    }
    std::map<std::int64_t, int> meets;
    for (const auto& e : net.edges) ++meets[e.osm.front()], ++meets[e.osm.back()];
    for (std::size_t i = 0; i < off.size() && !isles.empty(); ++i) {
        auto& e = net.edges[i];
        const double all = e.pts.size() < 2 ? 0 : line_len(e.pts);
        if (e.roundabout || e.layer != 0 || all < 4) continue;
        // (a short one from crossing to crossing: moved, the two end up on top of each other)
        const bool stays = all < 50 && meets[e.osm.front()] > 2 && meets[e.osm.back()] > 2;
        constexpr double kMost = 2.5;
        struct Hit {
            double s, push; // push > 0: to the right
        };
        std::vector<Hit> hits;
        int seen = 0;
        const double skip = (std::min)(6.0, all * 0.3); // (inside the crossing everything lies on everything)
        const auto look = [&] {
        hits.clear(), seen = 0;
        double s0 = 0, next = skip;
        for (std::size_t k = 1; k < e.pts.size(); ++k) {
            const V2d d = norm(e.pts[k] - e.pts[k - 1]), r = right_of(d);
            const double l = len(e.pts[k] - e.pts[k - 1]);
            for (; next < s0 + l && next <= all - skip; next += 2.0) {
                ++seen;
                const V2d p = e.pts[k - 1] + d * (next - s0);
                const auto g = grid.find({cell(p.x), cell(p.y)});
                if (g == grid.end() && large_isles.empty()) continue;
                const double hr = e.cls.road_half();
                double right = 0, left = 0;
                std::vector<std::size_t> cand;
                if (g != grid.end()) cand = g->second;
                cand.insert(cand.end(), large_isles.begin(), large_isles.end());
                for (const auto q : cand) {
                    double u0 = 1e9, u1 = -1e9; // the island across the street here, from its middle
                    const auto& rim = isles[q].rim;
                    for (std::size_t a = 0; a < rim.size(); ++a) {
                        const V2d x = rim[a] - p, y = rim[(a + 1) % rim.size()] - p;
                        const double xa = dot(x, d), ya = dot(y, d);
                        if ((xa > 0) == (ya > 0)) continue;
                        const double u = dot(x, r) + (dot(y, r) - dot(x, r)) * xa / (xa - ya) - off[i];
                        u0 = (std::min)(u0, u), u1 = (std::max)(u1, u);
                    }
                    if (u1 < u0 || std::fabs(u0 + u1) < 0.8 * hr) continue; // (in its very middle: for walkers half way over)
                    if (u0 + u1 < 0) right = (std::max)(right, u1 + hr + 0.3);
                    else left = (std::max)(left, hr - u0 + 0.3);
                }
                // (so far in it is no matter of a metre or two)
                if (right > kMost + 2.0) right = 0;
                if (left > kMost + 2.0) left = 0;
                if (right > 0.1 || left > 0.1) hits.push_back({next, right > 0 && left > 0 ? (right - left) * 0.5 : right > 0 ? right : -left});
            }
            s0 += l;
        }
        };
        look();
        // (made broad because nobody had measured it: the island beside it did. As narrow as it is drawn, in its place)
        const bool told = !tag(e.tags, "feditor:broad").empty(), avenue = wide_avenue(e);
        if ((avenue || (e.oneway && e.cls.back == 0 && (e.cls.fwd == 1 || (told && e.cls.fwd == 2 && e.cls.lane_dm > 32)))) && e.cls.rank < 3 && !e.cls.bus_lane && e.highway != "service" && std::atof(tag(e.tags, "width").c_str()) <= 0 &&
            !hits.empty() && (all < 50 || hits.size() * 3 >= static_cast<std::size_t>(seen))) {
            if (avenue ? e.cls.rank >= 2 : told && e.cls.fwd == 1) e.cls.park_l_dm = e.cls.park_r_dm = 0;
            e.cls.lane_dm = (std::min)(e.cls.lane_dm, e.cls.rank >= 2 ? 32 : 30);
            look();
        }
        if (hits.empty() || stays) continue;
        double mid = 0, end[2] = {0, 0};
        const auto more = [](double& a, double b) {
            if (std::fabs(b) > std::fabs(a)) a = b;
        };
        if (hits.size() * 3 >= static_cast<std::size_t>(seen)) { // it runs along the street
            for (const auto& h : hits) more(mid, h.push);
            const bool on_left = mid > 0;
            int& park = on_left ? e.cls.park_l_dm : e.cls.park_r_dm;
            if (park > 0 && std::fabs(mid) > 0.2) { // nobody parks beside it; the lanes stay where they are
                const double w = 0.1 * park;
                park = 0;
                off[i] += on_left ? w * 0.5 : -w * 0.5;
                mid = on_left ? (std::max)(0.0, mid - w) : (std::min)(0.0, mid + w);
            }
        } else { // only by one of its ends
            for (const auto& h : hits)
                if (h.s < 35 || all - h.s < 35) more(end[h.s > all * 0.5], h.push);
        }
        off[i] += (std::clamp)(mid, -kMost, kMost);
        at[i] = {off[i] + (std::clamp)(end[0], -kMost, kMost), off[i] + (std::clamp)(end[1], -kMost, kMost)};
        any = true, ++aside;
    }
    if (!any) return;
    std::map<std::int64_t, std::vector<std::pair<std::size_t, bool>>> ends;
    for (std::size_t i = 0; i < net.edges.size(); ++i) ends[net.edges[i].osm.front()].push_back({i, false}), ends[net.edges[i].osm.back()].push_back({i, true});
    std::vector<std::array<std::optional<V2d>, 2>> meet(off.size());
    for (const auto& [n, v] : ends) {
        if (std::any_of(v.begin(), v.end(), [&](const auto& q) { return net.edges[q.first].roundabout; })) {
            for (const auto& [i, b] : v) at[i][b] = 0;
            continue;
        }
        if (v.size() != 2 || v[0].first == v[1].first) continue;
        const auto [i, bi] = v[0];
        const auto [j, bj] = v[1];
        const auto &p = net.edges[i].pts, &q = net.edges[j].pts;
        if (p.size() < 2 || q.size() < 2) continue;
        const double s = bi != bj ? 1.0 : -1.0, m = (at[i][bi] + s * at[j][bj]) * 0.5;
        at[i][bi] = m, at[j][bj] = s * m;
        if (std::fabs(m) < 0.01) continue;
        const V2d d = bi ? norm(p.back() - p[p.size() - 2]) : norm(p[1] - p[0]), x = (bi ? p.back() : p.front()) + right_of(d) * m;
        meet[i][bi] = x, meet[j][bj] = x; // (the very same point, or there is a gap)
    }
    int moved = 0;
    for (std::size_t i = 0; i < off.size(); ++i) {
        auto& p = net.edges[i].pts;
        if (p.size() < 2 || (std::max)({std::fabs(off[i]), std::fabs(at[i][0]), std::fabs(at[i][1])}) < 0.05) continue;
        const double all = line_len(p), T = (std::min)(25.0, all * 0.5);
        if (all < 0.1) continue;
        std::vector<V2d> v{p.front()};
        std::vector<double> s{0.0};
        for (std::size_t k = 1; k < p.size(); ++k) {
            const double l = len(p[k] - p[k - 1]);
            if (l < 1e-6) continue;
            const int n = (std::max)(1, static_cast<int>(std::ceil(l / 4.0)));
            for (int q = 1; q <= n; ++q) v.push_back(p[k - 1] + (p[k] - p[k - 1]) * (static_cast<double>(q) / n)), s.push_back(s.back() + l / n);
        }
        const auto fade = [&](double x) {
            const double t = (std::clamp)(x / T, 0.0, 1.0);
            return 1 - t * t * (3 - 2 * t);
        };
        std::vector<V2d> out;
        for (std::size_t k = 0; k < v.size(); ++k) {
            const V2d d = norm(v[(std::min)(k + 1, v.size() - 1)] - v[k > 0 ? k - 1 : 0]);
            out.push_back(v[k] + right_of(d) * (off[i] + (at[i][0] - off[i]) * fade(s[k]) + (at[i][1] - off[i]) * fade(all - s[k])));
        }
        if (meet[i][0]) out.front() = *meet[i][0];
        if (meet[i][1]) out.back() = *meet[i][1];
        p = std::move(out);
        net.edges[i].length = line_len(p);
        ++moved;
    }
    log::info("routegen: " + std::to_string(moved) + " streets put on the middle of their lanes (placement), " + std::to_string(aside) + " of them clear of a mapped island");
}

static void ramps_aside(Network& net) {
    constexpr double kCell = 40.0, kMost = 1.8, kEnds = 25.0;
    struct Seg {
        std::size_t e;
        V2d a, b;
    };
    std::map<std::pair<int, int>, std::vector<Seg>> grid;
    const auto cell = [](double x) { return static_cast<int>(std::floor(x / kCell)); };
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const auto& p = net.edges[i].pts;
        for (std::size_t k = 1; k < p.size(); ++k) {
            // Walk the segment instead of filling its whole bounding box
            // (quadratic in the side: one stray node meant millions of Seg
            // records). Queries reach at most road_half+15 m, so the 3x3
            // cells round a sample every 20 m always cover the query cell.
            const double l = len(p[k] - p[k - 1]);
            if (!std::isfinite(l)) continue;
            const int n = (std::max)(1, static_cast<int>(std::ceil(l / 20.0)));
            std::set<std::pair<int, int>> done;
            for (int q = 0; q <= n; ++q) {
                const V2d at = p[k - 1] + (p[k] - p[k - 1]) * (static_cast<double>(q) / n);
                for (int x = cell(at.x) - 1; x <= cell(at.x) + 1; ++x)
                    for (int y = cell(at.y) - 1; y <= cell(at.y) + 1; ++y)
                        if (done.insert({x, y}).second) grid[{x, y}].push_back({i, p[k - 1], p[k]});
            }
        }
    }
    int moved = 0;
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        auto& e = net.edges[i];
        const double all = line_len(e.pts), he = e.cls.road_half();
        if (e.layer == 0 || e.pts.size() < 2 || all < 2 * kEnds + 10) continue;
        std::vector<V2d> v{e.pts.front()}; // its points, and more of them in between
        std::vector<double> at{0.0};
        for (std::size_t k = 1; k < e.pts.size(); ++k) {
            const V2d a = e.pts[k - 1], b = e.pts[k];
            const double l = len(b - a);
            const int n = (std::max)(1, static_cast<int>(std::ceil(l / 5.0)));
            for (int q = 1; q <= n; ++q) v.push_back(a + (b - a) * (static_cast<double>(q) / n)), at.push_back(at.back() + l / n);
        }
        const std::size_t n = v.size();
        std::vector<V2d> dir(n);
        for (std::size_t k = 0; k < n; ++k) dir[k] = norm(v[(std::min)(k + 1, n - 1)] - v[k > 0 ? k - 1 : 0]);
        // how far each of the streets beside it reaches onto it, at each of those points: + from its right, - from its left
        std::map<std::size_t, std::vector<double>> on;
        std::set<std::size_t> under;
        double room_r = kMost, room_l = kMost; // (beside the other half of the same viaduct: no further than up to it)
        for (std::size_t k = 0; k < n; ++k) {
            std::map<std::size_t, std::pair<double, V2d>> beside; // street -> how far, where
            const double reach = he + 15.0;
            for (int x = cell(v[k].x - reach); x <= cell(v[k].x + reach); ++x)
                for (int y = cell(v[k].y - reach); y <= cell(v[k].y + reach); ++y) {
                    const auto it = grid.find({x, y});
                    if (it == grid.end()) continue;
                    for (const auto& s : it->second) {
                        const auto& f = net.edges[s.e];
                        if (s.e == i) continue;
                        const V2d d = s.b - s.a;
                        const double l = len(d);
                        if (l < 1e-6 || std::fabs(dot(d, dir[k])) < 0.95 * l) continue;
                        const double t = dot(v[k] - s.a, d) / (l * l);
                        if (t < -0.01 || t > 1.01) continue; // (past its end)
                        const V2d p = s.a + d * t;
                        const double g = len(p - v[k]);
                        if (const auto [o, fresh] = beside.try_emplace(s.e, g, p); !fresh && g < o->second.first) o->second = {g, p};
                    }
                }
            for (const auto& [j, o] : beside) {
                const auto& f = net.edges[j];
                const double lack = he + f.cls.road_half() + 0.2 - o.first;
                const bool right = dot(o.second - v[k], right_of(dir[k])) > 0;
                if (f.layer == e.layer) {
                    double& room = right ? room_r : room_l;
                    room = (std::clamp)(-lack, 0.0, room);
                    continue;
                }
                if (lack <= 0.2) continue;
                // (where the two part or meet they lie on each other as they should)
                const bool meet = e.osm.front() == f.osm.front() || e.osm.front() == f.osm.back() || e.osm.back() == f.osm.front() || e.osm.back() == f.osm.back();
                if (meet || lack > 2.4) {
                    under.insert(j);
                    continue;
                }
                auto& w = on.try_emplace(j, n, 0.0).first->second;
                w[k] = right ? lack : -lack;
            }
        }
        std::vector<double> r(n, 0.0), l(n, 0.0), by(n, 0.0);
        for (const auto& [j, w] : on)
            if (!under.count(j))
                for (std::size_t k = 0; k < n; ++k) r[k] = (std::max)(r[k], w[k]), l[k] = (std::max)(l[k], -w[k]);
        double most = 0;
        for (std::size_t k = 0; k < n; ++k) {
            by[k] = r[k] > 0 && l[k] > 0 ? (l[k] - r[k]) * 0.5 : l[k] - r[k]; // (+ to its right; between two: in the middle)
            by[k] = (std::clamp)(by[k], -room_l, room_r);
            most = (std::max)(most, std::fabs(by[k]));
        }
        if (most < 0.3) continue;
        // over and back little by little: as much as the most of it within reach, less with the distance
        std::vector<double> soft(n, 0.0);
        for (std::size_t k = 0; k < n; ++k) {
            double up = 0, down = 0;
            for (std::size_t q = 0; q < n; ++q) {
                const double fade = 1.0 - std::fabs(at[q] - at[k]) / kEnds;
                if (fade <= 0) continue;
                const double s = fade * fade * (3 - 2 * fade);
                up = (std::max)(up, by[q] * s), down = (std::min)(down, by[q] * s);
            }
            const double end = (std::clamp)((std::min)(at[k], all - at[k]) / kEnds, 0.0, 1.0);
            soft[k] = (up + down) * end * end * (3 - 2 * end);
        }
        for (std::size_t k = 1; k + 1 < n; ++k) v[k] = v[k] + right_of(dir[k]) * soft[k];
        e.pts = std::move(v);
        e.length = line_len(e.pts);
        ++moved;
    }
    if (moved) log::info("routegen: " + std::to_string(moved) + " ramps and viaducts moved off the street beside them");
}

static std::vector<Ring> find_rings(std::vector<Edge>& edges, bool left_hand) {
    std::vector<Ring> out;
    for (auto& e : edges) {
        if (e.roundabout || e.bridge || e.tunnel || !turning_loop(e.pts)) continue;
        double a = 0;
        for (std::size_t i = 1; i < e.pts.size(); ++i) a += cross(e.pts[i - 1] - e.pts[0], e.pts[i] - e.pts[0]);
        if (!e.oneway && (a < 0) != left_hand) {
            if (e.on_route) continue; // (a line may go round it the other way)
            std::reverse(e.osm.begin(), e.osm.end());
            std::reverse(e.pts.begin(), e.pts.end());
        }
        e.roundabout = e.oneway = true;
        V2d m{};
        for (std::size_t i = 1; i < e.pts.size(); ++i) m = m + e.pts[i];
        m = m * (1.0 / static_cast<double>(e.pts.size() - 1));
        const double r = line_len(e.pts) / (2 * kPi);
        const V2d c = e.pts[0] + norm(m - e.pts[0]) * r, s = e.pts[0] - c;
        double turn = 0;
        for (std::size_t i = 1; i < e.pts.size(); ++i) turn += std::atan2(cross(e.pts[i - 1] - m, e.pts[i] - m), dot(e.pts[i - 1] - m, e.pts[i] - m));
        const double a0 = std::atan2(s.y, s.x);
        for (std::size_t i = 0, n = e.pts.size() - 1; i <= n; ++i) {
            const double t = a0 + (turn < 0 ? -2 : 2) * kPi * static_cast<double>(i) / static_cast<double>(n);
            e.pts[i] = c + V2d{std::cos(t), std::sin(t)} * r;
        }
    }
    std::vector<int> of(edges.size(), -1);
    for (std::size_t i = 0; i < edges.size(); ++i) {
        if (!edges[i].roundabout || of[i] >= 0) continue;
        Ring g;
        std::vector<std::size_t> todo{i};
        of[i] = static_cast<int>(out.size());
        while (!todo.empty()) {
            const std::size_t k = todo.back();
            todo.pop_back();
            g.edges.push_back(k);
            for (const auto n : {edges[k].osm.front(), edges[k].osm.back()}) {
                if (!g.nodes.insert(n).second) continue;
                for (std::size_t j = 0; j < edges.size(); ++j)
                    if (edges[j].roundabout && of[j] < 0 && (edges[j].osm.front() == n || edges[j].osm.back() == n)) of[j] = of[i], todo.push_back(j);
            }
        }
        // the circle through its points
        V2d m{};
        double w = 0;
        // (drawn along one of its lanes - placement=middle_of:1, the one outside - it is not where its carriageway's middle is:
        // moved in or out by as much, or its island came out two metres too wide all round)
        double aside = 0, whole = 0;
        for (const auto k : g.edges) {
            const RoadClass rc = classify(edges[k], left_hand);
            const double l = line_len(edges[k].pts), right = (rc.fwd * 0.5 - lane_drawn(edges[k].tags, rc.fwd)) * 0.1 * rc.lane_dm;
            aside += l * (left_hand ? right : -right), whole += l;
            for (const auto& p : edges[k].pts) m = m + p, w += 1;
        }
        m = m * (1.0 / w);
        if (aside = whole > 0 ? aside / whole : 0; std::fabs(aside) > 0.05) {
            const auto in = [&](V2d p) { return len(p - m) > 2 * std::fabs(aside) + 1 ? p - norm(p - m) * aside : p; };
            for (const auto k : g.edges)
                for (auto& p : edges[k].pts) p = in(p);
            for (auto& e : edges) {
                if (e.roundabout || e.pts.size() < 2) continue;
                if (g.nodes.count(e.osm.front())) e.pts.front() = in(e.pts.front());
                if (g.nodes.count(e.osm.back())) e.pts.back() = in(e.pts.back());
            }
        }
        m = {}, w = 0;
        for (const auto k : g.edges)
            for (const auto& p : edges[k].pts) m = m + p, w += 1;
        m = m * (1.0 / w);
        double xx = 0, xy = 0, yy = 0, xz = 0, yz = 0;
        for (const auto k : g.edges)
            for (const auto& p : edges[k].pts) {
                const V2d q = p - m;
                const double z = dot(q, q);
                xx += q.x * q.x, xy += q.x * q.y, yy += q.y * q.y, xz += q.x * z, yz += q.y * z;
            }
        g.c = m;
        if (const double det = xx * yy - xy * xy; det > 1e-3) g.c = m + V2d{(xz * yy - yz * xy) / det * 0.5, (yz * xx - xz * xy) / det * 0.5};
        double lo = 1e9, hi = 0, sum = 0, turn = 0;
        for (const auto k : g.edges)
            for (std::size_t j = 0; j < edges[k].pts.size(); ++j) {
                const V2d q = edges[k].pts[j] - g.c;
                const double d = len(q);
                lo = (std::min)(lo, d), hi = (std::max)(hi, d), sum += d;
                if (j) {
                    const V2d b = edges[k].pts[j - 1] - g.c;
                    turn += std::atan2(cross(b, q), dot(b, q));
                }
            }
        g.r = sum / w;
        g.round = g.r >= 3 && g.r < 120 && std::fabs(std::fabs(turn) - 2 * kPi) < 0.2 && hi - lo < (std::max)(1.6, 0.16 * g.r);
        if (!g.round) {
            g.c = m, g.r = 0;
            for (const auto k : g.edges)
                for (const auto& p : edges[k].pts) g.r = (std::max)(g.r, len(p - m));
        } else {
            const auto onto = [&](V2d p) { return g.c + norm(p - g.c) * g.r; };
            for (const auto k : g.edges) {
                auto& e = edges[k];
                double sw = 0;
                for (std::size_t j = 1; j < e.pts.size(); ++j) {
                    const V2d a = e.pts[j - 1] - g.c, b = e.pts[j] - g.c;
                    sw += std::atan2(cross(a, b), dot(a, b));
                }
                const V2d s = e.pts.front() - g.c;
                const double a0 = std::atan2(s.y, s.x);
                const int n = (std::max)(static_cast<int>(e.osm.size()) - 1, static_cast<int>(std::ceil(std::fabs(sw) * g.r / 2.0)));
                std::vector<V2d> v;
                for (int j = 0; j <= n; ++j) v.push_back(g.c + V2d{std::cos(a0 + sw * j / n), std::sin(a0 + sw * j / n)} * g.r);
                e.pts = std::move(v);
            }
            for (auto& e : edges) {
                if (e.roundabout) continue;
                if (g.nodes.count(e.osm.front())) e.pts.front() = onto(e.pts.front());
                if (g.nodes.count(e.osm.back())) e.pts.back() = onto(e.pts.back());
            }
        }
        out.push_back(std::move(g));
    }
    return out;
}

// An avenue's two halves, a bus road between them, a service road beside: where another street runs along close by, the
// sidewalk between the two is the median that is really there - half of it each - instead of lying on the other's lanes.
// Where one of them is on another level (a bridge that comes down between the two streets beside it, as in Grays), a
// sidewalk stays as wide as there is room for it and its parapet.
static void fit_sidewalks(Network& net) {
    // one lane for both ways, somebody counted: laid as two, it gives way where there is no room (Middlesbrough's St Aidans
    // Drive lay 1.5 m into the street behind its fence)
    const auto single = [](const Edge& e) { return !e.oneway && e.cls.rank == 0 && e.cls.fwd + e.cls.back == 2 && tag(e.tags, "lanes") == "1"; };

    constexpr double kCell = 30;
    std::map<std::pair<int, int>, std::vector<std::pair<int, int>>> grid; // -> (edge, stretch)
    const auto cell = [&](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / kCell)), static_cast<int>(std::floor(p.y / kCell))}; };
    for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
        const auto& p = net.edges[static_cast<std::size_t>(i)].pts;
        for (int k = 1; k < static_cast<int>(p.size()); ++k) {
            const V2d a = p[static_cast<std::size_t>(k - 1)], b = p[static_cast<std::size_t>(k)];
            const int n = static_cast<int>(len(b - a) / (kCell * 0.5)) + 1;
            for (int j = 0; j <= n; ++j) {
                auto& v = grid[cell(a + (b - a) * (static_cast<double>(j) / n))];
                if (v.empty() || v.back() != std::pair{i, k}) v.push_back({i, k});
            }
        }
    }
    std::vector<std::pair<int, int>> fit(net.edges.size());
    std::vector<double> tight(net.edges.size(), 0.0); // how much of its width another street's asphalt takes
    for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
        const auto& e = net.edges[static_cast<std::size_t>(i)];
        fit[static_cast<std::size_t>(i)] = {e.cls.side_l_dm, e.cls.side_r_dm};
        std::vector<double> gap[2], raw, above[2]; // (above: beside one of another level, that it would reach into)
        const double l = line_len(e.pts), step = (std::max)(2.0, l / 60);
        double at = 0;
        std::size_t k = 1;
        const double rh = e.cls.road_half();
        for (double s = step * 0.5; s < l; s += step) {
            while (k + 1 < e.pts.size() && s - at > len(e.pts[k] - e.pts[k - 1])) at += len(e.pts[k] - e.pts[k - 1]), ++k;
            const V2d d = norm(e.pts[k] - e.pts[k - 1]), p = e.pts[k - 1] + d * (s - at);
            double g[2] = {1e9, 1e9}, over[2] = {1e9, 1e9}, least = 0;
            const auto c = cell(p);
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b) {
                    const auto it = grid.find({c.first + a, c.second + b});
                    if (it == grid.end()) continue;
                    for (const auto& [oi, ok] : it->second) {
                        if (oi == i) continue;
                        const auto& o = net.edges[static_cast<std::size_t>(oi)];
                        const V2d q0 = o.pts[static_cast<std::size_t>(ok - 1)], q1 = o.pts[static_cast<std::size_t>(ok)];
                        if (std::fabs(dot(norm(q1 - q0), d)) < 0.94) continue;
                        const bool level = tag(o.tags, "layer") == tag(e.tags, "layer");
                        double t = 0;
                        const double dist = seg_dist(p, q0, q1, &t);
                        if (t <= 0 || t >= 1) continue;
                        const int side = cross(d, q0 + (q1 - q0) * t - p) > 0 ? 0 : 1; // left, right
                        const double free = dist - rh - o.cls.road_half();
                        if (!level) { // (carriageways over each other: one of them is high up)
                            const int mine = side == 0 ? e.cls.side_l_dm : e.cls.side_r_dm, both = mine + (std::max)(o.cls.side_l_dm, o.cls.side_r_dm);
                            if (free >= 0 && free < 0.1 * both + 0.5) over[side] = (std::min)(over[side], o.cls.side_dm() > 0 ? free * 0.5 : free - 0.4);
                            continue;
                        }
                        if (free < -rh) continue; // (the same street mapped twice)
                        if (o.oneway && e.oneway) least = (std::min)(least, free * rh / (rh + o.cls.road_half()));
                        else if (wide_avenue(e) || single(e)) least = (std::min)(least, free); // (the other one's width may be known)
                        g[side] = (std::min)(g[side], o.cls.side_dm() > 0 ? free * 0.5 : free);
                    }
                }
            for (int side = 0; side < 2; ++side) {
                gap[side].push_back(g[side]);
                if (over[side] < 1e8) above[side].push_back(over[side]);
            }
            raw.push_back(least);
        }
        if (!raw.empty()) {
            std::sort(raw.begin(), raw.end());
            tight[static_cast<std::size_t>(i)] = -raw[raw.size() / (single(e) ? 8 : 3)]; // (along a third of it at least)
        }
        if (e.cls.side_dm() == 0) continue;
        for (int side = 0; side < 2; ++side)
            if (auto& v = above[side]; static_cast<double>(v.size()) * step >= (std::min)(12.0, l * 0.5)) {
                std::sort(v.begin(), v.end());
                int& w = side == 0 ? fit[static_cast<std::size_t>(i)].first : fit[static_cast<std::size_t>(i)].second;
                // (as along most of it: where the two come together at its foot the parapet goes without, open_sides)
                const double room = v[v.size() / 3];
                w = (std::min)(w, room < 0.5 ? 0 : (std::max)(10, static_cast<int>(room * 2.0 + 0.02) * 5));
            }
        for (int side = 0; side < 2; ++side) {
            auto& v = gap[side];
            if (v.empty()) continue;
            const auto near_n = std::count_if(v.begin(), v.end(), [](double x) { return x < 6.0; });
            if (near_n * 4 < static_cast<std::ptrdiff_t>(v.size())) continue; // (only passes close by at one end)
            std::sort(v.begin(), v.end());
            const double room = v[static_cast<std::size_t>(near_n) / 8]; // (nearly all along, a pinch or two aside)
            int& w = side == 0 ? fit[static_cast<std::size_t>(i)].first : fit[static_cast<std::size_t>(i)].second;
            // (a wide median: its kerb and a strip of paving, the ground between)
            const int dm = room > 2.6 ? 10 : static_cast<int>(room * 2.0 + 0.02) * 5;
            w = (std::min)(w, (std::max)(0, dm));
        }
    }
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        auto& c = net.edges[i].cls;
        c.side_l_dm = fit[i].first, c.side_r_dm = fit[i].second;
        // two carriageways drawn wider than the ground between their middle lines: no parking there, then narrower lanes
        double over = tight[i];
        if (over < 0.25) continue;
        for (int* park : {&c.park_l_dm, &c.park_r_dm})
            if (over > 0.6 && *park > 0) over -= *park * 0.05, *park = 0;
        const int narrow = wide_avenue(net.edges[i]) ? (c.rank >= 2 ? 32 : 30) : single(net.edges[i]) ? 20 : 27;
        if (over > 0.1) c.lane_dm = (std::max)((std::min)(narrow, c.lane_dm), c.lane_dm - static_cast<int>(std::ceil(over * 20.0 / (c.fwd + c.back))));
    }
}

int bay_of(const Tags& t, bool left_hand) {
    const auto& v = tag(t, "bus_bay");
    if (v == "left") return 1;
    if (v == "right") return 2;
    if (v == "both") return 3;
    // ("yes" of a street of both ways does not say which side)
    const auto& ow = tag(t, "oneway");
    return v == "yes" && (ow == "yes" || ow == "1" || ow == "true") ? (left_hand ? 1 : 2) : 0;
}

// The aerial shows how wide some blocks of a street are, and not the next ones (trees, shade): the whole street is as wide as
// most of what was seen of it, where that is enough of it, or it got narrow and broad again with every block.
int one_width(std::vector<Edge>& edges) {
    std::map<std::string, std::vector<Edge*>> streets;
    for (auto& e : edges)
        if (const auto& name = tag(e.tags, "name"); tag(e.tags, "lanes").empty())
            streets[name.empty() ? "#" + std::to_string(reinterpret_cast<std::uintptr_t>(&e)) : name + "\n" + e.highway + (e.oneway ? "1" : "2")].push_back(&e);
    int out = 0;
    for (auto& [name, v] : streets) {
        std::vector<std::pair<double, double>> seen; // width, metres of street
        double all = 0, known = 0;
        for (const Edge* e : v) {
            all += e->length;
            // (what somebody wrote down of one block is worth more than what is seen of another)
            const double told = std::atof(tag(e->tags, "width").c_str());
            const bool is_told = told >= 4 && told <= 40;
            if (const double w = is_told ? told : e->measured; w > 0) seen.push_back({w, e->length * (is_told ? 2 : 1)}), known += seen.back().second;
        }
        double width = 0;
        if (known > 0 && known >= all * 0.3) {
            std::sort(seen.begin(), seen.end());
            double so_far = 0;
            for (const auto& [w, l] : seen)
                if (width = w, so_far += l; so_far >= known * 0.5) break;
            ++out;
        }
        for (Edge* e : v) e->measured = tag(e->tags, "width").empty() ? width : 0;
    }
    return out;
}

// Does this node carry a traffic light?
static bool has_light(const Tags& t) {
    return tag(t, "highway") == "traffic_signals" || tag(t, "crossing") == "traffic_signals" || tag(t, "crossing:signals") == "yes";
}

// The lights in the middle of a block: where people cross, or a tramway. The street is cut in two there, and the place in
// between is made like a crossing of those two. One nearer than 34 m to a real crossing is that one's.
static std::map<std::int64_t, std::pair<int, double>> split_at_lights(Network& net, const OsmData& d, const Frame& fr) {
    std::map<std::int64_t, std::pair<int, double>> mids; // node -> what crosses, how far from there they stop
    std::unordered_map<std::int64_t, int> deg;
    for (const auto& e : net.edges) ++deg[e.osm.front()], ++deg[e.osm.back()];
    std::set<std::int64_t> tram;
    for (const auto& [id, w] : d.ways)
        if (const auto& r = tag(w.tags, "railway"); (r == "tram" || r == "light_rail") && tag(w.tags, "tunnel").empty() && (tag(w.tags, "bridge").empty() || tag(w.tags, "bridge") == "no")) tram.insert(w.nodes.begin(), w.nodes.end());
    struct Seen {
        double s = 0;
        std::size_t k = 0; // its place in the edge's nodes
        int what = 0;      // 1 a light, 2 people cross, 4 a tramway does
    };
    const std::size_t n0 = net.edges.size();
    int made = 0;
    for (std::size_t ei = 0; ei < n0; ++ei) {
        const Edge& e = net.edges[ei];
        if (e.roundabout || e.bridge || e.tunnel || e.layer != 0 || e.cls.bike || e.cls.bus_lane || e.cls.rank >= 3 || e.highway == "service" || e.osm.size() < 3 || e.pts.size() < 2) continue;
        if (e.osm.front() == e.osm.back()) continue;
        std::vector<Seen> v;
        double from = 0; // (in their order along it)
        const double all = line_len(e.pts);
        for (std::size_t k = 1; k + 1 < e.osm.size(); ++k) {
            const auto it = d.nodes.find(e.osm[k]);
            if (it == d.nodes.end()) continue;
            const Tags& t = it->second.tags;
            const int what = (has_light(t) ? 1 : 0) | (tag(t, "highway") == "crossing" || (!tag(t, "crossing").empty() && tag(t, "crossing") != "no") ? 2 : 0) | (tram.count(e.osm[k]) ? 4 : 0);
            if (!what) continue;
            const V2d p = fr.to_plane(it->second.lat, it->second.lon);
            double at = -1, best = 8, s = 0;
            for (std::size_t i = 1; i < e.pts.size(); ++i) {
                double q = 0;
                const double g = seg_dist(p, e.pts[i - 1], e.pts[i], &q), l = len(e.pts[i] - e.pts[i - 1]);
                if (g < best - 1e-6 && s + q * l >= from) best = g, at = s + q * l;
                s += l;
            }
            if (at < 0) continue;
            from = at;
            v.push_back({at, k, what});
        }
        // each light with what crosses beside it (its own node may be the line they stop at)
        struct Cut {
            double s, half;
            std::size_t k;
            int what;
        };
        std::vector<Cut> cuts;
        for (const auto& l : v) {
            if (!(l.what & 1)) continue;
            const Seen* c = nullptr;
            const auto nearest = [&](int want, double within) {
                for (const auto& o : v)
                    if (const double g = std::fabs(o.s - l.s); (o.what & want) && g < within) c = &o, within = g;
            };
            nearest(2, 14);
            if (!c) nearest(4, 22);
            bool lone = false;
            if (!c) { // (nothing crosses there, and still they stop: no fire station's, no blinking one, and the first of two)
                const auto& kind = tag(d.nodes.at(e.osm[l.k]).tags, "traffic_signals");
                lone = kind != "emergency" && kind != "blinker" && kind != "blink_mode" && kind != "ramp_meter" && kind != "tram_priority" && kind != "no";
                for (const auto& o : v) lone = lone && (&o == &l || !(o.what & 1) || std::fabs(o.s - l.s) > 30 || o.s > l.s);
                if (!lone) continue;
                c = &l;
            }
            Cut q{c->s, lone ? 3.0 : 3.6, c->k, lone ? 3 : c->what & 2 ? 1 : 2};
            if (q.what == 2) { // (all the tracks there, and 3 m before the first)
                double a = c->s, b = c->s;
                for (const auto& o : v)
                    if ((o.what & 4) && std::fabs(o.s - c->s) < 14) a = (std::min)(a, o.s), b = (std::max)(b, o.s);
                q.s = (a + b) / 2, q.half = (b - a) / 2 + 4.5;
            }
            if (!cuts.empty() && q.s - cuts.back().s < 25) continue;
            const auto far_from = [&](std::int64_t n) { const int g = deg[n]; return g >= 3 ? 34.0 : g == 2 ? 14.0 : 18.0; };
            if (q.s < far_from(e.osm.front()) || all - q.s < far_from(e.osm.back())) continue;
            cuts.push_back(q);
        }
        if (cuts.empty()) continue;
        const Edge whole = e;
        const auto strip = [](Edge& x, bool ahead, bool behind) { // (the arrows are for the crossing at that end)
            std::erase_if(x.tags, [&](const auto& t) {
                if (t.first.rfind("turn:lanes", 0) != 0 && t.first != "turn") return false;
                const bool back = t.first.find(":backward") != std::string::npos;
                return back ? behind : ahead;
            });
        };
        double s0 = 0;
        std::size_t k0 = 0;
        for (std::size_t i = 0; i <= cuts.size(); ++i) {
            const bool last = i == cuts.size();
            const double s1 = last ? all : cuts[i].s;
            const std::size_t k1 = last ? whole.osm.size() - 1 : cuts[i].k;
            Edge p = whole;
            p.osm.assign(whole.osm.begin() + static_cast<std::ptrdiff_t>(k0), whole.osm.begin() + static_cast<std::ptrdiff_t>(k1) + 1);
            p.pts.clear();
            double s = 0;
            const auto put = [&](V2d q) { if (p.pts.empty() || len(q - p.pts.back()) > 0.02) p.pts.push_back(q); };
            for (std::size_t j = 1; j < whole.pts.size(); ++j) {
                const V2d a = whole.pts[j - 1], b = whole.pts[j];
                const double l = len(b - a);
                if (l > 1e-9 && s + l > s0 && s < s1) {
                    if (p.pts.empty()) put(a + (b - a) * ((std::max)(0.0, s0 - s) / l));
                    put(a + (b - a) * ((std::min)(l, s1 - s) / l));
                }
                s += l;
            }
            p.length = line_len(p.pts);
            strip(p, !last, i > 0);
            if (!last) mids[whole.osm[k1]] = {cuts[i].what, cuts[i].half}, ++made;
            if (i == 0) net.edges[ei] = std::move(p);
            else net.edges.push_back(std::move(p));
            s0 = s1, k0 = k1;
        }
    }
    if (made) log::info("routegen: " + std::to_string(made) + " lights in the middle of a block");
    return mids;
}

// Streets that run on into each other, nothing else there: (edge, drawn against the way they are taken).
static std::vector<std::vector<std::pair<int, bool>>> run_on(const std::vector<Edge>& edges, const std::function<bool(int)>& ok) {
    std::unordered_map<std::int64_t, std::vector<std::pair<int, bool>>> ends;
    for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
        ends[edges[static_cast<std::size_t>(i)].osm.front()].push_back({i, false});
        ends[edges[static_cast<std::size_t>(i)].osm.back()].push_back({i, true});
    }
    std::vector<char> used(edges.size(), 0);
    const auto next = [&](int i, bool end) -> std::pair<int, bool> { // past that end: which one, and whether by its end
        const auto& e = edges[static_cast<std::size_t>(i)];
        const auto& v = ends[end ? e.osm.back() : e.osm.front()];
        if (v.size() != 2 || v[0].first == v[1].first) return {-1, false};
        const auto o = v[0].first == i ? v[1] : v[0];
        return ok(o.first) && !used[static_cast<std::size_t>(o.first)] ? o : std::pair<int, bool>{-1, false};
    };
    std::vector<std::vector<std::pair<int, bool>>> out;
    for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
        if (used[static_cast<std::size_t>(i)] || !ok(i)) continue;
        used[static_cast<std::size_t>(i)] = 1;
        std::vector<std::pair<int, bool>> v{{i, false}};
        for (auto o = next(i, true); o.first >= 0; o = next(o.first, !o.second)) used[static_cast<std::size_t>(o.first)] = 1, v.push_back(o);
        for (auto o = next(i, false); o.first >= 0; o = next(o.first, !o.second)) used[static_cast<std::size_t>(o.first)] = 1, v.insert(v.begin(), {o.first, !o.second});
        out.push_back(std::move(v));
    }
    return out;
}
// It comes back beside itself within 30 m: a hairpin.
static bool hairpin(const std::vector<V2d>& p) {
    for (std::size_t i = 0, j = 0; i + 1 < p.size(); ++i) {
        double s = 0;
        for (j = i + 1; j + 1 < p.size() && s < 30; ++j) {
            s += len(p[j + 1] - p[j]);
            if (dot(norm(p[i + 1] - p[i]), norm(p[j + 1] - p[j])) < -0.4) return true;
        }
    }
    return false;
}

// A street broader round its tight bends, where buses go: cut in up to three at nodes of its own before and after them. What
// takes one width to the other is the short piece any change of width gets.
static void broaden_bends(Network& net, const OsmData& d, const Frame& fr) {
    const std::size_t n0 = net.edges.size();
    int made = 0;
    // where, along each: looked for along the whole street, as a bend goes on from one of the map's ways into the next
    std::vector<std::vector<Bend>> where(n0);
    std::vector<int> walk(n0, 999); // dm of sidewalk there at most: as the piece it runs into has, no step in the middle of a bend
    for (const auto& run : run_on(net.edges, [&](int i) {
             const Edge& e = net.edges[static_cast<std::size_t>(i)];
             return !(e.roundabout || e.old || e.bridge || e.tunnel || e.cls.bike || e.cls.bus_lane || e.cls.rank >= 3 || e.highway == "service" || !(e.on_route || e.cls.rank >= 1) || e.pts.size() < 2 || e.osm.size() < 2);
         })) {
        std::vector<V2d> line;
        std::vector<double> at{0};
        for (const auto& [i, against] : run) {
            auto p = net.edges[static_cast<std::size_t>(i)].pts;
            if (against) std::reverse(p.begin(), p.end());
            for (const V2d q : p)
                if (line.empty() || len(q - line.back()) > 0.02) line.push_back(q);
            at.push_back(line_len(line));
        }
        const RoadClass& first = net.edges[static_cast<std::size_t>(run[0].first)].cls;
        const auto bends = broad_bends(line, first);
        int most = 0;
        for (const auto& b : bends) most = (std::max)(most, b.dm);
        for (std::size_t k = 0; k < run.size() && most; ++k) {
            const auto i = static_cast<std::size_t>(run[k].first);
            const int dm = first.lane_dm + most - net.edges[i].cls.lane_dm; // (all of it one width)
            if (dm <= 0) continue;
            const double all = line_len(net.edges[i].pts);
            for (const auto& b : bends) {
                if (b.to + 8 < at[k] || b.from - 8 > at[k + 1]) continue;
                double x = (std::clamp)(b.from - at[k], 0.0, all), y = (std::clamp)(b.to - at[k], 0.0, all);
                if (run[k].second) x = all - x, y = all - y, std::swap(x, y);
                where[i].push_back({x, y, dm});
            }
            std::sort(where[i].begin(), where[i].end(), [](const Bend& p, const Bend& q) { return p.from < q.from; });
            for (const std::size_t o : {k - 1, k + 1}) {
                if (o >= run.size()) continue;
                const double at_joint = o < k ? at[k] : at[k + 1];
                if (std::none_of(bends.begin(), bends.end(), [&](const Bend& b) { return b.from - 8 < at_joint && b.to + 8 > at_joint; })) continue;
                const RoadClass& c = net.edges[static_cast<std::size_t>(run[o].first)].cls;
                walk[i] = (std::min)({walk[i], static_cast<int>(c.side_l_dm), static_cast<int>(c.side_r_dm)});
            }
        }
    }
    for (std::size_t ei = 0; ei < n0; ++ei) {
        const auto& bends = where[ei];
        if (bends.empty()) continue;
        const Edge e = net.edges[ei];
        const double all = line_len(e.pts);
        struct At { double s; std::size_t k; };
        std::vector<At> nodes; // its own nodes, along it
        double from = 0;
        for (std::size_t k = 1; k + 1 < e.osm.size(); ++k) {
            const auto it = d.nodes.find(e.osm[k]);
            if (it == d.nodes.end()) continue;
            const V2d p = fr.to_plane(it->second.lat, it->second.lon);
            double at = -1, best = 8, s = 0;
            for (std::size_t i = 1; i < e.pts.size(); ++i) {
                double q = 0;
                const double g = seg_dist(p, e.pts[i - 1], e.pts[i], &q), l = len(e.pts[i] - e.pts[i - 1]);
                if (g < best - 1e-6 && s + q * l >= from) best = g, at = s + q * l;
                s += l;
            }
            if (at >= 0) from = at, nodes.push_back({at, k});
        }
        constexpr double kRun = 8, kLeast = 60; // m before and after the bend; the shortest stretch left over
        struct Part { double s; std::size_t k; int dm; }; // up to there
        std::vector<Part> parts;
        double done = 0;
        for (const auto& b : bends) {
            const At* in = nullptr;
            const At* out = nullptr;
            for (const auto& n : nodes) {
                if (n.s <= b.from - kRun && n.s - done >= kLeast) in = &n;
                if (!out && n.s >= b.to + kRun && all - n.s >= kLeast) out = &n;
            }
            if (in) parts.push_back({in->s, in->k, 0});
            else if (!parts.empty()) parts.back().dm = (std::max)(parts.back().dm, b.dm); // (no room between the two)
            if (!in && !parts.empty()) {
                parts.back().s = out ? out->s : all, parts.back().k = out ? out->k : e.osm.size() - 1;
            } else parts.push_back({out ? out->s : all, out ? out->k : e.osm.size() - 1, b.dm});
            done = parts.back().s;
            if (!out) break;
        }
        if (done < all) parts.push_back({all, e.osm.size() - 1, 0});
        double s0 = 0;
        std::size_t k0 = 0;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const bool first = i == 0, last = i + 1 == parts.size();
            Edge p = e;
            p.osm.assign(e.osm.begin() + static_cast<std::ptrdiff_t>(k0), e.osm.begin() + static_cast<std::ptrdiff_t>(parts[i].k) + 1);
            p.pts.clear();
            double s = 0;
            const auto put = [&](V2d q) { if (p.pts.empty() || len(q - p.pts.back()) > 0.02) p.pts.push_back(q); };
            for (std::size_t j = 1; j < e.pts.size(); ++j) {
                const V2d a = e.pts[j - 1], b = e.pts[j];
                const double l = len(b - a);
                if (l > 1e-9 && s + l > s0 && s < parts[i].s) {
                    if (p.pts.empty()) put(a + (b - a) * ((std::max)(0.0, s0 - s) / l));
                    put(a + (b - a) * ((std::min)(l, parts[i].s - s) / l));
                }
                s += l;
            }
            p.length = line_len(p.pts);
            std::erase_if(p.tags, [&](const auto& t) { // (the arrows are for the crossing at that end)
                if (t.first.rfind("turn:lanes", 0) != 0 && t.first != "turn") return false;
                return t.first.find(":backward") != std::string::npos ? !first : !last;
            });
            if (parts[i].dm) {
                p.cls = round_bend(p.cls, parts[i].dm), p.slim = true, ++made;
                p.cls.side_l_dm = (std::min)(static_cast<int>(p.cls.side_l_dm), walk[ei]), p.cls.side_r_dm = (std::min)(static_cast<int>(p.cls.side_r_dm), walk[ei]);
            }
            if (first) net.edges[ei] = std::move(p);
            else net.edges.push_back(std::move(p));
            s0 = parts[i].s, k0 = parts[i].k;
        }
    }
    if (made) log::info("routegen: " + std::to_string(made) + " bends broader, for a bus to get round them");
}

Network build_network(const OsmData& d,
 const Frame& fr, const std::vector<std::vector<std::int64_t>>& routes, double corridor,
                      bool left_hand, const std::function<double(const Edge&)>& measure,
                      const std::set<std::pair<std::int64_t, std::int64_t>>& apart, const std::function<bool(V2d)>& also, const RouteEdits* edits) {
    Network net;
    // what was changed in the preview, one stretch of street at a time
    const auto added = [&](std::int64_t a, std::int64_t b) { return edits && edits->add.count(edit_seg(a, b)) > 0; };
    const auto dropped = [&](std::int64_t a, std::int64_t b) { return edits && edits->drop.count(edit_seg(a, b)) > 0; };
    net.left_hand = left_hand;
    const bool only = corridor < 0; // the route's own streets: no parallel ones, short ends of those that cross
    if (only) corridor = 60;
    std::set<std::pair<std::int64_t, std::int64_t>> on_route;
    std::set<std::int64_t> route_nodes_all;
    for (const auto& r : routes) route_nodes_all.insert(r.begin(), r.end());
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, V2d>>> grid;
    const double cs = (std::max)(60.0, corridor);
    auto cell = [&](V2d p) { return std::pair<int, int>(static_cast<int>(std::floor(p.x / cs)), static_cast<int>(std::floor(p.y / cs))); };
    auto pos = [&](std::int64_t id, V2d& p) {
        const auto it = d.nodes.find(id);
        if (it == d.nodes.end()) return false;
        p = fr.to_plane(it->second.lat, it->second.lon);
        return true;
    };
    for (const auto& r : routes)
        for (std::size_t i = 0; i + 1 < r.size(); ++i) {
            on_route.insert({(std::min)(r[i], r[i + 1]), (std::max)(r[i], r[i + 1])});
            V2d a, b;
            if (!pos(r[i], a) || !pos(r[i + 1], b)) continue;
            const double l = len(b - a);
            std::pair<int, int> last{1 << 30, 0};
            for (double s = 0; s <= l + 1; s += cs * 0.5) {
                const auto c = cell(a + (b - a) * (l > 0 ? (std::min)(1.0, s / l) : 0));
                if (c != last) grid[c].push_back({a, b}), last = c;
            }
        }
    // (an avenue a block wide - 9 de Julio - is several ways side by side: all of it, not the half by the route)
    auto near_route = [&](V2d p, double corridor) {
        const auto c = cell(p);
        const int m = static_cast<int>(std::ceil(corridor / cs));
        for (int a = -m; a <= m; ++a)
            for (int b = -m; b <= m; ++b) {
                const auto it = grid.find({c.first + a, c.second + b});
                if (it == grid.end()) continue;
                for (const auto& s : it->second)
                    if (seg_dist(p, s.first, s.second) <= corridor) return true;
            }
        return false;
    };
    // the other half of the route's own avenue, or the bus road in its middle: beside it and running along it
    auto beside_route = [&](V2d a, V2d b, double within) {
        const V2d m = (a + b) * 0.5, u = norm(b - a);
        const auto c = cell(m);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = grid.find({c.first + x, c.second + y}); it != grid.end())
                    for (const auto& s : it->second)
                        if (std::fabs(dot(u, norm(s.second - s.first))) > 0.92 && seg_dist(m, s.first, s.second) <= within) return true;
        return false;
    };
    // the segments kept, per way as runs of nodes
    struct Run {
        const OWay* w;
        std::vector<std::int64_t> n;
        std::vector<V2d> p;
        bool route = false;
    };
    std::vector<Run> runs;
    std::unordered_map<std::int64_t, int> uses;
    std::vector<const OWay*> ways;
    for (const auto& [id, w] : d.ways) ways.push_back(&w);
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    // An underpass is a street like any other: a short tunnel, all its pieces together. A long one (a motorway under a
    // town) is there only where a line drives it.
    constexpr double kUnderpass = 400.0;
    std::unordered_map<std::int64_t, std::int64_t> tunnel_of; // node -> the tunnel it is in, by one of its nodes
    std::unordered_map<std::int64_t, double> tunnel_len;
    const auto tunnel_at = [&](std::int64_t n) {
        for (auto it = tunnel_of.find(n); it != tunnel_of.end() && it->second != n; it = tunnel_of.find(n)) n = it->second;
        return n;
    };
    const auto is_tunnel = [&](const OWay* w) { return drivable(w->tags) && w->nodes.size() >= 2 && tag(w->tags, "tunnel") == "yes"; };
    for (const OWay* w : ways) {
        if (!is_tunnel(w)) continue;
        for (const auto n : w->nodes) tunnel_of.try_emplace(n, n);
        for (const auto n : w->nodes) tunnel_of[tunnel_at(n)] = tunnel_at(w->nodes[0]);
    }
    for (const OWay* w : ways) {
        if (!is_tunnel(w)) continue;
        double l = 0;
        V2d a, b;
        for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i)
            if (pos(w->nodes[i], a) && pos(w->nodes[i + 1], b)) l += len(b - a);
        tunnel_len[tunnel_at(w->nodes[0])] += l;
    }
    for (const OWay* w : ways) {
        if (!drivable(w->tags) || w->nodes.size() < 2) continue;
        const bool minor = side_way(w->tags); // (only when the bus uses them)
        bool only_added = false; // (a tunnel the line does not use: what was asked for of it)
        if (tag(w->tags, "tunnel") == "yes") {
            bool any = false, some = false;
            for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i) {
                any |= on_route.count({(std::min)(w->nodes[i], w->nodes[i + 1]), (std::max)(w->nodes[i], w->nodes[i + 1])}) > 0;
                some |= added(w->nodes[i], w->nodes[i + 1]);
            }
            const bool passes = !only && tunnel_len[tunnel_at(w->nodes[0])] <= kUnderpass;
            if (!any && !some && !passes) continue;
            only_added = !any && !passes;
        }
        const double reach = rank_of(kind_of(w->tags)) >= 2 || kind_of(w->tags) == "busway" || kind_of(w->tags) == "bus_guideway" ? (std::max)(corridor * 1.5, corridor + 80.0) : corridor;
        const std::string& junction = tag(w->tags, "junction");
        const bool ring = (junction == "roundabout" || junction == "circular") &&
                          std::any_of(w->nodes.begin(), w->nodes.end(), [&](std::int64_t n) { return route_nodes_all.count(n) > 0; });
        const double own = rank_of(kind_of(w->tags)) >= 2 || kind_of(w->tags) == "busway" || kind_of(w->tags) == "bus_guideway" ? 45.0 : 22.0;
        const auto wanted = [&](V2d a, V2d b) {
            if (only) return ring || beside_route(a, b, own);
            return near_route((a + b) * 0.5, reach) && (near_route(a, reach) || near_route(b, reach));
        };
        Run cur{w, {}, {}, false};
        auto flush = [&]() {
            if (cur.n.size() >= 2) runs.push_back(cur);
            cur.n.clear();
            cur.p.clear();
            cur.route = false;
        };
        for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i) {
            V2d a, b;
            const bool ok = pos(w->nodes[i], a) && pos(w->nodes[i + 1], b);
            const bool rt = on_route.count({(std::min)(w->nodes[i], w->nodes[i + 1]), (std::max)(w->nodes[i], w->nodes[i + 1])}) > 0;
            const bool keep = ok && (rt || (!dropped(w->nodes[i], w->nodes[i + 1]) &&
                                            (added(w->nodes[i], w->nodes[i + 1]) ||
                                             (!minor && !only_added && ((!only && also && (also(a) || also(b) || also((a + b) * 0.5))) || wanted(a, b))))));
            if (!keep || (!cur.n.empty() && rt != cur.route)) flush();
            if (!keep) continue;
            if (cur.n.empty()) cur.n.push_back(w->nodes[i]), cur.p.push_back(a), cur.route = rt;
            cur.n.push_back(w->nodes[i + 1]);
            cur.p.push_back(b);
        }
        flush();
    }
    // At a crossing every street that is there, the ones that lead away from the line too: a short piece of them. Without
    // them a crossing at the map's edge was a bend, or two one-ways that meet with no way on.
    {
        std::unordered_map<std::int64_t, int> n_at;
        std::set<std::pair<std::int64_t, std::int64_t>> have;
        const auto pair_of = [](std::int64_t a, std::int64_t b) { return std::pair{(std::min)(a, b), (std::max)(a, b)}; };
        for (const auto& r : runs)
            for (std::size_t i = 0; i < r.n.size(); ++i) {
                n_at[r.n[i]] += i == 0 || i + 1 == r.n.size() ? 1 : 2;
                if (i) have.insert(pair_of(r.n[i - 1], r.n[i]));
            }
        std::int64_t made = 0;
        std::vector<Run> more;
        std::map<std::pair<std::int64_t, std::int64_t>, std::size_t> begun; // from this node towards that one, cut on the way: once is enough (-> which of `more`)
        // Whole blocks: to the next crossing the city has, on through the ways the street is cut into, so that no side street
        // ends in the middle of nothing. Past it the street goes straight on for a second block, without houses, and the
        // others that meet there are only begun: enough of them for that crossing to be one, nobody on the line sees more.
        // (A block longer than kFar is cut, short enough for its two ends' pieces never to lie over each other: every kFar is
        // over twice its kCut. With 140 and 90 the last 40 m of many side streets were there twice.)
        // The begun ones go on almost to the next street beside theirs: cut after 30 m they ended in plain view.
        const double kFar = 410, kCut = 200, kFar2 = 410, kCut2 = 200, kFar3 = 190, kCut3 = 90;
        std::unordered_map<std::int64_t, int> ends_at; // of all the streets there are
        std::unordered_map<std::int64_t, std::vector<std::pair<const OWay*, std::size_t>>> on_way;
        const auto street = [&](const OWay* w) { return drivable(w->tags) && w->nodes.size() >= 2 && !side_way(w->tags) && tag(w->tags, "tunnel") != "yes"; };
        for (const OWay* w : ways) {
            if (!street(w)) continue;
            for (std::size_t i = 0; i < w->nodes.size(); ++i) {
                ends_at[w->nodes[i]] += i == 0 || i + 1 == w->nodes.size() ? 1 : 2;
                on_way[w->nodes[i]].push_back({w, i});
            }
        }
        struct Reached {
            std::int64_t n = 0; // the crossing the block ends at, 0: none new
            V2d d;              // coming that way
            double l = 0;       // so many metres
        };
        const auto walk = [&](const OWay* w, std::size_t i, int step, double far_, double cut, bool outer) {
            Reached out;
            std::vector<Run> path;
            Run r{w, {w->nodes[i]}, {}, false};
            std::vector<int> way_step;
            V2d p;
            if (!pos(w->nodes[i], p)) return out;
            r.p.push_back(p);
            double l = 0;
            bool whole = false;
            const auto close = [&] {
                if (r.n.size() >= 2) path.push_back(r), way_step.push_back(step);
            };
            for (std::ptrdiff_t k = static_cast<std::ptrdiff_t>(i) + step;; k += step) {
                if (k < 0 || k >= static_cast<std::ptrdiff_t>(w->nodes.size())) { // on in the next way of the same street
                    const auto n = r.n.back();
                    const OWay* nw = nullptr;
                    std::size_t at = 0;
                    if (ends_at[n] == 2)
                        for (const auto& [x, j] : on_way[n])
                            if (x != w) nw = x, at = j;
                    if (!nw) {
                        whole = true; // (a dead end)
                        break;
                    }
                    const V2d q = r.p.back();
                    close();
                    w = nw, step = at == 0 ? 1 : -1, k = static_cast<std::ptrdiff_t>(at) + step;
                    r = Run{w, {n}, {q}, false};
                    if (k < 0 || k >= static_cast<std::ptrdiff_t>(w->nodes.size())) break;
                }
                const auto id = w->nodes[static_cast<std::size_t>(k)];
                if (have.count(pair_of(r.n.back(), id)) || begun.count({r.n.back(), id}) || dropped(r.n.back(), id) || !pos(id, p)) {
                    whole = true;
                    break;
                }
                l += len(p - r.p.back());
                out.d = norm(p - r.p.back());
                r.n.push_back(id), r.p.push_back(p);
                if (l > far_) break;
                if (n_at.count(id)) {
                    whole = true;
                    break;
                }
                if (ends_at[id] >= 3) {
                    whole = true;
                    out.n = id;
                    break;
                }
            }
            close();
            out.l = l;
            if (whole) // (begun from its other end before: that piece goes, or the street lay there twice)
                for (const auto& c : path)
                    for (std::size_t k = 1; k < c.n.size(); ++k)
                        if (const auto it = begun.find({c.n[k], c.n[k - 1]}); it != begun.end()) {
                            auto& o = more[it->second];
                            const std::size_t gone = o.n.front() < 0 ? 0 : o.n.size() - 1;
                            o.n.erase(o.n.begin() + static_cast<std::ptrdiff_t>(gone)), o.p.erase(o.p.begin() + static_cast<std::ptrdiff_t>(gone));
                            if (o.n.size() < 2) o.n.clear(), o.p.clear();
                            begun.erase(it);
                        }
            if (!whole && l > cut) {
                double s = 0;
                for (std::size_t q = 0; q < path.size(); ++q) {
                    auto& c = path[q];
                    bool done = false;
                    for (std::size_t k = 1; k < c.p.size() && !done; ++k) {
                        const double d = len(c.p[k] - c.p[k - 1]);
                        if (s + d > cut) {
                            begun[{c.n[k - 1], c.n[k]}] = more.size() + q;
                            c.p[k] = c.p[k - 1] + (c.p[k] - c.p[k - 1]) * ((cut - s) / d);
                            c.n[k] = -(++made); // (no node of the map's)
                            c.n.resize(k + 1), c.p.resize(k + 1);
                            done = true;
                        }
                        s += d;
                    }
                    if (done) {
                        path.resize(q + 1);
                        break;
                    }
                }
            }
            for (std::size_t q = 0; q < path.size(); ++q) {
                auto& c = path[q];
                for (std::size_t k = 1; k < c.n.size(); ++k) {
                    have.insert(pair_of(c.n[k - 1], c.n[k]));
                    if (outer) net.outer[edit_seg(c.n[k - 1], c.n[k])] = {c.p[k - 1], c.p[k]};
                }
                if (way_step[q] < 0) std::reverse(c.n.begin(), c.n.end()), std::reverse(c.p.begin(), c.p.end());
                more.push_back(std::move(c));
            }
            return out;
        };
        // The service roads that meet a crossing there already is, or a roundabout, are ways out of it like the others: their
        // first metres (nobody's driveway makes a crossing of its own, and a car park's aisles are none).
        {
            std::set<std::int64_t> on_ring;
            for (const auto& r : runs)
                if (const auto& j = tag(r.w->tags, "junction"); j == "roundabout" || j == "circular") on_ring.insert(r.n.begin(), r.n.end());
            const auto before = n_at;
            const auto heading = [&](const OWay* w, std::size_t i, int step) { // over its first 25 m from there
                V2d o, p, q;
                if (!pos(w->nodes[i], o)) return V2d{};
                q = o;
                double l = 0;
                for (auto k = static_cast<std::ptrdiff_t>(i) + step; k >= 0 && k < static_cast<std::ptrdiff_t>(w->nodes.size()) && l < 25; k += step)
                    if (pos(w->nodes[static_cast<std::size_t>(k)], p)) l += len(p - q), q = p;
                return l > 1 ? norm(q - o) : V2d{};
            };
            for (const OWay* w : ways) {
                if (!side_way(w->tags) || !drivable(w->tags) || w->nodes.size() < 2 || tag(w->tags, "tunnel") == "yes") continue;
                const auto& s = tag(w->tags, "service");
                const auto& acc = tag(w->tags, "access");
                if (s == "parking_aisle" || s == "driveway" || s == "drive-through" || s == "emergency_access" || acc == "no" || acc == "private") continue;
                for (std::size_t i = 0; i < w->nodes.size(); ++i) {
                    const auto it = before.find(w->nodes[i]);
                    if (it == before.end() || (it->second < 3 && !on_ring.count(w->nodes[i]))) continue;
                    for (const int step : {-1, 1}) {
                        const V2d d = heading(w, i, step);
                        if (len(d) < 0.5) continue;
                        // (one that leaves along a street - its parking lane, a yard's fence - is no way out of the crossing:
                        // it only stretched it for as long as the two run side by side)
                        bool along = false;
                        if (const auto at = on_way.find(w->nodes[i]); at != on_way.end())
                            for (const auto& [x, j] : at->second)
                                for (const int s2 : {-1, 1}) along |= dot(d, heading(x, j, s2)) > 0.8;
                        if (!along) (void)walk(w, i, step, 45, 32, true);
                    }
                }
            }
        }
        // A begun street that comes to a crossing before it is as long as one is to be goes on there, and all that meet it
        // are begun in their turn: cut right at that crossing a square beside the line had its four corners and no sides.
        std::deque<std::pair<std::int64_t, double>> further; // -> the metres still to go
        const auto begin = [&](const OWay* w, std::size_t i, int step, double far_, double cut) {
            if (const auto e = walk(w, i, step, far_, cut, true); e.n && e.l < cut) further.push_back({e.n, cut - e.l});
        };
        const auto begin_rest = [&] {
            for (std::size_t n = 0; !further.empty() && n < 200000; ++n) {
                const auto [id, room] = further.front();
                further.pop_front();
                const double cut = (std::max)(room, 25.0);
                for (const auto& [w, i] : on_way[id])
                    for (const int step : {-1, 1}) begin(w, i, step, (std::max)(cut + 50, cut * 2 + 10), cut);
            }
        };
        std::vector<Reached> next, last;
        for (const OWay* w : ways) {
            if (!street(w)) continue;
            for (std::size_t i = 0; i < w->nodes.size(); ++i) {
                const auto it = n_at.find(w->nodes[i]);
                // (also on from where a piece kept for running beside the line ends: a road's way out of a roundabout stopped
                // short of the street it goes to)
                // (nor where only a corridor is taken: what it cut in the middle of a block goes on to the next crossing)
                if (it == n_at.end()) continue;
                for (const int step : {-1, 1})
                    if (const auto r = walk(w, i, step, kFar, kCut, false); r.n) next.push_back(r);
            }
        }
        {
            // (a corridor has whole streets beside the line already: the crossings its edge ends at are only begun)
            for (const bool straight : {true, false})
                for (const auto& r : next) {
                    if (straight && !only) break;
                    const auto from = on_way[r.n];
                    V2d c;
                    if (!pos(r.n, c)) continue;
                    double best = 0.75;
                    std::tuple<const OWay*, std::size_t, int> go{nullptr, 0, 0};
                    for (const auto& [w, i] : from)
                        for (const int step : {-1, 1}) {
                            const auto k = static_cast<std::ptrdiff_t>(i) + step;
                            if (k < 0 || k >= static_cast<std::ptrdiff_t>(w->nodes.size())) continue;
                            const auto id = w->nodes[static_cast<std::size_t>(k)];
                            V2d p;
                            if (have.count(pair_of(r.n, id)) || begun.count({r.n, id}) || !pos(id, p)) continue;
                            if (!straight) begin(w, i, step, kFar3, kCut3);
                            else if (const double q = dot(r.d, norm(p - c)); q > best) best = q, go = {w, i, step};
                        }
                    if (const auto& [w, i, step] = go; w)
                        if (const auto e = walk(w, i, step, kFar2, kCut2, true); e.n) last.push_back(e);
                }
        }
        // (where two of those second blocks end at the same crossing the rest of it is begun too, or they met in a bend
        // that is none)
        if (only) {
            std::map<std::int64_t, int> met;
            for (const auto& r : more)
                for (const auto n : {r.n.front(), r.n.back()}) ++met[n];
            for (const auto& r : last)
                if (met[r.n] >= 2)
                    for (const auto& [w, i] : on_way[r.n])
                        for (const int step : {-1, 1}) begin(w, i, step, kFar3, kCut3);
        }
        begin_rest();
        // where two of all these ended at one crossing the rest of it is begun: only the two of them were a bend between two
        // streets, or two one-ways that meet with no way on
        for (int pass = 0; pass < 6; ++pass) {
            std::map<std::int64_t, int> met;
            for (const auto* v : {&runs, &more})
                for (const auto& r : *v)
                    if (r.n.size() >= 2)
                        for (const auto n : {r.n.front(), r.n.back()}) ++met[n];
            const auto was = more.size();
            for (const auto& [n, k] : met)
                if (const auto it = ends_at.find(n); k >= 2 && it != ends_at.end() && it->second >= 3)
                    for (const auto& [w, i] : on_way[n])
                        for (const int step : {-1, 1}) begin(w, i, step, 75, 25);
            begin_rest();
            if (more.size() == was) break;
        }
        std::erase_if(more, [](const Run& r) { return r.n.size() < 2; });
        runs.insert(runs.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    }
    // how many pieces of street meet at each node
    for (const auto& r : runs) {
        for (std::size_t i = 0; i < r.n.size(); ++i) uses[r.n[i]] += i == 0 || i + 1 == r.n.size() ? 1 : 2;
    }
    // edges: runs cut at the nodes where streets meet (3 or more ends); ends of 2 runs are joined further down
    const auto bay_on = [&](std::int64_t a, std::int64_t b) { // (bus_bays.hpp) looking from a to b: 1 on the left, 2 on the right
        if (d.bays.empty()) return 0;
        const auto it = d.bays.find(edit_seg(a, b));
        return it == d.bays.end() ? 0 : a < b ? it->second : (it->second & 1) * 2 + (it->second >> 1 & 1);
    };
    std::vector<Edge> raw;
    for (const auto& r : runs) {
        std::size_t s = 0;
        for (std::size_t i = 1; i < r.n.size(); ++i) {
            if (i + 1 < r.n.size() && uses[r.n[i]] <= 2 && bay_on(r.n[i - 1], r.n[i]) == bay_on(r.n[i], r.n[i + 1])) continue;
            Edge e;
            e.osm.assign(r.n.begin() + static_cast<std::ptrdiff_t>(s), r.n.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            e.pts.assign(r.p.begin() + static_cast<std::ptrdiff_t>(s), r.p.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            e.tags = r.w->tags;
            e.way = e.way_a = e.way_b = r.w->id;
            if (const int bay = bay_on(r.n[i - 1], r.n[i])) {
                const int all = bay | bay_of(e.tags, left_hand);
                std::erase_if(e.tags, [](const auto& q) { return q.first == "bus_bay"; });
                e.tags.emplace_back("bus_bay", all == 3 ? "both" : all == 1 ? "left" : "right");
            }
            e.name = tag(e.tags, "name");
            e.highway = kind_of(e.tags);
            e.on_route = r.route;
            e.bridge = !tag(e.tags, "bridge").empty() && tag(e.tags, "bridge") != "no";
            e.tunnel = !tag(e.tags, "tunnel").empty() && tag(e.tags, "tunnel") != "no" && tag(e.tags, "tunnel") != "building_passage";
            e.layer = (std::clamp)(std::atoi(tag(e.tags, "layer").c_str()), -3, 5);
            if (e.bridge && e.layer <= 0) e.layer = 1;
            if (e.tunnel && e.layer >= 0) e.layer = -1;
            const std::string& ow = tag(e.tags, "oneway");
            e.roundabout = tag(e.tags, "junction") == "roundabout" || tag(e.tags, "junction") == "circular";
            e.oneway = ow == "yes" || ow == "1" || ow == "true" || ow == "-1" || e.roundabout ||
                       (e.highway == "motorway" && ow != "no");
            if (ow == "-1") {
                std::reverse(e.osm.begin(), e.osm.end());
                std::reverse(e.pts.begin(), e.pts.end());
                turn_cycle(e.tags);
            }
            open_contra(e);
            raw.push_back(std::move(e));
            s = i;
        }
    }
    // join two edges that only meet each other and are the same kind of street
    std::unordered_map<std::int64_t, std::vector<int>> at;
    for (int i = 0; i < static_cast<int>(raw.size()); ++i) {
        at[raw[static_cast<std::size_t>(i)].osm.front()].push_back(i);
        at[raw[static_cast<std::size_t>(i)].osm.back()].push_back(i);
    }
    std::vector<bool> dead(raw.size(), false);
    for (auto& [n, v] : at) {
        if (v.size() != 2 || v[0] == v[1]) continue;
        Edge& a = raw[static_cast<std::size_t>(v[0])];
        Edge& b = raw[static_cast<std::size_t>(v[1])];
        if (a.oneway != b.oneway || a.roundabout != b.roundabout || a.on_route != b.on_route || a.highway != b.highway ||
            a.layer != b.layer || a.bridge != b.bridge || a.tunnel != b.tunnel ||
            tag(a.tags, "lanes") != tag(b.tags, "lanes") || tag(a.tags, "turn:lanes") != tag(b.tags, "turn:lanes") ||
            tag(a.tags, "turn:lanes:forward") != tag(b.tags, "turn:lanes:forward") ||
            tag(a.tags, "turn:lanes:backward") != tag(b.tags, "turn:lanes:backward") || tag(a.tags, "placement") != tag(b.tags, "placement") ||
            tag(a.tags, "placement:forward") != tag(b.tags, "placement:forward") || tag(a.tags, "placement:backward") != tag(b.tags, "placement:backward"))
            continue;
        if (len(a.pts.front() - a.pts.back()) < 1e-6 || len(b.pts.front() - b.pts.back()) < 1e-6) continue;
        auto flip = [](Edge& e) {
            std::reverse(e.osm.begin(), e.osm.end());
            std::reverse(e.pts.begin(), e.pts.end());
            std::swap(e.way_a, e.way_b);
            for (auto& [k, v] : e.tags) { // (its lanes were told apart by the direction it was drawn in)
                if (const auto p = k.find(":forward"); p != std::string::npos) k.replace(p, 8, ":backward");
                else if (const auto q = k.find(":backward"); q != std::string::npos) k.replace(q, 9, ":forward");
                if (k.rfind("sidewalk", 0) == 0 || k.rfind("parking:", 0) == 0) { // (and its sides)
                    if (const auto l = k.find(":left"); l != std::string::npos) k.replace(l, 5, ":right");
                    else if (const auto r = k.find(":right"); r != std::string::npos) k.replace(r, 6, ":left");
                    if (k == "sidewalk" && (v == "left" || v == "right")) v = v == "left" ? "right" : "left";
                }
            }
            turn_cycle(e.tags);
            turn_contra(e.tags);
        };
        Edge ne = a;
        Edge nb = b;
        if (a.oneway) {
            if (a.osm.back() != n && b.osm.back() == n) std::swap(ne, nb);
            if (ne.osm.back() != n || nb.osm.front() != n) continue; // (two one-ways against each other)
        } else {
            if (ne.osm.back() != n) flip(ne);
            if (nb.osm.front() != n) flip(nb);
        }
        if (contra_of(ne.tags) != contra_of(nb.tags)) continue;
        if (bay_of(ne.tags, left_hand) != bay_of(nb.tags, left_hand)) continue; // (a bus bay begins or ends)
        // (a bus lane begins, ends or changes its place here: the first part's was laid along both of them)
        if (rank_of(ne.highway) < 3 && ne.highway != "service") {
            const RoadClass p = classify(ne, left_hand), q = classify(nb, left_hand);
            if ((p.bus_f != q.bus_f || p.bus_b != q.bus_b) && (std::min)(line_len(ne.pts), line_len(nb.pts)) > 25) continue;
        }
        if (ne.highway != "service" && no_walk(ne.tags) != no_walk(nb.tags)) { // a sidewalk begins or ends
            // (not at a zebra: a piece from one width to the other has none. Nor for a short stretch: as its longer part)
            const auto z = d.nodes.find(n);
            const double la = line_len(ne.pts), lb = line_len(nb.pts);
            if ((std::min)(la, lb) > 60 && (z == d.nodes.end() || tag(z->second.tags, "highway") != "crossing")) continue;
            if (lb > la) {
                std::erase_if(ne.tags, [](const auto& q) { return q.first.rfind("sidewalk", 0) == 0; });
                for (const auto& q : nb.tags)
                    if (q.first.rfind("sidewalk", 0) == 0) ne.tags.push_back(q);
            }
        }
        if (const std::string wide = tag(nb.tags, "feditor:avenue"); wide != tag(ne.tags, "feditor:avenue")) {
            // the town begins or ends: the road through the fields is not as broad as its avenue (at a zebra, or a short stretch: as above)
            const auto z = d.nodes.find(n);
            const double la = line_len(ne.pts), lb = line_len(nb.pts);
            if ((std::min)(la, lb) > 60 && (z == d.nodes.end() || tag(z->second.tags, "highway") != "crossing")) continue;
            if (lb > la) {
                std::erase_if(ne.tags, [](const auto& q) { return q.first == "feditor:avenue"; });
                if (!wide.empty()) ne.tags.emplace_back("feditor:avenue", wide);
            }
        }
        if (cycle_of(ne.tags) != cycle_of(nb.tags)) continue; // (its bike lane begins or ends here)
        if (ne.osm.front() == nb.osm.back()) { // (a closed ring stays two halves, a loop to turn round in is one)
            auto p = ne.pts;
            p.insert(p.end(), nb.pts.begin() + 1, nb.pts.end());
            if (ne.roundabout || !turning_loop(p)) continue;
        }
        if (surface_of(ne.tags) != surface_of(nb.tags) && line_len(nb.pts) > line_len(ne.pts)) { // (paved as its longer part is)
            const std::string s = tag(nb.tags, "surface");
            std::erase_if(ne.tags, [](const auto& q) { return q.first == "surface"; });
            if (!s.empty()) ne.tags.emplace_back("surface", s);
        }
        if (ne.name.empty()) ne.name = nb.name;
        ne.way_b = nb.way_b;
        ne.osm.insert(ne.osm.end(), nb.osm.begin() + 1, nb.osm.end());
        ne.pts.insert(ne.pts.end(), nb.pts.begin() + 1, nb.pts.end());
        const int ia = v[0], ib = v[1];
        for (const auto end : {nb.osm.back(), ne.osm.front()})
            for (int& k : at[end])
                if (k == ib) k = ia;
        raw[static_cast<std::size_t>(ia)] = std::move(ne);
        dead[static_cast<std::size_t>(ib)] = true;
        v.clear();
    }
    for (std::size_t i = 0; i < raw.size(); ++i)
        if (!dead[i] && line_len(raw[i].pts) > 0.5) net.edges.push_back(std::move(raw[i]));
    const auto rings = find_rings(net.edges, left_hand);
    // A road's way in and its way out of a ring, drawn apart and nobody said one-way: made so, or each was a street of both
    // ways whose mouth lay on the ring's own asphalt. Going round with the traffic the way out comes first.
    for (const auto& R : rings) {
        if (R.r > 26) continue;
        std::map<std::int64_t, std::vector<std::size_t>> to;
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const auto& e = net.edges[i];
            const bool a = R.nodes.count(e.osm.front()) > 0, b = R.nodes.count(e.osm.back()) > 0;
            if (!e.roundabout && a != b && line_len(e.pts) < 45) to[a ? e.osm.back() : e.osm.front()].push_back(i);
        }
        for (const auto& [n, v] : to) {
            if (v.size() != 2 || net.edges[v[0]].oneway || net.edges[v[1]].oneway) continue;
            const auto at_ring = [&](std::size_t i) { return norm((R.nodes.count(net.edges[i].osm.front()) ? net.edges[i].pts.front() : net.edges[i].pts.back()) - R.c); };
            const bool ahead = cross(at_ring(v[0]), at_ring(v[1])) > 0; // the second one is further round, turning left
            const std::size_t in = ahead != left_hand ? v[1] : v[0];
            for (const auto i : v) {
                auto& e = net.edges[i];
                if ((R.nodes.count(e.osm.front()) > 0) == (i == in)) {
                    std::reverse(e.osm.begin(), e.osm.end());
                    std::reverse(e.pts.begin(), e.pts.end());
                    std::swap(e.way_a, e.way_b);
                }
                e.oneway = true;
                std::erase_if(e.tags, [](const auto& t) { return t.first == "oneway" || t.first.rfind("lanes", 0) == 0 || t.first.rfind("turn", 0) == 0; });
                e.tags.emplace_back("oneway", "yes");
            }
        }
    }
    close_narrow_loops(net.edges, left_hand);
    start_beside(net.edges);
    // every street the curve it is, on through the crossings in the middle of a bend
    {
        std::unordered_map<std::int64_t, std::vector<std::pair<int, bool>>> ends;
        std::vector<std::vector<V2d>> was(net.edges.size());
        for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
            const auto& e = net.edges[static_cast<std::size_t>(i)];
            was[static_cast<std::size_t>(i)] = e.pts;
            ends[e.osm.front()].push_back({i, false});
            ends[e.osm.back()].push_back({i, true});
        }
        std::vector<char> circle(net.edges.size(), 0); // (a ring that is no circle - Hyde Park Corner - bends as any street)
        for (const auto& g : rings)
            for (const auto i : g.edges) circle[i] = g.round;
        const auto next_of = [&](int i, bool b) { // the point after the first one of edge i's end
            const auto& p = was[static_cast<std::size_t>(i)];
            for (std::size_t k = 1; k + 1 < p.size(); ++k)
                if (const V2d q = b ? p[p.size() - 1 - k] : p[k]; len(q - (b ? p.back() : p.front())) > 4) return q;
            return b ? p.front() : p.back();
        };
        const auto on = [&](int i, bool b, V2d& q) { // where the street goes on to past that end
            const auto& e = net.edges[static_cast<std::size_t>(i)];
            const V2d p = b ? e.pts.back() : e.pts.front(), d = norm(p - next_of(i, b));
            double best = 0.93;
            bool any = false;
            for (const auto& [j, jb] : ends[b ? e.osm.back() : e.osm.front()]) {
                const auto& o = net.edges[static_cast<std::size_t>(j)];
                if ((j == i && jb == b) || circle[static_cast<std::size_t>(j)] || (e.oneway && o.oneway && b == jb)) continue;
                const V2d n = next_of(j, jb);
                if (const double c = dot(d, norm(n - p)) + (o.name == e.name ? 0.02 : 0); c > best) best = c, q = n, any = true;
            }
            return any;
        };
        // a street that goes on, comes back over itself and goes on again (two ways drawn past each other): without the fold
        const auto unfold = [](std::vector<V2d> p) {
            const auto cosine = [&](std::size_t x, std::size_t m, std::size_t y) { return dot(norm(p[m] - p[x]), norm(p[y] - p[m])); };
            for (bool again = true; again;) {
                again = false;
                for (std::size_t x = 1; x + 2 < p.size() && !again; ++x) {
                    if (cosine(x - 1, x, x + 1) > -0.5) continue;
                    // it turns back at x; where does it turn forward again?
                    for (std::size_t y = x + 1; y + 1 < p.size() && y < x + 8; ++y) {
                        if (cosine(y - 1, y, y + 1) > -0.5) continue;
                        const V2d on = norm(p[x] - p[x - 1]);
                        if (dot(on, norm(p[y + 1] - p[y])) < 0.8 || len(p[x] - p[y]) > 80) break;
                        // what lies ahead of the last place before the fold stays
                        const V2d from = p[x - 1];
                        std::size_t to = y;
                        while (to + 1 < p.size() - 1 && dot(on, p[to] - from) < 2) ++to;
                        const double at = dot(on, p[to] - from);
                        if (at < 2) break;
                        log::info("routegen: a street folded over " + std::to_string(static_cast<int>(len(p[x] - p[y]))) + " m straightened out");
                        p.erase(p.begin() + static_cast<std::ptrdiff_t>(x), p.begin() + static_cast<std::ptrdiff_t>(to));
                        again = true;
                        break;
                    }
                }
            }
            return p;
        };
        std::vector<std::vector<V2d>> now(net.edges.size());
        int opened = 0;
        for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
            const auto& e = net.edges[static_cast<std::size_t>(i)];
            if (circle[static_cast<std::size_t>(i)]) continue;
            V2d a, b;
            const bool ha = on(i, false, a), hb = on(i, true, b);
            now[static_cast<std::size_t>(i)] = smooth_line(unfold(e.pts), ha ? &a : nullptr, hb ? &b : nullptr);
            // (a 12 m bus on the line's own; on the others the kerb inside a bend must still be one)
            const double least = e.on_route ? 12.5 : (std::max)(rank_of(e.highway) >= 1 ? 10.0 : 5.5, classify(e, left_hand).half() + 0.5);
            if (open_bends(now[static_cast<std::size_t>(i)], least, e.on_route ? 3.0 : 1.8)) ++opened;
        }
        // where the map cuts a street in the middle of a bend, both halves as one; and a hairpin as far as a bus needs it
        for (const auto& run : run_on(net.edges, [&](int i) {
                 const Edge& e = net.edges[static_cast<std::size_t>(i)];
                 return !circle[static_cast<std::size_t>(i)] && !e.bridge && !e.tunnel && (e.on_route || rank_of(e.highway) >= 1) && rank_of(e.highway) < 3 && now[static_cast<std::size_t>(i)].size() >= 2;
             })) {
            std::vector<V2d> line;
            std::vector<double> at;
            for (const auto& [i, against] : run) {
                auto p = now[static_cast<std::size_t>(i)];
                if (against) std::reverse(p.begin(), p.end());
                for (const V2d q : p)
                    if (line.empty() || len(q - line.back()) > 0.02) line.push_back(q);
                at.push_back(line_len(line));
            }
            const std::vector<V2d> old = line;
            if (!round_out(line, 12.5, hairpin(line) ? 4.5 : 3.0)) continue;
            ++opened;
            // cut again where each of them ended
            std::size_t seg = 1; // (from here on)
            V2d from = line.front();
            for (std::size_t k = 0; k < run.size(); ++k) {
                std::vector<V2d> p{from};
                std::size_t to = line.size() - 1;
                V2d end = line.back();
                if (k + 1 < run.size()) {
                    double s = 0;
                    V2d was_end = old.back();
                    for (std::size_t i = 1; i < old.size(); ++i) {
                        s += len(old[i] - old[i - 1]);
                        if (s >= at[k] - 0.02) { was_end = old[i]; break; }
                    }
                    double best = 1e9, run_s = 0;
                    for (std::size_t i = seg; i < line.size() && run_s < (at[k] - (k ? at[k - 1] : 0)) * 1.3 + 15; ++i) {
                        double q = 0;
                        const V2d a = i == seg ? from : line[i - 1];
                        if (const double g = seg_dist(was_end, a, line[i], &q); g < best) best = g, to = i, end = a + (line[i] - a) * q;
                        run_s += len(line[i] - a);
                    }
                }
                for (std::size_t i = seg; i < to; ++i)
                    if (len(line[i] - p.back()) > 0.02) p.push_back(line[i]);
                if (len(end - p.back()) > 0.02 || p.size() < 2) p.push_back(end);
                from = end, seg = to;
                if (run[k].second) std::reverse(p.begin(), p.end());
                now[static_cast<std::size_t>(run[k].first)] = std::move(p);
            }
        }
        for (std::size_t i = 0; i < now.size(); ++i)
            if (now[i].size() >= 2) net.edges[i].pts = std::move(now[i]);
        // where only two of them meet there is no crossing to hide a bend: they turn into each other
        for (const auto& [n, v] : ends) {
            if (v.size() != 2 || v[0].first == v[1].first) continue;
            Edge &x = net.edges[static_cast<std::size_t>(v[0].first)], &y = net.edges[static_cast<std::size_t>(v[1].first)];
            if (circle[static_cast<std::size_t>(v[0].first)] || circle[static_cast<std::size_t>(v[1].first)]) continue;
            std::vector<V2d> p = x.pts, q = y.pts;
            if (!v[0].second) std::reverse(p.begin(), p.end());
            if (v[1].second) std::reverse(q.begin(), q.end());
            if (!round_joint(p, q)) continue;
            if (!v[0].second) std::reverse(p.begin(), p.end());
            if (v[1].second) std::reverse(q.begin(), q.end());
            x.pts = std::move(p), y.pts = std::move(q);
        }
        if (opened) log::info("routegen: " + std::to_string(opened) + " streets with bends nobody could drive opened");
    }
    for (auto& e : net.edges) { // (measure() keeps off the ends of it)
        e.length = line_len(e.pts);
        if (measure && tag(e.tags, "lanes").empty() && tag(e.tags, "width").empty()) e.measured = measure(e);
    }
    one_width(net.edges);
    for (auto& e : net.edges) {
        e.cls = classify(e, left_hand);
        e.length = line_len(e.pts);
    }
    for (const auto& g : rings) { // (one width all the way round)
        const RoadClass* k = nullptr;
        for (const auto i : g.edges)
            if (const auto& c = net.edges[i].cls; !k || c.fwd > k->fwd || (c.fwd == k->fwd && c.rank > k->rank)) k = &c;
        const RoadClass c = *k;
        for (const auto i : g.edges) net.edges[i].cls = c;
    }
    fit_sidewalks(net);
    for (auto& e : net.edges) { // (the line's own are opened as wide as a bus needs them)
        const RoadClass was = e.cls;
        if (e.on_route || e.roundabout || e.old || !open_or_slim(e.pts, e.cls)) continue;
        e.length = line_len(e.pts), e.slim = was < e.cls || e.cls < was;
    }
    // Two streets that run on into each other with the same lanes: as wide on both sides, or every lane jumps a little
    // sideways there. The narrower one leads (it was made so for the room there is; a Metrobus' width is only assumed).
    {
        std::unordered_map<std::int64_t, std::vector<std::pair<int, bool>>> ends;
        for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
            const auto& e = net.edges[static_cast<std::size_t>(i)];
            ends[e.osm.front()].push_back({i, false});
            ends[e.osm.back()].push_back({i, true});
        }
        for (bool again = true; again;) {
            again = false;
            for (const auto& [n, v] : ends) {
                if (v.size() != 2 || v[0].first == v[1].first) continue;
                Edge &x = net.edges[static_cast<std::size_t>(v[0].first)], &y = net.edges[static_cast<std::size_t>(v[1].first)];
                RoadClass &p = x.cls, &q = y.cls;
                const bool flip = v[0].second == v[1].second; // drawn against each other
                if (x.roundabout || y.roundabout || p.lane_dm == q.lane_dm) continue;
                if (p.fwd != (flip ? q.back : q.fwd) || p.back != (flip ? q.fwd : q.back)) continue;
                if (std::abs(p.lane_dm - q.lane_dm) > 3 && p.bus_lane == q.bus_lane) continue; // (a real change of width)
                p.lane_dm = q.lane_dm = (std::min)(p.lane_dm, q.lane_dm);
                again = true;
            }
        }
    }

    const auto refuges = traffic_islands(d, fr);
    put_in_place(net, refuges);
    ramps_aside(net);
    broaden_bends(net, d, fr);
    const auto mids = split_at_lights(net, d, fr);

    // crossings: end nodes, the near ones made one
    std::unordered_map<std::int64_t, int> idx;
    std::vector<std::int64_t> ids;
    std::vector<V2d> np;
    std::vector<int> deg;
    auto node = [&](std::int64_t id, V2d p) {
        const auto [it, fresh] = idx.try_emplace(id, static_cast<int>(ids.size()));
        if (fresh) ids.push_back(id), np.push_back(p), deg.push_back(0);
        ++deg[static_cast<std::size_t>(it->second)];
        return it->second;
    };
    for (auto& e : net.edges) e.a = node(e.osm.front(), e.pts.front()), e.b = node(e.osm.back(), e.pts.back());
    const int N = static_cast<int>(ids.size());
    Uf uf(N);
    std::vector<int> ring(static_cast<std::size_t>(N), -1); // small roundabouts: every node of the ring one crossing
    std::map<int, const Edge*> mini;
    for (std::size_t g = 0; g < rings.size(); ++g) {
        const auto& R = rings[g];
        if (R.r > 26) continue; // (a large one: its ring is laid as streets)
        const int first = idx.at(*R.nodes.begin());
        for (const auto n : R.nodes) uf.join(first, idx.at(n)), ring[static_cast<std::size_t>(idx.at(n))] = static_cast<int>(g);
        // a road's way in and its way out, round an island at the mouth: as far as where they part
        std::map<int, int> meet;
        for (const auto& e : net.edges) {
            if (e.roundabout || !e.oneway || e.length > 45) continue;
            const bool a = R.nodes.count(e.osm.front()) > 0, b = R.nodes.count(e.osm.back()) > 0;
            if (a != b) meet[a ? e.b : e.a] |= a ? 1 : 2;
        }
        for (const auto& [n, k] : meet)
            if (k == 3 && deg[static_cast<std::size_t>(n)] <= 4 && len(np[static_cast<std::size_t>(n)] - R.c) < R.r + 40) uf.join(first, n), ring[static_cast<std::size_t>(n)] = static_cast<int>(g);
    }
    auto trim_at = 
[&](const std::vector<std::vector<std::pair<int, V2d>>>& arms, int c, const Edge& e, V2d dir) {
        // how far from the middle this street must stop so that its kerbs meet its neighbours' with a round corner
        const double w = e.cls.half();
        double t = 6.0;
        for (const auto& [oi, od] : arms[static_cast<std::size_t>(c)]) {
            const auto& o = net.edges[static_cast<std::size_t>(oi)];
            if (&o == &e && len(od - dir) < 1e-6) continue;
            const double ca = dot(od, dir), sa = std::fabs(cross(od, dir));
            if (ca < -0.94) continue; // (straight on)
            const double k = sa > 0.2 ? (o.cls.half() + w * ca) / sa : 24.0;
            t = (std::max)(t, k + 4.0);
        }
        return (std::min)(t, 30.0);
    };
    std::vector<std::vector<std::pair<int, V2d>>> arms;
    std::vector<V2d> cen(static_cast<std::size_t>(N));
    std::vector<double> crad(static_cast<std::size_t>(N));
    auto refresh = [&]() {
        std::vector<int> cnt(static_cast<std::size_t>(N), 0);
        std::fill(cen.begin(), cen.end(), V2d{});
        std::fill(crad.begin(), crad.end(), 0.0);
        for (int i = 0; i < N; ++i) {
            const auto r = static_cast<std::size_t>(uf.find(i));
            cen[r] = cen[r] + np[static_cast<std::size_t>(i)];
            ++cnt[r];
        }
        for (int i = 0; i < N; ++i)
            if (cnt[static_cast<std::size_t>(i)]) cen[static_cast<std::size_t>(i)] = cen[static_cast<std::size_t>(i)] * (1.0 / cnt[static_cast<std::size_t>(i)]);
        for (int i = 0; i < N; ++i) {
            const auto r = static_cast<std::size_t>(uf.find(i));
            crad[r] = (std::max)(crad[r], len(np[static_cast<std::size_t>(i)] - cen[r]));
        }
        arms.assign(static_cast<std::size_t>(N), {});
        for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
            auto& e = net.edges[static_cast<std::size_t>(i)];
            const int ca = uf.find(e.a), cb = uf.find(e.b);
            e.inner = ca == cb && (e.length < 60 || ring[static_cast<std::size_t>(e.a)] >= 0);
            if (e.inner) continue;
            arms[static_cast<std::size_t>(ca)].push_back({i, norm(e.pts[1] - e.pts[0])});
            arms[static_cast<std::size_t>(cb)].push_back({i, norm(e.pts[e.pts.size() - 2] - e.pts.back())});
        }
    };
    // A mapped island (no long median) right beside this street: what goes round it is one crossing, the island in it.
    const auto by_island = [&](const Edge& e) {
        for (const auto& q : refuges) {
            V2d lo = q.rim[0], hi = lo;
            double area = 0, gap = 1e9;
            for (std::size_t k = 0; k < q.rim.size(); ++k) {
                const V2d p = q.rim[k];
                lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y)};
                area += 0.5 * cross(p, q.rim[(k + 1) % q.rim.size()]);
            }
            if (std::fabs(area) < 8 || len(hi - lo) > 25 || len((lo + hi) * 0.5 - e.pts[0]) > e.length + 25) continue;
            for (const V2d p : q.rim)
                for (std::size_t k = 1; k < e.pts.size(); ++k) gap = (std::min)(gap, seg_dist(p, e.pts[k - 1], e.pts[k]));
            if (gap < e.cls.road_half() + 2.5) return true;
        }
        return false;
    };
    for (int it = 0; it < 6; ++it) {
        refresh();
        bool changed = false;
        for (auto& e : net.edges) {
            const int ca = uf.find(e.a), cb = uf.find(e.b);
            if (ca == cb || e.bridge || e.tunnel) continue;
            const bool ja = arms[static_cast<std::size_t>(ca)].size() >= 3, jb = arms[static_cast<std::size_t>(cb)].size() >= 3;
            if (!ja || !jb) continue;
            // (the next crossing after a roundabout is a crossing of its own)
            if (e.length > 14 && (ring[static_cast<std::size_t>(e.a)] >= 0 || ring[static_cast<std::size_t>(e.b)] >= 0)) continue;
            if (!apart.empty() && apart.count({(std::min)(e.osm.front(), e.osm.back()), (std::max)(e.osm.front(), e.osm.back())})) continue;
            const double ta = trim_at(arms, ca, e, norm(e.pts[1] - e.pts[0])) + crad[static_cast<std::size_t>(ca)] * 0.5;
            const double tb = trim_at(arms, cb, e, norm(e.pts[e.pts.size() - 2] - e.pts.back())) + crad[static_cast<std::size_t>(cb)] * 0.5;
            // (streets that leave at a narrow angle ask for thirty metres of mouth each: between two quiet corners that
            // made one field of asphalt of forty metres. Each keeps its own there, and what is between them is the street)
            if (e.length > 20.0 && e.cls.rank < 3 && (std::max)(ta, tb) > 22.0 && arms[static_cast<std::size_t>(ca)].size() == 3 && arms[static_cast<std::size_t>(cb)].size() == 3 && !by_island(e)) continue;
            // too short to be a street between two crossings
            if (e.length > ta + tb + 3.0 || e.length > 45.0) continue;
            if (len(cen[static_cast<std::size_t>(ca)] - cen[static_cast<std::size_t>(cb)]) * 0.5 +
                    (std::max)(crad[static_cast<std::size_t>(ca)], crad[static_cast<std::size_t>(cb)]) > 26.0)
                continue; // (it would swallow a whole block)
            // (nor where a longer street - a turning road round a triangle - would then leave the crossing and come back to it)
            if (std::any_of(net.edges.begin(), net.edges.end(), [&](const Edge& o) {
                    if (o.length < 60 || &o == &e) return false;
                    const int x = uf.find(o.a), y = uf.find(o.b);
                    return (x == ca && y == cb) || (x == cb && y == ca);
                }))
                continue;
            uf.join(ca, cb);
            changed = true;
        }
        if (!changed) break;
    }
    refresh();
    std::map<int, int> cid;
    for (int i = 0; i < N; ++i) {
        const int r = uf.find(i);
        const auto [it, fresh] = cid.try_emplace(r, static_cast<int>(net.clusters.size()));
        if (fresh) {
            net.clusters.emplace_back();
            net.clusters.back().c = cen[static_cast<std::size_t>(r)];
        }
        auto& c = net.clusters[static_cast<std::size_t>(it->second)];
        c.nodes.push_back(ids[static_cast<std::size_t>(i)]);
        if (const int g = ring[static_cast<std::size_t>(i)]; g >= 0) {
            const auto& R = rings[static_cast<std::size_t>(g)];
            c.round = c.roundabout ? c.round && c.c.x == R.c.x && c.c.y == R.c.y : R.round; // (two in one: no)
            c.roundabout = true;
            c.ring_r = R.r;
            c.ring_w = 2 * net.edges[R.edges.front()].cls.road_half();
            // (two lanes round only where the inner one has room to turn: on a small ring it went round on 3 m)
            c.ring_lanes = R.r - 0.25 * c.ring_w > 16.0 ? net.edges[R.edges.front()].cls.fwd : 1;
            if (R.round) c.c = R.c;
        }
        net.node_cluster[ids[static_cast<std::size_t>(i)]] = it->second;
    }
    for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
        auto& e = net.edges[static_cast<std::size_t>(i)];
        e.a = cid[uf.find(e.a)];
        e.b = cid[uf.find(e.b)];
        for (std::size_t k = 0; k + 1 < e.osm.size(); ++k) {
            net.seg_edge[{e.osm[k], e.osm[k + 1]}] = i * 2;
            net.seg_edge[{e.osm[k + 1], e.osm[k]}] = i * 2 + 1;
        }
        if (e.inner) continue;
        net.clusters[static_cast<std::size_t>(e.a)].edges.push_back(i);
        net.clusters[static_cast<std::size_t>(e.b)].edges.push_back(i);
    }
    for (auto& c : net.clusters) {
        if (c.roundabout || c.nodes.size() != 1 || c.edges.size() < 3) continue;
        const auto it = d.nodes.find(c.nodes[0]);
        if (it == d.nodes.end() || tag(it->second.tags, "highway") != "mini_roundabout") continue;
        c.roundabout = c.round = c.mini = true;
        c.ring_r = 4.5, c.ring_w = 5;
    }
    std::map<int, std::vector<int>> inside_of; // crossing -> the streets inside it
    for (int i = 0; i < static_cast<int>(net.edges.size()); ++i)
        if (net.edges[static_cast<std::size_t>(i)].inner) inside_of[net.edges[static_cast<std::size_t>(i)].a].push_back(i);
    const auto lit = has_light;
    std::vector<V2d> mapped_lights;
    for (const auto& [id, nd] : d.nodes)
        if (has_light(nd.tags)) mapped_lights.push_back(fr.to_plane(nd.lat, nd.lon));
    for (auto& c : net.clusters) {
        bool taper = false;
        if (c.edges.size() == 2 && c.nodes.size() == 1 && c.edges[0] != c.edges[1]) {
            // one street that runs on: with other lanes or another width, a short piece takes it from one to the other
            const auto &p = net.edges[static_cast<std::size_t>(c.edges[0])], &q = net.edges[static_cast<std::size_t>(c.edges[1])];
            const int me = static_cast<int>(&c - net.clusters.data());
            const bool flip = (p.b == me) == (q.b == me); // drawn against each other
            const auto& B = q.cls;
            const int f = flip ? B.back : B.fwd, k = flip ? B.fwd : B.back;
            const int pl = flip ? B.park_r_dm + B.cyc_r_dm : B.park_l_dm + B.cyc_l_dm;
            const double shift = (p.cls.road_half() - 0.1 * (p.cls.park_l_dm + p.cls.cyc_l_dm)) - (B.road_half() - 0.1 * pl); // of its lanes, sideways
            taper = (p.cls.fwd != f || p.cls.back != k || std::fabs(shift) > 0.45 || std::fabs(p.cls.half() - B.half()) > 0.6) && !p.cls.bus_lane && !B.bus_lane;
            // (a bay where cars park otherwise is a metre deeper: no step in the kerb)
            taper = taper || ((bay_of(p.tags, left_hand) != 0) != (bay_of(q.tags, left_hand) != 0) && !p.cls.bus_lane && !B.bus_lane);
            // (one of them was made narrower for its bend, maybe on one side only: no step in the kerb there either)
            if ((p.slim || q.slim) && !p.cls.bus_lane && !B.bus_lane)
                taper = taper || std::fabs(p.cls.road_half() - B.road_half()) > 0.2 || std::abs(p.cls.side_l_dm - (flip ? B.side_r_dm : B.side_l_dm)) > 6 || std::abs(p.cls.side_r_dm - (flip ? B.side_l_dm : B.side_r_dm)) > 6;
            c.joint = !taper;
            if (const auto m = mids.find(c.nodes[0]); m != mids.end()) c.mid = m->second.first, c.mid_cut = m->second.second, c.joint = false;
            // two streets that leave it the same way: where the map's edge cut the third one off, no crossing to make
            const V2d pd = p.a == me ? norm(p.pts[1] - p.pts[0]) : norm(p.pts[p.pts.size() - 2] - p.pts.back());
            const V2d qd = q.a == me ? norm(q.pts[1] - q.pts[0]) : norm(q.pts[q.pts.size() - 2] - q.pts.back());
            if (dot(pd, qd) > 0.7) c.joint = true, taper = false, c.mid = 0;
            // (a third street met there and is gone: what is left still turns into the other)
            else if (c.joint && !(p.roundabout && q.roundabout)) {
                Edge &x = net.edges[static_cast<std::size_t>(c.edges[0])], &y = net.edges[static_cast<std::size_t>(c.edges[1])];
                const bool xb = x.b == me, yb = y.b == me;
                std::vector<V2d> a = x.pts, b = y.pts;
                if (!xb) std::reverse(a.begin(), a.end());
                if (yb) std::reverse(b.begin(), b.end());
                if (len(a.back() - b.front()) < 0.01 && round_joint(a, b)) {
                    if (!xb) std::reverse(a.begin(), a.end());
                    if (yb) std::reverse(b.begin(), b.end());
                    x.pts = std::move(a), y.pts = std::move(b);
                    x.length = line_len(x.pts), y.length = line_len(y.pts);
                }
            }
        }
        std::vector<int> within;
        if (const auto it = inside_of.find(static_cast<int>(&c - net.clusters.data())); it != inside_of.end()) within = it->second;
        // the cuts, and the traffic lights (mapped on the crossing's node, or on each way just before it)
        for (const int ei : c.edges) {
            auto& e = net.edges[static_cast<std::size_t>(ei)];
            const int ci = static_cast<int>(&c - net.clusters.data());
            for (int side = 0; side < 2; ++side) {
                if ((side == 0 ? e.a : e.b) != ci) continue;
                std::vector<V2d> p = e.pts;
                if (side) std::reverse(p.begin(), p.end());
                double cut = 0;
                if (c.mid && !taper) {
                    cut = (std::min)(c.mid_cut, line_len(p) * 0.4);
                } else if ((c.edges.size() >= 2 || c.round) && !c.joint) {
                    std::vector<std::vector<std::pair<int, V2d>>> one(1);
                    for (const int oi : c.edges) {
                        const auto& o = net.edges[static_cast<std::size_t>(oi)];
                        if (o.a == ci) one[0].push_back({oi, norm(o.pts[1] - o.pts[0])});
                        if (o.b == ci) one[0].push_back({oi, norm(o.pts[o.pts.size() - 2] - o.pts.back())});
                    }
                    double want = trim_at(one, 0, e, norm(p[1] - p[0]));
                    if (c.round) want = (std::max)(want, c.ring_r + c.ring_w * 0.5 + (c.mini ? 4.0 : 7.0));
                    if (taper) {
                        const auto &x = net.edges[static_cast<std::size_t>(c.edges[0])].cls, &y = net.edges[static_cast<std::size_t>(c.edges[1])].cls;
                        want = (std::clamp)(4.0 + 3.0 * std::fabs(x.road_half() - y.road_half()), 6.0, 16.0) * (e.cls.rank >= 2 ? 1.5 : 1.0);
                    }
                    double s = 0;
                    const double l = line_len(p);
                    if (c.round || taper) {
                        // counted from the crossing's middle, along the street
                        while (s < l && [&] {
                            double k = s;
                            for (std::size_t i = 1; i < p.size(); ++i) {
                                const double sl = len(p[i] - p[i - 1]);
                                if (k <= sl) return len(p[i - 1] + (p[i] - p[i - 1]) * (sl > 0 ? k / sl : 0) - c.c) < want;
                                k -= sl;
                            }
                            return false;
                        }())
                            s += 0.5;
                    }
                    if (c.round) s = (std::max)(s, ring_clear(net, e, side == 1));
                    if (!taper && !c.mini) {
                        // as far as either of its sides still lies on another street of the crossing (or its sidewalk), and
                        // the corner's round
                        struct Other {
                            std::vector<V2d> p;
                            double l = 0, r = 0;
                            bool beside = false; // starts next to it, not at the same node
                        };
                        std::vector<Other> os;
                        for (const int oi : c.edges) {
                            const auto& o = net.edges[static_cast<std::size_t>(oi)];
                            for (int k = 0; k < 2; ++k) {
                                if ((k == 0 ? o.a : o.b) != ci || (oi == ei && k == side)) continue;
                                Other q{o.pts, o.cls.half_at(k ? 1 : -1), o.cls.half_at(k ? -1 : 1)};
                                if (k) std::reverse(q.p.begin(), q.p.end());
                                if (oi == ei) q.p = cut_line(q.p, 0, l * 0.45); // (a street that comes back to where it left)
                                q.beside = len(q.p.front() - p.front()) > 3;
                                os.push_back(std::move(q));
                            }
                        }
                        for (const int oi : within) {
                            const auto& o = net.edges[static_cast<std::size_t>(oi)];
                            os.push_back({o.pts, o.cls.half_at(-1), o.cls.half_at(1)});
                        }
                        const double hl = e.cls.half_at(side ? 1 : -1), hr = e.cls.half_at(side ? -1 : 1), top = (std::min)(60.0, e.a == e.b ? l * 0.45 : l);
                        double at = 0, last = 0;
                        std::size_t i = 1;
                        for (double k = 0; k <= top; k += 0.5) {
                            while (i + 1 < p.size() && k - at > len(p[i] - p[i - 1])) at += len(p[i] - p[i - 1]), ++i;
                            const V2d d = norm(p[i] - p[i - 1]), x = p[i - 1] + d * (k - at);
                            for (const V2d q : {x - right_of(d) * hl, x + right_of(d) * hr}) {
                                for (const auto& o : os) {
                                    double best = 1e9, run = 0;
                                    bool on = false;
                                    for (std::size_t j = 1; j < o.p.size() && run < 90; ++j) {
                                        // (an avenue's halves and the bus road between them are never quite apart: a kerb's
                                        // width over each other all along is none of the crossing's business)
                                        const double let = o.beside && dot(norm(o.p[j] - o.p[j - 1]), d) > 0.95 ? 1.2 : 0.0;
                                        double t = 0;
                                        const double g = seg_dist(q, o.p[j - 1], o.p[j], &t);
                                        run += len(o.p[j] - o.p[j - 1]);
                                        if (g >= best) continue;
                                        best = g;
                                        const bool left = cross(o.p[j] - o.p[j - 1], q - o.p[j - 1]) > 0;
                                        on = g < (left ? o.l : o.r) - let && !(t <= 0 && j == 1) && !(t >= 1 && j + 1 == o.p.size());
                                    }
                                    if (on) last = k;
                                }
                            }
                        }
                        // (round a ring: no use where the two never part before the street's other end)
                        if (!c.round || last + 4.0 < 0.45 * l) s = (std::max)({s, 6.0, last + 4.0});
                    }
                    // a slip road, a fork: the two go side by side for a long way before each has its own ground
                    if (!taper)
                        for (const int oi : c.edges) {
                            if (oi == ei) continue;
                            const auto& o = net.edges[static_cast<std::size_t>(oi)];
                            for (int os = 0; os < 2; ++os) {
                                if ((os == 0 ? o.a : o.b) != ci) continue;
                                std::vector<V2d> op = o.pts;
                                if (os) std::reverse(op.begin(), op.end());
                                if (len(op[0] - p[0]) > 3.0 || dot(norm(op[1] - op[0]), norm(p[1] - p[0])) < 0.75) continue;
                                const double need = o.cls.half() + e.cls.half() + 0.5, top = (std::min)(130.0, l * 0.8);
                                double at = 0, clear = -1, wide = 0;
                                std::size_t i = 1;
                                for (double k = 2; k < top; k += 2) {
                                    while (i + 1 < p.size() && k - at > len(p[i] - p[i - 1])) at += len(p[i] - p[i - 1]), ++i;
                                    const V2d x = p[i - 1] + norm(p[i] - p[i - 1]) * (k - at);
                                    double g = 1e9, run = 0;
                                    for (std::size_t j = 1; j < op.size() && run < 220; ++j) g = (std::min)(g, seg_dist(x, op[j - 1], op[j])), run += len(op[j] - op[j - 1]);
                                    if (g >= need) {
                                        clear = k;
                                        break;
                                    }
                                    if (g > wide + 0.15) wide = g, clear = k; // (never quite apart: where they are the most)
                                }
                                if (clear > s) s = clear;
                            }
                        }
                    cut = (std::min)(s, l);
                }
                (side ? e.cut_b : e.cut_a) = cut;
                double s = 0;
                const auto& on = e.osm;
                V2d was{};
                std::vector<LitNode> lamps;
                for (std::size_t i = 0; i < on.size() && !e.roundabout && s < 32; ++i) {
                    const auto it = d.nodes.find(on[side ? on.size() - 1 - i : i]);
                    if (it == d.nodes.end()) continue;
                    const V2d q = fr.to_plane(it->second.lat, it->second.lon);
                    if (i) s += len(q - was);
                    was = q;
                    if (s < 32 && lit(it->second.tags)) c.signals = true;
                    if (i && s < 32 && lit(it->second.tags)) lamps.push_back({s, light_for(d, e, on[side ? on.size() - 1 - i : i], side == 1), tag(it->second.tags, "highway") != "traffic_signals"});
                }
                // (they stop where the map has their light)
                if (c.mid == 3) { // (for those of one direction only)
                    const auto& nd = e.osm[side ? e.osm.size() - 1 : 0];
                    if (const int to = light_for(d, e, nd, side == 1); to != 0) {
                        const V2d in = norm(p[0] - p[1]); // towards it along this street
                        c.mid_to = to > 0 ? in : in * -1.0;
                    }
                }
                if (!lamps.empty() && !taper && !c.mid && !c.roundabout && c.edges.size() > 2 && (side ? e.cls.fwd : e.cls.back) > 0)
                    (side ? e.cut_b : e.cut_a) = (std::min)(stop_cut(cut, lamps, e.oneway), line_len(e.pts));
            }
        }
        for (const auto n : c.nodes) {
            const auto it = d.nodes.find(n);
            if (it != d.nodes.end() && lit(it->second.tags)) c.signals = true;
        }
        // two avenues that meet have lights, also where nobody mapped any
        std::set<std::string> big;
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.cls.rank == 2 && !e.name.empty()) big.insert(e.name);
        }
        if (big.size() >= 2 && !c.signals && !lights_mapped(mapped_lights, c.c)) c.signals = true;
        if ((c.edges.size() < 3 && !c.mid) || c.roundabout) c.signals = false;
        if (c.mid) c.signals = true;
    }
    // a short street between two crossings: what there is goes to each as it needs it
    for (auto& e : net.edges) {
        if (e.inner) continue;
        const double l = line_len(e.pts), room = l - (std::min)(3.0, l * 0.3), both = e.cut_a + e.cut_b;
        if (both <= room) continue;
        // (a roundabout first gets what keeps the mouth off its ring: a sidewalk lay across its outer lane)
        double a = (std::min)(ring_clear(net, e, false), e.cut_a), b = (std::min)(ring_clear(net, e, true), e.cut_b);
        if (a + b >= room) a = b = 0;
        const double k = (room - a - b) / (both - a - b);
        e.cut_a = a + (e.cut_a - a) * k, e.cut_b = b + (e.cut_b - b) * k;
        // what is left of a street too short to get off the ring at all: no sidewalk there on the side that lies on it
        for (const bool end : {false, true}) {
            const auto& c = net.clusters[static_cast<std::size_t>(end ? e.b : e.a)];
            if (!c.round || c.mini || e.pts.size() < 2) continue;
            const double cut = end ? l - e.cut_b : e.cut_a;
            double at = 0;
            for (std::size_t i = 1; i < e.pts.size(); ++i) {
                const V2d q = e.pts[i] - e.pts[i - 1];
                const double s = len(q);
                if (at + s < cut && i + 1 < e.pts.size()) {
                    at += s;
                    continue;
                }
                const V2d d = norm(q), x = e.pts[i - 1] + d * (cut - at) - c.c;
                const double ring = c.ring_r + c.ring_w * 0.5 + 0.3;
                if (len(x - right_of(d) * e.cls.half_at(-1)) < ring) e.cls.side_l_dm = 0;
                if (len(x + right_of(d) * e.cls.half_at(1)) < ring) e.cls.side_r_dm = 0;
                break;
            }
        }
    }
    if (only) { // (what is still left out at the crossings of the line and of its side streets' first block)
        int gone = 0;
        std::string which;
        std::set<std::int64_t> short_; // (of a long one only its beginning is there)
        for (const auto& e : net.edges) {
            if (e.osm.size() < 2) continue;
            if (e.osm.front() < 0) short_.insert(e.osm[1]);
            if (e.osm.back() < 0) short_.insert(e.osm[e.osm.size() - 2]);
        }
        // One pass over the ways, resolving nodes through a map: this log
        // line used to rescan every downloaded way for every route cluster.
        std::map<std::int64_t, std::size_t> route_node;
        for (std::size_t ci = 0; ci < net.clusters.size(); ++ci) {
            const auto& c = net.clusters[ci];
            if (std::none_of(c.edges.begin(), c.edges.end(), [&](int ei) {
                    return ei >= 0 && static_cast<std::size_t>(ei) < net.edges.size() && net.edges[static_cast<std::size_t>(ei)].on_route;
                }))
                continue;
            for (const auto n : c.nodes) route_node.try_emplace(n, ci);
        }
        for (const OWay* w : ways) {
            if (!drivable(w->tags) || side_way(w->tags) || tag(w->tags, "tunnel") == "yes") continue;
            for (std::size_t i = 0; i < w->nodes.size(); ++i) {
                const auto at = route_node.find(w->nodes[i]);
                if (at == route_node.end()) continue;
                for (const int s : {-1, 1}) {
                    const auto k = static_cast<std::ptrdiff_t>(i) + s;
                    if (k < 0 || k >= static_cast<std::ptrdiff_t>(w->nodes.size())) continue;
                    const auto o = w->nodes[static_cast<std::size_t>(k)];
                    if (net.seg_edge.count({w->nodes[i], o}) || dropped(w->nodes[i], o) || short_.count(w->nodes[i])) continue;
                    if (++gone <= 12) which += " " + std::to_string(w->id) + "@" + std::to_string(at->second);
                }
            }
        }
        log::info("routegen: streets left out at the line's crossings: " + std::to_string(gone) + which);
    }
    return net;
}

namespace {

std::vector<V2d> cut_line(const std::vector<V2d>& p, double from, double to) {
    std::vector<V2d> o;
    double s = 0;
    for (std::size_t i = 1; i < p.size(); ++i) {
        const double l = len(p[i] - p[i - 1]);
        if (l < 1e-9) continue;
        if (s + l > from && s < to) {
            if (o.empty()) o.push_back(p[i - 1] + (p[i] - p[i - 1]) * ((std::max)(0.0, from - s) / l));
            o.push_back(p[i - 1] + (p[i] - p[i - 1]) * ((std::min)(l, to - s) / l));
        }
        s += l;
    }
    return o;
}

} // namespace

double ring_clear(const Network& n, const Edge& e, bool b) {
    const int ci = b ? e.b : e.a;
    if (ci < 0 || e.pts.size() < 2) return 0;
    const auto& c = n.clusters[static_cast<std::size_t>(ci)];
    if (!c.round || c.mini) return 0;
    const double off = c.ring_r + c.ring_w * 0.5 + 1.0, hl = e.cls.half_at(b ? 1 : -1), hr = e.cls.half_at(b ? -1 : 1);
    std::vector<V2d> p = e.pts;
    if (b) std::reverse(p.begin(), p.end());
    double at = 0;
    for (std::size_t i = 1; i < p.size() && at < 80; ++i) {
        const double l = len(p[i] - p[i - 1]);
        if (l < 1e-9) continue;
        const V2d d = (p[i] - p[i - 1]) * (1 / l), r = right_of(d);
        for (double s = 0; s < l; s += 0.5) {
            const V2d x = p[i - 1] + d * s - c.c;
            if (len(x - r * hl) >= off && len(x + r * hr) >= off && len(x) >= off) return at + s;
        }
        at += l;
    }
    return 0; // (it never leaves the ring)
}

void lay_pieces(Network& n, const std::function<double(V2d)>& height) {
    for (auto& c : n.clusters) {
        c.z = height(c.c);
        double z = 0, k = 0;
        for (const int ei : c.edges) {
            const auto& e = n.edges[static_cast<std::size_t>(ei)];
            if (e.grade.empty()) continue;
            const bool b = &n.clusters[static_cast<std::size_t>(e.b)] == &c;
            z += b ? e.grade.back() : e.grade.front(), k += 1;
        }
        if (k > 0) c.z = z / k;
    }
    for (auto& e : n.edges) {
        e.pieces.clear();
        if (e.inner) continue;
        e.line = cut_line(e.pts, e.cut_a, line_len(e.pts) - e.cut_b);
        if (e.line.size() < 2) continue;
        auto raw = fit_arcs(e.line, 0.12);
        // (what is left between two crossings, a few metres: straight, not two arcs of a radius nobody could drive)
        if (const V2d a = e.line.front(), b = e.line.back(); raw.size() > 1 && line_len(e.line) < 5.0 && len(b - a) > 1.0 && !n.clusters[static_cast<std::size_t>(e.a)].joint && !n.clusters[static_cast<std::size_t>(e.b)].joint)
            raw.assign(1, Arc{a, norm(b - a), len(b - a), 0.0});
        double s = 0;
        const bool lifted = e.span || std::any_of(e.lift.begin(), e.lift.end(), [](double z) { return std::fabs(z) > 0.05; });
        double pmax = !e.rail_over.empty() ? 8.0 : lifted || !e.over.empty() ? 20.0 : 60.0; // (a track's deck is narrow: no more of it without its cutting's edge)
        if (pmax > 30.0 && e.grade.size() > 2) { // (a profile that bends: one cubic over 60 m would miss it)
            const double all = line_len(e.pts);
            for (double q = 0; q <= all && pmax > 30.0; q += 5.0)
                if (const double a = (std::max)(0.0, q - 15), b = (std::min)(all, q + 15); b - a > 20 &&
                    std::fabs(e.base_at(q, height) - e.base_at(a, height) - (e.base_at(b, height) - e.base_at(a, height)) * (q - a) / (b - a)) > 0.12) pmax = 25.0;
        }
        std::vector<int> parts;
        int joints = -1;
        for (const auto& q : raw) {
            parts.push_back((std::max)(1, static_cast<int>(std::ceil(q.len / (std::min)(pmax, q.r != 0 ? 40.0 : 60.0)))));
            joints += parts.back();
        }
        // (a bus that comes in by the kerb and leaves by the far side goes one lane over at each joint: an avenue a line
        // takes has as many as that needs, where there is room)
        for (const int want = e.on_route ? (std::max)(e.cls.fwd, e.cls.back) : 0; joints < want; ++joints) {
            std::size_t big = 0;
            for (std::size_t i = 1; i < raw.size(); ++i)
                if (raw[i].len / parts[i] > raw[big].len / parts[big]) big = i;
            if (raw.empty() || raw[big].len / (parts[big] + 1) < 5.0) break;
            ++parts[big];
        }
        for (std::size_t ri = 0; ri < raw.size(); ++ri) {
            const auto& q = raw[ri];
            const int k = parts[ri];
            const double l = q.len / k;
            V2d p = q.p, d = q.d;
            for (int i = 0; i < k; ++i) {
                Piece pc;
                pc.p = p;
                pc.heading = heading_of(d);
                pc.length = l;
                pc.radius = q.r;
                pc.s0 = s;
                e.pieces.push_back(pc);
                s += l;
                if (q.r == 0) p = p + d * l;
                else {
                    const V2d o = p + right_of(d) * q.r;
                    const double a = -l / q.r, ca = std::cos(a), sa = std::sin(a);
                    const V2d u = p - o;
                    p = o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
                    d = {d.x * ca - d.y * sa, d.x * sa + d.y * ca};
                }
            }
        }
        e.length = s;
        // heights: the smoothed ground at every joint, its slope along the street there
        auto pt = [&](double q) {
            q = (std::clamp)(q, 0.0, s);
            for (const auto& pc : e.pieces)
                if (q <= pc.s0 + pc.length + 1e-6) {
                    const double x = q - pc.s0;
                    const V2d d = dir_of_heading(pc.heading);
                    if (pc.radius == 0) return pc.p + d * x;
                    const V2d o = pc.p + right_of(d) * pc.radius;
                    const double a = -x / pc.radius, ca = std::cos(a), sa = std::sin(a);
                    const V2d u = pc.p - o;
                    return o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
                }
            return e.line.back();
        };
        const double full = line_len(e.pts), scale = s > 0 ? (full - e.cut_a - e.cut_b) / s : 1.0;
        auto along = [&](double q) { return e.cut_a + q * scale; }; // place on the laid line -> on the mapped one
        auto z_at = [&](double q) { return (e.span || !e.grade.empty() ? e.base_at(along(q), height) : height(pt(q))) + e.lift_at(along(q)); };
        auto slope = [&](double q) {
            // (at a mouth as the crossing is tilted: its plane goes on for 5 m)
            const double w = !e.grade.empty() && (q < 1 || q > s - 1) ? 4.5 : 12.0;
            const double a = (std::max)(0.0, q - w), b = (std::min)(s, q + w);
            return b - a > 1 ? (std::clamp)((z_at(b) - z_at(a)) / (b - a), -0.25, 0.25) : 0.0;
        };
        for (auto& pc : e.pieces) {
            pc.z = z_at(pc.s0);
            pc.z1 = z_at(pc.s0 + pc.length);
            const double mid = along(pc.s0 + pc.length * 0.5);
            pc.lift = e.lift_at(mid);
            // walls only where there is something to hold: a low ramp with nothing beside it is a bank, the ground follows it
            const double q0 = along(pc.s0), q1 = along(pc.s0 + pc.length);
            pc.kind = e.bridge && pc.lift > -0.5 ? 1 : pc.lift > 1.5 || (pc.lift > 0.5 && e.drops(q0, q1)) ? 2 : 0;
            const bool below = std::any_of(e.under.begin(), e.under.end(), [&](const auto& u) { return std::fabs(u.first - mid) < u.second + pc.length * 0.5; });
            if (pc.lift < -1.2 || (pc.lift < -0.5 && below)) {
                int n = (std::min)(30, static_cast<int>(std::lround(-pc.lift * 2.0))); // (from 41 on it is the roofed kind)
                for (const auto& [at, half] : e.under)
                    if (n > 0 && std::fabs(at - mid) < half + pc.length * 0.5) n = -(std::max)(1, n - 3); // (its walls end below the deck)
                pc.kind = n > 0 ? 10 + n : 40 - n;
            }
            for (const auto& [at, half] : e.over)
                if (std::fabs(at - mid) < half + pc.length * 0.5) pc.kind = 1;
            if (e.tunnel) { // (closed over as soon as a bus fits: before that it is a cutting)
                const double q = pc.s0 + pc.length * 0.5;
                const auto over = [&](double at) { return static_cast<int>(std::lround((height(pt(at)) - z_at(at) - (below ? 1.2 : 0.1)) * 2.0)); };
                if (const int n = over(q); n >= 10) { // (its flat lid no higher than the ground at either end: the hill's own slope goes over it, Gen::add_tunnels)
                    const int least = (std::min)({n, over(pc.s0), over(pc.s0 + pc.length)});
                    pc.kind = 100 + (std::clamp)(least, 10, 60);
                }
            }
            pc.g0 = slope(pc.s0);
            pc.g1 = slope(pc.s0 + pc.length);
        }
    }
    open_sides(n);
}

void bend_sheets(std::vector<double>& z, const std::vector<char>& fixed, const std::vector<SheetPoint>& pts) {
    const auto part = [](const SheetPoint& p) { return std::array<double, 4>{(1 - p.u) * (1 - p.v), p.u * (1 - p.v), (1 - p.u) * p.v, p.u * p.v}; };
    const auto sheet = [&](const SheetPoint& p) {
        const auto w = part(p);
        double h = 0;
        for (std::size_t i = 0; i < 4; ++i) h += w[i] * z[static_cast<std::size_t>(p.c[i])];
        return h;
    };
    std::vector<std::vector<std::pair<int, int>>> of(z.size()); // a corner's points, and which corner it is to them
    std::vector<std::set<int>> beside(z.size());
    for (std::size_t i = 0; i < pts.size(); ++i)
        for (int k = 0; k < 4; ++k) {
            const auto c = static_cast<std::size_t>(pts[i].c[static_cast<std::size_t>(k)]);
            of[c].push_back({static_cast<int>(i), k});
            beside[c].insert({pts[i].c[static_cast<std::size_t>(k ^ 1)], pts[i].c[static_cast<std::size_t>(k ^ 2)]});
        }
    for (int turn = 0; turn < 300; ++turn) {
        double most = 0;
        for (std::size_t c = 0; c < z.size(); ++c) {
            if (fixed[c] || of[c].empty()) continue;
            double a = 0, b = 0;
            for (const int n : beside[c]) a += 0.05, b += 0.05 * (z[static_cast<std::size_t>(n)] - z[c]); // (level where no water says otherwise)
            for (const auto& [i, k] : of[c]) {
                const auto& p = pts[static_cast<std::size_t>(i)];
                const double e = p.z - sheet(p), w = part(p)[static_cast<std::size_t>(k)];
                if (!p.wet && e >= 0) continue;
                const double heavy = e < 0 ? 4 : 1; // (trees and banks lift the heights, nothing lowers them)
                a += heavy * w * w, b += heavy * w * e;
            }
            const double d = b / a;
            z[c] += d, most = (std::max)(most, std::fabs(d));
        }
        if (most < 0.005) break;
    }
    std::map<std::array<int, 4>, std::vector<double>> over;
    for (const auto& p : pts)
        if (!p.wet) over[p.c].push_back(sheet(p) - p.z);
    std::vector<double> down(z.size(), 0);
    for (auto& [c, e] : over) { // no pools beside the river
        std::sort(e.begin(), e.end());
        if (const double d = e[e.size() * 97 / 100]; d > 0.3)
            for (const int i : c) down[static_cast<std::size_t>(i)] = (std::max)(down[static_cast<std::size_t>(i)], d);
    }
    for (std::size_t c = 0; c < z.size(); ++c)
        if (!fixed[c]) z[c] -= down[c];
}

void share_lifts(std::vector<std::vector<double>>& lift, const std::vector<double>& step, const std::vector<LiftJoin>& joins) {
    const auto raise = [&](std::size_t r, std::size_t at, double h) {
        for (std::size_t i = 0; i < lift[r].size(); ++i)
            lift[r][i] = (std::max)(lift[r][i], h - 0.025 * std::fabs(static_cast<double>(i) - static_cast<double>(at)) * step[r]);
    };
    for (int round = 0; round < 8; ++round) { // (never above the highest there is: it comes to rest)
        bool more = false;
        for (const auto& j : joins) {
            const auto& o = lift[j.other];
            const double a = lift[j.run][j.at], b = o[j.i] + (o[j.i + 1] - o[j.i]) * j.f;
            if (std::fabs(a - b) < 0.02) continue;
            if (b > a) raise(j.run, j.at, b);
            else raise(j.other, j.i, a), raise(j.other, j.i + 1, a);
            more = true;
        }
        if (!more) break;
    }
}

std::vector<std::vector<SignalAxis>> signal_axes(const Network& n) {
    const std::size_t N = n.clusters.size();
    std::vector<std::vector<SignalAxis>> out(N);
    std::vector<std::size_t> of(N);
    for (std::size_t i = 0; i < N; ++i) of[i] = i;
    const auto root = [&](std::size_t i) {
        while (of[i] != i) i = of[i];
        return i;
    };
    const auto lit = [&](int c) {
        if (c < 0) return false;
        const auto& q = n.clusters[static_cast<std::size_t>(c)];
        return q.signals && !q.old && !q.joint && !q.roundabout && (q.mid || q.edges.size() >= 3);
    };
    // one: so near each other that no more than a few cars stand between them
    for (const auto& e : n.edges) {
        if (e.inner || e.a == e.b || !lit(e.a) || !lit(e.b)) continue;
        const bool mid = n.clusters[static_cast<std::size_t>(e.a)].mid || n.clusters[static_cast<std::size_t>(e.b)].mid;
        if (line_len(e.pts) - e.cut_a - e.cut_b > (mid ? 55 : 22)) continue;
        if (const auto x = root(static_cast<std::size_t>(e.a)), y = root(static_cast<std::size_t>(e.b)); x != y) of[(std::max)(x, y)] = (std::min)(x, y);
    }
    struct Arm {
        V2d d;
        int in = 0;
        std::size_t c = 0;
        int axis = 0;
    };
    std::map<std::size_t, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < N; ++i)
        if (lit(static_cast<int>(i))) groups[root(i)].push_back(i);
    for (const auto& [r0, in] : groups) {
        const bool own = in.size() < 2 && !n.clusters[in[0]].mid; // (one by itself: its own two stages do, unless it has but one)
        std::vector<Arm> arms;
        bool ok = in.size() <= 8;
        for (const auto c : in)
            for (const int ei : n.clusters[c].edges) {
                const auto& e = n.edges[static_cast<std::size_t>(ei)];
                ok = ok && !e.cls.bus_lane && e.a != e.b; // (a metrobus has its own light, and stages for who turns over it)
                const bool b = e.b == static_cast<int>(c);
                std::vector<V2d> p = e.pts;
                if (b) std::reverse(p.begin(), p.end());
                const double at = b ? e.cut_b : e.cut_a;
                double s = 0;
                V2d d = norm(p[1] - p[0]);
                for (std::size_t i = 1; i < p.size() && s <= at + 0.5; ++i) s += len(p[i] - p[i - 1]), d = norm(p[i] - p[i - 1]);
                if (const int k = b ? e.cls.fwd : e.cls.back; k > 0) arms.push_back({d, k, c, -1});
            }
        std::stable_sort(arms.begin(), arms.end(), [](const Arm& a, const Arm& b) { return a.in > b.in; });
        // (all who come in do so along one line, as where two one-way streets become one: a single stage is no light at all)
        if (own && (arms.empty() || std::any_of(arms.begin(), arms.end(), [&](const Arm& a) { return std::fabs(dot(a.d, arms[0].d)) < 0.82; }))) continue;
        std::vector<SignalAxis> ax;
        std::vector<int> most;
        for (auto& a : arms) {
            double best = 0.77;
            for (std::size_t k = 0; k < ax.size(); ++k)
                if (const double q = std::fabs(dot(ax[k].d, a.d)); q > best) best = q, a.axis = static_cast<int>(k);
            if (a.axis < 0) a.axis = static_cast<int>(ax.size()), ax.push_back({a.d, 1, 15}), most.push_back(a.in);
        }
        for (auto& a : arms) { // (the nearest of them all)
            for (std::size_t k = 0; k < ax.size(); ++k)
                if (std::fabs(dot(ax[k].d, a.d)) > std::fabs(dot(ax[static_cast<std::size_t>(a.axis)].d, a.d)) + 1e-9) a.axis = static_cast<int>(k);
            most[static_cast<std::size_t>(a.axis)] = (std::max)(most[static_cast<std::size_t>(a.axis)], a.in);
        }
        for (const auto& a : arms)
            for (const auto& b : arms) ok = ok && (a.c != b.c || a.axis != b.axis || std::fabs(dot(a.d, b.d)) > 0.74);
        if (!ok || ax.empty() || ax.size() > 3) {
            ax.clear();
            // (each on its own again; a light in the middle of a block still needs its walkers' time)
            for (const auto c : in)
                for (const auto& a : arms)
                    if (n.clusters[c].mid && a.c == c && out[c].empty()) out[c] = {{a.d, 1, 15}, {right_of(a.d), 0.3, 15}};
        } else {
            for (std::size_t k = 0; k < ax.size(); ++k) ax[k].share = 1.0 + 0.3 * (most[k] - 1);
            if (ax.size() == 1) ax.push_back({right_of(ax[0].d), 0.3, 15});
            for (const auto c : in) out[c] = ax;
        }
    }
    // time to walk over: at 1.2 m a second, and 8 s to set out
    std::map<std::size_t, std::vector<double>> least;
    for (const auto& [r0, in] : groups)
        for (const auto c : in) {
            auto& m = least[r0];
            if ((!n.clusters[c].mid && in.size() > 1) || out[c].empty()) continue;
            const auto& e = n.edges[static_cast<std::size_t>(n.clusters[c].edges[0])];
            const V2d d = e.b == static_cast<int>(c) ? norm(e.pts.back() - e.pts[e.pts.size() - 2]) : norm(e.pts[1] - e.pts[0]);
            m.resize(out[c].size(), 15.0);
            std::size_t own = 0;
            for (std::size_t k = 1; k < out[c].size(); ++k)
                if (std::fabs(dot(out[c][k].d, d)) > std::fabs(dot(out[c][own].d, d))) own = k;
            for (std::size_t k = 0; k < m.size(); ++k)
                if (k != own) m[k] = (std::max)(m[k], std::ceil(2 * e.cls.road_half() / 1.2 + 8));
        }
    for (const auto& [r0, in] : groups)
        for (const auto c : in)
            for (std::size_t k = 0; k < out[c].size() && k < least[r0].size(); ++k) out[c][k].least = least[r0][k];
    return out;
}

std::vector<Step> steps_of(const Network& n, const std::vector<std::int64_t>& route) {
    std::vector<Step> out;
    for (std::size_t i = 0; i + 1 < route.size(); ++i) {
        const auto it = n.seg_edge.find({route[i], route[i + 1]});
        if (it == n.seg_edge.end()) {
            if (!out.empty() && out.back().edge >= 0) out.push_back({-1, true}); // a gap
            continue;
        }
        const Step s{it->second / 2, (it->second & 1) == 0};
        if (n.edges[static_cast<std::size_t>(s.edge)].inner) continue;
        if (!out.empty() && out.back().edge == s.edge && out.back().fwd == s.fwd) continue;
        out.push_back(s);
    }
    while (!out.empty() && out.back().edge < 0) out.pop_back();
    return out;
}

} // namespace omsi::routegen
