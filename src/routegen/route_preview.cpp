#include "routegen/route_preview.hpp"
#include "routegen/bus_bays.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "routegen/osm_data.hpp"
#include "routegen/place_data.hpp"
#include "routegen/route_edits.hpp"
#include "ui/i18n.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;
using ui::i18n::tr_lit;

namespace {

constexpr const wchar_t* kUa = L"User-Agent: Feditor (OMSI map editor)\r\n";
constexpr std::size_t kPer = 16; // tiles per query

double ms_since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }

// kind_of (graph.cpp): what a street is on the ground, where the map's own word says something else
std::string street_kind(const Tags& t) {
    const std::string& h = tag(t, "highway");
    const auto bus = [&](const char* k) { return tag(t, k) == "designated" || tag(t, k) == "yes"; };
    if (h == "bus_guideway") return h;
    if (h == "service") {
        const bool shut = tag(t, "access") == "no" || tag(t, "motor_vehicle") == "no";
        if (tag(t, "bus") == "designated" || tag(t, "psv") == "designated" || (shut && (bus("bus") || bus("psv")))) return "busway";
        return h;
    }
    if (tag(t, "access") == "no" || tag(t, "motor_vehicle") == "no" || tag(t, "motorcar") == "no")
        if (bus("bus") || bus("psv")) return "busway";
    if (h == "trunk" || h == "trunk_link") {
        const int v = std::atoi(tag(t, "maxspeed").c_str());
        if (v > 0 && v <= 70 && tag(t, "motorroad") != "yes") return h == "trunk" ? "primary" : "primary_link";
    }
    return h;
}

bool is_path(const Tags& t) { return tag(t, "highway") == "cycleway" && tag(t, "area") != "yes"; }

// The ways the preview shows: no lanes of car parks, no drives.
bool wanted_way(const Tags& t) {
    if (is_path(t)) return true;
    if (!drivable(t)) return false;
    if (street_kind(t) != "service") return true;
    const std::string& s = tag(t, "service");
    return s.empty() || !tag(t, "bus").empty() || !tag(t, "psv").empty();
}

bool bus_route(const Tags& t) {
    const std::string& k = tag(t, "route");
    return tag(t, "type") == "route" && (k == "bus" || k == "trolleybus" || k == "minibus");
}

void merge(OsmData& to, OsmData&& from) {
    for (auto& [id, n] : from.nodes) {
        auto& o = to.nodes[id];
        o.lat = n.lat;
        o.lon = n.lon;
        if (!n.tags.empty()) o.tags = std::move(n.tags);
    }
    for (auto& [id, w] : from.ways) {
        auto& o = to.ways[id];
        o.id = id;
        if (!w.nodes.empty()) o.nodes = std::move(w.nodes);
        if (!w.tags.empty()) o.tags = std::move(w.tags);
    }
    for (auto& [id, r] : from.rels) {
        auto& o = to.rels[id];
        o.id = id;
        if (!r.members.empty()) o.members = std::move(r.members);
        if (!r.tags.empty()) o.tags = std::move(r.tags);
    }
}

// a cross-section seen from its other end
RoadClass turned(RoadClass c) {
    std::swap(c.fwd, c.back);
    std::swap(c.park_l_dm, c.park_r_dm);
    std::swap(c.side_l_dm, c.side_r_dm);
    std::swap(c.cyc_l_dm, c.cyc_r_dm);
    std::swap(c.bus_f, c.bus_b);
    return c;
}

std::string number(std::string s) { // "124B" is a branch of the 124
    while (s.size() > 1 && !std::isdigit(static_cast<unsigned char>(s.back())) && std::isdigit(static_cast<unsigned char>(s[0]))) s.pop_back();
    return s;
}

struct Batch {
    std::vector<TileXY> tiles;
    std::vector<Box> boxes; // the same, neighbours in a row put together
    bool rels = false;      // the bus lines on them instead of the streets
    bool route = false;     // some tile of the lines' own
};
struct Got {
    Batch b;
    OsmData d;
    bool ok = false;
};

// What one open() works on. Its threads hold it: a download that comes too late finds everything still there.
struct Session {
    Options opt;
    fs::path cache;
    Job job; // (never started: only its "cancelled")

    mutable std::mutex mu;
    std::condition_variable cv;
    int radius = 200;
    RouteEdits edits;
    std::uint64_t edits_no = 0;
    bool retry = false;
    std::shared_ptr<const Preview> shown;
    std::string stage, error;
    bool working = true;

    std::deque<Batch> queue;
    int fetching = 0;
    std::vector<Got> got;
    std::vector<std::pair<double, double>> look; // places farther away whose streets are wanted too
    bool near_ready = false; // (gtfs_near has answered)
    std::vector<GtfsNear> near_lines;
    std::map<std::string, std::shared_ptr<const LineTimes>> times; // by the file and the trip
    int times_left = 0;
    static std::string time_key(const Options& o, const LineVariant& v) { return path_utf8(v.gtfs_zip.empty() ? o.gtfs_zip : v.gtfs_zip) + "|" + v.gtfs_shape; }

    void set_stage(std::string s) {
        std::lock_guard<std::mutex> lk(mu);
        stage = std::move(s);
    }
};
using SessionPtr = std::shared_ptr<Session>;

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void fetch(Session& s, Got& g) {
    std::string at_all, body;
    for (const auto& b : g.b.boxes) {
        char bb[128];
        std::snprintf(bb, sizeof(bb), "(%.5f,%.5f,%.5f,%.5f)", b.s, b.w, b.n, b.e);
        at_all += bb;
        const std::string x = bb;
        static const std::string kKinds = "way[highway~\"^(motorway|motorway_link|trunk|trunk_link|primary|primary_link|secondary|secondary_link|tertiary|"
                                          "tertiary_link|unclassified|residential|living_street|busway|road|bus_guideway";
        if (g.b.rels) body += kKinds + "|service)$\"]" + x + ";";
        else body += kKinds + "|cycleway)$\"]" + x + ";way[highway=service][!service]" + x + ";way[highway=service][~\"^(bus|psv)$\"~\".\"]" + x + ";node[bus_bay]" + x + ";";
    }
    char fn[64];
    std::snprintf(fn, sizeof(fn), "preview_%016zx.json", std::hash<std::string>{}(at_all + (g.b.rels ? "r1" : "s2")));
    std::error_code ec;
    const fs::path file = s.cache.empty() ? fs::path{} : s.cache / fn;
    const bool stale = !file.empty() && osm_stale(file);
    if (!file.empty() && !stale && fs::exists(file, ec)) {
        if (parse_osm_json(read_file(file), g.d)) {
            g.ok = true;
            return;
        }
        g.d = {};
    }
    std::string err;
    const std::string t = overpass(g.b.rels ? "[out:json][timeout:90];(" + body + ")->.w;rel(bw.w)[type=route][route~\"^(bus|trolleybus|minibus)$\"];out body;"
                                            : "[out:json][timeout:90];(" + body + ");out body;>;out skel qt;",
                                   err, &s.job, g.b.route ? 2 : 1);
    if (s.job.cancelled()) return;
    if (!t.empty() && parse_osm_json(t, g.d)) {
        if (!file.empty()) std::ofstream(file, std::ios::binary) << t;
        g.ok = true;
        return;
    }
    g.d = {};
    if (stale && parse_osm_json(read_file(file), g.d)) { // (nobody answers: as it was)
        g.ok = true;
        return;
    }
    g.d = {};
    if (g.b.rels || !g.b.route || !servers_rest().empty()) return; // (they asked for time: the window says until when)
    // the query servers are down: the lines' own tiles from OpenStreetMap itself, one at a time (and kept as the
    // generator keeps them: it asks for the same boxes)
    for (const auto& b : g.b.boxes) {
        char u[256], fb[64];
        std::snprintf(u, sizeof(u), "https://api.openstreetmap.org/api/0.6/map.json?bbox=%.5f,%.5f,%.5f,%.5f", b.w, b.s, b.e, b.n);
        std::snprintf(fb, sizeof(fb), "box_%016zx.json", std::hash<std::string>{}(u));
        const fs::path bf = s.cache.empty() ? fs::path{} : s.cache / fb;
        std::string bt;
        if (!bf.empty() && fs::exists(bf, ec)) bt = read_file(bf);
        else if (const std::string us = u; true) {
            const auto r = http::http_get(std::wstring(us.begin(), us.end()), kUa);
            if (r.status == 200) bt.assign(r.body.begin(), r.body.end());
            if (!bt.empty() && !bf.empty()) std::ofstream(bf, std::ios::binary) << bt;
        }
        if (s.job.cancelled()) return;
        if (bt.empty() || !parse_osm_json(bt, g.d)) return;
    }
    std::erase_if(g.d.ways, [](const auto& w) { return !wanted_way(w.second.tags); });
    std::erase_if(g.d.rels, [](const auto& r) { return !bus_route(r.second.tags); });
    std::unordered_set<std::int64_t> used;
    for (const auto& [id, w] : g.d.ways) used.insert(w.nodes.begin(), w.nodes.end());
    std::erase_if(g.d.nodes, [&](const auto& n) { return !used.count(n.first) && tag(n.second.tags, "bus_bay").empty(); });
    g.ok = true;
}

