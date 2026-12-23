// Part of route_map_gen.cpp: maps\<map>\picture.jpg, what the map choosers show (OMSI's, openOMSI's and the editor's):
// the line on the aerial photo of its town, its number and its two ends below. 370 x 280, as the game's own maps have it.

void Gen::write_picture() const {
    try {
        draw_picture();
    } catch (const std::exception& e) { // (a map without its picture is a map all the same)
        log::warn(std::string("routegen: no picture of the map: ") + e.what());
    } catch (...) {
        log::warn("routegen: no picture of the map");
    }
}

void Gen::draw_picture() const {
    constexpr int W = 370, H = 280, kBand = 40, K = 3; // (drawn three times as large, for smooth lines)
    constexpr Rgb kInk[] = {{255, 196, 0}, {60, 190, 255}, {255, 104, 84}, {120, 225, 110}, {225, 130, 255}, {255, 255, 255}};
    struct Way {
        std::vector<V2d> p;
        std::size_t ink = 0;
    };
    std::vector<Way> ways;
    std::vector<std::string> refs;
    V2d lo{1e18, 1e18}, hi{-1e18, -1e18};
    for (const auto& r : routes) {
        if (r.nearby) continue;
        const std::string ref = r.v.ref.empty() ? r.v.name : r.v.ref;
        auto it = std::find(refs.begin(), refs.end(), ref);
        if (it == refs.end()) refs.push_back(ref), it = refs.end() - 1;
        Way w;
        w.ink = static_cast<std::size_t>(it - refs.begin()) % std::size(kInk);
        const auto flush = [&] {
            if (w.p.size() >= 2) ways.push_back(w);
            w.p.clear();
        };
        for (const auto id : r.nodes) {
            const auto n = osm.nodes.find(id);
            if (n == osm.nodes.end()) continue;
            const V2d p = fr.to_plane(n->second.lat, n->second.lon);
            if (!tile_near(p, nullptr, 60)) { // (a map of only its first tiles)
                flush();
                continue;
            }
            w.p.push_back(p);
            lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y)};
        }
        flush();
    }
    // (the map of a place has no line: its streets are what is seen)
    const bool place_map = !opt.lines.empty() && is_place(opt.lines[0]);
    if (place_map) {
        ways.clear();
        lo = {1e18, 1e18}, hi = {-1e18, -1e18};
        for (const auto& e : net.edges)
            for (const V2d p : e.pts)
                if (tile_near(p, nullptr, 0)) lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y)};
        if (hi.x <= lo.x) return;
    } else if (ways.empty()) return;
    // the whole line, or where it would only be a scribble its middle
    double mpp = (std::max)({(hi.x - lo.x) / (W * 0.86), (hi.y - lo.y) / ((H - kBand) * 0.84), 1.5});
    V2d c = (lo + hi) * 0.5;
    if (mpp > 130 && !place_map) {
        mpp = 60;
        const auto& p = ways[0].p;
        c = p[p.size() / 2];
    }
    const int w = W * K, h = H * K;
    const double px = mpp / K; // metres a dot
    const V2d corner{c.x - W * 0.5 * mpp, c.y + (H - kBand) * 0.5 * mpp}; // top left
    const auto place = [&](double x, double y) { return V2d{corner.x + (x + 0.5) * px, corner.y - (y + 0.5) * px}; };
    const auto dot_of = [&](V2d p) { return V2d{(p.x - corner.x) / px, (corner.y - p.y) / px}; };
    Image im;
    im.w = w, im.h = h;
    im.bgr.assign(static_cast<std::size_t>(w) * h * 3, 0);
    const auto set = [&](int x, int y, Rgb k, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        auto* q = &im.bgr[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 3];
        const float v[3] = {k.b, k.g, k.r};
        for (int i = 0; i < 3; ++i) q[i] = static_cast<std::uint8_t>((std::clamp)(q[i] + (v[i] - q[i]) * a, 0.f, 255.f));
    };
    const auto line = [&](const std::vector<V2d>& p, double r, Rgb k) {
        V2d was = dot_of(p[0]);
        for (std::size_t i = 1; i < p.size(); ++i) {
            const V2d to = dot_of(p[i]);
            if (len(to - was) < 1.0 && i + 1 < p.size()) continue;
            const int x0 = (std::max)(0, static_cast<int>((std::min)(was.x, to.x) - r - 1)), x1 = (std::min)(w - 1, static_cast<int>((std::max)(was.x, to.x) + r + 1));
            const int y0 = (std::max)(0, static_cast<int>((std::min)(was.y, to.y) - r - 1)), y1 = (std::min)(h - 1, static_cast<int>((std::max)(was.y, to.y) + r + 1));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    if (seg_dist({static_cast<double>(x), static_cast<double>(y)}, was, to) <= r) set(x, y, k, 1.f);
            was = to;
        }
    };

    // the photo of the whole picture in one go; else the streets, with the tiles' own photos over them
    bool photo = false;
    if (opt.aerials) {
        map::TileWgs84Bounds b;
        fr.to_latlon({corner.x, corner.y - W * mpp}, b.south, b.west);
        fr.to_latlon({corner.x + W * mpp, corner.y}, b.north, b.east);
        const fs::path cache = (opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir) / "aerial";
        const fs::path f = cache / ("mapa_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(hash_of(static_cast<std::int64_t>(c.x), static_cast<std::int64_t>(c.y))) + ".jpg");
        std::error_code ec;
        fs::create_directories(cache, ec);
        if (map::download_tile_aerial_satellite(opt.satellite, b, static_cast<float>(W * mpp), w, f, photo_key).ok) {
            if (const Image a = load_image(f); a.ok()) {
                photo = true;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) set(x, y, a.at(static_cast<int>((x + 0.5) * a.w / w), static_cast<int>((y + 0.5) * a.h / w)), 1.f);
            }
        }
        fs::remove(f, ec);
    }
    if (!photo) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) set(x, y, {54, 58, 62}, 1.f);
        for (const auto& a : areas) {
            if (a.kind != 1 && a.kind != 2 && a.kind != 4) continue;
            const V2d p = dot_of({a.lo.x, a.hi.y}), q = dot_of({a.hi.x, a.lo.y});
            const Rgb k = a.kind == 1 ? Rgb{58, 110, 160} : Rgb{66, 116, 66};
            for (int y = (std::max)(0, static_cast<int>(p.y)); y <= (std::min)(h - 1, static_cast<int>(q.y)); ++y)
                for (int x = (std::max)(0, static_cast<int>(p.x)); x <= (std::min)(w - 1, static_cast<int>(q.x)); ++x)
                    if (in_area(a, place(x, y))) set(x, y, k, 1.f);
        }
        for (const auto& e : net.edges)
            if (e.pts.size() >= 2) line(e.pts, (std::max)(1.2, e.cls.road_half() / px), {176, 176, 172});
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (const V2d p = place(x, y); has_aerial(p)) set(x, y, color(p, 0), 1.f);
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) set(x, y, {0, 0, 0}, 0.16f); // (a little darker: the line stands out)
    for (const auto& q : ways) line(q.p, 3.1 * K, {22, 24, 30});
    for (auto it = ways.rbegin(); it != ways.rend(); ++it) line(it->p, 1.9 * K, kInk[it->ink]);
    if (place_map)
        for (const auto& e : net.edges)
            if (e.pts.size() >= 2 && tile_near(e.pts[e.pts.size() / 2], nullptr, 0)) line(e.pts, 0.9 * K, kInk[0]);
    if (!ways.empty()) for (const V2d p : {ways[0].p.front(), ways[0].p.back()}) line({p, p}, 4.6 * K, {22, 24, 30}), line({p, p}, 3.2 * K, {255, 255, 255});

    Image out;
    out.w = W, out.h = H;
    out.bgr.resize(static_cast<std::size_t>(W) * H * 3);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int i = 0; i < 3; ++i) {
                int s = 0;
                for (int a = 0; a < K; ++a)
                    for (int b = 0; b < K; ++b) s += im.bgr[(static_cast<std::size_t>(y * K + a) * w + static_cast<std::size_t>(x * K + b)) * 3 + static_cast<std::size_t>(i)];
                float v = static_cast<float>(s) / (K * K);
                if (y >= H - kBand) v = v * 0.12f + (i == 0 ? 34.f : 28.f) * 0.88f;
                out.bgr[(static_cast<std::size_t>(y) * W + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v);
            }

    // the band: the numbers in a plate of the line's colour, then from where to where
    std::string number;
    for (std::size_t i = 0; i < refs.size() && i < 4; ++i) number += (i ? " · " : "") + refs[i];
    if (refs.size() > 4) number += " +" + std::to_string(refs.size() - 4);
    const int mid = H - kBand / 2;
    const Rgb dark{24, 24, 28}, white{240, 240, 240}, grey{190, 194, 200};
    const auto keep = [&] {
        const auto file = map_dir / "picture.jpg";
        auto tmp = file;
        tmp += L".f4new";
        std::error_code ec;
        if (save_jpeg(tmp, out) && MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            log::info("routegen: picture of the map: " + std::string(photo ? "photo, " : "drawn, ") + std::to_string(static_cast<int>(mpp)) + " m a dot");
            return;
        }
        fs::remove(tmp, ec);
        log::warn("routegen: the picture of the map was not written");
    };
    if (place_map) {
        draw_text(out, opt.friendly.empty() ? opt.folder : opt.friendly, 12, mid, W - 8, 18, true, &white);
        return keep();
    }
    const int nw = draw_text(out, number, 0, mid, W / 2 - 20, 20, true, nullptr);
    for (int y = mid - 14; y < mid + 14; ++y)
        for (int x = 8; x < 8 + nw + 16; ++x) {
            auto* q = &out.bgr[(static_cast<std::size_t>(y) * W + static_cast<std::size_t>(x)) * 3];
            q[0] = static_cast<std::uint8_t>(kInk[0].b), q[1] = static_cast<std::uint8_t>(kInk[0].g), q[2] = static_cast<std::uint8_t>(kInk[0].r);
        }
    draw_text(out, number, 16, mid, 16 + nw + 2, 20, true, &dark);
    std::string from = routes[0].v.from, to = routes[0].v.to;
    if (const auto& st = routes[0].stops; st.size() >= 2) {
        from = stops[static_cast<std::size_t>(st.front().second)].name;
        to = stops[static_cast<std::size_t>(st.back().second)].name;
    }
    const int tx = 8 + nw + 26;
    if (from.empty() || to.empty()) {
        draw_text(out, routes[0].v.name.empty() ? opt.friendly : routes[0].v.name, tx, mid, W - 8, 13, false, &white);
    } else {
        draw_text(out, from, tx, mid - 9, W - 8, 13, false, &white);
        draw_text(out, "→ " + to, tx, mid + 8, W - 8, 13, false, &grey);
    }
    keep();
}
