// Part of route_map_gen.cpp: the trains and the trams that run on the map's tracks, by the timetable as OMSI's own maps have
// them: a group of the ailists with a .zug, a track and a trip for each stretch of rails, and a line with its departures.
// They run through, from one end of the rails that are on the map to the other: no stations yet.

constexpr const char *kTrainGroup = "Feditor_Trenes", *kTramGroup = "Feditor_Tranvias", *kMetroGroup = "Feditor_Subtes";
namespace {
bool metro_kind(const Tags& t) { return tag(t, "railway") == "subway" || tag(t, "railway") == "monorail"; }
} // namespace

// What a track allows: its sign, or what is usual, and no more than its bend does (km/h).
double Gen::rail_speed(const Rail& r, std::size_t i) const {
    const bool tram = tag(r.e.tags, "railway") == "tram";
    double v = limit_of(r.e).kmh;
    if (v <= 0) v = tram ? (r.in_road[i] == 1 ? 35 : 45) : metro_kind(r.e.tags) ? 70 : 90;
    if (const double R = std::fabs(r.e.pieces[i].radius); R > 0) v = (std::min)(v, 3.6 * std::sqrt(0.9 * R));
    return (std::max)(10.0, std::floor(v / 5) * 5);
}

void Gen::write_trains(tt::TimeTableData& d, std::set<std::string>& names, const std::unordered_map<std::int32_t, int>& first_path) {
    const bool any_train = !opt.train.empty(), any_tram = !opt.tram.empty();
    const bool any_metro = !opt.metro_train.empty();
    if (!any_train && !any_tram && !any_metro) return;
    struct End {
        V2d p, out;
    };
    const auto is_tram = [&](std::size_t i) { return tag(tracks[i].e.tags, "railway") == "tram"; };
    // 0 a railway's, 1 a tramway's, 2 a metro's (a monorail's: with none of those chosen, a railway's)
    const auto kind = [&](std::size_t i) { return is_tram(i) ? 1 : metro_kind(tracks[i].e.tags) && (any_metro || tag(tracks[i].e.tags, "railway") == "subway") ? 2 : 0; };
    const bool any[3] = {any_train, any_tram, any_metro};
    std::vector<std::array<End, 2>> ends;
    for (const auto& r : tracks) {
        const Spot a = spot(r.e, 0), b = spot(r.e, r.e.length);
        ends.push_back({End{a.p, a.d * -1.0}, End{b.p, b.d}});
    }
    // stretches that run on into each other, over switches too: the longest first, each goes on by the straightest one left
    std::vector<std::size_t> by_len(tracks.size());
    for (std::size_t i = 0; i < by_len.size(); ++i) by_len[i] = i;
    std::stable_sort(by_len.begin(), by_len.end(), [&](std::size_t a, std::size_t b) { return tracks[a].e.length > tracks[b].e.length; });
    using Way = std::vector<std::pair<std::size_t, bool>>; // track, along its line
    std::vector<char> used(tracks.size(), 0);
    for (std::size_t i = 0; i < tracks.size(); ++i) used[i] = tracks[i].chain >= 0; // (a line's own trains run there)
    std::vector<std::pair<Way, double>> ways;
    for (const std::size_t first : by_len) {
        if (used[first] || !any[kind(first)]) continue;
        used[first] = 1;
        Way w{{first, true}};
        double l = tracks[first].e.length;
        for (int side = 0; side < 2; ++side)
            for (;;) {
                const auto [t, fwd] = side ? w.front() : w.back();
                const End& e = ends[t][side ? (fwd ? 0 : 1) : (fwd ? 1 : 0)];
                int best = -1;
                double turn = 0.95;
                for (std::size_t j = 0; j < tracks.size(); ++j)
                    for (int q = 0; q < 2 && !used[j] && kind(j) == kind(first); ++q) {
                        const double c = -(ends[j][q].out.x * e.out.x + ends[j][q].out.y * e.out.y);
                        if (len(ends[j][q].p - e.p) < 0.6 && c > turn) turn = c, best = static_cast<int>(j * 2) + q;
                    }
                if (best < 0) break;
                const std::size_t j = static_cast<std::size_t>(best / 2);
                used[j] = 1, l += tracks[j].e.length;
                if (side) w.insert(w.begin(), {j, best % 2 == 1});
                else w.push_back({j, best % 2 == 0});
            }
        if (l >= (is_tram(first) ? 250 : 400)) ways.push_back({std::move(w), l});
    }
    std::stable_sort(ways.begin(), ways.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (ways.size() > 60) ways.resize(60);
    // Which way they run: beside another track, on the side of the country's trains (a tram: of its cars); alone, both ways.
    static const std::set<std::string> kLeftTrains = {"GB", "IE", "FR", "BE", "IT", "CH", "SE", "PT", "AR", "IL", "IN", "AU", "NZ", "JP", "CN", "ZA", "EG", "TH", "ID", "MY", "HK", "TW", "LK"};
    static const std::set<std::string> kLeftMetros = {"GB", "AR", "JP", "IN", "AU", "NZ", "TH", "MY", "HK", "ID", "SG"};
    const std::string cc = pal.style ? pal.style->cc : std::string();
    std::map<std::pair<long, long>, std::vector<std::pair<std::size_t, V2d>>> near_;
    std::vector<V2d> along;
    const auto square = [](V2d p) { return std::pair{static_cast<long>(std::floor(p.x / 10)), static_cast<long>(std::floor(p.y / 10))}; };
    for (std::size_t i = 0; i < tracks.size(); ++i)
        for (double s = 0; s < tracks[i].e.length; s += 4) {
            const V2d p = spot(tracks[i].e, s).p;
            near_[square(p)].push_back({i, p});
        }
    const auto other_side = [&](const Way& w) { // > 0: the other track mostly on the right
        int right = 0, seen = 0;
        for (const auto& [t, fwd] : w)
            for (double s = 10; s < tracks[t].e.length; s += 25) {
                const Spot at = spot(tracks[t].e, s);
                const V2d r = right_of(at.d) * (fwd ? 1.0 : -1.0);
                double best = 20; // (an island platform keeps them that far apart)
                int sign = 0;
                const auto c = square(at.p);
                for (long a = -2; a <= 2; ++a)
                    for (long b = -2; b <= 2; ++b)
                        if (const auto it = near_.find({c.first + a, c.second + b}); it != near_.end())
                            for (const auto& [j, p] : it->second) {
                                const double far_by = len(p - at.p);
                                if (j != t && far_by > 2.3 && far_by < best) best = far_by, sign = (p.x - at.p.x) * r.x + (p.y - at.p.y) * r.y > 0 ? 1 : -1;
                            }
                ++seen, right += sign;
            }
        return seen > 0 && std::abs(right) * 3 >= seen ? right : 0;
    };
    int made[3]{}, halts = 0;
    std::map<int, tt::Line> lines;
    std::set<std::int32_t> named;
    for (const auto& [way, length] : ways) {
        const int what = kind(way.front().first);
        const bool tram = what == 1;
        const int beside_ = other_side(way);
        const bool left = tram ? left_hand : (what == 2 ? kLeftMetros : kLeftTrains).count(cc) > 0;
        std::vector<bool> runs{true};
        if (beside_ != 0) runs = {(beside_ > 0) == left};
        else runs.push_back(false);
        double run = 0;
        for (const auto& [t, fwd] : way)
            for (std::size_t i = 0; i < tracks[t].e.pieces.size(); ++i) run += tracks[t].e.pieces[i].length / (rail_speed(tracks[t], i) / 3.6 * 0.85) / 60.0;
        constexpr double kHalt = 0.6; // slowing down, the doors, pulling away
        std::array<std::vector<MetroCall>, 2> calls;
        for (std::size_t k = 0; k < runs.size(); ++k) {
            auto w = way;
            if (!runs[k]) {
                std::reverse(w.begin(), w.end());
                for (auto& q : w) q.second = !q.second;
            }
            calls[k] = metro_calls(w);
            if (calls[k].size() < 2) calls[k].clear();
        }
        const double pure = run;
        run += kHalt * static_cast<double>((std::max)(calls[0].size(), calls[1].size()));
        run = (std::max)(0.5, std::ceil(run * 2) / 2);
        // (a metro on a track of its own: a train every five minutes, as many as that takes)
        const int fleet = what == 2 && runs.size() == 1 ? (std::max)(1, static_cast<int>(std::ceil((run + 3) / 5))) : 1;
        const double every = fleet > 1 ? fleet * 5.0 : (std::max)({tram || what == 2 ? 5.0 : 10.0, std::ceil(run) + 3.0, runs.size() > 1 ? 2 * (std::ceil(run) + 3.0) : 0.0});
        const double off = static_cast<double>(hash_of(tracks[way.front().first].e.pieces.front().id) % 1000u) / 1000.0 * every;
        for (std::size_t k = 0; k < runs.size(); ++k) {
            const std::string base = tram ? "Tranvia" : what == 2 ? "Subte" : "Tren";
            std::string nm;
            for (int i = 1; nm.empty() || !names.insert(nm).second; ++i) nm = base + "_" + std::to_string(i);
            tt::Track tr;
            tr.name = nm, tr.path = d.root / (nm + ".ttr");
            const auto entry = [&](const Piece& pc) {
                tt::TrackEntry e;
                e.id = pc.id, e.path_index = 0, e.tile_index = tile_index_of(pc.id);
                if (const auto at = first_path.find(pc.id); at != first_path.end()) e.internal_path_no = at->second;
                e.length = static_cast<float>(pc.length);
                tr.entries.push_back(e);
            };
            for (std::size_t a = 0; a < way.size(); ++a) {
                const auto& [t, fwd] = runs[k] ? way[a] : way[way.size() - 1 - a];
                const auto& pcs = tracks[t].e.pieces;
                for (std::size_t i = 0; i < pcs.size(); ++i) entry(fwd == runs[k] ? pcs[i] : pcs[pcs.size() - 1 - i]);
            }
            tt::Trip tp;
            tp.name = tp.track_name = nm, tp.path = d.root / (nm + ".ttp");
            tp.line = base;
            tp.track_index = static_cast<std::int32_t>(d.tracks.size());
            tt::TripProfile pf;
            pf.name = "standard", pf.minutes = static_cast<float>(run);
            for (std::size_t c = 0; c < calls[k].size(); ++c) {
                const auto& q = calls[k][c];
                const auto& st = metro_stops[q.stop];
                TileKey sk;
                fr.tile_of(st.at.p, sk.first, sk.second);
                tt::TripStation ts;
                ts.object_id = st.id, ts.track_entry_index = q.entry, ts.name = game_name(st.name);
                ts.tile_index = tile_index_of(st.id) >= 0 ? tile_index_of(st.id) : cfg_place[sk];
                ts.f1 = static_cast<float>(q.total), ts.f2 = static_cast<float>(q.in);
                if (named.insert(st.id).second) {
                    tt::BusstopListEntry b;
                    b.name = ts.name, b.object_id = st.id, b.tile_index = ts.tile_index;
                    d.busstops.push_back(std::move(b));
                }
                tp.stations.push_back(std::move(ts));
                const double due = (q.total - calls[k].front().total) / length * pure + kHalt * static_cast<double>(c);
                if (c + 1 == calls[k].size()) pf.minutes = static_cast<float>((std::max)(1.0, std::ceil(due * 2) / 2));
                else if (c > 0) pf.man_dep.push_back({static_cast<std::int32_t>(c), static_cast<float>(std::round(due * 10) / 10)});
                ++halts;
            }
            if (!tp.stations.empty()) tp.terminus = tp.stations.back().name;
            tp.profiles.push_back(pf);
            auto& l = lines[what];
            for (int train = 0; train < fleet; ++train) {
            tt::Tour t;
            t.number = std::to_string(l.tours.size() + 1);
            t.depot_name = tram ? kTramGroup : what == 2 ? kMetroGroup : kTrainGroup;
            for (double at = 300 + off + train * 5.0 + static_cast<double>(k) * every / 2; at < 1435; at += every) t.trips.push_back({nm, 0, static_cast<float>(std::floor(at))});
            l.tours.push_back(std::move(t));
            }
            d.tracks.push_back(std::move(tr));
            d.trips.push_back(std::move(tp));
            ++made[what];
        }
    }
    for (auto& [what, l] : lines) {
        l.name = what == 1 ? "Tranvias" : what == 2 ? "Subtes" : "Trenes";
        l.path = d.root / (l.name + ".ttl");
        l.priority = 3;
        d.lines.push_back(std::move(l));
    }
    char b[200];
    if (made[2] > 0) {
        std::snprintf(b, sizeof(b), tr_lit("Subtes: %d recorridos."), made[2]);
        job.note(b);
    }
    const int made_trains = made[0], made_trams = made[1];
    if (made_trains + made_trams + made[2] > 0) std::snprintf(b, sizeof(b), tr_lit("Trenes: %d recorridos. Tranvías: %d recorridos."), made_trains, made_trams);
    else std::snprintf(b, sizeof(b), "%s", tr_lit("No hay vías bastante largas en este mapa: no se pusieron trenes ni tranvías."));
    job.note(b);
    log::info("routegen: trains " + std::to_string(made_trains) + ", trams " + std::to_string(made_trams) + ", metros " + std::to_string(made[2]) + " (" + std::to_string(halts) + " halts) of " + std::to_string(tracks.size()) + " stretches of rails");
}

void Gen::write_train_groups() const { // (after the cars and the buses, whoever's they are)
    std::ofstream f(map_dir / "ailists.cfg", std::ios::binary | std::ios::app);
    for (const auto& [group, file] : {std::pair{kTrainGroup, &opt.train}, std::pair{kTramGroup, &opt.tram}, std::pair{kMetroGroup, &opt.metro_train}})
        if (!file->empty()) f << "\r\n[aigroup_2]\r\n" << group << "\r\n\r\n" << to_ansi(*file) << "\r\n[end]\r\n";
}
