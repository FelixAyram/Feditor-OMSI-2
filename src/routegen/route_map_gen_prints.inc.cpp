// Part of route_map_gen.cpp: the houses as they stand. To the ones drawn on OpenStreetMap come those that only Overture
// has (Google's, Microsoft's and Esri's outlines), with what is known of their heights; then, where a town is built up
// to its sidewalks, each is brought to its street: turned square to it, its front on the sidewalk's edge, wall to wall
// with the next one. Ported from OpenAgus (src/zone/plan.rs, site.rs, align.rs, AGPL-3.0; see NOTICE.md).

int Gen::city_at(V2d p) const {
    double la = 0, lo = 0;
    fr.to_latlon(p, la, lo);
    return static_cast<int>(&look_of(land, la, lo, land_up) - all_looks().data());
}

// The towns whose houses stand wall to wall along the sidewalk, and whose outlines are drawn from photos (Latin America).
bool Gen::latin() const { return all_looks()[static_cast<std::size_t>(city_at({0, 0}))].row; }

double Gen::yard_of(int edge, bool left, int city) const {
    if (edge < 0 || net.edges[static_cast<std::size_t>(edge)].cls.rank > 0) return 0; // (on the bigger streets none)
    return setback_of(all_looks()[static_cast<std::size_t>(city)], hash_of(net.edges[static_cast<std::size_t>(edge)].way, left ? 2 : 1));
}

// Asks for the outlines and the heights while the streets are worked out.
void Gen::fetch_houses() {
    if (!opt.buildings || cross_only || asked.f.valid()) return;
    std::vector<Box> boxes;
    std::set<TileKey> on;
    for (const auto& k : tiles) on.insert(k);
    on.insert(ctx.begin(), ctx.end());
    for (const auto& k : on) {
        const V2d o = fr.tile_origin(k.first, k.second);
        Box b;
        fr.to_latlon(o, b.s, b.w);
        fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.n, b.e);
        boxes.push_back(b);
    }
    std::set<std::pair<int, int>> seen; // by 60 m: what can be seen from a street (only the line's own streets: little of it)
    if (opt.only_route)
        for (const auto& e : net.edges)
            for (std::size_t i = 0; i + 1 < e.line.size(); ++i) {
                const V2d a = e.line[i], b = e.line[i + 1];
                for (double s = 0, l = len(b - a); s <= l + 29; s += 30) {
                    const auto c = cell(a + (b - a) * (l > 0 ? (std::min)(1.0, s / l) : 0.0), 60);
                    for (int x = -2; x <= 2; ++x)
                        for (int y = -2; y <= 2; ++y) seen.insert({c.first + x, c.second + y});
                }
            }
    fetch_shops(boxes);
    const fs::path cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;
    double centre_la = 0, centre_lo = 0;
    fr.to_latlon({0, 0}, centre_la, centre_lo);
    asked.f = std::async(std::launch::async, [boxes = std::move(boxes), on = std::move(on), seen = std::move(seen), all = !opt.only_route, local = opt.own_ground && in_hong_kong(centre_la, centre_lo), measured = opt.own_ground, models = city_models_folder(opt.omsi_root), frame = fr, cache, stop = asked.stop, &job = job] {
        const auto t0 = std::chrono::steady_clock::now();
        const std::function<bool()> quit = [&job, stop] { return job.cancelled() || *stop; };
        Asked a;
        // (a city's own survey before what the world has: every building of it is measured there)
        std::string none;
        a.ok = local && hong_kong_buildings(boxes, cache, quit, a.prints, none);
        if (!none.empty() && !quit()) log::info("routegen: no buildings of Hong Kong's own: " + none);
        if (!a.ok) {
            a.prints.clear();
            if (measured) (void)measured_buildings(boxes, cache, models, quit, a.prints, a.who);
            const auto parts = std::stable_partition(a.prints.begin(), a.prints.end(), [](const Footprint& f) { return !f.part; });
            a.volumes.assign(std::make_move_iterator(parts), std::make_move_iterator(a.prints.end()));
            a.prints.erase(parts, a.prints.end());
            std::vector<Footprint> more;
            std::vector<Footprint> atlas; // (at the same time, from another server)
            std::string why_atlas;
            auto far_away = std::async(std::launch::async, [&] { return load_atlas(boxes, cache, quit, atlas, why_atlas); });
            a.ok = load_footprints(boxes, cache, quit, more, a.why, &a.parts) || !a.prints.empty();
            const bool world = far_away.get();
            // (of the world's, those where nobody has measured one)
            const auto square = [](double la, double lo) { return std::pair{static_cast<int>(std::floor(la * 2000)), static_cast<int>(std::floor(lo * 2000))}; };
            std::map<std::pair<int, int>, std::vector<int>> by;
            for (std::size_t i = 0; i < a.prints.size(); ++i) {
                double s = 90, w = 180, n = -90, e = -180;
                for (const auto& [la, lo] : a.prints[i].outer) s = (std::min)(s, la), n = (std::max)(n, la), w = (std::min)(w, lo), e = (std::max)(e, lo);
                const auto p = square(s, w), q = square(n, e);
                for (int y = p.first; y <= q.first; ++y)
                    for (int x = p.second; x <= q.second; ++x) by[{y, x}].push_back(static_cast<int>(i));
            }
            const auto within = [](const std::vector<LatLon>& r, const LatLon& c) {
                bool in = false;
                for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
                    if ((r[i].first > c.first) != (r[j].first > c.first) && c.second < (r[j].second - r[i].second) * (c.first - r[i].first) / (r[j].first - r[i].first) + r[i].second) in = !in;
                return in;
            };
            const auto middle = [](const std::vector<LatLon>& r) {
                LatLon c{};
                for (const auto& p : r) c.first += p.first / static_cast<double>(r.size()), c.second += p.second / static_cast<double>(r.size());
                return c;
            };
            const std::size_t surveyed = a.prints.size();
            for (auto& f : a.prints) f.surveyed = true;
            for (auto& f : more) {
                if (f.outer.empty()) continue;
                const LatLon c = middle(f.outer);
                const auto it = by.find(square(c.first, c.second));
                if (it != by.end() && std::any_of(it->second.begin(), it->second.end(), [&](int i) { const auto& r = a.prints[static_cast<std::size_t>(i)].outer; return within(r, c) || within(f.outer, middle(r)); })) continue;
                a.prints.push_back(std::move(f));
            }
            if (world && !quit()) {
                const auto had = a.prints.size();
                const auto [high, only] = add_atlas(a.prints, std::move(atlas));
                a.ok = a.ok || only > 0;
                log::info("routegen: world atlas: heights for " + std::to_string(high) + " of " + std::to_string(had) + " buildings, " + std::to_string(only) + " that nobody else has");
            }
            if (!why_atlas.empty() && !quit()) log::info("routegen: world atlas: " + why_atlas);
            if (!a.volumes.empty()) log::info("routegen: " + std::to_string(a.volumes.size()) + " measured volumes for the heights");
            if (surveyed) log::info("routegen: " + std::to_string(surveyed) + " measured buildings, " + std::to_string(a.prints.size() - surveyed) + " more of the world's");
        }
        std::vector<LatLon> places;
        std::erase_if(a.prints, [&](const Footprint& f) {
            V2d c{};
            for (const auto& p : f.outer) c = c + frame.to_plane(p.first, p.second) * (1.0 / static_cast<double>(f.outer.size()));
            TileKey k;
            frame.tile_of(c, k.first, k.second);
            if (!on.count(k) || (!all && !seen.count(cell(c, 60)))) return true;
            if (f.height > 0 || f.floors > 0) return false;
            double la = 0, lo = 0;
            frame.to_latlon(c, la, lo);
            places.push_back({la, lo});
            places.insert(places.end(), f.outer.begin(), f.outer.end());
            return false;
        });
        if (!places.empty() && !quit()) a.high = a.roofs.load(places, cache, quit, a.why_low);
        log::info("routegen: outlines and heights of the houses: " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
        return a;
    });
}

