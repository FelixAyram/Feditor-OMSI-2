// A map of Euro Truck Simulator 2 as an OMSI one. Its streets are cubics between nodes: they come out as chains of arcs, which
// is what OMSI's splines are, on .sli made here with as many lanes as the street has there. The ground of streets, terrains and
// patches goes on OMSI's net of 5 m.
#include "ets2/job.hpp"
#include "ets2/omsi_io.hpp"
#include "ets2/open.hpp"
#include "ets2/sector.hpp"
#include "ets2/sii.hpp"
#include "ets2/things.hpp"
#include "omsi/map_elsewhere.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <unordered_set>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {
namespace {
namespace fs = std::filesystem;
using om::Key;

constexpr double kStep = om::kTile / (om::kSide - 1);
constexpr double kLane = 4.5; // the game's lanes are that wide

struct Look {
    std::string token;
    om::Profile p;
    std::string sli; // in Splines\...
    bool known = false;
};

struct In {
    const ImportOptions& opt;
    Job job;
    Files files;
    std::vector<Sector> sectors;
    std::unordered_map<u64, Node> nodes;
    std::unordered_map<std::string, Unit> looks_def;
    std::map<std::string, Look> looks;
    om::Map m;
    fs::path map_dir, sli_dir;
    std::string sli_rel;
    std::optional<Things> things;
    bool made_map = false, made_sli = false;
    double metres = 0;
    int n_splines = 0, n_own = 0, n_boxes = 0, n_trees = 0, n_cross = 0;

    In(const ImportOptions& o, Progress& p) : opt(o), job(p) {}

    [[nodiscard]] bool wanted(const V3& p) const { return opt.radius_m <= 0 || std::hypot(p.x - opt.center_x, p.z - opt.center_z) <= opt.radius_m; }

    void read_sectors() {
        job.stage("Leyendo el mapa de Euro Truck Simulator 2", 0.02f);
        std::vector<std::string> notes;
        open_all(files, opt.mods, opt.game_dir, &notes);
        for (auto& n : notes) job.note(n);
        const auto list = map_sectors(files, opt.map, opt.whole_map).names;
        if (list.empty()) throw std::runtime_error("Ese mapa no está en los archivos elegidos, o no se puede leer.");
        u32 version = 0;
        if (const auto mbd = files.read("map/" + opt.map + ".mbd")) version = read_mbd(*mbd).version; // (a mod that adds to the game's map has none)
        if (version > kVersion) job.note(tr_lit("El mapa es de una versión del juego más nueva que la que Feditor conoce: puede faltar algo."));
        std::size_t done = 0;
        std::unordered_set<u64> seen; // (a mod's sector and the game's are one or the other, but an item can be in two pieces)
        for (const auto& e : list) {
            job.stage("Leyendo el mapa de Euro Truck Simulator 2", 0.02f + 0.28f * static_cast<float>(done++) / static_cast<float>(list.size()));
            int x = 0, z = 0;
            if (!sector_of_name(e, x, z)) continue;
            if (opt.radius_m > 0) { // the nearest point of the sector
                const double dx = std::clamp(opt.center_x, x * kSectorM, (x + 1) * kSectorM) - opt.center_x, dz = std::clamp(opt.center_z, z * kSectorM, (z + 1) * kSectorM) - opt.center_z;
                if (std::hypot(dx, dz) > opt.radius_m + 1000) continue;
            }
            Sector s;
            s.x = x;
            s.z = z;
            const std::string stem = "map/" + opt.map + "/" + e.substr(0, e.size() - 5);
            for (const char* ext : {".base", ".aux", ".data"}) {
                const auto b = files.read(stem + ext);
                if (!b) continue;
                if (std::string(ext) == ".data") read_data(s, *b);
                else read_items(s, *b, e.substr(0, e.size() - 5) + ext);
            }
            for (const auto& p : s.problems) job.note(tr_lit("Una parte del mapa no se entendió y queda afuera:") + std::string(" ") + p);
            for (const auto& [u, n] : s.nodes) nodes[u] = n;
            std::erase_if(s.items, [&](const Item& it) { return !seen.insert(it.uid).second; });
            s.nodes.clear();
            sectors.push_back(std::move(s));
        }
        if (files.locked()) job.skip("Archivos cifrados", "Están protegidos por su autor: no se abren.", files.locked());
        if (sectors.empty()) throw std::runtime_error("No hay ninguna parte del mapa en esa zona.");
        if (nodes.empty() && files.locked()) throw std::runtime_error("El mapa está protegido por su autor: no se abre.");
        int locked = 0;
        for (auto& u : load_defs(files, "def/world", "road_look", &locked))
            if (u.kind == "road_look" && u.name.rfind("road.", 0) == 0) looks_def[u.name.substr(5)] = std::move(u);
        job.skip("Definiciones cifradas", "Están protegidas por su autor: no se abren.", locked);
    }

