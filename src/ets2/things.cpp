#include "ets2/things.hpp"

#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <cstdio>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {
namespace fs = std::filesystem;
namespace {

constexpr double kDeg = 180.0 / kPi;
const char* const kNoWrite = "No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.";

std::string num(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.4f", std::abs(v) < 5e-5 ? 0.0 : v);
    return b;
}
std::string safe(const std::string& s) {
    std::string o;
    for (const char c : s) o += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
    return o;
}

struct Pose {
    double x, y, h; // h: radians clockwise from the north
};
double turn(double a) { return std::remainder(a, 2 * kPi); }
// one arc from a pose to a point: radius (0 straight), length and where it ends looking
void arc_to(const Pose& a, double x, double y, double& radius, double& len, double& end) {
    const double dx = x - a.x, dy = y - a.y, d = std::hypot(dx, dy), half = turn(std::atan2(dx, dy) - a.h);
    end = a.h + 2 * half;
    if (std::abs(half) < 1e-5 || d < 1e-6) {
        radius = 0;
        len = d;
        return;
    }
    radius = d / (2 * std::sin(half));
    len = 2 * half * radius;
}
// where two arcs that leave a and arrive at b meet, both as long as the other
bool meet(const Pose& a, const Pose& b, double& x, double& y) {
    const double vx = b.x - a.x, vy = b.y - a.y, t1x = std::sin(a.h), t1y = std::cos(a.h), t2x = std::sin(b.h), t2y = std::cos(b.h);
    const double tx = t1x + t2x, ty = t1y + t2y, vt = vx * tx + vy * ty, vv = vx * vx + vy * vy, q = 2 * (1 - (t1x * t2x + t1y * t2y));
    const double under = vt + std::sqrt(vt * vt + q * vv); // (this way round it holds for a straight one too)
    if (!(under > 1e-9)) return false;
    const double d = vv / under;
    if (!(d > 0)) return false;
    x = (a.x + b.x + d * (t1x - t2x)) / 2;
    y = (a.y + b.y + d * (t1y - t2y)) / 2;
    return true;
}
void put_arc(std::vector<om::Spline>& out, const Pose& a, double x, double y, double z0, double z1, double g0, double g1) {
    double r = 0, len = 0, end = 0;
    arc_to(a, x, y, r, len, end);
    if (len < 0.02) return;
    om::Spline s;
    s.x = a.x;
    s.y = a.y;
    s.z = z0;
    s.heading = a.h * kDeg;
    if (s.heading < 0) s.heading += 360;
    s.length = len;
    s.radius = std::abs(r) > 20000 ? 0 : r;
    s.grad0 = g0 * 100;
    s.grad1 = g1 * 100;
    s.has_dz = true;
    s.dz = z1 - z0;
    out.push_back(s);
}

} // namespace

