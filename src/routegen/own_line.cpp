// See own_line.hpp.
#include "routegen/own_line.hpp"

#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "omsi/http_client.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/utf8_win32.hpp"
#include "routegen/osm_data.hpp"
#include "ui/i18n.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;
using ui::i18n::tr_lit;

namespace {

constexpr const char* kText = "feditor_linea.txt"; // in the .zip: what the line was drawn with
constexpr std::size_t kMost = 1000;                // points or stops of a way, at most (a file from elsewhere may say anything)

std::string clean(std::string s) { // one line of text
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 32 || c == 127) c = ' ';
    const auto a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
std::string csv_quoted(const std::string& s) {
    std::string o = "\"";
    for (const char c : clean(s)) o += c, o += c == '"' ? "\"" : "";
    return o + "\"";
}
std::string clock_of(int s) {
    char b[32];
    std::snprintf(b, sizeof(b), "%02d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    return b;
}
bool on_earth(double la, double lo) { return std::isfinite(la) && std::isfinite(lo) && std::fabs(la) < 85 && std::fabs(lo) <= 180; }

double metres_of(double la1, double lo1, double la2, double lo2) {
    const double k = 111195.0;
    return std::hypot((la2 - la1) * k, (lo2 - lo1) * k * std::cos((la1 + la2) * 0.00872664626));
}

} // namespace

bool says_y(const std::string& cc) {
    static const std::set<std::string> k = {"AR", "UY", "PY", "CL", "BO", "PE", "EC", "CO", "VE", "ES", "MX", "GT", "SV", "HN", "NI", "CR", "PA", "CU", "DO", "PR", "GQ"};
    return cc.empty() || k.count(cc) > 0;
}

// ---- the streets ----

OwnMap own_map(const OsmData& d, const Frame& fr) {
    OwnMap m;
    m.fr = fr;
    m.streets.reserve(d.ways.size());
    std::unordered_map<std::int64_t, V2d> at;
    at.reserve(d.nodes.size());
    for (const auto& [id, n] : d.nodes) {
        const V2d p = fr.to_plane(n.lat, n.lon);
        at.emplace(id, p);
        if (tag(n.tags, "highway") == "bus_stop") m.poles.emplace_back(p, clean(tag(n.tags, "name")));
    }
    for (const auto& [id, w] : d.ways) {
        if (!drivable(w.tags)) continue;
        OwnStreet s;
        s.way = id;
        s.name = clean(tag(w.tags, "name"));
        std::string h = tag(w.tags, "highway");
        if (h.size() > 5 && h.compare(h.size() - 5, 5, "_link") == 0) h.resize(h.size() - 5);
        s.rank = h == "motorway" || h == "trunk" ? 3 : h == "primary" || h == "secondary" ? 2 : h == "tertiary" ? 1 : 0;
        s.one = one_way_of(w.tags);
        s.lo = {1e18, 1e18}, s.hi = {-1e18, -1e18};
        for (const auto n : w.nodes) {
            const auto p = at.find(n);
            if (p == at.end()) continue;
            s.nodes.push_back(n);
            s.pts.push_back(p->second);
            s.lo = {(std::min)(s.lo.x, p->second.x), (std::min)(s.lo.y, p->second.y)};
            s.hi = {(std::max)(s.hi.x, p->second.x), (std::max)(s.hi.y, p->second.y)};
        }
        if (s.pts.size() >= 2) m.streets.push_back(std::move(s));
    }
    std::sort(m.streets.begin(), m.streets.end(), [](const OwnStreet& a, const OwnStreet& b) { return a.rank != b.rank ? a.rank < b.rank : a.way < b.way; });
    return m;
}

std::string corner_name(const OwnMap& m, V2d p, bool es) {
    constexpr double kFar = 160;
    const auto near_ = [&](const OwnStreet& s, double r) { return p.x > s.lo.x - r && p.x < s.hi.x + r && p.y > s.lo.y - r && p.y < s.hi.y + r; };
    double best = 35;
    const OwnStreet* on = nullptr;
    for (const auto& s : m.streets) {
        if (s.name.empty() || !near_(s, best)) continue;
        for (std::size_t i = 0; i + 1 < s.pts.size(); ++i)
            if (const double d = seg_dist(p, s.pts[i], s.pts[i + 1]); d < best) best = d, on = &s;
    }
    if (!on) return {};
    std::unordered_set<std::int64_t> mine; // (a street is several ways)
    for (const auto& s : m.streets)
        if (s.name == on->name && near_(s, kFar)) mine.insert(s.nodes.begin(), s.nodes.end());
    best = kFar;
    const OwnStreet* over = nullptr;
    for (const auto& s : m.streets) {
        if (s.name.empty() || s.name == on->name || !near_(s, best)) continue;
        for (std::size_t i = 0; i < s.pts.size(); ++i)
            if (const double d = len(s.pts[i] - p); d < best && mine.count(s.nodes[i])) best = d, over = &s;
    }
    return over ? on->name + (es ? " y " : " / ") + over->name : on->name;
}

// ---- the way ----

bool put_on_way(const std::vector<V2d>& shape, V2d p, bool left, double from, OwnDrawn::Stop& out, double& away) {
    double best = 1e18, s = 0;
    away = 1e18;
    for (std::size_t i = 0; i + 1 < shape.size(); ++i) {
        const double l = len(shape[i + 1] - shape[i]);
        if (l > 1e-6 && s + l >= from) {
            double t = 0;
            (void)seg_dist(p, shape[i], shape[i + 1], &t);
            t = (std::max)(t, (from - s) / l);
            const V2d u = (shape[i + 1] - shape[i]) * (1 / l), on = shape[i] + u * (l * t);
            const double d = len(p - on);
            const bool wrong = d > 2 && (cross(u, p - on) > 0) != left; // (it runs there both ways: the one on whose side it was put)
            if (const double q = d + (wrong ? 9 : 0); q < best) {
                best = q, away = d;
                out.at = s + l * t, out.on = on, out.pole = on + right_of(u) * (left ? -4.0 : 4.0);
            }
        }
        s += l;
    }
    return best < 1e17;
}

namespace {
constexpr double kOff = 60; // metres from the way a stop still belongs to it

V2d at_along(const std::vector<V2d>& p, double s, V2d* dir = nullptr) {
    for (std::size_t i = 0; i + 1 < p.size(); ++i) {
        const double l = len(p[i + 1] - p[i]);
        if (l > 1e-6 && (s <= l || i + 2 == p.size())) {
            const V2d u = (p[i + 1] - p[i]) * (1 / l);
            if (dir) *dir = u;
            return p[i] + u * (std::min)(s, l);
        }
        s -= l;
    }
    return p.empty() ? V2d{} : p.back();
}

FarEnds far_ends(const std::pair<double, double>& a, const std::pair<double, double>& b) {
    const auto k = [](double v) { return static_cast<int>(std::lround(v * 1e5)); };
    return {k(a.first), k(a.second), k(b.first), k(b.second)};
}

// The road a coach takes between two far points, from the public OSRM servers. Empty: none, or nobody answered.
std::vector<std::pair<double, double>> far_road(const FarEnds& e) {
    std::vector<std::pair<double, double>> out;
    char q[160];
    std::snprintf(q, sizeof(q), "/route/v1/driving/%.5f,%.5f;%.5f,%.5f?overview=full&geometries=polyline6&steps=false", e[1] * 1e-5, e[0] * 1e-5, e[3] * 1e-5, e[2] * 1e-5);
    for (const char* host : {"https://router.project-osrm.org", "https://routing.openstreetmap.de/routed-car"}) {
        const std::string url = std::string(host) + q;
        const auto r = http::http_get(std::wstring(url.begin(), url.end()), L"User-Agent: Feditor (OMSI map editor)\r\n");
        if (r.status != 200) continue;
        const std::string t(r.body.begin(), r.body.end());
        constexpr std::string_view kKey = "\"geometry\":\"";
        const auto at = t.find(kKey);
        if (at == std::string::npos) continue;
        std::int64_t v[2] = {0, 0}, n = 0;
        int which = 0, shift = 0;
        for (std::size_t i = at + kKey.size(); i < t.size() && t[i] != '"'; ++i) {
            if (t[i] == '\\' && i + 1 < t.size()) ++i;
            const int c = static_cast<unsigned char>(t[i]) - 63;
            if (c < 0 || c > 63 || shift > 40) break;
            n |= static_cast<std::int64_t>(c & 31) << shift, shift += 5;
            if (c & 32) continue;
            v[which] += n & 1 ? ~(n >> 1) : n >> 1;
            n = shift = 0, which ^= 1;
            if (!which && on_earth(v[0] * 1e-6, v[1] * 1e-6)) out.emplace_back(v[0] * 1e-6, v[1] * 1e-6);
        }
        // (it must begin and end where it was asked to: an island is not reached by road)
        if (out.size() > 1 && metres_of(e[0] * 1e-5, e[1] * 1e-5, out.front().first, out.front().second) < 2000 &&
            metres_of(e[2] * 1e-5, e[3] * 1e-5, out.back().first, out.back().second) < 2000)
            return out;
        out.clear();
    }
    return out;
}

OwnDrawn::Way draw_way(StreetRouter& r, const OwnMap& m, const std::vector<std::pair<double, double>>& points, bool loose, const FarRoads* by_road) {
    OwnDrawn::Way w;
    std::vector<V2d> at;
    for (const auto& p : points) at.push_back(m.fr.to_plane(p.first, p.second));
    w.legs = r.through(at, loose);
    if (by_road)
        for (std::size_t i = 0; i < w.legs.size() && i + 1 < points.size(); ++i)
            if (const auto f = by_road->find(far_ends(points[i], points[i + 1])); f != by_road->end() && f->second.size() > 1) {
                w.legs[i].pts.clear(), w.legs[i].ok = true;
                for (const auto& p : f->second) w.legs[i].pts.push_back(m.fr.to_plane(p.first, p.second));
            }
    for (const auto& l : w.legs) {
        if (!l.ok) ++w.broken;
        for (const V2d p : l.pts)
            if (w.shape.empty() || len(p - w.shape.back()) > 0.05) w.shape.push_back(p);
    }
    for (std::size_t i = 0; i + 1 < w.shape.size(); ++i) w.metres += len(w.shape[i + 1] - w.shape[i]);
    return w;
}

// The stops of a way back made out of the way there: each at its own corner, or on the next street. All are placed at once, so
// that one put too far along does not leave out the ones behind it. Where the way back goes by other streets, as many as the
// way there has between those corners.
std::vector<OwnDrawn::Stop> stops_back(const OwnDrawn::Way& there, const OwnDrawn::Way& w, const OwnMap& m, bool left, bool es) {
    constexpr double kNext = 260;
    std::vector<const OwnDrawn::Stop*> of; // as they come on the way back
    for (auto s = there.stops.rbegin(); s != there.stops.rend(); ++s)
        if (!s->off) of.push_back(&*s);
    std::vector<OwnDrawn::Stop> out;
    if (of.size() < 2 || w.shape.size() < 2) return out;
    std::vector<double> gaps;
    for (std::size_t i = 1; i < of.size(); ++i) gaps.push_back(of[i - 1]->at - of[i]->at);
    std::nth_element(gaps.begin(), gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2), gaps.end());
    const double usual = (std::clamp)(gaps[gaps.size() / 2], 80.0, 2000.0), least = (std::min)(usual * 0.5, 200.0);
    struct Spot {
        std::size_t of = 0;
        double at = 0, worth = 0, all = 0;
        int before = -1;
    };
    std::vector<Spot> v;
    const auto pole = [&](double at) {
        OwnDrawn::Stop o;
        V2d u{0, 1};
        o.at = at, o.on = at_along(w.shape, at, &u), o.pole = o.on + right_of(u) * (left ? -4.0 : 4.0);
        return o;
    };
    for (std::size_t i = 0; i < of.size(); ++i) { // where the way comes nearest to it, each time it goes by
        std::vector<Spot> q;
        double s = 0;
        for (std::size_t k = 0; k + 1 < w.shape.size(); ++k) {
            const double l = len(w.shape[k + 1] - w.shape[k]);
            double t = 0;
            const double d = seg_dist(of[i]->on, w.shape[k], w.shape[k + 1], &t);
            q.push_back({i, s + l * t, kNext - d});
            s += l;
        }
        for (std::size_t k = 0; k < q.size(); ++k)
            if (q[k].worth > 0 && (k == 0 || q[k].worth > q[k - 1].worth) && (k + 1 == q.size() || q[k].worth >= q[k + 1].worth)) v.push_back(q[k]);
    }
    int end = -1;
    for (std::size_t i = 0; i < v.size(); ++i) {
        for (std::size_t k = 0; k < i; ++k)
            if (v[k].of < v[i].of && v[k].at + least <= v[i].at && v[k].all > v[i].all) v[i].all = v[k].all, v[i].before = static_cast<int>(k);
        v[i].all += v[i].worth;
        if (end < 0 || v[i].all > v[static_cast<std::size_t>(end)].all) end = static_cast<int>(i);
    }
    std::vector<Spot> on;
    for (int i = end; i >= 0; i = v[static_cast<std::size_t>(i)].before) on.push_back(v[static_cast<std::size_t>(i)]);
    std::reverse(on.begin(), on.end());
    // the ones left out between two of them (or before the first, after the last): evenly along what is there
    const auto fill = [&](double a, double b, std::size_t left_out, bool from_end, bool to_end) {
        const int n = (std::min)(static_cast<int>(left_out), static_cast<int>(std::lround((b - a) / usual)) - (from_end || to_end ? 0 : 1));
        for (int k = 0; k < n; ++k) {
            const double t = from_end && to_end ? (n > 1 ? static_cast<double>(k) / (n - 1) : 0.5) : from_end ? static_cast<double>(k) / n : static_cast<double>(k + 1) / (to_end ? n : n + 1);
            auto o = pole(a + (b - a) * t);
            o.name = corner_name(m, o.on, es);
            out.push_back(std::move(o));
        }
    };
    const double first = (std::min)(5.0, w.metres / 2), last = w.metres - first;
    if (on.empty()) fill(first, last, of.size(), true, true);
    for (std::size_t i = 0; i < on.size(); ++i) {
        if (i == 0) fill(first, on[i].at, on[i].of, true, false);
        else fill(on[i - 1].at, on[i].at, on[i].of - on[i - 1].of - 1, false, false);
        auto o = pole(on[i].at);
        o.name = of[on[i].of]->name;
        if (kNext - on[i].worth > kOff)
            if (auto n = corner_name(m, o.on, es); !n.empty()) o.name = std::move(n);
        out.push_back(std::move(o));
        if (i + 1 == on.size()) fill(on[i].at, last, of.size() - on[i].of - 1, false, true);
    }
    // two at the same corner are one
    for (std::size_t i = 1; i < out.size();)
        if (!out[i].name.empty() && out[i].name == out[i - 1].name && out.size() > 2) out.erase(out.begin() + static_cast<std::ptrdiff_t>(i + 1 == out.size() ? i - 1 : i));
        else ++i;
    return out;
}
} // namespace