    Look& look_of(const Item& road) {
        const std::string t = token_text(road.name);
        const bool left = ((road.flags >> 15) & 1) != 0; // drives on the left
        Look& l = looks[t + (left ? "-l" : "")];
        if (!l.token.empty() || !l.sli.empty()) return l;
        l.token = t;
        int nl = 1, nr = 1;
        double gap = 0, sl = 0.5, sr = 0.5;
        if (const auto it = looks_def.find(t); it != looks_def.end()) {
            const Unit& u = it->second;
            const auto count = [&](const char* k) {
                int n = 0;
                for (const auto& s : u.all(k)) n += s.find("no_vehicles") == std::string::npos;
                return n;
            };
            nl = count("lanes_left");
            nr = count("lanes_right");
            gap = std::clamp(u.num("road_offset"), 0.0, 60.0);
            sl = std::clamp(u.num("shoulder_space_left", 0.5), 0.0, 10.0);
            sr = std::clamp(u.num("shoulder_space_right", 0.5), 0.0, 10.0);
            l.known = true;
        }
        const bool empty = nl + nr == 0;
        const int fwd = left ? 1 : 0;
        if (nl == 0 && nr > 0) { // one way: as wide as its lanes, in the middle
            for (int i = 0; i < nr; ++i) l.p.lanes.push_back({(i - (nr - 1) / 2.0) * kLane, kLane, 0, 0});
            l.p.left = -nr * kLane / 2 - sl;
            l.p.right = nr * kLane / 2 + sr;
        } else {
            for (int i = nl; i-- > 0;) l.p.lanes.push_back({-gap / 2 - (i + 0.5) * kLane, kLane, 0, 1 - fwd});
            for (int i = 0; i < nr; ++i) l.p.lanes.push_back({gap / 2 + (i + 0.5) * kLane, kLane, 0, fwd});
            l.p.left = -gap / 2 - nl * kLane - sl;
            l.p.right = gap / 2 + nr * kLane + sr;
        }
        if (empty) return l;
        std::string name;
        for (const char c : t) name += c;
        if (left) name += "_izq";
        made_sli = true;
        om::write_street(sli_dir / (name + ".sli"), l.p);
        l.sli = sli_rel + "\\" + name + ".sli";
        return l;
    }

    static constexpr std::size_t kMostTiles = 1500;
    [[noreturn]] static void too_big() { throw std::runtime_error("La zona es demasiado grande para un mapa de OMSI. Elegí un radio más chico."); }

    // ---- streets

    struct Strip { // a street as the ground needs it
        std::vector<V3> mid, side; // OMSI's axes; side: to the right, unit
        double left, right;
    };
    std::vector<Strip> strips;
    static Strip strip(const Way& w, double len, double left, double right) {
        Strip st;
        st.left = left;
        st.right = right;
        const int n = std::max(1, static_cast<int>(std::ceil(len / 4)));
        for (int k = 0; k <= n; ++k) {
            const V3 d = to_omsi(w.dir(static_cast<double>(k) / n));
            const double f = std::max(1e-9, std::hypot(d.x, d.y));
            st.mid.push_back(to_omsi(w.at(static_cast<double>(k) / n)));
            st.side.push_back({d.y / f, -d.x / f, 0});
        }
        return st;
    }

    static bool dives(const Strip& st) { // steeper than any vehicle climbs
        for (std::size_t k = 1; k < st.mid.size(); ++k) {
            const V3 d = st.mid[k] - st.mid[k - 1];
            if (std::abs(d.z) > 0.35 * std::hypot(d.x, d.y)) return true;
        }
        return false;
    }
    void streets() {
        struct Chain {
            int first = 0, last = 0;
            std::string sli;
        };
        std::unordered_map<u64, Chain> by;
        std::vector<om::Spline> all;
        std::vector<const Item*> roads;
        for (const Sector& s : sectors)
            for (const Item& it : s.items)
                if (it.type == kRoad && it.nodes.size() == 2 && nodes.count(it.nodes[0]) && nodes.count(it.nodes[1]) &&
                    (wanted(nodes[it.nodes[0]].pos) || wanted(nodes[it.nodes[1]].pos)))
                    roads.push_back(&it);
        for (const Item* it : roads) {
            job.check();
            if (!(it->length > 0.05) || it->length > 20000) continue;
            const Look& l = look_of(*it);
            const Way w(nodes[it->nodes[0]], nodes[it->nodes[1]], it->length);
            const Strip st = strip(w, it->length, l.p.left, l.p.right);
            if (dives(st)) { // (the game's unseen ones, down under the ground, where its traffic comes and goes)
                job.skip("Vías y caminos sin carriles", "No son calles para vehículos.");
                continue;
            }
            if (!l.sli.empty()) strips.push_back(st);
            if (opt.terrain) grounds.emplace_back(it, st);
            if (l.sli.empty()) {
                job.skip("Vías y caminos sin carriles", "No son calles para vehículos.");
                continue;
            }
            Chain c;
            c.first = m.next_id;
            c.sli = l.sli;
            std::vector<om::Spline> part = arcs_of(w);
            if (part.empty()) continue;
            for (std::size_t k = 0; k < part.size(); ++k) {
                part[k].sli = l.sli;
                part[k].id = m.next_id++;
                part[k].prev = k ? part[k].id - 1 : 0;
                part[k].next = k + 1 < part.size() ? part[k].id + 1 : 0;
                metres += part[k].length;
            }
            c.last = m.next_id - 1;
            by[it->uid] = c;
            all.insert(all.end(), part.begin(), part.end());
        }
        // one street after the other, where the map says the next begins on the same node
        for (const Item* it : roads) {
            const auto a = by.find(it->uid), b = by.find(nodes[it->nodes[1]].fwd);
            if (a == by.end() || b == by.end() || a == b || a->second.sli != b->second.sli) continue;
            if (all[static_cast<std::size_t>(b->second.first - all[0].id)].prev) continue;
            all[static_cast<std::size_t>(a->second.last - all[0].id)].next = b->second.first;
            all[static_cast<std::size_t>(b->second.first - all[0].id)].prev = a->second.last;
        }
        std::map<Key, bool> on; // the streets alone may be too many: said before the long work on the ground
        for (const Strip& s : strips)
            for (const V3& p : s.mid) on[m.key_at(p.x, p.y)] = true;
        if (on.size() > kMostTiles) too_big();
        n_splines = static_cast<int>(all.size());
        for (auto& s : all) m.tiles[m.key_at(s.x, s.y)].splines.push_back(std::move(s));
    }

