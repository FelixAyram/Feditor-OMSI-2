#include "omsi/game_text.hpp"
#include "omsi/proton_map.hpp"

#include "editor/editor_ground.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "o3d/o3d_loader.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/junction_gen.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_tile_layout.hpp"
#include "omsi/map_types.hpp"
#include "omsi/map_update.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/spline_types.hpp"
#include "omsi/tt_loader.hpp"
#include "omsi/x_mesh.hpp"
#include "proton/files.hpp"
#include "routegen/art.hpp"
#include "ui/i18n.hpp"

#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <fstream>
#include <future>
#include <memory>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace omsi::proton {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using ui::i18n::tr_lit;

namespace {

constexpr double kPi = 3.14159265358979323846;

std::wstring wide(const std::string& s, UINT cp) {
    const int n = MultiByteToWideChar(cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>((std::max)(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string utf8(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::string to_utf8(const std::string& game) { // the timetables' text is in the game's code page
    if (game.empty() || !wide(game, CP_UTF8).empty()) return game;
    return utf8(wide(game, CP_ACP));
}

bool ours(const fs::path& p) { // written by Feditor
    for (const auto& c : p) {
        const auto n = lower(path_utf8(c));
        if (n.starts_with("feditor") || n.starts_with("f4_")) return true;
    }
    return false;
}

double wrap(double deg) {
    deg = std::fmod(deg + 180.0, 360.0);
    return deg < 0 ? deg + 180.0 : deg - 180.0;
}
double flat(const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
double heading(const V3& a, const V3& b) { return std::atan2(b.x - a.x, b.y - a.y) * 180.0 / kPi; } // clockwise from north

struct Lane {
    std::vector<V3> p; // the way it is driven
    int typ = 0;       // 0 road, 1 people, 2 rail
    int dir = 0;       // 2: both ways
    bool hop = false;  // through a crossing
    bool no_cars = false;
    [[nodiscard]] double h0() const { return heading(p[0], p[1]); }
    [[nodiscard]] double h1() const { return heading(p[p.size() - 2], p.back()); }
    [[nodiscard]] double length() const {
        double l = 0;
        for (std::size_t i = 1; i < p.size(); ++i) l += flat(p[i - 1], p[i]);
        return l;
    }
};

struct At { // a place on a route
    V3 p;
    double h = 0, s = 0;
};
struct Way {
    std::vector<At> a;
    [[nodiscard]] double length() const { return a.empty() ? 0 : a.back().s; }
    [[nodiscard]] At at(double s) const {
        s = (std::clamp)(s, 0.0, length());
        std::size_t i = static_cast<std::size_t>(std::lower_bound(a.begin() + 1, a.end() - 1, s, [](const At& x, double v) { return x.s < v; }) - a.begin());
        const auto &x = a[i - 1], &y = a[i];
        const double t = y.s > x.s ? (s - x.s) / (y.s - x.s) : 0;
        return {{x.p.x + (y.p.x - x.p.x) * t, x.p.y + (y.p.y - x.p.y) * t, x.p.z + (y.p.z - x.p.z) * t}, heading(x.p, y.p), s};
    }
};
V3 beside(const At& a, double right, double ahead, double up = 0) {
    const double r = a.h * kPi / 180.0, c = std::cos(r), s = std::sin(r);
    return {a.p.x + right * c + ahead * s, a.p.y - right * s + ahead * c, a.p.z + up};
}

struct Halt {
    std::string name;
    double s = 0;
    bool left = false;
    double side = 0;  // metres from the route to where people wait, right positive
    double up = 0.15; // how high that is over the route
    int people = 8;
    std::int32_t id = 0;
};
struct Route {
    const tt::Trip* trip = nullptr;
    std::string entry, line, terminus; // entry: its clean name
    Way way;
    std::vector<Halt> halts;
    std::vector<int> departures;
};

struct Tile {
    map::MapTileData d;
    fs::path file;
    double ox = 0, oy = 0, size = 300;
    std::vector<float> h; // 61 x 61
    [[nodiscard]] double ground(double x, double y) const { // tile's own metres
        if (h.size() != 3721) return 0;
        const double k = 60.0 / size, u = (std::clamp)(x * k, 0.0, 59.999), v = (std::clamp)(y * k, 0.0, 59.999);
        const int i = static_cast<int>(u), j = static_cast<int>(v);
        const double a = u - i, b = v - j;
        const auto q = [&](int c, int r) { return static_cast<double>(h[static_cast<std::size_t>(r * 61 + c)]); };
        return (q(i, j) * (1 - a) + q(i + 1, j) * a) * (1 - b) + (q(i, j + 1) * (1 - a) + q(i + 1, j + 1) * a) * b;
    }
};

std::vector<float> read_ground(const fs::path& tile_map) {
    std::ifstream f(fs::path(tile_map.wstring() + L".terrain"), std::ios::binary);
    std::vector<float> h(3721);
    f.seekg(4);
    f.read(reinterpret_cast<char*>(h.data()), 3721 * 4);
    if (f.gcount() != 3721 * 4) h.assign(3721, 0.f);
    return h;
}

struct Turn { // an object's place and rotation, as the editor draws it
    double cy, sy, cp, sp, cb, sb, x, y, z;
    Turn(const map::MapObjectInst& o, double gx, double gy, double gz)
        : cy(std::cos(-o.rotation_deg.x * kPi / 180)), sy(std::sin(-o.rotation_deg.x * kPi / 180)), cp(std::cos(-o.rotation_deg.y * kPi / 180)),
          sp(std::sin(-o.rotation_deg.y * kPi / 180)), cb(std::cos(-o.rotation_deg.z * kPi / 180)), sb(std::sin(-o.rotation_deg.z * kPi / 180)), x(gx), y(gy), z(gz) {}
    [[nodiscard]] V3 dir(V3 v) const {
        v = {v.x * cb + v.z * sb, v.y, v.z * cb - v.x * sb};
        v = {v.x, v.y * cp - v.z * sp, v.y * sp + v.z * cp};
        return {v.x * cy - v.y * sy, v.x * sy + v.y * cy, v.z};
    }
    [[nodiscard]] V3 point(V3 v) const {
        v = dir(v);
        return {v.x + x, v.y + y, v.z + z};
    }
};

struct ModelPart {
    std::string texture; // its file, "" none
    bool alpha = false;
    std::vector<V3> v, n;
    std::vector<Uv> uv;
    std::vector<Tri> t;
};
struct Model {
    std::vector<ModelPart> parts;
    int locked = 0; // meshes that are encrypted: left alone
    V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9}; // how big those are, for the plain thing put in their place
};

// (a trip that names no track, as Grundorf's: the one of its own name)
// When a trip leaves on a working day (on any day where none of its tours runs then).
std::vector<int> departures_of(const tt::TimeTableData& d, const std::string& trip) {
    std::set<int> work, any;
    for (const auto& l : d.lines)
        for (const auto& t : l.tours)
            for (const auto& x : t.trips) {
                if (lower(x.trip_name) != lower(trip)) continue;
                const int m = ((static_cast<int>(std::lround(x.departure_minutes)) % 1440) + 1440) % 1440;
                any.insert(m);
                if (t.day_mask & 1) work.insert(m);
            }
    const auto& s = work.empty() ? any : work;
    return {s.begin(), s.end()};
}
int every_of(const std::vector<int>& d) {
    std::vector<int> gaps;
    for (std::size_t i = 1; i < d.size(); ++i) gaps.push_back(d[i] - d[i - 1]);
    if (gaps.empty()) return 0;
    std::nth_element(gaps.begin(), gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2), gaps.end());
    return gaps[gaps.size() / 2];
}
std::string clock_of(int m) {
    char b[16];
    std::snprintf(b, sizeof(b), "%02d:%02d", m / 60, m % 60);
    return b;
}

auto track_of(const tt::TimeTableData& d, const tt::Trip& t) {
    const auto name = lower(t.track_name.empty() ? t.name : t.track_name);
    return std::find_if(d.tracks.begin(), d.tracks.end(), [&](const auto& x) { return lower(x.name) == name; });
}

struct Out {
    const ExportOptions& opt;
    Progress& pr;
    fs::path base, tiles_dir;
    map::GlobalMap global;
    std::vector<Tile> tiles;
    std::unordered_map<std::int32_t, std::pair<int, const map::SplineInst*>> spline_of;
    std::unordered_map<std::int32_t, std::pair<int, const map::MapObjectInst*>> object_of;
    std::vector<Route> routes;
    V3 zero; // the map's middle: the first route's first stop
    std::vector<Lane> lanes;
    std::vector<Lane> town; // the streets farther away, only for the picture of the map
    std::set<std::pair<int, int>> near_cells;
    int left_out = 0, locked = 0, no_picture = 0;
    std::size_t triangles = 0, n_trees = 0;

    void stage(const std::string& s, float f) {
        log::info("proton export: " + s);
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.stage = s;
        pr.frac = f;
    }
    void note(const std::string& s) {
        log::info("proton export: " + s);
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.notes.push_back(s);
    }
    [[nodiscard]] bool stop() const { return pr.cancel; }

    static constexpr double kCell = 40;
    void mark_near(const Way& w) {
        const int r = static_cast<int>(opt.corridor_m / kCell) + 1;
        std::pair<int, int> was{INT_MAX, 0};
        for (double s = 0; s <= w.length(); s += 15) {
            const V3 p = w.at(s).p;
            const std::pair<int, int> c{static_cast<int>(std::floor(p.x / kCell)), static_cast<int>(std::floor(p.y / kCell))};
            if (c == was) continue;
            was = c;
            for (int y = -r; y <= r; ++y)
                for (int x = -r; x <= r; ++x)
                    if (std::hypot(x, y) * kCell <= opt.corridor_m + kCell * 0.5) near_cells.insert({c.first + x, c.second + y});
        }
    }
    [[nodiscard]] bool near_way(const V3& p) const { return near_cells.count({static_cast<int>(std::floor(p.x / kCell)), static_cast<int>(std::floor(p.y / kCell))}) > 0; }

    // ---- the lanes ----
    [[nodiscard]] static double step_of(double radius) { return std::fabs(radius) > 0.01 ? (std::clamp)(std::fabs(radius) * 0.12, 0.8, 8.0) : 10.0; }
    [[nodiscard]] std::vector<V3> spline_line(const Tile& t, const map::SplineInst& s, double lateral, double up) const {
        std::vector<V3> v;
        const bool flat_one = s.start_grad == 0 && s.end_grad == 0 && s.delta_height == 0;
        const int n = (std::max)(1, static_cast<int>(std::ceil(s.length / (flat_one ? step_of(s.radius) : (std::min)(step_of(s.radius), 5.0)))));
        for (int i = 0; i <= n; ++i) {
            const auto q = spline::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n), static_cast<float>(lateral), static_cast<float>(up));
            v.push_back({q.x + t.ox - zero.x, q.y + t.oy - zero.y, q.z - zero.z});
        }
        return v;
    }
    [[nodiscard]] Turn turn_of(const Tile& t, const map::MapObjectInst& o, const sco::SceneryObject* sc) const {
        const double g = sc && sco::skip_terrain_add(*sc) ? 0.0 : t.ground(o.position.x, o.position.y);
        return Turn(o, o.position.x + t.ox - zero.x, o.position.y + t.oy - zero.y, o.position.z + g - zero.z);
    }
    [[nodiscard]] std::vector<V3> object_line(const Turn& at, const sco::ScoPath& p) const {
        const auto s = sco::sco_path_to_spline_inst(p);
        std::vector<V3> v;
        const int n = (std::max)(1, static_cast<int>(std::ceil(s.length / (std::min)(step_of(s.radius), 5.0))));
        for (int i = 0; i <= n; ++i) {
            const auto q = spline::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n));
            v.push_back(at.point({q.x, q.y, q.z}));
        }
        return v;
    }
    [[nodiscard]] static bool cars_off(const std::vector<map::PathRuleEntry>& rules, int path) {
        return std::any_of(rules.begin(), rules.end(), [&](const auto& r) { return r.path_index == path && !r.kill && r.keyword == "no_cars"; });
    }
    [[nodiscard]] std::vector<V3> entry_line(const tt::TrackEntry& e, bool& both) const {
        both = false;
        if (const auto s = spline_of.find(e.id); s != spline_of.end()) {
            const auto def = spline::load_sli_shared(s->second.second->sli_path);
            if (!def || e.path_index < 0 || static_cast<std::size_t>(e.path_index) >= def->paths.size()) return {};
            const auto& p = def->paths[static_cast<std::size_t>(e.path_index)];
            auto v = spline_line(tiles[static_cast<std::size_t>(s->second.first)], *s->second.second, p.lateral, p.height);
            both = p.direction == 2;
            if (p.direction == 1) std::reverse(v.begin(), v.end());
            return v;
        }
        if (const auto o = object_of.find(e.id); o != object_of.end()) {
            const auto* sc = sco::load_sco(o->second.second->sco_path);
            if (!sc || e.path_index < 0 || static_cast<std::size_t>(e.path_index) >= sc->paths.size()) return {};
            const auto& p = sc->paths[static_cast<std::size_t>(e.path_index)];
            auto v = object_line(turn_of(tiles[static_cast<std::size_t>(o->second.first)], *o->second.second, sc), p);
            both = p.direction == 2;
            if (p.direction == 1) std::reverse(v.begin(), v.end());
            return v;
        }
        return {};
    }

    void load() {
        stage(tr_lit("Leyendo el mapa..."), 0.02f);
        auto g = map::load_global_map(opt.map_dir / "global.cfg");
        if (!g) throw std::runtime_error(tr_lit("No se pudo leer el mapa."));
        global = std::move(*g);
        const auto layout = map::build_map_tile_layout(global);
        for (const auto& r : global.tiles) {
            if (stop()) return;
            auto d = map::load_map_tile(r.tile_path, opt.omsi_root);
            if (!d) continue;
            Tile t;
            t.d = std::move(*d);
            t.d.grid_x = r.grid_x, t.d.grid_y = r.grid_y;
            if (t.d.fit_s == 0) map::fit_tile_to_grid(t.d, global);
            const auto [ox, oy] = map::tile_origin_xy(layout, r.grid_x, r.grid_y);
            t.ox = ox, t.oy = oy;
            t.size = map::tile_size_meters_at_grid(global, layout, r.grid_x, r.grid_y);
            t.h = read_ground(r.tile_path);
            t.file = r.tile_path;
            tiles.push_back(std::move(t));
        }
        for (std::size_t i = 0; i < tiles.size(); ++i) {
            for (const auto& s : tiles[i].d.splines) spline_of[s.id] = {static_cast<int>(i), &s};
            for (const auto& o : tiles[i].d.objects) object_of[o.id] = {static_cast<int>(i), &o};
        }
    }

    tt::TimeTableData times;
    void find_routes() {
        (void)tt::load_ttdata(opt.map_dir / "TTData", times);
        std::set<std::string> names;
        for (const auto& want : opt.trips) {
            const auto t = std::find_if(times.trips.begin(), times.trips.end(), [&](const auto& x) { return x.name == want; });
            if (t == times.trips.end()) continue;
            const auto tr = track_of(times, *t);
            if (tr == times.tracks.end()) continue;
            Route r;
            r.trip = &*t;
            r.departures = departures_of(times, t->name);
            r.line = to_utf8(t->line), r.terminus = to_utf8(t->terminus);
            std::vector<V3> v;
            std::vector<std::vector<V3>> parts;
            std::vector<bool> both;
            for (const auto& e : tr->entries) {
                bool b = false;
                auto l = entry_line(e, b);
                if (l.size() >= 2) parts.push_back(std::move(l)), both.push_back(b);
            }
            for (std::size_t i = 0; i < parts.size(); ++i) {
                auto& l = parts[i];
                if (both[i]) {
                    const bool back = !v.empty() ? flat(v.back(), l.back()) < flat(v.back(), l.front())
                                                 : i + 1 < parts.size() && (std::min)(flat(l.front(), parts[i + 1].front()), flat(l.front(), parts[i + 1].back())) <
                                                                               (std::min)(flat(l.back(), parts[i + 1].front()), flat(l.back(), parts[i + 1].back()));
                    if (back) std::reverse(l.begin(), l.end());
                }
                for (const auto& p : l)
                    if (v.empty() || flat(v.back(), p) > 0.3) v.push_back(p);
            }
            if (v.size() < 2) continue;
            double s = 0;
            for (std::size_t i = 0; i < v.size(); ++i) {
                if (i) s += flat(v[i - 1], v[i]);
                r.way.a.push_back({v[i], 0, s});
            }
            std::string nm = clean_name(r.line + " " + r.terminus);
            if (nm.empty()) nm = clean_name(r.trip->name);
            nm = nm.substr(0, 40);
            while (!nm.empty() && nm.back() == ' ') nm.pop_back();
            r.entry = nm;
            for (int i = 2; !names.insert(lower(r.entry)).second; ++i) r.entry = nm + " " + std::to_string(i);
            routes.push_back(std::move(r));
        }
        if (routes.empty()) throw std::runtime_error(tr_lit("Ninguna de las líneas elegidas tiene su recorrido en el mapa."));
        // everything round the first stop: the numbers stay small
        const V3 z = routes[0].way.a.front().p;
        zero = z;
        for (auto& r : routes)
            for (auto& a : r.way.a) a.p.x -= z.x, a.p.y -= z.y, a.p.z -= z.z;
        for (auto& r : routes) find_halts(r), mark_near(r.way);
    }

    void find_halts(Route& r) {
        double from = 0;
        for (const auto& st : r.trip->stations) {
            const auto o = object_of.find(st.object_id);
            if (o == object_of.end()) continue;
            const auto& t = tiles[static_cast<std::size_t>(o->second.first)];
            const auto& ob = *o->second.second;
            const auto here = turn_of(t, ob, sco::load_sco(ob.sco_path));
            const V3 p{here.x, here.y, here.z};
            double best = 1e9, at = -1; // (the first time it goes by, for a street driven twice)
            for (double s = from; s <= r.way.length(); s += 2)
                if (const double d = flat(r.way.at(s).p, p); d < best - 1.5 || (d < best && s - at < 30)) best = d, at = s;
            if (at < 0 || best > 25) continue;
            Halt h;
            h.id = st.object_id;
            h.name = clean_name(to_utf8(st.name.empty() && !ob.strings.empty() ? ob.strings[0] : st.name));
            h.s = at;
            const At a = r.way.at(at);
            const double k = a.h * kPi / 180.0;
            const double side = (p.x - a.p.x) * std::cos(k) - (p.y - a.p.y) * std::sin(k);
            // where people wait beside it, if the map says
            double near_one = 18, wait = 0;
            for (const auto& w : t.d.objects) {
                if (lower(path_utf8(w.sco_path.filename())).find("people_standing") == std::string::npos) continue;
                const V3 q{w.position.x + t.ox - zero.x, w.position.y + t.oy - zero.y, 0};
                if (const double d = flat(q, p); d < near_one) near_one = d, wait = (q.x - a.p.x) * std::cos(k) - (q.y - a.p.y) * std::sin(k);
            }
            h.left = (near_one < 18 ? wait : side) < 0;
            const double sg = h.left ? -1 : 1;
            h.side = sg * (std::clamp)(near_one < 18 ? std::fabs(wait) : std::fabs(side) + 1.6, 2.4, 9.0);
            if (ob.strings.size() > 1) h.people = (std::clamp)(std::atoi(ob.strings[1].c_str()), 0, 15);
            if (&st == &r.trip->stations.back()) h.people = 0;
            r.halts.push_back(std::move(h));
            from = at + 5;
        }
    }

    void find_lanes() {
        for (const auto& t : tiles) {
            for (const auto& s : t.d.splines) {
                const auto def = spline::load_sli_shared(s.sli_path);
                if (!def || def->paths.empty() || s.length < 0.5f) continue;
                const auto mid = spline::evaluate_spline(s, s.length * 0.5f);
                const V3 m{mid.x + t.ox - zero.x, mid.y + t.oy - zero.y, 0};
    if (!near_way(m)) {
                    for (const auto& p : def->paths) {
                        if (p.typ != 0) continue;
                        Lane l;
                        l.typ = 0;
                        l.p = spline_line(t, s, p.lateral, p.height);
                        town.push_back(std::move(l));
                        break;
                    }
                    continue;
                }
                for (std::size_t i = 0; i < def->paths.size(); ++i) {
                    const auto& p = def->paths[i];
                    if (p.typ > 1) continue;
                    Lane l;
                    l.typ = p.typ, l.dir = p.direction;
                    l.no_cars = cars_off(s.path_rules, static_cast<int>(i));
                    l.p = spline_line(t, s, p.lateral, p.height);
                    if (p.direction == 1) std::reverse(l.p.begin(), l.p.end());
                    lanes.push_back(std::move(l));
                }
            }
            for (const auto& o : t.d.objects) {
                const auto* sc = sco::load_sco(o.sco_path);
                if (!sc || sc->paths.empty()) continue;
                const auto at = turn_of(t, o, sc);
                if (!near_way({at.x, at.y, 0})) continue;
                for (std::size_t i = 0; i < sc->paths.size(); ++i) {
                    const auto& p = sc->paths[i];
                    if (p.type > 1 || p.length < 0.3f) continue;
                    Lane l;
                    l.typ = p.type, l.dir = p.direction, l.hop = true;
                    l.no_cars = cars_off(o.path_rules, static_cast<int>(i));
                    l.p = object_line(at, p);
                    if (p.direction == 1) std::reverse(l.p.begin(), l.p.end());
                    lanes.push_back(std::move(l));
                }
            }
        }
    }

    // ---- pictures ----
    std::map<std::pair<std::string, bool>, std::pair<std::string, bool>> pictures; // (file, see-through wanted) -> its .png here, see-through
    std::set<std::string> picture_names;
    std::map<std::uint64_t, std::pair<std::string, bool>> same;
    std::deque<std::future<bool>> writing;
    void wrote_one() {
        const bool ok = writing.front().get();
        writing.pop_front();
        if (!ok) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
    }
    std::pair<std::string, bool> picture(const std::string& file, bool alpha) {
        if (const auto it = pictures.find({file, alpha}); it != pictures.end()) return it->second;
        auto& r = pictures[{file, alpha}];
        auto im = gfx::dx12::load_image_cpu_rgba(fs::u8path(file));
        if (!im || !im->width) {
            ++no_picture;
            return r = {"gris.png", false};
        }
        int w = static_cast<int>(im->width), h = static_cast<int>(im->height);
        while (w > 1024 || h > 1024) { // (phones)
            const int nw = (std::max)(1, w / 2), nh = (std::max)(1, h / 2);
            std::vector<std::uint8_t> s(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
            for (int y = 0; y < nh; ++y)
                for (int x = 0; x < nw; ++x)
                    for (int c = 0; c < 4; ++c) {
                        int k = 0;
                        for (int q = 0; q < 4; ++q)
                            k += im->rgba[(static_cast<std::size_t>((std::min)(y * 2 + q / 2, h - 1)) * static_cast<std::size_t>(w) + static_cast<std::size_t>((std::min)(x * 2 + q % 2, w - 1))) * 4 + static_cast<std::size_t>(c)];
                        s[(static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(k / 4);
                    }
            im->rgba.swap(s), w = nw, h = nh;
        }
        bool clear = false;
        const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        for (std::size_t i = 0; alpha && i < n && !clear; ++i) clear = im->rgba[i * 4 + 3] < 250;
        std::uint64_t id = 1469598103934665603ull ^ static_cast<std::uint64_t>(w) << 20 ^ static_cast<std::uint64_t>(clear); // the same picture under another name
        for (std::size_t i = 0; i < n * 4; ++i)
            if (clear || i % 4 != 3) id = (id ^ im->rgba[i]) * 1099511628211ull;
        if (const auto it = same.find(id); it != same.end()) return r = it->second;
        std::string stem = clean_name(path_utf8(fs::u8path(file).stem())).substr(0, 30);
        std::replace(stem.begin(), stem.end(), ' ', '_');
        if (stem.empty()) stem = "t";
        std::string nm = stem;
        for (int i = 2; !picture_names.insert(lower(nm)).second; ++i) nm = stem + "_" + std::to_string(i);
        nm += ".png";
        // (packing it is what takes long: four at a time, on the side)
        if (writing.size() >= 4) wrote_one();
        writing.push_back(std::async(std::launch::async, [px = std::move(im->rgba), f = base / "textures" / nm, w, h, clear, n]() mutable {
            if (!clear)
                for (std::size_t i = 0; i < n; ++i)
                    for (std::size_t c = 0; c < 3; ++c) px[i * 3 + c] = px[i * 4 + c];
            return write_png(f, w, h, clear ? 4 : 3, px.data());
        }));
        return r = same[id] = {nm, clear};
    }
    // plain colours drawn here: grass, the GPS' line, what is only there for its place
    void own_pictures() {
        const auto speckle = [&](const char* nm, int size, rg::Rgb c, float amount) {
            std::vector<std::uint8_t> v(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 3);
            unsigned seed = 7;
            std::vector<float> n(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
            for (int step = 16; step >= 1; step /= 2) // (it tiles)
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x) {
                        const unsigned k = static_cast<unsigned>(x / step * 73856093) ^ static_cast<unsigned>(y / step * 19349663) ^ static_cast<unsigned>(step * 83492791);
                        seed = k * 2654435761u;
                        seed ^= seed >> 15;
                        n[static_cast<std::size_t>(y * size + x)] += (static_cast<float>(seed * 2246822519u >> 16) / 65535.f - 0.5f) * (step > 4 ? 0.35f : 0.8f);
                    }
            for (std::size_t i = 0; i < n.size(); ++i) {
                const float a = n[i] * amount;
                v[i * 3] = static_cast<std::uint8_t>((std::clamp)(c.r + a, 0.f, 255.f));
                v[i * 3 + 1] = static_cast<std::uint8_t>((std::clamp)(c.g + a, 0.f, 255.f));
                v[i * 3 + 2] = static_cast<std::uint8_t>((std::clamp)(c.b + a * 0.7f, 0.f, 255.f));
            }
            return write_png(base / "textures" / nm, size, size, 3, v.data());
        };
        if (!speckle("pasto.png", 256, {92, 116, 58}, 34.f) || !speckle("gris.png", 8, {150, 150, 148}, 0) || !speckle("gps.png", 8, {40, 130, 255}, 0) || !speckle("gps_parada.png", 8, {255, 190, 0}, 0))
            throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        // (what stands in for the crossings and houses whose files are protected)
        static constexpr rg::Rgb kWalls[] = {{202, 190, 170}, {214, 204, 150}, {188, 132, 108}, {206, 206, 202}};
        std::vector<std::uint8_t> wall(128 * 128 * 3);
        bool walls = true;
        for (int kind = 0; kind < 4 && walls; ++kind) {
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x) {
                const bool frame = x >= 34 && x < 94 && y >= 30 && y < 100, glass = x >= 40 && x < 88 && y >= 36 && y < 94 && std::abs(x - 64) > 2;
                const rg::Rgb c = glass ? rg::Rgb{70, 88, 104} : frame ? rg::Rgb{232, 230, 224} : y < 4 ? rg::Rgb{170, 160, 144} : kWalls[kind];
                auto* q = &wall[static_cast<std::size_t>((y * 128 + x) * 3)];
                q[0] = static_cast<std::uint8_t>(c.r), q[1] = static_cast<std::uint8_t>(c.g), q[2] = static_cast<std::uint8_t>(c.b);
            }
            walls = write_png(base / "textures" / (kind ? "pared_propia_" + std::to_string(kind + 1) + ".png" : std::string("pared_propia.png")), 128, 128, 3, wall.data());
        }
        // roof tiles: rows of them, each with its shadow
        std::vector<std::uint8_t> tiled(64 * 64 * 3);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                const int row = y / 8, col = (x + (row % 2) * 4) % 8;
                const double s = (y % 8 == 0 ? 0.6 : 1.0) * (col == 0 ? 0.75 : 1.0) * (0.92 + 0.08 * ((row * 7 + (x + (row % 2) * 4) / 8 * 5) % 3));
                auto* q = &tiled[static_cast<std::size_t>((y * 64 + x) * 3)];
                q[0] = static_cast<std::uint8_t>(156 * s), q[1] = static_cast<std::uint8_t>(82 * s), q[2] = static_cast<std::uint8_t>(60 * s);
            }
        if (!walls || !write_png(base / "textures" / "tejas_propias.png", 64, 64, 3, tiled.data()) || !speckle("revoque_propio.png", 64, {204, 196, 180}, 10.f) ||
            !speckle("metal_propio.png", 32, {112, 116, 118}, 8.f) || !speckle("claro_propio.png", 32, {226, 226, 220}, 6.f) || !speckle("oscuro_propio.png", 32, {42, 44, 46}, 6.f))
            throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        for (const bool thin : {false, true}) { // white paint in stripes, one to a metre
            std::vector<std::uint8_t> px(64 * 16 * 4);
            for (std::size_t i = 0; i < 64 * 16; ++i) px[i * 4] = 235, px[i * 4 + 1] = 238, px[i * 4 + 2] = 240, px[i * 4 + 3] = (thin ? i % 64 < 16 : i % 64 >= 4 && i % 64 < 36) ? 255 : 0;
            walls = write_png(base / "textures" / (thin ? "marca_rayada.png" : "marca_blanca.png"), 64, 16, 4, px.data()) && walls;
        }
        if (!walls || !speckle("asfalto_propio.png", 256, {84, 84, 86}, 26.f) || !speckle("vereda_propia.png", 128, {158, 154, 148}, 22.f))
            throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        for (const char* n : {"pasto", "gris", "gps", "gps_parada", "asfalto_propio", "vereda_propia", "pared_propia", "pared_propia_2", "pared_propia_3", "pared_propia_4", "tejas_propias", "revoque_propio", "metal_propio", "claro_propio", "oscuro_propio", "marca_blanca", "marca_rayada"}) picture_names.insert(n);
    }

    // ---- meshes, gathered by place and picture ----
    struct Pile {
        std::vector<V3> v;
        std::vector<Uv> uv;
        std::vector<Tri> t;
    };
    std::map<std::tuple<int, int, std::string, std::string>, Pile> piles; // (place, kind of thing with Proton's words, picture)
    std::map<std::pair<int, int>, File3ds> files;
    int mesh_no = 0;
    static constexpr double kPlace = 150, kFile = 600;
    static int mat_in(File3ds& f, const std::string& png) {
        const std::string n = "m_" + png.substr(0, png.size() - 4);
        for (std::size_t i = 0; i < f.mats.size(); ++i)
            if (f.mats[i].name == n) return static_cast<int>(i);
        f.mats.push_back({n, png, {200, 200, 200}});
        return static_cast<int>(f.mats.size()) - 1;
    }
    void flush(const std::tuple<int, int, std::string, std::string>& k, Pile& p) {
        if (p.t.empty()) return;
        const auto& [x, y, kind, png] = k;
        auto& f = files[{static_cast<int>(std::floor(x * kPlace / kFile)), static_cast<int>(std::floor(y * kPlace / kFile))}];
        Mesh3 m;
        m.name = kind + std::to_string(mesh_no++);
        m.mat.assign(p.t.size(), mat_in(f, png));
        triangles += p.t.size();
        m.v.swap(p.v), m.uv.swap(p.uv), m.t.swap(p.t);
        f.meshes.push_back(std::move(m));
    }
    void add(const std::string& kind, const std::string& png, const std::vector<V3>& v, const std::vector<Uv>& uv, const std::vector<Tri>& t) {
        // each triangle to the place it is in: a collider kilometres long makes the game's physics tremble
        std::map<std::pair<int, int>, std::unordered_map<std::uint32_t, std::uint32_t>> put;
        for (const auto& q : t) {
            const V3 c{(v[q[0]].x + v[q[1]].x + v[q[2]].x) / 3, (v[q[0]].y + v[q[1]].y + v[q[2]].y) / 3, 0};
            const std::pair<int, int> at{static_cast<int>(std::floor(c.x / kPlace)), static_cast<int>(std::floor(c.y / kPlace))};
            const std::tuple k{at.first, at.second, kind, png};
            auto& p = piles[k];
            auto& have = put[at];
            if (p.v.size() > 20000) flush(k, p), have.clear();
            Tri o;
            for (int i = 0; i < 3; ++i) {
                const auto [it, fresh] = have.try_emplace(q[static_cast<std::size_t>(i)], static_cast<std::uint32_t>(p.v.size()));
                if (fresh) p.v.push_back(v[it->first]), p.uv.push_back(uv[it->first]);
                o[static_cast<std::size_t>(i)] = it->second;
            }
            p.t.push_back(o);
        }
    }

    // What is painted on the ground (cobbles, asphalt, gravel): on many maps that is the street itself, under an
    // invisible one. Cut out along its edge and laid just over the grass; `covered`: the squares it hides whole.
    struct Paint {
        int layer = 0;
        std::string png;
        double period = 9;
        std::vector<std::uint8_t> a;
        int w = 0, h = 0;
        [[nodiscard]] double at(double u, double v) const { // 0..1 of the tile, v from its south edge
            const double x = (std::clamp)(u * w - 0.5, 0.0, w - 1.001), y = (std::clamp)((1 - v) * h - 0.5, 0.0, h - 1.001);
            const int i = static_cast<int>(x), j = static_cast<int>(y);
            const double p = x - i, q = y - j;
            const auto s = [&](int c, int r) { return static_cast<double>(a[static_cast<std::size_t>(r) * static_cast<std::size_t>(w) + static_cast<std::size_t>(c)]) / 255; };
            return (s(i, j) * (1 - p) + s(i + 1, j) * p) * (1 - q) + (s(i, j + 1) * (1 - p) + s(i + 1, j + 1) * p) * q;
        }
    };
    std::vector<Paint> paints_of(const Tile& t) {
        std::vector<Paint> r;
        for (std::size_t li = 1; li < global.ground_textures.size(); ++li) {
            const auto& g = global.ground_textures[li];
            Paint p;
            if (!editor::load_mask_a8(editor::ground_layer_mask_path(t.file, static_cast<int>(li)), p.a, p.w, p.h) || p.w < 2 || p.h < 2) continue;
            if (std::none_of(p.a.begin(), p.a.end(), [](std::uint8_t x) { return x > 127; })) continue;
            p.layer = static_cast<int>(li);
            const auto n = lower(path_utf8(g.diffuse.filename()));
            const auto has = [&](std::initializer_list<const char*> w) { return std::any_of(w.begin(), w.end(), [&](const char* q) { return n.find(q) != std::string::npos; }); };
            if (opt.others || ours(g.diffuse)) {
                if (const auto f = gfx::dx12::resolve_texture_path_day(global.global_cfg_path, path_utf8(g.diffuse), opt.omsi_root)) p.png = picture(path_utf8(*f), false).first;
                p.period = (std::min)(40.0, t.size / (std::max)(1, g.main_rep));
            }
            if (p.png.empty() || p.png == "gris.png") {
                p.period = 4;
                p.png = has({"gras", "wiese", "wald", "meadow", "field", "acker"}) ? "pasto.png" :
                        has({"str", "asph", "road", "stein", "beton", "pav", "concrete", "kopf"}) ? "asfalto_propio.png" : "vereda_propia.png";
            }
            r.push_back(std::move(p));
        }
        return r;
    }
    void add_paint(const Tile& t, const std::vector<float>& h, std::vector<bool>& covered) {
        const auto paints = paints_of(t);
        if (paints.empty()) return;
        const double k = t.size / 60;
        const auto whole = [&](const Paint& p, double x, double y, double d) { // (a square of the 60 x 60, in squares)
            for (int j = 0; j <= 2; ++j)
                for (int i = 0; i <= 2; ++i)
                    if (p.at((x + d * i / 2) / 60, (y + d * j / 2) / 60) < 0.6) return false;
            return true;
        };
        const auto high = [&](double x, double y) { // on the ground's own triangles
            const int i = (std::min)(59, static_cast<int>(x)), j = (std::min)(59, static_cast<int>(y));
            const double a = x - i, b = y - j;
            const auto q = [&](int c, int r) { return static_cast<double>(h[static_cast<std::size_t>(r * 61 + c)]); };
            return a >= b ? q(i, j) + a * (q(i + 1, j) - q(i, j)) + b * (q(i + 1, j + 1) - q(i + 1, j)) : q(i, j) + b * (q(i, j + 1) - q(i, j)) + a * (q(i + 1, j + 1) - q(i, j + 1));
        };
        struct P {
            double x, y, a;
        };
        for (std::size_t n = 0; n < paints.size(); ++n) {
            const auto& p = paints[n];
            const double up = 0.02 + 0.003 * (std::min)(p.layer, 10);
            std::vector<V3> v;
            std::vector<Uv> uv;
            std::vector<Tri> f;
            const auto put = [&](const P* q, std::size_t c) {
                const auto at = static_cast<std::uint32_t>(v.size());
                for (std::size_t i = 0; i < c; ++i) {
                    v.push_back({q[i].x * k + t.ox - zero.x, q[i].y * k + t.oy - zero.y, high(q[i].x, q[i].y) + up - zero.z});
                    uv.push_back({static_cast<float>(q[i].x * k / p.period), static_cast<float>(q[i].y * k / p.period)});
                }
                for (std::uint32_t i = 1; i + 1 < c; ++i) f.push_back({at, at + i, at + i + 1});
            };
            const auto hidden = [&](double x, double y, double d) {
                for (std::size_t m = n + 1; m < paints.size(); ++m)
                    if (whole(paints[m], x, y, d)) return true;
                return false;
            };
            for (int y = 0; y < 60; ++y)
                for (int x = 0; x < 60; ++x) {
                    if (!near_way({(x + 0.5) * k + t.ox - zero.x, (y + 0.5) * k + t.oy - zero.y, 0}) || hidden(x, y, 1)) continue;
                    constexpr int kParts = 4;
                    double most = 0, least = 1;
                    double a[kParts + 1][kParts + 1];
                    for (int j = 0; j <= kParts; ++j)
                        for (int i = 0; i <= kParts; ++i) {
                            a[j][i] = p.at((x + static_cast<double>(i) / kParts) / 60, (y + static_cast<double>(j) / kParts) / 60);
                            most = (std::max)(most, a[j][i]), least = (std::min)(least, a[j][i]);
                        }
                    if (most <= 0.5) continue;
                    const double X = x, Y = y;
                    if (least > 0.5) {
                        const P q[] = {{X, Y, 1}, {X + 1, Y, 1}, {X + 1, Y + 1, 1}, {X, Y + 1, 1}};
                        put(q, 4);
                        covered[static_cast<std::size_t>(y * 60 + x)] = true;
                        continue;
                    }
                    for (int j = 0; j < kParts; ++j)
                        for (int i = 0; i < kParts; ++i) {
                            if (hidden(X + static_cast<double>(i) / kParts, Y + static_cast<double>(j) / kParts, 1.0 / kParts)) continue;
                            const auto c = [&](int e, int r) { return P{X + static_cast<double>(i + e) / kParts, Y + static_cast<double>(j + r) / kParts, a[j + r][i + e]}; };
                            const P two[2][3] = {{c(0, 0), c(1, 0), c(1, 1)}, {c(0, 0), c(1, 1), c(0, 1)}};
                            for (const auto& tri : two) {
                                P cut[4];
                                std::size_t m = 0;
                                for (int e = 0; e < 3; ++e) {
                                    const P &q = tri[e], &r = tri[(e + 1) % 3];
                                    if (q.a > 0.5) cut[m++] = q;
                                    if ((q.a > 0.5) != (r.a > 0.5)) {
                                        const double s = (0.5 - q.a) / (r.a - q.a);
                                        cut[m++] = {q.x + (r.x - q.x) * s, q.y + (r.y - q.y) * s, 0.5};
                                    }
                                }
                                if (m >= 3) put(cut, m);
                            }
                        }
                }
            if (!f.empty()) add("suelo_gencol_", p.png, v, uv, f);
        }
    }
    void add_ground() {
        for (const auto& t : tiles) {
            auto h = t.h;
            if (std::any_of(t.d.splines.begin(), t.d.splines.end(), [](const auto& s) { return s.terrain_align != 0; }))
                spline::stamp_terrain_align(h, static_cast<float>(t.size), 0, 0, t.d.splines);
            const double k = t.size / 60;
            std::vector<bool> covered(3600);
            if (h.size() == 3721) add_paint(t, h, covered);
            std::vector<V3> v;
            std::vector<Uv> uv;
            for (int y = 0; y < 61; ++y)
                for (int x = 0; x < 61; ++x) {
                    v.push_back({x * k + t.ox - zero.x, y * k + t.oy - zero.y, h[static_cast<std::size_t>(y * 61 + x)] - zero.z});
                    uv.push_back({static_cast<float>(x * k / 9), static_cast<float>(y * k / 9)});
                }
            std::vector<Tri> f;
            for (std::uint32_t y = 0; y < 60; ++y)
                for (std::uint32_t x = 0; x < 60; ++x) {
                    const std::uint32_t i = y * 61 + x;
                    if (covered[static_cast<std::size_t>(y * 60 + x)] || !near_way({v[i].x + k / 2, v[i].y + k / 2, 0})) continue;
                    f.push_back({i, i + 1, i + 62}), f.push_back({i, i + 62, i + 61});
                }
            add("suelo_gencol_", "pasto.png", v, uv, f);
        }
    }

    // The triangles so that they are seen from the side their corners' normals look to.
    static void face_out(const std::vector<V3>& v, const std::vector<V3>& n, std::vector<Tri>& t) {
        for (auto& q : t) {
            const V3 &a = v[q[0]], &b = v[q[1]], &c = v[q[2]];
            const V3 u{b.x - a.x, b.y - a.y, b.z - a.z}, w{c.x - a.x, c.y - a.y, c.z - a.z};
            const V3 x{u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
            double d = 0;
            for (const auto i : q) d += x.x * n[i].x + x.y * n[i].y + x.z * n[i].z;
            if (d < 0) std::swap(q[1], q[2]);
        }
    }

    void add_splines() {
        for (const auto& t : tiles) {
            if (stop()) return;
            for (const auto& s : t.d.splines) {
                const auto def = spline::load_sli_shared(s.sli_path);
                if (!def || def->only_editor) continue;
                bool in = false;
                for (float d = 0; d <= s.length && !in; d += 20) {
                    const auto q = spline::evaluate_spline(s, d);
                    in = near_way({q.x + t.ox - zero.x, q.y + t.oy - zero.y, 0});
                }
                if (!in) continue;
                if (!opt.others && !ours(s.sli_path)) {
                    ++left_out;
                    continue;
                }
                // (pieces as long as 2 cm off the true curve allow: the editor's own are for a PC)
                const float r = std::fabs(s.radius);
                float piece = r > 0.01f ? (std::clamp)(std::sqrt(8.f * r * 0.02f), 0.7f, 20.f) : 40.f;
                if (s.start_grad != s.end_grad || s.delta_height != 0) piece = (std::min)(piece, 6.f);
                for (const auto& m : spline::build_spline_meshes(s, *def, opt.omsi_root, piece)) {
                    const auto file = gfx::dx12::resolve_texture_path_day(s.sli_path, path_utf8(m.texture_path), opt.omsi_root);
                    const auto [png, clear] = file ? picture(path_utf8(*file), m.alpha_mode != 0) : std::pair<std::string, bool>{"gris.png", false};
                    std::vector<V3> v, n;
                    std::vector<Uv> uv;
                    for (const auto& q : m.vertices) {
                        v.push_back({q.position[0] + t.ox - zero.x, q.position[1] + t.oy - zero.y, q.position[2] - zero.z});
                        n.push_back({q.normal[0], q.normal[1], q.normal[2]});
                        uv.push_back({q.uv[0], 1.f - q.uv[1]});
                    }
                    std::vector<Tri> f;
                    double up = 0;
                    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
                        f.push_back({m.indices[i], m.indices[i + 1], m.indices[i + 2]});
                        const V3 &a = v[f.back()[0]], &b = v[f.back()[1]], &c = v[f.back()[2]];
                        up += (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                    }
                    // (a street is seen from above: its strips all turn the same way)
                    double wide = 0;
                    for (const auto& q : f) {
                        const V3 &a = v[q[0]], &b = v[q[1]], &c = v[q[2]];
                        wide += std::fabs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
                    }
                    if (wide > 0.05 && std::fabs(up) > wide * 0.2) {
                        if (up < 0)
                            for (auto& q : f) std::swap(q[1], q[2]);
                    } else face_out(v, n, f);
                    add(clear ? "calle_transparent_" : "calle_gencol_", png, v, uv, f);
                }
            }
        }
    }

    std::map<fs::path, Model> models;
    const Model& model_of(const fs::path& sco_path, const sco::SceneryObject& sc) {
        const auto [it, fresh] = models.try_emplace(sco_path);
        Model& r = it->second;
        if (!fresh) return r;
        for (std::size_t mi = 0; mi < sc.meshes.size(); ++mi) {
            const auto& ref = sc.meshes[mi];
            if (ref.lod_index != sc.meshes[0].lod_index) continue; // (the nearest one)
            if (!ref.is_o3d) continue;
            const auto file = sco::resolve_sco_o3d(sc.sco_path.parent_path(), path_utf8(ref.mesh_file));
            const auto o = o3d::load_mapped_shared(file);
            if (!o || !o->valid()) continue;
            const auto& m = o->mesh();
            if (m.encrypted) {
                ++r.locked;
                const auto turn = o3d::o3d_mesh_draw_matrix(m);
                for (const auto& raw : o3d::decrypt_o3d_vertices(m)) { // (its size only: the model itself is not taken along)
                    const auto v = o3d::transform_vertex_with_ma4(raw, turn);
                    r.lo = {(std::min)(r.lo.x, static_cast<double>(v.position[0])), (std::min)(r.lo.y, static_cast<double>(v.position[1])), (std::min)(r.lo.z, static_cast<double>(v.position[2]))};
                    r.hi = {(std::max)(r.hi.x, static_cast<double>(v.position[0])), (std::max)(r.hi.y, static_cast<double>(v.position[1])), (std::max)(r.hi.z, static_cast<double>(v.position[2]))};
                }
                continue;
            }
            const auto mats = m.parse_materials();
            const auto turn = o3d::o3d_mesh_draw_matrix(m);
            std::vector<o3d::Vertex> vs;
            for (const auto& v : m.vertex_span()) vs.push_back(o3d::transform_vertex_with_ma4(v, turn));
            std::map<int, std::vector<Tri>> by;
            if (m.long_triangle_indices)
                for (const auto& t : m.triangle_u32_span()) by[t.material].push_back({t.i0, t.i1, t.i2});
            else
                for (const auto& t : m.triangle_u16_span()) by[t.material].push_back({t.i0, t.i1, t.i2});
            for (auto& [k, ts] : by) {
                ModelPart p;
                std::string tex = k >= 0 && static_cast<std::size_t>(k) < mats.size() ? mats[static_cast<std::size_t>(k)].texture : std::string();
                for (const auto& q : sc.materials) {
                    if (lower(q.diffuse_texture) != lower(tex) || (q.mesh_index >= 0 && q.mesh_index != static_cast<int>(mi))) continue;
                    if (q.alpha_mode != model_cfg::MatlAlphaMode::opaque) p.alpha = true;
                    if (q.use_text_texture) tex.clear(); // (letters the game draws)
                }
                if (tex.empty()) continue;
                if (const auto f = gfx::dx12::resolve_texture_path_day(file, tex, opt.omsi_root)) p.texture = path_utf8(*f);
                std::unordered_map<std::uint32_t, std::uint32_t> have;
                for (auto t : ts) {
                    if (t[0] >= vs.size() || t[1] >= vs.size() || t[2] >= vs.size()) continue;
                    for (auto& i : t) {
                        const auto [at, now] = have.try_emplace(i, static_cast<std::uint32_t>(p.v.size()));
                        if (now) {
                            const auto& v = vs[i];
                            p.v.push_back({v.position[0], v.position[1], v.position[2]});
                            p.n.push_back({v.normal[0], v.normal[1], v.normal[2]});
                            p.uv.push_back({v.uv[0], 1.f - v.uv[1]});
                        }
                        i = at->second;
                    }
                    p.t.push_back(t);
                }
                // which way its faces turn: as they are in the file, or the other way round where its normals say so
                // (files of either hand are about). One answer for the whole part.
                double same = 0;
                for (const auto& t : p.t) {
                    const V3 &a = p.v[t[0]], &b = p.v[t[1]], &c = p.v[t[2]];
                    const V3 u{b.x - a.x, b.y - a.y, b.z - a.z}, w{c.x - a.x, c.y - a.y, c.z - a.z};
                    const V3 x{u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
                    const auto& n = p.n[t[0]];
                    same += x.x * n.x + x.y * n.y + x.z * n.z > 0 ? 1 : -1;
                }
                const bool mirrored = o3d::o3d_draw_matrix_flips_winding(m); // (the axes swapped: its faces with them)
                // openOMSI and the game see clockwise faces; swapping two axes turns that round
                const bool turned = std::fabs(same) < 0.3 * static_cast<double>(p.t.size()) ? !mirrored : same < 0;
                if (turned)
                    for (auto& t : p.t) std::swap(t[1], t[2]);
                if (!p.t.empty()) r.parts.push_back(std::move(p));
            }
        }
        return r;
    }

    // ---- where a crossing's or a house's own file is protected: a plain one of ours in its place, laid out by the
    // ways cars and people take over it and by its size, which its .sco says openly ----
    int stand_ins = 0;
    static double turn3(const V3& a, const V3& b, const V3& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
    void ribbon(const std::vector<V3>& p, double half, double up, const char* png, const std::vector<V3>& road) {
        std::vector<V3> v;
        std::vector<Uv> uv;
        std::vector<Tri> t;
        double s = 0;
        const auto on_road = [&](const V3& q) {
            if (road.size() < 3) return false;
            for (std::size_t i = 0; i < road.size(); ++i)
                if (turn3(road[i], road[(i + 1) % road.size()], q) < 0) return false;
            return true;
        };
        bool was = false;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const V3 &a = p[i ? i - 1 : 0], &b = p[i + 1 < p.size() ? i + 1 : i];
            const double l = (std::max)(1e-6, flat(a, b)), nx = (b.y - a.y) / l * half, ny = -(b.x - a.x) / l * half;
            if (i) s += flat(p[i - 1], p[i]);
            v.push_back({p[i].x - nx, p[i].y - ny, p[i].z + up}), v.push_back({p[i].x + nx, p[i].y + ny, p[i].z + up});
            uv.push_back({0, static_cast<float>(s / 4)}), uv.push_back({static_cast<float>(half / 2), static_cast<float>(s / 4)});
            const bool here = on_road(p[i]);
            if (i && !(here && was)) {
                const auto k = static_cast<std::uint32_t>(v.size());
                t.push_back({k - 4, k - 3, k - 1}), t.push_back({k - 4, k - 1, k - 2});
            }
            was = here;
        }
        if (!t.empty()) add("cruce_gencol_", png, v, uv, t);
    }
    static std::vector<V3> hull_of(std::vector<V3> edge) { // the corners around them all, anticlockwise
        std::vector<V3> hull;
        std::sort(edge.begin(), edge.end(), [](const V3& a, const V3& b) { return std::tie(a.x, a.y) < std::tie(b.x, b.y); });
        for (int side = 0; side < 2; ++side) {
            const std::size_t base_n = hull.size();
            for (const auto& q : edge) {
                while (hull.size() >= base_n + 2 && turn3(hull[hull.size() - 2], hull.back(), q) <= 1e-6) hull.pop_back();
                hull.push_back(q);
            }
            hull.pop_back();
            std::reverse(edge.begin(), edge.end());
        }
        return hull;
    }
    // The same crossing as the editor's own generator makes it from the streets that end at its lanes. False: there are
    // none, or what comes out would stand in the way of one of its lanes (a kerb across it).
    int made_crossings = 0;
    bool generated_crossing(const Turn& at, const sco::SceneryObject& sc) {
        std::vector<std::vector<V3>> cars;
        std::vector<double> wide;
        bool feet = false;
        for (const auto& p : sc.paths) {
            feet = feet || p.type == 1;
            if (p.type != 0 || p.length < 0.3f) continue;
            if (auto l = object_line(at, p); l.size() > 1) cars.push_back(std::move(l)), wide.push_back((std::clamp)(static_cast<double>(p.width), 3.0, 8.0) / 2 + 0.2);
        }
        if (cars.empty()) return false;
        std::vector<map::SplineInst> arms;
        std::set<std::int32_t> had;
        for (const auto& t : tiles) {
            if (std::hypot(t.ox + t.size / 2 - zero.x - at.x, t.oy + t.size / 2 - zero.y - at.y) > t.size * 1.6) continue;
            for (const auto& s : t.d.splines) {
                if (s.length < 2.f || std::hypot(s.position.x + t.ox - zero.x - at.x, s.position.y + t.oy - zero.y - at.y) > 120.0 + s.length || had.count(s.id)) continue;
                const auto def = spline::load_sli_shared(s.sli_path);
                if (!def || def->only_editor || std::none_of(def->paths.begin(), def->paths.end(), [](const auto& p) { return p.typ == 0; })) continue;
                if (!opt.others && !ours(s.sli_path)) return false;
                bool on = false;
                for (const auto& p : def->paths) {
                    if (p.typ != 0) continue;
                    for (const float d : {0.f, s.length}) {
                        const auto q = spline::evaluate_spline(s, d, p.lateral, p.height);
                        const V3 e{q.x + t.ox - zero.x, q.y + t.oy - zero.y, q.z - zero.z};
                        for (const auto& l : cars) on = on || (flat(l.front(), e) < 1.5 && std::fabs(l.front().z - e.z) < 1) || (flat(l.back(), e) < 1.5 && std::fabs(l.back().z - e.z) < 1);
                    }
                }
                if (!on) continue;
                auto a = s;
                a.position.x += static_cast<float>(t.ox - zero.x), a.position.y += static_cast<float>(t.oy - zero.y), a.position.z -= static_cast<float>(zero.z);
                arms.push_back(std::move(a)), had.insert(s.id);
            }
        }
        if (arms.size() < 2) return false;
        editor::JunctionParams prm;
        prm.quiet = true;
        prm.pedestrians = prm.crossings = feet;
        prm.refuges = prm.turn_islands = prm.median_ext = false; // (nothing raised where its own lanes may run)
        editor::JunctionResult r;
        try {
            r = editor::build_junction(arms, opt.omsi_root, prm);
        } catch (const std::exception&) {
            return false;
        }
        if (!r.error.empty() || r.mesh.triangles.empty()) return false;
        const auto place = [&](std::uint32_t i) {
            const auto& q = r.mesh.vertices[i];
            return V3{q.position[0] + static_cast<double>(r.cx), q.position[1] + static_cast<double>(r.cy), q.position[2] + static_cast<double>(r.cz)};
        };
        // is anything higher than the road on its lanes?
        int seen = 0, blocked = 0;
        for (const auto& l : cars)
            for (const auto& p : l) {
                ++seen;
                for (const auto& t : r.mesh.triangles) {
                    const V3 a = place(t.i0), b = place(t.i1), c = place(t.i2);
                    const double k = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                    if (std::fabs(k) < 1e-6) continue;
                    const double u = ((p.x - a.x) * (c.y - a.y) - (p.y - a.y) * (c.x - a.x)) / k, w = ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / k;
                    if (u < 0 || w < 0 || u + w > 1) continue;
                    if (a.z + u * (b.z - a.z) + w * (c.z - a.z) > p.z + 0.09) {
                        ++blocked;
                        break;
                    }
                }
            }
        if (blocked * 20 > seen) return false;
        for (std::size_t m = 0; m < r.materials.size(); ++m) {
            const auto& mat = r.materials[m];
            std::string png;
            const bool paint = !mat.generated.empty() && mat.generated != "grass" && mat.generated != "kerbyellow";
            if (mat.generated == "grass") png = "pasto.png";
            else if (paint) png = mat.generated.rfind("tactile", 0) == 0 || mat.generated == "rampa" ? "vereda_propia.png" : mat.generated == "hatch" ? "marca_rayada.png" : "marca_blanca.png";
            else if (!mat.file.empty()) png = picture(path_utf8(mat.file), false).first;
            else if (!mat.token.empty())
                if (const auto f = gfx::dx12::resolve_texture_path_day(mat.sli, mat.token, opt.omsi_root)) png = picture(path_utf8(*f), false).first;
            if (png.empty() || png == "gris.png") png = "asfalto_propio.png";
            std::vector<V3> v;
            std::vector<Uv> uv;
            std::vector<Tri> ts;
            std::unordered_map<std::uint32_t, std::uint32_t> have;
            for (const auto& t : r.mesh.triangles) {
                if (t.material != m) continue;
                Tri q{t.i0, t.i1, t.i2};
                V3 n{0, 0, 0};
                for (const auto i : q) n.x += r.mesh.vertices[i].normal[0], n.y += r.mesh.vertices[i].normal[1], n.z += r.mesh.vertices[i].normal[2];
                const V3 a = place(q[0]), b = place(q[1]), c = place(q[2]);
                const V3 e{b.x - a.x, b.y - a.y, b.z - a.z}, g{c.x - a.x, c.y - a.y, c.z - a.z};
                if ((e.y * g.z - e.z * g.y) * n.x + (e.z * g.x - e.x * g.z) * n.y + (e.x * g.y - e.y * g.x) * n.z < 0) std::swap(q[1], q[2]);
                for (auto& i : q) {
                    const auto [it, now] = have.try_emplace(i, static_cast<std::uint32_t>(v.size()));
                    if (now) v.push_back(place(i)), uv.push_back({r.mesh.vertices[i].uv[0], 1.f - r.mesh.vertices[i].uv[1]});
                    i = it->second;
                }
                ts.push_back(q);
            }
            if (!ts.empty()) add(paint ? "calle_transparent_" : "cruce_gencol_", png, v, uv, ts);
        }
        // under it, its lanes: where one runs wider than the generator's road there is asphalt all the same
        for (std::size_t i = 0; i < cars.size(); ++i) ribbon(cars[i], wide[i], -0.04, "asfalto_propio.png", {});
        ++stand_ins, ++made_crossings;
        return true;
    }
    void plain_crossing(const Turn& at, const sco::SceneryObject& sc) {
        std::vector<std::vector<V3>> cars, feet;
        std::vector<double> wide;
        std::vector<V3> edge;
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (const auto& p : sc.paths) {
            if (p.type > 1 || p.length < 0.3f) continue;
            auto l = object_line(at, p);
            if (l.size() < 2) continue;
            if (p.type == 1) {
                feet.push_back(std::move(l));
                continue;
            }
            const double half = (std::clamp)(static_cast<double>(p.width), 3.0, 8.0) / 2 + 0.2;
            for (std::size_t i = 0; i < l.size(); ++i) {
                const V3 &a = l[i ? i - 1 : 0], &b = l[i + 1 < l.size() ? i + 1 : i];
                const double d = (std::max)(1e-6, flat(a, b)), nx = (b.y - a.y) / d * half, ny = -(b.x - a.x) / d * half;
                edge.push_back({l[i].x - nx, l[i].y - ny, l[i].z}), edge.push_back({l[i].x + nx, l[i].y + ny, l[i].z});
                x0 = (std::min)(x0, l[i].x), x1 = (std::max)(x1, l[i].x), y0 = (std::min)(y0, l[i].y), y1 = (std::max)(y1, l[i].y);
            }
            cars.push_back(std::move(l)), wide.push_back(half);
        }
        // the whole middle of a crossing, not only the lanes over it
        std::vector<V3> hull;
        if (cars.size() > 2 && x1 - x0 < 60 && y1 - y0 < 60) {
            hull = hull_of(std::move(edge));
            if (hull.size() >= 3) {
                V3 mid{0, 0, 0};
                for (const auto& l : cars) {
                    const V3& q = l[l.size() / 2];
                    mid.x += q.x / static_cast<double>(cars.size()), mid.y += q.y / static_cast<double>(cars.size()), mid.z += q.z / static_cast<double>(cars.size());
                }
                std::vector<V3> v{mid};
                std::vector<Uv> uv;
                std::vector<Tri> t;
                for (const auto& q : hull) v.push_back(q);
                for (auto& q : v) q.z -= 0.02, uv.push_back({static_cast<float>(q.x / 4), static_cast<float>(q.y / 4)});
                const auto n = static_cast<std::uint32_t>(hull.size());
                for (std::uint32_t i = 0; i < n; ++i) t.push_back({0, 1 + i, 1 + (i + 1) % n});
                add("cruce_gencol_", "asfalto_propio.png", v, uv, t);
            }
        }
        // pavement on the corners, under the road: no grass between the kerbs
        if (hull.size() >= 3 && !feet.empty()) {
            std::vector<V3> all = hull;
            for (const auto& l : feet)
                for (std::size_t i = 0; i < l.size(); ++i) {
                    const V3 &a = l[i ? i - 1 : 0], &b = l[i + 1 < l.size() ? i + 1 : i];
                    const double d = (std::max)(1e-6, flat(a, b)), nx = (b.y - a.y) / d * 1.1, ny = -(b.x - a.x) / d * 1.1;
                    all.push_back({l[i].x - nx, l[i].y - ny, 0}), all.push_back({l[i].x + nx, l[i].y + ny, 0});
                }
            std::vector<V3> v = hull_of(std::move(all));
            double low = 1e9;
            for (const auto& q : hull) low = (std::min)(low, q.z);
            std::vector<Uv> uv;
            std::vector<Tri> t;
            for (auto& q : v) q.z = low - 0.05, uv.push_back({static_cast<float>(q.x / 2), static_cast<float>(q.y / 2)});
            for (std::uint32_t i = 1; i + 1 < v.size(); ++i) t.push_back({0, i, i + 1});
            if (!t.empty()) add("cruce_gencol_", "vereda_propia.png", v, uv, t);
        }
        for (std::size_t i = 0; i < cars.size(); ++i) ribbon(cars[i], wide[i], 0, "asfalto_propio.png", {});
        for (const auto& l : feet) ribbon(l, 1.1, 0.02, "vereda_propia.png", hull);
        if (!cars.empty() || !feet.empty()) ++stand_ins;
    }
    // a box in the object's own metres; `tile`: metres one picture covers (0: the picture once a storey, windows)
    void plain_box(const Turn& at, const char* kind, const std::string& png, double x0, double x1, double y0, double y1, double z0, double z1, double tile, bool top = true) {
        std::vector<V3> v;
        std::vector<Uv> uv;
        std::vector<Tri> t;
        const double cx[] = {x0, x1, x1, x0}, cy[] = {y0, y0, y1, y1};
        const auto face = [&](const std::array<V3, 4>& q, double w, double h) {
            const auto n = static_cast<std::uint32_t>(v.size());
            const float u = static_cast<float>(tile > 0 ? w / tile : (std::max)(1.0, std::round(w / 3))), up = static_cast<float>(tile > 0 ? h / tile : (std::max)(1.0, std::round(h / 3)));
            for (const auto& p : q) v.push_back(at.point(p));
            uv.insert(uv.end(), {{0, 0}, {u, 0}, {u, up}, {0, up}});
            t.push_back({n, n + 1, n + 2}), t.push_back({n, n + 2, n + 3});
        };
        for (int k = 0; k < 4; ++k) {
            const int e = (k + 1) % 4;
            face({V3{cx[k], cy[k], z0}, V3{cx[e], cy[e], z0}, V3{cx[e], cy[e], z1}, V3{cx[k], cy[k], z1}}, k % 2 ? y1 - y0 : x1 - x0, z1 - z0);
        }
        if (top) face({V3{x0, y0, z1}, V3{x1, y0, z1}, V3{x1, y1, z1}, V3{x0, y1, z1}}, x1 - x0, y1 - y0);
        add(kind, png, v, uv, t);
    }
    void plain_house(const Turn& at, const V3& lo, const V3& hi, const std::string& name, bool flat_roof) {
        const double w = hi.x - lo.x, l = hi.y - lo.y, h = hi.z - lo.z;
        unsigned pick = 0;
        for (const char c : name) pick = pick * 31 + static_cast<unsigned char>(c);
        const std::string wall = "pared_propia" + (pick % 4 ? "_" + std::to_string(pick % 4 + 1) : std::string()) + ".png";
        if (flat_roof || h > 13 || (std::min)(w, l) > 18) {
            plain_box(at, "casa_", wall, lo.x, hi.x, lo.y, hi.y, lo.z, hi.z, 0, false);
            plain_box(at, "casa_", "gris.png", lo.x - 0.2, hi.x + 0.2, lo.y - 0.2, hi.y + 0.2, hi.z - 0.3, hi.z + 0.1, 4);
            return;
        }
        // walls, and a tiled roof along its longer side
        const double eave = hi.z - (std::clamp)((std::min)(w, l) * 0.45, h * 0.2, h * 0.5);
        plain_box(at, "casa_", wall, lo.x, hi.x, lo.y, hi.y, lo.z, eave, 0, false);
        const bool across = w > l; // the ridge runs along x
        const auto p = [&](double along, double side, double z) {
            return across ? V3{lo.x + along * w, lo.y + side * l, z} : V3{hi.x - side * w, lo.y + along * l, z};
        };
        const double run = across ? w : l, fall = std::hypot((across ? l : w) / 2, hi.z - eave);
        std::vector<V3> v;
        for (const auto& q : {p(0, 0, eave), p(1, 0, eave), p(1, 0.5, hi.z), p(0, 0.5, hi.z), p(1, 1, eave), p(0, 1, eave), p(0, 0.5, hi.z), p(1, 0.5, hi.z)}) v.push_back(at.point(q));
        const float u = static_cast<float>(run / 3), f = static_cast<float>(fall / 3);
        add("casa_", "tejas_propias.png", v, {{0, 0}, {u, 0}, {u, f}, {0, f}, {0, 0}, {u, 0}, {u, f}, {0, f}}, {{0, 1, 2}, {0, 2, 3}, {4, 5, 6}, {4, 6, 7}});
        v.clear(); // the two gables
        for (const auto& q : {p(1, 0, eave), p(1, 1, eave), p(1, 0.5, hi.z), p(0, 1, eave), p(0, 0, eave), p(0, 0.5, hi.z)}) v.push_back(at.point(q));
        add("casa_", "revoque_propio.png", v, {{0, 0}, {1, 0}, {0.5f, 1}, {0, 0}, {1, 0}, {0.5f, 1}}, {{0, 1, 2}, {3, 4, 5}});
    }
    // What stands in for an object whose file is protected: a plain one of ours of the same size and use
    void plain_thing(const Turn& at, const Model& m, const std::string& name) {
        const V3 &lo = m.lo, &hi = m.hi;
        const double w = hi.x - lo.x, l = hi.y - lo.y, h = hi.z - lo.z;
        if (!(w >= 0 && l >= 0 && h >= 0) || w > 150 || l > 150 || h > 200) return;
        const auto has = [&](std::initializer_list<const char*> k) { return std::any_of(k.begin(), k.end(), [&](const char* q) { return name.find(q) != std::string::npos; }); };
        const double mx = (lo.x + hi.x) / 2, my = (lo.y + hi.y) / 2;
        const bool tall = h > 1.8 && lo.z < 1.0;
        const auto pole = [&](double x, double y, double z0, double z1, double r) { plain_box(at, "objeto_", "metal_propio.png", x - r, x + r, y - r, y + r, z0, z1, 1); };
        if (!has({"ampel", "traffic", "semaf"}) && has({"light", "strlt", "lamp", "latern", "lbl-", "_rsl", "whip", "gibbet"}) && h > 0.05) {
            // the pole at the object's own point, its arm as far as the lamp hangs
            const double px = (std::clamp)(0.0, lo.x, hi.x), py = (std::clamp)(0.0, lo.y, hi.y);
            const double ex = hi.x - px > px - lo.x ? hi.x : lo.x, ey = hi.y - py > py - lo.y ? hi.y : lo.y;
            const bool x_way = std::fabs(ex - px) >= std::fabs(ey - py);
            const double tx = x_way ? ex : px, ty = x_way ? py : ey;
            if (tall) pole(px, py, lo.z, hi.z, 0.07);
            if (std::hypot(tx - px, ty - py) > 0.4) plain_box(at, "objeto_", "metal_propio.png", (std::min)(px, tx) - 0.04, (std::max)(px, tx) + 0.04, (std::min)(py, ty) - 0.04, (std::max)(py, ty) + 0.04, hi.z - 0.12, hi.z - 0.04, 1);
            plain_box(at, "objeto_", "claro_propio.png", tx - 0.16, tx + 0.16, ty - 0.16, ty + 0.16, hi.z - 0.22, hi.z - 0.1, 1);
        } else if (has({"warte", "shelter", "refugio"}) && w > 1 && l > 1 && h > 1.8) {
            for (const double x : {lo.x + 0.1, hi.x - 0.1})
                for (const double y : {lo.y + 0.1, hi.y - 0.1}) pole(x, y, lo.z, hi.z - 0.1, 0.05);
            plain_box(at, "casa_", "gris.png", lo.x, hi.x, lo.y, hi.y, hi.z - 0.14, hi.z, 2);
        } else if (has({"ampel", "traffic", "semaf"})) {
            if (tall) pole(mx, my, lo.z, hi.z, 0.05);
            plain_box(at, "objeto_", "oscuro_propio.png", mx - 0.15, mx + 0.15, my - 0.12, my + 0.12, (std::max)(lo.z, hi.z - 0.95), hi.z, 1);
        } else if (w >= 3 && l >= 3 && h >= 2.5) {
            plain_house(at, lo, hi, name, has({"supermar", "school", "schule", "halle", "hall", "garage", "tank", "bw_hoch", "platt"}));
        } else if (h > 1.8 && w < 2.5 && l < 2.5) {
            if (tall) pole(mx, my, lo.z, hi.z, 0.04);
            const double s = (std::min)(0.6, h * 0.25); // (a sign's plate as wide as the thing is)
            if ((std::max)(w, l) > 0.25) plain_box(at, "objeto_", "claro_propio.png", mx - (std::max)(0.02, w / 2), mx + (std::max)(0.02, w / 2), my - (std::max)(0.02, l / 2), my + (std::max)(0.02, l / 2), hi.z - s, hi.z, 1);
        } else if (h < 0.7 && w > 2 && l > 1) {
            plain_box(at, "cruce_gencol_", "vereda_propia.png", lo.x, hi.x, lo.y, hi.y, lo.z, hi.z, 2); // a platform
        } else if (h > 0.05 && h < 2.5 && w * l < 6) {
            plain_box(at, "objeto_", h > 1 || (std::min)(w, l) < 0.12 ? "claro_propio.png" : "gris.png", lo.x, hi.x, lo.y, hi.y, lo.z, hi.z, 1);
        } else return;
        ++stand_ins;
    }

    std::vector<std::pair<V3, int>> trees; // and which of the game's
    void add_objects() {
        std::size_t done = 0, all = 1;
        for (const auto& t : tiles) all += t.d.objects.size();
        for (const auto& t : tiles)
            for (const auto& o : t.d.objects) {
                if (stop()) return;
                if (++done % 500 == 0) pr.frac = 0.35f + 0.35f * static_cast<float>(done) / static_cast<float>(all);
                const auto* sc = sco::load_sco(o.sco_path);
                if (!sc) continue;
                const auto at = turn_of(t, o, sc);
                if (!near_way({at.x, at.y, 0})) continue;
                if (o.obj_type == 4 || sc->tree.valid) {
                    static constexpr int kLeaf[] = {26, 27, 28, 32};
                    const auto n = lower(path_utf8(o.sco_path.filename()) + " " + o.tree_texture);
                    const auto has = [&](std::initializer_list<const char*> w) { return std::any_of(w.begin(), w.end(), [&](const char* q) { return n.find(q) != std::string::npos; }); };
                    trees.push_back({{at.x, at.y, at.z}, has({"palm"}) ? 208 : has({"fir", "pine", "spruce", "tanne", "kiefer", "fichte", "conif"}) ? 60 : kLeaf[static_cast<std::size_t>(o.id) % 4]});
                    continue;
                }
                if (sc->only_editor_mesh || sc->meshes.empty() || sc->special == sco::ScoSpecial::Busstop || sc->special == sco::ScoSpecial::EntryPoint || sc->special == sco::ScoSpecial::Carpark ||
                    sc->special == sco::ScoSpecial::HelpArrow)
                    continue;
                if (!opt.others && !ours(o.sco_path)) {
                    if (lower(path_utf8(o.sco_path.filename())).find("people_standing") == std::string::npos) ++left_out;
                    continue;
                }
                const Model& m = model_of(o.sco_path, *sc);
                if (m.locked) {
                    ++locked;
                    if (!sc->paths.empty()) generated_crossing(at, *sc) ? void() : plain_crossing(at, *sc);
                    else if (m.parts.empty()) plain_thing(at, m, lower(path_utf8(o.sco_path)));
                }
                const bool ground = sc->surface || !sc->paths.empty();
                for (const auto& p : m.parts) {
                    const auto [png, clear] = p.texture.empty() ? std::pair<std::string, bool>{"gris.png", false} : picture(p.texture, p.alpha);
                    std::vector<V3> v;
                    v.reserve(p.v.size());
                    for (const auto& q : p.v) v.push_back(at.point(q));
                    add(clear ? "objeto_transparent_" : ground ? "cruce_gencol_" : "casa_", png, v, p.uv, p.t);
                }
            }
    }

    // ---- what is only there to say where ----
    File3ds marks;
    int grey = 0;
    void dot(const std::string& name, const V3& p) {
        Mesh3 m;
        m.name = name;
        m.v = {{p.x - 0.1, p.y - 0.1, p.z}, {p.x + 0.1, p.y - 0.1, p.z}, {p.x, p.y + 0.1, p.z}};
        m.uv.resize(3);
        m.t = {{0, 1, 2}};
        m.mat = {grey}; // (without a material the game drops it with its place)
        marks.meshes.push_back(std::move(m));
    }
    void box(const std::string& name, const At& a, double x0, double x1, double y0, double y1, double z0, double z1) {
        Mesh3 m;
        m.name = name;
        for (int i = 0; i < 8; ++i) m.v.push_back(beside(a, i & 4 ? x1 : x0, i & 2 ? y1 : y0, i & 1 ? z1 : z0));
        m.uv.resize(8);
        m.t = {{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5}, {0, 4, 5}, {0, 5, 1}, {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}};
        m.mat.assign(12, grey);
        marks.meshes.push_back(std::move(m));
    }
    static void text_file(const fs::path& p, const std::string& s) {
        std::ofstream o(p, std::ios::binary | std::ios::trunc);
        for (const char c : s) c == '\n' ? void(o << "\r\n") : void(o << c);
        if (!o) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
    }

    int n_halts = 0;
    void add_halts() {
        std::vector<V3> had;
        std::set<std::int32_t> seen;
        for (const auto& r : routes)
            for (std::size_t i = 0; i < r.halts.size(); ++i) {
                const auto& h = r.halts[i];
                const At a = r.way.at(h.s);
                const bool ends = i + 1 == r.halts.size();
                if (ends) { // everybody off, before it: unless another route goes on along there
                    const double from = (std::max)(0.0, h.s - 45);
                    const At b = r.way.at(from);
                    const bool shared = std::any_of(routes.begin(), routes.end(), [&](const Route& q) {
                        if (&q == &r) return false;
                        for (const auto& x : q.way.a)
                            if (flat(x.p, b.p) < 4 && std::fabs(wrap(x.h ? x.h - b.h : q.way.at(x.s).h - b.h)) < 60 && q.way.length() - x.s > 150) return true;
                        return false;
                    });
                    if (!shared && r.way.length() > 300) box("_force_exit_" + std::to_string(n_halts), b, -1.6, 1.6, -4, 4, -0.3, 3);
                }
                if (!seen.insert(h.id).second || std::any_of(had.begin(), had.end(), [&](const V3& q) { return flat(q, a.p) < 9; })) continue;
                had.push_back(a.p);
                const int no = ++n_halts;
                const std::string id = "zzParada" + std::to_string(no);
                box(id + "_trigger", a, h.left ? -2.6 : -1.3, h.left ? 1.3 : 2.6, -8, 6, -0.3, 3);
                if (i == 0 || ends) box("_low_speed_zone_" + std::to_string(no), a, -3, 3, -30, 20, -0.5, 4);
                constexpr int kPlaces = 15;
                for (int k = 0; k < kPlaces; ++k) {
                    char n[8];
                    std::snprintf(n, sizeof(n), ".%03d", k);
                    const double out = h.side + (h.left ? -1 : 1) * (k % 3) * 0.55;
                    dot(id + n, beside(a, out, -5.0 + k * 0.62, h.up));
                }
                text_file(tiles_dir / "busstops" / (id + ".txt"),
                          "[busstop]\nname=" + h.name + "\nisFirstStop=" + (i == 0 ? "1" : "0") + "\nisLatestStop=" + (ends ? "1" : "0") + "\nisLeft=" + (h.left ? "1" : "0") + "\nradius=1\npaxAmount=" +
                              std::to_string(h.people) + "\n\n[from_3d]\nreadFrom3D=1\nprefix=" + id + "\nmaxPathsToCheck=30\ndefPaxRotY=" + std::to_string(static_cast<int>(std::lround(wrap(a.h + (h.left ? 90 : -90))))) + "\n");
            }
    }

    // The ways cars and people go: lanes one after another, straight on where there is a choice.
    int n_cars = 0, n_people = 0;
    void add_traffic(int typ) {
        std::vector<const Lane*> v;
        for (const auto& l : lanes)
            if (l.typ == typ && l.p.size() >= 2) v.push_back(&l);
        std::vector<Lane> turned; // people go both ways: every other of their lanes against
        if (typ == 1) {
            for (std::size_t i = 0; i < v.size(); ++i)
                if (v[i]->dir == 2 && !v[i]->hop) turned.push_back(*v[i]), std::reverse(turned.back().p.begin(), turned.back().p.end());
            for (const auto& l : turned) v.push_back(&l);
        }
        const auto key = [](const V3& p) { return std::pair{static_cast<int>(std::floor(p.x / 2)), static_cast<int>(std::floor(p.y / 2))}; };
        std::map<std::pair<int, int>, std::vector<int>> starts;
        for (std::size_t i = 0; i < v.size(); ++i) starts[key(v[i]->p.front())].push_back(static_cast<int>(i));
        const auto after = [&](const Lane& l) {
            std::vector<int> r;
            const auto k = key(l.p.back());
            for (int y = -1; y <= 1; ++y)
                for (int x = -1; x <= 1; ++x)
                    if (const auto it = starts.find({k.first + x, k.second + y}); it != starts.end())
                        for (const int i : it->second)
                            if (flat(v[static_cast<std::size_t>(i)]->p.front(), l.p.back()) < 1.2 && std::fabs(v[static_cast<std::size_t>(i)]->p.front().z - l.p.back().z) < 1.0 &&
                                std::fabs(wrap(v[static_cast<std::size_t>(i)]->h0() - l.h1())) < 50)
                                r.push_back(i);
            return r;
        };
        std::vector<int> before(v.size(), 0);
        for (const auto* l : v)
            for (const int i : after(*l)) ++before[static_cast<std::size_t>(i)];
        std::vector<int> order;
        for (int pass = 0; pass < 2; ++pass)
            for (std::size_t i = 0; i < v.size(); ++i)
                if (!v[i]->hop && (before[i] == 0) == (pass == 0)) order.push_back(static_cast<int>(i));
        std::vector<bool> used(v.size());
        std::vector<std::vector<V3>> chains;
        for (const int first : order) {
            if (used[static_cast<std::size_t>(first)] || (typ == 0 && v[static_cast<std::size_t>(first)]->no_cars)) continue;
            std::vector<V3> c;
            double len = 0;
            for (int i = first; i >= 0 && len < 3000;) {
                const Lane& l = *v[static_cast<std::size_t>(i)];
                used[static_cast<std::size_t>(i)] = true;
                c.insert(c.end(), l.p.begin(), l.p.end());
                len += l.length();
                int best = -1;
                double turn = 1e9;
                for (const int k : after(l)) {
                    const Lane& q = *v[static_cast<std::size_t>(k)];
                    if (used[static_cast<std::size_t>(k)] || (typ == 0 && q.no_cars)) continue;
                    if (q.hop) { // (one that leads on)
                        const auto on = after(q);
                        if (std::none_of(on.begin(), on.end(), [&](int x) { return !used[static_cast<std::size_t>(x)]; })) continue;
                    }
                    if (const double d = std::fabs(wrap(q.h1() - l.h1())); d < turn) turn = d, best = k;
                }
                i = best;
            }
            if (len > (typ == 0 ? 60 : 40)) chains.push_back(std::move(c));
        }
        const auto length = [](const std::vector<V3>& c) {
            double l = 0;
            for (std::size_t i = 1; i < c.size(); ++i) l += flat(c[i - 1], c[i]);
            return l;
        };
        std::sort(chains.begin(), chains.end(), [&](const auto& a, const auto& b) { return length(a) > length(b); });
        if (chains.size() > (typ == 0 ? 90u : 70u)) chains.resize(typ == 0 ? 90 : 70);
        const std::string kind = typ == 0 ? "xxAuto" : "xxGente";
        const fs::path dir = tiles_dir / (typ == 0 ? "aivehicles" : "aipeople");
        for (const auto& c : chains) {
            // a place every 12 m, closer in a bend; never so close that a car stands still
            std::vector<V3> p{c.front()};
            double since = 0, h = heading(c[0], c[1]);
            for (std::size_t i = 1; i < c.size(); ++i) {
                const double d = flat(c[i - 1], c[i]);
                if (d < 0.05) continue;
                const double now = heading(c[i - 1], c[i]);
                since += d;
                if (since >= 12 || (since >= 3 && std::fabs(wrap(now - h)) > 9) || (i + 1 == c.size() && since > 2)) p.push_back(c[i]), since = 0, h = now;
            }
            if (p.size() < 3) continue;
            if (p.size() > 990) p.resize(990);
            const std::string id = kind + std::to_string(typ == 0 ? ++n_cars : ++n_people);
            for (std::size_t k = 0; k < p.size(); ++k) {
                char n[12];
                std::snprintf(n, sizeof(n), ".%03d", static_cast<int>(k));
                dot(id + n, {p[k].x, p[k].y, p[k].z + 0.15});
            }
            text_file(dir / (id + ".txt"), "[automatic_setup]\nenabled=1\nreverse=0\nloop=0\n\n[from_3d]\nreadFrom3D=1\nprefix=" + id + "\nmaxPathsToCheck=999\n\n[defaults]\nisSpawner=1\n" +
                                               (typ == 0 ? "isBusSpawner=0\nrightBlinker=0\nleftBlinker=0\nspawnInterval=12\napplySpeedMultiplier=0\nspeedMultiplier=1\n" : "spawnInterval=20\nallowBicycle=0\n"));
        }
    }

    // The game's own buses along the chosen lines, as far apart as their timetable has them.
    int n_buses = 0;
    void add_bus_ways() {
        for (const auto& r : routes) {
            if (std::find(opt.bus_trips.begin(), opt.bus_trips.end(), r.trip->name) == opt.bus_trips.end()) continue;
            const double len = r.way.length();
            if (len < 60) continue;
            const double far_on = (std::max)(12.0, len / 900);
            const std::string id = "xxBus" + std::to_string(++n_buses);
            int k = 0;
            double was = -1e9, h = 0;
            for (double s = 0; s <= len && k < 990; s += 1) {
                const At a = r.way.at(s);
                if (k && s - was < far_on && !(s - was >= 3 && std::fabs(wrap(a.h - h)) > 9)) continue;
                char n[12];
                std::snprintf(n, sizeof(n), ".%03d", k++);
                dot(id + n, beside(a, 0, 0, 0.15));
                was = s, h = a.h;
            }
            const int every = every_of(r.departures);
            text_file(tiles_dir / "aivehicles" / (id + ".txt"), "[automatic_setup]\nenabled=1\nreverse=0\nloop=0\n\n[from_3d]\nreadFrom3D=1\nprefix=" + id + "\nmaxPathsToCheck=999\n\n[defaults]\nisSpawner=1\nisBusSpawner=1\nrightBlinker=0\nleftBlinker=0\nspawnInterval=" +
                                                                 std::to_string((std::clamp)(every ? every * 60 : 900, 60, 3600)) + "\napplySpeedMultiplier=0\nspeedMultiplier=1\n");
        }
        std::error_code ec;
        int k = 0;
        for (const auto& d : opt.ai_buses) {
            if (!fs::is_directory(d, ec)) continue;
            fs::create_directories(base / "aibuses_v1", ec);
            fs::copy(d, base / "aibuses_v1" / d.filename(), fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
            if (!ec) ++k;
        }
        char b[200];
        if (n_buses) {
            std::snprintf(b, sizeof(b), tr_lit("%d líneas con buses de IA, según la frecuencia de su horario."), n_buses);
            note(b);
        }
        if (k) {
            std::snprintf(b, sizeof(b), tr_lit("%d modelos de buses de IA copiados al mapa."), k);
            note(b);
        }
    }
    // What the game has no place for: the timetable, to be read beside it.
    void add_timetable() {
        std::string s;
        for (const auto& r : routes) {
            s += (r.line.empty() ? "" : r.line + "  ") + (r.terminus.empty() ? r.entry : r.terminus) + "\n";
            for (std::size_t i = 0; i < r.departures.size(); ++i) s += (i % 12 ? "  " : i ? "\n  " : "  ") + clock_of(r.departures[i]);
            s += "\n";
            for (const auto& h : r.halts) s += "    - " + h.name + "\n";
            s += "\n";
        }
        text_file(base / "horarios.txt", s);
    }

    void add_trees() {
        const std::size_t every = trees.size() / 1500 + 1; // (each is a whole model to the game)
        for (std::size_t i = 0; i < trees.size(); i += every) {
            char n[32];
            std::snprintf(n, sizeof(n), "_utree%03d_.%04d", trees[i].second, static_cast<int>(n_trees++));
            dot(n, trees[i].first);
        }
        if (every > 1) {
            char b[200];
            std::snprintf(b, sizeof(b), tr_lit("Árboles: va uno de cada %d, para que ande en celulares."), static_cast<int>(every));
            note(b);
        }
    }

    // ---- the GPS: a ribbon over each route, and its stops ----
    void add_gps() {
        File3ds f;
        const int blue = mat_in(f, "gps.png"), amber = mat_in(f, "gps_parada.png");
        for (const auto& r : routes) {
            const std::string nm = "_gps_" + r.entry + "_";
            std::vector<At> p; // only where it bends
            for (double s = 0;; s += 4) {
                const bool last = s >= r.way.length();
                const At a = r.way.at(s);
                if (p.empty() || last || a.s - p.back().s > 60 || std::fabs(wrap(a.h - p.back().h)) > 4) p.push_back(a);
                if (last) break;
            }
            const std::size_t part = (std::max)(std::size_t{40}, p.size() / 8 + 1);
            int no = 0;
            for (std::size_t from = 0; from + 1 < p.size(); from += part) {
                Mesh3 m;
                m.name = nm + "linea" + std::to_string(no++);
                const std::size_t to = (std::min)(p.size() - 1, from + part);
                for (std::size_t i = from; i <= to; ++i) {
                    At a = p[i];
                    if (i > 0 && i + 1 < p.size()) a.h = p[i - 1].h + wrap(p[i].h - p[i - 1].h) * 0.5;
                    m.v.push_back(beside(a, -3.2, 0, 0.7)), m.v.push_back(beside(a, 3.2, 0, 0.7));
                    m.uv.push_back({0, 0}), m.uv.push_back({1, 0});
                    if (i == from) continue;
                    const auto k = static_cast<std::uint32_t>(m.v.size());
                    m.t.push_back({k - 4, k - 3, k - 1}), m.t.push_back({k - 4, k - 1, k - 2});
                }
                m.mat.assign(m.t.size(), blue);
                f.meshes.push_back(std::move(m));
            }
            Mesh3 q;
            q.name = nm + "paradas";
            for (const auto& h : r.halts) {
                const At a = r.way.at(h.s);
                const auto k = static_cast<std::uint32_t>(q.v.size());
                q.v.push_back(beside(a, 0, 0, 1.0)), q.uv.push_back({});
                for (int i = 0; i < 12; ++i) q.v.push_back(beside(a, std::cos(i * kPi / 6) * 6, std::sin(i * kPi / 6) * 6, 1.0)), q.uv.push_back({});
                for (std::uint32_t i = 0; i < 12; ++i) q.t.push_back({k, k + 1 + i, k + 1 + (i + 1) % 12});
            }
            q.mat.assign(q.t.size(), amber);
            if (!q.t.empty()) f.meshes.push_back(std::move(q));
        }
        if (!write_3ds(tiles_dir / "gps.3ds", f)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
    }

    // ---- pictures of the menus and the signs ----
    static bool png_of(const fs::path& p, const rg::Image& im) {
        std::vector<std::uint8_t> v(im.bgr);
        for (std::size_t i = 0; i + 2 < v.size(); i += 3) std::swap(v[i], v[i + 2]);
        return write_png(p, im.w, im.h, 3, v.data());
    }
    // The streets from above with the chosen routes over them, its title below.
    [[nodiscard]] rg::Image plan(const std::vector<const Route*>& on, const std::string& number, const std::string& title, const std::string& below) const {
        constexpr int W = 640, H = 360, kBand = 66, K = 2;
        constexpr rg::Rgb kInk[] = {{255, 196, 0}, {60, 190, 255}, {255, 104, 84}, {120, 225, 110}, {225, 130, 255}};
        rg::Image big;
        big.w = W * K, big.h = H * K;
        big.bgr.resize(static_cast<std::size_t>(big.w) * static_cast<std::size_t>(big.h) * 3);
        for (std::size_t i = 0; i < big.bgr.size(); i += 3) big.bgr[i] = 52, big.bgr[i + 1] = 46, big.bgr[i + 2] = 40;
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (const auto* r : on)
            for (const auto& a : r->way.a) x0 = (std::min)(x0, a.p.x), x1 = (std::max)(x1, a.p.x), y0 = (std::min)(y0, a.p.y), y1 = (std::max)(y1, a.p.y);
        const double mpp = (std::max)({(x1 - x0) / (W * 0.86), (y1 - y0) / ((H - kBand) * 0.80), 0.8}) / K;
        const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
        const auto px = [&](const V3& p) { return std::pair{big.w * 0.5 + (p.x - cx) / mpp, (H - kBand) * K * 0.5 - (p.y - cy) / mpp}; };
        const auto stroke = [&](const V3& a, const V3& b, double rad, rg::Rgb c) {
            const auto [ax, ay] = px(a);
            const auto [bx, by] = px(b);
            const int u0 = (std::max)(0, static_cast<int>((std::min)(ax, bx) - rad)), u1 = (std::min)(big.w - 1, static_cast<int>((std::max)(ax, bx) + rad + 1));
            const int v0 = (std::max)(0, static_cast<int>((std::min)(ay, by) - rad)), v1 = (std::min)(big.h - 1, static_cast<int>((std::max)(ay, by) + rad + 1));
            const double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
            for (int y = v0; y <= v1; ++y)
                for (int x = u0; x <= u1; ++x) {
                    const double t = l2 > 0 ? (std::clamp)(((x - ax) * dx + (y - ay) * dy) / l2, 0.0, 1.0) : 0;
                    if (std::hypot(ax + dx * t - x, ay + dy * t - y) > rad) continue;
                    auto* q = &big.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(big.w) + static_cast<std::size_t>(x)) * 3];
                    q[0] = static_cast<std::uint8_t>(c.b), q[1] = static_cast<std::uint8_t>(c.g), q[2] = static_cast<std::uint8_t>(c.r);
                }
        };
        for (const auto& l : town)
            if (l.typ == 0)
                for (std::size_t i = 1; i < l.p.size(); ++i) stroke(l.p[i - 1], l.p[i], (std::max)(1.6, 2.2 / mpp), {116, 122, 130});
        for (const auto& l : lanes)
            if (l.typ == 0)
                for (std::size_t i = 1; i < l.p.size(); ++i) stroke(l.p[i - 1], l.p[i], (std::max)(1.6, 2.2 / mpp), {116, 122, 130});
        const auto route = [&](const Route& r, double rad, rg::Rgb c) {
            V3 was = r.way.a[0].p;
            for (const auto& a : r.way.a)
                if (flat(was, a.p) > mpp * 2 || &a == &r.way.a.back()) stroke(was, a.p, rad, c), was = a.p;
        };
        for (const auto* r : on) route(*r, 5.2 * K, {20, 22, 28});
        for (std::size_t i = on.size(); i-- > 0;) route(*on[i], 3.2 * K, kInk[i % std::size(kInk)]);
        for (const auto* r : on)
            for (std::size_t i = 0; i < r->halts.size(); ++i) {
                const bool end = i == 0 || i + 1 == r->halts.size();
                const V3 p = r->way.at(r->halts[i].s).p;
                if (end || on.size() == 1) stroke(p, p, (end ? 6.5 : 3.6) * K, {20, 22, 28}), stroke(p, p, (end ? 4.8 : 2.3) * K, {255, 255, 255});
            }
        rg::Image im = rg::half_image(std::move(big), W);
        for (int y = H - kBand; y < H; ++y)
            for (int x = 0; x < W * 3; ++x) im.bgr[static_cast<std::size_t>(y * W * 3 + x)] = 26;
        const rg::Rgb white{245, 245, 245}, dim{180, 186, 194}, dark{24, 24, 28};
        const int mid = H - kBand / 2;
        int x = 14;
        if (!number.empty()) {
            const int nw = rg::draw_text(im, number, 0, mid, W / 3, 32, true, nullptr);
            for (int v = mid - 22; v < mid + 22; ++v)
                for (int u = 12; u < 12 + nw + 24; ++u) {
                    auto* q = &im.bgr[static_cast<std::size_t>((v * W + u) * 3)];
                    q[0] = static_cast<std::uint8_t>(kInk[0].b), q[1] = static_cast<std::uint8_t>(kInk[0].g), q[2] = static_cast<std::uint8_t>(kInk[0].r);
                }
            rg::draw_text(im, number, 24, mid, 24 + nw + 4, 32, true, &dark);
            x = 12 + nw + 24 + 14;
        }
        rg::draw_text(im, title, x, below.empty() ? mid : mid - 13, W - 10, 23, true, &white);
        if (!below.empty()) rg::draw_text(im, below, x, mid + 15, W - 10, 17, false, &dim);
        return im;
    }
    static rg::Image sign(int w, int h, const std::string& s, rg::Rgb ground, rg::Rgb ink) {
        rg::Image im;
        im.w = w, im.h = h;
        im.bgr.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
        for (std::size_t i = 0; i < im.bgr.size(); i += 3) im.bgr[i] = static_cast<std::uint8_t>(ground.b), im.bgr[i + 1] = static_cast<std::uint8_t>(ground.g), im.bgr[i + 2] = static_cast<std::uint8_t>(ground.r);
        int px = h * 7 / 10;
        while (px > 9 && rg::draw_text(im, s, 0, h / 2, 100000, px, true, nullptr) > w * 94 / 100) px -= 2;
        const int tw = rg::draw_text(im, s, 0, h / 2, 100000, px, true, nullptr);
        rg::draw_text(im, s, (std::max)(2, (w - tw) / 2), h / 2, w, px, true, &ink);
        return im;
    }
    void add_menus() {
        const std::string name = opt.name;
        std::vector<const Route*> all;
        std::string refs;
        std::set<std::string> had;
        for (const auto& r : routes) {
            all.push_back(&r);
            if (had.insert(r.line).second && had.size() <= 6) refs += (refs.empty() ? "" : " · ") + r.line;
        }
        if (!png_of(base / "preview.png", plan(all, had.size() == 1 ? routes[0].line : "", name, had.size() == 1 ? routes[0].halts.empty() ? "" : routes[0].halts.front().name + " - " + routes[0].halts.back().name : refs)))
            throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        std::string list, points;
        int no = 0;
        for (const auto& r : routes) {
            const fs::path d = base / "dest" / r.entry;
            fs::create_directories(d);
            const std::string from = r.halts.empty() ? "" : r.halts.front().name;
            char km[64];
            std::snprintf(km, sizeof(km), "%.1f km", r.way.length() / 1000);
            char stops[48];
            std::snprintf(stops, sizeof(stops), tr_lit("%d paradas"), static_cast<int>(r.halts.size()));
            std::string under = std::string(km) + " · " + stops;
            if (r.departures.empty()) under = (from.empty() ? "" : from + " · ") + under;
            else {
                under += " · " + clock_of(r.departures.front()) + " - " + clock_of(r.departures.back());
                if (const int e = every_of(r.departures)) {
                    char ev[64];
                    std::snprintf(ev, sizeof(ev), tr_lit("cada %d min"), e);
                    under += std::string(" · ") + ev;
                }
            }
            const std::string to = r.terminus.empty() ? r.entry : r.terminus;
            png_of(d / "preview.png", plan({&r}, r.line, to, under));
            const rg::Rgb black{12, 12, 12}, amber{255, 176, 20}, white{245, 245, 245};
            const std::string whole = r.line.empty() ? to : r.line + "  " + to;
            png_of(d / "1.png", sign(1024, 128, whole, black, amber));
            png_of(d / "capelinhaDigital.png", sign(256, 128, r.line, black, amber));
            png_of(d / "capelinhaPVC.png", sign(256, 128, r.line, white, black));
            png_of(d / "lonaLinha.png", sign(1024, 128, to, black, white)); // (the guide has these two the other way round: by their sizes)
            png_of(d / "lonaDestino.png", sign(256, 128, r.line, black, white));
            png_of(d / "placa1.png", sign(400, 350, whole, white, black));
            png_of(d / "placa2.png", sign(512, 142, whole, white, black));
            png_of(d / "placa3.png", sign(512, 142, from.empty() ? to : from, white, black));
            const At a = r.way.at(r.halts.empty() ? 0 : (std::max)(0.0, r.halts.front().s - 2));
            char b[400];
            std::snprintf(b, sizeof(b), "[entrypoint_%d]\nname=%s\nposX=%.3f\nposY=%.3f\nposZ=%.3f\nrotX=\nrotY=%.2f\nrotZ=\n\n", ++no, r.entry.c_str(), a.p.x, a.p.z + 0.35, a.p.y, wrap(a.h));
            points += b;
            list += r.entry + "\n";
        }
        text_file(tiles_dir / "entrypoints_list.txt", list);
        text_file(tiles_dir / "entrypoints.txt", points);
    }

    void run() {
        const fs::path maps = opt.mods_dir / "maps";
        base = maps / opt.name, tiles_dir = base / "tiles" / "principal";
        load();
        if (stop()) return;
        find_routes();
        stage(tr_lit("Líneas y paradas"), 0.12f);
        find_lanes();
        std::error_code ec;
        if (fs::exists(base, ec)) { // (one exported before: only its own)
            if (!fs::exists(base / "hecho_con_feditor.txt", ec)) throw std::runtime_error(tr_lit("En Proton ya hay un mapa con ese nombre que no hizo Feditor: elegí otro."));
            fs::remove_all(base, ec);
        }
        for (const char* d : {"aivehicles", "aipeople", "busstops"}) fs::create_directories(tiles_dir / d);
        for (const char* d : {"textures", "dest", "skins/0/pbc"}) fs::create_directories(base / d);
        text_file(base / "hecho_con_feditor.txt", "Map made with Feditor OMSI 2 out of: " + clean_name(path_utf8(opt.map_dir.filename())) +
                                                      "\nStreets and buildings: (c) OpenStreetMap contributors (ODbL), where the map came from its data.\nhttps://github.com/FelixAyram/Feditor-OMSI-2\n");
        own_pictures();
        grey = mat_in(marks, "gris.png");
        stage(tr_lit("Mallas y texturas"), 0.18f);
        add_ground();
        add_splines();
        stage(tr_lit("Mallas y texturas"), 0.35f);
        add_objects();
        if (stop()) return;
        stage(tr_lit("Líneas y paradas"), 0.72f);
        add_halts();
        if (opt.traffic) add_traffic(0);
        add_bus_ways();
        add_timetable();
        if (opt.people) add_traffic(1);
        if (opt.trees) add_trees();
        add_gps();
        stage(tr_lit("Miniaturas y carteles"), 0.80f);
        add_menus();
        stage(tr_lit("Mallas y texturas"), 0.88f);
        while (!writing.empty()) wrote_one();
        for (auto& [k, p] : piles) flush(k, p);
        int no = 0;
        for (const auto& [k, f] : files)
            if (!write_3ds(tiles_dir / ("zona_" + std::to_string(++no) + ".3ds"), f)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        if (!marks.meshes.empty() && !write_3ds(tiles_dir / "auxiliares.3ds", marks)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        if (stop()) return;
        // (last: the game only lists a map that is whole)
        const fs::path txt = maps / (opt.name + ".map.txt");
        text_file(txt, "[map]\nbaseDir=" + opt.name + "\nmodelsDir=principal\ntextures=textures\nmapModVersion=4\nuseStandardShader=1\npreview=preview.png\n");
        char b[300];
        std::snprintf(b, sizeof(b), tr_lit("%d recorridos, %d paradas, %d caminos de autos, %d de peatones, %d árboles, %d mil triángulos."), static_cast<int>(routes.size()), n_halts, n_cars, n_people, static_cast<int>(n_trees),
                      static_cast<int>(triangles / 1000));
        note(b);
        if (left_out) {
            std::snprintf(b, sizeof(b), tr_lit("%d objetos y calles de otros autores no se llevaron."), left_out);
            note(b);
        }
        if (locked) {
            std::snprintf(b, sizeof(b), tr_lit("%d objetos protegidos por su autor no se llevaron."), locked);
            note(b);
            if (stand_ins) {
                std::snprintf(b, sizeof(b), tr_lit("En %d de esos lugares va un reemplazo simple hecho por Feditor."), stand_ins);
                note(b);
            }
        }
        if (no_picture) {
            std::snprintf(b, sizeof(b), tr_lit("%d texturas no se pudieron leer: van con un color liso."), no_picture);
            note(b);
        }
        if (triangles > 1500000) note(tr_lit("Es un mapa pesado para Proton, que lo carga entero: con menos líneas o menos ancho va mejor."));
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.out = txt;
    }
};

} // namespace

std::string clean_name(const std::string& s) {
    std::wstring w = wide(s, CP_UTF8);
    if (w.empty()) w = wide(s, CP_ACP);
    if (std::any_of(w.begin(), w.end(), [](wchar_t c) { return (c >= 0x370 && c < 0x2000) || c >= 0x2E80; })) w = wide(text::to_latin(utf8(w)), CP_UTF8); // (another alphabet: nothing was left of it)
    std::wstring d(w.size() * 4 + 8, L'\0');
    const int n = NormalizeString(NormalizationKD, w.data(), static_cast<int>(w.size()), d.data(), static_cast<int>(d.size()));
    d.resize(static_cast<std::size_t>((std::max)(n, 0)));
    std::string o;
    for (const wchar_t c : d) {
        if (c == L'ß') o += "ss";
        else if (c == L'ø') o += 'o';
        else if (c == L'Ø') o += 'O';
        else if (c == L'ł') o += 'l';
        else if (c == L'Ł') o += 'L';
        else if (c == L'æ') o += "ae";
        else if (c < 128 && (std::isalnum(static_cast<int>(c)) || c == L'-' || c == L'_')) o += static_cast<char>(c);
        else if (c >= 0x300 && c < 0x370) continue; // (an accent)
        else if (!o.empty() && o.back() != ' ') o += ' ';
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}

std::vector<RouteInfo> list_routes(const fs::path& map_dir) {
    std::vector<RouteInfo> r;
    tt::TimeTableData d;
    if (!tt::load_ttdata(map_dir / "TTData", d)) return r;
    std::set<std::string> chosen;
    if (rg::Options o; rg::made_with(map_dir, o))
        for (const auto& l : o.lines) chosen.insert(l.ref);
    std::unordered_map<std::string, bool> user; // trips a player's line has
    for (const auto& l : d.lines)
        for (const auto& t : l.tours)
            for (const auto& x : t.trips) user[x.trip_name] = user[x.trip_name] || l.user_allowed;
    for (const auto& t : d.trips) {
        const auto tr = track_of(d, t);
        if (tr == d.tracks.end() || tr->entries.empty() || t.stations.size() < 2) continue;
        RouteInfo i;
        i.trip = t.name;
        i.line = to_utf8(t.line), i.terminus = to_utf8(t.terminus);
        i.stops = static_cast<int>(t.stations.size());
        for (const auto& e : tr->entries) i.km += e.length / 1000;
        i.departures = departures_of(d, t.name), i.every = every_of(i.departures);
        const auto n = lower(t.name);
        i.own = user[t.name] && n.find("_depot_in") == std::string::npos && n.find("_depot_out") == std::string::npos && (chosen.empty() || chosen.count(i.line) > 0);
        r.push_back(std::move(i));
    }
    std::stable_sort(r.begin(), r.end(), [](const auto& a, const auto& b) { return std::tuple(!a.own, a.line) < std::tuple(!b.own, b.line); });
    return r;
}

fs::path find_mods_dir() {
    const auto known = [](const KNOWNFOLDERID& id) {
        PWSTR p = nullptr;
        fs::path r;
        if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
        CoTaskMemFree(p);
        return r;
    };
    std::ifstream in(known(FOLDERID_LocalAppDataLow) / "Via Mep" / "Proton Bus Simulator" / "settings.txt");
    std::string l, dir;
    bool custom = false;
    while (std::getline(in, l)) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l == "useCustomModsDir=1") custom = true;
        else if (l.starts_with("modsDir=")) dir = l.substr(8);
    }
    std::error_code ec;
    if (custom && !dir.empty() && fs::is_directory(fs::u8path(dir), ec)) return fs::u8path(dir);
    return known(FOLDERID_Documents) / "Proton Bus Mods";
}

fs::path mods_dir_of(const fs::path& picked, bool* was_game) {
    std::error_code ec;
    const auto game_in = [&](const fs::path& d) { return fs::exists(d / "Proton Bus Simulator.exe", ec) || fs::is_directory(d / "Proton Bus Simulator_Data", ec); };
    bool game = game_in(picked) || lower(path_utf8(picked.filename())) == "proton bus simulator_data";
    if (!game)
        for (fs::directory_iterator it(picked, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && !game; it.increment(ec))
            game = it->is_directory(ec) && game_in(it->path());
    if (was_game) *was_game = game;
    if (game) return find_mods_dir();
    return lower(path_utf8(picked.filename())) == "maps" ? picked.parent_path() : picked;
}

void run_export(const ExportOptions& given, Progress& pr) {
    ExportOptions opt = given;
    opt.name = clean_name(opt.name);
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // (the pictures' decoder)
    try {
        if (opt.name.empty()) throw std::runtime_error(tr_lit("Nombre del mapa nuevo"));
        Out o{opt, pr};
        o.run();
        pr.ok = !pr.cancel;
    } catch (const std::exception& e) {
        log::warn(std::string("proton export: ") + e.what());
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.error = e.what();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::proton