std::vector<om::Spline> arcs_of(const Way& w, double most) {
    std::vector<om::Spline> out;
    const auto pose = [&](double t) {
        const V3 p = to_omsi(w.at(t)), d = to_omsi(w.dir(t));
        return Pose{p.x, p.y, std::atan2(d.x, d.y)};
    };
    const auto z = [&](double t) { return w.at(t).y; };
    const auto g = [&](double t) {
        const V3 d = w.dir(t);
        const double flat = std::hypot(d.x, d.z);
        return flat > 1e-6 ? std::clamp(d.y / flat, -1.0, 1.0) : 0.0;
    };
    const auto go = [&](const auto& self, double t0, double t1, int depth) -> void {
        const Pose a = pose(t0), b = pose(t1);
        double jx = 0, jy = 0;
        if (meet(a, b, jx, jy) && std::abs(turn(b.h - a.h)) < 1.6) {
            // the way's own point there, for its height; and how far the arcs are from it on the way
            double best = 1e18, tj = 0;
            for (int k = 0; k <= 32; ++k) {
                const double t = t0 + (t1 - t0) * k / 32;
                const V3 p = to_omsi(w.at(t));
                if (const double d = std::hypot(p.x - jx, p.y - jy); d < best) best = d, tj = t;
            }
            if (best < 1 + length(w.at(t1) - w.at(t0)) / 32) {
                tj = std::clamp(tj, t0 + (t1 - t0) * 0.02, t1 - (t1 - t0) * 0.02);
                std::vector<om::Spline> two;
                put_arc(two, a, jx, jy, z(t0), z(tj), g(t0), g(tj));
                double r = 0, len = 0, end = 0;
                arc_to(a, jx, jy, r, len, end);
                put_arc(two, {jx, jy, end}, b.x, b.y, z(tj), z(t1), g(tj), g(t1));
                bool ok = true;
                for (const auto& s : two)
                    for (const double q : {0.25, 0.5, 0.75}) {
                        const V3 p = s.at(s.length * q);
                        double near = 1e18, dz = 0;
                        for (int k = 0; k <= 64; ++k) {
                            const double t = t0 + (t1 - t0) * k / 64;
                            const V3 e = to_omsi(w.at(t)), n = to_omsi(w.dir(t));
                            const double along = ((p.x - e.x) * n.x + (p.y - e.y) * n.y) / std::max(1e-9, std::hypot(n.x, n.y)), d = std::hypot(p.x - e.x, p.y - e.y);
                            if (d < near) dz = std::abs(p.z - e.z - along * g(t)), near = std::sqrt(std::max(0.0, d * d - along * along));
                        }
                        ok = ok && near < most && dz < most;
                    }
                if (ok || depth >= 7) {
                    out.insert(out.end(), two.begin(), two.end());
                    return;
                }
            }
        }
        if (depth >= 7) {
            put_arc(out, a, b.x, b.y, z(t0), z(t1), g(t0), g(t1));
            return;
        }
        self(self, t0, (t0 + t1) / 2, depth + 1);
        self(self, (t0 + t1) / 2, t1, depth + 1);
    };
    go(go, 0, 1, 0);
    return out;
}

// A crossing's lanes and lights as its .sco has them: OMSI's traffic goes along them, and stops at the lights
static std::string ways_of(const Crossing& x) {
    std::string more;
    std::vector<int> ids;
    for (const auto& l : x.lights)
        if (l.times[0] > 0 && l.times[2] > 0 && (l.type == 0 || (l.type >= 2 && l.type <= 4)) && std::find(ids.begin(), ids.end(), static_cast<int>(l.id)) == ids.end()) ids.push_back(static_cast<int>(l.id));
    for (const auto& c : x.curves) {
        Node a, b;
        a.pos = c.a, a.rot = c.ra, b.pos = c.b, b.rot = c.rb;
        if (!(c.length > 0.05)) continue;
        const auto line = arcs_of(Way(a, b, c.length), 0.15);
        double round = 0;
        for (const auto& s : line) round += s.radius != 0 ? s.length / s.radius : 0;
        bool start = true;
        for (const auto& s : line) {
            more += "[path]\r\n";
            const double g1 = 2 * s.dz / s.length * 100 - s.grad0; // (from its slopes alone it ends as high as it should)
            for (const double v : {s.x, s.y, s.z, s.heading, s.radius, s.length, s.grad0, g1}) more += num(v) + "\r\n";
            more += "0\r\n3\r\n0\r\n" + std::string(round < -0.6 ? "2" : round > 0.6 ? "3" : "0") + "\r\n";
            const auto l = std::find(ids.begin(), ids.end(), c.light);
            if (start && c.light >= 0 && l != ids.end()) more += "[use_traffic_light]\r\n" + std::to_string(l - ids.begin()) + "\r\n";
            more += "\r\n";
            start = false;
        }
    }
    if (!ids.empty()) {
        double cycle = 0;
        std::string lights;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto& l = *std::find_if(x.lights.begin(), x.lights.end(), [&](const auto& q) { return static_cast<int>(q.id) == ids[i]; });
            double sum = 0;
            for (const double v : l.times) sum += std::max(v, 0.0);
            if (!i) cycle = sum;
            lights += "[traffic_light]\r\nSemaforo " + std::to_string(i + 1) + "\r\n";
            // round from where the game's own clock has it at first
            constexpr int phase[4] = {6, 9, 0, 3}; // green, amber, red, red and amber
            double from = std::fmod(std::max(l.offset, 0.0), std::max(sum, 1.0));
            std::size_t k = 0;
            while (from >= l.times[k] && k < 3) from -= l.times[k++];
            for (std::size_t q = 0; q <= 4; ++q) {
                const double v = q == 0 ? l.times[k] - from : q == 4 ? from : l.times[(k + q) % 4];
                if (v > 0) lights += "[phase]\r\n" + std::to_string(phase[(k + q) % 4]) + "\r\n" + num(v) + "\r\n";
            }
            lights += "[approachdist]\r\n0\r\n";
        }
        more += "[traffic_lights_group]\r\n" + num(cycle) + "\r\n" + lights + "\r\n";
    }
    return more;
}