    // ---- the ground

    std::unordered_map<u64, float> soil; // heights at the corners of the net
    std::unordered_map<u64, float> road, beside; // of the streets on them; and two corners further out
    std::vector<std::pair<const Item*, Strip>> grounds; // the streets whose ground is laid once all streets are known
    static u64 corner(int i, int j) { return static_cast<u64>(static_cast<u32>(i)) << 32 | static_cast<u32>(j); }
    void triangle(const V3& a, const V3& b, const V3& c) {
        const double d = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (std::abs(d) < 1e-9) return;
        const auto [x0, x1] = std::minmax({a.x, b.x, c.x});
        const auto [y0, y1] = std::minmax({a.y, b.y, c.y});
        if (x1 - x0 > 5000 || y1 - y0 > 5000) return;
        for (int i = static_cast<int>(std::ceil(x0 / kStep - 1e-6)); i * kStep <= x1 + 1e-6; ++i)
            for (int j = static_cast<int>(std::ceil(y0 / kStep - 1e-6)); j * kStep <= y1 + 1e-6; ++j) {
                const double px = i * kStep - a.x, py = j * kStep - a.y;
                const double u = (px * (c.y - a.y) - (c.x - a.x) * py) / d, v = ((b.x - a.x) * py - px * (b.y - a.y)) / d;
                if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6) continue;
                const float h = static_cast<float>(a.z + u * (b.z - a.z) + v * (c.z - a.z));
                const auto [it, fresh] = soil.emplace(corner(i, j), h);
                if (fresh) continue;
                // (beside a street its own ground, not the side of a hill another street brings along; elsewhere the highest)
                if (const auto n = beside.find(corner(i, j)); n != beside.end()) it->second = std::abs(h - n->second) < std::abs(it->second - n->second) ? h : it->second;
                else it->second = std::max(it->second, h);
            }
    }
    // rows of points from a line outwards; moved: what the map's author raised or sank
    void carpet(const std::vector<V3>& line, const std::vector<V3>& out, double from, const Side& s) {
        const int rows = s.grid.rows ? s.grid.rows : rows_for(s.size);
        const int cols = s.grid.cols;
        const bool even = rows != rows_for(s.size); // (finely cut ground: with the usual widths its 63 rows went on for km over everything)
        if (rows <= 0 || s.size <= 0 || cols <= 0 || rows > 400) return;
        std::vector<double> up(static_cast<std::size_t>((rows + 1) * (cols + 1)));
        for (const auto& o : s.grid.offsets)
            if (o.x <= rows && o.y <= cols && std::isfinite(o.d.y)) up[static_cast<std::size_t>(o.x * (cols + 1) + o.y)] = o.d.y;
        std::vector<V3> last, now(static_cast<std::size_t>(cols + 1));
        double at = from;
        for (int r = 0; r <= rows; ++r) {
            for (int c = 0; c <= cols; ++c) {
                const double f = static_cast<double>(c) / cols * static_cast<double>(line.size() - 1);
                const std::size_t k = std::min(static_cast<std::size_t>(f), line.size() - 2);
                const double q = f - static_cast<double>(k);
                const V3 p = line[k] * (1 - q) + line[k + 1] * q, n = out[k] * (1 - q) + out[k + 1] * q;
                now[static_cast<std::size_t>(c)] = p + n * at;
                now[static_cast<std::size_t>(c)].z += up[static_cast<std::size_t>(r * (cols + 1) + c)];
            }
            if (r)
                for (int c = 0; c < cols; ++c) {
                    const std::size_t k = static_cast<std::size_t>(c);
                    triangle(last[k], last[k + 1], now[k]);
                    triangle(now[k], last[k + 1], now[k + 1]);
                }
            last = now;
            at += r + 1 == rows ? std::max(0.0, from + s.size - at) : even ? s.size / rows : row_width(static_cast<std::size_t>(r)); // (the last row: what is left)
        }
    }
    void road_ground(const Item& it, const Strip& st) {
        std::vector<V3> left = st.side;
        for (V3& v : left) v = v * -1.0;
        carpet(st.mid, st.side, st.right, it.side[0]);
        carpet(st.mid, left, -st.left, it.side[1]);
    }
    void terrains() {
        for (const Sector& s : sectors)
            for (const Item& it : s.items) {
                if (it.type == kTerrain && it.nodes.size() == 2 && nodes.count(it.nodes[0]) && nodes.count(it.nodes[1])) {
                    const Node &a = nodes[it.nodes[0]], &b = nodes[it.nodes[1]];
                    if ((!wanted(a.pos) && !wanted(b.pos)) || !(it.length > 0) || it.length > 20000) continue;
                    job.check();
                    const Way w(a, b, it.length);
                    const Strip st = strip(w, it.length, 0, 0);
                    std::vector<V3> left = st.side;
                    for (V3& v : left) v = v * -1.0;
                    carpet(st.mid, st.side, 0, it.side[0]);
                    carpet(st.mid, left, 0, it.side[1]);
                } else if (it.type == kBezier && it.control.size() == 16 && !it.nodes.empty() && nodes.count(it.nodes[0])) {
                    const Node& n = nodes[it.nodes[0]];
                    if (!wanted(n.pos)) continue;
                    constexpr int q = 16;
                    const auto at = [&](double u, double v) {
                        const auto b = [](double t) { return std::array<double, 4>{(1 - t) * (1 - t) * (1 - t), 3 * t * (1 - t) * (1 - t), 3 * t * t * (1 - t), t * t * t}; };
                        const auto bu = b(u), bv = b(v);
                        V3 p;
                        for (std::size_t i = 0; i < 4; ++i)
                            for (std::size_t j = 0; j < 4; ++j) p = p + it.control[i * 4 + j] * (bu[i] * bv[j]);
                        return to_omsi(n.pos + n.rot.rotate(p));
                    };
                    for (int i = 0; i < q; ++i)
                        for (int j = 0; j < q; ++j) {
                            const V3 a = at(i / 16.0, j / 16.0), b = at((i + 1) / 16.0, j / 16.0), c = at(i / 16.0, (j + 1) / 16.0), d = at((i + 1) / 16.0, (j + 1) / 16.0);
                            triangle(a, b, c);
                            triangle(c, b, d);
                        }
                }
            }
    }
    // ---- crossings, models, trees and signs

