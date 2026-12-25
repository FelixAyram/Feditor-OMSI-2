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
    layer_paving = layer_earth = -1;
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
        const auto is = [&](const wchar_t* name) {
            const std::wstring_view k(name);
            return first.size() > k.size() && first.compare(first.size() - k.size(), k.size(), k) == 0;
        };
        if (is(L"\\f4_piso.bmp")) layer_paving = n;
        if (is(L"\\f4_tierra.bmp")) layer_earth = n;
        ++n;
        for (int i = 0; i < 5 && p != std::wstring::npos; ++i) p = t.find(L'\n', p + 1);
        end = p == std::wstring::npos ? t.size() : p + 1;
    }
    if (n < 1) return; // (no grass either: not a list to add to)
    std::wstring add;
    const std::wstring dir = L"Splines\\" + lib_dir.filename().wstring() + L"\\texture\\";
    // the main texture 84 times a tile (6 m of it), the noise over it 20 times; masks of 512 x 512
    const auto entry = [&](const wchar_t* name, int& layer) {
        if (layer >= 1) return;
        add += L"\r\n[groundtex]\r\n" + dir + name + L"\r\nTexture\\noise_low.bmp\r\n9\r\n84\r\n20\r\n";
        layer = n++;
    };
    entry(L"f4_tierra.bmp", layer_earth);
    entry(L"f4_piso.bmp", layer_paving);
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
    if (layer_paving < 1 && layer_earth < 1) return;
    constexpr int N = 512; // about a metre a point
    enum : std::uint8_t { kUnknown, kGrass, kPaving, kEarthy, kKinds };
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
            const int open = area_at(p, 0b11110u);
            const int kind = open >= 0 ? areas[static_cast<std::size_t>(open)].kind : -1;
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
            if (kind == 4 || plant) q = kGrass;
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
    const auto write = [&](int layer, std::uint8_t what) {
        if (layer < 1) return;
        const fs::path f = ground_mask(t.path, layer);
        std::error_code ec;
        std::vector<char> a(k.size(), 0);
        std::size_t n = 0;
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) { // (a soft edge of a point)
                int s = 0;
                for (int y = -1; y <= 1; ++y)
                    for (int x = -1; x <= 1; ++x)
                        s += k[static_cast<std::size_t>((std::clamp)(j + y, 0, N - 1)) * N + static_cast<std::size_t>((std::clamp)(i + x, 0, N - 1))] == what;
                a[static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i)] = static_cast<char>(static_cast<std::uint8_t>(s * 255 / 9));
                n += s > 4;
            }
        if (n < 40) { // nothing of it here
            fs::remove(f, ec);
            return;
        }
        if (!write_mask(f, a, N)) job.note(std::string(tr_lit("No se pudo escribir ")) + path_utf8(f.filename()));
    };
    write(layer_paving, kPaving);
    write(layer_earth, kEarthy);
}
