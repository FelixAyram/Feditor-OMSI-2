// An OMSI 2 bus as a Proton Bus one: its model's nearest meshes put together by what they do, its doors, wheels, seats and
// ways found by what moves them, and the texts the game wants. The pieces' names say what each one is (the game's own rules).
#include "omsi/proton_bus.hpp"

#include "o3d/o3d_loader.hpp"
#include "omsi/bus.hpp"
#include "omsi/bus_catalog.hpp"
#include "omsi/cfg_document.hpp"
#include "omsi/cti.hpp"
#include "omsi/logger.hpp"
#include "omsi/model_cfg.hpp"
#include "omsi/vehicle_cabin.hpp"
#include "proton/bus_common.hpp"
#include "proton/bus_zip.hpp"
#include "ui/i18n.hpp"

#include <objbase.h>

#include <array>
#include <cctype>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <unordered_map>

namespace omsi::proton {

namespace fs = std::filesystem;
using namespace busfiles;
using ui::i18n::tr_lit;

namespace {

[[noreturn]] void no_write() { throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.")); }
std::string fmt(const char* f, int a) {
    char b[300];
    std::snprintf(b, sizeof(b), tr_lit(f), a);
    return b;
}
std::string fmt(const char* f, int a, int c) {
    char b[300];
    std::snprintf(b, sizeof(b), tr_lit(f), a, c);
    return b;
}
std::string trimmed(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// The blocks of an OMSI text in their order, with the lines after each (a mesh's lamps belong to where they stand).
struct Block {
    std::string key;
    std::vector<std::string> l;
    [[nodiscard]] double at(std::size_t i, double other = 0) const { return i < l.size() ? real(l[i], other) : other; }
};
std::vector<Block> blocks(const fs::path& p) {
    std::vector<Block> v;
    for (const auto& raw : cfg::read_cfg_lines(p, 1252)) {
        const auto s = trimmed(raw);
        if (s.size() > 2 && s.front() == '[' && s.back() == ']') v.push_back({lower(s.substr(1, s.size() - 2)), {}});
        else if (!v.empty() && v.back().l.size() < 40) v.back().l.push_back(s);
    }
    return v;
}

enum class Job { still, wheel, door, steering, speed, rpm, bellows, wiper };

struct Piece { // a mesh of the model, where it stands in the whole bus
    const model_cfg::ModelCfgMeshEntry* of = nullptr;
    fs::path file;
    int part = 0;
    Job job = Job::still;
    std::string var;                       // what moves it
    const model_cfg::MeshAnimLayer* by = nullptr;
    const model_cfg::MeshAnimBinding* bind = nullptr;
    V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
    struct Turn { // one of a wiper's, its own first and then those of the arm it is on
        V3 at, axis;
        double deg = 0;
    };
    std::vector<Turn> wipes;
    bool hinged = false;                  // `hinge` is known
    V3 hinge;
    double side_ = 0, up = 0, ahead = 0;  // of the axis it turns about
    int axle = -1, leaf = -1, door = -1;
    char side = 'l';
    [[nodiscard]] V3 mid() const { return {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2}; }
};
struct Leaf {
    std::vector<std::size_t> pieces;
    V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9}, pivot;
    double turn = 90;
    bool slides = false;
    int part = 0;
};
struct Door {
    char side = 'r';
    int no = 1, part = 0;
    double y = 0;
    std::vector<Leaf> leaves;
    int entry = -1, exit = -1; // its nodes
};
struct Axle {
    double y = 0, x = 1.05, radius = 0.5;
    int part = 0;
    bool driven = false, steers = false;
};

struct Source { // the bus as OMSI has it, both halves in one frame: z from the road, 0 ahead at the joint when it has one
    fs::path root;
    bus::BusDocument doc[3];
    std::optional<model_cfg::ModelCfgDocument> cfg[3];
    std::vector<Block> text[3], model_text[3];
    double shift[3]{}, drop[3]{};
    bool joined = false, truck = false;
    int parts = 1;
    double joint_y[2]{};
    std::vector<Piece> pieces;
    std::vector<Axle> axles;
    std::vector<Door> doors;
    std::vector<cabin::PathPoint> nodes;
    std::vector<std::pair<int, int>> ties;
    struct Seat {
        V3 at;
        double yaw = 0;
        bool sits = false;
        int part = 0;
    };
    std::vector<Seat> seats;
    std::string name, why;
    int locked = 0, seen = 0;
    double wide = 2.5, top = 3, y0 = 1e9, y1 = -1e9, joint_z[2]{0.45, 0.45};
    std::map<std::string, float> start; // what the scripts set at the start

    [[nodiscard]] V3 put(double x, double y, double z, int part) const { return {x, y + shift[part], z - drop[part]}; }

    static double first(const std::vector<Block>& b, const char* key, std::size_t i, double other) {
        for (const auto& q : b)
            if (q.key == key) return q.at(i, other);
        return other;
    }
    void starts(const bus::BusDocument& d) { // `1 (S.L.name)` in {init} and in the macros it calls
        for (const auto& f : d.script_files) {
            bool in = false;
            std::error_code ec;
            const auto p = f.is_absolute() ? f : d.bus_dir / f;
            for (const auto& raw : cfg::read_cfg_lines(p, 1252)) {
                const auto s = lower(trimmed(raw));
                if (s.starts_with("{")) in = s.starts_with("{init}") || (s.starts_with("{macro:") && has(s, "init"));
                if (!in) continue;
                const auto at = s.find("(s.l.");
                const auto e = s.find(')', at == std::string::npos ? 0 : at);
                if (at == std::string::npos || e == std::string::npos) continue;
                const auto v = trimmed(s.substr(0, at));
                if (!v.empty() && v.find_first_not_of("-0123456789.") == std::string::npos) start[s.substr(at + 5, e - at - 5)] = static_cast<float>(real(v));
            }
        }
    }
    [[nodiscard]] float at_start(const std::string& var) const {
        const auto it = start.find(lower(var));
        return it == start.end() ? 0.f : it->second;
    }

    bool read(const fs::path& omsi_root, const fs::path& bus_file) {
        root = omsi_root;
        const auto bad = [&](const std::string& what) {
            char b[300];
            std::snprintf(b, sizeof(b), tr_lit("No se pudo leer el bus: falta %s"), what.c_str());
            why = b;
            return false;
        };
        auto d = bus::load_bus(bus_file);
        if (!d) return bad(path_utf8(bus_file.filename()));
        const auto fr = bus_catalog::parse_friendlyname(bus_file);
        name = trimmed(fr.category + " " + fr.model);
        if (name.empty()) name = path_utf8(bus_file.stem());
        doc[0] = std::move(*d);
        text[0] = blocks(bus_file);
        // what hangs behind it, up to three in all
        fs::path at = bus_file;
        for (bool more = true; more && parts < 3;) {
            more = false;
            for (const auto& b : text[parts - 1]) {
                if (b.key != "couple_back" || b.l.empty() || b.l[0].empty()) continue;
                std::string rel = b.l[0];
                std::replace(rel.begin(), rel.end(), '\\', '/');
                for (const auto& p : {at.parent_path() / named(rel), omsi_root / "Vehicles" / named(rel), omsi_root / named(rel)})
                    if (std::error_code ec; !more && fs::is_regular_file(p, ec))
                        if (auto t = bus::load_bus(p)) doc[parts] = std::move(*t), text[parts] = blocks(p), at = p, more = true;
                break;
            }
            if (more) ++parts;
        }
        joined = parts > 1;
        for (int q = 0; q < parts; ++q) {
            const auto m = bus::resolve_model_cfg_path(doc[q]);
            cfg[q] = model_cfg::load_model_cfg(m);
            if (!cfg[q] || cfg[q]->lods.empty()) return bad(path_utf8(m.filename()));
            model_text[q] = blocks(m);
            starts(doc[q]);
            const double n = static_cast<double>((std::max<std::size_t>)(1, doc[q].axles.size()));
            double give = 0;
            for (const auto& a : doc[q].axles) give += (std::clamp)(doc[q].mass_t * 9.81 / n / 2 / (std::max)(20.0, static_cast<double>(a.feder_kNm)), 0.0, 0.2) / n;
            drop[q] = give; // (the body stands that much lower than it is written)
        }
        if (joined) {
            shift[0] = -first(text[0], "coupling_back", 1, -6);
            for (int q = 1; q < parts; ++q) {
                joint_y[q - 1] = shift[q - 1] + first(text[q - 1], "coupling_back", 1, -6);
                joint_z[q - 1] = first(text[q - 1], "coupling_back", 2, 0.45) - drop[q - 1];
                shift[q] = joint_y[q - 1] - first(text[q], "coupling_front", 1, 4);
            }
        }
        for (int q = 0; q < parts; ++q)
            for (const auto& a : doc[q].axles) {
                Axle x;
                x.y = a.long_m + shift[q], x.part = q, x.driven = a.antrieb;
                x.radius = (std::clamp)(a.raddurchmesser_m / 2.0, 0.2, 0.9), x.x = (std::clamp)((a.maxwidth + a.minwidth) / 4.0, 0.7, 1.3);
                axles.push_back(x);
            }
        if (axles.size() < 2) return bad("[newachse]");
        std::sort(axles.begin(), axles.end(), [](const Axle& a, const Axle& b) { return a.y > b.y; });
        sort_pieces();
        if (!seen) return why = tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."), false;
        people();
        find_doors();
        return true;
    }

    static V3 axis_of(const model_cfg::MeshAnimLayer& l) { // what its turns make of the x axis
        // (origin_rot_y is about the way ahead, origin_rot_z about the upright; with both, the usual order is z before y)
        const double a = l.origin_rot_deg[0] * kPi / 180, b = l.origin_rot_deg[1] * kPi / 180, c = l.origin_rot_deg[2] * kPi / 180;
        const bool both = std::fabs(b) > 1e-3 && std::fabs(c) > 1e-3;
        const double k = both ? std::cos(b) : 1, up = (both ? 1 : std::cos(c)) * std::sin(b), ahead = -std::sin(c) * k;
        return {std::cos(c) * std::cos(b), up * std::sin(a) + ahead * std::cos(a), up * std::cos(a) - ahead * std::sin(a)};
    }
    void hinge(Piece& p, const model_cfg::ModelCfgMeshEntry& m, const model_cfg::MeshAnimLayer& l) const {
        V3 a = axis_of(l), at{l.origin_trans[0], l.origin_trans[1], l.origin_trans[2]};
        p.hinged = l.has_origin_trans;
        if (l.origin_from_mesh) { // the .o3d says it: its own frame, whose x runs the other way
            const auto o = o3d::load_mapped_shared(cfg[p.part]->cfg_path.parent_path() / named(m.mesh_file));
            if (o && o->valid())
                if (const auto own = o->mesh().transform_span(); !own.empty()) {
                    const auto turn = o3d::o3d_mesh_draw_matrix(o->mesh());
                    const auto* q = own[0].rows;
                    const auto c = turn.transform_point({q[12], q[13], q[14], 1.f});
                    const auto d = turn.transform_direction3(f4f23ma::ma4::from_o3d_rows(q).transform_direction3({static_cast<float>(a.x), static_cast<float>(a.z), static_cast<float>(a.y), 0.f})).normalized3();
                    at = {at.x + c.x, at.y + c.y, at.z + c.z}, a = {-d.x, -d.y, -d.z}, p.hinged = true;
                }
        }
        p.hinge = put(at.x, at.y, at.z, p.part), p.side_ = a.x, p.up = a.z, p.ahead = a.y;
    }
    void sort_pieces() {
        for (int q = 0; q < parts; ++q) {
            if (!cfg[q]) continue;
            const auto* lod = model_cfg::primary_lod(*cfg[q]);
            if (!lod) continue;
            std::map<std::string, const model_cfg::ModelCfgMeshEntry*> parents;
            for (const auto& m : lod->meshes)
                if (m.mesh_ident) parents.try_emplace(lower(*m.mesh_ident), &m);
            for (const auto& m : lod->meshes) {
                if (m.is_shadow_mesh || m.mesh_file.empty() || m.viewpoint == 4) continue;
                if (m.visible_var && static_cast<int>(std::lround(at_start(*m.visible_var))) != m.visible_default) continue;
                Piece p;
                p.of = &m, p.part = q;
                std::string rel = m.mesh_file;
                std::replace(rel.begin(), rel.end(), '\\', '/');
                p.file = cfg[q]->cfg_path.parent_path() / named(rel);
                const auto o = o3d::load_mapped_shared(p.file);
                if (!o || !o->valid()) continue;
                if (o->mesh().encrypted) {
                    ++locked;
                    continue;
                }
                ++seen;
                const auto turn = o3d::o3d_mesh_draw_matrix(o->mesh());
                for (const auto& raw : o->mesh().vertex_span()) {
                    const auto v = o3d::transform_vertex_with_ma4(raw, turn);
                    const V3 w = put(v.position[0], v.position[1], v.position[2], q);
                    p.lo = {(std::min)(p.lo.x, w.x), (std::min)(p.lo.y, w.y), (std::min)(p.lo.z, w.z)}, p.hi = {(std::max)(p.hi.x, w.x), (std::max)(p.hi.y, w.y), (std::max)(p.hi.z, w.z)};
                }
                if (p.hi.x < p.lo.x) continue;
                // what moves it: its own movements, then those of what it hangs from
                const auto* m0 = &m;
                for (int deep = 0; m0 && deep < 6 && (p.job == Job::still || p.job == Job::wiper); ++deep) {
                    for (const auto& l : m0->animations)
                        for (const auto& b : l.bindings)
                            if (const auto v = lower(b.var_name); b.type == model_cfg::MeshAnimBindingType::rotation && (has(v, "wiper") || has(v, "wischer") || has(v, "limpia")) && !has(v, "_sw") && !v.starts_with("cp_")) {
                                Piece t = p;
                                hinge(t, *m0, l);
                                if (t.hinged && std::fabs(b.scale) > 5) p.wipes.push_back({t.hinge, {t.side_, t.ahead, t.up}, b.scale});
                            }
                    if (!p.wipes.empty()) p.job = Job::wiper;
                    else
                        look_at(p, *m0);
                    const auto it = m0->animparent ? parents.find(lower(*m0->animparent)) : parents.end();
                    m0 = it == parents.end() || it->second == m0 ? nullptr : it->second;
                }
                if (p.job == Job::still && m.smooth_skin && joined) p.job = Job::bellows; // (skinned to what its two halves move)
                if (p.job == Job::bellows) {
                    int k = 0;
                    if (parts > 2 && std::fabs(p.mid().y - joint_y[1]) < std::fabs(p.mid().y - joint_y[0])) k = 1;
                    p.leaf = k;
                    if (!joined || std::fabs(p.mid().y - joint_y[k]) > 1.6 || p.hi.y - p.lo.y > 3.2) p.job = Job::still;
                }
                pieces.push_back(p);
            }
        }
        double x = 0, z = 0;
        for (const auto& p : pieces) {
            if (p.job == Job::still && p.hi.x < 1.34 && p.lo.x > -1.34) x = (std::max)({x, p.hi.x, -p.lo.x});
            z = (std::max)(z, p.hi.z), y0 = (std::min)(y0, p.lo.y), y1 = (std::max)(y1, p.hi.y);
        }
        wide = (std::clamp)(2 * x, 1.8, 2.7), top = (std::clamp)(z, 2.0, 4.6);
    }
    void look_at(Piece& p, const model_cfg::ModelCfgMeshEntry& m) {
        for (const auto& l : m.animations)
            for (const auto& b : l.bindings) {
                const auto v = lower(b.var_name);
                const bool turns = b.type == model_cfg::MeshAnimBindingType::rotation;
                const auto take = [&](Job j) {
                    p.job = j, p.var = v, p.by = &l, p.bind = &b;
                    hinge(p, m, l);
                };
                if (v.starts_with("wheel_rotation_")) {
                    take(Job::wheel);
                    p.side = v.ends_with("_r") ? 'r' : 'l';
                    std::size_t close_ = 0;
                    for (std::size_t i = 1; i < axles.size(); ++i)
                        if (std::fabs(axles[i].y - p.mid().y) < std::fabs(axles[close_].y - p.mid().y)) close_ = i;
                    p.axle = static_cast<int>(close_);
                    for (const auto& k : m.animations)
                        for (const auto& c : k.bindings)
                            if (lower(c.var_name).starts_with("axle_steering_")) axles[close_].steers = true;
                    return;
                }
                if (v.starts_with("articulation_")) return take(Job::bellows);
                if (turns && v.starts_with("axle_steering_0") && std::fabs(b.scale) > 150) return take(Job::steering);
                const double size = std::hypot(p.hi.x - p.lo.x, p.hi.y - p.lo.y, p.hi.z - p.lo.z);
                if (turns && size < 0.3) {
                    if (v == "velocity" || has(v, "velo") || has(v, "tacho") || has(v, "speedo")) return take(Job::speed);
                    if (has(v, "engine_n") || has(v, "drehz") || has(v, "rpm") || has(v, "_dzm")) return take(Job::rpm);
                }
                const double tall = p.hi.z - p.lo.z, ahead = p.hi.y - p.lo.y;
                const bool named = has(v, "door") || has(v, "tuer") || has(v, "puerta") || has(v, "porta") || has(v, "drzwi");
                if (!named && !(tall > 1.5 && ahead < 1.7 && (p.hi.x > wide / 2 - 0.35 || p.lo.x < -wide / 2 + 0.35))) continue;
                if (has(v, "button") || has(v, "taster") || has(v, "_sw") || v.starts_with("cp_") || size < 0.02) continue;
                if (turns) {
                    Piece t = p;
                    hinge(t, m, l);
                    if (std::fabs(t.up) < 0.7) continue;
                }
                if (p.hi.x > wide / 2 - 0.9 || p.lo.x < -wide / 2 + 0.9) return take(Job::door);
            }
    }

    void people() {
        int next[3]{-1, -1, -1}, prev[3]{-1, -1, -1};
        for (int q = 0; q < parts; ++q) {
            const auto dir = doc[q].bus_dir.empty() ? doc[q].bus_path.parent_path() : doc[q].bus_dir;
            const int from = static_cast<int>(nodes.size());
            if (const auto p = cabin::load_vehicle_paths(dir / doc[q].paths_cfg_rel)) {
                for (const auto& n : p->points) {
                    const V3 w = put(n.x, n.y, n.z, q);
                    nodes.push_back({static_cast<float>(w.x), static_cast<float>(w.y), static_cast<float>(w.z)});
                }
                const int count = static_cast<int>(nodes.size()) - from;
                for (const auto& t : p->links)
                    if (t.a >= 0 && t.b >= 0 && t.a < count && t.b < count) ties.push_back({from + t.a, from + t.b});
            }
            if (const auto c = cabin::load_passenger_cabin(dir / doc[q].passengercabin_cfg_rel)) {
                const int count = static_cast<int>(nodes.size()) - from;
                for (const int e : c->entries)
                    if (e >= 0 && e < count) ins.push_back(from + e);
                for (const int e : c->exits)
                    if (e >= 0 && e < count) outs.push_back(from + e);
                for (const auto& s : c->seats)
                    if (!s.is_driver) seats.push_back({put(s.x, s.y, s.z + s.height, q), s.yaw, s.height > 0.15f, q});
                if (!q && c->driver) driver = put(c->driver->x, c->driver->y, c->driver->z, 0), has_driver = true;
            }
            for (const auto& b : blocks(dir / doc[q].passengercabin_cfg_rel)) {
                if (b.key == "linktonextveh") next[q] = from + static_cast<int>(b.at(0, -1));
                if (b.key == "linktoprevveh") prev[q] = from + static_cast<int>(b.at(0, -1));
                // where they pay, or stamp what they have: the turnstile's place
                const auto node = static_cast<std::size_t>((std::max)(0.0, from + b.at(0, 0)));
                if ((b.key == "stamper" || (b.key == "ticket_sale" && gate < 0)) && node < nodes.size()) gate = static_cast<int>(node);
            }
        }
        for (int q = 0; q + 1 < parts; ++q)
            if (next[q] >= 0 && prev[q + 1] >= 0 && next[q] < static_cast<int>(nodes.size()) && prev[q + 1] < static_cast<int>(nodes.size())) ties.push_back({next[q], prev[q + 1]});
        // a second vehicle with nobody and no bellows is a trailer
        truck = parts == 2 && std::none_of(seats.begin(), seats.end(), [](const Seat& s) { return s.part > 0; }) && std::none_of(pieces.begin(), pieces.end(), [](const Piece& p) { return p.job == Job::bellows; });
    }
    int gate = -1;
    std::vector<int> ins, outs;
    V3 driver;
    bool has_driver = false;

    void find_doors() {
        std::map<std::tuple<int, std::string, int>, Leaf> by; // half, variable, side
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const auto& p = pieces[i];
            if (p.job != Job::door) continue;
            auto& l = by[{p.part, p.var, p.mid().x > 0 ? 1 : -1}];
            l.part = p.part;
            l.pieces.push_back(i);
            l.lo = {(std::min)(l.lo.x, p.lo.x), (std::min)(l.lo.y, p.lo.y), (std::min)(l.lo.z, p.lo.z)}, l.hi = {(std::max)(l.hi.x, p.hi.x), (std::max)(l.hi.y, p.hi.y), (std::max)(l.hi.z, p.hi.z)};
        }
        std::vector<std::pair<int, Leaf>> leaves;
        for (auto& [k, l] : by) {
            if (l.hi.z - l.lo.z < 1.2 || l.hi.y - l.lo.y > 3.2) { // (a flap, a handle: no door)
                for (const auto i : l.pieces) pieces[i].job = Job::still;
                continue;
            }
            const int side = std::get<2>(k);
            // both leaves with one variable: cut where they meet, by the way each one goes
            std::vector<Leaf> two(1);
            if (l.hi.y - l.lo.y > 1.0) {
                two.resize(2);
                const double y = (l.hi.y + l.lo.y) / 2;
                for (const auto i : l.pieces) two[pieces[i].mid().y > y ? 0 : 1].pieces.push_back(i);
                if (two[0].pieces.empty() || two[1].pieces.empty()) two.assign(1, {});
            }
            const auto folds = [&](std::size_t i) { return pieces[i].bind && pieces[i].bind->type == model_cfg::MeshAnimBindingType::rotation && std::fabs(pieces[i].bind->scale) > 120; };
            if (two.size() == 2) { // (one half only folds on the other: both are the one leaf)
                const auto hung = [&](const Leaf& t) { return std::any_of(t.pieces.begin(), t.pieces.end(), [&](std::size_t i) { return !folds(i) && pieces[i].hi.z - pieces[i].lo.z > 1.2; }); };
                if (hung(two[0]) != hung(two[1])) two.assign(1, {});
            }
            if (two.size() == 1) two[0].pieces = l.pieces;
            for (auto& t : two) {
                t.part = l.part;
                const Piece* main = nullptr;
                double most = -1e9;
                for (const auto i : t.pieces) {
                    const auto& p = pieces[i];
                    t.lo = {(std::min)(t.lo.x, p.lo.x), (std::min)(t.lo.y, p.lo.y), (std::min)(t.lo.z, p.lo.z)}, t.hi = {(std::max)(t.hi.x, p.hi.x), (std::max)(t.hi.y, p.hi.y), (std::max)(t.hi.z, p.hi.z)};
                    if (const double tall = p.hi.z - p.lo.z - (folds(i) ? 10 : 0); tall > most) most = tall, main = &p;
                }
                t.slides = !main || main->bind->type != model_cfg::MeshAnimBindingType::rotation;
                if (!t.slides && main->hinged) {
                    t.pivot = main->hinge;
                    const double a = main->bind->scale * (main->up > 0 ? 1 : -1);
                    t.turn = std::fabs(a) < 30 || std::fabs(a) > 180 ? (a < 0 ? -90 : 90) : a;
                } else t.slides = true;
                leaves.push_back({side, t});
            }
        }
        // leaves side by side make one door
        std::sort(leaves.begin(), leaves.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second.hi.y > b.second.hi.y; });
        int last = 0;
        for (auto& [side, l] : leaves) {
            const char s = side > 0 ? 'r' : 'l';
            if (doors.empty() || last != side || doors.back().part != l.part || doors.back().leaves.size() >= 2 || doors.back().leaves.back().lo.y - l.hi.y > 0.35) {
                Door d;
                d.side = s, d.part = l.part;
                doors.push_back(d);
            }
            last = side;
            doors.back().leaves.push_back(l);
        }
        std::map<char, int> no;
        for (std::size_t i = 0; i < doors.size(); ++i) {
            auto& d = doors[i];
            d.no = ++no[d.side];
            double a = 1e9, b = -1e9;
            for (std::size_t k = 0; k < d.leaves.size(); ++k) {
                auto& l = d.leaves[k];
                a = (std::min)(a, l.lo.y), b = (std::max)(b, l.hi.y);
                const bool ahead = k == 0; // (the front leaf hangs from its front edge, the other one from its back edge)
                if (l.slides) {
                    l.pivot = {d.side == 'r' ? l.hi.x : l.lo.x, d.leaves.size() == 1 || ahead ? l.hi.y : l.lo.y, l.lo.z};
                    l.turn = (ahead ? -90 : 90) * (d.side == 'r' ? 1 : -1);
                }
                for (const auto q : l.pieces) pieces[q].door = static_cast<int>(i), pieces[q].leaf = static_cast<int>(k);
            }
            d.y = (a + b) / 2;
            const auto close_ = [&](const std::vector<int>& v) {
                int best = -1;
                double least = 1.3;
                for (const int n : v) {
                    const auto& p = nodes[static_cast<std::size_t>(n)];
                    if ((p.x > 0) != (d.side == 'r') || std::fabs(p.x) < 0.3) continue;
                    if (const double w = std::fabs(p.y - d.y); w < least) least = w, best = n;
                }
                return best;
            };
            d.entry = close_(ins), d.exit = close_(outs);
        }
        std::erase_if(doors, [](const Door& d) { return d.no > 6; }); // (the game has six a side)
        for (auto& p : pieces)
            if (p.job == Job::door && (p.door < 0 || p.door >= static_cast<int>(doors.size()))) p.job = Job::still;
    }

