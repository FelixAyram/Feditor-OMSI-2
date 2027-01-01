// Roofs, what stands on them, and the balconies of tall buildings (rooftop.hpp, house_shapes.hpp). Part of the self test.
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "routegen/fronts.hpp"
#include "routegen/house_shapes.hpp"
#include "routegen/rooftop.hpp"

static void checks_azoteas(const std::function<void(const char*, bool)>& check) {
    using namespace omsi;
    using namespace omsi::routegen;
    using Said = std::map<std::string, std::string>;
    const auto read = [](Said t) {
        return [t = std::move(t)](const char* k) -> const std::string& {
            static const std::string none;
            const auto it = t.find(k);
            return it == t.end() ? none : it->second;
        };
    };
    const auto rect = [](double w, double d) { return std::vector<V2d>{{0, 0}, {w, 0}, {w, d}, {0, d}}; };
    const auto edge = [](const std::vector<V2d>& p, V2d q) { // how far inside the outline (negative: outside)
        bool in = false;
        double best = 1e9;
        for (std::size_t k = 0, i = p.size() - 1; k < p.size(); i = k++) {
            if ((p[k].y > q.y) != (p[i].y > q.y) && q.x < (p[i].x - p[k].x) * (q.y - p[k].y) / (p[i].y - p[k].y) + p[k].x) in = !in;
            best = (std::min)(best, seg_dist(q, p[i], p[k]));
        }
        return in ? best : -best;
    };
    const auto things = [&](const std::vector<V2d>& ring, int floors, char use, unsigned seed, const CityLook& l) {
        RoofAsk q;
        q.ring = ring, q.floors = floors, q.use = use, q.seed = seed, q.ac = l.ac, q.tank = l.tank, q.habits = habits_of(l);
        double area = 0;
        for (std::size_t i = 0; i < ring.size(); ++i) area += cross(ring[i], ring[(i + 1) % ring.size()]) * 0.5;
        q.most = roof_budget(area, floors, 5);
        return q;
    };
    const auto corners = [](const RoofThing& t) {
        const V2d v = right_of(t.u), a = t.u * (t.w * 0.5), b = v * (t.d * 0.5);
        return std::vector<V2d>{t.c + a + b, t.c + a - b, t.c - a + b, t.c - a - b};
    };

    { // what the map says of a roof
        check("roof: flat is flat", roof_told(read({{"roof:shape", "flat"}, {"roof:height", "2"}})).shape == RoofTold::flat);
        const RoofTold g = roof_told(read({{"roof:shape", "gabled"}, {"roof:height", "3,5 m"}, {"roof:orientation", "across"}}));
        check("roof: a gable with its height", g.shape == RoofTold::gable && std::fabs(g.height - 3.5f) < 1e-4f && g.across == 1);
        const RoofTold s = roof_told(read({{"roof:shape", "half_hipped"}, {"roof:levels", "2"}, {"roof:direction", "SE"}}));
        check("roof: levels and a point of the compass", s.shape == RoofTold::half_hip && std::fabs(s.height - 5.4f) < 1e-4f && s.direction == 135.f);
        check("roof: nothing said", roof_told(read({})).shape == RoofTold::unknown && roof_told(read({{"roof:shape", "many"}})).shape == RoofTold::unknown);
        RoofTold t = g;
        t.height = 3;
        check("roof: the height goes up to its top", eaves_of(9, 2, t) == 6 && eaves_of(9, 0, RoofTold{}) == 9);
        check("roof: never lower than its storeys", eaves_of(9, 3, t) == 7.5 && eaves_of(6, 3, t) == 6 && eaves_of(0, 2, t) == 0);
        check("use: by its tags", use_of(read({{"building", "apartments"}})) == 'a' && use_of(read({{"building", "yes"}, {"overture", "commercial"}})) == 'o' && use_of(read({{"building", "yes"}, {"tourism", "hotel"}})) == 'h' &&
                                      use_of(read({{"building", "supermarket"}})) == 's' && use_of(read({{"building", "church"}})) == 'x' && use_of(read({{"building", "yes"}, {"overture", "yes"}})) == 0);
    }
    { // the roof it gets
        CityLook l;
        l.id = "germany", l.pitched = 1, l.slope = 42, l.storeys_lo = 2, l.storeys_hi = 3;
        House h;
        h.poly = rect(11, 8), h.floors = 2, h.height = 6, h.kind = Built::house, h.sides = {Wall::front, Wall::back, Wall::back, Wall::back};
        bool flat = true, gable = true, hip = true, as_high = true, chance_ = false;
        for (unsigned i = 0; i < 100; ++i) {
            House a = h, b = h, c = h, d = h;
            a.seed = b.seed = c.seed = d.seed = i * 7919;
            a.told.shape = RoofTold::flat, b.told.shape = RoofTold::gable, b.told.height = 2.5f, c.told.shape = RoofTold::hip;
            const HouseShape sb = plan_shape(b, l);
            flat &= plan_shape(a, l).roof == HouseShape::flat && !a.gable, gable &= sb.roof == HouseShape::gable && !sb.across, hip &= plan_shape(c, l).roof == HouseShape::hip;
            as_high &= std::fabs(sb.rise - 2.5f) < 0.02f;
            chance_ |= plan_shape(d, l).roof != HouseShape::flat;
        }
        check("roof: a mapped flat one stays flat", flat && chance_);
        check("roof: a mapped gable is never a hip, nor the other way", gable && hip);
        check("roof: as high as the map says", as_high);
        { // the storeys the map counts stand under its mansard
            House a = h;
            a.floors = 4, a.height = 12.4, a.seed = 11, a.kind = Built::flats, a.poly = rect(14, 12), a.told.shape = RoofTold::mansard;
            const HouseShape s = plan_shape(a, l);
            check("roof: a mapped mansard takes no storey away", s.roof == HouseShape::mansard && a.floors == 4 && std::fabs(a.height - 12.4) < 1e-6);
        }
        // the lowest and the highest places of what add_shape() makes of it
        const auto ends = [&](RoofTold t, double w, double d) {
            House a = h;
            a.poly = rect(w, d), a.told = t, a.seed = 5;
            const HouseShape s = plan_shape(a, l);
            o3d::WritableMesh m;
            Around none;
            none.fittings = false;
            CityLook bare = l;
            bare.chimneys = 0, bare.balcony = 0;
            add_shape(m, a, bare, s, none);
            std::pair<V2d, V2d> o{{1e9, 1e9}, {1e9, 1e9}};
            double lo = 1e9, hi = -1e9;
            for (const auto& v : m.vertices) {
                const V2d p{v.position[0], v.position[1]};
                if (v.normal[2] < 0.3f || edge(a.poly, p) < -0.01) continue; // (the covering, without its eaves)
                if (v.position[2] < lo - 0.01) lo = v.position[2], o.first = p;
                if (v.position[2] > hi + 0.01) hi = v.position[2], o.second = p;
            }
            return o;
        };
        RoofTold t;
        t.shape = RoofTold::skillion, t.direction = 90;
        const auto east = ends(t, 10, 8);
        check("roof: a lean-to falls to where the map says", east.first.x > 9.9 && east.second.x < 0.1);
        t = {}, t.shape = RoofTold::pyramid;
        const auto top = ends(t, 10, 10).second;
        check("roof: a pyramid's top is over its middle", std::fabs(top.x - 5) < 0.01 && std::fabs(top.y - 5) < 0.01);
    }
    { // what stands on a flat roof
        bool in = true, few = true, apart = true, same = true, hut = true, never = true;
        const std::vector<V2d> block = rect(20, 15), ell{{0, 0}, {40, 0}, {40, 13}, {13, 13}, {13, 34}, {0, 34}};
        for (const CityLook& l : all_looks())
            for (unsigned i = 0; i < 60; ++i)
                for (const auto& ring : {block, ell}) {
                    const RoofAsk q = things(ring, 8, i % 3 ? 'a' : i % 2 ? 'o' : '\0', i * 104729 + 3, l);
                    const auto v = plan_rooftop(q);
                    int n = 0;
                    for (const auto& a : v) {
                        n += triangles_of(a);
                        const bool on = a.z > 1.5; // (on a hut)
                        for (const V2d p : corners(a)) in &= edge(ring, p) > 0.6 || on;
                        in &= edge(ring, a.c) > 0.8;
                        for (const auto& b : v)
                            if (&a != &b && !on && b.z < 1.5 && (a.kind == RoofThing::hut || a.kind == RoofThing::solar) && (b.kind == RoofThing::plant || b.kind == RoofThing::vent || b.kind == RoofThing::dome)) apart &= len(a.c - b.c) > 0.9;
                    }
                    few &= n <= q.most && (ring.size() > 4 || n <= 90);
                    hut &= std::any_of(v.begin(), v.end(), [](const RoofThing& t) { return t.kind == RoofThing::hut; });
                    const auto w = plan_rooftop(q);
                    same &= w.size() == v.size() && std::equal(v.begin(), v.end(), w.begin(), [](const RoofThing& a, const RoofThing& b) { return a.kind == b.kind && a.c.x == b.c.x && a.c.y == b.c.y; });
                    RoofAsk half = q;
                    half.taken = [](V2d p) { return p.x < 10; };
                    for (const auto& a : plan_rooftop(half)) never &= a.c.x > 10;
                }
        check("rooftop: inside the outline", in);
        check("rooftop: no more triangles than it may take, 90 on a block of 300 m2", few);
        check("rooftop: nothing in another thing", apart);
        check("rooftop: a hut over the stairs of 8 storeys", hut);
        check("rooftop: the same every time", same);
        check("rooftop: nothing where a tower stands", never);
        const CityLook& l = all_looks()[static_cast<std::size_t>(look_index("germany"))];
        check("rooftop: a small roof, a church: empty", plan_rooftop(things(rect(7, 8), 6, 'a', 1, l)).empty() && plan_rooftop(things(block, 8, 'x', 1, l)).empty());
        RoofAsk q = things(rect(40, 18), 5, 'a', 9, l);
        const auto grass = [&] {
            const auto v = plan_rooftop(q);
            return std::count_if(v.begin(), v.end(), [](const RoofThing& t) { return t.kind == RoofThing::lawn; });
        };
        q.green = [](V2d) { return true; };
        const bool all = grass() == 1;
        q.green = [](V2d p) { return p.x < 4; };
        check("rooftop: a garden only where the aerial is green", all && grass() == 0);
        bool sun = true;
        int panels = 0;
        for (unsigned i = 0; i < 200; ++i)
            for (const double lat : {50.0, -34.0}) {
                RoofAsk s = things(rect(40, 18), 5, 'o', i, l);
                s.lat = lat;
                for (const auto& t : plan_rooftop(s))
                    if (t.kind == RoofThing::solar) ++panels, sun &= right_of(t.u).y * lat < 0;
            }
        check("rooftop: panels look to the equator", sun && panels > 20);
        const CityLook &ba = all_looks()[static_cast<std::size_t>(look_index("ba"))], &solano = all_looks()[static_cast<std::size_t>(look_index("ba_9dejulio"))];
        const auto tanks = [&](const CityLook& c, RoofThing::Kind k) {
            int n = 0;
            for (unsigned i = 0; i < 40; ++i)
                for (const auto& t : plan_rooftop(things(block, 9, 'a', i, c))) n += t.kind == k;
            return n;
        };
        check("rooftop: the tanks of the place", tanks(ba, RoofThing::drum) >= 40 && tanks(ba, RoofThing::cube) == 0 && tanks(solano, RoofThing::cube) >= 40 && tanks(l, RoofThing::drum) + tanks(l, RoofThing::cube) == 0);
    }
    { // drawn: as many triangles as counted, over the roof
        CityLook l = all_looks()[static_cast<std::size_t>(look_index("ba"))];
        bool counted = true, over = true, none = true;
        for (unsigned i = 0; i < 60; ++i) {
            House h;
            h.poly = rect(36, 24), h.floors = 1, h.height = 6, h.seed = i * 31 + 1, h.use = i % 2 ? 's' : 'o', h.city = 0;
            const HouseShape s = plan_shape(h, l);
            o3d::WritableMesh m;
            Around a;
            int want = 24; // (its parapet)
            for (const auto& t : plan_rooftop(things(h.poly, 1, h.use, h.seed, l))) want += triangles_of(t);
            counted &= add_shape(m, h, l, s, a) == want;
            for (const auto& v : m.vertices) over &= v.position[2] > 5.99f;
            o3d::WritableMesh bare;
            a.fittings = false;
            none &= add_shape(bare, h, l, s, a) == 0;
        }
        check("rooftop: as many triangles as counted", counted);
        check("rooftop: all of it over the roof", over);
        check("rooftop: none where no adornments are wanted", none);
    }
    { // columns of balconies
        bool in = true, order = true, even = true;
        for (double l = 4.6; l < 90; l += 1.7)
            for (const Balconies how : {Balconies::single, Balconies::pairs, Balconies::along})
                for (unsigned i = 0; i < 12; ++i) {
                    const auto v = balcony_rows(l, how, i * 977);
                    in &= !v.empty();
                    for (std::size_t k = 0; k < v.size(); ++k) in &= v[k].s0 > 0 && v[k].s1 < l && v[k].s1 - v[k].s0 > 2, order &= k == 0 || v[k].s0 > v[k - 1].s1;
                    if (how == Balconies::along && bays_of(l) >= 3) even &= v.size() == 1 && std::fabs(v[0].s0 - (l - v[0].s1)) < 1e-6;
                }
        check("balconies: on their wall, one beside the other", in && order && even);
        check("budget: by its size, 500 at most", trim_budget(2, 60) == 150 && trim_budget(8, 70) == 246 && trim_budget(12, 148) == 454 && trim_budget(40, 300) == 500 && roof_budget(300, 8, 5) == 90 && roof_budget(300, 2, 200) == 0);

        bool low = true, few = true, walls = true, dry = true;
        int with = 0;
        for (unsigned i = 0; i < 80; ++i) {
            CityLook l;
            l.id = "italy", l.balcony = 1, l.ac = i % 2 ? 0.9f : 0.f;
            House h;
            h.poly = rect(30, 14), h.floors = 20, h.height = 60.4, h.kind = Built::drawn, h.use = 'a', h.seed = i * 7919 + 1;
            h.sides = {Wall::front, i % 3 ? Wall::party : Wall::back, Wall::back, Wall::party};
            Around a;
            a.street = [](V2d p) { return Around::Street{p.y < 1 ? p.y : 1e9, 3.0, 0.3, true}; }; // (on the sidewalk's edge, that 3 m wide)
            CityLook flat = l;
            const HouseShape s = plan_shape(h, flat);
            o3d::WritableMesh m;
            const int n = add_shape(m, h, l, s, a);
            few &= n <= 500 + 24 + roof_budget(420, 20, 0);
            int out = 0;
            for (const auto& v : m.vertices) {
                const V2d p{v.position[0], v.position[1]};
                const double e = edge(h.poly, p);
                if (v.position[2] < 0.35f) continue; // (a drive over the sidewalk)
                if (e < -0.32) ++out, low &= p.y > 0 || v.position[2] > 0.3f + 2.6f, low &= p.y > -2.01; // (over the heads, a metre from the kerb)
                walls &= e > -0.32 || h.sides[3] != Wall::party || p.x > -0.05;
            }
            with += out > 40;
            Around sealed = a;
            sealed.taken = [](V2d) { return true; }; // (neighbours all round)
            o3d::WritableMesh none;
            add_shape(none, h, l, s, sealed);
            for (const auto& v : none.vertices) dry &= edge(h.poly, V2d{v.position[0], v.position[1]}) > -0.32; // (a cornice stands out less)
        }
        check("tall: over the heads on the sidewalk, short of the kerb", low);
        check("tall: within its budget", few);
        check("tall: nothing out of a wall to a neighbour", walls);
        check("tall: nothing where something stands", dry);
        check("tall: most flats of a place with balconies have them", with > 60);
        check("tall: units as the picture has them", has_unit(true, 1) && has_unit(true, 6) && has_unit(false, 0) && !has_unit(false, 1) && !has_unit(false, 6) && has_unit(false, 7));
    }
}
