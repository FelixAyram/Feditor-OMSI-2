// Tests of what is up in the air: the railways' heights over their bridges (routegen/rail_decks.hpp), the piers under all of
// it (routegen/bents.hpp). Called from route_map_gen_test.cpp's self_test.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/bents.hpp"
#include "routegen/rail_decks.hpp"

static void checks_vias(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    { // a deck's height
        const auto track = [](int n, double step, const std::function<double(double)>& ground, const std::function<int(double)>& deck, const std::function<double(double)>& over = {}) {
            std::vector<DeckPoint> v;
            for (int i = 0; i <= n; ++i) v.push_back({ground(i * step), over ? over(i * step) : -1e9, deck(i * step)});
            return v;
        };
        const auto rails = [](const DeckProfile& p) {
            std::vector<double> z;
            for (std::size_t i = 0; i < p.z.size(); ++i) z.push_back(p.z[i] + p.lift[i]);
            return z;
        };
        const auto steepest = [](const std::vector<double>& z, double step) {
            double m = 0;
            for (std::size_t i = 1; i < z.size(); ++i) m = (std::max)(m, std::fabs(z[i] - z[i - 1]) / step);
            return m;
        };
        const auto in = [](double s, double a, double b) { return s >= a && s <= b; };
        { // a valley 20 m deep and 300 m wide
            const auto z = rails(deck_profile(track(200, 5, [&](double s) { return in(s, 350, 650) ? 80.0 : 100.0; }, [&](double s) { return in(s, 350, 650) ? 1 : 0; }), 5));
            double off = 0;
            for (const double q : z) off = (std::max)(off, std::fabs(q - 100));
            check("tracks: a bridge goes straight over its valley", off < 0.2);
        }
        { // banks at 100 and 106 m, the ground leaning down to the river on its last 25 m
            const auto z = rails(deck_profile(track(200, 5, [&](double s) { return s < 300 ? 100.0 : s < 325 ? 100 - (s - 300) * 0.2 : s > 725 ? 106.0 : s > 700 ? 106 - (725 - s) * 0.2 : 70.0; }, [&](double s) { return in(s, 325, 700) ? 2 : 0; }), 5));
            double least = 1e9;
            for (std::size_t i = 65; i <= 140; ++i) least = (std::min)(least, z[i] - (100 + 6 * (i * 5.0 - 325) / 375));
            check("tracks: from bank to bank, though the heights lean to the river", least > -1.5 && steepest(z, 5) < 0.03);
        }
        { // a kilometre of viaduct over flat ground, a street in the middle
            const auto v = track(300, 5, [](double) { return 30.0; }, [&](double s) { return in(s, 250, 1250) ? 3 : 0; }, [&](double s) { return in(s, 740, 760) ? 35.9 : -1e9; });
            const auto p = deck_profile(v, 5, 0.04);
            const auto z = rails(p);
            double least = 1e9;
            for (int i = 0; i <= 300; ++i)
                if (in(i * 5, 250 + 160, 1250 - 160)) least = (std::min)(least, z[static_cast<std::size_t>(i)] - 30);
            check("tracks: a viaduct stays up between its streets", least >= 6.0 - 1e-6 && z[150] >= 35.9);
            check("tracks: and goes up to there as a train can", steepest(z, 5) < 0.05 && std::fabs(z[0] - 30) < 1e-6 && std::fabs(z[300] - 30) < 1e-6);
            const auto q = deck_profile(v, 5, 0.04, {std::nan(""), std::nan("")});
            check("tracks: the same twice", q.z == p.z && q.lift == p.lift);
        }
        { // the street under a short bridge; one with a layer and no bridge is not lifted by itself
            const auto z = rails(deck_profile(track(200, 5, [](double) { return 30.0; }, [&](double s) { return in(s, 490, 510) ? 2 : 0; }, [&](double s) { return in(s, 490, 510) ? 35.9 : -1e9; }), 5));
            check("tracks: over a street with its headroom", z[98] >= 35.9 - 1e-9 && z[100] >= 35.9 - 1e-9 && z[102] >= 35.9 - 1e-9 && z[100] < 36.6 && steepest(z, 5) < 0.036 && std::fabs(z[20] - 30) < 1e-6);
            const auto a = rails(deck_profile(track(200, 5, [](double) { return 30.0; }, [&](double s) { return in(s, 400, 600) ? 2 : 0; }, [&](double s) { return in(s, 420, 580) ? 35.9 : -1e9; }), 5));
            check("tracks: higher where a street runs along under them, for the frames", a[100] >= 35.9 + kFrameHigh - 1e-9 && a[84] >= 35.9 - 1e-9);
            const auto l = deck_profile(track(200, 5, [](double) { return 30.0; }, [&](double s) { return in(s, 200, 800) ? 1 : 0; }), 5);
            check("tracks: a layer alone does not lift them", *std::max_element(l.lift.begin(), l.lift.end()) < 1e-9);
            const auto s = rails(deck_profile(track(200, 5, [&](double q) { return in(q, 495, 505) ? 28.5 : 30.0; }, [&](double q) { return in(q, 490, 510) ? 2 : 0; }), 5));
            check("tracks: level over a stream", std::fabs(s[100] - 30) < 0.3 && std::fabs(s[96] - 30) < 0.3);
        }
        { // it ends up there, on another one that goes on at 96 m; and with nothing known of what goes on
            const auto v = track(100, 5, [&](double s) { return s < 300 ? 100.0 : 60.0; }, [&](double s) { return s >= 300 ? 2 : 0; });
            check("tracks: a branch meets the bridge it ends on", std::fabs(rails(deck_profile(v, 5, 0.025, {std::nan(""), 96.0})).back() - 96) < 1.2 && std::fabs(rails(deck_profile(v, 5)).back() - 100) < 1.0);
            const auto far_ = rails(deck_profile(track(1000, 5, [&](double s) { return in(s, 500, 4500) ? 20.0 : 50.0; }, [&](double s) { return in(s, 500, 4500) ? 2 : 0; }), 5));
            check("tracks: a line of kilometres comes down to its city", far_[500] < 35 && far_[500] >= 26 && steepest(far_, 5) < 0.03);
        }
    }
    { // three tracks side by side, a street along under the first one only; a fourth on its own viaduct 30 m off
        std::vector<DeckRun> v(4);
        for (std::size_t k = 0; k < 4; ++k)
            for (int i = 0; i <= 200; ++i) {
                const double x = k < 3 ? k * 4.2 : 38;
                v[k].p.push_back({x, i * 5.0});
                v[k].at.push_back({30.0, k == 0 && i > 60 && i < 140 ? 35.9 : -1e9, i > 40 && i < 160 ? 1 : 0});
            }
        level_decks(v);
        double off = 0, far_ = 0;
        const auto z = [&](std::size_t k, std::size_t i) { return v[k].is.z[i] + v[k].is.lift[i]; };
        for (std::size_t i = 45; i < 156; ++i) off = (std::max)({off, std::fabs(z(0, i) - z(1, i)), std::fabs(z(1, i) - z(2, i))}), far_ = (std::max)(far_, z(3, i));
        check("tracks: decks that touch are as high as each other", off < 0.35 && z(2, 100) > 37.5 && z(2, 100) < 38.3 && far_ == 30);
    }
    { // the edges with a parapet
        const auto axis = [](double x, double z = 10, double turn = 0) {
            std::vector<DeckAxis> v;
            for (int i = 0; i <= 10; ++i) v.push_back({{x + turn * i * 4, i * 4.0}, norm(V2d{turn, 1}), z, kRimOut});
            return v;
        };
        check("rims: two tracks side by side, each has its outer one", free_sides(axis(0), axis(4.2)) == 1 && free_sides(axis(4.2), axis(0)) == 2);
        check("rims: one alone has both", free_sides(axis(0), {}) == 3 && free_sides(axis(0), axis(9)) == 3 && free_sides(axis(0), axis(4.2, 16)) == 3);
        const DeckAxis big{{0, 0}, {0, 1}, 30, 12};
        check("tracks: a bridge with towers holds those on it, and those under its street", held_by({{8, 1}, {0, -1}, 30.2, 2.7}, big) && held_by({{-14, 1}, {0, 1}, 30.2, 2.7}, big) && held_by({{0, 1}, {0, 1}, 22, 2.7}, big));
        check("tracks: not those beside it, far under it or across", !held_by({{20, 1}, {0, 1}, 30, 2.7}, big) && !held_by({{0, 1}, {0, 1}, 12, 2.7}, big) && !held_by({{0, 1}, {1, 0}, 24, 2.7}, big) && !held_by({{0, 9}, {0, 1}, 30, 2.7}, big));
        check("rims: where it goes on, and where a branch leaves it", free_sides(axis(0), axis(0)) == 3 && free_sides(axis(0), axis(0, 10, 0.1)) == 1);
        const std::vector<V2d> ends{{0, 0}, {0, 40}, {0, 40.3}, {0, 90}};
        check("rims: a post where none goes on", lone_ends(ends) == std::vector<std::size_t>{0, 3});
        check("rims: each has its spline", std::string(rail_deck_file(0)) == "f4_via_puente.sli" && std::string(rail_deck_file(3)) != rail_deck_file(1));
        const auto kind = [](std::int64_t a, std::int64_t) { return a < 3 ? 1 : a == 3 ? -1 : a < 6 ? 0 : 1; };
        check("tracks: cut where they go under the ground and come up", track_breaks({1, 2, 3, 4, 5, 6, 7}, kind) == std::vector<std::int64_t>{4, 6} && track_breaks({1, 2}, kind).empty());
    }
    { // the piers
        const auto deck = [](Carry kind, double x, double half, double deep, double z, double length, double x1 = 1e9) {
            CarriedDeck c;
            c.kind = kind, c.lo = -half, c.hi = half, c.deep = deep;
            const V2d a{x, 0}, d = norm(V2d{(x1 > 1e8 ? x : x1) - x, length});
            for (double s = 0; s <= length; s += 2) c.at.push_back({a + d * s, d, z, true});
            return c;
        };
        const auto beam = [&](double x, double z, double length) { return deck(Carry::beam, x, 0.43, 1.5, z, length); };
        // a road of that width along y (across: along x) round `mid`
        const auto place = [](double ground, double mid = 0, double half = 0, bool across = false) {
            BentSite s;
            s.ground = [ground](V2d) { return ground; };
            s.beneath = [=](V2d p, double) {
                Beneath b;
                if (half > 0) b.asphalt = std::fabs((across ? p.y : p.x) - mid) - half, b.paved = b.asphalt - 2;
                if (b.asphalt < 0) b.road = ground + 0.1;
                return b;
            };
            return s;
        };
        const auto covers = [](const Bent& b, double x) { return b.p.x + b.lo <= x && b.p.x + b.hi >= x; };
        {
            const auto v = shared_bents({beam(0, 37, 200), beam(5.3, 37, 200)}, place(2));
            bool ok = v.size() >= 9 && v.size() <= 11;
            for (const auto& b : v) ok = ok && b.feet.size() == 1 && covers(b, 0) && covers(b, 5.3) && b.seats.size() == 2 && b.feet[0].z == 2 && std::fabs(b.p.x + b.feet[0].x - 2.65) < 0.1;
            check("piers: one T under two beams, down to the ground", ok);
            omsi::o3d::WritableMesh m;
            for (const auto& b : v) draw_bent(m, b, [](V2d p, double z) { return decor::V3{p.x, p.y, z}; });
            float lo = 1e9f, hi = -1e9f;
            for (const auto& q : m.vertices) lo = (std::min)(lo, q.position[2]), hi = (std::max)(hi, q.position[2]);
            check("piers: from under the ground up to the beams, few triangles", lo < 1.2f && hi > 35.5f && hi < 35.6f && m.triangles.size() < v.size() * 110);
            for (std::size_t i = 1; i < v.size(); ++i) ok = ok && std::fabs(v[i].p.y - v[i - 1].p.y) > 15 && std::fabs(v[i].p.y - v[i - 1].p.y) < 25;
            check("piers: some twenty metres apart", ok);
        }
        {
            const auto v = shared_bents({beam(0, 20, 200), beam(20, 20, 200)}, place(2));
            bool ok = v.size() >= 18;
            for (const auto& b : v) ok = ok && covers(b, 0) != covers(b, 20);
            check("piers: beams 20 m apart have their own", ok);
            const auto w = shared_bents({beam(0, 20, 200), beam(5, 27, 200)}, place(2));
            ok = w.size() >= 18;
            for (const auto& b : w) ok = ok && b.seats.size() == 1;
            check("piers: nor is one shared by beams at two heights", ok);
        }
        {
            const auto rails = [&](double x, double z) { return deck(Carry::rail, x, 2.4, 0.95, z, 200); };
            const auto v = shared_bents({rails(0, 9), rails(4.2, 9.1)}, place(2));
            check("piers: two tracks, one row", v.size() >= 7 && v.size() <= 9 && std::all_of(v.begin(), v.end(), [&](const Bent& b) { return b.seats.size() == 2 && b.feet.size() == 1; }));
            const auto w = shared_bents({deck(Carry::street, 0, 7.5, 0.9, 12, 200)}, place(2));
            check("piers: a wide street has two columns", !w.empty() && std::all_of(w.begin(), w.end(), [](const Bent& b) { return b.feet.size() == 2 && !b.frame; }));
            const auto x = shared_bents({deck(Carry::street, 0, 6, 0.9, 12, 200), deck(Carry::street, 13.5, 6, 0.9, 12, 200)}, place(2));
            check("piers: two carriageways, one of three", !x.empty() && std::all_of(x.begin(), x.end(), [](const Bent& b) { return b.feet.size() == 3 && b.seats.size() == 2; }));
        }
        {
            const auto rails = [&](double z) { return std::vector<CarriedDeck>{deck(Carry::rail, 0, 2.4, 0.95, z, 200), deck(Carry::rail, 4.2, 2.4, 0.95, z, 200)}; };
            const auto off = [](const std::vector<Bent>& v, double mid, double half) {
                return !v.empty() && std::all_of(v.begin(), v.end(), [&](const Bent& b) {
                    return std::all_of(b.feet.begin(), b.feet.end(), [&](const BentFoot& f) { return std::fabs(b.p.x + f.x - mid) > half + f.a; });
                });
            };
            const auto v = shared_bents(rails(10), place(2, 2.1, 5));
            check("piers: over a street along it, a frame with its feet beside it", off(v, 2.1, 5) && std::all_of(v.begin(), v.end(), [](const Bent& b) { return b.frame && b.feet.size() == 2; }));
            for (const auto& b : v) check("piers: under it the buses have their headroom", b.top - b.deep - 2.1 >= 4.59);
            check("piers: none too low over a street", shared_bents(rails(7.6), place(2, 2.1, 5)).empty());
            BentCount n;
            const auto w = shared_bents(rails(10), place(2, 100, 7, true), &n);
            bool ok = w.size() >= 6;
            for (const auto& b : w) ok = ok && std::fabs(b.p.y - 100) > 7.4;
            check("piers: moved along, off a street across it", ok && n.none <= 1);
            check("piers: none where it lies low", shared_bents(rails(4.5), place(2)).empty() && !deck_walls(rails(4.5), place(2)).empty() && deck_walls(rails(10), place(2)).empty());
            auto halt = place(2);
            const auto open_ = halt.beneath;
            halt.beneath = [open_](V2d p, double z) {
                Beneath b = open_(p, z);
                b.kept = len(p - V2d{2, 100}) < 6;
                return b;
            };
            const auto y = shared_bents(rails(10), halt);
            check("piers: none where people wait for the bus", y.size() >= 6 && std::all_of(y.begin(), y.end(), [](const Bent& b) { return len(b.p + right_of(b.d) * b.feet[0].x - V2d{2, 100}) > 6; }));
            check("piers: nowhere to stand, none", shared_bents(rails(10), place(2, 0, 90)).empty());
        }
        { // turned by the order they are given in? no: the longest first, then each as it comes
            std::vector<CarriedDeck> a{beam(0, 20, 200), beam(5, 20, 120)}, b = a;
            const auto p = shared_bents(a, place(2)), q = shared_bents(b, place(2));
            bool ok = p.size() == q.size();
            for (std::size_t i = 0; ok && i < p.size(); ++i) ok = p[i].p.x == q[i].p.x && p[i].p.y == q[i].p.y && p[i].lo == q[i].lo;
            check("piers: the same twice", ok);
            for (auto& c : a[1].at) c.d = c.d * -1.0;
            std::reverse(a[1].at.begin(), a[1].at.end());
            int both = 0;
            for (const auto& c : shared_bents(a, place(2))) both += c.seats.size() == 2;
            check("piers: also with a beam that runs the other way", both >= 5);
            auto down = beam(0, 0, 200); // (to where it goes under the ground)
            for (std::size_t i = 0; i < down.at.size(); ++i) down.at[i].z = 2 + 12 - i * 0.12;
            double low = 1e9;
            for (const auto& c : shared_bents({down}, place(2))) low = (std::min)(low, c.top - 2);
            check("piers: a beam that comes down has them until it is near the ground", low > 0.7 && low < 2.6);
            for (auto& c : a[0].at) c.open = false;
            check("piers: none where something else holds it", shared_bents({a[0]}, place(2)).empty());
        }
    }
}
