// Part of osm_data.cpp: a line's real departures (gtfs_times.hpp).

namespace {

int day_of(const std::string& ymd) { // 0 Monday .. 6 Sunday
    if (ymd.size() < 8) return -1;
    const int y = std::atoi(ymd.substr(0, 4).c_str()), m = std::atoi(ymd.substr(4, 2).c_str()), d = std::atoi(ymd.substr(6, 2).c_str());
    if (y < 1980 || m < 1 || m > 12 || d < 1 || d > 31) return -1;
    const std::chrono::sys_days s = std::chrono::year{y} / m / d;
    return static_cast<int>(std::chrono::weekday{s}.iso_encoding()) - 1;
}

int seconds_of(const char* p, const char* e) { // "25:10:00" (past midnight), " 5:07:00"
    int v[3]{}, k = 0;
    bool any = false;
    for (; p < e; ++p) {
        if (*p >= '0' && *p <= '9') v[k] = v[k] * 10 + (*p - '0'), any = true;
        else if (*p == ':' && k < 2) ++k;
    }
    return any && k ? v[0] * 3600 + v[1] * 60 + v[2] : -1;
}

struct Service {
    int days = 0;
    std::string from, to;
};

std::map<std::string, Service> services_of(Zip& z) {
    std::map<std::string, Service> out;
    z.table("calendar.txt", {"service_id", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday", "start_date", "end_date"}, [&](const auto& r) {
        auto& s = out[r[0]];
        for (int i = 0; i < 7; ++i)
            if (r[static_cast<std::size_t>(i) + 1] == "1") s.days |= 1 << i;
        s.from = r[8], s.to = r[9];
        return true;
    });
    // (some agencies only list the dates: the days of the week most of which it runs on)
    std::map<std::string, std::set<std::string>> dates;
    std::set<std::string> all;
    z.table("calendar_dates.txt", {"service_id", "date", "exception_type"}, [&](const auto& r) {
        if (r[2] == "1" && day_of(r[1]) >= 0) dates[r[0]].insert(r[1]), all.insert(r[1]);
        return true;
    });
    int there[7]{};
    for (const auto& d : all) ++there[day_of(d)];
    for (const auto& [id, v] : dates) {
        auto& s = out[id];
        if (s.days) continue; // (exceptions to its week)
        int n[7]{};
        for (const auto& d : v) ++n[day_of(d)];
        for (int i = 0; i < 7; ++i)
            if (n[i] && n[i] * 2 >= there[i]) s.days |= 1 << i;
        if (!s.days && v.size() >= 5) // (never the most of any: the days it runs at all)
            for (int i = 0; i < 7; ++i)
                if (n[i]) s.days |= 1 << i;
        s.from = *v.begin(), s.to = *v.rbegin();
    }
    return out;
}

} // namespace

