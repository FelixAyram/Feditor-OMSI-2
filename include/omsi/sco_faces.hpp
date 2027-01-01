#pragma once

// Which scenery objects are drawn with both sides of their faces, because their model is turned inside out
// (o3d_faces.hpp). Asked once per .sco - by the worker that reads the object, before it is created - and kept.

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "o3d/o3d_loader.hpp"
#include "omsi/logger.hpp"
#include "omsi/o3d_faces.hpp"
#include "omsi/o3d_prepared_cache.hpp"
#include "omsi/sco_types.hpp"

namespace omsi::sco {

struct ScoFacesKept {
    std::mutex mu;
    std::unordered_map<std::filesystem::path::string_type, bool> turned;
};
inline ScoFacesKept& sco_faces_kept() {
    static ScoFacesKept k;
    return k;
}

// (a model saved again, or another map)
inline void forget_sco_faces() {
    auto& k = sco_faces_kept();
    std::lock_guard<std::mutex> lk(k.mu);
    k.turned.clear();
}

[[nodiscard]] inline o3d::FaceSides measure_sco_faces(const SceneryObject& sco) {
    const auto stem = [](const std::string& name) {
        std::string s = name.substr(name.find_last_of("/\\") + 1);
        s = s.substr(0, s.find_last_of('.'));
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::unordered_set<std::string> clear;
    for (const auto& m : sco.materials)
        if (m.alpha_mode != model_cfg::MatlAlphaMode::opaque) clear.insert(stem(m.diffuse_texture));
    o3d::FaceSidesMeter meter;
    int lod = 0;
    bool any = false;
    for (const auto& mr : sco.meshes) {
        if (!mr.is_o3d) continue;
        if (!any) lod = mr.lod_index;
        any = true;
        if (mr.lod_index != lod) continue; // (the first level: the others are the same building, simpler)
        const auto file = o3d::load_mapped_shared(mr.mesh_file);
        if (!file || !file->valid()) continue;
        const auto& mesh = file->mesh();
        std::vector<o3d::Vertex> at; // (its own copy: a worker may not hold on to the ones kept for the card)
        o3d::prepare_o3d_mesh_vertices_for_gpu(mesh, at);
        const auto tris = o3d::prepare_o3d_triangles(mesh);
        const auto mats = mesh.parse_materials();
        const auto root = o3d::o3d_unity_root_transform(mesh.object_rows());
        const float move[3] = {root.m[3][0], root.m[3][1], root.m[3][2]};
        for (const auto& r : tris.runs)
            meter.add(at.data(), at.size(), tris.indices.data() + r.start, r.count, move,
                      r.material < mats.size() && clear.count(stem(mats[r.material].texture)) != 0);
    }
    return meter.measure();
}

[[nodiscard]] inline bool sco_faces_known(const std::filesystem::path& sco_path) {
    auto& k = sco_faces_kept();
    std::lock_guard<std::mutex> lk(k.mu);
    return k.turned.count(sco_path.native()) != 0;
}

[[nodiscard]] inline bool sco_faces_turned(const SceneryObject& sco, const std::filesystem::path& sco_path) {
    // (roads and what lies on them: seen from above only, and made so)
    if (sco.surface || sco.tree.valid || sco.only_editor_mesh || sco.special != ScoSpecial::None ||
        sco.render_priority == ScoRenderPriority::Presurface || sco.render_priority == ScoRenderPriority::Surface ||
        sco.render_priority == ScoRenderPriority::OnSurface)
        return false;
    auto& k = sco_faces_kept();
    {
        std::lock_guard<std::mutex> lk(k.mu);
        if (const auto it = k.turned.find(sco_path.native()); it != k.turned.end()) return it->second;
    }
    bool turned = false;
    o3d::FaceSides s;
    try {
        s = measure_sco_faces(sco);
        turned = s.turned();
    } catch (...) { // (a file that cannot be read: drawn as any other)
    }
    {
        std::lock_guard<std::mutex> lk(k.mu);
        if (!k.turned.emplace(sco_path.native(), turned).second) return turned; // (said already)
    }
    if (turned) {
        const auto name = (sco_path.parent_path().filename() / sco_path.filename()).u8string();
        const auto part = [&](std::uint32_t n) { return std::to_string(n * 100u / s.through()); };
        log::warn("model inside out: " + std::string(name.begin(), name.end()) + " (" + part(s.bad) + " % of it, " + part(s.mixed) +
                  " % mixed). Drawn with both sides of its faces here; OMSI itself will show it with walls missing: its faces have to be flipped.");
    }
    return turned;
}

} // namespace omsi::sco
