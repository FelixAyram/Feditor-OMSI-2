#include "routegen/route_edits.hpp"
#include "routegen/osm_data.hpp"

#include <algorithm>
#include <cstdlib>
#include <istream>
#include <locale>
#include <map>
#include <ostream>
#include <set>
#include <sstream>
#include <tuple>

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
    if (e.depot.size() >= 2) {
        o << "ed depot";
        for (const auto n : e.depot) o << ' ' << n;
        o << '\n';
    }
    for (const auto& [r, d] : e.line_depot) {
        if (d.size() < 2) continue;
        o << "ed linedepot " << flat(r) << '\t';
        for (std::size_t i = 0; i < d.size(); ++i) o << (i ? " " : "") << d[i];
        o << '\n';
    }
    for (const auto& d : e.more_depots) {
        if (d.size() < 2) continue;
        o << "ed depot2";
        for (const auto n : d) o << ' ' << n;
        o << '\n';
    }
    if (e.near_depots != RouteEdits{}.near_depots) o << "ed neardepots " << e.near_depots << '\n';
    for (const auto& r : e.ai_skip) o << "ed noai " << flat(r) << '\n';
    for (const auto& [r, b] : e.line_bus) o << "ed bus " << flat(r) << '\t' << flat(b) << '\n';
    for (const auto& [k, b] : e.bays)
        if (!b.empty()) o << "ed bay " << flat(k) << '\t' << flat(b) << '\n';
    o.setf(std::ios::fixed);
    o.precision(7);
    for (const auto& b : e.stop_bays) o << "ed stopbay " << b.lat << ' ' << b.lon << ' ' << b.dir << ' ' << b.is << '\n';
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
        else if (kind == "depot") {
            e.depot.clear();
            for (std::int64_t n; s >> n;) e.depot.push_back(n);
        } else if (kind == "depot2") {
            std::vector<std::int64_t> d;
            for (std::int64_t n; s >> n;) d.push_back(n);
            if (d.size() >= 2) e.more_depots.push_back(std::move(d));
        } else if (kind == "neardepots") s >> e.near_depots;
        else if (kind == "linedepot") {
            const auto t = rest.find('\t');
            if (t == std::string::npos) continue;
            std::istringstream n(rest.substr(t + 1));
            n.imbue(std::locale::classic());
            std::vector<std::int64_t> d;
            for (std::int64_t q; n >> q;) d.push_back(q);
            if (d.size() >= 2) e.line_depot[rest.substr(0, t)] = std::move(d);
        } else if (kind == "noai") e.ai_skip.insert(rest);
        else if (kind == "lanes") {
            std::int64_t id = 0;
            for (LaneEdit l; s >> id >> l.fwd >> l.back >> l.cycle;) e.lanes[id] = l;
        } else if (kind == "bay") {
            if (const auto t = rest.find('\t'); t != std::string::npos && t + 1 < rest.size()) e.bays[rest.substr(0, t)] = rest.substr(t + 1);
        } else if (kind == "stopbay") {
            if (StopBay b; s >> b.lat >> b.lon >> b.dir >> b.is) e.stop_bays.push_back(b);
        } else if (kind == "bus") {
            if (const auto t = rest.find('\t'); t != std::string::npos) e.line_bus[rest.substr(0, t)] = rest.substr(t + 1);
        }
    }
}