    std::vector<om::Object> objects;
    std::vector<Strip> under; // the crossings, as the ground needs them
    void crossings() {
        for (const Sector& s : sectors)
            for (const Item& it : s.items) {
                if (it.type != kPrefab || it.nodes.empty() || !nodes.count(it.nodes[0]) || !wanted(nodes[it.nodes[0]].pos)) continue;
                job.check();
                const auto p = things->prefab(it, nodes);
                if (!p || p->sco.empty()) {
                    job.skip("Edificios y patios prefabricados sin su modelo", "No está en los archivos elegidos: elegí también la carpeta del juego y los otros archivos del mod.");
                    continue;
                }
                if (p->kind == 2) job.skip("Cruces del juego", "Su modelo es de SCS y no se copia: quedan con asfalto liso y sus carriles.");
                else if (p->kind == 3) job.skip("Edificios y objetos del juego", "Sus modelos son de SCS y no se copian: queda una caja lisa del mismo tamaño.");
                else if (p->kind == 4) job.skip("Cruces sin su archivo", "Quedan con asfalto liso y un carril por mano entre sus calles. Con la carpeta del juego salen como son.");
                om::Object o;
                o.sco = p->sco;
                place(o, p->at, p->rot);
                objects.push_back(o);
                if (p->kind != 3) // the ground goes down under a crossing as under a street: from each of its ends to the others
                    for (std::size_t a = 0; a + 1 < it.nodes.size(); ++a)
                        for (std::size_t c = a + 1; c < it.nodes.size(); ++c) {
                            if (!nodes.count(it.nodes[a]) || !nodes.count(it.nodes[c])) continue;
                            const V3 e = to_omsi(nodes[it.nodes[a]].pos), f = to_omsi(nodes[it.nodes[c]].pos), d = f - e;
                            const double l = std::hypot(d.x, d.y);
                            if (l < 1 || l > 400) continue;
                            Strip st;
                            st.left = -9, st.right = 9;
                            st.mid = {e, f};
                            st.side.assign(2, V3{d.y / l, -d.x / l, 0});
                            under.push_back(std::move(st));
                        }
                ++n_cross;
                if (!p->x.lights.empty() && p->kind) job.skip("Postes de semáforo", "El tránsito los respeta, pero el poste hay que ponerlo a mano en el editor.", static_cast<int>(p->x.lights.size()));
                for (const auto& c : p->x.curves) { // the ground keeps under it
                    if (!(c.length > 0.05)) continue;
                    Node a, b;
                    a.pos = p->to_map(c.a), b.pos = p->to_map(c.b);
                    a.rot = p->rot * c.ra, b.rot = p->rot * c.rb;
                    strips.push_back(strip(Way(a, b, c.length), c.length, -2.5, 2.5));
                }
            }
    }
    // whether a street goes through a box that stands there: a bridge, a tunnel, a gantry
    [[nodiscard]] bool in_the_way(const Thing& t, const V3& at, const Quat& rot) const {
        const V3 c = at + rot.rotate((t.lo + t.hi) * 0.5), q = to_omsi(c);
        const double r = std::hypot(t.hi.x - t.lo.x, t.hi.z - t.lo.z) / 2 + 2;
        for (int i = static_cast<int>(std::floor((q.x - r) / 4)); i <= static_cast<int>(std::floor((q.x + r) / 4)); ++i)
            for (int j = static_cast<int>(std::floor((q.y - r) / 4)); j <= static_cast<int>(std::floor((q.y + r) / 4)); ++j) {
                const auto [a, b] = on_way.equal_range(corner(i, j));
                for (auto k = a; k != b; ++k) {
                    const V3 p = rot.back().rotate(V3{k->second.x, k->second.z, -k->second.y} - at);
                    if (p.x > t.lo.x - 2 && p.x < t.hi.x + 2 && p.z > t.lo.z - 2 && p.z < t.hi.z + 2 && t.hi.y > p.y + 0.3 && t.lo.y < p.y + 4.5) return true;
                }
            }
        return false;
    }
    std::unordered_multimap<u64, V3> on_way; // points of the streets, by squares of 4 m
    void models() {
        for (const Strip& s : strips)
            for (const V3& p : s.mid) on_way.emplace(corner(static_cast<int>(std::floor(p.x / 4)), static_cast<int>(std::floor(p.y / 4))), p);
        for (const Sector& s : sectors)
            for (const Item& it : s.items) {
                if ((it.type != kModel && it.type != kSign) || it.nodes.empty() || !nodes.count(it.nodes[0])) continue;
                const Node& n = nodes[it.nodes[0]];
                if (!wanted(n.pos)) continue;
                job.check();
                const Thing& t = things->model(it);
                om::Object o;
                o.sco = t.sco;
                place(o, n.pos, n.rot);
                switch (t.kind) {
                case Thing::None:
                    job.skip("Objetos sin su modelo", "No está en los archivos elegidos: elegí también la carpeta del juego y los otros archivos del mod.");
                    continue;
                case Thing::Tree: {
                    om::Object w = o;
                    if (things->omsi_tree(t, it.uid, w)) o = w, o.pitch = o.bank = 0, o.absolute = false;
                    job.skip("Árboles y plantas del juego", "Van con los árboles de OMSI, de la misma altura.");
                    ++n_trees;
                    break;
                }
                case Thing::Box: {
                    const V3 d = t.hi - t.lo;
                    if (std::max({d.x, d.y, d.z}) > 150) {
                        job.skip("Modelos muy grandes del juego", "Fondos, montañas y puentes de más de 150 m: una caja taparía el mapa.");
                        continue;
                    }
                    if (in_the_way(t, n.pos, n.rot)) {
                        job.skip("Puentes, túneles y pórticos del juego", "Una caja cerraría la calle: quedan afuera.");
                        continue;
                    }
                    if (it.type == kSign) job.skip("Carteles del juego", "Su modelo y sus letras no se copian: queda una placa lisa.");
                    else job.skip("Edificios y objetos del juego", "Sus modelos son de SCS y no se copian: queda una caja lisa del mismo tamaño.");
                    ++n_boxes;
                    break;
                }
                case Thing::Own:
                    if (it.type == kSign && !it.texts.empty()) job.skip("Letras de los carteles", "El cartel está, sin lo que dice.");
                    ++n_own;
                    break;
                }
                objects.push_back(o);
            }
    }
    void put_objects() {
        int off = 0;
        for (om::Object& o : objects) {
            const Key k = m.key_at(o.x, o.y);
            const auto t = m.tiles.find(k);
            if (t == m.tiles.end()) {
                ++off;
                continue;
            }
            if (!o.absolute) {
                double g = 0;
                (void)m.ground(o.x, o.y, g);
                o.z = std::abs(o.z - g) < 1 ? 0 : o.z - g; // (on the ground where it stood on it)
            }
            o.id = m.next_id++;
            t->second.objects.push_back(std::move(o));
        }
        job.skip("Objetos lejos de las calles", "Quedan fuera de los tiles del mapa.", off);
    }

