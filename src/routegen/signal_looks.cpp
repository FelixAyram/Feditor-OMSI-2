#include "routegen/signal_looks.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace omsi::routegen {

namespace {
bool in(const std::string& cc, const char* list) { return cc.size() == 2 && std::strstr(list, cc.c_str()) != nullptr; }
} // namespace

SignalLook signal_look(const std::string& code, double lat, double lon) {
    SignalLook l;
    l.cc = code;
    for (char& c : l.cc) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    const std::string& cc = l.cc;
    auto& p = l.place;
    p.real = true, p.gap = 1.3f;
    const Rgb steel{146, 150, 152}, dark{58, 61, 64}, green{38, 66, 54}, yellow{226, 172, 28}, black{30, 31, 33};
    l.post = steel, l.box = black;
    // the continent of Europe: on this side of the crossing, over the lanes too where there are three
    p.near_side = true, p.beyond = 0, p.arm_lanes = 3, p.arm_far = false, p.both_lanes = 3;
    if (in(cc, "DE AT CH LI PL CZ SK HU SI HR BA RS ME MK AL XK EE LV LT SE NO DK FI IS RU UA BY MD KZ GE AM AZ IL TR AR")) l.red_yellow = 1.f; // (red and yellow together before the green)
    if (in(cc, "DE AT CH LI")) l.box = {40, 44, 42};
    if (in(cc, "FR MC BE LU NL ES AD MA TN DZ SN CI")) l.low = true;
    if (in(cc, "NL PL CZ SK HU SE NO FI IL HR SI RS LT LV EE")) l.board = SignalLook::edged;
    if (in(cc, "HU DK ES AD IT SM GR CY RU UA BY KZ RO BG MD RS IL")) p.beyond = 1, p.far_lanes = 2; // (said again past the crossing, on the wider streets)
    if (in(cc, "IT SM")) l.box = green, l.yellow = 4.f;
    if (in(cc, "FR MC")) l.post = dark;
    if (in(cc, "RU BY KZ")) l.board = SignalLook::white;
    if (in(cc, "RU UA BY KZ RO BG MD GE AM AZ")) l.count = 2;
    if (in(cc, "PL ES PT HU RS LT")) l.count = 1;
    if (cc == "TR") p.beyond = 1, p.far_lanes = 1, p.arm_far = true, l.count = 2;
    // Britain and Ireland: at the line, and on the back of the post across
    if (in(cc, "GB IM JE GG GI HK IE MT")) {
        p.beyond = 2, p.far_lanes = 1, p.arm_lanes = 0, p.both_lanes = 2;
        l.board = SignalLook::edged, l.red_yellow = cc == "IE" ? 0.f : 2.f;
        if (cc == "HK") l.button = false;
    }
    if (in(cc, "AU NZ PG FJ")) p.beyond = 2, p.far_lanes = 1, p.arm_lanes = 3, p.arm_far = false, l.board = SignalLook::plain, l.yellow = 4.f;
    if (in(cc, "ZA NA BW ZW ZM")) p.beyond = 1, p.far_lanes = 1, p.arm_lanes = 3, p.arm_far = true, l.board = SignalLook::edged, l.post = yellow;
    // North America: past the crossing, a head for each lane
    if (in(cc, "US CA PR GU VI")) {
        p.near_side = false, p.beyond = 1, p.far_lanes = 1, p.arm_lanes = 1, p.arm_far = p.per_lane = true, p.both_lanes = 0, p.far_most = 62.f;
        l.big = true, l.walker = SignalLook::hand, l.count = 1, l.yellow = 4.f, l.box = yellow, l.board = SignalLook::plain;
        const bool west = cc == "US" && lon < -114 && lat < 42, new_york = cc == "US" && lat > 40.4 && lat < 41 && lon > -74.3 && lon < -73.6;
        if (west) l.box = black;
        if (new_york) l.board = SignalLook::no_board, l.post = {74, 78, 76};
        if (cc == "CA") l.board = lon < -80 || lat < 45 ? SignalLook::yellow_board : SignalLook::plain, l.lying = lon > -79 && lat > 45 && lon < -64;
    }
    // the rest of the Americas: on both sides
    if (in(cc, "AR UY PY BO BR CL PE EC CO VE GY SR PA CR NI HN SV GT BZ MX CU DO HT JM TT")) {
        p.beyond = 1, p.far_lanes = 1, p.arm_lanes = 3, p.arm_far = true, p.far_most = 55.f;
        l.count = in(cc, "AR MX BR CL CO PE EC PA") ? 1 : 0;
        if (cc == "AR") l.walker = SignalLook::white_man, l.post = dark, l.old_ones = 0.3f;
        if (in(cc, "BR CL")) l.board = SignalLook::edged;
        if (in(cc, "CO EC VE")) l.box = yellow;
        if (in(cc, "BR MX CO")) p.arm_lanes = 2;
    }
    // East Asia: past the crossing, over the road
    if (in(cc, "CN JP KR TW MO")) {
        p.near_side = false, p.beyond = 1, p.far_lanes = 1, p.arm_lanes = cc == "CN" || cc == "MO" ? 2 : 1, p.arm_far = true, p.both_lanes = 0, p.far_most = 80.f;
        l.big = true, l.button = false;
        l.lying = cc != "CN" && cc != "MO";
        l.count = cc == "JP" ? 0 : cc == "CN" ? 2 : 1;
        if (cc == "JP") l.box = {196, 198, 196}, l.post = {176, 178, 176};
        if (cc == "CN") l.post = {190, 194, 196};
    }
    if (in(cc, "TH VN MY SG ID PH IN LK PK BD KH LA MM")) {
        p.beyond = 1, p.far_lanes = 1, p.arm_lanes = 3, p.arm_far = true, p.far_most = 60.f;
        l.count = cc == "SG" ? 1 : 2, l.board = in(cc, "TH SG MY") ? SignalLook::edged : SignalLook::no_board;
    }
    if (in(cc, "AE SA QA KW BH OM JO EG LB IQ IR")) p.near_side = false, p.beyond = 1, p.far_lanes = 1, p.arm_lanes = 2, p.arm_far = true, p.far_most = 70.f, l.big = true;
    return l;
}

