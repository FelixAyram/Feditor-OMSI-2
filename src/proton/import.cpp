#include "omsi/proton_map.hpp"

#include "gfx/dx12/dx12_texture.hpp"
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
#include "omsi/tt_hof.hpp"
#include "omsi/tt_loader.hpp"
#include "proton/files.hpp"
#include "routegen/art.hpp"
#include "ui/i18n.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <memory>
#include <numeric>
#include <queue>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace omsi::proton {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using ui::i18n::tr_lit;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTile = 300;
using Key = std::pair<int, int>;

double flat(const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
double heading(const V3& a, const V3& b) { return std::atan2(b.x - a.x, b.y - a.y) * 180.0 / kPi; }
double wrap(double d) {
    d = std::fmod(d + 180.0, 360.0);
    return d < 0 ? d + 180.0 : d - 180.0;
}
Key tile_at(const V3& p) { return {static_cast<int>(std::floor(p.x / kTile)), static_cast<int>(std::floor(p.y / kTile))}; }
V3 middle(const Mesh3& m) {
    V3 lo{1e18, 1e18, 1e18}, hi{-1e18, -1e18, -1e18};
    for (const auto& p : m.v) lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z)};
    return {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, lo.z};
}
std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

struct Entry {
    std::string name;
    V3 p;
    double h = 0;
};
struct Halt {
    std::string name;
    V3 p;            // the middle of where the bus stands
    double h = 0;    // the way it goes there
    bool left = false;
    V3 wait;         // where people stand
    int people = 8;
    std::int32_t id = 0;
    int tile = 0;
};
struct Piece { // an invisible street laid along a way
    std::int32_t id = 0;
    double length = 0, s = 0;
    int tile = 0;
};

struct In {
    const ImportOptions& opt;
    Progress& pr;
    fs::path base, models, pictures, map_dir, sco_dir;
    std::vector<Mesh3> solid;           // what is drawn; its materials' numbers in `mats`
    std::vector<Mat3> mats;
    std::unordered_map<std::string, std::vector<V3>> dots; // "xxAuto1" -> its places in order
    std::unordered_map<std::string, V3> trigger;           // of a stop: its middle
    std::unordered_map<std::string, double> trigger_way;   // and the way its longer side runs
    std::vector<std::pair<V3, int>> trees;
    std::map<std::string, std::vector<Mesh3>> gps;          // by entry's name
    std::vector<Entry> entries;
    std::vector<Halt> halts;
    map::GlobalMap global;
    std::map<Key, map::MapTileData> tiles;
    std::map<Key, std::vector<float>> ground;
    std::int32_t next_id = 1;

    void stage(const std::string& s, float f) {
        log::info("proton import: " + s);
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.stage = s;
        pr.frac = f;
    }
    void note(const std::string& s) {
        log::info("proton import: " + s);
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.notes.push_back(s);
    }
    static double number(const std::string& s) {
        try {
            return s.empty() ? 0.0 : std::stod(s);
        } catch (...) {
            return 0.0;
        }
    }
    static bool inside(const fs::path& p) { // (a name out of a downloaded file: nothing above the map's folder)
        return !p.is_absolute() && !p.has_root_name() && std::none_of(p.begin(), p.end(), [](const fs::path& c) { return c == ".."; });
    }

    void read() {
        stage(tr_lit("Leyendo el mapa..."), 0.03f);
        const Ini ini = read_ini(opt.map_txt);
        const auto dir = fs::u8path(ini.get("map", "basedir")), md = fs::u8path(ini.get("map", "modelsdir")), tx = fs::u8path(ini.get("map", "textures", "textures"));
        if (dir.empty() || !inside(dir) || !inside(md) || !inside(tx)) throw std::runtime_error(tr_lit("Ese archivo no es un mapa de Proton (.map.txt)."));
        base = opt.map_txt.parent_path() / dir;
        models = base / "tiles" / md, pictures = base / tx;
        std::error_code ec;
        std::vector<fs::path> list;
        for (const auto& e : fs::directory_iterator(models, ec))
            if (e.is_regular_file() && lower(path_utf8(e.path().extension())) == ".3ds") list.push_back(e.path());
        std::sort(list.begin(), list.end());
        if (list.empty()) throw std::runtime_error(tr_lit("El mapa de Proton está vacío."));

        // the places first: which names are only there to say where
        const auto prefixes = [&](const char* sub) {
            std::vector<std::pair<std::string, Ini>> r;
            for (const auto& e : fs::directory_iterator(models / sub, ec))
                if (e.is_regular_file() && lower(path_utf8(e.path().extension())) == ".txt") {
                    Ini i = read_ini(e.path());
                    if (const auto p = i.get("from_3d", "prefix"); !p.empty()) r.push_back({p, std::move(i)});
                }
            return r;
        };
        const auto stops = prefixes("busstops");
        for (const auto& [p, i] : prefixes("aivehicles")) cars.push_back(p);
        // (or the way's places written in the file itself, one [number] each)
        for (const auto& e : fs::directory_iterator(models / "aivehicles", ec)) {
            if (!e.is_regular_file() || lower(path_utf8(e.path().extension())) != ".txt") continue;
            const Ini i = read_ini(e.path());
            if (!i.get("from_3d", "prefix").empty() || i.get("automatic_setup", "enabled", "1") == "0") continue;
            std::map<int, V3> at;
            for (const auto& [n, k] : i.s) {
                const auto x = k.find("posx"), y = k.find("posy"), z = k.find("posz");
                if (n.empty() || !std::all_of(n.begin(), n.end(), [](unsigned char c) { return std::isdigit(c) != 0; }) || n.size() > 6 || x == k.end() || z == k.end()) continue;
                at[std::atoi(n.c_str())] = {number(x->second), number(z->second), y == k.end() ? 0.0 : number(y->second)};
            }
            if (at.size() < 2) continue;
            const std::string id = "\n" + path_utf8(e.path().filename());
            auto& d = dots[id];
            for (const auto& [n, v] : at) d.push_back(v);
            if (i.get("automatic_setup", "reverse", "0") == "1") std::reverse(d.begin(), d.end());
            if (i.get("automatic_setup", "loop", "0") == "1") d.push_back(d.front());
            cars.push_back(id);
        }
        std::set<std::string> known;
        for (const auto& [p, i] : stops) known.insert(p);
        for (const auto& p : cars) known.insert(p);
        for (const char* sub : {"aipeople", "aitrains", "trafficlights"})
            for (const auto& [p, i] : prefixes(sub)) known.insert(p);

        std::map<std::string, std::map<int, V3>> numbered;
        for (const auto& f : list) {
            if (pr.cancel) return;
            File3ds d;
            if (!read_3ds(f, d)) {
                note(std::string(tr_lit("No se pudo leer el mapa.")) + " " + path_utf8(f.filename()));
                continue;
            }
            const int m0 = static_cast<int>(mats.size());
            mats.insert(mats.end(), d.mats.begin(), d.mats.end());
            for (auto& m : d.meshes) {
                const std::string n = lower(m.name);
                const auto dot = m.name.rfind('.');
                if (dot != std::string::npos && known.count(m.name.substr(0, dot))) {
                    numbered[m.name.substr(0, dot)][std::atoi(m.name.c_str() + dot + 1)] = middle(m);
                    continue;
                }
                if (n.size() > 8 && n.ends_with("_trigger") && known.count(m.name.substr(0, m.name.size() - 8))) {
                    const auto id = m.name.substr(0, m.name.size() - 8);
                    trigger[id] = middle(m);
                    double best = 0;
                    for (const auto& t : m.t)
                        for (int i = 0; i < 3; ++i) {
                            const V3 &a = m.v[t[static_cast<std::size_t>(i)]], &b = m.v[t[static_cast<std::size_t>((i + 1) % 3)]];
                            if (std::fabs(a.z - b.z) < 0.05 && square_side(m, a, b) && flat(a, b) > best) best = flat(a, b), trigger_way[id] = heading(a, b);
                        }
                    continue;
                }
                if (const auto g = n.find("_gps_"); g != std::string::npos) {
                    const auto e = m.name.find('_', g + 5);
                    gps[m.name.substr(g + 5, e == std::string::npos ? e : e - g - 5)].push_back(std::move(m));
                    continue;
                }
                if (const auto t = n.find("_utree"); t != std::string::npos) {
                    trees.push_back({middle(m), std::atoi(n.c_str() + t + 6)});
                    continue;
                }
                if (n.find("_trigger") != std::string::npos || n.find("_low_speed_zone_") != std::string::npos || n.find("_force_exit_") != std::string::npos ||
                    n.find("_additive_") != std::string::npos || (n.find("_invisible_") != std::string::npos && n.find("_gencol_") == std::string::npos) || m.t.empty())
                    continue;
                for (auto& k : m.mat)
                    if (k >= 0) k += m0;
                solid.push_back(std::move(m));
            }
        }
        for (auto& [p, of] : numbered)
            for (const auto& [i, v] : of) dots[p].push_back(v);

        // where the bus can start
        const Ini en = read_ini(models / "entrypoints.txt");
        for (const auto& [n, k] : en.s) {
            if (!n.starts_with("entrypoint")) continue;
            const auto get = [&](const char* q) {
                const auto it = k.find(q);
                return it == k.end() ? std::string() : it->second;
            };
            entries.push_back({get("name"), {number(get("posx")), number(get("posz")), number(get("posy"))}, number(get("roty"))});
        }
        for (const auto& [p, i] : stops) {
            const auto t = trigger.find(p);
            if (t == trigger.end()) continue;
            Halt h;
            h.name = i.get("busstop", "name", p);
            h.p = t->second;
            h.left = i.get("busstop", "isleft") == "1";
            h.people = (std::clamp)(static_cast<int>(number(i.get("busstop", "paxamount", "8"))), 0, 40);
            h.h = trigger_way.count(p) ? trigger_way[p] : 0;
            V3 w;
            const auto& d = dots[p];
            for (const auto& q : d) w.x += q.x, w.y += q.y, w.z += q.z;
            if (!d.empty()) {
                w = {w.x / static_cast<double>(d.size()), w.y / static_cast<double>(d.size()), w.z / static_cast<double>(d.size())};
                // people wait on its right (or left): that says which way along its longer side it goes
                const double k = h.h * kPi / 180, side = (w.x - h.p.x) * std::cos(k) - (w.y - h.p.y) * std::sin(k);
                if ((side < 0) != h.left) h.h = wrap(h.h + 180);
                h.wait = w;
            } else {
                const double k = h.h * kPi / 180, s = h.left ? -3.5 : 3.5;
                h.wait = {h.p.x + std::cos(k) * s, h.p.y - std::sin(k) * s, h.p.z};
            }
            h.p.z = h.wait.z;
            halts.push_back(std::move(h));
        }
    }
    std::vector<std::string> cars; // prefixes
    // a box's edge, not the diagonal of a side: another corner stands square to it
    static bool square_side(const Mesh3& m, const V3& a, const V3& b) {
        for (const auto& c : m.v) {
            const double l = flat(a, c);
            if (l > 0.2 && std::fabs((b.x - a.x) * (c.x - a.x) + (b.y - a.y) * (c.y - a.y)) < 0.02 * l * flat(a, b)) return true;
        }
        return false;
    }

