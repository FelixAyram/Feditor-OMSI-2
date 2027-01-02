// Part of route_map_gen.cpp: the railway stations and the trams' platforms (station_shapes.hpp has their shapes and what is decided about
// them): the platforms of the map, those nobody drew, the roofs over them and the station itself, which is no house among the others.

// What the servers told of what lies round the map, once it is there
const Gen::Far* Gen::far_data() {
    if (far_.valid()) far_got = far_.get();
    return far_got.get();
}

// How far a platform is from the streets alone. A tram's may well stand on what is made as the street's sidewalk.
double Gen::street_gap(V2d p, bool low) const {
    double best = 1e9;
    const auto c = cell(p);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            if (const auto it = rs_grid.find({c.first + x, c.second + y}); it != rs_grid.end())
                for (const int i : it->second)
                    if (const auto& q = rs[static_cast<std::size_t>(i)]; static_cast<std::size_t>(i) < rs_streets && q.lv == 0) {
                        // (its points are up to 8 m apart: between two of them it is as near as its line is)
                        const V2d v = p - q.p;
                        const bool beside_it = q.edge >= 0 && len(q.d) > 0.5 && std::fabs(dot(v, q.d)) < 4;
                        best = (std::min)(best, (beside_it ? std::fabs(cross(q.d, v)) : len(v)) - (low ? q.road : q.half));
                    }
    return best;
}

double Gen::plat_gap(V2d p) const {
    double best = 1e9;
    for (const auto& q : plats)
        if (p.x > q.lo.x - 30 && p.y > q.lo.y - 30 && p.x < q.hi.x + 30 && p.y < q.hi.y + 30)
            for (std::size_t i = 0; i + 1 < q.cuts.size(); ++i) best = (std::min)(best, station::gap_to(q.cuts[i], q.cuts[i + 1], p));
    return best;
}

// Where somebody stands at p: on the platform that is there, else on the ground
double Gen::stand_z(V2d p) const {
    for (const auto& q : plats)
        if (q.set && p.x > q.lo.x - 1 && p.y > q.lo.y - 1 && p.x < q.hi.x + 1 && p.y < q.hi.y + 1)
            for (std::size_t i = 0; i + 1 < q.cuts.size(); ++i)
                if (station::gap_to(q.cuts[i], q.cuts[i + 1], p) < 0.1) return station::where(q.cuts, station::along(q.cuts, p)).z;
    return terrain(p);
}

// Where somebody waits for a train at a place of its track: on the platform beside it, that side first, a step behind its edge
V2d Gen::wait_at(V2d on, V2d d, double side) const {
    for (const double s : {side < 0 ? -1.0 : 1.0, side < 0 ? 1.0 : -1.0}) {
        V2d at{};
        double least = -0.4;
        for (double v = 2.0; v < 4.6 && least > -0.9; v += 0.2) {
            const V2d p = on + right_of(d) * (s * v);
            if (const double g = plat_gap(p); g < least) least = g, at = p;
        }
        if (least < -0.4) return at;
    }
    return on + right_of(d) * side;
}

bool Gen::rail_by(V2d p, double reach, double& z) const {
    const auto on = rail_lines.nearest(p, reach);
    if (on.line < 0) return false;
    const auto& e = surface()[rail_of[static_cast<std::size_t>(on.line)]].e;
    z = spot(e, (std::clamp)(on.s, 0.0, e.length - 1e-6)).z;
    return true;
}

