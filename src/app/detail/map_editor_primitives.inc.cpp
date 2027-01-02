const map::MapObjectInst* find_object(const world::World& world, std::int32_t object_id) {
    for (const auto& tile : world.tiles()) {
        for (const auto& obj : tile.objects) {
            if (obj.id == object_id) return &obj;
        }
    }
    return nullptr;
}

// Which [mesh] a file name stands for (the first of that name) and which [matl] are each one's: looked up mesh by mesh,
// an object of hundreds of meshes compared every name with every other (40-80 ms of a frame for one object).
struct ScoMatlIndex {
    std::unordered_map<std::wstring, int> first;
    std::vector<std::vector<std::uint32_t>> of_mesh; // (in the file's order, those of no known mesh with every one)
    explicit ScoMatlIndex(const sco::SceneryObject& sco) : of_mesh(sco.meshes.size()) {
        for (std::size_t i = 0; i < sco.meshes.size(); ++i)
            first.try_emplace(sco.meshes[i].mesh_file.filename().native(), static_cast<int>(i));
        for (std::uint32_t k = 0; k < sco.materials.size(); ++k) {
            const int m = sco.materials[k].mesh_index;
            if (m < 0)
                for (auto& v : of_mesh) v.push_back(k);
            else if (static_cast<std::size_t>(m) < of_mesh.size())
                of_mesh[static_cast<std::size_t>(m)].push_back(k);
        }
    }
};

model_cfg::ModelCfgMeshEntry sco_matl_cfg(const sco::SceneryObject& sco, const std::filesystem::path& mesh,
                                          const ScoMatlIndex* index = nullptr) {
    model_cfg::ModelCfgMeshEntry entry{};
    entry.mesh_file = omsi::path_utf8(mesh.filename());
    entry.on_surface = sco.render_priority == sco::ScoRenderPriority::OnSurface;
    entry.presurface = sco.render_priority == sco::ScoRenderPriority::Presurface;
    int mesh_i = -1;
    const auto want = mesh.filename();
    if (index) {
        if (const auto it = index->first.find(want.native()); it != index->first.end()) mesh_i = it->second;
    }
    for (std::size_t i = 0; !index && i < sco.meshes.size(); ++i) {
        if (sco.meshes[i].mesh_file.filename() == want) {
            mesh_i = static_cast<int>(i);
            break;
        }
    }
    if (index && mesh_i >= 0) {
        const auto& own = index->of_mesh[static_cast<std::size_t>(mesh_i)];
        entry.materials.reserve(own.size());
        for (const std::uint32_t k : own) entry.materials.push_back(sco.materials[k]);
    } else {
        for (const auto& m : sco.materials) {
            if (mesh_i >= 0 && m.mesh_index >= 0 && m.mesh_index != mesh_i) continue;
            entry.materials.push_back(m);
        }
    }
    if (!sco.ctc.empty())
        for (const auto& t : sco.ctc_textures) entry.ctc_defaults.push_back(t.second);
    return entry;
}

struct XPartBind {
    int text_texture_index = -1;
    std::uint8_t alpha_mode = 0;
    const model_cfg::ModelCfgMaterial* mat = nullptr; // (in the .sco's own list)
    const model_cfg::ModelCfgMaterial* light = nullptr; // (the one with its [matl_lightmap]: also that of a [matl_change])
};

std::string x_part_tex_key(std::string_view name) {
    std::string k(name);
    for (char& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return k;
}

// Bind SCO [matl] to one .x Mesh by texture filename + occurrence ([matl] line 2).
// Skip [matl_change]. Never apply another part's texture or texttexture.
XPartBind bind_x_part(const sco::SceneryObject& sco, int mesh_idx, const std::vector<xfile::XMesh>& parts,
                      std::size_t part_i) {
    XPartBind out{};
    if (part_i >= parts.size()) return out;
    const auto key = x_part_tex_key(parts[part_i].texture_filename);
    int occ = 0;
    if (!key.empty()) {
        for (std::size_t i = 0; i < part_i; ++i) {
            if (x_part_tex_key(parts[i].texture_filename) == key) ++occ;
        }
    }
    const model_cfg::ModelCfgMaterial* exact = nullptr;
    for (const auto& m : sco.materials) {
        if (mesh_idx >= 0 && m.mesh_index >= 0 && m.mesh_index != mesh_idx) continue;
        if (key.empty() || m.texture_key != key) continue;
        if (!out.light && m.lightmap_texture && (std::max)(m.mat_id, 0) == occ) out.light = &m;
        if (m.is_matl_change || exact) continue;
        if (m.mat_id == occ) {
            exact = &m;
        }
    }
    if (!exact) {
        if (sco.only_editor_mesh) out.alpha_mode = 1;
        return out;
    }
    out.alpha_mode = static_cast<std::uint8_t>(exact->alpha_mode);
    out.mat = exact;
    if (exact->use_text_texture) out.text_texture_index = *exact->use_text_texture;
    return out;
}

float dist_point_ray(float px, float py, float pz, const f4f23ma::f4& o, const f4f23ma::f4& d) {
    const float vx = px - o.x, vy = py - o.y, vz = pz - o.z;
    const float t = vx * d.x + vy * d.y + vz * d.z;
    const float cx = o.x + d.x * t - px;
    const float cy = o.y + d.y * t - py;
    const float cz = o.z + d.z * t - pz;
    return std::sqrt(cx * cx + cy * cy + cz * cz);
}
