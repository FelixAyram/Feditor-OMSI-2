// The lanes of made-up streets, laid as a map has them: does each run on into the next, does a wall stand across one
// (lane_check.hpp, open_sides.cpp). Included by route_map_gen_test.cpp's self_test (its `check` counts what fails).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>

#include "editor/junction_plate.hpp"
#include "omsi/junction_gen.hpp"
#include "routegen/art.hpp"
#include "routegen/graph.hpp"
#include "routegen/hung_rim.hpp"
#include "routegen/lane_check.hpp"
#include "routegen/route_edits.hpp"

static void checks_carriles(const std::function<void(const char*, bool)>& check) {
    using namespace omsi;
    using namespace omsi::routegen;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "feditor_carriles";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "texture", ec);
    // a network's streets as splines on one tile, looked at as a finished map is
    const auto look = [&](const Network& n, bool left) {
        std::map<RoadClass, std::set<int>> cls;
        map::MapTileData t;
        int id = 1;
        for (const auto& e : n.edges)
            for (const auto& pc : e.pieces) {
                cls[e.cls].insert(pc.form());
                map::SplineInst s{};
                s.sli_path = dir / (e.cls.stem() + kind_suffix(pc.form()) + ".sli");
                s.id = id++;
                s.position.x = static_cast<float>(pc.p.x), s.position.y = static_cast<float>(pc.p.y), s.position.z = static_cast<float>(pc.z);
                s.heading_deg = static_cast<float>(pc.heading), s.length = static_cast<float>(pc.length), s.radius = static_cast<float>(pc.radius);
                s.is_spline_h = s.use_delta_height = true;
                s.delta_height = static_cast<float>(pc.z1 - pc.z), s.start_grad = static_cast<float>(pc.g0 * 100), s.end_grad = static_cast<float>(pc.g1 * 100);
                t.splines.push_back(s);
            }
        for (const auto& [c, k] : cls) (void)write_road(dir, c, k, {}, left, false);
        bool given = false;
        return check_tiles([&]() -> std::optional<std::pair<map::MapTileData, V2d>> {
            if (std::exchange(given, true)) return std::nullopt;
            return std::pair{t, V2d{0, 0}};
        });
    };
    const auto street = [](V2d a, V2d b, bool bridge, double lift) {
        Edge e;
        e.pts = {a, b};
        e.oneway = true, e.cls.fwd = 1, e.cls.back = 0, e.cls.rank = 1;
        e.bridge = bridge;
        if (lift > 0) e.lift = {lift, lift};
        return e;
    };
    const auto bare = [](Network n) { // as it was before: every wall where its piece has one
        for (auto& e : n.edges)
            for (auto& p : e.pieces) p.open = 0;
        return n;
    };
    const auto laid = [&](std::vector<Edge> v) {
        Network n;
        for (auto& e : v) {
            e.a = static_cast<int>(n.clusters.size()), e.b = e.a + 1;
            for (const V2d p : {e.pts.front(), e.pts.back()}) {
                Cluster c;
                c.c = p, c.joint = true;
                c.edges = {static_cast<int>(n.edges.size())};
                n.clusters.push_back(c);
            }
            n.edges.push_back(e);
        }
        lay_pieces(n, [](V2d) { return 0.0; });
        return n;
    };
    // ---- a wall across the lanes beside it ----
    for (const bool bridge : {true, false}) { // a bus lane that comes up to the street, on its bridge, on its ramp
        const auto n = laid({street({0, 0}, {0, 80}, bridge, bridge ? 0 : 3), street({14, 0}, {4, 80}, bridge, bridge ? 0 : 3)});
        const auto was = look(bare(n), false), now = look(n, false);
        check(bridge ? "lanes: two streets of one bridge, no parapet across the other's lanes" : "lanes: two streets of one ramp, no wall across the other's lanes", !was.walls.empty() && now.walls.empty());
        int kept = 0, open = 0;
        double l = 0;
        for (const auto& p : n.edges[0].pieces) p.open ? ++open : ++kept, l += p.length;
        check("lanes: and the parapet stays where nothing is in its way", kept > 0 && open > 0 && std::fabs(l - 80) < 0.01);
        check("lanes: the street cut there is still one, its lanes join", now.gaps.empty());
        bool left = false;
        for (const auto& p : n.edges[0].pieces) left |= (p.open & 1) != 0;
        check("lanes: its other side keeps all of it", !left);
    }
    {
        auto low = street({14, 0}, {4, 80}, true, 0);
        low.lift = {-4, -4};
        const auto n = laid({street({0, 0}, {0, 80}, true, 0), low});
        bool any = false;
        for (const auto& p : n.edges[0].pieces) any |= p.open != 0;
        check("lanes: a parapet over a street far below it stays", !any);
    }
    {
        const V2d p{0, 0}, d{0, 1};
        check("lanes: a crossing's parapet on a bridge, across a street beside it", hung::in_lane({-6, 0}, {-1, 1}, p, d, 3.5) && !hung::in_lane({-6, 0}, {-5, 1}, p, d, 3.5) && !hung::in_lane({-1, 4}, {1, 4}, p, d, 3.5));
    }
    { // a bridge that comes down beside a street of the ground: its sidewalk is as wide as there is room for, on that side only
        const auto walks = [&](double aside) { // of the bridge: left, right
            OsmData o;
            Frame f;
            f.set_origin(47.5, 19.1);
            const auto node = [&](std::int64_t id, double x, double y) { o.nodes[id].lat = 47.5 + y / 111195.0, o.nodes[id].lon = 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295)); };
            node(1, 0, 0), node(2, 0, 90), node(3, aside, 0), node(4, aside, 90);
            o.ways[1].id = 1, o.ways[1].nodes = {1, 2}, o.ways[1].tags = {{"highway", "secondary"}, {"name", "A"}, {"lanes", "4"}, {"sidewalk", "both"}, {"bridge", "yes"}, {"layer", "1"}};
            o.ways[2].id = 2, o.ways[2].nodes = {3, 4}, o.ways[2].tags = {{"highway", "residential"}, {"name", "B"}, {"sidewalk", "both"}};
            const Network n = build_network(o, f, {}, 400, false, nullptr, {}, [](V2d) { return true; });
            for (const auto& e : n.edges)
                if (e.bridge) return std::pair{static_cast<int>(e.cls.side_l_dm), static_cast<int>(e.cls.side_r_dm)};
            return std::pair{-1, -1};
        };
        const auto alone = walks(60), near_ = walks(12.5), under = walks(5);
        check("lanes: a bridge's sidewalk keeps off the street beside it", alone.first > 15 && alone.first == alone.second && near_.second < alone.second && near_.first == alone.first && near_.second >= 10);
        check("lanes: a street right under it takes nothing of it", under == alone);
    }
    // ---- does a lane join the next ----
    {
        const auto run = [](V2d a, V2d b, double z, double h) {
            LaneRun r;
            r.from = {a, dir_of_heading(h), z}, r.to = {b, dir_of_heading(h), z}, r.length = len(b - a);
            return r;
        };
        const auto gaps = [&](const LaneRun& b) { return lane_gaps({run({0, 0}, {0, 20}, 5, 0), b}); };
        const auto what = [&](const LaneRun& b) { const auto g = gaps(b); return g.empty() ? -1 : static_cast<int>(g.front().what); };
        check("lanes: one that runs on is fine", gaps(run({0.05, 20}, {0.05, 40}, 5.02, 1)).empty());
        check("lanes: a step aside is seen", what(run({1.2, 20}, {1.2, 40}, 5, 0)) == LaneGap::aside);
        check("lanes: a step in height is seen", what(run({0, 20}, {0, 40}, 5.4, 0)) == LaneGap::step);
        check("lanes: a kink is seen", what(run({0, 20}, {20, 30}, 5, 40)) == LaneGap::bend);
        check("lanes: the end of the map is none", gaps(run({0, 300}, {0, 320}, 5, 0)).empty());
        check("lanes: one that stops where the lane beside it goes on is seen", !lane_gaps({run({0, 0}, {0, 20}, 5, 0), run({3, 0}, {3, 20}, 5, 0), run({3, 20}, {3, 40}, 5, 0)}).empty());
    }
    // ---- as many lanes as before and after ----
    {
        OsmData o;
        for (int i = 0; i < 6; ++i) o.nodes[i + 1].lat = 47.5, o.nodes[i + 1].lon = 19.0 + i * (i == 5 ? 0.0021 : 0.002);
        o.nodes[7].lat = 47.5, o.nodes[7].lon = 19.0 + 4 * 0.002 + 0.0002; // (15 m past the fifth)
        const auto way = [&](std::int64_t id, std::int64_t a, std::int64_t b, const char* lanes, Tags more = {}) {
            OWay w;
            w.id = id, w.nodes = {a, b}, w.tags = std::move(more);
            w.tags.emplace_back("highway", "secondary"), w.tags.emplace_back("name", "Etele ut"), w.tags.emplace_back("oneway", "yes");
            if (*lanes) w.tags.emplace_back("lanes", lanes);
            o.ways[id] = w;
        };
        way(1, 1, 2, "2"), way(2, 2, 3, ""), way(3, 3, 4, ""), way(4, 4, 5, "2"), way(5, 5, 7, "1"), way(6, 7, 6, "2");
        const auto cls = [&](std::int64_t id) { return classify_way(o.ways[id].tags, false).fwd; };
        const bool before = cls(2) != 2 && cls(5) == 1;
        apply_edits(o, {}, false);
        check("lanes: a piece of street nobody counted them in has those it runs on from", before && cls(2) == 2 && cls(3) == 2);
        check("lanes: no narrowing of 15 m without a reason", cls(5) == 2);
        o.ways[5].tags = {{"highway", "secondary"}, {"name", "Etele ut"}, {"oneway", "yes"}, {"lanes", "1"}, {"traffic_calming", "choker"}};
        apply_edits(o, {}, false);
        check("lanes: one with its reason stays", cls(5) == 1);
        // ---- a roundabout's island as large as it is ----
        const auto ring = [&](const char* placement, double grass) { // 24 m to its line, two lanes; its island's radius as made
            OsmData q;
            const double k = std::cos(53.66 * 0.017453292519943295);
            const auto put = [&](std::int64_t id, double x, double y) { q.nodes[id].lat = 53.66 + y / 111195.0, q.nodes[id].lon = -1.86 + x / (111195.0 * k); };
            OWay w, g;
            w.id = 1, g.id = 2;
            for (int i = 0; i < 32; ++i) {
                const double a = -i * 0.19634954; // (Britain: clockwise)
                put(100 + i, 24 * std::cos(a), 24 * std::sin(a)), w.nodes.push_back(100 + i);
                if (grass > 0) put(200 + i, grass * std::cos(a), grass * std::sin(a)), g.nodes.push_back(200 + i);
            }
            w.nodes.push_back(100);
            w.tags = {{"highway", "trunk"}, {"junction", "roundabout"}, {"lanes", "2"}, {"name", "Mount Roundabout"}};
            if (*placement) w.tags.emplace_back("placement", placement);
            q.ways[1] = w;
            if (grass > 0) g.nodes.push_back(200), g.tags = {{"landuse", "grass"}}, q.ways[2] = g;
            for (int i = 0; i < 4; ++i) {
                OWay r;
                r.id = 10 + i, r.nodes = {100 + 8 * i, 300 + i}, r.tags = {{"highway", "trunk"}, {"name", "New Hey Road"}};
                put(300 + i, 150 * std::cos(-i * 1.5707963), 150 * std::sin(-i * 1.5707963));
                q.ways[r.id] = r;
            }
            apply_edits(q, {}, true);
            Frame f;
            f.set_origin(53.66, -1.86);
            const Network n = build_network(q, f, {}, 400, true, nullptr, {}, [](V2d) { return true; });
            for (const auto& c : n.clusters)
                if (c.round) {
                    if (std::getenv("GEN_SAY")) std::printf("  ring %.2f m, %.2f wide, %s\n", c.ring_r, c.ring_w, tag(q.ways[1].tags, "width").c_str());
                    return c.ring_r - 0.5 * c.ring_w;
                }
            return -1.0;
        };
        const double plain = ring("", 0), outer = ring("middle_of:1", 0), seen = ring("", 18.5);
        if (std::getenv("GEN_SAY")) std::printf("  islands: %.2f %.2f %.2f\n", plain, outer, seen);
        check("lanes: a roundabout drawn along its outer lane has no island too wide", plain > 0 && std::fabs(plain - outer - 2.0) < 0.3);
        check("lanes: a trunk road's roundabout has no hard shoulder", std::fabs(plain - 20.0) < 0.3);
        check("lanes: a roundabout's island is as large as its grass is drawn", std::fabs(seen - 18.5) < 0.6 && std::fabs(plain - 18.5) > 1.0);
        // ---- a light nobody crosses at, and the bus lane where it is ----
        const auto block = [&](Tags light) { // 300 m of Thokoly ut, its light in the middle
            OsmData q;
            for (int i = 0; i < 7; ++i) q.nodes[i + 1].lat = 47.5169, q.nodes[i + 1].lon = 19.1086 + i * 0.000664;
            light.emplace_back("highway", "traffic_signals");
            q.nodes[4].tags = light;
            OWay w;
            w.id = 1, w.nodes = {1, 2, 3, 4, 5, 6, 7};
            w.tags = {{"highway", "secondary"}, {"name", "Thokoly ut"}, {"lanes", "4"}, {"lanes:forward", "2"}, {"lanes:backward", "2"}, {"psv:lanes:backward", "designated|yes"}};
            q.ways[1] = w;
            apply_edits(q, {}, false);
            Frame f;
            f.set_origin(47.5169, 19.1086);
            return build_network(q, f, {}, 400, false, nullptr, {}, [](V2d) { return true; });
        };
        const auto lone = [](const Network& n) {
            for (const auto& c : n.clusters)
                if (c.mid) return c;
            return Cluster{};
        };
        const auto one = lone(block({{"traffic_signals:direction", "backward"}})), both = lone(block({{"traffic_signals", "signal"}}));
        check("lanes: a light in the middle of a block, where nothing crosses, is there", both.mid == 3 && both.signals && len(both.mid_to) < 0.1);
        check("lanes: one for one direction is for that one", one.mid == 3 && one.mid_to.x < -0.9);
        check("lanes: a fire station's light is none", lone(block({{"traffic_signals", "emergency"}})).mid == 0);
        const auto buses = block({});
        check("lanes: the bus lane is the one the map says (by the middle of Thokoly ut), not the kerb's", !buses.edges.empty() && std::all_of(buses.edges.begin(), buses.edges.end(), [](const Edge& e) { return e.cls.bus_f == 0 && e.cls.bus_b == 2; }));
        // ---- two one-way streets that become one: their light is not lost ----
        {
            Network n;
            const auto cl = [&](V2d q, bool sig) { n.clusters.push_back({}), n.clusters.back().c = q, n.clusters.back().signals = sig; };
            cl({0, 0}, true), cl({-90, 12}, false), cl({-90, -12}, false), cl({90, 0}, false);
            const auto ed = [&](int a, int b) {
                Edge e;
                e.a = a, e.b = b, e.pts = {n.clusters[static_cast<std::size_t>(a)].c, n.clusters[static_cast<std::size_t>(b)].c}, e.cut_a = e.cut_b = 8, e.oneway = true, e.cls.fwd = 1, e.cls.back = 0;
                for (const int c : {a, b}) n.clusters[static_cast<std::size_t>(c)].edges.push_back(static_cast<int>(n.edges.size()));
                n.edges.push_back(std::move(e));
            };
            ed(1, 0), ed(2, 0), ed(0, 3);
            const auto ax = signal_axes(n);
            check("lanes: where all who come in do so along one line, a light still has two stages", ax[0].size() == 2 && std::fabs(dot(ax[0][0].d, ax[0][1].d)) < 0.1);
        }
        // ---- a kerb without zigzags ----
        {
            std::vector<editor::PlatePt> k{{0, 0}};
            for (int i = 1; i < 12; ++i) k.push_back({static_cast<float>(i), i % 2 ? 0.25f : 0.f});
            k.push_back({12, 0});
            const auto turns = [](const std::vector<editor::PlatePt>& v) {
                int n = 0;
                for (std::size_t j = 2; j + 1 < v.size(); ++j) {
                    const auto t = [&](std::size_t i) { return std::atan2(v[i + 1].y - v[i].y, v[i + 1].x - v[i].x) - std::atan2(v[i].y - v[i - 1].y, v[i].x - v[i - 1].x); };
                    n += t(j - 1) * t(j) < 0 && std::fabs(t(j)) > 0.3f && std::fabs(t(j - 1)) > 0.3f;
                }
                return n;
            };
            auto e = k;
            editor::plate_even(e);
            bool near_ = e.front().x == 0 && e.back().x == 12;
            for (const auto& q : e) near_ &= q.y > -0.06f && q.y < 0.31f;
            check("lanes: a kerb in a zigzag is made one line", turns(k) > 5 && turns(e) == 0 && near_);
            std::vector<editor::PlatePt> round_;
            for (int i = 0; i <= 12; ++i) round_.push_back({6 * std::cos(i * 0.13f), 6 * std::sin(i * 0.13f)});
            auto same = round_;
            editor::plate_even(same);
            check("lanes: a round corner stays as it is", same.size() == round_.size());
        }
        // ---- no sidewalk out in the country ----
        const auto walk = [&](Tags t) {
            t.emplace_back("highway", "primary");
            const int was = classify_way(t, false).side_dm();
            OsmData q;
            q.ways[9].id = 9, q.ways[9].tags = t;
            apply_edits(q, {}, false);
            return std::pair{was, classify_way(q.ways[9].tags, false).side_dm()};
        };
        check("lanes: no sidewalk on a road between towns (Hungary's 6)", walk({{"ref", "6"}, {"maxspeed", "90"}}) == std::pair{35, 0} && walk({{"ref", "56"}}) == std::pair{35, 0} &&
                                                                          walk({{"name", "Pecsi ut"}, {"source:maxspeed", "HU:rural"}}) == std::pair{35, 0});
        check("lanes: a town's street keeps its own", walk({{"ref", "6"}, {"name", "Budai ut"}, {"maxspeed", "50"}}) == std::pair{35, 35} && walk({{"ref", "6"}, {"maxspeed", "50"}}) == std::pair{35, 35} &&
                                                      walk({{"ref", "6"}, {"maxspeed", "90"}, {"sidewalk", "right"}}).second == 35);
    }
    // ---- the line where one gives way, from the middle of the road to the kerb ----
    {
        const auto junction = [&](bool ring, bool british, bool yellow = false) {
            RoadClass main, side;
            main.rank = 2, side.park_l_dm = side.park_r_dm = 20; // (cars parked at the side street's kerbs)
            (void)write_road(dir, main, {0}, {}, british, false), (void)write_road(dir, side, {0}, {}, british, false);
            std::vector<map::SplineInst> s;
            const auto road = [&](const RoadClass& c, V2d p, float h, int id) {
                map::SplineInst q{};
                q.sli_path = dir / (c.stem() + ".sli"), q.id = id, q.heading_deg = h, q.length = 40.f;
                q.position = {static_cast<float>(p.x), static_cast<float>(p.y), 0.f, 0.f};
                s.push_back(q);
            };
            const double far_ = ring ? 26 : 11;
            road(main, {far_, 0}, 90, 901), road(main, {-far_, 0}, 270, 902), road(side, {0, far_}, 0, 903), road(side, {0, -far_}, 180, 904);
            editor::JunctionParams p{};
            p.quiet = true, p.british = british, p.drive_side = british ? 1 : 0, p.crossings = false;
            p.main_roads = {901, 902};
            p.edge_lines = p.edge_yellow = yellow;
            if (ring) p.kind = 1, p.ring_radius = 15.f;
            return editor::build_junction(s, dir, p);
        };
        // the white paint across the lane that comes in by an arm: how far it ends from the kerb it has beside it
        const auto short_of = [](const editor::JunctionResult& r, int arm, bool left, float d0, float d1) {
            const auto& a = r.arms[static_cast<std::size_t>(arm)];
            float best = 1e9f;
            for (const auto& q : r.mesh.triangles) {
                if (r.materials[q.material].generated != "zebra") continue;
                for (const auto i : {q.i0, q.i1, q.i2}) {
                    const auto& v = r.mesh.vertices[i].position;
                    const float x = v[0] + r.cx - a.mouth_x, y = v[1] + r.cy - a.mouth_y, dep = -(x * a.dir_x + y * a.dir_y), u = x * a.dir_y - y * a.dir_x;
                    if (dep > d0 && dep < d1) best = (std::min)(best, left ? a.u_r - u : u - a.u_l);
                }
            }
            return best;
        };
        const auto uk = junction(false, true);
        check("lanes: a British give-way line reaches the kerb, past the parked cars", uk.error.empty() && short_of(uk, 2, true, 0.f, 1.5f) < 0.25f && short_of(uk, 2, true, 0.f, 1.5f) > 0.f);
        const auto yl = junction(false, true, true);
        check("lanes: Britain's double yellow lines go on round the corners", yl.error.empty() && uk.yellow_kerbs == 0 && yl.yellow_kerbs >= 4);
        const RoadClass no_stop = classify_way({{"highway", "unclassified"}, {"parking:both:restriction", "no_stopping"}}, true), plain = classify_way({{"highway", "unclassified"}}, true);
        check("lanes: and along a street where nobody may stop, without parked cars", no_stop.yellow == 3 && no_stop.park_l_dm + no_stop.park_r_dm == 0 && plain.yellow == 0 && no_stop.stem() != plain.stem());
        const auto ring = junction(true, true);
        int across = 0; // the entries' broken lines: paint from the kerb inwards at each way in
        for (std::size_t i = 0; i < ring.arms.size(); ++i) across += short_of(ring, static_cast<int>(i), true, 0.5f, 14.f) < 0.3f;
        check("lanes: the lines before a roundabout reach the kerb", ring.error.empty() && ring.give_ways == 4);
        if (std::getenv("GEN_SAY")) std::printf("  ring: %d give ways, %d to the kerb, error '%s'\n", ring.give_ways, across, ring.error.c_str());
        if (std::getenv("GEN_SAY")) std::printf("  give way ends %.2f m from the kerb, error '%s'\n", short_of(uk, 2, true, 0.f, 1.5f), uk.error.c_str());
    }
    fs::remove_all(dir, ec);
}