    void beds() {
        for (const auto* list : {&strips, &under})
        for (const Strip& s : *list)
            for (std::size_t k = 0; k + 1 < s.mid.size(); ++k) {
                const double l = s.left - 3, r = s.right + 3;
                const V3 c[4] = {s.mid[k] + s.side[k] * l, s.mid[k] + s.side[k] * r, s.mid[k + 1] + s.side[k + 1] * l, s.mid[k + 1] + s.side[k + 1] * r};
                double x0 = 1e18, x1 = -1e18, y0 = 1e18, y1 = -1e18;
                for (const V3& p : c) x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
                const V3 a = s.mid[k], d = s.mid[k + 1] - a;
                const double dd = std::max(1e-9, d.x * d.x + d.y * d.y);
                for (int i = static_cast<int>(std::ceil(x0 / kStep)); i * kStep <= x1; ++i)
                    for (int j = static_cast<int>(std::ceil(y0 / kStep)); j * kStep <= y1; ++j) {
                        const double px = i * kStep - a.x, py = j * kStep - a.y, t = std::clamp((px * d.x + py * d.y) / dd, 0.0, 1.0);
                        const double off = (px * d.y - py * d.x) / std::sqrt(dd);
                        if (off < l || off > r || std::abs((px * d.x + py * d.y) / dd - 0.5) > 0.5 + 3 / std::sqrt(dd)) continue;
                        const float h = static_cast<float>(a.z + d.z * t);
                        const auto [it, fresh] = road.emplace(corner(i, j), h);
                        if (!fresh) it->second = std::min(it->second, h); // (the lowest of two streets one over the other)
                    }
            }
        for (const auto& [k, h] : road)
            for (int a = -2; a <= 2; ++a)
                for (int c = -2; c <= 2; ++c) {
                    const u64 n = corner(static_cast<int>(static_cast<u32>(k >> 32)) + a, static_cast<int>(static_cast<u32>(k)) + c);
                    if (road.count(n)) continue;
                    const auto [it, fresh] = beside.emplace(n, h);
                    if (!fresh) it->second = std::min(it->second, h);
                }
        beside.insert(road.begin(), road.end());
    }

