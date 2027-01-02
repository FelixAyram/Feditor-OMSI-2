// What an OMSI map hangs on its streets and on other things: lamps, posts, signs and trees. Where each of them stands is
// reckoned by Feditor's own map code.
#include "ets2/omsi_io.hpp"

#include "omsi/map_attachment.hpp"
#include "omsi/map_types.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_types.hpp"

#include <algorithm>
#include <unordered_map>

namespace omsi::ets2::om {

std::vector<Object> read_attached(const fs::path& omsi_root, const fs::path& map_dir, const Map& m) {
    std::vector<Object> out;
    const auto g = map::load_global_map(map_dir / "global.cfg");
    if (!g) return out;
    std::error_code ec;
    const auto named = [&](const fs::path& p) {
        const auto rel = p.lexically_relative(omsi_root);
        std::string s = path_utf8(rel.empty() ? p : rel);
        std::replace(s.begin(), s.end(), '/', '\\');
        return s;
    };
    for (const auto& r : g->tiles) {
        if (!m.tiles.count({r.grid_x, r.grid_y})) continue;
        const auto d = map::load_map_tile(r.tile_path, omsi_root);
        if (!d) continue;
        const double ox = r.grid_x * m.tile_m, oy = r.grid_y * m.tile_m;
        const auto put = [&](const fs::path& sco, double x, double y, double z, double yaw, double pitch, double bank, const std::vector<std::string>& text) {
            Object o;
            o.sco = named(sco), o.x = ox + x, o.y = oy + y, o.z = z, o.rot = yaw, o.pitch = pitch, o.bank = bank, o.labels = text;
            o.absolute = true;
            out.push_back(std::move(o));
        };
        for (const auto& a : d->spline_attachments) {
            if (a.spline_index < 0 || static_cast<std::size_t>(a.spline_index) >= d->splines.size()) continue;
            for (const auto& hit : map::enumerate_spline_attachment_along_chain(a, d->splines[static_cast<std::size_t>(a.spline_index)], d->splines)) {
                const auto s = std::find_if(d->splines.begin(), d->splines.end(), [&](const auto& q) { return q.id == hit.spline_id; });
                if (s == d->splines.end()) continue;
                const auto p = map::compute_spline_attachment_pose(*s, a, hit.along, std::nullopt, a.tangential);
                put(a.sco_path, p.x, p.y, p.z, p.yaw_deg, p.pitch_deg, p.bank_deg, a.object_text_lines);
            }
        }
        std::unordered_map<std::int32_t, const map::MapObjectInst*> by;
        for (const auto& o : d->objects) by[o.id] = &o;
        for (const auto& a : d->attachments) {
            const auto it = by.find(a.parent_id);
            const auto p = it == by.end() ? std::nullopt : map::compute_attach_obj_pose(a, *it->second);
            if (!p) continue;
            double under = 0; // (its parent counts from the ground, or from the sea)
            if (const auto* sc = sco::load_sco(it->second->sco_path); !sc || !sco::skip_terrain_add(*sc)) (void)m.ground(ox + it->second->position.x, oy + it->second->position.y, under);
            put(a.sco_path, p->x, p->y, under + p->z, p->yaw_deg, p->pitch_deg, p->bank_deg, a.object_text_lines);
        }
    }
    return out;
}

} // namespace omsi::ets2::om
