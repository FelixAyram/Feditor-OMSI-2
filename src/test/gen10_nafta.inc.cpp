// Filling stations (fuel_station.hpp): how large a one fits, what stands on it and where one drives in, off small made-up plots; its
// models, its words and its picture. Included by route_map_gen_test.cpp's self_test (its `check` counts what fails).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "routegen/fuel_station.hpp"

static void checks_nafta(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    // a plot wide x deep metres before a street along y = 0, x from -wide / 2
    const auto plot = [](double wide, double deep, const std::function<bool(V2d)>& full) {
        fuel::Grid g;
        g.x0 = -44.25, g.y0 = 0.75, g.nx = 60, g.ny = 24;
        for (int j = 0; j < g.ny; ++j)
            for (int i = 0; i < g.nx; ++i) {
                const V2d p{g.x0 + i * g.step, g.y0 + j * g.step};
                g.open.push_back(std::fabs(p.x) < wide / 2 && p.y < deep && !(full && full(p)));
            }
        g.seal();
        return g;
    };
    const auto best = [](const fuel::Grid& g, V2d want, int most, bool shop) {
        fuel::Ask a;
        a.want = want, a.most = most, a.shop = shop;
        const auto v = fuel::search(g, a);
        return v.empty() ? fuel::Found{{0, false, fuel::Shop::none, 0, 0}, 0, 0, 0} : v.front();
    };
    // ---- where there is room ----
    {
        const auto wide = best(plot(60, 30, {}), {0, 10}, 4, true), tight = best(plot(24, 30, {}), {0, 10}, 4, true), thin = best(plot(60, 11, {}), {0, 5}, 4, false);
        check("nafta: on a large plot all its islands and a shop", wide.form.islands == 4 && wide.form.deep && wide.form.shop != fuel::Shop::none);
        check("nafta: fewer where it is narrower", tight.form.islands >= 1 && tight.form.islands < 4 && tight.form.wide <= 24);
        check("nafta: in a row along the street where it is shallow", thin.form.islands >= 2 && !thin.form.deep && thin.form.back <= 11);
        check("nafta: none where there is no room, its sign all the same", best(plot(8, 30, {}), {0, 10}, 4, true).form.islands == 0 && fuel::sign_room(plot(4, 4, {}), {0, 3}, 25).has_value());
        check("nafta: nor a sign where it is all built", !fuel::sign_room(plot(4, 4, [](V2d) { return true; }), {0, 3}, 25));
        check("nafta: no shop beside somebody's building", best(plot(60, 30, {}), {0, 10}, 4, false).form.shop == fuel::Shop::none);
        const auto g = plot(70, 30, [](V2d p) { return std::fabs(p.x) < 6; }); // a building in the middle
        bool clear = true;
        for (const auto& f : fuel::search(g, {{0, 10}, 6, true, 40})) clear = clear && (f.x - f.form.wide / 2 > 5 || f.x + f.form.wide / 2 < -5);
        check("nafta: never over a building", clear && !fuel::search(g, {{0, 10}, 6, true, 40}).empty());
    }
    // ---- what stands there ----
    {
        bool inside = true, apart = true;
        for (const auto& f : fuel::forms()) {
            fuel::Found o;
            o.form = f, o.x = 3, o.y = 1;
            const auto l = fuel::arrange(o);
            const double xa = o.x - f.wide / 2, xb = o.x + f.wide / 2;
            inside = inside && l.c.x - l.l / 2 > xa && l.c.x + l.l / 2 < xb && l.c.y - l.w / 2 > o.y && l.c.y + l.w / 2 < o.y + f.back && static_cast<int>(l.islands.size()) == f.islands;
            for (const auto& i : l.islands)
                for (const double e : {-1.0, 1.0}) inside = inside && fuel::in_box(i.c + i.d * (e * i.half()), l.c, l.d, l.l, l.w);
            if (l.shop) {
                inside = inside && l.shop_c.x - l.shop_l / 2 > xa && l.shop_c.x + l.shop_l / 2 < xb && l.shop_c.y + l.shop_w / 2 < o.y + f.back;
                apart = apart && (l.shop_c.y - l.shop_w / 2 > l.c.y + l.w / 2 + 2 || l.shop_c.x - l.shop_l / 2 > l.c.x + l.l / 2 + 0.4);
            }
        }
        check("nafta: all of it on its own ground", inside);
        check("nafta: its shop clear of its roof", apart);
        const auto a = fuel::under_roof({0, 0}, {1, 0}, 20, 10, 5), b = fuel::under_roof({0, 0}, {0, 1}, 5, 18, 5), c = fuel::under_roof({0, 0}, {1, 0}, 40, 20, 5);
        check("nafta: under a mapped roof, two pumps an island across it", a.islands.size() == 3 && a.islands[0].pumps == 2 && std::fabs(a.islands[0].d.x) < 1e-9);
        check("nafta: in line under a narrow one, whichever its longer side is", b.l == 18 && b.w == 5 && b.islands.size() == 2 && b.islands[0].pumps == 1 && std::fabs(cross(b.islands[0].d, b.d)) < 1e-9);
        check("nafta: in two rows under a deep one, never over eight", c.islands.size() == 8);
    }
    {
        // half way between two of a deck's points, 8 m apart, 3 m from its middle: under it, though 5 m from both
        check("nafta: nothing under a deck between its points", fuel::off_band({3, 4}, {0, 1}, 3.5) < 0 && fuel::off_band({3, -4}, {0, 1}, 3.5) < 0 && std::fabs(fuel::off_band({6, 2}, {0, 1}, 3.5) - 2.5) < 1e-9 && fuel::off_band({0, 9}, {0, 1}, 3.5) > 5);
        check("nafta: no second roof beside a plain one", fuel::any_by({{100, 100}, {10, 0}}, {0, 5}, 12) && !fuel::any_by({{10, 0}}, {0, 5}, 11) && !fuel::any_by({}, {0, 0}, 30));
    }
    // ---- its floor ----
    double rough = 0;
    const auto slope = fuel::fit_floor({{{0, 0}, 10}, {{10, 0}, 10.5}, {{0, 10}, 9.8}, {{10, 10}, 10.3}}, rough);
    check("nafta: the floor goes with a slope", std::fabs(slope.at({5, 5}) - 10.15) < 1e-6 && std::fabs(slope.gx - 0.05) < 1e-6 && rough < 1e-6);
    (void)fuel::fit_floor({{{0, 0}, 0}, {{10, 0}, 0}, {{5, 5}, 2}, {{0, 10}, 0}, {{10, 10}, 0}}, rough);
    check("nafta: a hump tells", rough > 1.5);

    const auto whole = [](const fuel::Found& f, unsigned seed) {
        fuel::Station s;
        s.l = fuel::arrange(f);
        s.floor.z = 5.2;
        const double xa = f.x - f.form.wide / 2;
        const int n = static_cast<int>(std::ceil(f.form.wide / 2));
        for (int i = 0; i <= n; ++i) {
            fuel::Strip q;
            q.x = xa + f.form.wide * i / n, q.ok = q.street = true, q.front = 0, q.back = f.y + f.form.back, q.front_z = 5.3;
            s.pad.push_back(q);
        }
        fuel::settle(s.pad, s.floor, [](V2d) { return 5.0; });
        if (const auto at = fuel::place_sign(s.pad, s.l, true)) s.l.sign = true, s.l.sign_c = *at;
        for (const double x : fuel::gate_places(s.pad, s.l)) {
            fuel::Gate g;
            for (const int i : {0, 1}) {
                const double u = x + (i ? fuel::kGateHalf : -fuel::kGateHalf);
                g.in[i] = {u, 0.05}, g.kerb[i] = {u, -3}, g.lip[i] = {u, -3.35}, g.zi[i] = g.zk[i] = 5.3, g.zl[i] = 5.15;
            }
            s.gates.push_back(g);
        }
        s.seed = seed, s.mid = s.l.c, s.z0 = s.floor.at(s.mid);
        return s;
    };
    {
        bool sign = true, gates = true, met = true, light = true, sheet = true, turned = true, stands = true;
        unsigned seed = 1;
        for (const auto& f : fuel::forms()) {
            fuel::Found o;
            o.form = f;
            const auto s = whole(o, seed++);
            sign = sign && s.l.sign && !fuel::taken(s.l, s.l.sign_c, 0.4) && std::fabs(s.l.sign_c.x) < f.wide / 2;
            gates = gates && !s.gates.empty() && (f.wide < 15 || s.gates.size() == 2);
            for (const auto& g : s.gates) gates = gates && g.in[0].x >= -f.wide / 2 - 1e-6 && g.in[1].x <= f.wide / 2 + 1e-6 && (g.in[0].x > s.l.sign_c.x + 0.3 || g.in[1].x < s.l.sign_c.x - 0.3);
            met = met && std::fabs(s.pad[0].z[0] - 5.3) < 1e-9 && std::fabs(s.pad[0].z[3] - 5.2) < 1e-9;
            fuel::Model m;
            fuel::draw(m, s);
            light = light && m.m[0].triangles.size() < 2500 && m.m[1].triangles.size() < m.m[0].triangles.size() * 2 / 3 && !m.m[1].triangles.empty();
            for (const auto& k : m.m) {
                for (const auto& v : k.vertices) stands = stands && v.position[2] > -1.5f && v.position[2] < 9.f;
                for (const auto& t : k.triangles) {
                    const auto &a = k.vertices[t.i0], &b = k.vertices[t.i1], &c = k.vertices[t.i2];
                    const double u[3] = {b.position[0] - a.position[0], b.position[1] - a.position[1], b.position[2] - a.position[2]}, w[3] = {c.position[0] - a.position[0], c.position[1] - a.position[1], c.position[2] - a.position[2]};
                    const double n[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
                    turned = turned && n[0] * a.normal[0] + n[1] * a.normal[1] + n[2] * a.normal[2] > 0;
                    if (t.material == 0)
                        for (const auto* v : {&a, &b, &c}) sheet = sheet && v->uv[0] >= 0 && v->uv[0] <= 1 && v->uv[1] >= 0 && v->uv[1] <= 1;
                }
            }
        }
        check("nafta: its sign by the street, clear of its roof", sign);
        check("nafta: its ways in on its own front, not into the sign", gates);
        check("nafta: its floor meets the sidewalk", met);
        check("nafta: under 2500 triangles, fewer from afar", light);
        check("nafta: it is all on its picture", sheet);
        check("nafta: every face looks out", turned);
        check("nafta: nothing in the air nor buried", stands);
    }
    {
        std::vector<fuel::Strip> v(3);
        for (int i = 0; i < 3; ++i) v[static_cast<std::size_t>(i)].x = i * 2, v[static_cast<std::size_t>(i)].ok = true, v[static_cast<std::size_t>(i)].street = i < 2, v[static_cast<std::size_t>(i)].back = 10;
        check("nafta: one drives in only from a sidewalk", fuel::street_front(v, 1).has_value() && !fuel::street_front(v, 3) && !fuel::street_front(v, 9));
    }
    // ---- as the country has it ----
    {
        bool full = true;
        for (const char* cc : {"AR", "UY", "CL", "ES", "MX", "BR", "IT", "FR", "DE", "NL", "GB", "US", "PL", "CZ", "HU", "RU", "GR", "TR", "SE", "CN", "JP", "KR", "AU", "", "XX"}) {
            const auto w = fuel::words_of(cc);
            const auto p = fuel::prices_of(cc, 7), q = fuel::prices_of(cc, 7);
            full = full && !w.fuel.empty() && !w.shop.empty() && p.size() >= 2 && p.size() <= 4 && p[0].much == q[0].much;
            for (const auto& r : p) full = full && !r.what.empty() && std::any_of(r.much.begin(), r.much.end(), [](char c) { return c >= '1' && c <= '9'; });
        }
        check("nafta: a word and prices for every country, the same each time", full);
        check("nafta: NAFTA in Argentina, TANKSTELLE in Germany, FUEL elsewhere", fuel::words_of("AR").fuel == "NAFTA" && fuel::words_of("DE").fuel == "TANKSTELLE" && fuel::words_of("GB").fuel == "FUEL" && fuel::words_of("").fuel == "FUEL");
        check("nafta: a comma where they write one", fuel::prices_of("DE", 3)[0].much.find(',') == 1 && fuel::prices_of("US", 3)[0].much.find('.') == 1);
    }
    // ---- the files ----
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "feditor_nafta";
    fs::remove_all(dir, ec);
    fuel::Found o;
    o.form = fuel::forms().front();
    fuel::Model m;
    fuel::draw(m, whole(o, 5));
    const bool wrote = fuel::write_pictures(dir / "texture", "AR") && fuel::write(dir, "nafta_n1", std::move(m));
    std::stringstream text;
    {
        std::ifstream in(dir / "nafta_n1.sco"); // (as text: its lines end as Windows has them)
        text << in.rdbuf();
    }
    const std::string a = text.str();
    check("nafta: written, lit at night, nothing to run into, one model from afar",
          wrote && a.find("[matl_nightmap]\nf4_nafta_n.dds") != std::string::npos && a.find("[nocollision]") != std::string::npos && a.find("[absheight]") != std::string::npos && a.find("nafta_n1_1.o3d") != std::string::npos && fs::exists(dir / "model" / "nafta_n1_1.o3d", ec));
    check("nafta: one picture, by day and by night", fs::file_size(dir / "texture" / "f4_nafta.dds", ec) > 500000 && fs::file_size(dir / "texture" / "f4_nafta_n.dds", ec) > 100000);
    fs::remove_all(dir, ec);
}
