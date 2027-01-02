#include "engine/editor.hpp"

#include "editor/editor_ground.hpp"
#include "omsi/editor_map_workspace.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <unordered_set>

namespace feditor {
namespace ed = omsi::editor;
namespace osco = omsi::sco;
namespace ospl = omsi::spline;
namespace {
constexpr int k_dim = ed::kTerrainDim;
// as write_terrain_heights of the PC (src/map/map_geo_tools_part2.inc.cpp): 60 cells a side, then 61 x 61 heights
bool write_heights(const fs::path& tile, const std::vector<float>& h) {
    if (h.size() != static_cast<std::size_t>(k_dim * k_dim)) return false;
    std::ofstream out(fs::path(tile).concat(".terrain"), std::ios::binary | std::ios::trunc);
    const std::uint32_t cells = k_dim - 1;
    out.write(reinterpret_cast<const char*>(&cells), 4).write(reinterpret_cast<const char*>(h.data()), static_cast<std::streamsize>(h.size() * 4));
    out.close();
    return static_cast<bool>(out);
}
template <class V, class F>
auto find_id(V& v, F id_of, std::int32_t id) {
    return std::find_if(v.begin(), v.end(), [&](const auto& x) { return id_of(x) == id; });
}
template <class V>
auto by_id(V& v, std::int32_t id) { return find_id(v, [](const auto& x) { return x.id; }, id); }
float wrap(float a) {
    a = std::fmod(a, 360.f);
    return a < 0 ? a + 360.f : a;
}
using Order = om::MapObjectsFromFileKind;
void order_erase(om::MapTileData& t, Order kind, std::size_t i) {
    auto& o = t.objects_from_file_order;
    o.erase(std::remove_if(o.begin(), o.end(), [&](const auto& r) { return r.kind == kind && r.index == i; }), o.end());
    for (auto& r : o)
        if (r.kind == kind && r.index > i) --r.index;
}
void erase_object(om::MapTileData& t, std::int32_t id) {
    if (const auto it = by_id(t.objects, id); it != t.objects.end()) {
        order_erase(t, Order::Object, static_cast<std::size_t>(it - t.objects.begin()));
        t.objects.erase(it);
    }
    if (const auto it = find_id(t.attachments, [](const auto& a) { return a.child_id; }, id); it != t.attachments.end()) {
        order_erase(t, Order::Attach, static_cast<std::size_t>(it - t.attachments.begin()));
        t.attachments.erase(it);
    }
    if (const auto it = find_id(t.spline_attachments, [](const auto& a) { return a.instance_id; }, id); it != t.spline_attachments.end()) {
        order_erase(t, Order::SplineAttach, static_cast<std::size_t>(it - t.spline_attachments.begin()));
        t.spline_attachments.erase(it);
    }
    // what hangs on it goes too
    for (std::size_t i = 0; i < t.attachments.size(); ++i)
        if (t.attachments[i].parent_id == id) return erase_object(t, t.attachments[i].child_id), erase_object(t, id);
}
void erase_spline(om::MapTileData& t, std::int32_t id) {
    const auto it = by_id(t.splines, id);
    if (it == t.splines.end()) return;
    const auto k = static_cast<std::int32_t>(it - t.splines.begin());
    for (std::size_t i = 0; i < t.spline_attachments.size();) {
        auto& a = t.spline_attachments[i];
        if (a.spline_index == k) {
            erase_object(t, a.instance_id);
            continue;
        }
        if (a.spline_index > k) --a.spline_index;
        ++i;
    }
    t.splines.erase(it);
}
void add_object(om::MapTileData& t, om::MapObjectInst o) {
    if (!t.objects_from_file_order.empty() || (t.objects.empty() && t.attachments.empty() && t.spline_attachments.empty()))
        t.objects_from_file_order.push_back({Order::Object, t.objects.size()});
    t.objects.push_back(std::move(o));
}
} // namespace

void Editor::drop_object(om::MapTileData& t, std::int32_t id) { erase_object(t, id); }
void Editor::drop_street(om::MapTileData& t, std::int32_t id) { erase_spline(t, id); }
void Editor::put_in(om::MapTileData& t, om::MapObjectInst o) { add_object(t, std::move(o)); }

om::MapTileData& Editor::Change::tile(TileKey k) {
    auto& d = data[k];
    if (!d) {
        const auto was = ed.e_.scene().data(k);
        step.before[k].data = was;
        d = std::make_shared<om::MapTileData>(*was);
    }
    return *d;
}
std::vector<float>& Editor::Change::ground(TileKey k) {
    auto& h = heights[k];
    if (!h) {
        const auto was = ed.e_.scene().heights(k);
        step.before[k].heights = was;
        h = std::make_shared<std::vector<float>>(*was);
    }
    return *h;
}
void Editor::Change::commit() {
    if (data.empty() && heights.empty()) return;
    for (auto& [k, d] : data) step.after[k].data = d, ed.e_.scene().set_data(k, d);
    for (auto& [k, h] : heights) step.after[k].heights = h, ed.e_.scene().set_heights(k, h);
    for (const auto& [k, s] : step.after) ed.dirty_.insert(k);
    step.sel_after = ed.sel_;
    ed.undo_.push_back(std::move(step));
    if (ed.undo_.size() > 60) ed.undo_.erase(ed.undo_.begin());
    ed.redo_.clear();
    ++ed.edits_;
}
void Editor::apply(const std::map<TileKey, State>& s) {
    for (const auto& [k, v] : s) {
        if (v.data) e_.scene().set_data(k, v.data);
        if (v.heights) e_.scene().set_heights(k, v.heights);
        dirty_.insert(k);
    }
    ++edits_;
}
bool Editor::undo() {
    if (undo_.empty()) return false;
    auto s = std::move(undo_.back());
    undo_.pop_back();
    apply(s.before);
    sel_ = s.sel_before;
    redo_.push_back(std::move(s));
    refresh();
    return true;
}
bool Editor::redo() {
    if (redo_.empty()) return false;
    auto s = std::move(redo_.back());
    redo_.pop_back();
    apply(s.after);
    sel_ = s.sel_after;
    undo_.push_back(std::move(s));
    refresh();
    return true;
}

std::string Editor::relative(const fs::path& p) const {
    auto s = omsi::path_utf8(p.lexically_relative(e_.scene().omsi()));
    return s.empty() || s.starts_with("..") ? omsi::path_utf8(p) : s;
}
void Editor::clear() {
    sel_ = {};
    refresh();
}
void Editor::select(const Hit& h) {
    sel_ = {};
    if (h.kind != Kind::none && h.kind != Kind::terrain) sel_.kind = h.kind, sel_.id = h.id, sel_.tile = h.tile;
    refresh();
}
void Editor::refresh() {
    auto& r = e_.renderer();
    r.marked_object = r.marked_spline = 0, r.marked_tile = sel_.tile;
    has_handle_ = false;
    if (sel_.kind == Kind::none) return;
    const auto d = e_.scene().data(sel_.tile);
    float ox, oy, size;
    e_.scene().corner(sel_.tile, ox, oy, size);
    const Selected was = sel_;
    sel_ = {};
    sel_.kind = was.kind, sel_.id = was.id, sel_.tile = was.tile;
    const auto named = [&](const fs::path& p) {
        sel_.file = relative(p), sel_.name = omsi::path_utf8(p.stem());
        if (const auto* s = osco::load_sco(p); s && !s->friendly_name.empty()) sel_.name = s->friendly_name;
    };
    bool there = false;
    if (sel_.kind == Kind::spline) {
        if (const auto it = by_id(d->splines, sel_.id); it != d->splines.end()) {
            const auto& s = *it;
            sel_.at = {ox + s.position.x, oy + s.position.y, s.position.z};
            sel_.yaw = s.heading_deg, sel_.length = s.length, sel_.radius = s.radius, sel_.pitch = s.start_grad, sel_.bank = s.end_grad;
            sel_.movable = there = true;
            sel_.file = relative(s.sli_path), sel_.name = omsi::path_utf8(s.sli_path.stem());
            const auto e = ospl::evaluate_spline(s, s.length);
            handle_ = {ox + e.x, oy + e.y, e.z}, has_handle_ = true;
            r.marked_spline = sel_.id;
        }
    } else {
        if (const auto it = by_id(d->objects, sel_.id); it != d->objects.end()) {
            sel_.kind = Kind::object;
            sel_.at = {ox + it->position.x, oy + it->position.y, it->position.z};
            sel_.yaw = it->rotation_deg.x, sel_.pitch = it->rotation_deg.y, sel_.bank = it->rotation_deg.z;
            sel_.movable = there = true;
            named(it->sco_path);
        } else if (const auto a = find_id(d->attachments, [](const auto& q) { return q.child_id; }, sel_.id); a != d->attachments.end()) there = true, named(a->sco_path);
        else if (const auto p = find_id(d->spline_attachments, [](const auto& q) { return q.instance_id; }, sel_.id); p != d->spline_attachments.end()) there = true, named(p->sco_path);
        if (there) r.marked_object = sel_.id;
        sel_.height = sel_.at.z;
        if (const auto b = e_.built(sel_.tile))
            for (const auto& i : b->instances)
                if (i.id == sel_.id) {
                    const auto o = origin_of(i.at);
                    if (!sel_.movable) sel_.at = {ox + o.x, oy + o.y, o.z};
                    else sel_.at.z = o.z;
                    break;
                }
    }
    if (!there) sel_ = {};
}

std::int32_t Editor::new_id() {
    if (!next_id_) {
        // the first one free in the whole map: global.cfg says it; else every tile is asked
        std::int32_t n = 0;
        std::ifstream in(e_.scene().global().global_cfg_path, std::ios::binary);
        std::string b{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}, t;
        for (const char c : b)
            if (c) t += c; // (UTF-16 as well: only figures are wanted)
        if (const auto at = t.find("[NextIDCode]"); at != std::string::npos) n = std::atoi(t.c_str() + t.find('\n', at) + 1);
        const auto most = [&](const om::MapTileData& d) {
            for (const auto& o : d.objects) n = std::max(n, o.id + 1);
            for (const auto& o : d.attachments) n = std::max(n, o.child_id + 1);
            for (const auto& o : d.spline_attachments) n = std::max(n, o.instance_id + 1);
            for (const auto& o : d.splines) n = std::max(n, o.id + 1);
        };
        if (n <= 0)
            for (const auto k : e_.scene().tiles()) most(*e_.scene().data(k));
        for (const auto& [k, g] : e_.renderer().tiles())
            if (g.b->data) most(*g.b->data);
        next_id_ = std::max(n, 1);
    }
    return next_id_++;
}

bool Editor::set_place(float x, float y, float z, bool has_z, float yaw, float pitch, float bank) {
    if (!sel_.movable) return false;
    auto& sc = e_.scene();
    const TileKey to = sc.tile_at(x, y);
    if (!sc.has(to)) return false;
    float ox, oy, size;
    sc.corner(to, ox, oy, size);
    Change c(*this);
    if (sel_.kind == Kind::object) {
        auto& t = c.tile(sel_.tile);
        const auto it = by_id(t.objects, sel_.id);
        if (it == t.objects.end()) return false;
        const bool parent = std::any_of(t.attachments.begin(), t.attachments.end(), [&](const auto& a) { return a.parent_id == sel_.id; }) ||
                            std::any_of(t.objects.begin(), t.objects.end(), [&](const auto& a) { return a.varparent_id == sel_.id; });
        if (to == sel_.tile || parent) { // (with things hanging on it, it stays in its tile's file: the game allows it)
            float ax, ay, as;
            sc.corner(sel_.tile, ax, ay, as);
            // (what goes with it, as the lights of a crossing: round it, the same way)
            const float by = wrap(yaw) - it->rotation_deg.x, co = std::cos(by * k_deg), si = std::sin(by * k_deg), up = has_z ? z - it->position.z : 0.f;
            for (auto& o : t.objects)
                if (o.varparent_id == sel_.id) {
                    const float rx = o.position.x - it->position.x, ry = o.position.y - it->position.y;
                    o.position.x = x - ax + rx * co + ry * si, o.position.y = y - ay - rx * si + ry * co, o.position.z += up;
                    o.rotation_deg.x = wrap(o.rotation_deg.x + by);
                }
            it->position.x = x - ax, it->position.y = y - ay;
            if (has_z) it->position.z = z;
            it->rotation_deg.x = wrap(yaw), it->rotation_deg.y = pitch, it->rotation_deg.z = bank;
        } else {
            auto o = *it;
            erase_object(t, o.id);
            o.position.x = x - ox, o.position.y = y - oy;
            if (has_z) o.position.z = z;
            o.rotation_deg.x = wrap(yaw), o.rotation_deg.y = pitch, o.rotation_deg.z = bank;
            add_object(c.tile(to), std::move(o));
            sel_.tile = to;
        }
    } else if (sel_.kind == Kind::spline) {
        auto& t = c.tile(sel_.tile);
        const auto it = by_id(t.splines, sel_.id);
        if (it == t.splines.end()) return false;
        float ax, ay, as;
        sc.corner(sel_.tile, ax, ay, as);
        it->position.x = x - ax, it->position.y = y - ay;
        if (has_z) it->position.z = z;
        it->heading_deg = wrap(yaw);
        it->set_id = 0, it->set_count = 0; // (no longer part of a set laid over a street)
        // it may have left its neighbours: a joint that no longer meets is undone on both sides
        const auto loose = [&](std::int32_t& link, bool next) {
            const auto o = by_id(t.splines, link);
            if (!link || o == t.splines.end()) return;
            const auto e = next ? ospl::evaluate_spline(*it, it->length) : ospl::evaluate_spline(*o, o->length);
            const auto& s = next ? *o : *it;
            if (std::hypot(e.x - s.position.x, e.y - s.position.y) < 0.3f) return;
            (next ? o->prev_id : o->next_id) = 0;
            link = 0;
        };
        loose(it->next_id, true), loose(it->prev_id, false);
    } else return false;
    c.commit();
    refresh();
    undo_.back().sel_after = sel_;
    return true;
}
bool Editor::move_by(float dx, float dy, float dz) {
    if (sel_.kind == Kind::spline) return set_place(sel_.at.x + dx, sel_.at.y + dy, sel_.at.z + dz, true, sel_.yaw, 0, 0);
    return set_place(sel_.at.x + dx, sel_.at.y + dy, sel_.height + dz, true, sel_.yaw, sel_.pitch, sel_.bank);
}
bool Editor::turn_by(float yaw, float pitch, float bank) {
    return set_place(sel_.at.x, sel_.at.y, 0, false, sel_.yaw + yaw, sel_.pitch + pitch, sel_.bank + bank);
}
bool Editor::erase() {
    if (sel_.kind == Kind::none) return false;
    Change c(*this);
    auto& t = c.tile(sel_.tile);
    if (sel_.kind == Kind::spline) {
        erase_spline(t, sel_.id);
        for (auto& s : t.splines) {
            if (s.next_id == sel_.id) s.next_id = 0;
            if (s.prev_id == sel_.id) s.prev_id = 0;
        }
    } else {
        erase_object(t, sel_.id);
        for (std::size_t i = t.objects.size(); i-- > 0;) // (the lights of a crossing go with it)
            if (i < t.objects.size() && t.objects[i].varparent_id == sel_.id) erase_object(t, t.objects[i].id);
    }
    sel_ = {};
    c.commit();
    refresh();
    return true;
}
bool Editor::duplicate() {
    if (!sel_.movable) return false;
    Change c(*this);
    auto& t = c.tile(sel_.tile);
    if (sel_.kind == Kind::spline) {
        auto s = *by_id(t.splines, sel_.id);
        s.id = new_id(), s.prev_id = s.next_id = 0, s.set_id = 0, s.set_count = 0;
        const float h = s.heading_deg * k_deg;
        s.position.x += std::cos(h) * 12.f, s.position.y -= std::sin(h) * 12.f;
        sel_.id = s.id;
        t.splines.push_back(std::move(s));
    } else {
        auto o = *by_id(t.objects, sel_.id);
        o.id = new_id(), o.varparent_id = 0;
        float side = 4.f;
        if (const auto b = e_.built(sel_.tile))
            for (const auto& i : b->instances)
                if (i.id == sel_.id) side = std::clamp(i.model->radius * i.scale * 1.3f, 1.f, 40.f);
        o.position.x += std::cos(o.rotation_deg.x * k_deg) * side, o.position.y -= std::sin(o.rotation_deg.x * k_deg) * side;
        sel_.id = o.id;
        add_object(t, std::move(o));
    }
    c.commit();
    refresh();
    undo_.back().sel_after = sel_;
    return true;
}
bool Editor::put_object(const std::string& file, float x, float y, float yaw) {
    auto& sc = e_.scene();
    const auto p = sc.omsi() / omsi::text_path(file);
    const auto* s = osco::load_sco(p);
    const TileKey k = sc.tile_at(x, y);
    if (!s || !sc.has(k)) return false;
    float ox, oy, size;
    sc.corner(k, ox, oy, size);
    om::MapObjectInst o;
    o.sco_path = p, o.id = new_id();
    o.position.x = x - ox, o.position.y = y - oy;
    o.position.z = osco::skip_terrain_add(*s) ? sc.ground_z(x, y) : 0.f;
    o.rotation_deg.x = wrap(yaw);
    if (s->tree.valid) {
        o.obj_type = 4, o.tree_texture = s->tree.texture;
        o.tree_height = s->tree.height > 0.01f ? s->tree.height : 8.f, o.tree_aspect = s->tree.ratio > 0.01f ? s->tree.ratio : 0.9f;
    }
    Change c(*this);
    sel_ = {};
    sel_.kind = Kind::object, sel_.id = o.id, sel_.tile = k;
    add_object(c.tile(k), std::move(o));
    c.commit();
    refresh();
    undo_.back().sel_after = sel_;
    return true;
}
bool Editor::put_street(const std::string& file, V3 a, float heading, V3 b, std::int32_t prev) {
    auto& sc = e_.scene();
    const auto p = sc.omsi() / omsi::text_path(file);
    if (!ospl::load_sli_shared(p)) return false;
    TileKey k = sc.tile_at(a.x, a.y);
    if (!sc.has(k)) return false;
    Change c(*this);
    if (prev && sel_.kind == Kind::none) { // (joined to one of another tile: it stays in that tile's file)
        for (const auto& [q, g] : e_.renderer().tiles())
            if (g.b->data && by_id(g.b->data->splines, prev) != g.b->data->splines.end()) k = q;
    }
    float ox, oy, size;
    sc.corner(k, ox, oy, size);
    om::SplineInst s;
    s.sli_path = p, s.id = new_id();
    s.position = {a.x - ox, a.y - oy, a.z, 1.f}, s.heading_deg = wrap(heading);
    ospl::fit_spline_to_xy(a.x, a.y, heading, b.x, b.y, s.length, s.radius);
    if (!(s.length > 0.5f) || s.length > 2000.f) return false;
    const float grad = (b.z - a.z) / s.length * 100.f;
    s.start_grad = s.end_grad = std::fabs(grad) < 0.02f ? 0.f : std::clamp(grad, -25.f, 25.f);
    s.terrain_align = 1;
    auto& t = c.tile(k);
    if (const auto o = by_id(t.splines, prev); prev && o != t.splines.end()) o->next_id = s.id, s.prev_id = prev;
    sel_ = {};
    sel_.kind = Kind::spline, sel_.id = s.id, sel_.tile = k;
    t.splines.push_back(std::move(s));
    c.commit();
    refresh();
    undo_.back().sel_after = sel_;
    return true;
}
bool Editor::set_street(float length, float radius, float g0, float g1) {
    if (sel_.kind != Kind::spline) return false;
    Change c(*this);
    auto& t = c.tile(sel_.tile);
    const auto it = by_id(t.splines, sel_.id);
    it->length = std::clamp(length, 0.5f, 2000.f), it->radius = std::fabs(radius) < 1.f ? 0.f : radius, it->start_grad = g0, it->end_grad = g1;
    it->set_id = 0, it->set_count = 0;
    if (const auto o = by_id(t.splines, it->next_id); it->next_id && o != t.splines.end()) {
        const auto e = ospl::evaluate_spline(*it, it->length);
        if (std::hypot(e.x - o->position.x, e.y - o->position.y) > 0.3f) o->prev_id = 0, it->next_id = 0;
    }
    c.commit();
    refresh();
    return true;
}
bool Editor::set_labels(const std::vector<std::string>& v) {
    if (sel_.kind != Kind::object) return false;
    Change c(*this);
    auto& t = c.tile(sel_.tile);
    const auto it = by_id(t.objects, sel_.id);
    it->strings = v, it->string_line_count = static_cast<std::int32_t>(v.size());
    c.commit();
    return true;
}
bool Editor::align_ground(bool on) {
    if (sel_.kind != Kind::spline && sel_.kind != Kind::object) return false;
    Change c(*this);
    auto& t = c.tile(sel_.tile);
    if (sel_.kind == Kind::spline) by_id(t.splines, sel_.id)->terrain_align = on;
    else by_id(t.objects, sel_.id)->align_terrain = on;
    c.commit();
    return true;
}

// ---- saving ----
bool Editor::save(std::string& error, std::string& backup) {
    if (dirty_.empty()) return true;
    auto& sc = e_.scene();
    const auto& g = sc.global();
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char when[32];
    std::strftime(when, sizeof when, "%Y%m%d-%H%M%S", &tm);
    const fs::path keep = g.root / "Feditor_backup" / when;
    std::error_code ec;
    fs::create_directories(keep, ec);
    const auto copy = [&](const fs::path& f) {
        if (!fs::exists(f)) return true;
        fs::copy_file(f, keep / f.filename(), fs::copy_options::overwrite_existing, ec);
        if (!ec && fs::file_size(keep / f.filename(), ec) == fs::file_size(f, ec) && !ec) return true;
        error = "backup: " + omsi::path_utf8(f.filename());
        return false;
    };
    std::map<TileKey, fs::path> files;
    for (const auto& t : g.tiles) files[{t.grid_x, t.grid_y}] = t.tile_path;
    // first every copy, then the first change
    for (const auto k : dirty_)
        for (const char* e : {"", ".terrain"})
            if (!copy(fs::path(files[k]).concat(e))) return false;
    if (next_id_ && !copy(g.global_cfg_path)) return false;
    backup = omsi::path_utf8(keep);
    std::set<TileKey> left;
    for (const auto k : dirty_) {
        const auto d = sc.data(k);
        bool ok = om::write_tile_map_file(files[k], *d, sc.omsi());
        const auto h = sc.heights(k);
        const auto on_disk = ed::load_terrain_heights(files[k]);
        if (ok && (on_disk ? *on_disk != *h : std::any_of(h->begin(), h->end(), [](float z) { return z != 0.f; }))) ok = write_heights(files[k], *h);
        // read it again: what was written is what was meant
        if (ok) {
            const auto back = om::load_map_tile(files[k], sc.omsi());
            om::invalidate_map_tile_cache(files[k]);
            ok = back && back->objects.size() == d->objects.size() && back->splines.size() == d->splines.size() && back->attachments.size() == d->attachments.size() &&
                 back->spline_attachments.size() == d->spline_attachments.size();
        }
        if (!ok) left.insert(k), error = omsi::path_utf8(files[k].filename());
    }
    if (next_id_) { // [NextIDCode]: only ever goes up
        std::ifstream in(g.global_cfg_path, std::ios::binary);
        std::string b{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        in.close();
        const std::size_t w = b.size() > 1 && b[0] == '\xff' && b[1] == '\xfe' ? 2 : 1;
        const auto wide = [w](const std::string& s) {
            std::string o;
            for (const char c : s) {
                o += c;
                if (w == 2) o += '\0';
            }
            return o;
        };
        auto at = b.find(wide("[NextIDCode]"));
        if (at != std::string::npos) at = b.find(wide("\n"), at);
        if (at != std::string::npos) {
            at += w;
            std::size_t e = at;
            std::string n;
            while (e + w <= b.size() && b[e] >= '0' && b[e] <= '9') n += b[e], e += w;
            if (!n.empty() && n.size() < 10 && std::atoi(n.c_str()) < next_id_) {
                b.replace(at, e - at, wide(std::to_string(next_id_)));
                std::ofstream out(g.global_cfg_path, std::ios::binary | std::ios::trunc);
                out.write(b.data(), static_cast<std::streamsize>(b.size()));
                out.close();
                if (!out) error = "global.cfg";
            }
        }
    }
    dirty_ = left;
    return left.empty() && error.empty();
}
namespace {
std::string stamp(const fs::path& f) { // which file of the map the draft was made from
    std::error_code ec;
    const auto n = fs::file_size(f, ec);
    return ec ? "0" : std::to_string(n) + "." + std::to_string(static_cast<long long>(fs::last_write_time(f, ec).time_since_epoch().count()));
}
struct DraftLine {
    TileKey k;
    std::string from;
};
int read_draft(const fs::path& dir, std::vector<DraftLine>& out) { // the next id; -1: none, or cut short
    std::ifstream list(dir / "list.txt");
    std::string line;
    int next = -1;
    while (std::getline(list, line)) {
        DraftLine d;
        char from[64]{};
        if (std::sscanf(line.c_str(), "end %d", &next) == 1) break;
        if (std::sscanf(line.c_str(), "%d %d %63s", &d.k.x, &d.k.y, from) == 3) d.from = from, out.push_back(d);
    }
    return out.empty() ? -1 : next;
}
} // namespace
bool Editor::keep_draft(const fs::path& dir) {
    std::error_code ec;
    const auto fresh = fs::path(dir).concat(".new"); // (the one before stays until this one is whole)
    fs::remove_all(fresh, ec);
    if (dirty_.empty()) return fs::remove_all(dir, ec), true;
    fs::create_directories(fresh, ec);
    auto& sc = e_.scene();
    std::ofstream list(fresh / "list.txt");
    std::map<TileKey, fs::path> files;
    for (const auto& t : sc.global().tiles) files[{t.grid_x, t.grid_y}] = t.tile_path;
    for (const auto k : dirty_) {
        const auto name = std::to_string(k.x) + "_" + std::to_string(k.y) + ".map";
        if (!om::write_tile_map_file(fresh / name, *sc.data(k), sc.omsi(), files[k]) || !write_heights(fresh / name, *sc.heights(k))) return false;
        om::invalidate_map_tile_cache(fresh / name);
        list << k.x << ' ' << k.y << ' ' << stamp(files[k]) << '\n';
    }
    list << "end " << next_id_ << '\n';
    list.close();
    if (!list) return false;
    fs::remove_all(dir, ec);
    fs::rename(fresh, dir, ec);
    return !ec;
}
int Editor::draft_state(const fs::path& dir) const {
    std::vector<DraftLine> v;
    if (read_draft(dir, v) < 0) return 0;
    for (const auto& t : e_.scene().global().tiles)
        for (const auto& d : v)
            if (d.k == TileKey{t.grid_x, t.grid_y} && d.from != stamp(t.tile_path)) return 2;
    return 1;
}
bool Editor::load_draft(const fs::path& dir) {
    std::vector<DraftLine> keys;
    const int next = read_draft(dir, keys);
    if (next < 0) return false;
    auto& sc = e_.scene();
    Change c(*this);
    for (const auto& [k, from] : keys) {
        if (!sc.has(k)) continue;
        const auto f = dir / (std::to_string(k.x) + "_" + std::to_string(k.y) + ".map");
        auto d = om::load_map_tile(f, sc.omsi());
        const auto h = ed::load_terrain_heights(f);
        om::invalidate_map_tile_cache(f);
        if (!d) return false;
        auto& t = c.tile(k);
        d->path = t.path, d->grid_x = k.x, d->grid_y = k.y;
        om::fit_tile_to_grid(*d, sc.global());
        t = std::move(*d);
        if (h) c.ground(k) = *h;
    }
    next_id_ = next;
    c.commit();
    return true;
}

// ---- the fingers ----
void Editor::ring(V3 c, float radius, std::uint32_t colour) {
    V3 last;
    for (int i = 0; i <= 24; ++i) {
        const float a = static_cast<float>(i) * 0.2617994f;
        const V3 p{c.x + std::cos(a) * radius, c.y + std::sin(a) * radius, c.z + .15f};
        if (i) e_.renderer().lines.push_back({last, p, colour});
        last = p;
    }
}
void Editor::show_moving() {
    auto& r = e_.renderer();
    e_.actors.clear();
    r.lines.clear();
    if (drag_ == Drag::move || drag_ == Drag::turn) {
        if (sel_.kind == Kind::spline) {
            const float h = now_yaw_ * k_deg;
            // its line while it moves; the street itself follows when the finger is lifted
            const auto d = e_.scene().data(sel_.tile);
            auto s = *by_id(d->splines, sel_.id);
            s.position = {now_at_.x, now_at_.y, now_at_.z, 1.f}, s.heading_deg = h / k_deg;
            V3 last{now_at_.x, now_at_.y, now_at_.z + .1f};
            for (int i = 1; i <= 16; ++i) {
                const auto e = ospl::evaluate_spline(s, s.length * static_cast<float>(i) / 16.f);
                const V3 p{e.x, e.y, e.z + .1f};
                r.lines.push_back({last, p, 0xFF20A0FF}), last = p;
            }
        } else if (const auto b = e_.built(sel_.tile)) {
            for (const auto& i : b->instances)
                if (i.id == sel_.id) {
                    Actor a;
                    a.model = i.model, a.marked = true;
                    a.at = i.at;
                    if (drag_ == Drag::turn) {
                        Mat t = a.at;
                        set_origin(t, {});
                        a.at = t * DirectX::XMMatrixRotationZ(-(now_yaw_ - from_yaw_) * k_deg);
                    }
                    set_origin(a.at, now_at_);
                    e_.actors.push_back(a);
                    r.hidden_objects.insert(sel_.id);
                    break;
                }
        }
    } else if (drag_ == Drag::end || drag_ == Drag::street) {
        for (const auto& s : drag_ == Drag::street ? laid_ : std::vector<om::SplineInst>{ghost_spline_}) {
            V3 last{s.position.x, s.position.y, s.position.z + .1f};
            for (int i = 1; i <= 24; ++i) {
                const auto e = ospl::evaluate_spline(s, s.length * static_cast<float>(i) / 24.f);
                const V3 p{e.x, e.y, e.z + .1f};
                r.lines.push_back({last, p, 0xFF20FFFF}), last = p;
            }
        }
    }
    if (snapped_ && drag_ != Drag::brush) ring(snap_mark_, std::max(0.8f, (snap_mark_ - e_.camera.eye).len() * 0.018f), 0xFF40FF40);
    if (drag_ == Drag::brush) {
        V3 last;
        for (int i = 0; i <= 32; ++i) {
            const float a = static_cast<float>(i) * 0.19635f;
            V3 p{now_at_.x + std::cos(a) * brush, now_at_.y + std::sin(a) * brush, 0};
            p.z = e_.scene().ground_z(p.x, p.y) + .15f;
            if (i) r.lines.push_back({last, p, 0xFF20FFFF});
            last = p;
        }
    }
}
void Editor::before_draw(float dt) {
    auto& r = e_.renderer();
    if (drag_ == Drag::brush && stroke_) brush_at(now_at_.x, now_at_.y, dt);
    if (drag_ != Drag::none) return show_moving();
    r.lines.clear();
    // (what was hidden while it moved is drawn apart until its tile shows it in its new place)
    if (!r.hidden_objects.empty()) {
        bool built = true;
        for (const auto& [k, g] : r.tiles()) built = built && g.b->version == e_.scene().version(k);
        if (built) r.hidden_objects.clear(), refresh();
    }
    if (r.hidden_objects.empty()) e_.actors.clear();
    if (tool == Tool::join) {
        for (const auto& j : ends()) {
            const V3 p = j.at + V3{std::cos(j.out * k_deg), -std::sin(j.out * k_deg), 0} * j.mid;
            const float far = (p - e_.camera.eye).len();
            const bool it = join.from && std::hypot(j.at.x - join_a_.at.x, j.at.y - join_a_.at.y) < 0.1f;
            if (far < 500.f) ring(p, std::max(0.8f, far * (it ? 0.022f : 0.014f)), it ? 0xFFFF40FF : !join.from || j.type == join_a_.type ? 0xFF40FF40 : 0xFF808080);
        }
    }
    if (tool == Tool::cross && crossing.there) ring(crossing.at, 3.f, 0xFF20FFFF);
    if (sel_.kind == Kind::spline && has_handle_) {
        const float s = std::max(0.6f, (handle_ - e_.camera.eye).len() * 0.012f);
        for (const V3& c : {handle_, sel_.at}) {
            const std::uint32_t col = &c == &sel_.at ? 0xFFFFFFFF : 0xFF20FFFF;
            const V3 p{c.x, c.y, c.z + .1f};
            r.lines.push_back({p + V3{-s, -s, 0}, p + V3{s, -s, 0}, col}), r.lines.push_back({p + V3{s, -s, 0}, p + V3{s, s, 0}, col});
            r.lines.push_back({p + V3{s, s, 0}, p + V3{-s, s, 0}, col}), r.lines.push_back({p + V3{-s, s, 0}, p + V3{-s, -s, 0}, col});
        }
    }
}
bool Editor::touch(const Touch& t) {
    auto& r = e_.renderer();
    const auto at_height = [&](float z, V3& p) { // where the finger is on the level of what it holds
        const V3 d = r.ray(e_.camera, t.x, t.y);
        if (d.z > -0.02f) return false;
        p = e_.camera.eye + d * ((z - e_.camera.eye.z) / d.z);
        return std::hypot(p.x - e_.camera.eye.x, p.y - e_.camera.eye.y) < 1500.f;
    };
    if (t.action == Touch::down) {
        if (drag_ != Drag::none) { // a second finger: the camera wants both; what was begun is left
            if (drag_ == Drag::brush && stroke_ && moved_) return true;
            return true;
        }
        moved_ = false, px_ = t.x, py_ = t.y;
        if (tool >= Tool::raise) {
            V3 p;
            if (!e_.on_ground(t.x, t.y, p)) return false;
            now_at_ = p, from_ = p, finger_ = t.id, drag_ = Drag::brush;
            stroke_ = std::make_unique<Change>(*this);
            return true;
        }
        if (tool == Tool::street && !place_file.empty()) {
            V3 p;
            if (!e_.on_ground(t.x, t.y, p)) return false;
            street_a_ = p + V3{0, 0, .05f}, street_prev_ = 0, street_free_ = true, joined_ = snapped_ = false;
            laid_.clear();
            const float reach = std::clamp((p - e_.camera.eye).len() * 0.05f, 5.f, 15.f);
            Joint j;
            float h;
            if (snap && joint_near(p.x, p.y, reach, j))
                street_a_ = street_from(j, e_.scene().omsi() / omsi::text_path(place_file), false), street_heading_ = j.out, street_prev_ = j.start ? 0 : j.id, street_free_ = false;
            else if (snap) (void)street_near(p.x, p.y, reach * 0.7f, street_a_, h); // (from the middle of a street: a crossing will join them)
            finger_ = t.id, drag_ = Drag::street;
            return true;
        }
        if (!sel_.movable || tool == Tool::cross || tool == Tool::join) return false;
        const float reach = static_cast<float>(std::min(r.width(), r.height())) * 0.06f;
        float x, y;
        if (has_handle_ && r.project(e_.camera, handle_, x, y) && std::hypot(x - t.x, y - t.y) < reach) {
            const auto d = e_.scene().data(sel_.tile);
            float ox, oy, size;
            e_.scene().corner(sel_.tile, ox, oy, size);
            ghost_spline_ = *by_id(d->splines, sel_.id);
            ghost_spline_.position.x += ox, ghost_spline_.position.y += oy;
            finger_ = t.id, drag_ = Drag::end;
            return true;
        }
        if (turning) { // (from anywhere: the angle round it is what counts)
            V3 p;
            if (!at_height(sel_.at.z, p)) return false;
            from_ = p, now_at_ = sel_.at, from_yaw_ = now_yaw_ = sel_.yaw;
            finger_ = t.id, drag_ = Drag::turn;
            return true;
        }
        const auto h = e_.pick(t.x, t.y);
        if (h.id != sel_.id || h.kind == Kind::terrain || h.kind == Kind::none || (h.kind == Kind::spline) != (sel_.kind == Kind::spline)) return false;
        V3 p;
        if (!at_height(sel_.at.z, p)) return false;
        from_ = p, off_ = sel_.at - p, now_at_ = sel_.at, from_yaw_ = now_yaw_ = sel_.yaw;
        finger_ = t.id, drag_ = Drag::move;
        return true;
    }
    if (t.id != finger_) return true;
    if (t.action == Touch::move) {
        if (!moved_ && std::hypot(t.x - px_, t.y - py_) < static_cast<float>(std::min(r.width(), r.height())) * 0.015f) return true;
        moved_ = true;
        V3 p;
        if (drag_ == Drag::brush) {
            if (e_.on_ground(t.x, t.y, p)) now_at_ = p;
        } else if (drag_ == Drag::turn) {
            if (at_height(sel_.at.z, p) && std::hypot(p.x - sel_.at.x, p.y - sel_.at.y) > 0.05f)
                now_yaw_ = from_yaw_ + (std::atan2(p.x - sel_.at.x, p.y - sel_.at.y) - std::atan2(from_.x - sel_.at.x, from_.y - sel_.at.y)) / k_deg;
        } else if (drag_ == Drag::move) {
            if (at_height(sel_.at.z, p)) {
                now_at_.x = p.x + off_.x, now_at_.y = p.y + off_.y;
                snapped_ = false;
                if (sel_.kind == Kind::object) {
                    now_at_.z = sel_.at.z + e_.scene().ground_z(now_at_.x, now_at_.y) - e_.scene().ground_z(sel_.at.x, sel_.at.y), now_yaw_ = from_yaw_;
                    if (snap) snapped_ = snap_object(e_.scene().omsi() / omsi::text_path(sel_.file), sel_.id, now_at_, now_yaw_, false);
                } else if (snap) {
                    Joint j;
                    now_yaw_ = from_yaw_, now_at_.z = sel_.at.z;
                    if (joint_near(now_at_.x, now_at_.y, 4.f, j, sel_.id)) now_at_ = street_from(j, e_.scene().omsi() / omsi::text_path(sel_.file), false), now_yaw_ = j.out, snapped_ = true;
                }
                snap_mark_ = now_at_;
            }
        } else if (drag_ == Drag::end || drag_ == Drag::street) {
            if (e_.on_ground(t.x, t.y, p)) {
                const float reach = std::clamp((p - e_.camera.eye).len() * 0.05f, 4.f, 12.f);
                const bool line = drag_ == Drag::street;
                const V3 a = line ? street_a_ : V3{ghost_spline_.position.x, ghost_spline_.position.y, ghost_spline_.position.z};
                float h;
                joined_ = snapped_ = snap && std::hypot(p.x - a.x, p.y - a.y) > reach && joint_near(p.x, p.y, reach, joint_, line ? 0 : sel_.id);
                p.z += .05f;
                if (joined_) p = street_from(joint_, e_.scene().omsi() / omsi::text_path(line ? place_file : sel_.file), true);
                else if (snap && line && std::hypot(p.x - a.x, p.y - a.y) > reach * 2.f) snapped_ = street_near(p.x, p.y, reach * 0.7f, p, h);
                now_at_ = snap_mark_ = p;
                if (line) laid_ = lay(a, street_heading_, street_free_, p, joined_ ? &joint_ : nullptr);
                else {
                    auto& s = ghost_spline_;
                    ospl::fit_spline_to_xy(s.position.x, s.position.y, s.heading_deg, p.x, p.y, s.length, s.radius);
                    if (std::fabs(s.radius) > 3000.f) s.radius = 0;
                }
            }
        }
        return true;
    }
    // lifted
    const Drag was = drag_;
    drag_ = Drag::none, finger_ = -1;
    const bool keep = t.action == Touch::up;
    if (was == Drag::brush) {
        if (keep && stroke_) stroke_->commit();
        stroke_ = nullptr;
    } else if (!keep || !moved_) {
        r.hidden_objects.clear();
        if (keep && was != Drag::street) { // (a tap on what is selected: what lies under it?)
            const auto h = e_.pick(t.x, t.y);
            if (h.id != sel_.id) select(h);
        }
    } else if (was == Drag::turn) {
        if (!set_place(sel_.at.x, sel_.at.y, 0, false, now_yaw_, sel_.pitch, sel_.bank)) r.hidden_objects.clear();
    } else if (was == Drag::move) {
        const bool obj = sel_.kind == Kind::object;
        const auto* o = obj && snapped_ ? osco::load_sco(e_.scene().omsi() / omsi::text_path(sel_.file)) : nullptr;
        const bool z = !obj || (o && !o->paths.empty() && osco::skip_terrain_add(*o)); // (an object's height: as it was over the ground; a crossing's: its street's)
        if (!set_place(now_at_.x, now_at_.y, now_at_.z, z, now_yaw_, sel_.pitch, sel_.bank)) r.hidden_objects.clear();
    } else if (was == Drag::end) {
        set_street(ghost_spline_.length, ghost_spline_.radius, sel_.pitch, sel_.bank);
    } else if (was == Drag::street) {
        float all = 0;
        for (const auto& q : laid_) all += q.length;
        if (all > 1.f) {
            sel_ = {};
            (void)put_streets(place_file, laid_, now_at_.z, street_prev_, joined_ && joint_.start ? joint_.id : 0);
        }
        laid_.clear();
    }
    return true;
}
void Editor::tap(float x, float y) {
    if (tool == Tool::place && !place_file.empty()) {
        V3 p;
        if (!e_.on_ground(x, y, p)) return;
        float yaw = e_.orbit.yaw;
        V3 q = p;
        const bool on = snap && snap_object(e_.scene().omsi() / omsi::text_path(place_file), 0, q, yaw, true);
        if (on) p = q;
        if (put_object(place_file, p.x, p.y, yaw) && on && sel_.movable) {
            // (a crossing takes the height of its street, as part of the same step)
            const auto d = e_.scene().data(sel_.tile);
            const auto* s = osco::load_sco(e_.scene().omsi() / omsi::text_path(place_file));
            if (const auto it = by_id(d->objects, sel_.id); s && osco::skip_terrain_add(*s) && !s->paths.empty() && it != d->objects.end() && std::fabs(it->position.z - q.z) > 0.01f) {
                auto was = std::move(undo_.back());
                undo_.pop_back();
                if (set_place(p.x, p.y, q.z, true, yaw, 0, 0)) undo_.back().before = was.before, undo_.back().sel_before = was.sel_before;
                else undo_.push_back(std::move(was));
            }
        }
        return;
    }
    if (tool == Tool::join) return join_at(x, y);
    if (tool == Tool::cross) {
        V3 p;
        if (e_.on_ground(x, y, p)) cross_at(p, e_.pick(x, y));
        return;
    }
    select(e_.pick(x, y));
}
void Editor::cross_at(V3 p, const Hit& h) {
    cross_old_ = 0;
    const int n = crossing.n;
    const auto options = crossing.options;
    crossing = {}, crossing.n = n, crossing.options = options, crossing.at = p;
    if (h.kind != Kind::none && h.kind != Kind::terrain && h.kind != Kind::spline && crossing_note) {
        const auto d = e_.scene().data(h.tile);
        if (const auto it = by_id(d->objects, h.id); d && it != d->objects.end())
            if (const auto o = crossing_note(it->sco_path); !o.empty()) { // one made before: it is taken up again as it is
                float ox, oy, size;
                e_.scene().corner(h.tile, ox, oy, size);
                cross_old_ = cross_made_ = h.id, cross_old_tile_ = cross_made_tile_ = h.tile, crossing.options = o, crossing.at = {ox + it->position.x, oy + it->position.y, it->position.z};
                crossing.there = crossing.ok = true, cross_edit_ = ~0ull, ++crossing.n;
                return;
            }
    }
    cross_edit_ = ~0ull;
    if (make_crossing) make_crossing(*this);
    ++crossing.n;
}
void Editor::cross_options(const std::string& o) {
    crossing.options = o;
    if (!crossing.there || !make_crossing) return;
    if (cross_edit_ == edits_ && can_undo()) undo(), redo_.clear(); // (the one just made)
    else { // something else was done since: it takes the place of the one that stands there, if it still does
        const auto d = e_.scene().data(cross_made_tile_);
        const bool there = d && by_id(d->objects, cross_made_) != d->objects.end();
        cross_old_ = there ? cross_made_ : 0, cross_old_tile_ = cross_made_tile_;
    }
    make_crossing(*this);
    ++crossing.n;
}
void Editor::hold(float x, float y) { select(e_.pick(x, y)); }

void Editor::brush_at(float x, float y, float dt) {
    auto& sc = e_.scene();
    const float reach = brush;
    float sum = 0, n = 0;
    std::vector<TileKey> near;
    for (const float dx : {-reach, 0.f, reach})
        for (const float dy : {-reach, 0.f, reach}) {
            const auto k = sc.tile_at(x + dx, y + dy);
            if (sc.has(k) && std::find(near.begin(), near.end(), k) == near.end()) near.push_back(k);
        }
    const auto each = [&](auto f) {
        for (const auto k : near) {
            float ox, oy, size;
            sc.corner(k, ox, oy, size);
            const float step = size / static_cast<float>(k_dim - 1);
            const int x0 = std::max(0, static_cast<int>((x - ox - reach) / step)), x1 = std::min(k_dim - 1, static_cast<int>((x - ox + reach) / step) + 1);
            const int y0 = std::max(0, static_cast<int>((y - oy - reach) / step)), y1 = std::min(k_dim - 1, static_cast<int>((y - oy + reach) / step) + 1);
            for (int j = y0; j <= y1; ++j)
                for (int i = x0; i <= x1; ++i) {
                    const float d = std::hypot(ox + static_cast<float>(i) * step - x, oy + static_cast<float>(j) * step - y) / std::max(reach, step);
                    if (d < 1.f) f(k, static_cast<std::size_t>(j * k_dim + i), (1.f - d * d) * (1.f - d * d));
                }
        }
    };
    // (borders are the same points in both tiles and get the same change, so they stay together)
    each([&](TileKey k, std::size_t i, float w) { sum += stroke_->ground(k)[i] * w, n += w; });
    if (n <= 0) return;
    const float mean = sum / n;
    const float by = strength * std::min(dt, 0.1f) * 4.f;
    each([&](TileKey k, std::size_t i, float w) {
        float& h = stroke_->ground(k)[i];
        if (tool == Tool::raise) h += by * w;
        else if (tool == Tool::lower) h -= by * w;
        else h += ((tool == Tool::level ? from_.z : mean) - h) * std::min(1.f, by * w);
    });
    for (const auto k : near)
        if (const auto it = stroke_->heights.find(k); it != stroke_->heights.end()) sc.set_heights(k, std::make_shared<std::vector<float>>(*it->second));
}
} // namespace feditor
