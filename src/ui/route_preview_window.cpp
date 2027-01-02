// What a bus line's map will have, before it is generated: the lines, the streets round them (only the ones that will be
// made in colour), the tiles and the aerial photo. Streets, lanes, bike lanes, tiles, houses, AI lines and buses are
// chosen here (omsi::routegen::RouteEdits); nothing is written until "Generar mapa".
#include "omsi/game_text.hpp"
#include "omsi/gen_speed.hpp"
#include "omsi/map_geo_tools.hpp"
#include "omsi/route_map_gen.hpp"
#include "routegen/bus_bays.hpp"
#include "routegen/osm_data.hpp"
#include "routegen/route_preview.hpp"
#include "routegen/stop_bays.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/map_editor_imgui_panel.hpp"
#include "ui/map_hub.hpp"
#include "ui/own_line_window.hpp"
#include "ui/object_list_window.hpp"
#include "ui/texture_options.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <cstdlib>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;
using rg::EditSeg;
using rg::edit_seg;
using rg::TileXY;
using rg::V2d;

namespace {

constexpr std::uint32_t kStreet = theme::accent, kMotorway = 0x6FA8FF, kMetrobus = 0xE8705F, kBike = 0x7ED98B, kOther = 0xB794E8;
constexpr std::uint32_t kLines[] = {0x4FC3F7, 0xFF8A65, 0xBA9BFF, 0xF06292, 0xFFD54F, 0x4DD0C1, 0xFFAB91, 0x90CAF9};

ImU32 col(std::uint32_t hex, float a = 1.f) { return ImGui::ColorConvertFloat4ToU32(theme::rgb(hex, a)); }

// a segment's state now (what the job said, with the changes since): bits
enum : std::uint8_t { kGen = 1, kRoute = 2, kAdded = 4, kDropped = 8, kNoHouse = 16 };

struct SegHash {
    std::size_t operator()(const EditSeg& s) const {
        return static_cast<std::size_t>(static_cast<std::uint64_t>(s.first) * 0x9E3779B97F4A7C15ull ^ static_cast<std::uint64_t>(s.second));
    }
};
struct SegAt {
    std::uint32_t street = 0, seg = 0;
};
struct TileHash {
    std::size_t operator()(const TileXY& t) const { return static_cast<std::size_t>(static_cast<std::uint32_t>(t.first)) * 1000003u ^ static_cast<std::uint32_t>(t.second); }
};

// the photos of the tiles: at most 3 downloads at a time, shared with their threads
struct Photos {
    std::mutex mu;
    std::map<TileXY, int> state; // 1 on its way, 2 there, 3 none
    int running = 0;
};

struct LineUi {
    rg::LineVariant v;
    bool show = true;
    int color = 0;
    int slot = 0; // how far to the side it is drawn
};

struct Kept { // what was changed, for the same lines opened again
    rg::RouteEdits edits;
    int radius = 200;
};

struct PreviewState {
    bool open = false, focus = false, fitted = false;
    rg::Options opt;
    std::function<void(const rg::Options&)> start;
    std::vector<LineUi> lines;
    std::string key; // of the lines it was opened with
    std::map<std::string, Kept> kept;
    int radius = 200;

    std::shared_ptr<const rg::Preview> pv;
    rg::RouteEdits edits, opened_with;
    std::map<std::uint64_t, rg::RouteEdits> sent; // by the job's number
    std::uint64_t last_no = 0;
    std::vector<rg::RouteEdits> undo, redo;

    // worked out from pv and edits
    bool dirty = true;
    std::vector<std::vector<std::uint8_t>> eff;
    std::unordered_map<EditSeg, SegAt, SegHash> seg_at;
    std::unordered_map<EditSeg, SegAt, SegHash> stub_at; // (the first metres of a crossing street: made, the rest of the block not)
    std::unordered_map<std::int64_t, std::uint32_t> way_at;
    std::unordered_map<std::int64_t, std::array<int, 3>> orig; // way -> lanes along, against, bike lane as the map has them
    std::set<TileXY> tiles;

    // view: the plane's point at the canvas' centre, pixels a metre
    double vx = 0, vy = 0, z = 0.05;
    ImVec2 canvas{800.f, 600.f};

