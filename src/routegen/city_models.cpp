// See city_models.hpp.
#include "routegen/city_models.hpp"

#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string_view>
#include <thread>
#include <unordered_map>

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "routegen/json_lite.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

constexpr double kPi_ = 3.14159265358979323846, kRad = kPi_ / 180;
constexpr const wchar_t* kUa = L"User-Agent: Feditor (OMSI map editor)\r\n";
using Clock = std::chrono::steady_clock;

// ---- the systems of coordinates ----

struct Grid { // how a file's numbers are to be read
    enum { none, lat_lon, lon_lat, mercator, dutch, swiss } how = none;
    double lon0 = 0, k = 1, fe = 0, fn = 0; // (transverse Mercator on GRS80, which is WGS84's to the millimetre)
};
constexpr double kA = 6378137.0, kE2 = 0.00669438002290;

void to_mercator(const Grid& g, double lat, double lon, double& e, double& n) {
    const double p = lat * kRad, s = std::sin(p), c = std::cos(p), t = std::tan(p) * std::tan(p), ep = kE2 / (1 - kE2), cc = ep * c * c;
    const double v = kA / std::sqrt(1 - kE2 * s * s), a = (lon - g.lon0) * kRad * c, e4 = kE2 * kE2, e6 = e4 * kE2;
    const double m = kA * ((1 - kE2 / 4 - 3 * e4 / 64 - 5 * e6 / 256) * p - (3 * kE2 / 8 + 3 * e4 / 32 + 45 * e6 / 1024) * std::sin(2 * p) +
                           (15 * e4 / 256 + 45 * e6 / 1024) * std::sin(4 * p) - 35 * e6 / 3072 * std::sin(6 * p));
    e = g.fe + g.k * v * (a + (1 - t + cc) * a * a * a / 6 + (5 - 18 * t + t * t + 72 * cc - 58 * ep) * std::pow(a, 5) / 120);
    n = g.fn + g.k * (m + v * std::tan(p) * (a * a / 2 + (5 - t + 9 * cc + 4 * cc * cc) * std::pow(a, 4) / 24 + (61 - 58 * t + t * t + 600 * cc - 330 * ep) * std::pow(a, 6) / 720));
}
LatLon from_mercator(const Grid& g, double e, double n) {
    const double ep = kE2 / (1 - kE2), e4 = kE2 * kE2, e6 = e4 * kE2, q = std::sqrt(1 - kE2), e1 = (1 - q) / (1 + q);
    const double mu = (n - g.fn) / g.k / (kA * (1 - kE2 / 4 - 3 * e4 / 64 - 5 * e6 / 256));
    const double p = mu + (3 * e1 / 2 - 27 * e1 * e1 * e1 / 32) * std::sin(2 * mu) + (21 * e1 * e1 / 16 - 55 * std::pow(e1, 4) / 32) * std::sin(4 * mu) + 151 * e1 * e1 * e1 / 96 * std::sin(6 * mu);
    const double s = std::sin(p), c = std::cos(p), t = std::tan(p) * std::tan(p), cc = ep * c * c, w = 1 - kE2 * s * s;
    const double v = kA / std::sqrt(w), r = kA * (1 - kE2) / std::pow(w, 1.5), d = (e - g.fe) / (v * g.k);
    const double lat = p - v * std::tan(p) / r * (d * d / 2 - (5 + 3 * t + 10 * cc - 4 * cc * cc - 9 * ep) * std::pow(d, 4) / 24 + (61 + 90 * t + 298 * cc + 45 * t * t - 252 * ep - 3 * cc * cc) * std::pow(d, 6) / 720);
    const double lon = (d - (1 + 2 * t + cc) * d * d * d / 6 + (5 - 2 * cc + 28 * t - 3 * cc * cc + 8 * ep + 24 * t * t) * std::pow(d, 5) / 120) / c;
    return {lat / kRad, g.lon0 + lon / kRad};
}
Grid utm(int zone, bool south = false) { return {Grid::mercator, zone * 6.0 - 183, 0.9996, 500000, south ? 10000000.0 : 0.0}; }

// (the approximations the two countries' surveys give themselves: good to a quarter of a metre and to one)
LatLon from_dutch(double x, double y) {
    const double a = (x - 155000) * 1e-5, b = (y - 463000) * 1e-5;
    const double la = 3235.65389 * b - 32.58297 * a * a - 0.2475 * b * b - 0.84978 * a * a * b - 0.0655 * b * b * b - 0.01709 * a * a * b * b - 0.00738 * a + 0.0053 * a * a * a * a - 0.00039 * a * a * b * b * b +
                      0.00033 * a * a * a * a * b - 0.00012 * a * b;
    const double lo = 5260.52916 * a + 105.94684 * a * b + 2.45656 * a * b * b - 0.81885 * a * a * a + 0.05594 * a * b * b * b - 0.05607 * a * a * a * b + 0.01199 * b - 0.00256 * a * a * a * b * b +
                      0.00128 * a * b * b * b * b + 0.00022 * b * b - 0.00022 * a * a + 0.00026 * a * a * a * a * a;
    return {52.15517440 + la / 3600, 5.38720621 + lo / 3600};
}
LatLon from_swiss(double x, double y) {
    const double a = ((x > 2e6 ? x - 2e6 : x) - 600000) / 1e6, b = ((y > 1e6 ? y - 1e6 : y) - 200000) / 1e6;
    const double lo = 2.6779094 + 4.728982 * a + 0.791484 * a * b + 0.1306 * a * b * b - 0.0436 * a * a * a;
    const double la = 16.9023892 + 3.238272 * b - 0.270978 * a * a - 0.002528 * b * b - 0.0447 * a * a * b - 0.0140 * b * b * b;
    return {la * 100 / 36, lo * 100 / 36};
}
LatLon place_of(const Grid& g, double x, double y) {
    switch (g.how) {
    case Grid::lat_lon: return {x, y};
    case Grid::lon_lat: return {y, x};
    case Grid::dutch: return from_dutch(x, y);
    case Grid::swiss: return from_swiss(x, y);
    default:
        if (g.k == 0.9996) {
            if (x > 1.2e6 && y < 1e6 && g.fn == 0) std::swap(x, y);       // (north first)
            if (x > 1e6) x = std::fmod(x, 1e6);                           // (the zone's number before the east)
        } else if (g.lon0 == 19 && x < 0 + 9e5 && y > 9e5) std::swap(x, y);
        return from_mercator(g, x, y);
    }
}
// Out of an srsName: "urn:ogc:def:crs:EPSG::25832", ".../EPSG/0/6697", "urn:adv:crs:ETRS89_UTM32*DE_DHHN2016_NH", "...CRS84h".
Grid grid_of(std::string_view s) {
    if (s.find("CRS84") != s.npos) return {Grid::lon_lat};
    if (const auto at = s.find("UTM"); at != s.npos && at + 3 < s.size()) {
        const int z = std::atoi(std::string(s.substr(at + 3, 2)).c_str());
        if (z >= 1 && z <= 60) return utm(z);
    }
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] < '0' || s[i] > '9') { ++i; continue; }
        std::size_t j = i;
        int v = 0;
        while (j < s.size() && s[j] >= '0' && s[j] <= '9' && j - i < 6) v = v * 10 + (s[j++] - '0');
        i = j;
        if (v == 4326 || v == 4979 || v == 4258 || v == 4937 || v == 6697 || v == 6668 || v == 6667 || v == 4269) return {Grid::lat_lon};
        if (v >= 25828 && v <= 25838) return utm(v - 25800);
        if (v >= 32601 && v <= 32660) return utm(v - 32600);
        if (v >= 32701 && v <= 32760) return utm(v - 32700, true);
        if (v >= 26901 && v <= 26923) return utm(v - 26900);
        if (v == 5554 || v == 5555 || v == 5556) return utm(v - 5523); // (with heights: zones 31 to 33)
        if (v == 4647) return utm(32);
        if (v == 5650) return utm(33);
        if (v >= 28348 && v <= 28358) return utm(v - 28300, true);
        if (v >= 7846 && v <= 7859) return utm(v - 7800, true);
        if (v == 28992 || v == 7415) return {Grid::dutch};
        if (v == 2056 || v == 21781) return {Grid::swiss};
        if (v == 2180) return {Grid::mercator, 19, 0.9993, 500000, -5300000};
        if (v == 3067) return utm(35);
        if (v >= 3873 && v <= 3885) return {Grid::mercator, v - 3854.0, 1, (v - 3854) * 1e6 + 500000, 0}; // Finland's cities
        if (v == 3006) return {Grid::mercator, 15, 0.9996, 500000, 0};
        if (v == 2169) return {}; // (Luxembourg: its datum lies too far off)
    }
    return {};
}