    void make_tiles() {
        // under the streets: the ground a little lower, unless it goes over a bridge or under a hill
        std::vector<std::pair<u64, float>> bare;
        if (opt.terrain)
            for (const auto& [k, h] : road) {
                const auto it = soil.find(k);
                if (it == soil.end()) {
                    // (a bridge has no ground of its own: none is made up to it, which left a peak at every corner without any)
                    const int i = static_cast<int>(static_cast<u32>(k >> 32)), j = static_cast<int>(static_cast<u32>(k));
                    float best = -1;
                    for (int a = -5; a <= 5; ++a)
                        for (int c = -5; c <= 5; ++c)
                            if (const auto n = soil.find(corner(i + a, j + c)); n != soil.end())
                                if (const float d = std::abs(n->second - h); best < 0 || d < best) best = d;
                    if (best < 0 || best < 5) bare.emplace_back(k, h - 0.25f);
                } else if (std::abs(it->second - h) < 5) it->second = std::min(it->second, h - 0.25f);
            }
        soil.insert(bare.begin(), bare.end());
        std::map<Key, bool> need;
        for (const auto& t : m.tiles) need[t.first] = true;
        for (const Strip& s : strips)
            for (const V3& p : s.mid) need[m.key_at(p.x, p.y)] = true;
        const auto key_of = [](u64 c) {
            const int i = static_cast<int>(static_cast<u32>(c >> 32)), j = static_cast<int>(static_cast<u32>(c));
            return Key{static_cast<int>(std::floor(i / double(om::kSide - 1))), static_cast<int>(std::floor(j / double(om::kSide - 1)))};
        };
        std::map<Key, int> covered;
        for (const auto& s : soil) ++covered[key_of(s.first)];
        for (const auto& [k, n] : covered)
            if (n > 1100) need[k] = true; // (a third of a tile with ground of its own)
        if (need.empty()) throw std::runtime_error("En esa zona no hay calles ni terreno.");
        if (need.size() > kMostTiles) too_big();
        for (const auto& k : need) (void)m.tiles[k.first];
        if (!opt.terrain) return;
        // what no piece of ground covers takes the height of what is nearest, and then is evened out
        for (auto& [k, t] : m.tiles) {
            job.check();
            constexpr int pad = 12, n = om::kSide + 2 * pad;
            const auto at = [](int i, int j) { return static_cast<std::size_t>(j * n + i); };
            std::vector<float> h(static_cast<std::size_t>(n * n));
            std::vector<u8> known(h.size());
            std::vector<int> front;
            const int oi = k.first * (om::kSide - 1) - pad, oj = k.second * (om::kSide - 1) - pad;
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (const auto it = soil.find(corner(oi + i, oj + j)); it != soil.end()) {
                        h[at(i, j)] = it->second;
                        known[at(i, j)] = 2;
                        front.push_back(j * n + i);
                    }
            for (std::size_t q = 0; q < front.size(); ++q) {
                const int i = front[q] % n, j = front[q] / n;
                for (const auto& [di, dj] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                    const int a = i + di, b = j + dj;
                    if (a < 0 || b < 0 || a >= n || b >= n || known[at(a, b)]) continue;
                    known[at(a, b)] = 1;
                    h[at(a, b)] = h[at(i, j)];
                    front.push_back(b * n + a);
                }
            }
            if (!front.empty())
                for (int pass = 0; pass < 60; ++pass)
                    for (int j = 1; j + 1 < n; ++j)
                        for (int i = 1; i + 1 < n; ++i)
                            if (known[at(i, j)] == 1) h[at(i, j)] = (h[at(i - 1, j)] + h[at(i + 1, j)] + h[at(i, j - 1)] + h[at(i, j + 1)]) / 4;
            t.heights.resize(static_cast<std::size_t>(om::kSide * om::kSide));
            for (int j = 0; j < om::kSide; ++j)
                for (int i = 0; i < om::kSide; ++i) t.heights[static_cast<std::size_t>(j * om::kSide + i)] = h[at(i + pad, j + pad)];
        }
        // the edge two tiles share has to be the same in both, or there is a crack
        for (auto& [k, t] : m.tiles)
            for (const auto& [dx, dy] : {std::pair{1, 0}, {0, 1}, {1, 1}}) {
                const auto o = m.tiles.find({k.first + dx, k.second + dy});
                if (o == m.tiles.end()) continue;
                for (int q = 0; q < om::kSide; ++q) {
                    const int i = dx ? om::kSide - 1 : q, j = dy ? (dx ? om::kSide - 1 : om::kSide - 1) : q;
                    const int i2 = dx ? 0 : i, j2 = dy ? 0 : j;
                    o->second.heights[static_cast<std::size_t>(j2 * om::kSide + i2)] = t.heights[static_cast<std::size_t>(j * om::kSide + i)];
                    if (dx && dy) break;
                }
            }
    }

