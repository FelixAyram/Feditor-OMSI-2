// A scenery object (.sco) or a vehicle's meshes, as one block of vertices with its parts by material.
#include "engine/scene.hpp"

#include "gfx/common/texture_files.hpp"
#include "o3d/o3d_loader.hpp"
#include "omsi/logger.hpp"
#include "omsi/o3d_prepared_cache.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/x_mesh.hpp"
#include "omsi/crossing_height_deform.hpp"

#include <algorithm>
#include <numeric>

namespace feditor {
namespace cfg = omsi::model_cfg;
namespace {
std::string tex_key(std::string_view s) {
    std::string k(s);
    for (char& c : k) c = c == '\\' ? '/' : (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    const auto cut = k.find_last_of('/');
    return cut == std::string::npos ? k : k.substr(cut + 1);
}
std::string stem(const std::string& k) { return k.substr(0, k.find_last_of('.')); }

// Which [matl] is this slot's: by the picture's name and its turn among the slots with that name; then by the name without
// its ending, when only one slot has it.
const cfg::ModelCfgMaterial* material_of(const std::vector<cfg::ModelCfgMaterial>& mats, const std::vector<std::string>& slots, std::size_t slot) {
    int turn = 0, same_stem = 0;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (i < slot && slots[i] == slots[slot]) ++turn;
        if (stem(slots[i]) == stem(slots[slot])) ++same_stem;
    }
    const cfg::ModelCfgMaterial *by_stem = nullptr, *no_name = nullptr;
    for (const auto& m : mats) {
        if (m.is_matl_change) continue;
        const auto k = tex_key(m.diffuse_texture);
        const int id = m.mat_id < 0 ? 0 : m.mat_id;
        if (k.empty() || k.find("xxxxxxxxxx") != std::string::npos) {
            if (m.mat_id == static_cast<int>(slot) || m.mat_id == turn) no_name = &m;
            continue;
        }
        if (k == slots[slot] && id == turn) return &m;
        if (!by_stem && !slots[slot].empty() && stem(k) == stem(slots[slot]) && (id == turn || same_stem == 1)) by_stem = &m;
    }
    return by_stem ? by_stem : no_name;
}
} // namespace

Texture* ModelMaker::picture(const fs::path& mesh, const fs::path& owner, const std::string& name, bool alpha) {
    if (name.empty()) return nullptr;
    const std::string key = tex_key(name) + (alpha ? "|a" : "|o") + "|" + omsi::path_utf8(mesh.parent_path());
    if (const auto it = found.find(key); it != found.end()) return it->second;
    if (const auto it = paint.find(tex_key(name)); it != paint.end()) return found[key] = tex.get(it->second, alpha);
    const auto file = omsi::gfx::dx12::resolve_object_texture(mesh, owner, name);
    return found[key] = file ? tex.get(*file, alpha) : nullptr;
}

bool ModelMaker::add(const fs::path& file, const fs::path& owner, const std::vector<cfg::ModelCfgMaterial>& mats, int lod, int mesh_no, const V3& offset,
                     const std::vector<omsi::o3d::Vertex>* other, const std::vector<std::string>* defaults) {
    const auto push = [&](const omsi::o3d::Vertex& v, const V3& move) {
        m.mesh.v.push_back({{v.position[0] + move.x, v.position[1] + move.y, v.position[2] + move.z}, {v.uv[0], v.uv[1]}, {n8(v.normal[0]), n8(v.normal[1]), n8(v.normal[2]), 0}});
    };
    const auto look = [&](Part& p, const cfg::ModelCfgMaterial* mat, const std::string& name) {
        if (mat) {
            p.alpha = static_cast<std::uint8_t>(mat->alpha_mode);
            if (mat->transmap_texture && !p.alpha) p.alpha = 2;
            if (mat->use_text_texture) p.text = static_cast<std::int16_t>(text_base + *mat->use_text_texture), p.alpha = 2;
        }
        std::string use = name;
        if (use.empty() && mat) use = mat->diffuse_texture;
        p.tex = picture(file, owner, use, p.alpha != 0);
        if (!p.tex && defaults && !defaults->empty()) p.tex = picture(file, owner, defaults->front(), p.alpha != 0);
    };
    auto ext = omsi::path_utf8(file.extension());
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == ".x") {
        const auto x = omsi::xfile::load_x_file(file);
        if (!x) return false;
        std::vector<std::string> slots;
        for (const auto& p : x->parts) slots.push_back(tex_key(p.texture_filename));
        for (std::size_t k = 0; k < x->parts.size(); ++k) {
            const auto& q = x->parts[k];
            Part p;
            look(p, material_of(mats, slots, k), q.texture_filename);
            if (!p.tex && q.has_diffuse) std::copy_n(q.diffuse_rgba, 3, p.color);
            p.glow = q.emissive_rgb[0] + q.emissive_rgb[1] + q.emissive_rgb[2] > 1.5f;
            p.lod = static_cast<std::uint8_t>(lod), p.mesh = static_cast<std::int16_t>(mesh_no);
            const auto base = static_cast<std::uint32_t>(m.mesh.v.size());
            for (const auto& v : q.vertices) push(v, offset);
            p.first = static_cast<std::uint32_t>(m.mesh.i.size()), p.count = static_cast<std::uint32_t>(q.indices.size() / 3 * 3);
            for (std::uint32_t i = 0; i < p.count; ++i) m.mesh.i.push_back(base + (q.indices[i] < q.vertices.size() ? q.indices[i] : 0));
            m.parts.push_back(p);
        }
        return !x->parts.empty();
    }
    std::optional<omsi::o3d::MappedO3D> o;
    try {
        o = omsi::o3d::load_mapped(file);
    } catch (const std::exception&) { // (a file cut short)
    }
    if (!o || !o->valid()) return false;
    const auto& nm = o->mesh();
    std::vector<omsi::o3d::Vertex> v;
    if (other) v = *other;
    else omsi::o3d::prepare_o3d_mesh_vertices_for_gpu(nm, v);
    const auto tris = omsi::o3d::prepare_o3d_triangles(nm);
    const auto materials = nm.parse_materials();
    if (vehicle && materials.empty()) return true;
    std::vector<std::string> slots;
    for (const auto& q : materials) slots.push_back(tex_key(q.texture));
    const auto root = omsi::o3d::o3d_unity_root_transform(nm.object_rows());
    const V3 at = vehicle ? offset : offset + V3{root.m[3][0], root.m[3][1], root.m[3][2]};
    const auto base = static_cast<std::uint32_t>(m.mesh.v.size());
    m.mesh.v.reserve(m.mesh.v.size() + v.size());
    for (const auto& q : v) push(q, at);
    for (const auto& r : tris.runs) {
        Part p;
        const bool named = r.material < materials.size();
        look(p, named ? material_of(mats, slots, r.material) : nullptr, named ? materials[r.material].texture : std::string());
        if (named && !p.tex)
            for (int c = 0; c < 3; ++c) p.color[c] = std::clamp(materials[r.material].fixed.diffuse[c], 0.f, 1.f);
        if (named && materials[r.material].fixed.emission[0] > 0.7f) p.glow = true;
        p.lod = static_cast<std::uint8_t>(lod), p.mesh = static_cast<std::int16_t>(mesh_no);
        p.first = static_cast<std::uint32_t>(m.mesh.i.size());
        for (std::uint32_t i = 0; i < r.count; ++i) {
            const auto q = tris.indices[r.start + i];
            m.mesh.i.push_back(base + (q < v.size() ? q : 0));
        }
        p.count = r.count;
        if (p.count) m.parts.push_back(p);
    }
    return true;
}