    int tool = 0;  // 0 streets, 1 tiles, 2 houses, 3 the depot, 4 the stops' bays
    int scope = 0; // 0 the stretches picked, 1 the whole street, 2 as far as the tile's edge
    std::vector<EditSeg> sel, target;
    bool target_dirty = true;
    bool until = false; // the next click says how far the houses go
    TileXY tile{0, 0};
    bool tile_on = false;
    bool painting = false, paint_houses = false;
    ImVec2 press{};
    bool l_photo = true, l_tiles = true, l_off = true, l_bike = true, l_other = false, l_stops = true, l_legend = true;
    char ai_filter[64]{};
    std::string ai_hover;
    char stop_filter[64]{};
    rg::BayJob bay_job; // which stops have a bay in the street, on the photo
    std::shared_ptr<const rg::Preview> bays_of;
    std::string bays_key;
    std::vector<rg::BaySpot> spots;
    int bays_seen = -1;
    int bay_list = 0; // 0 the ones with a bay, 1 the suggested, 2 the doubtful, 3 all
    std::future<std::pair<std::vector<rg::BusDepot>, std::string>> asking; // the depots round here
    std::vector<rg::BusDepot> depots;
    std::string yard; // the line whose own depot is being chosen; empty: that of all the others; more_key(): one of several
    bool asked = false;
    std::string depots_say;
    int going = -1; // the one chosen, while its streets come
    int fill = 0;   // each line from the nearest one: 1 the city's are asked for, 2 their streets come
    std::vector<int> fill_with;
    bool filled = false; // looked at once whether it is done by itself
    V2d ring{}; // the stop last looked up, marked for a while
    double ring_until = 0;
    std::string say;
    double say_until = 0;
    std::shared_ptr<Photos> photos = std::make_shared<Photos>();
    std::set<std::pair<TileXY, int>> tex_asked;
};
PreviewState& ps() {
    static PreviewState s;
    return s;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

void say(const char* t) {
    ps().say = t;
    ps().say_until = ImGui::GetTime() + 3.5;
}

std::string line_key(const rg::LineVariant& v) {
    if (rg::is_place(v)) return "@" + std::to_string(v.lat) + "," + std::to_string(v.lon);
    return std::to_string(v.osm_id) + "|" + v.gtfs_shape + (v.rail ? "|" + v.cut_from + "|" + v.cut_to + (v.turned ? "|<" : "") : std::string());
}

std::string lines_key(const std::vector<rg::LineVariant>& l) {
    std::set<std::string> k;
    for (const auto& v : l) k.insert(line_key(v));
    std::string s;
    for (const auto& q : k) s += q + "\n";
    return s;
}

const rg::PreviewLine* find_line(const rg::Preview& p, const rg::LineVariant& v) {
    for (const auto& l : p.lines)
        if (rg::same_way(l.v, v)) return &l;
    return nullptr;
}

std::size_t segs_of(const rg::PreviewStreet& st) {
    const std::size_t n = (std::min)(st.nodes.size(), st.pts.size());
    return n < 2 ? 0 : (std::min)(n - 1, st.on.size());
}

TileXY tile_at(const rg::Preview& p, V2d q) {
    std::int32_t x = 0, y = 0;
    p.fr.tile_of(q, x, y);
    return {x, y};
}

const char* kind_name(const rg::PreviewStreet& st) {
    const auto& h = st.highway;
    if (st.path || h == "cycleway") return tr_lit("Ciclovía separada");
    if (st.cls.bus_lane || h == "busway") return tr_lit("Metrobus");
    if (h.size() > 5 && h.compare(h.size() - 5, 5, "_link") == 0) return tr_lit("Rama de acceso");
    if (st.cls.rank >= 3) return tr_lit("Autopista");
    if (st.cls.rank == 2) return tr_lit("Avenida");
    if (h == "service") return tr_lit("Calle de servicio");
    return tr_lit("Calle");
}
std::uint32_t kind_color(const rg::PreviewStreet& st) {
    if (st.path || st.highway == "cycleway") return kBike;
    if (st.cls.bus_lane || st.highway == "busway") return kMetrobus;
    return st.cls.rank >= 3 ? kMotorway : kStreet;
}
bool may_have_houses(const rg::PreviewStreet& st) { return !st.path && !st.cls.bus_lane && st.cls.rank < 3; }

std::array<int, 3> lanes_now(const rg::PreviewStreet& st) {
    std::array<int, 3> r{st.cls.fwd, st.cls.back, st.cycle};
    const auto& s = ps();
    if (const auto o = s.orig.find(st.way); o != s.orig.end()) r = o->second;
    if (const auto e = s.edits.lanes.find(st.way); e != s.edits.lanes.end()) {
        if (e->second.fwd >= 0) r[0] = e->second.fwd;
        if (e->second.back >= 0) r[1] = e->second.back;
        if (e->second.cycle >= 0) r[2] = e->second.cycle;
    }
    return r;
}

// ---- changes ----
bool streets_differ(const rg::RouteEdits& a, const rg::RouteEdits& b) { // (the rest needs no work of the job's)
    return a.add != b.add || a.drop != b.drop || a.lanes != b.lanes || a.add_tiles != b.add_tiles || a.drop_tiles != b.drop_tiles || a.cycleways != b.cycleways;
}
void send_edits() {
    auto& s = ps();
    const auto it = s.sent.find(s.last_no);
    if (!streets_differ(it == s.sent.end() ? s.opened_with : it->second, s.edits)) return;
    s.last_no = rg::preview_job().set_edits(s.edits);
    s.sent[s.last_no] = s.edits;
}
// one step of undo; hold: more of the same step is to come (painting), sent when it ends
template <class F> void change(F&& f, bool hold = false, bool same_step = false) {
    auto& s = ps();
    rg::RouteEdits before = s.edits;
    f(s.edits);
    if (before == s.edits) return;
    if (!same_step) {
        s.undo.push_back(std::move(before));
        if (s.undo.size() > 100) s.undo.erase(s.undo.begin());
    }
    s.redo.clear();
    s.dirty = true;
    if (!hold) send_edits();
}
void step_back(bool forward) {
    auto& s = ps();
    auto &from = forward ? s.redo : s.undo, &to = forward ? s.undo : s.redo;
    if (from.empty()) return;
    to.push_back(std::move(s.edits));
    s.edits = std::move(from.back());
    from.pop_back();
    s.dirty = true;
    send_edits();
}

// take: false within a frame that is being drawn - the streets it looks at stay the ones it began with
void refresh(bool take = true) {
    auto& s = ps();
    auto now = take ? rg::preview_job().get() : s.pv;
    if (now != s.pv) {
        s.pv = std::move(now);
        s.dirty = s.target_dirty = true;
        s.seg_at.clear();
        s.stub_at.clear();
        s.way_at.clear();
        if (s.pv) {
            const auto& p = *s.pv;
            std::erase_if(s.sent, [&](const auto& q) { return q.first < p.edits_no && q.first != s.last_no; });
            const auto it = s.sent.find(p.edits_no);
            const auto& had = it == s.sent.end() ? s.opened_with : it->second;
            std::size_t n = 0;
            for (const auto& st : p.streets) n += segs_of(st);
            s.seg_at.reserve(n);
            s.way_at.reserve(p.streets.size());
            for (std::size_t i = 0; i < p.streets.size(); ++i) {
                const auto& st = p.streets[i];
                s.way_at.emplace(st.way, static_cast<std::uint32_t>(i));
                for (std::size_t k = 0; k < segs_of(st); ++k) {
                    const EditSeg q = edit_seg(st.nodes[k], st.nodes[k + 1]);
                    const SegAt at{static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(k)};
                    if (!s.seg_at.emplace(q, at).second) s.stub_at.emplace(q, at);
                }
                if (!had.lanes.count(st.way)) s.orig[st.way] = {st.cls.fwd, st.cls.back, had.cycleways || st.cycle ? st.cycle : (s.orig.count(st.way) ? s.orig[st.way][2] : 0)};
            }
            std::erase_if(s.sel, [&](const EditSeg& q) { return !s.seg_at.count(q); });
        }
    }
    if (!s.pv || !s.dirty) return;
    s.dirty = false;
    const auto& p = *s.pv;
    const bool stale = p.edits_no < s.last_no;
    const auto it = s.sent.find(p.edits_no);
    const auto& had = it == s.sent.end() ? s.opened_with : it->second;
    s.tiles = p.route_tiles;
    s.tiles.insert(s.edits.add_tiles.begin(), s.edits.add_tiles.end());
    for (const auto& t : s.edits.drop_tiles)
        if (!p.route_tiles.count(t)) s.tiles.erase(t);
    s.eff.resize(p.streets.size());
    for (std::size_t i = 0; i < p.streets.size(); ++i) {
        const auto& st = p.streets[i];
        auto& e = s.eff[i];
        e.assign(segs_of(st), 0);
        for (std::size_t k = 0; k < e.size(); ++k) {
            const EditSeg q = edit_seg(st.nodes[k], st.nodes[k + 1]);
            std::uint8_t f = st.on[k] == 2 ? kGen | kRoute : st.on[k] ? kGen : 0;
            if (!(f & kRoute)) {
                const bool add = !s.edits.add.empty() && s.edits.add.count(q), drop = !s.edits.drop.empty() && s.edits.drop.count(q);
                if (stale) { // (its colour right away: the job's word comes in a moment)
                    if (!add && !had.add.empty() && had.add.count(q)) f = 0;
                    if (!drop && !had.drop.empty() && had.drop.count(q)) f = kGen;
                    if (add) f = kGen;
                }
                if (add) f |= kAdded;
                if (drop) f = kDropped;
            }
            if (!s.edits.no_house.empty() && s.edits.no_house.count(q)) f |= kNoHouse;
            e[k] = f;
        }
    }
}

// (the guard of Feditor Renew, by Technicolor789: a street that is looked at must still be in the preview)
bool eff_ok(std::size_t street, std::size_t seg) {
    const auto& s = ps();
    return s.pv && street < s.pv->streets.size() && street < s.eff.size() && seg < s.eff[street].size();
}

std::uint8_t state_of(const EditSeg& q) {
    const auto& s = ps();
    const auto it = s.seg_at.find(q);
    return it == s.seg_at.end() || !eff_ok(it->second.street, it->second.seg) ? 0 : s.eff[it->second.street][it->second.seg];
}

// made, be it only its first metres
bool some_made(const EditSeg& q) {
    const auto& s = ps();
    if (state_of(q) & kGen) return true;
    const auto it = s.stub_at.find(q);
    return it != s.stub_at.end() && (s.eff[it->second.street][it->second.seg] & kGen);
}

// on: made (the tile they lie on joins the map); off: not made
void set_made(const std::vector<EditSeg>& q, bool on) {
    auto& s = ps();
    if (!s.pv || q.empty()) return;
    int route = 0, n = 0;
    change([&](rg::RouteEdits& e) {
        for (const auto& k : q) {
            const auto f = state_of(k);
            if (f & kRoute) {
                ++route;
                continue;
            }
            const auto at = s.seg_at.find(k);
            if (at == s.seg_at.end() || !eff_ok(at->second.street, at->second.seg)) continue;
            ++n;
            if (on) {
                if (!e.drop.erase(k) && !(f & kGen)) e.add.insert(k);
                const auto& st = s.pv->streets[at->second.street];
                const TileXY t = tile_at(*s.pv, (st.pts[at->second.seg] + st.pts[at->second.seg + 1]) * 0.5);
                if (!s.tiles.count(t)) e.add_tiles.insert(t), e.drop_tiles.erase(t);
            } else if (!e.add.erase(k) && some_made(k)) {
                e.drop.insert(k);
            }
        }
    });
    if (!on && route && !n) say(tr_lit("Por acá pasa la línea: no se puede sacar."));
}

void add_kind(int kind) {
    auto& s = ps();
    if (!s.pv) return;
    auto q = rg::all_of_kind(*s.pv, kind);
    std::erase_if(q, [](const EditSeg& k) { return (state_of(k) & kGen) != 0; });
    if (q.empty()) return say(tr_lit("No hay más en los tiles del mapa. Probá agrandar la zona."));
    set_made(q, true);
}

const std::vector<EditSeg>& targets() {
    auto& s = ps();
    if (!s.target_dirty) return s.target;
    s.target_dirty = false;
    std::set<EditSeg> all;
    if (s.pv)
        for (const auto& q : s.sel) {
            const auto it = s.seg_at.find(q);
            if (it == s.seg_at.end()) continue;
            all.insert(q);
            if (s.scope == 0) continue;
            const auto more = s.scope == 1 ? rg::whole_street(*s.pv, it->second.street) : rg::to_tile_edge(*s.pv, it->second.street, it->second.seg);
            all.insert(more.begin(), more.end());
        }
    s.target.assign(all.begin(), all.end());
    return s.target;
}
std::set<std::int64_t> target_ways() {
    std::set<std::int64_t> w;
    auto& s = ps();
    for (const auto& q : targets())
        if (const auto it = s.seg_at.find(q); it != s.seg_at.end() && eff_ok(it->second.street, it->second.seg)) w.insert(s.pv->streets[it->second.street].way);
    return w;
}

V2d mid_of(const EditSeg& q) {
    const auto& s = ps();
    const auto it = s.seg_at.find(q);
    if (it == s.seg_at.end() || !eff_ok(it->second.street, it->second.seg)) return {1e12, 1e12};
    const auto& st = s.pv->streets[it->second.street];
    if (it->second.seg + 1 >= st.pts.size()) return {1e12, 1e12};
    return (st.pts[it->second.seg] + st.pts[it->second.seg + 1]) * 0.5;
}

// Houses from the line's side of the street up to the block at `at`; none on the rest of it.
// The depot and what its ways need: their streets, and the tiles these lie on.
// Each line may have one of its own (RouteEdits::line_depot); the one looked at is that of PreviewState::yard.
// RouteEdits::more_depots go by "\n0", "\n1"... there; the one after the last is a new one.
std::string more_key(std::size_t i) { return "\n" + std::to_string(i); }
int more_of(const std::string& yard) { return !yard.empty() && yard[0] == '\n' ? std::atoi(yard.c_str() + 1) : -1; }
const std::vector<std::int64_t>& depot_in(const rg::RouteEdits& e, const std::string& yard) {
    static const std::vector<std::int64_t> none;
    if (yard.empty()) return e.depot;
    if (const int k = more_of(yard); k >= 0) return static_cast<std::size_t>(k) < e.more_depots.size() ? e.more_depots[static_cast<std::size_t>(k)] : none;
    const auto i = e.line_depot.find(yard);
    return i == e.line_depot.end() ? none : i->second;
}
const std::vector<std::int64_t>& depot_now() { return depot_in(ps().edits, ps().yard); }
// The depot each line of the preview leaves from: its own, else the nearest of several to where it begins.
struct Served {
    std::string yard;      // as PreviewState::yard
    double metres = 1e18;  // by the streets; 1e18: not known
    bool chosen = false;   // false: none of those there are; the generator looks for one
};
const std::vector<Served>& served(const rg::Preview& p, const rg::RouteEdits& e) {
    static std::vector<Served> s_out;
    static rg::RouteEdits s_of;
    static const rg::Preview* s_in = nullptr;
    static std::uint64_t s_no = 0;
    if (s_in == &p && s_no == p.edits_no && s_out.size() == p.lines.size() && s_of.depot == e.depot && s_of.line_depot == e.line_depot && s_of.more_depots == e.more_depots) return s_out;
    s_in = &p, s_no = p.edits_no, s_of.depot = e.depot, s_of.line_depot = e.line_depot, s_of.more_depots = e.more_depots;
    std::vector<std::string> keys;
    std::vector<std::vector<std::int64_t>> at;
    for (std::size_t i = 0; i < e.more_depots.size(); ++i) keys.push_back(more_key(i)), at.push_back(e.more_depots[i]);
    if (e.depot.size() >= 2) keys.emplace_back(), at.push_back(e.depot);
    const std::size_t several = at.size();
    for (const auto& [ref, d] : e.line_depot) keys.push_back(ref), at.push_back(d);
    const auto far_ = rg::depot_metres(p, at);
    s_out.assign(p.lines.size(), {});
    for (std::size_t l = 0; l < p.lines.size(); ++l) {
        auto& o = s_out[l];
        for (std::size_t k = several; k < keys.size(); ++k)
            if (at[k].size() >= 2 && keys[k] == p.lines[l].v.ref) o = {keys[k], far_[l][k], true};
        if (o.chosen || !several) continue;
        if (const int k = rg::nearest_depot({far_[l].begin(), far_[l].begin() + static_cast<std::ptrdiff_t>(several)}); k >= 0) o = {keys[static_cast<std::size_t>(k)], far_[l][static_cast<std::size_t>(k)], true};
        else if (e.depot.size() >= 2) o = {{}, 1e18, true};
    }
    return s_out;
}
std::vector<EditSeg> ways_of_depot(const rg::Preview& p, const rg::RouteEdits& e, const std::string& yard) {
    const auto own = [&](const std::string& ref) {
        const auto i = e.line_depot.find(ref);
        return i != e.line_depot.end() && i->second.size() >= 2;
    };
    const int more = more_of(yard);
    if (more < 0) return rg::depot_ways(p, depot_in(e, yard), [&](const rg::PreviewLine& l) { return (yard.empty() ? !own(l.v.ref) : l.v.ref == yard) ? 3 : 0; });
    // one of several: the lines that begin nearest to it, and wherever those end
    const auto& of = served(p, e);
    std::set<std::string> some;
    const auto close_by = [&](const rg::PreviewLine& l) { return of[static_cast<std::size_t>(&l - p.lines.data())].yard == yard; };
    for (const auto& l : p.lines)
        if (close_by(l)) some.insert(l.v.ref);
    return rg::depot_ways(p, depot_in(e, yard), [&](const rg::PreviewLine& l) { return close_by(l) ? 3 : some.count(l.v.ref) ? 2 : 0; });
}

// puts `next`'s depots in place of those there are, with the streets and the tiles their ways need
void use_depots(const rg::RouteEdits& next) {
    auto& s = ps();
    const auto& p = *s.pv;
    std::vector<EditSeg> ways;
    if (next.depot.size() >= 2) ways = ways_of_depot(p, next, {});
    for (const auto& [ref, d] : next.line_depot) {
        const auto w = ways_of_depot(p, next, ref);
        ways.insert(ways.end(), w.begin(), w.end());
    }
    for (std::size_t i = 0; i < next.more_depots.size(); ++i) {
        const auto w = ways_of_depot(p, next, more_key(i));
        ways.insert(ways.end(), w.begin(), w.end());
    }
    change([&](rg::RouteEdits& e) {
        for (const auto& q : e.depot_add) e.add.erase(q);
        for (const auto& t : e.depot_tiles) e.add_tiles.erase(t);
        e.depot_add.clear(), e.depot_tiles.clear();
        e.depot = next.depot, e.line_depot = next.line_depot, e.more_depots = next.more_depots;
        for (const auto& q : ways) {
            const auto it = s.seg_at.find(q);
            if (it == s.seg_at.end()) continue;
            const auto& st = p.streets[it->second.street];
            e.drop.erase(q);
            if (st.on[it->second.seg] != 2 && e.add.insert(q).second) e.depot_add.insert(q);
            for (const V2d v : {st.pts[it->second.seg], st.pts[it->second.seg + 1]}) {
                const TileXY t = tile_at(p, v);
                e.drop_tiles.erase(t);
                if (!p.route_tiles.count(t) && e.add_tiles.insert(t).second) e.depot_tiles.insert(t);
            }
        }
    });
}

bool set_depot(std::vector<std::int64_t> to) {
    auto& s = ps();
    if (!s.pv) return false;
    const auto& p = *s.pv;
    rg::RouteEdits next = s.edits; // (as it will be: the ways of all the depots are worked out again)
    const int more = more_of(s.yard);
    if (more >= 0) {
        auto& m = next.more_depots;
        const auto k = static_cast<std::size_t>(more);
        if (k >= m.size() && !to.empty()) m.push_back(to), s.yard = more_key(m.size() - 1);
        else if (k < m.size() && to.empty()) m.erase(m.begin() + more), s.yard.clear();
        else if (k < m.size()) m[k] = to;
    } else if (s.yard.empty()) next.depot = to;
    else if (to.empty()) next.line_depot.erase(s.yard);
    else next.line_depot[s.yard] = to;
    if (to.size() >= 2 && ways_of_depot(p, next, s.yard).empty()) {
        if (more >= 0) say(tr_lit("Ninguna línea que empiece a menos de 20 km por calle tiene a ese depósito como el más cercano, o no se llega por las calles que hay."));
        else say(tr_lit("Desde ese depósito no se llega a la línea por las calles que hay: elegí otra calle o ampliá el radio."));
        return false;
    }
    use_depots(next);
    return true;
}

void houses_until(V2d at) {
    auto& s = ps();
    s.until = false;
    if (!s.pv || s.sel.empty()) return;
    std::vector<EditSeg> chain = targets();
    if (chain.size() < 2) // (one block picked: its street within the tile)
        if (const auto it = s.seg_at.find(s.sel.back()); it != s.seg_at.end()) chain = rg::to_tile_edge(*s.pv, it->second.street, it->second.seg);
    if (chain.empty()) return;
    std::size_t cut = 0;
    double best = 1e18;
    for (std::size_t i = 0; i < chain.size(); ++i)
        if (const auto it = s.seg_at.find(chain[i]); it != s.seg_at.end()) {
            const auto& st = s.pv->streets[it->second.street];
            if (const double d = rg::seg_dist(at, st.pts[it->second.seg], st.pts[it->second.seg + 1]); d < best) best = d, cut = i;
        }
    std::multimap<std::int64_t, std::size_t> by_node;
    for (std::size_t i = 0; i < chain.size(); ++i) by_node.emplace(chain[i].first, i), by_node.emplace(chain[i].second, i);
    std::vector<int> side(chain.size(), -1);
    side[cut] = 2;
    const auto walk = [&](std::int64_t from, int which) {
        std::vector<std::int64_t> todo{from};
        while (!todo.empty()) {
            const auto n = todo.back();
            todo.pop_back();
            for (auto [a, b] = by_node.equal_range(n); a != b; ++a)
                if (side[a->second] < 0) {
                    side[a->second] = which;
                    todo.push_back(chain[a->second].first == n ? chain[a->second].second : chain[a->second].first);
                }
        }
    };
    walk(chain[cut].first, 0);
    walk(chain[cut].second, 1);
    // which half is the line's?
    double near_[2] = {1e18, 1e18};
    for (std::size_t i = 0; i < chain.size(); ++i) {
        if (side[i] != 0 && side[i] != 1) continue;
        const V2d m = mid_of(chain[i]);
        for (const auto& l : s.pv->lines)
            for (std::size_t k = 0; k + 1 < l.pts.size(); ++k) near_[side[i]] = (std::min)(near_[side[i]], rg::seg_dist(m, l.pts[k], l.pts[k + 1]));
    }
    const int keep = near_[0] <= near_[1] ? 0 : 1;
    std::vector<int> what = side;
    for (std::size_t i = 0; i < chain.size(); ++i) { // (the other carriageway, joined to neither: as the nearest block)
        if (side[i] >= 0) continue;
        double d0 = 1e18;
        const V2d m = mid_of(chain[i]);
        for (std::size_t k = 0; k < chain.size(); ++k)
            if (side[k] >= 0)
                if (const double d = rg::len(mid_of(chain[k]) - m); d < d0) d0 = d, what[i] = side[k];
    }
    change([&](rg::RouteEdits& e) {
        for (std::size_t i = 0; i < chain.size(); ++i) {
            if (what[i] == 2 || what[i] == keep) e.no_house.erase(chain[i]);
            else e.no_house.insert(chain[i]);
        }
    });
}

// ---- drawing ----
struct View {
    ImVec2 c;
    double x, y, z;
    [[nodiscard]] ImVec2 at(V2d p) const { return {c.x + static_cast<float>((p.x - x) * z), c.y - static_cast<float>((p.y - y) * z)}; }
    [[nodiscard]] V2d world(ImVec2 p) const { return {x + (p.x - c.x) / z, y - (p.y - c.y) / z}; }
};

// points a..b on the screen, `off` metres to the right of their direction; what is under a pixel and a half is skipped
void trace(const View& v, const std::vector<V2d>& p, std::size_t a, std::size_t b, double off, std::vector<ImVec2>& out) {
    out.clear();
    if (p.size() < 2 || a >= p.size()) return; // never underflow on empty/short pts
    b = (std::min)(b, p.size() - 1);
    if (a > b) return;
    for (std::size_t i = a; i <= b; ++i) {
        V2d q = p[i];
        if (off != 0) {
            const V2d u = i > a ? rg::norm(p[i] - p[i - 1]) : rg::norm(p[i + 1] - p[i]);
            const V2d w = i < b ? rg::norm(p[i + 1] - p[i]) : u;
            const V2d n = rg::norm(rg::right_of(u) + rg::right_of(w));
            q = q + n * (off / (std::max)(0.5, rg::dot(n, rg::right_of(u))));
        }
        const ImVec2 s = v.at(q);
        if (!out.empty() && i < b) {
            const float dx = s.x - out.back().x, dy = s.y - out.back().y;
            if (dx * dx + dy * dy < 2.3f) continue;
        }
        out.push_back(s);
    }
}
// a whole line `off` pixels to the right of its way. What is shorter than that on the screen goes first: each little turn
// back (a loop at a stop) would throw the line over to its other side and back, a zigzag as wide as the offset
void beside(const View& v, const std::vector<V2d>& p, double off, std::vector<ImVec2>& out) {
    out.clear();
    static std::vector<V2d> q;
    q.clear();
    const double least = (std::max)(1.5, 1.5 * std::fabs(off)) / v.z;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const bool last = i + 1 == p.size();
        if (!q.empty() && rg::len(p[i] - q.back()) < (last ? 1e-6 : least)) continue;
        q.push_back(p[i]);
    }
    if (q.size() < 2) return;
    for (std::size_t i = 0; i < q.size(); ++i) {
        const V2d u = rg::norm(i ? q[i] - q[i - 1] : q[1] - q[0]), w = i + 1 < q.size() ? rg::norm(q[i + 1] - q[i]) : u;
        const V2d a = rg::right_of(u), b = rg::right_of(w);
        if (rg::dot(u, w) < -0.3) { // (back the way it came: round the end)
            out.push_back(v.at(q[i] + a * (off / v.z)));
            out.push_back(v.at(q[i] + b * (off / v.z)));
            continue;
        }
        const V2d n = rg::norm(a + b);
        out.push_back(v.at(q[i] + n * (off / v.z / (std::max)(0.5, rg::dot(n, a)))));
    }
}
void line_of(ImDrawList* dl, const std::vector<ImVec2>& p, ImU32 c, float th) {
    if (p.size() >= 2) dl->AddPolyline(p.data(), static_cast<int>(p.size()), c, 0, th);
}
void dashes(ImDrawList* dl, const std::vector<ImVec2>& p, ImU32 c, float th, float on, float off) {
    const ImVec2 lo = dl->GetClipRectMin(), hi = dl->GetClipRectMax();
    float t = 0; // along the pattern
    for (std::size_t i = 0; i + 1 < p.size(); ++i) {
        const float dx = p[i + 1].x - p[i].x, dy = p[i + 1].y - p[i].y, l = std::sqrt(dx * dx + dy * dy);
        if (l < 0.01f) continue;
        if ((std::max)(p[i].x, p[i + 1].x) < lo.x || (std::min)(p[i].x, p[i + 1].x) > hi.x || (std::max)(p[i].y, p[i + 1].y) < lo.y ||
            (std::min)(p[i].y, p[i + 1].y) > hi.y) {
            t = std::fmod(t + l, on + off);
            continue;
        }
        for (float s = -t; s < l; s += on + off) {
            const float s0 = (std::max)(0.f, s), s1 = (std::min)(l, s + on);
            if (s1 > s0) dl->AddLine(ImVec2(p[i].x + dx * s0 / l, p[i].y + dy * s0 / l), ImVec2(p[i].x + dx * s1 / l, p[i].y + dy * s1 / l), c, th);
        }
        t = std::fmod(t + l, on + off);
    }
}
void arrow(ImDrawList* dl, ImVec2 at, ImVec2 d, float r, ImU32 c) { // d: a unit vector
    const ImVec2 n(-d.y, d.x);
    dl->AddTriangleFilled(ImVec2(at.x + d.x * r, at.y + d.y * r), ImVec2(at.x - d.x * r * 0.7f + n.x * r * 0.62f, at.y - d.y * r * 0.7f + n.y * r * 0.62f),
                          ImVec2(at.x - d.x * r * 0.7f - n.x * r * 0.62f, at.y - d.y * r * 0.7f - n.y * r * 0.62f), c);
}

// is it drawn at all at this distance?
bool visible_kind(const rg::PreviewStreet& st, bool made, double z) {
    const auto& s = ps();
    if (made) return true;
    if (st.path) return s.l_bike && z > 0.12;
    if (!s.l_off) return false;
    return z > 0.18 || (st.cls.rank >= 1 && z > 0.08) || st.cls.rank >= 2;
}

void fit() {
    auto& s = ps();
    if (!s.pv) return;
    V2d lo = s.pv->lo, hi = s.pv->hi;
    if (hi.x <= lo.x && hi.y <= lo.y) return;
    s.vx = (lo.x + hi.x) * 0.5;
    s.vy = (lo.y + hi.y) * 0.5;
    s.z = (std::clamp)(0.9 * (std::min)(s.canvas.x / (std::max)(100.0, hi.x - lo.x), s.canvas.y / (std::max)(100.0, hi.y - lo.y)), 0.025, 10.0);
}

fs::path photo_dir() {
    const auto& o = ps().opt;
    return (o.cache_dir.empty() ? o.omsi_root / ".feditor" / "osm" : o.cache_dir) / "preview";
}

fs::path photo_path(TileXY t) { // (each server's photos apart)
    return photo_dir() / (std::to_string(t.first) + "_" + std::to_string(t.second) + "_" + std::to_string(static_cast<int>(map::aerial_or_default(ps().opt.satellite))) + ".jpg");
}

// 2: the file is there
int photo_state(const rg::Frame& fr, TileXY t) {
    auto& s = ps();
    const fs::path file = photo_path(t);
    std::lock_guard<std::mutex> lk(s.photos->mu);
    if (const auto it = s.photos->state.find(t); it != s.photos->state.end()) return it->second;
    std::error_code ec;
    if (fs::exists(file, ec)) return s.photos->state[t] = 2;
    if (s.photos->running >= 3) return 0;
    ++s.photos->running;
    s.photos->state[t] = 1;
    std::thread([ph = s.photos, fr, t, file, from = map::aerial_or_default(s.opt.satellite)] {
        std::error_code e;
        bool ok = false;
        try {
            fs::create_directories(file.parent_path(), e);
            const V2d o = fr.tile_origin(t.first, t.second);
            map::TileWgs84Bounds b;
            fr.to_latlon(o, b.south, b.west);
            fr.to_latlon({o.x + fr.tile_span(), o.y + fr.tile_span()}, b.north, b.east);
            fs::path part = file;
            part.replace_extension(".part.jpg");
            const auto side = static_cast<float>(fr.tile_span() * fr.scale(t.second));
            if (map::download_tile_aerial_satellite(from, b, side, 512, part, map::aerial_key_saved(from)).ok) {
                fs::rename(part, file, e);
                ok = !e;
            }
            fs::remove(part, e);
        } catch (...) {
        }
        std::lock_guard<std::mutex> lk2(ph->mu);
        ph->state[t] = ok ? 2 : 3;
        --ph->running;
    }).detach();
    return 1;
}

std::uint64_t photo_texture(TileXY t, int px, int& waiting) {
    auto& s = ps();
    const std::pair<TileXY, int> k{t, px};
    if (!s.tex_asked.count(k)) {
        if (waiting >= 4) return 0; // (each one is decoded on a thread of its own)
        s.tex_asked.insert(k);
    }
    const auto q = texture_preview(photo_path(t), px);
    if (q.w == 0 && !q.failed) ++waiting;
    return q.id;
}

void draw_tiles(ImDrawList* dl, const View& v, V2d lo, V2d hi) {
    auto& s = ps();
    const auto& p = *s.pv;
    const double span = p.fr.tile_span();
    const float px = static_cast<float>(span * v.z);
    const TileXY a = tile_at(p, lo), b = tile_at(p, hi);
    const int x0 = (std::min)(a.first, b.first), x1 = (std::max)(a.first, b.first), y0 = (std::min)(a.second, b.second), y1 = (std::max)(a.second, b.second);
    if (x1 - x0 > 400 || y1 - y0 > 400) return;
    const auto rect = [&](TileXY t, ImVec2& r0, ImVec2& r1) {
        const V2d o = p.fr.tile_origin(t.first, t.second);
        r0 = v.at({o.x, o.y + span}), r1 = v.at({o.x + span, o.y});
    };
    std::vector<TileXY> seen;
    for (int x = x0; x <= x1; ++x)
        for (int y = y0; y <= y1; ++y)
            if (s.tiles.count({x, y}) || p.loaded.count({x, y})) seen.push_back({x, y});
    ImVec2 r0, r1;
    if (s.l_photo && px >= 20.f && seen.size() <= 260) {
        int waiting = 0;
        for (const auto& t : seen) {
            rect(t, r0, r1);
            std::uint64_t id = 0;
            if (photo_state(p.fr, t) == 2) {
                if (px > 330.f && seen.size() <= 30) id = photo_texture(t, 512, waiting);
                if (!id) id = photo_texture(t, px > 100.f ? 256 : 128, waiting);
            }
            const bool ours = s.tiles.count(t) > 0;
            if (id) dl->AddImage(static_cast<ImTextureID>(id), r0, r1, ImVec2(0, 0), ImVec2(1, 1), ours ? IM_COL32(200, 200, 200, 255) : IM_COL32(95, 95, 95, 255));
            else dl->AddRectFilled(r0, r1, col(theme::base, ours ? 0.9f : 0.5f));
        }
    } else {
        for (const auto& t : seen)
            if (s.tiles.count(t)) rect(t, r0, r1), dl->AddRectFilled(r0, r1, col(theme::surface, 0.75f));
    }
    if (s.tool == 1 && px > 6.f)
        for (int x = x0; x <= x1; ++x)
            for (int y = y0; y <= y1; ++y)
                if (!s.tiles.count({x, y})) rect({x, y}, r0, r1), dl->AddRect(r0, r1, col(theme::muted, 0.22f));
    if (!s.l_tiles && s.tool != 1) return;
    if (s.tool != 1)
        for (const auto& t : seen)
            if (!s.tiles.count(t) && px > 24.f) rect(t, r0, r1), dl->AddRect(r0, r1, col(theme::muted, 0.22f));
    for (const auto& t : seen) {
        if (!s.tiles.count(t)) continue;
        rect(t, r0, r1);
        const bool extra = s.edits.add_tiles.count(t) && !p.route_tiles.count(t);
        dl->AddRect(r0, r1, col(extra ? theme::success : theme::text, px > 40.f ? 0.85f : 0.45f), 0.f, 0, px > 40.f ? 2.f : 1.f);
        if (px > 220.f) {
            char l[48];
            std::snprintf(l, sizeof(l), "%d, %d", t.first, t.second);
            dl->AddText(ImVec2(r0.x + 7.f, r0.y + 5.f), col(theme::text, 0.8f), l);
        }
    }
    if (s.tile_on) {
        rect(s.tile, r0, r1);
        dl->AddRect(r0, r1, col(theme::accent_hi), 0.f, 0, 3.f);
    }
}

void draw_street(ImDrawList* dl, const View& v, std::size_t i, std::vector<ImVec2>& buf) {
    auto& s = ps();
    const auto& st = s.pv->streets[i];
    const auto& e = s.eff[i];
    const auto n = lanes_now(st);
    const double lane = st.cls.lane_dm * 0.1;
    // (its width with the lanes as they are now, before the job has said so)
    const double half = st.path ? 1.2 : (std::max)(1.5, st.cls.road_half() + (n[0] + n[1] - st.cls.fwd - st.cls.back) * lane * 0.5);
    const bool near_ = v.z > 1.1;
    const std::uint32_t tint = kind_color(st);
    for (std::size_t a = 0; a < e.size();) {
        std::size_t b = a + 1;
        while (b < e.size() && (e[b] & ~kNoHouse) == (e[a] & ~kNoHouse)) ++b;
        const std::uint8_t f = e[a];
        const float w = static_cast<float>(2 * half * v.z);
        trace(v, st.pts, a, b, 0, buf);
        if (st.path) {
            if (s.l_bike || (f & kGen)) dashes(dl, buf, col(f & kGen ? kBike : theme::disabled, f & kGen ? 1.f : 0.8f), f & kGen ? (std::max)(2.5f, w) : 1.5f, 7.f, 5.f);
        } else if (!(f & kGen)) {
            line_of(dl, buf, col(theme::muted, st.tunnel ? 0.3f : 0.55f), near_ ? 2.f : 1.f);
        } else {
            const float line = (std::max)(st.cls.rank >= 3 ? 4.f : st.cls.rank == 2 || st.cls.bus_lane ? 3.f : 2.f, near_ ? w + 4.f : w);
            if (f & kAdded) line_of(dl, buf, col(0xFFFFFF, 0.9f), line + 3.f); // (added by hand: a white rim)
            line_of(dl, buf, col(tint, 0.95f), line);
            if (near_) line_of(dl, buf, col(0x2B2B2F), w);
        }
        if (f & kDropped) dashes(dl, buf, col(theme::danger, 0.95f), 2.5f, 4.f, 7.f);
        if ((f & kGen) && !st.path && near_ && v.z > 1.8) {
            // from the left: bike lane, parking, lanes against (or along, where one drives on the left), parking, bike lane
            const double left = -half + (st.cls.cyc_l_dm + st.cls.park_l_dm) * 0.1;
            const int all = n[0] + n[1], first = s.pv->left_hand ? n[0] : n[1];
            for (int k = 1; k < all; ++k) {
                trace(v, st.pts, a, b, left + k * lane, buf);
                if (k == first) line_of(dl, buf, col(0xE8C547, 0.9f), 1.5f);
                else dashes(dl, buf, col(0xFFFFFF, 0.55f), 1.2f, static_cast<float>(3 * v.z), static_cast<float>(5 * v.z));
            }
            if (v.z > 2.6)
                for (std::size_t k = a; k < b; ++k) {
                    const V2d d = st.pts[k + 1] - st.pts[k];
                    if (rg::len(d) < 14) continue;
                    const V2d u = rg::norm(d), m = (st.pts[k] + st.pts[k + 1]) * 0.5;
                    for (int q = 0; q < all; ++q) {
                        const bool along = s.pv->left_hand ? q < n[0] : q >= n[1];
                        const ImVec2 dir(static_cast<float>(along ? u.x : -u.x), static_cast<float>(along ? -u.y : u.y));
                        arrow(dl, v.at(m + rg::right_of(u) * (left + (q + 0.5) * lane)), dir, (std::min)(9.f, static_cast<float>(1.1 * v.z)), col(0xFFFFFF, 0.75f));
                    }
                }
        }
        if (n[2] && !st.path && s.l_bike && (f & kGen))
            for (const int side : {1, 2})
                if (n[2] & side) {
                    const double o = (std::max)(half - 0.9, (std::max)(3.0, near_ ? 0.0 : w * 0.5 + 3.0) / v.z * (near_ ? 0.0 : 1.0));
                    trace(v, st.pts, a, b, side == 1 ? -o : o, buf);
                    dashes(dl, buf, col(kBike), near_ ? (std::max)(2.f, static_cast<float>(1.3 * v.z)) : 2.f, 7.f, 4.f);
                }
        a = b;
    }
    if (s.tool == 2 && may_have_houses(st) && v.z > 0.15) // houses along it: a full line on both sides, none: dashes
        for (std::size_t a = 0; a < e.size(); ++a) {
            if (!(e[a] & kGen)) continue;
            const bool none = (e[a] & kNoHouse) || ((e[a] & kAdded) && !s.edits.side_houses);
            for (const double side : {-1.0, 1.0}) {
                trace(v, st.pts, a, a + 1, side * (half + 5.0 / (std::max)(0.6, v.z)), buf);
                if (none) dashes(dl, buf, col(theme::danger, 0.85f), 2.f, 3.f, 5.f);
                else line_of(dl, buf, col(theme::success, 0.95f), 3.f);
            }
        }
}

struct Hit {
    bool ok = false;
    std::uint32_t street = 0, seg = 0;
};
Hit pick(const View& v, V2d m) {
    const auto& s = ps();
    Hit h;
    double best = 1e18;
    const double slack = 7.0 / v.z;
    for (std::size_t i = 0; i < s.pv->streets.size(); ++i) {
        const auto& st = s.pv->streets[i];
        const double tol = slack + st.cls.half();
        if (m.x < st.lo.x - tol || m.y < st.lo.y - tol || m.x > st.hi.x + tol || m.y > st.hi.y + tol) continue;
        for (std::size_t k = 0; k < s.eff[i].size(); ++k) {
            const bool made = (s.eff[i][k] & kGen) != 0;
            if (!visible_kind(st, made || (s.eff[i][k] & kDropped), v.z)) continue;
            const double w = st.path ? 1.0 : st.cls.road_half();
            const double d = rg::seg_dist(m, st.pts[k], st.pts[k + 1]);
            if (d > w + slack) continue;
            const double score = (std::max)(0.0, d - w) + d * 0.01 - (made ? 0.4 * slack : 0.0);
            if (score < best) best = score, h = {true, static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(k)};
        }
    }
    return h;
}

void draw_segs(ImDrawList* dl, const View& v, const std::vector<EditSeg>& q, ImU32 c, float th, std::vector<ImVec2>& buf) {
    const auto& s = ps();
    for (const auto& k : q)
        if (const auto it = s.seg_at.find(k); it != s.seg_at.end() && eff_ok(it->second.street, it->second.seg)) {
            trace(v, s.pv->streets[it->second.street].pts, it->second.seg, it->second.seg + 1, 0, buf);
            line_of(dl, buf, c, th);
        }
}

void legend(ImDrawList* dl, ImVec2 corner) { // corner: its bottom left
    struct Row {
        const char* text;
        std::uint32_t c;
        int how; // 0 line, 1 thick, 2 dashes, 3 thin, 4 white rim, 5 red dashes, 6 tile
    };
    const Row rows[] = {{tr_lit("Líneas elegidas"), kLines[0], 1},   {tr_lit("Calle que se genera"), kStreet, 0}, {tr_lit("Autopista"), kMotorway, 1},
                        {tr_lit("Metrobus"), kMetrobus, 0},          {tr_lit("Ciclovía"), kBike, 2},              {tr_lit("Agregada por vos"), kStreet, 4},
                        {tr_lit("Sacada por vos"), theme::danger, 5}, {tr_lit("No se genera"), theme::muted, 3},   {tr_lit("Tile del mapa"), theme::text, 6}};
    const float h = ImGui::GetTextLineHeight() + 4.f;
    float w = 0;
    for (const auto& r : rows) w = (std::max)(w, ImGui::CalcTextSize(r.text).x);
    const ImVec2 a(corner.x, corner.y - h * IM_ARRAYSIZE(rows) - 14.f);
    dl->AddRectFilled(a, ImVec2(a.x + w + 58.f, corner.y), col(theme::crust, 0.85f), 8.f);
    float y = a.y + 7.f;
    for (const auto& r : rows) {
        const float m = y + h * 0.5f - 1.f;
        const std::vector<ImVec2> l{ImVec2(a.x + 10.f, m), ImVec2(a.x + 40.f, m)};
        if (r.how == 4) line_of(dl, l, col(0xFFFFFF), 6.f);
        if (r.how == 5) line_of(dl, l, col(theme::muted, 0.6f), 1.f);
        if (r.how == 2 || r.how == 5) dashes(dl, l, col(r.c), 2.5f, r.how == 2 ? 7.f : 4.f, 5.f);
        else if (r.how == 6) dl->AddRect(ImVec2(a.x + 17.f, m - 7.f), ImVec2(a.x + 31.f, m + 7.f), col(r.c), 0.f, 0, 2.f);
        else line_of(dl, l, col(r.c), r.how == 1 ? 5.f : r.how == 3 ? 1.f : 3.f);
        dl->AddText(ImVec2(a.x + 48.f, y), col(theme::text), r.text);
        y += h;
    }
}

void hover_tip(const Hit& h) {
    const auto& s = ps();
    const auto& st = s.pv->streets[h.street];
    const auto f = s.eff[h.street][h.seg];
    const auto n = lanes_now(st);
    ImGui::BeginTooltip();
    ImGui::TextUnformatted(st.name.empty() ? kind_name(st) : st.name.c_str());
    if (!st.name.empty()) ImGui::TextDisabled("%s", kind_name(st));
    if (!st.path) {
        if (n[0] == 0 || n[1] == 0) ImGui::Text(tr_lit("%d carriles, mano única"), n[0] + n[1]);
        else ImGui::Text(tr_lit("%d + %d carriles"), n[0], n[1]);
        if (n[2]) ImGui::TextColored(theme::rgb(kBike), "%s", tr_lit("Con ciclovía"));
    }
    if (f & kRoute) ImGui::TextUnformatted(tr_lit("Se genera: pasa la línea"));
    else if ((f & kAdded) && !(f & kGen)) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Agregada, pero no entra en los tiles del mapa"));
    else ImGui::TextUnformatted(f & kGen ? tr_lit("Se genera") : tr_lit("No se genera"));
    if ((f & kGen) && may_have_houses(st) && ((f & kNoHouse) || ((f & kAdded) && !s.edits.side_houses))) ImGui::TextDisabled("%s", tr_lit("Sin casas"));
    ImGui::EndTooltip();
}

// ---- the stops' bays ----
bool bay_doubt(const rg::BaySpot& b) { return b.score >= rg::kBayMaybe && b.score < rg::kBaySure && !b.mapped && !b.denied && !rg::bay_mark(ps().edits, b.lat, b.lon, b.dir); }
bool bay_idea(const rg::BaySpot& b) { return rg::bay_idea(b, ps().edits); }

const char* bay_says(const rg::BaySpot& b) {
    const auto* m = rg::bay_mark(ps().edits, b.lat, b.lon, b.dir);
    if (m && m->is != 3) return m->is == 1 ? tr_lit("Con dársena: la marcaste vos") : tr_lit("Sin dársena: la sacaste vos");
    if (b.mapped || m) return tr_lit("Con dársena, según OpenStreetMap");
    if (b.denied) return tr_lit("Sin dársena, según OpenStreetMap");
    if (std::isnan(b.score)) return ps().bay_job.busy() ? tr_lit("Mirando la foto...") : tr_lit("Sin foto de esta parada");
    if (b.score >= rg::kBaySure) return tr_lit("Sugerida: parece tener dársena");
    return b.score >= rg::kBayMaybe ? tr_lit("Dudosa: mirá la foto") : tr_lit("Sin dársena, según la foto");
}

// The ones OpenStreetMap has a bay for in the street (bus_bay): that side of it is as wide as one.
void mapped_bays(std::vector<rg::BaySpot>& v, const rg::Preview& pv) {
    for (auto& b : v) {
        const rg::V2d u = rg::dir_of_heading(b.dir);
        double best = 14;
        b.mapped = false;
        for (const auto& st : pv.streets) {
            if (st.path || b.p.x < st.lo.x - 14 || b.p.y < st.lo.y - 14 || b.p.x > st.hi.x + 14 || b.p.y > st.hi.y + 14) continue;
            for (std::size_t i = 0; i + 1 < st.pts.size(); ++i) {
                const double along = rg::dot(rg::norm(st.pts[i + 1] - st.pts[i]), u), d = rg::seg_dist(b.p, st.pts[i], st.pts[i + 1]);
                if (d >= best || std::fabs(along) < 0.7) continue;
                best = d;
                b.mapped = ((along > 0) != pv.left_hand ? st.cls.park_r_dm : st.cls.park_l_dm) == 30;
            }
        }
        rg::tell_mapped(b, pv.stop_bays);
    }
}

// The lines' stops, looked at on the photo as soon as the lines are in. The generator draws none of what it shows: only what
// is accepted or marked here.
void update_bays() {
    auto& s = ps();
    const bool other = s.pv && s.pv != s.bays_of;
    if (s.pv && s.pv != s.bays_of) {
        s.bays_of = s.pv;
        std::vector<rg::BaySpot> v;
        for (const auto& l : s.pv->lines)
            if (!l.v.rail && !rg::is_place(l.v)) rg::add_bay_spots(v, s.pv->fr, l.pts, l.stops, l.stop_names, s.pv->left_hand);
        std::string key;
        for (const auto& b : v) {
            char t[64];
            std::snprintf(t, sizeof(t), "%.5f %.5f %d;", b.lat, b.lon, b.dir);
            key += t;
        }
        if (key != s.bays_key) {
            s.bays_key = std::move(key);
            s.bay_job.start(std::move(v), s.opt.cache_dir.empty() ? s.opt.omsi_root / ".feditor" / "osm" : s.opt.cache_dir, s.pv->left_hand);
        }
    }
    if (const int n = s.bay_job.version(); n != s.bays_seen || other) {
        s.bays_seen = n, s.spots = s.bay_job.get();
        if (s.pv) mapped_bays(s.spots, *s.pv);
    }
}

// The stop's photo, the street from left to right and its sidewalk below, and what is known of it
void bay_tip(const rg::BaySpot& b, const char* how) {
    ImGui::BeginTooltip();
    if (!b.photo.empty())
        if (const auto q = texture_preview(b.photo, 288); q.id) {
            const float w = (std::min)(576.f, ImGui::GetMainViewport()->Size.x * 0.4f);
            ImGui::Image(static_cast<ImTextureID>(q.id), ImVec2(w, w * 120.f / 288.f));
        }
    if (!b.name.empty()) ImGui::TextUnformatted(omsi::text::on_screen(b.name).c_str());
    const bool on = rg::has_bay(b, ps().edits);
    ImGui::TextColored(theme::rgb(on ? theme::success : bay_doubt(b) || bay_idea(b) ? theme::warning : theme::muted), "%s", bay_says(b));
    if (how) ImGui::TextDisabled("%s", how);
    ImGui::EndTooltip();
}

void set_bay(const rg::BaySpot& b, bool on) {
    change([&](rg::RouteEdits& e) { rg::mark_bay(e, b, on); });
}

// The one under the mouse; null: none
const rg::BaySpot* draw_bays(ImDrawList* dl, const View& v, ImVec2 p0, ImVec2 p1, bool hov) {
    const auto& s = ps();
    if (!s.l_stops || v.z < 0.14) return nullptr;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool now = s.tool == 4;
    const float r = v.z > 0.8 ? 9.f : 7.f;
    const rg::BaySpot* at = nullptr;
    float near_ = r + 6.f;
    for (const auto& b : s.spots) {
        const ImVec2 c = v.at(b.p);
        if (c.x < p0.x || c.y < p0.y || c.x > p1.x || c.y > p1.y) continue;
        if (const float d = std::hypot(c.x - mouse.x, c.y - mouse.y); now && hov && d < near_) near_ = d, at = &b;
        const bool on = rg::has_bay(b, s.edits), idea = bay_idea(b), maybe = idea || bay_doubt(b);
        if (!now && !on && !idea) continue;
        const ImVec2 a(c.x - r, c.y - r), z(c.x + r, c.y + r);
        dl->AddRectFilled(ImVec2(a.x - 2.f, a.y - 2.f), ImVec2(z.x + 2.f, z.y + 2.f), col(theme::crust, 0.9f), 4.f);
        dl->AddRectFilled(a, z, col(on ? theme::success : maybe ? theme::warning : theme::muted, on || idea ? 1.f : 0.55f), 3.f);
        if (on) { // a tick
            const ImVec2 t[3] = {ImVec2(c.x - r * 0.5f, c.y), ImVec2(c.x - r * 0.1f, c.y + r * 0.42f), ImVec2(c.x + r * 0.55f, c.y - r * 0.42f)};
            dl->AddPolyline(t, 3, col(theme::crust), 0, 2.4f);
        } else if (maybe) {
            const ImVec2 q = ImGui::CalcTextSize("?");
            dl->AddText(ImVec2(c.x - q.x * 0.5f, c.y - q.y * 0.5f), col(theme::crust), "?");
        }
    }
    if (at) dl->AddCircle(v.at(at->p), r + 6.f, col(0xFFFFFF), 24, 2.5f);
    return at;
}

void draw_canvas(ImVec2 size) {
    auto& s = ps();
    size.x = (std::max)(size.x, 100.f), size.y = (std::max)(size.y, 100.f);
    s.canvas = size;
    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + size.x, p0.y + size.y);
    ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool pressed = ImGui::IsItemActivated();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, col(theme::mantle), 8.f);
    if (!s.pv) {
        const std::string e = rg::preview_job().error(), g = rg::preview_job().stage();
        const std::string t = !e.empty() ? e : g.empty() ? std::string(tr_lit("Cargando el recorrido...")) : g;
        const float wrap = size.x * 0.8f;
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str(), nullptr, false, wrap);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f), col(e.empty() ? theme::muted : theme::danger), t.c_str(), nullptr, wrap);
        return;
    }
    const auto& p = *s.pv;
    if (!s.fitted) fit(), s.fitted = true;
    ImGuiIO& io = ImGui::GetIO();
    View v{ImVec2((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f), s.vx, s.vy, s.z};
    if (hov && io.MouseWheel != 0.f) {
        const V2d m = v.world(io.MousePos);
        s.z = (std::clamp)(s.z * std::pow(1.22, static_cast<double>(io.MouseWheel)), 0.025, 10.0);
        s.vx = m.x - (io.MousePos.x - v.c.x) / s.z;
        s.vy = m.y + (io.MousePos.y - v.c.y) / s.z;
    }
    if (pressed) s.press = io.MousePos;
    // a click is a press that hardly moved
    const float mx = io.MousePos.x - s.press.x, my = io.MousePos.y - s.press.y;
    bool dragged = false;
    for (const int b : {0, 1, 2}) dragged |= io.MouseDragMaxDistanceSqr[b] > 25.f && (ImGui::IsMouseDown(b) || ImGui::IsMouseReleased(b));
    const bool paint_tool = s.tool == 2 && !s.until;
    if (act && dragged && (ImGui::IsMouseDown(1) || ImGui::IsMouseDown(2) || (ImGui::IsMouseDown(0) && !paint_tool))) {
        s.vx -= io.MouseDelta.x / s.z;
        s.vy += io.MouseDelta.y / s.z;
    }
    v = View{v.c, s.vx, s.vy, s.z};
    const V2d m = v.world(io.MousePos), lo = v.world(ImVec2(p0.x, p1.y)), hi = v.world(ImVec2(p1.x, p0.y));
    const bool click = hov && ImGui::IsMouseReleased(0) && !dragged && mx * mx + my * my < 26.f;
    const bool rclick = hov && ImGui::IsMouseReleased(1) && !dragged && mx * mx + my * my < 26.f;
    Hit h;
    if (hov && !(act && dragged && !paint_tool) && s.tool != 1 && s.tool != 4) h = pick(v, m);
    const auto seg_of = [&](const Hit& q) {
        const auto& st = p.streets[q.street];
        return edit_seg(st.nodes[q.seg], st.nodes[q.seg + 1]);
    };

    // what the mouse does
    if (s.until) {
        if (click) houses_until(m);
    } else if (s.tool == 0) {
        if (click) {
            s.tile_on = false;
            if (!io.KeyCtrl) s.sel.clear();
            if (h.ok) {
                const auto q = seg_of(h);
                if (const auto it = std::find(s.sel.begin(), s.sel.end(), q); it != s.sel.end()) s.sel.erase(it);
                else s.sel.push_back(q);
            }
            s.target_dirty = true;
        }
    } else if (s.tool == 1) {
        if (click) {
            const TileXY t = tile_at(p, m);
            s.tile = t;
            s.tile_on = true;
            s.sel.clear();
            s.target_dirty = true;
            if (p.route_tiles.count(t)) say(tr_lit("Por este tile pasa la línea: no se puede sacar."));
            else
                change([&](rg::RouteEdits& e) {
                    if (s.tiles.count(t)) {
                        if (!e.add_tiles.erase(t)) e.drop_tiles.insert(t);
                    } else {
                        if (!e.drop_tiles.erase(t)) e.add_tiles.insert(t);
                    }
                });
        }
    } else if (s.tool == 2) {
        if (ImGui::IsMouseDown(0) && act && h.ok) {
            const auto q = seg_of(h);
            const auto f = s.eff[h.street][h.seg];
            if ((f & kGen) && may_have_houses(p.streets[h.street])) {
                const bool begin = !s.painting;
                if (begin) s.painting = true, s.paint_houses = (f & kNoHouse) != 0;
                static bool s_step = false; // (one step of undo for the whole stroke)
                if (begin) s_step = false;
                if (((f & kNoHouse) == 0) != s.paint_houses) {
                    change([&](rg::RouteEdits& e) { s.paint_houses ? static_cast<void>(e.no_house.erase(q)) : static_cast<void>(e.no_house.insert(q)); }, true, s_step);
                    s_step = true;
                }
            }
        }
    }
    if (s.painting && !ImGui::IsMouseDown(0)) s.painting = false;
    if (s.tool == 3 && !s.until) {
        if (click && h.ok) {
            const auto& st = p.streets[h.street];
            auto d = depot_now();
            if (d.size() < 2) d = {st.nodes[h.seg], st.nodes[h.seg + 1]};
            else d.push_back(rg::len(m - st.pts[h.seg]) < rg::len(m - st.pts[h.seg + 1]) ? st.nodes[h.seg] : st.nodes[h.seg + 1]);
            set_depot(std::move(d));
        }
        if (rclick && !depot_now().empty()) { // the last place drawn; then the depot itself
            auto d = depot_now();
            d.size() > 2 ? d.pop_back() : d.clear();
            set_depot(std::move(d));
        }
    } else if (rclick && h.ok && !s.until) set_made({seg_of(h)}, !(s.eff[h.street][h.seg] & kGen));
    refresh(false);

    dl->PushClipRect(p0, p1, true);
    draw_tiles(dl, v, lo, hi);
    static std::vector<ImVec2> buf;
    const double rim = 30;
    const auto in_view = [&](const rg::PreviewStreet& st) { return st.hi.x > lo.x - rim && st.lo.x < hi.x + rim && st.hi.y > lo.y - rim && st.lo.y < hi.y + rim; };
    // the ones not made first, then small to big
    for (int pass = 0; pass < 3; ++pass)
        for (std::size_t i = 0; i < p.streets.size(); ++i) {
            const auto& st = p.streets[i];
            if (!in_view(st)) continue;
            const bool any = std::any_of(s.eff[i].begin(), s.eff[i].end(), [](std::uint8_t f) { return (f & (kGen | kDropped)) != 0; });
            const int when = !any ? 0 : st.cls.rank >= 2 || st.path ? 2 : 1;
            if (when != pass || !visible_kind(st, any, v.z)) continue;
            draw_street(dl, v, i, buf);
        }
    // other lines there
    for (const auto& l : p.nearby) {
        const bool lit = l.ref == s.ai_hover;
        if (!lit && (!s.l_other || s.edits.ai_skip.count(l.ref))) continue;
        for (const auto& w : l.ways) {
            if (w.size() < 2) continue;
            trace(v, w, 0, w.size() - 1, 0, buf);
            if (lit) line_of(dl, buf, col(kOther), 6.f);
            else dashes(dl, buf, col(kOther, 0.8f), 2.f, 2.f, 5.f);
        }
    }
    // the chosen lines, each to its own side so the way there and the way back do not hide each other
    const float th = v.z > 1.1 ? 5.f : v.z > 0.12 ? 4.5f : 3.5f;
    std::string stop_tip;
    for (const auto& l : s.lines) {
        const auto* q = l.show ? find_line(p, l.v) : nullptr;
        if (!q || q->pts.size() < 2 || rg::is_place(l.v)) continue;
        const double off = (p.left_hand ? -1 : 1) * (0.5 + l.slot) * (th + 0.5);
        beside(v, q->pts, off, buf);
        line_of(dl, buf, col(theme::crust, 0.8f), th + 2.f);
        line_of(dl, buf, col(kLines[l.color % IM_ARRAYSIZE(kLines)]), th);
        if (v.z > 0.25) { // which way it runs
            float since = 60.f;
            for (std::size_t k = 0; k + 1 < buf.size(); ++k) {
                const float dx = buf[k + 1].x - buf[k].x, dy = buf[k + 1].y - buf[k].y, len_ = std::sqrt(dx * dx + dy * dy);
                since += len_;
                if (len_ < 14.f || since < 120.f) continue;
                since = 0;
                arrow(dl, ImVec2(buf[k].x + dx * 0.5f, buf[k].y + dy * 0.5f), ImVec2(dx / len_, dy / len_), 5.5f, col(theme::crust));
            }
        }
        if (s.l_stops && v.z > 0.14)
            for (std::size_t k = 0; k < q->stops.size(); ++k) {
                const ImVec2 c = v.at(q->stops[k]);
                if (c.x < p0.x || c.y < p0.y || c.x > p1.x || c.y > p1.y) continue;
                const float r = v.z > 0.8 ? 6.f : 4.f;
                dl->AddCircleFilled(c, r, col(0xFFFFFF), 14);
                dl->AddCircle(c, r, col(kLines[l.color % IM_ARRAYSIZE(kLines)]), 14, 2.f);
                if (hov && k < q->stop_names.size() && std::hypot(c.x - io.MousePos.x, c.y - io.MousePos.y) < r + 3.f) stop_tip = l.v.ref + "  ·  " + q->stop_names[k];
            }
    }
    const auto* bay = draw_bays(dl, v, p0, p1, hov && !(act && dragged));
    if (bay) {
        stop_tip.clear();
        bay_tip(*bay, rg::has_bay(*bay, s.edits) ? tr_lit("Clic: no hay dársena acá") : tr_lit("Clic: hay una dársena acá"));
        if (click) set_bay(rg::BaySpot(*bay), !rg::has_bay(*bay, s.edits));
    }
    if (!s.sel.empty()) {
        draw_segs(dl, v, targets(), col(0xFFFFFF, 0.55f), (std::max)(7.f, static_cast<float>(6 * v.z)), buf);
        draw_segs(dl, v, s.sel, col(theme::accent_hi), 4.f, buf);
    }
    if (h.ok) {
        const auto q = seg_of(h);
        draw_segs(dl, v, {q}, col(0xFFFFFF, 0.45f), (std::max)(9.f, static_cast<float>(8 * v.z)), buf);
    }
    if (s.tool == 1 && hov) {
        const TileXY t = tile_at(p, m);
        const V2d o = p.fr.tile_origin(t.first, t.second);
        const bool fixed = p.route_tiles.count(t) > 0;
        dl->AddRectFilled(v.at({o.x, o.y + p.fr.tile_span()}), v.at({o.x + p.fr.tile_span(), o.y}), col(fixed ? theme::muted : s.tiles.count(t) ? theme::danger : theme::success, 0.18f));
    }
    const auto draw_depot = [&](const std::string& yard, const std::vector<std::int64_t>& d) {
        if (d.size() < 2) return;
        const bool now = s.tool == 3 && yard == s.yard;
        const std::string label = yard.empty() ? std::string(tr_lit("Depósito")) : std::string(tr_lit("Depósito")) + " " + (more_of(yard) >= 0 ? std::to_string(more_of(yard) + 2) : yard);
        if (now) {
            static rg::RouteEdits s_of;
            static std::string s_yard;
            static const rg::Preview* s_in = nullptr;
            static std::vector<EditSeg> s_ways;
            if (s_of.depot != s.edits.depot || s_of.line_depot != s.edits.line_depot || s_of.more_depots != s.edits.more_depots || s_yard != yard || s_in != &p)
                s_of.depot = s.edits.depot, s_of.line_depot = s.edits.line_depot, s_of.more_depots = s.edits.more_depots, s_yard = yard, s_in = &p, s_ways = ways_of_depot(p, s.edits, yard);
            draw_segs(dl, v, s_ways, col(theme::warning, 0.9f), 4.f, buf);
        }
        const auto node = [&](std::int64_t n, V2d& q) {
            for (const auto& st : p.streets)
                if (const auto i = std::find(st.nodes.begin(), st.nodes.end(), n); i != st.nodes.end()) return q = st.pts[static_cast<std::size_t>(i - st.nodes.begin())], true;
            return false;
        };
        V2d a, b;
        for (std::size_t k = 2; k < d.size() && now; ++k)
            if (node(d[k], a)) dl->AddCircleFilled(v.at(a), 5.f, col(theme::warning), 14);
        if (node(d[0], a) && node(d[1], b)) {
            const ImVec2 c = v.at((a + b) * 0.5), z = ImGui::CalcTextSize(label.c_str());
            dl->AddCircleFilled(c, 8.f, col(theme::crust), 18);
            dl->AddCircleFilled(c, 6.f, col(theme::warning), 18);
            dl->AddRectFilled(ImVec2(c.x + 11.f, c.y - z.y * 0.5f - 3.f), ImVec2(c.x + z.x + 21.f, c.y + z.y * 0.5f + 3.f), col(theme::crust, 0.88f), 5.f);
            dl->AddText(ImVec2(c.x + 16.f, c.y - z.y * 0.5f), col(theme::warning), label.c_str());
        }
    };
    draw_depot({}, s.edits.depot);
    for (const auto& [ref, d] : s.edits.line_depot) draw_depot(ref, d);
    for (std::size_t i = 0; i < s.edits.more_depots.size(); ++i) draw_depot(more_key(i), s.edits.more_depots[i]);
    if (ImGui::GetTime() < s.ring_until) {
        const ImVec2 c = v.at(s.ring);
        dl->AddCircle(c, 15.f, col(theme::crust, 0.8f), 28, 6.f);
        dl->AddCircle(c, 15.f, col(theme::accent_hi), 28, 3.f);
    }
    if (!stop_tip.empty() && !(act && dragged)) ImGui::SetTooltip("%s", omsi::text::on_screen(stop_tip).c_str());
    else if (h.ok && !(act && dragged)) hover_tip(h);

    // over the map
    const auto box = [&](const std::string& said, ImVec2 at, std::uint32_t c, float wrap) {
        const std::string t = omsi::text::on_screen(said);
        const ImVec2 z = ImGui::CalcTextSize(t.c_str(), nullptr, false, wrap);
        dl->AddRectFilled(at, ImVec2(at.x + z.x + 16.f, at.y + z.y + 10.f), col(theme::crust, 0.88f), 8.f);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(at.x + 8.f, at.y + 5.f), col(c), t.c_str(), nullptr, wrap);
        return z.y + 16.f;
    };
    const float wrap = size.x - 40.f;
    float y = p0.y + 10.f;
    const char* help = s.until       ? tr_lit("Clic en el punto hasta donde van las casas · Esc: cancelar")
                       : s.tool == 1 ? tr_lit("Clic: agregar o sacar un tile · Arrastrar: mover · Rueda: zoom")
                       : s.tool == 2 ? tr_lit("Clic o arrastrar: con o sin casas · Botón derecho: mover · Rueda: zoom")
                       : s.tool == 3 ? tr_lit("Clic: poner el depósito; otros clics: por dónde va hasta la línea · Clic derecho: quitar el último")
                       : s.tool == 4 ? tr_lit("Clic en una parada: con o sin dársena · Amarillo: sugerida · Arrastrar: mover · Rueda: zoom")
                                     : tr_lit("Clic: elegir · Ctrl+clic: sumar · Clic derecho: generar o no · Rueda: zoom");
    y += box(help, ImVec2(p0.x + 10.f, y), s.until ? theme::accent : theme::muted, wrap);
    if (ImGui::GetTime() < s.say_until) box(s.say, ImVec2(p0.x + 10.f, y), theme::warning, wrap);
    if (s.l_legend && size.y > ImGui::GetTextLineHeight() * 18.f) legend(dl, ImVec2(p0.x + 10.f, p1.y - 10.f));
    { // a scale: 100 m, 1 km...
        double len_ = 10;
        while (len_ * v.z < 60) len_ *= len_ * v.z * 2 >= 60 ? 2 : len_ * v.z * 5 >= 60 ? 5 : 10;
        char l[32];
        if (len_ >= 1000) std::snprintf(l, sizeof(l), "%g km", len_ / 1000);
        else std::snprintf(l, sizeof(l), "%g m", len_);
        const float w = static_cast<float>(len_ * v.z), x = p1.x - w - 16.f, b = p1.y - 14.f;
        const ImVec2 z = ImGui::CalcTextSize(l);
        dl->AddRectFilled(ImVec2(p1.x - (std::max)(w, z.x) - 24.f, b - z.y - 12.f), ImVec2(p1.x - 8.f, p1.y - 6.f), col(theme::crust, 0.8f), 6.f);
        dl->AddLine(ImVec2(x, b), ImVec2(p1.x - 16.f, b), col(theme::text), 2.f);
        dl->AddText(ImVec2(p1.x - 16.f - z.x, b - z.y - 5.f), col(theme::text), l);
        const std::string by = map_credit(s.l_photo ? map::aerial_or_default(s.opt.satellite) : map::SatelliteProvider::OpenStreetMap);
        const float wide = ImGui::CalcTextSize(by.c_str()).x, left = p1.x - (std::max)(w, z.x) - 34.f - wide;
        if (left > p0.x + size.x * 0.35f) dl->AddText(ImVec2(left, p1.y - z.y - 8.f), col(theme::text, 0.75f), by.c_str());
    }
    dl->PopClipRect();
}