void place(om::Object& o, const V3& at, const Quat& rot) {
    const V3 p = to_omsi(at), ahead = to_omsi(rot.rotate({0, 0, -1})), right = to_omsi(rot.rotate({1, 0, 0})), up = to_omsi(rot.rotate({0, 1, 0}));
    o.x = p.x, o.y = p.y, o.z = p.z;
    const double flat = std::hypot(ahead.x, ahead.y);
    o.rot = flat > 1e-6 ? std::atan2(ahead.x, ahead.y) * kDeg : 0;
    if (o.rot < 0) o.rot += 360;
    o.pitch = -std::atan2(ahead.z, flat) * kDeg;
    o.bank = std::atan2(right.z, up.z) * kDeg;
    if (std::abs(o.pitch) < 0.01) o.pitch = 0;
    if (std::abs(o.bank) < 0.01) o.bank = 0;
}

Things::Things(Files& f, Job& j, const fs::path& root, const std::string& stem) : files_(f), job_(j), root_(root) {
    std::error_code ec;
    dir_ = root / "Sceneryobjects" / stem;
    for (int i = 2; fs::exists(dir_, ec); ++i) dir_ = root / "Sceneryobjects" / (stem + "_" + std::to_string(i));
    rel_ = "Sceneryobjects\\" + path_utf8(dir_.filename());
    int locked = 0;
    for (const char* kind : {"model", "sign", "prefab"})
        for (const Unit& u : load_defs(files_, "def/world", kind, &locked)) {
            Def d;
            d.pmd = clean_path(u.one("model_desc"));
            d.ppd = clean_path(u.one("prefab_desc"));
            if (d.pmd.empty() && d.ppd.empty()) continue;
            const std::string cat = u.one("category");
            d.plant = !u.one("vegetation_model").empty() || cat.find("tree") != std::string::npos || d.pmd.find("vegetation") != std::string::npos || d.pmd.find("/tree") != std::string::npos;
            defs_[u.name] = d;
        }
    job_.skip("Definiciones cifradas", "Están protegidas por su autor: no se abren.", locked);
    for (int i = 1; i <= 13; ++i) { // (the trees OMSI itself brings)
        char n[80];
        std::snprintf(n, sizeof n, i > 10 ? "Sceneryobjects\\Trees_MC\\fir_medium_%02d.sco" : "Sceneryobjects\\Trees_MC\\tree_medium_%02d.sco", i > 10 ? i - 10 : i);
        om::Sco s;
        if (const auto p = om::find_file(root, n); !p.empty() && om::read_sco(p, s) && !s.tree.empty()) trees_[i > 10].emplace_back(n, s.tree);
    }
}

void Things::undo() const {
    std::error_code ec;
    if (wrote_) fs::remove_all(dir_, ec);
}

std::string Things::texture(const std::string& tobj) {
    if (tobj.empty()) return "feditor_gris.bmp";
    const auto [it, fresh] = pictures_.try_emplace(tobj, "feditor_gris.bmp");
    if (!fresh) return it->second;
    const Picture p = read_picture(files_, tobj);
    if (p.game) job_.skip("Texturas del juego", "Son de SCS: no se copian, queda un color liso.");
    else if (p.bytes.empty()) job_.skip("Texturas que no se pudieron leer", "Faltan, o están guardadas de una forma que Feditor no abre: queda un color liso.");
    else {
        const auto cut = tobj.rfind('/');
        const std::string name = safe(tobj.substr(cut == std::string::npos ? 0 : cut + 1, tobj.rfind('.') - (cut == std::string::npos ? 0 : cut + 1))) + "_" + std::to_string(pictures_.size()) + p.ending;
        wrote_ = true;
        if (!write_disk(dir_ / "texture" / name, p.bytes)) throw std::runtime_error(kNoWrite);
        it->second = name;
    }
    return it->second;
}