std::uint64_t number_of(std::string_view s) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
    return h;
}
double metres2(const std::vector<LatLon>& r) {
    if (r.size() < 3) return 0;
    const double kx = 111320 * std::cos(r[0].first * kRad), ky = 110574;
    double s = 0;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        s += (r[j].second - r[0].second) * kx * (r[i].first - r[0].first) * ky - (r[i].second - r[0].second) * kx * (r[j].first - r[0].first) * ky;
    return std::fabs(s) / 2;
}

// ---- the answers ----

struct Fields { // a map server's own names
    const char *height, *ground, *floors, *use;
    double unit;
};
constexpr Fields kDutch{"b3_h_70p", "b3_h_maaiveld", "b3_bouwlagen", "", 1};
constexpr Fields kFrench{"hauteur", "", "nombre_d_etages", "usage_1", 1};
constexpr Fields kEstonian{"korgus_m", "", "", "", 1};
constexpr Fields kNewYork{"height_roof", "", "", "", 0.3048};
constexpr Fields kSaoPaulo{"qt_altura_edificacao", "", "", "", 1};

// Coordinates nested however deep; what comes back: 0 a point, 1 a ring, 2 a polygon...
int nest(Json& r, LatLon& p, std::vector<LatLon>& ring, std::vector<std::vector<LatLon>>& outer) {
    double v[2]{};
    int n = 0, deep = -1;
    bool first = true;
    std::vector<LatLon> mine;
    r.array([&] {
        if (!r.next_is('[')) {
            const double q = r.number();
            if (n < 2) v[n++] = q;
            return;
        }
        LatLon c;
        std::vector<LatLon> in;
        deep = nest(r, c, in, outer);
        if (deep == 0) mine.push_back(c);
        else if (deep == 1 && first) outer.push_back(std::move(in)); // (the rest are courtyards)
        first = false;
    });
    p = {v[1], v[0]};
    ring = std::move(mine);
    return deep + 1;
}

bool read_features(const std::string& t, const Fields& f, std::vector<Footprint>& out) {
    Json r{t.data(), t.data() + t.size()};
    bool any = false;
    const auto value = [&] { // (some servers write their numbers as text)
        if (r.next_is('"')) return std::atof(r.text().c_str());
        return r.number();
    };
    r.object([&](const std::string& k) {
        if (k != "features") return r.skip();
        any = true;
        r.array([&] {
            std::string id;
            double high = 0, low = 0;
            int floors = 0;
            std::string use;
            std::vector<std::vector<LatLon>> outer;
            r.object([&](const std::string& g) {
                if (g == "id" && r.next_is('"')) id = r.text();
                else if (g == "geometry" && r.next_is('{'))
                    r.object([&](const std::string& c) {
                        if (c != "coordinates") return r.skip();
                        LatLon p;
                        std::vector<LatLon> ring;
                        (void)nest(r, p, ring, outer);
                    });
                else if (g == "properties" && r.next_is('{'))
                    r.object([&](const std::string& a) {
                        if (a == f.height) high = value();
                        else if (*f.ground && a == f.ground) low = value();
                        else if (*f.floors && a == f.floors) floors = static_cast<int>(value());
                        else if (*f.use && a == f.use && r.next_is('"')) use = r.text();
                        else r.skip();
                    });
                else r.skip();
            });
            for (std::size_t i = 0; i < outer.size(); ++i) {
                Footprint q;
                q.outer = std::move(outer[i]);
                if (q.outer.size() > 1 && q.outer.front() == q.outer.back()) q.outer.pop_back();
                if (metres2(q.outer) < 4) continue;
                char at[64];
                std::snprintf(at, sizeof(at), "%.6f,%.6f", q.outer[0].first, q.outer[0].second);
                q.key = number_of(id + "#" + at);
                q.height = high > 0 ? (std::clamp)((high - low) * f.unit, 0.0, 900.0) : 0;
                q.floors = floors > 0 && floors < 170 ? floors : 0;
                q.kind = use == "R\xC3\xA9sidentiel" ? "residential" : use == "Commercial et services" ? "commercial" : use == "Industriel" ? "industrial" : use == "Religieux" ? "church" : use == "Agricole" ? "farm" : "yes";
                out.push_back(std::move(q));
            }
        });
    });
    return any && !r.bad;
}

} // namespace

