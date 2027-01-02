// OpenStreetMap out of a file: Geofabrik's daily extracts (download.geofabrik.de), one per country, state or province. The
// smallest one that has the whole map is offered, downloaded once and only when asked for, and read when no server answers.
// The .osm.pbf format: blobs of deflated protobuf, nodes first, then ways, then relations, each sorted by number.
#include "omsi/path_utf8.hpp"
#include "routegen/local_region.hpp"

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "ui/i18n.hpp"
#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <set>
#include <string_view>
#include <thread>
#include <unordered_set>

namespace omsi::routegen {

namespace fs = std::filesystem;
using ui::i18n::tr_lit;

namespace {

constexpr const wchar_t* kUa = L"User-Agent: Feditor (OMSI map editor)\r\n";
constexpr const char* kIndex = "https://download.geofabrik.de/index-v1.json";

// ---- which region ----

struct Region {
    std::string id, name, url;
    std::vector<std::vector<std::pair<double, double>>> rings; // lon, lat
    double area = 0;
    [[nodiscard]] bool has(double lat, double lon) const { // (a hole is one ring more: even and odd)
        bool in = false;
        for (const auto& r : rings)
            for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
                if ((r[i].second > lat) != (r[j].second > lat) && lon < (r[j].first - r[i].first) * (lat - r[i].second) / (r[j].second - r[i].second) + r[i].first) in = !in;
        return in;
    }
    [[nodiscard]] bool has(const std::vector<Box>& v) const {
        return !v.empty() && std::all_of(v.begin(), v.end(), [&](const Box& b) { return has(b.s, b.w) && has(b.s, b.e) && has(b.n, b.w) && has(b.n, b.e); });
    }
};

std::string text_after(const std::string& s, std::size_t from, std::size_t to, const char* key) {
    const auto k = s.find(key, from);
    if (k == std::string::npos || k >= to) return {};
    const auto a = s.find('"', s.find(':', k + std::char_traits<char>::length(key)) + 1);
    if (a == std::string::npos) return {};
    std::string o;
    for (std::size_t i = a + 1; i < to && s[i] != '"'; ++i) {
        if (s[i] == '\\' && i + 1 < to) ++i;
        o += s[i];
    }
    return o;
}

std::vector<Region> parse_index(const std::string& s) {
    std::vector<Region> v;
    const std::string mark = "\"Feature\"";
    for (std::size_t a = s.find(mark); a != std::string::npos;) {
        const std::size_t b = (std::min)(s.find(mark, a + mark.size()), s.size());
        Region r;
        r.id = text_after(s, a, b, "\"id\"");
        r.name = text_after(s, a, b, "\"name\"");
        r.url = text_after(s, a, b, "\"pbf\"");
        for (std::size_t i; (i = r.name.find("<br")) != std::string::npos;) r.name.erase(i, r.name.find('>', i) == std::string::npos ? std::string::npos : r.name.find('>', i) - i + 1);
        std::size_t i = s.find("\"coordinates\"", a);
        if (i < b && !r.id.empty() && r.url.rfind("https://download.geofabrik.de/", 0) == 0) {
            i = s.find('[', i);
            std::vector<std::pair<double, double>> ring;
            for (int depth = 0; i < b; ++i) {
                const char c = s[i];
                if (c == '[') ++depth;
                else if (c == ']') {
                    --depth;
                    if (s[i - 1] == ']' || (i > 1 && s[i - 1] == ' ' && s[i - 2] == ']'))
                        if (ring.size() > 2) r.rings.push_back(std::move(ring)), ring.clear();
                    if (depth == 0) break;
                } else if (c == '-' || (c >= '0' && c <= '9')) {
                    char* end = nullptr;
                    const double x = std::strtod(s.c_str() + i, &end);
                    while (*end == ',' || *end == ' ') ++end;
                    const double y = std::strtod(end, &end);
                    ring.emplace_back(x, y);
                    i = static_cast<std::size_t>(end - s.c_str()) - 1;
                }
            }
            for (const auto& g : r.rings) {
                double t = 0;
                for (std::size_t k = 0, j = g.size() - 1; k < g.size(); j = k++) t += g[j].first * g[k].second - g[k].first * g[j].second;
                r.area += std::fabs(t) / 2;
            }
            if (!r.rings.empty()) v.push_back(std::move(r));
        }
        a = b < s.size() ? b : std::string::npos;
    }
    std::sort(v.begin(), v.end(), [](const Region& x, const Region& y) { return x.area < y.area; });
    return v;
}

std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

fs::path folder(const fs::path& cache) { return cache / "regiones"; }
fs::path file_of(const fs::path& cache, const Region& r) {
    std::string n = r.id;
    for (char& c : n)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-') c = '_';
    return folder(cache) / (n + ".osm.pbf");
}

// online: the list is fetched when it is missing or older than two months
std::vector<Region> regions(const fs::path& cache, bool online) {
    static std::mutex mu;
    static std::vector<Region> known;
    static fs::path of;
    std::lock_guard<std::mutex> lk(mu);
    const auto f = folder(cache) / "lista.json";
    std::error_code ec;
    const bool here = fs::exists(f, ec);
    if (online && (!here || fs::file_time_type::clock::now() - fs::last_write_time(f, ec) > std::chrono::hours(24 * 60))) {
        const auto r = http::http_get(std::wstring(kIndex, kIndex + std::char_traits<char>::length(kIndex)), kUa);
        const std::string t(r.body.begin(), r.body.end());
        if (auto v = r.status == 200 ? parse_index(t) : std::vector<Region>{}; v.size() > 100) {
            fs::create_directories(folder(cache), ec);
            std::ofstream(f, std::ios::binary) << t;
            known = std::move(v), of = f;
        }
    }
    if (of != f || known.empty()) known = parse_index(read_all(f)), of = f;
    return known;
}

fs::path kept_for(const fs::path& cache, const std::vector<Box>& boxes) {
    std::error_code ec;
    if (cache.empty() || !fs::exists(folder(cache), ec)) return {};
    for (const auto& r : regions(cache, false))
        if (const auto f = file_of(cache, r); fs::exists(f, ec) && r.has(boxes)) return f;
    return {};
}

// ---- the file ----

struct Pb { // one protobuf message being read
    const std::uint8_t *p, *e;
    std::uint32_t field = 0, wire = 0;
    std::uint64_t num = 0;
    std::string_view bytes;
    Pb(const void* a, std::size_t n) : p(static_cast<const std::uint8_t*>(a)), e(p + n) {}
    explicit Pb(std::string_view s) : Pb(s.data(), s.size()) {}
    std::uint64_t varint() {
        std::uint64_t v = 0;
        for (int k = 0; p < e && k < 64; k += 7) {
            const std::uint8_t c = *p++;
            v |= static_cast<std::uint64_t>(c & 0x7F) << k;
            if (!(c & 0x80)) return v;
        }
        p = e;
        return v;
    }
    std::int64_t zig() {
        const std::uint64_t v = varint();
        return static_cast<std::int64_t>(v >> 1) ^ -static_cast<std::int64_t>(v & 1);
    }
    bool next() {
        if (p >= e) return false;
        const std::uint64_t k = varint();
        field = static_cast<std::uint32_t>(k >> 3), wire = static_cast<std::uint32_t>(k & 7);
        if (wire == 0) num = varint();
        else if (wire == 2) {
            const std::uint64_t n = varint();
            if (n > static_cast<std::uint64_t>(e - p)) return p = e, false;
            bytes = {reinterpret_cast<const char*>(p), static_cast<std::size_t>(n)};
            p += n;
        } else if (wire == 1 || wire == 5) {
            const std::ptrdiff_t n = wire == 1 ? 8 : 4;
            if (e - p < n) return p = e, false;
            p += n;
        } else return p = e, false;
        return true;
    }
    [[nodiscard]] bool more() const { return p < e; }
};

struct Blob {
    std::uint64_t at = 0;
    std::uint32_t size = 0;
    bool nodes = false, ways = false, rels = false, read = false; // what it has (after the first time it is read)
    std::int64_t lo = INT64_MAX, hi = INT64_MIN;                  // the numbers in it
};

struct Block {
    std::string raw;
    std::vector<std::string_view> str, groups;
    std::int64_t gran = 100, lat0 = 0, lon0 = 0;
    [[nodiscard]] double lat(std::int64_t v) const { return 1e-9 * static_cast<double>(lat0 + gran * v); }
    [[nodiscard]] double lon(std::int64_t v) const { return 1e-9 * static_cast<double>(lon0 + gran * v); }
    [[nodiscard]] std::string_view s(std::uint64_t i) const { return i < str.size() ? str[static_cast<std::size_t>(i)] : std::string_view{}; }
};

struct File {
    fs::path path;
    std::vector<Blob> blobs;
    std::string err;
    explicit File(const fs::path& f) : path(f) {
        std::ifstream in(f, std::ios::binary);
        std::error_code ec;
        const std::uint64_t whole = fs::file_size(f, ec);
        bool head = false;
        for (std::uint64_t at = 0; !ec && at + 4 < whole;) {
            std::uint8_t n4[4]{};
            in.seekg(static_cast<std::streamoff>(at));
            in.read(reinterpret_cast<char*>(n4), 4);
            const std::uint32_t n = static_cast<std::uint32_t>(n4[0]) << 24 | n4[1] << 16 | n4[2] << 8 | n4[3];
            if (!in || n > 65536) {
                err = "blob header";
                return;
            }
            std::string h(n, '\0');
            in.read(h.data(), n);
            std::uint64_t size = 0;
            std::string_view type;
            for (Pb m(h); m.next();)
                if (m.field == 1) type = m.bytes;
                else if (m.field == 3) size = m.num;
            at += 4 + n;
            if (!in || !size || size > (64u << 20) || at + size > whole) {
                err = "blob size";
                return;
            }
            if (type == "OSMHeader") head = true;
            if (type == "OSMData") {
                Blob b;
                b.at = at, b.size = static_cast<std::uint32_t>(size);
                blobs.push_back(b);
            }
            at += size;
        }
        if (!head || blobs.empty()) err = "no header";
    }
    [[nodiscard]] bool load(std::ifstream& in, const Blob& b, Block& o) const {
        std::string z(b.size, '\0');
        in.clear();
        in.seekg(static_cast<std::streamoff>(b.at));
        in.read(z.data(), b.size);
        if (!in) return false;
        std::string_view raw, zip;
        std::uint64_t size = 0;
        for (Pb m(z); m.next();)
            if (m.field == 1) raw = m.bytes;
            else if (m.field == 2) size = m.num;
            else if (m.field == 3) zip = m.bytes;
        if (!raw.empty()) o.raw = raw;
        else {
            if (zip.empty() || size > (64u << 20)) return false;
            o.raw.resize(static_cast<std::size_t>(size));
            auto n = static_cast<mz_ulong>(size);
            if (mz_uncompress(reinterpret_cast<unsigned char*>(o.raw.data()), &n, reinterpret_cast<const unsigned char*>(zip.data()), static_cast<mz_ulong>(zip.size())) != MZ_OK || n != size) return false;
        }
        o.str.clear(), o.groups.clear();
        o.gran = 100, o.lat0 = o.lon0 = 0;
        for (Pb m(o.raw); m.next();)
            if (m.field == 1) {
                for (Pb s(m.bytes); s.next();)
                    if (s.field == 1) o.str.push_back(s.bytes);
            } else if (m.field == 2) o.groups.push_back(m.bytes);
            else if (m.field == 17) o.gran = static_cast<std::int64_t>(m.num);
            else if (m.field == 19) o.lat0 = static_cast<std::int64_t>(m.num);
            else if (m.field == 20) o.lon0 = static_cast<std::int64_t>(m.num);
        return true;
    }
    // Every blob `want` says, several at a time. do_it(blob, its contents, which thread)
    bool each(const std::function<bool(const Blob&)>& want, const std::function<void(Blob&, const Block&)>& do_it, const Job* job) {
        std::atomic<std::size_t> next{0};
        std::atomic<bool> ok{true};
        std::vector<std::thread> th;
        const unsigned n = std::clamp(std::thread::hardware_concurrency(), 2u, 12u) - 1;
        for (unsigned t = 0; t < n; ++t)
            th.emplace_back([&] {
                try {
                    std::ifstream in(path, std::ios::binary);
                    Block b;
                    for (std::size_t i; ok && (i = next++) < blobs.size();) {
                        if (job && job->cancelled()) ok = false;
                        else if (!want(blobs[i])) continue;
                        else if (!load(in, blobs[i], b)) ok = false;
                        else do_it(blobs[i], b);
                    }
                } catch (const std::exception&) {
                    ok = false;
                }
            });
        for (auto& t : th) t.join();
        return ok;
    }
};

using NodeFn = std::function<void(std::int64_t, double, double, const std::function<void(Tags&)>&)>;
void read_nodes(const Block& b, Blob& blob, const NodeFn& fn) {
    for (const auto g : b.groups)
        for (Pb m(g); m.next();) {
            if (m.field == 1) { // a node by itself
                std::int64_t id = 0, la = 0, lo = 0;
                std::string_view k, v;
                for (Pb n(m.bytes); n.next();) {
                    const auto z = static_cast<std::int64_t>(n.num >> 1) ^ -static_cast<std::int64_t>(n.num & 1);
                    if (n.field == 1) id = z;
                    else if (n.field == 2) k = n.bytes;
                    else if (n.field == 3) v = n.bytes;
                    else if (n.field == 8) la = z;
                    else if (n.field == 9) lo = z;
                }
                blob.nodes = true, blob.lo = (std::min)(blob.lo, id), blob.hi = (std::max)(blob.hi, id);
                fn(id, b.lat(la), b.lon(lo), [&](Tags& t) {
                    for (Pb a(k), c(v); a.more() && c.more();) {
                        const auto x = b.s(a.varint());
                        t.emplace_back(x, b.s(c.varint()));
                    }
                });
            } else if (m.field == 2) { // many, each as its difference from the one before
                std::string_view ids, las, los, kvs;
                for (Pb n(m.bytes); n.next();)
                    if (n.field == 1) ids = n.bytes;
                    else if (n.field == 8) las = n.bytes;
                    else if (n.field == 9) los = n.bytes;
                    else if (n.field == 10) kvs = n.bytes;
                Pb i(ids), a(las), o(los), kv(kvs);
                std::int64_t id = 0, la = 0, lo = 0;
                blob.nodes = blob.nodes || i.more();
                while (i.more()) {
                    id += i.zig(), la += a.zig(), lo += o.zig();
                    blob.lo = (std::min)(blob.lo, id), blob.hi = (std::max)(blob.hi, id);
                    const Pb mine = kv;
                    for (std::uint64_t k; kv.more() && (k = kv.varint()) != 0;) (void)kv.varint();
                    fn(id, b.lat(la), b.lon(lo), [&](Tags& t) {
                        Pb q = mine;
                        for (std::uint64_t k; q.more() && (k = q.varint()) != 0;) {
                            const auto x = b.s(k);
                            t.emplace_back(x, b.s(q.varint()));
                        }
                    });
                }
            }
        }
}
void read_ways(const Block& b, Blob& blob, const std::function<void(OWay&)>& fn) {
    for (const auto g : b.groups)
        for (Pb m(g); m.next();) {
            if (m.field != 3) continue;
            OWay w;
            std::string_view k, v, r;
            for (Pb n(m.bytes); n.next();)
                if (n.field == 1) w.id = static_cast<std::int64_t>(n.num);
                else if (n.field == 2) k = n.bytes;
                else if (n.field == 3) v = n.bytes;
                else if (n.field == 8) r = n.bytes;
            std::int64_t id = 0;
            for (Pb q(r); q.more();) w.nodes.push_back(id += q.zig());
            for (Pb a(k), c(v); a.more() && c.more();) {
                const auto x = b.s(a.varint());
                w.tags.emplace_back(x, b.s(c.varint()));
            }
            blob.ways = true, blob.lo = (std::min)(blob.lo, w.id), blob.hi = (std::max)(blob.hi, w.id);
            fn(w);
        }
}
void read_rels(const Block& b, Blob& blob, const std::function<void(ORelation&)>& fn) {
    for (const auto g : b.groups)
        for (Pb m(g); m.next();) {
            if (m.field != 4) continue;
            ORelation w;
            std::string_view k, v, role, ref, type;
            for (Pb n(m.bytes); n.next();)
                if (n.field == 1) w.id = static_cast<std::int64_t>(n.num);
                else if (n.field == 2) k = n.bytes;
                else if (n.field == 3) v = n.bytes;
                else if (n.field == 8) role = n.bytes;
                else if (n.field == 9) ref = n.bytes;
                else if (n.field == 10) type = n.bytes;
            std::int64_t id = 0;
            for (Pb r(role), q(ref), t(type); q.more();) {
                OMember x;
                x.ref = id += q.zig();
                x.role = b.s(r.varint());
                const auto y = t.varint();
                x.type = y == 0 ? 'n' : y == 1 ? 'w' : 'r';
                w.members.push_back(std::move(x));
            }
            for (Pb a(k), c(v); a.more() && c.more();) {
                const auto x = b.s(a.varint());
                w.tags.emplace_back(x, b.s(c.varint()));
            }
            blob.rels = true, blob.lo = (std::min)(blob.lo, w.id), blob.hi = (std::max)(blob.hi, w.id);
            fn(w);
        }
}

// ---- what is taken out of it: the same as fetch_features asks for (osm_data.cpp; a change there goes here too) ----

bool one_of(const std::string& v, std::initializer_list<const char*> l) {
    return !v.empty() && std::any_of(l.begin(), l.end(), [&](const char* x) { return v == x; });
}
bool any_kind(const Tags& t) { // (nw / nwr of the question)
    return !tag(t, "traffic_calming").empty() || tag(t, "tourism") == "artwork" || tag(t, "man_made") == "tower" || tag(t, "amenity") == "bus_depot" || tag(t, "landuse") == "depot" ||
           tag(t, "industrial").find("depot") != std::string::npos;
}
bool want_node(const Tags& t) {
    return any_kind(t) || tag(t, "railway") == "tram_stop" || one_of(tag(t, "railway"), {"station", "halt", "stop", "subway_entrance", "train_station_entrance"}) || tag(t, "leisure") == "beach_resort" || tag(t, "natural") == "tree" || one_of(tag(t, "historic"), {"monument", "memorial"}) || !tag(t, "crossing").empty() || !tag(t, "shop").empty() ||
           one_of(tag(t, "highway"), {"crossing", "traffic_signals", "bus_stop", "street_lamp", "stop", "give_way"}) ||
           one_of(tag(t, "amenity"), {"bench", "waste_basket", "waste_disposal", "recycling", "fountain", "restaurant", "cafe", "bar", "fast_food", "pharmacy", "bank", "ice_cream"});
}
bool want_way(const Tags& t) {
    return any_kind(t) || !tag(t, "highway").empty() || tag(t, "public_transport") == "platform" || tag(t, "amenity") == "bus_station" || one_of(tag(t, "landuse"), {"construction", "brownfield"}) || !tag(t, "building").empty() ||
           one_of(tag(t, "natural"), {"wood", "water", "tree_row", "scrub", "coastline", "grassland", "heath", "beach", "sand", "shingle", "dune", "bare_rock"}) ||
           one_of(tag(t, "landuse"), {"grass", "forest", "recreation_ground", "village_green", "residential", "farmland", "meadow", "cemetery", "basin", "reservoir", "flowerbed"}) ||
           one_of(tag(t, "leisure"), {"park", "garden", "pitch", "playground", "schoolyard", "common", "dog_park", "recreation_ground", "nature_reserve", "golf_course", "beach_resort"}) ||
           one_of(tag(t, "amenity"), {"parking", "school", "grave_yard", "fountain"}) || one_of(tag(t, "tourism"), {"camp_site", "caravan_site"}) || tag(t, "place") == "square" ||
           one_of(tag(t, "waterway"), {"riverbank", "dock", "river", "canal", "stream", "drain", "ditch"}) || one_of(tag(t, "man_made"), {"pier", "breakwater", "groyne"}) ||
           one_of(tag(t, "railway"), {"rail", "light_rail", "tram", "narrow_gauge", "monorail", "subway", "platform", "platform_edge"}) || tag(t, "barrier") == "kerb" || tag(t, "area:highway") == "traffic_island" || tag(t, "depot") == "bus" ||
           one_of(tag(t, "historic"), {"monument", "memorial"});
}
bool want_area(const ORelation& r) { // a relation taken with all its ways
    const auto& t = r.tags;
    if (tag(t, "tourism") == "artwork") return true;
    if (tag(t, "type") != "multipolygon") return false;
    if (const auto& b = tag(t, "building"); b == "train_station" || (!b.empty() && r.members.size() < 40)) return true;
    return one_of(tag(t, "tourism"), {"camp_site", "caravan_site"}) || (tag(t, "natural") == "water" && r.members.size() < 160) ||
           (one_of(tag(t, "natural"), {"wood", "scrub", "grassland", "beach", "sand", "shingle", "bare_rock"}) && r.members.size() < 60) ||
           (one_of(tag(t, "landuse"), {"grass", "forest"}) && r.members.size() < 60) || one_of(tag(t, "leisure"), {"park", "garden", "pitch", "playground", "common", "recreation_ground"}) ||
           one_of(tag(t, "landuse"), {"cemetery", "recreation_ground", "village_green"}) || tag(t, "place") == "square" || one_of(tag(t, "amenity"), {"parking", "school", "grave_yard"});
}
bool want_line(const ORelation& r) { // a relation of the streets taken by itself
    return tag(r.tags, "type") == "restriction" || (tag(r.tags, "type") == "route" && one_of(tag(r.tags, "route"), {"bus", "trolleybus", "minibus"}));
}

bool inside(const Box& b, double la, double lo) { return la >= b.s && la <= b.n && lo >= b.w && lo <= b.e; }
bool crosses(const Box& b, double la, double lo, double la2, double lo2) {
    double t0 = 0, t1 = 1;
    const double dy = la2 - la, dx = lo2 - lo;
    for (const auto& [p, q] : {std::pair{-dx, lo - b.w}, std::pair{dx, b.e - lo}, std::pair{-dy, la - b.s}, std::pair{dy, b.n - la}}) {
        if (p == 0) {
            if (q < 0) return false;
            continue;
        }
        const double r = q / p;
        if (p < 0) t0 = (std::max)(t0, r);
        else t1 = (std::min)(t1, r);
        if (t0 > t1) return false;
    }
    return true;
}

// the ways and nodes that something taken names and that were not taken themselves
bool complete(File& f, OsmData& d, const std::unordered_set<std::int64_t>& rels, const std::unordered_map<std::int64_t, std::pair<double, double>>& near_, const Job* job) {
    std::mutex mu;
    std::vector<std::int64_t> miss;
    for (const auto id : rels)
        for (const auto& m : d.rels[id].members)
            if (m.type == 'w' && !d.ways.count(m.ref)) miss.push_back(m.ref);
    const auto tidy = [&] { std::sort(miss.begin(), miss.end()), miss.erase(std::unique(miss.begin(), miss.end()), miss.end()); };
    const auto in_blob = [&](const Blob& b) {
        const auto i = std::lower_bound(miss.begin(), miss.end(), b.lo);
        return i != miss.end() && *i <= b.hi;
    };
    tidy();
    if (!miss.empty() && !f.each([&](const Blob& b) { return b.ways && in_blob(b); },
                                 [&](Blob& b, const Block& k) {
                                     Blob spare = b;
                                     read_ways(k, spare, [&](OWay& w) {
                                         if (!std::binary_search(miss.begin(), miss.end(), w.id)) return;
                                         std::lock_guard<std::mutex> lk(mu);
                                         d.ways[w.id] = std::move(w);
                                     });
                                 }, job)) return false;
    miss.clear();
    const auto need = [&](std::int64_t n) {
        if (d.nodes.count(n)) return;
        if (const auto i = near_.find(n); i != near_.end()) d.nodes[n].lat = i->second.first, d.nodes[n].lon = i->second.second;
        else miss.push_back(n);
    };
    for (const auto& [id, w] : d.ways)
        for (const auto n : w.nodes) need(n);
    for (const auto id : rels)
        for (const auto& m : d.rels[id].members)
            if (m.type == 'n') need(m.ref);
    tidy();
    return miss.empty() || f.each([&](const Blob& b) { return b.nodes && in_blob(b); },
                                  [&](Blob& b, const Block& k) {
                                      Blob spare = b;
                                      read_nodes(k, spare, [&](std::int64_t id, double la, double lo, const std::function<void(Tags&)>& tags) {
                                          if (!std::binary_search(miss.begin(), miss.end(), id)) return;
                                          ONode n;
                                          n.lat = la, n.lon = lo;
                                          tags(n.tags);
                                          std::lock_guard<std::mutex> lk(mu);
                                          d.nodes[id] = std::move(n);
                                      });
                                  }, job);
}

// ---- the offer ----

struct Offer {
    std::mutex mu;
    RegionOffer now;
    Region region;
    fs::path cache;
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> got{0};
    int asked = 0;
};
Offer& offer() {
    static auto* o = new Offer; // (its threads may outlive main)
    return *o;
}
std::string day_of(const fs::path& f) {
    std::error_code ec;
    const auto t = fs::last_write_time(f, ec);
    if (ec) return {};
    const auto s = std::chrono::system_clock::to_time_t(std::chrono::clock_cast<std::chrono::system_clock>(std::chrono::time_point_cast<std::chrono::seconds>(t)));
    std::tm m{};
    localtime_s(&m, &s);
    char b[32];
    std::strftime(b, sizeof(b), "%Y-%m-%d", &m);
    return b;
}

} // namespace

bool region_covers(const fs::path& cache, const std::vector<Box>& boxes) { return !kept_for(cache, boxes).empty(); }

bool read_region(const fs::path& cache, const std::vector<Box>& boxes, OsmData& d, std::string& err, const Job* job) {
    const auto path = kept_for(cache, boxes);
    if (path.empty()) return false;
    const auto t0 = std::chrono::steady_clock::now();
    File f(path);
    Box all{90, 180, -90, -180};
    for (const auto& b : boxes) all.s = (std::min)(all.s, b.s), all.w = (std::min)(all.w, b.w), all.n = (std::max)(all.n, b.n), all.e = (std::max)(all.e, b.e);
    const Box wide{all.s - 0.02, all.w - 0.03, all.n + 0.02, all.e + 0.03};
    const auto in_boxes = [&](double la, double lo) { return inside(all, la, lo) && std::any_of(boxes.begin(), boxes.end(), [&](const Box& b) { return inside(b, la, lo); }); };
    std::mutex mu;
    std::unordered_map<std::int64_t, std::pair<double, double>> near_;
    bool ok = f.err.empty() && f.each([](const Blob&) { return true; }, [&](Blob& blob, const Block& b) {
        std::vector<std::pair<std::int64_t, std::pair<double, double>>> some;
        std::vector<std::pair<std::int64_t, ONode>> taken;
        blob.read = true;
        read_nodes(b, blob, [&](std::int64_t id, double la, double lo, const std::function<void(Tags&)>& tags) {
            if (!inside(wide, la, lo)) return;
            some.push_back({id, {la, lo}});
            ONode n;
            n.lat = la, n.lon = lo;
            tags(n.tags);
            if (!n.tags.empty()) taken.emplace_back(id, std::move(n)); // (its tags count too where a street taken passes by)
        });
        for (const auto g : b.groups)
            for (Pb m(g); m.next();) blob.ways |= m.field == 3, blob.rels |= m.field == 4;
        std::lock_guard<std::mutex> lk(mu);
        for (const auto& s : some) near_.insert(s);
        for (auto& [id, n] : taken) d.nodes[id] = std::move(n);
    }, job);
    std::unordered_map<std::int64_t, ONode> tagged = std::move(d.nodes);
    d.nodes.clear();
    ok = ok && f.each([](const Blob& b) { return b.ways; }, [&](Blob& blob, const Block& b) {
        std::vector<OWay> v;
        read_ways(b, blob, [&](OWay& w) {
            bool in = false;
            const std::pair<double, double>* was = nullptr;
            bool some = false;
            for (std::size_t i = 0; i < w.nodes.size() && !in; ++i) {
                const auto n = near_.find(w.nodes[i]);
                const auto* at = n == near_.end() ? nullptr : &n->second;
                some = some || at;
                if (at) in = in_boxes(at->first, at->second);
                if (at && was && !in) in = std::any_of(boxes.begin(), boxes.end(), [&](const Box& x) { return crosses(x, was->first, was->second, at->first, at->second); });
                was = at;
            }
            if (in) v.push_back(std::move(w)); // (all of them: an area's edge has no tags of its own)
        });
        std::lock_guard<std::mutex> lk(mu);
        for (auto& w : v) d.ways[w.id] = std::move(w);
    }, job);
    std::unordered_set<std::int64_t> areas;
    ok = ok && f.each([](const Blob& b) { return b.rels; }, [&](Blob& blob, const Block& b) {
        read_rels(b, blob, [&](ORelation& r) {
            const bool area = want_area(r), line = !area && want_line(r);
            if (!area && !line) return;
            const bool here = std::any_of(r.members.begin(), r.members.end(), [&](const OMember& m) {
                if (m.type != 'w') return false;
                const auto w = d.ways.find(m.ref);
                return w != d.ways.end() && (area || !tag(w->second.tags, "highway").empty());
            });
            if (!here) return;
            std::lock_guard<std::mutex> lk(mu);
            if (area) areas.insert(r.id);
            const auto id = r.id;
            d.rels[id] = std::move(r);
        });
    }, job);
    if (ok) {
        std::unordered_set<std::int64_t> edges;
        for (const auto id : areas)
            for (const auto& m : d.rels[id].members)
                if (m.type == 'w') edges.insert(m.ref);
        std::erase_if(d.ways, [&](const auto& w) { return !want_way(w.second.tags) && !edges.count(w.first); });
        for (const auto& [id, n] : tagged)
            if (want_node(n.tags) && in_boxes(n.lat, n.lon)) d.nodes[id] = n;
        ok = complete(f, d, areas, near_, job);
        for (auto& [id, n] : d.nodes)
            if (const auto t = tagged.find(id); n.tags.empty() && t != tagged.end()) n.tags = std::move(t->second.tags);
    }
    if (!ok) {
        d = {};
        if (!job || !job->cancelled()) err = tr_lit("El archivo de la región está dañado: bajalo de nuevo");
        return false;
    }
    log::info("routegen: streets from the region kept here (" + omsi::path_utf8(path.filename()) + ", " + day_of(path) + "): " + std::to_string(d.ways.size()) + " ways, " + std::to_string(d.nodes.size()) + " nodes, " +
              std::to_string(d.rels.size()) + " relations in " + std::to_string(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()) + " s");
    return true;
}

bool read_region_relation(std::int64_t id, OsmData& d, const Job* job) {
    fs::path cache;
    {
        std::lock_guard<std::mutex> lk(offer().mu);
        cache = offer().cache;
    }
    std::error_code ec;
    if (cache.empty()) return false;
    for (const auto& e : fs::directory_iterator(folder(cache), ec)) {
        if (e.path().extension() != ".pbf") continue;
        File f(e.path());
        std::mutex mu;
        if (!f.err.empty() || !f.each([](const Blob&) { return true; }, [&](Blob& blob, const Block& b) {
                read_nodes(b, blob, [](std::int64_t, double, double, const std::function<void(Tags&)>&) {});
                read_ways(b, blob, [](OWay&) {});
                read_rels(b, blob, [&](ORelation& r) {
                    if (r.id != id) return;
                    std::lock_guard<std::mutex> lk(mu);
                    d.rels[id] = std::move(r);
                });
            }, job)) continue;
        if (d.rels.count(id) && complete(f, d, {id}, {}, job)) return true;
        d.rels.erase(id);
    }
    return false;
}

void look_up_region(const fs::path& cache, const std::vector<Box>& boxes) {
    auto& o = offer();
    int mine = 0;
    {
        std::lock_guard<std::mutex> lk(o.mu);
        o.cache = cache;
        o.now.used = false;
        mine = ++o.asked;
    }
    std::thread([&o, cache, boxes, mine] {
        try {
            Region r;
            for (const auto& x : regions(cache, true))
                if (x.has(boxes)) {
                    r = x;
                    break;
                }
            if (r.id.empty()) return;
            const auto f = file_of(cache, r);
            std::error_code ec;
            const bool kept = fs::exists(f, ec);
            std::uint64_t bytes = 0;
            if (kept) bytes = fs::file_size(f, ec);
            else bytes = http::http_get(std::wstring(r.url.begin(), r.url.end()), std::wstring(kUa) + L"Range: bytes=0-0\r\n").content_length;
            std::lock_guard<std::mutex> lk(o.mu);
            if (mine != o.asked || o.now.busy) return;
            const bool used = o.now.used;
            o.region = r;
            o.now = {};
            o.now.name = r.name, o.now.bytes = bytes, o.now.kept = kept, o.now.used = used;
            if (kept) o.now.day = day_of(f);
        } catch (const std::exception&) {
        }
    }).detach();
}

void note_region_used() {
    std::lock_guard<std::mutex> lk(offer().mu);
    offer().now.used = true;
}

RegionOffer region_offer() {
    auto& o = offer();
    std::lock_guard<std::mutex> lk(o.mu);
    o.now.got = o.got;
    return o.now;
}

void stop_region() { offer().stop = true; }

void download_region() {
    auto& o = offer();
    std::lock_guard<std::mutex> lk(o.mu);
    if (o.now.busy || o.region.id.empty()) return;
    o.now.busy = true, o.now.error.clear(), o.got = 0, o.stop = false;
    std::thread([&o, r = o.region, cache = o.cache] {
        std::string err;
        const auto to = file_of(cache, r);
        auto part = to;
        part += ".baja";
        std::error_code ec;
        try {
            fs::create_directories(to.parent_path(), ec);
            std::uint64_t whole = 0;
            const auto room = fs::space(to.parent_path(), ec);
            bool full = false;
            const auto resp = http::http_get_file(std::wstring(r.url.begin(), r.url.end()), part, [&](std::uint64_t got, std::uint64_t total) {
                o.got = got, whole = total;
                full = !ec && total && total + (500ull << 20) > room.available;
                return !o.stop && !full;
            });
            if (o.stop) {
            } else if (full) err = tr_lit("No hay lugar en el disco para el archivo de la región");
            else if (resp.status != 200 || (whole && fs::file_size(part, ec) != whole) || !File(part).err.empty())
                err = std::string(tr_lit("No se pudo bajar el archivo de la región")) + " (" + (resp.status && resp.status != 200 ? std::to_string(resp.status) : resp.error) + ")";
            else if (fs::rename(part, to, ec); ec) err = tr_lit("No se pudo bajar el archivo de la región");
            else fs::last_write_time(to, fs::file_time_type::clock::now(), ec);
        } catch (const std::exception& e) {
            err = e.what();
        }
        fs::remove(part, ec);
        std::lock_guard<std::mutex> l2(o.mu);
        o.now.busy = false, o.now.error = err;
        o.now.kept = fs::exists(to, ec);
        if (o.now.kept) o.now.day = day_of(to), o.now.bytes = fs::file_size(to, ec);
    }).detach();
}

} // namespace omsi::routegen