std::string Things::save(const std::string& name, Mesh m, const std::string& more, bool surface) {
    if (!plain_++) { // the two pictures of what stands for the game's own
        wrote_ = true;
        for (const bool road : {false, true}) {
            std::vector<u8> px;
            u32 r = 777;
            for (int i = 0; i < 64 * 64; ++i) {
                r = r * 1664525u + 1013904223u;
                const int v = (road ? 72 : 164) + static_cast<int>(r >> 29);
                px.push_back(static_cast<u8>(v)), px.push_back(static_cast<u8>(v)), px.push_back(static_cast<u8>(road ? v : v - 12));
            }
            if (!om::write_bmp(dir_ / "texture" / (road ? "feditor_asfalto.bmp" : "feditor_gris.bmp"), 64, 64, px)) throw std::runtime_error(kNoWrite);
        }
    }
    std::set<std::string> clear;
    for (auto& q : m.mats) {
        if (q.texture.empty() || q.texture.find('/') != std::string::npos) q.texture = texture(q.texture);
        if (q.alpha) clear.insert(q.texture);
    }
    if (!m.faces.empty() && !write_o3d(dir_ / "model" / (name + ".o3d"), m)) throw std::runtime_error(kNoWrite);
    std::string s = "[friendlyname]\r\n" + name + "\r\n\r\n[groups]\r\n2\r\nETS2\r\nFeditor\r\n\r\n";
    if (!m.faces.empty()) s += "[mesh]\r\n" + name + ".o3d\r\n\r\n";
    for (const auto& t : clear) s += "[matl]\r\n" + t + "\r\n0\r\n\r\n[matl_alpha]\r\n1\r\n\r\n";
    s += "[fixed]\r\n\r\n[absheight]\r\n\r\n";
    if (surface) s += "[rendertype]\r\nsurface\r\n\r\n[surface]\r\n\r\n";
    wrote_ = true;
    if (!write_disk(dir_ / (name + ".sco"), s + more)) throw std::runtime_error(kNoWrite);
    return rel_ + "\\" + name + ".sco";
}

const Thing& Things::model(const Item& it) {
    const std::string t = (it.type == kSign ? "sign." : "model.") + token_text(it.name);
    char size[64];
    std::snprintf(size, sizeof size, "|%.2f|%.2f|%.2f", it.scale.x, it.scale.y, it.scale.z);
    const auto [at, fresh] = made_.try_emplace(t + "|" + token_text(it.look) + size);
    Thing& o = at->second;
    if (!fresh) return o;
    const auto d = defs_.find(t);
    if (d == defs_.end() || d->second.pmd.empty()) return o;
    const std::string pmg = d->second.pmd.substr(0, d->second.pmd.rfind('.')) + ".pmg";
    bool game = false;
    if (!files_.has(pmg, &game)) return o;
    const V3 k = it.type == kModel ? it.scale : V3{1, 1, 1};
    if (!(k.x > 0.01 && k.y > 0.01 && k.z > 0.01 && k.x < 100 && k.y < 100 && k.z < 100)) return o;
    if (!read_size(files_, pmg, o.lo, o.hi)) return o;
    o.lo = {o.lo.x * k.x, o.lo.y * k.y, o.lo.z * k.z};
    o.hi = {o.hi.x * k.x, o.hi.y * k.y, o.hi.z * k.z};
    const std::string name = safe(t) + "_" + std::to_string(made_.size());
    Mesh m;
    if (!game && read_model(files_, d->second.pmd, it.look, m)) {
        for (auto& p : m.points) p.p[0] *= static_cast<float>(k.x), p.p[1] *= static_cast<float>(k.y), p.p[2] *= static_cast<float>(k.z);
        o.kind = Thing::Own;
        o.sco = save(name, std::move(m), "", false);
    } else if (d->second.plant) {
        o.kind = Thing::Tree;
        if (trees_[0].empty() && trees_[1].empty()) { // (an OMSI without its own trees)
            const double h = std::max(o.hi.y, 1.0);
            o.sco = save(name, box_mesh({-0.15, 0, -0.15}, {0.15, h, 0.15}), "", false);
        }
    } else {
        o.kind = Thing::Box;
        o.sco = save(name, box_mesh(o.lo, o.hi), "", false);
    }
    return o;
}