bool read_city_gml(const char* text, std::size_t size, std::vector<Footprint>& out, std::string& err, const std::string& near_) {
    struct Face { // of its detailed shape (LoD 2 and up)
        std::vector<double> v;
        std::vector<float> uv;
        int image = -1;
    };
    std::vector<Face> faces;
    std::unordered_map<std::string_view, int> face_at; // by its ring's name
    std::vector<std::string> images;
    std::vector<std::pair<std::size_t, std::vector<int>>> dressed; // a building of out, its faces
    struct Worn {
        std::string_view ring, where;
        int image;
    };
    std::vector<Worn> worn; // what each picture covers
    std::string_view ring_id, picture;
    int fine = 0, painted = 0;
    struct Ring {
        int rank; // 4 the ground's surface, 3 its outline, 2 the roof's, 1 any flat one
        double z;
        std::vector<std::pair<double, double>> p;
    };
    struct Block {
        std::string_view id;
        double height = 0, lo = 1e9, hi = -1e9;
        int floors = 0, best = 0;
        std::string_view use;
        std::vector<Ring> rings;
        std::vector<int> faces;
    };
    std::vector<Block> open;
    Grid grid;
    bool named = false;
    int dim = 3, ground = 0, foot = 0, edge = 0, hole = 0;
    std::vector<double> v;
    const char *p = text, *const e = text + size;
    const std::size_t had = out.size();
    const auto attribute = [](std::string_view tag, std::string_view name) -> std::string_view {
        for (std::size_t at = tag.find(name); at != tag.npos; at = tag.find(name, at + 1)) {
            const std::size_t q = at + name.size();
            if (q + 1 >= tag.size() || tag[q] != '=') continue;
            const auto end = tag.find(tag[q + 1], q + 2);
            return end == tag.npos ? std::string_view{} : tag.substr(q + 2, end - q - 2);
        }
        return {};
    };
    const auto inside = [&](const char* from) { // the text up to the next tag
        const auto* q = static_cast<const char*>(std::memchr(from, '<', static_cast<std::size_t>(e - from)));
        std::string_view s(from, static_cast<std::size_t>((q ? q : e) - from));
        while (!s.empty() && static_cast<unsigned char>(s.front()) <= ' ') s.remove_prefix(1);
        while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.remove_suffix(1);
        return s;
    };
    const auto numbers = [&](std::string_view s) {
        for (const char *a = s.data(), *b = a + s.size(); a < b;) {
            while (a < b && (static_cast<unsigned char>(*a) <= ' ' || *a == ',' || *a == '+')) ++a;
            double x = 0;
            const auto r = std::from_chars(a, b, x);
            if (r.ec != std::errc{}) break;
            v.push_back(x), a = r.ptr;
        }
    };
    const auto end_ring = [&] {
        if (open.empty() || hole || v.size() < static_cast<std::size_t>(dim) * 3) return v.clear();
        Block& b = open.back();
        if (fine && !ground && dim == 3) {
            if (!ring_id.empty()) face_at[ring_id] = static_cast<int>(faces.size());
            b.faces.push_back(static_cast<int>(faces.size()));
            faces.push_back({v, {}, -1});
        }
        const int rank = ground ? 4 : foot ? 3 : edge ? 2 : 1;
        double lo = 1e9, hi = -1e9;
        if (dim == 3)
            for (std::size_t i = 2; i < v.size(); i += 3) lo = (std::min)(lo, v[i]), hi = (std::max)(hi, v[i]);
        if (dim == 3 && rank != 3 && rank != 2) b.lo = (std::min)(b.lo, lo), b.hi = (std::max)(b.hi, hi);
        if (rank >= b.best && (rank > 1 || (dim == 3 && hi - lo < 0.3))) {
            if (rank > b.best) b.best = rank, b.rings.clear();
            Ring r{rank, lo, {}};
            for (std::size_t i = 0; i + 1 < v.size(); i += static_cast<std::size_t>(dim)) r.p.push_back({v[i], v[i + 1]});
            if (r.p.size() > 1 && r.p.front() == r.p.back()) r.p.pop_back();
            b.rings.push_back(std::move(r));
        }
        v.clear();
    };
    const auto close = [&] {
        Block b = std::move(open.back());
        open.pop_back();
        const bool pieces = b.rings.size() > 3 && std::all_of(b.rings.begin(), b.rings.end(), [](const Ring& r) { return r.p.size() == 3; }); // (cut into triangles: no outline)
        const std::size_t before = out.size();
        const auto dress = [&] { // (a part without an outline of its own: its faces are the whole's)
            if (b.faces.empty()) return;
            if (out.size() > before) dressed.push_back({before, std::move(b.faces)});
            else if (!open.empty()) open.back().faces.insert(open.back().faces.end(), b.faces.begin(), b.faces.end());
        };
        if (pieces || b.rings.empty()) return dress();
        const double high = b.height > 0 ? b.height : b.hi > b.lo + 1 ? b.hi - b.lo : 0;
        int n = 0;
        for (const Ring& r : b.rings) {
            if (r.rank == 1 && r.z > b.lo + 0.5) continue; // (a flat roof)
            Footprint f;
            for (const auto& q : r.p) f.outer.push_back(place_of(grid, q.first, q.second));
            if (metres2(f.outer) < 4) continue;
            f.key = number_of(std::string(b.id) + "#" + std::to_string(n++));
            f.height = (std::min)(high, 900.0);
            f.floors = b.floors;
            f.kind = "yes";
            if (b.use.substr(0, 6) == "31001_") // (Germany's list of what a building is for)
                f.kind = b.use.substr(6) == "2463" ? "garage" : b.use.substr(6) == "3041" ? "church" : b.use[6] == '1' ? "residential" : b.use[6] == '2' ? "commercial" : "yes";
            out.push_back(std::move(f));
        }
        dress();
    };
    while ((p = static_cast<const char*>(std::memchr(p, '<', static_cast<std::size_t>(e - p)))) != nullptr) {
        const auto* q = static_cast<const char*>(std::memchr(p, '>', static_cast<std::size_t>(e - p)));
        if (!q) break;
        const bool shut = p[1] == '/', empty = q[-1] == '/';
        const std::string_view tag(p + 1 + shut, static_cast<std::size_t>(q - p - 1 - shut));
        std::string_view name = tag.substr(0, tag.find_first_of(" \t\r\n/"));
        if (const auto c = name.find(':'); c != name.npos) name.remove_prefix(c + 1);
        p = q + 1;
        if (!named)
            if (const auto s = attribute(tag, "srsName"); !s.empty()) {
                named = true, grid = grid_of(s);
                if (grid.how == Grid::none) return err = std::string(s.substr(0, 90)), false;
            }
        if (name == "Building" || name == "BuildingPart") {
            if (shut) {
                if (!open.empty()) close();
            } else if (!empty) {
                Block b;
                b.id = attribute(tag, "gml:id");
                open.push_back(std::move(b));
            }
            continue;
        }
        const int step = shut ? -1 : 1;
        if (!empty && name == "ParameterizedTexture") painted += step, picture = {};
        if (painted > 0 && !shut && !empty) { // (its pictures come at the end of the file, or of each building)
            if (name == "imageURI") {
                picture = inside(p);
                if (!picture.empty()) images.emplace_back(picture);
            } else if (name == "textureCoordinates" && !picture.empty()) {
                auto ring = attribute(tag, "ring");
                if (!ring.empty() && ring[0] == '#') ring.remove_prefix(1);
                worn.push_back({ring, inside(p), static_cast<int>(images.size()) - 1});
            }
        }
        if (open.empty() || empty) continue;
        if (name.size() > 5 && name.substr(0, 3) == "lod" && name[3] >= '2') fine += step;
        if (name == "GroundSurface") ground += step;
        else if (name == "lod0FootPrint") foot += step;
        else if (name == "lod0RoofEdge") edge += step;
        else if (name == "interior" && tag.substr(0, 4) == "gml:") hole += step;
        else if (name == "LinearRing") {
            if (shut) end_ring();
            else v.clear(), ring_id = attribute(tag, "gml:id");
        } else if (!shut) {
            if (const auto d = attribute(tag, "srsDimension"); d == "2" || d == "3") dim = d[0] - '0';
            Block& b = open.back();
            if (name == "posList" || name == "pos") {
                if (!hole && !(!fine && b.height > 0 && b.best > 1 && !ground && !foot && !edge)) numbers(inside(p)); // (walls and roofs: nothing more to be learnt)
            } else if (name == "measuredHeight") {
                double h = 0;
                const auto s = inside(p);
                if (std::from_chars(s.data(), s.data() + s.size(), h).ec == std::errc{} && h > 0.5 && h < 900) b.height = h;
            } else if (name == "storeysAboveGround") {
                int n = 0;
                const auto s = inside(p);
                if (std::from_chars(s.data(), s.data() + s.size(), n).ec == std::errc{} && n > 0 && n < 170) b.floors = n;
            } else if (name == "function") b.use = inside(p);
        }
    }
    for (const auto& [ring, where, image] : worn) // (some files have the pictures before the buildings)
        if (const auto it = face_at.find(ring); it != face_at.end()) {
            v.clear(), numbers(where);
            Face& f = faces[static_cast<std::size_t>(it->second)];
            if (v.size() / 2 == f.v.size() / 3) f.uv.assign(v.begin(), v.end()), f.image = image;
        }
    for (auto& [which, mine] : dressed) {
        if (which >= out.size() || out[which].outer.empty()) continue;
        std::size_t shown = 0;
        double low = 1e9;
        for (const int i : mine) {
            const Face& f = faces[static_cast<std::size_t>(i)];
            shown += f.image >= 0;
            for (std::size_t k = 2; k < f.v.size(); k += 3) low = (std::min)(low, f.v[k]);
        }
        if (shown * 3 < mine.size()) continue; // (hardly any picture: our own fronts look better)
        auto s = std::make_shared<Skin>();
        s->origin = out[which].outer.front();
        std::map<int, int> at;
        for (const int i : mine) {
            const Face& f = faces[static_cast<std::size_t>(i)];
            Skin::Face o;
            if (f.image >= 0) {
                const auto [it, fresh] = at.try_emplace(f.image, static_cast<int>(s->images.size()));
                if (fresh) s->images.push_back(near_ + images[static_cast<std::size_t>(f.image)]);
                o.image = it->second;
            }
            const std::size_t n = f.v.size() / 3;
            for (std::size_t k = 0; k < n; ++k) {
                const LatLon c = place_of(grid, f.v[k * 3], f.v[k * 3 + 1]);
                const Skin::Point q{static_cast<float>(c.first - s->origin.first), static_cast<float>(c.second - s->origin.second), static_cast<float>(f.v[k * 3 + 2] - low), f.uv.empty() ? 0.f : f.uv[k * 2],
                                    f.uv.empty() ? 0.f : 1.f - f.uv[k * 2 + 1]};
                if (k + 1 == n && k && f.v[0] == f.v[k * 3] && f.v[1] == f.v[k * 3 + 1] && f.v[2] == f.v[k * 3 + 2]) break;
                o.p.push_back(q);
            }
            if (o.p.size() >= 3) s->faces.push_back(std::move(o));
        }
        out[which].skin = std::move(s);
    }
    return out.size() > had || named;
}

