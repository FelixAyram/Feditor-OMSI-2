// Part of route_map_gen.cpp: which walls of the generated houses nobody can see from a street. One ray per pair of
// places is enough: from 6 m over the street to the top of the wall. Whatever stands in its way stands in the way of
// every lower eye and every lower point of that wall too. When unsure the wall stays.

void Gen::hide_walls() {
    if (!opt.slim_houses || rs.empty()) return;
    const auto t0 = std::chrono::steady_clock::now();
    constexpr double kEye = 6.0, kFar = 400.0, kNear = 130.0, kCell = 24.0;
    std::vector<Lot*> all;
    for (auto& [k, v] : lots)
        for (auto& l : v) all.push_back(&l);
    const int n = static_cast<int>(all.size());
    struct Box {
        std::vector<V2d> p;     // its outline, counter-clockwise
        double base = 0, top = 0; // its ground floor, its eaves
        bool solid = false;     // hides what is behind it
        bool ours = false;
    };
    std::vector<Box> box(all.size());
    parallel(n, workers(), job, [&](int i) {
        Lot& l = *all[static_cast<std::size_t>(i)];
        std::vector<V2d> p; // (as add_house will have it: no doubled corners, counter-clockwise)
        for (const auto& q : l.h.poly)
            if (p.empty() || len(q - p.back()) > 0.3) p.push_back(q);
        while (p.size() > 1 && len(p.front() - p.back()) < 0.3) p.pop_back();
        if (p.size() < 3) return;
        double area = 0;
        for (std::size_t k = 0; k < p.size(); ++k) area += cross(p[k], p[(k + 1) % p.size()]);
        if (std::fabs(area) < 24) return;
        if (area < 0) std::reverse(p.begin(), p.end());
        if (area < 0 || p.size() != l.h.poly.size()) l.h.plain_mask = 0;
        l.h.poly = p;
        Box& b = box[static_cast<std::size_t>(i)];
        b.base = door_level(p);
        b.ours = l.stock < 0;
        b.solid = true;
        b.top = b.base + l.h.height + (l.h.kind != Built::drawn && !l.h.gable ? kParapet : 0.0);
        if (!b.ours) { // (a model of the game fills its box only roughly)
            b.top = b.base + stock[static_cast<std::size_t>(l.stock)].height * 0.6;
            for (auto& q : p) q = l.c + (q - l.c) * 0.85;
        }
        b.p = std::move(p);
    });
    if (job.cancelled()) return;
    std::map<std::pair<int, int>, std::vector<int>> at;
    for (int i = 0; i < n; ++i) {
        const Box& b = box[static_cast<std::size_t>(i)];
        if (!b.solid) continue;
        V2d lo = b.p[0], hi = b.p[0];
        for (const auto& q : b.p) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        const auto a = cell(lo, kCell), z = cell(hi, kCell);
        for (int x = a.first; x <= z.first; ++x)
            for (int y = a.second; y <= z.second; ++y) at[{x, y}].push_back(i);
    }
    // the eyes: the middle of the street and both its edges, every few metres
    struct Eye {
        V2d p;
        double z;
        bool middle;
    };
    std::vector<Eye> eyes;
    std::map<std::pair<int, int>, std::vector<int>> eyes_at; // by 40 m
    {
        std::set<std::pair<int, int>> had;
        const auto put_eye = [&](V2d p, double z, bool middle) {
            eyes_at[cell(p)].push_back(static_cast<int>(eyes.size()));
            eyes.push_back({p, z + kEye, middle});
        };
        for (const auto& r : rs) {
            if (!had.insert(cell(r.p, 6)).second) continue;
            put_eye(r.p, r.z, true);
            const V2d o = right_of(r.d) * (std::max)(1.0, r.half - 0.5);
            put_eye(r.p + o, r.z, false);
            put_eye(r.p - o, r.z, false);
        }
    }
    const auto inside = [](const std::vector<V2d>& p, V2d q) {
        bool in = false;
        for (std::size_t k = 0, j = p.size() - 1; k < p.size(); j = k++)
            if ((p[k].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[k].x) * (q.y - p[k].y) / (p[j].y - p[k].y) + p[k].x) in = !in;
        return in;
    };
    // does this house stand between the point and the eye?
    const auto blocks = [&](const Box& b, V2d from, double zf, V2d to, double zt) {
        if (zf > b.top && zt > b.top) return false;
        const V2d d = to - from;
        const double l = len(d);
        std::array<double, 24> cut{};
        std::size_t nc = 0;
        for (std::size_t k = 0; k < b.p.size(); ++k) {
            const V2d a = b.p[k] - from, c = b.p[(k + 1) % b.p.size()] - from;
            const double sa = cross(d, a), sc = cross(d, c);
            if ((sa > 0) == (sc > 0)) continue;
            const V2d x = a + (c - a) * (sa / (sa - sc));
            if (nc == cut.size()) return false;
            cut[nc++] = dot(x, d) / (l * l);
        }
        std::sort(cut.begin(), cut.begin() + static_cast<std::ptrdiff_t>(nc));
        for (std::size_t k = 0; k + 1 < nc; k += 2) { // (an even number: the whole line's crossings, also behind the point)
            const double t0_ = (std::max)(0.0, cut[k]), t1 = (std::min)(1.0, cut[k + 1]);
            if ((t1 - t0_) * l < 0.8) continue;
            if ((std::max)(zf + (zt - zf) * t0_, zf + (zt - zf) * t1) < b.top - 0.3) return true;
        }
        return false;
    };
    const auto hidden = [&](int own, V2d from, double zf, const Eye& e) {
        const V2d d = e.p - from;
        const double l = len(d);
        if (l < 0.5) return false;
        std::pair<int, int> last{INT_MIN, INT_MIN};
        const int steps = static_cast<int>(l / 8.0) + 1;
        for (int s = 0; s <= steps; ++s) { // (a cell cut only at its corner may be missed: the wall stays then)
            const auto c = cell(from + d * (static_cast<double>(s) / steps), kCell);
            if (c == last) continue;
            last = c;
            const auto it = at.find(c);
            if (it == at.end()) continue;
            for (const int i : it->second)
                if (i != own && blocks(box[static_cast<std::size_t>(i)], from, zf, e.p, e.z)) return true;
        }
        return false;
    };
    std::atomic<int> walls{0}, gone{0}, part{0}, tris{0}, tris_gone{0};
    parallel(n, workers(), job, [&](int i) {
        const Box& b = box[static_cast<std::size_t>(i)];
        Lot& l = *all[static_cast<std::size_t>(i)];
        if (!b.solid) return;
        const auto& p = l.h.poly;
        const auto m = p.size();
        const bool roof = opt.keep_roofs;
        double top = b.ours ? b.top : b.base; // (of a game's building only the slab is ours)
        if (b.ours && roof && l.shape.mine) top += l.shape.rise;
        else if (b.ours && l.h.gable && m == 4 && roof) top += (std::min)(len(p[1] - p[0]), len(p[2] - p[1])) * 0.5 * 0.55;
        std::vector<int> near_eyes, far_eyes; // (nearest streets first: most walls that are seen are seen from there)
        const auto ec = cell(l.c);
        for (int r = 0; r <= 10; ++r)
            for (int x = -r; x <= r; ++x)
                for (int y = -r; y <= r; y += (x == -r || x == r || r == 0) ? 1 : 2 * r)
                    if (const auto it = eyes_at.find({ec.first + x, ec.second + y}); it != eyes_at.end())
                        for (const int e : it->second) {
                            const Eye& q = eyes[static_cast<std::size_t>(e)];
                            const double g = len(q.p - l.c);
                            if (g < kNear) near_eyes.push_back(e);
                            else if (g < kFar && q.middle) far_eyes.push_back(e);
                        }
        std::vector<float> from(m, 0.f);
        const int floors = (std::max)(1, l.h.floors);
        for (std::size_t w = 0; w < m; ++w) {
            const V2d a = p[w], c = p[(w + 1) % m];
            const double L = len(c - a);
            const V2d u = norm(c - a), out = right_of(u);
            const int k = (std::clamp)(static_cast<int>(std::ceil(L / 1.5)), 2, 40);
            const double in = (std::min)(0.15, L * 0.1);
            const int faces = b.ours ? floors * 2 + 2 : 4;
            walls += 1, tris += faces;
            // against its neighbour's wall: what is below that one's eaves
            double cover = 1e9;
            for (int s = 0; s <= k && b.ours && cover > 0; ++s) {
                const V2d q = a + u * (in + (L - 2 * in) * s / k) + out * 0.35;
                double high = 0;
                if (const auto it = at.find(cell(q, kCell)); it != at.end())
                    for (const int o : it->second)
                        if (const Box& nb = box[static_cast<std::size_t>(o)]; o != i && nb.ours && nb.top > b.base + high && inside(nb.p, q)) high = nb.top - b.base;
                cover = (std::min)(cover, high);
            }
            if (!b.ours) cover = 0;
            bool seen = false;
            if (b.base + cover < top - 0.05) {
                const auto look = [&](const std::vector<int>& v) {
                    for (const int e : v) {
                        const Eye& eye = eyes[static_cast<std::size_t>(e)];
                        if (dot(eye.p - a, out) <= 0) continue;
                        for (int s = 0; s <= k; ++s)
                            if (!hidden(i, a + u * (in + (L - 2 * in) * s / k) + out * 0.05, top, eye)) return true;
                    }
                    return false;
                };
                seen = look(near_eyes) || look(far_eyes);
            }
            if (!seen) {
                from[w] = 1e9f;
                gone += 1, tris_gone += faces;
            } else if (cover > 0) {
                from[w] = static_cast<float>(cover);
                const int under = static_cast<int>((cover + 0.02) / (l.h.height / floors));
                part += under > 0, tris_gone += (std::min)(under, floors) * 2 + 2;
            }
        }
        l.h.hidden = std::move(from);
    });
    log::info("routegen: houses: " + std::to_string(gone.load()) + " of " + std::to_string(walls.load()) + " walls nobody sees left out, " + std::to_string(part.load()) +
              " only above their neighbour; " + std::to_string(tris_gone.load()) + " of " + std::to_string(tris.load()) + " wall triangles less" + (opt.keep_roofs ? "" : ", no roofs") + "; " +
              std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()) + " ms");
}
