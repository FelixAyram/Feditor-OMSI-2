#include "engine/plan.hpp"

#include "omsi/crossing_height_deform.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/tt_loader.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sys/resource.h>
#include <unistd.h>

namespace feditor {
namespace osco = omsi::sco;
namespace ospl = omsi::spline;
namespace {
std::string low(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// whether a .sco has lanes or is a stop: its text is looked through, which is far quicker than reading all it says
bool worth_reading(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    const auto s = low(std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
    return s.find("[path]") != std::string::npos || s.find("[path2]") != std::string::npos || s.find("[path_") != std::string::npos || s.find("[busstop]") != std::string::npos;
}
} // namespace

Plan::Plan(Scene& s, V3 near) : s_(s), near_(near) {
    t_ = std::thread([this] {
        setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 15);
        try {
            run();
        } catch (const std::exception& e) {
            omsi::log::error(std::string("plan of the map: ") + e.what());
        }
        tt_ready_ = true, percent_ = 100, ++version_;
    });
}
Plan::~Plan() {
    stop_ = true;
    t_.join();
}

void Plan::run() {
    {
        omsi::tt::TimeTableData d;
        const auto dir = s_.global().root / "TTData";
        std::error_code ec;
        if (fs::is_directory(dir, ec)) (void)omsi::tt::load_ttdata(dir, d);
        std::unordered_map<std::string, std::vector<Departure>> driven; // by trip
        for (const auto& l : d.lines)
            for (const auto& t : l.tours)
                for (const auto& q : t.trips) {
                    Departure e;
                    e.at = q.departure_minutes, e.line = l.name, e.tour = t.number, e.days = t.day_mask & 0xFF, e.profile = q.profile_index;
                    driven[low(q.trip_name)].push_back(std::move(e));
                }
        std::map<std::string, std::size_t> seen; // (the same way under several names: once)
        std::vector<Offer> list;
        for (std::size_t i = 0; i < d.trips.size(); ++i) {
            auto& t = d.trips[i];
            if (t.stations.size() < 2) continue;
            std::vector<Departure> times;
            if (const auto e = driven.find(low(t.name)); e != driven.end()) times = std::move(e->second), driven.erase(e);
            for (auto& q : times) q.trip = i;
            if (t.line.empty() && !times.empty()) t.line = times[0].line;
            std::string key = t.line + "|" + t.terminus + "|" + low(t.track_name);
            for (const auto& s : t.stations) key += "|" + std::to_string(s.object_id), wanted_.insert(s.object_id);
            const auto it = seen.emplace(key, list.size());
            if (it.second) list.push_back({i, 0, {}});
            auto& o = list[it.first->second];
            o.times.insert(o.times.end(), times.begin(), times.end());
        }
        for (auto& o : list) {
            o.tours = static_cast<int>(o.times.size());
            std::stable_sort(o.times.begin(), o.times.end(), [](const auto& a, const auto& b) { return a.at < b.at; });
        }
        for (const auto& t : d.tracks)
            for (const auto& e : t.entries) wanted_.insert(e.id);
        for (const auto& l : d.stn_links)
            for (const auto& e : l.entries) wanted_.insert(e.id);
        const auto number = [](const std::string& s) { return std::strtol(s.c_str(), nullptr, 10); };
        std::stable_sort(list.begin(), list.end(), [&](const auto& a, const auto& b) {
            const auto &x = d.trips[a.trip], &y = d.trips[b.trip];
            if (x.line != y.line) {
                const auto m = number(x.line), n = number(y.line);
                if (m != n) return (m ? m : 1L << 30) < (n ? n : 1L << 30);
                return x.line < y.line;
            }
            return a.tours > b.tours;
        });
        std::lock_guard lk(mu_);
        tt_ = std::move(d), list_ = std::move(list);
    }
    tt_ready_ = true;
    auto keys = s_.tiles();
    const auto far = [&](TileKey k) {
        float x, y, size;
        s_.corner(k, x, y, size);
        return std::hypot(x + size / 2 - near_.x, y + size / 2 - near_.y);
    };
    std::sort(keys.begin(), keys.end(), [&](TileKey a, TileKey b) { return far(a) < far(b); });
    std::size_t next = 9;
    for (std::size_t i = 0; i < keys.size() && !stop_; ++i) {
        read(keys[i]);
        percent_ = static_cast<int>((i + 1) * 99 / keys.size());
        if (i + 1 == next) ++version_, next *= 3;
    }
    omsi::log::info("plan: " + std::to_string(ways_.size()) + " ways, " + std::to_string(stops_.size()) + " stops, " + std::to_string(list_.size()) + " trips");
}
void Plan::read(TileKey k) {
    const auto d = s_.peek(k);
    if (!d) return;
    float ox, oy, size;
    s_.corner(k, ox, oy, size);
    static thread_local std::unordered_map<std::string, bool> worth;
    std::vector<V3> pts;
    std::vector<Way> ways; // (first: in pts)
    std::vector<std::pair<std::int32_t, std::uint32_t>> ids;
    std::vector<std::pair<std::int32_t, Thing>> things;
    std::vector<std::pair<std::string, V3>> stops;
    const auto begin = [&](int kind) { ways.push_back({static_cast<std::uint32_t>(pts.size()), 0, static_cast<std::uint8_t>(kind)}); };
    const auto point = [&](float x, float y) { pts.push_back({ox + x, oy + y, 0}), ++ways.back().count; };
    for (const auto& s : d->splines) {
        const auto def = ospl::load_sli_shared(s.sli_path);
        if (!def || def->only_editor || s.set_collapsed) continue;
        int kind = 9;
        float mid = 0;
        int lanes = 0;
        for (const auto& p : def->paths) {
            if (p.typ == 0) kind = 0, mid += p.lateral, ++lanes;
            else if (p.typ == 2 && kind == 9) kind = 2;
        }
        if (kind == 9 && !wanted_.count(s.id)) continue;
        if (lanes) mid = (s.mirror ? -mid : mid) / static_cast<float>(lanes);
        begin(kind);
        const int n = std::fabs(s.radius) < 1.f ? 1 : std::clamp(static_cast<int>(s.length / 9.f) + 1, 2, 40);
        for (int i = 0; i <= n; ++i) {
            const auto e = ospl::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n), mid);
            point(e.x, e.y);
        }
        ids.emplace_back(s.id, static_cast<std::uint32_t>(ways.size() - 1));
    }
    const auto object = [&](std::int32_t id, const fs::path& file, const Mat& at, const std::vector<std::string>& texts) {
        const auto key = file.native();
        auto it = worth.find(key);
        if (it == worth.end()) it = worth.emplace(key, worth_reading(file)).first;
        const bool wanted = wanted_.count(id) != 0;
        if (!it->second && !wanted) return;
        Thing t;
        t.at = V3{ox, oy, 0} + origin_of(at), t.at.z = 0;
        const auto* sco = it->second ? osco::load_sco(file) : nullptr;
        if (sco && sco->special == osco::ScoSpecial::Busstop) stops.emplace_back(texts.empty() ? std::string() : texts[0], t.at);
        if (sco && !sco->paths.empty()) {
            t.first = static_cast<std::uint32_t>(ways.size()), t.paths = static_cast<std::uint16_t>(sco->paths.size());
            for (const auto& r : sco->paths) {
                auto mini = osco::sco_path_to_spline_inst(r);
                float len = std::fabs(r.length);
                if (const float rad = std::fabs(r.radius); rad > 0.001f && len <= 360.f && len / rad > 3.2f) len = rad * len * k_deg; // (some files give degrees)
                mini.length = std::max(0.05f, len);
                begin(r.type == 0 ? 0 : r.type == 2 ? 2 : 9);
                const int n = std::fabs(r.radius) < 0.5f ? 1 : std::clamp(static_cast<int>(mini.length / 4.f) + 1, 2, 12);
                for (int i = 0; i <= n; ++i) {
                    const auto e = ospl::evaluate_spline(mini, mini.length * static_cast<float>(i) / static_cast<float>(n));
                    const auto q = move({e.x, e.y, e.z}, at);
                    point(q.x, q.y);
                }
            }
        }
        if (wanted) things.emplace_back(id, t);
    };
    std::unordered_map<std::int32_t, Mat> placed;
    for (const auto& o : d->objects) {
        auto at = object_rotation(o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z);
        set_origin(at, {o.position.x, o.position.y, 0});
        placed[o.id] = at;
        object(o.id, o.sco_path, at, o.strings);
    }
    for (const auto& a : d->attachments) // (its place on its parent matters little from above)
        if (const auto it = placed.find(a.parent_id); it != placed.end()) object(a.child_id, a.sco_path, it->second, a.object_text_lines);