namespace {

// ---- the servers ----

struct Piece {
    std::string name, url;
    enum { features, gml, zip, japan, city } how; // (city: all of it in one file, cut up at once)
    const Fields* f = nullptr;
    const char* who = "";
};

std::string text(const char* f, ...) {
    char b[700];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof(b), f, a);
    va_end(a);
    return b;
}
bool in(const Box& b, double s, double w, double n, double e) { return b.n > s && b.s < n && b.e > w && b.w < e; }

// What to ask for, and of whom. A server that knows nothing of a place says so at once: rough bounds are enough.
std::vector<Piece> pieces_for(const std::vector<Box>& boxes) {
    std::map<std::string, Piece> m;
    const auto squares = [&](const Box& b, double side, auto&& f) {
        for (int y = static_cast<int>(std::floor(b.s / side)); y <= static_cast<int>(std::floor(b.n / side)); ++y)
            for (int x = static_cast<int>(std::floor(b.w / side)); x <= static_cast<int>(std::floor(b.e / side)); ++x) f(x * side, y * side, (x + 1) * side, (y + 1) * side, text("%d_%d", y, x));
    };
    const auto kilometres = [&](const Box& b, int zone, int side, auto&& f) {
        double e0 = 1e9, e1 = -1e9, n0 = 1e9, n1 = -1e9;
        for (const double la : {b.s, b.n})
            for (const double lo : {b.w, b.e}) {
                double e = 0, n = 0;
                to_mercator(utm(zone), la, lo, e, n);
                e0 = (std::min)(e0, e), e1 = (std::max)(e1, e), n0 = (std::min)(n0, n), n1 = (std::max)(n1, n);
            }
        const auto down = [&](double q) { return static_cast<int>(std::floor(q / 1000 / side)) * side; };
        for (int x = down(e0); x <= down(e1); x += side)
            for (int y = down(n0); y <= down(n1); y += side) f(x, y);
    };
    const auto add = [&](Piece p) { m.try_emplace(p.name, std::move(p)); };
    for (const auto& b : boxes) {
        if (in(b, 50.7, 3.3, 53.6, 7.25))
            squares(b, 0.01, [&](double w, double s, double e, double n, const std::string& at) {
                add({"nl_" + at, text("https://data.3dbag.nl/api/BAG3D/wfs?service=WFS&version=2.0.0&request=GetFeature&typeNames=BAG3D:lod12&srsName=CRS:84&outputFormat=application/json&count=10000&bbox=%.4f,%.4f,%.4f,%.4f,CRS:84", w, s, e, n),
                     Piece::features, &kDutch, "3DBAG (TU Delft, 3DGI)"});
            });
        if (in(b, 41.3, -5.2, 51.1, 9.6) || in(b, 15.8, -61.9, 16.6, -61.0) || in(b, 14.3, -61.3, 14.9, -60.8) || in(b, -21.4, 55.2, -20.8, 55.9))
            squares(b, 0.01, [&](double w, double s, double e, double n, const std::string& at) {
                add({"fr_" + at,
                     text("https://data.geopf.fr/wfs/ows?SERVICE=WFS&VERSION=2.0.0&REQUEST=GetFeature&TYPENAMES=BDTOPO_V3:batiment&OUTPUTFORMAT=application/json&SRSNAME=CRS:84&COUNT=5000&PROPERTYNAME=geometrie,hauteur,nombre_d_etages,usage_1&BBOX=%.4f,%.4f,%.4f,%.4f,CRS:84", w, s, e, n),
                     Piece::features, &kFrench, "IGN BD TOPO"});
            });
        if (in(b, 57.5, 21.7, 59.8, 28.3))
            squares(b, 0.01, [&](double w, double s, double e, double n, const std::string& at) {
                add({"ee_" + at, text("https://gsavalik.envir.ee/geoserver/etak/ows?service=WFS&version=2.0.0&request=GetFeature&typeNames=etak:e_401_hoone_ka&srsName=CRS:84&outputFormat=application/json&count=10000&bbox=%.4f,%.4f,%.4f,%.4f,CRS:84", w, s, e, n),
                     Piece::features, &kEstonian, "Maa- ja Ruumiamet"});
            });
        if (in(b, 40.49, -74.27, 40.92, -73.69))
            squares(b, 0.01, [&](double w, double s, double e, double n, const std::string& at) {
                add({"nyc_" + at, text("https://data.cityofnewyork.us/resource/5zhs-2jue.geojson?$select=the_geom,height_roof,doitt_id&$limit=10000&$where=within_box(the_geom,%.4f,%.4f,%.4f,%.4f)", n, w, s, e), Piece::features, &kNewYork, "NYC OpenData"});
            });
        if (in(b, -24.01, -46.83, -23.35, -46.36))
            squares(b, 0.01, [&](double w, double s, double e, double n, const std::string& at) {
                add({"sp_" + at, text("https://wms.geosampa.prefeitura.sp.gov.br/geoserver/geoportal/wfs?service=WFS&version=2.0.0&request=GetFeature&outputFormat=application/json&srsName=EPSG:4326&count=20000&typeNames=geoportal:edificacao&propertyName=ge_poligono,cd_identificador,qt_altura_edificacao&bbox=%.4f,%.4f,%.4f,%.4f,urn:ogc:def:crs:EPSG::4326", s, w, n, e),
                     Piece::features, &kSaoPaulo, "GeoSampa (Prefeitura de S\xC3\xA3o Paulo)"});
            });
        if (in(b, -34.71, -58.54, -34.52, -58.33))
            squares(b, 0.01, [&](double, double, double, double, const std::string& at) {
                add({"ba_" + at, "https://cdn.buenosaires.gob.ar/datosabiertos/datasets/secretaria-de-desarrollo-urbano/tejido-urbano/tejido.zip", Piece::city, nullptr, "Buenos Aires Data (GCBA)"});
            });
        if (in(b, 50.3, 5.8, 52.6, 9.5))
            squares(b, 0.004, [&](double w, double s, double e, double n, const std::string& at) {
                add({"nw_" + at, text("https://ogc-api.nrw.de/3dg/v1/collections/building/items?f=citygml&limit=5000&bbox=%.4f,%.4f,%.4f,%.4f", w, s, e, n), Piece::gml, nullptr, "Geobasis NRW"});
            });
        if (in(b, 47.25, 8.95, 50.57, 13.85))
            kilometres(b, 32, 2, [&](int x, int y) { add({text("by_%d_%d", x, y), text("https://download1.bayernwolke.de/a/lod2/citygml/%d_%d.gml", x, y), Piece::gml, nullptr, "Bayerische Vermessungsverwaltung"}); });
        if (in(b, 48.95, 6.1, 50.95, 8.52))
            kilometres(b, 32, 2, [&](int x, int y) { add({text("rp_%d_%d", x, y), text("https://geobasis-rlp.de/data/geb3dlo/current/gml/LoD2_32_%d_%d_2_RP.gml", x, y), Piece::gml, nullptr, "GeoBasis-DE / LVermGeoRP"}); });
        if (in(b, 52.33, 13.08, 52.68, 13.77))
            kilometres(b, 33, 1, [&](int x, int y) { add({text("be_%d_%d", x, y), text("https://gdi.berlin.de/data/a_lod2/atom/LoD2_%d_%d.zip", x, y), Piece::zip, nullptr, "Geoportal Berlin"}); });
        if (in(b, 51.35, 11.26, 53.56, 14.77))
            kilometres(b, 33, 1, [&](int x, int y) { add({text("bb_%d_%d", x, y), text("https://data.geobasis-bb.de/geobasis/daten/3d_gebaeude/lod2_gml/lod2_33%d-%d.zip", x, y), Piece::zip, nullptr, "GeoBasis-DE / LGB"}); });
        if (in(b, 24.0, 122.9, 45.6, 146.0)) // (the square of a kilometre or so that Japan numbers its maps by, asked for by its bounds a little in)
            for (int y = static_cast<int>(std::floor(b.s * 120)); y <= static_cast<int>(std::floor(b.n * 120)); ++y)
                for (int x = static_cast<int>(std::floor(b.w * 80)); x <= static_cast<int>(std::floor(b.e * 80)); ++x)
                    add({text("jp_%d_%d", y, x), text("https://api.plateauview.mlit.go.jp/datacatalog/citygml/r:%.6f,%.6f,%.6f,%.6f?types=bldg", x / 80.0 + 0.002, y / 120.0 + 0.002, (x + 1) / 80.0 - 0.002, (y + 1) / 120.0 - 0.002), Piece::japan, nullptr,
                         "Project PLATEAU (MLIT)"});
    }
    std::vector<Piece> v;
    for (auto& [k, p] : m) v.push_back(std::move(p));
    return v;
}