// ---- the columns ----
void note(const char* t);
void short_text(const std::string& t, float w, ImU32 c);

// A stop by its name, over all the lines: a click goes to it.
void find_stop() {
    auto& s = ps();
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##stopf", tr_lit("Buscar parada"), s.stop_filter, sizeof(s.stop_filter));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Escribí parte del nombre y tocá la parada: el mapa va hasta ahí."));
    const std::string need = rg::plain_text(s.stop_filter);
    if (need.empty() || !s.pv) return;
    struct Row {
        std::size_t line, stop;
        const rg::PreviewLine* of;
    };
    std::vector<Row> rows;
    for (std::size_t i = 0; i < s.lines.size(); ++i)
        if (const auto* q = find_line(*s.pv, s.lines[i].v))
            for (std::size_t k = 0; k < q->stops.size() && k < q->stop_names.size() && rows.size() < 200; ++k)
                if (rg::plain_text(q->stop_names[k]).find(need) != std::string::npos) rows.push_back({i, k, q});
    if (rows.empty()) return note(tr_lit("Ninguna parada con ese nombre."));
    const float row = ImGui::GetTextLineHeightWithSpacing();
    if (ImGui::BeginChild("##stops", ImVec2(0.f, row * static_cast<float>((std::min)(rows.size(), std::size_t{7})) + 14.f), ImGuiChildFlags_Borders)) {
        for (std::size_t n = 0; n < rows.size(); ++n) {
            const auto& r = rows[n];
            ImGui::PushID(static_cast<int>(n));
            const float w = ImGui::GetContentRegionAvail().x, x0 = ImGui::GetCursorPosX();
            if (ImGui::Selectable("##stop")) {
                s.ring = r.of->stops[r.stop];
                s.ring_until = ImGui::GetTime() + 8.0;
                s.vx = s.ring.x, s.vy = s.ring.y;
                s.z = (std::max)(s.z, 1.2);
                s.fitted = s.l_stops = s.lines[r.line].show = true;
            }
            ImGui::SameLine(x0);
            char b[64];
            std::snprintf(b, sizeof(b), tr_lit("%d de %d"), static_cast<int>(r.stop) + 1, static_cast<int>(r.of->stops.size()));
            const auto& l = s.lines[r.line];
            short_text(l.v.ref + "  " + r.of->stop_names[r.stop] + "  ·  " + b + (l.v.to.empty() ? "" : "  → " + l.v.to), w, col(theme::text));
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}
// text cut to the width left, whole in its tooltip
void short_text(const std::string& said, float w, ImU32 c) {
    const std::string t = omsi::text::on_screen(said);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetTextLineHeight();
    ImGui::Dummy(ImVec2((std::max)(w, 1.f), h));
    const ImVec4 clip(at.x, at.y, at.x + w, at.y + h + 2.f);
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, c, t.c_str(), nullptr, 0.f, &clip);
    if (ImGui::IsItemHovered() && ImGui::CalcTextSize(t.c_str()).x > w) ImGui::SetTooltip("%s", t.c_str());
}
void note(const char* t) {
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextColored(theme::rgb(theme::muted), "%s", t);
    ImGui::PopTextWrapPos();
}
std::string bus_name(const std::string& b) {
    const auto p = b.find_last_of("\\/");
    return p == std::string::npos ? b : b.substr(p + 1);
}
// the bus of a line: a small button with its popup
// The line's departures, hour by hour, as at the stop: a day of each kind.
void times_popup(const rg::LineVariant& v) {
    const auto t = rg::preview_job().times(v);
    if (!t || t->v.empty()) {
        if (rg::preview_job().times_busy() && !v.gtfs_shape.empty()) ImGui::TextDisabled("%s", tr_lit("Leyendo los horarios..."));
        return;
    }
    int n[7]{};
    for (const auto& d : t->v)
        for (int k = 0; k < 7; ++k) n[k] += d.days >> k & 1;
    if (ImGui::SmallButton((std::string(tr_lit("Horarios")) + "###times").c_str())) ImGui::OpenPopup("##hours");
    ImGui::SameLine();
    ImGui::TextDisabled(tr_lit("hábil %d · sáb %d · dom %d"), n[1], n[5], n[6]);
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 26.f, 0.f), ImVec2(ImGui::GetFontSize() * 40.f, ImGui::GetMainViewport()->Size.y * 0.8f));
    if (!ImGui::BeginPopup("##hours")) return;
    static int s_day = 1;
    ImGui::TextUnformatted(v.name.c_str());
    if (t->to.size() >= 8)
        ImGui::TextDisabled(tr_lit("Horarios oficiales del %s/%s al %s/%s"), t->from.substr(4, 2).c_str(), t->from.substr(0, 4).c_str(), t->to.substr(4, 2).c_str(), t->to.substr(0, 4).c_str());
    ImGui::RadioButton(tr_lit("Día hábil"), &s_day, 1);
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Sábado"), &s_day, 5);
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Domingo"), &s_day, 6);
    ImGui::Separator();
    if (ImGui::BeginTable("##h", 2, ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("h", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 2.f);
        ImGui::TableSetupColumn("m", ImGuiTableColumnFlags_WidthStretch);
        for (int h = 0; h < 24; ++h) {
            std::string m;
            for (const auto& d : t->v)
                if (d.at / 3600 == h && (d.days >> s_day & 1)) {
                    char b[8];
                    std::snprintf(b, sizeof(b), "%02d  ", d.at / 60 % 60);
                    m += b;
                }
            if (m.empty()) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::rgb(theme::accent), "%02d", h);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", m.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::EndPopup();
}

void bus_button(const std::string& ref, float w) {
    auto& s = ps();
    const auto it = s.edits.line_bus.find(ref);
    const bool own = it != s.edits.line_bus.end();
    const std::string l = own ? bus_name(it->second) : std::string(tr_lit("Bus"));
    if (own) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::accent));
    if (ImGui::Button((l + "###bus").c_str(), ImVec2(w, 0.f))) ImGui::OpenPopup("##busof");
    if (own) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", own ? it->second.c_str() : tr_lit("Elegir un bus sólo para esta línea"));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 24.f, 0.f), ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::BeginPopup("##busof")) {
        ImGui::Text("%s %s", tr_lit("Bus de la línea"), ref.c_str());
        std::string b = own ? it->second : s.opt.bus;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 24.f);
        if (route_bus_combo("##pick", b)) change([&](rg::RouteEdits& e) { e.line_bus[ref] = b; });
        ImGui::BeginDisabled(!own);
        if (ImGui::Button(tr_lit("Usar el de todas"))) {
            change([&](rg::RouteEdits& e) { e.line_bus.erase(ref); });
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
}
bool edits_box(const char* label, bool rg::RouteEdits::*m) {
    bool b = ps().edits.*m;
    if (!ImGui::Checkbox(label, &b)) return false;
    change([&](rg::RouteEdits& e) { e.*m = b; });
    return true;
}

