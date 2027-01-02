#include "gen/cross.hpp"

#include "omsi/junction_gen.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/street_tools.hpp"

#include <algorithm>
#include <sstream>

namespace feditor {
namespace ed = omsi::editor;
namespace osco = omsi::sco;
namespace ospl = omsi::spline;
namespace {
struct Option {
    const char* name;
    float (*get)(const ed::JunctionParams&);
    void (*set)(ed::JunctionParams&, float);
};
#define FLAG(n, f) Option{n, [](const ed::JunctionParams& p) { return p.f ? 1.f : 0.f; }, [](ed::JunctionParams& p, float v) { p.f = v != 0; }}
#define NUMBER(n, f, a, b) Option{n, [](const ed::JunctionParams& p) { return static_cast<float>(p.f); }, [](ed::JunctionParams& p, float v) { p.f = static_cast<decltype(p.f)>(std::clamp(v, a, b)); }}
const Option k_options[] = {NUMBER("kind", kind, 0.f, 1.f), NUMBER("corner", corner_radius, 1.f, 25.f), NUMBER("ring", ring_radius, 8.f, 45.f), NUMBER("lanes", ring_lanes, 1.f, 3.f),
                            FLAG("zebra", crossings), FLAG("lights", signals.enabled), FLAG("islands", refuges), FLAG("arrows", lane_arrows), FLAG("box", yellow_box),
                            FLAG("raised", raised_crossings), FLAG("slip", slip_lanes), FLAG("grass", grass), FLAG("walks", sidewalks)};
#undef FLAG
#undef NUMBER
void read(const std::string& text, ed::JunctionParams& p) {
    std::istringstream in(text);
    for (std::string t; std::getline(in, t, ';');) {
        const auto q = t.find('=');
        if (q == std::string::npos) continue;
        for (const auto& o : k_options)
            if (t.compare(0, q, o.name) == 0 && std::char_traits<char>::length(o.name) == q) o.set(p, static_cast<float>(std::atof(t.c_str() + q + 1)));
    }
    p.pedestrians = p.sidewalks;
    p.ring_width = p.ring_lanes > 1 ? 4.f * static_cast<float>(p.ring_lanes) : 7.f;
}
std::string written(const ed::JunctionParams& p) {
    std::ostringstream o;
    for (const auto& x : k_options) o << x.name << '=' << x.get(p) << ';';
    return o.str();
}
float turn(float a) { return std::remainder(a, 360.f); }
// A street near the place, in the map's metres, and how much of it is taken: [from, to) of its length
struct Near {
    TileKey tile;
    om::SplineInst s;
    float half = 4; // of its width, sidewalks and all
    float t = 0, d = 0; // its nearest point and how far that is
};
struct Arm {
    std::size_t of = 0;
    om::SplineInst s;
    bool whole = false;
    float a = 0, b = 0;
};
} // namespace

struct Crosser {
    Editor& ed_;
    std::vector<Near> near;
    V3 at;