std::string bytes_of(const fs::path& p) {
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    if (!in) return {};
    std::string s(static_cast<std::size_t>(in.tellg()), '\0');
    in.seekg(0);
    in.read(s.data(), static_cast<std::streamsize>(s.size()));
    return s;
}

// The outlines alone, kept: a city model's own file is some hundred times as large.
constexpr char kMark[8] = {'F', '4', 'C', 'A', 'S', 'A', 'S', '3'};
bool keep(const fs::path& f, const std::vector<Footprint>& v) {
    std::string o(kMark, 8);
    const auto put = [&](const auto& x) { o.append(reinterpret_cast<const char*>(&x), sizeof(x)); };
    put(static_cast<std::uint32_t>(v.size()));
    for (const auto& q : v) {
        put(q.key), put(static_cast<float>(q.height)), put(static_cast<std::uint16_t>(q.floors)), put(static_cast<std::uint8_t>((std::min)(q.kind.size(), std::size_t{255})));
        o.append(q.kind, 0, 255);
        put(static_cast<std::uint32_t>(q.outer.size()));
        for (const auto& c : q.outer) put(c.first), put(c.second);
        put(static_cast<std::uint8_t>((q.part ? 1 : 0) | (q.skin ? 2 : 0)));
        if (!q.skin) continue;
        put(q.skin->origin.first), put(q.skin->origin.second), put(static_cast<std::uint32_t>(q.skin->images.size())), put(static_cast<std::uint32_t>(q.skin->faces.size()));
        for (const auto& i : q.skin->images) put(static_cast<std::uint16_t>(i.size())), o.append(i, 0, 65535);
        for (const auto& g : q.skin->faces) {
            put(static_cast<std::int32_t>(g.image)), put(static_cast<std::uint32_t>(g.p.size()));
            o.append(reinterpret_cast<const char*>(g.p.data()), g.p.size() * sizeof(Skin::Point));
        }
    }
    fs::path part = f;
    part += ".part";
    std::error_code ec;
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out.write(o.data(), static_cast<std::streamsize>(o.size())).flush()) return false;
    }
    fs::rename(part, f, ec);
    return !ec;
}
bool kept(const fs::path& f, std::vector<Footprint>& v) {
    const std::string s = bytes_of(f);
    if (s.size() < 12 || std::memcmp(s.data(), kMark, 8)) return false;
    std::size_t at = 8;
    bool ok = true;
    const auto get = [&](auto& x) {
        if (at + sizeof(x) > s.size()) return void(ok = false);
        std::memcpy(&x, s.data() + at, sizeof(x)), at += sizeof(x);
    };
    std::uint32_t n = 0;
    get(n);
    for (std::uint32_t i = 0; ok && i < n; ++i) {
        Footprint q;
        float h = 0;
        std::uint16_t floors = 0;
        std::uint8_t k = 0;
        std::uint32_t c = 0;
        get(q.key), get(h), get(floors), get(k);
        if (!ok || at + k > s.size()) return false;
        q.kind.assign(s, at, k), at += k, q.height = h, q.floors = floors;
        get(c);
        if (!ok || (s.size() - at) / 16 < c) return false;
        q.outer.resize(c);
        for (auto& p : q.outer) get(p.first), get(p.second);
        std::uint8_t more = 0;
        get(more);
        q.part = more & 1;
        if (more & 2) {
            auto sk = std::make_shared<Skin>();
            std::uint32_t ni = 0, nf = 0;
            get(sk->origin.first), get(sk->origin.second), get(ni), get(nf);
            for (std::uint32_t a = 0; ok && a < ni; ++a) {
                std::uint16_t l = 0;
                get(l);
                if (!ok || at + l > s.size()) return false;
                sk->images.emplace_back(s, at, l), at += l;
            }
            for (std::uint32_t a = 0; ok && a < nf; ++a) {
                Skin::Face g;
                std::int32_t im = -1;
                std::uint32_t np = 0;
                get(im), get(np);
                if (!ok || (s.size() - at) / sizeof(Skin::Point) < np || im >= static_cast<std::int32_t>(ni)) return false;
                g.image = im, g.p.resize(np);
                std::memcpy(g.p.data(), s.data() + at, np * sizeof(Skin::Point)), at += np * sizeof(Skin::Point);
                sk->faces.push_back(std::move(g));
            }
            q.skin = std::move(sk);
        }
        v.push_back(std::move(q));
    }
    return ok;
}