// Up to three downloads at a time (what the public servers put up with), each on a thread of its own.
void start_fetching(const SessionPtr& s) { // (s->mu held)
    while (s->fetching < 3 && !s->queue.empty()) {
        Got g;
        g.b = std::move(s->queue.front());
        s->queue.pop_front();
        ++s->fetching;
        std::thread([s, g = std::move(g)]() mutable {
            for (;;) {
                try {
                    fetch(*s, g);
                } catch (const std::exception& e) {
                    log::warn(std::string("preview: download: ") + e.what());
                    g.ok = false;
                }
                std::lock_guard<std::mutex> lk(s->mu);
                s->got.push_back(std::move(g));
                s->cv.notify_all();
                if (s->queue.empty() || s->job.cancelled()) {
                    --s->fetching;
                    return;
                }
                g = {};
                g.b = std::move(s->queue.front());
                s->queue.pop_front();
            }
        }).detach();
    }
}

bool drives_left(double la, double lo, int side) { // (as Gen::find_country)
    if (side) return side == 2;
    char u[200];
    std::snprintf(u, sizeof(u), "https://nominatim.openstreetmap.org/reverse?format=json&zoom=3&lat=%.3f&lon=%.3f", la, lo);
    const std::string us = u;
    const auto r = http::http_get(std::wstring(us.begin(), us.end()), kUa);
    const std::string t(r.body.begin(), r.body.end());
    const auto at = r.status == 200 ? t.find("\"country_code\":\"") : std::string::npos;
    return left_side(place_code(la, lo, at == std::string::npos ? std::string() : t.substr(at + 16, 2)));
}

struct Work { // the worker's own
    SessionPtr s;
    Frame fr;
    OsmData osm; // the chosen lines' relations, every street loaded
    std::unordered_map<std::int64_t, ORelation> rels; // the other lines
    std::unordered_map<std::int64_t, V2d> pos;
    std::vector<PreviewLine> lines;
    std::vector<std::vector<std::int64_t>> nodes;     // per line
    std::map<std::size_t, std::vector<std::pair<double, double>>> shapes; // GTFS: per line
    std::vector<TileXY> route_order;
    std::set<TileXY> route_tiles, loaded, asked, failed;
    bool left_hand = false, matched = false, rels_asked = false, rels_in = false;
    int batches = 0, batches_in = 0, rel_batches = 0;
    std::vector<GtfsNear> near_gtfs;
    std::vector<std::vector<V2d>> near_pts;

    [[nodiscard]] TileXY tile(V2d p) const {
        std::int32_t x = 0, y = 0;
        fr.tile_of(p, x, y);
        return {x, y};
    }
    [[nodiscard]] bool near_tiles(const std::set<TileXY>& t, V2d p, double past) const {
        for (const V2d o : {V2d{0, 0}, V2d{past, 0}, V2d{-past, 0}, V2d{0, past}, V2d{0, -past}})
            if (t.count(tile(p + o))) return true;
        return false;
    }
    void place_nodes(const OsmData& d) {
        for (const auto& [id, n] : d.nodes) pos[id] = fr.to_plane(n.lat, n.lon);
    }
    bool load_lines();
    void plan_tiles();
    void ask_streets(int radius, const RouteEdits& e);
    void ask_others();
    void match();
    void read_rels();
    std::shared_ptr<Preview> base(int radius) const;
    std::shared_ptr<const Preview> make(int radius, const RouteEdits& e, std::uint64_t no, bool others);
    void add_batches(const std::vector<TileXY>& t, bool rel);
    void run();
};

bool Work::load_lines() {
    const Options& opt = s->opt;
    bool origin = false;
    nodes.resize(opt.lines.size());
    std::vector<GtfsTrip> trips(opt.lines.size());
    for (std::size_t i = 0; i < opt.lines.size(); ++i) {
        const auto& v = opt.lines[i];
        PreviewLine l;
        l.v = v;
        const std::string called = v.name.empty() ? v.ref : v.name;
        if (s->job.cancelled()) return false;
        std::string err;
        if (v.osm_id) {
            s->set_stage(std::string(tr_lit("Bajando el recorrido: ")) + called);
            if (!fetch_relation(v.osm_id, osm, err, &s->job)) l.error = err.empty() ? tr_lit("no se pudo bajar") : err;
            else if (nodes[i] = v.rail ? rail_nodes(osm, v) : route_nodes(osm, osm.rels.at(v.osm_id)); nodes[i].size() < 2) nodes[i].clear(), l.error = tr_lit("no se pudo ubicar sobre las calles");
        } else {
            if (!is_place(v)) s->set_stage(std::string(tr_lit("Leyendo el recorrido del GTFS: ")) + called);
            if (!line_trip(opt, v, trips[i], err)) {
                l.error = err;
            } else {
                // (the first one's middle, as the generator has it)
                if (!origin) fr.set_origin(trips[i].shape[trips[i].shape.size() / 2].first, trips[i].shape[trips[i].shape.size() / 2].second), origin = true;
                shapes[i] = trips[i].shape;
            }
        }
        lines.push_back(std::move(l));
    }
    if (shapes.empty())
        for (const auto& n : nodes)
            if (!origin && !n.empty()) {
                const auto& m = osm.nodes.at(n[n.size() / 2]);
                fr.set_origin(m.lat, m.lon);
                origin = true;
            }
    if (!origin) return false;
    place_nodes(osm);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        auto& l = lines[i];
        if (const auto g = shapes.find(i); g != shapes.end()) {
            for (const auto& q : g->second) l.pts.push_back(fr.to_plane(q.first, q.second));
            for (const auto& q : trips[i].stops) l.stops.push_back(fr.to_plane(q.lat, q.lon)), l.stop_names.push_back(q.name);
        } else if (!nodes[i].empty()) {
            for (const auto id : nodes[i])
                if (const auto p = pos.find(id); p != pos.end()) l.pts.push_back(p->second);
            std::vector<std::pair<V2d, std::string>> halts, plats; // (as Gen::load_routes: the platforms or the places it halts at)
            for (const auto& m : osm.rels.at(l.v.osm_id).members) {
                const bool st = m.role.rfind("stop", 0) == 0, pl = m.role.rfind("platform", 0) == 0;
                if (!st && !pl) continue;
                V2d p{};
                std::string name;
                if (m.type == 'n') {
                    const auto q = pos.find(m.ref);
                    if (q == pos.end()) continue;
                    p = q->second;
                    if (const auto t = osm.nodes.find(m.ref); t != osm.nodes.end()) name = tag(t->second.tags, "name");
                } else if (m.type == 'w') {
                    const auto w = osm.ways.find(m.ref);
                    if (w == osm.ways.end()) continue;
                    double k = 0;
                    for (const auto id : w->second.nodes)
                        if (const auto q = pos.find(id); q != pos.end()) p = p + q->second, k += 1;
                    if (k == 0) continue;
                    p = p * (1.0 / k);
                    name = tag(w->second.tags, "name");
                } else {
                    continue;
                }
                (pl ? plats : halts).push_back({p, std::move(name)});
            }
            for (auto& [p, name] : l.v.rail ? (halts.size() >= 2 ? halts : plats) : plats.size() >= halts.size() ? plats : halts) {
                if (l.v.rail && std::none_of(l.pts.begin(), l.pts.end(), [&, at = p](V2d q) { return len(q - at) < 200; })) continue; // (off the part of it that is wanted)
                l.stops.push_back(p), l.stop_names.push_back(std::move(name));
            }
        }
        if (is_place(l.v)) continue;
        for (std::size_t k = 1; k < l.pts.size(); ++k) l.km += len(l.pts[k] - l.pts[k - 1]) * 0.001;
    }
    // (platforms and the like have done their part)
    std::erase_if(osm.ways, [](const auto& w) { return !drivable(w.second.tags); });
    return true;
}

