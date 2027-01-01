// Which streets have a way out (omsi/ways_out.hpp): a town of three by three blocks with a dead end, a road out and a loop.
#include "omsi/ways_out.hpp"
#include <cstdio>
#include <random>

using omsi::ways::Lane;
static int bad = 0;
static void is(const char* what, bool ok) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad += !ok; }

int main() {
    std::vector<Lane> v;
    int path = 0;
    const auto lane = [&](float x0, float y0, float hx0, float hy0, float x1, float y1, float hx1, float hy1) {
        Lane l;
        l.x0 = x0, l.y0 = y0, l.hx0 = hx0, l.hy0 = hy0, l.x1 = x1, l.y1 = y1, l.hx1 = hx1, l.hy1 = hy1, l.path = path++, l.len = std::hypot(x1 - x0, y1 - y0);
        for (float a = 0; a <= l.len; a += 5.f) l.pts.insert(l.pts.end(), {x0 + (x1 - x0) * a / l.len, y0 + (y1 - y0) * a / l.len});
        v.push_back(l);
    };
    // a street of two lanes between two crossings, 10 m short of either
    const auto street = [&](float ax, float ay, float bx, float by) {
        const float n = std::hypot(bx - ax, by - ay), dx = (bx - ax) / n, dy = (by - ay) / n;
        for (const int s : {1, -1}) {
            const float ux = dx * s, uy = dy * s, px = s > 0 ? ax : bx, py = s > 0 ? ay : by, qx = s > 0 ? bx : ax, qy = s > 0 ? by : ay;
            lane(px + ux * 10 + uy * 1.5f, py + uy * 10 - ux * 1.5f, ux, uy, qx - ux * 10 + uy * 1.5f, qy - uy * 10 - ux * 1.5f, ux, uy);
        }
    };
    // a crossing's ways from every arm to every other one: never back into the same
    const auto crossing = [&](float cx, float cy, std::vector<std::pair<int, int>> arms) {
        for (const auto& [ax, ay] : arms)
            for (const auto& [bx, by] : arms)
                if (ax != bx || ay != by) lane(cx + ax * 10.f - ay * 1.5f, cy + ay * 10.f + ax * 1.5f, -ax * 1.f, -ay * 1.f, cx + bx * 10.f + by * 1.5f, cy + by * 10.f - bx * 1.5f, bx * 1.f, by * 1.f);
    };
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k) {
            std::vector<std::pair<int, int>> arms;
            if (i > 0) arms.push_back({-1, 0});
            if (i < 3) arms.push_back({1, 0}), street(i * 100.f, k * 100.f, i * 100.f + 100.f, k * 100.f);
            if (k > 0) arms.push_back({0, -1});
            if (k < 3) arms.push_back({0, 1}), street(i * 100.f, k * 100.f, i * 100.f, k * 100.f + 100.f);
            if (i == 3 && k == 1) arms.push_back({1, 0}); // the dead end, to the east
            if (i == 0 && k == 2) arms.push_back({-1, 0}); // the road out of the map, to the west
            crossing(i * 100.f, k * 100.f, arms);
        }
    street(300, 100, 420, 100);
    street(0, 200, -400, 200);
    crossing(-400, 200, {{1, 0}, {0, 1}, {0, -1}}); // (a village out there that has no way round)
    street(-400, 200, -400, 300);
    street(-400, 200, -400, 100);
    const auto t = omsi::ways::table_of(v, 1000.0, 2000.0);
    const auto at = [&](float x, float y) { return t.part_at(1000.0 + x, 2000.0 + y); };
    is("a street of the grid", at(150, 105) >= 0 && at(100, 250) >= 0);
    is("all of the grid is one part", at(150, 105) == at(5, 50) && at(5, 50) == at(250, 300));
    is("a dead end has no way out", at(350, 100) == -1 && at(405, 97) == -1);
    is("nor has the road out and what is beyond it", at(-200, 200) == -1 && at(-400, 260) == -1);
    is("driven past that way", t.passed(1155.0, 2098.5, 1, 0, 3) && !t.passed(1155.0, 2098.5, 0, 1, 3) && !t.passed(1150.0, 2050.0, 1, 0, 3));
    is("both ways, each on its side", t.passed(1155.0, 2096.0, 1, 0, 3) && !t.passed(1155.0, 2096.0, -1, 0, 3));
    is("no street there", at(50, 50) == -2);
    is("a round that is too small is none", omsi::ways::table_of(v, 0, 0, 1e6f).good == 0.f);
    // a circle to turn at the end of the dead end: a way out
    lane(410, 98.5f, 1, 0, 430, 98.5f, 0, 1), lane(430, 98.5f, 0, 1, 410, 101.5f, -1, 0);
    is("a dead end with a turning circle has one", omsi::ways::table_of(v, 1000.0, 2000.0).part_at(1350, 2100) >= 0);
    // the same town with a metre between one lane and the next in all of it, and with four
    for (const float gap : {1.f, 4.f}) {
        auto w = v;
        for (auto& l : w) l.x1 -= l.hx1 * gap, l.y1 -= l.hy1 * gap;
        is(gap < 2.f ? "a gap of a metre is driven over" : "one of four is not", (omsi::ways::table_of(w, 0, 0).part_at(150, 105) >= 0) == (gap < 2.f));
    }
    // a one-way street that leads nowhere
    lane(1000, 0, 1, 0, 1100, 0, 1, 0);
    is("one way to nowhere has none", omsi::ways::table_of(v, 0, 0).part_at(1050, 0) == -1);
    // a chain of a hundred thousand lanes in a ring: no thread's stack is that deep
    std::vector<Lane> ring;
    constexpr int kN = 100000;
    for (int i = 0; i < kN; ++i) {
        const double a = 6.283185307 * i / kN, b = 6.283185307 * ((i + 1) % kN) / kN, r = 100000.0;
        Lane l;
        l.x0 = static_cast<float>(r * std::cos(a)), l.y0 = static_cast<float>(r * std::sin(a)), l.x1 = static_cast<float>(r * std::cos(b)), l.y1 = static_cast<float>(r * std::sin(b));
        l.hx0 = l.hx1 = static_cast<float>(-std::sin(a)), l.hy0 = l.hy1 = static_cast<float>(std::cos(a)), l.len = 6.28f, l.path = i;
        ring.push_back(l);
    }
    const auto p = omsi::ways::round_trips(ring);
    is("a ring of 100000 lanes", std::all_of(p.begin(), p.end(), [](int q) { return q == 0; }));
    std::printf("%d failed\n", bad);
    return bad != 0;
}
