// The phone's «how do I get there» (include/omsi/trip_planner.hpp).
#include "omsi/trip_planner.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <unordered_map>
#include <utility>

namespace omsi::trip {

namespace {

constexpr double kDay = 86400.0;
constexpr double kNever = 1e18;
constexpr float kChangeWalk = 300.f;  // m between two stops to change, straight
constexpr double kChangeCost = 300.0; // s a change has to save
constexpr double kWalkCost = 0.6;     // s more for each one on foot: a few minutes later and less walking is better
constexpr std::size_t kLabels = 16;   // ways kept of getting to each stop to change at

std::string low(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

std::string trimmed(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

double wrapped(double s) {
    s = std::fmod(s, kDay);
    return s < 0.0 ? s + kDay : s;
}

float straight(float ax, float ay, float bx, float by) { return std::hypot(ax - bx, ay - by); }

// Minutes after the start at each station: the profile's where it has them, by the distance between them where not (or by
// the count, if the trip has no distances). As map_scenery_script does for the stops' displays.
std::vector<Call> calls_of(const tt::Trip& t, const tt::TripProfile* p) {
    const std::size_t n = t.stations.size();
    std::vector<Call> out(n);
    std::vector<float> arr(n, -1.f), dep(n, -1.f);
    if (p) {
        for (const auto& [i, m] : p->man_arr)
            if (i >= 0 && static_cast<std::size_t>(i) < n) arr[static_cast<std::size_t>(i)] = m;
        for (const auto& [i, m] : p->man_dep)
            if (i >= 0 && static_cast<std::size_t>(i) < n) dep[static_cast<std::size_t>(i)] = m;
        for (const auto& [i, v] : p->other_stopping)
            if (i >= 0 && static_cast<std::size_t>(i) < n && v == 2) out[static_cast<std::size_t>(i)].stops = false;
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (arr[i] < 0.f) arr[i] = dep[i];
        if (dep[i] < 0.f) dep[i] = arr[i];
    }
    if (arr[0] < 0.f) arr[0] = dep[0] = 0.f;
    if (arr[n - 1] < 0.f) arr[n - 1] = dep[n - 1] = p ? (std::max)(p->minutes, 0.f) : 0.f;
    bool dist = false;
    for (std::size_t i = 1; i < n; ++i) dist = dist || t.stations[i].dist > t.stations[0].dist + 1.f;
    const auto at = [&](std::size_t i) { return dist ? t.stations[i].dist : static_cast<float>(i); };
    for (std::size_t a = 0, b = 1; b < n; ++b) {
        if (arr[b] < 0.f) continue;
        const float span = at(b) - at(a);
        for (std::size_t i = a + 1; i < b; ++i) {
            const float f = span > 1e-4f ? (std::clamp)((at(i) - at(a)) / span, 0.f, 1.f) : 0.f;
            arr[i] = dep[i] = dep[a] + (arr[b] - dep[a]) * f;
        }
        a = b;
    }
    float was = 0.f; // (a profile out of order does not send anybody back in time)
    for (std::size_t i = 0; i < n; ++i) {
        was = out[i].arr = (std::max)(was, arr[i] * 60.f);
        was = out[i].dep = (std::max)(was, dep[i] * 60.f);
    }
    return out;
}

// The first departure that is at a stop (rel after it sets off) at t or later; what it is late into the night is of the
// day before, what comes after midnight of the day after. which: in deps; the time is the trip's own, moved by days.
double first_from(const Pattern& p, double rel, double t, int& which) {
    double best = kNever;
    for (const double day : {-kDay, 0.0, kDay}) {
        const auto it = std::lower_bound(p.deps.begin(), p.deps.end(), t - rel - day, [](const Pattern::Dep& d, double s) { return d.s < s; });
        if (it == p.deps.end() || it->s + day >= best) continue;
        best = it->s + day;
        which = static_cast<int>(it - p.deps.begin());
    }
    return best;
}

struct Ride {
    int pattern = -1, board = -1, alight = -1, dep = -1;
    double dep_s = 0.0;  // of the trip
    double get_on = 0.0, get_off = 0.0;
};

struct Label { // got to a stop with one bus
    Ride ride;
    float walked = 0.f; // m
    double cost = kNever;
};

struct Found {
    Ride ride[2];
    int rides = 0;
    double cost = kNever;
};

} // namespace

Network build(const tt::TimeTableData& d, const std::vector<Place>& places, std::int32_t days) {
    Network n;
    std::unordered_map<std::int64_t, const Place*> place_of;
    for (const auto& p : places) {
        const auto [it, fresh] = place_of.try_emplace(p.id, &p);
        if (!fresh && p.exact && !it->second->exact) it->second = &p;
    }
    std::unordered_map<std::int64_t, const tt::BusstopListEntry*> listed;
    for (const auto& b : d.busstops) listed.try_emplace(b.object_id, &b);
    std::unordered_map<std::string, int> trip_of;
    for (std::size_t i = 0; i < d.trips.size(); ++i) trip_of.try_emplace(low(d.trips[i].name), static_cast<int>(i));

    std::unordered_map<std::int64_t, int> stop_of;
    const auto stop_at = [&](const tt::TripStation& s) {
        const auto [it, fresh] = stop_of.try_emplace(s.object_id, static_cast<int>(n.stops.size()));
        if (fresh) {
            Stop q;
            q.id = s.object_id;
            q.name = s.name;
            if (q.name.empty())
                if (const auto b = listed.find(s.object_id); b != listed.end()) q.name = b->second->name;
            if (const auto p = place_of.find(s.object_id); p != place_of.end())
                q.x = p->second->x, q.y = p->second->y, q.z = p->second->z, q.has_pos = true, q.exact = p->second->exact;
            n.stops.push_back(std::move(q));
        }
        return it->second;
    };

    std::map<std::pair<int, int>, int> pattern_of; // trip, profile
    for (const auto& line : d.lines)
        for (const auto& tour : line.tours) {
            if ((tour.day_mask & days) == 0) continue;
            for (const auto& tt : tour.trips) {
                const auto it = trip_of.find(low(tt.trip_name));
                if (it == trip_of.end()) continue;
                const auto& trip = d.trips[static_cast<std::size_t>(it->second)];
                if (trip.stations.size() < 2) continue;
                const int prof = trip.profiles.empty() ? 0 : (std::clamp)(static_cast<int>(tt.profile_index), 0, static_cast<int>(trip.profiles.size()) - 1);
                const auto [pt, fresh] = pattern_of.try_emplace({it->second, prof}, static_cast<int>(n.patterns.size()));
                if (fresh) {
                    Pattern p;
                    p.line = trimmed(trip.line);
                    if (p.line.empty()) p.line = line.name;
                    p.variant = trip.name;
                    p.terminus = trip.terminus;
                    p.trip_index = it->second;
                    p.profile_index = prof;
                    p.calls = calls_of(trip, trip.profiles.empty() ? nullptr : &trip.profiles[static_cast<std::size_t>(prof)]);
                    for (std::size_t i = 0; i < p.calls.size(); ++i) p.calls[i].stop = stop_at(trip.stations[i]);
                    n.patterns.push_back(std::move(p));
                }
                n.patterns[static_cast<std::size_t>(pt->second)].deps.push_back({wrapped(static_cast<double>(tt.departure_minutes) * 60.0), tour.number});
            }
        }
    for (auto& p : n.patterns) std::stable_sort(p.deps.begin(), p.deps.end(), [](const Pattern::Dep& a, const Pattern::Dep& b) { return a.s < b.s; });

    // what is near what
    std::map<std::pair<int, int>, std::vector<int>> cell;
    const auto cell_of = [](float v) { return static_cast<int>(std::floor(v / kChangeWalk)); };
    for (std::size_t i = 0; i < n.stops.size(); ++i)
        if (n.stops[i].has_pos) cell[{cell_of(n.stops[i].x), cell_of(n.stops[i].y)}].push_back(static_cast<int>(i));
    for (std::size_t i = 0; i < n.stops.size(); ++i) {
        auto& s = n.stops[i];
        s.near_by.push_back({static_cast<int>(i), 0.f});
        if (!s.has_pos) continue;
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy) {
                const auto c = cell.find({cell_of(s.x) + dx, cell_of(s.y) + dy});
                if (c == cell.end()) continue;
                for (const int j : c->second) {
                    const auto& o = n.stops[static_cast<std::size_t>(j)];
                    const float m = straight(s.x, s.y, o.x, o.y);
                    if (j != static_cast<int>(i) && m <= kChangeWalk) s.near_by.push_back({j, m});
                }
            }
    }
    return n;
}

Answer plan(const Network& n, const Query& q) {
    Answer out;
    const double speed = (std::max)(q.walk_speed, 0.2f);
    const float detour = (std::max)(q.detour, 1.f);
    const double t0 = wrapped(q.at_s);
    const auto secs = [&](float m) { return static_cast<double>(m) / speed; };

    // on foot, all of it
    {
        Leg l;
        l.walk = true;
        l.a[0] = q.from[0], l.a[1] = q.from[1], l.b[0] = q.to[0], l.b[1] = q.to[1];
        l.metres = straight(q.from[0], q.from[1], q.to[0], q.to[1]) * detour;
        l.start_s = t0, l.end_s = t0 + secs(l.metres);
        out.walk.start_s = out.walk.leave_by_s = l.start_s, out.walk.end_s = l.end_s, out.walk.walk_m = l.metres;
        out.walk.legs.push_back(std::move(l));
    }
    out.walk_is_best = true;

    // the metres from where they are to each stop, and from each to where they go (-1: too far)
    std::vector<char> served(n.stops.size(), 0); // (one that is only gone past is no stop)
    for (const auto& p : n.patterns)
        for (const auto& c : p.calls)
            if (c.stops) served[static_cast<std::size_t>(c.stop)] = 1;
    const auto reach = [&](const float at[2]) {
        std::vector<float> m(n.stops.size(), -1.f);
        float nearest = std::numeric_limits<float>::max();
        for (std::size_t i = 0; i < n.stops.size(); ++i)
            if (n.stops[i].has_pos && served[i]) nearest = (std::min)(nearest, m[i] = straight(at[0], at[1], n.stops[i].x, n.stops[i].y) * detour);
        const float most = (std::max)(q.max_walk, nearest + 150.f); // (its pair across the street too)
        for (float& v : m)
            if (v > most) v = -1.f;
        return m;
    };
    const auto from_m = reach(q.from), to_m = reach(q.to);
    const auto cost_of = [&](double end, float walked, int changes) { return end + kWalkCost * secs(walked) + kChangeCost * changes; };

    std::map<std::string, Found> found; // by the lines taken
    const auto keep = [&](const Found& f) {
        std::string key = n.patterns[static_cast<std::size_t>(f.ride[0].pattern)].line;
        if (f.rides == 2) key += '\n' + n.patterns[static_cast<std::size_t>(f.ride[1].pattern)].line;
        auto& was = found[key];
        if (f.cost < was.cost) was = f;
    };

    // The first bus: for every stop it gets to, from where it is best to board
    std::vector<std::vector<Label>> labels(n.stops.size());
    for (std::size_t pi = 0; pi < n.patterns.size(); ++pi) {
        const auto& p = n.patterns[pi];
        std::vector<std::pair<Ride, float>> on; // where it may be boarded: none that leaves later and is farther
        for (std::size_t c = 0; c < p.calls.size(); ++c) {
            const auto& call = p.calls[c];
            const auto si = static_cast<std::size_t>(call.stop);
            if (call.stops) {
                const Ride* best = nullptr;
                Label l;
                for (const auto& [r, walked] : on) {
                    const double end = r.dep_s + call.arr, cost = cost_of(end, walked, 0);
                    if (cost < l.cost && n.patterns[pi].calls[static_cast<std::size_t>(r.board)].stop != call.stop) l.cost = cost, l.ride = r, l.walked = walked, best = &r;
                }
                if (best) {
                    l.ride.alight = static_cast<int>(c);
                    l.ride.get_off = l.ride.dep_s + call.arr;
                    if (to_m[si] >= 0.f) {
                        Found f;
                        f.ride[0] = l.ride, f.rides = 1;
                        f.cost = cost_of(l.ride.get_off + secs(to_m[si]), l.walked + to_m[si], 0);
                        keep(f);
                    }
                    // To change here, the one that walks more and comes sooner may catch a bus the best one misses: of a line,
                    // all those that no other of it beats at both
                    auto& ls = labels[si];
                    for (const auto& [r, walked] : on) {
                        if (p.calls[static_cast<std::size_t>(r.board)].stop == call.stop) continue;
                        Label q2;
                        q2.ride = r, q2.walked = walked;
                        q2.ride.alight = static_cast<int>(c), q2.ride.get_off = r.dep_s + call.arr;
                        q2.cost = cost_of(q2.ride.get_off, walked, 0);
                        const auto mine = [&](const Label& o) { return n.patterns[static_cast<std::size_t>(o.ride.pattern)].line == p.line; };
                        if (std::any_of(ls.begin(), ls.end(), [&](const Label& o) { return mine(o) && o.ride.get_off <= q2.ride.get_off && o.walked <= q2.walked; })) continue;
                        ls.erase(std::remove_if(ls.begin(), ls.end(), [&](const Label& o) { return mine(o) && q2.ride.get_off <= o.ride.get_off && q2.walked <= o.walked; }), ls.end());
                        ls.insert(std::upper_bound(ls.begin(), ls.end(), q2, [](const Label& a, const Label& b) { return a.cost < b.cost; }), q2);
                        if (ls.size() > kLabels) ls.pop_back();
                    }
                }
                if (from_m[si] >= 0.f && c + 1 < p.calls.size()) {
                    Ride r;
                    const double there = t0 + secs(from_m[si]) + q.change;
                    r.dep_s = first_from(p, call.dep, there, r.dep);
                    r.get_on = r.dep_s + call.dep;
                    if (r.dep_s < kNever && r.get_on - there <= q.max_wait) {
                        r.pattern = static_cast<int>(pi), r.board = static_cast<int>(c);
                        on.push_back({r, from_m[si]});
                    }
                }
            }
        }
    }

    // The second
    for (std::size_t pi = 0; pi < n.patterns.size(); ++pi) {
        const auto& p = n.patterns[pi];
        int off = -1; // the best of its later stops to get off at
        double off_cost = kNever;
        for (std::size_t c = p.calls.size(); c-- > 0;) {
            const auto& call = p.calls[c];
            if (!call.stops) continue;
            if (off >= 0)
                for (const auto& [sj, m] : n.stops[static_cast<std::size_t>(call.stop)].near_by)
                    for (const auto& l : labels[static_cast<std::size_t>(sj)]) {
                        if (n.patterns[static_cast<std::size_t>(l.ride.pattern)].line == p.line) continue;
                        const float walk = m * detour;
                        const double there = l.ride.get_off + secs(walk) + q.change;
                        Ride r;
                        r.dep_s = first_from(p, call.dep, there, r.dep);
                        r.get_on = r.dep_s + call.dep;
                        if (r.dep_s >= kNever || r.get_on - there > q.max_wait) continue;
                        r.pattern = static_cast<int>(pi), r.board = static_cast<int>(c), r.alight = off;
                        r.get_off = r.dep_s + p.calls[static_cast<std::size_t>(off)].arr;
                        const float last = to_m[static_cast<std::size_t>(p.calls[static_cast<std::size_t>(off)].stop)];
                        Found f;
                        f.ride[0] = l.ride, f.ride[1] = r, f.rides = 2;
                        f.cost = cost_of(r.get_off + secs(last), l.walked + walk + last, 1);
                        keep(f);
                    }
            if (const float m = to_m[static_cast<std::size_t>(call.stop)]; m >= 0.f) {
                const double cost = cost_of(call.arr + secs(m), m, 0);
                if (cost < off_cost) off_cost = cost, off = static_cast<int>(c);
            }
        }
    }

    // Out of what was found, in order: none that is only a longer way with a line already there
    std::vector<Found> best;
    for (const auto& [key, f] : found) best.push_back(f);
    std::stable_sort(best.begin(), best.end(), [](const Found& a, const Found& b) { return a.cost < b.cost; });
    std::vector<std::string> direct;
    for (const auto& f : best) {
        if (out.buses.size() >= 3) break;
        const auto line = [&](int i) -> const std::string& { return n.patterns[static_cast<std::size_t>(f.ride[i].pattern)].line; };
        if (f.rides == 2 && std::any_of(direct.begin(), direct.end(), [&](const std::string& s) { return s == line(0) || s == line(1); })) continue;
        Option o;
        o.start_s = t0;
        o.changes = f.rides - 1;
        double t = t0;
        float at[3] = {q.from[0], q.from[1], 0.f};
        std::string name;
        bool exact = true;
        const auto walk_to = [&](const float to[3], const std::string& to_name, bool to_exact, float metres) {
            if (metres < 1.f) return;
            Leg l;
            l.walk = true;
            l.metres = metres, l.start_s = t, l.end_s = t + secs(metres);
            l.from = name, l.to = to_name, l.exact = exact && to_exact;
            std::copy(at, at + 3, l.a), std::copy(to, to + 3, l.b);
            t = l.end_s;
            o.walk_m += metres;
            o.legs.push_back(std::move(l));
        };
        for (int i = 0; i < f.rides; ++i) {
            const auto& r = f.ride[i];
            const auto& p = n.patterns[static_cast<std::size_t>(r.pattern)];
            const auto& ca = p.calls[static_cast<std::size_t>(r.board)];
            const auto& a = n.stops[static_cast<std::size_t>(ca.stop)];
            const auto& b = n.stops[static_cast<std::size_t>(p.calls[static_cast<std::size_t>(r.alight)].stop)];
            const float pa[3] = {a.x, a.y, a.z};
            const bool same = i > 0 && n.patterns[static_cast<std::size_t>(f.ride[i - 1].pattern)].calls[static_cast<std::size_t>(f.ride[i - 1].alight)].stop == ca.stop;
            if (!same) walk_to(pa, a.name, a.exact, straight(at[0], at[1], a.x, a.y) * detour);
            if (i == 0) o.leave_by_s = (std::max)(t0, r.get_on - q.change - (t - t0));
            Leg l;
            l.start_s = r.get_on, l.end_s = r.get_off;
            l.from = a.name, l.to = b.name, l.exact = a.exact && b.exact;
            l.a[0] = a.x, l.a[1] = a.y, l.a[2] = a.z, l.b[0] = b.x, l.b[1] = b.y, l.b[2] = b.z;
            l.line = p.line, l.variant = p.variant, l.terminus = p.terminus, l.tour = p.deps[static_cast<std::size_t>(r.dep)].tour;
            l.pattern = r.pattern, l.trip_index = p.trip_index, l.departure_s = p.deps[static_cast<std::size_t>(r.dep)].s;
            l.board = r.board, l.alight = r.alight, l.board_id = a.id, l.alight_id = b.id;
            for (int c = r.board + 1; c <= r.alight; ++c) l.stop_count += p.calls[static_cast<std::size_t>(c)].stops ? 1 : 0;
            int dep = -1;
            if (const double next = first_from(p, ca.dep, r.get_on + 1.0, dep); next < kNever && next + ca.dep - r.get_on <= q.max_wait) l.next_s = next + ca.dep;
            t = r.get_off;
            at[0] = b.x, at[1] = b.y, at[2] = b.z;
            name = b.name, exact = b.exact;
            o.legs.push_back(std::move(l));
        }
        const float to[3] = {q.to[0], q.to[1], 0.f};
        walk_to(to, {}, true, straight(at[0], at[1], to[0], to[1]) * detour);
        o.end_s = t;
        // (as much walking as without the bus, and later)
        if (o.end_s >= out.walk.end_s && o.walk_m > 0.8f * out.walk.walk_m) continue;
        if (o.end_s < out.walk.end_s) out.walk_is_best = false;
        if (f.rides == 1) direct.push_back(line(0));
        out.buses.push_back(std::move(o));
    }
    return out;
}

} // namespace omsi::trip