OwnDrawn draw_own(const OwnLine& l, StreetRouter& r, const OwnMap& m, const FarRoads* by_road) {
    OwnDrawn d;
    d.fr = m.fr;
    d.left = left_hand_in(l.cc) > 0;
    const bool es = says_y(l.cc);
    for (int k = 0; k < 2; ++k) {
        if (k == 1 && l.back != OwnLine::kDrawn) break;
        auto& w = d.way[k] = draw_way(r, m, l.way[k].points, false, by_road);
        for (std::size_t i = 0; i < l.way[k].stops.size(); ++i) {
            const auto& s = l.way[k].stops[i];
            OwnDrawn::Stop o;
            double away = 0;
            const V2d p = m.fr.to_plane(s.lat, s.lon);
            const bool on = put_on_way(w.shape, p, d.left, 0, o, away);
            o.from = static_cast<int>(i), o.name = s.name;
            if (!on || away > kOff) o.off = true, o.on = o.pole = p, o.at = 1e12;
            w.stops.push_back(std::move(o));
        }
        std::stable_sort(w.stops.begin(), w.stops.end(), [](const auto& a, const auto& b) { return a.at < b.at; });
    }
    if (l.back != OwnLine::kMade || d.way[0].shape.size() < 2) return d;
    auto pts = l.way[0].points;
    std::reverse(pts.begin(), pts.end());
    auto& w = d.way[1] = draw_way(r, m, pts, true, by_road);
    w.stops = stops_back(d.way[0], w, m, d.left, es);
    return d;
}