bool is_place_map() { return !ps().lines.empty() && rg::is_place(ps().lines[0].v); }

// The streets a depot may open on, once they are here: the nearest one, a service way before any other.
struct DepotStreet {
    double cost;
    std::int64_t a, b;
};
std::vector<DepotStreet> streets_of_depot(const rg::BusDepot& d) {
    auto& s = ps();
    const V2d p = s.pv->fr.to_plane(d.lat, d.lon);
    std::vector<DepotStreet> ways;
    for (const auto& w : s.pv->streets) {
        if (w.path || w.tunnel) continue;
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            const V2d a = w.pts[i], v = w.pts[i + 1] - a;
            const double l = rg::len(v), q = l > 0 ? (std::clamp)(((p.x - a.x) * v.x + (p.y - a.y) * v.y) / (l * l), 0.0, 1.0) : 0.0, off = rg::len(a + v * q - p);
            if (off < 250) ways.push_back({off + (w.highway == "service" ? 0.0 : 60.0) + (l < 14 ? 40.0 : 0.0), w.nodes[i], w.nodes[i + 1]});
        }
    }
    std::sort(ways.begin(), ways.end(), [](const DepotStreet& a, const DepotStreet& b) { return a.cost < b.cost; });
    return ways;
}

std::string depot_name(const std::string& yard) {
    auto& s = ps();
    const auto& d = depot_in(s.edits, yard);
    if (d.size() >= 2 && s.pv)
        if (const auto i = s.seg_at.find(rg::edit_seg(d[0], d[1])); i != s.seg_at.end()) {
            const V2d at = s.pv->streets[i->second.street].pts[i->second.seg];
            const rg::BusDepot* best = nullptr;
            double off = 350;
            for (const auto& q : s.depots)
                if (const double l = rg::len(s.pv->fr.to_plane(q.lat, q.lon) - at); !q.name.empty() && l < off) off = l, best = &q;
            if (best) return best->name;
        }
    if (yard.empty()) return tr_lit("Depósito de todas las líneas");
    return std::string(tr_lit("Depósito")) + " " + (more_of(yard) >= 0 ? std::to_string(more_of(yard) + 2) : yard);
}

