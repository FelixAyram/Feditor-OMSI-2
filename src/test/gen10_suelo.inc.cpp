// The ground as the generator paints it: what a place is made of (ground_kinds.hpp), its pictures (ground_art.hpp), which
// heights it stands on (dem_world.hpp), what the world's land cover says (land_cover.hpp), and how wide a bend lets a street
// be (bend_width.hpp).
#include "routegen/bend_width.hpp"
#include "routegen/dem_world.hpp"
#include "routegen/ground_art.hpp"
#include "routegen/ground_kinds.hpp"
#include "routegen/land_cover.hpp"

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace gen10_suelo {
using namespace omsi::routegen;

inline soil::Seen seen(float r, float g, float b, float uneven, bool plant = false) { return {{r, g, b}, (r + g + b) / 3.f, uneven, plant}; }

// a vector tile, by hand
inline void put(std::vector<std::uint8_t>& o, std::uint64_t v) {
    for (; v > 127; v >>= 7) o.push_back(static_cast<std::uint8_t>(v | 128));
    o.push_back(static_cast<std::uint8_t>(v));
}
inline void put(std::vector<std::uint8_t>& o, int no, const std::vector<std::uint8_t>& m) { put(o, static_cast<std::uint64_t>(no) << 3 | 2), put(o, m.size()), o.insert(o.end(), m.begin(), m.end()); }
inline void put(std::vector<std::uint8_t>& o, int no, const std::string& s) { put(o, no, std::vector<std::uint8_t>(s.begin(), s.end())); }
struct Box4 {
    int x0, y0, x1, y1;
};
inline std::vector<std::uint8_t> polygon(const std::vector<Box4>& rings) {
    std::vector<std::uint8_t> g;
    int x = 0, y = 0;
    const auto to = [&](int a, int b) { put(g, static_cast<std::uint64_t>(static_cast<std::uint32_t>(((a - x) << 1) ^ ((a - x) >> 31)))), put(g, static_cast<std::uint64_t>(static_cast<std::uint32_t>(((b - y) << 1) ^ ((b - y) >> 31)))), x = a, y = b; };
    for (const auto& r : rings) put(g, 9), to(r.x0, r.y0), put(g, 3 << 3 | 2), to(r.x1, r.y0), to(r.x1, r.y1), to(r.x0, r.y1), put(g, 15);
    return g;
}
struct Shape {
    std::string subtype;
    int order;
    std::vector<Box4> rings;
};
inline std::vector<std::uint8_t> layer(const std::string& name, const std::vector<Shape>& shapes) {
    std::vector<std::uint8_t> l;
    put(l, 1, name);
    int n = 0;
    for (const auto& s : shapes) {
        std::vector<std::uint8_t> f, tags;
        for (const int t : {0, n * 2, 1, n * 2 + 1}) put(tags, static_cast<std::uint64_t>(t));
        put(f, 2, tags), put(f, 3 << 3), put(f, 3), put(f, 4, polygon(s.rings));
        put(l, 2, f), ++n;
    }
    put(l, 3, std::string("subtype")), put(l, 3, std::string("cartography"));
    for (const auto& s : shapes) {
        std::vector<std::uint8_t> a, b;
        put(a, 1, s.subtype), put(b, 1, "{\"min_zoom\":8,\"max_zoom\":15,\"sort_key\":" + std::to_string(s.order) + "}");
        put(l, 4, a), put(l, 4, b);
    }
    std::vector<std::uint8_t> o;
    put(o, 3, l);
    return o;
}
} // namespace gen10_suelo

