// How wide the streets come out, kerb to kerb, from what the map says of them (package "anchos").
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "omsi/route_edits.hpp"
#include "routegen/graph.hpp"
#include "routegen/osm_data.hpp"
#include "routegen/route_edits.hpp"

static void checks_anchos(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    // a town where `two` of each hundred one-way streets have two lanes, and the street in question
    const auto town = [](int two, Tags t) {
        OsmData d;
        for (int i = 0; i < 100; ++i) {
            OWay w;
            w.id = 1000 + i, w.tags = Tags{{"highway", "residential"}, {"oneway", "yes"}, {"lanes", i < two ? "2" : "1"}};
            d.ways[w.id] = w;
        }
        OWay w;
        w.id = 1, w.tags = std::move(t);
        d.ways[1] = w;
        return d;
    };
    const auto made = [&](int two, Tags t, bool left = false) {
        OsmData d = town(two, std::move(t));
        apply_edits(d, {}, left);
        return classify_way(d.ways.at(1).tags, left);
    };
    const auto is = [](const RoadClass& c, double wide) { return std::fabs(2 * c.road_half() - wide) < 0.05; };
    const auto plus = [](Tags t, std::initializer_list<std::pair<const char*, const char*>> more) {
        for (const auto& [k, v] : more) t.emplace_back(k, v);
        return t;
    };
    constexpr int kGrid = 48, kOld = 25; // Buenos Aires; Berlin, Paris, Madrid

    // Regimiento de Patricios as it is mapped: 14 m, one lane each way
    const Tags main{{"highway", "secondary"}, {"oneway", "no"}, {"lanes", "2"}, {"surface", "concrete"}};
    const Tags patricios = plus(main, {{"name", "Avenida Regimiento de Patricios"}, {"maxspeed", "60"}, {"sidewalk", "both"}});
    const auto p = made(kGrid, patricios);
    check("width: an avenue of a broad town, 14 m", is(p, 14.0) && p.park_l_dm == 20 && p.park_r_dm == 20);
    check("width: no lanes the map has not", p.fwd == 1 && p.back == 1 && p.surf == 2);
    check("width: an avenue elsewhere has its parked cars", is(made(kOld, patricios), 10.4));
    check("width: a main street of a broad town", is(made(kGrid, plus(main, {{"name", "Mariano Acosta"}, {"maxspeed", "40"}})), 10.4));
    check("width: a main street elsewhere stays", is(made(kOld, plus(main, {{"name", "Hauptstrasse"}, {"maxspeed", "50"}, {"sidewalk", "both"}})), 6.4));
    check("width: its bike lanes are part of it", is(made(kGrid, plus(patricios, {{"cycleway", "lane"}})), 14.0));
    {
        bool same = true;
        for (const char* name : {"Kastanienallee", "Viale Europa", "Aleja Krakowska", "5th Avenue"})
            same &= is(made(kOld, plus(main, {{"name", name}, {"maxspeed", "50"}})), 10.4);
        check("width: avenues in other tongues", same);
        check("width: a British avenue is any street", is(made(kOld, plus(main, {{"name", "Western Avenue"}, {"maxspeed", "30 mph"}}), true), 6.4));
    }
    { // what says otherwise goes first
        bool road = true;
        for (const char* v : {"80", "110", "55 mph"}) road &= is(made(kGrid, plus(main, {{"name", "Avenida Ruta 2"}, {"maxspeed", v}, {"sidewalk", "both"}})), 6.4);
        check("width: a road through the fields stays", road && is(made(kGrid, plus(main, {{"name", "Avenida Ruta 2"}})), 6.4));
        bool slow = true; // (slow, but no street of a town)
        for (const char* name : {"", "Ruta Provincial 6", "RP 6"}) slow &= is(made(kGrid, plus(main, {{"name", name}, {"maxspeed", "60"}})), 6.4);
        for (const char* k : {"sidewalk", "lit"}) slow &= is(made(kGrid, plus(main, {{"name", "Avenida San Martin"}, {"maxspeed", "40"}, {k, "no"}})), 6.4);
        check("width: nor a slow one", slow);
        check("width: an old town's corso stays", is(made(kOld, plus(main, {{"name", "Corso Umberto I"}, {"maxspeed", "50"}})), 6.4));
        check("width: no parking on the map, none made", is(made(kGrid, plus(patricios, {{"parking:both", "no"}})), 6.4));
        check("width: parking as the map has it", is(made(kGrid, plus(patricios, {{"parking:right", "lane"}})), 8.4));
        check("width: a bridge stays", is(made(kGrid, plus(patricios, {{"bridge", "yes"}})), 6.4));
        const auto told = made(kGrid, plus(patricios, {{"width", "9"}}));
        check("width: as somebody measured it", 2 * told.road_half() < 9.05);
        Tags four = patricios;
        for (auto& [k, v] : four)
            if (k == "lanes") v = "4";
        check("width: four lanes are four lanes", is(made(kGrid, four), 12.8));
    }
    { // Recoleta's one-way streets, as they are tagged there: 8 m from kerb to kerb
        const auto street = [&](int two, const char* lanes, std::initializer_list<std::pair<const char*, const char*>> more) {
            return made(two, plus({{"highway", "residential"}, {"oneway", "yes"}, {"lanes", lanes}, {"name", "Juncal"}}, more));
        };
        bool all = true;
        for (const char* n : {"1", "2"}) {
            all &= is(street(kGrid, n, {}), 8.0);
            all &= is(street(kGrid, n, {{"parking:both", "no"}}), 8.0);
            all &= is(street(kGrid, n, {{"parking:left", "no"}, {"parking:right", "lane"}}), 8.0);
        }
        check("width: one-way streets of a broad town", all);
        check("width: nobody parks where it is forbidden", street(kGrid, "2", {{"parking:both", "no"}}).park_l_dm == 0 && street(kGrid, "2", {{"parking:both", "no"}}).park_r_dm == 0);
        check("width: two lanes and both strips", is(street(kGrid, "2", {{"parking:both", "lane"}}), 10.0));
        check("width: one-way streets elsewhere stay", is(street(kOld, "1", {{"parking:both", "no"}}), 4.8) && is(street(kOld, "2", {{"parking:both", "no"}}), 6.0) && is(street(kOld, "1", {}), 7.0));
        check("width: a passage is no street", is(made(kGrid, {{"highway", "residential"}, {"oneway", "yes"}, {"lanes", "1"}, {"name", "Pasaje Bollini"}}), 7.0));
    }
    { // where there is no room for it
        Frame fr;
        fr.set_origin(-34.63, -58.37);
        const auto net_of = [&](std::initializer_list<std::pair<double, double>> beside, bool island) { // (metres; Patricios from 0, 0 to 300, 0)
            OsmData d = town(kGrid, patricios);
            std::int64_t n = 0;
            const auto node = [&](double x, double y) {
                ++n;
                d.nodes[n].lat = -34.63 + y / 111195.0, d.nodes[n].lon = -58.37 + x / (111195.0 * std::cos(34.63 * 0.017453292519943295));
                return n;
            };
            d.ways[1].nodes = {node(0, 0), node(300, 0)};
            if (beside.size()) {
                OWay w;
                w.id = 2;
                for (const auto& [x, y] : beside) w.nodes.push_back(node(x, y));
                if (island) w.nodes.push_back(w.nodes.front()), w.tags = Tags{{"area:highway", "traffic_island"}};
                else w.tags = Tags{{"highway", "residential"}, {"name", "B"}, {"oneway", "no"}};
                d.ways[2] = w;
            }
            apply_edits(d, {}, false);
            std::erase_if(d.ways, [](const auto& q) { return q.second.nodes.empty(); }); // (those of the town are only counted)
            const auto net = build_network(d, fr, {}, 100, false, nullptr, {}, [](V2d) { return true; });
            std::pair<double, double> half{0, 0}; // the avenue's, the other one's
            for (const auto& e : net.edges) (e.highway == "secondary" ? half.first : half.second) = e.cls.road_half();
            return half;
        };
        check("width: alone it is as broad as that", std::fabs(net_of({}, false).first - 7.0) < 0.05);
        const auto two = net_of({{0, 9}, {300, 9}}, false);
        check("width: not over the street beside it", two.first > 3.15 && two.second > 2.5 && two.first + two.second < 9.1);
        check("width: nor over a mapped island", std::fabs(net_of({{90, -4.5}, {210, -4.5}, {210, -6}, {90, -6}}, true).first - 3.2) < 0.05);
        // out of town the same street goes on as another way, with no crossing between: each as broad as it is, whichever comes first
        bool apart = true;
        for (const bool town_first : {true, false}) {
            OsmData d = town(kGrid, patricios);
            for (std::int64_t i = 1; i <= 3; ++i) d.nodes[i].lat = -34.63, d.nodes[i].lon = -58.37 + 0.004 * static_cast<double>(i); // (366 m each)
            OWay out = d.ways.at(1);
            for (auto& [k, v] : out.tags)
                if (k == "maxspeed") v = "80";
            out.id = 2;
            d.ways.at(1).nodes = town_first ? std::vector<std::int64_t>{1, 2} : std::vector<std::int64_t>{2, 3};
            out.nodes = town_first ? std::vector<std::int64_t>{2, 3} : std::vector<std::int64_t>{1, 2};
            d.ways[2] = out;
            apply_edits(d, {}, false);
            std::erase_if(d.ways, [](const auto& q) { return q.second.nodes.empty(); });
            const auto net = build_network(d, fr, {}, 100, false, nullptr, {}, [](V2d) { return true; });
            apart = apart && net.edges.size() == 2;
            for (const auto& e : net.edges) apart = apart && std::fabs(e.cls.road_half() - (tag(e.tags, "maxspeed") == "80" ? 3.2 : 7.0)) < 0.05;
        }
        check("width: the road out of town is no avenue", apart);
    }
}
