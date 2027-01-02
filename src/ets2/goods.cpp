#include "ets2/goods.hpp"

#include "ets2/picture.hpp"
#include "omsi/locked_size.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {
namespace fs = std::filesystem;
namespace {

const char* const kNoWrite = "No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.";

bool ours(const std::string& sco) { // in a folder or file Feditor made
    const std::string p = lower(sco);
    for (std::size_t i = 0; i < p.size(); ++i)
        if (!i || p[i - 1] == '\\' || p[i - 1] == '/')
            if (p.compare(i, 7, "feditor") == 0 || p.compare(i, 3, "f4_") == 0) return true;
    return false;
}

Mesh tree_mesh(double h, double wide, bool needles) {
    Mesh m;
    m.mats.push_back({"#tronco", false, {1, 1, 1}});
    m.mats.push_back({"#hojas", false, {1, 1, 1}});
    constexpr int n = 7;
    const auto ring = [&](double r, double y) {
        const u32 b = static_cast<u32>(m.points.size());
        for (int i = 0; i <= n; ++i) {
            const double a = 2 * kPi * i / n;
            Mesh::Point p;
            p.p[0] = static_cast<float>(r * std::cos(a)), p.p[1] = static_cast<float>(y), p.p[2] = static_cast<float>(r * std::sin(a));
            p.n[0] = static_cast<float>(std::cos(a) * 0.8), p.n[1] = 0.6f, p.n[2] = static_cast<float>(std::sin(a) * 0.8);
            p.uv[0] = static_cast<float>(i) / n * 2, p.uv[1] = static_cast<float>(-y / 3);
            m.points.push_back(p);
        }
        return b;
    };
    const auto wall = [&](u32 low, u32 top, int mat) { // clockwise from outside
        for (u32 i = 0; i < n; ++i) {
            m.faces.push_back({low + i, low + i + 1, top + i, mat});
            m.faces.push_back({low + i + 1, top + i + 1, top + i, mat});
        }
    };
    const double r = h * wide / 2, trunk = h * (needles ? 0.12 : 0.3);
    wall(ring(h * 0.025 + 0.04, 0), ring(h * 0.02 + 0.04, trunk), 0);
    if (needles) {
        wall(ring(r, trunk), ring(0.02, h), 1);
    } else {
        wall(ring(r * 0.35, trunk), ring(r, h * 0.55), 1);
        wall(ring(r, h * 0.55), ring(r * 0.75, h * 0.85), 1);
        wall(ring(r * 0.75, h * 0.85), ring(0.02, h), 1);
    }
    m.measure();
    return m;
}

// A model that is locked is not opened. How big it is: what its .sco says, its collision where that is open, or by its name.
void size_of_locked(const om::Sco& s, const std::string& path, V3& lo, V3& hi) {
    if (s.boxed && s.box.x > 0.01 && s.box.y > 0.01 && s.box.z > 0.01 && s.box.x < 500 && s.box.y < 500 && s.box.z < 300) {
        const V3 c{s.box_at.x, s.box_at.z, -s.box_at.y}, r{s.box.x / 2, s.box.z / 2, s.box.y / 2};
        lo = c - r, hi = c + r;
        return;
    }
    Mesh m;
    bool locked = false;
    for (const auto& f : s.solid) {
        Mesh q;
        if (read_o3d(f, q, locked)) m.points.insert(m.points.end(), q.points.begin(), q.points.end());
    }
    if (!m.points.empty()) {
        m.measure();
        lo = m.lo, hi = m.hi;
        return;
    }
    const auto q = size_by_name(lower(path));
    lo = {-q[0] / 2, 0, -q[1] / 2}, hi = {q[0] / 2, q[2], q[1] / 2};
}

} // namespace

Goods::Goods(Job& j, const fs::path& root, const fs::path& dir, const std::string& map, bool others) : job_(j), root_(root), dir_(dir), map_(map), others_(others) {}

std::string Goods::next_name(char kind) { // unique in the game: the map's name, a letter and a number
    static const char* const k = "0123456789abcdefghijklmnopqrstuvwxyz";
    std::string n;
    for (int v = n_++; v || n.empty(); v /= 36) n.insert(n.begin(), k[v % 36]);
    return map_.substr(0, 12 - std::min<std::size_t>(n.size() + 1, 11)) + kind + n;
}

