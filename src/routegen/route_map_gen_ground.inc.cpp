// Part of route_map_gen.cpp: the ground between the streets, painted as the aerial shows it. OMSI keeps a mask per
// tile and [groundtex] entry (texture/map/<tile>.<n>.dds, its first row the north); the first entry, grass, has none.

fs::path Gen::ground_mask(const fs::path& tile, int layer) {
    fs::path f = tile.filename();
    f += "." + std::to_string(layer) + ".dds";
    return tile.parent_path() / "texture" / "map" / f;
}

bool Gen::write_mask(const fs::path& f, const std::vector<char>& a, int n) {
    std::error_code ec;
    fs::create_directories(f.parent_path(), ec);
    std::uint32_t h[31]{};
    h[0] = 124;
    h[1] = 0x1007; // caps, height, width, pixel format
    h[2] = h[3] = h[4] = static_cast<std::uint32_t>(n);
    h[18] = 32;
    h[19] = 0x2; // alpha only
    h[21] = 8;
    h[25] = 0xFF;
    h[26] = 0x1000;
    std::ofstream out(f, std::ios::binary | std::ios::trunc);
    out.write("DDS ", 4);
    out.write(reinterpret_cast<const char*>(h), sizeof(h));
    out.write(a.data(), static_cast<std::streamsize>(a.size()));
    return static_cast<bool>(out);
}

void Gen::ground_layers(std::string& raw) {
    layers.fill(-1);
    layer_px.fill(512);
    // the names of the layers (kLayers), and the order they are laid in: each over the ones before
    static const wchar_t* const kNames[kLayers] = {L"f4_tierra.bmp", L"f4_piso.bmp", L"f4_pasto_seco.bmp", L"f4_estacionamiento.bmp", L"f4_cantero.bmp", L"f4_sendero.bmp"};
    const bool u16 = raw.size() > 1 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE;
    std::wstring t;
    if (u16) {
        for (std::size_t i = 2; i + 1 < raw.size(); i += 2)
            t += static_cast<wchar_t>(static_cast<unsigned char>(raw[i]) | (static_cast<unsigned char>(raw[i + 1]) << 8));
    } else {
        for (const char c : raw) t += static_cast<wchar_t>(static_cast<unsigned char>(c));
    }
    int n = 0;
    std::size_t end = std::wstring::npos; // past the last entry's five lines
    const std::wstring tag_line = L"[groundtex]";
    for (std::size_t at = t.find(tag_line); at != std::wstring::npos; at = t.find(tag_line, at + 1)) {
        if (at > 0 && t[at - 1] != L'\n') continue;
        std::size_t p = t.find(L'\n', at);
        if (p == std::wstring::npos) return;
        const std::wstring first = t.substr(p + 1, t.find_first_of(L"\r\n", p + 1) - p - 1);
        int mine = -1;
        for (int i = 0; i < static_cast<int>(kLayers); ++i) {
            const std::wstring k = std::wstring(L"\\") + kNames[i];
            if (first.size() > k.size() && first.compare(first.size() - k.size(), k.size(), k) == 0) mine = i, layers[static_cast<std::size_t>(i)] = n;
        }
        ++n;
        for (int i = 0; i < 5 && p != std::wstring::npos; ++i) {
            p = t.find(L'\n', p + 1);
            if (i == 1 && mine >= 0 && p != std::wstring::npos) // (its third line: the masks are 2 to that many points a side)
                if (const int e = static_cast<int>(std::wcstol(t.c_str() + p + 1, nullptr, 10)); e >= 6 && e <= 11) layer_px[static_cast<std::size_t>(mine)] = 1 << e;
        }
        end = p == std::wstring::npos ? t.size() : p + 1;
    }
    if (n < 1) return; // (no grass either: not a list to add to)
    std::wstring add;
    const std::wstring dir = L"Splines\\" + lib_dir.filename().wstring() + L"\\texture\\";
    // the main texture 84 times a tile (6 m of it), the noise over it 20 times; masks of 512 x 512, the narrow things' 1024
    for (const std::size_t i : {kLayEarth, kLayPiso, kLayDry, kLayBed, kLayPark, kLayPath}) {
        if (layers[i] >= 1) continue;
        const bool fine = i == kLayPath || i == kLayPark;
        add += L"\r\n[groundtex]\r\n" + dir + kNames[i] + L"\r\nTexture\\noise_low.bmp\r\n" + (fine ? L"10" : L"9") + L"\r\n84\r\n20\r\n";
        layers[i] = n++, layer_px[i] = fine ? 1024 : 512;
    }
    if (add.empty()) return;
    if (end > 0 && t[end - 1] != L'\n') add = L"\r\n" + add;
    t.insert(end, add);
    raw.clear();
    if (u16) {
        raw = "\xFF\xFE";
        for (const wchar_t c : t) raw += static_cast<char>(c & 0xFF), raw += static_cast<char>((c >> 8) & 0xFF);
    } else {
        for (const wchar_t c : t) raw += static_cast<char>(c);
    }
}