// Each line from the city's depot nearest to where it begins (PreviewState::fill): the ones that may be it, their streets,
// and the nearest of them by those.
void fill_depots() {
    auto& s = ps();
    if (s.fill == 1) {
        if (!s.asked || rg::preview_job().busy()) return;
        std::set<int> some;
        for (const auto& l : s.pv->lines) {
            if (l.pts.empty()) continue;
            std::vector<std::pair<double, int>> by;
            for (std::size_t i = 0; i < s.depots.size(); ++i)
                if (const double d = rg::len(s.pv->fr.to_plane(s.depots[i].lat, s.depots[i].lon) - l.pts.front()); d < rg::kDepotReach) by.push_back({d, static_cast<int>(i)});
            std::sort(by.begin(), by.end());
            for (std::size_t i = 0; i < by.size() && i < 2; ++i) some.insert(by[i].second);
        }
        s.fill_with.assign(some.begin(), some.end());
        s.fill = some.empty() ? 0 : 2;
        if (some.empty()) {
            if (s.depots_say.empty()) s.depots_say = tr_lit("Ningún depósito está a menos de 20 km de donde empiezan las líneas.");
            return;
        }
        for (const int i : some) rg::preview_job().look_at(s.depots[static_cast<std::size_t>(i)].lat, s.depots[static_cast<std::size_t>(i)].lon);
        return;
    }
    if (rg::preview_job().busy()) return;
    s.fill = 0;
    std::vector<std::vector<std::int64_t>> at;
    for (const int i : s.fill_with) {
        if (static_cast<std::size_t>(i) >= s.depots.size()) continue;
        const auto ways = streets_of_depot(s.depots[static_cast<std::size_t>(i)]);
        for (std::size_t k = 0; k < ways.size() && k < 8; ++k)
            if (!rg::depot_ways(*s.pv, {ways[k].a, ways[k].b}).empty()) {
                at.push_back({ways[k].a, ways[k].b});
                break;
            }
    }
    std::map<int, int> lines; // depot -> how many begin nearest to it
    for (const auto& m : rg::depot_metres(*s.pv, at))
        if (const int k = rg::nearest_depot(m); k >= 0) ++lines[k];
    if (lines.empty()) {
        s.depots_say = tr_lit("Desde ese depósito no se llega a la línea por las calles que hay: elegí otra calle o ampliá el radio.");
        return;
    }
    const int most = std::max_element(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    rg::RouteEdits next = s.edits;
    next.depot = at[static_cast<std::size_t>(most)];
    next.more_depots.clear();
    for (const auto& [k, n] : lines)
        if (k != most) next.more_depots.push_back(at[static_cast<std::size_t>(k)]);
    s.yard.clear();
    use_depots(next);
    char b[160];
    std::snprintf(b, sizeof(b), tr_lit("Depósitos elegidos: %d. Debajo de cada línea dice cuál le toca."), static_cast<int>(lines.size()));
    say(b);
}

// Under a line: the depot it leaves from. A click changes it, for all the ways of that line.
void line_depot_row(const rg::LineVariant& v) {
    auto& s = ps();
    if (!s.pv || v.ref.empty()) return;
    const auto* q = find_line(*s.pv, v);
    if (!q) return;
    const Served at = served(*s.pv, s.edits)[static_cast<std::size_t>(q - s.pv->lines.data())];
    std::string t = std::string(tr_lit("Sale de:")) + " " + (at.chosen ? depot_name(at.yard) : std::string(tr_lit("se elige al generar")));
    if (at.chosen && at.metres < 1e17) {
        char b[32];
        std::snprintf(b, sizeof(b), " (%.1f km)", at.metres / 1000.0);
        t += b;
    }
    if (ImGui::Selectable((t + "##yard_of").c_str())) ImGui::OpenPopup("##line_yard");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Clic para cambiar el depósito de esta línea"));
    if (!ImGui::BeginPopup("##line_yard")) return;
    const auto give = [&](std::vector<std::int64_t> d) {
        const std::string was = s.yard;
        s.yard = v.ref;
        set_depot(std::move(d));
        s.yard = was;
    };
    const bool own = s.edits.line_depot.count(v.ref) > 0;
    if (ImGui::Selectable(tr_lit("El más cercano a donde empieza"), !own) && own) give({});
    if (s.edits.depot.size() >= 2 && ImGui::Selectable((depot_name({}) + "##all").c_str())) give(std::vector<std::int64_t>(s.edits.depot));
    for (std::size_t i = 0; i < s.edits.more_depots.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const bool picked = ImGui::Selectable(depot_name(more_key(i)).c_str());
        ImGui::PopID();
        if (!picked) continue;
        give(std::vector<std::int64_t>(s.edits.more_depots[i]));
        break;
    }
    ImGui::Separator();
    if (ImGui::Selectable(tr_lit("Otro: marcarlo en el mapa"))) s.yard = v.ref, s.tool = 3, s.until = false;
    ImGui::EndPopup();
}

// Under a line: the bay it leaves from where it begins (RouteEdits::bays). A click: one for any of its stops.
void line_bay_row(const rg::LineVariant& v) {
    auto& s = ps();
    const auto* q = s.pv && !v.rail ? find_line(*s.pv, v) : nullptr;
    if (!q || q->stop_names.empty()) return;
    const auto bay = [&](std::size_t i) {
        const auto b = s.edits.bays.find(rg::bay_key(v.ref, v.to, q->stop_names[i]));
        return b == s.edits.bays.end() ? std::string() : b->second;
    };
    const std::string now = bay(0);
    if (ImGui::Selectable((std::string(tr_lit("Dársena:")) + " " + (now.empty() ? std::string(tr_lit("sin número")) : now) + "##bay_of").c_str())) ImGui::OpenPopup("##line_bays");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Clic para escribir de qué dársena sale esta línea en la terminal, como dice su cartel. Las líneas que comparten parada quedan cada una en la suya."));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.f, 0.f), ImVec2(1e9f, ImGui::GetFrameHeightWithSpacing() * 14.f));
    if (!ImGui::BeginPopup("##line_bays")) return;
    static bool s_typing = false;
    const float w = ImGui::GetFontSize() * 4.f;
    for (std::size_t i = 0; i < q->stop_names.size(); ++i) {
        if (q->stop_names[i].empty()) continue;
        ImGui::PushID(static_cast<int>(i));
        char b[12];
        std::snprintf(b, sizeof(b), "%s", bay(i).c_str());
        ImGui::SetNextItemWidth(w);
        if (ImGui::InputText("##bay", b, sizeof(b))) {
            const std::string k = rg::bay_key(v.ref, v.to, q->stop_names[i]);
            change([&](rg::RouteEdits& e) {
                if (b[0]) e.bays[k] = b;
                else e.bays.erase(k);
            }, true, s_typing);
            s_typing = true;
        }
        if (ImGui::IsItemDeactivated() && std::exchange(s_typing, false)) send_edits();
        ImGui::SameLine();
        ImGui::TextUnformatted(omsi::text::on_screen(q->stop_names[i]).c_str());
        ImGui::PopID();
    }
    ImGui::EndPopup();
}

// Where several lines begin at the same stop: a bay for each, numbered in their order.
void number_all_bays() {
    auto& s = ps();
    if (!s.pv || s.lines.size() < 2) return;
    if (ImGui::Button(tr_lit("Una dársena por línea en las terminales"), ImVec2(-1.f, 0.f))) {
        std::vector<rg::BayCall> begins;
        for (const auto& l : s.pv->lines)
            if (!l.v.rail && !l.stops.empty() && !l.stop_names.empty() && !l.stop_names[0].empty()) begins.push_back({l.v.ref, l.v.to, l.stop_names[0], l.stops[0].x, l.stops[0].y});
        const auto more = rg::number_bays(begins, s.edits.bays);
        if (more.empty()) say(tr_lit("No hay líneas que empiecen en la misma parada y estén sin dársena."));
        else {
            change([&](rg::RouteEdits& e) { e.bays.insert(more.begin(), more.end()); });
            say(tr_lit("Listo: cada línea tiene su dársena. Cambiá el número debajo de cada una."));
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("A las líneas que empiezan en la misma parada les da una dársena a cada una, numeradas en orden. Las que ya tengan número lo conservan."));
}

void go_to_bay(const rg::BaySpot& b) { // as close as a bay can be seen
    auto& s = ps();
    s.ring = b.p;
    s.ring_until = ImGui::GetTime() + 8.0;
    s.vx = b.p.x, s.vy = b.p.y;
    s.z = (std::max)(s.z, 5.0);
    s.tool = 4, s.until = false;
    s.fitted = s.l_stops = s.l_photo = true;
}

// What the photo shows, one at a time: its picture, and yes or no. Nothing of it is drawn before that.
void bay_ideas() {
    auto& s = ps();
    const rg::BaySpot* first = nullptr;
    int n = 0;
    for (const auto& b : s.spots)
        if (bay_idea(b) && ++n == 1) first = &b;
    if (!first) return;
    const rg::BaySpot b = *first;
    char t[160];
    std::snprintf(t, sizeof(t), tr_lit("Sugeridas para revisar: %d"), n);
    ImGui::TextColored(theme::rgb(theme::warning), "%s", t);
    const float w = ImGui::GetContentRegionAvail().x, gap = ImGui::GetStyle().ItemSpacing.x;
    if (!b.photo.empty())
        if (const auto q = texture_preview(b.photo, 288); q.id) {
            ImGui::Image(static_cast<ImTextureID>(q.id), ImVec2(w, w * 120.f / 288.f));
            if (ImGui::IsItemHovered()) bay_tip(b, nullptr);
            if (ImGui::IsItemClicked()) go_to_bay(b);
        }
    short_text(b.name.empty() ? std::string(tr_lit("Parada")) : b.name, w, col(theme::text));
    const float half = (w - gap) * 0.5f;
    if (ImGui::Button((std::string(tr_lit("Aceptar")) + "##bay").c_str(), ImVec2(half, 0.f))) set_bay(b, true);
    ImGui::SameLine();
    if (ImGui::Button((std::string(tr_lit("Descartar")) + "##bay").c_str(), ImVec2(half, 0.f))) set_bay(b, false);
    if (n > 1) {
        std::snprintf(t, sizeof(t), tr_lit("Aceptar todas (%d)"), n);
        if (ImGui::Button(t, ImVec2(-1.f, 0.f)))
            change([&](rg::RouteEdits& e) {
                for (const auto& q : s.spots)
                    if (rg::bay_idea(q, e)) rg::mark_bay(e, q, true);
            });
    }
}

// Which stops have a bay in the street: the user's word, and what the photo suggests.
void bay_rows() {
    auto& s = ps();
    if (!s.pv || s.spots.empty()) return;
    ImGui::SeparatorText(tr_lit("Dársenas en la calle"));
    int on = 0, doubt = 0, ideas = 0, read = 0;
    for (const auto& b : s.spots) on += rg::has_bay(b, s.edits), doubt += bay_doubt(b), ideas += bay_idea(b), read += !std::isnan(b.score);
    char t[160];
    if (s.bay_job.busy()) std::snprintf(t, sizeof(t), tr_lit("Mirando la foto de cada parada: %d de %d"), read, static_cast<int>(s.spots.size()));
    else std::snprintf(t, sizeof(t), tr_lit("%d de %d paradas con dársena"), on, static_cast<int>(s.spots.size()));
    note(t);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Las sugeridas salen de la foto aérea y puede haber errores: no se dibujan hasta que las aceptes. Tocá una para verla en el mapa; con la casilla decís si hay dársena o no."));
    if (!s.bay_job.busy() && !read) note(tr_lit("No se pudo bajar la foto: marcá a mano las que tengan."));
    bay_ideas();
    const std::string names[] = {std::string(tr_lit("Con dársena")) + " (" + std::to_string(on) + ")", std::string(tr_lit("Sugeridas")) + " (" + std::to_string(ideas) + ")", std::string(tr_lit("Dudosas")) + " (" + std::to_string(doubt) + ")", std::string(tr_lit("Todas")) + " (" + std::to_string(s.spots.size()) + ")"};
    const char* list[] = {names[0].c_str(), names[1].c_str(), names[2].c_str(), names[3].c_str()};
    ImGui::SetNextItemWidth(-1.f);
    ImGui::Combo("##bay_list", &s.bay_list, list, 4);
    static std::vector<std::size_t> s_rows; // (one whose tick was just taken away stays in the list until it is made again)
    static int s_of = -1, s_seen = -2;
    static std::size_t s_n = 0;
    static int s_on = 0, s_ideas = 0;
    const bool more = on > s_on || (s.bay_list == 1 && ideas != s_ideas); // (accepted or undone elsewhere)
    s_on = on, s_ideas = ideas;
    if (more || s_of != s.bay_list || s_seen != s.bays_seen || s_n != s.spots.size()) {
        s_of = s.bay_list, s_seen = s.bays_seen, s_n = s.spots.size();
        s_rows.clear();
        for (std::size_t i = 0; i < s.spots.size(); ++i)
            if (const auto& b = s.spots[i]; s.bay_list == 3 || (s.bay_list == 2 ? bay_doubt(b) : s.bay_list == 1 ? bay_idea(b) : rg::has_bay(b, s.edits))) s_rows.push_back(i);
    }
    if (s_rows.empty()) return;
    const float row = ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("##bays", ImVec2(0.f, row * static_cast<float>((std::min)(s_rows.size(), std::size_t{8})) + 14.f), ImGuiChildFlags_Borders)) {
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(s_rows.size()), row);
        while (clip.Step())
            for (int n = clip.DisplayStart; n < clip.DisplayEnd; ++n) {
                const auto& b = s.spots[s_rows[static_cast<std::size_t>(n)]];
                ImGui::PushID(n);
                bool has = rg::has_bay(b, s.edits);
                if (ImGui::Checkbox("##has", &has)) set_bay(rg::BaySpot(b), has);
                if (ImGui::IsItemHovered()) bay_tip(b, nullptr);
                ImGui::SameLine();
                const float x0 = ImGui::GetCursorPosX(), w = ImGui::GetContentRegionAvail().x;
                ImGui::AlignTextToFramePadding();
                if (ImGui::Selectable("##go")) go_to_bay(b);
                if (ImGui::IsItemHovered()) bay_tip(b, nullptr);
                ImGui::SameLine(x0);
                ImGui::AlignTextToFramePadding();
                short_text(b.name.empty() ? std::string(tr_lit("Parada")) : b.name, w, col(bay_doubt(b) || bay_idea(b) ? theme::warning : has ? theme::text : theme::muted));
                ImGui::PopID();
            }
    }
    ImGui::EndChild();
}

