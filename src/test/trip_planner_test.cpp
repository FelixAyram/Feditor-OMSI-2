// The way there by bus, on a town made up here (no map, no game): straight lines, a change, the night, what walks faster.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "omsi/trip_planner.hpp"

using namespace omsi;

static int g_bad = 0, g_done = 0;
static void check(bool ok, const char* what) {
    ++g_done;
    if (!ok) ++g_bad, std::printf("MAL: %s\n", what);
}

struct Town {
    tt::TimeTableData d;
    std::vector<trip::Place> places;
    void stop(int id, const char* name, float x, float y) {
        tt::BusstopListEntry b;
        b.name = name, b.object_id = id;
        d.busstops.push_back(b);
        places.push_back({id, x, y, 0.f, true});
    }
    // minutes: of the whole trip; the stops between share it
    void trip(const char* name, const char* line, const char* terminus, const std::vector<int>& ids, float minutes, int skips = -1) {
        tt::Trip t;
        t.name = name, t.line = line, t.terminus = terminus;
        for (const int id : ids) {
            tt::TripStation s;
            s.object_id = id;
            t.stations.push_back(s);
        }
        tt::TripProfile p;
        p.minutes = minutes;
        if (skips >= 0) p.other_stopping.push_back({skips, 2});
        t.profiles.push_back(p);
        d.trips.push_back(t);
    }
    void line(const char* name, const char* trip_name, const std::vector<float>& deps, int mask = tt::kTourAllDays) {
        tt::Line l;
        l.name = name;
        tt::Tour t;
        t.number = "1", t.day_mask = mask;
        for (const float m : deps) t.trips.push_back({trip_name, 0, m});
        l.tours.push_back(t);
        d.lines.push_back(l);
    }
};

static trip::Query ask(float ax, float ay, float bx, float by, double h) {
    trip::Query q;
    q.from[0] = ax, q.from[1] = ay, q.to[0] = bx, q.to[1] = by, q.at_s = h * 3600.0;
    return q;
}

// The best there is, looking at every way one by one: what plan() has to find
static double best_of(const trip::Network& n, const trip::Query& q) {
    const auto secs = [&](double m) { return m * q.detour / q.walk_speed; };
    const auto off_to = [](const float* a, const trip::Stop& s) { return static_cast<double>(std::hypot(a[0] - s.x, a[1] - s.y)); };
    double best = 1e18;
    const auto board = [&](const trip::Pattern& p, std::size_t c, double there) { // the trip's start
        double b = 1e18;
        for (const auto& d : p.deps)
            for (const double day : {-86400.0, 0.0, 86400.0})
                if (const double s = d.s + day; s + p.calls[c].dep >= there && s + p.calls[c].dep - there <= q.max_wait) b = (std::min)(b, s);
        return b;
    };
    for (const auto& p : n.patterns)
        for (std::size_t i = 0; i < p.calls.size(); ++i) {
            const double w0 = off_to(q.from, n.stops[static_cast<std::size_t>(p.calls[i].stop)]);
            if (!p.calls[i].stops || w0 * q.detour > q.max_walk) continue;
            const double s = board(p, i, q.at_s + secs(w0) + q.change);
            if (s > 1e17) continue;
            for (std::size_t j = i + 1; j < p.calls.size(); ++j) {
                if (!p.calls[j].stops || p.calls[j].stop == p.calls[i].stop) continue;
                const auto& sj = n.stops[static_cast<std::size_t>(p.calls[j].stop)];
                const double off = s + p.calls[j].arr, w1 = off_to(q.to, sj);
                if (w1 * q.detour <= q.max_walk) best = (std::min)(best, off + secs(w1) + 0.6 * secs(w0 + w1));
                for (const auto& r : n.patterns) {
                    if (r.line == p.line) continue;
                    for (std::size_t a = 0; a < r.calls.size(); ++a) {
                        const auto& sa = n.stops[static_cast<std::size_t>(r.calls[a].stop)];
                        const double wt = std::hypot(sa.x - sj.x, sa.y - sj.y);
                        if (!r.calls[a].stops || wt > 300.0) continue;
                        const double s2 = board(r, a, off + secs(wt) + q.change);
                        if (s2 > 1e17) continue;
                        for (std::size_t b = a + 1; b < r.calls.size(); ++b) {
                            const double w2 = off_to(q.to, n.stops[static_cast<std::size_t>(r.calls[b].stop)]);
                            if (r.calls[b].stops && w2 * q.detour <= q.max_walk) best = (std::min)(best, s2 + r.calls[b].arr + secs(w2) + 0.6 * secs(w0 + wt + w2) + 300.0);
                        }
                    }
                }
            }
        }
    return best;
}