void ModelMaker::finish() {
    V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (const auto& v : m.mesh.v) {
        if (!std::isfinite(v.p[0] + v.p[1] + v.p[2])) continue;
        lo = {std::min(lo.x, v.p[0]), std::min(lo.y, v.p[1]), std::min(lo.z, v.p[2])};
        hi = {std::max(hi.x, v.p[0]), std::max(hi.y, v.p[1]), std::max(hi.z, v.p[2])};
    }
    if (m.mesh.v.empty()) lo = hi = {};
    m.box_lo[0] = lo.x, m.box_lo[1] = lo.y, m.box_lo[2] = lo.z, m.box_hi[0] = hi.x, m.box_hi[1] = hi.y, m.box_hi[2] = hi.z;
    m.centre = (lo + hi) * 0.5f;
    m.radius = std::max(0.05f, (hi - lo).len() * 0.5f);
    // one draw for all the parts with the same look
    const auto look = [](const Part& p) { return std::tie(p.lod, p.mesh, p.alpha, p.tex, p.two_sided, p.glow, p.text, p.color[0], p.color[1], p.color[2]); };
    std::stable_sort(m.parts.begin(), m.parts.end(), [&](const Part& a, const Part& b) { return look(a) < look(b); });
    std::vector<std::uint32_t> idx;
    idx.reserve(m.mesh.i.size());
    std::vector<Part> parts;
    for (const auto& p : m.parts) {
        if (parts.empty() || look(parts.back()) != look(p)) {
            parts.push_back(p);
            parts.back().first = static_cast<std::uint32_t>(idx.size()), parts.back().count = 0;
        }
        idx.insert(idx.end(), m.mesh.i.begin() + p.first, m.mesh.i.begin() + p.first + p.count);
        parts.back().count += p.count;
    }
    m.parts = std::move(parts), m.mesh.i = std::move(idx);
    m.wide = m.mesh.v.size() > 65535;
    m.bytes = m.mesh.v.size() * sizeof(Vtx) + m.mesh.i.size() * (m.wide ? 4 : 2);
}