    std::lock_guard lk(mu_);
    const auto p0 = static_cast<std::uint32_t>(pts_.size()), w0 = static_cast<std::uint32_t>(ways_.size());
    pts_.insert(pts_.end(), pts.begin(), pts.end());
    for (auto& w : ways) w.first += p0, ways_.push_back(w);
    for (const auto& [id, w] : ids)
        if (wanted_.count(id)) way_of_[id] = w0 + w;
    for (auto& [id, t] : things) t.first += w0, things_[id] = t;
    stops_.insert(stops_.end(), stops.begin(), stops.end());
}

std::vector<Plan::Trip> Plan::trips() const {
    std::lock_guard lk(mu_);
    std::vector<Trip> v;
    for (const auto& o : list_) {
        const auto& t = tt_.trips[o.trip];
        const int n = o.tours;
        const auto name = [&](const omsi::tt::TripStation& s) {
            if (!s.name.empty()) return s.name;
            for (const auto& b : tt_.busstops)
                if (b.object_id == s.object_id) return b.name;
            return std::string();
        };
        v.push_back({t.line, t.terminus, name(t.stations.front()), name(t.stations.back()), t.name, static_cast<int>(t.stations.size()), n});
    }
    return v;
}
std::vector<Plan::Departure> Plan::departures(int i) const {
    std::lock_guard lk(mu_);
    return i >= 0 && static_cast<std::size_t>(i) < list_.size() ? list_[static_cast<std::size_t>(i)].times : std::vector<Departure>{};
}
std::optional<Route> Plan::route(int i, int departure) const {
    std::lock_guard lk(mu_);
    if (i < 0 || static_cast<std::size_t>(i) >= list_.size()) return std::nullopt;
    const auto& times = list_[static_cast<std::size_t>(i)].times;
    const Departure* leaves = departure >= 0 && static_cast<std::size_t>(departure) < times.size() ? &times[static_cast<std::size_t>(departure)] : nullptr;
    const auto& t = tt_.trips[leaves ? leaves->trip : list_[static_cast<std::size_t>(i)].trip];
    const bool all = percent_ >= 100;
    Route r;
    r.line = t.line, r.terminus = t.terminus, r.trip = t.name;
    // the pieces of its way: its track, else the links between its stations
    std::vector<std::pair<std::int32_t, int>> pieces;
    for (const auto& k : tt_.tracks)
        if (!t.track_name.empty() && low(k.name) == low(t.track_name))
            for (const auto& e : k.entries) pieces.emplace_back(e.id, e.path_index);
    if (pieces.empty())
        for (std::size_t s = 1; s < t.stations.size(); ++s)
            for (const auto& l : tt_.stn_links) {
                if (l.from_id != t.stations[s - 1].object_id || l.to_id != t.stations[s].object_id) continue;
                for (const auto& e : l.entries) pieces.emplace_back(e.id, e.path_index);
                break;
            }
    std::vector<const Way*> ways;
    for (const auto& [id, path] : pieces) {
        if (const auto w = way_of_.find(id); w != way_of_.end()) ways.push_back(&ways_[w->second]);
        else if (const auto o = things_.find(id); o != things_.end()) {
            if (path >= 0 && path < o->second.paths) ways.push_back(&ways_[o->second.first + static_cast<std::uint32_t>(path)]);
        } else if (!all) return std::nullopt;
    }
    for (const auto& s : t.stations) {
        const auto o = things_.find(s.object_id);
        if (o == things_.end()) {
            if (!all) return std::nullopt;
            continue;
        }
        std::string name = s.name;
        for (const auto& b : tt_.busstops)
            if (name.empty() && b.object_id == s.object_id) name = b.name;
        r.stops.push_back({s.object_id, name, o->second.at.x, o->second.at.y, 0, -1, static_cast<int>(&s - t.stations.data())});
    }
    // each piece the way round that goes on from the one before
    const auto gap = [](const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); };
    for (std::size_t k = 0; k < ways.size(); ++k) {
        const V3 *a = &pts_[ways[k]->first], *b = a + ways[k]->count - 1;
        bool back = false;
        if (!r.way.empty()) back = gap(r.way.back(), *b) < gap(r.way.back(), *a);
        else if (k + 1 < ways.size()) {
            const V3 *c = &pts_[ways[k + 1]->first], *d = c + ways[k + 1]->count - 1;
            back = std::min(gap(*a, *c), gap(*a, *d)) < std::min(gap(*b, *c), gap(*b, *d));
        }
        for (int q = 0; q < ways[k]->count; ++q) {
            const V3& p = back ? b[-q] : a[q];
            if (r.way.empty() || gap(r.way.back(), p) > 0.5f) r.way.push_back(p);
        }
    }
    if (r.way.size() < 2) { // (no way written down: straight from stop to stop)
        r.way.clear();
        for (const auto& s : r.stops) r.way.push_back({s.x, s.y, 0});
    }
    if (r.way.size() < 2) return r;
    std::vector<float> at(r.way.size(), 0.f);
    for (std::size_t k = 1; k < at.size(); ++k) at[k] = at[k - 1] + gap(r.way[k - 1], r.way[k]);
    r.length = at.back();
    float from = 0;
    for (auto& s : r.stops) { // the nearest place of the way after the stop before; one a little further on must be clearly nearer
        float best = 1e9f, where = from;
        for (std::size_t k = 1; k < at.size(); ++k) {
            if (at[k] < from) continue;
            const V3 &a = r.way[k - 1], d = r.way[k] - a;
            const float u = std::clamp(((s.x - a.x) * d.x + (s.y - a.y) * d.y) / std::max(0.01f, d.x * d.x + d.y * d.y), 0.f, 1.f), g = std::hypot(a.x + d.x * u - s.x, a.y + d.y * u - s.y);
            if (g + 6.f < best || (g < best && at[k] - where < 60.f)) best = g, where = std::max(from, at[k - 1] + (at[k] - at[k - 1]) * u);
        }
        s.along = from = where;
    }
    if (leaves && r.stops.size() > 1) { // by the way between; where the profile says a time of its own, that one
        const auto p = static_cast<std::size_t>(std::max(0, leaves->profile));
        const auto* prof = t.profiles.empty() ? nullptr : &t.profiles[std::min(p, t.profiles.size() - 1)];
        const float whole = r.stops.back().along - r.stops.front().along, minutes = prof && prof->minutes > 0 ? prof->minutes : whole / 1000.f * 3.f;
        for (auto& s : r.stops) s.due = leaves->at + (whole > 1 ? minutes * (s.along - r.stops.front().along) / whole : 0.f);
        if (prof && r.stops.size() == t.stations.size())
            for (const auto* own : {&prof->man_arr, &prof->man_dep})
                for (const auto& [k, m] : *own)
                    if (k > 0 && static_cast<std::size_t>(k) < r.stops.size()) r.stops[static_cast<std::size_t>(k)].due = leaves->at + m;
    }
    return r;
}
std::string Plan::picture() const {
    std::lock_guard lk(mu_);
    std::string s;
    const auto put = [&](const auto& v) { s.append(reinterpret_cast<const char*>(&v), sizeof v); };
    const auto whole = [&](std::size_t v) { put(static_cast<std::int32_t>(v)); };
    whole(static_cast<std::size_t>(version_)), whole(static_cast<std::size_t>(percent_));
    whole(static_cast<std::size_t>(std::count_if(ways_.begin(), ways_.end(), [](const Way& w) { return w.kind != 9; })));
    for (const auto& w : ways_) {
        if (w.kind == 9) continue;
        whole(static_cast<std::size_t>(w.count) << 4 | w.kind);
        for (std::uint32_t k = w.first; k < w.first + w.count; ++k) put(pts_[k].x), put(pts_[k].y);
    }
    whole(stops_.size());
    for (const auto& [name, p] : stops_) put(p.x), put(p.y), whole(name.size()), s += name;
    return s;
}
} // namespace feditor
