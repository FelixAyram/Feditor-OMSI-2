// Trees and woods from the measured heights of the leaves (canopy.inc.cpp, photo_read.hpp, forest_shape.cpp). No network.
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "routegen/decor_shapes.hpp"
#include "routegen/footprints.hpp"
#include "routegen/forest_shape.hpp"
#include "routegen/photo_read.hpp"

namespace gen10_arboles {
namespace fs = std::filesystem;

// zlib's own "stored" blocks: no packer needed to write a file the reader opens
inline std::vector<std::uint8_t> stored(const std::vector<std::uint8_t>& d) {
    std::vector<std::uint8_t> o{0x78, 0x01};
    std::uint32_t a = 1, b = 0;
    for (const auto v : d) a = (a + v) % 65521, b = (b + a) % 65521;
    for (std::size_t i = 0; i < d.size(); i += 65535) {
        const auto n = static_cast<std::uint32_t>((std::min)(d.size() - i, std::size_t{65535}));
        o.push_back(i + n >= d.size());
        for (const std::uint32_t v : {n, ~n}) o.push_back(static_cast<std::uint8_t>(v)), o.push_back(static_cast<std::uint8_t>(v >> 8));
        o.insert(o.end(), d.begin() + static_cast<std::ptrdiff_t>(i), d.begin() + static_cast<std::ptrdiff_t>(i + n));
    }
    for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<std::uint8_t>((b << 16 | a) >> s));
    return o;
}
// The first bytes of such a file: its picture, the mask, and the coarse one behind them
inline std::vector<std::uint8_t> head_of(int x10, int y10, int predictor) {
    std::vector<std::uint8_t> b(98304, 0);
    const auto p16 = [&](std::size_t i, std::uint32_t v) { b[i] = static_cast<std::uint8_t>(v), b[i + 1] = static_cast<std::uint8_t>(v >> 8); };
    const auto p32 = [&](std::size_t i, std::uint32_t v) { p16(i, v & 0xffff), p16(i + 2, v >> 16); };
    const auto f64 = [&](std::size_t i, double v) { std::memcpy(&b[i], &v, 8); };
    b[0] = b[1] = 'I', p16(2, 42), p32(4, 8);
    std::size_t at = 8, tables = 2048;
    const double half = 20037508.342789244, side = 2 * half / 1024;
    f64(1000, side / 32768), f64(1008, side / 32768), f64(1048, x10 * side - half), f64(1056, half - y10 * side);
    const auto one = [&](std::uint32_t wide, std::uint32_t kind, std::uint32_t bits, bool last) {
        const std::uint32_t n = wide / 512 * (wide / 512);
        std::map<std::uint32_t, std::array<std::uint32_t, 3>> t{{254, {4, 1, kind}}, {256, {3, 1, wide}}, {257, {3, 1, wide}}, {258, {3, 1, bits}}, {259, {3, 1, 8}}, {277, {3, 1, 1}},
                                                              {317, {3, 1, static_cast<std::uint32_t>(predictor)}}, {322, {3, 1, 512}}, {323, {3, 1, 512}}, {324, {4, n, static_cast<std::uint32_t>(tables)}},
                                                              {325, {4, n, static_cast<std::uint32_t>(tables + n * 4)}}};
        if (at == 8) t[33550] = {12, 3, 1000}, t[33922] = {12, 6, 1024};
        tables += n * 8;
        p16(at, static_cast<std::uint32_t>(t.size()));
        std::size_t e = at + 2;
        for (const auto& [k, v] : t) p16(e, k), p16(e + 2, v[0]), p32(e + 4, v[1]), p32(e + 8, v[2]), e += 12;
        p32(e, last ? 0 : static_cast<std::uint32_t>(e + 4));
        at = e + 4;
    };
    one(32768, 0, 8, false), one(8192, 5, 1, false), one(8192, 1, 8, true);
    return b;
}
inline void save(const fs::path& f, const std::vector<std::uint8_t>& b) { std::ofstream(f, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size())); }
} // namespace gen10_arboles