void Work::plan_tiles() { // (as Gen::plan_tiles)
    const int most = s->opt.max_tiles;
    const auto add = [&](V2d p) {
        const TileXY k = tile(p);
        if (route_tiles.count(k) || (most > 0 && static_cast<int>(route_tiles.size()) >= most)) return;
        route_tiles.insert(k);
        route_order.push_back(k);
    };
    for (const auto& l : lines) {
        if (is_place(l.v)) {
            for (const auto& k : tiles_round(fr, fr.to_plane(l.v.lat, l.v.lon), l.v.around))
                if (route_tiles.insert(k).second) route_order.push_back(k);
            continue;
        }
        for (std::size_t i = 0; i + 1 < l.pts.size(); ++i) {
            const double n = len(l.pts[i + 1] - l.pts[i]);
            const V2d d = norm(l.pts[i + 1] - l.pts[i]), rt = right_of(d);
            for (double q = 0; q <= n; q += 25) {
                const V2d p = l.pts[i] + d * q;
                add(p);
                add(p + rt * 45.0);
                add(p - rt * 45.0);
            }
        }
    }
    for (const auto& l : lines)
        for (std::size_t i = 0; !is_place(l.v) && i + 1 < l.pts.size(); ++i) {
            const V2d d = norm(l.pts[i + 1] - l.pts[i]), rt = right_of(d);
            for (double q = 0, n = len(l.pts[i + 1] - l.pts[i]); q <= n; q += 25)
                for (const double o : {-kSideTiles, kSideTiles}) add(l.pts[i] + d * q + rt * o);
        }
}

void Work::add_batches(const std::vector<TileXY>& t, bool rel) {
    const std::size_t per = rel ? kPer * 2 : kPer;
    std::lock_guard<std::mutex> lk(s->mu);
    for (std::size_t i = 0; i < t.size(); i += per) {
        Batch b;
        b.rels = rel;
        b.tiles.assign(t.begin() + static_cast<std::ptrdiff_t>(i), t.begin() + static_cast<std::ptrdiff_t>((std::min)(t.size(), i + per)));
        for (const auto& k : b.tiles) b.route |= route_tiles.count(k) > 0;
        auto o = b.tiles;
        std::sort(o.begin(), o.end(), [](const TileXY& p, const TileXY& q) { return std::pair(p.second, p.first) < std::pair(q.second, q.first); });
        for (std::size_t a = 0; a < o.size();) {
            std::size_t z = a + 1;
            while (z < o.size() && o[z].second == o[a].second && o[z].first == o[z - 1].first + 1) ++z;
            const V2d p = fr.tile_origin(o[a].first, o[a].second);
            Box x;
            fr.to_latlon(p, x.s, x.w);
            fr.to_latlon({p.x + fr.tile_span() * static_cast<double>(z - a), p.y + fr.tile_span()}, x.n, x.e);
            b.boxes.push_back(x);
            a = z;
        }
        s->queue.push_back(std::move(b));
        ++(rel ? rel_batches : batches);
    }
    start_fetching(s);
}

// The tiles within `radius` of the lines (their own first) and the ones added by hand, where nobody has asked yet.
void Work::ask_streets(int radius, const RouteEdits& e) {
    std::vector<TileXY> want;
    std::set<TileXY> in;
    const auto add = [&](TileXY k) {
        if (in.insert(k).second && !asked.count(k)) want.push_back(k);
    };
    for (const auto& k : route_order) add(k);
    for (const auto& k : e.add_tiles) add(k);
    const double r = (std::clamp)(radius, 50, 1000), span = fr.tile_span(), step = (std::max)(25.0, r * 0.3);
    const int m = static_cast<int>(std::ceil(r / span));
    for (const auto& l : lines) {
        if (l.pts.empty()) continue;
        double left = 0;
        const auto round = [&](V2d p) {
            if (s->opt.max_tiles > 0 && !route_tiles.count(tile(p))) return; // (only as far as the map goes)
            const TileXY c = tile(p);
            for (int a = -m; a <= m; ++a)
                for (int b = -m; b <= m; ++b) {
                    const TileXY k{c.first + a, c.second + b};
                    const V2d o = fr.tile_origin(k.first, k.second);
                    const double dx = (std::max)({o.x - p.x, 0.0, p.x - o.x - span}), dy = (std::max)({o.y - p.y, 0.0, p.y - o.y - span});
                    if (dx * dx + dy * dy <= r * r) add(k);
                }
        };
        round(l.pts[0]);
        for (std::size_t i = 0; i + 1 < l.pts.size(); ++i) {
            const double n = len(l.pts[i + 1] - l.pts[i]);
            const V2d d = norm(l.pts[i + 1] - l.pts[i]);
            for (; left <= n; left += step) round(l.pts[i] + d * left);
            left -= n;
        }
    }
    std::vector<std::pair<double, double>> look;
    {
        std::lock_guard<std::mutex> lk(s->mu);
        look = s->look;
    }
    for (const auto& [la, lo] : look) { // the streets from there to where the lines are nearest
        const V2d p = fr.to_plane(la, lo);
        V2d to = p;
        double best = 15000;
        for (const auto& l : lines)
            for (const V2d q : l.pts)
                if (const double d = len(q - p); d < best) best = d, to = q;
        if (best >= 15000) continue;
        for (double x = 0; x <= best + 1; x += span * 0.5)
            for (const V2d o : {V2d{0, 0}, V2d{span, 0}, V2d{-span, 0}, V2d{0, span}, V2d{0, -span}}) add(tile(p + (to - p) * (x / (std::max)(1.0, best)) + o));
    }
    asked.insert(want.begin(), want.end());
    add_batches(want, false);
}

void Work::ask_others() { // the other lines on the map's tiles
    rels_asked = true;
    if (!s->opt.nearby_lines) {
        rels_in = true;
        return;
    }
    // (from the agencies' own files alone, as Gen::nearby_lines)
    if (gtfs_files(s->opt).empty()) return;
    std::thread([s = s, fr = fr, tiles = route_tiles] {
        std::vector<GtfsNear> v;
        try {
            v = gtfs_near(s->opt, [&](double la, double lo) {
                std::int32_t x = 0, y = 0;
                fr.tile_of(fr.to_plane(la, lo), x, y);
                return tiles.count({x, y}) > 0;
            }, 50);
        } catch (const std::exception& e) {
            log::warn(std::string("preview: other lines: ") + e.what());
        }
        std::lock_guard<std::mutex> lk(s->mu);
        s->near_lines = std::move(v);
        s->near_ready = true;
        s->cv.notify_all();
    }).detach();
}