    [[nodiscard]] std::string kind() const { // the game's template for these axles
        int front = 0, back = 0, df = 0, db = 0;

        for (const auto& a : axles) (a.part ? back : front) += 1, (a.part ? db : df) += a.driven ? 1 : 0;
        if (truck) return "truck_" + std::string(front < 3 ? "4x2_" : df > 1 ? "6x4_" : "6x2_") + (back > 2 ? "3" : "2");
        if (parts == 3) return "biarticulated";
        if (joined) return back > 1 ? "articulated_pusher_double" : db ? "articulated_pusher" : "articulated_puller";
        if (front >= 4) return df > 1 ? "8x4" : "8x2";
        if (front == 3) return df > 1 ? "6x4" : axles[2].steers ? "6x2" : "6x2_nodirectional";
        return df > 1 ? "4x4" : axles[0].driven ? "4x2_forward" : "4x2";
    }
};

struct Out {
    BusExportOptions opt;
    Progress& pr;
    Out(const BusExportOptions& o, Progress& p) : opt(o), pr(p) {}

    Source src;
    fs::path base, ini;
    bool created = false;
    std::string folder;

    void stage(const char* s, float f) {
        pr.frac = f;
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.stage = tr_lit(s);
    }
    void note(std::string s) {
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.notes.push_back(std::move(s));
    }

