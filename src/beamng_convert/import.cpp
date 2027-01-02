// A level of BeamNG.drive as a map of OMSI 2.
#include "beamng_convert/cdae.hpp"
#include "beamng_convert/common.hpp"
#include "beamng_convert/signals.hpp"

#include "beamng/bng_assets.hpp"
#include "beamng/bng_vfs.hpp"
#include "editor/editor_ground.hpp"
#include "omsi/editor_map_workspace.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_elsewhere.hpp"
#include "omsi/map_geo_tools.hpp"
#include "omsi/map_tile_editor.hpp"
#include "omsi/map_types.hpp"
#include "omsi/o3d_writer.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/spline_types.hpp"
#include "routegen/signal_models.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::beamng_map {

namespace fs = std::filesystem;
using ui::i18n::tr_lit;

namespace {

constexpr double kTile = 300;
constexpr int kOwn = 45; // what the level brings itself is mounted from here on; the game's own lies below
using Key = std::pair<int, int>;
Key tile_at(const V3& p) { return {static_cast<int>(std::floor(p.x / kTile)), static_cast<int>(std::floor(p.y / kTile))}; }

// The levels that come with the game: nothing is made out of them.
bool games_own_level(const std::string& name) {
    static const std::set<std::string> k{"automation_test_track", "autotest", "cliff", "derby", "driver_training", "east_coast_usa", "garage", "garage_v2", "glow_city", "gridmap", "gridmap_v2", "hirochi_raceway", "industrial", "italy",
                                         "johnson_valley", "jungle_rock_island", "port", "showroom_v2", "small_island", "smallgrid", "template", "utah", "west_coast_usa"};
    return k.count(lower(name)) > 0;
}
bool inside_game(const fs::path& p) {
    std::error_code ec;
    for (fs::path d = p; d.has_relative_path(); d = d.parent_path())
        if (fs::exists(d / "gameengine.zip", ec) || fs::exists(d / "Bin64" / "BeamNG.drive.x64.exe", ec)) return true;
    return false;
}
bool mount_source(bng::Vfs& v, const fs::path& source) {
    std::error_code ec;
    if (!fs::is_directory(source, ec)) return v.mount_zip(source, kOwn);
    if (fs::is_directory(source / "levels", ec)) return v.mount_folder(source, kOwn);
    if (fs::exists(source / "info.json", ec) || fs::is_directory(source / "main", ec)) return v.mount_folder(source, kOwn, "/levels/" + path_utf8(source.filename()));
    return v.mount_folder(source, kOwn);
}

std::string clean_name(const std::string& s, std::size_t most = 40) { // for a file's name
    std::string o;
    for (const char c : s) o += (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : '_';
    return o.substr(0, most);
}
std::string one_line(std::string s) {
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 32) c = ' ';
    return s;
}

const std::initializer_list<const char*> kTreeWords = {"tree", "arbol", "oak", "pine", "fir_", "spruce", "birch", "palm", "maple", "aspen", "willow", "poplar", "cypress", "beech", "elm_", "acacia", "eucalyptus", "conifer", "bush", "shrub", "hedge", "foliage", "sapling", "redwood", "cedar"};
const std::initializer_list<const char*> kFirWords = {"pine", "fir_", "spruce", "conifer", "redwood", "cedar", "pino"};

struct In {
    const ImportOptions& opt;
    Report rep;
    bng::Vfs vfs;
    std::optional<bng::Level> level;
    bng::MaterialIndex shared;
    bool has_game = false, left_hand = false;
    fs::path map_dir, sco_dir, sli_dir;
    map::GlobalMap global;
    std::map<Key, map::MapTileData> tiles;
    std::map<Key, std::vector<float>> ground;
    std::int32_t next_id = 1;
    bool created = false;
    int n_roads = 0, n_splines = 0, n_things = 0, n_shapes = 0, n_trees = 0, n_entries = 0;

    In(const ImportOptions& o, Progress& p) : opt(o), rep{p, {}} {}

    // ---- what is whose ----
    [[nodiscard]] bool own(const std::string& path) const { // brought by the level, not by the game
        const auto* e = vfs.entry(path);
        return e && e->mount < vfs.mounts().size() && vfs.mounts()[e->mount].priority >= kOwn;
    }
    [[nodiscard]] bool wanted(const V3& p) const { return opt.radius_m <= 0 || std::hypot(p.x - opt.center_x, p.y - opt.center_y) <= opt.radius_m; }

    void read() {
        rep.stage(tr_lit("Leyendo el nivel..."), 0.01f);
        if (inside_game(opt.source)) throw std::runtime_error(tr_lit("Ese nivel es del juego base de BeamNG: su contenido no se puede copiar a otro mapa."));
        if (!mount_source(vfs, opt.source)) throw std::runtime_error(tr_lit("No se pudo abrir el nivel de BeamNG."));
        const auto levels = bng::discover_levels(vfs, true);
        const auto at = std::find_if(levels.begin(), levels.end(), [&](const auto& l) { return opt.level.empty() || lower(l.name) == lower(opt.level); });
        if (at == levels.end()) throw std::runtime_error(tr_lit("Ahí no hay ningún nivel de BeamNG."));
        if (games_own_level(at->name)) throw std::runtime_error(tr_lit("Ese nivel es del juego base de BeamNG: su contenido no se puede copiar a otro mapa."));
        if (!opt.beamng_dir.empty()) {
            rep.stage(tr_lit("Mirando los archivos del juego..."), 0.02f);
            has_game = vfs.mount_beamng(opt.beamng_dir, {});
            if (!has_game) rep.note(tr_lit("En esa carpeta no está BeamNG: lo que el nivel toma del juego no se puede medir."));
            else shared.build(vfs);
        }
        rep.stage(tr_lit("Leyendo el nivel..."), 0.05f);
        level = bng::load_level(vfs, *at);
        if (!level) throw std::runtime_error(tr_lit("No se pudo abrir el nivel de BeamNG."));
        left_hand = opt.left_hand;
        if (const auto t = vfs.read_text(at->dir + "/info.json")) {
            bng::JsonValue j;
            if (bng::json_parse(*t, j).ok && j.get("roadRules").get("rightHandDrive").as_bool()) left_hand = true; // (the wheel on the right: on the left of the road)
        }
        for (const auto& w : level->warnings) log::info("beamng map: " + w);
        if (!level->terrain && level->objects.empty()) throw std::runtime_error(tr_lit("Ahí no hay ningún nivel de BeamNG."));
    }

    struct Piece {
        std::string shape;
        V3 at, scale;
        bng::Mat3 rot{};
    };
    [[nodiscard]] std::vector<Piece> prefab_of(const bng::SceneObject& o) const { // what is in it, where it stands in the level
        std::vector<Piece> r;
        const V3 p{o.pos[0], o.pos[1], o.pos[2]}, s{o.scale[0], o.scale[1], o.scale[2]};
        for (const auto& c : bng::load_prefab(vfs, o.raw.get("filename").as_string(), level->info.dir)) {
            const V3 q{c.pos[0] * s.x, c.pos[1] * s.y, c.pos[2] * s.z};
            Piece k;
            k.shape = c.shape, k.scale = {c.scale[0] * s.x, c.scale[1] * s.y, c.scale[2] * s.z};
            k.at = p + V3{o.rot[0] * q.x + o.rot[1] * q.y + o.rot[2] * q.z, o.rot[3] * q.x + o.rot[4] * q.y + o.rot[5] * q.z, o.rot[6] * q.x + o.rot[7] * q.y + o.rot[8] * q.z};
            for (std::size_t i = 0; i < 3; ++i)
                for (std::size_t j = 0; j < 3; ++j) k.rot[i * 3 + j] = o.rot[i * 3] * c.rot[j] + o.rot[i * 3 + 1] * c.rot[3 + j] + o.rot[i * 3 + 2] * c.rot[6 + j];
            r.push_back(std::move(k));
        }
        return r;
    }

    // ---- the ground ----
    [[nodiscard]] double earth(double x, double y) const { return level->terrain ? level->terrain->sample_world(static_cast<float>(x), static_cast<float>(y)) : flat_z; }
    double flat_z = 0; // of a level without any ground
    std::map<Key, double> beyond; // tiles outside the terrain, where the level has things: the lowest of them
    void choose_tiles() {
        std::set<Key> need;
        if (level->terrain) {
            const auto& t = *level->terrain;
            const double side = static_cast<double>(t.size - 1) * t.square_size;
            double x0 = t.origin[0], y0 = t.origin[1], x1 = x0 + side, y1 = y0 + side;
            if (opt.radius_m > 0) x0 = (std::max)(x0, opt.center_x - opt.radius_m), y0 = (std::max)(y0, opt.center_y - opt.radius_m), x1 = (std::min)(x1, opt.center_x + opt.radius_m), y1 = (std::min)(y1, opt.center_y + opt.radius_m);
            if (x1 <= x0 || y1 <= y0) throw std::runtime_error(tr_lit("En esa parte del nivel no hay nada."));
            // (a strip of less than a fifth of a tile is not worth one)
            const int a = static_cast<int>(std::floor((x0 + 60) / kTile)), b = static_cast<int>(std::floor((y0 + 60) / kTile)), c = static_cast<int>(std::floor((x1 - 60) / kTile)), d = static_cast<int>(std::floor((y1 - 60) / kTile));
            if (static_cast<double>(c - a + 1) * (d - b + 1) > 4e6) throw std::runtime_error(tr_lit("El nivel es demasiado grande: elegí una parte."));
            for (int y = b; y <= (std::max)(b, d); ++y)
                for (int x = a; x <= (std::max)(a, c); ++x) need.insert({x, y});
        }
        const std::size_t with_ground = need.size();
        {
            double low = 1e9;
            const auto on = need; // (the terrain's own)
            const auto add = [&](const V3& p, std::set<Key>& to) {
                if (!wanted(p)) return;
                const Key k = tile_at(p);
                to.insert(k);
                if (level->terrain && !on.count(k)) beyond[k] = beyond.count(k) ? (std::min)(beyond[k], p.z) : p.z;
            };
            for (const auto& o : level->objects)
                if (!o.deleted && o.has_pos && o.cls == "TSStatic")
                    if (const V3 p{o.pos[0], o.pos[1], o.pos[2]}; wanted(p)) add(p, need), low = (std::min)(low, p.z);
            for (const auto& o : level->objects) { // (what comes in a prefab, and the roads all along)
                if (o.deleted) continue;
                if (o.cls == "Prefab" || o.cls == "PrefabInstance")
                    for (const auto& c : prefab_of(o)) {
                        add(c.at, need);
                    }
                else if (o.cls == "DecalRoad" || o.cls == "MeshRoad") {
                    const auto n = read_nodes(o.raw.get("nodes"), o.cls == "MeshRoad");
                    for (std::size_t i = 0; i < n.size(); ++i) {
                        const V3 a = n[i].p, d = n[(std::min)(i + 1, n.size() - 1)].p - a;
                        const int k = (std::min)(2000, 1 + static_cast<int>(length(d) / 50));
                        for (int j = 0; j < k; ++j)
                            add(a + d * (static_cast<double>(j) / k), need);
                    }
                }
            }
            auto more = need; // (and the trees around, if they fit)
            for (const auto& f : level->forest)
                if (!f.deleted) add({f.pos[0], f.pos[1], f.pos[2]}, more);
            if (!need.empty() && more.size() <= 1500) need = std::move(more);
            if (!level->terrain) {
                flat_z = low < 1e8 ? low - 0.5 : 0;
                rep.note(tr_lit("El nivel no tiene terreno: queda uno liso debajo de todo."));
            } else if (need.size() > 1500 && on.size() <= 1500) need = on; // (its ground first: what lies beyond is left out, and said)
            if (level->terrain && need.size() > with_ground) {
                char b[200];
                std::snprintf(b, sizeof(b), tr_lit("Hay cosas afuera del terreno del nivel: se agregaron %d tiles para ellas, con suelo inventado."), static_cast<int>(need.size() - with_ground));
                rep.note(b);
            }
        }
        if (need.empty()) throw std::runtime_error(tr_lit("En esa parte del nivel no hay nada."));
        if (need.size() > 1500) throw std::runtime_error(tr_lit("El nivel es demasiado grande: elegí una parte."));
        for (const auto& k : need) tiles[k];
    }
    void make_map() {
        rep.stage(tr_lit("Creando el mapa"), 0.10f);
        map::NewMapOptions n;
        n.folder = opt.folder;
        n.friendly = one_line(level->info.title.find('.') != std::string::npos && level->info.title.find(' ') == std::string::npos ? level->info.name : level->info.title);
        n.description = "Imported with Feditor from the BeamNG.drive level " + one_line(level->info.name) + ". Its author's rights are the author's.";
        std::string err;
        const auto cfg = map::create_map_from_template(opt.omsi_root, n, &err);
        if (cfg.empty()) throw std::runtime_error(tr_lit(err.c_str()));
        map_dir = cfg.parent_path();
        created = true;
        const std::string stem = "feditor_beamng_" + clean_level_name(opt.folder);
        const auto free_dir = [&](const fs::path& in) {
            fs::path p = in / stem;
            for (int i = 2; fs::exists(p); ++i) p = in / (stem + "_" + std::to_string(i));
            fs::create_directories(p / "texture");
            return p;
        };
        sco_dir = free_dir(opt.omsi_root / "Sceneryobjects");
        sli_dir = free_dir(opt.omsi_root / "Splines");
        fs::create_directories(sco_dir / "model");
        global = map::load_global_map(cfg).value();
        for (const auto& [k, t] : tiles)
            if (map::get_kachel_index_with_coord(global, k.first, k.second) < 0 && !map::create_new_tile(global, k.first, k.second, opt.omsi_root)) throw std::runtime_error(cannot_write());
        for (const auto& r : global.tiles) { // (the template's own one too)
            auto& t = tiles[{r.grid_x, r.grid_y}];
            t.path = r.tile_path, t.grid_x = r.grid_x, t.grid_y = r.grid_y;
        }
    }
    void make_ground() {
        for (auto& [k, t] : tiles) {
            auto& g = ground[k];
            g.resize(3721);
            for (int j = 0; j < 61; ++j)
                for (int i = 0; i < 61; ++i) g[static_cast<std::size_t>(j * 61 + i)] = static_cast<float>(earth(k.first * kTile + i * 5, k.second * kTile + j * 5));
            // (the terrain's edge goes on, unless the things there lie lower)
            if (const auto b = beyond.find(k); b != beyond.end())
                for (float& z : g) z = (std::min)(z, static_cast<float>(b->second - 0.05));
        }
        if (!level->terrain) return;
        // what is lost between one point and the next
        const auto& t = *level->terrain;
        const std::uint32_t step = (std::max)(1u, t.size / 2048);
        double worst = 0, sum = 0;
        V3 where;
        std::size_t n = 0, holes = 0;
        for (std::uint32_t y = 0; y < t.size; y += step)
            for (std::uint32_t x = 0; x < t.size; x += step) {
                const V3 p{t.origin[0] + static_cast<double>(x) * t.square_size, t.origin[1] + static_cast<double>(y) * t.square_size, 0};
                if (!ground.count(tile_at(p))) continue;
                if (t.layers.size() == t.heights.size() && t.layers[static_cast<std::size_t>(y) * t.size + x] == 255) ++holes;
                const double d = std::fabs(height(p) - t.height_at_sample(x, y));
                sum += d * d, ++n;
                if (d > worst) worst = d, where = p;
            }
        char b[300];
        std::snprintf(b, sizeof(b), tr_lit("El terreno de BeamNG tiene un punto cada %.2f m y el de OMSI uno cada 5 m: se pierden %.2f m de altura en promedio y %.1f m en el peor lugar (x %.0f, y %.0f)."), t.square_size, std::sqrt(sum / static_cast<double>((std::max)(n, std::size_t(1)))), worst, where.x, where.y);
        rep.note(b);
        if (holes) rep.lost(tr_lit("Terreno"), {}, tr_lit("Tiene agujeros (bocas de túnel): en OMSI el terreno queda cerrado ahí."));
    }
    [[nodiscard]] double height(const V3& p) const { // of the map's own ground
        const auto it = ground.find(tile_at(p));
        if (it == ground.end()) return earth(p.x, p.y);
        const double u = (std::clamp)((p.x - it->first.first * kTile) / 5, 0.0, 60.0), v = (std::clamp)((p.y - it->first.second * kTile) / 5, 0.0, 60.0);
        const int i = (std::min)(59, static_cast<int>(u)), j = (std::min)(59, static_cast<int>(v));
        const auto q = [&](int x, int y) { return static_cast<double>(it->second[static_cast<std::size_t>(y * 61 + x)]); };
        return (q(i, j) * (1 - u + i) + q(i + 1, j) * (u - i)) * (1 - v + j) + (q(i, j + 1) * (1 - u + i) + q(i + 1, j + 1) * (u - i)) * (v - j);
    }