void Work::match() {
    matched = true;
    std::vector<const std::vector<std::pair<double, double>>*> drawn;
    for (const auto& [i, shape] : shapes) drawn.push_back(&shape);
    open_to_buses(osm, fr, drawn);
    for (const auto& [i, shape] : shapes) {
        if (s->job.cancelled()) return;
        const auto& v = lines[i].v;
        nodes[i] = is_place(v) ? street_by(osm, fr, v.lat, v.lon) : match_shape(osm, fr, shape, v.ref);
        lines[i].error.clear();
        if (nodes[i].size() < 2) nodes[i].clear(), lines[i].error = tr_lit("no se pudo ubicar sobre las calles");
    }
}

void Work::read_rels() {
    std::set<std::string> own_ref;
    for (const auto& l : lines) {
        own_ref.insert(l.v.ref);
        std::string b = l.v.ref; // (a branch - 84A - is the line itself, see Gen::nearby_lines)
        while (b.size() > 1 && std::isalpha(static_cast<unsigned char>(b.back())) && std::isdigit(static_cast<unsigned char>(b[0]))) b.pop_back();
        own_ref.insert(b);
    }
    std::erase_if(near_gtfs, [&](const GtfsNear& g) { return own_ref.count(number(g.ref)) || own_ref.count(g.ref); });
    near_pts.clear();
    for (const auto& g : near_gtfs) {
        std::vector<V2d> p;
        for (const auto& q : g.shape) p.push_back(fr.to_plane(q.first, q.second));
        near_pts.push_back(std::move(p));
    }
}

std::shared_ptr<Preview> Work::base(int radius) const {
    auto p = std::make_shared<Preview>();
    p->fr = fr;
    p->lines = lines;
    p->route_tiles = route_tiles;
    p->tiles = route_tiles;
    p->loaded = loaded;
    p->left_hand = left_hand;
    p->radius = radius;
    p->lo = {1e18, 1e18};
    p->hi = {-1e18, -1e18};
    for (const auto& l : lines)
        if (is_place(l.v)) // (a place: the map around it)
        {
                const V2d q = fr.to_plane(l.v.lat, l.v.lon);
                const double w = (std::max)(l.v.around, 200.0);
                p->lo = {(std::min)(p->lo.x, q.x - w), (std::min)(p->lo.y, q.y - w)};
                p->hi = {(std::max)(p->hi.x, q.x + w), (std::max)(p->hi.y, q.y + w)};
        } else for (const auto& q : l.pts) {
            p->lo = {(std::min)(p->lo.x, q.x), (std::min)(p->lo.y, q.y)};
            p->hi = {(std::max)(p->hi.x, q.x), (std::max)(p->hi.y, q.y)};
        }
    return p;
}

