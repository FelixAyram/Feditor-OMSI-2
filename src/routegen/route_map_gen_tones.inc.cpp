// Part of route_map_gen.cpp: which asphalt and which sidewalk each street has, by its colour on the photo. Few kinds
// (art.hpp), one for all of a street: it does not change from one block to the next.

void Gen::write_tones(std::ostream& o) const {
    if (pal.ref <= 0) return;
    o << "tonos " << pal.ref << ' ' << pal.ref_walk;
    for (const auto& c : pal.road) o << ' ' << c.r << ' ' << c.g << ' ' << c.b;
    for (const auto& c : pal.side) o << ' ' << c.r << ' ' << c.g << ' ' << c.b;
    o << '\n';
}

std::pair<int, int> Gen::cross_look(int ci) const {
    double n[kTones] = {}, w[kWalks] = {};
    const auto& on = net.clusters[static_cast<std::size_t>(ci)].edges;
    int s[4] = {}, all = 0; // (paved as most of its streets are: build_crossing)
    for (const int ei : on) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.pieces.empty() || e.cls.bus_lane) continue;
        ++s[(std::clamp)(e.cls.surf, 0, 3)], ++all;
    }
    const int won = s[1] * 2 > all ? 1 : 0; // (a tone of setts is not one of asphalt)
    for (const int ei : on) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.pieces.empty() || e.cls.bus_lane) continue;
        const double more = 1 + 0.1 * e.cls.rank; // (as many of each: the main road's)
        if (e.cls.surf == won) n[(std::clamp)(e.cls.tone, 0, kTones - 1)] += more;
        if (e.cls.side_dm() >= 10) w[(std::clamp)(e.cls.walk, 0, kWalks - 1)] += more;
    }
    return {static_cast<int>(std::max_element(n, n + kTones) - n), static_cast<int>(std::max_element(w, w + kWalks) - w)};
}

namespace {
struct Swatch { // a surface as the photo has it
    float l = 0, warm = 0, rough = 0; // lightness; red over blue; how much it changes from one metre to the next: both by its lightness
    double metres = 0;                // of street it was seen on (0: not seen)
};
float light_of(Rgb c) { return (c.r + c.g + c.b) / 3.f; }
float middle(std::vector<float> v, double at = 0.5) {
    if (v.empty()) return 0;
    const auto k = static_cast<std::ptrdiff_t>(static_cast<double>(v.size() - 1) * at);
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return v[static_cast<std::size_t>(k)];
}
// the middle of a list of (value, weight)
float weighted_middle(std::vector<std::pair<float, double>> v) {
    std::sort(v.begin(), v.end());
    double all = 0, s = 0;
    for (const auto& q : v) all += q.second;
    for (const auto& q : v)
        if ((s += q.second) * 2 >= all) return q.first;
    return 0;
}
} // namespace

