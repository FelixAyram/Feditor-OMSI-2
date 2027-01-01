// checks_bordes: what edges.cpp decides and draws, without a map (route_map_gen_test.cpp calls it).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "routegen/edges.hpp"
#include "routegen/edges_sheet.hpp"
#include "omsi/sco_types.hpp"

static void checks_bordes(const std::function<void(const char*, bool)>& check) {
    using namespace omsi;
    using namespace omsi::routegen;
    using namespace omsi::routegen::edges;
    namespace fs = std::filesystem;
    // ---- whose habits ----
    {
        const auto is = [](double la, double lo, Realm r) { return realm_of(la, lo) == r; };
        check("bordes: Lagos, Nairobi, Cairo and Casablanca are Africa", is(6.5, 3.4, Realm::africa) && is(-1.3, 36.8, Realm::africa) && is(30.0, 31.2, Realm::africa) && is(33.6, -7.6, Realm::africa));
        check("bordes: Dubai, Riyadh and Amman are the Gulf", is(25.2, 55.3, Realm::gulf) && is(24.7, 46.7, Realm::gulf) && is(31.95, 35.9, Realm::gulf));
        check("bordes: Delhi, Karachi, Dhaka and Colombo are south Asia", is(28.6, 77.2, Realm::south_asia) && is(24.9, 67.0, Realm::south_asia) && is(23.8, 90.4, Realm::south_asia) && is(6.9, 79.9, Realm::south_asia));
        check("bordes: Mexico City and Sao Paulo are Latin America, Buenos Aires and Santiago the south of it",
              is(19.4, -99.1, Realm::latin_america) && is(-23.55, -46.6, Realm::latin_america) && is(-34.6, -58.4, Realm::southern_cone) && is(-33.4, -70.6, Realm::southern_cone));
        check("bordes: Tijuana and San Diego, Juarez and El Paso are not the same", is(32.50, -117.0, Realm::latin_america) && is(32.75, -117.1, Realm::north_america) && is(31.65, -106.4, Realm::latin_america) && is(31.85, -106.5, Realm::north_america));
        check("bordes: Miami and Houston are North America", is(25.8, -80.2, Realm::north_america) && is(29.8, -95.4, Realm::north_america));
        check("bordes: Chongqing, Hong Kong, Tokyo and Seoul are east Asia", is(29.56, 106.53, Realm::east_asia) && is(22.3, 114.2, Realm::east_asia) && is(35.7, 139.7, Realm::east_asia) && is(37.56, 127.0, Realm::east_asia));
        check("bordes: Bangkok, Hanoi, Manila and Jakarta are south-east Asia", is(13.75, 100.5, Realm::south_east_asia) && is(21.03, 105.85, Realm::south_east_asia) && is(14.6, 121.0, Realm::south_east_asia) && is(-6.2, 106.8, Realm::south_east_asia));
        check("bordes: Berlin, Hallstatt, Madrid, Tenerife, Rome, Stockholm are Europe", is(52.5, 13.4, Realm::europe) && is(47.56, 13.65, Realm::europe) && is(40.4, -3.7, Realm::europe) && is(28.4, -16.3, Realm::europe) && is(41.9, 12.5, Realm::europe) && is(59.3, 18.06, Realm::europe));
        check("bordes: London is Britain, Paris is not", is(51.5, -0.1, Realm::britain) && is(48.85, 2.35, Realm::europe));
        check("bordes: Sydney and Auckland are Oceania", is(-33.9, 151.2, Realm::oceania) && is(-36.8, 174.8, Realm::oceania));
        check("bordes: nobody walls in a plot in Berlin or Chongqing, most do in Lagos and Riyadh",
              habits_of(realm_of(52.5, 13.4)).plot_walls == 0 && habits_of(realm_of(29.56, 106.53)).plot_walls == 0 && habits_of(realm_of(6.5, 3.4)).plot_walls > 0.7 && habits_of(realm_of(24.7, 46.7)).plot_walls > 0.7);
    }
    // ---- medians ----
    const auto straight = [](V2d a, V2d d, double l, double half, unsigned seed) {
        Strip s;
        for (double q = 0; q <= l; q += 4) s.at.push_back({a + d * q, d, 0, half, 1.0, 3.0, true, false});
        s.oneway = true, s.rank = 2, s.seed = seed;
        return s;
    };
    Lie flat;
    flat.ground = flat.hill = [](V2d) { return 0.0; };
    flat.open = [](V2d, double) { return true; };
    flat.grows = [](V2d) { return -1; };
    {
        const edges::Habits h = habits_of(Realm::east_asia);
        check("bordes: a median by its width", median_kind(0.2, 2, false, 1, h) == MedianRun::bare && median_kind(2.5, 2, false, 1, h) == MedianRun::shrubs && median_kind(6, 1, false, 1, h) == MedianRun::trees);
        check("bordes: a motorway's has a barrier or a beam, never a hedge", [&] {
            for (unsigned s = 0; s < 40; ++s)
                for (const double w : {0.9, 2.0, 3.5, 6.0})
                    if (const auto k = median_kind(w, 3, false, s, h); k != MedianRun::barrier && k != MedianRun::beam) return false;
            return true;
        }());
        int rails = 0;
        for (unsigned s = 0; s < 1000; ++s) rails += median_kind(1.0, 2, false, s * 7919, h) == MedianRun::railing;
        check("bordes: nine of ten narrow medians in China have a railing", rails > 850 && rails < 950);
        std::vector<Strip> s{straight({0, 0}, {1, 0}, 120, 5, 9), straight({120, 16}, {-1, 0}, 120, 5, 9)};
        flat.street = [&](V2d p) {
            Near n;
            n.side = (std::min)(std::fabs(p.y), std::fabs(p.y - 16)) - 5, n.gap = n.side - 1;
            return n;
        };
        const auto r = find_medians(s, {0, 1}, flat, h);
        check("bordes: two one-way streets 6 m apart have one median, in the middle, with trees",
              r.size() == 1 && r[0].what == MedianRun::trees && std::fabs(r[0].at[0].p.y - 8) < 0.01 && std::fabs(r[0].at[0].wide - 6) < 0.01);
        check("bordes: its ends stay bare", r.size() == 1 && r[0].at.front().p.x > 3.9 && r[0].at.back().p.x < 116.1);
        const auto trees = r.empty() ? std::vector<Stem>{} : median_trees(r[0]);
        check("bordes: its trees stand 8 to 11 m apart, inside it", trees.size() >= 9 && trees.size() <= 14 && std::all_of(trees.begin(), trees.end(), [](const Stem& t) { return std::fabs(t.p.y - 8) < 0.5; }));
        for (Place& p : s[1].at) p.cross = std::fabs(p.p.x - 60) < 4;
        const auto cut = find_medians(s, {0, 1}, flat, h);
        check("bordes: where people cross it there is nothing", cut.size() == 2 && std::none_of(cut.begin(), cut.end(), [](const MedianRun& q) { return std::any_of(q.at.begin(), q.at.end(), [](const Median& m) { return std::fabs(m.p.x - 60) < 4; }); }));
        for (Place& p : s[1].at) p.cross = false;
        s[1].oneway = false;
        check("bordes: beside a street with two ways there is no median", find_medians(s, {0, 1}, flat, h).empty());
        s[1].oneway = true;
        for (Place& p : s[1].at) p.level = false;
        check("bordes: nor beside one on a bridge", find_medians(s, {0, 1}, flat, h).empty());
        s = {straight({0, 0}, {1, 0}, 120, 5, 9), straight({120, 16}, {-1, 0}, 120, 5, 9), straight({0, 8}, {1, 0}, 120, 1.5, 9)};
        const auto three = find_medians(s, {0, 1, 2}, flat, h);
        check("bordes: a third street between two: never over it", std::none_of(three.begin(), three.end(), [](const MedianRun& q) { return std::fabs(q.at[0].p.y - 8) < 1; }));
    }
    // ---- slopes ----
    {
        Strip s = straight({0, 0}, {1, 0}, 160, 3.5, 3);
        s.oneway = false;
        Lie hill = flat;
        double k = 0.5;
        hill.street = [](V2d p) { return Near{std::fabs(p.y) - 4.5, std::fabs(p.y) - 3.5, 0, true}; };
        hill.hill = [&](V2d p) { return k * (std::max)(0.0, p.y - 4.5); };
        hill.ground = [&](V2d p) {
            const double t = (std::clamp)((p.y - 9.5) / 17.0, 0.0, 1.0);
            return hill.hill(p) * t * t * (3 - 2 * t);
        };
        hill.grows = [](V2d) { return 2; };
        auto v = measure_side(s, false, hill); // (its left: +y)
        shape_side(v);
        const auto& m = v[v.size() / 2];
        check("bordes: a street cut into a hillside has a wall, under 4.5 m", m.high > 0.7 && m.high < 4.5 && m.deep > 3);
        check("bordes: what it holds meets the ground at its back", std::fabs(m.back - hill.ground(m.foot + m.out * m.deep)) < 0.6);
        check("bordes: the wall comes down towards its ends", v.front().high <= 1.01 && v.back().high <= 1.01);
        bool even = true;
        for (std::size_t i = 1; i < v.size(); ++i) even = even && std::fabs(v[i].high - v[i - 1].high) < 0.8;
        check("bordes: its top has no jumps", even);
        auto w = measure_side(s, true, hill);
        shape_side(w);
        check("bordes: none on the flat side", std::all_of(w.begin(), w.end(), [](const Side& q) { return q.high == 0 && !q.guard; }));
        hill.open = [](V2d p, double) { return p.y < 6.5; };
        auto tight = measure_side(s, false, hill);
        shape_side(tight);
        check("bordes: none where a house stands right behind the sidewalk", std::all_of(tight.begin(), tight.end(), [](const Side& q) { return q.high == 0; }));
        hill.open = flat.open;
        k = 0.12;
        auto gentle = measure_side(s, false, hill);
        shape_side(gentle);
        check("bordes: none on a gentle slope", std::all_of(gentle.begin(), gentle.end(), [](const Side& q) { return q.high == 0; }));
        k = -0.5;
        auto down = measure_side(s, false, hill);
        hill.hill = [&](V2d p) { return k * (std::max)(0.0, p.y - 4.5); };
        down = measure_side(s, false, hill);
        shape_side(down);
        check("bordes: a railing where the land falls away", std::count_if(down.begin(), down.end(), [](const Side& q) { return q.guard; }) > 20 && std::all_of(down.begin(), down.end(), [](const Side& q) { return q.high == 0; }));
        k = 0.5;
        o3d::WritableMesh big, fine;
        begin(big), begin(fine);
        Pen a{big, {80, 0}}, b{fine, {80, 0}};
        for (std::size_t i = 0; i < v.size(); ++i) draw_side(a, b, v, i, {}, hill);
        bool off = !big.vertices.empty(), sane = true;
        for (const auto* mesh : {&big, &fine})
            for (const auto& q : mesh->vertices) {
                off = off && q.position[1] > 3.5f; // (the asphalt)
                for (const float f : q.position) sane = sane && std::isfinite(f);
                sane = sane && q.uv[1] >= 0.f && q.uv[1] <= 1.f;
            }
        check("bordes: a slope and its leaves keep off the asphalt", off);
        check("bordes: no wild corners in it", sane);
    }
    // ---- fences ----
    {
        const std::vector<V2d> ring{{0, 0}, {40, 0}, {40, 20}, {0, 20}};
        const auto all = perimeter(ring, 4, [](V2d) { return true; });
        double sum = 0;
        for (const auto& p : all) sum += len(p.b - p.a);
        check("bordes: a fence goes all round", std::fabs(sum - 120) < 1e-6);
        const auto gap = perimeter(ring, 4, [](V2d p) { return len(p - V2d{20, 0}) > 1.2; });
        check("bordes: and is open where one goes in", gap.size() < all.size() && std::none_of(gap.begin(), gap.end(), [](const Piece2& p) { return seg_dist({20, 0}, p.a, p.b) < 0.5; }));
        const auto of = [](std::initializer_list<std::pair<const char*, const char*>> t, double area, bool park = false) {
            Tags g;
            for (const auto& [a, b] : t) g.push_back({a, b});
            return fence_of(g, area, park);
        };
        check("bordes: tennis and basketball behind chain link", of({{"leisure", "pitch"}, {"sport", "tennis"}}, 650).look == Fence::link && of({{"leisure", "pitch"}, {"sport", "basketball"}, {"surface", "asphalt"}}, 420).high == 4.0);
        check("bordes: a football field in a park is open, one of a club has nets behind its goals",
              of({{"leisure", "pitch"}, {"sport", "soccer"}, {"surface", "grass"}}, 6500, true).look == Fence::none && of({{"leisure", "pitch"}, {"sport", "soccer"}}, 3500).ends_only);
        check("bordes: no fence round cricket", of({{"leisure", "pitch"}, {"sport", "cricket"}}, 12000).look == Fence::none);
        check("bordes: a playground low, a school high", of({{"leisure", "playground"}}, 300).high < 1.2 && of({{"amenity", "school"}}, 5000).high > 1.7);
        check("bordes: nothing indoors", of({{"leisure", "pitch"}, {"sport", "tennis"}, {"indoor", "yes"}}, 650).look == Fence::none);
    }
    // ---- what is mapped ----
    {
        const auto of = [](std::initializer_list<std::pair<const char*, const char*>> t, Realm r = Realm::europe) {
            Tags g;
            for (const auto& [a, b] : t) g.push_back({a, b});
            return barrier_of(g, 7, habits_of(r));
        };
        check("bordes: a wall, a hedge, a guard rail as they are mapped", of({{"barrier", "wall"}, {"wall", "brick"}}).skin == sBrick && of({{"barrier", "hedge"}, {"height", "2.2"}}).high == 2.2 && of({{"barrier", "guard_rail"}}).what == Barrier::beam);
        check("bordes: fences by what they are of", of({{"barrier", "fence"}, {"fence_type", "chain_link"}}).what == Barrier::link && of({{"barrier", "fence"}, {"fence_type", "wood"}}).what == Barrier::boards && of({{"barrier", "fence"}, {"material", "metal"}}).what == Barrier::iron);
        check("bordes: the fence that is a field's own outline is a net, 3 m high", [&] {
            const auto k = of({{"barrier", "fence"}, {"leisure", "pitch"}, {"sport", "soccer"}, {"surface", "grass"}}, Realm::southern_cone); // (one in Adrogue)
            return k.what == Barrier::link && k.high == 3.0;
        }());
        check("bordes: a height in feet is not one in metres, nor one of a hundred metres one at all", of({{"barrier", "hedge"}, {"height", "6'"}}).high < 2 && of({{"barrier", "wall"}, {"height", "100"}}).high <= 7);
        check("bordes: nothing for a kerb, a tunnel's wall, one indoors", of({{"barrier", "kerb"}}).what == Barrier::none && of({{"barrier", "wall"}, {"layer", "-1"}}).what == Barrier::none && of({{"barrier", "fence"}, {"indoor", "yes"}}).what == Barrier::none);
        int boards[2]{};
        for (unsigned i = 0; i < 400; ++i) boards[0] += barrier_of({{"barrier", "fence"}}, i * 977, habits_of(Realm::britain)).what == Barrier::boards, boards[1] += barrier_of({{"barrier", "fence"}}, i * 977, habits_of(Realm::europe)).what == Barrier::boards;
        check("bordes: a fence nobody says more of is mostly wood in Britain, seldom elsewhere", boards[0] > 220 && boards[1] < 80);
        check("bordes: a gate is open for a car, a kissing gate for one on foot, a bollard not at all", way_through({{"barrier", "gate"}}) > 3 && way_through({{"barrier", "kissing_gate"}}) < 2 && way_through({{"barrier", "bollard"}}) == 0);
        const auto line = perimeter({{0, 0}, {30, 0}, {30, 10}}, 4, [](V2d p) { return len(p - V2d{15, 0}) > 1.7; }, false);
        double sum = 0;
        for (const auto& p : line) sum += len(p.b - p.a);
        check("bordes: a mapped line is not closed, and is open at its gate", sum > 30 && sum < 37 && std::none_of(line.begin(), line.end(), [](const Piece2& p) { return seg_dist({15, 0}, p.a, p.b) < 0.5; }));
        o3d::WritableMesh big, fine;
        begin(big), begin(fine);
        Pen a{big, {0, 0}}, b{fine, {0, 0}};
        bool all = true;
        for (const char* w : {"wall", "retaining_wall", "hedge", "fence", "guard_rail"}) {
            const std::size_t had = big.triangles.size() + fine.triangles.size();
            auto k = of({{"barrier", w}});
            if (k.high <= 0) k.high = 1;
            draw_barrier(a, b, k, {0, 0}, {4, 0}, 0, 0, {0, 1}, 0, 3, 3);
            all = all && big.triangles.size() + fine.triangles.size() > had;
        }
        check("bordes: each of them is drawn", all);
    }
    // ---- stairs ----
    {
        std::vector<double> g;
        for (int i = 0; i <= 40; ++i) g.push_back(0.25 * i * 0.5 + (i > 14 && i < 24 ? 0.12 : 0));
        Flight f;
        const bool ok = plan_flight(g, 0.5, 0, f);
        bool rising = ok, deep = ok;
        for (std::size_t i = 0; i < f.treads.size(); ++i) {
            deep = deep && f.treads[i].s1 - f.treads[i].s0 > 0.11;
            if (i) rising = rising && std::fabs(f.treads[i].z - f.treads[i - 1].z - f.rise) < 1e-6 && f.treads[i].s0 >= f.treads[i - 1].s0;
        }
        check("bordes: 5 m up in 20 m: some 31 even steps", ok && f.treads.size() == 31 && std::fabs(f.rise - 5.0 / 31) < 1e-6);
        check("bordes: each higher than the last, none too narrow for a foot", rising && deep);
        check("bordes: the last one is the top", ok && std::fabs(f.treads.back().z - 5.0) < 1e-6 && f.treads.back().s1 > 19.9);
        check("bordes: as many as the map counts, where that can be", plan_flight(g, 0.5, 28, f) && f.treads.size() == 28 && plan_flight(g, 0.5, 200, f) && f.treads.size() == 31);
        check("bordes: no stairs on the level, none up a cliff", !plan_flight({0, 0, 0.1, 0.1}, 0.5, 0, f) && !plan_flight({0, 1, 2, 3}, 0.5, 0, f));
        std::vector<double> over;
        for (int i = 0; i <= 40; ++i) over.push_back(i < 20 ? 0.2 * i : 0.2 * (40 - i));
        const auto c = climbs(over);
        check("bordes: over a rise: two flights", c.size() == 2 && c[0].first == 0 && c[0].second == 20 && c[1].second == 40);
        o3d::WritableMesh m;
        begin(m);
        Pen q{m, {0, 0}};
        Way w;
        w.p = {{0, 0}, {0, 20}}, w.wide = 2;
        Lie lie = flat;
        lie.ground = [](V2d p) { return 0.25 * p.y; };
        plan_flight(g, 0.5, 0, f);
        draw_flight(q, q, w, f, lie);
        float x = 0;
        for (const auto& v : m.vertices) x = (std::max)(x, std::fabs(v.position[0]));
        check("bordes: a flight is as wide as it was told, with its two walls", x > 1.2f && x < 1.35f);
        int up = 0, front = 0; // (a face the wrong way round is not seen at all)
        for (const auto& t : m.triangles) {
            const auto &a = m.vertices[t.i0].position, &b = m.vertices[t.i1].position, &c = m.vertices[t.i2].position;
            if (std::fabs(a[0]) > 1.01 || std::fabs(b[0]) > 1.01 || std::fabs(c[0]) > 1.01) continue;
            const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            up += u[0] * v[1] - u[1] * v[0] > 1e-6 && std::fabs(u[2]) + std::fabs(v[2]) < 1e-4, front += u[2] * v[0] - u[0] * v[2] < -1e-6 && std::fabs(u[1]) + std::fabs(v[1]) < 1e-4;
        }
        check("bordes: its treads are seen from above, its risers from below", up >= 2 * static_cast<int>(f.treads.size()) && front >= 2 * static_cast<int>(f.treads.size()));
    }
    // ---- the file ----
    {
        const fs::path dir = fs::temp_directory_path() / "feditor_bordes_prueba";
        std::error_code ec;
        fs::remove_all(dir, ec);
        o3d::WritableMesh big, fine;
        begin(big), begin(fine);
        Pen a{big, {0, 0}}, b{fine, {0, 0}};
        wall(a, {-40, 0}, {40, 0}, 0, 0, 2.2, 2.2, 0.2, sCream, 0.4, true, 0);
        fence(b, {-40, 3}, {40, 3}, 0, 0, rIron, 1.0, 0, true);
        check("bordes: its object is written", write(dir, "bordes_1_2_3_4", big, fine, 170));
        const auto sc = sco::load_sco(dir / "bordes_1_2_3_4.sco");
        check("bordes: and read back, at a height of its own, in two distances", sc && sco::skip_terrain_add(*sc) && fs::exists(dir / "model" / "bordes_1_2_3_4_c.o3d") && fs::exists(dir / "texture" / kSheetTexture));
        std::ifstream in(dir / "bordes_1_2_3_4.sco");
        std::stringstream text;
        text << in.rdbuf();
        check("bordes: nothing in it stops a bus", text.str().find("[nocollision]") != std::string::npos && text.str().find("[collision_mesh]") == std::string::npos);
        check("bordes: only what is thin has its own distance", write(dir, "bordes_b", {}, fine, 170) && fs::exists(dir / "model" / "bordes_nada.o3d") && !write(dir, "bordes_c", {}, {}, 170));
        fs::remove_all(dir, ec);
    }
    check("bordes: the same number every time", mix(12345, 6) == mix(12345, 6) && mix(12345, 6) != mix(12345, 7) && part(9, 1) >= 0 && part(9, 1) < 1);
}