std::shared_ptr<const Preview> Work::make(int radius, const RouteEdits& e, std::uint64_t no, bool others) {
    const auto t0 = std::chrono::steady_clock::now();
    auto out = base(radius);
    Preview& p = *out;
    p.edits_no = no;
    p.tiles.insert(e.add_tiles.begin(), e.add_tiles.end());
    for (const auto& k : e.drop_tiles) p.tiles.erase(k);
    {
        std::vector<std::vector<V2d>> ways;
        for (const auto& l : lines)
            if (!l.v.rail && !is_place(l.v)) ways.push_back(l.pts);
        p.stop_bays = mapped_stop_bays(osm, fr, ways, left_hand);
    }

    OsmData all; // (the ways alone: apply_edits needs no nodes)
    for (const auto& [id, w] : osm.ways)
        if (w.nodes.size() >= 2 && wanted_way(w.tags)) all.ways.emplace(id, w);
    // (a car park's lane the line itself uses)
    std::set<EditSeg> on_line;
    for (const auto& n : nodes)
        for (std::size_t i = 0; i + 1 < n.size(); ++i) on_line.insert(edit_seg(n[i], n[i + 1]));
    for (const auto& [id, w] : osm.ways)
        if (drivable(w.tags) && !all.ways.count(id))
            for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
                if (on_line.count(edit_seg(w.nodes[i], w.nodes[i + 1]))) {
                    all.ways.emplace(id, w);
                    break;
                }
    apply_edits(all, e, left_hand);

    // the generator's own answer, over the streets on the map's tiles and a tile round them
    std::set<TileXY> close;
    for (const auto& k : p.tiles)
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b) close.insert({k.first + a, k.second + b});
    Network net;
    const auto t1 = std::chrono::steady_clock::now();
    std::vector<std::vector<std::int64_t>> rn;
    for (const auto& n : nodes)
        if (n.size() >= 2) rn.push_back(n);
    if (!rn.empty()) {
        OsmData d;
        for (const auto& [id, w] : all.ways) {
            const bool here = std::any_of(w.nodes.begin(), w.nodes.end(), [&](std::int64_t n) {
                const auto q = pos.find(n);
                return q != pos.end() && close.count(tile(q->second));
            });
            if (!here) continue;
            d.ways.emplace(id, w);
            for (const auto n : w.nodes)
                if (const auto q = osm.nodes.find(n); q != osm.nodes.end()) d.nodes.emplace(n, q->second);
        }
        net = build_network(d, fr, rn, s->opt.only_route ? -1.0 : s->opt.corridor_m, left_hand, [](const Edge&) { return 0.0; }, {},
                            [&](V2d q) { return near_tiles(p.tiles, q, 20); }, &e);
    }
    const double net_ms = ms_since(t1);

    const auto here = [&](V2d a, V2d b) { return p.tiles.count(tile((a + b) * 0.5)) || p.tiles.count(tile(a)) || p.tiles.count(tile(b)); };
    const auto bounds = [](PreviewStreet& st) {
        st.lo = st.hi = st.pts[0];
        for (const auto& q : st.pts) {
            st.lo = {(std::min)(st.lo.x, q.x), (std::min)(st.lo.y, q.y)};
            st.hi = {(std::max)(st.hi.x, q.x), (std::max)(st.hi.y, q.y)};
        }
    };
    std::vector<const OWay*> ways;
    for (const auto& [id, w] : all.ways) ways.push_back(&w);
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    std::unordered_map<std::int64_t, std::size_t> index;
    std::set<EditSeg> made; // what is generated (the other lines' metres)
    const auto count = [&](V2d a, V2d b) { p.street_km += len(b - a) * 0.001 * (p.tiles.count(tile((a + b) * 0.5)) ? 1.0 : 0.5); };
    for (const OWay* w : ways) {
        PreviewStreet st;
        for (const auto n : w->nodes)
            if (const auto q = pos.find(n); q != pos.end()) st.nodes.push_back(n), st.pts.push_back(q->second);
        if (st.pts.size() < 2) continue;
        st.way = w->id;
        st.highway = street_kind(w->tags);
        st.name = tag(w->tags, "name").empty() ? tag(w->tags, "ref") : tag(w->tags, "name");
        st.path = is_path(w->tags);
        const auto yes = [&](const char* k) { return !tag(w->tags, k).empty() && tag(w->tags, k) != "no"; };
        st.bridge = yes("bridge");
        st.tunnel = yes("tunnel") && tag(w->tags, "tunnel") != "building_passage";
        const std::string& cy = tag(w->tags, "feditor:cycle");
        st.cycle = cy.empty() ? 0 : std::atoi(cy.c_str());
        st.on.assign(st.pts.size() - 1, 0);
        std::map<int, int> of; // edge * 2 + (against) -> segments
        for (std::size_t i = 0; i + 1 < st.nodes.size(); ++i) {
            const auto it = net.seg_edge.find({st.nodes[i], st.nodes[i + 1]});
            if (it == net.seg_edge.end()) continue;
            ++of[it->second];
            if (!here(st.pts[i], st.pts[i + 1])) continue;
            const auto k = edit_seg(st.nodes[i], st.nodes[i + 1]);
            st.on[i] = on_line.count(k) ? 2 : 1;
            made.insert(k);
            count(st.pts[i], st.pts[i + 1]);
        }
        if (!of.empty()) {
            const int k = std::max_element(of.begin(), of.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
            const RoadClass& c = net.edges[static_cast<std::size_t>(k / 2)].cls;
            st.cls = k & 1 ? turned(c) : c;
        } else if (st.path) {
            st.cls.lane_dm = 13;
            st.cls.side_l_dm = st.cls.side_r_dm = 0;
        } else {
            st.cls = classify_way(w->tags, left_hand);
            if (tag(w->tags, "oneway") == "-1") st.cls = turned(st.cls);
        }
        // (the bike lanes as the way's own order has them)
        if (const int wide = (std::max)(st.cls.cyc_l_dm, st.cls.cyc_r_dm); wide > 0) st.cls.cyc_l_dm = st.cycle & 1 ? wide : 0, st.cls.cyc_r_dm = st.cycle & 2 ? wide : 0;
        st.oneway = st.cls.fwd == 0 || st.cls.back == 0;
        bounds(st);
        index[st.way] = p.streets.size();
        p.streets.push_back(std::move(st));
    }
    // The first metres of the streets that meet the generated ones: where they end between two nodes, a street of its own
    // over the rest of that stretch, with the same two nodes (after all the others: it is drawn over them).
    for (const auto& [k, v] : net.seg_edge) {
        if (k.first < 0 || k.second >= 0) continue;
        const Edge& ed = net.edges[static_cast<std::size_t>(v / 2)];
        if (ed.pts.size() < 2) continue;
        const V2d end = ed.osm.front() == k.second ? ed.pts.front() : ed.pts.back();
        const PreviewStreet* best = nullptr;
        std::size_t seg = 0;
        double bd = 8;
        for (const auto id : {ed.way, ed.way_a, ed.way_b}) {
            const auto it = index.find(id);
            if (it == index.end()) continue;
            const auto& st = p.streets[it->second];
            for (std::size_t i = 0; i + 1 < st.nodes.size(); ++i)
                if (st.nodes[i] == k.first || st.nodes[i + 1] == k.first)
                    if (const double q = seg_dist(end, st.pts[i], st.pts[i + 1]); q < bd) bd = q, best = &st, seg = i;
        }
        if (!best || best->on[seg]) continue;
        PreviewStreet st = *best;
        const bool from_a = best->nodes[seg] == k.first;
        st.nodes = {best->nodes[seg], best->nodes[seg + 1]};
        st.pts = from_a ? std::vector<V2d>{best->pts[seg], end} : std::vector<V2d>{end, best->pts[seg + 1]};
        if (!here(st.pts[0], st.pts[1])) continue;
        st.on = {1};
        bounds(st);
        count(st.pts[0], st.pts[1]);
        p.streets.push_back(std::move(st));
    }
    for (const auto& c : net.clusters) p.crossings += !c.joint && (c.edges.size() >= 2 || c.round) && p.tiles.count(tile(c.c)) ? 1 : 0;

    if (others) {
        const auto pts_of = [&](const std::vector<std::int64_t>& n) {
            std::vector<V2d> v;
            for (const auto id : n)
                if (const auto q = pos.find(id); q != pos.end()) v.push_back(q->second);
            return v;
        };
        if (!near_gtfs.empty()) {
            // (their shapes are lines of their own: how much of each lies on a generated street, by cells of 12 m)
            const auto cell = [](V2d q) {
                return (static_cast<std::int64_t>(std::floor(q.x / 12.0)) << 32) ^ static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(q.y / 12.0)));
            };
            std::unordered_set<std::int64_t> cells;
            for (const auto& st : p.streets)
                for (std::size_t i = 0; i < st.on.size(); ++i) {
                    if (!st.on[i]) continue;
                    const double l = len(st.pts[i + 1] - st.pts[i]);
                    for (double q = 0; q <= l; q += 8)
                        for (int a = -1; a <= 1; ++a)
                            for (int b = -1; b <= 1; ++b) cells.insert(cell(st.pts[i] + norm(st.pts[i + 1] - st.pts[i]) * q + V2d{a * 12.0, b * 12.0}));
                }
            std::map<std::string, std::pair<PreviewNearby, std::unordered_set<std::int64_t>>> by;
            for (std::size_t k = 0; k < near_gtfs.size(); ++k) { // (the longest first: its name)
                auto& [n, seen] = by[near_gtfs[k].ref];
                if (n.name.empty()) n.ref = near_gtfs[k].ref, n.name = near_gtfs[k].name;
                const auto& v = near_pts[k];
                for (std::size_t i = 0; i + 1 < v.size(); ++i) {
                    const double l = len(v[i + 1] - v[i]);
                    for (double q = 6; q <= l; q += 12)
                        if (const auto c = cell(v[i] + norm(v[i + 1] - v[i]) * q); cells.count(c)) seen.insert(c);
                }
                n.ways.push_back(v);
            }
            for (auto& [ref, q] : by) {
                q.first.metres = static_cast<double>(q.second.size()) * 12.0;
                if (q.first.metres >= 50) p.nearby.push_back(std::move(q.first));
            }
        }
        std::sort(p.nearby.begin(), p.nearby.end(), [](const auto& a, const auto& b) { return a.metres > b.metres; });
    }
    char b[200];
    std::snprintf(b, sizeof(b), "preview: network %.0f ms, all %.0f ms: %zu streets, %zu edges, %d crossings, %.1f km, %zu tiles, %zu other lines", net_ms, ms_since(t0),
                  p.streets.size(), net.edges.size(), p.crossings, p.street_km, p.tiles.size(), p.nearby.size());
    log::info(b);
    return out;
}

