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

namespace {
// Photos of grass the game may have, the sharpest first: laid from where they are, nothing is copied.
constexpr const char* kLawns[] = {"Grass0005_2_S.jpg", "gras.jpg", "Grass0020_3_S.jpg", "grass10.bmp", "grass_main.bmp"};
constexpr const char* kStraws[] = {"Grass0125_5_S.jpg", "grass16.bmp"};
const char* first_there(const fs::path& dir, std::initializer_list<const char*> names) {
    std::error_code ec;
    for (const char* f : names)
        if (fs::exists(dir / f, ec)) return f;
    return nullptr;
}

bool write_bmp(const fs::path& f, const Image& im) { // 24 bits, its last row first
    const std::uint32_t line = (static_cast<std::uint32_t>(im.w) * 3 + 3) / 4 * 4, size = line * static_cast<std::uint32_t>(im.h);
    std::uint8_t h[54] = {'B', 'M'};
    const auto put32 = [&](int at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) h[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    put32(2, 54 + size), put32(10, 54), put32(14, 40), put32(18, static_cast<std::uint32_t>(im.w)), put32(22, static_cast<std::uint32_t>(im.h));
    h[26] = 1, h[28] = 24;
    put32(34, size);
    std::ofstream out(f, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(h), sizeof(h));
    std::vector<char> row(line, 0);
    for (int y = im.h - 1; y >= 0; --y) {
        std::memcpy(row.data(), &im.bgr[static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) * 3], static_cast<std::size_t>(im.w) * 3);
        out.write(row.data(), static_cast<std::streamsize>(line));
    }
    return static_cast<bool>(out);
}

// Light and dark places from 3 to 50 m wide, laid over the grass: without them a lawn is one green from end to end.
bool write_mottle(const fs::path& f) {
    constexpr int N = 256; // some 100 m of it; it repeats both ways
    Image im;
    im.w = im.h = N;
    im.bgr.resize(static_cast<std::size_t>(N) * N * 3);
    const auto soft = [](int x, int y, int n, unsigned seed) { // n lattice cells a side
        const double fx = static_cast<double>(x) * n / N, fy = static_cast<double>(y) * n / N;
        const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
        const auto at = [&](int a, int b) { return static_cast<double>(hash_of((a % n) * 1009 + (b % n), seed) % 1000) / 999.0; };
        const auto ease = [](double t) { return t * t * (3 - 2 * t); };
        const double u = ease(fx - ix), v = ease(fy - iy);
        return (at(ix, iy) * (1 - u) + at(ix + 1, iy) * u) * (1 - v) + (at(ix, iy + 1) * (1 - u) + at(ix + 1, iy + 1) * u) * v - 0.5;
    };
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            const double d = soft(x, y, 4, 1) * 26 + soft(x, y, 11, 2) * 24 + soft(x, y, 32, 3) * 16;
            const double warm = soft(x, y, 7, 4) * 10; // (yellower here, bluer there)
            auto* q = &im.bgr[(static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)) * 3];
            q[2] = static_cast<std::uint8_t>((std::clamp)(230 + d + warm, 0.0, 255.0));
            q[1] = static_cast<std::uint8_t>((std::clamp)(232 + d, 0.0, 255.0));
            q[0] = static_cast<std::uint8_t>((std::clamp)(226 + d - warm, 0.0, 255.0));
        }
    return write_bmp(f, im);
}
} // namespace

// By the map's data as they came: the list is written before the areas are made of them.
bool Gen::wants_layer(std::size_t l) const {
    if (l == kLayBrush) return opt.aerials || opt.decor > 0;
    if (l != kLayLeaves && l != kLayStones && l != kLaySand && l != kLayWet) return true;
    if (l == kLayStones && opt.aerials) return true; // (a river's gravel, a slope nobody paves)
    const auto has = [&](const Tags& t) {
        if (t.empty()) return false;
        if (l != kLayLeaves && l != kLayStones && tag(t, "natural") == "coastline") return true;
        Area a;
        a.kind = kind_of(t, a.use), a.tags = &t;
        if (l == kLayLeaves) return a.kind == 4;
        if (l == kLayStones) return a.use == Use::rock;
        return (a.kind == 8 && a.use != Use::rock) || (l == kLaySand && sand_pit(a));
    };
    return std::any_of(osm.ways.begin(), osm.ways.end(), [&](const auto& w) { return has(w.second.tags); }) ||
           std::any_of(osm.rels.begin(), osm.rels.end(), [&](const auto& r) { return has(r.second.tags); });
}

