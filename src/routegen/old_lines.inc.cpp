// Part of osm_data.cpp: the lines of another year (old_lines.hpp).

namespace {

constexpr const char* kHistorical = "https://overpass-api.openhistoricalmap.org/api/interpreter";

// The past does not change: an answer is good for a year. Only the first server keeps OpenStreetMap's.
std::string ask_past(const std::string& query, bool historical, std::string& err, const std::atomic<bool>* stop) {
    const std::string kept = (historical ? "ohm " : "past ") + query;
    if (auto t = kept_answer(kept, historical ? 30 : 365); !t.empty()) return t;
    const char* const host = historical ? kHistorical : kHosts[0];
    err = historical ? "OpenHistoricalMap" : "OpenStreetMap";
    for (int k = 0; k < 4 && !no_servers(); ++k) {
        for (int w = 0; k && w < 25 * k; ++w) {
            if (stop && *stop) return {};
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        if (stop && *stop) return {};
        if (!historical) {
            std::lock_guard<std::mutex> lk(g_servers_mu);
            read_rests();
            if (g_until[0] > static_cast<long long>(std::time(nullptr))) return {}; // (it asked to be left alone)
        }
        const auto r = http::http_post(widen(host), "data=" + url_escape(query), std::wstring(L"Content-Type: application/x-www-form-urlencoded\r\n") + kUa);
        std::string t(r.body.begin(), r.body.end());
        if (r.status == 200 && !t.empty() && t[0] == '{' && t.find("\"elements\"") != std::string::npos && t.find("runtime error") == std::string::npos) {
            keep_answer(kept, t);
            err.clear();
            return t;
        }
        log::info(std::string("overpass ") + host + " (the past) -> " + std::to_string(r.status) + " " + r.error + " " + why_not(t));
        if (historical) continue;
        if (const long long asked = rest_asked(r.retry_after, t); asked > 0) {
            std::lock_guard<std::mutex> lk(g_servers_mu);
            g_until[0] = (std::max)(g_until[0], static_cast<long long>(std::time(nullptr)) + asked);
            write_rests();
            return {};
        }
    }
    return {};
}
std::string in_year(int year) { // (what there is of 2012 is of its end)
    return "[date:\"" + std::to_string(year) + (year == kPastFrom ? "-12-20" : "-07-01") + "T00:00:00Z\"]";
}
int year_in(const std::string& date, int none) {
    const int y = std::atoi(date.c_str());
    return y > 1000 && y < 3000 ? y : none;
}

// From when until when a file's timetable goes. 0, 0: it does not say.
std::pair<int, int> years_of(const fs::path& zip) {
    Zip z(zip);
    int a = 9999, b = 0;
    const auto day = [&](const std::string& s) {
        if (const int y = s.size() >= 8 ? std::atoi(s.substr(0, 4).c_str()) : 0; y > 1990 && y < 2100) a = (std::min)(a, y), b = (std::max)(b, y);
    };
    if (z.ok) z.table("calendar.txt", {"start_date", "end_date"}, [&](const auto& r) { day(r[0]), day(r[1]); return true; });
    if (z.ok) z.table("calendar_dates.txt", {"date"}, [&](const auto& r) { day(r[0]); return true; });
    return b ? std::pair{a, b} : std::pair{0, 0};
}

// A route whose streets were put in no order: end to end by the corners they share, the longest run there is.
std::vector<V2d> joined_up(const OsmData& d, const ORelation& r, const Frame& fr, double& all) {
    const auto length = [](const std::vector<V2d>& v) {
        double m = 0;
        for (std::size_t i = 1; i < v.size(); ++i) m += len(v[i] - v[i - 1]);
        return m;
    };
    std::vector<const OWay*> ways;
    std::set<std::int64_t> had;
    for (const auto& m : r.members)
        if (const auto w = d.ways.find(m.ref); m.type == 'w' && m.role.find("platform") == std::string::npos && w != d.ways.end() && w->second.nodes.size() > 1 && had.insert(m.ref).second) ways.push_back(&w->second);
    std::vector<char> used(ways.size(), 0);
    std::vector<V2d> best;
    all = 0;
    for (std::size_t s = 0; s < ways.size(); ++s) {
        if (used[s]) continue;
        used[s] = 1;
        std::deque<std::int64_t> run(ways[s]->nodes.begin(), ways[s]->nodes.end());
        for (const bool on : {true, false}) // (from its end onwards, then from its start backwards)
            for (bool more = true; more;) {
                more = false;
                const auto tip = on ? run.back() : run.front();
                for (const bool as_drawn : {true, false}) {
                    for (std::size_t i = 0; i < ways.size() && !more; ++i) {
                        if (used[i]) continue;
                        auto n = ways[i]->nodes;
                        if (!as_drawn) std::reverse(n.begin(), n.end());
                        if ((on ? n.front() : n.back()) != tip) continue;
                        used[i] = 1, more = true;
                        if (on) run.insert(run.end(), n.begin() + 1, n.end());
                        else run.insert(run.begin(), n.begin(), n.end() - 1);
                    }
                    if (more) break;
                }
            }
        std::vector<V2d> v;
        for (const auto n : run)
            if (const auto i = d.nodes.find(n); i != d.nodes.end())
                if (const V2d p = fr.to_plane(i->second.lat, i->second.lon); v.empty() || len(p - v.back()) > 0.2) v.push_back(p);
        const double m = length(v);
        all += m;
        if (m > length(best)) best = std::move(v);
    }
    return best;
}
double away_from(const std::vector<V2d>& v, V2d p) {
    double q = 1e9;
    for (std::size_t i = 1; i < v.size(); ++i) {
        const V2d e = v[i] - v[i - 1];
        const double n = e.x * e.x + e.y * e.y, t = n > 0 ? (std::clamp)(((p.x - v[i - 1].x) * e.x + (p.y - v[i - 1].y) * e.y) / n, 0.0, 1.0) : 0.0;
        q = (std::min)(q, len(p - (v[i - 1] + e * t)));
    }
    return q;
}
// The way there and the way back drawn as one ring: cut at its two ends. False: it goes round something, or it is no ring.
bool cut_ring(const std::vector<V2d>& ring, std::vector<V2d>& there, std::vector<V2d>& back) {
    if (ring.size() < 8 || len(ring.front() - ring.back()) > 60) return false;
    const auto farthest = [&](V2d p) {
        std::size_t k = 0;
        for (std::size_t i = 0; i < ring.size(); ++i)
            if (len(ring[i] - p) > len(ring[k] - p)) k = i;
        return k;
    };
    const std::size_t a = farthest(ring.front()), b = farthest(ring[a]), lo = (std::min)(a, b), hi = (std::max)(a, b);
    if (lo == hi) return false;
    there.assign(ring.begin() + static_cast<std::ptrdiff_t>(lo), ring.begin() + static_cast<std::ptrdiff_t>(hi) + 1);
    back.assign(ring.begin() + static_cast<std::ptrdiff_t>(hi), ring.end());
    back.insert(back.end(), ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(lo) + 1);
    std::size_t beside = 0;
    for (const V2d p : there) beside += away_from(back, p) <= 80;
    return beside * 10 > there.size() * 7;
}

// The old timetables that come with the editor (assets/old_lines), as GTFS files.
std::vector<fs::path> old_files_here() {
    wchar_t b[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
    std::vector<fs::path> v;
    if (n == 0 || n >= std::size(b)) return v;
    std::error_code ec;
    for (fs::path d = fs::path(b).parent_path(); !d.empty(); d = d.parent_path()) { // (beside the program, or the source's own)
        if (fs::is_directory(d / "assets" / "old_lines", ec)) {
            for (const auto& e : fs::directory_iterator(d / "assets" / "old_lines", ec))
                if (e.path().extension() == ".zip") v.push_back(e.path());
            break;
        }
        if (d == d.parent_path()) break;
    }
    std::sort(v.begin(), v.end());
    return v;
}

} // namespace

void search_old_lines(const std::string& where, const std::string& line, int year, const fs::path& cache, const std::shared_ptr<OldSweep>& s) {
    const auto say = [&](const std::string& t) {
        std::lock_guard<std::mutex> lk(s->mu);
        s->now = t;
    };
    std::string err;
    const auto hits = find_cities(where, err);
    if (hits.empty()) {
        std::lock_guard<std::mutex> lk(s->mu);
        s->error = err;
        return;
    }
    const CityHit& city = hits[0];
    const auto rule = line_query(city, line);
    const std::string want = ref_key(line);
    const auto add = [&](const std::string& t, int from) {
        OsmData d;
        if (t.empty() || !parse_osm_json(t, d)) return;
        std::vector<std::pair<int, OldLine>> all;
        for (const auto& [id, r] : d.rels) {
            OldLine o;
            o.v = variant_of(r), o.from = from, o.year = year;
            o.since = tag(r.tags, "start_date"), o.until = tag(r.tags, "end_date");
            if (from == 1 && (year_in(o.since, 0) > year || year_in(o.until, 9999) < year)) continue;
            if (from == 1 && o.since.empty() && o.until.empty()) continue; // (it does not say when)
            if (r.members.empty()) continue;
            if (o.v.ref.empty()) o.v.ref = o.v.name.substr(0, o.v.name.find(':'));
            const int k = want.empty() ? 0 : rank_of(o.v.ref, o.v.name + " " + tag(r.tags, "local_ref"), want);
            if (k > 3) continue;
            o.v.place = city.name, o.v.cc = city.cc;
            all.emplace_back(k, std::move(o));
        }
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
            return std::tie(a.first, a.second.v.op, a.second.v.ref, a.second.v.name, a.second.v.osm_id) < std::tie(b.first, b.second.v.op, b.second.v.ref, b.second.v.name, b.second.v.osm_id);
        });
        if (all.size() > 400) all.resize(400);
        std::lock_guard<std::mutex> lk(s->mu);
        for (auto& [k, o] : all) s->lines.push_back(std::move(o));
        ++s->version;
    };
    const auto silent = [&](const std::string& who) {
        std::lock_guard<std::mutex> lk(s->mu);
        s->silent.push_back(who);
    };
    const auto from_file = [&](const fs::path& zip, int a, int b) {
        std::string e;
        auto v = search_gtfs(zip, line, &city, e);
        std::lock_guard<std::mutex> lk(s->mu);
        for (auto& l : v) {
            OldLine o;
            l.gtfs_zip = zip;
            if (l.place.empty()) l.place = city.name;
            if (l.cc.empty()) l.cc = city.cc;
            o.v = std::move(l), o.from = 2, o.year = year, o.since = std::to_string(a), o.until = std::to_string(b);
            s->lines.push_back(std::move(o));
            if (s->lines.size() > 900) break;
        }
        ++s->version;
    };
    // the ones that come with the editor, for the years around theirs too: nothing else is left of them
    for (const auto& f : old_files_here()) {
        const auto [a, b] = years_of(f);
        if (!a || year < a - 3 || year > b + 3) continue;
        std::error_code ec;
        fs::create_directories(cache, ec);
        const auto kept = cache / f.filename(); // (the map remembers where its line came from: not in the editor's own folder)
        fs::copy_file(f, kept, fs::copy_options::overwrite_existing, ec);
        from_file(ec ? f : kept, a, b);
    }
    if (year >= kPastFrom) {
        say("OpenStreetMap, " + std::to_string(year));
        const auto t = ask_past("[out:json][timeout:90]" + in_year(year) + ";(" + rule("bus|trolleybus|minibus") + ");out body;", false, err, &s->stop);
        if (t.empty()) silent(err);
        add(t, 0);
    }
    if (s->stop) return;
    say("OpenHistoricalMap, " + std::to_string(year));
    {
        const auto t = ask_past("[out:json][timeout:60];(" + rule("bus|trolleybus|minibus|tram") + ");out body;", true, err, &s->stop);
        if (t.empty()) silent(err);
        add(t, 1);
    }
    // the files withdrawn from the catalogue: the ones of a town before a whole region's, no more than a few
    std::string none;
    auto feeds = year < 2010 ? std::vector<Feed>{} : find_feeds(city, cache, none, true); // (none in it is as old as that)
    if (feeds.size() > 6) feeds.resize(6);
    for (const auto& f : feeds) {
        if (s->stop) return;
        say(f.provider);
        s->bytes = 0;
        std::string e;
        const auto zip = download_feed(f, cache, e, s->bytes, s->stop);
        if (zip.empty()) continue; // (many are really gone)
        const auto [a, b] = years_of(zip);
        if (year < a || year > b) continue;
        from_file(zip, a, b);
    }
    say({});
}