    // ---- pictures ----
    struct Pic {
        std::string file;
        bool clear = false;
    };
    std::map<std::string, Pic> made;
    std::set<std::string> taken;
    int no_picture = 0;
    static bool png(const fs::path& to, Rgba im, bool clear) {
        int w = im.w, h = im.h;
        while (w > 2048 || h > 2048) w = (std::max)(1, w / 2), h = (std::max)(1, h / 2);
        if (w != im.w || h != im.h) im = sized(im, w, h);
        const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        if (!clear)
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t c = 0; c < 3; ++c) im.px[i * 3 + c] = im.px[i * 4 + c];
        return write_png(to, w, h, clear ? 4 : 3, im.px.data());
    }
    Pic picture(const fs::path& mesh, const std::string& tex, bool alpha) {
        const auto f = gfx::dx12::resolve_texture_path_day(mesh, tex, opt.omsi_root);
        const std::string key = (f ? path_utf8(*f) : "?" + lower(tex)) + (alpha ? "|a" : "|");
        if (const auto it = made.find(key); it != made.end()) return it->second;
        const auto im = f ? load_rgba(*f) : Rgba{};
        if (!im.ok()) {
            ++no_picture;
            return made[key] = {"gris.png", false};
        }
        const bool clear = alpha && see_through(im);
        const auto stem = file_stem(clean_name(path_utf8(f->stem())));
        std::string nm = stem;
        for (int i = 2; !taken.insert(lower(nm)).second; ++i) nm = stem + "_" + std::to_string(i);
        nm += ".png";
        if (!png(base / "textures" / nm, im, clear)) no_write();
        return made[key] = {nm, clear};
    }

    // ---- meshes ----
    File3ds file;
    std::map<std::string, int> mat_of;
    int material(const std::string& png_name) {
        const auto [it, now] = mat_of.try_emplace(png_name, static_cast<int>(file.mats.size()));
        if (now) file.mats.push_back({"m" + std::to_string(file.mats.size()), png_name, {255, 255, 255}});
        return it->second;
    }
    std::map<std::string, std::size_t> open; // what a piece is -> the mesh being filled
    int pieces_made = 0;
    Mesh3& mesh(const std::string& tokens, std::size_t more_v, std::size_t more_t) {
        const auto it = open.find(tokens);
        if (it != open.end())
            if (auto& m = file.meshes[it->second]; m.v.size() + more_v < 60000 && m.t.size() + more_t < 60000) return m;
        Mesh3 m;
        m.name = (tokens.empty() ? "pieza" : tokens) + "." + std::to_string(++pieces_made);
        file.meshes.push_back(std::move(m));
        open[tokens] = file.meshes.size() - 1;
        return file.meshes.back();
    }
    std::map<std::string, int> paint_no; // a texture the paint schemes change -> its number
    int mirror_no = 0;
    bool display = false;