std::string Goods::texture(const fs::path& o3d, const std::string& name, bool& alpha) {
    std::string stem, tga;
    const bool plain = name.empty() || name[0] == '#';
    const std::string key = plain ? name : path_utf8(o3d.parent_path()) + "|" + lower(name) + (alpha ? "|a" : "");
    const auto [it, fresh] = pictures_.try_emplace(key);
    if (!fresh) return it->second;
    Image img;
    if (!plain) {
        const fs::path at = o3d.parent_path(), up = at.parent_path();
        fs::path f;
        for (const auto& [d, r] : {std::pair<fs::path, const char*>{up, "texture/"}, {at, "texture/"}, {at, ""}, {up, ""}, {root_, "texture/"}}) {
            f = om::find_file(d, r + name);
            if (f.empty() && name.rfind('.') != std::string::npos) f = om::find_file(d, r + name.substr(0, name.rfind('.')) + ".dds"); // (OMSI takes it first)
            if (!f.empty()) break;
        }
        std::string b;
        if (f.empty() || !read_disk(f, b) || !read_image(b, img)) {
            job_.skip("Texturas que no se pudieron leer", "Faltan, o están guardadas de una forma que Feditor no abre: queda un color liso.");
            return it->second = texture(o3d, "", alpha = false);
        }
        img = fit_image(img);
    } else {
        int c[3] = {name == "#hojas" ? 58 : name == "#tronco" ? 92 : name == "#asfalto" ? 72 : 164, name == "#hojas" ? 92 : name == "#tronco" ? 74 : name == "#asfalto" ? 72 : 162, name == "#hojas" ? 44 : name == "#tronco" ? 56 : name == "#asfalto" ? 74 : 152};
        if (name == "#parada") c[0] = 24, c[1] = 88, c[2] = 176;
        img.w = img.h = 32;
        u32 r = 99;
        for (int i = 0; i < 32 * 32; ++i) {
            r = r * 1664525u + 1013904223u;
            for (const int v : c) img.rgba.push_back(static_cast<u8>(v + static_cast<int>(r >> 28)));
            img.rgba.push_back(255);
        }
    }
    stem = "t" + std::to_string(pictures_.size());
    wrote_ = true;
    const fs::path to = dir_ / "model" / map_ / stem;
    if (!write_disk(fs::path(to).concat(".tga"), write_tga(img, alpha)) || !write_disk(fs::path(to).concat(".tobj"), "map\t2d\t" + stem + ".tga\naddr\n\trepeat\n\trepeat\n")) throw std::runtime_error(kNoWrite);
    return it->second = "/model/" + map_ + "/" + stem;
}

void Goods::save(const std::string& name, Mesh m, Solid solid) {
    for (auto& q : m.mats) {
        if (q.texture == "feditor_gris.bmp") q.texture.clear();
        if (q.texture == "feditor_asfalto.bmp") q.texture = "#asfalto";
        if (q.texture.empty() || q.texture[0] != '/') q.texture = texture({}, q.texture, q.alpha);
    }
    wrote_ = true;
    if (!write_mid(dir_ / "model" / map_ / name, m, solid)) throw std::runtime_error(kNoWrite);
}

Good& Goods::object(const std::string& path) {
    const auto [it, fresh] = made_.try_emplace(lower(path));
    Good& g = it->second;
    if (!fresh) return g;
    const fs::path file = om::find_file(root_, path);
    if (file.empty() || !om::read_sco(file, g.sco)) {
        g.missing = true;
        return g;
    }
    if (!g.sco.tree.empty()) { // (before the rest: what its .sco shows is a helper for the editor only)
        g.kind = Good::Tree;
        return g;
    }
    if (g.sco.stop || g.sco.editor_only) return g;
    bool locked = false;
    for (const auto& f : g.sco.meshes) {
        Mesh m;
        if (!read_o3d(f, m, locked)) continue;
        const u32 base = static_cast<u32>(g.mesh.points.size());
        const int mats = static_cast<int>(g.mesh.mats.size());
        g.mesh.points.insert(g.mesh.points.end(), m.points.begin(), m.points.end());
        for (auto& q : m.mats) {
            q.alpha = std::find(g.sco.clear.begin(), g.sco.clear.end(), lower(q.texture)) != g.sco.clear.end();
            if (others_ || ours(path)) q.texture = texture(f, q.texture, q.alpha);
        }
        g.mesh.mats.insert(g.mesh.mats.end(), m.mats.begin(), m.mats.end());
        for (const auto& t : m.faces) g.mesh.faces.push_back({base + t.a, base + t.b, base + t.c, mats + t.mat});
    }
    if (locked) { // nothing of it goes along
        job_.skip("Modelos cifrados", "Están protegidos por su autor: no se abren.");
        g.locked = true;
        g.mesh = {};
        size_of_locked(g.sco, path, g.lo, g.hi);
    } else {
        g.mesh.measure();
        g.lo = g.mesh.lo, g.hi = g.mesh.hi;
    }
    const bool cars = std::any_of(g.sco.paths.begin(), g.sco.paths.end(), [](const auto& p) { return p.type == 0; });
    g.floor = g.sco.surface || cars;
    g.copied = !g.mesh.faces.empty() && (others_ || ours(path));
    if (cars) {
        g.kind = Good::Crossing;
        return g;
    }
    if (g.mesh.faces.empty() && !g.locked) return g;
    const std::string name = next_name('m');
    g.kind = Good::Model;
    g.token = ets2::token(name);
    save(name, g.copied ? g.mesh : box_mesh(g.lo, g.hi), g.floor ? Solid::Floor : Solid::Box);
    if (g.floor && g.locked) g.mesh = box_mesh(g.lo, g.hi);
    if (!g.floor) g.mesh = {};
    models_.push_back(name);
    return g;
}

