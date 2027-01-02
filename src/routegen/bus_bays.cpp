#include "routegen/bus_bays.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "routegen/art.hpp"
#include "routegen/osm_data.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

constexpr int kW = 288, kH = 120;     // the photo looked at, a quarter of a metre a dot
constexpr int kInW = 240, kInH = 88;  // what of it goes into the network
constexpr int kZoom = 19;
constexpr double kPi = 3.14159265358979323846;
constexpr const wchar_t* kAgent = L"User-Agent: Feditor (OMSI map editor)\r\n";
constexpr int kNet = 1; // (the answers kept are this network's)

// ---- the network ----

float half_of(std::uint16_t h) {
    const std::uint32_t sign = (h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 1023u;
    if (e == 0) return (sign ? -1.f : 1.f) * static_cast<float>(m) * 5.9604645e-8f;
    return std::bit_cast<float>(sign | ((e + 112u) << 23) | (m << 13));
}

struct Net {
    struct Conv {
        int in = 0, out = 0, step = 1;
        std::vector<float> w, b; // w: out, in, 3, 3
    };
    std::vector<Conv> conv;
    std::vector<float> last;
    float bias = 0;
    bool ok = false;
};

fs::path net_file() {
    wchar_t b[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
    if (n == 0 || n >= std::size(b)) return {};
    std::error_code ec;
    for (fs::path d = fs::path(b).parent_path(); !d.empty(); d = d.parent_path()) { // (beside the program, or the source's own)
        if (fs::exists(d / "assets" / "bays" / "bays.net", ec)) return d / "assets" / "bays" / "bays.net";
        if (d == d.parent_path()) break;
    }
    return {};
}

const Net& net() {
    static const Net n = [] {
        Net r;
        const auto file = net_file();
        std::ifstream f(file, std::ios::binary);
        char head[8]{};
        const auto num = [&] {
            std::int32_t v = 0;
            f.read(reinterpret_cast<char*>(&v), 4);
            return v;
        };
        const auto halves = [&](std::vector<float>& to, std::size_t count) {
            std::vector<std::uint16_t> h(count);
            f.read(reinterpret_cast<char*>(h.data()), static_cast<std::streamsize>(count * 2));
            to.resize(count);
            std::transform(h.begin(), h.end(), to.begin(), half_of);
        };
        if (!f.read(head, 8) || std::memcmp(head, "FBAYS1", 6) != 0) {
            log::warn("routegen: assets/bays/bays.net is not there: no bus bays from the photo");
            return r;
        }
        const int layers = num();
        for (int i = 0; i < layers && i < 16 && f; ++i) {
            Net::Conv c;
            c.in = num(), c.out = num(), c.step = num();
            if (c.in < 1 || c.out < 1 || c.in > 512 || c.out > 512 || c.step < 1 || c.step > 2) return r;
            halves(c.w, static_cast<std::size_t>(c.in) * static_cast<std::size_t>(c.out) * 9);
            c.b.resize(static_cast<std::size_t>(c.out));
            f.read(reinterpret_cast<char*>(c.b.data()), static_cast<std::streamsize>(c.b.size() * 4));
            r.conv.push_back(std::move(c));
        }
        const int n_last = num();
        if (!f || r.conv.empty() || r.conv[0].in != 3 || n_last != r.conv.back().out * 6) return r;
        halves(r.last, static_cast<std::size_t>(n_last));
        f.read(reinterpret_cast<char*>(&r.bias), 4);
        r.ok = static_cast<bool>(f);
        return r;
    }();
    return n;
}

struct Planes { // c pictures of w x h, one after another
    int c = 0, h = 0, w = 0;
    std::vector<float> v;
};

Planes convolved(const Planes& x, const Net::Conv& k) {
    // (with a rim of noughts round each picture: no edge to look out for)
    const int rw = x.w + 2;
    std::vector<float> in(static_cast<std::size_t>(x.c) * static_cast<std::size_t>(rw) * static_cast<std::size_t>(x.h + 2), 0.f);
    const std::size_t plane = static_cast<std::size_t>(rw) * static_cast<std::size_t>(x.h + 2);
    for (int c = 0; c < x.c; ++c)
        for (int y = 0; y < x.h; ++y)
            std::copy_n(&x.v[static_cast<std::size_t>((c * x.h + y) * x.w)], x.w, &in[static_cast<std::size_t>(c) * plane + static_cast<std::size_t>((y + 1) * rw + 1)]);
    Planes o{k.out, (x.h + k.step - 1) / k.step, (x.w + k.step - 1) / k.step, {}};
    const std::size_t size = static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h);
    o.v.resize(static_cast<std::size_t>(o.c) * size);
    for (int c = 0; c < o.c; ++c) {
        float* to = &o.v[static_cast<std::size_t>(c) * size];
        std::fill_n(to, size, k.b[static_cast<std::size_t>(c)]);
        for (int i = 0; i < k.in; ++i) {
            const float* w = &k.w[static_cast<std::size_t>((c * k.in + i) * 9)];
            for (int y = 0; y < o.h; ++y) {
                const float* a = &in[static_cast<std::size_t>(i) * plane + static_cast<std::size_t>(y * k.step * rw)];
                const float *b = a + rw, *d = b + rw;
                float* t = to + static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w);
                if (k.step == 1)
                    for (int q = 0; q < o.w; ++q)
                        t[q] += w[0] * a[q] + w[1] * a[q + 1] + w[2] * a[q + 2] + w[3] * b[q] + w[4] * b[q + 1] + w[5] * b[q + 2] + w[6] * d[q] + w[7] * d[q + 1] + w[8] * d[q + 2];
                else
                    for (int q = 0; q < o.w; ++q) {
                        const int p = q * 2;
                        t[q] += w[0] * a[p] + w[1] * a[p + 1] + w[2] * a[p + 2] + w[3] * b[p] + w[4] * b[p + 1] + w[5] * b[p + 2] + w[6] * d[p] + w[7] * d[p + 1] + w[8] * d[p + 2];
                    }
            }
        }
        for (std::size_t q = 0; q < size; ++q) to[q] = (std::max)(to[q], 0.f);
    }
    return o;
}