    void model() {
        for (const int q : {0, 1, 2})
            if (src.cfg[q])
                for (const auto& c : src.cfg[q]->ctc_textures)
                    if (paint_no.size() < 10 && !c.file.empty()) paint_no.try_emplace(lower(last_part(c.file)), static_cast<int>(paint_no.size()) + 1);
        std::size_t done = 0;
        for (const auto& p : src.pieces) {
            if (pr.cancel) return;
            pr.frac = 0.1f + 0.6f * static_cast<float>(++done) / static_cast<float>(src.pieces.size());
            const auto o = o3d::load_mapped_shared(p.file);
            if (!o || !o->valid() || o->mesh().encrypted) continue;
            const auto& m = o->mesh();
            const auto mats = m.parse_materials();
            const auto turn = o3d::o3d_mesh_draw_matrix(m);
            std::vector<o3d::Vertex> vs;
            vs.reserve(m.vertex_count);
            for (const auto& v : m.vertex_span()) vs.push_back(o3d::transform_vertex_with_ma4(v, turn));
            std::map<int, std::vector<Tri>> by;
            if (m.long_triangle_indices)
                for (const auto& t : m.triangle_u32_span()) by[t.material].push_back({t.i0, t.i1, t.i2});
            else
                for (const auto& t : m.triangle_u16_span()) by[t.material].push_back({t.i0, t.i1, t.i2});
            const bool mirrored = o3d::o3d_draw_matrix_flips_winding(m);
            for (auto& [k, ts] : by) {
                const std::string tex = k >= 0 && static_cast<std::size_t>(k) < mats.size() ? mats[static_cast<std::size_t>(k)].texture : std::string();
                const auto* rule = model_cfg::resolve_material_for_o3d_slot(*p.of, k, tex);
                const auto* by_name = model_cfg::resolve_cfg_material_by_o3d_texture(*p.of, tex);
                if (by_name) rule = by_name;
                const auto ltex = lower(last_part(tex));
                bool alpha = rule && !rule->is_matl_change && rule->alpha_mode != model_cfg::MatlAlphaMode::opaque;
                std::string tokens;
                const V3 c = p.mid();
                // drops on the glass: this texture's material that the rain brings out
                int again = 0;
                for (int q = 0; q < k && static_cast<std::size_t>(q) < mats.size(); ++q) again += lower(mats[static_cast<std::size_t>(q)].texture) == lower(tex);
                bool wet = false, wiped = false;
                for (const auto& q : p.of->materials)
                    if (q.alpha_scale_var && q.mat_id == again && lower(last_part(q.diffuse_texture)) == ltex)
                        if (const auto v = lower(*q.alpha_scale_var); has(v, "rain") || has(v, "regen") || has(v, "lluvia") || has(v, "gotas")) wet = true, wiped = has(v, "wiped") || has(v, "gewischt");
                const bool words = rule && (rule->use_text_texture || rule->use_script_texture || rule->script_transmap || rule->freetex_label);
                int mat = -1;
                if (ltex.starts_with("reflexion")) {
                    const int n = c.x < -0.5 ? 1 : c.x > 0.5 ? 2 : 3;
                    mirror_no |= 1 << n;
                    tokens = "_mirror" + std::to_string(n) + "_";
                    mat = material("gris.png");
                } else if (words) {
                    const bool front = c.y > src.y1 - 1.5, back = c.y < src.y0 + 1.5;
                    if (!rule->use_text_texture || c.z < 1.9 || (!front && !back)) continue; // (letters the script writes)
                    tokens = front ? "_display_front__emissive_" : "_display_back__emissive_";
                    display = true;
                    mat = material("gris.png");
                } else if (tex.empty()) continue;
                else {
                    alpha = alpha || wet;
                    const auto pic = picture(p.file, tex, alpha);
                    alpha = alpha && pic.clear;
                    mat = material(pic.file);
                    if (const auto it = paint_no.find(ltex); it != paint_no.end() && !alpha) {
                        char b[16];
                        std::snprintf(b, sizeof(b), "_skin%03d_", it->second);
                        tokens += b;
                    }
                    if (wet && !alpha) continue;
                    if (wet) tokens += wiped ? "_windows_wetorclear1_" : "_windows_wet_", rain = true;
                    if (alpha) tokens += "_transparent_";
                }
                switch (p.job) {
                case Job::wheel: {
                    const int back = p.axle; // (0 the front one; the rest rl, rl2, rl3)
                    tokens = std::string("_wheel_") + (back == 0 ? "f" : "r") + p.side + (back > 1 ? std::to_string(back) : "") + "_" + tokens;
                    break;
                }
                case Job::door: {
                    const auto& d = src.doors[static_cast<std::size_t>(p.door)];
                    tokens = std::string("_") + d.side + "door_" + std::to_string(d.no) + "x" + std::to_string(p.leaf + 1) + "_" + tokens;
                    break;
                }
                case Job::steering: tokens = "_steering_wheel_" + tokens; break;
                case Job::speed: tokens = "_speed_" + tokens; break;
                case Job::rpm: tokens = "_rpm_" + tokens; break;
                case Job::bellows: { // (the game itself bends them, between articulationN_start and _end; a hoop or the plate turns half way)
                    const bool middle = std::fabs(c.y - src.joint_y[p.leaf]) < 0.15 && (p.hi.y - p.lo.y < 0.16 || p.hi.z - p.lo.z < 0.25);
                    tokens = "_articulation" + std::to_string(p.leaf + 1) + (middle ? "_middle_" : "_") + tokens;
                    break;
                }
                case Job::wiper: break; // (picture by picture, below)
                case Job::still: break;
                }
                if (p.part && p.job != Job::bellows && p.job != Job::wheel) tokens += "_t" + std::to_string(p.part) + "_";
                // only the corners these faces use, and their faces seen from outside
                double same = 0;
                for (const auto& t : ts) {
                    if (t[0] >= vs.size() || t[1] >= vs.size() || t[2] >= vs.size()) continue;
                    const auto &a = vs[t[0]].position, &b = vs[t[1]].position, &e = vs[t[2]].position;
                    const double u[3] = {static_cast<double>(b[0]) - a[0], static_cast<double>(b[1]) - a[1], static_cast<double>(b[2]) - a[2]}, w[3] = {static_cast<double>(e[0]) - a[0], static_cast<double>(e[1]) - a[1], static_cast<double>(e[2]) - a[2]};
                    const auto& n = vs[t[0]].normal;
                    same += (u[1] * w[2] - u[2] * w[1]) * n[0] + (u[2] * w[0] - u[0] * w[2]) * n[1] + (u[0] * w[1] - u[1] * w[0]) * n[2] > 0 ? 1 : -1;
                }
                const bool turned = std::fabs(same) < 0.3 * static_cast<double>(ts.size()) ? !mirrored : same < 0;
                std::vector<std::pair<std::string, double>> copies{{tokens, 0}}; // what it is called, and how far its wiper has gone
                if (p.job == Job::wiper) {
                    copies.clear();
                    for (int i = 0; i < kFrames; ++i) {
                        char b[20];
                        std::snprintf(b, sizeof(b), "_wipers1_%02d_", i);
                        copies.push_back({b + tokens, 0.5 - 0.5 * std::cos(2 * kPi * i / kFrames)});
                    }
                } else if (const auto button = button_of(p); !button.empty()) { // (the game wants one piece for each way: both alike)
                    if (button.starts_with("_airconditioner")) copies = {{button + tokens, 0}}, cold = cold.y ? cold : c;
                    else copies = {{button + "_on_" + tokens, 0}, {button + "_off_" + tokens, 0}};
                }
                for (const auto& [name, gone] : copies)
                for (std::size_t from = 0; from < ts.size(); from += 15000) { // (a mesh takes 65,535)
                    const std::size_t to = (std::min)(ts.size(), from + 15000);
                    auto& out = mesh(name, (to - from) * 3, to - from);
                    std::unordered_map<std::uint32_t, std::uint32_t> have;
                    for (std::size_t i = from; i < to; ++i) {
                        Tri t = ts[i];
                        if (t[0] >= vs.size() || t[1] >= vs.size() || t[2] >= vs.size()) continue;
                        if (turned) std::swap(t[1], t[2]);
                        for (auto& x : t) {
                            const auto [at, now] = have.try_emplace(x, static_cast<std::uint32_t>(out.v.size()));
                            if (now) {
                                const auto& v = vs[x];
                                V3 w = src.put(v.position[0], v.position[1], v.position[2], p.part);
                                for (const auto& q : p.wipes) w = turned_by(w, q, gone);
                                if (p.job == Job::steering || p.job == Job::speed || p.job == Job::rpm) { // (the game leans them, as models1.txt says)
                                    const auto [o, rx] = lean(p.job);
                                    const double a = -rx * kPi / 180, up = w.z - o.z, on = w.y - o.y;
                                    w = {w.x, o.y + up * std::sin(a) + on * std::cos(a), o.z + up * std::cos(a) - on * std::sin(a)};
                                }
                                out.v.push_back(w);
                                out.uv.push_back({v.uv[0], 1.f - v.uv[1]});
                            }
                            x = at->second;
                        }
                        out.t.push_back(t), out.mat.push_back(mat);
                    }
                }
            }
        }
    }
    // Where a turning piece of the cab has its axis, and how far that leans (degrees): the first one's, for all of its kind.
    std::pair<V3, double> lean(Job j) const {
        for (const auto& p : src.pieces)
            if (p.job == j) {
                double up = p.up, ahead = p.ahead;
                if (up < 0 || (std::fabs(up) < 0.05 && ahead > 0)) up = -up, ahead = -ahead; // (its tip towards the driver)
                return {p.hinged ? p.hinge : p.mid(), std::atan2(ahead, up) * 180 / kPi};
            }
        return {};
    }
    static constexpr int kFrames = 24;
    bool rain = false;
    V3 cold; // the air conditioning's button
    static V3 turned_by(const V3& v, const Piece::Turn& q, double part) { // clockwise seen from the axis's tip
        const double a = -q.deg * part * kPi / 180, c = std::cos(a), s = std::sin(a);
        const V3 p{v.x - q.at.x, v.y - q.at.y, v.z - q.at.z}, &k = q.axis;
        const double d = (k.x * p.x + k.y * p.y + k.z * p.z) * (1 - c);
        return {q.at.x + p.x * c + (k.y * p.z - k.z * p.y) * s + k.x * d, q.at.y + p.y * c + (k.z * p.x - k.x * p.z) * s + k.y * d, q.at.z + p.z * c + (k.x * p.y - k.y * p.x) * s + k.z * d};
    }
    // What a click on it does here, by the trigger it has there.
    std::set<std::string> given;
    std::map<const model_cfg::ModelCfgMeshEntry*, std::string> buttons;
    std::string button_of(const Piece& p) {
        if (!p.of->mouseevent_var || p.part || (p.job != Job::still)) return {};
        if (const auto it = buttons.find(p.of); it != buttons.end()) return it->second;
        const auto v = lower(*p.of->mouseevent_var);
        const auto any = [&](std::initializer_list<const char*> w) { return std::any_of(w.begin(), w.end(), [&](const char* q) { return has(v, q); }); };
        std::string b;
        if (any({"klimator", "klima", "aire", "clima", "aircon"})) b = given.count("_airconditioner_button1_") ? "_airconditioner_button2_" : "_airconditioner_button1_";
        else if (any({"warnblink", "baliza", "blinker_warn"})) b = "_bthazardlight";
        else if (any({"fernlicht", "high_beam", "altas"})) b = "_bthighbeam";
        else if (any({"scheinwerfer", "standlicht", "lichtschalter", "bajas"})) b = "_btlowbeam";
        else if (any({"unterdeck", "innenlicht", "salon"})) b = "_btlight1";
        else if (any({"wischer", "wiper", "limpia"})) b = "_btwipers1";
        else if (any({"parking_brake", "feststell", "freno_mano"})) b = "_parking_brake";
        else if (v == "bus_doorfront0") b = "_rdoorbutton1";
        else if (v == "bus_doorfront1") b = "_rdoorbutton2";
        else if (v == "bus_dooraft") b = "_rdoorbutton3";
        if (!b.empty() && !given.insert(b).second) b.clear(); // (the first one of each)
        return buttons[p.of] = b;
    }
    void mark(const std::string& nm, const V3& p) { // a speck the game takes a place from
        Mesh3 m;
        m.name = nm;
        const double r = 0.01;
        m.v = {{p.x - r, p.y - r, p.z}, {p.x + r, p.y - r, p.z}, {p.x + r, p.y + r, p.z}, {p.x - r, p.y + r, p.z}};
        m.uv.resize(4);
        m.t = {{0, 1, 2}, {0, 2, 3}};
        m.mat = {0, 0};
        file.meshes.push_back(std::move(m));
    }
    void people() {
        int n = 0;
        for (const auto& s : src.seats) {
            std::string t = s.sits ? "_sit_" : "_stand_";
            const double y = std::fmod(std::fmod(s.yaw, 360.0) + 360.0, 360.0);
            if (y > 45 && y < 135) t += "_rot90_";
            else if (y >= 135 && y <= 225) t += "_rot180_";
            else if (y > 225 && y < 315) t += "_rot-90_";
            if (s.part) t += "_t" + std::to_string(s.part) + "_";
            mark(t + "." + std::to_string(++n), s.at);
        }
        if (src.nodes.empty()) return;
        std::vector<std::vector<std::pair<int, double>>> next(src.nodes.size());
        const auto far_ = [&](int a, int b) {
            const auto &p = src.nodes[static_cast<std::size_t>(a)], &q = src.nodes[static_cast<std::size_t>(b)];
            return static_cast<double>(std::hypot(p.x - q.x, p.y - q.y, p.z - q.z));
        };
        for (const auto& [a, b] : src.ties) next[static_cast<std::size_t>(a)].push_back({b, far_(a, b)}), next[static_cast<std::size_t>(b)].push_back({a, far_(a, b)});
        for (const auto& d : src.doors)
            for (const bool in : {true, false}) {
                const int at = in ? d.entry : d.exit;
                if (at < 0) continue;
                std::vector<double> dist(src.nodes.size(), 1e18);
                std::vector<int> from(src.nodes.size(), -1);
                std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> q;
                dist[static_cast<std::size_t>(at)] = 0, q.push({0, at});
                while (!q.empty()) {
                    const auto [w, i] = q.top();
                    q.pop();
                    if (w > dist[static_cast<std::size_t>(i)]) continue;
                    for (const auto& [j, l] : next[static_cast<std::size_t>(i)])
                        if (w + l < dist[static_cast<std::size_t>(j)]) dist[static_cast<std::size_t>(j)] = w + l, from[static_cast<std::size_t>(j)] = i, q.push({w + l, j});
                }
                int ahead = -1, back = -1;
                for (std::size_t i = 0; i < src.nodes.size(); ++i) {
                    if (dist[i] > 1e17 || std::fabs(src.nodes[i].x) > src.wide / 2 - 0.3) continue;
                    if (ahead < 0 || src.nodes[i].y > src.nodes[static_cast<std::size_t>(ahead)].y) ahead = static_cast<int>(i);
                    if (back < 0 || src.nodes[i].y < src.nodes[static_cast<std::size_t>(back)].y) back = static_cast<int>(i);
                }
                for (const bool to_front : {true, false}) {
                    int i = to_front ? ahead : back;
                    if (i < 0 || (!to_front && ahead == back)) continue;
                    std::vector<V3> way;
                    for (; i >= 0 && way.size() < 400; i = from[static_cast<std::size_t>(i)]) way.push_back({src.nodes[static_cast<std::size_t>(i)].x, src.nodes[static_cast<std::size_t>(i)].y, src.nodes[static_cast<std::size_t>(i)].z});
                    if (way.size() < 2) continue;
                    if (in) std::reverse(way.begin(), way.end()); // (in: from the street; out: to it)
                    while (way.size() > 28) { // thinned out: the one closest to the next goes
                        std::size_t k = 1;
                        double least = 1e9;
                        for (std::size_t j = 1; j + 1 < way.size(); ++j)
                            if (const double l = std::hypot(way[j + 1].x - way[j - 1].x, way[j + 1].y - way[j - 1].y); l < least) least = l, k = j;
                        way.erase(way.begin() + static_cast<std::ptrdiff_t>(k));
                    }
                    const char letter = in ? (to_front ? 'a' : 'b') : (to_front ? 'z' : 'y');
                    for (std::size_t k = 0; k < way.size(); ++k) mark(std::string("_") + d.side + std::to_string(d.no) + letter + std::to_string(k + 1) + "_", way[k]);
                }
            }
    }