    void left_over() {
        for (const Sector& s : sectors)
            for (const Item& it : s.items) {
                switch (it.type) {
                case kPrefab:
                case kModel:
                case kSign:
                    if (!opt.objects) job.skip("Cruces, casas, árboles, carteles y objetos", "No se pidieron.");
                    break;
                case kAnimated: job.skip("Objetos animados", "Todavía no se convierten."); break;
                case kBuildings: job.skip("Filas de casas", "El juego las arma solo al azar: todavía no se convierten."); break;
                case kCurve: job.skip("Cercos, guardarraíles y cables", "Todavía no se convierten."); break;
                case kCompany:
                case kService:
                case kFuelPump:
                case kGarage:
                case kBusStop: job.skip("Empresas, garajes y surtidores", "OMSI no tiene nada parecido."); break;
                case kFerry: job.skip("Ferris y trenes", "OMSI no tiene nada parecido."); break;
                case kCompound: break;
                case kTerrain:
                case kRoad:
                case kBezier: break;
                default: job.skip("Disparadores, sonidos, peatones y otros", "Son propios del juego y no pasan."); break;
                }
            }
    }

    void entries() {
        const om::Spline* best = nullptr;
        double near = 1e18;
        double cx = opt.center_x, cy = -opt.center_z;
        if (opt.radius_m <= 0) { // the middle of the streets
            cx = cy = 0;
            double n = 0;
            for (const auto& [k, t] : m.tiles)
                for (const auto& s : t.splines) cx += s.x, cy += s.y, n += 1;
            if (n > 0) cx /= n, cy /= n;
        }
        for (const auto& [k, t] : m.tiles)
            for (const auto& s : t.splines)
                if (const double d = std::hypot(s.x - cx, s.y - cy); d < near && s.length > 4) near = d, best = &s;
        if (!best) return;
        double side = 0;
        int dir = 0;
        for (const auto& [n, l] : looks)
            if (l.sli == best->sli)
                for (const auto& q : l.p.lanes)
                    if (q.dir == 0) side = q.at, dir = 0;
        (void)dir;
        const double s = std::min(best->length / 2, 20.0);
        const V3 p = best->at(s, side);
        om::Entry e{"Inicio", p.x, p.y, p.z + 0.15, best->heading_at(s)};
        const Key k = m.key_at(p.x, p.y);
        if (!m.tiles.count(k)) return;
        const char* marker = "Sceneryobjects\\Generic\\entrypoint_bus.sco";
        if (!om::find_file(opt.omsi_root, marker).empty()) {
            double g = 0;
            (void)m.ground(p.x, p.y, g);
            om::Object o;
            o.sco = marker;
            o.id = m.next_id++;
            o.x = p.x;
            o.y = p.y;
            o.z = e.z - g;
            o.rot = e.heading;
            m.tiles[k].objects.push_back(o);
        }
        m.entries.push_back(e);
    }

