// A map of OMSI 2 as a level of BeamNG.drive.
#include "beamng_convert/common.hpp"
#include "beamng_convert/lanes.hpp"
#include "beamng_convert/omsi_side.hpp"
#include "beamng_convert/signals.hpp"

#include "beamng/bng_assets.hpp"
#include "editor/editor_ground.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/export_papers.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_attachment.hpp"
#include "omsi/map_tile_layout.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/spline_types.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <queue>
#include <set>
#include <stdexcept>
#include <unordered_map>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::beamng_map {

namespace fs = std::filesystem;
using bng::JsonValue;
using ui::i18n::tr_lit;

namespace {

using Obj = std::initializer_list<std::pair<const char*, JsonValue>>;
JsonValue str(const std::string& s) { return JsonValue::make_string(s); }
JsonValue num(double v) { return JsonValue::make_number_text(number(v, 6)); }
JsonValue yes(bool b = true) { return JsonValue::make_bool(b); }
JsonValue list(std::initializer_list<double> v) {
    JsonValue a = JsonValue::make_array();
    for (const double d : v) a.push_back(num(d));
    return a;
}
JsonValue list(const V3& v) { return list({v.x, v.y, v.z}); }
JsonValue object(Obj o) {
    JsonValue r = JsonValue::make_object();
    for (const auto& [k, v] : o) r.set(k, v);
    return r;
}

struct Out {
    const ExportOptions& opt;
    Report rep;
    std::string name, root; // "levels/<name>/"
    map::GlobalMap global;
    std::vector<Tile> tiles;
    V3 zero; // taken off every place: only for maps far from their own zero
    std::unique_ptr<Zip> zip;
    std::map<std::string, std::vector<JsonValue>> group; // of the scene: its things
    JsonValue materials = JsonValue::make_object();
    std::set<std::string> written;
    int n_roads = 0, n_things = 0, n_trees = 0, n_lanes = 0, n_lights = 0;
    static constexpr int kLights = 400;
    export_papers::Papers papers;

    Out(const ExportOptions& o, Progress& p) : opt(o), rep{p, {}} {}

    // ---- reading ----
    std::unordered_map<std::int32_t, const map::SplineInst*> spline_of;
    void load() {
        rep.stage(tr_lit("Leyendo el mapa..."), 0.01f);
        tiles = read_map(opt.omsi_root, opt.map_dir, global, rep);
        if (tiles.empty()) throw std::runtime_error(tr_lit("El mapa no tiene ningún tile."));
        V3 lo{1e18, 1e18, 0}, hi{-1e18, -1e18, 0};
        for (const auto& t : tiles) lo = {(std::min)(lo.x, t.ox), (std::min)(lo.y, t.oy), 0}, hi = {(std::max)(hi.x, t.ox + t.size), (std::max)(hi.y, t.oy + t.size), 0};
        if ((std::max)({std::fabs(lo.x), std::fabs(lo.y), std::fabs(hi.x), std::fabs(hi.y)}) > 12000) { // (the game's sums are short ones)
            zero = {std::floor((lo.x + hi.x) / 2 / tiles[0].size) * tiles[0].size, std::floor((lo.y + hi.y) / 2 / tiles[0].size) * tiles[0].size, 0};
            char b[200];
            std::snprintf(b, sizeof(b), tr_lit("El mapa está lejos del centro: en BeamNG queda corrido %.0f m al este y %.0f m al norte."), -zero.x, -zero.y);
            rep.note(b);
        }
        for (auto& t : tiles) {
            t.ox -= zero.x, t.oy -= zero.y;
            for (const auto& s : t.d.splines) spline_of[s.id] = &s;
        }
        x0 = lo.x - zero.x, y0 = lo.y - zero.y, x1 = hi.x - zero.x, y1 = hi.y - zero.y;
    }

    // ---- pictures and materials ----
    std::map<std::pair<std::string, bool>, std::pair<std::string, bool>> made; // (file, may be clear) -> material, clear
    std::set<std::string> names;
    std::string own_name(std::string stem) {
        std::string s;
        for (const char c : lower(stem)) s += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
        s = s.substr(0, 40);
        if (s.empty()) s = "x";
        std::string n = s;
        for (int i = 2; !names.insert(n).second; ++i) n = s + "_" + std::to_string(i);
        return n;
    }
    std::string path(const std::string& in) const { return "/" + root + in; }
    void add_material(const std::string& n, const std::string& picture, bool clear, const char* ground, bool blend = false) {
        JsonValue s0 = object({{"colorMap", str(picture)}, {"specularPower", num(1)}, {"pixelSpecular", yes(false)}});
        JsonValue st = JsonValue::make_array();
        st.push_back(s0);
        for (int i = 0; i < 3; ++i) st.push_back(JsonValue::make_object());
        JsonValue m = object({{"name", str(n)}, {"mapTo", str(n)}, {"class", str("Material")}, {"persistentId", str(bng::make_persistent_id())}, {"Stages", st}});
        if (clear && !blend) m.set("alphaTest", yes()), m.set("alphaRef", num(100)), m.set("doubleSided", yes());
        if (blend) m.set("translucent", yes()), m.set("translucentBlendOp", str("LerpAlpha")), m.set("translucentZWrite", yes(false)), m.set("castShadows", yes(false));
        if (ground && *ground) m.set("groundType", str(ground)), m.set("annotation", str(ground));
        m.set("materialTag0", str("feditor"));
        materials.set(n, m);
    }
    // The material for a picture's file (UTF-8 path); a plain one where it is not to be taken along or cannot be read.
    std::pair<std::string, bool> picture(const std::string& file, bool alpha, const char* ground, const std::string& plain_kind) {
        const bool may = !file.empty() && (opt.others || made_by_feditor(fs::u8path(file)));
        const std::string key = may ? lower(file) + "|" + ground : "*" + plain_kind + "|" + ground;
        if (const auto it = made.find({key, alpha}); it != made.end()) return it->second;
        auto& r = made[{key, alpha}];
        Picture p;
        if (may) {
            p = read_picture(fs::u8path(file));
            if (!p.ok()) rep.lost(tr_lit("Texturas"), path_utf8(fs::u8path(file).filename()), tr_lit("No se pudo leer: va con un color liso."));
        }
        std::string stem = may ? path_utf8(fs::u8path(file).stem()) : plain_kind;
        if (!p.ok()) p = plain_picture(plain_kind);
        const int w = power_of_two(p.w, 2048), h = power_of_two(p.h, 2048);
        p = scaled(p, w, h);
        if (!alpha)
            for (std::size_t i = 3; i < p.rgba.size(); i += 4) p.rgba[i] = 255;
        const bool clear = alpha && p.clear();
        const std::string n = own_name(name + "_" + stem);
        const std::string f = "art/textures/" + n + ".png";
        const auto b = png_bytes(p);
        zip->add(root + f, b.data(), b.size(), false);
        add_material(n, path(f), clear, ground);
        return r = {n, clear};
    }
    static Picture plain_picture(const std::string& kind) {
        if (kind == "asfalto") return plain(64, 64, 74, 75, 78, 255, 7);
        if (kind == "parada") return plain(64, 64, 24, 88, 176, 255, 4);
        if (kind == "vereda") return plain(64, 64, 158, 155, 148, 255, 6);
        if (kind == "pasto") return plain(64, 64, 84, 112, 52, 255, 12);
        if (kind == "tierra") return plain(64, 64, 122, 100, 74, 255, 10);
        if (kind == "arena") return plain(64, 64, 194, 178, 140, 255, 8);
        return plain(64, 64, 168, 162, 152, 255, 4);
    }

