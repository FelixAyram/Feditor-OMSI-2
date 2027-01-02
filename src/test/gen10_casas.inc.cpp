// Where houses stand (1.50). Included by route_map_gen_test.cpp's self_test.
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

#include "routegen/city_look.hpp"
#include "routegen/decor_shapes.hpp"
#include "routegen/house_ground.hpp"

static void checks_casas(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    // a street 7 m wide along x: a wall that comes 1 m into it, one on its kerb, one right across, one past its end
    const auto deep = [](V2d a, V2d b) { return ground::into(a, b, {0, 0}, {1, 0}, 3.5, 2.0); };
    check("houses: a wall a metre into the street is seen", std::fabs(deep({-5, 2.5}, {5, 2.5}) - 1.0) < 0.01);
    check("houses: one that only reaches it with a corner too", deep({1, 9}, {1, 2.0}) > 1.4);
    check("houses: one on the kerb is not in it", deep({-5, 3.5}, {5, 3.5}) <= 0);
    check("houses: one across it is in its middle", deep({0, -8}, {0, 8}) > 3.2);
    check("houses: nor one past the end of what the point stands for", deep({4, -8}, {4, 8}) <= 0);
    check("houses: none in a bus station's yard", ground::open_ground({{"amenity", "bus_station"}}) && ground::open_ground({{"landuse", "construction"}}));
    check("houses: its own building is one", !ground::open_ground({{"amenity", "bus_station"}, {"building", "yes"}}) && !ground::open_ground({{"landuse", "residential"}}));

    // a block around its courtyard: two halves, what is built whole and the yard open
    const std::vector<V2d> block{{0, 0}, {60, 0}, {60, 40}, {0, 40}}, yard{{12, 12}, {48, 12}, {48, 28}, {12, 28}};
    const auto sum = [](const std::vector<std::vector<V2d>>& v) {
        double a = 0;
        for (const auto& r : v) a += ground::signed_area(r);
        return a;
    };
    const auto in = [](const std::vector<std::vector<V2d>>& v, V2d p) {
        int n = 0;
        for (const auto& r : v) n += ground::ring_holds(r, p);
        return n;
    };
    const auto halves = ground::around_courts(block, {yard});
    check("houses: a block around its courtyard, in two halves", halves.size() == 2 && std::fabs(sum(halves) - (2400 - 576)) < 1);
    bool open = true, built = true;
    for (double x = 1.3; x < 60; x += 2.1)
        for (double y = 1.1; y < 40; y += 2.3) {
            const bool court = x > 12 && x < 48 && y > 12 && y < 28;
            (court ? open : built) &= in(halves, {x, y}) == (court ? 0 : 1);
        }
    check("houses: the courtyard stays open", open);
    check("houses: and all around it is built, once", built);
    auto back = yard;
    std::reverse(back.begin(), back.end());
    check("houses: whichever way round it is drawn", std::fabs(sum(ground::around_courts({block.rbegin(), block.rend()}, {back})) - (2400 - 576)) < 1);
    const auto both = ground::around_courts(block, {{{6, 10}, {24, 10}, {24, 30}, {6, 30}}, {{34, 10}, {54, 10}, {54, 30}, {34, 30}}});
    check("houses: with two courtyards too", std::fabs(sum(both) - (2400 - 360 - 400)) < 1 && in(both, {15, 20}) == 0 && in(both, {44, 20}) == 0 && in(both, {29, 20}) == 1);
    check("houses: a light shaft is built over", ground::around_courts(block, {{{20, 20}, {23, 20}, {23, 23}, {20, 23}}}).size() == 1);

    // a shop with one wing 1.5 m in the street: the wing goes back to the kerb, the rest stays
    const std::vector<V2d> shop{{0, 2}, {10, 2}, {10, 5}, {30, 5}, {30, 25}, {0, 25}};
    std::vector<ground::Strip> lane;
    for (double x = -10; x <= 40; x += 4) lane.push_back({{x, 0}, {1, 0}, 3.5, 2.5});
    const auto cut = ground::bitten(shop, lane);
    double low = 99;
    for (const V2d q : cut) low = (std::min)(low, q.y);
    check("houses: a wing in the street goes back to the kerb", std::fabs(low - 3.6) < 0.01);
    check("houses: and the rest of the building stays", std::fabs(ground::signed_area(cut) - (ground::signed_area(shop) - 16)) < 1.0 && cut.size() <= 8);
    check("houses: one clear of the street stays as it is", ground::bitten(block, {{{0, -9}, {1, 0}, 3.5, 2.5}}).size() == block.size());
    // a bus station's platforms: told from a railway's, and the shape one drawn as a line has
    check("platforms: a bus station's, no railway's", ground::bus_platform({{"highway", "platform"}}) && ground::bus_platform({{"public_transport", "platform"}, {"bus", "yes"}}) &&
                                                          !ground::bus_platform({{"public_transport", "platform"}, {"railway", "platform"}}) && !ground::bus_platform({{"public_transport", "platform"}, {"train", "yes"}}) &&
                                                          !ground::bus_platform({{"highway", "platform"}, {"tram", "yes"}}) && !ground::bus_platform({{"highway", "service"}}) && !ground::bus_platform({{"highway", "platform"}, {"covered", "yes"}, {"building", "yes"}}));
    const std::vector<V2d> line{{0, 0}, {20, 0}}, saw{{0, 0}, {12, 0}, {12, 3}, {6, 5}, {6, 3}, {0, 5}};
    check("platforms: a line is 2.5 m wide", std::fabs(ground::platform_in({10, 1}, line, false) - 0.25) < 1e-6 && ground::platform_in({10, 2}, line, false) < 0 && ground::platform_in({22, 0}, line, false) < 0);
    check("platforms: a sawtooth keeps its teeth", ground::platform_in({1, 4}, saw, true) > 0 && ground::platform_in({5.5, 4.5}, saw, true) < 0 && ground::platform_in({6.5, 4}, saw, true) > 0);
    // a power station's cooling tower: as wide and as high as it is mapped, narrowest above its middle, wider again at the mouth
    decor::Mark k;
    k.kind = "cooling", k.high = 120, k.size = 90, k.size2 = 65;
    omsi::o3d::WritableMesh m;
    decor::draw(m, k, {0, 0, 0}, {0, 1});
    double high = 0;
    std::map<int, double> wide; // by tenths of its height
    for (const auto& v : m.vertices) {
        const double z = static_cast<double>(v.position[2]), r = std::hypot(static_cast<double>(v.position[0]), static_cast<double>(v.position[1]));
        high = (std::max)(high, z);
        if (z >= 0) wide[static_cast<int>(std::lround(z / 12))] = (std::max)(wide[static_cast<int>(std::lround(z / 12))], r);
    }
    check("cooling tower: as high and wide as it is mapped", std::fabs(high - 120) < 0.6 && std::fabs(wide[1] - 43) < 4 && std::fabs(wide[10] - 29.25) < 1);
    check("cooling tower: a waist, no straight pipe", wide[8] < 0.65 * wide[1] && wide[8] < wide[10] && wide[5] < wide[2] && wide[5] > wide[8]);
    check("cooling tower: known by either tag, no other tower is one", decor::cooling_tower({{"man_made", "tower"}, {"tower:type", "cooling"}}) && decor::cooling_tower({{"man_made", "cooling_tower"}}) &&
                                                                          !decor::cooling_tower({{"man_made", "tower"}, {"tower:type", "communication"}}));
    // Hungary has a look of its own
    const auto& hu = look_of("HU", 48.10, 20.78);
    check("Hungary: its own fronts and the yellow of its plaster", hu.id == "hungary" && (look_dir(all_looks()[static_cast<std::size_t>(look_index("poland"))]).empty() || fronts_of(hu).size() > 40) && // (the tests may run without the pictures)
                                                                       !hu.walls.empty() && hu.walls[0].r > hu.walls[0].b + 60);
}