    // ---- what the ground is painted with ----
    void make_layers() {
        rep.stage(tr_lit("Las texturas del suelo"), 0.16f);
        const auto cfg = map_dir / "global.cfg";
        const fs::path tex = opt.omsi_root / "Texture" / "feditor_beamng";
        std::error_code ec;
        fs::create_directories(tex, ec);
        const auto put = [&](int index, const std::string& inner) {
            const auto it = std::find_if(level->terrain_materials.begin(), level->terrain_materials.end(), [&](const auto& m) { return lower(m.internal_name) == lower(inner); });
            Picture p;
            double size = 8;
            std::string name = inner, from;
            if (it != level->terrain_materials.end()) {
                const auto of = [&](std::initializer_list<const char*> keys, double other) {
                    for (const char* k : keys)
                        if (const double v = it->raw.get(k).as_number_lenient(0); v > 0.01) return v;
                    return other;
                };
                const double base = of({"baseColorBaseTexSize", "diffuseSize"}, 512), fine = of({"baseColorDetailTexSize", "baseColorDetailSize", "detailSize"}, 2);
                from = vfs.resolve_texture(it->base_color, level->info.dir);
                if (!from.empty() && own(from)) {
                    p = picture_of(from);
                    size = base;
                    if (p.ok() && base > 120) { // one picture over the whole ground: what is seen near is its detail, in its colour
                        const Picture one = scaled(p, 4, 4);
                        double c[3]{};
                        for (std::size_t i = 0; i < 16; ++i)
                            for (std::size_t q = 0; q < 3; ++q) c[q] += one.rgba[i * 4 + q] / 16.0;
                        const auto d = vfs.resolve_texture(it->detail_color, level->info.dir);
                        Picture f = !d.empty() && own(d) ? picture_of(d) : Picture{};
                        if (!f.ok()) f = plain(128, 128, 128, 128, 128, 255, 10);
                        double mean = 0;
                        for (std::size_t i = 0; i < f.rgba.size(); i += 4) mean += f.rgba[i] + f.rgba[i + 1] + f.rgba[i + 2];
                        mean = (std::max)(1.0, mean / (static_cast<double>(f.rgba.size()) / 4 * 3));
                        for (std::size_t i = 0; i < f.rgba.size(); i += 4)
                            for (std::size_t q = 0; q < 3; ++q) f.rgba[i + q] = static_cast<std::uint8_t>((std::clamp)(c[q] * f.rgba[i + q] / mean, 0.0, 255.0));
                        p = f, size = (std::max)(fine, 2.0);
                    }
                }
            }
            if (!p.ok()) {
                rep.lost(tr_lit("Suelo"), inner, from.empty() || !own(from) ? tr_lit("Su textura es del juego base: va una lisa parecida.") : tr_lit("No se pudo leer: va con un color liso."));
                p = ground_picture(lower(inner)), size = 8;
            }
            p = scaled(p, power_of_two(p.w, 1024), power_of_two(p.h, 1024));
            for (std::size_t i = 3; i < p.rgba.size(); i += 4) p.rgba[i] = 255;
            const std::string f = stem_of_map() + "_" + std::to_string(++n_layers) + "_" + clean_name(inner, 24) + ".dds";
            if (!write_dds(tex / f, p)) throw std::runtime_error(cannot_write());
            textures.push_back(tex / f);
            const int times = (std::max)(1, static_cast<int>(std::lround(kTile / size)));
            if (!map::write_global_groundtex(cfg, index, "Texture\\feditor_beamng\\" + f, "Texture\\feditor_beamng\\" + f, 0, times, times)) throw std::runtime_error(cannot_write());
        };
        while (global.ground_textures.size() > 1 && map::delete_global_groundtex_at(cfg, static_cast<int>(global.ground_textures.size()) - 1)) global.ground_textures.pop_back();
        const int first = global.ground_textures.empty() ? -1 : 0;
        if (!level->terrain || level->terrain->layers.size() != level->terrain->heights.size()) return put(first, "pasto");
        const auto& t = *level->terrain;
        std::array<std::size_t, 256> used{};
        for (std::uint32_t y = 0; y < t.size; y += 2)
            for (std::uint32_t x = 0; x < t.size; x += 2)
                if (tiles.count(tile_at({t.origin[0] + static_cast<double>(x) * t.square_size, t.origin[1] + static_cast<double>(y) * t.square_size, 0}))) ++used[t.layers[static_cast<std::size_t>(y) * t.size + x]];
        std::vector<int> order;
        for (int i = 0; i < 255; ++i)
            if (used[static_cast<std::size_t>(i)]) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return used[static_cast<std::size_t>(a)] > used[static_cast<std::size_t>(b)]; });
        const auto name = [&](int i) { return static_cast<std::size_t>(i) < t.material_names.size() ? t.material_names[static_cast<std::size_t>(i)] : std::string("pasto"); };
        if (order.empty()) return put(first, "pasto");
        for (std::size_t i = 10; i < order.size(); ++i) rep.lost(tr_lit("Suelo"), name(order[i]), tr_lit("El suelo de OMSI lleva diez texturas: esta se usa poco y queda la principal."));
        if (order.size() > 10) order.resize(10);
        for (std::size_t i = 0; i < order.size(); ++i) put(i ? -1 : first, name(order[i]));
        // where each one goes
        std::array<int, 256> slot{};
        for (std::size_t i = 0; i < order.size(); ++i) slot[static_cast<std::size_t>(order[i])] = static_cast<int>(i);
        constexpr int S = 256;
        std::size_t done = 0;
        for (const auto& [k, tl] : tiles) {
            rep.part(0.17f, 0.22f, done++, tiles.size());
            fs::create_directories(editor::ground_layer_mask_path(tl.path, 1).parent_path(), ec);
            std::vector<std::vector<float>> w(order.size());
            for (int y = 0; y < S; ++y)
                for (int x = 0; x < S; ++x) { // (pictures start at the tile's north)
                    const double fx = (k.first * kTile + (x + 0.5) * kTile / S - t.origin[0]) / t.square_size, fy = (k.second * kTile + (S - y - 0.5) * kTile / S - t.origin[1]) / t.square_size;
                    const double cx = (std::clamp)(fx, 0.0, t.size - 1.001), cy = (std::clamp)(fy, 0.0, t.size - 1.001);
                    const auto ix = static_cast<std::uint32_t>(cx), iy = static_cast<std::uint32_t>(cy);
                    const double a = cx - ix, b = cy - iy;
                    const double q[4] = {(1 - a) * (1 - b), a * (1 - b), (1 - a) * b, a * b};
                    for (std::uint32_t c = 0; c < 4; ++c) {
                        const auto l = t.layers[static_cast<std::size_t>(iy + c / 2) * t.size + ix + c % 2];
                        const auto s = static_cast<std::size_t>(l == 255 ? 0 : slot[l]);
                        if (!s || q[c] <= 0) continue;
                        if (w[s].empty()) w[s].assign(S * S, 0.f);
                        w[s][static_cast<std::size_t>(y * S + x)] += static_cast<float>(q[c]);
                    }
                }
            std::vector<float> above(S * S, 0.f); // (one is laid over the other: each covers what those over it leave)
            for (std::size_t s = order.size(); s-- > 1;) {
                if (w[s].empty()) continue;
                std::vector<std::uint8_t> m(S * S);
                for (std::size_t i = 0; i < m.size(); ++i) {
                    const float left = 1 - above[i];
                    m[i] = static_cast<std::uint8_t>((std::clamp)(left > 1e-4f ? w[s][i] / left : 0.f, 0.f, 1.f) * 255 + 0.5f);
                    above[i] += w[s][i];
                }
                if (!write_mask(editor::ground_layer_mask_path(tl.path, static_cast<int>(s)), S, m)) throw std::runtime_error(cannot_write());
            }
        }
    }
    std::vector<fs::path> textures; // written outside the map's own folders
    int n_layers = 0;
    std::string stem_of_map() const { return clean_level_name(opt.folder); }
    static Picture ground_picture(const std::string& n) {
        if (has_any(n, {"asph", "road", "concrete", "pav", "cobble", "brick", "tarmac"})) return plain(128, 128, 92, 92, 94, 255, 8);
        if (has_any(n, {"sand", "beach", "desert"})) return plain(128, 128, 194, 178, 140, 255, 8);
        if (has_any(n, {"snow", "ice"})) return plain(128, 128, 232, 236, 240, 255, 4);
        if (has_any(n, {"rock", "cliff", "stone", "gravel"})) return plain(128, 128, 128, 122, 112, 255, 12);
        if (has_any(n, {"dirt", "mud", "soil", "earth"})) return plain(128, 128, 122, 100, 74, 255, 10);
        return plain(128, 128, 84, 112, 52, 255, 12);
    }

    // ---- pictures ----
    Picture picture_of(const std::string& path) {
        const auto b = vfs.read(path);
        return b ? read_picture(*b, path) : Picture{};
    }
    struct Skin {
        std::string file; // in the texture folder
        bool clear = false, unseen = false;
        int alpha = 0; // as the material says: 0 solid, 1 cut out, 2 see-through
    };
    std::map<std::string, Skin> skins;
    Skin skin(const fs::path& dir, const std::string& texture, const std::string& opacity, const float tint[3], int alpha, const std::string& material, const std::string& other) {
        char t[16];
        std::snprintf(t, sizeof(t), "%02x%02x%02x", static_cast<int>((std::clamp)(tint[0], 0.f, 1.f) * 255), static_cast<int>((std::clamp)(tint[1], 0.f, 1.f) * 255), static_cast<int>((std::clamp)(tint[2], 0.f, 1.f) * 255));
        const bool game = !texture.empty() && !own(texture);
        const std::string key = path_utf8(dir.filename()) + "|" + path_utf8(dir.parent_path().filename()) + "|" + (texture.empty() || game ? "*" + other : lower(texture)) + "|" + opacity + "|" + t + "|" + std::to_string(alpha);
        if (const auto it = skins.find(key); it != skins.end()) return it->second;
        Skin& s = skins[key];
        Picture p;
        if (game) rep.lost(tr_lit("Texturas"), texture.substr(texture.find_last_of('/') + 1), tr_lit("Es del juego base: va un color liso."));
        else if (!texture.empty()) {
            p = picture_of(texture);
            if (!p.ok()) rep.lost(tr_lit("Texturas"), texture.substr(texture.find_last_of('/') + 1), tr_lit("No se pudo leer: va con un color liso."));
        }
        const bool drawn = p.ok();
        if (!drawn) p = other == "asfalto" ? plain(64, 64, 74, 75, 78, 255, 7) : plain(16, 16, 200, 198, 192);
        p = scaled(p, power_of_two(p.w, 2048), power_of_two(p.h, 2048));
        if (drawn || !game)
            for (std::size_t i = 0; i < p.rgba.size(); i += 4)
                for (std::size_t c = 0; c < 3; ++c) p.rgba[i + c] = static_cast<std::uint8_t>(p.rgba[i + c] * (std::clamp)(tint[c], 0.f, 1.f));
        if (alpha && !opacity.empty() && own(opacity)) {
            if (const Picture o = scaled(picture_of(opacity), p.w, p.h); o.ok()) {
                const bool in_alpha = o.clear();
                for (std::size_t i = 0; i < p.rgba.size(); i += 4) p.rgba[i + 3] = static_cast<std::uint8_t>((in_alpha ? o.rgba[i + 3] : o.rgba[i]) * p.rgba[i + 3] / 255);
            }
        }
        if (!alpha)
            for (std::size_t i = 3; i < p.rgba.size(); i += 4) p.rgba[i] = 255;
        s.clear = alpha && p.clear();
        s.alpha = s.clear ? alpha : 0;
        s.unseen = alpha != 0;
        for (std::size_t i = 3; i < p.rgba.size() && s.unseen; i += 4) s.unseen = p.rgba[i] < 8;
        s.file = "b" + std::to_string(skins.size()) + "_" + clean_name(material, 28) + ".dds";
        if (!write_dds(dir / "texture" / s.file, p)) throw std::runtime_error(cannot_write());
        return s;
    }

    // ---- roads ----
    struct Laid { // one piece, for what is laid over it and for the ground under it
        map::SplineInst s; // (in the map, not in its tile)
        double half = 0;
        bool hard = false; // the ground goes under it
    };
    std::vector<Laid> laid;
    std::unordered_map<std::int64_t, std::vector<int>> laid_at; // by 10 m
    static std::int64_t cell(int x, int y) { return static_cast<std::int64_t>(x) * 4000037 + y; }
    void remember(const Laid& l) {
        const int n = static_cast<int>(laid.size());
        laid.push_back(l);
        std::set<std::int64_t> c;
        const int k = (std::max)(1, static_cast<int>(l.s.length / 4));
        for (int i = 0; i <= k; ++i) {
            const auto p = spline::evaluate_spline(l.s, l.s.length * static_cast<float>(i) / static_cast<float>(k));
            const double r = l.half + 6;
            for (int y = static_cast<int>(std::floor((p.y - r) / 10)); y <= static_cast<int>(std::floor((p.y + r) / 10)); ++y)
                for (int x = static_cast<int>(std::floor((p.x - r) / 10)); x <= static_cast<int>(std::floor((p.x + r) / 10)); ++x) c.insert(cell(x, y));
        }
        for (const auto q : c) laid_at[q].push_back(n);
    }
    // the highest road there within reach of z; `spare`: how far beside it still counts
    [[nodiscard]] std::optional<double> road_z(double x, double y, double z, double reach, double spare, bool hard_only = false) const {
        const auto it = laid_at.find(cell(static_cast<int>(std::floor(x / 10)), static_cast<int>(std::floor(y / 10))));
        if (it == laid_at.end()) return std::nullopt;
        std::optional<double> best;
        for (const int i : it->second) {
            const auto& l = laid[static_cast<std::size_t>(i)];
            if (hard_only && !l.hard) continue;
            float along = 0, side = 0;
            if (!spline::world_xy_to_spline_local(l.s, static_cast<float>(x), static_cast<float>(y), along, side) || std::fabs(side) > l.half + spare) continue;
            const double q = spline::evaluate_spline(l.s, along, (std::clamp)(side, static_cast<float>(-l.half), static_cast<float>(l.half))).z;
            if (std::fabs(q - z) < reach && (!best || (hard_only ? q < *best : q > *best))) best = q;
        }
        return best;
    }

    struct Road {
        const bng::SceneObject* o = nullptr;
        std::string material;
        std::vector<Node> line;
        double priority = 10, drive = -1;
        bool mesh = false, paint = false;
    };
    struct Lanes {
        int left = 0, right = 0;
        bool both = false, back = false; // one lane both ways; driven against its nodes
        int taken = 0; // by a traffic light's own way: 1 those along its nodes, 2 those against them
    };
    Lanes lanes_of(const bng::SceneObject& o, double w) const {
        Lanes l;
        const auto flag = [&](const char* k) { return o.raw.get(k).is_bool() ? o.raw.get(k).as_bool() : o.raw.get(k).as_number_lenient(0) != 0; };
        const bool one = flag("oneWay");
        l.left = static_cast<int>(o.raw.get("lanesLeft").as_number_lenient(-1)), l.right = static_cast<int>(o.raw.get("lanesRight").as_number_lenient(-1));
        if (flag("autoLanes") || (l.left < 0 && l.right < 0)) { // (as the game counts them)
            const int n = (std::max)(1, static_cast<int>(std::floor(w / 3.61 + 0.5)));
            if (one) l.left = 0, l.right = n;
            else if (w < 4.6) l.left = 0, l.right = 1, l.both = true;
            else l.left = l.right = (std::max)(1, n / 2);
        } else {
            l.left = (std::max)(0, l.left), l.right = (std::max)(0, l.right);
            if (one) l.right += l.left, l.left = 0;
            else if (l.left + l.right == 1) l.both = true, l.left = 0, l.right = 1;
        }
        l.left = (std::min)(l.left, 6), l.right = (std::min)(l.right, 6);
        l.back = one && flag("flipDirection");
        return l;
    }
    std::map<std::string, fs::path> slis;
    fs::path sli_of(const std::string& stem, const spline::SplineDefinition& d, const std::string& key) {
        auto& p = slis[key];
        if (p.empty()) {
            p = sli_dir / (clean_name(stem, 32) + "_" + std::to_string(slis.size()) + ".sli");
            if (!spline::write_sli(d, p)) throw std::runtime_error(cannot_write());
        }
        return p;
    }
    static bool held(const spline::SliPath& p, int taken) { return p.direction == 2 ? taken != 0 : (taken & (p.direction == 0 ? 1 : 2)) != 0; }
    void add_lanes(spline::SplineDefinition& d, const Lanes& l, double w, bool taken = false) const { // taken: those a light took, and only them
        const int n = l.left + l.right;
        if (!n) return;
        const double each = w / n;
        for (int i = 0; i < n; ++i) { // from its left side
            spline::SliPath p;
            p.lateral = static_cast<float>(-w / 2 + each * (i + 0.5)), p.height = 0, p.width = static_cast<float>((std::min)(each, 4.0));
            const bool on = left_hand && l.left ? i < l.right : i >= l.left; // (driven the way its nodes run)
            p.typ = 0, p.direction = l.both ? 2 : on != l.back ? 0 : 1;
            if (taken ? held(p, l.taken) : !held(p, l.taken)) d.paths.push_back(p);
        }
    }
    static spline::ProfilePoint pt(double x, double z, double u, double tile, int mat) { return {static_cast<float>(x), static_cast<float>(z), static_cast<float>(u), static_cast<float>(1 / tile), mat}; }

    void add_roads() {
        rep.stage(tr_lit("Las calles"), 0.23f);
        std::vector<Road> roads;
        for (const auto& o : level->objects) {
            if (o.deleted || (o.cls != "DecalRoad" && o.cls != "MeshRoad")) continue;
            Road r;
            r.o = &o, r.mesh = o.cls == "MeshRoad";
            r.material = o.raw.get(r.mesh ? "topMaterial" : "material").as_string();
            if (r.material.empty()) r.material = o.raw.get("Material").as_string();
            r.priority = o.raw.get("renderPriority").as_number_lenient(10);
            r.drive = o.raw.get("drivability").as_number_lenient(-1);
            const auto nodes = read_nodes(o.raw.get("nodes"), r.mesh);
            const auto& loop = o.raw.get("looped");
            r.line = bend(nodes, loop.is_bool() ? loop.as_bool() : loop.as_number_lenient(0) != 0, 1.0);
            if (r.line.size() < 2) continue;
            double wide = 0;
            for (const auto& n : r.line) wide = (std::max)(wide, n.w);
            r.paint = !r.mesh && r.drive <= 0 && (wide < 2.4 || has_any(lower(r.material), {"line", "mark", "crack", "edge", "skid", "stain", "patch", "tread", "dirt_var", "leak", "puddle", "arrow"}));
            if (r.paint && !opt.small_paint) {
                rep.lost(tr_lit("Calles"), r.material, tr_lit("Es sólo un dibujo en el suelo: elegiste no pasarlos."));
                continue;
            }
            roads.push_back(std::move(r));
        }
        // from the lowest to the one on top: the game draws the lower number over the higher
        std::stable_sort(roads.begin(), roads.end(), [](const Road& a, const Road& b) { return std::tuple(!a.mesh, a.paint, -a.priority) < std::tuple(!b.mesh, b.paint, -b.priority); });
        read_lights(), find_cuts(roads);
        std::size_t done = 0;
        for (const auto& r : roads) {
            rep.part(0.23f, 0.45f, done++, roads.size());
            lay(r);
        }
        sink_ground();
    }

    // ---- traffic lights: where vehicles wait, a road's lane becomes for 4 m a way of the crossing that has the lights ----
    Signals signals;
    struct Cut { // of a road, in metres along it
        double a = 0, b = 0;
        bool along = true; // who drives the way its nodes run
        int point = 0;
    };
    std::map<const bng::SceneObject*, std::vector<Cut>> cuts;
    struct Held { // one way of a crossing (in the map)
        int point = 0;
        V3 at;
        double h = 0, l = 0, r = 0, grade = 0, w = 3;
        bool lit = true;
    };
    std::vector<Held> helds;
    std::map<int, std::pair<V3, double>> post_at; // of a point: where its post goes, the way vehicles come
    void read_lights() {
        const auto t = vfs.read_text(level->info.dir + "/signals.json");
        if (!t) return;
        bng::JsonValue j, d;
        if (!bng::json_parse(*t, j).ok) return rep.lost(tr_lit("Semáforos"), "signals.json", tr_lit("No se pudo leer."));
        if (const auto q = vfs.read_text(level->info.dir + "/signalControllerDefinitions.json")) (void)bng::json_parse(*q, d);
        signals = read_signals(j, d);
        if (signals.signs) rep.lost(tr_lit("Semáforos"), {}, tr_lit("Los carteles de pare y de ceda el paso no mandan en OMSI: la prioridad se pone a mano en el editor."), signals.signs);
        if (signals.still) rep.lost(tr_lit("Semáforos"), {}, tr_lit("Están apagados o sin ciclo en el nivel: no se ponen."), signals.still);
        if (signals.flashing) rep.lost(tr_lit("Semáforos"), {}, tr_lit("Las luces que titilan quedan fijas: la roja en rojo, la amarilla en verde."), signals.flashing);
    }
    void find_cuts(const std::vector<Road>& roads) {
        if (!opt.traffic) return;
        for (std::size_t i = 0; i < signals.points.size(); ++i) {
            const auto& p = signals.points[i];
            if (p.seq < 0 || !wanted(p.pos) || !tiles.count(tile_at(p.pos))) continue;
            const Road* best = nullptr;
            double off = 1e9, where = 0, whole = 0;
            bool with = true;
            for (const auto& r : roads) {
                if (r.drive <= 0) continue;
                const Lanes l = lanes_of(*r.o, r.line[r.line.size() / 2].w);
                double s = 0, b_off = 1e9, b_s = 0;
                bool b_with = true;
                for (std::size_t k = 0; k + 1 < r.line.size(); ++k) {
                    const V3 &a = r.line[k].p, &b = r.line[k + 1].p;
                    const double n = flat(a, b);
                    if (n < 1e-6) continue;
                    const V3 u{(b.x - a.x) / n, (b.y - a.y) / n, 0};
                    const double on = (std::clamp)((p.pos.x - a.x) * u.x + (p.pos.y - a.y) * u.y, 0.0, n), c = u.x * p.dir.x + u.y * p.dir.y;
                    const V3 q{a.x + u.x * on, a.y + u.y * on, a.z + (b.z - a.z) * on / n};
                    double d = (std::max)(0.0, flat(q, p.pos) - r.line[k].w / 2) + flat(q, p.pos) * 0.05;
                    const bool way = c > 0, can = l.both || (way != l.back ? l.right > 0 : l.left > 0);
                    const bool straight = std::fabs(c) > 0.8;
                    if (!straight) d += 6; // (put down askew, but right on the road: better than none)
                    if ((straight || (std::fabs(c) > 0.25 && d < 6.3)) && can && std::fabs(q.z - p.pos.z) < 5 && d < b_off) b_off = d, b_s = s + on, b_with = way;
                    s += n;
                }
                if (b_off < off && s > 3) off = b_off, best = &r, where = b_s, whole = s, with = b_with;
            }
            if (!best || off > 12) {
                rep.lost(tr_lit("Semáforos"), {}, tr_lit("No hay una calle con tránsito en ese lugar: el semáforo se ve, pero no para a nadie."));
                post_at[static_cast<int>(i)] = {p.pos, heading({0, 0, 0}, p.dir)};
                continue;
            }
            const double l = (std::min)(4.0, whole);
            Cut c;
            c.along = with, c.point = static_cast<int>(i);
            c.a = (std::clamp)(with ? where : where - l, 0.0, whole - l), c.b = c.a + l;
            auto& of = cuts[best->o];
            if (const auto other = std::find_if(of.begin(), of.end(), [&](const Cut& q) { return q.along == with && q.a < c.b + 1 && q.b > c.a - 1; }); other != of.end()) { // (one for each lane)
                const auto& o = signals.points[static_cast<std::size_t>(other->point)];
                if (o.seq != p.seq || o.light != p.light) rep.lost(tr_lit("Semáforos"), {}, tr_lit("Hay dos en el mismo lugar con luces distintas: queda el primero."));
                continue;
            }
            of.push_back(c);
        }
    }
    static std::pair<Arc, Arc> split(const Arc& a, double f) {
        Arc x = a, y = a;
        const double k = a.h * kPi / 180, l = a.l * f;
        x.l = l, y.l = a.l - l, x.s1 = y.s0 = a.s0 + (a.s1 - a.s0) * f;
        if (a.r == 0) y.a = {a.a.x + std::sin(k) * l, a.a.y + std::cos(k) * l, 0};
        else {
            const double t = l / a.r, on = a.r * std::sin(t), off = a.r * (1 - std::cos(t));
            y.a = {a.a.x + std::sin(k) * on + std::cos(k) * off, a.a.y + std::cos(k) * on - std::sin(k) * off, 0};
            y.h = a.h + t * 180 / kPi;
        }
        return {x, y};
    }
    // the lanes a light took from this piece (q: in the map)
    void hold(const map::SplineInst& q, const Lanes& lanes, double w, const Arc& a, const std::vector<Cut>& of) {
        spline::SplineDefinition d;
        add_lanes(d, lanes, w, true);
        for (const auto& c : of) {
            const double mid = (a.s0 + a.s1) / 2;
            if (mid < c.a || mid > c.b) continue;
            for (const auto& p : d.paths) {
                const auto way = [&](bool along, bool lit) {
                    const auto s = spline::evaluate_spline(q, along ? 0.f : q.length, p.lateral), e = spline::evaluate_spline(q, along ? q.length : 0.f, p.lateral);
                    const double r = q.radius == 0 ? 0 : q.radius - p.lateral;
                    Held k;
                    k.point = c.point, k.at = {s.x, s.y, s.z}, k.w = p.width;
                    k.l = q.radius == 0 ? q.length : q.length * r / q.radius;
                    k.r = along ? r : -r;
                    k.h = along ? a.h : a.h + 180 + (a.r == 0 ? 0 : a.l / a.r * 180 / kPi);
                    k.grade = (e.z - s.z) / (std::max)(k.l, 0.01); // (a fraction there)
                    k.lit = lit && (along ? a.s0 < c.a + 0.35 : a.s1 > c.b - 0.35); // (they wait where it begins)
                    helds.push_back(k);
                };
                if (p.direction == 2) way(c.along, true), way(!c.along, false);
                else if ((p.direction == 0) == c.along) way(c.along, true);
            }
            if (c.along ? a.s0 < c.a + 0.35 : a.s1 > c.b - 0.35) {
                const double h = c.along ? a.h : a.h + 180 + (a.r == 0 ? 0 : a.l / a.r * 180 / kPi), side = (w / 2 + 0.7) * (c.along != left_hand ? 1 : -1);
                const auto s = spline::evaluate_spline(q, c.along ? 0.f : q.length, static_cast<float>(side));
                post_at[c.point] = {{s.x, s.y, s.z}, h};
            }
        }
    }
    std::set<std::string> has_lenses; // the points whose lights came from Feditor: no post of our own
    struct Lenses {
        std::string point;
        V3 at;
        bng::Mat3 rot;
        std::vector<Lamp> lamps;
    };
    std::vector<Lenses> lenses;
    bool take_lenses(const bng::SceneObject& o) {
        const std::string n = o.raw.get("signalInstance").as_string();
        if (n.empty() || !opt.traffic) return false;
        auto l = lamps_from(o.raw.get("feditorLamps").as_string());
        if (l.empty()) return false;
        const auto p = std::find_if(signals.points.begin(), signals.points.end(), [&](const auto& q) { return q.name == n; });
        if (p == signals.points.end() || p->seq < 0) return false;
        for (auto& q : l)
            for (auto [c, s] : {std::pair{&q.at.x, 0}, {&q.at.y, 1}, {&q.at.z, 2}}) *c *= o.scale[s];
        lenses.push_back({n, {o.pos[0], o.pos[1], o.pos[2]}, o.rot, std::move(l)});
        has_lenses.insert(n);
        return true;
    }
    fs::path lens_object(const std::vector<Lamp>& v) {
        const std::string key = "lentes|" + lamps_text(v);
        const auto [it, now] = scos.try_emplace(key);
        if (!now) return it->second;
        static constexpr const char* kVar[] = {"Red", "Yellow", "Green"};
        static constexpr const char* kGlow[] = {"255\n0\n0", "240\n140\n0", "0\n200\n150"};
        static constexpr float kTint[3][3] = {{1, 0.12f, 0.08f}, {1, 0.72f, 0.08f}, {0.1f, 1, 0.55f}};
        const std::string stem = "luces_" + std::to_string(++n_shapes);
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBeamNG\nFeditor\n\n";
        for (std::size_t i = 0; i < v.size(); ++i) {
            const Part d = lamp_disc(v[i]);
            o3d::WritableMesh m;
            m.z_up = true;
            o3d::Material q;
            q.texture = skin(sco_dir, {}, {}, kTint[v[i].light], 0, d.material, "gris").file;
            for (float& x : q.fixed.diffuse) x = 1.f;
            for (float& x : q.fixed.emission) x = 0.8f;
            q.fixed.power = 5.f;
            m.materials.push_back(q);
            for (std::size_t k = 0; k < d.v.size(); ++k) {
                o3d::Vertex x{};
                std::memcpy(x.position, d.v[k].data(), sizeof(x.position)), std::memcpy(x.normal, d.n[k].data(), sizeof(x.normal)), std::memcpy(x.uv, d.uv[k].data(), sizeof(x.uv));
                m.vertices.push_back(x);
            }
            for (const auto& t : d.t) {
                o3d::TriangleU32 x{};
                x.i0 = t[0], x.i1 = t[1], x.i2 = t[2];
                m.triangles.push_back(x);
            }
            const std::string f = stem + "_" + std::to_string(i) + ".o3d";
            if (!o3d::write_o3d_file(sco_dir / "model" / f, m)) throw std::runtime_error(cannot_write());
            const auto& l = v[i];
            s << "[mesh]\n" << f << "\n\n[visible]\n" << kVar[l.light] << "\n1\n\n[light_enh_2]\n" << number(l.at.x) << "\n" << number(l.at.y) << "\n" << number(l.at.z) << "\n" << number(l.dir.x) << "\n" << number(l.dir.y) << "\n" << number(l.dir.z)
              << "\n0\n0\n1\n0\n0\n" << kGlow[l.light] << "\n" << number(l.r * 2.4) << "\n20\n50\n" << kVar[l.light] << "\n1\n0.1\n1\n0\n0.1\n\n\n";
        }
        s << "[trafficlight]\n\n[script]\n1\nscript\\luces.osc\n\n[varnamelist]\n1\nscript\\luces_varlist.txt\n\n[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
        std::error_code ec;
        fs::create_directories(sco_dir / "script", ec);
        std::ofstream(sco_dir / "script" / "luces_varlist.txt", std::ios::trunc) << "Red\nYellow\nGreen\n";
        std::ofstream(sco_dir / "script" / "luces.osc", std::ios::trunc) << routegen::signal_script({}, {});
        std::ofstream f(sco_dir / (stem + ".sco"), std::ios::trunc);
        f << s.str();
        if (!f.flush()) throw std::runtime_error(cannot_write());
        return it->second = sco_dir / (stem + ".sco");
    }
    void add_signals() {
        if (!opt.traffic || signals.points.empty()) return;
        // the points of one cycle that lie together: one crossing
        struct Crossing {
            int seq = 0;
            V3 mid;
            std::vector<int> points;
            std::int32_t id = 0;
        };
        std::vector<Crossing> cs;
        for (std::size_t i = 0; i < signals.points.size(); ++i) {
            const auto& p = signals.points[i];
            if (p.seq < 0 || !wanted(p.pos) || !tiles.count(tile_at(p.pos))) continue;
            auto c = std::find_if(cs.begin(), cs.end(), [&](const Crossing& q) {
                return q.seq == p.seq && std::any_of(q.points.begin(), q.points.end(), [&](int k) { return flat(signals.points[static_cast<std::size_t>(k)].pos, p.pos) < 80; });
            });
            if (c == cs.end()) cs.push_back({p.seq, {}, {}, 0}), c = cs.end() - 1;
            c->points.push_back(static_cast<int>(i));
        }
        int held = 0, posts = 0;
        const routegen::SignalLook look = routegen::signal_look("", 0, 0);
        const routegen::SignalObject post;
        const fs::path post_sco = sco_dir / (routegen::signal_stem(look, post) + ".sco");
        for (std::size_t n = 0; n < cs.size(); ++n) {
            auto& c = cs[n];
            for (const int i : c.points) c.mid = c.mid + signals.points[static_cast<std::size_t>(i)].pos * (1.0 / static_cast<double>(c.points.size()));
            if (!tiles.count(tile_at(c.mid))) c.mid = signals.points[static_cast<std::size_t>(c.points[0])].pos;
            const auto& g = signals.groups[static_cast<std::size_t>(c.seq)];
            const std::string stem = "semaforos_" + std::to_string(n + 1);
            std::ostringstream s;
            s.imbue(std::locale::classic());
            s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBeamNG\nFeditor\n\n[fixed]\n\n[absheight]\n\n[nocollision]\n\n[traffic_lights_group]\n" << number(g.cycle, 3) << "\n\n";
            static constexpr int kPhase[] = {0, 3, 6, 9, 12};
            for (std::size_t l = 0; l < g.lights.size(); ++l) {
                s << "[traffic_light]\nLuz" << l + 1 << "\n\n";
                for (const auto& q : g.lights[l]) s << "[phase]\n" << kPhase[static_cast<int>(q.what)] << "\n" << number(q.seconds, 3) << "\n\n";
                s << "[approachdist]\n0\n\n";
            }
            for (const auto& h : helds) {
                if (std::find(c.points.begin(), c.points.end(), h.point) == c.points.end()) continue;
                s << "[path]\n" << number(h.at.x - c.mid.x) << "\n" << number(h.at.y - c.mid.y) << "\n" << number(h.at.z - c.mid.z) << "\n" << number(std::fmod(h.h + 720, 360.0)) << "\n" << number(h.r) << "\n" << number(h.l) << "\n" << number(h.grade) << "\n" << number(h.grade) << "\n0\n" << number(h.w, 2) << "\n0\n0\n\n";
                if (h.lit) s << "[use_traffic_light]\n" << signals.points[static_cast<std::size_t>(h.point)].light << "\n\n", ++held;
            }
            std::ofstream f(sco_dir / (stem + ".sco"), std::ios::trunc);
            f << s.str();
            if (!f.flush()) throw std::runtime_error(cannot_write());
            f.close();
            c.id = put(tile_at(c.mid), sco_dir / (stem + ".sco"), c.mid, 0, 0, 0);
        }
        const auto head = [&](int point, const fs::path& sco, const V3& at, float yaw, float pitch, float bank) {
            const Key k = tile_at(at);
            const auto c = std::find_if(cs.begin(), cs.end(), [&](const Crossing& q) { return std::find(q.points.begin(), q.points.end(), point) != q.points.end(); });
            if (c == cs.end() || !tiles.count(k)) return;
            (void)put(k, sco, at, yaw, pitch, bank);
            auto& o = tiles[k].objects.back();
            o.varparent_id = c->id, o.string_line_count = 1, o.strings = {std::to_string(signals.points[static_cast<std::size_t>(point)].light)};
            ++posts;
        };
        for (const auto& l : lenses) {
            const auto p = std::find_if(signals.points.begin(), signals.points.end(), [&](const auto& q) { return q.name == l.point; });
            float yaw = 0, pitch = 0, bank = 0;
            bng::mat3_to_editor_euler(l.rot, yaw, pitch, bank);
            head(static_cast<int>(p - signals.points.begin()), lens_object(l.lamps), l.at, yaw, pitch, bank);
        }
        bool ours = false;
        for (const auto& [i, at] : post_at) {
            if (has_lenses.count(signals.points[static_cast<std::size_t>(i)].name)) continue;
            if (!ours && !routegen::write_signal_sco(sco_dir, look, post)) throw std::runtime_error(cannot_write());
            ours = true;
            V3 p = at.first; // (it looks at who comes)
            if (const double g = height(p); std::fabs(g - p.z) < 1.5) p.z = g;
            head(i, post_sco, p, static_cast<float>(std::fmod(at.second + 900, 360.0)), 0, 0);
        }
        char b[300];
        std::snprintf(b, sizeof(b), tr_lit("Semáforos: %d cruces, %d carriles que esperan la luz, %d semáforos puestos."), static_cast<int>(cs.size()), held, posts);
        rep.note(b);
        if (ours) rep.note(tr_lit("Los semáforos del nivel quedan como adorno apagado: al lado van los de Feditor, que sí se prenden. Borrá los que sobren en el editor."));
    }

    void lay(const Road& r) {
        const auto& ln = r.line;
        // its skin
        const bng::Material* m = level->material_for(r.material);
        if (!m && has_game) m = shared.find(r.material);
        const bool hidden = has_any(lower(r.material), {"invisible"});
        float tint[3]{1, 1, 1};
        std::string colour, opacity;
        if (m) {
            colour = m->stage0.color_map, opacity = m->stage0.opacity_map;
            for (int i = 0; i < 3; ++i) tint[i] = m->stage0.base_color[i];
        }
        Skin s;
        const bool game = !hidden && (!m || (!colour.empty() && !own(colour)));
        if (!hidden) {
            if (game && r.paint) { // (a line in plain grey would be worse than none)
                rep.lost(tr_lit("Calles"), r.material, tr_lit("Es un dibujo del juego base: no se copia."));
                return;
            }
            if (!m) rep.lost(tr_lit("Calles"), r.material, tr_lit("Su material es del juego base o falta: va asfalto liso."));
            s = skin(sli_dir, colour, opacity, tint, game || r.mesh ? 0 : 2, r.material.empty() ? "calle" : r.material, "asfalto");
        }
        const bool unseen = hidden || s.unseen;
        const bool cars = opt.traffic && r.drive > 0;
        if (unseen && !cars) return;
        ++n_roads;

        // its height: on the ground, or on what is laid there already, or where its nodes are when that is well over it
        const std::size_t n = ln.size();
        std::vector<double> along(n, 0), z(n), cant(n);
        for (std::size_t i = 1; i < n; ++i) along[i] = along[i - 1] + flat(ln[i - 1].p, ln[i].p);
        if (along.back() < 0.3) return;
        for (std::size_t i = 0; i < n; ++i) {
            const V3 &a = ln[i ? i - 1 : 0].p, &b = ln[(std::min)(i + 1, n - 1)].p;
            const double l = (std::max)(flat(a, b), 1e-6), rx = (b.y - a.y) / l, ry = -(b.x - a.x) / l, half = ln[i].w / 2;
            const V3& p = ln[i].p;
            if (r.mesh) {
                z[i] = p.z, cant[i] = (ln[i].up.x * rx + ln[i].up.y * ry) / ln[i].up.z;
                continue;
            }
            const auto at = [&](double d) {
                const double x = p.x + rx * d, y = p.y + ry * d, g = earth(x, y), on = p.z - g < 1 ? g : p.z;
                return road_z(x, y, on, 0.8, 0).value_or(on);
            };
            const double zl = at(-half), zc = at(0), zr = at(half);
            z[i] = (zl + zr + zc) / 3, cant[i] = half > 0.2 ? (zl - zr) / (2 * half) : 0;
        }
        if (!r.mesh) { // evened out over some metres: a wheel's every bump is not the road's
            const double reach = (std::clamp)(level->terrain ? level->terrain->square_size * 2.0 : 2.0, 2.0, 6.0);
            const auto even = [&](std::vector<double>& v) {
                std::vector<double> o(n);
                for (std::size_t i = 0; i < n; ++i) {
                    double sum = 0, w = 0;
                    const double d = (std::min)({reach, along[i], along.back() - along[i]}); // (its ends stay)
                    for (std::size_t k = i;; --k) {
                        if (along[i] - along[k] > d) break;
                        sum += v[k], w += 1;
                        if (!k) break;
                    }
                    for (std::size_t k = i + 1; k < n && along[k] - along[i] <= d; ++k) sum += v[k], w += 1;
                    o[i] = sum / w;
                }
                v = o;
            };
            even(z), even(cant);
        }
        const double up = r.mesh ? 0 : 0.015;
        const auto value = [&](const std::vector<double>& v, double d) {
            const auto it = std::lower_bound(along.begin(), along.end(), d);
            const auto i = static_cast<std::size_t>((std::clamp)(it - along.begin(), std::ptrdiff_t(1), static_cast<std::ptrdiff_t>(n) - 1));
            const double f = (std::clamp)((d - along[i - 1]) / (std::max)(along[i] - along[i - 1], 1e-9), 0.0, 1.0);
            return v[i - 1] + (v[i] - v[i - 1]) * f;
        };
        std::vector<double> widths(n), depths(n);
        std::vector<V3> line;
        for (std::size_t i = 0; i < n; ++i) widths[i] = ln[i].w, depths[i] = ln[i].depth, line.push_back(ln[i].p);
        const auto grade = [&](double d) {
            const double a = (std::max)(0.0, d - 1), b = (std::min)(along.back(), d + 1);
            return (value(z, b) - value(z, a)) / (std::max)(b - a, 1e-6);
        };
        // pieces: where it bends, where its height or its width does not follow one curve
        std::vector<Arc> arcs;
        for (const auto& whole : fit_arcs(line, 0.05, 40)) {
            std::vector<Arc> todo{whole};
            while (!todo.empty()) {
                const Arc a = todo.back();
                todo.pop_back();
                const double z0 = value(z, a.s0), z1 = value(z, a.s1), g0 = grade(a.s0) * a.l, g1 = grade(a.s1) * a.l;
                double worst = 0;
                for (int i = 1; i < 8; ++i) {
                    const double t = i / 8.0, q = z0 + g0 * t + (3 * (z1 - z0) - 2 * g0 - g1) * t * t + (2 * (z0 - z1) + g0 + g1) * t * t * t;
                    worst = (std::max)(worst, std::fabs(q - value(z, a.s0 + (a.s1 - a.s0) * t)));
                }
                if (a.l > 5 && (worst > 0.04 || std::fabs(value(widths, a.s1) - value(widths, a.s0)) > 0.6)) {
                    const auto [x, y] = split(a, 0.5);
                    todo.push_back(y), todo.push_back(x);
                    continue;
                }
                arcs.push_back(a);
            }
        }
        static const std::vector<Cut> kNone;
        const auto cut = cuts.find(r.o);
        const auto& of_lights = cars && cut != cuts.end() ? cut->second : kNone;
        for (const auto& c : of_lights)
            for (const double s : {c.a, c.b}) {
                const auto a = std::find_if(arcs.begin(), arcs.end(), [&](const Arc& q) { return s > q.s0 + 0.3 && s < q.s1 - 0.3; });
                if (a == arcs.end()) continue;
                const auto [x, y] = split(*a, (s - a->s0) / (a->s1 - a->s0));
                *a = x, arcs.insert(a + 1, y);
            }
        const Lanes all_lanes = cars ? lanes_of(*r.o, value(widths, along.back() / 2)) : Lanes{};
        double tile = r.o->raw.get("textureLength").as_number_lenient(5);
        if (!(tile > 0.05)) tile = 5;
        std::int32_t was = 0;
        Key was_tile{};
        for (const auto& a : arcs) {
            const Key k = tile_at(a.a);
            if (!tiles.count(k) || !wanted(a.a)) {
                was = 0;
                continue;
            }
            const double w = (std::max)(0.05, std::round(value(widths, (a.s0 + a.s1) / 2) * 10) / 10), deep = std::round(value(depths, (a.s0 + a.s1) / 2) * 10) / 10;
            Lanes lanes = all_lanes;
            for (const auto& c : of_lights)
                if (const double m = (a.s0 + a.s1) / 2; m > c.a && m < c.b) lanes.taken |= c.along ? 1 : 2;
            char key[140];
            std::snprintf(key, sizeof(key), "|%d|%.1f|%.1f|%.2f|%d|%d|%d|%d|%d|%d", lanes.taken, w, deep, tile, lanes.left, lanes.right, lanes.both, lanes.back, unseen, r.mesh * 2 + r.paint);
            spline::SplineDefinition d;
            const std::string id = lower(r.material) + "|" + s.file + key;
            fs::path sli;
            if (const auto it = slis.find(id); it != slis.end()) sli = it->second;
            else {
                const double h = w / 2;
                if (unseen) {
                    d.only_editor = true;
                    d.textures.push_back(skin(sli_dir, {}, {}, tint, 0, "via", "via").file), d.texture_alpha.push_back(0);
                    d.profiles.push_back({pt(-h, 0.02, 0, tile, 0), pt(h, 0.02, 1, tile, 0)});
                } else {
                    d.textures.push_back(s.file), d.texture_alpha.push_back(static_cast<std::uint8_t>(s.alpha));
                    d.profiles.push_back({pt(-h, 0, 0, tile, 0), pt(h, 0, 1, tile, 0)});
                    if (!r.paint) d.height_profiles.push_back({static_cast<float>(-h), static_cast<float>(h), 0, 0});
                    if (r.mesh) { // its sides and what is seen from below
                        const auto other = [&](const char* field) {
                            const std::string n2 = r.o->raw.get(field).as_string();
                            const bng::Material* q = n2.empty() ? nullptr : level->material_for(n2);
                            const float white[3]{1, 1, 1};
                            return skin(sli_dir, q ? q->stage0.color_map : std::string(), {}, q ? q->stage0.base_color : white, 0, n2.empty() ? "hormigon" : n2, "hormigon").file;
                        };
                        d.textures.push_back(other("sideMaterial")), d.textures.push_back(other("bottomMaterial"));
                        d.texture_alpha.resize(3, 0);
                        const double v = (std::max)(deep, 0.05), u = (std::max)(v / tile, 0.05);
                        d.profiles.push_back({pt(-h, -v, u, tile, 1), pt(-h, 0, 0, tile, 1)});
                        d.profiles.push_back({pt(h, 0, 0, tile, 1), pt(h, -v, u, tile, 1)});
                        d.profiles.push_back({pt(h, -v, 1, tile, 2), pt(-h, -v, 0, tile, 2)});
                    } else if (!r.paint && !s.clear) { // down into the ground beside it
                        d.profiles.push_back({pt(-h - 0.35, -0.3, 0.02, tile, 0), pt(-h, 0, 0, tile, 0)});
                        d.profiles.push_back({pt(h, 0, 1, tile, 0), pt(h + 0.35, -0.3, 0.98, tile, 0)});
                    }
                }
                add_lanes(d, lanes, w);
                sli = sli_of(r.material.empty() ? "calle" : r.material, d, id);
            }
            map::SplineInst q{};
            q.sli_path = sli;
            q.id = next_id++;
            const double z0 = value(z, a.s0) + up, z1 = value(z, a.s1) + up;
            q.position = {static_cast<float>(a.a.x), static_cast<float>(a.a.y), static_cast<float>(z0), 1.f};
            const double h = std::fmod(a.h + 720, 360.0);
            q.heading_deg = static_cast<float>(h), q.length = static_cast<float>(a.l), q.radius = static_cast<float>(a.r);
            q.start_grad = static_cast<float>(grade(a.s0) * 100), q.end_grad = static_cast<float>(grade(a.s1) * 100);
            q.is_spline_h = q.use_delta_height = true, q.delta_height = static_cast<float>(z1 - z0);
            q.cant_start = static_cast<float>(value(cant, a.s0) * 100), q.cant_end = static_cast<float>(value(cant, a.s1) * 100);
            const double over = z0 - earth(a.a.x, a.a.y);
            const bool hard = !r.mesh && !r.paint && !unseen && std::fabs(over) < 3;
            q.terrain_align = hard && !s.clear ? 1 : 0;
            if (!unseen) remember({q, w / 2, hard});
            if (lanes.taken) hold(q, lanes, w, a, of_lights);
            q.position.x -= static_cast<float>(k.first * kTile), q.position.y -= static_cast<float>(k.second * kTile);
            if (was) {
                q.prev_id = was;
                auto& of = tiles[was_tile].splines;
                if (const auto it = std::find_if(of.rbegin(), of.rend(), [&](const auto& x) { return x.id == was; }); it != of.rend()) it->next_id = q.id;
            }
            was = q.id, was_tile = k;
            tiles[k].splines.push_back(q);
            ++n_splines;
        }
    }
    // The ground has a point every 5 m only: where it would come up through a road it goes under it.
    void sink_ground() {
        for (auto& [k, g] : ground)
            for (int j = 0; j < 61; ++j)
                for (int i = 0; i < 61; ++i) {
                    float& z = g[static_cast<std::size_t>(j * 61 + i)];
                    if (const auto r = road_z(k.first * kTile + i * 5, k.second * kTile + j * 5, z, 3, 5, true); r && z > *r - 0.08) z = static_cast<float>(*r - 0.08);
                }
    }

    // ---- things ----
    struct Shape {
        std::shared_ptr<bng::ReadyMesh> mesh;
        V3 lo, hi;
        bool own = false, known = false;
    };
    std::map<std::string, Shape> shapes;
    // a name's file; the game takes a .cdae where the .dae is not there
    std::map<std::string, std::string> found;
    std::string find_shape(const std::string& known, const std::string& name) {
        if (!known.empty() || name.empty()) return known;
        const auto [it, now] = found.try_emplace(name);
        if (now)
            for (const std::string& base : {std::string(), level->info.dir + "/"}) {
                const std::string n = bng::Vfs::normalize(base + name);
                if (const auto c = n.substr(0, n.find_last_of('.')) + ".cdae"; it->second.empty() && vfs.exists(c)) it->second = c;
            }
        return it->second;
    }
    std::shared_ptr<bng::ReadyMesh> compiled(const std::string& path) { // (as make_ready_mesh does with a .dae)
        const auto b = vfs.read(path);
        const auto d = b ? read_cdae(*b) : std::nullopt;
        if (!d) return nullptr;
        auto m = std::make_shared<bng::ReadyMesh>();
        for (const auto& l : d->lods) {
            bng::ReadyMesh::Lod o;
            o.detail_size = l.detail_size;
            for (const auto& s : l.submeshes) {
                bng::ReadyMesh::Sub q;
                q.material = s.material;
                q.has_solid = true;
                const bng::Material* mt = level->material_for(s.material);
                if (!mt && has_game) mt = shared.find(s.material);
                if (mt) {
                    q.texture = mt->stage0.color_map, q.opacity = mt->stage0.opacity_map, q.alpha_mode = bng::alpha_mode_for(*mt), q.double_sided = mt->double_sided;
                    std::memcpy(q.base_color, mt->stage0.base_color, sizeof(q.base_color)), std::memcpy(q.solid, mt->stage0.base_color, sizeof(q.solid));
                }
                const auto base = static_cast<std::uint32_t>(o.vertices.size());
                for (const auto& v : s.vertices) {
                    o3d::Vertex x{};
                    std::memcpy(x.position, v.pos, sizeof(x.position)), std::memcpy(x.normal, v.normal, sizeof(x.normal)), std::memcpy(x.uv, v.uv0, sizeof(v.uv0));
                    o.vertices.push_back(x);
                }
                q.index_start = static_cast<std::uint32_t>(o.indices.size()), q.index_count = static_cast<std::uint32_t>(s.indices.size());
                for (const auto i : s.indices) o.indices.push_back(base + i);
                o.subs.push_back(std::move(q));
            }
            m->lods.push_back(std::move(o));
        }
        return m;
    }
    const Shape& shape_of(const std::string& path) {
        const auto [it, now] = shapes.try_emplace(path);
        Shape& s = it->second;
        if (!now) return s;
        s.own = own(path);
        auto m = path.ends_with(".cdae") ? compiled(path) : bng::make_ready_mesh(vfs, *level, has_game ? &shared : nullptr, path, 1.f);
        if (!m || m->lods.empty()) return s;
        s.lo = {1e9, 1e9, 1e9}, s.hi = {-1e9, -1e9, -1e9};
        for (const auto& v : m->lods[0].vertices) {
            s.lo = {(std::min)(s.lo.x, static_cast<double>(v.position[0])), (std::min)(s.lo.y, static_cast<double>(v.position[1])), (std::min)(s.lo.z, static_cast<double>(v.position[2]))};
            s.hi = {(std::max)(s.hi.x, static_cast<double>(v.position[0])), (std::max)(s.hi.y, static_cast<double>(v.position[1])), (std::max)(s.hi.z, static_cast<double>(v.position[2]))};
        }
        s.known = s.lo.x <= s.hi.x && std::isfinite(s.lo.x + s.hi.x + s.lo.z + s.hi.z);
        if (s.own) s.mesh = m; // (of the game's own only its size is kept)
        return s;
    }
    std::int32_t put(const Key& k, const fs::path& file, const V3& p, float yaw, float pitch, float bank) {
        const auto* sc = sco::load_sco(file);
        const bool over_sea = sc && sco::skip_terrain_add(*sc); // (the others count from the ground)
        map::MapObjectInst o{};
        o.id = next_id++;
        o.sco_path = file;
        o.position = {static_cast<float>(p.x - k.first * kTile), static_cast<float>(p.y - k.second * kTile), static_cast<float>(over_sea ? p.z : p.z - height(p)), 1.f};
        o.rotation_deg.x = yaw < 0 ? yaw + 360 : yaw, o.rotation_deg.y = pitch, o.rotation_deg.z = bank;
        tiles[k].objects.push_back(std::move(o));
        return tiles[k].objects.back().id;
    }
    std::map<std::string, fs::path> scos; // (shape, scale, solid) -> its file
    fs::path object_of(const std::string& path, const V3& scale, bool solid) {
        char key[80];
        std::snprintf(key, sizeof(key), "|%.4f|%.4f|%.4f|%d", scale.x, scale.y, scale.z, solid);
        const auto [it, now] = scos.try_emplace(path + key);
        if (!now) return it->second;
        const Shape& s = shape_of(path);
        const auto slash = path.find_last_of('/');
        const std::string leaf = path.substr(slash + 1), low = lower(leaf);
        if (!s.known) {
            rep.lost(tr_lit("Objetos"), leaf, s.own ? tr_lit("No se pudo leer su malla.") : has_game ? tr_lit("Es del juego base y no se pudo medir: queda afuera.") : tr_lit("Es del juego base: para poner algo de su tamaño, elegí la carpeta de BeamNG."));
            return it->second;
        }
        // one of its details: the finest that is not too much for OMSI
        std::vector<o3d::WritableMesh> meshes(1);
        struct Look {
            std::string file;
            int alpha = 0;
        };
        std::vector<Look> looks;
        std::vector<std::vector<int>> local(1); // material of a mesh -> look
        double level_area = 0, all_area = 0;
        const bool mirrored = scale.x * scale.y * scale.z < 0;
        const auto material = [&](int look) {
            auto& l = local.back();
            if (const auto f = std::find(l.begin(), l.end(), look); f != l.end()) return static_cast<std::uint16_t>(f - l.begin());
            o3d::Material q;
            q.texture = looks[static_cast<std::size_t>(look)].file;
            for (float& x : q.fixed.diffuse) x = 1.f;
            q.fixed.power = 5.f;
            meshes.back().materials.push_back(q);
            l.push_back(look);
            return static_cast<std::uint16_t>(l.size() - 1);
        };
        if (s.mesh) {
            std::size_t pick = 0;
            while (pick + 1 < s.mesh->lods.size() && s.mesh->lods[pick].indices.size() / 3 > 120000) ++pick;
            if (pick) rep.lost(tr_lit("Objetos"), leaf, tr_lit("Tiene demasiadas caras para OMSI: va su versión más simple."));
            const auto& L = s.mesh->lods[pick];
            for (const auto& sub : L.subs) {
                const auto path_of = [](const std::string& t) { return t.starts_with("vfs:") ? t.substr(4) : t; };
                const std::string tex = path_of(sub.texture);
                const Skin k = skin(sco_dir, tex, path_of(sub.opacity), tex.empty() && sub.has_solid ? sub.solid : sub.base_color, sub.alpha_mode, sub.material, "gris");
                if (k.unseen) continue;
                auto l = std::find_if(looks.begin(), looks.end(), [&](const Look& q) { return q.file == k.file; });
                if (l == looks.end()) looks.push_back({k.file, k.alpha}), l = looks.end() - 1;
                const int look = static_cast<int>(l - looks.begin());
                std::unordered_map<std::uint32_t, std::uint32_t> have[2];
                for (std::uint32_t i = sub.index_start; i + 2 < sub.index_start + sub.index_count; i += 3) {
                    if (meshes.back().vertices.size() > 30000) meshes.emplace_back(), local.emplace_back(), have[0].clear(), have[1].clear();
                    for (int back = 0; back < (sub.double_sided ? 2 : 1); ++back) {
                        std::uint32_t c[3];
                        for (int q = 0; q < 3; ++q) {
                            const auto v = L.indices[i + static_cast<std::uint32_t>(q)];
                            const auto [at, fresh] = have[back].try_emplace(v, static_cast<std::uint32_t>(meshes.back().vertices.size()));
                            if (fresh) {
                                o3d::Vertex o = L.vertices[v];
                                o.position[0] *= static_cast<float>(scale.x), o.position[1] *= static_cast<float>(scale.y), o.position[2] *= static_cast<float>(scale.z);
                                V3 nn{o.normal[0] / scale.x, o.normal[1] / scale.y, o.normal[2] / scale.z};
                                nn = nn * ((back ? -1 : 1) / (std::max)(length(nn), 1e-9));
                                o.normal[0] = static_cast<float>(nn.x), o.normal[1] = static_cast<float>(nn.y), o.normal[2] = static_cast<float>(nn.z);
                                meshes.back().vertices.push_back(o);
                            }
                            c[q] = at->second;
                        }
                        if ((back != 0) != mirrored) std::swap(c[1], c[2]);
                        o3d::TriangleU32 t{};
                        t.i0 = c[0], t.i1 = c[1], t.i2 = c[2], t.material = material(look);
                        meshes.back().triangles.push_back(t);
                    }
                }
            }
        } else { // the game's own: a plain box of its size
            rep.lost(tr_lit("Objetos"), leaf, tr_lit("Es del juego base: va una caja lisa del mismo tamaño."));
            const float grey[3]{0.78f, 0.77f, 0.74f};
            looks.push_back({skin(sco_dir, {}, {}, grey, 0, "caja", "gris").file, 0});
            const double x[2] = {(std::min)(s.lo.x * scale.x, s.hi.x * scale.x), (std::max)(s.lo.x * scale.x, s.hi.x * scale.x)}, y[2] = {(std::min)(s.lo.y * scale.y, s.hi.y * scale.y), (std::max)(s.lo.y * scale.y, s.hi.y * scale.y)},
                         z[2] = {(std::min)(s.lo.z * scale.z, s.hi.z * scale.z), (std::max)(s.lo.z * scale.z, s.hi.z * scale.z)};
            static constexpr int f[6][4] = {{0, 1, 5, 4}, {1, 3, 7, 5}, {3, 2, 6, 7}, {2, 0, 4, 6}, {4, 5, 7, 6}, {2, 3, 1, 0}};
            static constexpr float nn[6][3] = {{0, -1, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
            for (int q = 0; q < 6; ++q) {
                const auto b = static_cast<std::uint32_t>(meshes[0].vertices.size());
                for (int i = 0; i < 4; ++i) {
                    o3d::Vertex v{};
                    v.position[0] = static_cast<float>(x[f[q][i] & 1]), v.position[1] = static_cast<float>(y[(f[q][i] >> 1) & 1]), v.position[2] = static_cast<float>(z[f[q][i] >> 2]);
                    std::memcpy(v.normal, nn[q], sizeof(v.normal));
                    v.uv[0] = i == 1 || i == 2 ? 1.f : 0.f, v.uv[1] = i > 1 ? 0.f : 1.f;
                    meshes[0].vertices.push_back(v);
                }
                for (const auto& c : {std::array<std::uint32_t, 3>{b, b + 1, b + 2}, {b, b + 2, b + 3}}) {
                    o3d::TriangleU32 t{};
                    t.i0 = c[0], t.i1 = c[1], t.i2 = c[2], t.material = material(0);
                    meshes[0].triangles.push_back(t);
                }
            }
        }
        // what a bus runs into: its walls; or all of it is driven on
        o3d::WritableMesh walls;
        walls.z_up = true;
        for (const auto& m : meshes) {
            std::unordered_map<std::uint32_t, std::uint32_t> have;
            for (const auto& t : m.triangles) {
                const auto v = [&](std::uint32_t i) { return V3{m.vertices[i].position[0], m.vertices[i].position[1], m.vertices[i].position[2]}; };
                const V3 c = cross(v(t.i1) - v(t.i0), v(t.i2) - v(t.i0));
                const double l = length(c);
                all_area += l;
                if (c.z > 0.85 * l) level_area += l;
                if (!solid || c.z * c.z > 0.25 * l * l || walls.triangles.size() > 20000) continue;
                o3d::TriangleU32 w = t;
                w.material = 0;
                for (auto* i : {&w.i0, &w.i1, &w.i2}) {
                    const auto [at, now2] = have.try_emplace(*i, static_cast<std::uint32_t>(walls.vertices.size()));
                    if (now2) walls.vertices.push_back(m.vertices[*i]);
                    *i = at->second;
                }
                walls.triangles.push_back(w);
            }
        }
        const double sx = (s.hi.x - s.lo.x) * std::fabs(scale.x), sy = (s.hi.y - s.lo.y) * std::fabs(scale.y);
        const bool driven = solid && s.own && ((has_any(low, {"bridge", "ramp", "road", "street", "ground", "parking", "sidewalk", "pavement", "overpass", "tunnel", "floor", "platform", "driveway", "plaza", "puente", "calle", "suelo", "vereda", "cruce"}) && level_area > all_area * 0.12) ||
                                               (sx * sy > 60 && level_area > all_area * 0.42));
        const std::string stem = "o" + std::to_string(++n_shapes) + "_" + clean_name(leaf.substr(0, leaf.find_last_of('.')), 36);
        std::vector<std::string> files;
        for (auto& m : meshes) {
            if (m.triangles.empty()) continue;
            m.z_up = true;
            files.push_back(stem + (meshes.size() > 1 ? "_" + std::to_string(files.size()) : std::string()) + ".o3d");
            if (!o3d::write_o3d_file(sco_dir / "model" / files.back(), m)) throw std::runtime_error(cannot_write());
        }
        if (files.empty()) return it->second;
        const bool has_walls = solid && !driven && !walls.triangles.empty();
        if (has_walls) {
            walls.materials.push_back(meshes[0].materials.front());
            if (!o3d::write_o3d_file(sco_dir / "model" / (stem + "_c.o3d"), walls)) throw std::runtime_error(cannot_write());
        }
        std::ofstream o(sco_dir / (stem + ".sco"), std::ios::trunc);
        o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBeamNG\nFeditor\n\n";
        if (has_walls) o << "[collision_mesh]\n" << stem << "_c.o3d\n\n";
        for (std::size_t i = 0; i < files.size(); ++i) {
            o << "[mesh]\n" << files[i] << "\n\n";
            for (const int q : local[i])
                if (const auto& l = looks[static_cast<std::size_t>(q)]; l.alpha) o << "[matl]\n" << l.file << "\n0\n\n[matl_alpha]\n" << l.alpha << "\n\n";
        }
        o << "[fixed]\n\n[absheight]\n\n";
        if (!has_walls) o << "[nocollision]\n\n";
        if (driven) o << "[rendertype]\nsurface\n\n[surface]\n\n";
        o.close();
        if (!o) throw std::runtime_error(cannot_write());
        return it->second = sco_dir / (stem + ".sco");
    }
    void put_shape(const std::string& shape, const V3& p, const bng::Mat3& rot, V3 scale, bool solid) {
        const Key k = tile_at(p);
        if (!tiles.count(k) || !wanted(p)) {
            if (opt.radius_m <= 0) rep.lost(tr_lit("Objetos"), shape.substr(shape.find_last_of('/') + 1), tr_lit("Está afuera del terreno."));
            return;
        }
        // (sizes that are nearly the same share a model: nothing moves more than 2 cm by it)
        const Shape& whole = shape_of(shape);
        const double reach = whole.known ? (std::max)({1.0, length(whole.lo), length(whole.hi)}) : 1, step = (std::max)(0.0001, (std::min)(0.005, 0.04 / reach));
        for (double* c : {&scale.x, &scale.y, &scale.z}) *c = std::fabs(*c) < 0.001 ? 1 : std::round(*c / step) * step;
        const fs::path f = object_of(shape, scale, solid);
        if (f.empty()) return;
        float yaw = 0, pitch = 0, bank = 0;
        bng::mat3_to_editor_euler(rot, yaw, pitch, bank);
        put(k, f, p, yaw, pitch, bank);
        ++n_things;
    }
    void add_objects() {
        rep.stage(tr_lit("Los objetos"), 0.46f);
        std::size_t done = 0;
        for (const auto& o : level->objects) {
            rep.part(0.46f, 0.85f, done++, level->objects.size());
            if (o.deleted) continue;
            const V3 p{o.pos[0], o.pos[1], o.pos[2]}, s{o.scale[0], o.scale[1], o.scale[2]};
            if (o.cls == "TSStatic") {
                if (take_lenses(o)) continue;
                const std::string shape = find_shape(o.shape, o.raw.get("shapeName").as_string());
                if (shape.empty()) {
                    const std::string n = o.raw.get("shapeName").as_string();
                    rep.lost(tr_lit("Objetos"), n.substr(n.find_last_of('/') + 1), has_game ? tr_lit("Falta el archivo.") : tr_lit("Es del juego base: para poner algo de su tamaño, elegí la carpeta de BeamNG."));
                    continue;
                }
                put_shape(shape, p, o.rot, s, lower(o.raw.get("collisionType").as_string()) != "none");
            } else if (o.cls == "Prefab" || o.cls == "PrefabInstance") {
                for (const auto& c : prefab_of(o)) put_shape(c.shape, c.at, c.rot, c.scale, true);
            } else if (static const std::map<std::string, const char*> kNot{{"GroundCover", "Pasto suelto"}, {"ParticleEmitterNode", "Humo y partículas"}, {"SFXEmitter", "Sonidos"}, {"BeamNGTrigger", "Zonas con programa"}, {"BeamNGVehicle", "Vehículos puestos"}};
                       kNot.count(o.cls))
                rep.lost(tr_lit(kNot.at(o.cls)), o.cls, tr_lit("Todavía no se convierte."));
        }
        if (!level->decals.empty()) rep.lost(tr_lit("Dibujos en el suelo"), {}, tr_lit("Las calcomanías sueltas no se convierten."), static_cast<int>(level->decals.size()));
    }

    // ---- water: OMSI has one sheet to a tile, its four corners each as high as they want ----
    std::map<Key, std::array<float, 4>> water; // south-west, south-east, north-west, north-east
    void add_water() {
        struct Spot {
            double z = 0, weight = 0;
            V3 at;
        };
        std::map<Key, std::vector<Spot>> spots;
        std::map<Key, double> sea;
        const auto wet = [&](const V3& p, double area) { // counted where the ground is under it
            const Key k = tile_at(p);
            if (tiles.count(k) && wanted(p) && height(p) < p.z - 0.02) spots[k].push_back({p.z, area, p});
        };
        for (const auto& o : level->objects) {
            if (o.deleted) continue;
            const V3 p{o.pos[0], o.pos[1], o.pos[2]};
            if (o.cls == "WaterPlane") {
                for (const auto& [k, g] : ground)
                    if (*std::min_element(g.begin(), g.end()) < p.z) sea[k] = sea.count(k) ? (std::max)(sea[k], p.z) : p.z;
            } else if (o.cls == "WaterBlock") {
                const int nx = (std::clamp)(static_cast<int>(std::fabs(o.scale[0]) / 10) + 1, 1, 1000), ny = (std::clamp)(static_cast<int>(std::fabs(o.scale[1]) / 10) + 1, 1, 1000);
                for (int j = 0; j < ny; ++j)
                    for (int i = 0; i < nx; ++i) {
                        const double x = ((i + 0.5) / nx - 0.5) * o.scale[0], y = ((j + 0.5) / ny - 0.5) * o.scale[1];
                        wet({p.x + o.rot[0] * x + o.rot[1] * y, p.y + o.rot[3] * x + o.rot[4] * y, p.z}, 1);
                    }
            } else if (o.cls == "River") {
                for (const auto& n : bend(read_nodes(o.raw.get("nodes"), true), false, 10)) wet(n.p, (std::max)(1.0, n.w / 10));
            }
        }
        for (const auto& [k, z] : sea) water[k].fill(static_cast<float>(z));
        int mixed = 0;
        for (const auto& [k, of] : spots) {
            if (sea.count(k)) continue;
            // a plane through them; level when they are
            double w = 0, mx = 0, my = 0, mz = 0, lo = 1e9, hi = -1e9;
            for (const auto& s : of) w += s.weight, mx += s.at.x * s.weight, my += s.at.y * s.weight, mz += s.z * s.weight, lo = (std::min)(lo, s.z), hi = (std::max)(hi, s.z);
            mx /= w, my /= w, mz /= w;
            double a = 0, b = 0, xx = 1, yy = 1, xy = 0, xz = 0, yz = 0;
            for (const auto& s : of) {
                const double x = s.at.x - mx, y = s.at.y - my, z = s.z - mz;
                xx += x * x * s.weight, yy += y * y * s.weight, xy += x * y * s.weight, xz += x * z * s.weight, yz += y * z * s.weight;
            }
            if (const double det = xx * yy - xy * xy; hi - lo > 0.02 && det > 0.01 * xx * yy) a = (xz * yy - yz * xy) / det, b = (yz * xx - xz * xy) / det;
            else if (hi - lo > 0.02) a = xz / (xx + yy), b = yz / (xx + yy); // (along a straight river)
            double off = 0;
            for (const auto& s : of) off = (std::max)(off, std::fabs(mz + a * (s.at.x - mx) + b * (s.at.y - my) - s.z));
            if (off > 0.5) ++mixed;
            for (int c = 0; c < 4; ++c) water[k][static_cast<std::size_t>(c)] = static_cast<float>((std::clamp)(mz + a * ((k.first + c % 2) * kTile - mx) + b * ((k.second + c / 2) * kTile - my), lo - 5, hi + 5));
        }
        // land that lies lower than the water beside it
        int flooded = 0;
        for (const auto& [k, h] : water) {
            if (sea.count(k)) continue;
            std::size_t under = 0;
            for (int i = 0; i < 3721; ++i) {
                const double u = i % 61 / 60.0, v = i / 61 / 60.0;
                under += ground[k][static_cast<std::size_t>(i)] < (h[0] * (1 - u) + h[1] * u) * (1 - v) + (h[2] * (1 - u) + h[3] * u) * v ? 1 : 0;
            }
            double have = 0;
            for (const auto& s : spots[k]) have += s.weight;
            if (static_cast<double>(under) * 25 > have * 100 * 2 + 2000) ++flooded;
        }
        if (mixed) rep.lost(tr_lit("Agua"), {}, tr_lit("En un tile hay aguas de distinta altura: en OMSI queda una sola."), mixed);
        if (flooded) rep.lost(tr_lit("Agua"), {}, tr_lit("En OMSI el agua ocupa el tile entero: puede inundar terreno bajo que estaba seco. Miralo en el editor."), flooded);
    }
    void write_water(const fs::path& tile, const std::array<float, 4>& h) { // beside the tile, and said in it after [terrain]
        {
            std::ofstream o(fs::path(tile).concat(".water"), std::ios::binary | std::ios::trunc);
            const std::int32_t v = 1;
            o.write(reinterpret_cast<const char*>(&v), 4), o.write(reinterpret_cast<const char*>(h.data()), 16);
            if (!o) throw std::runtime_error(cannot_write());
        }
        std::ifstream in(tile, std::ios::binary);
        std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        const bool two = raw.size() > 1 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE;
        const auto wide = [&](const std::string& s) {
            std::string w;
            for (const char c : s) {
                w += c;
                if (two) w += '\0';
            }
            return w;
        };
        if (raw.find(wide("[water]")) != std::string::npos) return;
        auto at = raw.find(wide("[terrain]"));
        if (at == std::string::npos) at = raw.size();
        else
            for (int i = 0; i < 3; ++i) {
                if (i && raw.compare(at, wide("[").size(), wide("[")) == 0) break;
                const auto e = raw.find(wide("\n"), at);
                if (e == std::string::npos) {
                    at = raw.size();
                    break;
                }
                at = e + wide("\n").size();
            }
        raw.insert(at, wide("[water]\r\n\r\n\r\n"));
        std::ofstream o(tile, std::ios::binary | std::ios::trunc);
        o.write(raw.data(), static_cast<std::streamsize>(raw.size()));
        if (!o) throw std::runtime_error(cannot_write());
    }

    // ---- lights: each a thing without a body ----
    int n_lights = 0;
    void add_lights() {
        for (const auto& o : level->objects) {
            if (o.deleted || (o.cls != "PointLight" && o.cls != "SpotLight")) continue;
            const V3 p{o.pos[0], o.pos[1], o.pos[2]};
            const Key k = tile_at(p);
            if (!tiles.count(k) || !wanted(p)) continue;
            const bool spot = o.cls == "SpotLight";
            const double reach = (std::clamp)(o.raw.get(spot ? "range" : "radius").as_number_lenient(10), 1.0, 60.0);
            int c[3]{255, 255, 255};
            if (const auto& q = o.raw.get("color"); q.size() >= 3)
                for (std::size_t i = 0; i < 3; ++i) c[i] = static_cast<int>(std::lround((std::clamp)(q[i].as_number(1), 0.0, 1.0) * 15) * 17);
            const int inner = (std::clamp)(static_cast<int>(o.raw.get("innerAngle").as_number_lenient(40)), 1, 170), outer = (std::clamp)(static_cast<int>(o.raw.get("outerAngle").as_number_lenient(60)), inner, 178);
            char n[90];
            std::snprintf(n, sizeof(n), "luz_%s%02x%02x%02x_%d_%d_%d", spot ? "foco_" : "", c[0], c[1], c[2], static_cast<int>(reach), spot ? inner : 0, spot ? outer : 0);
            const fs::path f = sco_dir / (std::string(n) + ".sco");
            if (!fs::exists(f)) {
                std::ofstream s(f, std::ios::trunc);
                // (it looks along its own y; it comes on with the street lamps)
                s << "[friendlyname]\n" << n << "\n\n[groups]\n2\nBeamNG\nFeditor\n\n[light_enh_2]\n0\n0\n0\n0\n" << (spot ? 1 : 0) << "\n" << (spot ? 0 : -1) << "\n0\n" << (spot ? 0 : 1) << "\n" << (spot ? 1 : 0) << "\n" << (spot ? 0 : 1) << "\n" << (spot ? 0 : 2) << "\n" << c[0] << "\n" << c[1] << "\n" << c[2]
                  << "\n0.4\n" << (spot ? inner : 160) << "\n" << (spot ? outer : 200) << "\nNightlightA\n1.5\n0.3\n1\n1\n0.2\n\n\n[maplight]\n0\n" << (spot ? number(reach * 0.3, 2) : "0") << "\n0\n"
                  << number(c[0] / 255.0, 3) << "\n" << number(c[1] / 255.0, 3) << "\n" << number(c[2] / 255.0, 3) << "\n" << number((std::clamp)(reach * 0.3, 1.0, 8.0), 2) << "\n\n[absheight]\n\n[nocollision]\n\n";
                if (!s) throw std::runtime_error(cannot_write());
            }
            float yaw = 0, pitch = 0, bank = 0;
            bng::mat3_to_editor_euler(o.rot, yaw, pitch, bank);
            put(k, f, p, yaw, pitch, bank);
            ++n_lights;
        }
        if (n_lights) {
            char b[160];
            std::snprintf(b, sizeof(b), tr_lit("%d luces: en OMSI se prenden de noche, con los faroles."), n_lights);
            rep.note(b);
        }
    }

    // ---- forest: trees as OMSI's own, the rest as things ----
    struct Tree {
        fs::path sco;
        std::string tex;
    };
    void add_forest() {
        if (level->forest.empty()) return;
        rep.stage(tr_lit("Los árboles"), 0.86f);
        std::vector<Tree> leaf, fir;
        bool plain_trees = false;
        for (int i = 1; i <= 13; ++i) {
            char n[40];
            std::snprintf(n, sizeof(n), i > 10 ? "fir_medium_%02d.sco" : "tree_medium_%02d.sco", i > 10 ? i - 10 : i);
            const auto f = opt.omsi_root / "Sceneryobjects" / "Trees_MC" / n;
            std::error_code ec;
            if (!fs::exists(f, ec)) continue;
            if (const auto* sc = sco::load_sco(f); sc && sc->tree.valid) (i > 10 ? fir : leaf).push_back({f, sc->tree.texture});
        }
        for (auto& t : level->forest_types) t.shape_file = find_shape(t.shape_file, t.raw.get("shapeFile").as_string());
        struct Kind {
            bool tree = false, fir = false;
            double high = 8;
        };
        std::vector<Kind> kinds(level->forest_types.size());
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            const auto& t = level->forest_types[i];
            const std::string n = lower(t.name + " " + t.shape_file.substr(t.shape_file.find_last_of('/') + 1));
            auto& k = kinds[i];
            k.tree = has_any(n, kTreeWords), k.fir = has_any(n, kFirWords);
            if (!k.tree) continue;
            if (!t.shape_file.empty())
                if (const auto& s = shape_of(t.shape_file); s.known) k.high = (std::max)(0.3, s.hi.z);
                else rep.lost(tr_lit("Árboles"), t.name, tr_lit("No se pudo medir: va de 8 m de alto."));
            else k.high = has_any(n, {"bush", "shrub", "hedge"}) ? 1.5 : 8, rep.lost(tr_lit("Árboles"), t.name, tr_lit("No se pudo medir: va con un alto común."));
        }
        if (leaf.empty() && std::any_of(kinds.begin(), kinds.end(), [](const Kind& k) { return k.tree; })) leaf.push_back(own_tree(false)), fir.push_back(own_tree(true)), plain_trees = true;
        if (fir.empty()) fir = leaf;
        std::size_t done = 0;
        for (const auto& f : level->forest) {
            rep.part(0.86f, 0.91f, done++, level->forest.size());
            if (f.deleted || f.type < 0 || static_cast<std::size_t>(f.type) >= kinds.size()) continue;
            const auto& t = level->forest_types[static_cast<std::size_t>(f.type)];
            const Kind& k = kinds[static_cast<std::size_t>(f.type)];
            const V3 p{f.pos[0], f.pos[1], f.pos[2]};
            if (!k.tree) {
                if (t.shape_file.empty()) rep.lost(tr_lit("Objetos"), t.name, tr_lit("Es del juego base: para poner algo de su tamaño, elegí la carpeta de BeamNG."));
                else put_shape(t.shape_file, p, f.rot, {f.scale, f.scale, f.scale}, true);
                continue;
            }
            const Key at = tile_at(p);
            if (!wanted(p)) continue;
            if (!tiles.count(at)) {
                rep.lost(tr_lit("Árboles"), t.name, tr_lit("Está afuera del terreno."));
                continue;
            }
            const auto& of = k.fir ? fir : leaf;
            const auto& tree = of[static_cast<std::size_t>(f.type) % of.size()];
            const double h = (std::clamp)(k.high * f.scale, 0.3, 60.0);
            double yaw = std::fmod(720 - bng::mat3_heading(f.rot) * 180 / kPi, 360.0);
            ++n_trees;
            put(at, tree.sco, p, static_cast<float>(yaw), 0, 0);
            auto& o = tiles[at].objects.back();
            o.obj_type = 4, o.tree_texture = tree.tex, o.tree_height = static_cast<float>(h), o.tree_aspect = 0.8f;
            o.string_line_count = 3, o.strings = {tree.tex, number(h, 2), "0.80"};
        }
        if (n_trees) rep.note(plain_trees ? tr_lit("Los árboles son dibujos simples de Feditor, del alto que tenían.") : tr_lit("Los árboles son los de OMSI (Trees_MC), del alto que tenían."));
        if (n_trees > 20000) rep.note(tr_lit("Son muchos árboles para OMSI: si va lento, importá una parte del nivel."));
    }
    Tree own_tree(bool fir) { // where OMSI's own are not installed
        const std::string stem = fir ? "arbol_pino" : "arbol_hoja";
        if (!write_dds(sco_dir / "texture" / (stem + ".dds"), drawn_tree(fir))) throw std::runtime_error(cannot_write());
        std::ofstream o(sco_dir / (stem + ".sco"), std::ios::trunc);
        o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBeamNG\nFeditor\n\n[tree]\n" << stem << ".dds\n5\n20\n0.8\n0.8\n\n[fixed]\n\n";
        if (!o) throw std::runtime_error(cannot_write());
        return {sco_dir / (stem + ".sco"), stem + ".dds"};
    }

    // ---- where one starts ----
    void add_entries() {
        rep.stage(tr_lit("Los puntos de entrada"), 0.92f);
        std::vector<map::EntryPoint> eps;
        const auto add = [&](const bng::SceneObject& o, const std::string& title) {
            const V3 p{o.pos[0], o.pos[1], o.pos[2]};
            const Key k = tile_at(p);
            if (!tiles.count(k)) return;
            const double g = height(p), near_ground = road_z(p.x, p.y, p.z, 2.5, 0).value_or(g), z = std::fabs(p.z - near_ground) < 2.5 ? near_ground + 0.1 : p.z;
            const double h = std::fmod(540 - bng::mat3_heading(o.rot) * 180 / kPi, 360.0); // (a vehicle looks along the sphere's -y)
            map::EntryPoint q;
            q.type = static_cast<std::int32_t>(eps.size());
            q.id = put(k, opt.omsi_root / "Sceneryobjects" / "Generic" / "entrypoint_bus.sco", {p.x, p.y, z}, static_cast<float>(h), 0, 0);
            q.position_local = {static_cast<float>(p.x - k.first * kTile), static_cast<float>(p.y - k.second * kTile), static_cast<float>(z), 1.f};
            q.rotation_quat = {0.f, static_cast<float>(std::sin(h * kPi / 360)), 0.f, static_cast<float>(std::cos(h * kPi / 360))};
            q.category = map::get_kachel_index_with_coord(global, k.first, k.second);
            q.name = one_line(title);
            eps.push_back(q);
        };
        std::set<const bng::SceneObject*> had;
        for (const auto& s : level->info.spawn_points)
            if (const auto* o = level->find_named(s.object_name); o && o->has_pos && had.insert(o).second) { // (a name out of the game's own texts is no name)
                const auto& t = s.translation_id;
                add(*o, t.empty() || (t.find('.') != std::string::npos && t.find(' ') == std::string::npos) ? s.object_name : t);
            }
        for (const auto& o : level->objects)
            if (!o.deleted && o.has_pos && o.cls == "SpawnSphere" && had.insert(&o).second && eps.size() < 60) add(o, o.raw.get("feditorName").is_string() ? o.raw.get("feditorName").as_string() : o.name.empty() ? "Spawn" : o.name);
        if (eps.empty()) return rep.note(tr_lit("El nivel no tiene puntos de aparición: agregá uno de entrada en el editor."));
        if (!map::save_global_entrypoints(map_dir / "global.cfg", eps)) throw std::runtime_error(cannot_write());
        n_entries = static_cast<int>(eps.size());
    }

    void save() {
        rep.stage(tr_lit("Guardando el mapa"), 0.94f);
        std::size_t done = 0;
        for (auto& [k, t] : tiles) {
            rep.part(0.94f, 0.99f, done++, tiles.size());
            if (!map::write_terrain_heights(t.path, ground[k]) || !map::write_tile_map_file(t.path, t, opt.omsi_root)) throw std::runtime_error(cannot_write());
            if (const auto w = water.find(k); w != water.end()) write_water(t.path, w->second);
        }
        map::invalidate_map_tile_cache();
        spline::invalidate_sli_cache();
    }

    void run() {
        if (const auto why = map::invalid_map_folder_reason(opt.omsi_root, opt.folder); !why.empty()) throw std::runtime_error(tr_lit(why.c_str()));
        read();
        choose_tiles();
        make_map();
        make_ground();
        make_layers();
        add_roads();
        add_objects();
        add_signals();
        add_forest();
        add_water();
        add_lights();
        add_entries();
        save();
        char b[300];
        std::snprintf(b, sizeof(b), tr_lit("%d tiles, %d calles en %d splines, %d objetos de %d modelos, %d árboles, %d puntos de entrada."), static_cast<int>(tiles.size()), n_roads, n_splines, n_things, n_shapes, n_trees, n_entries);
        rep.note(b);
        if (opt.traffic && n_roads) rep.note(tr_lit("El tránsito de OMSI sigue cada calle, pero no dobla en las esquinas: los cruces se ponen a mano en el editor."));
        std::lock_guard<std::mutex> lk(rep.pr.mu);
        rep.pr.out = map_dir / "global.cfg";
    }
    void undo() const { // (only what this run made)
        if (!created) return;
        std::error_code ec;
        for (const auto& d : {map_dir, sco_dir, sli_dir})
            if (!d.empty()) (void)map::elsewhere::remove_tree(opt.omsi_root, d, ec); // (the map may be on another disk)
        for (const auto& t : textures) fs::remove(t, ec);
    }
};

} // namespace

std::vector<LevelChoice> list_levels(const fs::path& source) {
    std::vector<LevelChoice> r;
    bng::Vfs v;
    if (!mount_source(v, source)) return r;
    for (const auto& l : bng::discover_levels(v, true)) r.push_back({l.name, l.title, l.size[0]});
    return r;
}

void run_import(const ImportOptions& opt, Progress& pr) {
    In i(opt, pr);
    try {
        i.run();
        pr.ok = true;
    } catch (const Stopped&) {
        i.undo();
    } catch (const std::exception& e) {
        log::warn(std::string("beamng map: ") + e.what());
        i.undo();
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.error = e.what();
    }
    i.rep.finish();
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::beamng_map