float answer(const Net& n, Planes x) {
    for (const auto& k : n.conv) x = convolved(x, k);
    double sum = n.bias;
    for (int c = 0; c < x.c; ++c)
        for (int r = 0; r < 2; ++r)
            for (int s = 0; s < 3; ++s) { // the mean of each sixth of the picture
                const int y0 = r * x.h / 2, y1 = ((r + 1) * x.h + 1) / 2, x0 = s * x.w / 3, x1 = ((s + 1) * x.w + 2) / 3;
                double m = 0;
                for (int y = y0; y < y1; ++y)
                    for (int q = x0; q < x1; ++q) m += x.v[static_cast<std::size_t>((c * x.h + y) * x.w + q)];
                sum += m / ((y1 - y0) * (x1 - x0)) * n.last[static_cast<std::size_t>(c * 6 + r * 3 + s)];
            }
    return static_cast<float>(sum);
}

// ---- the photo ----

// where a place lies on the world's map at kZoom, in tiles
std::pair<double, double> tile_place(double lat, double lon) {
    const double n = static_cast<double>(1 << kZoom), r = lat * kPi / 180;
    return {(lon + 180) / 360 * n, (1 - std::asinh(std::tan(r)) / kPi) / 2 * n};
}

// `dir`: where the buses go; the stop's side is below. Empty: no photo.
std::vector<std::uint8_t> bay_photo(double lat, double lon, int dir, bool left_hand) {
    const auto [cx, cy] = tile_place(lat, lon);
    const double metre = (1 << kZoom) / (40075016.7 * std::cos(lat * kPi / 180)); // in tiles
    V2d u = dir_of_heading(dir);
    if (left_hand) u = u * -1.0;
    const V2d r = right_of(u);
    const auto place = [&](double x, double y) { // dots of the picture -> tiles
        const V2d m = u * ((x - kW / 2) * 0.25) + r * ((y - kH / 2) * 0.25);
        return std::pair{cx + m.x * metre, cy - m.y * metre};
    };
    std::map<std::pair<int, int>, Image> tiles;
    for (int y = 0; y <= kH; y += 12)
        for (int x = 0; x <= kW; x += 12) {
            const auto [a, b] = place(x, y);
            tiles[{static_cast<int>(std::floor(a)), static_cast<int>(std::floor(b))}];
        }
    for (auto& [k, im] : tiles) {
        wchar_t url[160];
        std::swprintf(url, std::size(url), L"https://mt%d.google.com/vt/lyrs=s&x=%d&y=%d&z=%d", (k.first + k.second) % 4, k.first, k.second, kZoom);
        for (int n = 0; n < 2 && !im.ok(); ++n) {
            if (n) std::this_thread::sleep_for(std::chrono::milliseconds(600));
            const auto got = http::http_get(url, kAgent);
            if (got.status == 200) im = load_image(got.body);
            else if (got.status == 404) break;
        }
        if (!im.ok()) return {};
    }
    const int side = tiles.begin()->second.w;
    const auto dot_at = [&](int x, int y) -> Rgb {
        const auto it = tiles.find({x >= 0 ? x / side : -1, y >= 0 ? y / side : -1});
        return it == tiles.end() || it->second.w != side ? Rgb{110, 110, 105} : it->second.at(x % side, y % side);
    };
    const auto weight = [](double t) { // (a cubic one, as the photos it learnt from were turned)
        t = std::fabs(t);
        return t < 1 ? (1.5 * t - 2.5) * t * t + 1 : t < 2 ? ((-0.5 * t + 2.5) * t - 4) * t + 2 : 0.0;
    };
    std::vector<std::uint8_t> out(static_cast<std::size_t>(kW * kH * 3));
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x) {
            const auto [a, b] = place(x + 0.5, y + 0.5);
            const double px = a * side - 0.5, py = b * side - 0.5;
            const int ix = static_cast<int>(std::floor(px)), iy = static_cast<int>(std::floor(py));
            double c[3]{};
            for (int j = -1; j <= 2; ++j)
                for (int i = -1; i <= 2; ++i) {
                    const double w = weight(px - ix - i) * weight(py - iy - j);
                    const Rgb q = dot_at(ix + i, iy + j);
                    c[0] += w * q.r, c[1] += w * q.g, c[2] += w * q.b;
                }
            for (int k = 0; k < 3; ++k) out[static_cast<std::size_t>((y * kW + x) * 3 + k)] = static_cast<std::uint8_t>((std::clamp)(c[k] + 0.5, 0.0, 255.0));
        }
    return out;
}

double metres_apart(double la, double lo, double lb, double lp) {
    return std::hypot((la - lb) * 110574.0, (lo - lp) * 111320.0 * std::cos(la * kPi / 180));
}
int turn_between(int a, int b) {
    const int d = std::abs(a - b) % 360;
    return d > 180 ? 360 - d : d;
}

} // namespace