// The city's bus depots, as the map has them: one is chosen, its streets come, and the ways to the lines are worked out.
void find_depot() {
    auto& s = ps();
    if (!s.pv || is_place_map()) return;
    std::set<std::string> refs;
    for (const auto& l : s.lines)
        if (!l.v.ref.empty()) refs.insert(l.v.ref);
    const std::size_t several = s.edits.more_depots.size();
    if (const int k = more_of(s.yard); k >= 0 ? static_cast<std::size_t>(k) > several : !refs.count(s.yard)) s.yard.clear();
    const auto more_name = [&](std::size_t i) { return i < several ? std::string(tr_lit("Depósito")) + " " + std::to_string(i + 2) : std::string(tr_lit("Agregar otro depósito")); };
    if (!refs.empty()) {
        ImGui::SetNextItemWidth(-1.f);
        const std::string now = s.yard.empty() ? std::string(tr_lit("Depósito de todas las líneas")) : more_of(s.yard) >= 0 ? more_name(static_cast<std::size_t>(more_of(s.yard))) : std::string(tr_lit("Depósito de la línea")) + " " + s.yard;
        if (ImGui::BeginCombo("##yard", now.c_str())) {
            if (ImGui::Selectable(tr_lit("Depósito de todas las líneas"), s.yard.empty())) s.yard.clear();
            for (std::size_t i = 0; i <= several; ++i) {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(more_name(i).c_str(), s.yard == more_key(i))) s.yard = more_key(i);
                ImGui::PopID();
            }
            for (const auto& ref : refs) {
                if (refs.size() < 2) break;
                const std::string t = std::string(tr_lit("Depósito de la línea")) + " " + ref + (s.edits.line_depot.count(ref) ? " *" : "");
                if (ImGui::Selectable(t.c_str(), s.yard == ref)) s.yard = ref;
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Elegí una línea para darle un depósito propio: el que marques o busques acá será sólo de ella. Las demás siguen con el de todas.\nCon varios depósitos, cada turno sale del más cercano a su primera parada y vuelve ahí."));
        if (more_of(s.yard) >= 0) note(tr_lit("Marcá su calle con la herramienta Depósito o buscalo abajo. Cada turno sale del depósito más cercano a su primera parada, hasta a 20 km por calle. Las líneas con depósito propio no cambian."));
        if (const int k = more_of(s.yard); k >= 0 && static_cast<std::size_t>(k) < several && ImGui::Button(tr_lit("Quitar este depósito"), ImVec2(-1.f, 0.f))) set_depot({});
        if (!s.yard.empty() && s.edits.line_depot.count(s.yard) && ImGui::Button(tr_lit("Que use el de todas"), ImVec2(-1.f, 0.f))) set_depot({});
        if (bool b = s.edits.finds_depots(); ImGui::Checkbox(tr_lit("Usar los depósitos de OpenStreetMap"), &b)) change([&](rg::RouteEdits& e) { e.near_depots = b ? 1 : 0; });
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Los depósitos de colectivos que OpenStreetMap tenga junto a las calles del mapa se suman a los tuyos, y cada turno sale del más cercano a su primera parada."));
    }
    // (lines that begin in towns far apart: one depot does not do for all, and nobody has chosen any)
    if (!s.filled && !rg::preview_job().busy() && !s.pv->lines.empty()) {
        s.filled = true;
        const auto& e = s.edits;
        if (e.depot.empty() && e.more_depots.empty() && e.line_depot.empty() && e.near_depots == 2)
            for (const auto& l : s.pv->lines)
                if (!l.pts.empty() && !s.pv->lines[0].pts.empty() && rg::len(l.pts.front() - s.pv->lines[0].pts.front()) > 9000) s.fill = 1, s.asked = false;
    }
    ImGui::BeginDisabled(s.asking.valid() || s.fill);
    if (!refs.empty() && ImGui::Button(s.fill ? tr_lit("Buscando...") : tr_lit("Que cada línea salga del más cercano"), ImVec2(-1.f, 0.f))) s.fill = 1, s.asked = false;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr_lit("Busca los depósitos de la zona y le da a cada línea el más cercano por calle a donde empieza. Reemplaza a los que haya, menos a los propios de una línea."));
    if (ImGui::Button(s.asking.valid() ? tr_lit("Buscando...") : tr_lit("Buscar los depósitos de la ciudad"), ImVec2(-1.f, 0.f)) || (s.fill == 1 && !s.asked && !s.asking.valid())) {
        double a = 0, b = 0, c = 0, d = 0;
        s.pv->fr.to_latlon({s.pv->lo.x - 6000, s.pv->lo.y - 6000}, a, b);
        s.pv->fr.to_latlon({s.pv->hi.x + 6000, s.pv->hi.y + 6000}, c, d);
        s.depots.clear(), s.depots_say.clear(), s.asked = false;
        s.asking = std::async(std::launch::async, [a, b, c, d] {
            std::string err;
            auto v = rg::find_bus_depots(a, b, c, d, err);
            return std::pair{std::move(v), err};
        });
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr_lit("Los que figuran en OpenStreetMap hasta a 6 km. Elegís uno y todas las líneas del mapa salen de ahí y vuelven ahí."));
    if (s.asking.valid() && s.asking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto [v, err] = s.asking.get();
        s.depots = std::move(v), s.asked = true;
        if (s.depots.empty()) s.depots_say = err.empty() ? tr_lit("OpenStreetMap no tiene ninguno por acá: marcá su calle con la herramienta Depósito.") : err;
    }
    if (!s.depots_say.empty()) note(s.depots_say.c_str());
    for (std::size_t i = 0; i < s.depots.size() && i < 12; ++i) {
        ImGui::PushID(static_cast<int>(i));
        const auto& d = s.depots[i];
        if (ImGui::Selectable(d.name.empty() ? tr_lit("Depósito sin nombre") : d.name.c_str(), s.going == static_cast<int>(i))) {
            s.going = static_cast<int>(i);
            s.depots_say.clear();
            rg::preview_job().look_at(d.lat, d.lon);
        }
        ImGui::PopID();
    }
    if (s.fill) fill_depots();
    if (s.going < 0 || static_cast<std::size_t>(s.going) >= s.depots.size() || rg::preview_job().busy()) return;
    const auto ways = streets_of_depot(s.depots[static_cast<std::size_t>(s.going)]);
    s.going = -1;
    for (std::size_t i = 0; i < ways.size() && i < 8; ++i)
        if (!rg::depot_ways(*s.pv, {ways[i].a, ways[i].b}, [&](const rg::PreviewLine& l) { return s.yard.empty() || more_of(s.yard) >= 0 || l.v.ref == s.yard ? 3 : 0; }).empty()) {
            if (set_depot({ways[i].a, ways[i].b})) say(more_of(s.yard) >= 0 ? tr_lit("Listo: los turnos que empiezan cerca salen de ese depósito.") : s.yard.empty() ? tr_lit("Listo: las líneas salen de ese depósito.") : tr_lit("Listo: esa línea sale de ese depósito."));
            return;
        }
    s.depots_say = tr_lit("Desde ese depósito no se llega a la línea por las calles que hay: elegí otra calle o ampliá el radio.");
}