bool old_signals(const SignalLook& l, std::int64_t id) {
    auto h = static_cast<std::uint64_t>(id) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 31;
    return static_cast<float>(h % 1000) < l.old_ones * 1000.f;
}

void ask_signals(const SignalLook& l, editor::JunctionSignalParams& p) {
    if (!l.place.real) return;
    p.place = l.place;
    p.yellow = l.yellow, p.red_yellow = l.red_yellow, p.all_red = l.all_red;
    p.far_side = p.clear_poles = false; // (the posts' own rules)
}

int light_for(const OsmData& d, const Edge& e, std::int64_t n, bool b) {
    const auto it = d.nodes.find(n);
    if (it == d.nodes.end()) return 0;
    const std::string &said = tag(it->second.tags, "traffic_signals:direction"), &dir = said.empty() ? tag(it->second.tags, "direction") : said;
    if (dir != "forward" && dir != "backward") return 0;
    const auto k = static_cast<std::size_t>(std::find(e.osm.begin(), e.osm.end(), n) - e.osm.begin());
    if (k >= e.osm.size() || e.osm.size() < 2) return 0;
    // ("forward" is the way's own order; the street may be drawn against it)
    const std::int64_t p = k ? e.osm[k - 1] : e.osm[k], q = k ? e.osm[k] : e.osm[k + 1];
    for (const auto id : {b ? e.way_b : e.way_a, e.way}) {
        const auto w = d.ways.find(id);
        if (w == d.ways.end()) continue;
        const auto& v = w->second.nodes;
        for (std::size_t i = 1; i < v.size(); ++i) {
            const bool same = v[i - 1] == p && v[i] == q, back = v[i - 1] == q && v[i] == p;
            if (same || back) return ((dir == "forward") == same) == b ? 1 : -1;
        }
    }
    return 0;
}

double stop_cut(double cut, const std::vector<LitNode>& v, bool oneway, double most) {
    double best = -1;
    for (const auto& q : v) {
        if (q.way < 0 || q.from < 3) continue;              // (3 m from its middle: the crossing's own light)
        if (q.way == 0 && !oneway && !q.crossing) continue; // (whose it is nobody says)
        const double at = q.from + (q.crossing ? 2.6 : 0);  // (before the people)
        if (at > cut + most + 1) continue;                  // (another's: a crossing for people farther on)
        if (best < 0 || std::fabs(at - cut) < std::fabs(best - cut)) best = at;
    }
    return best > cut ? cut + (std::min)(best - cut + 0.45, most) : cut; // (the line lies 0.45 m in from the mouth)
}

bool lights_mapped(const std::vector<V2d>& lights, V2d at) {
    return std::count_if(lights.begin(), lights.end(), [&](V2d p) { return std::hypot(p.x - at.x, p.y - at.y) < 700; }) >= 6;
}

} // namespace omsi::routegen