float bay_net(const std::vector<std::uint8_t>& rgb) {
    const Net& n = net();
    if (!n.ok || rgb.size() != static_cast<std::size_t>(kW * kH * 3)) return std::numeric_limits<float>::quiet_NaN();
    Planes x{3, kInH, kInW, std::vector<float>(static_cast<std::size_t>(3 * kInH * kInW))};
    double sum = 0, sq = 0;
    for (int c = 0; c < 3; ++c)
        for (int j = 0; j < kInH; ++j)
            for (int i = 0; i < kInW; ++i) { // (its middle, 0.9 m nearer to the lanes)
                const auto at = [&](int y) { return rgb[static_cast<std::size_t>((y * kW + i + 24) * 3 + c)] / 255.f; };
                const float v = at(j + 12) * 0.6f + at(j + 13) * 0.4f;
                x.v[static_cast<std::size_t>((c * kInH + j) * kInW + i)] = v;
                sum += v, sq += static_cast<double>(v) * v;
            }
    const double count = static_cast<double>(x.v.size()), mean = sum / count, dev = std::sqrt((std::max)(0.0, (sq - sum * mean) / (count - 1))) + 0.03;
    for (float& v : x.v) v = static_cast<float>((v - mean) / dev);
    Planes y = x; // and seen in a mirror
    for (int r = 0; r < 3 * kInH; ++r) std::reverse(y.v.begin() + r * kInW, y.v.begin() + (r + 1) * kInW);
    return (answer(n, std::move(x)) + answer(n, std::move(y))) * 0.5f;
}

void add_bay_spots(std::vector<BaySpot>& to, const Frame& fr, const std::vector<V2d>& way, const std::vector<V2d>& stops, const std::vector<std::string>& names, bool left_hand) {
    if (way.size() < 2) return;
    std::vector<double> at(way.size(), 0.0);
    for (std::size_t i = 1; i < way.size(); ++i) at[i] = at[i - 1] + len(way[i] - way[i - 1]);
    const auto place = [&](double s) {
        s = (std::clamp)(s, 0.0, at.back());
        const auto i = (std::clamp)(static_cast<std::size_t>(std::upper_bound(at.begin(), at.end(), s) - at.begin()), std::size_t{1}, way.size() - 1);
        const double l = at[i] - at[i - 1];
        return way[i - 1] + (way[i] - way[i - 1]) * (l > 0 ? (s - at[i - 1]) / l : 0.0);
    };
    const double kerb = left_hand ? -1.0 : 1.0;
    for (std::size_t k = 0; k < stops.size(); ++k) {
        const V2d p = stops[k];
        double best = 40, s = 0, away = 0;
        V2d u;
        for (std::size_t i = 1; i < way.size(); ++i) {
            double t = 0;
            const double q = seg_dist(p, way[i - 1], way[i], &t);
            if (q >= best) continue;
            const double m = at[i - 1] + (at[i] - at[i - 1]) * t;
            const V2d d = norm(place(m + 12) - place(m - 12)); // (not by a bend of a metre)
            const double side = dot(p - place(m), right_of(d)) * kerb;
            const double cost = q + (side < -1 ? 15.0 : 0.0); // (the way back along the same street)
            if (cost < best && len(d) > 0.5) best = cost, s = m, u = d, away = side;
        }
        if (best >= 40) continue;
        BaySpot b;
        b.p = p;
        b.dir = (static_cast<int>(std::lround(heading_of(u))) + 360) % 360;
        fr.to_latlon(p, b.lat, b.lon);
        if (k < names.size()) b.name = names[k];
        // (a stop on the street's middle, or a timetable's that is only thereabouts: where its post would be)
        b.away = away >= 1.2 && away <= 14 ? away : -1;
        b.mid = b.away > 0 ? p : place(s) + right_of(u) * (kerb * 5.4);
        if (std::any_of(to.begin(), to.end(), [&](const BaySpot& o) { return len(o.p - p) < 12 && turn_between(o.dir, b.dir) < 60; })) continue;
        to.push_back(std::move(b));
    }
}

namespace {
const StopBay* nearest_bay(const std::vector<StopBay>& v, double lat, double lon, int dir, double within) {
    const StopBay* best = nullptr;
    for (const auto& m : v)
        if (const double d = metres_apart(lat, lon, m.lat, m.lon); d < within && turn_between(m.dir, dir) < 60) within = d, best = &m;
    return best;
}
constexpr double kSameStop = 20; // (a timetable's stop and the map's are some metres apart)
} // namespace