std::shared_ptr<Model> Scene::make_model(const fs::path& path, const std::string& key) {
    const auto* sco = omsi::sco::load_sco(path);
    if (!sco) return nullptr;
    auto out = std::make_shared<Model>();
    out->key = key;
    using P = omsi::sco::ScoRenderPriority;
    out->layer = sco->render_priority == P::Presurface ? Layer::ground : sco->render_priority == P::Surface || sco->render_priority == P::OnSurface || sco->surface ? Layer::road : Layer::normal;
    out->helper = sco->only_editor_mesh || sco->special == omsi::sco::ScoSpecial::EntryPoint || sco->special == omsi::sco::ScoSpecial::Carpark || sco->special == omsi::sco::ScoSpecial::HelpArrow;
    out->lods.clear();
    std::map<int, int> level; // the .sco's own numbers -> 0, 1...
    ModelMaker mk{tex_, *out, {}};
    std::vector<std::string> defaults;
    for (const auto& t : sco->ctc_textures) defaults.push_back(t.second);
    for (std::size_t i = 0; i < sco->meshes.size(); ++i) {
        const auto& ref = sco->meshes[i];
        const auto it = level.try_emplace(ref.lod_index, static_cast<int>(level.size()));
        if (it.second) out->lods.push_back(ref.lod_screensize);
        const auto st = stem(tex_key(omsi::path_utf8(ref.mesh_file)));
        if (st == "empty" || st == "empty_lod") continue;
        std::vector<cfg::ModelCfgMaterial> mats;
        for (const auto& q : sco->materials)
            if (q.mesh_index < 0 || q.mesh_index == static_cast<int>(i)) mats.push_back(q);
        std::optional<std::vector<omsi::o3d::Vertex>> bent;
        if (ref.is_o3d && omsi::sco::should_deform_crossing_mesh(*sco, ref.mesh_file))
            if (const auto base = omsi::sco::load_crossing_height_base(omsi::sco::resolve_sco_o3d(path.parent_path(), sco->crossing_height_deformation_mesh)))
                if (const auto o = omsi::o3d::load_mapped(ref.mesh_file); o && o->valid()) bent = omsi::sco::deform_o3d_for_crossing(o->mesh(), *base);
        fs::path file = ref.mesh_file;
        if (!fs::exists(file) && file.has_parent_path()) // (a .x is looked for in the model folder too)
            for (const auto& other : {path.parent_path() / "model" / file.filename(), path.parent_path() / file.filename()})
                if (fs::exists(other)) {
                    file = other;
                    break;
                }
        if (!mk.add(file, path, mats, it.first->second, static_cast<int>(i), {}, bent ? &*bent : nullptr, sco->ctc.empty() ? nullptr : &defaults))
            omsi::log::warn("mesh not readable: " + omsi::path_utf8(ref.mesh_file) + " of " + omsi::path_utf8(path));
    }
    if (out->lods.empty()) out->lods.push_back(0.f);
    for (auto& p : out->parts) p.mesh = -1; // (an object is drawn whole)
    if (sco->surface || (!sco->paths.empty() && out->layer != Layer::normal) || sco->has_path)
        for (const auto& p : out->parts)
            for (std::uint32_t i = p.first; p.lod == 0 && i < p.first + p.count; ++i) {
                const auto& v = out->mesh.v[out->mesh.i[i]];
                out->walk.insert(out->walk.end(), {v.p[0], v.p[1], v.p[2]});
            }
    mk.finish();
    return out;
}

std::shared_ptr<Model> Scene::model(const fs::path& sco) {
    std::string key = omsi::path_utf8(sco.lexically_normal());
    for (char& c : key)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    {
        std::lock_guard lk(model_mu_);
        if (const auto it = models_.find(key); it != models_.end()) return it->second;
    }
    auto m = make_model(sco, key);
    std::lock_guard lk(model_mu_);
    return models_.try_emplace(key, std::move(m)).first->second; // (two threads at once: the first one's stays)
}

std::shared_ptr<Model> Scene::tree(const fs::path& sco, const std::string& picture) {
    const auto file = omsi::gfx::dx12::resolve_texture_path(sco, picture, omsi_);
    if (!file) return nullptr;
    const std::string key = "tree|" + omsi::path_utf8(*file);
    std::lock_guard lk(model_mu_);
    auto& m = models_[key];
    if (!m) { // two upright pictures crossed, 1 m wide and high
        m = std::make_shared<Model>();
        m->key = key;
        for (int k = 0; k < 2; ++k) {
            const auto base = static_cast<std::uint32_t>(m->mesh.v.size());
            for (const auto& c : {std::pair{0.5f, 0.f}, {-0.5f, 0.f}, {-0.5f, 1.f}, {0.5f, 1.f}})
                m->mesh.v.push_back({{k ? 0.f : c.first, k ? c.first : 0.f, c.second}, {c.first + 0.5f, 1.f - c.second}, {0, 0, 127, 0}});
            for (const std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m->mesh.i.push_back(base + i);
        }
        Part p;
        p.count = 12, p.alpha = 1, p.two_sided = true, p.tex = tex_.get(*file, true);
        m->parts.push_back(p);
        ModelMaker{tex_, *m, {}}.finish();
    }
    return m;
}
} // namespace feditor