std::vector<LineVariant> take_old_line(const OldLine& l, const fs::path& dir, std::string& err) {
    err.clear();
    if (l.from == 2) return {l.v};
    const std::string id = std::to_string(l.v.osm_id);
    const auto t = ask_past("[out:json][timeout:90]" + (l.from == 0 ? in_year(l.year) : std::string()) + ";relation(" + id + ")->.r;.r out body;.r >->.m;.m out body qt;way(r.r)->.w;node(around.w:25)[highway=bus_stop];out body qt;", l.from == 1, err, nullptr);
    if (t.empty()) return err = std::string(tr_lit("No respondió: ")) + err, std::vector<LineVariant>{};
    OsmData d;
    if (!parse_osm_json(t, d) || !d.rels.count(l.v.osm_id)) return err = tr_lit("Respuesta ilegible de OpenStreetMap"), std::vector<LineVariant>{};
    ORelation r = d.rels.at(l.v.osm_id);
    bool both = false; // the way there and the way back in one
    for (auto& m : r.members) {
        both |= m.type == 'w' && (m.role.rfind("forward", 0) == 0 || m.role.rfind("backward", 0) == 0);
        if (m.type != 'w') continue;
        if (auto w = d.ways.find(m.ref); w != d.ways.end() && tag(w->second.tags, "highway").empty() && !tag(w->second.tags, "railway").empty())
            w->second.tags.emplace_back("highway", "residential"); // (tracks of a tram: the bus goes by their street)
    }
    if (d.nodes.empty()) return err = tr_lit("Ese recorrido no tiene calles dibujadas"), std::vector<LineVariant>{};
    OwnLine o;
    o.id = std::string(l.from ? "ohm" : "osm") + id + "-" + std::to_string(l.year);
    o.ref = l.v.ref, o.op = l.v.op.empty() ? l.v.network : l.v.op, o.place = l.v.place, o.cc = l.v.cc;
    o.name = (l.v.name.empty() ? l.v.ref : l.v.name) + " (" + std::to_string(l.year) + ")";
    OwnDrawn w;
    double la = 0, lo = 0;
    for (const auto& [k, n] : d.nodes) la += n.lat, lo += n.lon;
    la /= static_cast<double>(d.nodes.size()), lo /= static_cast<double>(d.nodes.size());
    w.fr.set_origin(la, lo);
    w.left = left_side(place_code(la, lo, lower(l.v.cc)));
    std::map<std::int64_t, std::string> pole; // the relation's own stops, those with no name after the next one drawn
    const auto spot = [&](const OMember& m, V2d& p) {
        if (m.type == 'n') {
            const auto n = d.nodes.find(m.ref);
            return n != d.nodes.end() && (p = w.fr.to_plane(n->second.lat, n->second.lon), true);
        }
        const auto y = d.ways.find(m.ref);
        if (m.type != 'w' || y == d.ways.end()) return false;
        int k = 0;
        V2d c{};
        for (const auto i : y->second.nodes)
            if (const auto n = d.nodes.find(i); n != d.nodes.end()) c = c + w.fr.to_plane(n->second.lat, n->second.lon), ++k;
        return k > 0 && (p = c * (1.0 / k), true);
    };
    std::vector<V2d> drawn[2];
    bool ring = false;
    for (int k = 0; k < (both || ring ? 2 : 1); ++k) {
        ORelation q = r;
        if (both) std::erase_if(q.members, [&](const OMember& m) { return m.type == 'w' && m.role.rfind(k ? "forward" : "backward", 0) == 0; });
        if (k) std::reverse(q.members.begin(), q.members.end());
        auto& way = w.way[k];
        // (streets that do not meet, a kilometre apart: the longest stretch is the line)
        std::vector<V2d> now;
        const auto length = [](const std::vector<V2d>& v) {
            double m = 0;
            for (std::size_t i = 1; i < v.size(); ++i) m += len(v[i] - v[i - 1]);
            return m;
        };
        const auto close = [&] {
            if (length(now) > length(way.shape)) way.shape = now;
            now.clear();
        };
        for (const auto n : route_nodes(d, q)) {
            const auto i = d.nodes.find(n);
            if (i == d.nodes.end()) continue;
            const V2d p = w.fr.to_plane(i->second.lat, i->second.lon);
            if (!now.empty() && len(p - now.back()) > 1000) close();
            if (now.empty() || len(p - now.back()) > 0.2) now.push_back(p);
        }
        close();
        if (k == 0 && !both) {
            double all = 0;
            auto run = joined_up(d, q, w.fr, all);
            if (length(way.shape) < 0.6 * all && length(run) > 1.2 * length(way.shape)) {
                ring = cut_ring(run, drawn[0], drawn[1]);
                if (!ring) way.shape = std::move(run);
            }
        }
        if (ring) way.shape = drawn[k];
        way.metres = length(way.shape);
        if (way.metres < 300) {
            way = {};
            continue;
        }
        const auto put = [&](V2d p, const std::string& name, double far_) {
            OwnDrawn::Stop st;
            double away = 0;
            if (!put_on_way(way.shape, p, w.left, 0, st, away) || away > far_) return;
            for (auto& o2 : way.stops)
                if (std::fabs(o2.at - st.at) < 45) { // (a stop and its platform are one)
                    if (o2.name.empty()) o2.name = name;
                    return;
                }
            st.name = name;
            way.stops.push_back(std::move(st));
        };
        for (const auto& m : q.members) {
            const bool stop = m.role.find("stop") != std::string::npos, plat = m.role.find("platform") != std::string::npos;
            if (!stop && !plat && m.type != 'n') continue;
            if (both && m.role.rfind(k ? "forward" : "backward", 0) == 0) continue;
            V2d p;
            if (!spot(m, p) || (ring && away_from(drawn[k], p) > away_from(drawn[1 - k], p) + 0.5)) continue;
            const Tags* tg = m.type == 'n' ? &d.nodes.at(m.ref).tags : &d.ways.at(m.ref).tags;
            put(p, tag(*tg, "name"), 60);
        }
        if (way.stops.size() < 3) // (it has none of its own: the ones there were on its streets, on its side)
            for (const auto& [i, n] : d.nodes)
                if (tag(n.tags, "highway") == "bus_stop") {
                    const V2d p = w.fr.to_plane(n.lat, n.lon);
                    OwnDrawn::Stop st;
                    double away = 0;
                    if (put_on_way(way.shape, p, w.left, 0, st, away) && len(st.pole - p) <= len(st.on * 2.0 - st.pole - p)) put(p, tag(n.tags, "name"), 25);
                }
        // both its ends are stops, and where none is known, one every 400 m
        std::sort(way.stops.begin(), way.stops.end(), [](const auto& a, const auto& b) { return a.at < b.at; });
        if (way.stops.size() < 3) {
            way.stops.clear();
            const int n = (std::max)(1, static_cast<int>(std::lround(way.metres / 400)));
            double s = 0, next = 0;
            for (std::size_t i = 1; i < way.shape.size(); ++i) {
                const double e = len(way.shape[i] - way.shape[i - 1]);
                for (; next <= s + e + 0.01 && static_cast<int>(way.stops.size()) <= n; next += way.metres / n) put(way.shape[i - 1] + (way.shape[i] - way.shape[i - 1]) * (e > 0 ? (std::min)(1.0, (next - s) / e) : 0), {}, 5);
                s += e;
            }
        }
        if (!way.stops.empty()) {
            auto &a = way.stops.front(), &b = way.stops.back();
            if (a.name.empty() && !k) a.name = l.v.from;
            if (b.name.empty() && !k) b.name = l.v.to;
            if (a.name.empty() && k) a.name = l.v.to;
            if (b.name.empty() && k) b.name = l.v.from;
        }
    }
    if (w.way[0].shape.empty() && w.way[1].shape.empty()) return err = tr_lit("Ese recorrido no tiene calles dibujadas"), std::vector<LineVariant>{};
    const fs::path zip = dir / (o.id + ".zip");
    if (!write_own(zip, o, w, err)) return {};
    auto v = own_variants(zip, o, w);
    if (v.empty()) err = tr_lit("Ese recorrido no tiene calles dibujadas");
    return v;
}