std::vector<StopBay> mapped_stop_bays(const OsmData& d, const Frame& fr, const std::vector<std::vector<V2d>>& ways, bool left_hand) {
    std::vector<std::int64_t> ids;
    for (const auto& [id, n] : d.nodes) {
        if (n.tags.empty() || tag(n.tags, "bus_bay").empty()) continue;
        const auto& pt = tag(n.tags, "public_transport");
        if (tag(n.tags, "highway") == "bus_stop" || pt == "platform" || pt == "stop_position") ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    const double kerb = left_hand ? -1.0 : 1.0;
    std::vector<StopBay> out;
    // how the streets through these places are drawn, degrees (two that meet there may be drawn against each other)
    std::unordered_map<std::int64_t, std::vector<int>> drawn;
    for (const auto id : ids) drawn[id];
    if (!ids.empty())
        for (const auto& [wid, w] : d.ways) {
            if (!drivable(w.tags) || tag(w.tags, "highway") == "service") continue;
            for (std::size_t i = 0; i < w.nodes.size(); ++i) {
                const auto at = drawn.find(w.nodes[i]);
                if (at == drawn.end()) continue;
                const auto a = d.nodes.find(w.nodes[i > 0 ? i - 1 : i]), b = d.nodes.find(w.nodes[i + 1 < w.nodes.size() ? i + 1 : i]);
                if (a == d.nodes.end() || b == d.nodes.end()) continue;
                const V2d s = fr.to_plane(b->second.lat, b->second.lon) - fr.to_plane(a->second.lat, a->second.lon);
                if (len(s) > 0.05) at->second.push_back((static_cast<int>(std::lround(heading_of(s))) + 360) % 360);
            }
        }
    for (const auto id : ids) {
        const auto& n = d.nodes.at(id);
        const V2d p = fr.to_plane(n.lat, n.lon);
        const auto& says = tag(n.tags, "bus_bay");
        int want = -1; // the way its buses go, where its side says it
        if (const auto& v = drawn[id]; !v.empty() && (says == "left" || says == "right") && std::all_of(v.begin(), v.end(), [&](int h) { return turn_between(h, v[0]) < 60; }))
            want = (says == "right") == !left_hand ? v[0] : (v[0] + 180) % 360;
        double best = 15, mid = 1.2;
        int dir = -1, on = -1;
        bool both = false; // (in the middle of a street with buses both ways: whose it is nobody says)
        for (const auto& w : ways)
            for (std::size_t i = 1; i < w.size(); ++i) {
                const V2d s = w[i] - w[i - 1];
                if (len(s) < 0.05) continue;
                const double q = seg_dist(p, w[i - 1], w[i]), side = dot(p - w[i - 1], right_of(norm(s))) * kerb;
                const int h = (static_cast<int>(std::lround(heading_of(s))) + 360) % 360;
                if (q < 1.2) {
                    if (want >= 0 && turn_between(want, h) >= 60) continue;
                    both = both || (on >= 0 && turn_between(on, h) >= 60);
                    if (q < mid || on < 0) mid = q, on = h;
                } else if (side > 0 && q < best) best = q, dir = h;
            }
        if (on >= 0) dir = both ? -1 : on;
        if (dir < 0) continue;
        StopBay b;
        b.lat = n.lat, b.lon = n.lon, b.dir = dir, b.is = says == "no" ? 4 : 3;
        if (const auto* o = nearest_bay(out, b.lat, b.lon, dir, kSameStop)) { // (its post and its place on the street)
            if (b.is == 3) out[static_cast<std::size_t>(o - out.data())].is = 3;
            continue;
        }
        out.push_back(b);
    }
    return out;
}

int add_stop_bays(RouteEdits& e, const std::vector<StopBay>& v) {
    int n = 0;
    for (const auto& b : v)
        if (b.is == 3 && !nearest_bay(e.stop_bays, b.lat, b.lon, b.dir, kSameStop)) e.stop_bays.push_back(b), ++n;
    return n;
}

void tell_mapped(BaySpot& s, const std::vector<StopBay>& v) {
    const auto* b = nearest_bay(v, s.lat, s.lon, s.dir, kSameStop);
    s.mapped = s.mapped || (b && b->is == 3);
    s.denied = b && b->is == 4 && !s.mapped;
}

const StopBay* bay_mark(const RouteEdits& e, double lat, double lon, int dir) {
    const StopBay* best = nullptr;
    double near_ = 12;
    for (const auto& m : e.stop_bays)
        if (const double d = metres_apart(lat, lon, m.lat, m.lon); d < near_ && turn_between(m.dir, dir) < 60) near_ = d, best = &m;
    return best;
}

bool has_bay(const BaySpot& s, const RouteEdits& e) {
    if (const auto* m = bay_mark(e, s.lat, s.lon, s.dir)) return m->is == 1 || m->is == 3;
    return s.mapped;
}

bool bay_idea(const BaySpot& s, const RouteEdits& e) {
    return s.score >= kBaySure && !s.mapped && !s.denied && !bay_mark(e, s.lat, s.lon, s.dir); // (NaN: no)
}

void mark_bay(RouteEdits& e, const BaySpot& s, bool on) {
    const auto* was = bay_mark(e, s.lat, s.lon, s.dir);
    const bool told = s.mapped || (was && was->is == 3);
    std::erase_if(e.stop_bays, [&](const StopBay& m) { return metres_apart(s.lat, s.lon, m.lat, m.lon) < 12 && turn_between(m.dir, s.dir) < 60; });
    if (told != on || (!on && s.score >= kBayMaybe)) e.stop_bays.push_back({s.lat, s.lon, s.dir, on ? 1 : 0});
}

bool look_at_bay(BaySpot& s, const fs::path& cache, bool left_hand) {
    double lat = s.lat, lon = s.lon;
    { // (the middle of the photo, from the stop's own place)
        const V2d m = s.mid - s.p;
        lat += m.y / 110574.0, lon += m.x / (111320.0 * std::cos(lat * kPi / 180));
    }
    char name[96];
    std::snprintf(name, sizeof(name), "%.5f_%.5f_%d_%d", lat, lon, (s.dir + 5) / 10 % 36, kNet);
    const std::string stem = name;
    const fs::path file = cache.empty() ? fs::path{} : cache / "bays" / (stem + ".txt"), seen = cache.empty() ? fs::path{} : cache / "bays" / (stem + ".jpg");
    float raw = std::numeric_limits<float>::quiet_NaN();
    std::error_code ec;
    if (std::ifstream f(file); !file.empty() && f && fs::exists(seen, ec)) {
        f.imbue(std::locale::classic());
        f >> raw;
        if (!f) raw = std::numeric_limits<float>::quiet_NaN();
    }
    if (std::isnan(raw)) {
        const auto photo = bay_photo(lat, lon, s.dir, left_hand);
        if (photo.empty()) return false;
        raw = bay_net(photo);
        if (std::isnan(raw)) return false;
        if (!file.empty()) {
            fs::create_directories(file.parent_path(), ec);
            Image im{kW, kH, photo};
            for (std::size_t i = 0; i < im.bgr.size(); i += 3) std::swap(im.bgr[i], im.bgr[i + 2]);
            (void)save_jpeg(seen, im);
            std::ofstream f(file, std::ios::binary);
            f.imbue(std::locale::classic());
            f << raw << '\n';
        }
    }
    if (fs::exists(seen, ec)) s.photo = seen;
    // the farther from the middle of the street its post is, the likelier
    s.score = raw + 0.45f * static_cast<float>((std::min)(s.away > 0 ? s.away : 5.4, 9.0));
    return true;
}

void look_at_bays(std::vector<BaySpot>& v, const fs::path& cache, bool left_hand, const std::function<bool()>& stop, const std::function<void(const BaySpot&, std::size_t, int)>& done) {
    std::atomic<std::size_t> next{0};
    std::atomic<int> missed{0};
    int ready = 0;
    std::mutex mu;
    std::vector<std::thread> th;
    for (std::size_t t = 0; t < (std::min)(v.size(), std::size_t{6}); ++t)
        th.emplace_back([&] {
            for (std::size_t i; (i = next++) < v.size();) {
                if ((stop && stop()) || missed > 12) return; // (no internet: not one by one to the end)
                BaySpot& s = v[i];
                try {
                    if (!look_at_bay(s, cache, left_hand)) ++missed;
                } catch (const std::exception& e) {
                    log::warn(std::string("routegen: a stop's photo: ") + e.what());
                }
                std::lock_guard<std::mutex> lk(mu);
                ++ready;
                if (done) done(s, i, ready);
            }
        });
    for (auto& t : th) t.join();
}

void BayJob::start(std::vector<BaySpot> v, const fs::path& cache, bool left_hand) {
    const int before = version();
    close();
    now_ = std::make_shared<Work>();
    now_->v = v;
    now_->version = before + 1;
    if (v.empty()) return;
    now_->busy = true;
    std::thread([w = now_, v = std::move(v), cache, left_hand]() mutable {
        look_at_bays(v, cache, left_hand, [&] { return w->stop.load(); }, [&](const BaySpot& s, std::size_t i, int) {
            std::lock_guard<std::mutex> lk(w->mu);
            w->v[i].score = s.score, w->v[i].photo = s.photo;
            ++w->version;
        });
        w->busy = false;
        ++w->version;
    }).detach();
}
void BayJob::close() {
    if (now_) now_->stop = true;
}
std::vector<BaySpot> BayJob::get() const {
    if (!now_) return {};
    std::lock_guard<std::mutex> lk(now_->mu);
    return now_->v;
}

// ---- the street made wider ----

namespace {

constexpr double kBehind = 17, kBefore = 5; // the straight part of a bay: a bus, and room to come in behind it; its front is at the post
constexpr double kDeep = 30;                // decimetres

struct Plan {
    std::vector<std::int64_t> way; // the street round it, by its places, in the direction the buses go
    V2d a, b;                      // from here to there
    double side = 1;               // 1: on the right of that direction
    bool both = false;             // and on the other one
    double taper = 8.5;            // what the street takes to get wider, half of it on each side of a and b
};

struct Cutter {
    OsmData& d;
    const Frame& fr;
    bool left_hand;
    std::map<EditSeg, std::int64_t> cut;            // a stretch -> the place put into it
    std::map<EditSeg, std::vector<std::int64_t>> of; // -> its ways
    std::unordered_map<std::int64_t, int> ends;      // streets that meet at a place

    bool pos(std::int64_t n, V2d& p) const {
        const auto it = d.nodes.find(n);
        if (it == d.nodes.end()) return false;
        p = fr.to_plane(it->second.lat, it->second.lon);
        return true;
    }
    void expand(std::int64_t a, std::int64_t b, std::vector<std::int64_t>& to) const { // without a
        if (const auto it = cut.find(edit_seg(a, b)); it != cut.end()) expand(a, it->second, to), expand(it->second, b, to);
        else to.push_back(b);
    }
    std::vector<std::int64_t> expanded(const std::vector<std::int64_t>& v) const {
        std::vector<std::int64_t> o;
        for (std::size_t i = 0; i < v.size(); ++i) i ? expand(v[i - 1], v[i], o) : o.push_back(v[0]);
        return o;
    }
    const OWay* way_of(std::int64_t a, std::int64_t b) const {
        const auto it = of.find(edit_seg(a, b));
        return it == of.end() ? nullptr : &d.ways.at(it->second.front());
    }
    static bool along(const OWay& w, std::int64_t a, std::int64_t b) {
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i)
            if (w.nodes[i] == a && w.nodes[i + 1] == b) return true;
        return false;
    }
    std::int64_t put_in(std::int64_t a, std::int64_t b, V2d p) {
        const EditSeg k = edit_seg(a, b);
        std::uint64_t h = 1469598103934665603ull; // (the same id every time the map is made)
        for (const std::uint64_t q : {static_cast<std::uint64_t>(k.first), static_cast<std::uint64_t>(k.second), static_cast<std::uint64_t>(std::llround(len(p - at(k.first)) * 10))})
            for (int i = 0; i < 64; i += 8) h = (h ^ ((q >> i) & 255)) * 1099511628211ull;
        std::int64_t id = kBayNode + static_cast<std::int64_t>(h & ((1ull << 59) - 1));
        while (d.nodes.count(id)) ++id;
        ONode n;
        fr.to_latlon(p, n.lat, n.lon);
        d.nodes.emplace(id, n);
        const auto ways = of[k];
        for (const auto w : ways) {
            auto& v = d.ways.at(w).nodes;
            for (std::size_t i = 0; i + 1 < v.size(); ++i)
                if (edit_seg(v[i], v[i + 1]) == k) v.insert(v.begin() + static_cast<std::ptrdiff_t>(++i), id);
        }
        of.erase(k);
        of[edit_seg(a, id)] = of[edit_seg(id, b)] = ways;
        cut[k] = id;
        ends[id] = 2;
        return id;
    }
    V2d at(std::int64_t n) const {
        V2d p;
        (void)pos(n, p);
        return p;
    }
};

struct Line { // places along a street, in metres
    std::vector<V2d> p;
    std::vector<double> s;
    explicit Line(const Cutter& c, const std::vector<std::int64_t>& v) {
        for (const auto n : v) p.push_back(c.at(n)), s.push_back(s.empty() ? 0.0 : s.back() + len(p.back() - p[p.size() - 2]));
    }
    [[nodiscard]] double where(V2d q, double* away = nullptr) const {
        double best = 1e18, r = 0;
        for (std::size_t i = 1; i < p.size(); ++i) {
            double t = 0;
            if (const double d = seg_dist(q, p[i - 1], p[i], &t); d < best) best = d, r = s[i - 1] + (s[i] - s[i - 1]) * t;
        }
        if (away) *away = best;
        return r;
    }
    [[nodiscard]] std::size_t piece(double q) const { // the one q lies on: from p[i - 1] to p[i]
        return (std::clamp)(static_cast<std::size_t>(std::upper_bound(s.begin(), s.end(), q) - s.begin()), std::size_t{1}, p.size() - 1);
    }
    [[nodiscard]] V2d place(double q) const {
        const auto i = piece(q);
        const double l = s[i] - s[i - 1];
        return p[i - 1] + (p[i] - p[i - 1]) * (l > 0 ? (std::clamp)((q - s[i - 1]) / l, 0.0, 1.0) : 0.0);
    }
    [[nodiscard]] V2d dir(double q) const { return norm(p[piece(q)] - p[piece(q) - 1]); }
};

} // namespace