int main() {
    Town w;
    for (int i = 0; i < 6; ++i) w.stop(10 + i, ("Oeste " + std::to_string(i)).c_str(), 1000.f * static_cast<float>(i), 0.f);
    for (int i = 1; i < 6; ++i) w.stop(20 + i, ("Norte " + std::to_string(i)).c_str(), 5050.f, 1000.f * static_cast<float>(i));
    w.stop(20, "Cruce norte", 5050.f, 40.f);
    w.trip("A_ida", "34", "Centro", {10, 11, 12, 13, 14, 15}, 20.f);
    w.trip("A_vuelta", "34", "Oeste", {15, 14, 13, 12, 11, 10}, 20.f);
    w.trip("B_norte", "", "Norte", {20, 21, 22, 23, 24, 25}, 15.f, 2);
    w.line("34", "a_IDA", {480, 500, 520, 1430}); // 8:00, 8:20, 8:40, 23:50 (the name in other letters)
    w.line("34v", "A_vuelta", {480, 500});
    w.line("B", "B_norte", {510, 540});
    const auto n = trip::build(w.d, w.places);
    check(n.patterns.size() == 3 && n.stops.size() == 12, "la red");
    check(std::fabs(n.patterns[0].calls[2].arr - 480.f) < 1.f, "las horas entre paradas");

    { // straight there
        const auto a = trip::plan(n, ask(100.f, 30.f, 4000.f, 30.f, 8.0));
        check(!a.buses.empty() && !a.walk_is_best, "directo: hay colectivo");
        if (!a.buses.empty()) {
            const auto& o = a.buses[0];
            check(o.legs.size() == 3 && o.legs[0].walk && !o.legs[1].walk && o.legs[2].walk, "directo: a pie, colectivo, a pie");
            const auto& b = o.legs[1];
            check(b.line == "34" && b.terminus == "Centro" && b.variant == "A_ida", "directo: la línea y el sentido");
            check(b.alight_id == 14, "directo: dónde baja");
            check(b.start_s >= 8 * 3600.0 && b.start_s >= o.legs[0].end_s && b.end_s > b.start_s, "directo: las horas");
            check(b.stop_count == b.alight - b.board, "directo: cuántas paradas");
            check(b.next_s > b.start_s, "directo: el que sigue");
            check(o.leave_by_s >= o.start_s && o.leave_by_s + (o.legs[0].end_s - o.legs[0].start_s) <= b.start_s, "directo: hasta cuándo salir");
            check(o.changes == 0, "directo: sin trasbordo");
        }
    }
    { // with a change, on foot between two stops; the one it goes past is not for getting off
        const auto a = trip::plan(n, ask(0.f, 20.f, 5060.f, 2050.f, 7.9));
        check(!a.buses.empty(), "trasbordo: hay");
        if (!a.buses.empty()) {
            const auto& o = a.buses[0];
            check(o.changes == 1, "trasbordo: uno");
            int buses = 0;
            const trip::Leg* last = nullptr;
            for (const auto& l : o.legs)
                if (!l.walk) ++buses, last = &l;
            check(buses == 2 && last && last->line == "B", "trasbordo: la segunda línea toma el nombre del .ttl");
            check(last && (last->alight_id == 21 || last->alight_id == 23), "trasbordo: no baja donde no para");
            double t = o.start_s;
            bool order = true;
            for (const auto& l : o.legs) order = order && l.start_s >= t - 0.01 && l.end_s >= l.start_s, t = l.end_s;
            check(order && std::fabs(t - o.end_s) < 0.01, "trasbordo: un tramo detrás de otro");
        }
    }
    { // near: on foot
        const auto a = trip::plan(n, ask(1000.f, 0.f, 1300.f, 0.f, 8.0));
        check(a.walk_is_best, "cerca: caminando");
        check(std::fabs(a.walk.walk_m - 375.f) < 1.f, "cerca: los metros");
    }
    { // the 23:50 goes by the third stop past midnight: asked at 23:57 and just after 0:00
        for (const double h : {23.95, 0.005}) {
            const auto a = trip::plan(n, ask(3000.f, 5.f, 5000.f, 5.f, h));
            check(!a.buses.empty() && a.buses[0].legs[0].line.empty() && std::fabs(a.buses[0].legs[1].departure_s - 1430 * 60.0) < 1.0, "medianoche");
        }
    }
    { // nobody waits all night; nothing at all
        check(trip::plan(n, ask(0.f, 20.f, 5000.f, 20.f, 3.0)).buses.empty(), "de noche no hay");
        check(trip::plan(trip::Network{}, ask(0.f, 0.f, 5000.f, 0.f, 8.0)).walk_is_best, "sin horarios");
    }
    { // the days
        Town s;
        s.stop(1, "a", 0.f, 0.f), s.stop(2, "b", 3000.f, 0.f);
        s.trip("t", "1", "b", {1, 2}, 5.f);
        s.line("1", "t", {480}, 0x20); // Saturdays
        check(trip::build(s.d, s.places, 0x01).empty() && !trip::build(s.d, s.places, 0x20).empty(), "los días");
        s.places.clear(); // stops nobody knows where they are
        check(trip::plan(trip::build(s.d, s.places), ask(0.f, 0.f, 3000.f, 0.f, 7.9)).buses.empty(), "sin lugares");
    }
    { // towns at random, against looking at every way
        unsigned r = 12345;
        const auto rnd = [&](int k) { return static_cast<int>((r = r * 1103515245u + 12345u) >> 16 & 0x7fffu) % k; };
        int asked = 0, same = 0, with = 0;
        double worst = 0.0;
        for (int t = 0; t < 40; ++t) {
            Town c;
            for (int i = 0; i < 60; ++i) c.stop(1 + i, "p", static_cast<float>(rnd(5000)), static_cast<float>(rnd(5000)));
            for (int l = 0; l < 14; ++l) {
                std::vector<int> ids;
                for (int k = 0; k < 8; ++k) ids.push_back(1 + rnd(60));
                const std::string name = "t" + std::to_string(l);
                c.trip(name.c_str(), std::to_string(l / 2).c_str(), "x", ids, static_cast<float>(15 + rnd(30)), rnd(8));
                std::vector<float> deps;
                for (int m = rnd(40); m < 1440; m += 15 + rnd(40)) deps.push_back(static_cast<float>(m));
                c.line(name.c_str(), name.c_str(), deps);
            }
            const auto net = trip::build(c.d, c.places);
            for (int k = 0; k < 25; ++k) {
                auto q = ask(static_cast<float>(rnd(5000)), static_cast<float>(rnd(5000)), static_cast<float>(rnd(5000)), static_cast<float>(rnd(5000)), rnd(2400) / 100.0);
                q.max_walk = 1500.f;
                const double b = best_of(net, q);
                const auto a = trip::plan(net, q);
                // (what only walks as much as without the bus is not offered)
                if (b > 1e17 || b > a.walk.end_s + 0.6 * a.walk.walk_m / q.walk_speed) continue;
                if (a.buses.empty()) {
                    ++asked;
                    continue;
                }
                ++asked;
                const auto& o = a.buses[0];
                const double cost = o.end_s + 0.6 * o.walk_m / q.walk_speed + 300.0 * o.changes;
                worst = (std::max)(worst, cost - b), same += cost < b + 1.0, with += o.changes;
                check(cost > b - 1.0, "azar: mejor que lo posible");
            }
        }
        std::printf("al azar: %d consultas (%d con trasbordo), %d dan lo mejor; la peor, %.0f s mas\n", asked, with, same, worst);
        check(asked > 300 && same * 100 >= asked * 99, "azar: encuentra lo mejor");
    }
    { // a big city: 300 lines there and back, 40 stops, one every 10 minutes
        Town c;
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 60; ++x) c.stop(1 + y * 60 + x, "p", 350.f * static_cast<float>(x), 350.f * static_cast<float>(y));
        for (int l = 0; l < 600; ++l) {
            std::vector<int> ids;
            int x = l * 37 % 60, y = l * 37 / 60 * 11 % 60;
            const int sx = l & 1 ? 1 : -1, sy = l & 2 ? 1 : -1;
            for (int k = 0; k < 40; ++k) {
                ids.push_back(1 + y * 60 + x);
                if ((k + l) % 3) x = (std::min)(59, (std::max)(0, x + sx));
                else y = (std::min)(59, (std::max)(0, y + sy));
            }
            const std::string name = "t" + std::to_string(l);
            c.trip(name.c_str(), std::to_string(l / 2).c_str(), "x", ids, 60.f);
            std::vector<float> deps;
            for (int m = 300; m < 1400; m += 10) deps.push_back(static_cast<float>(m + l % 10));
            c.line(name.c_str(), name.c_str(), deps);
        }
        using clock = std::chrono::steady_clock;
        const auto ms = [](clock::time_point a) { return std::chrono::duration<double, std::milli>(clock::now() - a).count(); };
        auto t = clock::now();
        const auto big = trip::build(c.d, c.places);
        const double tb = ms(t);
        t = clock::now();
        std::size_t some = 0;
        for (int i = 0; i < 20; ++i) some += trip::plan(big, ask(500.f + 300.f * static_cast<float>(i), 900.f, 9000.f, 9000.f - 200.f * static_cast<float>(i), 8.0 + 0.3 * i)).buses.size();
        std::printf("ciudad grande: armar la red %.1f ms, cada consulta %.1f ms\n", tb, ms(t) / 20.0);
        check(some > 20, "ciudad grande: encuentra");
    }
    std::printf("%d comprobaciones, %d mal\n", g_done, g_bad);
    return g_bad ? 1 : 0;
}