    // ---- texts ----
    static std::string sec(const std::string& n) { return "\n[" + n + "]\n"; }
    static std::string kv(const char* k, const std::string& v) { return std::string(k) + "=" + v + "\n"; }
    static std::string kv(const char* k, double v) { return std::string(k) + "=" + num(v) + "\n"; }
    static std::string at(const V3& p) { return kv("posX", p.x) + kv("posY", p.z) + kv("posZ", p.y); } // (their Y is the height)
    static std::string at(const V3& p, double rx, double ry, double rz = 0) { return at(p) + kv("rotX", rx) + kv("rotY", ry) + kv("rotZ", rz); }

    std::string turnstile(const V3& eye) const {
        if (src.gate < 0) return sec("pathTurnstile1_1") + kv("enabled", 0) + at({0, eye.y - 1.5, 0.9});
        const auto& n = src.nodes[static_cast<std::size_t>(src.gate)];
        return sec("pathTurnstile1_1") + kv("enabled", 1) + at({n.x, n.y, n.z});
    }
    std::string main_text() {
        const auto& s = src;
        const auto edge = [&](int part, bool front) {
            double v = front ? -1e9 : 1e9;
            for (const auto& p : s.pieces)
                if (p.part == part && p.job == Job::still) v = front ? (std::max)(v, p.hi.y) : (std::min)(v, p.lo.y);
            return v;
        };
        std::string o = "; Brought from OMSI 2 by Feditor. The model belongs to its author: ask them before publishing it.\n" + sec("mod") + kv("name", clean_name(opt.name)) + kv("busModVersion", 2) + sec("config") + kv("baseDir", folder) +
                        kv("lights1", "lights1.txt") + kv("engine1auto", "engine1auto.txt") + kv("engine1manual", "engine1manual.txt") + kv("wheels1", "wheels1.txt") + kv("sounds1", "sounds1.txt") + kv("models1", "models1.txt") + kv("useStandardShader", 0) +
                        sec("folders") + kv("skins", "skins") + kv("textures", "textures") + sec("doors");
        for (const auto& d : s.doors) {
            const std::string k = (d.side == 'r' ? "rightdoor" : "leftdoor") + std::to_string(d.no);
            o += k + "=" + k + ".txt\n";
        }
        o += sec("data") + kv("template", s.kind()) + kv("mass1", std::round(s.doc[0].mass_t * 1000));
        for (int q = 1; q < s.parts; ++q) o += kv(("mass" + std::to_string(q + 1)).c_str(), std::round(s.doc[q].mass_t * 1000));
        for (int q = 1; q < s.parts; ++q) o += sec("posJoint" + std::to_string(q)) + at({0, s.joint_y[q - 1], s.joint_z[q - 1]});
        for (int q = 0; q < s.parts; ++q) {
            const double a = edge(q, true), b = edge(q, false), y = (a + b) / 2, L = (std::max)(3.0, a - b);
            const auto k = std::to_string(q + 1);
            o += sec("posCenterOfMass" + k) + at({0, y, (std::clamp)(s.doc[q].schwerpunkt_m - 0.3, 0.4, 1.0)}) + sec("collision" + k) + at({0, y, 0.45 + (s.top - 0.45) / 2}) + kv("sizeX", s.wide) + kv("sizeY", s.top - 0.45) + kv("sizeZ", L);
            int w = 0;
            for (const auto& x : s.axles)
                if (x.part == q) o += sec("aeroSurface" + k + "_" + std::to_string(++w)) + at({0, x.y, x.radius}) + kv("drag", 0.1) + kv("downforce", 0.4);
        }
        for (int q = 0; q + 1 < s.parts; ++q) {
            auto [back, front] = bellows_y[q];
            if (back > front) {
                if (s.truck) continue;
                back = s.joint_y[q] - 0.7, front = s.joint_y[q] + 0.7;
            }
            const auto k = "articulation" + std::to_string(q + 1);
            o += sec(k + "_start") + at({0, front, s.joint_z[q]}) + sec(k + "_end") + at({0, back, s.joint_z[q]});
        }
        V3 eye{-0.7, s.y1 - 1.2, 1.9};
        const auto& cams = s.doc[0].driver_cameras;
        if (!cams.empty()) {
            const auto& c = cams[static_cast<std::size_t>((std::clamp)(s.doc[0].std_driver_camera_index, 0, static_cast<int>(cams.size()) - 1))];
            eye = s.put(c.pos_x, c.pos_y, c.pos_z, 0);
        }
        // the mirrors: where the pieces are, looking back from there
        V3 m[3] = {{-s.wide / 2 - 0.15, s.y1 - 0.4, 2.1}, {s.wide / 2 + 0.15, s.y1 - 0.4, 2.1}, {0, s.y1 - 0.9, 2.3}};
        for (const auto& c : s.doc[0].reflexion_cameras) {
            const V3 p = s.put(c.pos_x, c.pos_y, c.pos_z, 0);
            if (p.y > s.y1 - 3) m[p.x < -0.8 ? 0 : p.x > 0.8 ? 1 : 2] = p;
        }
        o += sec("leftMirror") + at(m[0], 0, 0) + sec("rightMirror") + at(m[1], 0, 0) + sec("middleMirror") + at(m[2], 0, 0) + sec("posDriverHead") + at(eye);
        V3 pax{0, (s.y0 + s.y1) / 2, s.top - 0.7};
        if (!s.doc[0].passenger_cameras.empty()) {
            const auto& c = s.doc[0].passenger_cameras[0];
            pax = s.put(c.pos_x, c.pos_y, c.pos_z, 0);
        }
        o += sec("posPassengerCam1") + at(pax) + sec("posDriverHumanoid") + at({eye.x, eye.y - 0.05, eye.z - 0.73}) + sec("posTicketTakerHumanoid") + kv("enabled", 0) + at({0.9, eye.y - 2, eye.z - 0.7}, 0, -90) + sec("posSmoke1") + kv("enabled", 0) + at({-1, s.y0, 0.4}, 0, 0) +
             turnstile(eye) + sec("command_camera_1") + at({eye.x, eye.y + 0.1, eye.z - 0.1}, 30, 0) + sec("reverseCamera") + at({0, s.y0 - 0.1, 1.6}, 15, 180) +
             (cold.y ? sec("air_conditioner") + kv("enabled", 1) + at({cold.x - 0.03, cold.y - 0.01, cold.z + 0.03}, -18, 0) + kv("scaleX", 0.0025) + kv("scaleY", 0.0025) + kv("scaleZ", 1) + sec("air_conditioner_screen_on") +
                           "colorR=0\ncolorG=1\ncolorB=0\ncolorA=1\n" + sec("air_conditioner_screen_off") + "colorR=0\ncolorG=0.25\ncolorB=0\ncolorA=0.75\n"
                     : std::string()) +
             sec("glass001") + kv("enabled", 1) + kv("shininess", 0.9) + kv("specColorR", 0.3) + kv("specColorG", 0.3) + kv("specColorB", 0.3) + kv("specColorA", 0) + kv("refColorR", 0.2) + kv("refColorG", 0.2) + kv("refColorB", 0.2) + kv("refColorA", 0);
        return o;
    }
    std::pair<double, double> bellows_y[2]{{1e9, -1e9}, {1e9, -1e9}};