namespace {
OwnStop stop_at(const OwnMap& m, V2d on, V2d pole, bool es) {
    OwnStop s;
    m.fr.to_latlon(pole, s.lat, s.lon);
    s.name = corner_name(m, on, es);
    return s;
}
} // namespace

std::vector<OwnStop> stops_every(const OwnDrawn::Way& w, const OwnMap& m, bool left, bool es, double metres) {
    std::vector<OwnStop> v;
    if (w.shape.size() < 2 || w.metres < 30) return v;
    const int n = (std::clamp)(static_cast<int>(std::lround(w.metres / (std::max)(50.0, metres))), 1, static_cast<int>(kMost) - 1);
    for (int i = 0; i <= n; ++i) {
        V2d u{0, 1};
        const V2d on = at_along(w.shape, (std::clamp)(w.metres * i / n, 5.0, w.metres - 5.0), &u);
        v.push_back(stop_at(m, on, on + right_of(u) * (left ? -4.0 : 4.0), es));
    }
    return v;
}

std::vector<OwnStop> stops_known(const OwnDrawn::Way& w, const OwnMap& m, bool left, bool es) {
    struct Got {
        double at = 0;
        OwnStop s;
    };
    std::vector<Got> v;
    if (w.shape.size() < 2) return {};
    V2d lo{1e18, 1e18}, hi{-1e18, -1e18};
    for (const V2d p : w.shape) lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y)};
    for (const auto& [p, name] : m.poles) {
        if (p.x < lo.x - 20 || p.y < lo.y - 20 || p.x > hi.x + 20 || p.y > hi.y + 20) continue;
        OwnDrawn::Stop o;
        double away = 0;
        if (!put_on_way(w.shape, p, left, 0, o, away) || away > 16) continue;
        if (away > 2 && len(p - o.pole) > len(p - (o.on + (o.on - o.pole)))) continue; // (across the street: the other way's)
        Got g{o.at, stop_at(m, o.on, o.pole, es)};
        if (!name.empty()) g.s.name = name, g.s.named = true;
        v.push_back(std::move(g));
    }
    std::sort(v.begin(), v.end(), [](const Got& a, const Got& b) { return a.at < b.at; });
    std::vector<OwnStop> out;
    double last = -1e9;
    for (auto& g : v)
        if (g.at - last > 60 && out.size() < kMost) last = g.at, out.push_back(std::move(g.s)); // (several poles of one stop)
    return out;
}