void Work::run() {
    const auto say = [&](const std::string& e) {
        std::lock_guard<std::mutex> lk(s->mu);
        s->error = e;
    };
    const auto show = [&](std::shared_ptr<const Preview> p) {
        std::lock_guard<std::mutex> lk(s->mu);
        s->shown = std::move(p);
    };
    const auto quit = [&] {
        std::lock_guard<std::mutex> lk(s->mu);
        s->working = false;
        s->stage.clear();
    };
    const bool some = load_lines();
    std::string bad; // the lines that could not be read
    const auto bad_lines = [&] {
        bad.clear();
        for (const auto& l : lines)
            if (!l.error.empty()) bad += (bad.empty() ? "" : "\n") + (l.v.name.empty() ? l.v.ref : l.v.name) + ": " + l.error;
    };
    bad_lines();
    if (s->job.cancelled()) return;
    if (!some) {
        say(bad.empty() ? tr_lit("Ninguna de las líneas se pudo leer") : bad);
        return quit();
    }
    plan_tiles();
    int radius = 0, planned = -1;
    std::set<TileXY> planned_tiles;
    RouteEdits edits;
    std::uint64_t no = 0;
    {
        std::lock_guard<std::mutex> lk(s->mu);
        radius = s->radius, edits = s->edits, no = s->edits_no;
    }
    say(bad);
    show(base(radius));
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    planned = radius, planned_tiles = edits.add_tiles;
    ask_streets(radius, edits); // (they come while the country is asked for)
    s->set_stage(tr_lit("Armando la red de calles"));
    left_hand = drives_left(la, lo, s->opt.side);

    bool dirty = true, first = true, near_done = gtfs_files(s->opt).empty() || !s->opt.nearby_lines;
    for (;;) {
        std::vector<Got> got;
        bool retry = false;
        {
            std::unique_lock<std::mutex> lk(s->mu);
            const bool idle = batches_in == batches && rel_batches == 0 && (rels_asked ? near_done : route_tiles.empty());
            const auto news = [&] {
                return s->job.cancelled() || !s->got.empty() || s->edits_no != no || s->radius != radius || s->retry || (s->near_ready && !near_done);
            };
            if (!first && !news()) {
                s->working = !idle;
                if (idle) s->stage.clear();
                else if (batches_in < batches) {
                    char b[120];
                    std::snprintf(b, sizeof(b), tr_lit("Bajando las calles: %d de %d"), batches_in, batches);
                    s->stage = b;
                } else {
                    s->stage = tr_lit("Buscando las otras líneas que pasan por estas calles");
                }
                s->cv.wait(lk, news);
            }
            if (s->job.cancelled()) return;
            s->working = true;
            got = std::move(s->got);
            s->got.clear();
            if (s->edits_no != no || s->radius != radius) dirty = true;
            radius = s->radius, edits = s->edits, no = s->edits_no;
            retry = s->retry;
            s->retry = false;
            if (s->near_ready && !near_done) near_gtfs = std::move(s->near_lines), near_done = true, dirty = true, read_rels();
        }
        first = false;
        bool more = false;
        for (auto& g : got) {
            (g.b.rels ? --rel_batches : ++batches_in);
            if (!g.ok) {
                if (!g.b.rels) failed.insert(g.b.tiles.begin(), g.b.tiles.end());
                else log::info("preview: other lines of " + std::to_string(g.b.tiles.size()) + " tiles not read");
                continue;
            }
            for (auto& [id, r] : g.d.rels) rels[id] = std::move(r);
            g.d.rels.clear();
            if (g.b.rels) continue;
            place_nodes(g.d);
            merge(osm, std::move(g.d));
            loaded.insert(g.b.tiles.begin(), g.b.tiles.end());
            if (g.b.route) matched = false;
            more = true;
        }
        dirty |= more;
        if (retry && !failed.empty()) {
            for (const auto& k : failed) asked.erase(k);
            failed.clear();
            planned = -1;
        }
        if (radius != planned || edits.add_tiles != planned_tiles) {
            planned = radius, planned_tiles = edits.add_tiles;
            ask_streets(radius, edits);
        }
        const bool settled = std::all_of(route_tiles.begin(), route_tiles.end(), [&](const TileXY& k) { return loaded.count(k) || failed.count(k); });
        if (settled && !shapes.empty() && !matched) {
            s->set_stage(tr_lit("Armando la red de calles"));
            match();
            bad_lines();
            dirty = true;
        }
        if (batches_in == batches && !rels_asked) ask_others();
        if (rels_asked && rel_batches == 0 && (!rels_in || more)) { // (all in, or more streets for them to run on)
            rels_in = true;
            read_rels();
            dirty = true;
        }
        std::string e = bad;
        if (!failed.empty()) {
            char b[200];
            std::snprintf(b, sizeof(b), tr_lit("Faltan las calles de %d tiles: OpenStreetMap no respondió"), static_cast<int>(failed.size()));
            const std::string rest = servers_rest();
            e += (e.empty() ? "" : "\n") + (rest.empty() ? std::string(b) : rest);
        }
        say(e);
        if (s->job.cancelled()) return;
        if (!dirty) continue;
        dirty = false;
        show(make(radius, edits, no, rels_in));
    }
}

void start(const SessionPtr& s) {
    std::thread([s] {
        try {
            Work w;
            w.s = s;
            w.run();
        } catch (const std::exception& e) {
            log::warn(std::string("preview: ") + e.what());
            std::lock_guard<std::mutex> lk(s->mu);
            s->error = e.what();
            s->working = false;
            s->stage.clear();
        }
    }).detach();
}

} // namespace

struct PreviewJob::Impl {
    mutable std::mutex mu;
    SessionPtr s;
    std::uint64_t no = 0; // (goes on from one opening to the next)
    [[nodiscard]] SessionPtr now() const {
        std::lock_guard<std::mutex> lk(mu);
        return s;
    }
};

PreviewJob::~PreviewJob() { close(); }

void PreviewJob::open(const Options& opt, int radius, const RouteEdits& edits) {
    close();
    if (!p_) p_ = std::make_shared<Impl>();
    auto s = std::make_shared<Session>();
    s->opt = opt;
    s->cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;
    std::error_code ec;
    fs::create_directories(s->cache, ec);
    s->radius = (std::clamp)(radius, 50, 1000);
    s->edits = edits;
    {
        std::lock_guard<std::mutex> lk(p_->mu);
        s->edits_no = ++p_->no;
        p_->s = s;
    }
    std::map<fs::path, std::vector<std::string>> ask;
    for (const auto& l : opt.lines)
        if (!is_place(l) && !l.gtfs_shape.empty()) ask[l.gtfs_zip.empty() ? opt.gtfs_zip : l.gtfs_zip].push_back(l.gtfs_shape);
    s->times_left = static_cast<int>(ask.size());
    for (const auto& [zip, trips] : ask)
        std::thread([s, zip = zip, trips = trips] {
            auto t = gtfs_times(zip, trips, [&] { return s->job.cancelled(); });
            std::lock_guard<std::mutex> lk(s->mu);
            for (auto& [id, l] : t) s->times[path_utf8(zip) + "|" + id] = std::make_shared<const LineTimes>(std::move(l));
            --s->times_left;
        }).detach();
    start(s);
}

std::shared_ptr<const LineTimes> PreviewJob::times(const LineVariant& v) const {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s || v.gtfs_shape.empty()) return nullptr;
    std::lock_guard<std::mutex> lk(s->mu);
    const auto i = s->times.find(Session::time_key(s->opt, v));
    return i == s->times.end() ? nullptr : i->second;
}
bool PreviewJob::times_busy() const {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return false;
    std::lock_guard<std::mutex> lk(s->mu);
    return s->times_left > 0;
}

void PreviewJob::set_radius(int metres) {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return;
    std::lock_guard<std::mutex> lk(s->mu);
    s->radius = (std::clamp)(metres, 50, 1000);
    s->retry = true; // (what did not come the last time too)
    s->working = true;
    s->cv.notify_all();
}

void refresh_streets() { ask_osm_again(); }

void PreviewJob::look_at(double lat, double lon) {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return;
    std::lock_guard<std::mutex> lk(s->mu);
    s->look.push_back({lat, lon});
    s->retry = s->working = true;
    s->cv.notify_all();
}

std::vector<BusDepot> find_bus_depots(double s, double w, double n, double e, std::string& err) {
    char b[128];
    std::snprintf(b, sizeof(b), "(%.5f,%.5f,%.5f,%.5f)", s, w, n, e);
    const std::string x = b;
    const std::string t = overpass("[out:json][timeout:60];(nw[amenity=bus_depot]" + x + ";nw[landuse=depot]" + x + ";nw[industrial~\"depot\"]" + x + ";nw[building=bus_depot]" + x + ";way[depot=bus]" + x + ";);out body;>;out skel qt;", err, nullptr, 2);
    std::vector<BusDepot> v;
    OsmData d;
    if (t.empty() || !parse_osm_json(t, d)) return v;
    const auto put = [&](const Tags& g, double la, double lo) {
        for (const char* k : {"depot", "railway", "industrial"})
            if (const auto& q = tag(g, k); q == "tram" || q == "train" || q == "railway") return;
        if (tag(g, "amenity") != "bus_depot" && tag(g, "landuse") != "depot" && tag(g, "building") != "bus_depot" && tag(g, "depot") != "bus" && tag(g, "industrial").find("depot") == std::string::npos) return;
        const std::string& name = tag(g, "name");
        v.push_back({name.empty() ? tag(g, "operator") : name, la, lo});
    };
    for (const auto& [id, q] : d.nodes)
        if (!q.tags.empty()) put(q.tags, q.lat, q.lon);
    for (const auto& [id, q] : d.ways) {
        double la = 0, lo = 0;
        int m = 0;
        for (const auto i : q.nodes)
            if (const auto it = d.nodes.find(i); it != d.nodes.end()) la += it->second.lat, lo += it->second.lon, ++m;
        if (m) put(q.tags, la / m, lo / m);
    }
    return v;
}

