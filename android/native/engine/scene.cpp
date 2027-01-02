#include "engine/scene.hpp"

#include "editor/editor_ground.hpp"
#include "editor/terrain_polycut.hpp"
#include "gfx/common/texture_files.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_attachment.hpp"
#include "omsi/path_utf8.hpp"
#include "editor/terrain_restamp.hpp"

#include <algorithm>
#include <set>
#include <unordered_map>

namespace feditor {
namespace ed = omsi::editor;
namespace osco = omsi::sco;
namespace ospl = omsi::spline;
constexpr int k_dim = ed::kTerrainDim;

std::vector<float> flat_heights(float z) { return std::vector<float>(static_cast<std::size_t>(k_dim * k_dim), z); }

namespace {
fs::path ground_picture(const fs::path& omsi, const fs::path& map, const fs::path& rel) {
    if (rel.empty()) return {};
    for (const auto& dir : {omsi, map}) {
        const auto p = rel.is_absolute() ? rel : dir / rel;
        if (fs::exists(p)) return p;
        auto dds = p;
        dds.replace_extension(".dds");
        if (fs::exists(dds)) return dds;
    }
    return {};
}
} // namespace

bool Scene::open(const fs::path& cfg, std::string& error) {
    auto g = om::load_global_map(cfg);
    if (!g) return error = "global.cfg", false;
    global_ = std::move(*g);
    layout_ = om::build_map_tile_layout(global_);
    index_.clear();
    for (std::size_t i = 0; i < global_.tiles.size(); ++i) index_[{global_.tiles[i].grid_x, global_.tiles[i].grid_y}] = i;
    if (index_.empty()) return error = "no tiles", false;
    if (!global_.ground_textures.empty()) {
        const auto& t = global_.ground_textures.front();
        ospl::set_terrain_mapping_ground(ground_picture(omsi_, global_.root, t.diffuse), t.main_rep > 1 ? 300.f / static_cast<float>(t.main_rep) : t.scale);
    }
    return true;
}
std::vector<TileKey> Scene::tiles() const {
    std::vector<TileKey> v;
    for (const auto& [k, i] : index_) v.push_back(k);
    return v;
}
bool Scene::has(TileKey k) const { return index_.count(k) != 0; }
fs::path Scene::file_of(TileKey k) const {
    const auto it = index_.find(k);
    return it == index_.end() ? fs::path() : global_.tiles[it->second].tile_path;
}
void Scene::corner(TileKey k, float& x, float& y, float& size) const {
    const auto r = om::grid_tile_rect_at(global_, layout_, k.x, k.y);
    if (r.resolved) x = r.origin_x, y = r.origin_y, size = r.width_m;
    else {
        const auto o = om::tile_origin_xy(layout_, k.x, k.y);
        x = o.first, y = o.second, size = om::kStandardTileMeters;
    }
}
TileKey Scene::tile_at(float x, float y) const {
    const auto c = om::grid_cell_at_world_xy(global_, layout_, x, y);
    return {c.grid_x, c.grid_y};
}

std::shared_ptr<const om::MapTileData> Scene::data(TileKey k) {
    const auto file = file_of(k);
    if (file.empty()) return nullptr;
    {
        std::lock_guard lk(mu_);
        if (const auto& q = kept_[k].data) return q;
    }
    std::lock_guard one(parse_mu_); // (neighbours are asked for by several threads: read once)
    {
        std::lock_guard lk(mu_);
        if (const auto& q = kept_[k].data) return q;
    }
    auto t = om::load_map_tile(file, omsi_);
    om::invalidate_map_tile_cache(file); // (kept here; a second copy of every tile would fill the phone)
    auto d = std::make_shared<om::MapTileData>(t ? std::move(*t) : om::MapTileData{});
    d->grid_x = k.x, d->grid_y = k.y;
    if (d->path.empty()) d->path = file;
    om::fit_tile_to_grid(*d, global_);
    std::lock_guard lk(mu_);
    return kept_[k].data = d;
}
V3 Scene::entry(std::size_t i) const {
    const auto& p = global_.entrypoints[i].position;
    return {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
}
std::shared_ptr<const om::MapTileData> Scene::peek(TileKey k) {
    const auto file = file_of(k);
    if (file.empty()) return nullptr;
    {
        std::lock_guard lk(mu_);
        if (const auto it = kept_.find(k); it != kept_.end() && it->second.data) return it->second.data;
    }
    std::lock_guard one(parse_mu_);
    auto t = om::load_map_tile(file, omsi_);
    om::invalidate_map_tile_cache(file);
    auto d = std::make_shared<om::MapTileData>(t ? std::move(*t) : om::MapTileData{});
    d->grid_x = k.x, d->grid_y = k.y;
    om::fit_tile_to_grid(*d, global_);
    return d;
}
std::shared_ptr<const std::vector<float>> Scene::heights(TileKey k) {
    const auto file = file_of(k);
    if (file.empty()) return nullptr;
    {
        std::lock_guard lk(mu_);
        if (const auto& q = kept_[k].heights) return q;
    }
    auto h = ed::load_terrain_heights(file);
    if (!h || h->size() < static_cast<std::size_t>(k_dim * k_dim)) h = flat_heights(0.f);
    auto d = std::make_shared<std::vector<float>>(std::move(*h));
    std::lock_guard lk(mu_);
    auto& q = kept_[k].heights;
    return q ? q : q = d;
}
void Scene::set_data(TileKey k, std::shared_ptr<const om::MapTileData> d) {
    std::lock_guard lk(mu_);
    auto& q = kept_[k];
    q.data = std::move(d), q.edited = true, ++q.version;
}
void Scene::set_heights(TileKey k, std::shared_ptr<const std::vector<float>> h) {
    std::lock_guard lk(mu_);
    auto& q = kept_[k];
    q.heights = std::move(h), q.edited = true, ++q.version;
}
void Scene::keep_drawn(TileKey k, std::shared_ptr<const std::vector<float>> h) {
    std::lock_guard lk(mu_);
    kept_[k].drawn = std::move(h);
}
std::uint32_t Scene::version(TileKey k) {
    std::lock_guard lk(mu_);
    return kept_[k].version;
}
void Scene::touch(TileKey k) {
    std::lock_guard lk(mu_);
    ++kept_[k].version;
}
void Scene::forget_far(const std::vector<TileKey>& keep) {
    std::lock_guard lk(mu_);
    for (auto it = kept_.begin(); it != kept_.end();) {
        bool near = it->second.edited;
        for (const auto& k : keep) near = near || (std::abs(k.x - it->first.x) <= 1 && std::abs(k.y - it->first.y) <= 1);
        if (!near) it->second.data = nullptr, it->second.heights = nullptr, it->second.drawn = nullptr;
        ++it;
    }
}
void Scene::drop_models(const std::function<void(Model&)>& free_gl) {
    std::lock_guard lk(model_mu_);
    for (auto it = models_.begin(); it != models_.end();) {
        if (!it->second || it->second.use_count() > 1) {
            ++it;
            continue;
        }
        free_gl(*it->second);
        it = models_.erase(it);
    }
}
void Scene::each_model(const std::function<void(Model&)>& f) {
    std::lock_guard lk(model_mu_);
    for (auto& [k, m] : models_)
        if (m) f(*m);
}
void Scene::forget_models() {
    std::lock_guard lk(model_mu_);
    models_.clear();
}
void Scene::drop_kept() {
    std::lock_guard lk(mu_);
    for (auto& [k, q] : kept_)
        if (!q.edited) q.data = nullptr, q.heights = nullptr, q.drawn = nullptr;
}
std::size_t Scene::model_count() {
    std::lock_guard lk(model_mu_);
    return models_.size();
}
float Scene::ground_z(float x, float y) {
    const TileKey k = tile_at(x, y);
    float ox, oy, size;
    corner(k, ox, oy, size);
    std::lock_guard lk(mu_);
    const auto it = kept_.find(k);
    if (it == kept_.end()) return 0.f;
    const auto& h = it->second.drawn ? it->second.drawn : it->second.heights;
    return h ? ed::sample_terrain_height(*h, size, x - ox, y - oy) : 0.f;
}

bool Scene::spline_faces(const om::SplineInst& sp, float x, float y, TileBuild& out) {
    if (sp.set_collapsed) return false;
    const auto def = ospl::load_sli_shared(sp.sli_path);
    if (!def) return ++out.missing, false;
    auto at = sp;
    at.position.x += x, at.position.y += y;
    SplineSpan span;
    span.id = sp.id, span.first = static_cast<std::uint32_t>(out.roads.i.size());
    for (const auto& m : ospl::build_spline_meshes(at, *def, omsi_)) {
        if (m.indices.empty()) continue;
        const auto pic = m.texture_path.empty() ? std::nullopt : omsi::gfx::dx12::resolve_texture_path(sp.sli_path, omsi::path_utf8(m.texture_path), omsi_);
        Texture* t = pic ? tex_.get(*pic, m.alpha_mode != 0) : nullptr;
        if (!t) {
            static std::mutex mu;
            static std::set<std::string> said;
            const auto what = omsi::path_utf8(m.texture_path) + " of " + omsi::path_utf8(sp.sli_path);
            std::lock_guard lk(mu);
            if (said.insert(what).second) omsi::log::warn("street picture not found: " + what);
        }
        const auto base = static_cast<std::uint32_t>(out.roads.v.size()), first = static_cast<std::uint32_t>(out.roads.i.size());
        for (const auto& v : m.vertices)
            out.roads.v.push_back({{v.position[0], v.position[1], v.position[2]}, {v.uv[0], v.uv[1]}, {n8(v.normal[0]), n8(v.normal[1]), n8(v.normal[2]), 0}});
        for (const auto i : m.indices) out.roads.i.push_back(base + i);
        out.strips.push_back({t, m.alpha_mode, first, static_cast<std::uint32_t>(m.indices.size())});
    }
    span.count = static_cast<std::uint32_t>(out.roads.i.size()) - span.first;
    if (span.count) out.spans.push_back(span);
    return span.count != 0;
}

std::shared_ptr<TileBuild> Scene::build(TileKey k) {
    auto out = std::make_shared<TileBuild>();
    out->gx = k.x, out->gy = k.y;
    out->version = version(k);
    corner(k, out->ox, out->oy, out->size);
    const auto d = out->data = data(k);
    if (!d) return nullptr;
    const float size = out->size;

    // ---- the ground, pulled to the roads and cut under them ----
    std::vector<om::SplineInst> near = d->splines;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy) {
            const TileKey n{k.x + dx, k.y + dy};
            if ((!dx && !dy) || !has(n)) continue;
            const auto other = data(n);
            float ox, oy, os;
            corner(n, ox, oy, os);
            for (auto sp : other->splines) {
                if (!sp.terrain_align) continue;
                sp.position.x += ox - out->ox, sp.position.y += oy - out->oy;
                const float reach = sp.length + 40.f;
                if (sp.position.x < -reach || sp.position.y < -reach || sp.position.x > size + reach || sp.position.y > size + reach) continue;
                near.push_back(sp);
            }
        }
    std::vector<ed::TerrainRestampObjectIn> cuts;
    for (const auto& o : d->objects)
        if (o.align_terrain) cuts.push_back({o.position.x, o.position.y, o.position.z, o.rotation_deg.z, o.sco_path, o.rotation_deg.x});
    std::unordered_map<std::int32_t, std::size_t> spline_of;
    for (std::size_t i = 0; i < d->splines.size(); ++i) spline_of[d->splines[i].id] = i;
    const auto parent_spline = [&](std::int32_t index) -> const om::SplineInst* {
        if (index < 0) return nullptr;
        const auto n = static_cast<std::size_t>(index);
        if (n < d->splines_from_file_order.size()) {
            const auto it = spline_of.find(d->splines_from_file_order[n]);
            return it == spline_of.end() ? nullptr : &d->splines[it->second];
        }
        return n < d->splines.size() ? &d->splines[n] : nullptr;
    };
    std::vector<ed::TerrainRestampSaIn> rows;
    for (const auto& a : d->spline_attachments)
        if (a.align_terrain)
            if (const auto* sp = parent_spline(a.spline_index)) rows.push_back({a, static_cast<std::int32_t>(sp - d->splines.data())});
    const auto base = heights(k);
    const auto stamped = ed::TerrainRestampContext::build(near, std::move(cuts), std::move(rows))->stamp_tile(*base, 0.f, 0.f, size);
    out->heights = stamped.heights.size() >= static_cast<std::size_t>(k_dim * k_dim) ? stamped.heights : *base;
    keep_drawn(k, std::make_shared<std::vector<float>>(out->heights));
    {
        omsi::gfx::BufferMesh g;
        const float step = size / static_cast<float>(k_dim - 1);
        g.vertices.resize(static_cast<std::size_t>(k_dim * k_dim));
        for (int y = 0; y < k_dim; ++y)
            for (int x = 0; x < k_dim; ++x) {
                auto& v = g.vertices[static_cast<std::size_t>(y * k_dim + x)];
                v.position[0] = static_cast<float>(x) * step, v.position[1] = static_cast<float>(y) * step;
            }
        for (int y = 0; y + 1 < k_dim; ++y)
            for (int x = 0; x + 1 < k_dim; ++x) {
                const auto a = static_cast<std::uint32_t>(y * k_dim + x), b = a + static_cast<std::uint32_t>(k_dim);
                for (const auto i : {a, a + 1, b + 1, a, b + 1, b}) g.indices.push_back(i);
            }
        ed::apply_heightfield_to_terrain_mesh(g, out->heights, size);
        if (stamped.polycut_rings.empty() && !stamped.hole_mask.empty()) ed::apply_terrain_hole_mask_to_mesh(g, stamped.hole_mask, k_dim);
        out->z_lo = 1e9f, out->z_hi = -1e9f;
        out->ground.v.reserve(g.vertices.size());
        for (const auto& v : g.vertices) {
            out->ground.v.push_back({{v.position[0], v.position[1], v.position[2]}, {v.position[0], v.position[1]}, {n8(v.normal[0]), n8(v.normal[1]), n8(v.normal[2]), 0}});
            out->z_lo = std::min(out->z_lo, v.position[2]), out->z_hi = std::max(out->z_hi, v.position[2]);
        }
        out->ground.i = std::move(g.indices);
        if (!stamped.polycut_rings.empty()) cut_ground(out->ground, k_dim, size, stamped.polycut_rings);
    }
    for (std::size_t i = 0; i < global_.ground_textures.size(); ++i) {
        const auto& t = global_.ground_textures[i];
        GroundLayer l;
        if (i) {
            if (!ed::load_mask_a8(ed::ground_layer_mask_path(d->path, static_cast<int>(i)), l.mask, l.mask_w, l.mask_h)) continue;
            if (std::none_of(l.mask.begin(), l.mask.end(), [](std::uint8_t a) { return a > 5; })) continue;
        }
        l.repeat = t.main_rep > 1 ? size / static_cast<float>(t.main_rep) : t.scale;
        const auto file = ground_picture(omsi_, global_.root, t.diffuse);
        l.tex = file.empty() ? nullptr : tex_.get(file, false);
        if (!i || l.tex) out->layers.push_back(std::move(l));
    }
    if (out->layers.empty()) out->layers.emplace_back();

    // ---- the splines ----
    for (const auto& sp : d->splines) spline_faces(sp, 0.f, 0.f, *out);
    { // one draw a picture
        std::vector<std::uint32_t> idx;
        idx.reserve(out->roads.i.size());
        std::vector<Strip> merged;
        std::vector<std::size_t> order(out->strips.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return std::tie(out->strips[a].alpha, out->strips[a].tex) < std::tie(out->strips[b].alpha, out->strips[b].tex);
        });
        for (const auto i : order) {
            const auto& s = out->strips[i];
            if (merged.empty() || merged.back().tex != s.tex || merged.back().alpha != s.alpha) merged.push_back({s.tex, s.alpha, static_cast<std::uint32_t>(idx.size()), 0});
            idx.insert(idx.end(), out->roads.i.begin() + s.first, out->roads.i.begin() + s.first + s.count);
            merged.back().count += s.count;
        }
        // (the picking wants them by spline: the same triangles once more in their own order)
        const auto shift = static_cast<std::uint32_t>(idx.size());
        for (auto& s : out->spans) s.first += shift;
        idx.insert(idx.end(), out->roads.i.begin(), out->roads.i.end());
        out->roads.i = std::move(idx), out->strips = std::move(merged);
    }