namespace {

using Outline = std::vector<V2d>; // counter-clockwise

struct LineUp {
    struct Move { // turned round a point (counter-clockwise), then moved
        V2d about;
        double turn = 0;
        V2d by;
        [[nodiscard]] V2d of(V2d p) const {
            const V2d q = p - about;
            const double c = std::cos(turn), s = std::sin(turn);
            return about + by + V2d{q.x * c - q.y * s, q.x * s + q.y * c};
        }
        [[nodiscard]] bool counts() const { return std::fabs(turn) > 0.006 || len(by) > 0.08; } // (it stands where it should already)
        [[nodiscard]] Outline of(const Outline& r) const {
            Outline o;
            o.reserve(r.size());
            for (const V2d p : r) o.push_back(of(p));
            return o;
        }
    };
    struct Street { // as a building sees it
        V2d along, away;           // from it to the building
        double line = 0, gap = 0;  // dot(away, p) on its sidewalk's edge; how far from it the building is (negative: in it)
        int edge = -1;             // which one, and on which side of it
        bool left = false;
    };
    struct Strip { // a street every few metres: how far it is paved to the left and right
        V2d p, d;
        double l = 0, r = 0;
        bool cross = false, level = true; // of a crossing; not a bridge
        int edge = -1;
    };
    struct Front { // one at the front of its plot, on its way to the street's line
        int i = 0;
        Street s;
        double turn = 0;
        V2d mid;                    // the middle of its front on the street's line, before it slides
        double half = 0, slide = 0; // half its width; how far along the street it goes
        bool held = false;          // a corner's, where the other street holds it
        double yard = 0;            // what is left free before it
        [[nodiscard]] V2d now() const { return mid + s.along * slide; }
    };
    struct Ground { // outlines found by where they are
        struct One {
            int i;
            Outline p;
            V2d lo, hi;
        };
        std::vector<One> v;
        std::unordered_map<std::int64_t, std::vector<int>> at;
        void add(int i, Outline p) {
            One o{i, std::move(p), {1e18, 1e18}, {-1e18, -1e18}};
            for (const V2d q : o.p) o.lo = {(std::min)(o.lo.x, q.x), (std::min)(o.lo.y, q.y)}, o.hi = {(std::max)(o.hi.x, q.x), (std::max)(o.hi.y, q.y)};
            const auto a = Gen::cell(o.lo, 12), b = Gen::cell(o.hi, 12);
            for (int x = a.first; x <= b.first; ++x)
                for (int y = a.second; y <= b.second; ++y) at[key({x, y})].push_back(static_cast<int>(v.size()));
            v.push_back(std::move(o));
        }
        template <class F> void others(V2d p, int me, F&& f) const {
            const auto it = at.find(key(Gen::cell(p, 12)));
            if (it == at.end()) return;
            for (const int k : it->second)
                if (const One& o = v[static_cast<std::size_t>(k)]; o.i != me && p.x >= o.lo.x && p.y >= o.lo.y && p.x <= o.hi.x && p.y <= o.hi.y && in_ring(o.p, p)) f(o.i);
        }
        [[nodiscard]] bool other(V2d p, int me = -1) const {
            bool is = false;
            others(p, me, [&](int) { is = true; });
            return is;
        }
    };

    static constexpr double kSlide = 6.0;  // the furthest one is moved along its street
    static constexpr double kClose = 1.6;  // the widest gap between two that is closed
    static constexpr double kSees = 45.0;  // the furthest street a building is turned square to
    static constexpr double kReach = 12.0; // the furthest one is brought up to
    static constexpr double kStep = 4.05;  // half of what lies between two strips

    const Gen& g;
    std::vector<Strip> st;
    std::unordered_map<std::int64_t, std::vector<int>> rough, fine; // by 40 m their middles, by 10 m all they cover
    double widest = 0;

    static std::int64_t key(std::pair<int, int> c) { return static_cast<std::int64_t>(c.first) * 4294967296ll + c.second; }