// ---- its file ----

fs::path own_lines_dir(const fs::path& omsi_root) { return omsi_root / ".feditor" / "lineas_propias"; }

std::string new_own_id() {
    std::random_device r;
    char b[24];
    std::snprintf(b, sizeof(b), "%08x%04x", static_cast<unsigned>(r()), static_cast<unsigned>(r() & 0xFFFFu));
    return b;
}

std::vector<int> hours_of(const std::string& t, std::string* bad) {
    std::vector<int> v;
    if (bad) bad->clear();
    std::string w;
    const auto end = [&] {
        if (w.empty()) return;
        int h = 0, m = 0, dig = 0, part = 0;
        bool ok = true;
        for (const char c : w) {
            if (c >= '0' && c <= '9') {
                (part ? m : h) = (part ? m : h) * 10 + (c - '0');
                if (++dig > 2) ok = false;
            } else if ((c == ':' || c == '.') && !part && dig) part = 1, dig = 0;
            else ok = false;
            if (!ok) break;
        }
        ok = ok && part && dig == 2 && h < 30 && m < 60; // (past midnight: 24:30)
        if (ok) v.push_back(h * 3600 + m * 60);
        else if (bad && bad->empty()) *bad = w;
        w.clear();
    };
    for (const char c : t)
        if (c == ' ' || c == ',' || c == ';' || c == '\n' || c == '\r' || c == '\t') end();
        else w += c;
    end();
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    if (v.size() > kMost) v.resize(kMost);
    return v;
}

std::string own_text(const OwnLine& l) {
    std::ostringstream f;
    char b[96];
    f << "feditor-linea 1\n";
    f << "id " << l.id << "\nref " << clean(l.ref) << "\nname " << clean(l.name) << "\nop " << clean(l.op) << "\nplace " << clean(l.place) << "\ncc " << clean(l.cc) << "\n";
    f << "back " << l.back << "\nspeed " << l.speed << "\nhours " << (l.by_hours ? 1 : 0) << "\n";
    f << "every " << l.every[0] << ' ' << l.every[1] << ' ' << l.every[2] << "\nfrom " << l.first << ' ' << l.last << "\n";
    for (int k = 0; k < 2; ++k) {
        f << "way " << k << "\n";
        if (!clean(l.way[k].times).empty()) f << "times " << clean(l.way[k].times) << "\n";
        for (const auto& p : l.way[k].points) std::snprintf(b, sizeof(b), "p %.7f %.7f\n", p.first, p.second), f << b;
        for (const auto& s : l.way[k].stops) std::snprintf(b, sizeof(b), "s %.7f %.7f %d ", s.lat, s.lon, s.named ? 1 : 0), f << b << clean(s.name) << "\n";
    }
    return f.str();
}