    void gather(float reach) {
        for (const auto& [k, g] : ed_.e_.renderer().tiles()) {
            const auto d = ed_.e_.scene().data(k); // (as it is now: the picture may come later)
            if (!d) continue;
            for (auto s : d->splines) {
                s.position.x += g.b->ox, s.position.y += g.b->oy;
                if (s.set_collapsed || s.length < 0.3f || std::hypot(s.position.x - at.x, s.position.y - at.y) > reach + s.length) continue;
                const auto def = ospl::load_sli_shared(s.sli_path);
                if (!def || std::none_of(def->paths.begin(), def->paths.end(), [](const auto& p) { return p.typ == 0; })) continue;
                Near n{k, s};
                float lo = 0, hi = 0;
                for (const auto& p : def->paths) lo = std::min(lo, p.lateral - p.width * 0.5f), hi = std::max(hi, p.lateral + p.width * 0.5f);
                for (const auto& p : def->profiles)
                    for (const auto& q : p) lo = std::min(lo, q.x), hi = std::max(hi, q.x);
                n.half = std::clamp((hi - lo) * 0.5f, 2.f, 30.f);
                nearest(n, at);
                if (n.d < reach) near.push_back(n);
            }
        }
    }
    static void nearest(Near& n, V3 p) {
        n.d = 1e9f;
        const int c = std::max(1, static_cast<int>(n.s.length * 2.f));
        for (int i = 0; i <= c; ++i) {
            const float t = n.s.length * static_cast<float>(i) / static_cast<float>(c);
            const auto e = ospl::evaluate_spline(n.s, t);
            if (const float d = std::hypot(e.x - p.x, e.y - p.y); d < n.d) n.d = d, n.t = t;
        }
    }
    // Where the lines of two streets cut each other (or would, 30 m further on), the nearest to the finger.
    bool meet(V3& out) const {
        struct Line {
            std::vector<V3> p;
        };
        std::vector<Line> v;
        for (const auto& n : near) {
            Line l;
            const auto a = ospl::evaluate_spline(n.s, 0), b = ospl::evaluate_spline(n.s, n.s.length);
            const float more = 30.f;
            if (!n.s.prev_id) l.p.push_back({a.x - std::sin(a.heading_rad) * more, a.y - std::cos(a.heading_rad) * more, a.z});
            const int c = std::max(1, static_cast<int>(n.s.length / (n.s.radius == 0 ? 20.f : 2.f)));
            for (int i = 0; i <= c; ++i) {
                const auto e = ospl::evaluate_spline(n.s, n.s.length * static_cast<float>(i) / static_cast<float>(c));
                l.p.push_back({e.x, e.y, e.z});
            }
            if (!n.s.next_id) l.p.push_back({b.x + std::sin(b.heading_rad) * more, b.y + std::cos(b.heading_rad) * more, b.z});
            v.push_back(std::move(l));
        }
        V3 sum;
        float w = 0;
        float best = 35.f;
        std::vector<V3> all;
        for (std::size_t i = 0; i < v.size(); ++i)
            for (std::size_t j = i + 1; j < v.size(); ++j)
                for (std::size_t a = 1; a < v[i].p.size(); ++a)
                    for (std::size_t b = 1; b < v[j].p.size(); ++b) {
                        const V3 p = v[i].p[a - 1], r = v[i].p[a] - p, q = v[j].p[b - 1], s = v[j].p[b] - q;
                        const float x = r.x * s.y - r.y * s.x;
                        if (std::fabs(x) < 0.25f * std::hypot(r.x, r.y) * std::hypot(s.x, s.y)) continue; // (nearly the same way: no crossing)
                        const float t = ((q.x - p.x) * s.y - (q.y - p.y) * s.x) / x, u = ((q.x - p.x) * r.y - (q.y - p.y) * r.x) / x;
                        if (t < 0 || t > 1 || u < 0 || u > 1) continue;
                        const V3 m = p + r * t;
                        if (std::fabs(m.z - (q.z + s.z * u)) > 2.5f) continue; // (a bridge)
                        all.push_back(m);
                        best = std::min(best, std::hypot(m.x - at.x, m.y - at.y));
                    }
        for (const auto& m : all) // (those of one crossing are close together)
            if (std::hypot(m.x - at.x, m.y - at.y) < best + 6.f) sum = sum + m, w += 1;
        if (w == 0) return false;
        out = sum * (1.f / w);
        return true;
    }
    // What is left of the streets outside a circle round the place, and which of their ends look into it.
    std::vector<Arm> cut(float r, std::vector<std::size_t>& arms) const {
        std::vector<Arm> v;
        for (std::size_t i = 0; i < near.size(); ++i) {
            const auto& n = near[i];
            const int c = std::max(2, static_cast<int>(n.s.length * 4.f));
            const auto far = [&](int k) {
                const auto e = ospl::evaluate_spline(n.s, n.s.length * static_cast<float>(k) / static_cast<float>(c));
                return std::hypot(e.x - at.x, e.y - at.y) >= r - 0.05f;
            };
            int from = -1;
            for (int k = 0; k <= c; ++k) {
                const bool out = far(k);
                if (out && from < 0) from = k;
                if (from >= 0 && (!out || k == c)) {
                    const int to = out ? k : k - 1;
                    Arm a;
                    a.of = i, a.a = n.s.length * static_cast<float>(from) / static_cast<float>(c), a.b = n.s.length * static_cast<float>(to) / static_cast<float>(c);
                    a.whole = from == 0 && to == c;
                    a.s = a.whole ? n.s : omsi::street::piece(n.s, a.a, a.b);
                    if (a.whole || a.b - a.a > 1.f) v.push_back(a);
                    from = -1;
                }
            }
        }
        for (std::size_t i = 0; i < v.size(); ++i) {
            bool in = false;
            for (const bool start : {true, false}) {
                const auto e = ospl::evaluate_spline(v[i].s, start ? 0.f : v[i].s.length);
                const V3 w{at.x - e.x, at.y - e.y, 0};
                const float l = std::hypot(w.x, w.y), h = e.heading_rad + (start ? 3.14159265f : 0.f);
                if (l < r + 18.f && (w.x * std::sin(h) + w.y * std::cos(h)) > l * 0.6f) in = true;
                // (one that goes on into another street is no mouth)
                if (in && v[i].whole && (start ? v[i].s.prev_id : v[i].s.next_id) && l > r + 1.f) in = false;
                if (in) break;
            }
            if (in) arms.push_back(i);
        }
        return v;
    }