static void checks_arboles(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    using namespace gen10_arboles;
    { // the files, and a square of one read from the disk
        // (Liziba's, Budapest's, Hallstatt's map tiles of zoom 16)
        check("leaves: the file a place is in", CanopyHeights::file_of(52161, 27131, 16) == "1320301333" && CanopyHeights::file_of(35252, 22899, 16) == "1202300312" && CanopyHeights::file_of(13040, 6782, 14) == "1320301333");
        std::error_code ec;
        const fs::path cache = fs::temp_directory_path(ec) / "feditor_prueba_copas";
        fs::remove_all(cache, ec), fs::create_directories(cache / "copas", ec);
        std::vector<std::uint8_t> v(512 * 512, 0);
        v[100 * 512 + 40] = 21, v[3 * 512 + 7] = 255; // (the first row is the north)
        save(cache / "copas" / "16_52161_27131.z", stored(v));
        std::fill(v.begin(), v.end(), std::uint8_t{9});
        save(cache / "copas" / "14_13040_6782.z", stored(v));
        const double n = 65536, w = 52161 / n * 360 - 180;
        const auto lat = [](double y) { return std::atan(std::sinh(3.14159265358979323846 * (1 - 2 * y / 65536))) * 180 / 3.14159265358979323846; };
        const Box box{lat(27132), w, lat(27131), w + 360 / n};
        CanopyHeights a, far_, none;
        std::string err;
        const auto go = [] { return false; };
        const bool ok = a.load({box}, false, cache, go, err);
        const double la = lat(27131 + 100.5 / 512), lo = w + 40.5 / 512 * 360 / n;
        CanopyView look(a);
        const auto grid = a.over(la, lo);
        check("leaves: one square, read from the disk alone", ok && err.empty() && !a.empty());
        check("leaves: a place's height, none, not known", ok && look.at(la, lo) == 21 && look.at(lat(27131.5), w + 0.002) == 0 && look.at(lat(27131 + 3.5 / 512), w + 7.5 / 512 * 360 / n) == -1 && look.at(la + 1, lo) == -1);
        check("leaves: the same from the south", grid.size() == 512 * 512 && grid[411 * 512 + 40] == 21.f && grid[508 * 512 + 7] == -1.f);
        check("leaves: the coarse picture", far_.load({box}, true, cache, go, err) && CanopyView(far_).at(la, lo) == 9);
        check("leaves: none by the pole", !none.load({{71, 20, 71.01, 20.01}}, false, cache, go, err) && none.empty());
        // a square cut short is no square; a file with another way of packing is refused, and nothing is asked of the net once stopped
        fs::resize_file(cache / "copas" / "16_52161_27131.z", 5000, ec);
        for (const int predictor : {1, 2}) {
            save(cache / "copas" / "1320301333.cabeza", head_of(815, 423, predictor));
            CanopyHeights b;
            int asked = 0;
            check(predictor == 1 ? "leaves: a broken square, its file understood: nothing seen there" : "leaves: a file packed otherwise is refused",
                  !b.load({box}, false, cache, [&] { return ++asked > 1; }, err) && b.empty() && asked == predictor); // (2: it wanted another one)
        }
        fs::remove_all(cache, ec);
    }
    const auto at = [](std::vector<float>& h, int x, int y) -> float& { return h[static_cast<std::size_t>(y * 200 + x)]; };
    { // three trees by themselves
        std::vector<float> h(200 * 200, 0.f);
        const double t[3][4] = {{40.5, 50.5, 6, 2.5}, {120.5, 60.5, 13, 4}, {90.5, 150.5, 25, 6}}; // where, how high, how wide
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 200; ++x)
                for (const auto& q : t)
                    if (const double d = std::hypot(x + 0.5 - q[0], y + 0.5 - q[1]) / q[3]; d < 1) at(h, x, y) = static_cast<float>(std::round(q[2] * (1 - 0.6 * d * d)));
        const auto v = crowns_of_heights(h, 200, 200);
        bool all = v.size() == 3;
        for (const auto& q : t)
            all &= std::any_of(v.begin(), v.end(), [&](const Crown& c) { return std::hypot(c.x - q[0], c.y - q[1]) < 1.3 && std::fabs(c.high - q[2]) < 1.1 && std::fabs(c.r - q[3]) < 1.3; });
        check("leaves: three trees, each where it stands, as high and as wide", all);
        check("leaves: the highest first", v.size() == 3 && v[0].high >= v[1].high && v[1].high >= v[2].high);
        std::vector<float> dark(200 * 200, -1.f), bare(200 * 200, 0.f);
        check("leaves: nothing known, nothing there: no tree", crowns_of_heights(dark, 200, 200).empty() && crowns_of_heights(bare, 200, 200).empty());
    }
    { // a closed wood, 10 m high: some 150 to 300 trees a hectare
        std::vector<float> h(200 * 200, 0.f);
        for (int y = 50; y < 150; ++y)
            for (int x = 50; x < 150; ++x) at(h, x, y) = 10;
        const auto v = crowns_of_heights(h, 200, 200);
        double least = 1e9, wide = 0;
        for (std::size_t i = 0; i < v.size(); ++i) {
            wide = (std::max)(wide, v[i].r);
            for (std::size_t j = i + 1; j < v.size(); ++j) least = (std::min)(least, std::hypot(v[i].x - v[j].x, v[i].y - v[j].y));
        }
        check("leaves: a wood's trees, as many as stand there", v.size() >= 150 && v.size() <= 320);
        check("leaves: none in another", least > tree_room(10) - 1.0 && wide < 6.01);
        check("leaves: the same each time", [&] {
            const auto w = crowns_of_heights(h, 200, 200);
            return w.size() == v.size() && std::equal(v.begin(), v.end(), w.begin(), [](const Crown& a, const Crown& b) { return a.x == b.x && a.y == b.y && a.r == b.r; });
        }());
        auto cells = wood_cells(h, 200, 40); // (of 5 m)
        int on = 0;
        for (const float c : cells) on += c > 9.5f && c < 10.5f;
        check("wood: its cells", on == 400);
        cells[5 * 40 + 5] = 8, cells[0] = 7;
        drop_groves(cells, 40, 6);
        check("wood: a tree by itself is none, but at the edge", cells[5 * 40 + 5] == 0 && cells[0] == 7 && cells[20 * 40 + 20] > 9);
    }
    { // its roof: a block of 60 x 60 m on a slope
        decor::Canopy c;
        c.n = 16, c.step = 6, c.x = -48, c.y = -48, c.full = true; // (the wood: its cells 3 to 12, from -30 to 30)
        c.what.assign(18 * 18, decor::Canopy::none), c.high.assign(18 * 18, 0.f);
        for (int y = 4; y < 14; ++y)
            for (int x = 4; x < 14; ++x) c.what[static_cast<std::size_t>(y * 18 + x)] = decor::Canopy::own, c.high[static_cast<std::size_t>(y * 18 + x)] = 12;
        c.ground = [](double x, double) { return 0.3 * x; };
        omsi::o3d::WritableMesh m;
        decor::canopy(m, c);
        double lo = 1e9, hi = -1e9, out = 0;
        bool up = true;
        for (const auto& v : m.vertices) {
            const double g = 0.3 * v.position[0], z = v.position[2] - g;
            lo = (std::min)(lo, z), hi = (std::max)(hi, z);
            out = (std::max)({out, std::fabs(v.position[0]) - 30.0, std::fabs(v.position[1]) - 30.0});
        }
        for (const auto& t : m.triangles) {
            const auto &a = m.vertices[t.i0].position, &b = m.vertices[t.i1].position, &d = m.vertices[t.i2].position;
            const double nx = (b[1] - a[1]) * (d[2] - a[2]) - (b[2] - a[2]) * (d[1] - a[1]), ny = (b[2] - a[2]) * (d[0] - a[0]) - (b[0] - a[0]) * (d[2] - a[2]), nz = (b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]);
            const auto& n = m.vertices[t.i0].normal;
            up &= nx * n[0] + ny * n[1] + nz * n[2] > -1e-3;
        }
        check("wood: its roof as high as its trees, its edge in the ground", hi > 10 && hi < 14.5 && lo < -0.3 && lo > -2.5);
        check("wood: it keeps to its place", out < 0.45 * 6 + 3 * 6);
        check("wood: seen from outside", up);
        check("wood: as many triangles as told", static_cast<int>(m.triangles.size()) == decor::canopy_size(c) && decor::canopy_size(c) == 100 * 12 + 40 * 9);
        // closed: every side of a triangle is another's too, but along the foot
        std::map<std::array<int, 6>, int> sides;
        for (const auto& t : m.triangles)
            for (const auto& [i, j] : {std::pair{t.i0, t.i1}, std::pair{t.i1, t.i2}, std::pair{t.i2, t.i0}}) {
                const auto k = [&](std::uint32_t q) { return std::array<int, 3>{static_cast<int>(std::lround(m.vertices[q].position[0] * 200)), static_cast<int>(std::lround(m.vertices[q].position[1] * 200)), static_cast<int>(std::lround(m.vertices[q].position[2] * 200))}; };
                const auto a = k(i), b = k(j);
                a < b ? ++sides[{a[0], a[1], a[2], b[0], b[1], b[2]}] : --sides[{b[0], b[1], b[2], a[0], a[1], a[2]}];
            }
        int open = 0;
        for (const auto& [k, n] : sides) open += n != 0 && !(k[2] / 200.0 < 0.3 * k[0] / 200.0 - 0.5 && k[5] / 200.0 < 0.3 * k[3] / 200.0 - 0.5);
        check("wood: no hole in it", open == 0);
        std::fill(c.what.begin(), c.what.end(), decor::Canopy::none);
        omsi::o3d::WritableMesh e;
        decor::canopy(e, c);
        check("wood: none, no triangle", e.triangles.empty());
    }
    { // a tile cut into its pieces
        const int n = 80;
        std::vector<float> h(n * n, 14.f), away(40 * 40);
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 40; ++x) away[static_cast<std::size_t>(y * 40 + x)] = static_cast<float>(x * 12.5); // (a street along the west)
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < 8; ++x) h[static_cast<std::size_t>(y * n + x)] = 0;
        const std::vector<float> on(n, 14.f), off(n, 0.f), beyond[4] = {off, on, on, off};
        const auto p = plan_forest(h, n, away, beyond, 500, 0, 60000), q = plan_forest(h, n, away, beyond, 500, 0, 9000);
        double area = 0;
        for (const auto& s : p.parts) area += static_cast<double>(std::count(s.c.what.begin(), s.c.what.end(), decor::Canopy::own)) * s.c.step * s.c.step;
        check("wood: the whole of it, each place once", std::fabs(area - 450.0 * 500) < 1);
        check("wood: fine near the street, wide far off", p.fine_to == 170 && std::any_of(p.parts.begin(), p.parts.end(), [](const auto& s) { return s.c.step > 12; }) && std::any_of(p.parts.begin(), p.parts.end(), [](const auto& s) { return s.c.step < 7; }));
        check("wood: no more triangles than a tile may have", q.triangles <= 9000 && q.triangles > 3000 && q.triangles < p.triangles);
        check("wood: a tile without any", plan_forest(std::vector<float>(n * n, 0.f), n, away, beyond, 500, 0, 9000).parts.empty());
    }
    { // past the map's edge
        const int thick[9] = {12, 11, 0, 9, 10, 12, 0, 8, 7}, one[9] = {0, 0, 0, 0, 9, 0, 0, 0, 0}, zero[9] = {}, dark[9] = {-1, -1, -1, -1, -1, -1, 0, 0, 0};
        check("far: a wood as high as it is", far_trees(thick).what == FarTrees::wood && far_trees(thick).high == 12);
        check("far: a tree by itself", far_trees(one).what == FarTrees::tree && far_trees(one).high == 9);
        check("far: a clearing; not known", far_trees(zero).what == FarTrees::none && far_trees(dark).what == FarTrees::unknown);
    }
    { // the closed woods begin some way from a street, and what is left over of one there is none
        std::vector<float> c(20 * 20, 10.f), away(10 * 10);
        for (std::size_t i = 0; i < away.size(); ++i) away[i] = static_cast<float>(i % 10) * 12;
        for (int y = 0; y < 20; ++y) c[static_cast<std::size_t>(y * 20 + 12)] = c[static_cast<std::size_t>(y * 20 + 13)] = 0; // a ride, and beside it, inside the tile, a grove
        for (int x = 8; x < 20; ++x)
            for (const int y : {0, 1, 2, 3, 4, 5, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19})
                if (x < 12) c[static_cast<std::size_t>(y * 20 + x)] = 0;
        keep_far(c, 20, away, 45);
        const auto on = [&](int x, int y) { return c[static_cast<std::size_t>(y * 20 + x)] > 0; };
        check("wood: none by the street, no crumbs, the rest as it was", !on(0, 5) && !on(7, 5) && !on(9, 7) && on(14, 5) && on(19, 19) && std::count_if(c.begin(), c.end(), [](float h) { return h > 0; }) == 6 * 20);
    }
    { // a square of that country: a wood in its west, a tree by itself, a lake
        decor::Canopy c;
        c.n = 20, c.step = 20, c.foot = 8;
        c.ground = [](double, double) { return 100.0; };
        const auto leaves = [](double x, double y) { return x < 100 ? 15 : std::hypot(x - 303, y - 210) < 5 ? 12 : 0; };
        const auto no = [](double, double) { return false; };
        omsi::o3d::WritableMesh a, b, d;
        const int all = decor::far_canopy(a, c, leaves, no, no, 10), dry = decor::far_canopy(b, c, leaves, [](double x, double y) { return x < 60 && y < 200; }, no, 0);
        double lo = 1e9, hi = -1e9, east = -1e9;
        for (const auto& v : a.vertices) lo = (std::min)(lo, static_cast<double>(v.position[2])), hi = (std::max)(hi, static_cast<double>(v.position[2])), east = (std::max)(east, static_cast<double>(v.position[0]));
        check("far: the wood and the tree where they are", all == 5 * 20 + 1 && lo > 91 && hi > 112 && hi < 118 && east > 300 && east < 310);
        check("far: none in the water", dry == 5 * 20 - 3 * 10);
        check("far: nothing drawn where nothing is known", decor::far_canopy(d, c, [](double, double) { return -1; }, no, no, 10) == -1 && d.triangles.empty());
    }
    { // firs by the place
        check("firs: Stockholm, Lapland, the high Alps, Tahoe", firs_of_100(59.36, 17.9, 20) > 70 && firs_of_100(66, 25, 200) == 85 && firs_of_100(46.5, 10, 1700) == 85 && firs_of_100(39.1, -120.1, 1900) == 85);
        check("firs: few in Budapest, London, New York", firs_of_100(47.5, 19.0, 200) < 15 && firs_of_100(51.5, -0.1, 20) < 25 && firs_of_100(40.7, -74, 10) == 0);
        check("firs: none in Chongqing, Singapore, Bariloche", firs_of_100(29.56, 106.53, 250) == 0 && firs_of_100(1.35, 103.8, 20) == 0 && firs_of_100(-41.1, -71.3, 800) == 0);
        bool rises = true;
        for (int z = 0; z < 3000; z += 100) rises &= firs_of_100(47.5, 13.6, z + 100) >= firs_of_100(47.5, 13.6, z);
        check("firs: more of them higher up", rises && firs_of_100(47.56, 13.65, 1100) > 60 && firs_of_100(47.56, 13.65, 520) < 45);
    }
    // under a beam 9 m up: lower than it; beside it, out of its reach: as high as it likes
    check("beam: no tree through it", under_deck(-1, 9, 4) < 8.5 && under_deck(2, 9, 4) < 8.5 && under_deck(5, 9, 4) > 100 && under_deck(0, 0.5, 3) == 0);
}