void draw_left() {
    auto& s = ps();
    const float full = ImGui::GetContentRegionAvail().x, gap = ImGui::GetStyle().ItemSpacing.x;
    const bool place = is_place_map();
    ImGui::SeparatorText(place ? tr_lit("Lugar") : tr_lit("Líneas"));
    int gone = -1;
    if (place) ImGui::TextWrapped("%s", s.lines[0].v.name.c_str());
    for (std::size_t i = 0; i < s.lines.size() && !place; ++i) {
        auto& l = s.lines[i];
        ImGui::PushID(static_cast<int>(i));
        const auto* q = s.pv ? find_line(*s.pv, l.v) : nullptr;
        ImGui::Checkbox("##show", &l.show);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Mostrarla en el mapa"));
        ImGui::SameLine();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float fh = ImGui::GetFrameHeight();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x, at.y + fh * 0.32f), ImVec2(at.x + 18.f, at.y + fh * 0.68f), col(kLines[l.color % IM_ARRAYSIZE(kLines)]), 3.f);
        ImGui::Dummy(ImVec2(18.f, fh));
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        std::string head = l.v.ref.empty() ? l.v.name : l.v.ref;
        if (q && q->km > 0) {
            char b[32];
            std::snprintf(b, sizeof(b), "  %.1f km", q->km);
            head += b;
        }
        const float bus_w = ImGui::GetFontSize() * 4.6f, x_w = fh;
        short_text(head, (std::max)(20.f, full - ImGui::GetCursorPosX() - bus_w - x_w - gap * 2), col(theme::text));
        ImGui::SameLine(full - bus_w - x_w - gap);
        bus_button(l.v.ref, bus_w);
        ImGui::SameLine(full - x_w);
        ImGui::BeginDisabled(s.lines.size() < 2);
        if (ImGui::Button("x", ImVec2(x_w, 0.f))) gone = static_cast<int>(i);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", s.lines.size() < 2 ? tr_lit("Tiene que quedar al menos una") : tr_lit("Sacarla: no se genera"));
        if (!l.v.whole.empty() && (i == 0 || s.lines[i - 1].v.whole != l.v.whole)) ImGui::TextWrapped("%s", l.v.whole.c_str());
        if (const auto k = l.v.osm_id ? std::string::npos : l.v.name.find(" -> "); k != std::string::npos && (l.v.from.empty() || rg::plain_text(l.v.name.substr(k + 4)) != rg::plain_text(l.v.to)))
            ImGui::TextWrapped("%s", l.v.name.c_str() + k + 4); // (its sign, where it is not just the last stop, said below)
        const std::string ways = l.v.from.empty() && l.v.to.empty() ? l.v.name : l.v.from + " → " + l.v.to;
        ImGui::PushTextWrapPos(0.f);
        if (!ways.empty()) ImGui::TextColored(theme::rgb(theme::muted), "%s", ways.c_str());
        if (q && !q->error.empty()) ImGui::TextColored(theme::rgb(theme::danger), "%s", q->error.c_str());
        ImGui::PopTextWrapPos();
        times_popup(l.v);
        line_depot_row(l.v);
        line_bay_row(l.v);
        ImGui::PopID();
    }
    const auto again = [&] { // with other lines, or another size of the place
        s.opt.lines.clear();
        for (const auto& l : s.lines) s.opt.lines.push_back(l.v);
        s.sent.clear();
        s.opened_with = s.edits;
        s.last_no = 0;
        rg::preview_job().open(s.opt, s.radius, s.edits);
    };
    if (gone >= 0) {
        s.lines.erase(s.lines.begin() + gone);
        again();
    }
    if (!place) number_all_bays(), find_stop(), bay_rows();

    ImGui::SeparatorText(tr_lit("Zona"));
    int r = s.radius;
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::SliderInt("##zone", &r, 50, 1000, place ? tr_lit("calles hasta a %d m de ahí") : tr_lit("hasta a %d m de la línea"))) s.radius = (std::clamp)((r + 25) / 50 * 50, 50, 1000);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        if (place) s.lines[0].v.around = s.radius, s.opt.corridor_m = static_cast<float>(s.radius), again();
        else rg::preview_job().set_radius(s.radius);
    }
    note(place ? tr_lit("Es el tamaño del mapa: después sumás o sacás calles y tiles a mano.") : tr_lit("Trae las calles de esa zona sólo a esta vista: no genera nada."));

    if (ImGui::Button(tr_lit("Volver a bajar las calles"), ImVec2(-1.f, 0.f))) rg::refresh_streets(), again();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Las calles bajadas se guardan diez días. Si acabás de corregir algo en OpenStreetMap, esto lo trae ahora."));
    find_depot();

    ImGui::SeparatorText(tr_lit("Ver"));
    if (ImGui::BeginTable("##layers", 2)) {
        const auto box = [](const char* t, bool* b) {
            ImGui::TableNextColumn();
            ImGui::Checkbox(t, b);
        };
        box(tr_lit("Foto"), &s.l_photo);
        box(tr_lit("Tiles"), &s.l_tiles);
        box(tr_lit("Sin generar"), &s.l_off);
        box(tr_lit("Ciclovías"), &s.l_bike);
        box(tr_lit("Otras líneas"), &s.l_other);
        box(tr_lit("Paradas"), &s.l_stops);
        box(tr_lit("Referencias"), &s.l_legend);
        ImGui::EndTable();
    }

    ImGui::SeparatorText(tr_lit("Agregar al mapa"));
    ImGui::BeginDisabled(!s.pv);
    const float half = (full - gap) * 0.5f;
    const std::pair<const char*, int> adds[] = {{tr_lit("Metrobus"), 0}, {tr_lit("Autopistas"), 1}, {tr_lit("Avenidas"), 3}, {tr_lit("Ciclovías separadas"), 2}};
    float x = 0;
    for (const auto& [t, k] : adds) {
        const bool wide = ImGui::CalcTextSize(t).x + ImGui::GetStyle().FramePadding.x * 2 > half;
        if (x > 0 && !wide) ImGui::SameLine();
        else x = 0;
        ImGui::PushID(k);
        if (ImGui::Button(t, ImVec2(wide ? full : half, 0.f))) add_kind(k);
        ImGui::PopID();
        x = wide || x > 0 ? 0.f : half;
    }
    TileXY t{};
    bool have_tile = s.tile_on;
    if (have_tile) t = s.tile;
    else if (!s.sel.empty() && s.pv) t = tile_at(*s.pv, mid_of(s.sel.back())), have_tile = true;
    ImGui::BeginDisabled(!have_tile);
    if (ImGui::Button(tr_lit("Todas las calles del tile"), ImVec2(-1.f, 0.f))) set_made(rg::streets_of_tile(*s.pv, t), true);
    ImGui::EndDisabled();
    if (!have_tile && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr_lit("Primero elegí un tile o una calle"));
    ImGui::EndDisabled();
    edits_box(tr_lit("Casas en las calles agregadas"), &rg::RouteEdits::side_houses);
    edits_box(tr_lit("Ciclovías automáticas"), &rg::RouteEdits::cycleways);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Las calles que tienen ciclovía en OpenStreetMap salen con ella."));

    ImGui::SeparatorText(tr_lit("Qué se genera"));
    ImGui::Checkbox(tr_lit("Edificios"), &s.opt.buildings);
    ImGui::Checkbox(tr_lit("Completar casas donde faltan"), &s.opt.fill_houses);
    ImGui::Checkbox(tr_lit("Árboles"), &s.opt.trees);
    ImGui::Checkbox(tr_lit("Faroles"), &s.opt.lamps);
    ImGui::Checkbox(tr_lit("Semáforos"), &s.opt.signals);
    ImGui::Checkbox(tr_lit("Autos estacionados"), &s.opt.parked);
    (void)draw_object_list(s.opt, s.opt.omsi_root);
    draw_texture_source(s.opt.textures, s.opt.omsi_root);
    draw_street_paint(s.opt.paint);
    draw_drive_side(s.opt.side);
    draw_spline_pack(s.opt.omsi_root, s.opt.pack);
    draw_own_pictures(s.opt.omsi_root, s.opt.walk_picture, s.opt.walk_m, s.opt.rail_picture);
    draw_city_models(s.opt.omsi_root);
    (void)draw_decor(s.opt.decor);
    draw_train_source(s.opt.omsi_root, s.opt.train, s.opt.tram, s.opt.metro, s.opt.metro_train);

    ImGui::SeparatorText(tr_lit("Buses"));
    ImGui::SetNextItemWidth(-1.f);
    (void)route_bus_combo("##bus_all", s.opt.bus);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("El bus de todas las líneas que no tengan uno propio"));
    draw_ai_source(s.opt.omsi_root, s.opt.ai_map, s.opt.ai_depot);
    ImGui::Checkbox(tr_lit("Horarios reales (GTFS)"), &s.opt.real_times);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Cada línea sale a la hora que publica su empresa, con días hábiles, sábados y domingos. Las que no los tienen usan la frecuencia de abajo."));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::SliderInt("##hw", &s.opt.headway_min, 3, 60, tr_lit("un bus cada %d min"));

    ImGui::SeparatorText(tr_lit("Líneas de la IA"));
    s.ai_hover.clear();
    ImGui::Checkbox(tr_lit("Otras líneas como tránsito"), &s.opt.nearby_lines);
    if (!s.opt.nearby_lines) return;
    if (!s.pv || s.pv->nearby.empty()) {
        note(!s.pv || rg::preview_job().busy() ? tr_lit("Buscándolas...") : tr_lit("No pasa ninguna otra línea por acá."));
        return;
    }
    const auto& all = s.pv->nearby;
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##aif", tr_lit("Filtrar (número o nombre)"), s.ai_filter, sizeof(s.ai_filter));
    const std::string need = lower(s.ai_filter);
    std::vector<const rg::PreviewNearby*> list;
    for (const auto& l : all)
        if (need.empty() || lower(l.ref).find(need) != std::string::npos || lower(l.name).find(need) != std::string::npos) list.push_back(&l);
    const auto set_all = [&](bool on) {
        change([&](rg::RouteEdits& e) {
            for (const auto* l : list) on ? static_cast<void>(e.ai_skip.erase(l->ref)) : static_cast<void>(e.ai_skip.insert(l->ref));
        });
    };
    if (ImGui::Button(tr_lit("Todas"))) set_all(true);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Ninguna"))) set_all(false);
    ImGui::SameLine();
    int on = 0;
    for (const auto& l : all) on += s.edits.ai_skip.count(l.ref) ? 0 : 1;
    ImGui::TextDisabled(tr_lit("%d de %d"), on, static_cast<int>(all.size()));
    const float row = ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("##ai", ImVec2(0.f, (std::min)(row * 9.f, row * static_cast<float>(list.size()) + 14.f)), ImGuiChildFlags_Borders)) {
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(list.size()), row);
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& l = *list[static_cast<std::size_t>(i)];
                ImGui::PushID(l.ref.c_str());
                const ImVec2 at = ImGui::GetCursorScreenPos();
                const float w = ImGui::GetContentRegionAvail().x, x0 = ImGui::GetCursorPosX();
                bool in = !s.edits.ai_skip.count(l.ref);
                if (ImGui::Checkbox("##in", &in))
                    change([&](rg::RouteEdits& e) { in ? static_cast<void>(e.ai_skip.erase(l.ref)) : static_cast<void>(e.ai_skip.insert(l.ref)); });
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                char km[32];
                std::snprintf(km, sizeof(km), "%.1f km", l.metres / 1000);
                const float bus_w = ImGui::GetFontSize() * 3.8f;
                short_text(l.ref + "  " + km + (l.name.empty() || l.name == l.ref ? "" : "  " + l.name), (std::max)(20.f, x0 + w - bus_w - gap - ImGui::GetCursorPosX()),
                           col(in ? theme::text : theme::disabled));
                ImGui::SameLine(x0 + w - bus_w);
                bus_button(l.ref, bus_w);
                if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(at, ImVec2(at.x + w, at.y + row - 1.f))) s.ai_hover = l.ref;
                ImGui::PopID();
            }
    }
    ImGui::EndChild();
}

void draw_right_tile() {
    auto& s = ps();
    const bool in = s.tiles.count(s.tile) > 0, fixed = s.pv->route_tiles.count(s.tile) > 0;
    ImGui::TextColored(theme::rgb(theme::accent), "Tile %d, %d", s.tile.first, s.tile.second);
    note(fixed ? tr_lit("Es del mapa: por acá pasa la línea.") : in ? tr_lit("Es del mapa: lo agregaste vos.") : tr_lit("No está en el mapa."));
    ImGui::Spacing();
    if (!fixed && ImGui::Button(in ? tr_lit("Sacar el tile") : tr_lit("Agregar el tile"), ImVec2(-1.f, 0.f)))
        change([&](rg::RouteEdits& e) {
            if (in) {
                if (!e.add_tiles.erase(s.tile)) e.drop_tiles.insert(s.tile);
            } else if (!e.drop_tiles.erase(s.tile)) {
                e.add_tiles.insert(s.tile);
            }
        });
    const auto q = rg::streets_of_tile(*s.pv, s.tile);
    ImGui::BeginDisabled(q.empty());
    if (ImGui::Button(tr_lit("Generar todas sus calles"), ImVec2(-1.f, 0.f))) set_made(q, true);
    if (ImGui::Button(tr_lit("Dejar sólo la línea"), ImVec2(-1.f, 0.f))) set_made(q, false);
    ImGui::EndDisabled();
    if (q.empty()) note(tr_lit("Sus calles no están cargadas: agrandá la zona."));
}