static void checks_suelo(const std::function<void(const char*, bool)>& check) {
    using namespace gen10_suelo;
    { // what a point is
        using namespace omsi::routegen::soil;
        const Greens g = [] {
            Greens q;
            q.known = true, q.dark = 48;
            return q;
        }();
        soil::Place town, country, park, garden, red, coast, slope;
        town.town = garden.town = red.town = true, garden.loose = true, red.red_soil = true, coast.shore = true;
        park.area = 2, park.tended = true, slope.slope = 0.7f;
        check("even grey among houses is paved", kind_of_ground(seen(110, 110, 112, 0.05f), town, g) == kPaving);
        check("even brown among houses is earth", kind_of_ground(seen(150, 128, 108, 0.05f), town, g) == kEarthy);
        check("uneven brown among houses is a roof, not earth", kind_of_ground(seen(150, 128, 108, 0.30f), town, g) == kPaving);
        check("grey among loose houses stays paved", kind_of_ground(seen(120, 119, 118, 0.05f), garden, g) == kPaving);
        check("a loose garden's bare ground is dry grass", kind_of_ground(seen(118, 116, 100, 0.2f), garden, g) == kDry);
        check("red ground in Lagos is earth", red_soils(6.60, 3.35) && kind_of_ground(seen(170, 105, 70, 0.08f), red, g) == kEarthy);
        check("the same red in Bologna is not", !red_soils(44.5, 11.3) && kind_of_ground(seen(170, 105, 70, 0.08f), town, g) == kPaving);
        check("nor is a rusty roof in Lagos", kind_of_ground(seen(170, 105, 70, 0.30f), red, g) == kPaving);
        check("red soils: Brazil, India, Nairobi, Darwin", red_soils(-19.9, -43.9) && red_soils(15.4, 75.1) && red_soils(-1.29, 36.8) && red_soils(-12.5, 131.0));
        check("no red soils: Buenos Aires, Berlin, Chongqing, Cairo, Lima, Sydney",
              !red_soils(-34.6, -58.4) && !red_soils(52.5, 13.4) && !red_soils(29.55, 106.5) && !red_soils(30.0, 31.2) && !red_soils(-12.1, -77.0) && !red_soils(-33.9, 151.2));
        check("pale and even by open water is sand", kind_of_ground(seen(215, 200, 165, 0.03f), coast, g) == kSand);
        check("the same inland is not", kind_of_ground(seen(215, 200, 165, 0.03f), country, g) != kSand);
        check("light plants are a lawn", kind_of_ground(seen(60, 75, 50, 0.1f, true), country, g) == kGrass);
        check("dark ones in open country are tall", kind_of_ground(seen(30, 42, 28, 0.1f, true), country, g) == kBrush);
        check("dark ones in a park are a lawn in the shade", kind_of_ground(seen(30, 42, 28, 0.1f, true), park, g) == kGrass);
        check("nobody paves a slope: light is rock", kind_of_ground(seen(140, 138, 134, 0.1f), slope, g) == kStone);
        check("and dark is what grows there", kind_of_ground(seen(48, 50, 49, 0.1f), slope, g) == kBrush);
        check("trees that close over a slope stand in a thicket", under_leaves(slope, 0.6f) == kBrush && under_leaves(country, 0.9f) == kBrush && under_leaves(park, 1.f) == kUnknown);
        soil::Place kerb = town;
        kerb.kerb = true;
        check("a yard's trees stand in grass, a street's on what is round them", under_leaves(town, 0.6f) == kGrass && under_leaves(town, 0.2f) == kUnknown && under_leaves(kerb, 0.9f) == kUnknown);
        check("dull leaves are told from a tower's shade", dull_leaves(seen(34, 40, 36, 0.3f)) && !dull_leaves(seen(36, 38, 42, 0.3f)) && !dull_leaves(seen(34, 40, 36, 0.05f)));
        check("between the trees: shade and green are grass, grey is a path",
              among_leaves(seen(40, 42, 44, 0.2f), town, 0.6f) == kGrass && among_leaves(seen(80, 92, 82, 0.1f), town, 0.3f) == kGrass && among_leaves(seen(120, 121, 122, 0.1f), town, 0.6f) == kPaving);
        check("a yard's worn grass is dry, a square's slabs are not", among_leaves(seen(130, 120, 95, 0.2f), town, 0.2f) == kDry && among_leaves(seen(130, 120, 95, 0.2f), town, 0.05f) == kPaving && among_leaves(seen(130, 120, 95, 0.2f), kerb, 0.2f) == kPaving);
    }
    { // a river's bank
        using namespace omsi::routegen::soil;
        const soil::Place p;
        Bank b;
        b.told = true;
        const auto at = [&](float above, soil::Seen s) { return b.above = above, kind_of_bank(s, b, p); };
        check("two metres under water it is mud", at(-2, seen(60, 80, 50, 0.1f, true)) == kEarthy);
        check("grass grows from the water's edge up", at(0.3f, seen(60, 80, 50, 0.1f, true)) == kGrass);
        check("a brown bank is mud, a grey one stones", at(1.5f, seen(140, 118, 90, 0.05f)) == kEarthy && at(1.5f, seen(130, 128, 122, 0.15f)) == kStone);
        b.told = false;
        check("where the photo has only water: mud, stones, grass, scrub by its height",
              at(0.5f, seen(200, 200, 200, 0)) == kEarthy && at(1.8f, seen(200, 200, 200, 0)) == kStone && at(4.5f, seen(200, 200, 200, 0)) == kGrass && at(9, seen(200, 200, 200, 0)) == kBrush);
        b.beach = true;
        check("at the sea it stays sand", at(0, seen(200, 190, 150, 0)) == kSand && at(1, seen(200, 190, 150, 0)) == kSand);
    }
    { // what green the pictures get
        const soil::Greens was;
        const auto of = [](Rgb a, Rgb b, float grey, std::size_t n) { return soil::greens_of(std::vector<Rgb>(n, a), std::vector<Rgb>(n, b), std::vector<float>(n, grey)); };
        const auto light = [](Rgb c) { return c.r + c.g + c.b; };
        check("too few plants: as it was", !of(was.lawn, was.brush, 125, 499).known);
        const auto same = of(was.lawn, was.brush, 125, 600);
        check("the same green: the same picture", std::fabs(light(same.lawn) - light(was.lawn)) < 8 && std::fabs(light(same.brush) - light(was.brush)) < 8);
        const auto half = of({54, 64, 33}, {30, 40, 21}, 125, 600);
        const float k = light(half.lawn) / light(was.lawn);
        check("half as light: 20 to 45 % darker, no other hue", k > 0.55f && k < 0.80f && std::fabs(half.lawn.r / half.lawn.g - was.lawn.r / was.lawn.g) < 0.05f);
        const auto dim = of({54, 64, 33}, {30, 40, 21}, 62, 600);
        check("a dark photo is not a dark lawn", light(dim.lawn) > light(half.lawn) * 1.15f);
        const auto blue = of({40, 60, 90}, {30, 45, 70}, 110, 600);
        check("a photo with a blue cast leaves it green", blue.lawn.b <= blue.lawn.g * 0.75f && blue.brush.b <= blue.brush.g * 0.75f);
        const auto odd = of({40, 50, 30}, {90, 110, 60}, 110, 600);
        check("the thicket is the darker of the two", light(odd.brush) < 0.75f * light(odd.lawn));
    }
    { // the pictures
        const Image a = ground_picture(Cover::lawn, {90, 105, 55}), b = ground_picture(Cover::lawn, {90, 105, 55});
        double sum[3] = {}, seam = 0, beside = 0;
        for (std::size_t i = 0; i + 2 < a.bgr.size(); i += 3)
            for (std::size_t q = 0; q < 3; ++q) sum[q] += a.bgr[i + q];
        const double n = static_cast<double>(a.w) * a.h;
        for (int y = 0; y < a.h; ++y)
            for (int q = 0; q < 3; ++q) {
                const auto at = [&](int x) { return static_cast<double>(a.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(a.w) + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(q)]); };
                seam += std::fabs(at(0) - at(a.w - 1)), beside += std::fabs(at(200) - at(201));
            }
        check("a lawn has the colour asked for", std::fabs(sum[2] / n - 90) < 2 && std::fabs(sum[1] / n - 105) < 2 && std::fabs(sum[0] / n - 55) < 2);
        check("it is the same every time", a.bgr == b.bgr);
        check("and has no seam", seam < beside * 1.4);
    }
    { // the heights
        HeightGrid up;
        up.n = 16, up.z.resize(256);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) up.z[static_cast<std::size_t>(y * 16 + x)] = static_cast<float>(100 + 2 * x + 3 * y);
        const auto part = part_of(up, 2, 5, 6, 8); // (its second column, its third row)
        const auto want = [](double x, double y) { return 100 + 2 * x + 3 * y; };
        check("a tile cut out of the one two zooms above", part.n == 8 && std::fabs(part.at(3, 4) - want(4 + 3.5 * 0.5 - 0.5, 8 + 4.5 * 0.5 - 0.5)) < 0.01);
        HeightGrid flat, rough, pit;
        flat.n = rough.n = pit.n = 64;
        flat.z.assign(64 * 64, 20.f), rough.z = pit.z = flat.z;
        for (std::size_t i = 0; i < rough.z.size(); ++i) rough.z[i] += static_cast<float>((i * i * 31 + i * 7) % 13) * 0.4f;
        pit.z[700] = -2200;
        const auto of = [](const HeightGrid& g) {
            HeightScore s;
            look_at(s, g);
            return s;
        };
        check("a flat city keeps the heights it had", !take_theirs(of(flat), of(flat)));
        check("a pit of two kilometres changes them", take_theirs(of(pit), of(flat)));
        check("noise does", take_theirs(of(rough), of(flat)) && !take_theirs(of(flat), of(rough)));
        HeightScore two = of(flat);
        look_at(two, pit);
        check("tiles that did not come leave them", !take_theirs(two, of(flat)));
        // Abasar: half a picture empty, one beside it that did not come, and one that is whole
        std::map<std::pair<int, int>, HeightGrid> m;
        auto& half = m[{5, 5}];
        half.n = 64, half.z.assign(64 * 64, -32768.f);
        for (int y = 0; y < 64; ++y)
            for (int x = 32; x < 64; ++x) half.z[static_cast<std::size_t>(y * 64 + x)] = 200.f + static_cast<float>(y);
        m[{4, 5}]; // (never came)
        m[{6, 5}] = flat;
        const auto whole_before = m[{6, 5}].z;
        const std::size_t filled = fill_nothing(m);
        bool inside = true;
        for (const auto& [k, g] : m)
            for (const float z : g.z) inside = inside && z >= 20.f && z <= 263.f;
        check("points without a height take the one beside them", filled == 64 * 32 + 64 * 64 && inside && m[{5, 5}].at(0, 10) == 210.f && m[{4, 5}].at(63, 10) == 210.f);
        check("the measured ones stay", m[{6, 5}].z == whole_before && m[{5, 5}].at(40, 7) == 207.f);
        std::map<std::pair<int, int>, HeightGrid> none;
        none[{1, 1}];
        check("where nothing is known nothing is made up", fill_nothing(none) == 0 && !none[{1, 1}].ok());
    }
    { // the land cover
        auto t = layer("land_cover", {{"forest", 3, {{0, 0, 4096, 2048}}}, {"urban", 1, {{0, 0, 1024, 1024}}}, {"crop", 5, {{0, 0, 4096, 4096}, {3000, 3000, 3500, 3500}}}});
        const auto osm = layer("land", {{"wetland", 0, {{2048, 1500, 3000, 2500}}}, {"land", 0, {{0, 0, 4096, 4096}}}}), other = layer("water", {{"forest", 0, {{0, 0, 4096, 4096}}}});
        t.insert(t.end(), osm.begin(), osm.end()), t.insert(t.end(), other.begin(), other.end());
        const auto r = read_land(t);
        const auto at = [&](int x, int y) { return static_cast<Land>(r.at(static_cast<std::size_t>(y / 4) * LandCover::kSide + static_cast<std::size_t>(x / 4))); };
        check("a tile of land cover is read", r.size() == static_cast<std::size_t>(LandCover::kSide) * LandCover::kSide);
        check("the lowest sort_key lies on top", at(500, 500) == Land::urban && at(3500, 500) == Land::forest && at(500, 3500) == Land::crop);
        check("a hole is a hole: water", at(3200, 3200) == Land::none);
        check("what OpenStreetMap has lies over it all", at(2500, 2000) == Land::wetland && at(2500, 2400) == Land::wetland);
        check("a broken tile is none", read_land({1, 2, 3, 250, 250}).empty() && read_land({}).empty());
        LandCover c;
        c.tiles[{2200, 1343}] = r; // (Berlin's)
        const double n = 4096, x = 2200 + 500 / 4096.0, y = 1343 + 3500 / 4096.0;
        const double lon = x / n * 360 - 180, lat = std::atan(std::sinh(3.14159265358979 * (1 - 2 * y / n))) * 180 / 3.14159265358979;
        check("found by its place on the earth", c.at(lat, lon) == Land::crop && c.at(lat, lon + 1) == Land::none);
    }
    { // the loop of the car park in Hallstatt (OpenStreetMap way 270003741), with cars on both sides
        std::vector<V2d> p = smooth_line({{72.5, 20.6}, {68.0, 11.5}, {50.0, 18.6}, {38.9, -1.1}, {46.9, -6.5}, {29.1, -27.9}, {2.7, -10.3}}, nullptr, nullptr);
        (void)open_bends(p, 5.5, 1.8); // (as build_network has it before)
        RoadClass c;
        c.park_l_dm = c.park_r_dm = 20, c.side_l_dm = c.side_r_dm = 0, c.lane_dm = 50; // (wide enough for the bend even as it is laid now, all of it the same)
        const auto before = tightest_bends(p);
        std::printf("   lazo: radio %.2f izq %.2f der, media calzada %.2f\n", before.left, before.right, c.road_half());
        check("it folded over", (std::min)(before.left, before.right) < c.road_half());
        const bool changed = open_or_slim(p, c);
        const auto after = tightest_bends(p);
        std::printf("   lazo: radio %.2f izq %.2f der, media calzada %.2f\n", after.left, after.right, c.road_half());
        check("and does no more", changed && (std::min)(after.left, after.right) > c.road_half() + 0.2 && c.road_half() >= 2.5);
        std::vector<V2d> way = smooth_line({{0, 0}, {120, 2}, {240, 0}}, nullptr, nullptr);
        const auto was = way;
        RoadClass w;
        w.park_l_dm = 20;
        const RoadClass w0 = w;
        check("an ordinary street stays as it is", !open_or_slim(way, w) && way.size() == was.size() && !(w < w0) && !(w0 < w));
        RoadClass walk, lane = walk;
        const bool cut = fit_bends(lane, {4.0, 1e9}, 80) && lane.side_l_dm < 30 && lane.side_r_dm == 30;
        check("a short street's sidewalk ends where its bend has no room", cut && !fit_bends(walk, {4.0, 1e9}, 900) && walk.side_l_dm == 30);
        std::vector<V2d> corner = smooth_line({{0, 0}, {80, 0}, {80, 80}}, nullptr, nullptr);
        RoadClass k;
        k.park_l_dm = k.park_r_dm = 20, k.side_l_dm = k.side_r_dm = 0;
        (void)open_or_slim(corner, k);
        const auto kb = tightest_bends(corner);
        std::printf("   esquina: radio %.2f, media calzada %.2f\n", (std::min)(kb.left, kb.right), k.road_half());
        check("a corner is cut before its cars go", k.park_l_dm == 20 && (std::min)(kb.left, kb.right) > k.road_half());
    }
}