    explicit LineUp(const Gen& gen) : g(gen) {
        for (const auto& r : g.rs) {
            Strip s{r.p, r.d, r.road + r.wl, r.road + r.wr, r.edge < 0, r.lv == 0, r.edge};
            widest = (std::max)({widest, s.l, s.r});
            const auto n = static_cast<int>(st.size());
            rough[key(Gen::cell(s.p))].push_back(n);
            const double m = (std::max)(s.l, s.r) + kStep;
            const auto a = Gen::cell(s.p - V2d{m, m}, 10), b = Gen::cell(s.p + V2d{m, m}, 10);
            for (int x = a.first; x <= b.first; ++x)
                for (int y = a.second; y <= b.second; ++y) fine[key({x, y})].push_back(n);
            st.push_back(s);
        }
    }

    // ---- outlines ----

    static double area(const Outline& r) {
        double s = 0;
        for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) s += cross(r[j], r[i]);
        return s * 0.5;
    }
    static V2d middle_of(const Outline& r) {
        const V2d o = r[0];
        V2d c{};
        double a = 0;
        for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) {
            const double w = cross(r[j] - o, r[i] - o);
            c = c + (r[j] - o + r[i] - o) * w, a += w;
        }
        return std::fabs(a) > 1e-6 ? o + c * (1.0 / (3 * a)) : o;
    }
    // Without its shortest walls and the corners that hardly turn; empty: nothing is left of it.
    static Outline clean(const Outline& r, double least, double degrees) {
        Outline v;
        for (const V2d p : r)
            if (v.empty() || len(p - v.back()) >= least) v.push_back(p);
        while (v.size() > 1 && len(v.front() - v.back()) < least) v.pop_back();
        const double turn = std::sin(degrees * kPi / 180);
        for (bool more = true; more && v.size() >= 3;) {
            more = false;
            for (std::size_t i = 0; i < v.size() && !more; ++i) {
                const V2d a = v[i] - v[(i + v.size() - 1) % v.size()], b = v[(i + 1) % v.size()] - v[i];
                const double l = len(a) * len(b);
                if (l > 1e-12 && std::fabs(cross(a, b)) >= turn * l) continue;
                v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
                more = true;
            }
        }
        if (v.size() < 3 || std::fabs(area(v)) < 1e-6) return {};
        return v;
    }
    static Outline past(const Outline& r, V2d away, double line) { // what of it lies past a line
        Outline o;
        for (std::size_t i = 0; i < r.size(); ++i) {
            const V2d a = r[i], b = r[(i + 1) % r.size()];
            const double da = dot(away, a) - line, db = dot(away, b) - line;
            if (da >= 0) o.push_back(a);
            if ((da < 0 && db > 0) || (da > 0 && db < 0)) o.push_back(a + (b - a) * (da / (da - db)));
        }
        return o;
    }
    static bool simple(const Outline& r) { // no wall crosses another
        const std::size_t n = r.size();
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 2; j < n; ++j) {
                if (i == 0 && j + 1 == n) continue;
                const V2d a = r[i], b = r[i + 1], c = r[j], d = r[(j + 1) % n];
                const double s = cross(b - a, c - a), t = cross(b - a, d - a), u = cross(d - c, a - c), v = cross(d - c, b - c);
                if (((s > 0 && t < 0) || (s < 0 && t > 0)) && ((u > 0 && v < 0) || (u < 0 && v > 0))) return false;
            }
        return true;
    }
    static Outline hull(Outline p) {
        std::sort(p.begin(), p.end(), [](V2d a, V2d b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
        Outline h;
        for (int turn = 0; turn < 2; ++turn) {
            const auto base = h.size();
            for (const V2d q : p) {
                while (h.size() >= base + 2 && cross(h.back() - h[h.size() - 2], q - h.back()) <= 0) h.pop_back();
                h.push_back(q);
            }
            h.pop_back();
            std::reverse(p.begin(), p.end());
        }
        return h;
    }
    // About n places spread evenly inside (at least one, its middle).
    static std::vector<V2d> samples(const Outline& r, int n) {
        V2d lo = r[0], hi = r[0];
        for (const V2d p : r) lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y)};
        const double step = (std::max)(0.2, std::sqrt(std::fabs(area(r)) / n));
        std::vector<V2d> o;
        for (double y = lo.y + step * 0.5; y < hi.y; y += step)
            for (double x = lo.x + step * 0.5; x < hi.x; x += step)
                if (in_ring(r, {x, y})) o.push_back({x, y});
        if (o.empty()) o.push_back(middle_of(r));
        return o;
    }
    static std::vector<V2d> foot(const Outline& r) { // places along its walls
        std::vector<V2d> o;
        for (std::size_t i = 0; i < r.size(); ++i) {
            const V2d a = r[i], b = r[(i + 1) % r.size()];
            const int n = (std::clamp)(static_cast<int>(std::ceil(len(b - a) / 1.5)), 1, 40);
            for (int k = 0; k < n; ++k) o.push_back(a + (b - a) * (static_cast<double>(k) / n));
        }
        return o;
    }
    static std::pair<double, double> span(const Outline& r, V2d d) {
        std::pair<double, double> o{1e18, -1e18};
        for (const V2d p : r) o.first = (std::min)(o.first, dot(p, d)), o.second = (std::max)(o.second, dot(p, d));
        return o;
    }
    static double axis(const Outline& r) { // which way its walls run, give or take a quarter turn
        V2d s{};
        for (std::size_t i = 0; i < r.size(); ++i) {
            const V2d d = r[(i + 1) % r.size()] - r[i];
            const double a = std::atan2(d.y, d.x) * 4;
            s = s + V2d{std::cos(a), std::sin(a)} * len(d);
        }
        return std::atan2(s.y, s.x) / 4;
    }

    // ---- the streets ----

    template <class F> void strips(V2d c, double r, F&& f) const {
        const auto a = Gen::cell(c - V2d{r, r}), b = Gen::cell(c + V2d{r, r});
        for (int x = a.first; x <= b.first; ++x)
            for (int y = a.second; y <= b.second; ++y)
                if (const auto it = rough.find(key({x, y})); it != rough.end())
                    for (const int i : it->second)
                        if (const Strip& s = st[static_cast<std::size_t>(i)]; len(s.p - c) <= r) f(s);
    }
    static bool on(const Strip& s, V2d p) {
        const V2d q = p - s.p;
        if (s.cross) return len(q) < (std::max)(s.l, s.r);
        const double off = dot(q, right_of(s.d));
        return std::fabs(dot(q, s.d)) <= kStep && off > -s.l && off < s.r;
    }
    // On a street, its sidewalk or a crossing (only: a crossing).
    [[nodiscard]] bool paved(V2d p, bool only = false) const {
        const auto it = fine.find(key(Gen::cell(p, 10)));
        return it != fine.end() && std::any_of(it->second.begin(), it->second.end(), [&](int i) {
            const Strip& s = st[static_cast<std::size_t>(i)];
            return (s.cross || !only) && on(s, p);
        });
    }
    // The street a building (its middle at c) stands on, if its line is within reach: the nearest one, taking no account
    // of those that run as `skip` does.
    [[nodiscard]] std::optional<Street> street_of(const Outline& r, V2d c, double reach, const V2d* skip = nullptr) const {
        const auto round = foot(r);
        double wide = 0;
        for (const V2d p : r) wide = (std::max)(wide, len(p - c));
        struct Seen {
            double gap;
            V2d d, away;
            int edge;
            bool left;
        };
        std::vector<Seen> seen;
        strips(c, wide + reach + widest + kStep, [&](const Strip& s) {
            if (s.cross || !s.level || (skip && std::fabs(dot(*skip, s.d)) > 0.8)) return;
            const V2d to = right_of(s.d);
            const double side = dot(c - s.p, to) >= 0 ? 1 : -1, edge = side > 0 ? s.r : s.l;
            double gap = 1e18;
            for (const V2d p : round)
                if (std::fabs(dot(p - s.p, s.d)) <= kStep) gap = (std::min)(gap, dot(p - s.p, to) * side - edge);
            if (gap <= reach) seen.push_back({gap, s.d, to * side, s.edge, side < 0});
        });
        if (seen.empty()) return std::nullopt;
        const Seen best = *std::min_element(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.gap < b.gap; });
        // (its way: that of all of it before the building, not of a few metres)
        V2d d{};
        for (const auto& s : seen)
            if (s.gap < best.gap + 1.5 && dot(s.away, best.away) > 0.9) d = d + s.d * (dot(s.d, best.d) < 0 ? -1.0 : 1.0);
        Street o;
        o.along = len(d) > 1e-6 ? norm(d) : best.d;
        o.away = right_of(o.along);
        if (dot(o.away, best.away) < 0) o.away = o.away * -1.0;
        o.gap = best.gap, o.edge = best.edge, o.left = best.left;
        o.line = span(r, o.away).first - best.gap;
        return o;
    }

    // Each wall that stands on a sidewalk or in a street drawn in by itself, straight back as far as it takes (6 m at the
    // most): what is beside a street that bends keeps the rest of its shape. Nothing to draw in: as it was.
    [[nodiscard]] Outline drawn_back(Outline r) const {
        if (r.size() < 3) return r;
        if (area(r) < 0) std::reverse(r.begin(), r.end());
        return pull_walls(r, [&](V2d p) { return paved(p); });
    }

    // An outline as it can stand there: cut back from the streets it reaches into, as the front of a house is. Empty: it
    // stands in one.
    [[nodiscard]] Outline fit(Outline r, double keep = 0.55) const {
        const double whole = std::fabs(area(r));
        for (int n = 0; n < 4; ++n) { // (the street it reaches furthest into first)
            const V2d c = middle_of(r);
            double wide = 0;
            for (const V2d p : r) wide = (std::max)(wide, len(p - c));
            double deep = 0.02, line = 0;
            V2d away{};
            bool any = false;
            strips(c, wide + widest + kStep, [&](const Strip& s) {
                if (s.cross) return;
                const V2d to = right_of(s.d);
                const double side = dot(c - s.p, to) >= 0 ? 1 : -1, edge = side > 0 ? s.r : s.l;
                for (std::size_t i = 0; i < r.size(); ++i)
                    for (int k = 0; k < 4; ++k) {
                        const V2d p = r[i] + (r[(i + 1) % r.size()] - r[i]) * (k / 4.0) - s.p;
                        const double o = dot(p, to) * side;
                        if (std::fabs(dot(p, s.d)) > kStep || edge - o <= deep || o <= -(std::max)(s.l, s.r)) continue;
                        deep = edge - o, away = to * side, line = dot(away, s.p) + edge, any = true;
                    }
            });
            if (!any) { // a crossing: the corner cut off square to the way in from it
                V2d m{};
                std::vector<V2d> in;
                for (const V2d p : samples(r, 160))
                    if (paved(p, true)) in.push_back(p), m = m + p;
                if (in.empty()) break;
                m = m * (1.0 / static_cast<double>(in.size()));
                if (len(c - m) < 1e-6) return {};
                away = norm(c - m), line = -1e18;
                for (const V2d p : in) line = (std::max)(line, dot(away, p) + 0.3);
            }
            r = clean(past(r, away, line), 0.05, 2);
            if (r.empty() || std::fabs(area(r)) < (std::max)(whole * keep, 6.0)) return {};
        }
        if (!simple(r)) return {};
        const auto s = samples(r, 160);
        const auto in = std::count_if(s.begin(), s.end(), [&](V2d p) { return paved(p); });
        return static_cast<double>(in) > static_cast<double>(s.size()) * 0.03 ? Outline{} : r;
    }

    // ---- bringing them up to their streets ----

    [[nodiscard]] Move put(const Front& f, const Outline& p, V2d c) const { // turned, on the street's line, slid as far as it is
        Move m{c, f.turn, {}};
        m.by = f.s.away * (f.s.line + f.yard + 0.01 - span(m.of(p), f.s.away).first) + f.s.along * f.slide;
        return m;
    }
    // The same, with what a bend of the street does to it: no corner of it in the street, and one of them on its line.
    [[nodiscard]] Move place(const Front& f, const Outline& p, V2d c) const {
        Move m = put(f, p, c);
        for (int n = 0; n < 3; ++n) {
            const auto s = street_of(m.of(p), m.of(c), 4.0 + f.yard);
            if (!s || dot(s->away, f.s.away) < 0.8 || std::fabs(s->gap - f.yard) < 0.015) break;
            m.by = m.by + s->away * (f.yard + 0.01 - s->gap);
        }
        return m;
    }
    // Does something stand between a building and its street?
    static bool blocked(const Ground& ground, const Outline& p, int i, const Street& s) {
        const auto [a, b] = span(p, s.along);
        const double from = span(p, s.away).first;
        int stopped = 0;
        for (int k = 1; k <= 5; ++k) {
            const V2d at = s.along * (a + (b - a) * k / 6.0);
            for (double h = from - 0.4; h > s.line + 0.4; h -= 0.5)
                if (ground.other(at + s.away * h, i)) {
                    ++stopped;
                    break;
                }
        }
        return stopped >= 3;
    }
    // A front garden, as the photo has it: that house stands back on purpose.
    [[nodiscard]] bool garden(const Outline& p, const Street& s) const {
        const auto [a, b] = span(p, s.along);
        const double from = span(p, s.away).first;
        int n = 0, green = 0;
        for (int k = 1; k <= 5; ++k)
            for (double h = from - 0.7; h > s.line + 0.5; h -= 1)
                if (const V2d q = s.along * (a + (b - a) * k / 6.0) + s.away * h; g.has_aerial(q)) ++n, green += Gen::green(g.color(q, 0));
        return n >= 5 && green * 2 > n;
    }
    static double apart(const Front& a, const Front& b) { // the gap between two along the street (negative: how far they overlap)
        return std::fabs(dot(b.now() - a.now(), a.s.along)) - a.half - b.half;
    }
    // Those next to each other on a street, moved along it until wall meets wall: apart where they overlap, together over a
    // narrow gap.
    static void side_by_side(std::vector<Front>& v) {
        std::unordered_map<std::int64_t, std::vector<int>> at;
        for (std::size_t i = 0; i < v.size(); ++i) at[key(Gen::cell(v[i].mid, 60))].push_back(static_cast<int>(i));
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        for (std::size_t i = 0; i < v.size(); ++i) {
            const auto c = Gen::cell(v[i].mid, 60);
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    if (const auto it = at.find(key({c.first + x, c.second + y})); it != at.end())
                        for (const int k : it->second) {
                            const auto j = static_cast<std::size_t>(k);
                            if (j <= i) continue;
                            const Front &a = v[i], &b = v[j];
                            // (on the same side of the same street, allowing for a bend of it)
                            if (dot(a.s.away, b.s.away) < 0.97 || std::fabs(dot(b.mid - a.mid, a.s.away)) > 2) continue;
                            if (const double gap = apart(a, b); gap < kSlide && gap > -(std::min)(a.half, b.half) * 1.2) pairs.push_back({i, j});
                        }
        }
        for (int n = 0; n < 150; ++n) {
            double most = 0;
            for (const auto& [i, j] : pairs) {
                Front &a = v[i], &b = v[j];
                const double gap = apart(a, b);
                if (gap > kClose || std::fabs(gap) < 0.005 || (a.held && b.held)) continue;
                const double wa = a.held ? 0.0 : b.held ? 1.0 : 0.5, wb = 1 - wa;
                // (which way b lies from a, and the two each by its own street's way)
                const double same = dot(a.s.along, b.s.along) < 0 ? -1 : 1, to = dot(b.now() - a.now(), a.s.along) < 0 ? -1 : 1;
                const double sa = a.slide + to * gap * wa, sb = b.slide - to * same * gap * wb;
                most = (std::max)({most, std::fabs(sa - a.slide), std::fabs(sb - b.slide)});
                if (wa > 0) a.slide = (std::clamp)(sa, -kSlide, kSlide);
                if (wb > 0) b.slide = (std::clamp)(sb, -kSlide, kSlide);
            }
            if (most < 0.01) break;
        }
    }

    using Moves = std::vector<std::optional<Move>>; // (none: it stays as it is)
    // yards: whose look it has, for a house that may have a garden before it; -1: none
    [[nodiscard]] Moves once(const std::vector<Outline>& all, const std::vector<char>& still, const std::vector<int>& yards) const {
        const int n = static_cast<int>(all.size());
        Moves out(all.size());
        Ground ground;
        for (int i = 0; i < n; ++i) ground.add(i, all[static_cast<std::size_t>(i)]);
        std::vector<Front> of(all.size());
        std::vector<char> how(all.size(), 0); // 0 stays, 1 only turned, 2 brought up
        parallel(n, workers(), g.job, [&](int k) {
            const auto i = static_cast<std::size_t>(k);
            if (still[i]) return;
            const Outline& p = all[i];
            const V2d c = middle_of(p);
            const auto s = street_of(p, c, kSees);
            if (!s) return;
            Front& f = of[i];
            f.i = k, f.s = *s;
            // (the least turn that sets its walls along the street or square to it)
            const double q = kPi / 2;
            double t = std::fmod(std::atan2(s->along.y, s->along.x) - axis(p) + q * 0.5, q);
            if (t < 0) t += q;
            f.turn = t - q * 0.5;
            how[i] = 1;
            if (s->gap > kReach || blocked(ground, p, k, *s) || (s->gap > 4 && garden(p, *s))) return;
            how[i] = 2;
            if (yards[i] >= 0) f.yard = g.yard_of(s->edge, s->left, yards[i]);
            const auto [a, b] = span(Move{c, f.turn, {}}.of(p), s->along);
            f.mid = s->along * ((a + b) * 0.5) + s->away * s->line, f.half = (b - a) * 0.5;
            // the other street of a corner: its line is kept too
            if (const auto o = street_of(put(f, p, c).of(p), c, kSlide, &s->along))
                if (const double w = dot(o->away, s->along); std::fabs(w) > 0.5 && std::fabs(o->gap / w) <= kSlide) f.slide = -o->gap / w, f.held = true;
        });
        std::vector<Front> fronts;
        for (int i = 0; i < n; ++i)
            if (how[static_cast<std::size_t>(i)] == 2) fronts.push_back(of[static_cast<std::size_t>(i)]);
        side_by_side(fronts);
        std::vector<std::array<Move, 2>> best(fronts.size());
        parallel(static_cast<int>(fronts.size()), workers(), g.job, [&](int k) {
            Front f = fronts[static_cast<std::size_t>(k)];
            const Outline& p = all[static_cast<std::size_t>(f.i)];
            const V2d c = middle_of(p);
            best[static_cast<std::size_t>(k)][0] = place(f, p, c);
            f.slide = 0;
            best[static_cast<std::size_t>(k)][1] = place(f, p, c);
        });
        // the largest first: each takes the best of its places that is free
        Ground taken;
        std::vector<std::pair<int, int>> order; // which, and its place among the fronts (-1: only turned)
        for (std::size_t k = 0; k < fronts.size(); ++k) order.push_back({fronts[k].i, static_cast<int>(k)});
        for (int i = 0; i < n; ++i)
            if (how[static_cast<std::size_t>(i)] == 0) taken.add(i, all[static_cast<std::size_t>(i)]);
            else if (how[static_cast<std::size_t>(i)] == 1) order.push_back({i, -1});
        std::vector<double> size(all.size());
        for (std::size_t i = 0; i < all.size(); ++i) size[i] = std::fabs(area(all[i]));
        std::stable_sort(order.begin(), order.end(), [&](const auto& a, const auto& b) {
            if ((a.second < 0) != (b.second < 0)) return b.second < 0;
            return size[static_cast<std::size_t>(a.first)] > size[static_cast<std::size_t>(b.first)];
        });
        for (const auto& [i, k] : order) {
            if (g.job.cancelled()) return out;
            const Outline& p = all[static_cast<std::size_t>(i)];
            const V2d c = middle_of(p);
            std::vector<Move> ways;
            if (k >= 0) ways = {best[static_cast<std::size_t>(k)][0], best[static_cast<std::size_t>(k)][1]};
            ways.push_back({c, of[static_cast<std::size_t>(i)].turn, {}});
            ways.push_back({c, 0, {}});
            double least = 1e18;
            Move m = ways.back();
            for (const Move& w : ways) {
                const auto s = samples(w.of(p), 90);
                double met = 0, road = 0;
                for (const V2d q : s) met += taken.other(q, i), road += paved(q);
                const double all_ = static_cast<double>(s.size()), bad = (std::max)(0.0, met / all_ - 0.08) + (std::max)(0.0, road / all_ - 0.25);
                if (bad < least - 1e-9) least = bad, m = w;
                if (bad <= 0) break;
            }
            taken.add(i, m.of(p));
            if (m.counts()) out[static_cast<std::size_t>(i)] = m;
        }
        return out;
    }
    static std::vector<Outline> moved(const std::vector<Outline>& all, const Moves& m) {
        std::vector<Outline> o;
        o.reserve(all.size());
        for (std::size_t i = 0; i < all.size(); ++i) o.push_back(m[i] ? m[i]->of(all[i]) : all[i]);
        return o;
    }
    // How each goes to its street. Those too far from it, or behind another, are only turned; still: not touched.
    [[nodiscard]] Moves to_streets(const std::vector<Outline>& all, const std::vector<char>& still, const std::vector<int>& yards) const {
        Moves out = once(all, still, yards);
        for (int n = 0; n < 3 && !g.job.cancelled(); ++n) { // (those that made room let others settle)
            const auto more = once(moved(all, out), still, yards);
            bool any = false;
            for (std::size_t i = 0; i < all.size(); ++i) {
                if (!more[i]) continue;
                any = true;
                const Move was = out[i] ? *out[i] : Move{middle_of(all[i]), 0, {}};
                const Move sum{was.about, was.turn + more[i]->turn, more[i]->of(was.of(was.about)) - was.about};
                out[i] = sum.counts() ? std::optional<Move>(sum) : std::nullopt;
            }
            if (!any) break;
        }
        // where there is no room for all (a sharp corner of two streets), those that got in each other's way go back: they
        // stood clear of one another before
        for (int n = 0; n < 8 && !g.job.cancelled(); ++n) {
            const auto now = moved(all, out);
            Ground ground;
            for (std::size_t i = 0; i < now.size(); ++i) ground.add(static_cast<int>(i), now[i]);
            std::vector<std::atomic<char>> back(all.size());
            parallel(static_cast<int>(now.size()), workers(), g.job, [&](int k) {
                const auto s = samples(now[static_cast<std::size_t>(k)], 60);
                std::set<int> who;
                std::size_t met = 0;
                for (const V2d q : s) ground.others(q, k, [&](int j) { ++met, who.insert(j); });
                if (met * 100 <= s.size() * 12) return;
                who.insert(k);
                for (const int j : who) back[static_cast<std::size_t>(j)] = 1;
            });
            bool any = false;
            for (std::size_t i = 0; i < all.size(); ++i)
                if (back[i] && out[i]) out[i].reset(), any = true;
            if (!any) break;
        }
        return out;
    }
};

} // namespace