    std::string models_text() {
        std::string o = sec("part1_3ds") + kv("model1", "models/bus.3ds");
        const auto turning = [&](Job j, const char* n, const V3& other) {
            const Piece* p = nullptr;
            for (const auto& q : src.pieces)
                if (q.job == j && !p) p = &q;
            V3 c = other;
            double rx = j == Job::steering ? -25 : -70, k = 0;
            if (p) {
                c = p->hinged ? p->hinge : p->mid();
                double up = p->up, ahead = p->ahead;
                k = p->bind->scale;
                if (up < 0 || (std::fabs(up) < 0.05 && ahead > 0)) up = -up, ahead = -ahead, k = -k; // (its tip towards the driver)
                rx = std::atan2(ahead, up) * 180 / kPi;
            }
            o += sec(n) + at(c, rx, 0);
            return std::fabs(k);
        };
        const V3 dash{-0.7, src.y1 - 0.6, 1.4};
        const double k = turning(Job::steering, "steering_wheel", dash);
        o += "rotate_on_X=0\nrotate_on_Y=1\nrotate_on_Z=0\n" + kv("totalTurningAngle", k > 0 ? (std::clamp)(k * 2 * 35 * kPi / 180, 400.0, 2000.0) : 900);
        const double v = turning(Job::speed, "speed", dash) * 130;
        o += kv("maxAngle", v > 60 && v < 340 ? v : 250) + kv("maxValue", 130);
        const double r = turning(Job::rpm, "rpm", dash) * 2600;
        o += kv("maxAngle", r > 60 && r < 340 ? r : 250) + kv("maxValue", 2600);
        return o;
    }
    std::string wheels_text() const {
        std::string o;
        int n = 0;
        for (const auto& a : src.axles) {
            ++n;
            for (const double s : {-1.0, 1.0})
                o += sec((s < 0 ? "leftwheel" : "rightwheel") + std::to_string(n)) + at({s * a.x, a.y, a.radius}) + kv("mass", 20) + kv("radius", a.radius) + kv("wcenterx", 0) + kv("suspensionDistance", 0.25) + kv("suspensionAnchor", 0.5) +
                     kv("springRate", 252257) + kv("damperRate", 25215) + kv("groundPenetration", 0.01);
        }
        return o;
    }
    std::string engine_text(bool automatic) const {
        const double t = src.doc[0].mass_t + (src.parts > 1 ? src.doc[1].mass_t : 0) + (src.parts > 2 ? src.doc[2].mass_t : 0), par = (std::clamp)(t * 100, 500.0, 2400.0);
        double ack = src.axles.back().y;
        for (const auto& a : src.axles)
            if (a.driven) ack = a.y;
        std::string o = sec("engine") + "idle_rpm=700\nidle_rpm_torque=" + num(par * 0.4) + "\nidle_rpm_curve_bias=0.3\npeak_rpm=1300\npeak_rpm_torque=" + num(par) + "\npeak_rpm_curve_bias=0.02\nmax_rpm=2600\ninertia=3\nfriction_torque=50\nrotational_friction=0.67\nviscous_friction=0.05\n"
                        "use_rpm_limiter=1\nrpm_limiter_trigger=2700\nrpm_limiter_cutoff_time=0.075\nidle_control=1\nmax_idle_throttle=1\ncan_stall=" + (automatic ? "0" : "1") + "\nstall_sensitivity=0.301\nstalled_friction_torque=1000\nstarter_effectiveness=1\nmax_fuel_per_rev=0.7\n";
        if (automatic) o += sec("clutch_torque_converter") + "lock_rpm=2000\nlock_ratio_bias=0.1\n" + sec("automatic_gearbox") + "num_forward_ratios=6\nfwd_ratio_1=3.36\nfwd_ratio_2=1.91\nfwd_ratio_3=1.42\nfwd_ratio_4=1.0\nfwd_ratio_5=0.72\nfwd_ratio_6=0.62\nreverse_ratio=-4.24\n"
                            "gear_change_time=0.5\ngear_transition_time=0.5\ngear_down_rpm=1100\ngear_up_rpm=2100\nstart_gear=1\nnext_gear_min_speed=3\nstrict_park_mode=1\n";
        else o += sec("clutch_disk_friction") + "max_torque_transfer=" + num(par * 1.2) + "\n" + sec("manual_gearbox") + "num_forward_ratios=6\nfwd_ratio_1=6.7\nfwd_ratio_2=3.81\nfwd_ratio_3=2.29\nfwd_ratio_4=1.48\nfwd_ratio_5=1\nfwd_ratio_6=0.73\nreverse_ratio=-6.27\ngear_change_time=0.5\n";
        o += sec("differential") + (automatic ? "gearRatio=6.2\n" : "gearRatio=4.8\n") + "type=viscous\npreload=100\npowerStiffness=0.2\ncoastStiffness=0.2\nclutchPreload=50\nclutchPackFriction=0.4\npowerAngle=45\ncoastAngle=80\ntorquePreload=0\npowerRatio=5\ncoastRatio=5\n" + sec("steering") + "max_steer_angle=" +
             num((std::clamp)(std::atan(static_cast<double>(src.doc[0].inv_min_turnradius) * (std::max)(3.0, src.axles.front().y - ack)) * 180 / kPi, 28.0, 50.0)) + "\ntoe_angle=0\nuse_ackerman=1\n" + sec("pos_ackerman") + kv("posY", 0.5) + kv("posZ", ack) + sec("brakes") + "max_brake_torque=20000\nbrake_bias=0.7\nhandbrake_torque=10000\nhandbrakeAxle=0\n";
        return o;
    }
    std::string door_text(const Door& d) const {
        const std::string k = (d.side == 'r' ? "rightdoor" : "leftdoor") + std::to_string(d.no);
        const double s = d.side == 'r' ? 1 : -1;
        const bool in = d.entry >= 0, out = d.exit >= 0;
        std::string o = sec(k) + at({s * (src.wide / 2 + 0.1), d.y, 0}) + kv("isEntrance", in || (!out && d.no == 1)) + kv("isExit", out || (!in && d.no != 1)) + "getPathsFromModel=" + (in || out ? "1" : "0") + "\nmaxPathsToCheck=30\n";
        if (d.part) o += "articulated_part=" + std::to_string(d.part + 1) + "\n";
        o += "anim_type=1\n";
        for (std::size_t i = 0; i < d.leaves.size(); ++i) o += kv(("anim_rotate_" + std::to_string(i + 1)).c_str(), d.leaves[i].turn);
        if (d.leaves.size() == 1) o += "anim_rotate_2=90\n";
        o += "anim_time_1=1.5\nanim_time_2=1.2\n";
        for (std::size_t i = 0; i < 2; ++i) o += sec("anim1_door" + std::to_string(i + 1)) + at(d.leaves[(std::min)(i, d.leaves.size() - 1)].pivot);
        return o + sec("doorlight") + "enabled=1\n" + at({s * (src.wide / 2 - 0.35), d.y, src.top - 0.8}) + "range=2.3\nintensity=1\ncolorR=0.8\ncolorG=0.8\ncolorB=0.8\ncolorA=1\n";
    }
    std::string lights_text() {
        const auto& s = src;
        std::string o = sec("lights_settings") + "blinking_speed=0.8\n" + sec("low_beam_projector") + at({0, s.y1 + 0.5, 0.55}) + sec("high_beam_projector") + at({0, s.y1 + 2, 0.55});
        std::map<std::string, int> n;
        std::map<std::string, std::vector<V3>> had;
        const auto lamp = [&](const std::string& kind, const V3& p, double ry, double size, const char* pic, int part) {
            for (const auto& q : had[kind])
                if (std::hypot(p.x - q.x, p.y - q.y, p.z - q.z) < 0.06) return;
            if (n[kind] >= 24) return;
            had[kind].push_back(p);
            o += sec(kind + "_" + std::to_string(++n[kind])) + at(p, 0, ry) + kv("scaleX", size) + kv("scaleY", size) + kv("scaleZ", size) + (part ? "articulated_part=" + std::to_string(part + 1) + "\n" : std::string()) + kv("picture", pic);
        };
        for (const int q : {0, 1, 2})
            for (const auto& b : s.model_text[q]) {
                const bool two = b.key == "light_enh_2";
                if (!two && b.key != "light_enh") continue;
                const std::string v = lower(two ? (b.l.size() > 17 ? b.l[17] : "") : (b.l.size() > 7 ? b.l[7] : ""));
                const V3 p = s.put(b.at(0), b.at(1), b.at(2), q);
                const double dx = two ? b.at(3) : 0, dy = two ? b.at(4) : p.y > (s.y0 + s.y1) / 2 ? 1 : -1;
                const double size = (std::clamp)(b.at(two ? 14 : 6, 0.2) * 1.2, 0.08, 0.4);
                if (p.z > s.top + 0.3 || (std::fabs(p.x) < s.wide / 2 - 0.35 && p.y > s.y0 + 0.5 && p.y < s.y1 - 0.5)) continue; // (inside: the dashboard's)
                const double ry = std::fabs(dx) > std::fabs(dy) ? 90 : 0;
                if (has(v, "blink") || has(v, "guino") || has(v, "giro") || has(v, "indicator")) lamp(p.x < 0 ? "left_blinker" : "right_blinker", p, ry, size, "luz_naranja.png", q);
                else if (has(v, "brems") || has(v, "brake") || has(v, "freno")) lamp("brake", p, ry, size, "luz_roja.png", q);
                else if (has(v, "rueck") || has(v, "reverse") || has(v, "atras")) lamp("reverse", p, ry, size, "luz_blanca.png", q);
                else if (has(v, "fern") || has(v, "high") || has(v, "altas")) lamp("high_beam", p, ry, size, "luz_blanca.png", q);
                else if (has(v, "stand") || has(v, "abbl") || has(v, "light") || has(v, "licht") || has(v, "luz") || has(v, "low")) lamp("low_beam", p, ry, size, ry != 0 ? "luz_naranja.png" : dy < 0 ? "luz_roja.png" : "luz_blanca.png", q);
            }
        const double x = s.wide / 2 - 0.22;
        const int last = s.parts - 1;
        for (const double e : {-1.0, 1.0}) { // what it does not say goes where every bus has it
            const char* turn = e < 0 ? "left_blinker" : "right_blinker";
            if (!n.count(turn)) lamp(turn, {e * (x + 0.1), s.y1 + 0.01, 0.8}, 0, 0.18, "luz_naranja.png", 0), lamp(turn, {e * (x + 0.05), s.y0 - 0.01, 1.2}, 0, 0.18, "luz_naranja.png", last);
        }
        if (!n.count("brake"))
            for (const double e : {-1.0, 1.0}) lamp("brake", {e * x, s.y0 - 0.01, 1.0}, 0, 0.2, "luz_roja.png", last);
        if (!n.count("low_beam"))
            for (const double e : {-1.0, 1.0}) lamp("low_beam", {e * x, s.y1 + 0.01, 0.75}, 0, 0.25, "luz_blanca.png", 0), lamp("low_beam", {e * x, s.y0 - 0.01, 0.9}, 0, 0.15, "luz_roja.png", last);
        if (!n.count("high_beam"))
            for (const double e : {-1.0, 1.0}) lamp("high_beam", {e * (x - 0.15), s.y1 + 0.01, 0.75}, 0, 0.25, "luz_blanca.png", 0);
        if (!n.count("reverse"))
            for (const double e : {-1.0, 1.0}) lamp("reverse", {e * x, s.y0 - 0.01, 0.8}, 0, 0.15, "luz_blanca.png", last);
        for (int i = 0; i < 2; ++i) {
            const double e = i ? 1 : -1;
            o += sec("low_beam_spotlight_" + std::to_string(i + 1)) + at({e * x, s.y1, 0.8}) + "range=25\nspotAngle=76\nintensity=1\ncolorR=0.8\ncolorG=0.8\ncolorB=0.8\ncolorA=1\n" + sec("high_beam_spotlight_" + std::to_string(i + 1)) + at({e * x, s.y1, 0.8}) +
                 "range=70\nspotAngle=76\nintensity=1\ncolorR=0.8\ncolorG=0.8\ncolorB=0.8\ncolorA=1\n";
        }
        for (int i = 0; i < 3; ++i) o += sec("interior_light_" + std::to_string(i + 1)) + at({0, s.y0 + (s.y1 - s.y0) * (0.2 + 0.3 * i), s.top - 0.75}) + "range=4\nintensity=1\ncolorR=0.8\ncolorG=0.8\ncolorB=0.8\ncolorA=1\n";
        return o + sec("interior_lights_combined") + at({0, (s.y0 + s.y1) / 2, s.top - 0.75}) + "range=35\nintensity=1\ncolorR=0.8\ncolorG=0.8\ncolorB=0.8\ncolorA=1\n";
    }