bool read_own_text(const std::string& t, OwnLine& l) {
    std::istringstream f(t);
    std::string row;
    if (!std::getline(f, row) || row.rfind("feditor-linea ", 0) != 0) return false;
    OwnLine o;
    int k = 0;
    while (std::getline(f, row)) {
        if (!row.empty() && row.back() == '\r') row.pop_back();
        const auto c = row.find(' ');
        const std::string what = row.substr(0, c), v = c == std::string::npos ? std::string() : clean(row.substr(c + 1));
        const char* p = v.c_str();
        char* e = nullptr;
        const auto whole = [&](int lo, int hi) {
            const long n = std::strtol(p, &e, 10);
            p = e;
            return static_cast<int>((std::clamp)(n, static_cast<long>(lo), static_cast<long>(hi)));
        };
        if (what == "id") o.id = v;
        else if (what == "ref") o.ref = v;
        else if (what == "name") o.name = v;
        else if (what == "op") o.op = v;
        else if (what == "place") o.place = v;
        else if (what == "cc") o.cc = v;
        else if (what == "back") o.back = whole(0, 2);
        else if (what == "speed") o.speed = whole(5, 100);
        else if (what == "hours") o.by_hours = whole(0, 1) > 0;
        else if (what == "every") {
            for (int& n : o.every) n = whole(0, 240);
        } else if (what == "from") o.first = whole(0, 28), o.last = whole(0, 29);
        else if (what == "way") k = whole(0, 1);
        else if (what == "times") o.way[k].times = v;
        else if (what == "p" || what == "s") {
            const double la = std::strtod(p, &e);
            const double lo = std::strtod(p = e, &e);
            p = e;
            if (!on_earth(la, lo)) continue;
            if (what == "p") {
                if (o.way[k].points.size() < kMost) o.way[k].points.emplace_back(la, lo);
            } else if (o.way[k].stops.size() < kMost) {
                const bool named = whole(0, 1) > 0;
                o.way[k].stops.push_back({la, lo, clean(p), named});
            }
        }
    }
    // (its name goes into other files: only what new_own_id() writes)
    if (o.id.empty() || o.id.size() > 24 || !std::all_of(o.id.begin(), o.id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); })) o.id = new_own_id();
    l = std::move(o);
    return true;
}

std::vector<std::pair<std::string, std::string>> own_tables(const OwnLine& l, const OwnDrawn& d) {
    std::string stops = "stop_id,stop_name,stop_lat,stop_lon\n", trips = "route_id,service_id,trip_id,trip_headsign,direction_id,shape_id\n",
                times = "trip_id,arrival_time,departure_time,stop_id,stop_sequence\n", shapes = "shape_id,shape_pt_lat,shape_pt_lon,shape_pt_sequence\n";
    const std::string route = "own-" + l.id;
    char b[160];
    const auto place = [&](V2d p) {
        double la = 0, lo = 0;
        d.fr.to_latlon(p, la, lo);
        std::snprintf(b, sizeof(b), "%.7f,%.7f", la, lo);
        return std::string(b);
    };
    for (int k = 0; k < 2; ++k) {
        const auto& w = d.way[k];
        if (w.shape.size() < 2) continue;
        const std::string way = route + "-" + std::to_string(k);
        for (std::size_t i = 0; i < w.shape.size(); ++i) shapes += way + "," + place(w.shape[i]) + "," + std::to_string(i + 1) + "\n";
        struct Halt {
            std::string id;
            int at = 0;
        };
        std::vector<Halt> v;
        std::string to;
        const double pace = (std::max)(5, l.speed) / 3.6;
        double from = 0;
        for (const auto& s : w.stops) {
            if (s.off) continue;
            if (v.empty()) from = s.at;
            const int at = (std::max)(v.empty() ? 0 : v.back().at + 5, static_cast<int>(std::lround((s.at - from) / pace)));
            v.push_back({way + "-" + std::to_string(v.size() + 1), at});
            to = s.name;
            stops += v.back().id + "," + csv_quoted(s.name.empty() ? l.ref + " " + std::to_string(v.size()) : s.name) + "," + place(s.pole) + "\n";
        }
        if (v.size() < 2) continue;
        // its departures; the first one is the trip the line is known by
        std::vector<std::pair<std::string, int>> go;
        if (l.by_hours) {
            for (const int t : hours_of(l.way[k].times)) go.emplace_back("todos", t);
        } else {
            const char* const kDays[3] = {"habiles", "sabados", "domingos"};
            for (int q = 0; q < 3; ++q)
                if (l.every[q] > 0)
                    for (int t = l.first * 3600; t <= (std::max)(l.first, l.last) * 3600; t += l.every[q] * 60) go.emplace_back(kDays[q], t);
        }
        if (go.empty()) go.emplace_back("nunca", 8 * 3600);
        for (std::size_t n = 0; n < go.size(); ++n) {
            const std::string trip = n ? way + "-v" + std::to_string(n) : way;
            trips += route + "," + go[n].first + "," + trip + "," + csv_quoted(to) + "," + std::to_string(k) + "," + way + "\n";
            for (std::size_t i = 0; i < v.size(); ++i) {
                const std::string t = clock_of(go[n].second + v[i].at);
                times += trip + "," + t + "," + t + "," + v[i].id + "," + std::to_string(i + 1) + "\n";
            }
        }
    }
    return {{kText, own_text(l)},
            {"agency.txt", "agency_id,agency_name,agency_url,agency_timezone\npropia," + csv_quoted(l.op.empty() ? "Feditor" : l.op) + ",https://www.openstreetmap.org/copyright,UTC\n"},
            {"routes.txt", "route_id,agency_id,route_short_name,route_long_name,route_type\n" + route + ",propia," + csv_quoted(l.ref) + "," + csv_quoted(l.name) + ",3\n"},
            {"stops.txt", std::move(stops)},
            {"trips.txt", std::move(trips)},
            {"stop_times.txt", std::move(times)},
            {"shapes.txt", std::move(shapes)},
            {"calendar.txt", "service_id,monday,tuesday,wednesday,thursday,friday,saturday,sunday,start_date,end_date\n"
                             "todos,1,1,1,1,1,1,1,20200101,20491231\nhabiles,1,1,1,1,1,0,0,20200101,20491231\nsabados,0,0,0,0,0,1,0,20200101,20491231\n"
                             "domingos,0,0,0,0,0,0,1,20200101,20491231\nnunca,0,0,0,0,0,0,0,20200101,20491231\n"},
            {"feed_info.txt", "feed_publisher_name,feed_publisher_url,feed_lang\n" + csv_quoted("Feditor: hecha a mano, no oficial. Calles: (c) OpenStreetMap contributors (ODbL)") +
                                  ",https://www.openstreetmap.org/copyright,es\n"}};
}