std::uint64_t PreviewJob::set_edits(const RouteEdits& e) {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return 0;
    std::uint64_t no = 0;
    {
        std::lock_guard<std::mutex> lk(p_->mu);
        no = ++p_->no;
    }
    std::lock_guard<std::mutex> lk(s->mu);
    s->edits = e;
    s->edits_no = no;
    s->working = true;
    s->cv.notify_all();
    return no;
}

void PreviewJob::close() {
    if (!p_) return;
    SessionPtr s;
    {
        std::lock_guard<std::mutex> lk(p_->mu);
        s = std::move(p_->s);
        p_->s.reset();
    }
    if (!s) return;
    s->job.cancel();
    std::lock_guard<std::mutex> lk(s->mu);
    s->queue.clear();
    s->cv.notify_all();
}

std::shared_ptr<const Preview> PreviewJob::get() const {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return {};
    std::lock_guard<std::mutex> lk(s->mu);
    return s->shown;
}
bool PreviewJob::busy() const {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return false;
    std::lock_guard<std::mutex> lk(s->mu);
    return s->working;
}
std::string PreviewJob::stage() const {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return {};
    std::lock_guard<std::mutex> lk(s->mu);
    return s->working ? s->stage : std::string{};
}
std::string PreviewJob::error() const {
    const auto s = p_ ? p_->now() : nullptr;
    if (!s) return {};
    std::lock_guard<std::mutex> lk(s->mu);
    return s->error;
}

PreviewJob& preview_job() {
    static PreviewJob& j = *new PreviewJob; // (never taken down: a download may still be under way when the program ends)
    return j;
}

// ---- streets by what the user points at ----

namespace {

using Seg = std::pair<std::size_t, std::size_t>; // street, segment

struct Look { // the streets by their nodes; the first metres drawn over a street (the same way once more) left out
    const Preview& p;
    std::vector<bool> real;
    std::unordered_map<std::int64_t, std::vector<Seg>> at;
    explicit Look(const Preview& v, bool nodes = true) : p(v), real(v.streets.size(), true) {
        std::unordered_set<std::int64_t> seen;
        for (std::size_t i = 0; i < p.streets.size(); ++i) {
            const auto& st = p.streets[i];
            if (!seen.insert(st.way).second) {
                real[i] = false;
                continue;
            }
            if (!nodes) continue;
            for (std::size_t k = 0; k + 1 < st.nodes.size(); ++k) at[st.nodes[k]].push_back({i, k}), at[st.nodes[k + 1]].push_back({i, k});
        }
    }
    [[nodiscard]] TileXY tile(V2d q) const {
        std::int32_t x = 0, y = 0;
        p.fr.tile_of(q, x, y);
        return {x, y};
    }
    [[nodiscard]] const PreviewStreet& st(Seg s) const { return p.streets[s.first]; }
    [[nodiscard]] EditSeg key(Seg s) const { return edit_seg(st(s).nodes[s.second], st(s).nodes[s.second + 1]); }
    [[nodiscard]] bool on_map(Seg s) const {
        const V2d a = st(s).pts[s.second], b = st(s).pts[s.second + 1];
        return p.tiles.count(tile((a + b) * 0.5)) || p.tiles.count(tile(a)) || p.tiles.count(tile(b));
    }
    [[nodiscard]] bool touches(Seg s, TileXY t) const {
        const V2d a = st(s).pts[s.second], b = st(s).pts[s.second + 1];
        return tile((a + b) * 0.5) == t || tile(a) == t || tile(b) == t;
    }
    // the way itself of a street that may be only its first metres
    [[nodiscard]] Seg whole(Seg s) const {
        if (real[s.first]) return s;
        for (std::size_t i = 0; i < s.first; ++i)
            if (real[i] && st({i, 0}).way == st(s).way)
                for (std::size_t k = 0; k + 1 < p.streets[i].nodes.size(); ++k)
                    if (key({i, k}) == key(s)) return {i, k};
        return s;
    }
};

bool motorway(const std::string& h) { return h == "motorway" || h == "motorway_link" || h == "trunk" || h == "trunk_link"; }
bool bus_road(const std::string& h) { return h == "busway" || h == "bus_guideway"; }

} // namespace

std::vector<EditSeg> to_tile_edge(const Preview& p, std::size_t street, std::size_t seg) {
    if (street >= p.streets.size() || seg + 1 >= p.streets[street].pts.size()) return {};
    const Look l(p);
    const Seg first = l.whole({street, seg});
    const auto& s0 = l.st(first);
    const TileXY t = l.tile((s0.pts[first.second] + s0.pts[first.second + 1]) * 0.5);
    std::set<EditSeg> out{l.key(first)};
    for (const bool fwd : {true, false}) {
        Seg at = first;
        bool up = fwd; // along the way's own order?
        for (int guard = 0; guard < 2000; ++guard) {
            const auto& st = l.st(at);
            const std::size_t to = up ? at.second + 1 : at.second, from = up ? at.second : at.second + 1;
            if (l.tile(st.pts[to]) != t) break;
            const V2d d = norm(st.pts[to] - st.pts[from]);
            const std::int64_t n = st.nodes[to];
            Seg next{SIZE_MAX, 0};
            bool next_up = true;
            if (up ? at.second + 2 < st.nodes.size() : at.second > 0) {
                next = {at.first, up ? at.second + 1 : at.second - 1};
                next_up = up;
            } else if (const auto it = l.at.find(n); it != l.at.end()) {
                // the same name; else the straightest way on
                double best = -1;
                for (const Seg& q : it->second) {
                    const auto& o = l.st(q);
                    if (q == at || o.path != st.path || o.tunnel || bus_road(o.highway) != bus_road(st.highway) || out.count(l.key(q))) continue;
                    const bool a = o.nodes[q.second] == n;
                    const V2d od = norm(a ? o.pts[q.second + 1] - o.pts[q.second] : o.pts[q.second] - o.pts[q.second + 1]);
                    const double c = dot(d, od);
                    const bool same = !st.name.empty() && o.name == st.name;
                    if (c < (same ? 0.0 : st.name.empty() ? 0.7 : 0.87)) continue; // (a street that goes on under another name)
                    if (c + (same ? 2.0 : 0.0) > best) best = c + (same ? 2.0 : 0.0), next = q, next_up = a;
                }
            }
            if (next.first == SIZE_MAX || !out.insert(l.key(next)).second) break;
            at = next;
            up = next_up;
        }
    }
    return {out.begin(), out.end()};
}

std::vector<EditSeg> whole_street(const Preview& p, std::size_t street) {
    if (street >= p.streets.size()) return {};
    const auto& s0 = p.streets[street];
    std::set<EditSeg> out;
    if (!s0.name.empty()) {
        const Look l(p, false);
        for (std::size_t i = 0; i < p.streets.size(); ++i) {
            const auto& st = p.streets[i];
            if (!l.real[i] || st.name != s0.name || st.path != s0.path || bus_road(st.highway) != bus_road(s0.highway)) continue;
            for (std::size_t k = 0; k + 1 < st.nodes.size(); ++k)
                if (l.on_map({i, k})) out.insert(l.key({i, k}));
        }
        return {out.begin(), out.end()};
    }
    // all that is connected to it, of the same kind
    const Look l(p);
    const auto like = [&](const PreviewStreet& o) {
        return o.path == s0.path && (o.highway == s0.highway || (motorway(o.highway) && motorway(s0.highway)) || (bus_road(o.highway) && bus_road(s0.highway)));
    };
    std::vector<std::size_t> todo{l.whole({street, 0}).first};
    std::set<std::size_t> seen(todo.begin(), todo.end());
    const bool spreads = motorway(s0.highway) || bus_road(s0.highway) || s0.path;
    while (!todo.empty()) {
        const std::size_t i = todo.back();
        todo.pop_back();
        const auto& st = p.streets[i];
        for (std::size_t k = 0; k + 1 < st.nodes.size(); ++k) {
            if (!l.on_map({i, k})) continue;
            out.insert(l.key({i, k}));
            if (!spreads) continue;
            for (const auto n : {st.nodes[k], st.nodes[k + 1]})
                if (const auto it = l.at.find(n); it != l.at.end())
                    for (const Seg& q : it->second)
                        if (like(l.st(q)) && seen.insert(q.first).second) todo.push_back(q.first);
        }
    }
    return {out.begin(), out.end()};
}