    bool sounds_found = false;
    std::string sounds_text() {
        std::string o = sec("sound_manager") + "max_rpm=2600\n" + sec("engine_location");
        const auto cfg_file = src.doc[0].bus_path.parent_path() / src.doc[0].sound_cfg_rel;
        const auto list = opt.sounds && !src.doc[0].sound_cfg_rel.empty() ? blocks(cfg_file) : std::vector<Block>{};
        // the engine's speed, under the names the buses give it
        const auto revs = [](const std::string& v) {
            for (const char* w : {"engine_n", "drehz", "rpm", "son_n", "motor_n", "n_mot"})
                if (has(v, w)) return true;
            return v == "mo_n";
        };
        struct Loop {
            std::string file, var;
            double ref = 1000, vol = 1;
            V3 at;
            double dist = 6;
            std::vector<std::vector<std::pair<double, double>>> curves; // (they multiply each other)
            std::vector<std::string> events;
            bool loop = false, by_revs = false; // (by_revs: how loud it is goes with them)
        };
        std::vector<Loop> all;
        std::string curve;
        for (const auto& b : list) {
            if (b.key == "loopsound" || b.key == "sound") {
                Loop l;
                l.loop = b.key == "loopsound";
                l.file = b.l.empty() ? "" : b.l[0];
                if (l.loop) l.var = b.l.size() > 2 ? lower(b.l[2]) : "", l.ref = b.at(3, 1000), l.vol = b.at(4, 1);
                else l.vol = b.at(1, 1);
                all.push_back(l), curve.clear();
            } else if (!all.empty()) {
                auto& l = all.back();
                if (b.key == "3d") l.at = src.put(b.at(0), b.at(1), b.at(2), 0), l.dist = b.at(3, 6);
                else if (b.key == "volcurve") {
                    curve = b.l.empty() ? "" : lower(b.l[0]);
                    if (curve.empty() || (curve != l.var && !revs(curve))) curve.clear();
                    else l.curves.emplace_back(), l.by_revs = l.by_revs || revs(curve);
                } else if (b.key == "pnt" && !curve.empty() && !l.curves.empty()) l.curves.back().push_back({b.at(0), b.at(1)});
                else if (b.key == "trigger" && !b.l.empty()) l.events.push_back(lower(b.l[0]));
            }
        }
        std::set<std::string> copied;
        const auto take = [&](const std::string& f) -> std::string {
            std::string r = f;
            std::replace(r.begin(), r.end(), '\\', '/');
            const auto p = cfg_file.parent_path() / named(r);
            std::error_code ec;
            if (r.empty() || !fs::is_regular_file(p, ec) || !plain_wav(p)) return {};
            const auto nm = file_stem(clean_name(path_utf8(p.stem())), 40) + ".wav";
            if (copied.insert(lower(nm)).second) {
                fs::create_directories(base / "sounds", ec);
                if (!fs::copy_file(p, base / "sounds" / nm, fs::copy_options::overwrite_existing, ec)) no_write();
            }
            return "sounds/" + nm;
        };
        V3 motor{0, src.y0 + 1, 0.9};
        std::string body;
        int n = 0;
        for (const auto& l : all) {
            const bool turns = revs(l.var) || (l.by_revs && l.ref >= 300); // (any other name: it is as loud as they say, and its speed is one of theirs)
            if (!l.loop || !turns || l.ref < 50 || n >= 9) continue;
            const auto f = take(l.file);
            if (f.empty()) continue;
            if (!n++) motor = l.at;
            auto curves = l.curves;
            std::vector<std::pair<double, double>> v;
            for (auto& c : curves) {
                std::sort(c.begin(), c.end());
                for (const auto& q : c) v.push_back({q.first, 1});
            }
            std::sort(v.begin(), v.end());
            v.erase(std::unique(v.begin(), v.end()), v.end());
            for (auto& q : v)
                for (const auto& c : curves) {
                    if (c.empty()) continue;
                    std::size_t k = 0;
                    while (k < c.size() && c[k].first < q.first) ++k;
                    if (k == 0 || k == c.size()) q.second *= k ? c.back().second : c.front().second;
                    else q.second *= c[k - 1].second + (c[k].second - c[k - 1].second) * (q.first - c[k - 1].first) / (c[k].first - c[k - 1].first);
                }
            while (v.size() > 6) { // the one that bends it least goes
                std::size_t k = 1;
                double least = 1e9;
                for (std::size_t i = 1; i + 1 < v.size(); ++i) {
                    const double t = (v[i].first - v[i - 1].first) / (std::max)(1e-6, v[i + 1].first - v[i - 1].first), d = std::fabs(v[i].second - v[i - 1].second - (v[i + 1].second - v[i - 1].second) * t);
                    if (d < least) least = d, k = i;
                }
                v.erase(v.begin() + static_cast<std::ptrdiff_t>(k));
            }
            if (v.empty()) v = {{0, 0}, {500, 1}, {2600, 1}};
            body += sec("sound" + std::to_string(n)) + kv("file", f) + "usePosEngine=1\nwhenToPlay=allCams\nuseLowPassFilter=1\nlowPassFilterCuttoff=6000\n" + kv("volumeMultiplier", (std::clamp)(l.vol, 0.05, 2.0)) +
                    "pitchMultiplier=1\nminDist=1\nmaxDist=100\nspatialBlend=0.5\nis_idle=0\nis_retarder=0\nis_transmission=0\nis_turbo=0\nplayOnlyWhenAccelerating=0\nplayOnlyOnSelectedGears=0\n";
            for (std::size_t i = 0; i < v.size(); ++i) body += "v" + std::to_string(i + 1) + "x=" + num((std::clamp)(v[i].first / 2600, 0.0, 1.0)) + "\nv" + std::to_string(i + 1) + "y=" + num((std::clamp)(v[i].second, 0.0, 1.5)) + "\n";
            body += "p1x=0\np1y=0\np2x=1\np2y=" + num((std::clamp)(2600 / l.ref, 0.2, 8.0)) + "\n";
        }
        sounds_found = n > 0;
        // the single ones, by what their event is called
        const auto once = [&](const std::string& name, std::initializer_list<const char*> words, bool door, const V3& where) {
            for (const auto& l : all) {
                if (l.loop) continue;
                for (const auto& e : l.events) {
                    const bool of_door = has(e, "door") || has(e, "tuer") || has(e, "puerta") || has(e, "porta") || has(e, "drzwi");
                    if (of_door != door || e.ends_with("_off") || !std::any_of(words.begin(), words.end(), [&](const char* w) { return has(e, w); })) continue;
                    const auto f = take(l.file);
                    if (f.empty()) continue;
                    body += sec(name) + kv("file", f) + at(where) + "minDist=1\nmaxDist=40\nspatialBlend=0.8\nvolume=" + num((std::clamp)(l.vol, 0.1, 1.5)) + "\npitch=1\n";
                    return;
                }
            }
        };
        const V3 cab{-0.7, src.y1 - 0.5, 1.2};
        once("horn", {"horn", "hupe", "bocina"}, false, cab);
        once("turnEngineOn", {"enginestart", "anlass", "motorstart", "prende", "ev_motor_an"}, false, motor);
        once("ticketMachine", {"ticket", "boleto", "drucker"}, false, cab);
        once("turnstile", {"stamp", "entwert", "molinete"}, false, cab);
        once("gearButton", {"gang", "gear", "cambio"}, false, cab);
        once("turnEngineOff", {"engineshutdown", "motorstop", "apaga", "ev_motor_aus"}, false, motor);
        for (const auto& d : src.doors) {
            const std::string k = (d.side == 'r' ? "rightDoor" : "leftDoor") + std::to_string(d.no);
            const V3 w{d.side == 'r' ? 1.0 : -1.0, d.y, 1.5};
            once(k + "Open", {"auf", "open", "abre"}, true, w);
            once(k + "Close", {"zu", "close", "cierra"}, true, w);
        }
        return o + at(motor) + body;
    }