// Where they lie: before the masts of the wire are set and the ground is made, which keep clear of them as of a track.
// late: that is done already (without a track nobody waits for the servers' answer any earlier).
void Gen::plan_platforms(bool late) {
    if (plats_planned || opt.decor <= 0 || cross_only || (surface().empty() && !late)) return;
    plats_planned = true;
    const Far* const told_ = far_data();
    const OsmData* const from[2] = {&osm, told_ ? &told_->osm : nullptr};
    const auto deep = [](const Tags& t) {
        return std::atof(tag(t, "layer").c_str()) != 0 || tag(t, "tunnel") == "yes" || tag(t, "location") == "underground" || tag(t, "bridge") == "yes" || tag(t, "level").rfind('-', 0) == 0;
    };
    const auto points = [&](const OWay& o, const OsmData& d) {
        std::vector<V2d> p;
        for (const auto id : o.nodes)
            if (const auto it = d.nodes.find(id); it != d.nodes.end()) p.push_back(fr.to_plane(it->second.lat, it->second.lon));
        return p;
    };
    // ---- the tracks
    station::Tracks trains; // those a train halts on
    for (std::size_t i = 0; i < surface().size(); ++i) {
        const auto& e = surface()[i].e;
        const auto& kind = tag(e.tags, "railway");
        if (e.pieces.empty() || e.length < 1 || tag(e.tags, "tunnel") == "yes" || kind == "monorail") continue;
        std::vector<V2d> line;
        for (double s = 0; s < e.length - 0.5; s += 4) line.push_back(spot(e, s).p);
        line.push_back(spot(e, e.length - 1e-6).p);
        if (kind != "tram") trains.add(line);
        rail_lines.add(std::move(line)), rail_of.push_back(i);
    }
    // ---- the stations there are: their names, the ground that is theirs
    std::vector<std::vector<V2d>> grounds;
    for (const OsmData* d : from) {
        if (!d) continue;
        std::vector<std::pair<std::int64_t, StationAt>> found;
        const auto note = [&](std::int64_t id, V2d p, const Tags& t) {
            const auto &r = tag(t, "railway"), &pt = tag(t, "public_transport"), &kind = tag(t, "station");
            const bool whole = r == "station" || r == "halt" || (pt == "station" && tag(t, "train") == "yes"), stop = r == "stop" || (pt == "stop_position" && tag(t, "train") == "yes");
            if (!whole && !stop) return;
            StationAt s;
            s.p = p, s.id = id, s.tags = t, s.stop = !whole, s.small_ = r == "halt", s.under = deep(t) || kind == "subway" || kind == "monorail" || kind == "funicular";
            for (const char* k : {"start_date", "building:start_date", "opening_date"})
                if (const int y = std::atoi(tag(t, k).c_str()); y > 1800 && y < 2100 && !s.year) s.year = y;
            found.push_back({id, std::move(s)});
        };
        for (const auto& [id, n] : d->nodes)
            if (!n.tags.empty()) note(id, fr.to_plane(n.lat, n.lon), n.tags);
        for (const auto& [id, w] : d->ways) {
            if (w.nodes.size() < 4 || w.nodes.front() != w.nodes.back() || (tag(w.tags, "railway") != "station" && tag(w.tags, "public_transport") != "station")) continue;
            auto p = points(w, *d);
            if (p.size() < 4) continue;
            p.pop_back();
            V2d c{};
            for (const V2d q : p) c = c + q * (1.0 / static_cast<double>(p.size()));
            note(id, c, w.tags);
            if (!deep(w.tags)) grounds.push_back(std::move(p));
        }
        for (auto& [id, s] : found)
            if (std::none_of(stations.begin(), stations.end(), [id_ = id](const StationAt& q) { return q.id == id_; })) stations.push_back(std::move(s));
    }
    std::sort(stations.begin(), stations.end(), [](const StationAt& a, const StationAt& b) { return std::tie(a.stop, a.id) < std::tie(b.stop, b.id); });
    const auto station_at = [&](V2d p) { // the one a place belongs to: its own point before the places its trains halt at
        int best = -1;
        double least = 420;
        for (std::size_t i = 0; i < stations.size(); ++i)
            if (const double d = len(stations[i].p - p) + (stations[i].stop ? 90 : 0) + (tag(stations[i].tags, "name").empty() ? 200 : 0); d < least) least = d, best = static_cast<int>(i);
        return best;
    };
    {
        double la = 0, lo = 0;
        fr.to_latlon({0, 0}, la, lo);
        std::string cc = sign_country();
        if (cc.empty()) cc = country_near(la, lo);
        station_look = station::look_of(cc);
    }
    // ---- the platforms that are mapped
    struct Drawn {
        std::int64_t id;
        std::vector<V2d> p;
        bool ring, low;
        const Tags* t;
    };
    std::vector<Drawn> drawn;
    std::set<std::int64_t> of_rel, seen; // (the outlines of those drawn as a relation)
    const auto low_of = [](const Tags& t) { return tag(t, "tram") == "yes" || tag(t, "light_rail") == "yes" || tag(t, "bus") == "yes"; };
    if (told_)
        for (const auto& [id, q] : told_->osm.rels) {
            if (tag(q.tags, "railway") != "platform") continue;
            std::vector<std::vector<std::int64_t>> open;
            for (const auto& m : q.members)
                if (const auto it = told_->osm.ways.find(m.ref); m.type == 'w' && m.role != "inner" && it != told_->osm.ways.end() && it->second.nodes.size() > 1) open.push_back(it->second.nodes), of_rel.insert(m.ref);
            if (deep(q.tags)) continue;
            while (!open.empty()) { // (a ring in pieces, each on from the end of another)
                auto ring = std::move(open.back());
                open.pop_back();
                for (bool more = true; more && ring.front() != ring.back();) {
                    more = false;
                    for (auto it = open.begin(); it != open.end(); ++it) {
                        if (it->back() == ring.back()) std::reverse(it->begin(), it->end());
                        if (it->front() != ring.back()) continue;
                        ring.insert(ring.end(), it->begin() + 1, it->end());
                        open.erase(it);
                        more = true;
                        break;
                    }
                }
                if (ring.size() < 4 || ring.front() != ring.back()) continue;
                OWay o;
                o.nodes = std::move(ring);
                auto p = points(o, told_->osm);
                if (p.size() < 4) continue;
                p.pop_back();
                drawn.push_back({-id, std::move(p), true, low_of(q.tags), &q.tags});
            }
        }
    for (const OsmData* d : from) {
        if (!d) continue;
        for (const auto& [id, o] : d->ways) {
            const auto& t = o.tags;
            if ((tag(t, "railway") != "platform" && !(tag(t, "public_transport") == "platform" && tag(t, "train") == "yes")) || of_rel.count(id) || deep(t) || !seen.insert(id).second) continue;
            auto p = points(o, *d);
            if (p.size() < 2) continue;
            const bool ring = o.nodes.size() > 3 && o.nodes.front() == o.nodes.back() && p.size() > 3;
            if (ring) p.pop_back();
            drawn.push_back({id, std::move(p), ring, low_of(t), &t});
        }
    }
    for (auto& q : drawn) // (most of a tramway's are mapped without a word of trams, and would be given the next railway station's name)
        if (!q.low && tag(*q.t, "train") != "yes" && tag(*q.t, "subway") != "yes") q.low = station::by_tram_only(q.p, rail_lines, trains);
    std::sort(drawn.begin(), drawn.end(), [](const Drawn& a, const Drawn& b) { return a.id != b.id ? a.id < b.id : a.p.front().x < b.p.front().x; });
    // The buildings one stands on or is drawn along are a part of it, whatever they are called; the others stay where they are.
    std::map<int, int> touched;
    for (const auto& q : drawn)
        for (std::size_t i = q.ring ? 0 : 1; i < q.p.size(); ++i) {
            const V2d a = q.p[i ? i - 1 : q.p.size() - 1], b = q.p[i];
            for (double s = 1.5; s < len(b - a); s += 3) {
                std::set<int> by;
                for (const V2d o : {V2d{0, 0}, V2d{0.8, 0}, V2d{-0.8, 0}, V2d{0, 0.8}, V2d{0, -0.8}})
                    if (const int k = area_at(a + norm(b - a) * s + o, 1u); k >= 0) by.insert(k);
                for (const int k : by) ++touched[k];
            }
        }
    const auto part_of = [&](int k) {
        if (const auto it = touched.find(k); it != touched.end() && it->second > 1) return true;
        const Tags* const t = areas[static_cast<std::size_t>(k)].tags;
        if (!t) return false;
        const auto& kind = tag(*t, "building");
        return kind == "train_station" || kind == "roof";
    };
    const auto place = [&](bool low) {
        station::Place at;
        at.tracks = &rail_lines, at.street = [this, low](V2d p) { return street_gap(p, low); };
        at.built = [&](V2d p) { const int k = area_at(p, 1u); return k >= 0 && !part_of(k); };
        at.dug = [this](V2d p) { // the stairs of the metro, and a step round them (find_metro_mouths)
            for (const auto& H : metro_halls)
                for (const auto& o : H.mouths) {
                    const V2d v = p - o.p;
                    if (const double y = dot(v, o.u); y > -kMouthLong - 1.0 && y < 1.9 && std::fabs(cross(o.u, v)) < 2.3) return true;
                }
            return false;
        };
        return at;
    };
    int n_own = 0, n_high = 0;
    const auto keep = [&](const std::vector<station::Cut>& cuts, std::int64_t id, bool low, int told_roof, bool own) {
        int n = 0;
        for (auto& v : station::stretches(cuts, low ? station::kTramHigh : station_look.high + station::kRailTop, low, place(low))) {
            StationPlat q;
            const double l = station::long_of(v);
            const V2d mid = station::where(v, l / 2).at((v[v.size() / 2].lo + v[v.size() / 2].hi) / 2);
            TileKey k;
            fr.tile_of(mid, k.first, k.second);
            const int at_ = n++;
            if (!tile_order.count(k) || (own && l < 45)) continue;
            int on = 0, up = 0, of = 0; // (drawn twice, as a line and as an outline; its track up on a viaduct)
            for (double s = 1; s < l; s += 5) {
                const auto w = station::where(v, s);
                const V2d p = w.at((w.lo + w.hi) / 2);
                double z = 0;
                ++of, on += plat_gap(p) < 0, up += !low && rail_by(p, w.hi - w.lo + 4, z) && z - height(p) > 3.2;
            }
            if (on * 2 > of) continue;
            if (up * 2 > of) {
                ++n_high;
                continue;
            }
            q.cuts = std::move(v), q.low = low, q.told = told_roof, q.id = id, q.tile = k, q.mid = mid, q.of = low ? -1 : station_at(mid);
            q.stem = "anden_" + std::string(id < 0 ? "r" : "") + std::to_string(id < 0 ? -id : id) + (own ? "x" : "") + "_" + std::to_string(at_) + "_" + std::to_string(k.first) + "_" + std::to_string(k.second);
            q.lo = {1e18, 1e18}, q.hi = {-1e18, -1e18};
            for (const auto& c : q.cuts)
                for (const V2d p : {c.o + c.r * c.lo, c.o + c.r * c.hi}) q.lo = {(std::min)(q.lo.x, p.x), (std::min)(q.lo.y, p.y)}, q.hi = {(std::max)(q.hi.x, p.x), (std::max)(q.hi.y, p.y)};
            plats.push_back(std::move(q));
            n_own += own;
        }
    };
    for (const auto& q : drawn) {
        if (tag(*q.t, "subway") == "yes" && !q.low && rail_lines.nearest(q.p[q.p.size() / 2], 20).line < 0) continue; // (its trains run below, whatever it says of itself)
        const double told_wide = std::atof(tag(*q.t, "width").c_str());
        const int roof = tag(*q.t, "covered") == "yes" ? 2 : tag(*q.t, "shelter") == "yes" ? 1 : 0;
        const auto at = place(q.low);
        keep(q.ring ? station::across_ring(q.p, q.low, at) : station::along_line(q.p, told_wide > 1.2 && told_wide < 20 ? told_wide : q.low ? 2.6 : station_look.wide, q.low, at), q.id, q.low, roof, false);
    }
    // ---- and the stations without any
    if (!trains.empty())
        for (std::size_t i = 0; i < stations.size(); ++i) {
            const auto& s = stations[i];
            TileKey k;
            fr.tile_of(s.p, k.first, k.second);
            if (s.under || !tile_order.count(k) || trains.nearest(s.p, 45).line < 0 || plat_gap(s.p) < 30) continue;
            if (std::any_of(plats.begin(), plats.end(), [&](const StationPlat& q) { return !q.low && (station::along(q.cuts, s.p) > 0 && len(station::where(q.cuts, station::along(q.cuts, s.p)).o - s.p) < 140); })) continue;
            if (s.stop && std::any_of(stations.begin(), stations.end(), [&](const StationAt& o) { return &o != &s && !o.stop && len(o.p - s.p) < 350; })) continue;
            if (tag(s.tags, "light_rail") == "yes" || tag(s.tags, "station") == "light_rail" || tag(s.tags, "tram") == "yes") continue; // (as the city's trams: its stop is enough)
            const auto at = place(false);
            for (const auto& line : station::unmapped({s.p, s.small_, left_hand}, trains, station_look)) keep(station::along_line(line, station_look.wide, false, at), s.id, false, 0, true);
        }
    // ---- the outlines of buildings on them, beside them
    int n_roof = 0;
    Rgb sheet{};
    double sheets = 0;
    for (std::size_t i = 0; i < areas.size(); ++i) {
        const Area& a = areas[i];
        if (a.kind != 0 || !a.tags || !a.holes.empty() || a.p.size() < 3) continue;
        if (std::none_of(plats.begin(), plats.end(), [&](const StationPlat& q) { return !q.low && a.hi.x > q.lo.x - 25 && a.hi.y > q.lo.y - 25 && a.lo.x < q.hi.x + 25 && a.lo.y < q.hi.y + 25; })) continue;
        station::Outline o;
        o.kind = tag(*a.tags, "building"), o.floors = std::atoi(tag(*a.tags, "building:levels").c_str());
        if (o.floors <= 0 && i < told.size()) o.floors = told[i].floors;
        double area = 0;
        V2d c{};
        for (std::size_t j = 0; j < a.p.size(); ++j) area += cross(a.p[j], a.p[(j + 1) % a.p.size()]) * 0.5, c = c + a.p[j] * (1.0 / static_cast<double>(a.p.size()));
        o.area = std::fabs(area);
        for (std::size_t j = 0; j < a.p.size(); ++j)
            for (double s = 0, l = len(a.p[(j + 1) % a.p.size()] - a.p[j]); s < l; s += 3) {
                const V2d p = a.p[j] + (a.p[(j + 1) % a.p.size()] - a.p[j]) * (s / l);
                o.gap = (std::min)(o.gap, plat_gap(p)), o.rail = (std::min)(o.rail, rail_lines.nearest(p, 12).gap - station::kClear);
            }
        if (o.gap > 25) continue;
        o.on = station::covered(a.p, [&](V2d p) { return plat_gap(p); });
        o.through = station::covered(a.p, [&](V2d p) { return rail_lines.nearest(p, 2).gap - 0.6; }) > 6;
        for (const auto& g : grounds) o.inside = o.inside || ring_has(g, c);
        const auto what = station::what_is(o);
        if (what == station::Becomes::as_ever || !may_build(a.p)) continue;
        const auto at = place(false);
        StationHall h;
        h.id = a.id, h.of = station_at(c);
        if (what == station::Becomes::hall && !opt.buildings) continue;
        if (what == station::Becomes::hall) { // (one mapped as a station keeps the model it had, where the country's are like that)
            if ((o.kind == "train_station" && station_look.house != 'e') || !station::hall_alone(a.p, at, h.h)) continue;
            h.near_ = o.gap < 2.5;
            station_halls.push_back(h);
        } else {
            double best = 0;
            for (std::size_t j = 0; j < plats.size(); ++j) {
                if (plats[j].low) continue;
                const auto v = station::over_platform(a.p, plats[j].cuts);
                plats[j].mapped.insert(plats[j].mapped.end(), v.begin(), v.end()), n_roof += static_cast<int>(v.size());
                station::Hall x;
                if (what == station::Becomes::both && opt.buildings && !v.empty() && station::hall_behind(a.p, plats[j].cuts, at, x) && x.wide * x.deep > best) best = x.wide * x.deep, h.h = x, h.plat = static_cast<int>(j);
            }
            if (h.plat >= 0) {
                auto& q = plats[static_cast<std::size_t>(h.plat)];
                station::meet(q.cuts, h.h);
                q.houses[h.h.side > 0].push_back(h.h.at);
                station_halls.push_back(h);
            }
        }
        of_station.insert(a.id);
        for (double x = a.lo.x + 1; x < a.hi.x; x += 2)
            for (double y = a.lo.y + 1; y < a.hi.y; y += 2)
                if (const V2d p{x, y}; in_area(a, p) && has_aerial(p)) {
                    const Rgb q = color(p);
                    sheet.r += q.r, sheet.g += q.g, sheet.b += q.b, sheets += 1;
                }
    }
    if (sheets > 12) { // (their roofs' colour on the photo)
        const auto k = static_cast<float>(1 / sheets);
        const Rgb was = station_look.sheet, now = station::sheet_seen({sheet.r * k, sheet.g * k, sheet.b * k}, was);
        if (now.r != was.r) station_look.sheet = now;
        if (now.r != was.r && station_look.house == 'e') station_look.roof = now;
    }
    // the ground is levelled for them as for the tracks beside them, and nothing else is put on it
    std::vector<Rs> more;
    const auto by_house = [&](V2d p, double round) {
        for (int i = 0; i < 9; ++i)
            if (const int a = area_at(i ? p + V2d{std::cos(i * kPi / 4), std::sin(i * kPi / 4)} * round : p, 1u); a >= 0 && !of_station.count(areas[static_cast<std::size_t>(a)].id)) return true;
        return false;
    };
    for (const auto& q : plats) {
        if (late) break;
        const double l = station::long_of(q.cuts);
        for (double s = 0.5; s < l; s += 2) {
            const auto w = station::where(q.cuts, s);
            const double wide = w.hi - w.lo;
            const int n = (std::max)(1, static_cast<int>(std::ceil(wide / 4.5)));
            for (int j = 0; j < n; ++j) {
                const V2d p = w.at(w.lo + wide * (j + 0.5) / n);
                if (q.low && street_gap(p, false) < 0.3) continue; // (on a street's own sidewalk)
                if (by_house(p, wide / n / 2)) continue; // (under a terminal's hall: that one is not to be left out for standing on it)
                double z = natural(p);
                (void)rail_by(p, wide + 4, z);
                more.push_back({p, z, wide / n / 2, -1, 0, right_of(w.r) * -1.0, 1.8, 0, 0});
            }
        }
    }
    for (const auto& r : more) rs_grid[cell(r.p)].push_back(static_cast<int>(rs.size())), rs.push_back(r);
    if (!plats.empty() || n_high)
        log::info("routegen: stations: " + std::to_string(plats.size()) + " platforms (" + std::to_string(n_own) + " that nobody drew), " + std::to_string(n_high) + " up on viaducts left out, " + std::to_string(n_roof) + " roofs and " +
                  std::to_string(station_halls.size()) + " stations off " + std::to_string(of_station.size()) + " outlines");
}