// A new map's grass: a photo of it instead of the template's plain green, some 6 m of it at a time.
void Gen::real_grass(std::string& raw) const {
    const char* found = nullptr;
    std::error_code ec;
    for (const char* f : {"grass_main.bmp", "Grass0005_2_S.jpg", "grass10.bmp"})
        if (!found && fs::exists(opt.omsi_root / "Texture" / f, ec)) found = f;
    if (!found) return;
    const std::size_t w = raw.size() > 1 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE ? 2 : 1;
    const auto wide = [&](const std::string& s) {
        std::string o;
        for (const char c : s) {
            o += c;
            if (w == 2) o += '\0';
        }
        return o;
    };
    const std::string nl = wide("\n");
    auto at = raw.find(wide("[groundtex]"));
    if (at == std::string::npos || (at = raw.find(nl, at)) == std::string::npos) return;
    at += nl.size();
    auto end = at;
    for (int i = 0; i < 5; ++i) {
        end = raw.find(nl, end);
        if (end == std::string::npos) return;
        end += nl.size();
    }
    raw.replace(at, end - at, wide(std::string("Texture\\") + found + "\r\nTexture\\noise_low.bmp\r\n0\r\n84\r\n14\r\n"));
}

// The metres of street in each 50 m cell, all that OSM has.
void Gen::note_streets() {
    for (const auto& [id, w] : osm.ways) {
        const std::string& h = tag(w.tags, "highway");
        if (h != "residential" && h != "living_street" && h != "unclassified" && h != "tertiary" && h != "secondary" && h != "primary") continue;
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            const auto a = osm.nodes.find(w.nodes[i]), b = osm.nodes.find(w.nodes[i + 1]);
            if (a == osm.nodes.end() || b == osm.nodes.end()) continue;
            const V2d p = fr.to_plane(a->second.lat, a->second.lon), q = fr.to_plane(b->second.lat, b->second.lon);
            const double l = len(q - p);
            const int n = (std::max)(1, static_cast<int>(l / 20));
            for (int k = 0; k < n; ++k) street_m[cell(p + (q - p) * ((k + 0.5) / n), 50)] += static_cast<float>(l / n);
        }
    }
}