void Gen::tone_streets() {
    fetch_houses(); // (the streets lie where they will: meanwhile the outlines of the houses along them come down)
    start_looks();
    const auto n = net.edges.size();
    // under the trees, in the shade and where a car stands it is not the street's own colour
    const auto clean = [&](std::vector<Rgb>& v, float& l, float& warm) {
        std::erase_if(v, [](Rgb c) {
            const float hi = (std::max)({c.r, c.g, c.b}), lo = (std::min)({c.r, c.g, c.b});
            return hi < 38 || lo > 236 || green(c) || (c.g > c.r * 1.05f && c.g > c.b * 1.12f) || hi - lo > 0.42f * hi + 8;
        });
        if (v.size() < 8) return false;
        std::sort(v.begin(), v.end(), [](Rgb a, Rgb b) { return light_of(a) < light_of(b); });
        // (what lies between the shade below and the cars and paint above)
        float r = 0, b = 0, k = 0;
        for (std::size_t i = v.size() * 45 / 100; i < v.size() * 75 / 100 + 1 && i < v.size(); ++i) r += v[i].r, b += v[i].b, l += light_of(v[i]), k += 1;
        l /= k;
        warm = (r - b) / k / (std::max)(l, 1.f);
        return true;
    };
    std::vector<Swatch> road(n), side(n);
    parallel(static_cast<int>(n), workers(), job, [&](int i) {
        const auto at = static_cast<std::size_t>(i);
        const auto& e = net.edges[at];
        if (e.inner || e.pieces.empty() || e.line.size() < 2 || e.tunnel || e.cls.bus_lane) return;
        std::vector<Rgb> a, w;
        std::vector<float> step;
        double m = 0;
        for (std::size_t j = 0; j + 1 < e.line.size(); ++j) {
            const V2d d = norm(e.line[j + 1] - e.line[j]), r = right_of(d);
            const double l = len(e.line[j + 1] - e.line[j]);
            for (double q = 2; q < l; q += 4) {
                const V2d c = e.line[j] + d * q;
                if (!has_aerial(c)) continue;
                m += 4;
                const double h = e.cls.road_half();
                for (const double x : {-0.55, -0.2, 0.2, 0.55}) {
                    const Rgb k = color(c + r * (x * h), 0), k2 = color(c + r * (x * h) + d * 1.3, 0);
                    a.push_back(k);
                    if (const float s = light_of(k); s > 40 && !green(k)) step.push_back(std::fabs(s - light_of(k2)) / s);
                }
                for (const int s : {-1, 1})
                    if (const double wd = 0.1 * (s < 0 ? e.cls.side_l_dm : e.cls.side_r_dm); wd >= 1)
                        for (const double x : {0.35, 0.65}) w.push_back(color(c + r * (s * (h + x * wd)), 0));
            }
        }
        if (clean(a, road[at].l, road[at].warm)) road[at].metres = m, road[at].rough = middle(step);
        if (clean(w, side[at].l, side[at].warm)) side[at].metres = m;
    });
    if (job.cancelled()) return;

    // one street, one kind: joined where they run on into each other or have the same name at a crossing
    std::vector<int> up(n);
    std::iota(up.begin(), up.end(), 0);
    const auto root = [&](int i) {
        while (up[static_cast<std::size_t>(i)] != i) i = up[static_cast<std::size_t>(i)] = up[static_cast<std::size_t>(up[static_cast<std::size_t>(i)])];
        return i;
    };
    const auto join = [&](int a, int b) { up[static_cast<std::size_t>(root(a))] = root(b); };
    for (const auto& c : net.clusters)
        for (std::size_t i = 0; i < c.edges.size(); ++i)
            for (std::size_t j = i + 1; j < c.edges.size(); ++j) {
                const auto &a = net.edges[static_cast<std::size_t>(c.edges[i])], &b = net.edges[static_cast<std::size_t>(c.edges[j])];
                if (c.joint || (!a.name.empty() && a.name == b.name) || (a.way && a.way == b.way)) join(c.edges[i], c.edges[j]);
            }
    std::map<int, std::vector<int>> groups_;
    for (std::size_t i = 0; i < n; ++i) groups_[root(static_cast<int>(i))].push_back(static_cast<int>(i));

    std::vector<std::pair<float, double>> rl, rw, rr, sl, sw;
    for (std::size_t i = 0; i < n; ++i) {
        if (road[i].metres > 0) rl.push_back({road[i].l, road[i].metres}), rw.push_back({road[i].warm, road[i].metres}), rr.push_back({road[i].rough, road[i].metres});
        if (side[i].metres > 0) sl.push_back({side[i].l, side[i].metres}), sw.push_back({side[i].warm, side[i].metres});
    }
    const float warm = weighted_middle(rw), rough = weighted_middle(rr), warm_side = weighted_middle(sw);
    const bool fresh = pal.ref <= 0; // (a map made larger keeps its own)
    if (fresh) {
        if (rl.size() < 4) { // (no photo: by what kind of street each is)
            if (pal.style)
                for (auto& e : net.edges)
                    if (!e.old && !e.inner && !e.pieces.empty()) street_guess(*pal.style, e.tags, e.name, e.cls);
            return;
        }
        pal.ref = weighted_middle(rl), pal.ref_walk = sl.empty() ? pal.ref * 1.4f : weighted_middle(sl);
    }

    // the kinds the map has already: along its streets, and those that go on from one of them
    const auto old_look = [&](const Edge& e) -> const RoadClass* {
        if (e.old) return &e.cls;
        if (e.line.size() < 2) return nullptr;
        for (const auto& o : old_edges)
            if (o.line.size() > 1)
                for (const V2d p : {e.line.front(), e.line.back()})
                    if (len(p - o.line.front()) < 1.5 || len(p - o.line.back()) < 1.5) return &o.cls;
        return nullptr;
    };
    const auto summed = [&](const std::vector<int>& g, const std::vector<Swatch>& of) {
        std::vector<std::pair<float, double>> l, w, r;
        Swatch s;
        for (const int i : g)
            if (const auto& q = of[static_cast<std::size_t>(i)]; q.metres > 0) l.push_back({q.l, q.metres}), w.push_back({q.warm, q.metres}), r.push_back({q.rough, q.metres}), s.metres += q.metres;
        if (s.metres > 0) s.l = weighted_middle(l), s.warm = weighted_middle(w), s.rough = weighted_middle(r);
        return s;
    };
    struct Kind {
        std::vector<std::pair<float, double>> l;
        double metres = 0;
    } made_road[kTones], made_side[kWalks];
    for (const auto& [r, g] : groups_) {
        const RoadClass* old = nullptr;
        for (const int i : g)
            if (!old) old = old_look(net.edges[static_cast<std::size_t>(i)]);
        int tone = 0, walk = 0;
        const Swatch a = summed(g, road), w = summed(g, side);
        if (old) tone = old->surf ? 0 : old->tone, walk = old->walk; // (which setts it has says nothing of asphalt)
        else {
            if (a.metres >= 24) {
                const float k = a.l / pal.ref;
                if (k > 1.36f && a.rough < rough * 1.3f) tone = 4;
                else if (k > 0.9f && a.warm > warm + 0.075f) tone = 5;
                else if (k > 1.13f) tone = 2;
                else if (k < 0.87f) tone = 1;
                else if (a.rough > rough * 1.35f) tone = 3;
            }
            if (w.metres >= 24) {
                const float k = w.l / pal.ref_walk, c = w.warm - warm_side;
                if (c > 0.12f) walk = k > 1.02f ? 1 : 4;
                else if (c > 0.05f && k > 0.95f) walk = 1;
                else if (k > 1.16f) walk = 3;
                else if (k < 0.86f) walk = 2;
                else if (c < -0.05f) walk = 2;
                else if (k > 1.05f) walk = 5;
            }
        }
        // what the map says goes before what the photo seems to show
        std::map<int, double> said_road, said_side;
        for (const int i : g) {
            const auto& e = net.edges[static_cast<std::size_t>(i)];
            if (const auto& s = tag(e.tags, "smoothness"); s == "bad" || s == "very_bad" || s == "horrible") said_road[3] += e.length;
            for (const char* key : {"sidewalk:surface", "sidewalk:both:surface", "sidewalk:left:surface", "sidewalk:right:surface"}) {
                const auto& s = tag(e.tags, key);
                if (s == "concrete" || s == "asphalt") said_side[3] += e.length;
                else if (s == "sett" || s == "bricks" || s == "unhewn_cobblestone") said_side[4] += e.length;
                else if (s == "concrete:plates") said_side[5] += e.length;
            }
        }
        double whole = 0;
        for (const int i : g) whole += net.edges[static_cast<std::size_t>(i)].length;
        if (!old) {
            for (const auto& [k, m] : said_road) if (m * 2 > whole) tone = k;
            for (const auto& [k, m] : said_side) if (m * 2 > whole) walk = k;
        }
        for (const int i : g) {
            auto& e = net.edges[static_cast<std::size_t>(i)];
            if (e.old) continue;
            e.cls.tone = paving_tone(pal.style.get(), e.tags, e.cls, tone);
            e.cls.walk = e.cls.side_dm() > 0 ? walk : 0;
        }
        if (a.metres > 0) made_road[tone].l.push_back({a.l, a.metres}), made_road[tone].metres += a.metres;
        if (w.metres > 0) made_side[walk].l.push_back({w.l, w.metres}), made_side[walk].metres += w.metres;
    }
    // Every cross-section has a texture per asphalt: a kind that only a few metres of it have is not worth one more.
    std::map<std::pair<std::string, int>, double> used;
    const auto section = [](RoadClass c) { return c.tone = 0, c.road_stem(); };
    for (const auto& e : net.edges)
        if (!e.inner && !e.pieces.empty()) used[{section(e.cls), e.cls.tone}] += e.old ? 1e9 : e.length;
    for (auto& e : net.edges)
        if (!e.old && !e.cls.surf && e.cls.tone && used[{section(e.cls), e.cls.tone}] < 60) e.cls.tone = 0;

    if (fresh) { // their colours: as much lighter or darker than the map's plain asphalt as they are on the photo
        const auto shade = [](Rgb plain, Rgb usual, float k, float tint) {
            const float l = light_of(plain) * k, u = (std::max)(light_of(usual), 1.f), p = (std::max)(light_of(plain), 1.f);
            const auto mix = [&](float a, float b) { return (std::clamp)(l * (a / p * (1 - tint) + b / u * tint), 34.f, 226.f); };
            return Rgb{mix(plain.r, usual.r), mix(plain.g, usual.g), mix(plain.b, usual.b)};
        };
        const Palette usual;
        const float kr[kTones] = {1, 0.74f, 1.27f, 1.02f, 1.55f, 1.12f}, ks[kWalks] = {1, 1.06f, 0.88f, 1.06f, 0.78f, 1.04f};
        for (int i = 0; i < kTones; ++i) {
            const auto& m = made_road[i];
            const float seen = m.metres > 0 ? weighted_middle(m.l) / pal.ref : kr[i];
            pal.road[i] = i ? shade(pal.asphalt, usual.road[i], (std::clamp)(0.5f * seen + 0.5f * kr[i], kr[i] * 0.85f, kr[i] * 1.15f), 0.75f) : pal.asphalt;
        }
        for (int i = 0; i < kWalks; ++i) {
            const auto& m = made_side[i];
            const float seen = m.metres > 0 ? weighted_middle(m.l) / pal.ref_walk : ks[i];
            pal.side[i] = i ? shade(pal.sidewalk, usual.side[i], (std::clamp)(0.5f * seen + 0.5f * ks[i], ks[i] * 0.88f, ks[i] * 1.12f), 0.8f) : pal.sidewalk;
        }
    }
    double tr[kTones] = {}, tw[kWalks] = {};
    for (const auto& e : net.edges)
        if (!e.inner && !e.old && !e.pieces.empty()) tr[e.cls.surf ? 0 : e.cls.tone] += e.length, tw[e.cls.walk] += e.length;
    std::string s = "routegen: asphalts (m):", q = "; sidewalks (m):";
    for (const double v : tr) s += " " + std::to_string(static_cast<int>(v));
    for (const double v : tw) q += " " + std::to_string(static_cast<int>(v));
    log::info(s + q);
}