void draw_right_street() {
    auto& s = ps();
    const auto at = s.seg_at.find(s.sel.back());
    if (at == s.seg_at.end()) return;
    const auto& st = s.pv->streets[at->second.street];
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextColored(theme::rgb(theme::accent), "%s", st.name.empty() ? tr_lit("Calle sin nombre") : st.name.c_str());
    ImGui::PopTextWrapPos();
    ImGui::TextDisabled("%s", kind_name(st));
    if (s.sel.size() > 1) ImGui::TextDisabled(tr_lit("%d tramos elegidos"), static_cast<int>(s.sel.size()));

    ImGui::SeparatorText(tr_lit("Aplicar a"));
    const char* scopes[] = {tr_lit("Este tramo"), tr_lit("Toda la calle"), tr_lit("Hasta el borde del tile")};
    for (int i = 0; i < 3; ++i)
        if (ImGui::RadioButton(scopes[i], &s.scope, i)) s.target_dirty = true;
    const auto& q = targets();
    int made = 0, fixed = 0, bare = 0, some = 0;
    for (const auto& k : q) {
        const auto f = state_of(k);
        made += f & kGen ? 1 : 0;
        some += some_made(k) ? 1 : 0;
        fixed += f & kRoute ? 1 : 0;
        bare += f & kNoHouse ? 1 : 0;
    }
    const int n = static_cast<int>(q.size());

    ImGui::SeparatorText(tr_lit("Generar"));
    if (fixed == n) note(tr_lit("Se genera siempre: por acá pasa la línea."));
    else {
        ImGui::BeginDisabled(made == n);
        if (ImGui::Button(tr_lit("Generar"), ImVec2(-1.f, 0.f))) set_made(std::vector<EditSeg>(q), true);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(some == fixed);
        if (ImGui::Button(tr_lit("No generar"), ImVec2(-1.f, 0.f))) set_made(std::vector<EditSeg>(q), false);
        ImGui::EndDisabled();
        if (made && made < n) ImGui::TextDisabled(tr_lit("Se generan %d de %d tramos"), made, n);
    }
    if (st.path) return;

    ImGui::SeparatorText(tr_lit("Carriles"));
    const auto now = lanes_now(st);
    const auto orig = s.orig.find(st.way);
    const V2d d = rg::norm(st.pts[at->second.seg + 1] - st.pts[at->second.seg]);
    const auto set_lanes = [&](int which, int value) {
        const auto ways = target_ways();
        change([&](rg::RouteEdits& e) {
            for (const auto w : ways) {
                const auto i = s.way_at.find(w);
                if (i == s.way_at.end() || s.pv->streets[i->second].path) continue;
                // (a street of two carriageways: each one is a way of its own, one-way as it is)
                const auto had = lanes_now(s.pv->streets[i->second]);
                const bool one = had[0] == 0 || had[1] == 0, one_now = now[0] == 0 || now[1] == 0;
                if (which != 2 && w != st.way && one != one_now && (which == 1 || had[0] == 0)) continue;
                // (a stretch drawn the other way round: its lanes and sides are the other ones)
                const auto& o_st = s.pv->streets[i->second];
                const bool turned = one != one_now ? false : one ? (had[0] == 0) != (now[0] == 0) : rg::dot(o_st.pts.back() - o_st.pts.front(), d) < 0 && w != st.way;
                auto& l = e.lanes[w];
                if (which == 2) l.cycle = turned && (value == 1 || value == 2) ? 3 - value : value;
                else if ((which == 0) != turned) l.fwd = value, l.back = had[1];
                else l.fwd = had[0], l.back = value;
                if (which != 2 && l.fwd + l.back < 1) l.fwd = had[0], l.back = had[1];
                if (const auto o = s.orig.find(w); o != s.orig.end()) {
                    if (l.fwd == o->second[0] && l.back == o->second[1]) l.fwd = l.back = -1;
                    if (l.cycle == o->second[2] && s.edits.cycleways) l.cycle = -1;
                }
                if (l.empty()) e.lanes.erase(w);
            }
        });
    };
    for (int k = 0; k < 2; ++k) {
        ImGui::PushID(k);
        const float fh = ImGui::GetFrameHeight();
        const ImVec2 c = ImGui::GetCursorScreenPos(); // which way: as it lies on the map
        arrow(ImGui::GetWindowDrawList(), ImVec2(c.x + fh * 0.5f, c.y + fh * 0.5f), ImVec2(static_cast<float>(k ? -d.x : d.x), static_cast<float>(k ? d.y : -d.y)), fh * 0.38f, col(theme::text));
        ImGui::Dummy(ImVec2(fh, fh));
        ImGui::SameLine();
        ImGui::BeginDisabled(now[static_cast<std::size_t>(k)] <= (now[static_cast<std::size_t>(1 - k)] > 0 ? 0 : 1));
        if (ImGui::Button("-", ImVec2(fh * 1.3f, 0.f))) set_lanes(k, now[static_cast<std::size_t>(k)] - 1);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", now[static_cast<std::size_t>(k)]);
        ImGui::SameLine();
        ImGui::BeginDisabled(now[static_cast<std::size_t>(k)] >= 6);
        if (ImGui::Button("+", ImVec2(fh * 1.3f, 0.f))) set_lanes(k, now[static_cast<std::size_t>(k)] + 1);
        ImGui::EndDisabled();
        if (orig != s.orig.end()) {
            ImGui::SameLine();
            char o[64];
            std::snprintf(o, sizeof(o), "OpenStreetMap: %d", orig->second[static_cast<std::size_t>(k)]);
            short_text(o, ImGui::GetContentRegionAvail().x, col(theme::muted));
        }
        ImGui::PopID();
    }
    if (now[0] == 0 || now[1] == 0) note(tr_lit("Mano única. Si le sumás carriles al otro sentido, pasa a doble mano."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Ciclovía"));
    const char* sides[] = {tr_lit("No"), tr_lit("Izquierda"), tr_lit("Derecha"), tr_lit("Los dos lados")};
    int cyc = (std::clamp)(now[2], 0, 3);
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::Combo("##cyc", &cyc, sides, 4)) set_lanes(2, cyc);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Mirando hacia donde apunta la primera flecha"));
    const auto ways = target_ways();
    const bool touched = std::any_of(ways.begin(), ways.end(), [&](std::int64_t w) { return s.edits.lanes.count(w) > 0; });
    ImGui::BeginDisabled(!touched);
    if (ImGui::Button(tr_lit("Volver a como estaba"), ImVec2(-1.f, 0.f)))
        change([&](rg::RouteEdits& e) {
            for (const auto w : ways) e.lanes.erase(w);
        });
    ImGui::EndDisabled();

    if (!may_have_houses(st)) return;
    ImGui::SeparatorText(tr_lit("Casas"));
    bool houses = bare == 0;
    if (ImGui::Checkbox(tr_lit("Con casas"), &houses)) {
        const std::vector<EditSeg> list = q;
        change([&](rg::RouteEdits& e) {
            for (const auto& k : list) houses ? static_cast<void>(e.no_house.erase(k)) : static_cast<void>(e.no_house.insert(k));
        });
    }
    if (bare && bare < n) ImGui::TextDisabled(tr_lit("%d de %d tramos sin casas"), bare, n);
    if (ImGui::Button(s.until ? tr_lit("Cancelar") : tr_lit("Casas hasta acá..."), ImVec2(-1.f, 0.f))) s.until = !s.until;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Marcás un punto en el mapa: desde la línea hasta ahí hay casas, más allá no."));
}

// How long the map would take, from what this PC and its internet gave so far.
omsi::GenTime how_long(omsi::GenSpeed& speed) {
    auto& s = ps();
    if (!s.pv) return {};
    static std::set<TileXY> of;
    static std::vector<fs::path> photos;
    static fs::path where;
    const auto dir = (s.opt.cache_dir.empty() ? s.opt.omsi_root / ".feditor" / "osm" : s.opt.cache_dir) / "aerial";
    if (of != s.tiles || where != dir / rg::aerial_file(0, 0, s.opt)) {
        of = s.tiles;
        where = dir / rg::aerial_file(0, 0, s.opt); // (the provider and the size are in the name)
        photos.clear();
        for (const auto& t : of) photos.push_back(dir / rg::aerial_file(t.first, t.second, s.opt));
    }
    omsi::GenWork w;
    w.tiles = static_cast<int>(s.tiles.size());
    w.crossings = s.pv->crossings;
    w.photos = omsi::gen_speed::missing(photos);
    w.data = w.photos > 0;
    speed = omsi::gen_speed::now(s.opt.omsi_root);
    return omsi::gen_time(w, speed);
}

void close(bool generate) {
    auto& s = ps();
    s.kept[s.key] = {s.edits, s.radius};
    s.open = false;
    if (generate) {
        rg::Options go = s.opt;
        go.edits = s.edits;
        go.lines.clear();
        for (const auto& l : s.lines) go.lines.push_back(l.v);
        const auto f = s.start;
        omsi::GenSpeed speed;
        omsi::gen_speed::began(s.opt.omsi_root, how_long(speed).total());
        if (f) f(go);
    }
    rg::preview_job().close();
    s.bay_job.close();
    s.bays_of.reset();
    s.pv.reset();
    s.eff.clear();
    s.seg_at.clear();
    s.stub_at.clear();
    s.way_at.clear();
    s.start = {};
}

void draw_bottom(float w) {
    auto& s = ps();
    const float h = ImGui::GetFrameHeight() * 1.3f, pad = ImGui::GetStyle().FramePadding.x * 2 + 18.f, gap = ImGui::GetStyle().ItemSpacing.x;
    const char *back = tr_lit("Volver"), *go = tr_lit("Generar mapa");
    const float wb = ImGui::CalcTextSize(back).x + pad, wg = ImGui::CalcTextSize(go).x + pad;
    const float x0 = ImGui::GetCursorPosX(), y0 = ImGui::GetCursorPosY(), room = (std::max)(50.f, w - wb - wg - gap * 3);
    // what there is, what it is doing
    auto& job = rg::preview_job();
    std::string a, b = job.error();
    std::uint32_t cb = theme::danger;
    if (s.pv) {
        char t[200];
        std::snprintf(t, sizeof(t), tr_lit("%d tiles · %.1f km de calles · %d cruces"), static_cast<int>(s.tiles.size()), s.pv->street_km, s.pv->crossings);
        a = t;
    }
    if (b.empty() && s.tiles.size() > 150 && s.pv) b = tr_lit("Son muchos tiles: va a tardar y el mapa va a pesar."), cb = theme::warning;
    const bool busy = job.busy();
    if (s.pv && job.error().empty()) { // (and how long it would take, on this PC and with this internet)
        omsi::GenSpeed speed;
        const auto t = how_long(speed);
        if (b.empty()) cb = theme::muted;
        b += (b.empty() ? "" : "  ") + omsi::gen_speed::told(t, speed);
    }
    if (busy) {
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        const float r = ImGui::GetTextLineHeight() * 0.38f, t = static_cast<float>(ImGui::GetTime() * 6.0);
        const ImVec2 c(c0.x + r + 1.f, c0.y + ImGui::GetTextLineHeight() * 0.5f);
        ImGui::GetWindowDrawList()->PathArcTo(c, r, t, t + 4.4f, 16);
        ImGui::GetWindowDrawList()->PathStroke(col(theme::accent), 0, 2.5f);
        const auto g = job.stage();
        if (!g.empty()) a += (a.empty() ? "" : "   ·   ") + g;
    }
    const float in = busy ? ImGui::GetTextLineHeight() + 6.f : 0.f;
    ImGui::SetCursorPosX(x0 + in);
    short_text(a, room - in, col(theme::text));
    ImGui::SetCursorPosX(x0);
    if (!b.empty()) short_text(b, room, col(cb));
    ImGui::SetCursorPos(ImVec2(x0 + w - wb - wg - gap, y0));
    if (ImGui::Button(back, ImVec2(wb, h))) {
        if (is_place_map()) open_new_map(); // (it came from there: its fields are as they were)
        return close(false);
    }
    ImGui::SameLine();
    const bool can = s.pv != nullptr && !rg::global_job().running();
    ImGui::BeginDisabled(!can);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent, can ? 0.95f : 0.35f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(theme::accent_hi));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::rgb(theme::accent_lo));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(can ? theme::crust : theme::muted));
    const bool start = ImGui::Button(go, ImVec2(wg, h));
    ImGui::PopStyleColor(4);
    ImGui::EndDisabled();
    if (start) close(true);
}

void draw_tools(float w) {
    auto& s = ps();
    float x = 0;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const auto button = [&](const char* t, bool lit, bool enabled = true) { // (on the next line when it does not fit)
        const float bw = ImGui::CalcTextSize(t).x + ImGui::GetStyle().FramePadding.x * 2;
        if (x > 0 && x + bw <= w) ImGui::SameLine();
        else x = 0;
        x += bw + gap;
        if (lit) {
            ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent, 0.9f));
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::crust));
        }
        ImGui::BeginDisabled(!enabled);
        const bool r = ImGui::Button(t);
        ImGui::EndDisabled();
        if (lit) ImGui::PopStyleColor(2);
        return r;
    };
    const char* tools[] = {tr_lit("Elegir calles"), tr_lit("Tiles"), tr_lit("Casas"), tr_lit("Depósito"), tr_lit("Dársenas")};
    for (int i = 0; i < (is_place_map() ? 3 : 5); ++i) {
        ImGui::PushID(i);
        if (button(tools[i], s.tool == i)) s.tool = i, s.until = false;
        ImGui::PopID();
    }
    if (button(tr_lit("Deshacer"), false, !s.undo.empty())) step_back(false);
    if (button(tr_lit("Rehacer"), false, !s.redo.empty())) step_back(true);
    if (button(tr_lit("Ver todo"), false, s.pv != nullptr)) fit();
}

} // namespace

bool route_preview_is_open() { return ps().open || own_line_is_open(); } // (both have the screen, the keys and the undo for themselves)

void open_route_preview(const rg::Options& opt, std::function<void(const rg::Options&)> start) {
    auto& s = ps();
    s.open = s.focus = true;
    s.fitted = false;
    s.fill = 0, s.filled = s.asked = false, s.depots.clear(), s.depots_say.clear(), s.going = -1;
    s.opt = opt;
    s.start = std::move(start);
    s.lines.clear();
    std::vector<std::string> refs;
    std::map<std::string, int> of_ref;
    for (const auto& v : opt.lines) {
        LineUi l;
        l.v = v;
        l.color = static_cast<int>(s.lines.size());
        auto r = std::find(refs.begin(), refs.end(), v.ref);
        if (r == refs.end()) refs.push_back(v.ref), r = refs.end() - 1;
        l.slot = static_cast<int>(r - refs.begin()) + of_ref[v.ref]++ / 2; // (there and back share one: they run opposite ways)
        s.lines.push_back(std::move(l));
    }
    s.key = lines_key(opt.lines);
    const auto k = s.kept.find(s.key);
    s.edits = k != s.kept.end() ? k->second.edits : opt.edits;
    if (k != s.kept.end()) s.radius = k->second.radius;
    if (is_place_map()) s.radius = static_cast<int>(opt.lines[0].around);
    s.opened_with = s.edits;
    s.sent.clear();
    s.last_no = 0;
    s.undo.clear();
    s.redo.clear();
    s.sel.clear();
    s.target_dirty = s.dirty = true;
    s.tile_on = s.until = s.painting = false;
    s.tool = 0;
    s.pv.reset();
    s.orig.clear();
    s.bays_of.reset(), s.bays_key.clear(), s.spots.clear(), s.bay_list = 0;
    s.say_until = 0;
    if (static map::SatelliteProvider s_from{}; s_from != s.opt.satellite) s_from = s.opt.satellite, s.photos = std::make_shared<Photos>(); // (from another server)
    {   // (photos that failed are tried again)
        std::lock_guard<std::mutex> lk(s.photos->mu);
        std::erase_if(s.photos->state, [](const auto& q) { return q.second == 3; });
    }
    rg::preview_job().open(s.opt, s.radius, s.edits);
}

void draw_route_preview() {
    if (own_line_is_open()) return draw_own_line();
    auto& s = ps();
    if (!s.open) return;
    refresh();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    if (s.focus) ImGui::SetNextWindowFocus(), s.focus = false;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::rgb(theme::crust, 1.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f, 10.f));
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##feditor_route_preview", nullptr, fl)) {
        const ImGuiIO& io = ImGui::GetIO();
        if (!io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                if (s.until) s.until = false;
                else s.sel.clear(), s.tile_on = false, s.target_dirty = true;
            }
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z)) step_back(io.KeyShift);
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y)) step_back(true);
            refresh();
        }
        update_bays();
        const ImVec2 all = ImGui::GetContentRegionAvail();
        const float gap = 10.f, foot = (std::max)(ImGui::GetFrameHeight() * 1.3f, ImGui::GetTextLineHeightWithSpacing() * 2.f) + 6.f;
        const float left = (std::clamp)(ImGui::GetFontSize() * 21.f, 320.f, all.x * 0.32f);
        const bool side = s.pv && (s.tile_on || !s.sel.empty());
        const float right = side ? (std::clamp)(ImGui::GetFontSize() * 18.f, 280.f, all.x * 0.27f) : 0.f;
        const float high = all.y - foot - gap;
        ImGui::BeginChild("##left", ImVec2(left, high));
        if (ImFont* tf = ui_font_title()) ImGui::PushFont(tf);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(theme::rgb(theme::accent), "%s", tr_lit("Vista previa del recorrido"));
        ImGui::PopTextWrapPos();
        if (ui_font_title()) ImGui::PopFont();
        draw_left();
        ImGui::EndChild();
        ImGui::SameLine(0.f, gap);
        const float mid = all.x - left - gap - (side ? right + gap : 0.f);
        ImGui::BeginChild("##mid", ImVec2(mid, high), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        draw_tools(mid);
        draw_canvas(ImGui::GetContentRegionAvail());
        ImGui::EndChild();
        if (side) {
            ImGui::SameLine(0.f, gap);
            ImGui::BeginChild("##right", ImVec2(right, high));
            if (s.pv && s.tile_on) draw_right_tile();
            else if (s.pv && !s.sel.empty()) draw_right_street();
            ImGui::EndChild();
        }
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.f);
        draw_bottom(all.x);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace omsi::ui::map_hub