namespace {
FILE* open_file(const fs::path& p, bool write) {
#ifdef _WIN32
    FILE* f = nullptr;
    _wfopen_s(&f, p.c_str(), write ? L"wb" : L"rb");
    return f;
#else
    return std::fopen(omsi::path_utf8(p).c_str(), write ? "wb" : "rb");
#endif
}
} // namespace

bool write_own(const fs::path& zip, const OwnLine& l, const OwnDrawn& d, std::string& err) {
    std::error_code ec;
    fs::create_directories(zip.parent_path(), ec);
    fs::path part = zip;
    part += L".part"; // (the one there stays whole until the new one is)
    bool ok = false;
    if (FILE* f = open_file(part, true)) {
        mz_zip_archive z{};
        if (mz_zip_writer_init_cfile(&z, f, 0)) {
            ok = true;
            for (const auto& [name, text] : own_tables(l, d)) ok = ok && mz_zip_writer_add_mem(&z, name.c_str(), text.data(), text.size(), 6);
            ok = ok && mz_zip_writer_finalize_archive(&z);
            mz_zip_writer_end(&z);
        }
        ok = std::fclose(f) == 0 && ok;
    }
    if (ok) fs::rename(part, zip, ec), ok = !ec;
    if (!ok) {
        fs::remove(part, ec);
        err = std::string(tr_lit("No se pudo guardar el archivo: ")) + path_utf8(zip);
    }
    return ok;
}

bool read_own(const fs::path& zip, OwnLine& l, std::string& err) {
    err = tr_lit("Ese archivo no es una línea armada en Feditor.");
    FILE* f = open_file(zip, false);
    if (!f) return false;
    bool ok = false;
    mz_zip_archive z{};
    if (mz_zip_reader_init_cfile(&z, f, 0, 0)) {
        const int i = mz_zip_reader_locate_file(&z, kText, nullptr, 0);
        mz_zip_archive_file_stat st{};
        if (i >= 0 && mz_zip_reader_file_stat(&z, static_cast<mz_uint>(i), &st) && st.m_uncomp_size > 0 && st.m_uncomp_size < (4u << 20)) {
            std::string t(static_cast<std::size_t>(st.m_uncomp_size), '\0');
            ok = mz_zip_reader_extract_to_mem(&z, static_cast<mz_uint>(i), t.data(), t.size(), 0) && read_own_text(t, l);
        }
        mz_zip_reader_end(&z);
    }
    std::fclose(f);
    if (ok) err.clear();
    return ok;
}

std::vector<LineVariant> own_variants(const fs::path& zip, const OwnLine& l, const OwnDrawn& d) {
    std::vector<LineVariant> out;
    for (int k = 0; k < 2; ++k) {
        const auto& w = d.way[k];
        LineVariant v;
        const OwnDrawn::Stop* first = nullptr;
        for (const auto& s : w.stops) {
            if (s.off) continue;
            if (!first) first = &s;
            ++v.stops;
            v.to = s.name;
        }
        if (w.shape.size() < 2 || v.stops < 2) continue;
        v.ref = clean(l.ref), v.name = clean(l.name), v.op = clean(l.op), v.place = l.place, v.cc = l.cc;
        v.from = first->name;
        v.km = w.metres / 1000;
        v.gtfs_zip = zip, v.gtfs_shape = "own-" + l.id + "-" + std::to_string(k);
        d.fr.to_latlon(w.shape[w.shape.size() / 2], v.lat, v.lon);
        out.push_back(std::move(v));
    }
    return out;
}

// ---- the job ----