    // Who drives along its lanes: OMSI's own cars, more of them by day; and a depot with OMSI's own bus (as src/proton does)
    void traffic() const {
        std::string f = "[aigroup_2]\r\nNormalCars\r\n\r\n";
        for (const auto& [p, n] : {std::pair{"vehicles\\VW_Golf_2\\AI_VW_Golf_2.bus", 70}, {"vehicles\\MB_W123_230E\\AI_mb_w123_230e.bus", 50}, {"vehicles\\VW_T3\\VW_T3_Van.ovh", 10}, {"vehicles\\Citr_BX\\BX.ovh", 40}})
            if (!om::find_file(opt.omsi_root, p).empty()) f += std::string(p) + "\t" + std::to_string(n) + "\r\n";
        f += "[end]\r\n\r\n\r\n[aigroup_depot]\r\nETS2\r\nGrundorf\r\n\r\n\r\n[aigroup_depot_typgroup_2]\r\nVehicles\\MAN_NL_NG\\MAN_EN92_main.bus\r\n";
        for (int i = 0; i < 24; ++i) f += std::to_string(2530 + i) + "\tETS-V " + std::to_string(30 + i) + "\r\n";
        f += "[end]\r\n\r\n";
        std::string d = "\t[group]\r\n\t<aigroup-name>\r\n\t<density factor>\r\n\r\n[group]\r\nNormalCars\r\n1\r\n\r\n[set_day_of_week]\r\n0\r\n";
        for (const auto& [h, v] : {std::pair{"0", "0.1"}, {"5", "0.2"}, {"7", "0.6"}, {"20", "0.4"}, {"24", "0.1"}}) d += std::string("\r\n[trafficdensity]\r\n") + h + "\r\n" + v + "\r\n";
        if (!write_disk(map_dir / "ailists.cfg", f) || !write_disk(map_dir / "unsched_vehgroups.txt", "\tUnscheduled Vehicle Group (UVG)\r\n\r\n[group]\r\nNormalCars\r\n1\r\n\r\n") || !write_disk(map_dir / "unsched_trafficdens.txt", d))
            throw std::runtime_error("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.");
    }

    void run() {
        std::error_code ec;
        if (opt.folder.empty()) throw std::runtime_error("Poné un nombre para la carpeta del mapa");
        if (opt.folder.find_first_of("\\/:*?\"<>|") != std::string::npos || opt.folder.back() == '.' || opt.folder.back() == ' ')
            throw std::runtime_error("El nombre no puede tener \\ / : * ? \" < > |");
        map_dir = opt.omsi_root / "maps" / text_path(opt.folder);
        if (fs::exists(map_dir, ec)) throw std::runtime_error("Ya existe un mapa con ese nombre de carpeta");
        read_sectors();
        std::string stem = "feditor_ets2_" + clean_name(opt.folder);
        sli_dir = opt.omsi_root / "Splines" / stem;
        for (int i = 2; fs::exists(sli_dir, ec); ++i) sli_dir = opt.omsi_root / "Splines" / (stem + "_" + std::to_string(i));
        sli_rel = "Splines\\" + path_utf8(sli_dir.filename());
        m.name = opt.folder;

        job.stage("Haciendo las calles", 0.35f);
        streets();
        if (opt.objects) {
            job.stage("Haciendo los cruces", 0.5f);
            things.emplace(files, job, opt.omsi_root, stem);
            crossings();
            job.stage("Haciendo los objetos", 0.55f);
            models();
        }
        job.stage("Haciendo el terreno", 0.65f);
        beds();
        for (const auto& [it, st] : grounds) {
            job.check();
            road_ground(*it, st);
        }
        if (opt.terrain) terrains();
        make_tiles();
        entries();
        left_over();
        job.stage("Escribiendo el mapa", 0.85f);
        put_objects();
        made_map = true;
        if (std::string why; !map::elsewhere::prepare(opt.omsi_root, map_dir, why)) throw std::runtime_error(why);
        om::write_map(opt.omsi_root, map_dir, m, "Imported with Feditor from the Euro Truck Simulator 2 map " + opt.map + ". Its author's rights are the author's.");
        traffic();
        job.check();
        int unknown = 0;
        for (const auto& l : looks) unknown += !l.second.known;
        char b[240];
        std::snprintf(b, sizeof b, tr_lit("%d tiles, %.1f km de calles en %d splines."), static_cast<int>(m.tiles.size()), metres / 1000, n_splines);
        job.note(b);
        if (opt.objects) {
            std::snprintf(b, sizeof b, tr_lit("%d cruces y edificios, %d objetos del mod, %d cajas de reemplazo y %d árboles."), n_cross, n_own, n_boxes, n_trees);
            job.note(b);
        }
        if (unknown) {
            std::snprintf(b, sizeof b, tr_lit("De %d tipos de calle no se encontraron los carriles: van con uno por mano. Elegí también la carpeta del juego para tenerlos."), unknown);
            job.note(b);
        }
        job.finish();
        std::lock_guard<std::mutex> lk(job.pr.mu);
        job.pr.out = map_dir / "global.cfg";
    }
    void undo() const { // only what this run made
        std::error_code ec;
        if (made_map) (void)map::elsewhere::remove_tree(opt.omsi_root, map_dir, ec);
        if (made_sli) fs::remove_all(sli_dir, ec);
        if (things) things->undo();
    }
};

} // namespace

void run_import(const ImportOptions& opt, Progress& pr) {
    In i{opt, pr};
    try {
        i.run();
        pr.ok = true;
    } catch (const Stopped&) {
        i.undo();
    } catch (const std::exception& e) {
        i.undo();
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.error = tr_lit(e.what());
    }
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::ets2
