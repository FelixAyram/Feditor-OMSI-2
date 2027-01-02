// Trams, trolleybuses, guided buses: the name on each platform (station_shapes.hpp), the guided busway's own section
// (art.cpp), the wires over the street (route_map_gen_wires.hpp), a town's seafront (seafront.hpp).
#include "omsi/spline_types.hpp"
#include "routegen/route_map_gen_wires.hpp"
#include "routegen/seafront.hpp"

static void checks_tranvias(const std::function<void(const char*, bool)>& check) {
    namespace fs = std::filesystem;
    namespace st = omsi::routegen::station;
    { // two tracks 4 m apart, a platform outside each: 8 m from sign to sign
        st::Tracks t;
        t.add({{0, -100}, {0, 100}}), t.add({{4, -100}, {4, 100}});
        check("tram: each side's platform has its own name", !st::one_sign(t, {-2, 0}, {6, 1}) && st::crossed(t, {-2, 0}, {6, 1}));
        check("tram: a stop mapped twice has one", st::one_sign(t, {6, 0}, {6.5, 8}) && !st::crossed(t, {6, 0}, {6.5, 8}));
        check("tram: the next stop has its own", !st::one_sign(t, {6, 0}, {6, 30}));
    }
    { // the guided busway
        const RoadClass c = classify_way({{"highway", "bus_guideway"}, {"access", "no"}, {"bus", "designated"}}, true), plain = classify_way({{"highway", "busway"}}, true);
        check("guided: a road of its own, no cars, one lane each way", c.guided && c.bus_lane && c.fwd == 1 && c.back == 1 && !plain.guided && plain.bus_lane);
        check("guided: not the same spline as a bus road", c.stem() != plain.stem() && (c < plain || plain < c));
        const fs::path dir = fs::temp_directory_path() / "feditor_guiada";
        std::error_code ec;
        fs::create_directories(dir, ec);
        Palette pal;
        const bool made = write_road(dir, c, {0}, pal, true, true) && write_road(dir, plain, {0}, pal, true, true);
        const auto d = omsi::spline::load_sli(dir / (c.stem() + ".sli")), p = omsi::spline::load_sli(dir / (plain.stem() + ".sli"));
        const auto kerbs = [](const auto& s, double at) { // how many upright faces there are between the road's edges, so far from a lane's middle
            int n = 0;
            for (const auto& q : s->profiles)
                if (std::fabs(q.front().x - q.back().x) < 0.001 && std::fabs(q.front().z - q.back().z) > 0.15)
                    for (const auto& l : s->paths) n += l.typ == 0 && std::fabs(std::fabs(q.front().x - l.lateral) - at) < 0.01;
            return n;
        };
        check("guided: a kerb on both sides of each lane, 2.60 m apart", made && d && p && kerbs(d, 1.3) == 4 && kerbs(p, 1.3) == 0);
        bool clear = made && d;
        if (clear)
            for (const auto& q : d->profiles)
                for (const auto& v : q)
                    for (const auto& l : d->paths) clear = clear && (v.z < 0.15 || std::fabs(v.x - l.lateral) > 1.29);
        check("guided: nothing stands where the bus goes", clear);
        fs::remove_all(dir, ec);
    }
    { // the wire over a tramway goes on where a stretch has no tag
        OsmData d;
        Frame fr;
        fr.set_origin(53.8, -3.05);
        for (int i = 0; i < 12; ++i) d.nodes[i + 1].lat = 53.8 + i * 100 / 111195.0, d.nodes[i + 1].lon = -3.05;
        d.nodes[20].lat = 53.8045, d.nodes[20].lon = -3.049;
        const auto way = [&](std::int64_t id, std::vector<std::int64_t> n, const char* fed) {
            OWay w;
            w.id = id, w.nodes = std::move(n), w.tags = {{"railway", "tram"}};
            if (*fed) w.tags.insert(w.tags.begin(), {"electrified", fed});
            d.ways[id] = w;
        };
        way(1, {1, 2, 3}, "contact_line"), way(2, {3, 4}, ""), way(3, {4, 5}, ""), way(4, {5, 6}, "contact_line"), way(5, {5, 20}, "");
        using Set = std::set<std::int64_t>;
        check("wires: on over a stretch nobody tagged, not up a branch", wires::wired_trams(d, fr) == Set{1, 2, 3, 4});
        way(3, {4, 5}, "no");
        check("wires: not over one said to have none", wires::wired_trams(d, fr) == Set{1, 4});
        way(2, {3, 4, 5, 6, 7, 8, 9}, ""), way(3, {9, 10}, "contact_line"), d.ways.erase(4);
        check("wires: nor for half a kilometre", wires::wired_trams(d, fr) == Set{1, 3});
    }
    { // a trolleybus' street in three pieces, the middle one in no line
        OsmData d;
        Frame fr;
        fr.set_origin(47.5, 19.1);
        const auto node = [&](std::int64_t id, double x, double y) { d.nodes[id].lat = 47.5 + y / 111195.0, d.nodes[id].lon = 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295)); };
        node(1, -200, 0), node(2, -40, 0), node(3, 40, 0), node(4, 200, 0), node(5, -40, 120), node(6, 40, -120);
        const auto way = [&](std::int64_t id, std::vector<std::int64_t> n, const char* wire) {
            OWay w;
            w.id = id, w.nodes = std::move(n), w.tags = {{"highway", "secondary"}, {"lanes", "2"}, {"name", "A"}};
            if (*wire) w.tags.push_back({"trolley_wire", wire});
            d.ways[id] = w;
        };
        way(1, {1, 2}, "forward"), way(2, {2, 3}, ""), way(3, {3, 4}, "forward"), way(4, {2, 5}, ""), way(5, {3, 6}, "");
        const auto sides = [&] {
            auto n = build_network(d, fr, {}, 200, false, nullptr, {}, [](V2d) { return true; });
            lay_pieces(n, [](V2d) { return 0.0; });
            return wires::trolley_streets(d, n);
        };
        const auto s = sides();
        check("wires: a trolleybus' go on over one short street between", s.on.size() == 3 && s.through.size() == 2);
        way(2, {2, 3}, "no");
        check("wires: unless it is said to have none", sides().on.size() == 2);
    }
    { // the seafront: the sea in the east of a coast that goes north, a walk 8 m inland, steps to the beach at 200 m
        namespace sf = seafront;
        const std::vector<V2d> coast{{0, 0}, {0, 400}};
        sf::Site at;
        at.walk = [](V2d p) { return std::fabs(p.x + 8); };
        at.street = [](V2d p) { return std::fabs(p.x + 40); };
        at.free = [](V2d p, double by) { return !(p.y > 300 - by && p.y < 340 + by); }; // (a house on the wall)
        at.passed = [](V2d a, V2d b) { return (a.y < 200) != (b.y < 200); };
        at.fenced = [](V2d) { return false; };
        sf::Plan p;
        sf::along(coast, at, p);
        bool inland = true, clear = true;
        double m = 0;
        for (const auto& r : p.rails)
            for (std::size_t i = 0; i < r.size(); ++i) {
                inland = inland && r[i].x < 0 && r[i].x > -1, clear = clear && at.free(r[i], 0.5);
                if (i) m += len(r[i] - r[i - 1]);
            }
        check("seafront: a railing behind the wall, open at the steps and the house", p.rails.size() == 3 && inland && clear && m > 340 && m < 360);
        const auto sheds = std::count_if(p.seats.begin(), p.seats.end(), [](const sf::Seat& s) { return s.shelter; });
        check("seafront: benches that look at the sea, a shelter now and then", p.seats.size() >= 8 && sheds >= 1 && sheds <= 3 && std::all_of(p.seats.begin(), p.seats.end(), [](const sf::Seat& s) { return s.p.x < -2 && s.sea.x > 0.99; }));
        at.street = [](V2d) { return 500.0; };
        sf::Plan none;
        sf::along(coast, at, none);
        check("seafront: nothing on a shore with no town", none.rails.empty() && none.seats.empty());
    }
}