    // ---- the objects ----
    const auto over_ground = [&](const osco::SceneryObject& s, float x, float y) {
        return osco::skip_terrain_add(s) ? 0.f : ed::sample_terrain_height(out->heights, size, x, y);
    };
    struct Parent {
        Mat at;
        const osco::SceneryObject* sco;
    };
    std::unordered_map<std::int32_t, Parent> placed;
    const auto put = [&](const fs::path& file, Mat at, std::int32_t id, Kind kind, const om::MapObjectInst* o, const std::vector<std::string>& texts, std::int32_t parent) {
        const auto* sco = osco::load_sco(file);
        if (!sco) return ++out->missing, void();
        auto p = origin_of(at);
        if (kind == Kind::object) p.z += over_ground(*sco, p.x, p.y), set_origin(at, p);
        placed[id] = {at, sco};
        Instance in;
        in.id = id, in.kind = kind, in.at = at;
        if (sco->tree.valid) {
            float h = sco->tree.height, r = sco->tree.ratio;
            if (o && o->obj_type == 4) {
                if (o->tree_height > 0.01f) h = o->tree_height;
                if (o->tree_aspect > 0.01f) r = o->tree_aspect;
            }
            const float w = sco->tree.width > 0.01f ? sco->tree.width : h * (r > 0.01f ? r : 0.85f);
            in.model = tree(file, o && !o->tree_texture.empty() ? o->tree_texture : sco->tree.texture);
            for (int c = 0; c < 3; ++c) in.at.m[0][c] *= w, in.at.m[1][c] *= w, in.at.m[2][c] *= h;
            in.scale = std::max(w, h);
        } else in.model = model(file);
        if (!sco->script_files.empty() || sco->traffic_lights_group || (in.model && in.model->live)) {
            om::MapObjectInst q;
            q.id = id, q.sco_path = file, q.strings = texts, q.varparent_id = parent;
            q.position.x = p.x + out->ox, q.position.y = p.y + out->oy, q.position.z = p.z;
            out->scripted.push_back(std::move(q)), out->scripted_models.push_back(in.model && in.model->live ? in.model : nullptr);
        }
        for (const auto& l : sco->maplights)
            if (out->lamps.size() < 4000) {
                const auto q = move({static_cast<float>(l.position.x), static_cast<float>(l.position.y), static_cast<float>(l.position.z)}, at);
                out->lamps.push_back({{q.x + out->ox, q.y + out->oy, q.z}, {}, {l.color.x, l.color.y, l.color.z}, 0.f, std::clamp(l.radius * 2.2f, 6.f, 45.f), id, {}});
            }
        for (const auto& l : sco->lights)
            if (out->lamps.size() < 4000) {
                const auto q = move({static_cast<float>(l.position.x), static_cast<float>(l.position.y), static_cast<float>(l.position.z)}, at);
                const V3 d = l.omni ? V3{} : turn({l.direction.x, l.direction.y, l.direction.z}, at);
                out->lamps.push_back({{q.x + out->ox, q.y + out->oy, q.z}, d, {l.color.x, l.color.y, l.color.z}, std::clamp(l.size, 0.05f, 6.f), 0.f, id, l.variable});
            }
        if (in.model && !in.model->parts.empty()) {
            const auto c = move(in.model->centre, in.at);
            out->z_hi = std::max(out->z_hi, c.z + in.model->radius * in.scale);
            out->instances.push_back(std::move(in));
        }
    };
    for (const auto& o : d->objects) {
        auto m = object_rotation(o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z);
        set_origin(m, {o.position.x, o.position.y, o.position.z});
        put(o.sco_path, m, o.id, Kind::object, &o, o.strings, o.varparent_id);
    }
    for (const auto& a : d->spline_attachments) {
        const auto* sp = parent_spline(a.spline_index);
        if (!sp || sp->length < 1e-4f) continue;
        for (const auto& hit : om::enumerate_spline_attachment_along_chain(a, *sp, d->splines)) {
            const auto it = spline_of.find(hit.spline_id);
            const auto& on = it == spline_of.end() ? *sp : d->splines[it->second];
            const auto q = om::compute_spline_attachment_pose(on, a, hit.along, std::nullopt, a.tangential);
            auto m = object_rotation(q.yaw_deg, q.pitch_deg, q.bank_deg);
            set_origin(m, {q.x, q.y, q.z});
            put(a.sco_path, m, a.instance_id, Kind::on_spline, nullptr, a.object_text_lines, a.varparent_id);
        }
    }
    std::vector<const om::MapAttachObjectInst*> left;
    for (const auto& a : d->attachments) left.push_back(&a);
    for (bool any = true; any && !left.empty();) { // (one may hang on another)
        any = false;
        std::vector<const om::MapAttachObjectInst*> later;
        for (const auto* a : left) {
            const auto it = placed.find(a->parent_id);
            if (it == placed.end()) {
                later.push_back(a);
                continue;
            }
            any = true;
            // the parent's turn, then the point's, then its own; the place is the point's
            Mat point = DirectX::XMMatrixIdentity();
            const auto& pts = it->second.sco->attachment_points;
            if (a->attach_point_index >= 0 && static_cast<std::size_t>(a->attach_point_index) < pts.size())
                std::memcpy(point.m, pts[static_cast<std::size_t>(a->attach_point_index)].m, sizeof point.m);
            const V3 at = move(origin_of(point), it->second.at);
            Mat pr = it->second.at;
            set_origin(pr, {}), set_origin(point, {});
            Mat m = pr * point * object_rotation(a->extra_rot_x, a->extra_rot_y2, a->extra_rot_z);
            set_origin(m, at);
            put(a->sco_path, m, a->child_id, Kind::attached, nullptr, a->object_text_lines, a->varparent_id);
        }
        left.swap(later);
    }
    std::stable_sort(out->instances.begin(), out->instances.end(), [](const Instance& a, const Instance& b) { return a.model.get() < b.model.get(); });
    return out;
}
} // namespace feditor