void without_bay_nodes(std::vector<std::int64_t>& route) {
    std::erase_if(route, [](std::int64_t n) { return n >= kBayNode; });
}

int cut_bays(OsmData& d, const Frame& fr, std::vector<std::vector<std::int64_t>>& routes, RouteEdits& edits, const std::vector<StopBay>& marks, bool left_hand, int* left_out) {
    if (left_out) *left_out = 0;
    if (marks.empty()) return 0;
    Cutter c{d, fr, left_hand, {}, {}, {}};
    std::set<EditSeg> used, kept; // kept: a depot's own street is known by its two places
    for (const auto& r : routes)
        for (std::size_t i = 1; i < r.size(); ++i) used.insert(edit_seg(r[i - 1], r[i]));
    const auto keep = [&](const std::vector<std::int64_t>& v) {
        for (std::size_t i = 1; i < v.size(); ++i) kept.insert(edit_seg(v[i - 1], v[i]));
    };
    keep(edits.depot);
    for (const auto& [ref, v] : edits.line_depot) keep(v);
    for (const auto& v : edits.more_depots) keep(v);
    std::vector<std::int64_t> ids;
    for (const auto& [id, w] : d.ways)
        if (drivable(w.tags) && w.nodes.size() >= 2) ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    for (const auto id : ids) {
        const auto& w = d.ways.at(id);
        bool line = false;
        for (std::size_t i = 1; i < w.nodes.size(); ++i)
            if (const auto k = edit_seg(w.nodes[i - 1], w.nodes[i]); used.count(k)) c.of[k].push_back(id), line = true;
        if (!line && tag(w.tags, "highway") == "service") continue; // (a driveway: no crossing is made of it)
        for (std::size_t i = 0; i < w.nodes.size(); ++i) c.ends[w.nodes[i]] += i == 0 || i + 1 == w.nodes.size() ? 1 : 2;
    }
    const double kerb = left_hand ? -1.0 : 1.0;
    const auto fits = [&](const OWay* w) {
        if (!w) return false;
        const auto& h = tag(w->tags, "highway");
        if (h == "service" || h.ends_with("_link") || !tag(w->tags, "junction").empty()) return false;
        for (const char* k : {"bridge", "tunnel"})
            if (const auto& v = tag(w->tags, k); !v.empty() && v != "no") return false;
        const auto cls = classify_way(w->tags, left_hand);
        return cls.rank < 3 && !cls.bus_lane;
    };
    const auto alike = [&](const OWay* a, const OWay* b) { // (elsewhere the street changes by itself: no bay across that)
        for (const char* k : {"highway", "oneway", "lanes", "lanes:forward", "lanes:backward", "turn:lanes", "turn:lanes:forward", "turn:lanes:backward"})
            if (tag(a->tags, k) != tag(b->tags, k)) return false;
        return true;
    };
    // where a mark is: the route and its stretch
    struct Found {
        const std::vector<std::int64_t>* r = nullptr;
        std::size_t i = 0; // from (*r)[i - 1] to (*r)[i]
        double t = 0;
    };
    const auto find = [&](const StopBay& m) {
        Found f;
        const V2d p = fr.to_plane(m.lat, m.lon), u = dir_of_heading(m.dir);
        double best = 30;
        for (const auto& r : routes)
            for (std::size_t i = 1; i < r.size(); ++i) {
                V2d a, b;
                if (!c.pos(r[i - 1], a) || !c.pos(r[i], b) || len(b - a) < 0.05 || dot(norm(b - a), u) < 0.4) continue;
                double t = 0;
                const double q = seg_dist(p, a, b, &t) + (dot(p - a, right_of(norm(b - a))) * kerb < -2 ? 10.0 : 0.0);
                if (q < best) best = q, f = {&r, i, t};
            }
        return f;
    };
    int no_room = 0;
    std::vector<Plan> plans;
    for (const auto& m : marks) {
        const Found f = find(m);
        if (!f.r) continue;
        const auto& r = *f.r;
        const OWay* w = c.way_of(r[f.i - 1], r[f.i]);
        if (!w) continue;
        // on which side of its way as it is drawn
        const bool on_right = Cutter::along(*w, r[f.i - 1], r[f.i]) == (kerb > 0);
        const int bit = on_right ? 2 : 1, mapped = bay_of(w->tags, left_hand);
        if (m.is != 0 && m.is != 1 && m.is != 3) continue;
        if (m.is == 0) {
            if (!(mapped & bit)) continue;
            auto& t = d.ways.at(w->id).tags;
            std::erase_if(t, [](const auto& q) { return q.first == "bus_bay"; });
            if (mapped == 3) t.emplace_back("bus_bay", on_right ? "left" : "right");
            continue;
        }
        if (mapped & bit) continue; // (the whole of it has one already)
        if (!fits(w)) {
            ++no_room;
            continue;
        }
        Plan p;
        p.side = kerb;
        p.taper = 8.5 * (classify_way(w->tags, left_hand).rank >= 2 ? 1.5 : 1.0);
        // the street round it, as far as the next crossing each way
        p.way = {r[f.i - 1], r[f.i]};
        const double to_b = len(c.at(r[f.i]) - c.at(r[f.i - 1])) * (1 - f.t), to_a = len(c.at(r[f.i]) - c.at(r[f.i - 1])) * f.t;
        bool open_a = true, open_b = true; // (nothing ends there: the street was just not looked at any further)
        const auto stops_at = [&](std::int64_t n) { return c.ends[n] != 2; };
        double l = to_a;
        for (std::size_t i = f.i - 1;; --i) {
            if (stops_at(r[i]) || i == 0) open_a = false;
            if (!open_a || l > 110) break;
            const OWay* q = c.way_of(r[i - 1], r[i]);
            if (!fits(q) || !alike(q, w) || kept.count(edit_seg(r[i - 1], r[i])) || std::find(p.way.begin(), p.way.end(), r[i - 1]) != p.way.end()) {
                open_a = false;
                break;
            }
            l += len(c.at(r[i]) - c.at(r[i - 1]));
            p.way.insert(p.way.begin(), r[i - 1]);
        }
        l = to_b;
        for (std::size_t i = f.i;; ++i) {
            if (stops_at(r[i]) || i + 1 == r.size()) open_b = false;
            if (!open_b || l > 110) break;
            const OWay* q = c.way_of(r[i], r[i + 1]);
            if (!fits(q) || !alike(q, w) || kept.count(edit_seg(r[i], r[i + 1])) || std::find(p.way.begin(), p.way.end(), r[i + 1]) != p.way.end()) {
                open_b = false;
                break;
            }
            l += len(c.at(r[i + 1]) - c.at(r[i]));
            p.way.push_back(r[i + 1]);
        }
        if (kept.count(edit_seg(r[f.i - 1], r[f.i]))) {
            ++no_room;
            continue;
        }
        const Line line(c, p.way);
        const double all = line.s.back(), s0 = line.where(fr.to_plane(m.lat, m.lon)), least = p.taper + 14; // (what is left between a bay and a crossing)
        double a = s0 - kBehind - p.taper, b = s0 + kBefore + p.taper;
        // it reaches the crossing where it nearly would; where there is none it goes no further than the street was looked at
        const auto settle = [&] {
            if (a < (open_a ? 0.0 : least)) a = 0;
            if (b > all - (open_b ? 0.0 : least)) b = all;
        };
        const auto straight = [&] { return (b - (b >= all && !open_b ? 9.0 : p.taper)) - (a + (a <= 0 && !open_a ? 9.0 : p.taper)); };
        settle();
        if (const double lack = 16 - straight(); lack > 0) {
            if (b < all) b += lack;
            else a -= lack;
            settle();
        }
        if (straight() < 13) {
            ++no_room;
            continue;
        }
        p.a = line.place(a), p.b = line.place(b);
        plans.push_back(std::move(p));
    }
    // Two of them over each other or one right behind the other: one longer bay on the same side, one on both where they
    // face each other, else they meet half way and the street goes over from one to the other.
    for (bool again = true; again;) {
        again = false;
        for (std::size_t j = 0; j < plans.size() && !again; ++j)
            for (std::size_t k = 0; k < plans.size() && !again; ++k) {
                if (j == k) continue;
                auto &p = plans[j], &q = plans[k];
                const Line lp(c, p.way), lq(c, q.way);
                const double a = lp.where(p.a), b = lp.where(p.b), qa = lq.where(q.a), qb = lq.where(q.b);
                double lo = 1e18, hi = -1e18;
                V2d u;
                for (double s = qa; s < qb + 1; s += 1) {
                    double away = 0;
                    const V2d at = lq.place((std::min)(s, qb));
                    if (const double w = lp.where(at, &away); away < 0.3) lo = (std::min)(lo, w), hi = (std::max)(hi, w), u = lq.dir((std::min)(s, qb));
                }
                if (hi < lo) continue;
                const double over = (std::min)(b, hi) - (std::max)(a, lo), close = 2 * (std::max)(p.taper, q.taper) + 6;
                if (over < -close || (std::fabs(over) < 0.05 && !(p.both || q.both) && hi - lo > 1)) continue; // (they meet already)
                const bool same = (dot(u, lp.dir((lo + hi) / 2)) > 0) == (p.side == q.side);
                const double first = (std::min)(a, lo), last = (std::max)(b, hi);
                if (same || over > 10 || p.both || q.both) {
                    p.a = lp.place(first), p.b = lp.place(last);
                    p.both = p.both || q.both || !same;
                    p.taper = (std::max)(p.taper, q.taper);
                    plans.erase(plans.begin() + static_cast<std::ptrdiff_t>(k));
                } else {
                    const V2d m = lp.place(((std::min)(b, hi) + (std::max)(a, lo)) / 2);
                    const bool after = lo + hi > a + b; // (the other one lies further on)
                    (after ? p.b : p.a) = m;
                    (lq.where(after ? lp.place(hi) : lp.place(lo)) > (qa + qb) / 2 ? q.a : q.b) = m;
                    continue; // (this pair is done; nothing of it moves again)
                }
                again = true;
            }
    }
    int made = 0;
    for (const auto& p : plans) {
        const auto put = [&](double off, V2d from) { // the place `off` metres on from there; what it is called
            const auto v = c.expanded(p.way);
            const Line l(c, v);
            const double s = (std::clamp)(l.where(from) + off, 0.0, l.s.back());
            for (std::size_t i = 0; i < v.size(); ++i)
                if (std::fabs(l.s[i] - s) < 1.0) return v[i];
            const auto i = l.piece(s);
            return c.put_in(v[i - 1], v[i], l.place(s));
        };
        const auto a = put(0, p.a), b = put(0, p.b);
        if (a == b) continue;
        // Its street's middle moves half as far as it gets wider: the lanes go straight on, and so does the other kerb.
        const auto v0 = c.expanded(p.way);
        const auto i0 = static_cast<std::size_t>(std::find(v0.begin(), v0.end(), a) - v0.begin());
        const OWay* w = i0 + 1 < v0.size() ? c.way_of(v0[i0], v0[i0 + 1]) : nullptr;
        if (!w) continue;
        const bool right = Cutter::along(*w, v0[i0], v0[i0 + 1]) == (p.side > 0);
        const auto cls = classify_way(w->tags, left_hand);
        const double off = p.both ? 0.0 : (std::max)(0.0, kDeep - (right ? cls.park_r_dm : cls.park_l_dm)) * 0.05;
        // (well inside the taper: where the wide part begins the street has to run straight already, or its curve swings out)
        if (off > 0.05) (void)put(p.taper * 0.5, p.a), (void)put(-p.taper * 0.5, p.b);
        const auto v = c.expanded(p.way);
        const Line l(c, v);
        const auto ia = static_cast<std::size_t>(std::find(v.begin(), v.end(), a) - v.begin()), ib = static_cast<std::size_t>(std::find(v.begin(), v.end(), b) - v.begin());
        for (std::size_t i = ia + 1; i < ib; ++i) {
            const V2d q = l.p[i] + right_of(norm(l.p[i + 1] - l.p[i - 1])) * (off * p.side);
            auto& n = d.nodes.at(v[i]);
            fr.to_latlon(q, n.lat, n.lon);
        }
        for (std::size_t i = ia; i < ib; ++i) {
            const bool fwd = v[i] < v[i + 1];
            const int bits = p.both ? 3 : (p.side > 0) == fwd ? 2 : 1;
            d.bays[edit_seg(v[i], v[i + 1])] |= bits;
        }
        made += p.both ? 2 : 1;
    }
    if (left_out) *left_out = no_room;
    if (c.cut.empty()) return made;
    for (auto& r : routes) r = c.expanded(r);
    for (auto* s : {&edits.add, &edits.drop, &edits.no_house}) {
        std::set<EditSeg> o;
        for (const auto& k : *s) {
            std::vector<std::int64_t> v{k.first};
            c.expand(k.first, k.second, v);
            for (std::size_t i = 1; i < v.size(); ++i) o.insert(edit_seg(v[i - 1], v[i]));
        }
        *s = std::move(o);
    }
    return made;
}

} // namespace omsi::routegen