u64 Goods::stop() {
    if (stop_) return stop_;
    Mesh m = box_mesh({-0.04, 0, -0.04}, {0.04, 2.7, 0.04});
    const Mesh plate = box_mesh({-0.25, 2.1, -0.06}, {0.25, 2.7, 0.06});
    const u32 base = static_cast<u32>(m.points.size());
    m.points.insert(m.points.end(), plate.points.begin(), plate.points.end());
    for (const auto& f : plate.faces) m.faces.push_back({base + f.a, base + f.b, base + f.c, 1});
    m.mats.push_back({"#parada", false, {1, 1, 1}});
    m.measure();
    const std::string name = next_name('p');
    save(name, std::move(m), Solid::No);
    models_.push_back(name);
    return stop_ = ets2::token(name);
}

u64 Goods::tree(double height, double aspect, bool needles) {
    const double h = std::clamp(std::round(height), 1.0, 45.0), a = std::clamp(std::round(aspect * 5) / 5, 0.2, 1.4);
    const auto [it, fresh] = trees_.try_emplace(std::to_string(h) + "|" + std::to_string(a) + (needles ? "|n" : ""));
    if (fresh) {
        const std::string name = next_name('a');
        save(name, tree_mesh(h, a, needles), Solid::No);
        models_.push_back(name);
        it->second = ets2::token(name);
    }
    return it->second;
}

u64 Goods::floor(Good& g) {
    Mesh m = g.mesh;
    if (!g.copied) { // asphalt along its ways
        ets2::Crossing x;
        for (const auto& p : g.sco.paths) {
            if (p.type != 0 || !(p.length > 0.1)) continue;
            const om::Spline l = p.line();
            const int n = std::max(1, static_cast<int>(std::ceil(p.length / 5)));
            for (int i = 0; i < n; ++i) {
                ets2::Crossing::Curve c;
                const double s0 = p.length * i / n, s1 = p.length * (i + 1) / n;
                const auto at = [&](double s) { const V3 v = l.at(s); return V3{v.x, v.z, -v.y}; };
                const auto way = [&](double s) { const double h = l.heading_at(s) * kPi / 180; return quat_along({std::sin(h), l.slope_at(s), -std::cos(h)}); };
                c.a = at(s0), c.b = at(s1), c.ra = way(s0), c.rb = way(s1), c.length = s1 - s0;
                x.curves.push_back(c);
            }
        }
        m = asphalt_mesh(x);
    }
    if (m.faces.empty()) return 0;
    m.measure();
    g.lo = m.lo, g.hi = m.hi, g.mesh = m;
    const std::string name = next_name('m');
    save(name, std::move(m), Solid::Floor);
    models_.push_back(name);
    return ets2::token(name);
}

u64 Goods::crossing(const ets2::Crossing& x, const Mesh* own) {
    const std::string name = next_name('c');
    Mesh m = own ? *own : asphalt_mesh(x);
    save(name, std::move(m), Solid::Floor);
    if (!write_crossing(dir_ / "model" / map_ / name, x)) throw std::runtime_error(kNoWrite);
    prefabs_.push_back(name);
    return ets2::token(name);
}

std::string Goods::models_sii() const {
    std::string o = "SiiNunit\n{\n";
    for (const auto& n : models_) o += "model_def : model." + n + "\n{\n\tmodel_desc: \"/model/" + map_ + "/" + n + ".pmd\"\n\tcategory: \"" + map_ + "\"\n}\n\n";
    return o + "}\n";
}
std::string Goods::prefabs_sii() const {
    std::string o = "SiiNunit\n{\n";
    for (const auto& n : prefabs_) o += "prefab_model : prefab." + n + "\n{\n\tmodel_desc: \"/model/" + map_ + "/" + n + ".pmd\"\n\tprefab_desc: \"/model/" + map_ + "/" + n + ".ppd\"\n\tcategory: \"" + map_ + "\"\n}\n\n";
    return o + "}\n";
}

} // namespace omsi::ets2