bool depot_stop(const std::string& name) {
    static const std::set<std::string> kDepot{"deposito", "depot", "depo", "rimessa", "autorimessa", "autoparco", "cochera", "cocheras", "betriebshof", "busbetriebshof", "busdepot",
                                              "remise", "garage", "garaz", "busgarage", "zajezdnia", "vozovna", "vozoven", "remiza", "kocsiszin", "autobusgarazs", "garazs", "garagem"};
    static const std::set<std::string> kStreet{"via", "viale", "vicolo", "strada", "calle", "avenida", "av", "camino", "rue", "avenue", "chemin", "impasse", "street", "road", "rd", "lane",
                                               "strasse", "str", "weg", "ulica", "ul", "ulice", "utca", "rua", "travessa", "straat", "laan"};
    bool is = false;
    std::istringstream words(plain_text(name));
    for (std::string w; words >> w;) {
        std::erase_if(w, [](char c) { return static_cast<unsigned char>(c) < 128 && !std::isalpha(static_cast<unsigned char>(c)); });
        if (kStreet.count(w)) return false;
        is = is || kDepot.count(w) > 0;
    }
    return is;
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

// "Avenida X", "Viale X", "X Allee", "X korut": a name that says it is no side street. (Where one drives on the left "X Avenue"
// is any street of a suburb. Nor "Corso": Italy's old towns call their one narrow main street so.)
static bool avenue_name(const std::string& name, bool left_hand) {
    static const std::set<std::string> kWords{"avenida", "avda", "av", "avinguda", "avenue", "ave", "boulevard", "blvd", "bulevar", "bulevard", "viale",
                                              "allee", "aleja", "aleje", "prospekt", "bulvar", "bulvar\xC4\xB1", "sugarut", "korut"};
    std::string first, last;
    std::istringstream words(plain_text(name));
    for (std::string w; words >> w;) {
        std::erase_if(w, [](char c) { return static_cast<unsigned char>(c) < 128 && !std::isalpha(static_cast<unsigned char>(c)); });
        if (w.empty()) continue;
        if (first.empty()) first = w;
        last = w;
    }
    if (kWords.count(first)) return true;
    return !left_hand && (kWords.count(last) > 0 || (last.size() > 5 && last.compare(last.size() - 5, 5, "allee") == 0));
}
// (Buenos Aires' "pasajes" are 6 m from kerb to kerb where its streets are 8)
static bool passage_name(const std::string& name) {
    static const std::set<std::string> kWords{"pasaje", "pje", "cortada", "callejon", "passage", "impasse", "vicolo", "travessa"};
    std::string w;
    std::istringstream(plain_text(name)) >> w;
    std::erase_if(w, [](char c) { return c == '.'; });
    return kWords.count(w) > 0;
}
// "Ruta Provincial 6", "RP 6": a road, however slow one drives on it
static bool road_name(const std::string& name) {
    static const std::set<std::string> kWords{"ruta", "rn", "rp", "carretera", "autovia"};
    std::string w;
    std::istringstream(plain_text(name)) >> w;
    std::erase_if(w, [](char c) { return static_cast<unsigned char>(c) < 128 && !std::isalpha(static_cast<unsigned char>(c)); });
    return kWords.count(w) > 0;
}

// Does the street run through a town? By its speed, else by what only a street there has.
static bool in_town(const Tags& t) {
    for (const char* k : {"sidewalk", "sidewalk:both", "lit"}) // (a slow road through the hills)
        if (const std::string& v = tag(t, k); v == "no" || v == "none") return false;
    const std::string& v = tag(t, "maxspeed");
    if (const double n = std::atof(v.c_str()) * (v.find("mph") != std::string::npos ? 1.609 : 1.0); n > 0) return n <= 60;
    if (v.find("urban") != std::string::npos) return true;
    const auto walk = [&](const char* k) {
        const std::string& s = tag(t, k);
        return s == "yes" || s == "both" || s == "left" || s == "right" || s == "separate";
    };
    return walk("sidewalk") || walk("sidewalk:both") || walk("sidewalk:left") || walk("sidewalk:right") || tag(t, "lit") == "yes";
}

// "feditor:avenue": how wide (decimetres, kerb to kerb) a main street of both ways is that the map counts one lane each way
// of and says nothing else. Two lanes and nothing beside them was 6.4 m of asphalt for Regimiento de Patricios. The city's own
// survey of its sidewalks (data.buenosaires.gob.ar, "veredas", against the middle lines of "calles") has 14.0 m there from
// kerb to kerb, all 21 blocks of it, and 14.1 m as the middle one of the 48 avenues mapped like it. Elsewhere an avenue has its two
// lanes and parked cars along both. No lanes are added: the map says there are none.
static void tell_avenue(Tags& t, bool broad, bool left_hand) {
    const std::string& h = tag(t, "highway");
    if (h != "primary" && h != "secondary" && h != "tertiary") return;
    if (const std::string& n = tag(t, "lanes"); !n.empty() && n != "2") return;
    for (const char* k : {"bridge", "tunnel"})
        if (const std::string& v = tag(t, k); !v.empty() && v != "no") return;
    for (const auto& [k, v] : t)
        for (const char* said : {"width", "est_width", "parking", "busway", "bus:lanes", "psv:lanes", "lanes:bus", "lanes:psv"})
            if (k.rfind(said, 0) == 0) return;
    if (!in_town(t)) return;
    const std::string& name = tag(t, "name");
    const bool named = avenue_name(name, left_hand);
    if (named || (broad && !name.empty() && !road_name(name))) set_tag(t, "feditor:avenue", named && broad ? "140" : "104");
}

// "feditor:lanes": where nobody counted a street's lanes, as many as its kind mostly has round here. (One-way streets of a
// neighbourhood have two in Buenos Aires and one in Innsbruck or Viareggio: no one number does for the world.)
static void tell_lanes(OsmData& d, bool left_hand) {
    std::map<std::pair<std::string, bool>, std::vector<int>> had;
    const auto kind = [](const Tags& t, std::pair<std::string, bool>& k) {
        if (!drivable(t)) return false;
        const std::string& h = tag(t, "highway");
        if (tag(t, "access") == "no" || tag(t, "motor_vehicle") == "no") return false; // (buses only)
        if (h != "primary" && h != "secondary" && h != "tertiary" && h != "unclassified" && h != "residential") return false;
        const auto& j = tag(t, "junction");
        if (j == "roundabout" || j == "circular") return false;
        bool against = false;
        k = {h, one_way(t, against)};
        return true;
    };
    std::pair<std::string, bool> k;
    std::map<std::tuple<std::string, bool, std::string>, std::vector<int>> same; // (the rest of that very street says more)
    for (const auto& [id, w] : d.ways)
        if (const int n = std::atoi(tag(w.tags, "lanes").c_str()); n > 0 && n <= 12 && tag(w.tags, "turn:lanes").empty() && kind(w.tags, k)) { // (wider just before a crossing)
            had[k].push_back(n);
            if (const auto& name = tag(w.tags, "name"); !name.empty()) same[{k.first, k.second, name}].push_back(n);
        }
    for (auto& [q, v] : same) std::sort(v.begin(), v.end());
    for (auto& [q, v] : had) std::sort(v.begin(), v.end());
    // Where the one-way streets have two lanes as a rule, one with one lane is as broad: its other half is parked cars.
    // (Two in five are enough, if many were counted: 1684 of 3514 in Buenos Aires and 149 of 358 in Avellaneda, whoever drew
    // them; 9 in 10 in Rosario and Santiago, 15 to 30 in a hundred in Berlin, Paris, Madrid, Rome, Lisbon, Warsaw and New York)
    const auto broad = [&](const std::pair<std::string, bool>& q) {
        const auto it = had.find(q);
        if (it == had.end() || it->second.size() < 8) return false;
        const auto& v = it->second;
        return v[v.size() / 2] >= 2 || (q.first == "residential" && v.size() >= 40 && v[v.size() * 5 / 8] >= 2);
    };
    const bool broad_town = broad({"residential", true});
    for (auto& [id, w] : d.ways) {
        if (!kind(w.tags, k)) continue;
        // (kerb to kerb, decimetres. Buenos Aires' one-way streets, same survey as above: 7.9 m the narrow ones, 8.1 the middle one, 10.6 the
        // broad ones; in Recoleta 7.8, 8.4 and 10.6)
        if (k.second && broad(k)) set_tag(w.tags, "feditor:broad", k.first == "residential" && !passage_name(tag(w.tags, "name")) ? "80" : "70");
        if (!k.second) tell_avenue(w.tags, broad_town, left_hand);
        if (!tag(w.tags, "lanes").empty()) continue;
        int n = 0;
        if (const auto s = same.find({k.first, k.second, tag(w.tags, "name")}); s != same.end()) n = s->second[(s->second.size() - 1) / 2];
        else if (const auto it = had.find(k); it != had.end() && it->second.size() >= 8) n = it->second[it->second.size() / 2];
        if (n <= 0) continue;
        set_tag(w.tags, "feditor:lanes", std::to_string(k.second ? n : (std::max)(2, n)));
    }
}

void apply_edits(OsmData& d, const RouteEdits& e, bool left_hand) {
    tell_lanes(d, left_hand);
    (void)even_lanes(d); // (after it: what a street runs on from says more than what its kind usually has)
    (void)bare_country_roads(d);
    (void)ring_widths(d, left_hand);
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