// Every .gml / .xml of a .zip, one after the other.
template <class F> bool each_in_zip(const fs::path& file, F&& f) {
    mz_zip_archive z{};
    FILE* h = nullptr;
    if (_wfopen_s(&h, file.c_str(), L"rb") || !h) return false;
    const bool ok = mz_zip_reader_init_cfile(&z, h, 0, 0) != 0;
    if (ok) {
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i) {
            mz_zip_archive_file_stat st{};
            if (!mz_zip_reader_file_stat(&z, i, &st) || st.m_uncomp_size > (1200ull << 20)) continue;
            std::string n = st.m_filename;
            std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (n.size() < 5 || (n.substr(n.size() - 4) != ".gml" && n.substr(n.size() - 4) != ".xml")) continue;
            std::size_t size = 0;
            void* m = mz_zip_reader_extract_to_heap(&z, i, &size, 0);
            const std::string in_zip = st.m_filename;
            if (m) f(static_cast<const char*>(m), size, in_zip.substr(0, in_zip.find_last_of("/\\") + 1)), mz_free(m);
        }
        mz_zip_reader_end(&z);
    }
    std::fclose(h);
    return ok;
}

struct Net {
    const std::function<bool()>& stop;
    Clock::time_point until; // (one that has begun by then may take as long again)
    [[nodiscard]] bool late() const { return stop() || Clock::now() > until; }
    // 1 it came, 0 there is none there, -1 no answer
    int ask(const std::string& url, std::string& t) const {
        for (int n = 0; n < 3 && !late(); ++n) {
            if (n) std::this_thread::sleep_for(std::chrono::milliseconds(500 * n));
            const auto r = http::http_get(std::wstring(url.begin(), url.end()), kUa);
            if (r.status == 200 && r.error.empty()) return t.assign(r.body.begin(), r.body.end()), 1;
            if (r.status == 404 || r.status == 204) return 0;
        }
        return -1;
    }
    int file(const std::string& url, const fs::path& f) const {
        const auto end = until + std::chrono::seconds(180);
        for (int n = 0; n < 2 && !late(); ++n) {
            const auto r = http::http_get_file(std::wstring(url.begin(), url.end()), f, [&](std::uint64_t, std::uint64_t) { return !stop() && Clock::now() < end; });
            if (r.status == 200 && r.error.empty()) return 1;
            if (r.status == 404) return 0;
        }
        return -1;
    }
};