bool Things::omsi_tree(const Thing& t, u64 seed, om::Object& o) const {
    const double h = std::clamp(t.hi.y, 0.5, 45.0), wide = std::max(t.hi.x - t.lo.x, t.hi.z - t.lo.z);
    const bool needles = !trees_[1].empty() && (wide < h * 0.4 || trees_[0].empty());
    const auto& of = trees_[needles];
    if (of.empty()) return false;
    const auto& k = of[seed % of.size()];
    o.sco = k.first;
    char b[2][24];
    std::snprintf(b[0], 24, "%.2f", h), std::snprintf(b[1], 24, "%.2f", std::clamp(wide / h, 0.3, 1.2));
    o.labels = {k.second, b[0], b[1]};
    o.rot = static_cast<double>(seed * 67 % 360);
    return true;
}

std::optional<Place> Things::simple(const Item& it, const std::unordered_map<u64, Node>& nodes) {
    Place p;
    p.kind = 4;
    p.at = nodes.at(it.nodes[0]).pos;
    for (const u64 u : it.nodes) {
        const auto n = nodes.find(u);
        if (n == nodes.end() || !n->second.fwd || !n->second.back) continue; // (no street there)
        const V3 d = n->second.rot.rotate({0, 0, -1}) * (n->second.fwd == it.uid ? 1.0 : -1.0);
        p.x.arms.push_back({n->second.pos - p.at, d});
    }
    if (p.x.arms.size() < 2 || p.x.arms.size() > 8) return std::nullopt;
    for (const auto& a : p.x.arms)
        for (const auto& b : p.x.arms) {
            if (&a == &b) continue;
            if (length(a.pos - b.pos) > 300) return std::nullopt;
            const auto right = [](const V3& v) { return unit({-v.z, 0, v.x}); };
            Crossing::Curve c;
            const V3 out = b.dir * -1.0;
            c.a = a.pos + right(a.dir) * 2.25;
            c.b = b.pos + right(out) * 2.25;
            c.ra = quat_along(a.dir), c.rb = quat_along(out);
            c.length = way_length(c.a, a.dir, c.b, out);
            if (c.length < 600) p.x.curves.push_back(c);
        }
    if (p.x.curves.empty()) return std::nullopt;
    p.sco = save("cruce_" + std::to_string(++simple_), asphalt_mesh(p.x), ways_of(p.x), true);
    return p;
}

std::optional<Place> Things::prefab(const Item& it, const std::unordered_map<u64, Node>& nodes) {
    if (it.nodes.empty() || !nodes.count(it.nodes[0])) return std::nullopt;
    const std::string t = "prefab." + token_text(it.name);
    const auto d = defs_.find(t);
    if (d == defs_.end()) return simple(it, nodes);
    const auto [shape, fresh] = shapes_.try_emplace(t);
    if (fresh) {
        const auto s = files_.read(d->second.ppd);
        if (!s || !read_crossing(*s, shape->second)) shape->second = {};
    }
    Place p;
    p.x = shape->second;
    if (it.origin >= p.x.arms.size()) return simple(it, nodes);
    const Node& n = nodes.at(it.nodes[0]);
    const auto& arm = p.x.arms[it.origin];
    p.rot = n.rot * quat_along(arm.dir).back();
    p.at = n.pos - p.rot.rotate(arm.pos);

    const auto [at, first] = crossings_.try_emplace(t + "|" + token_text(it.variant));
    if (first) {
        const std::string more = ways_of(p.x);
        const std::string pmg = d->second.pmd.empty() ? "" : d->second.pmd.substr(0, d->second.pmd.rfind('.')) + ".pmg";
        bool game = false;
        const bool there = !pmg.empty() && files_.has(pmg, &game);
        const std::string name = safe(t) + "_" + std::to_string(crossings_.size());
        Mesh m;
        V3 lo, hi;
        if (there && !game && read_model(files_, d->second.pmd, 0, m)) at->second = {save(name, std::move(m), more, true), 1};
        else if (!p.x.curves.empty()) at->second = {save(name, asphalt_mesh(p.x), more, true), 2};
        else if (there && read_size(files_, pmg, lo, hi)) at->second = {save(name, box_mesh(lo, hi), "", false), 3};
    }
    p.sco = at->second.first;
    p.kind = at->second.second;
    return p;
}

} // namespace omsi::ets2