void Gen::paint_ground(map::MapTileData& t) {
    if (std::all_of(layers.begin(), layers.end(), [](int l) { return l < 1; })) return;
    constexpr int N = 512; // about a metre a point
    enum : std::uint8_t { kUnknown, kGrass, kPaving, kEarthy, kDry, kBed, kCars, kKinds };
    const V2d o = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), step = span / N;
    const bool photo = has_aerial(o + V2d{span * 0.5, span * 0.5});
    // where there are houses, in cells of 1/32 of a tile: grey or brown there is paving, or a roof
    constexpr int B = 32;
    std::vector<char> built(B * B, 0);
    for (const auto& a : areas) {
        if (a.kind != 0 || a.hi.x < o.x - 25 || a.hi.y < o.y - 25 || a.lo.x > o.x + span + 25 || a.lo.y > o.y + span + 25) continue;
        const auto at = [&](double v) { return (std::clamp)(static_cast<int>(std::floor(v / span * B)), 0, B - 1); };
        for (int y = at(a.lo.y - 25 - o.y); y <= at(a.hi.y + 25 - o.y); ++y)
            for (int x = at(a.lo.x - 25 - o.x); x <= at(a.hi.x + 25 - o.x); ++x) built[static_cast<std::size_t>(y * B + x)] = 1;
    }
    // (OSM knows few of the houses in many a town: a close net of streets says it as well)
    std::call_once(streets_once, [&] { note_streets(); });
    for (int y = 0; y < B; ++y)
        for (int x = 0; x < B; ++x) {
            auto& b = built[static_cast<std::size_t>(y * B + x)];
            if (b) continue;
            const auto c = cell(o + V2d{(x + 0.5) * span / B, (y + 0.5) * span / B}, 50);
            float m = 0;
            for (int j = -3; j <= 3; ++j)
                for (int i = -3; i <= 3; ++i)
                    if (const auto it = street_m.find({c.first + i, c.second + j}); it != street_m.end()) m += it->second;
            b = m > 1000.f; // (in 350 x 350 m; blocks of 100 m have some 2400, a road through the fields 350)
        }
    std::vector<std::uint8_t> k(static_cast<std::size_t>(N) * N, kUnknown);
    for (int j = 0; j < N; ++j) {
        if (job.cancelled()) return;
        for (int i = 0; i < N; ++i) {
            const V2d p = o + V2d{(i + 0.5) * step, (N - j - 0.5) * step}; // (the first row is the north)
            auto& q = k[static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i)];
            if (area_at(p, 1u) >= 0) {
                q = kPaving;
                continue;
            }
            if (!photo) continue;
            const int open = area_at(p, 0b111110u);
            const int kind = open >= 0 ? areas[static_cast<std::size_t>(open)].kind : -1;
            const Use use = open >= 0 ? areas[static_cast<std::size_t>(open)].use : Use::none;
            if (kind == 1) { // (the bed)
                q = kEarthy;
                continue;
            }
            const Rgb c = color(p, 2);
            const float l = (c.r + c.g + c.b) / 3.f;
            const bool brown = c.r > c.b * 1.18f && c.r >= c.g;
            const bool town = kind < 0 && built[static_cast<std::size_t>(((N - 1 - j) * B / N) * B + i * B / N)];
            // (asphalt and shadows have a green cast in many a photo: out of the parks, only what is plainly a plant)
            const bool plant = kind < 0 ? c.g > c.r * 1.04f && c.g > c.b * 1.25f && c.g - c.b > 14.f : green(c);
            // yellow, neither grey nor the red of bare earth: grass without rain (the fields' too)
            const bool dry = l > 78.f && l < 190.f && c.r <= c.g * 1.07f && c.r > c.g * 0.95f && c.g > c.b * 1.2f;
            const bool lawn = kind == 2 || kind == 3 || kind == 6;
            if (kind == 5) q = plant ? kGrass : kCars;
            else if (kind == 4) q = l < 70.f ? kBed : kGrass; // (what lies under the trees)
            else if (use == Use::park && plant && l < 58.f) q = kBed;
            else if (dry && (lawn || !town)) q = kDry;
            else if (plant) q = kGrass;
            else if (town) q = kPaving;
            else if (l < 55.f) q = kUnknown; // (a shadow: as what lies round it)
            else if (kind == 3) q = kEarthy;
            else if (kind == 2) q = brown ? kEarthy : l > 95.f ? kPaving : kUnknown; // (a square's paths)
            else q = brown ? kEarthy : kPaving;
        }
    }
    // each point as most of the 5 x 5 round it, twice: no lone specks, and shadows filled from their edges
    std::vector<std::uint8_t> m(k.size());
    for (int pass = 0; pass < 2; ++pass) {
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                int n[kKinds] = {};
                for (int y = (std::max)(0, j - 2); y <= (std::min)(N - 1, j + 2); ++y)
                    for (int x = (std::max)(0, i - 2); x <= (std::min)(N - 1, i + 2); ++x) ++n[k[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]];
                int best = kUnknown;
                for (int c = kGrass; c < kKinds; ++c)
                    if (n[c] > (best ? n[best] : 3)) best = c;
                m[static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(best);
            }
        k.swap(m);
    }
    // How much of each kind there is round a point: 0..1, soft over some 2 m, its edge a little uneven as no spade cuts it.
    const auto share = [&](std::uint8_t what) {
        std::vector<float> a(k.size()), h(k.size());
        for (std::size_t i = 0; i < k.size(); ++i) a[i] = k[i] == what ? 1.f : 0.f;
        for (int pass = 0; pass < 2; ++pass) {
            const auto at = [&](const std::vector<float>& v, int x, int y) { return v[static_cast<std::size_t>((std::clamp)(y, 0, N - 1)) * N + static_cast<std::size_t>((std::clamp)(x, 0, N - 1))]; };
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x) h[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)] = (at(a, x - 1, y) + 2 * at(a, x, y) + at(a, x + 1, y)) * 0.25f;
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x) a[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)] = (at(h, x, y - 1) + 2 * at(h, x, y) + at(h, x, y + 1)) * 0.25f;
        }
        for (std::size_t i = 0; i < a.size(); ++i)
            if (a[i] > 0.02f && a[i] < 0.98f) a[i] = (std::clamp)(a[i] + (static_cast<float>(hash_of(static_cast<std::int64_t>(i), what) % 100) / 100.f - 0.5f) * 0.3f, 0.f, 1.f);
        return a;
    };
    std::array<std::vector<float>, kLayers> w;
    w[kLayEarth] = share(kEarthy), w[kLayPiso] = share(kPaving), w[kLayDry] = share(kDry), w[kLayBed] = share(kBed), w[kLayPark] = share(kCars);
    if (photo && layers[kLayDry] >= 1) // the grass itself: more or less yellow from place to place, as it is seen
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                const auto at = static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i);
                if (k[at] != kGrass) continue;
                const Rgb c = color(o + V2d{(i + 0.5) * step, (N - j - 0.5) * step}, 2);
                if (c.r + c.g + c.b < 210.f) continue; // (a tree's crown or its shade)
                w[kLayDry][at] = (std::max)(w[kLayDry][at], (std::clamp)((c.r / (std::max)(c.g, 1.f) - 0.84f) * 4.f, 0.f, 0.7f));
            }
    // the paths over it, where they do not run on paving: 2.4 m wide
    const int M = layer_px[kLayPath];
    std::vector<float> path(static_cast<std::size_t>(M) * static_cast<std::size_t>(M), 0.f);
    const double fine = span / M;
    for (const auto& v : walks) {
        if (v.p.x < o.x - 3 || v.p.y < o.y - 3 || v.p.x > o.x + span + 3 || v.p.y > o.y + span + 3) continue;
        const int in = area_at(v.p, 0b1010110u), field = in >= 0 ? areas[static_cast<std::size_t>(in)].kind : -1;
        if (field == 1 || (in >= 0 && areas[static_cast<std::size_t>(in)].use == Use::pitch)) continue;
        const int x0 = static_cast<int>((v.p.x - o.x - 2.6) / fine), x1 = static_cast<int>((v.p.x - o.x + 2.6) / fine);
        const int y0 = static_cast<int>((o.y + span - v.p.y - 2.6) / fine), y1 = static_cast<int>((o.y + span - v.p.y + 2.6) / fine);
        for (int y = (std::max)(0, y0); y <= (std::min)(M - 1, y1); ++y)
            for (int x = (std::max)(0, x0); x <= (std::min)(M - 1, x1); ++x) {
                const V2d d = o + V2d{(x + 0.5) * fine, (M - y - 0.5) * fine} - v.p;
                const double along = dot(d, v.d), off = std::fabs(cross(v.d, d));
                if (std::fabs(along) > 1.4 && len(d) > 1.5) continue;
                auto& q = path[static_cast<std::size_t>(y) * static_cast<std::size_t>(M) + static_cast<std::size_t>(x)];
                q = (std::max)(q, static_cast<float>((std::clamp)((1.45 - off) / 0.5, 0.0, 1.0)));
            }
    }
    for (int y = 0; y < M; ++y)
        for (int x = 0; x < M; ++x) {
            auto& q = path[static_cast<std::size_t>(y) * static_cast<std::size_t>(M) + static_cast<std::size_t>(x)];
            if (q > 0) q *= 1.f - w[kLayPiso][static_cast<std::size_t>(y * N / M) * N + static_cast<std::size_t>(x * N / M)];
        }
    // Each layer lies over the ones before it in the list: what it covers there counts for less.
    std::vector<std::size_t> order;
    for (std::size_t l = 0; l < kLayers; ++l)
        if (l != kLayPath && layers[l] >= 1) order.push_back(l);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return layers[a] < layers[b]; });
    std::vector<float> under(k.size(), 1.f);
    for (const auto l : order)
        for (std::size_t i = 0; i < k.size(); ++i) under[i] -= w[l][i];
    for (auto& v : under) v = (std::max)(v, 0.f); // (what is left is grass)
    const auto write = [&](std::size_t l, const std::vector<float>& a, int n) {
        const fs::path f = ground_mask(t.path, layers[l]);
        const int px = layer_px[l];
        std::vector<char> out(static_cast<std::size_t>(px) * static_cast<std::size_t>(px), 0);
        std::size_t some = 0;
        for (int y = 0; y < px; ++y)
            for (int x = 0; x < px; ++x) { // (between the points of the coarser one)
                float v = 0;
                if (px == n) v = a[static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)];
                else {
                    const float fx = (std::clamp)((static_cast<float>(x) + 0.5f) * static_cast<float>(n) / static_cast<float>(px) - 0.5f, 0.f, static_cast<float>(n - 1) - 0.001f);
                    const float fy = (std::clamp)((static_cast<float>(y) + 0.5f) * static_cast<float>(n) / static_cast<float>(px) - 0.5f, 0.f, static_cast<float>(n - 1) - 0.001f);
                    const auto at = static_cast<std::size_t>(fy) * static_cast<std::size_t>(n) + static_cast<std::size_t>(fx);
                    const float u = fx - std::floor(fx), q = fy - std::floor(fy);
                    v = (a[at] * (1 - u) + a[at + 1] * u) * (1 - q) + (a[at + static_cast<std::size_t>(n)] * (1 - u) + a[at + static_cast<std::size_t>(n) + 1] * u) * q;
                }
                out[static_cast<std::size_t>(y) * static_cast<std::size_t>(px) + static_cast<std::size_t>(x)] = static_cast<char>(static_cast<std::uint8_t>((std::clamp)(v, 0.f, 1.f) * 255.f + 0.5f));
                some += v > 0.45f;
            }
        std::error_code ec;
        if (some < 40) { // nothing of it here
            fs::remove(f, ec);
            return;
        }
        if (!write_mask(f, out, px)) job.note(std::string(tr_lit("No se pudo escribir ")) + path_utf8(f.filename()));
    };
    for (const auto l : order) {
        auto a = w[l];
        for (std::size_t i = 0; i < k.size(); ++i) under[i] += w[l][i], a[i] = a[i] > 0.004f && under[i] > 0 ? (std::min)(1.f, a[i] / under[i]) : 0.f;
        write(l, a, N);
    }
    if (layers[kLayPath] >= 1) write(kLayPath, path, M);
}