std::map<std::string, LineTimes> gtfs_times(const fs::path& zip, const std::vector<std::string>& trips, const std::function<bool()>& stop) {
    std::map<std::string, LineTimes> out;
    std::error_code ec;
    const std::string file = "salidas3|" + path_utf8(zip.filename()) + "|" + std::to_string(fs::file_size(zip, ec)) + "|" +
                             std::to_string(fs::last_write_time(zip, ec).time_since_epoch().count()) + "|"; // (a line of one's own changes and may weigh the same)
    std::set<std::string> want;
    for (const auto& t : trips) {
        const auto k = kept_answer(file + t, 3650);
        if (k.empty()) {
            want.insert(t);
            continue;
        }
        std::istringstream in(k);
        LineTimes l;
        std::string head;
        std::getline(in, head);
        if (const auto c = head.find(' '); c != std::string::npos) l.from = head.substr(0, c), l.to = head.substr(c + 1);
        for (Departure d; in >> d.at >> d.run >> d.days >> d.block;) l.v.push_back(d);
        out[t] = std::move(l);
    }
    if (want.empty()) return out;
    const auto t0 = std::chrono::steady_clock::now();
    Zip z(zip);
    if (!z.ok) return out;
    const auto services = services_of(z);
    // the way each one stands for: its route, direction and shape
    using Way = std::tuple<std::string, std::string, std::string>;
    std::map<Way, std::vector<std::string>> ways; // -> the trips asked for
    const auto nameless = [](const Way& w) { return std::get<1>(w).empty() && std::get<2>(w).empty(); }; // (there and back look alike: told apart by their ends)
    const std::vector<std::string> cols = {"trip_id", "route_id", "direction_id", "shape_id", "trip_headsign", "service_id", "block_id"};
    const auto way_of = [](const std::vector<std::string>& r) { return Way{r[1], r[2], r[3].empty() ? r[4] : r[3]}; };
    z.table("trips.txt", cols, [&](const auto& r) {
        if (want.count(r[0])) ways[way_of(r)].push_back(r[0]);
        return true;
    });
    struct Run {
        const Way* way;
        const Service* s;
        int lo = INT_MAX, hi = INT_MIN;
        int block = 0;
        int q0 = INT_MAX, q1 = INT_MIN; // the numbers of its first and last stop
        std::string first, last;        // their ids, for the nameless
    };
    std::unordered_map<std::string, Run> runs;
    z.table("trips.txt", cols, [&](const auto& r) {
        const auto w = ways.find(way_of(r));
        const auto s = services.find(r[5]);
        if (w != ways.end() && s != services.end() && s->second.days) {
            auto& x = runs[r[0]];
            x.way = &w->first, x.s = &s->second;
            x.block = r[6].empty() ? 0 : 1 + static_cast<int>(std::hash<std::string>{}(r[6]) % 0x7FFFFFF0u);
        }
        return true;
    });
    if (stop && stop()) return out;
    // (a city's stop_times.txt has over a gigabyte: only the two columns wanted, without taking the rows apart)
    std::string last;
    Run* on = nullptr;
    z.lines("stop_times.txt", {"trip_id", "departure_time", "arrival_time", "stop_id", "stop_sequence"}, [&](const std::string_view* f) {
        if (f[0] != last) {
            last = f[0];
            const auto i = runs.find(last);
            on = i == runs.end() ? nullptr : &i->second;
        }
        if (on) {
            const auto& t = f[1].empty() ? f[2] : f[1];
            if (const int s = seconds_of(t.data(), t.data() + t.size()); s >= 0) on->lo = (std::min)(on->lo, s), on->hi = (std::max)(on->hi, s);
            if (nameless(*on->way)) {
                const int q = std::atoi(std::string(f[4]).c_str());
                if (q < on->q0) on->q0 = q, on->first = f[3];
                if (q > on->q1) on->q1 = q, on->last = f[3];
            }
        }
        return !stop || !stop();
    });
    if (stop && stop()) return out;
    const auto ends_of = [&](const Run& r) { return nameless(*r.way) ? Way{std::get<0>(*r.way), std::string(), r.first + "|" + r.last} : *r.way; };
    std::map<Way, std::vector<std::string>> asked;
    for (const auto& [w, v] : ways)
        for (const auto& id : v) {
            const auto r = runs.find(id);
            asked[r == runs.end() ? w : ends_of(r->second)].push_back(id);
        }
    std::map<Way, LineTimes> found;
    const auto add = [&](const Run& r, int at, int block = 0) {
        auto& l = found[ends_of(r)];
        Departure d{at, (std::max)(60, r.hi - r.lo), r.s->days, block};
        for (; d.at >= 86400; d.at -= 86400) d.days = ((d.days << 1) | (d.days >> 6)) & 0x7F; // (the night after belongs to the next day)
        l.v.push_back(d);
        if (!r.s->from.empty() && (l.from.empty() || r.s->from < l.from)) l.from = r.s->from;
        if (r.s->to > l.to) l.to = r.s->to;
    };
    std::set<std::string> often; // the ones given as "every n minutes"
    z.table("frequencies.txt", {"trip_id", "start_time", "end_time", "headway_secs"}, [&](const auto& r) {
        const auto i = runs.find(r[0]);
        if (i == runs.end() || i->second.hi < i->second.lo) return true;
        const int a = seconds_of(r[1].data(), r[1].data() + r[1].size()), b = seconds_of(r[2].data(), r[2].data() + r[2].size()), h = std::atoi(r[3].c_str());
        if (a < 0 || h < 30) return true;
        often.insert(r[0]);
        for (int t = a; t < b; t += h) add(i->second, t);
        return true;
    });
    for (const auto& [id, r] : runs)
        if (r.hi >= r.lo && !often.count(id)) add(r, r.lo, r.block);
    for (auto& [w, l] : found) {
        // (the same bus listed for several services is one)
        std::map<std::array<int, 3>, int> one;
        for (const auto& d : l.v) one[{d.at / 60, d.run / 60, d.block}] |= d.days;
        l.v.clear();
        for (const auto& [k, days] : one) l.v.push_back({k[0] * 60, k[1] * 60, days, k[2]});
        std::string t = l.from + " " + l.to + "\n";
        for (const auto& d : l.v) t += std::to_string(d.at) + " " + std::to_string(d.run) + " " + std::to_string(d.days) + " " + std::to_string(d.block) + "\n";
        for (const auto& id : asked[w]) {
            keep_answer(file + id, t);
            out[id] = l;
        }
    }
    log::info("gtfs: departures of " + std::to_string(want.size()) + " ways, " + std::to_string(runs.size()) + " trips, " +
              std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
    return out;
}

std::vector<int> day_kinds(const std::vector<const LineTimes*>& of) {
    std::map<std::vector<int>, int> by; // what runs on a day -> the days
    std::vector<int> order;
    for (int b = 0; b < 7; ++b) {
        std::vector<int> k;
        for (std::size_t i = 0; i < of.size(); ++i)
            for (std::size_t j = 0; j < of[i]->v.size(); ++j)
                if (of[i]->v[j].days >> b & 1) k.push_back(static_cast<int>(i * 100000 + j));
        by[k] |= 1 << b;
    }
    for (const auto& [k, m] : by)
        if (!k.empty()) order.push_back(m);
    std::sort(order.begin(), order.end(), [](int a, int b) { return std::countr_zero(static_cast<unsigned>(a)) < std::countr_zero(static_cast<unsigned>(b)); });
    return order;
}

std::vector<std::vector<TourLeg>> plan_tours(const std::vector<const LineTimes*>& ways, int day_bit, const std::function<bool(int, int)>& follows, int longest,
                                              const std::function<bool(int, int)>& part) {
    std::vector<TourLeg> all;
    for (std::size_t i = 0; i < ways.size(); ++i)
        for (std::size_t j = 0; j < ways[i]->v.size(); ++j)
            if (ways[i]->v[j].days >> day_bit & 1) all.push_back({static_cast<int>(i), static_cast<int>(j)});
    const auto dep = [&](const TourLeg& l) -> const Departure& { return ways[static_cast<std::size_t>(l.trip)]->v[static_cast<std::size_t>(l.departure)]; };
    std::stable_sort(all.begin(), all.end(), [&](const TourLeg& a, const TourLeg& b) { return dep(a).at < dep(b).at; });
    std::vector<std::vector<TourLeg>> out;
    std::vector<int> free, on; // when each bus has ended its last way; its block
    for (const auto& l : all) {
        const int at = dep(l).at, block = dep(l).block;
        int best = -1; // the one that has waited longest
        int off = 1801;
        for (std::size_t b = 0; part && b < out.size(); ++b) // (the rest of a way: the bus that began it)
            if (const int q = std::abs(free[b] - at); q < off && on[b] == block && part(out[b].back().trip, l.trip)) best = static_cast<int>(b), off = q;
        const bool same = best >= 0;
        for (std::size_t b = 0; b < out.size() && !same; ++b)
            if (on[b] == block && (block ? free[b] <= at : free[b] + 120 <= at && at - free[b] <= longest) && (best < 0 || free[b] < free[static_cast<std::size_t>(best)]) && follows(out[b].back().trip, l.trip))
                best = static_cast<int>(b);
        if (best < 0) best = static_cast<int>(out.size()), out.emplace_back(), free.push_back(0), on.push_back(block);
        out[static_cast<std::size_t>(best)].push_back(l);
        free[static_cast<std::size_t>(best)] = at + dep(l).run;
    }
    return out;
}
