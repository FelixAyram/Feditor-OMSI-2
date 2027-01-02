// Part of route_map_gen.cpp: the ground under the crossings. press_ground() knows a crossing as its streets going on to its
// middle; its corners and the breadth between two mouths are no part of that, and on a slope the ground came through them.
// Here each one is made as it will be, only for its shape.

void Gen::press_crossings() {
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<std::vector<press::Point>> all(net.clusters.size());
    plate_tri.assign(net.clusters.size(), {});
    parallel(static_cast<int>(all.size()), workers(), job, [&](int ci) {
        const auto& c = net.clusters[static_cast<std::size_t>(ci)];
        if (c.joint || c.old || c.lift < -1.2 || is_hung(c)) return; // (sunk: cut out already; up in the air: no ground there)
        TileKey k;
        if (!tile_near(c.c, &k)) return;
        MouthCase m;
        mouth_case(ci, m);
        if (!m.ok) return;
        const auto r = editor::build_junction(arms_of(ci), opt.omsi_root, m.p);
        if (!r.error.empty()) return;
        std::vector<press::Point> v;
        const auto at = [&](std::uint32_t i) {
            const auto& q = r.mesh.vertices[i].position;
            return press::Point{c.c + V2d{r.cx + q[0], r.cy + q[1]}, r.cz + q[2] - press::kClear};
        };
        for (const auto& t : r.mesh.triangles) {
            const auto a = at(t.i0), b = at(t.i1), d = at(t.i2);
            const double area = std::fabs(cross(b.p - a.p, d.p - a.p)), rise = (std::max)({a.z, b.z, d.z}) - (std::min)({a.z, b.z, d.z});
            if (area < 0.02 || rise > 0.8 * (std::max)({len(b.p - a.p), len(d.p - a.p), len(d.p - b.p)})) continue; // (kerbs)
            press::points_of(a, b, d, 1.5, v);
            const auto slope = [&](std::uint32_t i) { return std::fabs(r.mesh.vertices[i].normal[2] - 0.97239f) < 0.0003f; }; // (the sidewalk's buried outer edge)
            if (!slope(t.i0) || !slope(t.i1)) plate_tri[static_cast<std::size_t>(ci)].push_back({a.p, b.p, d.p});
        }
        std::map<std::pair<int, int>, press::Point> least; // one every 0.75 m, the lowest
        for (const auto& q : v) {
            const auto [it, fresh] = least.try_emplace({static_cast<int>(std::floor(q.p.x / 0.75)), static_cast<int>(std::floor(q.p.y / 0.75))}, q);
            if (!fresh && q.z < it->second.z) it->second = q;
        }
        for (const auto& [_, q] : least) all[static_cast<std::size_t>(ci)].push_back(q);
    });
    if (job.cancelled()) return;
    struct Where {
        TileKey k;
        int x = 0, y = 0;
        double u = 0, v = 0;
        std::vector<float>* h = nullptr;
    };
    const double st = fr.tile_span() / 60.0;
    std::vector<press::Point> v;
    std::vector<Where> w;
    int touched = 0, walls = 0, shown = 0;
    double most = 0;
    const auto corners = [](const Where& q) {
        const auto h = [&](int a, int b) { return static_cast<double>((*q.h)[static_cast<std::size_t>((q.y + b) * 61 + q.x + a)]); };
        return std::array<double, 4>{h(0, 0), h(1, 0), h(0, 1), h(1, 1)};
    };
    for (const auto& one : all) {
        int over = 0, high = 0;
        const std::size_t before = v.size();
        for (const auto& q : one) {
            Where o;
            fr.tile_of(q.p, o.k.first, o.k.second);
            const auto it = ground.find(o.k);
            if (it == ground.end() || it->second.empty()) continue;
            const V2d at = fr.tile_origin(o.k.first, o.k.second);
            const double fx = (std::clamp)((q.p.x - at.x) / st, 0.0, 59.999), fy = (std::clamp)((q.p.y - at.y) / st, 0.0, 59.999);
            o.x = static_cast<int>(fx), o.y = static_cast<int>(fy), o.u = fx - o.x, o.v = fy - o.y, o.h = &it->second;
            const double d = press::surface(corners(o), o.u, o.v).z - q.z;
            if (d > press::kDeep) {
                ++high;
                continue;
            }
            if (d > 0.005) ++over, most = (std::max)(most, d);
            shown += d > press::kClear + 0.02;
            v.push_back(q), w.push_back(o);
        }
        if (high) v.resize(before), w.resize(before), ++walls; // (down to it there would be a pit beside that street)
        else touched += over > 0;
    }
    int left = 0;
    for (int n = 0; n < press::kPasses; ++n) {
        left = press::pass(
            v,
            [&](std::size_t i, std::array<double, 4>& h, double& a, double& b) {
                h = corners(w[i]), a = w[i].u, b = w[i].v;
                return true;
            },
            [&](std::size_t i, int c, double by) { lower_ground(w[i].k, w[i].x + (c & 1), w[i].y + (c >> 1), static_cast<float>(by)); });
        if (!left) break;
    }
    int still = 0;
    for (std::size_t i = 0; i < v.size(); ++i) still += press::surface(corners(w[i]), w[i].u, w[i].v).z - v[i].z > press::kClear + 0.02;
    char b[260];
    std::snprintf(b, sizeof(b), "routegen: ground over crossings: %d of %zu points at %d crossings, up to %.2f m; %d after; under another street's wall: %d crossings; %.1f s", shown, v.size(), touched,
                  most, still, walls, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    log::info(b);
}