// Buenos Aires' "tejido urbano": every volume of the city, measured on photos of it, in one shapefile of 1.4 million. It
// is read as it comes out of the .zip and left in squares of a hundredth of a degree. 1 done, 0 not there, -1 not now.
int cut_up(const Piece& p, const Net& net, const fs::path& dir) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    const fs::path said = dir / "ba_tejido.txt", tmp = dir / "ba_tejido.tmp";
    if (fs::exists(said, ec) && fs::file_time_type::clock::now() - fs::last_write_time(said, ec) < std::chrono::hours(24 * 170)) return 1;
    if (const int got = net.file(p.url, tmp); got != 1) return fs::remove(tmp, ec), got;
    struct Stream {
        mz_zip_archive z{};
        FILE* h = nullptr;
        mz_zip_reader_extract_iter_state* it = nullptr;
        ~Stream() {
            if (it) mz_zip_reader_extract_iter_free(it);
            mz_zip_reader_end(&z);
            if (h) std::fclose(h);
        }
        bool open(const fs::path& f, const char* end) {
            if (_wfopen_s(&h, f.c_str(), L"rb") || !h || !mz_zip_reader_init_cfile(&z, h, 0, 0)) return false;
            for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i) {
                char n[260];
                mz_zip_reader_get_filename(&z, i, n, sizeof(n));
                const std::string_view s(n);
                if (s.size() > 4 && s.substr(s.size() - 4) == end) return (it = mz_zip_reader_extract_iter_new(&z, i, 0)) != nullptr;
            }
            return false;
        }
        bool get(void* to, std::size_t n) { return mz_zip_reader_extract_iter_read(it, to, n) == n; }
    };
    std::map<std::pair<int, int>, std::vector<Footprint>> by;
    bool ok = false;
    {
        Stream shp, dbf;
        std::uint8_t h[100], d[32];
        ok = shp.open(tmp, ".shp") && dbf.open(tmp, ".dbf") && shp.get(h, 100) && dbf.get(d, 32);
        std::size_t head = 0, row = 0, high = 0, wide = 0;
        std::uint32_t n = 0;
        if (ok) std::memcpy(&n, d + 4, 4), head = d[8] | d[9] << 8, row = d[10] | d[11] << 8, ok = head > 33 && row > 1;
        std::string t(ok ? head - 32 : 0, '\0');
        ok = ok && dbf.get(t.data(), t.size());
        for (std::size_t i = 0, at = 1; ok && i + 32 <= t.size() && t[i] != '\r'; i += 32) {
            const std::size_t w = static_cast<std::uint8_t>(t[i + 16]);
            if (std::string_view(t.data() + i, 7) == std::string_view("altura\0", 7)) high = at, wide = w;
            at += w;
        }
        ok = ok && wide && high + wide <= row;
        std::string r(row, '\0');
        std::vector<char> s;
        for (std::uint32_t i = 0; ok && i < n; ++i) {
            std::uint8_t q[8];
            if (i % 4096 == 0 && net.stop()) ok = false;
            if (!ok || !dbf.get(r.data(), row) || !shp.get(q, 8)) { ok = false; break; }
            const std::size_t size = (static_cast<std::size_t>(q[4]) << 24 | static_cast<std::size_t>(q[5]) << 16 | static_cast<std::size_t>(q[6]) << 8 | q[7]) * 2;
            if (size < 4 || size > (64u << 20)) { ok = false; break; }
            s.resize(size);
            if (!shp.get(s.data(), size)) { ok = false; break; }
            std::int32_t kind = 0, parts = 0, points = 0, second = 0;
            std::memcpy(&kind, s.data(), 4);
            if (kind != 5 || size < 48) continue;
            std::memcpy(&parts, s.data() + 36, 4), std::memcpy(&points, s.data() + 40, 4);
            if (parts < 1 || points < 4 || 44 + static_cast<std::size_t>(parts) * 4 + static_cast<std::size_t>(points) * 16 > size) continue;
            second = points;
            if (parts > 1) std::memcpy(&second, s.data() + 48, 4); // (the rest are its courtyards)
            Footprint f;
            f.height = std::atof(r.substr(high, wide).c_str());
            if (f.height < 2 || f.height > 400 || second < 4 || second > points) continue;
            for (std::int32_t k = 0; k + 1 < second; ++k) {
                double xy[2];
                std::memcpy(xy, s.data() + 44 + static_cast<std::size_t>(parts) * 4 + static_cast<std::size_t>(k) * 16, 16);
                f.outer.push_back({xy[1], xy[0]});
            }
            if (metres2(f.outer) < 8) continue;
            f.outer.shrink_to_fit();
            f.key = number_of("ba" + std::to_string(i)), f.part = true;
            const LatLon c = f.outer.front();
            by[{static_cast<int>(std::floor(c.first / 0.01)), static_cast<int>(std::floor(c.second / 0.01))}].push_back(std::move(f));
        }
    }
    fs::remove(tmp, ec);
    if (!ok || by.empty()) return -1;
    for (const auto& [k, v] : by)
        if (!keep(dir / text("ba_%d_%d.bin", k.first, k.second), v)) return -1;
    std::ofstream(said) << by.size() << "\n";
    return 1;
}

int bring(const Piece& p, const Net& net, const fs::path& dir, std::vector<Footprint>& v) {
    std::string t, err;
    std::error_code ec;
    const fs::path tmp = dir / (p.name + ".tmp");
    const auto big = [&](const std::string& url, bool zipped) {
        const int got = net.file(url, tmp);
        bool ok = got == 1;
        if (ok && zipped) ok = each_in_zip(tmp, [&](const char* a, std::size_t n, const std::string&) { ok = read_city_gml(a, n, v, err) && ok; }) && ok;
        else if (ok) t = bytes_of(tmp), ok = read_city_gml(t.data(), t.size(), v, err, url.substr(0, url.rfind('/') + 1)), t = {};
        fs::remove(tmp, ec);
        return got == 1 ? (ok ? 1 : -1) : got;
    };
    if (p.how == Piece::city) {
        const int got = cut_up(p, net, dir);
        if (got == 1) (void)kept(dir / (p.name + ".bin"), v); // (none there: nothing is built there)
        return got;
    }
    if (p.how == Piece::features) {
        const int got = net.ask(p.url, t);
        return got == 1 && !read_features(t, *p.f, v) ? -1 : got;
    }
    if (p.how == Piece::gml || p.how == Piece::zip) return big(p.url, p.how == Piece::zip);
    if (const int got = net.ask(p.url, t); got != 1) return got;
    std::set<std::string> urls; // (each of its towns has its own file of the square)
    for (std::size_t at = t.find("/udx/bldg/"); at != t.npos; at = t.find("/udx/bldg/", at + 1)) {
        const auto a = t.rfind('"', at), b = t.find('"', at);
        if (a != t.npos && b != t.npos) urls.insert(t.substr(a + 1, b - a - 1));
    }
    for (const auto& u : urls)
        if (big(u, false) < 0) return -1;
    return urls.empty() ? 0 : 1;
}

} // namespace

fs::path city_models_folder(const fs::path& root) { return root / ".feditor" / "citygml"; }

