// Checks of what is there on foot and at the crossings of a railway (crossing_gear.cpp, footways.cpp). Included by route_map_gen_test.cpp.
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "routegen/crossing_gear.hpp"
#include "routegen/footways.hpp"
#include "routegen/light_posts.hpp"

static void checks_pasos(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    // ---- a street over a railway: Adrogué's, two tracks at 60 degrees, 6 m of asphalt, sidewalks of 3 m ----
    gear::Site s;
    s.c = {100, 50}, s.d = norm(V2d{0.82, 0.57}), s.half = 3.5, s.wl = s.wr = 3, s.rank = 1;
    const V2d rail = norm(V2d{0.09, -1});
    s.tracks = {{-2.4, rail}, {2.4, rail}};
    s.told = gear::told_by({{"railway", "level_crossing"}, {"crossing:barrier", "half"}});
    const auto anywhere = [](V2d, double) { return true; };
    const auto count = [](const std::vector<gear::Part>& v, gear::Part::What w) { return std::count_if(v.begin(), v.end(), [&](const gear::Part& p) { return p.what == w; }); };
    const auto x_of = [&](const gear::Site& q, V2d p) { return dot(right_of(q.d), p - q.c); };
    const auto ar = gear::form_of("AR");
    const auto v = gear::plan(s, ar, false, anywhere);
    check("pasos: half barriers: one arm a side", count(v, gear::Part::arm) == 2 && count(v, gear::Part::mast) == 2);
    check("pasos: one crossing, one cabin, whatever its tracks", count(v, gear::Part::hut) == 1);
    check("pasos: mazes on the sidewalks, a line each way, a sign before it", count(v, gear::Part::maze) == 4 && count(v, gear::Part::line) == 2 && count(v, gear::Part::ahead) == 2);
    bool off = true, train = true, hand = true, faces = true, open = true;
    for (const auto& p : v) {
        const double x = x_of(s, p.p), y = dot(s.d, p.p - s.c);
        if (p.what == gear::Part::arm || p.what == gear::Part::mast) {
            off = off && std::fabs(x) >= s.half + 0.6, train = train && s.off(p.p) > 3.3;
            hand = hand && x * y < 0; // who comes from ahead (y > 0) drives against d: his right is -x
            faces = faces && dot(p.out, s.d) * y > 0;
            if (p.what == gear::Part::arm) open = open && p.reach <= s.half + 0.7;
        }
        if (p.what == gear::Part::hut) off = off && std::fabs(x) > s.half + s.wr + 1.0, train = train && s.off(p.p) > 3.8;
    }
    check("pasos: nothing on the asphalt, 0.6 m from the kerb", off);
    check("pasos: nothing a train would touch", train);
    check("pasos: on the side one drives on", hand);
    check("pasos: they look at who comes", faces);
    check("pasos: half an arm closes half the street", open);
    bool left = true;
    for (const auto& p : gear::plan(s, gear::form_of("GB"), true, anywhere))
        if (p.what == gear::Part::arm) left = left && x_of(s, p.p) * dot(s.d, p.p - s.c) > 0;
    check("pasos: on the left where they drive there", left);
    auto one = s;
    one.against = false;
    const auto w = gear::plan(one, ar, false, anywhere);
    check("pasos: a one-way street has its barriers where one comes from", std::all_of(w.begin(), w.end(), [&](const gear::Part& p) { return p.what != gear::Part::arm || dot(s.d, p.p - s.c) < 0; }) && count(w, gear::Part::line) == 1);
    auto bare = s;
    bare.told.arms = gear::Arms::none;
    const auto n = gear::plan(bare, ar, false, anywhere);
    check("pasos: none where the map says there is none, but its cross", count(n, gear::Part::arm) == 0 && count(n, gear::Part::hut) == 0 && count(n, gear::Part::cross) + count(n, gear::Part::mast) == 2);
    check("pasos: no room, nothing stands", [&] { const auto q = gear::plan(s, ar, false, [](V2d, double) { return false; }); return std::all_of(q.begin(), q.end(), [](const gear::Part& p) { return p.what == gear::Part::line; }); }());
    check("pasos: what the map says of it", gear::told_by({{"crossing:barrier", "double_half"}}).arms == gear::Arms::four && gear::told_by({{"crossing:barrier", "no"}}).arms == gear::Arms::none && gear::told_by({}).arms == gear::Arms::unknown);
    check("pasos: yellow and black in Japan, red and white here", gear::form_of("JP").stripe == foot::Stripe::yellow_black && ar.stripe == foot::Stripe::red_white && gear::form_of("SE").stripe == foot::Stripe::red_yellow);
    check("pasos: tracks 9 m apart are one crossing, 30 m two", gear::together({0, 9}).size() == 1 && gear::together({30, 0, 5}).size() == 2);
    // the arm is up: nothing of it over the street under 4.5 m
    foot::Pen q;
    for (const auto& p : v)
        if (p.what != gear::Part::line) gear::draw(q, p, ar, 0);
    bool clear = !q.m.vertices.empty();
    for (const auto& t : q.m.vertices)
        if (t.position[2] > 0.05f && t.position[2] < 4.6f && std::fabs(x_of(s, {t.position[0], t.position[1]})) < s.half) clear = false;
    check("pasos: a bus passes under the raised arms", clear);
    foot::Pen f;
    gear::draw_floor(f, s, [](V2d) { return 0.0; }, true);
    bool low = !f.m.vertices.empty(), up = true;
    for (const auto& t : f.m.vertices) low = low && t.position[2] < 0.28f && (std::fabs(x_of(s, {t.position[0], t.position[1]})) > s.half - 0.01 || t.position[2] < 0.13f);
    for (const auto& t : f.m.triangles) up = up && f.m.vertices[t.i0].normal[2] > -0.01f;
    check("pasos: the paving between the rails is level with the street", low && up);

    // ---- the ways on foot ----
    const auto tags = [](const char* k, const char* x) { return Tags{{"highway", "footway"}, {k, x}}; };
    check("pasos: pavings by what is mapped", walks::floor_of(tags("surface", "asphalt"), "AR", 1, false) == foot::Floor::asphalt && walks::floor_of(tags("surface", "sett"), "DE", 1, true) == foot::Floor::setts &&
                                                   walks::floor_of(tags("surface", "fine_gravel"), "FR", 1, false) == foot::Floor::gravel && walks::floor_of(tags("surface", "dirt"), "AR", 1, false) == foot::Floor::none);
    check("pasos: the same way, the same paving", walks::floor_of({}, "AR", 77, false) == walks::floor_of({}, "AR", 77, false));
    const auto c = walks::cuts_of({{0, 0}, {10, 0}, {10, 10}}, 2.5);
    check("pasos: cuts along a path, one at its bend", c.size() == 9 && std::fabs(c.back().s - 20) < 1e-9 && len(c[4].p - V2d{10, 0}) < 1e-9 && len(c[4].r) > 1.3);
    const auto b = walks::bollards(-3, 3);
    bool gaps = b.size() >= 4;
    for (std::size_t i = 1; i < b.size(); ++i) gaps = gaps && b[i] - b[i - 1] < 1.6 && b[i] - b[i - 1] > 0.9;
    check("pasos: bollards no car fits between", gaps);
    bool doors = true;
    int seats = 0;
    for (const double half : {2.0, 3.0, 3.3, 5.0, 7.5})
        for (const auto& o : walks::furnish(80, half, 5)) {
            const double wide = o.what == walks::Thing::lamp ? 0.1 : 0.45;
            doors = doors && half - std::fabs(o.x) - wide > (o.what == walks::Thing::lamp ? 0.3 : 1.15) && std::fabs(o.x) - wide > 1.1;
            seats += o.what == walks::Thing::bench;
        }
    check("pasos: on a street without cars the doors and the middle are free", doors && seats > 2 && walks::furnish(80, 1.5, 5).empty());
    // Adrogué's: a tunnel, stairs at both its ends
    walks::Way t, a, e;
    t.id = 1, t.n = {1, 2}, t.p = {{1.1, -9.7}, {18.6, -8.9}}, t.under = true, t.layer = -1;
    a.id = 2, a.n = {1, 3}, a.p = {{1.1, -9.7}, {1.3, -14.7}}, a.steps = true;
    e.id = 3, e.n = {4, 2}, e.p = {{18.7, -13.8}, {18.6, -8.9}}, e.steps = true;
    const auto m = walks::mouths({t, a, e});
    check("pasos: a tunnel's stairs are its mouths, going down to it", m.size() == 2 && std::none_of(m.begin(), m.end(), [](const walks::Mouth& o) { return o.ramp; }) && m.size() == 2 && len(m[0].top - V2d{1.3, -14.7}) < 0.01);
    const auto lone = walks::mouths({t});
    check("pasos: without stairs it is a ramp", lone.size() == 2 && lone[0].ramp && lone[0].d.x > 0.9 && lone[1].d.x < -0.9);
    const auto by = [&](V2d p) { return walks::leads_to(m[0], std::vector<V2d>{p}); };
    const Tags metro{{"railway", "subway_entrance"}}, metro_too{{"railway", "train_station_entrance"}, {"subway", "yes"}}, train_only{{"railway", "train_station_entrance"}};
    check("pasos: an entrance of the underground is another's", walks::entrance(metro) && walks::entrance(metro_too) && !walks::entrance(train_only) && by({1.3, -14.7}) && by({1.1, -9.7}) && !by({18.7, -13.8}));
    // stairs up a slope
    std::vector<double> h;
    for (int i = 0; i <= 20; ++i) h.push_back(0.35 * i);
    std::vector<walks::Tread> fl;
    const bool made = walks::plan_flight(h, 1, 0, fl);
    bool even = made;
    for (std::size_t i = 1; i < fl.size(); ++i) even = even && std::fabs(fl[i].z - fl[i - 1].z - (fl[1].z - fl[0].z)) < 1e-9 && fl[i].s0 - fl[i - 1].s0 > 0.24;
    std::vector<double> hump; // steeper than stairs in its middle
    for (int i = 0; i <= 40; ++i) hump.push_back(0.5 * i * 0.42 + 0.55 * std::sin(0.5 * i * 0.5));
    std::vector<walks::Tread> over;
    bool dry = walks::plan_flight(hump, 0.5, 0, over);
    for (const auto& t : over)
        for (double x = t.s0; x < t.s1; x += 0.1) dry = dry && t.z > hump[static_cast<std::size_t>(x / 0.5)] - 0.02;
    check("pasos: no step under the grass", dry);
    check("pasos: steps all as high, up to where the ground is", even && std::fabs(fl.back().z - 7) < 1e-9 && fl.size() > 40);
    // Darlington, Tubwell Row: two streets' lights whose posts stood 0.17 m from each other, 30 degrees apart; and two at 124 degrees
    const auto head = [](V2d post, double turn, int light) { return LightHead{post + dir_of_heading(turn) * kBehind, turn, 2.55, light}; };
    std::vector<LightHead> lit{head({0, 0}, 177, 1), head({0.16, -0.04}, 207, 2), head({20, 0}, 166, 3), head({19.7, -0.19}, 290, 4), head({0, 0.5}, 180, 1), head({8, 8}, 0, 5)};
    lit.push_back({{2, 0}, 90, 2.05, 6, 1}); // who walks: on the second one's post
    lit.push_back({{30, 30}, 90, 2.55, 7, -2});
    const auto on = share_posts(lit);
    const auto post_of = [&](std::size_t i) { return on[i].at - dir_of_heading(lit[i].heading) * kBehind; };
    check("pasos: lights within a metre stand on one post", on[0].post && !on[1].post && on[2].post && !on[3].post && on[5].post && len(post_of(1) - post_of(0)) < 1e-9 && len(post_of(3) - post_of(2)) < 1e-9);
    check("pasos: one head over the other where both look the same way, side by side where not", on[1].lift > 0.9 && on[0].lift == 0 && on[3].lift == 0 && !on[1].drop);
    check("pasos: the same light twice there is once enough", on[4].drop && !on[4].post);
    check("pasos: a walkers' light goes with its post, a bus lane's stays", len(post_of(6) - post_of(0)) < 1e-9 && !on[6].post && len(on[7].at - V2d{30, 30}) < 1e-9);
    auto beams = lit;
    beams[1].beam = true;
    const auto held = share_posts(beams);
    check("pasos: the post with a beam is the one that stays", held[1].post && !held[0].post && len(held[1].at - beams[1].at) < 1e-9);
    // a bridge
    const auto deck = walks::plan_deck(40, 2, 0, 0, {{18, 7}, {22, 7}});
    bool gentle = deck.size() == 21 && deck[9] >= 7 - 1e-9 && deck[11] >= 7 - 1e-9;
    for (std::size_t i = 1; i < deck.size(); ++i) gentle = gentle && std::fabs(deck[i] - deck[i - 1]) <= 0.2 + 1e-9;
    check("pasos: a deck over the wires one can walk up", gentle);
    walks::Way d1 = t, d2 = t;
    d1.under = d2.under = false, d1.over = d2.over = true, d2.id = 9, d2.n = {2, 7}, d2.p = {{18.6, -8.9}, {30, -8}};
    const auto sp = walks::spans({d1, d2, a});
    check("pasos: two ways over a bridge are one, its stairs told", sp.size() == 1 && sp[0].p.size() == 3 && (sp[0].stairs[0].size() == 2 || sp[0].stairs[1].size() == 2));
    walks::Stair st;
    const auto flat = [](V2d) { return 0.0; };
    const bool put = walks::plan_stair({0, 0}, {1, 0}, 6, 2, 1, {}, flat, [](V2d p, double) { return p.x < 8; }, st);
    const auto spots = st.spots();
    check("pasos: a stair where there is room, none where not", put && st.high == 6 && std::all_of(spots.begin(), spots.end(), [](V2d p) { return p.x < 8; }) && !walks::plan_stair({0, 0}, {1, 0}, 6, 2, 1, {}, flat, [](V2d, double) { return false; }, st));
}