// Their models, once the ground is there.
void Gen::plan_stations() {
    plan_platforms(true);
    if (plats.empty() || job.cancelled()) return;
    if (!station::write_pictures(sco_dir / "texture", station_look)) {
        log::warn("routegen: stations: could not write their pictures");
        of_station.clear(), plats.clear(), station_halls.clear();
        return;
    }
    std::map<int, std::string> board; // by station: the picture with its name
    PlateLook letters;
    letters.cc = station_look.cc, letters.second = true;
    const auto board_of = [&](int s) -> std::string {
        if (s < 0) return {};
        const auto it = board.find(s);
        if (it != board.end()) return it->second;
        auto& to = board[s];
        const auto& q = stations[static_cast<std::size_t>(s)];
        const auto lines = plate_lines(q.tags, tag(q.tags, "name"), letters);
        const std::string f = "f4_est_" + std::to_string(q.id) + ".dds";
        if (!lines.empty() && station::write_name(sco_dir / "texture" / f, lines, station_look)) to = f;
        return to;
    };
    const auto put_at = [&](const std::string& stem, station::Model&& m, V2d c, double z, TileKey k) {
        if (!station::write(sco_dir, stem, std::move(m))) return;
        std::lock_guard<std::mutex> lk(abs_mu);
        sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
        station_things[k].push_back({stem, c, z});
    };
    for (auto& q : plats) { // how high
        for (auto& c : q.cuts) {
            const V2d mid = c.o + c.r * ((c.lo + c.hi) / 2), lo = c.o + c.r * c.lo, hi = c.o + c.r * c.hi;
            c.foot_lo = terrain(lo), c.foot_hi = terrain(hi);
            double rail = 0;
            const bool by = !q.low && rail_by(mid, (c.hi - c.lo) / 2 + 3.5, rail);
            c.z = q.low ? terrain(mid) + station::kTramHigh : by ? rail + station::kRailTop + station_look.high : terrain(mid) + station::kRailTop + station_look.high;
            if (by && c.rail_lo) c.foot_lo = (std::min)(c.foot_lo, rail - 0.1);
            if (by && c.rail_hi) c.foot_hi = (std::min)(c.foot_hi, rail - 0.1);
            if (c.down) c.z = (std::max)(terrain(mid), by ? rail : -1e9) + 0.04;
        }
        q.set = true;
    }
    const auto to_model = [&](std::vector<station::Cut> v, V2d c, double k, double z0) {
        for (auto& x : v) x.o = (x.o - c) * k, x.lo *= k, x.hi *= k, x.z -= z0, x.foot_lo -= z0, x.foot_hi -= z0;
        return v;
    };
    int n_mast = 0;
    for (auto& q : plats) {
        if (job.cancelled()) return;
        const double k = fr.scale(q.tile.second), l = station::long_of(q.cuts);
        const StationAt* const of = q.of >= 0 ? &stations[static_cast<std::size_t>(q.of)] : nullptr;
        const double z0 = station::where(q.cuts, l / 2).z;
        station::Plan p;
        p.low = q.low;
        p.canopy = q.low ? station::Canopy::shelter : station::look_of(station_look.cc, of ? of->year : 0).canopy;
        const bool small_ = q.low || (of && of->small_ && q.mapped.empty());
        if (q.low) p.roofs = q.told ? station::roof_spans(l, l / 2, 0, true, {}) : std::vector<station::Span>{};
        else p.roofs = station::roof_spans(l, station::along(q.cuts, of ? of->p : q.mid), q.told, small_, q.mapped);
        if ((small_ && q.told < 2) || (l < 40 && q.mapped.empty())) p.canopy = station::Canopy::shelter;
        else if (p.canopy == station::Canopy::shelter && !q.mapped.empty()) p.canopy = station::Canopy::cantilever; // (somebody mapped it: it is no small one)
        for (int s = 0; s < 2; ++s)
            for (const auto& h : q.houses[s]) p.houses[s].push_back({h.s0 * k, h.s1 * k});
        for (auto& r : p.roofs) r.s0 *= k, r.s1 *= k;
        // where a path or steps come up to it from behind
        double was = -1e9;
        for (double s = 2; s < l - 2 && !q.low && p.ways.size() < 6; s += 2) {
            const auto w = station::where(q.cuts, s);
            const bool back_hi = !w.rail_hi, back_lo = !w.rail_lo;
            const auto comes = [&](double v) { const Walk* a = walk_near(w.at(v), 1.3); return a && s - was > 14; };
            if ((back_hi && comes(w.hi + 0.9)) || (back_lo && comes(w.lo - 0.9))) p.ways.push_back((s + 1) * k), was = s;
        }
        station::Model m;
        if (!q.low) m.board = board_of(q.of);
        p.named = !m.board.empty();
        p.cuts = to_model(q.cuts, q.mid, k, z0);
        station::draw_platform(m, p, station_look);
        for (const auto& f : m.full) q.full.push_back({f.s0 / k, f.s1 / k});
        // the masts of the wire, where there was no room for them by the track: behind it (what is added to a map has no wire: extend)
        for (std::size_t ti = 0; !adding && ti < surface().size() && !q.low; ++ti) {
            const auto& e = surface()[ti].e;
            if (tag(e.tags, "railway") == "tram" || tag(e.tags, "electrified").find("contact_line") == std::string::npos || e.pieces.empty()) continue;
            const int spans = (std::max)(1, static_cast<int>(std::lround(e.length / 48.0)));
            for (int i = 0; i <= spans; ++i) {
                const double s0 = (std::min)(i * e.length / spans, e.length - 0.01);
                const Spot o = spot(e, s0);
                if (o.p.x < q.lo.x - 5 || o.p.y < q.lo.y - 5 || o.p.x > q.hi.x + 5 || o.p.y > q.hi.y + 5) continue;
                const double s = station::along(q.cuts, o.p);
                const auto w = station::where(q.cuts, s);
                const double v = dot(o.p - w.o, w.r);
                if (w.rail_lo == w.rail_hi || std::fabs(dot(o.p - w.o, right_of(w.r))) > 1.5) continue;
                const double by = w.rail_hi ? v - w.hi : w.lo - v; // (this platform's own track: right beside its edge)
                if (by < 0 || by > station::kClear + 0.6) continue;
                bool room = false; // (there is one by the track after all: plan_rail_things looked there)
                for (const double move : {0.0, 4.0, -4.0, 8.0, -8.0}) {
                    if (room || s0 + move < 0 || s0 + move > e.length) continue;
                    const Spot x = spot(e, s0 + move);
                    const auto others = rail_lines.across(x.p, right_of(x.d), 8);
                    for (const double side : {2.9, -2.9, 3.6, -3.6, 5.0, -5.0})
                        room = room || (road_gap(x.p + right_of(x.d) * side) > 0.5 && std::none_of(others.begin(), others.end(), [&](double v_) { return std::fabs(v_) > 0.5 && std::fabs(v_ - side) < 2.4; }));
                }
                if (room) continue;
                const V2d foot = w.at(w.rail_hi ? w.lo - 0.45 : w.hi + 0.45);
                const bool housed = std::any_of(q.houses[w.rail_lo].begin(), q.houses[w.rail_lo].end(), [&](const station::Span& h) { return s > h.s0 - 0.6 && s < h.s1 + 0.6; });
                const int by_house = area_at(foot, 1u);
                if (housed || len(foot - o.p) > 9.5 || street_gap(foot, false) < 0.5 || (by_house >= 0 && !of_station.count(areas[static_cast<std::size_t>(by_house)].id))) continue;
                station::draw_mast(m, (foot - q.mid) * k, terrain(foot) - z0, (o.p - q.mid) * k, o.z - z0), ++n_mast;
            }
        }
        put_at(q.stem, std::move(m), q.mid, z0, q.tile);
    }
    for (const auto& h : station_halls) {
        const V2d c = h.h.a + h.h.d * (h.h.wide / 2) + h.h.back * (h.h.deep / 2), behind = h.h.a + h.h.d * (h.h.wide / 2) + h.h.back * (h.h.deep + 1.5);
        TileKey t;
        fr.tile_of(c, t.first, t.second);
        if (!tile_order.count(t)) continue;
        const double k = fr.scale(t.second), ground_ = terrain(behind);
        double floor = terrain(c) + 0.3;
        bool roofed = false;
        if (h.plat >= 0) {
            const auto& q = plats[static_cast<std::size_t>(h.plat)];
            const double s = (h.h.at.s0 + h.h.at.s1) / 2;
            floor = station::where(q.cuts, s).z;
            roofed = std::any_of(q.mapped.begin(), q.mapped.end(), [&](const station::Span& r) { return s > r.s0 && s < r.s1; });
        } else if (h.near_) floor = (std::max)(floor, terrain(c) + station::kRailTop + station_look.high);
        station::Hall x = h.h;
        x.a = (x.a - c) * k, x.wide *= k, x.deep *= k;
        station::Model m;
        m.board = board_of(h.of);
        station::draw_hall(m, x, 0, (std::min)(ground_ - floor, 0.0), roofed, station_look);
        put_at("estacion_casa_" + std::string(h.id < 0 ? "r" : "") + std::to_string(h.id < 0 ? -h.id : h.id), std::move(m), c, floor, t);
    }
    log::info("routegen: stations: " + std::to_string(board.size()) + " with their name, " + std::to_string(n_mast) + " masts behind the platforms, like those of " + (station_look.cc.empty() ? std::string("nowhere known") : station_look.cc));
}

void Gen::add_stations(map::MapTileData& t) {
    if (const auto it = station_things.find({t.grid_x, t.grid_y}); it != station_things.end())
        for (const auto& g : it->second) put(t, sco_dir / (g.stem + ".sco"), g.p, g.z, 0, {}, 0, true);
}