namespace {
using Cell = std::pair<int, int>; // lat, lon
constexpr double kLat = 0.02, kLon = 0.025;
Cell cell_of(double la, double lo) { return {static_cast<int>(std::floor(la / kLat)), static_cast<int>(std::floor(lo / kLon))}; }

void cells_round(double la, double lo, double r, std::set<Cell>& out) {
    const double a = r / 111195.0, b = a / (std::max)(0.1, std::cos(la * 0.0174532925));
    const Cell x = cell_of(la - a, lo - b), y = cell_of(la + a, lo + b);
    for (int i = x.first; i <= y.first; ++i)
        for (int k = x.second; k <= y.second; ++k) out.insert({i, k});
}

std::set<Cell> cells_along(const OwnLine& l) {
    std::set<Cell> out;
    for (int k = 0; k < (l.back == OwnLine::kDrawn ? 2 : 1); ++k) {
        const auto& p = l.way[k].points;
        for (std::size_t i = 0; i < p.size(); ++i) {
            cells_round(p[i].first, p[i].second, 400, out);
            if (!i) continue;
            const double gap = metres_of(p[i - 1].first, p[i - 1].second, p[i].first, p[i].second);
            if (gap > kFarLeg) continue; // (its road may go anywhere: far_road)
            const double r = (std::clamp)(gap * 0.2, 400.0, 2000.0); // (how far round the road between them may go)
            const int n = static_cast<int>(gap / 500) + 1;
            for (int q = 1; q < n; ++q) {
                const double t = static_cast<double>(q) / n;
                cells_round(p[i - 1].first + (p[i].first - p[i - 1].first) * t, p[i - 1].second + (p[i].second - p[i - 1].second) * t, r, out);
            }
        }
    }
    return out;
}

std::set<FarEnds> far_legs(const OwnLine& l) {
    std::set<FarEnds> out;
    for (int k = 0; k < 2; ++k) {
        auto p = l.way[k].points;
        if (k == 1 && l.back == OwnLine::kNone) break;
        if (k == 1 && l.back == OwnLine::kMade) p.assign(l.way[0].points.rbegin(), l.way[0].points.rend());
        for (std::size_t i = 1; i < p.size(); ++i)
            if (metres_of(p[i - 1].first, p[i - 1].second, p[i].first, p[i].second) > kFarLeg) out.insert(far_ends(p[i - 1], p[i]));
    }
    return out;
}

std::string question(const std::vector<Cell>& v) {
    std::string ways, poles;
    char b[96];
    for (const auto& c : v) {
        std::snprintf(b, sizeof(b), "(%.3f,%.3f,%.3f,%.3f);", c.first * kLat, c.second * kLon, (c.first + 1) * kLat, (c.second + 1) * kLon);
        ways += std::string("way[highway~\"^(motorway|motorway_link|trunk|trunk_link|primary|primary_link|secondary|secondary_link|tertiary|tertiary_link|"
                            "unclassified|residential|living_street|service|busway|road|bus_guideway)$\"][service!~\"^(parking_aisle|driveway|drive-through|emergency_access)$\"]") + b;
        poles += std::string("node[highway=bus_stop]") + b;
    }
    return "[out:json][timeout:60];(" + ways + ")->.w;.w out body;node(w.w);out skel qt;rel(bw.w)[type=restriction];out body;(" + poles + ");out body;";
}
} // namespace

struct OwnLineJob::Impl {
    std::mutex mu;
    std::condition_variable cv;
    bool stop = false;
    int epoch = 0; // open() begins another
    Frame fr;
    std::set<Cell> have, failed, for_line, for_view;
    std::set<FarEnds> far_want, far_failed;
    FarRoads far_got; // (kept from one line to the next)
    bool fetching = false;
    std::string error;
    std::shared_mutex data_mu; // of what `data` points to
    std::shared_ptr<OsmData> data = std::make_shared<OsmData>();
    int version = 0, routed = -1; // of the streets; the ones `drawn` was made with
    std::shared_ptr<const OwnMap> map;
    std::shared_ptr<const OwnDrawn> drawn;
    OwnLine line;
    std::uint64_t asked = 0, done = 0;