// The outlines put together, brought up to their streets and cut back from them, before anything else asks what is built
// where. One that cannot stand anywhere is no building any more (kind 7).
void Gen::real_houses() {
    told.assign(areas.size(), Told{});
    rs_streets = rs.size();
    if (!opt.buildings || cross_only) return;
    const auto t0 = std::chrono::steady_clock::now();
    Asked a;
    if (asked.f.valid()) {
        if (asked.f.wait_for(std::chrono::seconds(0)) != std::future_status::ready) job.set(tr_lit("Bajando los contornos y las alturas de los edificios"));
        try {
            a = asked.f.get();
        } catch (const std::exception& e) {
            a.why = e.what();
        }
    }
    if (job.cancelled()) return;
    if (!a.who.empty()) {
        std::string s;
        for (const auto& w : a.who) s += (s.empty() ? "" : ", ") + w;
        job.note(tr_lit("Edificios medidos: ") + s);
        const fs::path credits = map_dir / "fuentes_edificios.txt"; // (their licences ask to be named; a map made larger keeps the ones it had)
        std::set<std::string> all = a.who;
        if (std::ifstream had(credits, std::ios::binary); had)
            for (std::string w; std::getline(had, w);) {
                while (!w.empty() && (w.back() == '\r' || w.back() == ' ')) w.pop_back();
                if (!w.empty()) all.insert(w);
            }
        std::ofstream f(credits, std::ios::binary | std::ios::trunc);
        for (const auto& w : all) f << w << "\r\n";
    }
    if (!a.ok) {
        log::info("routegen: no outlines of Overture: " + a.why);
        job.note(tr_lit("Sin los contornos de Overture: los edificios que OpenStreetMap no tiene se arman por la foto"));
    }
    const auto drawn = areas.size();
    struct Print {
        Outline p;
        int on = -1; // the building of the map it is (-2: it is on several, or no building)
        double estimate = 0;
    };
    const auto inside = [&](const Outline& p, int n) {
        std::vector<LatLon> o;
        for (const V2d q : LineUp::samples(p, n)) {
            double la = 0, lo = 0;
            fr.to_latlon(q, la, lo);
            o.push_back({la, lo});
        }
        return o;
    };
    std::vector<Print> v(a.prints.size());
    std::unordered_set<std::uint64_t> pieced; // (what its parts are mapped of stands where it is, as they do)
    for (const auto& f : a.parts) pieced.insert(f.parent);
    parallel(static_cast<int>(v.size()), workers(), job, [&](int k) {
        const Footprint& f = a.prints[static_cast<std::size_t>(k)];
        Print& q = v[static_cast<std::size_t>(k)];
        q.on = -2;
        if (f.kind == "roof" || f.kind == "carport") return;
        Outline p;
        for (const auto& [la, lo] : f.outer) p.push_back(fr.to_plane(la, lo));
        p = LineUp::clean(p, 0.35, 6);
        if (p.empty()) return;
        if (LineUp::area(p) < 0) std::reverse(p.begin(), p.end());
        if (!LineUp::simple(p)) p = LineUp::hull(p);
        if (p.size() < 3 || LineUp::area(p) < 15) return;
        std::map<int, int> on;
        const auto s = LineUp::samples(p, 40);
        int all = 0;
        for (const V2d c : s)
            if (const int i = area_at(c, 1u); i >= 0) ++on[i], ++all;
        if (f.height <= 0 && f.floors <= 0) {
            q.estimate = a.roofs.of(inside(p, 50));
            if (q.estimate <= 0) q.estimate = f.guess;
        }
        q.p = std::move(p);
        if (all * 10 <= static_cast<int>(s.size())) {
            q.on = -1;
            return;
        }
        for (const auto& [i, n] : on)
            if (n * 2 > static_cast<int>(s.size())) q.on = i;
        // (a tower out of a far larger building of the map is one more of its own, not that one's height)
        if (f.group == "tower" && q.on >= 0 && std::fabs(LineUp::area(areas[static_cast<std::size_t>(q.on)].p)) > 1.8 * std::fabs(LineUp::area(q.p))) q.on = -1;
    });
    if (job.cancelled()) return;
    int more = 0;
    for (std::size_t k = 0; k < v.size(); ++k) {
        const Footprint& f = a.prints[k];
        Told t{f.height, v[k].estimate, f.floors, false, 0};
        t.exact = f.surveyed || pieced.count(f.key);
        if (v[k].on >= 0 && pieced.count(f.key)) told[static_cast<std::size_t>(v[k].on)].exact = true;
        if (f.skin && opt.real_skins && !v[k].p.empty()) t.skins.push_back(f.skin), t.skinned = LineUp::area(v[k].p);
        if (v[k].on >= 0) {
            Told& on = told[static_cast<std::size_t>(v[k].on)];
            if (!t.skins.empty()) on.skins.push_back(t.skins[0]), on.skinned += t.skinned, t.skins = on.skins, t.skinned = on.skinned;
            else t.skins = on.skins, t.skinned = on.skinned;
            t.exact = on.exact;
            if (Told& had = told[static_cast<std::size_t>(v[k].on)]; had.height <= 0 && had.estimate <= 0 && had.floors <= 0) had = t;
            continue;
        }
        if (v[k].on == -2) continue;
        Area b;
        b.p = std::move(v[k].p);
        b.kind = 0;
        print_tags.push_back({{"building", f.kind.empty() ? "yes" : f.kind}, {"overture", f.group.empty() ? "yes" : f.group}});
        print_tags.back().insert(print_tags.back().end(), f.roof_tags.begin(), f.roof_tags.end());
        b.tags = &print_tags.back();
        b.id = -(std::int64_t{1} << 62) + static_cast<std::int64_t>(f.key >> 4); // (nothing of the map has that)
        areas.push_back(std::move(b));
        told.push_back(t);
        ++more;
    }
    prints_ok = a.ok;
    // those of the map that Overture has not got yet
    if (a.high)
        parallel(static_cast<int>(drawn), workers(), job, [&](int k) {
            const auto i = static_cast<std::size_t>(k);
            if (areas[i].kind == 0 && told[i].height <= 0 && told[i].estimate <= 0 && told[i].floors <= 0) told[i].estimate = a.roofs.of(inside(areas[i].p, 50));
        });

    if (!a.volumes.empty()) { // (a building is as high as most of it: the median of what stands on it)
        LineUp::Ground on;
        for (std::size_t i = 0; i < a.volumes.size(); ++i) {
            Outline p;
            for (const auto& [la, lo] : a.volumes[i].outer) p.push_back(fr.to_plane(la, lo));
            on.add(static_cast<int>(i), std::move(p));
        }
        std::atomic<int> known{0};
        parallel(static_cast<int>(areas.size()), workers(), job, [&](int k) {
            const auto i = static_cast<std::size_t>(k);
            if (areas[i].kind != 0 || areas[i].p.size() < 3) return;
            const auto s = LineUp::samples(areas[i].p, 60);
            std::vector<double> high;
            for (const V2d q : s) {
                double top = 0;
                on.others(q, -1, [&](int j) { top = (std::max)(top, a.volumes[static_cast<std::size_t>(j)].height); });
                if (top > 0) high.push_back(top);
            }
            if (high.size() * 3 < s.size() || high.empty()) return;
            std::nth_element(high.begin(), high.begin() + static_cast<std::ptrdiff_t>(high.size() / 2), high.end());
            told[i].height = high[high.size() / 2], told[i].floors = 0;
            ++known;
        });
        log::info("routegen: " + std::to_string(known.load()) + " buildings with a measured height");
    }

    // each to its street
    const bool row = latin();
    const LineUp up(*this);
    static const std::set<std::string> kStay{"church", "cathedral", "chapel", "mosque", "synagogue", "temple", "stadium", "grandstand", "train_station", "transportation", "hospital", "school", "university", "college", "monastery",
                                             "government", "civic", "public", "silo", "storage_tank", "greenhouse", "castle", "roof", "ruins"};
    std::vector<std::size_t> who;
    std::vector<Outline> ring;
    std::vector<char> still;
    std::vector<int> yards;
    for (std::size_t i = 0; i < areas.size(); ++i) {
        Area& b = areas[i];
        if (b.kind != 0) continue;
        if (i < drawn) {
            if (!row) continue; // (drawn to the metre: nothing to put right)
            Outline p = LineUp::clean(b.p, 0.3, 3);
            if (p.empty()) continue;
            if (LineUp::area(p) < 0) std::reverse(p.begin(), p.end());
            b.p = std::move(p);
        }
        who.push_back(i);
        ring.push_back(b.p);
        still.push_back(!row || told[i].exact || (i < drawn && b.id < 0) || LineUp::area(b.p) > 2500 || kStay.count(tag(*b.tags, "building")) || !LineUp::simple(b.p));
        const std::string& is = tag(*b.tags, "building");
        const Told& t = told[i];
        const bool home = (is == "yes" || is == "house" || is == "detached" || is == "residential" || is == "semidetached_house" || is == "bungalow") && tag(*b.tags, "shop").empty() &&
                          LineUp::area(b.p) > 40 && LineUp::area(b.p) < 320 && t.height < 8 && t.estimate < 8 && t.floors < 3;
        yards.push_back(home ? city_at(LineUp::middle_of(b.p)) : -1);
    }
    LineUp::Moves moves(ring.size());
    if (row) moves = up.to_streets(ring, still, yards);
    if (job.cancelled()) return;
    std::vector<Outline> as_is(ring.size()), at_street(ring.size());
    parallel(static_cast<int>(ring.size()), workers(), job, [&](int k) {
        const auto i = static_cast<std::size_t>(k);
        if (who[i] < drawn && still[i]) as_is[i] = ring[i]; // (plan_houses says whether it is in a street)
        else as_is[i] = up.fit(ring[i]);
        if (moves[i]) at_street[i] = up.fit(moves[i]->of(ring[i]));
    });
    if (job.cancelled()) return;
    LineUp::Ground stands;
    for (std::size_t i = 0; i < drawn && !row; ++i)
        if (areas[i].kind == 0) stands.add(static_cast<int>(i), areas[i].p);
    int in_street = 0, on_other = 0, brought = 0, quays = 0;
    std::vector<std::size_t> order(ring.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    (void)std::stable_partition(order.begin(), order.end(), [&](std::size_t i) { return still[i] != 0; }); // (what stays has the first word)
    for (const std::size_t i : order) {
        Area& b = areas[who[i]];
        const bool fixed = who[i] < drawn && still[i];
        if (who[i] >= drawn && quay_strip(ring[i], [&](V2d p) { return area_at(p, 1u << 1) >= 0; })) {
            b.kind = 7, ++quays;
            continue;
        }
        const Outline* got = nullptr;
        bool met = false;
        for (const Outline* p : {&at_street[i], &as_is[i]}) {
            if (p->empty() || got) continue;
            const auto s = LineUp::samples(*p, 120);
            const auto n = std::count_if(s.begin(), s.end(), [&](V2d q) { return stands.other(q); });
            if (!fixed && static_cast<double>(n) > static_cast<double>(s.size()) * 0.10) met = true;
            else got = p;
        }
        if (!got) {
            b.kind = 7;
            ++(met ? on_other : in_street);
            continue;
        }
        brought += got == &at_street[i];
        stands.add(static_cast<int>(who[i]), *got);
        // (its photographed shape cannot be cut back or moved, nor cover only a corner of what the map has)
        if (Told& t = told[who[i]]; !t.skins.empty() && (got == &at_street[i] || std::fabs(LineUp::area(*got)) < 0.8 * std::fabs(LineUp::area(ring[i])))) t.skins.clear();
        b.p = *got;
        told[who[i]].placed = !fixed;
        if (got == &at_street[i] && yards[i] >= 0)
            if (const auto s = up.street_of(*got, LineUp::middle_of(*got), 9.0); s && s->gap > 0.4) told[who[i]].yard = s->gap;
    }
    int measured = 0, guessed = 0, unknown = 0;
    for (std::size_t i = 0; i < areas.size(); ++i) {
        Area& b = areas[i];
        if (b.kind != 0 || b.p.empty()) continue;
        const Told& t = told[i];
        ++(t.height > 0 || t.floors > 0 || !tag(*b.tags, "height").empty() || !tag(*b.tags, "building:levels").empty() ? measured : t.estimate > 0 ? guessed : unknown);
        b.lo = b.hi = b.p[0];
        for (const V2d p : b.p) b.lo = {(std::min)(b.lo.x, p.x), (std::min)(b.lo.y, p.y)}, b.hi = {(std::max)(b.hi.x, p.x), (std::max)(b.hi.y, p.y)};
        const auto c0 = cell(b.lo, 100), c1 = cell(b.hi, 100);
        for (int x = c0.first; x <= c1.first; ++x)
            for (int y = c0.second; y <= c1.second; ++y)
                if (auto& at = area_grid[{x, y}]; std::find(at.begin(), at.end(), static_cast<int>(i)) == at.end()) at.push_back(static_cast<int>(i));
    }
    if (quays) log::info("routegen: " + std::to_string(quays) + " strips along the water are no buildings");
    join_parts(a.parts);
    char line[400];
    std::snprintf(line, sizeof(line), "routegen: outlines: %d houses more than OpenStreetMap has (Overture: %d there), %d brought up to their street, left out: %d in a street, %d on another; heights: %d measured, %d estimated by Google, %d not known%s; %.1f s",
                  more, static_cast<int>(a.prints.size()), brought, in_street, on_other, measured, guessed, unknown, a.why_low.empty() ? "" : (" (" + a.why_low + ")").c_str(),
                  std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    log::info(line);
}
