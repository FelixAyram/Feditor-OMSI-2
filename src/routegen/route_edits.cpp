#include "routegen/route_edits.hpp"

#include <algorithm>
#include <cstdlib>
#include <istream>
#include <locale>
#include <ostream>
#include <sstream>

namespace omsi::routegen {

namespace {

// one line of text: a name goes to the file without line ends or tabs
std::string flat(std::string s) {
    for (char& c : s)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return s;
}

template <class Set> void write_pairs(std::ostream& f, const char* kind, const Set& s) {
    int n = 0;
    for (const auto& [a, b] : s) {
        if (n++ % 40 == 0) f << (n > 1 ? "\n" : "") << "ed " << kind;
        f << ' ' << a << ' ' << b;
    }
    if (n) f << '\n';
}

void set_tag(Tags& t, const char* k, const std::string& v) {
    for (auto& [q, w] : t)
        if (q == k) {
            w = v;
            return;
        }
    t.emplace_back(k, v);
}

bool one_way(const Tags& t, bool& against) {
    const std::string &ow = tag(t, "oneway"), &j = tag(t, "junction"), &h = tag(t, "highway");
    against = ow == "-1";
    return ow == "yes" || ow == "1" || ow == "true" || against || j == "roundabout" || j == "circular" || (h == "motorway" && ow != "no");
}

} // namespace

void write_edits(std::ostream& f, const RouteEdits& e) {
    std::ostringstream o; // (numbers without the user's own thousands separators)
    o.imbue(std::locale::classic());
    if (e.cycleways != RouteEdits{}.cycleways || e.side_houses != RouteEdits{}.side_houses) o << "ed opt " << e.cycleways << ' ' << e.side_houses << '\n';
    write_pairs(o, "add", e.add);
    write_pairs(o, "drop", e.drop);
    write_pairs(o, "nohouse", e.no_house);
    int n = 0;
    for (const auto& [id, l] : e.lanes) {
        if (l.empty()) continue;
        if (n++ % 25 == 0) o << (n > 1 ? "\n" : "") << "ed lanes";
        o << ' ' << id << ' ' << l.fwd << ' ' << l.back << ' ' << l.cycle;
    }
    if (n) o << '\n';
    write_pairs(o, "tile+", e.add_tiles);
    write_pairs(o, "tile-", e.drop_tiles);
    for (const auto& r : e.ai_skip) o << "ed noai " << flat(r) << '\n';
    for (const auto& [r, b] : e.line_bus) o << "ed bus " << flat(r) << '\t' << flat(b) << '\n';
    f << o.str();
}

void read_edits(std::istream& f, RouteEdits& e) {
    std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, 3, "ed ") != 0) continue;
        const auto at = line.find(' ', 3);
        if (at == std::string::npos) continue;
        const std::string kind = line.substr(3, at - 3), rest = line.substr(at + 1);
        std::istringstream s(rest);
        s.imbue(std::locale::classic());
        const auto segs = [&](std::set<EditSeg>& to) {
            for (std::int64_t a, b; s >> a >> b;) to.insert(edit_seg(a, b));
        };
        const auto tiles = [&](std::set<std::pair<int, int>>& to) {
            for (int a, b; s >> a >> b;) to.insert({a, b});
        };
        if (kind == "opt") s >> e.cycleways >> e.side_houses;
        else if (kind == "add") segs(e.add);
        else if (kind == "drop") segs(e.drop);
        else if (kind == "nohouse") segs(e.no_house);
        else if (kind == "tile+") tiles(e.add_tiles);
        else if (kind == "tile-") tiles(e.drop_tiles);
        else if (kind == "noai") e.ai_skip.insert(rest);
        else if (kind == "lanes") {
            std::int64_t id = 0;
            for (LaneEdit l; s >> id >> l.fwd >> l.back >> l.cycle;) e.lanes[id] = l;
        } else if (kind == "bus") {
            if (const auto t = rest.find('\t'); t != std::string::npos) e.line_bus[rest.substr(0, t)] = rest.substr(t + 1);
        }
    }
}

int cycle_sides(const Tags& t, bool left_hand) {
    const auto lane = [](const std::string& v) { return v == "lane" || v == "track" || v == "opposite_lane" || v == "opposite_track"; };
    const std::string &l = tag(t, "cycleway:left"), &r = tag(t, "cycleway:right"), &both = tag(t, "cycleway:both"), &all = tag(t, "cycleway");
    int s = 0;
    if (lane(l.empty() ? both : l)) s |= 1;
    if (lane(r.empty() ? both : r)) s |= 2;
    if (s || !l.empty() || !r.empty() || !both.empty() || !lane(all)) return s;
    // no side written: on a one-way street the kerb's side of the traffic, "opposite" the other one
    bool against = false;
    if (!one_way(t, against)) return 3;
    const bool opposite = all.compare(0, 8, "opposite") == 0;
    const bool left_of_traffic = left_hand != opposite;
    return left_of_traffic != against ? 1 : 2;
}

void apply_edits(OsmData& d, const RouteEdits& e, bool left_hand) {
    for (const auto& [id, l] : e.lanes) {
        const auto it = d.ways.find(id);
        if (it == d.ways.end() || !drivable(it->second.tags) || (l.fwd < 0 && l.back < 0)) continue;
        Tags& t = it->second.tags;
        bool against = false;
        const bool one = one_way(t, against);
        const RoadClass c = classify_way(t, left_hand);
        const int f0 = against ? 0 : c.fwd, b0 = against ? (std::max)(c.fwd, c.back) : one ? 0 : c.back;
        const int f = (std::clamp)(l.fwd < 0 ? f0 : l.fwd, 0, 6), b = (std::clamp)(l.back < 0 ? b0 : l.back, 0, 6);
        if ((f == 0 && b == 0) || (f == f0 && b == b0)) continue;
        // what would say something else about them goes
        std::erase_if(t, [](const auto& q) {
            const std::string& k = q.first;
            return k == "lanes" || k.rfind("lanes:", 0) == 0 || k == "width" || k == "width:carriageway" || k == "est_width" || k.rfind("turn:lanes", 0) == 0 ||
                   k.rfind("bus:lanes", 0) == 0 || k.rfind("psv:lanes", 0) == 0;
        });
        set_tag(t, "lanes", std::to_string(f + b));
        if (f > 0 && b > 0) {
            set_tag(t, "lanes:forward", std::to_string(f));
            set_tag(t, "lanes:backward", std::to_string(b));
            if (one) set_tag(t, "oneway", "no"); // (written: a motorway without it is one-way)
        } else if (!one || against != (f == 0)) {
            set_tag(t, "oneway", f == 0 ? "-1" : "yes");
        }
    }
    for (auto& [id, w] : d.ways) {
        if (!drivable(w.tags)) continue;
        const int own = cycle_sides(w.tags, left_hand);
        int s = e.cycleways ? own : 0;
        bool edited = false;
        if (const auto it = e.lanes.find(id); it != e.lanes.end() && it->second.cycle >= 0) s = (std::min)(it->second.cycle, 3), edited = true;
        if (own || edited) set_tag(w.tags, "feditor:cycle", std::to_string(s));
        else std::erase_if(w.tags, [](const auto& q) { return q.first == "feditor:cycle"; });
    }
}

} // namespace omsi::routegen