    void paints() {
        if (paint_no.empty()) return;
        std::map<std::string, std::string> by_var; // a scheme's variable -> the texture it changes
        std::set<fs::path> files;
        for (const int q : {0, 1, 2})
            if (src.cfg[q]) {
                for (const auto& c : src.cfg[q]->ctc_textures) by_var[lower(c.var)] = lower(last_part(c.file));
                files.insert(src.cfg[q]->cti_files.begin(), src.cfg[q]->cti_files.end());
            }
        std::map<std::string, std::map<int, std::string>> schemes;
        std::map<std::string, std::string> done; // picture -> its .png
        int no = 0;
        for (const auto& f : files) {
            const auto d = cti::load_cti(f);
            if (!d) continue;
            for (const auto& i : d->items) {
                if (pr.cancel) return;
                const auto v = by_var.find(lower(i.texture_var));
                const auto k = v == by_var.end() ? paint_no.end() : paint_no.find(v->second);
                if (k == paint_no.end()) continue;
                auto nm = clean_name(i.label.empty() ? path_utf8(f.stem()) : i.label);
                if (nm.empty()) nm = "Pintura";
                if (!schemes.count(nm) && schemes.size() >= 30) continue;
                std::string r = i.texture_file;
                std::replace(r.begin(), r.end(), '\\', '/');
                const auto p = f.parent_path() / named(r);
                auto& to = done[lower(path_utf8(p))];
                if (to.empty()) {
                    const auto im = load_rgba(p);
                    if (!im.ok()) continue;
                    to = "pintura_" + std::to_string(++no) + ".png";
                    if (!png(base / "skins" / to, im, false)) no_write();
                }
                schemes[nm][k->second] = to;
            }
        }
        for (const auto& [nm, v] : schemes) {
            std::string o = "[skin]\n";
            for (const auto& [k, f] : v) {
                char b[16];
                std::snprintf(b, sizeof(b), "skin%03d=", k);
                o += b + f + "\n";
            }
            if (!write_text(base / "skins" / (nm + ".txt"), o)) no_write();
        }
    }
    void own_pictures() {
        Rgba g;
        g.w = g.h = 16, g.px.assign(16 * 16 * 4, 255);
        for (std::size_t i = 0; i < g.px.size(); ++i)
            if (i % 4 != 3) g.px[i] = 120;
        if (!png(base / "textures" / "gris.png", g, false)) no_write();
        const std::pair<const char*, std::array<int, 3>> glow[] = {{"luz_blanca.png", {255, 250, 235}}, {"luz_roja.png", {255, 30, 20}}, {"luz_naranja.png", {255, 160, 20}}};
        for (const auto& [n, c] : glow) {
            Rgba im;
            im.w = im.h = 64;
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) {
                    const double r = std::hypot(x - 31.5, y - 31.5) / 31.5, a = r >= 1 ? 0 : std::pow(1 - r, 1.8), w = r < 0.25 ? (0.25 - r) * 3 : 0;
                    for (const int k : c) im.px.push_back(static_cast<std::uint8_t>((std::min)(255.0, k + (255 - k) * w)));
                    im.px.push_back(static_cast<std::uint8_t>(a * 255));
                }
            if (!png(base / "textures" / n, im, true)) no_write();
        }
    }

    void run() {
        stage("Leyendo el bus…", 0.02f);
        const auto nm = clean_name(opt.name);
        if (nm.empty()) throw std::runtime_error(tr_lit("Nombre de la carpeta nueva"));
        folder = file_stem(nm, 48);
        const auto buses = opt.mods_dir / "buses";
        base = buses / folder, ini = buses / (folder + ".ini");
        std::error_code ec;
        if (fs::exists(base, ec) || fs::exists(ini, ec)) throw std::runtime_error(tr_lit("Ya existe una carpeta con ese nombre: elegí otro."));
        if (!src.read(opt.omsi_root, opt.bus)) throw std::runtime_error(src.why);
        fs::create_directories(base / "textures", ec);
        fs::create_directories(base / "models", ec);
        fs::create_directories(base / "skins", ec);
        if (ec) no_write();
        created = true;
        if (const auto sp = fs::space(base, ec); !ec && sp.available < (150u << 20)) no_write();
        own_pictures();
        material("gris.png");
        people();
        for (const auto& p : src.pieces)
            if (p.job == Job::bellows) {
                auto& b = bellows_y[p.leaf];
                b = {(std::min)(b.first, p.lo.y), (std::max)(b.second, p.hi.y)};
            }
        stage("Convirtiendo las piezas y las texturas…", 0.1f);
        model();
        if (pr.cancel) return;
        std::erase_if(file.meshes, [](const Mesh3& m) { return m.t.empty(); });
        if (!write_3ds(base / "models" / "bus.3ds", file)) no_write();
        stage("Convirtiendo las pinturas…", 0.75f);
        paints();
        if (pr.cancel) return;
        stage("Escribiendo el bus…", 0.9f);
        bool good = write_text(base / "models1.txt", models_text()) && write_text(base / "wheels1.txt", wheels_text()) && write_text(base / "engine1auto.txt", engine_text(true)) && write_text(base / "engine1manual.txt", engine_text(false)) &&
                    write_text(base / "lights1.txt", lights_text()) && write_text(base / "sounds1.txt", sounds_text());
        for (const auto& d : src.doors) good = good && write_text(base / ((d.side == 'r' ? "rightdoor" : "leftdoor") + std::to_string(d.no) + ".txt"), door_text(d));
        good = good && write_text(base / "credits.txt", "Brought from OMSI 2 by Feditor: " + clean_name(src.name) + "\nThe model, the pictures and the sounds belong to their authors: ask them before publishing it.\n") && write_text(ini, main_text());
        if (!good) no_write();
        if (src.locked) note(fmt("%d piezas protegidas por su autor no se llevaron.", src.locked));
        if (no_picture) note(fmt("%d texturas no estaban en el bus: esas piezas salen de un color.", no_picture));
        if (opt.sounds && !sounds_found) note(tr_lit("No se encontró un sonido de motor que se pueda llevar: queda mudo."));
        if (!opt.zip_dir.empty()) {
            stage("Guardando el .zip…", 0.93f);
            const auto z = zip_bus(opt.zip_dir, folder, {{base, "buses/" + folder}, {ini, "buses/" + folder + ".ini"}}, readme_text(src.name, false, {}, {}), pr);
            if (pr.cancel) return;
            if (z.empty()) note(tr_lit("No se pudo guardar el .zip: fijate si hay espacio en el disco."));
            std::lock_guard<std::mutex> lk(pr.mu);
            pr.zip = z;
        }
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.out = ini;
    }
    void undo() const { // (only what this run made)
        std::error_code ec;
        if (created) fs::remove_all(base, ec), fs::remove(ini, ec);
    }
};

} // namespace

// Of these .bus files, those that only go behind another one: the rear half of an articulated bus, a trailer. The one in
// front brings them along ([couple_back]), so they are nothing to pick on their own.
static std::vector<bool> only_behind(const fs::path& omsi_root, const std::vector<fs::path>& files) {
    const auto key = [](const fs::path& p) { return lower(path_utf8(p.lexically_normal())); };
    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < files.size(); ++i) index.emplace(key(files[i]), i);
    const auto none = files.size();
    std::vector<std::size_t> lead(none, none); // the one it goes behind
    std::vector<bool> out(none, false);
    for (std::size_t i = 0; i < none; ++i) {
        try {
            bool hooked = false, called = false;
            for (const auto& b : blocks(files[i])) {
                if (b.key == "coupling_front") hooked = true;
                else if (b.key == "friendlyname") called = true;
                else if (b.key == "couple_back" && !b.l.empty() && !b.l[0].empty()) {
                    std::string rel = b.l[0];
                    std::replace(rel.begin(), rel.end(), '\\', '/');
                    for (const auto& p : {files[i].parent_path() / named(rel), omsi_root / "Vehicles" / named(rel), omsi_root / named(rel)})
                        if (const auto it = index.find(key(p)); it != index.end()) {
                            if (it->second != i && lead[it->second] == none) lead[it->second] = i;
                            break;
                        }
                }
            }
            out[i] = hooked && !called; // (a rear half whose front is not installed: OMSI does not offer it either)
        } catch (const std::exception&) { // (a name that is no path)
        }
    }
    for (std::size_t i = 0; i < none; ++i) {
        std::size_t k = i;
        for (int up = 0; up < 8 && lead[k] != none; ++up) k = lead[k];
        if (lead[i] != none && lead[k] == none) out[i] = true; // (a ring, a train that closes on itself, stays)
    }
    return out;
}

std::vector<BusFile> list_omsi_buses(const fs::path& omsi_root) {
    std::vector<BusFile> v;
    const auto all = bus_catalog::scan_vehicles(omsi_root);
    std::vector<fs::path> files;
    for (const auto& b : all) files.push_back(b.bus_path);
    const auto rear = only_behind(omsi_root, files);
    std::size_t at = 0;
    for (const auto& b : all) {
        if (rear[at++]) continue;
        std::string n = b.folder_name;
        if (!b.friendly.model.empty()) n += " - " + trimmed(b.friendly.category + " " + b.friendly.model + " " + b.friendly.variant);
        v.push_back({b.bus_path, n});
    }
    return v;
}

BusLook look_omsi_bus(const fs::path& omsi_root, const fs::path& file) {
    BusLook r;
    Source s;
    const bool good = s.read(omsi_root, file);
    r.name = s.name.empty() ? path_utf8(file.stem()) : s.name;
    // (with most of it locked there is no bus left to take)
    if (!good || s.locked > s.seen) return r.why = !good && !s.why.empty() ? s.why : tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."), r;
    int tris = 0, sits = 0;
    for (const auto& p : s.pieces)
        if (const auto o = o3d::load_mapped_shared(p.file); o && o->valid()) tris += static_cast<int>(o->mesh().triangle_count);
    bool slides = false;
    for (const auto& d : s.doors)
        for (const auto& l : d.leaves) slides = slides || l.slides;
    for (const auto& q : s.seats) sits += q.sits;
    std::set<std::string> paints;
    for (const int q : {0, 1, 2})
        if (s.cfg[q])
            for (const auto& c : s.cfg[q]->cti_files) paints.insert(lower(path_utf8(c)));
    r.ok = true;
    r.passes.push_back(fmt("Carrocería e interior con sus texturas: %d triángulos", tris));
    if (!paints.empty()) r.passes.push_back(tr_lit("Las pinturas (30 como mucho)"));
    r.passes.push_back(fmt("%d ejes con sus ruedas", static_cast<int>(s.axles.size())));
    if (!s.doors.empty()) r.passes.push_back(fmt("%d puertas que se abren", static_cast<int>(s.doors.size())));
    if (!s.seats.empty()) r.passes.push_back(fmt("%d asientos y %d lugares de pie", sits, static_cast<int>(s.seats.size()) - sits));
    r.passes.push_back(tr_lit("Puesto del chofer: volante, relojes, testigos y espejos"));
    r.passes.push_back(tr_lit("Luces de afuera y de adentro"));
    r.passes.push_back(tr_lit("Motor, caja, frenos y peso, aproximados"));
    if (!s.doc[0].sound_cfg_rel.empty()) r.passes.push_back(tr_lit("Sonidos del motor, las puertas y la bocina"));
    if (s.truck) r.passes.push_back(tr_lit("El camión con su remolque"));
    else if (s.parts == 3) r.passes.push_back(tr_lit("Las tres partes del biarticulado, con sus dos fuelles"));
    else if (s.joined) r.passes.push_back(tr_lit("Las dos partes del articulado, con su fuelle"));
    r.passes.push_back(tr_lit("Caja automática y manual: se elige en el juego"));
    if (std::any_of(s.pieces.begin(), s.pieces.end(), [](const Piece& p) { return p.job == Job::wiper || std::any_of(p.of->materials.begin(), p.of->materials.end(), [](const auto& m) { return m.alpha_scale_var && has(lower(*m.alpha_scale_var), "rain"); }); }))
        r.passes.push_back(tr_lit("Las gotas en los vidrios y el limpiaparabrisas"));
    if (s.gate >= 0) r.passes.push_back(tr_lit("El lugar donde se pagan los boletos"));
    if (s.locked) r.lost.push_back(fmt("%d piezas protegidas por su autor no se llevan", s.locked));
    if (slides) r.lost.push_back(tr_lit("Las puertas corredizas: quedan como puertas que giran"));
    r.lost.push_back(tr_lit("Los guiones propios del bus: IBIS, pantallas y botones especiales"));
    if (tris > 400000) r.lost.push_back(tr_lit("Es un bus muy detallado: en un teléfono puede ir lento"));
    return r;
}

void run_bus_export(const BusExportOptions& opt, Progress& pr) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // (the pictures' decoder)
    {
        Out o{opt, pr};
        try {
            o.run();
            if (pr.cancel) o.undo();
            pr.ok = !pr.cancel;
        } catch (const std::exception& e) {
            log::warn(std::string("proton bus export: ") + e.what());
            o.undo();
            std::lock_guard<std::mutex> lk(pr.mu);
            pr.error = e.what();
        }
    }
    if (SUCCEEDED(co)) CoUninitialize();
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::proton