    // The map's own ground, a sheet of grass or earth: the tiles' terrain takes its shape and its place.
    [[nodiscard]] static bool is_soil(const Mesh3& m) {
        const std::string n = lower(m.name);
        bool named = false;
        for (const char* k : {"grass", "terrain", "terreno", "terrein", "ground", "grama", "gramado", "pasto", "dirt_", "terra_", "suelo", "relevo"}) named = named || n.find(k) != std::string::npos;
        if (!named || n.find("_transparent_") != std::string::npos) return false;
        double level = 0, all = 0;
        for (const auto& t : m.t) {
            const V3 &a = m.v[t[0]], &b = m.v[t[1]], &c = m.v[t[2]];
            const double nx = (b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y), ny = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z), nz = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            all += std::sqrt(nx * nx + ny * ny + nz * nz), level += std::fabs(nz);
        }
        return all / 2 > 2000 && level > all * 0.6;
    }
    // ---- the ground under it all ----
    std::vector<Mesh3> soil;
    void make_ground() {
        const auto rasterize = [&](const Mesh3& m, std::map<Key, std::vector<float>>& g, double steep = 0.6) {
            for (const auto& t : m.t) {
                const V3 &a = m.v[t[0]], &b = m.v[t[1]], &c = m.v[t[2]];
                const double nx = (b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y), ny = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z), nz = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                if (std::fabs(nz) < steep * std::sqrt(nx * nx + ny * ny + nz * nz) || std::fabs(nz) < 1e-6) continue;
                const int x0 = static_cast<int>(std::ceil((std::min)({a.x, b.x, c.x}) / 5)), x1 = static_cast<int>(std::floor((std::max)({a.x, b.x, c.x}) / 5));
                const int y0 = static_cast<int>(std::ceil((std::min)({a.y, b.y, c.y}) / 5)), y1 = static_cast<int>(std::floor((std::max)({a.y, b.y, c.y}) / 5));
                if (static_cast<double>(x1 - x0) * (y1 - y0) > 4e6) continue;
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x) {
                        const double px = x * 5.0, py = y * 5.0;
                        const double u = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / nz, v = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / nz, w = 1 - u - v;
                        if (u < -1e-6 || v < -1e-6 || w < -1e-6) continue;
                        const float z = static_cast<float>(u * a.z + v * b.z + w * c.z);
                        const int gx = static_cast<int>(std::floor(x / 60.0)), gy = static_cast<int>(std::floor(y / 60.0)), i = x - gx * 60, j = y - gy * 60;
                        const auto low = [&](int tx, int ty, int c2, int r) {
                            const auto it = g.find({tx, ty});
                            if (it == g.end()) return;
                            auto& q = it->second[static_cast<std::size_t>(r * 61 + c2)];
                            if (std::isnan(q) || z < q) q = z;
                        };
                        low(gx, gy, i, j);
                        if (i == 0) low(gx - 1, gy, 60, j);
                        if (j == 0) low(gx, gy - 1, i, 60);
                        if (i == 0 && j == 0) low(gx - 1, gy - 1, 60, 60);
                    }
            }
        };
        std::map<Key, std::vector<float>> hard, any, own;
        for (const auto& [k, t] : tiles) hard[k].assign(3721, NAN), any[k].assign(3721, NAN), own[k].assign(3721, NAN);
        for (const auto& m : soil) rasterize(m, own, 0.1);
        for (const auto& m : solid) rasterize(m, lower(m.name).find("_gencol_") != std::string::npos ? hard : any);
        // one field for all of it: known where wheels stand, the rest spread from there
        Key lo{INT_MAX, INT_MAX}, hi{INT_MIN, INT_MIN};
        for (const auto& [k, t] : tiles) lo = {(std::min)(lo.first, k.first), (std::min)(lo.second, k.second)}, hi = {(std::max)(hi.first, k.first), (std::max)(hi.second, k.second)};
        const int W = (hi.first - lo.first + 1) * 60 + 1, H = (hi.second - lo.second + 1) * 60 + 1;
        std::vector<float> f(static_cast<std::size_t>(W) * static_cast<std::size_t>(H), NAN);
        const auto cell = [&](int x, int y) -> float& { return f[static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)]; };
        for (const auto& [k, g] : hard)
            for (int j = 0; j < 61; ++j)
                for (int i = 0; i < 61; ++i)
                    if (const float z = g[static_cast<std::size_t>(j * 61 + i)]; !std::isnan(z)) cell((k.first - lo.first) * 60 + i, (k.second - lo.second) * 60 + j) = z;
        // (the map's own ground is as it is; what wheels stand on lies over it)
        std::vector<float> wheels(f), earth(f.size(), NAN);
        for (const auto& [k, g] : own)
            for (int j = 0; j < 61; ++j)
                for (int i = 0; i < 61; ++i)
                    if (const float z = g[static_cast<std::size_t>(j * 61 + i)]; !std::isnan(z)) {
                        auto& c = cell((k.first - lo.first) * 60 + i, (k.second - lo.second) * 60 + j);
                        earth[static_cast<std::size_t>(&c - f.data())] = z;
                        if (std::isnan(c) || c > z + 3) c = z; // (3 m over it: a roof, a bridge)
                    }
        std::queue<std::pair<int, int>> q;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (!std::isnan(cell(x, y))) q.push({x, y});
        if (q.empty()) f.assign(f.size(), entries.empty() ? 0.f : static_cast<float>(entries[0].p.z - 0.3));
        while (!q.empty()) {
            const auto [x, y] = q.front();
            q.pop();
            for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                const int u = x + dx, v = y + dy;
                if (u < 0 || v < 0 || u >= W || v >= H || !std::isnan(cell(u, v))) continue;
                cell(u, v) = cell(x, y);
                q.push({u, v});
            }
        }
        // under everything there is, a hand's breadth deeper than the lowest place around: it never comes through a slope
        std::vector<float> g(f);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float z = cell(x, y);
                for (int v = (std::max)(0, y - 1); v <= (std::min)(H - 1, y + 1); ++v)
                    for (int u = (std::max)(0, x - 1); u <= (std::min)(W - 1, x + 1); ++u) z = (std::min)(z, cell(u, v));
                const auto here = static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x);
                g[here] = z - 0.25f;
                if (std::isnan(earth[here])) continue;
                g[here] = earth[here]; // as it is, and just under a street beside it
                for (int v = (std::max)(0, y - 1); v <= (std::min)(H - 1, y + 1); ++v)
                    for (int u = (std::max)(0, x - 1); u <= (std::min)(W - 1, x + 1); ++u) {
                        const auto n = static_cast<std::size_t>(v) * static_cast<std::size_t>(W) + static_cast<std::size_t>(u);
                        if (std::isnan(wheels[n]) || std::isnan(earth[n]) || wheels[n] > earth[n] + 3) continue;
                        // (the slope from there to here is the earth's own)
                        g[here] = (std::min)(g[here], wheels[n] - 0.12f + (earth[here] - earth[n]));
                    }
            }
        for (const auto& [k, t] : tiles) {
            std::vector<float> r(3721);
            const auto& an = any[k];
            for (int j = 0; j < 61; ++j)
                for (int i = 0; i < 61; ++i) {
                    float z = g[static_cast<std::size_t>((k.second - lo.second) * 60 + j) * static_cast<std::size_t>(W) + static_cast<std::size_t>((k.first - lo.first) * 60 + i)];
                    if (const float a = an[static_cast<std::size_t>(j * 61 + i)]; !std::isnan(a) && a > z - 12 && std::isnan(own[k][static_cast<std::size_t>(j * 61 + i)])) z = (std::min)(z, a - 0.25f);
                    r[static_cast<std::size_t>(j * 61 + i)] = z;
                }
            ground[k] = std::move(r);
        }
    }

    // ---- pictures ----
    std::map<std::pair<std::string, int>, std::pair<std::string, bool>> made; // (picture or colour, see-through) -> its file, see-through
    int bad_pictures = 0;
    std::pair<std::string, bool> picture(int mat, bool alpha) {
        const Mat3 none;
        const Mat3& m = mat >= 0 && static_cast<std::size_t>(mat) < mats.size() ? mats[static_cast<std::size_t>(mat)] : none;
        char colour[16];
        std::snprintf(colour, sizeof(colour), "#%02x%02x%02x", m.rgb[0], m.rgb[1], m.rgb[2]);
        const std::string key = m.texture.empty() ? colour : lower(m.texture);
        if (const auto it = made.find({key, alpha}); it != made.end()) return it->second;
        auto& r = made[{key, alpha}];
        std::optional<gfx::dx12::CpuRgbaImage> im;
        if (!m.texture.empty() && inside(fs::u8path(clean_path(m.texture)))) {
            const auto n = fs::u8path(clean_path(m.texture)).filename();
            for (const auto& f : {pictures / n, pictures / (n.stem().wstring() + L".png")}) {
                std::error_code ec;
                if (fs::is_regular_file(f, ec)) im = gfx::dx12::load_image_cpu_rgba(f);
                if (im) break;
            }
            if (!im) ++bad_pictures;
        }
        const auto side = [](int n) { // the power of two nearest to it
            int k = 4;
            while (k * 3 / 2 < n && k < 2048) k *= 2;
            return k;
        };
        rg::Image o;
        std::vector<std::uint8_t> a;
        if (!im || !im->width) {
            o.w = o.h = 8;
            for (int i = 0; i < 64; ++i) o.bgr.push_back(m.rgb[2]), o.bgr.push_back(m.rgb[1]), o.bgr.push_back(m.rgb[0]);
        } else {
            const int w = static_cast<int>(im->width), h = static_cast<int>(im->height);
            o.w = side(w), o.h = side(h);
            for (int y = 0; y < o.h; ++y)
                for (int x = 0; x < o.w; ++x) {
                    const double fx = (std::max)(0.0, (x + 0.5) * w / o.w - 0.5), fy = (std::max)(0.0, (y + 0.5) * h / o.h - 0.5);
                    const int u = static_cast<int>(fx), v = static_cast<int>(fy), u1 = (std::min)(u + 1, w - 1), v1 = (std::min)(v + 1, h - 1);
                    const auto at = [&](int c) {
                        const auto q = [&](int X, int Y) { return static_cast<double>(im->rgba[(static_cast<std::size_t>(Y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(X)) * 4 + static_cast<std::size_t>(c)]); };
                        return static_cast<std::uint8_t>((q(u, v) * (1 - fx + u) + q(u1, v) * (fx - u)) * (1 - fy + v) + (q(u, v1) * (1 - fx + u) + q(u1, v1) * (fx - u)) * (fy - v) + 0.5);
                    };
                    o.bgr.push_back(at(2)), o.bgr.push_back(at(1)), o.bgr.push_back(at(0));
                    if (alpha) a.push_back(at(3));
                }
        }
        const bool clear = std::any_of(a.begin(), a.end(), [](std::uint8_t v) { return v < 250; });
        std::string stem = clean_name(m.texture.empty() ? std::string("color_") + (colour + 1) : path_utf8(fs::u8path(clean_path(m.texture)).stem())).substr(0, 24);
        std::replace(stem.begin(), stem.end(), ' ', '_');
        const std::string nm = "p" + std::to_string(made.size()) + "_" + stem + (clear ? ".tga" : ".dds");
        const fs::path f = sco_dir / "texture" / nm;
        bool ok = false;
        if (!clear) ok = rg::save_dds(f, o);
        else {
            std::ofstream s(f, std::ios::binary | std::ios::trunc);
            const std::uint8_t h[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<std::uint8_t>(o.w), static_cast<std::uint8_t>(o.w >> 8), static_cast<std::uint8_t>(o.h), static_cast<std::uint8_t>(o.h >> 8), 32, 8};
            s.write(reinterpret_cast<const char*>(h), 18);
            for (int y = o.h - 1; y >= 0; --y)
                for (int x = 0; x < o.w; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(x);
                    s.write(reinterpret_cast<const char*>(&o.bgr[i * 3]), 3).put(static_cast<char>(a[i]));
                }
            ok = static_cast<bool>(s);
        }
        if (!ok) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        return r = {nm, clear};
    }
    static std::string clean_path(std::string s) {
        std::replace(s.begin(), s.end(), '\\', '/');
        return s;
    }

    std::int32_t put(const Key& k, const fs::path& sco, const V3& p, double h, std::vector<std::string> strings = {}, bool abs_file = false) {
        auto& t = tiles[k];
        map::MapObjectInst o{};
        o.id = next_id++;
        o.sco_path = sco;
        o.position = {static_cast<float>(p.x - k.first * kTile), static_cast<float>(p.y - k.second * kTile), static_cast<float>(abs_file ? p.z : p.z - height(p)), 1.f};
        h = std::fmod(h, 360.0);
        o.rotation_deg.x = static_cast<float>(h < 0 ? h + 360 : h);
        o.strings = std::move(strings);
        t.objects.push_back(std::move(o));
        return t.objects.back().id;
    }
    [[nodiscard]] double height(const V3& p) const {
        const auto it = ground.find(tile_at(p));
        if (it == ground.end()) return 0;
        const double u = (std::clamp)((p.x - it->first.first * kTile) / 5, 0.0, 59.999), v = (std::clamp)((p.y - it->first.second * kTile) / 5, 0.0, 59.999);
        const int i = static_cast<int>(u), j = static_cast<int>(v);
        const auto q = [&](int x, int y) { return static_cast<double>(it->second[static_cast<std::size_t>(y * 61 + x)]); };
        return (q(i, j) * (1 - u + i) + q(i + 1, j) * (u - i)) * (1 - v + j) + (q(i, j + 1) * (1 - u + i) + q(i + 1, j + 1) * (u - i)) * (v - j);
    }

    // ---- meshes to objects: by tile, and by whether wheels stand on them ----
    struct Pile {
        o3d::WritableMesh m;
        std::map<std::string, int> mats; // picture -> material
        std::set<std::string> clear, lit;
    };
    int n_objects = 0;
    std::size_t n_triangles = 0;
    void write_pile(const Key& k, int kind, Pile& p) {
        if (p.m.triangles.empty()) return;
        p.m.z_up = true;
        const std::string stem = std::string(kind == 1 ? "suelo_" : kind == 2 ? "vidrio_" : "malla_") + std::to_string(++n_objects);
        n_triangles += p.m.triangles.size();
        if (!o3d::write_o3d_file(sco_dir / "model" / (stem + ".o3d"), p.m)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        std::ofstream o(sco_dir / (stem + ".sco"), std::ios::trunc);
        o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nProton\nFeditor\n\n[mesh]\n" << stem << ".o3d\n\n";
        for (const auto& [t, i] : p.mats) {
            const bool c = p.clear.count(t) > 0, l = p.lit.count(t) > 0;
            if (c || l) o << "[matl]\n" << t << "\n0\n\n";
            if (c) o << "[matl_alpha]\n2\n\n";
            if (l) o << "[matl_nightmap]\n" << t << "\n\n";
        }
        o << "[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
        if (kind == 1) o << "[rendertype]\nsurface\n\n[surface]\n\n";
        if (!o) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        o.close();
        put(k, sco_dir / (stem + ".sco"), {k.first * kTile, k.second * kTile, 0}, 0, {}, true);
        p = {};
    }
    void add_meshes() {
        std::map<std::pair<Key, int>, Pile> piles;
        std::size_t done = 0;
        for (const auto& m : solid) {
            if (pr.cancel) return;
            pr.frac = 0.30f + 0.40f * static_cast<float>(done++) / static_cast<float>(solid.size());
            const std::string n = lower(m.name);
            const bool hard = n.find("_gencol_") != std::string::npos, glass = n.find("_transparent_") != std::string::npos, lit = n.find("_emissive_") != std::string::npos;
            // the corners' normals: of the faces round each that turn no more than 40 degrees from this one
            std::vector<V3> fn(m.t.size());
            std::map<std::array<int, 3>, std::vector<std::uint32_t>> at;
            const auto key = [&](const V3& p) { return std::array<int, 3>{static_cast<int>(std::lround(p.x * 200)), static_cast<int>(std::lround(p.y * 200)), static_cast<int>(std::lround(p.z * 200))}; };
            for (std::size_t i = 0; i < m.t.size(); ++i) {
                const V3 &a = m.v[m.t[i][0]], &b = m.v[m.t[i][1]], &c = m.v[m.t[i][2]];
                const V3 u{b.x - a.x, b.y - a.y, b.z - a.z}, w{c.x - a.x, c.y - a.y, c.z - a.z};
                fn[i] = {u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
                for (const auto q : m.t[i]) at[key(m.v[q])].push_back(static_cast<std::uint32_t>(i));
            }
            const auto len = [](const V3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
            std::map<std::pair<Key, int>, std::map<std::array<int, 5>, std::uint32_t>> have;
            for (std::size_t i = 0; i < m.t.size(); ++i) {
                const double fl = len(fn[i]);
                if (fl < 1e-9) continue;
                const V3 &a = m.v[m.t[i][0]], &b = m.v[m.t[i][1]], &c = m.v[m.t[i][2]];
                const Key k = tile_at({(a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, 0});
                const bool see = n.find("_invisible_") == std::string::npos;
                const int mat = m.mat.size() > i ? m.mat[i] : -1;
                const auto [file, clear] = picture(mat, glass);
                const int kind = hard ? 1 : clear ? 2 : 0;
                if (!see) continue; // (a wall nobody sees)
                auto& p = piles[{k, kind}];
                auto& hv = have[{k, kind}];
                if (p.m.vertices.size() > 30000) write_pile(k, kind, p), hv.clear();
                const auto [mi, fresh] = p.mats.try_emplace(file, static_cast<int>(p.m.materials.size()));
                if (fresh) {
                    o3d::Material q;
                    q.texture = file;
                    for (float& x : q.fixed.diffuse) x = 1.f;
                    q.fixed.power = 5.f;
                    p.m.materials.push_back(q);
                }
                if (clear) p.clear.insert(file);
                if (lit) p.lit.insert(file);
                o3d::TriangleU32 t{};
                t.material = static_cast<std::uint16_t>(mi->second);
                std::uint32_t* to[3] = {&t.i0, &t.i1, &t.i2};
                for (std::size_t j = 0; j < 3; ++j) {
                    const std::uint32_t vi = m.t[i][j];
                    const V3& v = m.v[vi];
                    V3 s;
                    for (const auto f : at[key(v)]) {
                        const auto& g = fn[f];
                        if (g.x * fn[i].x + g.y * fn[i].y + g.z * fn[i].z > 0.766 * fl * len(g)) s = {s.x + g.x, s.y + g.y, s.z + g.z};
                    }
                    const double sl = (std::max)(len(s), 1e-12);
                    s = {s.x / sl, s.y / sl, s.z / sl};
                    const std::array<int, 5> id{static_cast<int>(vi), mi->second, static_cast<int>(std::lround(s.x * 50)), static_cast<int>(std::lround(s.y * 50)), static_cast<int>(std::lround(s.z * 50))};
                    const auto [w, now] = hv.try_emplace(id, static_cast<std::uint32_t>(p.m.vertices.size()));
                    if (now) {
                        o3d::Vertex o{};
                        o.position[0] = static_cast<float>(v.x - k.first * kTile), o.position[1] = static_cast<float>(v.y - k.second * kTile), o.position[2] = static_cast<float>(v.z);
                        o.normal[0] = static_cast<float>(s.x), o.normal[1] = static_cast<float>(s.y), o.normal[2] = static_cast<float>(s.z);
                        if (!m.uv.empty()) o.uv[0] = m.uv[vi].u, o.uv[1] = 1.f - m.uv[vi].v;
                        p.m.vertices.push_back(o);
                    }
                    *to[j] = w->second;
                }
                p.m.triangles.push_back(t);
            }
        }
        for (auto& [k, p] : piles) write_pile(k.first, k.second, p);
    }

    void add_trees() {
        struct Kind {
            fs::path sco;
            std::string tex;
        };
        std::vector<Kind> leaf, fir;
        for (int i = 1; i <= 13; ++i) {
            char n[40];
            std::snprintf(n, sizeof(n), i > 10 ? "fir_medium_%02d.sco" : "tree_medium_%02d.sco", i > 10 ? i - 10 : i);
            std::ifstream f(opt.omsi_root / "Sceneryobjects" / "Trees_MC" / n, std::ios::binary);
            std::string l;
            while (std::getline(f, l))
                if (trimmed(l) == "[tree]" && std::getline(f, l)) (i > 10 ? fir : leaf).push_back({opt.omsi_root / "Sceneryobjects" / "Trees_MC" / n, trimmed(l)});
        }
        if (leaf.empty()) return;
        std::size_t no = 0;
        for (const auto& [p, n] : trees) {
            if (!tiles.count(tile_at(p))) continue;
            const bool f = !fir.empty() && ((n >= 23 && n <= 25) || (n >= 50 && n <= 64) || (n >= 111 && n <= 120));
            const auto& of = f ? fir : leaf;
            const auto& k = of[no++ % of.size()];
            const double h = n >= 10 && n <= 14 ? 2.5 : 8.0 + static_cast<double>(no * 7 % 50) / 10;
            char b[2][24];
            std::snprintf(b[0], 24, "%.2f", h), std::snprintf(b[1], 24, "%.2f", 0.8);
            put(tile_at(p), k.sco, p, static_cast<double>(no * 67 % 360), {});
            auto& o = tiles[tile_at(p)].objects.back();
            o.obj_type = 4, o.tree_texture = k.tex, o.tree_height = static_cast<float>(h), o.tree_aspect = 0.8f;
            o.string_line_count = 3, o.strings = {k.tex, b[0], b[1]};
        }
    }

    // ---- streets nobody sees, for whoever drives by himself ----
    std::vector<Piece> lay(const std::vector<V3>& way, const fs::path& sli) {
        std::vector<Piece> r;
        // where it bends, and no piece longer than 60 m
        std::vector<V3> p;
        for (const auto& v : way) {
            if (!p.empty() && flat(p.back(), v) < 1.5) continue;
            if (p.size() >= 2) {
                const V3 &a = p[p.size() - 2], &b = p.back();
                if (std::fabs(wrap(heading(b, v) - heading(a, b))) < 1.0 && flat(a, v) < 60 && std::fabs((b.z - a.z) / flat(a, b) - (v.z - b.z) / flat(b, v)) < 0.01) {
                    p.back() = v;
                    continue;
                }
            }
            p.push_back(v);
        }
        if (p.size() < 2) return r;
        // Its corners rounded, as the editor's own path autofill does: straight on, an arc that leaves one side the way it
        // runs and comes into the next the same way, straight on.
        struct Bit {
            V3 a;
            double h = 0, l = 0, radius = 0; // where it starts and the way it runs there; > 0: to the right
        };
        std::vector<Bit> bits;
        double cut = 0; // of this side, what the last corner's arc took
        for (std::size_t i = 0; i + 1 < p.size(); ++i) {
            const double l = flat(p[i], p[i + 1]), h = heading(p[i], p[i + 1]), g = (p[i + 1].z - p[i].z) / l;
            double take = 0, turn = 0;
            if (i + 2 < p.size()) {
                turn = wrap(heading(p[i + 1], p[i + 2]) - h);
                if (std::fabs(turn) > 0.5 && std::fabs(turn) < 150) take = (std::min)({l * 0.48, flat(p[i + 1], p[i + 2]) * 0.48, 18.0});
            }
            const double sn = std::sin(h * kPi / 180), cs = std::cos(h * kPi / 180), end = l - take;
            const auto at = [&](double d) { return V3{p[i].x + sn * d, p[i].y + cs * d, p[i].z + g * d}; };
            const int n = (std::max)(1, static_cast<int>(std::ceil((end - cut) / 25))); // (short ones follow the hills)
            if (end - cut > 0.05)
                for (int k = 0; k < n; ++k) bits.push_back({at(cut + (end - cut) * k / n), h, (end - cut) / n, 0});
            if (take > 0) {
                const double radius = take / std::tan(std::fabs(turn) * kPi / 360), arc = radius * std::fabs(turn) * kPi / 180;
                const int m = (std::max)(1, static_cast<int>(std::ceil(arc / 12)));
                for (int k = 0; k < m; ++k) { // from its start along the circle
                    const double d = std::fabs(turn) * k / m * kPi / 180, side = turn > 0 ? 1 : -1, on = radius * std::sin(d), off = side * radius * (1 - std::cos(d));
                    V3 a = at(end);
                    a.x += sn * on + cs * off, a.y += cs * on - sn * off, a.z += (p[i + 1].z - a.z) * (std::min)(1.0, on / take);
                    bits.push_back({a, h + turn * k / m, arc / m, side * radius});
                }
            }
            cut = take;
        }
        bits.push_back({p.back(), 0, 0, 0});
        for (auto& b : bits) b.a.z = street_under(b.a);
        double s = 0;
        map::SplineInst* was = nullptr;
        Key was_tile{};
        for (std::size_t i = 0; i + 1 < bits.size(); ++i) {
            const Bit& b = bits[i];
            const Key k = tile_at(b.a);
            if (!tiles.count(k)) continue;
            map::SplineInst q{};
            q.sli_path = sli;
            q.id = next_id++;
            q.position = {static_cast<float>(b.a.x - k.first * kTile), static_cast<float>(b.a.y - k.second * kTile), static_cast<float>(b.a.z - 0.1), 1.f};
            const double h = std::fmod(b.h + 720, 360.0), l = b.l, g = (bits[i + 1].a.z - b.a.z) / l * 100;
            q.heading_deg = static_cast<float>(h);
            q.radius = static_cast<float>(b.radius);
            q.length = static_cast<float>(l);
            q.start_grad = q.end_grad = static_cast<float>(g);
            auto& list = tiles[k].splines;
            if (was && !r.empty()) {
                q.prev_id = r.back().id;
                for (auto& x : tiles[was_tile].splines)
                    if (x.id == r.back().id) x.next_id = q.id;
            }
            list.push_back(q);
            was = &list.back(), was_tile = k;
            r.push_back({q.id, l, s, map::get_kachel_index_with_coord(global, k.first, k.second)});
            s += l;
        }
        return r;
    }

    // The middle of a GPS' ribbon, from the entry point on: across its triangles, by the middles of the sides they share.
    [[nodiscard]] std::vector<V3> ribbon(const std::vector<Mesh3>& ms, const V3& from) const {
        std::vector<V3> v;
        std::vector<Tri> t;
        std::map<std::array<int, 3>, std::uint32_t> weld;
        for (const auto& m : ms) {
            const auto low = lower(m.name);
            if (low.find("parada") != std::string::npos || low.find("_gps_borda") != std::string::npos || low.find("_gps_seta") != std::string::npos || low.find("_gps_numero") != std::string::npos)
                continue; // (marks of the stops, the ribbon's border, its arrows and numbers)
            std::vector<std::uint32_t> to;
            for (const auto& p : m.v) {
                const std::array<int, 3> k{static_cast<int>(std::lround(p.x * 5)), static_cast<int>(std::lround(p.y * 5)), static_cast<int>(std::lround(p.z * 2))};
                const auto [it, now] = weld.try_emplace(k, static_cast<std::uint32_t>(v.size()));
                if (now) v.push_back(p);
                to.push_back(it->second);
            }
            for (const auto& q : m.t) {
                const Tri x{to[q[0]], to[q[1]], to[q[2]]};
                const double up = (v[x[1]].x - v[x[0]].x) * (v[x[2]].y - v[x[0]].y) - (v[x[1]].y - v[x[0]].y) * (v[x[2]].x - v[x[0]].x);
                if (x[0] != x[1] && x[1] != x[2] && x[0] != x[2] && std::fabs(up) > 0.05) t.push_back(x);
            }
        }
        if (t.empty()) return {};
        std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<int>> side;
        for (std::size_t i = 0; i < t.size(); ++i)
            for (std::size_t j = 0; j < 3; ++j) side[std::minmax(t[i][j], t[i][(j + 1) % 3])].push_back(static_cast<int>(i));
        std::vector<int> part(t.size(), -1);
        const auto centre = [&](int i) {
            const auto& q = t[static_cast<std::size_t>(i)];
            return V3{(v[q[0]].x + v[q[1]].x + v[q[2]].x) / 3, (v[q[0]].y + v[q[1]].y + v[q[2]].y) / 3, (v[q[0]].z + v[q[1]].z + v[q[2]].z) / 3};
        };
        std::vector<V3> out;
        V3 at = from;
        for (int round = 0;; ++round) { // piece after piece, the nearest to where the last one ended
            int first = -1;
            double best = round == 0 ? 300 : 80;
            for (std::size_t i = 0; i < t.size(); ++i)
                if (part[i] < 0)
                    if (const double d = flat(centre(static_cast<int>(i)), at); d < best) best = d, first = static_cast<int>(i);
            if (first < 0) break;
            const auto walk = [&](int start, std::vector<int>& prev, std::vector<double>& dist) {
                using E = std::pair<double, int>;
                std::priority_queue<E, std::vector<E>, std::greater<>> q;
                prev.assign(t.size(), -1), dist.assign(t.size(), 1e18);
                dist[static_cast<std::size_t>(start)] = 0;
                q.push({0, start});
                int farthest = start;
                while (!q.empty()) {
                    const auto [d, i] = q.top();
                    q.pop();
                    if (d > dist[static_cast<std::size_t>(i)]) continue;
                    part[static_cast<std::size_t>(i)] = round;
                    if (d > dist[static_cast<std::size_t>(farthest)]) farthest = i;
                    for (std::size_t j = 0; j < 3; ++j)
                        for (const int n : side[std::minmax(t[static_cast<std::size_t>(i)][j], t[static_cast<std::size_t>(i)][(j + 1) % 3])]) {
                            const double e = d + flat(centre(i), centre(n));
                            if (e < dist[static_cast<std::size_t>(n)]) dist[static_cast<std::size_t>(n)] = e, prev[static_cast<std::size_t>(n)] = i, q.push({e, n});
                        }
                }
                return farthest;
            };
            std::vector<int> prev;
            std::vector<double> dist;
            int end = walk(first, prev, dist);
            // (from its very tip, if the one nearest was only next to it)
            if (const int tip = walk(end, prev, dist); flat(centre(tip), centre(first)) < 60) first = tip;
            end = walk(first, prev, dist);
            std::vector<int> path;
            for (int i = end; i >= 0; i = prev[static_cast<std::size_t>(i)]) path.push_back(i);
            std::reverse(path.begin(), path.end());
            const std::size_t was = out.size();
            for (std::size_t i = 0; i + 1 < path.size(); ++i) {
                const auto &a = t[static_cast<std::size_t>(path[i])], &b = t[static_cast<std::size_t>(path[i + 1])];
                V3 s;
                int n = 0;
                for (const auto x : a)
                    if (std::find(b.begin(), b.end(), x) != b.end()) s = {s.x + v[x].x, s.y + v[x].y, s.z + v[x].z}, ++n;
                if (n == 2) out.push_back({s.x / 2, s.y / 2, s.z / 2});
            }
            if (path.size() == 1) out.push_back(centre(first));
            if (out.size() - was >= 2) { // up to the ribbon's own ends, past the last sides shared
                const auto on = [&](const V3& a, const V3& b, int tri) {
                    const double l = (std::max)(flat(a, b), 1e-6), dx = (b.x - a.x) / l, dy = (b.y - a.y) / l;
                    double most = 0;
                    for (const auto q : t[static_cast<std::size_t>(tri)]) most = (std::max)(most, (v[q].x - b.x) * dx + (v[q].y - b.y) * dy);
                    return V3{b.x + dx * most, b.y + dy * most, b.z};
                };
                const V3 e = on(out[out.size() - 2], out.back(), path.back()), s = on(out[was + 1], out[was], path.front());
                if (flat(e, out.back()) > 1) out.push_back(e);
                if (flat(s, out[was]) > 1) out.insert(out.begin() + static_cast<std::ptrdiff_t>(was), s);
            }
            if (!out.empty()) at = out.back();
        }
        // evened out: a ribbon's sides are never quite the same
        for (int k = 0; k < 2 && out.size() > 3; ++k) {
            auto o = out;
            for (std::size_t i = 1; i + 1 < out.size(); ++i)
                o[i] = {(out[i - 1].x + out[i].x * 2 + out[i + 1].x) / 4, (out[i - 1].y + out[i].y * 2 + out[i + 1].y) / 4, (out[i - 1].z + out[i].z * 2 + out[i + 1].z) / 4};
            out.swap(o);
        }
        return out;
    }

    std::vector<std::vector<std::pair<Piece, double>>> laid; // (kept for the log)
    int n_lines = 0;
    void add_lines() {
        const auto sli = opt.omsi_root / "Splines" / "Marcel" / "invis_street.sli";
        std::error_code ec;
        if (!fs::exists(sli, ec)) {
            note(tr_lit("Falta Splines\\Marcel\\invis_street.sli en tu OMSI: el mapa queda sin tráfico ni horarios."));
            return;
        }
        tt::TimeTableData d;
        d.root = map_dir / "TTData";
        fs::create_directories(d.root, ec);
        struct Kept {
            tt::Track track;
            tt::Trip trip;
            std::string line;
        };
        std::vector<Kept> kept;
        std::set<std::string> names;
        for (const auto& e : entries) {
            const auto g = gps.find(e.name);
            if (g == gps.end()) continue;
            auto way = ribbon(g->second, e.p);
            if (way.size() < 2) continue;
            for (auto& p : way) p.z = street_under(p, true); // (the ribbon floats, on some maps far above it all)
            const auto pieces = lay(way, sli);
            if (pieces.empty()) continue;
            Kept k;
            std::string nm = clean_name(e.name);
            std::replace(nm.begin(), nm.end(), ' ', '_');
            if (nm.empty()) nm = "ruta";
            const std::string stem = nm;
            for (int i = 2; !names.insert(lower(nm)).second; ++i) nm = stem + "_" + std::to_string(i);
            k.track.name = nm, k.track.path = d.root / (nm + ".ttr");
            for (const auto& q : pieces) {
                tt::TrackEntry t;
                t.id = q.id, t.path_index = 0, t.tile_index = q.tile, t.length = static_cast<float>(q.length);
                k.track.entries.push_back(t);
            }
            // its stops: those it goes by the way a bus stands there
            struct On {
                double s;
                std::size_t piece;
                double in;
                const Halt* h;
            };
            std::vector<On> on;
            std::vector<V3> at;
            for (const auto& q : pieces) at.push_back(place_of(q.id));
            for (const auto& h : halts) {
                double best = 9;
                On o{}; // (once each time it goes by)
                for (std::size_t i = 0; i < pieces.size(); ++i) {
                    const double a = heading_of(pieces[i].id), r = a * kPi / 180;
                    if (std::fabs(wrap(a - h.h)) > 60) continue;
                    const double dx = h.p.x - at[i].x, dy = h.p.y - at[i].y;
                    const double in = dx * std::sin(r) + dy * std::cos(r), side = std::fabs(dx * std::cos(r) - dy * std::sin(r));
                    const double off = side + (std::max)({0.0, -in, in - pieces[i].length});
                    if (o.h && off < 9 && pieces[i].s - o.s > 150) on.push_back(o), best = 9, o = {};
                    if (off < best) best = off, o = {pieces[i].s + (std::clamp)(in, 0.0, pieces[i].length), i, (std::clamp)(in, 0.0, pieces[i].length), &h};
                }
                if (o.h) on.push_back(o);
            }
            std::sort(on.begin(), on.end(), [](const On& a, const On& b) { return a.s < b.s; });
            if (on.size() < 2) {
                note(e.name + ": " + tr_lit("su recorrido no pasa por dos paradas, así que queda sin horario."));
                continue;
            }
            k.line = e.name.substr(0, e.name.find(' '));
            if (k.line.size() > 12) k.line = k.line.substr(0, 12);
            k.trip.name = nm, k.trip.path = d.root / (nm + ".ttp"), k.trip.track_name = nm;
            k.trip.line = k.line;
            const auto sp = e.name.find(' ');
            k.trip.terminus = sp == std::string::npos ? on.back().h->name : e.name.substr(sp + 1);
            for (const auto& o : on) {
                tt::TripStation s;
                s.object_id = o.h->id;
                s.track_entry_index = static_cast<std::int32_t>(o.piece) + 1;
                s.name = o.h->name, s.tile_index = o.h->tile;
                s.f1 = static_cast<float>(o.s), s.f2 = static_cast<float>(o.in);
                k.trip.stations.push_back(std::move(s));
            }
            tt::TripProfile pf;
            pf.name = "standard";
            pf.minutes = static_cast<float>((std::max)(3.0, std::round((pieces.back().s + pieces.back().length) / 350 + static_cast<double>(on.size()) / 3)));
            k.trip.profiles.push_back(pf);
            kept.push_back(std::move(k));
        }
        int ways = 0;
        if (opt.traffic)
            for (const auto& c : cars)
                if (const auto it = dots.find(c); it != dots.end() && it->second.size() >= 2) {
                    auto w = it->second;
                    ways += !lay(w, sli).empty();
                }
        // the splines' numbers are known only now that all of them lie there
        save_tiles();
        std::vector<fs::path> files;
        for (const auto& t : global.tiles) files.push_back(t.tile_path);
        const auto first = tt::first_path_numbers(opt.omsi_root, files);
        std::map<std::string, std::vector<const tt::Trip*>> of;
        for (auto& k : kept) {
            for (auto& e : k.track.entries)
                if (const auto it = first.find(e.id); it != first.end()) e.internal_path_no = it->second;
            k.trip.track_index = static_cast<std::int32_t>(d.tracks.size());
            d.tracks.push_back(k.track);
            d.trips.push_back(k.trip);
        }
        for (std::size_t i = 0; i < kept.size(); ++i) of[kept[i].line].push_back(&d.trips[i]);
        for (const auto& h : halts) {
            tt::BusstopListEntry b;
            b.name = h.name, b.tile_index = h.tile, b.object_id = h.id;
            d.busstops.push_back(std::move(b));
        }
        for (const auto& [line, trips] : of) {
            tt::Line l;
            l.name = clean_name(line);
            l.path = d.root / (l.name + ".ttl");
            l.user_allowed = true;
            int no = 1;
            for (const auto* t : trips) {
                const int every = 20, buses = static_cast<int>(std::ceil((t->profiles[0].minutes + 5) / every));
                for (int b = 0; b < buses; ++b) {
                    tt::Tour q;
                    q.number = std::to_string(no++);
                    q.depot_name = "Proton";
                    for (int m = 5 * 60 + b * every; m < 23 * 60; m += buses * every) q.trips.push_back({t->name, 0, static_cast<float>(m)});
                    l.tours.push_back(std::move(q));
                }
            }
            d.lines.push_back(std::move(l));
        }
        n_lines = static_cast<int>(kept.size());
        if (!d.trips.empty()) {
            if (!tt::save_ttdata(d)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
            (void)tt::write_map_hof(map_dir, map_dir / (map_dir.filename().wstring() + L".hof"));
        }
        char b[160];
        std::snprintf(b, sizeof(b), tr_lit("%d líneas con horario, %d paradas, %d caminos de autos."), n_lines, static_cast<int>(halts.size()), ways);
        note(b);
    }
    std::unordered_map<std::int32_t, std::pair<V3, double>> where; // a laid piece's place and heading
    void index_pieces() {
        for (const auto& [k, t] : tiles)
            for (const auto& s : t.splines) where[s.id] = {{s.position.x + k.first * kTile, s.position.y + k.second * kTile, s.position.z}, s.heading_deg};
    }
    V3 place_of(std::int32_t id) {
        if (!where.count(id)) index_pieces();
        return where[id].first;
    }
    double heading_of(std::int32_t id) { return where[id].second; }

    // What wheels stand on at a place: the surface nearest to a height, through a coarse index of the hard triangles.
    std::unordered_map<std::int64_t, std::vector<std::pair<int, int>>> hard_at;
    static std::int64_t cell_key(int x, int y) { return static_cast<std::int64_t>(x) << 32 ^ static_cast<std::uint32_t>(y); }
    void index_floor() {
        for (const auto& m : solid) {
            const auto n = lower(m.name);
            const auto has = [&](std::initializer_list<const char*> k) { return std::any_of(k.begin(), k.end(), [&](const char* q) { return n.find(q) != std::string::npos; }); };
            street_mesh.push_back(has({"lane_", "asphalt", "asfalt", "road", "street", "calle", "cruce", "rua_", "_rua", "pista", "avenida", "estrada", "paralelep"}) ? 1
                                  : has({"fachada", "casa", "house", "empena", "telha", "laje", "muro", "predio", "build", "roof", "wall", "tejas", "pared", "cobertura", "fecho", "sobrado"}) ? 0 : 2);
        }
        for (std::size_t i = 0; i < solid.size(); ++i) {
            if (lower(solid[i].name).find("_gencol_") == std::string::npos) continue;
            const auto& m = solid[i];
            for (std::size_t j = 0; j < m.t.size(); ++j) {
                const V3 &a = m.v[m.t[j][0]], &b = m.v[m.t[j][1]], &c = m.v[m.t[j][2]];
                const int x0 = static_cast<int>(std::floor((std::min)({a.x, b.x, c.x}) / 10)), x1 = static_cast<int>(std::floor((std::max)({a.x, b.x, c.x}) / 10));
                const int y0 = static_cast<int>(std::floor((std::min)({a.y, b.y, c.y}) / 10)), y1 = static_cast<int>(std::floor((std::max)({a.y, b.y, c.y}) / 10));
                if (static_cast<double>(x1 - x0) * (y1 - y0) > 40000) continue;
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x) hard_at[cell_key(x, y)].push_back({static_cast<int>(i), static_cast<int>(j)});
            }
        }
    }
    // The street at a place: one named so before any other surface, never a roof; none there: the ground.
    std::vector<char> street_mesh; // of `solid`: 1 a street, 2 may be one, 0 a house
    [[nodiscard]] double street_under(const V3& p, bool from_above = false) const {
        double best = 1e9, z = NAN;
        if (const auto it = hard_at.find(cell_key(static_cast<int>(std::floor(p.x / 10)), static_cast<int>(std::floor(p.y / 10)))); it != hard_at.end())
            for (const auto& [i, j] : it->second) {
                const char kind = street_mesh[static_cast<std::size_t>(i)];
                if (!kind) continue;
                const auto& m = solid[static_cast<std::size_t>(i)];
                const auto& t = m.t[static_cast<std::size_t>(j)];
                const V3 &a = m.v[t[0]], &b = m.v[t[1]], &c = m.v[t[2]];
                const double n = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                if (std::fabs(n) < 1e-6) continue;
                const double u = ((b.x - p.x) * (c.y - p.y) - (b.y - p.y) * (c.x - p.x)) / n, v = ((c.x - p.x) * (a.y - p.y) - (c.y - p.y) * (a.x - p.x)) / n, w = 1 - u - v;
                if (u < -0.001 || v < -0.001 || w < -0.001) continue;
                const double h = u * a.z + v * b.z + w * c.z;
                if (!from_above && std::fabs(h - p.z) > 6) continue;
                const double d = std::fabs(h - p.z) + (kind == 1 ? 0 : 1000);
                if (d < best) best = d, z = h;
            }
        if (!std::isnan(z)) return z;
        const double g = height(p);
        return from_above || std::fabs(g - p.z) < 6 ? g + 0.05 : p.z;
    }
    [[nodiscard]] double floor_of(const V3& p) const {
        const auto it = hard_at.find(cell_key(static_cast<int>(std::floor(p.x / 10)), static_cast<int>(std::floor(p.y / 10))));
        double best = 1e9, z = p.z;
        if (it == hard_at.end()) return z;
        for (const auto& [i, j] : it->second) {
            const auto& m = solid[static_cast<std::size_t>(i)];
            const auto& t = m.t[static_cast<std::size_t>(j)];
            const V3 &a = m.v[t[0]], &b = m.v[t[1]], &c = m.v[t[2]];
            const double n = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            if (std::fabs(n) < 1e-6) continue;
            const double u = ((b.x - p.x) * (c.y - p.y) - (b.y - p.y) * (c.x - p.x)) / n, v = ((c.x - p.x) * (a.y - p.y) - (c.y - p.y) * (a.x - p.x)) / n, w = 1 - u - v;
            if (u < -0.001 || v < -0.001 || w < -0.001) continue;
            const double h = u * a.z + v * b.z + w * c.z;
            // (of a street and the ground a little under it the street: the higher one, within reach)
            const double d = h > p.z + 0.6 ? 100 + h - p.z : p.z - h;
            if (d < best) best = d, z = h;
        }
        return best < 100 ? (p.z - z < 8 ? z : p.z) : p.z;
    }

    void save_tiles() {
        for (auto& [k, t] : tiles)
            if (!map::write_tile_map_file(t.path, t, opt.omsi_root)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        map::invalidate_map_tile_cache();
    }

    void run() {
        if (const auto why = map::invalid_map_folder_reason(opt.omsi_root, opt.folder); !why.empty()) throw std::runtime_error(tr_lit(why.c_str()));
        read();
        if (pr.cancel) return;
        // the tiles there is something on
        std::set<Key> need;
        double farthest = 0;
        for (const auto& m : solid)
            for (const auto& t : m.t) {
                const V3 &a = m.v[t[0]], &b = m.v[t[1]], &c = m.v[t[2]];
                const Key k0 = tile_at({(std::min)({a.x, b.x, c.x}), (std::min)({a.y, b.y, c.y}), 0}), k1 = tile_at({(std::max)({a.x, b.x, c.x}), (std::max)({a.y, b.y, c.y}), 0});
                farthest = (std::max)({farthest, std::fabs(a.x), std::fabs(a.y)});
                if (!std::isfinite(a.x + a.y + b.x + b.y + c.x + c.y) || k1.first - k0.first > 6 || k1.second - k0.second > 6) continue; // (a sheet of ground out to the horizon)
                for (int y = k0.second; y <= k1.second; ++y)
                    for (int x = k0.first; x <= k1.first; ++x) need.insert({x, y});
            }
        for (const auto& e : entries) need.insert(tile_at(e.p));
        if (need.empty()) throw std::runtime_error(tr_lit("El mapa de Proton está vacío."));
        if (need.size() > 1500) throw std::runtime_error(tr_lit("El mapa es demasiado grande para importarlo."));

        stage(tr_lit("Creando el mapa"), 0.15f);
        map::NewMapOptions n;
        n.folder = opt.folder, n.friendly = opt.folder;
        n.description = "Imported with Feditor from the Proton Bus map " + clean_name(path_utf8(opt.map_txt.stem().stem())) + ". Its author's rights are the author's.";
        std::string err;
        const auto cfg = map::create_map_from_template(opt.omsi_root, n, &err);
        if (cfg.empty()) throw std::runtime_error(tr_lit(err.c_str()));
        map_dir = cfg.parent_path();
        created = true;
        std::string stem = clean_name(opt.folder);
        std::replace(stem.begin(), stem.end(), ' ', '_');
        sco_dir = opt.omsi_root / "Sceneryobjects" / ("feditor_proton_" + (stem.empty() ? std::string("mapa") : stem));
        for (int i = 2; fs::exists(sco_dir); ++i) sco_dir = opt.omsi_root / "Sceneryobjects" / ("feditor_proton_" + stem + "_" + std::to_string(i));
        fs::create_directories(sco_dir / "model"), fs::create_directories(sco_dir / "texture");
        global = map::load_global_map(cfg).value();
        for (const auto& k : need)
            if (map::get_kachel_index_with_coord(global, k.first, k.second) < 0 && !map::create_new_tile(global, k.first, k.second, opt.omsi_root)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        for (const auto& r : global.tiles) {
            auto& t = tiles[{r.grid_x, r.grid_y}];
            t.path = r.tile_path, t.grid_x = r.grid_x, t.grid_y = r.grid_y;
        }
        for (auto& m : solid)
            if (is_soil(m)) soil.push_back(std::move(m)), m.t.clear();
        std::erase_if(solid, [](const Mesh3& m) { return m.t.empty(); });
        index_floor();
        make_ground();
        for (const auto& [k, g] : ground)
            if (!map::write_terrain_heights(tiles[k].path, g)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));

        stage(tr_lit("Mallas y texturas"), 0.30f);
        add_meshes();
        if (pr.cancel) return;
        stage(tr_lit("Líneas y paradas"), 0.72f);
        add_trees();
        const auto gen = opt.omsi_root / "Sceneryobjects" / "Generic";
        for (auto& h : halts) {
            const Key k = tile_at(h.p);
            if (!tiles.count(k)) continue;
            const double r = h.h * kPi / 180, s = h.left ? -1.2 : 1.2;
            const V3 p{h.p.x + std::cos(r) * s, h.p.y - std::sin(r) * s, h.p.z};
            h.id = put(k, gen / "bus_stop.sco", {p.x, p.y, floor_of({p.x, p.y, p.z + 0.5})}, h.h, {clean_name(h.name), std::to_string(h.people), "0", std::to_string((std::max)(h.people, 10)), "30", "", ""});
            h.tile = map::get_kachel_index_with_coord(global, k.first, k.second);
            if (h.people > 0 && tiles.count(tile_at(h.wait))) put(tile_at(h.wait), gen / "people_standing_small.sco", h.wait, h.h);
        }
        std::erase_if(halts, [](const Halt& h) { return h.id == 0; });
        std::vector<map::EntryPoint> eps;
        for (const auto& e : entries) {
            const Key k = tile_at(e.p);
            const V3 p{e.p.x, e.p.y, floor_of({e.p.x, e.p.y, e.p.z + 0.3}) + 0.15};
            map::EntryPoint q;
            q.type = static_cast<std::int32_t>(eps.size());
            q.id = put(k, gen / "entrypoint_bus.sco", p, e.h);
            q.position_local = {static_cast<float>(p.x - k.first * kTile), static_cast<float>(p.y - k.second * kTile), static_cast<float>(p.z), 1.f};
            const double a = e.h * kPi / 360;
            q.rotation_quat = {0.f, static_cast<float>(std::sin(a)), 0.f, static_cast<float>(std::cos(a))};
            q.category = map::get_kachel_index_with_coord(global, k.first, k.second);
            q.name = clean_name(e.name);
            eps.push_back(q);
        }
        if (!eps.empty() && !map::save_global_entrypoints(cfg, eps)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        add_lines();
        save_tiles();
        write_vehicles();
        if (auto im = rg::load_image(base / "preview.png"); im.ok()) { // 370 x 280, as the game's choosers have it
            rg::Image o;
            o.w = 370, o.h = 280;
            const double s = (std::max)(im.w / 370.0, im.h / 280.0); // (all of it: its name is written on it)
            for (int y = 0; y < o.h; ++y)
                for (int x = 0; x < o.w; ++x) {
                    const int u = static_cast<int>(std::floor((x - 185) * s + im.w / 2.0)), v = static_cast<int>(std::floor((y - 140) * s + im.h / 2.0));
                    const auto c = u < 0 || v < 0 || u >= im.w || v >= im.h ? rg::Rgb{24, 26, 30} : im.at(u, v);
                    o.bgr.push_back(static_cast<std::uint8_t>(c.b)), o.bgr.push_back(static_cast<std::uint8_t>(c.g)), o.bgr.push_back(static_cast<std::uint8_t>(c.r));
                }
            (void)rg::save_jpeg(map_dir / "picture.jpg", o);
        }
        char b[240];
        std::snprintf(b, sizeof(b), tr_lit("%d tiles, %d objetos, %d mil triángulos, %d texturas."), static_cast<int>(tiles.size()), n_objects, static_cast<int>(n_triangles / 1000), static_cast<int>(made.size()));
        note(b);
        if (bad_pictures) {
            std::snprintf(b, sizeof(b), tr_lit("%d texturas no se pudieron leer: van con un color liso."), bad_pictures);
            note(b);
        }
        note(tr_lit("Las calles son mallas: se manejan, pero no se editan como splines. Los semáforos y carteles de Proton no pasan."));
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.out = cfg;
    }
    void write_vehicles() const {
        std::error_code ec;
        std::ofstream f(map_dir / "ailists.cfg", std::ios::binary | std::ios::trunc);
        f << "[aigroup_2]\r\nNormalCars\r\n\r\n";
        static const std::pair<const char*, int> kCars[] = {{"vehicles\\VW_Golf_2\\AI_VW_Golf_2.bus", 70}, {"vehicles\\MB_W123_230E\\AI_mb_w123_230e.bus", 50}, {"vehicles\\VW_T3\\VW_T3_Van.ovh", 10}, {"vehicles\\Citr_BX\\BX.ovh", 40}};
        for (const auto& [p, n] : kCars)
            if (fs::exists(opt.omsi_root / p, ec)) f << p << "\t" << n << "\r\n";
        f << "[end]\r\n\r\n\r\n[aigroup_depot]\r\nProton\r\nGrundorf\r\n\r\n\r\n[aigroup_depot_typgroup_2]\r\nVehicles\\MAN_NL_NG\\MAN_EN92_main.bus\r\n";
        for (int i = 0; i < 24; ++i) f << 2530 + i << "\tPRB-V " << 30 + i << "\r\n";
        f << "[end]\r\n\r\n";
        std::ofstream g(map_dir / "unsched_vehgroups.txt", std::ios::binary | std::ios::trunc);
        g << "\tUnscheduled Vehicle Group (UVG)\r\n\r\n[group]\r\nNormalCars\r\n1\r\n\r\n";
        std::ofstream d(map_dir / "unsched_trafficdens.txt", std::ios::binary | std::ios::trunc);
        d << "\t[group]\r\n\t<aigroup-name>\r\n\t<density factor>\r\n\r\n[group]\r\nNormalCars\r\n1\r\n\r\n[set_day_of_week]\r\n0\r\n";
        for (const auto& [h, v] : {std::pair{0.0, 0.1}, {5.0, 0.2}, {7.0, 0.6}, {20.0, 0.4}, {24.0, 0.1}}) d << "\r\n[trafficdensity]\r\n" << h << "\r\n" << v << "\r\n";
    }
    bool created = false;
    void undo() const { // (nothing half made stays behind: only what this run created)
        if (!created) return;
        std::error_code ec;
        (void)map::elsewhere::remove_tree(opt.omsi_root, map_dir, ec);
        if (!sco_dir.empty()) fs::remove_all(sco_dir, ec);
    }
};

} // namespace

void run_import(const ImportOptions& opt, Progress& pr) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        In i{opt, pr};
        try {
            i.run();
            if (pr.cancel) i.undo();
            pr.ok = !pr.cancel;
        } catch (const std::exception& e) {
            log::warn(std::string("proton import: ") + e.what());
            i.undo();
            std::lock_guard<std::mutex> lk(pr.mu);
            pr.error = e.what();
        }
    }
    if (SUCCEEDED(co)) CoUninitialize();
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::proton