bool measured_buildings(const std::vector<Box>& boxes, const fs::path& cache, const fs::path& own, const std::function<bool()>& stop, std::vector<Footprint>& out, std::set<std::string>& who) {
    const fs::path dir = cache / "edificios";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::set<std::uint64_t> seen;
    const auto take = [&](std::vector<Footprint>& v, const std::string& from) { // those inside the boxes
        std::size_t n = 0;
        for (auto& f : v) {
            const auto& c = f.outer.front();
            if (std::none_of(boxes.begin(), boxes.end(), [&](const Box& b) { return c.first >= b.s && c.first <= b.n && c.second >= b.w && c.second <= b.e; })) continue;
            if (seen.insert(f.key).second) out.push_back(std::move(f)), ++n;
        }
        if (n) who.insert(from), log::info("routegen: measured buildings of " + from + ": " + std::to_string(n));
    };
    // the player's own first
    for (const auto& d : fs::directory_iterator(own, ec)) {
        if (stop()) return false;
        auto x = d.path().extension().u8string();
        const std::string low(x.begin(), x.end());
        const bool zip = low == ".zip" || low == ".ZIP";
        if (!zip && low != ".gml" && low != ".GML" && low != ".xml") continue;
        std::error_code e2;
        const auto size = fs::file_size(d.path(), e2);
        const auto day = fs::last_write_time(d.path(), e2).time_since_epoch().count();
        const auto n8 = d.path().filename().u8string();
        const std::string name(n8.begin(), n8.end());
        const fs::path f = dir / text("own_%016llx.bin", static_cast<unsigned long long>(number_of(name + std::to_string(size) + "_" + std::to_string(day))));
        std::vector<Footprint> v;
        if (!kept(f, v)) {
            v.clear();
            std::string err;
            const auto p8 = d.path().u8string(), d8 = own.u8string();
            const std::string whole(p8.begin(), p8.end()), home(d8.begin(), d8.end());
            if (zip) (void)each_in_zip(d.path(), [&](const char* a, std::size_t n, const std::string& in) { (void)read_city_gml(a, n, v, err, whole + "|" + in); });
            else if (size < (1200ull << 20)) {
                const std::string t = bytes_of(d.path());
                (void)read_city_gml(t.data(), t.size(), v, err, home + "/");
            }
            if (!err.empty()) log::warn("routegen: " + name + ": its coordinates (" + err + ") are not known here");
            (void)keep(f, v);
        }
        log::info("routegen: " + name + ": " + std::to_string(v.size()) + " buildings");
        take(v, name);
    }
    const auto v = pieces_for(boxes);
    const Net net{stop, Clock::now() + std::chrono::seconds(180)};
    std::vector<std::vector<Footprint>> got(v.size());
    std::atomic<int> next{0}, lost{0};
    std::vector<std::thread> t;
    for (int n = 0; n < (std::min)(4, static_cast<int>(v.size())); ++n)
        t.emplace_back([&] {
            for (int i = next++; i < static_cast<int>(v.size()) && !stop(); i = next++) {
                const Piece& p = v[static_cast<std::size_t>(i)];
                auto& g = got[static_cast<std::size_t>(i)];
                const fs::path f = dir / (p.name + ".bin");
                std::error_code e2;
                const auto day = fs::last_write_time(f, e2);
                const bool fresh = !e2 && fs::file_time_type::clock::now() - day < std::chrono::hours(24 * 180);
                if (fresh && kept(f, g)) continue;
                g.clear();
                if (bring(p, net, dir, g) >= 0) {
                    if (!keep(f, g)) log::warn("routegen: could not keep " + p.name);
                } else {
                    ++lost, g.clear();
                    if (!kept(f, g)) g.clear(); // (an old one is better than none)
                }
            }
        });
    for (auto& x : t) x.join();
    if (stop()) return false;
    if (lost) log::warn("routegen: " + std::to_string(lost.load()) + " of " + std::to_string(v.size()) + " pieces of measured buildings did not come");
    for (std::size_t i = 0; i < v.size(); ++i) take(got[i], v[i].who);
    return !out.empty();
}

// (Japan's PLATEAU: the towns it has photographed; elsewhere they come in files the player brings)
bool city_pictures(double lat, double lon) { return lat > 30.0 && lat < 45.6 && lon > 129.3 && lon < 146.0 && !(lon < 132.5 && lat > 34.9); }

std::vector<std::string> bring_pictures(const std::vector<std::string>& images, const fs::path& cache, const std::function<bool()>& stop, const std::function<void(int)>& done) {
    std::vector<std::string> names(images.size());
    const fs::path dir = cache / "edificios" / "fotos";
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto path_of = [](const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); };
    std::atomic<int> next{0}, so_far{0};
    const Net net{stop, Clock::now() + std::chrono::seconds(240)};
    std::vector<std::thread> t;
    for (int n = 0; n < (std::min)(12, static_cast<int>(images.size())); ++n)
        t.emplace_back([&] {
            for (int i = next++; i < static_cast<int>(images.size()) && !stop(); i = next++, done(++so_far)) {
                const std::string& from = images[static_cast<std::size_t>(i)];
                std::string low = from.substr(from.find_last_of("./\\") + 1);
                std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (low != "jpg" && low != "jpeg" && low != "png" && low != "bmp" && low != "tif" && low != "tiff") continue;
                const std::string name = text("foto_%016llx", static_cast<unsigned long long>(number_of(from)));
                std::error_code e2;
                fs::path had = dir / (name + "." + low);
                const auto bar = from.find('|');
                if (from.rfind("http", 0) == 0) {
                    if (!fs::exists(had, e2)) {
                        const fs::path part = dir / (name + ".part");
                        if (net.late() || net.file(from, part) != 1) { fs::remove(part, e2); continue; }
                        fs::rename(part, had, e2);
                    }
                } else if (bar != from.npos) {
                    if (!fs::exists(had, e2)) {
                        mz_zip_archive z{};
                        FILE* h = nullptr;
                        if (_wfopen_s(&h, path_of(from.substr(0, bar)).c_str(), L"rb") || !h) continue;
                        std::size_t size = 0;
                        void* m = nullptr;
                        std::string in = from.substr(bar + 1);
                        std::replace(in.begin(), in.end(), '\\', '/');
                        if (mz_zip_reader_init_cfile(&z, h, 0, 0)) {
                            m = mz_zip_reader_extract_file_to_heap(&z, in.c_str(), &size, 0);
                            mz_zip_reader_end(&z);
                        }
                        std::fclose(h);
                        if (!m) continue;
                        std::ofstream(had, std::ios::binary | std::ios::trunc).write(static_cast<const char*>(m), static_cast<std::streamsize>(size));
                        mz_free(m);
                    }
                } else had = path_of(from);
                if (fs::file_size(had, e2) == 0 || e2) continue;
                const auto u8 = had.u8string();
                names[static_cast<std::size_t>(i)].assign(u8.begin(), u8.end());
            }
        });
    for (auto& x : t) x.join();
    return names;
}

} // namespace omsi::routegen