    void run() {
        auto& c = ed_.crossing;
        c.there = c.ok = false, c.posts = true, c.why.clear(), c.arms = c.lanes = c.walks = 0;
        at = c.at;
        ed::JunctionParams prm;
        prm.crossings = prm.lane_arrows = true;
        read(c.options, prm);
        c.options = written(prm);
        prm.signals.cycle_max = 80.f, prm.signals.min_green = 15.f, prm.signals.clear_poles = true;
        gather(70.f);
        V3 m;
        if (!ed_.cross_old_) {
            if (!meet(m)) return fail("streets");
            at = m;
        }
        for (auto& n : near) nearest(n, at);
        float half = 0;
        for (const auto& n : near)
            if (n.d < (ed_.cross_old_ ? 50.f : 12.f) + n.half) half = std::max(half, n.half);
        if (half <= 0) return fail("streets");
        const float room = prm.kind == 1 ? prm.ring_radius + prm.flare + 2.f : half + prm.corner_radius * 0.8f + (prm.crossings ? 4.f : 1.f);
        ed::JunctionResult best;
        std::vector<Arm> kept;
        int off = 1 << 30;
        std::string why = "streets";
        for (const float k : {1.f, 1.3f, 1.7f}) {
            std::vector<std::size_t> mouths;
            auto v = cut(room * k, mouths);
            if (mouths.size() < (ed_.cross_old_ ? 2u : 3u)) {
                if (mouths.size() == 2 && !straight(v, mouths)) {
                } else continue;
            }
            std::vector<om::SplineInst> pack;
            std::int32_t own = -1;
            for (const auto i : mouths) {
                auto s = v[i].s;
                for (const auto& q : pack)
                    if (q.id == s.id) s.id = own--; // (the other half of a street that was cut in two)
                pack.push_back(s);
            }
            auto r = ed::build_junction(pack, ed_.e_.scene().omsi(), prm);
            if (!r.error.empty()) {
                why = r.error;
                continue;
            }
            if (r.off_road_paths < off) off = r.off_road_paths, best = std::move(r), kept = std::move(v);
            if (!off) break;
        }
        if (off == 1 << 30) return fail(why);
        put(best, kept, prm);
    }
    static bool straight(const std::vector<Arm>& v, const std::vector<std::size_t>& m) { // only one street going through
        return v[m[0]].of == v[m[1]].of;
    }
    void fail(const std::string& why) {
        omsi::log::info("crossing: " + why);
        ed_.crossing.why = why;
    }
    fs::path file() const { // a name of its own
        const auto dir = ed_.e_.scene().omsi() / "Sceneryobjects" / "Feditor_Cruces";
        std::string map;
        for (const char ch : omsi::path_utf8(ed_.e_.scene().global().root.filename())) map += std::isalnum(static_cast<unsigned char>(ch)) ? ch : '_';
        std::error_code ec;
        for (int i = 1;; ++i)
            if (const auto f = dir / (map + "_" + std::to_string(i) + ".sco"); !fs::exists(f, ec)) return f;
    }
    void put(const ed::JunctionResult& r, const std::vector<Arm>& kept, const ed::JunctionParams& prm) {
        auto& sc = ed_.e_.scene();
        const TileKey home = sc.tile_at(r.cx, r.cy);
        if (!sc.has(home)) return fail("tile");
        const auto f = file();
        std::error_code ec;
        fs::create_directories(f.parent_path(), ec);
        std::string err;
        const auto sco = ed::write_junction_sco(r, f.parent_path(), omsi::path_utf8(f.stem()), sc.omsi(), err);
        if (sco.empty()) return fail(err.empty() ? "write" : err);
        Editor::Change c(ed_);
        // the one it takes the place of
        if (ed_.cross_old_) {
            auto& t = c.tile(ed_.cross_old_tile_);
            for (std::size_t i = t.objects.size(); i-- > 0;)
                if (i < t.objects.size() && (t.objects[i].id == ed_.cross_old_ || t.objects[i].varparent_id == ed_.cross_old_)) Editor::drop_object(t, t.objects[i].id);
        }
        // the streets: each as what is left of it
        for (std::size_t i = 0; i < near.size(); ++i) {
            std::vector<const Arm*> parts;
            for (const auto& a : kept)
                if (a.of == i) parts.push_back(&a);
            if (parts.size() == 1 && parts[0]->whole) continue;
            split(c.tile(near[i].tile), near[i], parts);
        }
        float ox, oy, size;
        sc.corner(home, ox, oy, size);
        auto& t = c.tile(home);
        const auto add = [&](const fs::path& file, float x, float y, float z, float yaw, std::vector<std::string> text, std::int32_t parent) {
            om::MapObjectInst o;
            o.sco_path = file, o.id = ed_.new_id(), o.varparent_id = parent;
            o.position.x = x - ox, o.position.y = y - oy;
            const auto* s = osco::load_sco(file);
            o.position.z = s && osco::skip_terrain_add(*s) ? z : z - sc.ground_z(x, y);
            o.rotation_deg.x = std::fmod(yaw + 720.f, 360.f);
            o.string_line_count = static_cast<std::int32_t>(text.size()), o.strings = std::move(text);
            const auto id = o.id;
            Editor::put_in(t, std::move(o));
            return id;
        };
        level(c, r);
        osco::invalidate_sco_cache(sco);
        const auto id = add(sco, r.cx, r.cy, r.cz, 0, {}, 0);
        posts(r, [&](const fs::path& p, float x, float y, float z, float yaw, int light) { add(p, x, y, z, yaw, light < 0 ? std::vector<std::string>{} : std::vector<std::string>{std::to_string(light)}, id); });
        ed_.sel_ = {};
        c.commit();
        ed_.refresh();
        auto& q = ed_.crossing;
        q.there = q.ok = true, q.at = {r.cx, r.cy, r.cz}, q.arms = static_cast<int>(r.arms.size()), q.lanes = r.car_links, q.walks = r.ped_links;
        ed_.cross_edit_ = ed_.edits_, ed_.cross_made_ = id, ed_.cross_made_tile_ = home;
        omsi::log::info("crossing " + omsi::path_utf8(sco.filename()) + ": " + std::to_string(r.arms.size()) + " streets, " + std::to_string(r.car_links) + " links, " + std::to_string(r.off_road_paths) + " off the road");
        (void)prm;
    }
    // A street's pieces in its place; what stood beside it stays where it stood, or goes with the piece that went.
    void split(om::MapTileData& t, const Near& n, const std::vector<const Arm*>& parts) {
        const auto it = std::find_if(t.splines.begin(), t.splines.end(), [&](const auto& s) { return s.id == n.s.id; });
        if (it == t.splines.end()) return;
        const auto index = static_cast<std::int32_t>(it - t.splines.begin());
        const auto was = *it;
        const auto link = [&](std::int32_t id, bool next, std::int32_t to) {
            for (auto& s : t.splines)
                if (id && s.id == id) (next ? s.next_id : s.prev_id) = to;
        };
        std::vector<std::int32_t> places;
        if (parts.empty()) {
            link(was.prev_id, true, 0), link(was.next_id, false, 0);
            Editor::drop_street(t, was.id);
            return;
        }
        for (std::size_t i = 0; i < parts.size(); ++i) {
            auto s = parts[i]->s;
            s.position.x += was.position.x - n.s.position.x, s.position.y += was.position.y - n.s.position.y;
            s.set_id = 0, s.set_count = 0;
            if (i == 0) {
                s.id = was.id;
                if (parts[0]->b < was.length) link(was.next_id, false, 0);
                if (parts[0]->a > 0) link(was.prev_id, true, 0);
                t.splines[static_cast<std::size_t>(index)] = s, places.push_back(index);
            } else {
                s.id = ed_.new_id();
                if (parts[i]->b >= was.length) link(was.next_id, false, s.id);
                places.push_back(static_cast<std::int32_t>(t.splines.size()));
                t.splines.push_back(s);
            }
        }
        std::vector<std::int32_t> gone;
        for (auto& a : t.spline_attachments) {
            if (a.spline_index != index) continue;
            const float l = a.offset_along;
            bool in = false;
            for (std::size_t i = 0; i < parts.size() && !in; ++i) {
                const float from = parts[i]->a, to = parts[i]->b;
                if (a.is_repeater) { // (from the start of the piece it reaches)
                    const float end = l + a.repeat_range, step = std::max(a.repeat_step, 0.1f);
                    const float first = l >= from ? l : l + std::ceil((from - l) / step) * step;
                    if (first > to || first > end) continue;
                    a.offset_along = first - from, a.repeat_range = std::min(end, to) - first;
                } else if (l < from || l > to) continue;
                else a.offset_along = l - from;
                a.spline_index = places[i], in = true;
            }
            if (!in) gone.push_back(a.instance_id);
        }
        for (const auto id : gone) Editor::drop_object(t, id);
    }
    // No ground over the plate: pressed down to just under the heights of its mouths.
    void level(Editor::Change& c, const ed::JunctionResult& r) {
        auto& sc = ed_.e_.scene();
        float reach = 6;
        for (const auto& a : r.arms) reach = std::max(reach, std::hypot(a.mouth_x - r.cx, a.mouth_y - r.cy) + 2.f);
        std::vector<TileKey> tiles;
        for (const float dx : {-reach, 0.f, reach})
            for (const float dy : {-reach, 0.f, reach})
                if (const auto k = sc.tile_at(r.cx + dx, r.cy + dy); sc.has(k) && std::find(tiles.begin(), tiles.end(), k) == tiles.end()) tiles.push_back(k);
        for (const auto k : tiles) {
            float ox, oy, size;
            sc.corner(k, ox, oy, size);
            const int dim = 61;
            const float step = size / static_cast<float>(dim - 1);
            const auto was = sc.heights(k);
            if (!was || was->size() != static_cast<std::size_t>(dim * dim)) continue;
            for (int j = 0; j < dim; ++j)
                for (int i = 0; i < dim; ++i) {
                    const float x = ox + static_cast<float>(i) * step, y = oy + static_cast<float>(j) * step;
                    if (std::hypot(x - r.cx, y - r.cy) > reach) continue;
                    float z = 0, w = 0;
                    for (const auto& a : r.arms) {
                        const float q = 1.f / (1.f + (x - a.mouth_x) * (x - a.mouth_x) + (y - a.mouth_y) * (y - a.mouth_y));
                        z += q * std::min(a.z_l, a.z_r), w += q;
                    }
                    const float most = (w > 0 ? z / w : r.cz) - 0.30f; // (the sidewalks' height there; the asphalt is a kerb lower)
                    const auto at_ = static_cast<std::size_t>(j * dim + i);
                    if ((*was)[at_] > most && (*was)[at_] < most + 3.f) c.ground(k)[at_] = most;
                }
        }
    }
    // The lights on their posts, with the game's own objects (as src/routegen does)
    template <class F>
    void posts(const ed::JunctionResult& r, F put) {
        if (r.signals.poles.empty()) return;
        const auto vz = ed_.e_.scene().omsi() / "Sceneryobjects" / "Verkehrszeichen_MC";
        const fs::path heads[3] = {vz / "Ampel_Kfz_1.sco", vz / "Ampel_VacArrow.sco", vz / "Ampel_Mensch_1.sco"}, mast = vz / "Mast_Ampel_klein_1.sco";
        std::error_code ec;
        if (!fs::exists(heads[0], ec)) {
            ed_.crossing.posts = false;
            return;
        }
        const auto& v = r.signals.poles;
        for (const auto& p : v) {
            auto head = heads[std::clamp(p.kind, 0, 2)];
            if (p.kind == 3) {
                if (const auto b = omsi::street::bus_signal_sco(ed_.e_.scene().omsi()); !b.empty()) put(b, p.x, p.y, p.z, p.heading_deg, p.light);
                continue;
            }
            if (!fs::exists(head, ec)) {
                if (p.kind != 1) continue;
                head = heads[0];
            }
            const float h = p.heading_deg * k_deg, fx = std::sin(h), fy = std::cos(h);
            if (p.host >= 0 && static_cast<std::size_t>(p.host) < v.size()) { // on another's post
                const auto& o = v[static_cast<std::size_t>(p.host)];
                const float q = o.heading_deg * k_deg;
                put(head, o.x - std::sin(q) * 0.32f + fx * 0.32f, o.y - std::cos(q) * 0.32f + fy * 0.32f, o.z + p.head_h, p.heading_deg, p.light);
                continue;
            }
            put(head, p.x, p.y, p.z + p.head_h, p.heading_deg, p.light);
            if (fs::exists(mast, ec)) put(mast, p.x - fx * 0.32f, p.y - fy * 0.32f, p.z, p.heading_deg, -1);
        }
    }
};

void use_crossings(Editor& e) {
    e.make_crossing = [](Editor& x) { Crosser{x, {}, {}}.run(); };
    e.crossing_note = [&e](const fs::path& sco) -> std::string {
        if (!ed::is_feditor_junction(sco)) return {};
        ed::JunctionNote n;
        return ed::read_junction_note(sco, e.scene_omsi(), n) ? written(n.prm) : std::string();
    };
}
} // namespace feditor