// "[LHT]" in a global.cfg: they drive on the left there. Without it people wait for the bus, and look for its doors, on the
// other side. It goes where OMSI's own editor has it, before [backgroundimage]. false: it was there, or has no place.
static bool mark_left_hand(std::string& raw) {
    const bool u16 = raw.size() > 1 && raw[0] == '\xFF' && raw[1] == '\xFE';
    const auto wide = [&](std::string_view s) {
        std::string w;
        for (const char c : s) {
            w += c;
            if (u16) w += '\0';
        }
        return w;
    };
    const auto tag_at = [&](std::string_view tag) { // (a line of its own)
        const std::string t = wide(tag), nl = wide("\n");
        for (auto at = raw.find(t); at != std::string::npos; at = raw.find(t, at + 1))
            if (at >= nl.size() && raw.compare(at - nl.size(), nl.size(), nl) == 0) return at;
        return std::string::npos;
    };
    if (tag_at("[LHT]") != std::string::npos) return false;
    for (const char* before : {"[backgroundimage]", "[mapcam]", "[map]"})
        if (const auto at = tag_at(before); at != std::string::npos) return raw.insert(at, wide("[LHT]\r\n\r\n")), true;
    return false;
}

void Gen::ground_layers(std::string& raw) {
    const Layers had = layers; // (of the stage: a zone brings its own along)
    layers.fill(-1);
    layer_px.fill(512);
    // the names of the layers (kLayers), and the order they are laid in: each over the ones before
    static const wchar_t* const kNames[kLayers] = {L"f4_tierra.bmp", L"f4_piso.bmp", L"f4_pasto_seco.bmp", L"f4_estacionamiento.bmp", L"f4_cantero.bmp", L"f4_sendero.bmp",
                                                      L"f4_hojarasca.bmp", L"f4_piedras.bmp", L"f4_arena.bmp", L"f4_arena_mojada.bmp", L"f4_matorral.bmp"};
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
        for (const char* f : kStraws) // (a photo in place of the drawn one)
            if (n > 0 && first == L"Texture\\" + std::wstring(f, f + std::strlen(f))) mine = static_cast<int>(kLayDry), layers[kLayDry] = n;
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
    const char* straw = first_there(opt.omsi_root / "Texture", {kStraws[0], kStraws[1]});
    // the main texture 84 times a tile (6 m of it), the noise over it 20 times; masks of 512 x 512, the narrow things' 1024
    for (const std::size_t i : {kLayEarth, kLayPiso, kLayDry, kLayBrush, kLayBed, kLayLeaves, kLayStones, kLaySand, kLayWet, kLayPark, kLayPath}) {
        if (layers[i] >= 1 || (had[i] < 1 && !wants_layer(i))) continue;
        const bool fine = i == kLayPath || i == kLayPark;
        const bool photo = i == kLayDry && straw;
        add += L"\r\n[groundtex]\r\n" + (photo ? L"Texture\\" + std::wstring(straw, straw + std::strlen(straw)) : dir + kNames[i]) + L"\r\nTexture\\noise_low.bmp\r\n" + (fine ? L"10" : L"9") +
               (photo ? L"\r\n62\r\n20\r\n" : L"\r\n84\r\n20\r\n");
        layers[i] = n++, layer_px[i] = fine ? 1024 : 512;
        std::error_code ec;
        if (const fs::path f = lib_dir / "texture" / kNames[i]; i == kLayBrush && !fs::exists(f, ec)) (void)save_ground_picture(f, Cover::brush, greens().brush);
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

// A new map's grass: a photo of it instead of the template's plain green, some 8 m of it at a time, and over that the
// light and dark places every lawn has.
void Gen::real_grass(std::string& raw) {
    const char* found = first_there(opt.omsi_root / "Texture", {kLawns[0], kLawns[1], kLawns[2], kLawns[3], kLawns[4]});
    std::error_code ec;
    fs::create_directories(lib_dir / "texture", ec);
    // (where the photos tell what green it is here: one drawn in that)
    const bool own = greens().known && save_ground_picture(lib_dir / "texture" / "f4_cesped.bmp", Cover::lawn, greens().lawn);
    if (!found && !own) return;
    const bool mottled = write_mottle(lib_dir / "texture" / "f4_manchas.bmp");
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
    const std::string dir = "Splines\\" + to_ansi(path_utf8(lib_dir.filename())) + "\\texture\\", often = own ? "84" : "62";
    const std::string over = mottled ? dir + "f4_manchas.bmp\r\n0\r\n" + often + "\r\n5\r\n" : "Texture\\noise_low.bmp\r\n0\r\n" + often + "\r\n14\r\n";
    raw.replace(at, end - at, wide((own ? dir + "f4_cesped.bmp" : std::string("Texture\\") + found) + "\r\n" + over));
    log::info(std::string("routegen: grass: ") + (own ? "f4_cesped.bmp" : found));
}

// How green it is here: every fourth metre of up to 40 tiles' photos.
const soil::Greens& Gen::greens() {
    std::call_once(greens_once, [&] {
        std::vector<TileKey> of;
        for (const auto& [k, im] : aerial)
            if (im.ok()) of.push_back(k);
        const std::size_t every = of.size() / 40 + 1;
        std::vector<TileKey> some;
        for (std::size_t i = every / 2; i < of.size(); i += every) some.push_back(of[i]);
        struct Seen {
            std::vector<Rgb> lawn, leaves;
            std::vector<float> grey;
        };
        std::vector<Seen> each(some.size());
        parallel(static_cast<int>(some.size()), workers(), job, [&](int i) {
            const auto k = some[static_cast<std::size_t>(i)];
            const auto g = grown_on(k);
            if (!g) return;
            const V2d o = fr.tile_origin(k.first, k.second);
            const double span = fr.tile_span(), m = fr.scale(k.second);
            auto& s = each[static_cast<std::size_t>(i)];
            for (double y = 2; y < span; y += 4)
                for (double x = 2; x < span; x += 4) {
                    const auto what = g->at(x * m, y * m);
                    if (what == Greenery::bare) continue;
                    const Rgb c = g->tone.clear(color(o + V2d{x, y}, 1));
                    const float l = light_of(c);
                    if (what == Greenery::lawn) s.lawn.push_back(c);
                    else if (what == Greenery::crown) s.leaves.push_back(c);
                    else if (l > 45 && std::fabs(c.r - c.b) < 0.14f * l) s.grey.push_back(l);
                }
        });
        Seen all;
        for (auto& s : each) {
            all.lawn.insert(all.lawn.end(), s.lawn.begin(), s.lawn.end()), all.leaves.insert(all.leaves.end(), s.leaves.begin(), s.leaves.end());
            all.grey.insert(all.grey.end(), s.grey.begin(), s.grey.end());
        }
        greens_ = soil::greens_of(all.lawn, all.leaves, all.grey);
        char b[200];
        std::snprintf(b, sizeof(b), "routegen: greens: lawn %.0f %.0f %.0f, brush %.0f %.0f %.0f, tall under %.0f (%zu, %zu and %zu points)", greens_.lawn.r, greens_.lawn.g, greens_.lawn.b, greens_.brush.r, greens_.brush.g, greens_.brush.b,
                      greens_.dark, all.lawn.size(), all.leaves.size(), all.grey.size());
        log::info(b);
    });
    return greens_;
}

// Brick dust in Palermo, pale gravel in Italy: the paths' texture takes the colour the photo has on them.
void Gen::colour_paths() const {
    if (!ctx.empty() || part) return; // (a map that is there keeps its own)
    std::vector<float> r, g, b;
    for (std::size_t i = 0; i < walks.size(); i += 3) {
        const V2d p = walks[i].p;
        if (area_at(p, 1u << 2) < 0 || !has_aerial(p)) continue;
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        const auto it = grown_kept.find(k);
        if (it == grown_kept.end() || !it->second) continue;
        const V2d o = (p - fr.tile_origin(k.first, k.second)) * fr.scale(k.second);
        const Rgb c = it->second->tone.clear(color(p, 0));
        if (it->second->at(o.x, o.y) != Greenery::other || light_of(c) < 70) continue; // (under leaves, in the shade)
        r.push_back(c.r), g.push_back(c.g), b.push_back(c.b);
    }
    if (r.size() < 60) return;
    const Rgb seen{middle(std::move(r)), middle(std::move(g)), middle(std::move(b))};
    const fs::path f = lib_dir / "texture" / "f4_sendero.bmp";
    Image im = load_image(f);
    if (!im.ok()) return;
    double sum[3] = {};
    for (std::size_t i = 0; i + 2 < im.bgr.size(); i += 3)
        for (std::size_t q = 0; q < 3; ++q) sum[q] += im.bgr[i + q];
    const double n = static_cast<double>(im.bgr.size() / 3);
    const double want[3] = {seen.b, seen.g, seen.r};
    double k[3];
    const double light = (std::clamp)((want[0] + want[1] + want[2]) / 3.0, 112.0, 178.0) / ((std::max)(want[0] + want[1] + want[2], 1.0) / 3.0);
    for (std::size_t q = 0; q < 3; ++q) k[q] = (0.85 * want[q] * light + 0.15 * sum[q] / n) / (std::max)(sum[q] / n, 1.0);
    for (std::size_t i = 0; i + 2 < im.bgr.size(); i += 3)
        for (std::size_t q = 0; q < 3; ++q) im.bgr[i + q] = static_cast<std::uint8_t>((std::clamp)(im.bgr[i + q] * k[q], 0.0, 255.0));
    if (write_bmp(f, im))
        log::info("routegen: paths as the photo has them: " + std::to_string(static_cast<int>(seen.r)) + " " + std::to_string(static_cast<int>(seen.g)) + " " + std::to_string(static_cast<int>(seen.b)));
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
    using namespace soil; // (the kinds: ground_kinds.hpp)
    const Greens& green = greens();
    const V2d o = fr.tile_origin(t.grid_x, t.grid_y);
    const double span = fr.tile_span(), step = span / N;
    const auto grown = grown_on({t.grid_x, t.grid_y});
    const bool photo = grown != nullptr;
    const double metre = fr.scale(t.grid_y);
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
    // where the houses stand loose, each in its garden: what is neither green nor a roof there is dry grass and earth
    std::vector<char> loose(B * B, 0);
    {
        std::vector<double> roofs(B * B, 0.0);
        for (const auto& a : areas) {
            const V2d c = (a.lo + a.hi) * 0.5 - o;
            if (a.kind == 0 && c.x >= 0 && c.y >= 0 && c.x < span && c.y < span) roofs[static_cast<std::size_t>(static_cast<int>(c.y / span * B) * B + static_cast<int>(c.x / span * B))] += area_size(a.p);
        }
        for (int y = 0; y < B; ++y)
            for (int x = 0; x < B; ++x) {
                double sum = 0;
                int in = 0;
                for (int j = (std::max)(0, y - 5); j <= (std::min)(B - 1, y + 5); ++j)
                    for (int i = (std::max)(0, x - 5); i <= (std::min)(B - 1, x + 5); ++i) sum += roofs[static_cast<std::size_t>(j * B + i)], ++in;
                const double share = sum / (in * (span / B) * (span / B));
                loose[static_cast<std::size_t>(y * B + x)] = share > 0.008 && share < 0.13;
            }
    }
    const auto cells = static_cast<std::size_t>(N) * N;
    std::vector<std::uint8_t> k(cells, kUnknown);
    // open: a park, a field, a wood, the country; leaves: 1 under a tree; set: a house or water, whatever the photo has there
    std::vector<char> open(cells, 0), set(cells, 0);
    std::vector<float> light(cells, 0.f), light2(cells, 0.f), leaves(cells, 0.f), straw(cells, 0.f), told(cells, 0.f);
    std::vector<Rgb> tone(cells);
    if (photo)
        for (int j = 0; j < N; ++j) {
            if (job.cancelled()) return;
            for (int i = 0; i < N; ++i) {
                const auto at = static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i);
                const Rgb c = tone[at] = grown->tone.clear(color(o + V2d{(i + 0.5) * step, (N - j - 0.5) * step}, 1)); // (the first row is the north)
                light[at] = (c.r + c.g + c.b) / 3.f, light2[at] = light[at] * light[at];
            }
        }
    // sand and rock, the smallest first (a playground's sand, rocks on a beach)
    std::vector<const Area*> bare_ground;
    bool beach = false;
    for (const auto& a : areas) {
        if ((a.kind != 8 && !sand_pit(a)) || a.hi.x < o.x || a.hi.y < o.y || a.lo.x > o.x + span || a.lo.y > o.y + span) continue;
        bare_ground.push_back(&a);
        beach |= a.kind == 8 && a.use != Use::rock;
    }
    std::sort(bare_ground.begin(), bare_ground.end(), [](const Area* a, const Area* b) {
        const double u = area_size(a->p), v = area_size(b->p);
        return u != v ? u < v : a->id < b->id;
    });
    bool sea = false;
    for (const auto& s : shore) sea = sea || (s.wide >= 15 && s.p.x > o.x - 45 && s.p.y > o.y - 45 && s.p.x < o.x + span + 45 && s.p.y < o.y + span + 45);
    std::vector<char> deep(cells, 0);
    // how steep the land itself is, by some 13 m
    constexpr int H = 40;
    std::vector<float> steep(H * H, 0.f);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < H; ++x) {
            const V2d c = o + V2d{(x + 0.5) * span / H, (y + 0.5) * span / H};
            steep[static_cast<std::size_t>(y * H + x)] = static_cast<float>(std::hypot(height(c + V2d{10, 0}) - height(c - V2d{10, 0}), height(c + V2d{0, 10}) - height(c - V2d{0, 10})) / (20 * metre));
        }
    double clat = 0, clon = 0;
    fr.to_latlon(o + V2d{span * 0.5, span * 0.5}, clat, clon);
    const bool red = red_soils(clat, clon), world = !land_cover.empty();
    // the ground over the water: what a river or a lake has of banks within its shore as the map draws it
    const auto over = [&](V2d p) {
        double z = 0;
        return water_level(p, z) ? terrain(p) - z : 0.0;
    };
    const auto waves = [&](V2d p) { // -0.5..0.5 over some 10 m
        const double x = p.x / 10, y = p.y / 10;
        const auto ix = static_cast<std::int64_t>(std::floor(x)), iy = static_cast<std::int64_t>(std::floor(y));
        const auto at = [&](int a, int b) { return static_cast<double>(hash_of((ix + a) * 100003 + iy + b, 77) % 1000) / 999.0; };
        const double u = x - static_cast<double>(ix), v = y - static_cast<double>(iy);
        return static_cast<float>((at(0, 0) * (1 - u) + at(1, 0) * u) * (1 - v) + (at(0, 1) * (1 - u) + at(1, 1) * u) * v - 0.5);
    };
    // the colour the water itself has here: a bank that looks the same was under it when the photo was taken
    Rgb flood{-1, -1, -1};
    if (photo && water.count({t.grid_x, t.grid_y})) {
        std::vector<float> r, g, b;
        for (int j = 2; j < N; j += 4)
            for (int i = 2; i < N; i += 4) {
                const V2d p = o + V2d{(i + 0.5) * step, (N - j - 0.5) * step};
                if (over(p) > -0.2 || area_at(p, 1u << 1) < 0) continue;
                const Rgb c = tone[static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i)];
                r.push_back(c.r), g.push_back(c.g), b.push_back(c.b);
            }
        if (r.size() > 60) flood = {middle(std::move(r)), middle(std::move(g)), middle(std::move(b))};
    }
    const auto bank_at = [&](V2d p, std::size_t at, std::uint8_t what, float uneven, const soil::Place& here, double above, bool marsh) {
        const Rgb c = tone[at];
        Bank b;
        b.above = static_cast<float>(above), b.soft = waves(p), b.beach = beach && !marsh, b.leaves = what == Greenery::crown;
        b.told = photo && light[at] > 25.f && (flood.r < 0 || std::fabs(c.r - flood.r) + std::fabs(c.g - flood.g) + std::fabs(c.b - flood.b) > 0.9f * (std::max)(20.f, (flood.r + flood.g + flood.b) / 3.f));
        const soil::Seen s{c, light[at], uneven, what == Greenery::lawn};
        auto q = kind_of_bank(s, b, here);
        if (marsh && q == kPaving) b.told = false, q = kind_of_bank(s, b, here); // (a marsh that shines in the sun)
        return q;
    };
    std::vector<soil::Place> places(photo ? cells : 0);
    std::vector<float> dull(cells, 0.f); // 1: may be leaves (dull_leaves)
    const auto mean = photo_detail::mean_of(light, N, 2), square = photo_detail::mean_of(light2, N, 2);
    for (int j = 0; j < N; ++j) {
        if (job.cancelled()) return;
        for (int i = 0; i < N; ++i) {
            const V2d in{(i + 0.5) * step, (N - j - 0.5) * step}, p = o + in;
            const auto at = static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i);
            auto& q = k[at];
            if (area_at(p, 1u) >= 0) {
                q = kPaving, set[at] = 1;
                continue;
            }
            const Area* bed = nullptr;
            for (const Area* a : bare_ground)
                if (in_area(*a, p)) {
                    bed = a;
                    break;
                }
            const bool lake = (bed || !photo) && area_at(p, 1u << 1) >= 0;
            soil::Place place;
            place.slope = steep[static_cast<std::size_t>(((N - 1 - j) * H / N) * H + i * H / N)];
            if (!photo && lake) {
                const double above = over(p);
                q = bank_at(p, at, Greenery::other, 0, place, above, false), set[at] = 1, deep[at] = above < 0.25;
                continue;
            }
            if (bed && !lake) {
                const auto what = photo ? grown->at(in.x * metre, in.y * metre) : static_cast<std::uint8_t>(Greenery::other);
                const Rgb c = tone[at];
                const bool plants = what == Greenery::lawn && bed->kind == 8; // (on the dunes)
                const bool terrace = photo && bed->use == Use::resort && what == Greenery::other && light[at] > 60.f && light[at] < 170.f && c.r < c.b * 1.08f;
                if (plants) {
                    q = kGrass, open[at] = 1;
                    continue;
                }
                if (!terrace) {
                    // (gravel inland is a square's paths)
                    const bool gravel = bed->use == Use::rock && tag(*bed->tags, "natural") == "shingle" && (!sea || shore_gap(p, 40) > 1e8);
                    q = gravel ? kBrick : bed->use == Use::rock ? kStone : kSand, open[at] = 1;
                    continue;
                }
            }
            if (!photo) {
                if (area_at(p, 1u << 4) >= 0) q = kLeafy, set[at] = 1;
                else if (world && area_at(p, 0b101100u) < 0) // (as a satellite has it)
                    switch (land_at(p)) {
                    case Land::forest: q = kLeafy, set[at] = 1; break;
                    case Land::shrub: q = kBrush; break;
                    case Land::crop: q = kDry; break;
                    case Land::barren: case Land::rock: q = place.slope > 0.3f ? kStone : kEarthy; break;
                    default: break;
                    }
                continue;
            }
            const int here = area_at(p, 0b111110u);
            const Area* a = here >= 0 ? &areas[static_cast<std::size_t>(here)] : nullptr;
            const int kind = a ? a->kind : -1;
            if (kind == 1 || (kind == 2 && a->use == Use::none && tag(*a->tags, "landuse") == "flowerbed")) { // (the bed of a river, of flowers)
                q = kBed, set[at] = 1;
                if (kind == 1) {
                    const double above = over(p);
                    q = above < 0.25 ? (beach ? kSand : kEarthy) : bank_at(p, at, grown->at(in.x * metre, in.y * metre), std::sqrt((std::max)(0.f, square[at] - mean[at] * mean[at])) / (std::max)(mean[at], 22.f), place, above, false);
                    deep[at] = above < 0.25;
                }
                continue;
            }
            const bool town = kind < 0 && built[static_cast<std::size_t>(((N - 1 - j) * B / N) * B + i * B / N)];
            place.area = kind, place.town = town, place.loose = loose[static_cast<std::size_t>(((N - 1 - j) * B / N) * B + i * B / N)] != 0, place.red_soil = red;
            place.tended = kind == 2 && a->use != Use::none;
            place.scrub = kind == 2 && a->use == Use::none && (tag(*a->tags, "natural") == "scrub" || tag(*a->tags, "natural") == "heath");
            const bool wide = wide_open(place);
            open[at] = wide;
            const auto grows_ = grown->at(in.x * metre, in.y * metre);
            if (world && kind < 0 && land_at(p) == Land::wetland) { // (a river's bank the map has as a marsh)
                const double above = shore_gap(p, 60) < 1e8 ? (std::max)(0.3, over(p)) : 1.2;
                q = bank_at(p, at, grows_, std::sqrt((std::max)(0.f, square[at] - mean[at] * mean[at])) / (std::max)(mean[at], 22.f), place, above, true), set[at] = 1;
                continue;
            }
            places[at] = place;
            if (kind == 4 && grows_ != Greenery::lawn) { // (a clearing's bare ground is no paving)
                q = grows_ == Greenery::other && light[at] > 125.f ? kEarthy : kLeafy, set[at] = 1;
                continue;
            }
            if (grows_ == Greenery::crown || (grows_ == Greenery::bare && wide)) { // (what lies under it: as round it)
                leaves[at] = 1;
                continue;
            }
            const Rgb c = tone[at];
            const float l = light[at];
            if (l < 30.f) continue; // (a shadow)
            const float uneven = std::sqrt((std::max)(0.f, square[at] - mean[at] * mean[at])) / (std::max)(mean[at], 22.f); // (a roof is, among the houses, bare earth is not)
            const bool plant = grows_ == Greenery::lawn;
            if (sea && kind < 0 && !plant && l > 105.f)
                if (const Shore* s = nullptr; shore_gap(p, 40, &s) < 1e8 && s && s->wide >= 15 && !s->paved) place.shore = true;
            if (!plant && kind == 2 && (a->use == Use::park || a->use == Use::plaza) && l < 125.f && uneven > 0.15f) { // (twigs)
                leaves[at] = 1;
                continue;
            }
            q = kind_of_ground({c, l, uneven, plant}, place, green);
            dull[at] = town && dull_leaves({c, l, uneven, plant});
        }
    }
    if (photo) { // where the trees close over it, and between them
        const auto many = photo_detail::mean_of(dull, N, 2);
        for (std::size_t i = 0; i < cells; ++i)
            if (many[i] > 0.45f && !set[i] && places[i].town && (k[i] == kPaving || k[i] == kUnknown)) k[i] = kUnknown, leaves[i] = 1;
        const auto closed = photo_detail::mean_of(leaves, N, 8);
        std::vector<signed char> near_(cells / 4, -1); // is a street by it, every two metres (-1: not asked yet)
        for (std::size_t i = 0; i < cells; ++i) {
            const bool under = leaves[i] > 0 && k[i] == kUnknown, among = k[i] == kPaving && places[i].town && closed[i] > 0.12f;
            if (set[i] || (!under && !among)) continue;
            auto& here = places[i];
            const int x = static_cast<int>(i % N), y = static_cast<int>(i / N);
            auto& by = near_[static_cast<std::size_t>(y / 2) * (N / 2) + static_cast<std::size_t>(x / 2)];
            if (here.town && by < 0) by = road_gap(o + V2d{(x + 0.5) * step, (N - y - 0.5) * step}) < 4;
            here.kerb = here.town && by > 0;
            const float uneven = std::sqrt((std::max)(0.f, square[i] - mean[i] * mean[i])) / (std::max)(mean[i], 22.f);
            k[i] = under ? under_leaves(here, closed[i]) : among_leaves({tone[i], light[i], uneven, false}, here, closed[i]);
        }
    }
    if (photo) { // under the trees and in the shade: as the nearest place that is seen
        std::vector<std::pair<int, int>> front, next;
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i)
                if (const auto at = static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i); k[at] != kUnknown && !set[at]) front.push_back({i, j});
        for (int far_ = 1; far_ <= 14 && !front.empty(); ++far_) {
            next.clear();
            for (const auto& [i, j] : front) {
                const auto from = k[static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i)];
                for (const auto& [a, b] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                    const int x = i + a, y = j + b;
                    if (x < 0 || y < 0 || x >= N || y >= N) continue;
                    const auto at = static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x);
                    if (k[at] != kUnknown) continue;
                    // (grass grows up to a tree's foot, a path does not end at its shade)
                    k[at] = open[at] && leaves[at] > 0 && (far_ > 3 || from == kEarthy) ? static_cast<std::uint8_t>(kGrass) : from;
                    next.push_back({x, y});
                }
            }
            front.swap(next);
        }
        for (std::size_t i = 0; i < cells; ++i)
            if (k[i] == kUnknown) k[i] = open[i] ? kGrass : kPaving;
    }
    for (auto& q : k) // (a map made before there were such layers)
        q = (q == kSand && layers[kLaySand] < 1) || (q == kStone && layers[kLayStones] < 1) ? static_cast<std::uint8_t>(kEarthy) : (q == kLeafy && layers[kLayLeaves] < 1) || (q == kBrush && layers[kLayBrush] < 1) ? static_cast<std::uint8_t>(kGrass) : q;
    { // each point as most of the 5 x 5 round it: no lone specks
        std::vector<std::uint8_t> m(cells);
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                int n[kKinds] = {};
                for (int y = (std::max)(0, j - 2); y <= (std::min)(N - 1, j + 2); ++y)
                    for (int x = (std::max)(0, i - 2); x <= (std::min)(N - 1, i + 2); ++x) ++n[k[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]];
                m[static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(std::max_element(n, n + kKinds) - n);
            }
        k.swap(m);
    }
    // How much of each kind there is round a point: 0..1, soft over some 2 m, its edge a little uneven as no spade cuts it.
    const auto share = [&](unsigned what) { // bits of the kinds
        std::vector<float> a(k.size()), h(k.size());
        for (std::size_t i = 0; i < k.size(); ++i) a[i] = (what >> k[i]) & 1u ? 1.f : 0.f;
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
    w[kLayEarth] = share(1u << kEarthy), w[kLayPiso] = share(1u << kPaving), w[kLayBed] = share(1u << kBed), w[kLayPark] = share(1u << kCars);
    w[kLayDry] = share((1u << kGrass) | (1u << kDry));
    const auto brick = share(1u << kBrick);
    w[kLayLeaves] = share(1u << kLeafy), w[kLayStones] = share(1u << kStone), w[kLaySand] = share(1u << kSand), w[kLayBrush] = share(1u << kBrush);
    w[kLayWet].assign(cells, 0.f);
    if (layers[kLayWet] >= 1) // dark as far as the last wave came
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                const auto at = static_cast<std::size_t>(j) * N + static_cast<std::size_t>(i);
                if (w[kLaySand][at] < 0.02f) continue;
                float wet = 1;
                if (!deep[at]) {
                    const V2d p = o + V2d{(i + 0.5) * step, (N - j - 0.5) * step};
                    const double reach = 5.0 + 1.6 * std::sin(p.x * 0.11) + 1.6 * std::sin(p.y * 0.13), d = sea ? shore_gap(p, 11) : 1e9;
                    wet = static_cast<float>((std::clamp)((reach + 2.5 - d) / 2.5, 0.0, 1.0));
                }
                w[kLayWet][at] = w[kLaySand][at] * wet, w[kLaySand][at] *= 1 - wet;
            }
    if (photo) { // the grass itself: more or less yellow from place to place, as it is seen; a little earth under the trees
        for (std::size_t i = 0; i < cells; ++i) {
            if (leaves[i] > 0 || light[i] < 35.f || (k[i] != kGrass && k[i] != kDry)) continue;
            told[i] = 1;
            straw[i] = (std::clamp)((tone[i].r / (std::max)(tone[i].g, 1.f) - 0.80f) * 3.f, 0.f, 0.85f);
        }
        straw = photo_detail::mean_of(straw, N, 4), told = photo_detail::mean_of(told, N, 4), leaves = photo_detail::mean_of(leaves, N, 2);
        for (std::size_t i = 0; i < cells; ++i) {
            const float grass = w[kLayDry][i], shade = open[i] ? 0.25f * leaves[i] : 0.f;
            w[kLayBed][i] += grass * shade;
            w[kLayDry][i] = grass * (1 - shade) * (told[i] > 0.02f ? straw[i] / told[i] : 0.25f);
        }
    } else {
        w[kLayDry] = share(1u << kDry);
        for (auto& v : w[kLayDry]) v *= 0.7f;
    }
    const auto between = [](const std::vector<float>& a, int n, int x, int y, int px) { // point x, y of px a side in a coarser one of n
        const float fx = (std::clamp)((static_cast<float>(x) + 0.5f) * static_cast<float>(n) / static_cast<float>(px) - 0.5f, 0.f, static_cast<float>(n - 1) - 0.001f);
        const float fy = (std::clamp)((static_cast<float>(y) + 0.5f) * static_cast<float>(n) / static_cast<float>(px) - 0.5f, 0.f, static_cast<float>(n - 1) - 0.001f);
        const auto at = static_cast<std::size_t>(fy) * static_cast<std::size_t>(n) + static_cast<std::size_t>(fx);
        const float u = fx - std::floor(fx), q = fy - std::floor(fy);
        return (a[at] * (1 - u) + a[at + 1] * u) * (1 - q) + (a[at + static_cast<std::size_t>(n)] * (1 - u) + a[at + static_cast<std::size_t>(n) + 1] * u) * q;
    };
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
            if (q > 0) q *= 1.f - between(w[kLayPiso], N, x, y, M);
            q = (std::max)(q, between(brick, N, x, y, M)); // (as wide as the photo has it)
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
                const float v = px == n ? a[static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)] : between(a, n, x, y, px);
                out[static_cast<std::size_t>(y) * static_cast<std::size_t>(px) + static_cast<std::size_t>(x)] = static_cast<char>(static_cast<std::uint8_t>((std::clamp)(v, 0.f, 1.f) * 255.f + 0.5f));
                some += v > 0.15f;
            }
        std::error_code ec;
        if (some < 60) { // nothing of it here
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