std::vector<EditSeg> streets_of_tile(const Preview& p, TileXY t) {
    const Look l(p, false);
    std::set<EditSeg> out;
    for (std::size_t i = 0; i < p.streets.size(); ++i) {
        const auto& st = p.streets[i];
        if (!l.real[i] || st.tunnel || st.path || st.highway == "service") continue;
        for (std::size_t k = 0; k + 1 < st.nodes.size(); ++k)
            if (l.touches({i, k}, t)) out.insert(l.key({i, k}));
    }
    return {out.begin(), out.end()};
}

std::vector<EditSeg> depot_ways(const Preview& p, const std::vector<std::int64_t>& depot, const std::function<int(const PreviewLine&)>& of) {
    std::vector<EditSeg> out;
    if (depot.size() < 2) return out;
    struct Go {
        std::int64_t to;
        double cost;
    };
    std::unordered_map<std::int64_t, std::vector<Go>> next;
    std::unordered_map<std::int64_t, V2d> lined; // the nodes the lines run by
    for (const auto& st : p.streets) {
        if (st.path) continue;
        const double dear = st.highway == "service" ? 3.0 : st.cls.rank >= 3 ? 1.5 : 1.0;
        for (std::size_t i = 0; i + 1 < st.nodes.size(); ++i) {
            const double c = len(st.pts[i + 1] - st.pts[i]) * dear;
            if (st.cls.fwd > 0) next[st.nodes[i]].push_back({st.nodes[i + 1], c});
            if (st.cls.back > 0) next[st.nodes[i + 1]].push_back({st.nodes[i], c});
            if (i < st.on.size() && st.on[i] == 2) lined[st.nodes[i]] = st.pts[i], lined[st.nodes[i + 1]] = st.pts[i + 1];
        }
    }
    const auto way = [&](const std::vector<std::int64_t>& from, std::int64_t to) {
        std::unordered_map<std::int64_t, std::pair<double, std::int64_t>> got;
        std::set<std::pair<double, std::int64_t>> todo;
        for (const auto n : from) got[n] = {0.0, 0}, todo.insert({0.0, n});
        while (!todo.empty()) {
            const auto [c, n] = *todo.begin();
            todo.erase(todo.begin());
            if (n == to) break;
            const auto g = next.find(n);
            if (g == next.end()) continue;
            for (const auto& s : g->second) {
                const auto had = got.find(s.to);
                if (had != got.end() && had->second.first <= c + s.cost) continue;
                if (had != got.end()) todo.erase({had->second.first, s.to});
                got[s.to] = {c + s.cost, n};
                todo.insert({c + s.cost, s.to});
            }
        }
        std::vector<EditSeg> v;
        if (!got.count(to)) return std::pair{false, v};
        for (auto n = to; got.at(n).second; n = got.at(n).second) v.push_back(edit_seg(got.at(n).second, n));
        return std::pair{true, v};
    };
    const auto nearest = [&](V2d q) {
        std::int64_t b = 0;
        double d = 200;
        for (const auto& [n, at] : lined)
            if (const double l = len(at - q); l < d) d = l, b = n;
        return b;
    };
    std::set<EditSeg> all{edit_seg(depot[0], depot[1])};
    bool first = true, some = false;
    for (const auto& l : p.lines) { // (a line it cannot get to goes without; none at all: no depot)
        if (l.pts.size() < 2 || is_place(l.v)) continue;
        const int want = of ? of(l) : 3;
        if (!want) continue;
        std::vector<std::int64_t> from{depot[0], depot[1]};
        std::vector<std::int64_t> by;
        if (want & 1) {
            if (first) by.assign(depot.begin() + 2, depot.end());
            first = false;
            by.push_back(nearest(l.pts.front()));
        }
        for (const auto n : by) {
            const auto [ok, v] = way(from, n);
            if (!n || !ok) break;
            some = true;
            all.insert(v.begin(), v.end());
            from = {n};
        }
        const auto end = want & 2 ? nearest(l.pts.back()) : 0;
        if (!end) continue;
        const auto [ok, v] = way({end}, depot[0]);
        if (!ok) continue;
        all.insert(v.begin(), v.end());
    }
    if (some) out.assign(all.begin(), all.end());
    return out;
}

std::vector<std::vector<double>> depot_metres(const Preview& p, const std::vector<std::vector<std::int64_t>>& depots) {
    std::vector<std::vector<double>> out(p.lines.size(), std::vector<double>(depots.size(), 1e18));
    std::unordered_map<std::int64_t, std::vector<std::pair<std::int64_t, double>>> next;
    std::vector<std::pair<std::int64_t, double>> start(p.lines.size(), {0, 200.0}); // the node of a line's street nearest to its first point
    for (const auto& st : p.streets) {
        if (st.path) continue;
        for (std::size_t i = 0; i + 1 < st.nodes.size(); ++i) {
            const double c = len(st.pts[i + 1] - st.pts[i]);
            if (st.cls.fwd > 0) next[st.nodes[i]].push_back({st.nodes[i + 1], c});
            if (st.cls.back > 0) next[st.nodes[i + 1]].push_back({st.nodes[i], c});
            if (i >= st.on.size() || st.on[i] != 2) continue;
            for (std::size_t l = 0; l < p.lines.size(); ++l)
                for (const std::size_t k : {i, i + 1})
                    if (!p.lines[l].pts.empty())
                        if (const double d = len(st.pts[k] - p.lines[l].pts.front()); d < start[l].second) start[l] = {st.nodes[k], d};
        }
    }
    for (std::size_t k = 0; k < depots.size(); ++k) {
        if (depots[k].size() < 2) continue;
        std::unordered_map<std::int64_t, double> got;
        std::set<std::pair<double, std::int64_t>> todo;
        for (const auto n : {depots[k][0], depots[k][1]}) got[n] = 0.0, todo.insert({0.0, n});
        while (!todo.empty()) {
            const auto [c, n] = *todo.begin();
            todo.erase(todo.begin());
            if (c > kDepotReach) break;
            const auto g = next.find(n);
            if (g == next.end()) continue;
            for (const auto& [to, more] : g->second) {
                const auto had = got.find(to);
                if (had != got.end() && had->second <= c + more) continue;
                if (had != got.end()) todo.erase({had->second, to});
                got[to] = c + more;
                todo.insert({c + more, to});
            }
        }
        for (std::size_t l = 0; l < p.lines.size(); ++l)
            if (const auto i = got.find(start[l].first); start[l].first && i != got.end()) out[l][k] = i->second;
    }
    return out;
}

std::vector<EditSeg> all_of_kind(const Preview& p, int kind) {
    const Look l(p, false);
    std::set<EditSeg> out;
    for (std::size_t i = 0; i < p.streets.size(); ++i) {
        const auto& st = p.streets[i];
        if (!l.real[i] || st.tunnel) continue;
        const bool it = kind == 0   ? bus_road(st.highway)
                        : kind == 1 ? motorway(st.highway)
                        : kind == 2 ? st.path
                                    : st.highway == "primary" || st.highway == "secondary";
        if (!it) continue;
        for (std::size_t k = 0; k + 1 < st.nodes.size(); ++k)
            if (l.on_map({i, k})) out.insert(l.key({i, k}));
    }
    return {out.begin(), out.end()};
}

} // namespace omsi::routegen
