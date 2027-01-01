// Tests of the drawn high fronts (routegen/tall_fronts.hpp). Called from route_map_gen_test.cpp's self_test.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "routegen/fronts.hpp"
#include "routegen/tall_fronts.hpp"

static void checks_torres(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    namespace fs = std::filesystem;
    const auto ask = [](const char* use, const char* look, int floors, unsigned seed, int photographed, double area = 700) {
        TallAsk a;
        a.use = use, a.look = look, a.floors = floors, a.area = area, a.seed = seed, a.photographed = photographed;
        return a;
    };
    const auto share = [&](TallAsk a, Tall k) { // of 400 of them, how many have this front
        int n = 0;
        for (unsigned s = 0; s < 400; ++s) a.seed = s * 7919u + 3, n += tall_front(a).kind == k;
        return n / 400.0;
    };
    { // which front
        const TallFront a = tall_front(ask("office", "germany", 25, 77, 10)), b = tall_front(ask("office", "germany", 25, 77, 10));
        check("tall: the same question, the same front", a.kind == b.kind && a.tint == b.tint && a.base == b.base && a.kind != Tall::none);
        check("tall: flats as high as the photographs keep them",
              share(ask("apartments", "poland", 17, 0, 11), Tall::none) == 1.0 && share(ask("apartments", "italy", 11, 0, 7), Tall::none) == 1.0);
        check("tall: flats far higher are drawn",
              share(ask("apartments", "poland", 18, 0, 11), Tall::none) == 0.0 && share(ask("", "italy", 12, 0, 7), Tall::none) == 0.0);
        check("tall: without photographs from five storeys",
              share(ask("apartments", "poland", 5, 0, 0), Tall::none) == 0.0 && share(ask("apartments", "poland", 4, 0, 0), Tall::none) == 1.0);
        check("tall: panels in the east, coolers in China, brick in the States",
              share(ask("apartments", "poland", 20, 0, 11), Tall::panel) > 0.6 && share(ask("apartments", "china", 20, 0, 6), Tall::asia) > 0.6 &&
                  share(ask("apartments", "usa", 20, 0, 6), Tall::brick) > 0.4 && share(ask("apartments", "london", 20, 0, 4), Tall::asia) == 0);
        check("tall: high offices are of glass, low ones seldom",
              share(ask("office", "germany", 30, 0, 10), Tall::glass) > 0.5 && share(ask("office", "germany", 7, 0, 10), Tall::glass) < 0.3);
        check("tall: a small old office keeps its photograph",
              share(ask("office", "london", 4, 0, 4, 200), Tall::none) == 1.0 && share(ask("office", "london", 4, 0, 4, 900), Tall::none) == 0.0);
        check("tall: a shopping centre",
              share(ask("mall", "spain", 3, 0, 6, 5000), Tall::base) == 1.0 && share(ask("retail", "spain", 1, 0, 6, 5000), Tall::none) == 1.0);
        check("tall: no tower of shop windows", share(ask("mall", "spain", 14, 0, 6, 5000), Tall::base) == 0.0 && share(ask("mall", "spain", 14, 0, 6, 5000), Tall::none) == 0.0);
        check("tall: no church, no factory, no house", share(ask("church", "spain", 9, 0, 0), Tall::none) == 1.0 &&
                                                           share(ask("industrial", "spain", 6, 0, 0), Tall::none) == 1.0 &&
                                                           share(ask("house", "spain", 9, 0, 0), Tall::none) == 1.0);
        TallAsk m = ask("yes", "france", 6, 9, 8);
        m.material = "glass";
        TallAsk n = ask("office", "france", 12, 9, 8);
        n.material = "brick";
        check("tall: glass and brick where the map says so", tall_front(m).kind == Tall::glass && tall_front(n).kind == Tall::brick);
        TallAsk p = ask("", "ba", 2, 9, 8);
        p.part = true;
        check("tall: a part of a building always has one", tall_front(p).kind != Tall::none && tall_front(p).base == 0);
        bool based = true;
        for (unsigned s = 0; s < 400; ++s) {
            const TallFront f = tall_front(ask("apartments", "china", 9, s * 31u, 0));
            based = based && f.base >= 0 && f.base <= 3 && (f.kind != Tall::glass || f.base == 0);
        }
        check("tall: three storeys of shops at most", based);
    }
    { // colours
        const auto worst = [](unsigned t) {
            const double r = t >> 16 & 255, g = t >> 8 & 255, b = t & 255, top = (std::max)({r, g, b}), low = (std::min)({r, g, b});
            return std::pair{(top - low) / top, top};
        };
        bool calm = true;
        for (const Rgb c : {Rgb{255, 255, 0}, Rgb{0, 0, 255}, Rgb{255, 0, 0}, Rgb{0, 0, 0}, Rgb{255, 255, 255}, Rgb{0, 255, 60}}) {
            const auto [s, v] = worst(tame_tint(c));
            calm = calm && s <= 0.5 && v >= 68 && v <= 238;
        }
        check("tall: no garish wall, none black", calm);
        check("tall: yellow stays yellow", (tame_tint({255, 255, 0}) >> 16 & 255) > (tame_tint({255, 255, 0}) & 255) + 60);
        std::set<unsigned> many;
        for (int i = 0; i < 400; ++i) many.insert(tame_tint({static_cast<float>(200 + i % 20), static_cast<float>(180 + i / 20), 150}));
        check("tall: near colours are one", many.size() <= 12);
        bool all = true;
        for (const char* l : {"ba", "china", "japan", "korea", "seasia", "south_asia", "gulf", "africa", "poland", "germany", "paris", "netherlands", "london",
                              "usa", "brazil", "spain", "nowhere"})
            for (int k = 0; k < kTalls; ++k) {
                const auto t = tall_tints(static_cast<Tall>(k), l);
                all = all && t.size() >= 3 && t.size() <= 4;
                for (const unsigned c : t) all = all && worst(c).first < 0.6;
            }
        check("tall: three or four colours to a place", all);
        TallAsk a = ask("apartments", "spain", 20, 5, 6);
        a.colour = {60, 200, 80};
        const unsigned t = tall_front(a).tint;
        check("tall: a mapped colour is the wall's", (t >> 8 & 255) > (t >> 16 & 255) && (t >> 8 & 255) > (t & 255));
    }
    { // few pictures
        std::vector<TallUse> v;
        for (int i = 0; i < 300; ++i) {
            TallUse u;
            u.seed = static_cast<unsigned>(i) * 2654435761u, u.c = {(i % 20) * 90.0, (i / 20) * 260.0}, u.area = 200 + 37 * (i % 23), u.floors = 8 + i % 30,
            u.cell = i / 10;
            u.f = {static_cast<Tall>(i % kTalls), i % 3,
                   tame_tint({static_cast<float>(90 + (i * 37) % 160), static_cast<float>(90 + (i * 53) % 160), static_cast<float>(90 + (i * 71) % 160)})};
            v.push_back(u);
        }
        auto w = v;
        std::reverse(w.begin(), w.end());
        settle_tall(v), settle_tall(w);
        std::reverse(w.begin(), w.end());
        std::set<std::pair<Tall, unsigned>> map_;
        std::map<int, std::set<std::pair<Tall, unsigned>>> cell;
        bool same = true, whole = true;
        for (std::size_t i = 0; i < v.size(); ++i) {
            const TallFront &f = v[i].f, &g = w[i].f;
            same = same && f.kind == g.kind && f.tint == g.tint && f.base == g.base, whole = whole && f.kind != Tall::none;
            map_.insert({f.kind, f.tint}), cell[v[i].cell].insert({f.kind, f.tint});
            if (f.base > 0) map_.insert({Tall::base, f.tint}), cell[v[i].cell].insert({Tall::base, f.tint});
        }
        bool few = true;
        for (const auto& [k, s] : cell) few = few && static_cast<int>(s.size()) <= kTallCell;
        check("tall: 20 pictures a map, 6 a cell", static_cast<int>(map_.size()) <= kTallMap && few && whole);
        check("tall: in whatever order they come", same);
        std::vector<TallUse> e(3);
        for (int i = 0; i < 3; ++i)
            e[static_cast<std::size_t>(i)] = {
                static_cast<unsigned>(40 + i), {i * 60.0, 0}, 420.0 + 6 * i, 18, 0, {i == 1 ? Tall::balcony : Tall::asia, i, 0xC0C0C0u + static_cast<unsigned>(i)}};
        settle_tall(e);
        check("tall: the towers of an estate are alike", e[0].f.kind == e[1].f.kind && e[1].f.tint == e[2].f.tint && e[0].f.base == e[2].f.base);
    }
    const auto house = [](std::vector<V2d> p, int floors, bool street) {
        House h;
        h.poly = std::move(p), h.floors = floors, h.height = floors * 3.0 + 0.4, h.base = 2, h.deep = street ? 1.5 : 0, h.street = street, h.roofed = false,
        h.seed = 4711;
        h.tall = static_cast<signed char>(Tall::ribbon), h.tall_tint = 0xD0D0D0;
        return h;
    };
    const std::vector<V2d> eight{{0, 0}, {34, 0}, {34, 10}, {24, 10}, {24, 20}, {10, 20}, {10, 10}, {0, 10}};
    const auto mesh_of = [](const House& h) {
        omsi::o3d::WritableMesh m;
        house_materials(m);
        add_house(m, h);
        return m;
    };
    { // the walls
        const auto m = mesh_of(house(eight, 30, false));
        check("tall: 30 storeys and 8 walls are 16 triangles", m.triangles.size() == 16);
        double lo = 1e9, hi = -1e9, v0 = 1e9, v1 = -1e9, u0 = 1e9, u1 = -1e9;
        for (std::size_t i = 0; i < 4; ++i) { // (the first wall: 34 m, 10 modules)
            const auto& x = m.vertices[i];
            lo = (std::min)(lo, double(x.position[2])), hi = (std::max)(hi, double(x.position[2]));
            u0 = (std::min)(u0, double(x.uv[0])), u1 = (std::max)(u1, double(x.uv[0])), v0 = (std::min)(v0, double(x.uv[1])), v1 = (std::max)(v1, double(x.uv[1]));
        }
        check("tall: from the base to the eaves", std::fabs(lo - 2) < 1e-3 && std::fabs(hi - 92.4) < 1e-3);
        check("tall: a picture to 4 modules and 4 storeys", std::fabs(u1 - u0 - 2.5) < 1e-4 && std::fabs(v1 - v0 - 7.5) < 1e-4 && v0 > -1e-4);
        const auto g = mesh_of(house(eight, 30, true));
        check("tall: with ground floor and plinth 48", g.triangles.size() == 48);
        House n = house(eight, 30, false);
        n.tall = -1, n.kind = Built::drawn;
        check("tall: before, 480", mesh_of(n).triangles.size() == 480);
    }
    { // seen only over a neighbour, not at all, or a party wall
        House h = house(eight, 10, true);
        h.hidden.assign(8, 0.f), h.hidden[0] = 12.5f, h.hidden[1] = 1e9f, h.plain_mask = 1 << 2;
        const auto m = mesh_of(h);
        double lo = 1e9;
        bool second = false, blind = false;
        for (const auto& t : m.triangles)
            for (const auto i : {t.i0, t.i1, t.i2}) {
                const auto& x = m.vertices[i];
                if (x.normal[1] < -0.9f && std::fabs(x.position[1]) < 0.01f) lo = (std::min)(lo, double(x.position[2]) - 2);
                second = second || (x.normal[0] > 0.9f && x.position[0] > 33.9f);
                blind = blind || (std::fabs(x.position[1] - 10) < 0.01f && x.normal[1] > 0.9f && x.position[0] > 24 &&
                                  m.materials[t.material].texture == blind_texture(Tall::ribbon, 0xD0D0D0));
            }
        check("tall: nothing far below a neighbour's eaves", lo > 8.5 && lo <= 12.5);
        check("tall: no wall that nobody sees", !second);
        check("tall: a party wall has no windows", blind);
    }
    { // a round tower: the modules go on round it
        std::vector<V2d> p;
        for (int i = 0; i < 40; ++i) p.push_back({10 * std::cos(i * 0.15707963), 10 * std::sin(i * 0.15707963)});
        const auto m = mesh_of(house(p, 20, false));
        double total = 0;
        bool even = true;
        for (std::size_t i = 0; i + 3 < m.vertices.size(); i += 4) {
            const double du = m.vertices[i + 1].uv[0] - m.vertices[i].uv[0];
            total += du, even = even && std::fabs(du - 18 * 0.25 / 40) < 1e-3;
        }
        check("tall: a round tower has 18 modules, not 40", m.triangles.size() == 80 && std::fabs(total - 4.5) < 1e-3 && even);
    }
    { // shops at the foot of a tower
        House h = house(eight, 20, true);
        h.tall_base = 2;
        const auto m = mesh_of(h);
        std::set<std::string> t;
        for (const auto& q : m.triangles) t.insert(m.materials[q.material].texture);
        check("tall: a base, a body and a ground floor",
              t.count(tall_texture(Tall::base, 0xD0D0D0)) && t.count(tall_texture(Tall::ribbon, 0xD0D0D0)) && t.count(kGroundTexture) && m.triangles.size() == 64);
    }
    { // no wall asks for a picture that is not made for it
        bool known = true;
        for (int k = 0; k < kTalls; ++k)
            for (const int base : {0, 2})
                for (const double deep : {1.0, 6.0}) {
                    House h = house(eight, 12, true);
                    h.tall = static_cast<signed char>(k), h.tall_base = static_cast<signed char>(base), h.deep = deep, h.plain_mask = 1 << 3,
                    h.sides = {Wall::front, Wall::back, Wall::back, Wall::party, Wall::back, Wall::back, Wall::back, Wall::back};
                    const Tall kind = static_cast<Tall>(k);
                    const std::set<std::string> made{tall_texture(kind, h.tall_tint), blind_texture(kind, h.tall_tint), blind_texture(Tall::glass, 0),
                                                     kGroundTexture};
                    const auto m = mesh_of(h);
                    for (const auto& t : m.triangles) {
                        const std::string& name = m.materials[t.material].texture;
                        known = known && (made.count(name) || (base > 0 && name == tall_texture(Tall::base, h.tall_tint)));
                    }
                }
        check("tall: every picture a wall has is one that is made", known);
    }
    { // the pictures
        bool lit = true, names = true;
        for (int k = 0; k < kTalls; ++k) {
            const auto [n, on] = tall_windows(static_cast<Tall>(k));
            lit = lit && n >= 16 && on >= 0.25 * n && on <= 0.35 * n;
            const std::string t = tall_texture(static_cast<Tall>(k), 0xABCDEF);
            names = names && front_night(t) == tall_night(t) && !tall_night(t).empty() && tall_night(t) == tall_night(tall_texture(static_cast<Tall>(k), 0x123456));
        }
        check("tall: about a third of the windows lit at night", lit);
        check("tall: a night to each front, none to a bare wall",
              names && front_night(blind_texture(Tall::panel, 0xABCDEF)).empty() && !front_night(kGroundTexture).empty() && front_night("f4_frente1.dds").empty());
        const fs::path dir = fs::temp_directory_path() / "feditor_test_torres";
        std::error_code ec;
        fs::remove_all(dir, ec);
        const bool made = write_tall_textures(dir / "a", {{Tall::stone, 0xD2C6AE}, {Tall::stone, 0xBEBAB2}});
        int files = 0;
        for (const auto& f : fs::directory_iterator(dir / "a", ec)) files += f.path().extension() == ".dds";
        check("tall: two colours, their bare walls, one night and the ground floors",
              made && files == 8 && fs::exists(dir / "a" / tall_night(tall_texture(Tall::stone, 0)), ec));
        const bool again = write_tall_textures(dir / "b", {{Tall::stone, 0xD2C6AE}}, dir / "a");
        check("tall: linked from a folder that has them",
              again && fs::exists(dir / "b" / tall_texture(Tall::stone, 0xD2C6AE), ec) && fs::exists(dir / "b" / kGroundTexture, ec));
        check("tall: none asked for, none made", write_tall_textures(dir / "c", {}) && !fs::exists(dir / "c", ec));
        fs::remove_all(dir, ec);
    }
}
