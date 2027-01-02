// What stands at the corners and on the sidewalks (corner_things.hpp): which, where and how much room it leaves, off small made-up towns;
// its models and its picture. Included by route_map_gen_test.cpp's self_test (its `check` counts what fails).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>

#include "routegen/corner_things.hpp"
#include "routegen/graph.hpp"
#include "routegen/route_signs.hpp"

static void checks_esquinas(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    using corners::Thing;
    struct Town {
        OsmData d;
        void node(std::int64_t id, double x, double y, Tags t = {}) { // (metres round -38, -57.55)
            auto& n = d.nodes[id];
            n.lat = -38.0 + y / 111195.0, n.lon = -57.55 + x / (111195.0 * std::cos(38.0 * 0.017453292519943295)), n.tags = std::move(t);
        }
        void way(std::int64_t id, std::vector<std::int64_t> n, const char* highway, const char* name, Tags more = {}) {
            OWay w;
            w.id = id, w.nodes = std::move(n), w.tags = std::move(more);
            w.tags.push_back({"highway", highway}), w.tags.push_back({"name", name});
            d.ways[id] = std::move(w);
        }
        [[nodiscard]] Network net(double slope = 0) const {
            Frame fr;
            fr.set_origin(-38.0, -57.55);
            auto n = build_network(d, fr, {}, 100, false, nullptr, {}, [](V2d) { return true; });
            lay_pieces(n, [slope](V2d p) { return p.x * slope; });
            return n;
        }
    };
    const auto grid = [](const char* across) { // five streets by five, 110 m apart
        Town t;
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 5; ++x) t.node(100 + y * 10 + x, x * 110 - 220, y * 110 - 220, x == 2 && y == 2 ? Tags{{"highway", "traffic_signals"}} : Tags{});
        for (int y = 0; y < 5; ++y) t.way(1 + y, {100 + y * 10, 101 + y * 10, 102 + y * 10, 103 + y * 10, 104 + y * 10}, y == 2 ? across : "residential", ("Calle " + std::to_string(y)).c_str());
        for (int x = 0; x < 5; ++x) t.way(11 + x, {100 + x, 110 + x, 120 + x, 130 + x, 140 + x}, x == 2 ? across : "residential", ("Pasaje " + std::to_string(x)).c_str());
        return t;
    };
    const Network flat = grid("secondary").net(), hill = grid("secondary").net(0.06);
    const auto lights = [](const Network& n, int c) { return c >= 0 && n.clusters[static_cast<std::size_t>(c)].signals; };
    const auto all_of = [&](const Network& n, const corners::Kit& k, int life) {
        std::vector<corners::ThingAt> v;
        for (std::size_t i = 0; i < n.edges.size(); ++i)
            for (auto q : corners::along(n.edges[i], k, [life](double, int) { return life; }, lights(n, n.edges[i].a), lights(n, n.edges[i].b), false)) q.edge = static_cast<int>(i), v.push_back(q);
        return v;
    };
    const auto of = [](const std::vector<corners::ThingAt>& v, Thing w) { return static_cast<int>(std::count_if(v.begin(), v.end(), [&](const auto& q) { return q.what == w; })); };
    double metres = 0; // of sidewalk
    for (const auto& e : flat.edges) metres += 2 * e.length;

    // ---- how many ----
    static const char* kSome[] = {"AR", "US", "GB", "FR", "ES", "IT", "DE", "JP", "CN", "TH", "IN", "NG", "TR", "BR", "PL", "AU", "NL", "KR", "MX", ""};
    bool none = true, more = true, few = true, sound = true, pass = true, kerb = true, dark = true, words = true;
    for (const char* cc : kSome) {
        const auto k = corners::kit_of(cc);
        const auto nobody = all_of(flat, k, 0), houses = all_of(flat, k, 1), town = all_of(flat, k, 2), shops = all_of(flat, k, 3);
        const auto stands = [](const std::vector<corners::ThingAt>& v) { return static_cast<double>(std::count_if(v.begin(), v.end(), [](const auto& q) { return q.row == corners::Row::kerb || q.row == corners::Row::wall; })); };
        none = none && nobody.empty();
        more = more && stands(shops) > stands(town) && stands(town) > stands(houses);
        few = few && metres / (std::max)(1.0, stands(shops)) > 7 && metres / (std::max)(1.0, stands(shops)) < 60 && metres / (std::max)(1.0, stands(houses)) > 40;
        words = words && !k.words.letters.empty() && !k.words.papers.empty() && !k.words.circus.empty();
        for (const auto* v : {&houses, &town, &shops})
            for (const auto& q : *v) {
                const Edge& e = flat.edges[static_cast<std::size_t>(q.edge)];
                const auto at = on_street(e, q.s);
                const auto x = corners::extent_of(q);
                const V2d right = right_of(at.d);
                const double off = std::fabs(dot(q.p - at.p, right)) - e.cls.road_half(), wide = 0.1 * (q.side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm);
                sound = sound && std::fabs(len(q.face) - 1) < 1e-6 && q.s > 0 && q.s < e.length && std::fabs(dot(q.p - at.p, at.d)) < 0.05;
                if (q.row == corners::Row::road) {
                    kerb = kerb && off < -0.1;
                    continue;
                }
                kerb = kerb && off - x.deep >= (x.tall ? 0.6 : 0.45) - 1e-6 && off + x.deep <= wide + 1e-6;
                if (q.row != corners::Row::any) pass = pass && (std::max)(off - x.deep, wide - off - x.deep) >= 1.2 - 1e-6;
                if (x.tall && ((lights(flat, e.b) && q.side > 0 && q.s > e.length - 12) || (lights(flat, e.a) && q.side < 0 && q.s < 12))) dark = false;
            }
    }
    check("esquinas: nothing where nobody lives", none);
    check("esquinas: more in a town than among houses, most among shops", more);
    check("esquinas: neither empty nor crammed (7 to 60 m of sidewalk to each among shops)", few);
    check("esquinas: every kind of country has its words", words);
    check("esquinas: each stands at its place on its street", sound);
    check("esquinas: 0.45 m off the kerb, 0.6 what is tall, and on the sidewalk", kerb);
    check("esquinas: 1.2 m stay free for who walks", pass);
    check("esquinas: nothing tall before the lights", dark);

    // ---- whose they are ----
    const auto ar = corners::kit_of("AR"), gb = corners::kit_of("GB"), us = corners::kit_of("US"), cn = corners::kit_of("CN"), jp = corners::kit_of("JP");
    const auto v_ar = all_of(flat, ar, 3), v_us = all_of(flat, us, 3), v_cn = all_of(flat, cn, 3), v_jp = all_of(flat, jp, 3), v_gb = all_of(flat, gb, 3);
    check("esquinas: newsstands in Argentina, none in Japan", of(v_ar, Thing::kiosk) >= 4 && of(v_jp, Thing::kiosk) == 0);
    check("esquinas: hydrants in the United States, vending machines in Japan", of(v_us, Thing::hydrant) >= 12 && of(v_jp, Thing::vending) >= 15 && of(v_ar, Thing::vending) == 0);
    check("esquinas: rows of scooters and railings in China, red pillars in Britain", of(v_cn, Thing::scooters) >= 15 && cn.rails == 2 && gb.of(Thing::post_box).shape == 0 && gb.of(Thing::post_box).paint.r > 150 && of(v_gb, Thing::post_box) >= 4);
    check("esquinas: poles with wires in Japan, none in China nor Germany", jp.wires == 2 && cn.wires == 0 && corners::kit_of("DE").wires == 0);
    check("esquinas: the same every time", [&] {
        const auto w = all_of(flat, ar, 3);
        return w.size() == v_ar.size() && std::equal(w.begin(), w.end(), v_ar.begin(), [](const auto& a, const auto& b) { return a.what == b.what && a.p.x == b.p.x && a.p.y == b.p.y && a.seed == b.seed; });
    }());
    check("esquinas: on a slope each is as high as its sidewalk", [&] {
        const auto w = all_of(hill, ar, 3);
        return !w.empty() && std::all_of(w.begin(), w.end(), [&](const auto& q) { return std::fabs(q.z - (on_street(hill.edges[static_cast<std::size_t>(q.edge)], q.s).z + (q.row == corners::Row::road ? 0.10 : 0.25))) < 0.02 && std::fabs(q.rise) < 0.1; });
    }());

    check("esquinas: a newsstand and a column for posters go on a sidewalk of 3 m, none on one of 2.5", [&] {
        bool ok = false;
        for (const Edge& e : flat.edges) {
            if (e.cls.side_l_dm != 30 || e.cls.side_r_dm != 30 || e.length < 40) continue;
            if (std::any_of(e.pieces.begin(), e.pieces.end(), [](const Piece& x) { return x.radius != 0; })) continue; // (a straight one)
            Edge thin = e;
            thin.cls.side_l_dm = thin.cls.side_r_dm = 25;
            ok = true;
            for (const Thing w : {Thing::kiosk, Thing::ad_column}) {
                corners::ThingAt q, p;
                q.what = p.what = w, q.s = p.s = e.length / 2;
                ok = ok && corners::seat(e, q, 0) && !corners::seat(thin, p, 0);
            }
            break;
        }
        return ok;
    }());
    {
        corners::ThingAt q; // a newsstand at the right of a street that goes north, its back to it
        q.what = Thing::kiosk, q.face = {1, 0};
        const V2d north{0, 1};
        check("esquinas: nothing across from a newsstand leaves less than 1.2 m", corners::narrows(q, north, {1.5, 0}, 0.2) && !corners::narrows(q, north, {2.1, 0}, 0.2) && !corners::narrows(q, north, {1.5, 2.5}, 0.2));
        check("esquinas: nothing tall before a light, behind it or beside it may", corners::hides_light(q, {0, -1}, {0.5, -5}) && !corners::hides_light(q, {0, -1}, {0.5, 5}) && !corners::hides_light(q, {0, -1}, {4, -5}));
        q.what = Thing::bollard;
        check("esquinas: a bollard hides no light", !corners::hides_light(q, {0, -1}, {0.5, -5}));
    }

    // ---- the mapped ones ----
    const auto is = [&](const Tags& t, Thing w) { return corners::told_by(t, ar).what == w; };
    check("esquinas: what OpenStreetMap says is read", is({{"amenity", "post_box"}}, Thing::post_box) && is({{"emergency", "fire_hydrant"}}, Thing::hydrant) && is({{"emergency", "fire_hydrant"}, {"fire_hydrant:type", "underground"}}, Thing::cover) &&
                                                           is({{"advertising", "column"}}, Thing::ad_column) && is({{"amenity", "vending_machine"}, {"vending", "parking_tickets"}}, Thing::meter) && is({{"shop", "kiosk"}}, Thing::kiosk) && is({{"man_made", "manhole"}}, Thing::cover));
    check("esquinas: what is on a wall, inside or under the ground is not", is({{"amenity", "clock"}, {"support", "wall_mounted"}}, Thing::count) && is({{"amenity", "vending_machine"}, {"indoor", "yes"}}, Thing::count) && is({{"amenity", "vending_machine"}, {"vending", "cigarettes"}}, Thing::count) &&
                                                                          is({{"highway", "bus_stop"}}, Thing::count));
    check("esquinas: a stand's size and the way it looks", corners::told_by({{"amenity", "bicycle_parking"}, {"capacity", "8"}, {"direction", "SE"}}, ar).n == 4 && corners::told_by({{"amenity", "bicycle_parking"}, {"direction", "SE"}}, ar).looks == 135);
    check("esquinas: mapped by a third, they are all there are", corners::enough_mapped(10, 30) && !corners::enough_mapped(9, 30) && !corners::enough_mapped(0, 0));

    // ---- railings, poles ----
    const auto runs = corners::rail_runs(100, 2, 2, {{40, 52}, {48, 60}, {-5, 6}, {95, 120}});
    check("esquinas: a railing leaves its openings", runs.size() == 2 && runs[0] == std::pair{6.0, 40.0} && runs[1] == std::pair{60.0, 95.0});
    check("esquinas: none in what is left of a short street", corners::rail_runs(9, 2, 2, {{4, 6}}).empty());
    const auto lines = corners::plan_lines(flat, [&](int) { return 1; }, [](V2d) { return true; });
    double longest = 0;
    std::vector<int> ties(lines.poles.size(), 0);
    for (const auto& [a, b] : lines.spans) longest = (std::max)(longest, len(lines.poles[static_cast<std::size_t>(a)].p - lines.poles[static_cast<std::size_t>(b)].p)), ++ties[static_cast<std::size_t>(a)], ++ties[static_cast<std::size_t>(b)];
    check("esquinas: poles some 30 m apart, each with its wires, no more than two ways", lines.poles.size() > 80 && longest < 46 && std::all_of(ties.begin(), ties.end(), [](int n) { return n >= 1 && n <= 2; }));
    check("esquinas: the wires go on over the crossings", lines.spans.size() > lines.poles.size() * 9 / 10);

    // ---- the models ----
    bool full = true, on_sheet = true, stand = true, within = true, light = true;
    for (const char* cc : {"AR", "GB", "US", "FR", "CN", "JP", "BR", "IN"}) {
        const auto k = corners::kit_of(cc);
        for (int i = 0; i < corners::kThings; ++i) {
            const auto w = static_cast<Thing>(i);
            if (w == Thing::rail || w == Thing::pit || w == Thing::pole) continue;
            corners::ThingAt q;
            q.what = w, q.shape = k.of(w).shape, q.seed = 12345u * static_cast<unsigned>(i + 1), q.face = {0, 1};
            if (w == Thing::scooters || w == Thing::bikes || w == Thing::bike_rack || w == Thing::docks) q.n = 4, q.turn = 90;
            omsi::o3d::WritableMesh m;
            corners::draw(m, k, q, {0, 0}, 0);
            full = full && !m.triangles.empty();
            const auto x = corners::extent_of(q);
            float low = 9;
            for (const auto& p : m.vertices) {
                on_sheet = on_sheet && p.uv[0] >= 0 && p.uv[0] <= 1 && p.uv[1] >= 0 && p.uv[1] <= 1 && std::isfinite(p.position[2]);
                low = (std::min)(low, p.position[2]);
                const double over = w == Thing::stall || w == Thing::kiosk || w == Thing::vending || w == Thing::cabinet || w == Thing::lamp_box ? 0.9 : 0.3; // (an awning, a bin beside)
                within = within && std::fabs(p.position[0]) < x.half + over && std::fabs(p.position[1]) < x.deep + over;
            }
            stand = stand && low > -0.12f && low < 0.05f;
            light = light && m.triangles.size() < 900;
        }
        omsi::o3d::WritableMesh m;
        corners::draw_pit(m, k, {0, 0}, 0, {0, 1}, 0.6, 3), corners::draw_pole(m, k, {0, 0}, 0, {0, 1}, 3), corners::draw_wires(m, k, {0, 0}, 0, {0, 1}, {0, 30}, 0, {0, 1}), corners::draw_rail(m, k, {{{0, 0}, 0}, {{3, 0}, 0}});
        full = full && m.triangles.size() > 100;
    }
    check("esquinas: every thing has a model", full);
    check("esquinas: it is all on its picture", on_sheet);
    check("esquinas: it stands on the ground", stand);
    check("esquinas: it keeps to the room it was given", within);
    check("esquinas: under 900 triangles each", light);

    // ---- the files ----
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "feditor_esquinas";
    fs::remove_all(dir, ec);
    omsi::o3d::WritableMesh m, walls;
    corners::ThingAt q;
    q.what = Thing::kiosk, q.face = {0, 1};
    corners::draw(m, ar, q, {0, 0}, 0), corners::draw_walls(walls, q, {0, 0}, 0);
    const auto text = [&](const char* name) {
        std::ifstream in(dir / name);
        std::stringstream s;
        s << in.rdbuf();
        return s.str();
    };
    const bool wrote = corners::write(dir, "cosas_x", ar, m, walls, 240) && corners::write(dir, "cosas_y", ar, m, {}, 240);
    const std::string a = text("cosas_x.sco"), b = text("cosas_y.sco");
    check("esquinas: written, cut out by its alpha, lit at night, gone from afar", wrote && a.find("[matl_alpha]\n1") != std::string::npos && a.find("[matl_nightmap]\nf4_cosas_ar_n.dds") != std::string::npos && a.find("[absheight]") != std::string::npos && a.find("cosas_nada.o3d") != std::string::npos);
    check("esquinas: a bus runs into a newsstand, into nothing else", a.find("[collision_mesh]\ncosas_x_c.o3d") != std::string::npos && a.find("[nocollision]") == std::string::npos && b.find("[nocollision]") != std::string::npos && fs::exists(dir / "model" / "cosas_x_c.o3d", ec));
    check("esquinas: one picture, by day and by night", fs::file_size(dir / "texture" / "f4_cosas_ar.dds", ec) > 4000000 && fs::file_size(dir / "texture" / "f4_cosas_ar_n.dds", ec) > 500000);
    fs::remove_all(dir, ec);
}
