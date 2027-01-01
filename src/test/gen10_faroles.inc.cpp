// The street lamps: which ones a country has, where they stand, their models and the .sco the game reads (package "faroles").
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "omsi/sco_types.hpp"
#include "omsi/vehicle/collision.hpp"
#include "routegen/graph.hpp"
#include "routegen/lamp_looks.hpp"
#include "routegen/route_signs.hpp"

static void checks_faroles(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    using F = LampForm;
    const auto one = [](F f, const std::vector<F>& of) { return std::find(of.begin(), of.end(), f) != of.end(); };
    // every kind of lamp a country can come to have there
    const auto kinds = [](const char* cc, int rank, double road, bool old = false, bool rural = false) {
        std::vector<LampLook> v;
        for (unsigned i = 0; i < 400; ++i) {
            const auto l = lamp_look({cc, rank, road, old, rural, i * 2654435761u});
            if (std::find(v.begin(), v.end(), l) == v.end()) v.push_back(l);
        }
        return v;
    };
    struct Land {
        const char* cc;
        std::vector<F> quiet, busy;
        F plaza, park;
    };
    static const Land kLands[] = {
        {"AR", {F::concrete, F::timber}, {F::bent}, F::globe, F::globe}, {"UY", {F::concrete, F::timber}, {F::bent}, F::globe, F::globe}, {"BR", {F::concrete, F::timber}, {F::bent}, F::globe, F::globe},
        {"MX", {F::concrete, F::timber}, {F::bent}, F::globe, F::globe}, {"IN", {F::concrete, F::bent}, {F::mast}, F::globe, F::globe}, {"NG", {F::concrete, F::timber}, {F::bent}, F::globe, F::globe},
        {"ZA", {F::timber, F::concrete}, {F::mast}, F::globe, F::globe}, {"ES", {F::bent, F::straight}, {F::bent}, F::classic, F::classic}, {"IT", {F::bent, F::straight}, {F::bent}, F::classic, F::classic},
        {"TR", {F::bent, F::straight}, {F::bent}, F::globe, F::globe}, {"DE", {F::straight}, {F::straight}, F::classic, F::disc}, {"NL", {F::straight}, {F::straight}, F::classic, F::disc},
        {"SE", {F::straight}, {F::straight}, F::classic, F::disc}, {"PL", {F::straight, F::bent}, {F::straight}, F::classic, F::classic}, {"FR", {F::straight, F::bent}, {F::straight}, F::classic, F::classic},
        {"HU", {F::straight, F::bent}, {F::straight}, F::classic, F::classic}, {"GB", {F::collar}, {F::collar}, F::classic, F::classic}, {"IE", {F::collar}, {F::collar}, F::classic, F::classic},
        {"US", {F::cobra, F::mast}, {F::mast}, F::acorn, F::acorn}, {"CA", {F::cobra, F::mast}, {F::mast}, F::acorn, F::acorn}, {"AU", {F::cobra, F::mast}, {F::mast}, F::disc, F::disc},
        {"JP", {F::grid, F::bent}, {F::bent}, F::disc, F::disc}, {"KR", {F::grid, F::bent}, {F::bent}, F::disc, F::disc}, {"TH", {F::grid, F::bent}, {F::mast}, F::globe, F::globe},
        {"CN", {F::straight, F::bent}, {F::ornate}, F::disc, F::disc}, {"AE", {F::bent, F::straight}, {F::ornate}, F::globe, F::globe}, {"RU", {F::concrete, F::straight}, {F::straight}, F::globe, F::globe},
        {"", {F::straight}, {F::straight}, F::classic, F::disc}};
    std::vector<LampLook> all;
    const auto keep = [&](const LampLook& l) {
        if (std::find(all.begin(), all.end(), l) == all.end()) all.push_back(l);
    };
    const std::set<std::string> europe{"ES", "IT", "DE", "NL", "SE", "PL", "FR", "HU", "GB", "IE", ""};
    bool forms = true, old = true, squares = true, sizes = true;
    std::string wrong;
    for (const auto& c : kLands) {
        for (int rank = 0; rank <= 2; ++rank)
            for (const bool rural : {false, true})
                for (const auto& l : kinds(c.cc, rank, rank == 2 ? 13 : 8, false, rural)) {
                    const bool good = one(l.form, rank == 2 ? c.busy : c.quiet);
                    if (!good) wrong += std::string(" ") + c.cc;
                    forms &= good, sizes &= l.high_dm >= 55 && l.high_dm <= 110 && l.arm_dm <= 30 && !l.twin && l.light != LampLight::none;
                    keep(l);
                }
        for (const auto& l : kinds(c.cc, 0, 6, true)) old &= (l.form == F::classic) == (europe.count(c.cc) > 0), keep(l);
        for (const auto& l : kinds(c.cc, 2, 14, true)) old &= l.form != F::classic; // (an avenue paved with setts is no old quarter)
        squares &= square_lamp(c.cc, true).form == c.plaza && square_lamp(c.cc, false).form == c.park && post_top(c.plaza);
        keep(square_lamp(c.cc, true)), keep(square_lamp(c.cc, false));
        for (const double half : {0.6, 1.5, 2.6, 3.5})
            for (unsigned i = 0; i < 6; ++i) {
                const auto l = median_look({c.cc, 2, 11, false, false, i * 2654435761u}, half);
                sizes &= l.twin && !post_top(l.form) && l.arm_dm * 0.1 > half + 0.2;
                keep(l);
            }
    }
    check(("lamps: each country has its own" + wrong).c_str(), forms);
    check("lamps: the old lantern only in Europe's old quarters", old);
    check("lamps: squares and parks", squares);
    {
        const LampStreet walk{"AR", 0, 7, true, false, 5, true}, abroad{"FR", 0, 7, true, false, 5, true};
        check("lamps: a street for people on foot", lamp_look(walk) == square_lamp("AR", false) && lamp_look(abroad).form == F::classic && lamp_row(walk, lamp_look(walk)).step < 25);
    }
    check("lamps: as high and as long as real ones", sizes);
    check("lamps: few enough models", kinds("AR", 0, 8).size() <= 6 && kinds("AR", 2, 13).size() <= 3 && kinds("GB", 0, 7).size() <= 3);
    check("lamps: the same street, the same lamp", lamp_look({"AR", 0, 8, false, false, 77}) == lamp_look({"AR", 0, 8, false, false, 77}));
    // ---- what the map says of one ----
    {
        const auto t = [](Tags g) { return lamp_told(g); };
        check("lamps: heights as people write them", t({{"height", "8"}}).high_dm == 80 && t({{"height", "8.2 m"}}).high_dm == 80 && t({{"height", "26 ft"}}).high_dm == 80 && t({{"height", "26'"}}).high_dm == 80 && t({{"height", "x"}}).high_dm == 0 && t({{"height", "40"}}).high_dm == 0);
        check("lamps: their light", t({{"light:colour", "orange"}}).light == LampLight::sodium && t({{"light:colour", "warm_white"}}).light == LampLight::warm && t({{"light:colour", "white"}}).light == LampLight::white && t({{"light:colour", "#ffb347"}}).light == LampLight::sodium && t({{"light:colour", "3000K"}}).light == LampLight::warm && t({{"light:method", "high_pressure_sodium"}}).light == LampLight::sodium && t({{"lamp_type", "LED"}}).light == LampLight::white && t({{"highway", "street_lamp"}}).light == LampLight::none);
        const LampStreet ar{"AR", 0, 8, false, false, 5}, de{"DE", 0, 7, false, false, 5}, es{"ES", 0, 7, false, false, 5 * 2654435761u};
        check("lamps: a mapped height", lamp_look(ar, t({{"height", "9"}})).high_dm == 90 && lamp_look(ar, t({{"height", "9"}})).form == lamp_look(ar).form);
        check("lamps: a low one has nothing over the road", post_top(lamp_look(ar, t({{"height", "4"}})).form) && lamp_look(ar, t({{"height", "4"}})).arm_dm == 0 && lamp_look(de, t({{"height", "4.5"}})).form == F::disc);
        check("lamps: a bent mast", lamp_look(de, t({{"lamp_mount", "bent_mast"}})).form == F::bent && lamp_look(de, t({{"lamp_mount", "bent_mast"}})).arm_dm >= 12);
        check("lamps: a straight mast", lamp_look(es, t({{"lamp_mount", "straight_mast"}})).form == F::straight);
        check("lamps: on the electric company's poles", lamp_look(de, t({{"support", "power_pole"}})).form == F::concrete && lamp_look({"US", 0, 9, false, false, 9}, t({{"support", "utility_pole"}})).form == F::cobra);
        check("lamps: gaslight", lamp_look(de, t({{"lamp_type", "gaslight"}})).form == F::classic && lamp_look(de, t({{"lamp_type", "gaslight"}})).light == LampLight::warm);
        for (const char* cc : {"AR", "DE", "GB", "US", "JP", "CN", "IT"})
            for (int h = 30; h <= 140; h += 5)
                for (const char mast : {'\0', 'b', 's', 'p'}) {
                    LampTold q;
                    q.high_dm = h, q.mast = mast;
                    keep(lamp_look({cc, h % 3, 9, false, false, static_cast<unsigned>(h) * 2654435761u}, q));
                }
    }
    // ---- the models ----
    {
        bool over = true, walk = true, clear = true, lights = true, sound = true, light = true, hard = true, same = true;
        for (const auto& l : all) {
            const auto o = lamp_shape(l), again = lamp_shape(l);
            const double h = l.high_dm * 0.1;
            sound &= !o.mesh.triangles.empty() && o.mesh.triangles.size() < 1100 && o.mesh.materials.size() == 1;
            same &= o.mesh.vertices.size() == again.mesh.vertices.size() && std::equal(o.mesh.vertices.begin(), o.mesh.vertices.end(), again.mesh.vertices.begin(), [](const auto& a, const auto& b) { return std::equal(a.position, a.position + 3, b.position) && std::equal(a.uv, a.uv + 2, b.uv); });
            double farthest = 0;
            for (const auto& v : o.mesh.vertices) {
                const double y = v.position[1], z = v.position[2];
                sound &= std::isfinite(y) && std::isfinite(z) && z > -0.6 && z < h + 5 && v.uv[0] >= 0 && v.uv[0] <= 1 && v.uv[1] >= 0 && v.uv[1] <= 1 && std::fabs(std::hypot(v.normal[0], std::hypot(v.normal[1], v.normal[2])) - 1) < 0.01;
                farthest = (std::max)(farthest, y);
                if (!l.twin && y < -0.31) walk = false; // (its foot and nothing else)
                if ((y > 0.44 || (l.twin && y < -0.44)) && z < 5.0) clear = false;
            }
            for (const auto& t : o.mesh.triangles) { // (each face looks where its corners' normals do)
                const auto &a = o.mesh.vertices[t.i0], &b = o.mesh.vertices[t.i1], &c = o.mesh.vertices[t.i2];
                double n[3];
                for (int k = 0; k < 3; ++k) {
                    const int i = (k + 1) % 3, j = (k + 2) % 3;
                    n[k] = static_cast<double>(b.position[i] - a.position[i]) * (c.position[j] - a.position[j]) - static_cast<double>(b.position[j] - a.position[j]) * (c.position[i] - a.position[i]);
                }
                const double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                double turn = 0;
                for (int k = 0; k < 3; ++k) turn += n[k] * (a.normal[k] + b.normal[k] + c.normal[k]);
                if (size > 1e-7 && turn < 0) light = false;
            }
            if (post_top(l.form)) over &= farthest < 0.45;
            else over &= farthest > l.arm_dm * 0.1 && l.arm_dm > 0;
            lights &= o.lights.size() >= (l.twin ? 2u : 1u) && o.lights.size() <= 2;
            for (std::size_t i = 0; i < o.lights.size(); ++i) {
                const auto& p = o.lights[i];
                lights &= std::fabs(p[0]) < 0.01 && p[2] > (post_top(l.form) ? 2.8 : 5.0) && p[2] <= h + 0.2;
                if (!post_top(l.form)) lights &= l.twin && i == 1 ? p[1] < -0.4 : p[1] > 0.4; // (over the road, never the houses' side)
            }
            for (const auto& v : o.hard.vertices) hard &= std::hypot(v.position[0], v.position[1]) < 0.3;
        }
        check("lamps: models whole", sound);
        check("lamps: the same model every time", same);
        check("lamps: every face the right way round", light);
        check("lamps: the arm over the road", over);
        check("lamps: nothing of it over the sidewalk", walk);
        check("lamps: 5 m free over the road", clear);
        check("lamps: their light under the fitting", lights);
        check("lamps: only the post stops a bus", hard);
        std::set<std::string> names;
        for (const auto& l : all) names.insert(l.stem());
        check("lamps: a name each", names.size() == all.size());
    }
    // ---- the .sco, read as the editor does ----
    {
        std::error_code ec;
        const auto dir = std::filesystem::temp_directory_path(ec) / "feditor_gen10_faroles";
        std::filesystem::remove_all(dir, ec);
        bool good = true;
        const LampLook some[] = {{F::concrete, 75, 15, false, LampLight::sodium}, {F::bent, 100, 25, true, LampLight::white}, {F::classic, 40, 0, false, LampLight::warm}};
        for (const auto& l : some) {
            good &= write_lamp_sco(dir, l) && write_lamp_sco(dir, l);
            const auto* s = omsi::sco::load_sco(dir / (l.stem() + ".sco"));
            if (!s) { good = false; continue; }
            const auto o = lamp_shape(l);
            good &= s->lights.size() == o.lights.size() && s->maplights.size() == o.lights.size() && s->crash_pole && s->fixed && s->abs_height && !s->no_collision && s->crash_pole_load_kn > 0.69f;
            for (std::size_t i = 0; i < s->lights.size() && i < o.lights.size(); ++i)
                good &= s->lights[i].variable == "NightlightA" && s->lights[i].enh2 && s->lights[i].omni == post_top(l.form) && std::fabs(s->lights[i].position.y - o.lights[i][1]) < 0.01 && std::fabs(s->lights[i].position.z - o.lights[i][2]) < 0.01 && s->maplights[i].radius >= 1.5f && s->maplights[i].radius <= 7.f;
            good &= s->materials.size() == 1 && s->materials[0].diffuse_texture == "f4_farol.dds" && s->materials[0].nightmap_texture == "f4_farol_noche.dds";
            good &= std::filesystem::exists(dir / "model" / s->collision_mesh, ec) && std::filesystem::exists(dir / "texture" / "f4_farol.dds", ec) && std::filesystem::exists(dir / "texture" / "f4_farol_noche.dds", ec);
            const auto hit = omsi::vehicle::load_collision_shape(dir / "model" / s->collision_mesh);
            good &= hit && !hit->parts.empty();
        }
        check("lamps: the .sco says it all", good);
        std::filesystem::create_directories(dir, ec);
        { std::ofstream(dir / "no") << "a file"; }
        check("lamps: a folder that cannot be written", !write_lamp_sco(dir / "no", some[0]));
        std::filesystem::remove_all(dir, ec);
    }
    // ---- where they stand ----
    struct Town {
        OsmData d;
        void node(std::int64_t id, double x, double y) {
            auto& n = d.nodes[id];
            n.lat = 47.5 + y / 111195.0, n.lon = 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295));
        }
        void way(std::int64_t id, std::vector<std::int64_t> n, const char* highway, const char* name, Tags more = {}) {
            OWay w;
            w.id = id, w.nodes = std::move(n), w.tags = std::move(more);
            w.tags.push_back({"highway", highway}), w.tags.push_back({"name", name});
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
    const auto foot = [](const Edge& e, const LampSpot& l) {
        const OnStreet at = on_street(e, l.s);
        return at.p + right_of(at.d) * (l.side * (e.cls.road_half() + l.out));
    };
    const auto count = [](const std::vector<std::vector<LampSpot>>& v, bool twin) {
        std::size_t n = 0;
        for (const auto& e : v) n += static_cast<std::size_t>(std::count_if(e.begin(), e.end(), [&](const LampSpot& l) { return l.twin == twin; }));
        return n;
    };
    { // a quiet street, drawn half one way and half the other: one row along the same side
        Town t;
        t.node(1, 0, 0), t.node(2, 150, 0), t.node(3, 300, 0), t.node(4, 150, 90);
        t.way(10, {1, 2}, "residential", "Falucho"), t.way(11, {3, 2}, "residential", "Falucho"), t.way(12, {2, 4}, "residential", "Charcas");
        const auto n = t.net();
        const auto v = plan_lamps(n, "AR", {}, {}, true), w = plan_lamps(n, "AR", {}, {}, true);
        std::set<int> sides;
        bool off = true, same = v.size() == w.size();
        std::size_t of = 0;
        for (std::size_t i = 0; i < v.size(); ++i) {
            same &= v[i].size() == w[i].size();
            for (const auto& l : v[i]) {
                if (n.edges[i].name == "Falucho") sides.insert(foot(n.edges[i], l).y > on_street(n.edges[i], l.s).p.y ? 1 : -1), ++of;
                off &= l.out >= 0.45 && l.out <= 0.6 + 1e-9 && l.s >= 4 && l.s <= n.edges[i].length - 4 + 1e-9;
            }
        }
        const bool narrow = lamp_row(lamp_street(n.edges[0], "AR"), lamp_look(lamp_street(n.edges[0], "AR"))).one_side;
        check("lamps: one row stays on its side past a crossing", of >= 6 && (sides.size() == 1 || !narrow));
        check("lamps: beside the asphalt", off && same);
        // a stop and a place where people cross: the row makes room
        const V2d stop = foot(n.edges[0], v[0].empty() ? LampSpot{} : v[0][0]), cross_ = on_street(n.edges[1], v[1].empty() ? 9.0 : v[1][0].s).p;
        const auto k = plan_lamps(n, "AR", {}, {{stop, 6, false}, {cross_, 3, true}}, true);
        bool free = true;
        for (std::size_t i = 0; i < k.size(); ++i)
            for (const auto& l : k[i]) {
                free &= len(foot(n.edges[i], l) - stop) >= 6;
                if (i == 1) free &= std::fabs(dot(on_street(n.edges[i], l.s).p - cross_, on_street(n.edges[i], l.s).d)) >= 3;
            }
        check("lamps: clear of stops and of where people cross", free && count(k, false) + 1 >= count(v, false));
        // traffic lights at the far mouth: nothing of the row before them
        const Edge& lit = n.edges[0];
        const auto far_ = plan_lamps(n, "AR", {}, {{on_street(lit, lit.length).p, kSignalKeep, true}}, true);
        check("lamps: not before traffic lights", !far_[0].empty() && std::all_of(far_[0].begin(), far_[0].end(), [&](const LampSpot& l) { return l.s <= lit.length - kSignalKeep + 0.01; }));
        const auto usual = plan_lamps(n, "AR", {}, {}, false);
        check("lamps: the user's own go as they always did", !usual.empty() && usual[0].size() == lamp_spots(n.edges[0]).size() && usual[0][0].s == 9 && usual[0][1].side == -usual[0][0].side);
    }
    // an avenue of two halves, so far between their middle lines
    const auto avenue = [](double apart, bool left, const char* lanes = "2") {
        Town t;
        t.node(1, 0, 0), t.node(2, 260, 0), t.node(3, 260, apart), t.node(4, 0, apart);
        const Tags more{{"oneway", "yes"}, {"lanes", lanes}};
        if (!left) t.way(20, {1, 2}, "primary", "Avenida 844", more), t.way(21, {3, 4}, "primary", "Avenida 844", more);
        else t.way(20, {2, 1}, "primary", "Avenida 844", more), t.way(21, {4, 3}, "primary", "Avenida 844", more);
        return t.net(left);
    };
    for (const bool left : {false, true}) {
        const auto n = avenue(11, left);
        const auto v = plan_lamps(n, left ? "GB" : "AR", {}, {}, true);
        bool middle = true, apart = true, over = true;
        std::vector<V2d> at;
        for (std::size_t i = 0; i < v.size(); ++i)
            for (const auto& l : v[i])
                if (l.twin) {
                    const V2d p = foot(n.edges[i], l);
                    double near_[2] = {1e9, 1e9};
                    for (int k = 0; k < 2; ++k)
                        for (double s = 0; s <= n.edges[static_cast<std::size_t>(k)].length; s += 0.5) near_[k] = (std::min)(near_[k], len(on_street(n.edges[static_cast<std::size_t>(k)], s).p - p) - n.edges[static_cast<std::size_t>(k)].cls.road_half());
                    middle &= std::fabs(near_[0] - near_[1]) < 0.35 && near_[0] > 0.5;
                    over &= look_of_spot(n.edges[i], left ? "GB" : "AR", l, {}).twin && look_of_spot(n.edges[i], left ? "GB" : "AR", l, {}).arm_dm * 0.1 > near_[0] + 0.15;
                    for (const V2d q : at) apart &= len(p - q) > 20;
                    at.push_back(p);
                }
        check(left ? "lamps: one row between the halves of a British avenue" : "lamps: one row between the halves of an avenue", n.edges.size() == 2 && at.size() >= 6 && at.size() <= 8 && middle && apart && count(v, false) == 0);
        check("lamps: its arms over both halves", over);
        const auto germany = plan_lamps(n, "DE", {}, {}, true);
        bool outside = count(germany, false) >= 12;
        for (const auto& e : germany)
            for (const auto& l : e) outside &= l.side == (left ? -1 : 1);
        check("lamps: at the kerbs where that is the custom", count(germany, true) == 0 && outside);
        const auto broad = plan_lamps(avenue(18, left, "4"), "AR", {}, {}, true);
        check("lamps: a broad half has its sidewalk's too", count(broad, false) >= 12 && count(broad, true) >= 6);
        check("lamps: no lone one in a wide park between the halves", count(plan_lamps(avenue(26, left), "AR", {}, {}, true), true) == 0);
        std::vector<LampKeep> rail;
        for (double x = -10; x < 280; x += 2) {
            Frame fr;
            fr.set_origin(47.5, 19.1);
            rail.push_back({fr.to_plane(47.5 + 5.5 / 111195.0, 19.1 + x / (111195.0 * std::cos(47.5 * 0.017453292519943295))), 2.2, false});
        }
        const auto tram = plan_lamps(n, "AR", {}, rail, true);
        check("lamps: none on a tramway's tracks, but at the kerbs", count(tram, true) == 0 && count(tram, false) >= 12);
    }
    { // the mapped ones where they are, with what is said of them
        const auto n = avenue(11, false);
        std::vector<std::vector<LampSpot>> told(n.edges.size());
        for (double s = 10; s < n.edges[0].length; s += 40) told[0].push_back({s, 1, 0.9, true, false, static_cast<int>(told[0].size())});
        const auto v = plan_lamps(n, "AR", told, {}, true);
        check("lamps: mapped ones stay", v[0].size() == told[0].size() && v[0][1].s == 50 && v[0][1].told == 1);
        LampTold low;
        low.high_dm = 45, low.light = LampLight::warm;
        const auto l = look_of_spot(n.edges[0], "AR", v[0][1], {{}, low});
        check("lamps: as they are mapped", l.high_dm == 45 && l.light == LampLight::warm && post_top(l.form));
        const auto by = lamps_by_street(n, {foot(n.edges[0], {60, 1, 0.7})});
        check("lamps: which one each is", by[0].size() == 1 && by[0][0].told == 0);
    }
}