    // ---- the ground ----
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0; // the map's sides
    bng::TerrainData ter;
    std::vector<float> high; // of each sample, before it is packed
    double square = 1;
    void make_ground() {
        rep.stage(tr_lit("El terreno"), 0.05f);
        const double side = (std::max)(x1 - x0, y1 - y0);
        // squares OMSI's own 5 m points fall on, and a side that is a power of two
        struct Try {
            double s;
            std::uint32_t n;
        };
        const Try tries[] = {{1, 1024}, {1, 2048}, {1, 4096}, {2.5, 2048}, {2.5, 4096}, {5, 4096}, {5, 8192}};
        const Try* t = nullptr;
        for (const auto& q : tries)
            if (!t && q.s * (q.n - 1) >= side) t = &q;
        if (!t) throw std::runtime_error(tr_lit("El mapa es demasiado grande para un nivel de BeamNG (más de 40 km de lado)."));
        square = t->s;
        ter.size = t->n, ter.square_size = static_cast<float>(square);
        const double spare = (static_cast<double>(t->n) * square - side) / 2;
        ter.origin[0] = static_cast<float>(x0 - std::floor(((side - (x1 - x0)) / 2 + spare) / 5) * 5);
        ter.origin[1] = static_cast<float>(y0 - std::floor(((side - (y1 - y0)) / 2 + spare) / 5) * 5);
        const std::size_t N = t->n;
        high.assign(N * N, 0.f);
        ter.layers.assign(N * N, 0);

        // which tile each quarter of a tile belongs to; outside the map, the nearest one
        const double cell = tiles[0].size / 4, ext = static_cast<double>(N) * square;
        const int cx0 = static_cast<int>(std::floor((ter.origin[0] - x0) / cell)), cy0 = static_cast<int>(std::floor((ter.origin[1] - y0) / cell));
        const int cw = static_cast<int>(std::ceil(ext / cell)) + 2, ch = cw;
        std::vector<int> who(static_cast<std::size_t>(cw) * static_cast<std::size_t>(ch), -1);
        std::queue<std::pair<int, int>> q;
        for (std::size_t i = 0; i < tiles.size(); ++i) {
            const int a = static_cast<int>(std::lround((tiles[i].ox - x0) / cell)) - cx0, b = static_cast<int>(std::lround((tiles[i].oy - y0) / cell)) - cy0;
            for (int y = b; y < b + 4; ++y)
                for (int x = a; x < a + 4; ++x)
                    if (x >= 0 && y >= 0 && x < cw && y < ch) who[static_cast<std::size_t>(y * cw + x)] = static_cast<int>(i), q.push({x, y});
        }
        while (!q.empty()) {
            const auto [x, y] = q.front();
            q.pop();
            for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                const int u = x + dx, v = y + dy;
                if (u < 0 || v < 0 || u >= cw || v >= ch || who[static_cast<std::size_t>(v * cw + u)] >= 0) continue;
                who[static_cast<std::size_t>(v * cw + u)] = who[static_cast<std::size_t>(y * cw + x)];
                q.push({u, v});
            }
        }
        // what is painted on it
        struct Paint {
            std::vector<std::uint8_t> a;
            int w = 0, h = 0, layer = 0;
        };
        std::vector<std::vector<Paint>> paints(tiles.size());
        const std::size_t layers = (std::min)(global.ground_textures.size(), std::size_t(60));
        for (std::size_t i = 0; i < tiles.size(); ++i)
            for (std::size_t l = 1; l < layers; ++l) {
                Paint p;
                if (!editor::load_mask_a8(editor::ground_layer_mask_path(tiles[i].file, static_cast<int>(l)), p.a, p.w, p.h) || p.w < 2 || p.h < 2) continue;
                p.layer = static_cast<int>(l);
                paints[i].push_back(std::move(p));
            }
        for (std::size_t y = 0; y < N; ++y) {
            rep.part(0.05f, 0.12f, y, N);
            const double wy = ter.origin[1] + static_cast<double>(y) * square;
            for (std::size_t x = 0; x < N; ++x) {
                const double wx = ter.origin[0] + static_cast<double>(x) * square;
                const int a = static_cast<int>(std::floor((wx - x0) / cell + 1e-9)) - cx0, b = static_cast<int>(std::floor((wy - y0) / cell + 1e-9)) - cy0;
                const int k = who[static_cast<std::size_t>((std::clamp)(b, 0, ch - 1) * cw + (std::clamp)(a, 0, cw - 1))];
                const Tile& tl = tiles[static_cast<std::size_t>(k)];
                const double lx = wx - tl.ox, ly = wy - tl.oy;
                high[y * N + x] = static_cast<float>(tl.ground(lx, ly));
                if (lx < 0 || ly < 0 || lx > tl.size || ly > tl.size) continue;
                for (const auto& p : paints[static_cast<std::size_t>(k)]) { // (the pictures start at the tile's north)
                    const int u = (std::min)(p.w - 1, static_cast<int>(lx / tl.size * p.w)), v = (std::min)(p.h - 1, static_cast<int>((1 - ly / tl.size) * p.h));
                    if (v >= 0 && p.a[static_cast<std::size_t>(v) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(u)] > 127) ter.layers[y * N + x] = static_cast<std::uint8_t>(p.layer);
                }
            }
        }
    }
    // A street's face over the ground: the ground goes just under it, as OMSI cuts it out there.
    void cut_ground(const V3& a, const V3& b, const V3& c, bool open) {
        const V3 n = cross(b - a, c - a);
        const double l = length(n);
        if (l < 1e-6 || std::fabs(n.z) < 0.85 * l) return; // (not under a verge that runs down into it)
        const V3 m = (a + b + c) * (1.0 / 3);
        const double grow = square * 1.5 + 0.2;
        V3 e[3] = {a, b, c};
        for (auto& p : e) {
            const double d = (std::max)(flat(p, m), 1e-6);
            p.x += (p.x - m.x) / d * grow, p.y += (p.y - m.y) / d * grow;
        }
        const auto N = static_cast<int>(ter.size);
        const int ix0 = (std::max)(0, static_cast<int>(std::ceil(((std::min)({e[0].x, e[1].x, e[2].x}) - ter.origin[0]) / square))), ix1 = (std::min)(N - 1, static_cast<int>(std::floor(((std::max)({e[0].x, e[1].x, e[2].x}) - ter.origin[0]) / square)));
        const int iy0 = (std::max)(0, static_cast<int>(std::ceil(((std::min)({e[0].y, e[1].y, e[2].y}) - ter.origin[1]) / square))), iy1 = (std::min)(N - 1, static_cast<int>(std::floor(((std::max)({e[0].y, e[1].y, e[2].y}) - ter.origin[1]) / square)));
        const auto side = [](const V3& p, const V3& q, double x, double y) { return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x); };
        const double turn = side(e[0], e[1], e[2].x, e[2].y) < 0 ? -1 : 1;
        for (int y = iy0; y <= iy1; ++y)
            for (int x = ix0; x <= ix1; ++x) {
                const double wx = ter.origin[0] + x * square, wy = ter.origin[1] + y * square;
                if (side(e[0], e[1], wx, wy) * turn < 0 || side(e[1], e[2], wx, wy) * turn < 0 || side(e[2], e[0], wx, wy) * turn < 0) continue;
                const double z = a.z - (n.x * (wx - a.x) + n.y * (wy - a.y)) / n.z - 0.06;
                const std::size_t i = static_cast<std::size_t>(y) * ter.size + static_cast<std::size_t>(x);
                if (high[i] <= z) continue;
                if (high[i] - z < 4) high[i] = static_cast<float>(z);
                else if (open && side(a, b, wx, wy) * turn >= 0 && side(b, c, wx, wy) * turn >= 0 && side(c, a, wx, wy) * turn >= 0) ter.layers[i] = 255; // (a tunnel's mouth)
            }
    }
    static const char* ground_kind(const std::string& n) { // what its picture's name says it is
        if (has_any(n, {"str", "asph", "road", "beton", "concrete", "kopf", "pflaster", "cobble", "pav", "plaza", "hormig", "asfal", "calle"})) return "asfalto";
        if (has_any(n, {"sand", "arena", "beach", "strand", "playa"})) return "arena";
        if (has_any(n, {"dirt", "erde", "mud", "tierra", "schotter", "gravel", "kies", "acker", "soil", "ground", "rock", "fels"})) return "tierra";
        return "pasto";
    }
    void write_ground() {
        const auto [lo, hi] = std::minmax_element(high.begin(), high.end());
        const double base = std::floor(*lo) - 1, top = (std::max)(32.0, std::ceil(*hi - base) + 2);
        ter.origin[2] = static_cast<float>(base), ter.max_height = static_cast<float>(top);
        ter.heights.resize(high.size());
        for (std::size_t i = 0; i < high.size(); ++i) ter.heights[i] = static_cast<std::uint16_t>((std::clamp)((high[i] - base) / top * 65535.0 + 0.5, 0.0, 65535.0));
        // its materials: every picture of a kind has to be as big as the others
        constexpr int kSide = 1024;
        JsonValue mats = JsonValue::make_object();
        const auto shared = [&](const char* n, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
            const std::string f = std::string("art/terrains/") + n + ".png";
            const auto px = png_bytes(plain(kSide, kSide, r, g, b));
            zip->add(root + f, px.data(), px.size(), false);
            return path(f);
        };
        const std::string flat_n = shared("liso_nm", 128, 128, 255), rough = shared("liso_r", 225, 225, 225), ao = shared("liso_ao", 255, 255, 255), mid = shared("liso_gris", 128, 128, 128), deep = shared("liso_h", 128, 128, 128);
        const std::string set = name + "_suelo_texturas";
        mats.set(set, object({{"name", str(set)}, {"class", str("TerrainMaterialTextureSet")}, {"persistentId", str(bng::make_persistent_id())}, {"baseTexSize", list({kSide, kSide})}, {"detailTexSize", list({kSide, kSide})}, {"macroTexSize", list({kSide, kSide})}}));
        const std::size_t n = (std::clamp)(global.ground_textures.size(), std::size_t(1), std::size_t(60));
        for (std::size_t l = 0; l < n; ++l) {
            const auto* g = l < global.ground_textures.size() ? &global.ground_textures[l] : nullptr;
            std::string kind = "pasto", file;
            if (g) {
                kind = ground_kind(lower(path_utf8(g->diffuse.filename())));
                std::error_code ec;
                if (const auto own = g->diffuse.is_absolute() ? g->diffuse : opt.omsi_root / g->diffuse; fs::is_regular_file(own, ec)) file = path_utf8(own);
                else if (const auto f = gfx::dx12::resolve_texture_path_day(global.global_cfg_path, path_utf8(g->diffuse), opt.omsi_root)) file = path_utf8(*f);
            }
            Picture p;
            const bool may = !file.empty() && (opt.others || made_by_feditor(fs::u8path(file)));
            if (may) p = read_picture(fs::u8path(file));
            else if (g) rep.lost(tr_lit("Suelo"), path_utf8(g->diffuse.filename()), tr_lit("No es de Feditor: va uno liso parecido."));
            const double size = may && p.ok() && g ? tiles[0].size / (std::max)(1, g->main_rep) : 8;
            if (!p.ok()) p = plain_picture(kind);
            p = scaled(p, kSide, kSide);
            for (std::size_t i = 3; i < p.rgba.size(); i += 4) p.rgba[i] = 255;
            const std::string inner = "suelo_" + std::to_string(l) + "_" + kind;
            const std::string f = "art/terrains/" + inner + "_b.png";
            const auto px = png_bytes(p);
            zip->add(root + f, px.data(), px.size(), false);
            ter.material_names.push_back(inner);
            JsonValue m = object({{"name", str(name + "_" + inner)}, {"internalName", str(inner)}, {"class", str("TerrainMaterial")}, {"persistentId", str(bng::make_persistent_id())},
                                  {"groundmodelName", str(kind == "asfalto" ? "ASPHALT" : kind == "arena" ? "SAND" : kind == "tierra" ? "DIRT" : "GRASS")}, {"annotation", str(kind == "asfalto" ? "ASPHALT" : kind == "pasto" ? "GRASS" : "SAND")}});
            const auto tex = [&](const char* what, const std::string& b, const std::string& other) {
                m.set(std::string(what) + "BaseTex", str(b)), m.set(std::string(what) + "BaseTexSize", num(size));
                m.set(std::string(what) + "DetailTex", str(other)), m.set(std::string(what) + "DetailTexSize", num(2)), m.set(std::string(what) + "DetailStrength", list({0, 0}));
                m.set(std::string(what) + "MacroTex", str(other)), m.set(std::string(what) + "MacroTexSize", num(60)), m.set(std::string(what) + "MacroStrength", list({0, 0}));
            };
            tex("baseColor", path(f), mid), tex("normal", flat_n, flat_n), tex("roughness", rough, mid), tex("ao", ao, mid), tex("height", deep, mid);
            m.set("detailDistances", list({0, 0, 50, 100})), m.set("macroDistances", list({0, 10, 100, 1000})), m.set("detailDistAtten", list({0, 1})), m.set("macroDistAtten", list({0, 1}));
            mats.set(name + "_" + inner, m);
        }
        for (auto& l : ter.layers)
            if (l != 255 && l >= n) l = 0;
        const auto bytes = bng::write_ter(ter);
        zip->add(root + "terreno.ter", bytes.data(), bytes.size());
        JsonValue nm = JsonValue::make_array();
        for (const auto& s : ter.material_names) nm.push_back(str(s));
        const double cells = static_cast<double>(ter.size) * ter.size;
        zip->add(root + "terreno.terrain.json",
                 bng::json_write_pretty(object({{"binaryFormat", str("version(char), size(unsigned int), heightMap(heightMapSize * heightMapItemSize), layerMap(layerMapSize * layerMapItemSize), materialNames")},
                                                {"datafile", str(path("terreno.ter"))}, {"heightMapItemSize", num(2)}, {"heightMapSize", num(cells)}, {"layerMapItemSize", num(1)}, {"layerMapSize", num(cells)},
                                                {"materials", nm}, {"size", num(ter.size)}, {"version", num(9)}})) + "\n");
        zip->add(root + "art/terrains/main.materials.json", bng::json_write_pretty(mats) + "\n");
        group["Terreno"].push_back(object({{"class", str("TerrainBlock")}, {"name", str("theTerrain")}, {"position", list({ter.origin[0], ter.origin[1], ter.origin[2]})}, {"terrainFile", str(path("terreno.ter"))},
                                           {"materialTextureSet", str(set)}, {"maxHeight", num(ter.max_height)}, {"squareSize", num(ter.square_size)}, {"baseTexSize", num(1024)}, {"minimapImage", str("")}}));
    }

    // ---- models ----
    struct Shape {
        std::vector<Part> parts;
        V3 at; // of the map: what its corners are counted from
    };
    static void face_normals(Part& p) { // what lies flat is seen from above
        for (auto& t : p.t) {
            const auto v = [&](std::size_t i) { return V3{p.v[t[i]][0], p.v[t[i]][1], p.v[t[i]][2]}; };
            if (cross(v(1) - v(0), v(2) - v(0)).z < 0) std::swap(t[1], t[2]);
        }
    }
    static void put_ribbon(Part& p, const std::vector<V3>& line, double left, double right, double up, double tile) {
        const auto base = static_cast<std::uint32_t>(p.v.size());
        double s = 0;
        for (std::size_t i = 0; i < line.size(); ++i) {
            const V3 &a = line[i ? i - 1 : 0], &b = line[(std::min)(i + 1, line.size() - 1)];
            const double l = (std::max)(flat(a, b), 1e-6), rx = (b.y - a.y) / l, ry = -(b.x - a.x) / l;
            if (i) s += flat(line[i - 1], line[i]);
            for (const double d : {left, right}) {
                p.v.push_back({static_cast<float>(line[i].x + rx * d), static_cast<float>(line[i].y + ry * d), static_cast<float>(line[i].z + up)});
                p.n.push_back({0, 0, 1});
                p.uv.push_back({static_cast<float>((d - left) / tile), static_cast<float>(s / tile)});
            }
            if (!i) continue;
            const auto k = base + static_cast<std::uint32_t>(i - 1) * 2;
            p.t.push_back({k, k + 1, k + 2}), p.t.push_back({k + 1, k + 3, k + 2});
        }
    }
    void put_shape(const std::string& in_group, const std::string& n, const std::vector<Part>& parts, const V3& at, const bng::Mat3& turn, bool solid) {
        const std::string f = "art/shapes/" + n + ".dae";
        if (written.insert(f).second) zip->add(root + f, dae_text(n, parts));
        place(in_group, f, at, turn, solid);
    }
    void place(const std::string& in_group, const std::string& f, const V3& at, const bng::Mat3& turn, bool solid) {
        JsonValue o = object({{"class", str("TSStatic")}, {"position", list(at)}, {"shapeName", str(path(f))}, {"useInstanceRenderData", yes()}, {"collisionType", str(solid ? "Visible Mesh Final" : "None")}, {"decalType", str(solid ? "Visible Mesh Final" : "None")}});
        if (turn != bng::mat3_identity()) o.set("rotationMatrix", bng::json_rotation_matrix(turn));
        group[in_group].push_back(std::move(o));
    }

    // ---- streets ----
    void add_splines() {
        rep.stage(tr_lit("Las calles"), 0.13f);
        std::size_t done = 0, all = 0;
        for (const auto& t : tiles) all += t.d.splines.size();
        for (const auto& t : tiles) {
            const V3 mid{t.ox + t.size / 2, t.oy + t.size / 2, 0};
            std::map<std::string, Part> hard, soft; // by material
            for (const auto& s : t.d.splines) {
                rep.part(0.13f, 0.34f, done++, all);
                const auto def = spline::load_sli_shared(s.sli_path);
                if (!def) {
                    rep.lost(tr_lit("Calles"), path_utf8(s.sli_path.filename()), tr_lit("Falta el archivo."));
                    continue;
                }
                if (def->only_editor) continue;
                const bool own = opt.others || made_by_feditor(s.sli_path);
                spline::SplineDefinition plain_one;
                const spline::SplineDefinition* d = def.get();
                const bool cars = std::any_of(d->paths.begin(), d->paths.end(), [](const auto& p) { return p.typ == 0; });
                if (!own) { // as wide and as high as its own says one drives there, and nothing of its drawing
                    if (def->height_profiles.empty()) {
                        rep.lost(tr_lit("Calles"), path_utf8(s.sli_path.filename()), tr_lit("No es de Feditor y no se maneja sobre ella: queda afuera."));
                        continue;
                    }
                    rep.lost(tr_lit("Calles"), path_utf8(s.sli_path.filename()), tr_lit("No es de Feditor: va una lisa del mismo ancho."));
                    plain_one.sli_path = def->sli_path, plain_one.paths = def->paths, plain_one.height_profiles = def->height_profiles;
                    for (const auto& h : def->height_profiles) plain_one.profiles.push_back({{h.left, h.height, 0, 0.25f, 0}, {h.right, h.height, (h.right - h.left) / 4, 0.25f, 0}});
                    d = &plain_one;
                }
                const float r = std::fabs(s.radius);
                float piece = r > 0.01f ? (std::clamp)(std::sqrt(8.f * r * 0.02f), 0.7f, 20.f) : 40.f;
                if (s.start_grad != s.end_grad || s.delta_height != 0) piece = (std::min)(piece, 5.f);
                if (d->patchwork.valid) piece = 0;
                for (const auto& m : spline::build_spline_meshes(s, *d, opt.omsi_root, piece)) {
                    std::string file;
                    if (own && !m.texture_path.empty())
                        if (const auto f = gfx::dx12::resolve_texture_path_day(s.sli_path, path_utf8(m.texture_path), opt.omsi_root)) file = path_utf8(*f);
                    double up = 0, wide = 0;
                    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
                        const auto &a = m.vertices[m.indices[i]].position, &b = m.vertices[m.indices[i + 1]].position, &c = m.vertices[m.indices[i + 2]].position;
                        const double z = (static_cast<double>(b[0]) - a[0]) * (static_cast<double>(c[1]) - a[1]) - (static_cast<double>(b[1]) - a[1]) * (static_cast<double>(c[0]) - a[0]);
                        up += z, wide += std::fabs(z);
                    }
                    const bool lies = wide > 0.05 && std::fabs(up) > wide * 0.2;
                    const auto [mat, clear] = picture(file, m.alpha_mode != 0, "ASPHALT", cars ? "asfalto" : "vereda");
                    Part& p = (clear ? soft : hard)[mat];
                    p.material = mat;
                    const auto base = static_cast<std::uint32_t>(p.v.size());
                    for (const auto& v : m.vertices) {
                        p.v.push_back({static_cast<float>(v.position[0] + t.ox - mid.x), static_cast<float>(v.position[1] + t.oy - mid.y), v.position[2]});
                        p.n.push_back({v.normal[0], v.normal[1], v.normal[2]});
                        p.uv.push_back({v.uv[0], v.uv[1]});
                    }
                    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
                        std::array<std::uint32_t, 3> f{base + m.indices[i], base + m.indices[i + 1], base + m.indices[i + 2]};
                        if (lies ? up < 0 : false) std::swap(f[1], f[2]);
                        p.t.push_back(f);
                        if (!lies || clear) continue;
                        const auto v = [&](std::size_t k) { return V3{p.v[f[k]][0] + mid.x, p.v[f[k]][1] + mid.y, p.v[f[k]][2]}; };
                        cut_ground(v(0), v(1), v(2), s.terrain_align != 0);
                    }
                    if (lies && up < 0)
                        for (std::size_t i = base; i < p.n.size(); ++i) p.n[i] = {-p.n[i][0], -p.n[i][1], -p.n[i][2]};
                }
                ++n_roads;
            }
            const std::string stem = "calles_" + std::to_string(t.d.grid_x) + "_" + std::to_string(t.d.grid_y);
            const auto put = [&](std::map<std::string, Part>& of, const std::string& n, bool solid) {
                std::vector<Part> v;
                for (auto& [k, p] : of)
                    if (!p.t.empty()) v.push_back(std::move(p));
                if (!v.empty()) put_shape("Calles", n, v, mid, bng::mat3_identity(), solid);
            };
            put(hard, stem, true), put(soft, stem + "_dibujo", false);
        }
    }

    // ---- things ----
    struct Kind { // an object's file, made ready
        std::string dae;
        bool solid = false, ground = false, skip = false;
        std::vector<Part> parts;
    };
    std::map<fs::path, Kind> kinds;
    const Kind& kind_of(const fs::path& file, const sco::SceneryObject& sc) {
        const auto [it, fresh] = kinds.try_emplace(file);
        Kind& k = it->second;
        if (!fresh) return k;
        const std::string leaf = path_utf8(file.filename());
        k.ground = sc.surface || !sc.paths.empty();
        k.solid = k.ground || !sc.no_collision;
        if (sc.only_editor_mesh || sc.meshes.empty() || sc.special == sco::ScoSpecial::Busstop || sc.special == sco::ScoSpecial::EntryPoint || sc.special == sco::ScoSpecial::Carpark || sc.special == sco::ScoSpecial::HelpArrow) return k.skip = true, k;
        const bool own = opt.others || made_by_feditor(file);
        const Model m = read_model(sc, opt.omsi_root);
        if (m.unread) rep.lost(tr_lit("Objetos"), leaf, tr_lit("Una de sus mallas no se pudo leer."), m.unread);
        if (own && !m.locked)
            for (const auto& q : m.parts) {
                Part p = q.shape;
                p.material = picture(q.texture, q.alpha, k.ground ? "ASPHALT" : "", "gris").first;
                k.parts.push_back(std::move(p));
            }
        if (k.parts.empty()) { // something plain in its place
            if (m.parts.empty() && !m.locked) return k.skip = true, k;
            rep.lost(tr_lit("Objetos"), leaf, m.locked ? tr_lit("Está protegido: va algo simple del mismo tamaño o parecido.") : tr_lit("No es de Feditor: va algo simple del mismo tamaño."));
            if (!sc.paths.empty()) { // a crossing: where one drives
                Part p;
                p.material = picture({}, false, "ASPHALT", "asfalto").first;
                for (const auto& w : sc.paths) {
                    const auto s = sco::sco_path_to_spline_inst(w);
                    std::vector<V3> v;
                    const int n = (std::max)(1, static_cast<int>(std::ceil(s.length / 2)));
                    for (int i = 0; i <= n; ++i) {
                        const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n));
                        v.push_back({e.x, e.y, e.z});
                    }
                    const double half = w.type == 0 ? (std::max)(1.9, w.width / 2.0 + 0.4) : (std::max)(0.8, w.width / 2.0);
                    put_ribbon(p, v, -half, half, 0, 4);
                }
                face_normals(p);
                k.parts.push_back(std::move(p));
            } else {
                Part p = box_of(m.lo, m.hi);
                p.material = picture({}, false, k.ground ? "ASPHALT" : "", k.ground ? "asfalto" : "gris").first;
                k.parts.push_back(std::move(p));
            }
        }
        const std::string n = own_name("o_" + path_utf8(file.stem()));
        k.dae = "art/shapes/" + n + ".dae";
        zip->add(root + k.dae, dae_text(n, k.parts));
        if (!k.ground) k.parts.clear();
        return k;
    }
    static Part box_of(V3 lo, V3 hi) {
        for (auto [a, b] : {std::pair{&lo.x, &hi.x}, {&lo.y, &hi.y}, {&lo.z, &hi.z}})
            if (*b - *a < 0.05) *a -= 0.03, *b += 0.03;
        Part p;
        const V3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}, {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
        static constexpr int f[6][4] = {{0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}, {4, 5, 6, 7}, {3, 2, 1, 0}};
        for (const auto& q : f) {
            const auto b = static_cast<std::uint32_t>(p.v.size());
            V3 n = cross(c[q[1]] - c[q[0]], c[q[2]] - c[q[0]]);
            n = n * (1 / length(n));
            const float u = static_cast<float>(length(c[q[1]] - c[q[0]]) / 4), v = static_cast<float>(length(c[q[3]] - c[q[0]]) / 4);
            const float uv[4][2] = {{0, v}, {u, v}, {u, 0}, {0, 0}};
            for (int i = 0; i < 4; ++i) {
                p.v.push_back({static_cast<float>(c[q[i]].x), static_cast<float>(c[q[i]].y), static_cast<float>(c[q[i]].z)});
                p.n.push_back({static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)});
                p.uv.push_back({uv[i][0], uv[i][1]});
            }
            p.t.push_back({b, b + 1, b + 2}), p.t.push_back({b, b + 2, b + 3});
        }
        return p;
    }
    // ---- traffic lights ----
    Signals signals;
    std::unordered_map<std::int32_t, int> lit;          // a crossing's number -> its group
    std::unordered_map<std::int32_t, const sco::SceneryObject*> lit_sco;
    std::unordered_map<std::int32_t, std::int32_t> host; // what is linked to another thing -> that one
    std::map<fs::path, std::string> lens;                // of a head's .sco: the model of its lenses; "" it has none
    std::set<std::int32_t> trains; // level crossings
    int n_heads = 0;
    void find_signals() {
        if (!opt.traffic) return;
        for (const auto& t : tiles) {
            for (const auto& o : t.d.objects)
                if (o.varparent_id) host[o.id] = o.varparent_id;
            for (const auto& o : t.d.attachments)
                if (o.varparent_id) host[o.child_id] = o.varparent_id;
            for (const auto& o : t.d.spline_attachments)
                if (o.varparent_id) host[o.instance_id] = o.varparent_id;
        }
        struct Start { // where vehicles wait: from there one way or several go on
            V3 at, dir;
            std::vector<std::pair<double, const LitWay*>> ways; // how much each turns
        };
        const auto ways = lit_ways(tiles);
        for (std::size_t i = 0; i < ways.size();) {
            const auto* o = ways[i].crossing;
            std::size_t e = i;
            while (e < ways.size() && ways[e].crossing == o) ++e;
            const auto* sc = sco::load_sco(o->sco_path);
            const auto& g = *sc->traffic_lights_group;
            if (waits_for_a_train(g) || has_any(lower(path_utf8(o->sco_path.filename())), {"_bue", "bue_", "schranke", "uebergang"})) {
                trains.insert(o->id);
                rep.lost(tr_lit("Semáforos"), path_utf8(o->sco_path.filename()), tr_lit("Es un paso a nivel: se prende cuando viene un tren, y en BeamNG no hay. Queda abierto."));
                i = e;
                continue;
            }
            if (!g.stops.empty()) rep.lost(tr_lit("Semáforos"), path_utf8(o->sco_path.filename()), tr_lit("Espera pedidos (un botón, un bus): en BeamNG sigue siempre el mismo ciclo."));
            const int no = static_cast<int>(signals.groups.size());
            lit[o->id] = no, lit_sco[o->id] = sc;
            signals.groups.push_back(group_of(g));
            std::vector<Start> starts;
            for (; i < e; ++i) {
                const auto& l = ways[i].line;
                const double in = heading(l[0], l[1]), turn = std::fabs(wrap(heading(l[l.size() - 2], l.back()) - in));
                auto s = std::find_if(starts.begin(), starts.end(), [&](const Start& q) { return length(q.at - l[0]) < 0.7 && std::fabs(wrap(heading({0, 0, 0}, q.dir) - in)) < 30; });
                if (s == starts.end()) starts.push_back({l[0], (l[1] - l[0]) * (1 / (std::max)(flat(l[0], l[1]), 1e-6)), {}}), s = starts.end() - 1;
                s->ways.push_back({turn, &ways[i]});
            }
            int k = 0;
            const auto point = [&](const V3& at, V3 dir, int light) {
                dir.z = 0;
                SignalPoint p;
                p.group = "cruce_" + std::to_string(no + 1), p.name = "semaforo_" + std::to_string(no + 1) + "_" + std::to_string(++k);
                p.pos = at, p.dir = dir, p.seq = no, p.light = light;
                signals.points.push_back(std::move(p));
            };
            for (auto& s : starts) {
                std::stable_sort(s.ways.begin(), s.ways.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                std::set<int> had{s.ways[0].second->light};
                point(s.at, s.dir, s.ways[0].second->light);
                for (const auto& [turn, w] : s.ways) { // those that turn with a light of their own: where they have parted
                    if (!had.insert(w->light).second) continue;
                    std::size_t q = 0;
                    while (q + 2 < w->line.size() && flat(w->line[0], w->line[q]) < 3) ++q;
                    point(w->line[q], (w->line[q + 1] - w->line[q]) * (1 / (std::max)(flat(w->line[q], w->line[q + 1]), 1e-6)), w->light);
                }
            }
        }
    }
    void put_lenses(const fs::path& file, const sco::SceneryObject& sc, const V3& at, const bng::Mat3& turn, std::int32_t of, const std::vector<std::string>& text) {
        if (!of || !opt.traffic || sc.special != sco::ScoSpecial::TrafficLight) return;
        for (int i = 0; i < 64 && !lit.count(of); ++i) {
            const auto h = host.find(of);
            if (h == host.end()) break;
            of = h->second;
        }
        if (trains.count(of)) return; // (said already)
        if (!lit.count(of)) return rep.lost(tr_lit("Semáforos"), path_utf8(file.filename()), tr_lit("Falta su cruce, o no tiene autos que esperen la luz: queda apagado."));
        const auto& g = *lit_sco[of]->traffic_lights_group;
        int light = text.empty() ? 0 : std::atoi(text[0].c_str());
        for (std::size_t i = 0; i < g.lights.size() && !text.empty(); ++i) // (its name or its number)
            if (!text[0].empty() && lower(g.lights[i].name) == lower(text[0])) light = static_cast<int>(i);
        light = (std::clamp)(light, 0, static_cast<int>(g.lights.size()) - 1);
        const SignalPoint* best = nullptr;
        for (const auto& p : signals.points)
            if (p.seq == lit[of] && p.light == light && (!best || flat(p.pos, at) < flat(best->pos, at))) best = &p;
        const std::string leaf = path_utf8(file.filename());
        if (!best) return rep.lost(tr_lit("Semáforos"), leaf, tr_lit("Es para peatones, tranvías o buses: queda apagado, BeamNG sólo maneja los de los autos."));
        const auto lamps = lamps_of(sc);
        const auto [it, now] = lens.try_emplace(file);
        if (now && !lamps.empty()) {
            std::vector<Part> parts;
            for (const auto& l : lamps) {
                Part d = lamp_disc(l);
                const auto same = std::find_if(parts.begin(), parts.end(), [&](const Part& q) { return q.material == d.material; });
                if (same == parts.end()) {
                    parts.push_back(std::move(d));
                    continue;
                }
                const auto base = static_cast<std::uint32_t>(same->v.size());
                same->v.insert(same->v.end(), d.v.begin(), d.v.end()), same->n.insert(same->n.end(), d.n.begin(), d.n.end()), same->uv.insert(same->uv.end(), d.uv.begin(), d.uv.end());
                for (const auto& t : d.t) same->t.push_back({t[0] + base, t[1] + base, t[2] + base});
            }
            const std::string n = own_name("luz_" + path_utf8(file.stem()));
            it->second = "art/shapes/" + n + ".dae";
            zip->add(root + it->second, dae_text(n, parts));
            lens_materials();
        }
        if (it->second.empty()) return rep.lost(tr_lit("Semáforos"), leaf, tr_lit("No se encontró dónde están sus luces: queda apagado."));
        place("Semaforos", it->second, at, turn, false);
        auto& o = group["Semaforos"].back();
        o.set("signalInstance", str(best->name)), o.set("feditorLamps", str(lamps_text(lamps)));
        for (const char* c : {"instanceColor", "instanceColor1", "instanceColor2"}) o.set(c, list({0, 0, 0, 1}));
        ++n_heads;
    }
    // The game hands a light's three colours to what is linked to it as its first, second and third paint: a picture of one
    // colour says which of them each lens takes.
    void lens_materials() {
        if (!written.insert("lenses").second) return;
        static constexpr struct {
            const char* name;
            int paint;
            double r, g, b;
        } k[] = {{"semaforo_rojo", 0, 1, 0.12, 0.08}, {"semaforo_amarillo", 1, 1, 0.72, 0.08}, {"semaforo_verde", 2, 0.1, 1, 0.55}};
        const auto save = [&](const std::string& n, const Picture& p) {
            const auto b = png_bytes(p);
            zip->add(root + "art/textures/" + n, b.data(), b.size(), false);
        };
        save("semaforo_b.color.png", plain(16, 16, 255, 255, 255));
        for (const auto& q : k) {
            const std::string pic = std::string(q.name) + "_p.color.png";
            save(pic, plain(16, 16, q.paint == 0 ? 255 : 0, q.paint == 1 ? 255 : 0, q.paint == 2 ? 255 : 0));
            JsonValue st = JsonValue::make_array();
            st.push_back(object({{"baseColorMap", str(path("art/textures/semaforo_b.color.png"))}, {"baseColorFactor", list({q.r, q.g, q.b, 1})}, {"colorPaletteMap", str(path("art/textures/" + pic))}, {"colorPaletteMapUseUV", num(0)}, {"instanceDiffuse", yes()}, {"roughnessFactor", num(0.4)}, {"metallicFactor", num(0)}}));
            for (int i = 0; i < 3; ++i) st.push_back(JsonValue::make_object());
            materials.set(q.name, object({{"name", str(q.name)}, {"mapTo", str(q.name)}, {"class", str("Material")}, {"persistentId", str(bng::make_persistent_id())}, {"Stages", st}, {"activeLayers", num(1)}, {"version", num(1.5)}, {"doubleSided", yes()}, {"materialTag0", str("feditor")}}));
        }
    }
    void write_lights() {
        if (signals.points.empty()) return;
        const auto [s, own] = write_signals(signals);
        zip->add(root + "signals.json", s);
        if (!own.empty()) zip->add(root + "signalControllerDefinitions.json", own);
        std::set<int> g;
        for (const auto& p : signals.points) g.insert(p.seq);
        char b[300];
        std::snprintf(b, sizeof(b), tr_lit("Semáforos: %d cruces, %d puntos donde para el tránsito, %d semáforos que se ven encendidos."), static_cast<int>(g.size()), static_cast<int>(signals.points.size()), n_heads);
        rep.note(b);
    }

    void put_object(const fs::path& file, const V3& at, double yaw, double pitch, double bank, double tree_h, double tree_a, const std::string& tree_tex, std::int32_t linked = 0, const std::vector<std::string>& text = {}) {
        const auto* sc = sco::load_sco(file);
        if (!sc) {
            rep.lost(tr_lit("Objetos"), path_utf8(file.filename()), tr_lit("Falta el archivo."));
            return;
        }
        if (sc->special == sco::ScoSpecial::Busstop) { // only the place is known: a post that shows it
            Part pole = box_of({-0.04, -0.04, 0}, {0.04, 0.04, 2.7}), plate = box_of({-0.25, -0.06, 2.1}, {0.25, 0.06, 2.7});
            pole.material = picture({}, false, "", "gris").first, plate.material = picture({}, false, "", "parada").first;
            put_shape("Paradas", "feditor_parada", {pole, plate}, at, bng::editor_euler_to_mat3(static_cast<float>(yaw), 0, 0), false);
            papers.stops.push_back({text.empty() ? std::string() : text[0], at.x, at.y, at.z});
            return;
        }
        if (tree_h > 0 || sc->tree.valid) {
            if (opt.trees) put_tree(file, *sc, at, yaw, tree_h > 0 ? tree_h : sc->tree.height, tree_h > 0 ? tree_a : sc->tree.ratio, tree_tex.empty() ? sc->tree.texture : tree_tex);
            return;
        }
        if (!opt.objects && sc->paths.empty() && !sc->surface) return;
        const auto turn = bng::editor_euler_to_mat3(static_cast<float>(yaw), static_cast<float>(pitch), static_cast<float>(bank));
        for (const auto& l : sc->maplights) { // (the game draws every one of them all the time: not too many)
            if (n_lights >= kLights) {
                rep.lost(tr_lit("Luces"), {}, tr_lit("BeamNG no aguanta tantas: quedan las primeras."));
                break;
            }
            const auto& q = l.position;
            const V3 p{at.x + turn[0] * q.x + turn[1] * q.y + turn[2] * q.z, at.y + turn[3] * q.x + turn[4] * q.y + turn[5] * q.z, at.z + turn[6] * q.x + turn[7] * q.y + turn[8] * q.z};
            group["Luces"].push_back(object({{"class", str("PointLight")}, {"name", str("luz_" + std::to_string(++n_lights))}, {"position", list(p)}, {"radius", num((std::clamp)(l.radius * 3.0, 3.0, 30.0))}, {"color", list({l.color.x, l.color.y, l.color.z, 1})}, {"brightness", num(0.1)}, {"castShadows", yes(false)}, {"isEnabled", yes()}}));
        }
        put_lenses(file, *sc, at, turn, linked, text);
        const Kind& k = kind_of(file, *sc);
        if (k.skip) return;
        place(k.ground ? "Cruces" : "Objetos", k.dae, at, turn, k.solid);
        ++n_things;
        if (k.ground)
            for (const auto& p : k.parts)
                for (const auto& t : p.t) {
                    const auto v = [&](std::size_t i) {
                        const auto& q = p.v[t[i]];
                        return V3{turn[0] * q[0] + turn[1] * q[1] + turn[2] * q[2] + at.x, turn[3] * q[0] + turn[4] * q[1] + turn[5] * q[2] + at.y, turn[6] * q[0] + turn[7] * q[1] + turn[8] * q[2] + at.z};
                    };
                    cut_ground(v(0), v(1), v(2), false);
                }
    }
    void add_objects() {
        rep.stage(tr_lit("Los objetos"), 0.35f);
        std::size_t done = 0, all = 0;
        for (const auto& t : tiles) all += t.d.objects.size() + t.d.spline_attachments.size();
        for (const auto& t : tiles) {
            for (const auto& o : t.d.objects) {
                rep.part(0.35f, 0.75f, done++, all);
                put_object(o.sco_path, t.place(o), o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z, o.obj_type == 4 ? o.tree_height : 0, o.tree_aspect, o.tree_texture, o.varparent_id, o.strings);
            }
            for (const auto& a : t.d.spline_attachments) { // lamps, posts and trees along a street
                rep.part(0.35f, 0.75f, done++, all);
                if (a.spline_index < 0 || static_cast<std::size_t>(a.spline_index) >= t.d.splines.size()) continue;
                const auto& host = t.d.splines[static_cast<std::size_t>(a.spline_index)];
                for (const auto& hit : map::enumerate_spline_attachment_along_chain(a, host, t.d.splines)) {
                    const auto s = std::find_if(t.d.splines.begin(), t.d.splines.end(), [&](const auto& q) { return q.id == hit.spline_id; });
                    if (s == t.d.splines.end()) continue;
                    const auto p = map::compute_spline_attachment_pose(*s, a, hit.along, std::nullopt, a.tangential);
                    put_object(a.sco_path, {p.x + t.ox, p.y + t.oy, p.z}, p.yaw_deg, p.pitch_deg, p.bank_deg, 0, 0, {}, a.varparent_id, a.object_text_lines);
                }
            }
            std::unordered_map<std::int32_t, const map::MapObjectInst*> by;
            for (const auto& o : t.d.objects) by[o.id] = &o;
            for (const auto& a : t.d.attachments) { // what hangs on another thing
                const auto it = by.find(a.parent_id);
                const auto p = it == by.end() ? std::nullopt : map::compute_attach_obj_pose(a, *it->second);
                if (!p) {
                    rep.lost(tr_lit("Objetos"), path_utf8(a.sco_path.filename()), tr_lit("Va enganchado a algo que no está en su tile: queda afuera."));
                    continue;
                }
                const double base = t.place(*it->second).z - it->second->position.z; // (its parent counts from the ground or from the sea)
                put_object(a.sco_path, {t.ox + p->x, t.oy + p->y, base + p->z}, p->yaw_deg, p->pitch_deg, p->bank_deg, 0, 0, {}, a.varparent_id, a.object_text_lines);
            }
        }
    }

    // ---- trees ----
    JsonValue tree_kinds = JsonValue::make_object();
    std::map<std::string, std::string> tree_lines, tree_of;
    void put_tree(const fs::path& file, const sco::SceneryObject& sc, const V3& at, double yaw, double h, double aspect, const std::string& texture) {
        if (!(h > 0.1)) h = 10;
        if (!(aspect > 0.05)) aspect = 0.8;
        std::string pic;
        if (const auto f = gfx::dx12::resolve_texture_path_day(file, texture, opt.omsi_root)) pic = path_utf8(*f);
        const bool may = !pic.empty() && (opt.others || made_by_feditor(fs::u8path(pic)));
        const std::string low = lower(path_utf8(file.filename()) + " " + texture);
        const bool fir = has_any(low, {"fir", "pine", "spruce", "tanne", "kiefer", "fichte", "conif", "pino"});
        if (!may) rep.lost(tr_lit("Árboles"), texture.empty() ? path_utf8(sc.sco_path.filename()) : texture, tr_lit("No es de Feditor: va un árbol dibujado por Feditor, del mismo alto."));
        const int wide = static_cast<int>(std::lround(aspect * 20)); // (in twentieths)
        const std::string key = (may ? lower(pic) : fir ? "*fir" : "*leaf") + "|" + std::to_string(wide);
        auto& n = tree_of[key];
        if (n.empty()) {
            n = own_name("arbol_" + (may ? path_utf8(fs::u8path(pic).stem()) : std::string(fir ? "pino" : "hoja")));
            std::string mat;
            if (may) mat = picture(pic, true, "", "pasto").first;
            else {
                const std::string k = fir ? "*fir" : "*leaf";
                auto& r = made[{k, true}];
                if (r.first.empty()) {
                    r = {own_name(name + (fir ? "_pino" : "_hoja")), true};
                    const auto b = png_bytes(drawn_tree(fir));
                    zip->add(root + "art/textures/" + r.first + ".png", b.data(), b.size(), false);
                    add_material(r.first, path("art/textures/" + r.first + ".png"), true, "");
                }
                mat = r.first;
            }
            // 10 m high, two of them across each other
            Part p;
            p.material = mat;
            const auto w = static_cast<float>(wide / 20.0 * 5);
            for (int q = 0; q < 2; ++q) {
                const auto b = static_cast<std::uint32_t>(p.v.size());
                const float c[4][4] = {{-w, 0, 0, 1}, {w, 0, 1, 1}, {w, 10, 1, 0}, {-w, 10, 0, 0}};
                for (const auto& k : c) {
                    p.v.push_back({q ? 0.f : k[0], q ? k[0] : 0.f, k[1]});
                    p.n.push_back({0, 0, 1}); // (lit as the ground is: no side of it goes dark)
                    p.uv.push_back({k[2], k[3]});
                }
                p.t.push_back({b, b + 1, b + 2}), p.t.push_back({b, b + 2, b + 3});
            }
            zip->add(root + "art/shapes/" + n + ".dae", dae_text(n, {p}));
            tree_kinds.set(n, object({{"name", str(n)}, {"internalName", str(n)}, {"class", str("TSForestItemData")}, {"persistentId", str(bng::make_persistent_id())}, {"shapeFile", str(path("art/shapes/" + n + ".dae"))}, {"radius", num(0.4)}, {"windScale", num(0)}}));
        }
        const auto turn = bng::editor_euler_to_mat3(static_cast<float>(yaw), 0, 0);
        tree_lines[n] += bng::json_write_compact(object({{"ctxid", num(0)}, {"pos", list(at)}, {"rotationMatrix", bng::json_rotation_matrix(turn)}, {"scale", num(h / 10)}, {"type", str(n)}})) + "\n";
        ++n_trees;
    }

    // ---- water: a tile's sheet each; those of one height side by side made one ----
    void add_water() {
        struct Sheet {
            double x0, y0, x1, y1, z;
        };
        std::vector<Sheet> of;
        for (const auto& t : tiles) {
            std::ifstream f(fs::path(t.file).concat(".water"), std::ios::binary);
            std::int32_t v = 0;
            float h[4]{};
            f.read(reinterpret_cast<char*>(&v), 4), f.read(reinterpret_cast<char*>(h), 16);
            if (!f || v != 1 || !std::isfinite(h[0] + h[1] + h[2] + h[3])) continue;
            const auto [lo, hi] = std::minmax_element(h, h + 4);
            if (*hi - *lo > 0.3f) rep.lost(tr_lit("Agua"), path_utf8(t.file.filename()), tr_lit("Su agua está inclinada: en BeamNG queda plana, a media altura."));
            const double z = (static_cast<double>(h[0]) + h[1] + h[2] + h[3]) / 4;
            if (!t.h.empty() && *std::min_element(t.h.begin(), t.h.end()) >= z) continue; // (all of it under the ground)
            of.push_back({t.ox, t.oy, t.ox + t.size, t.oy + t.size, z});
        }
        const auto same = [](double a, double b) { return std::fabs(a - b) < 0.05; };
        for (const bool across : {true, false}) // rows first, then rows on each other
            for (std::size_t i = 0; i < of.size(); ++i)
                for (std::size_t j = 0; j < of.size();) {
                    Sheet &a = of[i], &b = of[j];
                    const bool joins = i != j && same(a.z, b.z) && (across ? same(a.x1, b.x0) && same(a.y0, b.y0) && same(a.y1, b.y1) : same(a.y1, b.y0) && same(a.x0, b.x0) && same(a.x1, b.x1));
                    if (!joins) {
                        ++j;
                        continue;
                    }
                    (across ? a.x1 : a.y1) = across ? b.x1 : b.y1;
                    of.erase(of.begin() + static_cast<std::ptrdiff_t>(j));
                    if (j < i) --i;
                    j = 0;
                }
        for (const auto& w : of) {
            // (its pictures are named, not copied: the game has them)
            JsonValue o = object({{"class", str("WaterBlock")}, {"name", str("agua_" + std::to_string(++n_water))}, {"position", list({(w.x0 + w.x1) / 2, (w.y0 + w.y1) / 2, w.z})}, {"scale", list({w.x1 - w.x0, w.y1 - w.y0, 40})}, {"baseColor", list({44, 74, 60, 255})}, {"underwaterColor", list({52, 78, 58, 240})},
                                  {"clarity", num(0.12)}, {"depthGradientMax", num(30)}, {"depthGradientTex", str("/assets/materials/tileable/water/depthcolor_ramp/depthcolor_ramp_b.png")}, {"foamTex", str("/assets/materials/tileable/water/water_effects/foam2_b.color.dds")},
                                  {"rippleTex", str("/assets/materials/tileable/water/water_effects/ripple_nm.normal.dds")}, {"overallRippleMagnitude", num(0.6)}, {"overallWaveMagnitude", num(0)}, {"fullReflect", yes(false)}, {"gridSize", num(5)}, {"gridElementSize", num(5)}, {"reflectivity", num(0.8)}, {"waterFogDensity", num(1)}, {"waterFogDensityOffset", num(0.1)}});
            JsonValue r = JsonValue::make_array();
            r.push_back(object({{"rippleDir", list({0, 1})}, {"rippleMagnitude", num(0.8)}, {"rippleSpeed", num(0.03)}, {"rippleTexScale", list({12, 12})}}));
            r.push_back(object({{"rippleDir", list({0.7, -0.7})}, {"rippleMagnitude", num(1)}, {"rippleSpeed", num(0.02)}, {"rippleTexScale", list({5, 5})}}));
            o.set("Ripples (texture animation)", r);
            group["Agua"].push_back(std::move(o));
        }
    }
    int n_water = 0;

    // ---- the ways its traffic follows ----
    void add_lanes() {
        if (!opt.traffic) return;
        rep.stage(tr_lit("Los caminos del tránsito"), 0.78f);
        const auto lanes = join_lanes(car_lanes(tiles, false));
        if (lanes.empty()) return;
        const std::string mat = name + "_invisible";
        const auto b = png_bytes(plain(16, 16, 0, 0, 0, 0));
        zip->add(root + "art/textures/" + mat + ".png", b.data(), b.size(), false);
        add_material(mat, path("art/textures/" + mat + ".png"), true, "", true);
        int no = 0;
        for (const auto& l : lanes) {
            JsonValue nodes = JsonValue::make_array();
            for (const auto& p : l.line) nodes.push_back(list({p.x, p.y, p.z, l.width}));
            group["Transito"].push_back(object({{"class", str("DecalRoad")}, {"name", str("via_" + std::to_string(++no))}, {"position", list(l.line.front())}, {"material", str(mat)}, {"nodes", nodes}, {"improvedSpline", yes()}, {"overObjects", yes()},
                                                {"drivability", num(1)}, {"autoLanes", yes(false)}, {"oneWay", yes(!l.both)}, {"lanesLeft", num(l.both ? 1 : 0)}, {"lanesRight", num(1)}, {"renderPriority", num(10)}, {"textureLength", num(10)}, {"breakAngle", num(3)},
                                                {"distanceFade", list({0, 0})}, {"startEndFade", list({0, 0})}}));
        }
        n_lanes = no;
    }

    // ---- where one starts ----
    std::vector<std::pair<std::string, std::string>> spawns; // object, title
    void add_spawns() {
        std::unordered_map<std::int32_t, std::pair<const Tile*, const map::MapObjectInst*>> by;
        for (const auto& t : tiles)
            for (const auto& o : t.d.objects) by[o.id] = {&t, &o};
        const auto put = [&](const std::string& title, V3 p, double h) {
            const std::string n = "spawn_" + std::to_string(spawns.size() + 1);
            p.z += 0.4;
            group["PlayerDropPoints"].push_back(object({{"class", str("SpawnSphere")}, {"name", str(n)}, {"position", list(p)}, {"rotationMatrix", bng::json_rotation_matrix(bng::editor_euler_to_mat3(static_cast<float>(h + 180), 0, 0))}, // (a vehicle looks along the sphere's -y)
                                                        {"dataBlock", str("SpawnSphereMarker")}, {"radius", num(1)}, {"sphereWeight", num(1)}, {"indoorWeight", num(1)}, {"outdoorWeight", num(1)}, {"homingCount", num(0)}, {"lockCount", num(0)}, {"feditorName", str(title)}}));
            spawns.push_back({n, title});
        };
        for (const auto& e : global.entrypoints) {
            if (const auto it = by.find(e.id); it != by.end()) {
                put(e.name, it->second.first->place(*it->second.second), it->second.second->rotation_deg.x);
                continue;
            }
            if (e.category < 0 || static_cast<std::size_t>(e.category) >= global.tiles.size()) continue;
            const auto& ref = global.tiles[static_cast<std::size_t>(e.category)];
            const auto t = std::find_if(tiles.begin(), tiles.end(), [&](const Tile& q) { return q.d.grid_x == ref.grid_x && q.d.grid_y == ref.grid_y; });
            if (t != tiles.end()) put(e.name, {t->ox + e.position_local.x, t->oy + e.position_local.y, e.position_local.z}, 2 * std::atan2(e.rotation_quat.y, e.rotation_quat.w) * 180 / kPi);
        }
        if (spawns.empty()) { // none: on the first street, or in the map's middle
            const auto lanes = car_lanes(tiles, false);
            if (!lanes.empty()) put(tr_lit("Inicio"), lanes[0].line[0], heading(lanes[0].line[0], lanes[0].line[1]));
            else {
                const auto& t = tiles[tiles.size() / 2];
                put(tr_lit("Inicio"), {t.ox + t.size / 2, t.oy + t.size / 2, t.ground(t.size / 2, t.size / 2)}, 0);
            }
            rep.note(tr_lit("El mapa no tiene puntos de entrada: se puso uno."));
        }
    }

    // ---- the files that say what there is ----
    void write_scene() {
        rep.stage(tr_lit("Guardando el nivel"), 0.9f);
        group["Cielo"].push_back(object({{"class", str("LevelInfo")}, {"name", str("theLevelInfo")}, {"position", list({0, 0, 0})}, {"canvasClearColor", list({0, 0, 0, 1})}, {"visibleDistance", num(4000)}, {"nearClip", num(0.1)}, {"fogDensity", num(0.0001)}, {"fogAtmosphereHeight", num(1000)}, {"gravity", num(-9.81)}}));
        group["Cielo"].push_back(object({{"class", str("TimeOfDay")}, {"name", str("tod")}, {"position", list({0, 0, 0})}, {"axisTilt", num(23.44)}, {"dayLength", num(1800)}, {"startTime", num(0.15)}, {"time", num(0.15)}, {"play", yes(false)}, {"dayScale", num(1)}, {"nightScale", num(2)}}));
        group["Cielo"].push_back(object({{"class", str("ScatterSky")}, {"name", str("sunsky")}, {"position", list({0, 0, 0})}, {"castShadows", yes()}, {"shadowDistance", num(1600)}, {"brightness", num(1)}, {"skyBrightness", num(40)}, {"exposure", num(0.9)}, {"texSize", num(1024)}}));
        const auto line = [](JsonValue o, const std::string& parent) {
            JsonValue r = object({{"class", o.get("class")}});
            if (!o.get("name").is_null()) r.set("name", o.get("name"));
            r.set("persistentId", str(bng::make_persistent_id()));
            if (!parent.empty()) r.set("__parent", str(parent));
            for (auto& [k, v] : o.members()) r.set(k, v);
            return bng::json_write_compact(r) + "\n";
        };
        if (!tree_lines.empty()) {
            group["Arboles"].push_back(object({{"class", str("Forest")}, {"name", str("theForest")}, {"position", list({0, 0, 0})}, {"lodReflectScalar", num(0.5)}}));
            for (const auto& [n, t] : tree_lines) zip->add(root + "forest/" + n + ".forest4.json", t);
            zip->add(root + "art/forest/managedItemData.json", bng::json_write_pretty(tree_kinds) + "\n");
        }
        zip->add(root + "main/items.level.json", line(object({{"class", str("SimGroup")}, {"name", str("MissionGroup")}, {"enabled", str("1")}}), ""));
        std::string groups;
        for (const auto& [g, of] : group) {
            groups += line(object({{"class", str("SimGroup")}, {"name", str(g)}}), "MissionGroup");
            std::string t;
            for (const auto& o : of) t += line(o, g);
            zip->add(root + "main/MissionGroup/" + g + "/items.level.json", t);
        }
        zip->add(root + "main/MissionGroup/items.level.json", groups);
        zip->add(root + "art/main.materials.json", bng::json_write_pretty(materials) + "\n");

        JsonValue sp = JsonValue::make_array();
        for (const auto& [n, t] : spawns) sp.push_back(object({{"objectname", str(n)}, {"translationId", str(t.empty() ? n : t)}, {"preview", str("")}}));
        std::string title = opt.title.empty() ? (global.friendly_name.empty() ? global.name : global.friendly_name) : opt.title;
        if (title.empty()) title = name;
        JsonValue info = object({{"title", str(title)}, {"description", str(tr_lit("Mapa de OMSI 2 convertido con Feditor. Los derechos del mapa son de su autor."))}, {"authors", str(opt.author)}, {"size", list({std::round(x1 - x0), std::round(y1 - y0)})}, {"biome", str("")},
                                 {"previews", JsonValue::make_array()}, {"defaultSpawnPointName", str(spawns.front().first)}, {"spawnPoints", sp}, {"roadRules", object({{"rightHandDrive", yes(false)}, {"turnOnRed", yes(false)}})}, {"supportsTraffic", yes(n_lanes > 0)}, {"supportsTimeOfDay", yes()}});
        zip->add(root + "LEEME.txt", "\xEF\xBB\xBF" + export_papers::readme(title));
        zip->add(root + "info.json", bng::json_write_pretty(info) + "\n");
        zip->add(root + "main.level.json", bng::json_write_pretty(object({{"header", object({{"name", str(name)}, {"version", num(1)}})}})) + "\n");
    }

    void run() {
        name = clean_level_name(opt.name.empty() ? path_utf8(opt.map_dir.filename()) : opt.name);
        root = "levels/" + name + "/";
        load();
        std::error_code ec;
        fs::create_directories(opt.out_dir, ec);
        fs::path to = opt.out_dir / (name + ".zip");
        for (int i = 2; fs::exists(to, ec); ++i) to = opt.out_dir / (name + "_" + std::to_string(i) + ".zip"); // (never over another)
        if (to.stem() != name) rep.note(tr_lit("Ya había un archivo con ese nombre: sacá el viejo de la carpeta de mods, el juego no puede tener los dos."));
        zip = std::make_unique<Zip>(to);
        make_ground();
        find_signals();
        add_splines();
        add_objects();
        add_water();
        add_lanes();
        write_lights();
        add_spawns();
        write_ground();
        write_scene();
        zip->finish();
        char b[240];
        std::snprintf(b, sizeof(b), tr_lit("%d tiles, %d splines, %d objetos, %d árboles, %d caminos del tránsito, %d puntos de aparición."), static_cast<int>(tiles.size()), n_roads, n_things, n_trees, n_lanes, static_cast<int>(spawns.size()));
        rep.note(b);
        std::snprintf(b, sizeof(b), tr_lit("Terreno de %u x %u puntos, uno cada %.1f m (en OMSI hay uno cada %.0f m)."), ter.size, ter.size, square, tiles[0].size / 60);
        rep.note(b);
        if (!papers.stops.empty()) {
            std::snprintf(b, sizeof(b), tr_lit("%d paradas, marcadas con un poste."), static_cast<int>(papers.stops.size()));
            rep.note(b);
        }
        if (!opt.papers_dir.empty()) {
            for (const auto& [k, n] : rep.counted) papers.lost[{k[0], k[2], k[1]}] += n;
            const std::string title = opt.title.empty() ? (global.friendly_name.empty() ? global.name : global.friendly_name) : opt.title;
            if (!export_papers::write(opt.papers_dir, title.empty() ? name : title, papers)) throw std::runtime_error(cannot_write());
        }
        std::lock_guard<std::mutex> lk(rep.pr.mu);
        rep.pr.out = to;
    }
};

} // namespace

std::string clean_level_name(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            const char l = lower(std::string(1, static_cast<char>(c)))[0];
            if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9')) o += l;
            else if (!o.empty() && o.back() != '_') o += '_';
        } else if (c == 0xC3 && i + 1 < s.size()) { // the western letters without their marks
            static const char* const k = "aaaaaaaceeeeiiiidnooooo_ouuuuypsaaaaaaaceeeeiiiidnooooo_ouuuuypy";
            o += k[static_cast<unsigned char>(s[++i]) & 63];
        }
    }
    while (!o.empty() && o.back() == '_') o.pop_back();
    if (o.size() > 48) o.resize(48);
    return o.empty() ? "mapa_omsi" : o;
}

void run_export(const ExportOptions& opt, Progress& pr) {
    Out o(opt, pr);
    try {
        o.run();
        pr.ok = true;
    } catch (const Stopped&) {
    } catch (const std::exception& e) {
        log::warn(std::string("beamng map: ") + e.what());
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.error = e.what();
    }
    o.zip.reset(); // (half made: it goes)
    o.rep.finish();
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::beamng_map
