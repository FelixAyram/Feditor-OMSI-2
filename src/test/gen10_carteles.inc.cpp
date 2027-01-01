// The signs beside the streets, the plates with their names, the lamps by rule: decided off small made-up towns.
// Included by route_map_gen_test.cpp's self_test (its `check` counts what fails).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <set>
#include <string>

#include "routegen/graph.hpp"
#include "routegen/name_plates.hpp"
#include "routegen/route_signs.hpp"
#include "routegen/street_look.hpp"
#include "routegen/street_rules.hpp"

static void checks_carteles(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    struct Town {
        OsmData d;
        void node(std::int64_t id, double x, double y, Tags t = {}) { // (metres round 47.5, 19.1)
            auto& n = d.nodes[id];
            n.lat = 47.5 + y / 111195.0, n.lon = 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295)), n.tags = std::move(t);
        }
        void way(std::int64_t id, std::vector<std::int64_t> n, const char* highway, const char* name, Tags more = {}) {
            OWay w;
            w.id = id, w.nodes = std::move(n), w.tags = std::move(more);
            w.tags.push_back({"highway", highway});
            if (*name) w.tags.push_back({"name", name});
            d.ways[id] = std::move(w);
        }
        [[nodiscard]] Network net(bool left = false) const {
            Frame fr;
            fr.set_origin(47.5, 19.1);
            auto n = build_network(d, fr, {}, 100, left, nullptr, {}, [](V2d) { return true; });
            lay_pieces(n, [](V2d) { return 0.0; });
            return n;
        }
    };
    const auto at = [](double x, double y) { // (where that is on the plane)
        Frame fr;
        fr.set_origin(47.5, 19.1);
        return fr.to_plane(47.5 + y / 111195.0, 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295)));
    };
    const V2d zero = at(0, 0);
    const auto of = [](const std::vector<SignAt>& v, Board b) { return static_cast<int>(std::count_if(v.begin(), v.end(), [&](const SignAt& s) { return s.what == b; })); };
    const auto on_road = [](const Network& n, V2d p) { // how far from the nearest asphalt
        double best = 1e9;
        for (const auto& e : n.edges)
            if (!e.pieces.empty())
                for (double s = 0; s <= e.length; s += 0.5) best = (std::min)(best, len(on_street(e, s).p - p) - e.cls.road_half());
        return best;
    };
    // Every sign beside the asphalt, on its side of the street, read by somebody who comes along it towards its crossing (or may not).
    const auto sound = [&](const Network& n, const std::vector<SignAt>& v, bool left) {
        return std::all_of(v.begin(), v.end(), [&](const SignAt& s) {
            if (s.edge < 0) return true;
            const Edge& e = n.edges[static_cast<std::size_t>(s.edge)];
            const OnStreet at = on_street(e, s.s);
            const V2d way = dir_of_heading(s.heading);
            const bool lanes = (s.back ? e.cls.back : e.cls.fwd) > 0, side = dot(s.p - at.p, right_of(way)) * (left ? -1 : 1) > 0;
            const bool in = s.cluster < 0 || dot(way, n.clusters[static_cast<std::size_t>(s.cluster)].c - at.p) > 0;
            if (on_road(n, s.p) < 0.35 || std::fabs(cross(way, at.d)) > 0.01 || !side) return false;
            if (s.what == Board::no_entry) return !lanes && !in;
            if (s.what == Board::way) return lanes && !in;
            return lanes && in;
        });
    };
    const Tags two{{"lanes", "2"}}, one{{"oneway", "yes"}};
    // a main street, a side street that ends at it
    Town tee;
    tee.node(1, -150, 0), tee.node(2, 0, 0), tee.node(3, 150, 0), tee.node(4, 0, 130);
    tee.way(1, {1, 2, 3}, "secondary", "Main", two), tee.way(2, {4, 2}, "residential", "Side");
    {
        const auto n = tee.net();
        const auto de = plan_signs(n, sign_forms("DE"), {}, {}, false, false), us = plan_signs(n, sign_forms("US"), {}, {}, false, false);
        check("signs: a side street gives way in Europe", of(de, Board::give_way) == 1 && of(de, Board::stop) == 0 && de.size() == 1 && sound(n, de, false));
        check("signs: it stops in America", of(us, Board::stop) == 1 && of(us, Board::give_way) == 0 && sound(n, us, false));
        const auto l = tee.net(true);
        const auto au = plan_signs(l, sign_forms("AU"), {}, {}, true, false);
        check("signs: on the left where they drive there", au.size() == 1 && sound(l, au, true));
        check("signs: Britain's own give way is not put twice", plan_signs(l, sign_forms("GB"), {}, {}, true, true).empty());
        Town lit = tee;
        lit.d.nodes[2].tags = {{"highway", "traffic_signals"}};
        check("signs: none under traffic lights", plan_signs(lit.net(), sign_forms("US"), {}, {}, false, false).empty());
        const auto c = plan_corners(n);
        check("names: one corner where a street ends at another", c.size() == 1 && c[0].a.named && c[0].b.named);
        Town same = tee;
        same.d.ways[2].tags.back().second = "Main";
        check("names: none where the street goes on round the corner", plan_corners(same.net()).empty());
    }
    { // two residential streets: nobody is told, but where the map says so
        Town t;
        t.node(1, -120, 0), t.node(2, 0, 0), t.node(3, 120, 0), t.node(4, 0, 120), t.node(5, 0, -120);
        t.way(1, {1, 2, 3}, "residential", "A"), t.way(2, {4, 2, 5}, "residential", "B");
        const auto n = t.net();
        const auto f = sign_forms("AR");
        check("signs: none between equal streets", plan_signs(n, f, {}, {}, false, false).empty());
        const auto told = plan_signs(n, f, {{at(0, 12), 0, false}}, {}, false, false);
        check("signs: a mapped stop, on its street alone", told.size() == 1 && told[0].what == Board::stop && std::fabs(told[0].p.x - zero.x) < 8 && told[0].p.y > zero.y && sound(n, told, false));
        const auto give = plan_signs(n, f, {{at(0, 12), 1, false}}, {}, false, false);
        check("signs: a mapped give way", give.size() == 1 && give[0].what == Board::give_way);
        check("signs: an all-way stop", of(plan_signs(n, f, {{zero, 0, true}}, {}, false, false), Board::stop) == 4);
        check("names: two corners where two streets cross", plan_corners(n).size() == 2);
        Town back; // the same, its ways and nodes in another order
        back.d.nodes = t.d.nodes, back.d.ways[2] = t.d.ways[2], back.d.ways[1] = t.d.ways[1];
        const auto m = plan_signs(back.net(), f, {{zero, 0, true}}, {}, false, false), w = plan_signs(n, f, {{zero, 0, true}}, {}, false, false);
        check("signs: the same ones each time", m.size() == w.size() && std::equal(m.begin(), m.end(), w.begin(), [](const SignAt& a, const SignAt& b) { return len(a.p - b.p) < 0.01; }));
    }
    { // streets of one way off a street of both ways: one leaves it, one comes to it
        Town t;
        t.node(1, -150, 0), t.node(2, 0, 0), t.node(3, 100, 0), t.node(4, 250, 0), t.node(5, 0, 120), t.node(6, 100, 120);
        t.way(1, {1, 2, 3, 4}, "residential", "A"), t.way(2, {2, 5}, "residential", "Out", one), t.way(3, {6, 3}, "residential", "In", one);
        const auto n = t.net();
        const auto de = plan_signs(n, sign_forms("DE"), {}, {}, false, false), ar = plan_signs(n, sign_forms("AR"), {}, {}, false, false);
        check("signs: no entry against one way", of(de, Board::no_entry) == 1 && of(de, Board::way) == 1 && de.size() == 2 && sound(n, de, false));
        check("signs: where the plates have the arrow, no sign of one way", of(ar, Board::no_entry) == 1 && of(ar, Board::way) == 0);
        const auto side = [&](const char* s) { // which way it says it is driven
            for (const auto& c : plan_corners(n))
                for (const auto* q : {&c.a, &c.b})
                    if (n.edges[static_cast<std::size_t>(q->edge)].name == s) return q->flow;
            return 9;
        };
        check("names: a street's arrow", side("Out") == 1 && side("In") == -1 && side("A") == 0);
    }
    { // a raised island between the two ways of a street, at its mouth: keep right before it, never on the asphalt
        const auto n = tee.net();
        const int ci = plan_corners(n).at(0).cluster;
        for (const int i : n.clusters[static_cast<std::size_t>(ci)].edges) {
            const Edge& e = n.edges[static_cast<std::size_t>(i)];
            if (e.name != "Main") continue;
            const bool b = e.b == ci;
            const OnStreet m = on_street(e, b ? e.length : 0);
            const V2d out = m.d * (b ? -1.0 : 1.0), y = right_of(out), o = m.p - out * 1.0; // (from the mouth into the crossing)
            const std::vector<V2d> island{o + y * 0.8, o - y * 0.8, o - y * 0.8 - out * 5, o + y * 0.8 - out * 5};
            const auto v = island_signs(n, ci, {island}, false);
            // (one at either end: for who comes by that street, and for who leaves by it)
            const auto mine = std::find_if(v.begin(), v.end(), [&](const SignAt& q) { return dot(dir_of_heading(q.heading), out) < -0.99; });
            check("signs: keep right on an island", !v.empty() && v.size() <= 2 && mine != v.end() && mine->what == Board::keep && std::fabs(dot(mine->p - m.p, y)) < 0.5 && dot(mine->p - o, out) < -0.4 && dot(mine->p - o, out) > -2);
            check("signs: none on an island that is too narrow", island_signs(n, ci, {{o + y * 0.3, o - y * 0.3, o - y * 0.3 - out * 5, o + y * 0.3 - out * 5}}, false).empty());
            break;
        }
    }
    { // the two halves of an avenue: nobody is told not to drive into the other one
        Town t;
        t.node(1, -200, 0), t.node(2, 0, 0), t.node(3, 200, 0), t.node(4, -200, 16), t.node(5, 0, 16), t.node(6, 200, 16), t.node(7, 0, 150), t.node(8, 0, -150);
        t.way(1, {1, 2, 3}, "secondary", "Avenue", one), t.way(2, {6, 5, 4}, "secondary", "Avenue", one), t.way(3, {7, 5, 2, 8}, "residential", "Cross");
        const auto v = plan_signs(t.net(), sign_forms("DE"), {}, {}, false, false);
        check("signs: none of one way between an avenue's halves", of(v, Board::no_entry) == 0 && of(v, Board::way) == 0 && of(v, Board::give_way) >= 2);
    }
    { // a roundabout
        Town t;
        std::vector<std::int64_t> ring;
        for (int i = 0; i < 16; ++i) t.node(100 + i, 16 * std::cos(i * 0.3926990817), 16 * std::sin(i * 0.3926990817)), ring.push_back(100 + i);
        ring.push_back(100);
        t.node(1, 150, 0), t.node(2, 0, 150), t.node(3, -150, 0);
        t.way(1, ring, "secondary", "", {{"junction", "roundabout"}}), t.way(2, {1, 100}, "secondary", "East", two), t.way(3, {2, 104}, "secondary", "North", two), t.way(4, {3, 108}, "residential", "West");
        const auto n = t.net();
        const auto v = plan_signs(n, sign_forms("DE"), {}, {}, false, false);
        check("signs: who comes to a roundabout gives way", of(v, Board::give_way) == 3 && of(v, Board::no_entry) == 0 && std::all_of(v.begin(), v.end(), [](const SignAt& s) { return s.what != Board::give_way || s.under == Board::ring; }) && sound(n, v, false));
        check("signs: the chevrons on its island look out", of(v, Board::bend) == 3 && std::all_of(v.begin(), v.end(), [&](const SignAt& s) { return s.what != Board::bend || (len(s.p - zero) < 14 && dot(dir_of_heading(s.heading), s.p - zero) < 0); }));
    }
    { // where people cross in the middle of a block
        Town t = tee;
        const auto n = t.net();
        const auto f = sign_forms("DE");
        const auto v = plan_signs(n, f, {}, {at(75, 0)}, false, false);
        check("signs: people crossing, for both ways", of(v, Board::walk) == 2 && sound(n, v, false));
        check("signs: not at a junction's own crossing", of(plan_signs(n, f, {}, {at(14, 0)}, false, false), Board::walk) == 0);
        check("signs: not in a side street", of(plan_signs(n, f, {}, {at(0, 70)}, false, false), Board::walk) == 0);
    }
    { // the lamps
        Edge e;
        e.length = 100, e.pieces.resize(1), e.cls.side_l_dm = e.cls.side_r_dm = 30;
        const auto row = lamp_spots(e);
        check("lamps: the usual row", row.size() == 3 && row[0].s == 9 && row[1].s == 39 && row[2].s == 69 && row[0].side == -1 && row[1].side == 1 && row[2].side == -1);
        e.cls.side_l_dm = 5;
        check("lamps: not on a narrow median", lamp_spots(e)[0].side == 1);
        e.cls.side_l_dm = 30;
        const std::vector<LampSpot> told{{20, 1, 0.7}, {60, 1, 0.7}}, few{{20, 1, 0.7}};
        check("lamps: the mapped ones, all of them", lamp_spots(e, told).size() == 2 && lamp_spots(e, told)[1].s == 60);
        check("lamps: a street mapped by halves has the usual row", lamp_spots(e, few).size() == 3);
        e.tags = {{"lit", "no"}};
        check("lamps: none where it is dark", lamp_spots(e).empty() && lamp_spots(e, told).size() == 2);
        const auto n = tee.net();
        const auto by = lamps_by_street(n, {at(40, 6), at(40, 90)});
        std::size_t all = 0;
        for (const auto& v : by) all += v.size();
        check("lamps: each mapped one is its street's", all == 1);
    }
    check("walks: not on bridges, in tunnels nor indoors", on_ground({{"highway", "footway"}}) && on_ground({{"bridge", "no"}, {"layer", "0"}}) && !on_ground({{"bridge", "yes"}}) && !on_ground({{"tunnel", "building_passage"}}) && !on_ground({{"indoor", "yes"}}) && !on_ground({{"layer", "-1"}}));
    { // the plates' words
        const auto lines = [](const char* cc, const char* name, Tags t = {}) { return plate_lines(t, name, plate_look(cc, 0, 0)); };
        const auto is = [](const std::vector<std::string>& v, std::vector<std::string> w) { return v == w; };
        check("names: as New York shortens them", is(lines("US", "West 34th Street"), {"W 34th St"}) && is(lines("US", "Broadway"), {"Broadway"}));
        check("names: as Buenos Aires does", is(lines("AR", "Avenida Corrientes"), {"AV. CORRIENTES"}) && is(lines("AR", "Per\xC3\xBA"), {"PER\xC3\x9A"}));
        check("names: a sharp s in capitals", capitals("Hauptstra\xC3\x9F" "e") == "HAUPTSTRASSE");
        check("names: a whole one in Britain", is(lines("GB", "Abbey Road"), {"ABBEY ROAD"}));
        check("names: Chinese with its reading", is(lines("CN", "\xE5\x8C\x97\xE5\x8C\xBA\xE8\xB7\xAF", {{"name:en", "Beiqu Road"}}), {"\xE5\x8C\x97\xE5\x8C\xBA\xE8\xB7\xAF", "Beiqu Road"}));
        check("names: two languages, two lines", is(lines("BE", "Rue Neuve - Nieuwstraat"), {"Rue Neuve", "Nieuwstraat"}));
        PlateSheet s(plate_look("AR", 0, 0));
        const int a = s.add({"PER\xC3\x9A"}, 1), b = s.add({"PER\xC3\x9A"}, -1), c = s.add({"PER\xC3\x9A"}, 1);
        Image im;
        check("names: a sheet has each once", a == 0 && b == 1 && c == 0 && s.draw(im) && im.ok() && im.w == 512);
        // who reads it stands where its front looks: its arrow goes the street's way
        const Network n = tee.net();
        PlateSheet t(plate_look("AR", 0, 0));
        PlateGround g;
        g.mine = [](V2d) { return true; }, g.room = [](V2d, double) { return true; };
        const auto v = corner_plates(n, plan_corners(n).at(0), t, sign_forms("AR"), g);
        check("names: two plates on one post, along their streets", v.size() == 2 && v[0].legs.size() == 1 && v[1].legs.empty() && std::fabs(dot(v[0].d, v[1].d)) < 0.1 && on_road(n, v[0].foot) > 0.3 && on_road(n, v[0].c + v[0].d * 0.5) > 0.3 && on_road(n, v[1].c + v[1].d * 0.5) > 0.3);
        // a house's wall by the corner: the plate on it, read from the street
        const Edge& e = n.edges[static_cast<std::size_t>(plan_corners(n).at(0).a.edge)];
        const CornerSide q = plan_corners(n).at(0).a;
        const V2d in = q.in, w0 = q.m + q.out * 2 + in * (e.cls.half_at(q.side) + 0.1), w1 = w0 + q.out * 10;
        const bool turn = dot(right_of(q.out), in) < 0; // (its outline goes round against the clock: outside is to the right)
        const auto wall = wall_spot(n, q, {{turn ? w0 : w1, turn ? w1 : w0, 0.25, 9}}, 1.0), none = wall_spot(n, q, {{turn ? w1 : w0, turn ? w0 : w1, 0.25, 9}}, 1.0);
        check("names: on a wall that looks onto the street", wall.ok && !none.ok && dot(right_of(wall.d), in) < -0.9 && len(wall.p - w0) < 2);
    }
    check("signs: PARE, ALTO, STOP", stop_word("AR") == "PARE" && stop_word("MX") == "ALTO" && stop_word("DE") == "STOP");
    { // the countries' pictures come out, and their models
        const auto dir = std::filesystem::temp_directory_path() / "feditor_carteles_test";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        const auto f = sign_forms("JP");
        bool ok = true;
        for (int i = 0; i < static_cast<int>(Board::count); ++i) {
            ok = ok && write_sign_sco(dir, static_cast<Board>(i), Board::count, f, true);
            const auto m = sign_mesh(static_cast<Board>(i), Board::count, f);
            ok = ok && m.vertices.size() > 20 && m.triangles.size() < 150 && std::all_of(m.vertices.begin(), m.vertices.end(), [](const auto& v) { return v.uv[0] >= 0 && v.uv[0] <= 1 && v.uv[1] >= 0 && v.uv[1] <= 1; });
        }
        check("signs: their models", ok && std::filesystem::exists(dir / "texture" / "f4_senales.dds", ec) && std::filesystem::exists(dir / "senal_pare.sco", ec));
        std::filesystem::remove_all(dir, ec);
    }
}