    // one batch of streets after another: the line's first, then the ones in sight
    void fetch() {
        std::unique_lock<std::mutex> lk(mu);
        while (!stop) {
            const auto leg = std::find_if(far_want.begin(), far_want.end(), [&](const FarEnds& e) { return !far_got.count(e) && !far_failed.count(e); });
            if (leg != far_want.end()) {
                const FarEnds e = *leg;
                const int of = epoch;
                fetching = true;
                lk.unlock();
                std::vector<std::pair<double, double>> v;
                try {
                    v = far_road(e);
                } catch (...) {
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1000)); // (what those servers ask: one question a second)
                lk.lock();
                if (!v.empty()) far_got[e] = std::move(v);
                else if (of == epoch) far_failed.insert(e), error = tr_lit("No se pudo averiguar por qué ruta se va entre dos puntos lejanos: probá de nuevo en un rato o marcá puntos en el medio.");
                routed = -1;
                cv.notify_all();
                continue;
            }
            std::vector<Cell> go;
            for (const auto* from : {&for_line, &for_view})
                for (const auto& c : *from)
                    if (go.size() < 4 && !have.count(c) && !failed.count(c) && std::find(go.begin(), go.end(), c) == go.end()) go.push_back(c);
            fetching = !go.empty();
            if (go.empty()) {
                cv.wait(lk);
                continue;
            }
            std::sort(go.begin(), go.end());
            const int of = epoch;
            const auto d = data;
            const Frame plane = fr;
            lk.unlock();
            std::string err;
            auto fresh = std::make_unique<OsmData>();
            std::shared_ptr<const OwnMap> m;
            bool ok = false;
            try {
                const auto t = overpass_quick(question(go), err);
                ok = !t.empty() && parse_osm_json(t, *fresh);
                if (!ok && err.empty()) err = tr_lit("Respuesta ilegible de OpenStreetMap");
                if (ok) {
                    {
                        std::unique_lock<std::shared_mutex> w(data_mu);
                        d->nodes.merge(fresh->nodes);
                        d->ways.merge(fresh->ways);
                        d->rels.merge(fresh->rels);
                        for (auto& [id, n] : fresh->nodes) // (there already: with its tags now)
                            if (!n.tags.empty()) d->nodes[id].tags = std::move(n.tags);
                    }
                    m = std::make_shared<const OwnMap>(own_map(*d, plane)); // (only this thread writes them)
                }
            } catch (...) {
                ok = false;
                if (err.empty()) err = tr_lit("Respuesta ilegible de OpenStreetMap");
            }
            lk.lock();
            if (of != epoch) continue;
            if (ok) have.insert(go.begin(), go.end()), map = m, ++version;
            else failed.insert(go.begin(), go.end()), error = err;
            cv.notify_all();
        }
    }

    void route() {
        std::unique_ptr<StreetRouter> r;
        int r_version = -1, r_epoch = -1;
        std::unique_lock<std::mutex> lk(mu);
        while (!stop) {
            if (!map || (asked == done && version == routed)) {
                cv.wait(lk);
                continue;
            }
            const OwnLine l = line;
            const auto no = asked;
            const int ver = version, of = epoch;
            const auto d = data;
            const auto m = map;
            const auto need = cells_along(l);
            for_line = need;
            bool waiting = false;
            for (const auto& c : need) waiting |= !have.count(c) && !failed.count(c);
            far_want = far_legs(l);
            FarRoads roads;
            for (const auto& e : far_want)
                if (const auto f = far_got.find(e); f != far_got.end()) roads.insert(*f);
                else waiting |= !far_failed.count(e);
            cv.notify_all(); // (the other thread: what the line needs)
            lk.unlock();
            std::shared_ptr<OwnDrawn> o;
            try {
                if (!r || r_version != ver || r_epoch != of) {
                    r.reset();
                    std::shared_lock<std::shared_mutex> rd(data_mu);
                    r = std::make_unique<StreetRouter>(*d, m->fr);
                    r_version = ver, r_epoch = of;
                }
                o = std::make_shared<OwnDrawn>(draw_own(l, *r, *m, &roads));
                o->waiting = waiting, o->no = no;
            } catch (...) {
            }
            lk.lock();
            if (of != epoch) continue;
            done = no;
            bool more = false; // (a road that came while this was drawn)
            for (const auto& e : far_want) more |= far_got.count(e) && !roads.count(e);
            routed = more ? -1 : ver;
            if (o) drawn = o;
        }
    }
};

OwnLineJob::OwnLineJob() : p_(std::make_shared<Impl>()) {
    // (an answer under way may take a minute: they end by themselves)
    std::thread([p = p_] { p->fetch(); }).detach();
    std::thread([p = p_] { p->route(); }).detach();
}
OwnLineJob::~OwnLineJob() {
    std::lock_guard<std::mutex> lk(p_->mu);
    p_->stop = true;
    p_->cv.notify_all();
}

void OwnLineJob::open(double lat, double lon) {
    auto m = std::make_shared<OwnMap>();
    m->fr.set_origin(lat, lon);
    std::lock_guard<std::mutex> lk(p_->mu);
    auto& s = *p_;
    ++s.epoch;
    s.fr = m->fr;
    s.data = std::make_shared<OsmData>();
    s.have.clear(), s.failed.clear(), s.for_line.clear(), s.for_view.clear();
    s.far_want.clear(), s.far_failed.clear();
    s.error.clear();
    s.map = std::move(m);
    s.drawn.reset();
    s.line = {};
    s.version = 0, s.routed = -1;
    s.done = s.asked;
    s.cv.notify_all();
}

bool OwnLineJob::look(double s, double w, double n, double e) {
    std::set<Cell> v;
    if (s < n && w < e) {
        const Cell a = cell_of(s, w), b = cell_of(n, e);
        if ((b.first - a.first + 1) * (b.second - a.second + 1) <= 16)
            for (int i = a.first; i <= b.first; ++i)
                for (int k = a.second; k <= b.second; ++k) v.insert({i, k});
    }
    const bool any = !v.empty();
    std::lock_guard<std::mutex> lk(p_->mu);
    if (v == p_->for_view) return any;
    p_->for_view = std::move(v);
    p_->cv.notify_all();
    return any;
}

std::uint64_t OwnLineJob::set(const OwnLine& l) {
    std::lock_guard<std::mutex> lk(p_->mu);
    p_->line = l;
    p_->cv.notify_all();
    return ++p_->asked;
}

void OwnLineJob::retry() {
    std::lock_guard<std::mutex> lk(p_->mu);
    p_->failed.clear(), p_->far_failed.clear();
    p_->error.clear();
    p_->routed = -1; // (the line waits for them again)
    p_->cv.notify_all();
}

std::shared_ptr<const OwnMap> OwnLineJob::map() const {
    std::lock_guard<std::mutex> lk(p_->mu);
    return p_->map;
}
std::shared_ptr<const OwnDrawn> OwnLineJob::drawn() const {
    std::lock_guard<std::mutex> lk(p_->mu);
    return p_->drawn;
}
bool OwnLineJob::settled() const {
    std::lock_guard<std::mutex> lk(p_->mu);
    return p_->asked == p_->done && p_->version == p_->routed && p_->drawn && !p_->drawn->waiting;
}
bool OwnLineJob::fetching() const {
    std::lock_guard<std::mutex> lk(p_->mu);
    return p_->fetching;
}
std::string OwnLineJob::error() const {
    std::lock_guard<std::mutex> lk(p_->mu);
    return p_->error;
}

} // namespace omsi::routegen
